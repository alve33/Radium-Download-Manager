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
