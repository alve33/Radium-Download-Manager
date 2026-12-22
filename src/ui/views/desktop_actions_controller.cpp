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
#include <shellapi.h>
#include "ui/dialogs/add_torrent_dialog.hpp"
#endif

namespace radium::ui {

// -----------------------------------------------------------------------------
// Dialog & Toolbar Action Controllers
// -----------------------------------------------------------------------------


Result<TaskModel> DesktopView::SubmitAddDownloadDialog(const AddDownloadDialogInput& input) {
    bool is_ftp = (input.url.find("ftp://") == 0);
    bool is_torrent = (input.url.find("magnet:?") == 0 || input.url.rfind(".torrent") != std::string::npos);
    bool is_rtsp_mms = (input.url.find("rtsp://") == 0 || input.url.find("mms://") == 0);

#ifdef _WIN32
    if (is_torrent && input.url.rfind(".torrent") != std::string::npos && m_hwnd && IsWindow(m_hwnd)) {
        std::error_code torrent_ec;
        if (std::filesystem::exists(input.url, torrent_ec)) {
            auto parsed_torrent = torrent::TorrentParser::ParseTorrentFile(input.url);
            if (parsed_torrent.ok()) {
                auto tinfo = std::move(*parsed_torrent.value);
                const auto saved_settings = m_controller.GetSettings();
                std::string target_save = input.save_dir.empty()
                    ? (saved_settings.last_download_dir.empty() ? saved_settings.default_download_dir : saved_settings.last_download_dir)
                    : input.save_dir;
                bool start_torrent = input.start_immediately;
                AddTorrentDialogResult dlg_res;
                if (!ShowAddTorrentDialogWin32(m_hwnd, *this, m_controller, tinfo, input.url, target_save, start_torrent,
                                               &target_save, &start_torrent, nullptr, &dlg_res)) {
                    m_last_feedback_message = "Torrent file selection canceled";
                    return Result<TaskModel>::Err("ERR_TORRENT_SELECTION_CANCELED", "Torrent file selection canceled");
                }
                TaskModel t;
                t.task_type = TaskType::kTorrent;
                t.url = input.url;
                t.file_name = tinfo.name.empty() ? std::filesystem::path(input.url).filename().string() : tinfo.name;
                t.save_dir = target_save;
                t.category = dlg_res.category.empty() ? "Torrents" : dlg_res.category;
                t.total_bytes = tinfo.selected_bytes();
                t.torrent_sequential = dlg_res.sequential_download;
                t.torrent_first_last_priority = dlg_res.first_last_piece_priority;
                t.torrent_skip_hash_check = dlg_res.skip_hash_check;
                t.torrent_content_layout = dlg_res.content_layout;
                if (dlg_res.add_to_queue_top) t.queue_order = -1;
                for (const auto& file : tinfo.files) {
                    t.torrent_file_paths.push_back(file.relative_path.generic_string());
                    t.torrent_file_selection.push_back(file.selected ? 1 : 0);
                    t.torrent_file_priorities.push_back(file.selected ? file.priority : 0);
                }
                auto res = m_controller.AddTask(std::move(t), start_torrent, false);
                if (res.ok()) {
                    if (dlg_res.remember_save_path) {
                        m_controller.RememberDownloadDirectory(target_save);
                    }
                    m_selected_task_id = res.value->task_id;
                    ScrollTaskIntoView(res.value->task_id, true);
                    m_last_feedback_message = "Added download: " + res.value->file_name;
                }
                return res;
            }
        }
    }
#endif

    if (!is_ftp && !is_torrent && !is_rtsp_mms) {
        auto parsed = brisk::HttpClient::ParseUrl(input.url);
        if (!parsed.ok()) {
            m_last_feedback_message = "Invalid URL: " + parsed.error->message;
            return Result<TaskModel>::Err(parsed.error->code, parsed.error->message);
        }
    }

    TaskModel t;
    t.url = input.url;
    t.file_name = input.custom_filename;
    t.save_dir = input.save_dir;
    t.max_connections = std::clamp(input.max_connections, 1u, 32u);
    t.scheduled = input.scheduled;
    t.schedule_time_local = input.schedule_time_local;

    bool is_youtube = (input.url.find("youtube.com") != std::string::npos || input.url.find("youtu.be") != std::string::npos);
    if (is_ftp) {
        t.task_type = TaskType::kFtp;
    } else if (is_torrent) {
        t.task_type = TaskType::kTorrent;
    } else if (is_rtsp_mms) {
        t.task_type = TaskType::kRtsp;
        t.category = "Video";
    } else if (input.is_stream || is_youtube || input.url.find(".m3u8") != std::string::npos) {
        t.task_type = TaskType::kStreamHls;
        t.category = "Video";
        t.stream_options.video_filter = input.video_filter.empty() ? "best" : input.video_filter;
        t.stream_options.audio_filter = input.audio_filter.empty() ? "best" : input.audio_filter;
        t.stream_options.subtitle_filter = input.subtitle_filter.empty() ? "all" : input.subtitle_filter;
        t.stream_options.output_format = (input.output_format == "mkv") ? "mkv" : "mp4";
        t.stream_options.embed_subtitles = input.embed_subtitles;
        t.stream_options.download_sections = input.download_sections;
        t.stream_options.force_keyframes_at_cuts = input.force_keyframes_at_cuts;
    } else if (input.url.find(".mpd") != std::string::npos) {
        t.task_type = TaskType::kStreamDash;
        t.category = "Video";
        t.stream_options.video_filter = input.video_filter.empty() ? "best" : input.video_filter;
        t.stream_options.audio_filter = input.audio_filter.empty() ? "best" : input.audio_filter;
        t.stream_options.subtitle_filter = input.subtitle_filter.empty() ? "all" : input.subtitle_filter;
        t.stream_options.output_format = (input.output_format == "mkv") ? "mkv" : "mp4";
        t.stream_options.embed_subtitles = input.embed_subtitles;
        t.stream_options.download_sections = input.download_sections;
        t.stream_options.force_keyframes_at_cuts = input.force_keyframes_at_cuts;
    } else {
        t.task_type = TaskType::kHttpFile;
    }

    if (t.file_name.empty()) {
        if (is_youtube) {
            t.file_name = "youtube_video.mp4";
        } else if (is_torrent && input.url.rfind(".torrent") != std::string::npos) {
            t.file_name = std::filesystem::path(input.url).filename().string();
        } else if (is_torrent) {
            t.file_name = "torrent_download";
        } else {
            auto derived = PathSanitizer::ExtractFromUrl(t.url);
            t.file_name = derived.empty() ? "download" : derived;
        }
    }

    if (input.total_bytes > 0) {
        t.total_bytes = input.total_bytes;
    }
    if (input.range_probed) {
        t.range_supported = input.range_supported;
    }

    const std::string selected_dir = t.save_dir;
    auto res = m_controller.AddTask(std::move(t), input.start_immediately, false);
    if (res.ok()) {
        const auto saved_dir = selected_dir.empty() ? res.value->save_dir : selected_dir;
        m_controller.RememberDownloadDirectory(saved_dir);
        m_selected_task_id = res.value->task_id;
        ScrollTaskIntoView(res.value->task_id, true);
        m_last_feedback_message = "Added download: " + res.value->file_name;
    } else {
        m_last_feedback_message = "Failed to add download: " + res.error->message;
    }
    return res;
}

Result<stream::StreamProbeResult> DesktopView::ProbeStreamForDialog(
    const std::string& manifest_url,
    const std::map<std::string, std::string>& headers,
    const std::map<std::string, std::string>& auth_headers) {
    auto res = m_controller.ProbeStream(manifest_url, headers, auth_headers);
    if (!res.ok()) {
        m_last_feedback_message = "Stream probe failed: " + res.error->message;
    } else {
        m_last_feedback_message = "Discovered " + std::to_string(res.value->tracks.size()) + " stream tracks";
    }
    return res;
}

void DesktopView::ProbeStreamForDialogAsync(
    const std::string& manifest_url,
    const std::map<std::string, std::string>& headers,
    const std::map<std::string, std::string>& auth_headers,
    std::function<void(Result<stream::StreamProbeResult>)> on_done) {
    auto* controller = &m_controller;
    auto alive = m_task_runner.AliveFlag();
    m_task_runner.Post([controller, alive, manifest_url, headers, auth_headers, on_done = std::move(on_done)]() {
        if (!alive || !alive->load(std::memory_order_acquire)) return;
        auto res = controller->ProbeStream(manifest_url, headers, auth_headers);
        if (on_done && alive->load(std::memory_order_acquire)) {
            on_done(std::move(res));
        }
    });
}

Result<TaskModel> DesktopView::ConfirmStreamSelectionDialog(
    const stream::StreamProbeResult& probe_result,
    const std::string& page_title,
    const std::string& save_dir,
    const StreamSelectionOptions& chosen_options,
    const std::map<std::string, std::string>& headers,
    const std::map<std::string, std::string>& auth_headers) {

    if (probe_result.tracks.empty()) {
        return Result<TaskModel>::Err("ERR_STREAM_NO_TRACKS", "Cannot create stream task from empty track list");
    }

    TaskModel t;
    t.url = probe_result.manifest_url;
    t.task_type = (probe_result.manifest_url.find(".mpd") != std::string::npos)
                      ? TaskType::kStreamDash
                      : TaskType::kStreamHls;
    std::string fmt = (chosen_options.output_format == "mkv") ? "mkv" : "mp4";
    if (!page_title.empty()) {
        t.file_name = PathSanitizer::SanitizeFileName(page_title) + "." + fmt;
    }
    t.save_dir = save_dir;
    t.headers = headers;
    t.auth_headers = auth_headers;
    t.stream_options = chosen_options;
    t.stream_options.output_format = fmt;

    const std::string selected_dir = t.save_dir;
    auto res = m_controller.AddTask(std::move(t), true, false);
    if (res.ok()) {
        m_controller.RememberDownloadDirectory(selected_dir.empty() ? res.value->save_dir : selected_dir);
        m_selected_task_id = res.value->task_id;
        ScrollTaskIntoView(res.value->task_id, true);
        m_last_feedback_message = "Queued stream download: " + res.value->file_name;
    }
    return res;
}

Result<void> DesktopView::TriggerToolbarAction(ToolbarActionId action_id) {
    switch (action_id) {
        case ToolbarActionId::kStartAll:     return ActionStartAll();
        case ToolbarActionId::kPauseAll:     return ActionPauseAll();
        case ToolbarActionId::kStart:        return ActionStartSelected();
        case ToolbarActionId::kPause:        return ActionPauseSelected();
        case ToolbarActionId::kResume:       return ActionResumeSelected();
        case ToolbarActionId::kRetry:        return ActionRetrySelected();
        case ToolbarActionId::kCancel:       return ActionCancelSelected();
        case ToolbarActionId::kRemove: {
            return ActionRemoveSelectedFromList();
        }
        case ToolbarActionId::kClearHistory: {
            auto r = ActionClearCompletedHistory();
            return r.ok() ? Result<void>::Ok() : Result<void>::Err(r.error->code, r.error->message);
        }
        case ToolbarActionId::kOpenFolder: {
            auto r = ActionOpenDestinationFolder(false);
            return r.ok() ? Result<void>::Ok() : Result<void>::Err(r.error->code, r.error->message);
        }
        case ToolbarActionId::kAddUrl:
            m_last_feedback_message = "Opened Add Download Dialog";
            return Result<void>::Ok();
        case ToolbarActionId::kSettings:
            OpenSettingsCenter(SettingsCategory::kGeneral);
            return Result<void>::Ok();
    }
    return Result<void>::Ok();
}

Result<void> DesktopView::TriggerRowPrimaryAction(const std::string& task_id) {
    SelectTask(task_id);
    auto t = m_controller.GetTask(task_id);
    if (!t.has_value()) return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
    switch (t->state) {
        case TaskState::kDownloading:
        case TaskState::kProbing:
        case TaskState::kQueued:
            return ActionPauseSelected();
        case TaskState::kPaused:
            return ActionResumeSelected();
        case TaskState::kFailed:
        case TaskState::kCanceled:
            return ActionRetrySelected();
        case TaskState::kCompleted: {
            auto r = ActionOpenCompletedFile(false);
            return r.ok() ? Result<void>::Ok() : Result<void>::Err(r.error->code, r.error->message);
        }
        default:
            return Result<void>::Ok();
    }
}

Result<void> DesktopView::ActionStartAll() {
    auto all = m_controller.ListTasks();
    size_t count = 0;
    for (const auto& t : all) {
        if ((t.state == TaskState::kPaused || t.state == TaskState::kFailed || t.state == TaskState::kQueued) && !t.scheduled) {
            count++;
            TriggerActionPulse(t.task_id, "start");
        }
    }
    m_controller.StartAllTasks();
    if (count > 0) {
        m_last_feedback_message = "Started " + std::to_string(count) + " download(s)";
    } else {
        m_last_feedback_message = "No paused downloads to start";
    }
    return Result<void>::Ok();
}

Result<void> DesktopView::ActionPauseAll() {
    auto all = m_controller.ListTasks();
    size_t count = 0;
    for (const auto& t : all) {
        if (t.state == TaskState::kQueued || t.state == TaskState::kProbing ||
            t.state == TaskState::kDownloading || t.state == TaskState::kMuxing) {
            count++;
            TriggerActionPulse(t.task_id, "pause");
        }
    }
    m_controller.PauseAllTasks();
    if (count > 0) {
        m_last_feedback_message = "Paused " + std::to_string(count) + " download(s)";
    } else {
        m_last_feedback_message = "No active downloads to pause";
    }
    return Result<void>::Ok();
}

Result<void> DesktopView::ActionStartSelected() {
    if (m_checked_task_ids.empty() && m_selected_task_id.empty()) return Result<void>::Err("ERR_NO_SELECTION", "No task selected");
    std::set<std::string> ids = m_checked_task_ids;
    if (ids.empty()) ids.insert(m_selected_task_id);
    Result<void> last_res = Result<void>::Ok();
    for (const auto& id : ids) {
        TriggerActionPulse(id, "start");
        auto r = m_controller.StartTask(id);
        if (!r.ok()) last_res = r;
    }
    m_last_feedback_message = last_res.ok() ? "Started task(s)" : last_res.error->message;
    return last_res;
}

Result<void> DesktopView::ActionPauseSelected() {
    if (m_checked_task_ids.empty() && m_selected_task_id.empty()) return Result<void>::Err("ERR_NO_SELECTION", "No task selected");
    std::set<std::string> ids = m_checked_task_ids;
    if (ids.empty()) ids.insert(m_selected_task_id);
    Result<void> last_res = Result<void>::Ok();
    for (const auto& id : ids) {
        TriggerActionPulse(id, "pause");
        auto r = m_controller.PauseTask(id);
        if (!r.ok()) last_res = r;
    }
    m_last_feedback_message = last_res.ok() ? "Paused task(s)" : last_res.error->message;
    return last_res;
}

Result<void> DesktopView::ActionResumeSelected() {
    if (m_checked_task_ids.empty() && m_selected_task_id.empty()) return Result<void>::Err("ERR_NO_SELECTION", "No task selected");
    std::set<std::string> ids = m_checked_task_ids;
    if (ids.empty()) ids.insert(m_selected_task_id);
    Result<void> last_res = Result<void>::Ok();
    for (const auto& id : ids) {
        TriggerActionPulse(id, "resume");
        auto r = m_controller.ResumeTask(id);
        if (!r.ok()) last_res = r;
    }
    m_last_feedback_message = last_res.ok() ? "Resumed task(s)" : last_res.error->message;
    return last_res;
}

Result<void> DesktopView::ActionRetrySelected() {
    if (m_checked_task_ids.empty() && m_selected_task_id.empty()) return Result<void>::Err("ERR_NO_SELECTION", "No task selected");
    std::set<std::string> ids = m_checked_task_ids;
    if (ids.empty()) ids.insert(m_selected_task_id);
    Result<void> last_res = Result<void>::Ok();
    for (const auto& id : ids) {
        TriggerActionPulse(id, "retry");
        auto r = m_controller.RetryTask(id);
        if (!r.ok()) last_res = r;
    }
    m_last_feedback_message = last_res.ok() ? "Retrying task(s)" : last_res.error->message;
    return last_res;
}

Result<void> DesktopView::ActionCancelSelected() {
    if (m_checked_task_ids.empty() && m_selected_task_id.empty()) return Result<void>::Err("ERR_NO_SELECTION", "No task selected");
    std::set<std::string> ids = m_checked_task_ids;
    if (ids.empty()) ids.insert(m_selected_task_id);
    Result<void> last_res = Result<void>::Ok();
    for (const auto& id : ids) {
        auto r = m_controller.CancelTask(id, false);
        if (!r.ok()) last_res = r;
    }
    m_last_feedback_message = last_res.ok() ? "Canceled task(s)" : last_res.error->message;
    return last_res;
}

Result<void> DesktopView::ActionRemoveSelectedFromList() {
    if (m_checked_task_ids.empty() && m_selected_task_id.empty()) return Result<void>::Err("ERR_NO_SELECTION", "No task selected");
    std::set<std::string> ids = m_checked_task_ids;
    if (ids.empty()) ids.insert(m_selected_task_id);
    Result<void> last_res = Result<void>::Ok();
    for (const auto& id : ids) {
        auto r = m_controller.RemoveTask(id, false);
        if (!r.ok()) last_res = r;
    }
    m_checked_task_ids.clear();
    m_select_all_checked = false;
    SelectFirstRow();
    m_last_feedback_message = last_res.ok() ? "Removed task(s) from list (completed file kept on disk)" : last_res.error->message;
    return last_res;
}

Result<void> DesktopView::ActionDeleteSelectedWithFile() {
    if (m_checked_task_ids.empty() && m_selected_task_id.empty()) return Result<void>::Err("ERR_NO_SELECTION", "No task selected");
    std::set<std::string> ids = m_checked_task_ids;
    if (ids.empty()) ids.insert(m_selected_task_id);
    Result<void> last_res = Result<void>::Ok();
    for (const auto& id : ids) {
        auto r = m_controller.RemoveTask(id, true);
        if (!r.ok()) last_res = r;
    }
    m_checked_task_ids.clear();
    m_select_all_checked = false;
    SelectFirstRow();
    m_last_feedback_message = last_res.ok() ? "Deleted task(s) and removed output file from disk" : last_res.error->message;
    return last_res;
}

Result<void> DesktopView::ActionMoveSelectedToRecycleBin() {
    if (m_checked_task_ids.empty() && m_selected_task_id.empty()) return Result<void>::Err("ERR_NO_SELECTION", "No task selected");
    std::set<std::string> ids = m_checked_task_ids;
    if (ids.empty()) ids.insert(m_selected_task_id);
    Result<void> last_res = Result<void>::Ok();
    for (const auto& id : ids) {
        auto t = m_controller.GetTask(id);
        if (t.has_value()) {
            std::filesystem::path fp = std::filesystem::path(t->save_dir) / t->file_name;
            std::error_code ec;
            if (std::filesystem::exists(fp, ec)) {
#ifdef _WIN32
                std::wstring wpath = fp.wstring();
                wpath.push_back(L'\0'); // Double-null terminated buffer for SHFileOperationW
                SHFILEOPSTRUCTW op{};
                op.wFunc = FO_DELETE;
                op.pFrom = wpath.c_str();
                op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
                int ret = SHFileOperationW(&op);
                if (ret != 0 || op.fAnyOperationsAborted) {
                    last_res = Result<void>::Err("ERR_RECYCLE_BIN_FAILED", "Failed to move file to Recycle Bin: error code " + std::to_string(ret));
                    continue; // Do not remove task if file operation failed
                }
#else
                std::filesystem::remove(fp, ec);
#endif
            }
        }
        auto r = m_controller.RemoveTask(id, false);
        if (!r.ok()) last_res = r;
    }
    m_checked_task_ids.clear();
    m_select_all_checked = false;
    SelectFirstRow();
    m_last_feedback_message = last_res.ok() ? "Moved file(s) to Recycle Bin and removed task(s) from list" : last_res.error->message;
    return last_res;
}

Result<int> DesktopView::ActionClearCompletedHistory() {
    auto r = m_controller.ClearCompletedHistory();
    if (r.ok()) {
        m_last_feedback_message = "Cleared " + std::to_string(*r.value) + " completed/canceled item(s) from history";
    }
    return r;
}

DesktopView::FileOpenProbeResult DesktopView::ProbeCompletedTaskFile(const TaskModel& task) {
    FileOpenProbeResult res;

    const std::string& save_dir = task.save_dir;
    std::string file_name = task.file_name;
    if (task.task_type == TaskType::kTorrent && file_name.empty() && task.torrent_file_paths.size() == 1) {
        file_name = task.torrent_file_paths.front();
    }

    if (save_dir.empty() || file_name.empty() ||
        save_dir.find('\0') != std::string::npos ||
        file_name.find('\0') != std::string::npos ||
        file_name == "." || file_name == "..") {
        res.status = FileOpenProbeStatus::kInvalidPath;
        res.error_code = "ERR_INVALID_PATH";
        res.dialog_title = "Invalid File Path";
        res.dialog_message = "The recorded file path for this download is invalid and cannot be opened.";
        return res;
    }

    const std::filesystem::path fp = PathSanitizer::Utf8ToPath(save_dir) / PathSanitizer::Utf8ToPath(file_name);
    if (fp.empty()) {
        res.status = FileOpenProbeStatus::kInvalidPath;
        res.error_code = "ERR_INVALID_PATH";
        res.dialog_title = "Invalid File Path";
        res.dialog_message = "The recorded file path for this download is invalid and cannot be opened.";
        return res;
    }

    res.resolved_path = fp;

#ifdef _WIN32
    const std::wstring wpath = fp.wstring();
    const DWORD attrs = GetFileAttributesW(wpath.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES) {
        res.status = FileOpenProbeStatus::kExists;
        return res;
    }

    const DWORD err = GetLastError();
    if (err == ERROR_INVALID_NAME || err == ERROR_BAD_PATHNAME ||
        err == ERROR_FILENAME_EXCED_RANGE || err == ERROR_DIRECTORY) {
        res.status = FileOpenProbeStatus::kInvalidPath;
        res.error_code = "ERR_INVALID_PATH";
        res.dialog_title = "Invalid File Path";
        res.dialog_message = "The recorded file path for this download is invalid and cannot be opened.";
        return res;
    }

    if (err == ERROR_ACCESS_DENIED || err == ERROR_NETWORK_ACCESS_DENIED ||
        err == ERROR_BAD_NETPATH || err == ERROR_BAD_NET_NAME ||
        err == ERROR_NETNAME_DELETED || err == ERROR_BAD_NET_RESP ||
        err == ERROR_NOT_READY || err == ERROR_DEV_NOT_EXIST ||
        err == ERROR_INVALID_DRIVE || err == ERROR_UNRECOGNIZED_VOLUME ||
        err == ERROR_LOGON_FAILURE || err == ERROR_SHARING_VIOLATION ||
        err == ERROR_LOCK_VIOLATION) {
        res.status = FileOpenProbeStatus::kInaccessible;
        res.error_code = "ERR_FILE_INACCESSIBLE";
        res.dialog_title = "Unable to Access File";
        res.dialog_message = "The file location cannot be accessed. Check your permissions or make sure the drive or network location is available.";
        return res;
    }

    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
        if (err == ERROR_PATH_NOT_FOUND && fp.has_root_name()) {
            const std::wstring root = fp.root_name().wstring();
            if (root.size() == 2 && root[1] == L':' &&
                GetDriveTypeW((root + L"\\").c_str()) == DRIVE_NO_ROOT_DIR) {
                res.status = FileOpenProbeStatus::kInaccessible;
                res.error_code = "ERR_FILE_INACCESSIBLE";
                res.dialog_title = "Unable to Access File";
                res.dialog_message = "The file location cannot be accessed. Check your permissions or make sure the drive or network location is available.";
                return res;
            }
        }
        res.status = FileOpenProbeStatus::kNotFound;
        res.error_code = "ERR_FILE_MISSING";
        res.dialog_title = "File Not Found";
        res.dialog_message = "This file no longer exists at its original location. It may have been deleted or moved.";
        return res;
    }

    res.status = FileOpenProbeStatus::kFilesystemError;
    res.error_code = "ERR_FILESYSTEM";
    res.dialog_title = "Unable to Open File";
    res.dialog_message = "A filesystem error occurred while checking this file. It could not be opened.";
    return res;
#else
    std::error_code ec;
    const auto st = std::filesystem::status(fp, ec);
    if (!ec && std::filesystem::exists(st)) {
        res.status = FileOpenProbeStatus::kExists;
        return res;
    }
    if (!ec || ec == std::errc::no_such_file_or_directory) {
        res.status = FileOpenProbeStatus::kNotFound;
        res.error_code = "ERR_FILE_MISSING";
        res.dialog_title = "File Not Found";
        res.dialog_message = "This file no longer exists at its original location. It may have been deleted or moved.";
        return res;
    }
    if (ec == std::errc::permission_denied || ec == std::errc::no_such_device) {
        res.status = FileOpenProbeStatus::kInaccessible;
        res.error_code = "ERR_FILE_INACCESSIBLE";
        res.dialog_title = "Unable to Access File";
        res.dialog_message = "The file location cannot be accessed. Check your permissions or make sure the drive or network location is available.";
        return res;
    }
    if (ec == std::errc::invalid_argument || ec == std::errc::filename_too_long ||
        ec == std::errc::not_a_directory) {
        res.status = FileOpenProbeStatus::kInvalidPath;
        res.error_code = "ERR_INVALID_PATH";
        res.dialog_title = "Invalid File Path";
        res.dialog_message = "The recorded file path for this download is invalid and cannot be opened.";
        return res;
    }
    res.status = FileOpenProbeStatus::kFilesystemError;
    res.error_code = "ERR_FILESYSTEM";
    res.dialog_title = "Unable to Open File";
    res.dialog_message = "A filesystem error occurred while checking this file. It could not be opened.";
    return res;
#endif
}

Result<std::filesystem::path> DesktopView::ActionOpenCompletedFile(bool dry_run) {
    if (m_selected_task_id.empty()) {
        return Result<std::filesystem::path>::Err("ERR_NO_SELECTION", "No task selected");
    }
    auto t = m_controller.GetTask(m_selected_task_id);
    if (!t.has_value()) {
        return Result<std::filesystem::path>::Err("ERR_NOT_FOUND", "Task not found");
    }
    if (t->error_code == "ERR_THREAT_DETECTED" || t->status_detail.find("Threat detected") != std::string::npos) {
        m_last_feedback_message = "Security Block: Cannot open file because an antivirus threat was detected!";
        return Result<std::filesystem::path>::Err("ERR_THREAT_DETECTED", m_last_feedback_message);
    }
    if (t->state != TaskState::kCompleted) {
        return Result<std::filesystem::path>::Err("ERR_NOT_COMPLETED", "File is not yet completed");
    }

    auto notify_user = [this, dry_run](const std::string& title, const std::string& message, bool is_error) {
        if (dry_run) return;
        if (m_message_dialog_cb) {
            m_message_dialog_cb(title, message, is_error);
            return;
        }
#ifdef _WIN32
        MessageBoxW(m_hwnd,
                    Utf8ToW(message).c_str(),
                    Utf8ToW(title).c_str(),
                    MB_OK | (is_error ? MB_ICONERROR : MB_ICONWARNING));
#else
        (void)title;
        (void)message;
        (void)is_error;
#endif
    };

    const auto probe = ProbeCompletedTaskFile(*t);
    if (probe.status != FileOpenProbeStatus::kExists) {
        m_last_feedback_message = probe.dialog_message;
        notify_user(probe.dialog_title,
                    probe.dialog_message,
                    probe.status == FileOpenProbeStatus::kFilesystemError);
        return Result<std::filesystem::path>::Err(probe.error_code, probe.dialog_message);
    }

    if (!dry_run) {
        if (m_file_launch_cb) {
            std::string launch_err;
            if (!m_file_launch_cb(probe.resolved_path, launch_err)) {
                if (launch_err == "ERR_FILE_MISSING") {
                    const std::string title = "File Not Found";
                    const std::string msg = "This file no longer exists at its original location. It may have been deleted or moved.";
                    m_last_feedback_message = msg;
                    notify_user(title, msg, false);
                    return Result<std::filesystem::path>::Err("ERR_FILE_MISSING", msg);
                }
                if (launch_err == "ERR_FILE_INACCESSIBLE") {
                    const std::string title = "Unable to Access File";
                    const std::string msg = "The file location cannot be accessed. Check your permissions or make sure the drive or network location is available.";
                    m_last_feedback_message = msg;
                    notify_user(title, msg, false);
                    return Result<std::filesystem::path>::Err("ERR_FILE_INACCESSIBLE", msg);
                }
                const std::string title = "Unable to Open File";
                const std::string msg = "Windows could not open this file. No default application may be associated with it, or the file could not be launched.";
                m_last_feedback_message = msg;
                notify_user(title, msg, true);
                return Result<std::filesystem::path>::Err("ERR_OPEN_FAILED", msg);
            }
        } else {
#ifdef _WIN32
            HINSTANCE res = ShellExecuteW(m_hwnd, L"open", probe.resolved_path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            const intptr_t code = reinterpret_cast<intptr_t>(res);
            if (code <= 32) {
                if (code == SE_ERR_FNF || code == SE_ERR_PNF) {
                    const std::string title = "File Not Found";
                    const std::string msg = "This file no longer exists at its original location. It may have been deleted or moved.";
                    m_last_feedback_message = msg;
                    notify_user(title, msg, false);
                    return Result<std::filesystem::path>::Err("ERR_FILE_MISSING", msg);
                }
                if (code == SE_ERR_ACCESSDENIED) {
                    const std::string title = "Unable to Access File";
                    const std::string msg = "The file location cannot be accessed. Check your permissions or make sure the drive or network location is available.";
                    m_last_feedback_message = msg;
                    notify_user(title, msg, false);
                    return Result<std::filesystem::path>::Err("ERR_FILE_INACCESSIBLE", msg);
                }
                const std::string title = "Unable to Open File";
                const std::string msg = "Windows could not open this file. No default application may be associated with it, or the file could not be launched.";
                m_last_feedback_message = msg;
                notify_user(title, msg, true);
                return Result<std::filesystem::path>::Err("ERR_OPEN_FAILED", msg);
            }
#endif
        }
    }

    m_last_feedback_message = "Opened file: " + PathSanitizer::PathToUtf8(probe.resolved_path.filename());
    return Result<std::filesystem::path>::Ok(probe.resolved_path);
}

Result<std::filesystem::path> DesktopView::ActionOpenDestinationFolder(bool dry_run) {
    if (m_selected_task_id.empty()) {
        return Result<std::filesystem::path>::Err("ERR_NO_SELECTION", "No task selected");
    }
    auto t = m_controller.GetTask(m_selected_task_id);
    if (!t.has_value()) {
        return Result<std::filesystem::path>::Err("ERR_NOT_FOUND", "Task not found");
    }
    std::filesystem::path dir(t->save_dir);
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) {
        return Result<std::filesystem::path>::Err("ERR_DIR_MISSING", "Destination folder does not exist");
    }
    if (!dry_run) {
#ifdef _WIN32
        std::filesystem::path fp = dir / t->file_name;
        if (std::filesystem::exists(fp, ec)) {
            std::wstring param = L"/select,\"" + fp.wstring() + L"\"";
            ShellExecuteW(nullptr, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOWNORMAL);
        } else {
            ShellExecuteW(nullptr, L"open", dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
#endif
    }
    m_last_feedback_message = "Opened destination folder: " + dir.string();
    return Result<std::filesystem::path>::Ok(dir);
}

void DesktopView::ActionSetConcurrentLimit(uint32_t max_tasks) {
    m_controller.SetMaxConcurrentTasks(max_tasks);
    m_draft_settings.max_concurrent_tasks = m_controller.GetMaxConcurrentTasks();
    m_last_feedback_message = "Max concurrent downloads set to " + std::to_string(m_controller.GetMaxConcurrentTasks());
}

void DesktopView::ActionSetSpeedLimit(uint64_t bps) {
    m_controller.SetGlobalSpeedLimit(bps);
    m_draft_settings.speed_limit_bps = bps;
    m_last_feedback_message = (bps == 0) ? "Speed limit set to Unlimited" : ("Speed limit set to " + FormatSpeed(bps));
}

void DesktopView::ActionSetBrowserCapture(bool enabled) {
    auto s = m_controller.GetSettings();
    s.browser_capture_enabled = enabled;
    m_controller.UpdateSettings(s);
    m_draft_settings.browser_capture_enabled = enabled;
    if (m_ipc_server) {
        m_ipc_server->SetCaptureEnabled(enabled);
    }
    m_last_feedback_message = enabled ? "Browser download capture enabled" : "Browser download capture paused";
}

Result<void> DesktopView::ActionSaveSettings(const AppSettings& settings) {
    auto val = ValidateSettingsInput(settings);
    if (!val.ok()) {
        m_settings_validation_error = val.error->message;
        m_last_feedback_message = "Settings validation failed: " + val.error->message;
        return val;
    }
    auto r = m_controller.UpdateSettings(settings);
    if (r.ok()) {
        m_draft_settings = m_controller.GetSettings();
        m_settings_validation_key.clear();
        m_settings_validation_error.clear();
        SetTheme(settings.theme, IsWindowsAppThemeLight());
        GetLocalizationManager().SetLocale(settings.language);
        m_anim.reduced_motion = settings.reduced_motion;
        if (m_ipc_server) {
            m_ipc_server->SetCaptureEnabled(settings.browser_capture_enabled);
        }
        m_last_feedback_message = "Settings saved";
    }
    return r;
}

Result<AppSettings> DesktopView::ActionRestoreDefaultSettings() {
    auto r = m_controller.RestoreDefaultSettings();
    if (r.ok()) {
        m_draft_settings = *r.value;
        m_settings_validation_key.clear();
        m_settings_validation_error.clear();
        SetTheme(r.value->theme, IsWindowsAppThemeLight());
        GetLocalizationManager().SetLocale(r.value->language);
        m_anim.reduced_motion = r.value->reduced_motion;
        if (m_ipc_server) {
            m_ipc_server->SetCaptureEnabled(r.value->browser_capture_enabled);
        }
        m_last_feedback_message = "Restored default settings";
    }
    return r;
}

void DesktopView::RefreshSystemTheme(bool os_prefers_light) {
    if (m_theme_name == "system") SetTheme("system", os_prefers_light);
}

Result<void> DesktopView::ToggleTheme() {
    AppSettings settings = m_controller.GetSettings();
    settings.theme = (m_palette.mode == ThemeMode::kLight) ? "dark" : "light";
    auto saved = m_controller.UpdateSettings(settings);
    if (!saved.ok()) return saved;
    m_draft_settings = m_controller.GetSettings();
    SetTheme(settings.theme, IsWindowsAppThemeLight());
    m_last_feedback_message = settings.theme == "light" ? "Light theme enabled" : "Dark theme enabled";
    return Result<void>::Ok();
}

Result<void> DesktopView::ActionSetTaskSpeedLimit(const std::string& task_id, uint64_t bps) {
    auto r = m_controller.SetTaskSpeedLimit(task_id, bps);
    if (r.ok()) {
        m_last_feedback_message = (bps == 0) ? "Task speed limit set to Unlimited" : ("Task speed limit set to " + FormatSpeed(bps));
    }
    return r;
}

Result<void> DesktopView::ActionAddAlternateUrl(const std::string& task_id, const std::string& alt_url) {
    auto r = m_controller.AddAlternateUrl(task_id, alt_url);
    if (r.ok()) {
        m_last_feedback_message = "Added alternate mirror URL";
    }
    return r;
}

Result<void> DesktopView::ActionSetTaskSchedule(const std::string& task_id, const std::string& start_time_local, const std::string& stop_time_local) {
    auto r = m_controller.SetTaskSchedule(task_id, start_time_local, stop_time_local);
    if (r.ok()) {
        m_last_feedback_message = "Updated task schedule";
    }
    return r;
}

Result<std::vector<crawler::GrabbedItem>> DesktopView::ActionLaunchSiteGrabber(
    const crawler::SiteGrabberConfig& cfg,
    std::atomic<bool>& cancel_requested,
    crawler::GrabbedItemCallback on_item_found) {
    m_last_feedback_message = "Running Site Grabber on " + cfg.start_url + "...";
    auto r = m_controller.CrawlSite(cfg, cancel_requested, on_item_found);
    if (r.ok()) {
        m_last_feedback_message = "Site Grabber completed. Found " + std::to_string(r.value->size()) + " media/file items.";
    } else {
        m_last_feedback_message = "Site Grabber failed: " + r.error->message;
    }
    return r;
}

bool DesktopView::HandleKeyShortcut(const std::string& key_chord) {
    if (key_chord == "Escape" || key_chord == "VK_ESCAPE") {
        if (m_settings_center_open) {
            if (HasUnsavedSettingsChanges()) {
#ifdef _WIN32
                if (m_hwnd) {
                    int res = MessageBoxW(m_hwnd, L"You have unsaved changes. Discard changes and close settings?", L"Discard Changes", MB_YESNO | MB_ICONQUESTION);
                    if (res != IDYES) return true;
                }
#endif
            }
            CloseSettingsCenter(true);
            return true;
        }
        return false;
    }
    if (key_chord == "Down" || key_chord == "VK_DOWN") {
        SelectNextRow();
        return true;
    }
    if (key_chord == "Up" || key_chord == "VK_UP") {
        SelectPrevRow();
        return true;
    }
    if (key_chord == "Home" || key_chord == "VK_HOME") {
        SelectFirstRow();
        return true;
    }
    if (key_chord == "End" || key_chord == "VK_END") {
        SelectLastRow();
        return true;
    }
    if (key_chord == "Space" || key_chord == "VK_SPACE") {
        auto tb = ComputeToolbarState();
        if (tb.can_pause) ActionPauseSelected();
        else if (tb.can_resume) ActionResumeSelected();
        return true;
    }
    if (key_chord == "Delete" || key_chord == "VK_DELETE") {
#ifdef _WIN32
        if (m_hwnd) {
            ShowDeleteConfirmationDialogWin32(m_hwnd, *this, m_controller);
            return true;
        }
#endif
        ActionRemoveSelectedFromList();
        return true;
    }
    if (key_chord == "Shift+Delete") {
#ifdef _WIN32
        if (m_hwnd) {
            ShowDeleteConfirmationDialogWin32(m_hwnd, *this, m_controller);
            return true;
        }
#endif
        ActionDeleteSelectedWithFile();
        return true;
    }
    if (key_chord == "F5" || key_chord == "VK_F5") {
        ActionRetrySelected();
        return true;
    }
    if (key_chord == "Enter" || key_chord == "VK_RETURN") {
        ActionOpenCompletedFile(true);
        return true;
    }
    if (key_chord == "Ctrl+N") {
        TriggerToolbarAction(ToolbarActionId::kAddUrl);
        return true;
    }
    if (key_chord == "Ctrl+,") {
        TriggerToolbarAction(ToolbarActionId::kSettings);
        return true;
    }
    return false;
}

BrowserIntegrationStatusView DesktopView::GetBrowserIntegrationStatus() const {
    BrowserIntegrationStatusView v;
    v.ipc_server_running = (m_ipc_server != nullptr);
    v.ipc_endpoint = m_ipc_server ? m_ipc_server->GetEndpointPath() : ipc::IpcServer::DefaultSocketPath();
    v.capture_enabled = m_controller.GetSettings().browser_capture_enabled;
    const auto& cfg = m_controller.GetConfig();
    std::error_code ec;
    v.nm3u8dl_path = cfg.nm3u8dl_binary_path.string();
    v.nm3u8dl_available = std::filesystem::exists(cfg.nm3u8dl_binary_path, ec);
    v.ffmpeg_path = cfg.ffmpeg_binary_path.string();
    v.ffmpeg_available = std::filesystem::exists(cfg.ffmpeg_binary_path, ec);
    v.supported_browsers = {"Google Chrome (MV3)", "Microsoft Edge (MV3)", "Brave Browser (MV3)", "Mozilla Firefox (MV3)"};
    return v;
}

AboutDialogView DesktopView::GetAboutDialogView() const {
    AboutDialogView a;
    a.upstream_attributions = {
        "N_m3u8DL-RE Stream Downloader (https://github.com/nilaoda/N_m3u8DL-RE) - MIT",
        "FFmpeg Media Muxer (https://ffmpeg.org) - LGPL-2.1+ / LGPL-3.0",
        "Microsoft WIL (https://github.com/microsoft/wil) - MIT",
        "SQLite (https://www.sqlite.org) - Public Domain",
        "nlohmann/json (https://github.com/nlohmann/json) - MIT"
    };
    return a;
}

std::string DesktopView::RenderQueueTableText() const {
    auto rows = BuildVisibleTaskRows(0, 500);
    std::ostringstream oss;
    oss << "========================================================================================================================\n";
    oss << " Radium Download Manager v" << RADIUM_VERSION_STRING << "  |  Category: " << CategoryToLabel(m_selected_category)
        << "  |  Theme: " << m_theme_name << "\n";
    oss << "========================================================================================================================\n";
    oss << std::left
        << std::setw(10) << "TASK ID"
        << std::setw(14) << "TYPE"
        << std::setw(34) << "FILENAME"
        << std::setw(28) << "STATUS / STAGE"
        << std::setw(14) << "PROGRESS"
        << std::setw(18) << "SIZE"
        << std::setw(12) << "SPEED" << "\n";
    oss << "------------------------------------------------------------------------------------------------------------------------\n";
    if (rows.empty()) {
        oss << "  " << GetEmptyStateMessage() << "\n";
    } else {
        for (const auto& r : rows) {
            oss << (r.selected ? "> " : "  ")
                << std::left
                << std::setw(8) << r.task_id.substr(0, 8)
                << std::setw(14) << r.file_type_badge
                << std::setw(34) << r.display_filename
                << std::setw(28) << r.status_text.substr(0, 26)
                << std::setw(14) << r.progress_text.substr(0, 12)
                << std::setw(18) << r.size_text.substr(0, 16)
                << std::setw(12) << r.speed_text << "\n";
        }
    }
    oss << "------------------------------------------------------------------------------------------------------------------------\n";
    auto sb = BuildStatusBar();
    oss << " " << sb.status_message << "\n";
    oss << "========================================================================================================================\n";
    return oss.str();
}

std::string DesktopView::RenderFullDesktopSnapshotText() const {
    std::ostringstream oss;
    auto counts = ComputeCategoryCounts();
    oss << RenderQueueTableText();
    oss << "[Sidebar Counts] All=" << counts.all_downloads
        << " InProgress=" << counts.in_progress
        << " Queued=" << counts.queued
        << " Completed=" << counts.completed
        << " Failed=" << counts.failed
        << " Video=" << counts.video_downloads
        << " Scheduled=" << counts.scheduled << "\n";
    auto details = BuildSelectedTaskDetails();
    if (details.has_selection) {
        oss << "[Details Panel] File=" << details.file_name
            << " | Engine=" << details.engine_name
            << " | Source=" << details.redacted_source_url
            << " | Headers=" << details.redacted_headers_summary << "\n";
    }
    return oss.str();
}


} // namespace radium::ui
