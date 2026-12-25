<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Radium Download Manager 官方图标" width="128" height="128">
</p>

<p align="center">
  <picture>
    <img alt="Radium Download Manager" src="https://img.shields.io/badge/RADIUM-DOWNLOAD%20MANAGER-e03131?style=for-the-badge&logo=windows11&logoColor=white" height="42">
  </picture>
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <b>简体中文</b> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>专为超越传统臃肿下载工具而打造的 Windows 10 / 11 原生 C++20 下载管理器。</b><br>
  128 线程自适应 HTTP/HTTPS 引擎 · libtorrent v1/v2 BitTorrent · 原生 HLS/DASH 与 YouTube 视频管线 · 零 localhost 端口的 MV3 浏览器接管 · 内置 DoH、Defender 扫描、局域网接力、CLI 与 MCP 服务。<br>
  告别 Electron 内存冗余。平均峰值内存仅 <b>41.78 MB</b> / 中位下载速率 <b>574.62 MiB/s</b>（10 轮 8 连接 NTFS 刷盘回环基准测试；SD <code>95.83 MiB/s</code>，未达到 <code>&lt;50 MiB/s</code> 目标；详见<a href="#performance-benchmarks">完整数据</a>）。<sub><i>独立引擎基准测试（128 连接、无磁盘刷盘）：峰值内存 57.21 MB，速率 387.59 MB/s。</i></sub>
</p>

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="最新版本" src="https://img.shields.io/github/v/release/alve33/Radium-Download-Manager?style=flat-square"></a>
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="下载 Windows 版" src="https://img.shields.io/badge/Download-Windows%20x64%20(v2.2.2)-0078D4?style=flat-square&logo=windows11"></a>
  <img alt="语言：C++20" src="https://img.shields.io/badge/Language-ISO%20C%2B%2B20-00599C?style=flat-square&logo=c%2B%2B">
  <img alt="界面：原生 Win32" src="https://img.shields.io/badge/UI-Native%20Win32-22c55e?style=flat-square">
  <img alt="扩展：Manifest V3" src="https://img.shields.io/badge/Extension-Manifest%20V3-eab308?style=flat-square&logo=googlechrome">
  <img alt="许可证：Apache-2.0" src="https://img.shields.io/badge/License-Apache--2.0-blue.svg?style=flat-square">
  <a href="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml"><img alt="Windows 发布构建" src="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#quick-overview"><b>快速概览</b></a> ·
  <a href="#downloads--installation"><b>下载安装</b></a> ·
  <a href="#key-features"><b>核心特性</b></a> ·
  <a href="#light-and-dark-themes"><b>明暗主题</b></a> ·
  <a href="#multilingual-interface"><b>多语言界面</b></a> ·
  <a href="#performance-benchmarks"><b>与 IDM 性能对比</b></a> ·
  <a href="#high-performance-download-engine"><b>下载引擎</b></a> ·
  <a href="#bittorrent-downloads"><b>BitTorrent</b></a> ·
  <a href="#adaptive-stream-pipeline"><b>流媒体管线</b></a> ·
  <a href="#browser-integration"><b>浏览器接管</b></a> ·
  <a href="#under-the-hood"><b>底层架构</b></a> ·
  <a href="#testing-and-verification"><b>测试验证</b></a> ·
  <a href="#license-and-credits"><b>许可与致谢</b></a>
</p>

<br>

<p align="center">
  <img src="../../docs/images/readme/radium-main-window.png" alt="Radium Download Manager 主窗口，展示活跃分段下载、实时传输速率与分类筛选器" width="100%">
  <br>
  <sub>Radium 主应用窗口：Deep Charcoal 深色主题、实时分段进度条、速率与体积遥测以及分类筛选栏。</sub>
</p>

<br>

## 功能状态与范围总览

以下所有说明均直接对应 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) 与 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md)（由 `scripts/check_docs_claims.py` 在 CI 中强制校验）。

- **已发布的核心引擎功能：** 128 连接 HTTP/HTTPS 引擎（`16 KiB` 尾部细分、两级 NTFS 写入预算、便携 `.radpart.json` 断点续传）、DoH（RFC 8484）、Windows Defender 扫描（`MpCmdRun.exe`）、独立命令行工具（`radium-cli.exe`）、选择性 ZIP 解压及外部解压工具集成、任务计划与双令牌桶限速器、10 套 WCAG-AA 主题，以及 24 种离线界面语言。
- **已发布的浏览器接管功能：** Chromium MV3 扩展（Chrome、Brave、Edge），通过受 ACL 限制的 Windows 命名管道通信（`radium-nmh.exe`，零 localhost 监听端口）。*（Firefox 临时附加组件已通过 `manifest.firefox.json` 接入，详见 [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md)。）*
- **已发布的 BT 种子功能：** 基于 `libtorrent-rasterbar` 2.1.3 的 BitTorrent v1 与 v2/混合（`btmh` / BEP 52）支持，涵盖 BEP 9 磁力链接、BEP 19 WebSeeds、uTP、MSE/PE、PEX/LSD、分享率/做种时长限制及 IP 黑名单。
- **已发布的流媒体功能：** 原生 C++20 HLS/DASH 工作器（支持 `BYTERANGE`、`DISCONTINUITY`、`VodProof` 续传、受限直播游标与故障关闭式 AES-128 解密）。
- **路线图功能（规划中 / 尚未正式启用）：** 对冲竞速（策略已在 `tail_policy.hpp` 中通过测试，生产环境暂未开启）、完整分站点规则 UI 编辑器（后端请求头过滤已实现于 `site_rule_engine.hpp`）、`GalleryDownloader` 生产调度，以及 aria2 WebSocket 推送通知。
- **集成的第三方子系统：** `libtorrent-rasterbar`、`yt-dlp`、`FFmpeg`、`gallery-dl` 与 `N_m3u8DL-RE`（详见 [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) 和 [`NOTICE`](../../NOTICE)）。
- **不支持的功能：** DRM 破解/解密、TeraBox、遥测与云账号，以及 aria2 的 `addTorrent`/`addMetalink`/`shutdown`/`forceShutdown`/`changePosition`/`changeUri`。

> 局域网接力、MCP 服务器（`--mcp`）、aria2 RPC、远程 Web UI、Torrent WebUI、预览代理/菜单接线、MEGA 引擎、Debrid 集成、链接嗅探器及整站抓取器等能力均已在代码库中**完成接线（wired）**，目前正接受更大范围的实战验证（详见 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md#2-wired-but-not-fully-proven)）。

<br>

<a id="quick-overview"></a>
## 快速概览

Radium 是一款轻量、高速的 Windows 10 / 11 下载管理器，旨在替代臃肿且充斥广告的传统软件。它将高并发多连接文件下载与浏览器一键视频抓取、流媒体混流融为一体。

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ 原生极速</h3>
      无 Electron 冗余开销。纯 C++20 搭配 Win32 与 Direct2D/GDI 编写，毫秒级启动，内存占用始终保持低位可控（10 轮 8 连接 NTFS 刷盘回环传输的中位峰值内存为 41.97 MB；128 连接无刷盘独立引擎基准测试为 57.21 MB）。详见 <a href="../../benchmarks/RESULTS.md">benchmarks/RESULTS.md</a>。
    </td>
    <td width="25%" valign="top">
      <h3>🔀 128 并发自适应引擎</h3>
      支持 1 至 128 连接动态扩展，具备初始均分、<code>16 KiB</code> 尾部切分、零重复尾部接管（<code>tail_policy.hpp</code>；对冲竞速策略已测通，生产暂未启用）、敏感请求头过滤（<code>site_rule_engine.hpp</code>；完整分站点规则 UI 规划中）、NTFS 刷盘期间两级写入预算（<code>32 MiB → 256 MiB</code>）、分段级 <code>disk_wait</code> 暂停、自适应 <code>STALL_GAPS</code> 死连接恢复、DoH 缓存、持久化 SQLite <code>host_policy</code> 主机并发上限（重启保留、7 天衰减），以及脱敏持久化 <code>.radpart.json</code> 存取交接。
    </td>
    <td width="25%" valign="top">
      <h3>🌐 加固型浏览器接管</h3>
      面向 Chrome、Brave、Edge 与 Firefox 的 MV3 扩展，经由受 ACL 保护的 Windows 命名管道通信（不开放任何 localhost 端口）。支持捕获超时安全放行、投递不确定性语义、CHIPS/无痕/POST 请求透传、<code>AttributionLedger</code>、<code>Set-Cookie</code> 采集、<code>video.lookup/poll</code> 以及页面图片批量提取。
    </td>
    <td width="25%" valign="top">
      <h3>🎬 专业视频与 BitTorrent</h3>
      原生 C++20 HLS/DASH 工作器（<code>VodProof</code> 续传、<code>BYTERANGE</code>、<code>DISCONTINUITY</code>、受限直播游标、故障关闭式 AES-128）、<code>sidx</code> 字节范围片段裁剪、SponsorBlock <code>FFMETADATA1</code>、HDR/音轨语言智能排序、<code>gallery-dl</code>、<code>.part</code> 边下边播预览代理，并内置 <b>libtorrent-rasterbar</b>（BEP 52 v2、uTP、MSE/PE、WebSeeds、IP 黑名单）。
    </td>
  </tr>
</table>

<br>

<a id="downloads--installation"></a>
## 下载与安装

最新公开发布版本为 **[v2.2.2](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2)**。

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-2.2.2.exe">
    <img alt="下载 Windows 10/11 (x64) 安装包" src="https://img.shields.io/badge/Download%20for%20Windows%2010%2F11%20(x64)-v2.2.2%20Standard%20Installer-0078D4?style=for-the-badge&logo=windows11&logoColor=white" height="46">
  </a>
</p>

<p align="center">
  <sub>Windows 10 / 11 x64 推荐安装程序 — 完整内置 Radium 主程序、流媒体工具（N_m3u8DL-RE 与 FFmpeg）、Native Messaging Host 及 MV3 浏览器扩展资源。</sub>
</p>

<details>
<summary><b>高级 / 便携安装包</b>（ARM64、便携 ZIP、精简核心版、MSIX、校验和）</summary>

| 安装包 | 架构 | 格式 | 说明 |
| :--- | :---: | :---: | :--- |
| **Radium Portable Full** | x64 | [ZIP 压缩包](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Full.zip) | 绿色便携完整版，内置 N_m3u8DL-RE 与 FFmpeg 流媒体组件 |
| **Radium Portable Core** | x64 | [ZIP 压缩包](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Core.zip) | 精简便携核心版；流媒体工具需自行配置 |
| **Radium Core Installer** | x64 | [安装程序 (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-Core-2.2.2.exe) | 轻量安装程序，不捆绑流媒体二进制文件 |
| **Radium Installer (ARM64)** | ARM64 | [安装程序 (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-ARM64-2.2.2.exe) | Windows 10 / 11 ARM64 原生安装程序 |
| **Radium Portable Full (ARM64)** | ARM64 | [ZIP 压缩包](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-ARM64-Full.zip) | 内置 ARM64 流媒体组件的绿色便携版 |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2) | 未签名的应用商店格式 MSIX 包（需受信任证书或通过商店分发） |
| **Browser Extension (Manual ZIP)** | 跨浏览器 | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/radium-extension.zip) | 适用于 Chrome、Brave、Edge 与 Firefox 的独立 Manifest V3 扩展包 |

所有已发布二进制文件的加密校验和均提供在 [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/SHA256SUMS.txt) 中。

</details>

> [!NOTE]
> ### 🧩 浏览器扩展注册说明
> Windows 安装程序会自动将 MV3 扩展文件部署到 `%LOCALAPPDATA%\Radium\extension\`，注册 Native Messaging Host 清单（`com.radium.nmh.json` 以及 Chrome、Edge、Brave、Firefox 各自的别名），并写入 Chromium 外部扩展注册表项（`HKCU\Software\Google\Chrome\Extensions\<ID>` 及 Edge/Brave 对应路径）。
>
> **便携版用户：** 请在便携版目录中运行一次 `scripts\register-native-messaging.ps1`，以完成 Native Messaging Host 注册。
>
> *浏览器策略提示：* Windows 上较新版本的 Chrome/Edge 默认限制通过注册表加载非应用商店/非企业策略分发的未打包外部扩展。如果重启浏览器后扩展未自动启用，请在 `chrome://extensions` 中开启 **开发者模式** → **加载已解压的扩展程序**，手动选择 `%LOCALAPPDATA%\Radium\extension\` 即可（Firefox 请打开 `about:debugging#/runtime/this-firefox` 并加载 `manifest.firefox.json`）。

<br>

<a id="key-features"></a>
## 核心特性

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-new-download-dialog.png" alt="Radium 新建下载对话框，展示文件元数据预检、分类识别与磁盘剩余空间核算" width="100%">
      <br>
      <sub>即时新建下载弹窗：支持预检探测、目录选择与磁盘剩余空间保护。</sub>
      <h3>智能接管与下载前预检</h3>
      无论来自浏览器扩展、剪贴板链接监控还是手动输入，Radium 都会在分配带宽前先完成请求校验。
      <br><br>
      <b>主要能力：</b>
      <ul>
        <li>预检响应头探测（<code>HEAD</code> / <code>Range</code>）与 RFC 5987 / 6266 文件名解码</li>
        <li>实时计算目标分区剩余空间，并执行安全磁盘预分配</li>
        <li>动态流媒体清晰度选择（最佳画质、仅视频、仅音频）</li>
        <li>路径穿越防御（自动剥离 <code>..</code> 及 NTFS 备用数据流 <code>:</code>）</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-add-torrent-dialog.png" alt="Radium 添加种子对话框，展示可选文件树、体积核查与分块校验选项" width="100%">
      <br>
      <sub>原生添加种子对话框：支持按文件树勾选下载、元数据检查与磁盘空间预估。</sub>
      <h3>libtorrent-rasterbar BitTorrent（v1 与 v2/混合）</h3>
      直接拖入 `.torrent` 文件或粘贴磁力链接，Radium 会自动解析元数据并呈现完整文件树，支持精细勾选单个文件与现代化的节点集群控制。
      <br><br>
      <b>主要能力：</b>
      <ul>
        <li>BEP 9 磁力元数据、BEP 52 v2/混合种子、uTP、MSE/PE 加密、PEX、LSD、UPnP/NAT-PMP 与 IPv6</li>
        <li>BEP 19 HTTP WebSeeds（<code>AddWebSeedsToTask</code>）、Tracker 规范化及持久化 DHT / 快速续传</li>
        <li>单任务分享率与做种时长上限，以及 O(log N) PeerGuardian P2P / CIDR IP 黑名单</li>
        <li>交互式文件树勾选、顺序下载预览模式、种子制作与监控目录</li>
      </ul>
    </td>
  </tr>
  <tr>
    <td colspan="2" valign="top">
      <img src="../../docs/images/readme/radium-settings-dialog.png" alt="Radium 设置中心，展示连接数上限、分类目录规则、代理配置与浏览器集成状态" width="100%">
      <br>
      <sub>全功能设置中心：集中配置并发连接数、分类保存目录、代理策略及浏览器 IPC 连接状态。</sub>
      <h3>深度可定制与原生系统集成</h3>
      全面掌控传输细节：自定义并发连接上限（1–128）、全局限速、按文件类型分目录保存、代理方案（直连、系统代理、手动、PAC）、加密 DNS-over-HTTPS、压缩包密码字典以及浏览器接管规则。
    </td>
  </tr>
</table>

### 核心子系统安全加固

- **加密 DNS 与网络隐私：** 内置符合 RFC 8484 的 JSON DNS-over-HTTPS 解析器（支持 Cloudflare、Google、Quad9 及自定义 HTTPS），具备严格的 `A`/`AAAA` 记录校验、溢出防护以及 512 条上限的 TTL 缓存。
- **链接嗅探、网盘解析与 Debrid：** 多链接剪贴板/HTML 批量嗅探器（自动按主机分组与类型归类），支持 Google Drive 大文件直链绕过规范化、Gofile、MediaFire、Rapidgator、原生 MEGA 引擎、Debrid（Real-Debrid、AllDebrid、Premiumize、TorBox、Mega-Debrid）与 Click'n'Load 2。
- **定时调度与速率控制：** 确定性本地起止时间窗、退避重试、离线时段自动校正、队列完成后动作（`SLEEP` / `SHUTDOWN`），以及横跨 HTTP、FTP 与 BitTorrent 的双令牌桶限速。
- **压缩包处理与下载后自动化：** 选择性 ZIP 预览/解压、在 Windows 作业对象（Job Objects）中受控调用 `7-Zip` / `NanaZip` / `PeaZip` 解压（仅通过 stdin 尝试已保存密码表，快速失败，最多 64 次）、安全就地解压规划，以及调用 Windows 回收站删除（`SHFileOperationW`）。
- **整站抓取器：** 带深度（1–5）与页面数上限的有界广度优先爬虫，支持 HTML/CSS 链接提取、重定向基址传播，并针对内网/回环/组播地址实施严格的 SSRF 防护。
- **病毒查杀与完整性校验：** 下载完成后自动调用 Windows Defender（`MpCmdRun.exe`）扫描（支持严格失败模式 `av_strict_mode`）、`BCrypt` SHA-256 二进制校验，并配备 13 个 libFuzzer 模糊测试目标。
- **远程控制、局域网接力、CLI 与 AI (MCP)：** 带鉴权的远程 Web UI（`Bearer` / 恒定时间 `Radium-Sig`）、局域网跨设备 **发送到设备**（`POST /api/v1/handoff` + UDP `RDM1` 发现信标）、aria2 JSON-RPC、面向 AI 助手的 stdio MCP 服务器，以及兼容 IDM 参数（`/d /p /f /n /a /s /q`）的独立命令行工具 `radium-cli.exe`。
- **失效链接续传与镜像加速：** 下载链接过期后，只需在浏览器中重新触发捕获，Radium 在确认指向同一文件后即可无缝续传原任务；添加额外镜像源前会通过内容抽样核验一致性。
- **原生 MEGA 引擎：** 原生支持 MEGA 文件与文件夹断点续传，无需借助浏览器标签页或第三方客户端。
- **隐私零遥测：** Radium 不含任何遥测、统计分析或账号体系。软件仅与您下载的目标主机、所选 DNS 解析器以及您主动请求的更新/工具服务器通信。
- **路线图说明：** SponsorBlock 透传、链接嗅探对话框、主题预设选择器、局域网配对、Debrid 交互体验及桌面端预览菜单接线（`IDM_CTX_PREVIEW_DOWNLOAD` → `DownloadController::GetPreviewUrl`）已在代码库中完成接线。对冲竞速（策略已测通，生产未开启）、完整分站点规则 UI 与 `GalleryDownloader` 调度目前在 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) 中仍处于规划/部分完成状态。不支持 TeraBox。

<br>

<a id="light-and-dark-themes"></a>
## 明暗主题

Radium 针对 Windows 10 / 11 打造了一流的浅色与深色视觉体系。无论身处明亮的日间办公环境还是暗光桌面，从任务列表表格、进度条到设置弹窗，整个界面都能自然贴合。

<p align="center">
  <img src="../../docs/images/readme/radium-main-window-light.png" alt="Radium Download Manager 主窗口（浅色模式），展现清爽的原生 Win32 浅色风格" width="100%">
  <br>
  <sub><b>浅色模式界面：</b> 明快通透的日间观感，支持自适应对比度、圆角控件与即时主题切换。</sub>
</p>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>☀️ 浅色模式</h3>
      <ul>
        <li><b>视觉基调：</b> 清爽现代的高对比度纯白画布（<code>#FFFFFF</code>），搭配浅中性层级表面（<code>#F5F7F9</code>）与柔和分割线（<code>#E1E8ED</code>）。</li>
        <li><b>主强调色：</b> 雅致天蓝（<code>#168BCB</code>），用于选中态、焦点高亮与活跃进度条。</li>
        <li><b>文字排版：</b> 深炭灰正文（<code>#202124</code>）配石板灰次级元信息（<code>#656B73</code>），达到 WCAG AAA 可读性标准。</li>
        <li><b>Windows 原生适配：</b> 无缝衔接 Windows <code>Explorer</code> 主题控件与轻量半透明玻璃质感。</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <h3>🌙 深色模式</h3>
      <ul>
        <li><b>视觉基调：</b> 深空石板画布（<code>#0F172A</code> / <code>#161618</code>），配合深海蓝灰层级面板（<code>#1E293B</code> / <code>#28282E</code>）。</li>
        <li><b>主强调色：</b> 标志性珊瑚红（<code>#FF4757</code>）延续 Radium 经典视觉识别，辅以星云紫（<code>#8B5CF6</code>）流媒体标签。</li>
        <li><b>文字排版：</b> 柔和米白主文（<code>#F8FAFC</code>）搭配低饱和石板灰辅助标签（<code>#94A3B8</code>），夜间长时间使用依然舒适。</li>
        <li><b>Windows 原生适配：</b> 完整应用 <code>DarkMode_Explorer</code> 控件样式、深色窗口边框与细腻边缘光效。</li>
      </ul>
    </td>
  </tr>
</table>

### 动态主题切换、10 套 WCAG-AA 预设与系统跟随
- **10 套精选内置预设：** `Radium Dark`、`Radium Light`、`Classic Win32`、`High Contrast`、`Metro Blue`、`Fluent Slate`、`Emerald`、`Aero Glass`、`Nord` 与 `Solarized Dark` — 每套预设均经过验证，窗口背景与卡片表面文字对比度全部满足 **WCAG AA（`>= 4.5:1`）**（`src/ui/design/theme_presets.hpp`）。
- **跟随系统（`system`）：** 自动监听并同步 Windows 系统级应用主题（注册表个性化项 `AppsUseLightTheme`）。切换 Windows 主题时，Radium 无需重启即可实时响应。
- **手动锁定与持久化：** 可随时通过工具栏或设置页固定任意主题，更改即时生效并在重启后持久保留。

<br>

<a id="multilingual-interface"></a>
## 多语言界面

Radium 从底层即面向全球用户构建。国际化机制原生集成于 Win32 桌面核心之中，采用 ISO 标准语言目录与本地离线词库，不依赖任何外部网络服务。

> [!NOTE]
> **README 翻译语言与软件界面语言的区别：**
> 为保持仓库整洁并便于长期维护，完整的 GitHub 文档提供 **12 种主要 README 语言**（可通过页面顶部的语言栏切换）。而 **Radium 桌面应用程序本体** 则内置了多达 **24 种原生语言与文字体系** 的完整界面词库！

### 核心多语言能力
- **便捷的设置切换：** 在 **设置中心**（`General` 选项卡）或侧边栏语言入口中即可实时切换软件界面语言。
- **原生文字显示：** 所有语言选项均以对应母语文字呈现（如 *日本語*、*한국어*、*العربية*、*Русский*），方便用户一眼找到自己的母语。
- **即时生效与配置保留：** 切换语言后界面动态刷新，偏好设置自动保存并在重启后生效。
- **自动识别系统区域：** 首次启动时调用 `GetUserDefaultLocaleName`，自动匹配当前 Windows 显示语言。
- **离线自包含：** 界面文案直接从本地 JSON 语言包（`translations/desktop.json`）加载，缺失词条自动回退至英文。
- **文字与 Unicode 保真：** 原生 ISO C++20 Unicode 管线（内部采用 UTF-8，Win32 API 边界转换为 `std::wstring`），并针对阿拉伯语（`ar-SA`）与波斯语（`fa-IR`）内置从右到左（RTL）布局适配。

<br>

<a id="performance-benchmarks"></a>
## 性能基准测试

> **Radium 平均 550.18 MiB/s、中位数 574.62 MiB/s，对比 IDM 平均 200.39 MiB/s。本地回环 10/10 全胜，4/10 轮出现停顿；吞吐量标准差为 95.83 MiB/s（未达到 `<50 MiB/s` 目标）。**

在 **10 轮交替配对测试** 中将 Radium（**Candidate 1**：Experiment D + 基于 `WaitForMultipleObjects` 的乱序完成回收）与 **Internet Download Manager（IDM）** 进行对比（`http://127.0.0.1:8080/test_2gb.bin`，虚拟 **2 GiB / 2,147,483,648 字节**，**8 并发连接**，每轮开始前等待磁盘与 Defender 冷却）。两款软件的字节完整性校验均 **10/10** 通过。

| 指标 | Radium（均值 / 中位数） | IDM（均值 / 中位数） | Radium 离散度（SD / IQR） | 备注 |
| :--- | ---: | ---: | ---: | :--- |
| **吞吐速率 (MiB/s)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | 最低 `349.34` · 最高 `694.23`（SD `<50` 未达标） |
| **完成耗时（墙钟时间, 秒）** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | 传输 + 合并（均值 3.85 秒 + 0.18 秒） |
| **合并耗时 (秒)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | 稀疏单文件提交 vs 分片合并 |
| **峰值内存 (MB)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | 平均内存：`38.03 MB` vs `40.42 MB` |
| **精确 CPU 时间 (CPU·s)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | 通过 `psutil.cpu_times()` 采集 `user + system` |

```mermaid
xychart-beta
    title "10 轮配对本地回环吞吐量 (MiB/s, 8 连接, 2 GiB 虚拟文件)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "吞吐量 (MiB/s)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

<sub><i>柱状图：Radium（Candidate 1） · 折线图：IDM · <code>*</code> 标记出现瞬时 <code>&lt;50 MiB/s</code> 采样点的 Radium 轮次（R2: 2 次、R4: 3 次、R5: 9 次、R8: 1 次；共 15 次，对比 Experiment D 的 42 次，SD <code>163.91 → 95.83 MiB/s</code>）。无停顿轮次（n=6）平均达 <code>611.22 MiB/s</code>，SD 为 <code>46.03 MiB/s</code>；同一块 NVMe SSD 上裸 Win32 无缓冲写入的 SD 仍有 <code>110.5 MiB/s</code>（<code>222.5–378.8 MiB/s</code>）。累计建立的 HTTP 连接数（最大并发 8）：Radium 均值 <code>11.70</code>（<code>9–17</code>）对比 IDM 均值 <code>13.00</code>（<code>10–17</code>）。</i></sub>

> **测试平台与方法论**
> - **硬件配置：** Intel Core i7-8565U (4C/8T) · 15.8 GiB 内存 · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **操作系统：** Microsoft Windows 11 Pro Build 26300
> - **测试框架：** `benchmarks/bench_server.py`（`--mode raw`，2 GiB 虚拟文件，1 MiB 复用缓冲区） · 250 ms `psutil` 采样 · 交替顺序（奇数轮 `Radium→IDM`，偶数轮 `IDM→Radium`） · 每轮前冷却至磁盘写入 `< 5 MB/s` 且 `MsMpEng.exe < 15%`。

- **模拟广域网（单元测试已验证）：** `bench_server.py` 中的 `--rate-limit-mbps` 为**单连接限速**。在 **200 Mbps 总带宽**（`25 Mbps × 8 连接 = 23.84 MiB/s`，40 ms 延迟）条件下，Candidate 1 实测达到 **23.87 MiB/s（100.1%）**。
- **公网 HTTPS 验证状态：** GitHub Releases HTTP 206（`62,954,096` 字节）测试**通过**（`rc=0`，`34.80 s`，`1.73 MB/s`，外部路由存在波动）。由于测试环境主机/网络故障，Hetzner、OVH、公网 HTTPS 多任务并发以及公网 HTTPS 暂停/续传目前仍为**未验证**状态。
- **适用边界：** 上述结果仅反映所测本地回环环境下的表现，不代表在所有网络或存储设备上均全面超越 IDM。请参阅 [`benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md) 查看**完整 15 列逐轮数据表**与停顿原因分析，或运行 [`benchmarks/bench_realworld.py`](../../benchmarks/bench_realworld.py) 进行真实公网 HTTPS 基准测试（**8 连接 vs 128 连接**）。

<br>

<a id="high-performance-download-engine"></a>
## 高性能下载引擎

Radium 内置进程内高并发分段 HTTP/HTTPS 下载引擎，架构灵感源自 [Brisk](https://github.com/BrisklyDev/brisk)，并引入了自适应滞回切分策略。

```
                      ┌────────────────────────────────────────┐
                      │        Target File (e.g. 500 MB)       │
                      └────────────────────────────────────────┘
                       /             |            |            \
       Worker 0 (0-125MB)   Worker 1 (125-250MB)  Worker 2     Worker 3
       [████████████████]   [████████░░░░░░░░]   [████░░░░]   [██░░░░░░]
                                     │
                      Worker 0 finishes early!
                      Steals remaining 50% from Worker 1:
                      Worker 0: [187.5 - 250 MB] ──► Spawns immediate connection
```

1. **下载前预检：** 发送字节范围请求以检测服务器是否支持 Range 分段、获取文件总长度并提取服务端建议的文件名。
2. **初始建连与扩容：** 先建立首个连接；若服务器支持字节范围请求，则自动扩展分段工作线程直至设定的并发上限（**默认 8，最高可解锁至 128**）。
3. **自适应任务窃取与精细尾部切分：** 当某个工作线程完成分配区间后，会以 **`16 KiB` 尾部切分下限** 和自适应 **`64 MiB` 最大请求窗口** 拆分剩余最大区块，有效消除下载收尾阶段的慢连接拖尾。
4. **两级写入预算与自适应 `STALL_GAPS`：** `GlobalWriteBudget` 常态维持 `32 MiB`，在 NTFS `FlushFileBuffers` 阻塞期间通过 RAII 作用域守卫动态扩容至最高 `256 MiB`（受系统可用内存上限约束）。各分段独立追踪 `PauseForDiskWait` / `ResumeFromDiskWait`，并依据 `max(2000 ms, 4 × longest_gap_ms)` 精准恢复死连接，避免在慢速磁盘上误触发。
5. **异常回滚与便携 `.radpart.json` 续传交接：** 遇到非法分段响应（`200 OK` / `416`）时无损回滚，零文件损坏。已完成区间记录在 `<file>.part.radpart.json` 旁路清单中，支持跨文件夹甚至跨电脑继续下载。
6. **原子提交：** 各分段直接写入基于 NTFS 稀疏文件（`FSCTL_SET_SPARSE`）的独立 `*.part` 临时文件；所有分段达到 100% 后，原子重命名为最终目标文件。

当前实现与验证进展请参阅 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) 与 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md)。

<br>

<a id="bittorrent-downloads"></a>
## BitTorrent 下载

Radium 内置经过深度安全加固的 **libtorrent-rasterbar（`2.1.3`）** BitTorrent 引擎，全面支持本地 `.torrent` 种子文件与磁力链接：

- **完整的现代协议栈：** 支持 BEP 9 磁力元数据拉取、BEP 52 v2/混合（`btmh`）种子、uTP 传输、MSE/PE 协议加密（`prefer_rc4=false`）、PEX、LSD、UPnP/NAT-PMP 端口映射与 IPv6。
- **安全与引擎加固：** 强制启用 `validate_https_trackers`、libtorrent 2.x 内置 `ssrf_mitigation`、单 IP 单连接限制（`allow_multiple_connections_per_ip=false`）、`close_redundant_connections`、`strict_end_game_mode` 以及降低 NTFS 元数据写入开销的 `no_atime_storage`。
- **集群加速与策略控制：** 支持 BEP 19 HTTP WebSeeds（`AddWebSeedsToTask`）、去重 Tracker 规范化（`http` / `https` / `udp`）、单任务分享率与做种时长策略（`SeedPolicy`），以及 O(log N) PeerGuardian P2P / CIDR IP 黑名单。
- **选择性文件树与边下边播：** 交互式弹窗展示完整目录树，支持勾选下载、顺序流式预览、制作种子与自动监控目录。
- **内置 WebUI 与 Torrent API：** 监听端口 `8463` 的零依赖、深色模式、防 XSS 嵌入式 WebUI，支持配对码鉴权、实时节点集群诊断（`/api/torrents/swarm`）、顺序下载开关（`/api/torrents/sequential`）、IPFilter 规则段状态（`/api/torrents/ipfilter/status`）与 RSS 订阅过滤（`/api/torrents/rss/filter`）。
- **加固型轻量可执行文件：** 编译启用 ASLR、HighEntropyVA、DEP、系统级控制流防护（`/guard:cf`）以及 **Intel CET 硬件影子栈（`/CETCOMPAT`）**，最终原生 Win32 可执行文件仅 **16.54 MB**（零 PE 导出、不附带 PDB）。
- **崩溃快速恢复：** 完整持久化快速续传数据、DHT 状态与已校验分片位图，重启后可瞬间恢复进度。

详见 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) 与 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md)。

<br>

<a id="adaptive-stream-pipeline"></a>
## 自适应流媒体管线

针对 HLS、DASH、YouTube 以及图片画廊类媒体资源，Radium 将 **原生 C++20 流媒体工作器（兼容 `N_m3u8DL-RE`）** 与受控调度的 `yt-dlp`、`FFmpeg`、`gallery-dl` 有机结合：

- **原生 C++20 HLS/DASH 引擎：** 支持 `#EXT-X-BYTERANGE`（连续偏移计算）、`#EXT-X-DISCONTINUITY`、分段级 `#EXT-X-MAP`、**`VodProof` 变体标识续传**（剥离临时签名参数，确保签名轮换后的 URL 仍可安全续传）、限制在 `[1s, 10s]` 的直播 HLS 游标、`--skip-unavailable` 以及故障关闭式 `BCrypt` AES-128-CBC 解密。
- **YouTube 稳定性与智能格式排序：** 自动探测 `Deno > Node > Bun > QuickJS`，启用 `--remote-components ejs:github`，接入本地 `bgutil` PO-token 提供器，严格执行真实 URL `expire=` 有效期（60 秒偏移容差），并在 `plain_id` 安全防护下按 HDR/Dolby Vision、音轨语言/原声偏好及容器兼容性（`MP4 → MKV` 自动回退）进行排序。
- **预览代理与片段裁剪：** 内置带令牌鉴权的本地回环 `StreamPrefetchHttpServer`，支持 **`.part` 磁盘尾部追踪**、**32 MiB LRU 分块缓存** 及 `RewriteM3u8PlaylistUris()` 实时播放列表重写；同时提供 ISOBMFF `sidx` v0/v1 字节范围裁剪器，用于按时间段截取 fMP4 视频。
- **后处理与受管辅助工具：** 自动写入章节、容器元数据与封面缩略图，支持纯音频转码（`mp3` / `m4a` / `opus` / `flac` / `wav`）、k-匿名 SHA-256 **SponsorBlock** 扫描线 `FFMETADATA1` 章节合并（含注入转义），以及 `BCrypt` SHA-256 工具校验与 `.old-N` Windows 锁定可执行文件原子替换。
- **作业对象沙箱与零凭据泄露：** 进程外工作器全部运行在 Windows 作业对象（`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`）内，受 ACL 限制的临时凭据文件在退出时自动清理。
- **图片画廊：** 受控 `gallery-dl` 适配器，强制执行 `http`/`https` 白名单与 `--` 参数注入截断。

流媒体管线的当前范围详见 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) 与 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md)。

不支持受 DRM 保护的流媒体；Radium 在识别到 DRM 信号时会直接拒绝，而非尝试解密。

<br>

<a id="browser-integration"></a>
## 浏览器集成

Radium 附带一款简洁轻量的 Manifest V3 浏览器扩展，兼容 Google Chrome、Brave、Microsoft Edge 与 Mozilla Firefox。

```
┌─────────────────────────────────┐
│ Browser (Chromium / Firefox)    │
│  ├── webRequest Media Sniffing  │
│  └── Content Script Overlay     │
└───────────────┬─────────────────┘
                │ Native Messaging stdio (32-bit length-prefixed JSON)
┌───────────────▼─────────────────┐
│ radium-nmh.exe (Native Host)    │
└───────────────┬─────────────────┘
                │ Named Pipe: \\.\pipe\Radium_IPC_<UserSID>
┌───────────────▼─────────────────┐
│ radium.exe (Desktop Engine)     │
│  ├── Native Win32 / GDI Desktop │
│  ├── In-Process Segment Engine  │
│  └── SQLite 3 State Store (WAL) │
└─────────────────────────────────┘
```

- **捕获超时放行与投递不确定性语义：** 在 Chromium `onDeterminingFilename` 阶段携带明确的 RPC `deadline`，确保桌面端不会弹出过期对话框；明确区分 `deliveryNotSent`（可安全重试或回退浏览器下载）与 `deliveryUncertain`（绝不重复创建下载任务），并在原生宿主缺失时采用 5 秒退避。
- **Cookie 与隐私规范：** 精准限定 CHIPS `partitionKey.topLevelSite` Cookie 作用域，透传 `storeId`/`incognito` 标记，在推测性探测中强制执行 `SameSite=Strict` 与防账号锁定站点守卫，采集 `Set-Cookie` 响应头，并在严格 UTF-8 POST 校验下保留 `content-type`（跳过 `multipart/*`）。
- **深度媒体嗅探与批量抓图：** 结合 `MAIN` 世界钩子与 `Content-Type` 清单正文捕获（`mpegurl`/`dash+xml`）、`AttributionLedger`（`lockedByMse` 归属追踪）、页内画质阶梯 RPC `video.lookup`/`video.poll`（隐私模式安全）以及 `extractAllPageImages()`（遍历 `<img>`、`srcset` 与开放 Shadow DOM）。
- **零 localhost 暴露：** 全部通信仅通过 Native Messaging 桥接至按用户 SID 隔离且受 ACL 限制的 Windows 命名管道（`\\.\pipe\Radium_IPC_<UserSID>`）。
- **Service Worker 重启韧性：** 拦截下载前先等待 `chrome.storage.session` 状态恢复，并通过 `chrome.downloads.onChanged` 及时清理已完成记录。

详见 [`docs/BROWSER_CAPTURE_PARITY.md`](../BROWSER_CAPTURE_PARITY.md) 与 [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md)。

<br>

<a id="under-the-hood"></a>
## 底层架构

```mermaid
flowchart TD
    Ext["浏览器扩展<br><i>(Manifest V3)</i>"] -->|stdio| NMH["Native Messaging Host<br><code>radium-nmh.exe</code>"]
    NMH -->|命名管道<br><code>Radium_IPC_&lt;SID&gt;</code>| IPC["IPC 服务器<br><i>(JSON-RPC 2.0)</i>"]

    CLI["命令行接口 (CLI)<br>多种执行模式"] --> Ctrl
    IPC --> Ctrl["Download Controller<br><i>(核心调度器)</i>"]

    Ctrl <--> DB[("SQLite 3 存储<br><i>WAL 模式</i>")]
    Ctrl <--> UI["桌面视图<br><i>(Win32 / GDI)</i>"]
    Ctrl --> Engine["HTTP 分段引擎<br><i>(WinHTTP，并发 Range)</i>"]
    Ctrl --> Torrent["libtorrent-rasterbar<br><i>(BEP 52 v2, DHT, PEX, uTP)</i>"]
    Ctrl --> WorkerMgr["流媒体工作器管理器<br><i>(Windows Job Object)</i>"]
    Torrent --> Disk

    WorkerMgr --> N_M3U8["N_m3u8DL-RE<br><i>流媒体探测</i>"]
    WorkerMgr --> FFMPEG["FFmpeg<br><i>混流与校验</i>"]

    Engine --> Disk[("本地存储<br><i>原子提交</i>")]
    WorkerMgr --> Disk
```

### 核心设计原则
- **原生高效：** 使用 MSVC 19.38+ 编译（`/std:c++20`、`/permissive-`、`/W4`、`/WX`）。全链路 Unicode 支持：内部统一使用 UTF-8，Win32 API 边界使用 `std::wstring`。
- **进程隔离：** 网络流抓取与 FFmpeg 混流均运行在独立的 Windows 作业对象子进程中。即便流解码器发生崩溃，也绝不会导致桌面主程序闪退或损坏现有下载任务。
- **零幻觉状态管理：** 下载进度、字节偏移与活跃分段分区均实时持久化至 SQLite。即使突发断电，重启后 Radium 也能准确恢复分段映射表。
- **单实例 Win32 IPC：** 当已有实例运行时再次启动 `radium.exe`，会自动唤醒并将现有窗口置顶至前台。

详见 [`docs/ARCHITECTURE_BOUNDARIES.md`](../ARCHITECTURE_BOUNDARIES.md) 与 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md)。

<br>

## 从源码构建

从源码编译 Radium 需要 **Windows 10 / 11**、**Visual Studio 2022**（安装“使用 C++ 的桌面开发”工作负载）以及 **CMake 3.25 或更高版本**：

```powershell
git clone --recursive https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
# 需要将 VCPKG_ROOT 指向本地 vcpkg 安装目录（清单依赖见 vcpkg.json：libtorrent, curl[http2,ssl]）
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

编译产物将输出至 `build/radium-x64/Release/`。详见 [`CMakePresets.json`](../../CMakePresets.json) 与 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md#2-build-systems-inventory)。

<br>

<a id="testing-and-verification"></a>
## 测试与验证

Radium 依托完整的自动化 C++20 单元测试、核心测试、对抗测试、模糊测试及 JS 浏览器扩展测试套件保障质量：

| 测试套件 | 验证结果 |
| :--- | :--- |
| `radium_unit_tests.exe`（含对抗、一致性及 Phase 0/1 套件 #97–#103） | **103 / 103 套件 PASSED** |
| `radium_core_tests.exe`（调度器、SQLite WAL、布局性能、推测式接管） | **32 / 32 套件 PASSED** |
| `node tests/test_extension_detection.js` | **20 / 20 套件（29 / 29 边界场景）PASSED** |
| libFuzzer 模糊测试目标（`.github/workflows/fuzz.yml`） | **14 个目标** |
| `scripts/check_wiring.py` 死代码与调用点门禁（CI） | **扫描 189 个文件（CI 强制阻断；白名单 0 项）** |
| `scripts/check_translations.py` 翻译一致性门禁（CI） | **24 种语言 × 40 词条（0 缺失、0 冗余、0 占位符不匹配）** |
| `scripts/check_docs_claims.py` 文档声明校验门禁（CI） | **已对照 `docs/REPO_TRUTH.md` 与 `benchmarks/RESULTS.md` 完成校验** |

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

仓库内置 C++ 回归测试、浏览器扩展测试与集成测试套件。请参阅以下审计与验证文档：
- [仓库事实审计 (REPO_TRUTH.md)](../REPO_TRUTH.md)
- [功能范围台账 (SCOPE_LEDGER.md)](../SCOPE_LEDGER.md)
- [文档索引 (INDEX.md)](../INDEX.md)
- [Windows 发布工作流](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## HTTP 服务器兼容性

Radium 仅在服务器确认返回有效的 `206 Partial Content` 范围响应后才启用分段下载；若服务器不支持范围请求，则自动回退至单连接下载。若后续分段请求返回 `200 OK` 或无效范围数据，Radium 会在写入磁盘前拒绝该响应，并将未开始的工作区间交回以保证安全续传。断点续传会结合本地进度与服务端校验标识（可用时）；若远端资源已变更，则可能需要重新开始。实际支持程度取决于目标服务器与资源本身。

## 参与公开测试

Radium 坚持 **零遥测** 原则，因此我们非常依赖测试用户的真实环境反馈，以打磨不同运营商、CDN 与浏览器下的边界场景。

- **交流与分享基准数据：** [GitHub Discussions](https://github.com/alve33/Radium-Download-Manager/discussions)
- **附带诊断包提交 Bug：** 在 Radium 中打开 **Help → Report Bug with Diagnostics**，即可自动生成脱敏诊断压缩包 `.zip`（包含最近 5,000 行日志、脱敏后的 `host_policy.db` 与系统配置），并打开预填信息的 [Bug 反馈页面](https://github.com/alve33/Radium-Download-Manager/issues/new?template=bug_report.yml)。

### 当前急需测试的场景
1. 在您的实际网络环境下运行真实 HTTPS（TLS 1.3）基准测试，对比 **8 连接与 128 连接** 的表现：
   ```powershell
   python benchmarks/bench_realworld.py --rounds 3 --connections 8 128 --md-out realworld_report.md
   ```
2. 如在特定站点遇到 `tail_policy` 拖尾切分异常、`STALL_GAPS` 误恢复或连接上限回退等问题，请附带 CDN/主机名及生成的诊断包向我们反馈。

<br>

## 参与贡献

欢迎提交 Bug 报告与聚焦具体问题的 Pull Request。贡献前请阅读 [CONTRIBUTING.md](../../CONTRIBUTING.md)，并遵循 [AGENTS.md](../../AGENTS.md) 中的仓库协作规范。

<br>

<a id="license-and-credits"></a>
## 许可证与致谢

Radium Download Manager 是基于 **Apache License, Version 2.0**（[Apache-2.0](../../LICENSE)）发布的开源软件。

### 第三方组件
Radium 使用了 [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE)（MIT）、[FFmpeg](https://ffmpeg.org/)（LGPL）、[Microsoft WIL](https://github.com/microsoft/wil)（MIT）、[SQLite](https://www.sqlite.org/)（公有领域）以及 [nlohmann/json](https://github.com/nlohmann/json)（MIT）。详情请参阅 [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) 与 [`NOTICE`](../../NOTICE)。

<br>

<p align="center">
  <sub>Radium Download Manager · 面向 Windows 的高性能原生开源下载管理器。</sub><br>
  <sub>基于 C++20 与 Win32 构建，遵循 Apache-2.0 许可证。</sub>
</p>
