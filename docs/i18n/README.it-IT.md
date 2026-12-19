<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Logo Radium Download Manager" width="112" height="112">
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <b>Italiano</b> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Download manager nativo in C++20 per Windows 10 / 11</b><br>
  Motore HTTP/HTTPS adattivo a 128 connessioni · BitTorrent con libtorrent v1/v2 · Pipeline HLS/DASH e YouTube · Cattura browser MV3 senza porte localhost · DoH, scansione Defender, trasferimento LAN, CLI e server MCP integrati.
</p>

## Funzionalità principali

- **Velocità nativa e leggerezza:** Zero Electron. Scritto interamente in ISO C++20 / Win32 con ~18–22 MB di picco RAM durante trasferimenti multi-GB.
- **Motore HTTP adattivo a 128 connessioni:** Equipartizione iniziale, suddivisione finale da `16 KiB`, subentro finale senza byte duplicati (`tail_policy.hpp`), corsa con budget limitato, motore di regole per sito (`site_rule_engine.hpp`), budget di scrittura a due livelli (`32 MiB → 256 MiB`), pausa `disk_wait` per segmento, recupero adattivo `STALL_GAPS`, cache DoH, schema SQLite v3 (`host_policy`) e handoff atomico `.radpart.json`.
- **Cattura browser rafforzata (MV3):** Chrome, Brave, Edge e Firefox tramite Windows Named Pipes con ACL (nessuna porta localhost), scadenza fail-open, semantica di incertezza consegna, trasferimento CHIPS / incognito / POST, `AttributionLedger`, raccolta `Set-Cookie` e `video.lookup/poll`.
- **Video, stream e BitTorrent:** Worker nativo C++20 HLS/DASH (`VodProof`, `BYTERANGE`, `DISCONTINUITY`, AES-128), slicing `sidx`, SponsorBlock `FFMETADATA1`, ranking HDR/lingua, `gallery-dl`, proxy di anteprima `.part` (`DownloadController::GetPreviewUrl`) e **libtorrent-rasterbar** (BEP 52 v2, uTP, MSE/PE, WebSeeds, blocklist IP).
- **Sicurezza e automazione:** Scansione Windows Defender (modalità strict), isolamento Job Objects, controllo remoto (`POST /api/v1/handoff` con verifica token rafforzata), aria2 JSON-RPC, CLI compatibile con IDM (`/d /p /f /n /a /s /q`) e classificatore di link (`ClassifyUrlsForGrabber`).

## Test e verifica

| Suite | Risultato |
| :--- | :--- |
| `radium_unit_tests.exe` (incl. suite #97–#103) | **103 / 103 PASSED** |
| `radium_core_tests.exe` | **32 / 32 PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 (28 scenari) PASSED** |
| Target libFuzzer (`.github/workflows/fuzz.yml`) | **13 target** |
| `scripts/check_wiring.py` | **187 file analizzati (8 non collegati)** |

## Download e compilazione

I pacchetti sono su [GitHub Releases](https://github.com/alve33/Radium-Download-Manager/releases/latest). L'estensione va caricata manualmente da [`extension/`](../../extension/).

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

## Licenza

[Apache License 2.0](../../LICENSE). Vedi [`README.md`](../../README.md) e [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md).
