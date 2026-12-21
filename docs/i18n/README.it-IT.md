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

## Tecnologia BitTorrent moderna e sicurezza

Radium integra un motore **libtorrent-rasterbar (`2.1.3`)** moderno e rafforzato:

- **Stack di protocolli moderno:** BEP 9, BEP 52 (v2/ibrido `btmh`), uTP, cifratura MSE/PE senza preferire RC4, DHT, PEX, LSD, UPnP/NAT-PMP e IPv6.
- **Sicurezza del motore:** `validate_https_trackers`, `ssrf_mitigation` integrata, `allow_multiple_connections_per_ip=false`, `close_redundant_connections`, `strict_end_game_mode` e `no_atime_storage`.
- **WebUI integrata e API:** Interfaccia web scura senza dipendenze sulla porta `8463` con pairing, dettagli swarm (`/api/torrents/swarm`), modalità sequenziale (`/api/torrents/sequential`), stato IPFilter e filtro RSS (`/api/torrents/rss/filter`).
- **Binario leggero e protetto:** ASLR, HighEntropyVA, DEP, Control Flow Guard (`/guard:cf`) e **Intel CET Shadow Stack (`/CETCOMPAT`)** in un eseguibile Win32 nativo da **16,54 MB** (0 export PE, nessun PDB).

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
