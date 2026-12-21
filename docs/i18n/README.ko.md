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

## Performance Benchmarks

> **550.18 MiB/s mean, 574.62 median vs IDM at 200.39 mean. 10/10 loopback wins, 4/10 rounds had stalls; throughput SD is 95.83 MiB/s (`<50 MiB/s` target unmet).**

Radium (**Candidate 1**: Experiment D + out-of-order `WaitForMultipleObjects` completion reaping) vs **Internet Download Manager (IDM)** across **10 alternating paired rounds** (`http://127.0.0.1:8080/test_2gb.bin`, virtual **2 GiB / 2,147,483,648 bytes**, **8 concurrent connections**, storage/Defender cooldown before each round). Byte verification passed **10/10** for both apps.

| Metric | Radium (mean / median) | IDM (mean / median) | Radium Spread (SD / IQR) | Note |
| :--- | ---: | ---: | ---: | :--- |
| **Throughput (MiB/s)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | Min `349.34` · max `694.23` (SD `<50` unmet) |
| **Completion time (wall, s)** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | Transfer + merge (3.85 s + 0.18 s mean) |
| **Merge time (s)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | Sparse single-file commit vs part merge |
| **Peak RAM (MB)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | Avg RAM: `38.03 MB` vs `40.42 MB` |
| **Exact CPU time (CPU·s)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | `user + system` via `psutil.cpu_times()` |

```mermaid
xychart-beta
    title "Paired 10-Round Loopback Throughput (MiB/s, 8 Connections, 2 GiB Virtual File)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "Throughput (MiB/s)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

<sub><i>Bars: Radium (Candidate 1) · Line: IDM · <code>*</code> indicates Radium rounds with transient <code>&lt;50 MiB/s</code> ticks (R2: 2, R4: 3, R5: 9, R8: 1; 15 total ticks vs 42 in Experiment D). Stall-free rounds (n=6) averaged <code>611.22 MiB/s</code> with <code>46.03 MiB/s</code> SD; bare Win32 unbuffered writes on the same NVMe SSD still showed <code>110.5 MiB/s</code> SD (<code>222.5–378.8 MiB/s</code>). Total HTTP connections opened (max 8 concurrent): Radium <code>11.70</code> mean (<code>9–17</code>) vs IDM <code>13.00</code> mean (<code>10–17</code>).</i></sub>

> **Test Rig & Methodology**
> - **Hardware:** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **OS:** Microsoft Windows 11 Pro Build 26300
> - **Harness:** `benchmarks/bench_server.py` (`--mode raw`, 2 GiB virtual file, 1 MiB reusable buffer) · 250 ms `psutil` sampling · alternating order (`Radium→IDM` odd, `IDM→Radium` even) · cooldown waiting for disk write `< 5 MB/s` and `MsMpEng.exe < 15%`.

- **Simulated WAN (unit-verified):** `--rate-limit-mbps` in `bench_server.py` is **per connection**. At **200 Mbps aggregate** (`25 Mbps × 8 conns = 23.84 MiB/s`, 40 ms latency), Candidate 1 measured **23.87 MiB/s (100.1%)**.
- **Public HTTPS status:** GitHub Releases HTTP 206 (`62,954,096` bytes) **passed** (`rc=0`, `34.80 s`, `1.73 MB/s`, variable external route). Hetzner, OVH, simultaneous public HTTPS downloads, and public HTTPS pause/resume remain **unverified** due to host/network failures in the test environment.
- **Scope:** These results cover only the tested local loopback setup and do not claim universal superiority over IDM across all networks or storage devices. See [`../../benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md) for the **full 15-column per-round table** and stall analysis.
