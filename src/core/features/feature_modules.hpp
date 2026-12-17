// SPDX-License-Identifier: Apache-2.0
// Radium Application Layer — Feature Module Adapters
// Integrates RemoteControlServer, Aria2RpcServer, Cnl2Server, DebridManager,
// and SpecializedUrlPacks into DownloadController's lifecycle.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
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
    RemoteControlFeatureModule(DownloadController& controller, uint16_t port, std::string token, bool enabled);
    ~RemoteControlFeatureModule() override;

    std::string_view Name() const noexcept override { return "RemoteControlServer"; }
    bool IsEnabled() const noexcept override { return m_enabled; }
    Result<void> Initialize() override;
    void Shutdown() override;

private:
    DownloadController& m_controller;
    uint16_t m_port{0};
    std::string m_token;
    bool m_enabled{false};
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

} // namespace radium::core
