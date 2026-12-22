#pragma once
// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Settings Serializer & Portable Backup Engine
// Serializes and deserializes AppSettings to clean JSON with validation and safe schema migration.

#include "common/json_mini.hpp"
#include "common/path_sanitizer.hpp"
#include "common/types.hpp"
#include <string>
#include <sstream>
#include <fstream>
#include <filesystem>
#include <algorithm>

namespace radium::core {

class SettingsSerializer {
public:
    static std::string SerializeToJson(const radium::AppSettings& s) {
        std::ostringstream oss;
        oss << "{\n";
        oss << "  \"version\": 1,\n";
        oss << "  \"theme\": \"" << EscapeJson(s.theme) << "\",\n";
        oss << "  \"language\": \"" << EscapeJson(s.language) << "\",\n";
        oss << "  \"max_concurrent_tasks\": " << s.max_concurrent_tasks << ",\n";
        oss << "  \"default_connections_per_task\": " << s.default_connections_per_task << ",\n";
        oss << "  \"speed_limit_bps\": " << s.speed_limit_bps << ",\n";
        oss << "  \"default_download_dir\": \"" << EscapeJson(s.default_download_dir) << "\",\n";
        oss << "  \"conflict_policy\": " << static_cast<int>(s.conflict_policy) << ",\n";
        oss << "  \"auto_start_downloads\": " << (s.auto_start_downloads ? "true" : "false") << ",\n";
        oss << "  \"browser_capture_enabled\": " << (s.browser_capture_enabled ? "true" : "false") << ",\n";
        oss << "  \"close_to_tray\": " << (s.close_to_tray ? "true" : "false") << ",\n";
        oss << "  \"start_minimized\": " << (s.start_minimized ? "true" : "false") << ",\n";
        oss << "  \"sound_cues_enabled\": " << (s.sound_cues_enabled ? "true" : "false") << ",\n";
        oss << "  \"av_strict_mode\": " << (s.av_strict_mode ? "true" : "false") << ",\n";
        oss << "  \"max_auto_retries\": " << s.max_auto_retries << "\n";
        oss << "}\n";
        return oss.str();
    }

    static radium::Result<radium::AppSettings> DeserializeFromJson(std::string_view json_str) {
        if (json_str.empty()) {
            return radium::Result<radium::AppSettings>::Err("ERR_EMPTY_JSON", "Settings JSON is empty");
        }

        radium::AppSettings s;
        auto theme = ParseStringField(json_str, "theme");
        if (!theme.empty()) s.theme = theme;
        auto language = ParseStringField(json_str, "language");
        if (!language.empty()) s.language = language;

        auto max_tasks = ParseIntField(json_str, "max_concurrent_tasks");
        if (max_tasks.has_value() && *max_tasks >= 1 && *max_tasks <= 64) {
            s.max_concurrent_tasks = *max_tasks;
        }

        auto conns = ParseIntField(json_str, "default_connections_per_task");
        if (conns.has_value() && *conns >= 1 && *conns <= 64) {
            s.default_connections_per_task = *conns;
        }

        auto speed_lim = ParseInt64Field(json_str, "speed_limit_bps");
        if (speed_lim.has_value()) {
            s.speed_limit_bps = *speed_lim;
        }

        auto dl_dir = ParseStringField(json_str, "default_download_dir");
        if (!dl_dir.empty()) s.default_download_dir = dl_dir;

        auto cp = ParseIntField(json_str, "conflict_policy");
        if (cp.has_value() && *cp >= 0 && *cp <= 3) {
            s.conflict_policy = static_cast<radium::ConflictPolicy>(*cp);
        }

        auto auto_start = ParseBoolField(json_str, "auto_start_downloads");
        if (auto_start.has_value()) s.auto_start_downloads = *auto_start;

        auto b_capture = ParseBoolField(json_str, "browser_capture_enabled");
        if (b_capture.has_value()) s.browser_capture_enabled = *b_capture;

        auto tray = ParseBoolField(json_str, "close_to_tray");
        if (tray.has_value()) s.close_to_tray = *tray;

        auto min = ParseBoolField(json_str, "start_minimized");
        if (min.has_value()) s.start_minimized = *min;

        auto sound = ParseBoolField(json_str, "sound_cues_enabled");
        if (sound.has_value()) s.sound_cues_enabled = *sound;

        auto av = ParseBoolField(json_str, "av_strict_mode");
        if (av.has_value()) s.av_strict_mode = *av;

        auto retries = ParseIntField(json_str, "max_auto_retries");
        if (retries.has_value() && *retries <= 100) s.max_auto_retries = *retries;

        return radium::Result<radium::AppSettings>::Ok(std::move(s));
    }

    static radium::Result<void> ExportToFile(const std::filesystem::path& file_path, const radium::AppSettings& s) {
        return radium::PathSanitizer::AtomicWriteFile(file_path, SerializeToJson(s));
    }

    static radium::Result<radium::AppSettings> ImportFromFile(const std::filesystem::path& file_path) {
        std::error_code ec;
        if (!std::filesystem::exists(file_path, ec)) {
            return radium::Result<radium::AppSettings>::Err("ERR_FILE_NOT_FOUND", "Settings file does not exist");
        }
        std::ifstream ifs(file_path);
        if (!ifs.is_open()) {
            return radium::Result<radium::AppSettings>::Err("ERR_FILE_READ", "Cannot open settings file");
        }
        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        return DeserializeFromJson(content);
    }

private:
    static std::string EscapeJson(std::string_view s) {
        std::string res;
        for (char c : s) {
            if (c == '"') res += "\\\"";
            else if (c == '\\') res += "\\\\";
            else res += c;
        }
        return res;
    }

    static std::string ParseStringField(std::string_view json, std::string_view key) {
        std::string needle = "\"" + std::string(key) + "\"";
        size_t p = json.find(needle);
        if (p == std::string::npos) return {};
        p = json.find(':', p);
        if (p == std::string::npos) return {};
        p = json.find('"', p);
        if (p == std::string::npos) return {};
        size_t end = json.find('"', p + 1);
        if (end == std::string::npos) return {};
        return std::string(json.substr(p + 1, end - p - 1));
    }

    static std::optional<int> ParseIntField(std::string_view json, std::string_view key) {
        std::string needle = "\"" + std::string(key) + "\"";
        size_t p = json.find(needle);
        if (p == std::string::npos) return std::nullopt;
        p = json.find(':', p);
        if (p == std::string::npos) return std::nullopt;
        p = json.find_first_of("-0123456789", p);
        if (p == std::string::npos) return std::nullopt;
        size_t end = json.find_first_not_of("-0123456789", p);
        if (end == std::string::npos) end = json.size();
        try {
            return std::stoi(std::string(json.substr(p, end - p)));
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }

    static std::optional<int64_t> ParseInt64Field(std::string_view json, std::string_view key) {
        std::string needle = "\"" + std::string(key) + "\"";
        size_t p = json.find(needle);
        if (p == std::string::npos) return std::nullopt;
        p = json.find(':', p);
        if (p == std::string::npos) return std::nullopt;
        p = json.find_first_of("-0123456789", p);
        if (p == std::string::npos) return std::nullopt;
        size_t end = json.find_first_not_of("-0123456789", p);
        if (end == std::string::npos) end = json.size();
        try {
            return std::stoll(std::string(json.substr(p, end - p)));
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }

    static std::optional<bool> ParseBoolField(std::string_view json, std::string_view key) {
        std::string needle = "\"" + std::string(key) + "\"";
        size_t p = json.find(needle);
        if (p == std::string::npos) return std::nullopt;
        p = json.find(':', p);
        if (p == std::string::npos) return std::nullopt;
        size_t t = json.find("true", p);
        size_t f = json.find("false", p);
        size_t next_comma = json.find(',', p);
        if (t < f && (next_comma == std::string::npos || t < next_comma)) return true;
        if (f < t && (next_comma == std::string::npos || f < next_comma)) return false;
        return std::nullopt;
    }

public:
    static std::string SerializeFull(const radium::AppSettings& settings) {
        json::Value obj = json::Object{};
        obj["theme"] = settings.theme;
        obj["language"] = settings.language;
        obj["maxConcurrentTasks"] = static_cast<int64_t>(settings.max_concurrent_tasks);
        obj["speedLimitBps"] = static_cast<int64_t>(settings.speed_limit_bps);
        obj["defaultConnectionsPerTask"] = static_cast<int64_t>(settings.default_connections_per_task);
        obj["defaultDownloadDir"] = settings.default_download_dir;
        obj["defaultDownloadDirUserSelected"] = settings.default_download_dir_user_selected;
        obj["lastDownloadDir"] = settings.last_download_dir;
        obj["conflictPolicy"] = ConflictPolicyToString(settings.conflict_policy);
        obj["conflictPolicyVersion"] = static_cast<int64_t>(1);
        obj["autoStartDownloads"] = settings.auto_start_downloads;
        obj["stallTimeoutMs"] = static_cast<int64_t>(settings.stall_timeout_ms);
        obj["minSplitBytes"] = static_cast<int64_t>(settings.min_split_bytes);
        obj["browserCaptureEnabled"] = settings.browser_capture_enabled;
        obj["minCaptureSizeBytes"] = static_cast<int64_t>(settings.min_capture_size_bytes);
        obj["closeToTray"] = settings.close_to_tray;
        obj["startMinimized"] = settings.start_minimized;
        obj["reducedMotion"] = settings.reduced_motion;
        obj["showCompletionNotification"] = settings.show_completion_notification;
        obj["avStrictMode"] = settings.av_strict_mode;

        obj["proxyMode"] = settings.proxy_mode;
        obj["proxyServer"] = settings.proxy_server;
        obj["proxyBypass"] = settings.proxy_bypass;
        obj["proxyUsername"] = settings.proxy_username;
        obj["proxyPasswordEncrypted"] = settings.proxy_password_encrypted;
        obj["serverAuthUsername"] = settings.server_auth_username;
        obj["serverAuthPasswordEncrypted"] = settings.server_auth_password_encrypted;

        json::Value ext_cat_obj = json::Object{};
        for (const auto& [k, v] : settings.custom_extension_categories) ext_cat_obj[k] = v;
        obj["customExtensionCategories"] = ext_cat_obj;

        json::Value site_rules_obj = json::Object{};
        for (const auto& [k, v] : settings.site_rules) site_rules_obj[k] = v;
        obj["siteRules"] = site_rules_obj;

        obj["tableColumnWidths"] = settings.table_column_widths;
        obj["maxAutoRetries"] = static_cast<int64_t>(settings.max_auto_retries);
        obj["retryIntervalSec"] = static_cast<int64_t>(settings.retry_interval_sec);
        obj["queueCompletionAction"] = settings.queue_completion_action;
        obj["enableBotCheckFallback"] = settings.enable_bot_check_fallback;
        obj["markOfTheWeb"] = settings.mark_of_the_web;
        obj["preventSleep"] = settings.prevent_sleep;
        obj["runAtLogin"] = settings.run_at_login;
        obj["monitorClipboard"] = settings.monitor_clipboard;
        obj["showDropTarget"] = settings.show_drop_target;
        obj["quotaMaxMb"] = static_cast<int64_t>(settings.quota_max_mb);
        obj["quotaWindowHours"] = static_cast<int64_t>(settings.quota_window_hours);
        obj["enableCategorySubfolders"] = settings.enable_category_subfolders;
        obj["remoteControlEnabled"] = settings.remote_control_enabled;
        obj["remoteControlAllowLan"] = settings.remote_control_allow_lan;
        obj["remoteControlPort"] = static_cast<int64_t>(settings.remote_control_port);
        obj["aria2RpcEnabled"] = settings.aria2_rpc_enabled;
        obj["aria2RpcPort"] = static_cast<int64_t>(settings.aria2_rpc_port);
        obj["aria2RpcSecret"] = settings.aria2_rpc_secret;
        obj["cnl2Enabled"] = settings.cnl2_enabled;
        obj["cnl2Port"] = static_cast<int64_t>(settings.cnl2_port);
        obj["debridEnabled"] = settings.debrid_enabled;
        obj["debridProvider"] = static_cast<int64_t>(settings.debrid_provider);
        obj["debridApiKeyEncrypted"] = settings.debrid_api_key_encrypted;
        obj["clipboardWatchRelink"] = settings.clipboard_watch_relink;
        obj["autoRefreshOriginUrl"] = settings.auto_refresh_origin_url;
        obj["torrentWatchEnabled"] = settings.torrent_watch_enabled;
        obj["torrentWatchDir"] = settings.torrent_watch_dir;
        obj["torrentMaxSeedRatioX100"] = static_cast<int64_t>(settings.torrent_max_seed_ratio_x100);
        obj["torrentMaxSeedMinutes"] = static_cast<int64_t>(settings.torrent_max_seed_minutes);
        obj["torrentSequentialDefault"] = settings.torrent_sequential_default;
        obj["torrentIpBlocklistPath"] = settings.torrent_ip_blocklist_path;
        obj["torrentListenPort"] = static_cast<int64_t>(settings.torrent_listen_port);
        obj["torrentMaxPeers"] = static_cast<int64_t>(settings.torrent_max_peers);
        obj["torrentGlobalUploadLimitBps"] = static_cast<int64_t>(settings.torrent_global_upload_limit_bps);
        obj["torrentProxyType"] = settings.torrent_proxy_type;
        obj["torrentProxyHostname"] = settings.torrent_proxy_hostname;
        obj["torrentProxyPort"] = static_cast<int64_t>(settings.torrent_proxy_port);
        obj["torrentProxyUsername"] = settings.torrent_proxy_username;
        obj["torrentProxyPasswordEncrypted"] = settings.torrent_proxy_password_encrypted;
        obj["torrentOutgoingInterface"] = settings.torrent_outgoing_interface;
        obj["torrentAnonymousMode"] = settings.torrent_anonymous_mode;
        obj["torrentSkipAddDialog"] = settings.torrent_skip_add_dialog;
        obj["sponsorblockMode"] = settings.sponsorblock_mode;
        obj["singleUseUrlAutoDetect"] = settings.single_use_url_auto_detect;
        obj["tailRaceEnabled"] = settings.tail_race_enabled;
        obj["themePreset"] = settings.theme_preset;
        return obj.dump();
    }
};

} // namespace radium::core
