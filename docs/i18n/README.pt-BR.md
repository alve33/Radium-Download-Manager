<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Logotipo do Radium Download Manager" width="112" height="112">
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <b>Português</b> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Gerenciador de downloads nativo em C++20 para Windows 10 / 11</b><br>
  Motor HTTP/HTTPS adaptativo de 128 conexões · BitTorrent com libtorrent v1/v2 · Pipeline HLS/DASH &amp; YouTube · Captura MV3 sem portas localhost · DoH, verificação Windows Defender, envio LAN, CLI e servidor MCP integrados.
</p>

## Principais recursos

- **Velocidade nativa e leveza:** Sem Electron. Escrito em ISO C++20 / Win32 puro, mantendo ~18–22 MB de pico de RAM em transferências de vários GB.
- **Motor HTTP adaptativo de 128 conexões:** Equipartição inicial, divisão final de `16 KiB`, assunção de cauda sem bytes duplicados (`tail_policy.hpp`), corrida com orçamento limitado, motor de regras por site (`site_rule_engine.hpp`), orçamento de escrita em dois níveis (`32 MiB → 256 MiB`), pausa `disk_wait` por segmento, recuperação adaptativa `STALL_GAPS`, cache DoH, esquema SQLite v3 (`host_policy`) e transferência atômica `.radpart.json`.
- **Captura de navegador reforçada (MV3):** Chrome, Brave, Edge e Firefox via Windows Named Pipes com ACL (zero portas localhost), prazo limite fail-open, semântica de incerteza de entrega, transferência CHIPS / anônima / POST, `AttributionLedger`, captura de `Set-Cookie` e `video.lookup/poll`.
- **Vídeo, streams e BitTorrent:** Worker nativo C++20 HLS/DASH (`VodProof`, `BYTERANGE`, `DISCONTINUITY`, AES-128), corte `sidx`, SponsorBlock `FFMETADATA1`, ranking HDR/idioma, `gallery-dl`, proxy de prévia `.part` (`DownloadController::GetPreviewUrl`) e **libtorrent-rasterbar** (BEP 52 v2, uTP, MSE/PE, WebSeeds e blocklist IP).
- **Segurança e automação:** Verificação com Windows Defender (modo estrito), isolamento via Job Objects, controle remoto (`POST /api/v1/handoff` com validação de token reforçada), aria2 JSON-RPC, CLI compatível com IDM (`/d /p /f /n /a /s /q`) e classificador de links (`ClassifyUrlsForGrabber`).

## Testes e verificação

| Suíte | Resultado |
| :--- | :--- |
| `radium_unit_tests.exe` (incl. suítes #97–#103) | **103 / 103 PASSED** |
| `radium_core_tests.exe` | **32 / 32 PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 (28 cenários) PASSED** |
| Alvos libFuzzer (`.github/workflows/fuzz.yml`) | **13 alvos** |
| `scripts/check_wiring.py` | **187 arquivos verificados (8 não conectados)** |

## Downloads e compilação

Os pacotes estão em [GitHub Releases](https://github.com/alve33/Radium-Download-Manager/releases/latest). A extensão é carregada manualmente a partir de [`extension/`](../../extension/).

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

## Licença

[Apache License 2.0](../../LICENSE). Consulte [`README.md`](../../README.md) e [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md).
