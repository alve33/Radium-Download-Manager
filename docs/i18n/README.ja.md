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
