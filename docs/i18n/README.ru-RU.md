<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Логотип Radium Download Manager" width="112" height="112">
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <b>Русский</b> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Нативный менеджер загрузок на C++20 для Windows 10 / 11</b><br>
  Адаптивный HTTP/HTTPS-движок до 128 соединений · BitTorrent на базе libtorrent v1/v2 · Конвейер HLS/DASH и YouTube · Перехват MV3 без localhost-портов · Встроенные DoH, сканирование Defender, передача по LAN, CLI и MCP-сервер.
</p>

## Ключевые возможности

- **Нативная скорость и лёгкость:** Без Electron. Чистый ISO C++20 / Win32, пиковое потребление ОЗУ около 18–22 МБ при многогигабайтных загрузках.
- **Адаптивный HTTP-движок (128 соединений):** Предварительное равномерное разделение, финальное дробление `16 KiB`, перехват хвоста без дублирования байтов (`tail_policy.hpp`), бюджетная политика гонки хвоста, движок правил сайтов (`site_rule_engine.hpp`), двухуровневый буфер записи (`32 MiB → 256 MiB`), пауза `disk_wait` по сегментам, восстановление `STALL_GAPS`, кэш DoH, схема SQLite v3 (`host_policy`) и атомарный перенос `.radpart.json`.
- **Защищённый перехват в браузере (MV3):** Chrome, Brave, Edge и Firefox через Windows Named Pipes с ACL (без открытых портов localhost), дедлайн fail-open, семантика неопределённости доставки, передача CHIPS / инкогнито / POST, `AttributionLedger`, сбор `Set-Cookie` и `video.lookup/poll`.
- **Видео, потоки и BitTorrent:** Нативный C++20 воркер HLS/DASH (`VodProof`, `BYTERANGE`, `DISCONTINUITY`, AES-128), нарезка `sidx`, SponsorBlock `FFMETADATA1`, ранжирование HDR/языка, `gallery-dl`, прокси предпросмотра `.part` (`DownloadController::GetPreviewUrl`) и **libtorrent-rasterbar** (BEP 52 v2, uTP, MSE/PE, WebSeeds, IP-блоклист).
- **Безопасность и автоматизация:** Сканирование Windows Defender (строгий режим), изоляция Job Objects, удалённое управление (`POST /api/v1/handoff` с усиленной проверкой токена), aria2 JSON-RPC, IDM-совместимый CLI (`/d /p /f /n /a /s /q`) и классификатор ссылок (`ClassifyUrlsForGrabber`).

## Тестирование и проверка

| Набор | Результат |
| :--- | :--- |
| `radium_unit_tests.exe` (вкл. наборы #97–#103) | **103 / 103 PASSED** |
| `radium_core_tests.exe` | **32 / 32 PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 (28 граничных сценариев) PASSED** |
| Цели libFuzzer (`.github/workflows/fuzz.yml`) | **13 целей** |
| `scripts/check_wiring.py` | **187 файлов проверено (8 не подключены)** |

## Загрузки и сборка

Актуальные сборки доступны в [GitHub Releases](https://github.com/alve33/Radium-Download-Manager/releases/latest). Расширение загружается вручную из папки [`extension/`](../../extension/).

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

## Лицензия

[Apache License 2.0](../../LICENSE). Подробнее см. [`README.md`](../../README.md) и [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md).

## Современные технологии BitTorrent и безопасность

Radium оснащён современным защищённым движком **libtorrent-rasterbar (`2.1.3`)**:

- **Современный стек протоколов:** BEP 9, BEP 52 (v2/гибридный `btmh`), uTP, шифрование MSE/PE без предпочтения RC4, DHT, PEX, LSD, UPnP/NAT-PMP и IPv6.
- **Усиленная защита движка:** `validate_https_trackers`, встроенная `ssrf_mitigation`, `allow_multiple_connections_per_ip=false`, `close_redundant_connections`, `strict_end_game_mode` и `no_atime_storage`.
- **Встроенный WebUI и API:** Тёмный веб-интерфейс без зависимостей на порту `8463` с сопряжением, диагностикой роя (`/api/torrents/swarm`), последовательным режимом (`/api/torrents/sequential`), статусом IPFilter и фильтрацией RSS (`/api/torrents/rss/filter`).
- **Лёгкий защищённый бинарный файл:** ASLR, HighEntropyVA, DEP, Control Flow Guard (`/guard:cf`) и **Intel CET Shadow Stack (`/CETCOMPAT`)** в нативном Win32-файле размером **16,54 МБ** (0 экспортов PE, без PDB).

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
