# Debrid & Cloud Hoster Provider Interface

Radium resolves supported cloud/hoster links and cached magnets through a clean-room `DebridFeatureModule` (`src/core/features/feature_modules.hpp`) backed by `DebridManager`.

## Supported Providers
- Real-Debrid (`rest/1.0/user`)
- AllDebrid (`v4/user`)
- Premiumize (`api/account/info`)
- TorBox (`v1/api/user/me`)
- Mega-Debrid (`api.php?action=getUserData`)

## Matching & Security Rules
- **Exact parsed-host matching only** (`HostMatchesRegistrableDomain`): lookalike domains such as `evil-rapidgator.net`, `rapidgator.net.evil.com`, or URLs containing hoster names in path/query are rejected.
- **API keys at rest:** DPAPI-protected (`debrid_api_key_encrypted`). Never logged or written to exported task files.
- **Async & cancellable:** `AddTask()` returns immediately in `TaskState::kProbing` (`"Resolving via <provider>..."`). Worker threads hold a `std::shared_ptr<DebridFeatureModule::ResolverState>` and a per-task `std::shared_ptr<std::atomic<bool>>` cancel flag (never raw module pointers).
- **Explicit non-goals:** Radium does **not** ship TeraBox or captcha/login-wall scrapers. Unsupported hosters are reported honestly rather than failing silently.
