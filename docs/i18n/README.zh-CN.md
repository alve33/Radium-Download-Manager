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
