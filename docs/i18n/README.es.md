<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Logotipo oficial de Radium Download Manager" width="128" height="128">
</p>

<p align="center">
  <picture>
    <img alt="Radium Download Manager" src="https://img.shields.io/badge/RADIUM-DOWNLOAD%20MANAGER-e03131?style=for-the-badge&logo=windows11&logoColor=white" height="42">
  </picture>
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <b>Español</b> · <a href="README.fr.md">Français</a> · <a href="README.pt-BR.md">Português</a> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Gestor de descargas nativo en C++20 para Windows 10 / 11, diseñado para superar a las alternativas antiguas y sobrecargadas.</b><br>
  Motor HTTP/HTTPS adaptativo de hasta 128 conexiones · BitTorrent v1/v2 con libtorrent · Pipeline nativo de vídeo HLS/DASH y YouTube · Captura de navegador MV3 sin puertos localhost · DoH integrado, análisis con Defender, transferencia por LAN, CLI y servidor MCP.<br>
  Sin la sobrecarga de Electron. <b>41.78 MB</b> de RAM pico promedio / <b>574.62 MiB/s</b> de velocidad mediana (prueba loopback de 10 rondas con 8 conexiones y volcado NTFS; DE <code>95.83 MiB/s</code>, objetivo <code>&lt;50 MiB/s</code> no alcanzado; consulta las <a href="#performance-benchmarks">estadísticas completas</a>). <sub><i>Prueba aislada del motor (128 conexiones, sin volcado a disco): 57.21 MB de RAM pico, 387.59 MB/s.</i></sub>
</p>

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Última versión" src="https://img.shields.io/github/v/release/alve33/Radium-Download-Manager?style=flat-square"></a>
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Descargar para Windows" src="https://img.shields.io/badge/Download-Windows%20x64%20(v2.2.2)-0078D4?style=flat-square&logo=windows11"></a>
  <img alt="Lenguaje: C++20" src="https://img.shields.io/badge/Language-ISO%20C%2B%2B20-00599C?style=flat-square&logo=c%2B%2B">
  <img alt="Interfaz: Win32 nativa" src="https://img.shields.io/badge/UI-Native%20Win32-22c55e?style=flat-square">
  <img alt="Extensión: Manifest V3" src="https://img.shields.io/badge/Extension-Manifest%20V3-eab308?style=flat-square&logo=googlechrome">
  <img alt="Licencia: Apache-2.0" src="https://img.shields.io/badge/License-Apache--2.0-blue.svg?style=flat-square">
  <a href="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml"><img alt="Compilación de lanzamiento en Windows" src="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#quick-overview"><b>Resumen</b></a> ·
  <a href="#downloads--installation"><b>Descargas</b></a> ·
  <a href="#key-features"><b>Características</b></a> ·
  <a href="#light-and-dark-themes"><b>Temas</b></a> ·
  <a href="#multilingual-interface"><b>Idiomas</b></a> ·
  <a href="#performance-benchmarks"><b>Benchmarks vs IDM</b></a> ·
  <a href="#high-performance-download-engine"><b>Motor de descargas</b></a> ·
  <a href="#bittorrent-downloads"><b>BitTorrent</b></a> ·
  <a href="#adaptive-stream-pipeline"><b>Pipeline de streaming</b></a> ·
  <a href="#browser-integration"><b>Captura de navegador</b></a> ·
  <a href="#under-the-hood"><b>Arquitectura</b></a> ·
  <a href="#testing-and-verification"><b>Verificación</b></a> ·
  <a href="#license-and-credits"><b>Licencia y créditos</b></a>
</p>

<br>

<p align="center">
  <img src="../../docs/images/readme/radium-main-window.png" alt="Ventana principal de Radium Download Manager mostrando descargas segmentadas activas, velocidades de transferencia y filtros por categoría" width="100%">
  <br>
  <sub>Ventana principal de Radium: tema oscuro Deep Charcoal, barras de progreso segmentado en tiempo real, telemetría de velocidad y tamaño, y filtros por categoría.</sub>
</p>

<br>

## Estado y alcance del proyecto

Todas las afirmaciones siguientes corresponden directamente a [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) y [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) (verificado automáticamente mediante `scripts/check_docs_claims.py`).

- **Funciones del motor principal ya publicadas:** motor HTTP/HTTPS de 128 conexiones (división de cola de `16 KiB`, presupuesto de escritura NTFS en dos niveles, reanudación portátil mediante `.radpart.json`), DoH (RFC 8484), análisis con Windows Defender (`MpCmdRun.exe`), CLI independiente (`radium-cli.exe`), extracción selectiva de ZIP y archivadores externos, programador y limitador de velocidad de doble cubo de tokens, 10 temas WCAG-AA y 24 idiomas de interfaz sin conexión.
- **Funciones de captura de navegador ya publicadas:** extensión Chromium MV3 (Chrome, Brave, Edge) que se comunica mediante Windows Named Pipes restringidos por ACL (`radium-nmh.exe`, sin puertos localhost). *(El soporte de complemento temporal para Firefox está integrado vía `manifest.firefox.json`; consulta [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).)*
- **Funciones de BitTorrent ya publicadas:** BitTorrent v1 y v2/híbrido (`btmh` / BEP 52) mediante `libtorrent-rasterbar` 2.1.3 con enlaces magnet BEP 9, WebSeeds BEP 19, uTP, MSE/PE, PEX/LSD, límites de ratio/tiempo de compartición y lista de bloqueo de IP.
- **Funciones de streaming ya publicadas:** worker nativo HLS/DASH en C++20 (`BYTERANGE`, `DISCONTINUITY`, reanudación `VodProof`, cursor en directo acotado y descifrado AES-128 fail-closed).
- **Funciones en hoja de ruta (planificadas / aún no publicadas):** carreras cubiertas (*hedged racing*; política probada en `tail_policy.hpp`, desactivada en producción), editor completo de reglas por sitio en la interfaz (el filtrado de cabeceras en backend existe en `site_rule_engine.hpp`), despacho en producción de `GalleryDownloader` y notificaciones push por WebSocket para aria2.
- **Subsistemas externos integrados:** `libtorrent-rasterbar`, `yt-dlp`, `FFmpeg`, `gallery-dl` y `N_m3u8DL-RE` (consulta [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) y [`NOTICE`](../../NOTICE)).
- **No soportado:** descifrado de DRM, TeraBox, telemetría/cuentas en la nube y los métodos de aria2 `addTorrent`/`addMetalink`/`shutdown`/`forceShutdown`/`changePosition`/`changeUri`.

> Capacidades adicionales como transferencia por LAN, servidor MCP (`--mcp`), RPC de aria2, interfaz web remota, WebUI de torrents, proxy/menú de vista previa, motor MEGA, integraciones Debrid, capturador de enlaces y rastreador de sitios están **integradas en el código** y en fase de validación de campo más amplia (ver [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md#2-wired-but-not-fully-proven)).

<br>

<a id="quick-overview"></a>
## Resumen rápido

Radium es un gestor de descargas ligero y veloz para Windows 10 / 11 diseñado para reemplazar alternativas pesadas y llenas de anuncios. Combina descargas multiconexión de alta velocidad con la captura de vídeo en un clic desde el navegador y multiplexación de flujos.

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ Velocidad nativa</h3>
      Cero sobrecarga de Electron. Escrito íntegramente en C++20 con Win32 y Direct2D/GDI. Arranca en milisegundos y mantiene un consumo de memoria acotado (41.97 MB de RAM pico mediana en transferencias loopback de 10 rondas y 8 conexiones con volcado NTFS; 57.21 MB en la prueba aislada del motor a 128 conexiones sin volcado a disco). Consulta <a href="../../benchmarks/RESULTS.md">benchmarks/RESULTS.md</a>.
    </td>
    <td width="25%" valign="top">
      <h3>🔀 Motor adaptativo de 128 workers</h3>
      Escala de 1 a 128 conexiones con reparto equitativo inicial, división de cola de <code>16 KiB</code>, relevo de cola sin duplicados (<code>tail_policy.hpp</code>; política de <i>hedged racing</i> probada, aún desactivada en producción), filtrado de cabeceras sensibles (<code>site_rule_engine.hpp</code>; reglas completas por sitio en UI planificadas), presupuesto de escritura en dos niveles (<code>32 MiB → 256 MiB</code> durante volcados NTFS), pausa por segmento <code>disk_wait</code>, recuperación adaptativa de sockets caídos <code>STALL_GAPS</code>, caché DoH, límites persistentes <code>host_policy</code> en SQLite (que sobreviven a reinicios con decaimiento de 7 días) y traspaso seguro en <code>.radpart.json</code> con datos sensibles redactados.
    </td>
    <td width="25%" valign="top">
      <h3>🌐 Captura de navegador reforzada</h3>
      Extensión MV3 para Chrome, Brave, Edge y Firefox sobre Windows Named Pipes restringidos por ACL (sin puertos localhost). Incluye <i>fail-open</i> por tiempo límite de captura, semántica de incertidumbre de entrega, transferencia CHIPS/incógnito/POST, <code>AttributionLedger</code>, recolección de <code>Set-Cookie</code>, <code>video.lookup/poll</code> y captura masiva de imágenes de página.
    </td>
    <td width="25%" valign="top">
      <h3>🎬 Vídeo profesional y BitTorrent</h3>
      Worker nativo HLS/DASH en C++20 (reanudación <code>VodProof</code>, <code>BYTERANGE</code>, <code>DISCONTINUITY</code>, cursor en vivo acotado, AES-128 fail-closed), recortador de clips por rango de bytes <code>sidx</code>, SponsorBlock <code>FFMETADATA1</code>, clasificación por HDR/idioma, <code>gallery-dl</code>, proxy de vista previa <code>.part</code> y <b>libtorrent-rasterbar</b> (BEP 52 v2, uTP, MSE/PE, WebSeeds, lista de bloqueo IP).
    </td>
  </tr>
</table>

<br>

<a id="downloads--installation"></a>
## Descargas e instalación

La última versión publicada es **[v2.2.2](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2)**.

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-2.2.2.exe">
    <img alt="Descargar para Windows 10/11 (x64)" src="https://img.shields.io/badge/Download%20for%20Windows%2010%2F11%20(x64)-v2.2.2%20Standard%20Installer-0078D4?style=for-the-badge&logo=windows11&logoColor=white" height="46">
  </a>
</p>

<p align="center">
  <sub>Instalador recomendado para Windows 10 / 11 x64 — incluye Radium, los workers de streaming (N_m3u8DL-RE y FFmpeg), el Native Messaging Host y los archivos de la extensión MV3.</sub>
</p>

<details>
<summary><b>Paquetes avanzados / portables</b> (ARM64, ZIP portables, Core, MSIX, sumas de verificación)</summary>

| Paquete | Arquitectura | Formato | Descripción |
| :--- | :---: | :---: | :--- |
| **Radium Portable Full** | x64 | [Archivo ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Full.zip) | Paquete portable que incluye N_m3u8DL-RE y FFmpeg |
| **Radium Portable Core** | x64 | [Archivo ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Core.zip) | Paquete esencial; las herramientas de streaming deben añadirse aparte |
| **Radium Core Installer** | x64 | [Instalador (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-Core-2.2.2.exe) | Instalador ligero sin binarios de streaming incluidos |
| **Radium Installer (ARM64)** | ARM64 | [Instalador (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-ARM64-2.2.2.exe) | Instalador nativo para Windows 10 / 11 en ARM |
| **Radium Portable Full (ARM64)** | ARM64 | [Archivo ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-ARM64-Full.zip) | Paquete portable con herramientas de streaming ARM64 |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2) | Paquetes MSIX sin firmar listos para Store (requieren certificado de confianza o Store) |
| **Browser Extension (Manual ZIP)** | Multinavegador | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/radium-extension.zip) | Extensión Manifest V3 independiente para Chrome, Brave, Edge y Firefox |

Las sumas de verificación criptográficas de todos los binarios publicados están disponibles en [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/SHA256SUMS.txt).

</details>

> [!NOTE]
> ### 🧩 Registro de la extensión del navegador
> El instalador de Windows despliega automáticamente los archivos de la extensión MV3 en `%LOCALAPPDATA%\Radium\extension\`, registra los manifiestos del Native Messaging Host (`com.radium.nmh.json` y los alias específicos para Chrome, Edge, Brave y Firefox) y escribe las claves del registro para extensiones externas de Chromium (`HKCU\Software\Google\Chrome\Extensions\<ID>` y equivalentes de Edge/Brave).
>
> **Versiones portables:** ejecuta `scripts\register-native-messaging.ps1` una sola vez desde la carpeta portable para registrar el Native Messaging Host.
>
> *Nota sobre políticas del navegador:* Las versiones modernas de Chrome/Edge en Windows restringen la carga mediante el registro de extensiones externas sin empaquetar fuera de Chrome Web Store / Edge Add-ons o de políticas empresariales. Si el navegador no habilita la extensión automáticamente tras reiniciar, carga `%LOCALAPPDATA%\Radium\extension\` una vez desde `chrome://extensions` → **Modo de desarrollador** → **Cargar descomprimida** (o en Firefox desde `about:debugging#/runtime/this-firefox` → `manifest.firefox.json`).

<br>

<a id="key-features"></a>
## Características principales

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-new-download-dialog.png" alt="Diálogo Nueva descarga de Radium mostrando sondeo previo de metadatos, detección de categoría y cálculo de espacio en disco" width="100%">
      <br>
      <sub>Diálogo instantáneo para añadir descargas con sondeo previo, selección de carpeta y comprobación de espacio en disco.</sub>
      <h3>Intercepción inteligente y sondeo previo</h3>
      Ya provenga de la extensión del navegador, de la detección en el portapapeles o de una URL manual, Radium valida la solicitud antes de reservar ancho de banda.
      <br><br>
      <b>Capacidades:</b>
      <ul>
        <li>Inspección previa de cabeceras (<code>HEAD</code>/<code>Range</code>) y decodificación de nombres RFC 5987 / 6266</li>
        <li>Cálculo en tiempo real del espacio libre en el volumen con preasignación segura en disco</li>
        <li>Selección dinámica de calidad de flujo (Mejor, Solo vídeo, Solo audio)</li>
        <li>Defensa contra salto de directorios (elimina <code>..</code> y flujos de datos alternativos de NTFS <code>:</code>)</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-add-torrent-dialog.png" alt="Diálogo Añadir torrent de Radium mostrando el árbol selectivo de archivos, inspección de tamaño y opciones de verificación de piezas" width="100%">
      <br>
      <sub>Diálogo nativo para añadir torrents con árbol selectivo de archivos, inspección de metadatos y estimación de disco.</sub>
      <h3>BitTorrent con libtorrent-rasterbar (v1 y v2/híbrido)</h3>
      Añade archivos `.torrent` o enlaces magnet directamente. Radium analiza los metadatos, muestra la jerarquía de archivos y te permite seleccionar ficheros concretos con control moderno del enjambre.
      <br><br>
      <b>Capacidades:</b>
      <ul>
        <li>Metadatos magnet BEP 9, torrents BEP 52 v2/híbridos, uTP, cifrado MSE/PE, PEX, LSD, UPnP/NAT-PMP e IPv6</li>
        <li>HTTP WebSeeds BEP 19 (<code>AddWebSeedsToTask</code>), normalización de trackers y DHT persistente / reanudación rápida</li>
        <li>Límites de ratio y tiempo de compartición por torrent más lista de bloqueo IP PeerGuardian P2P / CIDR en O(log N)</li>
        <li>Árbol interactivo de selección de archivos, modo secuencial de reproducción, creación de torrents y carpetas vigiladas</li>
      </ul>
    </td>
  </tr>
  <tr>
    <td colspan="2" valign="top">
      <img src="../../docs/images/readme/radium-settings-dialog.png" alt="Centro de configuración de Radium mostrando límites de conexión, rutas por categoría, proxy y estado de integración con el navegador" width="100%">
      <br>
      <sub>Centro de configuración completo: concurrencia de conexiones, enrutamiento de carpetas por categoría, proxy y estado de IPC del navegador.</sub>
      <h3>Configuración avanzada e integración nativa con el sistema</h3>
      Personaliza cada aspecto de tus transferencias: ajusta el número máximo de conexiones (1–128), límites globales de velocidad, carpetas predeterminadas según tipo de archivo, rutas proxy (Directo, Sistema, Manual, PAC), DNS-over-HTTPS cifrado, listas de contraseñas para archivos comprimidos y reglas de integración con el navegador.
    </td>
  </tr>
</table>

### Endurecimiento de subsistemas principales

- **DNS cifrado y privacidad de red:** resolutor DNS-over-HTTPS en JSON conforme a RFC 8484 (Cloudflare, Google, Quad9 o HTTPS personalizado) con validación estricta de registros `A`/`AAAA`, protección contra desbordamientos y caché TTL acotada a 512 entradas.
- **Capturador de enlaces, servidores en la nube y Debrid:** capturador por lotes desde portapapeles/HTML con agrupación por host y clasificación por categoría, normalizador directo para archivos grandes de Google Drive, Gofile, MediaFire, Rapidgator, motor nativo de MEGA, Debrid (Real-Debrid, AllDebrid, Premiumize, TorBox, Mega-Debrid) y Click'n'Load 2.
- **Programación de descargas y control de velocidad:** ventanas locales deterministas de inicio y detención, reintentos con retroceso exponencial, reconciliación de ventanas transcurridas sin conexión, acciones al finalizar la cola (`SLEEP`/`SHUTDOWN`) y limitación de tasa con doble cubo de tokens para HTTP, FTP y BitTorrent.
- **Archivos comprimidos y automatización posterior:** vista previa y extracción selectiva de ZIP, extracción supervisada con `7-Zip` / `NanaZip` / `PeaZip` dentro de Windows Job Objects probando contraseñas guardadas únicamente vía stdin (fallo rápido, límite de 64 intentos), planificación segura de extracción in situ y envío a la Papelera de reciclaje de Windows (`SHFileOperationW`).
- **Rastreador de sitios (*Site Grabber*):** rastreador BFS acotado con límites de profundidad (1–5) y páginas, extracción de enlaces HTML/CSS, propagación de URL base tras redirecciones y defensas SSRF estrictas frente a destinos privados, loopback o multicast.
- **Análisis antivirus e integridad:** escaneo posterior a la descarga con Windows Defender (`MpCmdRun.exe`) y modo estricto de fallo (`av_strict_mode`), verificación SHA-256 mediante `BCrypt` y 13 objetivos de libFuzzer.
- **Control remoto, transferencia LAN, CLI e IA (MCP):** interfaz web remota autenticada (`Bearer` / `Radium-Sig` en tiempo constante), función **Enviar a dispositivo** en LAN (`POST /api/v1/handoff` + baliza de descubrimiento UDP `RDM1`), JSON-RPC de aria2, servidor MCP por stdio para asistentes de IA y CLI independiente `radium-cli.exe` con modificadores compatibles con IDM (`/d /p /f /n /a /s /q`).
- **Recuperación de enlaces caducados y espejos:** si un enlace expira, vuelve a capturarlo desde el navegador y Radium reanudará la misma tarea con el enlace renovado tras verificar que se trata del mismo archivo. Las URL espejo adicionales se verifican mediante muestreo de contenido antes de utilizarlas.
- **Motor nativo de MEGA:** descarga nativa de archivos y carpetas de MEGA con reanudación, sin pestañas del navegador ni herramientas de terceros.
- **Privacidad (sin telemetría):** Radium no incluye telemetría, analíticas ni cuentas de usuario. Solo se conecta a los servidores desde los que descargas, al resolutor DNS elegido y a los servidores de actualización o herramientas cuando lo solicitas.
- **Nota de hoja de ruta:** el paso directo de SponsorBlock, el diálogo de captura de enlaces, el selector de preajustes de tema, el emparejamiento LAN, la experiencia Debrid y el menú de vista previa en escritorio (`IDM_CTX_PREVIEW_DOWNLOAD` → `DownloadController::GetPreviewUrl`) ya están conectados en el código. Las carreras cubiertas (*hedged racing*, política probada y desactivada en producción), las reglas completas por sitio en UI y el despacho de `GalleryDownloader` siguen como planificados/parciales en [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md). TeraBox no está soportado.

<br>

<a id="light-and-dark-themes"></a>
## Temas claro y oscuro

Radium está diseñado a medida para Windows 10 / 11 con soporte de primer nivel para estética clara y oscura. Tanto en entornos muy iluminados como en espacios de trabajo con poca luz, toda la interfaz —desde tablas y barras de progreso hasta cuadros de configuración— se adapta con nitidez.

<p align="center">
  <img src="../../docs/images/readme/radium-main-window-light.png" alt="Ventana principal de Radium Download Manager en modo claro mostrando un aspecto limpio con estilo Win32 nativo" width="100%">
  <br>
  <sub><b>Interfaz en modo claro:</b> aspecto limpio para entornos diurnos con contraste adaptativo, controles redondeados y cambio de tema instantáneo.</sub>
</p>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>☀️ Modo claro</h3>
      <ul>
        <li><b>Estética:</b> lienzo blanco moderno de alto contraste (<code>#FFFFFF</code>) con superficies neutras claras (<code>#F5F7F9</code>) y separadores suaves (<code>#E1E8ED</code>).</li>
        <li><b>Acento principal:</b> azul cielo refinado (<code>#168BCB</code>) para selecciones, resaltados de foco e indicadores de progreso activos.</li>
        <li><b>Tipografía:</b> texto en carbón profundo (<code>#202124</code>) y metadatos secundarios en pizarra (<code>#656B73</code>) que cumplen el objetivo de legibilidad WCAG AAA.</li>
        <li><b>Integración nativa con Windows:</b> armonía directa con los controles de tema <code>Explorer</code> de Windows y ligeros acentos translúcidos.</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <h3>🌙 Modo oscuro</h3>
      <ul>
        <li><b>Estética:</b> lienzo pizarra profundo (<code>#0F172A</code> / <code>#161618</code>) con superficies azul marino elevadas (<code>#1E293B</code> / <code>#28282E</code>).</li>
        <li><b>Acento principal:</b> rojo coral característico (<code>#FF4757</code>) que conserva la identidad clásica de Radium junto a insignias de streaming en violeta celestial (<code>#8B5CF6</code>).</li>
        <li><b>Tipografía:</b> texto blanco roto nítido (<code>#F8FAFC</code>) con etiquetas secundarias en pizarra suave (<code>#94A3B8</code>) para una lectura nocturna cómoda.</li>
        <li><b>Integración nativa con Windows:</b> estilo completo <code>DarkMode_Explorer</code> con marcos oscuros e iluminación sutil en bordes.</li>
      </ul>
    </td>
  </tr>
</table>

### Cambio dinámico de tema, 10 preajustes WCAG-AA y detección del sistema
- **10 preajustes integrados:** `Radium Dark`, `Radium Light`, `Classic Win32`, `High Contrast`, `Metro Blue`, `Fluent Slate`, `Emerald`, `Aero Glass`, `Nord` y `Solarized Dark` — todos verificados para superar el contraste de texto **WCAG AA (`>= 4.5:1`)** tanto sobre el fondo de ventana como sobre superficies (`src/ui/design/theme_presets.hpp`).
- **Sincronización con el sistema (`system`):** consulta y sigue automáticamente el tema de aplicaciones de Windows (`AppsUseLightTheme` en el registro de Personalización). Al cambiar el tema de Windows, Radium se actualiza al instante sin reiniciar.
- **Modos fijos y persistencia:** fija cualquier tema desde la barra de herramientas o la configuración; los cambios se aplican de inmediato y se conservan entre reinicios.

<br>

<a id="multilingual-interface"></a>
## Interfaz multilingüe

Radium está concebido desde cero para usuarios de todo el mundo. La internacionalización se integra de forma nativa en la aplicación Win32 utilizando catálogos ISO estándar y recursos de traducción sin conexión, sin depender de servicios web externos.

> [!NOTE]
> **Traducciones del README frente a idiomas de la aplicación:**
> Para mantener el repositorio limpio y fácil de mantener, la documentación completa en GitHub se ofrece en **12 idiomas principales de README** (accesibles desde el selector superior). Sin embargo, la **aplicación de escritorio Radium** incluye catálogos integrados para **24 idiomas y sistemas de escritura nativos**.

### Capacidades multilingües destacadas
- **Selección inmediata en Configuración:** cambia el idioma de la aplicación al instante desde el **Centro de configuración** (pestaña `General`) o el acceso de idioma en la barra lateral.
- **Escrituras nativas:** todos los idiomas se muestran en su escritura original (por ejemplo, *日本語*, *한국어*, *العربية*, *Русский*) para identificarlos sin esfuerzo.
- **Cambio instantáneo y persistencia:** actualizar el idioma refresca la interfaz dinámicamente y guarda la preferencia entre reinicios.
- **Detección automática de la configuración regional:** en el primer inicio, Radium consulta `GetUserDefaultLocaleName` para ajustarse automáticamente al idioma de pantalla de Windows.
- **Sin conexión y autosuficiente:** las cadenas se cargan desde catálogos JSON locales (`translations/desktop.json`) con respaldo en inglés si faltara alguna clave.
- **Fidelidad Unicode y de escritura:** pipeline Unicode nativo en ISO C++20 usando UTF-8 internamente y `std::wstring` en las fronteras Win32, con soporte de diseño de derecha a izquierda (RTL) pensado para árabe (`ar-SA`) y persa (`fa-IR`).

<br>

<a id="performance-benchmarks"></a>
## Benchmarks de rendimiento

> **550.18 MiB/s de media y 574.62 de mediana frente a 200.39 de media en IDM. 10/10 victorias en loopback, 4/10 rondas con pausas; la DE del rendimiento es 95.83 MiB/s (objetivo `<50 MiB/s` no alcanzado).**

Radium (**Candidato 1**: Experiment D + recolección fuera de orden de finalizaciones mediante `WaitForMultipleObjects`) frente a **Internet Download Manager (IDM)** en **10 rondas emparejadas alternas** (`http://127.0.0.1:8080/test_2gb.bin`, archivo virtual de **2 GiB / 2,147,483,648 bytes**, **8 conexiones simultáneas**, con enfriamiento de almacenamiento y Defender antes de cada ronda). La verificación byte a byte fue **10/10** en ambas aplicaciones.

| Métrica | Radium (media / mediana) | IDM (media / mediana) | Dispersión Radium (DE / RIC) | Nota |
| :--- | ---: | ---: | ---: | :--- |
| **Rendimiento (MiB/s)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | Mín. `349.34` · máx. `694.23` (DE `<50` no alcanzada) |
| **Tiempo total (reloj, s)** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | Transferencia + ensamblado (3.85 s + 0.18 s media) |
| **Tiempo de ensamblado (s)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | Confirmación en archivo disperso único vs fusión de partes |
| **RAM pico (MB)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | RAM media: `38.03 MB` vs `40.42 MB` |
| **Tiempo exacto de CPU (CPU·s)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | `user + system` mediante `psutil.cpu_times()` |

```mermaid
xychart-beta
    title "Rendimiento loopback en 10 rondas emparejadas (MiB/s, 8 conexiones, archivo virtual de 2 GiB)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "Rendimiento (MiB/s)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

<sub><i>Barras: Radium (Candidato 1) · Línea: IDM · <code>*</code> señala las rondas de Radium con muestras transitorias <code>&lt;50 MiB/s</code> (R2: 2, R4: 3, R5: 9, R8: 1; 15 muestras en total frente a 42 en Experiment D, DE <code>163.91 → 95.83 MiB/s</code>). Las rondas sin pausas (n=6) promediaron <code>611.22 MiB/s</code> con una DE de <code>46.03 MiB/s</code>; las escrituras Win32 directas sin búfer en el mismo SSD NVMe siguieron mostrando una DE de <code>110.5 MiB/s</code> (<code>222.5–378.8 MiB/s</code>). Conexiones HTTP totales abiertas (máx. 8 simultáneas): Radium <code>11.70</code> de media (<code>9–17</code>) frente a IDM <code>13.00</code> de media (<code>10–17</code>).</i></sub>

> **Equipo de pruebas y metodología**
> - **Hardware:** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **SO:** Microsoft Windows 11 Pro Build 26300
> - **Banco de pruebas:** `benchmarks/bench_server.py` (`--mode raw`, archivo virtual de 2 GiB, búfer reutilizable de 1 MiB) · muestreo `psutil` cada 250 ms · orden alterno (`Radium→IDM` impares, `IDM→Radium` pares) · espera de enfriamiento hasta escritura en disco `< 5 MB/s` y `MsMpEng.exe < 15%`.

- **WAN simulada (verificada en pruebas unitarias):** `--rate-limit-mbps` en `bench_server.py` aplica **por conexión**. A **200 Mbps agregados** (`25 Mbps × 8 conexiones = 23.84 MiB/s`, 40 ms de latencia), el Candidato 1 midió **23.87 MiB/s (100.1%)**.
- **Estado HTTPS público:** GitHub Releases HTTP 206 (`62,954,096` bytes) **aprobado** (`rc=0`, `34.80 s`, `1.73 MB/s`, ruta externa variable). Hetzner, OVH, descargas HTTPS públicas simultáneas y pausa/reanudación HTTPS pública siguen **sin verificar** debido a fallos de host/red en el entorno de pruebas.
- **Alcance:** estos resultados cubren únicamente el entorno loopback local probado y no afirman superioridad universal sobre IDM en todas las redes o unidades de almacenamiento. Consulta [`benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md) para ver la **tabla completa de 15 columnas por ronda** y el análisis de pausas, y [`benchmarks/bench_realworld.py`](../../benchmarks/bench_realworld.py) para ejecutar pruebas HTTPS reales (**8 frente a 128 conexiones**).

<br>

<a id="high-performance-download-engine"></a>
## Motor de descargas de alto rendimiento

Radium implementa un motor de descarga HTTP/HTTPS segmentado concurrente en el mismo proceso, inspirado en [Brisk](https://github.com/BrisklyDev/brisk) y ampliado con una política adaptativa de división por histéresis.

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

1. **Sondeo previo:** envía una petición de rango de bytes para confirmar el soporte de rangos, conocer el tamaño del contenido y extraer el nombre de archivo sugerido por el servidor.
2. **Escalado inicial:** abre una primera conexión; si el servidor admite rangos de bytes, escala workers de segmento hasta el límite configurado (**8 por defecto, desbloqueable hasta 128**).
3. **Robo de trabajo adaptativo y división fina de cola:** cuando un worker completa su rango, divide el mayor bloque restante aplicando un **mínimo de división de cola de `16 KiB`** y una **ventana máxima de petición adaptativa de `64 MiB`** para eliminar segmentos rezagados al final.
4. **Presupuesto de escritura en dos niveles y `STALL_GAPS` adaptativo:** `GlobalWriteBudget` mantiene `32 MiB` estables y se expande dinámicamente hasta `256 MiB` (acotado por la RAM libre del sistema) durante pausas de `FlushFileBuffers` en NTFS mediante un guarda RAII. Cada segmento registra `PauseForDiskWait` / `ResumeFromDiskWait` y recupera sockets muertos con `max(2000 ms, 4 × longest_gap_ms)` sin falsos positivos en discos lentos.
5. **Reversión ante rechazos y traspaso portátil `.radpart.json`:** las respuestas de subrango inválidas (`200 OK` / `416`) se revierten limpiamente sin corrupción. Los rangos completados pueden reanudarse en otras carpetas o PC desde manifiestos auxiliares `<file>.part.radpart.json`.
6. **Confirmación atómica:** los segmentos se escriben en un archivo aislado `*.part` usando almacenamiento NTFS disperso (`FSCTL_SET_SPARSE`). Cuando todos llegan al 100%, el archivo se renombra de forma atómica a su ruta final.

Consulta [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) y [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) para ver el estado actual de implementación y verificación.

<br>

<a id="bittorrent-downloads"></a>
## Descargas BitTorrent

Radium integra un motor **libtorrent-rasterbar (`2.1.3`)** dedicado y endurecido para archivos `.torrent` locales y enlaces magnet:

- **Pila de protocolos moderna completa:** obtención de metadatos magnet BEP 9, torrents BEP 52 v2/híbridos (`btmh`), transporte uTP, cifrado de protocolo MSE/PE (`prefer_rc4=false`), PEX, LSD, redirección de puertos UPnP/NAT-PMP e IPv6.
- **Seguridad y endurecimiento del motor:** exige `validate_https_trackers`, `ssrf_mitigation` integrado de libtorrent 2.x, una sola conexión por IP (`allow_multiple_connections_per_ip=false`), `close_redundant_connections`, `strict_end_game_mode` y `no_atime_storage` para reducir la escritura de metadatos en NTFS.
- **Aceleración del enjambre y controles:** HTTP WebSeeds BEP 19 (`AddWebSeedsToTask`), normalización y deduplicación de trackers (`http`/`https`/`udp`), límites de ratio y tiempo de compartición por torrent (`SeedPolicy`) y lista de bloqueo IP PeerGuardian P2P / CIDR en O(log N).
- **Árbol selectivo y streaming:** diálogo interactivo con la jerarquía completa para descargar archivos concretos, modo secuencial de vista previa, creación de torrents y carpetas vigiladas.
- **WebUI integrada y APIs de torrent:** interfaz web oscura sin dependencias y protegida contra XSS en el puerto `8463` con autenticación por código de emparejamiento, diagnóstico en vivo del enjambre (`/api/torrents/swarm`), conmutador secuencial (`/api/torrents/sequential`), estado de IPFilter (`/api/torrents/ipfilter/status`) y filtrado RSS (`/api/torrents/rss/filter`).
- **Binario ligero endurecido:** compilado con ASLR, HighEntropyVA, DEP, Control Flow Guard exigido por el SO (`/guard:cf`) y **Intel CET Hardware Shadow Stack (`/CETCOMPAT`)** en un ejecutable Win32 nativo de **16.54 MB** (0 exportaciones PE, sin PDB distribuido).
- **Recuperación ante cierres inesperados:** los datos de reanudación rápida, el estado persistente de DHT y los mapas de piezas verificadas se guardan de forma limpia para recuperarse al instante al reiniciar.

Consulta [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) y [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md).

<br>

<a id="adaptive-stream-pipeline"></a>
## Pipeline de streaming adaptativo

Para contenido multimedia alojado mediante HLS, DASH, YouTube o galerías de imágenes, Radium combina un **worker de streaming nativo en C++20 (compatible con `N_m3u8DL-RE`)** con la ejecución supervisada de `yt-dlp`, `FFmpeg` y `gallery-dl`:

- **Motor nativo HLS/DASH en C++20:** admite `#EXT-X-BYTERANGE` (desplazamiento acumulado), `#EXT-X-DISCONTINUITY`, `#EXT-X-MAP` por segmento, **reanudación por identidad de variante `VodProof`** (elimina parámetros efímeros de firma para reanudar de forma segura cuando rotan las URL firmadas), cursor HLS en directo acotado a `[1s, 10s]`, `--skip-unavailable` y descifrado `BCrypt` AES-128-CBC fail-closed.
- **Resiliencia en YouTube y clasificación inteligente:** detecta automáticamente `Deno > Node > Bun > QuickJS`, habilita `--remote-components ejs:github`, conecta proveedores locales `bgutil` de PO-token, aplica el TTL real `expire=` de las URL (margen de 60 s) y clasifica formatos por HDR/DV, idioma/pista original preferida y compatibilidad de contenedor (respaldo `MP4 → MKV`) con guardas de seguridad `plain_id`.
- **Proxy de vista previa y recorte de clips:** servidor loopback autenticado por token `StreamPrefetchHttpServer` con **lectura incremental de `.part` en disco**, **caché de bloques LRU de 32 MiB** y reescritura en vivo `RewriteM3u8PlaylistUris()`, además de un recortador por rango de bytes ISOBMFF `sidx` v0/v1 para descargas fMP4 recortadas.
- **Posprocesado y asistentes gestionados:** capítulos automáticos, metadatos de contenedor, miniaturas de portada, conversión a solo audio (`mp3`/`m4a`/`opus`/`flac`/`wav`), fusión de capítulos **SponsorBlock** `FFMETADATA1` por barrido con SHA-256 k-anónimo (escapada contra inyecciones) y verificación SHA-256 `BCrypt` de herramientas con reemplazo atómico `.old-N` para ejecutables bloqueados en Windows.
- **Aislamiento con Job Objects y cero fugas de credenciales:** los workers externos se ejecutan dentro de Windows Job Objects (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) con archivos temporales de credenciales restringidos por ACL que se eliminan al salir.
- **Galerías de imágenes:** adaptador supervisado de `gallery-dl` con lista blanca estricta `http`/`https` y terminación `--` contra inyección de argumentos.

Consulta [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) y [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) para ver el alcance actual del pipeline de streaming.

Los flujos protegidos por DRM no están soportados; Radium rechaza cualquier señalización DRM reconocida en lugar de intentar descifrarla.

<br>

<a id="browser-integration"></a>
## Integración con el navegador

Radium incluye una extensión Manifest V3 limpia y ligera compatible con Google Chrome, Brave, Microsoft Edge y Mozilla Firefox.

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

- **Fail-open por plazo de captura y semántica de incertidumbre de entrega:** retiene `onDeterminingFilename` en Chromium con un `deadline` RPC explícito para que el escritorio nunca muestre un diálogo tardío. Distingue `deliveryNotSent` (reintento/respaldo seguro) de `deliveryUncertain` (nunca duplica descargas) con espera de 5 s si falta el host.
- **Disciplina de cookies y privacidad:** delimita cookies CHIPS `partitionKey.topLevelSite`, transfiere `storeId`/`incognito`, aplica `SameSite=Strict` y guardas contra bloqueo de cuentas en sondeos especulativos, recoge cabeceras `Set-Cookie` y conserva `content-type` con validación UTF-8 estricta en POST (omite `multipart/*`).
- **Detección profunda de medios y captura masiva:** hooks en el mundo `MAIN` + captura del cuerpo de manifiestos por `Content-Type` (`mpegurl`/`dash+xml`), `AttributionLedger` (propiedad `lockedByMse`), RPC `video.lookup`/`video.poll` de calidades en página (seguro en modo privado) y `extractAllPageImages()` (recorre `<img>`, `srcset` y shadow DOM abiertos).
- **Cero exposición en localhost:** se comunica exclusivamente mediante Native Messaging conectado a un Windows Named Pipe por usuario restringido por ACL (`\\.\pipe\Radium_IPC_<UserSID>`).
- **Resiliencia ante reinicios del Service Worker:** espera la restauración de `chrome.storage.session` antes de interceptar descargas y limpia registros finalizados mediante `chrome.downloads.onChanged`.

Consulta [`docs/BROWSER_CAPTURE_PARITY.md`](../BROWSER_CAPTURE_PARITY.md) y [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).

<br>

<a id="under-the-hood"></a>
## Bajo el capó

```mermaid
flowchart TD
    Ext["Extensión de navegador<br><i>(Manifest V3)</i>"] -->|stdio| NMH["Native Messaging Host<br><code>radium-nmh.exe</code>"]
    NMH -->|Named Pipe<br><code>Radium_IPC_&lt;SID&gt;</code>| IPC["Servidor IPC<br><i>(JSON-RPC 2.0)</i>"]

    CLI["Interfaz CLI<br>modos de ejecución"] --> Ctrl
    IPC --> Ctrl["Download Controller<br><i>(Orquestador central)</i>"]

    Ctrl <--> DB[("Almacén SQLite 3<br><i>Modo WAL</i>")]
    Ctrl <--> UI["Vista de escritorio<br><i>(Win32 / GDI)</i>"]
    Ctrl --> Engine["Motor HTTP segmentado<br><i>(WinHTTP, rangos concurrentes)</i>"]
    Ctrl --> Torrent["libtorrent-rasterbar<br><i>(BEP 52 v2, DHT, PEX, uTP)</i>"]
    Ctrl --> WorkerMgr["Gestor de workers de streaming<br><i>(Windows Job Object)</i>"]
    Torrent --> Disk

    WorkerMgr --> N_M3U8["N_m3u8DL-RE<br><i>Sondeo de flujos</i>"]
    WorkerMgr --> FFMPEG["FFmpeg<br><i>Multiplexación y verificación</i>"]

    Engine --> Disk[("Almacenamiento local<br><i>Confirmación atómica</i>")]
    WorkerMgr --> Disk
```

### Principios de diseño fundamentales
- **Eficiencia nativa:** compilado con MSVC 19.38+ (`/std:c++20`, `/permissive-`, `/W4`, `/WX`). Unicode integral mediante `std::wstring` en fronteras Win32 y UTF-8 internamente.
- **Aislamiento de procesos:** el streaming de red y la multiplexación con FFmpeg corren en procesos aislados dentro de Windows Job Objects. Un fallo en un decodificador nunca cerrará la aplicación ni corromperá descargas en curso.
- **Estado sin inconsistencias:** el progreso, los desplazamientos de bytes y las particiones activas se registran en tiempo real en SQLite. Ante un corte de energía, Radium recupera los mapas de segmentos al reiniciar.
- **Instancia única con IPC Win32:** ejecutar `radium.exe` mientras ya hay una instancia activa restaura automáticamente la ventana existente y la trae al frente.

Consulta [`docs/ARCHITECTURE_BOUNDARIES.md`](../ARCHITECTURE_BOUNDARIES.md) y [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md).

<br>

## Compilar desde el código fuente

Para compilar Radium desde el código fuente necesitas **Windows 10 / 11**, **Visual Studio 2022** (Desarrollo para el escritorio con C++) y **CMake 3.25 o superior**:

```powershell
git clone --recursive https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
# Requiere VCPKG_ROOT apuntando a una instalación de vcpkg (dependencias en vcpkg.json: libtorrent, curl[http2,ssl])
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

Los binarios compilados se generarán en `build/radium-x64/Release/`. Consulta [`CMakePresets.json`](../../CMakePresets.json) y [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md#2-build-systems-inventory).

<br>

<a id="testing-and-verification"></a>
## Pruebas y verificación

Radium cuenta con suites automatizadas en C++20 (unitarias, núcleo, adversarias y fuzzing) y pruebas JS para la extensión del navegador:

| Suite | Resultado verificado |
| :--- | :--- |
| `radium_unit_tests.exe` (incl. adversarias, paridad y suites Fase 0/1 #97–#103) | **103 / 103 suites PASSED** |
| `radium_core_tests.exe` (programador, SQLite WAL, rendimiento de layout, handoff especulativo) | **32 / 32 suites PASSED** |
| `node tests/test_extension_detection.js` | **20 / 20 suites (29 / 29 escenarios límite) PASSED** |
| Objetivos libFuzzer (`.github/workflows/fuzz.yml`) | **14 objetivos** |
| `scripts/check_wiring.py` puerta de código muerto y puntos de llamada (en CI) | **189 archivos analizados (bloqueante en CI; 0 excepciones)** |
| `scripts/check_translations.py` puerta de paridad de traducciones (en CI) | **24 idiomas × 40 claves (0 faltantes, 0 sobrantes, 0 desajustes de marcadores)** |
| `scripts/check_docs_claims.py` puerta de verificación documental (en CI) | **Verificado contra `docs/REPO_TRUTH.md` y `benchmarks/RESULTS.md`** |

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

El repositorio incluye suites de regresión en C++, extensión de navegador e integración. Consulta la documentación de auditoría y verificación:
- [Auditoría de verdad del repositorio (REPO_TRUTH.md)](../REPO_TRUTH.md)
- [Registro de alcance (SCOPE_LEDGER.md)](../SCOPE_LEDGER.md)
- [Índice de documentación (INDEX.md)](../INDEX.md)
- [Flujo de trabajo de lanzamiento en Windows](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## Compatibilidad con servidores HTTP

Radium utiliza descargas segmentadas solo después de que el servidor confirme respuestas de rango válidas `206 Partial Content`. Cuando el servidor no admite rangos, emplea una única conexión. Si una petición de rango posterior devuelve `200 OK` o datos de rango inválidos, Radium rechaza la respuesta antes de escribirla y devuelve el trabajo no iniciado para continuar con seguridad. La reanudación utiliza el progreso guardado y validadores remotos cuando están disponibles; si el recurso remoto ha cambiado, puede requerirse reiniciar la descarga. La compatibilidad depende del servidor y del recurso.

## Únete a la beta

Radium se distribuye con **cero telemetría**, por lo que dependemos de los comentarios reales de quienes prueban la beta para pulir casos extremos en distintos ISP, CDN y navegadores.

- **Debatir y compartir benchmarks:** [GitHub Discussions](https://github.com/alve33/Radium-Download-Manager/discussions)
- **Informar de un error con diagnósticos:** en Radium, abre **Help → Report Bug with Diagnostics** para generar un `.zip` de diagnóstico anonimizado (últimas 5,000 líneas de registro, `host_policy.db` saneado y especificaciones del sistema) y abrir un [informe de error](https://github.com/alve33/Radium-Download-Manager/issues/new?template=bug_report.yml) prellenado.

### Qué necesitamos probar ahora mismo
1. Ejecuta el benchmark HTTPS real (TLS 1.3) comparando **8 frente a 128 conexiones** en tu conexión:
   ```powershell
   python benchmarks/bench_realworld.py --rounds 3 --connections 8 128 --md-out realworld_report.md
   ```
2. Informa de divisiones rezagadas de `tail_policy`, falsas recuperaciones de `STALL_GAPS` o regresiones de límite de conexiones específicas de un host, indicando el CDN/host y adjuntando el paquete de diagnóstico generado.

<br>

## Contribuir

Los informes de errores y los pull requests bien enfocados son bienvenidos. Lee [CONTRIBUTING.md](../../CONTRIBUTING.md) y sigue las directrices del repositorio en [AGENTS.md](../../AGENTS.md).

<br>

<a id="license-and-credits"></a>
## Licencia y créditos

Radium Download Manager es software de código abierto bajo la **Licencia Apache, versión 2.0** ([Apache-2.0](../../LICENSE)).

### Componentes de terceros
Radium utiliza [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE) (MIT), [FFmpeg](https://ffmpeg.org/) (LGPL), [Microsoft WIL](https://github.com/microsoft/wil) (MIT), [SQLite](https://www.sqlite.org/) (Dominio público) y [nlohmann/json](https://github.com/nlohmann/json) (MIT). Consulta [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) y [`NOTICE`](../../NOTICE).

<br>

<p align="center">
  <sub>Radium Download Manager · Gestor de descargas nativo y de código abierto de alto rendimiento para Windows.</sub><br>
  <sub>Desarrollado en C++20 y Win32. Licencia Apache-2.0.</sub>
</p>
