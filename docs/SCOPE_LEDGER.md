# Radium Download Manager — Scope Ledger

**Last Verified:** 2026-12-21  
**Role:** Single source of truth for what Radium **is**, **is becoming**, **borrows**, and **explicitly does not do**.  
**Enforcement:** Verified against `docs/REPO_TRUTH.md` and `README.md` by `scripts/check_docs_claims.py`.

---

## 1. Shipped and Proven

Features that are wired into production, covered by automated tests, documented, and included in released packages.

- **128-connection HTTP/HTTPS engine** — Upfront equipartitioning, adaptive work-stealing, `16 KiB` tail splitting, two-tier NTFS write budgeting (`32 MiB → 256 MiB`), adaptive `STALL_GAPS`, portable `.radpart.json` resume handoff.
- **BitTorrent v1 and v2/hybrid (`btmh` / BEP 52)** — Powered by `libtorrent-rasterbar` 2.1.3 with BEP 9 magnet metadata, BEP 19 WebSeeds, uTP, MSE/PE, PEX, LSD, UPnP/NAT-PMP, IPv6, share-ratio/seed-time limits, and P2P/CIDR IP blocklist.
- **HLS/DASH native worker** — `N_m3u8DL-RE`-compatible native C++20 worker with `BYTERANGE`, `DISCONTINUITY`, `VodProof` resume, clamped live cursor, and fail-closed AES-128 decryption.
- **MV3 browser capture (Chromium)** — Chrome, Brave, and Edge extension communicating over ACL-restricted Windows Named Pipes (`radium-nmh.exe`, zero localhost ports).
- **DoH (DNS-over-HTTPS)** — RFC 8484 JSON resolver with TTL cache and strict `A`/`AAAA` validation.
- **Defender scan** — Post-download `MpCmdRun.exe` scan with `av_strict_mode`.
- **CLI (`radium-cli.exe`)** — Standalone CLI with IDM-compatible `/d /p /f /n /a /s /q` switches.
- **Archive extraction** — Selective ZIP preview/extraction and supervised external extractor (`7-Zip` / `NanaZip` / `PeaZip`) with password retry.
- **Scheduler** — Local time windows, retry backoff, post-queue actions (`SLEEP`/`SHUTDOWN`), dual token-bucket rate limiting.
- **Themes** — 10 WCAG-AA curated presets plus Windows system light/dark synchronization.
- **Translations** — 24 offline interface locales × 40 keys verified by `scripts/check_translations.py`.

---

## 2. Wired but Not Fully Proven

Features wired into the UI and/or backend that need additional real-world testing, dedicated docs, or end-user validation before moving to *Shipped and Proven*.

- **Firefox temporary add-on support** — Shared MV3 codebase with `manifest.firefox.json`; temporary load via `about:debugging` works, no Mozilla AMO store listing yet.
- **LAN handoff** — `POST /api/v1/handoff` + UDP `RDM1` discovery beacon + Settings pairing UI; needs multi-PC field validation.
- **MCP server** — `McpStdioServer` wired via `radium.exe --mcp` (stdio JSON-RPC 2.0); needs dedicated user guide and end-to-end client test.
- **aria2 RPC** — Opt-in loopback listener on port `6800` (see `docs/ARIA2_RPC_COMPAT.md`); WebSocket push notifications are not exposed.
- **Remote web UI** — Authenticated HTTP control surface (`Bearer` / `Radium-Sig`); needs external security audit.
- **Torrent WebUI** — Embedded UI & diagnostics API on port `8463` (`/api/torrents/*`).
- **Preview proxy & desktop menu wiring** — `DownloadController::GetPreviewUrl`, Remote API `POST /api/preview`, and desktop context menu `IDM_CTX_PREVIEW_DOWNLOAD`; needs an automated desktop UI smoke test.
- **MEGA engine** — Native `radium_mega` static library with unit tests; needs real-world quota/rate-limit validation.
- **Debrid integrations** — Provider abstraction (`docs/DEBRID_PROVIDER_INTERFACE.md`), Settings UI, and `IDM_CTX_RETRY_DEBRID`; requires live user API keys for end-to-end testing.
- **Link grabber** — `IDM_CTX_LINK_GRABBER` (`RadiumLinkGrabberDlg`); needs broader real-world HTML/clipboard testing.
- **Site grabber** — Bounded BFS crawler (`IDM_CTX_SITE_GRABBER`) with SSRF guards; needs broader crawl regression tests.

---

## 3. Planned (Roadmap)

Features designed or partially implemented that are **not** yet shipped or wired for end users.

- **Hedged racing** — Tail racing policy exists and is tested in `src/brisk_engine/tail_policy.hpp`, not enabled in production.
- **Per-site UI rules** — Backend sensitive-header filtering exists in `src/brisk_engine/site_rule_engine.hpp`; full per-site UI editor is planned.
- **GalleryDownloader dispatch** — `GalleryDownloader` exists in `src/engine_stream/video_extractor.cpp` with zero production callers in `src/`.
- **aria2 WebSocket push notifications** — Snapshot diff helper `src/remote/aria2_notify.hpp` exists, not exposed over a WebSocket server.

---

## 4. Borrowed Subsystems

Capabilities built on top of external open-source projects (see `THIRD_PARTY_NOTICES.md` and `NOTICE`).

- **libtorrent-rasterbar** — BitTorrent v1/v2/hybrid protocol engine.
- **yt-dlp** — Supervised media extraction for YouTube and supported sites.
- **FFmpeg** — Supervised muxing, metadata, chapters, thumbnail embedding, and audio conversion.
- **gallery-dl** — External image gallery adapter (referenced in `src/engine_stream/gallery_dl_adapter.hpp`).
- **N_m3u8DL-RE** — Stream worker protocol reference / bundled helper (`third_party/N_m3u8DL-RE`).

---

## 5. Unsupported (Explicit Non-Goals)

- **DRM decryption** — DRM-protected streams are explicitly rejected; Radium never attempts decryption.
- **TeraBox** — Not implemented (only header redaction patterns exist in `src/common/logger.cpp`).
- **Telemetry / cloud accounts** — No analytics, tracking, or required accounts.
- **aria2 `addTorrent` / `addMetalink` / `shutdown` / `forceShutdown` / `changePosition` / `changeUri`** — Explicitly unsupported (see `docs/ARIA2_RPC_COMPAT.md`).
