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
    if (isHls && !isValidHlsManifestText(bodyText)) {
      const list = G.cacheData.get(tabId);
      if (Array.isArray(list)) {
        const idx = list.indexOf(candidate);
        if (idx >= 0) {
          list.splice(idx, 1);
          updateTabBadge(tabId);
          persistSessionState().catch(() => {});
          notifyPopupMediaUpdated(tabId);
        }
      }
      return false;
    }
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
          lower === "user-agent" || lower === "authorization" || lower === "content-type" ||
          lower === "accept-language" || lower === "accept" ||
          lower.startsWith("sec-ch-ua") || lower.startsWith("x-")) {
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
  // Ghost Set-Cookie harvesting: capture in-flight Set-Cookie pairs from response headers
  // as a fallback for WAF/session/CHIPS cookies that cookies.getAll() may miss.
  if (Array.isArray(details.responseHeaders)) {
    const harvestedCookies = [];
    for (const h of details.responseHeaders) {
      if (h && h.name && h.name.toLowerCase() === "set-cookie" && h.value) {
        const pair = String(h.value).split(";")[0].trim();
        if (pair && pair.includes("=")) harvestedCookies.push(pair);
      }
    }
    if (harvestedCookies.length > 0) {
      const existing = reqHeaders.Cookie || reqHeaders.cookie || "";
      const seen = new Set(existing.split(";").map(p => p.trim().split("=")[0]).filter(Boolean));
      const merged = existing ? [existing] : [];
      for (const pair of harvestedCookies) {
        const name = pair.split("=")[0].trim();
        if (name && !seen.has(name)) {
          seen.add(name);
          merged.push(pair);
        }
      }
      reqHeaders.Cookie = merged.join("; ");
      if (details.requestId && G.requestHeadersMap) {
        G.requestHeadersMap.set(details.requestId, reqHeaders);
      }
    }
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


