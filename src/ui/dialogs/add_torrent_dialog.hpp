// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifdef _WIN32
#include <windows.h>
#include <string>

namespace radium { class DownloadController; }
namespace radium::torrent { struct TorrentInfo; }
namespace radium::ui {

class DesktopView;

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
    std::string* selected_category = nullptr);

} // namespace radium::ui
#endif
