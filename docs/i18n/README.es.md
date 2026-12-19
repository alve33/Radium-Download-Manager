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
