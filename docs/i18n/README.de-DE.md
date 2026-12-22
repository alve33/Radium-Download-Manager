<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Offizielles Logo von Radium Download Manager" width="128" height="128">
</p>

<p align="center">
  <picture>
    <img alt="Radium Download Manager" src="https://img.shields.io/badge/RADIUM-DOWNLOAD%20MANAGER-e03131?style=for-the-badge&logo=windows11&logoColor=white" height="42">
  </picture>
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <b>Deutsch</b> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Nativer C++20-Download-Manager für Windows 10 / 11 – entwickelt, um veraltete und aufgeblähte Alternativen hinter sich zu lassen.</b><br>
  Adaptive HTTP/HTTPS-Engine mit bis zu 128 Verbindungen · BitTorrent v1/v2 via libtorrent · Native HLS/DASH- &amp; YouTube-Videopipeline · MV3-Browser-Erfassung ohne Localhost-Ports · Integriertes DoH, Defender-Scan, LAN-Übergabe, CLI &amp; MCP-Server.<br>
  Kein Electron-Ballast. <b>41.78 MB</b> durchschnittlicher Peak-RAM / <b>574.62 MiB/s</b> Median-Geschwindigkeit (10-Runden-Loopback-Benchmark mit 8 Verbindungen und NTFS-Flush; SD <code>95.83 MiB/s</code>, Ziel <code>&lt;50 MiB/s</code> nicht erreicht; siehe <a href="#performance-benchmarks">vollständige Messwerte</a>). <sub><i>Isolierter Engine-Benchmark (128 Verbindungen, ohne Disk-Flush): 57.21 MB Peak-RAM, 387.59 MB/s.</i></sub>
</p>

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Aktuelle Version" src="https://img.shields.io/github/v/release/alve33/Radium-Download-Manager?style=flat-square"></a>
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Für Windows herunterladen" src="https://img.shields.io/badge/Download-Windows%20x64%20(v2.2.1)-0078D4?style=flat-square&logo=windows11"></a>
  <img alt="Sprache: C++20" src="https://img.shields.io/badge/Language-ISO%20C%2B%2B20-00599C?style=flat-square&logo=c%2B%2B">
  <img alt="Oberfläche: Natives Win32" src="https://img.shields.io/badge/UI-Native%20Win32-22c55e?style=flat-square">
  <img alt="Erweiterung: Manifest V3" src="https://img.shields.io/badge/Extension-Manifest%20V3-eab308?style=flat-square&logo=googlechrome">
  <img alt="Lizenz: Apache-2.0" src="https://img.shields.io/badge/License-Apache--2.0-blue.svg?style=flat-square">
  <a href="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml"><img alt="Windows-Release-Build" src="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#quick-overview"><b>Überblick</b></a> ·
  <a href="#downloads--installation"><b>Downloads</b></a> ·
  <a href="#key-features"><b>Funktionen</b></a> ·
  <a href="#light-and-dark-themes"><b>Themes</b></a> ·
  <a href="#multilingual-interface"><b>Sprachen</b></a> ·
  <a href="#performance-benchmarks"><b>Benchmarks vs. IDM</b></a> ·
  <a href="#high-performance-download-engine"><b>Download-Engine</b></a> ·
  <a href="#bittorrent-downloads"><b>BitTorrent</b></a> ·
  <a href="#adaptive-stream-pipeline"><b>Stream-Pipeline</b></a> ·
  <a href="#browser-integration"><b>Browser-Erfassung</b></a> ·
  <a href="#under-the-hood"><b>Architektur</b></a> ·
  <a href="#testing-and-verification"><b>Verifizierung</b></a> ·
  <a href="#license-and-credits"><b>Lizenz &amp; Danksagung</b></a>
</p>

<br>

<p align="center">
  <img src="../../docs/images/readme/radium-main-window.png" alt="Hauptfenster von Radium Download Manager mit aktiven segmentierten Downloads, Übertragungsraten und Kategoriefiltern" width="100%">
  <br>
  <sub>Das Hauptfenster von Radium: Deep-Charcoal-Dunkeltheme, segmentierte Fortschrittsbalken in Echtzeit, Geschwindigkeits- und Größenanzeige sowie Kategoriefilter.</sub>
</p>

<br>

## Status &amp; Funktionsumfang

Alle Angaben unten entsprechen unmittelbar [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) und [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) (automatisch geprüft durch `scripts/check_docs_claims.py`).

- **Ausgelieferte Kern-Engine-Funktionen:** HTTP/HTTPS-Engine mit 128 Verbindungen (`16 KiB` Tail-Splitting, zweistufiges NTFS-Schreibbudget, portables `.radpart.json`-Resume), DoH (RFC 8484), Windows-Defender-Scan (`MpCmdRun.exe`), eigenständige CLI (`radium-cli.exe`), selektive ZIP-Extraktion und externe Entpacker, Zeitplaner &amp; Dual-Token-Bucket-Bandbreitenbegrenzer, 10 WCAG-AA-Themes sowie 24 Offline-UI-Sprachen.
- **Ausgelieferte Browser-Erfassung:** Chromium-MV3-Erweiterung (Chrome, Brave, Edge) über ACL-geschützte Windows Named Pipes (`radium-nmh.exe`, keine Localhost-Ports). *(Temporäre Firefox-Add-on-Unterstützung ist über `manifest.firefox.json` angebunden – siehe [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).)*
- **Ausgelieferte Torrent-Funktionen:** BitTorrent v1 und v2/Hybrid (`btmh` / BEP 52) via `libtorrent-rasterbar` 2.1.3 mit BEP-9-Magnet-Links, BEP-19-WebSeeds, uTP, MSE/PE, PEX/LSD, Share-Ratio-/Seed-Zeit-Limits und IP-Blockliste.
- **Ausgelieferte Stream-Funktionen:** Nativer C++20-HLS/DASH-Worker (`BYTERANGE`, `DISCONTINUITY`, `VodProof`-Resume, begrenzter Live-Cursor, Fail-Closed-AES-128).
- **Roadmap (geplant / noch nicht ausgeliefert):** Hedged Racing (Richtlinie in `tail_policy.hpp` getestet, produktiv deaktiviert), vollständiger UI-Editor für seitenspezifische Regeln (Backend-Header-Filterung existiert in `site_rule_engine.hpp`), Produktiv-Dispatch für `GalleryDownloader` sowie aria2-WebSocket-Push-Benachrichtigungen.
- **Eingebundene Drittanbieter-Subsysteme:** `libtorrent-rasterbar`, `yt-dlp`, `FFmpeg`, `gallery-dl` und `N_m3u8DL-RE` (siehe [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) und [`NOTICE`](../../NOTICE)).
- **Nicht unterstützt:** DRM-Entschlüsselung, TeraBox, Telemetrie/Cloud-Konten sowie die aria2-Methoden `addTorrent`/`addMetalink`/`shutdown`/`forceShutdown`/`changePosition`/`changeUri`.

> Weitere Funktionen wie LAN-Übergabe, MCP-Server (`--mcp`), aria2-RPC, Remote-Web-UI, Torrent-WebUI, Vorschau-Proxy/Menüanbindung, MEGA-Engine, Debrid-Integrationen, Link-Grabber und Site-Grabber sind in der Codebasis **verdrahtet** und befinden sich in breiterer Praxisvalidierung (siehe [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md#2-wired-but-not-fully-proven)).

<br>

<a id="quick-overview"></a>
## Kurzüberblick

Radium ist ein schlanker, pfeilschneller Download-Manager für Windows 10 / 11, der schwerfällige, werbeüberladene Alternativen ersetzt. Er vereint schnelle Multi-Connection-Downloads mit Ein-Klick-Videoerfassung im Browser und Stream-Muxing.

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ Native Geschwindigkeit</h3>
      Kein Electron-Ballast. Vollständig in C++20 mit Win32 und Direct2D/GDI geschrieben. Startet in Millisekunden und hält den Speicherbedarf eng begrenzt (41.97 MB Median Peak-RAM bei 10-Runden-Loopback-Transfers mit 8 Verbindungen und NTFS-Flush; 57.21 MB im isolierten Engine-Benchmark mit 128 Verbindungen ohne Disk-Flush). Siehe <a href="../../benchmarks/RESULTS.md">benchmarks/RESULTS.md</a>.
    </td>
    <td width="25%" valign="top">
      <h3>🔀 Adaptive 128-Worker-Engine</h3>
      Skaliert von 1 bis 128 Verbindungen mit gleichmäßiger Erstaufteilung, <code>16 KiB</code> Tail-Splitting, duplikatfreier Tail-Übernahme (<code>tail_policy.hpp</code>; Hedged-Racing-Richtlinie getestet, produktiv noch deaktiviert), Filterung sensibler Header (<code>site_rule_engine.hpp</code>; vollständige seitenspezifische UI-Regeln geplant), zweistufigem Schreibbudget (<code>32 MiB → 256 MiB</code> bei NTFS-Flushes), segmentweiser <code>disk_wait</code>-Pause, adaptiver <code>STALL_GAPS</code>-Wiederherstellung toter Sockets, DoH-Cache, persistenten SQLite-<code>host_policy</code>-Limits (überstehen Neustarts mit 7-Tage-Abklingzeit) und bereinigter <code>.radpart.json</code>-Zustandsübergabe.
    </td>
    <td width="25%" valign="top">
      <h3>🌐 Gehärtete Browser-Erfassung</h3>
      MV3-Erweiterung für Chrome, Brave, Edge und Firefox über ACL-geschützte Windows Named Pipes (keine Localhost-Ports). Bietet Fail-Open bei Erfassungs-Timeouts, Delivery-Uncertainty-Semantik, CHIPS-/Inkognito-/POST-Übergabe, <code>AttributionLedger</code>, <code>Set-Cookie</code>-Erfassung, <code>video.lookup/poll</code> sowie gebündeltes Herunterladen von Seitenbildern.
    </td>
    <td width="25%" valign="top">
      <h3>🎬 Profi-Video &amp; BitTorrent</h3>
      Nativer C++20-HLS/DASH-Worker (<code>VodProof</code>-Resume, <code>BYTERANGE</code>, <code>DISCONTINUITY</code>, begrenzter Live-Cursor, Fail-Closed-AES-128), <code>sidx</code>-Byte-Range-Clip-Slicer, SponsorBlock <code>FFMETADATA1</code>, HDR-/Sprach-Ranking, <code>gallery-dl</code>, <code>.part</code>-Vorschau-Proxy sowie <b>libtorrent-rasterbar</b> (BEP 52 v2, uTP, MSE/PE, WebSeeds, IP-Blockliste).
    </td>
  </tr>
</table>

<br>

<a id="downloads--installation"></a>
## Downloads &amp; Installation

Die aktuell veröffentlichte Version ist **[v2.2.1](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.1)**.

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-x64-2.2.1.exe">
    <img alt="Für Windows 10/11 (x64) herunterladen" src="https://img.shields.io/badge/Download%20for%20Windows%2010%2F11%20(x64)-v2.2.1%20Standard%20Installer-0078D4?style=for-the-badge&logo=windows11&logoColor=white" height="46">
  </a>
</p>

<p align="center">
  <sub>Empfohlener Installer für Windows 10 / 11 x64 – enthält Radium, die Stream-Worker (N_m3u8DL-RE &amp; FFmpeg), den Native Messaging Host sowie die MV3-Browser-Erweiterung.</sub>
</p>

<details>
<summary><b>Erweiterte / Portable Pakete</b> (ARM64, Portable ZIPs, Core, MSIX, Prüfsummen)</summary>

| Paket | Architektur | Format | Beschreibung |
| :--- | :---: | :---: | :--- |
| **Radium Portable Full** | x64 | [ZIP-Archiv](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-x64-Full.zip) | Portables Komplettpaket inklusive N_m3u8DL-RE &amp; FFmpeg |
| **Radium Portable Core** | x64 | [ZIP-Archiv](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-x64-Core.zip) | Kernpaket; Stream-Tools müssen separat bereitgestellt werden |
| **Radium Core Installer** | x64 | [Setup (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-x64-Core-2.2.1.exe) | Schlanker Installer ohne gebündelte Stream-Binärdateien |
| **Radium Installer (ARM64)** | ARM64 | [Setup (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-ARM64-2.2.1.exe) | Nativer Installer für Windows 10 / 11 auf ARM |
| **Radium Portable Full (ARM64)** | ARM64 | [ZIP-Archiv](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-ARM64-Full.zip) | Portables Paket mit ARM64-Stream-Tools |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.1) | Unsignierte Store-fähige MSIX-Pakete (erfordern vertrauenswürdiges Zertifikat oder Store) |
| **Browser Extension (Manual ZIP)** | Browserübergreifend | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/radium-extension.zip) | Eigenständige Manifest-V3-Erweiterung für Chrome, Brave, Edge &amp; Firefox |

Kryptografische Prüfsummen für alle veröffentlichten Binärdateien stehen in [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/SHA256SUMS.txt) bereit.

</details>

> [!NOTE]
> ### 🧩 Registrierung der Browser-Erweiterung
> Der Windows-Installer legt die MV3-Erweiterungsdateien automatisch unter `%LOCALAPPDATA%\Radium\extension\` ab, registriert die Native-Messaging-Host-Manifeste (`com.radium.nmh.json` samt browserspezifischen Aliasen für Chrome, Edge, Brave und Firefox) und schreibt die Chromium-Registry-Schlüssel für externe Erweiterungen (`HKCU\Software\Google\Chrome\Extensions\<ID>` sowie Edge-/Brave-Äquivalente).
>
> **Portable Builds:** Führe einmalig `scripts\register-native-messaging.ps1` aus dem portablen Verzeichnis aus, um den Native Messaging Host zu registrieren.
>
> *Hinweis zu Browser-Richtlinien:* Moderne Chrome-/Edge-Versionen unter Windows schränken das Laden entpackter externer Erweiterungen über die Registry außerhalb des Chrome Web Store / Edge Add-ons bzw. ohne Unternehmensrichtlinie ein. Falls die Erweiterung nach einem Neustart nicht automatisch aktiv ist, lade `%LOCALAPPDATA%\Radium\extension\` einmalig unter `chrome://extensions` → **Entwicklermodus** → **Entpackte Erweiterung laden** (für Firefox: `about:debugging#/runtime/this-firefox` → `manifest.firefox.json`).

<br>

<a id="key-features"></a>
## Hauptfunktionen

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-new-download-dialog.png" alt="Dialog Neuer Download von Radium mit Vorab-Metadatenprüfung, Kategorieerkennung und Speicherplatzberechnung" width="100%">
      <br>
      <sub>Sofort-Dialog zum Hinzufügen von Downloads mit Vorab-Prüfung, Zielordnerwahl und Speicherplatz-Schutz.</sub>
      <h3>Intelligente Erfassung &amp; Pre-Flight-Prüfung</h3>
      Ob über die Browser-Erweiterung, die Zwischenablage-Erkennung oder manuelle URL-Eingabe – Radium prüft Anfragen, bevor Bandbreite belegt wird.
      <br><br>
      <b>Funktionen:</b>
      <ul>
        <li>Vorab-Header-Prüfung (<code>HEAD</code>/<code>Range</code>) und Dateinamensdekodierung nach RFC 5987 / 6266</li>
        <li>Echtzeit-Prüfung des freien Laufwerksspeichers mit sicherer Vorab-Allokation</li>
        <li>Dynamische Stream-Qualitätswahl (Beste Qualität, Nur Video, Nur Audio)</li>
        <li>Schutz vor Path Traversal (entfernt <code>..</code> und NTFS Alternate Data Streams <code>:</code>)</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-add-torrent-dialog.png" alt="Dialog Torrent hinzufügen von Radium mit selektivem Dateibaum, Größenprüfung und Stückverifizierung" width="100%">
      <br>
      <sub>Nativer Dialog zum Hinzufügen von Torrents mit selektivem Dateibaum, Metadatenprüfung und Speicherbedarfsschätzung.</sub>
      <h3>libtorrent-rasterbar BitTorrent (v1 &amp; v2/Hybrid)</h3>
      Füge `.torrent`-Dateien oder Magnet-Links direkt hinzu. Radium liest die Metadaten aus, zeigt die Dateistruktur an und erlaubt die gezielte Auswahl einzelner Dateien samt moderner Schwarmsteuerung.
      <br><br>
      <b>Funktionen:</b>
      <ul>
        <li>BEP-9-Magnet-Metadaten, BEP-52-v2/Hybrid-Torrents, uTP, MSE/PE-Verschlüsselung, PEX, LSD, UPnP/NAT-PMP &amp; IPv6</li>
        <li>BEP-19-HTTP-WebSeeds (<code>AddWebSeedsToTask</code>), Tracker-Normalisierung &amp; persistentes DHT / Fast-Resume</li>
        <li>Share-Ratio- &amp; Seed-Zeit-Limits pro Torrent sowie O(log N) PeerGuardian-P2P-/CIDR-IP-Blockliste</li>
        <li>Interaktiver selektiver Dateibaum, sequenzieller Streaming-Modus, Torrent-Erstellung &amp; Überwachungsordner</li>
      </ul>
    </td>
  </tr>
  <tr>
    <td colspan="2" valign="top">
      <img src="../../docs/images/readme/radium-settings-dialog.png" alt="Einstellungszentrum von Radium mit Verbindungslimits, Kategorieordnern, Proxy-Einstellungen und Browser-Integrationsstatus" width="100%">
      <br>
      <sub>Umfassendes Einstellungszentrum: Verbindungsanzahl, Kategorie-Ordnerzuordnung, Proxy-Routen und Browser-IPC-Status.</sub>
      <h3>Tiefgehende Konfiguration &amp; native Systemintegration</h3>
      Passe jedes Detail deiner Übertragungen an: Verbindungslimits (1–128), globale Geschwindigkeitsgrenzen, Standard-Zielordner nach Dateityp, Proxy-Modi (Direkt, System, Manuell, PAC), verschlüsseltes DNS-over-HTTPS, Archiv-Passwortlisten und Regeln zur Browser-Integration.
    </td>
  </tr>
</table>

### Härtung der Kernsubsysteme

- **Verschlüsseltes DNS &amp; Netzwerkprivatsphäre:** Integrierter JSON-DNS-over-HTTPS-Resolver nach RFC 8484 (Cloudflare, Google, Quad9, benutzerdefiniertes HTTPS) mit strikter `A`/`AAAA`-Prüfung, Überlaufschutz und einem begrenzten TTL-Cache für 512 Einträge.
- **Link-Grabber, Cloud-Hoster &amp; Debrid:** Multi-URL-Batch-Grabber für Zwischenablage und HTML mit Host-Gruppierung und Kategoriezuordnung, direkter Google-Drive-Bypass-Normalisierer für große Dateien, Gofile, MediaFire, Rapidgator, native MEGA-Engine, Debrid (Real-Debrid, AllDebrid, Premiumize, TorBox, Mega-Debrid) sowie Click'n'Load 2.
- **Zeitplanung &amp; Bandbreitensteuerung:** Deterministische lokale Start-/Stopp-Zeitfenster, Retry-Backoff, Abgleich verpasster Offline-Zeitfenster, Aktionen nach Warteschlangenende (`SLEEP`/`SHUTDOWN`) und Dual-Token-Bucket-Drosselung für HTTP, FTP und BitTorrent.
- **Archive &amp; Automatisierung nach dem Download:** Selektive ZIP-Vorschau/-Extraktion, überwachte Extraktion über `7-Zip` / `NanaZip` / `PeaZip` in Windows Job Objects mit Passwortlisten-Versuchen ausschließlich über stdin (Fail-Fast, maximal 64 Versuche), sichere In-Place-Entpackplanung und Löschen in den Windows-Papierkorb (`SHFileOperationW`).
- **Site-Grabber:** Begrenzter BFS-Crawler mit Tiefen- (1–5) und Seitenlimits, HTML/CSS-Link-Extraktion, Weitergabe der Basis-URL nach Weiterleitungen sowie striktem SSRF-Schutz gegen private, Loopback- und Multicast-Ziele.
- **Virenprüfung &amp; Integrität:** Automatischer Scan nach dem Download mit Windows Defender (`MpCmdRun.exe`) inklusive strengem Fehlermodus (`av_strict_mode`), `BCrypt`-SHA-256-Binärprüfung sowie 13 libFuzzer-Ziele.
- **Fernsteuerung, LAN-Übergabe, CLI &amp; KI (MCP):** Authentifizierte Remote-Web-UI (`Bearer` / zeitkonstantes `Radium-Sig`), geräteübergreifendes LAN-**An Gerät senden** (`POST /api/v1/handoff` + UDP-`RDM1`-Erkennungsbeacon), aria2 JSON-RPC, stdio-MCP-Server für KI-Assistenten und eigenständige `radium-cli.exe` mit IDM-kompatiblen Schaltern (`/d /p /f /n /a /s /q`).
- **Wiederherstellung abgelaufener Links &amp; Mirrors:** Läuft ein Download-Link ab, erfasse ihn einfach erneut im Browser – Radium setzt dieselbe Aufgabe nach Prüfung der Dateiidentität mit dem frischen Link fort. Zusätzliche Mirror-URLs werden vor der Nutzung per Inhaltsstichprobe verifiziert.
- **Native MEGA-Engine:** Native MEGA-Datei- und Ordnerdownloads mit Fortsetzung – ohne Browser-Tab oder Drittanbieter-Tool.
- **Privatsphäre (keine Telemetrie):** Radium enthält weder Telemetrie noch Analytics oder Benutzerkonten. Es kontaktiert ausschließlich deine Download-Hosts, den gewählten DNS-Resolver sowie Update-/Tool-Server auf ausdrückliche Anforderung.
- **Roadmap-Hinweis:** SponsorBlock-Pass-through, Link-Grabber-Dialog, Theme-Preset-Auswahl, LAN-Kopplung, Debrid-UX und die Desktop-Vorschau-Menüanbindung (`IDM_CTX_PREVIEW_DOWNLOAD` → `DownloadController::GetPreviewUrl`) sind im Code verdrahtet. Hedged Racing (Richtlinie getestet, produktiv deaktiviert), vollständige seitenspezifische UI-Regeln und der `GalleryDownloader`-Dispatch bleiben in [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) als geplant/teilweise markiert. TeraBox wird nicht unterstützt.

<br>

<a id="light-and-dark-themes"></a>
## Helle und dunkle Themes

Radium ist speziell für Windows 10 / 11 gestaltet und bietet erstklassige Unterstützung für helle wie dunkle Oberflächen. Ob bei hellem Tageslicht oder am abgedunkelten Arbeitsplatz – von Tabellen und Fortschrittsbalken bis zu Einstellungsdialogen passt sich jedes Element stimmig an.

<p align="center">
  <img src="../../docs/images/readme/radium-main-window-light.png" alt="Hauptfenster von Radium Download Manager im hellen Modus mit sauberem nativem Win32-Design" width="100%">
  <br>
  <sub><b>Oberfläche im hellen Modus:</b> Klare, tageslichttaugliche Darstellung mit adaptivem Kontrast, abgerundeten Steuerelementen und sofortigem Theme-Wechsel.</sub>
</p>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>☀️ Heller Modus</h3>
      <ul>
        <li><b>Ästhetik:</b> Klare, moderne weiße Fläche mit hohem Kontrast (<code>#FFFFFF</code>), dezent abgesetzte neutrale Oberflächen (<code>#F5F7F9</code>) und weiche Trennlinien (<code>#E1E8ED</code>).</li>
        <li><b>Primärer Akzent:</b> Klarer Himmelblauton (<code>#168BCB</code>) für Markierungen, Fokusrahmen und aktive Fortschrittsanzeigen.</li>
        <li><b>Typografie:</b> Tiefes Anthrazit (<code>#202124</code>) und sekundäre Schiefer-Metadaten (<code>#656B73</code>), die WCAG-AAA-Lesbarkeitsziele erfüllen.</li>
        <li><b>Natives Windows-Theming:</b> Nahtlose Einbindung der Windows-<code>Explorer</code>-Steuerelemente mit leichten transluzenten Glasakzenten.</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <h3>🌙 Dunkler Modus</h3>
      <ul>
        <li><b>Ästhetik:</b> Tiefer Schiefer-Hintergrund (<code>#0F172A</code> / <code>#161618</code>) mit abgesetzten Marineblau-Oberflächen (<code>#1E293B</code> / <code>#28282E</code>).</li>
        <li><b>Primärer Akzent:</b> Charakteristisches Korallenrot (<code>#FF4757</code>) als Markenzeichen von Radium, ergänzt um himmlisches Violett (<code>#8B5CF6</code>) für Stream-Badges.</li>
        <li><b>Typografie:</b> Klares gebrochenes Weiß (<code>#F8FAFC</code>) und gedämpfte Schiefer-Beschriftungen (<code>#94A3B8</code>) für entspanntes Arbeiten bei Nacht.</li>
        <li><b>Natives Windows-Theming:</b> Vollständiges <code>DarkMode_Explorer</code>-Styling mit dunklen Fensterrahmen und feiner Kantenbetonung.</li>
      </ul>
    </td>
  </tr>
</table>

### Dynamischer Theme-Wechsel, 10 WCAG-AA-Presets &amp; Systemerkennung
- **10 kuratierte integrierte Presets:** `Radium Dark`, `Radium Light`, `Classic Win32`, `High Contrast`, `Metro Blue`, `Fluent Slate`, `Emerald`, `Aero Glass`, `Nord` und `Solarized Dark` – jedes Preset wurde gegen Fenster- und Oberflächenhintergründe auf **WCAG AA (`>= 4.5:1`)** geprüft (`src/ui/design/theme_presets.hpp`).
- **Systemsynchronisierung (`system`):** Überwacht automatisch das systemweite Windows-App-Theme (`AppsUseLightTheme` in der Personalisierungs-Registry). Änderungen am Windows-Theme wirken sich sofort ohne Neustart auf Radium aus.
- **Explizite Modi &amp; Persistenz:** Fixiere jedes beliebige Theme dauerhaft über Symbolleiste oder Einstellungen; die Auswahl wird sofort übernommen und bleibt nach Neustarts erhalten.

<br>

<a id="multilingual-interface"></a>
## Mehrsprachige Benutzeroberfläche

Radium wurde von Grund auf für eine internationale Nutzerschaft entwickelt. Die Internationalisierung ist nativ in die Win32-Desktop-Anwendung integriert und nutzt ISO-Sprachkataloge sowie Offline-Übersetzungsressourcen ganz ohne externe Webabhängigkeit.

> [!NOTE]
> **README-Übersetzungen vs. Sprachen der Programmoberfläche:**
> Um das Repository übersichtlich und wartbar zu halten, wird die vollständige GitHub-Dokumentation in **12 primären README-Sprachen** bereitgestellt (über die Sprachauswahl oben erreichbar). Die **Radium-Desktop-Anwendung** selbst enthält jedoch integrierte Sprachkataloge für **24 native Sprachen und Schriftsysteme**!

### Wichtige Mehrsprachigkeitsfunktionen
- **Direkte Sprachwahl in den Einstellungen:** Wechsle die Sprache sofort im **Einstellungszentrum** (Reiter `General`) oder über den Spracheintrag in der Seitenleiste.
- **Native Schriftsysteme:** Alle Sprachen erscheinen in ihrer Originalschrift (z. B. *日本語*, *한국어*, *العربية*, *Русский*), sodass jeder seine Sprache auf Anhieb findet.
- **Sofortiger Wechsel &amp; dauerhafte Speicherung:** Sprachänderungen aktualisieren die Oberfläche dynamisch und bleiben nach dem Neustart erhalten.
- **Automatische System-Locale-Erkennung:** Beim ersten Start fragt Radium `GetUserDefaultLocaleName` ab, um sich automatisch an deine Windows-Anzeigesprache anzupassen.
- **Offline &amp; eigenständig:** Texte werden direkt aus lokalen JSON-Katalogen (`translations/desktop.json`) geladen; fehlende Schlüssel fallen automatisch auf Englisch zurück.
- **Schrift- &amp; Unicode-Treue:** Native ISO-C++20-Unicode-Pipeline mit UTF-8 intern und `std::wstring` an Win32-Schnittstellen sowie Rechts-nach-links-Layout (RTL) für Arabisch (`ar-SA`) und Persisch (`fa-IR`).

<br>

<a id="performance-benchmarks"></a>
## Performance-Benchmarks

> **550.18 MiB/s Mittelwert, 574.62 Median vs. IDM mit 200.39 Mittelwert. 10/10 Loopback-Siege, 4/10 Runden mit Stockungen; Durchsatz-SD liegt bei 95.83 MiB/s (Ziel `<50 MiB/s` nicht erreicht).**

Radium (**Kandidat 1**: Experiment D + Out-of-Order-Completion-Reaping per `WaitForMultipleObjects`) gegen **Internet Download Manager (IDM)** über **10 abwechselnde gepaarte Runden** (`http://127.0.0.1:8080/test_2gb.bin`, virtuelle **2 GiB / 2.147.483.648 Bytes**, **8 gleichzeitige Verbindungen**, Speicher-/Defender-Abkühlphase vor jeder Runde). Die Byte-Verifizierung bestanden beide Programme **10/10**.

| Kennzahl | Radium (Mittelwert / Median) | IDM (Mittelwert / Median) | Radium-Streuung (SD / IQR) | Hinweis |
| :--- | ---: | ---: | ---: | :--- |
| **Durchsatz (MiB/s)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | Min `349.34` · Max `694.23` (SD `<50` nicht erreicht) |
| **Gesamtdauer (Wall, s)** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | Transfer + Merge (3.85 s + 0.18 s Mittelwert) |
| **Merge-Zeit (s)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | Sparse-Einzeldatei-Commit vs. Part-Merge |
| **Peak-RAM (MB)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | Ø RAM: `38.03 MB` vs. `40.42 MB` |
| **Exakte CPU-Zeit (CPU·s)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | `user + system` über `psutil.cpu_times()` |

```mermaid
xychart-beta
    title "Gepaarter 10-Runden-Loopback-Durchsatz (MiB/s, 8 Verbindungen, virtuelle 2-GiB-Datei)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "Durchsatz (MiB/s)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

<sub><i>Balken: Radium (Kandidat 1) · Linie: IDM · <code>*</code> kennzeichnet Radium-Runden mit vorübergehenden Ticks <code>&lt;50 MiB/s</code> (R2: 2, R4: 3, R5: 9, R8: 1; 15 Ticks insgesamt vs. 42 in Experiment D, SD <code>163.91 → 95.83 MiB/s</code>). Stockungsfreie Runden (n=6) erreichten im Mittel <code>611.22 MiB/s</code> bei <code>46.03 MiB/s</code> SD; direkte ungepufferte Win32-Schreibvorgänge auf derselben NVMe-SSD zeigten weiterhin <code>110.5 MiB/s</code> SD (<code>222.5–378.8 MiB/s</code>). Geöffnete HTTP-Verbindungen gesamt (max. 8 gleichzeitig): Radium <code>11.70</code> im Schnitt (<code>9–17</code>) vs. IDM <code>13.00</code> im Schnitt (<code>10–17</code>).</i></sub>

> **Testsystem &amp; Methodik**
> - **Hardware:** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **Betriebssystem:** Microsoft Windows 11 Pro Build 26300
> - **Testumgebung:** `benchmarks/bench_server.py` (`--mode raw`, virtuelle 2-GiB-Datei, wiederverwendbarer 1-MiB-Puffer) · 250-ms-`psutil`-Abtastung · abwechselnde Reihenfolge (`Radium→IDM` ungerade, `IDM→Radium` gerade) · Cooldown bis Disk-Write `< 5 MB/s` und `MsMpEng.exe < 15%`.

- **Simuliertes WAN (Unit-verifiziert):** `--rate-limit-mbps` in `bench_server.py` gilt **pro Verbindung**. Bei **200 Mbps gesamt** (`25 Mbps × 8 Verbindungen = 23.84 MiB/s`, 40 ms Latenz) erreichte Kandidat 1 **23.87 MiB/s (100.1%)**.
- **Öffentlicher HTTPS-Status:** GitHub Releases HTTP 206 (`62,954,096` Bytes) **bestanden** (`rc=0`, `34.80 s`, `1.73 MB/s`, variable externe Route). Hetzner, OVH, parallele öffentliche HTTPS-Downloads sowie Pause/Resume über öffentliches HTTPS bleiben wegen Host-/Netzwerkstörungen in der Testumgebung **unverifiziert**.
- **Geltungsbereich:** Diese Ergebnisse gelten ausschließlich für den getesteten lokalen Loopback-Aufbau und erheben keinen Anspruch auf universelle Überlegenheit gegenüber IDM auf allen Netzwerken oder Datenträgern. Die **vollständige 15-Spalten-Tabelle je Runde** samt Stall-Analyse findest du in [`benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md), und mit [`benchmarks/bench_realworld.py`](../../benchmarks/bench_realworld.py) lassen sich reale HTTPS-Benchmarks (**8 vs. 128 Verbindungen**) ausführen.

<br>

<a id="high-performance-download-engine"></a>
## Hochleistungs-Download-Engine

Radium setzt eine nebenläufige, segmentierte HTTP/HTTPS-Download-Engine im selben Prozess um – inspiriert von [Brisk](https://github.com/BrisklyDev/brisk) und erweitert um eine adaptive Hysterese-Split-Strategie.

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

1. **Vorab-Prüfung:** Sendet eine Byte-Range-Anfrage, um Range-Unterstützung zu prüfen, die Dateigröße zu ermitteln und serverseitig vorgeschlagene Dateinamen auszulesen.
2. **Initialer Verbindungsaufbau:** Startet mit einer ersten Verbindung. Unterstützt der Server Byte-Ranges, skalieren zusätzliche Segment-Worker bis zum konfigurierten Limit (**Standard 8, freischaltbar bis 128**).
3. **Adaptives Work-Stealing &amp; feines Tail-Splitting:** Sobald ein Worker seinen Bereich abschließt, teilt er den größten verbleibenden Block mit einem **`16 KiB`-Split-Minimum** und einem adaptiven **`64 MiB`-Anfragefenster**, um Nachzügler am Download-Ende zu beseitigen.
4. **Zweistufiges Schreibbudget &amp; adaptives `STALL_GAPS`:** `GlobalWriteBudget` hält stabil `32 MiB` und erweitert sich bei NTFS-`FlushFileBuffers`-Stockungen über einen RAII-Scope-Guard dynamisch bis `256 MiB` (begrenzt durch den freien System-RAM). Jedes Segment verfolgt `PauseForDiskWait` / `ResumeFromDiskWait` und erkennt tote Sockets über `max(2000 ms, 4 × longest_gap_ms)`, ohne auf langsamen Laufwerken Fehlalarme auszulösen.
5. **Rollback bei Ablehnung &amp; portables `.radpart.json`-Handoff:** Ungültige Teilbereichsantworten (`200 OK` / `416`) werden ohne Datenkorruption sauber zurückgerollt. Abgeschlossene Bereiche lassen sich über `<file>.part.radpart.json`-Sidecar-Manifeste ordner- oder PC-übergreifend fortsetzen.
6. **Atomarer Commit:** Download-Segmente schreiben in eine isolierte `*.part`-Datei auf Sparse-NTFS-Speicher (`FSCTL_SET_SPARSE`). Sobald alle Segmente 100% erreichen, wird die Datei atomar in den endgültigen Zielpfad umbenannt.

Siehe [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) und [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) für den aktuellen Umsetzungs- und Prüfstatus.

<br>

<a id="bittorrent-downloads"></a>
## BitTorrent-Downloads

Radium bringt eine dedizierte, gehärtete **libtorrent-rasterbar (`2.1.3`)**-Engine für lokale `.torrent`-Dateien und Magnet-Links mit:

- **Vollständiger moderner Protokoll-Stack:** BEP-9-Magnet-Metadatenabruf, BEP-52-v2/Hybrid-Torrents (`btmh`), uTP-Transport, MSE/PE-Protokollverschlüsselung (`prefer_rc4=false`), PEX, LSD, UPnP/NAT-PMP-Portweiterleitung und IPv6.
- **Sicherheit &amp; Engine-Härtung:** Erzwingt `validate_https_trackers`, die integrierte `ssrf_mitigation` von libtorrent 2.x, maximal eine Verbindung pro IP (`allow_multiple_connections_per_ip=false`), `close_redundant_connections`, `strict_end_game_mode` und `no_atime_storage` für geringere NTFS-Metadatenlast.
- **Schwarmbeschleunigung &amp; Kontrolle:** BEP-19-HTTP-WebSeeds (`AddWebSeedsToTask`), deduplizierte Tracker-Normalisierung (`http`/`https`/`udp`), Share-Ratio- &amp; Seed-Zeit-Limits pro Torrent (`SeedPolicy`) sowie eine O(log N) PeerGuardian-P2P-/CIDR-IP-Blockliste.
- **Selektiver Dateibaum &amp; Streaming:** Interaktiver Dialog mit vollständiger Dateihierarchie für selektive Downloads, sequenziellen Vorschaumodus, Torrent-Erstellung und Überwachungsordner.
- **Integrierte WebUI &amp; Torrent-APIs:** Abhängigkeitsfreie, dunkle, XSS-sichere WebUI auf Port `8463` mit Pairing-Code-Authentifizierung, Live-Schwarmdiagnose (`/api/torrents/swarm`), sequenziellem Streaming-Umschalter (`/api/torrents/sequential`), IPFilter-Status (`/api/torrents/ipfilter/status`) und RSS-Feed-Filterung (`/api/torrents/rss/filter`).
- **Gehärtete Leichtgewichts-Binärdatei:** Kompiliert mit ASLR, HighEntropyVA, DEP, OS-erzwungenem Control Flow Guard (`/guard:cf`) und **Intel CET Hardware Shadow Stack (`/CETCOMPAT`)** in einer **16.54 MB** großen nativen Win32-Executable (0 PE-Exporte, keine mitgelieferte PDB).
- **Absturzwiederherstellung:** Fast-Resume-Daten, persistenter DHT-Zustand und verifizierte Piece-Bitfields werden sauber gesichert und ermöglichen eine sofortige Wiederaufnahme nach Neustarts.

Siehe [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) und [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md).

<br>

<a id="adaptive-stream-pipeline"></a>
## Adaptive Stream-Pipeline

Für Medien über HLS, DASH, YouTube oder Bildergalerien kombiniert Radium einen **nativen C++20-Stream-Worker (kompatibel zu `N_m3u8DL-RE`)** mit überwachter Ausführung von `yt-dlp`, `FFmpeg` und `gallery-dl`:

- **Native C++20-HLS/DASH-Engine:** Unterstützt `#EXT-X-BYTERANGE` (fortlaufender Offset), `#EXT-X-DISCONTINUITY`, segmentweises `#EXT-X-MAP`, **`VodProof`-Varianten-Resume** (entfernt flüchtige Signaturparameter, damit rotierte signierte URLs sicher fortgesetzt werden), begrenzten `[1s, 10s]`-Live-HLS-Cursor, `--skip-unavailable` und Fail-Closed-`BCrypt`-AES-128-CBC-Entschlüsselung.
- **YouTube-Stabilität &amp; intelligentes Ranking:** Erkennt automatisch `Deno > Node > Bun > QuickJS`, aktiviert `--remote-components ejs:github`, bindet lokale `bgutil`-PO-Token-Provider an, respektiert reale URL-`expire=`-TTLs (60 s Toleranz) und bewertet Formate nach HDR/DV, bevorzugter Audiosprache/Originalspur sowie Container-Kompatibilität (`MP4 → MKV`-Fallback) mit `plain_id`-Schutzmechanismen.
- **Vorschau-Proxy &amp; Clip-Slicing:** Token-authentifizierter Loopback-`StreamPrefetchHttpServer` mit **`.part`-Disk-Tailing**, **32 MiB LRU-Chunk-Cache** und Live-Playlist-Umschreibung via `RewriteM3u8PlaylistUris()` – plus ein ISOBMFF-`sidx`-v0/v1-Byte-Range-Clip-Slicer für zugeschnittene fMP4-Downloads.
- **Nachbearbeitung &amp; verwaltete Helfer:** Automatische Kapitel, Container-Metadaten, Titelbilder, Nur-Audio-Konvertierung (`mp3`/`m4a`/`opus`/`flac`/`wav`), k-anonyme SHA-256-**SponsorBlock**-Sweep-Line-`FFMETADATA1`-Kapitelzusammenführung (Injection-gesichert) sowie `BCrypt`-SHA-256-Tool-Verifizierung mit atomarem `.old-N`-Austausch gesperrter Windows-Executables.
- **Job-Object-Sandboxing &amp; keine Credential-Leaks:** Out-of-Process-Worker laufen in Windows Job Objects (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`); temporäre ACL-geschützte Zugangsdatendateien werden beim Beenden bereinigt.
- **Bildergalerien:** Überwachter `gallery-dl`-Adapter mit strikter `http`/`https`-Allowlist und `--`-Abschluss gegen Flag-Injection.

Siehe [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) und [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) zum aktuellen Umfang der Stream-Pipeline.

DRM-geschützte Streams werden nicht unterstützt; Radium lehnt erkannte DRM-Signalisierung ab, statt eine Entschlüsselung zu versuchen.

<br>

<a id="browser-integration"></a>
## Browser-Integration

Radium enthält eine schlanke Manifest-V3-Erweiterung für Google Chrome, Brave, Microsoft Edge und Mozilla Firefox.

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

- **Capture-Deadline Fail-Open &amp; Delivery-Uncertainty-Semantik:** Hält `onDeterminingFilename` in Chromium mit expliziter RPC-`deadline`, damit der Desktop niemals verspätet einen Dialog öffnet. Unterscheidet `deliveryNotSent` (sicherer Retry/Fallback) von `deliveryUncertain` (keine doppelten Downloads) mit 5 s Backoff bei fehlendem Host.
- **Cookie- &amp; Datenschutzdisziplin:** Berücksichtigt CHIPS-`partitionKey.topLevelSite`-Cookies, übergibt `storeId`/`incognito`-Flags, erzwingt `SameSite=Strict` und Account-Lock-Schutz bei spekulativen Probes, sammelt `Set-Cookie`-Header und bewahrt `content-type` mit strikter UTF-8-POST-Validierung (überspringt `multipart/*`).
- **Tiefe Medienerkennung &amp; Sammel-Download:** `MAIN`-World-Hooks + `Content-Type`-Manifest-Body-Erfassung (`mpegurl`/`dash+xml`), `AttributionLedger` (`lockedByMse`-Zuordnung), In-Page-Qualitäts-RPC `video.lookup`/`video.poll` (privatsphäresicher) sowie `extractAllPageImages()` (durchsucht `<img>`, `srcset` und offene Shadow DOMs).
- **Keine Localhost-Exposition:** Kommuniziert ausschließlich über Native Messaging an eine benutzerspezifische, ACL-geschützte Windows Named Pipe (`\\.\pipe\Radium_IPC_<UserSID>`).
- **Robustheit bei Service-Worker-Neustarts:** Wartet vor dem Abfangen von Downloads auf die Wiederherstellung von `chrome.storage.session` und bereinigt abgeschlossene Einträge über `chrome.downloads.onChanged`.

Siehe [`docs/BROWSER_CAPTURE_PARITY.md`](../BROWSER_CAPTURE_PARITY.md) und [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).

<br>

<a id="under-the-hood"></a>
## Unter der Haube

```mermaid
flowchart TD
    Ext["Browser-Erweiterung<br><i>(Manifest V3)</i>"] -->|stdio| NMH["Native Messaging Host<br><code>radium-nmh.exe</code>"]
    NMH -->|Named Pipe<br><code>Radium_IPC_&lt;SID&gt;</code>| IPC["IPC-Server<br><i>(JSON-RPC 2.0)</i>"]

    CLI["Kommandozeile (CLI)<br>Ausführungsmodi"] --> Ctrl
    IPC --> Ctrl["Download Controller<br><i>(Zentraler Orchestrator)</i>"]

    Ctrl <--> DB[("SQLite-3-Speicher<br><i>WAL-Modus</i>")]
    Ctrl <--> UI["Desktop-Ansicht<br><i>(Win32 / GDI)</i>"]
    Ctrl --> Engine["HTTP-Segment-Engine<br><i>(WinHTTP, parallele Ranges)</i>"]
    Ctrl --> Torrent["libtorrent-rasterbar<br><i>(BEP 52 v2, DHT, PEX, uTP)</i>"]
    Ctrl --> WorkerMgr["Stream-Worker-Manager<br><i>(Windows Job Object)</i>"]
    Torrent --> Disk

    WorkerMgr --> N_M3U8["N_m3u8DL-RE<br><i>Stream-Prüfung</i>"]
    WorkerMgr --> FFMPEG["FFmpeg<br><i>Muxing &amp; Verifizierung</i>"]

    Engine --> Disk[("Lokaler Speicher<br><i>Atomarer Commit</i>")]
    WorkerMgr --> Disk
```

### Zentrale Architekturprinzipien
- **Native Effizienz:** Kompiliert mit MSVC 19.38+ (`/std:c++20`, `/permissive-`, `/W4`, `/WX`). Durchgängiges Unicode über `std::wstring` an Win32-Grenzen und UTF-8 intern.
- **Prozessisolation:** Netzwerk-Streaming und FFmpeg-Muxing laufen isoliert außerhalb des Hauptprozesses in Windows Job Objects. Ein abgestürzter Stream-Decoder reißt niemals die Desktop-App mit oder beschädigt laufende Downloads.
- **Verlässliche Zustandshaltung:** Fortschritt, Byte-Offsets und aktive Segmentpartitionen werden in Echtzeit in SQLite gespeichert. Nach einem Stromausfall stellt Radium die Segmentkarten beim Neustart wieder her.
- **Single-Instance-Win32-IPC:** Wird `radium.exe` bei bereits laufender Instanz erneut gestartet, wird das vorhandene Fenster automatisch wiederhergestellt und in den Vordergrund geholt.

Siehe [`docs/ARCHITECTURE_BOUNDARIES.md`](../ARCHITECTURE_BOUNDARIES.md) und [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md).

<br>

## Aus dem Quellcode bauen

Zum Kompilieren von Radium aus dem Quellcode benötigst du **Windows 10 / 11**, **Visual Studio 2022** (Desktopentwicklung mit C++) und **CMake 3.25 oder neuer**:

```powershell
git clone --recursive https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
# Erfordert VCPKG_ROOT auf eine vcpkg-Installation (Manifest-Abhängigkeiten in vcpkg.json: libtorrent, curl[http2,ssl])
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

Die kompilierten Binärdateien landen unter `build/radium-x64/Release/`. Siehe [`CMakePresets.json`](../../CMakePresets.json) und [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md#2-build-systems-inventory).

<br>

<a id="testing-and-verification"></a>
## Tests und Verifizierung

Radium wird durch automatisierte C++20-Unit-, Core-, Adversarial-, Fuzz- und JS-Browser-Erweiterungs-Testsuiten abgesichert:

| Suite | Verifiziertes Ergebnis |
| :--- | :--- |
| `radium_unit_tests.exe` (inkl. Adversarial-, Paritäts- &amp; Phase-0/1-Suiten #97–#103) | **103 / 103 Suiten PASSED** |
| `radium_core_tests.exe` (Scheduler, SQLite WAL, Layout-Perf, spekulatives Handoff) | **32 / 32 Suiten PASSED** |
| `node tests/test_extension_detection.js` | **20 / 20 Suiten (29 / 29 Grenzfälle) PASSED** |
| libFuzzer-Ziele (`.github/workflows/fuzz.yml`) | **14 Ziele** |
| `scripts/check_wiring.py` Dead-Code- &amp; Call-Site-Gate (in CI) | **189 Dateien geprüft (blockierend in CI; 0 Ausnahmen)** |
| `scripts/check_translations.py` Übersetzungs-Paritäts-Gate (in CI) | **24 Locales × 40 Schlüssel (0 fehlend, 0 überzählig, 0 Platzhalterfehler)** |
| `scripts/check_docs_claims.py` Dokumentations-Gate (in CI) | **Abgeglichen gegen `docs/REPO_TRUTH.md` &amp; `benchmarks/RESULTS.md`** |

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

Das Repository umfasst C++-Regressions-, Browser-Erweiterungs- und Integrations-Testsuiten. Siehe die Audit- und Verifizierungsdokumente:
- [Repository-Wahrheitsaudit (REPO_TRUTH.md)](../REPO_TRUTH.md)
- [Scope-Verzeichnis (SCOPE_LEDGER.md)](../SCOPE_LEDGER.md)
- [Dokumentationsindex (INDEX.md)](../INDEX.md)
- [Windows-Release-Workflow](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## HTTP-Server-Kompatibilität

Radium nutzt segmentierte Downloads erst dann, wenn der Server gültige `206 Partial Content`-Range-Antworten bestätigt. Ohne Range-Unterstützung wird eine einzelne Verbindung verwendet. Liefert eine spätere Range-Anfrage `200 OK` oder ungültige Bereichsdaten, verwirft Radium diese Antwort vor dem Schreiben und gibt unbegonnene Abschnitte zur sicheren Fortsetzung zurück. Beim Fortsetzen kommen gespeicherter Fortschritt und – sofern vorhanden – Remote-Validatoren zum Einsatz; geänderte Ressourcen müssen gegebenenfalls neu gestartet werden. Die Unterstützung hängt vom jeweiligen Server und der Ressource ab.

## An der Beta teilnehmen

Radium wird mit **null Telemetrie** ausgeliefert – wir sind auf Praxis-Feedback von Beta-Testern angewiesen, um Grenzfälle über ISPs, CDNs und Browser hinweg abzusichern.

- **Diskutieren &amp; Benchmarks teilen:** [GitHub Discussions](https://github.com/alve33/Radium-Download-Manager/discussions)
- **Fehler mit Diagnose melden:** Öffne in Radium **Help → Report Bug with Diagnostics**, um ein bereinigtes Diagnose-`.zip` (letzte 5.000 Logzeilen, bereinigte `host_policy.db` und Systemdaten) zu erstellen und einen vorausgefüllten [Fehlerbericht](https://github.com/alve33/Radium-Download-Manager/issues/new?template=bug_report.yml) zu starten.

### Was wir aktuell testen möchten
1. Führe den realen HTTPS-Benchmark (TLS 1.3) zum Vergleich von **8 vs. 128 Verbindungen** über deine Leitung aus:
   ```powershell
   python benchmarks/bench_realworld.py --rounds 3 --connections 8 128 --md-out realworld_report.md
   ```
2. Melde hostspezifische `tail_policy`-Nachzügler-Splits, falsche `STALL_GAPS`-Wiederherstellungen oder Regressionen bei Verbindungslimits inklusive CDN-/Hostnamen und erzeugtem Diagnosepaket.

<br>

## Mitwirken

Fehlerberichte und fokussierte Pull Requests sind willkommen. Bitte lies [CONTRIBUTING.md](../../CONTRIBUTING.md) und beachte die Repository-Richtlinien in [AGENTS.md](../../AGENTS.md).

<br>

<a id="license-and-credits"></a>
## Lizenz und Danksagung

Radium Download Manager ist Open-Source-Software unter der **Apache License, Version 2.0** ([Apache-2.0](../../LICENSE)).

### Drittanbieter-Komponenten
Radium verwendet [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE) (MIT), [FFmpeg](https://ffmpeg.org/) (LGPL), [Microsoft WIL](https://github.com/microsoft/wil) (MIT), [SQLite](https://www.sqlite.org/) (Public Domain) und [nlohmann/json](https://github.com/nlohmann/json) (MIT). Siehe [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) und [`NOTICE`](../../NOTICE).

<br>

<p align="center">
  <sub>Radium Download Manager · Leistungsstarker, nativer Open-Source-Download-Manager für Windows.</sub><br>
  <sub>Entwickelt mit C++20 und Win32. Lizenziert unter Apache-2.0.</sub>
</p>
