// SPDX-License-Identifier: Apache-2.0
#include "core/features/feature_modules.hpp"
#include "core/download_controller.hpp"
#include "common/logger.hpp"
#include "packs/specialized_packs.hpp"
#include "remote/remote_control.hpp"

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

bool DebridFeatureModule::CanHandleUrl(std::string_view url) const noexcept {
    if (!m_enabled || url.empty()) return false;
    if (url.rfind("magnet:?", 0) == 0) return !m_api_token.empty() || static_cast<bool>(m_mock_resolver);
    std::string s(url);
    static constexpr const char* kHosterDomains[] = {
        "real-debrid.com/", "alldebrid.com/", "premiumize.me/", "torbox.app/", "mega-debrid.eu/",
        "rapidgator.net/", "rg.to/", "1fichier.com/", "nitroflare.com/", "turbobit.net/",
        "uploaded.net/", "ul.to/", "katfile.com/", "ddownload.com/", "filefactory.com/",
        "alfafile.net/", "mexashare.com/", "megaup.net/", "mediafire.com/", "gofile.io/",
        "krakenfiles.com/", "sendspace.com/", "uptobox.com/", "keep2share.cc/", "k2s.cc/",
        "tezfiles.com/", "hitfile.net/"
    };
    for (const char* dom : kHosterDomains) {
        if (s.find(dom) != std::string::npos) return true;
    }
    return false;
}

bool DebridFeatureModule::ParseTaskUrl(std::string_view url, TaskModel& out_task) const {
    if (!CanHandleUrl(url)) return false;
    out_task.url = std::string(url);
    return true;
}

void DebridFeatureModule::ConfigureProvider(int provider_kind, std::string api_token) {
    m_provider_kind = provider_kind;
    m_api_token = std::move(api_token);
}

std::string DebridFeatureModule::ProviderDisplayName() const {
    switch (m_provider_kind) {
        case 0: return "Real-Debrid";
        case 1: return "AllDebrid";
        case 2: return "Premiumize";
        case 3: return "TorBox";
        case 4: return "Mega-Debrid";
        default: return "Debrid";
    }
}

void DebridFeatureModule::SetMockResolver(MockResolver fn) {
    m_mock_resolver = std::move(fn);
}

Result<std::string> DebridFeatureModule::ResolveUrl(
    const std::string& url,
    std::atomic<bool>& cancel_flag) const {
    if (m_mock_resolver) {
        return m_mock_resolver(url, cancel_flag);
    }
    if (m_api_token.empty()) {
        return Result<std::string>::Err("ERR_DEBRID_NO_TOKEN", "Debrid API token not configured");
    }
    const auto kind = static_cast<packs::DebridServiceKind>(m_provider_kind);
    auto unlocked = packs::DebridManager::UnlockLink(kind, m_api_token, url, cancel_flag);
    if (!unlocked.ok()) {
        return Result<std::string>::Err(
            unlocked.error ? unlocked.error->code : "ERR_DEBRID_UNLOCK",
            unlocked.error ? unlocked.error->message : "Failed to unlock link via DebridManager");
    }
    return Result<std::string>::Ok(unlocked.value->direct_url);
}

Result<std::string> DebridFeatureModule::ResolveMagnet(
    const std::string& magnet_url,
    std::atomic<bool>& cancel_flag) const {
    if (m_mock_resolver) {
        return m_mock_resolver(magnet_url, cancel_flag);
    }
    if (m_api_token.empty()) {
        return Result<std::string>::Err("ERR_DEBRID_NO_TOKEN", "Debrid API token not configured");
    }
    const auto kind = static_cast<packs::DebridServiceKind>(m_provider_kind);
    return packs::DebridManager::AddMagnet(kind, m_api_token, magnet_url, cancel_flag);
}

} // namespace radium::core
