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

  // Ensure SW-restarted correlation maps are restored before evaluating interception
  if (typeof ensureSessionRestored === "function") {
    try { await ensureSessionRestored(); } catch (_) {}
  }

  const isIncognito = Boolean(downloadItem.incognito);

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

  // 1b. Per-site pause check (B2)
  if (typeof RadiumSitePause !== "undefined" &&
      (RadiumSitePause.isSitePaused(downloadItem.referrer) ||
       RadiumSitePause.isSitePaused(downloadItem.finalUrl || downloadItem.url))) {
    rec.state = "IGNORED";
    invokeSuggest();
    return { intercepted: false, reason: "SITE_PAUSED" };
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
  if (clickedInfo) rec.clickedInfo = clickedInfo;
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
        const deadlineMargin = (typeof CAPTURE_DEADLINE_MARGIN_MS === "number") ? CAPTURE_DEADLINE_MARGIN_MS : 2000;
        const rpcTimeout = (typeof RPC_TIMEOUT_MS === "number") ? RPC_TIMEOUT_MS : 20000;
        const clickTs = (rec.clickedInfo && (rec.clickedInfo.time || rec.clickedInfo.clickTime))
          ? (rec.clickedInfo.time || rec.clickedInfo.clickTime)
          : Date.now();
        const offerPayload = {
          url: targetUrl,
          originalUrl: rec.originalUrl,
          filename: cleanFilename,
          fileSize: fileSize > 0 ? fileSize : 0,
          mime,
          tabUrl: pageReferrer,
          bypassModifier: false,
          private: isIncognito,
          incognito: isIncognito,
          correlationId: rec.correlationId,
          clientClickTime: clickTs,
          deadline: Date.now() + Math.max(3000, rpcTimeout - deadlineMargin),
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
        // Suppress browser download shelf activation on accepted handoff; browser copy is cancelled next.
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
      // FluxDown delivery-uncertainty invariant: if the request may already have reached
      // the desktop app (timeout/lost response), do NOT auto-resume a duplicate browser copy.
      const isUncertain = Boolean(err && err.deliveryUncertain && !err.deliveryNotSent);
      rec.state = isUncertain ? "DELIVERY_UNCERTAIN" : "BROWSER_FALLBACK";
      logPipelineStage(rec.correlationId, isUncertain ? "DELIVERY_UNCERTAIN" : "FALLBACK", {
        downloadId: rec.downloadId,
        error: err ? err.message : String(err),
        mechanism: rec.mechanism
      });
      logPipelineStage(rec.correlationId, "INTERCEPTION_FAILED", {
        downloadId: rec.downloadId,
        error: err ? err.message : String(err),
        mechanism: rec.mechanism,
        deliveryUncertain: isUncertain,
        stage: "STAGE_FAILURE_RECOVERY"
      });
      if (!isUncertain) {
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
      }
      if (typeof chrome !== "undefined" && chrome.notifications && typeof chrome.notifications.create === "function") {
        try {
          chrome.notifications.create({
            type: "basic",
            iconUrl: "icon/icon-48.png",
            title: "Radium Download Manager",
            message: `Delivery status unclear for ${cleanFilename || "download"}. Check Radium before retrying.`
          });
        } catch (_) {}
      }
      return { intercepted: false, deliveryUncertain: true, fallbackToBrowser: false, error: err ? err.message : String(err), correlationId: rec.correlationId };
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
        // Mark URL as bypassed before fallback download so onDeterminingFilename never re-intercepts it
        try {
          if (G.bypassUrls instanceof Set) G.bypassUrls.add(candidate.url);
          if (G.bypassUrls instanceof Map) G.bypassUrls.set(candidate.url, Date.now());
          Promise.resolve(chrome.downloads.download({ url: candidate.url }, (dlId) => {
            if (chrome.runtime) void chrome.runtime.lastError;
            if (typeof dlId === "number" && G.bypassDownloadIds instanceof Set) {
              G.bypassDownloadIds.add(dlId);
            }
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
