# Radium Download Manager v2.2.2

Release date: 2026-12-25

## Highlights

- **Automatic DNS-over-HTTPS (DoH) Fallback** across the HTTP engine, stream worker, and `yt-dlp` extraction pipeline for networks where system DNS fails or is sinkholed (`dns.google` / `cloudflare-dns.com`, with verified public-IP filtering and loopback-only DoH `CONNECT` proxy fallback for `yt-dlp`).
- **Complete Localization Across 24 Locales & RTL Fixes** covering main-window labels, sidebar, details panel, and Settings modal header/footer strings, plus improved RTL layout mirroring.
- **Branding & UI Polish** including updated M5 double-chevron icon scaling, fixed Settings dropdown dismiss/reopen behavior, missing dropdown menus, and instant light/dark theme toggling.
- **HTTP/1.1 CDN & Stream Reliability** fixing HTTP/1.1 CDN compatibility, failing explicitly when all HLS variant playlist fetches fail, and avoiding redundant retries on `Unsupported URL:` extraction errors.
- **Windows CI & Build Reliability** fixing `LNK1181: cannot open input file 'optimized.lib'` in `CMakeLists.txt` and passing the vcpkg toolchain file in the native Windows ARM64 release build.

## Release Assets

- **Installers:** `Radium-Setup-x64-2.2.2.exe`, `Radium-Setup-x64-Core-2.2.2.exe`, `Radium-Setup-ARM64-2.2.2.exe`, `Radium-Setup-ARM64-Core-2.2.2.exe`
- **Portable Archives:** `Radium-v2.2.2-Windows-x64-Full.zip`, `Radium-v2.2.2-Windows-x64-Core.zip`, `Radium-v2.2.2-Windows-ARM64-Full.zip`, `Radium-v2.2.2-Windows-ARM64-Core.zip`
- **MSIX Packages:** `Radium-x64-2.2.2.0.msix`, `Radium-ARM64-2.2.2.0.msix`, `Radium-2.2.2.0.msixbundle` (unsigned Store-ready packages)
- **Browser Extension:** `radium-extension.zip` (Manifest V3 for Chrome, Brave, Edge, and Firefox)
- **Checksums & Notices:** `SHA256SUMS.txt`, `LICENSE`, `THIRD_PARTY_NOTICES.md`

See [CHANGELOG.md](https://github.com/alve33/Radium-Download-Manager/blob/v2.2.2/CHANGELOG.md) for full details.
