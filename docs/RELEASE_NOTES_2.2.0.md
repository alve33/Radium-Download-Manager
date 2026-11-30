# What's New in Radium 2.2.0

**Radium Download Manager 2.2.0** is a reliability, browser-detection, and stability update for **Windows 10 and Windows 11**. It strengthens HTTP/HTTPS recovery and host-limit backoff, improves HLS and media-segment detection in the Manifest V3 browser extension, and hardens SQLite Unicode path handling, Base64 credential encoding, and stream segment assembly.

---

## 1. New Features

- **Orphan Media Candidate Adoption:** Media candidates captured under `tabId: -1` (such as service-worker or pre-registration requests) are now matched by document URL or origin and automatically adopted into the active tab's media list, with effective tab resolution from `documentUrl`, `Referer`, and `initiator`.
- **Actionable File Conflict Diagnostics:** Overwrite commits now distinguish sharing/lock violations (files open in another app) from read-only destination files, and the **File Already Exists** dialog expands to word-wrap validation errors cleanly.

## 2. Improvements

- **Cross-CDN HLS Variant Grouping:** HLS variant playlists served from different CDN paths than their `master.m3u8` now group under the parent master candidate via `variantUrl` matching.
- **Cleaner Media Candidate Filtering:** Suppressed `.m4s` media segments, `init-v1-a1.mp4` / `seg-*` fragments, and MSE segment buffer matches from cluttering the extension popup while preserving legitimate progressive files such as `init_video.mp4`.
- **Browser Extension Blob & Quality Fallback:** Added `blob:null/` URL support, `variantUrl` fallback when dispatching overlay downloads, and clearer blob fetch failure details instead of generic timeouts.
- **Stream Verification & URL Matching:** Used UTF-8 path conversion when invoking `ffprobe`/`ffmpeg`, allowed resolution mismatch checks when validated lower-resolution output is retained, and normalized scheme/host/trailing slashes in webpage watch URL detection.

## 3. Bug Fixes

- **Deferred Speculative Acceptance ("Download Later"):** Fixed a state bug where a background-prepared download that had already finished in staging would commit as completed when choosing **Download Later**; it now remains paused until resumed.
- **Base64 Padding for Basic Auth:** Fixed `CryptoUtils::Base64Encode` padding for 1-mod-3 and 2-mod-3 byte remainders (including 4-byte and 5-byte `user:pass` credentials).
- **MV3 Unchecked `lastError` & Promise Rejections:** Added `safeTabsQuery` and guarded `chrome.runtime.lastError` and async message handlers in `background.js` and `popup.js` to prevent unchecked `lastError` warnings and unhandled promise rejections.
- **Unexpected WinHTTP Abort Recovery:** `ERROR_WINHTTP_OPERATION_CANCELLED` is now treated as a retryable `ERR_NET_CONNECTION_RESET` when cancellation was not requested by the user.
- **Host Connection Cap & Overloaded Server Backoff:** Fixed `HostLimits::RecordRefusal` to track the minimum observed cap (`std::min`), stepped down connections before recording refusal, handled `range_split` and `segment_complete` worker exits cleanly, and skipped connection ramp-up when splitting is disabled.
- **Antivirus Strict Mode & Refresh State:** Snapshotted `av_strict_mode` under `m_mutex` during post-download scanning and cleared `pause_reason` when refreshing a task URL.
- **SQLite Unicode Paths & Error Checking:** Switched to `sqlite3_open16` on Windows for full Unicode database paths and checked `sqlite3_step` return codes in `UpdateTaskProgressAndSegments` and `SetSetting`.
- **Windows Argument Escaping & Credential Cleanup:** Escaped quotes properly in `RunFfmpegMux` command lines and securely wiped/deleted temporary `@job.rsp` credential files if `CreateProcessW` fails.
- **Named Pipe & UI Offer Cleanup:** Removed client pipe handles from `m_active_pipe_handles` before `DisconnectNamedPipe`/`CloseHandle` and freed `OfferNotificationData` if `PostMessageW` fails.

## 4. Performance and Stability

- **Buffered Stream Segment Assembly:** Switched HLS/DASH track assembly (`DownloadAndAssembleTrack` and `DownloadAndAssembleLiveTrack`) to 1 MiB buffered file I/O (`AppendBinaryFile` + `pubsetbuf`) for faster, lower-overhead segment concatenation.

## 5. Other Changes

- **Video Extractor Cleanup:** Removed custom adult-website extraction rules and associated test cases.
- **Expanded Regression Coverage:** Added unit and extension tests covering Base64 padding, deferred speculative acceptance, `.m4s`/`init-v1-a1.mp4` suppression, `tabId: -1` manifest adoption, and cross-CDN HLS variant grouping.

---

## Downloads

| Asset | Architecture | Format | Notes |
| :--- | :---: | :---: | :--- |
| `Radium-Setup-x64-2.2.0.exe` | x64 | Inno Setup Installer | **Recommended for most Windows 10 / 11 users** (includes stream workers) |
| `Radium-Setup-x64-Core-2.2.0.exe` | x64 | Inno Setup Installer | Lightweight installer without bundled FFmpeg / stream workers |
| `Radium-v2.2.0-Windows-x64-Full.zip` | x64 | Portable ZIP | Extract and run; includes stream workers |
| `Radium-v2.2.0-Windows-x64-Core.zip` | x64 | Portable ZIP | Core portable binaries only |
| `Radium-Setup-ARM64-2.2.0.exe` | ARM64 | Inno Setup Installer | Native ARM64 installer for Windows 10 / 11 on ARM |
| `Radium-Setup-ARM64-Core-2.2.0.exe` | ARM64 | Inno Setup Installer | Lightweight native ARM64 installer |
| `Radium-v2.2.0-Windows-ARM64-Full.zip` | ARM64 | Portable ZIP | Native ARM64 portable package with stream workers |
| `Radium-v2.2.0-Windows-ARM64-Core.zip` | ARM64 | Portable ZIP | Native ARM64 core portable binaries |
| `Radium-x64-2.2.0.0.msix` | x64 | Unsigned MSIX | Store-submission package (**unsigned** — requires Store or trusted cert) |
| `Radium-ARM64-2.2.0.0.msix` | ARM64 | Unsigned MSIX | Store-submission package (**unsigned** — requires Store or trusted cert) |
| `Radium-2.2.0.0.msixbundle` | x64 + ARM64 | Unsigned MSIX Bundle | Combined Store-submission bundle (**unsigned**) |
| `radium-extension.zip` | Cross-browser | Extension ZIP | Manifest V3 extension for Chrome, Edge, Brave, and Firefox |
| `SHA256SUMS.txt` | All | Checksums | SHA-256 digests for all release assets |

---

## Upgrade Information

- **Upgrading from 2.1.0 (Installer):** Run `Radium-Setup-x64-2.2.0.exe` (or `Radium-Setup-ARM64-2.2.0.exe`) over your existing installation. Your download history, queue, priorities, and settings in `%LOCALAPPDATA%\Radium Download Manager\state.db` are preserved automatically.
- **Upgrading from 2.1.0 (Portable):** Extract the new ZIP archive and keep your existing `data/` directory to retain your database and settings.
- **In-App Update Check:** Radium 2.1.0 users can check **Help → Check for Updates** to detect and download 2.2.0 directly from GitHub Releases.
