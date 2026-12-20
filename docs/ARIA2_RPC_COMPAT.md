# aria2 JSON-RPC 2.0 Compatibility Matrix

Radium exposes an opt-in, loopback-by-default aria2-compatible JSON-RPC 2.0 listener (`src/remote/remote_control.cpp`, default port `6800`, secret DPAPI-protected at rest).

## Supported Methods
- `aria2.addUri`
- `aria2.remove` / `aria2.forceRemove`
- `aria2.pause` / `aria2.forcePause` / `aria2.pauseAll` / `aria2.forcePauseAll`
- `aria2.unpause` / `aria2.unpauseAll`
- `aria2.tellStatus` / `aria2.tellActive` / `aria2.tellWaiting` / `aria2.tellStopped`
- `aria2.getUris` / `aria2.getFiles` / `aria2.getPeers` / `aria2.getServers`
- `aria2.getGlobalStat`
- `aria2.getOption` / `aria2.changeOption` / `aria2.getGlobalOption` / `aria2.changeGlobalOption`
- `aria2.purgeDownloadResult` / `aria2.removeDownloadResult`
- `aria2.getVersion` / `aria2.getSessionInfo` / `aria2.saveSession`

## Unsupported Methods (Explicit)
- `aria2.addTorrent` / `aria2.addMetalink` (add via Radium UI or `DownloadController::AddTask` with magnet/URL)
- `aria2.changePosition` / `aria2.changeUri`
- `aria2.shutdown` / `aria2.forceShutdown` (disabled for safety; close the app explicitly)
- WebSocket push notifications (`aria2.onDownload*` — snapshot diff helper exists in `src/remote/aria2_notify.hpp`, not yet exposed over a WebSocket server)
