<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Radium Download Manager Logo" width="112" height="112">
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <b>Deutsch</b> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Nativer C++20-Download-Manager für Windows 10 / 11</b><br>
  Adaptives HTTP/HTTPS-Modul mit 128 Verbindungen · libtorrent v1/v2 BitTorrent · Native HLS/DASH- &amp; YouTube-Pipeline · MV3-Browser-Erfassung ohne Localhost-Ports · Integriertes DoH, Defender-Scan, LAN-Übergabe, CLI &amp; MCP-Server.
</p>

## Hauptfunktionen

- **Native Geschwindigkeit & geringer Verbrauch:** Kein Electron. Reines ISO C++20 / Win32 mit ca. 18–22 MB Spitzen-RAM bei Multi-GB-Transfers.
- **Adaptiver 128-Verbindungen-HTTP-Engine:** Vorab-Gleichpartitionierung, `16 KiB` Tail-Splitting, duplikatfreie Tail-Übernahme (`tail_policy.hpp`), budgetierte Hedged-Race-Richtlinie, Seitenregel-Engine (`site_rule_engine.hpp`), zweistufiges Schreibbudget (`32 MiB → 256 MiB`), `disk_wait`-Pause pro Segment, adaptive `STALL_GAPS`-Wiederherstellung, DoH-Cache, SQLite-Schema v3 (`host_policy`) und atomarer `.radpart.json`-Transfer.
- **Gehärtete Browser-Erfassung (MV3):** Chrome, Brave, Edge und Firefox über ACL-geschützte Windows Named Pipes (keine Localhost-Ports), Fail-Open-Frist, Lieferunsicherheits-Semantik, CHIPS / Inkognito / POST-Weitergabe, `AttributionLedger`, `Set-Cookie`-Erfassung und `video.lookup/poll`.
- **Video, Streams & BitTorrent:** Nativer C++20 HLS/DASH-Worker (`VodProof`, `BYTERANGE`, `DISCONTINUITY`, AES-128), `sidx`-Slicing, SponsorBlock `FFMETADATA1`, HDR-/Sprach-Ranking, `gallery-dl`, `.part`-Vorschau-Proxy (`DownloadController::GetPreviewUrl`) sowie **libtorrent-rasterbar** (BEP 52 v2, uTP, MSE/PE, WebSeeds, IP-Blockliste).
- **Sicherheit & Automatisierung:** Windows-Defender-Scan (Strict-Modus), Job-Object-Isolation, Fernsteuerung (`POST /api/v1/handoff` mit verschärfter Token-Prüfung), aria2 JSON-RPC, IDM-kompatible CLI-Schalter (`/d /p /f /n /a /s /q`) und Link-Grabber (`ClassifyUrlsForGrabber`).

## Tests und Verifizierung

| Suite | Ergebnis |
| :--- | :--- |
| `radium_unit_tests.exe` (inkl. Suiten #97–#103) | **103 / 103 PASSED** |
| `radium_core_tests.exe` | **32 / 32 PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 (28 Grenzfälle) PASSED** |
| libFuzzer-Ziele (`.github/workflows/fuzz.yml`) | **13 Ziele** |
| `scripts/check_wiring.py` | **187 Dateien geprüft (8 unverdrahtet)** |

## Downloads und Build

Releases finden Sie unter [GitHub Releases](https://github.com/alve33/Radium-Download-Manager/releases/latest). Die Browser-Erweiterung wird manuell aus [`extension/`](../../extension/) geladen.

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

## Lizenz

[Apache License 2.0](../../LICENSE). Siehe [`README.md`](../../README.md) und [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md).
