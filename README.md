<p align="center">
  <img src="assets/branding/RDM_Logo.svg" alt="Radium Download Manager Official Logo" width="128" height="128">
</p>

<p align="center">
  <picture>
    <img alt="Radium Download Manager" src="https://img.shields.io/badge/RADIUM-DOWNLOAD%20MANAGER-e03131?style=for-the-badge&logo=windows11&logoColor=white" height="42">
  </picture>
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <b>English</b> · <a href="docs/i18n/README.ja.md">日本語</a> · <a href="docs/i18n/README.zh-CN.md">简体中文</a> · <a href="docs/i18n/README.zh-TW.md">繁體中文</a> · <a href="docs/i18n/README.ko.md">한국어</a> · <a href="docs/i18n/README.es.md">Español</a> · <a href="docs/i18n/README.fr.md">Français</a> · <a href="docs/i18n/README.pt-BR.md">Português</a> · <a href="docs/i18n/README.de-DE.md">Deutsch</a> · <a href="docs/i18n/README.ru-RU.md">Русский</a> · <a href="docs/i18n/README.it-IT.md">Italiano</a> · <a href="docs/i18n/README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Native C++20 Windows 10 / 11 download manager built to outperform legacy and bloated alternatives.</b><br>
  128-connection adaptive HTTP/HTTPS engine · libtorrent v1/v2 BitTorrent · native HLS/DASH &amp; YouTube video pipeline · MV3 zero-localhost browser capture · built-in DoH, Defender scan, LAN handoff, CLI &amp; MCP server.<br>
  Zero Electron bloat. <b>41.59 MB</b> avg peak RAM / <b>595.06 MB/s</b> median speed (10-round 8-conn NTFS-flushed loopback bench; 4/10 rounds saw transient stalls; see <a href="#performance-benchmarks">full stats</a>). <sub><i>Isolated Engine Bench (128-conn, no disk flush): 57.21 MB peak RAM, 387.59 MB/s.</i></sub>
</p>

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/alve33/Radium-Download-Manager?style=flat-square"></a>
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Download for Windows" src="https://img.shields.io/badge/Download-Windows%20x64%20(v2.2.1)-0078D4?style=flat-square&logo=windows11"></a>
  <img alt="Language: C++20" src="https://img.shields.io/badge/Language-ISO%20C%2B%2B20-00599C?style=flat-square&logo=c%2B%2B">
  <img alt="UI: Native Win32" src="https://img.shields.io/badge/UI-Native%20Win32-22c55e?style=flat-square">
  <img alt="Extension: Manifest V3" src="https://img.shields.io/badge/Extension-Manifest%20V3-eab308?style=flat-square&logo=googlechrome">
  <img alt="License: Apache-2.0" src="https://img.shields.io/badge/License-Apache--2.0-blue.svg?style=flat-square">
  <a href="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml"><img alt="Windows release build" src="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#quick-overview"><b>Overview</b></a> ·
  <a href="#downloads--installation"><b>Downloads</b></a> ·
  <a href="#key-features"><b>Features</b></a> ·
  <a href="#light-and-dark-themes"><b>Themes</b></a> ·
  <a href="#multilingual-interface"><b>Languages</b></a> ·
  <a href="#performance-benchmarks"><b>Benchmarks vs IDM</b></a> ·
  <a href="#high-performance-download-engine"><b>Download Engine</b></a> ·
  <a href="#bittorrent-downloads"><b>BitTorrent</b></a> ·
  <a href="#adaptive-stream-pipeline"><b>Stream Pipeline</b></a> ·
  <a href="#browser-integration"><b>Browser Capture</b></a> ·
  <a href="#under-the-hood"><b>Architecture</b></a> ·
  <a href="#testing-and-verification"><b>Verification</b></a> ·
  <a href="#license-and-credits"><b>License & Credits</b></a>
</p>

<br>

<p align="center">
  <img src="docs/images/readme/radium-main-window.png" alt="Radium Download Manager Main Window showing active segmented downloads, transfer speeds, and category filters" width="100%">
  <br>
  <sub>The Radium main application window: Deep Charcoal dark theme, live segmented progress bars, speed and size telemetry, and category filters.</sub>
</p>

<br>

## Status & Scope Overview

All claims below map directly to [`docs/SCOPE_LEDGER.md`](docs/SCOPE_LEDGER.md) and [`docs/REPO_TRUTH.md`](docs/REPO_TRUTH.md) (enforced by `scripts/check_docs_claims.py`).

- **Shipped core engine features:** 128-connection HTTP/HTTPS engine (`16 KiB` tail splitting, two-tier NTFS write budgeting, portable `.radpart.json` resume), DoH (RFC 8484), Defender scan (`MpCmdRun.exe`), standalone CLI (`radium-cli.exe`), selective ZIP & external archive extraction, scheduler & dual token-bucket rate limiter, 10 WCAG-AA themes, and 24 offline UI locales.
- **Shipped browser capture features:** Chromium MV3 extension (Chrome, Brave, Edge) communicating over ACL-restricted Windows Named Pipes (`radium-nmh.exe`, zero localhost ports). *(Firefox temporary add-on support is wired via `manifest.firefox.json` — see [`docs/FIREFOX_PARITY.md`](docs/FIREFOX_PARITY.md).)*
- **Shipped torrent features:** BitTorrent v1 and v2/hybrid (`btmh` / BEP 52) via `libtorrent-rasterbar` 2.1.3 with BEP 9 magnets, BEP 19 WebSeeds, uTP, MSE/PE, PEX/LSD, share-ratio/seed-time limits, and IP blocklist.
- **Shipped stream features:** Native C++20 HLS/DASH worker (`BYTERANGE`, `DISCONTINUITY`, `VodProof` resume, clamped live cursor, fail-closed AES-128).
- **Roadmap features (planned / not shipped yet):** Hedged racing (policy tested in `tail_policy.hpp`, disabled in production), full per-site UI rules editor (backend header filtering exists in `site_rule_engine.hpp`), `GalleryDownloader` production dispatch, and aria2 WebSocket push notifications.
- **Borrowed subsystems:** `libtorrent-rasterbar`, `yt-dlp`, `FFmpeg`, `gallery-dl`, and `N_m3u8DL-RE` (see [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) and [`NOTICE`](NOTICE)).
- **Unsupported:** DRM decryption, TeraBox, telemetry/cloud accounts, and aria2 `addTorrent`/`addMetalink`/`shutdown`/`forceShutdown`/`changePosition`/`changeUri`.

> Additional capabilities such as LAN handoff, MCP server (`--mcp`), aria2 RPC, remote web UI, torrent WebUI, preview proxy/menu wiring, MEGA engine, Debrid integrations, link grabber, and site grabber are **wired** in the codebase and undergoing broader field validation (see [`docs/SCOPE_LEDGER.md`](docs/SCOPE_LEDGER.md#2-wired-but-not-fully-proven)).

<br>

## Quick Overview

Radium is a lightweight, high-speed Windows 10 / 11 download manager designed to replace bulky, ad-filled alternatives. It combines high-speed multi-connection file downloads with one-click browser video fetching and stream muxing.

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ Native Speed</h3>
      Zero Electron bloat. Written purely in C++20 with Win32 and Direct2D/GDI. Starts in milliseconds and maintains a bounded memory footprint (41.70 MB median peak RAM in 10-round 8-conn NTFS-flushed loopback transfers; 57.21 MB in Isolated Engine Bench, 128-conn, no disk flush). See <a href="benchmarks/RESULTS.md">benchmarks/RESULTS.md</a>.
    </td>
    <td width="25%" valign="top">
      <h3>🔀 Adaptive 128-Worker Engine</h3>
      Scales from 1 to 128 connections with upfront equipartitioning, <code>16 KiB</code> tail splitting, zero-duplicate tail takeover (<code>tail_policy.hpp</code>; hedged racing policy tested, not yet enabled in production), sensitive-header filtering (<code>site_rule_engine.hpp</code>; full per-site UI rules planned), two-tier write budgeting (<code>32 MiB → 256 MiB</code> during NTFS flushes), per-segment <code>disk_wait</code> pause, adaptive <code>STALL_GAPS</code> dead-socket recovery, DoH caching, persistent SQLite <code>host_policy</code> caps (surviving restarts with 7-day decay), and redacted durable <code>.radpart.json</code> save/load handoff.
    </td>
    <td width="25%" valign="top">
      <h3>🌐 Hardened Browser Capture</h3>
      MV3 extension for Chrome, Brave, Edge, and Firefox over ACL-restricted Windows Named Pipes (zero localhost ports). Features capture-deadline fail-open, delivery-uncertainty semantics, CHIPS/incognito/POST transfer, <code>AttributionLedger</code>, <code>Set-Cookie</code> harvesting, <code>video.lookup/poll</code>, and bulk page image grabbing.
    </td>
    <td width="25%" valign="top">
      <h3>🎬 Pro Video &amp; BitTorrent</h3>
      Native C++20 HLS/DASH worker (<code>VodProof</code> resume, <code>BYTERANGE</code>, <code>DISCONTINUITY</code>, clamped live cursor, fail-closed AES-128), <code>sidx</code> byte-range clip slicer, SponsorBlock <code>FFMETADATA1</code>, HDR/language ranking, <code>gallery-dl</code>, <code>.part</code> preview proxy, plus <b>libtorrent-rasterbar</b> (BEP 52 v2, uTP, MSE/PE, WebSeeds, IP blocklist).
    </td>
  </tr>
</table>

<br>

## Downloads & Installation

The latest published release is **[v2.2.1](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.1)**.

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-x64-2.2.1.exe">
    <img alt="Download for Windows 10/11 (x64)" src="https://img.shields.io/badge/Download%20for%20Windows%2010%2F11%20(x64)-v2.2.1%20Standard%20Installer-0078D4?style=for-the-badge&logo=windows11&logoColor=white" height="46">
  </a>
</p>

<p align="center">
  <sub>Recommended installer for Windows 10 / 11 x64 — bundles Radium, stream workers (N_m3u8DL-RE &amp; FFmpeg), Native Messaging Host, and MV3 browser extension assets.</sub>
</p>

<details>
<summary><b>Advanced / Portable Packages</b> (ARM64, Portable ZIPs, Core, MSIX, Checksums)</summary>

| Package | Architecture | Format | Description |
| :--- | :---: | :---: | :--- |
| **Radium Portable Full** | x64 | [ZIP Archive](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-x64-Full.zip) | Portable package bundling N_m3u8DL-RE &amp; FFmpeg stream workers |
| **Radium Portable Core** | x64 | [ZIP Archive](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-x64-Core.zip) | Core package; stream tools must be available separately |
| **Radium Core Installer** | x64 | [Setup (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-x64-Core-2.2.1.exe) | Lightweight installer without bundled stream binaries |
| **Radium Installer (ARM64)** | ARM64 | [Setup (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-ARM64-2.2.1.exe) | Native installer for Windows 10 / 11 on ARM |
| **Radium Portable Full (ARM64)** | ARM64 | [ZIP Archive](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-ARM64-Full.zip) | Portable package with ARM64 stream tools |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.1) | Unsigned Store-ready MSIX packages (requires trusted cert or Store) |
| **Browser Extension (Manual ZIP)** | Cross-browser | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/radium-extension.zip) | Standalone Manifest V3 extension for Chrome, Brave, Edge &amp; Firefox |

Cryptographic checksums for all published release binaries are available in [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/SHA256SUMS.txt).

</details>

> [!NOTE]
> ### 🧩 Browser Extension Registration
> The Windows installer automatically deploys the MV3 extension assets to `%LOCALAPPDATA%\Radium\extension\`, registers the Native Messaging Host manifests (`com.radium.nmh.json` &amp; browser-specific aliases for Chrome, Edge, Brave, and Firefox), and writes the Chromium external-extension registry keys (`HKCU\Software\Google\Chrome\Extensions\<ID>` and Edge/Brave equivalents).
>
> **Portable builds:** Run `scripts\register-native-messaging.ps1` once from the portable folder to register the Native Messaging Host.
>
> *Browser policy note:* Modern Chrome/Edge builds on Windows restrict unpacked external-extension registry paths outside the Chrome Web Store / Edge Add-ons or Enterprise policy. If your browser does not auto-enable the extension after restart, load `%LOCALAPPDATA%\Radium\extension\` once via `chrome://extensions` → **Developer mode** → **Load unpacked** (or `about:debugging#/runtime/this-firefox` → `manifest.firefox.json` for Firefox).

<br>

## Key Features

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="docs/images/readme/radium-new-download-dialog.png" alt="Radium New Download Dialog showing file metadata pre-flight probing, category detection, and disk space calculation" width="100%">
      <br>
      <sub>Instant Add Download prompt with pre-flight file probing, directory selection, and disk space guards.</sub>
      <h3>Smart Interception &amp; Pre-Flight Probing</h3>
      Whether triggered from the browser extension, clipboard URL detection, or manual URL entry, Radium validates requests before allocating bandwidth.
      <br><br>
      <b>Capabilities:</b>
      <ul>
        <li>Pre-flight header inspection (<code>HEAD</code>/<code>Range</code>) and RFC 5987 / 6266 filename decoding</li>
        <li>Real-time drive volume free-space calculation with safe disk pre-allocation</li>
        <li>Dynamic stream quality selection (Best, Video Only, Audio Only)</li>
        <li>Path traversal defense (strips <code>..</code> and NTFS alternate data streams <code>:</code>)</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <img src="docs/images/readme/radium-add-torrent-dialog.png" alt="Radium Add Torrent Dialog showing selective file tree hierarchy, size inspection, and piece verification options" width="100%">
      <br>
      <sub>Native Add Torrent dialog with selective file tree selection, metadata inspection, and disk estimation.</sub>
      <h3>libtorrent-rasterbar BitTorrent (v1 &amp; v2/Hybrid)</h3>
      Add torrent files or magnet links directly. Radium inspects the metadata, presents the file hierarchy, and lets you select individual files to download with full modern swarm controls.
      <br><br>
      <b>Capabilities:</b>
      <ul>
        <li>BEP 9 magnet metadata, BEP 52 v2/hybrid torrents, uTP, MSE/PE encryption, PEX, LSD, UPnP/NAT-PMP &amp; IPv6</li>
        <li>BEP 19 HTTP WebSeeds (<code>AddWebSeedsToTask</code>), tracker normalization &amp; persistent DHT / fast-resume</li>
        <li>Per-torrent share-ratio &amp; seed-time limits plus O(log N) PeerGuardian P2P / CIDR IP blocklist</li>
        <li>Interactive selective file tree, sequential streaming mode, torrent creation &amp; watch folders</li>
      </ul>
    </td>
  </tr>
  <tr>
    <td colspan="2" valign="top">
      <img src="docs/images/readme/radium-settings-dialog.png" alt="Radium Settings Center showing connection limits, category routing, proxy settings, and browser integration status" width="100%">
      <br>
      <sub>Comprehensive Settings Center: Connection concurrency, category folder routing, proxy settings, and browser IPC status.</sub>
      <h3>Deep Configuration &amp; Native System Integration</h3>
      Customize every aspect of transfer behavior: configure connection limits (1–128), global speed limits, default download directories by file type, proxy routes (Direct, System, Manual, PAC), encrypted DNS-over-HTTPS, archive password lists, and browser integration rules.
    </td>
  </tr>
</table>

### Core Subsystem Hardening

- **Encrypted DNS &amp; Network Privacy:** Built-in RFC 8484 JSON DNS-over-HTTPS resolver (Cloudflare, Google, Quad9, custom HTTPS) with strict `A`/`AAAA` record validation, overflow guards, and a bounded 512-entry TTL cache.
- **Link Grabber, Cloud Hosts &amp; Debrid:** Multi-URL clipboard/HTML batch grabber with host grouping and category classification, direct Google Drive large-file bypass normalizer, Gofile, MediaFire, Rapidgator, native MEGA engine, Debrid (Real-Debrid, AllDebrid, Premiumize, TorBox, Mega-Debrid), and Click'n'Load 2.
- **Download Scheduling &amp; Speed Limiting:** Deterministic local start/stop time windows, retry backoff, offline elapsed window reconciliation, post-queue actions (`SLEEP`/`SHUTDOWN`), and dual token-bucket rate limiting across HTTP, FTP, and BitTorrent.
- **Archives &amp; Post-Download Automation:** Selective ZIP extraction/preview, supervised `7-Zip` / `NanaZip` / `PeaZip` extraction in Windows Job Objects with stdin-only saved password-list retry (fail-fast, 64-attempt cap), safe in-place extraction planning, and Windows Recycle Bin deletion (`SHFileOperationW`).
- **Site Grabber:** Bounded BFS crawler with depth (1–5) and page caps, HTML/CSS link extraction, redirect base URL propagation, and strict SSRF defenses against private/loopback/multicast destinations.
- **Antivirus Scanning &amp; Integrity:** Post-download Windows Defender (`MpCmdRun.exe`) scanning with strict fail mode (`av_strict_mode`), `BCrypt` SHA-256 binary verification, and 13 libFuzzer targets.
- **Remote Control, LAN Handoff, CLI &amp; AI (MCP):** Authenticated remote web UI (`Bearer` / constant-time `Radium-Sig`), cross-device LAN **Send to Device** (`POST /api/v1/handoff` + UDP `RDM1` discovery beacon), aria2 JSON-RPC, stdio MCP server for AI assistants, and standalone `radium-cli.exe` with IDM-compatible switches (`/d /p /f /n /a /s /q`).
- **Expired-Link Recovery &amp; Mirrors:** If a download link expires, re-capture it from your browser and Radium resumes the same task from the fresh link after verifying it is the same file. Additional mirror URLs are verified by content sampling before use.
- **Native MEGA Engine:** Native MEGA file and folder downloads with resume — no browser tab or third-party tool required.
- **Privacy (No Telemetry):** Radium has no telemetry, no analytics, and no account. It contacts only the hosts you download from, your chosen DNS resolver, and update/tool servers when requested.
- **Roadmap Note:** SponsorBlock pass-through, link grabber dialog, theme preset picker, LAN pairing, Debrid UX, and desktop preview menu wiring (`IDM_CTX_PREVIEW_DOWNLOAD` → `DownloadController::GetPreviewUrl`) are wired in the codebase. Hedged racing (policy tested, disabled in production), full per-site UI rules, and `GalleryDownloader` dispatch remain planned/partial in [`docs/SCOPE_LEDGER.md`](docs/SCOPE_LEDGER.md). TeraBox is not supported.

<br>

## Light and Dark Themes

Radium is tailored for Windows 10 / 11 with comprehensive first-class support for both light and dark visual aesthetics. Whether working in bright daytime ambient environments or low-light workspaces, the entire user interface—from table grids and progress indicators to configuration modals—adapts cleanly.

<p align="center">
  <img src="docs/images/readme/radium-main-window-light.png" alt="Radium Download Manager Main Window (Light Mode) showing clean light appearance with native Win32 styling" width="100%">
  <br>
  <sub><b>Light Mode Interface:</b> Crisp, daylight-friendly appearance with adaptive contrast, rounded controls, and instant theme switching.</sub>
</p>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>☀️ Light Mode</h3>
      <ul>
        <li><b>Aesthetic:</b> Crisp, modern high-contrast white canvas (<code>#FFFFFF</code>) with light neutral surface elevation (<code>#F5F7F9</code>) and soft separators (<code>#E1E8ED</code>).</li>
        <li><b>Primary Accent:</b> Refined Sky Blue (<code>#168BCB</code>) for selection states, focus highlights, and active progress gauges.</li>
        <li><b>Typography:</b> Deep charcoal text (<code>#202124</code>) and slate secondary metadata (<code>#656B73</code>) meeting WCAG AAA legibility targets.</li>
        <li><b>Native Windows Theming:</b> Seamless integration with Windows <code>Explorer</code> theme controls and lightweight translucent glass accents.</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <h3>🌙 Dark Mode</h3>
      <ul>
        <li><b>Aesthetic:</b> Deep space slate canvas (<code>#0F172A</code> / <code>#161618</code>) with elevated navy surfaces (<code>#1E293B</code> / <code>#28282E</code>).</li>
        <li><b>Primary Accent:</b> Signature Coral Red (<code>#FF4757</code>) preserving Radium's classic visual identity alongside Celestial Violet (<code>#8B5CF6</code>) stream badges.</li>
        <li><b>Typography:</b> Crisp off-white text (<code>#F8FAFC</code>) with muted slate secondary labels (<code>#94A3B8</code>) for comfortable night viewing.</li>
        <li><b>Native Windows Theming:</b> Full <code>DarkMode_Explorer</code> control styling with dark window frames and subtle edge lighting.</li>
      </ul>
    </td>
  </tr>
</table>

### Dynamic Theme Switching, 10 WCAG-AA Presets & System Detection
- **10 Built-in Curated Presets:** `Radium Dark`, `Radium Light`, `Classic Win32`, `High Contrast`, `Metro Blue`, `Fluent Slate`, `Emerald`, `Aero Glass`, `Nord`, and `Solarized Dark` — every preset verified to pass **WCAG AA (`>= 4.5:1`)** text contrast against both window and surface backgrounds (`src/ui/design/theme_presets.hpp`).
- **System Synchronization (`system`):** Automatically polls and adheres to the Windows system-wide app theme (`AppsUseLightTheme` in Windows Personalize registry). Changing your Windows theme immediately adjusts Radium without a restart.
- **Explicit Modes &amp; Persistence:** Pin any theme permanently via toolbar/settings; choices are committed immediately and retained across restarts.

<br>

## Multilingual Interface

Radium is built from the ground up for a global user base. Internationalization is integrated natively into the core Win32 desktop application, utilizing ISO standard language catalogs and offline translation resources with zero external web dependency.

> [!NOTE]
> **README Translations vs. Application Interface Languages:**
> To keep the repository clean and maintainable, complete GitHub documentation is provided in **12 primary README languages** (accessible via the selector at the top). The actual **Radium desktop application**, however, includes built-in interface catalogs for **24 native languages and writing systems**!

### Key Multilingual Capabilities
- **Comprehensive Settings Selection:** Switch application languages instantly through the **Settings Center** (`General` tab) or the sidebar language entry.
- **Native Writing Systems:** All languages are displayed in their authentic native scripts (e.g., *日本語*, *한국어*, *العربية*, *Русский*) so users can always identify their native language effortlessly.
- **Instant Switching & Persistent Preferences:** Changing language preferences updates the interface dynamically and persists seamlessly across app restarts.
- **Automatic System Locale Resolution:** On first launch, Radium queries `GetUserDefaultLocaleName` to automatically match your Windows display language.
- **Offline & Self-Contained:** Language strings are loaded directly from local JSON catalogs (`translations/desktop.json`) with fallback to English for missing keys.
- **Script & Unicode Fidelity:** Native ISO C++20 Unicode pipeline using UTF-8 internally and `std::wstring` at Win32 boundaries, with right-to-left (RTL) layout awareness designed for Arabic (`ar-SA`) and Persian (`fa-IR`).


<br>

## Performance Benchmarks

Radium (**Experiment D** candidate) is evaluated against **Internet Download Manager (IDM)** across **10 alternating paired rounds** using a controlled local HTTP 206 loopback server (`http://127.0.0.1:8080/test_2gb.bin`, virtual **2 GiB / 2,147,483,648 bytes** file, **8 concurrent connections**, zero ISP bottleneck) with storage/Defender cooldown before each round. Metrics are sampled every 250 ms via `psutil`; exact CPU-seconds come from `user + system` `cpu_times()`.

| Round | Radium MB/s | IDM MB/s | Radium Transfer (s) | IDM Transfer (s) | Radium Merge (s) | IDM Merge (s) | Radium Wall (s) | IDM Wall (s) | Radium Peak RAM (MB) | IDM Peak RAM (MB) | Radium CPU-s | IDM CPU-s | Radium Conns | IDM Conns |
| :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 666.25 | 237.25 | 3.08 | 8.67 | 0.19 | 2.49 | 3.27 | 11.17 | 40.79 | 45.01 | 6.56 | 12.64 | 13 | 13 |
| 2 | 266.79 | 256.01 | 7.69 | 8.05 | 0.09 | 2.54 | 7.78 | 10.59 | 42.21 | 45.40 | 7.22 | 11.00 | 12 | 15 |
| 3 | 390.85 | 253.28 | 5.25 | 8.12 | 0.21 | 2.36 | 5.46 | 10.48 | 41.65 | 46.00 | 6.05 | 11.17 | 18 | 13 |
| 4 | 329.16 | 250.32 | 6.23 | 8.22 | 0.21 | 2.34 | 6.45 | 10.55 | 42.12 | 45.45 | 5.73 | 11.92 | 11 | 15 |
| 5 | 642.80 | 249.45 | 3.19 | 8.25 | 0.06 | 4.10 | 3.24 | 12.34 | 41.08 | 45.35 | 6.22 | 10.91 | 9 | 14 |
| 6 | 593.54 | 256.85 | 3.45 | 8.02 | 0.10 | 4.84 | 3.56 | 12.86 | 41.76 | 46.09 | 7.00 | 11.09 | 10 | 16 |
| 7 | 687.34 | 250.44 | 2.98 | 8.22 | 0.26 | 2.39 | 3.24 | 10.60 | 41.42 | 44.92 | 5.72 | 12.17 | 15 | 13 |
| 8 | 596.57 | 253.81 | 3.44 | 8.11 | 0.29 | 6.08 | 3.73 | 14.17 | 41.84 | 45.12 | 6.12 | 11.02 | 8 | 11 |
| 9 | 625.41 | 252.23 | 3.28 | 8.17 | 0.25 | 2.37 | 3.53 | 10.55 | 41.11 | 46.12 | 6.27 | 10.78 | 13 | 17 |
| 10 | 324.25 | 249.84 | 6.33 | 8.23 | 0.23 | 2.48 | 6.56 | 10.72 | 41.95 | 45.39 | 5.59 | 12.31 | 15 | 12 |
| **Mean** | **512.30** | **250.95** | **4.49** | **8.21** | **0.19** | **3.20** | **4.68** | **11.40** | **41.59** | **45.48** | **6.25** | **11.50** | **12.40** | **13.90** |
| **Median** | **595.06** | **251.33** | **3.45** | **8.20** | **0.21** | **2.48** | **3.64** | **10.66** | **41.70** | **45.39** | **6.17** | **11.13** | **12.50** | **13.50** |
| **Std Dev** | **163.91** | **5.45** | **1.73** | **0.18** | **0.08** | **1.33** | **1.72** | **1.28** | **0.48** | **0.44** | **0.54** | **0.68** | **3.06** | **1.85** |
| **IQR** | **293.87** | **3.72** | **2.78** | **0.12** | **0.13** | **1.33** | **2.87** | **1.48** | **0.73** | **0.69** | **0.68** | **1.11** | **4.25** | **2.00** |

- **10/10 Round Wins & Byte Verification (loopback):** Radium beat IDM in all 10 paired rounds on throughput, transfer time, merge time, total wall-clock completion time, Peak RAM, and exact CPU-seconds, with **10/10 byte verification** for both apps.
- **Throughput:** **595.06 MB/s** median (**512.30 MB/s** mean) vs IDM's **251.33 MB/s** median (**250.95 MB/s** mean).
- **Completion Time (wall):** **3.64 s** median (**4.68 s** mean) vs IDM's **10.66 s** median (**11.40 s** mean).
- **Merge Time:** **0.21 s** median (**0.19 s** mean) vs IDM's **2.48 s** median (**3.20 s** mean).
- **Peak RAM:** **41.70 MB** median (**41.59 MB** mean) vs IDM's **45.39 MB** median (**45.48 MB** mean).
- **Exact CPU-Seconds (`user + system`):** **6.17 CPU·s** median (**6.25 CPU·s** mean) vs IDM's **11.13 CPU·s** median (**11.50 CPU·s** mean).
- **Connections Opened (max concurrent 8):** **12.50** median (**12.40** mean) vs IDM's **13.50** median (**13.90** mean).
- **Remaining Throughput Instability (4/10 rounds stalled):** Radium's throughput SD (`163.91 MB/s`) and IQR (`293.87 MB/s`) remain higher than IDM's (`5.45` / `3.72 MB/s`) because Rounds 2, 3, 4, and 10 experienced transient `<50 MB/s` stalls (`8–13` ticks). Even on its slowest stalled round (`266.79 MB/s`, `7.78 s` wall), Radium still finished ahead of every IDM round in this test.
- **Simulated WAN & Public HTTPS:** On a **200 Mbps aggregate** simulated WAN (`--rate-limit-mbps 25` **per connection** × 8 conns = `23.84 MiB/s`, 40 ms latency), Radium measured **23.95 MiB/s (100.5%)**. Public HTTPS HTTP 206 **GitHub Releases** (`62,954,096` bytes) **passed** (`18.12 s`, `3.31 MB/s`). Hetzner, OVH, simultaneous public HTTPS downloads, and public HTTPS pause/resume remain **unverified** due to host/network failures in the test environment.

These results apply only to the tested setup and do not claim universal superiority over IDM across all networks or workloads. See [`benchmarks/RESULTS.md`](benchmarks/RESULTS.md) for the full stall breakdown and [`benchmarks/bench_realworld.py`](benchmarks/bench_realworld.py) to run real-world HTTPS (TLS 1.3) benchmarks comparing **8 vs 128 connections**.

<br>

## High-Performance Download Engine

Radium implements an in-process, concurrent segmented HTTP/HTTPS download engine inspired by [Brisk](https://github.com/BrisklyDev/brisk), enhanced with an adaptive hysteresis splitting policy.

```
                      ┌────────────────────────────────────────┐
                      │        Target File (e.g. 500 MB)       │
                      └────────────────────────────────────────┘
                       /             |            |            \
       Worker 0 (0-125MB)   Worker 1 (125-250MB)  Worker 2     Worker 3
       [████████████████]   [████████░░░░░░░░]   [████░░░░]   [██░░░░░░]
                                     │
                      Worker 0 finishes early!
                      Steals remaining 50% from Worker 1:
                      Worker 0: [187.5 - 250 MB] ──► Spawns immediate connection
```

1. **Pre-flight Probe:** Sends a byte-range request to check range support, determine the content length, and extract server-suggested filenames.
2. **Initial Spawning:** Spawns an initial connection. If the server supports byte ranges, additional segment workers scale up to the configured connection limit (**default 8, unlocked up to 128**).
3. **Adaptive Work-Stealing &amp; Fine Tail Splitting:** When a worker finishes its range, it splits the largest remaining block using a **`16 KiB` tail split floor** and adaptive **`64 MiB` max request window** to eliminate late-stage stragglers.
4. **Two-Tier Write Budget &amp; Adaptive `STALL_GAPS`:** `GlobalWriteBudget` holds `32 MiB` steady and dynamically expands up to `256 MiB` (capped at system RAM headroom) during NTFS `FlushFileBuffers` stalls via an RAII scope guard. Each segment tracks `PauseForDiskWait` / `ResumeFromDiskWait` and recovers dead sockets via `max(2000 ms, 4 × longest_gap_ms)` without false-firing on slow disks.
5. **Rejection Rollback &amp; Portable `.radpart.json` Handoff:** Invalid sub-range responses (`200 OK` / `416`) roll back cleanly with zero corruption. Completed ranges can be resumed across folders or PCs from `<file>.part.radpart.json` sidecar manifests.
6. **Atomic Commit:** Download segments write into an isolated `*.part` file using sparse NTFS storage (`FSCTL_SET_SPARSE`). When all segments reach 100%, the file is atomically renamed to its final target path.

See [`docs/REPO_TRUTH.md`](docs/REPO_TRUTH.md) and [`docs/SCOPE_LEDGER.md`](docs/SCOPE_LEDGER.md) for current implementation and verification status.

<br>

## BitTorrent Downloads

Radium includes a dedicated, hardened **libtorrent-rasterbar (`2.1.3`)** BitTorrent engine for local `.torrent` files and magnet links:

- **Full Modern Protocol Stack:** BEP 9 magnet metadata retrieval, BEP 52 v2/hybrid (`btmh`) torrents, uTP transport, MSE/PE protocol encryption (`prefer_rc4=false`), PEX, LSD, UPnP/NAT-PMP port mapping, and IPv6.
- **Security &amp; Engine Hardening:** Enforces `validate_https_trackers`, built-in libtorrent 2.x `ssrf_mitigation`, single connection per IP (`allow_multiple_connections_per_ip=false`), `close_redundant_connections`, `strict_end_game_mode`, and `no_atime_storage` for lower NTFS metadata churn.
- **Swarm Acceleration &amp; Controls:** BEP 19 HTTP WebSeeds (`AddWebSeedsToTask`), deduplicated tracker normalization (`http`/`https`/`udp`), per-torrent share-ratio &amp; seed-time limits (`SeedPolicy`), and an O(log N) PeerGuardian P2P / CIDR IP blocklist.
- **Selective File Trees &amp; Streaming:** Interactive dialog displays the full file hierarchy with selective downloading, sequential preview mode, torrent creation, and watch folders.
- **Embedded WebUI &amp; Torrent APIs:** Zero-dependency, dark-mode, XSS-safe WebUI on port `8463` with pairing-code authentication, live swarm diagnostics (`/api/torrents/swarm`), sequential streaming toggle (`/api/torrents/sequential`), IPFilter range status (`/api/torrents/ipfilter/status`), and RSS feed filtering (`/api/torrents/rss/filter`).
- **Hardened Lightweight Binary:** Compiled with ASLR, HighEntropyVA, DEP, OS-enforced Control Flow Guard (`/guard:cf`), and **Intel CET Hardware Shadow Stack (`/CETCOMPAT`)** in a **16.54 MB** native Win32 executable (0 PE exports, no shipped PDB).
- **Crash Recovery:** Fast-resume data, persistent DHT state, and verified piece bitfields are saved cleanly for instant restart recovery.

See [`docs/REPO_TRUTH.md`](docs/REPO_TRUTH.md) and [`docs/SCOPE_LEDGER.md`](docs/SCOPE_LEDGER.md).

<br>

## Adaptive Stream Pipeline

For media hosted via HLS, DASH, YouTube, or image galleries, Radium combines a **native C++20 stream worker (`N_m3u8DL-RE` compatible)** with supervised `yt-dlp`, `FFmpeg`, and `gallery-dl` execution:

- **Native C++20 HLS/DASH Engine:** Supports `#EXT-X-BYTERANGE` (running offset), `#EXT-X-DISCONTINUITY`, per-segment `#EXT-X-MAP`, **`VodProof` variant-identity resume** (strips ephemeral signing params so rotated signed URLs resume safely), clamped `[1s, 10s]` live HLS cursor, `--skip-unavailable`, and fail-closed `BCrypt` AES-128-CBC decryption.
- **YouTube Resiliency &amp; Smart Ranking:** Auto-discovers `Deno > Node > Bun > QuickJS`, enables `--remote-components ejs:github`, wires local `bgutil` PO-token providers, enforces real URL `expire=` TTLs (60s skew), and ranks formats by HDR/DV, audio language/original preference, and container compatibility (`MP4 → MKV` fallback) with `plain_id` safety guards.
- **Preview Proxy &amp; Clip Slicing:** Token-authenticated loopback `StreamPrefetchHttpServer` with **`.part` disk tailing**, **32 MiB LRU chunk cache**, and `RewriteM3u8PlaylistUris()` live playlist rewriting — plus an ISOBMFF `sidx` v0/v1 byte-range clip slicer for trimmed fMP4 downloads.
- **Post-Processing &amp; Managed Helpers:** Automatic chapters, container metadata, cover thumbnails, audio-only conversion (`mp3`/`m4a`/`opus`/`flac`/`wav`), k-anonymous SHA-256 **SponsorBlock** sweep-line `FFMETADATA1` chapter merging (injection-escaped), and `BCrypt` SHA-256 tool verification with `.old-N` Windows locked-exe atomic replace.
- **Job Object Sandboxing &amp; Zero Credential Leaks:** Out-of-process workers run inside Windows Job Objects (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) with temporary ACL-restricted credential files cleaned up on exit.
- **Image Galleries:** Supervised `gallery-dl` adapter with strict `http`/`https` allowlisting and `--` flag-injection termination.

See [`docs/SCOPE_LEDGER.md`](docs/SCOPE_LEDGER.md) and [`docs/REPO_TRUTH.md`](docs/REPO_TRUTH.md) for current stream pipeline scope.

DRM-protected streams are unsupported; Radium rejects recognized DRM signaling rather than attempting decryption.

<br>

## Browser Integration

Radium includes a clean, lightweight Manifest V3 extension compatible with Google Chrome, Brave, Microsoft Edge, and Mozilla Firefox.

```
┌─────────────────────────────────┐
│ Browser (Chromium / Firefox)    │
│  ├── webRequest Media Sniffing  │
│  └── Content Script Overlay     │
└───────────────┬─────────────────┘
                │ Native Messaging stdio (32-bit length-prefixed JSON)
┌───────────────▼─────────────────┐
│ radium-nmh.exe (Native Host)      │
└───────────────┬─────────────────┘
                │ Named Pipe: \\.\pipe\Radium_IPC_<UserSID>
┌───────────────▼─────────────────┐
│ radium.exe (Desktop Engine)     │
│  ├── Native Win32 / GDI Desktop │
│  ├── In-Process Segment Engine  │
│  └── SQLite 3 State Store (WAL) │
└─────────────────────────────────┘
```

- **Capture-Deadline Fail-Open &amp; Delivery-Uncertainty Semantics:** Holds Chromium `onDeterminingFilename` with an explicit RPC `deadline` so the desktop never opens a late dialog. Distinguishes `deliveryNotSent` (safe retry/fallback) from `deliveryUncertain` (never duplicates a download) with 5s missing-host backoff.
- **Cookie &amp; Privacy Discipline:** Scopes CHIPS `partitionKey.topLevelSite` cookies, passes `storeId`/`incognito` flags, enforces `SameSite=Strict` and account-lock site guards on speculative probes, harvests `Set-Cookie` headers, and preserves `content-type` with fatal UTF-8 POST validation (skips `multipart/*`).
- **Deep Media Detection &amp; Bulk Grabbing:** `MAIN`-world hooks + `Content-Type` manifest-body capture (`mpegurl`/`dash+xml`), `AttributionLedger` (`lockedByMse` ownership), `video.lookup`/`video.poll` in-page quality ladder RPC (private-safe), and `extractAllPageImages()` (walks `<img>`, `srcset`, and open shadow DOMs).
- **Zero Localhost Exposure:** Communicates exclusively via Native Messaging bridged to a per-user ACL-restricted Windows Named Pipe (`\\.\pipe\Radium_IPC_<UserSID>`).
- **Service-Worker Restart Resilience:** Awaits `chrome.storage.session` restore before intercepting downloads and cleans up finished records via `chrome.downloads.onChanged`.

See [`docs/BROWSER_CAPTURE_PARITY.md`](docs/BROWSER_CAPTURE_PARITY.md) and [`docs/FIREFOX_PARITY.md`](docs/FIREFOX_PARITY.md).

<br>

## Under the Hood

```mermaid
flowchart TD
    Ext["Browser Extension<br><i>(Manifest V3)</i>"] -->|stdio| NMH["Native Messaging Host<br><code>radium-nmh.exe</code>"]
    NMH -->|Named Pipe<br><code>Radium_IPC_&lt;SID&gt;</code>| IPC["IPC Server<br><i>(JSON-RPC 2.0)</i>"]

    CLI["Command-Line Interface<br>selected executable modes"] --> Ctrl
    IPC --> Ctrl["Download Controller<br><i>(Core Orchestrator)</i>"]

    Ctrl <--> DB[("SQLite 3 Store<br><i>WAL Mode</i>")]
    Ctrl <--> UI["Desktop View<br><i>(Win32 / GDI)</i>"]
    Ctrl --> Engine["HTTP Segment Engine<br><i>(WinHTTP, concurrent ranges)</i>"]
    Ctrl --> Torrent["libtorrent-rasterbar<br><i>(BEP 52 v2, DHT, PEX, uTP)</i>"]
    Ctrl --> WorkerMgr["Stream Worker Manager<br><i>(Windows Job Object)</i>"]
    Torrent --> Disk

    WorkerMgr --> N_M3U8["N_m3u8DL-RE<br><i>Stream Probing</i>"]
    WorkerMgr --> FFMPEG["FFmpeg<br><i>Muxing & Verification</i>"]

    Engine --> Disk[("Local Storage<br><i>Atomic Commit</i>")]
    WorkerMgr --> Disk
```

### Core Design Principles
- **Native Efficiency:** Compiled with MSVC 19.38+ (`/std:c++20`, `/permissive-`, `/W4`, `/WX`). Unicode everywhere via `std::wstring` at Win32 boundaries and UTF-8 internally.
- **Process Isolation:** Network streaming and FFmpeg muxing are isolated out-of-process inside Windows Job Objects. A crashed stream decoder will never crash the desktop application or corrupt existing downloads.
- **Zero Hallucination State:** Download progress, byte offsets, and active segment partitions are tracked in real-time in SQLite. If power is lost, Radium recovers segment maps upon restart.
- **Single-Instance Win32 IPC:** Launching `radium.exe` while an existing instance is active automatically restores and brings the existing window to the foreground.

See [`docs/ARCHITECTURE_BOUNDARIES.md`](docs/ARCHITECTURE_BOUNDARIES.md) and [`docs/REPO_TRUTH.md`](docs/REPO_TRUTH.md).

<br>

## Building from Source

To compile Radium from source, use **Windows 10 / 11**, **Visual Studio 2022** (Desktop development with C++), and **CMake 3.25 or newer**:

```powershell
git clone --recursive https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
# Requires VCPKG_ROOT pointing to a vcpkg installation (manifest deps in vcpkg.json: libtorrent, curl[http2,ssl])
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

The compiled binaries will be output to `build/radium-x64/Release/`. See [`CMakePresets.json`](CMakePresets.json) and [`docs/REPO_TRUTH.md`](docs/REPO_TRUTH.md#2-build-systems-inventory).

<br>

## Testing and Verification

Radium is backed by automated C++20 unit, core, adversarial, fuzz, and JS browser-extension suites:

| Suite | Verified Result |
| :--- | :--- |
| `radium_unit_tests.exe` (incl. adversarial, parity &amp; Phase 0/1 suites #97–#103) | **103 / 103 suites PASSED** |
| `radium_core_tests.exe` (scheduler, SQLite WAL, layout perf, speculative handoff) | **32 / 32 suites PASSED** |
| `node tests/test_extension_detection.js` | **20 / 20 suites (29 / 29 edge scenarios) PASSED** |
| libFuzzer targets (`.github/workflows/fuzz.yml`) | **14 targets** |
| `scripts/check_wiring.py` dead-code &amp; call-site gate (in CI) | **189 files scanned (blocking in CI; 0 allowlist entries)** |
| `scripts/check_translations.py` translation parity gate (in CI) | **24 locales × 40 keys (0 missing, 0 extra, 0 placeholder mismatches)** |
| `scripts/check_docs_claims.py` documentation claim gate (in CI) | **Verified against `docs/REPO_TRUTH.md` &amp; `benchmarks/RESULTS.md`** |

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

The repository includes C++ regression, browser extension, and integration suites. See the audit and verification docs:
- [Repository truth audit](docs/REPO_TRUTH.md)
- [Scope ledger](docs/SCOPE_LEDGER.md)
- [Documentation index](docs/INDEX.md)
- [Windows release workflow](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## HTTP Server Compatibility

Radium uses segmented downloads only after the server confirms valid `206 Partial Content` range responses. When range support is unavailable, it uses a single connection. If a later range request returns `200 OK` or invalid range data, Radium rejects that response before writing it and returns unstarted work for safe continuation. Resumes use saved progress and remote validators when available; changed resources may need to restart. Support depends on the server and resource.

## Join the Beta

Radium ships with **zero telemetry** — we rely on real-world feedback from beta testers to harden edge cases across ISPs, CDNs, and browsers.

- **Discuss & share benchmarks:** [GitHub Discussions](https://github.com/alve33/Radium-Download-Manager/discussions)
- **File a bug with diagnostics:** In Radium, open **Help → Report Bug with Diagnostics** to generate a redacted diagnostics `.zip` (last 5,000 log lines, sanitized `host_policy.db`, and system specs) and launch a pre-filled [Bug Report](https://github.com/alve33/Radium-Download-Manager/issues/new?template=bug_report.yml).

### What we need tested right now
1. Run the real-world HTTPS (TLS 1.3) benchmark comparing **8 vs 128 connections** on your connection:
   ```powershell
   python benchmarks/bench_realworld.py --rounds 3 --connections 8 128 --md-out realworld_report.md
   ```
2. Report host-specific `tail_policy` straggler splits, `STALL_GAPS` false recoveries, or connection-cap regressions with your CDN/host name and generated diagnostics bundle.

<br>

## Contributing

Bug reports and focused pull requests are welcome. Please read [CONTRIBUTING.md](CONTRIBUTING.md) and follow the repository guidance in [AGENTS.md](AGENTS.md).

<br>

## License and Credits

Radium Download Manager is open-source software licensed under the **Apache License, Version 2.0** ([Apache-2.0](LICENSE)).

### Third-Party Components
Radium uses [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE) (MIT), [FFmpeg](https://ffmpeg.org/) (LGPL), [Microsoft WIL](https://github.com/microsoft/wil) (MIT), [SQLite](https://www.sqlite.org/) (Public Domain), and [nlohmann/json](https://github.com/nlohmann/json) (MIT). See [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) and [`NOTICE`](NOTICE).

<br>

<p align="center">
  <sub>Radium Download Manager · High-performance, native open-source download management for Windows.</sub><br>
  <sub>Built with C++20 and Win32. Licensed under Apache-2.0.</sub>
</p>
