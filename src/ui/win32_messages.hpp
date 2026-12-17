// SPDX-License-Identifier: Apache-2.0
// Radium Presentation Layer — Win32 Custom Window Messages
#pragma once

#include <cstdint>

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
constexpr uintptr_t    kCopyDataLaunchTarget                    = 0x52414431; // 'RAD1'
#endif
