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

## Tecnología BitTorrent moderna y seguridad

Radium incluye un motor **libtorrent-rasterbar (`2.1.3`)** moderno y reforzado:

- **Pila de protocolos moderna:** BEP 9, BEP 52 (v2/híbrido `btmh`), uTP, cifrado MSE/PE sin preferir RC4, DHT, PEX, LSD, UPnP/NAT-PMP e IPv6.
- **Refuerzo del motor:** `validate_https_trackers`, `ssrf_mitigation` integrado, `allow_multiple_connections_per_ip=false`, `close_redundant_connections`, `strict_end_game_mode` y `no_atime_storage`.
- **WebUI integrada y APIs:** Interfaz web oscura sin dependencias en el puerto `8463` con emparejamiento seguro, inspección de enjambre (`/api/torrents/swarm`), modo secuencial (`/api/torrents/sequential`), estado de IPFilter y filtrado RSS (`/api/torrents/rss/filter`).
- **Binario ligero y reforzado:** ASLR, HighEntropyVA, DEP, Control Flow Guard (`/guard:cf`) y **Intel CET Shadow Stack (`/CETCOMPAT`)** en un ejecutable Win32 nativo de **16,54 MB** (0 exportaciones PE, sin PDB).

## Performance Benchmarks

> **550.18 MiB/s mean, 574.62 median vs IDM at 200.39 mean. 10/10 loopback wins, 4/10 rounds had stalls; throughput SD is 95.83 MiB/s (`<50 MiB/s` target unmet).**

Radium (**Candidate 1**: Experiment D + out-of-order `WaitForMultipleObjects` completion reaping) vs **Internet Download Manager (IDM)** across **10 alternating paired rounds** (`http://127.0.0.1:8080/test_2gb.bin`, virtual **2 GiB / 2,147,483,648 bytes**, **8 concurrent connections**, storage/Defender cooldown before each round). Byte verification passed **10/10** for both apps.

| Metric | Radium (mean / median) | IDM (mean / median) | Radium Spread (SD / IQR) | Note |
| :--- | ---: | ---: | ---: | :--- |
| **Throughput (MiB/s)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | Min `349.34` · max `694.23` (SD `<50` unmet) |
| **Completion time (wall, s)** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | Transfer + merge (3.85 s + 0.18 s mean) |
| **Merge time (s)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | Sparse single-file commit vs part merge |
| **Peak RAM (MB)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | Avg RAM: `38.03 MB` vs `40.42 MB` |
| **Exact CPU time (CPU·s)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | `user + system` via `psutil.cpu_times()` |

```mermaid
xychart-beta
    title "Paired 10-Round Loopback Throughput (MiB/s, 8 Connections, 2 GiB Virtual File)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "Throughput (MiB/s)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

<sub><i>Bars: Radium (Candidate 1) · Line: IDM · <code>*</code> indicates Radium rounds with transient <code>&lt;50 MiB/s</code> ticks (R2: 2, R4: 3, R5: 9, R8: 1; 15 total ticks vs 42 in Experiment D). Stall-free rounds (n=6) averaged <code>611.22 MiB/s</code> with <code>46.03 MiB/s</code> SD; bare Win32 unbuffered writes on the same NVMe SSD still showed <code>110.5 MiB/s</code> SD (<code>222.5–378.8 MiB/s</code>). Total HTTP connections opened (max 8 concurrent): Radium <code>11.70</code> mean (<code>9–17</code>) vs IDM <code>13.00</code> mean (<code>10–17</code>).</i></sub>

> **Test Rig & Methodology**
> - **Hardware:** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **OS:** Microsoft Windows 11 Pro Build 26300
> - **Harness:** `benchmarks/bench_server.py` (`--mode raw`, 2 GiB virtual file, 1 MiB reusable buffer) · 250 ms `psutil` sampling · alternating order (`Radium→IDM` odd, `IDM→Radium` even) · cooldown waiting for disk write `< 5 MB/s` and `MsMpEng.exe < 15%`.

- **Simulated WAN (unit-verified):** `--rate-limit-mbps` in `bench_server.py` is **per connection**. At **200 Mbps aggregate** (`25 Mbps × 8 conns = 23.84 MiB/s`, 40 ms latency), Candidate 1 measured **23.87 MiB/s (100.1%)**.
- **Public HTTPS status:** GitHub Releases HTTP 206 (`62,954,096` bytes) **passed** (`rc=0`, `34.80 s`, `1.73 MB/s`, variable external route). Hetzner, OVH, simultaneous public HTTPS downloads, and public HTTPS pause/resume remain **unverified** due to host/network failures in the test environment.
- **Scope:** These results cover only the tested local loopback setup and do not claim universal superiority over IDM across all networks or storage devices. See [`../../benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md) for the **full 15-column per-round table** and stall analysis.
