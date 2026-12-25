// SPDX-License-Identifier: Apache-2.0
// Radium Application Layer — Feature Module Adapters
// Integrates RemoteControlServer, Aria2RpcServer, Cnl2Server, DebridManager,
// and SpecializedUrlPacks into DownloadController's lifecycle.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "application/interfaces.hpp"

namespace radium {
class DownloadController;
}

namespace radium::remote {
class RemoteControlServer;
class Aria2RpcServer;
}

namespace radium::packs {
class Cnl2Server;
}

namespace radium::core {

struct FeatureModuleConfig {
    bool enable_remote_control{false};
    bool remote_control_allow_lan{false};
    uint16_t remote_control_port{0};
    std::string remote_control_token;

    bool enable_aria2_rpc{false};
    uint16_t aria2_rpc_port{0};
    std::string aria2_rpc_secret;

    bool enable_cnl2{false};
    uint16_t cnl2_port{9666};

    bool enable_specialized_packs{true};
    bool enable_debrid{true};
};

class RemoteControlFeatureModule final : public application::IFeatureModule {
public:
    RemoteControlFeatureModule(DownloadController& controller, uint16_t port, std::string token, bool enabled, bool allow_lan = false);
    ~RemoteControlFeatureModule() override;

    std::string_view Name() const noexcept override { return "RemoteControlServer"; }
    bool IsEnabled() const noexcept override { return m_enabled; }
    Result<void> Initialize() override;
    void Shutdown() override;
    std::string GeneratePairingCode();
    bool RevokeDeviceById(const std::string& device_id, bool persist = true);
    bool ValidateToken(const std::string& token) const;
    bool IsRunning() const noexcept { return m_server != nullptr; }

private:
    DownloadController& m_controller;
    uint16_t m_port{0};
    std::string m_token;
    bool m_enabled{false};
    bool m_allow_lan{false};
    std::unique_ptr<remote::RemoteControlServer> m_server;
};

class Aria2RpcFeatureModule final : public application::IFeatureModule {
public:
    Aria2RpcFeatureModule(DownloadController& controller, uint16_t port, std::string secret, bool enabled);
    ~Aria2RpcFeatureModule() override;

    std::string_view Name() const noexcept override { return "Aria2RpcServer"; }
    bool IsEnabled() const noexcept override { return m_enabled; }
    Result<void> Initialize() override;
    void Shutdown() override;
    bool IsRunning() const noexcept { return m_server != nullptr; }

private:
    DownloadController& m_controller;
    uint16_t m_port{0};
    std::string m_secret;
    bool m_enabled{false};
    std::unique_ptr<remote::Aria2RpcServer> m_server;
};

class Cnl2FeatureModule final : public application::IFeatureModule {
public:
    Cnl2FeatureModule(DownloadController& controller, uint16_t port, bool enabled);
    ~Cnl2FeatureModule() override;

    std::string_view Name() const noexcept override { return "Cnl2Server"; }
    bool IsEnabled() const noexcept override { return m_enabled; }
    Result<void> Initialize() override;
    void Shutdown() override;
    bool IsRunning() const noexcept { return m_server != nullptr; }

private:
    DownloadController& m_controller;
    uint16_t m_port{9666};
    bool m_enabled{false};
    std::unique_ptr<packs::Cnl2Server> m_server;
};

class SpecializedPacksFeatureModule final : public application::IFeatureModule {
public:
    explicit SpecializedPacksFeatureModule(bool enabled) : m_enabled(enabled) {}

    std::string_view Name() const noexcept override { return "SpecializedUrlPacks"; }
    bool IsEnabled() const noexcept override { return m_enabled; }

    application::FeaturePackDescriptor Descriptor() const override {
        return application::FeaturePackDescriptor{
            "specialized_url_packs", "2.2.2", 80,
            R"({"enableDebrid":true,"enableMirrors":true})",
            "specialized_pack_card"
        };
    }
    bool CanHandleUrl(std::string_view url) const noexcept override;
    bool ParseTaskUrl(std::string_view url, TaskModel& out_task) const override;

    Result<void> Initialize() override {
        m_initialized.store(true);
        return Result<void>::Ok();
    }

    void Shutdown() override {
        m_initialized.store(false);
    }

    bool IsInitialized() const noexcept { return m_initialized.load(); }

private:
    bool m_enabled{true};
    std::atomic<bool> m_initialized{false};
};

struct DebridAccountStatus {
    std::string provider;
    std::string username;
    bool premium{false};
    int64_t premium_until_epoch_s{0};
    std::string premium_until_text;
    std::string quota_remaining_text;
    int64_t verified_at_epoch_s{0};

    std::string FormatSummary() const;
    std::string ToJson() const;
    static std::optional<DebridAccountStatus> FromJson(const std::string& json_str);
};

DebridAccountStatus ParseDebridAccountStatus(int provider_kind, const std::string& json_body, int64_t now_epoch_s);

class DebridFeatureModule final : public application::IFeatureModule {
public:
    explicit DebridFeatureModule(bool enabled) : m_enabled(enabled) {}

    std::string_view Name() const noexcept override { return "DebridManager"; }
    bool IsEnabled() const noexcept override { return m_enabled; }
    application::FeaturePackDescriptor Descriptor() const override {
        return application::FeaturePackDescriptor{
            "debrid_manager", "2.2.2", 70,
            R"({"providers":["realdebrid","alldebrid","premiumize","torbox","megadebrid"]})",
            "debrid_card"
        };
    }
    bool CanHandleUrl(std::string_view url) const noexcept override;
    bool ParseTaskUrl(std::string_view url, TaskModel& out_task) const override;
    void ConfigureProvider(int provider_kind, std::string api_token);
    std::string ProviderDisplayName() const;
    bool HasApiToken() const noexcept;
    using MockResolver = std::function<Result<std::string>(const std::string& url, std::atomic<bool>& cancel_flag)>;
    using MockAccountVerifier = std::function<Result<DebridAccountStatus>(std::atomic<bool>& cancel_flag)>;
    void SetMockResolver(MockResolver fn);
    void SetMockAccountVerifier(MockAccountVerifier fn);
    Result<std::string> ResolveUrl(const std::string& url, std::atomic<bool>& cancel_flag) const;
    Result<std::string> ResolveMagnet(const std::string& magnet_url, std::atomic<bool>& cancel_flag) const;
    Result<DebridAccountStatus> VerifyAccount(std::atomic<bool>& cancel_flag) const;

    // Shared ownership state so async resolver workers never hold a raw module pointer.
    struct ResolverState {
        mutable std::mutex mu;
        bool enabled{true};
        int provider_kind{0};
        std::string api_token;
        MockResolver mock_resolver;
        MockAccountVerifier mock_verifier;
    };
    std::shared_ptr<ResolverState> SharedState() const noexcept { return m_state; }
    static Result<std::string> ResolveWithState(const std::shared_ptr<ResolverState>& state,
                                                const std::string& url,
                                                bool is_magnet,
                                                std::atomic<bool>& cancel_flag);
    Result<void> Initialize() override {
        m_initialized.store(true);
        return Result<void>::Ok();
    }
    void Shutdown() override {
        m_initialized.store(false);
    }
    bool IsInitialized() const noexcept { return m_initialized.load(); }

private:
    bool m_enabled{true};
    std::atomic<bool> m_initialized{false};
    std::shared_ptr<ResolverState> m_state{std::make_shared<ResolverState>()};
};

} // namespace radium::core
