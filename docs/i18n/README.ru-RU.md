<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Официальный логотип Radium Download Manager" width="128" height="128">
</p>

<p align="center">
  <picture>
    <img alt="Radium Download Manager" src="https://img.shields.io/badge/RADIUM-DOWNLOAD%20MANAGER-e03131?style=for-the-badge&logo=windows11&logoColor=white" height="42">
  </picture>
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <b>Русский</b> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Нативный менеджер загрузок на C++20 для Windows 10 / 11, созданный, чтобы превзойти устаревшие и громоздкие аналоги.</b><br>
  Адаптивный HTTP/HTTPS-движок до 128 соединений · BitTorrent v1/v2 на базе libtorrent · Нативный видеоконвейер HLS/DASH и YouTube · Перехват из браузера через MV3 без портов localhost · Встроенные DoH, проверка Defender, передача по LAN, CLI и MCP-сервер.<br>
  Никакого раздутого Electron. <b>41.78 МБ</b> среднее пиковое ОЗУ / <b>574.62 МиБ/с</b> медианная скорость (10-раундовый loopback-бенчмарк в 8 потоков со сбросом на NTFS; SD <code>95.83 MiB/s</code>, цель <code>&lt;50 MiB/s</code> не достигнута; см. <a href="#performance-benchmarks">полную статистику</a>). <sub><i>Изолированный тест движка (128 соединений, без сброса на диск): пиковое ОЗУ 57.21 МБ, 387.59 МБ/с.</i></sub>
</p>

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Последний релиз" src="https://img.shields.io/github/v/release/alve33/Radium-Download-Manager?style=flat-square"></a>
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Скачать для Windows" src="https://img.shields.io/badge/Download-Windows%20x64%20(v2.2.2)-0078D4?style=flat-square&logo=windows11"></a>
  <img alt="Язык: C++20" src="https://img.shields.io/badge/Language-ISO%20C%2B%2B20-00599C?style=flat-square&logo=c%2B%2B">
  <img alt="Интерфейс: нативный Win32" src="https://img.shields.io/badge/UI-Native%20Win32-22c55e?style=flat-square">
  <img alt="Расширение: Manifest V3" src="https://img.shields.io/badge/Extension-Manifest%20V3-eab308?style=flat-square&logo=googlechrome">
  <img alt="Лицензия: Apache-2.0" src="https://img.shields.io/badge/License-Apache--2.0-blue.svg?style=flat-square">
  <a href="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml"><img alt="Сборка релиза для Windows" src="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#quick-overview"><b>Обзор</b></a> ·
  <a href="#downloads--installation"><b>Загрузки</b></a> ·
  <a href="#key-features"><b>Возможности</b></a> ·
  <a href="#light-and-dark-themes"><b>Темы</b></a> ·
  <a href="#multilingual-interface"><b>Языки</b></a> ·
  <a href="#performance-benchmarks"><b>Бенчмарки vs IDM</b></a> ·
  <a href="#high-performance-download-engine"><b>Движок загрузок</b></a> ·
  <a href="#bittorrent-downloads"><b>BitTorrent</b></a> ·
  <a href="#adaptive-stream-pipeline"><b>Потоковый конвейер</b></a> ·
  <a href="#browser-integration"><b>Перехват браузера</b></a> ·
  <a href="#under-the-hood"><b>Архитектура</b></a> ·
  <a href="#testing-and-verification"><b>Проверка</b></a> ·
  <a href="#license-and-credits"><b>Лицензия и благодарности</b></a>
</p>

<br>

<p align="center">
  <img src="../../docs/images/readme/radium-main-window.png" alt="Главное окно Radium Download Manager с активными сегментированными загрузками, скоростью передачи и фильтрами категорий" width="100%">
  <br>
  <sub>Главное окно Radium: тёмная тема Deep Charcoal, живые сегментированные индикаторы прогресса, телеметрия скорости и объёма, фильтры по категориям.</sub>
</p>

<br>

## Статус и охват функциональности

Все утверждения ниже напрямую соответствуют [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) и [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) (контролируется в CI скриптом `scripts/check_docs_claims.py`).

- **Реализованные функции ядра:** 128-поточный HTTP/HTTPS-движок (дорезка хвостов с порогом `16 KiB`, двухуровневый бюджет записи NTFS, переносимое возобновление `.radpart.json`), DoH (RFC 8484), проверка Windows Defender (`MpCmdRun.exe`), автономный CLI (`radium-cli.exe`), выборочная распаковка ZIP и поддержка внешних архиваторов, планировщик и двойной ограничитель скорости по алгоритму token bucket, 10 тем WCAG-AA и 24 офлайн-локали интерфейса.
- **Реализованный перехват из браузера:** расширение Chromium MV3 (Chrome, Brave, Edge), взаимодействующее через именованные каналы Windows с ACL (`radium-nmh.exe`, без портов localhost). *(Временное дополнение для Firefox подключено через `manifest.firefox.json` — см. [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).)*
- **Реализованные функции BitTorrent:** BitTorrent v1 и v2/гибрид (`btmh` / BEP 52) на `libtorrent-rasterbar` 2.1.3 с magnet-ссылками BEP 9, WebSeeds BEP 19, uTP, MSE/PE, PEX/LSD, лимитами рейтинга/времени раздачи и чёрным списком IP.
- **Реализованные потоковые функции:** нативный C++20-воркер HLS/DASH (`BYTERANGE`, `DISCONTINUITY`, возобновление `VodProof`, ограниченный live-курсор, расшифровка AES-128 в режиме fail-closed).
- **Дорожная карта (запланировано / ещё не выпущено):** хеджированные запросы (*hedged racing*; политика протестирована в `tail_policy.hpp`, в продакшене отключена), полноценный UI-редактор правил по сайтам (фильтрация заголовков в бэкенде реализована в `site_rule_engine.hpp`), продакшен-диспетчеризация `GalleryDownloader` и push-уведомления aria2 по WebSocket.
- **Сторонние подсистемы:** `libtorrent-rasterbar`, `yt-dlp`, `FFmpeg`, `gallery-dl` и `N_m3u8DL-RE` (см. [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) и [`NOTICE`](../../NOTICE)).
- **Не поддерживается:** обход/расшифровка DRM, TeraBox, телеметрия/облачные аккаунты и методы aria2 `addTorrent`/`addMetalink`/`shutdown`/`forceShutdown`/`changePosition`/`changeUri`.

> Дополнительные возможности — передача по LAN, MCP-сервер (`--mcp`), aria2 RPC, удалённый веб-интерфейс, Torrent WebUI, прокси/меню предпросмотра, движок MEGA, интеграции Debrid, сборщик ссылок и граббер сайтов — уже **подключены** в кодовой базе и проходят расширенную полевую проверку (см. [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md#2-wired-but-not-fully-proven)).

<br>

<a id="quick-overview"></a>
## Краткий обзор

Radium — лёгкий и быстрый менеджер загрузок для Windows 10 / 11, призванный заменить тяжёлые и перегруженные рекламой программы. Он объединяет высокоскоростную многопоточную загрузку файлов с перехватом видео из браузера в один клик и мультиплексированием потоков.

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ Нативная скорость</h3>
      Никакого Electron. Написан исключительно на C++20 с Win32 и Direct2D/GDI. Запускается за миллисекунды и стабильно держит низкое потребление памяти (41.97 МБ медианного пикового ОЗУ в 10-раундовом loopback-тесте на 8 потоков со сбросом на NTFS; 57.21 МБ в изолированном тесте движка на 128 потоков без сброса на диск). См. <a href="../../benchmarks/RESULTS.md">benchmarks/RESULTS.md</a>.
    </td>
    <td width="25%" valign="top">
      <h3>🔀 Адаптивный движок на 128 воркеров</h3>
      Масштабируется от 1 до 128 соединений с равномерным начальным разбиением, дорезкой хвостов от <code>16 KiB</code>, перехватом хвоста без дублирования байтов (<code>tail_policy.hpp</code>; политика <i>hedged racing</i> протестирована, но пока отключена в продакшене), фильтрацией чувствительных заголовков (<code>site_rule_engine.hpp</code>; полноценные правила по сайтам в UI запланированы), двухуровневым бюджетом записи (<code>32 MiB → 256 MiB</code> при сбросах NTFS), посегментной паузой <code>disk_wait</code>, адаптивным восстановлением зависших сокетов <code>STALL_GAPS</code>, кэшем DoH, постоянными лимитами <code>host_policy</code> в SQLite (переживают перезапуск с 7-дневным затуханием) и очищенным переносимым состоянием <code>.radpart.json</code>.
    </td>
    <td width="25%" valign="top">
      <h3>🌐 Защищённый перехват из браузера</h3>
      Расширение MV3 для Chrome, Brave, Edge и Firefox поверх именованных каналов Windows с ACL (без портов localhost). Поддерживает fail-open по таймауту перехвата, семантику неопределённой доставки, передачу CHIPS/инкогнито/POST, <code>AttributionLedger</code>, сбор <code>Set-Cookie</code>, <code>video.lookup/poll</code> и массовое сохранение изображений со страницы.
    </td>
    <td width="25%" valign="top">
      <h3>🎬 Профессиональное видео и BitTorrent</h3>
      Нативный C++20-воркер HLS/DASH (возобновление <code>VodProof</code>, <code>BYTERANGE</code>, <code>DISCONTINUITY</code>, ограниченный live-курсор, AES-128 fail-closed), обрезка клипов по диапазонам байтов <code>sidx</code>, SponsorBlock <code>FFMETADATA1</code>, ранжирование по HDR/языку, <code>gallery-dl</code>, прокси предпросмотра <code>.part</code> и <b>libtorrent-rasterbar</b> (BEP 52 v2, uTP, MSE/PE, WebSeeds, IP-блоклист).
    </td>
  </tr>
</table>

<br>

<a id="downloads--installation"></a>
## Загрузки и установка

Последний опубликованный релиз — **[v2.2.2](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2)**.

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-2.2.2.exe">
    <img alt="Скачать для Windows 10/11 (x64)" src="https://img.shields.io/badge/Download%20for%20Windows%2010%2F11%20(x64)-v2.2.2%20Standard%20Installer-0078D4?style=for-the-badge&logo=windows11&logoColor=white" height="46">
  </a>
</p>

<p align="center">
  <sub>Рекомендуемый установщик для Windows 10 / 11 x64 — включает Radium, потоковые инструменты (N_m3u8DL-RE и FFmpeg), Native Messaging Host и файлы расширения MV3.</sub>
</p>

<details>
<summary><b>Дополнительные и портативные сборки</b> (ARM64, Portable ZIP, Core, MSIX, контрольные суммы)</summary>

| Пакет | Архитектура | Формат | Описание |
| :--- | :---: | :---: | :--- |
| **Radium Portable Full** | x64 | [ZIP-архив](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Full.zip) | Портативная сборка с встроенными N_m3u8DL-RE и FFmpeg |
| **Radium Portable Core** | x64 | [ZIP-архив](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Core.zip) | Базовая портативная сборка; потоковые утилиты устанавливаются отдельно |
| **Radium Core Installer** | x64 | [Установщик (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-Core-2.2.2.exe) | Облегчённый установщик без потоковых бинарных файлов |
| **Radium Installer (ARM64)** | ARM64 | [Установщик (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-ARM64-2.2.2.exe) | Нативный установщик для Windows 10 / 11 на ARM |
| **Radium Portable Full (ARM64)** | ARM64 | [ZIP-архив](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-ARM64-Full.zip) | Портативная сборка с потоковыми утилитами ARM64 |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2) | Неподписанные пакеты MSIX для Store (требуется доверенный сертификат или Store) |
| **Browser Extension (Manual ZIP)** | Кросс-браузерный | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/radium-extension.zip) | Автономное расширение Manifest V3 для Chrome, Brave, Edge и Firefox |

Криптографические контрольные суммы всех опубликованных бинарных файлов доступны в [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/SHA256SUMS.txt).

</details>

> [!NOTE]
> ### 🧩 Регистрация расширения браузера
> Установщик Windows автоматически разворачивает файлы расширения MV3 в `%LOCALAPPDATA%\Radium\extension\`, регистрирует манифесты Native Messaging Host (`com.radium.nmh.json` и псевдонимы для Chrome, Edge, Brave и Firefox) и прописывает ключи реестра внешних расширений Chromium (`HKCU\Software\Google\Chrome\Extensions\<ID>` и аналоги для Edge/Brave).
>
> **Портативные сборки:** запустите `scripts\register-native-messaging.ps1` один раз из портативной папки для регистрации Native Messaging Host.
>
> *Примечание о политиках браузеров:* Современные версии Chrome и Edge в Windows ограничивают загрузку распакованных внешних расширений через реестр вне Chrome Web Store / Edge Add-ons или корпоративных политик. Если расширение не включилось автоматически после перезапуска, загрузите `%LOCALAPPDATA%\Radium\extension\` один раз через `chrome://extensions` → **Режим разработчика** → **Загрузить распакованное расширение** (для Firefox: `about:debugging#/runtime/this-firefox` → `manifest.firefox.json`).

<br>

<a id="key-features"></a>
## Ключевые возможности

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-new-download-dialog.png" alt="Диалог новой загрузки Radium с предварительной проверкой метаданных, определением категории и расчётом свободного места" width="100%">
      <br>
      <sub>Мгновенное окно добавления загрузки с предварительным зондированием, выбором каталога и контролем места на диске.</sub>
      <h3>Умный перехват и предварительное зондирование</h3>
      Независимо от того, пришла ли ссылка из расширения браузера, буфера обмена или введена вручную, Radium проверяет запрос до выделения канала.
      <br><br>
      <b>Возможности:</b>
      <ul>
        <li>Предварительный анализ заголовков (<code>HEAD</code>/<code>Range</code>) и декодирование имён файлов по RFC 5987 / 6266</li>
        <li>Подсчёт свободного места на диске в реальном времени и безопасное предварительное выделение пространства</li>
        <li>Динамический выбор качества потока (Лучшее, Только видео, Только аудио)</li>
        <li>Защита от выхода за пределы каталога (удаление <code>..</code> и альтернативных потоков NTFS <code>:</code>)</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-add-torrent-dialog.png" alt="Диалог добавления торрента Radium с выборочным деревом файлов, проверкой размера и опциями верификации частей" width="100%">
      <br>
      <sub>Нативный диалог добавления торрента с деревом выбора файлов, просмотром метаданных и оценкой объёма на диске.</sub>
      <h3>BitTorrent на libtorrent-rasterbar (v1 и v2/гибрид)</h3>
      Добавляйте `.torrent`-файлы или magnet-ссылки напрямую. Radium разбирает метаданные, показывает иерархию файлов и позволяет выборочно скачивать нужные файлы с полным современным управлением роем.
      <br><br>
      <b>Возможности:</b>
      <ul>
        <li>Magnet-метаданные BEP 9, торренты BEP 52 v2/гибрид, uTP, шифрование MSE/PE, PEX, LSD, UPnP/NAT-PMP и IPv6</li>
        <li>HTTP WebSeeds BEP 19 (<code>AddWebSeedsToTask</code>), нормализация трекеров и постоянный DHT / быстрое возобновление</li>
        <li>Индивидуальные лимиты рейтинга и времени раздачи, а также IP-блоклист PeerGuardian P2P / CIDR со сложностью O(log N)</li>
        <li>Интерактивное дерево файлов, последовательный режим предпросмотра, создание торрентов и отслеживаемые папки</li>
      </ul>
    </td>
  </tr>
  <tr>
    <td colspan="2" valign="top">
      <img src="../../docs/images/readme/radium-settings-dialog.png" alt="Центр настроек Radium с лимитами соединений, правилами каталогов по категориям, прокси и статусом интеграции с браузером" width="100%">
      <br>
      <sub>Центр настроек: число одновременных соединений, маршрутизация папок по категориям, прокси и статус IPC браузера.</sub>
      <h3>Гибкая настройка и глубокая интеграция с Windows</h3>
      Настраивайте каждый параметр загрузок: число соединений (1–128), глобальное ограничение скорости, папки по умолчанию для разных типов файлов, прокси (Прямое, Системное, Ручное, PAC), шифрованный DNS-over-HTTPS, списки паролей к архивам и правила перехвата браузера.
    </td>
  </tr>
</table>

### Усиление ключевых подсистем

- **Шифрованный DNS и сетевая приватность:** встроенный JSON-резолвер DNS-over-HTTPS по RFC 8484 (Cloudflare, Google, Quad9, пользовательский HTTPS) со строгой валидацией записей `A`/`AAAA`, защитой от переполнений и ограниченным TTL-кэшем на 512 записей.
- **Сборщик ссылок, облачные хостинги и Debrid:** пакетный сборщик URL из буфера обмена/HTML с группировкой по хостам и классификацией, прямой нормализатор обхода для крупных файлов Google Drive, Gofile, MediaFire, Rapidgator, нативный движок MEGA, Debrid (Real-Debrid, AllDebrid, Premiumize, TorBox, Mega-Debrid) и Click'n'Load 2.
- **Планировщик и ограничение скорости:** детерминированные локальные окна запуска/остановки, экспоненциальные повторы, сверка пропущенных офлайн-окон, действия по завершении очереди (`SLEEP`/`SHUTDOWN`) и двойной token-bucket ограничитель скорости для HTTP, FTP и BitTorrent.
- **Архивы и автоматизация после загрузки:** выборочный предпросмотр и распаковка ZIP, контролируемая распаковка через `7-Zip` / `NanaZip` / `PeaZip` внутри Windows Job Objects с подбором сохранённых паролей только через stdin (быстрый отказ, лимит 64 попытки), безопасное планирование распаковки на месте и удаление в Корзину Windows (`SHFileOperationW`).
- **Граббер сайтов:** ограниченный BFS-обходчик с лимитами глубины (1–5) и числа страниц, извлечением ссылок из HTML/CSS, пробросом базового URL при редиректах и строгой защитой от SSRF для приватных, loopback и multicast-адресов.
- **Антивирусная проверка и целостность:** проверка после загрузки через Windows Defender (`MpCmdRun.exe`) со строгим режимом отказа (`av_strict_mode`), SHA-256 верификация через `BCrypt` и 13 фаззинг-целей libFuzzer.
- **Удалённое управление, LAN-передача, CLI и ИИ (MCP):** аутентифицированный удалённый Web UI (`Bearer` / константное по времени `Radium-Sig`), локальная отправка **На устройство** (`POST /api/v1/handoff` + UDP-маяк обнаружения `RDM1`), aria2 JSON-RPC, stdio MCP-сервер для ИИ-ассистентов и автономный `radium-cli.exe` с флагами, совместимыми с IDM (`/d /p /f /n /a /s /q`).
- **Восстановление истёкших ссылок и зеркала:** если срок действия ссылки истёк, повторно перехватите её в браузере — Radium убедится, что это тот же файл, и продолжит исходную задачу. Дополнительные зеркала проверяются выборкой содержимого перед использованием.
- **Нативный движок MEGA:** прямая загрузка файлов и папок MEGA с докачкой — без вкладок браузера и сторонних утилит.
- **Приватность (без телеметрии):** в Radium нет телеметрии, аналитики и учётных записей. Программа обращается только к хостам ваших загрузок, выбранному DNS-резолверу и серверам обновлений/утилит по вашему запросу.
- **Примечание по дорожной карте:** проброс SponsorBlock, диалог сборщика ссылок, выбор пресетов тем, сопряжение по LAN, UX Debrid и подключение меню предпросмотра (`IDM_CTX_PREVIEW_DOWNLOAD` → `DownloadController::GetPreviewUrl`) уже подключены в коде. Хеджированные запросы (политика протестирована, в продакшене отключена), полноценные правила по сайтам в UI и диспетчеризация `GalleryDownloader` остаются запланированными/частичными в [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md). TeraBox не поддерживается.

<br>

<a id="light-and-dark-themes"></a>
## Светлая и тёмная темы

Radium создан специально для Windows 10 / 11 и одинаково качественно проработан в светлом и тёмном оформлении. И при ярком дневном свете, и в тёмном помещении весь интерфейс — от таблиц и индикаторов прогресса до окон настроек — выглядит чисто и гармонично.

<p align="center">
  <img src="../../docs/images/readme/radium-main-window-light.png" alt="Главное окно Radium Download Manager в светлой теме с аккуратным нативным оформлением Win32" width="100%">
  <br>
  <sub><b>Интерфейс светлой темы:</b> чёткое дневное оформление с адаптивным контрастом, скруглёнными элементами и мгновенным переключением тем.</sub>
</p>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>☀️ Светлая тема</h3>
      <ul>
        <li><b>Эстетика:</b> чистый высококонтрастный белый фон (<code>#FFFFFF</code>), светлые нейтральные поверхности (<code>#F5F7F9</code>) и мягкие разделители (<code>#E1E8ED</code>).</li>
        <li><b>Основной акцент:</b> сдержанный небесно-голубой (<code>#168BCB</code>) для выделений, фокуса и активных полос прогресса.</li>
        <li><b>Типографика:</b> глубокий угольный текст (<code>#202124</code>) и сланцевые подписи (<code>#656B73</code>), соответствующие стандарту читаемости WCAG AAA.</li>
        <li><b>Нативная темизация Windows:</b> органичная интеграция с элементами темы Windows <code>Explorer</code> и лёгкими полупрозрачными акцентами.</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <h3>🌙 Тёмная тема</h3>
      <ul>
        <li><b>Эстетика:</b> глубокий сланцевый фон (<code>#0F172A</code> / <code>#161618</code>) с приподнятыми тёмно-синими панелями (<code>#1E293B</code> / <code>#28282E</code>).</li>
        <li><b>Основной акцент:</b> фирменный кораллово-красный (<code>#FF4757</code>), сохраняющий классический стиль Radium, в сочетании с фиолетовыми бейджами потоков (<code>#8B5CF6</code>).</li>
        <li><b>Типографика:</b> чёткий светлый текст (<code>#F8FAFC</code>) и приглушённые вторичные метки (<code>#94A3B8</code>) для комфортной работы ночью.</li>
        <li><b>Нативная темизация Windows:</b> полная поддержка стиля <code>DarkMode_Explorer</code> с тёмными рамками окон и мягкой окантовкой.</li>
      </ul>
    </td>
  </tr>
</table>

### Динамическое переключение тем, 10 пресетов WCAG-AA и синхронизация с системой
- **10 встроенных пресетов:** `Radium Dark`, `Radium Light`, `Classic Win32`, `High Contrast`, `Metro Blue`, `Fluent Slate`, `Emerald`, `Aero Glass`, `Nord` и `Solarized Dark` — каждый проверен на соответствие контрастности текста **WCAG AA (`>= 4.5:1`)** как на фоне окна, так и на поверхностях (`src/ui/design/theme_presets.hpp`).
- **Синхронизация с системой (`system`):** автоматически отслеживает системную тему приложений Windows (`AppsUseLightTheme` в реестре персонализации). При смене темы Windows интерфейс Radium обновляется мгновенно без перезапуска.
- **Явный выбор и сохранение:** закрепляйте любую тему через панель инструментов или настройки — выбор применяется сразу и сохраняется после перезапуска.

<br>

<a id="multilingual-interface"></a>
## Многоязычный интерфейс

Radium изначально спроектирован для международной аудитории. Интернационализация встроена нативно в ядро Win32-приложения с использованием стандартных языковых каталогов ISO и автономных ресурсов перевода без обращения к сети.

> [!NOTE]
> **Переводы README и языки интерфейса приложения:**
> Чтобы репозиторий оставался аккуратным и удобным в сопровождении, полная документация на GitHub поддерживается на **12 основных языках README** (выбор доступен вверху страницы). Само же **настольное приложение Radium** содержит встроенные каталоги интерфейса для **24 родных языков и систем письменности**!

### Ключевые возможности локализации
- **Удобное переключение в настройках:** меняйте язык интерфейса мгновенно в **Центре настроек** (вкладка `General`) или через пункт выбора языка на боковой панели.
- **Оригинальные письменности:** все языки отображаются в их родной письменности (например, *日本語*, *한국어*, *العربية*, *Русский*), чтобы каждый сразу нашёл свой язык.
- **Мгновенное применение и сохранение:** интерфейс обновляется на лету, а выбранный язык сохраняется между запусками.
- **Автоопределение системной локали:** при первом запуске Radium вызывает `GetUserDefaultLocaleName` и автоматически подбирает язык отображения Windows.
- **Полная автономность:** строки интерфейса загружаются из локальных JSON-каталогов (`translations/desktop.json`) с резервным переходом на английский при отсутствии ключа.
- **Корректная работа с Unicode и письменностями:** нативный конвейер Unicode на ISO C++20 (UTF-8 внутри и `std::wstring` на границах Win32) с поддержкой направления справа налево (RTL) для арабского (`ar-SA`) и персидского (`fa-IR`).

<br>

<a id="performance-benchmarks"></a>
## Бенчмарки производительности

> **550.18 МиБ/с в среднем, 574.62 медиана против IDM с 200.39 в среднем. 10/10 побед в loopback, в 4/10 раундов зафиксированы просадки; SD скорости — 95.83 MiB/s (цель `<50 MiB/s` не достигнута).**

Сравнение Radium (**Candidate 1**: Experiment D + внеочередной сбор завершений через `WaitForMultipleObjects`) и **Internet Download Manager (IDM)** за **10 чередующихся парных раундов** (`http://127.0.0.1:8080/test_2gb.bin`, виртуальный файл **2 ГиБ / 2 147 483 648 байт**, **8 одновременных соединений**, пауза охлаждения диска и Defender перед каждым раундом). Побайтовая проверка прошла **10/10** у обоих приложений.

| Показатель | Radium (среднее / медиана) | IDM (среднее / медиана) | Разброс Radium (SD / IQR) | Примечание |
| :--- | ---: | ---: | ---: | :--- |
| **Пропускная способность (МиБ/с)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | Мин. `349.34` · макс. `694.23` (SD `<50` не достигнута) |
| **Время завершения (реальное, с)** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | Передача + склейка (3.85 с + 0.18 с среднее) |
| **Время склейки (с)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | Фиксация разреженного файла vs склейка частей |
| **Пиковое ОЗУ (МБ)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | Среднее ОЗУ: `38.03 MB` vs `40.42 MB` |
| **Точное время ЦП (CPU·с)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | `user + system` через `psutil.cpu_times()` |

```mermaid
xychart-beta
    title "Парный 10-раундовый loopback-бенчмарк (МиБ/с, 8 соединений, виртуальный файл 2 ГиБ)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "Скорость (МиБ/с)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

<sub><i>Столбцы: Radium (Candidate 1) · Линия: IDM · <code>*</code> отмечает раунды Radium с кратковременными замерами <code>&lt;50 MiB/s</code> (R2: 2, R4: 3, R5: 9, R8: 1; всего 15 замеров против 42 в Experiment D, SD <code>163.91 → 95.83 MiB/s</code>). Раунды без просадок (n=6) в среднем показали <code>611.22 MiB/s</code> при SD <code>46.03 MiB/s</code>; прямая небуферизованная запись Win32 на тот же NVMe SSD всё равно давала SD <code>110.5 MiB/s</code> (<code>222.5–378.8 MiB/s</code>). Всего открыто HTTP-соединений (макс. 8 одновременно): Radium <code>11.70</code> в среднем (<code>9–17</code>) против IDM <code>13.00</code> в среднем (<code>10–17</code>).</i></sub>

> **Тестовый стенд и методика**
> - **Оборудование:** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **ОС:** Microsoft Windows 11 Pro Build 26300
> - **Стенд:** `benchmarks/bench_server.py` (`--mode raw`, виртуальный файл 2 ГиБ, переиспользуемый буфер 1 МиБ) · опрос `psutil` каждые 250 мс · чередование порядка (нечётные `Radium→IDM`, чётные `IDM→Radium`) · ожидание снижения записи на диск `< 5 MB/s` и `MsMpEng.exe < 15%`.

- **Симуляция WAN (подтверждено модульным тестом):** флаг `--rate-limit-mbps` в `bench_server.py` действует **на соединение**. При **суммарных 200 Мбит/с** (`25 Mbps × 8 соединений = 23.84 MiB/s`, задержка 40 мс) Candidate 1 показал **23.87 MiB/s (100.1%)**.
- **Статус публичного HTTPS:** GitHub Releases HTTP 206 (`62,954,096` байт) — **пройден** (`rc=0`, `34.80 s`, `1.73 MB/s`, переменный внешний маршрут). Hetzner, OVH, одновременные публичные HTTPS-загрузки и пауза/возобновление по публичному HTTPS остаются **непроверенными** из-за сбоев хостов/сети в тестовой среде.
- **Границы применимости:** результаты относятся только к протестированной локальной конфигурации loopback и не заявляют абсолютного превосходства над IDM во всех сетях и на любых накопителях. Полную **15-столбцовую таблицу по раундам** и разбор просадок см. в [`benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md), а для реальных HTTPS-замеров (**8 против 128 соединений**) используйте [`benchmarks/bench_realworld.py`](../../benchmarks/bench_realworld.py).

<br>

<a id="high-performance-download-engine"></a>
## Высокопроизводительный движок загрузок

Radium реализует внутрипроцессный многопоточный сегментированный HTTP/HTTPS-движок, вдохновлённый [Brisk](https://github.com/BrisklyDev/brisk) и усиленный адаптивной политикой разбиения с гистерезисом.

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

1. **Предварительное зондирование:** отправляет запрос диапазона байтов для проверки поддержки Range, определения размера файла и извлечения имени файла, предложенного сервером.
2. **Начальное масштабирование:** открывает первое соединение. Если сервер поддерживает диапазоны байтов, добавляются воркеры сегментов вплоть до заданного лимита (**по умолчанию 8, можно расширить до 128**).
3. **Адаптивный work-stealing и тонкая дорезка хвостов:** завершив свой участок, воркер делит крупнейший оставшийся блок с **порогом дорезки `16 KiB`** и адаптивным **максимальным окном запроса `64 MiB`**, устраняя «отстающие» сегменты в конце загрузки.
4. **Двухуровневый бюджет записи и адаптивный `STALL_GAPS`:** `GlobalWriteBudget` стабильно удерживает `32 MiB` и динамически расширяется до `256 MiB` (в пределах свободного ОЗУ системы) на время пауз `FlushFileBuffers` в NTFS с помощью RAII-гарда. Каждый сегмент отслеживает `PauseForDiskWait` / `ResumeFromDiskWait` и восстанавливает мёртвые сокеты по формуле `max(2000 ms, 4 × longest_gap_ms)` без ложных срабатываний на медленных дисках.
5. **Откат при отказе и переносимый `.radpart.json`:** некорректные ответы на поддиапазоны (`200 OK` / `416`) откатываются чисто и без повреждения файла. Завершённые диапазоны сохраняются в манифесте `<file>.part.radpart.json`, что позволяет продолжить загрузку из другой папки или на другом ПК.
6. **Атомарная фиксация:** сегменты записываются в изолированный файл `*.part` с разреженным хранением NTFS (`FSCTL_SET_SPARSE`). По достижении 100% по всем сегментам файл атомарно переименовывается в итоговый.

Актуальный статус реализации и проверки см. в [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) и [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md).

<br>

<a id="bittorrent-downloads"></a>
## Загрузки BitTorrent

Radium оснащён выделенным и защищённым движком **libtorrent-rasterbar (`2.1.3`)** для локальных `.torrent`-файлов и magnet-ссылок:

- **Полный современный стек протоколов:** получение метаданных magnet BEP 9, торренты BEP 52 v2/гибрид (`btmh`), транспорт uTP, шифрование MSE/PE (`prefer_rc4=false`), PEX, LSD, проброс портов UPnP/NAT-PMP и IPv6.
- **Безопасность и харденинг движка:** включены `validate_https_trackers`, встроенная в libtorrent 2.x защита `ssrf_mitigation`, ограничение до одного соединения на IP (`allow_multiple_connections_per_ip=false`), `close_redundant_connections`, `strict_end_game_mode` и `no_atime_storage` для снижения нагрузки на метаданные NTFS.
- **Ускорение роя и контроль:** HTTP WebSeeds BEP 19 (`AddWebSeedsToTask`), нормализация и дедупликация трекеров (`http`/`https`/`udp`), лимиты рейтинга и времени раздачи на каждый торрент (`SeedPolicy`), а также IP-блоклист PeerGuardian P2P / CIDR со сложностью O(log N).
- **Выборочное дерево файлов и стриминг:** интерактивный диалог с полной структурой файлов для выборочной загрузки, последовательный режим предпросмотра, создание торрентов и отслеживаемые папки.
- **Встроенный WebUI и API торрентов:** независимый тёмный веб-интерфейс с защитой от XSS на порту `8463` с авторизацией по коду сопряжения, живой диагностикой роя (`/api/torrents/swarm`), переключением последовательного режима (`/api/torrents/sequential`), статусом IPFilter (`/api/torrents/ipfilter/status`) и фильтрацией RSS (`/api/torrents/rss/filter`).
- **Защищённый лёгкий бинарник:** собран с ASLR, HighEntropyVA, DEP, принудительным Control Flow Guard (`/guard:cf`) и **аппаратным теневым стеком Intel CET (`/CETCOMPAT`)** в нативном Win32-файле размером **16.54 МБ** (0 экспортов PE, без PDB).
- **Восстановление после сбоев:** данные fast-resume, состояние DHT и проверенные битовые карты частей надёжно сохраняются для мгновенного продолжения после перезапуска.

См. [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) и [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md).

<br>

<a id="adaptive-stream-pipeline"></a>
## Адаптивный потоковый конвейер

Для медиафайлов по HLS, DASH, YouTube и из фотогалерей Radium сочетает **нативный C++20-воркер потоков (совместимый с `N_m3u8DL-RE`)** с контролируемым запуском `yt-dlp`, `FFmpeg` и `gallery-dl`:

- **Нативный C++20-движок HLS/DASH:** поддерживает `#EXT-X-BYTERANGE` (накопительное смещение), `#EXT-X-DISCONTINUITY`, посегментный `#EXT-X-MAP`, **возобновление по идентификатору варианта `VodProof`** (отбрасывает временные параметры подписи, чтобы безопасно продолжать загрузку после ротации подписанных URL), ограниченный `[1s, 10s]` live-курсор HLS, `--skip-unavailable` и расшифровку `BCrypt` AES-128-CBC в режиме fail-closed.
- **Устойчивость к изменениям YouTube и умное ранжирование:** автопоиск `Deno > Node > Bun > QuickJS`, включение `--remote-components ejs:github`, подключение локальных провайдеров PO-токенов `bgutil`, соблюдение реального TTL `expire=` в URL (запас 60 с) и ранжирование форматов по HDR/DV, языку/оригинальной дорожке и совместимости контейнера (откат `MP4 → MKV`) с защитой `plain_id`.
- **Прокси предпросмотра и нарезка клипов:** loopback-сервер `StreamPrefetchHttpServer` с токен-аутентификацией, **дочитыванием `.part` с диска**, **LRU-кэшем чанков на 32 MiB** и живой перезаписью плейлистов `RewriteM3u8PlaylistUris()` — а также байтовый срезчик клипов ISOBMFF `sidx` v0/v1 для обрезанных fMP4-загрузок.
- **Постобработка и управляемые утилиты:** автоматические главы, метаданные контейнера, обложки, конвертация только в аудио (`mp3`/`m4a`/`opus`/`flac`/`wav`), k-анонимное SHA-256 слияние глав **SponsorBlock** `FFMETADATA1` методом заметающей прямой (с экранированием от инъекций), проверка утилит по `BCrypt` SHA-256 и атомарная замена заблокированных в Windows exe-файлов через `.old-N`.
- **Песочница Job Objects и отсутствие утечек учётных данных:** внешние воркеры запускаются внутри Windows Job Objects (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`), а временные файлы с учётными данными защищены ACL и удаляются при завершении.
- **Галереи изображений:** контролируемый адаптер `gallery-dl` со строгим белым списком `http`/`https` и разделителем `--` против инъекции флагов.

Подробности об охвате потокового конвейера см. в [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) и [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md).

Потоки с защитой DRM не поддерживаются: при обнаружении признаков DRM Radium отклоняет загрузку, не пытаясь выполнить расшифровку.

<br>

<a id="browser-integration"></a>
## Интеграция с браузером

В комплект Radium входит лёгкое расширение Manifest V3 для Google Chrome, Brave, Microsoft Edge и Mozilla Firefox.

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

- **Fail-open по дедлайну перехвата и семантика неопределённой доставки:** удерживает `onDeterminingFilename` в Chromium с явным RPC `deadline`, чтобы десктоп никогда не открывал запоздалый диалог. Различает `deliveryNotSent` (безопасный повтор/откат) и `deliveryUncertain` (исключает дублирование загрузки) с паузой 5 с при отсутствии хоста.
- **Дисциплина cookie и приватности:** изолирует cookie CHIPS по `partitionKey.topLevelSite`, передаёт флаги `storeId`/`incognito`, соблюдает `SameSite=Strict` и защиту от блокировки аккаунтов при спекулятивных пробах, собирает заголовки `Set-Cookie` и сохраняет `content-type` со строгой проверкой UTF-8 для POST (пропуская `multipart/*`).
- **Глубокое обнаружение медиа и массовый сбор:** хуки в контексте `MAIN` + захват тела манифестов по `Content-Type` (`mpegurl`/`dash+xml`), `AttributionLedger` (владение `lockedByMse`), внутристраничный RPC-запрос доступных качеств `video.lookup`/`video.poll` (безопасен для приватного режима) и `extractAllPageImages()` (обходит `<img>`, `srcset` и открытые shadow DOM).
- **Нулевая экспозиция на localhost:** обмен данными идёт исключительно через Native Messaging в персональный именованный канал Windows с ACL (`\\.\pipe\Radium_IPC_<UserSID>`).
- **Устойчивость к перезапускам Service Worker:** перед перехватом загрузок ожидается восстановление `chrome.storage.session`, а завершённые записи очищаются через `chrome.downloads.onChanged`.

См. [`docs/BROWSER_CAPTURE_PARITY.md`](../BROWSER_CAPTURE_PARITY.md) и [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).

<br>

<a id="under-the-hood"></a>
## Под капотом

```mermaid
flowchart TD
    Ext["Расширение браузера<br><i>(Manifest V3)</i>"] -->|stdio| NMH["Native Messaging Host<br><code>radium-nmh.exe</code>"]
    NMH -->|Named Pipe<br><code>Radium_IPC_&lt;SID&gt;</code>| IPC["IPC-сервер<br><i>(JSON-RPC 2.0)</i>"]

    CLI["Командная строка (CLI)<br>выбранные режимы запуска"] --> Ctrl
    IPC --> Ctrl["Download Controller<br><i>(Центральный оркестратор)</i>"]

    Ctrl <--> DB[("Хранилище SQLite 3<br><i>Режим WAL</i>")]
    Ctrl <--> UI["Интерфейс Windows<br><i>(Win32 / GDI)</i>"]
    Ctrl --> Engine["HTTP-движок сегментов<br><i>(WinHTTP, параллельные Range)</i>"]
    Ctrl --> Torrent["libtorrent-rasterbar<br><i>(BEP 52 v2, DHT, PEX, uTP)</i>"]
    Ctrl --> WorkerMgr["Менеджер потоковых воркеров<br><i>(Windows Job Object)</i>"]
    Torrent --> Disk

    WorkerMgr --> N_M3U8["N_m3u8DL-RE<br><i>Анализ потоков</i>"]
    WorkerMgr --> FFMPEG["FFmpeg<br><i>Муксинг и проверка</i>"]

    Engine --> Disk[("Локальное хранилище<br><i>Атомарная фиксация</i>")]
    WorkerMgr --> Disk
```

### Ключевые принципы архитектуры
- **Нативная эффективность:** сборка MSVC 19.38+ (`/std:c++20`, `/permissive-`, `/W4`, `/WX`). Сквозной Unicode: `std::wstring` на границах Win32 и UTF-8 внутри.
- **Изоляция процессов:** сетевой стриминг и мультиплексирование FFmpeg вынесены в отдельные процессы под Windows Job Objects. Падение декодера никогда не обрушит приложение и не повредит активные загрузки.
- **Достоверное состояние без рассинхронизации:** прогресс, байтовые смещения и активные сегменты фиксируются в SQLite в реальном времени. При отключении питания Radium восстанавливает карту сегментов при следующем запуске.
- **Единственный экземпляр через Win32 IPC:** повторный запуск `radium.exe` при работающей копии автоматически разворачивает существующее окно на передний план.

См. [`docs/ARCHITECTURE_BOUNDARIES.md`](../ARCHITECTURE_BOUNDARIES.md) и [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md).

<br>

## Сборка из исходного кода

Для сборки Radium из исходного кода потребуются **Windows 10 / 11**, **Visual Studio 2022** (рабочая нагрузка «Разработка классических приложений на C++») и **CMake 3.25 или выше**:

```powershell
git clone --recursive https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
# Требуется переменная VCPKG_ROOT, указывающая на установку vcpkg (зависимости в vcpkg.json: libtorrent, curl[http2,ssl])
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

Собранные бинарные файлы помещаются в `build/radium-x64/Release/`. См. [`CMakePresets.json`](../../CMakePresets.json) и [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md#2-build-systems-inventory).

<br>

<a id="testing-and-verification"></a>
## Тестирование и верификация

Radium покрыт автоматическими наборами C++20-тестов (модульных, базовых, состязательных, фаззинговых) и JS-тестов расширения браузера:

| Набор тестов | Подтверждённый результат |
| :--- | :--- |
| `radium_unit_tests.exe` (вкл. adversarial, паритет и наборы Phase 0/1 #97–#103) | **103 / 103 наборов PASSED** |
| `radium_core_tests.exe` (планировщик, SQLite WAL, производительность макета, спекулятивная передача) | **32 / 32 наборов PASSED** |
| `node tests/test_extension_detection.js` | **20 / 20 наборов (29 / 29 граничных сценариев) PASSED** |
| Цели libFuzzer (`.github/workflows/fuzz.yml`) | **14 целей** |
| `scripts/check_wiring.py` контроль мёртвого кода и точек вызова (в CI) | **Проверено 189 файлов (блокирующий в CI; 0 исключений)** |
| `scripts/check_translations.py` контроль паритета переводов (в CI) | **24 локали × 40 ключей (0 пропусков, 0 лишних, 0 ошибок плейсхолдеров)** |
| `scripts/check_docs_claims.py` контроль утверждений в документации (в CI) | **Сверено с `docs/REPO_TRUTH.md` и `benchmarks/RESULTS.md`** |

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

В репозитории доступны регрессионные, интеграционные тесты и тесты расширения браузера. См. документацию аудита и проверки:
- [Аудит фактического состояния репозитория (REPO_TRUTH.md)](../REPO_TRUTH.md)
- [Реестр охвата функциональности (SCOPE_LEDGER.md)](../SCOPE_LEDGER.md)
- [Указатель документации (INDEX.md)](../INDEX.md)
- [Рабочий процесс релиза для Windows](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## Совместимость с HTTP-серверами

Radium включает сегментированную загрузку только после того, как сервер подтвердит корректные ответы `206 Partial Content`. При отсутствии поддержки диапазонов используется одно соединение. Если последующий запрос диапазона возвращает `200 OK` или некорректные границы, Radium отклоняет ответ до записи на диск и возвращает неначатый участок для безопасного продолжения. Докачка использует сохранённый прогресс и удалённые валидаторы (если сервер их предоставляет); при изменении файла на сервере может потребоваться перезапуск. Поддержка зависит от конкретного сервера и ресурса.

## Присоединяйтесь к бета-тестированию

В Radium **нет телеметрии**, поэтому обратная связь от бета-тестеров в реальных условиях критически важна для отладки граничных случаев у разных провайдеров, CDN и браузеров.

- **Обсуждения и обмен бенчмарками:** [GitHub Discussions](https://github.com/alve33/Radium-Download-Manager/discussions)
- **Отчёт об ошибке с диагностикой:** в Radium откройте **Help → Report Bug with Diagnostics**, чтобы сформировать очищенный архив `.zip` (последние 5 000 строк логов, очищенная `host_policy.db` и характеристики системы) и открыть предзаполненный [отчёт об ошибке](https://github.com/alve33/Radium-Download-Manager/issues/new?template=bug_report.yml).

### Что нам особенно важно проверить сейчас
1. Запустите реальный HTTPS-бенчмарк (TLS 1.3), сравнивающий **8 и 128 соединений** на вашем канале:
   ```powershell
   python benchmarks/bench_realworld.py --rounds 3 --connections 8 128 --md-out realworld_report.md
   ```
2. Сообщайте о специфичных для хостов разбиениях отстающих хвостов `tail_policy`, ложных восстановлениях `STALL_GAPS` или регрессиях лимита соединений, указывая CDN/хост и прикладывая диагностический архив.

<br>

## Участие в разработке

Мы приветствуем отчёты об ошибках и сфокусированные pull request'ы. Пожалуйста, ознакомьтесь с [CONTRIBUTING.md](../../CONTRIBUTING.md) и следуйте правилам репозитория из [AGENTS.md](../../AGENTS.md).

<br>

<a id="license-and-credits"></a>
## Лицензия и благодарности

Radium Download Manager — свободное программное обеспечение с открытым исходным кодом под лицензией **Apache License, Version 2.0** ([Apache-2.0](../../LICENSE)).

### Сторонние компоненты
В Radium используются [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE) (MIT), [FFmpeg](https://ffmpeg.org/) (LGPL), [Microsoft WIL](https://github.com/microsoft/wil) (MIT), [SQLite](https://www.sqlite.org/) (Public Domain) и [nlohmann/json](https://github.com/nlohmann/json) (MIT). Подробности см. в [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) и [`NOTICE`](../../NOTICE).

<br>

<p align="center">
  <sub>Radium Download Manager · Высокопроизводительный нативный менеджер загрузок с открытым исходным кодом для Windows.</sub><br>
  <sub>Написан на C++20 и Win32. Лицензия Apache-2.0.</sub>
</p>
