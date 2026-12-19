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
