<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Logotipo de Radium Download Manager" width="112" height="112">
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <b>Español</b> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Gestor de descargas nativo en C++20 para Windows 10 / 11</b><br>
  Motor HTTP/HTTPS adaptativo de 128 conexiones · BitTorrent con libtorrent v1/v2 · Canalización HLS/DASH y YouTube · Captura MV3 sin puertos localhost · DoH, escaneo con Windows Defender, transferencia LAN, CLI y servidor MCP integrados.
</p>

## Características principales

- **Velocidad nativa y ligereza:** Sin Electron. Escrito en ISO C++20 / Win32 con un consumo pico de ~18–22 MB de RAM en transferencias de varios GB.
- **Motor HTTP adaptativo de 128 conexiones:** Equipartición inicial, división final de `16 KiB`, toma de cola sin bytes duplicados (`tail_policy.hpp`), carrera acotada por presupuesto, motor de reglas por sitio (`site_rule_engine.hpp`), presupuesto de escritura de dos niveles (`32 MiB → 256 MiB`), pausa `disk_wait` por segmento, recuperación adaptativa `STALL_GAPS`, caché DoH, esquema SQLite v3 (`host_policy`) y transferencia atómica `.radpart.json`.
- **Captura de navegador reforzada (MV3):** Chrome, Brave, Edge y Firefox mediante Windows Named Pipes con ACL (sin puertos localhost), fecha límite fail-open, semántica de incertidumbre de entrega, transferencia CHIPS / incógnito / POST, `AttributionLedger`, captura de `Set-Cookie` y `video.lookup/poll`.
- **Vídeo, streams y BitTorrent:** Worker nativo C++20 HLS/DASH (`VodProof`, `BYTERANGE`, `DISCONTINUITY`, AES-128), recorte `sidx`, SponsorBlock `FFMETADATA1`, ranking HDR/idioma, `gallery-dl`, proxy de vista previa `.part` (`DownloadController::GetPreviewUrl`) y **libtorrent-rasterbar** (BEP 52 v2, uTP, MSE/PE, WebSeeds y listas IP).
- **Seguridad y automatización:** Escaneo con Windows Defender (modo estricto), aislamiento con Job Objects, control remoto (`POST /api/v1/handoff` con verificación de token reforzada), aria2 JSON-RPC, CLI compatible con IDM (`/d /p /f /n /a /s /q`) y clasificador de enlaces (`ClassifyUrlsForGrabber`).

## Pruebas y verificación

| Suite | Resultado |
| :--- | :--- |
| `radium_unit_tests.exe` (incl. suites #97–#103) | **103 / 103 PASSED** |
| `radium_core_tests.exe` | **32 / 32 PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 (28 escenarios) PASSED** |
| Objetivos libFuzzer (`.github/workflows/fuzz.yml`) | **13 objetivos** |
| `scripts/check_wiring.py` | **187 archivos analizados (8 sin cablear)** |

## Descargas y compilación

Las versiones publicadas están en [GitHub Releases](https://github.com/alve33/Radium-Download-Manager/releases/latest). La extensión se carga manualmente desde [`extension/`](../../extension/).

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

## Licencia

[Apache License 2.0](../../LICENSE). Consulte [`README.md`](../../README.md) y [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md).

## Performance Benchmarks (Radium vs IDM)

10 alternating rounds on a local HTTP 206 loopback server (`2 GiB / 2,147,483,648 bytes`, **8 concurrent connections**, zero ISP bottleneck, sampled every 250 ms via `psutil`):

| Round | Radium MB/s | IDM MB/s | Radium Time (s) | IDM Time (s) | Radium Merge (s) | IDM Merge (s) | Radium Peak RAM (MB) | IDM Peak RAM (MB) | Radium Avg CPU % | IDM Avg CPU % |
| :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 385.73 | 236.25 | 5.31 | 8.72 | 1.15 | 2.43 | 37.23 | 42.69 | 133.8 | 101.9 |
| 2 | 151.70 | 266.02 | 13.52 | 7.74 | 1.51 | 2.45 | 37.13 | 42.80 | 62.5 | 101.9 |
| 3 | 171.32 | 269.92 | 12.00 | 7.62 | 0.96 | 3.79 | 37.53 | 43.38 | 72.0 | 92.1 |
| 4 | 152.74 | 273.28 | 13.44 | 7.53 | 2.23 | 10.02 | 37.57 | 44.35 | 62.4 | 61.9 |
| 5 | 284.80 | 266.43 | 7.28 | 7.73 | 1.87 | 3.58 | 37.85 | 45.32 | 91.5 | 92.8 |
| 6 | 158.25 | 273.98 | 12.95 | 7.52 | 0.74 | 3.08 | 37.45 | 46.23 | 69.3 | 96.8 |
| 7 | 150.98 | 276.52 | 13.58 | 7.44 | 0.92 | 9.55 | 37.51 | 47.51 | 57.5 | 61.6 |
| 8 | 315.96 | 271.60 | 6.52 | 7.58 | 1.78 | 9.45 | 37.71 | 48.25 | 94.6 | 63.5 |
| 9 | 254.40 | 265.49 | 8.06 | 7.75 | 1.37 | 4.55 | 37.28 | 49.22 | 101.0 | 86.5 |
| 10 | 179.04 | 252.23 | 11.45 | 8.16 | 1.83 | 8.97 | 38.07 | 44.23 | 68.7 | 69.5 |
| **AVG** | **220.49** | **265.17** | **10.41** | **7.78** | **1.44** | **5.79** | **37.53** | **45.40** | **81.3** | **82.9** |

- **Peak RAM:** **37.53 MB** (Radium) vs **45.40 MB** (IDM) — **−17.3%** (Radium wins 10/10)
- **Merge Time:** **1.44 s** (Radium) vs **5.79 s** (IDM) — **4.02× faster** (Radium wins 10/10)
- **Total Time (Download + Merge):** **11.85 s** (Radium) vs **13.57 s** (IDM)

See [`../../benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md).
