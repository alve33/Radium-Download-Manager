# Radium Browser Extension — Chromium & Firefox MV3 Parity

Radium ships a shared modular MV3 extension (`extension/src/01..07-*.js`) compiled to both Chromium (`manifest.json`) and Firefox (`manifest.firefox.json`).

## Parity Matrix

| Capability | Chromium (Chrome / Edge / Brave) | Firefox | Technical Reason for Any Difference |
| :--- | :--- | :--- | :--- |
| **Download Interception** | `downloads.onDeterminingFilename` hold (`suggest()`), pause while prompting, resume on decline | `webRequest.onHeadersReceived` blocking inspection + `downloads.onCreated` handoff | Firefox does not implement Chromium's `downloads.onDeterminingFilename` event |
| **Request Context Transfer** | Cookies (`cookies.getAll` + partitioned), Referrer, User-Agent, POST correlation, filename/MIME | Same (`cookies.getAll`, `webRequest` headers, filename/MIME) | Identical context payload (`CaptureRecord` v2) |
| **Per-Site Pause & Allowlist** | Popup toggle + synced `pausedSites` storage | Identical | Shared `07-popup-bridge.js` & storage layer |
| **Media Sniffing (HLS/DASH/MP4)** | `webRequest` + DOM video/audio detection + floating overlay | Identical (`webRequest` + DOM overlay) | Shared `05-media-sniffer.js` |
| **Native IPC Transport** | Windows Named Pipe via `radium-nmh.exe` Native Messaging host | Windows Named Pipe via `radium-nmh.exe` Native Messaging host (`HKCU\Software\Mozilla\NativeMessagingHosts`) | Same binary host (`radium-nmh.exe`), separate registry manifest path |
