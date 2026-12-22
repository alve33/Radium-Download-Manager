// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Unified Task Model, Application Settings & Common Types
// Adapted from Brisk (lib/download_engine/model/download_item_model.dart).
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "domain/errors.hpp"

namespace radium {

enum class TaskType {
    kHttpFile,
    kStreamHls,
    kStreamDash,
    kStreamMss,
    kFtp,
    kTorrent,
    kRtsp,
    kSiteGrabber,
    kMega
};

enum class TaskState {
    kQueued,
    kProbing,
    kDownloading,
    kMuxing,
    kVerifying,
    kFinalizing,
    kPaused,
    kCompleted,
    kFailed,
    kCanceled
};

enum class ConflictPolicy {
    kPrompt,
    kAutoRename,
    kOverwrite,
    kFailIfExists
};

enum class PostCompletionAction {
    kNone = 0,
    kOpenFile = 1,
    kOpenFolder = 2,
    kRestartSystem = 3
};

enum class TaskPriority {
    kLow = 0,
    kNormal = 1,
    kHigh = 2
};

inline std::string TaskPriorityToString(TaskPriority p) {
    switch (p) {
        case TaskPriority::kHigh: return "HIGH";
        case TaskPriority::kLow: return "LOW";
        case TaskPriority::kNormal:
        default: return "NORMAL";
    }
}

inline TaskPriority TaskPriorityFromString(const std::string& s) {
    if (s == "HIGH" || s == "high" || s == "High") return TaskPriority::kHigh;
    if (s == "LOW" || s == "low" || s == "Low") return TaskPriority::kLow;
    return TaskPriority::kNormal;
}

inline std::string TaskPriorityDisplayName(TaskPriority p) {
    switch (p) {
        case TaskPriority::kHigh: return "High";
        case TaskPriority::kLow: return "Low";
        case TaskPriority::kNormal:
        default: return "Normal";
    }
}

inline uint32_t TaskPriorityWeight(TaskPriority p) {
    switch (p) {
        case TaskPriority::kHigh: return 4u;
        case TaskPriority::kLow: return 1u;
        case TaskPriority::kNormal:
        default: return 2u;
    }
}

// ByteRange & Segment data model definitions
struct Segment {
    uint32_t segment_id{0};
    uint64_t start_offset{0};
    uint64_t current_offset{0};
    uint64_t end_offset{0}; // Inclusive byte index
    bool completed{false};

    uint64_t total_bytes() const {
        return (end_offset >= start_offset) ? (end_offset - start_offset + 1) : 0;
    }
    uint64_t downloaded_bytes() const {
        if (completed) return total_bytes();
        return (current_offset > start_offset) ? (current_offset - start_offset) : 0;
    }
    uint64_t remaining_bytes() const {
        if (completed || current_offset > end_offset) return 0;
        return end_offset - current_offset + 1;
    }
    bool is_valid() const {
        return start_offset <= end_offset && current_offset >= start_offset;
    }
};

struct StreamTrack {
    std::string id;
    std::string media_type; // "VIDEO", "AUDIO", "SUBTITLES"
    std::string group_id;
    std::string language;
    std::string name;
    std::string codecs;
    std::string resolution; // e.g., "1920x1080"
    uint64_t bandwidth{0};  // bps
    double frame_rate{0.0};
    uint32_t segments_count{0};
    double duration_sec{0.0};
    bool encrypted{false};
    std::string encryption_method; // "NONE", "AES_128", "SAMPLE_AES_CTR", "CENC"
};

struct StreamSelectionOptions {
    std::string video_filter{"best"};     // -sv argument
    std::string audio_filter{"best"};     // -sa argument (default to best to avoid multi-language audio bloat)
    std::string subtitle_filter{"all"};   // -ss argument
    std::string output_format{"mp4"};     // "mp4" or "mkv"
    uint32_t thread_count{32};
    bool concurrent_download{true};       // -mt
    std::string custom_hls_key_hex;       // Optional user-supplied AES-128 key
    std::string cached_manifest_body;     // Optional cached manifest from Cat Catch Deep Search
    bool embed_subtitles{false};          // Download & mux subtitles (--write-subs --embed-subs)
    std::string download_sections;        // Optional yt-dlp --download-sections (e.g. "*90-250")
    bool force_keyframes_at_cuts{false};  // Exact part cutting (--force-keyframes-at-cuts)
    bool download_danmaku{false};         // Optional Bilibili danmaku XML/ASS download
    bool allow_playlist{false};           // Allow yt-dlp playlist expansion (--yes-playlist)
};

enum class PauseReason {
    kNone,
    kUser,
    kSystemSuspend,
    kError,
    kQueueSchedule,
    kQuota
};

inline std::string PauseReasonToString(PauseReason r) {
    switch (r) {
        case PauseReason::kUser: return "USER";
        case PauseReason::kSystemSuspend: return "SYSTEM_SUSPEND";
        case PauseReason::kError: return "ERROR";
        case PauseReason::kQueueSchedule: return "QUEUE_SCHEDULE";
        case PauseReason::kQuota: return "QUOTA";
        default: return "NONE";
    }
}

inline PauseReason PauseReasonFromString(const std::string& s) {
    if (s == "USER") return PauseReason::kUser;
    if (s == "SYSTEM_SUSPEND") return PauseReason::kSystemSuspend;
    if (s == "ERROR") return PauseReason::kError;
    if (s == "QUEUE_SCHEDULE") return PauseReason::kQueueSchedule;
    if (s == "QUOTA") return PauseReason::kQuota;
    return PauseReason::kNone;
}

struct TaskModel {
    std::string task_id;
    TaskType task_type{TaskType::kHttpFile};
    TaskState state{TaskState::kQueued};
    PauseReason pause_reason{PauseReason::kNone};
    std::string queue_id{"main"};
    int32_t queue_order{0};
    TaskPriority priority{TaskPriority::kNormal};
    std::string category{"General"};
    std::string url;
    std::string page_url;
    std::string file_name;
    std::string save_dir;
    std::string part_path;
    std::string correlation_id;
    uint64_t total_bytes{0};
    uint64_t downloaded_bytes{0};
    uint64_t speed_bps{0};
    uint64_t uploaded_bytes{0};                       // Real upload accounting for BitTorrent (0 for HTTP/Streams)
    uint64_t upload_speed_bps{0};                     // Outgoing payload transfer rate
    uint64_t speed_limit_bps{0};                      // Per-task bandwidth limit in bps (0 = no task-specific limit)
    double stream_percent{0.0};
    uint32_t completed_segments{0};
    uint32_t total_segments{0};
    bool range_supported{false};
    uint32_t max_connections{8};
    ConflictPolicy conflict_policy{ConflictPolicy::kAutoRename};
    bool conflict_policy_explicit{false};
    bool user_edited_filename{false};
    uint32_t retry_count{0};
    bool failure_notification_sent{false};
    bool scheduled{false};
    std::string schedule_time_local;
    std::string schedule_stop_time_local;             // Optional scheduled stop time ("HH:MM")
    std::string status_detail;                        // Granular stage (e.g., "Downloading video segments (5/10)")
    std::string etag;
    std::string last_modified;
    std::map<std::string, std::string> headers;       // Non-sensitive: Referer, Origin, User-Agent
    std::map<std::string, std::string> auth_headers;  // Sensitive: Cookie, Authorization (DPAPI/AES encrypted at rest)
    std::string http_method{"GET"};                   // "GET" or "POST" (captured from browser form submission)
    std::string post_body;                            // Optional POST payload (volatile/session-scoped)
    std::string post_content_type;                    // Optional POST Content-Type
    bool waits_for_address{false};                    // True when awaiting a refreshed URL (401/403/410 or manual refresh)
    PostCompletionAction post_action{PostCompletionAction::kNone};
    std::vector<std::string> alternate_urls;          // User-configured or discovered alternate mirror URLs
    size_t current_url_index{0};                      // Current mirror index attempted
    StreamSelectionOptions stream_options;
    std::string expected_sha256;
    std::string expected_md5;
    std::string error_code;
    std::string error_message;
    int64_t created_at_ms{0};
    int64_t updated_at_ms{0};
    int64_t completed_at_ms{0};
    std::vector<Segment> segments;
    std::vector<std::string> torrent_file_paths;
    std::vector<uint8_t> torrent_file_selection;
    std::vector<uint8_t> torrent_file_priorities;
    std::string torrent_fastresume_bitfield;
    int64_t torrent_fastresume_mtime{0};
    uint64_t torrent_fastresume_filesize{0};
    bool torrent_sequential{false};
    bool torrent_first_last_priority{false};
    bool torrent_skip_hash_check{false};
    int torrent_content_layout{0}; // 0=Original, 1=Create subfolder, 2=Don't create subfolder
};

struct QueueConfig {
    std::string queue_id{"main"};
    std::string name{"Main Download Queue"};
    uint32_t max_concurrent_tasks{3};
    uint64_t speed_limit_bps{0};
    bool schedule_enabled{false};
    std::string start_time_local; // "HH:MM"
    std::string stop_time_local;  // "HH:MM"
    std::string post_completion_action{"NONE"};
};

struct IdentityPreset {
    bool enabled{true};
    std::vector<std::string> hosts;       // Exact host or "*.domain.com"
    std::string profile{"chrome"};        // "chrome", "edge", "firefox", "safari", "raw"
    std::string user_agent;
    std::map<std::string, std::string> headers;

    bool operator==(const IdentityPreset& other) const = default;
};

struct AppSettings {
    std::string theme{"system"}; // Follow the current Windows app theme until explicitly overridden.
    std::string language{"en"};  // Application interface language; English is the new-install default.
    uint32_t max_concurrent_tasks{3};
    uint64_t speed_limit_bps{0};
    uint32_t default_connections_per_task{8};
    std::string default_download_dir;
    bool default_download_dir_user_selected{false};
    std::string last_download_dir;
    ConflictPolicy conflict_policy{ConflictPolicy::kPrompt};
    bool auto_start_downloads{true};
    int stall_timeout_ms{3000};
    uint64_t min_split_bytes{131072};
    bool browser_capture_enabled{true};
    uint64_t min_capture_size_bytes{1048576};
    bool close_to_tray{true};
    bool start_minimized{false};
    bool reduced_motion{false};
    bool sound_cues_enabled{true};
    bool show_completion_notification{true};
    bool av_strict_mode{false};                       // Fail task on scanner error/timeout rather than marking completed

    // Proxy & Authentication (Phase 2 Feature B)
    std::string proxy_mode{"system"};                 // "direct", "system", "manual"
    std::string proxy_server;                         // e.g. "http://127.0.0.1:8080"
    std::string proxy_bypass;                         // e.g. "<local>;*.internal"
    std::string proxy_username;
    std::string proxy_password_encrypted;             // DPAPI-encrypted blob/base64
    std::string server_auth_username;
    std::string server_auth_password_encrypted;       // DPAPI-encrypted blob/base64

    // Configurable Categories & Destination Folders (Phase 2 Feature E)
    std::map<std::string, std::string> custom_extension_categories;// Extension (lowercase) -> Category Name
    std::map<std::string, std::string> site_rules;                 // Domain -> Category or Directory Path

    // Queue & Retry Automation (Phase 2 Feature D)
    uint32_t max_auto_retries{5};
    uint32_t retry_interval_sec{15};
    std::string queue_completion_action{"NONE"};      // "NONE", "SLEEP", "SHUTDOWN"
    std::string table_column_widths;
    bool enable_bot_check_fallback{true};
    std::vector<IdentityPreset> identity_presets;
    bool mark_of_the_web{true};
    bool prevent_sleep{true};
    bool run_at_login{false};
    bool monitor_clipboard{false};
    bool show_drop_target{false};
    uint64_t quota_max_mb{0};
    uint32_t quota_window_hours{24};
    bool enable_category_subfolders{false};

    // Integrations, Remote Control, Aria2 RPC, Click'n'Load 2 & Debrid
    bool remote_control_enabled{false};
    bool remote_control_allow_lan{false};
    uint16_t remote_control_port{8463};
    bool aria2_rpc_enabled{false};
    uint16_t aria2_rpc_port{6800};
    std::string aria2_rpc_secret;
    bool cnl2_enabled{false};
    uint16_t cnl2_port{9666};
    bool debrid_enabled{false};
    int debrid_provider{0};
    std::string debrid_api_key_encrypted;
    bool clipboard_watch_relink{false};
    bool auto_refresh_origin_url{true};
    bool torrent_watch_enabled{false};
    std::string torrent_watch_dir;
    uint32_t torrent_max_seed_ratio_x100{0}; // 0 = unlimited, 200 = 2.00 ratio
    uint32_t torrent_max_seed_minutes{0};    // 0 = unlimited
    bool torrent_sequential_default{false};
    std::string torrent_ip_blocklist_path;
    uint16_t torrent_listen_port{6881};      // 0 = random/OS-assigned port
    uint32_t torrent_max_peers{64};
    uint64_t torrent_global_upload_limit_bps{0};
    std::string torrent_proxy_type{"none"};  // "none", "socks5", "http"
    std::string torrent_proxy_hostname;
    uint16_t torrent_proxy_port{1080};
    std::string torrent_proxy_username;
    std::string torrent_proxy_password_encrypted;
    std::string torrent_outgoing_interface;
    bool torrent_anonymous_mode{false};
    bool torrent_skip_add_dialog{false};
    std::string sponsorblock_mode{"off"};    // "off", "mark", "skip"
    bool single_use_url_auto_detect{true};
    bool tail_race_enabled{true};
    std::string theme_preset{"coral_dark"};

    bool operator==(const AppSettings& other) const {
        return theme == other.theme &&
               language == other.language &&
               max_concurrent_tasks == other.max_concurrent_tasks &&
               speed_limit_bps == other.speed_limit_bps &&
               default_connections_per_task == other.default_connections_per_task &&
               default_download_dir == other.default_download_dir &&
               default_download_dir_user_selected == other.default_download_dir_user_selected &&
               last_download_dir == other.last_download_dir &&
               conflict_policy == other.conflict_policy &&
               auto_start_downloads == other.auto_start_downloads &&
               stall_timeout_ms == other.stall_timeout_ms &&
               min_split_bytes == other.min_split_bytes &&
               browser_capture_enabled == other.browser_capture_enabled &&
               min_capture_size_bytes == other.min_capture_size_bytes &&
               close_to_tray == other.close_to_tray &&
               start_minimized == other.start_minimized &&
               reduced_motion == other.reduced_motion &&
               show_completion_notification == other.show_completion_notification &&
               av_strict_mode == other.av_strict_mode &&
               proxy_mode == other.proxy_mode &&
               proxy_server == other.proxy_server &&
               proxy_bypass == other.proxy_bypass &&
               proxy_username == other.proxy_username &&
               proxy_password_encrypted == other.proxy_password_encrypted &&
               server_auth_username == other.server_auth_username &&
               server_auth_password_encrypted == other.server_auth_password_encrypted &&
               custom_extension_categories == other.custom_extension_categories &&
               site_rules == other.site_rules &&
               max_auto_retries == other.max_auto_retries &&
               retry_interval_sec == other.retry_interval_sec &&
               queue_completion_action == other.queue_completion_action &&
               table_column_widths == other.table_column_widths &&
               enable_bot_check_fallback == other.enable_bot_check_fallback &&
               identity_presets == other.identity_presets &&
               mark_of_the_web == other.mark_of_the_web &&
               prevent_sleep == other.prevent_sleep &&
               run_at_login == other.run_at_login &&
               monitor_clipboard == other.monitor_clipboard &&
               show_drop_target == other.show_drop_target &&
               quota_max_mb == other.quota_max_mb &&
               quota_window_hours == other.quota_window_hours &&
               enable_category_subfolders == other.enable_category_subfolders &&
               remote_control_enabled == other.remote_control_enabled &&
               remote_control_allow_lan == other.remote_control_allow_lan &&
               remote_control_port == other.remote_control_port &&
               aria2_rpc_enabled == other.aria2_rpc_enabled &&
               aria2_rpc_port == other.aria2_rpc_port &&
               aria2_rpc_secret == other.aria2_rpc_secret &&
               cnl2_enabled == other.cnl2_enabled &&
               cnl2_port == other.cnl2_port &&
               debrid_enabled == other.debrid_enabled &&
               debrid_provider == other.debrid_provider &&
               debrid_api_key_encrypted == other.debrid_api_key_encrypted &&
               clipboard_watch_relink == other.clipboard_watch_relink &&
               auto_refresh_origin_url == other.auto_refresh_origin_url &&
               torrent_watch_enabled == other.torrent_watch_enabled &&
               torrent_watch_dir == other.torrent_watch_dir &&
               torrent_max_seed_ratio_x100 == other.torrent_max_seed_ratio_x100 &&
               torrent_max_seed_minutes == other.torrent_max_seed_minutes &&
               torrent_sequential_default == other.torrent_sequential_default &&
               torrent_ip_blocklist_path == other.torrent_ip_blocklist_path &&
               torrent_listen_port == other.torrent_listen_port &&
               torrent_max_peers == other.torrent_max_peers &&
               torrent_global_upload_limit_bps == other.torrent_global_upload_limit_bps &&
               torrent_proxy_type == other.torrent_proxy_type &&
               torrent_proxy_hostname == other.torrent_proxy_hostname &&
               torrent_proxy_port == other.torrent_proxy_port &&
               torrent_proxy_username == other.torrent_proxy_username &&
               torrent_proxy_password_encrypted == other.torrent_proxy_password_encrypted &&
               torrent_outgoing_interface == other.torrent_outgoing_interface &&
               torrent_anonymous_mode == other.torrent_anonymous_mode &&
               torrent_skip_add_dialog == other.torrent_skip_add_dialog &&
               sponsorblock_mode == other.sponsorblock_mode &&
               single_use_url_auto_detect == other.single_use_url_auto_detect &&
               tail_race_enabled == other.tail_race_enabled &&
               theme_preset == other.theme_preset;
    }
    bool operator!=(const AppSettings& other) const { return !(*this == other); }
};

std::string TaskTypeToString(TaskType t);
TaskType TaskTypeFromString(const std::string& s);
std::string TaskStateToString(TaskState s);
TaskState TaskStateFromString(const std::string& s);
std::string ConflictPolicyToString(ConflictPolicy p);
ConflictPolicy ConflictPolicyFromString(const std::string& s);
std::string InferCategoryFromFilename(const std::string& filename);
std::string InferCategoryFromMime(const std::string& mime_type);
int64_t NowEpochMs();
std::string GenerateUuidV4();

} // namespace radium

