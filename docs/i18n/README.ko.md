<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Radium Download Manager 로고" width="112" height="112">
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <b>한국어</b> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Windows 10 / 11 전용 네이티브 C++20 고속 다운로드 관리자</b><br>
  128-연결 적응형 HTTP/HTTPS 엔진 · libtorrent v1/v2 BitTorrent · 네이티브 HLS/DASH 및 YouTube 파이프라인 · MV3 제로 localhost 브라우저 캡처 · DoH, Defender 검사, LAN 전송, CLI 및 MCP 서버 내장.
</p>

## 주요 기능

- **네이티브 속도 & 초저메모리:** Electron 없이 순수 ISO C++20 / Win32로 제작되어 대용량 전송 시에도 최대 메모리 약 18–22 MB 유지.
- **128-연결 적응형 HTTP 엔진:** 사전 균등 분할, `16 KiB` 테일 분할, 중복 바이트 없는 테일 인계(`tail_policy.hpp`), 예산 제한 헤지 경쟁 정책, 사이트별 규칙 엔진(`site_rule_engine.hpp`), 2단계 쓰기 예산(`32 MiB → 256 MiB`), 세그먼트별 `disk_wait` 일시정지, 적응형 `STALL_GAPS` 복구, DoH 캐시, SQLite 스키마 v3(`host_policy`), 원자적 `.radpart.json` 저장/복원 핸드오프.
- **강화된 브라우저 캡처 (MV3):** Chrome / Brave / Edge / Firefox 지원. ACL 제한 Windows Named Pipe(localhost 포트 없음)를 사용하며, 캡처 데드라인 fail-open, 전달 불확실성 시맨틱, CHIPS / 시크릿 / POST 전달, `AttributionLedger`, `Set-Cookie` 수집, `video.lookup/poll` 제공.
- **비디오 스트림 & BitTorrent:** 네이티브 C++20 HLS/DASH 워커(`VodProof` 이어받기, `BYTERANGE`, `DISCONTINUITY`, AES-128), `sidx` 클립 슬라이싱, SponsorBlock `FFMETADATA1`, HDR/언어 순위화, `gallery-dl`, `.part` 미리보기 프록시(`DownloadController::GetPreviewUrl`), **libtorrent-rasterbar**(BEP 52 v2, uTP, MSE/PE, WebSeeds, IP 차단 목록).
- **보안 & 자동화:** 다운로드 후 Windows Defender 검사(엄격 모드), Job Object 격리, 원격 제어(`POST /api/v1/handoff` 토큰 검증 강화), aria2 JSON-RPC, IDM 호환 CLI 스위치(`/d /p /f /n /a /s /q`), 링크 그래버 분류기(`ClassifyUrlsForGrabber`).

## 테스트 및 검증

| 테스트 스위트 | 결과 |
| :--- | :--- |
| `radium_unit_tests.exe` (#97–#103 포함) | **103 / 103 PASSED** |
| `radium_core_tests.exe` | **32 / 32 PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 (28 엣지 시나리오) PASSED** |
| libFuzzer 타깃 (`.github/workflows/fuzz.yml`) | **13개 타깃** |
| `scripts/check_wiring.py` 배선 게이트 | **187개 파일 검사 (미배선 8개)** |

## 다운로드 및 빌드

최신 빌드는 [GitHub Releases](https://github.com/alve33/Radium-Download-Manager/releases/latest)에서 받으실 수 있습니다. 확장 프로그램은 [`extension/`](../../extension/)에서 수동으로 로드합니다.

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

## 라이선스

[Apache License 2.0](../../LICENSE). 전체 문서는 [`README.md`](../../README.md) 및 [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md)를 참고하세요.

## 최신 BitTorrent 기술 및 보안 강화

Radium은 최신 보안 강화 **libtorrent-rasterbar (`2.1.3`)** 엔진을 내장하고 있습니다:

- **최신 프로토콜 스택:** BEP 9, BEP 52(v2/하이브리드 `btmh`), uTP, RC4 비선호 MSE/PE 암호화, DHT, PEX, LSD, UPnP/NAT-PMP 및 IPv6.
- **엔진 보안 강화:** `validate_https_trackers`, 내장 `ssrf_mitigation`, `allow_multiple_connections_per_ip=false`, `close_redundant_connections`, `strict_end_game_mode`, `no_atime_storage`.
- **내장 WebUI 및 API:** 포트 `8463`의 무의존성 다크 모드 WebUI(페어링 인증, 스웜 진단 `/api/torrents/swarm`, 순차 다운로드 `/api/torrents/sequential`, IPFilter 상태, RSS 필터 `/api/torrents/rss/filter`).
- **경량·고보안 바이너리:** ASLR, HighEntropyVA, DEP, Control Flow Guard(`/guard:cf`), **Intel CET 섀도우 스택(`/CETCOMPAT`)**이 적용된 **16.54 MB** 네이티브 Win32 실행 파일(PE 내보내기 0개, PDB 미포함).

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
