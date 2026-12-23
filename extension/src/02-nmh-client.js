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

const RPC_TIMEOUT_MS = 20000;
const CAPTURE_DEADLINE_MARGIN_MS = 2000;
const HOST_MISSING_BACKOFF_MS = 5000;
const hostMissingUntilByName = new Map();

function isDefiniteNotSentError(msg) {
  const m = String(msg || "").toLowerCase();
  return (
    m.includes("specified native messaging host not found") ||
    m.includes("access to the specified native messaging host is forbidden") ||
    m.includes("native messaging host has exited") ||
    m.includes("native messaging runtime unavailable") ||
    m.includes("disconnected port")
  );
}

function sendNativePortRequest(hostName, payload) {
  const until = hostMissingUntilByName.get(hostName) || 0;
  if (until > Date.now()) {
    const err = new Error(`Native host ${hostName} in missing backoff cooldown`);
    err.deliveryNotSent = true;
    return Promise.reject(err);
  }
  const record = getNativePortRecord(hostName);
  const requestId = String(payload.id);
  return new Promise((resolve, reject) => {
    const timer = setTimeout(() => {
      record.pending.delete(requestId);
      // Reset hung port to prevent head-of-line blocking on subsequent calls
      record.connected = false;
      if (nativePortRecords.get(hostName) === record) nativePortRecords.delete(hostName);
      try { record.port.disconnect(); } catch (_) {}
      const timeoutErr = new Error(`Native Messaging RPC timed out after ${RPC_TIMEOUT_MS}ms`);
      // Message was already posted to the port; delivery outcome is uncertain
      timeoutErr.deliveryUncertain = true;
      reject(timeoutErr);
    }, RPC_TIMEOUT_MS);
    record.pending.set(requestId, { resolve, reject, timer });
    try {
      record.port.postMessage(payload);
    } catch (error) {
      clearTimeout(timer);
      record.pending.delete(requestId);
      if (error && typeof error === "object") error.deliveryNotSent = true;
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
  captureSettingsPromise = sendNativeRpc("system.handshake", { protocolVersion: "1.0", noLaunch: true })
    .then((settings) => {
      const minBytes = Number(settings && settings.minCaptureSizeBytes);
      if (Number.isFinite(minBytes) && minBytes >= 0) G.minFileSizeBytes = minBytes;
      if (settings && typeof settings.captureEnabled === "boolean") {
        G.enableCapture = settings.captureEnabled;
      }
      if (settings && Array.isArray(settings.pausedSites) && typeof RadiumSitePause !== "undefined") {
        RadiumSitePause.syncFromApp(settings.pausedSites).catch(() => {});
      }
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
    "radium_reverseRedirects"
  ]);

  const cacheSource = data ? data.radium_cacheData : null;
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
  const disabledSource = data ? data.radium_disabledHosts : null;
  if (Array.isArray(disabledSource)) {
    for (const h of disabledSource) {
      G.disabledHosts.add(h);
    }
  }
  const tabUrlsSource = data ? data.radium_tabUrls : null;
  if (tabUrlsSource && G.tabUrlMap) {
    for (const [k, v] of Object.entries(tabUrlsSource)) {
      const tid = Number(k);
      if (!G.tabUrlMap.has(tid) && v) {
        G.tabUrlMap.set(tid, v);
      }
    }
  }
  const clicksSource = data ? data.radium_recentClicks : null;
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
  const respSource = data ? data.radium_recentResponses : null;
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
  if (!isYouTubeWatchOrShortsUrl(url)) return;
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
    const isIdempotentRead = (method === "system.handshake" || method === "download.getDecision");
    let lastErrorMsg = "Native Messaging runtime unavailable";
    let sawDeliveryUncertain = false;

    for (let attempt = 1; attempt <= 2; ++attempt) {
      for (const hostName of hostsToTry) {
        if (!hostName) continue;
        try {
          const res = await sendNativePortRequest(hostName, payload);
          hostMissingUntilByName.delete(hostName);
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
          if (errType === "MISSING_HOST_REGISTRATION" || errType === "UNAUTHORIZED_EXTENSION_ORIGIN") {
            hostMissingUntilByName.set(hostName, Date.now() + HOST_MISSING_BACKOFF_MS);
          }
          const definitelyNotSent = Boolean(err && err.deliveryNotSent) || isDefiniteNotSentError(lastErrorMsg);
          logPipelineStage(correlationId, "NATIVE_HOST_ATTEMPT_FAILED", {
            hostName,
            extensionId: callingExtId,
            attempt,
            error: lastErrorMsg,
            errorCategory: errType,
            deliveryUncertain: !definitelyNotSent
          });
          // FluxDown delivery-uncertainty invariant: never auto-replay a non-idempotent
          // command whose wire delivery may have already reached the desktop app.
          if (!definitelyNotSent && !isIdempotentRead) {
            sawDeliveryUncertain = true;
            const uncertainErr = new Error(lastErrorMsg);
            uncertainErr.category = errType;
            uncertainErr.extensionId = callingExtId;
            uncertainErr.deliveryUncertain = true;
            uncertainErr.deliveryNotSent = false;
            throw uncertainErr;
          }
        }
      }
      if (attempt < 2) {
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
    finalErr.deliveryUncertain = sawDeliveryUncertain;
    finalErr.deliveryNotSent = !sawDeliveryUncertain;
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

