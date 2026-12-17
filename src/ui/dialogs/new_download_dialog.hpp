// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifdef _WIN32
#include <windows.h>
#include <cstdint>
#include <optional>
#include <string>
#include "common/types.hpp"
#include "ui/design_system.hpp"

namespace radium { class DownloadController; }
namespace radium::ui {

class DesktopView;
struct Win32WindowContext;

std::string PromptTextModalWin32(
    HWND parent,
    const std::wstring& title,
    const std::wstring& prompt,
    const std::string& initial_value,
    const ThemePalette& palette);

void ShowNewDownloadDialogWin32(
    HWND hwnd_parent,
    DesktopView& view,
    DownloadController& controller,
    const std::string& initial_url,
    const std::string& suggested_filename = "",
    const std::string& save_dir = "",
    int64_t file_size = -1,
    const std::string& existing_task_id = "",
    std::optional<TaskModel> draft_task = std::nullopt,
    const std::string& speculative_tx_id = "");

void ShowAddUrlQuickDialogWin32(HWND hwnd, DesktopView& view, DownloadController& controller);

} // namespace radium::ui
#endif
