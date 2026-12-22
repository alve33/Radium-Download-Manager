// SPDX-License-Identifier: Apache-2.0
#include "core/features/feature_modules.hpp"
#include "core/download_controller.hpp"
#include "brisk_engine/http_client.hpp"
#include "common/json_mini.hpp"
#include "common/logger.hpp"
#include "packs/specialized_packs.hpp"
#include "remote/remote_control.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <iomanip>
#include <sstream>

namespace radium::core {

RemoteControlFeatureModule::RemoteControlFeatureModule(
    DownloadController& controller, uint16_t port, std::string token, bool enabled, bool allow_lan)
    : m_controller(controller), m_port(port), m_token(std::move(token)), m_enabled(enabled), m_allow_lan(allow_lan) {}

RemoteControlFeatureModule::~RemoteControlFeatureModule() = default;

Result<void> RemoteControlFeatureModule::Initialize() {
    if (!m_enabled || m_port == 0) return Result<void>::Ok();
    m_server = std::make_unique<remote::RemoteControlServer>(m_controller);
    if (!m_token.empty()) {
        m_server->SetStaticToken(m_token);
    }
    auto persisted = m_controller.LoadPersistedPairedDevices();
    if (!persisted.empty()) {
        std::vector<remote::PairedDevice> devs;
        devs.reserve(persisted.size());
        for (const auto& p : persisted) {
            devs.push_back(remote::PairedDevice{p.token, p.name, p.paired_at_epoch_s});
        }
        m_server->ImportPairedDevices(devs);
    }
    if (!m_server->Start(m_port, m_allow_lan)) {
        m_server.reset();
        return Result<void>::Err(ErrorCategory::kNetwork, "ERR_REMOTE_BIND", "Failed to start RemoteControlServer");
    }
    return Result<void>::Ok();
}

void RemoteControlFeatureModule::Shutdown() {
    if (m_server) {
        m_server->Stop();
        m_server.reset();
    }
}

std::string RemoteControlFeatureModule::GeneratePairingCode() {
    if (!m_server) return {};
    return m_server->GeneratePairingCode();
}

bool RemoteControlFeatureModule::RevokeDeviceById(const std::string& device_id, bool persist) {
    if (!m_server) return false;
    return m_server->RevokeDeviceById(device_id, persist);
}

bool RemoteControlFeatureModule::ValidateToken(const std::string& token) const {
    if (!m_server) return false;
    return m_server->ValidateToken(token);
}

Aria2RpcFeatureModule::Aria2RpcFeatureModule(
    DownloadController& controller, uint16_t port, std::string secret, bool enabled)
    : m_controller(controller), m_port(port), m_secret(std::move(secret)), m_enabled(enabled) {}

Aria2RpcFeatureModule::~Aria2RpcFeatureModule() = default;

Result<void> Aria2RpcFeatureModule::Initialize() {
    if (!m_enabled || m_port == 0) return Result<void>::Ok();
    if (m_secret.empty()) {
        return Result<void>::Err(ErrorCategory::kSecurity, "ERR_ARIA2_NO_SECRET",
                                 "Aria2RpcServer requires a non-empty secret token");
    }
    m_server = std::make_unique<remote::Aria2RpcServer>(m_controller, m_secret);
    if (!m_server->Start(m_port)) {
        m_server.reset();
        return Result<void>::Err(ErrorCategory::kNetwork, "ERR_ARIA2_BIND", "Failed to start Aria2RpcServer");
    }
    return Result<void>::Ok();
}

void Aria2RpcFeatureModule::Shutdown() {
    if (m_server) {
        m_server->Stop();
        m_server.reset();
    }
}

Cnl2FeatureModule::Cnl2FeatureModule(DownloadController& controller, uint16_t port, bool enabled)
    : m_controller(controller), m_port(port), m_enabled(enabled) {}

Cnl2FeatureModule::~Cnl2FeatureModule() = default;

Result<void> Cnl2FeatureModule::Initialize() {
    if (!m_enabled || m_port == 0) return Result<void>::Ok();
    m_server = std::make_unique<packs::Cnl2Server>();
    bool started = m_server->Start(
        [this](const packs::Cnl2Package& pkg) {
            if (pkg.links.empty()) return false;
            auto res = m_controller.AddBatchTasks(pkg.links, pkg.source_site, {}, {});
            return res.ok();
        },
        m_port);
    if (!started) {
        RADIUM_LOG_WARN("Features", "Cnl2Server failed to bind port " + std::to_string(m_port));
        m_server.reset();
        return Result<void>::Err(ErrorCategory::kNetwork, "ERR_CNL2_BIND", "Failed to start Click'n'Load 2 listener");
    }
    return Result<void>::Ok();
}

void Cnl2FeatureModule::Shutdown() {
    if (m_server) {
        m_server->Stop();
        m_server.reset();
    }
}

bool SpecializedPacksFeatureModule::CanHandleUrl(std::string_view url) const noexcept {
    if (!m_enabled || url.empty()) return false;
    std::string s(url);
    return s.rfind("thunder://", 0) == 0 ||
           s.rfind("flashget://", 0) == 0 ||
           s.rfind("qqdl://", 0) == 0 ||
           packs::SpecializedUrlPacks::ParseArxivId(s).has_value() ||
           packs::SpecializedUrlPacks::ParseHuggingFaceUrl(s).has_value() ||
           packs::SpecializedUrlPacks::IsSupportedCloudHostUrl(s) ||
           s.find("github.com/") != std::string::npos;
}

bool SpecializedPacksFeatureModule::ParseTaskUrl(std::string_view url, TaskModel& out_task) const {
    if (!CanHandleUrl(url)) return false;
    std::string s(url);
    if (s.rfind("thunder://", 0) == 0 || s.rfind("flashget://", 0) == 0 || s.rfind("qqdl://", 0) == 0) {
        auto decoded = packs::SpecializedUrlPacks::DecodeWrappedLink(s);
        if (decoded.ok() && decoded.value && !decoded.value->empty()) {
            out_task.url = *decoded.value;
            return true;
        }
    }
    if (packs::SpecializedUrlPacks::IsSupportedCloudHostUrl(s)) {
        std::atomic<bool> cancel_flag{false};
        auto resolved = packs::SpecializedUrlPacks::ResolveCloudHostUrl(s, cancel_flag);
        if (resolved.ok() && resolved.value && !resolved.value->empty()) {
            out_task.url = *resolved.value;
            return true;
        }
    }
    out_task.url = s;
    return true;
}

namespace {
std::string ExtractLowerHost(std::string_view url) {
    std::string_view s = url;
    const auto scheme = s.find("://");
    if (scheme == std::string_view::npos) return {};
    s = s.substr(scheme + 3);
    const auto path_pos = s.find_first_of("/?#");
    if (path_pos != std::string_view::npos) s = s.substr(0, path_pos);
    const auto at_pos = s.rfind('@');
    if (at_pos != std::string_view::npos) s = s.substr(at_pos + 1);
    if (!s.empty() && s.front() == '[') {
        const auto br = s.find(']');
        if (br != std::string_view::npos) s = s.substr(0, br + 1);
    } else if (const auto colon = s.find(':'); colon != std::string_view::npos) {
        s = s.substr(0, colon);
    }
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool HostMatchesRegistrableDomain(std::string_view host, std::string_view domain) noexcept {
    if (host.empty() || domain.empty()) return false;
    if (host == domain) return true;
    return host.size() > domain.size() + 1 &&
           host[host.size() - domain.size() - 1] == '.' &&
           host.compare(host.size() - domain.size(), domain.size(), domain) == 0;
}
} // namespace

bool DebridFeatureModule::CanHandleUrl(std::string_view url) const noexcept {
    if (!m_enabled || url.empty()) return false;
    std::lock_guard<std::mutex> lk(m_state->mu);
    if (url.rfind("magnet:?", 0) == 0) {
        return !m_state->api_token.empty() || static_cast<bool>(m_state->mock_resolver);
    }
    const std::string host = ExtractLowerHost(url);
    if (host.empty()) return false;
    static constexpr std::string_view kHosterDomains[] = {
        "real-debrid.com", "alldebrid.com", "premiumize.me", "torbox.app", "mega-debrid.eu",
        "rapidgator.net", "rg.to", "1fichier.com", "nitroflare.com", "turbobit.net",
        "uploaded.net", "ul.to", "katfile.com", "ddownload.com", "filefactory.com",
        "alfafile.net", "mexashare.com", "megaup.net", "mediafire.com", "gofile.io",
        "krakenfiles.com", "sendspace.com", "uptobox.com", "keep2share.cc", "k2s.cc",
        "tezfiles.com", "hitfile.net"
    };
    for (const auto dom : kHosterDomains) {
        if (HostMatchesRegistrableDomain(host, dom)) return true;
    }
    return false;
}

bool DebridFeatureModule::ParseTaskUrl(std::string_view url, TaskModel& out_task) const {
    if (!CanHandleUrl(url)) return false;
    out_task.url = std::string(url);
    return true;
}

void DebridFeatureModule::ConfigureProvider(int provider_kind, std::string api_token) {
    std::lock_guard<std::mutex> lk(m_state->mu);
    m_state->enabled = m_enabled;
    m_state->provider_kind = provider_kind;
    m_state->api_token = std::move(api_token);
}

bool DebridFeatureModule::HasApiToken() const noexcept {
    std::lock_guard<std::mutex> lk(m_state->mu);
    return !m_state->api_token.empty();
}

std::string DebridFeatureModule::ProviderDisplayName() const {
    int kind = 0;
    {
        std::lock_guard<std::mutex> lk(m_state->mu);
        kind = m_state->provider_kind;
    }
    switch (kind) {
        case 0: return "Real-Debrid";
        case 1: return "AllDebrid";
        case 2: return "Premiumize";
        case 3: return "TorBox";
        case 4: return "Mega-Debrid";
        default: return "Debrid";
    }
}

void DebridFeatureModule::SetMockResolver(MockResolver fn) {
    std::lock_guard<std::mutex> lk(m_state->mu);
    m_state->mock_resolver = std::move(fn);
}

void DebridFeatureModule::SetMockAccountVerifier(MockAccountVerifier fn) {
    std::lock_guard<std::mutex> lk(m_state->mu);
    m_state->mock_verifier = std::move(fn);
}

Result<std::string> DebridFeatureModule::ResolveWithState(
    const std::shared_ptr<ResolverState>& state,
    const std::string& url,
    bool is_magnet,
    std::atomic<bool>& cancel_flag) {
    if (!state) {
        return Result<std::string>::Err("ERR_DEBRID_DISABLED", "Debrid resolver state unavailable");
    }
    MockResolver mock;
    std::string token;
    int kind_int = 0;
    bool enabled = false;
    {
        std::lock_guard<std::mutex> lk(state->mu);
        enabled = state->enabled;
        kind_int = state->provider_kind;
        token = state->api_token;
        mock = state->mock_resolver;
    }
    if (!enabled) {
        return Result<std::string>::Err("ERR_DEBRID_DISABLED", "Debrid module disabled");
    }
    if (mock) {
        return mock(url, cancel_flag);
    }
    if (token.empty()) {
        return Result<std::string>::Err("ERR_DEBRID_NO_TOKEN", "Debrid API token not configured");
    }
    const auto kind = static_cast<packs::DebridServiceKind>(kind_int);
    if (is_magnet) {
        return packs::DebridManager::AddMagnet(kind, token, url, cancel_flag);
    }
    auto unlocked = packs::DebridManager::UnlockLink(kind, token, url, cancel_flag);
    if (!unlocked.ok()) {
        return Result<std::string>::Err(
            unlocked.error ? unlocked.error->code : "ERR_DEBRID_UNLOCK",
            unlocked.error ? unlocked.error->message : "Failed to unlock link via DebridManager");
    }
    return Result<std::string>::Ok(unlocked.value->direct_url);
}

Result<std::string> DebridFeatureModule::ResolveUrl(
    const std::string& url,
    std::atomic<bool>& cancel_flag) const {
    return ResolveWithState(m_state, url, false, cancel_flag);
}

Result<std::string> DebridFeatureModule::ResolveMagnet(
    const std::string& magnet_url,
    std::atomic<bool>& cancel_flag) const {
    return ResolveWithState(m_state, magnet_url, true, cancel_flag);
}

namespace {
std::string FormatEpochUtcDate(int64_t epoch_s) {
    if (epoch_s <= 0) return {};
    std::time_t tt = static_cast<std::time_t>(epoch_s);
    std::tm tm_buf{};
#ifdef _WIN32
    gmtime_s(&tm_buf, &tt);
#else
    gmtime_r(&tt, &tm_buf);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%Y-%m-%d");
    return oss.str();
}
std::string ProviderNameFromKind(int kind) {
    switch (kind) {
        case 0: return "Real-Debrid";
        case 1: return "AllDebrid";
        case 2: return "Premiumize";
        case 3: return "TorBox";
        case 4: return "Mega-Debrid";
        default: return "Debrid";
    }
}
} // namespace

std::string DebridAccountStatus::FormatSummary() const {
    std::ostringstream oss;
    oss << (provider.empty() ? "Debrid" : provider) << ": ";
    if (!username.empty()) {
        oss << "user " << username << ", ";
    }
    if (premium) {
        oss << "premium";
        if (!premium_until_text.empty()) oss << " until " << premium_until_text;
    } else {
        oss << "free account";
    }
    if (!quota_remaining_text.empty()) {
        oss << " (" << quota_remaining_text << ")";
    }
    return oss.str();
}

std::string DebridAccountStatus::ToJson() const {
    json::Object o;
    o["provider"] = provider;
    o["username"] = username;
    o["premium"] = premium;
    o["premiumUntilEpochS"] = premium_until_epoch_s;
    o["premiumUntilText"] = premium_until_text;
    o["quotaRemainingText"] = quota_remaining_text;
    o["verifiedAtEpochS"] = verified_at_epoch_s;
    return json::Value(std::move(o)).dump();
}

std::optional<DebridAccountStatus> DebridAccountStatus::FromJson(const std::string& json_str) {
    if (json_str.empty()) return std::nullopt;
    json::Value v;
    try {
        v = json::Parse(json_str);
    } catch (const std::exception& ex) {
        RADIUM_LOG_WARN("Features", std::string("Failed to parse debrid account status JSON: ") + ex.what());
        return std::nullopt;
    }
    if (!v.is_object()) return std::nullopt;
    DebridAccountStatus st;
    st.provider = v["provider"].as_string();
    st.username = v["username"].as_string();
    st.premium = v["premium"].as_bool(false);
    st.premium_until_epoch_s = v["premiumUntilEpochS"].as_int64(0);
    st.premium_until_text = v["premiumUntilText"].as_string();
    st.quota_remaining_text = v["quotaRemainingText"].as_string();
    st.verified_at_epoch_s = v["verifiedAtEpochS"].as_int64(0);
    if (st.provider.empty()) return std::nullopt;
    return st;
}

DebridAccountStatus ParseDebridAccountStatus(int provider_kind, const std::string& json_body, int64_t now_epoch_s) {
    DebridAccountStatus st;
    st.provider = ProviderNameFromKind(provider_kind);
    st.verified_at_epoch_s = now_epoch_s;
    json::Value root;
    try {
        root = json::Parse(json_body);
    } catch (const std::exception& ex) {
        RADIUM_LOG_WARN("Features", std::string("Failed to parse debrid quota JSON: ") + ex.what());
        st.quota_remaining_text = "unparsed response";
        return st;
    }
    if (!root.is_object()) {
        st.quota_remaining_text = "unparsed response";
        return st;
    }

    switch (provider_kind) {
        case 0: { // Real-Debrid /rest/1.0/user
            st.username = root["username"].as_string();
            const std::string type = root["type"].as_string();
            const int64_t prem_sec = root["premium"].as_int64(0);
            st.premium = (type == "premium" || prem_sec > 0);
            const std::string exp = root["expiration"].as_string();
            if (exp.size() >= 10) {
                st.premium_until_text = exp.substr(0, 10);
            } else if (prem_sec > 0) {
                st.premium_until_epoch_s = now_epoch_s + prem_sec;
                st.premium_until_text = FormatEpochUtcDate(st.premium_until_epoch_s);
            }
            const int64_t pts = root["points"].as_int64(0);
            if (pts > 0) {
                st.quota_remaining_text = std::to_string(pts) + " fidelity pts";
            }
            break;
        }
        case 1: { // AllDebrid /v4/user
            const auto& user = (root.contains("data") && root["data"].is_object() &&
                                root["data"].contains("user") && root["data"]["user"].is_object())
                                   ? root["data"]["user"]
                                   : root;
            st.username = user["username"].as_string();
            st.premium = user["isPremium"].as_bool(false);
            st.premium_until_epoch_s = user["premiumUntil"].as_int64(0);
            if (st.premium_until_epoch_s > now_epoch_s) {
                st.premium_until_text = FormatEpochUtcDate(st.premium_until_epoch_s);
            } else if (st.premium_until_epoch_s > 0) {
                st.premium = false;
                st.premium_until_text = "expired " + FormatEpochUtcDate(st.premium_until_epoch_s);
            }
            const int64_t fp = user["fidelityPoints"].as_int64(0);
            if (fp > 0) {
                st.quota_remaining_text = std::to_string(fp) + " fidelity pts";
            }
            break;
        }
        case 2: { // Premiumize /api/account/info
            st.username = root["customer_id"].as_string();
            st.premium_until_epoch_s = root["premium_until"].as_int64(0);
            st.premium = (st.premium_until_epoch_s > now_epoch_s);
            if (st.premium_until_epoch_s > 0) {
                st.premium_until_text = FormatEpochUtcDate(st.premium_until_epoch_s);
            }
            const double space_gb = static_cast<double>(root["space_used"].as_int64(0)) / (1024.0 * 1024.0 * 1024.0);
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(1) << space_gb << " GB used";
            st.quota_remaining_text = oss.str();
            break;
        }
        case 3: { // TorBox /v1/api/user/me
            const auto& data = (root.contains("data") && root["data"].is_object()) ? root["data"] : root;
            st.username = data["email"].as_string();
            st.premium = data["is_subscribed"].as_bool(false) || data["plan"].as_int64(0) > 0;
            const std::string exp = data["premium_expires_at"].as_string();
            if (exp.size() >= 10) {
                st.premium_until_text = exp.substr(0, 10);
            }
            const int64_t plan = data["plan"].as_int64(0);
            st.quota_remaining_text = "plan " + std::to_string(plan);
            break;
        }
        case 4: { // Mega-Debrid getUserData
            st.username = root["username"].as_string();
            const int64_t vip_end = root["vip_end"].as_int64(0);
            st.premium_until_epoch_s = vip_end;
            st.premium = (vip_end > now_epoch_s);
            if (vip_end > 0) {
                st.premium_until_text = FormatEpochUtcDate(vip_end);
            }
            break;
        }
        default:
            break;
    }
    return st;
}

Result<DebridAccountStatus> DebridFeatureModule::VerifyAccount(std::atomic<bool>& cancel_flag) const {
    MockAccountVerifier mock;
    std::string token;
    int kind = 0;
    {
        std::lock_guard<std::mutex> lk(m_state->mu);
        mock = m_state->mock_verifier;
        token = m_state->api_token;
        kind = m_state->provider_kind;
    }
    if (mock) return mock(cancel_flag);
    if (token.empty()) {
        return Result<DebridAccountStatus>::Err("ERR_DEBRID_NO_TOKEN", "No Debrid API key configured.");
    }
    std::string endpoint;
    std::map<std::string, std::string> headers;
    switch (kind) {
        case 0:
            endpoint = "https://api.real-debrid.com/rest/1.0/user";
            headers["Authorization"] = "Bearer " + token;
            break;
        case 1:
            endpoint = "https://api.alldebrid.com/v4/user?agent=Radium";
            headers["Authorization"] = "Bearer " + token;
            break;
        case 2:
            endpoint = "https://www.premiumize.me/api/account/info?apikey=" + token;
            break;
        case 3:
            endpoint = "https://api.torbox.app/v1/api/user/me";
            headers["Authorization"] = "Bearer " + token;
            break;
        case 4:
            endpoint = "https://www.mega-debrid.eu/api.php?action=getUserData&token=" + token;
            break;
        default:
            return Result<DebridAccountStatus>::Err("ERR_DEBRID_PROVIDER", "Unsupported Debrid provider");
    }
    std::string body;
    int status_code = 0;
    auto res = brisk::HttpClient::PerformGet(
        endpoint, headers, 0, std::nullopt, 10000, false, cancel_flag,
        [&status_code](const brisk::HttpResponseMeta& meta) {
            status_code = meta.status_code;
            return true;
        },
        [&body](const uint8_t* data, size_t len) {
            if (body.size() < 16384) body.append(reinterpret_cast<const char*>(data), std::min<size_t>(len, 16384 - body.size()));
            return true;
        });
    if (!res.ok()) {
        return Result<DebridAccountStatus>::Err(
            res.error ? res.error->code : "ERR_DEBRID_NET",
            res.error ? res.error->message : "Account verification request failed");
    }
    if (status_code == 401 || status_code == 403) {
        return Result<DebridAccountStatus>::Err("ERR_DEBRID_AUTH", "Invalid or expired Debrid API key (HTTP " + std::to_string(status_code) + ")");
    }
    if (status_code == 429) {
        return Result<DebridAccountStatus>::Err("ERR_DEBRID_QUOTA", "Debrid rate limit / quota exceeded (HTTP 429)");
    }
    if (status_code < 200 || status_code >= 300) {
        return Result<DebridAccountStatus>::Err("ERR_DEBRID_HTTP", "Provider returned HTTP " + std::to_string(status_code));
    }
    const int64_t now_s = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    return Result<DebridAccountStatus>::Ok(ParseDebridAccountStatus(kind, body, now_s));
}

} // namespace radium::core
