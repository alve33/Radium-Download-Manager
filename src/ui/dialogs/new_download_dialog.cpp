// SPDX-License-Identifier: Apache-2.0
#ifdef _WIN32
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

#include "ui/dialogs/new_download_dialog.hpp"
#include "ui/dialogs/add_torrent_dialog.hpp"
#include "ui/application/ui_task_runner.hpp"
#include "ui/application/win32_window_context.hpp"
#include "ui/controls/custom_controls.hpp"
#include "ui/rendering/icon_renderer.hpp"

namespace radium::ui {

struct QualityChoice {
    std::string id;
    std::string label;
    std::string resolution;
    int height{0};
    int64_t size{-1};
    bool size_estimated{false};
    std::string video_filter;
    std::string audio_filter{"best"};
    std::string video_url;
    std::string paired_audio_url;
    bool is_audio_only{false};
    std::string ext{"mp4"};
    int width{0};
    int itag{0};
};

struct NewDownloadDialogContext {
    DesktopView* view{nullptr};
    DownloadController* controller{nullptr};
    HWND hDlg{nullptr};
    HWND hUrlEdit{nullptr};
    HWND hFilenameEdit{nullptr};
    HWND hSaveDirEdit{nullptr};
    HWND hBrowseBtn{nullptr};
    HWND hQualityCombo{nullptr};
    HWND hFileSizeLabel{nullptr};
    HWND hSpaceLabel{nullptr};
    HWND hStartChk{nullptr};
    HWND hScheduleChk{nullptr};
    HWND hScheduleTimeEdit{nullptr};
    HWND hDownloadBtn{nullptr};
    HWND hCancelBtn{nullptr};
    win32::UniqueHFont hFontBody;
    win32::UniqueHFont hFontBold;
    win32::UniqueHFont hFontTitle;
    win32::UniqueHFont hFontSmall;
    win32::UniqueHBrush hBgBrush;
    win32::UniqueHBrush hEditBrush;
    std::string existing_task_id;
    std::string speculative_tx_id;
    std::optional<TaskModel> draft_task;
    std::string initial_filename;
    std::string initial_save_dir;
    int64_t initial_file_size{-1};
    bool probed_range_supported{false};
    bool probed_has_range_info{false};
    uint32_t dpi{96};
    bool submitted{false};
    bool is_submitting{false};
    std::vector<QualityChoice> quality_choices;
    bool has_manifest_qualities{false};
    std::string bound_url;

    uint64_t current_probe_id{0};
    std::shared_ptr<std::atomic<bool>> dlg_alive{std::make_shared<std::atomic<bool>>(true)};
    UiTaskRunner probe_runner{1};
};

void DrawRoundedBoxGdi(HDC hdc, const RECT& rc, int radius, ColorRgba bg, ColorRgba border, int border_w);

LRESULT CALLBACK NewDownloadDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<NewDownloadDialogContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        ctx = static_cast<NewDownloadDialogContext*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_TIMER: {
            if (wParam == 5020 && ctx && ctx->controller && !ctx->speculative_tx_id.empty()) {
                if (auto snap = ctx->controller->GetSpeculativeSnapshot(ctx->speculative_tx_id)) {
                    if (snap->total_bytes > 0 && ctx->hFileSizeLabel) {
                        std::string sz_str = DesktopView::FormatSizePretty(snap->total_bytes);
                        std::wstring txt = L"Download Size: " + Utf8ToW(sz_str);
                        SetWindowTextW(ctx->hFileSizeLabel, txt.c_str());
                    }
                    if (snap->range_supported) {
                        ctx->probed_has_range_info = true;
                        ctx->probed_range_supported = true;
                    }
                }
                return 0;
            }
            break;
        }
        case WM_RADIUM_PROBE_COMPLETE: {
            auto auto_cleanup = TakeOwnedPayload<ProbeResultPayload>(lParam);
            ProbeResultPayload* p = auto_cleanup.get();
            if (!p) return 0;
            if (ctx && ctx->dlg_alive && *(ctx->dlg_alive) && p->request_id == ctx->current_probe_id) {
                if (p->success && p->content_length > 0) {
                    ctx->initial_file_size = p->content_length;
                    ctx->probed_range_supported = p->range_supported;
                    ctx->probed_has_range_info = true;
                    std::string sz_str = DesktopView::FormatSizePretty(static_cast<uint64_t>(p->content_length));
                    std::wstring txt = L"Download Size: " + Utf8ToW(sz_str);
                    SetWindowTextW(ctx->hFileSizeLabel, txt.c_str());
                } else {
                    SetWindowTextW(ctx->hFileSizeLabel, L"Download Size: Unknown size");
                }
                if (!p->final_filename.empty()) {
                    wchar_t fn_buf[512]{};
                    GetWindowTextW(ctx->hFilenameEdit, fn_buf, 511);
                    std::string cur_fn = WToUtf8(fn_buf);
                    if (cur_fn.empty() || cur_fn == "download") {
                        SetWindowTextW(ctx->hFilenameEdit, Utf8ToW(p->final_filename).c_str());
                    }
                }
                if (ctx->existing_task_id.empty() &&
                    ctx->controller->GetSettings().conflict_policy == ConflictPolicy::kPrompt) {
                    wchar_t url_buf[2048]{}, fn_buf[512]{}, dir_buf[MAX_PATH]{};
                    GetWindowTextW(ctx->hUrlEdit, url_buf, 2047);
                    GetWindowTextW(ctx->hFilenameEdit, fn_buf, 511);
                    GetWindowTextW(ctx->hSaveDirEdit, dir_buf, MAX_PATH - 1);
                    TaskModel check_t = ctx->draft_task.value_or(TaskModel{});
                    check_t.url = WToUtf8(url_buf);
                    check_t.file_name = WToUtf8(fn_buf);
                    check_t.save_dir = WToUtf8(dir_buf);
                    auto report = ctx->controller->InspectIncomingDownload(check_t);
                    HWND owner = GetWindow(hwnd, GW_OWNER);
                    if (report.has_conflict() && owner && IsWindow(owner)) {
                        if (report.kind == DownloadController::IncomingConflictKind::kActiveOrQueuedSameDownload &&
                            report.matched_task.has_value()) {
                            ctx->view->SelectTask(report.matched_task->task_id);
                            ctx->view->ScrollTaskIntoView(report.matched_task->task_id, true);
                        } else {
                            auto item = std::make_unique<Win32WindowContext::PendingConflictItem>();
                            item->draft_task = std::move(check_t);
                            item->report = std::move(report);
                            item->start_immediately = true;
                            PostOwnedPayload(owner, WM_RADIUM_SHOW_CONFLICT, std::move(item));
                        }
                        ctx->submitted = true;
                        DestroyWindow(hwnd);
                        return 0;
                    }
                }
            }
            return 0;
        }
        case DM_GETDEFID: {
            return MAKELRESULT(5008, DC_HASDEFID);
        }
        case DM_SETDEFID: {
            return TRUE;
        }
        case WM_CREATE: {
            ctx->hDlg = hwnd;
            uint32_t dpi = ctx->dpi ? ctx->dpi : 96;
            ctx->hFontBody.reset(CreateFontW(
                -DesignSystem::ScaleForDpi(15, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));
            ctx->hFontBold.reset(CreateFontW(
                -DesignSystem::ScaleForDpi(15, dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));
            ctx->hFontTitle.reset(CreateFontW(
                -DesignSystem::ScaleForDpi(19, dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_SWISS, L"Segoe UI Variable Display"));
            ctx->hFontSmall.reset(CreateFontW(
                -DesignSystem::ScaleForDpi(12, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));
            const auto& palette = ctx->view->GetPalette();
            ctx->hBgBrush.reset(CreateSolidBrush(palette.app_background.ToWin32ColorRef()));
            ctx->hEditBrush.reset(CreateSolidBrush(palette.surface_elevated.ToWin32ColorRef()));

            HINSTANCE hInst = GetModuleHandleW(nullptr);

            int pad_x = DesignSystem::ScaleForDpi(24, dpi);
            int full_w = DesignSystem::ScaleForDpi(532, dpi);
            int edit_h = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kControlHeight, dpi);

            // URL Edit (Row 0: Label at 76, Control at 98)
            int y_url = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::ControlTop(0), dpi);
            ctx->hUrlEdit = CreateWindowExW(0, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                pad_x, y_url, full_w, edit_h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5001)), hInst, nullptr);
            SendMessageW(ctx->hUrlEdit, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            SendMessageW(ctx->hUrlEdit, EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(L"Paste or enter download URL (HTTP, HTTPS, FTP, or video link)..."));
            InstallModernEditControl(ctx->hUrlEdit, dpi, ctx->view->GetPalette());

            // Filename Edit (Row 1: Label at 136, Control at 158)
            int y_fn = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::ControlTop(1), dpi);
            ctx->hFilenameEdit = CreateWindowExW(0, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                pad_x, y_fn, full_w, edit_h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5002)), hInst, nullptr);
            SendMessageW(ctx->hFilenameEdit, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            SendMessageW(ctx->hFilenameEdit, EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(L"File name (leave blank to auto-detect from server)"));
            InstallModernEditControl(ctx->hFilenameEdit, dpi, ctx->view->GetPalette());

            // Save Dir Edit & Browse Button (Row 2: Label at 196, Control at 218)
            auto s = ctx->controller->GetSettings();
            const auto& preferred_dir = s.last_download_dir.empty() ? s.default_download_dir : s.last_download_dir;
            std::wstring def_dir = ctx->initial_save_dir.empty() ? Utf8ToW(preferred_dir) : Utf8ToW(ctx->initial_save_dir);
            int y_dir = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::ControlTop(2), dpi);
            int browse_w = DesignSystem::ScaleForDpi(100, dpi);
            int dir_w = full_w - browse_w - DesignSystem::ScaleForDpi(10, dpi);
            ctx->hSaveDirEdit = CreateWindowExW(0, L"EDIT", def_dir.c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                pad_x, y_dir, dir_w, edit_h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5003)), hInst, nullptr);
            SendMessageW(ctx->hSaveDirEdit, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            InstallModernEditControl(ctx->hSaveDirEdit, dpi, ctx->view->GetPalette());

            ctx->hBrowseBtn = CreateWindowExW(0, L"BUTTON", L"Browse...",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON | BS_OWNERDRAW,
                pad_x + dir_w + DesignSystem::ScaleForDpi(10, dpi), y_dir, browse_w, edit_h,
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5004)), hInst, nullptr);

            // Quality / Format Combobox (Row 3: Label at 256, Control at 278)
            int y_q = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::ControlTop(3), dpi);
            int q_w = DesignSystem::ScaleForDpi(280, dpi);
            ctx->hQualityCombo = CreateWindowExW(0, L"COMBOBOX", L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                pad_x, y_q, q_w, DesignSystem::ScaleForDpi(180, dpi), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5005)), hInst, nullptr);
            SendMessageW(ctx->hQualityCombo, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            InstallModernComboBox(ctx->hQualityCombo, dpi, ctx->view->GetPalette(), ctx->view->GetPalette().app_background);
            bool is_video_stream = false;
            std::optional<TaskModel> existing_task;
            if (!ctx->existing_task_id.empty()) {
                auto t = ctx->controller->GetTask(ctx->existing_task_id);
                if (t.has_value()) {
                    existing_task = t;
                    if (ctx->initial_file_size <= 0 && t->total_bytes > 0) {
                        ctx->initial_file_size = static_cast<int64_t>(t->total_bytes);
                    }
                    if (t->task_type == TaskType::kStreamHls || t->task_type == TaskType::kStreamDash ||
                        t->category == "Video" || PathSanitizer::IsWebpageWatchUrl(t->url)) {
                        is_video_stream = true;
                    }
                }
            } else if (ctx->draft_task.has_value()) {
                existing_task = ctx->draft_task;
                if (ctx->initial_file_size <= 0 && ctx->draft_task->total_bytes > 0) {
                    ctx->initial_file_size = static_cast<int64_t>(ctx->draft_task->total_bytes);
                }
                if (ctx->draft_task->task_type == TaskType::kStreamHls || ctx->draft_task->task_type == TaskType::kStreamDash ||
                    ctx->draft_task->category == "Video" || PathSanitizer::IsWebpageWatchUrl(ctx->draft_task->url)) {
                    is_video_stream = true;
                }
            }

            ctx->quality_choices.clear();
            ctx->has_manifest_qualities = false;
            if (existing_task.has_value() && !existing_task->stream_options.cached_manifest_body.empty() &&
                (existing_task->stream_options.cached_manifest_body.front() == '{' || existing_task->stream_options.cached_manifest_body.front() == '[')) {
                try {
                    auto root = radium::json::Parse(existing_task->stream_options.cached_manifest_body);
                    if (root.is_object() && root["qualities"].is_array()) {
                        for (const auto& q : root["qualities"].as_array()) {
                            QualityChoice qc;
                            qc.id = q["id"].as_string();
                            qc.label = q["label"].as_string();
                            qc.resolution = q["resolution"].as_string();
                            qc.height = static_cast<int>(q["height"].as_int64(0));
                            qc.width = static_cast<int>(q["width"].as_int64(0));
                            qc.itag = static_cast<int>(q["itag"].as_int64(0));
                            qc.size = q["size"].as_int64(-1);
                            qc.size_estimated = q["sizeEstimated"].as_bool(false);
                            qc.video_filter = q["videoFilter"].as_string(qc.id);
                            qc.audio_filter = "best";
                            qc.video_url = q["videoUrl"].as_string();
                            qc.paired_audio_url = q["pairedAudioUrl"].as_string();
                            qc.is_audio_only = q["isAudioOnly"].as_bool(false);
                            qc.ext = q["ext"].as_string(qc.is_audio_only ? "m4a" : "mp4");
                            if (qc.label.empty()) {
                                qc.label = !qc.resolution.empty() ? qc.resolution : qc.id;
                            }
                            ctx->quality_choices.push_back(std::move(qc));
                        }
                        if (!ctx->quality_choices.empty()) {
                            ctx->has_manifest_qualities = true;
                        }
                    }
                } catch (const std::exception&) {}
            }

            if (ctx->quality_choices.empty()) {
                if (is_video_stream) {
                    ctx->quality_choices.push_back({"best", "Best Available Quality (Auto)", "Auto", 0, ctx->initial_file_size, true, "best", "best", "", "", false, "mp4"});
                    ctx->quality_choices.push_back({"1080p", "1080p Full HD", "1080p", 1080, -1, false, "1080p", "best", "", "", false, "mp4"});
                    ctx->quality_choices.push_back({"720p", "720p HD", "720p", 720, -1, false, "720p", "best", "", "", false, "mp4"});
                    ctx->quality_choices.push_back({"480p", "480p SD", "480p", 480, -1, false, "480p", "best", "", "", false, "mp4"});
                    ctx->quality_choices.push_back({"360p", "360p Standard", "360p", 360, -1, false, "360p", "best", "", "", false, "mp4"});
                    ctx->quality_choices.push_back({"144p", "144p Compact", "144p", 144, -1, false, "144p", "best", "", "", false, "mp4"});
                    ctx->quality_choices.push_back({"worst", "Worst / Smallest Size", "Worst", 0, -1, false, "worst", "worst", "", "", false, "mp4"});
                    ctx->quality_choices.push_back({"audio", "Audio Only (M4A)", "Audio", 0, -1, false, "audio", "best", "", "", true, "m4a"});
                    ctx->quality_choices.push_back({"subtitles", "Subtitles Only (SRT / VTT)", "Subtitles", 0, -1, false, "subtitles", "none", "", "", false, "srt"});
                } else {
                    ctx->quality_choices.push_back({"original", "Original / Direct File (Server Default)", "", 0, ctx->initial_file_size, false, "best", "best", "", "", false, ""});
                }
            }

            int sel_idx = 0;
            std::string initial_vfilter = existing_task.has_value() ? existing_task->stream_options.video_filter : "best";
            std::string low_init = ToLowerStr(initial_vfilter);
            int target_itag = 0;
            if (existing_task.has_value() && !existing_task->stream_options.cached_manifest_body.empty() &&
                (existing_task->stream_options.cached_manifest_body.front() == '{' || existing_task->stream_options.cached_manifest_body.front() == '[')) {
                try {
                    auto mroot = radium::json::Parse(existing_task->stream_options.cached_manifest_body);
                    if (mroot.is_object()) {
                        if (mroot["selectedItag"].as_int64(0) > 0) target_itag = static_cast<int>(mroot["selectedItag"].as_int64(0));
                        else if (mroot["itag"].as_int64(0) > 0) target_itag = static_cast<int>(mroot["itag"].as_int64(0));
                        if (low_init.empty() && mroot["resolution"].is_string()) {
                            low_init = ToLowerStr(mroot["resolution"].as_string());
                        }
                    }
                } catch (const std::exception&) {}
            }

            bool matched_explicit = false;
            for (size_t i = 0; i < ctx->quality_choices.size(); ++i) {
                const auto& qc = ctx->quality_choices[i];
                std::wstring disp = Utf8ToW(qc.label);
                if (qc.size > 0) {
                    std::string sz_str = DesktopView::FormatSizePretty(static_cast<uint64_t>(qc.size));
                    disp += qc.size_estimated ? (L" (~" + Utf8ToW(sz_str) + L" est.)") : (L" (" + Utf8ToW(sz_str) + L")");
                }
                SendMessageW(ctx->hQualityCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(disp.c_str()));
                if (!matched_explicit) {
                    if (target_itag > 0 && qc.itag == target_itag) {
                        sel_idx = static_cast<int>(i);
                        matched_explicit = true;
                    } else if (!low_init.empty() && low_init != "best" && low_init != "auto") {
                        std::string low_id = ToLowerStr(qc.id);
                        std::string low_res = ToLowerStr(qc.resolution);
                        std::string low_vf = ToLowerStr(qc.video_filter);
                        if (low_id == low_init || low_res == low_init || low_vf == low_init ||
                            (!low_id.empty() && low_init.find(low_id) != std::string::npos) ||
                            (!low_init.empty() && low_id.find(low_init) != std::string::npos)) {
                            sel_idx = static_cast<int>(i);
                            matched_explicit = true;
                        }
                    }
                }
            }
            if (!matched_explicit && !ctx->quality_choices.empty()) {
                sel_idx = 0;
                for (size_t i = 0; i < ctx->quality_choices.size(); ++i) {
                    if (!ctx->quality_choices[i].is_audio_only) {
                        sel_idx = static_cast<int>(i);
                        break;
                    }
                }
            }
            SendMessageW(ctx->hQualityCombo, CB_SETCURSEL, sel_idx, 0);

            // File Size Label
            std::wstring sz_text = L"Size: Unknown";
            if (sel_idx < static_cast<int>(ctx->quality_choices.size()) && ctx->quality_choices[sel_idx].size > 0) {
                const auto& qc = ctx->quality_choices[sel_idx];
                std::string sz_str = DesktopView::FormatSizePretty(static_cast<uint64_t>(qc.size));
                sz_text = std::wstring(L"Size: ") + (qc.size_estimated ? L"~" : L"") + Utf8ToW(sz_str) + (qc.size_estimated ? L" (estimated)" : L"");
            } else if (ctx->initial_file_size > 0) {
                sz_text = L"Size: " + Utf8ToW(DesktopView::FormatSizePretty(static_cast<uint64_t>(ctx->initial_file_size)));
            }
            int sz_x = pad_x + q_w + DesignSystem::ScaleForDpi(16, dpi);
            int sz_w = full_w - q_w - DesignSystem::ScaleForDpi(16, dpi);
            ctx->hFileSizeLabel = CreateWindowExW(0, L"STATIC", sz_text.c_str(),
                WS_CHILD | WS_VISIBLE,
                sz_x, y_q + DesignSystem::ScaleForDpi(2, dpi), sz_w, DesignSystem::ScaleForDpi(22, dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5012)), hInst, nullptr);
            SendMessageW(ctx->hFileSizeLabel, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);

            // Disk Space Label
            std::string space_text = "Disk space: Checking...";
            auto space_res = PathSanitizer::CheckAvailableDiskSpace(s.default_download_dir, 1024);
            if (space_res.ok() && space_res.value.has_value()) {
                space_text = "Free space: " + DesktopView::FormatSizePretty(*space_res.value) + " available on destination drive";
            }
            int y_space = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kSpaceLabelTop, dpi);
            ctx->hSpaceLabel = CreateWindowExW(0, L"STATIC", Utf8ToW(space_text).c_str(),
                WS_CHILD | WS_VISIBLE,
                pad_x, y_space, full_w, DesignSystem::ScaleForDpi(20, dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5006)), hInst, nullptr);
            SendMessageW(ctx->hSpaceLabel, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontSmall.get()), TRUE);

            // Start Immediately Checkbox
            int y_start = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kStartChkTop, dpi);
            int start_w = DesignSystem::ScaleForDpi(206, dpi);
            ctx->hStartChk = CreateWindowExW(0, L"BUTTON", L"Start download immediately",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                pad_x, y_start, start_w, DesignSystem::ScaleForDpi(24, dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5007)), hInst, nullptr);
            SendMessageW(ctx->hStartChk, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            SendMessageW(ctx->hStartChk, BM_SETCHECK, s.auto_start_downloads ? BST_CHECKED : BST_UNCHECKED, 0);
            InstallModernCheckBox(ctx->hStartChk, dpi, ctx->view->GetPalette(), ctx->view->GetPalette().app_background);

            // Schedule Checkbox & Time Edit
            int y_sched = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kScheduleChkTop, dpi);
            int sched_w = DesignSystem::ScaleForDpi(130, dpi);
            int sched_x = pad_x + start_w + DesignSystem::ScaleForDpi(8, dpi);
            ctx->hScheduleChk = CreateWindowExW(0, L"BUTTON", L"Schedule at",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                sched_x, y_sched, sched_w, DesignSystem::ScaleForDpi(24, dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5010)), hInst, nullptr);
            SendMessageW(ctx->hScheduleChk, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            InstallModernCheckBox(ctx->hScheduleChk, dpi, ctx->view->GetPalette(), ctx->view->GetPalette().app_background);

            ctx->hScheduleTimeEdit = CreateWindowExW(0, L"EDIT", L"23:00",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | WS_DISABLED,
                sched_x + sched_w + DesignSystem::ScaleForDpi(8, dpi), y_sched,
                DesignSystem::ScaleForDpi(72, dpi), DesignSystem::ScaleForDpi(24, dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5011)), hInst, nullptr);
            SendMessageW(ctx->hScheduleTimeEdit, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            InstallModernEditControl(ctx->hScheduleTimeEdit, dpi, ctx->view->GetPalette());

            // Download & Cancel Action Buttons
            int y_btn = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kButtonsTop, dpi);
            int btn_action_h = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kButtonHeight, dpi);
            int cancel_w = DesignSystem::ScaleForDpi(100, dpi);
            int dl_btn_w = DesignSystem::ScaleForDpi(124, dpi);
            int cancel_x = pad_x + full_w - cancel_w;
            int dl_x = cancel_x - dl_btn_w - DesignSystem::ScaleForDpi(10, dpi);

            ctx->hDownloadBtn = CreateWindowExW(0, L"BUTTON", L"Download",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON | BS_OWNERDRAW,
                dl_x, y_btn, dl_btn_w, btn_action_h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5008)), hInst, nullptr);

            ctx->hCancelBtn = CreateWindowExW(0, L"BUTTON", L"Cancel",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON | BS_OWNERDRAW,
                cancel_x, y_btn, cancel_w, btn_action_h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(5009)), hInst, nullptr);

            return 0;
        }
        case WM_SIZE: {
            if (!ctx || !ctx->hUrlEdit) break;
            RECT rc{};
            GetClientRect(hwnd, &rc);
            int client_w = rc.right - rc.left;
            uint32_t dpi = ctx->dpi ? ctx->dpi : 96;
            int pad_x = DesignSystem::ScaleForDpi(24, dpi);
            int full_w = client_w - pad_x * 2;
            if (full_w < DesignSystem::ScaleForDpi(300, dpi)) full_w = DesignSystem::ScaleForDpi(300, dpi);
            int edit_h = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kControlHeight, dpi);

            // Row 0: URL Edit
            int y_url = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::ControlTop(0), dpi);
            SetWindowPos(ctx->hUrlEdit, nullptr, pad_x, y_url, full_w, edit_h, SWP_NOZORDER | SWP_NOACTIVATE);

            // Row 1: Filename Edit
            int y_fn = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::ControlTop(1), dpi);
            SetWindowPos(ctx->hFilenameEdit, nullptr, pad_x, y_fn, full_w, edit_h, SWP_NOZORDER | SWP_NOACTIVATE);

            // Row 2: Save Location & Browse
            int y_dir = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::ControlTop(2), dpi);
            int browse_w = DesignSystem::ScaleForDpi(100, dpi);
            int dir_w = full_w - browse_w - DesignSystem::ScaleForDpi(10, dpi);
            SetWindowPos(ctx->hSaveDirEdit, nullptr, pad_x, y_dir, dir_w, edit_h, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(ctx->hBrowseBtn, nullptr, pad_x + dir_w + DesignSystem::ScaleForDpi(10, dpi), y_dir, browse_w, edit_h, SWP_NOZORDER | SWP_NOACTIVATE);

            // Row 3: Quality Combo & Size Label
            int y_q = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::ControlTop(3), dpi);
            int q_w = DesignSystem::ScaleForDpi(280, dpi);
            if (q_w > full_w - DesignSystem::ScaleForDpi(160, dpi)) q_w = full_w - DesignSystem::ScaleForDpi(160, dpi);
            SetWindowPos(ctx->hQualityCombo, nullptr, pad_x, y_q, q_w, DesignSystem::ScaleForDpi(180, dpi), SWP_NOZORDER | SWP_NOACTIVATE);
            int sz_x = pad_x + q_w + DesignSystem::ScaleForDpi(16, dpi);
            int sz_w = full_w - q_w - DesignSystem::ScaleForDpi(16, dpi);
            SetWindowPos(ctx->hFileSizeLabel, nullptr, sz_x, y_q + DesignSystem::ScaleForDpi(2, dpi), sz_w, DesignSystem::ScaleForDpi(22, dpi), SWP_NOZORDER | SWP_NOACTIVATE);

            // Row 4: Space Label
            int y_space = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kSpaceLabelTop, dpi);
            SetWindowPos(ctx->hSpaceLabel, nullptr, pad_x, y_space, full_w, DesignSystem::ScaleForDpi(20, dpi), SWP_NOZORDER | SWP_NOACTIVATE);

            // Row 5: Start & Schedule Checkboxes
            int y_start = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kStartChkTop, dpi);
            int start_w = DesignSystem::ScaleForDpi(206, dpi);
            SetWindowPos(ctx->hStartChk, nullptr, pad_x, y_start, start_w, DesignSystem::ScaleForDpi(24, dpi), SWP_NOZORDER | SWP_NOACTIVATE);

            int y_sched = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kScheduleChkTop, dpi);
            int sched_w = DesignSystem::ScaleForDpi(130, dpi);
            int sched_x = pad_x + start_w + DesignSystem::ScaleForDpi(8, dpi);
            SetWindowPos(ctx->hScheduleChk, nullptr, sched_x, y_sched, sched_w, DesignSystem::ScaleForDpi(24, dpi), SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(ctx->hScheduleTimeEdit, nullptr, sched_x + sched_w + DesignSystem::ScaleForDpi(8, dpi), y_sched, DesignSystem::ScaleForDpi(72, dpi), DesignSystem::ScaleForDpi(24, dpi), SWP_NOZORDER | SWP_NOACTIVATE);

            // Row 6: Buttons aligned to bottom right
            int y_btn = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kButtonsTop, dpi);
            int btn_action_h = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kButtonHeight, dpi);
            int cancel_w = DesignSystem::ScaleForDpi(100, dpi);
            int dl_btn_w = DesignSystem::ScaleForDpi(124, dpi);
            int cancel_x = pad_x + full_w - cancel_w;
            int dl_x = cancel_x - dl_btn_w - DesignSystem::ScaleForDpi(10, dpi);
            SetWindowPos(ctx->hCancelBtn, nullptr, cancel_x, y_btn, cancel_w, btn_action_h, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(ctx->hDownloadBtn, nullptr, dl_x, y_btn, dl_btn_w, btn_action_h, SWP_NOZORDER | SWP_NOACTIVATE);

            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
            if (!dis) return FALSE;
            HDC hdcBtn = dis->hDC;
            RECT rcBtn = dis->rcItem;
            bool is_selected = (dis->itemState & ODS_SELECTED) != 0;
            bool is_focused = (dis->itemState & ODS_FOCUS) != 0;
            uint32_t btn_dpi = ctx->dpi ? ctx->dpi : 96;
            FillRect(hdcBtn, &rcBtn, ctx->hBgBrush.get());

            if (dis->CtlID == 5008) { // Download button (Coral accent #FF4757)
                int btn_r = DesignSystem::ScaleForDpi(8, btn_dpi);
                const auto& accent = ctx->view->GetPalette().accent_primary;
                ColorRgba bg_col = is_selected ? accent.Interpolate(ColorRgba{0, 0, 0, 255}, 0.15f) : (is_focused ? accent.Interpolate(ColorRgba{255, 255, 255, 255}, 0.12f) : accent);
                ColorRgba border_col = is_focused ? accent.Interpolate(ColorRgba{255, 255, 255, 255}, 0.32f) : bg_col;
                DrawRoundedBoxGdi(hdcBtn, rcBtn, btn_r, bg_col, border_col, is_focused ? 1 : 0);
                SelectObject(hdcBtn, ctx->hFontBold.get());
                SetTextColor(hdcBtn, RGB(255, 255, 255));
                SetBkMode(hdcBtn, TRANSPARENT);
                DrawTextW(hdcBtn, L"Download", -1, &rcBtn, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                return TRUE;
            } else if (dis->CtlID == 5009) { // Cancel button (Glass elevated)
                int btn_r = DesignSystem::ScaleForDpi(8, btn_dpi);
                const auto& pal = ctx->view->GetPalette();
                ColorRgba bg_col = is_selected ? pal.surface_pressed : pal.surface_primary;
                ColorRgba border_col = is_focused ? pal.border_focus : pal.border_subtle;
                DrawRoundedBoxGdi(hdcBtn, rcBtn, btn_r, bg_col, border_col, 1);
                SelectObject(hdcBtn, ctx->hFontBody.get());
                SetTextColor(hdcBtn, pal.text_primary.ToWin32ColorRef());
                SetBkMode(hdcBtn, TRANSPARENT);
                DrawTextW(hdcBtn, L"Cancel", -1, &rcBtn, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                return TRUE;
            } else if (dis->CtlID == 5004) { // Browse button (Glass secondary)
                int btn_r = DesignSystem::ScaleForDpi(6, btn_dpi);
                const auto& pal = ctx->view->GetPalette();
                ColorRgba bg_col = is_selected ? pal.surface_pressed : pal.surface_primary;
                ColorRgba border_col = is_focused ? pal.border_focus : pal.border_subtle;
                DrawRoundedBoxGdi(hdcBtn, rcBtn, btn_r, bg_col, border_col, 1);
                SelectObject(hdcBtn, ctx->hFontBody.get());
                SetTextColor(hdcBtn, pal.text_primary.ToWin32ColorRef());
                SetBkMode(hdcBtn, TRANSPARENT);
                DrawTextW(hdcBtn, L"Browse...", -1, &rcBtn, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                return TRUE;
            }
            break;
        }
        case WM_CTLCOLOREDIT: {
            HDC hdcEdit = reinterpret_cast<HDC>(wParam);
            const auto& palette = ctx->view->GetPalette();
            SetTextColor(hdcEdit, palette.text_primary.ToWin32ColorRef());
            SetBkColor(hdcEdit, palette.surface_elevated.ToWin32ColorRef());
            return reinterpret_cast<LRESULT>(ctx->hEditBrush.get());
        }
        case WM_CTLCOLORLISTBOX: {
            HDC hdcList = reinterpret_cast<HDC>(wParam);
            const auto& palette = ctx->view->GetPalette();
            SetBkMode(hdcList, OPAQUE);
            SetBkColor(hdcList, palette.surface_primary.ToWin32ColorRef());
            SetTextColor(hdcList, palette.text_primary.ToWin32ColorRef());
            return reinterpret_cast<LRESULT>(ctx->hBgBrush.get());
        }
        case WM_CTLCOLORSTATIC: {
            HDC hdcStatic = reinterpret_cast<HDC>(wParam);
            HWND hCtl = reinterpret_cast<HWND>(lParam);
            if (hCtl == ctx->hQualityCombo) {
                SetBkMode(hdcStatic, OPAQUE);
                const auto& palette = ctx->view->GetPalette();
                SetBkColor(hdcStatic, palette.surface_elevated.ToWin32ColorRef());
                SetTextColor(hdcStatic, palette.text_primary.ToWin32ColorRef());
                return reinterpret_cast<LRESULT>(ctx->hEditBrush.get());
            } else if (hCtl == ctx->hSpaceLabel) {
                SetTextColor(hdcStatic, ctx->view->GetPalette().text_muted.ToWin32ColorRef());
            } else if (hCtl == ctx->hFileSizeLabel) {
                SetTextColor(hdcStatic, ctx->view->GetPalette().text_secondary.ToWin32ColorRef());
            } else {
                SetTextColor(hdcStatic, ctx->view->GetPalette().text_secondary.ToWin32ColorRef());
            }
            SetBkColor(hdcStatic, ctx->view->GetPalette().app_background.ToWin32ColorRef());
            return reinterpret_cast<LRESULT>(ctx->hBgBrush.get());
        }
        case WM_CTLCOLORBTN: {
            return reinterpret_cast<LRESULT>(ctx->hBgBrush.get());
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, ctx->hBgBrush.get());

            uint32_t dpi = ctx->dpi ? ctx->dpi : 96;
            const auto& pal = ctx->view->GetPalette();

            int pad_x = DesignSystem::ScaleForDpi(24, dpi);

            // Refined Header: Title & Subtitle
            SelectObject(hdc, ctx->hFontTitle.get());
            SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
            SetBkMode(hdc, TRANSPARENT);
            TextOutW(hdc, pad_x, DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kHeaderTitleTop, dpi), L"New Download", 12);

            SelectObject(hdc, ctx->hFontSmall.get());
            SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
            TextOutW(hdc, pad_x, DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kHeaderSubtitleTop, dpi),
                     L"Configure download source, file name and destination folder", 59);

            // Clean 1px hairline divider
            ColorRgba hairline = (pal.mode == ThemeMode::kLight)
                ? pal.border_subtle : ColorRgba{0xFF, 0xFF, 0xFF, 18};
            RECT div_rc{
                pad_x,
                DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kDividerTop, dpi),
                rc.right - pad_x,
                DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kDividerTop + 1, dpi)
            };
            FillRectSolid(hdc, div_rc, hairline);

            // Field labels: separate non-overlapping rows above each control
            SelectObject(hdc, ctx->hFontBold.get());
            SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
            TextOutW(hdc, pad_x, DesignSystem::ScaleForDpi(NewDownloadDialogLayout::LabelTop(0), dpi), L"Download URL", 12);
            TextOutW(hdc, pad_x, DesignSystem::ScaleForDpi(NewDownloadDialogLayout::LabelTop(1), dpi), L"File Name", 9);
            TextOutW(hdc, pad_x, DesignSystem::ScaleForDpi(NewDownloadDialogLayout::LabelTop(2), dpi), L"Save Location", 13);
            TextOutW(hdc, pad_x, DesignSystem::ScaleForDpi(NewDownloadDialogLayout::LabelTop(3), dpi), L"Quality / Format", 16);

            // Dedicated bottom footer bar with 1px top hairline
            int footer_top = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kButtonsTop - 10, dpi);
            if (footer_top < rc.bottom) {
                ColorRgba footer_bg = (pal.mode == ThemeMode::kLight)
                    ? pal.surface_primary : ColorRgba{0x14, 0x14, 0x17, 255};
                RECT footer_rc{0, footer_top, rc.right, rc.bottom};
                FillRectSolid(hdc, footer_rc, footer_bg);
                RECT footer_line{0, footer_top, rc.right, footer_top + 1};
                FillRectSolid(hdc, footer_line, hairline);
            }

            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);

            if (id == 5001 && code == EN_CHANGE) {
                wchar_t url_buf[1024]{};
                GetWindowTextW(ctx->hUrlEdit, url_buf, 1023);
                std::string u = WToUtf8(url_buf);
                while (!u.empty() && (u.front() == ' ' || u.front() == '\t')) u.erase(0, 1);
                while (!u.empty() && (u.back() == ' ' || u.back() == '\t')) u.pop_back();

                wchar_t fn_buf[512]{};
                GetWindowTextW(ctx->hFilenameEdit, fn_buf, 511);
                std::string cur_fn = WToUtf8(fn_buf);

                if (cur_fn.empty() || cur_fn == "youtube_video.mp4" || cur_fn == "download") {
                    if (u.find("youtube.com") != std::string::npos || u.find("youtu.be") != std::string::npos) {
                        SetWindowTextW(ctx->hFilenameEdit, L"youtube_video.mp4");
                    } else if (!u.empty()) {
                        auto derived = PathSanitizer::ExtractFromUrl(u);
                        if (!derived.empty()) {
                            SetWindowTextW(ctx->hFilenameEdit, Utf8ToW(derived).c_str());
                        }
                    }
                }

                bool is_stream_url = (u.find("youtube.com") != std::string::npos ||
                                      u.find("youtu.be") != std::string::npos ||
                                      u.find(".m3u8") != std::string::npos ||
                                      u.find(".mpd") != std::string::npos);

                // If URL hasn't changed from what was initially populated and we already have manifest qualities or probed size, don't re-probe
                bool url_unchanged = (!ctx->bound_url.empty() && ctx->bound_url == u);
                if (!url_unchanged) {
                    ctx->bound_url = u;
                }

                int count = static_cast<int>(SendMessageW(ctx->hQualityCombo, CB_GETCOUNT, 0, 0));
                bool has_stream_items = (count > 1);
                if (is_stream_url && !has_stream_items && !ctx->has_manifest_qualities) {
                    SendMessageW(ctx->hQualityCombo, CB_RESETCONTENT, 0, 0);
                    ctx->quality_choices.clear();
                    ctx->quality_choices.push_back({"best", "Best Available Quality (Auto)", "Auto", 0, -1, true, "best", "best", "", "", false});
                    ctx->quality_choices.push_back({"1080p", "1080p Full HD", "1080p", 1080, -1, false, "1080p", "best", "", "", false});
                    ctx->quality_choices.push_back({"720p", "720p HD", "720p", 720, -1, false, "720p", "best", "", "", false});
                    ctx->quality_choices.push_back({"480p", "480p SD", "480p", 480, -1, false, "480p", "best", "", "", false});
                    ctx->quality_choices.push_back({"360p", "360p Standard", "360p", 360, -1, false, "360p", "best", "", "", false});
                    ctx->quality_choices.push_back({"144p", "144p Compact", "144p", 144, -1, false, "144p", "best", "", "", false});
                    ctx->quality_choices.push_back({"audio", "Audio Only (M4A)", "Audio", 0, -1, false, "audio", "best", "", "", true});
                    for (const auto& qc : ctx->quality_choices) {
                        SendMessageW(ctx->hQualityCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(Utf8ToW(qc.label).c_str()));
                    }
                    SendMessageW(ctx->hQualityCombo, CB_SETCURSEL, 0, 0);
                } else if (!is_stream_url && has_stream_items && !ctx->has_manifest_qualities) {
                    SendMessageW(ctx->hQualityCombo, CB_RESETCONTENT, 0, 0);
                    ctx->quality_choices.clear();
                    ctx->quality_choices.push_back({"original", "Original / Direct File (Server Default)", "", 0, -1, false, "best", "best", "", "", false, ""});
                    SendMessageW(ctx->hQualityCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Original / Direct File (Server Default)"));
                    SendMessageW(ctx->hQualityCombo, CB_SETCURSEL, 0, 0);
                }

                // If this is a stream URL or we already have manifest qualities, display the quality size or initial size directly without an HTTP file probe
                if (is_stream_url || ctx->has_manifest_qualities) {
                    int cur = static_cast<int>(SendMessageW(ctx->hQualityCombo, CB_GETCURSEL, 0, 0));
                    if (cur >= 0 && static_cast<size_t>(cur) < ctx->quality_choices.size() && ctx->quality_choices[static_cast<size_t>(cur)].size > 0) {
                        const auto& qc = ctx->quality_choices[static_cast<size_t>(cur)];
                        std::string sz_str = DesktopView::FormatSizePretty(static_cast<uint64_t>(qc.size));
                        std::wstring txt = std::wstring(L"Size: ") + (qc.size_estimated ? L"~" : L"") + Utf8ToW(sz_str) + (qc.size_estimated ? L" (estimated)" : L"");
                        SetWindowTextW(ctx->hFileSizeLabel, txt.c_str());
                    } else if (ctx->initial_file_size > 0) {
                        std::wstring s_sz = L"Size: " + Utf8ToW(DesktopView::FormatSizePretty(static_cast<uint64_t>(ctx->initial_file_size)));
                        SetWindowTextW(ctx->hFileSizeLabel, s_sz.c_str());
                    } else {
                        SetWindowTextW(ctx->hFileSizeLabel, L"Size: Unknown");
                    }
                    return 0;
                }

                // If URL was unchanged and we already have a known initial file size (e.g. from intercepted offer or existing task), don't wipe it
                if (url_unchanged && ctx->initial_file_size > 0) {
                    std::wstring s_sz = L"Download Size: " + Utf8ToW(DesktopView::FormatSizePretty(static_cast<uint64_t>(ctx->initial_file_size)));
                    SetWindowTextW(ctx->hFileSizeLabel, s_sz.c_str());
                    return 0;
                }

                // Check size probing for local torrent or remote HTTP/HTTPS resource
                std::error_code tor_ec;
                if (u.rfind(".torrent") != std::string::npos && std::filesystem::exists(u, tor_ec)) {
                    auto parsed = torrent::TorrentParser::ParseTorrentFile(u);
                    if (parsed.ok()) {
                        uint64_t sel_b = parsed.value->selected_bytes();
                        uint64_t tot_b = parsed.value->total_length;
                        std::string sz_str = DesktopView::FormatSizePretty(sel_b > 0 ? sel_b : tot_b);
                        std::wstring txt = L"Download Size: " + Utf8ToW(sz_str);
                        SetWindowTextW(ctx->hFileSizeLabel, txt.c_str());
                    } else {
                        SetWindowTextW(ctx->hFileSizeLabel, L"Download Size: Unknown size");
                    }
                } else if (u.rfind("blob:", 0) == 0 && ctx->initial_file_size > 0) {
                    std::wstring s_sz = L"Download Size: " + Utf8ToW(DesktopView::FormatSizePretty(static_cast<uint64_t>(ctx->initial_file_size)));
                    SetWindowTextW(ctx->hFileSizeLabel, s_sz.c_str());
                } else if (!ctx->speculative_tx_id.empty() && url_unchanged) {
                    if (auto snap = ctx->controller->GetSpeculativeSnapshot(ctx->speculative_tx_id); snap && snap->total_bytes > 0) {
                        std::wstring s_sz = L"Download Size: " + Utf8ToW(DesktopView::FormatSizePretty(snap->total_bytes));
                        SetWindowTextW(ctx->hFileSizeLabel, s_sz.c_str());
                    } else if (ctx->initial_file_size > 0) {
                        std::wstring s_sz = L"Download Size: " + Utf8ToW(DesktopView::FormatSizePretty(static_cast<uint64_t>(ctx->initial_file_size)));
                        SetWindowTextW(ctx->hFileSizeLabel, s_sz.c_str());
                    } else {
                        SetWindowTextW(ctx->hFileSizeLabel, L"Download Size: Receiving metadata…");
                    }
                } else if (u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0) {
                    SetWindowTextW(ctx->hFileSizeLabel, L"Download Size: Checking size…");
                    uint64_t req_id = ++ctx->current_probe_id;
                    auto alive_flag = ctx->dlg_alive;
                    HWND target_hwnd = hwnd;
                    ctx->probe_runner.Post([target_hwnd, alive_flag, req_id, u]() {
                        if (!alive_flag || !alive_flag->load(std::memory_order_acquire) || !IsWindow(target_hwnd)) {
                            return;
                        }
                        auto payload = std::make_unique<ProbeResultPayload>();
                        payload->request_id = req_id;
                        auto probe_res = radium::brisk::HttpClient::ProbeResource(u, {}, {}, {}, false, 5000);
                        if (!alive_flag || !alive_flag->load(std::memory_order_acquire) || !IsWindow(target_hwnd)) {
                            return;
                        }
                        if (probe_res.ok()) {
                            payload->success = true;
                            payload->content_length = probe_res.value->has_content_length ? static_cast<int64_t>(probe_res.value->content_length) : -1;
                            payload->range_supported = (probe_res.value->status_code == 206 && probe_res.value->is_partial_content) ||
                                                       (probe_res.value->accept_ranges_bytes || (!probe_res.value->accept_ranges_none && probe_res.value->status_code == 206));
                            std::string fn = PathSanitizer::ExtractFromContentDisposition(probe_res.value->content_disposition);
                            if (fn.empty()) {
                                fn = PathSanitizer::ExtractFromUrl(probe_res.value->final_url.empty() ? u : probe_res.value->final_url);
                            }
                            payload->final_filename = PathSanitizer::SanitizeFileName(fn);
                        } else {
                            payload->success = false;
                            payload->content_length = -1;
                        }
                        PostOwnedPayload(target_hwnd, WM_RADIUM_PROBE_COMPLETE, std::move(payload));
                    });
                } else if (u.empty()) {
                    SetWindowTextW(ctx->hFileSizeLabel, L"Download Size: Unknown size");
                }
                return 0;
            }

            if (id == 5005 && code == CBN_SELCHANGE) {
                int cur = static_cast<int>(SendMessageW(ctx->hQualityCombo, CB_GETCURSEL, 0, 0));
                if (cur >= 0 && static_cast<size_t>(cur) < ctx->quality_choices.size()) {
                    const auto& qc = ctx->quality_choices[static_cast<size_t>(cur)];
                    if (qc.size > 0) {
                        std::string sz_str = DesktopView::FormatSizePretty(static_cast<uint64_t>(qc.size));
                        std::wstring txt = std::wstring(L"Size: ") + (qc.size_estimated ? L"~" : L"") + Utf8ToW(sz_str) + (qc.size_estimated ? L" (estimated)" : L"");
                        SetWindowTextW(ctx->hFileSizeLabel, txt.c_str());
                    } else {
                        SetWindowTextW(ctx->hFileSizeLabel, L"Size: Unknown");
                    }

                    if (!ctx->speculative_tx_id.empty() && ctx->existing_task_id.empty() && ctx->draft_task.has_value()) {
                        std::string new_vf = qc.video_filter.empty() ? (!qc.id.empty() ? qc.id : "best") : qc.video_filter;
                        std::string new_af = qc.audio_filter.empty() ? "best" : qc.audio_filter;
                        std::string cur_vf = ctx->draft_task->stream_options.video_filter;
                        if (new_vf != cur_vf || qc.itag > 0) {
                            ctx->controller->CancelSpeculativeTransaction(ctx->speculative_tx_id);
                            TaskModel next_draft = *ctx->draft_task;
                            next_draft.task_id.clear();
                            next_draft.part_path.clear();
                            next_draft.downloaded_bytes = 0;
                            next_draft.stream_percent = 0.0;
                            next_draft.completed_segments = 0;
                            next_draft.total_segments = 0;
                            next_draft.stream_options.video_filter = new_vf;
                            next_draft.stream_options.audio_filter = new_af;
                            if (!qc.ext.empty()) {
                                next_draft.stream_options.output_format = qc.ext;
                            }
                            if (!qc.resolution.empty() && qc.resolution != "Auto" && qc.resolution != "Original") {
                                wchar_t fn_buf[512]{};
                                GetWindowTextW(ctx->hFilenameEdit, fn_buf, 511);
                                std::string base_fn = WToUtf8(fn_buf);
                                if (!base_fn.empty()) {
                                    static const std::regex kResTagRe(R"(\s*\[\s*\d{3,4}p[_\w]*\s*\])", std::regex::icase);
                                    base_fn = std::regex_replace(base_fn, kResTagRe, "");
                                    auto dot_pos = base_fn.rfind('.');
                                    std::string stem = (dot_pos != std::string::npos) ? base_fn.substr(0, dot_pos) : base_fn;
                                    std::string ext = !qc.ext.empty() ? qc.ext : ((dot_pos != std::string::npos) ? base_fn.substr(dot_pos + 1) : "mp4");
                                    next_draft.file_name = stem + " [" + qc.resolution + "]." + ext;
                                    SetWindowTextW(ctx->hFilenameEdit, Utf8ToW(next_draft.file_name).c_str());
                                }
                            }
                            if (!qc.video_url.empty() || qc.itag > 0) {
                                try {
                                    radium::json::Value mroot = (!next_draft.stream_options.cached_manifest_body.empty() &&
                                                                 next_draft.stream_options.cached_manifest_body.front() == '{')
                                        ? radium::json::Parse(next_draft.stream_options.cached_manifest_body)
                                        : radium::json::Value(radium::json::Object{});
                                    if (mroot.is_object()) {
                                        if (!qc.video_url.empty()) mroot["videoUrl"] = qc.video_url;
                                        if (!qc.paired_audio_url.empty()) mroot["audioUrl"] = qc.paired_audio_url;
                                        else if (!qc.video_url.empty()) mroot["audioUrl"] = "";
                                        if (qc.itag > 0) mroot["selectedItag"] = static_cast<int64_t>(qc.itag);
                                        if (!qc.resolution.empty()) mroot["resolution"] = qc.resolution;
                                        next_draft.stream_options.cached_manifest_body = mroot.dump();
                                    }
                                } catch (const std::exception&) {}
                            }
                            auto new_res = ctx->controller->BeginSpeculativeOffer(next_draft, nullptr);
                            if (new_res.ok()) {
                                ctx->speculative_tx_id = *new_res.value;
                                next_draft.task_id = ctx->speculative_tx_id;
                                ctx->draft_task = std::move(next_draft);
                            } else {
                                ctx->speculative_tx_id.clear();
                            }
                        }
                    }
                }
                return 0;
            }

            // Live destination disk space checking on edit change or blur
            if (id == 5003 && (code == EN_CHANGE || code == EN_KILLFOCUS)) {
                wchar_t dir_buf[MAX_PATH]{};
                GetWindowTextW(ctx->hSaveDirEdit, dir_buf, MAX_PATH - 1);
                std::string chosen_dir = WToUtf8(dir_buf);
                if (!chosen_dir.empty()) {
                    auto space_res = PathSanitizer::CheckAvailableDiskSpace(chosen_dir, 1024);
                    if (space_res.ok() && space_res.value.has_value()) {
                        std::string space_text = "Free space: " + DesktopView::FormatSizePretty(*space_res.value) + " available on destination drive";
                        SetWindowTextW(ctx->hSpaceLabel, Utf8ToW(space_text).c_str());
                    } else {
                        SetWindowTextW(ctx->hSpaceLabel, L"Disk space: Checking...");
                    }
                }
                return 0;
            }

            if (id == 5004 && code == BN_CLICKED) { // Browse
                wchar_t dir_buf[MAX_PATH]{};
                GetWindowTextW(ctx->hSaveDirEdit, dir_buf, MAX_PATH - 1);
                std::string chosen_dir = WToUtf8(dir_buf);
                if (SelectFolderWithDialogWin32(hwnd, chosen_dir)) {
                    SetWindowTextW(ctx->hSaveDirEdit, Utf8ToW(chosen_dir).c_str());
                    auto space_res = PathSanitizer::CheckAvailableDiskSpace(chosen_dir, 1024);
                    if (space_res.ok() && space_res.value.has_value()) {
                        std::string space_text = "Free space: " + DesktopView::FormatSizePretty(*space_res.value) + " available on destination drive";
                        SetWindowTextW(ctx->hSpaceLabel, Utf8ToW(space_text).c_str());
                    }
                }
                return 0;
            }

            if (id == 5007 && code == BN_CLICKED) { // Start immediately toggled
                bool start_chk = (SendMessageW(ctx->hStartChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                if (start_chk) {
                    SendMessageW(ctx->hScheduleChk, BM_SETCHECK, BST_UNCHECKED, 0);
                    EnableWindow(ctx->hScheduleTimeEdit, FALSE);
                }
                return 0;
            }

            if (id == 5010 && code == BN_CLICKED) { // Schedule toggled
                bool sched = (SendMessageW(ctx->hScheduleChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                EnableWindow(ctx->hScheduleTimeEdit, sched ? TRUE : FALSE);
                if (sched) {
                    SendMessageW(ctx->hStartChk, BM_SETCHECK, BST_UNCHECKED, 0);
                }
                return 0;
            }

            if ((id == 5008 || id == IDOK) && (code == BN_CLICKED || code == 0 || code == 1)) { // Download
                if (ctx->is_submitting) {
                    return 0;
                }
                ctx->is_submitting = true;

                wchar_t url_buf[2048]{};
                GetWindowTextW(ctx->hUrlEdit, url_buf, 2047);
                std::string u = WToUtf8(url_buf);
                while (!u.empty() && (u.front() == ' ' || u.front() == '\t')) u.erase(0, 1);
                while (!u.empty() && (u.back() == ' ' || u.back() == '\t')) u.pop_back();

                if (u.empty()) {
                    ctx->is_submitting = false;
                    MessageBoxW(hwnd, L"Please enter a valid download URL.", L"Missing URL", MB_OK | MB_ICONWARNING);
                    SetFocus(ctx->hUrlEdit);
                    return 0;
                }

                // If entered URL is a local .torrent file, close New Download dialog and open dedicated Add Torrent dialog
                std::error_code tor_ec;
                if (u.rfind(".torrent") != std::string::npos && std::filesystem::exists(u, tor_ec)) {
                    auto parsed = torrent::TorrentParser::ParseTorrentFile(u);
                    if (parsed.ok()) {
                        auto tinfo = std::move(*parsed.value);
                        HWND parent_wnd = GetWindow(hwnd, GW_OWNER);
                        if (!parent_wnd) parent_wnd = hwnd;
                        const auto settings = ctx->controller->GetSettings();
                        std::string target_save = settings.last_download_dir.empty()
                            ? settings.default_download_dir : settings.last_download_dir;
                        bool start_torrent = true;
                        DestroyWindow(hwnd);
                        AddTorrentDialogResult dlg_res;
                        if (ShowAddTorrentDialogWin32(parent_wnd, *ctx->view, *ctx->controller, tinfo, u, target_save,
                                                      start_torrent, &target_save, &start_torrent, nullptr, &dlg_res)) {
                            TaskModel t;
                            t.task_type = TaskType::kTorrent;
                            t.url = u;
                            t.file_name = tinfo.name.empty() ? std::filesystem::path(u).filename().string() : tinfo.name;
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
                            auto res = ctx->controller->AddTask(std::move(t), start_torrent, false);
                            if (res.ok()) {
                                if (dlg_res.remember_save_path) {
                                    ctx->controller->RememberDownloadDirectory(target_save);
                                }
                                ctx->view->SelectTask(res.value->task_id);
                                ctx->view->ScrollTaskIntoView(res.value->task_id, true);
                            }
                        }
                        return 0;
                    }
                }

                wchar_t fn_buf[512]{};
                GetWindowTextW(ctx->hFilenameEdit, fn_buf, 511);
                std::string fn = WToUtf8(fn_buf);

                wchar_t dir_buf[MAX_PATH]{};
                GetWindowTextW(ctx->hSaveDirEdit, dir_buf, MAX_PATH - 1);
                std::string sd = WToUtf8(dir_buf);
                if (sd.empty()) {
                    const auto settings = ctx->controller->GetSettings();
                    sd = settings.last_download_dir.empty() ? settings.default_download_dir : settings.last_download_dir;
                }

                int cur_sel = static_cast<int>(SendMessageW(ctx->hQualityCombo, CB_GETCURSEL, 0, 0));
                std::string vfilter = "best";
                std::string afilter = "best";
                int64_t chosen_sz = -1;
                if (cur_sel >= 0 && static_cast<size_t>(cur_sel) < ctx->quality_choices.size()) {
                    const auto& qc = ctx->quality_choices[static_cast<size_t>(cur_sel)];
                    vfilter = qc.video_filter.empty() ? (!qc.id.empty() ? qc.id : "best") : qc.video_filter;
                    afilter = qc.audio_filter.empty() ? "best" : qc.audio_filter;
                    chosen_sz = qc.size;
                } else if (cur_sel >= 0) {
                    wchar_t sel_buf[128]{};
                    SendMessageW(ctx->hQualityCombo, CB_GETLBTEXT, cur_sel, reinterpret_cast<LPARAM>(sel_buf));
                    std::wstring wsel(sel_buf);
                    vfilter = (wsel.find(L"Audio Only") != std::wstring::npos) ? "audio" : "best";
                }

                bool start_now = (SendMessageW(ctx->hStartChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                bool sched = (SendMessageW(ctx->hScheduleChk, BM_GETCHECK, 0, 0) == BST_CHECKED);

                AddDownloadDialogInput in;
                in.url = u;
                in.custom_filename = fn;
                in.save_dir = sd;
                in.max_connections = ctx->controller->GetSettings().default_connections_per_task;
                in.start_immediately = start_now;
                in.scheduled = sched;
                if (sched) {
                    wchar_t tbuf[64]{};
                    GetWindowTextW(ctx->hScheduleTimeEdit, tbuf, 63);
                    in.schedule_time_local = WToUtf8(tbuf);
                }
                in.video_filter = vfilter;
                in.audio_filter = afilter;
                if (chosen_sz > 0) {
                    in.total_bytes = static_cast<uint64_t>(chosen_sz);
                } else if (ctx->initial_file_size > 0) {
                    in.total_bytes = static_cast<uint64_t>(ctx->initial_file_size);
                }
                in.range_supported = ctx->probed_range_supported;
                in.range_probed = ctx->probed_has_range_info;
                bool is_yt = (u.find("youtube.com") != std::string::npos || u.find("youtu.be") != std::string::npos);
                if (is_yt || u.find(".m3u8") != std::string::npos || u.find(".mpd") != std::string::npos) {
                    in.is_stream = true;
                }

                // Compute the actual candidate/final filename
                std::string final_fn = fn;
                bool is_video_stream_cand = (in.is_stream || is_yt);
                if (cur_sel >= 0 && static_cast<size_t>(cur_sel) < ctx->quality_choices.size()) {
                    const auto& qc = ctx->quality_choices[static_cast<size_t>(cur_sel)];
                    if (is_video_stream_cand && !qc.resolution.empty() && qc.resolution != "Auto" && qc.resolution != "Original") {
                        static const std::regex kResTagRe(R"(\s*\[\s*\d{3,4}p[_\w]*\s*\])", std::regex::icase);
                        std::string base_fn = std::regex_replace(final_fn, kResTagRe, "");
                        auto dot_pos = base_fn.rfind('.');
                        std::string stem = (dot_pos != std::string::npos) ? base_fn.substr(0, dot_pos) : base_fn;
                        std::string ext = (dot_pos != std::string::npos) ? base_fn.substr(dot_pos + 1) : "mp4";
                        if (!qc.is_audio_only && !qc.ext.empty()) ext = qc.ext;
                        final_fn = stem + " [" + qc.resolution + "]." + ext;
                    }
                }
                if (final_fn.empty()) {
                    final_fn = is_yt ? "youtube_video.mp4" : PathSanitizer::ExtractFromUrl(u);
                }

                auto conflict_pol = ctx->controller->GetSettings().conflict_policy;

                TaskModel candidate = ctx->draft_task.value_or(TaskModel{});
                if (!ctx->existing_task_id.empty()) {
                    if (auto existing_opt = ctx->controller->GetTask(ctx->existing_task_id)) {
                        candidate = *existing_opt;
                    }
                }
                candidate.url = u;
                candidate.file_name = final_fn;
                candidate.save_dir = sd;
                candidate.user_edited_filename = true;
                candidate.max_connections = ctx->controller->GetSettings().default_connections_per_task;
                candidate.scheduled = sched;
                if (sched) {
                    wchar_t tbuf[64]{};
                    GetWindowTextW(ctx->hScheduleTimeEdit, tbuf, 63);
                    candidate.schedule_time_local = WToUtf8(tbuf);
                }
                if (in.is_stream) {
                    if (candidate.task_type == TaskType::kHttpFile) {
                        candidate.task_type = (u.find(".mpd") != std::string::npos) ? TaskType::kStreamDash : TaskType::kStreamHls;
                    }
                    candidate.category = "Video";
                    candidate.stream_options.video_filter = vfilter;
                    candidate.stream_options.audio_filter = afilter;
                }
                if (chosen_sz > 0) candidate.total_bytes = static_cast<uint64_t>(chosen_sz);
                else if (ctx->initial_file_size > 0 && candidate.total_bytes == 0) candidate.total_bytes = static_cast<uint64_t>(ctx->initial_file_size);
                if (ctx->probed_has_range_info) candidate.range_supported = ctx->probed_range_supported;

                auto report = ctx->controller->InspectIncomingDownload(
                    candidate,
                    !ctx->existing_task_id.empty() ? ctx->existing_task_id : ctx->speculative_tx_id);
                if (report.kind == DownloadController::IncomingConflictKind::kActiveOrQueuedSameDownload && report.matched_task.has_value()) {
                    if (!ctx->speculative_tx_id.empty()) {
                        ctx->controller->CancelSpeculativeTransaction(ctx->speculative_tx_id);
                    }
                    ctx->view->SelectTask(report.matched_task->task_id);
                    ctx->view->ScrollTaskIntoView(report.matched_task->task_id, true);
                    ctx->submitted = true;
                    DestroyWindow(hwnd);
                    return 0;
                }
                if (report.has_conflict() && conflict_pol == ConflictPolicy::kPrompt) {
                    if (!ctx->speculative_tx_id.empty()) {
                        ctx->controller->CancelSpeculativeTransaction(ctx->speculative_tx_id);
                    }
                    HWND owner = GetWindow(hwnd, GW_OWNER);
                    if (owner && IsWindow(owner)) {
                        auto item = std::make_unique<Win32WindowContext::PendingConflictItem>();
                        item->draft_task = std::move(candidate);
                        item->report = std::move(report);
                        item->start_immediately = start_now;
                        item->is_from_new_download_dialog = true;
                        item->is_existing_controller_task = !ctx->existing_task_id.empty();
                        PostOwnedPayload(owner, WM_RADIUM_SHOW_CONFLICT, std::move(item));
                    }
                    ctx->submitted = true;
                    DestroyWindow(hwnd);
                    return 0;
                }

                RADIUM_LOG_INFO("UI", "NEW_DOWNLOAD_SUBMIT_ATTEMPT: url=" + u + " filename=" + fn + " quality=" + vfilter);

                if (!ctx->speculative_tx_id.empty() && ctx->existing_task_id.empty()) {
                    auto acc_res = ctx->controller->AcceptSpeculativeTransaction(
                        ctx->speculative_tx_id,
                        final_fn,
                        sd,
                        start_now,
                        sched,
                        in.schedule_time_local,
                        conflict_pol);
                    if (acc_res.ok()) {
                        ctx->controller->RememberDownloadDirectory(sd);
                        ctx->view->SelectTask(acc_res.value->task_id);
                        ctx->view->ScrollTaskIntoView(acc_res.value->task_id, true);
                        ctx->submitted = true;
                        DestroyWindow(hwnd);
                        return 0;
                    }
                }

                if (ctx->draft_task.has_value() && ctx->existing_task_id.empty()) {
                    if (candidate.url.rfind("blob:", 0) == 0 && !candidate.part_path.empty()) {
                        std::filesystem::path staged = PathSanitizer::Utf8ToPath(candidate.part_path);
                        candidate.part_path.clear();
                        auto ingest_res = ctx->controller->IngestCompletedTask(std::move(candidate), staged);
                        if (!ingest_res.ok()) {
                            ctx->is_submitting = false;
                            MessageBoxW(hwnd, Utf8ToW("Could not save download:\n" + ingest_res.error->message).c_str(),
                                        L"Error Adding Download", MB_OK | MB_ICONERROR);
                            return 0;
                        }
                        ctx->view->SelectTask(ingest_res.value->task_id);
                        ctx->view->ScrollTaskIntoView(ingest_res.value->task_id, true);
                    } else {
                        auto add_res = ctx->controller->AddTask(std::move(candidate), start_now, false);
                        if (!add_res.ok()) {
                            ctx->is_submitting = false;
                            MessageBoxW(hwnd, Utf8ToW("Could not add download:\n" + add_res.error->message).c_str(),
                                        L"Error Adding Download", MB_OK | MB_ICONERROR);
                            return 0;
                        }
                        ctx->controller->RememberDownloadDirectory(sd);
                        ctx->view->SelectTask(add_res.value->task_id);
                        ctx->view->ScrollTaskIntoView(add_res.value->task_id, true);
                    }
                    ctx->submitted = true;
                    DestroyWindow(hwnd);
                    return 0;
                }

                bool destination_conflict = false;
                if (conflict_pol == ConflictPolicy::kPrompt || conflict_pol == ConflictPolicy::kFailIfExists) {
                    auto destination = PathSanitizer::ResolveSafeOutputPath(sd, final_fn, ConflictPolicy::kPrompt);
                    destination_conflict = !destination.ok() && destination.error->code == "ERR_FILE_EXISTS";
                    if (destination_conflict) in.start_immediately = false;
                }

                if (!ctx->existing_task_id.empty()) {
                    auto t_opt = ctx->controller->GetTask(ctx->existing_task_id);
                    if (t_opt.has_value()) {
                        auto t = *t_opt;
                        bool is_video_stream = (t.task_type == TaskType::kStreamHls || t.task_type == TaskType::kStreamDash || t.category == "Video" || is_yt);
                        std::string old_fn = t.file_name;
                        std::string old_sd = t.save_dir;
                        if (!final_fn.empty()) t.file_name = final_fn;
                        else if (!fn.empty()) t.file_name = fn;
                        if (!sd.empty()) t.save_dir = sd;
                        t.scheduled = sched;
                        if (sched) {
                            wchar_t tbuf[64]{};
                            GetWindowTextW(ctx->hScheduleTimeEdit, tbuf, 63);
                            t.schedule_time_local = WToUtf8(tbuf);
                        }
                        t.stream_options.video_filter = vfilter;
                        t.stream_options.audio_filter = afilter;
                        if (chosen_sz > 0) {
                            t.total_bytes = static_cast<uint64_t>(chosen_sz);
                        } else if (ctx->initial_file_size > 0) {
                            t.total_bytes = static_cast<uint64_t>(ctx->initial_file_size);
                        }
                        if (ctx->probed_has_range_info) {
                            t.range_supported = ctx->probed_range_supported;
                        }

                        if (cur_sel >= 0 && static_cast<size_t>(cur_sel) < ctx->quality_choices.size()) {
                            const auto& qc = ctx->quality_choices[static_cast<size_t>(cur_sel)];
                            if (qc.is_audio_only) {
                                t.stream_options.output_format = "m4a";
                                t.category = "Audio";
                            } else if (!qc.ext.empty() && is_video_stream) {
                                t.stream_options.output_format = qc.ext;
                            }
                            // Clean up file name if it has an outdated resolution tag (e.g. [360p])
                            // ONLY applies to video streams with a resolution tag! Never to direct files or "Original"!
                            if (is_video_stream && !qc.resolution.empty() && qc.resolution != "Auto" && qc.resolution != "Original") {
                                static const std::regex kResTagRe(R"(\s*\[\s*\d{3,4}p[_\w]*\s*\])", std::regex::icase);
                                std::string base_fn = std::regex_replace(t.file_name, kResTagRe, "");
                                auto dot_pos = base_fn.rfind('.');
                                std::string stem = (dot_pos != std::string::npos) ? base_fn.substr(0, dot_pos) : base_fn;
                                std::string ext = (dot_pos != std::string::npos) ? base_fn.substr(dot_pos + 1) : t.stream_options.output_format;
                                if (!qc.is_audio_only && !qc.ext.empty()) ext = qc.ext;
                                t.file_name = stem + " [" + qc.resolution + "]." + ext;
                            }
                            if (!t.stream_options.cached_manifest_body.empty() &&
                                (t.stream_options.cached_manifest_body.front() == '{' || t.stream_options.cached_manifest_body.front() == '[')) {
                                try {
                                    auto jroot = radium::json::Parse(t.stream_options.cached_manifest_body);
                                    if (jroot.is_object()) {
                                        if (!qc.video_url.empty()) jroot["videoUrl"] = qc.video_url;
                                        if (!qc.paired_audio_url.empty()) jroot["audioUrl"] = qc.paired_audio_url;
                                        jroot["requiresCipherExtraction"] = qc.video_url.empty();
                                        jroot["requiresAudioMux"] = !qc.paired_audio_url.empty();
                                        if (!qc.resolution.empty()) jroot["resolution"] = qc.resolution;
                                        if (!qc.video_filter.empty()) jroot["videoFilter"] = qc.video_filter;
                                        if (qc.itag > 0) jroot["selectedItag"] = qc.itag;
                                        t.stream_options.cached_manifest_body = jroot.dump();
                                    }
                                } catch (const std::exception&) {}
                            }
                        }

                        // If task was already completed (e.g. chunked transfer ingestion), ensure file on disk matches any rename
                        if (t.state == TaskState::kCompleted) {
                            std::filesystem::path old_p = std::filesystem::path(old_sd) / old_fn;
                            std::filesystem::path new_p = std::filesystem::path(t.save_dir) / t.file_name;
                            if (old_p != new_p) {
                                std::error_code ren_ec;
                                if (std::filesystem::exists(old_p, ren_ec)) {
                                    std::filesystem::create_directories(new_p.parent_path(), ren_ec);
                                    std::filesystem::rename(old_p, new_p, ren_ec);
                                    if (ren_ec) {
                                        ren_ec.clear();
                                        std::filesystem::copy_file(old_p, new_p, std::filesystem::copy_options::overwrite_existing, ren_ec);
                                        std::filesystem::remove(old_p, ren_ec);
                                    }
                                }
                            }
                        }

                        if (destination_conflict) {
                            t.state = TaskState::kFailed;
                            t.error_code = "ERR_FILE_EXISTS";
                            t.error_message = "Destination file already exists: " +
                                PathSanitizer::PathToUtf8(PathSanitizer::Utf8ToPath(t.save_dir) / PathSanitizer::Utf8ToPath(t.file_name));
                            t.status_detail = "Waiting for a file conflict choice";
                            ctx->controller->UpdateTask(t);
                            ctx->submitted = true;
                            HWND owner = GetWindow(hwnd, GW_OWNER);
                            if (owner && IsWindow(owner)) PostMessageW(owner, WM_RADIUM_SHOW_CONFLICT, 0, 0);
                            RADIUM_LOG_INFO("UI", "NEW_DOWNLOAD_CONFLICT_DETECTED: taskId=" + ctx->existing_task_id + " file=" + t.file_name);
                            DestroyWindow(hwnd);
                            return 0;
                        }

                        bool was_already_active = (t.state == TaskState::kProbing || t.state == TaskState::kDownloading || t.state == TaskState::kMuxing);
                        if (t.state == TaskState::kFailed || t.state == TaskState::kPaused || t.state == TaskState::kQueued) {
                            t.state = start_now ? TaskState::kQueued : TaskState::kPaused;
                            t.status_detail = start_now ? "Queued" : "Paused";
                            t.error_code.clear();
                            t.error_message.clear();
                        }

                        ctx->controller->UpdateTask(t);
                        if (start_now && !was_already_active && t.state != TaskState::kCompleted) {
                            ctx->controller->StartTask(ctx->existing_task_id);
                        }
                        ctx->submitted = true;
                        RADIUM_LOG_INFO("UI", "NEW_DOWNLOAD_UPDATED: taskId=" + ctx->existing_task_id);
                        DestroyWindow(hwnd);
                        return 0;
                    }
                }

                auto res = ctx->view->SubmitAddDownloadDialog(in);
                if (!res.ok()) {
                    ctx->is_submitting = false;
                    std::wstring err = L"Could not add download:\n" + Utf8ToW(res.error->message);
                    MessageBoxW(hwnd, err.c_str(), L"Error Adding Download", MB_OK | MB_ICONERROR);
                    return 0;
                }

                if (destination_conflict && res.value->state == TaskState::kPaused) {
                    if (!MarkTaskAsFileConflict(*ctx->controller, *res.value)) {
                        ctx->is_submitting = false;
                        MessageBoxW(hwnd, L"The existing file was detected, but Radium could not prepare the conflict warning.",
                                    L"File Conflict", MB_OK | MB_ICONERROR);
                        return 0;
                    }
                    ctx->submitted = true;
                    HWND owner = GetWindow(hwnd, GW_OWNER);
                    if (owner && IsWindow(owner)) PostMessageW(owner, WM_RADIUM_SHOW_CONFLICT, 0, 0);
                    DestroyWindow(hwnd);
                    return 0;
                }

                ctx->submitted = true;
                RADIUM_LOG_INFO("UI", "NEW_DOWNLOAD_SUBMITTED: taskId=" + res.value->task_id + " file=" + res.value->file_name);
                DestroyWindow(hwnd);
                return 0;
            }

            if ((id == 5009 || id == IDCANCEL) && (code == BN_CLICKED || code == 0 || code == 1)) { // Cancel
                if (!ctx->speculative_tx_id.empty()) {
                    ctx->controller->CancelSpeculativeTransaction(ctx->speculative_tx_id);
                }
                if (ctx->draft_task.has_value() && ctx->draft_task->url.rfind("blob:", 0) == 0 && !ctx->draft_task->part_path.empty()) {
                    std::error_code rm_ec;
                    std::filesystem::remove(PathSanitizer::Utf8ToPath(ctx->draft_task->part_path), rm_ec);
                }
                if (!ctx->existing_task_id.empty()) {
                    auto t_opt = ctx->controller->GetTask(ctx->existing_task_id);
                    ctx->controller->CancelTask(ctx->existing_task_id);
                    ctx->controller->RemoveTask(ctx->existing_task_id, false);
                    if (t_opt.has_value() && t_opt->url.rfind("blob:", 0) == 0 && !t_opt->part_path.empty()) {
                        std::error_code rm_ec;
                        std::filesystem::remove(PathSanitizer::Utf8ToPath(t_opt->part_path), rm_ec);
                    }
                }
                DestroyWindow(hwnd);
                return 0;
            }

            return 0;
        }
        case WM_DESTROY: {
            if (!ctx->speculative_tx_id.empty()) {
                KillTimer(hwnd, 5020);
                if (!ctx->submitted) {
                    ctx->controller->CancelSpeculativeTransaction(ctx->speculative_tx_id);
                }
            }
            if (ctx && ctx->dlg_alive) {
                ctx->dlg_alive->store(false, std::memory_order_release);
            }
            if (ctx) {
                ctx->probe_runner.RequestStop();
            }
            if (!ctx->submitted && ctx->draft_task.has_value() &&
                ctx->draft_task->url.rfind("blob:", 0) == 0 && !ctx->draft_task->part_path.empty()) {
                std::error_code rm_ec;
                std::filesystem::remove(PathSanitizer::Utf8ToPath(ctx->draft_task->part_path), rm_ec);
            }
            if (!ctx->submitted && !ctx->existing_task_id.empty()) {
                auto t_opt = ctx->controller->GetTask(ctx->existing_task_id);
                ctx->controller->CancelTask(ctx->existing_task_id);
                ctx->controller->RemoveTask(ctx->existing_task_id, false);
                if (t_opt.has_value() && t_opt->url.rfind("blob:", 0) == 0 && !t_opt->part_path.empty()) {
                    std::error_code rm_ec;
                    std::filesystem::remove(PathSanitizer::Utf8ToPath(t_opt->part_path), rm_ec);
                }
            }
            ctx->hFontBody.reset();
            ctx->hFontBold.reset();
            ctx->hFontTitle.reset();
            ctx->hFontSmall.reset();
            ctx->hBgBrush.reset();
            ctx->hEditBrush.reset();
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

std::string PromptTextModalWin32(
    HWND parent,
    const std::wstring& title,
    const std::wstring& prompt,
    const std::string& initial_value,
    const ThemePalette& /*palette*/) {
    struct PromptDlgState {
        bool done{false};
        bool ok{false};
        std::string value;
        HWND hEdit{nullptr};
    } st;
    st.value = initial_value;

    const wchar_t* cls_name = L"RadiumPromptModalClass";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = [](HWND hwnd, UINT m, WPARAM wp, LPARAM lp) -> LRESULT {
        auto* s = reinterpret_cast<PromptDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (m == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        if (m == WM_COMMAND && s) {
            if (LOWORD(wp) == IDOK) {
                if (s->hEdit) {
                    int len = GetWindowTextLengthW(s->hEdit);
                    std::wstring w(static_cast<size_t>(len) + 1, L'\0');
                    GetWindowTextW(s->hEdit, w.data(), len + 1);
                    w.resize(static_cast<size_t>(len));
                    int u8 = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
                    s->value.resize(static_cast<size_t>(u8));
                    if (u8 > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s->value.data(), u8, nullptr, nullptr);
                }
                s->ok = true;
                s->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (LOWORD(wp) == IDCANCEL) {
                s->ok = false;
                s->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
        }
        if (m == WM_CLOSE && s) {
            s->ok = false;
            s->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        return DefWindowProcW(hwnd, m, wp, lp);
    };
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = cls_name;
    RegisterClassExW(&wc);

    HWND hDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, cls_name, title.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 460, 210, parent, nullptr, wc.hInstance, &st);
    if (!hDlg) return {};

    CreateWindowExW(0, L"STATIC", prompt.c_str(), WS_CHILD | WS_VISIBLE, 16, 12, 416, 68, hDlg, nullptr, wc.hInstance, nullptr);
    st.hEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", Utf8ToW(initial_value).c_str(),
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 16, 86, 416, 26, hDlg, nullptr, wc.hInstance, nullptr);
    CreateWindowExW(0, L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 260, 128, 80, 28, hDlg, reinterpret_cast<HMENU>(IDOK), wc.hInstance, nullptr);
    CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE, 352, 128, 80, 28, hDlg, reinterpret_cast<HMENU>(IDCANCEL), wc.hInstance, nullptr);
    if (st.hEdit) SetFocus(st.hEdit);

    EnableWindow(parent, FALSE);
    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);
    return st.ok ? st.value : std::string{};
}

void ShowNewDownloadDialogWin32(
    HWND hwnd_parent,
    DesktopView& view,
    DownloadController& controller,
    const std::string& initial_url,
    const std::string& suggested_filename,
    const std::string& save_dir,
    int64_t file_size,
    const std::string& existing_task_id,
    std::optional<TaskModel> draft_task,
    const std::string& speculative_tx_id) {

    struct PendingOfferItem {
        std::string url;
        std::string filename;
        std::string save_dir;
        int64_t file_size{-1};
        std::string task_id;
    };
    static std::vector<PendingOfferItem> s_pending_offers;

    // Avoid overlapping modal dialogs while never dropping incoming browser offers:
    // if a dialog is already open, queue this offer and show it when the current one closes.
    HWND existing_dlg = FindWindowW(L"Radium_NewDownloadDlgClass", nullptr);
    if (existing_dlg && IsWindow(existing_dlg)) {
        if (!existing_task_id.empty() || !initial_url.empty()) {
            bool dup = false;
            for (const auto& p : s_pending_offers) {
                if ((!existing_task_id.empty() && p.task_id == existing_task_id) ||
                    (existing_task_id.empty() && p.url == initial_url && p.filename == suggested_filename)) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                s_pending_offers.push_back({initial_url, suggested_filename, save_dir, file_size, existing_task_id});
            }
        }
        if (!IsWindowVisible(existing_dlg) || IsIconic(existing_dlg)) {
            ShowWindow(existing_dlg, SW_RESTORE);
        }
        BringWindowToTop(existing_dlg);
        SetForegroundWindow(existing_dlg);
        SetActiveWindow(existing_dlg);
        return;
    }

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    static bool class_registered = false;
    if (!class_registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = NewDownloadDlgProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        HICON hAppIcon = CreateRadiumAppIcon();
        wc.hIcon = hAppIcon ? hAppIcon : LoadIconW(nullptr, IDI_APPLICATION);
        wc.hIconSm = hAppIcon;
        wc.lpszClassName = L"Radium_NewDownloadDlgClass";
        RegisterClassExW(&wc);
        class_registered = true;
    }

    UINT dpi = 96;
    if (hwnd_parent && IsWindow(hwnd_parent)) {
        HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
        if (hUser32) {
            using fnGetDpiForWindow = UINT(WINAPI*)(HWND);
            auto pfnGetDpi = reinterpret_cast<fnGetDpiForWindow>(GetProcAddress(hUser32, "GetDpiForWindow"));
            if (pfnGetDpi) {
                dpi = pfnGetDpi(hwnd_parent);
            }
        }
    }
    if (dpi == 0) dpi = 96;

    NewDownloadDialogContext ctx;
    ctx.view = &view;
    ctx.controller = &controller;
    ctx.existing_task_id = existing_task_id;
    ctx.speculative_tx_id = speculative_tx_id;
    ctx.draft_task = std::move(draft_task);
    ctx.initial_filename = suggested_filename;
    ctx.initial_save_dir = save_dir;
    if (ctx.initial_save_dir.empty()) {
        const auto settings = controller.GetSettings();
        ctx.initial_save_dir = settings.last_download_dir.empty() ? settings.default_download_dir : settings.last_download_dir;
    }
    ctx.initial_file_size = file_size;
    ctx.dpi = dpi;

    std::string candidate_url = initial_url;
    if (candidate_url.empty() && OpenClipboard(hwnd_parent)) {
        HANDLE hData = GetClipboardData(CF_UNICODETEXT);
        if (hData) {
            const wchar_t* wtxt = static_cast<const wchar_t*>(GlobalLock(hData));
            if (wtxt) {
                std::string s = WToUtf8(wtxt);
                if (s.rfind("http://", 0) == 0 || s.rfind("https://", 0) == 0 || s.rfind("ftp://", 0) == 0 ||
                    s.rfind("magnet:?", 0) == 0 || s.rfind(".torrent") != std::string::npos) {
                    candidate_url = s;
                }
                GlobalUnlock(hData);
            }
        }
        CloseClipboard();
    }

    // Direct routing: If URL or clipboard points to a local .torrent file, open dedicated Add Torrent dialog directly
    if (!candidate_url.empty()) {
        std::error_code tor_ec;
        if (candidate_url.rfind(".torrent") != std::string::npos && std::filesystem::exists(candidate_url, tor_ec)) {
            auto parsed = torrent::TorrentParser::ParseTorrentFile(candidate_url);
            if (parsed.ok()) {
                auto tinfo = std::move(*parsed.value);
                const auto saved_settings = controller.GetSettings();
                std::string target_save = save_dir.empty()
                    ? (saved_settings.last_download_dir.empty() ? saved_settings.default_download_dir : saved_settings.last_download_dir)
                    : save_dir;
                bool start_torrent = true;
                AddTorrentDialogResult dlg_res;
                if (ShowAddTorrentDialogWin32(hwnd_parent, view, controller, tinfo, candidate_url, target_save,
                                              start_torrent, &target_save, &start_torrent, nullptr, &dlg_res)) {
                    TaskModel t;
                    t.task_type = TaskType::kTorrent;
                    t.url = candidate_url;
                    t.file_name = tinfo.name.empty() ? std::filesystem::path(candidate_url).filename().string() : tinfo.name;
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
                    auto res = controller.AddTask(std::move(t), start_torrent, false);
                    if (res.ok()) {
                        if (dlg_res.remember_save_path) {
                            controller.RememberDownloadDirectory(target_save);
                        }
                        view.SelectTask(res.value->task_id);
                        view.ScrollTaskIntoView(res.value->task_id, true);
                    }
                }
                return;
            }
        }
    }

    if (!candidate_url.empty() && existing_task_id.empty() && speculative_tx_id.empty() &&
        controller.GetSettings().conflict_policy == ConflictPolicy::kPrompt) {
        TaskModel check_t = ctx.draft_task.value_or(TaskModel{});
        check_t.url = candidate_url;
        if (check_t.file_name.empty()) check_t.file_name = suggested_filename;
        if (check_t.save_dir.empty()) check_t.save_dir = ctx.initial_save_dir;
        auto report = controller.InspectIncomingDownload(check_t);
        if (report.kind == DownloadController::IncomingConflictKind::kActiveOrQueuedSameDownload &&
            report.matched_task.has_value()) {
            view.SelectTask(report.matched_task->task_id);
            view.ScrollTaskIntoView(report.matched_task->task_id, true);
            return;
        }
        if (report.has_conflict() && hwnd_parent && IsWindow(hwnd_parent)) {
            check_t.file_name = report.resolved_file_name;
            check_t.save_dir = report.resolved_save_dir;
            auto* item = new Win32WindowContext::PendingConflictItem;
            item->draft_task = std::move(check_t);
            item->report = std::move(report);
            item->start_immediately = true;
            SendMessageW(hwnd_parent, WM_RADIUM_SHOW_CONFLICT, 0, reinterpret_cast<LPARAM>(item));
            return;
        }
    }

    RECT work_rc{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work_rc, 0);
    int screen_w = work_rc.right - work_rc.left;
    int screen_h = work_rc.bottom - work_rc.top;
    if (screen_w <= 0) screen_w = GetSystemMetrics(SM_CXSCREEN);
    if (screen_h <= 0) screen_h = GetSystemMetrics(SM_CYSCREEN);

    RECT parent_rc{};
    if (hwnd_parent && IsWindow(hwnd_parent)) {
        GetWindowRect(hwnd_parent, &parent_rc);
    }
    int dlg_w = DesignSystem::ScaleForDpi(520, dpi);
    int dlg_h = DesignSystem::ScaleForDpi(480, dpi);
    int dlg_x = 0;
    int dlg_y = 0;

    bool parent_is_interactive = (hwnd_parent && IsWindow(hwnd_parent) && IsWindowVisible(hwnd_parent) && !IsIconic(hwnd_parent));
    HWND owner_hwnd = parent_is_interactive ? hwnd_parent : nullptr;

    if (!parent_is_interactive || parent_rc.left < -10000 || parent_rc.top < -10000 ||
        (parent_rc.right - parent_rc.left) < 200 || (parent_rc.bottom - parent_rc.top) < 200) {
        dlg_x = work_rc.left + (screen_w - dlg_w) / 2;
        dlg_y = work_rc.top + (screen_h - dlg_h) / 2;
    } else {
        dlg_x = parent_rc.left + (parent_rc.right - parent_rc.left - dlg_w) / 2;
        dlg_y = parent_rc.top + (parent_rc.bottom - parent_rc.top - dlg_h) / 2;
    }
    if (dlg_x < work_rc.left) dlg_x = work_rc.left + 20;
    if (dlg_y < work_rc.top) dlg_y = work_rc.top + 20;

    ctx.bound_url = candidate_url;

    // Clean modern dialog frame without redundant 3D modal borders or nested outlines
    DWORD ex_style = (owner_hwnd ? 0 : WS_EX_APPWINDOW) | WS_EX_CONTROLPARENT;
    HWND hDlg = CreateWindowExW(
        ex_style,
        L"Radium_NewDownloadDlgClass",
        L"New Download \u2014 Radium",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        dlg_x, dlg_y, dlg_w, dlg_h,
        owner_hwnd, nullptr, hInst, &ctx);

    if (!hDlg) return;
    ctx.hDlg = hDlg;
    if (!ctx.speculative_tx_id.empty()) {
        controller.RecordSpeculativeDialogVisible(ctx.speculative_tx_id);
        SetTimer(hDlg, 5020, 150, nullptr);
    }

    HICON hDlgIcon = CreateRadiumAppIcon();
    if (hDlgIcon) {
        SendMessageW(hDlg, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hDlgIcon));
        SendMessageW(hDlg, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hDlgIcon));
    }

    ApplyWindowGlassBackdropWin32(hDlg, view.GetPalette(), true /* is_transient_dialog */);

    if (!candidate_url.empty()) {
        SetWindowTextW(ctx.hUrlEdit, Utf8ToW(candidate_url).c_str());
        SendMessageW(ctx.hUrlEdit, EM_SETSEL, 0, -1);
        if (candidate_url.find("youtube.com") != std::string::npos || candidate_url.find("youtu.be") != std::string::npos) {
            SetWindowTextW(ctx.hFilenameEdit, L"youtube_video.mp4");
        } else {
            auto derived = PathSanitizer::ExtractFromUrl(candidate_url);
            if (!derived.empty()) {
                SetWindowTextW(ctx.hFilenameEdit, Utf8ToW(derived).c_str());
            }
        }
    }
    if (!suggested_filename.empty()) {
        SetWindowTextW(ctx.hFilenameEdit, Utf8ToW(suggested_filename).c_str());
    }
    if (!save_dir.empty()) {
        SetWindowTextW(ctx.hSaveDirEdit, Utf8ToW(save_dir).c_str());
    }
    if (file_size > 0) {
        std::wstring s_sz = L"Download Size: " + Utf8ToW(DesktopView::FormatSizePretty(static_cast<uint64_t>(file_size)));
        SetWindowTextW(ctx.hFileSizeLabel, s_sz.c_str());
    } else if (ctx.has_manifest_qualities) {
        int cur = static_cast<int>(SendMessageW(ctx.hQualityCombo, CB_GETCURSEL, 0, 0));
        if (cur >= 0 && static_cast<size_t>(cur) < ctx.quality_choices.size() && ctx.quality_choices[static_cast<size_t>(cur)].size > 0) {
            const auto& qc = ctx.quality_choices[static_cast<size_t>(cur)];
            std::string sz_str = DesktopView::FormatSizePretty(static_cast<uint64_t>(qc.size));
            std::wstring txt = std::wstring(L"Size: ") + (qc.size_estimated ? L"~" : L"") + Utf8ToW(sz_str) + (qc.size_estimated ? L" (estimated)" : L"");
            SetWindowTextW(ctx.hFileSizeLabel, txt.c_str());
        }
    } else if (!candidate_url.empty()) {
        SendMessageW(hDlg, WM_COMMAND, MAKEWPARAM(5001, EN_CHANGE), reinterpret_cast<LPARAM>(ctx.hUrlEdit));
    }

    if (owner_hwnd && IsWindow(owner_hwnd)) {
        EnableWindow(owner_hwnd, FALSE);
    }
    SetWindowPos(hDlg, HWND_TOP, dlg_x, dlg_y, dlg_w, dlg_h, SWP_SHOWWINDOW);
    ShowWindow(hDlg, SW_SHOWNORMAL);
    BringWindowToTop(hDlg);
    SetForegroundWindow(hDlg);
    SetActiveWindow(hDlg);
    SetFocus(ctx.hUrlEdit);
    RADIUM_LOG_INFO("UI", "NEW_DOWNLOAD_DIALOG_SHOWN: taskId=" + existing_task_id + " url=" + candidate_url + " filename=" + suggested_filename);

    MSG msg{};
    while (IsWindow(hDlg) && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                SendMessageW(hDlg, WM_COMMAND, MAKEWPARAM(5009, BN_CLICKED), reinterpret_cast<LPARAM>(ctx.hCancelBtn));
                break;
            } else if (msg.wParam == VK_RETURN && GetFocus() != ctx.hBrowseBtn && GetFocus() != ctx.hCancelBtn) {
                SendMessageW(hDlg, WM_COMMAND, MAKEWPARAM(5008, BN_CLICKED), reinterpret_cast<LPARAM>(ctx.hDownloadBtn));
                if (!IsWindow(hDlg)) break;
                continue;
            }
        }
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (msg.message == WM_QUIT) {
        PostQuitMessage(static_cast<int>(msg.wParam));
    }
    if (IsWindow(hDlg)) {
        DestroyWindow(hDlg);
    }

    if (owner_hwnd && IsWindow(owner_hwnd)) {
        EnableWindow(owner_hwnd, TRUE);
        SetForegroundWindow(owner_hwnd);
        InvalidateRect(owner_hwnd, nullptr, TRUE);
    }

    if (!s_pending_offers.empty()) {
        PendingOfferItem next = std::move(s_pending_offers.front());
        s_pending_offers.erase(s_pending_offers.begin());
        ShowNewDownloadDialogWin32(
            hwnd_parent, view, controller, next.url, next.filename, next.save_dir, next.file_size, next.task_id);
    }
}

void ShowAddUrlQuickDialogWin32(HWND hwnd, DesktopView& view, DownloadController& controller) {
    ShowNewDownloadDialogWin32(hwnd, view, controller, "");
}


} // namespace radium::ui
#endif
