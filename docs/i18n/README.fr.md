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

## Technologie BitTorrent moderne et sécurité

Radium embarque un moteur **libtorrent-rasterbar (`2.1.3`)** moderne et durci :

- **Pile protocolaire moderne :** BEP 9, BEP 52 (v2/hybride `btmh`), uTP, chiffrement MSE/PE sans préférence RC4, DHT, PEX, LSD, UPnP/NAT-PMP et IPv6.
- **Durcissement du moteur :** `validate_https_trackers`, `ssrf_mitigation` intégré, `allow_multiple_connections_per_ip=false`, `close_redundant_connections`, `strict_end_game_mode` et `no_atime_storage`.
- **WebUI intégrée et APIs :** Interface web sombre sans dépendance sur le port `8463` avec appairage, inspection de l'essaim (`/api/torrents/swarm`), mode séquentiel (`/api/torrents/sequential`), statut IPFilter et filtrage RSS (`/api/torrents/rss/filter`).
- **Binaire léger et durci :** ASLR, HighEntropyVA, DEP, Control Flow Guard (`/guard:cf`) et **Intel CET Shadow Stack (`/CETCOMPAT`)** dans un exécutable Win32 natif de **16,54 Mo** (0 export PE, aucun PDB livré).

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
