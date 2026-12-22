<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Radium Download Manager 公式ロゴ" width="128" height="128">
</p>

<p align="center">
  <picture>
    <img alt="Radium Download Manager" src="https://img.shields.io/badge/RADIUM-DOWNLOAD%20MANAGER-e03131?style=for-the-badge&logo=windows11&logoColor=white" height="42">
  </picture>
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <b>日本語</b> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>レガシーで肥大化した既存ツールを凌駕するために設計された、Windows 10 / 11 向けネイティブ C++20 ダウンロードマネージャー。</b><br>
  最大128接続のアダプティブ HTTP/HTTPS エンジン · libtorrent v1/v2 BitTorrent · ネイティブ HLS/DASH &amp; YouTube 動画パイプライン · localhost ポート不要の MV3 ブラウザ連携 · DoH / Windows Defender スキャン / LAN 引き継ぎ / CLI / MCP サーバー内蔵。<br>
  Electron のような肥大化は一切なし。ピーク RAM 平均 <b>41.78 MB</b> / 転送速度中央値 <b>574.62 MiB/s</b>（NTFS フラッシュあり・8接続・10ラウンドのループバック計測。SD <code>95.83 MiB/s</code>、目標 <code>&lt;50 MiB/s</code> 未達。<a href="#performance-benchmarks">詳細データを見る</a>）。<sub><i>エンジン単体ベンチマーク（128接続・ディスクフラッシュなし）: ピーク RAM 57.21 MB、387.59 MB/s。</i></sub>
</p>

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="最新リリース" src="https://img.shields.io/github/v/release/alve33/Radium-Download-Manager?style=flat-square"></a>
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Windows 向けダウンロード" src="https://img.shields.io/badge/Download-Windows%20x64%20(v2.2.1)-0078D4?style=flat-square&logo=windows11"></a>
  <img alt="言語: C++20" src="https://img.shields.io/badge/Language-ISO%20C%2B%2B20-00599C?style=flat-square&logo=c%2B%2B">
  <img alt="UI: ネイティブ Win32" src="https://img.shields.io/badge/UI-Native%20Win32-22c55e?style=flat-square">
  <img alt="拡張機能: Manifest V3" src="https://img.shields.io/badge/Extension-Manifest%20V3-eab308?style=flat-square&logo=googlechrome">
  <img alt="ライセンス: Apache-2.0" src="https://img.shields.io/badge/License-Apache--2.0-blue.svg?style=flat-square">
  <a href="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml"><img alt="Windows リリースビルド" src="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#quick-overview"><b>概要</b></a> ·
  <a href="#downloads--installation"><b>ダウンロード</b></a> ·
  <a href="#key-features"><b>主な機能</b></a> ·
  <a href="#light-and-dark-themes"><b>テーマ</b></a> ·
  <a href="#multilingual-interface"><b>多言語対応</b></a> ·
  <a href="#performance-benchmarks"><b>IDM とのベンチマーク比較</b></a> ·
  <a href="#high-performance-download-engine"><b>ダウンロードエンジン</b></a> ·
  <a href="#bittorrent-downloads"><b>BitTorrent</b></a> ·
  <a href="#adaptive-stream-pipeline"><b>ストリームパイプライン</b></a> ·
  <a href="#browser-integration"><b>ブラウザ連携</b></a> ·
  <a href="#under-the-hood"><b>アーキテクチャ</b></a> ·
  <a href="#testing-and-verification"><b>テストと検証</b></a> ·
  <a href="#license-and-credits"><b>ライセンスとクレジット</b></a>
</p>

<br>

<p align="center">
  <img src="../../docs/images/readme/radium-main-window.png" alt="アクティブな分割ダウンロード、転送速度、カテゴリフィルターを表示する Radium Download Manager のメインウィンドウ" width="100%">
  <br>
  <sub>Radium のメインウィンドウ：Deep Charcoal ダークテーマ、リアルタイムの分割進捗バー、速度・サイズのテレメトリ表示、カテゴリフィルターを備えています。</sub>
</p>

<br>

## 実装状況とスコープ概要

以下に記載するすべての仕様・数値は [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) および [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) に直接対応しています（`scripts/check_docs_claims.py` により CI で検証済み）。

- **リリース済みのコアエンジン機能:** 最大128接続の HTTP/HTTPS エンジン（`16 KiB` テール分割、2段階 NTFS 書き込み予算、ポータブルな `.radpart.json` レジューム）、DoH（RFC 8484）、Windows Defender スキャン（`MpCmdRun.exe`）、スタンドアロン CLI（`radium-cli.exe`）、選択的 ZIP 展開および外部アーカイバ連携、スケジューラ＆デュアル・トークンバケット帯域制限、WCAG-AA 準拠の10テーマ、24言語のオフライン UI ロケール。
- **リリース済みのブラウザ連携機能:** ACL 制限付き Windows 名前付きパイプ（`radium-nmh.exe`、localhost ポート不使用）で通信する Chromium MV3 拡張機能（Chrome、Brave、Edge）。*（Firefox 向け一時アドオンは `manifest.firefox.json` で配線済み — 詳細は [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md) を参照してください。）*
- **リリース済みの Torrent 機能:** `libtorrent-rasterbar` 2.1.3 による BitTorrent v1 および v2/ハイブリッド（`btmh` / BEP 52）対応。BEP 9 マグネットリンク、BEP 19 WebSeeds、uTP、MSE/PE、PEX/LSD、共有比・シード時間制限、IP ブロックリストをサポート。
- **リリース済みのストリーム機能:** ネイティブ C++20 HLS/DASH ワーカー（`BYTERANGE`、`DISCONTINUITY`、`VodProof` レジューム、クランプ済みライブカーソル、フェイルクローズ AES-128）。
- **ロードマップ機能（計画中／未リリース）:** ヘッジレーシング（`tail_policy.hpp` でポリシー検証済み、本番では無効）、サイト別ルールのフル UI エディタ（バックエンドのヘッダーフィルタリングは `site_rule_engine.hpp` に実装済み）、`GalleryDownloader` の本番ディスパッチ、および aria2 WebSocket プッシュ通知。
- **外部サブシステム:** `libtorrent-rasterbar`、`yt-dlp`、`FFmpeg`、`gallery-dl`、`N_m3u8DL-RE`（詳細は [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) および [`NOTICE`](../../NOTICE) を参照）。
- **非対応:** DRM 復号、TeraBox、テレメトリ／クラウドアカウント、および aria2 の `addTorrent` / `addMetalink` / `shutdown` / `forceShutdown` / `changePosition` / `changeUri`。

> LAN 引き継ぎ、MCP サーバー（`--mcp`）、aria2 RPC、リモート Web UI、Torrent WebUI、プレビュープロキシ／メニュー連携、MEGA エンジン、Debrid 連携、リンクグラバー、サイトグラバーなどの機能はコードベース上に**配線済み（wired）**であり、より広範な実環境での検証を進めています（[`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md#2-wired-but-not-fully-proven) を参照）。

<br>

<a id="quick-overview"></a>
## クイック概要

Radium は、重くて広告だらけの従来ツールを置き換えるために作られた、軽量・高速な Windows 10 / 11 向けダウンロードマネージャーです。マルチ接続による高速ファイルダウンロードと、ブラウザからのワンクリック動画取得・ストリーム多重化（muxing）をひとつに統合しています。

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ ネイティブの高速性</h3>
      Electron による肥大化はゼロ。純粋な C++20 と Win32、Direct2D/GDI で書かれており、数ミリ秒で起動しメモリ消費を低く一定に保ちます（NTFS フラッシュあり・8接続・10ラウンドのループバック転送でピーク RAM 中央値 41.97 MB、エンジン単体ベンチマーク 128接続・ディスクフラッシュなしで 57.21 MB）。詳細は <a href="../../benchmarks/RESULTS.md">benchmarks/RESULTS.md</a> をご覧ください。
    </td>
    <td width="25%" valign="top">
      <h3>🔀 128ワーカー適応型エンジン</h3>
      1〜128接続まで動的にスケールし、初期均等分割、<code>16 KiB</code> テール分割、重複なしのテール引き継ぎ（<code>tail_policy.hpp</code>。ヘッジレーシングポリシーは検証済み・本番未有効）、機密ヘッダーフィルタリング（<code>site_rule_engine.hpp</code>。サイト別ルール UI は計画中）、NTFS フラッシュ時の2段階書き込み予算（<code>32 MiB → 256 MiB</code>）、セグメント単位の <code>disk_wait</code> 一時停止、適応型 <code>STALL_GAPS</code> デッドソケット復旧、DoH キャッシュ、再起動をまたいで7日間減衰する SQLite <code>host_policy</code> 接続上限、機密情報を除去した耐久性の高い <code>.radpart.json</code> 保存／復元ハンドオフを備えています。
    </td>
    <td width="25%" valign="top">
      <h3>🌐 堅牢なブラウザキャプチャ</h3>
      Chrome、Brave、Edge、Firefox 向けの MV3 拡張機能。ACL 制限付き Windows 名前付きパイプで通信し、localhost ポートを一切開きません。キャプチャ期限のフェイルオープン、配信不確実性セマンティクス、CHIPS / シークレットモード / POST 転送、<code>AttributionLedger</code>、<code>Set-Cookie</code> 収集、<code>video.lookup/poll</code>、ページ内画像の一括取得に対応します。
    </td>
    <td width="25%" valign="top">
      <h3>🎬 プロ仕様の動画 &amp; BitTorrent</h3>
      ネイティブ C++20 HLS/DASH ワーカー（<code>VodProof</code> レジューム、<code>BYTERANGE</code>、<code>DISCONTINUITY</code>、クランプ済みライブカーソル、フェイルクローズ AES-128）、<code>sidx</code> バイト範囲クリップスライサー、SponsorBlock <code>FFMETADATA1</code>、HDR・言語優先ランキング、<code>gallery-dl</code>、<code>.part</code> プレビュープロキシ、さらに <b>libtorrent-rasterbar</b>（BEP 52 v2、uTP、MSE/PE、WebSeeds、IP ブロックリスト）を統合しています。
    </td>
  </tr>
</table>

<br>

<a id="downloads--installation"></a>
## ダウンロードとインストール

最新の公開リリースは **[v2.2.1](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.1)** です。

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-x64-2.2.1.exe">
    <img alt="Windows 10/11 (x64) 向けダウンロード" src="https://img.shields.io/badge/Download%20for%20Windows%2010%2F11%20(x64)-v2.2.1%20Standard%20Installer-0078D4?style=for-the-badge&logo=windows11&logoColor=white" height="46">
  </a>
</p>

<p align="center">
  <sub>Windows 10 / 11 x64 向け推奨インストーラー — Radium 本体、ストリームワーカー（N_m3u8DL-RE &amp; FFmpeg）、Native Messaging Host、MV3 ブラウザ拡張アセットをすべて同梱しています。</sub>
</p>

<details>
<summary><b>上級者向け・ポータブルパッケージ</b>（ARM64、ポータブル ZIP、Core、MSIX、チェックサム）</summary>

| パッケージ | アーキテクチャ | 形式 | 説明 |
| :--- | :---: | :---: | :--- |
| **Radium Portable Full** | x64 | [ZIP アーカイブ](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-x64-Full.zip) | N_m3u8DL-RE および FFmpeg ストリームワーカー同梱のポータブル版 |
| **Radium Portable Core** | x64 | [ZIP アーカイブ](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-x64-Core.zip) | コア構成（ストリームツールは別途用意が必要） |
| **Radium Core Installer** | x64 | [セットアップ (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-x64-Core-2.2.1.exe) | ストリーム用バイナリを含まない軽量インストーラー |
| **Radium Installer (ARM64)** | ARM64 | [セットアップ (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-ARM64-2.2.1.exe) | Windows 10 / 11 on ARM 向けネイティブインストーラー |
| **Radium Portable Full (ARM64)** | ARM64 | [ZIP アーカイブ](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-ARM64-Full.zip) | ARM64 用ストリームツール同梱のポータブル版 |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.1) | 未署名のストア対応 MSIX パッケージ（信頼済み証明書またはストアが必要） |
| **Browser Extension (Manual ZIP)** | クロスブラウザ | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/radium-extension.zip) | Chrome、Brave、Edge、Firefox 向けスタンドアロン Manifest V3 拡張機能 |

公開されているすべてのリリースバイナリの暗号学的チェックサムは [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/SHA256SUMS.txt) で確認できます。

</details>

> [!NOTE]
> ### 🧩 ブラウザ拡張機能の登録
> Windows インストーラーは、MV3 拡張アセットを `%LOCALAPPDATA%\Radium\extension\` に自動配置し、Native Messaging Host マニフェスト（`com.radium.nmh.json` および Chrome / Edge / Brave / Firefox 用のブラウザ別エイリアス）を登録したうえで、Chromium 外部拡張レジストリキー（`HKCU\Software\Google\Chrome\Extensions\<ID>` および Edge / Brave の対応キー）を書き込みます。
>
> **ポータブル版の場合:** ポータブルフォルダ内から `scripts\register-native-messaging.ps1` を一度実行して Native Messaging Host を登録してください。
>
> *ブラウザポリシーに関する注意:* Windows 版の最新 Chrome / Edge では、Chrome ウェブストア・Edge アドオンやエンタープライズポリシー外のレジストリ経由によるパッケージ化されていない外部拡張の読み込みが制限されています。再起動後に拡張機能が自動で有効にならない場合は、`chrome://extensions` → **デベロッパー モード** → **パッケージ化されていない拡張機能を読み込む** から `%LOCALAPPDATA%\Radium\extension\` を一度読み込んでください（Firefox の場合は `about:debugging#/runtime/this-firefox` から `manifest.firefox.json` を指定）。

<br>

<a id="key-features"></a>
## 主な機能

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-new-download-dialog.png" alt="ファイルメタデータのプリフライト調査、カテゴリ自動判定、ディスク空き容量計算を表示する Radium の新規ダウンロードダイアログ" width="100%">
      <br>
      <sub>プリフライト調査、保存先選択、ディスク容量チェックを備えた即時ダウンロード追加ダイアログ。</sub>
      <h3>スマートインターセプト &amp; プリフライト調査</h3>
      ブラウザ拡張機能、クリップボード URL 監視、手動入力のいずれから開始された場合でも、帯域を割り当てる前にリクエストを検証します。
      <br><br>
      <b>主な機能:</b>
      <ul>
        <li>プリフライトヘッダー検査（<code>HEAD</code> / <code>Range</code>）および RFC 5987 / 6266 ファイル名デコード</li>
        <li>ドライブの空き容量リアルタイム計算と安全なディスク事前確保</li>
        <li>動的なストリーム品質選択（最高画質、映像のみ、音声のみ）</li>
        <li>パストラバーサル対策（<code>..</code> および NTFS 代替データストリーム <code>:</code> を除去）</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-add-torrent-dialog.png" alt="選択的ファイルツリー、サイズ確認、ピース検証オプションを表示する Radium の Torrent 追加ダイアログ" width="100%">
      <br>
      <sub>選択的ファイルツリー、メタデータ検査、必要ディスク容量の見積もりを備えたネイティブ Torrent 追加ダイアログ。</sub>
      <h3>libtorrent-rasterbar BitTorrent（v1 &amp; v2/ハイブリッド）</h3>
      `.torrent` ファイルやマグネットリンクを直接追加できます。メタデータを解析してファイル階層を表示し、必要なファイルだけを選んで高度なスウォーム制御でダウンロードできます。
      <br><br>
      <b>主な機能:</b>
      <ul>
        <li>BEP 9 マグネットメタデータ、BEP 52 v2/ハイブリッド Torrent、uTP、MSE/PE 暗号化、PEX、LSD、UPnP/NAT-PMP、IPv6</li>
        <li>BEP 19 HTTP WebSeeds（<code>AddWebSeedsToTask</code>）、トラッカー正規化、永続 DHT / 高速レジューム</li>
        <li>Torrent ごとの共有比・シード時間制限と O(log N) PeerGuardian P2P / CIDR IP ブロックリスト</li>
        <li>対話的なファイルツリー選択、シーケンシャル再生モード、Torrent 作成、監視フォルダ</li>
      </ul>
    </td>
  </tr>
  <tr>
    <td colspan="2" valign="top">
      <img src="../../docs/images/readme/radium-settings-dialog.png" alt="接続数上限、カテゴリ別保存先、プロキシ設定、ブラウザ連携ステータスを表示する Radium の設定センター" width="100%">
      <br>
      <sub>包括的な設定センター：同時接続数、カテゴリ別フォルダ振り分け、プロキシ設定、ブラウザ IPC ステータスを一元管理。</sub>
      <h3>詳細なカスタマイズとネイティブなシステム統合</h3>
      転送挙動を細部まで調整できます。同時接続数上限（1〜128）、グローバル速度制限、ファイル種別ごとのデフォルト保存先、プロキシ経路（直接接続、システム設定、手動、PAC）、暗号化 DNS-over-HTTPS、アーカイブパスワードリスト、ブラウザ連携ルールを設定可能です。
    </td>
  </tr>
</table>

### コアサブシステムのハードニング

- **暗号化 DNS とネットワークプライバシー:** RFC 8484 JSON 準拠の DNS-over-HTTPS リゾルバ（Cloudflare、Google、Quad9、カスタム HTTPS）を内蔵。厳格な `A`/`AAAA` レコード検証、オーバーフロー防止、上限 512 エントリの TTL キャッシュを備えています。
- **リンクグラバー・クラウドホスト・Debrid:** ホスト別グループ化とカテゴリ自動分類を備えたマルチ URL クリップボード／HTML 一括グラバー。Google Drive 大容量ファイルのダイレクトバイパス正規化、Gofile、MediaFire、Rapidgator、ネイティブ MEGA エンジン、Debrid（Real-Debrid、AllDebrid、Premiumize、TorBox、Mega-Debrid）、Click'n'Load 2 に対応。
- **ダウンロードスケジュールと帯域制御:** 決定論的なローカル開始／終了時間枠、リトライバックオフ、オフライン経過時間帯の自動整合、キュー完了後アクション（`SLEEP` / `SHUTDOWN`）、HTTP・FTP・BitTorrent 横断のデュアル・トークンバケット帯域制限を搭載。
- **アーカイブ展開とダウンロード後自動化:** 選択的 ZIP 展開・プレビュー、Windows Job Object 下での `7-Zip` / `NanaZip` / `PeaZip` 監視実行（保存済みパスワードリストを標準入力経由のみで試行、フェイルファスト・最大 64 回）、安全なインプレース展開プランニング、Windows ごみ箱への削除（`SHFileOperationW`）。
- **サイトグラバー:** 探索深度（1〜5）およびページ数上限付きの有界 BFS クローラー。HTML/CSS リンク抽出、リダイレクト後のベース URL 伝播、プライベート／ループバック／マルチキャスト宛先に対する厳格な SSRF 防御を実装。
- **ウイルススキャンと整合性検証:** ダウンロード完了後の Windows Defender（`MpCmdRun.exe`）スキャン（厳格失敗モード `av_strict_mode` 対応）、`BCrypt` SHA-256 バイナリ検証、および 13 個の libFuzzer ターゲット。
- **リモート操作・LAN 引き継ぎ・CLI・AI (MCP):** 認証付きリモート Web UI（`Bearer` / 定数時間 `Radium-Sig`）、同一 LAN 内のデバイス間 **Send to Device**（`POST /api/v1/handoff` + UDP `RDM1` 検出ビーコン）、aria2 JSON-RPC、AI アシスタント向け stdio MCP サーバー、IDM 互換スイッチ（`/d /p /f /n /a /s /q`）を備えたスタンドアロン `radium-cli.exe`。
- **期限切れリンク復旧とミラー:** ダウンロードリンクの有効期限が切れても、ブラウザから再取得すれば同一ファイルであることを検証したうえで既存タスクをそのまま再開します。追加ミラー URL も使用前にコンテンツサンプリングで検証します。
- **ネイティブ MEGA エンジン:** ブラウザのタブや外部ツール不要で、レジューム対応の MEGA ファイル・フォルダダウンロードをネイティブ実行します。
- **プライバシー重視（テレメトリなし）:** テレメトリ、アナリティクス、アカウント登録は一切ありません。通信先はダウンロード元ホスト、指定した DNS リゾルバ、および明示的に要求した更新・ツールサーバーのみです。
- **ロードマップに関する補足:** SponsorBlock パススルー、リンクグラバーダイアログ、テーマプリセットピッカー、LAN ペアリング、Debrid UX、デスクトッププレビューメニュー連携（`IDM_CTX_PREVIEW_DOWNLOAD` → `DownloadController::GetPreviewUrl`）はコードベースに配線済みです。ヘッジレーシング（ポリシー検証済み・本番無効）、サイト別ルールのフル UI、および `GalleryDownloader` のディスパッチは [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) にて計画中／一部実装として管理されています。TeraBox には対応していません。

<br>

<a id="light-and-dark-themes"></a>
## ライト＆ダークテーマ

Radium は Windows 10 / 11 に最適化されたライトテーマとダークテーマの双方をファーストクラスでサポートしています。明るい日中の環境でも暗所での作業でも、テーブルグリッドから進捗インジケータ、設定モーダルに至るまで UI 全体が違和感なく調和します。

<p align="center">
  <img src="../../docs/images/readme/radium-main-window-light.png" alt="ネイティブ Win32 スタイルのクリーンなライト外観を表示する Radium Download Manager メインウィンドウ（ライトモード）" width="100%">
  <br>
  <sub><b>ライトモード UI:</b> 適応コントラスト、角丸コントロール、瞬時のテーマ切り替えを備えた明るく見やすい外観。</sub>
</p>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>☀️ ライトモード</h3>
      <ul>
        <li><b>ビジュアル設計:</b> 清潔感と高いコントラストを備えたホワイトキャンバス（<code>#FFFFFF</code>）に、明るいニュートラルサーフェス（<code>#F5F7F9</code>）と控えめな区切り線（<code>#E1E8ED</code>）を採用。</li>
        <li><b>プライマリアクセント:</b> 選択状態、フォーカスハイライト、進行ゲージに洗練されたスカイブルー（<code>#168BCB</code>）を使用。</li>
        <li><b>タイポグラフィ:</b> WCAG AAA 基準の視認性を満たすディープチャコール文字（<code>#202124</code>）とスレート系サブメタデータ（<code>#656B73</code>）。</li>
        <li><b>Windows ネイティブテーマ連携:</b> Windows <code>Explorer</code> テーマコントロールおよび軽量な半透明ガラスアクセントとシームレスに統合。</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <h3>🌙 ダークモード</h3>
      <ul>
        <li><b>ビジュアル設計:</b> 深みのあるスレートキャンバス（<code>#0F172A</code> / <code>#161618</code>）に、立体感のあるネイビーサーフェス（<code>#1E293B</code> / <code>#28282E</code>）を組み合わせ。</li>
        <li><b>プライマリアクセント:</b> Radium らしいコーラルレッド（<code>#FF4757</code>）に加え、ストリームバッジにはセレスティアルバイオレット（<code>#8B5CF6</code>）を配色。</li>
        <li><b>タイポグラフィ:</b> 夜間でも目が疲れにくい鮮明なオフホワイト文字（<code>#F8FAFC</code>）と落ち着いたスレート系サブラベル（<code>#94A3B8</code>）。</li>
        <li><b>Windows ネイティブテーマ連携:</b> <code>DarkMode_Explorer</code> コントロールスタイル、ダークウィンドウフレーム、繊細なエッジライティングを完全適用。</li>
      </ul>
    </td>
  </tr>
</table>

### 動的テーマ切り替え・WCAG-AA 準拠の10プリセット・システム連動
- **厳選された10種類の内蔵プリセット:** `Radium Dark`、`Radium Light`、`Classic Win32`、`High Contrast`、`Metro Blue`、`Fluent Slate`、`Emerald`、`Aero Glass`、`Nord`、`Solarized Dark`。すべてのプリセットで、ウィンドウ背景・サーフェス背景の双方に対し **WCAG AA（`>= 4.5:1`）** の文字コントラスト比を検証済みです（`src/ui/design/theme_presets.hpp`）。
- **システム連動（`system`）:** Windows の個人用設定レジストリ（`AppsUseLightTheme`）を自動監視し、システム全体のアプリテーマに追従します。Windows 側のテーマを変更すると、再起動なしで Radium にも即座に反映されます。
- **明示的モード固定と永続化:** ツールバーや設定画面から好みのテーマをいつでも固定でき、選択内容は即時保存され再起動後も維持されます。

<br>

<a id="multilingual-interface"></a>
## 多言語インターフェース

Radium は世界中のユーザーに向けて設計段階から国際化（i18n）を組み込んでいます。ISO 標準の言語カタログとオフライン翻訳リソースを Win32 デスクトップアプリ本体にネイティブ統合しており、外部ネットワークへの依存はありません。

> [!NOTE]
> **README の翻訳言語数とアプリ UI の対応言語数の違い:**
> リポジトリの保守性を保つため、GitHub 用の完全なドキュメントは **12の主要 README 言語**（ページ上部のセレクタから切替可能）で提供しています。一方で **Radium デスクトップアプリ本体** には、**24のネイティブ言語・文字体系** の UI カタログを内蔵しています。

### 主な多言語機能
- **設定画面からの即時切替:** **設定センター**（`General` タブ）またはサイドバーの言語項目から、アプリの言語を即座に切り替えられます。
- **ネイティブ文字表記:** すべての言語を固有の文字体系（例：*日本語*、*한국어*、*العربية*、*Русский*）で表示するため、自分の言語を迷わず見つけられます。
- **即時反映と設定の永続化:** 言語を変更すると UI 全体が動的に更新され、再起動後も設定が保持されます。
- **システムロケールの自動判定:** 初回起動時に `GetUserDefaultLocaleName` を参照し、Windows の表示言語に合わせて自動で言語を選択します。
- **完全オフライン・自己完結:** 翻訳文字列はローカルの JSON カタログ（`translations/desktop.json`）から直接読み込まれ、未翻訳キーがある場合は英語にフォールバックします。
- **文字体系と Unicode への完全対応:** 内部処理は UTF-8、Win32 境界は `std::wstring` による ISO C++20 ネイティブ Unicode パイプラインを採用し、アラビア語（`ar-SA`）やペルシア語（`fa-IR`）向けの右から左（RTL）レイアウトにも対応しています。

<br>

<a id="performance-benchmarks"></a>
## パフォーマンスベンチマーク

> **Radium は平均 550.18 MiB/s・中央値 574.62 MiB/s（IDM は平均 200.39 MiB/s）。ループバック 10/10 戦全勝、4/10 ラウンドでストール発生。スループット SD は 95.83 MiB/s（`<50 MiB/s` 目標未達）。**

Radium（**Candidate 1**: Experiment D + `WaitForMultipleObjects` によるアウトオブオーダー完了回収）と **Internet Download Manager（IDM）** を **交互実行のペア計測 10 ラウンド** で比較しました（`http://127.0.0.1:8080/test_2gb.bin`、仮想 **2 GiB / 2,147,483,648 バイト**、**同時8接続**、各ラウンド前にストレージおよび Defender のクールダウンを実施）。両アプリとも **10/10** でバイト検証に合格しています。

| 指標 | Radium（平均 / 中央値） | IDM（平均 / 中央値） | Radium ばらつき（SD / IQR） | 備考 |
| :--- | ---: | ---: | ---: | :--- |
| **スループット (MiB/s)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | 最小 `349.34` · 最大 `694.23`（SD `<50` 未達） |
| **完了時間（実時間, 秒）** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | 転送 + マージ（平均 3.85 秒 + 0.18 秒） |
| **マージ時間 (秒)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | スパース単一ファイルコミット vs パート結合 |
| **ピーク RAM (MB)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | 平均 RAM: `38.03 MB` vs `40.42 MB` |
| **実 CPU 時間 (CPU·s)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | `psutil.cpu_times()` の `user + system` |

```mermaid
xychart-beta
    title "10ラウンド交互ループバック計測スループット (MiB/s, 8接続, 2 GiB 仮想ファイル)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "スループット (MiB/s)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

<sub><i>棒グラフ: Radium（Candidate 1） · 折れ線グラフ: IDM · <code>*</code> は一時的な <code>&lt;50 MiB/s</code> の落ち込みが発生した Radium のラウンドを示します（R2: 2回、R4: 3回、R5: 9回、R8: 1回。合計 15 回 vs Experiment D の 42 回、SD <code>163.91 → 95.83 MiB/s</code>）。ストールなしのラウンド（n=6）は平均 <code>611.22 MiB/s</code>、SD <code>46.03 MiB/s</code> でした。同一 NVMe SSD での純粋な Win32 非バッファ書き込みでも依然として SD <code>110.5 MiB/s</code>（<code>222.5–378.8 MiB/s</code>）のばらつきが生じています。開いた総 HTTP 接続数（同時最大8）: Radium 平均 <code>11.70</code>（<code>9–17</code>） vs IDM 平均 <code>13.00</code>（<code>10–17</code>）。</i></sub>

> **計測環境と手順**
> - **ハードウェア:** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **OS:** Microsoft Windows 11 Pro Build 26300
> - **ハーネス:** `benchmarks/bench_server.py`（`--mode raw`、2 GiB 仮想ファイル、1 MiB 再利用バッファ） · 250 ms 間隔 `psutil` サンプリング · 交互順序（奇数回 `Radium→IDM`、偶数回 `IDM→Radium`） · ディスク書き込み `< 5 MB/s` かつ `MsMpEng.exe < 15%` になるまでクールダウン待機。

- **疑似 WAN（単体検証済み）:** `bench_server.py` の `--rate-limit-mbps` は**接続ごと**の上限です。合計 **200 Mbps**（`25 Mbps × 8 接続 = 23.84 MiB/s`、遅延 40 ms）の環境で、Candidate 1 は **23.87 MiB/s（100.1%）** を記録しました。
- **公開 HTTPS の検証状況:** GitHub Releases の HTTP 206（`62,954,096` バイト）は **合格**（`rc=0`、`34.80 秒`、`1.73 MB/s`、外部経路の変動あり）。Hetzner、OVH、公開 HTTPS の同時ダウンロード、公開 HTTPS の一時停止／再開については、テスト環境のホスト・ネットワーク障害のため**未検証**です。
- **適用範囲:** これらの数値は検証したローカルループバック環境に限定された結果であり、あらゆるネットワークやストレージ環境で IDM より常に高速であることを主張するものではありません。全ラウンドの **15列詳細テーブル** とストール分析は [`benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md) を、実環境の HTTPS ベンチマーク（**8接続 vs 128接続**）の実行には [`benchmarks/bench_realworld.py`](../../benchmarks/bench_realworld.py) を参照してください。

<br>

<a id="high-performance-download-engine"></a>
## 高性能ダウンロードエンジン

Radium は [Brisk](https://github.com/BrisklyDev/brisk) に着想を得たインプロセスの並列分割 HTTP/HTTPS ダウンロードエンジンを実装し、さらに適応型ヒステリシス分割ポリシーで強化しています。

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

1. **プリフライト調査:** バイト範囲リクエストを送信して Range 対応の有無を確認し、コンテンツ長とサーバー提示ファイル名を取得します。
2. **初期接続とスケーリング:** まず初期接続を開き、サーバーがバイト範囲取得に対応していれば設定された上限までセグメントワーカーを段階的に増やします（**デフォルト 8、最大 128 まで解放可能**）。
3. **適応型ワークスティーリング＆微細テール分割:** ワーカーが担当範囲を終えると、残り最大のブロックを **`16 KiB` のテール分割下限** と適応型 **`64 MiB` 最大リクエストウィンドウ** で分割し、終盤の遅延（ストラグラー）を抑え込みます。
4. **2段階書き込み予算＆適応型 `STALL_GAPS`:** `GlobalWriteBudget` は通常時 `32 MiB` を維持し、NTFS の `FlushFileBuffers` によるストール発生時には RAII スコープガード経由で最大 `256 MiB`（システム RAM の余裕上限まで）へ動的拡張します。各セグメントが `PauseForDiskWait` / `ResumeFromDiskWait` を追跡し、`max(2000 ms, 4 × longest_gap_ms)` によって低速ディスクでの誤検知を避けつつデッドソケットを復旧します。
5. **不正応答ロールバック＆ポータブル `.radpart.json` ハンドオフ:** 不正な部分範囲応答（`200 OK` / `416`）はデータ破損なしで安全にロールバックされます。完了済み範囲は `<file>.part.radpart.json` サイドカーマニフェストとして保存され、フォルダ間や別 PC へ移してもそのまま再開可能です。
6. **アトミックコミット:** ダウンロード中の各セグメントは、スパース NTFS ストレージ（`FSCTL_SET_SPARSE`）上の独立した `*.part` ファイルへ書き込まれ、全セグメントが 100% に達した時点で最終ファイルパスへアトミックにリネームされます。

現在の実装および検証状況の詳細は [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) と [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) を参照してください。

<br>

<a id="bittorrent-downloads"></a>
## BitTorrent ダウンロード

Radium は、ローカルの `.torrent` ファイルとマグネットリンク向けに専用ハードニングを施した **libtorrent-rasterbar（`2.1.3`）** エンジンを内蔵しています。

- **最新プロトコルスタック:** BEP 9 マグネットメタデータ取得、BEP 52 v2/ハイブリッド（`btmh`）Torrent、uTP トランスポート、MSE/PE プロトコル暗号化（`prefer_rc4=false`）、PEX、LSD、UPnP/NAT-PMP ポートマッピング、IPv6 に完全対応。
- **セキュリティとエンジンハードニング:** `validate_https_trackers`、libtorrent 2.x 組み込みの `ssrf_mitigation`、同一 IP あたり単一接続（`allow_multiple_connections_per_ip=false`）、`close_redundant_connections`、`strict_end_game_mode`、および NTFS メタデータ負荷を抑える `no_atime_storage` を適用。
- **スウォーム高速化と制御:** BEP 19 HTTP WebSeeds（`AddWebSeedsToTask`）、重複排除付きトラッカー正規化（`http` / `https` / `udp`）、Torrent ごとの共有比・シード時間制限（`SeedPolicy`）、O(log N) の PeerGuardian P2P / CIDR IP ブロックリスト。
- **選択的ファイルツリー＆ストリーミング:** 対話ダイアログで全ファイル階層を表示し、選択ダウンロード、シーケンシャルプレビューモード、Torrent 作成、監視フォルダを利用できます。
- **組み込み WebUI と Torrent API:** ポート `8463` で動作する依存ゼロ・ダークモード・XSS 対策済み WebUI を内蔵。ペアリングコード認証、ライブスウォーム診断（`/api/torrents/swarm`）、シーケンシャル再生切替（`/api/torrents/sequential`）、IPFilter 状態確認（`/api/torrents/ipfilter/status`）、RSS フィードフィルタリング（`/api/torrents/rss/filter`）に対応。
- **ハードニング済み軽量バイナリ:** ASLR、HighEntropyVA、DEP、OS 強制 Control Flow Guard（`/guard:cf`）、および **Intel CET ハードウェアシャドウスタック（`/CETCOMPAT`）** を有効化してビルドされた **16.54 MB** のネイティブ Win32 実行ファイル（PE エクスポート 0、PDB 非同梱）。
- **クラッシュリカバリ:** 高速レジュームデータ、永続 DHT 状態、検証済みピースビットフィールドをクリーンに保存し、再起動直後から即座に再開できます。

詳細は [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) および [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) を参照してください。

<br>

<a id="adaptive-stream-pipeline"></a>
## アダプティブストリームパイプライン

HLS、DASH、YouTube、画像ギャラリーなどのメディアに対して、Radium は **ネイティブ C++20 ストリームワーカー（`N_m3u8DL-RE` 互換）** と、監視下で実行する `yt-dlp`・`FFmpeg`・`gallery-dl` を組み合わせて処理します。

- **ネイティブ C++20 HLS/DASH エンジン:** `#EXT-X-BYTERANGE`（累積オフセット）、`#EXT-X-DISCONTINUITY`、セグメント単位の `#EXT-X-MAP`、**`VodProof` バリアント識別レジューム**（一時的な署名パラメータを除去して署名更新後の URL でも安全に再開）、`[1s, 10s]` クランプ済みライブ HLS カーソル、`--skip-unavailable`、およびフェイルクローズ `BCrypt` AES-128-CBC 復号をサポート。
- **YouTube 耐障害性とスマートランキング:** `Deno > Node > Bun > QuickJS` を自動検出し、`--remote-components ejs:github` を有効化。ローカル `bgutil` PO トークンプロバイダとの連携、実 URL の `expire=` TTL（60秒スキュー）強制、`plain_id` 安全ガード付きでの HDR/DV・音声言語／オリジナル優先・コンテナ互換性（`MP4 → MKV` フォールバック）ランキングを実行します。
- **プレビュープロキシ＆クリップ切り出し:** **`.part` ディスクテイリング**、**32 MiB LRU チャンクキャッシュ**、`RewriteM3u8PlaylistUris()` によるリアルタイムプレイリスト書き換えを備えたトークン認証ループバック `StreamPrefetchHttpServer` に加え、トリミング済み fMP4 ダウンロード向けの ISOBMFF `sidx` v0/v1 バイト範囲クリップスライサーを搭載。
- **後処理とマネージドヘルパー:** チャプター自動付与、コンテナメタデータ、カバーサムネイル、音声のみ変換（`mp3` / `m4a` / `opus` / `flac` / `wav`）、インジェクションエスケープ済みの k-匿名 SHA-256 **SponsorBlock** スイープライン `FFMETADATA1` チャプター統合、および `.old-N` による Windows ロック済み実行ファイルのアトミック置換と `BCrypt` SHA-256 ツール検証。
- **Job Object サンドボックスと認証情報漏洩防止:** アウトオブプロセスワーカーは Windows Job Object（`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`）内で動作し、ACL 制限付きの一時認証ファイルは終了時に確実に削除されます。
- **画像ギャラリー:** 厳格な `http`/`https` 許可リストと `--` フラグインジェクション終端を備えた監視付き `gallery-dl` アダプター。

ストリームパイプラインの現在のスコープについては [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) および [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) を参照してください。

DRM 保護されたストリームには対応していません。Radium は既知の DRM シグナリングを検出した場合、復号を試みず処理を拒否します。

<br>

<a id="browser-integration"></a>
## ブラウザ連携

Radium は Google Chrome、Brave、Microsoft Edge、Mozilla Firefox に対応した、シンプルで軽量な Manifest V3 拡張機能を同梱しています。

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

- **キャプチャ期限フェイルオープン＆配信不確実性セマンティクス:** 明示的な RPC `deadline` 付きで Chromium の `onDeterminingFilename` を保留するため、デスクトップ側で遅れてダイアログが開くことがありません。`deliveryNotSent`（安全にリトライ／フォールバック可能）と `deliveryUncertain`（ダウンロードを重複させない）を厳密に区別し、ホスト不在時は 5 秒のバックオフを行います。
- **Cookie とプライバシー制御:** CHIPS の `partitionKey.topLevelSite` Cookie を適切にスコープし、`storeId` / `incognito` フラグを引き継ぎます。投機的プローブには `SameSite=Strict` およびアカウントロック対象サイトのガードを適用し、`Set-Cookie` ヘッダーを収集。さらに致命的エラー検出付きの UTF-8 POST 検証で `content-type` を保持します（`multipart/*` はスキップ）。
- **高度なメディア検出と一括取得:** `MAIN` ワールドフックと `Content-Type` マニフェスト本体キャプチャ（`mpegurl` / `dash+xml`）、`AttributionLedger`（`lockedByMse` 所有権追跡）、ページ内画質一覧を取得する `video.lookup` / `video.poll` RPC（プライベートモード安全）、および `<img>`・`srcset`・オープン Shadow DOM を走査する `extractAllPageImages()` を備えています。
- **localhost ポート露出ゼロ:** 通信はすべて Native Messaging 経由でユーザー単位の ACL 制限付き Windows 名前付きパイプ（`\\.\pipe\Radium_IPC_<UserSID>`）にブリッジされます。
- **Service Worker 再起動への耐性:** `chrome.storage.session` の復元完了を待ってからダウンロードを捕捉し、完了済みレコードは `chrome.downloads.onChanged` で確実にクリーンアップします。

詳細は [`docs/BROWSER_CAPTURE_PARITY.md`](../BROWSER_CAPTURE_PARITY.md) および [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md) を参照してください。

<br>

<a id="under-the-hood"></a>
## 内部アーキテクチャ

```mermaid
flowchart TD
    Ext["ブラウザ拡張機能<br><i>(Manifest V3)</i>"] -->|stdio| NMH["Native Messaging Host<br><code>radium-nmh.exe</code>"]
    NMH -->|Named Pipe<br><code>Radium_IPC_&lt;SID&gt;</code>| IPC["IPC サーバー<br><i>(JSON-RPC 2.0)</i>"]

    CLI["コマンドライン (CLI)<br>各種実行モード"] --> Ctrl
    IPC --> Ctrl["Download Controller<br><i>(コアオーケストレーター)</i>"]

    Ctrl <--> DB[("SQLite 3 ストア<br><i>WAL モード</i>")]
    Ctrl <--> UI["デスクトップ UI<br><i>(Win32 / GDI)</i>"]
    Ctrl --> Engine["HTTP セグメントエンジン<br><i>(WinHTTP・並列レンジ)</i>"]
    Ctrl --> Torrent["libtorrent-rasterbar<br><i>(BEP 52 v2, DHT, PEX, uTP)</i>"]
    Ctrl --> WorkerMgr["ストリームワーカー管理<br><i>(Windows Job Object)</i>"]
    Torrent --> Disk

    WorkerMgr --> N_M3U8["N_m3u8DL-RE<br><i>ストリーム解析</i>"]
    WorkerMgr --> FFMPEG["FFmpeg<br><i>多重化・検証</i>"]

    Engine --> Disk[("ローカルストレージ<br><i>アトミックコミット</i>")]
    WorkerMgr --> Disk
```

### コア設計原則
- **ネイティブ効率:** MSVC 19.38 以降（`/std:c++20`、`/permissive-`、`/W4`、`/WX`）でコンパイル。内部は UTF-8、Win32 API 境界は `std::wstring` による一貫した Unicode 処理を行います。
- **プロセス分離:** ネットワークストリーミングと FFmpeg 多重化は Windows Job Object 内の別プロセスで分離実行されます。ストリームデコーダがクラッシュしても、デスクトップアプリ本体が落ちたり既存ダウンロードが破損したりすることはありません。
- **厳密な状態永続化:** ダウンロード進捗、バイトオフセット、アクティブなセグメント分割状態はリアルタイムで SQLite に記録されます。電源断が発生しても、再起動時にセグメントマップを復元できます。
- **シングルインスタンス Win32 IPC:** すでに起動中の状態で `radium.exe` を再実行すると、既存ウィンドウが自動的に復元され前面に表示されます。

詳細は [`docs/ARCHITECTURE_BOUNDARIES.md`](../ARCHITECTURE_BOUNDARIES.md) および [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) を参照してください。

<br>

## ソースからのビルド

Radium をソースからビルドするには、**Windows 10 / 11**、**Visual Studio 2022**（C++ によるデスクトップ開発ワークロード）、および **CMake 3.25 以降** が必要です。

```powershell
git clone --recursive https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
# vcpkg インストール先を指す VCPKG_ROOT が必要です（マニフェスト依存は vcpkg.json: libtorrent, curl[http2,ssl]）
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

ビルドされたバイナリは `build/radium-x64/Release/` に出力されます。詳細は [`CMakePresets.json`](../../CMakePresets.json) および [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md#2-build-systems-inventory) を参照してください。

<br>

<a id="testing-and-verification"></a>
## テストと検証

Radium は自動化された C++20 ユニットテスト、コアテスト、敵対的テスト、ファジング、および JS ブラウザ拡張テストスイートによって裏付けられています。

| スイート | 検証結果 |
| :--- | :--- |
| `radium_unit_tests.exe`（敵対的テスト、パリティ、Phase 0/1 スイート #97–#103 を含む） | **103 / 103 スイート PASSED** |
| `radium_core_tests.exe`（スケジューラ、SQLite WAL、レイアウト性能、投機的ハンドオフ） | **32 / 32 スイート PASSED** |
| `node tests/test_extension_detection.js` | **20 / 20 スイート（29 / 29 エッジシナリオ）PASSED** |
| libFuzzer ターゲット（`.github/workflows/fuzz.yml`） | **14 ターゲット** |
| `scripts/check_wiring.py` デッドコード＆呼び出し元ゲート（CI） | **189 ファイル走査（CI でブロッキング、許可リスト 0 件）** |
| `scripts/check_translations.py` 翻訳パリティゲート（CI） | **24 ロケール × 40 キー（欠落 0、余剰 0、プレースホルダ不一致 0）** |
| `scripts/check_docs_claims.py` ドキュメント整合性ゲート（CI） | **`docs/REPO_TRUTH.md` および `benchmarks/RESULTS.md` と照合済み** |

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

リポジトリには C++ リグレッション、ブラウザ拡張、統合テストスイートが含まれています。監査・検証ドキュメントは以下を参照してください：
- [リポジトリ実態監査 (REPO_TRUTH.md)](../REPO_TRUTH.md)
- [スコープ台帳 (SCOPE_LEDGER.md)](../SCOPE_LEDGER.md)
- [ドキュメント一覧 (INDEX.md)](../INDEX.md)
- [Windows リリースワークフロー](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## HTTP サーバー互換性

Radium は、サーバーが有効な `206 Partial Content` 範囲応答を返すことを確認できた場合にのみ分割ダウンロードを使用します。Range 要求に非対応の場合は単一接続でダウンロードします。途中の範囲リクエストで `200 OK` や不正な範囲データが返った場合、書き込み前にその応答を破棄し、未処理範囲を安全な継続処理へ差し戻します。レジューム時は保存済み進捗と利用可能なリモートバリデータを使用し、リモート側でファイルが変更されていた場合は必要に応じて最初から再取得します。対応状況はサーバーおよびリソース側の仕様に依存します。

## ベータテストへの参加

Radium には**テレメトリが一切含まれていない**ため、多様な ISP・CDN・ブラウザ環境におけるエッジケースを潰していくうえで、ベータテスターの皆さんからの実環境フィードバックが不可欠です。

- **ディスカッション＆ベンチマーク共有:** [GitHub Discussions](https://github.com/alve33/Radium-Download-Manager/discussions)
- **診断情報付きでのバグ報告:** Radium の **Help → Report Bug with Diagnostics** を開くと、機密情報をマスクした診断用 `.zip`（直近 5,000 行のログ、サニタイズ済み `host_policy.db`、システム構成）が生成され、入力済みの [バグ報告フォーム](https://github.com/alve33/Radium-Download-Manager/issues/new?template=bug_report.yml) が起動します。

### 現在テストにご協力いただきたい項目
1. ご自身の回線環境で **8接続 vs 128接続** を比較する実環境 HTTPS（TLS 1.3）ベンチマークを実行してみてください：
   ```powershell
   python benchmarks/bench_realworld.py --rounds 3 --connections 8 128 --md-out realworld_report.md
   ```
2. 特定のホストにおける `tail_policy` のストラグラー分割、`STALL_GAPS` の誤復旧、接続上限のリグレッションなどを確認された場合は、CDN／ホスト名と生成した診断バンドルを添えてご報告ください。

<br>

## コントリビューション

バグ報告や焦点の絞られたプルリクエストを歓迎します。作業前に [CONTRIBUTING.md](../../CONTRIBUTING.md) をお読みいただき、[AGENTS.md](../../AGENTS.md) に記載されたリポジトリガイドラインに従ってください。

<br>

<a id="license-and-credits"></a>
## ライセンスとクレジット

Radium Download Manager は **Apache License, Version 2.0**（[Apache-2.0](../../LICENSE)）のもとで公開されているオープンソースソフトウェアです。

### サードパーティコンポーネント
Radium は [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE)（MIT）、[FFmpeg](https://ffmpeg.org/)（LGPL）、[Microsoft WIL](https://github.com/microsoft/wil)（MIT）、[SQLite](https://www.sqlite.org/)（パブリックドメイン）、および [nlohmann/json](https://github.com/nlohmann/json)（MIT）を使用しています。詳細は [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) および [`NOTICE`](../../NOTICE) をご覧ください。

<br>

<p align="center">
  <sub>Radium Download Manager · Windows 向け高性能ネイティブ・オープンソース・ダウンロードマネージャー。</sub><br>
  <sub>C++20 と Win32 で構築。Apache-2.0 ライセンス。</sub>
</p>
