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
