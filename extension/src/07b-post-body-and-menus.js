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
        // Mister POST discipline: fatal UTF-8 decode prevents corrupting binary uploads;
        // leave multipart/binary POST downloads to the browser.
        try {
          post = new TextDecoder("utf-8", { fatal: true }).decode(merged);
        } catch (_) {
          return;
        }
        const reqHdrs = (details.requestId && G.requestHeadersMap) ? (G.requestHeadersMap.get(details.requestId) || {}) : {};
        const ctKey = Object.keys(reqHdrs).find(k => k.toLowerCase() === "content-type");
        const detectedCt = ctKey ? String(reqHdrs[ctKey] || "") : "";
        if (/^multipart\//i.test(detectedCt)) {
          return;
        }
        postType = detectedCt || "application/octet-stream";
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
      const isMagnet = /^magnet:\?/i.test(targetUrl);
      if (!targetUrl || !/^(?:https?:|magnet:\?)/i.test(targetUrl)) return;
      const tabUrl = (tab && tab.url) || info.pageUrl || "";
      const headers = {};
      if (!isMagnet) {
        if (tabUrl) headers.Referer = tabUrl;
        try {
          const cookieHeader = await collectCookiesForDownload(targetUrl, tabUrl);
          if (cookieHeader) headers.Cookie = cookieHeader;
        } catch (_) {}
        if (typeof navigator !== "undefined" && navigator.userAgent) {
          headers["User-Agent"] = navigator.userAgent;
        }
      }
      const postInfo = isMagnet ? null : consumeCapturedPostBody(targetUrl);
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
      sendNativeRpc("download.offer", payload).catch((err) => {
        const definitelyNotSent = Boolean(err && err.deliveryNotSent) && !(err && err.deliveryUncertain);
        if (definitelyNotSent && typeof RadiumOfflineQueue !== "undefined") {
          RadiumOfflineQueue.enqueue(Object.assign({ captureId: payload.correlationId }, payload)).catch(() => {});
        }
        if (typeof chrome !== "undefined" && chrome.notifications && typeof chrome.notifications.create === "function") {
          try {
            chrome.notifications.create({
              type: "basic",
              iconUrl: "icon/icon-48.png",
              title: "Radium Download Manager",
              message: (err && err.deliveryUncertain)
                ? "Download delivery uncertain. Check Radium before retrying."
                : (definitelyNotSent
                  ? "Radium Desktop offline. Queued download for retry when connected."
                  : "Could not reach Radium Desktop. Ensure it is running.")
            });
          } catch (_) {}
        }
      });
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
    if (chrome.downloads.onChanged) {
      chrome.downloads.onChanged.addListener((delta) => {
        if (delta && delta.state && (delta.state.current === "complete" || delta.state.current === "interrupted")) {
          if (downloadStateMachine && typeof downloadStateMachine.removeRecord === "function") {
            downloadStateMachine.removeRecord(delta.id);
          }
        }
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

