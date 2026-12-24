// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <uiautomation.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "common/win32_raii.hpp"
#include "core/download_controller.hpp"
#include "ipc/ipc_server.hpp"
#include "ui/application/ui_task_runner.hpp"
#include "ui/design_system.hpp"
#include "ui/render_cache.hpp"
#include "ui/win32_main_window.hpp"

namespace radium::ui {

extern UINT g_msgTaskbarButtonCreated;

struct ConflictCommitPayload {
    bool success{false};
    std::string task_id;
    std::string error_message;
    std::string settings_warning;
};

struct TaskNotificationPayload { std::string task_id; std::wstring title; std::wstring message; bool success{false}; };
struct UpdateCheckPayload { std::wstring title; std::wstring message; std::wstring release_url; bool available{false}; bool matching_installer{false}; };


void StartGitHubUpdateCheck(HWND hwnd, UiTaskRunner& runner, std::shared_ptr<std::atomic<bool>> alive_flag);
struct ProbeResultPayload {
    uint64_t request_id{0};
    int64_t content_length{-1};
    bool success{false};
    bool range_supported{false};
    std::string final_filename;
};
constexpr UINT IDT_UI_REFRESH      = 1001;
constexpr int  IDC_SEARCH_EDIT     = 1101;

struct OfferNotificationData {
    TaskModel draft_task;
    std::string task_id;
    std::string url;
    std::string file_name;
    std::string save_dir;
    uint64_t file_size{0};
    std::map<std::string, std::string> headers;
    std::map<std::string, std::string> auth_headers;
    std::string speculative_tx_id;
    bool has_precomputed_conflict{false};
    DownloadController::IncomingConflictReport precomputed_conflict;

    OfferNotificationData() = default;
    explicit OfferNotificationData(TaskModel t)
        : draft_task(std::move(t)),
          task_id(draft_task.task_id),
          url(draft_task.url),
          file_name(draft_task.file_name),
          save_dir(draft_task.save_dir),
          file_size(draft_task.total_bytes),
          headers(draft_task.headers),
          auth_headers(draft_task.auth_headers) {}
};

struct TorrentFetchPayload {
    OfferNotificationData offer;
    std::string metainfo_path;
    std::string error_message;
    std::string target_save_dir;
    bool has_parsed_info{false};
    torrent::TorrentInfo parsed_info;
    bool has_precomputed_conflict{false};
    DownloadController::IncomingConflictReport precomputed_conflict;
};


bool IsRemoteTorrentUrl(std::string_view url);
bool IsRemoteTorrentOffer(const OfferNotificationData& offer);
Result<std::string> FetchTorrentMetainfo(const OfferNotificationData& offer);

struct TorrentMetadataSelectionRequest {
    torrent::TorrentInfo* info{nullptr};
    bool accepted{false};
};

constexpr int IDM_TRAY_SHOW        = 2001;
constexpr int IDM_TRAY_HIDE        = 2002;
constexpr int IDM_TRAY_PAUSE_ALL   = 2003;
constexpr int IDM_TRAY_RESUME_ALL  = 2004;
constexpr int IDM_TRAY_EXIT        = 2005;

constexpr int IDM_CTX_START        = 3001;
constexpr int IDM_CTX_PAUSE        = 3002;
constexpr int IDM_CTX_RESUME       = 3003;
constexpr int IDM_CTX_RETRY        = 3004;
constexpr int IDM_CTX_CANCEL       = 3005;
constexpr int IDM_CTX_OPEN_FILE    = 3006;
constexpr int IDM_CTX_OPEN_FOLDER  = 3007;
constexpr int IDM_CTX_REMOVE_LIST  = 3008;
constexpr int IDM_CTX_DELETE_DISK  = 3009;
constexpr int IDM_CTX_SETTINGS     = 3010;
constexpr int IDM_CTX_BROWSER_STAT = 3011;
constexpr int IDM_CTX_STARTUP_LOG  = 3026;
constexpr int IDM_CTX_ABOUT        = 3012;
constexpr int IDM_CTX_ANTIVIRUS    = 3013;
constexpr int IDM_CTX_ZIP_PREVIEW   = 3014;
constexpr int IDM_CTX_EXPORT_TASKS  = 3015;
constexpr int IDM_CTX_IMPORT_TASKS  = 3016;
constexpr int IDM_CTX_OPEN_TORRENT  = 3025;
constexpr int IDM_CTX_RENAME        = 3017;
constexpr int IDM_CTX_MOVE_TO       = 3018;
constexpr int IDM_CTX_COPY_URL      = 3019;
constexpr int IDM_CTX_REFRESH_URL   = 3020;
constexpr int IDM_CTX_ADD_MIRROR    = 3021;
constexpr int IDM_CTX_SCHEDULE      = 3022;
constexpr int IDM_CTX_SPEED_LIMIT   = 3024;
constexpr int IDM_CTX_FILE_INTEGRITY = 3023;
constexpr int IDM_CTX_TORRENT_SWARM  = 3027;
constexpr int IDM_CTX_TORRENT_ADD_TRACKER = 3028;
constexpr int IDM_CTX_TORRENT_SEQUENTIAL  = 3029;
constexpr int IDM_CTX_CREATE_TORRENT      = 3030;
constexpr int IDM_CTX_SITE_GRABBER        = 3031;
constexpr int IDM_CTX_QUEUE_MANAGER       = 3032;
constexpr int IDM_CTX_DROP_TARGET         = 3033;
constexpr int IDM_CTX_BATCH_URL           = 3034;
constexpr int IDM_CTX_TRAY_PROGRESS       = 3035;
constexpr int IDM_CTX_EXPORT_EF2          = 3036;
constexpr int IDM_CTX_EXTRACT_ARCHIVE     = 3037;
constexpr int IDM_CTX_TRIM_VIDEO          = 3038;
constexpr int IDM_CTX_IMPORT_EF2          = 3037;
constexpr int IDM_CTX_PRIORITY_HIGH       = 3038;
constexpr int IDM_CTX_PRIORITY_NORMAL     = 3039;
constexpr int IDM_CTX_PRIORITY_LOW        = 3040;
constexpr int IDM_CTX_PREVIEW_DOWNLOAD    = 3041;
constexpr int IDM_CTX_RETRY_DEBRID        = 3042;
constexpr int IDM_CTX_VERIFY_REPAIR       = 3043;
constexpr int IDM_CTX_LINK_GRABBER        = 3044;
constexpr int IDM_CTX_HELPER_TOOLS        = 3045;
constexpr int IDM_CTX_SUBTITLES_ONLY      = 3046;
constexpr int IDM_CTX_MEGA_FOLDER_PICKER  = 3047;
constexpr int IDM_CTX_MANAGE_DEVICES      = 3048;
constexpr int IDM_CTX_TORRENT_BLOCKLIST   = 3049;
constexpr int IDM_CTX_TORRENT_RSS         = 3050;
constexpr int IDM_CTX_STATISTICS          = 3052;
constexpr int IDM_CTX_TASK_DETAILS        = 3053;
constexpr int IDM_CTX_TORRENT_SEED_LIMIT  = 3054;
constexpr int IDM_CTX_MINI_MODE           = 3055;
constexpr int IDM_CTX_TORRENT_LIMITS      = 3056;
constexpr int IDM_CTX_TORRENT_FIRST_LAST  = 3057;
constexpr int IDM_CTX_EXTRACT_7ZIP        = 3058;
constexpr int IDM_CTX_THEME_PICKER_BASE   = 3060; // 3060..3069 (10 curated presets)
constexpr int IDM_CTX_THEME_PICKER_END    = 3069;
constexpr int IDM_CTX_COPY_FILE_DROP      = 3070;
constexpr int IDM_CTX_LOAD_THEME_JSON     = 3071;
constexpr int IDM_CTX_FIRST_RUN_WIZARD    = 3072;
constexpr int IDM_CTX_REPORT_BUG_DIAG     = 3073;
constexpr int IDM_CTX_TORRENT_ADD_WEBSEED = 3074;
constexpr int IDHOT_SHOW_RADIUM           = 9001;

struct Win32WindowContext {
    DesktopView* view{nullptr};
    DownloadController* controller{nullptr};
    HWND hwnd{nullptr};
    HWND hSearchEdit{nullptr};
    HWND hThemeTooltip{nullptr};
    NOTIFYICONDATAW nid{};
    bool tray_added{false};
    std::set<std::string> notified_failure_task_ids;
    HWND hDropTargetWnd{nullptr};
    bool clipboard_listener_added{false};
    bool hotkey_registered{false};
    bool ole_initialized{false};
    std::string last_clipboard_url;
    bool is_dragging_vscroll{false};
    int vscroll_drag_start_y{0};
    size_t vscroll_drag_start_offset{0};
    bool is_vscroll_hovered{false};
    // Smooth scroll (pixel-interpolated wheel deceleration)
    double smooth_scroll_pos{0.0};
    double smooth_scroll_target{0.0};
    bool smooth_scroll_timer_active{false};
    // Marquee (rubber-band) selection state
    bool marquee_pending{false};
    bool marquee_active{false};
    bool marquee_ctrl{false};
    POINT marquee_start{0, 0};
    POINT marquee_current{0, 0};
    std::set<std::string> marquee_base_selection;
    std::string last_click_anchor_id;
    ITaskbarList3* pTaskbarList{nullptr};
    bool com_initialized{false};
    TaskbarProgressInfo last_taskbar_info{};
    bool taskbar_info_initialized{false};
    bool mouse_tracking_active{false};
    bool language_button_pressed{false};
    ULONGLONG last_language_menu_closed_ms{0};
    bool settings_dropdown_open{false};
    std::string active_settings_dropdown_key;
    std::string pending_settings_dropdown_key;
    std::string last_settings_dropdown_key;
    ULONGLONG last_settings_dropdown_closed_ms{0};
    std::string conflict_dialog_task_id;
    std::wstring conflict_dialog_path;
    int conflict_dialog_rename_number{1};
    bool conflict_dialog_remember{false};
    struct PendingConflictItem {
        TaskModel draft_task;
        std::optional<torrent::TorrentInfo> torrent_info;
        std::string torrent_metainfo_path;
        DownloadController::IncomingConflictReport report;
        bool start_immediately{true};
        bool is_from_new_download_dialog{false};
        bool is_existing_controller_task{false};
    };
    std::deque<PendingConflictItem> pending_conflicts;
    HWND hConflictRenameEdit{nullptr};
    HWND hTorrentLoadingDlg{nullptr};
    std::string conflict_validation_error;
    bool conflict_dialog_processing{false};
    ConflictPolicy conflict_dialog_processing_choice{ConflictPolicy::kPrompt};
    ipc::IpcServer* ipc_server{nullptr};
    WNDPROC orig_search_proc{nullptr};
    win32::UniqueHFont hEditFont;
    bool was_active_last_tick{false};
    IRawElementProviderSimple* pUiaProvider{nullptr};
    WindowPaintResources render_cache;
    uint64_t last_timer_meta_gen{0};
    uint64_t last_timer_prog_gen{0};
    win32::UniqueHBrush search_edit_brush;
    COLORREF last_search_brush_color{CLR_INVALID};
    std::shared_ptr<std::atomic<bool>> alive_flag{std::make_shared<std::atomic<bool>>(true)};
    UiTaskRunner task_runner{4};
};

constexpr int IDC_CONFLICT_RENAME_EDIT = 1199;
struct ConflictDialogLayout { RECT card, path, rename_edit, checkbox, rename, overwrite, abort, close; };
ConflictDialogLayout ComputeConflictDialogLayout(int client_w, int client_h, int dpi);
bool MarkTaskAsFileConflict(DownloadController& controller, const TaskModel& task);
bool TryShowExistingConflictInsteadOfNewDownload(
    HWND main_hwnd,
    DownloadController& controller,
    const std::string& url,
    const std::string& suggested_filename,
    const std::string& requested_save_dir,
    const std::string& existing_task_id = "");
void SyncConflictRenameEdit(Win32WindowContext& ctx, const std::string& suggested_name);
void HideConflictRenameEdit(Win32WindowContext& ctx);
void ActivatePendingConflict(Win32WindowContext& ctx, const Win32WindowContext::PendingConflictItem& item);
void EnqueueConflictPrompt(Win32WindowContext& ctx, Win32WindowContext::PendingConflictItem item);
void RefreshConflictDialog(Win32WindowContext& ctx);
bool ResolveConflictDialog(Win32WindowContext& ctx, ConflictPolicy choice);
bool CommitInlineConflictDialog(Win32WindowContext& ctx, ConflictPolicy choice);

} // namespace radium::ui
#endif
