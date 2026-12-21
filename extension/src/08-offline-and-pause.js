// SPDX-License-Identifier: Apache-2.0
// Radium Browser Extension — Persisted Offline Capture Queue (B1) & Per-Site Pause (B2)
// Survives MV3 service-worker restarts via chrome.storage.local.

const RADIUM_OFFLINE_QUEUE_KEY = "radium_offline_capture_queue";
const RADIUM_PAUSED_SITES_KEY = "radium_paused_sites";
const RADIUM_MAX_OFFLINE_QUEUE = 128;

const RadiumSitePause = (() => {
  const paused = new Set();

  const normalizeHost = (raw) => {
    if (!raw || typeof raw !== "string") return "";
    let s = raw.trim().toLowerCase();
    try {
      if (s.includes("://")) s = new URL(s).hostname.toLowerCase();
    } catch (_) {
      s = s.replace(/^https?:\/\//, "").split(/[/?#:]/)[0];
    }
    return s.replace(/^\.+|\.+$/g, "");
  };

  const persist = async () => {
    if (typeof chrome !== "undefined" && chrome.storage && chrome.storage.local) {
      try {
        await chrome.storage.local.set({ [RADIUM_PAUSED_SITES_KEY]: Array.from(paused) });
      } catch (_) {}
    }
  };

  const load = async () => {
    if (typeof chrome !== "undefined" && chrome.storage && chrome.storage.local) {
      try {
        const res = await chrome.storage.local.get(RADIUM_PAUSED_SITES_KEY);
        const list = res && Array.isArray(res[RADIUM_PAUSED_SITES_KEY]) ? res[RADIUM_PAUSED_SITES_KEY] : [];
        paused.clear();
        for (const h of list) {
          const nh = normalizeHost(h);
          if (nh) paused.add(nh);
        }
      } catch (_) {}
    }
    return Array.from(paused);
  };

  const isSitePaused = (urlOrHost) => {
    const host = normalizeHost(urlOrHost);
    if (!host || paused.size === 0) return false;
    if (paused.has(host)) return true;
    for (const p of paused) {
      if (host.endsWith("." + p)) return true;
    }
    return false;
  };

  const setSitePaused = async (urlOrHost, shouldPause) => {
    const host = normalizeHost(urlOrHost);
    if (!host) return false;
    if (shouldPause) paused.add(host);
    else paused.delete(host);
    await persist();
    return shouldPause;
  };

  const syncFromApp = async (hosts) => {
    if (!Array.isArray(hosts)) return Array.from(paused);
    paused.clear();
    for (const h of hosts) {
      const nh = normalizeHost(h);
      if (nh) paused.add(nh);
    }
    await persist();
    return Array.from(paused);
  };

  const list = () => Array.from(paused);

  return { normalizeHost, load, isSitePaused, setSitePaused, syncFromApp, list };
})();

const RadiumOfflineQueue = (() => {
  const seenIds = new Set();
  let queue = [];
  let flushing = false;

  const persist = async () => {
    if (typeof chrome !== "undefined" && chrome.storage && chrome.storage.local) {
      try {
        await chrome.storage.local.set({ [RADIUM_OFFLINE_QUEUE_KEY]: queue });
      } catch (_) {}
    }
  };

  const load = async () => {
    if (typeof chrome !== "undefined" && chrome.storage && chrome.storage.local) {
      try {
        const res = await chrome.storage.local.get(RADIUM_OFFLINE_QUEUE_KEY);
        const list = res && Array.isArray(res[RADIUM_OFFLINE_QUEUE_KEY]) ? res[RADIUM_OFFLINE_QUEUE_KEY] : [];
        queue = list.slice(-RADIUM_MAX_OFFLINE_QUEUE);
        seenIds.clear();
        for (const item of queue) {
          if (item && item.captureId) seenIds.add(item.captureId);
        }
      } catch (_) {}
    }
    return queue.length;
  };

  const enqueue = async (payload) => {
    if (!payload || !payload.captureId) return false;
    if (seenIds.has(payload.captureId)) return false;
    seenIds.add(payload.captureId);
    queue.push({
      captureId: payload.captureId,
      payload,
      attempts: 0,
      nextRetryAt: Date.now() + 2000
    });
    if (queue.length > RADIUM_MAX_OFFLINE_QUEUE) {
      queue.splice(0, queue.length - RADIUM_MAX_OFFLINE_QUEUE);
    }
    await persist();
    return true;
  };

  const flush = async (sendFn) => {
    if (flushing || typeof sendFn !== "function" || queue.length === 0) return { delivered: 0, remaining: queue.length };
    flushing = true;
    let delivered = 0;
    const now = Date.now();
    const keep = [];
    try {
      for (const item of queue) {
        if (item.nextRetryAt > now) {
          keep.push(item);
          continue;
        }
        try {
          const resp = await sendFn(item.payload);
          if (resp && resp.accepted) {
            ++delivered;
            continue;
          }
        } catch (_) {}
        item.attempts = (item.attempts || 0) + 1;
        const delayMs = Math.min(60000, 2000 * Math.pow(2, Math.min(item.attempts, 5)));
        item.nextRetryAt = Date.now() + delayMs;
        keep.push(item);
      }
      queue = keep;
      await persist();
    } finally {
      flushing = false;
    }
    return { delivered, remaining: queue.length };
  };

  const size = () => queue.length;
  const clear = async () => {
    queue = [];
    seenIds.clear();
    await persist();
  };

  return { load, enqueue, flush, size, clear };
})();

// Warm both persisted stores on SW startup (safe no-op in tests without chrome.storage)
if (typeof chrome !== "undefined" && chrome.storage && chrome.storage.local) {
  Promise.all([RadiumSitePause.load(), RadiumOfflineQueue.load()]).catch(() => {});
}

if (typeof module !== "undefined" && module.exports) {
  module.exports.RadiumSitePause = RadiumSitePause;
  module.exports.RadiumOfflineQueue = RadiumOfflineQueue;
}
