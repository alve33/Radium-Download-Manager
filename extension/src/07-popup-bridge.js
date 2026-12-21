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

      // Trigger real backend YouTube prewarm/resolution instead of fabricating synthetic qualities
      if (currentList.length === 0 && isYouTubeWatchOrShortsUrl(targetTabUrl) && !isSiteDisabled(targetTabUrl) && !(G.playerErrors && G.playerErrors.has(resolvedTabId))) {
        triggerYouTubePrewarm(targetTabUrl).catch(() => {});
      }

      return sendNativeRpc("system.handshake", { protocolVersion: "1.0" })
        .then((hs) => {
          if (hs && hs.protocolVersion && typeof RadiumOfflineQueue !== "undefined") {
            RadiumOfflineQueue.flush((p) => sendNativeRpc("download.offer", p)).catch(() => {});
          }
          sendResponse({
            success: true,
            desktopConnected: Boolean(hs && hs.protocolVersion),
            workersAvailable: Boolean(hs && hs.workersAvailable),
            captureEnabled: G.enableCapture,
            siteDisabled: isSiteDisabled(targetTabUrl) || (typeof RadiumSitePause !== "undefined" && RadiumSitePause.isSitePaused(targetTabUrl)),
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
      if (typeof RadiumSitePause !== "undefined") {
        RadiumSitePause.setSitePaused(msg.tabUrl, !msg.enabled).catch(() => {});
      }
      persistSessionState().catch(() => {});
    }
    sendResponse({ success: true, enabled: msg.enabled });
    return true;
  }

  if (msg.action === "getPausedSites") {
    sendResponse({
      success: true,
      sites: typeof RadiumSitePause !== "undefined" ? RadiumSitePause.list() : []
    });
    return true;
  }

  if (msg.action === "syncPausedSites" && Array.isArray(msg.sites)) {
    const p = typeof RadiumSitePause !== "undefined"
      ? RadiumSitePause.syncFromApp(msg.sites)
      : Promise.resolve([]);
    p.then((sites) => sendResponse({ success: true, sites }))
     .catch(() => sendResponse({ success: false, sites: [] }));
    return true;
  }

  if (msg.action === "flushOfflineQueue") {
    const p = typeof RadiumOfflineQueue !== "undefined"
      ? RadiumOfflineQueue.flush((payload) => sendNativeRpc("download.offer", payload))
      : Promise.resolve({ delivered: 0, remaining: 0 });
    p.then((res) => sendResponse(Object.assign({ success: true }, res)))
     .catch(() => sendResponse({ success: false, delivered: 0, remaining: 0 }));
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
        const errMsg = err ? err.message : String(err);
        // Notify user if transfer failed after initial ack so failure is never silent
        if (responseSent && typeof chrome !== "undefined" && chrome.notifications && typeof chrome.notifications.create === "function") {
          try {
            chrome.notifications.create({
              type: "basic",
              iconUrl: "icon/icon-48.png",
              title: "Radium Download Manager",
              message: `Blob transfer failed for ${filename || "file"}: ${errMsg}`
            });
          } catch (_) {}
        }
        logPipelineStage(correlationId, "BLOB_DIRECT_INTERCEPTION_FAILED", {
          error: errMsg,
          fallbackToBrowser: !responseSent
        });
        replyOnce({ success: false, fallbackToBrowser: true, error: errMsg });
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

