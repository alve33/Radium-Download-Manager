// SPDX-License-Identifier: Apache-2.0
#include "core/download_controller.hpp"
#include "core/detail/controller_helpers.hpp"
#include "brisk_engine/http_client.hpp"
#include "engine_stream/video_extractor.hpp"
#include "mega/mega_engine.h"
#include "mega/mega_url_parser.h"

#include "common/central_config.hpp"
#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"
#include "common/logger.hpp"
#include "common/path_sanitizer.hpp"
#include "common/settings_serializer.hpp"
#include "common/startup_diagnostic.hpp"
#include "platform/windows_integrations.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <iomanip>
#include <optional>
#include <set>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace radium {

void DownloadController::LoadPersistedSettingsLocked() {
    auto sres = m_store.GetSetting("app_settings", "");
    if (!sres.ok() || sres.value->empty()) return;
    try {
        auto val = json::Parse(*sres.value);
        m_settings.theme = val["theme"].as_string("system");
        m_settings.language = val["language"].as_string("en");
        const bool migrate_legacy_system_language = m_settings.language == "system";
        if (migrate_legacy_system_language) m_settings.language = "en";
        if (m_settings.theme == "dark") {
            m_settings.theme = "coral_dark";
        }
        m_settings.max_concurrent_tasks = std::clamp<uint32_t>(
            static_cast<uint32_t>(val["maxConcurrentTasks"].as_int64(m_cfg.max_concurrent_tasks)), 1u, 16u);
        m_settings.speed_limit_bps = static_cast<uint64_t>(val["speedLimitBps"].as_int64(m_cfg.global_speed_limit_bps));
        m_settings.default_connections_per_task = std::clamp<uint32_t>(
            static_cast<uint32_t>(val["defaultConnectionsPerTask"].as_int64(8)), 1u, 32u);
        std::string saved_dir = val["defaultDownloadDir"].as_string("");
        const bool saved_dir_user_selected = val["defaultDownloadDirUserSelected"].as_bool(false);
        bool migrate_legacy_download_default = false;
#ifdef _WIN32
        if (!saved_dir.empty() && !saved_dir_user_selected && std::getenv("RADIUM_DOWNLOAD_DIR") == nullptr) {
            auto saved_path = std::filesystem::path(saved_dir).lexically_normal();
            std::string leaf = PathSanitizer::PathToUtf8(saved_path.filename());
            std::string parent = PathSanitizer::PathToUtf8(saved_path.parent_path().filename());
            std::transform(leaf.begin(), leaf.end(), leaf.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            std::transform(parent.begin(), parent.end(), parent.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (leaf == "radium" && parent == "downloads") {
                saved_dir = PathSanitizer::GetDefaultDownloadsDir(PathSanitizer::GetExecutableDir()).string();
                migrate_legacy_download_default = true;
            }
        }
#endif
        if (!saved_dir.empty()) {
            m_settings.default_download_dir = saved_dir;
            m_cfg.default_download_dir = saved_dir;
        }
        m_settings.default_download_dir_user_selected = saved_dir_user_selected;
        m_settings.last_download_dir = val["lastDownloadDir"].as_string("");
        // Keep the legacy preference disabled; category inference remains internal.
        const auto stored_conflict = val["conflictPolicy"].as_string("auto_rename");
        const bool migrate_legacy_conflict_default = val["conflictPolicyVersion"].as_int64(0) < 1 && stored_conflict == "auto_rename";
        m_settings.conflict_policy = migrate_legacy_conflict_default
            ? ConflictPolicy::kPrompt : ConflictPolicyFromString(stored_conflict);
        m_settings.auto_start_downloads = val["autoStartDownloads"].as_bool(true);
        m_settings.stall_timeout_ms = std::clamp<int>(
            static_cast<int>(val["stallTimeoutMs"].as_int64(m_cfg.stall_timeout_ms)), 500, 60000);
        m_settings.min_split_bytes = std::clamp<uint64_t>(
            static_cast<uint64_t>(val["minSplitBytes"].as_int64(static_cast<int64_t>(m_cfg.min_split_bytes))),
            65536ULL, 10485760ULL);
        m_settings.browser_capture_enabled = val["browserCaptureEnabled"].as_bool(true);
        m_settings.min_capture_size_bytes = std::clamp<uint64_t>(
            static_cast<uint64_t>(val["minCaptureSizeBytes"].as_int64(1048576)),
            0ULL, 10737418240ULL);
        m_settings.close_to_tray = val["closeToTray"].as_bool(true);
        m_settings.start_minimized = val["startMinimized"].as_bool(false);
        m_settings.reduced_motion = val["reducedMotion"].as_bool(false);
        m_settings.show_completion_notification = val["showCompletionNotification"].as_bool(true);
        m_settings.av_strict_mode = val["avStrictMode"].as_bool(false);

        m_settings.proxy_mode = val["proxyMode"].as_string("system");
        m_settings.proxy_server = val["proxyServer"].as_string("");
        m_settings.proxy_bypass = val["proxyBypass"].as_string("");
        m_settings.proxy_username = val["proxyUsername"].as_string("");
        m_settings.proxy_password_encrypted = val["proxyPasswordEncrypted"].as_string("");
        m_settings.server_auth_username = val["serverAuthUsername"].as_string("");
        m_settings.server_auth_password_encrypted = val["serverAuthPasswordEncrypted"].as_string("");

        if (val.contains("customExtensionCategories") && val["customExtensionCategories"].is_object()) {
            m_settings.custom_extension_categories.clear();
            for (const auto& [k, v] : val["customExtensionCategories"].as_object()) {
                m_settings.custom_extension_categories[k] = v.as_string();
            }
        }
        if (val.contains("siteRules") && val["siteRules"].is_object()) {
            m_settings.site_rules.clear();
            for (const auto& [k, v] : val["siteRules"].as_object()) {
                m_settings.site_rules[k] = v.as_string();
            }
        }

        if (val.contains("tableColumnWidths")) {
            m_settings.table_column_widths = val["tableColumnWidths"].as_string();
        }
        m_settings.max_auto_retries = std::clamp<uint32_t>(
            static_cast<uint32_t>(val["maxAutoRetries"].as_int64(5)), 0u, 50u);
        m_settings.retry_interval_sec = std::clamp<uint32_t>(
            static_cast<uint32_t>(val["retryIntervalSec"].as_int64(15)), 1u, 3600u);
        m_settings.queue_completion_action = val["queueCompletionAction"].as_string("NONE");
        m_settings.enable_bot_check_fallback = val["enableBotCheckFallback"].as_bool(true);
        m_settings.mark_of_the_web = val["markOfTheWeb"].as_bool(true);
        m_settings.prevent_sleep = val["preventSleep"].as_bool(true);
        m_settings.run_at_login = val["runAtLogin"].as_bool(false);
        m_settings.monitor_clipboard = val["monitorClipboard"].as_bool(false);
        m_settings.show_drop_target = val["showDropTarget"].as_bool(false);
        m_settings.quota_max_mb = static_cast<uint64_t>(std::max<int64_t>(0, val["quotaMaxMb"].as_int64(0)));
        m_settings.quota_window_hours = std::clamp<uint32_t>(
            static_cast<uint32_t>(val["quotaWindowHours"].as_int64(24)), 1u, 8760u);
        m_settings.enable_category_subfolders = val["enableCategorySubfolders"].as_bool(false);
        m_settings.remote_control_enabled = val["remoteControlEnabled"].as_bool(false);
        m_settings.remote_control_allow_lan = val["remoteControlAllowLan"].as_bool(false);
        m_settings.remote_control_port = static_cast<uint16_t>(std::clamp<int64_t>(val["remoteControlPort"].as_int64(8463), 1024, 65535));
        m_settings.aria2_rpc_enabled = val["aria2RpcEnabled"].as_bool(false);
        m_settings.aria2_rpc_port = static_cast<uint16_t>(std::clamp<int64_t>(val["aria2RpcPort"].as_int64(6800), 1024, 65535));
        m_settings.aria2_rpc_secret = val["aria2RpcSecret"].as_string("");
        m_settings.cnl2_enabled = val["cnl2Enabled"].as_bool(false);
        m_settings.cnl2_port = static_cast<uint16_t>(std::clamp<int64_t>(val["cnl2Port"].as_int64(9666), 1024, 65535));
        m_settings.debrid_enabled = val["debridEnabled"].as_bool(false);
        m_settings.debrid_provider = static_cast<int>(std::clamp<int64_t>(val["debridProvider"].as_int64(0), 0, 4));
        m_settings.debrid_api_key_encrypted = val["debridApiKeyEncrypted"].as_string("");
        m_settings.clipboard_watch_relink = val["clipboardWatchRelink"].as_bool(false);
        m_settings.auto_refresh_origin_url = val["autoRefreshOriginUrl"].as_bool(true);
        m_settings.torrent_watch_enabled = val["torrentWatchEnabled"].as_bool(false);
        m_settings.torrent_watch_dir = val["torrentWatchDir"].as_string("");
        m_settings.torrent_max_seed_ratio_x100 = static_cast<uint32_t>(std::clamp<int64_t>(val["torrentMaxSeedRatioX100"].as_int64(0), 0, 10000));
        m_settings.torrent_max_seed_minutes = static_cast<uint32_t>(std::clamp<int64_t>(val["torrentMaxSeedMinutes"].as_int64(0), 0, 525600));
        m_settings.torrent_sequential_default = val["torrentSequentialDefault"].as_bool(false);
        m_settings.torrent_ip_blocklist_path = val["torrentIpBlocklistPath"].as_string("");
        m_settings.torrent_listen_port = static_cast<uint16_t>(std::clamp<int64_t>(val["torrentListenPort"].as_int64(6881), 0, 65535));
        m_settings.torrent_max_peers = static_cast<uint32_t>(std::clamp<int64_t>(val["torrentMaxPeers"].as_int64(64), 8, 1000));
        m_settings.torrent_global_upload_limit_bps = static_cast<uint64_t>(std::max<int64_t>(0, val["torrentGlobalUploadLimitBps"].as_int64(0)));
        {
            const std::string pt = val["torrentProxyType"].as_string("none");
            m_settings.torrent_proxy_type = (pt == "none" || pt == "socks5" || pt == "http") ? pt : "none";
        }
        m_settings.torrent_proxy_hostname = val["torrentProxyHostname"].as_string("");
        m_settings.torrent_proxy_port = static_cast<uint16_t>(std::clamp<int64_t>(val["torrentProxyPort"].as_int64(1080), 0, 65535));
        m_settings.torrent_proxy_username = val["torrentProxyUsername"].as_string("");
        m_settings.torrent_proxy_password_encrypted = val["torrentProxyPasswordEncrypted"].as_string("");
        m_settings.torrent_outgoing_interface = val["torrentOutgoingInterface"].as_string("");
        m_settings.torrent_anonymous_mode = val["torrentAnonymousMode"].as_bool(false);
        m_settings.torrent_skip_add_dialog = val["torrentSkipAddDialog"].as_bool(false);
        {
            const std::string sb = val["sponsorblockMode"].as_string("off");
            m_settings.sponsorblock_mode = (sb == "off" || sb == "mark" || sb == "skip") ? sb : "off";
        }
        m_settings.single_use_url_auto_detect = val["singleUseUrlAutoDetect"].as_bool(true);
        m_settings.tail_race_enabled = val["tailRaceEnabled"].as_bool(true);
        m_settings.theme_preset = val["themePreset"].as_string("coral_dark");

        if (migrate_legacy_conflict_default || migrate_legacy_download_default || migrate_legacy_system_language) SaveSettingsLocked();

        m_cfg.stall_timeout_ms = m_settings.stall_timeout_ms;
        m_cfg.min_split_bytes = m_settings.min_split_bytes;
        m_max_concurrent.store(m_settings.max_concurrent_tasks);
        m_global_speed_limit_bps.store(m_settings.speed_limit_bps);
    } catch (const std::exception&) {}
}

std::string SerializeAppSettings(const AppSettings& settings) {
    return core::SettingsSerializer::SerializeFull(settings);
}

Result<void> DownloadController::SaveSettingsLocked() {
    return m_store.SetSetting("app_settings", SerializeAppSettings(m_settings));
}


void DownloadController::PersistLoop() {
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_persist_cv.wait_for(lock, std::chrono::milliseconds(2000), [&]() {
                return m_stopping;
            });
        }
        FlushDirtyProgressOnce();
        std::lock_guard<std::mutex> mlk(m_mutex);
        if (m_stopping) {
            break;
        }
    }
    FlushDirtyProgressOnce();
}

void DownloadController::FlushDirtyProgressOnce() {
    {
        auto dirty_hp = brisk::policy::EndpointConcurrencyLimiter::ExportGlobalDirtyPolicies();
        if (!dirty_hp.empty()) {
            std::lock_guard<std::mutex> lock(m_mutex);
            (void)m_store.UpsertHostPolicies(dirty_hp);
        }
    }
    std::vector<TaskProgressRecord> batch;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_dirty_progress_ids.empty()) {
            return;
        }
        batch.reserve(m_dirty_progress_ids.size());
        for (const auto& tid : m_dirty_progress_ids) {
            auto it = m_tasks.find(tid);
            if (it == m_tasks.end() || m_deleted_tasks.count(tid)) {
                continue;
            }
            const auto& t = it->second;
            TaskProgressRecord rec;
            rec.task_id = t.task_id;
            rec.state = t.state;
            rec.downloaded_bytes = t.downloaded_bytes;
            rec.total_bytes = t.total_bytes;
            rec.range_supported = t.range_supported;
            rec.segments = t.segments;
            rec.error_code = t.error_code;
            rec.error_message = t.error_message;
            rec.part_path = t.part_path;
            rec.file_name = t.file_name;
            rec.etag = t.etag;
            rec.last_modified = t.last_modified;
            batch.push_back(std::move(rec));
        }
        m_dirty_progress_ids.clear();
    }
    if (!batch.empty()) {
        auto res = m_store.UpdateProgressBatch(batch);
        if (!res.ok()) {
            RADIUM_LOG_ERROR("PersistenceCoordinator",
                "UpdateProgressBatch failed (re-queuing " + std::to_string(batch.size()) +
                " tasks): " + (res.error ? res.error->message : "unknown"));
            std::lock_guard<std::mutex> lock(m_mutex);
            for (const auto& rec : batch) {
                m_dirty_progress_ids.insert(rec.task_id);
            }
        }
    }
}


DownloadController::ExtensionOnboardingState DownloadController::GetExtensionOnboardingState() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    ExtensionOnboardingState state;
    auto res = m_store.GetSetting("extension_onboarding", "{}");
    if (!res.ok() || res.value->empty()) return state;
    try {
        auto val = json::Parse(*res.value);
        if (!val.is_object()) return state;
        state.completed = val["completed"].as_bool(false);
        state.action = val["action"].as_string("");
        state.installed_version = val["installedVersion"].as_string("");
        state.installed_commit = val["installedCommit"].as_string("");
        state.install_dir = val["installDir"].as_string("");
    } catch (const std::exception&) {}
    return state;
}

bool DownloadController::ShouldShowExtensionOnboarding() const {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_tasks.empty()) {
            return false;
        }
    }
    return !GetExtensionOnboardingState().completed;
}

Result<void> DownloadController::MarkExtensionOnboardingDisplayed(const std::string& action) {
    std::lock_guard<std::mutex> lock(m_mutex);
    ExtensionOnboardingState state;
    if (auto res = m_store.GetSetting("extension_onboarding", "{}"); res.ok() && !res.value->empty()) {
        try {
            auto val = json::Parse(*res.value);
            if (val.is_object()) {
                state.completed = val["completed"].as_bool(false);
                state.action = val["action"].as_string("");
                state.installed_version = val["installedVersion"].as_string("");
                state.installed_commit = val["installedCommit"].as_string("");
                state.install_dir = val["installDir"].as_string("");
            }
        } catch (const std::exception&) {}
    }

    json::Value obj = json::Object{};
    obj["completed"] = true;
    obj["action"] = action.empty() ? state.action : action;
    obj["installedVersion"] = state.installed_version;
    obj["installedCommit"] = state.installed_commit;
    obj["installDir"] = state.install_dir;
    return m_store.SetSetting("extension_onboarding", obj.dump());
}

Result<void> DownloadController::RecordInstalledExtension(
    const std::string& version,
    const std::string& commit_sha,
    const std::string& install_dir) {
    std::lock_guard<std::mutex> lock(m_mutex);
    bool was_completed = true;
    std::string prev_action = "downloaded";
    if (auto res = m_store.GetSetting("extension_onboarding", "{}"); res.ok() && !res.value->empty()) {
        try {
            auto val = json::Parse(*res.value);
            if (val.is_object()) {
                was_completed = val["completed"].as_bool(true);
                std::string existing_action = val["action"].as_string("");
                if (!existing_action.empty()) prev_action = existing_action;
            }
        } catch (const std::exception&) {}
    }

    json::Value obj = json::Object{};
    obj["completed"] = was_completed;
    obj["action"] = prev_action;
    obj["installedVersion"] = version;
    obj["installedCommit"] = commit_sha;
    obj["installDir"] = install_dir;
    return m_store.SetSetting("extension_onboarding", obj.dump());
}


} // namespace radium
