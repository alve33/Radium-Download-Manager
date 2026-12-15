# What's New in Radium 2.2.1

**Radium Download Manager 2.2.1** is a maintenance, usability, and protocol-support release for **Windows 10 and Windows 11**. It adds native missing-file diagnostics when opening deleted or moved downloads, introduces dedicated MEGA and TeraBox download engines, unifies transfer speed formatting across the UI, and improves browser extension media capture.

---

## 1. New Features

- **MEGA & TeraBox Download Modules (`src/mega/`, `src/terabox/`):** Added dedicated native download engines with URL parsing, metadata resolution, resume persistence, and unit test coverage (`radium_mega_tests`, `radium_terabox_tests`).
- **Missing Completed File Diagnostics (`src/ui/win32_main_window.cpp`):** Opening a completed regular, video, or torrent download now probes the recorded file path via `ProbeCompletedTaskFile` before launching. If the file was deleted or moved, Radium displays a native Windows **File Not Found** dialog (`"This file no longer exists at its original location. It may have been deleted or moved."`) while preserving the download's history and metadata, and reports invalid paths or inaccessible drives/locations cleanly.

## 2. Improvements

- **Unified Transfer Speed Meter (`src/common/speed_meter.hpp`, `src/ui/win32_main_window.cpp`):** Unified `BuildSelectedTaskDetails` speed formatting with `DesktopView::FormatSpeed` for consistent binary-unit telemetry across table rows, status bar, and details panel.
- **Browser Extension & Stream Pipeline Hardening:** Improved content-script media detection, background interception, and stream/HTTP/FTP/torrent engine reliability.

---

## Downloads

| Asset | Architecture | Format | Notes |
| :--- | :---: | :---: | :--- |
| `Radium-Setup-x64-2.2.1.exe` | x64 | Inno Setup Installer | **Recommended for most Windows 10 / 11 users** (includes stream workers) |
| `Radium-Setup-x64-Core-2.2.1.exe` | x64 | Inno Setup Installer | Lightweight installer without bundled FFmpeg / stream workers |
| `Radium-v2.2.1-Windows-x64-Full.zip` | x64 | Portable ZIP | Extract and run; includes stream workers |
| `Radium-v2.2.1-Windows-x64-Core.zip` | x64 | Portable ZIP | Core portable binaries only |
| `Radium-Setup-ARM64-2.2.1.exe` | ARM64 | Inno Setup Installer | Native ARM64 installer for Windows 10 / 11 on ARM |
| `Radium-Setup-ARM64-Core-2.2.1.exe` | ARM64 | Inno Setup Installer | Lightweight native ARM64 installer |
| `Radium-v2.2.1-Windows-ARM64-Full.zip` | ARM64 | Portable ZIP | Native ARM64 portable package with stream workers |
| `Radium-v2.2.1-Windows-ARM64-Core.zip` | ARM64 | Portable ZIP | Native ARM64 core portable binaries |
| `Radium-x64-2.2.1.0.msix` | x64 | Unsigned MSIX | Store-submission package (**unsigned** — requires Store or trusted cert) |
| `Radium-ARM64-2.2.1.0.msix` | ARM64 | Unsigned MSIX | Store-submission package (**unsigned** — requires Store or trusted cert) |
| `Radium-2.2.1.0.msixbundle` | x64 + ARM64 | Unsigned MSIX Bundle | Combined Store-submission bundle (**unsigned**) |
| `radium-extension.zip` | Cross-browser | Extension ZIP | Manifest V3 extension for Chrome, Edge, Brave, and Firefox |
| `SHA256SUMS.txt` | All | Checksums | SHA-256 digests for all release assets |

---

## Upgrade Information

- **Upgrading from 2.2.0 (Installer):** Run `Radium-Setup-x64-2.2.1.exe` (or `Radium-Setup-ARM64-2.2.1.exe`) over your existing installation. Your download history, queue, priorities, and settings in `%LOCALAPPDATA%\Radium Download Manager\state.db` are preserved automatically.
- **Upgrading from 2.2.0 (Portable):** Extract the new ZIP archive and keep your existing `data/` directory to retain your database and settings.
- **In-App Update Check:** Radium 2.2.0 users can check **Help → Check for Updates** to detect and download 2.2.1 directly from GitHub Releases.
