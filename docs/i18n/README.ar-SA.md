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
