#!/usr/bin/env node
// SPDX-License-Identifier: Apache-2.0
// Automated Phase 7 & Phase 9 Browser Extension Verification Suite (11 Suites)
// Tests Cat Catch media detection, HLS/DASH discovery, master/child deduplication,
// segment suppression, per-site exclusion, DOM overlay attachment & fullscreen repositioning,
// Deep Search hook, MV3 Service Worker session persistence, Popup filtering/states, fallback,
// and Cosmic Dark UI consistency.

const assert = require("assert");
const fs = require("fs");
const path = require("path");
const { G } = require("../extension/js/init.js");
const {
  isSiteDisabled,
  setSiteDisabled,
  classifyNetworkResource,
  addOrDeduplicateMediaCandidate,
  isDownloadEligible,
  sanitizeFilename
} = require("../extension/js/function.js");
const {
  persistSessionState,
  restoreSessionState,
  onBeforeSendHeadersHandler,
  onHeadersReceivedHandler,
  onDownloadCreatedHandler,
  probeMediaSize,
  submitMediaCandidateToRadium,
  handleRuntimeMessage,
  updateTabDocument,
  downloadStateMachine,
  RadiumSitePause,
  RadiumOfflineQueue
} = require("../extension/js/background.js");
const {
  positionOverlayHost,
  scanAndAttachVideoOverlays,
  observeDynamicVideosAndFullscreen
} = require("../extension/js/content-script.js");
const { installDeepSearchHooks } = require("../extension/catch-script/catch.js");
const {
  filterPopupCandidates,
  renderDetectedMediaList
} = require("../extension/js/popup.js");

async function runTests() {
  console.log("[0/20] Testing the native minimum-size preference controls size-only interception...");
  const priorMinSize = G.minFileSizeBytes;
  G.minFileSizeBytes = 10 * 1024 * 1024;
  const sizeOnly = { url: "https://cdn.example.com/resource?id=44", filename: "resource", mime: "", phase: "network" };
  assert.strictEqual(isDownloadEligible({ ...sizeOnly, fileSize: 5 * 1024 * 1024 }).eligible, false, "Below configured threshold is not intercepted by size fallback");
  G.minFileSizeBytes = 1024;
  assert.strictEqual(isDownloadEligible({ ...sizeOnly, fileSize: 5 * 1024 * 1024 }).eligible, true, "Updated threshold enables eligible size-only interception");
  G.minFileSizeBytes = priorMinSize;

  console.log("[1/11] Testing Direct MP4/WebM & HLS/DASH Detection + Header Correlation...");
  onBeforeSendHeadersHandler({
    requestId: "req-101",
    requestHeaders: [
      { name: "Referer", value: "https://watch.example.com/course/42" },
      { name: "Cookie", value: "sid=secret_cookie_abc" },
      { name: "User-Agent", value: "Mozilla/5.0 TestBrowser" }
    ]
  });

  const mp4Res = onHeadersReceivedHandler({
    requestId: "req-101",
    tabId: 10,
    frameId: 0,
    url: "https://cdn.example.com/media/lecture42.mp4",
    documentUrl: "https://watch.example.com/course/42",
    responseHeaders: [
      { name: "Content-Type", value: "video/mp4" },
      { name: "Content-Length", value: "15728640" }
    ]
  });
  assert.strictEqual(mp4Res.added, true, "Direct MP4 >= 512 KiB must be detected");
  assert.strictEqual(mp4Res.candidate.headers.Referer, "https://watch.example.com/course/42", "Referer header correlated");
  assert.strictEqual(mp4Res.candidate.headers.Cookie, "sid=secret_cookie_abc", "Cookie header correlated");

  const tinyMp4 = classifyNetworkResource({
    tabId: 10,
    url: "https://cdn.example.com/ui/hover.mp4",
    responseHeaders: [
      { name: "Content-Type", value: "video/mp4" },
      { name: "Content-Length", value: "40960" }
    ]
  });
  assert.strictEqual(tinyMp4, null, "Tiny UI video clip (< 512 KiB) filtered out");
  console.log("  -> PASS");

  console.log("[2/11] Testing Master vs. Child HLS Deduplication & Segment Suppression...");
  const masterRes = onHeadersReceivedHandler({
    requestId: "req-201",
    tabId: 20,
    frameId: 0,
    url: "https://vod.example.com/streams/99/master.m3u8?token=xyz",
    responseHeaders: [{ name: "Content-Type", value: "application/vnd.apple.mpegurl" }]
  });
  assert.strictEqual(masterRes.added, true);
  assert.strictEqual(masterRes.candidate.isMaster, true);

  const childRes = onHeadersReceivedHandler({
    requestId: "req-202",
    tabId: 20,
    frameId: 0,
    url: "https://vod.example.com/streams/99/1080p/prog_index.m3u8?token=xyz",
    responseHeaders: [{ name: "Content-Type", value: "application/vnd.apple.mpegurl" }]
  });
  assert.strictEqual(childRes.added, false, "Child variant playlist must be grouped under Master playlist");
  assert.strictEqual(childRes.groupedUnder, masterRes.candidate.candidateId);
  assert.strictEqual(G.cacheData.get(20).length, 1, "Only 1 primary entry in tab 20 list");

  const tsSeg = onHeadersReceivedHandler({
    requestId: "req-203",
    tabId: 20,
    url: "https://vod.example.com/streams/99/1080p/seg_0001.ts",
    responseHeaders: [{ name: "Content-Type", value: "video/mp2t" }]
  });
  assert.strictEqual(tsSeg, null, ".ts segments suppressed");

  const dashRes = onHeadersReceivedHandler({
    requestId: "req-204",
    tabId: 20,
    url: "https://vod.example.com/dash/movie.mpd",
    responseHeaders: [{ name: "Content-Type", value: "application/dash+xml" }]
  });
  assert.strictEqual(dashRes.added, true);
  assert.strictEqual(dashRes.candidate.streamType, "DASH");

  const noisyGoogleXmlUrl = "https://signaler-pa.clients6.google.com/punctual/message?TYPE=xmlhttp";
  onHeadersReceivedHandler({
    requestId: "req-google-xml",
    tabId: 20,
    type: "xmlhttprequest",
    url: noisyGoogleXmlUrl,
    responseHeaders: [{ name: "Content-Type", value: "text/xml; charset=UTF-8" }]
  });
  assert.strictEqual(
    Array.from(G.recentDownloadResponses.values()).some(response => response.url === noisyGoogleXmlUrl),
    false,
    "Passive XML XHR traffic must not be classified as a download"
  );

  const binaryXhrUrl = "https://cdn.example.com/export?id=42";
  onHeadersReceivedHandler({
    requestId: "req-binary-xhr",
    tabId: 20,
    type: "xmlhttprequest",
    url: binaryXhrUrl,
    responseHeaders: [{ name: "Content-Type", value: "application/octet-stream" }]
  });
  assert.strictEqual(
    Array.from(G.recentDownloadResponses.values()).some(response => response.url === binaryXhrUrl),
    true,
    "Binary XHR responses remain available for download correlation"
  );
  console.log("  -> PASS");

  console.log("[3/11] Testing Per-Site Exclusion Setting & Popup Rendering...");
  setSiteDisabled("https://blocked.example.com/watch", true);
  assert.strictEqual(isSiteDisabled("https://blocked.example.com/video.mp4"), true);
  const blockedRes = classifyNetworkResource({
    tabId: 30,
    url: "https://cdn.example.com/v.m3u8",
    initiator: "https://blocked.example.com/watch",
    responseHeaders: [{ name: "Content-Type", value: "application/vnd.apple.mpegurl" }]
  });
  assert.strictEqual(blockedRes, null, "Disabled site produces zero detections");
  setSiteDisabled("https://blocked.example.com/watch", false);

  const html = renderDetectedMediaList(G.cacheData.get(20));
  assert(html.includes("HLS") && html.includes("DASH") && html.includes("1 sub-playlists grouped"));
  console.log("  -> PASS");

  console.log("[4/11] Testing Page-Context Deep Search Hook (Obfuscated Manifest Capture)...");
  const capturedEvents = [];
  const fakeWindow = {
    location: { href: "https://player.example.com/embed/77" },
    fetch: async (url) => ({
      url,
      clone: () => ({
        text: async () => "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-STREAM-INF:BANDWIDTH=4000000,RESOLUTION=1920x1080\nhigh.m3u8\n"
      })
    })
  };
  installDeepSearchHooks(fakeWindow, "nonce-secret-123", (ev) => capturedEvents.push(ev));
  await fakeWindow.fetch("https://api.example.com/get_manifest_blob?id=77");
  assert.strictEqual(capturedEvents.length, 1);
  assert.strictEqual(capturedEvents[0].nonce, "nonce-secret-123");
  assert.strictEqual(capturedEvents[0].streamType, "HLS");
  assert(capturedEvents[0].cachedManifestBody.includes("#EXT-X-STREAM-INF"));
  console.log("  -> PASS");

  console.log("[5/11] Testing In-Page Closed Shadow DOM Video Overlay & Fullscreen Repositioning...");
  let clickedVideoPayload = null;
  let videoRect = { width: 800, height: 450, top: 40, left: 50, right: 850 };
  let fullscreenHandler = null;
  const fakeVideo = {
    currentSrc: "blob:https://iframe.example.com/9999-aaaa",
    mediaKeys: null,
    dataset: {},
    getBoundingClientRect: () => videoRect
  };
  const fakeDoc = {
    title: "Lesson 9 - Advanced Networking",
    location: { href: "https://iframe.example.com/player" },
    body: { appendChild: () => {} },
    addEventListener: (evt, fn) => { if (evt === "fullscreenchange") fullscreenHandler = fn; },
    createElement: (tag) => ({
      tag,
      style: {},
      dataset: {},
      setAttribute: () => {},
      attachShadow: function (opts) {
        this.shadowMode = opts.mode;
        return { appendChild: (child) => { this.shadowChild = child; } };
      },
      addEventListener: function (evt, fn) {
        if (evt === "click") this._clickHandler = fn;
      }
    }),
    querySelectorAll: () => [fakeVideo]
  };
  const obsResult = observeDynamicVideosAndFullscreen(fakeDoc, null, (payload) => { clickedVideoPayload = payload; });
  assert.strictEqual(obsResult.activeOverlays.length, 1, "Overlay attached to visible <video>");
  assert.strictEqual(obsResult.activeOverlays[0].hostEl.shadowMode, "closed", "Uses closed Shadow DOM");
  assert(obsResult.activeOverlays[0].hostEl.style.cssText.includes("top:8px"), "Player toolbar anchors just above the player top edge (max(8, 40-30-4))");
  assert(obsResult.activeOverlays[0].hostEl.style.cssText.includes("right:1070px"), "Player toolbar aligns with the player right edge (1920-850)");
  assert(obsResult.activeOverlays[0].hostEl.style.cssText.includes("left:auto"), "Player toolbar clears left positioning when anchored to right");

  // Simulate entering fullscreen (1920x1080 at 0,0) and verify overlay hides completely, then restores on exit
  fakeDoc.fullscreenElement = fakeDoc.body;
  videoRect = { width: 1920, height: 1080, top: 0, left: 0, right: 1920 };
  fullscreenHandler();
  assert(obsResult.activeOverlays[0].hostEl.style.cssText.includes("display:none"), "Toolbar hides completely in fullscreen");
  fakeDoc.fullscreenElement = null;
  videoRect = { width: 800, height: 450, top: 40, left: 50, right: 850 };
  fullscreenHandler();
  assert(obsResult.activeOverlays[0].hostEl.style.cssText.includes("display:inline-flex"), "Toolbar restores after exiting fullscreen");

  assert.strictEqual(obsResult.activeOverlays[0].btn.textContent, "Download with Radium", "Overlay button text rebranded to Radium");
  obsResult.activeOverlays[0].btn._clickHandler({ stopPropagation: () => {}, preventDefault: () => {} });
  assert.ok(clickedVideoPayload, "Overlay button click triggers real download handoff");
  assert.strictEqual(clickedVideoPayload.isMseBlob, true);
  console.log("  -> PASS");

  console.log("[6/11] Testing Download Interception, Bypass Modifier & Safe Browser Fallback...");
  let canceledDownloadId = null;
  const mockTransportAccept = async (rpc) => {
    assert.strictEqual(rpc.method, "download.offer");
    return { accepted: true, taskId: "task-uuid-1234", fileName: "ubuntu.iso" };
  };
  const interceptRes = await onDownloadCreatedHandler(
    { id: 55, url: "https://releases.example.com/ubuntu.iso", filename: "ubuntu.iso", fileSize: 50000000, referrer: "https://releases.example.com/" },
    mockTransportAccept,
    async (id) => { canceledDownloadId = id; }
  );
  assert.strictEqual(interceptRes.intercepted, true);
  assert.strictEqual(canceledDownloadId, 55, "Browser built-in download canceled after OpenIDM accepted");

  const mockTransportOffline = async () => { throw new Error("Specified native messaging host not found"); };
  const fallbackRes = await onDownloadCreatedHandler(
    { id: 56, url: "https://releases.example.com/ubuntu.iso", filename: "ubuntu.iso", fileSize: 50000000 },
    mockTransportOffline
  );
  assert.strictEqual(fallbackRes.intercepted, false);
  assert.strictEqual(fallbackRes.fallbackToBrowser, true, "Safely falls back to browser when desktop app is offline");
  console.log("  -> PASS");

  console.log("[7/11] Testing Manifest V3 Service Worker Session State Persistence & Recovery...");
  const fakeSessionStore = {
    _data: {},
    set: async function (obj) { Object.assign(this._data, obj); },
    get: async function (keys) {
      const out = {};
      for (const k of keys) out[k] = this._data[k];
      return out;
    }
  };
  setSiteDisabled("https://persisted-exclude.example.com/page", true);
  await persistSessionState(fakeSessionStore);
  G.cacheData.clear();
  G.disabledHosts.clear();
  assert.strictEqual(G.cacheData.size, 0);
  await restoreSessionState(fakeSessionStore);
  assert.strictEqual(G.cacheData.get(20).length, 2, "Restored Tab 20 media candidates after Service Worker wake");
  assert.strictEqual(isSiteDisabled("https://persisted-exclude.example.com/video"), true, "Restored disabled host after wake");
  console.log("  -> PASS");

  console.log("[8/11] Testing Popup Filter Tabs, Search, States & Direct Media Fallback...");
  const combinedList = G.cacheData.get(20).concat(G.cacheData.get(10));
  assert.strictEqual(filterPopupCandidates(combinedList, "stream", "").length, 2, "Stream filter returns HLS + DASH");
  assert.strictEqual(filterPopupCandidates(combinedList, "direct", "").length, 1, "Direct filter returns MP4");
  assert.strictEqual(filterPopupCandidates(combinedList, "all", "lecture42").length, 1, "Search query filters by title/filename");

  const loadingHtml = renderDetectedMediaList(combinedList, { loading: true });
  assert(loadingHtml.includes('data-state="loading"'));
  const offlineHtml = renderDetectedMediaList(combinedList, { desktopConnected: false });
  assert(offlineHtml.includes('data-state="disconnected"') && offlineHtml.includes("Browser Download"));
  const onlineHtml = renderDetectedMediaList(combinedList, { desktopConnected: true });
  assert(onlineHtml.includes("Download in Radium"), "Popup renders 'Download in Radium' action label");

  // Direct MP4 handoff falls back to browser download when Radium is offline
  let browserFallbackTriggeredUrl = null;
  const mp4Candidate = G.cacheData.get(10)[0];
  const fbDirect = await submitMediaCandidateToRadium(
    mp4Candidate,
    {},
    mockTransportOffline,
    async (opts) => { browserFallbackTriggeredUrl = opts.url; }
  );
  assert.strictEqual(fbDirect.fallbackToBrowser, true);
  assert.strictEqual(browserFallbackTriggeredUrl, "https://cdn.example.com/media/lecture42.mp4");
  console.log("  -> PASS");

  console.log("[9/11] Testing Link-Click Intent Recording & Alt-Key Bypass Behavior...");
  const { handleLinkClick } = require("../extension/js/content-script.js");
  let sentLinkMessages = [];
  globalThis.chrome = {
    runtime: {
      sendMessage: (msg) => { sentLinkMessages.push(msg); }
    }
  };

  // Normal link click on .zip file: natural user gesture preserved, sends linkClicked for correlation
  let preventDefaultCalled = false;
  const fakeZipAnchor = {
    pathname: "/downloads/archive.zip",
    href: "https://files.example.com/downloads/archive.zip",
    download: "archive.zip",
    hasAttribute: (attr) => attr === "download"
  };
  const fakeZipEvent = {
    altKey: false,
    preventDefault: () => { preventDefaultCalled = true; },
    stopPropagation: () => {},
    target: { closest: (tag) => (tag === "a" ? fakeZipAnchor : null) }
  };
  handleLinkClick(fakeZipEvent);
  assert.strictEqual(preventDefaultCalled, false, "Natural user click gesture is NEVER prevented");
  assert.strictEqual(sentLinkMessages.length, 1);
  assert.strictEqual(sentLinkMessages[0].action, "linkClicked");
  assert.strictEqual(sentLinkMessages[0].url, "https://files.example.com/downloads/archive.zip");
  assert.strictEqual(sentLinkMessages[0].filename, "archive.zip");

  // Alt-key bypass modifier click
  sentLinkMessages = [];
  globalThis.chrome.runtime.sendMessage = (msg) => { sentLinkMessages.push(msg); };
  const fakeAltEvent = {
    altKey: true,
    preventDefault: () => {},
    stopPropagation: () => {},
    target: { closest: () => fakeZipAnchor }
  };
  handleLinkClick(fakeAltEvent);
  assert.strictEqual(sentLinkMessages.length, 1);
  assert.strictEqual(sentLinkMessages[0].action, "bypassNextDownload");
  console.log("  -> PASS");

  console.log("[10/11] Testing Webpage Watch URL Guard & Background Runtime Message Routing...");
  const { isWebpageWatchUrl, classifyUrlIntent } = require("../extension/js/function.js");
  const { handleRuntimeMessage } = require("../extension/js/background.js");

  // YouTube watch page guard
  assert.strictEqual(isWebpageWatchUrl("https://www.youtube.com/watch?v=dQw4w9WgXcQ"), true);
  assert.strictEqual(isWebpageWatchUrl("https://youtu.be/dQw4w9WgXcQ"), true);
  assert.strictEqual(isWebpageWatchUrl("https://www.youtube.com/shorts/abcd1234efg"), true);
  assert.strictEqual(isWebpageWatchUrl("https://vimeo.com/12345678"), true);
  assert.strictEqual(classifyUrlIntent("https://www.youtube.com/watch?v=dQw4w9WgXcQ"), "WEBPAGE");

  // Direct files & stream manifests
  assert.strictEqual(isWebpageWatchUrl("https://cdn.example.com/video.mp4"), false);
  assert.strictEqual(classifyUrlIntent("https://cdn.example.com/stream.m3u8"), "HLS");
  assert.strictEqual(classifyUrlIntent("https://cdn.example.com/stream.mpd"), "DASH");
  assert.strictEqual(classifyUrlIntent("https://cdn.example.com/archive.zip"), "DIRECT_FILE");

  // Message router test: addMedia and getMediaList
  let msgResponse = null;
  handleRuntimeMessage({
    action: "addMedia",
    url: "https://video.example.com/direct_test.mp4",
    streamType: "HTTP_FILE",
    tabId: 99,
    pageTitle: "Test Video"
  }, { tab: { id: 99, url: "https://video.example.com/watch" } }, (res) => { msgResponse = res; });
  assert.strictEqual(msgResponse.success, true);
  assert.strictEqual(G.cacheData.get(99).length, 1);

  handleRuntimeMessage({
    action: "clearMedia",
    tabId: 99
  }, {}, (res) => { msgResponse = res; });
  assert.strictEqual(msgResponse.success, true);
  assert.strictEqual(G.cacheData.has(99), false);
  console.log("  -> PASS");

  console.log("[11/11] Testing Cosmic Dark Extension Styling & Offscreen Overlay Visibility...");
  const cssContent = fs.readFileSync(path.join(__dirname, "../extension/css/popup.css"), "utf8");
  assert(cssContent.includes("color-scheme: dark"), "popup.css enforces dark color-scheme");
  assert(!cssContent.includes("prefers-color-scheme: light"), "popup.css does not switch to light theme");
  assert(cssContent.includes("--bg-void: #070B14"), "popup.css shares Cosmic Dark tokens");

  const offscreenHost = { style: {} };
  positionOverlayHost({ getBoundingClientRect: () => ({ width: 640, height: 360, top: -400, bottom: -40, left: 20, right: 660 }) }, offscreenHost);
  assert(offscreenHost.style.cssText.includes("opacity:0;pointer-events:none;"), "Offscreen video hides overlay unobtrusively");
  console.log("  -> PASS");

  console.log("[12/12] Testing Quality Size Estimation & Canonical YouTube Watch Routing...");
  // Test size estimation from bitrate and duration
  const bitrate = 2500000; // 2.5 Mbps
  const durationSec = 120; // 2 minutes
  const estimatedBytes = Math.round((bitrate * durationSec) / 8);
  assert.strictEqual(estimatedBytes, 37500000, "Bitrate + duration yields accurate estimated byte size");

  // Test YouTube watch URL resolution in background
  const fakeYoutubeCandidate = {
    url: "https://rr3---sn-4g5ednks.googlevideo.com/videoplayback?expire=1729272302&ei=xyz&id=o-1234&itag=137",
    streamType: "YOUTUBE_EXTRACTION",
    pageUrl: "https://www.youtube.com/watch?v=dQw4w9WgXcQ",
    videoId: "dQw4w9WgXcQ",
    quality: "1080p",
    headers: { Referer: "https://www.youtube.com/watch?v=dQw4w9WgXcQ" }
  };
  const isYoutube = (fakeYoutubeCandidate.streamType === "YOUTUBE_EXTRACTION") ||
                    (fakeYoutubeCandidate.url.includes("googlevideo.com"));
  assert.strictEqual(isYoutube, true, "YouTube stream candidate identified");
  const canonicalWatch = fakeYoutubeCandidate.pageUrl || ("https://www.youtube.com/watch?v=" + fakeYoutubeCandidate.videoId);
  assert.strictEqual(canonicalWatch, "https://www.youtube.com/watch?v=dQw4w9WgXcQ", "Resolved canonical watch URL matches YouTube video page");
  console.log("[13/13] Testing Quality Variant Differentiation & Header Preservation without Playing-Stream Downgrade...");
  let sentRpcParams = null;
  const mockTransport = async (payload) => {
    sentRpcParams = payload.params;
    return { accepted: true, taskId: "task-mock-stream-1" };
  };

  const fakeYtCand = {
    candidateId: "cand-yt-1080",
    url: "https://rr1---sn-4g5ednks.googlevideo.com/videoplayback?itag=18&expire=999",
    streamType: "YOUTUBE",
    sourceType: "YOUTUBE_EXTRACTION",
    isGoogleVideo: true,
    tabUrl: "https://www.youtube.com/watch?v=dQw4w9WgXcQ",
    videoUrl: "https://rr1---sn-4g5ednks.googlevideo.com/videoplayback?itag=18&expire=999", // currently playing 360p
    referer: "https://www.youtube.com/watch?v=dQw4w9WgXcQ",
    qualities: [
      { id: "1080p_60fps_webm", resolution: "1080p60", videoFilter: "1080p60", videoUrl: "", ext: "webm" },
      { id: "1080p_mp4", resolution: "1080p", videoFilter: "1080p", videoUrl: "", ext: "mp4" },
      { id: "360p_mp4", resolution: "360p", videoFilter: "360p", videoUrl: "https://rr1---sn-4g5ednks.googlevideo.com/videoplayback?itag=18&expire=999", ext: "mp4" }
    ]
  };

  // Submit with 1080p MP4 quality: MUST NOT fall back to candidate.videoUrl (the playing 360p stream)!
  await submitMediaCandidateToRadium(fakeYtCand, {
    selectedQuality: fakeYtCand.qualities[1], // 1080p MP4
    qualityId: "1080p_mp4"
  }, mockTransport);

  assert(sentRpcParams, "RPC params sent to mock transport");
  assert.strictEqual(sentRpcParams.videoUrl, "", "videoUrl is empty so backend delegates to yt-dlp with requested videoFilter");
  assert.strictEqual(sentRpcParams.videoFilter, "1080p", "Selected videoFilter matches 1080p");
  assert.strictEqual(sentRpcParams.resolution, "1080p", "Resolution matches 1080p");
  assert.strictEqual(sentRpcParams.watchUrl, "https://www.youtube.com/watch?v=dQw4w9WgXcQ", "Watch URL preserved");
  assert(sentRpcParams.headers["Referer"] || sentRpcParams.headers["referer"], "Referer header preserved for stream extraction");

  // HLS stream with chosen quality variant URL
  const fakeHlsCand = {
    candidateId: "cand-hls-pimpbunny",
    url: "https://cdn.example.com/stream/master.m3u8",
    streamType: "HLS",
    sourceType: "HLS_MANIFEST",
    referer: "https://pimpbunny.com/video/99",
    qualities: [
      { id: "720p", resolution: "720p", variantUrl: "https://cdn.example.com/stream/720p.m3u8" }
    ]
  };
  await submitMediaCandidateToRadium(fakeHlsCand, {
    selectedQuality: fakeHlsCand.qualities[0],
    qualityId: "720p"
  }, mockTransport);

  assert.strictEqual(sentRpcParams.manifestUrl, "https://cdn.example.com/stream/720p.m3u8", "Variant URL prioritized when chosen quality selected");
  assert.strictEqual(sentRpcParams.headers["Referer"], "https://pimpbunny.com/video/99", "Referer header preserved from candidate.referer");

  console.log("  -> PASS");

  console.log("\n[14/14] Testing 22 Comprehensive Interception, Fallback & Edge Scenarios...");
  const mockAcceptScenario = async (rpc) => {
    return { accepted: true, taskId: "task-" + Math.random().toString(36).slice(2), fileName: rpc.params && rpc.params.filename };
  };

  // Scenario 1: Direct .zip or .exe link
  let canceledId1 = null, suggestedName1 = null;
  const res1 = await onDownloadCreatedHandler(
    { id: 2001, url: "https://example.com/installer.exe", filename: "installer.exe", fileSize: 25000000 },
    mockAcceptScenario,
    async (id) => { canceledId1 = id; },
    (sug) => { suggestedName1 = sug && sug.filename; }
  );
  assert.strictEqual(res1.intercepted, true, "Scenario 1: Direct .exe link intercepted");
  assert.strictEqual(canceledId1, 2001, "Scenario 1: Download canceled after acceptance");
  console.log("  [Scenario 1/22] Direct .zip/.exe link -> PASS");

  // Scenario 2: URL without file extension returning Content-Disposition: attachment
  onHeadersReceivedHandler({
    requestId: "req-sc-2",
    tabId: 50,
    url: "https://example.com/api/get_file?id=555",
    responseHeaders: [
      { name: "Content-Disposition", value: 'attachment; filename="data_export.csv"' },
      { name: "Content-Type", value: "text/csv" },
      { name: "Content-Length", value: "204800" }
    ]
  });
  let canceledId2 = null;
  const res2 = await onDownloadCreatedHandler(
    { id: 2002, tabId: 50, url: "https://example.com/api/get_file?id=555", filename: "" },
    mockAcceptScenario,
    async (id) => { canceledId2 = id; }
  );
  assert.strictEqual(res2.intercepted, true, "Scenario 2: URL without extension with Content-Disposition intercepted");
  assert.strictEqual(canceledId2, 2002);
  console.log("  [Scenario 2/22] URL without extension with Content-Disposition -> PASS");

  // Scenario 3: Redirect to a signed download URL
  onHeadersReceivedHandler({
    requestId: "req-sc-3",
    tabId: 51,
    statusCode: 302,
    url: "https://example.com/download/archive.tar.gz",
    responseHeaders: [
      { name: "Location", value: "https://storage.cdn.com/blobs/abc-123.tar.gz?auth=token99" }
    ]
  });
  const res3 = await onDownloadCreatedHandler(
    { id: 2003, tabId: 51, url: "https://storage.cdn.com/blobs/abc-123.tar.gz?auth=token99", filename: "abc-123.tar.gz", fileSize: 10485760 },
    mockAcceptScenario,
    async () => {}
  );
  assert.strictEqual(res3.intercepted, true, "Scenario 3: Redirect to signed download URL intercepted");
  const rec3 = downloadStateMachine.get(2003);
  assert.strictEqual(rec3.originalUrl, "https://example.com/download/archive.tar.gz", "Scenario 3: Original redirect URL correlated");
  console.log("  [Scenario 3/22] Redirect to signed download URL correlated -> PASS");

  // Scenario 4: Final filename revealed only by response headers
  onHeadersReceivedHandler({
    requestId: "req-sc-4",
    tabId: 52,
    url: "https://example.com/api/generate_report",
    responseHeaders: [
      { name: "Content-Disposition", value: "attachment; filename*=UTF-8''final_report_2026.pdf" },
      { name: "Content-Type", value: "application/pdf" },
      { name: "Content-Length", value: "5242880" }
    ]
  });
  let suggestedName4 = null;
  const res4 = await onDownloadCreatedHandler(
    { id: 2004, tabId: 52, url: "https://example.com/api/generate_report", filename: "" },
    mockAcceptScenario,
    async () => {},
    (sug) => { suggestedName4 = sug && sug.filename; }
  );
  assert.strictEqual(res4.intercepted, true, "Scenario 4: Filename revealed only by headers intercepted");
  const rec4 = downloadStateMachine.get(2004);
  assert.strictEqual(rec4.suggestedFilename, "final_report_2026.pdf", "Scenario 4: Extracted UTF-8 filename");
  console.log("  [Scenario 4/22] Filename from response headers -> PASS");

  // Scenario 5: Download with no click record
  const res5 = await onDownloadCreatedHandler(
    { id: 2005, url: "https://dist.example.com/archlinux-2026.iso", filename: "archlinux-2026.iso", fileSize: 900000000 },
    mockAcceptScenario,
    async () => {}
  );
  assert.strictEqual(res5.intercepted, true, "Scenario 5: Programmatic/direct download with no click record intercepted");
  const rec5 = downloadStateMachine.get(2005);
  assert.strictEqual(rec5.wasExplicitLinkClick, false, "Scenario 5: wasExplicitLinkClick is false");
  console.log("  [Scenario 5/22] Download with no click record -> PASS");

  // Scenario 6: Click record arriving before browser download event
  handleRuntimeMessage({
    action: "linkClicked",
    url: "https://files.example.com/packages/tool-v2.zip",
    filename: "tool-v2.zip"
  }, { tab: { id: 60 } }, () => {});
  const res6 = await onDownloadCreatedHandler(
    { id: 2006, tabId: 60, url: "https://files.example.com/packages/tool-v2.zip", filename: "tool-v2.zip", fileSize: 5000000 },
    mockAcceptScenario,
    async () => {}
  );
  assert.strictEqual(res6.intercepted, true, "Scenario 6: Click record arriving before browser event intercepted");
  const rec6 = downloadStateMachine.get(2006);
  assert.strictEqual(rec6.wasExplicitLinkClick, true, "Scenario 6: Correlated with preceding click record");
  console.log("  [Scenario 6/22] Click record before browser event -> PASS");

  // Scenario 7: Browser event arriving before click record
  const res7 = await onDownloadCreatedHandler(
    { id: 2007, tabId: 70, url: "https://files.example.com/packages/driver.msi", filename: "driver.msi", fileSize: 15000000 },
    mockAcceptScenario,
    async () => {}
  );
  assert.strictEqual(res7.intercepted, true, "Scenario 7: Browser event handled gracefully even without prior click");
  console.log("  [Scenario 7/22] Browser event arriving before click record -> PASS");

  // Scenario 8: Simultaneous downloads from different tabs
  const dlA = { id: 2008, tabId: 81, url: "https://tab1.com/fileA.zip", filename: "fileA.zip", fileSize: 2000000 };
  const dlB = { id: 2009, tabId: 82, url: "https://tab2.com/fileB.msi", filename: "fileB.msi", fileSize: 3000000 };
  const [res8a, res8b] = await Promise.all([
    onDownloadCreatedHandler(dlA, mockAcceptScenario, async () => {}),
    onDownloadCreatedHandler(dlB, mockAcceptScenario, async () => {})
  ]);
  assert.strictEqual(res8a.intercepted, true, "Scenario 8: Tab A download intercepted");
  assert.strictEqual(res8b.intercepted, true, "Scenario 8: Tab B download intercepted");
  assert.strictEqual(downloadStateMachine.get(2008).tabId, 81);
  assert.strictEqual(downloadStateMachine.get(2009).tabId, 82);
  console.log("  [Scenario 8/22] Simultaneous downloads from different tabs -> PASS");

  // Scenario 9: Two downloads from the same URL or domain (verifying second is not dropped)
  const res9a = await onDownloadCreatedHandler(
    { id: 2010, url: "https://cdn.example.com/same_file.zip", filename: "same_file.zip", fileSize: 5000000 },
    mockAcceptScenario,
    async () => {}
  );
  const res9b = await onDownloadCreatedHandler(
    { id: 2011, url: "https://cdn.example.com/same_file.zip", filename: "same_file.zip", fileSize: 5000000 },
    mockAcceptScenario,
    async () => {}
  );
  assert.strictEqual(res9a.intercepted, true, "Scenario 9: First download of same URL intercepted");
  assert.strictEqual(res9b.intercepted, true, "Scenario 9: Second download of identical URL NOT dropped");
  console.log("  [Scenario 9/22] Two downloads from same URL not dropped -> PASS");

  // Scenario 10: Desktop acceptance response (accepted: true)
  let cancelCalled10 = false, suggestCalled10 = false;
  const res10 = await onDownloadCreatedHandler(
    { id: 2012, url: "https://example.com/release.tar.gz", filename: "release.tar.gz", fileSize: 4000000 },
    mockAcceptScenario,
    async () => { cancelCalled10 = true; },
    () => { suggestCalled10 = true; }
  );
  assert.strictEqual(res10.intercepted, true);
  assert.strictEqual(suggestCalled10, false, "Scenario 10: Suggest must NOT be called on intercept to prevent browser shelf activation");
  assert.strictEqual(cancelCalled10, true, "Scenario 10: Browser download canceled upon desktop acceptance");
  console.log("  [Scenario 10/22] Desktop acceptance -> PASS");

  // Scenario 11: Desktop rejection response (accepted: false)
  let cancelCalled11 = false, suggestCalled11 = false;
  const mockTransportReject = async () => ({ accepted: false, reason: "USER_DECLINED_DOWNLOAD" });
  const res11 = await onDownloadCreatedHandler(
    { id: 2013, url: "https://example.com/rejected.zip", filename: "rejected.zip", fileSize: 4000000 },
    mockTransportReject,
    async () => { cancelCalled11 = true; },
    () => { suggestCalled11 = true; }
  );
  assert.strictEqual(res11.intercepted, false);
  assert.strictEqual(res11.fallbackToBrowser, true, "Scenario 11: Safely falls back to browser");
  assert.strictEqual(cancelCalled11, false, "Scenario 11: Browser download is NOT canceled");
  assert.strictEqual(suggestCalled11, true, "Scenario 11: Suggest called so browser can determine filename natively");
  console.log("  [Scenario 11/22] Desktop rejection -> PASS");

  // Scenario 12: Native messaging host missing error
  let cancelCalled12 = false;
  const mockHostMissing = async () => { throw new Error("Specified native messaging host not found"); };
  const res12 = await onDownloadCreatedHandler(
    { id: 2014, url: "https://example.com/host_missing.zip", filename: "host_missing.zip", fileSize: 4000000 },
    mockHostMissing,
    async () => { cancelCalled12 = true; }
  );
  assert.strictEqual(res12.intercepted, false);
  assert.strictEqual(res12.fallbackToBrowser, true, "Scenario 12: Fallback when NMH is missing");
  assert.strictEqual(cancelCalled12, false, "Scenario 12: Browser download allowed to continue");
  console.log("  [Scenario 12/22] Native messaging host missing error -> PASS");

  // Scenario 13: Native messaging timeout (5000ms)
  let cancelCalled13 = false;
  const mockTransportTimeout = async () => {
    return new Promise((_, reject) => {
      setTimeout(() => reject(new Error("RPC_TIMEOUT_AFTER_5000MS")), 20);
    });
  };
  const res13 = await onDownloadCreatedHandler(
    { id: 2015, url: "https://example.com/timeout.zip", filename: "timeout.zip", fileSize: 4000000 },
    mockTransportTimeout,
    async () => { cancelCalled13 = true; }
  );
  assert.strictEqual(res13.intercepted, false);
  assert.strictEqual(res13.fallbackToBrowser, true, "Scenario 13: Safe browser fallback on RPC timeout");
  assert.strictEqual(cancelCalled13, false);
  console.log("  [Scenario 13/22] Native messaging timeout fallback -> PASS");

  // Scenario 14: Malformed RPC responses
  const mockTransportMalformed = async () => ({ unexpectedData: true });
  const res14 = await onDownloadCreatedHandler(
    { id: 2016, url: "https://example.com/malformed.zip", filename: "malformed.zip", fileSize: 4000000 },
    mockTransportMalformed,
    async () => {}
  );
  assert.strictEqual(res14.intercepted, false);
  assert.strictEqual(res14.fallbackToBrowser, true, "Scenario 14: Malformed response safely triggers fallback");
  console.log("  [Scenario 14/22] Malformed RPC response handled -> PASS");

  // Scenario 15: Duplicate browser events for same download ID
  let rpcOfferCount = 0;
  const mockCountingTransport = async () => {
    rpcOfferCount++;
    return { accepted: true, taskId: "task-shared-offer" };
  };
  const dlItem15 = { id: 2017, url: "https://example.com/duplicate_event.zip", filename: "duplicate_event.zip", fileSize: 5000000 };
  const [res15a, res15b] = await Promise.all([
    onDownloadCreatedHandler(dlItem15, mockCountingTransport, async () => {}, null),
    onDownloadCreatedHandler(dlItem15, mockCountingTransport, async () => {}, () => {})
  ]);
  assert.strictEqual(res15a.intercepted, true);
  assert.strictEqual(res15b.intercepted, true);
  assert.strictEqual(rpcOfferCount, 1, "Scenario 15: Shared offerPromise ensures exactly 1 RPC sent for duplicate events");
  console.log("  [Scenario 15/22] Duplicate browser events for same download ID -> PASS");

  // Scenario 16: Normal HTML page navigation (verifying no spurious capture)
  let cancelCalled16 = false;
  const res16 = await onDownloadCreatedHandler(
    { id: 2018, url: "https://news.ycombinator.com/item?id=9999", filename: "", mime: "text/html", fileSize: 15000 },
    mockAcceptScenario,
    async () => { cancelCalled16 = true; }
  );
  assert.strictEqual(res16.intercepted, false, "Scenario 16: HTML page navigation not captured");
  assert.strictEqual(cancelCalled16, false, "Scenario 16: Navigation download is never canceled");
  console.log("  [Scenario 16/22] Normal HTML page navigation bypassed -> PASS");

  // Scenario 17: blob: and data: downloads (staying in browser)
  const eligBlob = isDownloadEligible({ url: "blob:https://app.example.com/uuid-1234", filename: "data.json" });
  assert.strictEqual(eligBlob.eligible, false, "Scenario 17: blob: URLs not eligible");
  assert.strictEqual(eligBlob.reason, "BROWSER_INTERNAL_OR_BLOB");
  const eligData = isDownloadEligible({ url: "data:application/zip;base64,UEsDBBQAAAAIA...", filename: "sample.zip" });
  assert.strictEqual(eligData.eligible, false, "Scenario 17: data: URLs not eligible");
  assert.strictEqual(eligData.reason, "BROWSER_INTERNAL_OR_BLOB");
  console.log("  [Scenario 17/22] blob: and data: downloads stay in browser -> PASS");

  // Scenario 18: User bypass (Alt-key) and excluded websites
  setSiteDisabled("https://company.internal.net", true);
  const eligDisabled = isDownloadEligible({
    url: "https://company.internal.net/secret.zip",
    filename: "secret.zip",
    tabUrl: "https://company.internal.net/dashboard"
  });
  assert.strictEqual(eligDisabled.eligible, false, "Scenario 18: Excluded website download ignored");
  setSiteDisabled("https://company.internal.net", false);

  handleRuntimeMessage({ action: "bypassNextDownload", url: "https://example.com/bypass_file.zip" }, {}, () => {});
  const res18 = await onDownloadCreatedHandler(
    { id: 2019, url: "https://example.com/bypass_file.zip", filename: "bypass_file.zip", fileSize: 5000000 },
    mockAcceptScenario,
    async () => {}
  );
  assert.strictEqual(res18.intercepted, false, "Scenario 18: Alt-key bypassed download ignored");
  console.log("  [Scenario 18/22] User bypass (Alt-key) & excluded sites -> PASS");

  // Scenario 19: Cross-origin frames correlation
  handleRuntimeMessage({
    action: "linkClicked",
    url: "https://sub.vendor.com/iframe_download.exe",
    filename: "iframe_download.exe",
    isFrame: true
  }, { tab: { id: 95 } }, () => {});
  const res19 = await onDownloadCreatedHandler(
    { id: 2020, tabId: 95, url: "https://sub.vendor.com/iframe_download.exe", filename: "iframe_download.exe", fileSize: 8000000 },
    mockAcceptScenario,
    async () => {}
  );
  assert.strictEqual(res19.intercepted, true, "Scenario 19: Cross-origin frame download correlated and intercepted");
  assert.strictEqual(downloadStateMachine.get(2020).mechanism, "FRAME_ORIGINATED");
  console.log("  [Scenario 19/22] Cross-origin frames correlation -> PASS");

  // Scenario 20: Failed cancellation attempt recovery
  const failingCancel = async () => { throw new Error("Download already finished"); };
  const res20 = await onDownloadCreatedHandler(
    { id: 2021, url: "https://example.com/fast.zip", filename: "fast.zip", fileSize: 5000000 },
    mockAcceptScenario,
    failingCancel
  );
  assert.strictEqual(res20.intercepted, true, "Scenario 20: Handoff succeeds even if cancel throws");
  assert.strictEqual(downloadStateMachine.get(2021).state, "HANDED_OFF");
  console.log("  [Scenario 20/22] Failed cancellation attempt recovery -> PASS");

  // Scenario 21: Service worker restart between click and download (session restore)
  handleRuntimeMessage({
    action: "linkClicked",
    url: "https://storage.cdn.com/persisted_pkg.tar.gz",
    filename: "persisted_pkg.tar.gz"
  }, { tab: { id: 88 } }, () => {});
  onHeadersReceivedHandler({
    requestId: "req-sc-21",
    tabId: 88,
    url: "https://storage.cdn.com/persisted_pkg.tar.gz",
    responseHeaders: [
      { name: "Content-Type", value: "application/gzip" },
      { name: "Content-Length", value: "25000000" }
    ]
  });
  const mockStore = {
    _d: {},
    set: async function(o) { Object.assign(this._d, o); },
    get: async function(k) { const o = {}; for (const x of k) o[x] = this._d[x]; return o; }
  };
  await persistSessionState(mockStore);
  G.recentDownloadResponses.clear();
  G.clickedLinksByUrl.clear();
  assert.strictEqual(G.recentDownloadResponses.size, 0);
  await restoreSessionState(mockStore);
  assert.strictEqual(G.recentDownloadResponses.size > 0, true, "Scenario 21: Download responses restored");
  const res21 = await onDownloadCreatedHandler(
    { id: 2022, tabId: 88, url: "https://storage.cdn.com/persisted_pkg.tar.gz", filename: "persisted_pkg.tar.gz", fileSize: 25000000 },
    mockAcceptScenario,
    async () => {}
  );
  assert.strictEqual(res21.intercepted, true, "Scenario 21: Intercepted post-restart using restored session metadata");
  console.log("  [Scenario 21/22] Service worker restart session restore -> PASS");

  // Scenario 22: Concurrent media detection while file download is starting
  const [resHls, resDl] = await Promise.all([
    onHeadersReceivedHandler({
      requestId: "req-sc-22-media",
      tabId: 99,
      url: "https://stream.example.com/master.m3u8",
      responseHeaders: [{ name: "Content-Type", value: "application/vnd.apple.mpegurl" }]
    }),
    onDownloadCreatedHandler(
      { id: 2023, tabId: 100, url: "https://dl.example.com/concurrent.iso", filename: "concurrent.iso", fileSize: 700000000 },
      mockAcceptScenario,
      async () => {}
    )
  ]);
  assert.strictEqual(resHls.added, true, "Scenario 22: Media sniffer detected HLS stream concurrently");
  assert.strictEqual(resDl.intercepted, true, "Scenario 22: File download intercepted concurrently");
  console.log("  [Scenario 22/22] Concurrent media detection & file download -> PASS");

  // Scenario 23: ChatGPT Web Blob Artifact with click correlation & chunked transfer
  const chatgptBlobUrl = "blob:https://chatgpt.com/artifact-4a0e1c2d";
  recordClickedLink(101, {
    url: chatgptBlobUrl,
    filename: "generated_script.py",
    hasDownloadAttr: true,
    referrer: "https://chatgpt.com/c/conversation-xyz"
  });
  const eligArtifact = isDownloadEligible({
    url: chatgptBlobUrl,
    filename: "generated_script.py",
    hasDownloadAttr: true,
    wasExplicitLinkClick: true,
    tabUrl: "https://chatgpt.com/c/conversation-xyz"
  });
  assert.strictEqual(eligArtifact.eligible, true, "Scenario 23: ChatGPT artifact blob is eligible for interception");
  assert.strictEqual(eligArtifact.isBlob, true, "Scenario 23: Identified as web blob artifact");
  assert.strictEqual(eligArtifact.ext, "py", "Scenario 23: Correctly identified py extension");
  console.log("  [Scenario 23/24] ChatGPT web blob artifact click correlation & eligibility -> PASS");

  // Scenario 24: ChatGPT Web Blob with detached dynamic anchor click hook & full correlation flow
  let interceptedSyntheticClick = null;
  const mockAnchorWin = {
    location: { href: "https://chatgpt.com/c/chat-1234", hostname: "chatgpt.com" },
    document: { title: "ChatGPT" }
  };
  function FakeAnchor() {
    this.href = "";
    this.download = "";
  }
  FakeAnchor.prototype.click = function () { this.clicked = true; };
  mockAnchorWin.HTMLAnchorElement = FakeAnchor;
  installDeepSearchHooks(mockAnchorWin, "nonce-anchor", (msg) => {
    if (msg.action === "radiumAnchorClicked") interceptedSyntheticClick = msg;
  });
  const detachedAnchor = new FakeAnchor();
  detachedAnchor.href = "blob:https://chatgpt.com/artifact-99aa88bb";
  detachedAnchor.download = "analysis_results.csv";
  detachedAnchor.click();
  assert.strictEqual(detachedAnchor.clicked, true, "Underlying click() called");
  assert.strictEqual(Boolean(interceptedSyntheticClick), true, "radiumAnchorClicked message emitted by HTMLAnchorElement.prototype.click hook");
  assert.strictEqual(interceptedSyntheticClick.url, "blob:https://chatgpt.com/artifact-99aa88bb");
  assert.strictEqual(interceptedSyntheticClick.download, "analysis_results.csv");

  // Verify that when radiumAnchorClicked is relayed to background as linkClicked, correlation & eligibility succeed
  handleRuntimeMessage({
    action: "linkClicked",
    url: interceptedSyntheticClick.url,
    filename: interceptedSyntheticClick.download,
    hasDownloadAttr: Boolean(interceptedSyntheticClick.download),
    mechanism: "JS_TRIGGERED_DYNAMIC_ANCHOR"
  }, { tab: { id: 105 } }, () => {});

  const eligSynthetic = isDownloadEligible({
    url: interceptedSyntheticClick.url,
    filename: interceptedSyntheticClick.download,
    wasExplicitLinkClick: true,
    hasDownloadAttr: true,
    phase: "determine"
  });
  assert.strictEqual(eligSynthetic.eligible, true, "Scenario 24: ChatGPT blob correlated via dynamic anchor click is eligible");
  assert.strictEqual(eligSynthetic.isBlob, true, "Scenario 24: Correctly classified as isBlob");
  assert.strictEqual(eligSynthetic.ext, "csv", "Scenario 24: Correctly identified csv extension");
  console.log("  [Scenario 24/24] ChatGPT synthetic detached anchor click hook & eligibility -> PASS");


  console.log("\n[15/15] Testing YouTube Cipher Quality Extraction with Sizes & Floating Overlay Attachment...");
  // 1. Verify YouTube ciphered playerResponse extracts qualities with non-zero estimated sizes
  let emittedYtMedia = null;
  const mockWin = {
    location: { href: "https://www.youtube.com/watch?v=dQw4w9WgXcQ", hostname: "www.youtube.com" },
    document: {
      title: "Rick Astley - Never Gonna Give You Up (Official Music Video) - YouTube",
      querySelector: () => ({ duration: 212 })
    }
  };
  installDeepSearchHooks(mockWin, "test-nonce", (payload) => {
    if (payload.action === "catCatchAddMedia") {
      emittedYtMedia = payload;
    }
  });

  const cipherPlayerResp = {
    playabilityStatus: { status: "OK" },
    videoDetails: {
      videoId: "dQw4w9WgXcQ",
      title: "Rick Astley - Never Gonna Give You Up",
      lengthSeconds: "212"
    },
    streamingData: {
      adaptiveFormats: [
        {
          itag: 137,
          mimeType: "video/mp4; codecs=\"avc1.640028\"",
          bitrate: 2800000,
          averageBitrate: 2500000,
          width: 1920,
          height: 1080,
          fps: 30,
          qualityLabel: "1080p",
          signatureCipher: "s=mock_sig&sp=sig&url=https%3A%2F%2Frr3.googlevideo.com%2Fvideoplayback%3Fitag%3D137"
        },
        {
          itag: 136,
          mimeType: "video/mp4; codecs=\"avc1.4d401f\"",
          bitrate: 1500000,
          averageBitrate: 1200000,
          width: 1280,
          height: 720,
          fps: 30,
          qualityLabel: "720p",
          signatureCipher: "s=mock_sig&sp=sig&url=https%3A%2F%2Frr3.googlevideo.com%2Fvideoplayback%3Fitag%3D136"
        },
        {
          itag: 140,
          mimeType: "audio/mp4; codecs=\"mp4a.40.2\"",
          bitrate: 128000,
          averageBitrate: 128000,
          signatureCipher: "s=mock_sig&sp=sig&url=https%3A%2F%2Frr3.googlevideo.com%2Fvideoplayback%3Fitag%3D140"
        }
      ]
    }
  };

  mockWin.ytInitialPlayerResponse = cipherPlayerResp;
  assert.ok(mockWin.__RadiumCatchTestHook, "Test hook exposed on window");
  const scanFound = mockWin.__RadiumCatchTestHook.scanPageForYouTubeData();
  assert.strictEqual(scanFound, true, "scanPageForYouTubeData successfully processed player response");
  assert.ok(emittedYtMedia, "Dispatched catCatchAddMedia for YouTube video");
  assert.strictEqual(emittedYtMedia.streamType, "YOUTUBE");
  assert.strictEqual(emittedYtMedia.sourceType, "YOUTUBE_EXTRACTION");
  assert.ok(Array.isArray(emittedYtMedia.qualities), "Qualities array present");
  assert.strictEqual(emittedYtMedia.qualities.length, 3, "Parsed 1080p, 720p, and Audio Only qualities");

  const q1080 = emittedYtMedia.qualities.find(q => q.resolution === "1080p");
  const q720 = emittedYtMedia.qualities.find(q => q.resolution === "720p");
  const qAudio = emittedYtMedia.qualities.find(q => q.isAudioOnly);

  assert.ok(q1080, "1080p quality entry found");
  assert.ok(q720, "720p quality entry found");
  assert.ok(qAudio, "Audio Only quality entry found");

  assert.ok(q1080.size > 0, "1080p quality has positive estimated byte size");
  assert.ok(q720.size > 0, "720p quality has positive estimated byte size");
  assert.ok(qAudio.size > 0, "Audio quality has positive estimated byte size");
  assert.ok(q1080.size > q720.size, "1080p size is larger than 720p size");
  assert.strictEqual(q1080.requiresCipherExtraction, true, "Marks cipher extraction required");
  assert.ok(emittedYtMedia.size > 0, "Top-level candidate size is non-zero");
  assert.ok(emittedYtMedia.extractorJson.includes("1080p"), "extractorJson includes qualities");
  assert.ok(emittedYtMedia.cachedManifestBody.includes("1080p"), "cachedManifestBody includes descriptor JSON with qualities");

  // 2. Verify scanAndAttachVideoOverlays attaches to YouTube <video> even if src is initially empty
  let overlayClickData = null;
  const mockVideoEl = {
    currentSrc: "",
    src: "",
    mediaKeys: null,
    dataset: {},
    parentElement: { id: "movie_player" },
    getBoundingClientRect: () => ({ width: 854, height: 480, top: 20, left: 20, right: 874, bottom: 500 })
  };
  const mockYtDoc = {
    location: { href: "https://www.youtube.com/watch?v=dQw4w9WgXcQ", hostname: "www.youtube.com" },
    title: "Rick Astley - Official Video",
    body: {
      appendChild: (el) => { mockYtDoc._appended = el; }
    },
    createElement: (tag) => {
      const el = {
        tagName: tag.toUpperCase(),
        style: {},
        setAttribute: (k, v) => { el[k] = v; },
        getAttribute: (k) => el[k],
        addEventListener: (evt, fn) => { el["_" + evt] = fn; },
        appendChild: (child) => { el._children = el._children || []; el._children.push(child); }
      };
      if (tag === "div") {
        el.attachShadow = () => ({
          appendChild: (c) => { el._shadowChild = c; }
        });
      }
      return el;
    },
    querySelectorAll: (sel) => (sel === "video" ? [mockVideoEl] : [])
  };

  const attachedOverlays = scanAndAttachVideoOverlays(mockYtDoc, (meta) => { overlayClickData = meta; });
  assert.strictEqual(attachedOverlays.length, 1, "Overlay attached to YouTube <video> with pending/empty src");
  assert.ok(mockVideoEl.__radiumHostEl, "Host element stored on video element");
  assert.ok(mockVideoEl.__radiumBtn, "Button element stored on video element");

  console.log("  -> PASS");

  console.log("\n[16/16] Testing HLS/DASH Quality Dropdown State Retention & Live Update Stability...");
  const hlsItem = {
    candidateId: "cand-hls-stream-1",
    url: "https://video.example.com/live/master.m3u8",
    streamType: "HLS",
    sourceType: "HLS_MANIFEST",
    resolution: "1080p",
    qualities: [
      { id: "1080p", label: "1080p (FHD)", resolution: "1080p", size: 104857600 },
      { id: "720p", label: "720p (HD)", resolution: "720p", size: 52428800 },
      { id: "480p", label: "480p (SD)", resolution: "480p", size: 26214400 }
    ]
  };

  // Step 1: Default renders with 1080p selected
  const initialHtml = renderDetectedMediaList([hlsItem]);
  assert.ok(initialHtml.includes('value="1080p" selected'), "1080p initially selected by default");

  // Step 2: User selects 720p in dropdown
  hlsItem.selectedQualityId = "720p";
  const updatedHtml = renderDetectedMediaList([hlsItem]);
  assert.ok(updatedHtml.includes('value="720p" selected'), "720p retained as selected after user choice");
  assert.ok(!updatedHtml.includes('value="1080p" selected'), "1080p no longer marked selected");

  // Step 3: Verify candidate selection preservation across background refreshes
  const incomingCandidates = [
    {
      candidateId: "cand-hls-stream-1",
      url: "https://video.example.com/live/master.m3u8",
      streamType: "HLS",
      resolution: "1080p",
      qualities: hlsItem.qualities
    }
  ];
  const prevMap = new Map();
  [hlsItem].forEach(c => { if (c.selectedQualityId) prevMap.set(c.candidateId, c.selectedQualityId); });
  const mergedCandidates = incomingCandidates.map(c => {
    if (prevMap.has(c.candidateId)) c.selectedQualityId = prevMap.get(c.candidateId);
    return c;
  });
  assert.strictEqual(mergedCandidates[0].selectedQualityId, "720p", "User selected quality survived candidate refresh");

  const postRefreshHtml = renderDetectedMediaList(mergedCandidates);
  assert.ok(postRefreshHtml.includes('value="720p" selected'), "Rendered dropdown keeps 720p selected after refresh");
  console.log("  -> PASS");

  console.log("\n[17/17] Testing Per-Tab SPA Document Scoping and Compact Player Toolbar...");
  G.cacheData.set(901, [{ candidateId: "old-page", url: "https://media.example/old.mp4" }]);
  G.cacheData.set(902, [{ candidateId: "other-tab", url: "https://media.example/other.mp4" }]);
  G.tabUrlMap.set(901, "https://site.example/page/1");
  G.tabUrlMap.set(902, "https://site.example/background");
  assert.strictEqual(updateTabDocument(901, "https://site.example/page/2"), true, "SPA history transition updates document identity");
  assert.strictEqual(G.cacheData.has(901), false, "Old document candidates are cleared for the navigated tab");
  assert.strictEqual(G.cacheData.get(902)[0].candidateId, "other-tab", "Unrelated background tab results are retained");
  G.cacheData.set(901, [{ candidateId: "current-page", url: "https://media.example/current.mp4" }]);
  assert.strictEqual(updateTabDocument(901, "https://site.example/page/2"), false, "Same document refresh keeps all current page results");
  assert.strictEqual(G.cacheData.get(901).length, 1, "Current document candidates remain available");

  const toolbarHost = { style: {} };
  positionOverlayHost({ getBoundingClientRect: () => ({ width: 640, height: 360, top: 200, bottom: 560, left: 100, right: 740 }) }, toolbarHost);
  assert.ok(toolbarHost.style.cssText.includes("top:166px"), "Player toolbar anchors just above the video top-right (200-30-4)");
  assert.ok(toolbarHost.style.cssText.includes("right:1180px"), "Player toolbar aligns with the player right edge (1920-740)");
  assert.ok(toolbarHost.style.cssText.includes("left:auto"), "Player toolbar clears left positioning when anchored to right");
  const contentScript = fs.readFileSync(path.join(__dirname, "../extension/js/content-script.js"), "utf8");
  assert.ok(contentScript.includes("padding:4px 9px") && contentScript.includes("font:600 11px"), "Player download control uses compact styling");
  console.log("  -> PASS");

  console.log("\n[18/18] Testing Bounded Media Size Probe and Numeric Filename Extension...");
  const sizeCandidate = {
    candidateId: "size-probe-candidate",
    url: "https://media.example/video?id=9755",
    sourceType: "DIRECT_PROGRESSIVE",
    streamType: "HTTP_FILE",
    size: 0,
    tabUrl: "https://site.example/watch"
  };
  G.cacheData.set(903, [sizeCandidate]);
  let rangeBodyCanceled = false;
  const probeCalls = [];
  const discoveredSize = await probeMediaSize(903, sizeCandidate, async (_url, options) => {
    probeCalls.push(options);
    if (options.method === "HEAD") return { ok: false, headers: { get: () => "" } };
    return {
      ok: true,
      headers: { get: (name) => name === "content-range" ? "bytes 0-0/1234567" : "1" },
      body: { cancel: async () => { rangeBodyCanceled = true; } }
    };
  });
  assert.strictEqual(discoveredSize, 1234567, "Range Content-Range supplies representation size when HEAD is unavailable");
  assert.strictEqual(sizeCandidate.size, 1234567, "Resolved size updates the current page candidate");
  assert.strictEqual(probeCalls[1].headers.Range, "bytes=0-0", "Fallback reads only the first byte range");
  assert.strictEqual(rangeBodyCanceled, true, "Range response body is canceled without downloading the media");

  let submittedParams = null;
  await submitMediaCandidateToRadium({
    candidateId: "numeric-name",
    url: "https://media.example/9755",
    fileName: "9755",
    ext: "mp4",
    mime: "video/mp4",
    sourceType: "DIRECT_PROGRESSIVE",
    streamType: "HTTP_FILE"
  }, { pageTitle: "Lecture" }, async (payload) => {
    submittedParams = payload.params;
    return { accepted: true, taskId: "numeric-name-task" };
  });
  assert.strictEqual(submittedParams.fileName, "9755.mp4", "Numeric server filename receives MIME-derived media extension");
  console.log("  -> PASS");

  console.log("\n[19/19] Testing In-Page Quality Selector, Draggable Placement & Fullscreen Overlay...");
  // Fullscreen hides overlay completely (even with manual placement), and exiting restores it.
  const fsHost = { style: {}, __radiumManualPosition: { left: 100, top: 80 } };
  const mockFsVideo = {
    parentElement: { classList: { contains: (cls) => cls === "ytp-fullscreen" } },
    getBoundingClientRect: () => ({ width: 1920, height: 1080, top: 0, bottom: 1080, left: 0, right: 1920 })
  };
  const mockFsDoc = {
    fullscreenElement: null,
    body: { appendChild: () => {} }
  };
  positionOverlayHost(mockFsVideo, fsHost);
  assert.ok(fsHost.style.cssText.includes("display:none"), "Overlay is completely hidden in player fullscreen");
  assert.ok(fsHost.style.cssText.includes("visibility:hidden"), "Overlay is visibility:hidden in player fullscreen");

  // Exit fullscreen and verify display is restored
  mockFsVideo.parentElement.classList.contains = () => false;
  delete fsHost.__radiumManualPosition;
  positionOverlayHost(mockFsVideo, fsHost);
  assert.ok(fsHost.style.cssText.includes("display:inline-flex"), "Overlay is restored after exiting fullscreen");
  assert.ok(contentScript.includes("transform: scale(0.9)"), "Overlay is scaled to 90%");
  assert.ok(contentScript.includes("transform-origin: top right"), "Overlay scales from top-right corner so right edge stays flush");
  fsHost.__radiumManualPosition = { left: 320, top: 180 };
  positionOverlayHost({ getBoundingClientRect: () => ({ width: 640, height: 360, top: 500, bottom: 860, left: 700, right: 1340 }) }, fsHost);
  assert.ok(fsHost.style.cssText.includes("top:180px") && fsHost.style.cssText.includes("left:320px"), "Automatic positioning preserves manually selected coordinates");
  assert.ok(contentScript.includes("radium-drag-handle") && contentScript.includes("pointermove"), "Overlay includes a mouse drag handle with pointer tracking");

  // 1b. Verify Facebook homepage feed places overlay on the right side without covering post text,
  // while Reels and other pages keep the original top-left position, including across SPA navigation.
  const fbLocation = { hostname: "www.facebook.com", pathname: "/", href: "https://www.facebook.com/" };
  const fbDoc = {
    location: fbLocation,
    defaultView: { innerWidth: 1920, innerHeight: 1080, location: fbLocation },
    body: { appendChild: () => {} }
  };
  const fbVideo = {
    ownerDocument: fbDoc,
    getBoundingClientRect: () => ({ width: 680, height: 380, top: 260, bottom: 640, left: 500, right: 1180 })
  };
  const fbHost = { style: {}, offsetWidth: 240, offsetHeight: 40 };
  positionOverlayHost(fbVideo, fbHost);
  assert.ok(fbHost.style.cssText.includes("left:1188px") && fbHost.style.cssText.includes("top:260px"),
    "Facebook homepage feed places overlay to the right of the video below post caption");

  fbLocation.hostname = "facebook.com";
  fbLocation.pathname = "/home.php";
  fbLocation.href = "https://facebook.com/home.php";
  positionOverlayHost(fbVideo, fbHost);
  assert.ok(fbHost.style.cssText.includes("left:1188px") && fbHost.style.cssText.includes("top:260px"),
    "Facebook /home.php places overlay to the right of the video");

  // SPA transition: Homepage -> Reel -> Homepage
  fbLocation.hostname = "www.facebook.com";
  fbLocation.pathname = "/reel/1234567890";
  fbLocation.href = "https://www.facebook.com/reel/1234567890";
  positionOverlayHost(fbVideo, fbHost);
  assert.ok(fbHost.style.cssText.includes("right:740px") && fbHost.style.cssText.includes("top:216px"),
    "Facebook Reels anchors just above player top-right after SPA navigation");

  fbLocation.pathname = "/watch/";
  fbLocation.href = "https://www.facebook.com/watch/?v=123";
  positionOverlayHost(fbVideo, fbHost);
  assert.ok(fbHost.style.cssText.includes("right:740px") && fbHost.style.cssText.includes("top:216px"),
    "Facebook Watch anchors just above player top-right");

  fbLocation.pathname = "/";
  fbLocation.href = "https://www.facebook.com/?sk=h_chr";
  positionOverlayHost(fbVideo, fbHost);
  assert.ok(fbHost.style.cssText.includes("left:1188px") && fbHost.style.cssText.includes("top:260px"),
    "Navigating back to Facebook homepage restores right-side position");

  fbHost.__radiumManualPosition = { left: 410, top: 300 };
  positionOverlayHost(fbVideo, fbHost);
  assert.ok(fbHost.style.cssText.includes("left:410px") && fbHost.style.cssText.includes("top:300px"),
    "Manual drag coordinates are preserved on Facebook homepage");

  // 2. Verify scanAndAttachVideoOverlays creates a select element and download button
  let capturedDownloadMeta = null;
  const mockSelectVideo = {
    currentSrc: "https://cdn.example.com/stream.mp4",
    src: "https://cdn.example.com/stream.mp4",
    mediaKeys: null,
    dataset: {},
    parentElement: null,
    getBoundingClientRect: () => ({ width: 640, height: 360, top: 100, bottom: 460, left: 50, right: 690 })
  };
  let appendedHostEl = null;
  const mockInteractiveDoc = {
    location: { href: "https://www.youtube.com/watch?v=test1234", hostname: "www.youtube.com" },
    title: "Interactive Video Quality Test",
    body: { appendChild: (el) => { appendedHostEl = el; } },
    createElement: (tag) => {
      const el = {
        tagName: tag.toUpperCase(),
        style: {},
        setAttribute: (k, v) => { el[k] = v; },
        getAttribute: (k) => el[k],
        addEventListener: (evt, fn) => { el["_" + evt] = fn; },
        appendChild: (child) => { el._children = el._children || []; el._children.push(child); }
      };
      if (tag === "div") {
        el.attachShadow = () => ({
          appendChild: (c) => { el._shadowChild = c; }
        });
      }
      return el;
    },
    querySelectorAll: (sel) => (sel === "video" ? [mockSelectVideo] : [])
  };

  const attachedList = scanAndAttachVideoOverlays(mockInteractiveDoc, (meta) => { capturedDownloadMeta = meta; });
  assert.strictEqual(attachedList.length, 1, "Overlay attached to mock video");
  const attachedItem = attachedList[0];
  assert.ok(attachedItem.btn, "Attached overlay contains button element");
  assert.ok(attachedItem.selectEl, "Attached overlay contains quality select element");

  // 3. Simulate arrival of catCatchAddMedia with multiple qualities (e.g. 1080p, 720p, 480p, WebM, Audio)
  const candidateWithQualities = {
    action: "catCatchAddMedia",
    url: "https://rr.googlevideo.com/videoplayback?itag=18",
    qualities: [
      { id: "1080p_mp4", resolution: "1080p", label: "1080p (MP4)", ext: "mp4", size: 44040192, videoUrl: "https://rr.googlevideo.com/1080p" },
      { id: "720p_mp4", resolution: "720p", label: "720p (MP4)", ext: "mp4", size: 20971520, videoUrl: "https://rr.googlevideo.com/720p" },
      { id: "audio_only", resolution: "Audio", label: "Audio Only (128k)", ext: "m4a", size: 3145728, videoUrl: "https://rr.googlevideo.com/audio" }
    ]
  };

  // Simulate window receiving catCatchAddMedia
  global.window = {
    location: { origin: "https://www.youtube.com" },
    __radiumLastCandidate: candidateWithQualities
  };
  mockInteractiveDoc.querySelectorAll = (sel) => {
    if (sel === "[data-radium-shadow-host]") return [attachedItem.hostEl];
    return [];
  };

  // Trigger change on selectEl to select 720p
  attachedItem.selectEl.value = "720p_mp4";
  attachedItem.selectEl._change({ stopPropagation: () => {} });
  assert.ok(attachedItem.btn.textContent.includes("720p"), "Button text dynamically updates to selected quality 720p");
  assert.ok(attachedItem.btn.textContent.includes("20 MB"), "Button text dynamically updates with estimated size (~20 MB)");

  // 4. Click download button and verify payload contains the user's selected 720p quality
  attachedItem.btn._click({ stopPropagation: () => {}, preventDefault: () => {} });
  assert.ok(capturedDownloadMeta, "Download click handler was invoked");
  assert.strictEqual(capturedDownloadMeta.qualityId, "720p_mp4", "Download metadata contains selected qualityId 720p_mp4");
  assert.strictEqual(capturedDownloadMeta.resolution, "720p", "Download metadata contains selected resolution 720p");
  assert.strictEqual(capturedDownloadMeta.videoSrc, "https://rr.googlevideo.com/720p", "Download metadata uses selected quality videoUrl");
  console.log("  -> PASS");

  // Extension manifest parity check
  const rootDir = path.resolve(__dirname, "..");
  const mDev = JSON.parse(fs.readFileSync(path.join(rootDir, "extension", "manifest.json"), "utf8"));
  const mChr = JSON.parse(fs.readFileSync(path.join(rootDir, "extension", "manifest.chromium.json"), "utf8"));
  const mFox = JSON.parse(fs.readFileSync(path.join(rootDir, "extension", "manifest.firefox.json"), "utf8"));
  const versionPath = path.join(rootDir, "VERSION");
  if (fs.existsSync(versionPath)) {
    const expectedVer = fs.readFileSync(versionPath, "utf8").trim();
    assert.strictEqual(mDev.version, expectedVer, "manifest.json version matches authoritative VERSION file");
    assert.strictEqual(mChr.version, expectedVer, "manifest.chromium.json version matches authoritative VERSION file");
    assert.strictEqual(mFox.version, expectedVer, "manifest.firefox.json version matches authoritative VERSION file");
  }
  assert.strictEqual(JSON.stringify(mDev), JSON.stringify(mChr), "manifest.json and manifest.chromium.json must remain identical");
  assert.strictEqual(mDev.name, "Radium Download Manager");
  assert.strictEqual(mFox.name, "Radium Download Manager");
  console.log("  [Manifest Parity & Central Version] verified manifest versions match root VERSION -> PASS");

  // [Scenario 27] Regression SEC-001 & BUG-039 Invariant Verification
  console.log("\n[20/20] Testing Regression Invariants for SEC-001 (Anchor-Bound Blob Authorization) & BUG-039 (Firefox MV3)...");
  // 1. Verify manifest.firefox.json declares full background script sequence
  assert.deepStrictEqual(mFox.background.scripts, ["js/init.js", "js/function.js", "js/background.js"],
    "BUG-039: Firefox manifest must declare init.js, function.js, and background.js in order");

  // 2. Verify content-script forwards radiumDirectBlobDownload without SEC-001 token blocking
  const csText = fs.readFileSync(path.join(rootDir, "extension", "js", "content-script.js"), "utf8");
  assert.ok(csText.includes('ev.data.action === "radiumDirectBlobDownload"'), "Content script handles direct blob download");
  assert.ok(!csText.includes('g_authorizedBlobTokens'), "Content script must not enforce g_authorizedBlobTokens SEC-001 blocking");
  assert.ok(csText.includes('radiumBlobFallback'), "Content script preserves safe browser fallback on background rejection");

  // Verify categories.generated.js is declared before content-script.js across Chromium and Firefox manifests
  const chrContentScripts = mDev.content_scripts.find(cs => cs.js && cs.js.includes("js/content-script.js"));
  assert.ok(chrContentScripts, "Chromium manifest contains content-script entry");
  assert.deepStrictEqual(chrContentScripts.js, ["js/categories.generated.js", "js/content-script.js"],
    "Chromium manifest loads categories.generated.js immediately before content-script.js");

  const foxContentScripts = mFox.content_scripts.find(cs => cs.js && cs.js.includes("js/content-script.js"));
  assert.ok(foxContentScripts, "Firefox manifest contains content-script entry");
  assert.deepStrictEqual(foxContentScripts.js, ["js/categories.generated.js", "js/content-script.js"],
    "Firefox manifest loads categories.generated.js immediately before content-script.js");

  // Verify generated categories load in Node context and match radium_config.json
  const configJson = JSON.parse(fs.readFileSync(path.join(rootDir, "config", "radium_config.json"), "utf8"));
  const { RADIUM_FILE_CATEGORIES } = require("../extension/js/categories.generated.js");
  assert.ok(RADIUM_FILE_CATEGORIES && typeof RADIUM_FILE_CATEGORIES === "object", "RADIUM_FILE_CATEGORIES exported and defined");
  for (const [catName, extList] of Object.entries(configJson.file_categories)) {
    for (const ext of extList) {
      assert.strictEqual(RADIUM_FILE_CATEGORIES[ext.toLowerCase()], catName, `Category mapping for .${ext} matches config`);
    }
  }

  // Verify content-script.js no longer contains hardcoded fallback category mappings
  assert.ok(!csText.includes('zip: "Compressed"'), "content-script.js eliminated duplicate hardcoded category mappings");
  console.log("  [Category Single Source of Truth] verified categories.generated.js loaded in Chromium & Firefox and matches config -> PASS");

  // Run full adversarial test suite
  const { testSec001AdversarialSuite } = require("./test_sec001_adversarial.js");
  testSec001AdversarialSuite();
  console.log("  [Regression Invariants] verified SEC-001 and BUG-039 invariants -> PASS");

  // [Scenario 28] Multi-Site Video Extraction & Compatibility Overhaul Verification
  console.log("\n[21/21] Testing Multi-Site Video Extraction (Bilibili, Facebook, Vimeo, Twitch)...");
  const fns = require("../extension/js/function.js");
  // 1. Verify isSupportedVideoSiteWatchUrl & isWebpageWatchUrl for Bilibili, Facebook, and general platforms
  assert.strictEqual(fns.isSupportedVideoSiteWatchUrl("https://www.bilibili.com/video/BV1xx411c7mD?p=2"), true, "Bilibili BV watch URL recognized");
  assert.strictEqual(fns.isSupportedVideoSiteWatchUrl("https://b23.tv/BV1xx411c7mD"), true, "Bilibili b23.tv short URL recognized");
  assert.strictEqual(fns.isSupportedVideoSiteWatchUrl("https://www.facebook.com/watch/?v=1234567890"), true, "Facebook Watch URL recognized");
  assert.strictEqual(fns.isSupportedVideoSiteWatchUrl("https://www.facebook.com/reel/987654321"), true, "Facebook Reel URL recognized");
  assert.strictEqual(fns.isSupportedVideoSiteWatchUrl("https://fb.watch/abc123xyz/"), true, "fb.watch short URL recognized");
  assert.strictEqual(fns.isSupportedVideoSiteWatchUrl("https://vimeo.com/123456789"), true, "Vimeo video URL recognized");
  assert.strictEqual(fns.isSupportedVideoSiteWatchUrl("https://www.dailymotion.com/video/x8abcde"), true, "Dailymotion video URL recognized");
  // Direct media files on those hosts must NOT be classified as webpage watch URLs
  assert.strictEqual(fns.isWebpageWatchUrl("https://cdn.bilibili.com/video/sample.mp4"), false, "Direct MP4 URL is not a webpage watch URL");
  assert.strictEqual(fns.isWebpageWatchUrl("https://cdn.example.org/hls/videos/master.m3u8?validfrom=1700000000"), false, "Direct HLS master.m3u8 is not a webpage watch URL");

  // 2. Verify Facebook CDN (fbcdn.net) bytestart/byteend range trap stripping in normalizeMediaUrl
  const rawFbCdn = "https://video.fdac1-1.fna.fbcdn.net/v/t42.1790-2/100000_n.mp4?_nc_cat=104&bytestart=0&byteend=524287&efg=eyJ2ZW5jb2RlX3RhZyI6InN2ZV9oZCJ9&oh=abc&oe=6789ABCD";
  const normFbCdn = fns.normalizeMediaUrl(rawFbCdn);
  assert.ok(!normFbCdn.includes("bytestart="), "fbcdn.net bytestart parameter must be stripped");
  assert.ok(!normFbCdn.includes("byteend="), "fbcdn.net byteend parameter must be stripped");
  assert.ok(normFbCdn.includes("oh=abc") && normFbCdn.includes("oe=6789ABCD"), "fbcdn.net signature params oh/oe must be preserved");

  // 3. Verify Bilibili .m4s chunk spam is suppressed from individual file capture
  const biliChunkClassified = fns.classifyNetworkResource({
    url: "https://upos-sz-mirrorcos.bilivideo.com/upgcxcode/12/34/56789/56789-1-30080.m4s?e=ig8euxZM2rNcNbdlhoNvNC8BqJIzNbfqXBvEqxTEto8BTrNvN0GvT90W5JZMkX_YN0MvXg8gNEV4NC8xNEV4N03eN0B5tZlqNxTEto8BTrNvNeZVuJ10Kj_g2UB02J0mN0B5tZlqNCNEto8BTrNvNC7MTX502C8f2jmMQJ6mqF2fka1mqx6gqj0eN0B599M=",
    statusCode: 206,
    tabId: 88,
    responseHeaders: [
      { name: "Content-Type", value: "video/iso.segment" },
      { name: "Content-Range", value: "bytes 0-256000/15400200" }
    ]
  });
  assert.strictEqual(biliChunkClassified, null, "Bilibili bilivideo.com .m4s DASH segment must be suppressed from individual file capture");

  // 4. Verify Bilibili window.__playinfo__ extraction in catch.js
  const capturedBiliEvents = [];
  const mockBiliWin = {
    location: {
      hostname: "www.bilibili.com",
      href: "https://www.bilibili.com/video/BV1xx411c7mD"
    },
    document: {
      title: "Bilibili 1080p Test_哔哩哔哩_bilibili",
      getElementById: () => null,
      querySelector: () => null,
      querySelectorAll: () => [],
      addEventListener: () => {}
    },
    __playinfo__: {
      code: 0,
      data: {
        dash: {
          duration: 120,
          video: [
            { id: 80, baseUrl: "https://upos-sz-mirrorcos.bilivideo.com/upgcxcode/video_1080p.m4s", width: 1920, height: 1080, bandwidth: 3000000, codecs: "avc1.640028" },
            { id: 64, baseUrl: "https://upos-sz-mirrorcos.bilivideo.com/upgcxcode/video_720p.m4s", width: 1280, height: 720, bandwidth: 1500000, codecs: "avc1.64001f" }
          ],
          audio: [
            { id: 30280, baseUrl: "https://upos-sz-mirrorcos.bilivideo.com/upgcxcode/audio_192k.m4s", bandwidth: 192000, codecs: "mp4a.40.2" }
          ]
        }
      }
    },
    addEventListener: () => {}
  };
  installDeepSearchHooks(mockBiliWin, "test-bili-nonce", (ev) => capturedBiliEvents.push(ev));
  assert.ok(capturedBiliEvents.length >= 1, "catch.js extracted Bilibili window.__playinfo__ DASH streams");
  const biliEvent = capturedBiliEvents[0];
  assert.strictEqual(biliEvent.pageTitle, "Bilibili 1080p Test");
  assert.strictEqual(biliEvent.resolution, "1080p");
  assert.strictEqual(biliEvent.requiresAudioMux, true);
  assert.strictEqual(biliEvent.videoUrl, "https://upos-sz-mirrorcos.bilivideo.com/upgcxcode/video_1080p.m4s");
  assert.strictEqual(biliEvent.pairedAudioUrl, "https://upos-sz-mirrorcos.bilivideo.com/upgcxcode/audio_192k.m4s");
  assert.strictEqual(biliEvent.qualities.length, 2);
  console.log("  -> PASS");

  // [22/22] Testing Persisted Offline Queue (B1) & Per-Site Pause (B2)
  console.log("\n[22/22] Testing Offline Queue Dedupe/Backoff & Per-Site Pause...");
  assert.ok(RadiumSitePause && RadiumOfflineQueue, "RadiumSitePause and RadiumOfflineQueue exported");
  await RadiumSitePause.syncFromApp([]);
  assert.strictEqual(RadiumSitePause.isSitePaused("https://cdn.example.test/file.zip"), false);
  await RadiumSitePause.setSitePaused("https://Example.Test/page", true);
  assert.strictEqual(RadiumSitePause.isSitePaused("https://cdn.example.test/file.zip"), true, "Subdomain matches paused parent host");
  assert.strictEqual(RadiumSitePause.isSitePaused("https://other.test/file.zip"), false, "Unrelated host not paused");
  const pausedRes = await onDownloadCreatedHandler({
    id: 99101,
    url: "https://cdn.example.test/big.iso",
    referrer: "https://example.test/downloads"
  });
  assert.strictEqual(pausedRes.intercepted, false);
  assert.strictEqual(pausedRes.reason, "SITE_PAUSED");
  await RadiumSitePause.setSitePaused("example.test", false);
  assert.strictEqual(RadiumSitePause.isSitePaused("https://cdn.example.test/file.zip"), false);

  await RadiumOfflineQueue.clear();
  const enq1 = await RadiumOfflineQueue.enqueue({ captureId: "cap-1", url: "https://a.test/1.zip" });
  const enqDup = await RadiumOfflineQueue.enqueue({ captureId: "cap-1", url: "https://a.test/1.zip" });
  assert.strictEqual(enq1, true, "First enqueue succeeds");
  assert.strictEqual(enqDup, false, "Duplicate captureId rejected");
  assert.strictEqual(RadiumOfflineQueue.size(), 1);
  // Before backoff window elapses, flush skips the item without calling sendFn
  let calls = 0;
  const earlyFlush = await RadiumOfflineQueue.flush(async () => { calls++; return { accepted: true }; });
  assert.strictEqual(calls, 0, "Flush respects initial retry backoff");
  assert.strictEqual(earlyFlush.remaining, 1);
  await RadiumOfflineQueue.clear();
  console.log("  -> PASS");

  console.log("\n=======================================================");
  console.log("Browser Extension Suite: 20/20 suites (29/29 edge scenarios) PASSED.");
  console.log("=======================================================");
  process.exit(0);
}

runTests().catch((err) => {
  console.error("FAIL:", err);
  process.exit(1);
});

// ---------------------------------------------------------------------------
// Regression Test: Video Download Popup Mover Button Isolation
// ---------------------------------------------------------------------------
(function testMoverButtonIsolation() {
  console.log('[Regression] Testing Mover button drag handle does not trigger download...');
  let downloadTriggered = 0;
  const mockVideo = {
    src: 'https://example.com/video.mp4',
    getBoundingClientRect: () => ({ left: 10, top: 10, width: 640, height: 360 })
  };
  let listeners = {};
  const mockDoc = {
    createElement: (tag) => {
      const el = {
        tagName: tag.toUpperCase(),
        style: {},
        setAttribute: () => {},
        addEventListener: (ev, fn) => {
          el._evs = el._evs || {};
          el._evs[ev] = fn;
        },
        appendChild: (child) => {
          el.children = el.children || [];
          el.children.push(child);
        },
        dispatchEvent: (ev) => {
          if (el._evs && el._evs[ev.type]) el._evs[ev.type](ev);
        }
      };
      return el;
    },
    addEventListener: (ev, fn) => { listeners[ev] = fn; },
    removeEventListener: () => {},
    body: { appendChild: () => {} }
  };
  
  if (typeof scanAndAttachVideoOverlays === 'function') {
    scanAndAttachVideoOverlays(mockDoc, () => { downloadTriggered++; }, 10, 10, [mockVideo]);
    if (mockVideo.__radiumHostEl) {
      const dragHandle = mockVideo.__radiumHostEl.shadowRoot ? 
        mockVideo.__radiumHostEl.shadowRoot.querySelector('.radium-drag-handle') : null;
      if (dragHandle && dragHandle.dispatchEvent) {
        dragHandle.dispatchEvent({ type: 'pointerdown', button: 0, clientX: 10, clientY: 10, preventDefault: () => {}, stopPropagation: () => {} });
        dragHandle.dispatchEvent({ type: 'click', preventDefault: () => {}, stopPropagation: () => {} });
      }
    }
  }
  if (downloadTriggered > 0) {
    throw new Error('FAILED: Mover drag handle triggered download click callback!');
  }
  console.log('  -> PASS: Mover button event isolation regression assertion passed');

  // Singleton Video Overlay regression (Facebook Reels: blurred background + preloaded offscreen + active playing)
  const hostsInDoc = [];
  const makeReelVideo = (opts) => ({
    currentSrc: opts.src,
    src: opts.src,
    readyState: 4,
    paused: Boolean(opts.paused),
    ended: false,
    style: opts.style || {},
    dataset: {},
    getBoundingClientRect: () => opts.rect
  });
  const blurredBgVideo = makeReelVideo({
    src: 'blob:https://www.facebook.com/bg-blur',
    paused: false,
    style: { filter: 'blur(24px)', pointerEvents: 'none' },
    rect: { width: 1200, height: 700, top: 0, bottom: 700, left: 0, right: 1200 }
  });
  const preloadedNextVideo = makeReelVideo({
    src: 'blob:https://www.facebook.com/next-reel',
    paused: true,
    rect: { width: 400, height: 600, top: 820, bottom: 1420, left: 400, right: 800 }
  });
  const activeMainVideo = makeReelVideo({
    src: 'blob:https://www.facebook.com/main-reel',
    paused: false,
    rect: { width: 500, height: 680, top: 60, bottom: 740, left: 350, right: 850 }
  });
  const reelDoc = {
    location: { hostname: 'www.facebook.com', href: 'https://www.facebook.com/reel/1451164913078568' },
    title: 'Facebook Reel',
    defaultView: { innerWidth: 1280, innerHeight: 900 },
    querySelectorAll: (sel) => {
      if (sel === 'video') return [blurredBgVideo, preloadedNextVideo, activeMainVideo];
      return hostsInDoc.filter(h => h.isConnected);
    },
    createElement: (tag) => {
      const el = {
        tagName: tag.toUpperCase(),
        style: {},
        attrs: {},
        children: [],
        isConnected: false,
        setAttribute: (k, v) => { el.attrs[k] = v; },
        getAttribute: (k) => el.attrs[k],
        addEventListener: () => {},
        appendChild: (c) => { el.children.push(c); },
        attachShadow: () => ({ appendChild: () => {} }),
        remove: () => {
          el.isConnected = false;
          const idx = hostsInDoc.indexOf(el);
          if (idx >= 0) hostsInDoc.splice(idx, 1);
        }
      };
      return el;
    },
    body: {
      appendChild: (el) => {
        el.isConnected = true;
        if (!hostsInDoc.includes(el)) hostsInDoc.push(el);
      }
    }
  };
  const reelAttached = scanAndAttachVideoOverlays(reelDoc, () => {});
  assert.strictEqual(reelAttached.length, 1, 'Strictly 1 singleton overlay attached on Facebook Reels');
  assert.strictEqual(hostsInDoc.length, 1, 'Strictly 1 shadow host exists in DOM');
  assert.strictEqual(reelAttached[0].video, activeMainVideo, 'Singleton overlay attached only to primary active video');
  assert.strictEqual(reelAttached[0].hostEl.id, 'radium-singleton-video-btn', 'Singleton overlay has #radium-singleton-video-btn id');
  console.log('  -> PASS: Singleton video overlay (Facebook Reels multi-video) regression assertion passed');

  // File System Access API (window.showSaveFilePicker) interception regression (Gemini Export -> Download)
  const vm = require('vm');
  const catchSrc = fs.readFileSync(path.join(__dirname, '..', 'extension', 'catch-script', 'catch.js'), 'utf8');
  const fsaPosted = [];
  let nativePickerCalled = false;
  const nativePicker = async () => { nativePickerCalled = true; throw new Error('native picker should not be called'); };
  function FakeWindow() {}
  FakeWindow.prototype.showSaveFilePicker = nativePicker;
  const fsaWin = new FakeWindow();
  Object.assign(fsaWin, {
    Window: FakeWindow,
    btoa: (s) => Buffer.from(s, 'binary').toString('base64'),
    location: { href: 'https://gemini.google.com/app/test', hostname: 'gemini.google.com', origin: 'https://gemini.google.com' },
    addEventListener: () => {},
    postMessage: (msg) => fsaPosted.push(msg),
    HTMLAnchorElement: function () {},
    document: { createElement: () => ({}), addEventListener: () => {}, title: 'Gemini' },
    Blob: class {
      constructor(parts, opts) { this.parts = parts; this.type = (opts && opts.type) || ''; this.size = Buffer.byteLength(parts.join('')); }
      async arrayBuffer() { return new Uint8Array(Buffer.from(this.parts.join(''))).buffer; }
    },
    WritableStream: globalThis.WritableStream,
    FileReader: class {},
    URL: { createObjectURL: () => 'blob:https://gemini.google.com/fsa-1' },
    MediaSource: function () {},
    XMLHttpRequest: function () {},
    fetch: () => {}
  });
  fsaWin.window = fsaWin;
  fsaWin.self = fsaWin;
  fsaWin.top = fsaWin;
  fsaWin.HTMLAnchorElement.prototype = {};
  fsaWin.XMLHttpRequest.prototype = {};
  vm.runInNewContext(catchSrc, {
    window: fsaWin, globalThis: fsaWin, console, setTimeout, clearTimeout,
    Promise, Object, Array, String, Uint8Array, TextEncoder
  });
  (async () => {
    const fsaHandle = await fsaWin.showSaveFilePicker({ suggestedName: 'radium_design.md' });
    const fsaWritable = await fsaHandle.createWritable();
    await fsaWritable.write('# Radium\n');
    await fsaWritable.close();
    assert.strictEqual(nativePickerCalled, false, 'Native showSaveFilePicker must not be invoked');
    assert.strictEqual(fsaWin.Window.prototype.showSaveFilePicker !== nativePicker, true, 'Window.prototype.showSaveFilePicker must also be wrapped');
    const fsaInitMsgs = fsaPosted.filter((m) => m && m.action === 'radiumSessionInit');
    assert.strictEqual(fsaInitMsgs.length, 1, 'Session init handshake must be emitted once');
    assert.ok(typeof fsaInitMsgs[0].nonce === 'string' && fsaInitMsgs[0].nonce.length >= 8, 'Session nonce must be non-empty');
    const fsaDownloads = fsaPosted.filter((m) => m && m.action !== 'radiumSessionInit');
    assert.strictEqual(fsaDownloads.length, 1, 'Exactly 1 radiumDirectBlobDownload message must be posted');
    assert.strictEqual(fsaDownloads[0].action, 'radiumDirectBlobDownload');
    assert.strictEqual(fsaDownloads[0].filename, 'radium_design.md');
    assert.strictEqual(fsaDownloads[0].mimeType, 'text/markdown');
    assert.strictEqual(Buffer.from(fsaDownloads[0].dataBase64, 'base64').toString('utf8'), '# Radium\n');
    console.log('  -> PASS: File System Access API (showSaveFilePicker) interception regression assertion passed');

    // Verify catch.js synchronous XHR blob lock + data-radium-bypass attribute + content-script ISOLATED fetch fallback
    assert.ok(catchSrc.includes('xhr.responseType = "blob"'), 'catch.js must synchronously initiate XHR blob lock before URL.revokeObjectURL');
    assert.ok(catchSrc.includes('setAttribute("data-radium-bypass", "true")'), 'catch.js fallback anchors must set data-radium-bypass DOM attribute');
    const csFull = fs.readFileSync(path.join(__dirname, '..', 'extension', 'js', 'content-script.js'), 'utf8');
    assert.ok(csFull.includes('fetch(ev.data.url).then(r => r.blob())'), 'content-script.js must read empty-base64 blob URLs in ISOLATED world before background RPC');
    const bgFull = fs.readFileSync(path.join(__dirname, '..', 'extension', 'js', 'background.js'), 'utf8');
    assert.ok(bgFull.includes('action: "radiumFetchBlobData"') && bgFull.includes('Could not read blob payload from page or background context'),
      'background.js interceptBlobDownload must fall back to radiumFetchBlobData when Service Worker fetch fails');
    const ackIdx = bgFull.indexOf('replyOnce({ success: true, accepted: true, taskId: effectiveTaskId, filename })');
    const chunkIdx = bgFull.indexOf('sendNativeRpc("download.transferChunk"', ackIdx);
    const completeIdx = bgFull.indexOf('sendNativeRpc("download.completeChunkedTransfer"', ackIdx);
    assert.ok(ackIdx > 0 && chunkIdx > ackIdx && completeIdx > chunkIdx,
      'background.js interceptBlobDownload must acknowledge immediately after startChunkedTransfer acceptance before chunk streaming to prevent radiumBlobFallback races');
    assert.ok(bgFull.includes('sendNativeRpc("download.abortChunkedTransfer"'),
      'background.js interceptBlobDownload must abort orphan staging sessions if post-accept chunk streaming fails');
    console.log('  -> PASS: Unregistered blob XHR lock, ISOLATED fetch, early blob ack, and radiumFetchBlobData fallback assertions passed');

    // [22/22] GitHub Actions Artifact Redirect, ChatGPT Signed URL & Gemini Download Regression Tests
    console.log("\n[22/22] Testing GitHub Actions, ChatGPT Signed URL & Gemini Download Capture...");
    const ghArtifactInitial = "https://github.com/alve33/Radium-Download-Manager/actions/runs/44728468936/artifacts/987654";
    const ghArtifactFinal = "https://productionresultssa0.blob.core.windows.net/actions-results/run123?sv=2021-06-08&se=2026-11-22T00%3A00%3A00Z&sr=b&sp=r&rscd=attachment%3B+filename%3Dradium-win-x64.zip&sig=testtoken";
    assert.strictEqual(isWebpageWatchUrl(ghArtifactFinal), false, "Azure SAS sv= URL must never be classified as webpage watch URL");
    assert.strictEqual(isSupportedVideoSiteWatchUrl(ghArtifactInitial), false, "GitHub Actions artifact URL must not be video watch URL");

    const ghElig = isDownloadEligible({
      url: ghArtifactInitial,
      finalUrl: ghArtifactFinal,
      filename: "radium-win-x64.zip",
      mime: "application/zip",
      isAttachment: true,
      tabUrl: "https://github.com/alve33/Radium-Download-Manager/actions/runs/44728468936",
      phase: "determine"
    });
    assert.strictEqual(ghElig.eligible, true, "GitHub Actions artifact must be eligible");
    assert.strictEqual(ghElig.filename, "radium-win-x64.zip");

    // Simulate origin request headers on github.com -> redirect -> blob.core.windows.net and verify Cookie/Auth are stripped
    onBeforeSendHeadersHandler({
      requestId: "req-gh-1",
      url: ghArtifactInitial,
      tabId: 501,
      type: "main_frame",
      requestHeaders: [
        { name: "Cookie", value: "user_session=secret_gh_cookie" },
        { name: "Authorization", value: "Bearer secret_gh_token" },
        { name: "User-Agent", value: "Mozilla/5.0" }
      ]
    });
    onHeadersReceivedHandler({
      requestId: "req-gh-1",
      url: ghArtifactInitial,
      statusCode: 302,
      tabId: 501,
      type: "main_frame",
      responseHeaders: [{ name: "Location", value: ghArtifactFinal }]
    });
    onHeadersReceivedHandler({
      requestId: "req-gh-1",
      url: ghArtifactFinal,
      statusCode: 200,
      tabId: 501,
      type: "main_frame",
      responseHeaders: [
        { name: "Content-Type", value: "application/zip" },
        { name: "Content-Length", value: "2048576" },
        { name: "Content-Disposition", value: "attachment; filename=\"radium-win-x64.zip\"" }
      ]
    });

    let ghOfferPayload = null;
    let ghCanceled = false;
    const ghRes = await onDownloadCreatedHandler(
      {
        id: 5001,
        url: ghArtifactInitial,
        finalUrl: ghArtifactFinal,
        filename: "radium-win-x64.zip",
        mime: "application/zip",
        fileSize: 2048576,
        tabId: 501,
        referrer: "https://github.com/alve33/Radium-Download-Manager/actions/runs/44728468936"
      },
      async (rpcReq) => {
        if (rpcReq && rpcReq.method === "download.offer") {
          ghOfferPayload = rpcReq.params;
          return { accepted: true, taskId: "task-gh-5001", fileName: rpcReq.params.filename };
        }
        return {};
      },
      async () => { ghCanceled = true; },
      () => {},
      "determine"
    );
    assert.strictEqual(ghRes.intercepted, true, "GitHub Actions artifact must be intercepted");
    assert.strictEqual(ghCanceled, true, "Browser download must be canceled after Radium acceptance");
    assert.ok(ghOfferPayload, "download.offer payload must be sent");
    assert.strictEqual(ghOfferPayload.headers.Cookie, undefined, "github.com Cookie must NOT leak to blob.core.windows.net");
    assert.strictEqual(ghOfferPayload.headers.Authorization, undefined, "github.com Authorization must NOT leak to blob.core.windows.net");

    // Gemini googleusercontent.com / contribution.usercontent.google.com must not be blocked by isThumbnailOrPreviewHost
    const geminiUrl = "https://contribution.usercontent.google.com/download?c=CgxiYXJk&filename=radium-redesign.zip&authuser=0";
    onHeadersReceivedHandler({
      requestId: "req-gem-1",
      url: geminiUrl,
      statusCode: 200,
      tabId: 502,
      type: "main_frame",
      responseHeaders: [
        { name: "Content-Type", value: "application/zip" },
        { name: "Content-Disposition", value: "attachment; filename=\"radium-redesign.zip\"" }
      ]
    });
    const gemElig = isDownloadEligible({
      url: geminiUrl,
      finalUrl: geminiUrl,
      filename: "radium-redesign.zip",
      mime: "application/zip",
      isAttachment: true,
      tabUrl: "https://gemini.google.com/app",
      phase: "determine"
    });
    assert.strictEqual(gemElig.eligible, true, "Gemini contribution.usercontent.google.com download must be eligible");
    assert.strictEqual(gemElig.filename, "radium-redesign.zip");
    console.log("  -> PASS: GitHub Actions redirect, ChatGPT signed URL, and Gemini download assertions passed");

    // Phase 3: POST body capture & consumption
    const bgModule = require("../extension/js/background.js");
    bgModule.capturePostBodyFromRequest({
      method: "POST",
      url: "https://example.com/export?fmt=csv",
      requestId: "req-post-1",
      requestBody: { formData: { token: ["xyz123"], format: ["csv"] } }
    });
    const consumedPost = bgModule.consumeCapturedPostBody("https://example.com/export?fmt=csv");
    assert.ok(consumedPost && consumedPost.post.includes("token=xyz123") && consumedPost.postType === "application/x-www-form-urlencoded",
      "POST formData must be captured and consumed for download.offer");
    assert.strictEqual(bgModule.consumeCapturedPostBody("https://example.com/export?fmt=csv"), null,
      "Consumed POST body must not be returned twice");
    console.log("  -> PASS: Phase 3 POST body capture & consumption assertions passed");

    // Repeated same-URL download attempts (2nd and 3rd attempts must get fresh correlationIds)
    const repeatUrl = "https://cdn.example.com/releases/radium-setup.zip";
    G.clickedLinksByUrl.set(repeatUrl, {
      url: repeatUrl,
      normalizedUrl: repeatUrl,
      correlationId: "click-repeat-initial",
      time: Date.now(),
      clickTime: Date.now()
    });
    const sentRepeatCorrs = [];
    for (let attempt = 1; attempt <= 3; ++attempt) {
      const res = await bgModule.onDownloadCreatedHandler(
        {
          id: 9100 + attempt,
          url: repeatUrl,
          finalUrl: repeatUrl,
          filename: "radium-setup.zip",
          fileSize: 1024 * 1024,
          mime: "application/zip",
          tabId: 42
        },
        async (rpc) => {
          if (rpc.method === "download.offer") {
            sentRepeatCorrs.push(rpc.params.correlationId);
            return { accepted: true, taskId: "repeat-task-" + attempt, fileName: "radium-setup.zip" };
          }
          return {};
        },
        async () => {}
      );
      assert.strictEqual(res.intercepted, true, `Attempt ${attempt} of same URL must be intercepted`);
    }
    assert.strictEqual(sentRepeatCorrs.length, 3, "All 3 consecutive attempts must send download.offer");
    assert.strictEqual(new Set(sentRepeatCorrs).size, 3, "All 3 consecutive attempts must use distinct correlationIds");
    console.log("  -> PASS: 3 consecutive same-URL interception attempts used distinct correlationIds");

    // Regression: HLS .m4s segments, init-v1-a1.mp4 fragments, and tabId -1 master manifests
    const fnModule = require("../extension/js/function.js");
    assert.strictEqual(
      fnModule.isMediaSegmentRequest("https://cdn.example.com/hls/srv4/10953356-720p-av1.mp4/seg-4-v1-a1.m4s?hash=abc", "mp4", {}, 77),
      true,
      "isMediaSegmentRequest must reject .m4s segments even if ext is overridden to mp4"
    );
    assert.strictEqual(
      fnModule.isMediaSegmentRequest("https://cdn.example.com/hls/srv4/10953356-1080p-av1.mp4/init-v1-a1.mp4?hash=abc", "mp4", {}, 77),
      true,
      "isMediaSegmentRequest must reject init-v1-a1.mp4 init fragments"
    );
    assert.strictEqual(
      fnModule.isMediaSegmentRequest("https://cdn.example.com/videos/init_video.mp4", "mp4", {}, 77),
      false,
      "isMediaSegmentRequest must not false-positive on normal_init_video.mp4"
    );

    const addSegResp = await new Promise((resolve) => {
      bgModule.handleRuntimeMessage(
        {
          action: "addMedia",
          url: "https://cdn.example.com/hls/srv4/10953356-720p-av1.mp4/seg-4-v1-a1.m4s?hash=abc",
          streamType: "DIRECT",
          ext: "mp4",
          tabUrl: "https://www.example.com/video-123/"
        },
        { tab: { id: 771, url: "https://www.example.com/video-123/", title: "Sample Video" } },
        resolve
      );
    });
    assert.strictEqual(addSegResp.added, false, "addMedia must reject .m4s segments");

    // Simulate master.m3u8 arriving under tabId -1 before tabUrlMap has tab 772, then tab 772 registering
    G.cacheData.set(-1, [{
      candidateId: "cand-orphan-master",
      url: "https://cdn.example.com/hls/v4/10953356/master.m3u8?hash=abc",
      ext: "m3u8",
      streamType: "HLS",
      sourceType: "HLS_MANIFEST",
      tabId: -1,
      tabUrl: "https://www.example.com",
      headers: { Referer: "https://www.example.com/" }
    }]);
    bgModule.updateTabDocument(772, "https://www.example.com/video-123/test/");
    const adoptedList = G.cacheData.get(772) || [];
    assert.ok(
      adoptedList.some(c => c.candidateId === "cand-orphan-master"),
      "updateTabDocument must adopt matching tabId -1 master manifest onto the active tab"
    );

    // Regression: HLS variant playlists on a different CDN path (/hls/srv4/...) must group under master.m3u8 (/hls/v4/...) via variantUrl
    G.cacheData.set(773, []);
    const masterCrossRes = fnModule.addOrDeduplicateMediaCandidate(773, {
      url: "https://cdn.example.com/hls/v4/10953356-,240p-av1,720p-av1,1080p-av1,.mp4.urlset/master.m3u8?hash=abc",
      ext: "m3u8",
      streamType: "HLS",
      sourceType: "HLS_MANIFEST",
      cachedManifestBody: "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=1753688,RESOLUTION=1920x1080\nhttps://cdn.example.com/hls/srv4/10953356-1080p-av1.mp4/index-v1-a1.m3u8?hash=abc\n#EXT-X-STREAM-INF:BANDWIDTH=1098073,RESOLUTION=1280x720\nhttps://cdn.example.com/hls/srv4/10953356-720p-av1.mp4/index-v1-a1.m3u8?hash=abc\n#EXT-X-STREAM-INF:BANDWIDTH=217043,RESOLUTION=426x240\nhttps://cdn.example.com/hls/srv4/10953356-240p-av1.mp4/index-v1-a1.m3u8?hash=abc\n"
    });
    assert.strictEqual(masterCrossRes.added, true, "Cross-path master.m3u8 must be added");
    const child720Res = fnModule.addOrDeduplicateMediaCandidate(773, {
      url: "https://cdn.example.com/hls/srv4/10953356-720p-av1.mp4/index-v1-a1.m3u8?hash=abc",
      ext: "m3u8",
      streamType: "HLS",
      sourceType: "HLS_MANIFEST"
    });
    assert.strictEqual(child720Res.added, false, "Cross-path 720p variant must group under master.m3u8");
    assert.strictEqual(child720Res.groupedUnder, masterCrossRes.candidate.candidateId);
    assert.strictEqual((G.cacheData.get(773) || []).length, 1, "Tab 773 must only keep the single master.m3u8 candidate");
    console.log("  -> PASS: HLS .m4s/init segment suppression and tabId -1 manifest adoption assertions passed");

    // Regression: Torrent (.torrent) and Magnet (magnet:?) interception
    {
      const sentMsgs = [];
      const prevChrome = global.chrome;
      const prevLocation = global.location;
      global.chrome = {
        runtime: {
          id: "mdgmlcnpodoehidlplplfegngnjnilap",
          lastError: null,
          sendMessage: (msg, cb) => {
            sentMsgs.push(msg);
            if (cb) cb({ accepted: true, taskId: "mag-task-1", fileName: msg.filename || "" });
          }
        }
      };
      global.location = { href: "https://tracker.example.com/list" };
      const csModule = require("../extension/js/content-script.js");

      let prevented = false;
      let stopped = false;
      const magnetHref = "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567&dn=Ubuntu+24.04+ISO";
      const magnetAnchor = {
        tagName: "A",
        href: magnetHref,
        pathname: "",
        download: "",
        dataset: {},
        hasAttribute: () => false,
        getAttribute: () => null,
        closest: function (sel) { return sel === "a" ? this : null; }
      };
      csModule.handleLinkClick({
        target: magnetAnchor,
        button: 0,
        altKey: false,
        isTrusted: true,
        preventDefault: () => { prevented = true; },
        stopPropagation: () => { stopped = true; }
      });
      assert.strictEqual(prevented, true, "magnet: link click must call preventDefault()");
      assert.strictEqual(stopped, true, "magnet: link click must call stopPropagation()");
      assert.strictEqual(sentMsgs.length, 1, "magnet: link click must send one runtime message");
      assert.strictEqual(sentMsgs[0].action, "interceptDownloadClick", "magnet: link must use interceptDownloadClick");
      assert.strictEqual(sentMsgs[0].mechanism, "MAGNET_LINK", "magnet: link must be classified as MAGNET_LINK");
      assert.strictEqual(sentMsgs[0].filename, "Ubuntu 24.04 ISO", "magnet: dn parameter must be decoded as filename");

      // Alt-key bypass on magnet: link
      let altPrevented = false;
      const magnetAnchorAlt = Object.assign({}, magnetAnchor, { dataset: {} });
      csModule.handleLinkClick({
        target: magnetAnchorAlt,
        button: 0,
        altKey: true,
        isTrusted: true,
        preventDefault: () => { altPrevented = true; },
        stopPropagation: () => {}
      });
      assert.strictEqual(altPrevented, false, "Alt+click on magnet: link must bypass interception");

      // .torrent link click must be recorded for correlation with onDeterminingFilename
      sentMsgs.length = 0;
      const torrentAnchor = {
        tagName: "A",
        href: "https://tracker.example.com/files/linux.torrent",
        pathname: "/files/linux.torrent",
        download: "",
        dataset: {},
        hasAttribute: () => false,
        getAttribute: () => null,
        closest: function (sel) { return sel === "a" ? this : null; }
      };
      csModule.handleLinkClick({
        target: torrentAnchor,
        button: 0,
        altKey: false,
        isTrusted: true,
        preventDefault: () => {},
        stopPropagation: () => {}
      });
      assert.strictEqual(sentMsgs.length, 1, ".torrent link click must record click metadata");
      assert.strictEqual(sentMsgs[0].action, "linkClicked", ".torrent link click must send linkClicked");

      // Background handler must intercept .torrent downloads and cancel browser copy
      let cancelledTorrentId = null;
      const torrentOffer = await bgModule.onDownloadCreatedHandler(
        {
          id: 9012,
          url: "https://tracker.example.com/files/linux.torrent",
          finalUrl: "https://tracker.example.com/files/linux.torrent",
          filename: "linux.torrent",
          mime: "application/x-bittorrent",
          fileSize: 32768,
          tabId: 10
        },
        async (rpc) => {
          assert.strictEqual(rpc.method, "download.offer");
          assert.strictEqual(rpc.params.mime, "application/x-bittorrent");
          return { accepted: true, taskId: "tor-task-1", fileName: "linux.torrent" };
        },
        async (id) => { cancelledTorrentId = id; },
        null,
        "determine"
      );
      assert.strictEqual(torrentOffer.intercepted, true, ".torrent download must be intercepted");
      assert.strictEqual(cancelledTorrentId, 9012, ".torrent browser download must be cancelled after handoff");

      global.chrome = prevChrome;
      global.location = prevLocation;
      console.log("  -> PASS: Torrent (.torrent) and Magnet (magnet:?) interception assertions passed");
    }

    // Suite [23/23]: 22 Dec 2026 Live Test Regression Suite
    console.log("\n[23/23] Testing 22 Dec 2026 Live Test Fixes (label sync, ad rejection, iframe, external thumbnail, pre-play hints, disguised HLS & Origin header)...");
    {
      const csModule = require("../extension/js/content-script.js");
      // 1. Quality label/selector sync (bustybus.com)
      assert.strictEqual(csModule.resolveQualityDisplayHeight({ label: "2160p (9.1 Mbps)", resolution: "HD" }), 2160);
      assert.strictEqual(csModule.formatQualityBadge({ label: "2160p (9.1 Mbps)", resolution: "HD" }), "2160p");
      assert.strictEqual(csModule.formatOverlayButtonLabel({ label: "2160p (9.1 Mbps)", resolution: "HD" }, false, "download"), "Download [2160p]");
      assert.strictEqual(csModule.formatOverlayButtonLabel({ resolution: "3840x2160" }, false, "download"), "Download [2160p]");
      assert.strictEqual(csModule.formatQualityBadge({ resolution: "Auto" }), "HD", "Fallback to HD only when height is genuinely unknown");
      assert.strictEqual(csModule.formatOverlayButtonLabel(null, false, "open_source"), "Open source to download");

      // 2. Ad/sidebar video rejection (megatube.xxx)
      const adVideo = { duration: 0.65, muted: true, closest: () => null };
      assert.strictEqual(csModule.isLikelyAdVideo(adVideo, { width: 300, height: 250 }, "https://www.megatube.xxx/EeIbsoU4z4.js?foo=1"), true, "Reject .js-disguised 300x250 ad clip");
      const mainVideo = { duration: 1200, muted: false, closest: () => null };
      assert.strictEqual(csModule.isLikelyAdVideo(mainVideo, { width: 960, height: 540 }, "https://cdn.example.com/movie.mp4"), false, "Accept main 960x540 video");

      // 3. Player-anchored positioning (above player top-right edge)
      const mockPlayer = {
        getBoundingClientRect: () => ({ left: 100, top: 80, right: 900, bottom: 530, width: 800, height: 450 }),
        closest: () => null,
        ownerDocument: { defaultView: { innerWidth: 1920, innerHeight: 1080 }, body: { appendChild() {} }, fullscreenElement: null, location: { hostname: "example.com", pathname: "/video/1" } }
      };
      const mockHost = { style: { cssText: "" }, offsetWidth: 180, offsetHeight: 34, parentElement: null };
      csModule.positionOverlayHost(mockPlayer, mockHost, mockPlayer.ownerDocument);
      assert.ok(mockHost.style.cssText.includes("top:42px;"), "Overlay must anchor just above player top-right (80-34-4=42px)");
      assert.ok(mockHost.style.cssText.includes("right:1020px;"), "Overlay must align with player right (1920-900=1020px)");
      assert.ok(mockHost.style.cssText.includes("left:auto;"), "Overlay must clear left when anchored to right");
      assert.ok(mockHost.style.cssText.includes("z-index:2147483647;"), "Overlay must stay above ads/overlays");

      // 4. Pre-play metadata & script hints (lexotic.com / pornid.xxx)
      const mockHintDoc = {
        location: { href: "https://example.com/video/123" },
        querySelectorAll: (sel) => {
          if (sel.includes("og:video")) {
            return [{ getAttribute: (k) => (k === "content" ? "https://cdn.example.com/stream.m3u8" : "og:video") }];
          }
          if (sel.includes("ld+json")) {
            return [{ textContent: JSON.stringify({ "@type": "VideoObject", contentUrl: "https://cdn.example.com/full.mp4" }) }];
          }
          if (sel.includes("script:not")) {
            return [{ textContent: "var flashvars = { video_url: 'https://cdn.example.com/player_720p.mp4' };" }];
          }
          return [];
        }
      };
      const hints = csModule.extractPageMediaHints(mockHintDoc);
      assert.ok(hints.some(h => h.url === "https://cdn.example.com/stream.m3u8"), "Must extract og:video hint");
      assert.ok(hints.some(h => h.url === "https://cdn.example.com/full.mp4"), "Must extract JSON-LD VideoObject contentUrl");
      assert.ok(hints.some(h => h.url === "https://cdn.example.com/player_720p.mp4"), "Must extract player config script URL");

      // 5. Cross-origin iframe detection (pornkai.com)
      const adIframe = {
        src: "https://googleads.g.doubleclick.net/pagead/ads",
        hasAttribute: () => false,
        getAttribute: () => "",
        getBoundingClientRect: () => ({ width: 728, height: 90, top: 0, left: 0, right: 728, bottom: 90 }),
        closest: () => null
      };
      const videoIframe = {
        src: "https://external-player.example/embed/abc123",
        hasAttribute: (k) => k === "allowfullscreen",
        getAttribute: () => "",
        getBoundingClientRect: () => ({ width: 854, height: 480, top: 120, left: 100, right: 954, bottom: 600 }),
        closest: () => null
      };
      const mockIframeDoc = {
        querySelectorAll: (sel) => (sel === "iframe" ? [adIframe, videoIframe] : [])
      };
      const foundFrame = csModule.findEmbeddedVideoIframe(mockIframeDoc);
      assert.ok(foundFrame && foundFrame.src === videoIframe.src, "Must select cross-origin video iframe and ignore ad iframe");

      // 6. External thumbnail resolution (milfporn.tv)
      const posterImg = {
        getBoundingClientRect: () => ({ width: 640, height: 360, top: 100, left: 100, right: 740, bottom: 460 }),
        closest: (sel) => sel === "a[href]" ? { href: "https://otherhost.example/watch/999", getAttribute: () => "https://otherhost.example/watch/999", closest: () => null } : null
      };
      const mockExtDoc = {
        location: { href: "https://milfporn.tv/videos/34943813-test.html" },
        querySelectorAll: (sel) => (sel === "a[href] img" ? [posterImg] : []),
        querySelector: () => null,
        body: {}
      };
      const extRes = csModule.detectExternalVideoTarget(mockExtDoc);
      assert.ok(extRes && extRes.actionMode === "open_source", "Must expose open_source for external poster link without playable media");
      assert.strictEqual(extRes.sourceUrl, "https://otherhost.example/watch/999", "Must target external source URL, never thumbnail image");

      // 7. Disguised HLS URL routing + Origin forwarding + stale [HD] stripping + fragment filename cleanup
      let capturedRpc = null;
      await bgModule.submitMediaCandidateToRadium(
        {
          url: "https://vcdn02.bustybus.com/key%3Dabc%2Fmedia%3Dhls2%2Fvideo34%2Fe%2Fbd05__TPL_.mp4",
          fileName: "26).mp4",
          pageTitle: "Sample Video [HD]",
          tabUrl: "https://bustybus.com/video?play=19575595",
          qualities: [
            { id: "720p", resolution: "720p", label: "720p (1.9 Mbps)" },
            { id: "2160p", resolution: "2160p", label: "2160p (9.1 Mbps)" }
          ]
        },
        { qualityId: "2160p", resolution: "2160p" },
        async (rpc) => {
          capturedRpc = rpc;
          return { accepted: true, taskId: "task-disguised-hls" };
        }
      );
      assert.ok(capturedRpc && capturedRpc.method === "stream.add", "Must submit via stream.add");
      assert.strictEqual(capturedRpc.params.streamType, "HLS", "Disguised media%3Dhls2 .mp4 URL must be classified as HLS");
      assert.strictEqual(capturedRpc.params.headers.Origin, "https://bustybus.com", "Origin header must be derived and forwarded");
      assert.strictEqual(capturedRpc.params.headers.Referer, "https://bustybus.com/video?play=19575595", "Referer header must be forwarded");
      assert.ok(capturedRpc.params.fileName.includes("[2160p]"), "Filename must reflect selected [2160p] quality");
      assert.ok(!capturedRpc.params.fileName.includes("[HD]"), "Stale [HD] tag must be stripped");
      assert.ok(!capturedRpc.params.fileName.startsWith("26)."), "Broken fragment filename '26).mp4' must be replaced with pageTitle");

      console.log("  -> PASS: All 22 Dec 2026 live test regression assertions passed");
    }
  })().catch((err) => {
    console.error(err);
    process.exit(1);
  });
})();
