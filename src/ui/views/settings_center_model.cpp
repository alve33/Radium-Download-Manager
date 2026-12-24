// SPDX-License-Identifier: Apache-2.0
#include "ui/win32_main_window.hpp"
#include "ui/design/win32_theme_helpers.hpp"
#include "ui/localization.hpp"
#include "ui/render_cache.hpp"
#include "ui/startup_log_dialog.hpp"
#include "ui/extension_setup_dialog.hpp"
#include "security/admin_check.hpp"
#include "common/startup_diagnostic.hpp"
#include "brisk_engine/http_client.hpp"
#include "common/central_config.hpp"
#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"
#include "common/logger.hpp"
#include "common/path_sanitizer.hpp"
#include "common/semver.hpp"
#include "common/version.hpp"
#include "core/extension_installer.hpp"
#include "core/features/feature_modules.hpp"
#include "core/update_manager.hpp"
#include "platform/windows_integrations.hpp"
#include "storage/import_export.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <regex>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

namespace radium::ui {

// -----------------------------------------------------------------------------
// Professional Download Manager Settings Center Implementation
// -----------------------------------------------------------------------------

void DesktopView::OpenSettingsCenter(SettingsCategory initial_category) {
    m_settings_center_open = true;
    m_anim.settings_open_start_ms = GetTickCount64();
    m_settings_category = initial_category;
    m_settings_scroll_offset = 0;
    m_draft_settings = m_controller.GetSettings();
    m_settings_validation_key.clear();
    m_settings_validation_error.clear();
    m_last_feedback_message = "Opened Settings Dialog";
}

void DesktopView::CloseSettingsCenter(bool revert_unsaved) {
    if (revert_unsaved) {
        RevertSettingsChanges();
    }
    m_settings_center_open = false;
    m_settings_scroll_offset = 0;
    m_settings_search_query.clear();
}

void DesktopView::SelectSettingsCategory(SettingsCategory category) {
    m_settings_category = category;
    m_settings_scroll_offset = 0;
    m_last_feedback_message = "Settings category: " + SettingsCategoryToLabel(category);
}

void DesktopView::ScrollSettingsBy(int delta_px) {
    auto sv = BuildSettingsCenterView();
    m_settings_scroll_offset = std::clamp(m_settings_scroll_offset + delta_px, 0, sv.max_scroll);
}

std::string DesktopView::SettingsCategoryToLabel(SettingsCategory category) {
    switch (category) {
        case SettingsCategory::kGeneral:             return GetLocalizationManager().Translate("General");
        case SettingsCategory::kDownloads:           return GetLocalizationManager().Translate("Downloads & Queue");
        case SettingsCategory::kSaveLocations:       return GetLocalizationManager().Translate("Save Locations");
        case SettingsCategory::kConnectionsAndSpeed: return GetLocalizationManager().Translate("Connections & Speed");
        case SettingsCategory::kBrowserIntegration:  return GetLocalizationManager().Translate("Browser Integration");
        case SettingsCategory::kNotifications:       return GetLocalizationManager().Translate("Notifications");
        case SettingsCategory::kIntegrations:        return GetLocalizationManager().Translate("Integrations");
        case SettingsCategory::kAboutAndDiagnostics: return GetLocalizationManager().Translate("About & Diagnostics");
        case SettingsCategory::kKeyboardShortcuts:   return GetLocalizationManager().Translate("Keyboard Shortcuts");
    }
    return GetLocalizationManager().Translate("General");
}

void DesktopView::SetSettingsSearchQuery(std::string query) {
    m_settings_search_query = std::move(query);
    m_settings_scroll_offset = 0;
}

void DesktopView::SetDraftSettings(const AppSettings& draft) {
    m_draft_settings = draft;
    auto v = ValidateSettingsInput(m_draft_settings);
    if (!v.ok()) {
        m_settings_validation_error = v.error->message;
    } else {
        m_settings_validation_key.clear();
        m_settings_validation_error.clear();
    }
}

bool DesktopView::HasUnsavedSettingsChanges() const {
    return m_draft_settings != m_controller.GetSettings();
}

Result<void> DesktopView::ValidateSettingsInput(const AppSettings& candidate) const {
    if (candidate.max_concurrent_tasks < 1 || candidate.max_concurrent_tasks > 16) {
        return Result<void>::Err("ERR_SETTINGS_CONCURRENT_RANGE", "Simultaneous downloads must be between 1 and 16.");
    }
    if (candidate.default_connections_per_task < 1 || candidate.default_connections_per_task > 128) {
        return Result<void>::Err("ERR_SETTINGS_CONNECTIONS_RANGE", "Default connections per task must be between 1 and 128.");
    }
    if (candidate.default_download_dir.empty()) {
        return Result<void>::Err("ERR_SETTINGS_EMPTY_SAVE_DIR", "Default download directory cannot be empty.");
    }
    for (char c : candidate.default_download_dir) {
        if (static_cast<unsigned char>(c) < 0x20) {
            return Result<void>::Err("ERR_SETTINGS_INVALID_SAVE_DIR", "Default download directory contains invalid control characters.");
        }
    }
    if (candidate.stall_timeout_ms < 500 || candidate.stall_timeout_ms > 60000) {
        return Result<void>::Err("ERR_SETTINGS_STALL_TIMEOUT", "Segment stall timeout must be between 500 ms and 60,000 ms.");
    }
    if (candidate.min_split_bytes < 65536ULL || candidate.min_split_bytes > 10485760ULL) {
        return Result<void>::Err("ERR_SETTINGS_MIN_SPLIT", "Minimum segment split size must be between 64 KiB and 10 MiB.");
    }
    if (candidate.min_capture_size_bytes > 10737418240ULL) {
        return Result<void>::Err("ERR_SETTINGS_CAPTURE_SIZE", "Minimum browser capture size cannot exceed 10 GiB.");
    }
    if (candidate.proxy_mode != "direct" && candidate.proxy_mode != "system" && candidate.proxy_mode != "manual") {
        return Result<void>::Err("ERR_SETTINGS_PROXY_MODE", "Proxy mode must be direct, system, or manual.");
    }
    if (candidate.proxy_mode == "manual" && candidate.proxy_server.empty()) {
        return Result<void>::Err("ERR_SETTINGS_PROXY_SERVER", "Enter a manual proxy host and port before selecting Manual proxy mode.");
    }
    return Result<void>::Ok();
}

Result<void> DesktopView::SetDraftSettingByKey(std::string_view key, std::string_view value_str) {
    auto parse_u64 = [](std::string_view sv, uint64_t& out) -> bool {
        if (sv.empty()) return false;
        std::string s(sv);
        char* endp = nullptr;
        long long v = std::strtoll(s.c_str(), &endp, 10);
        if (endp == s.c_str() || *endp != '\0' || v < 0) return false;
        out = static_cast<uint64_t>(v);
        return true;
    };
    auto parse_bool = [](std::string_view sv) -> bool {
        std::string l = ToLower(sv);
        return l == "true" || l == "1" || l == "yes" || l == "on" || l == "enabled";
    };

    m_settings_validation_key.clear();
    m_settings_validation_error.clear();

    if (key == "start_minimized") {
        m_draft_settings.start_minimized = parse_bool(value_str);
    } else if (key == "close_to_tray") {
        m_draft_settings.close_to_tray = parse_bool(value_str);
    } else if (key == "reduced_motion") {
        m_draft_settings.reduced_motion = parse_bool(value_str);
    } else if (key == "theme") {
        if (value_str != "system" && value_str != "light" && value_str != "dark") {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Choose System, Light, or Dark appearance.";
            return Result<void>::Err("ERR_SETTINGS_THEME", m_settings_validation_error);
        }
        m_draft_settings.theme = std::string(value_str);
    } else if (key == "language") {
        if (LocalizationManager::NormalizeLocale(value_str) != value_str) {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Choose one of the supported interface languages.";
            return Result<void>::Err("ERR_SETTINGS_LANGUAGE", m_settings_validation_error);
        }
        m_draft_settings.language = std::string(value_str);
    } else if (key == "max_concurrent_tasks") {
        uint64_t v = 0;
        if (!parse_u64(value_str, v) || v < 1 || v > 16) {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Simultaneous downloads must be an integer between 1 and 16.";
            return Result<void>::Err("ERR_SETTINGS_CONCURRENT_RANGE", m_settings_validation_error);
        }
        m_draft_settings.max_concurrent_tasks = static_cast<uint32_t>(v);
    } else if (key == "auto_start_downloads") {
        m_draft_settings.auto_start_downloads = parse_bool(value_str);
    } else if (key == "conflict_policy") {
        if (value_str != "prompt" && value_str != "auto_rename" && value_str != "overwrite" && value_str != "fail_if_exists") {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Choose a valid existing file conflict policy.";
            return Result<void>::Err("ERR_SETTINGS_CONFLICT_POLICY", m_settings_validation_error);
        }
        m_draft_settings.conflict_policy = ConflictPolicyFromString(std::string(value_str));
    } else if (key == "default_download_dir") {
        if (value_str.empty()) {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Default download directory cannot be empty.";
            return Result<void>::Err("ERR_SETTINGS_EMPTY_SAVE_DIR", m_settings_validation_error);
        }
        for (char c : value_str) {
            if (static_cast<unsigned char>(c) < 0x20) {
                m_settings_validation_key = std::string(key);
                m_settings_validation_error = "Default download directory contains invalid control characters.";
                return Result<void>::Err("ERR_SETTINGS_INVALID_SAVE_DIR", m_settings_validation_error);
            }
        }
        m_draft_settings.default_download_dir = std::string(value_str);
    } else if (key == "default_connections_per_task") {
        uint64_t v = 0;
        if (!parse_u64(value_str, v) || v < 1 || v > 128) {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Default connections per task must be between 1 and 128.";
            return Result<void>::Err("ERR_SETTINGS_CONNECTIONS_RANGE", m_settings_validation_error);
        }
        m_draft_settings.default_connections_per_task = static_cast<uint32_t>(v);
    } else if (key == "speed_limit_bps") {
        uint64_t v = 0;
        if (!parse_u64(value_str, v)) {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Global speed limit must be a non-negative byte/s rate (0 = Unlimited).";
            return Result<void>::Err("ERR_SETTINGS_SPEED_LIMIT", m_settings_validation_error);
        }
        m_draft_settings.speed_limit_bps = v;
    } else if (key == "stall_timeout_ms") {
        uint64_t v = 0;
        if (!parse_u64(value_str, v) || v < 500 || v > 60000) {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Segment stall timeout must be between 500 ms and 60,000 ms.";
            return Result<void>::Err("ERR_SETTINGS_STALL_TIMEOUT", m_settings_validation_error);
        }
        m_draft_settings.stall_timeout_ms = static_cast<int>(v);
    } else if (key == "min_split_bytes") {
        uint64_t v = 0;
        if (!parse_u64(value_str, v) || v < 65536ULL || v > 10485760ULL) {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Minimum segment split size must be between 65,536 B (64 KiB) and 10,485,760 B (10 MiB).";
            return Result<void>::Err("ERR_SETTINGS_MIN_SPLIT", m_settings_validation_error);
        }
        m_draft_settings.min_split_bytes = v;
    } else if (key == "browser_capture_enabled") {
        m_draft_settings.browser_capture_enabled = parse_bool(value_str);
    } else if (key == "min_capture_size_bytes") {
        uint64_t v = 0;
        if (!parse_u64(value_str, v) || v > 10737418240ULL) {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Minimum automatic capture size must be between 0 B and 10 GiB.";
            return Result<void>::Err("ERR_SETTINGS_CAPTURE_SIZE", m_settings_validation_error);
        }
        m_draft_settings.min_capture_size_bytes = v;
    } else if (key == "show_completion_notification") {
        m_draft_settings.show_completion_notification = parse_bool(value_str);
    } else if (key == "proxy_mode") {
        if (value_str != "direct" && value_str != "system" && value_str != "manual") {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Choose Direct, Windows System Proxy, or Manual Proxy.";
            return Result<void>::Err("ERR_SETTINGS_PROXY_MODE", m_settings_validation_error);
        }
        m_draft_settings.proxy_mode = std::string(value_str);
    } else if (key == "proxy_server") {
        for (char c : value_str) {
            if (static_cast<unsigned char>(c) < 0x20) {
                m_settings_validation_key = std::string(key);
                m_settings_validation_error = "Manual proxy address contains invalid control characters.";
                return Result<void>::Err("ERR_SETTINGS_PROXY_SERVER", m_settings_validation_error);
            }
        }
        m_draft_settings.proxy_server = std::string(value_str);
    } else if (key == "max_auto_retries") {
        uint64_t v = 0;
        if (!parse_u64(value_str, v) || v > 50) {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Maximum automatic retries must be between 0 and 50.";
            return Result<void>::Err("ERR_SETTINGS_RETRIES_RANGE", m_settings_validation_error);
        }
        m_draft_settings.max_auto_retries = static_cast<uint32_t>(v);
    } else if (key == "retry_interval_sec") {
        uint64_t v = 0;
        if (!parse_u64(value_str, v) || v < 1 || v > 600) {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Retry interval must be between 1 and 600 seconds.";
            return Result<void>::Err("ERR_SETTINGS_RETRY_INTERVAL", m_settings_validation_error);
        }
        m_draft_settings.retry_interval_sec = static_cast<uint32_t>(v);
    } else if (key == "queue_completion_action") {
        if (value_str != "NONE" && value_str != "SLEEP" && value_str != "SHUTDOWN") {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Queue post-completion action must be NONE, SLEEP, or SHUTDOWN.";
            return Result<void>::Err("ERR_SETTINGS_COMPLETION_ACTION", m_settings_validation_error);
        }
        m_draft_settings.queue_completion_action = std::string(value_str);
    } else if (key == "remote_control_enabled") {
        m_draft_settings.remote_control_enabled = parse_bool(value_str);
    } else if (key == "remote_control_allow_lan") {
        m_draft_settings.remote_control_allow_lan = parse_bool(value_str);
    } else if (key == "remote_control_port") {
        uint64_t v = 0;
        if (!parse_u64(value_str, v) || v < 1024 || v > 65535) {
            return Result<void>::Err("ERR_SETTINGS_PORT", "Port must be between 1024 and 65535");
        }
        m_draft_settings.remote_control_port = static_cast<uint16_t>(v);
    } else if (key == "aria2_rpc_enabled") {
        m_draft_settings.aria2_rpc_enabled = parse_bool(value_str);
    } else if (key == "aria2_rpc_port") {
        uint64_t v = 0;
        if (!parse_u64(value_str, v) || v < 1024 || v > 65535) {
            return Result<void>::Err("ERR_SETTINGS_PORT", "Port must be between 1024 and 65535");
        }
        m_draft_settings.aria2_rpc_port = static_cast<uint16_t>(v);
    } else if (key == "aria2_rpc_secret") {
        m_draft_settings.aria2_rpc_secret = std::string(value_str);
    } else if (key == "cnl2_enabled") {
        m_draft_settings.cnl2_enabled = parse_bool(value_str);
    } else if (key == "cnl2_port") {
        uint64_t v = 0;
        if (!parse_u64(value_str, v) || v < 1024 || v > 65535) {
            return Result<void>::Err("ERR_SETTINGS_PORT", "Port must be between 1024 and 65535");
        }
        m_draft_settings.cnl2_port = static_cast<uint16_t>(v);
    } else if (key == "debrid_enabled") {
        m_draft_settings.debrid_enabled = parse_bool(value_str);
    } else if (key == "debrid_provider") {
        uint64_t v = 0;
        if (parse_u64(value_str, v) && v <= 4) {
            m_draft_settings.debrid_provider = static_cast<int>(v);
        }
    } else if (key == "clipboard_watch_relink") {
        m_draft_settings.clipboard_watch_relink = parse_bool(value_str);
    } else if (key == "auto_refresh_origin_url") {
        m_draft_settings.auto_refresh_origin_url = parse_bool(value_str);
    } else if (key == "torrent_watch_enabled") {
        m_draft_settings.torrent_watch_enabled = parse_bool(value_str);
    } else if (key == "torrent_watch_dir") {
        m_draft_settings.torrent_watch_dir = std::string(value_str);
    } else if (key == "torrent_max_seed_ratio_x100") {
        uint64_t v = 0;
        if (parse_u64(value_str, v)) {
            m_draft_settings.torrent_max_seed_ratio_x100 = static_cast<uint32_t>(std::min<uint64_t>(v, 10000));
        }
    } else if (key == "torrent_max_seed_minutes") {
        uint64_t v = 0;
        if (parse_u64(value_str, v)) {
            m_draft_settings.torrent_max_seed_minutes = static_cast<uint32_t>(std::min<uint64_t>(v, 525600));
        }
    } else if (key == "torrent_sequential_default") {
        m_draft_settings.torrent_sequential_default = parse_bool(value_str);
    } else if (key == "torrent_ip_blocklist_path") {
        m_draft_settings.torrent_ip_blocklist_path = std::string(value_str);
    } else if (key == "torrent_listen_port") {
        uint64_t v = 0;
        if (parse_u64(value_str, v)) {
            m_draft_settings.torrent_listen_port = static_cast<uint16_t>(std::min<uint64_t>(v, 65535));
        }
    } else if (key == "torrent_max_peers") {
        uint64_t v = 0;
        if (parse_u64(value_str, v)) {
            m_draft_settings.torrent_max_peers = static_cast<uint32_t>(std::clamp<uint64_t>(v, 8, 1000));
        }
    } else if (key == "torrent_global_upload_limit_bps") {
        uint64_t v = 0;
        if (parse_u64(value_str, v)) {
            m_draft_settings.torrent_global_upload_limit_bps = v;
        }
    } else if (key == "torrent_proxy_type") {
        if (value_str != "none" && value_str != "socks5" && value_str != "http") {
            return Result<void>::Err("ERR_SETTINGS_PROXY_TYPE", "Torrent proxy type must be none, socks5, or http.");
        }
        m_draft_settings.torrent_proxy_type = std::string(value_str);
    } else if (key == "torrent_proxy_hostname") {
        m_draft_settings.torrent_proxy_hostname = std::string(value_str);
    } else if (key == "torrent_proxy_port") {
        uint64_t v = 0;
        if (parse_u64(value_str, v)) {
            m_draft_settings.torrent_proxy_port = static_cast<uint16_t>(std::min<uint64_t>(v, 65535));
        }
    } else if (key == "torrent_proxy_username") {
        m_draft_settings.torrent_proxy_username = std::string(value_str);
    } else if (key == "torrent_outgoing_interface") {
        m_draft_settings.torrent_outgoing_interface = std::string(value_str);
    } else if (key == "torrent_anonymous_mode") {
        m_draft_settings.torrent_anonymous_mode = parse_bool(value_str);
    } else if (key == "torrent_skip_add_dialog") {
        m_draft_settings.torrent_skip_add_dialog = parse_bool(value_str);
    } else if (key == "sponsorblock_mode") {
        if (value_str != "off" && value_str != "mark" && value_str != "skip") {
            return Result<void>::Err("ERR_SETTINGS_SPONSORBLOCK", "SponsorBlock mode must be off, mark, or skip.");
        }
        m_draft_settings.sponsorblock_mode = std::string(value_str);
    } else if (key == "single_use_url_auto_detect") {
        m_draft_settings.single_use_url_auto_detect = parse_bool(value_str);
    } else if (key == "tail_race_enabled") {
        m_draft_settings.tail_race_enabled = parse_bool(value_str);
    } else if (key == "theme_preset") {
        m_draft_settings.theme_preset = std::string(value_str);
    } else if (key == "prevent_sleep") {
        m_draft_settings.prevent_sleep = parse_bool(value_str);
    } else if (key == "monitor_clipboard") {
        m_draft_settings.monitor_clipboard = parse_bool(value_str);
    } else if (key == "enable_category_subfolders") {
        m_draft_settings.enable_category_subfolders = parse_bool(value_str);
    } else if (key == "mark_of_the_web") {
        m_draft_settings.mark_of_the_web = parse_bool(value_str);
    } else if (key == "av_strict_mode") {
        m_draft_settings.av_strict_mode = parse_bool(value_str);
    } else if (key == "enable_bot_check_fallback") {
        m_draft_settings.enable_bot_check_fallback = parse_bool(value_str);
    } else if (key == "quota_max_mb") {
        uint64_t v = 0;
        if (!parse_u64(value_str, v)) {
            m_settings_validation_key = std::string(key);
            m_settings_validation_error = "Daily download quota must be a non-negative integer (MiB).";
            return Result<void>::Err("ERR_SETTINGS_QUOTA", m_settings_validation_error);
        }
        m_draft_settings.quota_max_mb = v;
    } else {
        return Result<void>::Err("ERR_SETTINGS_UNKNOWN_KEY", "Unknown setting key: " + std::string(key));
    }

    return Result<void>::Ok();
}

Result<void> DesktopView::CycleOrToggleDraftSetting(std::string_view key) {
    if (key == "start_minimized") {
        m_draft_settings.start_minimized = !m_draft_settings.start_minimized;
    } else if (key == "close_to_tray") {
        m_draft_settings.close_to_tray = !m_draft_settings.close_to_tray;
    } else if (key == "reduced_motion") {
        m_draft_settings.reduced_motion = !m_draft_settings.reduced_motion;
    } else if (key == "max_concurrent_tasks") {
        uint32_t next = (m_draft_settings.max_concurrent_tasks >= 16) ? 1 : (m_draft_settings.max_concurrent_tasks + 1);
        m_draft_settings.max_concurrent_tasks = next;
    } else if (key == "auto_start_downloads") {
        m_draft_settings.auto_start_downloads = !m_draft_settings.auto_start_downloads;
    } else if (key == "conflict_policy") {
        if (m_draft_settings.conflict_policy == ConflictPolicy::kAutoRename) {
            m_draft_settings.conflict_policy = ConflictPolicy::kOverwrite;
        } else if (m_draft_settings.conflict_policy == ConflictPolicy::kOverwrite) {
            m_draft_settings.conflict_policy = ConflictPolicy::kFailIfExists;
        } else if (m_draft_settings.conflict_policy == ConflictPolicy::kFailIfExists) {
            m_draft_settings.conflict_policy = ConflictPolicy::kPrompt;
        } else {
            m_draft_settings.conflict_policy = ConflictPolicy::kAutoRename;
        }
    } else if (key == "default_connections_per_task") {
        const uint32_t presets[] = {1, 2, 4, 8, 16, 24, 32, 64, 128};
        constexpr size_t kPresetCount = sizeof(presets) / sizeof(presets[0]);
        uint32_t next = 8;
        for (size_t i = 0; i < kPresetCount; ++i) {
            if (m_draft_settings.default_connections_per_task == presets[i]) {
                next = presets[(i + 1) % kPresetCount];
                break;
            }
        }
        m_draft_settings.default_connections_per_task = next;
    } else if (key == "prevent_sleep") {
        m_draft_settings.prevent_sleep = !m_draft_settings.prevent_sleep;
    } else if (key == "monitor_clipboard") {
        m_draft_settings.monitor_clipboard = !m_draft_settings.monitor_clipboard;
    } else if (key == "enable_category_subfolders") {
        m_draft_settings.enable_category_subfolders = !m_draft_settings.enable_category_subfolders;
    } else if (key == "mark_of_the_web") {
        m_draft_settings.mark_of_the_web = !m_draft_settings.mark_of_the_web;
    } else if (key == "av_strict_mode") {
        m_draft_settings.av_strict_mode = !m_draft_settings.av_strict_mode;
    } else if (key == "enable_bot_check_fallback") {
        m_draft_settings.enable_bot_check_fallback = !m_draft_settings.enable_bot_check_fallback;
    } else if (key == "quota_max_mb") {
        const uint64_t qpresets[] = {0ULL, 1024ULL, 5120ULL, 10240ULL, 25600ULL, 51200ULL, 102400ULL};
        constexpr size_t kQCount = sizeof(qpresets) / sizeof(qpresets[0]);
        uint64_t next = 0ULL;
        for (size_t i = 0; i < kQCount; ++i) {
            if (m_draft_settings.quota_max_mb == qpresets[i]) {
                next = qpresets[(i + 1) % kQCount];
                break;
            }
        }
        m_draft_settings.quota_max_mb = next;
    } else if (key == "speed_limit_bps") {
        const uint64_t presets[] = {0ULL, 1048576ULL, 5242880ULL, 10485760ULL, 26214400ULL, 52428800ULL};
        uint64_t next = 0ULL;
        for (size_t i = 0; i < 6; ++i) {
            if (m_draft_settings.speed_limit_bps == presets[i]) {
                next = presets[(i + 1) % 6];
                break;
            }
        }
        m_draft_settings.speed_limit_bps = next;
    } else if (key == "stall_timeout_ms") {
        const int presets[] = {1500, 3000, 5000, 10000, 15000};
        int next = 3000;
        for (size_t i = 0; i < 5; ++i) {
            if (m_draft_settings.stall_timeout_ms == presets[i]) {
                next = presets[(i + 1) % 5];
                break;
            }
        }
        m_draft_settings.stall_timeout_ms = next;
    } else if (key == "min_split_bytes") {
        const uint64_t presets[] = {65536ULL, 131072ULL, 262144ULL, 524288ULL, 1048576ULL};
        uint64_t next = 131072ULL;
        for (size_t i = 0; i < 5; ++i) {
            if (m_draft_settings.min_split_bytes == presets[i]) {
                next = presets[(i + 1) % 5];
                break;
            }
        }
        m_draft_settings.min_split_bytes = next;
    } else if (key == "browser_capture_enabled") {
        m_draft_settings.browser_capture_enabled = !m_draft_settings.browser_capture_enabled;
    } else if (key == "min_capture_size_bytes") {
        const uint64_t presets[] = {0ULL, 262144ULL, 524288ULL, 1048576ULL, 5242880ULL, 10485760ULL};
        uint64_t next = 1048576ULL;
        for (size_t i = 0; i < 6; ++i) {
            if (m_draft_settings.min_capture_size_bytes == presets[i]) {
                next = presets[(i + 1) % 6];
                break;
            }
        }
        m_draft_settings.min_capture_size_bytes = next;
    } else if (key == "show_completion_notification") {
        m_draft_settings.show_completion_notification = !m_draft_settings.show_completion_notification;
    } else if (key == "proxy_mode") {
        if (m_draft_settings.proxy_mode == "direct") {
            m_draft_settings.proxy_mode = "system";
        } else if (m_draft_settings.proxy_mode == "system") {
            m_draft_settings.proxy_mode = "manual";
        } else {
            m_draft_settings.proxy_mode = "direct";
        }
    } else if (key == "queue_completion_action") {
        if (m_draft_settings.queue_completion_action == "NONE") {
            m_draft_settings.queue_completion_action = "SLEEP";
        } else if (m_draft_settings.queue_completion_action == "SLEEP") {
            m_draft_settings.queue_completion_action = "SHUTDOWN";
        } else {
            m_draft_settings.queue_completion_action = "NONE";
        }
    } else if (key == "max_auto_retries") {
        uint32_t next = (m_draft_settings.max_auto_retries >= 15) ? 0 : (m_draft_settings.max_auto_retries + 3);
        m_draft_settings.max_auto_retries = next;
    } else if (key == "retry_interval_sec") {
        const uint32_t presets[] = {5, 10, 15, 30, 60};
        uint32_t next = 15;
        for (size_t i = 0; i < 5; ++i) {
            if (m_draft_settings.retry_interval_sec == presets[i]) {
                next = presets[(i + 1) % 5];
                break;
            }
        }
        m_draft_settings.retry_interval_sec = next;
    } else if (key == "remote_control_enabled") {
        m_draft_settings.remote_control_enabled = !m_draft_settings.remote_control_enabled;
    } else if (key == "remote_control_allow_lan") {
        m_draft_settings.remote_control_allow_lan = !m_draft_settings.remote_control_allow_lan;
    } else if (key == "remote_control_port") {
        m_draft_settings.remote_control_port = (m_draft_settings.remote_control_port == 8463) ? 8464 : 8463;
    } else if (key == "aria2_rpc_enabled") {
        m_draft_settings.aria2_rpc_enabled = !m_draft_settings.aria2_rpc_enabled;
    } else if (key == "aria2_rpc_port") {
        m_draft_settings.aria2_rpc_port = (m_draft_settings.aria2_rpc_port == 6800) ? 6801 : 6800;
    } else if (key == "cnl2_enabled") {
        m_draft_settings.cnl2_enabled = !m_draft_settings.cnl2_enabled;
    } else if (key == "cnl2_port") {
        m_draft_settings.cnl2_port = (m_draft_settings.cnl2_port == 9666) ? 9667 : 9666;
    } else if (key == "debrid_enabled") {
        m_draft_settings.debrid_enabled = !m_draft_settings.debrid_enabled;
    } else if (key == "debrid_provider") {
        m_draft_settings.debrid_provider = (m_draft_settings.debrid_provider + 1) % 5;
    } else if (key == "clipboard_watch_relink") {
        m_draft_settings.clipboard_watch_relink = !m_draft_settings.clipboard_watch_relink;
    } else if (key == "auto_refresh_origin_url") {
        m_draft_settings.auto_refresh_origin_url = !m_draft_settings.auto_refresh_origin_url;
    } else if (key == "torrent_watch_enabled") {
        m_draft_settings.torrent_watch_enabled = !m_draft_settings.torrent_watch_enabled;
    } else if (key == "torrent_max_seed_ratio_x100") {
        const uint32_t presets[] = {0, 50, 100, 150, 200, 300};
        uint32_t next = 0;
        for (size_t i = 0; i < 6; ++i) {
            if (m_draft_settings.torrent_max_seed_ratio_x100 == presets[i]) {
                next = presets[(i + 1) % 6];
                break;
            }
        }
        m_draft_settings.torrent_max_seed_ratio_x100 = next;
    } else if (key == "torrent_max_seed_minutes") {
        const uint32_t presets[] = {0, 30, 60, 120, 360, 1440};
        uint32_t next = 0;
        for (size_t i = 0; i < 6; ++i) {
            if (m_draft_settings.torrent_max_seed_minutes == presets[i]) {
                next = presets[(i + 1) % 6];
                break;
            }
        }
        m_draft_settings.torrent_max_seed_minutes = next;
    } else if (key == "torrent_sequential_default") {
        m_draft_settings.torrent_sequential_default = !m_draft_settings.torrent_sequential_default;
    } else if (key == "torrent_ip_blocklist_path") {
        // Text path setting; clearing toggles off quickly if populated.
        if (!m_draft_settings.torrent_ip_blocklist_path.empty()) {
            m_draft_settings.torrent_ip_blocklist_path.clear();
        }
    } else if (key == "sponsorblock_mode") {
        if (m_draft_settings.sponsorblock_mode == "off") m_draft_settings.sponsorblock_mode = "mark";
        else if (m_draft_settings.sponsorblock_mode == "mark") m_draft_settings.sponsorblock_mode = "skip";
        else m_draft_settings.sponsorblock_mode = "off";
    } else if (key == "single_use_url_auto_detect") {
        m_draft_settings.single_use_url_auto_detect = !m_draft_settings.single_use_url_auto_detect;
    } else if (key == "tail_race_enabled") {
        m_draft_settings.tail_race_enabled = !m_draft_settings.tail_race_enabled;
    } else if (key == "theme_preset") {
        const auto& presets = themes::kThemePresets;
        size_t idx = 0;
        for (size_t i = 0; i < presets.size(); ++i) {
            if (m_draft_settings.theme_preset == presets[i].id) {
                idx = (i + 1) % presets.size();
                break;
            }
        }
        m_draft_settings.theme_preset = presets[idx].id;
    }
    m_settings_validation_key.clear();
    m_settings_validation_error.clear();
    return Result<void>::Ok();
}

Result<void> DesktopView::ApplySettingsChanges() {
    if (!m_settings_validation_error.empty()) {
        return Result<void>::Err("ERR_SETTINGS_INVALID", m_settings_validation_error);
    }
    auto val = ValidateSettingsInput(m_draft_settings);
    if (!val.ok()) {
        m_settings_validation_error = val.error->message;
        return val;
    }
    return ActionSaveSettings(m_draft_settings);
}

void DesktopView::RevertSettingsChanges() {
    m_draft_settings = m_controller.GetSettings();
    GetLocalizationManager().SetLocale(m_draft_settings.language);
#ifdef _WIN32
    if (m_hwnd) ApplyNativeWindowTheme(m_hwnd, m_palette);
#endif
    m_settings_validation_key.clear();
    m_settings_validation_error.clear();
    m_last_feedback_message = "Reverted unsaved settings changes";
}

std::vector<SettingItemView> DesktopView::BuildAllSettingItems() const {
    const auto saved = m_controller.GetSettings();
    const auto& s = m_draft_settings;
    std::string def_dir = PathSanitizer::GetDefaultDownloadsDir(PathSanitizer::GetExecutableDir()).string();
    const auto bstat = GetBrowserIntegrationStatus();

    std::vector<SettingItemView> items;
    auto add_item = [&](
        std::string key,
        SettingsCategory cat,
        std::string group,
        std::string label,
        std::string desc,
        SettingControlType ctrl,
        std::string val_txt,
        std::string def_txt,
        bool bool_val,
        bool modified,
        bool adv = false) {
        SettingItemView it;
        it.key = std::move(key);
        it.category = cat;
        it.group_title = GetLocalizationManager().Translate(group);
        it.label = GetLocalizationManager().Translate(label);
        it.description = GetLocalizationManager().Translate(desc);
        it.control_type = ctrl;
        it.value_text = GetLocalizationManager().Translate(val_txt);
        it.default_value_text = GetLocalizationManager().Translate(def_txt);
        it.bool_value = bool_val;
        it.is_modified = modified;
        it.is_advanced = adv;
        if (it.key == m_settings_validation_key) {
            it.validation_error = m_settings_validation_error;
        }
        items.push_back(std::move(it));
    };

    // 1. General
    const auto build_general = [&]() {
    add_item(
        "start_minimized", SettingsCategory::kGeneral, "Startup & Window Behavior",
        "Start Minimised to System Tray",
        "Launch Radium quietly in the system tray without opening the main window on startup.",
        SettingControlType::kToggleSwitch,
        s.start_minimized ? "Enabled" : "Disabled", "Disabled",
        s.start_minimized, s.start_minimized != saved.start_minimized);
    add_item(
        "close_to_tray", SettingsCategory::kGeneral, "Startup & Window Behavior",
        "Minimize to System Tray on Close",
        "Keep active downloads and browser IPC listening in the tray when closing the main window.",
        SettingControlType::kToggleSwitch,
        s.close_to_tray ? "Enabled" : "Disabled", "Enabled",
        s.close_to_tray, s.close_to_tray != saved.close_to_tray);
    add_item(
        "reduced_motion", SettingsCategory::kGeneral, "Interface & Accessibility",
        "Reduce UI Animations",
        "Disable smooth interface transitions and progress animations for accessibility.",
        SettingControlType::kToggleSwitch,
        s.reduced_motion ? "Reduced Motion" : "Standard Animations", "Standard Animations",
        s.reduced_motion, s.reduced_motion != saved.reduced_motion);
    const std::string theme_label = s.theme == "system" ? "System" : (s.theme == "light" ? "Light" : "Dark");
    add_item("theme", SettingsCategory::kGeneral, "Interface & Accessibility",
        "Appearance", "Choose System to follow Windows automatically, or select Light or Dark.",
        SettingControlType::kDropdown, theme_label, "System", false, s.theme != saved.theme);
    std::string lang_label = "System default";
    if (s.language != "system") {
        for (const auto& opt : LocalizationManager::Languages()) {
            if (opt.locale == s.language) {
                lang_label = opt.native_name;
                break;
            }
        }
    }
    add_item("language", SettingsCategory::kGeneral, "Interface & Accessibility",
        "Language", "Choose the display language for Radium Download Manager.",
        SettingControlType::kDropdown, lang_label, "System default", false, s.language != saved.language);
    add_item("prevent_sleep", SettingsCategory::kGeneral, "Startup & Window Behavior",
        "Prevent Sleep During Downloads",
        "Keep Windows awake while active downloads are in progress.",
        SettingControlType::kToggleSwitch,
        s.prevent_sleep ? "Enabled" : "Disabled", "Enabled",
        s.prevent_sleep, s.prevent_sleep != saved.prevent_sleep);
    add_item("monitor_clipboard", SettingsCategory::kGeneral, "Startup & Window Behavior",
        "Monitor Clipboard for Links",
        "Automatically detect downloadable URLs copied to the clipboard.",
        SettingControlType::kToggleSwitch,
        s.monitor_clipboard ? "Enabled" : "Disabled", "Disabled",
        s.monitor_clipboard, s.monitor_clipboard != saved.monitor_clipboard);
    };

    // 2. Downloads & Queue
    const auto build_downloads = [&]() {
    add_item(
        "max_concurrent_tasks", SettingsCategory::kDownloads, "Queue Concurrency",
        "Maximum Simultaneous Downloads",
        "Active HTTP and stream transfers allowed to run concurrently in the main queue (1–16).",
        SettingControlType::kDropdown,
        std::to_string(s.max_concurrent_tasks) + " tasks", "3 tasks",
        false, s.max_concurrent_tasks != saved.max_concurrent_tasks);
    add_item(
        "auto_start_downloads", SettingsCategory::kDownloads, "Default Task Behavior",
        "Start New Downloads Immediately",
        "Automatically begin transfer when a download or media stream is added from browser or clipboard.",
        SettingControlType::kToggleSwitch,
        s.auto_start_downloads ? "Enabled" : "Queued Paused", "Enabled",
        s.auto_start_downloads, s.auto_start_downloads != saved.auto_start_downloads);
    add_item(
        "conflict_policy", SettingsCategory::kDownloads, "Default Task Behavior",
        "Existing File Conflict Resolution",
        "Action taken when a completed download matches an existing filename in the destination folder.",
        SettingControlType::kDropdown,
        FormatConflictPolicyLabel(s.conflict_policy), FormatConflictPolicyLabel(ConflictPolicy::kPrompt),
        false, s.conflict_policy != saved.conflict_policy);
    add_item(
        "max_auto_retries", SettingsCategory::kDownloads, "Automation & Recovery",
        "Max Automatic Retries",
        "Number of automatic retries on transient network errors before marking failed (0–50).",
        SettingControlType::kDropdown,
        std::to_string(s.max_auto_retries) + " retries", "5 retries",
        false, s.max_auto_retries != saved.max_auto_retries);
    add_item(
        "retry_interval_sec", SettingsCategory::kDownloads, "Automation & Recovery",
        "Base Retry Interval",
        "Initial wait interval in seconds before retry attempt (with exponential backoff).",
        SettingControlType::kDropdown,
        std::to_string(s.retry_interval_sec) + " seconds", "15 seconds",
        false, s.retry_interval_sec != saved.retry_interval_sec);
    add_item(
        "queue_completion_action", SettingsCategory::kDownloads, "Automation & Recovery",
        "Queue Post-Completion Action",
        "System action taken when all active transfers finish (NONE, SLEEP, or SHUTDOWN).",
        SettingControlType::kDropdown,
        s.queue_completion_action, "NONE",
        false, s.queue_completion_action != saved.queue_completion_action);
    add_item(
        "mark_of_the_web", SettingsCategory::kDownloads, "Security & Safety",
        "Mark of the Web (SmartScreen)",
        "Attach Windows Zone.Identifier metadata to downloaded files for SmartScreen protection.",
        SettingControlType::kToggleSwitch,
        s.mark_of_the_web ? "Enabled" : "Disabled", "Enabled",
        s.mark_of_the_web, s.mark_of_the_web != saved.mark_of_the_web);
    add_item(
        "av_strict_mode", SettingsCategory::kDownloads, "Security & Safety",
        "Strict Antivirus Verification",
        "Fail a download if antivirus scanning errors or times out instead of marking it completed.",
        SettingControlType::kToggleSwitch,
        s.av_strict_mode ? "Enabled" : "Disabled", "Disabled",
        s.av_strict_mode, s.av_strict_mode != saved.av_strict_mode);
    };

    // 3. Save Locations
    const auto build_save_locations = [&]() {
    add_item(
        "default_download_dir", SettingsCategory::kSaveLocations, "Destination Folders",
        "Default Download Directory",
        "Base directory where completed files and muxed media containers are saved.",
        SettingControlType::kFolderSelector,
        s.default_download_dir, def_dir,
        false, s.default_download_dir != saved.default_download_dir);
    add_item(
        "enable_category_subfolders", SettingsCategory::kSaveLocations, "Destination Folders",
        "Organize into Category Subfolders",
        "Automatically save files into subfolders based on file type category.",
        SettingControlType::kToggleSwitch,
        s.enable_category_subfolders ? "Enabled" : "Disabled", "Disabled",
        s.enable_category_subfolders, s.enable_category_subfolders != saved.enable_category_subfolders);
    if (!s.site_rules.empty()) {
        add_item(
            "site_rules_count", SettingsCategory::kSaveLocations, "Site-Specific Rules",
            "Configured Domain Routing Rules",
            std::to_string(s.site_rules.size()) + " domain classification rules active in SQLite persistence store.",
            SettingControlType::kDiagnosticReadOnly,
            std::to_string(s.site_rules.size()) + " rules", "0 rules",
            false, false);
    }
    };

    // 4. Connections & Speed Limits
    const auto build_network = [&]() {
    add_item(
        "default_connections_per_task", SettingsCategory::kConnectionsAndSpeed, "Segmented HTTP Engine",
        "Default Connections per Task",
        "Maximum dynamic work-stealing HTTP range connections spawned per file transfer (1–128).",
        SettingControlType::kDropdown,
        std::to_string(s.default_connections_per_task) + " connections", "8 connections",
        false, s.default_connections_per_task != saved.default_connections_per_task);
    add_item(
        "speed_limit_bps", SettingsCategory::kConnectionsAndSpeed, "Bandwidth Throttling",
        "Global Download Speed Limit",
        "Cap aggregate transfer rate across active downloads (0 = Unlimited).",
        SettingControlType::kDropdown,
        FormatBandwidthLimit(s.speed_limit_bps), "Unlimited",
        false, s.speed_limit_bps != saved.speed_limit_bps);
    add_item(
        "quota_max_mb", SettingsCategory::kConnectionsAndSpeed, "Bandwidth Throttling",
        "Download Data Quota",
        "Pause new downloads once total downloaded data in the quota window reaches this limit (0 = Unlimited).",
        SettingControlType::kDropdown,
        s.quota_max_mb == 0 ? "Unlimited" : (std::to_string(s.quota_max_mb) + " MiB"), "Unlimited",
        false, s.quota_max_mb != saved.quota_max_mb);
    add_item(
        "enable_bot_check_fallback", SettingsCategory::kConnectionsAndSpeed, "Connection Policy",
        "Bot-Challenge Browser Impersonation",
        "Automatically retry 403/412 bot-challenge responses using browser TLS impersonation.",
        SettingControlType::kToggleSwitch,
        s.enable_bot_check_fallback ? "Enabled" : "Disabled", "Enabled",
        s.enable_bot_check_fallback, s.enable_bot_check_fallback != saved.enable_bot_check_fallback);
    add_item(
        "stall_timeout_ms", SettingsCategory::kConnectionsAndSpeed, "Advanced Transfer Tuning",
        "Segment Stall Timeout",
        "Inactivity threshold before resetting a stalled HTTP range connection (500–60,000 ms).",
        SettingControlType::kDropdown,
        std::to_string(s.stall_timeout_ms) + " ms", "3000 ms",
        false, s.stall_timeout_ms != saved.stall_timeout_ms, true);
    add_item(
        "min_split_bytes", SettingsCategory::kConnectionsAndSpeed, "Advanced Transfer Tuning",
        "Minimum Work-Stealing Split Size",
        "Smallest remaining byte range eligible for dynamic segment splitting (64 KiB – 10 MiB).",
        SettingControlType::kDropdown,
        FormatBytes(s.min_split_bytes), "128.0 KiB",
        false, s.min_split_bytes != saved.min_split_bytes, true);
    add_item(
        "proxy_mode", SettingsCategory::kConnectionsAndSpeed, "Proxy Configuration",
        "Proxy Connection Mode",
        "Network proxy mode for HTTP/HTTPS transfers (direct, system, manual).",
        SettingControlType::kDropdown,
        s.proxy_mode, "system",
        false, s.proxy_mode != saved.proxy_mode);
    add_item(
        "proxy_server", SettingsCategory::kConnectionsAndSpeed, "Proxy Configuration",
        "Manual Proxy Server",
        "Click to edit the HTTP(S) proxy host and port used by the Manual proxy mode.",
        SettingControlType::kActionButton,
        s.proxy_server.empty() ? "Set proxy" : s.proxy_server, "Not configured",
        false, s.proxy_server != saved.proxy_server);
    add_item(
        "proxy_bypass", SettingsCategory::kConnectionsAndSpeed, "Proxy Configuration",
        "Proxy Bypass List (diagnostic)",
        "Stored bypass pattern passed to the HTTP client; this value is read-only in Settings.",
        SettingControlType::kDiagnosticReadOnly,
        s.proxy_bypass.empty() ? "<local>" : s.proxy_bypass, "<local>",
        false, s.proxy_bypass != saved.proxy_bypass);
    add_item(
        "server_auth_username", SettingsCategory::kConnectionsAndSpeed, "Server & Proxy Authentication",
        "Configured HTTP Auth User (diagnostic)",
        "Stored default credential identity passed to HTTP requests; credential editing is not available here.",
        SettingControlType::kDiagnosticReadOnly,
        s.server_auth_username.empty() ? "(None)" : s.server_auth_username, "(None)",
        false, s.server_auth_username != saved.server_auth_username);
    };

    // 5. Browser Integration
    const auto build_browser = [&]() {
    add_item(
        "browser_capture_enabled", SettingsCategory::kBrowserIntegration, "Extension Capture & Interception",
        "Enable Browser Download & Media Capture",
        "Accept file downloads and HLS/DASH streams from the Radium Browser Extension (hold Alt when clicking a link to bypass).",
        SettingControlType::kToggleSwitch,
        s.browser_capture_enabled ? "Enabled" : "Paused", "Enabled",
        s.browser_capture_enabled, s.browser_capture_enabled != saved.browser_capture_enabled);
    add_item(
        "min_capture_size_bytes", SettingsCategory::kBrowserIntegration, "Extension Capture & Interception",
        "Minimum Automatic File Capture Size",
        "Minimum size threshold for size-based fallback download interception.",
        SettingControlType::kDropdown,
        FormatBytes(s.min_capture_size_bytes), "1.0 MiB",
        false, s.min_capture_size_bytes != saved.min_capture_size_bytes);
    const auto ext_onboarding = m_controller.GetExtensionOnboardingState();
    const auto ext_dir = radium::core::ExtensionInstaller::DefaultInstallDir(
        m_controller.GetConfig().state_db_path.parent_path());
    const auto ext_info = radium::core::ExtensionInstaller::InspectInstalledExtension(
        ext_dir, ext_onboarding.installed_commit);
    std::string ext_desc = ext_info.installed
        ? ("Installed v" + ext_info.version + " at: " + ext_info.install_dir.string())
        : ("Download the latest Radium browser extension from GitHub (" +
           std::string(radium::config::UpdateAndReleaseConfig::kGithubRepoUrl) + ").");
    add_item(
        "download_browser_extension", SettingsCategory::kBrowserIntegration, "Browser Extension Package",
        "Download or Update Browser Extension",
        ext_desc,
        SettingControlType::kActionButton,
        ext_info.installed ? ("Update (v" + ext_info.version + ")") : "Download", "",
        ext_info.installed, false);
    add_item(
        "ipc_endpoint_status", SettingsCategory::kBrowserIntegration, "Native Messaging & IPC Status",
        "Local IPC Endpoint (" + std::string(bstat.ipc_server_running ? "Listening" : "Offline") + ")",
        "Host ID: com.radium.downloadmanager  |  Endpoint: " + bstat.ipc_endpoint,
        SettingControlType::kDiagnosticReadOnly,
        bstat.ipc_server_running ? "Connected" : "Standby", "Connected",
        bstat.ipc_server_running, false);
    };

    // 7. Notifications
    const auto build_notifications = [&]() {
    add_item(
        "show_completion_notification", SettingsCategory::kNotifications, "System Tray Notifications",
        "Show Completion & Error Notifications",
        "Display a Windows system tray notification when a background download completes or fails.",
        SettingControlType::kToggleSwitch,
        s.show_completion_notification ? "Enabled" : "Muted", "Enabled",
        s.show_completion_notification, s.show_completion_notification != saved.show_completion_notification);
    };

    // 7b. Integrations & Remote (Remote Control, Aria2 RPC, Click'n'Load 2, Debrid)
    const auto build_integrations = [&]() {
    add_item(
        "remote_control_enabled", SettingsCategory::kBrowserIntegration, "Remote Control Server",
        "Enable Remote Control API",
        "Start the local Remote Control HTTP API (loopback by default unless LAN access is enabled).",
        SettingControlType::kToggleSwitch,
        s.remote_control_enabled ? "Enabled" : "Disabled", "Disabled",
        s.remote_control_enabled, s.remote_control_enabled != saved.remote_control_enabled);
    add_item(
        "remote_control_allow_lan", SettingsCategory::kBrowserIntegration, "Remote Control Server",
        "Allow LAN Connections (Opt-in)",
        std::string("Current bind: ") + (s.remote_control_allow_lan ? "0.0.0.0:" : "127.0.0.1:") +
            std::to_string(s.remote_control_port) +
            ". Enabling exposes Remote Control to your LAN; pairing/auth stays mandatory. Applies immediately.",
        SettingControlType::kToggleSwitch,
        s.remote_control_allow_lan ? "LAN Enabled" : "Loopback Only", "Loopback Only",
        s.remote_control_allow_lan, s.remote_control_allow_lan != saved.remote_control_allow_lan);
    add_item(
        "remote_control_port", SettingsCategory::kBrowserIntegration, "Remote Control Server",
        "Remote Control Port",
        "Loopback/LAN listening port for Remote Control (8463 or 8464).",
        SettingControlType::kNumericStepper,
        std::to_string(s.remote_control_port), "8463",
        false, s.remote_control_port != saved.remote_control_port);
    add_item(
        "remote_generate_pair_code", SettingsCategory::kBrowserIntegration, "Remote Control Server",
        "Generate 6-Digit Pairing Code",
        "Generate a 5-minute pairing code for a new Remote Control client.",
        SettingControlType::kActionButton,
        "Generate Code", "", false, false);
    add_item(
        "remote_manage_devices", SettingsCategory::kBrowserIntegration, "Remote Control Server",
        "Manage / Revoke Paired Devices",
        "View persisted paired devices and revoke a device token immediately.",
        SettingControlType::kActionButton,
        "Manage Devices", "", false, false);
    add_item(
        "aria2_rpc_enabled", SettingsCategory::kBrowserIntegration, "Aria2 JSON-RPC Server",
        "Enable Aria2 JSON-RPC Listener",
        "Expose an Aria2-compatible JSON-RPC 2.0 endpoint for external tools and browser scripts.",
        SettingControlType::kToggleSwitch,
        s.aria2_rpc_enabled ? "Enabled" : "Disabled", "Disabled",
        s.aria2_rpc_enabled, s.aria2_rpc_enabled != saved.aria2_rpc_enabled);
    add_item(
        "aria2_rpc_port", SettingsCategory::kBrowserIntegration, "Aria2 JSON-RPC Server",
        "Aria2 JSON-RPC Port",
        "Listening port for Aria2 JSON-RPC requests (default 6800).",
        SettingControlType::kNumericStepper,
        std::to_string(s.aria2_rpc_port), "6800",
        false, s.aria2_rpc_port != saved.aria2_rpc_port);
    add_item(
        "aria2_set_secret", SettingsCategory::kBrowserIntegration, "Aria2 JSON-RPC Server",
        "Configure Aria2 RPC Secret",
        "Set the token:<secret> authentication key required for Aria2 JSON-RPC calls (DPAPI-protected at rest).",
        SettingControlType::kActionButton,
        s.aria2_rpc_secret.empty() ? "Set Secret" : "Update Secret", "", false, false);
    std::string debrid_desc = "Verify your API key with the selected Debrid provider.";
    if (auto last_ds = m_controller.GetLastDebridAccountStatus(); last_ds.has_value()) {
        debrid_desc = "Last verified: " + last_ds->FormatSummary();
    }
    add_item(
        "debrid_test_connection", SettingsCategory::kBrowserIntegration, "Debrid Provider",
        "Test Debrid Connection",
        debrid_desc,
        SettingControlType::kActionButton,
        "Test Connection", "", false, false);
    add_item(
        "clipboard_watch_relink", SettingsCategory::kBrowserIntegration, "Expired-Link Recovery",
        "Offer Clipboard Relink for Waiting Tasks",
        "When a download waits for a refreshed link, offer to verify and reuse matching URLs copied to the clipboard.",
        SettingControlType::kToggleSwitch,
        s.clipboard_watch_relink ? "Enabled" : "Disabled", "Disabled",
        s.clipboard_watch_relink, s.clipboard_watch_relink != saved.clipboard_watch_relink);
    add_item(
        "auto_refresh_origin_url", SettingsCategory::kBrowserIntegration, "Expired-Link Recovery",
        "Auto-Refresh Expired Links from Origin",
        "Attempt rate-limited origin-page refresh using captured browser context before waiting for a manual link.",
        SettingControlType::kToggleSwitch,
        s.auto_refresh_origin_url ? "Enabled" : "Disabled", "Enabled",
        s.auto_refresh_origin_url, s.auto_refresh_origin_url != saved.auto_refresh_origin_url);
    add_item(
        "torrent_watch_enabled", SettingsCategory::kBrowserIntegration, "BitTorrent Policy",
        "Enable Torrent Watch Folder",
        "Auto-import .torrent files dropped into the configured watch folder.",
        SettingControlType::kToggleSwitch,
        s.torrent_watch_enabled ? "Enabled" : "Disabled", "Disabled",
        s.torrent_watch_enabled, s.torrent_watch_enabled != saved.torrent_watch_enabled);
    add_item(
        "torrent_max_seed_ratio_x100", SettingsCategory::kBrowserIntegration, "BitTorrent Policy",
        "Max Share Ratio (%)",
        "Stop seeding after reaching this share ratio (0 = unlimited, 200 = 2.00x).",
        SettingControlType::kNumericStepper,
        s.torrent_max_seed_ratio_x100 == 0 ? "Unlimited" : (std::to_string(s.torrent_max_seed_ratio_x100) + "%"), "Unlimited",
        false, s.torrent_max_seed_ratio_x100 != saved.torrent_max_seed_ratio_x100);
    add_item(
        "torrent_max_seed_minutes", SettingsCategory::kBrowserIntegration, "BitTorrent Policy",
        "Max Seed Time (minutes)",
        "Stop seeding after this duration (0 = unlimited).",
        SettingControlType::kNumericStepper,
        s.torrent_max_seed_minutes == 0 ? "Unlimited" : (std::to_string(s.torrent_max_seed_minutes) + " min"), "Unlimited",
        false, s.torrent_max_seed_minutes != saved.torrent_max_seed_minutes);
    add_item(
        "torrent_sequential_default", SettingsCategory::kBrowserIntegration, "BitTorrent Policy",
        "Default Sequential Torrent Mode",
        "Download torrent pieces in order by default for streaming preview while downloading.",
        SettingControlType::kToggleSwitch,
        s.torrent_sequential_default ? "Enabled" : "Disabled", "Disabled",
        s.torrent_sequential_default, s.torrent_sequential_default != saved.torrent_sequential_default);
    add_item(
        "torrent_ip_blocklist_path", SettingsCategory::kBrowserIntegration, "BitTorrent Policy",
        "IP Blocklist File Path",
        "Path to PeerGuardian P2P, eMule .dat, or CIDR IP blocklist loaded into the BitTorrent session.",
        SettingControlType::kFolderSelector,
        s.torrent_ip_blocklist_path, "",
        false, s.torrent_ip_blocklist_path != saved.torrent_ip_blocklist_path);
    add_item(
        "torrent_listen_port", SettingsCategory::kBrowserIntegration, "BitTorrent Networking",
        "Listen Port (0 = Random)",
        "TCP/uTP port for incoming BitTorrent connections. Set to 0 to let the OS assign a random port.",
        SettingControlType::kNumericStepper,
        s.torrent_listen_port == 0 ? "Random (0)" : std::to_string(s.torrent_listen_port), "6881",
        false, s.torrent_listen_port != saved.torrent_listen_port);
    add_item(
        "torrent_max_peers", SettingsCategory::kBrowserIntegration, "BitTorrent Networking",
        "Max Peers per Torrent",
        "Maximum concurrent peer connections allowed per active torrent (8 - 1000).",
        SettingControlType::kNumericStepper,
        std::to_string(s.torrent_max_peers), "64",
        false, s.torrent_max_peers != saved.torrent_max_peers);
    add_item(
        "torrent_global_upload_limit_bps", SettingsCategory::kBrowserIntegration, "BitTorrent Networking",
        "Global Upload Limit (B/s)",
        "Global BitTorrent upload rate limit in bytes/sec (0 = unlimited).",
        SettingControlType::kNumericStepper,
        s.torrent_global_upload_limit_bps == 0 ? "Unlimited" : std::to_string(s.torrent_global_upload_limit_bps), "Unlimited",
        false, s.torrent_global_upload_limit_bps != saved.torrent_global_upload_limit_bps);
    add_item(
        "torrent_proxy_type", SettingsCategory::kBrowserIntegration, "BitTorrent Networking",
        "Torrent Proxy Type",
        "Route BitTorrent peer and tracker traffic through a SOCKS5 or HTTP proxy (none, socks5, http).",
        SettingControlType::kDropdown,
        s.torrent_proxy_type, "none",
        false, s.torrent_proxy_type != saved.torrent_proxy_type);
    add_item(
        "torrent_proxy_hostname", SettingsCategory::kBrowserIntegration, "BitTorrent Networking",
        "Torrent Proxy Host",
        "Hostname or IP address of the BitTorrent proxy server.",
        SettingControlType::kFolderSelector,
        s.torrent_proxy_hostname, "",
        false, s.torrent_proxy_hostname != saved.torrent_proxy_hostname);
    add_item(
        "torrent_proxy_port", SettingsCategory::kBrowserIntegration, "BitTorrent Networking",
        "Torrent Proxy Port",
        "Port number of the BitTorrent proxy server.",
        SettingControlType::kNumericStepper,
        std::to_string(s.torrent_proxy_port), "1080",
        false, s.torrent_proxy_port != saved.torrent_proxy_port);
    add_item(
        "torrent_outgoing_interface", SettingsCategory::kBrowserIntegration, "BitTorrent Networking",
        "Network Interface Binding",
        "Optional VPN/network interface IP or name to bind BitTorrent traffic to (blank = all).",
        SettingControlType::kFolderSelector,
        s.torrent_outgoing_interface, "",
        false, s.torrent_outgoing_interface != saved.torrent_outgoing_interface);
    add_item(
        "torrent_anonymous_mode", SettingsCategory::kBrowserIntegration, "BitTorrent Networking",
        "Anonymous Mode (when proxied)",
        "Suppress client version/identifying headers and restrict direct connections when using a proxy.",
        SettingControlType::kToggleSwitch,
        s.torrent_anonymous_mode ? "Enabled" : "Disabled", "Disabled",
        s.torrent_anonymous_mode, s.torrent_anonymous_mode != saved.torrent_anonymous_mode);
    add_item(
        "torrent_skip_add_dialog", SettingsCategory::kBrowserIntegration, "BitTorrent Policy",
        "Skip Add Torrent Dialog",
        "Add new .torrent files immediately using the default/last save folder with all files selected.",
        SettingControlType::kToggleSwitch,
        s.torrent_skip_add_dialog ? "Enabled" : "Disabled", "Disabled",
        s.torrent_skip_add_dialog, s.torrent_skip_add_dialog != saved.torrent_skip_add_dialog);
    add_item(
        "sponsorblock_mode", SettingsCategory::kBrowserIntegration, "Video & Streams",
        "SponsorBlock Segments",
        "Handle sponsor segments on supported videos (off, mark as chapters, or skip during mux).",
        SettingControlType::kDropdown,
        s.sponsorblock_mode, "off",
        false, s.sponsorblock_mode != saved.sponsorblock_mode);
    add_item(
        "single_use_url_auto_detect", SettingsCategory::kBrowserIntegration, "Connection Policy",
        "Protect Single-Use Signed URLs",
        "Skip probe/HEAD requests for URLs with known single-use signature parameters so links are not burned.",
        SettingControlType::kToggleSwitch,
        s.single_use_url_auto_detect ? "Enabled" : "Disabled", "Enabled",
        s.single_use_url_auto_detect, s.single_use_url_auto_detect != saved.single_use_url_auto_detect);
    add_item(
        "tail_race_enabled", SettingsCategory::kBrowserIntegration, "Connection Policy",
        "Budgeted Hedged Tail Racing",
        "Allow a free worker to race the final stalled segment within a strict 2% / 4 MiB duplicate-byte budget.",
        SettingControlType::kToggleSwitch,
        s.tail_race_enabled ? "Enabled" : "Disabled", "Enabled",
        s.tail_race_enabled, s.tail_race_enabled != saved.tail_race_enabled);
    add_item(
        "theme_preset", SettingsCategory::kGeneral, "Interface & Accessibility",
        "Color Theme Preset",
        "Cycle through the 10 curated WCAG-AA color presets (applies to window chrome and palette).",
        SettingControlType::kDropdown,
        s.theme_preset, "coral_dark",
        false, s.theme_preset != saved.theme_preset);
    add_item(
        "clear_host_policies", SettingsCategory::kBrowserIntegration, "Connection Policy",
        "Clear Learned Host Limits",
        "Reset persisted per-host concurrency caps learned from previous server refusals.",
        SettingControlType::kActionButton,
        "Clear Limits", "", false, false);
    add_item(
        "cnl2_enabled", SettingsCategory::kBrowserIntegration, "Click'n'Load 2",
        "Enable Click'n'Load 2 Listener",
        "Listen on 127.0.0.1 for encrypted DLC/Click'n'Load 2 link packages.",
        SettingControlType::kToggleSwitch,
        s.cnl2_enabled ? "Enabled" : "Disabled", "Disabled",
        s.cnl2_enabled, s.cnl2_enabled != saved.cnl2_enabled);
    add_item(
        "cnl2_port", SettingsCategory::kBrowserIntegration, "Click'n'Load 2",
        "Click'n'Load 2 Port",
        "Listening port for Click'n'Load 2 requests (default 9666).",
        SettingControlType::kNumericStepper,
        std::to_string(s.cnl2_port), "9666",
        false, s.cnl2_port != saved.cnl2_port);
    const char* debrid_names[] = {"Real-Debrid", "AllDebrid", "Premiumize", "TorBox", "Mega-Debrid"};
    const std::string debrid_label = debrid_names[std::clamp(s.debrid_provider, 0, 4)];
    add_item(
        "debrid_enabled", SettingsCategory::kBrowserIntegration, "Debrid Providers",
        "Enable Debrid Link Resolution",
        "Unlock premium hoster links and cached magnets via your configured Debrid account.",
        SettingControlType::kToggleSwitch,
        s.debrid_enabled ? "Enabled" : "Disabled", "Disabled",
        s.debrid_enabled, s.debrid_enabled != saved.debrid_enabled);
    add_item(
        "debrid_provider", SettingsCategory::kBrowserIntegration, "Debrid Providers",
        "Active Debrid Provider",
        "Cycle between Real-Debrid, AllDebrid, Premiumize, TorBox, and Mega-Debrid.",
        SettingControlType::kNumericStepper,
        debrid_label, "Real-Debrid",
        false, s.debrid_provider != saved.debrid_provider);
    add_item(
        "debrid_set_key", SettingsCategory::kBrowserIntegration, "Debrid Providers",
        "Configure Debrid API Key",
        "Store an encrypted API key (Windows DPAPI) for the selected Debrid provider.",
        SettingControlType::kActionButton,
        s.debrid_api_key_encrypted.empty() ? "Set API Key" : "Key Saved", "", false, false);
    };

    // 8. Keyboard Shortcuts (read-only; shortcuts are not customizable)
    const auto build_shortcuts = [&]() {
    const auto add_shortcut = [&](std::string key, std::string action, std::string chord) {
        add_item(
            std::move(key), SettingsCategory::kKeyboardShortcuts, "Keyboard Shortcuts",
            std::move(action), "Supported application shortcut.",
            SettingControlType::kDiagnosticReadOnly, std::move(chord), "", false, false);
    };
    add_shortcut("shortcut_add_download", "Add a download", "Ctrl+N");
    add_shortcut("shortcut_open_settings", "Open Settings", "Ctrl+,");
    add_shortcut("shortcut_focus_search", "Focus download search", "Ctrl+K or Ctrl+F");
    add_shortcut("shortcut_pause_resume", "Pause or resume the selected task", "Space");
    add_shortcut("shortcut_retry", "Retry the selected task", "F5");
    add_shortcut("shortcut_open_file", "Open the selected completed file", "Enter");
    add_shortcut("shortcut_remove_task", "Open task removal confirmation", "Delete");
    add_shortcut("shortcut_close_settings", "Close Settings Center", "Esc");
    add_shortcut("shortcut_select_rows", "Move selection between tasks", "Up / Down");
    add_shortcut("shortcut_select_edges", "Select first or last task", "Home / End");
    };

    // 9. About & Diagnostics
    const auto build_about = [&]() {
    auto ab = GetAboutDialogView();
    add_item(
        "diag_app_summary", SettingsCategory::kAboutAndDiagnostics, "About Radium",
        "Radium Download Manager",
        "Fast, clean download manager and browser video grabber for Windows 10 / 11. Multi-connection acceleration with zero bloat.",
        SettingControlType::kDiagnosticReadOnly,
        "v" + ab.version, "v" + ab.version, true, false);
    add_item(
        "diag_video_fetch", SettingsCategory::kAboutAndDiagnostics, "Video & Stream Fetching",
        "Browser Video Sniffer & Stream Pipeline",
        "Automatically sniffs video streams (HLS m3u8, DASH mpd, and web videos) via the browser extension and muxes quality streams with N_m3u8DL-RE & FFmpeg.",
        SettingControlType::kDiagnosticReadOnly,
        (bstat.nm3u8dl_available && bstat.ffmpeg_available) ? "Active" : "Workers Needed", "Active",
        bstat.nm3u8dl_available && bstat.ffmpeg_available, false);
    add_item(
        "diag_version", SettingsCategory::kAboutAndDiagnostics, "System & License",
        "Platform & License",
        "Windows 10 / 11 x64 (Native Win32 C++20)  |  " + ab.license,
        SettingControlType::kDiagnosticReadOnly,
        "Active", "Active", true, false);
    if (security::IsCurrentUserLocalAdmin()) {
        add_item(
            "admin_startup_log", SettingsCategory::kAboutAndDiagnostics, "Administrator Diagnostics",
            "Download Startup Log & Performance Report",
            "High-resolution millisecond lifecycle log tracking every stage from click to first byte transfer.",
            SettingControlType::kActionButton,
            "Open Log", "", false, false);
    }
    add_item(
        "report_bug_diagnostics", SettingsCategory::kAboutAndDiagnostics, "Beta Feedback (Zero Telemetry)",
        "Report Bug with Diagnostics",
        "Bundles last 5,000 redacted debug.log lines, sanitized host_policy.db (schema & limits only), and system specs into a .zip and opens a pre-filled GitHub Issue.",
        SettingControlType::kActionButton,
        "Create Bundle", "", false, false);
    add_item(
        "diag_storage", SettingsCategory::kAboutAndDiagnostics, "System & License",
        "Queue Database",
        "SQLite WAL active at: " + m_controller.GetConfig().state_db_path.string(),
        SettingControlType::kDiagnosticReadOnly,
        "WAL Active", "WAL Active", true, false);
    add_item(
        "check_for_updates", SettingsCategory::kAboutAndDiagnostics, "Application Updates",
        "Check for Updates",
        m_update_check_in_progress
            ? "Checking GitHub for the latest release..."
            : "Query the latest stable GitHub Release and compare it with this installed version.",
        SettingControlType::kActionButton,
        m_update_check_in_progress ? "Checking..." : "Check now", "", false, false);
    add_item(
        "diag_developer", SettingsCategory::kAboutAndDiagnostics, "Developer",
        "Developer",
        ab.developer_name + " and Radium Contributors",
        SettingControlType::kDiagnosticReadOnly,
        ab.developer_name, ab.developer_name, true, false);
    add_item(
        "open_developer_github", SettingsCategory::kAboutAndDiagnostics, "Developer",
        "Developer GitHub Profile",
        ab.developer_github_url,
        SettingControlType::kActionButton,
        "Open Profile", "", false, false);
    add_item(
        "open_github_repo", SettingsCategory::kAboutAndDiagnostics, "Developer",
        "Radium Download Manager Repository",
        ab.repository_url,
        SettingControlType::kActionButton,
        "Open GitHub", "", false, false);
    };

    build_general();
    build_downloads();
    build_save_locations();
    build_network();
    build_browser();
    build_notifications();
    build_integrations();
    build_shortcuts();
    build_about();

    return items;
}

SettingsCenterViewModel DesktopView::BuildSettingsCenterView() const {
    SettingsCenterViewModel vm;
    vm.is_open = m_settings_center_open;
    vm.active_category = m_settings_category;
    vm.search_query = m_settings_search_query;
    vm.has_unsaved_changes = HasUnsavedSettingsChanges();
    auto val_res = ValidateSettingsInput(m_draft_settings);
    vm.is_valid = m_settings_validation_error.empty() && val_res.ok();
    vm.validation_error = !m_settings_validation_error.empty()
        ? m_settings_validation_error
        : (val_res.ok() ? "" : val_res.error->message);
    vm.browser_status = GetBrowserIntegrationStatus();
    vm.about_info = GetAboutDialogView();

    if (!vm.is_valid) {
        vm.status_banner = "Validation Error: " + vm.validation_error;
    } else if (vm.has_unsaved_changes) {
        vm.status_banner = GetLocalizationManager().Translate("Unsaved changes — Click 'Apply & Save' to persist or 'Cancel' to revert.");
    } else {
        vm.status_banner = GetLocalizationManager().Translate("All configuration changes saved to SQLite state store.");
    }

    const auto& m = m_metrics;
    int margin_x = DesignSystem::ScaleForDpi(44, m.dpi);
    int margin_y = DesignSystem::ScaleForDpi(36, m.dpi);
    vm.modal_rect = {margin_x, margin_y, m_window_width - margin_x, m_window_height - margin_y};
    int side_w = DesignSystem::ScaleForDpi(210, m.dpi);
    int header_h = DesignSystem::ScaleForDpi(52, m.dpi);
    int footer_h = DesignSystem::ScaleForDpi(52, m.dpi);

    vm.sidebar_rect = {vm.modal_rect.left, vm.modal_rect.top + header_h, vm.modal_rect.left + side_w, vm.modal_rect.bottom - footer_h};
    vm.content_rect = {vm.sidebar_rect.right + 1, vm.modal_rect.top + header_h, vm.modal_rect.right, vm.modal_rect.bottom - footer_h};
    vm.search_box_rect = {
        vm.modal_rect.right - DesignSystem::ScaleForDpi(240, m.dpi) - m.space_md,
        vm.modal_rect.top + (header_h - m.button_height) / 2,
        vm.modal_rect.right - m.space_md,
        vm.modal_rect.top + (header_h + m.button_height) / 2
    };

    int footer_btn_y = vm.modal_rect.bottom - (footer_h + m.button_height) / 2;
    int restore_w = DesignSystem::ScaleForDpi(140, m.dpi);
    int cancel_w = DesignSystem::ScaleForDpi(96, m.dpi);
    int apply_w = DesignSystem::ScaleForDpi(124, m.dpi);

    vm.restore_defaults_rect = {
        vm.modal_rect.left + m.space_md,
        footer_btn_y,
        vm.modal_rect.left + m.space_md + restore_w,
        footer_btn_y + m.button_height
    };
    vm.apply_button_rect = {
        vm.modal_rect.right - m.space_md - apply_w,
        footer_btn_y,
        vm.modal_rect.right - m.space_md,
        footer_btn_y + m.button_height
    };
    vm.cancel_button_rect = {
        vm.apply_button_rect.left - m.space_sm - cancel_w,
        footer_btn_y,
        vm.apply_button_rect.left - m.space_sm,
        footer_btn_y + m.button_height
    };

    auto all_items = BuildAllSettingItems();
    const SettingsCategory all_cats[] = {
        SettingsCategory::kGeneral,
        SettingsCategory::kDownloads,
        SettingsCategory::kSaveLocations,
        SettingsCategory::kConnectionsAndSpeed,
        SettingsCategory::kBrowserIntegration,
        SettingsCategory::kNotifications,
        SettingsCategory::kAboutAndDiagnostics,
        SettingsCategory::kKeyboardShortcuts
    };

    int tab_y = vm.sidebar_rect.top + DesignSystem::ScaleForDpi(8, m.dpi);
    int tab_h = DesignSystem::ScaleForDpi(36, m.dpi);
    int tab_spacing = DesignSystem::ScaleForDpi(4, m.dpi);
    for (SettingsCategory c : all_cats) {
        size_t cnt = 0;
        size_t mod_cnt = 0;
        for (const auto& it : all_items) {
            if (it.category == c) {
                ++cnt;
                if (it.is_modified) ++mod_cnt;
            }
        }
        RectI trc{vm.sidebar_rect.left + DesignSystem::ScaleForDpi(10, m.dpi), tab_y, vm.sidebar_rect.right - DesignSystem::ScaleForDpi(10, m.dpi), tab_y + tab_h};
        vm.categories.push_back({c, SettingsCategoryToLabel(c), cnt, mod_cnt, c == m_settings_category, trc});
        tab_y += tab_h + tab_spacing;
    }

    std::string q = ToLower(m_settings_search_query);
    int card_pad = DesignSystem::ScaleForDpi(14, m.dpi);
    int top_pad = card_pad + DesignSystem::ScaleForDpi(4, m.dpi);
    int bottom_pad = card_pad + DesignSystem::ScaleForDpi(4, m.dpi);
    int row_h = DesignSystem::ScaleForDpi(58, m.dpi);
    int ctrl_w = DesignSystem::ScaleForDpi(160, m.dpi);
    int ctrl_h = DesignSystem::ScaleForDpi(28, m.dpi);

    std::vector<SettingItemView> matched_items;
    matched_items.reserve(all_items.size());
    for (auto& it : all_items) {
        bool matches = false;
        if (!q.empty()) {
            matches = ToLower(it.label).find(q) != std::string::npos ||
                      ToLower(it.description).find(q) != std::string::npos ||
                      ToLower(it.group_title).find(q) != std::string::npos ||
                      ToLower(it.key).find(q) != std::string::npos;
        } else {
            matches = (it.category == m_settings_category);
        }
        if (matches) {
            matched_items.push_back(std::move(it));
        }
    }

    int viewport_h = std::max(1, vm.content_rect.height());
    vm.content_total_height = matched_items.empty()
        ? 0
        : (top_pad + static_cast<int>(matched_items.size()) * row_h + bottom_pad);
    vm.max_scroll = std::max(0, vm.content_total_height - viewport_h);
    vm.scroll_offset = std::clamp(m_settings_scroll_offset, 0, vm.max_scroll);

    int row_y = vm.content_rect.top + top_pad - vm.scroll_offset;
    for (auto& it : matched_items) {
        it.row_rect = {vm.content_rect.left + card_pad, row_y, vm.content_rect.right - card_pad, row_y + row_h};
        it.control_rect = {
            it.row_rect.right - ctrl_w - DesignSystem::ScaleForDpi(16, m.dpi),
            row_y + (row_h - ctrl_h) / 2,
            it.row_rect.right - DesignSystem::ScaleForDpi(16, m.dpi),
            row_y + (row_h + ctrl_h) / 2
        };
        vm.visible_items.push_back(std::move(it));
        row_y += row_h;
    }

    return vm;
}


} // namespace radium::ui
