<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Logo Radium Download Manager" width="112" height="112">
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <b>Français</b> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Gestionnaire de téléchargement natif C++20 pour Windows 10 / 11</b><br>
  Moteur HTTP/HTTPS adaptatif 128 connexions · BitTorrent libtorrent v1/v2 · Pipeline HLS/DASH &amp; YouTube · Capture navigateur MV3 sans port localhost · DoH, analyse Defender, transfert LAN, CLI et serveur MCP intégrés.
</p>

## Fonctionnalités clés

- **Vitesse native & faible empreinte :** Zéro Electron. Entièrement en ISO C++20 / Win32, environ 18–22 Mo de RAM en pointe lors de transferts multi-Go.
- **Moteur HTTP adaptatif 128 connexions :** Équipartition initiale, découpe finale `16 KiB`, reprise de fin sans doublon (`tail_policy.hpp`), course bornée par budget, moteur de règles par site (`site_rule_engine.hpp`), budget d'écriture à deux niveaux (`32 MiB → 256 MiB`), pause `disk_wait` par segment, récupération `STALL_GAPS`, cache DoH, schéma SQLite v3 (`host_policy`) et transfert atomique `.radpart.json`.
- **Capture navigateur durcie (MV3) :** Chrome, Brave, Edge et Firefox via Windows Named Pipes avec ACL (zéro port localhost), délai d'échéance fail-open, gestion d'incertitude de livraison, transfert CHIPS / navigation privée / POST, `AttributionLedger`, collecte `Set-Cookie` et `video.lookup/poll`.
- **Vidéo, flux & BitTorrent :** Worker natif C++20 HLS/DASH (`VodProof`, `BYTERANGE`, `DISCONTINUITY`, AES-128), découpe `sidx`, SponsorBlock `FFMETADATA1`, classement HDR/langue, `gallery-dl`, proxy d'aperçu `.part` (`DownloadController::GetPreviewUrl`) et **libtorrent-rasterbar** (BEP 52 v2, uTP, MSE/PE, WebSeeds, liste noire IP).
- **Sécurité & automatisation :** Analyse Windows Defender (mode strict), isolation Job Objects, contrôle à distance (`POST /api/v1/handoff` avec vérification de jeton renforcée), aria2 JSON-RPC, CLI compatible IDM (`/d /p /f /n /a /s /q`) et classificateur de liens (`ClassifyUrlsForGrabber`).

## Tests et vérification

| Suite | Résultat |
| :--- | :--- |
| `radium_unit_tests.exe` (incl. suites #97–#103) | **103 / 103 PASSED** |
| `radium_core_tests.exe` | **32 / 32 PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 (28 scénarios) PASSED** |
| Cibles libFuzzer (`.github/workflows/fuzz.yml`) | **13 cibles** |
| `scripts/check_wiring.py` | **187 fichiers analysés (8 non câblés)** |

## Téléchargements et compilation

Les binaires publiés sont disponibles sur [GitHub Releases](https://github.com/alve33/Radium-Download-Manager/releases/latest). L'extension se charge manuellement depuis [`extension/`](../../extension/).

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

## Licence

[Apache License 2.0](../../LICENSE). Voir [`README.md`](../../README.md) et [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md).
