const ACCOUNT_LOCK_SITES = new Set([
  "instagram.com", "threads.net", "facebook.com", "linkedin.com",
  "hotstar.com", "jiocinema.com", "netflix.com", "primevideo.com"
]);

function isAccountLockSite(hostname) {
  const h = String(hostname || "").toLowerCase();
  for (const site of ACCOUNT_LOCK_SITES) {
    if (h === site || h.endsWith("." + site)) return true;
  }
  return false;
}

function sameSchemeAndHost(a, b) {
  if (!a || !b) return false;
  try {
    const ua = new URL(a);
    const ub = new URL(b);
    return ua.protocol === ub.protocol && ua.hostname.toLowerCase() === ub.hostname.toLowerCase();
  } catch (_) {
    return false;
  }
}

async function collectCookiesForDownload(targetUrl, referrerUrl = "", originalUrl = "", options = {}) {
  const cookieMap = new Map();
  const urlsToQuery = [];
  const opts = (options && typeof options === "object") ? options : {};
  const storeFilter = opts.storeId ? { storeId: opts.storeId } : (opts.incognito ? { storeId: "1" } : {});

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
  let targetHostname = "";
  try {
    targetHostname = new URL(targetUrl).hostname.toLowerCase();
    const tparts = targetHostname.split(".");
    if (tparts.length >= 3 && MULTI_LABEL_SUFFIXES.has(tparts.slice(-2).join("."))) {
      targetBaseDomain = tparts.slice(-3).join(".");
    } else {
      targetBaseDomain = tparts.length >= 2 ? tparts.slice(-2).join(".") : targetHostname;
    }
  } catch (_) {}

  // Prism defense-in-depth: never attach cookies on speculative probes for account-lock sites
  if (opts.isSpeculativeProbe && isAccountLockSite(targetHostname)) {
    return "";
  }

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

  const allowStrict = sameSchemeAndHost(targetUrl, referrerUrl) || sameSchemeAndHost(targetUrl, originalUrl);
  const topLevelSiteMatches = (partitionKey) => {
    if (!partitionKey || !partitionKey.topLevelSite) return true;
    const tls = partitionKey.topLevelSite;
    return sameSchemeAndHost(tls, referrerUrl) || sameSchemeAndHost(tls, originalUrl) || sameSchemeAndHost(tls, targetUrl);
  };
  const nowSec = Math.floor(Date.now() / 1000);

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
      queryTasks.push(queryCookies(Object.assign({ url: u }, storeFilter)));
      // Chromium 110+ CHIPS / Partitioned cookies require partitionKey: {} (matches Mister & FDM)
      queryTasks.push(queryCookies(Object.assign({ url: u, partitionKey: {} }, storeFilter)));
    }
    try {
      const results = await Promise.all(queryTasks);
      for (const list of results) {
        if (Array.isArray(list)) {
          for (const c of list) {
            if (!c || !c.name) continue;
            // Skip expired cookies
            if (typeof c.expirationDate === "number" && c.expirationDate > 0 && c.expirationDate < nowSec) continue;
            // Prism SameSite=Strict discipline: do not add Strict cookies on cross-site/unknown initiator
            if (String(c.sameSite || "").toLowerCase() === "strict" && !allowStrict) continue;
            // Mister CHIPS partition scoping: only include partitioned cookies matching page topLevelSite
            if (c.partitionKey && !topLevelSiteMatches(c.partitionKey)) continue;
            if (!cookieMap.has(c.name)) {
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
    let bestMeta = null;
    let bestSourceUrl = "";
    for (const meta of G.requestMetaMap.values()) {
      if (meta && meta.headers) {
        const curNorm = meta.currentUrl ? normalizeCorrelationUrl(meta.currentUrl) : "";
        const initNorm = meta.initialUrl ? normalizeCorrelationUrl(meta.initialUrl) : "";
        if (curNorm === norm || initNorm === norm) {
          if (!bestMeta || (meta.timestamp || 0) >= (bestMeta.timestamp || 0)) {
            bestMeta = meta;
            bestSourceUrl = (curNorm === norm ? meta.currentUrl : meta.initialUrl) || "";
          }
        }
      }
    }
    if (bestMeta && bestMeta.headers) {
      const cloned = Object.assign({}, bestMeta.headers);
      let sourceOrigin = "";
      try { sourceOrigin = new URL(bestSourceUrl).origin; } catch (_) {}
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
  } catch (_) {}
  return {};
}

let popupNotifyTimer = null;
const pendingNotifyTabs = new Set();

