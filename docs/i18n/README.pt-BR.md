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

## Tecnologia BitTorrent moderna e segurança

O Radium inclui um motor **libtorrent-rasterbar (`2.1.3`)** moderno e endurecido:

- **Pilha moderna de protocolos:** BEP 9, BEP 52 (v2/híbrido `btmh`), uTP, criptografia MSE/PE sem preferir RC4, DHT, PEX, LSD, UPnP/NAT-PMP e IPv6.
- **Hardening do motor:** `validate_https_trackers`, `ssrf_mitigation` integrado, `allow_multiple_connections_per_ip=false`, `close_redundant_connections`, `strict_end_game_mode` e `no_atime_storage`.
- **WebUI integrada e APIs:** Interface web escura sem dependências na porta `8463` com pareamento, inspeção de swarm (`/api/torrents/swarm`), modo sequencial (`/api/torrents/sequential`), status do IPFilter e filtro RSS (`/api/torrents/rss/filter`).
- **Binário leve e protegido:** ASLR, HighEntropyVA, DEP, Control Flow Guard (`/guard:cf`) e **Intel CET Shadow Stack (`/CETCOMPAT`)** em um executável Win32 nativo de **16,54 MB** (0 exportações PE, sem PDB).

## Performance Benchmarks

> **512.30 MiB/s mean, 595.06 median vs IDM at 250.95 mean. 10/10 loopback wins, 4/10 rounds stalled.**

Radium (**Experiment D** candidate) vs **Internet Download Manager (IDM)** across **10 alternating paired rounds** (`http://127.0.0.1:8080/test_2gb.bin`, virtual **2 GiB / 2,147,483,648 bytes**, **8 concurrent connections**, storage/Defender cooldown before each round). Byte verification passed **10/10** for both apps.

| Metric | Radium (mean / median) | IDM (mean / median) | Radium Spread (SD / IQR) | Note |
| :--- | ---: | ---: | ---: | :--- |
| **Throughput (MiB/s)** | **512.30 / 595.06** | 250.95 / 251.33 | 163.91 / 293.87 | Min `266.79` · max `687.34` (4/10 stalled) |
| **Completion time (wall, s)** | **4.68 / 3.64** | 11.40 / 10.66 | 1.72 / 2.87 | Transfer + merge (4.49 s + 0.19 s mean) |
| **Merge time (s)** | **0.19 / 0.21** | 3.20 / 2.48 | 0.08 / 0.13 | Sparse single-file commit vs part merge |
| **Peak RAM (MB)** | **41.59 / 41.70** | 45.48 / 45.39 | 0.48 / 0.73 | Avg RAM: `37.36 MB` vs `40.81 MB` |
| **Exact CPU time (CPU·s)** | **6.25 / 6.17** | 11.50 / 11.13 | 0.54 / 0.68 | `user + system` via `psutil.cpu_times()` |

```mermaid
xychart-beta
    title "Paired 10-Round Loopback Throughput (MiB/s, 8 Connections, 2 GiB Virtual File)"
    x-axis ["R1", "R2*", "R3*", "R4*", "R5", "R6", "R7", "R8", "R9", "R10*"]
    y-axis "Throughput (MiB/s)" 0 --> 750
    bar [666.25, 266.79, 390.85, 329.16, 642.80, 593.54, 687.34, 596.57, 625.41, 324.25]
    line [237.25, 256.01, 253.28, 250.32, 249.45, 256.85, 250.44, 253.81, 252.23, 249.84]
```

<sub><i>Bars: Radium (Experiment D) · Line: IDM · <code>*</code> indicates Radium rounds with transient <code>&lt;50 MiB/s</code> ticks (R2: 13, R3: 8, R4: 10, R10: 11). Even its slowest stalled round (R2: <code>266.79 MiB/s</code>, <code>7.78 s</code> wall) finished ahead of every IDM round on speed, wall time, Peak RAM, and CPU-s. Total HTTP connections opened (max 8 concurrent): Radium <code>12.40</code> mean (<code>8–18</code>) vs IDM <code>13.90</code> mean (<code>11–17</code>).</i></sub>

> **Test Rig & Methodology**
> - **Hardware:** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **OS:** Microsoft Windows 11 Pro Build 26300
> - **Harness:** `benchmarks/bench_server.py` (`--mode raw`, 2 GiB virtual file, 1 MiB reusable buffer) · 250 ms `psutil` sampling · alternating order (`Radium→IDM` odd, `IDM→Radium` even) · cooldown waiting for disk write `< 5 MB/s` and `MsMpEng.exe < 15%`.

- **Simulated WAN (unit-verified):** `--rate-limit-mbps` in `bench_server.py` is **per connection**. At **200 Mbps aggregate** (`25 Mbps × 8 conns = 23.84 MiB/s`, 40 ms latency), Radium measured **23.95 MiB/s (100.5%)**.
- **Public HTTPS status:** GitHub Releases HTTP 206 (`62,954,096` bytes) **passed** (`18.12 s`, `3.31 MB/s`). Hetzner, OVH, simultaneous public HTTPS downloads, and public HTTPS pause/resume remain **unverified** due to host/network failures in the test environment.
- **Scope:** These results cover only the tested local loopback setup and do not claim universal superiority over IDM across all networks or storage devices. See [`../../benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md) for the **full 15-column per-round table** and stall analysis.
