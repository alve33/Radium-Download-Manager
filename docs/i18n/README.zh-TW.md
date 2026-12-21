<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Radium Download Manager 標誌" width="112" height="112">
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <b>繁體中文</b> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>專為 Windows 10 / 11 打造的原生 C++20 高速下載管理器</b><br>
  128 連線自適應 HTTP/HTTPS 引擎 · libtorrent v1/v2 BitTorrent · 原生 HLS/DASH 與 YouTube 影片管線 · MV3 零 localhost 連接埠瀏覽器擷取 · 內建 DoH、Defender 掃描、區網傳送、CLI 與 MCP 伺服器。
</p>

## 核心特色

- **原生極速與極低記憶體：** 無 Electron 負擔，純 ISO C++20 / Win32 開發，多 GB 傳輸峰值記憶體約 18–22 MB。
- **128 連線自適應 HTTP 引擎：** 預先等分切片、`16 KiB` 尾部拆分、零重複位元組尾部接管 (`tail_policy.hpp`)、預算對沖競速策略、站點規則引擎 (`site_rule_engine.hpp`)、雙層寫入預算 (`32 MiB → 256 MiB`)、分段級 `disk_wait` 計時、自適應 `STALL_GAPS` 復原、DoH 快取、SQLite v3 (`host_policy` 資料表) 與原子 `.radpart.json` 跨機續傳。
- **強化瀏覽器擷取 (MV3)：** 支援 Chrome / Brave / Edge / Firefox，透過 ACL 限制的 Windows 具名管道通訊（無開放 localhost 連接埠），支援擷取期限回退、投遞不確定性語意、CHIPS / 無痕模式 / POST 傳輸、`AttributionLedger`、`Set-Cookie` 收集與 `video.lookup/poll`。
- **影片串流與 BitTorrent：** 原生 C++20 HLS/DASH 工作器 (`VodProof` 續傳、`BYTERANGE`、`DISCONTINUITY`、AES-128)、`sidx` 片段擷取、SponsorBlock `FFMETADATA1`、HDR/語言排序、`gallery-dl`、`.part` 預覽代理 (`DownloadController::GetPreviewUrl`)，以及 **libtorrent-rasterbar** (BEP 52 v2、uTP、MSE/PE、WebSeeds、IP 封鎖清單)。
- **安全與自動化：** 下載後 Windows Defender 掃描（支援嚴格模式）、Job Object 隔離、遠端控制 (`POST /api/v1/handoff` 權杖驗證強化)、aria2 JSON-RPC、IDM 相容 CLI 參數 (`/d /p /f /n /a /s /q`)、連結擷取分類器 (`ClassifyUrlsForGrabber`)。

## 測試與驗證

| 測試套件 | 結果 |
| :--- | :--- |
| `radium_unit_tests.exe` (含 #97–#103 套件) | **103 / 103 PASSED** |
| `radium_core_tests.exe` | **32 / 32 PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 (28 邊界情境) PASSED** |
| libFuzzer 目標 (`.github/workflows/fuzz.yml`) | **13 個目標** |
| `scripts/check_wiring.py` 接線檢查 | **掃描 187 個檔案 (剩餘 8 未接線)** |

## 下載與原始碼建置

最新版本請至 [GitHub Releases](https://github.com/alve33/Radium-Download-Manager/releases/latest) 下載。瀏覽器擴充功能需從 [`extension/`](../../extension/) 手動載入。

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

## 授權條款

採用 [Apache License 2.0](../../LICENSE)。完整文件請參閱 [`README.md`](../../README.md) 與 [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md)。

## 現代 BitTorrent 技術與安全強化

Radium 內建經過安全強化的現代 **libtorrent-rasterbar (`2.1.3`)** 引擎：

- **現代協定堆疊：** 支援 BEP 9、BEP 52（v2/混合 `btmh`）、uTP、停用弱 RC4 偏好的 MSE/PE 加密、DHT、PEX、LSD、UPnP/NAT-PMP 與 IPv6。
- **引擎安全強化：** 啟用 `validate_https_trackers`、內建 `ssrf_mitigation`、`allow_multiple_connections_per_ip=false`、`close_redundant_connections`、`strict_end_game_mode` 與 `no_atime_storage`。
- **內建 WebUI 與 API：** 連接埠 `8463` 的零相依性深色 WebUI，支援配對驗證、Swarm 診斷（`/api/torrents/swarm`）、循序下載（`/api/torrents/sequential`）、IPFilter 狀態與 RSS 過濾（`/api/torrents/rss/filter`）。
- **輕量安全二進位檔：** 在僅 **16.54 MB** 的原生 Win32 執行檔中啟用 ASLR、HighEntropyVA、DEP、Control Flow Guard（`/guard:cf`）與 **Intel CET 硬體影子堆疊（`/CETCOMPAT`）**（0 個 PE 匯出，不附帶 PDB）。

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
