// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifdef _WIN32
#include <windows.h>
#include <optional>
#include "common/types.hpp"

namespace radium::ui {

struct Win32WindowContext;

void ExecuteContextCommandWin32(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel> sel_task);
void ShowGlobalToolsMenuWin32(HWND hwnd, Win32WindowContext* ctx, POINT screen_pt);

} // namespace radium::ui
#endif
