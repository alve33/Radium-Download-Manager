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
