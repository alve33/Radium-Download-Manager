# Changelog

All notable changes to **Radium Download Manager** will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [2.2.2] - 2026-12-25

### New Features & Improvements
- **Automatic DNS-over-HTTPS (DoH) Fallback (`src/brisk_engine/http_client.cpp`, `src/worker_stream/nm3u8dl_re_worker.cpp`, `src/engine_stream/nm3u8dl_re_adapter.cpp`):** Added automatic DoH resolution fallback (`dns.google` / `cloudflare-dns.com`) when system DNS fails or is sinkholed, including a per-host cache in the HTTP client and stream worker, verified public-IP filtering, and an ephemeral loopback-only DoH HTTP `CONNECT` proxy fallback for `yt-dlp` extraction retries.
- **Full Localization & RTL Mirroring Fixes (`translations/desktop.json`, `src/ui/localization.cpp`, `src/ui/design/win32_theme_helpers.cpp`):** Localized remaining main-window, sidebar, details panel, and Settings modal header/footer strings across all 24 locales and fixed RTL layout mirroring issues.
- **Branding & Icon Refinements (`assets/`, `extension/icons/`, `src/app/radium.ico`):** Updated M5 double-chevron branding assets and preserved exact aspect ratio scaling.
- **HTTP/1.1 CDN Compatibility (`src/brisk_engine/http_client.cpp`):** Fixed CDN transfer compatibility when negotiating HTTP/1.1.

### Bug Fixes
- **Settings Dropdown & Theme Toggle (`src/ui/`):** Fixed Settings dropdown dismiss/reopen behavior, added missing dropdown menus, improved language menu toggle and sidebar hover repaint, and made light/dark theme toggling instant.
- **Stream Variant & Extraction Error Handling (`src/worker_stream/nm3u8dl_re_worker.cpp`, `src/engine_stream/nm3u8dl_re_adapter.cpp`):** Fail explicitly when all HLS variant playlist fetches fail and stop unnecessary retries on `Unsupported URL:` errors from `yt-dlp`.
- **CI & Release Build Fixes (`CMakeLists.txt`, `.github/workflows/windows-release.yml`):** Fixed MSVC linker error `LNK1181: cannot open input file 'optimized.lib'` by linking `ZLIB::ZLIB` (or unquoted `ZLIB_LIBRARY`) and passed `CMAKE_TOOLCHAIN_FILE` to the native Windows ARM64 CMake configure step.

## [2.2.1] - 2026-12-15

### New Features
- **MEGA & TeraBox Download Engines (`src/mega/`, `src/terabox/`):** Added native MEGA and TeraBox download modules with URL parsing, resume support, and dedicated unit test suites.
- **Missing Completed File Diagnostics (`src/ui/win32_main_window.cpp`):** Added `DesktopView::ProbeCompletedTaskFile` and native Windows `MessageBoxW` reporting (`File Not Found` / `Invalid File Path` / `Unable to Access File`) when opening completed regular, video, or torrent downloads whose files were deleted, moved, or are inaccessible, without altering download history or metadata.

### Improvements
- **Unified Transfer Speed Meter (`src/common/speed_meter.hpp`, `src/ui/win32_main_window.cpp`):** Unified `BuildSelectedTaskDetails` speed formatting with `DesktopView::FormatSpeed` for consistent binary-unit speed reporting.
- **Browser Extension & Engine Reliability:** Improved content-script media detection, background interception, and HTTP/FTP/stream/torrent download handling.

## [2.2.0] - 2026-11-30

### New Features
- **Orphan Media Candidate Adoption (`extension/js/background.js`):** Media candidates captured under `tabId: -1` (such as service-worker or pre-registration requests) are now matched by document URL or origin and automatically adopted into the active tab's media list, with effective tab resolution from `documentUrl`, `Referer`, and `initiator`.
- **Actionable File Conflict Diagnostics (`src/common/path_sanitizer.cpp`, `src/ui/win32_main_window.cpp`):** `CommitPartFile` now distinguishes sharing/lock violations (files open in another app) and read-only destination files, and the File Conflict dialog expands with word-wrapped error text so messages remain readable.

### Improvements
- **Cross-CDN HLS Variant Grouping (`extension/js/function.js`):** HLS variant playlists hosted on different CDN paths than their `master.m3u8` now group cleanly under the parent master candidate via `variantUrl` matching.
- **Media Segment & Fragment Filtering (`extension/catch-script/catch.js`, `extension/js/function.js`):** Suppressed `.m4s` segments, `init-v1-a1.mp4` / `seg-*` fragments, and `m4s`/`ts`/`cmfv`/`cmfa` MSE buffer matches from flooding the media list while preserving legitimate files such as `init_video.mp4`.
- **Browser Extension Blob & Quality Fallback (`extension/js/content-script.js`, `extension/js/background.js`):** Added `blob:null/` URL support, `variantUrl` fallback when dispatching overlay downloads, and clearer blob fetch failure reporting instead of generic timeouts.
- **Stream Verification & Path Handling (`src/engine_stream/nm3u8dl_re_adapter.cpp`):** Used UTF-8 path conversion (`PathToUtf8`) when invoking `ffprobe`/`ffmpeg` and permitted resolution mismatch checks when validated lower-resolution output is retained.
- **Webpage Watch URL Matching (`src/common/path_sanitizer.cpp`):** `IsWebpageWatchUrl` now strips scheme, host, and trailing slashes before extension checks.

### Bug Fixes
- **Deferred Speculative Acceptance ("Download Later") (`src/core/download_controller.cpp`):** Fixed an issue where a background-prepared download that had already completed in staging would still be treated as completed when the user chose **Download Later**; it now remains paused until explicitly resumed.
- **Base64 Padding for Basic Auth (`src/common/crypto_utils.cpp`):** Fixed `Base64Encode` padding for 1-mod-3 and 2-mod-3 byte remainders (including 4-byte and 5-byte `user:pass` credentials).
- **MV3 Unchecked `lastError` & Promise Rejections (`extension/js/background.js`, `extension/js/popup.js`):** Added `safeTabsQuery` and guarded `chrome.runtime.lastError` and async message handlers to eliminate unchecked `lastError` warnings and unhandled promise rejections.
- **Unexpected WinHTTP Cancel vs. Connection Reset (`src/brisk_engine/http_client.cpp`):** `ERROR_WINHTTP_OPERATION_CANCELLED` is now treated as retryable `ERR_NET_CONNECTION_RESET` when the user did not trigger cancellation.
- **Host Connection Cap & Overloaded Server Backoff (`src/brisk_engine/http_download_engine.cpp`):** Fixed `HostLimits::RecordRefusal` to track the minimum observed cap (`std::min`), stepped down connections before recording refusal, handled `range_split` and `segment_complete` worker exits cleanly, and skipped connection ramp-up when splitting is disabled.
- **Antivirus Strict Mode & Refresh State (`src/core/download_controller.cpp`):** Snapshotted `av_strict_mode` under `m_mutex` during post-download scanning and cleared `pause_reason` on `RefreshTaskUrl`.
- **SQLite Unicode Paths & Step Error Checking (`src/storage/sqlite_store.cpp`):** Used `sqlite3_open16` on Windows for full Unicode database paths and checked `sqlite3_step` return codes in `UpdateTaskProgressAndSegments` and `SetSetting`.
- **Windows Argument Escaping & Credential Cleanup (`src/worker_stream/nm3u8dl_re_worker.cpp`, `src/engine_stream/nm3u8dl_re_adapter.cpp`):** Properly escaped quotes in `RunFfmpegMux` command lines and securely wiped/deleted temporary `@job.rsp` files if `CreateProcessW` fails.
- **Named Pipe & UI Offer Cleanup (`src/ipc/ipc_server.cpp`, `src/ui/win32_main_window.cpp`):** Removed client pipe handles from `m_active_pipe_handles` before `DisconnectNamedPipe`/`CloseHandle` and freed `OfferNotificationData` if `PostMessageW` fails.

### Performance and Stability
- **Buffered Stream Segment Assembly (`src/worker_stream/nm3u8dl_re_worker.cpp`):** Switched segment assembly (`DownloadAndAssembleTrack` and `DownloadAndAssembleLiveTrack`) to 1 MiB buffered file I/O (`AppendBinaryFile` + `pubsetbuf`).

### Other Changes
- **Video Extractor Cleanup (`src/engine_stream/video_extractor.cpp`, `extension/`):** Removed custom adult-website extraction rules and associated test cases.
- **Expanded Regression Coverage (`tests/cpp/unit_tests.cpp`, `tests/test_extension_detection.js`):** Added unit tests for Base64 padding, deferred speculative acceptance, `.m4s`/`init-v1-a1.mp4` suppression, `tabId: -1` manifest adoption, and cross-CDN HLS variant grouping.

## [2.1.0] - 2026-11-26

### New Features
- **Per-Download Priority Scheduling (`src/core/download_controller.cpp`, `src/ui/win32_main_window.cpp`, `src/storage/sqlite_store.cpp`):** Added `High`, `Normal`, and `Low` download priorities via a right-click context submenu, with priority-aware queue ordering, live bandwidth and connection weighting across the HTTP and BitTorrent engines, and SQLite persistence (`priority` column).
- **Speculative Background Video & Stream Downloading (`src/core/download_controller.cpp`, `src/engine_stream/nm3u8dl_re_adapter.cpp`):** Extended speculative background downloading to direct MP4, HLS (`.m3u8`), DASH (`.mpd`), and YouTube dual-track adaptive streams so media transfers begin immediately upon `download.offer` / `stream.add` while awaiting user confirmation.

### Improvements
- **Dynamic Quality Switching in New Download Dialog (`src/ui/win32_main_window.cpp`):** Changing the selected video quality, `itag`, or format in the New Download dialog cancels the in-flight speculative stream transaction and immediately starts a new background transfer for the chosen quality.
- **BitTorrent Engine (`src/engine_torrent/`):** Updated `TorrentEngine`, `PieceManager`, and `MultiFileStorage` for priority-aware scheduling and improved piece and multi-file storage handling.

### Browser Extension
- **YouTube Player Bounds Detection (`extension/js/content-script.js`):** Added `getPlayerTargetRect(video)` to resolve `#movie_player`, `.html5-video-player`, and `ytd-player` container bounds for accurate floating download overlay placement and detection, with expanded regression coverage in `tests/test_extension_detection.js`.

### Bug Fixes
- **Non-Blocking YouTube Worker Pipe Polling (`src/engine_stream/nm3u8dl_re_adapter.cpp`):** Replaced blocking `ReadFile` reads with `PeekNamedPipe` polling in `ExecuteYouTubeExtraction` so cancel and pause requests terminate the worker promptly even when output pauses.
- **IPC Speculative Offer Dispatch (`src/ipc/ipc_server.cpp`):** Routed incoming `download.offer` requests through `BeginSpeculativeOffer` when a speculative callback is registered, falling back cleanly to standard offer queuing if speculative setup fails.
- **Speculative Stream Cancellation & Conflict Handling:** Added `WaitAndCommitSpeculativeOutput` so cancelled speculative stream tasks clean up temporary staging directories and destination file conflicts are detected without leaving partial artifacts.

## [2.0.0] - 2026-11-25

### Major New Features
- **First-Launch Browser Extension Setup & In-App Updater (`src/core/extension_installer.cpp`, `src/ui/extension_setup_dialog.cpp`):** Added a guided first-launch onboarding flow for installing the Manifest V3 browser extension (automatically skipped for existing installations with persisted tasks), plus Settings controls to download or update `radium-extension.zip` from GitHub Releases with atomic staging and rollback.
- **Modular Multi-Site Video Extraction (`src/engine_stream/video_extractor.cpp`, `extension/catch-script/catch.js`):** Added `VideoExtractionManager` (`IVideoExtractor`) supporting YouTube, Bilibili (`__playinfo__` DASH video+audio pairing and multipart episode resolution), Facebook (`fbcdn.net` `bytestart`/`byteend` stripping), and `yt-dlp` fallback, with non-blocking quality probing in the Add Download dialog.
- **Add Torrent File Selector & Magnet Metadata Exchange (`src/ui/win32_main_window.cpp`, `src/engine_torrent/`):** Added a dedicated Add Torrent dialog for `.torrent` files and browser `.torrent` offers (bounded 16 MiB off-UI-thread metainfo fetch), selective multi-file downloading, `.torrent` file creation (`TorrentCreator`), and BEP 9 magnet metadata exchange.
- **Recursive Site Grabber, ZIP Preview & Remote Control (`src/crawler/`, `src/archive/`, `src/remote/`):** Added breadth-first site grabbing with SSRF protection, pre-extraction ZIP archive previewing with Zip Slip and bomb guards, and MCP / remote control RPC support.
- **Store-Ready MSIX & Multi-Arch Bundle Packaging (`installer/msix/`):** Added GitHub Actions packaging for `Radium-x64-2.0.0.0.msix`, `Radium-ARM64-2.0.0.0.msix`, and `Radium-2.0.0.0.msixbundle` (unsigned Store-submission packages).

### Download Engine Improvements
- **Speculative Background Download & Confirmation Continuity:** Eligible browser-intercepted downloads begin transferring in the background while awaiting user confirmation, reducing dispatch latency while cleanly cancelling and cleaning up staging if cancelled or conflicted.
- **File Conflict Resolution & Ghost Task Prevention (`src/core/download_controller.cpp`, `src/core/duplicate_detector.hpp`):** Added an interactive "File Already Exists" dialog with remembered Overwrite / Rename / Skip policies, atomic file replacement, and fixes preventing duplicate dialogs or silent paused ghost tasks on repeated URLs or startup restoration.
- **Segmented HTTP & FTP Reliability:** Fixed a dangling `std::string_view` in the `Content-Range` parser, resolved a recursive mutex deadlock in `SegmentScheduler::WaitForWork`, ensured preempted workers exit cleanly, raised the TTFB preemption floor to 1000 ms, added an in-flight resplit guard, and improved FTP `EPSV`/`PASV`/NAT bypass and `REST 350` resume truncation handling.

### Video & BitTorrent Improvements
- **Stream Quality Integrity & Verification:** Enforced `ffprobe` container verification, honest progress reporting without artificial clamps, and intermediate `.part` preservation on stream retry.
- **Payload-Delta Torrent Rate Meter (`src/engine_torrent/torrent_rate_meter.hpp`):** Replaced raw socket counters with monotonic payload-delta rate reporting, idle reset, verified upload accounting, and sequential piece mode.

### Browser Extension & UI Improvements
- **Browser Extension (`extension/`):** Improved repeat-attempt download correlation, per-tab SPA/fragment navigation URL reconciliation, anchor-bound `blob:`/`data:` artifact capture, and compact closed Shadow DOM video overlay with quality selector and fullscreen sync. Published `radium-extension.zip` directly with releases.
- **Windows 10 / 11 Theme & Layout Polish (`src/ui/`):** Added Windows System Theme detection (System / Light / Dark) with a persisted toolbar toggle, fixed dark-mode input field styling, made the New Download dialog more compact (520×480 DPI-scaled), added synchronous row hover redraws, and updated all platform labels to Windows 10 / 11.

### Security, Reliability & Hygiene
- **Repository-Wide Namespace & Hygiene Cleanup:** Completed internal `openidm`/`flux` → `radium` namespace and macro cleanup (`namespace radium`, `RADIUM_LOG_*`, `WM_RADIUM_*`) while preserving all legacy AppData, Native Messaging, and IPC migration paths. Removed committed binaries and obsolete audit dumps and added `SECURITY.md`, `CODE_OF_CONDUCT.md`, and CI hygiene checks.
- **Post-Download Antivirus Scan & Secret Redaction:** Integrated Windows Defender (`MpCmdRun`) scanning with threat execution blocking and credential scrubbing in logs, UI details, and JSON/CSV exports.

## [1.0.0] - 2026-11-10

### Added
- Native C++20 / Win32 desktop download manager (`radium.exe`) with adaptive segmented HTTP/HTTPS engine (`WinHTTP` + IOCP).
- Out-of-process HLS/DASH/MSS stream pipeline via `N_m3u8DL-RE` and `FFmpeg` in isolated Windows Job Objects.
- Built-in BitTorrent v1 engine with metadata exchange (BEP 9), tracker announces, piece verification, and selective file downloads.
- Manifest V3 browser extension for Chromium and Firefox communicating via `radium-nmh.exe` and per-user ACL-restricted Windows Named Pipes.
- Windows x64 and ARM64 installers and portable packages.
