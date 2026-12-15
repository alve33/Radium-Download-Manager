// SPDX-License-Identifier: Apache-2.0
// Adapted from xifangczy/cat-catch (js/background.js) & Brisk Browser Extension for Radium Download Manager.
// Handles Service Worker module initialization, webRequest header & redirect correlation,
// explicit typed media detection (HLS_MANIFEST, DASH_MANIFEST, DIRECT_PROGRESSIVE, YOUTUBE_EXTRACTION, UNSUPPORTED),
// ordinary download interception with per-tab/per-URL click tracking and attachment support,
// message routing with popup/content scripts, tab badge synchronization, and Native Messaging RPC handoff.

if (typeof importScripts === "function" && typeof globalThis.G === "undefined") {
  try {
    importScripts("/js/init.js", "/js/function.js");
  } catch (_) {
    importScripts("init.js", "function.js");
  }
} else if (typeof require !== "undefined") {
  Object.assign(globalThis, require("./init.js"), require("./function.js"));
}
var G = globalThis.G;
var SourceType = globalThis.SourceType || (G && G.SourceType) || {
  HLS_MANIFEST: "HLS_MANIFEST",
  DASH_MANIFEST: "DASH_MANIFEST",
  DIRECT_PROGRESSIVE: "DIRECT_PROGRESSIVE",
  YOUTUBE_EXTRACTION: "YOUTUBE_EXTRACTION",
  UNSUPPORTED: "UNSUPPORTED"
};

let rpcRequestCounter = 1;
let sessionRestorePromise = null;
let captureSettingsPromise = null;
let captureSettingsUpdatedAt = 0;
const nativePortRecords = new Map();

function getNativePortRecord(hostName) {
  const existing = nativePortRecords.get(hostName);
  if (existing && existing.connected) return existing;

  const port = chrome.runtime.connectNative(hostName);
  const record = { port, pending: new Map(), connected: true };
  nativePortRecords.set(hostName, record);
  port.onMessage.addListener((response) => {
    const requestId = String(response && response.id !== undefined ? response.id : "");
    const pending = record.pending.get(requestId);
    if (!pending) return;
    clearTimeout(pending.timer);
    record.pending.delete(requestId);
    if (response && response.error) {
      const rpcError = new Error(response.error.message || "Native messaging RPC error");
      rpcError.isRpcError = true;
      rpcError.code = response.error.code;
      pending.reject(rpcError);
    } else {
      pending.resolve(response ? response.result : null);
    }
  });
  port.onDisconnect.addListener(() => {
    record.connected = false;
    if (nativePortRecords.get(hostName) === record) nativePortRecords.delete(hostName);
    const disconnectMessage = chrome.runtime.lastError
      ? chrome.runtime.lastError.message
      : "Native messaging host disconnected";
    for (const pending of record.pending.values()) {
      clearTimeout(pending.timer);
      pending.reject(new Error(disconnectMessage));
    }
    record.pending.clear();
  });
  return record;
}

const RPC_TIMEOUT_MS = 25000;

function sendNativePortRequest(hostName, payload) {
  const record = getNativePortRecord(hostName);
  const requestId = String(payload.id);
  return new Promise((resolve, reject) => {
    const timer = setTimeout(() => {
      record.pending.delete(requestId);
      reject(new Error(`Native Messaging RPC timed out after ${RPC_TIMEOUT_MS}ms`));
    }, RPC_TIMEOUT_MS);
    record.pending.set(requestId, { resolve, reject, timer });
    try {
      record.port.postMessage(payload);
    } catch (error) {
      clearTimeout(timer);
      record.pending.delete(requestId);
      reject(error);
    }
  });
}

const PASSIVE_DOWNLOAD_REQUEST_TYPES = new Set([
  "xmlhttprequest", "script", "stylesheet", "font", "image", "ping", "websocket"
]);

async function refreshNativeCaptureSettings(force = false) {
  if (!force && Date.now() - captureSettingsUpdatedAt < 30000) return;
  if (captureSettingsPromise) return captureSettingsPromise;
  captureSettingsPromise = sendNativeRpc("system.handshake", { protocolVersion: "1.0" })
    .then((settings) => {
      const minBytes = Number(settings && settings.minCaptureSizeBytes);
      if (Number.isFinite(minBytes) && minBytes >= 0) G.minFileSizeBytes = minBytes;
      captureSettingsUpdatedAt = Date.now();
    })
    .catch(() => {})
    .finally(() => { captureSettingsPromise = null; });
  return captureSettingsPromise;
}

function safeTabsQuery(queryInfo) {
  return new Promise((resolve) => {
    if (typeof chrome === "undefined" || !chrome.tabs || typeof chrome.tabs.query !== "function") {
      resolve([]);
      return;
    }
    try {
      chrome.tabs.query(queryInfo, (tabs) => {
        if (typeof chrome !== "undefined" && chrome.runtime) void chrome.runtime.lastError;
        resolve(Array.isArray(tabs) ? tabs : []);
      });
    } catch (_) {
      resolve([]);
    }
  });
}

function getStorageStore(customStore = null) {
  if (customStore) return customStore;
  if (typeof chrome !== "undefined" && chrome.storage) {
    if (chrome.storage.session) return chrome.storage.session;
    if (chrome.storage.local) return chrome.storage.local;
  }
  return null;
}

// Persist & restore tab media candidates across Manifest V3 Service Worker suspension
async function persistSessionState(storageArea = null) {
  const store = getStorageStore(storageArea);
  if (!store || typeof store.set !== "function") return false;
  const serializedTabs = {};
  for (const [tabId, list] of G.cacheData.entries()) {
    serializedTabs[String(tabId)] = list;
  }

  // Persist tabUrlMap (active tab URLs)
  const serializedTabUrls = {};
  if (G.tabUrlMap) {
    let count = 0;
    for (const [tid, url] of G.tabUrlMap.entries()) {
      if (count++ >= 50) break;
      serializedTabUrls[String(tid)] = url;
    }
  }

  // Persist recent clicked links ring buffer (up to 50 most recent clicks for correlation)
  const recentClicks = [];
  if (G.clickedLinksByUrl) {
    const now = Date.now();
    for (const item of G.clickedLinksByUrl.values()) {
      const ts = item && (item.time || item.timestamp);
      if (item && ts && (now - ts) < 1800000) {
        recentClicks.push(item);
        if (recentClicks.length >= 50) break;
      }
    }
  }

  // Persist recent download network responses for Content-Disposition & MIME correlation
  const recentResponses = [];
  if (G.recentDownloadResponses) {
    const now = Date.now();
    for (const [url, meta] of G.recentDownloadResponses.entries()) {
      if (meta && (now - meta.timestamp) < 300000) {
        recentResponses.push({ url, meta });
        if (recentResponses.length >= 50) break;
      }
    }
  }

  // Persist redirect chains
  const redirectChains = [];
  if (G.redirectChainMap) {
    let count = 0;
    for (const [from, to] of G.redirectChainMap.entries()) {
      if (count++ >= 50) break;
      redirectChains.push([from, to]);
    }
  }
  const reverseRedirects = [];
  if (G.reverseRedirectMap) {
    let count = 0;
    for (const [to, root] of G.reverseRedirectMap.entries()) {
      if (count++ >= 50) break;
      reverseRedirects.push([to, root]);
    }
  }

  await store.set({
    radium_cacheData: serializedTabs,
    radium_disabledHosts: Array.from(G.disabledHosts),
    radium_tabUrls: serializedTabUrls,
    radium_recentClicks: recentClicks,
    radium_recentResponses: recentResponses,
    radium_redirectChains: redirectChains,
    radium_reverseRedirects: reverseRedirects
  });
  return true;
}

async function restoreSessionState(storageArea = null) {
  const store = getStorageStore(storageArea);
  if (!store || typeof store.get !== "function") return false;
  const data = await store.get([
    "radium_cacheData",
    "radium_disabledHosts",
    "radium_tabUrls",
    "radium_recentClicks",
    "radium_recentResponses",
    "radium_redirectChains",
    "radium_reverseRedirects",
    "flux_cacheData",
    "flux_disabledHosts",
    "flux_tabUrls",
    "flux_recentClicks",
    "flux_recentResponses",
    "flux_redirectChains",
    "flux_reverseRedirects"
  ]);

  // Migration: If restored from legacy flux_* without existing radium_* keys, proactively migrate to radium_*
  if (data && !data.radium_cacheData && data.flux_cacheData) {
    persistSessionState(store).catch(() => {});
  }
  const cacheSource = data ? (data.radium_cacheData || data.flux_cacheData) : null;
  if (cacheSource) {
    for (const [k, v] of Object.entries(cacheSource)) {
      if (Array.isArray(v)) {
        const tid = Number(k);
        const existing = G.cacheData.get(tid) || [];
        if (existing.length === 0) {
          G.cacheData.set(tid, v);
        } else {
          for (const item of v) {
            addOrDeduplicateMediaCandidate(tid, item);
          }
        }
      }
    }
  }
  const disabledSource = data ? (data.radium_disabledHosts || data.flux_disabledHosts) : null;
  if (Array.isArray(disabledSource)) {
    for (const h of disabledSource) {
      G.disabledHosts.add(h);
    }
  }
  const tabUrlsSource = data ? (data.radium_tabUrls || data.flux_tabUrls) : null;
  if (tabUrlsSource && G.tabUrlMap) {
    for (const [k, v] of Object.entries(tabUrlsSource)) {
      const tid = Number(k);
      if (!G.tabUrlMap.has(tid) && v) {
        G.tabUrlMap.set(tid, v);
      }
    }
  }
  const clicksSource = data ? (data.radium_recentClicks || data.flux_recentClicks) : null;
  if (Array.isArray(clicksSource) && G.clickedLinksByUrl) {
    const now = Date.now();
    for (const item of clicksSource) {
      const ts = item && (item.time || item.timestamp);
      if (item && ts && (now - ts) < 1800000) {
        if (item.url && !G.clickedLinksByUrl.has(item.url)) {
          G.clickedLinksByUrl.set(item.url, item);
        }
        if (item.tabId && G.clickedLinksByTab) {
          const tabList = G.clickedLinksByTab.get(item.tabId);
          if (Array.isArray(tabList)) {
            tabList.push(item);
          } else {
            G.clickedLinksByTab.set(item.tabId, [item]);
          }
        }
      }
    }
  }
  const respSource = data ? (data.radium_recentResponses || data.flux_recentResponses) : null;
  if (Array.isArray(respSource) && G.recentDownloadResponses) {
    const now = Date.now();
    for (const entry of respSource) {
      if (entry && entry.url && entry.meta && (now - entry.meta.timestamp) < 300000) {
        G.recentDownloadResponses.set(entry.url, entry.meta);
      }
    }
  }
  const chainSource = data ? (data.radium_redirectChains || data.flux_redirectChains) : null;
  if (Array.isArray(chainSource) && G.redirectChainMap) {
    for (const [from, to] of chainSource) {
      if (from && to) G.redirectChainMap.set(from, to);
    }
  }
  const revSource = data ? (data.radium_reverseRedirects || data.flux_reverseRedirects) : null;
  if (Array.isArray(revSource) && G.reverseRedirectMap) {
    for (const [to, root] of revSource) {
      if (to && root) G.reverseRedirectMap.set(to, root);
    }
  }
  return true;
}

function ensureSessionRestored(storageArea = null) {
  if (!sessionRestorePromise) {
    sessionRestorePromise = restoreSessionState(storageArea).catch(() => false);
  }
  return sessionRestorePromise;
}

const prewarmAttemptTimes = new Map();
// Cookie headers are kept in extension memory only and reused by the click path.
// This avoids an asynchronous cookies API round trip between the trusted click
// and stream.add; entries expire so browser session changes are picked up.
const youtubeCookieCache = new Map();
async function triggerYouTubePrewarm(url) {
  if (!url || typeof url !== "string") return;
  const m = url.match(/(?:v=|\/shorts\/|\/embed\/|youtu\.be\/)([a-zA-Z0-9_-]{11})/);
  if (!m || !m[1]) return;
  const vid = m[1];
  const attemptAt = Date.now();
  const lastAttemptAt = prewarmAttemptTimes.get(vid) || 0;
  // A failed prewarm must not suppress a retry for the rest of the service
  // worker lifetime. The native cache ignores duplicate in-flight/ready work.
  if (attemptAt - lastAttemptAt < 15000) return;
  prewarmAttemptTimes.set(vid, attemptAt);
  let cookieHeader = "";
  try {
    cookieHeader = await collectCookiesForDownload(url, url);
  } catch (_) {}
  if (cookieHeader) youtubeCookieCache.set(vid, { value: cookieHeader, expiresAt: Date.now() + 10 * 60 * 1000 });
  try {
    await sendNativeRpc("stream.prewarm", { videoId: vid, watchUrl: url, cookies: cookieHeader });
  } catch (_) {
    if (prewarmAttemptTimes.get(vid) === attemptAt) prewarmAttemptTimes.delete(vid);
  }
}

// Keep media results scoped to the current document URL for each tab. This is
// also used for SPA history changes, where tabs.onUpdated does not fire.
function updateTabDocument(tabId, url) {
  triggerYouTubePrewarm(url);
  if (!Number.isInteger(tabId) || tabId <= 0 || typeof url !== "string" || !url) return false;
  const previousUrl = G.tabUrlMap.get(tabId) || "";
  if (previousUrl && previousUrl !== url) {
    let sameVideo = false;
    if (isYouTubeWatchOrShortsUrl(previousUrl) && isYouTubeWatchOrShortsUrl(url)) {
      const vid1 = extractYouTubeVideoId(previousUrl);
      const vid2 = extractYouTubeVideoId(url);
      if (vid1 && vid2 && vid1 === vid2) sameVideo = true;
    }
    if (!sameVideo) {
    G.cacheData.delete(tabId);
    if (G.playerErrors) G.playerErrors.delete(tabId);
    if (G.blobMediaMap) G.blobMediaMap.delete(tabId);
    updateTabBadge(tabId);
    persistSessionState().catch(() => {});
    notifyPopupMediaUpdated(tabId);
    }
  }
  G.tabUrlMap.set(tabId, url);
  // Proactively register SITE_EXTRACTION candidate on Facebook Watch/Reel pages
  let isFbWatchPage = false;
  try {
    const u = new URL(url);
    const h = u.hostname.toLowerCase();
    isFbWatchPage = (h === "facebook.com" || h.endsWith(".facebook.com") || h === "fb.watch");
  } catch (_) {}
  if (isFbWatchPage && typeof isSupportedVideoSiteWatchUrl === "function" && isSupportedVideoSiteWatchUrl(url)) {
    const existingList = G.cacheData.get(tabId) || [];
    const hasSiteCand = existingList.some(c => c.sourceType === SourceType.YOUTUBE_EXTRACTION || c.streamType === "SITE_EXTRACTION");
    if (!hasSiteCand) {
      addOrDeduplicateMediaCandidate(tabId, {
        url,
        ext: "mp4",
        streamType: "SITE_EXTRACTION",
        sourceType: SourceType.YOUTUBE_EXTRACTION,
        requiresCipherExtraction: true,
        pageTitle: "video",
        tabUrl: url,
        headers: { Referer: url }
      });
      updateTabBadge(tabId);
    }
  }
  // Adopt any orphan candidates captured under tabId -1 (e.g. from worker/pre-registration requests) matching this tab's URL/origin
  const orphanList = G.cacheData.get(-1);
  if (Array.isArray(orphanList) && orphanList.length > 0) {
    let tabOrigin = "";
    try { tabOrigin = new URL(url).origin; } catch (_) {}
    let adoptedAny = false;
    for (let i = orphanList.length - 1; i >= 0; --i) {
      const c = orphanList[i];
      const candRef = (c && (c.tabUrl || (c.headers && (c.headers.Referer || c.headers.referer)))) || "";
      if (!candRef) continue;
      let candOrigin = "";
      try { candOrigin = new URL(candRef).origin; } catch (_) {}
      if (candRef === url || url.startsWith(candRef) || (tabOrigin && candOrigin && tabOrigin === candOrigin)) {
        orphanList.splice(i, 1);
        c.tabId = tabId;
        c.tabUrl = url;
        addOrDeduplicateMediaCandidate(tabId, c);
        adoptedAny = true;
      }
    }
    if (orphanList.length === 0) {
      G.cacheData.delete(-1);
    }
    if (adoptedAny) {
      updateTabBadge(tabId);
      persistSessionState().catch(() => {});
      notifyPopupMediaUpdated(tabId);
    }
  }
  return previousUrl !== url;
}

// Categorizes native messaging host errors for clear diagnostic logging
function categorizeNativeError(msg) {
  if (!msg) return "UNKNOWN_NATIVE_ERROR";
  const lower = String(msg).toLowerCase();
  if (lower.includes("forbidden") || lower.includes("not allowed") || lower.includes("unauthorized")) {
    return "UNAUTHORIZED_EXTENSION_ORIGIN";
  }
  if (lower.includes("not found") || lower.includes("specified native messaging host not found")) {
    return "MISSING_HOST_REGISTRATION";
  }
  if (lower.includes("exited") || lower.includes("crashed")) {
    return "HOST_PROCESS_TERMINATED";
  }
  if (lower.includes("err_ipc_desktop_unavailable") || lower.includes("desktop_unavailable")) {
    return "DESKTOP_APP_NOT_RUNNING";
  }
  if (lower.includes("timed out") || lower.includes("timeout")) {
    return "RPC_TIMEOUT";
  }
  return "RPC_COMMUNICATION_ERROR";
}

async function sendNativeRpc(method, params = {}, customTransport = null) {
  const correlationId = params.correlationId || generateCorrelationId("rpc");
  const payload = {
    jsonrpc: "2.0",
    id: "ext-" + (rpcRequestCounter++),
    method,
    params: Object.assign({}, params, { correlationId })
  };

  logPipelineStage(correlationId, "NATIVE_RPC_SENT", { method, rpcId: payload.id });

  if (customTransport) {
    const res = await customTransport(payload);
    logPipelineStage(correlationId, "NATIVE_RPC_RESULT", {
      method,
      accepted: res ? Boolean(res.accepted !== false) : true,
      taskId: res ? (res.taskId || "") : ""
    });
    return res;
  }

  if (typeof chrome !== "undefined" && chrome.runtime && chrome.runtime.connectNative) {
    const hostsToTry = [G.nativeHostName, ...(G.fallbackNativeHostNames || [])];
    const callingExtId = (chrome.runtime && chrome.runtime.id) ? chrome.runtime.id : "unknown";
    let lastErrorMsg = "Native Messaging runtime unavailable";

    for (let attempt = 1; attempt <= 3; ++attempt) {
      for (const hostName of hostsToTry) {
        if (!hostName) continue;
        try {
          const res = await sendNativePortRequest(hostName, payload);
          logPipelineStage(correlationId, "NATIVE_RPC_RESULT", {
            method,
            hostName,
            extensionId: callingExtId,
            attempt,
            accepted: res ? Boolean(res.accepted !== false) : true,
            taskId: res ? (res.taskId || "") : ""
          });
          return res;
        } catch (err) {
          if (err && err.isRpcError) {
            logPipelineStage(correlationId, "NATIVE_RPC_ERROR", { method, hostName, error: err.message, code: err.code });
            throw err;
          }
          lastErrorMsg = err ? err.message : String(err);
          const errType = categorizeNativeError(lastErrorMsg);
          logPipelineStage(correlationId, "NATIVE_HOST_ATTEMPT_FAILED", {
            hostName,
            extensionId: callingExtId,
            attempt,
            error: lastErrorMsg,
            errorCategory: errType
          });
        }
      }
      if (attempt < 3) {
        await new Promise((resolve) => setTimeout(resolve, 150 * attempt));
      }
    }
    const finalCategory = categorizeNativeError(lastErrorMsg);
    logPipelineStage(correlationId, "NATIVE_RPC_UNAVAILABLE", {
      method,
      extensionId: callingExtId,
      error: lastErrorMsg,
      errorCategory: finalCategory
    });
    const finalErr = new Error(lastErrorMsg);
    finalErr.category = finalCategory;
    finalErr.extensionId = callingExtId;
    throw finalErr;
  }
  throw new Error("Native Messaging runtime unavailable");
}

function updateTabBadge(tabId) {
  if (typeof chrome === "undefined" || !chrome.action || !chrome.action.setBadgeText) return;
  const list = G.cacheData.get(tabId) || [];
  const count = list.length;
  const text = count > 0 ? String(count) : "";
  const targetTabId = (typeof tabId === "number" && tabId > 0) ? tabId : undefined;
  try {
    Promise.resolve(chrome.action.setBadgeText({ text, tabId: targetTabId })).catch(() => {});
    if (chrome.action.setBadgeBackgroundColor) {
      Promise.resolve(chrome.action.setBadgeBackgroundColor({ color: "#FF4F57", tabId: targetTabId })).catch(() => {});
    }
  } catch (_) {}
}

async function collectCookiesForDownload(targetUrl, referrerUrl = "", originalUrl = "") {
  const cookieMap = new Map();
  const urlsToQuery = [];
  const domainsToQuery = new Set();

  let targetBaseDomain = "";
  try {
    const th = new URL(targetUrl).hostname.toLowerCase();
    const tparts = th.split(".");
    targetBaseDomain = tparts.length >= 2 ? tparts.slice(-2).join(".") : th;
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

function notifyPopupMediaUpdated(tabId) {
  if (typeof tabId === "number" && tabId > 0) {
    pendingNotifyTabs.add(tabId);
  }
  if (popupNotifyTimer) clearTimeout(popupNotifyTimer);
  popupNotifyTimer = setTimeout(() => {
    popupNotifyTimer = null;
    const tabsToNotify = Array.from(pendingNotifyTabs);
    pendingNotifyTabs.clear();
    const targetTab = tabsToNotify.length === 1 ? tabsToNotify[0] : (typeof tabId === "number" ? tabId : null);

    if (typeof chrome !== "undefined" && chrome.runtime && chrome.runtime.sendMessage) {
      try {
        chrome.runtime.sendMessage({ action: "mediaUpdated", tabId: targetTab, tabs: tabsToNotify }, () => {
          if (chrome.runtime) void chrome.runtime.lastError;
        });
      } catch (_) {}
    }
    for (const tid of tabsToNotify) {
      if (typeof chrome !== "undefined" && chrome.tabs && typeof chrome.tabs.sendMessage === "function") {
        try {
          chrome.tabs.sendMessage(tid, { action: "mediaUpdated", tabId: tid }, () => {
            if (chrome.runtime) void chrome.runtime.lastError;
          });
        } catch (_) {}
      }
    }
  }, 100);
}

async function autoProbeManifestQualities(tabId, candidate) {
  if (!candidate || !candidate.url) return false;
  if (candidate.cachedManifestBody && Array.isArray(candidate.qualities) && candidate.qualities.length > 0) {
    return true;
  }
  const isHls = candidate.sourceType === SourceType.HLS_MANIFEST || candidate.streamType === "HLS";
  const isDash = candidate.sourceType === SourceType.DASH_MANIFEST || candidate.streamType === "DASH";
  if (!isHls && !isDash) return false;
  if (!candidate.url.startsWith("http://") && !candidate.url.startsWith("https://")) return false;
  if (typeof fetch !== "function") return false;
  if (candidate.__probingQualities) return false;
  candidate.__probingQualities = true;

  try {
    const fetchHeaders = {};
    if (candidate.referer || candidate.tabUrl) {
      fetchHeaders["Referer"] = candidate.referer || candidate.tabUrl;
    }
    if (candidate.tabUrl) {
      try {
        const origin = new URL(candidate.tabUrl).origin;
        fetchHeaders["Origin"] = origin;
      } catch (_) {}
    }
    if (typeof collectCookiesForDownload === "function") {
      const cookieHeader = await collectCookiesForDownload(candidate.url, candidate.tabUrl || candidate.referer);
      if (cookieHeader) fetchHeaders["Cookie"] = cookieHeader;
    }

    const resp = await fetch(candidate.url, {
      method: "GET",
      credentials: "include",
      headers: fetchHeaders
    });
    if (!resp || !resp.ok) return false;
    const bodyText = await resp.text();
    if (!bodyText) return false;
    if (isHls && isValidHlsManifestText(bodyText)) {
      candidate.cachedManifestBody = bodyText;
      const parsed = parseHlsMasterQualities(bodyText, candidate.url);
      if (parsed.length > 0) {
        candidate.qualities = mergeQualityLists(candidate.qualities || [], parsed);
        if (!candidate.resolution || candidate.resolution === "Auto") {
          candidate.resolution = candidate.qualities[0].resolution;
        }
        notifyPopupMediaUpdated(tabId);
        return true;
      }
    } else if (isDash && isValidDashManifestText(bodyText)) {
      candidate.cachedManifestBody = bodyText;
      const parsed = parseDashManifestQualities(bodyText, candidate.url);
      if (parsed.length > 0) {
        candidate.qualities = mergeQualityLists(candidate.qualities || [], parsed);
        if (!candidate.resolution || candidate.resolution === "Auto") {
          candidate.resolution = candidate.qualities[0].resolution;
        }
        notifyPopupMediaUpdated(tabId);
        return true;
      }
    }
  } catch (_) {
  } finally {
    candidate.__probingQualities = false;
  }
  return false;
}

// Resolve a direct media representation's size without reading its payload.
// HEAD is preferred; a single-byte range request is the fallback for servers
// that reject HEAD or omit Content-Length. Range bodies are canceled immediately.
async function probeMediaSize(tabId, candidate, fetchImpl = (typeof fetch === "function" ? fetch : null)) {
  if (!candidate || !candidate.url || Number(candidate.size) > 0) return Number(candidate && candidate.size) || 0;
  const isDirectMedia = candidate.sourceType === SourceType.DIRECT_PROGRESSIVE || candidate.streamType === "HTTP_FILE";
  if (!isDirectMedia || !/^https?:\/\//i.test(candidate.url) || typeof fetchImpl !== "function") return 0;
  const now = Date.now();
  if (candidate.sizeProbeAt && now - candidate.sizeProbeAt < 300000) return 0;
  const key = candidate.url;
  if (G.sizeProbeInFlight.has(key)) return G.sizeProbeInFlight.get(key);

  candidate.sizeStatus = "checking";
  candidate.sizeProbeAt = now;
  const probe = (async () => {
    let resolvedSize = 0;
    const headers = {};
    const auth = candidate.headers && (candidate.headers.Authorization || candidate.headers.authorization);
    if (auth) headers.Authorization = auth;
    const referrer = /^https?:\/\//i.test(candidate.tabUrl || "") ? candidate.tabUrl : undefined;
    const requestOptions = { credentials: "include", cache: "no-store", redirect: "follow", referrer };
    const readSize = (response) => {
      if (!response || !response.headers) return 0;
      const range = response.headers.get("content-range") || "";
      const rangeMatch = range.match(/bytes\s+\d+-\d+\/(\d+)/i);
      if (rangeMatch) return Number(rangeMatch[1]) || 0;
      const length = Number(response.headers.get("content-length")) || 0;
      return Number.isSafeInteger(length) && length > 0 ? length : 0;
    };
    const request = async (method, extraHeaders = {}) => {
      const controller = typeof AbortController === "function" ? new AbortController() : null;
      const timer = controller ? setTimeout(() => controller.abort(), 4500) : null;
      try {
        return await fetchImpl(candidate.url, Object.assign({}, requestOptions, {
          method,
          headers: Object.assign({}, headers, extraHeaders),
          signal: controller ? controller.signal : undefined
        }));
      } finally {
        if (timer) clearTimeout(timer);
      }
    };
    try {
      const head = await request("HEAD");
      if (head && head.ok) resolvedSize = readSize(head);
    } catch (_) {}
    if (!resolvedSize) {
      try {
        const ranged = await request("GET", { Range: "bytes=0-0" });
        if (ranged && ranged.ok) resolvedSize = readSize(ranged);
        if (ranged && ranged.body && typeof ranged.body.cancel === "function") {
          try { await ranged.body.cancel(); } catch (_) {}
        }
      } catch (_) {}
    }
    const current = G.cacheData.get(tabId) || [];
    const stillCurrent = current.some(item => item === candidate || (item.candidateId && item.candidateId === candidate.candidateId));
    if (stillCurrent) {
      candidate.sizeStatus = resolvedSize > 0 ? "known" : "unknown";
      if (resolvedSize > 0) {
        candidate.size = resolvedSize;
        for (const quality of (candidate.qualities || [])) {
          if (!Number(quality.size)) quality.size = resolvedSize;
        }
      }
      persistSessionState().catch(() => {});
      notifyPopupMediaUpdated(tabId);
    }
    return resolvedSize;
  })().catch(() => 0).finally(() => G.sizeProbeInFlight.delete(key));
  G.sizeProbeInFlight.set(key, probe);
  return probe;
}

function resolveEffectiveTabId(details, reqHeaders = null) {
  if (details && typeof details.tabId === "number" && details.tabId > 0) {
    return details.tabId;
  }
  const refHeader = reqHeaders && (reqHeaders.Referer || reqHeaders.referer);
  const sources = [
    details && details.documentUrl,
    refHeader,
    details && details.initiator
  ].filter(s => typeof s === "string" && s.length > 0 && !s.startsWith("chrome-extension:"));

  for (const sourceUrl of sources) {
    for (const [tid, turl] of G.tabUrlMap.entries()) {
      if (tid > 0 && turl && (turl === sourceUrl || turl.startsWith(sourceUrl))) {
        return tid;
      }
    }
  }
  for (const sourceUrl of sources) {
    let sourceOrigin = "";
    try { sourceOrigin = new URL(sourceUrl).origin; } catch (_) {}
    if (!sourceOrigin) continue;
    for (const [tid, turl] of G.tabUrlMap.entries()) {
      if (tid <= 0 || !turl) continue;
      try {
        if (new URL(turl).origin === sourceOrigin) {
          return tid;
        }
      } catch (_) {}
    }
  }
  return (details && typeof details.tabId === "number") ? details.tabId : 0;
}

// 1. Record outgoing request headers (Referer, Origin, Cookie, User-Agent, Authorization) per requestId
function onBeforeSendHeadersHandler(details) {
  if (!details || !details.requestId) return;
  const captured = {};
  if (Array.isArray(details.requestHeaders)) {
    for (const h of details.requestHeaders) {
      if (!h || !h.name) continue;
      const lower = h.name.toLowerCase();
      if (lower === "referer" || lower === "origin" || lower === "cookie" ||
          lower === "user-agent" || lower === "authorization") {
        captured[h.name] = h.value || "";
      }
    }
  }
  G.requestHeadersMap.set(details.requestId, captured);
  if (G.requestHeadersMap.size > 2000) {
    const oldestKey = G.requestHeadersMap.keys().next().value;
    G.requestHeadersMap.delete(oldestKey);
  }

  if (G.requestMetaMap && details.url) {
    const prev = G.requestMetaMap.get(details.requestId) || {};
    G.requestMetaMap.set(details.requestId, Object.assign(prev, {
      initialUrl: prev.initialUrl || details.url,
      currentUrl: details.url,
      tabId: resolveEffectiveTabId(details, captured),
      headers: captured,
      timestamp: Date.now()
    }));
    if (G.requestMetaMap.size > 2000) {
      G.requestMetaMap.delete(G.requestMetaMap.keys().next().value);
    }
  }
}

// 2. Inspect incoming response headers to track redirects, attachment downloads, and media resources
function onHeadersReceivedHandler(details) {
  if (!details || !details.url) return null;
  const hmap = parseResponseHeaderMap(details.responseHeaders);
  const reqHeaders = Object.assign({}, G.requestHeadersMap.get(details.requestId) || {});
  const effectiveTabId = resolveEffectiveTabId(details, reqHeaders);
  const tabUrl = G.tabUrlMap.get(effectiveTabId) || details.documentUrl || details.initiator || details.url;
  if (!reqHeaders.Referer && !reqHeaders.referer && tabUrl && !tabUrl.startsWith("chrome-extension:")) {
    reqHeaders.Referer = tabUrl;
  }

  // 2a. Track HTTP Redirect chains (301, 302, 303, 307, 308) for ordinary download correlation
  const loc = hmap["location"] || "";
  const code = Number(details.statusCode);
  const isRedirect = (code >= 300 && code <= 308) || (loc && (!details.statusCode || (code >= 300 && code < 400)));
  if (isRedirect && loc) {
    let resolvedTarget = loc;
    try { resolvedTarget = new URL(loc, details.url).href; } catch (_) {}
    recordRedirectHop(details.url, resolvedTarget, details.requestId, effectiveTabId);
    let origOrigin = "";
    let nextOrigin = "";
    try { origOrigin = new URL(details.url).origin; } catch (_) {}
    try { nextOrigin = new URL(resolvedTarget).origin; } catch (_) {}
    const crossOriginRedirect = Boolean(origOrigin && nextOrigin && origOrigin !== nextOrigin);
    if (crossOriginRedirect && details.requestId && G.requestHeadersMap && G.requestHeadersMap.has(details.requestId)) {
      const prevHdrs = Object.assign({}, G.requestHeadersMap.get(details.requestId));
      for (const k of Object.keys(prevHdrs)) {
        const kl = k.toLowerCase();
        if (kl === "cookie" || kl === "authorization" || kl === "proxy-authorization") {
          delete prevHdrs[k];
        }
      }
      G.requestHeadersMap.set(details.requestId, prevHdrs);
    }
    if (details.requestId && G.requestMetaMap) {
      const meta = G.requestMetaMap.get(details.requestId) || { initialUrl: details.url };
      meta.currentUrl = resolvedTarget;
      if (crossOriginRedirect && meta.headers) {
        for (const k of Object.keys(meta.headers)) {
          const kl = k.toLowerCase();
          if (kl === "cookie" || kl === "authorization" || kl === "proxy-authorization") {
            delete meta.headers[k];
          }
        }
      }
      G.requestMetaMap.set(details.requestId, meta);
    }
    return null;
  }

  // 2b. Record eligible attachment / binary download response metadata for correlation with chrome.downloads
  const cdHeader = hmap["content-disposition"] || "";
  const queryFilename = typeof extractFilenameFromUrlQuery === "function" ? extractFilenameFromUrlQuery(details.url) : "";
  const cdFilename = extractFilenameFromContentDisposition(cdHeader) || queryFilename;
  const hasQueryAttachment = /[?&](?:rscd|response-content-disposition)=attachment/i.test(details.url);
  const isAttachment = isAttachmentContentDisposition(cdHeader) || hasQueryAttachment;
  const contentType = (hmap["content-type"] || "").split(";")[0].trim().toLowerCase();
  const totalSize = parseTotalSizeFromHeaders(hmap, details.url);
  const ext = extractUrlExtension(cdFilename) || extractUrlExtension(details.url);
  const reqMeta = (details.requestId && G.requestMetaMap && G.requestMetaMap.get(details.requestId)) || null;
  const originalUrl = (reqMeta && reqMeta.initialUrl) || resolveInitialUrlFromRedirects(details.url) || details.url;

  const passiveResource = PASSIVE_DOWNLOAD_REQUEST_TYPES.has(String(details.type || "").toLowerCase());
  const isImageMime = contentType.startsWith("image/");
  const isThumbnailOrPreviewHost = details.url.includes("ytimg.com") || details.url.includes("/an_webp/");
  const isExplicitAiDownloadHost = details.url.includes("contribution.usercontent.google.com") ||
                                   details.url.includes("files.oaiusercontent.com");
  const binaryOrMediaMime = !isThumbnailOrPreviewHost && (!isImageMime || isExplicitAiDownloadHost) && (contentType.startsWith("video/") || contentType.startsWith("audio/") ||
    (contentType !== "" && !contentType.startsWith("text/") &&
      !/(?:json|xml|javascript|ecmascript|graphql)(?:$|\+)/i.test(contentType)));
  const matchesDownloadExtension = G.InterceptFileExts.has(ext);
  const matchesDownloadMime = G.InterceptMimeTypes && G.InterceptMimeTypes.has(contentType);
  // Ordinary page XHR/XML, scripts, stylesheets, and passive web images/thumbnails are not user downloads.
  // Keep attachment responses, explicit AI download endpoints, and binary/media XHRs so download correlation works.
  const shouldTrackDownloadResponse = isAttachment || isExplicitAiDownloadHost ||
    ((!passiveResource || binaryOrMediaMime) && (matchesDownloadExtension || matchesDownloadMime) && !isThumbnailOrPreviewHost && !isImageMime);

  if (shouldTrackDownloadResponse) {
    const respMeta = {
      url: details.url,
      originalUrl,
      filename: cdFilename || "",
      isAttachment,
      mime: contentType,
      size: totalSize,
      ext,
      tabId: effectiveTabId,
      tabUrl,
      headers: reqHeaders,
      timestamp: Date.now(),
      correlationId: generateCorrelationId("netdl")
    };
    if (G.recentDownloadResponses) {
      const normCur = normalizeCorrelationUrl(details.url);
      G.recentDownloadResponses.set(normCur, respMeta);
      if (normCur.includes("?")) {
        G.recentDownloadResponses.set(normCur.split("?")[0], respMeta);
      }
      if (originalUrl !== details.url) {
        const normOrig = normalizeCorrelationUrl(originalUrl);
        G.recentDownloadResponses.set(normOrig, respMeta);
        if (normOrig.includes("?")) {
          G.recentDownloadResponses.set(normOrig.split("?")[0], respMeta);
        }
      }
      if (G.recentDownloadResponses.size > 500) {
        G.recentDownloadResponses.delete(G.recentDownloadResponses.keys().next().value);
      }
    }
    logPipelineStage(respMeta.correlationId, "NETWORK_DOWNLOAD_CLASSIFIED", {
      tabId: effectiveTabId,
      url: details.url,
      originalUrl,
      filename: cdFilename,
      isAttachment,
      mime: contentType,
      size: totalSize
    });
  }

  // 2c. Classify streaming/video media resources for Popup & Video Overlay
  const enrichedDetails = Object.assign({}, details, { tabId: effectiveTabId });
  const classified = classifyNetworkResource(enrichedDetails);
  if (!classified) return null;

  const candidate = {
    url: classified.url,
    videoUrl: classified.videoUrl || "",
    pairedAudioUrl: classified.pairedAudioUrl || "",
    ext: classified.ext,
    streamType: classified.streamType,
    sourceType: classified.sourceType || classifyMediaSourceType(classified, classified.mime),
    mime: classified.mime,
    size: classified.size,
    itag: classified.itag || "",
    isAudioOnly: Boolean(classified.isAudioOnly),
    isGoogleVideo: Boolean(classified.isGoogleVideo),
    isAdaptiveTrack: Boolean(classified.isAdaptiveTrack),
    requiresAudioMux: Boolean(classified.requiresAudioMux),
    requiresCipherExtraction: Boolean(classified.requiresCipherExtraction),
    videoId: classified.videoId || "",
    fileName: classified.fileName || cdFilename || "",
    tabId: effectiveTabId,
    frameId: details.frameId || 0,
    tabUrl,
    pageTitle: details.pageTitle || "",
    headers: reqHeaders,
    correlationId: generateCorrelationId("netmedia")
  };

  const res = addOrDeduplicateMediaCandidate(effectiveTabId, candidate);
  if (res && res.candidate && (!res.candidate.qualities || res.candidate.qualities.length === 0)) {
    autoProbeManifestQualities(effectiveTabId, res.candidate).catch(() => {});
  }
  if (res && res.candidate && !Number(res.candidate.size) && typeof chrome !== "undefined" && chrome.runtime && chrome.runtime.id) {
    probeMediaSize(effectiveTabId, res.candidate).catch(() => {});
  }
  updateTabBadge(effectiveTabId);
  persistSessionState().catch(() => {});
  notifyPopupMediaUpdated(effectiveTabId);
  return res;
}

function findCorrelatedNetworkResponse(downloadItem) {
  if (!downloadItem || !G.recentDownloadResponses) return null;
  const now = Date.now();
  const urls = [
    normalizeCorrelationUrl(downloadItem.finalUrl || ""),
    normalizeCorrelationUrl(downloadItem.url || ""),
    resolveInitialUrlFromRedirects(downloadItem.finalUrl || downloadItem.url || "")
  ].filter(Boolean);

  for (const u of urls) {
    const meta = G.recentDownloadResponses.get(u);
    if (meta && (now - meta.timestamp) < 60000) {
      return meta;
    }
    const uNoQuery = u.split("?")[0];
    const metaNoQuery = G.recentDownloadResponses.get(uNoQuery);
    if (metaNoQuery && (now - metaNoQuery.timestamp) < 60000) {
      return metaNoQuery;
    }
  }
  return null;
}

// 3. Authoritative Per-Download State Machine & Robust Interception (ADR-0003 & Priority 1 Requirement)
class DownloadStateMachine {
  constructor() {
    this.records = new Map();         // downloadId -> DownloadCorrelationRecord
    this.inFlightOffers = new Map();  // downloadId -> Promise<Result>
  }

  getOrCreateRecord(downloadId, initialItem = {}) {
    const id = Number(downloadId);
    let rec = this.records.get(id);
    if (!rec) {
      rec = {
        downloadId: id,
        url: initialItem.url || "",
        finalUrl: initialItem.finalUrl || initialItem.url || "",
        originalUrl: initialItem.url || "",
        redirectChain: [],
        tabId: Number(initialItem.tabId) || 0,
        frameId: 0,
        filename: initialItem.filename || "",
        suggestedFilename: "",
        mime: initialItem.mime || "",
        contentLength: initialItem.fileSize || initialItem.totalBytes || 0,
        headers: {},
        state: "INIT", // INIT, OFFERING, ACCEPTED, HANDED_OFF, DECLINED, FALLBACK, IGNORED, BYPASS
        stage: "STAGE_INITIALIZATION",
        correlationId: generateCorrelationId("dl"),
        suggestCallback: null,
        wasExplicitLinkClick: false,
        isAttachment: false,
        mechanism: "ORDINARY_LINK",
        createdAt: Date.now(),
        updatedAt: Date.now()
      };
      this.records.set(id, rec);
      if (this.records.size > 200) {
        const oldestKey = this.records.keys().next().value;
        this.records.delete(oldestKey);
      }
    } else {
      if (initialItem.finalUrl) rec.finalUrl = initialItem.finalUrl;
      if (initialItem.url && !rec.url) rec.url = initialItem.url;
      if (initialItem.filename && !rec.filename) rec.filename = initialItem.filename;
      if (initialItem.mime && !rec.mime) rec.mime = initialItem.mime;
      if (initialItem.fileSize) rec.contentLength = initialItem.fileSize;
      else if (initialItem.totalBytes) rec.contentLength = initialItem.totalBytes;
      if (initialItem.tabId && !rec.tabId) rec.tabId = Number(initialItem.tabId) || 0;
      rec.updatedAt = Date.now();
    }
    return rec;
  }

  getRecord(downloadId) {
    return this.records.get(Number(downloadId));
  }

  get(downloadId) {
    return this.getRecord(downloadId);
  }

  removeRecord(downloadId) {
    this.records.delete(Number(downloadId));
    this.inFlightOffers.delete(Number(downloadId));
  }
}

const downloadStateMachine = new DownloadStateMachine();


function exactBase64ByteLength(b64) {
  if (!b64 || typeof b64 !== "string") return 0;
  const clean = b64.replace(/\s+/g, "");
  const len = clean.length;
  if (len === 0) return 0;
  let padding = 0;
  if (clean.endsWith("==")) padding = 2;
  else if (clean.endsWith("=")) padding = 1;
  return Math.max(0, Math.floor((len * 3) / 4) - padding);
}

async function transferBlobToRadium(tabId, blobUrl, filename, mime, correlationId, customTransport = null) {
  let directDataB64 = "";
  let directTotalBytes = 0;
  let directMime = mime || "application/octet-stream";

  // 1a. Direct data: URL parsing (RFC 2397)
  if (blobUrl && blobUrl.startsWith("data:")) {
    try {
      const commaIdx = blobUrl.indexOf(",");
      if (commaIdx >= 0) {
        const metaPart = blobUrl.slice(5, commaIdx);
        const dataPart = blobUrl.slice(commaIdx + 1);
        if (metaPart.includes(";base64")) {
          directDataB64 = dataPart;
          directTotalBytes = exactBase64ByteLength(dataPart);
        } else {
          const decoded = decodeURIComponent(dataPart);
          directTotalBytes = decoded.length;
          directDataB64 = btoa(unescape(encodeURIComponent(decoded)));
        }
        const mimeMatch = metaPart.match(/^([^;]+)/);
        if (mimeMatch) directMime = mimeMatch[1];
      }
    } catch (_) {}
  }

  // 1b. Direct Background Service Worker fetch for blob: URLs (immune to webpage CSP)
  // Stream in bounded 192 KiB slices (~256 KiB Base64) so large blobs never spike memory.
  if (!directDataB64 && blobUrl && blobUrl.startsWith("blob:") && typeof fetch === "function") {
    try {
      const resp = await fetch(blobUrl);
      if (resp && resp.ok) {
        const b = await resp.blob();
        directTotalBytes = b.size;
        if (b.type) directMime = b.type;
        const transferId = "blob-" + Date.now().toString(36) + "-" + Math.random().toString(36).slice(2, 8);
        const startRes = await sendNativeRpc("download.startChunkedTransfer", {
          taskId: transferId,
          filename: filename || "artifact_download",
          totalBytes: directTotalBytes,
          mimeType: directMime,
          correlationId
        }, customTransport);

        if (!startRes || !startRes.accepted) {
          throw new Error((startRes && startRes.reason) || "Chunked transfer rejected by Radium");
        }

        const effectiveTaskId = startRes.taskId || transferId;
        const rawSliceBytes = 196608; // 192 KiB raw -> ~256 KiB Base64 per RPC frame
        let chunkIndex = 0;
        for (let offset = 0; offset < b.size || (b.size === 0 && chunkIndex === 0); offset += rawSliceBytes) {
          const slice = typeof b.slice === "function"
            ? b.slice(offset, Math.min(offset + rawSliceBytes, b.size))
            : b;
          const arrayBuf = await slice.arrayBuffer();
          const bytes = new Uint8Array(arrayBuf);
          let binary = "";
          const subChunk = 32768;
          for (let i = 0; i < bytes.length; i += subChunk) {
            binary += String.fromCharCode.apply(null, bytes.subarray(i, Math.min(i + subChunk, bytes.length)));
          }
          await sendNativeRpc("download.transferChunk", {
            taskId: effectiveTaskId,
            chunkIndex,
            dataBase64: btoa(binary)
          }, customTransport);
          chunkIndex++;
          if (b.size === 0) break;
        }

        const completeRes = await sendNativeRpc("download.completeChunkedTransfer", {
          taskId: effectiveTaskId,
          totalBytes: directTotalBytes
        }, customTransport);

        if (!completeRes || !completeRes.success) {
          throw new Error((completeRes && completeRes.error) || "Complete chunked transfer failed");
        }

        return {
          accepted: true,
          success: true,
          taskId: effectiveTaskId,
          fileName: completeRes.fileName || filename,
          filename: completeRes.fileName || filename
        };
      }
    } catch (_) {}
  }

  if (directDataB64) {
    const transferId = "blob-" + Date.now().toString(36) + "-" + Math.random().toString(36).slice(2, 8);
    const exactBytes = directTotalBytes || exactBase64ByteLength(directDataB64);
    const startRes = await sendNativeRpc("download.startChunkedTransfer", {
      taskId: transferId,
      filename: filename || "artifact_download",
      totalBytes: exactBytes,
      mimeType: directMime,
      correlationId
    }, customTransport);

    if (!startRes || !startRes.accepted) {
      throw new Error((startRes && startRes.reason) || "Chunked transfer rejected by Radium");
    }

    const effectiveTaskId = startRes.taskId || transferId;
    const chunkSize = 262144; // 256 KiB base64 chunk
    let chunkIndex = 0;
    for (let offset = 0; offset < directDataB64.length; offset += chunkSize) {
      const chunkStr = directDataB64.slice(offset, offset + chunkSize);
      await sendNativeRpc("download.transferChunk", {
        taskId: effectiveTaskId,
        chunkIndex,
        dataBase64: chunkStr
      }, customTransport);
      chunkIndex++;
    }

    const completeRes = await sendNativeRpc("download.completeChunkedTransfer", {
      taskId: effectiveTaskId,
      totalBytes: exactBytes
    }, customTransport);

    if (!completeRes || !completeRes.success) {
      throw new Error((completeRes && completeRes.error) || "Complete chunked transfer failed");
    }

    return { accepted: true, success: true, taskId: effectiveTaskId, fileName: completeRes.fileName || filename, filename: completeRes.fileName || filename };
  }

  let resolvedTabId = Number(tabId) || 0;
  if (resolvedTabId <= 0 && typeof chrome !== "undefined" && chrome.tabs && typeof chrome.tabs.query === "function") {
    try {
      if (blobUrl && (blobUrl.startsWith("blob:http://") || blobUrl.startsWith("blob:https://"))) {
        const origin = new URL(blobUrl.replace(/^blob:/i, "")).origin;
        if (origin && origin !== "null") {
          const originTabs = await safeTabsQuery({ url: origin + "/*" });
          if (Array.isArray(originTabs) && originTabs.length > 0) {
            const activeOriginTab = originTabs.find(t => t.active) || originTabs[0];
            if (activeOriginTab && activeOriginTab.id > 0) {
              resolvedTabId = activeOriginTab.id;
            }
          }
        }
      }
      if (resolvedTabId <= 0) {
        const activeTabs = await safeTabsQuery({ active: true, lastFocusedWindow: true });
        if (Array.isArray(activeTabs) && activeTabs[0] && activeTabs[0].id > 0) {
          resolvedTabId = activeTabs[0].id;
        }
      }
    } catch (_) {}
  }

  return new Promise((resolve, reject) => {
    if (!resolvedTabId || resolvedTabId <= 0) {
      return reject(new Error("No tab available for blob data retrieval"));
    }
    if (typeof chrome === "undefined" || !chrome.tabs || typeof chrome.tabs.sendMessage !== "function") {
      return reject(new Error("chrome.tabs.sendMessage not available in environment"));
    }
    chrome.tabs.sendMessage(resolvedTabId, {
      action: "radiumFetchBlobData",
      blobUrl,
      filename,
      correlationId
    }, async (response) => {
      const lastErr = (chrome.runtime && chrome.runtime.lastError) ? chrome.runtime.lastError.message : "";
      if (lastErr || !response || !response.success || !response.dataBase64) {
        return reject(new Error(lastErr || (response && response.error) || "Failed to fetch blob from tab"));
      }
      try {
        const transferId = "blob-" + Date.now().toString(36) + "-" + Math.random().toString(36).slice(2, 8);
        const dataB64 = response.dataBase64;
        const totalBytes = response.size || Math.round(dataB64.length * 0.75);

        const startRes = await sendNativeRpc("download.startChunkedTransfer", {
          taskId: transferId,
          filename: filename || "artifact_download",
          totalBytes,
          mimeType: response.mimeType || mime || "application/octet-stream",
          correlationId
        }, customTransport);

        if (!startRes || !startRes.accepted) {
          return reject(new Error((startRes && startRes.reason) || "Chunked transfer rejected by Radium"));
        }

        const effectiveTaskId = startRes.taskId || transferId;
        const chunkSize = 262144; // 256 KiB base64 chunk
        let chunkIndex = 0;
        for (let offset = 0; offset < dataB64.length; offset += chunkSize) {
          const chunkStr = dataB64.slice(offset, offset + chunkSize);
          await sendNativeRpc("download.transferChunk", {
            taskId: effectiveTaskId,
            chunkIndex,
            dataBase64: chunkStr
          }, customTransport);
          chunkIndex++;
        }

        const completeRes = await sendNativeRpc("download.completeChunkedTransfer", {
          taskId: effectiveTaskId,
          totalBytes
        }, customTransport);

        if (!completeRes || !completeRes.success) {
          return reject(new Error((completeRes && completeRes.error) || "Complete chunked transfer failed"));
        }

        resolve({ accepted: true, taskId: effectiveTaskId, fileName: completeRes.fileName || filename });
      } catch (err) {
        reject(err);
      }
    });
  });
}

function exactBase64ByteLength(b64) {
  if (!b64 || typeof b64 !== "string") return 0;
  const clean = b64.replace(/\s+/g, "");
  const len = clean.length;
  if (len === 0) return 0;
  let padding = 0;
  if (clean.endsWith("==")) padding = 2;
  else if (clean.endsWith("=")) padding = 1;
  return Math.max(0, Math.floor((len * 3) / 4) - padding);
}

async function onDownloadCreatedHandler(
  downloadItem,
  customTransport = null,
  cancelBrowserDownloadFn = null,
  suggestCallback = null,
  phase = "determine"
) {
  if (!downloadItem || (!downloadItem.url && !downloadItem.finalUrl && downloadItem.id === undefined)) {
    if (typeof suggestCallback === "function") try { suggestCallback(); } catch (_) {}
    return { intercepted: false, reason: "INVALID_DOWNLOAD_ITEM" };
  }

  const rec = downloadStateMachine.getOrCreateRecord(downloadItem.id, downloadItem);
  if (typeof suggestCallback === "function") {
    rec.suggestCallback = suggestCallback;
  }

  const invokeSuggest = (suggestPayload) => {
    if (typeof rec.suggestCallback === "function") {
      try { rec.suggestCallback(suggestPayload); } catch (_) {}
      rec.suggestCallback = null;
    }
  };

  // 1. Interception globally disabled check
  if (!G.enableCapture) {
    rec.state = "IGNORED";
    invokeSuggest();
    return { intercepted: false, reason: "CAPTURE_DISABLED" };
  }

  // 2. Alt-key bypass check
  if (consumeBypassIfActive(rec.tabId || downloadItem.tabId, downloadItem)) {
    rec.state = "BYPASS";
    invokeSuggest();
    logPipelineStage(rec.correlationId, "DOWNLOAD_BYPASSED_BY_USER", { downloadId: rec.downloadId, url: rec.url });
    return { intercepted: false, reason: "BYPASS_MODIFIER_ACTIVE" };
  }

  const targetUrl = downloadItem.finalUrl || downloadItem.url || rec.finalUrl || rec.url;
  rec.finalUrl = targetUrl;
  const isBlob = targetUrl.startsWith("blob:");
  const isData = targetUrl.startsWith("data:");
  const isInternal = downloadItem.byExtensionId || targetUrl.startsWith("chrome-extension:") || targetUrl.startsWith("chrome:") || targetUrl.startsWith("brave:");
  const isWebBlob = targetUrl.startsWith("blob:http://") || targetUrl.startsWith("blob:https://") || targetUrl.startsWith("blob:null/");

  // 3. Extension-internal URLs must stay in browser memory without disrupting user gestures.
  if (isInternal) {
    rec.state = "IGNORED";
    invokeSuggest();
    if (!customTransport && typeof chrome !== "undefined" && chrome.downloads && typeof chrome.downloads.resume === "function" && downloadItem.id !== undefined) {
      try { chrome.downloads.resume(downloadItem.id, () => { if (chrome.runtime) void chrome.runtime.lastError; }); } catch (_) {}
    }
    const mechanism = "BROWSER_INTERNAL_OR_EXTENSION";
    logPipelineStage(rec.correlationId, "DOWNLOAD_DELEGATED_TO_BROWSER", {
      downloadId: rec.downloadId,
      mechanism,
      stage: "STAGE_DELEGATION",
      filename: downloadItem.filename,
      url: targetUrl.slice(0, 64),
      reason: "URL_IS_INTERNAL_OR_EXTENSION_TRANSFERRING_VIA_BROWSER"
    });
    logPipelineStage(rec.correlationId, "DELEGATED_TO_BROWSER", {
      downloadId: rec.downloadId,
      mechanism,
      stage: "STAGE_DELEGATION",
      filename: downloadItem.filename,
      url: targetUrl.slice(0, 64),
      reason: "URL_IS_INTERNAL_OR_EXTENSION_TRANSFERRING_VIA_BROWSER"
    });
    return { intercepted: false, reason: "BROWSER_INTERNAL_PAGE", mechanism };
  }

  // 4. In Chromium/Brave/Edge, onCreated fires before onDeterminingFilename.
  // Defer to onDeterminingFilename (which holds suggest() synchronously) without calling pause() prematurely,
  // because pausing in onCreated can stall or prevent onDeterminingFilename from firing for redirects/dynamic URLs.
  if (phase === "created") {
    if (typeof chrome !== "undefined" && chrome.downloads && chrome.downloads.onDeterminingFilename) {
      return { intercepted: false, reason: "DEFERRED_TO_FILENAME_DETERMINATION" };
    }
  }

  // 5. Deduplication & State Synchronization: if an offer for this exact downloadId is currently in flight, await it!
  if (downloadStateMachine.inFlightOffers.has(rec.downloadId)) {
    try {
      const existingRes = await downloadStateMachine.inFlightOffers.get(rec.downloadId);
      if (!existingRes || !existingRes.intercepted) {
        invokeSuggest();
      }
      return existingRes;
    } catch (_) {
      invokeSuggest();
      return { intercepted: false, reason: "ALREADY_HANDLED" };
    }
  }

  // If already accepted and handed off to Radium:
  if (rec.state === "HANDED_OFF" || rec.state === "ACCEPTED") {
    return { intercepted: true, reason: "ALREADY_ACCEPTED", taskId: rec.taskId };
  }
  if (rec.state === "DECLINED" || rec.state === "FALLBACK" || rec.state === "IGNORED") {
    invokeSuggest();
    return { intercepted: false, reason: rec.state };
  }

  // 6. Gather all correlation metadata across click, network response headers, and redirect chains
  const netMeta = findCorrelatedNetworkResponse(downloadItem);
  let effectiveTabId = downloadItem.tabId || (netMeta && netMeta.tabId) || rec.tabId || 0;

  const clickedInfo = findCorrelatedClick(effectiveTabId, downloadItem);
  if (effectiveTabId <= 0 && clickedInfo && clickedInfo.tabId > 0) {
    effectiveTabId = clickedInfo.tabId;
  }

  // Resolve effectiveTabId synchronously from tabUrlMap or only query tabs when a web blob needs tab context
  if (effectiveTabId <= 0 && isWebBlob && typeof chrome !== "undefined" && chrome.tabs && typeof chrome.tabs.query === "function") {
    try {
      let originPattern = "";
      try {
        const stripped = targetUrl.replace(/^blob:/i, "");
        const origin = new URL(stripped).origin;
        if (origin && origin !== "null") originPattern = origin + "/*";
      } catch (_) {}
      if (originPattern) {
        const originTabs = await safeTabsQuery({ url: originPattern });
        if (Array.isArray(originTabs) && originTabs.length > 0) {
          const activeOriginTab = originTabs.find(t => t.active) || originTabs[0];
          if (activeOriginTab && activeOriginTab.id > 0) {
            effectiveTabId = activeOriginTab.id;
          }
        }
      }
      if (effectiveTabId <= 0) {
        const activeTabs = await safeTabsQuery({ active: true, lastFocusedWindow: true });
        if (Array.isArray(activeTabs) && activeTabs[0] && activeTabs[0].id > 0) {
          effectiveTabId = activeTabs[0].id;
        }
      }
    } catch (_) {}
  }
  rec.tabId = effectiveTabId;

  rec.originalUrl = (clickedInfo && clickedInfo.url) ||
                    (netMeta && netMeta.originalUrl) ||
                    resolveInitialUrlFromRedirects(downloadItem.url || targetUrl) ||
                    downloadItem.url || targetUrl;

  const pageReferrer = downloadItem.referrer ||
                       (clickedInfo ? clickedInfo.referrer : "") ||
                       (netMeta ? netMeta.tabUrl : "") ||
                       (rec.tabId && G.tabUrlMap && G.tabUrlMap.get(rec.tabId)) || "";

  const clickCorr = (clickedInfo && clickedInfo.correlationId &&
                     (!clickedInfo._consumedByDownloadId || clickedInfo._consumedByDownloadId === rec.downloadId))
                    ? clickedInfo.correlationId : "";
  if (clickCorr && clickedInfo) clickedInfo._consumedByDownloadId = rec.downloadId;

  const netCorr = (!clickCorr && netMeta && netMeta.correlationId &&
                   (!netMeta._consumedByDownloadId || netMeta._consumedByDownloadId === rec.downloadId))
                  ? netMeta.correlationId : "";
  if (netCorr && netMeta) netMeta._consumedByDownloadId = rec.downloadId;

  rec.correlationId = clickCorr || netCorr || rec.correlationId;

  // Build redirect chain representation
  const chain = [];
  let curr = rec.originalUrl;
  if (G.redirectChainMap) {
    while (curr && G.redirectChainMap.has(normalizeCorrelationUrl(curr)) && chain.length < 10) {
      const nextHop = G.redirectChainMap.get(normalizeCorrelationUrl(curr));
      if (!nextHop || chain.includes(nextHop)) break;
      chain.push(nextHop);
      curr = nextHop;
    }
  }
  rec.redirectChain = chain;

  const rawFilename = downloadItem.filename ||
                      (netMeta && netMeta.filename) ||
                      (clickedInfo && clickedInfo.filename) ||
                      (typeof extractFilenameFromUrlQuery === "function" ? extractFilenameFromUrlQuery(targetUrl) : "") || "";
  const cleanFilename = sanitizeFilename(rawFilename ? rawFilename.split(/[/\\]/).pop() : "");
  rec.suggestedFilename = cleanFilename;

  const mime = ((downloadItem.mime || (netMeta && netMeta.mime) || "").split(";")[0]).trim().toLowerCase();
  rec.mime = mime;
  const fileSize = downloadItem.fileSize || downloadItem.totalBytes || (netMeta && netMeta.size) || 0;
  rec.contentLength = fileSize;
  const isAttachment = Boolean(netMeta && netMeta.isAttachment);
  rec.isAttachment = isAttachment;
  const wasExplicitLinkClick = Boolean(clickedInfo);
  rec.wasExplicitLinkClick = wasExplicitLinkClick;

  const isFrame = Boolean(downloadItem.tabId === -1 || (clickedInfo && clickedInfo.isFrame));
  const hasRedirectHop = Boolean((downloadItem.finalUrl && downloadItem.url && downloadItem.finalUrl !== downloadItem.url) || chain.length > 0);
  rec.mechanism = classifyDownloadMechanism({
    url: downloadItem.url,
    finalUrl: downloadItem.finalUrl,
    downloadItem,
    netMeta,
    clickedInfo,
    isFrame,
    hasRedirectHop,
    filenameFromContentDisposition: Boolean(netMeta && netMeta.filename)
  });

  // 7. Check eligibility with unified isDownloadEligible
  logPipelineStage(rec.correlationId, "BROWSER_DOWNLOAD_OBSERVED", {
    downloadId: rec.downloadId,
    url: targetUrl,
    filename: cleanFilename,
    fileSize,
    mime,
    mechanism: rec.mechanism,
    stage: "OBSERVED"
  });

  if (!customTransport) refreshNativeCaptureSettings().catch(() => {});
  const eligibility = isDownloadEligible({
    url: downloadItem.url,
    finalUrl: targetUrl,
    filename: cleanFilename,
    mime,
    fileSize,
    isAttachment,
    wasExplicitLinkClick,
    hasDownloadAttr: Boolean(clickedInfo && clickedInfo.hasDownloadAttr),
    tabUrl: pageReferrer,
    phase
  });

  logPipelineStage(rec.correlationId, "DOWNLOAD_CLASSIFIED", {
    downloadId: rec.downloadId,
    eligible: eligibility.eligible,
    reason: eligibility.reason,
    filename: cleanFilename,
    mime,
    stage: "CLASSIFIED"
  });

  if (!eligibility.eligible) {
    rec.state = "IGNORED";
    invokeSuggest();
    if (!customTransport && typeof chrome !== "undefined" && chrome.downloads && typeof chrome.downloads.resume === "function" && downloadItem.id !== undefined) {
      try { chrome.downloads.resume(downloadItem.id, () => { if (chrome.runtime) void chrome.runtime.lastError; }); } catch (_) {}
    }
    logPipelineStage(rec.correlationId, "DOWNLOAD_SKIPPED_NOT_ELIGIBLE", {
      downloadId: rec.downloadId,
      url: targetUrl,
      reason: eligibility.reason,
      mechanism: rec.mechanism
    });
    return { intercepted: false, reason: eligibility.reason };
  }

  // 8. In Chromium/Brave, pause the browser download shelf so no bytes transfer while dialog is showing!
  // CRITICAL: We hold the onDeterminingFilename suggestCallback until the user makes a choice or fallback occurs.
  // Calling suggest() prematurely allows Chromium to start writing bytes to disk in the browser's download shelf.
  if (!customTransport && typeof chrome !== "undefined" && chrome.downloads && typeof chrome.downloads.pause === "function" && downloadItem.id !== undefined) {
    try { chrome.downloads.pause(downloadItem.id, () => { if (chrome.runtime) void chrome.runtime.lastError; }); } catch (_) {}
  }

  // 9. Execute Offer Flow with safe handoff & browser fallback
  rec.state = "PROMPT_REQUESTED";
  logPipelineStage(rec.correlationId, "PROMPT_REQUESTED", {
    downloadId: rec.downloadId,
    url: targetUrl,
    filename: cleanFilename,
    fileSize,
    mechanism: rec.mechanism,
    stage: "PROMPT_REQUESTED"
  });
  logPipelineStage(rec.correlationId, "DOWNLOAD_OFFER_INITIATED", {
    downloadId: rec.downloadId,
    url: targetUrl,
    originalUrl: rec.originalUrl,
    filename: cleanFilename,
    fileSize,
    mime,
    wasExplicitLinkClick,
    isAttachment,
    mechanism: rec.mechanism,
    stage: "STAGE_ELIGIBILITY"
  });

  const offerAction = async () => {
    try {
      // Collect request headers and session cookies
      const recentHeaders = findRecentRequestHeadersForUrl(targetUrl);
      const netHeaders = Object.assign({}, (netMeta && netMeta.headers) || {});
      try {
        const targetOrigin = new URL(targetUrl).origin;
        const netOrigin = netMeta && netMeta.url ? new URL(netMeta.url).origin : "";
        if (targetOrigin && netOrigin && targetOrigin !== netOrigin) {
          for (const k of Object.keys(netHeaders)) {
            const kl = k.toLowerCase();
            if (kl === "cookie" || kl === "authorization" || kl === "proxy-authorization") {
              delete netHeaders[k];
            }
          }
        }
      } catch (_) {}
      const headers = Object.assign({}, recentHeaders, netHeaders, downloadItem.headers || {});
      if (pageReferrer && !headers.Referer && !headers.referer) {
        headers.Referer = pageReferrer;
      }
      const cookieHeader = await collectCookiesForDownload(targetUrl, pageReferrer, downloadItem.url || "");
      if (cookieHeader && !headers.Cookie && !headers.cookie) {
        headers.Cookie = cookieHeader;
      }
      if (typeof navigator !== "undefined" && navigator.userAgent && !headers["User-Agent"] && !headers["user-agent"]) {
        headers["User-Agent"] = navigator.userAgent;
      }
      rec.headers = headers;

      logPipelineStage(rec.correlationId, "NATIVE_OFFER_SENT", {
        downloadId: rec.downloadId,
        url: targetUrl,
        filename: cleanFilename,
        fileSize,
        mechanism: rec.mechanism
      });
      logPipelineStage(rec.correlationId, "DOWNLOAD_OFFER_SENT", {
        url: targetUrl,
        filename: cleanFilename,
        fileSize,
        mechanism: rec.mechanism,
        stage: "STAGE_NATIVE_RPC"
      });

      let result;
      if (isBlob || isData) {
        logPipelineStage(rec.correlationId, isData ? "DATA_URL_TRANSFER_INITIATED" : "BLOB_CHUNKED_TRANSFER_INITIATED", {
          downloadId: rec.downloadId,
          tabId: effectiveTabId,
          url: targetUrl.slice(0, 80),
          filename: cleanFilename
        });
        result = await transferBlobToRadium(effectiveTabId, targetUrl, cleanFilename, mime, rec.correlationId, customTransport);
      } else {
        const postInfo = consumeCapturedPostBody(targetUrl) || consumeCapturedPostBody(rec.originalUrl);
        const offerPayload = {
          url: targetUrl,
          originalUrl: rec.originalUrl,
          filename: cleanFilename,
          fileSize: fileSize > 0 ? fileSize : 0,
          mime,
          tabUrl: pageReferrer,
          bypassModifier: false,
          correlationId: rec.correlationId,
          clientClickTime: (rec.clickedInfo && rec.clickedInfo.clickTime) ? rec.clickedInfo.clickTime : Date.now(),
          headers,
          autoStart: false // Browser intercepted downloads must NEVER start transferring silently!
        };
        if (postInfo && postInfo.post) {
          offerPayload.post = postInfo.post;
          offerPayload.postType = postInfo.postType;
        }
        result = await sendNativeRpc("download.offer", offerPayload, customTransport);
      }

      logPipelineStage(rec.correlationId, "NATIVE_OFFER_RESPONSE", {
        downloadId: rec.downloadId,
        accepted: result ? Boolean(result.accepted) : false,
        taskId: result ? (result.taskId || "") : ""
      });

      if (result && result.accepted) {
        rec.state = "PROMPT_SHOWN";
        rec.taskId = result.taskId;

        logPipelineStage(rec.correlationId, "PROMPT_SHOWN", {
          downloadId: rec.downloadId,
          taskId: result.taskId,
          fileName: result.fileName || cleanFilename,
          stage: "PROMPT_SHOWN"
        });
        logPipelineStage(rec.correlationId, "NEW_DOWNLOAD_DIALOG_REQUESTED", {
          downloadId: rec.downloadId,
          taskId: result.taskId,
          fileName: result.fileName || cleanFilename
        });
        logPipelineStage(rec.correlationId, "NEW_DOWNLOAD_DIALOG_SHOWN", {
          downloadId: rec.downloadId,
          taskId: result.taskId,
          fileName: result.fileName || cleanFilename
        });
        logPipelineStage(rec.correlationId, "DOWNLOAD_OFFER_ACCEPTED", {
          downloadId: rec.downloadId,
          taskId: result.taskId,
          fileName: result.fileName || cleanFilename,
          mechanism: rec.mechanism,
          stage: "STAGE_DESKTOP_ACCEPTANCE"
        });
        logPipelineStage(rec.correlationId, "DOWNLOAD_ACCEPTED_BY_RADIUM", {
          downloadId: rec.downloadId,
          taskId: result.taskId,
          fileName: result.fileName || cleanFilename,
          mechanism: rec.mechanism,
          stage: "STAGE_DESKTOP_ACCEPTANCE"
        });

        // Record target & original URLs in handled set with timestamp
        if (!G.handledDownloadUrls || !(G.handledDownloadUrls instanceof Map)) {
          G.handledDownloadUrls = new Map();
        }
        G.handledDownloadUrls.set(normalizeCorrelationUrl(targetUrl), Date.now());
        G.handledDownloadUrls.set(normalizeCorrelationUrl(rec.originalUrl), Date.now());

        // Hand off to Radium: cancel browser download cleanly and immediately now that Radium has accepted the task
        // and is presenting the Win32 New Download dialog on the desktop.
        rec.state = "HANDED_OFF";
        logPipelineStage(rec.correlationId, "BROWSER_HANDOFF", {
          downloadId: rec.downloadId,
          taskId: rec.taskId,
          status: "HANDED_OFF_TO_RADIUM"
        });
        logPipelineStage(rec.correlationId, "HANDED_OFF", {
          downloadId: rec.downloadId,
          taskId: rec.taskId,
          status: "HANDED_OFF_TO_RADIUM"
        });

        // Cancel browser download shelf cleanly.
        // Cancel browser download shelf cleanly without activating browser shelf.
        rec.suggestCallback = null;

        if (cancelBrowserDownloadFn) {
          try {
            await cancelBrowserDownloadFn(downloadItem.id);
          } catch (cancelErr) {
            logPipelineStage(rec.correlationId, "BROWSER_CANCEL_ERROR_RECOVERED", {
              downloadId: downloadItem.id,
              error: cancelErr ? cancelErr.message : String(cancelErr)
            });
          }
        } else if (typeof chrome !== "undefined" && chrome.downloads && chrome.downloads.cancel) {
          // Retry cancel without resuming in browser (calling resume causes Brave to download a duplicate copy!)
          const tryCancel = (retries = 4) => {
            chrome.downloads.cancel(downloadItem.id, () => {
              const err = (chrome.runtime && chrome.runtime.lastError) ? chrome.runtime.lastError.message : "";
              if (err && retries > 0) {
                setTimeout(() => tryCancel(retries - 1), 50);
              } else if (typeof chrome.downloads.erase === "function") {
                chrome.downloads.erase({ id: downloadItem.id }, () => {
                  if (chrome.runtime) void chrome.runtime.lastError;
                });
              }
            });
          };
          tryCancel();
        }

        return { intercepted: true, taskId: rec.taskId, fileName: result.fileName || cleanFilename, correlationId: rec.correlationId };
      }

      // Radium declined: allow native browser download to continue seamlessly
      rec.state = "BROWSER_FALLBACK";
      logPipelineStage(rec.correlationId, "FALLBACK", {
        downloadId: rec.downloadId,
        reason: (result && result.reason) || "DECLINED_BY_DESKTOP"
      });
      logPipelineStage(rec.correlationId, "DOWNLOAD_OFFER_REJECTED", {
        downloadId: rec.downloadId,
        reason: (result && result.reason) || "DECLINED_BY_DESKTOP",
        mechanism: rec.mechanism,
        stage: "STAGE_DESKTOP_ACCEPTANCE"
      });
      logPipelineStage(rec.correlationId, "DOWNLOAD_DECLINED_BY_RADIUM", {
        downloadId: rec.downloadId,
        reason: (result && result.reason) || "DECLINED_BY_DESKTOP",
        mechanism: rec.mechanism,
        stage: "STAGE_DESKTOP_ACCEPTANCE"
      });
      invokeSuggest({ filename: cleanFilename });
      if (!customTransport && typeof chrome !== "undefined" && chrome.downloads && typeof chrome.downloads.resume === "function" && downloadItem.id !== undefined) {
        try { chrome.downloads.resume(downloadItem.id, () => { if (chrome.runtime) void chrome.runtime.lastError; }); } catch (_) {}
      }
      return { intercepted: false, fallbackToBrowser: true, reason: (result && result.reason) || "DECLINED_BY_DESKTOP", mechanism: rec.mechanism, correlationId: rec.correlationId };

    } catch (err) {
      // Radium unreachable or RPC error: resume native browser download safely
      rec.state = "BROWSER_FALLBACK";
      logPipelineStage(rec.correlationId, "FALLBACK", {
        downloadId: rec.downloadId,
        error: err ? err.message : String(err),
        mechanism: rec.mechanism
      });
      logPipelineStage(rec.correlationId, "INTERCEPTION_FAILED", {
        downloadId: rec.downloadId,
        error: err ? err.message : String(err),
        mechanism: rec.mechanism,
        stage: "STAGE_FAILURE_RECOVERY"
      });
      logPipelineStage(rec.correlationId, "DOWNLOAD_FALLBACK_TO_BROWSER", {
        downloadId: rec.downloadId,
        error: err ? err.message : String(err),
        mechanism: rec.mechanism,
        stage: "STAGE_FAILURE_RECOVERY"
      });
      invokeSuggest({ filename: cleanFilename });
      if (!customTransport && typeof chrome !== "undefined" && chrome.downloads && typeof chrome.downloads.resume === "function" && downloadItem.id !== undefined) {
        try { chrome.downloads.resume(downloadItem.id, () => { if (chrome.runtime) void chrome.runtime.lastError; }); } catch (_) {}
      }
      return { intercepted: false, fallbackToBrowser: true, error: err ? err.message : String(err), correlationId: rec.correlationId };
    } finally {
      downloadStateMachine.inFlightOffers.delete(rec.downloadId);
    }
  };

  const offerPromise = offerAction();
  downloadStateMachine.inFlightOffers.set(rec.downloadId, offerPromise);
  return await offerPromise;
}

// 4. Submit a detected video or stream candidate to Radium with explicit 5-way typed source handling (Defect B fix)
async function submitMediaCandidateToRadium(candidate, options = {}, customTransport = null, browserDownloadFn = null) {
  if (!candidate || typeof candidate !== "object") {
    throw new Error("Invalid media candidate");
  }

  const correlationId = options.correlationId || candidate.correlationId || generateCorrelationId("stream");
  let sourceType = candidate.sourceType || classifyMediaSourceType(candidate, candidate.mime, candidate.cachedManifestBody);

  // 5. Unsupported or unresolved media source must fail fast with a clear error
  if (sourceType === SourceType.UNSUPPORTED || candidate.isDrm || candidate.drmProtected) {
    const defaultMsg = (candidate.isDrm || candidate.drmProtected)
      ? "DRM protected streams are unsupported"
      : "Unsupported or unresolved media source";
    const err = new Error(candidate.errorMessage || defaultMsg);
    logPipelineStage(correlationId, "MEDIA_SUBMIT_REJECTED", {
      reason: err.message,
      url: candidate.url || ""
    });
    throw err;
  }

  // Resolve selected video quality (from Popup quality dropdown, Video Overlay dropdown, or options.qualityId)
  const qualitiesList = Array.isArray(candidate.qualities) ? candidate.qualities : [];
  let chosenQuality = options.selectedQuality || null;
  const reqQ = String(options.qualityId || options.resolution || "").toLowerCase();
  if (!chosenQuality && qualitiesList.length > 0) {
    if (reqQ && reqQ !== "best" && reqQ !== "auto") {
      chosenQuality = qualitiesList.find(q =>
        String(q.id || "").toLowerCase() === reqQ ||
        String(q.resolution || "").toLowerCase() === reqQ ||
        String(q.videoFilter || "").toLowerCase() === reqQ
      ) || qualitiesList.find(q =>
        (reqQ.includes("1080") && String(q.resolution || "").toLowerCase().includes("1080")) ||
        (reqQ.includes("720") && String(q.resolution || "").toLowerCase().includes("720")) ||
        (reqQ.includes("480") && String(q.resolution || "").toLowerCase().includes("480")) ||
        (reqQ.includes("360") && String(q.resolution || "").toLowerCase().includes("360"))
      ) || null;
    }
    if (!chosenQuality) {
      chosenQuality = qualitiesList.find(q => !q.isAudioOnly && String(q.resolution || "").toLowerCase().includes("1080")) ||
                      qualitiesList.find(q => !q.isAudioOnly) ||
                      qualitiesList[0];
    }
  }

  const effectiveVideoUrl = chosenQuality
    ? (chosenQuality.videoUrl || "")
    : (candidate.videoUrl || "");
  const effectiveAudioUrl = (chosenQuality && chosenQuality.pairedAudioUrl !== undefined)
    ? chosenQuality.pairedAudioUrl
    : (candidate.pairedAudioUrl || "");
  const effectiveRequiresCipher = (chosenQuality && chosenQuality.requiresCipherExtraction !== undefined)
    ? Boolean(chosenQuality.requiresCipherExtraction)
    : Boolean(candidate.requiresCipherExtraction);
  const effectiveVideoFilter = (options.videoFilter && options.videoFilter !== "best")
    ? options.videoFilter
    : ((chosenQuality && chosenQuality.videoFilter) ? chosenQuality.videoFilter : (options.videoFilter || "best"));
  const effectiveResolution = (chosenQuality && chosenQuality.resolution)
    ? chosenQuality.resolution
    : (options.resolution || candidate.resolution || "");

  // Sanitize cachedManifestBody: ONLY pass actual HLS (#EXTM3U) or DASH (<MPD) manifest text!
  // Never pass a YouTube JSON descriptor inside cachedManifestBody.
  let validCachedManifest = "";
  let extractorJson = candidate.extractorJson || "";
  if (candidate.cachedManifestBody) {
    if (sourceType === SourceType.HLS_MANIFEST && isValidHlsManifestText(candidate.cachedManifestBody)) {
      validCachedManifest = candidate.cachedManifestBody;
    } else if (sourceType === SourceType.DASH_MANIFEST && isValidDashManifestText(candidate.cachedManifestBody)) {
      validCachedManifest = candidate.cachedManifestBody;
    } else if (candidate.cachedManifestBody.trimStart().startsWith("{") && !extractorJson) {
      extractorJson = candidate.cachedManifestBody;
    }
  }

  if (sourceType === SourceType.YOUTUBE_EXTRACTION) {
    let baseDesc = {};
    if (extractorJson) {
      try { baseDesc = JSON.parse(extractorJson) || {}; } catch (_) { baseDesc = {}; }
    }
    const updatedDesc = Object.assign({}, baseDesc, {
      radiumType: "YOUTUBE_STREAM",
      sourceType: SourceType.YOUTUBE_EXTRACTION,
      videoId: candidate.videoId || baseDesc.videoId || extractYouTubeVideoId(candidate.url || candidate.tabUrl || ""),
      title: options.pageTitle || candidate.pageTitle || baseDesc.title || "youtube_video",
      watchUrl: candidate.tabUrl || baseDesc.watchUrl || candidate.url,
      resolution: effectiveResolution || baseDesc.resolution || "Auto",
      videoUrl: effectiveVideoUrl || (!chosenQuality && candidate.isGoogleVideo ? candidate.url : ""),
      audioUrl: effectiveAudioUrl,
      videoFilter: effectiveVideoFilter,
      requiresCipherExtraction: effectiveRequiresCipher,
      qualities: qualitiesList,
      selectedQuality: chosenQuality,
      selectedItag: (chosenQuality && chosenQuality.itag) ? chosenQuality.itag : 0
    });
    extractorJson = JSON.stringify(updatedDesc);
  }

  let effectiveStreamType = "HLS";
  if (sourceType === SourceType.HLS_MANIFEST) {
    effectiveStreamType = "HLS";
  } else if (sourceType === SourceType.DASH_MANIFEST) {
    effectiveStreamType = "DASH";
  } else if (sourceType === SourceType.YOUTUBE_EXTRACTION) {
    effectiveStreamType = "YOUTUBE";
  } else if (sourceType === SourceType.DIRECT_PROGRESSIVE) {
    effectiveStreamType = "HTTP_FILE";
  }

  if (sourceType === SourceType.YOUTUBE_EXTRACTION || candidate.streamType === "YOUTUBE" ||
      isYouTubeWatchOrShortsUrl(candidate.url || "") || isYouTubeWatchOrShortsUrl(candidate.tabUrl || "") ||
      (candidate.url && (candidate.url.includes("googlevideo.com") || candidate.url.includes("videoplayback")))) {
    effectiveStreamType = "YOUTUBE";
    sourceType = SourceType.YOUTUBE_EXTRACTION;
  }

  const defaultExt = (chosenQuality && chosenQuality.ext)
    ? chosenQuality.ext
    : ((sourceType === SourceType.DIRECT_PROGRESSIVE && candidate.ext) ? candidate.ext : "mp4");

  let targetManifestUrl = candidate.url;
  if (sourceType === SourceType.YOUTUBE_EXTRACTION) {
    const isRawGoogleVideo = (candidate.url && (candidate.url.includes("googlevideo.com") || candidate.url.includes("videoplayback")));
    targetManifestUrl = (!isRawGoogleVideo && candidate.url)
      ? candidate.url
      : ((candidate.tabUrl && !candidate.tabUrl.includes("googlevideo.com"))
          ? candidate.tabUrl
          : (candidate.videoId ? `https://www.youtube.com/watch?v=${candidate.videoId}` : candidate.url));
  } else if (sourceType === SourceType.HLS_MANIFEST && chosenQuality && chosenQuality.variantUrl && !validCachedManifest) {
    targetManifestUrl = chosenQuality.variantUrl;
  } else if (sourceType === SourceType.DIRECT_PROGRESSIVE && effectiveVideoUrl) {
    targetManifestUrl = effectiveVideoUrl;
  }

  let baseTitle = options.pageTitle || candidate.pageTitle || candidate.fileName || "";
  // Strip any old bracketed resolution tag (e.g. [360p], [480p], [720p]) so quality upgrades are clean
  baseTitle = baseTitle.replace(/\s*\[\s*\d{3,4}p[_\w]*\s*\]/gi, "").trim();
  if (effectiveResolution && effectiveResolution !== "Auto" && qualitiesList.length > 1) {
    baseTitle = `${baseTitle} [${effectiveResolution}]`.trim();
  }

  let effectiveFileName = candidate.fileName || "";
  if (!effectiveFileName || effectiveFileName === "video.mp4" || effectiveFileName === "video") {
    effectiveFileName = baseTitle ? `${baseTitle}.${defaultExt}` : "";
  }
  if (effectiveFileName) {
    effectiveFileName = effectiveFileName.replace(/\s*\[\s*\d{3,4}p[_\w]*\s*\]/gi, "").trim();
    const suffix = effectiveFileName.match(/\.([a-zA-Z0-9]+)$/);
    if (!suffix || /^\d+$/.test(suffix[1])) {
      const stem = suffix ? effectiveFileName.slice(0, -suffix[0].length) : effectiveFileName;
      effectiveFileName = `${stem || "video"}.${defaultExt}`;
    }
    if (effectiveResolution && effectiveResolution !== "Auto" && !effectiveFileName.includes(`[${effectiveResolution}]`)) {
      const extM = effectiveFileName.match(/\.([a-zA-Z0-9]+)$/);
      const curExt = extM ? extM[1] : defaultExt;
      const fStem = extM ? effectiveFileName.slice(0, -extM[0].length) : effectiveFileName;
      effectiveFileName = `${fStem} [${effectiveResolution}].${curExt}`;
    }
  }

  const headers = Object.assign({}, candidate.headers || {});
  if (!headers.Referer && !headers.referer) {
    if (candidate.referer) headers.Referer = candidate.referer;
    else if (candidate.tabUrl) headers.Referer = candidate.tabUrl;
  }
  if (!headers["User-Agent"] && !headers["user-agent"] && typeof navigator !== "undefined" && navigator.userAgent) {
    headers["User-Agent"] = navigator.userAgent;
  }
  const isYtTarget = (sourceType === SourceType.YOUTUBE_EXTRACTION || sourceType === "YOUTUBE" || effectiveStreamType === "YOUTUBE" || isYouTubeWatchOrShortsUrl(targetManifestUrl));
  if (!headers.Cookie && !headers.cookie && isYtTarget) {
    const videoId = candidate.videoId || extractYouTubeVideoId(targetManifestUrl);
    const cachedCookies = youtubeCookieCache.get(videoId);
    if (cachedCookies && cachedCookies.expiresAt > Date.now()) {
      headers.Cookie = cachedCookies.value;
    } else if (cachedCookies) {
      youtubeCookieCache.delete(videoId);
    }
  }
  // Keep the click-to-task handoff immediate. YouTube cookies are collected by
  // the navigation prewarm; other media retains the existing per-submit lookup.
  if (!headers.Cookie && !headers.cookie && !isYtTarget && typeof collectCookiesForDownload === "function") {
    try {
      const cookieHeader = await collectCookiesForDownload(targetManifestUrl, candidate.referer || candidate.tabUrl || "");
      if (cookieHeader) headers.Cookie = cookieHeader;
    } catch (_) {}
  }

  const params = {
    candidateId: candidate.candidateId || "",
    correlationId,
    streamType: effectiveStreamType,
    sourceType,
    manifestUrl: targetManifestUrl,
    url: targetManifestUrl,
    watchUrl: (candidate.tabUrl && !candidate.tabUrl.includes("googlevideo.com"))
      ? candidate.tabUrl
      : (candidate.videoId ? `https://www.youtube.com/watch?v=${candidate.videoId}` : ""),
    videoUrl: effectiveVideoUrl,
    pairedAudioUrl: effectiveAudioUrl,
    videoId: candidate.videoId || "",
    resolution: effectiveResolution,
    qualityId: (chosenQuality && chosenQuality.id) ? chosenQuality.id : (options.qualityId || ""),
    itag: (chosenQuality && chosenQuality.itag) ? chosenQuality.itag : 0,
    selectedItag: (chosenQuality && chosenQuality.itag) ? chosenQuality.itag : 0,
    requiresCipherExtraction: effectiveRequiresCipher,
    extractorJson,
    pageTitle: baseTitle,
    fileName: effectiveFileName,
    tabUrl: candidate.tabUrl || "",
    outputFormat: (options.audioOnly || (chosenQuality && chosenQuality.isAudioOnly))
      ? (options.outputFormat || (defaultExt === "mp3" || defaultExt === "m4a" ? defaultExt : "m4a"))
      : (options.outputFormat || defaultExt),
    videoFilter: (options.audioOnly || (chosenQuality && chosenQuality.isAudioOnly)) ? "none" : effectiveVideoFilter,
    audioFilter: options.videoOnly ? "none" : (options.audioFilter || (chosenQuality && chosenQuality.isAudioOnly ? "best" : "all")),
    subtitleFilter: options.subtitleFilter || "all",
    customKeyHex: options.customKeyHex || "",
    cachedManifestBody: validCachedManifest || (isYtTarget ? extractorJson : "") || "",
    autoStart: (options.autoStart !== undefined) ? Boolean(options.autoStart) : false,
    clientClickTime: options.clickTime || Date.now(),
    headers
  };

  logPipelineStage(correlationId, "MEDIA_SUBMIT_INITIATED", {
    candidateId: params.candidateId,
    streamType: effectiveStreamType,
    sourceType,
    url: candidate.url,
    hasManifestBody: Boolean(validCachedManifest),
    hasExtractorJson: Boolean(extractorJson)
  });

  try {
    const res = await sendNativeRpc("stream.add", params, customTransport);
    candidate.handoffStatus = "Queued in Radium";
    if (res && typeof res === "object") {
      res.taskType = res.taskType || sourceType;
    }
    return res;
  } catch (err) {
    const isDirectFile = sourceType === SourceType.DIRECT_PROGRESSIVE && !isWebpageWatchUrl(candidate.url);
    if (isDirectFile) {
      if (browserDownloadFn) {
        await browserDownloadFn({ url: candidate.url });
        candidate.handoffStatus = "Browser Fallback";
        return { accepted: false, fallbackToBrowser: true, url: candidate.url };
      } else if (typeof chrome !== "undefined" && chrome.downloads && chrome.downloads.download) {
        try {
          Promise.resolve(chrome.downloads.download({ url: candidate.url }, () => {
            if (chrome.runtime) void chrome.runtime.lastError;
          })).catch(() => {});
        } catch (_) {}
        candidate.handoffStatus = "Browser Fallback";
        return { accepted: false, fallbackToBrowser: true, url: candidate.url };
      }
    }
    throw err;
  }
}

function isSupportedVideoSiteUrlDirect(url) {
  if (!url || typeof url !== "string") return false;
  if (/bilibili\.com|b23\.tv|facebook\.com|fb\.watch|fbcdn\.net|youtube\.com|youtu\.be|vimeo\.com|dailymotion\.com|tiktok\.com|instagram\.com|twitter\.com|x\.com|twitch\.tv|streamable\.com/i.test(url)) {
    if (/\.(m3u8|mpd|m4s|ts)(\?|$)/i.test(url)) return false;
    return true;
  }
  const cleanUrl = url.replace(/^blob:/i, "");
  if (isYouTubeWatchOrShortsUrl(cleanUrl)) return true;
  try {
    const u = new URL(cleanUrl);
    const host = u.hostname.toLowerCase();
    const path = u.pathname.toLowerCase();
    if (/\.(mp4|webm|mkv|m3u8|mpd|ts|m4s|m4a|mp3|flv|mov)$/i.test(path)) return false;
    if (host.includes("bilibili.com") || host === "b23.tv") return true;
    if (host.includes("facebook.com") || host.includes("fb.watch") || host.includes("fbcdn.net")) return true;
    if (host.includes("vimeo.com") || host.includes("dailymotion.com") || host.includes("dai.ly") ||
        host.includes("twitch.tv") || host.includes("streamable.com") || host.includes("tiktok.com") ||
        host.includes("instagram.com") || host.includes("reddit.com") || host.includes("twitter.com") ||
        host.includes("x.com")) return true;

    // Generic video page path and query parameter heuristics
    if (path.startsWith("/watch") ||
        path.includes("/video/") ||
        path.includes("/videos/") ||
        path.startsWith("/video-") ||
        path.startsWith("/v/") ||
        path.startsWith("/reel/") ||
        path.startsWith("/reels/") ||
        path.startsWith("/shorts/") ||
        path.startsWith("/clip/") ||
        path.startsWith("/clips/") ||
        path.startsWith("/embed/") ||
        path.startsWith("/play/") ||
        path.startsWith("/player/") ||
        path.includes("/status/") ||
        path.includes("/comments/") ||
        u.searchParams.has("v") ||
        /^\/video[0-9a-z._-]+/i.test(path) ||
        (/^\/\d+/.test(path) && path.split("/").filter(Boolean).length === 1)) {
      return true;
    }
  } catch (_) {
    if (/youtube\.com|youtu\.be/i.test(url)) return true;
  }
  return false;
}

function resolveCandidateForDownloadRequest(tabId, msg, sender) {
  let tabList = G.cacheData.get(tabId) || [];
  const effectiveTabUrl = msg.tabUrl || (sender && sender.tab && sender.tab.url) || G.tabUrlMap.get(tabId) || msg.frameUrl || "";
  const effectiveTitle = (msg.pageTitle || (sender && sender.tab && sender.tab.title) || "video").replace(/\s*-\s*YouTube$/i, "").trim();

  // 1. Explicit candidateId match (e.g. from Popup UI or resolved video overlay)
  if (msg.candidateId) {
    let byId = tabList.find(c => c.candidateId === msg.candidateId);
    if (!byId) {
      for (const [tId, cList] of G.cacheData.entries()) {
        if (Array.isArray(cList)) {
          byId = cList.find(c => c.candidateId === msg.candidateId);
          if (byId) break;
        }
      }
    }
    // Reject subtitle candidate as sole media stream
    if (byId && !byId.url?.toLowerCase().includes(".srt") && !byId.url?.toLowerCase().includes(".vtt")) {
      return { candidate: byId };
    }
  }

  // 1b. Supported video site watch URL priority check (Bilibili, Facebook, YouTube, etc.)
  // Never fail with "No supported download source found for this blob" if the page URL is a supported video site!
  let targetPageUrl = effectiveTabUrl || msg.frameUrl || msg.tabUrl || (sender && sender.tab && sender.tab.url) || G.tabUrlMap.get(tabId) || msg.url || "";
  if (targetPageUrl.startsWith("blob:")) {
    const rawNoBlob = targetPageUrl.replace(/^blob:/i, "");
    targetPageUrl = (effectiveTabUrl && !effectiveTabUrl.startsWith("blob:")) ? effectiveTabUrl : rawNoBlob;
  }
  const isSupportedSite = isYouTubeWatchOrShortsUrl(targetPageUrl) ||
                          isSupportedVideoSiteUrlDirect(targetPageUrl) ||
                          isSupportedVideoSiteUrlDirect(effectiveTabUrl) ||
                          isSupportedVideoSiteUrlDirect(msg.url) ||
                          isSupportedVideoSiteUrlDirect(msg.blobUrl) ||
                          (typeof isSupportedVideoSiteWatchUrl === "function" && isSupportedVideoSiteWatchUrl(targetPageUrl));

  // If on a supported site and the video element is MSE blob without a pre-extracted URL, immediately return site extraction candidate
  if (isSupportedSite && (msg.isMseBlob || !msg.url || msg.url.startsWith("blob:"))) {
    const videoId = extractYouTubeVideoId(targetPageUrl);
    const siteCand = {
      url: targetPageUrl,
      ext: "mp4",
      streamType: isYouTubeWatchOrShortsUrl(targetPageUrl) ? "YOUTUBE" : "SITE_EXTRACTION",
      sourceType: SourceType.YOUTUBE_EXTRACTION,
      videoId,
      requiresCipherExtraction: true,
      pageTitle: effectiveTitle || "video",
      tabUrl: targetPageUrl,
      headers: { Referer: targetPageUrl }
    };
    addOrDeduplicateMediaCandidate(tabId, siteCand);
    updateTabBadge(tabId);
    return { candidate: siteCand };
  }

  // 2. Direct non-blob URL match
  if (msg.url && !msg.url.startsWith("blob:") && !isWebpageWatchUrl(msg.url) &&
      !isMediaSegmentRequest(msg.url, extractUrlExtension(msg.url), {}, tabId)) {
    const normUrl = normalizeMediaUrl(msg.url);

    // If downloading on a YouTube watch page or via googlevideo URL, prefer the rich YouTube extraction candidate
    if (isYouTubeWatchOrShortsUrl(effectiveTabUrl) || normUrl.includes("googlevideo.com") || normUrl.includes("videoplayback")) {
      const ytCand = tabList.find(c => (c.streamType === "YOUTUBE" || c.sourceType === SourceType.YOUTUBE_EXTRACTION) && Array.isArray(c.qualities) && c.qualities.length > 0);
      if (ytCand) {
        if (effectiveTitle && (!ytCand.pageTitle || ytCand.pageTitle === "video" || ytCand.pageTitle === "youtube_video")) {
          ytCand.pageTitle = effectiveTitle;
        }
        return { candidate: ytCand };
      }
    }

    const existing = tabList.find(c => c.url === normUrl || c.url === msg.url);
    if (existing) {
      if (effectiveTitle && (!existing.pageTitle || existing.pageTitle === "video")) {
        existing.pageTitle = effectiveTitle;
      }
      return { candidate: existing };
    }
    const isHls = normUrl.toLowerCase().includes(".m3u8") || normUrl.toLowerCase().includes(".m3u");
    const isDash = normUrl.toLowerCase().includes(".mpd");
    return {
      candidate: {
        url: normUrl,
        ext: extractUrlExtension(normUrl) || "mp4",
        streamType: isHls ? "HLS" : (isDash ? "DASH" : "HTTP_FILE"),
        sourceType: isHls ? SourceType.HLS_MANIFEST : (isDash ? SourceType.DASH_MANIFEST : SourceType.DIRECT_PROGRESSIVE),
        pageTitle: effectiveTitle,
        tabUrl: effectiveTabUrl,
        headers: effectiveTabUrl ? { Referer: effectiveTabUrl } : {}
      }
    };
  }

  // 3. Fallback candidate search across all cached tabs if current tabList is empty
  if (tabList.length === 0 && effectiveTabUrl) {
    for (const [tId, cList] of G.cacheData.entries()) {
      if (tId !== tabId && Array.isArray(cList)) {
        const matching = cList.filter(c => c.tabUrl === effectiveTabUrl);
        if (matching.length > 0) {
          tabList = matching;
          break;
        }
      }
    }
  }

  // 4. Highest-confidence detected candidate on this tab (prioritizing video / streams over stray audio/subtitles)
  if (tabList.length > 0) {
    const validMedia = tabList.filter(c => !c.url?.toLowerCase().includes(".srt") && !c.url?.toLowerCase().includes(".vtt"));
    const nonAudio = validMedia.filter(c => !c.isAudioOnly);
    const pool = nonAudio.length > 0 ? nonAudio : (validMedia.length > 0 ? validMedia : tabList);
    const streams = pool.filter(c => c.sourceType === SourceType.YOUTUBE_EXTRACTION || c.streamType === "YOUTUBE" || c.streamType === "HLS" || c.streamType === "DASH");
    const best = (streams.length > 0 ? streams[0] : pool[0]);
    if (best && !best.url?.toLowerCase().includes(".srt") && !best.url?.toLowerCase().includes(".vtt")) {
      if (effectiveTitle && (!best.pageTitle || best.pageTitle === "video")) {
        best.pageTitle = effectiveTitle;
      }
      return { candidate: best };
    }
  }

  // 5. Check if the page reported a specific player error (e.g. YouTube unplayable / private / DRM video)
  if (G.playerErrors && G.playerErrors.has(tabId)) {
    return { error: G.playerErrors.get(tabId) };
  }

  // 6. If on a valid YouTube or supported video site watch/shorts/embed URL, route via YOUTUBE_EXTRACTION worker
  if (isSupportedSite) {
    const videoId = extractYouTubeVideoId(targetPageUrl);
    const ytCand = {
      url: targetPageUrl,
      ext: "mp4",
      streamType: isYouTubeWatchOrShortsUrl(targetPageUrl) ? "YOUTUBE" : "SITE_EXTRACTION",
      sourceType: SourceType.YOUTUBE_EXTRACTION,
      videoId,
      requiresCipherExtraction: true,
      pageTitle: effectiveTitle || "video",
      tabUrl: targetPageUrl,
      headers: { Referer: targetPageUrl }
    };
    addOrDeduplicateMediaCandidate(tabId, ytCand);
    updateTabBadge(tabId);
    return { candidate: ytCand };
  }

  // 7. Unresolved blob: video with no manifest or network stream
  if (msg.isMseBlob || (msg.blobUrl && msg.blobUrl.startsWith("blob:"))) {
    const fallbackTabUrl = (sender && sender.tab && sender.tab.url) || G.tabUrlMap.get(tabId) || targetPageUrl || "";
    if (isSupportedVideoSiteUrlDirect(fallbackTabUrl)) {
      const siteCand = {
        url: fallbackTabUrl.replace(/^blob:/i, ""),
        ext: "mp4",
        streamType: isYouTubeWatchOrShortsUrl(fallbackTabUrl) ? "YOUTUBE" : "SITE_EXTRACTION",
        sourceType: SourceType.YOUTUBE_EXTRACTION,
        videoId: extractYouTubeVideoId(fallbackTabUrl),
        requiresCipherExtraction: true,
        pageTitle: effectiveTitle || "video",
        tabUrl: fallbackTabUrl.replace(/^blob:/i, ""),
        headers: { Referer: fallbackTabUrl.replace(/^blob:/i, "") }
      };
      addOrDeduplicateMediaCandidate(tabId, siteCand);
      updateTabBadge(tabId);
      return { candidate: siteCand };
    }
    return {
      error: "No supported download source found for this blob: video player."
    };
  }

  return {
    error: "No downloadable media stream detected on this tab yet. Start video playback and try again."
  };
}

// 5. Message listener handling Popup and Content Script RPCs
function handleRuntimeMessage(msg, sender, sendResponse) {
  if (!msg || !msg.action) return false;

  const tabId = (msg.tabId !== undefined && msg.tabId !== null && msg.tabId !== 0)
    ? Number(msg.tabId)
    : (sender && sender.tab && sender.tab.id ? sender.tab.id : 0);

  if (sender && sender.tab && sender.tab.id && sender.tab.url) {
    updateTabDocument(sender.tab.id, sender.tab.url);
  }

  if (msg.action === "triggerYouTubePrewarm" && msg.url) {
    triggerYouTubePrewarm(msg.url);
    if (sendResponse) sendResponse({ success: true });
    return true;
  }

  if (msg.action === "getMediaList") {
    ensureSessionRestored().then(async () => {
      let resolvedTabId = tabId;
      if (resolvedTabId <= 0 && typeof chrome !== "undefined" && chrome.tabs && typeof chrome.tabs.query === "function") {
        try {
          const activeTabs = await safeTabsQuery({ active: true, lastFocusedWindow: true });
          if (activeTabs && activeTabs[0] && activeTabs[0].id) {
            resolvedTabId = activeTabs[0].id;
          }
        } catch (_) {}
      }
      if (resolvedTabId <= 0 && G.cacheData.size > 0) {
        for (const k of G.cacheData.keys()) {
          resolvedTabId = k;
          break;
        }
      }

      const targetTabUrl = msg.tabUrl || G.tabUrlMap.get(resolvedTabId) || "";
      if (resolvedTabId > 0 && targetTabUrl) updateTabDocument(resolvedTabId, targetTabUrl);

      // If no candidates are cached yet, probe the active tab content script (or YouTube watch URL)
      let currentList = G.cacheData.get(resolvedTabId) || [];
      if (targetTabUrl && currentList.some(item => item && item.tabUrl && item.tabUrl !== targetTabUrl)) {
        G.cacheData.delete(resolvedTabId);
        currentList = [];
        updateTabBadge(resolvedTabId);
      }
      if (currentList.length === 0 && resolvedTabId > 0 && typeof chrome !== "undefined" && chrome.tabs && typeof chrome.tabs.sendMessage === "function") {
        try {
          await new Promise((resolve) => {
            chrome.tabs.sendMessage(resolvedTabId, { action: "probePageMedia" }, () => {
              if (chrome.runtime) void chrome.runtime.lastError;
              resolve();
            });
          });
        } catch (_) {}
        currentList = G.cacheData.get(resolvedTabId) || [];
      }
      for (const candidate of currentList) {
        if (!Number(candidate.size) && typeof chrome !== "undefined" && chrome.runtime && chrome.runtime.id) {
          probeMediaSize(resolvedTabId, candidate).catch(() => {});
        }
      }

      if (currentList.length === 0 && isYouTubeWatchOrShortsUrl(targetTabUrl) && !isSiteDisabled(targetTabUrl) && !(G.playerErrors && G.playerErrors.has(resolvedTabId))) {
        const vidId = extractYouTubeVideoId(targetTabUrl);
        const defaultQualities = [
          { id: "1080p_mp4", res: "1080p", label: "1080p Full HD (MP4)", bw: 4200000, h: 1080, ext: "mp4" },
          { id: "720p_mp4", res: "720p", label: "720p HD (MP4)", bw: 2200000, h: 720, ext: "mp4" },
          { id: "480p_mp4", res: "480p", label: "480p SD (MP4)", bw: 1100000, h: 480, ext: "mp4" },
          { id: "360p_mp4", res: "360p", label: "360p Standard (MP4)", bw: 650000, h: 360, ext: "mp4" },
          { id: "audio-only", res: "Audio", label: "Audio Only (128 Kbps)", bw: 128000, h: 0, ext: "m4a", isAudioOnly: true }
        ].map(p => ({
          id: p.id,
          label: p.label,
          resolution: p.res,
          width: p.h > 0 ? Math.round((p.h * 16) / 9) : 0,
          height: p.h,
          bandwidth: p.bw,
          size: Math.round((p.bw / 8) * 180),
          sizeEstimated: true,
          isAudioOnly: Boolean(p.isAudioOnly),
          ext: p.ext,
          requiresCipherExtraction: true,
          videoFilter: p.h > 0 ? `${p.h}p` : "audio"
        }));

        const ytDesc = {
          radiumType: "YOUTUBE_STREAM",
          sourceType: SourceType.YOUTUBE_EXTRACTION,
          videoId: vidId,
          title: "YouTube Video",
          watchUrl: targetTabUrl,
          resolution: "1080p",
          requiresCipherExtraction: true,
          size: defaultQualities[0].size,
          qualities: defaultQualities
        };

        addOrDeduplicateMediaCandidate(resolvedTabId, {
          url: targetTabUrl,
          ext: "mp4",
          streamType: "YOUTUBE",
          sourceType: SourceType.YOUTUBE_EXTRACTION,
          videoId: vidId,
          requiresCipherExtraction: true,
          pageTitle: "YouTube Video",
          tabUrl: targetTabUrl,
          size: defaultQualities[0].size,
          qualities: defaultQualities,
          extractorJson: JSON.stringify(ytDesc),
          cachedManifestBody: JSON.stringify(ytDesc),
          headers: { Referer: targetTabUrl }
        });
        updateTabBadge(resolvedTabId);
      }

      return sendNativeRpc("system.handshake", { protocolVersion: "1.0" })
        .then((hs) => {
          sendResponse({
            success: true,
            desktopConnected: Boolean(hs && hs.protocolVersion),
            workersAvailable: Boolean(hs && hs.workersAvailable),
            captureEnabled: G.enableCapture,
            siteDisabled: isSiteDisabled(targetTabUrl),
            playerError: (G.playerErrors && G.playerErrors.get(resolvedTabId)) || "",
            candidates: G.cacheData.get(resolvedTabId) || []
          });
        })
        .catch((err) => {
          const errCategory = err && err.category ? err.category : categorizeNativeError(err ? err.message : "");
          sendResponse({
            success: true,
            desktopConnected: false,
            workersAvailable: false,
            nativeErrorCategory: errCategory,
            nativeErrorMessage: err ? err.message : "",
            captureEnabled: G.enableCapture,
            siteDisabled: isSiteDisabled(targetTabUrl),
            playerError: (G.playerErrors && G.playerErrors.get(resolvedTabId)) || "",
            candidates: G.cacheData.get(resolvedTabId) || []
          });
        });
    }).catch((err) => {
      try {
        sendResponse({ success: false, error: err && err.message ? err.message : String(err || "Failed to get media list") });
      } catch (_) {}
    });
    return true;
  }

  if (msg.action === "discoverBlobMedia") {
    ensureSessionRestored().then(() => {
      const sourceTabUrl = msg.tabUrl || (sender && sender.tab ? sender.tab.url : "") || G.tabUrlMap.get(tabId) || "";
      const list = G.cacheData.get(tabId) || [];
      if (list.length === 0 && isYouTubeWatchOrShortsUrl(sourceTabUrl) && !isSiteDisabled(sourceTabUrl) && !(G.playerErrors && G.playerErrors.has(tabId))) {
        const cleanTitle = (msg.pageTitle || "youtube_video").replace(/\s*-\s*YouTube$/i, "").trim();
        addOrDeduplicateMediaCandidate(tabId, {
          url: sourceTabUrl,
          ext: "mp4",
          streamType: "YOUTUBE",
          sourceType: SourceType.YOUTUBE_EXTRACTION,
          videoId: extractYouTubeVideoId(sourceTabUrl),
          requiresCipherExtraction: true,
          pageTitle: cleanTitle || "youtube_video",
          tabUrl: sourceTabUrl,
          headers: { Referer: sourceTabUrl }
        });
        updateTabBadge(tabId);
      }
      const updatedList = G.cacheData.get(tabId) || [];
      const best = updatedList.length > 0 ? updatedList[0] : null;
      if (G.blobMediaMap && msg.blobUrl) {
        if (!G.blobMediaMap.has(tabId)) G.blobMediaMap.set(tabId, new Map());
        G.blobMediaMap.get(tabId).set(msg.blobUrl, {
          blobUrl: msg.blobUrl,
          resolvedCandidateId: best ? best.candidateId : "",
          status: best ? "resolved" : "unresolved",
          timestamp: Date.now()
        });
      }
      logPipelineStage(msg.correlationId, "BLOB_MEDIA_DISCOVERY", {
        tabId,
        blobUrl: msg.blobUrl || "",
        hasCandidate: Boolean(best),
        candidateId: best ? best.candidateId : ""
      });
      sendResponse({
        success: true,
        hasCandidate: Boolean(best),
        candidate: best,
        playerError: (G.playerErrors && G.playerErrors.get(tabId)) || ""
      });
    }).catch((err) => {
      try {
        sendResponse({ success: false, error: err && err.message ? err.message : String(err || "Failed to discover blob media") });
      } catch (_) {}
    });
    return true;
  }

  if (msg.action === "addMedia") {
    if (!msg.url || (isWebpageWatchUrl(msg.url) && msg.streamType !== "YOUTUBE" && msg.streamType !== "SITE_EXTRACTION" && msg.sourceType !== SourceType.YOUTUBE_EXTRACTION)) {
      sendResponse({ success: false, added: false, error: "Invalid or webpage URL" });
      return true;
    }
    const incomingExt = msg.ext || extractUrlExtension(msg.url) || "";
    if (isMediaSegmentRequest(msg.url, incomingExt, {}, tabId)) {
      sendResponse({ success: false, added: false, error: "Ignored media segment or init fragment" });
      return true;
    }
    const sourceTabUrl = msg.tabUrl || (sender && sender.tab ? sender.tab.url : "") || G.tabUrlMap.get(tabId) || "";
    if (isSiteDisabled(sourceTabUrl)) {
      sendResponse({ success: false, added: false, error: "Site capture disabled" });
      return true;
    }

    if (G.playerErrors) G.playerErrors.delete(tabId);

    const inferredStreamType = msg.streamType || (msg.url.includes(".m3u8") ? "HLS" : (msg.url.includes(".mpd") ? "DASH" : "HTTP_FILE"));
    if (msg.videoId || msg.sourceType === SourceType.YOUTUBE_EXTRACTION || inferredStreamType === "YOUTUBE") {
      triggerYouTubePrewarm(sourceTabUrl || msg.url);
    }
    const candidate = {
      url: normalizeMediaUrl(msg.url),
      blobUrl: msg.blobUrl || "",
      ext: msg.ext || extractUrlExtension(msg.url) || "mp4",
      streamType: inferredStreamType,
      sourceType: msg.sourceType || classifyMediaSourceType({
        url: msg.url,
        streamType: inferredStreamType,
        mime: msg.mime || "",
        cachedManifestBody: msg.cachedManifestBody || "",
        requiresCipherExtraction: msg.requiresCipherExtraction,
        pairedAudioUrl: msg.pairedAudioUrl
      }),
      mime: msg.mime || "",
      size: msg.size || 0,
      itag: msg.itag || "",
      isAudioOnly: Boolean(msg.isAudioOnly),
      isGoogleVideo: Boolean(msg.isGoogleVideo),
      isAdaptiveTrack: Boolean(msg.isAdaptiveTrack),
      requiresAudioMux: Boolean(msg.requiresAudioMux),
      requiresCipherExtraction: Boolean(msg.requiresCipherExtraction),
      videoId: msg.videoId || extractYouTubeVideoId(msg.url),
      resolution: msg.resolution || "",
      qualities: Array.isArray(msg.qualities) ? msg.qualities : [],
      videoUrl: msg.videoUrl || "",
      pairedAudioUrl: msg.pairedAudioUrl || "",
      extractorJson: msg.extractorJson || "",
      tabId,
      tabUrl: sourceTabUrl,
      pageTitle: (msg.pageTitle || (sender && sender.tab ? sender.tab.title : "video") || "video").replace(/\s*-\s*YouTube$/i, "").trim(),
      cachedManifestBody: msg.cachedManifestBody || "",
      correlationId: msg.correlationId || generateCorrelationId("addmedia"),
      headers: sourceTabUrl ? { Referer: sourceTabUrl } : {}
    };
    const res = addOrDeduplicateMediaCandidate(tabId, candidate);
    if (res && res.candidate && (!res.candidate.qualities || res.candidate.qualities.length === 0)) {
      autoProbeManifestQualities(tabId, res.candidate).catch(() => {});
    }
  if (res && res.candidate && !Number(res.candidate.size) && typeof chrome !== "undefined" && chrome.runtime && chrome.runtime.id) {
    probeMediaSize(tabId, res.candidate).catch(() => {});
  }
    updateTabBadge(tabId);
    persistSessionState().catch(() => {});
    notifyPopupMediaUpdated(tabId);
    sendResponse({ success: true, added: res.added, count: (G.cacheData.get(tabId) || []).length, candidate: res.candidate });
    return true;
  }

  if (msg.action === "playerError") {
    if (G.playerErrors && msg.reason) {
      G.playerErrors.set(tabId, msg.reason);
    }
    sendResponse({ success: true });
    return true;
  }

  if (msg.action === "addKey") {
    if (msg.key) {
      if (!G.capturedKeys.has(tabId)) G.capturedKeys.set(tabId, new Set());
      G.capturedKeys.get(tabId).add(msg.key);
    }
    sendResponse({ success: true });
    return true;
  }

  if (msg.action === "updateCandidateQuality") {
    const list = G.cacheData.get(tabId) || [];
    const cand = list.find(c => c.candidateId === msg.candidateId);
    if (cand) {
      cand.selectedQualityId = msg.qualityId;
      if (msg.resolution) cand.resolution = msg.resolution;
      persistSessionState().catch(() => {});
    }
    sendResponse({ success: true });
    return true;
  }

  if (msg.action === "downloadMedia") {
    ensureSessionRestored().then(async () => {
      const correlationId = msg.correlationId || generateCorrelationId("dlmedia");
      const resolved = resolveCandidateForDownloadRequest(tabId, msg, sender);
      if (resolved.error || !resolved.candidate) {
        logPipelineStage(correlationId, "MEDIA_RESOLVE_FAILED", {
          tabId,
          error: resolved.error || "Media candidate not found"
        });
        sendResponse({ success: false, error: resolved.error || "Media candidate not found", correlationId });
        return;
      }

      // Prevent duplicate task submissions if a download for this candidate/quality is already in flight
      const candIdentifier = resolved.candidate.candidateId || resolved.candidate.url || "";
      const inFlightKey = `${tabId}:${candIdentifier}:${msg.qualityId || ""}`;
      G.inFlightMediaDownloads = G.inFlightMediaDownloads || new Map();
      if (G.inFlightMediaDownloads.has(inFlightKey)) {
        try {
          const prevResult = await G.inFlightMediaDownloads.get(inFlightKey);
          sendResponse({ success: true, result: prevResult, correlationId, deduplicated: true });
        } catch (err) {
          sendResponse({ success: false, error: err.message || "Failed to submit download to Radium", correlationId });
        }
        return;
      }

      const dlPromise = submitMediaCandidateToRadium(resolved.candidate, {
        pageTitle: msg.pageTitle,
        qualityId: msg.qualityId || "",
        resolution: msg.resolution || "",
        videoFilter: msg.videoFilter || "best",
        selectedQuality: msg.selectedQuality || null,
        outputFormat: msg.outputFormat || "",
        autoStart: (msg.autoStart !== undefined) ? Boolean(msg.autoStart) : false,
        clickTime: msg.clickTime || Date.now(),
        correlationId
      });

      G.inFlightMediaDownloads.set(inFlightKey, dlPromise);
      const cleanupInFlight = () => {
        setTimeout(() => {
          if (G.inFlightMediaDownloads) G.inFlightMediaDownloads.delete(inFlightKey);
        }, 8000);
      };
      // `finally()` creates a new promise that rejects with dlPromise. Handle both
      // branches explicitly so a failed handoff cannot become an unhandled rejection.
      dlPromise.then(cleanupInFlight, cleanupInFlight);

      try {
        const result = await dlPromise;
        persistSessionState().catch(() => {});
        notifyPopupMediaUpdated(tabId);
        sendResponse({ success: true, result, correlationId });
      } catch (err) {
        sendResponse({ success: false, error: err.message || "Failed to submit download to Radium", correlationId });
      }
    }).catch((err) => {
      const error = err && err.message ? err.message : String(err || "Unknown media download error");
      logPipelineStage(msg.correlationId || generateCorrelationId("dlmedia"), "MEDIA_REQUEST_FAILED", {
        tabId,
        error
      });
      sendResponse({ success: false, error, correlationId: msg.correlationId || "" });
    });
    return true;
  }

  if (msg.action === "clearMedia") {
    G.cacheData.delete(tabId);
    if (G.playerErrors) G.playerErrors.delete(tabId);
    if (G.blobMediaMap) G.blobMediaMap.delete(tabId);
    updateTabBadge(tabId);
    persistSessionState().catch(() => {});
    sendResponse({ success: true });
    return true;
  }

  if (msg.action === "setSiteCapture") {
    if (msg.tabUrl) {
      setSiteDisabled(msg.tabUrl, !msg.enabled);
      persistSessionState().catch(() => {});
    }
    sendResponse({ success: true, enabled: msg.enabled });
    return true;
  }

  if (msg.action === "bypassNextDownload") {
    recordBypassIntent(tabId, msg.url || "");
    sendResponse({ success: true });
    return true;
  }

  if (msg.action === "linkClicked") {
    const rec = recordClickedLink(tabId, msg);
    sendResponse({ success: true, correlationId: rec ? rec.correlationId : "" });
    return true;
  }

  if (msg.action === "interceptBlobDownload") {
    const correlationId = msg.correlationId || generateCorrelationId("blob");
    const filename = sanitizeFilename(msg.filename || "artifact_download");
    let mime = msg.mimeType || "application/octet-stream";
    let dataB64 = msg.dataBase64 || "";
    let totalBytes = msg.size || 0;

    if (!G.enableCapture || isSiteDisabled(msg.pageUrl || "")) {
      sendResponse({ success: false, fallbackToBrowser: true, reason: "CAPTURE_DISABLED" });
      return true;
    }

    logPipelineStage(correlationId, "BLOB_DIRECT_INTERCEPTION_STARTED", {
      url: msg.url,
      filename,
      fileSize: totalBytes,
      mime
    });

    (async () => {
      let responseSent = false;
      let acceptedTaskId = "";
      const replyOnce = (payload) => {
        if (!responseSent) {
          responseSent = true;
          try { sendResponse(payload); } catch (_) {}
        }
      };

      try {
        // If dataBase64 was not supplied by page context, attempt background fetch first,
        // then fall back to querying the tab's ISOLATED content script (radiumFetchBlobData)
        // because Chromium Service Workers cannot fetch cross-origin blob:https:// URLs directly.
        if (!dataB64 && msg.url && msg.url.startsWith("blob:") && typeof fetch === "function") {
          try {
            const resp = await fetch(msg.url);
            if (resp && resp.ok) {
              const blob = await resp.blob();
              totalBytes = blob.size;
              if (blob.type) mime = blob.type;
              const arrayBuf = await blob.arrayBuffer();
              const bytes = new Uint8Array(arrayBuf);
              let binary = "";
              const chunk = 32768;
              for (let i = 0; i < bytes.length; i += chunk) {
                binary += String.fromCharCode.apply(null, bytes.subarray(i, Math.min(i + chunk, bytes.length)));
              }
              dataB64 = btoa(binary);
            }
          } catch (_) {}
        }

        if (!dataB64 && msg.url && msg.url.startsWith("blob:") && tabId > 0 &&
            typeof chrome !== "undefined" && chrome.tabs && typeof chrome.tabs.sendMessage === "function") {
          const tabResp = await new Promise((resolve) => {
            try {
              chrome.tabs.sendMessage(tabId, {
                action: "radiumFetchBlobData",
                blobUrl: msg.url,
                filename,
                correlationId
              }, (r) => {
                if (chrome.runtime) void chrome.runtime.lastError;
                resolve(r || null);
              });
            } catch (_) {
              resolve(null);
            }
          });
          if (tabResp && tabResp.success && typeof tabResp.dataBase64 === "string" && tabResp.dataBase64) {
            dataB64 = tabResp.dataBase64;
            if (tabResp.mimeType) mime = tabResp.mimeType;
            if (tabResp.size) totalBytes = tabResp.size;
          }
        }

        if (!dataB64 && msg.url && msg.url.startsWith("blob:")) {
          throw new Error("Could not read blob payload from page or background context");
        }

        if (dataB64) {
          totalBytes = exactBase64ByteLength(dataB64);
        }

        const transferId = "blob-" + Date.now().toString(36) + "-" + Math.random().toString(36).slice(2, 8);
        const startRes = await sendNativeRpc("download.startChunkedTransfer", {
          taskId: transferId,
          filename,
          totalBytes,
          mimeType: mime,
          pageUrl: msg.pageUrl || "",
          correlationId
        });

        if (!startRes || !startRes.accepted) {
          throw new Error((startRes && startRes.reason) || "Chunked transfer rejected by Radium");
        }

        const effectiveTaskId = startRes.taskId || transferId;
        acceptedTaskId = effectiveTaskId;

        // Acknowledge immediately once Radium accepts the transfer so content-script.js
        // never triggers radiumBlobFallback (duplicate browser Save As dialog) if chunk
        // streaming or MV3 message-port lifetime takes longer than expected.
        replyOnce({ success: true, accepted: true, taskId: effectiveTaskId, filename });

        const chunkSize = 262144; // 256 KiB base64 chunk
        let chunkIndex = 0;
        for (let offset = 0; offset < dataB64.length; offset += chunkSize) {
          const chunkStr = dataB64.slice(offset, offset + chunkSize);
          await sendNativeRpc("download.transferChunk", {
            taskId: effectiveTaskId,
            chunkIndex,
            dataBase64: chunkStr
          });
          chunkIndex++;
        }

        const completeRes = await sendNativeRpc("download.completeChunkedTransfer", {
          taskId: effectiveTaskId,
          totalBytes
        });

        if (!completeRes || !completeRes.success) {
          throw new Error((completeRes && completeRes.error) || "Complete chunked transfer failed");
        }

        logPipelineStage(correlationId, "BLOB_DIRECT_INTERCEPTION_COMPLETED", {
          taskId: effectiveTaskId,
          filename: completeRes.fileName || filename,
          totalBytes
        });
      } catch (err) {
        if (acceptedTaskId) {
          sendNativeRpc("download.abortChunkedTransfer", { taskId: acceptedTaskId }).catch(() => {});
        }
        logPipelineStage(correlationId, "BLOB_DIRECT_INTERCEPTION_FAILED", {
          error: err ? err.message : String(err),
          fallbackToBrowser: !responseSent
        });
        replyOnce({ success: false, fallbackToBrowser: true, error: err ? err.message : String(err) });
      }
    })();
    return true;
  }

  if (msg.action === "startChunkedDownload") {
    const correlationId = msg.correlationId || generateCorrelationId("chunk");
    const mechanism = (msg.mimeType && msg.mimeType.includes("data")) ? "BROWSER_DATA_DOWNLOAD" : "BROWSER_BLOB_OR_DATA";

    if (!G.enableCapture || isSiteDisabled(msg.pageUrl || "")) {
      logPipelineStage(correlationId, "UNSUPPORTED", {
        mechanism,
        stage: "STAGE_ELIGIBILITY",
        reason: "CAPTURE_DISABLED_OR_SITE_DISABLED"
      });
      sendResponse({ accepted: false, reason: "CAPTURE_DISABLED" });
      return true;
    }

    logPipelineStage(correlationId, "BACKGROUND_MESSAGE_RECEIVED", {
      action: msg.action,
      filename: msg.filename,
      totalBytes: msg.totalBytes,
      mechanism,
      stage: "STAGE_HEADER_COLLECTION"
    });

    sendNativeRpc("download.startChunkedTransfer", {
      taskId: msg.transferId,
      filename: msg.filename,
      totalBytes: msg.totalBytes,
      mimeType: msg.mimeType,
      pageUrl: msg.pageUrl,
      correlationId
    }).then(res => {
      logPipelineStage(correlationId, "CHUNKED_TRANSFER_STARTED", {
        taskId: res ? res.taskId : "",
        mechanism,
        stage: "STAGE_NATIVE_RPC"
      });
      sendResponse(Object.assign({ accepted: true }, res));
    }).catch(err => {
      const errCategory = err && err.category ? err.category : categorizeNativeError(err ? err.message : "");
      logPipelineStage(correlationId, "CAPTURE_FAILED", {
        error: err ? err.message : String(err),
        errorCategory: errCategory,
        mechanism,
        stage: "STAGE_FAILURE_RECOVERY"
      });
      sendResponse({ accepted: false, error: err ? err.message : "RPC_FAILED" });
    });
    return true;
  }

  if (msg.action === "transferDownloadChunk") {
    sendNativeRpc("download.transferChunk", {
      taskId: msg.transferId,
      chunkIndex: msg.chunkIndex,
      dataBase64: msg.dataBase64
    }).then(res => {
      sendResponse(Object.assign({ received: true }, res));
    }).catch(err => {
      sendResponse({ received: false, error: err ? err.message : "CHUNK_FAILED" });
    });
    return true;
  }

  if (msg.action === "completeChunkedDownload") {
    const correlationId = msg.correlationId || generateCorrelationId("chunk");
    const mechanism = "BROWSER_BLOB_OR_DATA";

    sendNativeRpc("download.completeChunkedTransfer", {
      taskId: msg.transferId,
      totalBytes: msg.totalBytes
    }).then(res => {
      if (res && res.success) {
        logPipelineStage(correlationId, "CAPTURED_BY_RADIUM", {
          taskId: res.taskId,
          fileName: res.fileName,
          saveDir: res.saveDir,
          totalBytes: res.totalBytes,
          mechanism,
          stage: "STAGE_COMPLETION"
        });
        sendResponse(Object.assign({ success: true }, res));
      } else {
        const reason = (res && res.error) || "INGEST_FAILED";
        logPipelineStage(correlationId, "CAPTURE_FAILED", {
          reason,
          mechanism,
          stage: "STAGE_FAILURE_RECOVERY"
        });
        sendResponse({ success: false, error: reason });
      }
    }).catch(err => {
      const errCategory = err && err.category ? err.category : categorizeNativeError(err ? err.message : "");
      logPipelineStage(correlationId, "CAPTURE_FAILED", {
        error: err ? err.message : String(err),
        errorCategory: errCategory,
        mechanism,
        stage: "STAGE_FAILURE_RECOVERY"
      });
      sendResponse({ success: false, error: err ? err.message : "RPC_FAILED" });
    });
    return true;
  }

  if (msg.action === "abortChunkedDownload") {
    const correlationId = msg.correlationId || generateCorrelationId("chunk");
    sendNativeRpc("download.abortChunkedTransfer", {
      taskId: msg.transferId,
      reason: msg.reason || ""
    }).then(res => {
      logPipelineStage(correlationId, "CAPTURE_FAILED", {
        reason: msg.reason || "ABORTED_BY_CLIENT",
        mechanism: "BROWSER_BLOB_OR_DATA",
        stage: "STAGE_FAILURE_RECOVERY"
      });
      sendResponse({ aborted: true });
    }).catch(() => {
      sendResponse({ aborted: false });
    });
    return true;
  }

  if (msg.action === "interceptDownloadClick") {
    const rec = recordClickedLink(tabId, msg);
    const correlationId = msg.correlationId || (rec && rec.correlationId) || generateCorrelationId("dl");

    const targetUrl = msg.url || "";
    const isBlobOrData = isBlobOrDataUrl(targetUrl);
    const mechanism = isBlobOrData ? "BROWSER_BLOB_OR_DATA" : (msg.mechanism || (msg.isFrame ? "FRAME_ORIGINATED" : "ORDINARY_LINK"));

    logPipelineStage(correlationId, "BACKGROUND_MESSAGE_RECEIVED", {
      action: msg.action,
      url: isBlobOrData ? targetUrl.slice(0, 48) + "..." : targetUrl,
      tabId,
      referrer: msg.referrer,
      mechanism,
      stage: "STAGE_HEADER_COLLECTION"
    });

    // Guard: Never pass invalid internal references or ephemeral browser URLs to the native downloader!
    if (isBlobOrData || targetUrl.startsWith("chrome-extension:") || targetUrl.startsWith("chrome:") || targetUrl.startsWith("brave:")) {
      logPipelineStage(correlationId, "DOWNLOAD_DELEGATED_TO_BROWSER", {
        mechanism,
        stage: "STAGE_DELEGATION",
        url: targetUrl.slice(0, 48) + "...",
        reason: "BLOB_AND_DATA_URLS_MUST_STAY_IN_BROWSER_FOR_BYTE_TRANSFER"
      });
      sendResponse({ accepted: false, reason: "BLOB_OR_DATA_URL_MUST_STAY_IN_BROWSER", mechanism, correlationId });
      return true;
    }

    if (!G.enableCapture || isSiteDisabled(msg.referrer || targetUrl)) {
      logPipelineStage(correlationId, "DOWNLOAD_OFFER_REJECTED", {
        url: targetUrl,
        reason: "CAPTURE_DISABLED",
        mechanism,
        stage: "STAGE_ELIGIBILITY"
      });
      sendResponse({ accepted: false, reason: "CAPTURE_DISABLED", mechanism, correlationId });
      return true;
    }

    (async () => {
      try {
        const rawFilename = msg.filename || "";
        const cleanFilename = rawFilename ? rawFilename.split(/[/\\]/).pop() : "";

        // Collect request headers (Referer, Cookie, Authorization)
        const recentHeaders = findRecentRequestHeadersForUrl(targetUrl);
        const headers = Object.assign({}, recentHeaders);
        if (msg.referrer && !headers.Referer && !headers.referer) {
          headers.Referer = msg.referrer;
        }
        const cookieHeader = await collectCookiesForDownload(targetUrl, msg.referrer);
        if (cookieHeader && !headers.Cookie && !headers.cookie) {
          headers.Cookie = cookieHeader;
        }

        // Deduplication & in-flight tracking: prevent duplicate offers on rapid double-clicks
        G.inFlightClickOffers = G.inFlightClickOffers || new Map();
        const clickKey = normalizeCorrelationUrl(targetUrl);
        if (G.inFlightClickOffers.has(clickKey)) {
          try {
            const prev = await G.inFlightClickOffers.get(clickKey);
            sendResponse(Object.assign({}, prev, { deduplicated: true, mechanism }));
            return;
          } catch (_) {}
        }

        logPipelineStage(correlationId, "DOWNLOAD_OFFER_SENT", {
          url: targetUrl,
          filename: cleanFilename,
          headersCount: Object.keys(headers).length,
          mechanism,
          stage: "STAGE_NATIVE_RPC"
        });

        const postInfo = consumeCapturedPostBody(targetUrl) || consumeCapturedPostBody(msg.url);
        const clickOfferPayload = {
          url: targetUrl,
          originalUrl: targetUrl,
          filename: cleanFilename,
          fileSize: 0,
          mime: "",
          tabUrl: msg.referrer || "",
          bypassModifier: false,
          correlationId,
          clientClickTime: msg.clickTime || Date.now(),
          headers
        };
        if (postInfo && postInfo.post) {
          clickOfferPayload.post = postInfo.post;
          clickOfferPayload.postType = postInfo.postType;
        }
        const offerPromise = sendNativeRpc("download.offer", clickOfferPayload);

        G.inFlightClickOffers.set(clickKey, offerPromise);
        const cleanupClickOffer = () => {
          if (G.inFlightClickOffers) G.inFlightClickOffers.delete(clickKey);
        };
        offerPromise.then(cleanupClickOffer, cleanupClickOffer);

        const result = await offerPromise;

        if (result && result.accepted) {
          if (!G.handledDownloadUrls || !(G.handledDownloadUrls instanceof Map)) {
            G.handledDownloadUrls = new Map();
          }
          G.handledDownloadUrls.set(normalizeCorrelationUrl(targetUrl), Date.now());
          if (msg.url) G.handledDownloadUrls.set(normalizeCorrelationUrl(msg.url), Date.now());

          logPipelineStage(correlationId, "DOWNLOAD_OFFER_ACCEPTED", {
            url: targetUrl,
            taskId: result.taskId,
            fileName: result.fileName,
            mechanism,
            stage: "STAGE_DESKTOP_ACCEPTANCE"
          });
          logPipelineStage(correlationId, "DOWNLOAD_ACCEPTED_BY_RADIUM", {
            url: targetUrl,
            taskId: result.taskId,
            fileName: result.fileName,
            mechanism,
            stage: "STAGE_DESKTOP_ACCEPTANCE"
          });
          logPipelineStage(correlationId, "CAPTURED_BY_RADIUM", {
            url: targetUrl,
            taskId: result.taskId,
            fileName: result.fileName,
            mechanism,
            stage: "STAGE_COMPLETION"
          });

          sendResponse({ accepted: true, taskId: result.taskId, fileName: result.fileName, mechanism, correlationId });
        } else {
          const reason = (result && result.reason) || "DECLINED_BY_DESKTOP";
          logPipelineStage(correlationId, "DOWNLOAD_OFFER_REJECTED", {
            url: targetUrl,
            reason,
            mechanism,
            stage: "STAGE_DESKTOP_ACCEPTANCE"
          });
          logPipelineStage(correlationId, "DOWNLOAD_DECLINED_BY_RADIUM", {
            url: targetUrl,
            reason,
            mechanism,
            stage: "STAGE_DESKTOP_ACCEPTANCE"
          });
          logPipelineStage(correlationId, "CAPTURE_FAILED", {
            url: targetUrl,
            reason,
            mechanism,
            stage: "STAGE_FAILURE_RECOVERY"
          });
          sendResponse({ accepted: false, reason, mechanism, correlationId });
        }
      } catch (err) {
        const errCategory = err && err.category ? err.category : categorizeNativeError(err ? err.message : "");
        logPipelineStage(correlationId, "INTERCEPTION_FAILED", {
          url: msg.url,
          error: err ? err.message : String(err),
          errorCategory: errCategory,
          mechanism,
          stage: "STAGE_FAILURE_RECOVERY"
        });
        logPipelineStage(correlationId, "CAPTURE_FAILED", {
          url: msg.url,
          error: err ? err.message : String(err),
          errorCategory: errCategory,
          mechanism,
          stage: "STAGE_FAILURE_RECOVERY"
        });
        sendResponse({
          accepted: false,
          error: err ? err.message : String(err),
          errorCategory: errCategory,
          mechanism,
          correlationId
        });
      }
    })();
    return true;
  }

  if (msg.action === "getDiagnosticLogs") {
    sendResponse({ success: true, logs: G.diagnosticLogs || [] });
    return true;
  }

  if (msg.action === "pingDesktop") {
    sendNativeRpc("system.handshake", { protocolVersion: "1.0" })
      .then((hs) => sendResponse({ connected: true, workersAvailable: Boolean(hs && hs.workersAvailable) }))
      .catch((err) => {
        const cat = err && err.category ? err.category : categorizeNativeError(err ? err.message : "");
        sendResponse({ connected: false, error: err ? err.message : "Offline", nativeErrorCategory: cat });
      });
    return true;
  }

  return false;
}

const POST_BODY_TTL_MS = 60000;
const POST_BODY_MAX_ENTRIES = 64;
const POST_BODY_MAX_BYTES = 1048576;

function capturePostBodyFromRequest(details) {
  if (!details || details.method !== "POST" || !details.url || !details.requestBody) return;
  let post = "";
  let postType = "";
  if (details.requestBody.formData) {
    const params = new URLSearchParams();
    for (const [key, values] of Object.entries(details.requestBody.formData)) {
      if (Array.isArray(values)) {
        for (const val of values) params.append(key, String(val));
      }
    }
    post = params.toString();
    postType = "application/x-www-form-urlencoded";
  } else if (Array.isArray(details.requestBody.raw) && details.requestBody.raw.length > 0) {
    let totalLen = 0;
    for (const part of details.requestBody.raw) {
      if (part && part.bytes) totalLen += part.bytes.byteLength || 0;
    }
    if (totalLen > 0 && totalLen <= POST_BODY_MAX_BYTES) {
      const merged = new Uint8Array(totalLen);
      let offset = 0;
      for (const part of details.requestBody.raw) {
        if (part && part.bytes) {
          const view = new Uint8Array(part.bytes);
          merged.set(view, offset);
          offset += view.byteLength;
        }
      }
      if (typeof TextDecoder === "function") {
        post = new TextDecoder("utf-8", { fatal: false }).decode(merged);
        postType = "application/octet-stream";
      }
    }
  }
  if (!post || post.length > POST_BODY_MAX_BYTES) return;
  G.postBodies = G.postBodies || new Map();
  const now = Date.now();
  for (const [k, v] of G.postBodies.entries()) {
    if (now - v.ts > POST_BODY_TTL_MS) G.postBodies.delete(k);
  }
  while (G.postBodies.size >= POST_BODY_MAX_ENTRIES) {
    const oldestKey = G.postBodies.keys().next().value;
    if (oldestKey === undefined) break;
    G.postBodies.delete(oldestKey);
  }
  G.postBodies.set(normalizeCorrelationUrl(details.url), {
    post,
    postType,
    requestId: details.requestId || "",
    ts: now
  });
}

function consumeCapturedPostBody(url) {
  if (!url || !G.postBodies) return null;
  const key = normalizeCorrelationUrl(url);
  const entry = G.postBodies.get(key);
  if (!entry) return null;
  if (Date.now() - entry.ts > POST_BODY_TTL_MS) {
    G.postBodies.delete(key);
    return null;
  }
  G.postBodies.delete(key);
  return { post: entry.post, postType: entry.postType };
}

let contextMenuRegistrationInFlight = false;
let contextMenuRegistrationQueued = false;

function registerRadiumContextMenus() {
  if (typeof chrome === "undefined" || !chrome.contextMenus || typeof chrome.contextMenus.create !== "function") {
    return;
  }
  if (contextMenuRegistrationInFlight) {
    contextMenuRegistrationQueued = true;
    return;
  }
  contextMenuRegistrationInFlight = true;
  const finish = () => {
    contextMenuRegistrationInFlight = false;
    if (contextMenuRegistrationQueued) {
      contextMenuRegistrationQueued = false;
      registerRadiumContextMenus();
    }
  };
  try {
    chrome.contextMenus.removeAll(() => {
      if (chrome.runtime) void chrome.runtime.lastError;
      try {
        chrome.contextMenus.create({
          id: "radium-download-link",
          title: "Download with Radium",
          contexts: ["link", "video", "audio"]
        }, () => {
          if (chrome.runtime) void chrome.runtime.lastError;
          finish();
        });
      } catch (_) {
        finish();
      }
    });
  } catch (_) {
    finish();
  }
}

// 6. Register extension runtime listeners
if (typeof chrome !== "undefined") {
  // WebRequest Listeners
  if (chrome.webRequest) {
    if (chrome.webRequest.onBeforeRequest) {
      const onBeforeReqListener = (details) => {
        if (details && details.type === "main_frame" && details.tabId > 0 && details.url) {
          updateTabDocument(details.tabId, details.url);
        }
        capturePostBodyFromRequest(details);
      };
      try {
        chrome.webRequest.onBeforeRequest.addListener(
          onBeforeReqListener,
          { urls: ["*://*/*"] },
          ["requestBody"]
        );
      } catch (_) {
        chrome.webRequest.onBeforeRequest.addListener(
          onBeforeReqListener,
          { urls: ["*://*/*"] }
        );
      }
    }

    if (chrome.webRequest.onBeforeRedirect) {
      chrome.webRequest.onBeforeRedirect.addListener(
        (details) => {
          if (details && details.url && details.redirectUrl) {
            recordRedirectHop(details.url, details.redirectUrl, details.requestId, resolveEffectiveTabId(details));
          }
        },
        { urls: ["*://*/*"] }
      );
    }

    const extraReqOpts = ["requestHeaders"];
    if (chrome.webRequest.OnBeforeSendHeadersOptions && chrome.webRequest.OnBeforeSendHeadersOptions.EXTRA_HEADERS) {
      extraReqOpts.push("extraHeaders");
    }
    chrome.webRequest.onBeforeSendHeaders.addListener(
      onBeforeSendHeadersHandler,
      { urls: ["*://*/*"] },
      extraReqOpts
    );

    const extraRespOpts = ["responseHeaders"];
    if (chrome.webRequest.OnHeadersReceivedOptions && chrome.webRequest.OnHeadersReceivedOptions.EXTRA_HEADERS) {
      extraRespOpts.push("extraHeaders");
    }
    chrome.webRequest.onHeadersReceived.addListener(
      onHeadersReceivedHandler,
      { urls: ["*://*/*"] },
      extraRespOpts
    );
  }

  // History API and fragment navigation are the page transitions used by
  // many SPA video sites. Scope these updates to the tab reported by the API.
  if (chrome.webNavigation) {
    const handleDocumentNavigation = (details) => {
      if (details && details.frameId === 0) updateTabDocument(details.tabId, details.url);
    };
    if (chrome.webNavigation.onHistoryStateUpdated) {
      chrome.webNavigation.onHistoryStateUpdated.addListener(handleDocumentNavigation, { url: [{ schemes: ["http", "https"] }] });
    }
    if (chrome.webNavigation.onReferenceFragmentUpdated) {
      chrome.webNavigation.onReferenceFragmentUpdated.addListener(handleDocumentNavigation, { url: [{ schemes: ["http", "https"] }] });
    }
  }

  // Runtime Message Listener
  if (chrome.runtime && chrome.runtime.onMessage) {
    chrome.runtime.onMessage.addListener(handleRuntimeMessage);
  }
  if (chrome.runtime && chrome.runtime.onInstalled) {
    chrome.runtime.onInstalled.addListener(() => {
      registerRadiumContextMenus();
    });
  }
  registerRadiumContextMenus();

  if (chrome.contextMenus && chrome.contextMenus.onClicked) {
    chrome.contextMenus.onClicked.addListener(async (info, tab) => {
      if (!info || info.menuItemId !== "radium-download-link") return;
      const targetUrl = info.linkUrl || info.srcUrl || info.pageUrl || "";
      if (!targetUrl || !/^https?:/i.test(targetUrl)) return;
      const tabUrl = (tab && tab.url) || info.pageUrl || "";
      const headers = {};
      if (tabUrl) headers.Referer = tabUrl;
      try {
        const cookieHeader = await collectCookiesForDownload(targetUrl, tabUrl);
        if (cookieHeader) headers.Cookie = cookieHeader;
      } catch (_) {}
      if (typeof navigator !== "undefined" && navigator.userAgent) {
        headers["User-Agent"] = navigator.userAgent;
      }
      const postInfo = consumeCapturedPostBody(targetUrl);
      const payload = {
        url: targetUrl,
        originalUrl: targetUrl,
        filename: "",
        fileSize: 0,
        mime: "",
        tabUrl,
        bypassModifier: false,
        explicit: true,
        correlationId: "ctx-" + Date.now().toString(36),
        clientClickTime: Date.now(),
        headers
      };
      if (postInfo && postInfo.post) {
        payload.post = postInfo.post;
        payload.postType = postInfo.postType;
      }
      sendNativeRpc("download.offer", payload).catch(() => {});
    });
  }

  // Downloads API Listeners (Defect C fix: hold suggest() until download.offer completes, avoid race between onCreated and onDeterminingFilename)
  if (chrome.downloads) {
    if (chrome.downloads.onDeterminingFilename) {
      chrome.downloads.onDeterminingFilename.addListener((downloadItem, suggest) => {
        if (!G.enableCapture) {
          return false;
        }
        const rawUrl = ((downloadItem && (downloadItem.finalUrl || downloadItem.url)) || "").toLowerCase();
        if (rawUrl.startsWith("filesystem:") || rawUrl.startsWith("chrome-extension:") || rawUrl.startsWith("about:")) {
          return false;
        }
        onDownloadCreatedHandler(downloadItem, null, null, suggest, "determine").catch(() => {
          try { if (typeof suggest === "function") suggest(); } catch (_) {}
        });
        return true;
      });
    }
    if (chrome.downloads.onCreated) {
      chrome.downloads.onCreated.addListener((downloadItem) => {
        onDownloadCreatedHandler(downloadItem, null, null, null, "created").catch(() => {});
      });
    }
  }

  // Tab Lifecycle Listeners
  if (chrome.tabs) {
    if (chrome.tabs.onActivated) {
      chrome.tabs.onActivated.addListener((activeInfo) => {
        updateTabBadge(activeInfo.tabId);
      });
    }
    if (chrome.tabs.onUpdated) {
      chrome.tabs.onUpdated.addListener((tabId, changeInfo, tab) => {
        if (tab && tab.url) {
          updateTabDocument(tabId, tab.url);
        }
        if (changeInfo && changeInfo.status === "complete") {
          updateTabBadge(tabId);
        }
      });
    }
    if (chrome.tabs.onRemoved) {
      chrome.tabs.onRemoved.addListener((tabId) => {
        G.cacheData.delete(tabId);
        G.tabUrlMap.delete(tabId);
        if (G.playerErrors) G.playerErrors.delete(tabId);
        if (G.clickedLinksByTab) G.clickedLinksByTab.delete(tabId);
        if (G.capturedKeys && typeof G.capturedKeys.delete === "function") G.capturedKeys.delete(tabId);
        if (G.bypassTabs) G.bypassTabs.delete(tabId);
        if (G.blobMediaMap) G.blobMediaMap.delete(tabId);
        persistSessionState().catch(() => {});
      });
    }
  }

  // Restore state on service worker startup
  ensureSessionRestored();
}

if (typeof module !== "undefined" && module.exports) {
  module.exports = {
    persistSessionState,
    restoreSessionState,
    ensureSessionRestored,
    sendNativeRpc,
    updateTabBadge,
    updateTabDocument,
    probeMediaSize,
    onBeforeSendHeadersHandler,
    onHeadersReceivedHandler,
    onDownloadCreatedHandler,
    submitMediaCandidateToRadium,
    resolveCandidateForDownloadRequest,
    handleRuntimeMessage,
    downloadStateMachine,
    transferBlobToRadium,
    capturePostBodyFromRequest,
    consumeCapturedPostBody,
    registerRadiumContextMenus
  };
}
