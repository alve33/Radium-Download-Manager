# Browser Capture Parity & Differences (Chromium vs Firefox)

Radium's MV3 browser extension (`extension/src/01..07-*.js`, built into `extension/js/background.js`) targets Chromium (Chrome, Brave, Edge) and Firefox (`manifest.firefox.json`).

| Capability | Chromium (MV3) | Firefox (MV3) | Notes |
| :--- | :--- | :--- | :--- |
| Native Messaging IPC (ACL Named Pipe) | Yes | Yes | Zero open localhost ports; auto-launch via `radium-nmh.exe`. |
| Download Interception | `downloads.onDeterminingFilename` | `webRequest` blocking + `downloads` fallback | Cancels browser copy only after desktop accepts; fail-open on timeout. |
| Capture Deadline & Fail-Open | Yes | Yes | Eliminates double-download race if desktop is slow or closed. |
| Delivery-Uncertainty Semantics | Yes | Yes | Distinguishes `deliveryNotSent` from `deliveryUncertain`. |
| Cookies (incl. CHIPS / Partitioned) | `chrome.cookies.getAll` + `partitionKey` | `cookies` API (where available) | Respects `SameSite=Strict` and `ACCOUNT_LOCK_SITES` guard. |
| POST Body Capture | Fatal UTF-8 decode, skips `multipart/*` | Supported where `requestBody` exposes raw/formData | Preserves real `Content-Type`. |
| Media Sniffer & Attribution Ledger | Yes | Yes | Hooks `fetch`/`XHR`/`MediaSource`/`URL.createObjectURL`. |
| Bulk Page Image Extraction | Yes (incl. open shadow roots) | Yes | `extractAllPageImages()`. |
| Offline Queue When App Absent | Partial (fail-open to browser) | Partial (fail-open to browser) | Queuing when `radium.exe` cannot be launched is tracked as future work. |
