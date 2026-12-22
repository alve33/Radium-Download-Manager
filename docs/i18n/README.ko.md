<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Radium Download Manager 공식 로고" width="128" height="128">
</p>

<p align="center">
  <picture>
    <img alt="Radium Download Manager" src="https://img.shields.io/badge/RADIUM-DOWNLOAD%20MANAGER-e03131?style=for-the-badge&logo=windows11&logoColor=white" height="42">
  </picture>
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <b>한국어</b> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>무겁고 오래된 기존 다운로드 도구를 능가하도록 설계된 Windows 10 / 11 네이티브 C++20 다운로드 매니저.</b><br>
  128연결 적응형 HTTP/HTTPS 엔진 · libtorrent v1/v2 BitTorrent · 네이티브 HLS/DASH 및 YouTube 동영상 파이프라인 · localhost 포트 없는 MV3 브라우저 연동 · 내장 DoH, Defender 검사, LAN 전송, CLI 및 MCP 서버.<br>
  Electron의 무거움은 전혀 없습니다. 평균 최대 RAM <b>41.78 MB</b> / 속도 중앙값 <b>574.62 MiB/s</b>(NTFS 플러시 포함 8연결 10라운드 루프백 벤치마크; SD <code>95.83 MiB/s</code>, <code>&lt;50 MiB/s</code> 목표 미달, <a href="#performance-benchmarks">전체 통계 보기</a>). <sub><i>단독 엔진 벤치마크(128연결, 디스크 플러시 제외): 최대 RAM 57.21 MB, 387.59 MB/s.</i></sub>
</p>

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="최신 릴리스" src="https://img.shields.io/github/v/release/alve33/Radium-Download-Manager?style=flat-square"></a>
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Windows용 다운로드" src="https://img.shields.io/badge/Download-Windows%20x64%20(v2.2.1)-0078D4?style=flat-square&logo=windows11"></a>
  <img alt="언어: C++20" src="https://img.shields.io/badge/Language-ISO%20C%2B%2B20-00599C?style=flat-square&logo=c%2B%2B">
  <img alt="UI: 네이티브 Win32" src="https://img.shields.io/badge/UI-Native%20Win32-22c55e?style=flat-square">
  <img alt="확장 프로그램: Manifest V3" src="https://img.shields.io/badge/Extension-Manifest%20V3-eab308?style=flat-square&logo=googlechrome">
  <img alt="라이선스: Apache-2.0" src="https://img.shields.io/badge/License-Apache--2.0-blue.svg?style=flat-square">
  <a href="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml"><img alt="Windows 릴리스 빌드" src="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#quick-overview"><b>개요</b></a> ·
  <a href="#downloads--installation"><b>다운로드</b></a> ·
  <a href="#key-features"><b>주요 기능</b></a> ·
  <a href="#light-and-dark-themes"><b>테마</b></a> ·
  <a href="#multilingual-interface"><b>다국어 지원</b></a> ·
  <a href="#performance-benchmarks"><b>IDM 벤치마크 비교</b></a> ·
  <a href="#high-performance-download-engine"><b>다운로드 엔진</b></a> ·
  <a href="#bittorrent-downloads"><b>BitTorrent</b></a> ·
  <a href="#adaptive-stream-pipeline"><b>스트림 파이프라인</b></a> ·
  <a href="#browser-integration"><b>브라우저 캡처</b></a> ·
  <a href="#under-the-hood"><b>아키텍처</b></a> ·
  <a href="#testing-and-verification"><b>테스트 및 검증</b></a> ·
  <a href="#license-and-credits"><b>라이선스 및 크레딧</b></a>
</p>

<br>

<p align="center">
  <img src="../../docs/images/readme/radium-main-window.png" alt="진행 중인 분할 다운로드, 전송 속도, 카테고리 필터를 보여주는 Radium Download Manager 메인 창" width="100%">
  <br>
  <sub>Radium 메인 창: Deep Charcoal 다크 테마, 실시간 분할 진행률 표시줄, 속도 및 용량 정보, 카테고리 필터.</sub>
</p>

<br>

## 구현 상태 및 범위 개요

아래의 모든 내용은 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) 및 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md)와 직접 대응됩니다(`scripts/check_docs_claims.py`로 CI에서 자동 검증).

- **배포 완료된 코어 엔진 기능:** 128연결 HTTP/HTTPS 엔진(`16 KiB` 테일 분할, 2단계 NTFS 쓰기 예산, 휴대용 `.radpart.json` 이어받기), DoH(RFC 8484), Windows Defender 검사(`MpCmdRun.exe`), 독립 실행형 CLI(`radium-cli.exe`), 선택적 ZIP 압축 해제 및 외부 압축 도구 연동, 스케줄러 및 듀얼 토큰 버킷 속도 제한기, WCAG-AA 10종 테마, 24개 오프라인 UI 로캘.
- **배포 완료된 브라우저 캡처 기능:** ACL로 보호되는 Windows 명명된 파이프(`radium-nmh.exe`, localhost 포트 미사용)로 통신하는 Chromium MV3 확장 프로그램(Chrome, Brave, Edge). *(Firefox 임시 부가 기능은 `manifest.firefox.json`으로 연결되어 있습니다 — [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md) 참조.)*
- **배포 완료된 토렌트 기능:** `libtorrent-rasterbar` 2.1.3 기반 BitTorrent v1 및 v2/하이브리드(`btmh` / BEP 52), BEP 9 마그넷, BEP 19 WebSeeds, uTP, MSE/PE, PEX/LSD, 공유 비율/시딩 시간 제한, IP 차단 목록.
- **배포 완료된 스트림 기능:** 네이티브 C++20 HLS/DASH 워커(`BYTERANGE`, `DISCONTINUITY`, `VodProof` 이어받기, 범위 제한 라이브 커서, 페일-클로즈 AES-128).
- **로드맵 기능(계획 중 / 미배포):** 헤지드 레이싱(`tail_policy.hpp`에서 정책 테스트 완료, 프로덕션 비활성화), 사이트별 전체 UI 규칙 편집기(백엔드 헤더 필터링은 `site_rule_engine.hpp`에 구현됨), `GalleryDownloader` 프로덕션 디스패치, aria2 WebSocket 푸시 알림.
- **외부 서브시스템:** `libtorrent-rasterbar`, `yt-dlp`, `FFmpeg`, `gallery-dl`, `N_m3u8DL-RE`([`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) 및 [`NOTICE`](../../NOTICE) 참조).
- **미지원 항목:** DRM 복호화, TeraBox, 텔레메트리/클라우드 계정, aria2의 `addTorrent`/`addMetalink`/`shutdown`/`forceShutdown`/`changePosition`/`changeUri`.

> LAN 전송, MCP 서버(`--mcp`), aria2 RPC, 원격 Web UI, 토렌트 WebUI, 미리보기 프록시/메뉴 연결, MEGA 엔진, Debrid 연동, 링크 그래버, 사이트 그래버 등의 기능은 코드베이스에 **연결(wired)** 되어 있으며 더 넓은 실환경 검증을 진행 중입니다([`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md#2-wired-but-not-fully-proven) 참조).

<br>

<a id="quick-overview"></a>
## 개요

Radium은 무겁고 광고가 가득한 기존 프로그램을 대체하기 위해 만든 가볍고 빠른 Windows 10 / 11 전용 다운로드 매니저입니다. 고속 다중 연결 파일 다운로드와 브라우저 원클릭 동영상 추출 및 스트림 병합(muxing)을 하나로 결합했습니다.

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ 네이티브 속도</h3>
      Electron의 비대함이 전혀 없습니다. 순수 C++20과 Win32, Direct2D/GDI로 작성되어 밀리초 단위로 실행되며 메모리 사용량을 낮고 일정하게 유지합니다(NTFS 플러시 포함 8연결 10라운드 루프백 전송 시 최대 RAM 중앙값 41.97 MB; 128연결 디스크 플러시 제외 단독 엔진 벤치마크 시 57.21 MB). 자세한 내용은 <a href="../../benchmarks/RESULTS.md">benchmarks/RESULTS.md</a>를 확인하세요.
    </td>
    <td width="25%" valign="top">
      <h3>🔀 128워커 적응형 엔진</h3>
      1~128연결로 확장되며 초기 균등 분할, <code>16 KiB</code> 테일 분할, 중복 없는 테일 인계(<code>tail_policy.hpp</code>; 헤지드 레이싱 정책 테스트 완료, 프로덕션 미적용), 민감 헤더 필터링(<code>site_rule_engine.hpp</code>; 사이트별 전체 규칙 UI 계획 중), NTFS 플러시 시 2단계 쓰기 예산(<code>32 MiB → 256 MiB</code>), 세그먼트별 <code>disk_wait</code> 일시 정지, 적응형 <code>STALL_GAPS</code> 끊긴 소켓 복구, DoH 캐싱, 재시작 후에도 유지되고 7일간 감쇠하는 SQLite <code>host_policy</code> 연결 제한, 민감 정보가 제거된 영속 <code>.radpart.json</code> 저장/불러오기 인계를 지원합니다.
    </td>
    <td width="25%" valign="top">
      <h3>🌐 보안 강화 브라우저 캡처</h3>
      Chrome, Brave, Edge, Firefox용 MV3 확장 프로그램으로 ACL 제한 Windows 명명된 파이프를 통해 통신합니다(localhost 포트 없음). 캡처 마감 시간 페일-오픈, 전달 불확실성 처리, CHIPS/시크릿/POST 전달, <code>AttributionLedger</code>, <code>Set-Cookie</code> 수집, <code>video.lookup/poll</code>, 페이지 이미지 일괄 추출을 지원합니다.
    </td>
    <td width="25%" valign="top">
      <h3>🎬 프로 동영상 &amp; BitTorrent</h3>
      네이티브 C++20 HLS/DASH 워커(<code>VodProof</code> 이어받기, <code>BYTERANGE</code>, <code>DISCONTINUITY</code>, 범위 제한 라이브 커서, 페일-클로즈 AES-128), <code>sidx</code> 바이트 범위 클립 슬라이서, SponsorBlock <code>FFMETADATA1</code>, HDR/언어 우선순위 정렬, <code>gallery-dl</code>, <code>.part</code> 미리보기 프록시, 그리고 <b>libtorrent-rasterbar</b>(BEP 52 v2, uTP, MSE/PE, WebSeeds, IP 차단 목록)를 탑재했습니다.
    </td>
  </tr>
</table>

<br>

<a id="downloads--installation"></a>
## 다운로드 및 설치

최신 공식 릴리스는 **[v2.2.1](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.1)**입니다.

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-x64-2.2.1.exe">
    <img alt="Windows 10/11 (x64)용 다운로드" src="https://img.shields.io/badge/Download%20for%20Windows%2010%2F11%20(x64)-v2.2.1%20Standard%20Installer-0078D4?style=for-the-badge&logo=windows11&logoColor=white" height="46">
  </a>
</p>

<p align="center">
  <sub>Windows 10 / 11 x64 권장 설치 프로그램 — Radium 본체, 스트림 워커(N_m3u8DL-RE 및 FFmpeg), Native Messaging Host, MV3 브라우저 확장 리소스가 모두 포함되어 있습니다.</sub>
</p>

<details>
<summary><b>고급 / 포터블 패키지</b> (ARM64, 포터블 ZIP, Core, MSIX, 체크섬)</summary>

| 패키지 | 아키텍처 | 형식 | 설명 |
| :--- | :---: | :---: | :--- |
| **Radium Portable Full** | x64 | [ZIP 아카이브](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-x64-Full.zip) | N_m3u8DL-RE 및 FFmpeg 스트림 워커가 포함된 포터블 패키지 |
| **Radium Portable Core** | x64 | [ZIP 아카이브](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-x64-Core.zip) | 코어 패키지(스트림 도구는 별도 준비 필요) |
| **Radium Core Installer** | x64 | [설치 파일 (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-x64-Core-2.2.1.exe) | 스트림 바이너리가 제외된 경량 설치 프로그램 |
| **Radium Installer (ARM64)** | ARM64 | [설치 파일 (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-Setup-ARM64-2.2.1.exe) | Windows 10 / 11 on ARM용 네이티브 설치 프로그램 |
| **Radium Portable Full (ARM64)** | ARM64 | [ZIP 아카이브](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/Radium-v2.2.1-Windows-ARM64-Full.zip) | ARM64 스트림 도구가 포함된 포터블 패키지 |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.1) | 서명되지 않은 스토어 규격 MSIX 패키지(신뢰할 수 있는 인증서 또는 스토어 필요) |
| **Browser Extension (Manual ZIP)** | 크로스 브라우저 | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/radium-extension.zip) | Chrome, Brave, Edge, Firefox용 독립 Manifest V3 확장 프로그램 |

배포된 모든 릴리스 바이너리의 암호화 체크섬은 [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.1/SHA256SUMS.txt)에서 확인할 수 있습니다.

</details>

> [!NOTE]
> ### 🧩 브라우저 확장 프로그램 등록
> Windows 설치 프로그램은 MV3 확장 리소스를 `%LOCALAPPDATA%\Radium\extension\`에 자동 배포하고, Native Messaging Host 매니페스트(`com.radium.nmh.json` 및 Chrome/Edge/Brave/Firefox별 별칭)를 등록하며, Chromium 외부 확장 레지스트리 키(`HKCU\Software\Google\Chrome\Extensions\<ID>` 및 Edge/Brave 대응 키)를 기록합니다.
>
> **포터블 빌드:** 포터블 폴더에서 `scripts\register-native-messaging.ps1`을 한 번 실행하여 Native Messaging Host를 등록하세요.
>
> *브라우저 정책 안내:* Windows의 최신 Chrome/Edge는 Chrome 웹 스토어, Edge 추가 기능 또는 엔터프라이즈 정책 외부의 레지스트리 경로를 통한 압축 해제된 외부 확장 자동 로드를 제한합니다. 브라우저 재시작 후 확장이 자동으로 활성화되지 않으면 `chrome://extensions` → **개발자 모드** → **압축해제된 확장 프로그램을 로드합니다**에서 `%LOCALAPPDATA%\Radium\extension\`을 한 번 로드하세요(Firefox는 `about:debugging#/runtime/this-firefox`에서 `manifest.firefox.json` 선택).

<br>

<a id="key-features"></a>
## 주요 기능

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-new-download-dialog.png" alt="파일 메타데이터 사전 조사, 카테고리 감지, 디스크 여유 공간 계산을 표시하는 Radium 새 다운로드 대화상자" width="100%">
      <br>
      <sub>사전 파일 조사, 저장 경로 선택, 디스크 공간 확인 기능을 갖춘 즉시 다운로드 추가 창.</sub>
      <h3>스마트 가로채기 및 사전 프로빙</h3>
      브라우저 확장, 클립보드 URL 감지, 수동 URL 입력 중 어떤 방식으로 시작하든 대역폭을 할당하기 전에 요청을 먼저 검증합니다.
      <br><br>
      <b>주요 기능:</b>
      <ul>
        <li>사전 헤더 검사(<code>HEAD</code>/<code>Range</code>) 및 RFC 5987 / 6266 파일명 디코딩</li>
        <li>실시간 드라이브 여유 공간 계산 및 안전한 디스크 사전 할당</li>
        <li>동적 스트림 화질 선택(최고 화질, 비디오만, 오디오만)</li>
        <li>경로 탐색 공격 방어(<code>..</code> 및 NTFS 대체 데이터 스트림 <code>:</code> 제거)</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-add-torrent-dialog.png" alt="선택적 파일 트리 구조, 용량 확인, 피스 검증 옵션을 표시하는 Radium 토렌트 추가 대화상자" width="100%">
      <br>
      <sub>선택적 파일 트리, 메타데이터 검사, 디스크 용량 예측을 제공하는 네이티브 토렌트 추가 창.</sub>
      <h3>libtorrent-rasterbar BitTorrent (v1 &amp; v2/하이브리드)</h3>
      `.torrent` 파일이나 마그넷 링크를 바로 추가하세요. Radium이 메타데이터를 분석해 파일 계층을 보여 주며, 원하는 파일만 골라 최신 스웜 제어 기능으로 다운로드할 수 있습니다.
      <br><br>
      <b>주요 기능:</b>
      <ul>
        <li>BEP 9 마그넷 메타데이터, BEP 52 v2/하이브리드 토렌트, uTP, MSE/PE 암호화, PEX, LSD, UPnP/NAT-PMP 및 IPv6</li>
        <li>BEP 19 HTTP WebSeeds(<code>AddWebSeedsToTask</code>), 트래커 정규화 및 영속 DHT / 빠른 이어받기</li>
        <li>토렌트별 공유 비율·시딩 시간 제한 및 O(log N) PeerGuardian P2P / CIDR IP 차단 목록</li>
        <li>대화형 선택적 파일 트리, 순차 스트리밍 모드, 토렌트 생성 및 감시 폴더</li>
      </ul>
    </td>
  </tr>
  <tr>
    <td colspan="2" valign="top">
      <img src="../../docs/images/readme/radium-settings-dialog.png" alt="연결 수 제한, 카테고리별 저장 경로, 프록시 설정, 브라우저 연동 상태를 보여주는 Radium 설정 센터" width="100%">
      <br>
      <sub>종합 설정 센터: 동시 연결 수, 카테고리별 폴더 라우팅, 프록시 설정, 브라우저 IPC 상태를 한눈에 관리합니다.</sub>
      <h3>세밀한 설정과 네이티브 시스템 통합</h3>
      전송 동작의 모든 세부 사항을 제어할 수 있습니다. 연결 수 제한(1–128), 전역 속도 제한, 파일 유형별 기본 저장 폴더, 프록시 경로(직접, 시스템, 수동, PAC), 암호화 DNS-over-HTTPS, 압축 파일 비밀번호 목록, 브라우저 연동 규칙을 자유롭게 구성하세요.
    </td>
  </tr>
</table>

### 핵심 서브시스템 보안 강화

- **암호화 DNS 및 네트워크 프라이버시:** RFC 8484 JSON 기반 DNS-over-HTTPS 리졸버(Cloudflare, Google, Quad9, 사용자 지정 HTTPS)를 내장하고 엄격한 `A`/`AAAA` 레코드 검증, 오버플로 방어, 512개 항목 한도의 TTL 캐시를 제공합니다.
- **링크 그래버, 클라우드 호스트 및 Debrid:** 호스트별 그룹화와 카테고리 분류를 지원하는 다중 URL 클립보드/HTML 일괄 그래버, Google Drive 대용량 파일 직접 우회 정규화, Gofile, MediaFire, Rapidgator, 네이티브 MEGA 엔진, Debrid(Real-Debrid, AllDebrid, Premiumize, TorBox, Mega-Debrid), Click'n'Load 2를 지원합니다.
- **다운로드 스케줄링 및 속도 제한:** 결정론적 로컬 시작/종료 시간대, 백오프 재시도, 오프라인 경과 시간대 보정, 대기열 완료 후 작업(`SLEEP`/`SHUTDOWN`), HTTP·FTP·BitTorrent 전반에 걸친 듀얼 토큰 버킷 속도 제한을 제공합니다.
- **압축 해제 및 다운로드 후 자동화:** 선택적 ZIP 미리보기/압축 해제, Windows Job Object 내에서 실행되는 `7-Zip` / `NanaZip` / `PeaZip` 감독 해제(저장된 비밀번호 목록을 stdin으로만 시도, 빠른 실패, 최대 64회 제한), 안전한 제자리 해제 계획, Windows 휴지통 삭제(`SHFileOperationW`).
- **사이트 그래버:** 깊이(1–5) 및 페이지 수 제한이 있는 유계 BFS 크롤러로, HTML/CSS 링크 추출, 리디렉션 기준 URL 전파, 사설/루프백/멀티캐스트 대상에 대한 엄격한 SSRF 방어를 구현했습니다.
- **악성코드 검사 및 무결성:** 다운로드 완료 후 Windows Defender(`MpCmdRun.exe`) 검사(엄격 실패 모드 `av_strict_mode` 지원), `BCrypt` SHA-256 바이너리 검증, 13개의 libFuzzer 타깃.
- **원격 제어, LAN 전송, CLI 및 AI (MCP):** 인증 기반 원격 Web UI(`Bearer` / 상수 시간 `Radium-Sig`), LAN 내 기기 간 **기기로 보내기**(`POST /api/v1/handoff` + UDP `RDM1` 검색 비콘), aria2 JSON-RPC, AI 어시스턴트용 stdio MCP 서버, IDM 호환 스위치(`/d /p /f /n /a /s /q`)를 갖춘 독립형 `radium-cli.exe`.
- **만료 링크 복구 및 미러:** 다운로드 링크가 만료되면 브라우저에서 다시 캡처하기만 하세요. Radium이 동일 파일임을 검증한 뒤 새 링크로 기존 작업을 그대로 이어받습니다. 추가 미러 URL도 사용 전 콘텐츠 샘플링으로 검증합니다.
- **네이티브 MEGA 엔진:** 브라우저 탭이나 외부 도구 없이 이어받기를 지원하는 네이티브 MEGA 파일 및 폴더 다운로드를 수행합니다.
- **프라이버시(텔레메트리 없음):** Radium에는 텔레메트리, 분석 추적, 계정이 전혀 없습니다. 사용자가 다운로드하는 호스트, 선택한 DNS 리졸버, 그리고 직접 요청한 업데이트/도구 서버에만 연결합니다.
- **로드맵 참고:** SponsorBlock 패스스루, 링크 그래버 대화상자, 테마 프리셋 선택기, LAN 페어링, Debrid UX, 데스크톱 미리보기 메뉴 연결(`IDM_CTX_PREVIEW_DOWNLOAD` → `DownloadController::GetPreviewUrl`)은 코드베이스에 연결되어 있습니다. 헤지드 레이싱(정책 테스트 완료, 프로덕션 비활성화), 사이트별 전체 UI 규칙, `GalleryDownloader` 디스패치는 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md)에서 계획 중/부분 구현 상태로 관리됩니다. TeraBox는 지원하지 않습니다.

<br>

<a id="light-and-dark-themes"></a>
## 라이트 및 다크 테마

Radium은 Windows 10 / 11에 맞춰 라이트와 다크 비주얼 모두를 최우선 수준으로 지원합니다. 밝은 낮 환경이나 어두운 작업 공간 어디서든 목록 그리드, 진행률 표시기, 설정 창까지 UI 전체가 자연스럽게 어우러집니다.

<p align="center">
  <img src="../../docs/images/readme/radium-main-window-light.png" alt="깔끔한 네이티브 Win32 스타일의 라이트 모드를 보여주는 Radium Download Manager 메인 창" width="100%">
  <br>
  <sub><b>라이트 모드 인터페이스:</b> 적응형 대비, 둥근 컨트롤, 즉각적인 테마 전환을 지원하는 깔끔한 주간용 화면.</sub>
</p>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>☀️ 라이트 모드</h3>
      <ul>
        <li><b>디자인 톤:</b> 선명하고 모던한 고대비 화이트 캔버스(<code>#FFFFFF</code>), 밝은 뉴트럴 표면(<code>#F5F7F9</code>), 부드러운 구분선(<code>#E1E8ED</code>).</li>
        <li><b>기본 강조색:</b> 선택 상태, 포커스 하이라이트, 진행률 게이지에 적용된 세련된 스카이 블루(<code>#168BCB</code>).</li>
        <li><b>타이포그래피:</b> WCAG AAA 가독성 기준을 충족하는 딥 차콜 본문(<code>#202124</code>)과 슬레이트 보조 정보(<code>#656B73</code>).</li>
        <li><b>네이티브 Windows 테마 통합:</b> Windows <code>Explorer</code> 테마 컨트롤 및 가벼운 반투명 유리 효과와 매끄럽게 어우러집니다.</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <h3>🌙 다크 모드</h3>
      <ul>
        <li><b>디자인 톤:</b> 딥 스페이스 슬레이트 캔버스(<code>#0F172A</code> / <code>#161618</code>)와 입체감 있는 네이비 표면(<code>#1E293B</code> / <code>#28282E</code>).</li>
        <li><b>기본 강조색:</b> Radium 고유의 코랄 레드(<code>#FF4757</code>)와 스트림 배지용 셀레스티얼 바이올렛(<code>#8B5CF6</code>).</li>
        <li><b>타이포그래피:</b> 야간에도 눈이 편안한 오프화이트 본문(<code>#F8FAFC</code>)과 차분한 슬레이트 보조 레이블(<code>#94A3B8</code>).</li>
        <li><b>네이티브 Windows 테마 통합:</b> <code>DarkMode_Explorer</code> 컨트롤 스타일, 다크 창 프레임, 은은한 테두리 조명을 완벽 지원합니다.</li>
      </ul>
    </td>
  </tr>
</table>

### 동적 테마 전환, WCAG-AA 10종 프리셋 및 시스템 감지
- **엄선된 10가지 기본 프리셋:** `Radium Dark`, `Radium Light`, `Classic Win32`, `High Contrast`, `Metro Blue`, `Fluent Slate`, `Emerald`, `Aero Glass`, `Nord`, `Solarized Dark` — 모든 프리셋은 창 배경과 표면 배경 모두에서 **WCAG AA(`>= 4.5:1`)** 텍스트 대비를 충족하도록 검증되었습니다(`src/ui/design/theme_presets.hpp`).
- **시스템 동기화(`system`):** Windows 시스템 전체 앱 테마(개인 설정 레지스트리 `AppsUseLightTheme`)를 자동으로 감지하고 따릅니다. Windows 테마를 바꾸면 재시작 없이 Radium에 즉시 반영됩니다.
- **명시적 고정 및 저장:** 도구 모음이나 설정에서 원하는 테마를 언제든 고정할 수 있으며, 선택한 테마는 즉시 적용되어 재시작 후에도 유지됩니다.

<br>

<a id="multilingual-interface"></a>
## 다국어 인터페이스

Radium은 처음부터 전 세계 사용자를 염두에 두고 설계되었습니다. ISO 표준 언어 카탈로그와 오프라인 번역 리소스를 Win32 데스크톱 코어에 네이티브로 통합해 외부 웹 연결 없이도 완벽하게 동작합니다.

> [!NOTE]
> **README 번역 언어와 앱 인터페이스 언어의 차이:**
> 저장소를 깔끔하고 관리하기 쉽게 유지하기 위해, GitHub 전체 문서는 **12개 주요 README 언어**(상단 선택기에서 전환 가능)로 제공합니다. 반면 실제 **Radium 데스크톱 앱**에는 **24개 네이티브 언어 및 문자 체계**의 UI 카탈로그가 기본 내장되어 있습니다!

### 주요 다국어 기능
- **간편한 설정 전환:** **설정 센터**(`General` 탭) 또는 사이드바의 언어 항목에서 앱 언어를 즉시 바꿀 수 있습니다.
- **고유 문자 표기:** 모든 언어를 현지 고유 문자(예: *日本語*, *한국어*, *العربية*, *Русский*)로 표시해 누구나 자신의 언어를 바로 찾을 수 있습니다.
- **즉시 반영 및 설정 유지:** 언어를 변경하면 UI가 동적으로 갱신되며 앱을 재시작해도 설정이 그대로 유지됩니다.
- **시스템 로캘 자동 감지:** 최초 실행 시 `GetUserDefaultLocaleName`을 조회해 Windows 표시 언어에 자동으로 맞춥니다.
- **오프라인 자체 완결형:** 언어 문자열은 로컬 JSON 카탈로그(`translations/desktop.json`)에서 직접 로드되며, 누락된 키는 영어로 자동 대체됩니다.
- **문자 및 Unicode 정확성:** 내부는 UTF-8, Win32 경계는 `std::wstring`을 사용하는 네이티브 ISO C++20 Unicode 파이프라인을 적용했으며, 아랍어(`ar-SA`)와 페르시아어(`fa-IR`)를 위한 오른쪽에서 왼쪽(RTL) 레이아웃을 지원합니다.

<br>

<a id="performance-benchmarks"></a>
## 성능 벤치마크

> **Radium 평균 550.18 MiB/s·중앙값 574.62 MiB/s vs IDM 평균 200.39 MiB/s. 루프백 10/10 전승, 4/10라운드 지연 발생. 처리량 SD는 95.83 MiB/s(`<50 MiB/s` 목표 미달).**

Radium(**Candidate 1**: Experiment D + `WaitForMultipleObjects` 비순차 완료 회수)과 **Internet Download Manager(IDM)**를 **10회 교대 페어 라운드**로 비교했습니다(`http://127.0.0.1:8080/test_2gb.bin`, 가상 **2 GiB / 2,147,483,648바이트**, **동시 연결 8개**, 각 라운드 전 스토리지/Defender 쿨다운 적용). 두 앱 모두 바이트 무결성 검증을 **10/10** 통과했습니다.

| 지표 | Radium (평균 / 중앙값) | IDM (평균 / 중앙값) | Radium 분포 (SD / IQR) | 비고 |
| :--- | ---: | ---: | ---: | :--- |
| **처리량 (MiB/s)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | 최소 `349.34` · 최대 `694.23` (SD `<50` 미달) |
| **완료 시간 (실제 시간, s)** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | 전송 + 병합 (평균 3.85 s + 0.18 s) |
| **병합 시간 (s)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | 희소 단일 파일 커밋 vs 파트 병합 |
| **최대 RAM (MB)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | 평균 RAM: `38.03 MB` vs `40.42 MB` |
| **정확한 CPU 시간 (CPU·s)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | `psutil.cpu_times()` 기준 `user + system` |

```mermaid
xychart-beta
    title "10라운드 교대 루프백 처리량 (MiB/s, 8연결, 2 GiB 가상 파일)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "처리량 (MiB/s)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

<sub><i>막대: Radium (Candidate 1) · 선: IDM · <code>*</code>는 일시적인 <code>&lt;50 MiB/s</code> 구간이 관측된 Radium 라운드를 의미합니다(R2: 2회, R4: 3회, R5: 9회, R8: 1회; 총 15회 vs Experiment D 42회, SD <code>163.91 → 95.83 MiB/s</code>). 지연이 없던 라운드(n=6)는 평균 <code>611.22 MiB/s</code>, SD <code>46.03 MiB/s</code>를 기록했으며, 동일한 NVMe SSD에서의 순수 Win32 비버퍼 쓰기에서도 여전히 <code>110.5 MiB/s</code>의 SD(<code>222.5–378.8 MiB/s</code>)가 나타났습니다. 총 생성 HTTP 연결 수(최대 동시 8개): Radium 평균 <code>11.70</code>(<code>9–17</code>) vs IDM 평균 <code>13.00</code>(<code>10–17</code>).</i></sub>

> **테스트 환경 및 방법론**
> - **하드웨어:** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **OS:** Microsoft Windows 11 Pro Build 26300
> - **테스트 하네스:** `benchmarks/bench_server.py` (`--mode raw`, 2 GiB 가상 파일, 1 MiB 재사용 버퍼) · 250 ms `psutil` 샘플링 · 교대 실행(홀수 `Radium→IDM`, 짝수 `IDM→Radium`) · 디스크 쓰기 `< 5 MB/s` 및 `MsMpEng.exe < 15%` 대기 쿨다운.

- **시뮬레이션 WAN(단위 검증 완료):** `bench_server.py`의 `--rate-limit-mbps`는 **연결당** 제한입니다. **총 200 Mbps**(`25 Mbps × 8연결 = 23.84 MiB/s`, 지연 40 ms) 조건에서 Candidate 1은 **23.87 MiB/s(100.1%)**를 기록했습니다.
- **공개 HTTPS 상태:** GitHub Releases HTTP 206(`62,954,096`바이트) **통과**(`rc=0`, `34.80 s`, `1.73 MB/s`, 가변 외부 경로). Hetzner, OVH, 동시 공개 HTTPS 다운로드, 공개 HTTPS 일시 정지/이어받기는 테스트 환경의 호스트/네트워크 장애로 **미검증** 상태입니다.
- **적용 범위:** 이 결과는 테스트한 로컬 루프백 환경에만 해당하며, 모든 네트워크나 스토리지 장치에서 IDM보다 보편적으로 우월하다고 주장하지 않습니다. **15열 전체 라운드별 표**와 지연 분석은 [`benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md)에서, 실제 HTTPS 벤치마크(**8연결 vs 128연결**) 실행은 [`benchmarks/bench_realworld.py`](../../benchmarks/bench_realworld.py)에서 확인하세요.

<br>

<a id="high-performance-download-engine"></a>
## 고성능 다운로드 엔진

Radium은 [Brisk](https://github.com/BrisklyDev/brisk)에서 영감을 받은 인프로세스 동시 분할 HTTP/HTTPS 다운로드 엔진을 구현하고, 적응형 히스테리시스 분할 정책으로 한층 강화했습니다.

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

1. **사전 프로브:** 바이트 범위 요청을 보내 Range 지원 여부를 확인하고 콘텐츠 크기와 서버 제안 파일명을 추출합니다.
2. **초기 연결 생성:** 첫 연결을 연 뒤 서버가 바이트 범위를 지원하면 설정된 연결 한도(**기본 8, 최대 128까지 확장 가능**)까지 세그먼트 워커를 확장합니다.
3. **적응형 워크 스틸링 및 미세 테일 분할:** 워커가 맡은 구간을 마치면 **`16 KiB` 테일 분할 하한**과 적응형 **`64 MiB` 최대 요청 창**을 사용해 남은 최대 블록을 분할하여 후반부 지연 구간을 해소합니다.
4. **2단계 쓰기 예산 및 적응형 `STALL_GAPS`:** `GlobalWriteBudget`은 평상시 `32 MiB`를 유지하다가 NTFS `FlushFileBuffers` 지연 시 RAII 스코프 가드를 통해 최대 `256 MiB`(시스템 RAM 여유 한도 내)까지 동적으로 확장합니다. 각 세그먼트는 `PauseForDiskWait` / `ResumeFromDiskWait`를 추적하며 `max(2000 ms, 4 × longest_gap_ms)`로 느린 디스크에서의 오탐 없이 죽은 소켓을 복구합니다.
5. **거부 롤백 및 휴대용 `.radpart.json` 인계:** 잘못된 부분 범위 응답(`200 OK` / `416`)은 손상 없이 깔끔하게 롤백됩니다. 완료된 구간은 `<file>.part.radpart.json` 사이드카 매니페스트로 저장되어 다른 폴더나 PC에서도 이어받을 수 있습니다.
6. **원자적 커밋:** 다운로드 세그먼트는 희소 NTFS 스토리지(`FSCTL_SET_SPARSE`)를 사용하는 독립 `*.part` 파일에 기록되며, 모든 세그먼트가 100%에 도달하면 최종 대상 경로로 원자적 이름 변경이 수행됩니다.

현재 구현 및 검증 상태는 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md)와 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md)를 참고하세요.

<br>

<a id="bittorrent-downloads"></a>
## BitTorrent 다운로드

Radium은 로컬 `.torrent` 파일과 마그넷 링크를 위해 전용 보안 강화가 적용된 **libtorrent-rasterbar(`2.1.3`)** BitTorrent 엔진을 탑재하고 있습니다.

- **완전한 최신 프로토콜 스택:** BEP 9 마그넷 메타데이터 조회, BEP 52 v2/하이브리드(`btmh`) 토렌트, uTP 전송, MSE/PE 프로토콜 암호화(`prefer_rc4=false`), PEX, LSD, UPnP/NAT-PMP 포트 매핑, IPv6.
- **보안 및 엔진 강화:** `validate_https_trackers`, libtorrent 2.x 내장 `ssrf_mitigation`, IP당 단일 연결(`allow_multiple_connections_per_ip=false`), `close_redundant_connections`, `strict_end_game_mode`, NTFS 메타데이터 부하를 줄이는 `no_atime_storage` 적용.
- **스웜 가속 및 제어:** BEP 19 HTTP WebSeeds(`AddWebSeedsToTask`), 중복 제거 트래커 정규화(`http`/`https`/`udp`), 토렌트별 공유 비율 및 시딩 시간 제한(`SeedPolicy`), O(log N) PeerGuardian P2P / CIDR IP 차단 목록.
- **선택적 파일 트리 및 스트리밍:** 대화형 창에서 전체 파일 계층을 확인하고 선택 다운로드, 순차 미리보기 모드, 토렌트 생성, 감시 폴더를 사용할 수 있습니다.
- **내장 WebUI 및 토렌트 API:** 포트 `8463`에서 동작하는 무의존성 다크 모드 XSS 안전 WebUI로, 페어링 코드 인증, 실시간 스웜 진단(`/api/torrents/swarm`), 순차 스트리밍 전환(`/api/torrents/sequential`), IPFilter 상태(`/api/torrents/ipfilter/status`), RSS 피드 필터링(`/api/torrents/rss/filter`)을 제공합니다.
- **보안 강화 경량 바이너리:** ASLR, HighEntropyVA, DEP, OS 강제 Control Flow Guard(`/guard:cf`), **Intel CET 하드웨어 섀도 스택(`/CETCOMPAT`)** 을 적용해 빌드된 **16.54 MB** 네이티브 Win32 실행 파일(PE 내보내기 0, PDB 미포함).
- **충돌 복구:** 빠른 이어받기 데이터, 영속 DHT 상태, 검증된 피스 비트필드를 안전하게 저장해 재시작 시 즉시 복구합니다.

자세한 내용은 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md)와 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md)를 참조하세요.

<br>

<a id="adaptive-stream-pipeline"></a>
## 적응형 스트림 파이프라인

HLS, DASH, YouTube, 이미지 갤러리 미디어의 경우, Radium은 **네이티브 C++20 스트림 워커(`N_m3u8DL-RE` 호환)** 와 감독 실행되는 `yt-dlp`, `FFmpeg`, `gallery-dl`을 결합합니다.

- **네이티브 C++20 HLS/DASH 엔진:** `#EXT-X-BYTERANGE`(누적 오프셋), `#EXT-X-DISCONTINUITY`, 세그먼트별 `#EXT-X-MAP`, **`VodProof` 변형 식별 이어받기**(임시 서명 파라미터를 제거해 서명 URL이 갱신되어도 안전하게 이어받기), `[1s, 10s]` 범위 제한 라이브 HLS 커서, `--skip-unavailable`, 페일-클로즈 `BCrypt` AES-128-CBC 복호화를 지원합니다.
- **YouTube 복원력 및 스마트 랭킹:** `Deno > Node > Bun > QuickJS` 자동 탐색, `--remote-components ejs:github` 활성화, 로컬 `bgutil` PO 토큰 제공자 연결, 실제 URL `expire=` TTL(60초 오차 허용) 적용, `plain_id` 안전 가드와 함께 HDR/DV·오디오 언어/원본 우선·컨테이너 호환성(`MP4 → MKV` 폴백) 기준 포맷 정렬.
- **미리보기 프록시 및 클립 슬라이싱:** 토큰 인증 루프백 `StreamPrefetchHttpServer`가 **`.part` 디스크 테일링**, **32 MiB LRU 청크 캐시**, `RewriteM3u8PlaylistUris()` 실시간 재생목록 재작성을 제공하며, 구간 편집 fMP4 다운로드를 위한 ISOBMFF `sidx` v0/v1 바이트 범위 클립 슬라이서를 포함합니다.
- **후처리 및 관리형 도우미:** 자동 챕터, 컨테이너 메타데이터, 커버 썸네일, 오디오 전용 변환(`mp3`/`m4a`/`opus`/`flac`/`wav`), 인젝션 이스케이프가 적용된 k-익명 SHA-256 **SponsorBlock** 스윕라인 `FFMETADATA1` 챕터 병합, `BCrypt` SHA-256 도구 검증 및 `.old-N` Windows 잠긴 실행 파일 원자적 교체.
- **Job Object 샌드박싱 및 자격 증명 유출 차단:** 외부 프로세스 워커는 Windows Job Object(`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) 안에서 격리 실행되며, ACL로 보호된 임시 자격 증명 파일은 종료 시 즉시 삭제됩니다.
- **이미지 갤러리:** 엄격한 `http`/`https` 허용 목록과 `--` 플래그 인젝션 차단을 적용한 감독 `gallery-dl` 어댑터.

현재 스트림 파이프라인 범위는 [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md)와 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md)를 참고하세요.

DRM으로 보호된 스트림은 지원하지 않습니다. Radium은 알려진 DRM 신호를 감지하면 복호화를 시도하지 않고 거부합니다.

<br>

<a id="browser-integration"></a>
## 브라우저 통합

Radium은 Google Chrome, Brave, Microsoft Edge, Mozilla Firefox와 호환되는 깔끔하고 가벼운 Manifest V3 확장 프로그램을 제공합니다.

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

- **캡처 마감 시간 페일-오픈 및 전달 불확실성 처리:** 명시적 RPC `deadline`으로 Chromium의 `onDeterminingFilename`을 제어해 데스크톱에서 뒤늦은 대화상자가 열리지 않도록 합니다. `deliveryNotSent`(안전한 재시도/폴백 가능)와 `deliveryUncertain`(중복 다운로드 방지)을 구분하며, 호스트 부재 시 5초 백오프를 적용합니다.
- **쿠키 및 프라이버시 원칙:** CHIPS `partitionKey.topLevelSite` 쿠키 범위를 준수하고 `storeId`/`incognito` 플래그를 전달하며, 추측 프로브 시 `SameSite=Strict`와 계정 잠금 사이트 가드를 강제합니다. 또한 `Set-Cookie` 헤더를 수집하고 엄격한 UTF-8 POST 검증으로 `content-type`을 보존합니다(`multipart/*` 제외).
- **심층 미디어 감지 및 일괄 이미지 추출:** `MAIN` 월드 훅 + `Content-Type` 매니페스트 본문 캡처(`mpegurl`/`dash+xml`), `AttributionLedger`(`lockedByMse` 소유권 추적), 페이지 내 화질 목록 RPC `video.lookup`/`video.poll`(프라이빗 안전), `<img>`·`srcset`·오픈 Shadow DOM을 순회하는 `extractAllPageImages()`.
- **localhost 포트 노출 제로:** 모든 통신은 Native Messaging을 거쳐 사용자별 ACL로 제한된 Windows 명명된 파이프(`\\.\pipe\Radium_IPC_<UserSID>`)로만 브리지됩니다.
- **Service Worker 재시작 복원력:** 다운로드를 가로채기 전에 `chrome.storage.session` 복원을 대기하고, 완료된 레코드는 `chrome.downloads.onChanged`로 정리합니다.

자세한 내용은 [`docs/BROWSER_CAPTURE_PARITY.md`](../BROWSER_CAPTURE_PARITY.md)와 [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md)를 참조하세요.

<br>

<a id="under-the-hood"></a>
## 내부 아키텍처

```mermaid
flowchart TD
    Ext["브라우저 확장 프로그램<br><i>(Manifest V3)</i>"] -->|stdio| NMH["Native Messaging Host<br><code>radium-nmh.exe</code>"]
    NMH -->|명명된 파이프<br><code>Radium_IPC_&lt;SID&gt;</code>| IPC["IPC 서버<br><i>(JSON-RPC 2.0)</i>"]

    CLI["명령줄 인터페이스 (CLI)<br>지정 실행 모드"] --> Ctrl
    IPC --> Ctrl["Download Controller<br><i>(핵심 오케스트레이터)</i>"]

    Ctrl <--> DB[("SQLite 3 저장소<br><i>WAL 모드</i>")]
    Ctrl <--> UI["데스크톱 뷰<br><i>(Win32 / GDI)</i>"]
    Ctrl --> Engine["HTTP 세그먼트 엔진<br><i>(WinHTTP, 동시 범위)</i>"]
    Ctrl --> Torrent["libtorrent-rasterbar<br><i>(BEP 52 v2, DHT, PEX, uTP)</i>"]
    Ctrl --> WorkerMgr["스트림 워커 매니저<br><i>(Windows Job Object)</i>"]
    Torrent --> Disk

    WorkerMgr --> N_M3U8["N_m3u8DL-RE<br><i>스트림 프로빙</i>"]
    WorkerMgr --> FFMPEG["FFmpeg<br><i>머징 및 검증</i>"]

    Engine --> Disk[("로컬 스토리지<br><i>원자적 커밋</i>")]
    WorkerMgr --> Disk
```

### 핵심 설계 원칙
- **네이티브 효율성:** MSVC 19.38+(`/std:c++20`, `/permissive-`, `/W4`, `/WX`)로 컴파일됩니다. 내부는 UTF-8, Win32 API 경계는 `std::wstring`으로 일관된 Unicode를 처리합니다.
- **프로세스 격리:** 네트워크 스트리밍과 FFmpeg 병합은 Windows Job Object 내부의 별도 프로세스로 격리됩니다. 스트림 디코더가 비정상 종료되어도 데스크톱 앱이 종료되거나 기존 다운로드가 손상되지 않습니다.
- **정확한 상태 영속화:** 다운로드 진행률, 바이트 오프셋, 활성 세그먼트 분할 정보는 SQLite에 실시간으로 기록됩니다. 전원이 끊겨도 재시작 시 세그먼트 맵을 복구합니다.
- **단일 인스턴스 Win32 IPC:** 이미 실행 중인 상태에서 `radium.exe`를 다시 실행하면 기존 창을 자동으로 복원해 전면으로 가져옵니다.

자세한 내용은 [`docs/ARCHITECTURE_BOUNDARIES.md`](../ARCHITECTURE_BOUNDARIES.md)와 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md)를 참조하세요.

<br>

## 소스에서 빌드하기

소스에서 Radium을 컴파일하려면 **Windows 10 / 11**, **Visual Studio 2022**(C++를 사용한 데스크톱 개발 워크로드), **CMake 3.25 이상**이 필요합니다.

```powershell
git clone --recursive https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
# vcpkg 설치 경로를 가리키는 VCPKG_ROOT 필요 (매니페스트 의존성: vcpkg.json — libtorrent, curl[http2,ssl])
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

컴파일된 바이너리는 `build/radium-x64/Release/`에 생성됩니다. 자세한 내용은 [`CMakePresets.json`](../../CMakePresets.json) 및 [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md#2-build-systems-inventory)를 참조하세요.

<br>

<a id="testing-and-verification"></a>
## 테스트 및 검증

Radium은 자동화된 C++20 단위·코어·적대적·퍼즈 테스트 및 JS 브라우저 확장 테스트 스위트로 검증됩니다.

| 스위트 | 검증 결과 |
| :--- | :--- |
| `radium_unit_tests.exe` (적대적, 패리티 및 Phase 0/1 스위트 #97–#103 포함) | **103 / 103 스위트 PASSED** |
| `radium_core_tests.exe` (스케줄러, SQLite WAL, 레이아웃 성능, 추측 인계) | **32 / 32 스위트 PASSED** |
| `node tests/test_extension_detection.js` | **20 / 20 스위트 (29 / 29 엣지 시나리오) PASSED** |
| libFuzzer 타깃 (`.github/workflows/fuzz.yml`) | **14개 타깃** |
| `scripts/check_wiring.py` 데드 코드 및 호출 지점 게이트 (CI) | **189개 파일 검사 (CI 차단 적용; 허용 목록 0건)** |
| `scripts/check_translations.py` 번역 정합성 게이트 (CI) | **24개 로캘 × 40개 키 (누락 0, 초과 0, 플레이스홀더 불일치 0)** |
| `scripts/check_docs_claims.py` 문서 주장 검증 게이트 (CI) | **`docs/REPO_TRUTH.md` 및 `benchmarks/RESULTS.md` 대조 검증 완료** |

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

저장소에는 C++ 회귀, 브라우저 확장, 통합 테스트 스위트가 포함되어 있습니다. 감사 및 검증 문서를 확인하세요:
- [저장소 사실 감사 (REPO_TRUTH.md)](../REPO_TRUTH.md)
- [범위 원장 (SCOPE_LEDGER.md)](../SCOPE_LEDGER.md)
- [문서 색인 (INDEX.md)](../INDEX.md)
- [Windows 릴리스 워크플로](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## HTTP 서버 호환성

Radium은 서버가 유효한 `206 Partial Content` 범위 응답을 확인해 준 경우에만 분할 다운로드를 사용합니다. 범위 요청을 지원하지 않으면 단일 연결을 사용합니다. 이후 범위 요청이 `200 OK`나 잘못된 범위 데이터를 반환하면 기록하기 전에 해당 응답을 거부하고, 시작되지 않은 작업을 돌려보내 안전하게 이어받습니다. 이어받기는 저장된 진행률과 사용 가능한 원격 검증자를 활용하며, 원격 리소스가 변경된 경우 처음부터 다시 시작해야 할 수 있습니다. 지원 여부는 서버와 리소스에 따라 달라집니다.

## 베타 테스트 참여

Radium은 **텔레메트리 없이** 배포되므로 다양한 ISP, CDN, 브라우저 환경의 엣지 케이스를 다듬기 위해 베타 테스터 여러분의 실제 피드백이 꼭 필요합니다.

- **토론 및 벤치마크 공유:** [GitHub Discussions](https://github.com/alve33/Radium-Download-Manager/discussions)
- **진단 정보와 함께 버그 신고:** Radium에서 **Help → Report Bug with Diagnostics**를 열면 민감 정보가 마스킹된 진단 `.zip`(최근 로그 5,000줄, 정리된 `host_policy.db`, 시스템 사양)을 생성하고 사전 작성된 [버그 리포트](https://github.com/alve33/Radium-Download-Manager/issues/new?template=bug_report.yml)를 실행합니다.

### 지금 테스트가 필요한 항목
1. 사용 중인 네트워크에서 **8연결 vs 128연결**을 비교하는 실환경 HTTPS(TLS 1.3) 벤치마크를 실행해 주세요:
   ```powershell
   python benchmarks/bench_realworld.py --rounds 3 --connections 8 128 --md-out realworld_report.md
   ```
2. 특정 호스트의 `tail_policy` 지연 분할, `STALL_GAPS` 오복구 또는 연결 상한 회귀 현상이 발생하면 CDN/호스트 이름 및 생성된 진단 번들과 함께 제보해 주세요.

<br>

## 기여하기

버그 리포트와 핵심에 집중된 Pull Request를 환영합니다. 기여 전 [CONTRIBUTING.md](../../CONTRIBUTING.md)를 읽고 [AGENTS.md](../../AGENTS.md)의 저장소 가이드라인을 따라 주세요.

<br>

<a id="license-and-credits"></a>
## 라이선스 및 크레딧

Radium Download Manager는 **Apache License, Version 2.0**([Apache-2.0](../../LICENSE))에 따라 배포되는 오픈 소스 소프트웨어입니다.

### 서드파티 구성 요소
Radium은 [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE)(MIT), [FFmpeg](https://ffmpeg.org/)(LGPL), [Microsoft WIL](https://github.com/microsoft/wil)(MIT), [SQLite](https://www.sqlite.org/)(퍼블릭 도메인), [nlohmann/json](https://github.com/nlohmann/json)(MIT)을 사용합니다. 자세한 내용은 [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) 및 [`NOTICE`](../../NOTICE)를 확인하세요.

<br>

<p align="center">
  <sub>Radium Download Manager · Windows를 위한 고성능 네이티브 오픈 소스 다운로드 매니저.</sub><br>
  <sub>C++20 및 Win32로 제작. Apache-2.0 라이선스.</sub>
</p>
