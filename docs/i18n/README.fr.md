<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Logo officiel de Radium Download Manager" width="128" height="128">
</p>

<p align="center">
  <picture>
    <img alt="Radium Download Manager" src="https://img.shields.io/badge/RADIUM-DOWNLOAD%20MANAGER-e03131?style=for-the-badge&logo=windows11&logoColor=white" height="42">
  </picture>
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <b>Français</b> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Gestionnaire de téléchargements natif en C++20 pour Windows 10 / 11, conçu pour surpasser les alternatives vieillissantes et surchargées.</b><br>
  Moteur HTTP/HTTPS adaptatif jusqu'à 128 connexions · BitTorrent v1/v2 via libtorrent · Pipeline vidéo natif HLS/DASH et YouTube · Capture navigateur MV3 sans port localhost · DoH intégré, analyse Defender, transfert LAN, CLI et serveur MCP.<br>
  Zéro surcharge Electron. <b>41.78 MB</b> de RAM pic moyenne / <b>574.62 MiB/s</b> de débit médian (benchmark loopback sur 10 manches, 8 connexions, vidage NTFS ; ÉT <code>95.83 MiB/s</code>, objectif <code>&lt;50 MiB/s</code> non atteint ; voir les <a href="#performance-benchmarks">statistiques complètes</a>). <sub><i>Benchmark isolé du moteur (128 connexions, sans vidage disque) : 57.21 MB de RAM pic, 387.59 MB/s.</i></sub>
</p>

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Dernière version" src="https://img.shields.io/github/v/release/alve33/Radium-Download-Manager?style=flat-square"></a>
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Télécharger pour Windows" src="https://img.shields.io/badge/Download-Windows%20x64%20(v2.2.2)-0078D4?style=flat-square&logo=windows11"></a>
  <img alt="Langage : C++20" src="https://img.shields.io/badge/Language-ISO%20C%2B%2B20-00599C?style=flat-square&logo=c%2B%2B">
  <img alt="Interface : Win32 native" src="https://img.shields.io/badge/UI-Native%20Win32-22c55e?style=flat-square">
  <img alt="Extension : Manifest V3" src="https://img.shields.io/badge/Extension-Manifest%20V3-eab308?style=flat-square&logo=googlechrome">
  <img alt="Licence : Apache-2.0" src="https://img.shields.io/badge/License-Apache--2.0-blue.svg?style=flat-square">
  <a href="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml"><img alt="Build de release Windows" src="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#quick-overview"><b>Aperçu</b></a> ·
  <a href="#downloads--installation"><b>Téléchargements</b></a> ·
  <a href="#key-features"><b>Fonctionnalités</b></a> ·
  <a href="#light-and-dark-themes"><b>Thèmes</b></a> ·
  <a href="#multilingual-interface"><b>Langues</b></a> ·
  <a href="#performance-benchmarks"><b>Benchmarks vs IDM</b></a> ·
  <a href="#high-performance-download-engine"><b>Moteur de téléchargement</b></a> ·
  <a href="#bittorrent-downloads"><b>BitTorrent</b></a> ·
  <a href="#adaptive-stream-pipeline"><b>Pipeline de flux</b></a> ·
  <a href="#browser-integration"><b>Capture navigateur</b></a> ·
  <a href="#under-the-hood"><b>Architecture</b></a> ·
  <a href="#testing-and-verification"><b>Vérification</b></a> ·
  <a href="#license-and-credits"><b>Licence et crédits</b></a>
</p>

<br>

<p align="center">
  <img src="../../docs/images/readme/radium-main-window.png" alt="Fenêtre principale de Radium Download Manager affichant les téléchargements segmentés actifs, les débits et les filtres par catégorie" width="100%">
  <br>
  <sub>Fenêtre principale de Radium : thème sombre Deep Charcoal, barres de progression segmentées en direct, télémétrie de débit et de taille, et filtres par catégorie.</sub>
</p>

<br>

## État d'avancement et périmètre

Toutes les affirmations ci-dessous renvoient directement à [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) et [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) (contrôlés automatiquement par `scripts/check_docs_claims.py`).

- **Fonctionnalités du moteur principal livrées :** moteur HTTP/HTTPS à 128 connexions (découpage fin de queue à `16 KiB`, budget d'écriture NTFS à deux niveaux, reprise portable `.radpart.json`), DoH (RFC 8484), analyse Windows Defender (`MpCmdRun.exe`), CLI autonome (`radium-cli.exe`), extraction sélective ZIP et archives externes, planificateur et limiteur de débit à double seau à jetons, 10 thèmes WCAG-AA et 24 langues d'interface hors ligne.
- **Fonctionnalités de capture navigateur livrées :** extension Chromium MV3 (Chrome, Brave, Edge) communiquant via des Windows Named Pipes protégés par ACL (`radium-nmh.exe`, zéro port localhost). *(La prise en charge d'un module temporaire Firefox est câblée via `manifest.firefox.json` — voir [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).)*
- **Fonctionnalités BitTorrent livrées :** BitTorrent v1 et v2/hybride (`btmh` / BEP 52) via `libtorrent-rasterbar` 2.1.3 avec liens magnet BEP 9, WebSeeds BEP 19, uTP, MSE/PE, PEX/LSD, limites de ratio/temps de partage et liste de blocage IP.
- **Fonctionnalités de streaming livrées :** worker natif HLS/DASH en C++20 (`BYTERANGE`, `DISCONTINUITY`, reprise `VodProof`, curseur en direct borné, déchiffrement AES-128 fail-closed).
- **Feuille de route (planifié / non encore livré) :** requêtes en concurrence couverte (*hedged racing* ; politique testée dans `tail_policy.hpp`, désactivée en production), éditeur UI complet de règles par site (le filtrage d'en-têtes côté backend existe dans `site_rule_engine.hpp`), routage en production de `GalleryDownloader` et notifications push WebSocket aria2.
- **Sous-systèmes tiers intégrés :** `libtorrent-rasterbar`, `yt-dlp`, `FFmpeg`, `gallery-dl` et `N_m3u8DL-RE` (voir [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) et [`NOTICE`](../../NOTICE)).
- **Non pris en charge :** déchiffrement DRM, TeraBox, télémétrie/comptes cloud et les méthodes aria2 `addTorrent`/`addMetalink`/`shutdown`/`forceShutdown`/`changePosition`/`changeUri`.

> D'autres capacités telles que le transfert LAN, le serveur MCP (`--mcp`), le RPC aria2, l'interface Web distante, la WebUI torrent, le proxy/menu de prévisualisation, le moteur MEGA, les intégrations Debrid, le collecteur de liens et l'aspirateur de site sont **câblées** dans le code et font l'objet d'une validation terrain plus large (voir [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md#2-wired-but-not-fully-proven)).

<br>

<a id="quick-overview"></a>
## Aperçu rapide

Radium est un gestionnaire de téléchargements léger et rapide pour Windows 10 / 11, pensé pour remplacer les logiciels lourds et truffés de publicités. Il réunit le téléchargement multi-connexions à haute vitesse, la capture vidéo en un clic depuis le navigateur et le multiplexage de flux.

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ Vitesse native</h3>
      Zéro surcharge Electron. Écrit intégralement en C++20 avec Win32 et Direct2D/GDI. Démarre en quelques millisecondes avec une empreinte mémoire maîtrisée (41.97 MB de RAM pic médiane sur 10 manches loopback à 8 connexions avec vidage NTFS ; 57.21 MB en benchmark moteur isolé à 128 connexions sans vidage disque). Voir <a href="../../benchmarks/RESULTS.md">benchmarks/RESULTS.md</a>.
    </td>
    <td width="25%" valign="top">
      <h3>🔀 Moteur adaptatif à 128 workers</h3>
      Monte de 1 à 128 connexions avec répartition équitable initiale, découpage de queue à <code>16 KiB</code>, reprise de fin sans doublon (<code>tail_policy.hpp</code> ; politique de <i>hedged racing</i> testée, pas encore activée en production), filtrage d'en-têtes sensibles (<code>site_rule_engine.hpp</code> ; règles UI par site planifiées), budget d'écriture à deux niveaux (<code>32 MiB → 256 MiB</code> lors des vidages NTFS), pause par segment <code>disk_wait</code>, récupération adaptative des sockets morts <code>STALL_GAPS</code>, cache DoH, plafonds persistants <code>host_policy</code> dans SQLite (conservés après redémarrage avec décroissance sur 7 jours) et transfert durable expurgé via <code>.radpart.json</code>.
    </td>
    <td width="25%" valign="top">
      <h3>🌐 Capture navigateur durcie</h3>
      Extension MV3 pour Chrome, Brave, Edge et Firefox via des Windows Named Pipes protégés par ACL (zéro port localhost). Intègre le <i>fail-open</i> sur délai de capture, la gestion d'incertitude de livraison, le transfert CHIPS/navigation privée/POST, <code>AttributionLedger</code>, la collecte <code>Set-Cookie</code>, <code>video.lookup/poll</code> et l'extraction groupée d'images de page.
    </td>
    <td width="25%" valign="top">
      <h3>🎬 Vidéo pro &amp; BitTorrent</h3>
      Worker natif HLS/DASH en C++20 (reprise <code>VodProof</code>, <code>BYTERANGE</code>, <code>DISCONTINUITY</code>, curseur live borné, AES-128 fail-closed), découpeur de clips par plage d'octets <code>sidx</code>, SponsorBlock <code>FFMETADATA1</code>, classement HDR/langue, <code>gallery-dl</code>, proxy de prévisualisation <code>.part</code> et <b>libtorrent-rasterbar</b> (BEP 52 v2, uTP, MSE/PE, WebSeeds, liste de blocage IP).
    </td>
  </tr>
</table>

<br>

<a id="downloads--installation"></a>
## Téléchargements et installation

La dernière version publiée est **[v2.2.2](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2)**.

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-2.2.2.exe">
    <img alt="Télécharger pour Windows 10/11 (x64)" src="https://img.shields.io/badge/Download%20for%20Windows%2010%2F11%20(x64)-v2.2.2%20Standard%20Installer-0078D4?style=for-the-badge&logo=windows11&logoColor=white" height="46">
  </a>
</p>

<p align="center">
  <sub>Installeur recommandé pour Windows 10 / 11 x64 — inclut Radium, les workers de flux (N_m3u8DL-RE et FFmpeg), le Native Messaging Host et les ressources de l'extension MV3.</sub>
</p>

<details>
<summary><b>Paquets avancés / portables</b> (ARM64, archives ZIP portables, Core, MSIX, sommes de contrôle)</summary>

| Paquet | Architecture | Format | Description |
| :--- | :---: | :---: | :--- |
| **Radium Portable Full** | x64 | [Archive ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Full.zip) | Version portable incluant N_m3u8DL-RE et FFmpeg |
| **Radium Portable Core** | x64 | [Archive ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Core.zip) | Version essentielle ; les outils de flux doivent être fournis séparément |
| **Radium Core Installer** | x64 | [Installeur (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-Core-2.2.2.exe) | Installeur léger sans binaires de flux embarqués |
| **Radium Installer (ARM64)** | ARM64 | [Installeur (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-ARM64-2.2.2.exe) | Installeur natif pour Windows 10 / 11 sur ARM |
| **Radium Portable Full (ARM64)** | ARM64 | [Archive ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-ARM64-Full.zip) | Version portable avec outils de flux ARM64 |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2) | Paquets MSIX non signés prêts pour le Store (certificat de confiance ou Store requis) |
| **Browser Extension (Manual ZIP)** | Multi-navigateurs | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/radium-extension.zip) | Extension Manifest V3 autonome pour Chrome, Brave, Edge et Firefox |

Les empreintes cryptographiques de tous les binaires publiés sont disponibles dans [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/SHA256SUMS.txt).

</details>

> [!NOTE]
> ### 🧩 Enregistrement de l'extension de navigateur
> L'installeur Windows déploie automatiquement les fichiers de l'extension MV3 dans `%LOCALAPPDATA%\Radium\extension\`, enregistre les manifestes du Native Messaging Host (`com.radium.nmh.json` ainsi que les alias propres à Chrome, Edge, Brave et Firefox) et inscrit les clés de registre d'extension externe Chromium (`HKCU\Software\Google\Chrome\Extensions\<ID>` et équivalents Edge/Brave).
>
> **Versions portables :** exécutez `scripts\register-native-messaging.ps1` une seule fois depuis le dossier portable pour enregistrer le Native Messaging Host.
>
> *Note sur les politiques navigateur :* Les versions récentes de Chrome/Edge sous Windows restreignent le chargement via le registre d'extensions externes non empaquetées en dehors du Chrome Web Store / Edge Add-ons ou d'une stratégie d'entreprise. Si l'extension ne s'active pas automatiquement après redémarrage, chargez `%LOCALAPPDATA%\Radium\extension\` une fois depuis `chrome://extensions` → **Mode développeur** → **Charger l'extension non empaquetée** (ou pour Firefox : `about:debugging#/runtime/this-firefox` → `manifest.firefox.json`).

<br>

<a id="key-features"></a>
## Fonctionnalités clés

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-new-download-dialog.png" alt="Boîte de dialogue Nouveau téléchargement de Radium affichant la sonde de métadonnées, la détection de catégorie et le calcul d'espace disque" width="100%">
      <br>
      <sub>Fenêtre d'ajout instantané avec sonde préalable, choix du répertoire et vérification d'espace disque.</sub>
      <h3>Interception intelligente et sonde préalable</h3>
      Qu'il soit déclenché par l'extension navigateur, la surveillance du presse-papiers ou une saisie manuelle, Radium valide chaque requête avant d'allouer la bande passante.
      <br><br>
      <b>Capacités :</b>
      <ul>
        <li>Inspection préalable des en-têtes (<code>HEAD</code>/<code>Range</code>) et décodage de noms de fichiers RFC 5987 / 6266</li>
        <li>Calcul en temps réel de l'espace libre du volume avec préallocation disque sécurisée</li>
        <li>Sélection dynamique de la qualité de flux (Meilleure, Vidéo seule, Audio seul)</li>
        <li>Protection contre la traversée de répertoires (supprime <code>..</code> et les flux alternatifs NTFS <code>:</code>)</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-add-torrent-dialog.png" alt="Boîte de dialogue Ajouter un torrent de Radium affichant l'arborescence sélective des fichiers, l'inspection de taille et les options de vérification" width="100%">
      <br>
      <sub>Boîte de dialogue native d'ajout de torrent avec arborescence sélective, inspection des métadonnées et estimation disque.</sub>
      <h3>BitTorrent avec libtorrent-rasterbar (v1 et v2/hybride)</h3>
      Ajoutez directement vos fichiers `.torrent` ou liens magnet. Radium inspecte les métadonnées, affiche l'arborescence complète et vous permet de sélectionner des fichiers précis avec un contrôle moderne de l'essaim.
      <br><br>
      <b>Capacités :</b>
      <ul>
        <li>Métadonnées magnet BEP 9, torrents BEP 52 v2/hybrides, uTP, chiffrement MSE/PE, PEX, LSD, UPnP/NAT-PMP et IPv6</li>
        <li>HTTP WebSeeds BEP 19 (<code>AddWebSeedsToTask</code>), normalisation des trackers et DHT persistant / reprise rapide</li>
        <li>Limites de ratio et de durée de partage par torrent, plus liste de blocage IP PeerGuardian P2P / CIDR en O(log N)</li>
        <li>Arborescence sélective interactive, mode séquentiel pour lecture en flux, création de torrents et dossiers surveillés</li>
      </ul>
    </td>
  </tr>
  <tr>
    <td colspan="2" valign="top">
      <img src="../../docs/images/readme/radium-settings-dialog.png" alt="Centre de paramètres de Radium affichant les limites de connexion, le routage par catégorie, le proxy et l'état d'intégration navigateur" width="100%">
      <br>
      <sub>Centre de paramètres complet : concurrence des connexions, routage des dossiers par catégorie, proxy et état IPC du navigateur.</sub>
      <h3>Configuration poussée et intégration système native</h3>
      Personnalisez chaque aspect de vos transferts : nombre maximal de connexions (1–128), plafonds de vitesse globaux, dossiers de destination par type de fichier, routage proxy (Direct, Système, Manuel, PAC), DNS-over-HTTPS chiffré, listes de mots de passe d'archives et règles d'intégration navigateur.
    </td>
  </tr>
</table>

### Durcissement des sous-systèmes principaux

- **DNS chiffré et confidentialité réseau :** résolveur DNS-over-HTTPS JSON conforme à la RFC 8484 (Cloudflare, Google, Quad9, HTTPS personnalisé) avec validation stricte des enregistrements `A`/`AAAA`, garde-fous anti-débordement et cache TTL borné à 512 entrées.
- **Collecteur de liens, hébergeurs cloud et Debrid :** capture groupée multi-URL depuis le presse-papiers/HTML avec regroupement par hôte et classement par catégorie, contournement direct normalisé pour gros fichiers Google Drive, Gofile, MediaFire, Rapidgator, moteur MEGA natif, Debrid (Real-Debrid, AllDebrid, Premiumize, TorBox, Mega-Debrid) et Click'n'Load 2.
- **Planification et limitation de débit :** fenêtres horaires locales déterministes de début/fin, relance avec temporisation, réconciliation des fenêtres écoulées hors ligne, actions en fin de file (`SLEEP`/`SHUTDOWN`) et limitation de débit à double seau à jetons sur HTTP, FTP et BitTorrent.
- **Archives et automatisation post-téléchargement :** aperçu et extraction sélective ZIP, extraction supervisée via `7-Zip` / `NanaZip` / `PeaZip` dans des Windows Job Objects avec essai de mots de passe enregistrés uniquement via stdin (échec rapide, plafond de 64 essais), planification d'extraction sur place sécurisée et suppression vers la Corbeille Windows (`SHFileOperationW`).
- **Aspirateur de site (*Site Grabber*) :** robot BFS borné avec profondeur (1–5) et plafond de pages, extraction de liens HTML/CSS, propagation d'URL de base après redirection et défenses SSRF strictes contre les adresses privées, loopback ou multicast.
- **Analyse antivirus et intégrité :** analyse post-téléchargement via Windows Defender (`MpCmdRun.exe`) avec mode strict (`av_strict_mode`), vérification SHA-256 `BCrypt` et 13 cibles libFuzzer.
- **Contrôle distant, transfert LAN, CLI et IA (MCP) :** interface Web distante authentifiée (`Bearer` / `Radium-Sig` en temps constant), transfert LAN **Envoyer vers l'appareil** (`POST /api/v1/handoff` + balise de découverte UDP `RDM1`), JSON-RPC aria2, serveur MCP stdio pour assistants IA et utilitaire autonome `radium-cli.exe` compatible avec les options IDM (`/d /p /f /n /a /s /q`).
- **Reprise de liens expirés et miroirs :** lorsqu'un lien expire, recapturez-le depuis votre navigateur et Radium reprendra la même tâche après avoir vérifié qu'il s'agit du même fichier. Les URL miroirs supplémentaires sont validées par échantillonnage de contenu avant utilisation.
- **Moteur MEGA natif :** téléchargement natif de fichiers et dossiers MEGA avec reprise, sans onglet de navigateur ni outil tiers.
- **Confidentialité (zéro télémétrie) :** Radium n'intègre aucune télémétrie, aucun outil analytique et aucun compte utilisateur. Il contacte uniquement les serveurs de vos téléchargements, votre résolveur DNS et les serveurs de mise à jour/outils à votre demande.
- **Note feuille de route :** le relais SponsorBlock, la fenêtre de capture de liens, le sélecteur de thèmes, l'appairage LAN, l'UX Debrid et le câblage du menu de prévisualisation (`IDM_CTX_PREVIEW_DOWNLOAD` → `DownloadController::GetPreviewUrl`) sont en place dans le code. Le *hedged racing* (politique testée, désactivée en production), les règles complètes par site en UI et le routage `GalleryDownloader` restent planifiés/partiels dans [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md). TeraBox n'est pas pris en charge.

<br>

<a id="light-and-dark-themes"></a>
## Thèmes clair et sombre

Radium est conçu sur mesure pour Windows 10 / 11 avec une prise en charge de premier ordre des esthétiques claire et sombre. En plein jour comme dans un environnement tamisé, toute l'interface — tableaux, jauges de progression et fenêtres de paramètres — s'adapte avec cohérence.

<p align="center">
  <img src="../../docs/images/readme/radium-main-window-light.png" alt="Fenêtre principale de Radium Download Manager en mode clair avec rendu Win32 natif épuré" width="100%">
  <br>
  <sub><b>Interface en mode clair :</b> rendu lumineux et lisible avec contraste adaptatif, contrôles arrondis et bascule instantanée de thème.</sub>
</p>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>☀️ Mode clair</h3>
      <ul>
        <li><b>Esthétique :</b> fond blanc moderne à fort contraste (<code>#FFFFFF</code>), surfaces neutres claires (<code>#F5F7F9</code>) et séparateurs doux (<code>#E1E8ED</code>).</li>
        <li><b>Accent principal :</b> bleu ciel raffiné (<code>#168BCB</code>) pour les sélections, les repères de focus et les barres de progression actives.</li>
        <li><b>Typographie :</b> texte gris anthracite profond (<code>#202124</code>) et métadonnées ardoise (<code>#656B73</code>) répondant aux exigences de lisibilité WCAG AAA.</li>
        <li><b>Thématisation Windows native :</b> intégration fluide avec les contrôles <code>Explorer</code> de Windows et de légères touches translucides.</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <h3>🌙 Mode sombre</h3>
      <ul>
        <li><b>Esthétique :</b> fond ardoise profond (<code>#0F172A</code> / <code>#161618</code>) et surfaces bleu nuit en relief (<code>#1E293B</code> / <code>#28282E</code>).</li>
        <li><b>Accent principal :</b> rouge corail signature (<code>#FF4757</code>) fidèle à l'identité de Radium, accompagné de badges de flux violet céleste (<code>#8B5CF6</code>).</li>
        <li><b>Typographie :</b> texte blanc cassé net (<code>#F8FAFC</code>) et libellés secondaires ardoise adoucis (<code>#94A3B8</code>) pour un confort visuel nocturne.</li>
        <li><b>Thématisation Windows native :</b> style complet <code>DarkMode_Explorer</code>, cadres sombres et liseré subtil.</li>
      </ul>
    </td>
  </tr>
</table>

### Changement dynamique de thème, 10 préréglages WCAG-AA et détection système
- **10 préréglages intégrés :** `Radium Dark`, `Radium Light`, `Classic Win32`, `High Contrast`, `Metro Blue`, `Fluent Slate`, `Emerald`, `Aero Glass`, `Nord` et `Solarized Dark` — chacun vérifié pour respecter le contraste **WCAG AA (`>= 4.5:1`)** sur les fonds de fenêtre et de surface (`src/ui/design/theme_presets.hpp`).
- **Synchronisation système (`system`) :** suit automatiquement le thème d'application de Windows (`AppsUseLightTheme` dans le registre de personnalisation). Tout changement de thème Windows s'applique aussitôt à Radium sans redémarrage.
- **Modes explicites et persistance :** épinglez le thème de votre choix via la barre d'outils ou les paramètres ; la sélection est immédiatement enregistrée et conservée après redémarrage.

<br>

<a id="multilingual-interface"></a>
## Interface multilingue

Radium a été conçu dès le départ pour un public international. L'internationalisation est intégrée nativement au cœur de l'application Win32 avec des catalogues ISO standards et des ressources de traduction hors ligne, sans aucune dépendance web externe.

> [!NOTE]
> **Traductions du README vs langues de l'interface :**
> Pour garder le dépôt clair et maintenable, la documentation GitHub complète est proposée en **12 langues principales de README** (accessibles via le sélecteur en haut de page). L'**application de bureau Radium**, quant à elle, embarque des catalogues natifs pour **24 langues et systèmes d'écriture** !

### Atouts multilingues clés
- **Sélection complète dans les paramètres :** changez de langue instantanément via le **Centre de paramètres** (onglet `General`) ou l'entrée langue de la barre latérale.
- **Systèmes d'écriture natifs :** chaque langue s'affiche dans son écriture authentique (p. ex. *日本語*, *한국어*, *العربية*, *Русский*) afin que chacun repère immédiatement sa langue.
- **Changement instantané et persistance :** le changement de langue actualise l'interface à la volée et persiste d'un démarrage à l'autre.
- **Résolution automatique de la locale système :** au premier lancement, Radium interroge `GetUserDefaultLocaleName` pour s'aligner automatiquement sur la langue d'affichage de Windows.
- **Hors ligne et autonome :** les chaînes sont chargées depuis les catalogues JSON locaux (`translations/desktop.json`) avec repli sur l'anglais pour toute clé manquante.
- **Fidélité Unicode et écritures :** pipeline Unicode natif ISO C++20 utilisant UTF-8 en interne et `std::wstring` aux frontières Win32, avec prise en charge de la mise en page de droite à gauche (RTL) pour l'arabe (`ar-SA`) et le persan (`fa-IR`).

<br>

<a id="performance-benchmarks"></a>
## Benchmarks de performance

> **550.18 MiB/s en moyenne, 574.62 en médiane face à IDM à 200.39 en moyenne. 10/10 victoires en loopback, 4/10 manches avec ralentissements ; l'écart-type du débit est de 95.83 MiB/s (objectif `<50 MiB/s` non atteint).**

Radium (**Candidat 1** : Experiment D + collecte hors ordre des complétions via `WaitForMultipleObjects`) comparé à **Internet Download Manager (IDM)** sur **10 manches appariées alternées** (`http://127.0.0.1:8080/test_2gb.bin`, fichier virtuel de **2 GiB / 2,147,483,648 octets**, **8 connexions simultanées**, refroidissement disque/Defender avant chaque manche). La vérification octet par octet a réussi **10/10** pour les deux logiciels.

| Métrique | Radium (moyenne / médiane) | IDM (moyenne / médiane) | Dispersion Radium (ÉT / EIQ) | Note |
| :--- | ---: | ---: | ---: | :--- |
| **Débit (MiB/s)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | Min `349.34` · max `694.23` (ÉT `<50` non atteint) |
| **Temps total (horloge, s)** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | Transfert + fusion (3.85 s + 0.18 s moy.) |
| **Temps de fusion (s)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | Validation fichier creux unique vs fusion de segments |
| **RAM pic (MB)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | RAM moy. : `38.03 MB` vs `40.42 MB` |
| **Temps CPU exact (CPU·s)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | `user + system` via `psutil.cpu_times()` |

```mermaid
xychart-beta
    title "Débit loopback apparié sur 10 manches (MiB/s, 8 connexions, fichier virtuel 2 GiB)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "Débit (MiB/s)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

<sub><i>Barres : Radium (Candidat 1) · Courbe : IDM · <code>*</code> indique les manches Radium présentant des ticks transitoires <code>&lt;50 MiB/s</code> (R2 : 2, R4 : 3, R5 : 9, R8 : 1 ; 15 ticks au total contre 42 dans Experiment D, ÉT <code>163.91 → 95.83 MiB/s</code>). Les manches sans ralentissement (n=6) ont atteint une moyenne de <code>611.22 MiB/s</code> pour un ÉT de <code>46.03 MiB/s</code> ; des écritures Win32 brutes sans tampon sur le même SSD NVMe affichaient toujours un ÉT de <code>110.5 MiB/s</code> (<code>222.5–378.8 MiB/s</code>). Total des connexions HTTP ouvertes (max 8 simultanées) : Radium <code>11.70</code> en moyenne (<code>9–17</code>) contre IDM <code>13.00</code> en moyenne (<code>10–17</code>).</i></sub>

> **Banc de test et méthodologie**
> - **Matériel :** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **OS :** Microsoft Windows 11 Pro Build 26300
> - **Harnais :** `benchmarks/bench_server.py` (`--mode raw`, fichier virtuel 2 GiB, tampon réutilisable 1 MiB) · échantillonnage `psutil` toutes les 250 ms · ordre alterné (`Radium→IDM` impair, `IDM→Radium` pair) · attente de refroidissement jusqu'à écriture disque `< 5 MB/s` et `MsMpEng.exe < 15%`.

- **WAN simulé (vérifié par test unitaire) :** `--rate-limit-mbps` dans `bench_server.py` s'applique **par connexion**. À **200 Mbps cumulés** (`25 Mbps × 8 connexions = 23.84 MiB/s`, latence 40 ms), le Candidat 1 a mesuré **23.87 MiB/s (100.1%)**.
- **Statut HTTPS public :** GitHub Releases HTTP 206 (`62,954,096` octets) **validé** (`rc=0`, `34.80 s`, `1.73 MB/s`, route externe variable). Hetzner, OVH, les téléchargements HTTPS publics simultanés et la pause/reprise HTTPS publique restent **non vérifiés** en raison d'incidents d'hôte/réseau dans l'environnement de test.
- **Portée :** ces résultats ne concernent que la configuration loopback locale testée et ne prétendent pas à une supériorité universelle sur IDM pour tous les réseaux ou disques. Consultez [`benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md) pour le **tableau détaillé à 15 colonnes par manche** et l'analyse des ralentissements, ainsi que [`benchmarks/bench_realworld.py`](../../benchmarks/bench_realworld.py) pour lancer des tests HTTPS réels (**8 vs 128 connexions**).

<br>

<a id="high-performance-download-engine"></a>
## Moteur de téléchargement haute performance

Radium implémente un moteur HTTP/HTTPS segmenté concurrent *in-process* inspiré de [Brisk](https://github.com/BrisklyDev/brisk), enrichi d'une politique adaptative de découpage à hystérésis.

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

1. **Sonde préalable :** envoie une requête de plage d'octets pour vérifier la prise en charge des plages, connaître la taille du contenu et extraire le nom de fichier suggéré par le serveur.
2. **Montée en charge initiale :** ouvre une connexion initiale. Si le serveur accepte les plages d'octets, des workers de segments supplémentaires montent jusqu'à la limite configurée (**8 par défaut, déblocable jusqu'à 128**).
3. **Vol de travail adaptatif et découpage fin de queue :** dès qu'un worker termine sa plage, il coupe le plus grand bloc restant avec un **plancher de découpage de `16 KiB`** et une **fenêtre de requête adaptative de `64 MiB` max** afin d'éliminer les retardataires en fin de téléchargement.
4. **Budget d'écriture à deux niveaux et `STALL_GAPS` adaptatif :** `GlobalWriteBudget` maintient `32 MiB` en régime normal et s'étend dynamiquement jusqu'à `256 MiB` (plafonné par la marge RAM du système) lors des blocages `FlushFileBuffers` NTFS via un garde RAII. Chaque segment suit `PauseForDiskWait` / `ResumeFromDiskWait` et récupère les sockets morts via `max(2000 ms, 4 × longest_gap_ms)` sans faux déclenchements sur disque lent.
5. **Annulation sur rejet et reprise portable `.radpart.json` :** les réponses de sous-plage invalides (`200 OK` / `416`) sont annulées proprement sans corruption. Les plages terminées peuvent être reprises dans un autre dossier ou sur un autre PC grâce aux manifestes `<file>.part.radpart.json`.
6. **Validation atomique :** les segments s'écrivent dans un fichier isolé `*.part` en stockage NTFS creux (`FSCTL_SET_SPARSE`). Une fois tous les segments à 100%, le fichier est renommé atomiquement vers sa destination finale.

Voir [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) et [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) pour l'état actuel d'implémentation et de vérification.

<br>

<a id="bittorrent-downloads"></a>
## Téléchargements BitTorrent

Radium intègre un moteur **libtorrent-rasterbar (`2.1.3`)** dédié et durci pour les fichiers `.torrent` locaux et les liens magnet :

- **Pile protocolaire moderne complète :** métadonnées magnet BEP 9, torrents BEP 52 v2/hybrides (`btmh`), transport uTP, chiffrement MSE/PE (`prefer_rc4=false`), PEX, LSD, mappage de ports UPnP/NAT-PMP et IPv6.
- **Sécurité et durcissement du moteur :** impose `validate_https_trackers`, la protection intégrée `ssrf_mitigation` de libtorrent 2.x, une connexion unique par IP (`allow_multiple_connections_per_ip=false`), `close_redundant_connections`, `strict_end_game_mode` et `no_atime_storage` pour limiter la charge de métadonnées NTFS.
- **Accélération d'essaim et contrôles :** HTTP WebSeeds BEP 19 (`AddWebSeedsToTask`), normalisation et déduplication des trackers (`http`/`https`/`udp`), limites de ratio et de durée de partage par torrent (`SeedPolicy`) et liste de blocage IP PeerGuardian P2P / CIDR en O(log N).
- **Arborescence sélective et streaming :** fenêtre interactive affichant toute la hiérarchie de fichiers pour le téléchargement sélectif, le mode séquentiel de prévisualisation, la création de torrents et les dossiers surveillés.
- **WebUI embarquée et API torrent :** interface Web sombre sans dépendance et protégée contre XSS sur le port `8463` avec authentification par code d'appairage, diagnostic d'essaim en direct (`/api/torrents/swarm`), bascule séquentielle (`/api/torrents/sequential`), statut IPFilter (`/api/torrents/ipfilter/status`) et filtrage RSS (`/api/torrents/rss/filter`).
- **Binaire léger et durci :** compilé avec ASLR, HighEntropyVA, DEP, Control Flow Guard imposé par l'OS (`/guard:cf`) et **Intel CET Hardware Shadow Stack (`/CETCOMPAT`)** dans un exécutable Win32 natif de **16.54 MB** (0 export PE, aucun PDB livré).
- **Reprise après incident :** les données de reprise rapide, l'état DHT persistant et les champs de bits de pièces vérifiées sont sauvegardés proprement pour une reprise immédiate au redémarrage.

Voir [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) et [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md).

<br>

<a id="adaptive-stream-pipeline"></a>
## Pipeline de flux adaptatif

Pour les médias hébergés via HLS, DASH, YouTube ou les galeries d'images, Radium associe un **worker de flux natif C++20 (compatible `N_m3u8DL-RE`)** à l'exécution supervisée de `yt-dlp`, `FFmpeg` et `gallery-dl` :

- **Moteur natif HLS/DASH en C++20 :** gère `#EXT-X-BYTERANGE` (décalage cumulatif), `#EXT-X-DISCONTINUITY`, `#EXT-X-MAP` par segment, la **reprise par identité de variante `VodProof`** (retire les paramètres de signature éphémères pour reprendre proprement après rotation d'URL signées), un curseur HLS en direct borné à `[1s, 10s]`, `--skip-unavailable` et le déchiffrement `BCrypt` AES-128-CBC fail-closed.
- **Résilience YouTube et classement intelligent :** détecte automatiquement `Deno > Node > Bun > QuickJS`, active `--remote-components ejs:github`, raccorde les fournisseurs locaux `bgutil` de PO-token, respecte les TTL réels `expire=` (marge de 60 s) et classe les formats selon HDR/DV, la langue audio/piste originale et la compatibilité conteneur (repli `MP4 → MKV`) avec protections `plain_id`.
- **Proxy de prévisualisation et découpe de clips :** `StreamPrefetchHttpServer` loopback authentifié par jeton avec **suivi disque `.part`**, **cache de blocs LRU de 32 MiB** et réécriture en direct `RewriteM3u8PlaylistUris()` — plus un découpeur par plage d'octets ISOBMFF `sidx` v0/v1 pour les téléchargements fMP4 tronqués.
- **Post-traitement et outils gérés :** chapitres automatiques, métadonnées conteneur, miniatures de couverture, conversion audio seul (`mp3`/`m4a`/`opus`/`flac`/`wav`), fusion de chapitres **SponsorBlock** `FFMETADATA1` par ligne de balayage avec SHA-256 k-anonyme (échappée contre les injections), et vérification SHA-256 `BCrypt` des binaires avec remplacement atomique `.old-N` des exécutables verrouillés sous Windows.
- **Bac à sable Job Object et zéro fuite d'identifiants :** les workers hors processus tournent dans des Windows Job Objects (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) avec des fichiers d'identifiants temporaires protégés par ACL et supprimés à la fermeture.
- **Galeries d'images :** adaptateur `gallery-dl` supervisé avec liste blanche stricte `http`/`https` et séparateur `--` bloquant l'injection d'options.

Voir [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) et [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) pour le périmètre actuel du pipeline de flux.

Les flux protégés par DRM ne sont pas pris en charge ; Radium rejette toute signalisation DRM reconnue plutôt que de tenter un déchiffrement.

<br>

<a id="browser-integration"></a>
## Intégration navigateur

Radium inclut une extension Manifest V3 propre et légère compatible avec Google Chrome, Brave, Microsoft Edge et Mozilla Firefox.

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

- **Fail-open sur délai de capture et incertitude de livraison :** retient `onDeterminingFilename` sous Chromium avec un `deadline` RPC explicite afin qu'aucune boîte de dialogue tardive n'apparaisse. Distingue `deliveryNotSent` (nouvel essai/repli sûr) de `deliveryUncertain` (jamais de téléchargement en double) avec une attente de 5 s si l'hôte est absent.
- **Discipline cookies et confidentialité :** cloisonne les cookies CHIPS `partitionKey.topLevelSite`, transmet `storeId`/`incognito`, applique `SameSite=Strict` et des garde-fous anti-verrouillage de compte lors des sondes spéculatives, collecte les en-têtes `Set-Cookie` et préserve `content-type` avec validation UTF-8 stricte en POST (ignore `multipart/*`).
- **Détection média avancée et capture groupée :** hooks dans le monde `MAIN` + capture du corps des manifestes par `Content-Type` (`mpegurl`/`dash+xml`), `AttributionLedger` (propriété `lockedByMse`), RPC `video.lookup`/`video.poll` de niveaux de qualité dans la page (compatible navigation privée) et `extractAllPageImages()` (parcourt `<img>`, `srcset` et shadow DOM ouverts).
- **Zéro exposition localhost :** communique exclusivement via Native Messaging relié à un Windows Named Pipe par utilisateur protégé par ACL (`\\.\pipe\Radium_IPC_<UserSID>`).
- **Résilience aux redémarrages du Service Worker :** attend la restauration de `chrome.storage.session` avant d'intercepter les téléchargements et nettoie les entrées terminées via `chrome.downloads.onChanged`.

Voir [`docs/BROWSER_CAPTURE_PARITY.md`](../BROWSER_CAPTURE_PARITY.md) et [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).

<br>

<a id="under-the-hood"></a>
## Sous le capot

```mermaid
flowchart TD
    Ext["Extension navigateur<br><i>(Manifest V3)</i>"] -->|stdio| NMH["Native Messaging Host<br><code>radium-nmh.exe</code>"]
    NMH -->|Named Pipe<br><code>Radium_IPC_&lt;SID&gt;</code>| IPC["Serveur IPC<br><i>(JSON-RPC 2.0)</i>"]

    CLI["Interface CLI<br>modes d'exécution"] --> Ctrl
    IPC --> Ctrl["Download Controller<br><i>(Orchestrateur central)</i>"]

    Ctrl <--> DB[("Base SQLite 3<br><i>Mode WAL</i>")]
    Ctrl <--> UI["Interface bureau<br><i>(Win32 / GDI)</i>"]
    Ctrl --> Engine["Moteur HTTP segmenté<br><i>(WinHTTP, plages concurrentes)</i>"]
    Ctrl --> Torrent["libtorrent-rasterbar<br><i>(BEP 52 v2, DHT, PEX, uTP)</i>"]
    Ctrl --> WorkerMgr["Gestionnaire de workers flux<br><i>(Windows Job Object)</i>"]
    Torrent --> Disk

    WorkerMgr --> N_M3U8["N_m3u8DL-RE<br><i>Sonde de flux</i>"]
    WorkerMgr --> FFMPEG["FFmpeg<br><i>Multiplexage et vérification</i>"]

    Engine --> Disk[("Stockage local<br><i>Validation atomique</i>")]
    WorkerMgr --> Disk
```

### Principes d'architecture clés
- **Efficacité native :** compilé avec MSVC 19.38+ (`/std:c++20`, `/permissive-`, `/W4`, `/WX`). Unicode généralisé avec `std::wstring` aux frontières Win32 et UTF-8 en interne.
- **Isolation des processus :** le streaming réseau et le multiplexage FFmpeg sont isolés hors processus dans des Windows Job Objects. Un plantage de décodeur ne fera jamais tomber l'application ni ne corrompra les téléchargements en cours.
- **État sans incohérence :** la progression, les offsets d'octets et les partitions de segments actives sont suivis en temps réel dans SQLite. En cas de coupure de courant, Radium restaure les cartes de segments au redémarrage.
- **Instance unique Win32 IPC :** relancer `radium.exe` alors qu'une instance est active restaure automatiquement la fenêtre existante au premier plan.

Voir [`docs/ARCHITECTURE_BOUNDARIES.md`](../ARCHITECTURE_BOUNDARIES.md) et [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md).

<br>

## Compiler depuis les sources

Pour compiler Radium depuis les sources, utilisez **Windows 10 / 11**, **Visual Studio 2022** (Développement Desktop en C++) et **CMake 3.25 ou supérieur** :

```powershell
git clone --recursive https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
# Requiert VCPKG_ROOT pointant vers une installation vcpkg (dépendances dans vcpkg.json : libtorrent, curl[http2,ssl])
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

Les binaires compilés sont générés dans `build/radium-x64/Release/`. Voir [`CMakePresets.json`](../../CMakePresets.json) et [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md#2-build-systems-inventory).

<br>

<a id="testing-and-verification"></a>
## Tests et vérification

Radium s'appuie sur des suites automatisées C++20 (unitaires, noyau, adverses, fuzzing) et des tests JS pour l'extension navigateur :

| Suite | Résultat vérifié |
| :--- | :--- |
| `radium_unit_tests.exe` (incl. tests adverses, parité et suites Phase 0/1 #97–#103) | **103 / 103 suites PASSED** |
| `radium_core_tests.exe` (planificateur, SQLite WAL, perfs layout, handoff spéculatif) | **32 / 32 suites PASSED** |
| `node tests/test_extension_detection.js` | **20 / 20 suites (29 / 29 cas limites) PASSED** |
| Cibles libFuzzer (`.github/workflows/fuzz.yml`) | **14 cibles** |
| `scripts/check_wiring.py` contrôle de code mort et appels (en CI) | **189 fichiers analysés (bloquant en CI ; 0 exception)** |
| `scripts/check_translations.py` contrôle de parité des traductions (en CI) | **24 locales × 40 clés (0 manquante, 0 superflue, 0 écart de variable)** |
| `scripts/check_docs_claims.py` contrôle des affirmations documentaires (en CI) | **Vérifié par rapport à `docs/REPO_TRUTH.md` et `benchmarks/RESULTS.md`** |

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

Le dépôt comprend des suites C++ de régression, d'extension navigateur et d'intégration. Consultez la documentation d'audit et de vérification :
- [Audit de vérité du dépôt (REPO_TRUTH.md)](../REPO_TRUTH.md)
- [Registre de périmètre (SCOPE_LEDGER.md)](../SCOPE_LEDGER.md)
- [Index de la documentation (INDEX.md)](../INDEX.md)
- [Workflow de release Windows](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## Compatibilité des serveurs HTTP

Radium n'utilise le téléchargement segmenté qu'après confirmation par le serveur de réponses de plage valides `206 Partial Content`. Sans prise en charge des plages, il utilise une connexion unique. Si une requête de plage ultérieure renvoie `200 OK` ou des données de plage invalides, Radium rejette cette réponse avant écriture et remet en jeu le travail non démarré pour continuer sereinement. La reprise s'appuie sur la progression enregistrée et les validateurs distants lorsqu'ils existent ; une ressource modifiée peut nécessiter un redémarrage. La compatibilité dépend du serveur et de la ressource.

## Rejoindre la bêta

Radium est livré avec **zéro télémétrie** — nous comptons sur les retours terrain des bêta-testeurs pour fiabiliser les cas limites selon les FAI, CDN et navigateurs.

- **Discuter et partager des benchmarks :** [GitHub Discussions](https://github.com/alve33/Radium-Download-Manager/discussions)
- **Signaler un bug avec diagnostics :** dans Radium, ouvrez **Help → Report Bug with Diagnostics** pour générer un `.zip` de diagnostic expurgé (5 000 dernières lignes de logs, `host_policy.db` assaini et configuration système) et ouvrir un [rapport de bug](https://github.com/alve33/Radium-Download-Manager/issues/new?template=bug_report.yml) pré-rempli.

### Ce que nous avons besoin de tester dès maintenant
1. Lancez le benchmark HTTPS réel (TLS 1.3) comparant **8 vs 128 connexions** sur votre ligne :
   ```powershell
   python benchmarks/bench_realworld.py --rounds 3 --connections 8 128 --md-out realworld_report.md
   ```
2. Signalez les découpages tardifs `tail_policy`, les fausses récupérations `STALL_GAPS` ou les régressions de plafond de connexions propres à un hôte en indiquant le CDN/hôte et en joignant l'archive de diagnostic générée.

<br>

## Contribuer

Les rapports de bugs et les pull requests ciblées sont les bienvenus. Veuillez lire [CONTRIBUTING.md](../../CONTRIBUTING.md) et suivre les consignes du dépôt dans [AGENTS.md](../../AGENTS.md).

<br>

<a id="license-and-credits"></a>
## Licence et crédits

Radium Download Manager est un logiciel open source distribué sous la **Licence Apache, version 2.0** ([Apache-2.0](../../LICENSE)).

### Composants tiers
Radium utilise [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE) (MIT), [FFmpeg](https://ffmpeg.org/) (LGPL), [Microsoft WIL](https://github.com/microsoft/wil) (MIT), [SQLite](https://www.sqlite.org/) (Domaine public) et [nlohmann/json](https://github.com/nlohmann/json) (MIT). Voir [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) et [`NOTICE`](../../NOTICE).

<br>

<p align="center">
  <sub>Radium Download Manager · Gestionnaire de téléchargements open source natif haute performance pour Windows.</sub><br>
  <sub>Développé en C++20 et Win32. Sous licence Apache-2.0.</sub>
</p>
