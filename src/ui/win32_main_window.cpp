// SPDX-License-Identifier: Apache-2.0
#include "ui/win32_main_window.hpp"
// SPDX-License-Identifier: Apache-2.0
#ifdef _WIN32
#include "ui/design/win32_theme_helpers.hpp"
#include "ui/localization.hpp"
#include "ui/render_cache.hpp"
#include "ui/startup_log_dialog.hpp"
#include "ui/extension_setup_dialog.hpp"
#include "ui/diagnostics_bundle.hpp"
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
#include "remote/remote_control.hpp"
#include "storage/import_export.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <deque>
#include <fstream>
#include <iomanip>
#include <regex>
#include <sstream>
#include <thread>

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <winreg.h>
#include <uiautomation.h>

#include "ui/application/win32_window_context.hpp"
#include "ui/application/context_menu_handler.hpp"
#include "ui/controls/custom_controls.hpp"
#include "ui/dialogs/new_download_dialog.hpp"
#include "ui/dialogs/add_torrent_dialog.hpp"
#include "ui/rendering/icon_renderer.hpp"
#include "ui/rendering/paint_manager.hpp"
#include "ui/views/uia_provider.hpp"

#pragma comment(lib, "uiautomationcore.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")

namespace radium::ui {

namespace {

void ShowTorrentLoadingSkeleton(HWND owner, Win32WindowContext* ctx);

LRESULT HandleLifecycleMessages(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    (void)hwnd; (void)wParam; (void)lParam; (void)ctx;
    switch (msg) {
        case WM_CREATE: {
            if (g_msgTaskbarButtonCreated == 0) {
                g_msgTaskbarButtonCreated = RegisterWindowMessageW(L"TaskbarButtonCreated");
            }
            InitWin32Theme(hwnd, ctx->view->GetPalette());
            DragAcceptFiles(hwnd, TRUE);
            HICON hAppIcon = CreateRadiumAppIcon();
            if (hAppIcon) {
                SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hAppIcon));
                SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hAppIcon));
            }
            // Reset taskbar cache upon creation/re-creation
            ctx->taskbar_info_initialized = false;
            ctx->last_taskbar_info = {};

            // Initialize OLE/COM for ITaskbarList3 and IDropTarget (apartment-threaded, UI thread)
            HRESULT hr_ole = OleInitialize(nullptr);
            ctx->ole_initialized = SUCCEEDED(hr_ole);
            HRESULT hr_com = ctx->ole_initialized ? S_OK : CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            ctx->com_initialized = SUCCEEDED(hr_com) || (hr_com == RPC_E_CHANGED_MODE);
            if (ctx->com_initialized) {
                platform::WindowsIntegrations::RegisterWindowDropTarget(hwnd, [hwnd, ctx](const std::string& dropped) {
                    if (dropped.rfind("http://", 0) == 0 || dropped.rfind("https://", 0) == 0 ||
                        dropped.rfind("ftp://", 0) == 0 || dropped.rfind("ftps://", 0) == 0 ||
                        dropped.rfind("magnet:?", 0) == 0 ||
                        platform::WindowsIntegrations::IsTorrentFilePath(dropped)) {
                        if (!ctx || !ctx->controller) return;
                        auto alive = ctx->alive_flag;
                        auto* controller = ctx->controller;
                        ctx->task_runner.Post([hwnd, alive, controller, dropped]() {
                            if (!alive || !alive->load(std::memory_order_acquire)) return;
                            TaskModel t;
                            t.url = dropped;
                            controller->AddTask(std::move(t), true);
                            if (alive->load(std::memory_order_acquire) && IsWindow(hwnd)) {
                                InvalidateRect(hwnd, nullptr, FALSE);
                            }
                        });
                    }
                }, [hwnd, ctx](bool active) {
                    if (ctx && ctx->view) {
                        ctx->view->SetDragOverlayActive(active);
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                });
                ITaskbarList3* pTbl = nullptr;
                HRESULT hr_tbl = CoCreateInstance(
                    CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                    IID_ITaskbarList3, reinterpret_cast<void**>(&pTbl));
                if (SUCCEEDED(hr_tbl) && pTbl) {
                    if (SUCCEEDED(pTbl->HrInit())) {
                        ctx->pTaskbarList = pTbl;
                    } else {
                        pTbl->Release();
                    }
                }
            }
            auto geom = ctx->view->ComputeLayoutGeometry(0);
            int edit_pad = DesignSystem::ScaleForDpi(32, ctx->view->GetMetrics().dpi);
            int edit_h = DesignSystem::ScaleForDpi(22, ctx->view->GetMetrics().dpi);
            int edit_y = geom.search_box_rect.top + (geom.search_box_rect.height() - edit_h) / 2;
            ctx->hSearchEdit = CreateWindowExW(
                0, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                geom.search_box_rect.left + edit_pad, edit_y,
                std::max(10, geom.search_box_rect.width() - edit_pad - 14), edit_h,
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SEARCH_EDIT)),
                GetModuleHandleW(nullptr), nullptr);
            if (ctx->hSearchEdit) {
                ApplyNativeEditTheme(ctx->hSearchEdit, false);
            }
            if (ctx->controller->GetSettings().monitor_clipboard) {
                ctx->clipboard_listener_added = (AddClipboardFormatListener(hwnd) != FALSE);
            }
            ctx->hotkey_registered = (RegisterHotKey(hwnd, IDHOT_SHOW_RADIUM, MOD_CONTROL | MOD_ALT, 'R') != FALSE);
            int edit_font_sz = DesignSystem::ScaleForDpi(15, ctx->view->GetMetrics().dpi);
            ctx->hEditFont.reset(CreateFontW(
                -edit_font_sz, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));
            SendMessageW(ctx->hSearchEdit, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hEditFont.get()), TRUE);
            SendMessageW(ctx->hSearchEdit, EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(L"Search downloads..."));
            if (ctx->hSearchEdit) {
                SetWindowLongPtrW(ctx->hSearchEdit, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
                ctx->orig_search_proc = reinterpret_cast<WNDPROC>(
                    SetWindowLongPtrW(ctx->hSearchEdit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(SearchEditSubclassProc)));
                SyncSearchEditLayout(ctx);
            }
            if (ctx && ctx->view && !ctx->view->GetPendingLaunchTargets().empty()) {
                PostMessageW(hwnd, WM_RADIUM_PROCESS_LAUNCH_TARGETS, 0, 0);
            }
            return 0;
        }
        case WM_CAPTURECHANGED: {
            if (ctx && (ctx->marquee_active || ctx->marquee_pending)) {
                ctx->marquee_active = false;
                ctx->marquee_pending = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_COPYDATA: {
            const auto* cds = reinterpret_cast<const COPYDATASTRUCT*>(lParam);
            if (cds && cds->dwData == kCopyDataLaunchTarget && cds->lpData && cds->cbData > 0) {
                std::string target(static_cast<const char*>(cds->lpData), cds->cbData);
                if (!target.empty() && ctx && ctx->view) {
                    ShowWindow(hwnd, SW_SHOW);
                    ShowWindow(hwnd, SW_RESTORE);
                    SetForegroundWindow(hwnd);
                    ctx->view->AddPendingLaunchTarget(std::move(target));
                    PostMessageW(hwnd, WM_RADIUM_PROCESS_LAUNCH_TARGETS, 0, 0);
                }
                return TRUE;
            }
            handled = false;
            return 0;
        }
        case WM_RADIUM_PROCESS_LAUNCH_TARGETS: {
            if (!ctx || !ctx->view || !ctx->controller) return 0;
            auto targets = ctx->view->TakePendingLaunchTargets();
            for (const auto& target : targets) {
                if (target.empty()) continue;
                AddDownloadDialogInput in;
                in.url = target;
                in.start_immediately = true;
                ctx->view->SubmitAddDownloadDialog(in);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_SHOWWINDOW: {
            bool shown = (wParam != FALSE);
            ctx->view->SetWindowVisibility(shown, IsIconic(hwnd) != FALSE);
            return 0;
        }
        case WM_QUERYENDSESSION: {
            return TRUE;
        }
        case WM_ENDSESSION: {
            if (wParam == TRUE && ctx && ctx->controller) {
                ctx->controller->Shutdown();
            }
            return 0;
        }
        case WM_CLOSE: {
            if (ctx->controller->GetSettings().close_to_tray && ctx->tray_added) {
                ShowWindow(hwnd, SW_HIDE);
                ctx->view->SetWindowVisibility(false, false);
                return 0;
            }
            DestroyWindow(hwnd);
            return 0;
        }
        case WM_DESTROY: {
            if (ctx && ctx->alive_flag) {
                ctx->alive_flag->store(false, std::memory_order_release);
            }
            if (ctx) {
                ctx->task_runner.RequestStopAndJoin();
            }
            ctx->hEditFont.reset();
            if (ctx->pUiaProvider) {
                ctx->pUiaProvider->Release();
                ctx->pUiaProvider = nullptr;
            }
            if (ctx->clipboard_listener_added) {
                RemoveClipboardFormatListener(hwnd);
                ctx->clipboard_listener_added = false;
            }
            if (ctx->hotkey_registered) {
                UnregisterHotKey(hwnd, IDHOT_SHOW_RADIUM);
                ctx->hotkey_registered = false;
            }
            if (ctx->hDropTargetWnd && IsWindow(ctx->hDropTargetWnd)) {
                platform::WindowsIntegrations::RevokeWindowDropTarget(ctx->hDropTargetWnd);
                DestroyWindow(ctx->hDropTargetWnd);
                ctx->hDropTargetWnd = nullptr;
            }
            platform::WindowsIntegrations::RevokeWindowDropTarget(hwnd);
            KillTimer(hwnd, IDT_UI_REFRESH);
            // Clear taskbar progress and release COM
            if (ctx->pTaskbarList) {
                ctx->pTaskbarList->SetProgressState(hwnd, TBPF_NOPROGRESS);
                ctx->pTaskbarList->Release();
                ctx->pTaskbarList = nullptr;
            }
            ctx->taskbar_info_initialized = false;
            ctx->last_taskbar_info = {};
            if (ctx->ole_initialized) {
                OleUninitialize();
                ctx->ole_initialized = false;
                ctx->com_initialized = false;
            } else if (ctx->com_initialized) {
                CoUninitialize();
                ctx->com_initialized = false;
            }
            if (ctx->tray_added) {
                Shell_NotifyIconW(NIM_DELETE, &ctx->nid);
                ctx->tray_added = false;
            }
            PostQuitMessage(0);
            return 0;
        }
    }
    handled = false;
    return 0;
}

LRESULT HandleCommandMessages(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    (void)hwnd; (void)wParam; (void)lParam; (void)ctx;
    switch (msg) {
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC hdcEdit = reinterpret_cast<HDC>(wParam);
            HWND hCtl = reinterpret_cast<HWND>(lParam);
            if (hCtl == ctx->hSearchEdit || hCtl == ctx->hConflictRenameEdit) {
                const auto& palette = ctx->view->GetPalette();
                SetTextColor(hdcEdit, palette.text_primary.ToWin32ColorRef());
                ColorRgba bg_col = palette.surface_elevated;
                SetBkColor(hdcEdit, bg_col.ToWin32ColorRef());
                COLORREF cr = bg_col.ToWin32ColorRef();
                if (!ctx->search_edit_brush || ctx->last_search_brush_color != cr) {
                    ctx->search_edit_brush.reset(CreateSolidBrush(cr));
                    ctx->last_search_brush_color = cr;
                }
                return reinterpret_cast<LRESULT>(ctx->search_edit_brush.get());
            }
            break;
        }
        case WM_COMMAND: {
            if (LOWORD(wParam) == IDC_SEARCH_EDIT && HIWORD(wParam) == EN_CHANGE) {
                wchar_t buf[512]{};
                GetWindowTextW(ctx->hSearchEdit, buf, 511);
                if (ctx->view->IsSettingsCenterOpen()) {
                    ctx->view->SetSettingsSearchQuery(WToUtf8(buf));
                } else {
                    ctx->view->SetSearchQuery(WToUtf8(buf));
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            return 0;
        }
        case WM_CONTEXTMENU: {
            if (ctx->view->IsSettingsCenterOpen()) return 0;
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const bool from_keyboard = (pt.x == -1 && pt.y == -1);
            if (!from_keyboard) {
                POINT client_pt = pt;
                ScreenToClient(hwnd, &client_pt);
                size_t scroll_offset = ctx->view->GetScrollOffset();
                auto hit = ctx->view->HitTestPoint(client_pt.x, client_pt.y, scroll_offset);
                if (hit.type == HitTargetType::kTaskRow || hit.type == HitTargetType::kTaskRowActionButton) {
                    ctx->view->SelectTask(hit.task_id);
                } else {
                    ShowGlobalToolsMenuWin32(hwnd, ctx, pt);
                    return 0;
                }
            }

            std::string sel = ctx->view->GetSelectedTaskId();
            auto sel_task = sel.empty() ? std::nullopt : ctx->controller->GetTask(sel);
            if (!sel_task.has_value()) {
                if (from_keyboard) {
                    RECT wr{};
                    GetWindowRect(hwnd, &wr);
                    pt = {wr.left + 80, wr.top + 80};
                }
                ShowGlobalToolsMenuWin32(hwnd, ctx, pt);
                return 0;
            }
            if (from_keyboard) {
                RECT wr{};
                GetWindowRect(hwnd, &wr);
                pt = {wr.left + 140, wr.top + 140};
            }

            auto tb = ctx->view->ComputeToolbarState();
            bool is_completed = (sel_task->state == TaskState::kCompleted);

            HMENU hMenu = CreatePopupMenu();

            // 1. Primary Open Actions
            AppendMenuW(hMenu, tb.can_open_file ? MF_STRING : MF_STRING | MF_GRAYED, IDM_CTX_OPEN_FILE, L"Open File (Enter)");
            AppendMenuW(hMenu, tb.can_open_folder ? MF_STRING : MF_STRING | MF_GRAYED, IDM_CTX_OPEN_FOLDER, L"Show in Folder");

            // 1b. Priority Submenu
            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            HMENU hPriorityMenu = CreatePopupMenu();
            AppendMenuW(hPriorityMenu, MF_STRING | (sel_task->priority == TaskPriority::kHigh ? MF_CHECKED : 0), IDM_CTX_PRIORITY_HIGH, L"High");
            AppendMenuW(hPriorityMenu, MF_STRING | (sel_task->priority == TaskPriority::kNormal ? MF_CHECKED : 0), IDM_CTX_PRIORITY_NORMAL, L"Normal");
            AppendMenuW(hPriorityMenu, MF_STRING | (sel_task->priority == TaskPriority::kLow ? MF_CHECKED : 0), IDM_CTX_PRIORITY_LOW, L"Low");
            AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hPriorityMenu), L"Set priority");

            // 2. State-Relevant Transfer Controls
            if (tb.can_start || tb.can_resume || tb.can_pause || tb.can_retry || tb.can_cancel) {
                AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
                if (tb.can_start)  AppendMenuW(hMenu, MF_STRING, IDM_CTX_START, L"Start Download");
                if (tb.can_resume) AppendMenuW(hMenu, MF_STRING, IDM_CTX_RESUME, L"Resume Download");
                if (tb.can_pause)  AppendMenuW(hMenu, MF_STRING, IDM_CTX_PAUSE, L"Pause Download");
                if (tb.can_retry)  AppendMenuW(hMenu, MF_STRING, IDM_CTX_RETRY, L"Retry Download (F5)");
            if (sel_task->state == TaskState::kFailed &&
                (sel_task->error_code.rfind("ERR_DEBRID_", 0) == 0 || !sel_task->page_url.empty())) {
                AppendMenuW(hMenu, MF_STRING, IDM_CTX_RETRY_DEBRID, L"Retry Debrid Resolution");
            }
                if (tb.can_cancel) AppendMenuW(hMenu, MF_STRING, IDM_CTX_CANCEL, L"Cancel Download");
            }

            // 3. File & URL Actions
            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(hMenu, MF_STRING, IDM_CTX_RENAME, L"Rename File...");
            AppendMenuW(hMenu, MF_STRING, IDM_CTX_MOVE_TO, L"Move To Folder...");
            AppendMenuW(hMenu, MF_STRING, IDM_CTX_COPY_URL, L"Copy URL to Clipboard");
            AppendMenuW(hMenu, tb.can_open_file ? MF_STRING : MF_STRING | MF_GRAYED, IDM_CTX_COPY_FILE_DROP, L"Copy File (Paste in Explorer)");
            AppendMenuW(hMenu, MF_STRING, IDM_CTX_REFRESH_URL, L"Change / Refresh URL...");
            AppendMenuW(hMenu, MF_STRING, IDM_CTX_ADD_MIRROR, L"Add Mirror URL...");

            HMENU hSchedMenu = CreatePopupMenu();
            AppendMenuW(hSchedMenu, MF_STRING, IDM_CTX_SCHEDULE, L"Schedule Download...");
            AppendMenuW(hSchedMenu, MF_STRING, IDM_CTX_SPEED_LIMIT, L"Set Speed Limit...");
            AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hSchedMenu), L"Schedule && Speed Limit");

            // 4. More Tools Submenu
            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            HMENU hToolsSub = CreatePopupMenu();
            AppendMenuW(hToolsSub, MF_STRING, IDM_CTX_TASK_DETAILS, L"Task Details && Segments...");
            AppendMenuW(hToolsSub, is_completed ? MF_STRING : MF_STRING | MF_GRAYED, IDM_CTX_FILE_INTEGRITY, L"File Integrity (SHA-256)...");
            AppendMenuW(hToolsSub, tb.can_open_file ? MF_STRING : MF_STRING | MF_GRAYED, IDM_CTX_VERIFY_REPAIR, L"Verify && Repair Damaged Ranges...");
            AppendMenuW(hToolsSub, tb.can_open_file ? MF_STRING : MF_STRING | MF_GRAYED, IDM_CTX_EXTRACT_7ZIP, L"Extract Archive (7-Zip)...");
            {
                HMENU hThemeSub = CreatePopupMenu();
                const std::string cur_preset = ctx->controller->GetSettings().theme_preset;
                for (size_t i = 0; i < radium::ui::themes::kThemePresets.size(); ++i) {
                    const auto& p = radium::ui::themes::kThemePresets[i];
                    const UINT flags = MF_STRING | (cur_preset == p.id ? MF_CHECKED : MF_UNCHECKED);
                    AppendMenuW(hThemeSub, flags, IDM_CTX_THEME_PICKER_BASE + static_cast<int>(i),
                                Utf8ToW(p.display_name).c_str());
                }
                AppendMenuW(hThemeSub, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(hThemeSub, MF_STRING, IDM_CTX_LOAD_THEME_JSON, L"Load Custom Theme JSON...");
                AppendMenuW(hToolsSub, MF_POPUP, reinterpret_cast<UINT_PTR>(hThemeSub), L"Theme Preset");
            }
            AppendMenuW(hToolsSub, MF_STRING, IDM_CTX_FIRST_RUN_WIZARD, L"First-Run Setup Wizard...");
            AppendMenuW(hToolsSub, tb.can_open_file ? MF_STRING : MF_STRING | MF_GRAYED, IDM_CTX_ANTIVIRUS, L"Scan with Antivirus...");
            std::string lower_name = ToLower(sel_task->file_name);
            bool is_zip = (lower_name.size() >= 4 && lower_name.compare(lower_name.size() - 4, 4, ".zip") == 0);
            bool is_archive = is_zip ||
                              (lower_name.size() >= 3 && lower_name.compare(lower_name.size() - 3, 3, ".7z") == 0) ||
                              (lower_name.size() >= 4 && lower_name.compare(lower_name.size() - 4, 4, ".rar") == 0) ||
                              (lower_name.size() >= 4 && lower_name.compare(lower_name.size() - 4, 4, ".tar") == 0) ||
                              (lower_name.size() >= 7 && lower_name.compare(lower_name.size() - 7, 7, ".tar.gz") == 0) ||
                              (lower_name.size() >= 4 && lower_name.compare(lower_name.size() - 4, 4, ".tgz") == 0);
            if (is_zip) {
                AppendMenuW(hToolsSub, tb.can_open_file ? MF_STRING : MF_STRING | MF_GRAYED, IDM_CTX_ZIP_PREVIEW, L"Preview Archive Contents (ZIP)...");
            }
            if (is_archive) {
                AppendMenuW(hToolsSub, tb.can_open_file ? MF_STRING : MF_STRING | MF_GRAYED, IDM_CTX_EXTRACT_ARCHIVE, L"Extract Archive Here...");
            }
            bool is_video = (lower_name.size() >= 4 && (lower_name.compare(lower_name.size() - 4, 4, ".mp4") == 0 ||
                                                       lower_name.compare(lower_name.size() - 4, 4, ".mkv") == 0 ||
                                                       lower_name.compare(lower_name.size() - 4, 4, ".mov") == 0)) ||
                            (lower_name.size() >= 5 && lower_name.compare(lower_name.size() - 5, 5, ".webm") == 0);
            if (is_video) {
                AppendMenuW(hToolsSub, tb.can_open_file ? MF_STRING : MF_STRING | MF_GRAYED, IDM_CTX_TRIM_VIDEO, L"Trim Video Segment (FFmpeg)...");
                AppendMenuW(hToolsSub, MF_STRING, IDM_CTX_SUBTITLES_ONLY, L"Download Subtitles Only (SRT/VTT)");
                AppendMenuW(hToolsSub, MF_STRING, IDM_CTX_PREVIEW_DOWNLOAD, L"Preview While Downloading...");
            }
            AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hToolsSub), L"More Tools");

            // 5. Conditional Torrent Submenu (only for BitTorrent tasks)
            std::string lower_url = ToLower(sel_task->url);
            bool is_torrent = (sel_task->task_type == TaskType::kTorrent ||
                               lower_url.rfind("magnet:?", 0) == 0 ||
                               lower_url.find(".torrent") != std::string::npos ||
                               (lower_name.size() >= 8 && lower_name.compare(lower_name.size() - 8, 8, ".torrent") == 0));
            if (is_torrent) {
                HMENU hTorrentSub = CreatePopupMenu();
                AppendMenuW(hTorrentSub, MF_STRING, IDM_CTX_TORRENT_SWARM, L"Torrent Swarm && Trackers...");
                AppendMenuW(hTorrentSub, MF_STRING, IDM_CTX_TORRENT_ADD_TRACKER, L"Add Torrent Tracker...");
                AppendMenuW(hTorrentSub, MF_STRING, IDM_CTX_TORRENT_SEQUENTIAL, L"Toggle Sequential Torrent Mode");
                AppendMenuW(hTorrentSub, MF_STRING, IDM_CTX_TORRENT_FIRST_LAST, L"Prioritize First && Last Pieces");
                AppendMenuW(hTorrentSub, MF_STRING, IDM_CTX_TORRENT_LIMITS, L"Set Peer && Rate Limits...");
                AppendMenuW(hTorrentSub, MF_STRING, IDM_CTX_TORRENT_SEED_LIMIT, L"Set Per-Torrent Seed Limit...");
                AppendMenuW(hTorrentSub, MF_STRING, IDM_CTX_PREVIEW_DOWNLOAD, L"Preview Torrent Video While Downloading...");
                AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hTorrentSub), L"Torrent");
            }

            // 6. Removal
            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(hMenu, tb.can_remove ? MF_STRING : MF_STRING | MF_GRAYED, IDM_CTX_REMOVE_LIST, L"Remove from List (Delete)");
            AppendMenuW(hMenu, tb.can_delete_file ? MF_STRING : MF_STRING | MF_GRAYED, IDM_CTX_DELETE_DISK, L"Delete File... (Shift+Delete)");

            int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
            DestroyMenu(hMenu);
            if (cmd != 0) {
                ExecuteContextCommandWin32(hwnd, ctx, cmd, sel_task);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
    }
    handled = false;
    return 0;
}

LRESULT HandleHoverDragWheelMessages(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    (void)hwnd; (void)wParam; (void)lParam; (void)ctx;
    switch (msg) {
        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                if (ctx->view->IsResizingColumn() || ctx->view->HitTestColumnDivider(pt.x, pt.y, ctx->view->GetScrollOffset()) >= 0) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                    return TRUE;
                }
            }
            break;
        }
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            if (ctx->view->IsResizingColumn()) {
                ctx->view->UpdateColumnResize(x);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (ctx->is_dragging_vscroll) {
                auto geom = ctx->view->ComputeLayoutGeometry(ctx->view->GetScrollOffset());
                const auto& all_tasks = ctx->view->GetFilteredAndSortedSummaries();
                int row_h_calc = std::max(1, geom.task_row_height);
                size_t visible_count = static_cast<size_t>(std::max(1, geom.table_body_rect.height() / row_h_calc));
                if (all_tasks.size() > visible_count) {
                    size_t max_offset = all_tasks.size() - visible_count;
                    int track_top = geom.table_body_rect.top + 4;
                    int track_bottom = geom.table_body_rect.bottom - 4;
                    int track_h = std::max(10, track_bottom - track_top);
                    int thumb_h = std::max(24, static_cast<int>(track_h * visible_count / all_tasks.size()));
                    int thumb_travel = track_h - thumb_h;
                    if (thumb_travel > 0) {
                        int dy = y - ctx->vscroll_drag_start_y;
                        int offset_delta = (dy * static_cast<int>(max_offset)) / thumb_travel;
                        int new_offset = std::clamp(static_cast<int>(ctx->vscroll_drag_start_offset) + offset_delta, 0, static_cast<int>(max_offset));
                        ctx->view->SetScrollOffset(static_cast<size_t>(new_offset));
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                }
                return 0;
            }

            auto geom = ctx->view->ComputeLayoutGeometry(ctx->view->GetScrollOffset());
            if (ctx->marquee_pending || ctx->marquee_active) {
                ctx->marquee_current = {x, y};
                if (!ctx->marquee_active) {
                    const int dx = std::abs(x - ctx->marquee_start.x);
                    const int dy = std::abs(y - ctx->marquee_start.y);
                    const int thresh_x = std::max(3, GetSystemMetrics(SM_CXDRAG));
                    const int thresh_y = std::max(3, GetSystemMetrics(SM_CYDRAG));
                    if (dx >= thresh_x || dy >= thresh_y) {
                        ctx->marquee_active = true;
                        SetCapture(hwnd);
                    }
                }
                if (ctx->marquee_active) {
                    // Auto-scroll when dragging near top/bottom edge of list body
                    if (y < geom.table_body_rect.top + 18) {
                        ctx->view->ScrollBy(-1);
                        geom = ctx->view->ComputeLayoutGeometry(ctx->view->GetScrollOffset());
                    } else if (y > geom.table_body_rect.bottom - 18) {
                        ctx->view->ScrollBy(1);
                        geom = ctx->view->ComputeLayoutGeometry(ctx->view->GetScrollOffset());
                    }
                    const int left = std::min<int>(ctx->marquee_start.x, ctx->marquee_current.x);
                    const int right = std::max<int>(ctx->marquee_start.x, ctx->marquee_current.x);
                    const int top = std::min<int>(ctx->marquee_start.y, ctx->marquee_current.y);
                    const int bottom = std::max<int>(ctx->marquee_start.y, ctx->marquee_current.y);
                    ctx->view->ClearCheckedTasks();
                    if (ctx->marquee_ctrl) {
                        for (const auto& id : ctx->marquee_base_selection) {
                            ctx->view->SetTaskChecked(id, true);
                        }
                    }
                    for (const auto& row : geom.task_rows) {
                        const bool intersects =
                            (right >= row.row_rect.left && left <= row.row_rect.right &&
                             bottom >= row.row_rect.top && top <= row.row_rect.bottom);
                        if (intersects) {
                            if (ctx->marquee_ctrl && ctx->marquee_base_selection.count(row.task_id) > 0) {
                                ctx->view->SetTaskChecked(row.task_id, false);
                            } else {
                                ctx->view->SetTaskChecked(row.task_id, true);
                            }
                        }
                    }
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
            }
            bool on_scroll = (x >= geom.table_body_rect.right - 16 && x <= geom.table_body_rect.right && y >= geom.table_body_rect.top && y <= geom.table_body_rect.bottom);
            if (on_scroll != ctx->is_vscroll_hovered) {
                ctx->is_vscroll_hovered = on_scroll;
                InvalidateRect(hwnd, nullptr, FALSE);
            }

            if (!ctx->mouse_tracking_active) {
                TRACKMOUSEEVENT tme{sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                ctx->mouse_tracking_active = true;
            }

            int old_row = ctx->view->GetHoveredRowIndex();
            int old_tb = ctx->view->GetHoveredToolbarIndex();
            int old_sb = ctx->view->GetHoveredSidebarIndex();
            int old_db = ctx->view->GetHoveredDetailsBtnIndex();

            size_t scroll_offset = ctx->view->GetScrollOffset();
            ctx->view->HandleMouseMove(x, y, scroll_offset);

            int new_row = ctx->view->GetHoveredRowIndex();
            int new_tb = ctx->view->GetHoveredToolbarIndex();
            int new_sb = ctx->view->GetHoveredSidebarIndex();
            int new_db = ctx->view->GetHoveredDetailsBtnIndex();

            if (old_row != new_row) {
                if (old_row >= 0) {
                    RECT rc = ToWinRect(ctx->view->GetRowRect(static_cast<size_t>(old_row)));
                    InvalidateRect(hwnd, &rc, FALSE);
                }
                if (new_row >= 0) {
                    RECT rc = ToWinRect(ctx->view->GetRowRect(static_cast<size_t>(new_row)));
                    InvalidateRect(hwnd, &rc, FALSE);
                }
            }

            if (old_tb != new_tb || geom.theme_button_rect.Contains(x, y) || geom.tools_button_rect.Contains(x, y)) {
                RECT tb_rc = ToWinRect(geom.toolbar_rect);
                InvalidateRect(hwnd, &tb_rc, FALSE);
            }
            if (old_sb != new_sb || old_db != new_db) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }

            return 0;
        }
        case WM_MOUSELEAVE: {
            ctx->mouse_tracking_active = false;
            int old_row = ctx->view->GetHoveredRowIndex();
            int old_tb = ctx->view->GetHoveredToolbarIndex();
            int old_sb = ctx->view->GetHoveredSidebarIndex();

            ctx->view->ClearHoverState();

            if (old_row >= 0) {
                RECT rc = ToWinRect(ctx->view->GetRowRect(static_cast<size_t>(old_row)));
                InvalidateRect(hwnd, &rc, FALSE);
            }
            if (old_tb >= 0 || old_sb >= 0 || ctx->view) {
                auto geom = ctx->view->ComputeLayoutGeometry(ctx->view->GetScrollOffset());
                RECT tb_rc = ToWinRect(geom.toolbar_rect);
                InvalidateRect(hwnd, &tb_rc, FALSE);
            }
            if (ctx->is_vscroll_hovered) {
                ctx->is_vscroll_hovered = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (ctx->marquee_active || ctx->marquee_pending) {
                const bool was_marquee = ctx->marquee_active;
                ctx->marquee_active = false;
                ctx->marquee_pending = false;
                if (was_marquee) {
                    ReleaseCapture();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
            }
            if (ctx->view->IsResizingColumn()) {
                ReleaseCapture();
                ctx->view->EndColumnResize();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (ctx->is_dragging_vscroll) {
                ctx->is_dragging_vscroll = false;
                ReleaseCapture();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            // Clear toolbar press state for button release animation
            if (ctx->view->GetAnimationState().pressed_toolbar_idx != -1) {
                ctx->view->GetAnimationState().pressed_toolbar_idx = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            if (ctx->language_button_pressed) {
                ctx->language_button_pressed = false;
                const int x = GET_X_LPARAM(lParam);
                const int y = GET_Y_LPARAM(lParam);
                const size_t scroll_offset = ctx->view->GetScrollOffset();
                const auto hit = ctx->view->HitTestPoint(x, y, scroll_offset);
                if (hit.type == HitTargetType::kSidebarLanguageButton) {
                    const auto geom = ctx->view->ComputeLayoutGeometry(scroll_offset);
                    const auto& languages = LocalizationManager::Languages();
                    const std::string selected_locale = ctx->controller->GetSettings().language;
                    HMENU language_menu = CreatePopupMenu();
                    if (language_menu) {
                        AppendMenuW(language_menu, MF_STRING | MF_DISABLED | MF_GRAYED, 100, L"Choose a language");
                        AppendMenuW(language_menu, MF_SEPARATOR, 0, nullptr);
                        for (size_t i = 0; i < languages.size(); ++i) {
                            const auto& option = languages[i];
                            const UINT id = static_cast<UINT>(i + 1);
                            const UINT flags = MF_STRING | (selected_locale == option.locale ? MF_CHECKED : 0);
                            const std::wstring native_name = Utf8ToW(option.native_name);
                            AppendMenuW(language_menu, flags, id, native_name.c_str());
                        }

                        RECT language_rect = ToWinRect(geom.sidebar_language_rect);
                        POINT menu_anchor{language_rect.left, language_rect.top - 6};
                        ClientToScreen(hwnd, &menu_anchor);
                        const int choice = TrackPopupMenu(
                            language_menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_BOTTOMALIGN | TPM_LEFTALIGN,
                            menu_anchor.x, menu_anchor.y, 0, hwnd, nullptr);
                        DestroyMenu(language_menu);
                        ctx->last_language_menu_closed_ms = GetTickCount64();

                        if (choice >= 1 && static_cast<size_t>(choice - 1) < languages.size()) {
                            ctx->view->SetDraftSettingByKey("language", languages[static_cast<size_t>(choice - 1)].locale);
                            const auto saved = ctx->view->ApplySettingsChanges();
                            if (saved.ok()) {
                                ApplyNativeWindowTheme(hwnd, ctx->view->GetPalette());
                                SyncSearchEditLayout(ctx);
                            } else {
                                const std::wstring error = Utf8ToW(saved.error ? saved.error->message : "Could not save language preference.");
                                MessageBoxW(hwnd, error.c_str(), L"Language", MB_OK | MB_ICONWARNING);
                            }
                        }
                    }
                    InvalidateRect(hwnd, nullptr, TRUE);
                }
                return 0;
            }
            break;
        }
        case WM_MOUSEWHEEL: {
            short zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (ctx->view->IsSettingsCenterOpen()) {
                int delta_px = (zDelta > 0) ? -48 : 48;
                ctx->view->ScrollSettingsBy(delta_px);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            const auto& all_tasks = ctx->view->GetFilteredAndSortedSummaries();
            auto geom = ctx->view->ComputeLayoutGeometry(ctx->view->GetScrollOffset());
            const int row_h = std::max(1, geom.task_row_height);
            const size_t visible_count = static_cast<size_t>(std::max(1, geom.table_body_rect.height() / row_h));
            const double max_offset = (all_tasks.size() > visible_count)
                ? static_cast<double>(all_tasks.size() - visible_count) : 0.0;
            if (!ctx->smooth_scroll_timer_active) {
                ctx->smooth_scroll_pos = static_cast<double>(ctx->view->GetScrollOffset());
                ctx->smooth_scroll_target = ctx->smooth_scroll_pos;
            }
            // Fractional wheel delta support (120 units per standard notch -> 3 rows)
            const double delta_rows = (-static_cast<double>(zDelta) / static_cast<double>(WHEEL_DELTA)) * 3.0;
            ctx->smooth_scroll_target = std::clamp(ctx->smooth_scroll_target + delta_rows, 0.0, max_offset);
            if (!ctx->smooth_scroll_timer_active) {
                SetTimer(hwnd, 2002, 16, nullptr);
                ctx->smooth_scroll_timer_active = true;
            }
            return 0;
        }
        case WM_VSCROLL: {
            return 0;
        }
    }
    handled = false;
    return 0;
}

LRESULT HandleKeyboardShortcutMessages(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    (void)hwnd; (void)wParam; (void)lParam; (void)ctx;
    switch (msg) {
        case WM_KEYDOWN: {
            bool ctrl_down = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (wParam == VK_ESCAPE && !ctx->conflict_dialog_task_id.empty()) {
                ResolveConflictDialog(*ctx, ConflictPolicy::kFailIfExists);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_ESCAPE && ctx->view->IsSettingsCenterOpen()) {
                ctx->view->CloseSettingsCenter(true);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (ctrl_down && (wParam == 'K' || wParam == 'F')) {
                if (ctx->hSearchEdit) {
                    SetFocus(ctx->hSearchEdit);
                    SendMessageW(ctx->hSearchEdit, EM_SETSEL, 0, -1);
                }
                return 0;
            } else if (ctrl_down && wParam == 'N') {
                ShowAddUrlQuickDialogWin32(hwnd, *ctx->view, *ctx->controller);
            } else if (ctrl_down && wParam == VK_OEM_COMMA) {
                ctx->view->OpenSettingsCenter(SettingsCategory::kGeneral);
            } else if (wParam == VK_DOWN) ctx->view->HandleKeyShortcut("VK_DOWN");
            else if (wParam == VK_UP) ctx->view->HandleKeyShortcut("VK_UP");
            else if (wParam == VK_HOME) ctx->view->HandleKeyShortcut("VK_HOME");
            else if (wParam == VK_END) ctx->view->HandleKeyShortcut("VK_END");
            else if (wParam == VK_SPACE) ctx->view->HandleKeyShortcut("VK_SPACE");
            else if (wParam == VK_DELETE) {
                if (shift_down) {
                    ctx->view->HandleKeyShortcut("Shift+Delete");
                } else {
                    ctx->view->HandleKeyShortcut("VK_DELETE");
                }
            } else if (wParam == VK_F5) ctx->view->HandleKeyShortcut("VK_F5");
            else if (wParam == VK_RETURN) ctx->view->ActionOpenCompletedFile(false);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
    }
    handled = false;
    return 0;
}

bool HandleSettingsCenterExtraControls(HWND hwnd, Win32WindowContext* ctx, const HitTestResult& hit, const SettingItemView* clicked_itm) {
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kActionButton &&
                        hit.task_id == "debrid_set_key") {
                        std::wstring val;
                        if (ShowSimpleInputDialogWin32(hwnd, L"Debrid API Key", L"Enter API key for selected Debrid provider:", L"", val)) {
                            std::string plain = WToUtf8(val);
                            if (plain.empty()) {
                                auto d = ctx->view->GetDraftSettings();
                                d.debrid_api_key_encrypted.clear();
                                (void)ctx->controller->UpdateSettings(d);
                            } else {
                                auto enc = CryptoUtils::ProtectSecret(plain);
                                if (enc.ok()) {
                                    auto d = ctx->view->GetDraftSettings();
                                    d.debrid_api_key_encrypted = CryptoUtils::Base64Encode(
                                        std::string_view(reinterpret_cast<const char*>(enc.value->data()), enc.value->size()));
                                    (void)ctx->controller->UpdateSettings(d);
                                }
                            }
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                        return true;
                    }
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kDropdown) {
                        RECT ctrl_rc = ToWinRect(clicked_itm->control_rect);
                        POINT pt{ctrl_rc.left, ctrl_rc.bottom + 2};
                        ClientToScreen(hwnd, &pt);
                        HMENU hMenu = CreatePopupMenu();
                        if (hit.task_id == "theme") {
                            const auto& current_theme = ctx->view->GetDraftSettings().theme;
                            AppendMenuW(hMenu, MF_STRING | (current_theme == "system" ? MF_CHECKED : 0), 1, L"System (follow Windows)");
                            AppendMenuW(hMenu, MF_STRING | (current_theme == "light" ? MF_CHECKED : 0), 2, L"Light");
                            AppendMenuW(hMenu, MF_STRING | (current_theme == "dark" || current_theme == "coral_dark" ? MF_CHECKED : 0), 3, L"Dark");
                            int choice = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                            DestroyMenu(hMenu);
                            if (choice == 1) ctx->view->SetDraftSettingByKey("theme", "system");
                            else if (choice == 2) ctx->view->SetDraftSettingByKey("theme", "light");
                            else if (choice == 3) ctx->view->SetDraftSettingByKey("theme", "dark");
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return true;
                        } else if (hit.task_id == "conflict_policy") {
                            auto pol = ctx->view->GetDraftSettings().conflict_policy;
                            AppendMenuW(hMenu, MF_STRING | (pol == ConflictPolicy::kAutoRename ? MF_CHECKED : 0), 1, L"Auto-Rename (Numbered Copy)");
                            AppendMenuW(hMenu, MF_STRING | (pol == ConflictPolicy::kOverwrite ? MF_CHECKED : 0), 2, L"Overwrite Existing File");
                            AppendMenuW(hMenu, MF_STRING | (pol == ConflictPolicy::kFailIfExists ? MF_CHECKED : 0), 3, L"Skip if Exists");
                            AppendMenuW(hMenu, MF_STRING | (pol == ConflictPolicy::kPrompt ? MF_CHECKED : 0), 4, L"Ask When File Exists");
                            int c = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                            DestroyMenu(hMenu);
                            if (c == 1) ctx->view->SetDraftSettingByKey("conflict_policy", "auto_rename");
                            else if (c == 2) ctx->view->SetDraftSettingByKey("conflict_policy", "overwrite");
                            else if (c == 3) ctx->view->SetDraftSettingByKey("conflict_policy", "fail_if_exists");
                            else if (c == 4) ctx->view->SetDraftSettingByKey("conflict_policy", "prompt");
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return true;
                        } else if (hit.task_id == "proxy_mode") {
                            auto pm = ctx->view->GetDraftSettings().proxy_mode;
                            AppendMenuW(hMenu, MF_STRING | (pm == "direct" ? MF_CHECKED : 0), 1, L"Direct (No Proxy)");
                            AppendMenuW(hMenu, MF_STRING | (pm == "system" ? MF_CHECKED : 0), 2, L"Use Windows System Proxy");
                            AppendMenuW(hMenu, MF_STRING | (pm == "manual" ? MF_CHECKED : 0), 3, L"Manual HTTP/SOCKS Proxy");
                            int c = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                            DestroyMenu(hMenu);
                            if (c == 1) ctx->view->SetDraftSettingByKey("proxy_mode", "direct");
                            else if (c == 2) ctx->view->SetDraftSettingByKey("proxy_mode", "system");
                            else if (c == 3) {
                                auto current = ctx->view->GetDraftSettings().proxy_server;
                                std::wstring proxy_value;
                                if (ShowSimpleInputDialogWin32(hwnd, L"Manual Proxy Server",
                                    L"Enter the HTTP proxy host and port (for example 127.0.0.1:8080):",
                                    Utf8ToW(current), proxy_value)) {
                                    auto saved_proxy = ctx->view->SetDraftSettingByKey("proxy_server", WToUtf8(proxy_value));
                                    if (saved_proxy.ok() && !proxy_value.empty()) ctx->view->SetDraftSettingByKey("proxy_mode", "manual");
                                }
                            }
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return true;
                        } else if (hit.task_id == "default_connections_per_task") {
                            auto conns = ctx->view->GetDraftSettings().default_connections_per_task;
                            const uint32_t presets[] = {1, 2, 4, 8, 16, 24, 32};
                            for (size_t i = 0; i < 7; ++i) {
                                std::wstring lbl = std::to_wstring(presets[i]) + L" Connections" + (presets[i] == 8 ? L" (Recommended)" : L"");
                                AppendMenuW(hMenu, MF_STRING | (conns == presets[i] ? MF_CHECKED : 0), static_cast<UINT_PTR>(10 + i), lbl.c_str());
                            }
                            int c = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                            DestroyMenu(hMenu);
                            if (c >= 10 && c < 17) {
                                ctx->view->SetDraftSettingByKey("default_connections_per_task", std::to_string(presets[c - 10]));
                            }
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return true;
                        } else if (hit.task_id == "max_concurrent_tasks") {
                            auto mc = ctx->view->GetDraftSettings().max_concurrent_tasks;
                            const uint32_t presets[] = {1, 2, 3, 4, 5, 6, 8, 10, 12, 16};
                            for (size_t i = 0; i < 10; ++i) {
                                std::wstring lbl = std::to_wstring(presets[i]) + L" Tasks" + (presets[i] == 3 ? L" (Default)" : (presets[i] == 6 ? L" (Recommended)" : L""));
                                AppendMenuW(hMenu, MF_STRING | (mc == presets[i] ? MF_CHECKED : 0), static_cast<UINT_PTR>(20 + i), lbl.c_str());
                            }
                            int c = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                            DestroyMenu(hMenu);
                            if (c >= 20 && c < 30) {
                                ctx->view->SetDraftSettingByKey("max_concurrent_tasks", std::to_string(presets[c - 20]));
                            }
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return true;
                        } else if (hit.task_id == "max_auto_retries") {
                            auto retries = ctx->view->GetDraftSettings().max_auto_retries;
                            const uint32_t presets[] = {0, 1, 2, 3, 5, 8, 10, 15, 20, 30, 50};
                            for (size_t i = 0; i < 11; ++i) {
                                std::wstring lbl = (presets[i] == 0) ? L"0 (No Retries)" : (std::to_wstring(presets[i]) + L" Retries" + (presets[i] == 5 ? L" (Default)" : L""));
                                AppendMenuW(hMenu, MF_STRING | (retries == presets[i] ? MF_CHECKED : 0), static_cast<UINT_PTR>(80 + i), lbl.c_str());
                            }
                            int c = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                            DestroyMenu(hMenu);
                            if (c >= 80 && c < 91) {
                                ctx->view->SetDraftSettingByKey("max_auto_retries", std::to_string(presets[c - 80]));
                            }
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return true;
                        } else if (hit.task_id == "retry_interval_sec") {
                            auto sec = ctx->view->GetDraftSettings().retry_interval_sec;
                            const uint32_t presets[] = {5, 10, 15, 30, 60, 120};
                            for (size_t i = 0; i < 6; ++i) {
                                std::wstring lbl = std::to_wstring(presets[i]) + L" Seconds" + (presets[i] == 15 ? L" (Default)" : L"");
                                AppendMenuW(hMenu, MF_STRING | (sec == presets[i] ? MF_CHECKED : 0), static_cast<UINT_PTR>(100 + i), lbl.c_str());
                            }
                            int c = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                            DestroyMenu(hMenu);
                            if (c >= 100 && c < 106) {
                                ctx->view->SetDraftSettingByKey("retry_interval_sec", std::to_string(presets[c - 100]));
                            }
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return true;
                        } else if (hit.task_id == "min_split_bytes") {
                            auto msb = ctx->view->GetDraftSettings().min_split_bytes;
                            const uint64_t presets[] = {65536ULL, 131072ULL, 262144ULL, 524288ULL, 1048576ULL, 2097152ULL, 5242880ULL};
                            const wchar_t* lbls[] = {L"64 KiB", L"128 KiB (Default)", L"256 KiB", L"512 KiB", L"1 MiB", L"2 MiB", L"5 MiB"};
                            for (size_t i = 0; i < 7; ++i) {
                                AppendMenuW(hMenu, MF_STRING | (msb == presets[i] ? MF_CHECKED : 0), static_cast<UINT_PTR>(110 + i), lbls[i]);
                            }
                            int c = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                            DestroyMenu(hMenu);
                            if (c >= 110 && c < 117) {
                                ctx->view->SetDraftSettingByKey("min_split_bytes", std::to_string(presets[c - 110]));
                            }
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return true;
                        } else if (hit.task_id == "speed_limit_bps") {
                            auto sp = ctx->view->GetDraftSettings().speed_limit_bps;
                            struct SpDef { uint64_t bps; const wchar_t* lbl; };
                            const SpDef sp_presets[] = {
                                {0ULL, L"Unlimited"},
                                {1048576ULL, L"1 MB/s (8 Mbps)"},
                                {5242880ULL, L"5 MB/s (40 Mbps)"},
                                {10485760ULL, L"10 MB/s (80 Mbps)"},
                                {26214400ULL, L"25 MB/s (200 Mbps)"},
                                {52428800ULL, L"50 MB/s (400 Mbps)"}
                            };
                            for (size_t i = 0; i < 6; ++i) {
                                AppendMenuW(hMenu, MF_STRING | (sp == sp_presets[i].bps ? MF_CHECKED : 0), static_cast<UINT_PTR>(30 + i), sp_presets[i].lbl);
                            }
                            int c = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                            DestroyMenu(hMenu);
                            if (c >= 30 && c < 36) {
                                ctx->view->SetDraftSettingByKey("speed_limit_bps", std::to_string(sp_presets[c - 30].bps));
                            }
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return true;
                        } else if (hit.task_id == "stall_timeout_ms") {
                            auto st = ctx->view->GetDraftSettings().stall_timeout_ms;
                            const int timeouts[] = {1500, 3000, 5000, 10000, 15000};
                            for (size_t i = 0; i < 5; ++i) {
                                std::wstring lbl = std::to_wstring(timeouts[i] / 1000) + L" Seconds" + (timeouts[i] == 3000 ? L" (Default)" : L"");
                                AppendMenuW(hMenu, MF_STRING | (st == timeouts[i] ? MF_CHECKED : 0), static_cast<UINT_PTR>(40 + i), lbl.c_str());
                            }
                            int c = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                            DestroyMenu(hMenu);
                            if (c >= 40 && c < 45) {
                                ctx->view->SetDraftSettingByKey("stall_timeout_ms", std::to_string(timeouts[c - 40]));
                            }
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return true;
                        } else if (hit.task_id == "queue_completion_action") {
                            auto qa = ctx->view->GetDraftSettings().queue_completion_action;
                            AppendMenuW(hMenu, MF_STRING | (qa == "NONE" ? MF_CHECKED : 0), 51, L"None (Do Nothing)");
                            AppendMenuW(hMenu, MF_STRING | (qa == "SLEEP" ? MF_CHECKED : 0), 52, L"Put PC to Sleep");
                            AppendMenuW(hMenu, MF_STRING | (qa == "SHUTDOWN" ? MF_CHECKED : 0), 53, L"Shutdown PC");
                            int c = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                            DestroyMenu(hMenu);
                            if (c == 51) ctx->view->SetDraftSettingByKey("queue_completion_action", "NONE");
                            else if (c == 52) ctx->view->SetDraftSettingByKey("queue_completion_action", "SLEEP");
                            else if (c == 53) ctx->view->SetDraftSettingByKey("queue_completion_action", "SHUTDOWN");
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return true;
                        } else {
                            DestroyMenu(hMenu);
                        }
                    }
    return false;
}

LRESULT HandleSettingsCenterClick(HWND hwnd, UINT msg, Win32WindowContext* ctx, const HitTestResult& hit, int x, int y, size_t scroll_offset) {
    (void)msg; (void)x; (void)y; (void)scroll_offset;
                if (hit.type == HitTargetType::kSettingsItemControl) {
                    if (hit.task_id == "default_download_dir") {
                        std::string chosen_dir = ctx->view->GetDraftSettings().default_download_dir;
                        if (SelectFolderWithDialogWin32(hwnd, chosen_dir)) {
                            ctx->view->SetDraftSettingByKey("default_download_dir", chosen_dir);
                        }
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                    auto sv = ctx->view->BuildSettingsCenterView();
                    const SettingItemView* clicked_itm = nullptr;
                    for (const auto& itm : sv.visible_items) {
                        if (itm.key == hit.task_id) {
                            clicked_itm = &itm;
                            break;
                        }
                    }
                    if (clicked_itm && hit.task_id == "proxy_server") {
                        std::wstring proxy_value;
                        if (ShowSimpleInputDialogWin32(hwnd, L"Manual Proxy Server",
                            L"Enter the HTTP proxy host and port (for example 127.0.0.1:8080):",
                            Utf8ToW(ctx->view->GetDraftSettings().proxy_server), proxy_value)) {
                            ctx->view->SetDraftSettingByKey("proxy_server", WToUtf8(proxy_value));
                        }
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kActionButton &&
                        hit.task_id == "admin_startup_log") {
                        ShowStartupLogDialogWin32(hwnd, *ctx->controller, ctx->view->GetPalette());
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kActionButton &&
                        hit.task_id == "report_bug_diagnostics") {
                        const auto ab = ctx->view->GetAboutDialogView();
                        radium::ui::RunReportBugWithDiagnosticsFlow(
                            hwnd,
                            ctx->controller->GetConfig().state_db_path,
                            ab.version);
                        return 0;
                    }
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kActionButton &&
                        hit.task_id == "check_for_updates") {
                        if (!ctx->view->IsUpdateCheckInProgress()) {
                            ctx->view->SetUpdateCheckInProgress(true);
                            StartGitHubUpdateCheck(hwnd, ctx->task_runner, ctx->alive_flag);
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                        return 0;
                    }
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kActionButton &&
                        hit.task_id == "download_browser_extension") {
                        ShowExtensionSetupDialogWin32(hwnd, *ctx->controller, ctx->view->GetPalette(), false /* is_first_launch */);
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kActionButton &&
                        hit.task_id == "open_developer_github") {
                        ShellExecuteW(hwnd, L"open", L"https://github.com/alve33", nullptr, nullptr, SW_SHOWNORMAL);
                        return 0;
                    }
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kActionButton &&
                        hit.task_id == "open_github_repo") {
                        ShellExecuteW(hwnd, L"open", L"https://github.com/alve33/Radium-Download-Manager", nullptr, nullptr, SW_SHOWNORMAL);
                        return 0;
                    }
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kActionButton &&
                        hit.task_id == "clear_host_policies") {
                        auto r = ctx->controller->ClearLearnedHostPolicies();
                        MessageBoxW(hwnd,
                            r.ok() ? L"Cleared all persisted per-host concurrency limits."
                                   : L"Failed to clear persisted host limits.",
                            L"Connection Policy",
                            MB_OK | (r.ok() ? MB_ICONINFORMATION : MB_ICONWARNING));
                        return 0;
                    }
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kActionButton &&
                        hit.task_id == "remote_generate_pair_code") {
                        auto code_res = ctx->controller->GenerateRemotePairingCode();
                        if (code_res.ok()) {
                            std::wstring pair_msg = L"6-Digit Remote Pairing Code (valid 5 min):\n\n" + Utf8ToW(*code_res.value);
                            MessageBoxW(hwnd, pair_msg.c_str(), L"Remote Control Pairing", MB_OK | MB_ICONINFORMATION);
                        } else {
                            std::wstring err_msg = Utf8ToW(code_res.error ? code_res.error->message : "Enable Remote Control first.");
                            MessageBoxW(hwnd, err_msg.c_str(), L"Remote Control Pairing", MB_OK | MB_ICONWARNING);
                        }
                        return 0;
                    }
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kActionButton &&
                        hit.task_id == "remote_manage_devices") {
                        auto devs = ctx->controller->LoadPersistedPairedDevices();
                        if (devs.empty()) {
                            MessageBoxW(hwnd, L"No paired remote-control devices found.", L"Paired Devices", MB_OK | MB_ICONINFORMATION);
                            return 0;
                        }
                        std::wstring list_msg = L"Paired devices (" + std::to_wstring(devs.size()) + L"):\n\n";
                        for (size_t i = 0; i < devs.size(); ++i) {
                            list_msg += std::to_wstring(i + 1) + L". " + Utf8ToW(devs[i].name) + L"\n";
                        }
                        list_msg += L"\nRevoke the most recent device (" + Utf8ToW(devs[0].name) + L")?";
                        if (MessageBoxW(hwnd, list_msg.c_str(), L"Paired Devices", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                            const std::string dev_id = CryptoUtils::ComputeBufferSha256Hex(devs[0].token);
                            auto r = ctx->controller->DeletePairedDeviceById(dev_id);
                            MessageBoxW(hwnd,
                                r.ok() ? L"Device revoked immediately." : L"Failed to revoke device.",
                                L"Paired Devices",
                                MB_OK | (r.ok() ? MB_ICONINFORMATION : MB_ICONWARNING));
                        }
                        return 0;
                    }
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kActionButton &&
                        hit.task_id == "debrid_test_connection") {
                        auto tr = ctx->controller->TestDebridConnection();
                        std::wstring debrid_msg = Utf8ToW(tr.ok() ? *tr.value : (tr.error ? tr.error->message : "Debrid check failed"));
                        MessageBoxW(hwnd, debrid_msg.c_str(), L"Debrid Connection", MB_OK | (tr.ok() ? MB_ICONINFORMATION : MB_ICONWARNING));
                        return 0;
                    }
                    if (clicked_itm && clicked_itm->control_type == SettingControlType::kActionButton &&
                        hit.task_id == "aria2_set_secret") {
                        std::wstring val;
                        if (ShowSimpleInputDialogWin32(hwnd, L"Aria2 JSON-RPC Secret", L"Enter Aria2 RPC secret token:", L"", val)) {
                            std::string plain = WToUtf8(val);
                            auto d = ctx->view->GetDraftSettings();
                            if (plain.empty()) {
                                d.aria2_rpc_secret.clear();
                                (void)ctx->controller->UpdateSettings(d);
                            } else {
                                auto enc = CryptoUtils::ProtectSecret(plain);
                                if (enc.ok()) {
                                    d.aria2_rpc_secret = "dpapi:" + CryptoUtils::Base64Encode(
                                        std::string_view(reinterpret_cast<const char*>(enc.value->data()), enc.value->size()));
                                    (void)ctx->controller->UpdateSettings(d);
                                }
                            }
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                        return 0;
                    }
                    if (HandleSettingsCenterExtraControls(hwnd, ctx, hit, clicked_itm)) return 0;
                }
                if (hit.type == HitTargetType::kSettingsRestoreDefaultsButton) {
                    if (MessageBoxW(hwnd, L"Restore all Radium settings to their factory defaults?", L"Confirm Restore Defaults", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        ctx->view->ActionRestoreDefaultSettings();
                    }
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                ctx->view->HandleMouseClick(x, y, msg == WM_LBUTTONDBLCLK, scroll_offset);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
    return 0;
}

LRESULT HandleLeftButtonDownMessages(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    (void)hwnd; (void)wParam; (void)lParam; (void)ctx;
    switch (msg) {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            if (!ctx->conflict_dialog_task_id.empty()) {
                if (ctx->conflict_dialog_processing) {
                    return 0;
                }
                RECT cr{}; GetClientRect(hwnd, &cr);
                auto lay = ComputeConflictDialogLayout(cr.right, cr.bottom, GetDpiForWindow(hwnd));
                auto inside = [x, y](const RECT& r) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; };
                if (inside(lay.close) || inside(lay.abort)) ResolveConflictDialog(*ctx, ConflictPolicy::kFailIfExists);
                else if (inside(lay.rename)) ResolveConflictDialog(*ctx, ConflictPolicy::kAutoRename);
                else if (inside(lay.overwrite)) ResolveConflictDialog(*ctx, ConflictPolicy::kOverwrite);
                else if (inside(lay.checkbox)) ctx->conflict_dialog_remember = !ctx->conflict_dialog_remember;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            size_t scroll_offset = ctx->view->GetScrollOffset();

            // Custom Slim Scrollbar Hit Test
            auto geom = ctx->view->ComputeLayoutGeometry(scroll_offset);
            const bool on_scrollbar = (x >= geom.table_body_rect.right - 16 && x <= geom.table_body_rect.right && y >= geom.table_body_rect.top && y <= geom.table_body_rect.bottom);
            if (on_scrollbar) {
                const auto& all_tasks = ctx->view->GetFilteredAndSortedSummaries();
                int row_h_calc = std::max(1, geom.task_row_height);
                size_t visible_count = static_cast<size_t>(std::max(1, geom.table_body_rect.height() / row_h_calc));
                if (all_tasks.size() > visible_count) {
                    size_t max_offset = all_tasks.size() - visible_count;
                    int track_top = geom.table_body_rect.top + 4;
                    int track_bottom = geom.table_body_rect.bottom - 4;
                    int track_h = std::max(10, track_bottom - track_top);
                    int thumb_h = std::max(24, static_cast<int>(track_h * visible_count / all_tasks.size()));
                    int thumb_travel = track_h - thumb_h;
                    int thumb_y = track_top + (thumb_travel > 0 ? static_cast<int>(thumb_travel * std::min(scroll_offset, max_offset) / max_offset) : 0);

                    if (y >= thumb_y && y <= thumb_y + thumb_h) {
                        ctx->is_dragging_vscroll = true;
                        ctx->vscroll_drag_start_y = y;
                        ctx->vscroll_drag_start_offset = scroll_offset;
                        SetCapture(hwnd);
                        return 0;
                    } else if (y < thumb_y) {
                        ctx->view->ScrollBy(-static_cast<int>(visible_count));
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    } else {
                        ctx->view->ScrollBy(static_cast<int>(visible_count));
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
            }

            int div_idx = ctx->view->HitTestColumnDivider(x, y, scroll_offset);
            if (div_idx >= 0 && msg == WM_LBUTTONDOWN) {
                SetCapture(hwnd);
                ctx->view->StartColumnResize(div_idx, x);
                return 0;
            }

            auto hit = ctx->view->HitTestPoint(x, y, scroll_offset);
            if (hit.type == HitTargetType::kSidebarLanguageButton) {
                if (msg == WM_LBUTTONDOWN && (GetTickCount64() - ctx->last_language_menu_closed_ms >= 250)) {
                    ctx->language_button_pressed = true;
                }
                return 0;
            }
            if (hit.type == HitTargetType::kThemeToggleButton) {
                auto changed = ctx->view->ToggleTheme();
                if (changed.ok()) {
                    ApplyNativeWindowTheme(hwnd, ctx->view->GetPalette());
                } else {
                    InvalidateRect(hwnd, nullptr, TRUE);
                }
                return 0;
            }
            if (hit.type == HitTargetType::kToolsMenuButton && msg == WM_LBUTTONDOWN) {
                geom = ctx->view->ComputeLayoutGeometry(scroll_offset);
                POINT pt{geom.tools_button_rect.left, geom.tools_button_rect.bottom + 2};
                ClientToScreen(hwnd, &pt);
                ShowGlobalToolsMenuWin32(hwnd, ctx, pt);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }

            // Track pressed toolbar button for press animation feedback
            if (msg == WM_LBUTTONDOWN) {
                int new_pressed = -1;
                if (hit.type == HitTargetType::kToolbarButton) new_pressed = hit.index;
                else if (hit.type == HitTargetType::kAddDownloadButton) new_pressed = 0;
                else if (hit.type == HitTargetType::kThemeToggleButton) new_pressed = -2;
                ctx->view->GetAnimationState().pressed_toolbar_idx = new_pressed;
                InvalidateRect(hwnd, nullptr, FALSE);
            }

            if (ctx->view->IsSettingsCenterOpen()) {
                return HandleSettingsCenterClick(hwnd, msg, ctx, hit, x, y, scroll_offset);
            }

            if (hit.type == HitTargetType::kSortDropdown) {
                geom = ctx->view->ComputeLayoutGeometry(scroll_offset);
                POINT pt{geom.sort_dropdown_rect.left, geom.sort_dropdown_rect.bottom + 2};
                ClientToScreen(hwnd, &pt);
                HMENU hMenu = CreatePopupMenu();
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSortColumn() == SortColumn::kCreatedAt && !ctx->view->IsSortAscending() ? MF_CHECKED : 0), 101, L"Newest (Default)");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSortColumn() == SortColumn::kCreatedAt && ctx->view->IsSortAscending() ? MF_CHECKED : 0), 102, L"Oldest");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSortColumn() == SortColumn::kFileName && ctx->view->IsSortAscending() ? MF_CHECKED : 0), 103, L"Name (A-Z)");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSortColumn() == SortColumn::kFileName && !ctx->view->IsSortAscending() ? MF_CHECKED : 0), 104, L"Name (Z-A)");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSortColumn() == SortColumn::kSize && !ctx->view->IsSortAscending() ? MF_CHECKED : 0), 105, L"Size (Largest)");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSortColumn() == SortColumn::kSize && ctx->view->IsSortAscending() ? MF_CHECKED : 0), 106, L"Size (Smallest)");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSortColumn() == SortColumn::kStatus ? MF_CHECKED : 0), 107, L"Status");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSortColumn() == SortColumn::kSpeed ? MF_CHECKED : 0), 108, L"Speed (Fastest)");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSortColumn() == SortColumn::kProgress && !ctx->view->IsSortAscending() ? MF_CHECKED : 0), 109, L"Progress (Highest)");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSortColumn() == SortColumn::kProgress && ctx->view->IsSortAscending() ? MF_CHECKED : 0), 110, L"Progress (Lowest)");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSortColumn() == SortColumn::kEta && ctx->view->IsSortAscending() ? MF_CHECKED : 0), 111, L"ETA (Shortest)");
                int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                DestroyMenu(hMenu);
                if (cmd == 101) ctx->view->SetSort(SortColumn::kCreatedAt, false);
                else if (cmd == 102) ctx->view->SetSort(SortColumn::kCreatedAt, true);
                else if (cmd == 103) ctx->view->SetSort(SortColumn::kFileName, true);
                else if (cmd == 104) ctx->view->SetSort(SortColumn::kFileName, false);
                else if (cmd == 105) ctx->view->SetSort(SortColumn::kSize, false);
                else if (cmd == 106) ctx->view->SetSort(SortColumn::kSize, true);
                else if (cmd == 107) ctx->view->SetSort(SortColumn::kStatus, true);
                else if (cmd == 108) ctx->view->SetSort(SortColumn::kSpeed, false);
                else if (cmd == 109) ctx->view->SetSort(SortColumn::kProgress, false);
                else if (cmd == 110) ctx->view->SetSort(SortColumn::kProgress, true);
                else if (cmd == 111) ctx->view->SetSort(SortColumn::kEta, true);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }

            if (hit.type == HitTargetType::kFilterDropdown) {
                geom = ctx->view->ComputeLayoutGeometry(scroll_offset);
                POINT pt{geom.filter_dropdown_rect.left, geom.filter_dropdown_rect.bottom + 2};
                ClientToScreen(hwnd, &pt);
                HMENU hMenu = CreatePopupMenu();
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSelectedCategory() == SidebarCategory::kAllDownloads ? MF_CHECKED : 0), 201, L"All Files");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSelectedCategory() == SidebarCategory::kInProgress ? MF_CHECKED : 0), 202, L"In Progress");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSelectedCategory() == SidebarCategory::kCompleted ? MF_CHECKED : 0), 203, L"Completed");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSelectedCategory() == SidebarCategory::kQueued ? MF_CHECKED : 0), 204, L"Queued");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSelectedCategory() == SidebarCategory::kFailed ? MF_CHECKED : 0), 207, L"Failed / Canceled");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSelectedCategory() == SidebarCategory::kVideoDownloads ? MF_CHECKED : 0), 205, L"Video Downloads");
                AppendMenuW(hMenu, MF_STRING | (ctx->view->GetSelectedCategory() == SidebarCategory::kScheduled ? MF_CHECKED : 0), 206, L"Scheduled");
                int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                DestroyMenu(hMenu);
                if (cmd == 201) ctx->view->SelectCategory(SidebarCategory::kAllDownloads);
                else if (cmd == 202) ctx->view->SelectCategory(SidebarCategory::kInProgress);
                else if (cmd == 203) ctx->view->SelectCategory(SidebarCategory::kCompleted);
                else if (cmd == 204) ctx->view->SelectCategory(SidebarCategory::kQueued);
                else if (cmd == 205) ctx->view->SelectCategory(SidebarCategory::kVideoDownloads);
                else if (cmd == 206) ctx->view->SelectCategory(SidebarCategory::kScheduled);
                else if (cmd == 207) ctx->view->SelectCategory(SidebarCategory::kFailed);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }

            if (hit.type == HitTargetType::kSearchBox && ctx->hSearchEdit) {
                SetFocus(ctx->hSearchEdit);
                SendMessageW(ctx->hSearchEdit, EM_SETSEL, 0, -1);
                return 0;
            }

            if (msg == WM_LBUTTONDOWN && !ctx->view->IsSettingsCenterOpen() &&
                geom.table_body_rect.Contains(x, y) && !on_scrollbar && div_idx < 0 &&
                hit.type != HitTargetType::kRowCheckbox) {
                ctx->marquee_pending = true;
                ctx->marquee_active = false;
                ctx->marquee_ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                ctx->marquee_start = {x, y};
                ctx->marquee_current = {x, y};
                ctx->marquee_base_selection = ctx->view->GetCheckedTaskIds();
                if ((GetKeyState(VK_SHIFT) & 0x8000) != 0 && hit.type == HitTargetType::kTaskRow &&
                    !hit.task_id.empty() && !ctx->last_click_anchor_id.empty()) {
                    const auto& all_tasks = ctx->view->GetFilteredAndSortedSummaries();
                    size_t a_idx = all_tasks.size(), b_idx = all_tasks.size();
                    for (size_t i = 0; i < all_tasks.size(); ++i) {
                        if (all_tasks[i].task_id == ctx->last_click_anchor_id) a_idx = i;
                        if (all_tasks[i].task_id == hit.task_id) b_idx = i;
                    }
                    if (a_idx < all_tasks.size() && b_idx < all_tasks.size()) {
                        const size_t lo = std::min(a_idx, b_idx);
                        const size_t hi = std::max(a_idx, b_idx);
                        if (!ctx->marquee_ctrl) ctx->view->ClearCheckedTasks();
                        for (size_t i = lo; i <= hi; ++i) {
                            ctx->view->SetTaskChecked(all_tasks[i].task_id, true);
                        }
                    }
                } else if (hit.type == HitTargetType::kTaskRow && !hit.task_id.empty()) {
                    ctx->last_click_anchor_id = hit.task_id;
                }
            }
            ctx->view->HandleMouseClick(x, y, msg == WM_LBUTTONDBLCLK, scroll_offset);

            if (msg == WM_LBUTTONDBLCLK && hit.type == HitTargetType::kTaskRow) {
                std::string sel_id = ctx->view->GetSelectedTaskId();
                if (!sel_id.empty()) {
                    if (auto sel_task = ctx->controller->GetTask(sel_id); sel_task.has_value() && sel_task->waits_for_address) {
                        ExecuteContextCommandWin32(hwnd, ctx, IDM_CTX_REFRESH_URL, sel_task);
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
            }

            if (hit.type == HitTargetType::kToolbarButton || hit.type == HitTargetType::kAddDownloadButton) {
                geom = ctx->view->ComputeLayoutGeometry(scroll_offset);
                if (hit.type == HitTargetType::kAddDownloadButton) {
                    ShowAddUrlQuickDialogWin32(hwnd, *ctx->view, *ctx->controller);
                } else if (hit.index >= 0 && static_cast<size_t>(hit.index) < geom.toolbar_buttons.size()) {
                    auto aid = geom.toolbar_buttons[static_cast<size_t>(hit.index)].action_id;
                    if (aid == ToolbarActionId::kAddUrl) {
                        ShowAddUrlQuickDialogWin32(hwnd, *ctx->view, *ctx->controller);
                    }
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
    }
    handled = false;
    return 0;
}

LRESULT HandlePointerAndKeyboard(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    LRESULT res = 0;
    handled = true;
    res = HandleHoverDragWheelMessages(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = true;
    res = HandleKeyboardShortcutMessages(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = true;
    res = HandleLeftButtonDownMessages(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = false;
    return 0;
}

LRESULT HandleDpiAndLayout(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    (void)hwnd; (void)wParam; (void)lParam; (void)ctx;
    switch (msg) {
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = ctx->view->GetMetrics().min_window_width;
            mmi->ptMinTrackSize.y = ctx->view->GetMetrics().min_window_height;
            return 0;
        }
        case WM_DPICHANGED: {
            UINT new_dpi = HIWORD(wParam);
            const auto* suggested = reinterpret_cast<const RECT*>(lParam);
            ctx->view->SetWindowDimensions(
                suggested->right - suggested->left,
                suggested->bottom - suggested->top,
                new_dpi);
            SetWindowPos(
                hwnd, nullptr,
                suggested->left, suggested->top,
                suggested->right - suggested->left,
                suggested->bottom - suggested->top,
                SWP_NOZORDER | SWP_NOACTIVATE);
            SyncSearchEditLayout(ctx);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_SIZE: {
            if (wParam == SIZE_MINIMIZED) {
                ctx->view->SetWindowVisibility(true, true);
                return 0;
            }
            ctx->view->SetWindowVisibility(IsWindowVisible(hwnd) != FALSE, false);
            UINT dpi = GetDpiForWindow(hwnd);
            ctx->view->SetWindowDimensions(LOWORD(lParam), HIWORD(lParam), dpi > 0 ? dpi : 96);
            auto geom = ctx->view->ComputeLayoutGeometry(ctx->view->GetScrollOffset());
            if (ctx->hThemeTooltip) {
                TOOLINFOW tool{};
                tool.cbSize = sizeof(tool);
                tool.hwnd = hwnd;
                tool.uId = 1;
                tool.rect = ToWinRect(geom.theme_button_rect);
                SendMessageW(ctx->hThemeTooltip, TTM_NEWTOOLRECTW, 0, reinterpret_cast<LPARAM>(&tool));
            }
            SyncSearchEditLayout(ctx);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_POWERBROADCAST: {
            if (wParam == PBT_APMSUSPEND) {
                if (ctx && ctx->controller) {
                    ctx->controller->OnSystemSuspend();
                }
                return TRUE;
            } else if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
                if (ctx && ctx->controller) {
                    ctx->controller->OnSystemResume();
                }
                return TRUE;
            }
            break;
        }
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED: {
            if (ctx && ctx->view && ctx->controller) {
                const bool is_theme_setting = (msg == WM_THEMECHANGED) ||
                    (lParam == 0) ||
                    (_wcsicmp(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0);
                if (is_theme_setting) {
                    if (ctx->controller->GetSettings().theme == "system") {
                        ctx->view->RefreshSystemTheme(IsWindowsAppThemeLight());
                    }
                    ApplyNativeWindowTheme(hwnd, ctx->view->GetPalette());
                    InvalidateRect(hwnd, nullptr, TRUE);
                }
            }
            break;
        }
    }
    handled = false;
    return 0;
}

LRESULT HandleAccessibility(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    (void)hwnd; (void)wParam; (void)lParam; (void)ctx;
    switch (msg) {
        case WM_GETOBJECT: {
            if (static_cast<long>(lParam) == UiaRootObjectId) {
                if (!ctx->pUiaProvider) {
                    auto* uia = new RadiumTaskListUiaProvider(hwnd, ctx->view);
                    if (ctx->view) {
                        auto* view_ptr = ctx->view;
                        uia->SetCallbacks(
                            [view_ptr]() {
                                std::vector<UiaRowSnapshot> out;
                                const auto rows = view_ptr->BuildVisibleTaskRows(view_ptr->GetScrollOffset(), 100);
                                out.reserve(rows.size());
                                for (size_t i = 0; i < rows.size(); ++i) {
                                    UiaRowSnapshot snap;
                                    snap.task_id = rows[i].task_id;
                                    snap.name = Utf8ToW(rows[i].display_filename);
                                    snap.status = Utf8ToW(rows[i].status_text);
                                    snap.bounds = ToWinRect(view_ptr->GetRowRect(i));
                                    snap.selected = rows[i].selected;
                                    out.push_back(std::move(snap));
                                }
                                return out;
                            },
                            [view_ptr, hwnd](const std::string& tid) {
                                view_ptr->SelectTask(tid);
                                InvalidateRect(hwnd, nullptr, FALSE);
                            });
                    }
                    ctx->pUiaProvider = uia;
                }
                return UiaReturnRawElementProvider(hwnd, wParam, lParam, ctx->pUiaProvider);
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
    }
    handled = false;
    return 0;
}

LRESULT HandleDownloadConflictAppMessages(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    (void)hwnd; (void)wParam; (void)lParam; (void)ctx;
    switch (msg) {
        case WM_DROPFILES: {
            HDROP hDrop = reinterpret_cast<HDROP>(wParam);
            UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                wchar_t filePath[MAX_PATH];
                if (DragQueryFileW(hDrop, i, filePath, MAX_PATH) > 0) {
                    std::filesystem::path p(filePath);
                    std::string ext = p.extension().string();
                    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

                    if (ext == ".torrent") {
                        // Route dropped torrents directly to dedicated Add Torrent dialog
                        std::string tor_path = WToUtf8(filePath);
                        auto parsed = torrent::TorrentParser::ParseTorrentFile(tor_path);
                        if (parsed.ok()) {
                            auto tinfo = std::move(*parsed.value);
                            std::string default_dir = ctx->controller->GetSettings().default_download_dir;
                            bool start_torrent = true;
                            AddTorrentDialogResult dlg_res;
                            if (ShowAddTorrentDialogWin32(hwnd, *ctx->view, *ctx->controller, tinfo, tor_path, default_dir,
                                                          start_torrent, &default_dir, &start_torrent, nullptr, &dlg_res)) {
                                TaskModel t;
                                t.task_type = TaskType::kTorrent;
                                t.url = tor_path;
                                t.file_name = tinfo.name.empty() ? PathSanitizer::PathToUtf8(p.filename()) : tinfo.name;
                                ApplyAddTorrentDialogResultToTask(t, tinfo, dlg_res, ctx->controller);
                                auto res = ctx->controller->AddTask(std::move(t), start_torrent, false);
                                if (res.ok()) {
                                    ctx->view->SelectTask(res.value->task_id);
                                    ctx->view->ScrollTaskIntoView(res.value->task_id, true);
                                }
                            }
                        } else {
                            std::wstring err = L"Failed to parse torrent file:\n" + Utf8ToW(parsed.error->message);
                            MessageBoxW(hwnd, err.c_str(), L"Invalid Torrent", MB_OK | MB_ICONERROR);
                        }
                    } else if (ext == ".txt" || ext == ".csv" || ext == ".json") {
                        std::ifstream ifs(p);
                        if (ifs) {
                            std::stringstream ss_file;
                            ss_file << ifs.rdbuf();
                            std::string content = ss_file.str();
                            if (ext == ".json") {
                                ctx->controller->ImportTasksData(content, storage::ExportFormat::kJson);
                            } else if (ext == ".csv") {
                                ctx->controller->ImportTasksData(content, storage::ExportFormat::kCsv);
                            } else {
                                auto urls_res = storage::TaskImportExport::ImportFromUrlList(content);
                                if (urls_res.ok()) {
                                    for (auto& task_item : urls_res.value.value()) {
                                        ctx->controller->AddTask(std::move(task_item), true, false);
                                    }
                                }
                            }
                        }
                    } else {
                        std::string target_str = WToUtf8(filePath);
                        ShowNewDownloadDialogWin32(hwnd, *ctx->view, *ctx->controller, target_str, PathSanitizer::PathToUtf8(p.filename()));
                    }
                }
            }
            DragFinish(hDrop);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_RADIUM_SHOW_CONFLICT: {
            if (lParam != 0) {
                auto incoming = TakeOwnedPayload<Win32WindowContext::PendingConflictItem>(lParam);
                EnqueueConflictPrompt(*ctx, std::move(*incoming));
            } else {
                RefreshConflictDialog(*ctx);
            }
            if (!IsWindowVisible(hwnd)) {
                ShowWindow(hwnd, SW_SHOW);
            }
            if (IsIconic(hwnd)) {
                ShowWindow(hwnd, SW_RESTORE);
            }
            ctx->view->SetWindowVisibility(true, false);
            SetForegroundWindow(hwnd);
            BringWindowToTop(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_RADIUM_CONFLICT_COMMIT_COMPLETE: {
            auto payload = TakeOwnedPayload<ConflictCommitPayload>(lParam);
            ctx->conflict_dialog_processing = false;
            ctx->conflict_dialog_processing_choice = ConflictPolicy::kPrompt;
            if (!payload) {
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (!payload->settings_warning.empty()) {
                std::wstring message = L"This download choice will be applied, but Radium could not remember it: " + Utf8ToW(payload->settings_warning);
                MessageBoxW(hwnd, message.c_str(), L"Could not save preference", MB_OK | MB_ICONWARNING);
            }
            if (payload->success) {
                if (!ctx->pending_conflicts.empty()) {
                    const auto& front = ctx->pending_conflicts.front();
                    if (ctx->ipc_server && !front.draft_task.task_id.empty()) {
                        ctx->ipc_server->ResolvePendingOffer(front.draft_task.task_id);
                    }
                    ctx->pending_conflicts.pop_front();
                }
                ctx->conflict_dialog_task_id.clear();
                ctx->conflict_dialog_path.clear();
                ctx->conflict_dialog_remember = false;
                ctx->conflict_validation_error.clear();
                HideConflictRenameEdit(*ctx);
                if (!ctx->pending_conflicts.empty()) {
                    ActivatePendingConflict(*ctx, ctx->pending_conflicts.front());
                }
                if (!payload->task_id.empty()) {
                    ctx->view->SelectTask(payload->task_id);
                    ctx->view->ScrollTaskIntoView(payload->task_id, true);
                }
            } else {
                ctx->conflict_validation_error = payload->error_message.empty()
                    ? "Could not apply conflict resolution for the selected destination."
                    : payload->error_message;
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_RADIUM_TASK_NOTIFICATION: {
            auto notice = TakeOwnedPayload<TaskNotificationPayload>(lParam);
            if (notice && ctx->tray_added) {
                if (!notice->success && !notice->task_id.empty() &&
                    !ctx->notified_failure_task_ids.insert(notice->task_id).second) {
                    return 0;
                }
                QUERY_USER_NOTIFICATION_STATE quns = QUNS_ACCEPTS_NOTIFICATIONS;
                if (SUCCEEDED(SHQueryUserNotificationState(&quns)) &&
                    quns != QUNS_ACCEPTS_NOTIFICATIONS &&
                    quns != QUNS_APP) {
                    // Focus Assist / Full-screen D3D / Presentation mode active: do not interrupt user
                    return 0;
                }
                if (!radium::platform::WindowsIntegrations::ShowToastNotification(notice->title, notice->message)) {
                    NOTIFYICONDATAW nid{};
                    nid.cbSize = sizeof(NOTIFYICONDATAW);
                    nid.hWnd = hwnd;
                    nid.uID = 1;
                    nid.uFlags = NIF_INFO;
                    nid.dwInfoFlags = (notice->success ? NIIF_INFO : NIIF_ERROR) | NIIF_RESPECT_QUIET_TIME;
                    wcsncpy_s(nid.szInfoTitle, notice->title.c_str(), _TRUNCATE);
                    wcsncpy_s(nid.szInfo, notice->message.c_str(), _TRUNCATE);
                    Shell_NotifyIconW(NIM_MODIFY, &nid);
                }
            }
            return 0;
        }
        case WM_RADIUM_UPDATE_CHECK_COMPLETE: {
            if (ctx && ctx->view) {
                ctx->view->SetUpdateCheckInProgress(false);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            auto update = TakeOwnedPayload<UpdateCheckPayload>(lParam);
            if (!update) return 0;
            const int choice = MessageBoxW(hwnd, update->message.c_str(), update->title.c_str(),
                update->available && update->matching_installer ? MB_YESNO | MB_ICONINFORMATION : MB_OK | MB_ICONINFORMATION);
            const std::wstring release_prefix = Utf8ToW(std::string(radium::config::UpdateAndReleaseConfig::kReleasePrefixUrl));
            if (update->available && update->matching_installer && choice == IDYES &&
                !update->release_url.empty() && update->release_url.rfind(release_prefix, 0) == 0) {
                ShellExecuteW(hwnd, L"open", update->release_url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            return 0;
        }
        case WM_RADIUM_CHECK_FIRST_LAUNCH_ONBOARDING: {
            if (ctx && ctx->controller && ctx->view &&
                ctx->view->IsFirstLaunchOnboardingEligible() &&
                ctx->pending_conflicts.empty() &&
                ctx->controller->ShouldShowExtensionOnboarding()) {
                ctx->view->SetFirstLaunchOnboardingEligible(false);
                ShowExtensionSetupDialogWin32(hwnd, *ctx->controller, ctx->view->GetPalette(), true /* is_first_launch */);
            }
            return 0;
        }
    }
    handled = false;
    return 0;
}

LRESULT HandleNewDownloadAppMessages(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    (void)hwnd; (void)wParam; (void)lParam; (void)ctx;
    switch (msg) {
        case WM_RADIUM_SHOW_NEW_DOWNLOAD: {
            if (ctx && ctx->view) {
                ctx->view->SetFirstLaunchOnboardingEligible(false);
            }
            auto offer = TakeOwnedPayload<OfferNotificationData>(lParam);
            if (offer) {
                RADIUM_LOG_INFO("UI", "DOWNLOAD_OFFER_RECEIVED: taskId=" + offer->task_id + " filename=" + offer->file_name);

                // Immediately bring the full Radium application to the foreground
                if (!IsWindowVisible(hwnd)) {
                    ShowWindow(hwnd, SW_SHOW);
                }
                if (IsIconic(hwnd)) {
                    ShowWindow(hwnd, SW_RESTORE);
                }
                ctx->view->SetWindowVisibility(true, false);
                SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
                SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
                SetForegroundWindow(hwnd);
                BringWindowToTop(hwnd);
                PostMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);

                if (offer->url.rfind("magnet:?", 0) == 0) {
                    auto mag_res = torrent::TorrentParser::ParseMagnetUri(offer->url);
                    if (ctx->ipc_server && !offer->task_id.empty()) {
                        ctx->ipc_server->ResolvePendingOffer(offer->task_id);
                    }
                    if (!mag_res.ok()) {
                        MessageBoxW(hwnd, Utf8ToW("Invalid magnet link:\n" + mag_res.error->message).c_str(),
                                    L"Invalid Magnet", MB_OK | MB_ICONERROR);
                        return 0;
                    }
                    auto tinfo = std::move(*mag_res.value);
                    std::string target_dir = offer->save_dir.empty()
                        ? (ctx->controller->GetSettings().last_download_dir.empty()
                            ? ctx->controller->GetSettings().default_download_dir
                            : ctx->controller->GetSettings().last_download_dir)
                        : offer->save_dir;
                    auto tor_report = ctx->controller->InspectIncomingTorrent(tinfo, target_dir);
                    if (tor_report.kind == DownloadController::IncomingConflictKind::kActiveOrQueuedSameDownload &&
                        tor_report.matched_task.has_value()) {
                        ctx->view->SelectTask(tor_report.matched_task->task_id);
                        ctx->view->ScrollTaskIntoView(tor_report.matched_task->task_id, true);
                        return 0;
                    }
                    if (tor_report.has_conflict() &&
                        ctx->controller->GetSettings().conflict_policy == ConflictPolicy::kPrompt) {
                        Win32WindowContext::PendingConflictItem item;
                        item.draft_task = offer->draft_task;
                        item.draft_task.task_type = TaskType::kTorrent;
                        item.draft_task.url = offer->url;
                        item.draft_task.file_name = tinfo.name.empty() ? offer->file_name : tinfo.name;
                        item.draft_task.save_dir = target_dir;
                        item.torrent_info = std::move(tinfo);
                        item.report = std::move(tor_report);
                        item.start_immediately = true;
                        EnqueueConflictPrompt(*ctx, std::move(item));
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                    TaskModel t = offer->draft_task;
                    t.task_type = TaskType::kTorrent;
                    t.category = "Torrents";
                    t.url = offer->url;
                    t.save_dir = target_dir;
                    t.file_name = tinfo.name.empty() ? offer->file_name : tinfo.name;
                    auto added = ctx->controller->AddTask(std::move(t), true, false);
                    if (added.ok()) {
                        ctx->view->SelectTask(added.value->task_id);
                        ctx->view->ScrollTaskIntoView(added.value->task_id, true);
                    }
                    return 0;
                }

                if (IsRemoteTorrentOffer(*offer)) {
                    OfferNotificationData torrent_offer = *offer;
                    if (ctx->ipc_server && !offer->task_id.empty()) {
                        ctx->ipc_server->ResolvePendingOffer(offer->task_id);
                    }
                    offer.reset();
                    const std::string torrent_task_id = torrent_offer.task_id;
                    std::string target_dir = torrent_offer.save_dir.empty()
                        ? (ctx->controller->GetSettings().last_download_dir.empty()
                            ? ctx->controller->GetSettings().default_download_dir
                            : ctx->controller->GetSettings().last_download_dir)
                        : torrent_offer.save_dir;
                    try {
                        auto alive = ctx->alive_flag;
                        DownloadController* controller_ptr = ctx->controller;
                        auto shared_offer = std::make_shared<OfferNotificationData>(std::move(torrent_offer));
                        // Show immediate skeleton of the Add Torrent dialog while metadata fetches in background.
                        ShowTorrentLoadingSkeleton(hwnd, ctx);
                        // Dedicated thread so torrent metadata retrieval is never queued behind slow background jobs.
                        std::thread([hwnd, alive, controller_ptr, shared_offer, target_dir]() {
                            if (!alive || !alive->load(std::memory_order_acquire)) return;
                            auto payload = std::make_unique<TorrentFetchPayload>();
                            payload->offer = std::move(*shared_offer);
                            payload->target_save_dir = target_dir;
                            try {
                                auto fetched = FetchTorrentMetainfo(payload->offer);
                                if (fetched.ok()) {
                                    payload->metainfo_path = std::move(*fetched.value);
                                    auto parsed = torrent::TorrentParser::ParseTorrentFile(payload->metainfo_path);
                                    if (parsed.ok()) {
                                        payload->parsed_info = std::move(*parsed.value);
                                        payload->has_parsed_info = true;
                                        if (controller_ptr) {
                                            payload->precomputed_conflict =
                                                controller_ptr->InspectIncomingTorrent(payload->parsed_info, payload->target_save_dir);
                                            payload->has_precomputed_conflict = true;
                                        }
                                    }
                                } else {
                                    payload->error_message = fetched.error->message;
                                }
                            } catch (const std::exception& ex) {
                                payload->error_message = ex.what();
                            } catch (...) {
                                RADIUM_LOG_ERROR("UI", "Unknown exception while retrieving torrent metadata for task_id=" + payload->offer.task_id);
                                payload->error_message = "Unexpected error while retrieving torrent metadata";
                            }
                            std::string fetched_dir_to_clean = payload->metainfo_path;
                            if (!alive->load(std::memory_order_acquire) ||
                                !PostOwnedPayload(hwnd, WM_RADIUM_TORRENT_FETCH_COMPLETE, std::move(payload))) {
                                std::error_code ignored;
                                if (!fetched_dir_to_clean.empty()) {
                                    std::filesystem::remove_all(std::filesystem::path(fetched_dir_to_clean).parent_path(), ignored);
                                }
                            }
                        }).detach();
                    } catch (...) {
                        RADIUM_LOG_ERROR("UI", "Unknown exception starting torrent metadata retrieval for task_id=" + torrent_task_id);
                        ctx->controller->CancelTask(torrent_task_id);
                        ctx->controller->RemoveTask(torrent_task_id, false);
                        MessageBoxW(hwnd, L"Could not start torrent metadata retrieval.", L"Torrent Error", MB_OK | MB_ICONERROR);
                    }
                    return 0;
                }

                bool is_offer_torrent = (offer->url.rfind(".torrent") != std::string::npos);
                std::error_code tor_ec;
                if (is_offer_torrent && std::filesystem::exists(offer->url, tor_ec)) {
                    auto parsed = torrent::TorrentParser::ParseTorrentFile(offer->url);
                    if (parsed.ok()) {
                        auto tinfo = std::move(*parsed.value);
                        std::string target_dir = offer->save_dir.empty()
                            ? (ctx->controller->GetSettings().last_download_dir.empty()
                                ? ctx->controller->GetSettings().default_download_dir
                                : ctx->controller->GetSettings().last_download_dir)
                            : offer->save_dir;
                        auto tor_report = ctx->controller->InspectIncomingTorrent(tinfo, target_dir);
                        if (tor_report.has_conflict() &&
                            ctx->controller->GetSettings().conflict_policy == ConflictPolicy::kPrompt) {
                            Win32WindowContext::PendingConflictItem item;
                            item.draft_task = offer->draft_task;
                            item.draft_task.task_type = TaskType::kTorrent;
                            item.draft_task.file_name = tinfo.name.empty() ? offer->file_name : tinfo.name;
                            item.draft_task.save_dir = target_dir;
                            item.torrent_info = std::move(tinfo);
                            item.report = std::move(tor_report);
                            item.start_immediately = true;
                            EnqueueConflictPrompt(*ctx, std::move(item));
                            InvalidateRect(hwnd, nullptr, FALSE);
                        } else {
                            AddTorrentDialogResult dlg_res;
                            if (ShowAddTorrentDialogWin32(hwnd, *ctx->view, *ctx->controller, tinfo, offer->url, target_dir, true, &target_dir, nullptr, nullptr, &dlg_res)) {
                            auto post_report = ctx->controller->InspectIncomingTorrent(tinfo, target_dir);
                            if (post_report.has_conflict() &&
                                ctx->controller->GetSettings().conflict_policy == ConflictPolicy::kPrompt) {
                                Win32WindowContext::PendingConflictItem item;
                                item.draft_task = offer->draft_task;
                                item.draft_task.task_type = TaskType::kTorrent;
                                item.draft_task.file_name = tinfo.name.empty() ? offer->file_name : tinfo.name;
                                ApplyAddTorrentDialogResultToTask(item.draft_task, tinfo, dlg_res, ctx->controller);
                                item.torrent_info = std::move(tinfo);
                                item.report = std::move(post_report);
                                item.start_immediately = dlg_res.start_immediately;
                                EnqueueConflictPrompt(*ctx, std::move(item));
                                InvalidateRect(hwnd, nullptr, FALSE);
                            } else {
                                TaskModel t = offer->draft_task;
                                t.task_type = TaskType::kTorrent;
                                t.url = offer->url;
                                t.file_name = tinfo.name.empty() ? offer->file_name : tinfo.name;
                                ApplyAddTorrentDialogResultToTask(t, tinfo, dlg_res, ctx->controller);
                                auto res = ctx->controller->AddTask(std::move(t), dlg_res.start_immediately, false);
                                if (res.ok()) {
                                    ctx->view->SelectTask(res.value->task_id);
                                    ctx->view->ScrollTaskIntoView(res.value->task_id, true);
                                }
                            }
                            }
                        }
                    } else {
                        ShowNewDownloadDialogWin32(
                            hwnd, *ctx->view, *ctx->controller, offer->url, offer->file_name, offer->save_dir,
                            static_cast<int64_t>(offer->file_size), "", offer->draft_task);
                    }
                } else {
                    auto report = offer->has_precomputed_conflict
                        ? offer->precomputed_conflict
                        : ctx->controller->InspectIncomingDownload(offer->draft_task, offer->speculative_tx_id);
                    if (report.kind == DownloadController::IncomingConflictKind::kActiveOrQueuedSameDownload &&
                        report.matched_task.has_value()) {
                        ctx->view->SelectTask(report.matched_task->task_id);
                        ctx->view->ScrollTaskIntoView(report.matched_task->task_id, true);
                    } else if (report.has_conflict() &&
                               ctx->controller->GetSettings().conflict_policy == ConflictPolicy::kPrompt) {
                        Win32WindowContext::PendingConflictItem item;
                        item.draft_task = offer->draft_task;
                        item.draft_task.file_name = report.resolved_file_name;
                        item.draft_task.save_dir = report.resolved_save_dir;
                        item.report = std::move(report);
                        item.start_immediately = true;
                        EnqueueConflictPrompt(*ctx, std::move(item));
                        InvalidateRect(hwnd, nullptr, FALSE);
                    } else {
                        int64_t initial_sz = static_cast<int64_t>(offer->file_size);
                        ShowNewDownloadDialogWin32(
                            hwnd,
                            *ctx->view,
                            *ctx->controller,
                            offer->url,
                            offer->file_name,
                            offer->save_dir,
                            initial_sz,
                            "",
                            offer->draft_task,
                            offer->speculative_tx_id);
                    }
                }
                if (ctx->ipc_server && !offer->task_id.empty()) {
                    ctx->ipc_server->ResolvePendingOffer(offer->task_id);
                }
            }
            return 0;
        }
    }
    handled = false;
    return 0;
}

LRESULT CALLBACK TorrentLoadingSkeletonProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE:
            SetTimer(hwnd, 3001, 45, nullptr);
            return 0;
        case WM_TIMER:
            if (wParam == 3001) {
                int phase = static_cast<int>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, static_cast<LONG_PTR>((phase + 1) % 24));
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            break;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT cr{};
            GetClientRect(hwnd, &cr);
            int w = cr.right - cr.left;
            int h = cr.bottom - cr.top;
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bm = CreateCompatibleBitmap(hdc, std::max(1, w), std::max(1, h));
            HGDIOBJ old_bm = SelectObject(mem, bm);

            const COLORREF bg = RGB(24, 24, 27);
            const int phase = static_cast<int>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            const int pulse = static_cast<int>(std::abs(12 - phase)); // 0..12
            const COLORREF skel = RGB(38 + pulse, 38 + pulse, 44 + pulse);
            const COLORREF skel_dim = RGB(32, 32, 36);
            const COLORREF border = RGB(52, 52, 58);

            HBRUSH hBg = CreateSolidBrush(bg);
            FillRect(mem, &cr, hBg);
            DeleteObject(hBg);

            auto fill_round = [&](int x, int y, int rw, int rh, COLORREF c) {
                HBRUSH b = CreateSolidBrush(c);
                HPEN p = CreatePen(PS_SOLID, 1, c);
                HGDIOBJ ob = SelectObject(mem, b);
                HGDIOBJ op = SelectObject(mem, p);
                RoundRect(mem, x, y, x + rw, y + rh, 6, 6);
                SelectObject(mem, ob);
                SelectObject(mem, op);
                DeleteObject(b);
                DeleteObject(p);
            };

            // Header bar / save-path skeleton
            SetBkMode(mem, TRANSPARENT);
            SetTextColor(mem, RGB(212, 212, 216));
            HFONT hFont = CreateFontW(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            HGDIOBJ old_f = SelectObject(mem, hFont);
            RECT title_rc{20, 16, w - 20, 38};
            DrawTextW(mem, L"Loading torrent metadata...", -1, &title_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(mem, old_f);
            DeleteObject(hFont);

            fill_round(20, 48, w - 130, 32, skel_dim);
            fill_round(w - 100, 48, 80, 32, skel);

            // File list skeleton panel
            HPEN bp = CreatePen(PS_SOLID, 1, border);
            HGDIOBJ obp = SelectObject(mem, bp);
            HGDIOBJ obn = SelectObject(mem, GetStockObject(NULL_BRUSH));
            RoundRect(mem, 20, 96, w - 20, h - 68, 8, 8);
            SelectObject(mem, obp);
            SelectObject(mem, obn);
            DeleteObject(bp);

            const int widths[] = {58, 72, 46, 65, 52, 78, 41, 60};
            for (int i = 0; i < 8; ++i) {
                int ry = 114 + i * 38;
                if (ry + 24 > h - 76) break;
                fill_round(36, ry + 3, 16, 16, skel_dim);
                int bar_w = std::max(80, ((w - 190) * widths[i % 8]) / 100);
                fill_round(64, ry + 4, bar_w, 14, skel);
                fill_round(w - 110, ry + 4, 68, 14, skel_dim);
            }

            // Bottom buttons skeleton
            fill_round(w - 204, h - 50, 86, 32, skel_dim);
            fill_round(w - 106, h - 50, 86, 32, skel);

            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old_bm);
            DeleteObject(bm);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            KillTimer(hwnd, 3001);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void CloseTorrentLoadingSkeleton(Win32WindowContext* ctx) {
    if (ctx && ctx->hTorrentLoadingDlg && IsWindow(ctx->hTorrentLoadingDlg)) {
        DestroyWindow(ctx->hTorrentLoadingDlg);
        ctx->hTorrentLoadingDlg = nullptr;
    }
}

void ShowTorrentLoadingSkeleton(HWND owner, Win32WindowContext* ctx) {
    if (!ctx) return;
    CloseTorrentLoadingSkeleton(ctx);
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.lpfnWndProc = TorrentLoadingSkeletonProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_WAIT);
        wc.lpszClassName = L"Radium_TorrentLoadingSkeletonClass";
        RegisterClassExW(&wc);
        registered = true;
    }
    const int dlg_w = 640;
    const int dlg_h = 490;
    RECT wr{};
    if (owner && IsWindow(owner)) GetWindowRect(owner, &wr);
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &wr, 0);
    int x = wr.left + ((wr.right - wr.left) - dlg_w) / 2;
    int y = wr.top + ((wr.bottom - wr.top) - dlg_h) / 2;
    ctx->hTorrentLoadingDlg = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        L"Radium_TorrentLoadingSkeletonClass",
        L"Add Torrent — Loading...",
        WS_POPUP | WS_CAPTION | WS_VISIBLE,
        x, y, dlg_w, dlg_h,
        owner, nullptr, hInst, nullptr);
    if (ctx->hTorrentLoadingDlg) {
        ShowWindow(ctx->hTorrentLoadingDlg, SW_SHOWNORMAL);
        UpdateWindow(ctx->hTorrentLoadingDlg);
    }
}

LRESULT HandleTorrentFetchCompleteMsg(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    (void)hwnd; (void)wParam; (void)lParam; (void)ctx;
    switch (msg) {
        case WM_RADIUM_TORRENT_FETCH_COMPLETE: {
            CloseTorrentLoadingSkeleton(ctx);
            auto payload = TakeOwnedPayload<TorrentFetchPayload>(lParam);
            if (!payload) return 0;

            auto remove_metainfo = [&]() {
                if (payload->metainfo_path.empty()) return;
                std::error_code ignored;
                std::filesystem::remove_all(std::filesystem::path(payload->metainfo_path).parent_path(), ignored);
            };
            auto remove_offer_task = [&]() {
                ctx->controller->CancelTask(payload->offer.task_id);
                ctx->controller->RemoveTask(payload->offer.task_id, false);
            };
            if (!payload->error_message.empty()) {
                remove_offer_task();
                std::wstring error = L"Could not retrieve the torrent file:\n" + Utf8ToW(payload->error_message);
                MessageBoxW(hwnd, error.c_str(), L"Torrent Download Error", MB_OK | MB_ICONERROR);
                return 0;
            }

            torrent::TorrentInfo tinfo;
            if (payload->has_parsed_info) {
                tinfo = std::move(payload->parsed_info);
            } else {
                auto parsed = torrent::TorrentParser::ParseTorrentFile(payload->metainfo_path);
                if (!parsed.ok()) {
                    remove_offer_task();
                    remove_metainfo();
                    std::wstring error = L"The downloaded file is not valid torrent metadata:\n" + Utf8ToW(parsed.error->message);
                    MessageBoxW(hwnd, error.c_str(), L"Invalid Torrent", MB_OK | MB_ICONERROR);
                    return 0;
                }
                tinfo = std::move(*parsed.value);
            }
            std::string target_dir = !payload->target_save_dir.empty()
                ? payload->target_save_dir
                : (payload->offer.save_dir.empty()
                    ? (ctx->controller->GetSettings().last_download_dir.empty()
                        ? ctx->controller->GetSettings().default_download_dir
                        : ctx->controller->GetSettings().last_download_dir)
                    : payload->offer.save_dir);
            auto tor_report = payload->has_precomputed_conflict
                ? std::move(payload->precomputed_conflict)
                : ctx->controller->InspectIncomingTorrent(tinfo, target_dir);
            if (tor_report.kind == DownloadController::IncomingConflictKind::kActiveOrQueuedSameDownload &&
                tor_report.matched_task.has_value()) {
                remove_offer_task();
                remove_metainfo();
                ctx->view->SelectTask(tor_report.matched_task->task_id);
                ctx->view->ScrollTaskIntoView(tor_report.matched_task->task_id, true);
                return 0;
            }
            if (tor_report.has_conflict() &&
                ctx->controller->GetSettings().conflict_policy == ConflictPolicy::kPrompt) {
                Win32WindowContext::PendingConflictItem item;
                item.draft_task = payload->offer.draft_task;
                item.draft_task.task_type = TaskType::kTorrent;
                item.draft_task.url = payload->metainfo_path;
                item.draft_task.file_name = tinfo.name.empty() ? payload->offer.file_name : tinfo.name;
                item.draft_task.save_dir = target_dir;
                item.draft_task.part_path = std::filesystem::path(payload->metainfo_path).parent_path().string();
                item.draft_task.headers.clear();
                item.draft_task.auth_headers.clear();
                item.torrent_info = std::move(tinfo);
                item.torrent_metainfo_path = payload->metainfo_path;
                item.report = std::move(tor_report);
                item.start_immediately = true;
                EnqueueConflictPrompt(*ctx, std::move(item));
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            bool start_torrent = true;
            std::string selected_category;
            AddTorrentDialogResult dlg_res;
            if (!ShowAddTorrentDialogWin32(hwnd, *ctx->view, *ctx->controller, tinfo,
                                          payload->metainfo_path, target_dir, start_torrent,
                                          &target_dir, &start_torrent, &selected_category, &dlg_res)) {
                remove_offer_task();
                remove_metainfo();
                return 0;
            }

            TaskModel task = payload->offer.draft_task;
            task.task_type = TaskType::kTorrent;
            task.url = payload->metainfo_path;
            task.file_name = tinfo.name.empty() ? payload->offer.file_name : tinfo.name;
            task.part_path = std::filesystem::path(payload->metainfo_path).parent_path().string();
            task.downloaded_bytes = 0;
            task.headers.clear();
            task.auth_headers.clear();
            ApplyAddTorrentDialogResultToTask(task, tinfo, dlg_res, ctx->controller);
            auto post_report = ctx->controller->InspectIncomingTorrent(tinfo, target_dir);
            if (post_report.has_conflict() &&
                ctx->controller->GetSettings().conflict_policy == ConflictPolicy::kPrompt) {
                Win32WindowContext::PendingConflictItem item;
                item.draft_task = std::move(task);
                item.torrent_info = std::move(tinfo);
                item.torrent_metainfo_path = payload->metainfo_path;
                item.report = std::move(post_report);
                item.start_immediately = start_torrent;
                EnqueueConflictPrompt(*ctx, std::move(item));
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            auto added = ctx->controller->AddTask(std::move(task), start_torrent, false);
            if (!added.ok()) {
                remove_metainfo();
                MessageBoxW(hwnd, Utf8ToW("Could not add torrent: " + added.error->message).c_str(),
                            L"Torrent Error", MB_OK | MB_ICONERROR);
                return 0;
            }
            ctx->view->SelectTask(added.value->task_id);
            ctx->view->ScrollTaskIntoView(added.value->task_id, true);
            return 0;
        }
    }
    handled = false;
    return 0;
}

LRESULT HandleTimerTrayPaintClipboardMsg(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    (void)hwnd; (void)wParam; (void)lParam; (void)ctx;
    switch (msg) {
        case WM_RADIUM_SELECT_TORRENT_METADATA: {
            auto* request = reinterpret_cast<TorrentMetadataSelectionRequest*>(lParam);
            if (request && request->info) {
                AddTorrentDialogResult dlg_res;
                request->accepted = ShowAddTorrentDialogWin32(
                    hwnd, *ctx->view, *ctx->controller, *request->info,
                    "", "", true, nullptr, nullptr, nullptr, &dlg_res);
                if (request->accepted && dlg_res.never_show_again && ctx->controller) {
                    auto s = ctx->controller->GetSettings();
                    if (!s.torrent_skip_add_dialog) {
                        s.torrent_skip_add_dialog = true;
                        ctx->controller->UpdateSettings(s);
                    }
                }
            }
            return 0;
        }
        case WM_TIMER: {
            if (wParam == 2002) {
                const double diff = ctx->smooth_scroll_target - ctx->smooth_scroll_pos;
                if (std::abs(diff) < 0.05) {
                    ctx->smooth_scroll_pos = ctx->smooth_scroll_target;
                    KillTimer(hwnd, 2002);
                    ctx->smooth_scroll_timer_active = false;
                } else {
                    ctx->smooth_scroll_pos += diff * 0.28;
                }
                const size_t next_off = static_cast<size_t>(std::max<long long>(0LL, std::llround(ctx->smooth_scroll_pos)));
                if (next_off != ctx->view->GetScrollOffset()) {
                    ctx->view->SetScrollOffset(next_off);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == IDT_UI_REFRESH) {
                const uint64_t meta_gen = ctx->controller ? ctx->controller->MetadataGeneration() : 0;
                const uint64_t prog_gen = ctx->controller ? ctx->controller->ProgressGeneration() : 0;
                const bool meta_changed = (meta_gen != ctx->last_timer_meta_gen);
                const bool prog_changed = (prog_gen != ctx->last_timer_prog_gen);
                const bool modal_or_spinner_active = !ctx->conflict_dialog_task_id.empty() ||
                    (ctx->view && ctx->view->IsUpdateCheckInProgress() && ctx->view->IsSettingsCenterOpen());

                if (!meta_changed && !prog_changed && !modal_or_spinner_active) {
                    return 0;
                }

                if (!ctx->conflict_dialog_task_id.empty()) {
                    RefreshConflictDialog(*ctx);
                }
                if (meta_changed) {
                    ctx->view->CheckAndAutoScrollNewOrStartedDownloads();
                }
                if (meta_changed || prog_changed) {
                    SyncTaskbarProgress(hwnd, ctx->pTaskbarList, *ctx->view, ctx);
                }

                ctx->last_timer_meta_gen = meta_gen;
                ctx->last_timer_prog_gen = prog_gen;

                if (IsIconic(hwnd) || !IsWindowVisible(hwnd)) {
                    return 0;
                }

                if (meta_changed || modal_or_spinner_active) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (prog_changed) {
                    auto geom = ctx->view->ComputeLayoutGeometry(ctx->view->GetScrollOffset());
                    RECT body_rc = ToWinRect(geom.table_body_rect);
                    InvalidateRect(hwnd, &body_rc, FALSE);
                    if (geom.details_panel_rect.height() > 0) {
                        RECT det_rc = ToWinRect(geom.details_panel_rect);
                        InvalidateRect(hwnd, &det_rc, FALSE);
                    }
                    if (geom.status_bar_rect.height() > 0) {
                        RECT sb_rc = ToWinRect(geom.status_bar_rect);
                        InvalidateRect(hwnd, &sb_rc, FALSE);
                    }
                }
            }
            return 0;
        }
        case WM_RADIUM_TRAYICON: {
            UINT tray_msg = LOWORD(lParam);
            if (tray_msg == WM_CONTEXTMENU || tray_msg == WM_RBUTTONUP) {
                POINT pt{};
                if (tray_msg == WM_CONTEXTMENU && (LOWORD(wParam) != 0 || HIWORD(wParam) != 0)) {
                    pt.x = GET_X_LPARAM(wParam);
                    pt.y = GET_Y_LPARAM(wParam);
                } else {
                    GetCursorPos(&pt);
                }
                HMENU hMenu = CreatePopupMenu();
                AppendMenuW(hMenu, MF_STRING, IDM_TRAY_SHOW, L"Show Radium");
                AppendMenuW(hMenu, MF_STRING, IDM_TRAY_HIDE, L"Hide to Tray");
                AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(hMenu, MF_STRING, IDM_TRAY_PAUSE_ALL, L"Pause All Downloads");
                AppendMenuW(hMenu, MF_STRING, IDM_TRAY_RESUME_ALL, L"Resume All Downloads");
                AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(hMenu, MF_STRING, IDM_TRAY_EXIT, L"Exit Radium");
                SetForegroundWindow(hwnd);
                int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                DestroyMenu(hMenu);
                if (cmd == IDM_TRAY_SHOW) {
                    ShowWindow(hwnd, SW_RESTORE);
                    ctx->view->SetWindowVisibility(true, false);
                } else if (cmd == IDM_TRAY_HIDE) {
                    ShowWindow(hwnd, SW_HIDE);
                    ctx->view->SetWindowVisibility(false, false);
                } else if (cmd == IDM_TRAY_PAUSE_ALL) ctx->controller->PauseAllTasks();
                else if (cmd == IDM_TRAY_RESUME_ALL) ctx->controller->ResumeAllTasks();
                else if (cmd == IDM_TRAY_EXIT) DestroyWindow(hwnd);
            } else if (tray_msg == WM_LBUTTONDBLCLK || tray_msg == NIN_SELECT || tray_msg == NIN_KEYSELECT) {
                ShowWindow(hwnd, SW_RESTORE);
                ctx->view->SetWindowVisibility(true, false);
                SetForegroundWindow(hwnd);
            }
            return 0;
        }
        case WM_PAINT: {
            SyncSearchEditVisibility(ctx);
            PaintMainWindow(hwnd, *ctx->view);
            return 0;
        }
        case WM_CLIPBOARDUPDATE: {
            if (ctx && ctx->controller &&
                (ctx->controller->GetSettings().monitor_clipboard ||
                 ctx->controller->GetSettings().clipboard_watch_relink)) {
                if (OpenClipboard(hwnd)) {
                    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
                    if (hData) {
                        const wchar_t* ptr = static_cast<const wchar_t*>(GlobalLock(hData));
                        if (ptr) {
                            int needed = WideCharToMultiByte(CP_UTF8, 0, ptr, -1, nullptr, 0, nullptr, nullptr);
                            std::string text;
                            if (needed > 1) {
                                text.resize(static_cast<size_t>(needed - 1));
                                WideCharToMultiByte(CP_UTF8, 0, ptr, -1, text.data(), needed - 1, nullptr, nullptr);
                            }
                            GlobalUnlock(hData);
                            while (!text.empty() && (text.back() == '\r' || text.back() == '\n' || text.back() == ' ')) text.pop_back();
                            if ((text.rfind("http://", 0) == 0 || text.rfind("https://", 0) == 0 ||
                                 text.rfind("ftp://", 0) == 0 || text.rfind("magnet:?", 0) == 0) &&
                                text != ctx->last_clipboard_url) {
                                ctx->last_clipboard_url = text;
                                auto waiting_match = ctx->controller->FindWaitingTaskForClipboardUrl(text);
                                if (waiting_match.has_value()) {
                                    auto wt = ctx->controller->GetTask(*waiting_match);
                                    if (wt.has_value()) {
                                        std::wstring prompt_w =
                                            L"Copied URL matches a download waiting for a refreshed address:\n\n" +
                                            Utf8ToW(wt->file_name) +
                                            L"\n\nRelink this waiting download with the copied URL?";
                                        if (MessageBoxW(hwnd, prompt_w.c_str(), L"Relink Expired Download", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                                            auto rr = ctx->controller->RefreshTaskUrl(*waiting_match, text);
                                            if (rr.ok()) {
                                                ctx->view->SetFeedbackMessage("Relinked waiting download from clipboard");
                                            }
                                        }
                                        CloseClipboard();
                                        return 0;
                                    }
                                }
                                if (ctx->controller->GetSettings().monitor_clipboard) {
                                    ShowNewDownloadDialogWin32(hwnd, *ctx->view, *ctx->controller, text);
                                }
                            }
                        }
                    }
                    CloseClipboard();
                }
            }
            return 0;
        }
        case WM_HOTKEY: {
            if (wParam == IDHOT_SHOW_RADIUM) {
                ShowWindow(hwnd, SW_RESTORE);
                SetForegroundWindow(hwnd);
            }
            return 0;
        }
    }
    handled = false;
    return 0;
}

LRESULT HandleTorrentAndTimerAppMessages(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    LRESULT res = 0;
    handled = true;
    res = HandleTorrentFetchCompleteMsg(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = true;
    res = HandleTimerTrayPaintClipboardMsg(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = false;
    return 0;
}

LRESULT HandleCustomAppMessages(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, Win32WindowContext* ctx, bool& handled) {
    LRESULT res = 0;
    handled = true;
    res = HandleDownloadConflictAppMessages(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = true;
    res = HandleNewDownloadAppMessages(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = true;
    res = HandleTorrentAndTimerAppMessages(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = false;
    return 0;
}

} // namespace

LRESULT CALLBACK RadiumWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<Win32WindowContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        ctx = static_cast<Win32WindowContext*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    if (!ctx || !ctx->view) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    bool handled = true;
    LRESULT res = 0;
    res = HandleLifecycleMessages(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = true;
    res = HandleCommandMessages(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = true;
    res = HandlePointerAndKeyboard(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = true;
    res = HandleDpiAndLayout(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = true;
    res = HandleAccessibility(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;
    handled = true;
    res = HandleCustomAppMessages(hwnd, msg, wParam, lParam, ctx, handled); if (handled) return res;

    if (g_msgTaskbarButtonCreated != 0 && msg == g_msgTaskbarButtonCreated) {
        // Explorer restarted or recreated taskbar buttons - re-acquire ITaskbarList3 and reset cached state
        if (ctx) {
            ctx->taskbar_info_initialized = false;
            ctx->last_taskbar_info = {};
            if (ctx->pTaskbarList) {
                ctx->pTaskbarList->Release();
                ctx->pTaskbarList = nullptr;
            }
            if (!ctx->com_initialized) {
                HRESULT hr_com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                ctx->com_initialized = SUCCEEDED(hr_com) || (hr_com == RPC_E_CHANGED_MODE);
            }
            ITaskbarList3* pTbl = nullptr;
            HRESULT hr_tbl = CoCreateInstance(
                CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                IID_ITaskbarList3, reinterpret_cast<void**>(&pTbl));
            if (SUCCEEDED(hr_tbl) && pTbl) {
                if (SUCCEEDED(pTbl->HrInit())) {
                    ctx->pTaskbarList = pTbl;
                } else {
                    pTbl->Release();
                }
            }
            if (ctx->pTaskbarList && ctx->view) {
                SyncTaskbarProgress(hwnd, ctx->pTaskbarList, *ctx->view, ctx);
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int DesktopView::RunWin32MessageLoop() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX icex{sizeof(INITCOMMONCONTROLSEX), ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_BAR_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icex);

    ULONG_PTR gdiplusToken = 0;
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr);

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    HICON hAppIcon = CreateRadiumAppIcon();
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = RadiumWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = hAppIcon ? hAppIcon : LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = hAppIcon;
    wc.lpszClassName = L"Radium_MainWindowClass";
    RegisterClassExW(&wc);

    ApplyWin32AppDarkModePreference(GetPalette().mode != ThemeMode::kLight);

    Win32WindowContext ctx{this, &m_controller, nullptr, nullptr, {}, false};
    ctx.ipc_server = m_ipc_server;
    RADIUM_LOG_INFO("UI", "Calling CreateWindowExW for Radium_MainWindowClass");
    HWND hwnd = CreateWindowExW(
        0,
        wc.lpszClassName,
        L"Radium Download Manager",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT,
        m_window_width, m_window_height,
        nullptr, nullptr, hInst, &ctx);
    if (!hwnd) {
        DWORD err = GetLastError();
        RADIUM_LOG_INFO("UI", "ERROR: CreateWindowExW failed with err=" + std::to_string(err));
        return 1;
    }
    RADIUM_LOG_INFO("UI", "CreateWindowExW succeeded: hwnd=" + std::to_string(reinterpret_cast<uintptr_t>(hwnd)));
    ctx.hwnd = hwnd;

    ctx.hThemeTooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
        WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        hwnd, nullptr, hInst, nullptr);
    if (ctx.hThemeTooltip) {
        TOOLINFOW tool{};
        tool.cbSize = sizeof(tool);
        tool.uFlags = TTF_SUBCLASS;
        tool.hwnd = hwnd;
        tool.uId = 1;
        tool.lpszText = const_cast<LPWSTR>(L"Switch between Light and Dark appearance");
        const auto geometry = ComputeLayoutGeometry(GetScrollOffset());
        tool.rect = ToWinRect(geometry.theme_button_rect);
        SendMessageW(ctx.hThemeTooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    }

    ApplyNativeWindowTheme(hwnd, GetPalette());

    ctx.nid.cbSize = sizeof(NOTIFYICONDATAW);
    ctx.nid.hWnd = hwnd;
    ctx.nid.uID = 1;
    ctx.nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    ctx.nid.uCallbackMessage = WM_RADIUM_TRAYICON;
    ctx.nid.hIcon = wc.hIcon;
    wcsncpy_s(ctx.nid.szTip, L"Radium Download Manager", _TRUNCATE);
    ctx.tray_added = (Shell_NotifyIconW(NIM_ADD, &ctx.nid) != FALSE);
    if (ctx.tray_added) {
        NOTIFYICONDATAW nid_ver{};
        nid_ver.cbSize = sizeof(NOTIFYICONDATAW);
        nid_ver.hWnd = hwnd;
        nid_ver.uID = 1;
        nid_ver.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid_ver);
    }

    SetWindowHwnd(hwnd);
    m_controller.SetTaskNotificationCallback([hwnd](const DownloadController::TaskNotification& notice) {
        if (!IsWindow(hwnd)) return;
        auto payload = std::make_unique<TaskNotificationPayload>();
        payload->task_id = notice.task_id;
        payload->success = notice.success;
        payload->title = notice.success ? L"Download complete" : L"Download failed";
        const std::string body = notice.file_name + (notice.success ? " finished downloading" : ": " + notice.message);
        payload->message = Utf8ToW(body);
        PostOwnedPayload(hwnd, WM_RADIUM_TASK_NOTIFICATION, std::move(payload));
    });
    m_controller.SetTorrentMetadataSelectionCallback(
        [hwnd](torrent::TorrentInfo& info) {
            TorrentMetadataSelectionRequest request{&info, false};
            if (!IsWindow(hwnd)) {
                return Result<void>::Err("ERR_TORRENT_SELECTION_UNAVAILABLE", "The torrent file-selection window is unavailable");
            }
            SendMessageW(hwnd, WM_RADIUM_SELECT_TORRENT_METADATA, 0, reinterpret_cast<LPARAM>(&request));
            return request.accepted
                ? Result<void>::Ok()
                : Result<void>::Err("ERR_TORRENT_SELECTION_CANCELED", "Torrent file selection canceled");
        });
    if (m_ipc_server) {
        m_ipc_server->SetSpeculativeDecisionCallback(
            [hwnd](const std::string& tx_id, const TaskModel& draft, const DownloadController::IncomingConflictReport& conflict) {
                auto offer = std::make_unique<OfferNotificationData>(draft);
                offer->speculative_tx_id = tx_id;
                offer->has_precomputed_conflict = true;
                offer->precomputed_conflict = conflict;
                PostOwnedPayload(hwnd, WM_RADIUM_SHOW_NEW_DOWNLOAD, std::move(offer));
            });
        m_ipc_server->SetOfferNotificationCallback(
            [hwnd, this](const TaskModel& task) {
                // Browser file offers are held as pending drafts until the UI resolves any
                // file conflict or confirms them; `.torrent` offers fetch metainfo first.
                auto offer = std::make_unique<OfferNotificationData>(task);
                PostOwnedPayload(hwnd, WM_RADIUM_SHOW_NEW_DOWNLOAD, std::move(offer));
            });
    }

    SetTimer(hwnd, IDT_UI_REFRESH, 200, nullptr);
    bool start_min = !m_start_visible;
    SetWindowVisibility(!start_min, start_min);
    ShowWindow(hwnd, start_min ? SW_HIDE : SW_SHOWNORMAL);
    if (!start_min) {
        SetForegroundWindow(hwnd);
        if (m_first_launch_onboarding_eligible) {
            PostMessageW(hwnd, WM_RADIUM_CHECK_FIRST_LAUNCH_ONBOARDING, 0, 0);
        }
    }
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    Gdiplus::GdiplusShutdown(gdiplusToken);
    return static_cast<int>(msg.wParam);
}
#else
namespace radium::ui {
#endif

int DesktopView::RunApplicationLoop(bool headless_exit_immediately) {
    SelectFirstRow();
#ifdef _WIN32
    if (!headless_exit_immediately) {
        return RunWin32MessageLoop();
    }
#endif
    if (headless_exit_immediately) {
        return 0;
    }
    return 0;
}

} // namespace radium::ui
