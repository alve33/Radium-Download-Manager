# Architecture Boundaries — Radium Download Manager

**Last Verified:** 2026-12-21  
**Enforcement:** `CMakeLists.txt` static library targets + `tests/architecture/architecture_tests.cpp` + `scripts/check_wiring.py`

---

## 1. Layer Dependency Rules

The repository organizes `src/` into layered static libraries in `CMakeLists.txt:81-202`:

```text
domain  (pure C++20, zero Win32 / SQLite / UI)
  └── common  (path sanitizer, logger, crypto, types)
        ├── storage  (SQLite 3 WAL store, import/export)
        ├── platform_win  (Win32 integrations, crash handler, security)
        └── engines  (HTTP/Brisk, FTP, Torrent/libtorrent, Stream, Archive, Crawler, Remote, Packs, MEGA)
              └── application  (DownloadController, scheduler, persistence, workers)
                    └── ipc  (Named Pipe IPC server for browser extension)
                          └── ui  (Native Win32 desktop views, dialogs, theme)
```

### Enforced Rules (`tests/architecture/architecture_tests.cpp`)

| Layer | Forbidden Includes | Enforced By |
| :--- | :--- | :--- |
| `src/domain/` | `<windows.h>`, `<winhttp.h>`, `sqlite3.h`, `storage/`, `ui/`, `platform/` | `architecture_tests.cpp:40-50` |
| `src/application/` | `<windows.h>`, `<winhttp.h>`, `sqlite3.h`, `ui/` | `architecture_tests.cpp:53-63` |
| `src/ui/` | `sqlite3.h`, `storage/sqlite_store.hpp` | `architecture_tests.cpp:66-76` |
| `src/core/` | `ui/` | `architecture_tests.cpp:79-89` |
| `src/core/features/` | `sqlite3.h`, `storage/` | `architecture_tests.cpp:92-102` |

### Verified Compliance Across Control Surfaces

| Surface | Path | Uses Controller? | Direct SQLite? | Notes |
| :--- | :--- | :---: | :---: | :--- |
| Desktop UI Actions | `src/ui/views/desktop_actions_controller.cpp` | Yes | **No** | Calls controller for pause/resume/cancel/delete/settings |
| Desktop Context Menu | `src/ui/application/context_menu_handler.cpp` | Yes | **No** | Unused `archive/zip_preview.hpp` removed; 3 engine helpers remain (`http_client.hpp`, `single_use_url.hpp`, `video_core_helpers.hpp`) |
| Diagnostics Bundle | `src/ui/diagnostics_bundle.cpp` | No (read-only export) | **No** | DB export moved to `radium::storage::TaskImportExport::ExportSanitizedHostPolicyDb`; passes `radium_architecture_tests.exe` |
| Desktop Main Window | `src/ui/win32_main_window.cpp` | Yes | **No** | Calls controller for lifecycle and settings |
| CLI | `src/app/cli_main.cpp` | Yes | **No** | Includes `download_controller.hpp` |
| Named Pipe IPC | `src/ipc/ipc_server.cpp` | Yes (via ptr) | **No** | Thin adapter over controller |
| Remote Web UI / aria2 RPC / LAN Handoff | `src/remote/remote_control.cpp` | Yes (`m_controller`) | **No** | Zero direct engine includes |

---

## 2. Canonical Control Path Policy

1. **All task state transitions** (`add`, `pause`, `resume`, `cancel`, `delete`, `refresh URL`, `settings update`) must route through `DownloadController` (`src/core/download_controller.hpp`).
2. **Adapters** (UI, CLI, IPC, Remote Web UI, aria2 RPC, LAN handoff) are responsible only for:
   - parsing & validating external input,
   - calling `DownloadController`,
   - formatting output/errors.
3. **No direct SQLite access** from UI, IPC, CLI, Remote, or feature modules. All persistence stays inside `src/storage/` and `src/core/persistence/`.
4. **No circular header includes** inside subsystems (verified e.g. by removing the unused circular include in `src/archive/hatch_inplace.hpp` during the 2026-12-21 audit).
5. **String-based entry points** (IPC methods, CLI flags, settings keys, aria2 RPC methods, extension messages) must be validated by tests and kept synchronized with `translations/desktop.json` and `scripts/check_translations.py`.
