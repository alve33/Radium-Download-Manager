async function collectCookiesForDownload(targetUrl, referrerUrl = "", originalUrl = "") {
  const cookieMap = new Map();
  const urlsToQuery = [];
  const domainsToQuery = new Set();

  const MULTI_LABEL_SUFFIXES = new Set([
    "co.uk", "org.uk", "ac.uk", "gov.uk", "me.uk",
    "com.au", "net.au", "org.au", "edu.au",
    "co.jp", "ne.jp", "or.jp", "go.jp", "ac.jp",
    "co.kr", "or.kr", "go.kr", "com.br", "org.br",
    "com.cn", "net.cn", "org.cn", "gov.cn",
    "com.tw", "com.hk", "com.sg", "co.in", "org.in",
    "co.nz", "co.za", "com.mx", "com.tr", "com.ua", "com.pl", "com.ar",
    "cloudfront.net", "amazonaws.com", "azurewebsites.net",
    "googleusercontent.com", "github.io", "githubusercontent.com", "gitlab.io",
    "pages.dev", "workers.dev", "r2.dev", "vercel.app", "netlify.app",
    "herokuapp.com", "firebaseapp.com", "web.app", "fly.dev", "onrender.com",
    "b-cdn.net", "fastly.net", "akamaized.net", "backblazeb2.com", "digitaloceanspaces.com"
  ]);

  let targetBaseDomain = "";
  try {
    const th = new URL(targetUrl).hostname.toLowerCase();
    const tparts = th.split(".");
    if (tparts.length >= 3 && MULTI_LABEL_SUFFIXES.has(tparts.slice(-2).join("."))) {
      targetBaseDomain = tparts.slice(-3).join(".");
    } else {
      targetBaseDomain = tparts.length >= 2 ? tparts.slice(-2).join(".") : th;
    }
  } catch (_) {}

  const sameSiteDomain = (u) => {
    if (!targetBaseDomain || !u) return false;
    try {
      const h = new URL(u).hostname.toLowerCase();
      return h === targetBaseDomain || h.endsWith("." + targetBaseDomain);
    } catch (_) {
      return false;
    }
  };

  const addTarget = (u) => {
    if (u && !u.startsWith("blob:") && !u.startsWith("data:")) {
      urlsToQuery.push(u);
    }
  };

  addTarget(targetUrl);
  // Only include originalUrl / referrerUrl cookies when they belong to the same registrable domain
  // as targetUrl; never leak origin cookies (e.g. github.com, chatgpt.com) onto presigned CDN URLs.
  if (originalUrl && originalUrl !== targetUrl && sameSiteDomain(originalUrl)) addTarget(originalUrl);
  if (referrerUrl && referrerUrl !== targetUrl && sameSiteDomain(referrerUrl)) addTarget(referrerUrl);

  if (typeof chrome !== "undefined" && chrome.cookies && typeof chrome.cookies.getAll === "function") {
    const queryCookies = (details) => new Promise((resolve) => {
      let settled = false;
      const timer = setTimeout(() => { if (!settled) { settled = true; resolve([]); } }, 120);
      try {
        chrome.cookies.getAll(details, (cList) => {
          if (!settled) {
            settled = true;
            clearTimeout(timer);
            if (chrome.runtime) void chrome.runtime.lastError;
            resolve(cList || []);
          }
        });
      } catch (_) { if (!settled) { settled = true; clearTimeout(timer); resolve([]); } }
    });

    const queryTasks = [];
    for (const u of urlsToQuery) {
      queryTasks.push(queryCookies({ url: u }));
      // Chromium 110+ CHIPS / Partitioned cookies require partitionKey: {} (matches FDM CookieManager)
      queryTasks.push(queryCookies({ url: u, partitionKey: {} }));
    }
    try {
      const results = await Promise.all(queryTasks);
      for (const list of results) {
        if (Array.isArray(list)) {
          for (const c of list) {
            if (c && c.name && !cookieMap.has(c.name)) {
              cookieMap.set(c.name, c.value);
            }
          }
        }
      }
    } catch (_) {}
  }

  if (cookieMap.size === 0) return "";
  return Array.from(cookieMap.entries()).map(([k, v]) => k + "=" + v).join("; ");
}
function findRecentRequestHeadersForUrl(url) {
  if (!url || !G.requestMetaMap) return {};
  try {
    const norm = normalizeCorrelationUrl(url);
    let targetOrigin = "";
    try { targetOrigin = new URL(url).origin; } catch (_) {}
    for (const meta of G.requestMetaMap.values()) {
      if (meta && meta.headers) {
        const curNorm = meta.currentUrl ? normalizeCorrelationUrl(meta.currentUrl) : "";
        const initNorm = meta.initialUrl ? normalizeCorrelationUrl(meta.initialUrl) : "";
        if (curNorm === norm || initNorm === norm) {
          const cloned = Object.assign({}, meta.headers);
          const sourceUrl = (curNorm === norm ? meta.currentUrl : meta.initialUrl) || "";
          let sourceOrigin = "";
          try { sourceOrigin = new URL(sourceUrl).origin; } catch (_) {}
          if (targetOrigin && sourceOrigin && targetOrigin !== sourceOrigin) {
            for (const k of Object.keys(cloned)) {
              const kl = k.toLowerCase();
              if (kl === "cookie" || kl === "authorization" || kl === "proxy-authorization") {
                delete cloned[k];
              }
            }
          }
          return cloned;
        }
      }
    }
  } catch (_) {}
  return {};
}

let popupNotifyTimer = null;
const pendingNotifyTabs = new Set();

