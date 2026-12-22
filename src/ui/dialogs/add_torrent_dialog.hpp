// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifdef _WIN32
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace radium { class DownloadController; struct TaskModel; }
namespace radium::torrent { struct TorrentInfo; }
namespace radium::ui {

class DesktopView;

struct AddTorrentDialogResult {
    std::string save_dir;
    bool remember_save_path{true};
    std::string category;
    bool start_immediately{true};
    bool add_to_queue_top{false};
    bool skip_hash_check{false};
    bool sequential_download{false};
    bool first_last_piece_priority{false};
    int content_layout{0}; // 0=Original, 1=Create subfolder, 2=Don't create subfolder
    bool never_show_again{false};
    std::vector<uint8_t> file_priorities;
};

void ApplyAddTorrentDialogResultToTask(
    TaskModel& task,
    const torrent::TorrentInfo& tinfo,
    const AddTorrentDialogResult& dlg_res,
    DownloadController* controller = nullptr);

bool ShowAddTorrentDialogWin32(
    HWND hwnd_parent,
    DesktopView& view,
    DownloadController& controller,
    torrent::TorrentInfo& info,
    const std::string& torrent_file_path = "",
    const std::string& initial_save_dir = "",
    bool start_immediately = true,
    std::string* selected_save_dir = nullptr,
    bool* selected_start_immediately = nullptr,
    std::string* selected_category = nullptr,
    AddTorrentDialogResult* out_result = nullptr);

} // namespace radium::ui
#endif
