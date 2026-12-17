// SPDX-License-Identifier: Apache-2.0
#include "core/features/feature_modules.hpp"
#include "core/download_controller.hpp"
#include "common/logger.hpp"
#include "packs/specialized_packs.hpp"
#include "remote/remote_control.hpp"

namespace radium::core {

RemoteControlFeatureModule::RemoteControlFeatureModule(
    DownloadController& controller, uint16_t port, std::string token, bool enabled)
    : m_controller(controller), m_port(port), m_token(std::move(token)), m_enabled(enabled) {}

RemoteControlFeatureModule::~RemoteControlFeatureModule() = default;

Result<void> RemoteControlFeatureModule::Initialize() {
    if (!m_enabled || m_port == 0) return Result<void>::Ok();
    m_server = std::make_unique<remote::RemoteControlServer>(m_controller);
    if (!m_server->Start(m_port)) {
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

Aria2RpcFeatureModule::Aria2RpcFeatureModule(
    DownloadController& controller, uint16_t port, std::string secret, bool enabled)
    : m_controller(controller), m_port(port), m_secret(std::move(secret)), m_enabled(enabled) {}

Aria2RpcFeatureModule::~Aria2RpcFeatureModule() = default;

Result<void> Aria2RpcFeatureModule::Initialize() {
    if (!m_enabled || m_port == 0) return Result<void>::Ok();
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

} // namespace radium::core
