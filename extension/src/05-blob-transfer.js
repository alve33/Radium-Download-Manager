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

