<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Radium Download Manager 徽标" width="112" height="112">
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <b>简体中文</b> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>专为 Windows 10 / 11 打造的原生 C++20 高速下载管理器</b><br>
  128 连接自适应 HTTP/HTTPS 引擎 · libtorrent v1/v2 BitTorrent · 原生 HLS/DASH 与 YouTube 视频管线 · MV3 零 localhost 端口浏览器捕获 · 内置 DoH、Defender 扫描、局域网投递、CLI 与 MCP 服务。
</p>

## 核心特性

- **原生极速与超低内存：** 无 Electron 开销，纯 ISO C++20 / Win32 实现，多 GB 传输峰值内存约 18–22 MB。
- **128 连接自适应 HTTP 引擎：** 预先等分切片、`16 KiB` 尾部拆分、零重复字节尾部接管 (`tail_policy.hpp`)、预算对冲竞速策略、站点规则引擎 (`site_rule_engine.hpp`)、双层写入预算 (`32 MiB → 256 MiB`)、分段级 `disk_wait` 计时、自适应 `STALL_GAPS` 恢复、DoH 缓存、SQLite v3 (`host_policy` 表) 以及原子 `.radpart.json` 保存/加载跨机续传。
- **强化浏览器捕获 (MV3)：** 支持 Chrome / Brave / Edge / Firefox，基于 ACL 保护的 Windows 命名管道通信（不开放 localhost 端口），支持捕获超时回退浏览器、投递不确定性语义、CHIPS / 隐私窗口 / POST 传输、`AttributionLedger`、`Set-Cookie` 提取与 `video.lookup/poll`。
- **视频流与 BitTorrent：** 原生 C++20 HLS/DASH 工作器 (`VodProof` 续传、`BYTERANGE`、`DISCONTINUITY`、AES-128)、`sidx` 切片、SponsorBlock `FFMETADATA1`、HDR/语言排序、`gallery-dl`、`.part` 边下边看代理 (`DownloadController::GetPreviewUrl`)，以及 **libtorrent-rasterbar** (BEP 52 v2、uTP、MSE/PE、WebSeeds、IP 黑名单)。
- **安全与自动化：** 下载后 Windows Defender 扫描（支持严格模式）、Job Object 进程隔离、远程控制 (`POST /api/v1/handoff` 强化令牌校验)、aria2 JSON-RPC、IDM 兼容 CLI 参数 (`/d /p /f /n /a /s /q`)、链接抓取分类器 (`ClassifyUrlsForGrabber`)。

## 测试与验证

| 测试套件 | 结果 |
| :--- | :--- |
| `radium_unit_tests.exe` (含 #97–#103 套件) | **103 / 103 PASSED** |
| `radium_core_tests.exe` | **32 / 32 PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 (28 边界场景) PASSED** |
| libFuzzer 目标 (`.github/workflows/fuzz.yml`) | **13 个目标** |
| `scripts/check_wiring.py` 接线检查 | **扫描 187 个文件 (剩余 8 未接线)** |

## 下载与源码构建

最新版本请访问 [GitHub Releases](https://github.com/alve33/Radium-Download-Manager/releases/latest)。浏览器扩展需从 [`extension/`](../../extension/) 手动加载。

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

## 开源协议

基于 [Apache License 2.0](../../LICENSE) 开源。完整说明请参阅 [`README.md`](../../README.md) 与 [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md)。

## 现代 BitTorrent 技术与安全加固

Radium 内置经过安全加固的现代 **libtorrent-rasterbar (`2.1.3`)** 引擎：

- **现代协议栈：** 支持 BEP 9、BEP 52（v2/混合 `btmh`）、uTP、禁用弱 RC4 偏好的 MSE/PE 加密、DHT、PEX、LSD、UPnP/NAT-PMP 与 IPv6。
- **引擎安全加固：** 启用 `validate_https_trackers`、内置 `ssrf_mitigation`、`allow_multiple_connections_per_ip=false`、`close_redundant_connections`、`strict_end_game_mode` 与 `no_atime_storage`。
- **内置 WebUI 与 API：** 端口 `8463` 的零依赖暗色 WebUI，支持配对认证、Swarm 诊断（`/api/torrents/swarm`）、顺序下载（`/api/torrents/sequential`）、IPFilter 状态与 RSS 过滤（`/api/torrents/rss/filter`）。
- **轻量安全二进制：** 在仅 **16.54 MB** 的原生 Win32 可执行文件中启用 ASLR、HighEntropyVA、DEP、Control Flow Guard（`/guard:cf`）与 **Intel CET 硬件影子栈（`/CETCOMPAT`）**（0 个 PE 导出，不附带 PDB）。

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
