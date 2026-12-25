# Radium Download Manager — Repository Truth Audit

**Audit Date:** 2026-12-21  
**Repository:** `alve33/Radium-Download-Manager` (`main`, latest tag `v2.2.2`)  
**Generated From:** Actual working-tree state (`git ls-files`, `CMakeLists.txt`, `CMakePresets.json`, `.github/workflows/`, `src/`, `tests/`, `benchmarks/RESULTS.md`, and `gh repo view`).

> **Scope Rule:** This document records what exists and is provably wired in the repository today. It does not rely on README marketing claims alone.

---

## 1. Root Tree Inventory

Every top-level file and directory in the repository root is classified below.

| Path | Kind | Tracked | Classification | Notes |
| :--- | :--- | :---: | :--- | :--- |
| `.agents/` | dir | no | experimental | Local agent workspace/config (untracked) |
| `.claude/` | dir | no | experimental | Local Claude workspace/config (untracked) |
| `.github/` | dir | yes | build tooling | GitHub Actions workflows (9), issue/PR templates, Dependabot |
| `.specify/` | dir | no | experimental | Local spec directory (untracked) |
| `assets/` | dir | yes | active | Branding SVGs, icons, logos |
| `audit/` | dir | no | experimental | Local audit scratch output (untracked) |
| `benchmarks/` | dir | yes | active | Benchmark scripts, `RESULTS.md`, and local trial data |
| `build/` | dir | no | build tooling | Generated CMake build directory (ignored) |
| `config/` | dir | yes | active | Version/config generation inputs |
| `dist/` | dir | no | packaging | Generated build/staging outputs (ignored) |
| `docs/` | dir | yes | documentation | Architecture, audits, protocol refs, i18n READMEs, screenshots |
| `extension/` | dir | yes | active | Manifest V3 browser extension (Chromium & Firefox) |
| `installer/` | dir | yes | packaging | Inno Setup (`radium.iss`), Chocolatey, Scoop, Winget, MSIX, NMH manifests |
| `msix packages/` | dir | no | packaging | Local untracked MSIX output folder |
| `node_modules/` | dir | no | build tooling | Local npm dev dependencies (Playwright, ignored) |
| `outreach/` | dir | no | unknown | Untracked local outreach folder (not part of product) |
| `redesign/` | dir | no | experimental | Untracked UI redesign scratch folder |
| `release/` | dir | yes | packaging | Release metadata/assets tracked in repo |
| `scripts/` | dir | yes | build tooling | Build, packaging, wiring/translation/docs checks, benchmarks |
| `src/` | dir | yes | active | Core C++20/Win32 source code (190 scanned files; 0 `.detach()` calls) |
| `tests/` | dir | yes | active | C++ unit/core/arch/fault tests, 14 fuzz targets, JS/Py suites |
| `third_party/` | dir | no | build tooling | Git submodule checkout directories (untracked content) |
| `tools/` | dir | yes | build tooling | Helper tool staging (`win-x64` workers fetched at build time) |
| `translations/` | dir | yes | active | Offline UI translation catalog (`desktop.json`, 24 locales × 40 keys) |
| `.editorconfig` | file | yes | build tooling | Formatting conventions |
| `.gitattributes` | file | yes | build tooling | Line-ending rules |
| `.gitignore` | file | yes | build tooling | Ignore rules |
| `.gitlab-ci.yml` | file | yes | legacy | Stale mirror CI (`RADIUM_AUTHORITATIVE_VERSION: "2.0.0"` vs `VERSION` `2.2.2`) |
| `.gitmodules` | file | yes | build tooling | 3 submodules (`brisk`, `cat-catch`, `N_m3u8DL-RE`) |
| `AGENTS.md` | file | yes | documentation | AI coding agent rules (added in Phase 0; referenced by `CONTRIBUTING.md` & `README.md`) |
| `CHANGELOG.md` | file | yes | documentation | Release history |
| `CMakeLists.txt` | file | yes | build tooling | Canonical C++20 build definition (C++20, MSVC `/W4 /WX`, CFG/CET) |
| `CMakePresets.json` | file | yes | build tooling | 4 configure presets (`windows-x64-release` → `build/radium-x64`) |
| `CODE_OF_CONDUCT.md` | file | yes | documentation | Community conduct policy |
| `CONTRIBUTING.md` | file | yes | documentation | Contribution guidelines (contains stale doc links tracked for cleanup) |
| `LICENSE` | file | yes | documentation | Apache License 2.0 |
| `Makefile` | file | yes | legacy | Convenience wrapper around CMake (stale SPDX header `GPL-3.0-or-later`!) |
| `NOTICE` | file | yes | documentation | Apache 2.0 attribution notice |
| `package.json` | file | yes | build tooling | Extension build & Playwright/Node test scripts |
| `package-lock.json` | file | yes | build tooling | Lockfile for Node dev dependencies |
| `radium-core-backup-20261126-175220.zip` | file | no | legacy | Untracked local backup zip — candidate to archive/move out of root |
| `README.md` | file | yes | documentation | Primary project README |
| `SECURITY.md` | file | yes | documentation | Security reporting policy |
| `THIRD_PARTY_NOTICES.md` | file | yes | documentation | Third-party component license disclosures |
| `vcpkg.json` | file | yes | build tooling | Manifest dependencies: `libtorrent`, `curl[http2,ssl]` |
| `VERSION` | file | yes | build tooling | Authoritative version string (`2.2.2`) |

---

## 2. Build Systems Inventory

| System | Present? | Files / Config | Status |
| :--- | :---: | :--- | :--- |
| **CMake** | yes | `CMakeLists.txt`, `CMakePresets.json` | **Canonical** build system (C++20, layered static libs, CTest) |
| **Makefile** | yes | `Makefile` | Optional wrapper around CMake; fix SPDX header (`GPL-3.0-or-later` → `Apache-2.0`) |
| **vcpkg** | yes | `vcpkg.json` | **Required** for `libtorrent` and `curl[http2,ssl]` |
| **Node / npm** | yes | `package.json`, `package-lock.json` | Required for `extension/scripts/build.mjs` (`--check` enabled in CI) and JS/Playwright tests |
| **GitHub Actions** | yes | `.github/workflows/*.yml` (9 workflows) | **Canonical** CI & release automation (`windows-release.yml`, `repo-hygiene.yml`, `fuzz.yml`, etc.) |
| **GitLab CI** | yes | `.gitlab-ci.yml` | Mirror pipeline — currently **drifted** (`RADIUM_AUTHORITATIVE_VERSION: "2.0.0"`) |
| **Git submodules** | yes | `.gitmodules` | 3 submodules: `third_party/brisk`, `third_party/cat-catch`, `third_party/N_m3u8DL-RE` |
| **MSIX tooling** | yes | `installer/msix/build-msix.ps1`, `build-msixbundle.ps1`, `AppxManifest.xml.template` | Optional Store/unsigned MSIX packaging |
| **Installer tooling** | yes | `installer/radium.iss`, `scripts/build-installer.ps1`, `installer/{chocolatey,scoop,winget}/` | **Canonical** Windows installer via Inno Setup 6 (`ISCC.exe`) |
| **Release workflow scripts** | yes | `scripts/build-windows-msvc.ps1`, `scripts/build-installer.ps1`, `scripts/fetch-workers.ps1`, `scripts/verify-ffmpeg-capabilities.ps1`, `scripts/verify-release-security.ps1`, `scripts/package-release-zip.ps1`, `scripts/package-extension-zip.ps1`, `scripts/check_wiring.py`, `scripts/check_translations.py` | Active scripts invoked by `.github/workflows/windows-release.yml` |

### Canonical Build & Release Answers

- **Canonical build path:**
  1. Ensure `VCPKG_ROOT` is set (manifest deps in `vcpkg.json`).
  2. `cmake --preset windows-x64-release` (outputs to `build/radium-x64/Release/`)
  3. `cmake --build --preset windows-x64-release`
  4. `ctest --test-dir build/radium-x64 -C Release --output-on-failure`
  (Alternatively, `scripts/build-windows-msvc.ps1` builds into `build/win-x64/Release/` and stages `dist/`.)
- **Canonical release path:** GitHub Actions `.github/workflows/windows-release.yml` triggered on `v*` tags or `main` pushes — runs `check_wiring.py`, builds MSVC x64/ARM64 targets, fetches stream workers (`fetch-workers.ps1`), verifies FFmpeg/security, builds Inno Setup installers (`build-installer.ps1`), packages portable/extension ZIPs, and emits `SHA256SUMS.txt`.
- **Required files for a new contributor to build:** `VERSION`, `CMakeLists.txt`, `CMakePresets.json`, `vcpkg.json`, `.gitmodules`, `src/`, `translations/desktop.json`, `scripts/generate_config.py`, `tests/` (if `BUILD_TESTING=ON`).
- **Optional files:** `Makefile`, `.gitlab-ci.yml`, `installer/msix/*`, `benchmarks/*`, `docs/i18n/*`, `package.json` (only for extension build/JS tests).
- **Should be removed, archived, or documented:**
  - Move `radium-core-backup-20261126-175220.zip` and untracked scratch dirs (`audit/`, `outreach/`, `redesign/`, `msix packages/`) out of the repo root.
  - Update `.gitlab-ci.yml` version variable from `"2.0.0"` to read `VERSION`, or mark it deprecated.
  - Flagged for copyright-owner confirmation: `GPL-3.0-or-later` SPDX headers in `Makefile`, `src/packs/specialized_packs.hpp`, and `src/remote/remote_control.hpp`.
  - Note: `scripts/validate_readmes.py` checks 12 README files cleanly in CI; `.github/workflows/repo-hygiene.yml` now runs `check_secrets.py` and `node extension/scripts/build.mjs --check`.

---

## 3. Feature Truth Ledger

Allowed statuses: `shipped`, `wired`, `partial`, `planned`, `borrowed`, `unsupported`, `deprecated`.

| Feature | Status | Evidence | Entry Point | Tests | Docs | Risk |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 128-connection HTTP/HTTPS engine | shipped | `src/brisk_engine/http_download_engine.cpp`, `host_concurrency_policy.hpp` | `DownloadController` | `tests/cpp/unit_tests.cpp`, `tests/unit/core_unit_tests.cpp` | `README.md`, `benchmarks/RESULTS.md` | Medium (loopback 8-conn slower than IDM; real-world 128-conn needs more user telemetry) |
| BitTorrent v1 | shipped | `src/engine_torrent/torrent_engine.cpp` (libtorrent 2.1.3) | `DownloadController`, Add Torrent dialog | `tests/cpp/unit_tests.cpp`, `tests/cpp/fault_injection_tests.cpp` | `README.md` | Low |
| BitTorrent v2/hybrid | shipped | `src/engine_torrent/torrent_engine.cpp`, `torrent_parser.cpp` (`btmh` / BEP 52) | `DownloadController`, Add Torrent dialog | `tests/cpp/unit_tests.cpp`, `tests/cpp/fault_injection_tests.cpp` | `README.md` (repo description drifted — says v1 only) | Low |
| HLS/DASH | shipped | `src/engine_stream/`, `src/worker_stream/nm3u8dl_re_worker.cpp` | `DownloadController`, `N_m3u8DL-RE.exe` | `tests/cpp/unit_tests.cpp`, `tests/fuzz/fuzz_hls_m3u8.cpp`, `fuzz_dash_xml_dom.cpp` | `README.md` | Medium (external worker compatibility) |
| YouTube pipeline | borrowed | `src/engine_stream/video_extractor.cpp` (wraps `yt-dlp`, `FFmpeg`, JS runtime) | `DownloadController`, `task_worker_executor.cpp` | `tests/cpp/unit_tests.cpp`, `tests/unit/core_unit_tests.cpp` | `README.md` | High (upstream site/PO-token churn) |
| MV3 browser capture | shipped | `extension/src/`, `src/nmh/main.cpp`, `src/ipc/ipc_server.cpp` | `radium-nmh.exe` ↔ Named Pipe | `tests/test_extension_detection.js`, `tests/browser/test_extension_runtime.js` | `docs/BROWSER_CAPTURE_PARITY.md` | Medium (browser store policy limits auto-enable) |
| Firefox temporary add-on support | wired | `extension/manifest.firefox.json`, `src/core/extension_installer.cpp`, `src/ui/extension_setup_dialog.cpp` | `about:debugging` temporary load + NMH registry | `tests/test_extension_detection.js`, `tests/cpp/unit_tests.cpp` | `docs/FIREFOX_PARITY.md` | Medium (no AMO listing; temporary add-on UX) |
| DoH | shipped | `src/brisk_engine/doh_resolver.hpp` | `http_download_engine.cpp`, Settings | `tests/cpp/unit_tests.cpp`, `tests/cpp/fault_injection_tests.cpp` | `README.md` | Low |
| Defender scan | shipped | `src/security/antivirus_scanner.cpp`, `settings_serializer.hpp` | `task_worker_executor.cpp`, Settings (`av_strict_mode`) | `tests/cpp/unit_tests.cpp` | `README.md` | Low (requires Windows Defender `MpCmdRun.exe`) |
| LAN handoff | wired | `src/remote/lan_send_to.hpp`, `src/remote/remote_control.cpp`, `settings_center_model.cpp` | `POST /api/v1/handoff`, UDP `RDM1` beacon, Settings | `tests/cpp/unit_tests.cpp`, `tests/test_extension_detection.js` | `README.md` | Medium (needs multi-PC user validation) |
| CLI | shipped | `src/app/cli_main.cpp` (`radium-cli.exe`, IDM switches `/d /p /f /n /a /s /q`) | `radium-cli.exe` | `tests/test_core_operations.py` | `README.md` | Low |
| MCP server | wired | `src/app/main.cpp:129,318`, `src/remote/remote_control.hpp:22` (`McpStdioServer`) | `radium.exe --mcp` (stdio JSON-RPC 2.0) | `tests/unit/remote_security_tests.cpp` | `README.md` | Medium (needs dedicated MCP integration doc & test) |
| aria2 RPC | wired | `src/remote/remote_control.cpp`, `src/remote/aria2_notify.hpp` | Opt-in loopback port `6800` | `tests/unit/remote_security_tests.cpp`, `tests/unit/mdm_parity_tests.cpp` | `docs/ARIA2_RPC_COMPAT.md` | Low (WebSocket push notifications unsupported) |
| remote web UI | wired | `src/remote/remote_control.cpp` (`Bearer` / `Radium-Sig`) | Embedded HTTP server | `tests/unit/remote_security_tests.cpp` | `README.md` | Medium (auth hardening must remain strict) |
| torrent WebUI | wired | `src/remote/remote_control.cpp`, `src/core/download_controller.cpp` | Port `8463` (`/api/torrents/*`) | `tests/cpp/unit_tests.cpp` | `README.md` | Medium |
| preview proxy | wired | `src/core/download_controller.cpp` (`GetPreviewUrl`), `src/remote/remote_control.cpp` (`POST /api/preview`) | Remote API + Desktop `IDM_CTX_PREVIEW_DOWNLOAD` | `tests/unit/stream_prefetch_proxy_tests.cpp` | `README.md` | Low (desktop menu newly wired in working tree; needs UI smoke test) |
| MEGA engine | wired | `src/mega/` (`radium_mega` static lib) | `DownloadController` | `tests/unit/mega_unit_tests.cpp` | `README.md` | Medium (needs real-world quota/rate-limit validation) |
| debrid integrations | wired | `src/packs/`, `src/core/download_controller.cpp`, `settings_center_model.cpp`, `IDM_CTX_RETRY_DEBRID` | Settings + Context Menu + Controller | `tests/cpp/unit_tests.cpp`, `tests/unit/core_unit_tests.cpp` | `docs/DEBRID_PROVIDER_INTERFACE.md` | Medium (requires user API keys for live testing) |
| link grabber | wired | `src/ui/application/context_menu_handler.cpp`, `win32_window_context.hpp` | `IDM_CTX_LINK_GRABBER` (`RadiumLinkGrabberDlg`) | `tests/cpp/unit_tests.cpp` | `README.md` | Low |
| site grabber | wired | `src/crawler/`, `src/ui/application/context_menu_handler.cpp` | `IDM_CTX_SITE_GRABBER` | `tests/cpp/unit_tests.cpp`, `tests/unit/core_unit_tests.cpp` | `README.md` | Medium (SSRF guards critical) |
| archive extraction | shipped | `src/archive/` (`zip_preview.cpp`, `external_archive_extractor.cpp`, `hatch_inplace.hpp`) | `IDM_CTX_ZIP_PREVIEW`, post-download hook | `tests/unit/zip_selective_extract_tests.cpp`, `tests/fuzz/fuzz_zip_eocd.cpp` | `README.md` | Low |
| scheduler | shipped | `src/core/scheduling/scheduler.cpp` | Main UI / Settings / Controller | `tests/test_scheduler_speed_limiter.py`, `tests/unit/core_unit_tests.cpp` | `README.md` | Low |
| themes | shipped | `src/ui/design/theme_presets.hpp` (10 presets), `win32_theme_helpers.cpp` | Settings / toolbar | `tests/cpp/unit_tests.cpp` | `README.md` | Low |
| translations | shipped | `translations/desktop.json` (24 locales × 40 keys) | Settings / system locale auto-detect | `scripts/check_translations.py` (CI blocking) | `README.md` | Low |
| hedged racing | partial | `src/brisk_engine/tail_policy.hpp`, `src/ui/views/settings_center_model.cpp` | Policy exists; **not enabled in production** | `tests/cpp/unit_tests.cpp` | `README.md` | Low (explicitly marked tested-only) |
| per-site UI rules | planned | `src/brisk_engine/site_rule_engine.hpp` (backend header-filtering exists; full per-site UI editor not built) | Backend only | `tests/cpp/unit_tests.cpp` | `README.md` | Low |
| preview menu wiring | wired | `src/ui/application/context_menu_handler.cpp:420` (`IDM_CTX_PREVIEW_DOWNLOAD` → `GetPreviewUrl`) | Context menu (modified in working tree) | none yet for UI menu click | `README.md` | Low (add UI smoke test before marking `shipped`) |
| GalleryDownloader dispatch | planned | `src/engine_stream/video_extractor.cpp:2692-2811` (0 `src/` callers) | Unwired | `tests/unit/core_unit_tests.cpp` (`ParsePrepareOutput` only) | `docs/SCOPE_LEDGER.md` | Low (do not advertise as shipped) |
| TeraBox | unsupported | `src/application/interfaces.hpp:34` (comment only), `src/common/logger.cpp:89` (header redaction only) | None | none | `README.md` | None (explicitly unsupported) |
