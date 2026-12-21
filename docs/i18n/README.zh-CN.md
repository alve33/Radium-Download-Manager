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
