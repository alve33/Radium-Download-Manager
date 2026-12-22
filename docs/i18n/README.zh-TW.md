<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Radium Download Manager 官方標誌" width="128" height="128">
</p>

<p align="center">
  <picture>
    <img alt="Radium Download Manager" src="https://img.shields.io/badge/RADIUM-DOWNLOAD%20MANAGER-e03131?style=for-the-badge&logo=windows11&logoColor=white" height="42">
  </picture>
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <b>繁體中文</b> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>專為超越傳統且肥大的下載工具而打造的 Windows 10 / 11 原生 C++20 下載管理員。</b><br>
  128 連線自適應 HTTP/HTTPS 引擎 · libtorrent v1/v2 BitTorrent · 原生 HLS/DASH 與 YouTube 影音管線 · 零 localhost 連接埠 MV3 瀏覽器接管 · 內建 DoH、Defender 掃描、區域網路接力、CLI 與 MCP 伺服器。<br>
  零 Electron 肥大負擔。平均峰值記憶體 <b>41.78 MB</b> / 下載速度中位數 <b>574.62 MiB/s</b>（10 輪 8 連線 NTFS 寫入同步本機迴路基準測試；SD <code>95.83 MiB/s</code>，未達 <code>&lt;50 MiB/s</code> 目標；詳見<a href="#performance-benchmarks">完整數據</a>）。<sub><i>獨立引擎基準測試（128 連線、無磁碟同步）：峰值記憶體 57.21 MB、387.59 MB/s。</i></sub>
</p>

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="最新版本" src="https://img.shields.io/github/v/release/alve33/Radium-Download-Manager?style=flat-square"></a>
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="下載 Windows 版" src="https://img.shields.io/badge/Download-Windows%20x64%20(v2.2.1)-0078D4?style=flat-square&logo=windows11"></a>
  <img alt="語言：C++20" src="https://img.shields.io/badge/Language-ISO%20C%2B%2B20-00599C?style=flat-square&logo=c%2B%2B">
  <img alt="介面：原生 Win32" src="https://img.shields.io/badge/UI-Native%20Win32-22c55e?style=flat-square">
  <img alt="擴充功能：Manifest V3" src="https://img.shields.io/badge/Extension-Manifest%20V3-eab308?style=flat-square&logo=googlechrome">
  <img alt="授權條款：Apache-2.0" src="https://img.shields.io/badge/License-Apache--2.0-blue.svg?style=flat-square">
  <a href="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml"><img alt="Windows 發行建置" src="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#quick-overview"><b>快速概覽</b></a> ·
  <a href="#downloads--installation"><b>下載與安裝</b></a> ·
  <a href="#key-features"><b>核心特色</b></a> ·
  <a href="#light-and-dark-themes"><b>深淺主題</b></a> ·
  <a href="#multilingual-interface"><b>多國語言介面</b></a> ·
  <a href="#performance-benchmarks"><b>與 IDM 效能比較</b></a> ·
  <a href="#high-performance-download-engine"><b>下載引擎</b></a> ·
  <a href="#bittorrent-downloads"><b>BitTorrent</b></a> ·
  <a href="#adaptive-stream-pipeline"><b>串流管線</b></a> ·
  <a href="#browser-integration"><b>瀏覽器整合</b></a> ·
  <a href="#under-the-hood"><b>底層架構</b></a> ·
  <a href="#testing-and-verification"><b>測試與驗證</b></a> ·
  <a href="#license-and-credits"><b>授權與致謝</b></a>
</p>

<br>

<p align="center">
  <img src="../../docs/images/readme/radium-main-window.png" alt="Radium Download Manager 主視窗，顯示進行中的分段下載、傳輸速度與分類篩選器" width="100%">
  <br>
  <sub>Radium 主應用程式視窗：Deep Charcoal 深色主題、即時分段進度條、速度與檔案大小監測以及分類篩選器。</sub>
</p>

<br>

## 實作狀態與範圍總覽

以下所有說明均直接對應 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) 與 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md)（由 `scripts/check_docs_claims.py` 於 CI 中強制檢查）。

- **已發行的核心引擎功能：** 128 連線 HTTP/HTTPS 引擎（`16 KiB` 尾部切分、兩級 NTFS 寫入預算、可攜式 `.radpart.json` 續傳）、DoH（RFC 8484）、Windows Defender 掃描（`MpCmdRun.exe`）、獨立 CLI（`radium-cli.exe`）、選擇性 ZIP 解壓縮與外部解壓縮整合、排程器與雙權杖桶限速器、10 套 WCAG-AA 主題，以及 24 種離線介面語系。
- **已發行的瀏覽器接管功能：** Chromium MV3 擴充功能（Chrome、Brave、Edge），透過受 ACL 保護的 Windows 具名管道（Named Pipes）通訊（`radium-nmh.exe`，零 localhost 連接埠）。*（Firefox 暫時附加元件已透過 `manifest.firefox.json` 接線，詳見 [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md)。）*
- **已發行的 Torrent 功能：** 透過 `libtorrent-rasterbar` 2.1.3 支援 BitTorrent v1 與 v2/混合（`btmh` / BEP 52），包含 BEP 9 磁力連結、BEP 19 WebSeeds、uTP、MSE/PE、PEX/LSD、分享率／做種時間上限與 IP 封鎖清單。
- **已發行的串流功能：** 原生 C++20 HLS/DASH 工作器（`BYTERANGE`、`DISCONTINUITY`、`VodProof` 續傳、受限直播游標、故障關閉式 AES-128 解密）。
- **藍圖功能（規劃中／尚未正式釋出）：** 對沖競速（策略已於 `tail_policy.hpp` 通過測試，正式環境尚未啟用）、完整單一網站規則 UI 編輯器（後端標頭過濾已實作於 `site_rule_engine.hpp`）、`GalleryDownloader` 正式排程派發，以及 aria2 WebSocket 推播通知。
- **整合的外部子系統：** `libtorrent-rasterbar`、`yt-dlp`、`FFmpeg`、`gallery-dl` 與 `N_m3u8DL-RE`（詳見 [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) 與 [`NOTICE`](../../NOTICE)）。
- **不支援項目：** DRM 解密、TeraBox、遙測／雲端帳號，以及 aria2 的 `addTorrent` / `addMetalink` / `shutdown` / `forceShutdown` / `changePosition` / `changeUri`。

> 區域網路接力、MCP 伺服器（`--mcp`）、aria2 RPC、遠端 Web UI、Torrent WebUI、預覽代理／選單接線、MEGA 引擎、Debrid 整合、連結擷取器與整站擷取器等功能均已在程式碼庫中**完成接線（wired）**，目前正進行更廣泛的實地驗證（參閱 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md#2-wired-but-not-fully-proven)）。

<br>

<a id="quick-overview"></a>
## 快速概覽

Radium 是一款輕量、高速的 Windows 10 / 11 下載管理員，旨在取代龐大且充滿廣告的舊世代工具。它將高速多連線檔案下載，與瀏覽器一鍵影片擷取及串流混流合而為一。

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ 原生極速</h3>
      零 Electron 肥大包袱。完全以 C++20 搭配 Win32 與 Direct2D/GDI 開發，毫秒級啟動，並維持低且穩定的記憶體佔用（10 輪 8 連線 NTFS 同步本機迴路傳輸的峰值記憶體中位數為 41.97 MB；128 連線無磁碟同步獨立引擎基準測試為 57.21 MB）。詳見 <a href="../../benchmarks/RESULTS.md">benchmarks/RESULTS.md</a>。
    </td>
    <td width="25%" valign="top">
      <h3>🔀 128 工作緒自適應引擎</h3>
      可從 1 條動態擴展至 128 條連線，具備初始均分、<code>16 KiB</code> 尾部切分、零重複尾部接管（<code>tail_policy.hpp</code>；對沖競速策略已測試，正式版尚未啟用）、敏感標頭過濾（<code>site_rule_engine.hpp</code>；完整分站規則 UI 規劃中）、NTFS 同步期間兩級寫入預算（<code>32 MiB → 256 MiB</code>）、逐區段 <code>disk_wait</code> 暫停、自適應 <code>STALL_GAPS</code> 死連線復原、DoH 快取、跨重啟持久化且具 7 天衰減的 SQLite <code>host_policy</code> 主機上限，以及去敏持久化的 <code>.radpart.json</code> 存取交接。
    </td>
    <td width="25%" valign="top">
      <h3>🌐 強化版瀏覽器接管</h3>
      支援 Chrome、Brave、Edge 與 Firefox 的 MV3 擴充功能，透過受 ACL 保護的 Windows 具名管道通訊（零 localhost 連接埠）。具備擷取逾時安全放行、投遞不確定性語意、CHIPS／無痕／POST 傳遞、<code>AttributionLedger</code>、<code>Set-Cookie</code> 收集、<code>video.lookup/poll</code> 與網頁圖片批次擷取。
    </td>
    <td width="25%" valign="top">
      <h3>🎬 專業影音與 BitTorrent</h3>
      原生 C++20 HLS/DASH 工作器（<code>VodProof</code> 續傳、<code>BYTERANGE</code>、<code>DISCONTINUITY</code>、受限直播游標、故障關閉式 AES-128）、<code>sidx</code> 位元組範圍片段裁切器、SponsorBlock <code>FFMETADATA1</code>、HDR／語言智慧排序、<code>gallery-dl</code>、<code>.part</code> 預覽代理，加上 <b>libtorrent-rasterbar</b>（BEP 52 v2、uTP、MSE/PE、WebSeeds、IP 封鎖清單）。
    </td>
  </tr>
</table>

<br>

<a id="downloads--installation"></a>
## 下載與安裝

最新公開發行版本為 **[v2.2.1](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.1)**。

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-x64-2.2.1.exe">
    <img alt="下載 Windows 10/11 (x64) 安裝檔" src="https://img.shields.io/badge/Download%20for%20Windows%2010%2F11%20(x64)-v2.2.1%20Standard%20Installer-0078D4?style=for-the-badge&logo=windows11&logoColor=white" height="46">
  </a>
</p>

<p align="center">
  <sub>Windows 10 / 11 x64 建議安裝程式 — 內含 Radium 主程式、串流工作器（N_m3u8DL-RE 與 FFmpeg）、Native Messaging Host 與 MV3 瀏覽器擴充功能資源。</sub>
</p>

<details>
<summary><b>進階／可攜式套件</b>（ARM64、可攜式 ZIP、Core 核心版、MSIX、雜湊校驗碼）</summary>

| 套件 | 架構 | 格式 | 說明 |
| :--- | :---: | :---: | :--- |
| **Radium Portable Full** | x64 | [ZIP 壓縮檔](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-x64-Full.zip) | 內含 N_m3u8DL-RE 與 FFmpeg 串流工作器的免安裝可攜版 |
| **Radium Portable Core** | x64 | [ZIP 壓縮檔](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-x64-Core.zip) | 核心可攜版；串流工具需另行準備 |
| **Radium Core Installer** | x64 | [安裝程式 (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-x64-Core-2.2.1.exe) | 不含串流執行檔的輕量安裝程式 |
| **Radium Installer (ARM64)** | ARM64 | [安裝程式 (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-ARM64-2.2.1.exe) | Windows 10 / 11 on ARM 原生安裝程式 |
| **Radium Portable Full (ARM64)** | ARM64 | [ZIP 壓縮檔](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-ARM64-Full.zip) | 內含 ARM64 串流工具的可攜版 |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.1) | 未簽署的商店規格 MSIX 封裝（需受信任憑證或透過商店安裝） |
| **Browser Extension (Manual ZIP)** | 跨瀏覽器 | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/radium-extension.zip) | 適用於 Chrome、Brave、Edge 與 Firefox 的獨立 Manifest V3 擴充功能 |

所有已發行二進位檔案的加密雜湊校驗碼皆列於 [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/SHA256SUMS.txt)。

</details>

> [!NOTE]
> ### 🧩 瀏覽器擴充功能註冊說明
> Windows 安裝程式會自動將 MV3 擴充功能部署至 `%LOCALAPPDATA%\Radium\extension\`，註冊 Native Messaging Host 清單（`com.radium.nmh.json` 以及 Chrome、Edge、Brave、Firefox 各自的別名），並寫入 Chromium 外部擴充功能登錄機碼（`HKCU\Software\Google\Chrome\Extensions\<ID>` 與 Edge／Brave 對應機碼）。
>
> **可攜版用戶：** 請在可攜版資料夾內執行一次 `scripts\register-native-messaging.ps1`，以註冊 Native Messaging Host。
>
> *瀏覽器原則說明：* Windows 上新版 Chrome／Edge 會限制透過登錄檔載入非 Chrome 線上應用程式商店／Edge 附加元件或企業原則授權的未封裝外部擴充功能。若重新啟動瀏覽器後擴充功能未自動啟用，請開啟 `chrome://extensions` → **開發人員模式** → **載入未封裝項目**，手動選取 `%LOCALAPPDATA%\Radium\extension\`（Firefox 請前往 `about:debugging#/runtime/this-firefox` 並載入 `manifest.firefox.json`）。

<br>

<a id="key-features"></a>
## 核心特色

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-new-download-dialog.png" alt="Radium 新增下載對話方塊，顯示檔案中繼資料預檢、分類偵測與磁碟剩餘空間計算" width="100%">
      <br>
      <sub>即時新增下載視窗，提供下載前探測、目錄選取與磁碟空間保護。</sub>
      <h3>智慧攔截與下載前探測</h3>
      無論是透過瀏覽器擴充功能、剪貼簿網址偵測或手動貼上連結，Radium 都會在配置頻寬前先行驗證請求。
      <br><br>
      <b>主要功能：</b>
      <ul>
        <li>下載前標頭檢查（<code>HEAD</code> / <code>Range</code>）與 RFC 5987 / 6266 檔名解碼</li>
        <li>即時計算磁碟機可用空間並進行安全空間預先配置</li>
        <li>動態串流畫質選擇（最佳畫質、僅視訊、僅音訊）</li>
        <li>路徑遍歷防禦（自動移除 <code>..</code> 與 NTFS 替代資料串流 <code>:</code>）</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-add-torrent-dialog.png" alt="Radium 新增 Torrent 對話方塊，顯示選擇性檔案樹狀結構、容量檢視與區塊驗證選項" width="100%">
      <br>
      <sub>原生新增 Torrent 對話方塊，支援勾選檔案樹、中繼資料檢視與磁碟容量估算。</sub>
      <h3>libtorrent-rasterbar BitTorrent（v1 與 v2/混合）</h3>
      直接加入 `.torrent` 檔案或磁力連結。Radium 會解析中繼資料並呈現完整檔案階層，讓您自由勾選所需檔案並套用完整的現代節點群組控制。
      <br><br>
      <b>主要功能：</b>
      <ul>
        <li>BEP 9 磁力中繼資料、BEP 52 v2/混合種子、uTP、MSE/PE 加密、PEX、LSD、UPnP/NAT-PMP 與 IPv6</li>
        <li>BEP 19 HTTP WebSeeds（<code>AddWebSeedsToTask</code>）、Tracker 正規化與持久化 DHT／快速續傳</li>
        <li>單一種子分享率與做種時間上限，加上 O(log N) PeerGuardian P2P / CIDR IP 封鎖清單</li>
        <li>互動式檔案樹選擇、循序串流播放模式、建立種子與監控資料夾</li>
      </ul>
    </td>
  </tr>
  <tr>
    <td colspan="2" valign="top">
      <img src="../../docs/images/readme/radium-settings-dialog.png" alt="Radium 設定中心，顯示連線上限、分類資料夾規則、代理設定與瀏覽器整合狀態" width="100%">
      <br>
      <sub>完整設定中心：集中管理並發連線數、分類資料夾路由、代理設定與瀏覽器 IPC 狀態。</sub>
      <h3>深度自訂與原生系統整合</h3>
      細膩掌控每項傳輸細節：設定連線上限（1–128）、全域速限、依檔案類型自動分類儲存目錄、代理路徑（直連、系統設定、手動、PAC）、加密 DNS-over-HTTPS、壓縮檔密碼清單以及瀏覽器整合規則。
    </td>
  </tr>
</table>

### 核心子系統強化

- **加密 DNS 與網路隱私：** 內建 RFC 8484 JSON DNS-over-HTTPS 解析器（Cloudflare、Google、Quad9、自訂 HTTPS），具備嚴格的 `A`/`AAAA` 記錄驗證、溢位防護與 512 筆上限的 TTL 快取。
- **連結擷取器、雲端空間與 Debrid：** 支援多網址剪貼簿／HTML 批次擷取與主機分組／分類識別，涵蓋 Google Drive 大檔直連繞過正規化、Gofile、MediaFire、Rapidgator、原生 MEGA 引擎、Debrid（Real-Debrid、AllDebrid、Premiumize、TorBox、Mega-Debrid）與 Click'n'Load 2。
- **下載排程與速限控制：** 決定性本地起訖時間窗、退避重試、離線時段自動校正、佇列完成後動作（`SLEEP` / `SHUTDOWN`），以及橫跨 HTTP、FTP 與 BitTorrent 的雙權杖桶限速。
- **壓縮檔與下載後自動化：** 選擇性 ZIP 預覽與解壓縮、在 Windows 工作物件（Job Objects）中受控呼叫 `7-Zip` / `NanaZip` / `PeaZip` 解壓縮（僅透過 stdin 嘗試已存密碼清單，快速失敗、上限 64 次）、安全就地解壓縮規劃，以及透過 Windows 資源回收筒刪除（`SHFileOperationW`）。
- **整站擷取器：** 具深度（1–5）與頁數上限的有界 BFS 爬蟲，支援 HTML/CSS 連結萃取、重新導向基準網址傳遞，並對內網／迴路／多點傳送位址實施嚴格 SSRF 防禦。
- **防毒掃描與完整性驗證：** 下載完成後自動透過 Windows Defender（`MpCmdRun.exe`）掃描（支援嚴格失敗模式 `av_strict_mode`）、`BCrypt` SHA-256 二進位校驗，並配備 13 個 libFuzzer 模糊測試目標。
- **遠端控制、區域網路接力、CLI 與 AI (MCP)：** 具身分驗證的遠端 Web UI（`Bearer` / 恆定時間 `Radium-Sig`）、區域網路跨裝置 **傳送至裝置**（`POST /api/v1/handoff` + UDP `RDM1` 探索信標）、aria2 JSON-RPC、供 AI 助手呼叫的 stdio MCP 伺服器，以及相容 IDM 參數（`/d /p /f /n /a /s /q`）的獨立 `radium-cli.exe`。
- **過期連結續傳與鏡像站：** 當下載連結過期時，只要在瀏覽器重新擷取新連結，Radium 驗證為同一檔案後即可接續原本任務；額外鏡像網址亦會在使用前透過內容抽樣驗證。
- **原生 MEGA 引擎：** 原生支援 MEGA 檔案與資料夾續傳下載，無須開啟瀏覽器分頁或額外工具。
- **隱私優先（零遙測）：** Radium 不含任何遙測、分析追蹤或帳號機制。程式僅連線至您下載的主機、您指定的 DNS 解析器，以及您主動要求檢查的更新／工具伺服器。
- **藍圖備註：** SponsorBlock 透傳、連結擷取器對話方塊、主題預設選擇器、區域網路配對、Debrid 介面與桌面預覽選單接線（`IDM_CTX_PREVIEW_DOWNLOAD` → `DownloadController::GetPreviewUrl`）已於程式碼庫接線完成。對沖競速（策略已測試、正式環境停用）、完整分站規則 UI 與 `GalleryDownloader` 派發仍列於 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) 之規劃／部分完成項目中。不支援 TeraBox。

<br>

<a id="light-and-dark-themes"></a>
## 淺色與深色主題

Radium 專為 Windows 10 / 11 打造了一流的淺色與深色視覺風格。不論在明亮的日間工作空間或昏暗環境下，從清單格線、進度條到設定視窗，整體介面都能自然協調呈現。

<p align="center">
  <img src="../../docs/images/readme/radium-main-window-light.png" alt="Radium Download Manager 主視窗（淺色模式），呈現俐落的原生 Win32 淺色外觀" width="100%">
  <br>
  <sub><b>淺色模式介面：</b> 清晰明亮的日間外觀，支援自適應對比、圓角控制項與即時主題切換。</sub>
</p>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>☀️ 淺色模式</h3>
      <ul>
        <li><b>視覺美學：</b> 俐落現代的高對比純白畫布（<code>#FFFFFF</code>），搭配柔和淺中性層級表面（<code>#F5F7F9</code>）與細緻分隔線（<code>#E1E8ED</code>）。</li>
        <li><b>主要強調色：</b> 雅緻天藍（<code>#168BCB</code>），用於選取狀態、焦點標示與進行中進度條。</li>
        <li><b>字體排版：</b> 深炭灰主文字（<code>#202124</code>）搭配石板灰次要資訊（<code>#656B73</code>），符合 WCAG AAA 閱讀清晰度目標。</li>
        <li><b>Windows 原生主題整合：</b> 與 Windows <code>Explorer</code> 主題控制項及輕量半透明玻璃效果無縫融合。</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <h3>🌙 深色模式</h3>
      <ul>
        <li><b>視覺美學：</b> 深邃石板畫布（<code>#0F172A</code> / <code>#161618</code>），搭配海軍藍灰層級表面（<code>#1E293B</code> / <code>#28282E</code>）。</li>
        <li><b>主要強調色：</b> 標誌性珊瑚紅（<code>#FF4757</code>）延續 Radium 經典辨識度，並以星辰紫（<code>#8B5CF6</code>）標示串流徽章。</li>
        <li><b>字體排版：</b> 清爽米白文字（<code>#F8FAFC</code>）與柔和石板灰輔助標籤（<code>#94A3B8</code>），夜間檢視舒適不刺眼。</li>
        <li><b>Windows 原生主題整合：</b> 完整套用 <code>DarkMode_Explorer</code> 控制項樣式、深色視窗邊框與細緻邊緣光澤。</li>
      </ul>
    </td>
  </tr>
</table>

### 動態主題切換、10 套 WCAG-AA 預設與系統偵測
- **10 套精選內建預設：** `Radium Dark`、`Radium Light`、`Classic Win32`、`High Contrast`、`Metro Blue`、`Fluent Slate`、`Emerald`、`Aero Glass`、`Nord` 與 `Solarized Dark` — 每套預設皆經確認，視窗與卡片背景的文字對比度皆通過 **WCAG AA（`>= 4.5:1`）** 標準（`src/ui/design/theme_presets.hpp`）。
- **系統同步（`system`）：** 自動偵測並追隨 Windows 系統應用程式主題（Windows 個人化登錄檔 `AppsUseLightTheme`）。切換 Windows 主題時，Radium 無須重啟即可即時套用。
- **明確鎖定與持久化：** 可透過工具列或設定隨時固定任一主題，變更即時生效並於重啟後保留。

<br>

<a id="multilingual-interface"></a>
## 多國語言介面

Radium 從底層即為全球使用者設計。國際化架構原生內建於 Win32 桌面核心，採用 ISO 標準語系目錄與離線翻譯資源，完全不依賴外部網路連線。

> [!NOTE]
> **README 翻譯語系與應用程式介面語系的差異：**
> 為維持儲存庫整潔與可維護性，完整的 GitHub 文件提供 **12 種主要 README 語言**（可透過頁首語系選單切換）。而 **Radium 桌面應用程式本體** 則內建了 **24 種原生語言與書寫系統** 的介面語系目錄！

### 主要多語系功能
- **完整設定切換：** 可隨時在 **設定中心**（`General` 分頁）或側邊欄語言選項即時切換介面語言。
- **原生書寫系統顯示：** 所有語言均以當地真實文字顯示（例如 *日本語*、*한국어*、*العربية*、*Русский*），讓使用者一眼辨識自己的母語。
- **即時套用與偏好保留：** 變更語系後介面立即動態更新，且在重新啟動後完整保留。
- **自動偵測系統語系：** 首次啟動時查詢 `GetUserDefaultLocaleName`，自動對應您的 Windows 顯示語言。
- **離線自包含：** 介面字串直接載入自本機 JSON 語系檔（`translations/desktop.json`），缺少的鍵值會自動退回英文。
- **文字與 Unicode 完整支援：** 採用原生 ISO C++20 Unicode 管線（內部使用 UTF-8，Win32 邊界採用 `std::wstring`），並針對阿拉伯文（`ar-SA`）與波斯文（`fa-IR`）設計由右至左（RTL）版面配置。

<br>

<a id="performance-benchmarks"></a>
## 效能基準測試

> **Radium 平均 550.18 MiB/s、中位數 574.62 MiB/s，對比 IDM 平均 200.39 MiB/s。本機迴路 10/10 全勝，4/10 輪發生停頓；吞吐量標準差為 95.83 MiB/s（未達 `<50 MiB/s` 目標）。**

在 **10 輪交替配對測試** 中比較 Radium（**Candidate 1**：Experiment D + 以 `WaitForMultipleObjects` 進行非循序完成回收）與 **Internet Download Manager（IDM）**（`http://127.0.0.1:8080/test_2gb.bin`，虛擬 **2 GiB / 2,147,483,648 位元組**，**8 並發連線**，每輪前等待磁碟與 Defender 冷卻）。兩款軟體皆以 **10/10** 通過位元組驗證。

| 指標 | Radium（平均 / 中位數） | IDM（平均 / 中位數） | Radium 離散度（SD / IQR） | 備註 |
| :--- | ---: | ---: | ---: | :--- |
| **傳輸吞吐量 (MiB/s)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | 最低 `349.34` · 最高 `694.23`（SD `<50` 未達標） |
| **完成時間（實際耗時, 秒）** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | 傳輸 + 合併（平均 3.85 秒 + 0.18 秒） |
| **合併時間 (秒)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | 稀疏單檔提交 vs 分段合併 |
| **峰值記憶體 (MB)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | 平均記憶體：`38.03 MB` vs `40.42 MB` |
| **精確 CPU 時間 (CPU·s)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | 透過 `psutil.cpu_times()` 測量 `user + system` |

```mermaid
xychart-beta
    title "10 輪配對本機迴路吞吐量 (MiB/s, 8 連線, 2 GiB 虛擬檔案)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "吞吐量 (MiB/s)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

<sub><i>長條圖：Radium（Candidate 1） · 折線圖：IDM · <code>*</code> 表示出現短暫 <code>&lt;50 MiB/s</code> 採樣點的 Radium 輪次（R2: 2 次、R4: 3 次、R5: 9 次、R8: 1 次；共 15 次，對比 Experiment D 的 42 次，SD <code>163.91 → 95.83 MiB/s</code>）。無停頓輪次（n=6）平均達 <code>611.22 MiB/s</code>，SD 為 <code>46.03 MiB/s</code>；同一顆 NVMe SSD 上裸 Win32 無緩衝寫入的 SD 仍達 <code>110.5 MiB/s</code>（<code>222.5–378.8 MiB/s</code>）。總開啟 HTTP 連線數（最大並發 8）：Radium 平均 <code>11.70</code>（<code>9–17</code>）對比 IDM 平均 <code>13.00</code>（<code>10–17</code>）。</i></sub>

> **測試環境與方法**
> - **硬體：** Intel Core i7-8565U (4C/8T) · 15.8 GiB 記憶體 · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **作業系統：** Microsoft Windows 11 Pro Build 26300
> - **測試工具：** `benchmarks/bench_server.py`（`--mode raw`，2 GiB 虛擬檔案，1 MiB 重用緩衝區） · 250 ms `psutil` 取樣 · 交替順序（奇數輪 `Radium→IDM`、偶數輪 `IDM→Radium`） · 冷卻等待至磁碟寫入 `< 5 MB/s` 且 `MsMpEng.exe < 15%`。

- **模擬廣域網路（單元驗證通過）：** `bench_server.py` 的 `--rate-limit-mbps` 為**單一連線限速**。在 **200 Mbps 總頻寬**（`25 Mbps × 8 連線 = 23.84 MiB/s`，40 ms 延遲）下，Candidate 1 實測達 **23.87 MiB/s（100.1%）**。
- **公開 HTTPS 驗證狀態：** GitHub Releases HTTP 206（`62,954,096` 位元組）**通過**（`rc=0`，`34.80 秒`，`1.73 MB/s`，外部路由存在波動）。Hetzner、OVH、公開 HTTPS 同時下載及公開 HTTPS 暫停／續傳因測試環境主機與網路故障而維持**未驗證**。
- **適用範圍：** 上述數據僅涵蓋受測本機迴路環境，並不主張於所有網路或儲存裝置上均全面超越 IDM。請參閱 [`benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md) 查看**完整 15 欄逐輪數據表**與停頓分析，並可使用 [`benchmarks/bench_realworld.py`](../../benchmarks/bench_realworld.py) 執行真實環境 HTTPS 基準測試（**8 連線 vs 128 連線**）。

<br>

<a id="high-performance-download-engine"></a>
## 高效能下載引擎

Radium 實作了一套受 [Brisk](https://github.com/BrisklyDev/brisk) 啟發的同處理序並發分段 HTTP/HTTPS 下載引擎，並加入自適應遲滯切分策略強化效率。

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

1. **下載前探測：** 發送位元組範圍請求以確認伺服器支援度、取得檔案總長並解析伺服器建議檔名。
2. **初始連線與擴展：** 建立初始連線；若伺服器支援位元組範圍，便動態擴展分段工作執行緒至設定上限（**預設 8，最高可解鎖至 128**）。
3. **自適應工作竊取與精細尾部切分：** 當工作執行緒完成負責區段後，會以 **`16 KiB` 尾部切分下限** 與自適應 **`64 MiB` 最大請求視窗** 切分剩餘最大區塊，消除收尾階段的慢速拖尾。
4. **兩級寫入預算與自適應 `STALL_GAPS`：** `GlobalWriteBudget` 平時維持 `32 MiB`，在 NTFS `FlushFileBuffers` 停頓期間透過 RAII 作用域守衛動態擴充至最高 `256 MiB`（以系統記憶體餘裕為上限）。各分段追蹤 `PauseForDiskWait` / `ResumeFromDiskWait`，並以 `max(2000 ms, 4 × longest_gap_ms)` 復原失效 Socket，避免在慢速磁碟上誤判。
5. **拒絕回應回滾與可攜 `.radpart.json` 交接：** 無效的子區段回應（`200 OK` / `416`）會乾淨回滾且零資料損毀。已完成區段記錄於 `<file>.part.radpart.json` 旁路清單，可跨資料夾或跨電腦無縫續傳。
6. **原子提交：** 下載區段寫入採 NTFS 稀疏儲存（`FSCTL_SET_SPARSE`）的獨立 `*.part` 檔案；當所有區段達 100% 時，原子重新命名為最終目標路徑。

最新實作與驗證狀態請參閱 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) 與 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md)。

<br>

<a id="bittorrent-downloads"></a>
## BitTorrent 下載

Radium 內建專屬強化的 **libtorrent-rasterbar（`2.1.3`）** BitTorrent 引擎，支援本機 `.torrent` 檔案與磁力連結：

- **完整現代協定堆疊：** 支援 BEP 9 磁力中繼資料擷取、BEP 52 v2/混合（`btmh`）種子、uTP 傳輸、MSE/PE 協定加密（`prefer_rc4=false`）、PEX、LSD、UPnP/NAT-PMP 連接埠對應與 IPv6。
- **安全性與引擎強化：** 強制執行 `validate_https_trackers`、libtorrent 2.x 內建 `ssrf_mitigation`、單一 IP 單一連線（`allow_multiple_connections_per_ip=false`）、`close_redundant_connections`、`strict_end_game_mode`，以及降低 NTFS 中繼資料異動的 `no_atime_storage`。
- **節點加速與控制：** BEP 19 HTTP WebSeeds（`AddWebSeedsToTask`）、去重 Tracker 正規化（`http` / `https` / `udp`）、單一種子分享率與做種時間上限（`SeedPolicy`），以及 O(log N) PeerGuardian P2P / CIDR IP 封鎖清單。
- **選擇性檔案樹與串流：** 互動式對話方塊呈現完整檔案階層，提供選擇性下載、循序預覽模式、種子建立與監控資料夾。
- **內嵌 WebUI 與 Torrent API：** 運作於連接埠 `8463` 的零相依、深色模式、防 XSS 網頁介面，支援配對碼驗證、即時節點群診斷（`/api/torrents/swarm`）、循序串流切換（`/api/torrents/sequential`）、IPFilter 狀態（`/api/torrents/ipfilter/status`）與 RSS 訂閱過濾（`/api/torrents/rss/filter`）。
- **強化輕量執行檔：** 編譯啟用 ASLR、HighEntropyVA、DEP、作業系統強制控制流程防護（`/guard:cf`）與 **Intel CET 硬體影子堆疊（`/CETCOMPAT`）**，封裝於僅 **16.54 MB** 的原生 Win32 執行檔中（0 個 PE 匯出、不含 PDB）。
- **當機復原：** 完整儲存快速續傳資料、持久 DHT 狀態與已驗證區塊位元組，重啟即可瞬間接續。

詳見 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) 與 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md)。

<br>

<a id="adaptive-stream-pipeline"></a>
## 自適應串流管線

針對 HLS、DASH、YouTube 或圖庫網站的媒體內容，Radium 結合 **原生 C++20 串流工作器（相容 `N_m3u8DL-RE`）** 與受監控執行的 `yt-dlp`、`FFmpeg`、`gallery-dl`：

- **原生 C++20 HLS/DASH 引擎：** 支援 `#EXT-X-BYTERANGE`（連續偏移量）、`#EXT-X-DISCONTINUITY`、逐區段 `#EXT-X-MAP`、**`VodProof` 變體識別續傳**（剔除臨時簽章參數，使簽章輪替後的網址依然能安全續傳）、限制於 `[1s, 10s]` 的直播 HLS 游標、`--skip-unavailable` 與故障關閉式 `BCrypt` AES-128-CBC 解密。
- **YouTube 強韌性與智慧排序：** 自動探索 `Deno > Node > Bun > QuickJS`，啟用 `--remote-components ejs:github`，串接本機 `bgutil` PO-token 提供者，嚴格落實實際網址 `expire=` 有效期限（60 秒偏移），並搭配 `plain_id` 安全防護依 HDR/DV、音訊語言／原音偏好及容器相容性（`MP4 → MKV` 回退）進行格式排序。
- **預覽代理與片段裁切：** 具權杖驗證的本機迴路 `StreamPrefetchHttpServer`，提供 **`.part` 磁碟尾部追蹤**、**32 MiB LRU 區塊快取** 與 `RewriteM3u8PlaylistUris()` 即時播放清單改寫；另內建 ISOBMFF `sidx` v0/v1 位元組範圍裁切器，可精準下載裁切後的 fMP4 片段。
- **後處理與受管輔助工具：** 自動處理章節、容器標籤、封面縮圖、純音訊轉檔（`mp3` / `m4a` / `opus` / `flac` / `wav`）、具注入跳脫保護的 k-匿名 SHA-256 **SponsorBlock** 掃描線 `FFMETADATA1` 章節合併，以及 `BCrypt` SHA-256 工具校驗與 `.old-N` Windows 鎖定執行檔原子替換。
- **工作物件沙箱與零憑證外洩：** 獨立處理序工作器皆執行於 Windows 工作物件（`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`）內，受 ACL 保護的暫時憑證檔會在結束時自動清除。
- **圖片畫廊：** 受控 `gallery-dl` 轉接器，強制套用 `http`/`https` 允許清單與 `--` 參數注入終止符。

串流管線目前範圍請見 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) 與 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md)。

不支援受 DRM 保護的串流；Radium 偵測到已識別的 DRM 訊號時會直接拒絕，而不會嘗試解密。

<br>

<a id="browser-integration"></a>
## 瀏覽器整合

Radium 內附簡潔輕量的 Manifest V3 擴充功能，相容 Google Chrome、Brave、Microsoft Edge 與 Mozilla Firefox。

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

- **擷取逾時安全放行與投遞不確定性語意：** 在 Chromium `onDeterminingFilename` 階段套用明確的 RPC `deadline`，確保桌面端不會彈出遲到的對話方塊；區分 `deliveryNotSent`（可安全重試／回退）與 `deliveryUncertain`（絕不重複下載），並於宿主缺席時套用 5 秒退避。
- **Cookie 與隱私紀律：** 精確限定 CHIPS `partitionKey.topLevelSite` Cookie 範圍，傳遞 `storeId`/`incognito` 旗標，於推測探測時強制執行 `SameSite=Strict` 與帳號鎖定防護，收集 `Set-Cookie` 標頭，並在嚴格 UTF-8 POST 驗證下保留 `content-type`（略過 `multipart/*`）。
- **深度媒體偵測與批次抓圖：** `MAIN` 世界掛鉤搭配 `Content-Type` 清單本文擷取（`mpegurl`/`dash+xml`）、`AttributionLedger`（`lockedByMse` 所有權追蹤）、頁內畫質清單 RPC `video.lookup`/`video.poll`（私密模式安全），以及遍歷 `<img>`、`srcset` 與開放 Shadow DOM 的 `extractAllPageImages()`。
- **零 localhost 暴露：** 全程僅透過 Native Messaging 橋接至依使用者 SID 隔離且受 ACL 保護的 Windows 具名管道（`\\.\pipe\Radium_IPC_<UserSID>`）。
- **Service Worker 重啟韌性：** 攔截下載前先等待 `chrome.storage.session` 還原完成，並透過 `chrome.downloads.onChanged` 清理已完成的紀錄。

詳見 [`docs/BROWSER_CAPTURE_PARITY.md`](../BROWSER_CAPTURE_PARITY.md) 與 [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md)。

<br>

<a id="under-the-hood"></a>
## 底層架構

```mermaid
flowchart TD
    Ext["瀏覽器擴充功能<br><i>(Manifest V3)</i>"] -->|stdio| NMH["Native Messaging Host<br><code>radium-nmh.exe</code>"]
    NMH -->|具名管道<br><code>Radium_IPC_&lt;SID&gt;</code>| IPC["IPC 伺服器<br><i>(JSON-RPC 2.0)</i>"]

    CLI["命令列介面 (CLI)<br>指定執行模式"] --> Ctrl
    IPC --> Ctrl["Download Controller<br><i>(核心協調器)</i>"]

    Ctrl <--> DB[("SQLite 3 資料庫<br><i>WAL 模式</i>")]
    Ctrl <--> UI["桌面介面<br><i>(Win32 / GDI)</i>"]
    Ctrl --> Engine["HTTP 分段引擎<br><i>(WinHTTP，並發 Range)</i>"]
    Ctrl --> Torrent["libtorrent-rasterbar<br><i>(BEP 52 v2, DHT, PEX, uTP)</i>"]
    Ctrl --> WorkerMgr["串流工作器管理員<br><i>(Windows Job Object)</i>"]
    Torrent --> Disk

    WorkerMgr --> N_M3U8["N_m3u8DL-RE<br><i>串流探測</i>"]
    WorkerMgr --> FFMPEG["FFmpeg<br><i>混流與驗證</i>"]

    Engine --> Disk[("本機儲存空間<br><i>原子提交</i>")]
    WorkerMgr --> Disk
```

### 核心設計原則
- **原生效率：** 以 MSVC 19.38+ 編譯（`/std:c++20`、`/permissive-`、`/W4`、`/WX`）。全系統 Unicode 處理：內部採用 UTF-8，Win32 邊界採用 `std::wstring`。
- **處理序隔離：** 網路串流與 FFmpeg 混流均隔離在 Windows 工作物件的子處理序中執行。即使串流解碼器當機，也絕不會造成桌面主程式閃退或破壞現有下載。
- **零幻覺狀態追蹤：** 下載進度、位元組偏移與活躍分段區間皆即時記錄於 SQLite。即使突發斷電，重啟後 Radium 也能完整復原分段對應表。
- **單一執行個體 Win32 IPC：** 當既有實例執行中時再次開啟 `radium.exe`，會自動還原並將現有視窗帶至前景。

詳見 [`docs/ARCHITECTURE_BOUNDARIES.md`](../ARCHITECTURE_BOUNDARIES.md) 與 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md)。

<br>

## 從原始碼建置

若要從原始碼編譯 Radium，請準備 **Windows 10 / 11**、**Visual Studio 2022**（使用 C++ 的桌面開發工作負載）與 **CMake 3.25 或更新版本**：

```powershell
git clone --recursive https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
# 需設定 VCPKG_ROOT 指向 vcpkg 安裝路徑（清單相依項目見 vcpkg.json：libtorrent, curl[http2,ssl]）
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

編譯完成的二進位檔案會輸出至 `build/radium-x64/Release/`。詳見 [`CMakePresets.json`](../../CMakePresets.json) 與 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md#2-build-systems-inventory)。

<br>

<a id="testing-and-verification"></a>
## 測試與驗證

Radium 具備完整的自動化 C++20 單元測試、核心測試、對抗測試、模糊測試與 JS 瀏覽器擴充功能測試套件：

| 測試套件 | 驗證結果 |
| :--- | :--- |
| `radium_unit_tests.exe`（含對抗、一致性與 Phase 0/1 套件 #97–#103） | **103 / 103 套件 PASSED** |
| `radium_core_tests.exe`（排程器、SQLite WAL、版面效能、推測接管） | **32 / 32 套件 PASSED** |
| `node tests/test_extension_detection.js` | **20 / 20 套件（29 / 29 邊界情境）PASSED** |
| libFuzzer 目標（`.github/workflows/fuzz.yml`） | **14 個目標** |
| `scripts/check_wiring.py` 死碼與呼叫點閘門（CI） | **掃描 189 個檔案（CI 強制阻擋；0 筆豁免）** |
| `scripts/check_translations.py` 翻譯一致性閘門（CI） | **24 語系 × 40 鍵值（0 缺失、0 多餘、0 預留位置不符）** |
| `scripts/check_docs_claims.py` 文件聲明驗證閘門（CI） | **已對照 `docs/REPO_TRUTH.md` 與 `benchmarks/RESULTS.md` 驗證** |

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

儲存庫包含 C++ 回歸、瀏覽器擴充功能與整合測試套件。請參閱以下稽核與驗證文件：
- [儲存庫事實稽核 (REPO_TRUTH.md)](../REPO_TRUTH.md)
- [範圍清冊 (SCOPE_LEDGER.md)](../SCOPE_LEDGER.md)
- [文件索引 (INDEX.md)](../INDEX.md)
- [Windows 發行工作流程](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## HTTP 伺服器相容性

Radium 僅會在伺服器確認傳回有效的 `206 Partial Content` 範圍回應後，才啟用分段下載；若伺服器不支援範圍請求，則採用單一連線。若後續分段請求回傳 `200 OK` 或無效範圍資料，Radium 會在寫入前拒絕該回應，並將尚未開始的區段交回以安全續傳。續傳會結合已儲存進度與遠端驗證器（若可用）；若遠端資源已變更，可能需要重新下載。實際支援度取決於伺服器與資源本身。

## 加入 Beta 測試

Radium 內建 **零遙測**，我們仰賴 Beta 測試者的真實環境回饋，協助強化跨 ISP、CDN 與瀏覽器的各種邊界情況。

- **討論與分享基準測試：** [GitHub Discussions](https://github.com/alve33/Radium-Download-Manager/discussions)
- **附帶診斷資訊回報錯誤：** 在 Radium 中開啟 **Help → Report Bug with Diagnostics**，即可產生去敏診斷 `.zip`（最近 5,000 行記錄、淨化後的 `host_policy.db` 與系統規格）並開啟預填好的 [錯誤回報表單](https://github.com/alve33/Radium-Download-Manager/issues/new?template=bug_report.yml)。

### 目前急需協助測試的項目
1. 在您的網路環境執行真實 HTTPS（TLS 1.3）基準測試，比較 **8 連線與 128 連線**：
   ```powershell
   python benchmarks/bench_realworld.py --rounds 3 --connections 8 128 --md-out realworld_report.md
   ```
2. 若遇到特定主機的 `tail_policy` 拖尾切分、`STALL_GAPS` 誤判復原或連線上限回歸問題，請附上 CDN／主機名稱與產生的診斷壓縮包回報。

<br>

## 參與貢獻

歡迎提出錯誤回報與目標明確的 Pull Request。貢獻前請先閱讀 [CONTRIBUTING.md](../../CONTRIBUTING.md)，並遵循 [AGENTS.md](../../AGENTS.md) 中的儲存庫指引。

<br>

<a id="license-and-credits"></a>
## 授權條款與致謝

Radium Download Manager 是採用 **Apache License, Version 2.0**（[Apache-2.0](../../LICENSE)）授權的開放原始碼軟體。

### 第三方元件
Radium 使用了 [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE)（MIT）、[FFmpeg](https://ffmpeg.org/)（LGPL）、[Microsoft WIL](https://github.com/microsoft/wil)（MIT）、[SQLite](https://www.sqlite.org/)（公有領域）與 [nlohmann/json](https://github.com/nlohmann/json)（MIT）。詳情請參閱 [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) 與 [`NOTICE`](../../NOTICE)。

<br>

<p align="center">
  <sub>Radium Download Manager · 專為 Windows 打造的高效能原生開源下載管理員。</sub><br>
  <sub>以 C++20 與 Win32 建構，採用 Apache-2.0 授權。</sub>
</p>
