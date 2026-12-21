# Plaintext Secret & Provenance Audit

**Date:** 19 December 2026

## Secrets at Rest (SQLite `settings` & tables)

| Field / Column | Storage | Protection Status |
| :--- | :--- | :--- |
| `aria2_rpc_secret` | `settings.app_settings` (`aria2RpcSecret`) | **DPAPI-protected** (`dpapi:<base64>`) with automatic migration from legacy plaintext inside `DownloadController::UpdateSettings()`. |
| `debrid_api_key_encrypted` | `settings.app_settings` (`debridApiKeyEncrypted`) | **DPAPI-protected** (`CryptoUtils::ProtectSecret`). |
| `proxy_password_encrypted` | `settings.app_settings` (`proxyPasswordEncrypted`) | **DPAPI-protected** field. |
| `server_auth_password_encrypted` | `settings.app_settings` (`serverAuthPasswordEncrypted`) | **DPAPI-protected** field. |
| `paired_devices.token_dpapi` | SQLite table `paired_devices` | **DPAPI-protected** (`dpapi:<base64>`), keyed by SHA-256 `device_id`. Raw tokens are never returned by `GET /api/devices`. |
| `.radpart.json` sidecar `url` | Download folder sidecar | **Allowlist-redacted inside `SerializeManifest()`**: strips `user:pass@` userinfo, `#fragment`, and all query parameters not on the safe allowlist. |
| `host_policy.host` | SQLite table `host_policy` | Hostname only — never full URL, path, query string, or credentials. |

## License / Provenance Status (Resolved)
- `src/packs/specialized_packs.hpp:1` — verified sole repo authorship (`sayedalve`), matches `specialized_packs.cpp` (`Apache-2.0`); header unified to `// SPDX-License-Identifier: Apache-2.0`.
- `src/remote/remote_control.hpp:1` — verified sole repo authorship (`sayedalve`), matches `remote_control.cpp` (`Apache-2.0`); header unified to `// SPDX-License-Identifier: Apache-2.0`.
- `src/ui/views/desktop_actions_controller.cpp:1` — already `// SPDX-License-Identifier: Apache-2.0`.
- Zero `GPL-3.0-or-later` SPDX headers remain under `src/`.
