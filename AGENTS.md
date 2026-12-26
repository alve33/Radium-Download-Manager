# AGENTS.md — Radium Download Manager

Guidance for AI coding assistants and automated contributors working in this repository.

## Prime Rules

1. **Follow repo truth:** Before claiming a feature is shipped or modifying docs, check [`docs/REPO_TRUTH.md`](docs/REPO_TRUTH.md) and [`docs/SCOPE_LEDGER.md`](docs/SCOPE_LEDGER.md).
2. **One canonical control plane:** All task state transitions (`add`, `pause`, `resume`, `cancel`, `delete`, `refresh URL`, `settings`) must route through `DownloadController` (`src/core/download_controller.hpp`). See [`docs/ARCHITECTURE_BOUNDARIES.md`](docs/ARCHITECTURE_BOUNDARIES.md).
3. **No direct SQLite outside storage:** UI, IPC, CLI, Remote, and feature modules must never include `sqlite3.h` or `storage/sqlite_store.hpp`.
4. **No secret leaks:** Never log cookies, `Authorization` headers, API keys, or credentials. Keep tokens out of process command lines.
5. **Version authority:** `VERSION` is the single source of truth. Run `python scripts/generate_config.py --check` when touching versioned files.
6. **No pull requests unless explicitly asked:** Do not create branches or open GitHub pull requests on your own. Commit and push directly only when instructed (and verify changes locally before pushing instead of looping on remote CI runs).
7. **Releases require a `v*` tag:** Merging to `main` does not publish a GitHub Release; `windows-release.yml` only runs `publish-release` on `refs/tags/v*`.

## Required Checks Before Pushing

```powershell
python scripts/check_wiring.py
python scripts/check_translations.py
python scripts/check_docs_claims.py
```

When changing C++ code on Windows:

```powershell
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
ctest --test-dir build/radium-x64 -C Release --output-on-failure
```

Local Windows app deploy (after editing C++ code, when testing the desktop app from `dist\Radium.exe`):

```powershell
Get-Process -Name "radium*" -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 300
cmake --build build --config Release --target radium
Copy-Item -Path "build\Release\radium.exe" -Destination "dist\Radium.exe" -Force
(Get-FileHash "build\Release\radium.exe" -Algorithm SHA256).Hash
(Get-FileHash "dist\Radium.exe" -Algorithm SHA256).Hash
```

Verify both SHA-256 hashes match before telling the user to relaunch `dist\Radium.exe`. (If `cmake` is not on `PATH`, use `C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`.)

When changing browser extension code:

```powershell
node tests/test_extension_detection.js
```

## Key Documents

- [`docs/INDEX.md`](docs/INDEX.md) — Documentation index (checked by CI)
- [`docs/REPO_TRUTH.md`](docs/REPO_TRUTH.md) — Verified root tree, build systems, and feature truth ledger
- [`docs/SCOPE_LEDGER.md`](docs/SCOPE_LEDGER.md) — Shipped vs. wired vs. planned vs. borrowed vs. unsupported
- [`docs/ARCHITECTURE_BOUNDARIES.md`](docs/ARCHITECTURE_BOUNDARIES.md) — Layer rules and canonical controller policy
- [`benchmarks/RESULTS.md`](benchmarks/RESULTS.md) — Authoritative benchmark results
- [`CONTRIBUTING.md`](CONTRIBUTING.md) — Contribution guidelines
