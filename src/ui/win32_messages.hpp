// SPDX-License-Identifier: Apache-2.0
// Radium Presentation Layer — Win32 Custom Window Messages
#pragma once

#include <cstdint>
#include <memory>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace radium::ui {

template <typename T>
inline bool PostOwnedPayload(HWND hwnd, UINT msg, std::unique_ptr<T> payload, WPARAM wParam = 0) {
    if (!hwnd || !IsWindow(hwnd) || !payload) {
        return false;
    }
    T* raw = payload.get();
    if (!PostMessageW(hwnd, msg, wParam, reinterpret_cast<LPARAM>(raw))) {
        return false;
    }
    (void)payload.release();
    return true;
}

template <typename T>
inline std::unique_ptr<T> TakeOwnedPayload(LPARAM lParam) {
    return std::unique_ptr<T>(reinterpret_cast<T*>(lParam));
}

} // namespace radium::ui
#endif

#ifndef WM_APP
#define WM_APP 0x8000
#endif

#ifndef WM_RADIUM_TRAYICON
// Primary Radium Custom Window Messages (RDM-21)
constexpr unsigned int WM_RADIUM_TRAYICON                       = WM_APP + 101;
constexpr unsigned int WM_RADIUM_SHOW_NEW_DOWNLOAD              = WM_APP + 102;
constexpr unsigned int WM_RADIUM_SELECT_TORRENT_METADATA        = WM_APP + 103;
constexpr unsigned int WM_RADIUM_PROBE_COMPLETE                 = WM_APP + 104;
constexpr unsigned int WM_RADIUM_TORRENT_FETCH_COMPLETE         = WM_APP + 105;
constexpr unsigned int WM_RADIUM_SHOW_CONFLICT                  = WM_APP + 106;
constexpr unsigned int WM_RADIUM_TASK_NOTIFICATION              = WM_APP + 107;
constexpr unsigned int WM_RADIUM_UPDATE_CHECK_COMPLETE          = WM_APP + 108;
constexpr unsigned int WM_RADIUM_CHECK_FIRST_LAUNCH_ONBOARDING  = WM_APP + 109;
constexpr unsigned int WM_RADIUM_CONFLICT_COMMIT_COMPLETE       = WM_APP + 110;
constexpr unsigned int WM_RADIUM_PROCESS_LAUNCH_TARGETS         = WM_APP + 111;
constexpr uintptr_t    kCopyDataLaunchTarget                    = 0x52414431; // 'RAD1'
#endif
