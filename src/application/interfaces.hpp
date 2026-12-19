// SPDX-License-Identifier: Apache-2.0
// Radium Application Layer — Dependency Inversion Interfaces & Feature Lifecycle
// Depends only on Domain types; zero concrete Win32/SQLite/WinHTTP headers.
#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "common/types.hpp"

namespace radium::application {

using DownloadId = std::string;

struct DownloadMetadata {
    std::string file_name;
    uint64_t total_bytes{0};
    bool range_supported{false};
    std::string etag;
    std::string last_modified;
    std::string content_type;
};

struct DownloadRequest {
    std::string url;
    std::map<std::string, std::string> headers;
    std::map<std::string, std::string> auth_headers;
};

// Abstract engine contract for HTTP, FTP, Torrent, Stream, MEGA, TeraBox
class IDownloadEngine {
public:
    virtual ~IDownloadEngine() = default;
    virtual std::string_view Name() const noexcept = 0;
    virtual Result<DownloadMetadata> Inspect(const DownloadRequest& request) = 0;
    virtual Result<void> Start(const DownloadId& id) = 0;
    virtual Result<void> Pause(const DownloadId& id) = 0;
    virtual Result<void> Resume(const DownloadId& id) = 0;
    virtual Result<void> Cancel(const DownloadId& id) = 0;
};

// Abstract persistence contract (implemented by SqliteDownloadRepository)
class IDownloadRepository {
public:
    virtual ~IDownloadRepository() = default;
    virtual Result<void> Open(const std::filesystem::path& db_path) = 0;
    virtual void Close() = 0;
    virtual Result<void> UpsertTask(const TaskModel& task) = 0;
    virtual Result<void> UpsertTasksBatch(const std::vector<TaskModel>& tasks) = 0;
    virtual Result<std::optional<TaskModel>> GetTask(const std::string& task_id) = 0;
    virtual Result<std::vector<TaskModel>> ListTasks() = 0;
    virtual Result<void> DeleteTask(const std::string& task_id) = 0;
    virtual Result<void> UpsertQueue(const QueueConfig& queue) = 0;
    virtual Result<std::vector<QueueConfig>> ListQueues() = 0;
    virtual Result<void> SetSetting(const std::string& key, const std::string& value) = 0;
    virtual Result<std::string> GetSetting(const std::string& key, const std::string& default_value = "") = 0;
};

// Abstract platform operations (implemented by WindowsPlatformServices)
class IPlatformServices {
public:
    virtual ~IPlatformServices() = default;
    virtual void TriggerSystemShutdown() = 0;
    virtual void TriggerSystemSleep() = 0;
    virtual bool IsElevatedOrAdmin() const = 0;
};

// Unified lifecycle interface for optional/pluggable feature modules
// (RemoteControlServer, Aria2RpcServer, Cnl2Server, DebridManager, SpecializedUrlPacks)
struct FeaturePackDescriptor {
    std::string id;
    std::string version{"1.0.0"};
    int priority{50};
    std::string settings_schema_json{"{}"};
    std::string card_template{"default"};
};

class IFeatureModule {
public:
    virtual ~IFeatureModule() = default;
    virtual std::string_view Name() const noexcept = 0;
    virtual bool IsEnabled() const noexcept = 0;
    virtual Result<void> Initialize() = 0;
    virtual void Shutdown() = 0;

    // GD3-inspired FeaturePack self-registration & URL routing hooks
    virtual FeaturePackDescriptor Descriptor() const {
        return FeaturePackDescriptor{std::string(Name()), "1.0.0", 50, "{}", "default"};
    }
    virtual bool CanHandleUrl(std::string_view /*url*/) const noexcept { return false; }
    virtual bool ParseTaskUrl(std::string_view /*url*/, TaskModel& /*out_task*/) const { return false; }
};

class FeatureRegistry {
public:
    void Register(std::unique_ptr<IFeatureModule> module) {
        if (module) {
            m_modules.push_back(std::move(module));
        }
    }

    Result<void> InitializeAll() {
        for (auto& mod : m_modules) {
            if (!mod->IsEnabled()) continue;
            auto res = mod->Initialize();
            if (!res.ok()) {
                return res;
            }
        }
        return Result<void>::Ok();
    }

    void ShutdownAll() {
        for (auto it = m_modules.rbegin(); it != m_modules.rend(); ++it) {
            (*it)->Shutdown();
        }
    }

    void Clear() {
        ShutdownAll();
        m_modules.clear();
    }

    const std::vector<std::unique_ptr<IFeatureModule>>& Modules() const noexcept {
        return m_modules;
    }

    const IFeatureModule* FindMatchingPack(std::string_view url) const {
        const IFeatureModule* best = nullptr;
        int best_prio = -1;
        for (const auto& mod : m_modules) {
            if (!mod->IsEnabled() || !mod->CanHandleUrl(url)) continue;
            const int prio = mod->Descriptor().priority;
            if (!best || prio > best_prio) {
                best = mod.get();
                best_prio = prio;
            }
        }
        return best;
    }

private:
    std::vector<std::unique_ptr<IFeatureModule>> m_modules;
};

} // namespace radium::application
