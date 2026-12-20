# Maintainability Audit — Radium Download Manager

**Date:** 2026-12-21  
**Repository:** `https://github.com/alve33/Radium-Download-Manager` (`main` @ `8e5670f`, with pre-existing dirty working tree changes in `src/brisk_engine/*`, `src/core/download_controller.*`, and `tests/cpp/unit_tests.cpp` left untouched)  
**Scope:** Phase 0 baseline audit before maintainability remediation (no new features).

---

## 1. Before-Changes Baseline Metrics

| Metric | Baseline Value | Evidence / Source |
| :--- | ---: | :--- |
| Source & header files under `src/` (excl. `third_party/`) | **193** | Scanned `.hpp`/`.h`/`.cpp`/`.cc`/`.cxx` under `src/` |
| Lines of code under `src/` (excl. `third_party/`) | **83,986 LOC** | Breakdown in §2 below |
| `scripts/check_wiring.py` (with `wiring_allowlist.txt`) | **0 reported (PASS)** | Masks 14 allowlisted headers |
| `scripts/check_wiring.py` (unfiltered, no allowlist) | **14 findings** | 7 `UNWIRED` + 7 `DEAD-BUT-INCLUDED` |
| Allowlist entries (`scripts/wiring_allowlist.txt`) | **14 entries** | Expiry `2027-02-01`; missing owner, entry point, and proving test |
| CI wiring gate status | **Blocking in `windows-release.yml:52`**, **absent in `repo-hygiene.yml`** | `README.md:423` falsely says `(report-only)` and `189 files` |
| Translation locales (`translations/desktop.json`) | **24 locales, 40 keys each** | `0` missing, `0` extra, `0` placeholder mismatches |
| Broken repo docs referenced by `CONTRIBUTING.md` / CI | **`AGENTS.md` missing at root**; **`docs/INDEX.md` missing** | `.github/workflows/repo-hygiene.yml:54` checks `docs/INDEX.md` |
| Unwired Phase 0 items (code-verified) | **2 genuinely unwired** (+ 5 already wired) | README line 182 roadmap note is stale (§4) |
| Build presets (`CMakePresets.json`) | **4 configure presets** | `windows-x64-release`, `windows-x64-debug`, `windows-arm64-release`, `ninja-multi-config` |
| CTest targets (`CMakeLists.txt:281-289`) | **7 registered** | Plus 10 extra test binaries/scripts outside CTest |
| Submodules (`.gitmodules`) | **3** | `third_party/brisk`, `third_party/cat-catch`, `third_party/N_m3u8DL-RE` |
| vcpkg dependencies (`vcpkg.json`) | **2** | `libtorrent`, `curl[http2,ssl]` |

> **Pre-existing dirty files (untouched):** `src/brisk_engine/async_part_writer.{cpp,hpp}`, `src/brisk_engine/http_download_engine.{cpp,hpp}`, `src/brisk_engine/portable_part_handoff.hpp`, `src/brisk_engine/relink_identity.hpp`, `src/core/download_controller.{cpp,hpp}`, `tests/cpp/unit_tests.cpp`.

---

## 2. Subsystem Inventory & Classification

| Subsystem (`src/`) | Files | LOC | Primary Entry Points | Classification | Key Evidence |
| :--- | ---: | ---: | :--- | :--- | :--- |
| `ui` | 34 | 19,249 | Win32 GUI (`radium.exe`) | **LIVE** | `src/ui/dialogs/common_dialogs.hpp` is an 8-line empty stub (DEAD). |
| `brisk_engine` | 33 | 13,030 | Core HTTP/HTTPS engine via `DownloadController` | **LIVE** | `mirror_selection_policy.hpp`, `segment_planner.hpp`, `segment_scheduler.hpp` are real live code flagged only by regex limitations in `check_wiring.py`. |
| `engine_stream` | 17 | 11,961 | HLS/DASH/YouTube via `DownloadController` & `task_worker_executor` | **LIVE** (except `GalleryDownloader`) | `rtsp_mms_adapter.hpp` used in `download_controller.cpp` & `task_worker_executor.cpp`; `GalleryDownloader` (`video_extractor.cpp:2692-2811`) is **UNWIRED** (0 `src/` callers). |
| `core` | 16 | 9,466 | Canonical `DownloadController` orchestrator | **LIVE** | `GetPreviewUrl()` (`download_controller.cpp:2192`) is called by `remote_control.cpp:725`, not desktop UI. |
| `engine_torrent` | 16 | 5,087 | libtorrent engine via `DownloadController` | **LIVE** + **DEAD** duplicate | `torrent_engine.*`, `torrent_parser.*`, `torrent_creator.*`, `torrent_watch_folder.*` are LIVE. `dht_client.hpp`, `piece_manager.hpp`, `torrent_rate_meter.hpp`, `tracker_client.hpp` are **DEAD** duplicate native stack (0 `src/` callers, tests only). |
| `common` | 17 | 4,550 | Shared helpers, types, settings serializer | **LIVE** | Used across all layers. |
| `mega` | 17 | 3,286 | Native MEGA engine (`radium_mega`) | **LIVE** | Linked into `radium_engines`; tested in `radium_mega_tests`. |
| `worker_stream` | 1 | 2,827 | Standalone `N_m3u8DL-RE.exe` worker | **LIVE** | Built as separate target in `CMakeLists.txt:229`. |
| `archive` | 7 | 2,098 | ZIP preview/extract & external 7-Zip | **LIVE** | `zip_preview` wired (`IDM_CTX_ZIP_PREVIEW`); `external_archive_extractor.hpp` included by `hatch_inplace.hpp` & compiled in `radium_engines`. |
| `ipc` | 3 | 2,012 | Named Pipe IPC (`radium-nmh` ↔ `radium`) | **LIVE** | `src/ipc/ipc_server.cpp` adapts IPC JSON-RPC to controller. |
| `remote` | 5 | 1,948 | Remote Web UI, aria2 RPC, LAN handoff | **LIVE** + **UNWIRED** | `remote_control.cpp` is LIVE; `aria2_notify.hpp` (`DiffAria2Notifications`) has 0 `src/` callers (only `tests/unit/mdm_parity_tests.cpp`). |
| `storage` | 4 | 1,896 | SQLite 3 WAL store & import/export | **LIVE** | Linked only via `radium_storage` / `radium_application`. |
| `platform` | 4 | 1,100 | Win32 integrations, crash handler | **LIVE** | Linked in `radium_platform_win`. |
| `engine_ftp` | 2 | 1,073 | FTP client via `DownloadController` | **LIVE** | `ftp_client.hpp` used in `download_controller.cpp` & `task_worker_executor.cpp`. |
| `packs` | 2 | 1,001 | Debrid & host specialized packs | **LIVE** | Called from `download_controller.cpp` (96 Debrid hits) & `feature_modules.cpp`. |
| `app` | 2 | 931 | `radium.exe` (`main.cpp`), `radium-cli.exe` (`cli_main.cpp`) | **LIVE** | `cli_main.cpp` includes `download_controller.hpp`. |
| `security` | 5 | 868 | Defender scan, binary verifier, admin check | **LIVE** | Linked in `radium_platform_win`. |
| `crawler` | 2 | 616 | Site grabber BFS crawler | **LIVE** | Wired via `IDM_CTX_SITE_GRABBER` (`context_menu_handler.cpp:535`). |
| `nmh` | 1 | 531 | `radium-nmh.exe` Native Messaging Host | **LIVE** | Built as separate target in `CMakeLists.txt:209`. |
| `domain` | 3 | 244 | Pure domain validation & error codes | **LIVE** | `domain/errors.hpp` used in 82 files transitively via `common/types.hpp`. |
| `application` | 1 | 150 | Repository/service interfaces | **LIVE** | Used by `infrastructure/` & architecture boundary tests. |
| `infrastructure` | 1 | 62 | `sqlite_download_repository.hpp` | **DEAD** | 0 references in `src/` and 0 references in `tests/`. |

---

## 3. Unfiltered `check_wiring.py` Findings (14 Headers)

| Header | Raw Status | Actual Status | Action |
| :--- | :--- | :--- | :--- |
| `src/infrastructure/sqlite_download_repository.hpp` | `UNWIRED` | **DEAD** (0 `src/`, 0 `tests/`) | **DELETE** |
| `src/ui/dialogs/common_dialogs.hpp` | `UNWIRED` | **DEAD** (8-line empty stub header) | **DELETE** |
| `src/engine_torrent/dht_client.hpp` | `UNWIRED` | **DEAD** duplicate stack (0 `src/`, 1 test) | **DELETE** (with `.cpp` if unused) or document |
| `src/engine_torrent/piece_manager.hpp` | `UNWIRED` | **DEAD** duplicate stack (0 `src/`, 1 test) | **DELETE** |
| `src/engine_torrent/torrent_rate_meter.hpp` | `UNWIRED` | **DEAD** duplicate stack (0 `src/`, 1 test) | **DELETE** |
| `src/engine_torrent/tracker_client.hpp` | `UNWIRED` | **DEAD** duplicate stack (0 `src/`, 2 tests) | **DELETE** |
| `src/remote/aria2_notify.hpp` | `UNWIRED` | **UNWIRED** (0 `src/` callers, 1 unit test) | **DELETE** or wire into `remote_control.cpp` |
| `src/archive/external_archive_extractor.hpp` | `DEAD-BUT-INCLUDED` | **LIVE** (included by `hatch_inplace.hpp`) | Fix `check_wiring.py` transitive/call-site check |
| `src/brisk_engine/mirror_selection_policy.hpp` | `DEAD-BUT-INCLUDED` | **LIVE** (`mirror_pool.cpp:79` calls `SanitizeHeadersForMirror`) | Fix `check_wiring.py` `[[nodiscard]]` regex |
| `src/brisk_engine/segment_planner.hpp` | `DEAD-BUT-INCLUDED` | **LIVE** (`http_download_engine.cpp`) | Fix `check_wiring.py` header→impl follow |
| `src/brisk_engine/segment_scheduler.hpp` | `DEAD-BUT-INCLUDED` | **LIVE** (`http_download_engine.cpp`) | Fix `check_wiring.py` header→impl follow |
| `src/domain/errors.hpp` | `DEAD-BUT-INCLUDED` | **LIVE** (used in 82 files via `common/types.hpp`) | Fix `check_wiring.py` transitive include check |
| `src/engine_ftp/ftp_client.hpp` | `DEAD-BUT-INCLUDED` | **LIVE** (`download_controller.cpp`, `task_worker_executor.cpp`) | Fix `check_wiring.py` header→impl follow |
| `src/engine_stream/rtsp_mms_adapter.hpp` | `DEAD-BUT-INCLUDED` | **LIVE** (`download_controller.cpp`, `task_worker_executor.cpp`) | Fix `check_wiring.py` header→impl follow |

---

## 4. Phase 0 Decision Table (All 7 Items from README.md:182)

| # | Item | Actual Code Status | Decision | User Value | Effort | Risk | Evidence |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| 1 | **Preview while downloading UI** | Core `GetPreviewUrl()` (`download_controller.cpp:2192`) + Remote API `POST /api/preview` (`remote_control.cpp:725`) exist; **desktop UI menu missing** | **WIRE** (or keep Remote-only & update docs) | High | Low | Low | `src/core/download_controller.cpp:2192-2220`, `src/remote/remote_control.cpp:725-734` |
| 2 | **Gallery download dispatch** | `GalleryDownloader` (`video_extractor.cpp:2692-2811`) has **0 `src/` callers**; only `ParsePrepareOutput` tested | **WIRE** or **DELETE** | Medium | Medium | Low | `src/engine_stream/video_extractor.cpp:2689-2811`, `tests/unit/core_unit_tests.cpp:1306` |
| 3 | **SponsorBlock pass-through** | **ALREADY WIRED** (Settings + Persistence + Worker + IPC + 14 test hits) | **ALREADY LIVE** (remove from Phase 0 note) | High | 0 | None | `settings_center_model.cpp:352,521,909`, `persistence_coordinator.cpp`, `task_worker_executor.cpp`, `nm3u8dl_re_adapter.cpp` |
| 4 | **Link grabber dialog** | **ALREADY WIRED** (`IDM_CTX_LINK_GRABBER`, `RadiumLinkGrabberDlg`) | **ALREADY LIVE** (remove from Phase 0 note) | High | 0 | None | `win32_window_context.hpp:145`, `context_menu_handler.cpp:732,838,875` |
| 5 | **Theme preset picker** | **ALREADY WIRED** (Settings `theme_preset` + 10 WCAG-AA presets + Persistence + Tests) | **ALREADY LIVE** (remove from Phase 0 note) | Medium | 0 | None | `settings_center_model.cpp:361`, `win32_theme_helpers.cpp`, `theme_presets.hpp`, `persistence_coordinator.cpp` |
| 6 | **LAN pairing** | **ALREADY WIRED** (Settings toggle + 6-digit pairing code button + `/api/v1/handoff` + extension + tests) | **ALREADY LIVE** (remove from Phase 0 note) | Medium | 0 | None | `settings_center_model.cpp:813,826`, `remote_control.cpp`, `win32_main_window.cpp`, `extension/js/background.js` |
| 7 | **Debrid UX** | **ALREADY WIRED** (Settings 53 hits + `IDM_CTX_RETRY_DEBRID` + controller 96 hits + 100 test hits) | **ALREADY LIVE** (remove from Phase 0 note) | High | 0 | None | `settings_center_model.cpp:325-492`, `context_menu_handler.cpp:366`, `download_controller.cpp` |

---

## 5. Control Surface Coupling & Duplicate Operation Map

| Control Surface File | Includes `download_controller.hpp`? | Direct `sqlite3.h` / `sqlite_store.hpp`? | Direct Engine Includes | Operations Touched |
| :--- | :---: | :---: | :---: | :--- |
| `src/app/cli_main.cpp` | Yes | **No** | 1 | `pause`, `resume`, `delete` |
| `src/ipc/ipc_server.cpp` | No (adapter interface/ptr) | **No** | 1 | `pause`, `resume`, `cancel`, `delete` |
| `src/remote/remote_control.cpp` | No (uses `m_controller` ref) | **No** | 0 | `pause`, `resume`, `delete` |
| `src/ui/views/desktop_actions_controller.cpp` | No (uses `m_controller`) | **No** | 1 | `pause`, `resume`, `cancel`, `delete`, `settings` |
| `src/ui/application/context_menu_handler.cpp` | No (uses `ctx->controller`) | **No** | **4** | Menu actions (audit needed to ensure no bypass) |
| `src/ui/win32_main_window.cpp` | No (uses controller) | **No** | 1 | `cancel`, `delete`, `settings` |
| `src/ui/views/settings_center_model.cpp` | No | **No** | 1 | Settings draft validation |

**Positive finding:** Zero control surfaces directly include `sqlite3.h` or `sqlite_store.hpp`.  
**Risk finding:** `src/ui/application/context_menu_handler.cpp` has **4** direct engine/utility includes (`brisk_engine/http_client.hpp`, `brisk_engine/single_use_url.hpp`, `archive/zip_preview.hpp`, `engine_stream/video_core_helpers.hpp`).

---

## 6. Documentation Drift & Hygiene Gaps Identified

1. **`README.md` internal RAM contradiction:** Line 20 states `~37.5 MB peak RAM during 2 GiB multi-connection transfers`, while line 67 states `(18–22 MB RAM peak during multi-gigabyte transfers)`.
2. **`README.md:423` stale CI claim:** Claims `scripts/check_wiring.py` scans `189 files` and is `(report-only)`, whereas it actually scans `193 files` and runs **blocking** (no `--report-only`) in `.github/workflows/windows-release.yml:52`.
3. **`README.md:182` stale Phase 0 note:** Lists 5 features as "being wired" that are already wired in `src/ui/`.
4. **Missing `AGENTS.md` at repository root:** Referenced by `CONTRIBUTING.md:5,13,47` and `README.md:444`. (Exists only in a stale worktree.)
5. **Missing `docs/INDEX.md`:** `.github/workflows/repo-hygiene.yml:54` attempts to open `docs/INDEX.md` and verify its links, which fails because the file does not exist in `docs/`.
6. **`scripts/wiring_allowlist.txt` schema:** Only stores `path | expiry | reason` — lacks owner, real entry point, and proving test.
