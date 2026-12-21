<div dir="rtl">

<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="شعار Radium Download Manager" width="112" height="112">
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center" dir="ltr">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <b>العربية</b>
</p>

<p align="center">
  <b>مدير تنزيلات أصلي بلغة C++20 لنظامي Windows 10 / 11</b><br>
  محرك HTTP/HTTPS تكيفي حتى 128 اتصالاً · BitTorrent عبر libtorrent v1/v2 · مسار فيديو HLS/DASH وYouTube · التقاط متصفح MV3 بدون منافذ localhost · يتضمن DoH وفحص Defender والنقل عبر LAN وواجهة CLI وخادم MCP.
</p>

## المزايا الرئيسية

- **سرعة أصلية واستهلاك منخفض للذاكرة:** بدون Electron. مكتوب بالكامل بلغة ISO C++20 / Win32 مع ذروة ذاكرة تبلغ نحو 18–22 ميجابايت أثناء التنزيلات الكبيرة.
- **محرك HTTP تكيفي بـ 128 اتصالاً:** تقسيم متساوٍ مسبق، تقسيم نهائي بحجم `16 KiB`، استلام الذيل بدون بايتات مكررة (`tail_policy.hpp`)، سياسة سباق محدودة الميزانية، محرك قواعد المواقع (`site_rule_engine.hpp`)، ميزانية كتابة ذات مستويين (`32 MiB → 256 MiB`)، إيقاف `disk_wait` لكل مقطع، استرداد تكيفي `STALL_GAPS`، ذاكرة مؤقتة DoH، مخطط SQLite v3 (`host_policy`)، وحفظ/استعادة ذرية لملف `.radpart.json`.
- **التقاط متصفح مُحصَّن (MV3):** يدعم Chrome وBrave وEdge وFirefox عبر Windows Named Pipes المحمية بـ ACL (بدون منافذ localhost)، مهلة fail-open، معالجة عدم يقين التسليم، نقل CHIPS والتصفح الخفي وPOST، و`AttributionLedger` وجمع `Set-Cookie` و`video.lookup/poll`.
- **الفيديو والبث وBitTorrent:** عامل HLS/DASH أصلي بـ C++20 (`VodProof`، `BYTERANGE`، `DISCONTINUITY`، AES-128)، تقطيع `sidx`، وSponsorBlock `FFMETADATA1`، وترتيب HDR/اللغة، و`gallery-dl`، ووكيل معاينة `.part` (`DownloadController::GetPreviewUrl`)، و**libtorrent-rasterbar** (BEP 52 v2، uTP، MSE/PE، WebSeeds، قائمة حظر IP).
- **الأمان والأتمتة:** فحص Windows Defender (الوضع الصارم)، عزل Job Objects، التحكم عن بُعد (`POST /api/v1/handoff` مع تعزيز التحقق من الرمز)، وaria2 JSON-RPC، وخيارات CLI متوافقة مع IDM (`/d /p /f /n /a /s /q`)، ومصنّف الروابط (`ClassifyUrlsForGrabber`).

## الاختبارات والتحقق

| الحزمة | النتيجة |
| :--- | :--- |
| `radium_unit_tests.exe` (بما في ذلك الحزم #97–#103) | **103 / 103 PASSED** |
| `radium_core_tests.exe` | **32 / 32 PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 (28 حالة حدية) PASSED** |
| أهداف libFuzzer (`.github/workflows/fuzz.yml`) | **13 هدفاً** |
| `scripts/check_wiring.py` | **فحص 187 ملفاً (8 غير موصولة)** |

## التنزيل والبناء من المصدر

تتوفر الإصدارات عبر [GitHub Releases](https://github.com/alve33/Radium-Download-Manager/releases/latest). يتم تحميل إضافة المتصفح يدوياً من مجلد [`extension/`](../../extension/).

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

## الترخيص

[Apache License 2.0](../../LICENSE). راجع [`README.md`](../../README.md) و[`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md).

</div>

## تقنية BitTorrent الحديثة والأمان

يتضمن Radium محرك **libtorrent-rasterbar (`2.1.3`)** حديث ومُحصّن بالكامل:

- **بروتوكولات حديثة:** دعم BEP 9 وBEP 52 (v2/Hybrid `btmh`)، وuTP، وMSE/PE مع تعطيل تفضيل RC4، وDHT وPEX وLSD وUPnP/NAT-PMP وIPv6.
- **حماية مُدمجة للمحرك:** التحقق الصارم من شهادات HTTPS للمتتبعات (`validate_https_trackers`)، والحماية المدمجة من SSRF (`ssrf_mitigation`)، ومنع تعدد الاتصالات لكل IP، و`no_atime_storage` لتقليل الحمل على NTFS.
- **واجهة ويب مُدمجة وواجهات برمجية:** واجهة ويب داكنة خالية من الاعتماديات على المنفذ `8463` مع مصادقة برمز الاقتران، وفحص السرب (`/api/torrents/swarm`)، والوضع المتسلسل (`/api/torrents/sequential`)، وحالة IPFilter، وتصفية RSS (`/api/torrents/rss/filter`).
- **تحصين الملف التنفيذي:** ASLR وHighEntropyVA وDEP وControl Flow Guard (`/guard:cf`) ومكدس الظل العتادي **Intel CET (`/CETCOMPAT`)** ضمن ملف Win32 أصلي خفيف بحجم **16.54 MB** بدون تصديرات PE أو ملف PDB.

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
