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

## Moderne BitTorrent-Technologie & Sicherheit

Radium integriert eine moderne, gehärtete **libtorrent-rasterbar (`2.1.3`)**-Engine:

- **Moderner Protokoll-Stack:** BEP 9, BEP 52 (v2/Hybrid `btmh`), uTP, MSE/PE ohne bevorzugtes RC4, DHT, PEX, LSD, UPnP/NAT-PMP und IPv6.
- **Engine-Härtung:** Striktes `validate_https_trackers`, integrierte `ssrf_mitigation`, `allow_multiple_connections_per_ip=false`, `close_redundant_connections`, `strict_end_game_mode` und `no_atime_storage`.
- **Eingebettete WebUI & APIs:** Abhängigkeitsfreie Dark-Mode-WebUI auf Port `8463` mit Pairing-Auth, Swarm-Inspektor (`/api/torrents/swarm`), Sequential-Modus (`/api/torrents/sequential`), IPFilter-Status und RSS-Filterung (`/api/torrents/rss/filter`).
- **Gehärtetes Leichtgewichts-Binary:** ASLR, HighEntropyVA, DEP, Control Flow Guard (`/guard:cf`) und **Intel CET Shadow Stack (`/CETCOMPAT`)** in einer **16,54 MB** großen nativen Win32-EXE (0 PE-Exporte, keine PDB-Datei).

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
