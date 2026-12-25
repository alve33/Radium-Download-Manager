<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Logo ufficiale di Radium Download Manager" width="128" height="128">
</p>

<p align="center">
  <picture>
    <img alt="Radium Download Manager" src="https://img.shields.io/badge/RADIUM-DOWNLOAD%20MANAGER-e03131?style=for-the-badge&logo=windows11&logoColor=white" height="42">
  </picture>
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <b>Italiano</b> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Download manager nativo in C++20 per Windows 10 / 11, progettato per superare le alternative datate e appesantite.</b><br>
  Motore HTTP/HTTPS adattivo fino a 128 connessioni · BitTorrent v1/v2 con libtorrent · Pipeline video nativa HLS/DASH e YouTube · Cattura browser MV3 senza porte localhost · DoH integrato, scansione Defender, invio in LAN, CLI e server MCP.<br>
  Zero zavorra Electron. <b>41.78 MB</b> di RAM di picco media / <b>574.62 MiB/s</b> di velocità mediana (benchmark loopback di 10 round con 8 connessioni e flush NTFS; DS <code>95.83 MiB/s</code>, obiettivo <code>&lt;50 MiB/s</code> non raggiunto; vedi le <a href="#performance-benchmarks">statistiche complete</a>). <sub><i>Benchmark isolato del motore (128 connessioni, senza flush su disco): 57.21 MB di RAM di picco, 387.59 MB/s.</i></sub>
</p>

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Ultima versione" src="https://img.shields.io/github/v/release/alve33/Radium-Download-Manager?style=flat-square"></a>
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Scarica per Windows" src="https://img.shields.io/badge/Download-Windows%20x64%20(v2.2.2)-0078D4?style=flat-square&logo=windows11"></a>
  <img alt="Linguaggio: C++20" src="https://img.shields.io/badge/Language-ISO%20C%2B%2B20-00599C?style=flat-square&logo=c%2B%2B">
  <img alt="Interfaccia: Win32 nativa" src="https://img.shields.io/badge/UI-Native%20Win32-22c55e?style=flat-square">
  <img alt="Estensione: Manifest V3" src="https://img.shields.io/badge/Extension-Manifest%20V3-eab308?style=flat-square&logo=googlechrome">
  <img alt="Licenza: Apache-2.0" src="https://img.shields.io/badge/License-Apache--2.0-blue.svg?style=flat-square">
  <a href="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml"><img alt="Build di rilascio Windows" src="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#quick-overview"><b>Panoramica</b></a> ·
  <a href="#downloads--installation"><b>Download</b></a> ·
  <a href="#key-features"><b>Funzionalità</b></a> ·
  <a href="#light-and-dark-themes"><b>Temi</b></a> ·
  <a href="#multilingual-interface"><b>Lingue</b></a> ·
  <a href="#performance-benchmarks"><b>Benchmark vs IDM</b></a> ·
  <a href="#high-performance-download-engine"><b>Motore di download</b></a> ·
  <a href="#bittorrent-downloads"><b>BitTorrent</b></a> ·
  <a href="#adaptive-stream-pipeline"><b>Pipeline streaming</b></a> ·
  <a href="#browser-integration"><b>Cattura browser</b></a> ·
  <a href="#under-the-hood"><b>Architettura</b></a> ·
  <a href="#testing-and-verification"><b>Verifica</b></a> ·
  <a href="#license-and-credits"><b>Licenza e crediti</b></a>
</p>

<br>

<p align="center">
  <img src="../../docs/images/readme/radium-main-window.png" alt="Finestra principale di Radium Download Manager con download segmentati attivi, velocità di trasferimento e filtri per categoria" width="100%">
  <br>
  <sub>La finestra principale di Radium: tema scuro Deep Charcoal, barre di avanzamento segmentate in tempo reale, telemetria di velocità e dimensioni e filtri per categoria.</sub>
</p>

<br>

## Stato e ambito del progetto

Tutte le dichiarazioni seguenti corrispondono direttamente a [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) e [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) (verificati automaticamente da `scripts/check_docs_claims.py`).

- **Funzionalità core già rilasciate:** motore HTTP/HTTPS a 128 connessioni (suddivisione finale da `16 KiB`, budget di scrittura NTFS su due livelli, ripresa portatile via `.radpart.json`), DoH (RFC 8484), scansione Windows Defender (`MpCmdRun.exe`), CLI autonoma (`radium-cli.exe`), estrazione selettiva ZIP e archivi esterni, pianificatore e limitatore di banda a doppio token bucket, 10 temi WCAG-AA e 24 lingue d'interfaccia offline.
- **Funzionalità di cattura browser già rilasciate:** estensione Chromium MV3 (Chrome, Brave, Edge) che comunica tramite Windows Named Pipes protetti da ACL (`radium-nmh.exe`, nessuna porta localhost). *(Il supporto come componente aggiuntivo temporaneo per Firefox è collegato tramite `manifest.firefox.json` — vedi [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).)*
- **Funzionalità BitTorrent già rilasciate:** BitTorrent v1 e v2/ibrido (`btmh` / BEP 52) tramite `libtorrent-rasterbar` 2.1.3 con magnet BEP 9, WebSeeds BEP 19, uTP, MSE/PE, PEX/LSD, limiti di ratio/tempo di seeding e blocklist IP.
- **Funzionalità streaming già rilasciate:** worker nativo HLS/DASH in C++20 (`BYTERANGE`, `DISCONTINUITY`, ripresa `VodProof`, cursore live vincolato, decrittazione AES-128 fail-closed).
- **Roadmap (pianificate / non ancora rilasciate):** *hedged racing* (politica testata in `tail_policy.hpp`, disabilitata in produzione), editor UI completo delle regole per sito (il filtraggio degli header lato backend esiste in `site_rule_engine.hpp`), dispatch in produzione di `GalleryDownloader` e notifiche push WebSocket di aria2.
- **Sottosistemi di terze parti integrati:** `libtorrent-rasterbar`, `yt-dlp`, `FFmpeg`, `gallery-dl` e `N_m3u8DL-RE` (vedi [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) e [`NOTICE`](../../NOTICE)).
- **Non supportato:** decrittazione DRM, TeraBox, telemetria/account cloud e i metodi aria2 `addTorrent`/`addMetalink`/`shutdown`/`forceShutdown`/`changePosition`/`changeUri`.

> Funzionalità aggiuntive come trasferimento in LAN, server MCP (`--mcp`), aria2 RPC, Web UI remota, Torrent WebUI, proxy/menu di anteprima, motore MEGA, integrazioni Debrid, link grabber e site grabber sono **collegate** nel codice e in fase di validazione più estesa sul campo (vedi [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md#2-wired-but-not-fully-proven)).

<br>

<a id="quick-overview"></a>
## Panoramica rapida

Radium è un download manager leggero e veloce per Windows 10 / 11 progettato per sostituire programmi ingombranti e pieni di pubblicità. Unisce download multi-connessione ad alta velocità con la cattura video in un clic dal browser e il muxing dei flussi.

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ Velocità nativa</h3>
      Zero sovraccarico Electron. Scritto interamente in C++20 con Win32 e Direct2D/GDI. Si avvia in millisecondi e mantiene un consumo di memoria contenuto (41.97 MB di RAM di picco mediana su 10 round loopback a 8 connessioni con flush NTFS; 57.21 MB nel benchmark isolato del motore a 128 connessioni senza flush su disco). Vedi <a href="../../benchmarks/RESULTS.md">benchmarks/RESULTS.md</a>.
    </td>
    <td width="25%" valign="top">
      <h3>🔀 Motore adattivo a 128 worker</h3>
      Scala da 1 a 128 connessioni con ripartizione iniziale equa, suddivisione finale da <code>16 KiB</code>, subentro in coda senza duplicati (<code>tail_policy.hpp</code>; politica di <i>hedged racing</i> testata, non ancora attiva in produzione), filtraggio degli header sensibili (<code>site_rule_engine.hpp</code>; regole UI complete per sito pianificate), budget di scrittura su due livelli (<code>32 MiB → 256 MiB</code> durante i flush NTFS), pausa per segmento <code>disk_wait</code>, recupero adattivo dei socket bloccati <code>STALL_GAPS</code>, cache DoH, limiti persistenti <code>host_policy</code> in SQLite (che sopravvivono ai riavvii con decadimento in 7 giorni) e ripresa durevole e oscurata tramite <code>.radpart.json</code>.
    </td>
    <td width="25%" valign="top">
      <h3>🌐 Cattura browser rafforzata</h3>
      Estensione MV3 per Chrome, Brave, Edge e Firefox tramite Windows Named Pipes protetti da ACL (zero porte localhost). Offre <i>fail-open</i> su scadenza di cattura, semantica di consegna incerta, trasferimento CHIPS/incognito/POST, <code>AttributionLedger</code>, raccolta <code>Set-Cookie</code>, <code>video.lookup/poll</code> e acquisizione massiva delle immagini di pagina.
    </td>
    <td width="25%" valign="top">
      <h3>🎬 Video pro e BitTorrent</h3>
      Worker nativo HLS/DASH in C++20 (ripresa <code>VodProof</code>, <code>BYTERANGE</code>, <code>DISCONTINUITY</code>, cursore live vincolato, AES-128 fail-closed), tagliatore di clip su intervalli di byte <code>sidx</code>, SponsorBlock <code>FFMETADATA1</code>, classificazione HDR/lingua, <code>gallery-dl</code>, proxy di anteprima <code>.part</code> e <b>libtorrent-rasterbar</b> (BEP 52 v2, uTP, MSE/PE, WebSeeds, blocklist IP).
    </td>
  </tr>
</table>

<br>

<a id="downloads--installation"></a>
## Download e installazione

L'ultima versione pubblicata è **[v2.2.2](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2)**.

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-2.2.2.exe">
    <img alt="Scarica per Windows 10/11 (x64)" src="https://img.shields.io/badge/Download%20for%20Windows%2010%2F11%20(x64)-v2.2.2%20Standard%20Installer-0078D4?style=for-the-badge&logo=windows11&logoColor=white" height="46">
  </a>
</p>

<p align="center">
  <sub>Installer consigliato per Windows 10 / 11 x64 — include Radium, i worker di streaming (N_m3u8DL-RE e FFmpeg), il Native Messaging Host e i file dell'estensione MV3.</sub>
</p>

<details>
<summary><b>Pacchetti avanzati / portatili</b> (ARM64, ZIP portatili, Core, MSIX, checksum)</summary>

| Pacchetto | Architettura | Formato | Descrizione |
| :--- | :---: | :---: | :--- |
| **Radium Portable Full** | x64 | [Archivio ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Full.zip) | Pacchetto portatile con N_m3u8DL-RE e FFmpeg inclusi |
| **Radium Portable Core** | x64 | [Archivio ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Core.zip) | Pacchetto essenziale; gli strumenti di streaming vanno forniti separatamente |
| **Radium Core Installer** | x64 | [Installer (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-Core-2.2.2.exe) | Installer leggero senza binari di streaming inclusi |
| **Radium Installer (ARM64)** | ARM64 | [Installer (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-ARM64-2.2.2.exe) | Installer nativo per Windows 10 / 11 su ARM |
| **Radium Portable Full (ARM64)** | ARM64 | [Archivio ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-ARM64-Full.zip) | Pacchetto portatile con strumenti di streaming ARM64 |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2) | Pacchetti MSIX non firmati pronti per lo Store (richiedono certificato attendibile o Store) |
| **Browser Extension (Manual ZIP)** | Multi-browser | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/radium-extension.zip) | Estensione Manifest V3 autonoma per Chrome, Brave, Edge e Firefox |

I checksum crittografici di tutti i binari pubblicati sono disponibili in [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/SHA256SUMS.txt).

</details>

> [!NOTE]
> ### 🧩 Registrazione dell'estensione del browser
> L'installer di Windows distribuisce automaticamente i file dell'estensione MV3 in `%LOCALAPPDATA%\Radium\extension\`, registra i manifest del Native Messaging Host (`com.radium.nmh.json` e gli alias dedicati per Chrome, Edge, Brave e Firefox) e scrive le chiavi di registro Chromium per estensioni esterne (`HKCU\Software\Google\Chrome\Extensions\<ID>` ed equivalenti Edge/Brave).
>
> **Versioni portatili:** esegui `scripts\register-native-messaging.ps1` una sola volta dalla cartella portatile per registrare il Native Messaging Host.
>
> *Nota sulle policy dei browser:* Le versioni recenti di Chrome ed Edge su Windows limitano il caricamento tramite registro di estensioni esterne non pacchettizzate al di fuori del Chrome Web Store / Edge Add-ons o di policy aziendali. Se l'estensione non si attiva automaticamente al riavvio, carica `%LOCALAPPDATA%\Radium\extension\` una volta da `chrome://extensions` → **Modalità sviluppatore** → **Carica estensione non pacchettizzata** (su Firefox: `about:debugging#/runtime/this-firefox` → `manifest.firefox.json`).

<br>

<a id="key-features"></a>
## Funzionalità principali

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-new-download-dialog.png" alt="Finestra Nuovo download di Radium con verifica preliminare dei metadati, rilevamento categoria e calcolo spazio su disco" width="100%">
      <br>
      <sub>Finestra immediata per aggiungere download con verifica preliminare, scelta cartella e controllo spazio su disco.</sub>
      <h3>Intercettazione intelligente e verifica preliminare</h3>
      Che arrivi dall'estensione del browser, dal monitoraggio degli appunti o da un URL inserito a mano, Radium valida la richiesta prima di impegnare banda.
      <br><br>
      <b>Capacità:</b>
      <ul>
        <li>Ispezione preliminare degli header (<code>HEAD</code>/<code>Range</code>) e decodifica nomi file RFC 5987 / 6266</li>
        <li>Calcolo in tempo reale dello spazio libero sul volume con preallocazione sicura su disco</li>
        <li>Selezione dinamica della qualità del flusso (Migliore, Solo video, Solo audio)</li>
        <li>Difesa contro path traversal (rimuove <code>..</code> e gli Alternate Data Stream NTFS <code>:</code>)</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-add-torrent-dialog.png" alt="Finestra Aggiungi torrent di Radium con albero selettivo dei file, ispezione dimensioni e opzioni di verifica" width="100%">
      <br>
      <sub>Finestra nativa Aggiungi torrent con albero selettivo dei file, ispezione metadati e stima dello spazio su disco.</sub>
      <h3>BitTorrent con libtorrent-rasterbar (v1 e v2/ibrido)</h3>
      Aggiungi direttamente file `.torrent` o collegamenti magnet. Radium analizza i metadati, mostra la gerarchia dei file e ti permette di scegliere i singoli file con un controllo moderno dello sciame.
      <br><br>
      <b>Capacità:</b>
      <ul>
        <li>Metadati magnet BEP 9, torrent BEP 52 v2/ibridi, uTP, crittografia MSE/PE, PEX, LSD, UPnP/NAT-PMP e IPv6</li>
        <li>HTTP WebSeeds BEP 19 (<code>AddWebSeedsToTask</code>), normalizzazione tracker e DHT persistente / ripresa rapida</li>
        <li>Limiti di ratio e tempo di seeding per singolo torrent più blocklist IP PeerGuardian P2P / CIDR in O(log N)</li>
        <li>Albero selettivo interattivo, modalità streaming sequenziale, creazione torrent e cartelle monitorate</li>
      </ul>
    </td>
  </tr>
  <tr>
    <td colspan="2" valign="top">
      <img src="../../docs/images/readme/radium-settings-dialog.png" alt="Centro impostazioni di Radium con limiti di connessione, cartelle per categoria, proxy e stato integrazione browser" width="100%">
      <br>
      <sub>Centro impostazioni completo: concorrenza delle connessioni, instradamento cartelle per categoria, proxy e stato IPC del browser.</sub>
      <h3>Configurazione avanzata e integrazione nativa di sistema</h3>
      Personalizza ogni aspetto dei trasferimenti: limiti di connessione (1–128), limiti globali di velocità, cartelle predefinite per tipo di file, configurazione proxy (Diretto, Sistema, Manuale, PAC), DNS-over-HTTPS cifrato, elenchi password per archivi e regole d'integrazione con il browser.
    </td>
  </tr>
</table>

### Hardening dei sottosistemi principali

- **DNS cifrato e privacy di rete:** resolver DNS-over-HTTPS JSON conforme a RFC 8484 (Cloudflare, Google, Quad9, HTTPS personalizzato) con validazione rigorosa dei record `A`/`AAAA`, protezioni anti-overflow e cache TTL limitata a 512 voci.
- **Link Grabber, host cloud e Debrid:** acquisizione multi-URL da appunti/HTML con raggruppamento per host e classificazione per categoria, bypass diretto normalizzato per file grandi di Google Drive, Gofile, MediaFire, Rapidgator, motore MEGA nativo, Debrid (Real-Debrid, AllDebrid, Premiumize, TorBox, Mega-Debrid) e Click'n'Load 2.
- **Pianificazione e limitazione della banda:** finestre temporali locali deterministiche di avvio/arresto, backoff sui tentativi, riconciliazione delle finestre trascorse offline, azioni a fine coda (`SLEEP`/`SHUTDOWN`) e rate limiting a doppio token bucket su HTTP, FTP e BitTorrent.
- **Archivi e automazione post-download:** anteprima ed estrazione selettiva ZIP, estrazione supervisionata con `7-Zip` / `NanaZip` / `PeaZip` dentro Windows Job Objects con prova delle password salvate esclusivamente via stdin (fail-fast, massimo 64 tentativi), pianificazione sicura di estrazione sul posto ed eliminazione nel Cestino di Windows (`SHFileOperationW`).
- **Site Grabber:** crawler BFS limitato con tetto di profondità (1–5) e pagine, estrazione link HTML/CSS, propagazione dell'URL base dopo redirect e difese SSRF rigorose contro destinazioni private, loopback o multicast.
- **Scansione antivirus e integrità:** controllo post-download con Windows Defender (`MpCmdRun.exe`) e modalità di blocco rigorosa (`av_strict_mode`), verifica SHA-256 tramite `BCrypt` e 13 target libFuzzer.
- **Controllo remoto, invio in LAN, CLI e AI (MCP):** Web UI remota autenticata (`Bearer` / `Radium-Sig` in tempo costante), **Invia al dispositivo** in LAN (`POST /api/v1/handoff` + beacon di scoperta UDP `RDM1`), aria2 JSON-RPC, server MCP stdio per assistenti AI e `radium-cli.exe` autonomo con opzioni compatibili IDM (`/d /p /f /n /a /s /q`).
- **Recupero link scaduti e mirror:** se un link scade, ricatturalo dal browser e Radium riprenderà la stessa attività dal nuovo indirizzo dopo aver verificato che si tratti dello stesso file. Gli URL mirror aggiuntivi vengono verificati tramite campionamento del contenuto prima dell'uso.
- **Motore MEGA nativo:** download nativi di file e cartelle MEGA con ripresa — senza schede del browser né strumenti esterni.
- **Privacy (zero telemetria):** Radium non include telemetria, analytics né account. Contatta esclusivamente gli host da cui scarichi, il resolver DNS scelto e i server di aggiornamento/strumenti quando richiesto.
- **Nota sulla roadmap:** pass-through SponsorBlock, finestra Link Grabber, selettore preset di temi, abbinamento LAN, UX Debrid e cablaggio del menu anteprima desktop (`IDM_CTX_PREVIEW_DOWNLOAD` → `DownloadController::GetPreviewUrl`) sono già collegati nel codice. *Hedged racing* (politica testata, disabilitata in produzione), regole UI complete per sito e dispatch di `GalleryDownloader` restano pianificati/parziali in [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md). TeraBox non è supportato.

<br>

<a id="light-and-dark-themes"></a>
## Temi chiaro e scuro

Radium è progettato su misura per Windows 10 / 11 con supporto di prima classe sia per l'estetica chiara sia per quella scura. In ambienti luminosi come in postazioni poco illuminate, l'intera interfaccia — tabelle, barre di avanzamento e finestre di configurazione — si adatta con coerenza.

<p align="center">
  <img src="../../docs/images/readme/radium-main-window-light.png" alt="Finestra principale di Radium Download Manager in modalità chiara con stile Win32 nativo pulito" width="100%">
  <br>
  <sub><b>Interfaccia in modalità chiara:</b> aspetto nitido pensato per la luce diurna con contrasto adattivo, controlli arrotondati e cambio tema istantaneo.</sub>
</p>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>☀️ Modalità chiara</h3>
      <ul>
        <li><b>Estetica:</b> sfondo bianco moderno ad alto contrasto (<code>#FFFFFF</code>), superfici neutre chiare (<code>#F5F7F9</code>) e separatori morbidi (<code>#E1E8ED</code>).</li>
        <li><b>Accento primario:</b> azzurro cielo raffinato (<code>#168BCB</code>) per selezioni, focus e indicatori di avanzamento attivi.</li>
        <li><b>Tipografia:</b> testo antracite scuro (<code>#202124</code>) e metadati secondari ardesia (<code>#656B73</code>) conformi ai target di leggibilità WCAG AAA.</li>
        <li><b>Tematizzazione nativa Windows:</b> integrazione fluida con i controlli tema <code>Explorer</code> di Windows e leggeri accenti traslucidi.</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <h3>🌙 Modalità scura</h3>
      <ul>
        <li><b>Estetica:</b> sfondo ardesia profondo (<code>#0F172A</code> / <code>#161618</code>) con superfici blu notte in rilievo (<code>#1E293B</code> / <code>#28282E</code>).</li>
        <li><b>Accento primario:</b> rosso corallo distintivo (<code>#FF4757</code>) fedele all'identità classica di Radium, abbinato ai badge di streaming viola celeste (<code>#8B5CF6</code>).</li>
        <li><b>Tipografia:</b> testo bianco caldo nitido (<code>#F8FAFC</code>) con etichette secondarie ardesia attenuato (<code>#94A3B8</code>) per il comfort notturno.</li>
        <li><b>Tematizzazione nativa Windows:</b> stile completo <code>DarkMode_Explorer</code> con cornici scure e discreta illuminazione dei bordi.</li>
      </ul>
    </td>
  </tr>
</table>

### Cambio dinamico del tema, 10 preset WCAG-AA e rilevamento di sistema
- **10 preset curati integrati:** `Radium Dark`, `Radium Light`, `Classic Win32`, `High Contrast`, `Metro Blue`, `Fluent Slate`, `Emerald`, `Aero Glass`, `Nord` e `Solarized Dark` — tutti verificati per garantire un contrasto del testo **WCAG AA (`>= 4.5:1`)** sia sullo sfondo della finestra sia sulle superfici (`src/ui/design/theme_presets.hpp`).
- **Sincronizzazione di sistema (`system`):** monitora e segue automaticamente il tema app di Windows (`AppsUseLightTheme` nel registro di Personalizzazione). Cambiando il tema di Windows, Radium si aggiorna all'istante senza riavvio.
- **Modalità fisse e persistenza:** fissa qualsiasi tema dalla barra degli strumenti o dalle impostazioni; la scelta viene applicata subito e mantenuta ai riavvii successivi.

<br>

<a id="multilingual-interface"></a>
## Interfaccia multilingua

Radium è progettato fin dalle fondamenta per un pubblico globale. L'internazionalizzazione è integrata nativamente nell'applicazione desktop Win32 tramite cataloghi linguistici ISO standard e risorse offline, senza alcuna dipendenza web esterna.

> [!NOTE]
> **Traduzioni del README rispetto alle lingue dell'applicazione:**
> Per mantenere il repository ordinato e gestibile, la documentazione completa su GitHub è fornita in **12 lingue principali di README** (selezionabili in alto). L'**applicazione desktop Radium**, tuttavia, include cataloghi nativi integrati per **24 lingue e sistemi di scrittura**!

### Funzionalità multilingua chiave
- **Selezione rapida nelle Impostazioni:** cambia la lingua dell'app all'istante dal **Centro impostazioni** (scheda `General`) o dalla voce lingua nella barra laterale.
- **Sistemi di scrittura nativi:** tutte le lingue appaiono nella loro scrittura originale (es. *日本語*, *한국어*, *العربية*, *Русский*) per essere riconosciute subito.
- **Cambio immediato e persistenza:** la nuova lingua aggiorna dinamicamente l'interfaccia e viene ricordata al riavvio.
- **Rilevamento automatico della locale di sistema:** al primo avvio Radium interroga `GetUserDefaultLocaleName` per allinearsi automaticamente alla lingua di Windows.
- **Offline e autosufficiente:** le stringhe vengono caricate dai cataloghi JSON locali (`translations/desktop.json`) con fallback automatico all'inglese per eventuali chiavi mancanti.
- **Fedeltà Unicode e di scrittura:** pipeline Unicode nativa ISO C++20 con UTF-8 interno e `std::wstring` ai confini Win32, con layout da destra a sinistra (RTL) pensato per arabo (`ar-SA`) e persiano (`fa-IR`).

<br>

<a id="performance-benchmarks"></a>
## Benchmark di prestazioni

> **550.18 MiB/s media, 574.62 mediana rispetto a IDM con 200.39 di media. 10/10 vittorie in loopback, 4/10 round con rallentamenti; la DS del throughput è 95.83 MiB/s (obiettivo `<50 MiB/s` non raggiunto).**

Radium (**Candidato 1**: Experiment D + raccolta fuori ordine dei completamenti via `WaitForMultipleObjects`) contro **Internet Download Manager (IDM)** su **10 round accoppiati alternati** (`http://127.0.0.1:8080/test_2gb.bin`, file virtuale da **2 GiB / 2.147.483.648 byte**, **8 connessioni simultanee**, pausa di raffreddamento disco/Defender prima di ogni round). La verifica byte per byte è passata **10/10** per entrambe le applicazioni.

| Metrica | Radium (media / mediana) | IDM (media / mediana) | Dispersione Radium (DS / IQR) | Nota |
| :--- | ---: | ---: | ---: | :--- |
| **Throughput (MiB/s)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | Min `349.34` · max `694.23` (DS `<50` non raggiunta) |
| **Tempo totale (orologio, s)** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | Trasferimento + unione (3.85 s + 0.18 s media) |
| **Tempo di unione (s)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | Commit file sparso singolo vs unione parti |
| **RAM di picco (MB)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | RAM media: `38.03 MB` vs `40.42 MB` |
| **Tempo CPU esatto (CPU·s)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | `user + system` via `psutil.cpu_times()` |

```mermaid
xychart-beta
    title "Throughput loopback accoppiato su 10 round (MiB/s, 8 connessioni, file virtuale 2 GiB)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "Throughput (MiB/s)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

<sub><i>Barre: Radium (Candidato 1) · Linea: IDM · <code>*</code> indica i round di Radium con campionamenti transitori <code>&lt;50 MiB/s</code> (R2: 2, R4: 3, R5: 9, R8: 1; 15 campionamenti totali contro 42 in Experiment D, DS <code>163.91 → 95.83 MiB/s</code>). I round senza rallentamenti (n=6) hanno registrato una media di <code>611.22 MiB/s</code> con <code>46.03 MiB/s</code> di DS; scritture Win32 dirette senza buffer sullo stesso SSD NVMe mostravano comunque una DS di <code>110.5 MiB/s</code> (<code>222.5–378.8 MiB/s</code>). Connessioni HTTP totali aperte (max 8 simultanee): Radium <code>11.70</code> di media (<code>9–17</code>) contro IDM <code>13.00</code> di media (<code>10–17</code>).</i></sub>

> **Configurazione di test e metodologia**
> - **Hardware:** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **Sistema operativo:** Microsoft Windows 11 Pro Build 26300
> - **Harness:** `benchmarks/bench_server.py` (`--mode raw`, file virtuale 2 GiB, buffer riutilizzabile da 1 MiB) · campionamento `psutil` ogni 250 ms · ordine alternato (`Radium→IDM` dispari, `IDM→Radium` pari) · attesa raffreddamento fino a scrittura disco `< 5 MB/s` e `MsMpEng.exe < 15%`.

- **WAN simulata (verificata tramite unit test):** `--rate-limit-mbps` in `bench_server.py` vale **per connessione**. A **200 Mbps aggregati** (`25 Mbps × 8 connessioni = 23.84 MiB/s`, latenza 40 ms), il Candidato 1 ha misurato **23.87 MiB/s (100.1%)**.
- **Stato HTTPS pubblico:** GitHub Releases HTTP 206 (`62,954,096` byte) **superato** (`rc=0`, `34.80 s`, `1.73 MB/s`, percorso esterno variabile). Hetzner, OVH, download HTTPS pubblici simultanei e pausa/ripresa HTTPS pubblica restano **non verificati** per guasti host/rete nell'ambiente di test.
- **Ambito:** questi risultati riguardano solo lo scenario loopback locale testato e non rivendicano una superiorità universale su IDM con ogni rete o disco. Consulta [`benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md) per la **tabella completa a 15 colonne per round** e l'analisi dei rallentamenti, e [`benchmarks/bench_realworld.py`](../../benchmarks/bench_realworld.py) per eseguire benchmark HTTPS reali (**8 vs 128 connessioni**).

<br>

<a id="high-performance-download-engine"></a>
## Motore di download ad alte prestazioni

Radium implementa un motore HTTP/HTTPS segmentato concorrente *in-process* ispirato a [Brisk](https://github.com/BrisklyDev/brisk), potenziato con una politica adattiva di suddivisione con isteresi.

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

1. **Verifica preliminare:** invia una richiesta byte-range per verificare il supporto agli intervalli, determinare la dimensione del contenuto ed estrarre il nome file suggerito dal server.
2. **Avvio progressivo:** apre una prima connessione. Se il server supporta i byte-range, i worker di segmento scalano fino al limite configurato (**predefinito 8, sbloccabile fino a 128**).
3. **Work-stealing adattivo e suddivisione fine della coda:** quando un worker completa il proprio intervallo, divide il blocco residuo più grande applicando una **soglia minima di `16 KiB`** e una **finestra di richiesta massima adattiva di `64 MiB`** per eliminare i segmenti ritardatari finali.
4. **Budget di scrittura su due livelli e `STALL_GAPS` adattivo:** `GlobalWriteBudget` mantiene stabilmente `32 MiB` e si espande dinamicamente fino a `256 MiB` (nei limiti della RAM libera) durante gli stalli di `FlushFileBuffers` NTFS tramite una guardia RAII. Ogni segmento traccia `PauseForDiskWait` / `ResumeFromDiskWait` e ripristina i socket bloccati con `max(2000 ms, 4 × longest_gap_ms)` senza falsi positivi su dischi lenti.
5. **Rollback dei rifiuti e passaggio portatile `.radpart.json`:** risposte di sotto-intervallo non valide (`200 OK` / `416`) vengono annullate in modo pulito senza corruzione. Gli intervalli completati possono essere ripresi su altre cartelle o PC tramite i manifest `<file>.part.radpart.json`.
6. **Commit atomico:** i segmenti scrivono in un file isolato `*.part` su archiviazione NTFS sparsa (`FSCTL_SET_SPARSE`). Al raggiungimento del 100% di tutti i segmenti, il file viene rinominato atomicamente nel percorso finale.

Vedi [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) e [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) per lo stato attuale di implementazione e verifica.

<br>

<a id="bittorrent-downloads"></a>
## Download BitTorrent

Radium include un motore **libtorrent-rasterbar (`2.1.3`)** dedicato e rafforzato per file `.torrent` locali e collegamenti magnet:

- **Stack protocollare moderno completo:** recupero metadati magnet BEP 9, torrent BEP 52 v2/ibridi (`btmh`), trasporto uTP, crittografia MSE/PE (`prefer_rc4=false`), PEX, LSD, mappatura porte UPnP/NAT-PMP e IPv6.
- **Sicurezza e hardening del motore:** impone `validate_https_trackers`, `ssrf_mitigation` integrata di libtorrent 2.x, singola connessione per IP (`allow_multiple_connections_per_ip=false`), `close_redundant_connections`, `strict_end_game_mode` e `no_atime_storage` per ridurre il carico di metadati NTFS.
- **Accelerazione dello sciame e controlli:** HTTP WebSeeds BEP 19 (`AddWebSeedsToTask`), normalizzazione deduplicata dei tracker (`http`/`https`/`udp`), limiti di ratio e tempo di seeding per torrent (`SeedPolicy`) e blocklist IP PeerGuardian P2P / CIDR in O(log N).
- **Albero selettivo e streaming:** finestra interattiva con l'intera gerarchia per download selettivo, modalità anteprima sequenziale, creazione torrent e cartelle monitorate.
- **WebUI integrata e API torrent:** WebUI scura, priva di dipendenze e sicura contro XSS sulla porta `8463` con autenticazione a codice di abbinamento, diagnostica dello sciame in tempo reale (`/api/torrents/swarm`), commutazione sequenziale (`/api/torrents/sequential`), stato IPFilter (`/api/torrents/ipfilter/status`) e filtro feed RSS (`/api/torrents/rss/filter`).
- **Binario leggero e protetto:** compilato con ASLR, HighEntropyVA, DEP, Control Flow Guard imposto dal sistema operativo (`/guard:cf`) e **Intel CET Hardware Shadow Stack (`/CETCOMPAT`)** in un eseguibile Win32 nativo da **16.54 MB** (0 esportazioni PE, nessun PDB distribuito).
- **Ripristino dopo arresti anomali:** dati fast-resume, stato DHT persistente e bitfield dei pezzi verificati vengono salvati in modo pulito per una ripresa immediata al riavvio.

Vedi [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) e [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md).

<br>

<a id="adaptive-stream-pipeline"></a>
## Pipeline di streaming adattivo

Per contenuti multimediali tramite HLS, DASH, YouTube o gallerie di immagini, Radium combina un **worker di streaming nativo in C++20 (compatibile con `N_m3u8DL-RE`)** con l'esecuzione supervisionata di `yt-dlp`, `FFmpeg` e `gallery-dl`:

- **Motore nativo HLS/DASH in C++20:** supporta `#EXT-X-BYTERANGE` (offset progressivo), `#EXT-X-DISCONTINUITY`, `#EXT-X-MAP` per segmento, **ripresa con identità di variante `VodProof`** (rimuove i parametri di firma effimeri per riprendere in sicurezza URL firmati ruotati), cursore live HLS vincolato a `[1s, 10s]`, `--skip-unavailable` e decrittazione `BCrypt` AES-128-CBC fail-closed.
- **Resilienza YouTube e ranking intelligente:** rileva automaticamente `Deno > Node > Bun > QuickJS`, abilita `--remote-components ejs:github`, collega provider locali `bgutil` di PO-token, applica i TTL reali `expire=` (margine di 60 s) e ordina i formati per HDR/DV, lingua/traccia originale preferita e compatibilità contenitore (fallback `MP4 → MKV`) con protezioni `plain_id`.
- **Proxy di anteprima e ritaglio clip:** `StreamPrefetchHttpServer` loopback autenticato con token, dotato di **tailing su disco `.part`**, **cache chunk LRU da 32 MiB** e riscrittura live delle playlist `RewriteM3u8PlaylistUris()` — più uno slicer byte-range ISOBMFF `sidx` v0/v1 per download fMP4 ritagliati.
- **Post-elaborazione e strumenti gestiti:** capitoli automatici, metadati contenitore, miniature di copertina, conversione solo audio (`mp3`/`m4a`/`opus`/`flac`/`wav`), unione capitoli **SponsorBlock** `FFMETADATA1` con sweep-line e SHA-256 k-anonimo (protetta da injection), più verifica SHA-256 `BCrypt` degli strumenti con sostituzione atomica `.old-N` per eseguibili bloccati su Windows.
- **Sandboxing con Job Objects e zero perdite di credenziali:** i worker esterni girano in Windows Job Objects (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) con file temporanei di credenziali protetti da ACL ed eliminati all'uscita.
- **Gallerie di immagini:** adattatore supervisionato `gallery-dl` con allowlist rigorosa `http`/`https` e terminatore `--` contro l'injection di flag.

Vedi [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) e [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) per l'ambito attuale della pipeline di streaming.

I flussi protetti da DRM non sono supportati; Radium rifiuta le segnalazioni DRM riconosciute anziché tentarne la decrittazione.

<br>

<a id="browser-integration"></a>
## Integrazione con il browser

Radium include un'estensione Manifest V3 pulita e leggera compatibile con Google Chrome, Brave, Microsoft Edge e Mozilla Firefox.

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

- **Fail-open su scadenza di cattura e semantica di consegna incerta:** trattiene `onDeterminingFilename` su Chromium con una `deadline` RPC esplicita così che il desktop non apra mai finestre in ritardo. Distingue `deliveryNotSent` (ritentativo/fallback sicuro) da `deliveryUncertain` (nessun download duplicato) con backoff di 5 s se l'host è assente.
- **Disciplina di cookie e privacy:** isola i cookie CHIPS `partitionKey.topLevelSite`, inoltra i flag `storeId`/`incognito`, impone `SameSite=Strict` e protezioni anti-blocco account nei probe speculativi, raccoglie gli header `Set-Cookie` e preserva `content-type` con validazione UTF-8 rigorosa in POST (salta `multipart/*`).
- **Rilevamento media profondo e cattura massiva:** hook nel contesto `MAIN` + cattura del corpo manifest per `Content-Type` (`mpegurl`/`dash+xml`), `AttributionLedger` (proprietà `lockedByMse`), RPC in-page `video.lookup`/`video.poll` per la scala qualità (sicuro in navigazione privata) ed `extractAllPageImages()` (esplora `<img>`, `srcset` e shadow DOM aperti).
- **Zero esposizione su localhost:** comunica esclusivamente via Native Messaging verso una Windows Named Pipe per utente protetta da ACL (`\\.\pipe\Radium_IPC_<UserSID>`).
- **Resilienza ai riavvii del Service Worker:** attende il ripristino di `chrome.storage.session` prima di intercettare download e ripulisce i record conclusi tramite `chrome.downloads.onChanged`.

Vedi [`docs/BROWSER_CAPTURE_PARITY.md`](../BROWSER_CAPTURE_PARITY.md) e [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).

<br>

<a id="under-the-hood"></a>
## Sotto il cofano

```mermaid
flowchart TD
    Ext["Estensione browser<br><i>(Manifest V3)</i>"] -->|stdio| NMH["Native Messaging Host<br><code>radium-nmh.exe</code>"]
    NMH -->|Named Pipe<br><code>Radium_IPC_&lt;SID&gt;</code>| IPC["Server IPC<br><i>(JSON-RPC 2.0)</i>"]

    CLI["Interfaccia CLI<br>modalità eseguibili"] --> Ctrl
    IPC --> Ctrl["Download Controller<br><i>(Orchestratore centrale)</i>"]

    Ctrl <--> DB[("Archivio SQLite 3<br><i>Modalità WAL</i>")]
    Ctrl <--> UI["Interfaccia desktop<br><i>(Win32 / GDI)</i>"]
    Ctrl --> Engine["Motore HTTP segmentato<br><i>(WinHTTP, range concorrenti)</i>"]
    Ctrl --> Torrent["libtorrent-rasterbar<br><i>(BEP 52 v2, DHT, PEX, uTP)</i>"]
    Ctrl --> WorkerMgr["Gestore worker streaming<br><i>(Windows Job Object)</i>"]
    Torrent --> Disk

    WorkerMgr --> N_M3U8["N_m3u8DL-RE<br><i>Analisi flussi</i>"]
    WorkerMgr --> FFMPEG["FFmpeg<br><i>Muxing e verifica</i>"]

    Engine --> Disk[("Archiviazione locale<br><i>Commit atomico</i>")]
    WorkerMgr --> Disk
```

### Principi architetturali chiave
- **Efficienza nativa:** compilato con MSVC 19.38+ (`/std:c++20`, `/permissive-`, `/W4`, `/WX`). Unicode ovunque con `std::wstring` ai confini Win32 e UTF-8 internamente.
- **Isolamento dei processi:** streaming di rete e muxing FFmpeg operano in processi separati dentro Windows Job Objects. Un crash del decoder non farà mai cadere l'app desktop né corromperà i download attivi.
- **Stato sempre coerente:** avanzamento, offset di byte e partizioni attive sono tracciati in tempo reale in SQLite. In caso di blackout, Radium ripristina la mappa dei segmenti al riavvio.
- **Istanza singola Win32 IPC:** avviare `radium.exe` quando un'istanza è già attiva ripristina automaticamente la finestra esistente portandola in primo piano.

Vedi [`docs/ARCHITECTURE_BOUNDARIES.md`](../ARCHITECTURE_BOUNDARIES.md) e [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md).

<br>

## Compilazione dal codice sorgente

Per compilare Radium dai sorgenti servono **Windows 10 / 11**, **Visual Studio 2022** (Sviluppo di applicazioni desktop con C++) e **CMake 3.25 o successivo**:

```powershell
git clone --recursive https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
# Richiede VCPKG_ROOT che punti a un'installazione di vcpkg (dipendenze in vcpkg.json: libtorrent, curl[http2,ssl])
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

I binari compilati vengono prodotti in `build/radium-x64/Release/`. Vedi [`CMakePresets.json`](../../CMakePresets.json) e [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md#2-build-systems-inventory).

<br>

<a id="testing-and-verification"></a>
## Test e verifica

Radium è supportato da suite automatizzate C++20 (unit, core, adversarial, fuzz) e test JS per l'estensione del browser:

| Suite | Risultato verificato |
| :--- | :--- |
| `radium_unit_tests.exe` (incl. adversarial, parità e suite Fase 0/1 #97–#103) | **103 / 103 suite PASSED** |
| `radium_core_tests.exe` (scheduler, SQLite WAL, prestazioni layout, handoff speculativo) | **32 / 32 suite PASSED** |
| `node tests/test_extension_detection.js` | **20 / 20 suite (29 / 29 scenari limite) PASSED** |
| Target libFuzzer (`.github/workflows/fuzz.yml`) | **14 target** |
| `scripts/check_wiring.py` gate dead-code e call-site (in CI) | **189 file analizzati (bloccante in CI; 0 eccezioni)** |
| `scripts/check_translations.py` gate parità traduzioni (in CI) | **24 lingue × 40 chiavi (0 mancanti, 0 superflue, 0 errori segnaposto)** |
| `scripts/check_docs_claims.py` gate verifica documentazione (in CI) | **Verificato contro `docs/REPO_TRUTH.md` e `benchmarks/RESULTS.md`** |

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

Il repository include suite C++ di regressione, estensione browser e integrazione. Consulta i documenti di audit e verifica:
- [Audit di verità del repository (REPO_TRUTH.md)](../REPO_TRUTH.md)
- [Registro di ambito (SCOPE_LEDGER.md)](../SCOPE_LEDGER.md)
- [Indice della documentazione (INDEX.md)](../INDEX.md)
- [Workflow di rilascio Windows](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## Compatibilità con i server HTTP

Radium utilizza download segmentati solo dopo che il server ha confermato risposte di intervallo valide `206 Partial Content`. Quando il supporto agli intervalli non è disponibile, usa una singola connessione. Se una richiesta di intervallo successiva restituisce `200 OK` o dati di intervallo non validi, Radium rifiuta la risposta prima di scriverla e restituisce il lavoro non iniziato per una continuazione sicura. La ripresa utilizza i progressi salvati e i validatori remoti quando disponibili; se la risorsa remota è cambiata, potrebbe essere necessario riavviare. Il supporto dipende dal server e dalla risorsa.

## Partecipa alla beta

Radium viene distribuito con **zero telemetria**: contiamo sul feedback reale dei beta tester per rifinire i casi limite tra diversi ISP, CDN e browser.

- **Discutere e condividere benchmark:** [GitHub Discussions](https://github.com/alve33/Radium-Download-Manager/discussions)
- **Segnalare un bug con diagnostica:** in Radium apri **Help → Report Bug with Diagnostics** per generare un `.zip` diagnostico anonimizzato (ultime 5.000 righe di log, `host_policy.db` ripulito e specifiche di sistema) e aprire una [segnalazione di bug](https://github.com/alve33/Radium-Download-Manager/issues/new?template=bug_report.yml) precompilata.

### Cosa abbiamo bisogno di testare adesso
1. Esegui il benchmark HTTPS reale (TLS 1.3) confrontando **8 vs 128 connessioni** sulla tua linea:
   ```powershell
   python benchmarks/bench_realworld.py --rounds 3 --connections 8 128 --md-out realworld_report.md
   ```
2. Segnala suddivisioni ritardatarie di `tail_policy`, falsi recuperi di `STALL_GAPS` o regressioni dei limiti di connessione specifici di un host indicando CDN/host e allegando il pacchetto diagnostico generato.

<br>

## Contribuire

Segnalazioni di bug e pull request mirate sono benvenute. Leggi [CONTRIBUTING.md](../../CONTRIBUTING.md) e segui le linee guida del repository in [AGENTS.md](../../AGENTS.md).

<br>

<a id="license-and-credits"></a>
## Licenza e crediti

Radium Download Manager è software open source rilasciato sotto **Apache License, Version 2.0** ([Apache-2.0](../../LICENSE)).

### Componenti di terze parti
Radium utilizza [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE) (MIT), [FFmpeg](https://ffmpeg.org/) (LGPL), [Microsoft WIL](https://github.com/microsoft/wil) (MIT), [SQLite](https://www.sqlite.org/) (Pubblico Dominio) e [nlohmann/json](https://github.com/nlohmann/json) (MIT). Vedi [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) e [`NOTICE`](../../NOTICE).

<br>

<p align="center">
  <sub>Radium Download Manager · Download manager open source nativo ad alte prestazioni per Windows.</sub><br>
  <sub>Realizzato in C++20 e Win32. Licenza Apache-2.0.</sub>
</p>
