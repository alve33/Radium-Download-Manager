<div dir="rtl">

<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="الشعار الرسمي لبرنامج Radium Download Manager" width="128" height="128">
</p>

<p align="center">
  <picture>
    <img alt="Radium Download Manager" src="https://img.shields.io/badge/RADIUM-DOWNLOAD%20MANAGER-e03131?style=for-the-badge&logo=windows11&logoColor=white" height="42">
  </picture>
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center" dir="ltr">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <b>العربية</b>
</p>

<p align="center">
  <b>مدير تنزيلات أصلي بلغة C++20 لنظامي Windows 10 / 11، مُصمَّم ليتفوّق على البدائل التقليدية المثقَلة.</b><br>
  محرك HTTP/HTTPS تكيّفي حتى 128 اتصالاً · BitTorrent v1/v2 عبر libtorrent · مسار فيديو أصلي لـ HLS/DASH وYouTube · التقاط متصفح MV3 بلا منافذ localhost · مع DoH وفحص Defender والنقل عبر الشبكة المحلية (LAN) وواجهة CLI وخادم MCP.<br>
  بلا تضخّم Electron إطلاقاً. متوسط ذروة الذاكرة <b>41.78 MB</b> / السرعة الوسيطة <b>574.62 MiB/s</b> (اختبار loopback من 10 جولات بـ 8 اتصالات مع تفريغ NTFS؛ الانحراف المعياري <code>95.83 MiB/s</code>، ولم يتحقق هدف <code>&lt;50 MiB/s</code>؛ راجع <a href="#performance-benchmarks">الإحصاءات الكاملة</a>). <sub><i>اختبار المحرك المعزول (128 اتصالاً، بلا تفريغ قرص): ذروة الذاكرة 57.21 MB، السرعة 387.59 MB/s.</i></sub>
</p>

<p align="center" dir="ltr">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="أحدث إصدار" src="https://img.shields.io/github/v/release/alve33/Radium-Download-Manager?style=flat-square"></a>
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="تنزيل لنظام Windows" src="https://img.shields.io/badge/Download-Windows%20x64%20(v2.2.2)-0078D4?style=flat-square&logo=windows11"></a>
  <img alt="اللغة: C++20" src="https://img.shields.io/badge/Language-ISO%20C%2B%2B20-00599C?style=flat-square&logo=c%2B%2B">
  <img alt="الواجهة: Win32 أصلية" src="https://img.shields.io/badge/UI-Native%20Win32-22c55e?style=flat-square">
  <img alt="الإضافة: Manifest V3" src="https://img.shields.io/badge/Extension-Manifest%20V3-eab308?style=flat-square&logo=googlechrome">
  <img alt="الترخيص: Apache-2.0" src="https://img.shields.io/badge/License-Apache--2.0-blue.svg?style=flat-square">
  <a href="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml"><img alt="بناء إصدار Windows" src="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#quick-overview"><b>نظرة عامة</b></a> ·
  <a href="#downloads--installation"><b>التنزيل</b></a> ·
  <a href="#key-features"><b>المزايا</b></a> ·
  <a href="#light-and-dark-themes"><b>السمات</b></a> ·
  <a href="#multilingual-interface"><b>اللغات</b></a> ·
  <a href="#performance-benchmarks"><b>المقارنة مع IDM</b></a> ·
  <a href="#high-performance-download-engine"><b>محرك التنزيل</b></a> ·
  <a href="#bittorrent-downloads"><b>BitTorrent</b></a> ·
  <a href="#adaptive-stream-pipeline"><b>مسار البث</b></a> ·
  <a href="#browser-integration"><b>التقاط المتصفح</b></a> ·
  <a href="#under-the-hood"><b>البنية الداخلية</b></a> ·
  <a href="#testing-and-verification"><b>الاختبارات</b></a> ·
  <a href="#license-and-credits"><b>الترخيص والحقوق</b></a>
</p>

<br>

<p align="center">
  <img src="../../docs/images/readme/radium-main-window.png" alt="النافذة الرئيسية لبرنامج Radium Download Manager تعرض التنزيلات المجزّأة النشطة وسرعات النقل وفلاتر التصنيف" width="100%">
  <br>
  <sub>النافذة الرئيسية لـ Radium: سمة Deep Charcoal الداكنة، أشرطة تقدّم مجزّأة فورية، مؤشرات السرعة والحجم، وفلاتر التصنيف.</sub>
</p>

<br>

## حالة المشروع ونطاقه

ترتبط كل المزايا المذكورة أدناه مباشرةً بملفّي [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) و[`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) (مع تحقّق آلي في CI عبر `scripts/check_docs_claims.py`).

- **مزايا المحرك الأساسي المُطلقة:** محرك HTTP/HTTPS حتى 128 اتصالاً (تجزئة نهائية بعتبة `16 KiB`، ميزانية كتابة NTFS ذات مستويين، واستئناف محمول عبر `.radpart.json`)، وDoH (RFC 8484)، وفحص Windows Defender (`MpCmdRun.exe`)، وأداة سطر أوامر مستقلة (`radium-cli.exe`)، وفك ضغط ZIP الانتقائي والأرشيفات الخارجية، ومجدول مع محدد سرعة مزدوج بدلو الرموز (token bucket)، و10 سمات متوافقة مع WCAG-AA، و24 لغة واجهة تعمل دون اتصال.
- **مزايا التقاط المتصفح المُطلقة:** إضافة Chromium MV3 (لـ Chrome وBrave وEdge) تتواصل عبر أنابيب Windows المسمّاة المحمية بـ ACL (`radium-nmh.exe`، بلا أي منافذ localhost). *(دعم الإضافة المؤقتة لـ Firefox موصول عبر `manifest.firefox.json` — راجع [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).)*
- **مزايا التورنت المُطلقة:** دعم BitTorrent v1 وv2/الهجين (`btmh` / BEP 52) عبر `libtorrent-rasterbar` 2.1.3 مع روابط magnet (BEP 9) وWebSeeds (BEP 19) وuTP وMSE/PE وPEX/LSD وحدود نسبة/مدة البذر وقائمة حظر IP.
- **مزايا البث المُطلقة:** عامل HLS/DASH أصلي بلغة C++20 (`BYTERANGE` و`DISCONTINUITY` واستئناف `VodProof` ومؤشر بث مباشر مقيد وفك تشفير AES-128 بنمط fail-closed).
- **مزايا خارطة الطريق (مخطط لها / غير مُطلقة بعد):** السباق المُحوط (*hedged racing*؛ السياسة مختبرة في `tail_policy.hpp` ومعطلة في الإنتاج)، ومحرر واجهة كامل لقواعد كل موقع (ترشيح الترويسات في الخلفية موجود في `site_rule_engine.hpp`)، والتوزيع الإنتاجي لـ `GalleryDownloader`، وإشعارات WebSocket الفورية لـ aria2.
- **الأنظمة الفرعية الخارجية المدمجة:** `libtorrent-rasterbar` و`yt-dlp` و`FFmpeg` و`gallery-dl` و`N_m3u8DL-RE` (راجع [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) و[`NOTICE`](../../NOTICE)).
- **غير مدعوم:** فك تشفير DRM، وTeraBox، والتتبع/الحسابات السحابية، وأوامر aria2 التالية: `addTorrent` / `addMetalink` / `shutdown` / `forceShutdown` / `changePosition` / `changeUri`.

> قدرات إضافية مثل النقل عبر LAN وخادم MCP (`--mcp`) وaria2 RPC وواجهة الويب البعيدة وواجهة Torrent WebUI ووكيل/قائمة المعاينة ومحرك MEGA وتكاملات Debrid ولاقط الروابط ولاقط المواقع **موصولة** في الشيفرة وتخضع لتحقق ميداني أوسع (راجع [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md#2-wired-but-not-fully-proven)).

<br>

<a id="quick-overview"></a>
## نظرة سريعة

Radium مدير تنزيلات خفيف وفائق السرعة لنظامي Windows 10 / 11، صُمّم ليحلّ محل البدائل الضخمة المليئة بالإعلانات. يجمع بين تنزيل الملفات السريع متعدد الاتصالات، وجلب الفيديو بنقرة واحدة من المتصفح، ودمج مسارات البث (muxing).

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ سرعة أصلية</h3>
      بلا أي ثقل من Electron. مكتوب بالكامل بلغة C++20 مع Win32 وDirect2D/GDI. يقلع في أجزاء من الثانية ويحافظ على بصمة ذاكرة محدودة (41.97 MB ذروة RAM وسيطة في اختبار loopback من 10 جولات بـ 8 اتصالات وتفريغ NTFS؛ و57.21 MB في اختبار المحرك المعزول بـ 128 اتصالاً دون تفريغ قرص). راجع <a href="../../benchmarks/RESULTS.md">benchmarks/RESULTS.md</a>.
    </td>
    <td width="25%" valign="top">
      <h3>🔀 محرك تكيّفي بـ 128 عاملاً</h3>
      يتدرج من اتصال واحد حتى 128 اتصالاً مع تقسيم أولي متكافئ، وتجزئة ذيل بحجم <code>16 KiB</code>، واستلام ذيل بلا تكرار (<code>tail_policy.hpp</code>؛ سياسة السباق المُحوط مختبرة وغير مفعلة إنتاجياً بعد)، وتصفية الترويسات الحساسة (<code>site_rule_engine.hpp</code>؛ واجهة القواعد الكاملة لكل موقع مخطط لها)، وميزانية كتابة من مستويين (<code>32 MiB → 256 MiB</code> أثناء تفريغ NTFS)، وإيقاف <code>disk_wait</code> لكل مقطع، واستعادة المقابس المتوقفة <code>STALL_GAPS</code>، وذاكرة مؤقتة لـ DoH، وحدود <code>host_policy</code> دائمة في SQLite (تبقى بعد إعادة التشغيل مع تضاؤل خلال 7 أيام)، وتسليم آمن ومنقّح عبر <code>.radpart.json</code>.
    </td>
    <td width="25%" valign="top">
      <h3>🌐 التقاط متصفح مُحصَّن</h3>
      إضافة MV3 لمتصفحات Chrome وBrave وEdge وFirefox عبر أنابيب Windows المسمّاة المحمية بـ ACL (بلا منافذ localhost). تتضمن تجاوز المهلة الآمن (fail-open)، ومعالجة عدم يقين التسليم، ونقل CHIPS والتصفح الخفي وطلبات POST، و<code>AttributionLedger</code>، وجمع <code>Set-Cookie</code>، و<code>video.lookup/poll</code>، وسحب صور الصفحة دفعة واحدة.
    </td>
    <td width="25%" valign="top">
      <h3>🎬 فيديو احترافي وBitTorrent</h3>
      عامل HLS/DASH أصلي بـ C++20 (استئناف <code>VodProof</code>، و<code>BYTERANGE</code>، و<code>DISCONTINUITY</code>، ومؤشر بث مباشر مقيد، وAES-128 بنمط fail-closed)، ومقص مقاطع <code>sidx</code> حسب نطاق البايتات، وSponsorBlock <code>FFMETADATA1</code>، وترتيب HDR/اللغة، و<code>gallery-dl</code>، ووكيل معاينة <code>.part</code>، إضافة إلى <b>libtorrent-rasterbar</b> (BEP 52 v2 وuTP وMSE/PE وWebSeeds وقائمة حظر IP).
    </td>
  </tr>
</table>

<br>

<a id="downloads--installation"></a>
## التنزيل والتثبيت

أحدث إصدار منشور هو **[v2.2.2](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2)**.

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-2.2.2.exe">
    <img alt="تنزيل لنظام Windows 10/11 (x64)" src="https://img.shields.io/badge/Download%20for%20Windows%2010%2F11%20(x64)-v2.2.2%20Standard%20Installer-0078D4?style=for-the-badge&logo=windows11&logoColor=white" height="46">
  </a>
</p>

<p align="center">
  <sub>المُثبِّت الموصى به لنظام Windows 10 / 11 x64 — يضم Radium وأدوات البث (N_m3u8DL-RE وFFmpeg) وNative Messaging Host وملفات إضافة المتصفح MV3.</sub>
</p>

<details>
<summary><b>الحزم المتقدمة والمحمولة</b> (ARM64، حزم ZIP محمولة، Core، MSIX، قيم التحقق)</summary>

| الحزمة | المعمارية | الصيغة | الوصف |
| :--- | :---: | :---: | :--- |
| **Radium Portable Full** | x64 | [أرشيف ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Full.zip) | حزمة محمولة تتضمن أداتي البث N_m3u8DL-RE وFFmpeg |
| **Radium Portable Core** | x64 | [أرشيف ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Core.zip) | الحزمة الأساسية؛ يلزم توفير أدوات البث بشكل منفصل |
| **Radium Core Installer** | x64 | [مُثبِّت (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-Core-2.2.2.exe) | مُثبِّت خفيف دون ملفات البث المدمجة |
| **Radium Installer (ARM64)** | ARM64 | [مُثبِّت (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-ARM64-2.2.2.exe) | مُثبِّت أصلي لنظام Windows 10 / 11 على معمارية ARM |
| **Radium Portable Full (ARM64)** | ARM64 | [أرشيف ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-ARM64-Full.zip) | حزمة محمولة تتضمن أدوات البث لمعمارية ARM64 |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2) | حزم MSIX غير موقّعة جاهزة للمتجر (تتطلب شهادة موثوقة أو المتجر) |
| **Browser Extension (Manual ZIP)** | متعددة المتصفحات | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/radium-extension.zip) | إضافة Manifest V3 مستقلة لـ Chrome وBrave وEdge وFirefox |

تتوفر قيم التحقق التشفيرية لجميع الملفات التنفيذية المنشورة في [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/SHA256SUMS.txt).

</details>

> [!NOTE]
> ### 🧩 تسجيل إضافة المتصفح
> يقوم مُثبِّت Windows تلقائياً بنشر ملفات إضافة MV3 في `%LOCALAPPDATA%\Radium\extension\`، وتسجيل ملفات تعريف Native Messaging Host (`com.radium.nmh.json` والأسماء البديلة الخاصة بـ Chrome وEdge وBrave وFirefox)، وكتابة مفاتيح التسجيل للإضافات الخارجية في Chromium (`HKCU\Software\Google\Chrome\Extensions\<ID>` ومقابلاتها لـ Edge وBrave).
>
> **الإصدارات المحمولة:** شغّل `scripts\register-native-messaging.ps1` مرة واحدة من المجلد المحمول لتسجيل Native Messaging Host.
>
> *ملاحظة حول سياسات المتصفح:* تقيّد الإصدارات الحديثة من Chrome وEdge على Windows تحميل الإضافات الخارجية غير المحزّمة عبر السجل خارج Chrome Web Store / Edge Add-ons أو سياسات المؤسسات. إذا لم تُفعَّل الإضافة تلقائياً بعد إعادة التشغيل، فحمّل المجلد `%LOCALAPPDATA%\Radium\extension\` مرة واحدة عبر `chrome://extensions` ← **وضع المطوّر** ← **تحميل إضافة غير محزّمة** (ولـ Firefox عبر `about:debugging#/runtime/this-firefox` ← `manifest.firefox.json`).

<br>

<a id="key-features"></a>
## المزايا الرئيسية

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-new-download-dialog.png" alt="نافذة تنزيل جديد في Radium تعرض الفحص المسبق للبيانات الوصفية وتحديد التصنيف وحساب مساحة القرص" width="100%">
      <br>
      <sub>نافذة إضافة تنزيل فورية مع فحص مسبق للملف واختيار المجلد والتحقق من مساحة القرص.</sub>
      <h3>اعتراض ذكي وفحص مسبق</h3>
      سواء بدأ التنزيل من إضافة المتصفح أو رصد الحافظة أو إدخال الرابط يدوياً، يتحقق Radium من الطلب قبل استهلاك عرض النطاق.
      <br><br>
      <b>القدرات:</b>
      <ul>
        <li>فحص مسبق للترويسات (<code>HEAD</code>/<code>Range</code>) وفك ترميز أسماء الملفات وفق RFC 5987 / 6266</li>
        <li>حساب المساحة المتاحة في القرص لحظياً مع حجز مسبق آمن للمساحة</li>
        <li>اختيار ديناميكي لجودة البث (الأفضل، فيديو فقط، صوت فقط)</li>
        <li>حماية ضد اجتياز المسارات (إزالة <code>..</code> وتدفقات NTFS البديلة <code>:</code>)</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-add-torrent-dialog.png" alt="نافذة إضافة تورنت في Radium تعرض شجرة الملفات الانتقائية وفحص الحجم وخيارات التحقق من القطع" width="100%">
      <br>
      <sub>نافذة أصلية لإضافة التورنت مع اختيار انتقائي لشجرة الملفات وفحص البيانات الوصفية وتقدير المساحة.</sub>
      <h3>BitTorrent عبر libtorrent-rasterbar (v1 وv2/هجين)</h3>
      أضف ملفات `.torrent` أو روابط magnet مباشرةً. يحلّل Radium البيانات الوصفية ويعرض بنية الملفات لتنتقي ما تريد تنزيله مع تحكم متقدم في السرب.
      <br><br>
      <b>القدرات:</b>
      <ul>
        <li>بيانات magnet الوصفية (BEP 9)، وتورنت BEP 52 v2/هجين، وuTP، وتشفير MSE/PE، وPEX وLSD وUPnP/NAT-PMP وIPv6</li>
        <li>دعم HTTP WebSeeds (BEP 19 عبر <code>AddWebSeedsToTask</code>)، وتطبيع المتتبعات، وDHT دائم / استئناف سريع</li>
        <li>حدود نسبة المشاركة ومدة البذر لكل تورنت مع قائمة حظر IP (PeerGuardian P2P / CIDR) بكفاءة O(log N)</li>
        <li>شجرة ملفات تفاعلية، ووضع البث المتسلسل، وإنشاء التورنت، ومجلدات المراقبة</li>
      </ul>
    </td>
  </tr>
  <tr>
    <td colspan="2" valign="top">
      <img src="../../docs/images/readme/radium-settings-dialog.png" alt="مركز إعدادات Radium يعرض حدود الاتصالات وتوجيه مجلدات التصنيف وإعدادات الوكيل وحالة التكامل مع المتصفح" width="100%">
      <br>
      <sub>مركز إعدادات شامل: تزامن الاتصالات، توجيه المجلدات حسب التصنيف، إعدادات الوكيل، وحالة اتصال IPC بالمتصفح.</sub>
      <h3>تخصيص عميق وتكامل أصلي مع النظام</h3>
      تحكّم في أدق تفاصيل النقل: اضبط عدد الاتصالات (1–128)، والحد العام للسرعة، ومجلدات الحفظ الافتراضية لكل نوع ملف، ومسارات الوكيل (مباشر، النظام، يدوي، PAC)، وDNS-over-HTTPS المشفّر، وقوائم كلمات مرور الأرشيفات، وقواعد التكامل مع المتصفح.
    </td>
  </tr>
</table>

### تحصين الأنظمة الفرعية الأساسية

- **DNS مشفّر وخصوصية الشبكة:** محلّل JSON DNS-over-HTTPS مدمج وفق RFC 8484 (Cloudflare وGoogle وQuad9 وخادم HTTPS مخصص) مع تحقق صارم من سجلات `A`/`AAAA` وحماية من التجاوز وذاكرة TTL مؤقتة محدودة بـ 512 مدخلاً.
- **لاقط الروابط ومضيفو السحابة وDebrid:** لاقط دفعي للروابط المتعددة من الحافظة وHTML مع التجميع حسب المضيف والتصنيف التلقائي، وتطبيع مباشر لتجاوز تنبيهات ملفات Google Drive الكبيرة، ودعم Gofile وMediaFire وRapidgator ومحرك MEGA الأصلي وخدمات Debrid (Real-Debrid وAllDebrid وPremiumize وTorBox وMega-Debrid) وClick'n'Load 2.
- **الجدولة وتحديد السرعة:** نوافذ زمنية محلية حتمية للبدء والإيقاف، وتراجع زمني عند إعادة المحاولة، وتسوية النوافذ الفائتة أثناء عدم الاتصال، وإجراءات ما بعد انتهاء القائمة (`SLEEP`/`SHUTDOWN`)، وتحديد سرعة مزدوج بدلو الرموز عبر HTTP وFTP وBitTorrent.
- **الأرشيفات وأتمتة ما بعد التنزيل:** معاينة وفك ضغط ZIP الانتقائي، وفك ضغط مُراقَب عبر `7-Zip` / `NanaZip` / `PeaZip` داخل Windows Job Objects مع تجربة كلمات المرور المحفوظة عبر stdin فقط (فشل سريع بحد أقصى 64 محاولة)، وتخطيط آمن لفك الضغط في الموضع نفسه، والحذف إلى سلة المحذوفات (`SHFileOperationW`).
- **لاقط المواقع (*Site Grabber*):** زاحف BFS محدود بعمق (1–5) وسقف صفحات، واستخراج روابط HTML/CSS، وتمرير الرابط الأساسي بعد إعادة التوجيه، ودفاعات SSRF صارمة ضد العناوين الخاصة والمحلية والبث المتعدد.
- **فحص الفيروسات والسلامة:** فحص تلقائي بعد التنزيل عبر Windows Defender (`MpCmdRun.exe`) مع وضع الفشل الصارم (`av_strict_mode`)، والتحقق من SHA-256 عبر `BCrypt`، و13 هدفاً لاختبار التعمية libFuzzer.
- **التحكم عن بُعد والنقل عبر LAN وCLI والذكاء الاصطناعي (MCP):** واجهة ويب بعيدة موثّقة (`Bearer` / توقيع `Radium-Sig` ثابت الزمن)، وميزة **الإرسال إلى جهاز** عبر الشبكة المحلية (`POST /api/v1/handoff` + إشارة اكتشاف UDP `RDM1`)، وaria2 JSON-RPC، وخادم MCP عبر stdio لمساعدي الذكاء الاصطناعي، وأداة `radium-cli.exe` المستقلة بخيارات متوافقة مع IDM (`/d /p /f /n /a /s /q`).
- **استعادة الروابط المنتهية والمرايا:** عند انتهاء صلاحية رابط تنزيل، أعد التقاطه من المتصفح ليواصل Radium المهمة نفسها من الرابط الجديد بعد التأكد من تطابق الملف. كما يتم التحقق من روابط المرايا الإضافية عبر أخذ عينات من المحتوى قبل استخدامها.
- **محرك MEGA أصلي:** تنزيل أصلي لملفات ومجلدات MEGA مع دعم الاستئناف — دون الحاجة لتبويب متصفح أو أدوات خارجية.
- **الخصوصية (بلا تتبع):** يخلو Radium تماماً من التتبع والتحليلات والحسابات. ولا يتصل إلا بالمضيفين الذين تنزّل منهم، ومحلّل DNS الذي تختاره، وخوادم التحديث أو الأدوات عند طلبك.
- **ملاحظة خارطة الطريق:** تمرير SponsorBlock ونافذة لاقط الروابط ومنتقي السمات واقتران LAN وواجهة Debrid وربط قائمة المعاينة (`IDM_CTX_PREVIEW_DOWNLOAD` ← `DownloadController::GetPreviewUrl`) موصولة في الشيفرة. أما السباق المُحوط (السياسة مختبرة ومعطلة إنتاجياً) وواجهة القواعد الكاملة لكل موقع وتوزيع `GalleryDownloader` فتبقى ضمن العناصر المخطط لها أو الجزئية في [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md). ولا يدعم البرنامج TeraBox.

<br>

<a id="light-and-dark-themes"></a>
## السمتان الفاتحة والداكنة

صُمّم Radium خصيصاً لنظامي Windows 10 / 11 بدعم أصيل من الدرجة الأولى لكلتا السمتين الفاتحة والداكنة. سواء كنت تعمل في إضاءة نهارية ساطعة أو بيئة عمل خافتة، تتكيّف الواجهة بأكملها — من الجداول ومؤشرات التقدم إلى نوافذ الإعدادات — بسلاسة تامة.

<p align="center">
  <img src="../../docs/images/readme/radium-main-window-light.png" alt="النافذة الرئيسية لبرنامج Radium Download Manager بالوضع الفاتح بمظهر Win32 أصلي نظيف" width="100%">
  <br>
  <sub><b>واجهة الوضع الفاتح:</b> مظهر نقي ملائم للنهار بتباين متكيف وعناصر مستديرة وتبديل فوري للسمات.</sub>
</p>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>☀️ الوضع الفاتح</h3>
      <ul>
        <li><b>الجماليات:</b> خلفية بيضاء عصرية عالية التباين (<code>#FFFFFF</code>) مع أسطح محايدة فاتحة (<code>#F5F7F9</code>) وفواصل ناعمة (<code>#E1E8ED</code>).</li>
        <li><b>اللون التمييزي:</b> أزرق سماوي متزن (<code>#168BCB</code>) لحالات التحديد والتركيز وأشرطة التقدم النشطة.</li>
        <li><b>الخطوط والوضوح:</b> نص فحمي داكن (<code>#202124</code>) وبيانات ثانوية رمادية (<code>#656B73</code>) تحقق معايير وضوح WCAG AAA.</li>
        <li><b>تكامل سمات Windows الأصلية:</b> انسجام كامل مع عناصر سمة <code>Explorer</code> ولمسات زجاجية شفافة خفيفة.</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <h3>🌙 الوضع الداكن</h3>
      <ul>
        <li><b>الجماليات:</b> خلفية أردوازية عميقة (<code>#0F172A</code> / <code>#161618</code>) مع أسطح كحلية مرتفعة (<code>#1E293B</code> / <code>#28282E</code>).</li>
        <li><b>اللون التمييزي:</b> أحمر مرجاني مميز (<code>#FF4757</code>) يحفظ هوية Radium الكلاسيكية إلى جانب شارات البث البنفسجية (<code>#8B5CF6</code>).</li>
        <li><b>الخطوط والوضوح:</b> نص أبيض مريح (<code>#F8FAFC</code>) مع تسميات ثانوية هادئة (<code>#94A3B8</code>) لقراءة ليلية مريحة.</li>
        <li><b>تكامل سمات Windows الأصلية:</b> تطبيق كامل لنمط <code>DarkMode_Explorer</code> مع إطارات نوافذ داكنة وإضاءة حواف لطيفة.</li>
      </ul>
    </td>
  </tr>
</table>

### التبديل الديناميكي للسمات و10 قوالب WCAG-AA والتزامن مع النظام
- **10 قوالب مدمجة منتقاة:** `Radium Dark` و`Radium Light` و`Classic Win32` و`High Contrast` و`Metro Blue` و`Fluent Slate` و`Emerald` و`Aero Glass` و`Nord` و`Solarized Dark` — جميعها مُتحقَّق من اجتيازها لتباين النص **WCAG AA (`>= 4.5:1`)** أمام خلفيات النوافذ والأسطح (`src/ui/design/theme_presets.hpp`).
- **التزامن مع النظام (`system`):** يراقب تلقائياً سمة تطبيقات Windows (`AppsUseLightTheme` في سجل التخصيص). تغيير سمة Windows ينعكس فوراً في Radium دون إعادة تشغيل.
- **التثبيت الصريح والحفظ:** ثبّت أي سمة دائماً عبر شريط الأدوات أو الإعدادات؛ تُحفظ الخيارات فوراً وتبقى بعد إعادة التشغيل.

<br>

<a id="multilingual-interface"></a>
## واجهة متعددة اللغات

بُني Radium من الأساس لجمهور عالمي. التدويل مدمج أصلياً في تطبيق سطح المكتب Win32 باستخدام فهارس لغات ISO قياسية وموارد ترجمة محلية لا تعتمد على الإنترنت.

> [!NOTE]
> **ترجمات ملف README مقابل لغات واجهة التطبيق:**
> للحفاظ على نظافة المستودع وسهولة صيانته، تتوفر وثائق GitHub الكاملة بـ **12 لغة رئيسية لملف README** (يمكن التبديل بينها من الشريط العلوي). أما **تطبيق سطح المكتب Radium** نفسه فيضم فهارس واجهة مدمجة لـ **24 لغة ونظام كتابة أصلياً**!

### أبرز قدرات التعدد اللغوي
- **اختيار فوري من الإعدادات:** بدّل لغة التطبيق فوراً عبر **مركز الإعدادات** (تبويب `General`) أو خيار اللغة في الشريط الجانبي.
- **أنظمة الكتابة الأصلية:** تُعرض كل لغة بخطها الأصلي (مثل *日本語* و*한국어* و*العربية* و*Русский*) ليعثر كل مستخدم على لغته بسهولة.
- **تطبيق فوري وثبات الإعدادات:** تتحدث الواجهة ديناميكياً فور التغيير وتُحفظ التفضيلات عبر عمليات إعادة التشغيل.
- **اكتشاف تلقائي للغة النظام:** عند التشغيل الأول يستعلم Radium عن `GetUserDefaultLocaleName` لمطابقة لغة عرض Windows تلقائياً.
- **عمل كامل دون اتصال:** تُحمَّل النصوص مباشرة من ملفات JSON محلية (`translations/desktop.json`) مع الرجوع التلقائي للإنجليزية لأي مفتاح مفقود.
- **دقة الخطوط وUnicode:** مسار Unicode أصلي بلغة ISO C++20 يستخدم UTF-8 داخلياً و`std::wstring` عند حدود Win32، مع دعم التخطيط من اليمين إلى اليسار (RTL) المصمم للعربية (`ar-SA`) والفارسية (`fa-IR`).

<br>

<a id="performance-benchmarks"></a>
## اختبارات الأداء

> **متوسط 550.18 MiB/s ووسيط 574.62 لـ Radium مقابل متوسط 200.39 لـ IDM. فوز 10/10 في اختبار loopback، وتوقفات في 4/10 جولات؛ الانحراف المعياري لمعدل النقل 95.83 MiB/s (هدف `<50 MiB/s` لم يتحقق).**

قورن Radium (**المرشح 1**: Experiment D + حصد اكتمالات `WaitForMultipleObjects` خارج الترتيب) ببرنامج **Internet Download Manager (IDM)** عبر **10 جولات مزدوجة متناوبة** (`http://127.0.0.1:8080/test_2gb.bin`، ملف افتراضي بحجم **2 GiB / 2,147,483,648 بايت**، **8 اتصالات متزامنة**، وفترة تهدئة للقرص وDefender قبل كل جولة). نجح التحقق البايتي بنسبة **10/10** لكلا التطبيقين.

| المعيار | Radium (المتوسط / الوسيط) | IDM (المتوسط / الوسيط) | تشتت Radium (SD / IQR) | ملاحظة |
| :--- | ---: | ---: | ---: | :--- |
| **معدل النقل (MiB/s)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | الأدنى `349.34` · الأعلى `694.23` (هدف SD `<50` لم يتحقق) |
| **زمن الإكمال (فعلي، ث)** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | النقل + الدمج (متوسط 3.85 ث + 0.18 ث) |
| **زمن الدمج (ث)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | اعتماد ملف متناثر مفرد مقابل دمج الأجزاء |
| **ذروة RAM (MB)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | متوسط RAM: `38.03 MB` مقابل `40.42 MB` |
| **زمن المعالج الدقيق (CPU·s)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | `user + system` عبر `psutil.cpu_times()` |

<div dir="ltr">

```mermaid
xychart-beta
    title "Paired 10-Round Loopback Throughput (MiB/s, 8 Connections, 2 GiB Virtual File)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "Throughput (MiB/s)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

</div>

<sub><i>الأعمدة: Radium (المرشح 1) · الخط: IDM · تشير <code>*</code> إلى جولات Radium التي شهدت عينات عابرة <code>&lt;50 MiB/s</code> (R2: 2، R4: 3، R5: 9، R8: 1؛ إجمالي 15 عينة مقابل 42 في Experiment D، وتراجع الانحراف المعياري <code>163.91 → 95.83 MiB/s</code>). بلغ متوسط الجولات الخالية من التوقفات (n=6) نحو <code>611.22 MiB/s</code> بانحراف معياري <code>46.03 MiB/s</code>؛ بينما لا تزال عمليات الكتابة المباشرة عبر Win32 دون تخزين مؤقت على قرص NVMe SSD نفسه تُظهر انحرافاً معيارياً قدره <code>110.5 MiB/s</code> (<code>222.5–378.8 MiB/s</code>). إجمالي اتصالات HTTP المفتوحة (بحد أقصى 8 متزامنة): متوسط Radium <code>11.70</code> (<code>9–17</code>) مقابل متوسط IDM <code>13.00</code> (<code>10–17</code>).</i></sub>

> **منصة الاختبار والمنهجية**
> - **العتاد:** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **النظام:** Microsoft Windows 11 Pro Build 26300
> - **أداة الاختبار:** `benchmarks/bench_server.py` (`--mode raw`، ملف افتراضي 2 GiB، مخزن مؤقت معاد الاستخدام 1 MiB) · أخذ عينات `psutil` كل 250 ms · ترتيب متناوب (`Radium→IDM` في الجولات الفردية، `IDM→Radium` في الزوجية) · انتظار التهدئة حتى تهبط كتابة القرص إلى `< 5 MB/s` و`MsMpEng.exe < 15%`.

- **محاكاة WAN (مُتحقّق منها بوحدة اختبار):** الخيار `--rate-limit-mbps` في `bench_server.py` يُطبّق **لكل اتصال**. عند **200 Mbps إجمالاً** (`25 Mbps × 8 اتصالات = 23.84 MiB/s` مع كمون 40 ms)، سجّل المرشح 1 سرعة **23.87 MiB/s (100.1%)**.
- **حالة HTTPS العام:** نجح اختبار HTTP 206 من GitHub Releases (`62,954,096` بايت) (`rc=0`، `34.80 s`، `1.73 MB/s`، مسار خارجي متغير). ولا تزال اختبارات Hetzner وOVH والتنزيلات العامة المتزامنة عبر HTTPS والإيقاف/الاستئناف عبر HTTPS العام **غير مُتحقّق منها** بسبب أعطال المضيف/الشبكة في بيئة الاختبار.
- **النطاق:** تغطي هذه النتائج بيئة loopback المحلية المختبرة فقط، ولا تدّعي تفوقاً مطلقاً على IDM في كل الشبكات أو وسائط التخزين. راجع [`benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md) للاطلاع على **الجدول الكامل من 15 عموداً لكل جولة** وتحليل التوقفات، واستخدم [`benchmarks/bench_realworld.py`](../../benchmarks/bench_realworld.py) لتشغيل اختبارات HTTPS واقعية (**8 مقابل 128 اتصالاً**).

<br>

<a id="high-performance-download-engine"></a>
## محرك التنزيل عالي الأداء

ينفّذ Radium محرك تنزيل HTTP/HTTPS مجزّأ ومتزامناً داخل العملية نفسها مستلهماً من [Brisk](https://github.com/BrisklyDev/brisk)، ومُعزّزاً بسياسة تقسيم تكيّفية ذات تباطؤ (hysteresis).

<div dir="ltr">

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

</div>

1. **الفحص المسبق:** يرسل طلب نطاق بايتات للتحقق من دعم النطاقات، ومعرفة حجم المحتوى، واستخراج اسم الملف المقترح من الخادم.
2. **التشغيل الأولي:** يفتح اتصالاً أولياً؛ وإذا دعم الخادم نطاقات البايتات، تتوسع عوامل المقاطع تلقائياً حتى الحد المضبوط (**الافتراضي 8، ويصل حتى 128**).
3. **سرقة العمل التكيّفية وتجزئة الذيل الدقيقة:** عند إنهاء أي عامل لنطاقه، يشطر أكبر كتلة متبقية باستخدام **حد أدنى لتجزئة الذيل يبلغ `16 KiB`** و**نافذة طلب قصوى تكيّفية `64 MiB`** للقضاء على المقاطع المتأخرة في نهاية التنزيل.
4. **ميزانية الكتابة ذات المستويين و`STALL_GAPS` التكيّفي:** يحافظ `GlobalWriteBudget` على `32 MiB` مستقرة، ويتوسع ديناميكياً حتى `256 MiB` (بحد أقصى وفق الذاكرة المتاحة) أثناء توقفات `FlushFileBuffers` في NTFS عبر حارس نطاق RAII. يتابع كل مقطع `PauseForDiskWait` / `ResumeFromDiskWait` ويستعيد المقابس الميتة وفق `max(2000 ms, 4 × longest_gap_ms)` دون إنذارات كاذبة على الأقراص البطيئة.
5. **التراجع عند الرفض والتسليم المحمول `.radpart.json`:** تُلغى استجابات النطاقات الفرعية غير الصالحة (`200 OK` / `416`) بنظافة ودون تلف. ويمكن استئناف النطاقات المكتملة عبر مجلدات أو أجهزة أخرى باستخدام ملف `<file>.part.radpart.json`.
6. **الاعتماد الذري:** تُكتب المقاطع في ملف `*.part` معزول بتخزين NTFS متناثر (`FSCTL_SET_SPARSE`). وعند اكتمال جميع المقاطع بنسبة 100%، يُعاد تسمية الملف ذرياً إلى مساره النهائي.

راجع [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) و[`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) لحالة التنفيذ والتحقق الحالية.

<br>

<a id="bittorrent-downloads"></a>
## تنزيلات BitTorrent

يضم Radium محرك **libtorrent-rasterbar (`2.1.3`)** مخصصاً ومُحصّناً لملفات `.torrent` المحلية وروابط magnet:

- **حزمة بروتوكولات حديثة متكاملة:** جلب بيانات magnet الوصفية (BEP 9)، وتورنت BEP 52 v2/هجين (`btmh`)، ونقل uTP، وتشفير البروتوكول MSE/PE (`prefer_rc4=false`)، وPEX وLSD وتوجيه منافذ UPnP/NAT-PMP وIPv6.
- **الأمان وتحصين المحرك:** يفرض `validate_https_trackers`، والحماية المدمجة `ssrf_mitigation` في libtorrent 2.x، واتصالاً واحداً لكل IP (`allow_multiple_connections_per_ip=false`)، و`close_redundant_connections`، و`strict_end_game_mode`، و`no_atime_storage` لتقليل عبء البيانات الوصفية على NTFS.
- **تسريع السرب وضوابطه:** دعم HTTP WebSeeds (BEP 19 عبر `AddWebSeedsToTask`)، وتطبيع المتتبعات وإزالة تكرارها (`http`/`https`/`udp`)، وحدود نسبة المشاركة ومدة البذر لكل تورنت (`SeedPolicy`)، وقائمة حظر IP (PeerGuardian P2P / CIDR) بكفاءة O(log N).
- **شجرة الملفات الانتقائية والبث:** نافذة تفاعلية تعرض البنية الكاملة للتنزيل الانتقائي، ووضع المعاينة المتسلسل، وإنشاء ملفات التورنت، ومجلدات المراقبة.
- **واجهة ويب مدمجة وواجهات برمجية:** واجهة ويب داكنة بلا اعتماديات ومحمية من XSS على المنفذ `8463` مع مصادقة برمز الاقتران، وتشخيص فوري للسرب (`/api/torrents/swarm`)، وتبديل الوضع المتسلسل (`/api/torrents/sequential`)، وحالة IPFilter (`/api/torrents/ipfilter/status`)، وتصفية خلاصات RSS (`/api/torrents/rss/filter`).
- **ملف تنفيذي خفيف ومُحصّن:** مُترجَم بدعم ASLR وHighEntropyVA وDEP وControl Flow Guard المفروض من النظام (`/guard:cf`) و**مكدس الظل العتادي Intel CET (`/CETCOMPAT`)** داخل ملف Win32 أصلي بحجم **16.54 MB** (صفر تصديرات PE ودون ملف PDB).
- **الاسترداد بعد الأعطال:** تُحفظ بيانات الاستئناف السريع وحالة DHT الدائمة وخرائط القطع المُتحقّق منها بانتظام لضمان استئناف فوري بعد إعادة التشغيل.

راجع [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) و[`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md).

<br>

<a id="adaptive-stream-pipeline"></a>
## مسار البث التكيّفي

للوسائط المستضافة عبر HLS وDASH وYouTube ومعارض الصور، يجمع Radium بين **عامل بث أصلي بلغة C++20 (متوافق مع `N_m3u8DL-RE`)** والتشغيل المُراقَب لأدوات `yt-dlp` و`FFmpeg` و`gallery-dl`:

- **محرك HLS/DASH أصلي بـ C++20:** يدعم `#EXT-X-BYTERANGE` (الإزاحة التراكمية)، و`#EXT-X-DISCONTINUITY`، و`#EXT-X-MAP` لكل مقطع، و**استئناف هوية النسخة `VodProof`** (يحذف معاملات التوقيع المؤقتة لاستئناف الروابط الموقّعة المتجددة بأمان)، ومؤشر HLS مباشر مقيد بـ `[1s, 10s]`، و`--skip-unavailable`، وفك تشفير `BCrypt` AES-128-CBC بنمط fail-closed.
- **مرونة YouTube والترتيب الذكي:** يكتشف تلقائياً `Deno > Node > Bun > QuickJS`، ويفعّل `--remote-components ejs:github`، ويربط مزودي PO-token المحليين `bgutil`، ويطبّق صلاحية `expire=` الفعلية (بهامش 60 ثانية)، ويرتّب الصيغ حسب HDR/DV ولغة الصوت/المسار الأصلي وتوافق الحاوية (تراجع `MP4 → MKV`) مع حواجز أمان `plain_id`.
- **وكيل المعاينة وتقطيع المقاطع:** خادم loopback موثّق بالرمز `StreamPrefetchHttpServer` مع **قراءة متابعة لملف `.part` على القرص** و**ذاكرة تخزين مؤقت LRU بسعة 32 MiB** وإعادة كتابة فورية لقوائم التشغيل عبر `RewriteM3u8PlaylistUris()` — بالإضافة إلى مقص نطاقات بايت ISOBMFF `sidx` v0/v1 لتنزيلات fMP4 المقصوصة.
- **المعالجة اللاحقة والأدوات المُدارة:** فصول تلقائية وبيانات وصفية للحاوية وصور مصغّرة وتحويل للصوت فقط (`mp3`/`m4a`/`opus`/`flac`/`wav`)، ودمج فصول **SponsorBlock** `FFMETADATA1` بخوارزمية خط المسح مع SHA-256 مجهول الهوية (محمي من الحقن)، والتحقق من الأدوات بـ `BCrypt` SHA-256 مع استبدال ذري `.old-N` للملفات التنفيذية المقفلة على Windows.
- **عزل Job Objects ومنع تسرب بيانات الاعتماد:** تعمل العوامل الخارجية داخل Windows Job Objects (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) مع ملفات اعتماد مؤقتة محمية بـ ACL تُحذف فور الخروج.
- **معارض الصور:** محوّل `gallery-dl` مُراقَب بقائمة سماح صارمة لـ `http`/`https` وفاصل `--` لمنع حقن الخيارات.

راجع [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) و[`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) للاطلاع على النطاق الحالي لمسار البث.

البث المحمي بـ DRM غير مدعوم؛ يرفض Radium إشارات DRM المعروفة بدلاً من محاولة فك تشفيرها.

<br>

<a id="browser-integration"></a>
## التكامل مع المتصفح

يأتي Radium بإضافة Manifest V3 نظيفة وخفيفة متوافقة مع Google Chrome وBrave وMicrosoft Edge وMozilla Firefox.

<div dir="ltr">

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

</div>

- **مهلة الالتقاط الآمنة ومعالجة عدم يقين التسليم:** يعلّق `onDeterminingFilename` في Chromium بمهلة RPC صريحة (`deadline`) كي لا يفتح التطبيق نافذة متأخرة أبداً. ويميّز بين `deliveryNotSent` (إعادة محاولة أو تراجع آمن) و`deliveryUncertain` (لا يكرر التنزيل إطلاقاً) مع تراجع لمدة 5 ثوانٍ عند غياب المضيف.
- **انضباط ملفات تعريف الارتباط والخصوصية:** يقيّد ملفات CHIPS وفق `partitionKey.topLevelSite`، ويمرر علامات `storeId`/`incognito`، ويفرض `SameSite=Strict` وحماية قفل الحساب في الفحوص الاستباقية، ويجمع ترويسات `Set-Cookie`، ويحافظ على `content-type` مع تحقق صارم من UTF-8 لطلبات POST (ويتجاوز `multipart/*`).
- **اكتشاف وسائط عميق وسحب جماعي:** خطافات سياق `MAIN` مع التقاط متن القوائم وفق `Content-Type` (`mpegurl`/`dash+xml`)، و`AttributionLedger` (ملكية `lockedByMse`)، وطلبات RPC داخل الصفحة `video.lookup`/`video.poll` لسلم الجودات (آمن في الوضع الخاص)، ودالة `extractAllPageImages()` (تجوب `<img>` و`srcset` وshadow DOM المفتوحة).
- **انعدام التعرض على localhost:** يتم الاتصال حصرياً عبر Native Messaging الموصول بأنبوب Windows مسمّى خاص بالمستخدم ومحمي بـ ACL (`\\.\pipe\Radium_IPC_<UserSID>`).
- **مرونة إعادة تشغيل Service Worker:** ينتظر استعادة `chrome.storage.session` قبل اعتراض التنزيلات وينظّف السجلات المكتملة عبر `chrome.downloads.onChanged`.

راجع [`docs/BROWSER_CAPTURE_PARITY.md`](../BROWSER_CAPTURE_PARITY.md) و[`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).

<br>

<a id="under-the-hood"></a>
## البنية الداخلية

<div dir="ltr">

```mermaid
flowchart TD
    Ext["Browser Extension<br><i>(Manifest V3)</i>"] -->|stdio| NMH["Native Messaging Host<br><code>radium-nmh.exe</code>"]
    NMH -->|Named Pipe<br><code>Radium_IPC_&lt;SID&gt;</code>| IPC["IPC Server<br><i>(JSON-RPC 2.0)</i>"]

    CLI["Command-Line Interface<br>selected executable modes"] --> Ctrl
    IPC --> Ctrl["Download Controller<br><i>(Core Orchestrator)</i>"]

    Ctrl <--> DB[("SQLite 3 Store<br><i>WAL Mode</i>")]
    Ctrl <--> UI["Desktop View<br><i>(Win32 / GDI)</i>"]
    Ctrl --> Engine["HTTP Segment Engine<br><i>(WinHTTP, concurrent ranges)</i>"]
    Ctrl --> Torrent["libtorrent-rasterbar<br><i>(BEP 52 v2, DHT, PEX, uTP)</i>"]
    Ctrl --> WorkerMgr["Stream Worker Manager<br><i>(Windows Job Object)</i>"]
    Torrent --> Disk

    WorkerMgr --> N_M3U8["N_m3u8DL-RE<br><i>Stream Probing</i>"]
    WorkerMgr --> FFMPEG["FFmpeg<br><i>Muxing & Verification</i>"]

    Engine --> Disk[("Local Storage<br><i>Atomic Commit</i>")]
    WorkerMgr --> Disk
```

</div>

### المبادئ المعمارية الأساسية
- **كفاءة أصلية:** يُبنى باستخدام MSVC 19.38+ (`/std:c++20` و`/permissive-` و`/W4` و`/WX`). مع دعم كامل لـ Unicode عبر `std::wstring` عند حدود Win32 وUTF-8 داخلياً.
- **عزل العمليات:** يعمل البث الشبكي ودمج FFmpeg في عمليات مستقلة داخل Windows Job Objects؛ ولن يؤدي تعطل مفكك بث إلى إسقاط التطبيق أو إتلاف التنزيلات القائمة.
- **حالة موثوقة بلا تعارض:** تُسجَّل نسب الإنجاز وإزاحات البايتات وتقسيمات المقاطع لحظياً في SQLite. وفي حال انقطاع الكهرباء، يستعيد Radium خرائط المقاطع عند إعادة التشغيل.
- **نسخة وحيدة عبر Win32 IPC:** تشغيل `radium.exe` أثناء وجود نسخة نشطة يعيد تلقائياً إظهار النافذة الحالية وإحضارها للمقدمة.

راجع [`docs/ARCHITECTURE_BOUNDARIES.md`](../ARCHITECTURE_BOUNDARIES.md) و[`docs/REPO_TRUTH.md`](../REPO_TRUTH.md).

<br>

## البناء من الشيفرة المصدرية

لبناء Radium من المصدر، ستحتاج إلى **Windows 10 / 11** و**Visual Studio 2022** (حزمة تطوير سطح المكتب بـ C++) و**CMake 3.25 أو أحدث**:

<div dir="ltr">

```powershell
git clone --recursive https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
# يتطلب تعيين VCPKG_ROOT إلى مسار تثبيت vcpkg (الاعتماديات في vcpkg.json: libtorrent, curl[http2,ssl])
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

</div>

تُحفظ الملفات التنفيذية الناتجة في `build/radium-x64/Release/`. راجع [`CMakePresets.json`](../../CMakePresets.json) و[`docs/REPO_TRUTH.md`](../REPO_TRUTH.md#2-build-systems-inventory).

<br>

<a id="testing-and-verification"></a>
## الاختبارات والتحقق

يستند Radium إلى حزم اختبار مؤتمتة بلغة C++20 (وحدة، نواة، اختبارات عدائية، وتعمية fuzz) واختبارات JS لإضافة المتصفح:

| الحزمة | النتيجة المُتحقّق منها |
| :--- | :--- |
| `radium_unit_tests.exe` (بما فيها الاختبارات العدائية والتكافؤ وحزم المرحلة 0/1 #97–#103) | **103 / 103 حزم PASSED** |
| `radium_core_tests.exe` (المجدول، SQLite WAL، أداء التخطيط، التسليم الاستباقي) | **32 / 32 حزمة PASSED** |
| `node tests/test_extension_detection.js` | **20 / 20 حزمة (29 / 29 حالة حدية) PASSED** |
| أهداف libFuzzer (`.github/workflows/fuzz.yml`) | **14 هدفاً** |
| `scripts/check_wiring.py` بوابة الشيفرة الميتة ونقاط الاستدعاء (في CI) | **فحص 189 ملفاً (حاجز في CI؛ 0 استثناءات)** |
| `scripts/check_translations.py` بوابة تطابق الترجمات (في CI) | **24 لغة × 40 مفتاحاً (0 نقص، 0 زيادة، 0 تعارض متغيرات)** |
| `scripts/check_docs_claims.py` بوابة تحقق الوثائق (في CI) | **مُتحقّق منها مقابل `docs/REPO_TRUTH.md` و`benchmarks/RESULTS.md`** |

<div dir="ltr">

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

</div>

يتضمن المستودع اختبارات انحدار C++ وإضافة المتصفح والتكامل. راجع وثائق التدقيق والتحقق:
- [تدقيق حقائق المستودع (REPO_TRUTH.md)](../REPO_TRUTH.md)
- [سجل النطاق (SCOPE_LEDGER.md)](../SCOPE_LEDGER.md)
- [فهرس الوثائق (INDEX.md)](../INDEX.md)
- [سير عمل إصدار Windows](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## توافق خوادم HTTP

يستخدم Radium التنزيل المجزّأ فقط بعد أن يؤكد الخادم إرجاع استجابات نطاق صالحة `206 Partial Content`. وعند عدم توفر دعم النطاقات يكتفي باتصال واحد. وإذا أعاد طلب نطاق لاحق `200 OK` أو بيانات نطاق غير صالحة، يرفض Radium الاستجابة قبل كتابتها ويعيد الجزء غير المبدوء للاستمرار الآمن. يعتمد الاستئناف على التقدم المحفوظ ومُتحقّقات الخادم إن توفرت؛ وقد تتطلب الموارد المتغيرة إعادة البدء. يعتمد الدعم على الخادم والمورد.

## انضم إلى النسخة التجريبية (Beta)

يصدر Radium بـ **صفر تتبع** — لذلك نعتمد على ملاحظات مختبري النسخة التجريبية في الواقع العملي لتحصين الحالات الحدية عبر مختلف مزودي الإنترنت وشبكات CDN والمتصفحات.

- **النقاش ومشاركة الاختبارات:** [GitHub Discussions](https://github.com/alve33/Radium-Download-Manager/discussions)
- **الإبلاغ عن خطأ مع ملفات التشخيص:** داخل Radium افتح **Help → Report Bug with Diagnostics** لإنشاء ملف `.zip` تشخيصي منقّح (آخر 5,000 سطر سجل، و`host_policy.db` مُطهّر، ومواصفات النظام) وفتح [نموذج بلاغ خطأ](https://github.com/alve33/Radium-Download-Manager/issues/new?template=bug_report.yml) مُعبّأ مسبقاً.

### ما نحتاج لاختباره حالياً
1. شغّل اختبار HTTPS الواقعي (TLS 1.3) للمقارنة بين **8 و128 اتصالاً** على اتصالك:
   <div dir="ltr">

   ```powershell
   python benchmarks/bench_realworld.py --rounds 3 --connections 8 128 --md-out realworld_report.md
   ```

   </div>
2. أبلغ عن انقسامات الذيل المتأخرة في `tail_policy`، أو الاستعادات الخاطئة لـ `STALL_GAPS`، أو تراجعات حد الاتصالات المرتبطة بمضيف معيّن، مع ذكر اسم CDN/المضيف وإرفاق حزمة التشخيص.

<br>

## المساهمة

نرحّب ببلاغات الأخطاء وطلبات السحب المركّزة. يرجى قراءة [CONTRIBUTING.md](../../CONTRIBUTING.md) واتباع إرشادات المستودع في [AGENTS.md](../../AGENTS.md).

<br>

<a id="license-and-credits"></a>
## الترخيص والحقوق

برنامج Radium Download Manager هو برمجية مفتوحة المصدر مرخّصة بموجب **رخصة Apache، الإصدار 2.0** ([Apache-2.0](../../LICENSE)).

### المكونات الخارجية
يستخدم Radium كلاً من [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE) (MIT)، و[FFmpeg](https://ffmpeg.org/) (LGPL)، و[Microsoft WIL](https://github.com/microsoft/wil) (MIT)، و[SQLite](https://www.sqlite.org/) (الملكية العامة)، و[nlohmann/json](https://github.com/nlohmann/json) (MIT). راجع [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) و[`NOTICE`](../../NOTICE).

<br>

<p align="center">
  <sub>Radium Download Manager · مدير تنزيلات مفتوح المصدر أصلي وعالي الأداء لنظام Windows.</sub><br>
  <sub>مبني بلغة C++20 وWin32. مرخّص تحت Apache-2.0.</sub>
</p>

</div>
