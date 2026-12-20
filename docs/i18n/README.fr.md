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
