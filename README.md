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
  Zero Electron bloat. ~18–22 MB peak RAM during multi-GB transfers.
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

## Quick Overview

Radium is a lightweight, high-speed Windows 10 / 11 download manager designed to replace bulky, ad-filled alternatives. It combines high-speed multi-connection file downloads with one-click browser video fetching and stream muxing.

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ Native Speed</h3>
      Zero Electron bloat. Written purely in C++20 with Win32 and Direct2D/GDI. Starts in milliseconds and maintains a minimal memory footprint (18–22 MB RAM peak during multi-gigabyte transfers).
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

The latest published release is **[v2.2.1](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.1)**. These packages are available for Windows 10 and Windows 11:

| Package | Architecture | Format | Description |
| :--- | :---: | :---: | :--- |
| **Radium Installer (Standard)** | x64 | [Setup (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-x64-2.2.1.exe) | Recommended installer for Windows 11 / 10 x64 |
| **Radium Portable Full** | x64 | [ZIP Archive](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-x64-Full.zip) | Portable package bundling N_m3u8DL-RE & FFmpeg stream workers |
| **Radium Portable Core** | x64 | [ZIP Archive](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-x64-Core.zip) | Core package; stream tools must be available separately |
| **Radium Core Installer** | x64 | [Setup (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-x64-Core-2.2.1.exe) | Lightweight installer without bundled stream binaries |
| **Radium Installer (ARM64)** | ARM64 | [Setup (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-ARM64-2.2.1.exe) | Native installer for Windows 10 / 11 on ARM |
| **Radium Portable Full (ARM64)** | ARM64 | [ZIP Archive](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-ARM64-Full.zip) | Portable package with ARM64 stream tools |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.1) | Unsigned Store-ready MSIX packages (requires trusted cert or Store) |
| **Browser Extension** | Cross-browser | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/radium-extension.zip) | Manifest V3 extension for Chrome, Brave, Edge & Firefox |

Cryptographic checksums for published release binaries are available in [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/SHA256SUMS.txt).

> [!IMPORTANT]
> ### 🧩 Browser Extension Setup (Required Manual Step)
> **The browser extension is not bundled inside the installer.** You must download the extension files manually from this GitHub repository and load them into your browser.
>
> 1. **Download the Extension Folder:**
>    - Download or clone the [`extension/`](extension/) directory from this GitHub repository to your computer (e.g. download the repository ZIP via **Code → Download ZIP** and extract the `extension` folder).
> 2. **Install & Run Radium:**
>    - Run the Radium Installer or start Radium so that the Native Messaging Host is registered in your Windows registry.
> 3. **Load into Chromium Browsers (Chrome, Brave, Edge):**
>    - Open your browser's extensions management page: `chrome://extensions`, `brave://extensions`, or `edge://extensions`.
>    - Turn on the **Developer mode** toggle (top right).
>    - Click the **Load unpacked** button (top left).
>    - Select the downloaded **`extension`** folder.
> 4. **Load into Firefox:**
>    - Open `about:debugging#/runtime/this-firefox`.
>    - Click **Load Temporary Add-on...**.
>    - Select the `manifest.firefox.json` file inside the downloaded `extension` folder.
> 5. **If using the Portable version:** Run `scripts\register-native-messaging.ps1` from the portable folder to register the native messaging host before loading the extension.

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
- **Roadmap Note:** Some subsystems added in source (such as full preview-while-downloading UI, gallery download dispatch, SponsorBlock pass-through, link-grabber dialog, theme-preset picker, LAN pairing, and debrid UX) are implemented in the codebase and being wired into the desktop UI in the Phase 0 wiring sprint. TeraBox is not currently supported.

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

Radium is continuously evaluated against **Internet Download Manager (IDM 6.43.15)** and standard CLI tools using byte-exact payloads across both live internet endpoints and controlled local loopbacks.

### Head-to-Head: Radium (v0.3.5 Dev Build) vs Internet Download Manager (500 MB Live Internet)

The latest verified live internet benchmark evaluated both applications downloading an identical **500,000,000 byte** payload (`https://sg-lg.regxa.com/500MB.test`) on a Windows 11 host. Two sequential trials were run with reversed execution order to balance network transit variations.

> [!NOTE]
> **Build Identification:** The tested Radium executable was evaluated during development incorporating the adaptive range splitting policy now standard in **v1.0.0**. The previous baseline release was **v0.3.2**.

Both downloads completed successfully and passed exact cryptographic verification (**SHA-256:** `b16f001a0731c8636f163586c16276b3714b8977242b67ae05fa60b96f685ebc`).

| Trial | Order | Radium Duration | IDM Duration | Completion Time Reduction | Throughput (Radium / IDM) | Peak RAM (Radium / IDM) | Memory Reduction |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **Trial 1** | IDM first, then Radium | **184.75 s** | 221.21 s | **16.48%** (-36.46 s) | **2.71 MB/s** / 2.26 MB/s (+19.91%) | **20.5 MB** / 53.8 MB | **61.90%** |
| **Trial 2** | Radium first, then IDM | **140.09 s** | 173.46 s | **19.24%** (-33.37 s) | **3.57 MB/s** / 2.88 MB/s (+23.96%) | **20.4 MB** / 122.2 MB | **83.31%** |
| **Mean** | Combined across trials | **162.42 s** | 197.34 s | **17.69%** (-34.92 s) | **3.14 MB/s** / 2.57 MB/s (+22.18%) | **20.4 MB** / 88.0 MB | **76.76%** |

<p><b>500 MB Transfer Duration Comparison</b> &nbsp;—&nbsp; <mark><b>(Lower is Better)</b></mark></p>

```
500 MB Transfer Duration Comparison (Lower is Better ▼)
─────────────────────────────────────────────────────────────────────────────
Trial 1 (IDM 1st):
  IDM 6.43.15     ████████████████████████████████████ 221.21 s
  Radium v0.3.5   ████████████████████████████ 184.75 s (-16.48% time)

Trial 2 (Radium 1st):
  IDM 6.43.15     ████████████████████████████ 173.46 s
  Radium v0.3.5   ██████████████████████ 140.09 s (-19.24% time)
─────────────────────────────────────────────────────────────────────────────
Combined Mean:
  IDM 6.43.15     ████████████████████████████████ 197.34 s
  Radium v0.3.5   ██████████████████████████ 162.42 s (17.69% shorter transfer time)
```

#### Measured Factors Influencing Transfer Efficiency:
1. **Adaptive Range Splitting:** The speed-based threshold expression is `clamp(4 × transfer_speed_bps × 0.25 s, 1 MiB, 16 MiB)`. The current scheduler uses the configured minimum split size with a 256 KiB floor while connections ramp up and a 1 MiB floor after concurrency is full. Benchmark records show discarded connection data fell by **57.3%** in Trial 1 (4.76 MB to 2.04 MB) and **42.4%** in Trial 2 (to 2.74 MB).
2. **Immediate Worker Parallelism:** Radium’s initial connection ramp-up dynamically allocates available workers to clean segment boundaries before transitioning to work-stealing mode. All 8 workers remained saturated throughout the transfer.
3. **Low-Overhead Native I/O:** Radium maintains pre-allocated sparse disk files and streaming disk commits via asynchronous WinHTTP I/O, using substantially less RAM (20.4–20.5 MB peak RSS vs IDM's 53.8–122.2 MB peak RSS across the trials). In Trial 2, IDM reached 122.2 MB during active segment assembly, whereas Radium avoided a post-processing assembly pass.

> [!NOTE]
> **Transparent Benchmark Context & Limitations:** Live internet benchmark results reflect real-world network transit to a single Singapore speed-test mirror (`sg-lg.regxa.com`). While network transit throughput varied across the trials (demonstrated by both applications completing faster in Trial 2), Radium achieved a **16.48% to 19.24% shorter completion time** in these specific back-to-back trials. These measurements establish performance under these specific network and server conditions, but do not claim universal superiority across all endpoints. Full raw metrics, trace logs, and verification tools are preserved in [`benchmarks/RESULTS.md`](benchmarks/RESULTS.md).

<details>
<summary><b>View Historical Benchmarks (100 MiB Rate-Limited & 2 GB Large-File)</b></summary>
<br>

#### 1. Historical 100 MiB Alternating Trials (Hetzner Falkenstein Rate-Limited)
Prior to the adaptive scheduler, Radium v0.3.2 and IDM were benchmarked across 10 alternating live trials on a 100 MiB payload (`fsn1-speed.hetzner.com`) under strict server rate-limiting:

| Metric | Radium v0.3.2 (Production Release) | IDM 6.43.15 | Delta / Notes |
| :--- | :---: | :---: | :--- |
| **Configured Concurrency** | 8 connections | 8 connections | Baseline |
| **Median Duration** | 79.44 s | 76.64 s | IDM faster by 2.80 s (3.53%) |
| **Median Throughput** | 1.26 MiB/s (10.56 Mbps) | 1.30 MiB/s (10.95 Mbps) | Parity (< 4% variance) |
| **Data Integrity (SHA-256)** | 5 / 5 (100% exact match) | 5 / 5 (100% exact match) | Exact match |
| **Peak Memory (RSS)** | 18.3 MB | 48.8 MB | Radium uses 62.5% less RAM |
| **Peak CPU Usage** | 15.6% | 56.2% | Radium uses 72.2% less peak CPU |

#### 2. Historical 2 GB Large-File ISO Transfer (AlmaLinux 8.10)
Tested on an authentic 2,140,143,616 byte ISO (`AlmaLinux-8.10-x86_64-minimal.iso`) with 8 configured connections:

| Metric | Radium v0.3.2 (Production Release) | IDM 6.43.15 | Delta / Notes |
| :--- | :---: | :---: | :--- |
| **Median Duration** | 596.20 s | 580.50 s | IDM faster by 15.70 s (2.70%) |
| **Median Throughput** | 3.60 MiB/s (3.78 MB/s) | 3.68 MiB/s (3.86 MB/s) | IDM +2.2% throughput |
| **Data Integrity (SHA-256)** | 2 / 2 (100% exact match) | 2 / 2 (100% exact match) | Exact match (`e524329700...`) |
| **Peak Memory (RSS)** | ~42–45 MB | ~58–61 MB | Radium uses ~26% less RAM |
| **Peak CPU Usage** | ~3.8–4.1% | ~5.2–5.8% | Radium uses ~27% less CPU |

See [`benchmarks/RESULTS.md`](benchmarks/RESULTS.md) for full trial records.
</details>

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

See [`docs/DOWNLOAD_ENGINE_DESIGN.md`](docs/DOWNLOAD_ENGINE_DESIGN.md) for full algorithmic details.

<br>

## BitTorrent Downloads

Radium includes a dedicated **libtorrent-rasterbar** BitTorrent engine for local `.torrent` files and magnet links:

- **Full Modern Protocol Stack:** BEP 9 magnet metadata retrieval, BEP 52 v2/hybrid torrents, uTP transport, MSE/PE protocol encryption, PEX, LSD, UPnP/NAT-PMP port mapping, and IPv6.
- **Swarm Acceleration &amp; Controls:** BEP 19 HTTP WebSeeds (`AddWebSeedsToTask`), deduplicated tracker normalization (`http`/`https`/`udp`), per-torrent share-ratio &amp; seed-time limits (`SeedPolicy`), and an O(log N) PeerGuardian P2P / CIDR IP blocklist.
- **Selective File Trees &amp; Streaming:** Interactive dialog displays the full file hierarchy with selective downloading, sequential preview mode, torrent creation, and watch folders.
- **Crash Recovery:** Fast-resume data, persistent DHT state, and verified piece bitfields are saved cleanly for instant restart recovery.

See [`docs/FEATURE_MATRIX.md`](docs/FEATURE_MATRIX.md) and [`docs/TEST_MATRIX.md`](docs/TEST_MATRIX.md).

<br>

## Adaptive Stream Pipeline

For media hosted via HLS, DASH, YouTube, or image galleries, Radium combines a **native C++20 stream worker (`N_m3u8DL-RE` compatible)** with supervised `yt-dlp`, `FFmpeg`, and `gallery-dl` execution:

- **Native C++20 HLS/DASH Engine:** Supports `#EXT-X-BYTERANGE` (running offset), `#EXT-X-DISCONTINUITY`, per-segment `#EXT-X-MAP`, **`VodProof` variant-identity resume** (strips ephemeral signing params so rotated signed URLs resume safely), clamped `[1s, 10s]` live HLS cursor, `--skip-unavailable`, and fail-closed `BCrypt` AES-128-CBC decryption.
- **YouTube Resiliency &amp; Smart Ranking:** Auto-discovers `Deno > Node > Bun > QuickJS`, enables `--remote-components ejs:github`, wires local `bgutil` PO-token providers, enforces real URL `expire=` TTLs (60s skew), and ranks formats by HDR/DV, audio language/original preference, and container compatibility (`MP4 → MKV` fallback) with `plain_id` safety guards.
- **Preview Proxy &amp; Clip Slicing:** Token-authenticated loopback `StreamPrefetchHttpServer` with **`.part` disk tailing**, **32 MiB LRU chunk cache**, and `RewriteM3u8PlaylistUris()` live playlist rewriting — plus an ISOBMFF `sidx` v0/v1 byte-range clip slicer for trimmed fMP4 downloads.
- **Post-Processing &amp; Managed Helpers:** Automatic chapters, container metadata, cover thumbnails, audio-only conversion (`mp3`/`m4a`/`opus`/`flac`/`wav`), k-anonymous SHA-256 **SponsorBlock** sweep-line `FFMETADATA1` chapter merging (injection-escaped), and `BCrypt` SHA-256 tool verification with `.old-N` Windows locked-exe atomic replace.
- **Job Object Sandboxing &amp; Zero Credential Leaks:** Out-of-process workers run inside Windows Job Objects (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) with temporary ACL-restricted credential files cleaned up on exit.
- **Image Galleries:** Supervised `gallery-dl` adapter with strict `http`/`https` allowlisting and `--` flag-injection termination.

See [`docs/STREAM_DOWNLOAD_PIPELINE.md`](docs/STREAM_DOWNLOAD_PIPELINE.md) for the complete pipeline specification.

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

See [`docs/BROWSER_EXTENSION.md`](docs/BROWSER_EXTENSION.md) and [`docs/NATIVE_MESSAGING_AND_IPC.md`](docs/NATIVE_MESSAGING_AND_IPC.md).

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

See [`docs/SYSTEM_ARCHITECTURE.md`](docs/SYSTEM_ARCHITECTURE.md) and [`docs/DATA_MODEL_AND_STORAGE.md`](docs/DATA_MODEL_AND_STORAGE.md).

<br>

## Building from Source

To compile Radium from source, use **Windows 10 / 11**, **Visual Studio 2022** (Desktop development with C++), and **CMake 3.25 or newer**:

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

The compiled binaries will be output to `build/win-x64/Release/`. See [`docs/DEVELOPMENT_SETUP.md`](docs/DEVELOPMENT_SETUP.md) and [`docs/WINDOWS_BUILD_AND_PACKAGING.md`](docs/WINDOWS_BUILD_AND_PACKAGING.md).

<br>

## Testing and Verification

Radium is backed by automated C++20 unit, core, adversarial, fuzz, and JS browser-extension suites:

| Suite | Verified Result |
| :--- | :--- |
| `radium_unit_tests.exe` (incl. adversarial, parity &amp; Phase 0/1 suites #97–#103) | **103 / 103 suites PASSED** |
| `radium_core_tests.exe` (scheduler, SQLite WAL, layout perf, speculative handoff) | **32 / 32 suites PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 suites (28 / 28 edge scenarios) PASSED** |
| libFuzzer targets (`.github/workflows/fuzz.yml`) | **13 targets** |
| `scripts/check_wiring.py` dead-code &amp; call-site gate (in CI) | **189 files scanned (report-only)** |

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

The repository includes C++ regression, browser extension, and integration suites. See the test matrix for coverage and recorded verification:
- [Feature matrix](docs/FEATURE_MATRIX.md)
- [Test matrix](docs/TEST_MATRIX.md)
- [Windows release workflow](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## HTTP Server Compatibility

Radium uses segmented downloads only after the server confirms valid `206 Partial Content` range responses. When range support is unavailable, it uses a single connection. If a later range request returns `200 OK` or invalid range data, Radium rejects that response before writing it and returns unstarted work for safe continuation. Resumes use saved progress and remote validators when available; changed resources may need to restart. Support depends on the server and resource.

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
