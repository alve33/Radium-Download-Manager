<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Radium Download Manager ロゴ" width="112" height="112">
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <b>日本語</b> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Windows 10 / 11 向けネイティブ C++20 高速ダウンロードマネージャー</b><br>
  最大128接続のアダプティブ HTTP/HTTPS エンジン · libtorrent v1/v2 BitTorrent · ネイティブ HLS/DASH &amp; YouTube 動画パイプライン · MV3 ゼロ localhost ブラウザ連携 · DoH / Windows Defender スキャン / LAN 引き継ぎ / CLI / MCP サーバー内蔵。
</p>

## 主な特徴

- **ネイティブ高速・軽量設計:** Electron 不使用。純粋な ISO C++20 / Win32 で開発され、数GB転送時でもピークメモリは約 18〜22 MB。
- **128接続アダプティブ HTTP エンジン:** 均等初期分割、`16 KiB` テール分割、重複バイトなしのテール引き継ぎ (`tail_policy.hpp`)、予算付きヘッジ競合ポリシー、サイト別ルール (`site_rule_engine.hpp`)、2段階書き込み予算 (`32 MiB → 256 MiB`)、セグメント別 `disk_wait` 計測、適応型 `STALL_GAPS` 復旧、DoH キャッシュ、SQLite スキーマ v3 (`host_policy`)、および `.radpart.json` のアトミック保存/読み込み引き継ぎ。
- **強化されたブラウザキャプチャ (MV3):** Chrome / Brave / Edge / Firefox に対応。ACL 制限付き Windows 名前付きパイプ (localhost ポート不使用) で通信し、キャプチャ期限フェイルオープン、配信不確実性セマンティクス、CHIPS / シークレット / POST 転送、`AttributionLedger`、`Set-Cookie` 収集、`video.lookup/poll` を備えます。
- **動画・ストリーム & BitTorrent:** ネイティブ C++20 HLS/DASH ワーカー (`VodProof` レジューム、`BYTERANGE`、`DISCONTINUITY`、AES-128)、`sidx` クリップ切り出し、SponsorBlock `FFMETADATA1`、HDR/言語ランキング、`gallery-dl`、`.part` プレビュープロキシ (`DownloadController::GetPreviewUrl`)、および **libtorrent-rasterbar** (BEP 52 v2、uTP、MSE/PE、WebSeeds、IP ブロックリスト)。
- **セキュリティ & 自動化:** Windows Defender ポストダウンロードスキャン (strict モード対応)、Job Object 分離、リモートコントロール (`POST /api/v1/handoff` トークン検証強化)、aria2 JSON-RPC、IDM 互換 CLI スイッチ (`/d /p /f /n /a /s /q`)、リンクグラバー (`ClassifyUrlsForGrabber`)。

## テストと検証

| スイート | 結果 |
| :--- | :--- |
| `radium_unit_tests.exe` (スイート #97〜#103 を含む) | **103 / 103 PASSED** |
| `radium_core_tests.exe` | **32 / 32 PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 (28 エッジシナリオ) PASSED** |
| libFuzzer ターゲット (`.github/workflows/fuzz.yml`) | **13 ターゲット** |
| `scripts/check_wiring.py` 配線チェック | **187 ファイル走査 (未配線 8)** |

## ダウンロード・ソースビルド

最新リリースは [GitHub Releases](https://github.com/alve33/Radium-Download-Manager/releases/latest) から入手できます。ブラウザ拡張機能は [`extension/`](../../extension/) を手動で読み込みます。

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

## ライセンス

[Apache License 2.0](../../LICENSE)。詳細は [`README.md`](../../README.md) および [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) を参照してください。

## 最新 BitTorrent テクノロジーとセキュリティ強化

Radium は最新かつ強化された **libtorrent-rasterbar (`2.1.3`)** エンジンを搭載しています：

- **最新プロトコルスタック:** BEP 9、BEP 52（v2/ハイブリッド `btmh`）、uTP、RC4 非優先の MSE/PE 暗号化、DHT、PEX、LSD、UPnP/NAT-PMP、IPv6。
- **エンジンのハードニング:** `validate_https_trackers`、組み込み `ssrf_mitigation`、同一 IP からの多重接続制限、`close_redundant_connections`、`strict_end_game_mode`、`no_atime_storage`。
- **組み込み WebUI と API:** ポート `8463` で動作する依存ゼロのダークモード WebUI（ペアリング認証、スウォーム診断 `/api/torrents/swarm`、シーケンシャル再生 `/api/torrents/sequential`、IPFilter 状態、RSS フィルタ `/api/torrents/rss/filter`）。
- **軽量・高セキュリティなバイナリ:** ASLR、HighEntropyVA、DEP、Control Flow Guard（`/guard:cf`）、**Intel CET シャドウスタック（`/CETCOMPAT`）** を有効化した **16.54 MB** のネイティブ Win32 実行ファイル（PE エクスポート 0、PDB 同梱なし）。

## Performance Benchmarks (Radium vs IDM)

10 alternating rounds on a local HTTP 206 loopback server (`2 GiB / 2,147,483,648 bytes`, **8 concurrent connections**, zero ISP bottleneck, sampled every 250 ms via `psutil`):

| Round | Radium MB/s | IDM MB/s | Radium Time (s) | IDM Time (s) | Radium Merge (s) | IDM Merge (s) | Radium Peak RAM (MB) | IDM Peak RAM (MB) | Radium Avg CPU % | IDM Avg CPU % |
| :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 385.73 | 236.25 | 5.31 | 8.72 | 1.15 | 2.43 | 37.23 | 42.69 | 133.8 | 101.9 |
| 2 | 151.70 | 266.02 | 13.52 | 7.74 | 1.51 | 2.45 | 37.13 | 42.80 | 62.5 | 101.9 |
| 3 | 171.32 | 269.92 | 12.00 | 7.62 | 0.96 | 3.79 | 37.53 | 43.38 | 72.0 | 92.1 |
| 4 | 152.74 | 273.28 | 13.44 | 7.53 | 2.23 | 10.02 | 37.57 | 44.35 | 62.4 | 61.9 |
| 5 | 284.80 | 266.43 | 7.28 | 7.73 | 1.87 | 3.58 | 37.85 | 45.32 | 91.5 | 92.8 |
| 6 | 158.25 | 273.98 | 12.95 | 7.52 | 0.74 | 3.08 | 37.45 | 46.23 | 69.3 | 96.8 |
| 7 | 150.98 | 276.52 | 13.58 | 7.44 | 0.92 | 9.55 | 37.51 | 47.51 | 57.5 | 61.6 |
| 8 | 315.96 | 271.60 | 6.52 | 7.58 | 1.78 | 9.45 | 37.71 | 48.25 | 94.6 | 63.5 |
| 9 | 254.40 | 265.49 | 8.06 | 7.75 | 1.37 | 4.55 | 37.28 | 49.22 | 101.0 | 86.5 |
| 10 | 179.04 | 252.23 | 11.45 | 8.16 | 1.83 | 8.97 | 38.07 | 44.23 | 68.7 | 69.5 |
| **AVG** | **220.49** | **265.17** | **10.41** | **7.78** | **1.44** | **5.79** | **37.53** | **45.40** | **81.3** | **82.9** |

- **Peak RAM:** **37.53 MB** (Radium) vs **45.40 MB** (IDM) — **−17.3%** (Radium wins 10/10)
- **Merge Time:** **1.44 s** (Radium) vs **5.79 s** (IDM) — **4.02× faster** (Radium wins 10/10)
- **Total Time (Download + Merge):** **11.85 s** (Radium) vs **13.57 s** (IDM)

See [`../../benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md).

## Performance Benchmarks (Radium vs IDM)

9 completed alternating paired rounds on a local HTTP 206 loopback server (`2 GiB / 2,147,483,648 bytes`, **8 concurrent connections**, zero ISP bottleneck, sampled every 250 ms via `psutil`):

| Round | Radium MB/s | IDM MB/s | Radium Time (s) | IDM Time (s) | Radium Merge (s) | IDM Merge (s) | Radium Peak RAM (MB) | IDM Peak RAM (MB) | Radium Avg CPU % | IDM Avg CPU % |
| :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 168.99 | 162.21 | 12.12 | 12.69 | 1.00 | 4.09 | 63.22 | 42.73 | 44.2 | 88.8 |
| 2 | 142.75 | 212.91 | 14.39 | 9.67 | 2.04 | 2.94 | 63.46 | 43.52 | 39.5 | 101.5 |
| 3 | 156.31 | 218.77 | 13.11 | 9.41 | 1.48 | 11.40 | 63.39 | 44.49 | 47.9 | 61.7 |
| 4 | 363.19 | 221.60 | 5.64 | 9.28 | 1.52 | 3.69 | 62.46 | 45.19 | 81.1 | 98.2 |
| 5 | 157.89 | 243.60 | 12.98 | 8.45 | 1.75 | 8.29 | 63.77 | 46.23 | 46.5 | 70.6 |
| 6 | 204.77 | 218.78 | 10.02 | 9.41 | 0.87 | 4.18 | 62.45 | 47.29 | 42.6 | 96.3 |
| 7 | 149.88 | 152.42 | 13.67 | 13.50 | 1.22 | 9.83 | 61.40 | 48.27 | 42.3 | 74.7 |
| 8 | 256.25 | 203.55 | 8.00 | 10.11 | 1.16 | 10.23 | 63.74 | 43.27 | 75.0 | 68.9 |
| 9 | 293.03 | 234.76 | 7.00 | 8.77 | 1.82 | 3.43 | 63.35 | 41.71 | 68.9 | 100.7 |
| **AVG** | **210.34** | **207.62** | **10.77** | **10.14** | **1.43** | **6.45** | **63.03** | **44.74** | **54.3** | **84.6** |

- **Raw Speed:** **210.34 MB/s** avg (**363.19 MB/s** peak) vs IDM's **207.62 MB/s** avg (**243.60 MB/s** peak)
- **Merge Time:** **1.43 s** (Radium) vs **6.45 s** (IDM) — **4.51× faster** (Radium wins 9/9)
- **Total Time (Download + Merge):** **12.20 s** (Radium) vs **16.59 s** (IDM)
- **Avg CPU:** **54.3%** (Radium) vs **84.6%** (IDM) — **−35.8%**

See [`../../benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md).

## Performance Benchmarks (Radium vs IDM)

10 alternating paired rounds on a local HTTP 206 loopback server (`2 GiB / 2,147,483,648 bytes`, **8 concurrent connections**, zero ISP bottleneck, sampled every 250 ms via `psutil`):

| Round | Radium MB/s | IDM MB/s | Radium Time (s) | IDM Time (s) | Radium Merge (s) | IDM Merge (s) | Radium Peak RAM (MB) | IDM Peak RAM (MB) | Radium Avg CPU % | IDM Avg CPU % |
| :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 315.27 | 233.66 | 6.50 | 8.81 | 0.82 | 13.85 | 130.86 | 44.81 | 96.6 | 54.7 |
| 2 | 124.87 | 250.43 | 16.66 | 8.22 | 0.46 | 2.62 | 128.63 | 45.02 | 38.7 | 99.1 |
| 3 | 106.43 | 251.34 | 19.38 | 8.19 | 0.43 | 4.37 | 129.30 | 45.68 | 38.0 | 85.5 |
| 4 | 128.30 | 261.73 | 16.09 | 7.86 | 0.36 | 3.44 | 128.35 | 48.16 | 40.0 | 93.6 |
| 5 | 107.76 | 270.82 | 19.08 | 7.59 | 0.43 | 2.69 | 131.38 | 47.62 | 41.2 | 99.7 |
| 6 | 139.95 | 272.01 | 14.64 | 7.56 | 0.28 | 2.52 | 127.83 | 48.67 | 54.5 | 99.8 |
| 7 | 119.33 | 272.38 | 17.19 | 7.56 | 0.63 | 4.75 | 129.12 | 49.82 | 39.6 | 82.5 |
| 8 | 175.79 | 280.95 | 11.66 | 7.33 | 0.31 | 9.84 | 129.71 | 50.63 | 50.8 | 60.8 |
| 9 | 158.08 | 273.86 | 13.00 | 7.52 | 0.24 | 6.06 | 131.21 | 51.62 | 63.7 | 77.2 |
| 10 | 225.31 | 277.85 | 9.09 | 7.41 | 0.42 | 2.41 | 132.25 | 53.07 | 60.5 | 100.9 |
| **AVG** | **160.11** | **264.50** | **14.33** | **7.80** | **0.44** | **5.26** | **129.86** | **48.51** | **52.4** | **85.4** |

- **Merge Time:** **0.44 s** (Radium) vs **5.26 s** (IDM) — **11.95× faster** (Radium wins 10/10)
- **Avg CPU:** **52.4%** (Radium) vs **85.4%** (IDM) — **−38.6%**
- **Peak Speed:** **315.27 MB/s** (Radium) vs **280.95 MB/s** (IDM)

See [`../../benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md).
