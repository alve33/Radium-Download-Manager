<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Логотип Radium Download Manager" width="112" height="112">
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <b>Русский</b> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Нативный менеджер загрузок на C++20 для Windows 10 / 11</b><br>
  Адаптивный HTTP/HTTPS-движок до 128 соединений · BitTorrent на базе libtorrent v1/v2 · Конвейер HLS/DASH и YouTube · Перехват MV3 без localhost-портов · Встроенные DoH, сканирование Defender, передача по LAN, CLI и MCP-сервер.
</p>

## Ключевые возможности

- **Нативная скорость и лёгкость:** Без Electron. Чистый ISO C++20 / Win32, пиковое потребление ОЗУ около 18–22 МБ при многогигабайтных загрузках.
- **Адаптивный HTTP-движок (128 соединений):** Предварительное равномерное разделение, финальное дробление `16 KiB`, перехват хвоста без дублирования байтов (`tail_policy.hpp`), бюджетная политика гонки хвоста, движок правил сайтов (`site_rule_engine.hpp`), двухуровневый буфер записи (`32 MiB → 256 MiB`), пауза `disk_wait` по сегментам, восстановление `STALL_GAPS`, кэш DoH, схема SQLite v3 (`host_policy`) и атомарный перенос `.radpart.json`.
- **Защищённый перехват в браузере (MV3):** Chrome, Brave, Edge и Firefox через Windows Named Pipes с ACL (без открытых портов localhost), дедлайн fail-open, семантика неопределённости доставки, передача CHIPS / инкогнито / POST, `AttributionLedger`, сбор `Set-Cookie` и `video.lookup/poll`.
- **Видео, потоки и BitTorrent:** Нативный C++20 воркер HLS/DASH (`VodProof`, `BYTERANGE`, `DISCONTINUITY`, AES-128), нарезка `sidx`, SponsorBlock `FFMETADATA1`, ранжирование HDR/языка, `gallery-dl`, прокси предпросмотра `.part` (`DownloadController::GetPreviewUrl`) и **libtorrent-rasterbar** (BEP 52 v2, uTP, MSE/PE, WebSeeds, IP-блоклист).
- **Безопасность и автоматизация:** Сканирование Windows Defender (строгий режим), изоляция Job Objects, удалённое управление (`POST /api/v1/handoff` с усиленной проверкой токена), aria2 JSON-RPC, IDM-совместимый CLI (`/d /p /f /n /a /s /q`) и классификатор ссылок (`ClassifyUrlsForGrabber`).

## Тестирование и проверка

| Набор | Результат |
| :--- | :--- |
| `radium_unit_tests.exe` (вкл. наборы #97–#103) | **103 / 103 PASSED** |
| `radium_core_tests.exe` | **32 / 32 PASSED** |
| `node tests/test_extension_detection.js` | **19 / 19 (28 граничных сценариев) PASSED** |
| Цели libFuzzer (`.github/workflows/fuzz.yml`) | **13 целей** |
| `scripts/check_wiring.py` | **187 файлов проверено (8 не подключены)** |

## Загрузки и сборка

Актуальные сборки доступны в [GitHub Releases](https://github.com/alve33/Radium-Download-Manager/releases/latest). Расширение загружается вручную из папки [`extension/`](../../extension/).

```powershell
git clone https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
cmake -B build/win-x64 -A x64
cmake --build build/win-x64 --config Release
```

## Лицензия

[Apache License 2.0](../../LICENSE). Подробнее см. [`README.md`](../../README.md) и [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md).
