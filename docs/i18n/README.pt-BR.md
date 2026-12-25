<p align="center">
  <img src="../../assets/branding/RDM_Logo.svg" alt="Logotipo oficial do Radium Download Manager" width="128" height="128">
</p>

<p align="center">
  <picture>
    <img alt="Radium Download Manager" src="https://img.shields.io/badge/RADIUM-DOWNLOAD%20MANAGER-e03131?style=for-the-badge&logo=windows11&logoColor=white" height="42">
  </picture>
</p>

<h1 align="center">Radium Download Manager</h1>

<p align="center">
  <a href="../../README.md">English</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.zh-TW.md">繁體中文</a> · <a href="README.ko.md">한국어</a> · <a href="README.es.md">Español</a> · <a href="README.fr.md">Français</a> · <b>Português</b> · <a href="README.de-DE.md">Deutsch</a> · <a href="README.ru-RU.md">Русский</a> · <a href="README.it-IT.md">Italiano</a> · <a href="README.ar-SA.md">العربية</a>
</p>

<p align="center">
  <b>Gerenciador de downloads nativo em C++20 para Windows 10 / 11, projetado para superar alternativas antigas e inchadas.</b><br>
  Motor HTTP/HTTPS adaptativo de até 128 conexões · BitTorrent v1/v2 com libtorrent · Pipeline nativo de vídeo HLS/DASH e YouTube · Captura de navegador MV3 sem portas localhost · DoH integrado, verificação Defender, envio por LAN, CLI e servidor MCP.<br>
  Zero peso de Electron. <b>41.78 MB</b> de pico médio de RAM / <b>574.62 MiB/s</b> de velocidade mediana (benchmark loopback de 10 rodadas, 8 conexões, flush NTFS; DP <code>95.83 MiB/s</code>, meta <code>&lt;50 MiB/s</code> não atingida; veja as <a href="#performance-benchmarks">estatísticas completas</a>). <sub><i>Benchmark isolado do motor (128 conexões, sem flush em disco): 57.21 MB de RAM de pico, 387.59 MB/s.</i></sub>
</p>

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Última versão" src="https://img.shields.io/github/v/release/alve33/Radium-Download-Manager?style=flat-square"></a>
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/latest"><img alt="Baixar para Windows" src="https://img.shields.io/badge/Download-Windows%20x64%20(v2.2.2)-0078D4?style=flat-square&logo=windows11"></a>
  <img alt="Linguagem: C++20" src="https://img.shields.io/badge/Language-ISO%20C%2B%2B20-00599C?style=flat-square&logo=c%2B%2B">
  <img alt="Interface: Win32 nativa" src="https://img.shields.io/badge/UI-Native%20Win32-22c55e?style=flat-square">
  <img alt="Extensão: Manifest V3" src="https://img.shields.io/badge/Extension-Manifest%20V3-eab308?style=flat-square&logo=googlechrome">
  <img alt="Licença: Apache-2.0" src="https://img.shields.io/badge/License-Apache--2.0-blue.svg?style=flat-square">
  <a href="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml"><img alt="Build de release Windows" src="https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#quick-overview"><b>Visão geral</b></a> ·
  <a href="#downloads--installation"><b>Downloads</b></a> ·
  <a href="#key-features"><b>Recursos</b></a> ·
  <a href="#light-and-dark-themes"><b>Temas</b></a> ·
  <a href="#multilingual-interface"><b>Idiomas</b></a> ·
  <a href="#performance-benchmarks"><b>Benchmarks vs IDM</b></a> ·
  <a href="#high-performance-download-engine"><b>Motor de download</b></a> ·
  <a href="#bittorrent-downloads"><b>BitTorrent</b></a> ·
  <a href="#adaptive-stream-pipeline"><b>Pipeline de stream</b></a> ·
  <a href="#browser-integration"><b>Captura de navegador</b></a> ·
  <a href="#under-the-hood"><b>Arquitetura</b></a> ·
  <a href="#testing-and-verification"><b>Verificação</b></a> ·
  <a href="#license-and-credits"><b>Licença e créditos</b></a>
</p>

<br>

<p align="center">
  <img src="../../docs/images/readme/radium-main-window.png" alt="Janela principal do Radium Download Manager exibindo downloads segmentados ativos, velocidades de transferência e filtros de categoria" width="100%">
  <br>
  <sub>Janela principal do Radium: tema escuro Deep Charcoal, barras de progresso segmentadas em tempo real, telemetria de velocidade e tamanho, e filtros por categoria.</sub>
</p>

<br>

## Status e escopo do projeto

Todas as afirmações abaixo correspondem diretamente a [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) e [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) (verificados automaticamente por `scripts/check_docs_claims.py`).

- **Recursos do motor principal já entregues:** motor HTTP/HTTPS de 128 conexões (divisão final de `16 KiB`, orçamento de gravação NTFS em dois níveis, retomada portátil via `.radpart.json`), DoH (RFC 8484), verificação com Windows Defender (`MpCmdRun.exe`), CLI independente (`radium-cli.exe`), extração seletiva de ZIP e arquivos externos, agendador e limitador de banda de duplo balde de tokens, 10 temas WCAG-AA e 24 idiomas de interface offline.
- **Recursos de captura de navegador já entregues:** extensão Chromium MV3 (Chrome, Brave, Edge) comunicando-se via Windows Named Pipes protegidos por ACL (`radium-nmh.exe`, zero portas localhost). *(O suporte a complemento temporário no Firefox está conectado via `manifest.firefox.json` — consulte [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).)*
- **Recursos BitTorrent já entregues:** BitTorrent v1 e v2/híbrido (`btmh` / BEP 52) via `libtorrent-rasterbar` 2.1.3 com magnets BEP 9, WebSeeds BEP 19, uTP, MSE/PE, PEX/LSD, limites de proporção/tempo de seed e lista de bloqueio de IP.
- **Recursos de streaming já entregues:** worker nativo HLS/DASH em C++20 (`BYTERANGE`, `DISCONTINUITY`, retomada `VodProof`, cursor ao vivo limitado, descriptografia AES-128 fail-closed).
- **Roadmap (planejado / ainda não lançado):** *hedged racing* (política testada em `tail_policy.hpp`, desativada em produção), editor completo de regras por site na interface (filtragem de cabeçalhos no backend existe em `site_rule_engine.hpp`), despacho em produção do `GalleryDownloader` e notificações push WebSocket do aria2.
- **Subsistemas externos incorporados:** `libtorrent-rasterbar`, `yt-dlp`, `FFmpeg`, `gallery-dl` e `N_m3u8DL-RE` (veja [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) e [`NOTICE`](../../NOTICE)).
- **Não suportado:** descriptografia de DRM, TeraBox, telemetria/contas na nuvem e os métodos do aria2 `addTorrent`/`addMetalink`/`shutdown`/`forceShutdown`/`changePosition`/`changeUri`.

> Recursos adicionais como transferência por LAN, servidor MCP (`--mcp`), aria2 RPC, interface Web remota, WebUI de torrents, proxy/menu de pré-visualização, motor MEGA, integrações Debrid, capturador de links e capturador de sites já estão **conectados** na base de código e passam por validação em campo mais ampla (veja [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md#2-wired-but-not-fully-proven)).

<br>

<a id="quick-overview"></a>
## Visão geral rápida

O Radium é um gerenciador de downloads leve e veloz para Windows 10 / 11 criado para substituir alternativas pesadas e cheias de anúncios. Ele une downloads multiconexão de alta velocidade com captura de vídeo em um clique pelo navegador e muxing de streams.

<table>
  <tr>
    <td width="25%" valign="top">
      <h3>⚡ Velocidade nativa</h3>
      Zero peso de Electron. Escrito puramente em C++20 com Win32 e Direct2D/GDI. Abre em milissegundos e mantém o uso de memória sob controle (41.97 MB de RAM de pico mediana em transferências loopback de 10 rodadas com 8 conexões e flush NTFS; 57.21 MB no benchmark isolado do motor com 128 conexões sem flush em disco). Veja <a href="../../benchmarks/RESULTS.md">benchmarks/RESULTS.md</a>.
    </td>
    <td width="25%" valign="top">
      <h3>🔀 Motor adaptativo de 128 workers</h3>
      Escala de 1 a 128 conexões com divisão inicial igualitária, divisão final de <code>16 KiB</code>, assunção de cauda sem duplicatas (<code>tail_policy.hpp</code>; política de <i>hedged racing</i> testada, ainda desativada em produção), filtragem de cabeçalhos sensíveis (<code>site_rule_engine.hpp</code>; regras completas por site na UI planejadas), orçamento de escrita em dois níveis (<code>32 MiB → 256 MiB</code> durante flushes NTFS), pausa por segmento <code>disk_wait</code>, recuperação adaptativa de sockets mortos <code>STALL_GAPS</code>, cache DoH, limites persistentes <code>host_policy</code> no SQLite (mantidos entre reinicializações com decaimento de 7 dias) e retomada durável e redigida via <code>.radpart.json</code>.
    </td>
    <td width="25%" valign="top">
      <h3>🌐 Captura de navegador reforçada</h3>
      Extensão MV3 para Chrome, Brave, Edge e Firefox via Windows Named Pipes restritos por ACL (sem portas localhost). Conta com <i>fail-open</i> por prazo de captura, semântica de incerteza de entrega, repasse CHIPS/aba anônima/POST, <code>AttributionLedger</code>, coleta de <code>Set-Cookie</code>, <code>video.lookup/poll</code> e captura em lote de imagens da página.
    </td>
    <td width="25%" valign="top">
      <h3>🎬 Vídeo profissional e BitTorrent</h3>
      Worker nativo HLS/DASH em C++20 (retomada <code>VodProof</code>, <code>BYTERANGE</code>, <code>DISCONTINUITY</code>, cursor ao vivo limitado, AES-128 fail-closed), cortador de clipes por faixa de bytes <code>sidx</code>, SponsorBlock <code>FFMETADATA1</code>, ordenação por HDR/idioma, <code>gallery-dl</code>, proxy de prévia <code>.part</code> e <b>libtorrent-rasterbar</b> (BEP 52 v2, uTP, MSE/PE, WebSeeds, lista de bloqueio de IP).
    </td>
  </tr>
</table>

<br>

<a id="downloads--installation"></a>
## Downloads e instalação

A versão publicada mais recente é a **[v2.2.2](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2)**.

<p align="center">
  <a href="https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-2.2.2.exe">
    <img alt="Baixar para Windows 10/11 (x64)" src="https://img.shields.io/badge/Download%20for%20Windows%2010%2F11%20(x64)-v2.2.2%20Standard%20Installer-0078D4?style=for-the-badge&logo=windows11&logoColor=white" height="46">
  </a>
</p>

<p align="center">
  <sub>Instalador recomendado para Windows 10 / 11 x64 — inclui o Radium, workers de stream (N_m3u8DL-RE e FFmpeg), Native Messaging Host e os arquivos da extensão MV3.</sub>
</p>

<details>
<summary><b>Pacotes avançados / portáteis</b> (ARM64, ZIPs portáteis, Core, MSIX, checksums)</summary>

| Pacote | Arquitetura | Formato | Descrição |
| :--- | :---: | :---: | :--- |
| **Radium Portable Full** | x64 | [Arquivo ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Full.zip) | Pacote portátil com N_m3u8DL-RE e FFmpeg incluídos |
| **Radium Portable Core** | x64 | [Arquivo ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-x64-Core.zip) | Pacote essencial; ferramentas de stream precisam ser fornecidas à parte |
| **Radium Core Installer** | x64 | [Instalador (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-x64-Core-2.2.2.exe) | Instalador enxuto sem binários de stream embutidos |
| **Radium Installer (ARM64)** | ARM64 | [Instalador (.exe)](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-Setup-ARM64-2.2.2.exe) | Instalador nativo para Windows 10 / 11 em ARM |
| **Radium Portable Full (ARM64)** | ARM64 | [Arquivo ZIP](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/Radium-v2.2.2-Windows-ARM64-Full.zip) | Pacote portátil com ferramentas de stream ARM64 |
| **Radium MSIX (x64 / ARM64 / Bundle)** | x64 / ARM64 | [MSIX (.msix / .msixbundle)](https://github.com/alve33/Radium-Download-Manager/releases/tag/v2.2.2) | Pacotes MSIX não assinados prontos para a Store (exigem certificado confiável ou Store) |
| **Browser Extension (Manual ZIP)** | Multi-navegador | [radium-extension.zip](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/radium-extension.zip) | Extensão Manifest V3 avulsa para Chrome, Brave, Edge e Firefox |

Os checksums criptográficos de todos os binários publicados estão em [SHA256SUMS.txt](https://github.com/alve33/Radium-Download-Manager/releases/download/v2.2.2/SHA256SUMS.txt).

</details>

> [!NOTE]
> ### 🧩 Registro da extensão de navegador
> O instalador do Windows implanta automaticamente os arquivos da extensão MV3 em `%LOCALAPPDATA%\Radium\extension\`, registra os manifestos do Native Messaging Host (`com.radium.nmh.json` e os aliases específicos para Chrome, Edge, Brave e Firefox) e grava as chaves de registro de extensão externa do Chromium (`HKCU\Software\Google\Chrome\Extensions\<ID>` e equivalentes de Edge/Brave).
>
> **Versões portáteis:** execute `scripts\register-native-messaging.ps1` uma vez a partir da pasta portátil para registrar o Native Messaging Host.
>
> *Nota sobre políticas de navegador:* Versões atuais do Chrome/Edge no Windows restringem caminhos de registro de extensões externas desempacotadas fora da Chrome Web Store / Edge Add-ons ou de políticas corporativas. Se o navegador não ativar a extensão automaticamente após reiniciar, carregue `%LOCALAPPDATA%\Radium\extension\` uma vez via `chrome://extensions` → **Modo do desenvolvedor** → **Carregar sem compactação** (ou `about:debugging#/runtime/this-firefox` → `manifest.firefox.json` no Firefox).

<br>

<a id="key-features"></a>
## Principais recursos

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-new-download-dialog.png" alt="Janela Novo Download do Radium exibindo sondagem prévia de metadados, detecção de categoria e cálculo de espaço em disco" width="100%">
      <br>
      <sub>Janela rápida de Novo Download com sondagem prévia, seleção de pasta e proteção de espaço em disco.</sub>
      <h3>Interceptação inteligente e sondagem prévia</h3>
      Seja pela extensão do navegador, monitoramento da área de transferência ou URL digitada manualmente, o Radium valida a requisição antes de alocar banda.
      <br><br>
      <b>Recursos:</b>
      <ul>
        <li>Inspeção prévia de cabeçalhos (<code>HEAD</code>/<code>Range</code>) e decodificação de nomes RFC 5987 / 6266</li>
        <li>Cálculo em tempo real do espaço livre no volume com pré-alocação segura em disco</li>
        <li>Seleção dinâmica de qualidade de stream (Melhor, Somente vídeo, Somente áudio)</li>
        <li>Proteção contra path traversal (remove <code>..</code> e fluxos alternativos NTFS <code>:</code>)</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <img src="../../docs/images/readme/radium-add-torrent-dialog.png" alt="Janela Adicionar Torrent do Radium mostrando árvore seletiva de arquivos, inspeção de tamanho e opções de verificação de peças" width="100%">
      <br>
      <sub>Janela nativa de Adicionar Torrent com seleção em árvore, inspeção de metadados e estimativa de disco.</sub>
      <h3>BitTorrent com libtorrent-rasterbar (v1 e v2/híbrido)</h3>
      Adicione arquivos `.torrent` ou links magnet diretamente. O Radium analisa os metadados, exibe a hierarquia de arquivos e permite escolher arquivos individuais com controles modernos de enxame.
      <br><br>
      <b>Recursos:</b>
      <ul>
        <li>Metadados magnet BEP 9, torrents BEP 52 v2/híbridos, uTP, criptografia MSE/PE, PEX, LSD, UPnP/NAT-PMP e IPv6</li>
        <li>HTTP WebSeeds BEP 19 (<code>AddWebSeedsToTask</code>), normalização de trackers e DHT persistente / retomada rápida</li>
        <li>Limites de proporção e tempo de seed por torrent, além de lista de bloqueio IP PeerGuardian P2P / CIDR em O(log N)</li>
        <li>Árvore seletiva interativa, modo sequencial de reprodução, criação de torrents e pastas monitoradas</li>
      </ul>
    </td>
  </tr>
  <tr>
    <td colspan="2" valign="top">
      <img src="../../docs/images/readme/radium-settings-dialog.png" alt="Central de Configurações do Radium exibindo limites de conexão, pastas por categoria, proxy e status de integração com o navegador" width="100%">
      <br>
      <sub>Central de Configurações completa: concorrência de conexões, pastas por categoria, proxy e status do IPC do navegador.</sub>
      <h3>Configuração aprofundada e integração nativa com o sistema</h3>
      Ajuste cada detalhe das transferências: configure limites de conexão (1–128), limites globais de velocidade, pastas padrão por tipo de arquivo, rotas de proxy (Direto, Sistema, Manual, PAC), DNS-over-HTTPS criptografado, listas de senhas de arquivos compactados e regras de integração com navegadores.
    </td>
  </tr>
</table>

### Blindagem dos subsistemas principais

- **DNS criptografado e privacidade de rede:** resolvedor DNS-over-HTTPS JSON conforme RFC 8484 (Cloudflare, Google, Quad9, HTTPS personalizado) com validação rigorosa de registros `A`/`AAAA`, proteções contra overflow e cache TTL limitado a 512 entradas.
- **Capturador de links, hospedeiros na nuvem e Debrid:** capturador em lote via área de transferência/HTML com agrupamento por host e classificação por categoria, normalizador direto para arquivos grandes do Google Drive, Gofile, MediaFire, Rapidgator, motor nativo do MEGA, Debrid (Real-Debrid, AllDebrid, Premiumize, TorBox, Mega-Debrid) e Click'n'Load 2.
- **Agendamento e limitação de velocidade:** janelas locais determinísticas de início/parada, tentativas com backoff, reconciliação de janelas decorridas offline, ações pós-fila (`SLEEP`/`SHUTDOWN`) e limitação por duplo balde de tokens em HTTP, FTP e BitTorrent.
- **Arquivos compactados e automação pós-download:** pré-visualização e extração seletiva de ZIP, extração supervisionada com `7-Zip` / `NanaZip` / `PeaZip` dentro de Windows Job Objects testando senhas salvas apenas via stdin (falha rápida, limite de 64 tentativas), planejamento seguro de extração no local e exclusão para a Lixeira do Windows (`SHFileOperationW`).
- **Capturador de sites (*Site Grabber*):** rastreador BFS limitado com profundidade (1–5) e teto de páginas, extração de links HTML/CSS, propagação da URL base após redirecionamentos e defesas SSRF rígidas contra destinos privados, loopback ou multicast.
- **Antivírus e integridade:** verificação pós-download via Windows Defender (`MpCmdRun.exe`) com modo estrito (`av_strict_mode`), checagem SHA-256 via `BCrypt` e 13 alvos libFuzzer.
- **Controle remoto, envio por LAN, CLI e IA (MCP):** interface Web remota autenticada (`Bearer` / `Radium-Sig` em tempo constante), **Enviar para dispositivo** na rede local (`POST /api/v1/handoff` + beacon de descoberta UDP `RDM1`), aria2 JSON-RPC, servidor MCP stdio para assistentes de IA e CLI independente `radium-cli.exe` com parâmetros compatíveis com IDM (`/d /p /f /n /a /s /q`).
- **Recuperação de links expirados e espelhos:** se um link expirar, basta recapturá-lo no navegador e o Radium retoma a mesma tarefa a partir do novo link após confirmar que se trata do mesmo arquivo. URLs de espelhos extras são validadas por amostragem de conteúdo antes do uso.
- **Motor MEGA nativo:** downloads nativos de arquivos e pastas do MEGA com retomada — sem aba de navegador nem ferramentas externas.
- **Privacidade (sem telemetria):** o Radium não possui telemetria, analytics nem contas. Ele se comunica apenas com os hosts dos seus downloads, o resolvedor DNS escolhido e servidores de atualização/ferramentas quando solicitado.
- **Nota de roadmap:** pass-through do SponsorBlock, diálogo do capturador de links, seletor de temas, pareamento LAN, UX Debrid e ligação do menu de prévia no desktop (`IDM_CTX_PREVIEW_DOWNLOAD` → `DownloadController::GetPreviewUrl`) já estão conectados no código. *Hedged racing* (política testada, desativada em produção), regras completas por site na UI e despacho do `GalleryDownloader` seguem como planejados/parciais em [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md). TeraBox não é suportado.

<br>

<a id="light-and-dark-themes"></a>
## Temas claro e escuro

O Radium foi projetado sob medida para Windows 10 / 11 com suporte de primeira classe aos modos claro e escuro. Tanto em ambientes bem iluminados quanto em escritórios com pouca luz, toda a interface — tabelas, indicadores de progresso e janelas de configuração — se adapta com clareza.

<p align="center">
  <img src="../../docs/images/readme/radium-main-window-light.png" alt="Janela principal do Radium Download Manager em modo claro com visual Win32 nativo limpo" width="100%">
  <br>
  <sub><b>Interface em modo claro:</b> visual limpo para uso diurno com contraste adaptativo, controles arredondados e troca instantânea de tema.</sub>
</p>

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>☀️ Modo claro</h3>
      <ul>
        <li><b>Estética:</b> fundo branco moderno de alto contraste (<code>#FFFFFF</code>), superfícies neutras suaves (<code>#F5F7F9</code>) e divisórias discretas (<code>#E1E8ED</code>).</li>
        <li><b>Cor de destaque:</b> azul-celeste refinado (<code>#168BCB</code>) para seleção, foco e barras de progresso ativas.</li>
        <li><b>Tipografia:</b> texto em carvão profundo (<code>#202124</code>) e metadados secundários em ardósia (<code>#656B73</code>), atendendo às metas de legibilidade WCAG AAA.</li>
        <li><b>Tema nativo do Windows:</b> integração fluida aos controles de tema <code>Explorer</code> do Windows e sutis acentos translúcidos.</li>
      </ul>
    </td>
    <td width="50%" valign="top">
      <h3>🌙 Modo escuro</h3>
      <ul>
        <li><b>Estética:</b> fundo ardósia profundo (<code>#0F172A</code> / <code>#161618</code>) com superfícies azul-marinho elevadas (<code>#1E293B</code> / <code>#28282E</code>).</li>
        <li><b>Cor de destaque:</b> vermelho-coral assinatura (<code>#FF4757</code>) preservando a identidade visual clássica do Radium, junto aos selos de stream em violeta celestial (<code>#8B5CF6</code>).</li>
        <li><b>Tipografia:</b> texto branco suave (<code>#F8FAFC</code>) com rótulos secundários em cinza-ardósia (<code>#94A3B8</code>) para leitura confortável à noite.</li>
        <li><b>Tema nativo do Windows:</b> estilização completa <code>DarkMode_Explorer</code> com molduras escuras e iluminação sutil nas bordas.</li>
      </ul>
    </td>
  </tr>
</table>

### Troca dinâmica de temas, 10 predefinições WCAG-AA e detecção do sistema
- **10 predefinições integradas:** `Radium Dark`, `Radium Light`, `Classic Win32`, `High Contrast`, `Metro Blue`, `Fluent Slate`, `Emerald`, `Aero Glass`, `Nord` e `Solarized Dark` — todas verificadas para atingir contraste de texto **WCAG AA (`>= 4.5:1`)** tanto no fundo da janela quanto nas superfícies (`src/ui/design/theme_presets.hpp`).
- **Sincronização com o sistema (`system`):** monitora automaticamente o tema de aplicativos do Windows (`AppsUseLightTheme` no registro de Personalização). Ao alterar o tema do Windows, o Radium se ajusta na hora sem reiniciar.
- **Modos fixos e persistência:** fixe qualquer tema pela barra de ferramentas ou configurações; a escolha entra em vigor imediatamente e permanece salva após reiniciar.

<br>

<a id="multilingual-interface"></a>
## Interface multilíngue

O Radium foi construído desde a base para usuários do mundo todo. A internacionalização é integrada nativamente ao aplicativo Win32 usando catálogos no padrão ISO e recursos de tradução offline, sem depender da internet.

> [!NOTE]
> **Traduções do README vs. idiomas da interface:**
> Para manter o repositório limpo e fácil de manter, a documentação completa no GitHub é oferecida em **12 idiomas principais de README** (acessíveis pelo seletor no topo). Já o **aplicativo desktop Radium** traz catálogos nativos integrados para **24 idiomas e sistemas de escrita**!

### Principais recursos multilíngues
- **Troca rápida nas Configurações:** alterne o idioma na hora pela **Central de Configurações** (aba `General`) ou pelo atalho de idioma na barra lateral.
- **Sistemas de escrita nativos:** todos os idiomas aparecem em sua grafia autêntica (ex.: *日本語*, *한국어*, *العربية*, *Русский*) para facilitar a identificação imediata.
- **Troca instantânea e persistente:** mudar o idioma atualiza a interface dinamicamente e mantém a escolha entre reinicializações.
- **Detecção automática da localidade do sistema:** na primeira execução, o Radium consulta `GetUserDefaultLocaleName` para adotar automaticamente o idioma de exibição do Windows.
- **Offline e autocontido:** os textos são carregados de catálogos JSON locais (`translations/desktop.json`), com fallback para inglês em caso de chaves ausentes.
- **Fidelidade Unicode e de escrita:** pipeline Unicode nativo em ISO C++20 com UTF-8 interno e `std::wstring` nas fronteiras Win32, incluindo suporte a layout da direita para a esquerda (RTL) para árabe (`ar-SA`) e persa (`fa-IR`).

<br>

<a id="performance-benchmarks"></a>
## Benchmarks de desempenho

> **550.18 MiB/s de média e 574.62 de mediana contra 200.39 de média do IDM. 10/10 vitórias em loopback, 4/10 rodadas com pausas; o DP da taxa de transferência é 95.83 MiB/s (meta `<50 MiB/s` não atingida).**

Radium (**Candidato 1**: Experiment D + coleta fora de ordem de conclusões via `WaitForMultipleObjects`) vs. **Internet Download Manager (IDM)** em **10 rodadas pareadas alternadas** (`http://127.0.0.1:8080/test_2gb.bin`, arquivo virtual de **2 GiB / 2,147,483,648 bytes**, **8 conexões simultâneas**, com resfriamento de disco e Defender antes de cada rodada). A verificação byte a byte passou **10/10** em ambos os programas.

| Métrica | Radium (média / mediana) | IDM (média / mediana) | Dispersão Radium (DP / IIQ) | Observação |
| :--- | ---: | ---: | ---: | :--- |
| **Taxa de transferência (MiB/s)** | **550.18 / 574.62** | 200.39 / 202.77 | 95.83 / 103.48 | Mín. `349.34` · máx. `694.23` (DP `<50` não atingido) |
| **Tempo total (relógio, s)** | **4.03 / 3.74** | 16.76 / 15.54 | 0.86 / 0.81 | Transferência + junção (3.85 s + 0.18 s média) |
| **Tempo de junção (s)** | **0.18 / 0.19** | 6.40 / 5.73 | 0.08 / 0.08 | Commit em arquivo esparso único vs fusão de partes |
| **RAM de pico (MB)** | **41.78 / 41.97** | 44.70 / 44.97 | 0.57 / 0.47 | RAM média: `38.03 MB` vs `40.42 MB` |
| **Tempo exato de CPU (CPU·s)** | **6.65 / 6.95** | 14.33 / 14.06 | 0.55 / 0.78 | `user + system` via `psutil.cpu_times()` |

```mermaid
xychart-beta
    title "Taxa de transferência loopback pareada em 10 rodadas (MiB/s, 8 conexões, arquivo virtual 2 GiB)"
    x-axis ["R1", "R2*", "R3", "R4*", "R5*", "R6", "R7", "R8*", "R9", "R10"]
    y-axis "Taxa de transferência (MiB/s)" 0 --> 750
    bar [694.23, 484.38, 630.69, 494.00, 349.34, 588.40, 581.15, 506.79, 568.10, 604.77]
    line [224.34, 206.86, 182.61, 172.92, 176.10, 189.89, 199.57, 205.97, 226.17, 219.45]
```

<sub><i>Barras: Radium (Candidato 1) · Linha: IDM · <code>*</code> marca rodadas do Radium com ticks transitórios <code>&lt;50 MiB/s</code> (R2: 2, R4: 3, R5: 9, R8: 1; 15 ticks no total vs 42 no Experiment D, DP <code>163.91 → 95.83 MiB/s</code>). As rodadas sem pausas (n=6) tiveram média de <code>611.22 MiB/s</code> com DP de <code>46.03 MiB/s</code>; gravações Win32 puras sem buffer no mesmo SSD NVMe ainda apresentaram DP de <code>110.5 MiB/s</code> (<code>222.5–378.8 MiB/s</code>). Total de conexões HTTP abertas (máx. 8 simultâneas): Radium <code>11.70</code> média (<code>9–17</code>) vs IDM <code>13.00</code> média (<code>10–17</code>).</i></sub>

> **Ambiente de teste e metodologia**
> - **Hardware:** Intel Core i7-8565U (4C/8T) · 15.8 GiB RAM · SAMSUNG MZVLB512HAJQ-000H1 (NVMe SSD)
> - **SO:** Microsoft Windows 11 Pro Build 26300
> - **Harness:** `benchmarks/bench_server.py` (`--mode raw`, arquivo virtual de 2 GiB, buffer reutilizável de 1 MiB) · amostragem `psutil` a cada 250 ms · ordem alternada (`Radium→IDM` ímpares, `IDM→Radium` pares) · espera de resfriamento até escrita em disco `< 5 MB/s` e `MsMpEng.exe < 15%`.

- **WAN simulada (verificada em teste unitário):** `--rate-limit-mbps` em `bench_server.py` vale **por conexão**. Com **200 Mbps agregados** (`25 Mbps × 8 conexões = 23.84 MiB/s`, latência de 40 ms), o Candidato 1 atingiu **23.87 MiB/s (100.1%)**.
- **Status HTTPS público:** GitHub Releases HTTP 206 (`62,954,096` bytes) **aprovado** (`rc=0`, `34.80 s`, `1.73 MB/s`, rota externa variável). Hetzner, OVH, downloads HTTPS públicos simultâneos e pausa/retomada HTTPS pública seguem **não verificados** devido a falhas de host/rede no ambiente de testes.
- **Escopo:** esses resultados cobrem apenas o cenário de loopback local testado e não afirmam superioridade universal sobre o IDM em qualquer rede ou disco. Consulte [`benchmarks/RESULTS.md`](../../benchmarks/RESULTS.md) para a **tabela completa de 15 colunas por rodada** e análise das pausas, e [`benchmarks/bench_realworld.py`](../../benchmarks/bench_realworld.py) para rodar benchmarks HTTPS reais (**8 vs 128 conexões**).

<br>

<a id="high-performance-download-engine"></a>
## Motor de download de alto desempenho

O Radium implementa um motor HTTP/HTTPS segmentado concorrente *in-process* inspirado no [Brisk](https://github.com/BrisklyDev/brisk), aprimorado com uma política adaptativa de divisão por histerese.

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

1. **Sondagem prévia:** envia uma requisição de faixa de bytes para confirmar suporte a ranges, descobrir o tamanho do conteúdo e extrair o nome de arquivo sugerido pelo servidor.
2. **Escalonamento inicial:** abre uma conexão inicial. Se o servidor suportar faixas de bytes, novos workers de segmento escalam até o limite configurado (**padrão 8, desbloqueável até 128**).
3. **Roubo de trabalho adaptativo e divisão fina de cauda:** quando um worker termina sua faixa, divide o maior bloco restante usando **piso de divisão de `16 KiB`** e **janela máxima adaptativa de `64 MiB`** para eliminar segmentos retardatários no fim do download.
4. **Orçamento de escrita em dois níveis e `STALL_GAPS` adaptativo:** o `GlobalWriteBudget` mantém `32 MiB` estáveis e se expande dinamicamente até `256 MiB` (limitado pela folga de RAM do sistema) durante travamentos de `FlushFileBuffers` no NTFS via guarda RAII. Cada segmento acompanha `PauseForDiskWait` / `ResumeFromDiskWait` e recupera sockets mortos via `max(2000 ms, 4 × longest_gap_ms)` sem falsos disparos em discos lentos.
5. **Rollback de rejeições e retomada portátil `.radpart.json`:** respostas inválidas de subfaixa (`200 OK` / `416`) sofrem rollback limpo sem corrupção. Faixas concluídas podem ser retomadas em outras pastas ou PCs usando manifestos `<file>.part.radpart.json`.
6. **Commit atômico:** os segmentos gravam em um arquivo isolado `*.part` com armazenamento NTFS esparso (`FSCTL_SET_SPARSE`). Quando todos chegam a 100%, o arquivo é renomeado atomicamente para o destino final.

Veja [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) e [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) para o status atual de implementação e verificação.

<br>

<a id="bittorrent-downloads"></a>
## Downloads BitTorrent

O Radium conta com um motor **libtorrent-rasterbar (`2.1.3`)** dedicado e endurecido para arquivos `.torrent` locais e links magnet:

- **Pilha moderna completa de protocolos:** metadados magnet BEP 9, torrents BEP 52 v2/híbridos (`btmh`), transporte uTP, criptografia de protocolo MSE/PE (`prefer_rc4=false`), PEX, LSD, mapeamento de portas UPnP/NAT-PMP e IPv6.
- **Segurança e blindagem do motor:** impõe `validate_https_trackers`, `ssrf_mitigation` nativo do libtorrent 2.x, conexão única por IP (`allow_multiple_connections_per_ip=false`), `close_redundant_connections`, `strict_end_game_mode` e `no_atime_storage` para reduzir o churn de metadados no NTFS.
- **Aceleração de enxame e controles:** HTTP WebSeeds BEP 19 (`AddWebSeedsToTask`), normalização deduplicada de trackers (`http`/`https`/`udp`), limites de proporção e tempo de seed por torrent (`SeedPolicy`) e lista de bloqueio IP PeerGuardian P2P / CIDR em O(log N).
- **Árvore seletiva e streaming:** janela interativa exibindo toda a hierarquia para download seletivo, modo de prévia sequencial, criação de torrents e pastas monitoradas.
- **WebUI embutida e APIs de torrent:** interface Web escura sem dependências e segura contra XSS na porta `8463` com autenticação por código de pareamento, diagnóstico de enxame em tempo real (`/api/torrents/swarm`), alternância sequencial (`/api/torrents/sequential`), status do IPFilter (`/api/torrents/ipfilter/status`) e filtro de feeds RSS (`/api/torrents/rss/filter`).
- **Binário leve e endurecido:** compilado com ASLR, HighEntropyVA, DEP, Control Flow Guard imposto pelo SO (`/guard:cf`) e **Intel CET Hardware Shadow Stack (`/CETCOMPAT`)** em um executável Win32 nativo de **16.54 MB** (0 exportações PE, sem PDB distribuído).
- **Recuperação após falhas:** dados de retomada rápida, estado persistente de DHT e mapas de peças verificadas são salvos de forma limpa para retomada instantânea ao reiniciar.

Veja [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) e [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md).

<br>

<a id="adaptive-stream-pipeline"></a>
## Pipeline adaptativo de streams

Para mídia hospedada em HLS, DASH, YouTube ou galerias de imagens, o Radium combina um **worker de stream nativo em C++20 (compatível com `N_m3u8DL-RE`)** com execução supervisionada de `yt-dlp`, `FFmpeg` e `gallery-dl`:

- **Motor nativo HLS/DASH em C++20:** suporta `#EXT-X-BYTERANGE` (offset contínuo), `#EXT-X-DISCONTINUITY`, `#EXT-X-MAP` por segmento, **retomada por identidade de variante `VodProof`** (remove parâmetros efêmeros de assinatura para retomar com segurança URLs assinadas rotacionadas), cursor HLS ao vivo limitado a `[1s, 10s]`, `--skip-unavailable` e descriptografia `BCrypt` AES-128-CBC fail-closed.
- **Resiliência no YouTube e classificação inteligente:** descobre automaticamente `Deno > Node > Bun > QuickJS`, ativa `--remote-components ejs:github`, conecta provedores locais `bgutil` de PO-token, respeita TTLs reais `expire=` (margem de 60 s) e ranqueia formatos por HDR/DV, idioma/áudio original e compatibilidade de contêiner (fallback `MP4 → MKV`) com guardas de segurança `plain_id`.
- **Proxy de prévia e corte de clipes:** `StreamPrefetchHttpServer` em loopback autenticado por token com **leitura contínua de `.part` em disco**, **cache de blocos LRU de 32 MiB** e reescrita ao vivo `RewriteM3u8PlaylistUris()` — além de um cortador por faixa de bytes ISOBMFF `sidx` v0/v1 para downloads fMP4 recortados.
- **Pós-processamento e utilitários gerenciados:** capítulos automáticos, metadados de contêiner, miniaturas de capa, conversão somente áudio (`mp3`/`m4a`/`opus`/`flac`/`wav`), mesclagem de capítulos **SponsorBlock** `FFMETADATA1` por varredura com SHA-256 k-anônimo (com escape contra injeção) e verificação SHA-256 `BCrypt` das ferramentas com substituição atômica `.old-N` para executáveis bloqueados no Windows.
- **Sandboxing com Job Objects e zero vazamento de credenciais:** workers externos rodam dentro de Windows Job Objects (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) com arquivos temporários de credenciais protegidos por ACL e apagados ao encerrar.
- **Galerias de imagens:** adaptador supervisionado de `gallery-dl` com allowlist estrita `http`/`https` e terminação `--` contra injeção de flags.

Veja [`docs/SCOPE_LEDGER.md`](../SCOPE_LEDGER.md) e [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md) para o escopo atual do pipeline de streams.

Streams protegidos por DRM não são suportados; o Radium rejeita sinalizações DRM reconhecidas em vez de tentar descriptografá-las.

<br>

<a id="browser-integration"></a>
## Integração com o navegador

O Radium traz uma extensão Manifest V3 limpa e leve compatível com Google Chrome, Brave, Microsoft Edge e Mozilla Firefox.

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

- **Fail-open por prazo de captura e semântica de incerteza de entrega:** segura `onDeterminingFilename` no Chromium com um `deadline` RPC explícito para que o desktop nunca abra um diálogo atrasado. Diferencia `deliveryNotSent` (tentativa/fallback seguro) de `deliveryUncertain` (nunca duplica um download) com espera de 5 s quando o host está ausente.
- **Disciplina de cookies e privacidade:** delimita cookies CHIPS `partitionKey.topLevelSite`, repassa `storeId`/`incognito`, impõe `SameSite=Strict` e travas contra bloqueio de conta em sondas especulativas, coleta cabeçalhos `Set-Cookie` e preserva `content-type` com validação UTF-8 rígida em POST (ignora `multipart/*`).
- **Detecção profunda de mídia e captura em lote:** hooks no mundo `MAIN` + captura do corpo de manifestos por `Content-Type` (`mpegurl`/`dash+xml`), `AttributionLedger` (propriedade `lockedByMse`), RPC `video.lookup`/`video.poll` de opções de qualidade na página (seguro em aba privada) e `extractAllPageImages()` (percorre `<img>`, `srcset` e shadow DOMs abertos).
- **Zero exposição em localhost:** comunica-se exclusivamente via Native Messaging conectado a um Windows Named Pipe por usuário restrito por ACL (`\\.\pipe\Radium_IPC_<UserSID>`).
- **Resiliência a reinícios do Service Worker:** aguarda a restauração de `chrome.storage.session` antes de interceptar downloads e limpa registros finalizados via `chrome.downloads.onChanged`.

Veja [`docs/BROWSER_CAPTURE_PARITY.md`](../BROWSER_CAPTURE_PARITY.md) e [`docs/FIREFOX_PARITY.md`](../FIREFOX_PARITY.md).

<br>

<a id="under-the-hood"></a>
## Por baixo dos panos

```mermaid
flowchart TD
    Ext["Extensão de navegador<br><i>(Manifest V3)</i>"] -->|stdio| NMH["Native Messaging Host<br><code>radium-nmh.exe</code>"]
    NMH -->|Named Pipe<br><code>Radium_IPC_&lt;SID&gt;</code>| IPC["Servidor IPC<br><i>(JSON-RPC 2.0)</i>"]

    CLI["Interface CLI<br>modos de execução"] --> Ctrl
    IPC --> Ctrl["Download Controller<br><i>(Orquestrador central)</i>"]

    Ctrl <--> DB[("Banco SQLite 3<br><i>Modo WAL</i>")]
    Ctrl <--> UI["Interface desktop<br><i>(Win32 / GDI)</i>"]
    Ctrl --> Engine["Motor HTTP segmentado<br><i>(WinHTTP, faixas concorrentes)</i>"]
    Ctrl --> Torrent["libtorrent-rasterbar<br><i>(BEP 52 v2, DHT, PEX, uTP)</i>"]
    Ctrl --> WorkerMgr["Gerenciador de workers de stream<br><i>(Windows Job Object)</i>"]
    Torrent --> Disk

    WorkerMgr --> N_M3U8["N_m3u8DL-RE<br><i>Sondagem de streams</i>"]
    WorkerMgr --> FFMPEG["FFmpeg<br><i>Muxing e verificação</i>"]

    Engine --> Disk[("Armazenamento local<br><i>Commit atômico</i>")]
    WorkerMgr --> Disk
```

### Princípios centrais de arquitetura
- **Eficiência nativa:** compilado com MSVC 19.38+ (`/std:c++20`, `/permissive-`, `/W4`, `/WX`). Unicode em todo o fluxo com `std::wstring` nas fronteiras Win32 e UTF-8 internamente.
- **Isolamento de processos:** streaming de rede e muxing com FFmpeg rodam isolados fora do processo principal dentro de Windows Job Objects. Uma falha no decodificador nunca derruba o aplicativo nem corrompe downloads ativos.
- **Estado sem inconsistências:** progresso, offsets de bytes e partições de segmentos são gravados em tempo real no SQLite. Em caso de queda de energia, o Radium recupera o mapa de segmentos ao reiniciar.
- **Instância única via IPC Win32:** abrir `radium.exe` enquanto já existe uma instância em execução restaura automaticamente a janela existente para o primeiro plano.

Veja [`docs/ARCHITECTURE_BOUNDARIES.md`](../ARCHITECTURE_BOUNDARIES.md) e [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md).

<br>

## Compilando a partir do código-fonte

Para compilar o Radium a partir do código-fonte, use **Windows 10 / 11**, **Visual Studio 2022** (Desenvolvimento para desktop com C++) e **CMake 3.25 ou superior**:

```powershell
git clone --recursive https://github.com/alve33/Radium-Download-Manager.git
cd Radium-Download-Manager
# Requer VCPKG_ROOT apontando para uma instalação do vcpkg (dependências em vcpkg.json: libtorrent, curl[http2,ssl])
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

Os binários compilados serão gerados em `build/radium-x64/Release/`. Consulte [`CMakePresets.json`](../../CMakePresets.json) e [`docs/REPO_TRUTH.md`](../REPO_TRUTH.md#2-build-systems-inventory).

<br>

<a id="testing-and-verification"></a>
## Testes e verificação

O Radium é validado por suítes automatizadas em C++20 (unitárias, núcleo, adversariais e fuzzing) e testes JS da extensão de navegador:

| Suíte | Resultado verificado |
| :--- | :--- |
| `radium_unit_tests.exe` (incl. adversariais, paridade e suítes Fase 0/1 #97–#103) | **103 / 103 suítes PASSED** |
| `radium_core_tests.exe` (agendador, SQLite WAL, desempenho de layout, handoff especulativo) | **32 / 32 suítes PASSED** |
| `node tests/test_extension_detection.js` | **20 / 20 suítes (29 / 29 cenários extremos) PASSED** |
| Alvos libFuzzer (`.github/workflows/fuzz.yml`) | **14 alvos** |
| `scripts/check_wiring.py` gate de código morto e pontos de chamada (em CI) | **189 arquivos analisados (bloqueante no CI; 0 exceções)** |
| `scripts/check_translations.py` gate de paridade de traduções (em CI) | **24 idiomas × 40 chaves (0 ausentes, 0 sobrando, 0 divergências de placeholders)** |
| `scripts/check_docs_claims.py` gate de verificação documental (em CI) | **Verificado contra `docs/REPO_TRUTH.md` e `benchmarks/RESULTS.md`** |

```powershell
.\build\Release\radium_unit_tests.exe
.\build\Release\radium_core_tests.exe
node tests/test_extension_detection.js
```

O repositório inclui suítes de regressão em C++, extensão de navegador e integração. Consulte os documentos de auditoria e verificação:
- [Auditoria de verdade do repositório (REPO_TRUTH.md)](../REPO_TRUTH.md)
- [Registro de escopo (SCOPE_LEDGER.md)](../SCOPE_LEDGER.md)
- [Índice de documentação (INDEX.md)](../INDEX.md)
- [Workflow de release do Windows](https://github.com/alve33/Radium-Download-Manager/actions/workflows/windows-release.yml)

<br>

## Compatibilidade com servidores HTTP

O Radium usa downloads segmentados somente depois que o servidor confirma respostas de faixa válidas `206 Partial Content`. Quando o servidor não oferece suporte a ranges, ele utiliza uma única conexão. Se uma requisição de faixa posterior retornar `200 OK` ou dados de faixa inválidos, o Radium rejeita a resposta antes de gravá-la e devolve o trabalho não iniciado para continuidade segura. A retomada utiliza o progresso salvo e validadores remotos quando disponíveis; recursos alterados podem exigir reinício. O suporte depende do servidor e do recurso.

## Participe do beta

O Radium vem com **zero telemetria** — contamos com feedback real dos testadores beta para refinar casos extremos em diferentes provedores, CDNs e navegadores.

- **Discutir e compartilhar benchmarks:** [GitHub Discussions](https://github.com/alve33/Radium-Download-Manager/discussions)
- **Relatar um bug com diagnósticos:** no Radium, abra **Help → Report Bug with Diagnostics** para gerar um `.zip` de diagnóstico anonimizado (últimas 5.000 linhas de log, `host_policy.db` saneado e especificações do sistema) e abrir um [relatório de bug](https://github.com/alve33/Radium-Download-Manager/issues/new?template=bug_report.yml) pré-preenchido.

### O que precisamos testar agora
1. Execute o benchmark HTTPS real (TLS 1.3) comparando **8 vs 128 conexões** na sua internet:
   ```powershell
   python benchmarks/bench_realworld.py --rounds 3 --connections 8 128 --md-out realworld_report.md
   ```
2. Relate divisões tardias do `tail_policy`, falsas recuperações de `STALL_GAPS` ou regressões no limite de conexões específicas de um host informando o CDN/host e anexando o pacote de diagnóstico gerado.

<br>

## Contribuindo

Relatórios de bugs e pull requests bem focados são muito bem-vindos. Leia [CONTRIBUTING.md](../../CONTRIBUTING.md) e siga as diretrizes do repositório em [AGENTS.md](../../AGENTS.md).

<br>

<a id="license-and-credits"></a>
## Licença e créditos

O Radium Download Manager é um software de código aberto licenciado sob a **Licença Apache, Versão 2.0** ([Apache-2.0](../../LICENSE)).

### Componentes de terceiros
O Radium utiliza [N_m3u8DL-RE](https://github.com/nilaoda/N_m3u8DL-RE) (MIT), [FFmpeg](https://ffmpeg.org/) (LGPL), [Microsoft WIL](https://github.com/microsoft/wil) (MIT), [SQLite](https://www.sqlite.org/) (Domínio Público) e [nlohmann/json](https://github.com/nlohmann/json) (MIT). Consulte [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) e [`NOTICE`](../../NOTICE).

<br>

<p align="center">
  <sub>Radium Download Manager · Gerenciador de downloads nativo e de código aberto de alto desempenho para Windows.</sub><br>
  <sub>Desenvolvido em C++20 e Win32. Licenciado sob Apache-2.0.</sub>
</p>
