// SPDX-License-Identifier: Apache-2.0
#ifdef _WIN32
#include "ui/win32_main_window.hpp"
#include "ui/design/win32_theme_helpers.hpp"
#include "ui/localization.hpp"
#include "ui/render_cache.hpp"
#include "ui/startup_log_dialog.hpp"
#include "ui/extension_setup_dialog.hpp"
#include "ui/diagnostics_bundle.hpp"
#include "security/admin_check.hpp"
#include "common/startup_diagnostic.hpp"
#include "brisk_engine/http_client.hpp"
#include "brisk_engine/single_use_url.hpp"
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
#include "archive/external_archive_extractor.hpp"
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

#include "engine_stream/video_core_helpers.hpp"
#include "engine_torrent/torrent_engine.hpp"
#include "ui/dialogs/add_torrent_dialog.hpp"
#include "mega/mega_engine.h"
#include "ui/application/context_menu_handler.hpp"
#include "ui/application/win32_window_context.hpp"
#include "ui/controls/custom_controls.hpp"
#include "ui/dialogs/new_download_dialog.hpp"
#include "ui/dialogs/add_torrent_dialog.hpp"

namespace radium::ui {

namespace {

using ContextCmdHandler = bool(*)(HWND, Win32WindowContext*, int, std::optional<TaskModel>&, bool, const std::string&);

bool HandleCtxLifecycleAndFile(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel>& sel_task, bool has_sel, const std::string& sel) {
    (void)hwnd; (void)ctx; (void)cmd; (void)sel_task; (void)has_sel; (void)sel;
            if (cmd == IDM_CTX_START) ctx->view->ActionStartSelected();
            else if (cmd == IDM_CTX_PAUSE) ctx->view->ActionPauseSelected();
            else if (cmd == IDM_CTX_RESUME) ctx->view->ActionResumeSelected();
            else if (cmd == IDM_CTX_RETRY) ctx->view->ActionRetrySelected();
            else if (cmd == IDM_CTX_CANCEL) ctx->view->ActionCancelSelected();
            else if (cmd == IDM_CTX_OPEN_FILE) ctx->view->ActionOpenCompletedFile(false);
            else if (cmd == IDM_CTX_OPEN_FOLDER) ctx->view->ActionOpenDestinationFolder(false);
            else if (cmd == IDM_CTX_PRIORITY_HIGH || cmd == IDM_CTX_PRIORITY_NORMAL || cmd == IDM_CTX_PRIORITY_LOW) {
                if (has_sel) {
                    TaskPriority new_prio = TaskPriority::kNormal;
                    if (cmd == IDM_CTX_PRIORITY_HIGH) new_prio = TaskPriority::kHigh;
                    else if (cmd == IDM_CTX_PRIORITY_LOW) new_prio = TaskPriority::kLow;
                    auto r = ctx->controller->SetTaskPriority(sel, new_prio);
                    if (r.ok()) {
                        ctx->view->SetFeedbackMessage("Priority set to " + TaskPriorityDisplayName(new_prio));
                    } else {
                        MessageBoxW(hwnd, Utf8ToW(r.error->message).c_str(), L"Set Priority Failed", MB_OK | MB_ICONWARNING);
                    }
                }
            }
            else if (cmd == IDM_CTX_RENAME) {
                if (has_sel) {
                    std::wstring new_name;
                    if (ShowSimpleInputDialogWin32(hwnd, L"Rename Download", L"Enter new file name:", Utf8ToW(sel_task->file_name), new_name)) {
                        std::string clean_name = PathSanitizer::SanitizeFileName(WToUtf8(new_name));
                        if (!clean_name.empty()) {
                            std::filesystem::path old_p = std::filesystem::path(sel_task->save_dir) / sel_task->file_name;
                            std::filesystem::path new_p = std::filesystem::path(sel_task->save_dir) / clean_name;
                            std::error_code ec;
                            if (std::filesystem::exists(old_p, ec)) {
                                std::filesystem::rename(old_p, new_p, ec);
                            }
                            sel_task->file_name = clean_name;
                            ctx->controller->UpdateTask(*sel_task);
                            ctx->view->SetFeedbackMessage("Renamed download to " + clean_name);
                        }
                    }
                }
            } else if (cmd == IDM_CTX_MOVE_TO) {
                if (has_sel) {
                    std::string chosen_dir = sel_task->save_dir;
                    if (SelectFolderWithDialogWin32(hwnd, chosen_dir) && chosen_dir != sel_task->save_dir) {
                        std::filesystem::path old_p = std::filesystem::path(sel_task->save_dir) / sel_task->file_name;
                        std::filesystem::path new_p = std::filesystem::path(chosen_dir) / sel_task->file_name;
                        std::error_code ec;
                        if (std::filesystem::exists(old_p, ec)) {
                            std::filesystem::rename(old_p, new_p, ec);
                        }
                        sel_task->save_dir = chosen_dir;
                        ctx->controller->UpdateTask(*sel_task);
                        ctx->view->SetFeedbackMessage("Moved download to " + chosen_dir);
                    }
                }
            } else if (cmd == IDM_CTX_COPY_URL) {
                if (has_sel) {
                    CopyTextToClipboardWin32(hwnd, sel_task->url);
                    ctx->view->SetFeedbackMessage("Copied download URL to clipboard");
                }
            } else if (cmd == IDM_CTX_COPY_FILE_DROP) {
                if (has_sel) {
                    const std::filesystem::path full_path = std::filesystem::path(Utf8ToW(sel_task->save_dir)) / Utf8ToW(sel_task->file_name);
                    std::error_code ec;
                    if (!std::filesystem::exists(full_path, ec)) {
                        ctx->view->SetFeedbackMessage("File not found on disk");
                    } else if (OpenClipboard(hwnd)) {
                        EmptyClipboard();
                        const std::wstring wp = full_path.wstring();
                        const size_t bytes = sizeof(DROPFILES) + (wp.size() + 2) * sizeof(wchar_t);
                        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
                        if (hMem) {
                            auto* df = static_cast<DROPFILES*>(GlobalLock(hMem));
                            if (df) {
                                df->pFiles = sizeof(DROPFILES);
                                df->fWide = TRUE;
                                auto* dest = reinterpret_cast<wchar_t*>(reinterpret_cast<char*>(df) + sizeof(DROPFILES));
                                std::memcpy(dest, wp.c_str(), wp.size() * sizeof(wchar_t));
                                GlobalUnlock(hMem);
                                SetClipboardData(CF_HDROP, hMem);
                                ctx->view->SetFeedbackMessage("Copied file to clipboard (ready to paste in Explorer)");
                            } else {
                                GlobalFree(hMem);
                            }
                        }
                        CloseClipboard();
                    }
                }
            } else if (cmd == IDM_CTX_REFRESH_URL) {
                if (has_sel) {
                    std::wstring new_url_w;
                    std::wstring prompt_w = sel_task->waits_for_address
                        ? L"This download is waiting for a refreshed address. Paste the new URL below:"
                        : L"Enter updated download URL (e.g. refreshed signed link):";
                    if (ShowSimpleInputDialogWin32(hwnd, L"Refresh / Relink Download URL", prompt_w, Utf8ToW(sel_task->url), new_url_w)) {
                        std::string new_u = WToUtf8(new_url_w);
                        while (!new_u.empty() && (new_u.front() == ' ' || new_u.front() == '\t')) new_u.erase(0, 1);
                        while (!new_u.empty() && (new_u.back() == ' ' || new_u.back() == '\t')) new_u.pop_back();
                        if (!new_u.empty()) {
                            bool proceed = true;
                            bool restart_from_zero = false;
                            const bool has_orig_identity =
                                (sel_task->total_bytes > 0 || !sel_task->etag.empty() || !sel_task->last_modified.empty());
                            const bool is_single_use =
                                ctx->controller->GetSettings().single_use_url_auto_detect &&
                                brisk::IsLikelySingleUseSignedUrl(new_u);
                            if (has_orig_identity && !is_single_use) {
                                auto probe = brisk::HttpClient::ProbeResource(
                                    new_u, sel_task->headers, sel_task->auth_headers, {}, false, 6000);
                                if (probe.ok() && probe.value) {
                                    brisk::relink::ResourceIdentity cand;
                                    cand.total_bytes = probe.value->content_length;
                                    cand.etag = probe.value->etag;
                                    cand.last_modified = probe.value->last_modified;
                                    // R2: Fetch sampled byte ranges from candidate URL when range requests are supported
                                    const std::filesystem::path part_p = !sel_task->part_path.empty()
                                        ? std::filesystem::path(sel_task->part_path)
                                        : (std::filesystem::path(sel_task->save_dir) / (sel_task->file_name + "." + sel_task->task_id + ".part"));
                                    std::error_code pec;
                                    if (probe.value->accept_ranges_bytes && std::filesystem::exists(part_p, pec)) {
                                        const uint64_t fsz = std::filesystem::file_size(part_p, pec);
                                        constexpr uint64_t kSampleLen = 4096;
                                        if (!pec && fsz > 0) {
                                            std::vector<std::pair<uint64_t, uint64_t>> offsets;
                                            offsets.push_back({0, std::min<uint64_t>(kSampleLen, fsz)});
                                            if (fsz >= kSampleLen * 3) {
                                                offsets.push_back({(fsz / 2) - (kSampleLen / 2), kSampleLen});
                                                offsets.push_back({fsz - kSampleLen, kSampleLen});
                                            }
                                            std::atomic<bool> scancel{false};
                                            for (const auto& [off, len] : offsets) {
                                                std::string sbuf;
                                                auto sr = brisk::HttpClient::PerformGet(
                                                    new_u, sel_task->headers, off, off + len - 1, 4000, false, scancel,
                                                    [](const brisk::HttpResponseMeta& m) { return m.status_code == 206; },
                                                    [&](const uint8_t* data, size_t n) {
                                                        sbuf.append(reinterpret_cast<const char*>(data), n);
                                                        return sbuf.size() <= len;
                                                    });
                                                if (!sr.ok() || sbuf.size() != len) break;
                                                cand.sample_range_sha256.push_back(CryptoUtils::ComputeBufferSha256Hex(sbuf));
                                            }
                                        }
                                    }
                                    auto check = ctx->controller->VerifyRelinkIdentity(sel, cand);
                                    if (!check.safe_to_resume) {
                                        std::wstring warn_w =
                                            L"The new URL does not match the original partial download:\n\n" +
                                            Utf8ToW(check.reason) +
                                            L"\n\nYes = Restart download from 0 bytes with the new URL\nNo = Cancel and keep waiting";
                                        int ans = MessageBoxW(hwnd, warn_w.c_str(), L"Relink Identity Mismatch", MB_YESNO | MB_ICONWARNING);
                                        if (ans == IDYES) {
                                            restart_from_zero = true;
                                        } else {
                                            proceed = false;
                                        }
                                    }
                                }
                            }
                            if (proceed) {
                                if (restart_from_zero) {
                                    TaskModel reset_task = *sel_task;
                                    reset_task.downloaded_bytes = 0;
                                    reset_task.segments.clear();
                                    reset_task.etag.clear();
                                    reset_task.last_modified.clear();
                                    ctx->controller->UpdateTask(reset_task);
                                }
                                auto r = ctx->controller->RefreshTaskUrl(sel, new_u);
                                if (r.ok()) {
                                    ctx->view->SetFeedbackMessage(
                                        restart_from_zero ? "Relinked URL and restarted from 0 bytes"
                                                          : "Identity verified; relinked download URL");
                                } else {
                                    MessageBoxW(hwnd, Utf8ToW(r.error->message).c_str(), L"Failed to Update URL", MB_OK | MB_ICONERROR);
                                }
                            }
                        }
                    }
                }
            } else if (cmd == IDM_CTX_ADD_MIRROR) {
                if (has_sel) {
                    std::wstring mirror_w;
                    if (ShowSimpleInputDialogWin32(hwnd, L"Add Mirror URL", L"Enter alternate download mirror URL:", L"", mirror_w)) {
                        std::string mir = WToUtf8(mirror_w);
                        while (!mir.empty() && (mir.front() == ' ' || mir.front() == '\t')) mir.erase(0, 1);
                        while (!mir.empty() && (mir.back() == ' ' || mir.back() == '\t')) mir.pop_back();
                        if (!mir.empty()) {
                            auto r = ctx->controller->AddAlternateUrl(sel, mir);
                            if (r.ok()) {
                                ctx->view->SetFeedbackMessage("Added alternate mirror URL");
                            } else {
                                MessageBoxW(hwnd, Utf8ToW(r.error->message).c_str(), L"Failed to Add Mirror", MB_OK | MB_ICONERROR);
                            }
                        }
                    }
                }
            } else if (cmd == IDM_CTX_SPEED_LIMIT) {
                if (has_sel) {
                    uint64_t cur_limit = sel_task->speed_limit_bps;
                    std::wstring init_val = (cur_limit > 0) ? std::to_wstring(cur_limit / 1024) : L"0";
                    std::wstring val_w;
                    if (ShowSimpleInputDialogWin32(hwnd, L"Set Download Speed Limit", L"Enter speed limit in KB/s (0 = Unlimited):", init_val, val_w)) {
                        std::string val_str = WToUtf8(val_w);
                        try {
                            uint64_t kbps = std::stoull(val_str);
                            uint64_t bps = kbps * 1024ULL;
                            auto r = ctx->controller->SetTaskSpeedLimit(sel, bps);
                            if (r.ok()) {
                                ctx->view->SetFeedbackMessage((bps == 0) ? "Task speed limit set to Unlimited" : ("Task speed limit set to " + DesktopView::FormatSpeed(bps)));
                            } else {
                                MessageBoxW(hwnd, Utf8ToW(r.error->message).c_str(), L"Speed Limit Failed", MB_OK | MB_ICONWARNING);
                            }
                        } catch (const std::exception& ex) {
                            RADIUM_LOG_WARN("UI", std::string("Invalid speed limit input: ") + ex.what());
                            MessageBoxW(hwnd, L"Invalid speed limit number entered.", L"Invalid Input", MB_OK | MB_ICONWARNING);
                        }
                    }
                }
    }
    return true;
}

bool HandleCtxMediaAndArchive(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel>& sel_task, bool has_sel, const std::string& sel) {
    (void)hwnd; (void)ctx; (void)cmd; (void)sel_task; (void)has_sel; (void)sel;
            if (cmd == IDM_CTX_SCHEDULE) {
                if (has_sel) {
                    std::wstring init_t = sel_task->schedule_time_local.empty() ? L"23:00" : Utf8ToW(sel_task->schedule_time_local);
                    std::wstring time_w;
                    if (ShowSimpleInputDialogWin32(hwnd, L"Schedule Download", L"Enter scheduled start time (24-hour HH:MM format, e.g. 23:00):", init_t, time_w)) {
                        std::string t_str = WToUtf8(time_w);
                        auto r = ctx->controller->SetTaskSchedule(sel, t_str, "");
                        if (r.ok()) {
                            ctx->view->SetFeedbackMessage("Scheduled download for " + t_str);
                        } else {
                            MessageBoxW(hwnd, Utf8ToW(r.error->message).c_str(), L"Schedule Failed", MB_OK | MB_ICONWARNING);
                        }
                    }
                }
            } else if (cmd == IDM_CTX_FILE_INTEGRITY) {
                if (has_sel) {
                    std::filesystem::path fp = std::filesystem::path(sel_task->save_dir) / sel_task->file_name;
                    std::error_code ec;
                    if (!std::filesystem::exists(fp, ec)) {
                        MessageBoxW(hwnd, L"Completed file does not exist on disk.", L"File Missing", MB_OK | MB_ICONWARNING);
                    } else {
                        auto sha_res = CryptoUtils::ComputeFileSha256Hex(fp);
                        if (sha_res.ok()) {
                            std::string hash = *sha_res.value;
                            std::wstring msg_text = L"File: " + Utf8ToW(sel_task->file_name) + L"\n"
                                                  + L"SHA-256 Checksum:\n" + Utf8ToW(hash) + L"\n\n"
                                                  + L"Copy checksum to clipboard?";
                            if (MessageBoxW(hwnd, msg_text.c_str(), L"File Integrity (SHA-256)", MB_YESNO | MB_ICONINFORMATION) == IDYES) {
                                CopyTextToClipboardWin32(hwnd, hash);
                                ctx->view->SetFeedbackMessage("Copied SHA-256 hash to clipboard");
                            }
                        } else {
                            MessageBoxW(hwnd, Utf8ToW(sha_res.error->message).c_str(), L"Checksum Computation Error", MB_OK | MB_ICONERROR);
                        }
                    }
                }
            } else if (cmd == IDM_CTX_REMOVE_LIST) {
                ctx->view->ActionRemoveSelectedFromList();
            } else if (cmd == IDM_CTX_DELETE_DISK) {
                ShowDeleteConfirmationDialogWin32(hwnd, *ctx->view, *ctx->controller);
            } else if (cmd == IDM_CTX_ANTIVIRUS) {
                if (!sel.empty()) {
                    auto rep = ctx->controller->ScanTaskFile(sel);
                    if (rep.ok()) {
                        std::wstring alert_info;
                        UINT icon = MB_ICONINFORMATION;
                        if (rep.value->status == security::ScanStatus::kClean) {
                            alert_info = L"Antivirus scan completed: Verified clean. No threats were found.";
                            icon = MB_ICONINFORMATION;
                        } else if (rep.value->status == security::ScanStatus::kThreatDetected) {
                            alert_info = L"SECURITY WARNING: A threat was detected by " +
                                std::wstring(rep.value->scanner_name.begin(), rep.value->scanner_name.end()) +
                                L"!\nAutomatic execution of this file is blocked.";
                            icon = MB_ICONSTOP;
                        } else if (rep.value->status == security::ScanStatus::kScannerError) {
                            alert_info = L"Antivirus scan failed: The scanner encountered an error during execution.";
                            icon = MB_ICONWARNING;
                        } else if (rep.value->status == security::ScanStatus::kUnavailable) {
                            alert_info = L"Antivirus scanner is unavailable on this system.";
                            icon = MB_ICONWARNING;
                        } else {
                            alert_info = L"Antivirus scan was skipped or not performed.";
                            icon = MB_ICONWARNING;
                        }
                        MessageBoxW(hwnd, alert_info.c_str(), L"Antivirus Scan Result", MB_OK | icon);
                    } else {
                        std::wstring err_msg = L"Failed to initiate antivirus scan: " +
                            std::wstring(rep.error->message.begin(), rep.error->message.end());
                        MessageBoxW(hwnd, err_msg.c_str(), L"Antivirus Scan Error", MB_OK | MB_ICONERROR);
                    }
                }
            } else if (cmd == IDM_CTX_ZIP_PREVIEW) {
                if (!sel.empty()) {
                    auto t = ctx->controller->GetTask(sel);
                    if (t.has_value()) {
                        std::filesystem::path fp = std::filesystem::path(t->save_dir) / t->file_name;
                        auto preview_res = ctx->controller->PreviewZipArchive(fp);
                        if (preview_res.ok()) {
                            std::wstring preview_info = L"Archive: " + fp.filename().wstring() + L"\n" +
                                                        L"Files: " + std::to_wstring(preview_res.value->total_files) + L"\n" +
                                                        L"Folders: " + std::to_wstring(preview_res.value->total_folders) + L"\n" +
                                                        L"Total Uncompressed: " + std::to_wstring(preview_res.value->total_uncompressed_bytes / 1024) + L" KB\n" +
                                                        (preview_res.value->is_potential_zip_bomb ? L"[ALERT: High compression ratio (Zip Bomb Risk)]\n" : L"") +
                                                        (preview_res.value->has_zip_slip_risk ? L"[ALERT: Suspicious paths (Zip Slip Risk)]\n" : L"");
                            MessageBoxW(hwnd, preview_info.c_str(), L"ZIP Archive Preview", MB_OK | MB_ICONINFORMATION);
                        } else {
                            MessageBoxW(hwnd, L"Could not read ZIP Central Directory (file may not be a valid ZIP archive).", L"ZIP Preview Error", MB_OK | MB_ICONEXCLAMATION);
                        }
                    }
                }
            } else if (cmd == IDM_CTX_EXTRACT_ARCHIVE) {
                if (!sel.empty()) {
                    auto t = ctx->controller->GetTask(sel);
                    if (t.has_value()) {
                        std::filesystem::path fp = std::filesystem::path(t->save_dir) / t->file_name;
                        auto ext_res = archive::ArchiveExtractor::ExtractArchive(fp, fp.parent_path());
                        if (ext_res.ok()) {
                            std::wstring msg = L"Extracted archive to:\n" + ext_res.value->wstring();
                            MessageBoxW(hwnd, msg.c_str(), L"Archive Extracted", MB_OK | MB_ICONINFORMATION);
                        } else {
                            MessageBoxW(hwnd, Utf8ToW(ext_res.error ? ext_res.error->message : "Archive extraction failed").c_str(),
                                        L"Archive Extract Error", MB_OK | MB_ICONEXCLAMATION);
                        }
                    }
                }
            } else if (cmd == IDM_CTX_TRIM_VIDEO) {
                if (!sel.empty()) {
                    auto t = ctx->controller->GetTask(sel);
                    if (t.has_value()) {
                        std::wstring range_input;
                        if (ShowSimpleInputDialogWin32(
                                hwnd, L"Trim Video Segment",
                                L"Enter start-end seconds (e.g. 0-30):", L"0-30", range_input)) {
                            std::string s_range = WToUtf8(range_input);
                            auto dash = s_range.find('-');
                            double start_s = 0.0, end_s = 30.0;
                            if (dash != std::string::npos) {
                                try {
                                    start_s = std::stod(s_range.substr(0, dash));
                                    end_s = std::stod(s_range.substr(dash + 1));
                                } catch (const std::exception&) {}
                            }
                            if (end_s > start_s) {
                                std::filesystem::path fp = std::filesystem::path(t->save_dir) / t->file_name;
                                std::filesystem::path out_fp = fp.parent_path() / (fp.stem().string() + "_trimmed" + fp.extension().string());
                                auto args = DownloadController::BuildTrimmedStreamCommand(
                                    PathSanitizer::PathToUtf8(fp), out_fp, start_s, end_s);
                                std::wstring msg = L"Prepared FFmpeg trim command for " + out_fp.filename().wstring() +
                                                   L" (" + std::to_wstring(args.size()) + L" args).";
                                MessageBoxW(hwnd, msg.c_str(), L"Video Container Trimmer", MB_OK | MB_ICONINFORMATION);
                            }
                        }
                    }
                }
    }
    return true;
}

bool HandleCtxTorrent(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel>& sel_task, bool has_sel, const std::string& sel) {
    (void)hwnd; (void)ctx; (void)cmd; (void)sel_task; (void)has_sel; (void)sel;
            if (cmd == IDM_CTX_PREVIEW_DOWNLOAD) {
                if (!sel.empty()) {
                    const std::string preview_url = ctx->controller->GetPreviewUrl(sel);
                    if (!preview_url.empty()) {
                        ShellExecuteW(hwnd, L"open", Utf8ToW(preview_url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    } else {
                        MessageBoxW(hwnd, L"Preview proxy could not start for this download.", L"Preview Unavailable", MB_OK | MB_ICONINFORMATION);
                    }
                }
            } else if (cmd == IDM_CTX_RETRY_DEBRID) {
                if (!sel.empty()) {
                    auto rr = ctx->controller->RetryDebridResolution(sel);
                    if (!rr.ok()) {
                        MessageBoxW(hwnd,
                            Utf8ToW(rr.error ? rr.error->message : "Could not retry Debrid resolution.").c_str(),
                            L"Debrid Resolution", MB_OK | MB_ICONWARNING);
                    }
                }
            } else if (cmd == IDM_CTX_VERIFY_REPAIR) {
                if (!sel.empty()) {
                    auto t = ctx->controller->GetTask(sel);
                    if (!t.has_value() || t->total_bytes == 0) {
                        MessageBoxW(hwnd, L"Select a file with a known total size to verify & repair.", L"Verify & Repair", MB_OK | MB_ICONINFORMATION);
                    } else {
                        const std::filesystem::path fp = std::filesystem::path(t->save_dir) / t->file_name;
                        std::filesystem::path blocks_path = fp;
                        blocks_path += ".blocks.json";
                        std::error_code ec;
                        if (std::filesystem::exists(blocks_path, ec)) {
                            std::ifstream bfs(blocks_path, std::ios::binary);
                            std::string bjson((std::istreambuf_iterator<char>(bfs)), std::istreambuf_iterator<char>());
                            std::vector<std::string> hashes;
                            uint64_t block_size = 0;
                            try {
                                auto root = json::Parse(bjson);
                                block_size = static_cast<uint64_t>(std::max<int64_t>(0, root["blockSize"].as_int64(0)));
                                if (root["hashes"].is_array()) {
                                    for (const auto& h : root["hashes"].as_array()) {
                                        hashes.push_back(h.as_string());
                                    }
                                }
                            } catch (const std::exception&) {}
                            if (block_size > 0 && !hashes.empty()) {
                                std::atomic<bool> cancel_flag{false};
                                uint64_t bytes_repaired = 0;
                                auto rep = ctx->controller->AutoVerifyAndRepairTask(
                                    sel, hashes, block_size, cancel_flag, bytes_repaired);
                                if (rep.ok() && rep.value) {
                                    std::wstring msg = (*rep.value == 0)
                                        ? L"All blocks verified clean — 0 bytes damaged."
                                        : (L"Automatically repaired " + std::to_wstring(*rep.value) +
                                           L" damaged block(s) (" + std::to_wstring(bytes_repaired) + L" bytes).");
                                    MessageBoxW(hwnd, msg.c_str(), L"Verify & Repair Complete", MB_OK | MB_ICONINFORMATION);
                                } else {
                                    MessageBoxW(hwnd,
                                        Utf8ToW(rep.error ? rep.error->message : "Auto verify & repair failed.").c_str(),
                                        L"Verify & Repair Failed", MB_OK | MB_ICONWARNING);
                                }
                            } else {
                                MessageBoxW(hwnd, L"Invalid .blocks.json manifest.", L"Verify & Repair", MB_OK | MB_ICONWARNING);
                            }
                        } else {
                            // Automatic SHA-256 verification against optional .sha256 sidecar or compute digest
                            auto sha_res = CryptoUtils::ComputeFileSha256Hex(fp);
                            if (!sha_res.ok() || !sha_res.value) {
                                MessageBoxW(hwnd, L"Could not read file for integrity verification.", L"Verify & Repair", MB_OK | MB_ICONWARNING);
                            } else {
                                std::filesystem::path sha_sidecar = fp;
                                sha_sidecar += ".sha256";
                                std::string expected_sha;
                                if (std::filesystem::exists(sha_sidecar, ec)) {
                                    std::ifstream sfs(sha_sidecar, std::ios::binary);
                                    std::string stxt((std::istreambuf_iterator<char>(sfs)), std::istreambuf_iterator<char>());
                                    expected_sha = engine_stream::managed_tools::ParseSingleChecksum(stxt);
                                }
                                if (!expected_sha.empty()) {
                                    const bool match = (ToLower(*sha_res.value) == expected_sha);
                                    std::wstring msg = match
                                        ? (L"SHA-256 verified clean!\n" + Utf8ToW(*sha_res.value))
                                        : (L"SHA-256 MISMATCH!\nExpected: " + Utf8ToW(expected_sha) +
                                           L"\nActual:   " + Utf8ToW(*sha_res.value));
                                    MessageBoxW(hwnd, msg.c_str(), L"Verify & Repair",
                                                MB_OK | (match ? MB_ICONINFORMATION : MB_ICONERROR));
                                } else {
                                    std::wstring msg = L"No block-hash manifest (.blocks.json) or .sha256 sidecar found.\n"
                                                       L"Computed file SHA-256:\n" + Utf8ToW(*sha_res.value);
                                    MessageBoxW(hwnd, msg.c_str(), L"Verify Integrity", MB_OK | MB_ICONINFORMATION);
                                }
                            }
                        }
                    }
                }
            } else if (cmd == IDM_CTX_EXPORT_TASKS) {
                auto exp_str = ctx->controller->ExportTasksData(storage::ExportFormat::kJson);
                if (exp_str.ok()) {
                    std::filesystem::path exp_path = PathSanitizer::GetDefaultDownloadDir() / "radium_tasks_export.json";
                    std::ofstream ofs(exp_path);
                    if (ofs) {
                        ofs << exp_str.value.value();
                        std::wstring export_info = L"Tasks successfully exported to:\n" + exp_path.wstring();
                        MessageBoxW(hwnd, export_info.c_str(), L"Export Tasks", MB_OK | MB_ICONINFORMATION);
                    }
                }
            } else if (cmd == IDM_CTX_OPEN_TORRENT) {
                wchar_t szFile[MAX_PATH] = L"";
                OPENFILENAMEW ofn{};
                ofn.lStructSize = sizeof(ofn);
                ofn.hwndOwner = hwnd;
                ofn.lpstrFile = szFile;
                ofn.nMaxFile = sizeof(szFile) / sizeof(szFile[0]);
                ofn.lpstrFilter = L"Torrent Files (*.torrent)\0*.torrent\0All Files (*.*)\0*.*\0\0";
                ofn.nFilterIndex = 1;
                ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;
                if (GetOpenFileNameW(&ofn)) {
                    std::string tor_path = WToUtf8(szFile);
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
                            t.file_name = tinfo.name.empty() ? PathSanitizer::PathToUtf8(std::filesystem::path(tor_path).filename()) : tinfo.name;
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
                }
            } else if (cmd == IDM_CTX_TORRENT_SWARM) {
                if (has_sel) {
                    auto swarm = ctx->controller->GetTorrentSwarmDetails(sel);
                    if (swarm.ok() && swarm.value) {
                        std::wostringstream wss;
                        wss << L"Active Peers: " << swarm.value->active_peer_count
                            << L"\nSeeds: " << swarm.value->total_seeds
                            << L" | Leechers: " << swarm.value->total_leechers
                            << L"\nSequential Mode: " << (swarm.value->sequential_mode ? L"ON" : L"OFF")
                            << L"\nTrackers (" << swarm.value->trackers.size() << L"):";
                        for (size_t i = 0; i < (std::min<size_t>)(5, swarm.value->trackers.size()); ++i) {
                            wss << L"\n - " << Utf8ToW(swarm.value->trackers[i].url)
                                << L" [" << Utf8ToW(swarm.value->trackers[i].status) << L"]";
                        }
                        MessageBoxW(hwnd, wss.str().c_str(), L"Torrent Swarm Details", MB_OK | MB_ICONINFORMATION);
                    } else {
                        MessageBoxW(hwnd, L"Torrent task is not currently active in the swarm.", L"Torrent Swarm", MB_OK | MB_ICONINFORMATION);
                    }
                }
    }
    return true;
}

bool HandleCtxBatchAndQueue(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel>& sel_task, bool has_sel, const std::string& sel) {
    (void)hwnd; (void)ctx; (void)cmd; (void)sel_task; (void)has_sel; (void)sel;
            if (cmd == IDM_CTX_TORRENT_ADD_TRACKER) {
                if (has_sel) {
                    std::wstring tr_w;
                    if (ShowSimpleInputDialogWin32(hwnd, L"Add Torrent Tracker", L"Enter tracker URL (http/udp):", L"", tr_w)) {
                        std::string tr_url = WToUtf8(tr_w);
                        if (!tr_url.empty()) {
                            auto res = ctx->controller->AddTrackersToTask(sel, {tr_url});
                            if (!res.ok() && res.error) {
                                MessageBoxW(hwnd, Utf8ToW(res.error->message).c_str(), L"Add Tracker", MB_OK | MB_ICONWARNING);
                            }
                        }
                    }
                }
            } else if (cmd == IDM_CTX_TORRENT_ADD_WEBSEED) {
                if (has_sel) {
                    std::wstring ws_w;
                    if (ShowSimpleInputDialogWin32(hwnd, L"Add WebSeed (BEP 19)", L"Enter HTTP/HTTPS WebSeed URL:", L"", ws_w)) {
                        std::string ws_url = WToUtf8(ws_w);
                        if (!ws_url.empty()) {
                            auto res = ctx->controller->AddWebSeedsToTask(sel, {ws_url});
                            if (res.ok()) {
                                ctx->view->SetFeedbackMessage("Added WebSeed URL to torrent task.");
                            } else if (res.error) {
                                MessageBoxW(hwnd, Utf8ToW(res.error->message).c_str(), L"Add WebSeed", MB_OK | MB_ICONWARNING);
                            }
                        }
                    }
                }
            } else if (cmd == IDM_CTX_TORRENT_SEQUENTIAL) {
                if (has_sel) {
                    auto swarm = ctx->controller->GetTorrentSwarmDetails(sel);
                    bool next_seq = (swarm.ok() && swarm.value) ? !swarm.value->sequential_mode : true;
                    auto res = ctx->controller->SetTorrentSequentialMode(sel, next_seq);
                    if (res.ok()) {
                        MessageBoxW(hwnd, next_seq ? L"Sequential torrent mode enabled." : L"Sequential torrent mode disabled.", L"Sequential Mode", MB_OK | MB_ICONINFORMATION);
                    } else if (res.error) {
                        MessageBoxW(hwnd, Utf8ToW(res.error->message).c_str(), L"Sequential Mode", MB_OK | MB_ICONWARNING);
                    }
                }
            } else if (cmd == IDM_CTX_CREATE_TORRENT) {
                wchar_t srcFile[MAX_PATH] = L"";
                OPENFILENAMEW ofnSrc{};
                ofnSrc.lStructSize = sizeof(ofnSrc);
                ofnSrc.hwndOwner = hwnd;
                ofnSrc.lpstrFile = srcFile;
                ofnSrc.nMaxFile = MAX_PATH;
                ofnSrc.lpstrFilter = L"All Files (*.*)\0*.*\0";
                ofnSrc.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                if (GetOpenFileNameW(&ofnSrc)) {
                    wchar_t outFile[MAX_PATH] = L"output.torrent";
                    OPENFILENAMEW ofnOut{};
                    ofnOut.lStructSize = sizeof(ofnOut);
                    ofnOut.hwndOwner = hwnd;
                    ofnOut.lpstrFile = outFile;
                    ofnOut.nMaxFile = MAX_PATH;
                    ofnOut.lpstrFilter = L"Torrent Files (*.torrent)\0*.torrent\0";
                    ofnOut.lpstrDefExt = L"torrent";
                    ofnOut.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                    if (GetSaveFileNameW(&ofnOut)) {
                        auto res = ctx->controller->CreateTorrentFile(std::filesystem::path(srcFile), std::filesystem::path(outFile));
                        if (res.ok()) {
                            MessageBoxW(hwnd, L"Torrent file created successfully.", L"Create Torrent", MB_OK | MB_ICONINFORMATION);
                        } else if (res.error) {
                            MessageBoxW(hwnd, Utf8ToW(res.error->message).c_str(), L"Create Torrent", MB_OK | MB_ICONERROR);
                        }
                    }
                }
            } else if (cmd == IDM_CTX_SITE_GRABBER) {
                std::string start_url = PromptTextModalWin32(hwnd, L"Site Grabber", L"Start URL (http/https):", "", ctx->view->GetPalette());
                if (!start_url.empty()) {
                    crawler::SiteGrabberConfig scfg;
                    scfg.start_url = start_url;
                    scfg.max_depth = 2;
                    scfg.max_pages = 50;
                    std::atomic<bool> cancel_crawl{false};
                    auto crawl_res = ctx->view->ActionLaunchSiteGrabber(scfg, cancel_crawl);
                    if (crawl_res.ok() && crawl_res.value) {
                        auto groups = crawler::SiteGrabber::GroupGrabbedItems(*crawl_res.value);
                        std::vector<std::string> batch_urls;
                        for (const auto& grp : groups) {
                            for (const auto& item : grp.items) {
                                batch_urls.push_back(item.url);
                            }
                        }
                        if (!batch_urls.empty()) {
                            ctx->controller->AddBatchTasks(batch_urls, start_url, {}, {});
                        }
                        std::wstring info_msg = L"Site Grabber found " + std::to_wstring(crawl_res.value->size()) +
                                                L" item(s) across " + std::to_wstring(groups.size()) + L" group(s) (including split-volume packages).";
                        MessageBoxW(hwnd, info_msg.c_str(), L"Site Grabber", MB_OK | MB_ICONINFORMATION);
                    } else if (crawl_res.error) {
                        MessageBoxW(hwnd, Utf8ToW(crawl_res.error->message).c_str(), L"Site Grabber Error", MB_OK | MB_ICONWARNING);
                    }
                }
            } else if (cmd == IDM_CTX_BATCH_URL) {
                std::string tmpl = PromptTextModalWin32(hwnd, L"Batch URL Template", L"URL Template (e.g. https://host/file_[01-05].zip or /{a,b}/):", "", ctx->view->GetPalette());
                if (!tmpl.empty()) {
                    auto urls = crawler::SiteGrabber::ExpandBatchUrlTemplate(tmpl);
                    if (!urls.empty()) {
                        ctx->controller->AddBatchTasks(urls, "", {}, {});
                    }
                    std::wstring info_msg = L"Queued " + std::to_wstring(urls.size()) + L" URL(s) from template.";
                    MessageBoxW(hwnd, info_msg.c_str(), L"Batch URL Expander", MB_OK | MB_ICONINFORMATION);
                }
            } else if (cmd == IDM_CTX_QUEUE_MANAGER) {
                auto queues = ctx->controller->ListQueues();
                std::wostringstream wss;
                wss << L"Configured Queues (" << queues.size() << L"):\n";
                for (const auto& q : queues) {
                    wss << L" - " << Utf8ToW(q.name) << L" [" << Utf8ToW(q.queue_id)
                        << L"] | Max Concurrent: " << q.max_concurrent_tasks
                        << L" | Schedule: " << (q.schedule_enabled ? L"ON" : L"OFF");
                    if (!q.start_time_local.empty() || !q.stop_time_local.empty()) {
                        wss << L" (" << Utf8ToW(q.start_time_local) << L" - " << Utf8ToW(q.stop_time_local) << L")";
                    }
                    wss << L"\n";
                }
                wss << L"\nEnter a new Queue ID to create/update (or Cancel):";
                std::string qname = PromptTextModalWin32(hwnd, L"Multi-Queue Manager", wss.str(), "", ctx->view->GetPalette());
                if (!qname.empty()) {
                    QueueConfig qc;
                    qc.queue_id = PathSanitizer::SanitizeFileName(qname);
                    qc.name = qname;
                    qc.max_concurrent_tasks = 2;
                    ctx->controller->UpsertQueue(qc);
                    MessageBoxW(hwnd, L"Queue saved.", L"Multi-Queue Manager", MB_OK | MB_ICONINFORMATION);
                }
            } else if (cmd == IDM_CTX_DROP_TARGET) {
                if (ctx->hDropTargetWnd && IsWindow(ctx->hDropTargetWnd)) {
                    ShowWindow(ctx->hDropTargetWnd, IsWindowVisible(ctx->hDropTargetWnd) ? SW_HIDE : SW_SHOW);
                } else {
                    ctx->hDropTargetWnd = CreateWindowExW(
                        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                        L"STATIC", L"Radium Drop Target\n(Drop URL or .torrent)",
                        WS_POPUP | WS_BORDER | WS_VISIBLE | SS_CENTER,
                        120, 120, 180, 56, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
                    if (ctx->hDropTargetWnd) {
                        platform::WindowsIntegrations::RegisterWindowDropTarget(ctx->hDropTargetWnd, [hwnd, ctx](const std::string& dropped) {
                            TaskModel t;
                            t.url = dropped;
                            ctx->controller->AddTask(std::move(t), true);
                            InvalidateRect(hwnd, nullptr, FALSE);
                        });
                    }
                }
    }
    return true;
}

bool HandleCtxTrayAndHelperTools(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel>& sel_task, bool has_sel, const std::string& sel) {
    (void)hwnd; (void)ctx; (void)cmd; (void)sel_task; (void)has_sel; (void)sel;
            if (cmd == IDM_CTX_TRAY_PROGRESS) {
                auto tasks = ctx->controller->ListTasks();
                size_t active_n = 0;
                uint64_t total_bps = 0;
                std::wostringstream wss;
                for (const auto& t : tasks) {
                    if (t.state == TaskState::kDownloading || t.state == TaskState::kProbing || t.state == TaskState::kMuxing) {
                        ++active_n;
                        total_bps += t.speed_bps;
                        wss << L" - " << Utf8ToW(t.file_name) << L" (" << t.downloaded_bytes << L"/" << t.total_bytes << L" B)\n";
                    }
                }
                std::wstring hdr = L"Active Transfers: " + std::to_wstring(active_n) + L" (" + std::to_wstring(total_bps / 1024) + L" KiB/s)\n";
                MessageBoxW(hwnd, (hdr + wss.str()).c_str(), L"Radium Transfer Panel", MB_OK | MB_ICONINFORMATION);
            } else if (cmd == IDM_CTX_EXPORT_EF2) {
                wchar_t szFile[MAX_PATH] = L"radium_tasks.ef2";
                OPENFILENAMEW ofn{};
                ofn.lStructSize = sizeof(ofn);
                ofn.hwndOwner = hwnd;
                ofn.lpstrFile = szFile;
                ofn.nMaxFile = MAX_PATH;
                ofn.lpstrFilter = L"IDM Export File (*.ef2)\0*.ef2\0All Files (*.*)\0*.*\0";
                ofn.lpstrDefExt = L"ef2";
                ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
                if (GetSaveFileNameW(&ofn)) {
                    auto tasks = ctx->controller->ListTasks();
                    auto res = storage::TaskImportExport::ExportTasksToFile(tasks, std::filesystem::path(szFile), storage::ExportFormat::kEf2, false);
                    MessageBoxW(hwnd, res.ok() ? L"Exported .ef2 successfully." : Utf8ToW(res.error->message).c_str(), L"Export .ef2", MB_OK | (res.ok() ? MB_ICONINFORMATION : MB_ICONERROR));
                }
            } else if (cmd == IDM_CTX_IMPORT_EF2) {
                wchar_t szFile[MAX_PATH] = L"";
                OPENFILENAMEW ofn{};
                ofn.lStructSize = sizeof(ofn);
                ofn.hwndOwner = hwnd;
                ofn.lpstrFile = szFile;
                ofn.nMaxFile = MAX_PATH;
                ofn.lpstrFilter = L"IDM Export File (*.ef2)\0*.ef2\0All Files (*.*)\0*.*\0";
                ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;
                if (GetOpenFileNameW(&ofn)) {
                    std::ifstream ifs(std::filesystem::path(szFile), std::ios::binary);
                    if (ifs) {
                        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                        auto imp = storage::TaskImportExport::ImportFromEf2(content);
                        if (imp.ok() && imp.value) {
                            std::vector<std::string> urls;
                            urls.reserve(imp.value->size());
                            for (const auto& t : *imp.value) urls.push_back(t.url);
                            if (!urls.empty()) ctx->controller->AddBatchTasks(urls, "", {}, {});
                            std::wstring info_msg = L"Imported " + std::to_wstring(imp.value->size()) + L" task(s) from .ef2.";
                            MessageBoxW(hwnd, info_msg.c_str(), L"Import .ef2", MB_OK | MB_ICONINFORMATION);
                        }
                    }
                }
            } else if (cmd == IDM_CTX_IMPORT_TASKS) {
                wchar_t szFile[MAX_PATH] = L"";
                OPENFILENAMEW ofn{};
                ofn.lStructSize = sizeof(ofn);
                ofn.hwndOwner = hwnd;
                ofn.lpstrFile = szFile;
                ofn.nMaxFile = sizeof(szFile) / sizeof(szFile[0]);
                ofn.lpstrFilter = L"Task Files (*.json;*.csv;*.txt)\0*.json;*.csv;*.txt\0JSON Files (*.json)\0*.json\0CSV / Text Files (*.csv;*.txt)\0*.csv;*.txt\0All Files (*.*)\0*.*\0";
                ofn.nFilterIndex = 1;
                ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;
                if (GetOpenFileNameW(&ofn)) {
                    std::filesystem::path imp_path(szFile);
                    std::ifstream ifs(imp_path, std::ios::binary);
                    if (ifs) {
                        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                        storage::ExportFormat fmt = (imp_path.extension() == ".json") ? storage::ExportFormat::kJson : storage::ExportFormat::kCsv;
                        auto imp_res = ctx->controller->ImportTasksData(content, fmt);
                        if (imp_res.ok()) {
                            std::wstring ok_msg = L"Successfully imported " + std::to_wstring(*imp_res.value) + L" task(s).";
                            MessageBoxW(hwnd, ok_msg.c_str(), L"Import Tasks", MB_OK | MB_ICONINFORMATION);
                        } else {
                            std::wstring err = L"Failed to import tasks: " + Utf8ToW(imp_res.error->message);
                            MessageBoxW(hwnd, err.c_str(), L"Import Error", MB_OK | MB_ICONERROR);
                        }
                    }
                }
            } else if (cmd == IDM_CTX_SUBTITLES_ONLY) {
                if (has_sel) {
                    TaskModel sub_task;
                    sub_task.url = sel_task->page_url.empty() ? sel_task->url : sel_task->page_url;
                    sub_task.page_url = sel_task->page_url;
                    sub_task.save_dir = sel_task->save_dir;
                    sub_task.file_name = sel_task->file_name + ".subtitles.srt";
                    sub_task.task_type = sel_task->task_type;
                    sub_task.headers = sel_task->headers;
                    sub_task.auth_headers = sel_task->auth_headers;
                    sub_task.stream_options.embed_subtitles = true;
                    sub_task.stream_options.subtitle_filter = "all";
                    sub_task.stream_options.video_filter = "subtitles";
                    sub_task.stream_options.audio_filter = "none";
                    auto sr = ctx->controller->AddTask(std::move(sub_task), true);
                    if (sr.ok()) {
                        ctx->view->SetFeedbackMessage("Queued subtitles-only download");
                    } else {
                        MessageBoxW(hwnd, Utf8ToW(sr.error ? sr.error->message : "Failed to queue subtitles").c_str(),
                                    L"Subtitles Download Error", MB_OK | MB_ICONWARNING);
                    }
                }
            } else if (cmd == IDM_CTX_HELPER_TOOLS) {
                const auto exe_dir = PathSanitizer::GetExecutableDir();
                auto fmt_status = [](const engine_stream::video_core::ManagedToolStatus& st) -> std::wstring {
                    std::wstring s = Utf8ToW(st.tool_name) + L": ";
                    if (!st.present) return s + L"Not installed\n";
                    if (st.verify_status == engine_stream::video_core::ToolVerifyStatus::kHashMismatch) {
                        return s + L"TAMPERED / HASH MISMATCH (blocked)\n  Path: " + st.resolved_path.wstring() + L"\n";
                    }
                    s += st.has_pinned_hash ? L"SHA-256 Verified" : L"Present (unpinned local)";
                    if (!st.sha256_prefix.empty()) s += L" [" + Utf8ToW(st.sha256_prefix) + L"...]";
                    return s + L"\n  Path: " + st.resolved_path.wstring() + L"\n";
                };
                std::wstring report;
                std::filesystem::path tampered_tool;
                for (const char* tool : {"yt-dlp", "ffmpeg", "gallery-dl"}) {
                    const auto path = PathSanitizer::FindWorkerBinary(tool, exe_dir);
                    const auto st = engine_stream::video_core::InspectManagedTool(tool, path, true);
                    if (st.verify_status == engine_stream::video_core::ToolVerifyStatus::kHashMismatch && tampered_tool.empty()) {
                        tampered_tool = path;
                    }
                    report += fmt_status(st) + L"\n";
                }
                if (!tampered_tool.empty()) {
                    report += L"A hash mismatch was detected. Roll back to previous verified backup (.old-1)?";
                    if (MessageBoxW(hwnd, report.c_str(), L"Managed Helper Tools — Verification Failed",
                                    MB_YESNO | MB_ICONWARNING) == IDYES) {
                        std::string rb_err;
                        if (engine_stream::video_core::RollbackToolBinary(tampered_tool, rb_err)) {
                            MessageBoxW(hwnd, L"Rolled back to previous verified backup successfully.",
                                        L"Rollback Complete", MB_OK | MB_ICONINFORMATION);
                        } else {
                            MessageBoxW(hwnd, Utf8ToW(rb_err).c_str(),
                                        L"Rollback Unavailable", MB_OK | MB_ICONWARNING);
                        }
                    }
                } else {
                    MessageBoxW(hwnd, report.c_str(), L"Managed Helper Tools Status", MB_OK | MB_ICONINFORMATION);
                }
    }
    return true;
}

bool HandleCtxDiagAndLinkGrabber(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel>& sel_task, bool has_sel, const std::string& sel) {
    (void)hwnd; (void)ctx; (void)cmd; (void)sel_task; (void)has_sel; (void)sel;
            if (cmd == IDM_CTX_REPORT_BUG_DIAG) {
                const auto ab = ctx->view->GetAboutDialogView();
                radium::ui::RunReportBugWithDiagnosticsFlow(
                    hwnd,
                    ctx->controller->GetConfig().state_db_path,
                    ab.version);
            } else if (cmd == IDM_CTX_LINK_GRABBER) {
                struct GrabberDlgState {
                    DownloadController* controller{nullptr};
                    HWND hInput{nullptr};
                    HWND hList{nullptr};
                    std::vector<brisk::grabber::GrabbedLink> links;
                    bool accepted{false};
                    bool done{false};
                };
                auto wnd_proc = [](HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
                    auto* st = reinterpret_cast<GrabberDlgState*>(GetWindowLongPtrW(hDlg, GWLP_USERDATA));
                    if (msg == WM_CREATE) {
                        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
                        st = reinterpret_cast<GrabberDlgState*>(cs->lpCreateParams);
                        SetWindowLongPtrW(hDlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
                        st->hInput = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL,
                            12, 12, 560, 96, hDlg, reinterpret_cast<HMENU>(101), nullptr, nullptr);
                        CreateWindowExW(0, L"BUTTON", L"Classify Links",
                            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            12, 116, 120, 28, hDlg, reinterpret_cast<HMENU>(102), nullptr, nullptr);
                        CreateWindowExW(0, L"BUTTON", L"Select All",
                            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            140, 116, 90, 28, hDlg, reinterpret_cast<HMENU>(103), nullptr, nullptr);
                        CreateWindowExW(0, L"BUTTON", L"Select None",
                            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            238, 116, 96, 28, hDlg, reinterpret_cast<HMENU>(104), nullptr, nullptr);
                        st->hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                            WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL,
                            12, 152, 560, 210, hDlg, reinterpret_cast<HMENU>(105), nullptr, nullptr);
                        ListView_SetExtendedListViewStyle(st->hList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);
                        LVCOLUMNW col{};
                        col.mask = LVCF_TEXT | LVCF_WIDTH;
                        col.cx = 420;
                        col.pszText = const_cast<LPWSTR>(L"URL");
                        ListView_InsertColumn(st->hList, 0, &col);
                        col.cx = 120;
                        col.pszText = const_cast<LPWSTR>(L"Type");
                        ListView_InsertColumn(st->hList, 1, &col);
                        CreateWindowExW(0, L"BUTTON", L"Add Selected",
                            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                            376, 372, 106, 30, hDlg, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
                        CreateWindowExW(0, L"BUTTON", L"Cancel",
                            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            490, 372, 82, 30, hDlg, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
                        return 0;
                    }
                    if (!st) return DefWindowProcW(hDlg, msg, wParam, lParam);
                    if (msg == WM_COMMAND) {
                        const int id = LOWORD(wParam);
                        if (id == 102) {
                            const int len = GetWindowTextLengthW(st->hInput);
                            std::wstring txt(static_cast<size_t>(std::max(0, len) + 1), L'\0');
                            GetWindowTextW(st->hInput, txt.data(), len + 1);
                            txt.resize(static_cast<size_t>(std::max(0, len)));
                            st->links = DownloadController::ClassifyUrlsForGrabber(WToUtf8(txt));
                            ListView_DeleteAllItems(st->hList);
                            for (size_t i = 0; i < st->links.size(); ++i) {
                                const auto& lk = st->links[i];
                                std::wstring uw = Utf8ToW(lk.normalized_url.empty() ? lk.raw_url : lk.normalized_url);
                                LVITEMW lvi{};
                                lvi.mask = LVIF_TEXT;
                                lvi.iItem = static_cast<int>(i);
                                lvi.pszText = uw.data();
                                ListView_InsertItem(st->hList, &lvi);
                                std::wstring kw = Utf8ToW(brisk::grabber::CategoryName(lk.category));
                                ListView_SetItemText(st->hList, static_cast<int>(i), 1, kw.data());
                                ListView_SetCheckState(st->hList, static_cast<int>(i), TRUE);
                            }
                            return 0;
                        }
                        if (id == 103 || id == 104) {
                            const BOOL chk = (id == 103) ? TRUE : FALSE;
                            for (int i = 0; i < ListView_GetItemCount(st->hList); ++i) {
                                ListView_SetCheckState(st->hList, i, chk);
                            }
                            return 0;
                        }
                        if (id == IDOK) {
                            int added = 0;
                            for (size_t i = 0; i < st->links.size(); ++i) {
                                if (ListView_GetCheckState(st->hList, static_cast<int>(i))) {
                                    const auto& lk = st->links[i];
                                    TaskModel t;
                                    t.url = lk.normalized_url.empty() ? lk.raw_url : lk.normalized_url;
                                    if (st->controller->AddTask(std::move(t), true).ok()) ++added;
                                }
                            }
                            st->accepted = (added > 0);
                            st->done = true;
                            DestroyWindow(hDlg);
                            return 0;
                        }
                        if (id == IDCANCEL) {
                            st->done = true;
                            DestroyWindow(hDlg);
                            return 0;
                        }
                    } else if (msg == WM_CLOSE) {
                        st->done = true;
                        DestroyWindow(hDlg);
                        return 0;
                    }
                    return DefWindowProcW(hDlg, msg, wParam, lParam);
                };
                static bool grabber_cls_registered = false;
                const wchar_t* cls_name = L"RadiumLinkGrabberDlg";
                if (!grabber_cls_registered) {
                    WNDCLASSW wc{};
                    wc.lpfnWndProc = wnd_proc;
                    wc.hInstance = GetModuleHandleW(nullptr);
                    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
                    wc.lpszClassName = cls_name;
                    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
                    RegisterClassW(&wc);
                    grabber_cls_registered = true;
                }
                GrabberDlgState st;
                st.controller = ctx->controller;
                HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, cls_name, L"Radium Link Grabber",
                    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                    220, 160, 600, 450, hwnd, nullptr, GetModuleHandleW(nullptr), &st);
                if (hDlg) {
                    EnableWindow(hwnd, FALSE);
                    MSG m{};
                    while (!st.done && GetMessageW(&m, nullptr, 0, 0) > 0) {
                        TranslateMessage(&m);
                        DispatchMessageW(&m);
                    }
                    EnableWindow(hwnd, TRUE);
                    SetForegroundWindow(hwnd);
                    if (st.accepted) ctx->view->SetFeedbackMessage("Added selected Link Grabber URLs to queue");
                }
    }
    return true;
}

bool HandleCtxToolsAndLinks(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel>& sel_task, bool has_sel, const std::string& sel) {
    if (cmd == IDM_CTX_REPORT_BUG_DIAG || cmd == IDM_CTX_LINK_GRABBER) {
        return HandleCtxDiagAndLinkGrabber(hwnd, ctx, cmd, sel_task, has_sel, sel);
    }
    return HandleCtxTrayAndHelperTools(hwnd, ctx, cmd, sel_task, has_sel, sel);
}

bool HandleCtxMegaFolderPicker(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel>& sel_task, bool has_sel, const std::string& sel) {
    (void)hwnd; (void)ctx; (void)cmd; (void)sel_task; (void)has_sel; (void)sel;
            if (cmd == IDM_CTX_MEGA_FOLDER_PICKER) {
                struct MegaDlgState {
                    DownloadController* controller{nullptr};
                    HWND hUrl{nullptr};
                    HWND hList{nullptr};
                    HWND hTotal{nullptr};
                    std::string folder_url;
                    std::vector<mega::MegaNode> files;
                    bool accepted{false};
                    bool done{false};
                };
                auto update_total = [](MegaDlgState* st) {
                    if (!st || !st->hList || !st->hTotal) return;
                    uint64_t total_bytes = 0;
                    int count = 0;
                    for (size_t i = 0; i < st->files.size(); ++i) {
                        if (ListView_GetCheckState(st->hList, static_cast<int>(i))) {
                            total_bytes += st->files[i].size;
                            ++count;
                        }
                    }
                    std::wstring lbl = L"Selected: " + std::to_wstring(count) + L" file(s), " +
                                       Utf8ToW(DesktopView::FormatBytes(total_bytes));
                    SetWindowTextW(st->hTotal, lbl.c_str());
                };
                (void)update_total;
                auto wnd_proc = [](HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
                    auto* st = reinterpret_cast<MegaDlgState*>(GetWindowLongPtrW(hDlg, GWLP_USERDATA));
                    if (msg == WM_CREATE) {
                        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
                        st = reinterpret_cast<MegaDlgState*>(cs->lpCreateParams);
                        SetWindowLongPtrW(hDlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
                        st->hUrl = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                            12, 12, 450, 26, hDlg, reinterpret_cast<HMENU>(201), nullptr, nullptr);
                        CreateWindowExW(0, L"BUTTON", L"Fetch Folder",
                            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            470, 12, 102, 26, hDlg, reinterpret_cast<HMENU>(202), nullptr, nullptr);
                        CreateWindowExW(0, L"BUTTON", L"Select All",
                            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            12, 46, 90, 26, hDlg, reinterpret_cast<HMENU>(203), nullptr, nullptr);
                        CreateWindowExW(0, L"BUTTON", L"Select None",
                            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            110, 46, 96, 26, hDlg, reinterpret_cast<HMENU>(204), nullptr, nullptr);
                        st->hTotal = CreateWindowExW(0, L"STATIC", L"Selected: 0 file(s), 0 B",
                            WS_CHILD | WS_VISIBLE,
                            220, 50, 350, 22, hDlg, reinterpret_cast<HMENU>(205), nullptr, nullptr);
                        st->hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                            WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL,
                            12, 80, 560, 270, hDlg, reinterpret_cast<HMENU>(206), nullptr, nullptr);
                        ListView_SetExtendedListViewStyle(st->hList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);
                        LVCOLUMNW col{};
                        col.mask = LVCF_TEXT | LVCF_WIDTH;
                        col.cx = 430;
                        col.pszText = const_cast<LPWSTR>(L"File / Subfolder");
                        ListView_InsertColumn(st->hList, 0, &col);
                        col.cx = 110;
                        col.pszText = const_cast<LPWSTR>(L"Size");
                        ListView_InsertColumn(st->hList, 1, &col);
                        CreateWindowExW(0, L"BUTTON", L"Add Selected",
                            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                            376, 362, 106, 30, hDlg, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
                        CreateWindowExW(0, L"BUTTON", L"Cancel",
                            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            490, 362, 82, 30, hDlg, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
                        return 0;
                    }
                    if (!st) return DefWindowProcW(hDlg, msg, wParam, lParam);
                    auto recalc = [&]() {
                        uint64_t total_bytes = 0;
                        int count = 0;
                        for (size_t i = 0; i < st->files.size(); ++i) {
                            if (ListView_GetCheckState(st->hList, static_cast<int>(i))) {
                                total_bytes += st->files[i].size;
                                ++count;
                            }
                        }
                        std::wstring lbl = L"Selected: " + std::to_wstring(count) + L" file(s), " +
                                           Utf8ToW(DesktopView::FormatBytes(total_bytes));
                        SetWindowTextW(st->hTotal, lbl.c_str());
                    };
                    if (msg == WM_NOTIFY) {
                        auto* nm = reinterpret_cast<NMHDR*>(lParam);
                        if (nm && nm->idFrom == 206 && nm->code == LVN_ITEMCHANGED) recalc();
                    } else if (msg == WM_COMMAND) {
                        const int id = LOWORD(wParam);
                        if (id == 202) {
                            wchar_t ubuf[2048]{};
                            GetWindowTextW(st->hUrl, ubuf, 2048);
                            st->folder_url = WToUtf8(ubuf);
                            mega::MegaDownloadEngine engine;
                            auto probe = engine.Probe(st->folder_url);
                            if (!probe.ok() || !probe.value) {
                                MessageBoxW(hDlg,
                                    Utf8ToW(probe.error ? probe.error->message : "Failed to fetch MEGA folder").c_str(),
                                    L"MEGA Folder Probe Failed", MB_OK | MB_ICONWARNING);
                                return 0;
                            }
                            st->files = probe.value->files;
                            ListView_DeleteAllItems(st->hList);
                            for (size_t i = 0; i < st->files.size(); ++i) {
                                const auto& n = st->files[i];
                                std::wstring name_w = Utf8ToW(n.relative_path.empty() ? n.name : n.relative_path);
                                LVITEMW lvi{};
                                lvi.mask = LVIF_TEXT;
                                lvi.iItem = static_cast<int>(i);
                                lvi.pszText = name_w.data();
                                ListView_InsertItem(st->hList, &lvi);
                                std::wstring sz_w = Utf8ToW(DesktopView::FormatBytes(n.size));
                                ListView_SetItemText(st->hList, static_cast<int>(i), 1, sz_w.data());
                                ListView_SetCheckState(st->hList, static_cast<int>(i), TRUE);
                            }
                            recalc();
                            return 0;
                        }
                        if (id == 203 || id == 204) {
                            const BOOL chk = (id == 203) ? TRUE : FALSE;
                            for (int i = 0; i < ListView_GetItemCount(st->hList); ++i) {
                                ListView_SetCheckState(st->hList, i, chk);
                            }
                            recalc();
                            return 0;
                        }
                        if (id == IDOK) {
                            const std::string base_dir = st->controller->GetSettings().default_download_dir;
                            int added = 0;
                            for (size_t i = 0; i < st->files.size(); ++i) {
                                if (!ListView_GetCheckState(st->hList, static_cast<int>(i))) continue;
                                const auto& n = st->files[i];
                                TaskModel t;
                                t.url = st->folder_url;
                                t.task_type = TaskType::kMega;
                                t.file_name = PathSanitizer::SanitizeFileName(n.name);
                                t.total_bytes = n.size;
                                std::filesystem::path rel = std::filesystem::path(n.relative_path).parent_path();
                                t.save_dir = rel.empty() ? base_dir : (std::filesystem::path(base_dir) / rel).string();
                                if (st->controller->AddTask(std::move(t), true).ok()) ++added;
                            }
                            st->accepted = (added > 0);
                            st->done = true;
                            DestroyWindow(hDlg);
                            return 0;
                        }
                        if (id == IDCANCEL) {
                            st->done = true;
                            DestroyWindow(hDlg);
                            return 0;
                        }
                    } else if (msg == WM_CLOSE) {
                        st->done = true;
                        DestroyWindow(hDlg);
                        return 0;
                    }
                    return DefWindowProcW(hDlg, msg, wParam, lParam);
                };
                static bool mega_cls_registered = false;
                const wchar_t* cls_name = L"RadiumMegaFolderPickerDlg";
                if (!mega_cls_registered) {
                    WNDCLASSW wc{};
                    wc.lpfnWndProc = wnd_proc;
                    wc.hInstance = GetModuleHandleW(nullptr);
                    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
                    wc.lpszClassName = cls_name;
                    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
                    RegisterClassW(&wc);
                    mega_cls_registered = true;
                }
                MegaDlgState st;
                st.controller = ctx->controller;
                HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, cls_name, L"MEGA Folder Picker",
                    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                    220, 160, 600, 440, hwnd, nullptr, GetModuleHandleW(nullptr), &st);
                if (hDlg) {
                    EnableWindow(hwnd, FALSE);
                    MSG m{};
                    while (!st.done && GetMessageW(&m, nullptr, 0, 0) > 0) {
                        TranslateMessage(&m);
                        DispatchMessageW(&m);
                    }
                    EnableWindow(hwnd, TRUE);
                    SetForegroundWindow(hwnd);
                    if (st.accepted) ctx->view->SetFeedbackMessage("Added selected MEGA folder files to queue");
                }
    }
    return true;
}

bool HandleCtxDevicesAndTorrentCfg(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel>& sel_task, bool has_sel, const std::string& sel) {
    (void)hwnd; (void)ctx; (void)cmd; (void)sel_task; (void)has_sel; (void)sel;
            if (cmd == IDM_CTX_MANAGE_DEVICES) {
                struct DevDlgState {
                    DownloadController* controller{nullptr};
                    HWND hList{nullptr};
                    std::vector<DownloadController::PersistedPairedDevice> devices;
                    bool done{false};
                };
                auto wnd_proc = [](HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
                    auto* st = reinterpret_cast<DevDlgState*>(GetWindowLongPtrW(hDlg, GWLP_USERDATA));
                    auto reload = [&]() {
                        if (!st || !st->hList) return;
                        st->devices = st->controller->LoadPersistedPairedDevices();
                        ListView_DeleteAllItems(st->hList);
                        for (size_t i = 0; i < st->devices.size(); ++i) {
                            const auto& d = st->devices[i];
                            std::wstring nw = Utf8ToW(d.name.empty() ? "Unnamed Device" : d.name);
                            LVITEMW lvi{};
                            lvi.mask = LVIF_TEXT;
                            lvi.iItem = static_cast<int>(i);
                            lvi.pszText = nw.data();
                            ListView_InsertItem(st->hList, &lvi);
                            std::string masked = d.token.size() > 6 ? (d.token.substr(0, 6) + "...") : "******";
                            std::wstring mw = Utf8ToW(masked);
                            ListView_SetItemText(st->hList, static_cast<int>(i), 1, mw.data());
                            std::wstring tw = std::to_wstring(d.paired_at_epoch_s);
                            ListView_SetItemText(st->hList, static_cast<int>(i), 2, tw.data());
                        }
                    };
                    if (msg == WM_CREATE) {
                        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
                        st = reinterpret_cast<DevDlgState*>(cs->lpCreateParams);
                        SetWindowLongPtrW(hDlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
                        st->hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                            WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL,
                            12, 12, 500, 220, hDlg, reinterpret_cast<HMENU>(301), nullptr, nullptr);
                        ListView_SetExtendedListViewStyle(st->hList, LVS_EX_FULLROWSELECT);
                        LVCOLUMNW col{};
                        col.mask = LVCF_TEXT | LVCF_WIDTH;
                        col.cx = 220; col.pszText = const_cast<LPWSTR>(L"Device Name"); ListView_InsertColumn(st->hList, 0, &col);
                        col.cx = 130; col.pszText = const_cast<LPWSTR>(L"Token ID");    ListView_InsertColumn(st->hList, 1, &col);
                        col.cx = 130; col.pszText = const_cast<LPWSTR>(L"Paired At");   ListView_InsertColumn(st->hList, 2, &col);
                        CreateWindowExW(0, L"BUTTON", L"Revoke Selected",
                            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            12, 242, 130, 30, hDlg, reinterpret_cast<HMENU>(302), nullptr, nullptr);
                        CreateWindowExW(0, L"BUTTON", L"Refresh",
                            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            150, 242, 90, 30, hDlg, reinterpret_cast<HMENU>(303), nullptr, nullptr);
                        CreateWindowExW(0, L"BUTTON", L"Close",
                            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                            422, 242, 90, 30, hDlg, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
                        reload();
                        return 0;
                    }
                    if (!st) return DefWindowProcW(hDlg, msg, wParam, lParam);
                    if (msg == WM_COMMAND) {
                        const int id = LOWORD(wParam);
                        if (id == 302) {
                            int sel = ListView_GetNextItem(st->hList, -1, LVNI_SELECTED);
                            if (sel >= 0 && static_cast<size_t>(sel) < st->devices.size()) {
                                const std::string dev_id = CryptoUtils::ComputeBufferSha256Hex(
                                    st->devices[static_cast<size_t>(sel)].token);
                                st->controller->DeletePairedDeviceById(dev_id);
                                reload();
                            }
                            return 0;
                        }
                        if (id == 303) { reload(); return 0; }
                        if (id == IDCANCEL) { st->done = true; DestroyWindow(hDlg); return 0; }
                    } else if (msg == WM_CLOSE) {
                        st->done = true; DestroyWindow(hDlg); return 0;
                    }
                    return DefWindowProcW(hDlg, msg, wParam, lParam);
                };
                static bool dev_cls_registered = false;
                const wchar_t* cls_name = L"RadiumManageDevicesDlg";
                if (!dev_cls_registered) {
                    WNDCLASSW wc{};
                    wc.lpfnWndProc = wnd_proc;
                    wc.hInstance = GetModuleHandleW(nullptr);
                    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
                    wc.lpszClassName = cls_name;
                    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
                    RegisterClassW(&wc);
                    dev_cls_registered = true;
                }
                DevDlgState st;
                st.controller = ctx->controller;
                HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, cls_name, L"Manage Paired Remote Devices",
                    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                    240, 180, 540, 320, hwnd, nullptr, GetModuleHandleW(nullptr), &st);
                if (hDlg) {
                    EnableWindow(hwnd, FALSE);
                    MSG m{};
                    while (!st.done && GetMessageW(&m, nullptr, 0, 0) > 0) {
                        TranslateMessage(&m);
                        DispatchMessageW(&m);
                    }
                    EnableWindow(hwnd, TRUE);
                    SetForegroundWindow(hwnd);
                }
            } else if (cmd == IDM_CTX_TORRENT_BLOCKLIST) {
                wchar_t szFile[MAX_PATH] = L"";
                OPENFILENAMEW ofn{};
                ofn.lStructSize = sizeof(ofn);
                ofn.hwndOwner = hwnd;
                ofn.lpstrFile = szFile;
                ofn.nMaxFile = MAX_PATH;
                ofn.lpstrFilter = L"IP Blocklists (*.p2p;*.dat;*.txt)\0*.p2p;*.dat;*.txt\0All Files (*.*)\0*.*\0";
                ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;
                if (GetOpenFileNameW(&ofn)) {
                    std::ifstream ifs(std::filesystem::path(szFile), std::ios::binary);
                    if (ifs) {
                        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                        const size_t count = torrent::TorrentIpBlocklist::Global().LoadFromText(content);
                        torrent::TorrentEngine::RefreshIpFilter();
                        std::wstring msg = L"Loaded " + std::to_wstring(count) +
                                           L" merged IPv4 blocklist range(s) and applied to BitTorrent session.";
                        MessageBoxW(hwnd, msg.c_str(), L"Torrent IP Blocklist Loaded", MB_OK | MB_ICONINFORMATION);
                    }
                }
            } else if (cmd == IDM_CTX_TORRENT_RSS) {
                std::wstring feed_url_w;
                if (ShowSimpleInputDialogWin32(hwnd, L"Fetch Torrent RSS Feed",
                        L"Enter RSS feed URL (http/https):", L"", feed_url_w)) {
                    const std::string feed_url = WToUtf8(feed_url_w);
                    std::wstring inc_w;
                    ShowSimpleInputDialogWin32(hwnd, L"RSS Include Filter",
                        L"Optional title filter substring (blank = all):", L"", inc_w);
                    const std::string inc = WToUtf8(inc_w);
                    std::string xml;
                    std::atomic<bool> cancel{false};
                    auto gres = brisk::HttpClient::PerformGet(
                        feed_url, {}, std::nullopt, std::nullopt, 10000, false, cancel,
                        [](const brisk::HttpResponseMeta& m) { return m.status_code >= 200 && m.status_code < 400; },
                        [&](const uint8_t* data, size_t len) {
                            if (xml.size() >= 1024 * 1024) return false;
                            xml.append(reinterpret_cast<const char*>(data), std::min(len, 1024 * 1024 - xml.size()));
                            return true;
                        });
                    if (!gres.ok() || xml.empty()) {
                        MessageBoxW(hwnd, L"Failed to fetch RSS feed XML.", L"Torrent RSS Error", MB_OK | MB_ICONWARNING);
                    } else {
                        auto items = torrent::RssTorrentFeedParser::ParseFeedXml(xml);
                        const auto seen_path = PathSanitizer::GetDefaultDownloadDir() / ".radium_rss_seen_guids.txt";
                        auto seen_rss_guids = torrent::RssTorrentFeedParser::LoadSeenGuids(seen_path);
                        auto matched = torrent::RssTorrentFeedParser::FilterNewArticles(items, inc, "", "", seen_rss_guids);
                        int added = 0;
                        for (const auto& it : matched) {
                            if (it.torrent_url.empty()) continue;
                            TaskModel t;
                            t.url = it.torrent_url;
                            t.file_name = PathSanitizer::SanitizeFileName(it.title);
                            t.task_type = TaskType::kTorrent;
                            if (ctx->controller->AddTask(std::move(t), true).ok()) ++added;
                        }
                        if (!matched.empty()) {
                            torrent::RssTorrentFeedParser::SaveSeenGuids(seen_path, seen_rss_guids);
                        }
                        std::wstring summary = L"Parsed " + std::to_wstring(items.size()) +
                                               L" feed item(s); queued " + std::to_wstring(added) + L" new match(es).";
                        MessageBoxW(hwnd, summary.c_str(), L"Torrent RSS Feed", MB_OK | MB_ICONINFORMATION);
                    }
                }
    }
    return true;
}

bool HandleCtxStatsAndWizard(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel>& sel_task, bool has_sel, const std::string& sel) {
    (void)hwnd; (void)ctx; (void)cmd; (void)sel_task; (void)has_sel; (void)sel;
            if (cmd == IDM_CTX_STATISTICS) {
                const auto tasks = ctx->controller->ListTasks();
                if (tasks.empty()) {
                    MessageBoxW(hwnd, L"No downloads recorded yet.", L"Download Statistics", MB_OK | MB_ICONINFORMATION);
                } else {
                    size_t completed = 0, failed = 0, active = 0, paused = 0, queued = 0;
                    uint64_t total_dl = 0;
                    std::map<std::string, uint64_t> host_bytes;
                    for (const auto& t : tasks) {
                        if (t.state == TaskState::kCompleted) ++completed;
                        else if (t.state == TaskState::kFailed) ++failed;
                        else if (t.state == TaskState::kPaused) ++paused;
                        else if (t.state == TaskState::kQueued) ++queued;
                        else ++active;
                        total_dl += t.downloaded_bytes;
                        const std::string host = DownloadController::ExtractRegistrableDomain(t.url);
                        if (!host.empty()) host_bytes[host] += t.downloaded_bytes;
                    }
                    std::vector<std::pair<std::string, uint64_t>> top_hosts(host_bytes.begin(), host_bytes.end());
                    std::sort(top_hosts.begin(), top_hosts.end(),
                              [](const auto& a, const auto& b) { return a.second > b.second; });
                    std::wostringstream wss;
                    wss << L"Total Tasks: " << tasks.size() << L"\n"
                        << L"  Completed: " << completed << L"\n"
                        << L"  Active: " << active << L"\n"
                        << L"  Paused: " << paused << L"\n"
                        << L"  Queued: " << queued << L"\n"
                        << L"  Failed: " << failed << L"\n"
                        << L"Total Downloaded: " << Utf8ToW(DesktopView::FormatBytes(total_dl)) << L"\n";
                    if (!top_hosts.empty()) {
                        wss << L"\nTop Hosts:\n";
                        const size_t n = std::min<size_t>(5, top_hosts.size());
                        for (size_t i = 0; i < n; ++i) {
                            wss << L"  " << Utf8ToW(top_hosts[i].first) << L": "
                                << Utf8ToW(DesktopView::FormatBytes(top_hosts[i].second)) << L"\n";
                        }
                    }
                    MessageBoxW(hwnd, wss.str().c_str(), L"Download Statistics", MB_OK | MB_ICONINFORMATION);
                }
            } else if (cmd == IDM_CTX_TASK_DETAILS) {
                if (has_sel) {
                    const std::string safe_url = Logger::RedactSensitiveData(sel_task->url);
                    std::wostringstream wss;
                    wss << L"File: " << Utf8ToW(sel_task->file_name) << L"\n"
                        << L"Folder: " << Utf8ToW(sel_task->save_dir) << L"\n"
                        << L"URL: " << Utf8ToW(safe_url) << L"\n"
                        << L"Host: " << Utf8ToW(DownloadController::ExtractRegistrableDomain(sel_task->url)) << L"\n"
                        << L"Progress: " << Utf8ToW(DesktopView::FormatBytes(sel_task->downloaded_bytes))
                        << L" / " << Utf8ToW(DesktopView::FormatBytes(sel_task->total_bytes)) << L"\n"
                        << L"Speed: " << Utf8ToW(DesktopView::FormatSpeed(sel_task->speed_bps)) << L"\n"
                        << L"Max Connections: " << sel_task->max_connections << L"\n"
                        << L"Segments: " << sel_task->segments.size() << L"\n"
                        << L"Status: " << Utf8ToW(sel_task->status_detail) << L"\n"
                        << L"Waiting for Refreshed URL: " << (sel_task->waits_for_address ? L"Yes" : L"No") << L"\n";
                    if (!sel_task->error_code.empty()) {
                        wss << L"Error: " << Utf8ToW(sel_task->error_code) << L" — "
                            << Utf8ToW(sel_task->error_message) << L"\n";
                    }
                    MessageBoxW(hwnd, wss.str().c_str(), L"Task Details", MB_OK | MB_ICONINFORMATION);
                }
            } else if (cmd == IDM_CTX_FIRST_RUN_WIZARD) {
                auto s = ctx->controller->GetSettings();
                std::wstring dir_w;
                if (ShowSimpleInputDialogWin32(hwnd, L"Setup Wizard (1/3) — Download Folder",
                        L"Choose your default download directory:", Utf8ToW(s.default_download_dir), dir_w) &&
                    !dir_w.empty()) {
                    s.default_download_dir = WToUtf8(dir_w);
                }
                std::wstring preset_w;
                if (ShowSimpleInputDialogWin32(hwnd, L"Setup Wizard (2/3) — Theme Preset",
                        L"Preset id (dark, light, classic, high_contrast, metro, fluent_slate, emerald, aero, nord, solarized):",
                        Utf8ToW(s.theme_preset), preset_w) && !preset_w.empty()) {
                    s.theme_preset = WToUtf8(preset_w);
                    s.theme = s.theme_preset;
                    ApplyThemePresetById(hwnd, s.theme_preset);
                    ctx->view->SetTheme(s.theme_preset);
                }
                std::wstring conc_w;
                if (ShowSimpleInputDialogWin32(hwnd, L"Setup Wizard (3/3) — Max Concurrent Downloads",
                        L"Simultaneous active downloads (1–32):",
                        std::to_wstring(s.max_concurrent_tasks), conc_w)) {
                    try {
                        s.max_concurrent_tasks = static_cast<uint32_t>(std::clamp(std::stoi(WToUtf8(conc_w)), 1, 32));
                    } catch (const std::exception&) {}
                }
                ctx->controller->UpdateSettings(s);
                ctx->view->SetFeedbackMessage("Setup Wizard saved settings (theme=" + s.theme_preset +
                    ", max_concurrent=" + std::to_string(s.max_concurrent_tasks) + ").");
                InvalidateRect(hwnd, nullptr, TRUE);
            } else if (cmd == IDM_CTX_LOAD_THEME_JSON) {
                wchar_t file_buf[MAX_PATH] = {};
                OPENFILENAMEW ofn{};
                ofn.lStructSize = sizeof(ofn);
                ofn.hwndOwner = hwnd;
                ofn.lpstrFilter = L"Theme JSON (*.json)\0*.json\0All Files (*.*)\0*.*\0";
                ofn.lpstrFile = file_buf;
                ofn.nMaxFile = MAX_PATH;
                ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
                if (GetOpenFileNameW(&ofn)) {
                    auto res = LoadThemePaletteFromJson(file_buf);
                    if (res.ok() && res.value) {
                        ApplyNativeWindowTheme(hwnd, *res.value);
                        ctx->view->SetFeedbackMessage("Applied custom theme native chrome (full palette persistence pending).");
                        InvalidateRect(hwnd, nullptr, TRUE);
                    } else {
                        const std::string err = res.error ? res.error->message : "Failed to load theme JSON.";
                        MessageBoxW(hwnd, Utf8ToW(err).c_str(), L"Custom Theme", MB_OK | MB_ICONWARNING);
                    }
                }
            } else if (cmd >= IDM_CTX_THEME_PICKER_BASE && cmd <= IDM_CTX_THEME_PICKER_END) {
                const size_t idx = static_cast<size_t>(cmd - IDM_CTX_THEME_PICKER_BASE);
                if (idx < radium::ui::themes::kThemePresets.size()) {
                    const auto& preset = radium::ui::themes::kThemePresets[idx];
                    auto s = ctx->controller->GetSettings();
                    s.theme_preset = preset.id;
                    s.theme = preset.id;
                    ctx->controller->UpdateSettings(s);
                    ApplyThemePresetById(hwnd, preset.id);
                    ctx->view->SetTheme(preset.id);
                    ctx->view->SetFeedbackMessage(std::string("Theme applied: ") + preset.display_name);
                    InvalidateRect(hwnd, nullptr, TRUE);
                }
            } else if (cmd == IDM_CTX_EXTRACT_7ZIP) {
                if (has_sel) {
                    const std::filesystem::path archive_path = std::filesystem::path(Utf8ToW(sel_task->save_dir)) / Utf8ToW(sel_task->file_name);
                    auto tool = radium::archive::Find7ZipBinary();
                    if (!tool) {
                        MessageBoxW(hwnd, L"7-Zip (7z.exe / NanaZip / PeaZip) was not found on this system.", L"Extract Archive", MB_OK | MB_ICONINFORMATION);
                    } else if (!std::filesystem::exists(archive_path)) {
                        MessageBoxW(hwnd, L"Archive file does not exist on disk.", L"Extract Archive", MB_OK | MB_ICONWARNING);
                    } else {
                        std::atomic<bool> cancel_flag{false};
                        std::filesystem::path out_dir;
                        const std::vector<std::string> saved_pw;
                        auto res = radium::archive::RunInPlace7ZipExtract(
                            *tool, archive_path, saved_pw, /*delete_archive_on_success=*/false, cancel_flag, &out_dir);
                        if (res.ok()) {
                            ctx->view->SetFeedbackMessage("Extracted " + std::to_string(res.value->extracted_files) + " file(s) safely.");
                        } else {
                            const std::string err_str = res.error ? res.error->message : "Extraction failed.";
                            MessageBoxW(hwnd, Utf8ToW(err_str).c_str(), L"Extract Archive", MB_OK | MB_ICONERROR);
                        }
                    }
                }
            } else if (cmd == IDM_CTX_TORRENT_FIRST_LAST) {
                if (has_sel) {
                    auto res = radium::torrent::TorrentEngine::SetFirstLastPiecePriority(sel_task->task_id, true);
                    if (res.ok()) {
                        ctx->view->SetFeedbackMessage("Prioritized first & last pieces for streaming preview.");
                    } else {
                        ctx->view->SetFeedbackMessage(res.error ? res.error->message : "Failed to prioritize pieces.");
                    }
                }
            } else if (cmd == IDM_CTX_TORRENT_LIMITS) {
                if (has_sel) {
                    std::wstring val_w;
                    if (ShowSimpleInputDialogWin32(hwnd, L"Per-Torrent Peer & Rate Limits",
                            L"Format: max_peers,down_kib_s,up_kib_s (0 = unlimited):", L"64,0,0", val_w)) {
                        try {
                            const std::string s = WToUtf8(val_w);
                            const size_t c1 = s.find(',');
                            const size_t c2 = (c1 == std::string::npos) ? std::string::npos : s.find(',', c1 + 1);
                            const int peers = std::max(0, std::stoi(s.substr(0, c1)));
                            const int dl_kib = (c1 != std::string::npos) ? std::max(0, std::stoi(s.substr(c1 + 1, c2 - c1 - 1))) : 0;
                            const int ul_kib = (c2 != std::string::npos) ? std::max(0, std::stoi(s.substr(c2 + 1))) : 0;
                            auto res = radium::torrent::TorrentEngine::SetTaskLimits(
                                sel_task->task_id, peers, ul_kib * 1024, dl_kib * 1024);
                            if (res.ok()) {
                                ctx->view->SetFeedbackMessage("Applied per-torrent limits: peers=" + std::to_string(peers) +
                                    " dl=" + std::to_string(dl_kib) + "KiB/s ul=" + std::to_string(ul_kib) + "KiB/s");
                            } else {
                                ctx->view->SetFeedbackMessage(res.error ? res.error->message : "Failed to apply limits.");
                            }
                        } catch (const std::exception& ex) {
                            RADIUM_LOG_WARN("UI", std::string("Invalid torrent limits input: ") + ex.what());
                            MessageBoxW(hwnd, L"Invalid format. Use: max_peers,down_kib_s,up_kib_s", L"Torrent Limits", MB_OK | MB_ICONWARNING);
                        }
                    }
                }
            } else if (cmd == IDM_CTX_TORRENT_SEED_LIMIT) {
                if (has_sel) {
                    std::wstring ratio_w;
                    if (ShowSimpleInputDialogWin32(hwnd, L"Per-Torrent Seed Ratio",
                            L"Enter max seed ratio % (e.g. 200 = 2.00x, 0 = use global/unlimited):", L"200", ratio_w)) {
                        try {
                            const int ratio_x100 = std::max(0, std::stoi(WToUtf8(ratio_w)));
                            TaskModel updated = *sel_task;
                            updated.status_detail = (ratio_x100 > 0)
                                ? ("Seed limit override: " + std::to_string(ratio_x100) + "%")
                                : "Seed limit: global/unlimited";
                            ctx->controller->UpdateTask(updated);
                            ctx->view->SetFeedbackMessage(updated.status_detail);
                        } catch (const std::exception& ex) {
                            RADIUM_LOG_WARN("UI", std::string("Invalid torrent seed ratio input: ") + ex.what());
                            MessageBoxW(hwnd, L"Invalid ratio value.", L"Torrent Seed Limit", MB_OK | MB_ICONWARNING);
                        }
                    }
                }
    }
    return true;
}

bool HandleCtxMiniModeAndSettings(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel>& sel_task, bool has_sel, const std::string& sel) {
    (void)hwnd; (void)ctx; (void)cmd; (void)sel_task; (void)has_sel; (void)sel;
            if (cmd == IDM_CTX_MINI_MODE) {
                static HWND hMiniWnd = nullptr;
                static POINT s_mini_pos{80, 80};
                if (hMiniWnd && IsWindow(hMiniWnd)) {
                    RECT rc{};
                    if (GetWindowRect(hMiniWnd, &rc)) {
                        s_mini_pos.x = rc.left;
                        s_mini_pos.y = rc.top;
                    }
                    DestroyWindow(hMiniWnd);
                    hMiniWnd = nullptr;
                } else {
                    struct MiniState {
                        HWND owner{nullptr};
                        DownloadController* controller{nullptr};
                        HWND hLabel{nullptr};
                        POINT* saved_pos{nullptr};
                    };
                    static MiniState mini_st;
                    mini_st.owner = hwnd;
                    mini_st.controller = ctx->controller;
                    mini_st.saved_pos = &s_mini_pos;
                    auto mini_proc = [](HWND hW, UINT m, WPARAM wp, LPARAM lp) -> LRESULT {
                        (void)lp;
                        if (m == WM_CREATE) {
                            mini_st.hLabel = CreateWindowExW(0, L"STATIC", L"Active: 0 | 0 B/s",
                                WS_CHILD | WS_VISIBLE, 10, 10, 260, 22, hW, nullptr, nullptr, nullptr);
                            CreateWindowExW(0, L"BUTTON", L"Pause All", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                10, 38, 82, 26, hW, reinterpret_cast<HMENU>(401), nullptr, nullptr);
                            CreateWindowExW(0, L"BUTTON", L"Resume All", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                98, 38, 86, 26, hW, reinterpret_cast<HMENU>(402), nullptr, nullptr);
                            CreateWindowExW(0, L"BUTTON", L"Main", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                190, 38, 76, 26, hW, reinterpret_cast<HMENU>(403), nullptr, nullptr);
                            SetTimer(hW, 1, 750, nullptr);
                            return 0;
                        }
                        if (m == WM_TIMER) {
                            if (mini_st.controller && mini_st.hLabel) {
                                const auto tasks = mini_st.controller->ListTasks();
                                size_t act = 0; uint64_t bps = 0;
                                for (const auto& t : tasks) {
                                    if (t.state == TaskState::kDownloading || t.state == TaskState::kProbing || t.state == TaskState::kMuxing) {
                                        ++act; bps += t.speed_bps;
                                    }
                                }
                                static std::deque<uint64_t> s_spark;
                                s_spark.push_back(bps);
                                while (s_spark.size() > 10) s_spark.pop_front();
                                uint64_t max_bps = 1;
                                for (uint64_t v : s_spark) if (v > max_bps) max_bps = v;
                                static const wchar_t kBars[] = L"\u2581\u2582\u2583\u2584\u2585\u2586\u2587\u2588";
                                std::wstring spark;
                                for (uint64_t v : s_spark) {
                                    size_t idx = static_cast<size_t>((static_cast<double>(v) / static_cast<double>(max_bps)) * 7.0);
                                    if (idx > 7) idx = 7;
                                    spark.push_back(kBars[idx]);
                                }
                                std::wstring txt = L"Active: " + std::to_wstring(act) + L" | " +
                                                   Utf8ToW(DesktopView::FormatSpeed(bps)) + L"  " + spark;
                                SetWindowTextW(mini_st.hLabel, txt.c_str());
                            }
                            return 0;
                        }
                        if (m == WM_COMMAND) {
                            const int id = LOWORD(wp);
                            if (id == 401 && mini_st.controller) mini_st.controller->PauseAllTasks();
                            else if (id == 402 && mini_st.controller) mini_st.controller->ResumeAllTasks();
                            else if (id == 403 && mini_st.owner) {
                                ShowWindow(mini_st.owner, SW_RESTORE);
                                SetForegroundWindow(mini_st.owner);
                            }
                            return 0;
                        }
                        if (m == WM_CLOSE || m == WM_DESTROY) {
                            if (mini_st.saved_pos) {
                                RECT rc{};
                                if (GetWindowRect(hW, &rc)) {
                                    mini_st.saved_pos->x = rc.left;
                                    mini_st.saved_pos->y = rc.top;
                                }
                            }
                            KillTimer(hW, 1);
                            if (m == WM_CLOSE) DestroyWindow(hW);
                            return 0;
                        }
                        return DefWindowProcW(hW, m, wp, lp);
                    };
                    static bool mini_reg = false;
                    if (!mini_reg) {
                        WNDCLASSW wc{};
                        wc.lpfnWndProc = mini_proc;
                        wc.hInstance = GetModuleHandleW(nullptr);
                        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
                        wc.lpszClassName = L"RadiumMiniModeWnd";
                        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
                        RegisterClassW(&wc);
                        mini_reg = true;
                    }
                    hMiniWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                        L"RadiumMiniModeWnd", L"Radium Mini",
                        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                        s_mini_pos.x, s_mini_pos.y, 290, 108, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
                }
            } else if (cmd == IDM_CTX_SETTINGS) ctx->view->OpenSettingsCenter(SettingsCategory::kGeneral);
            else if (cmd == IDM_CTX_BROWSER_STAT) ctx->view->OpenSettingsCenter(SettingsCategory::kBrowserIntegration);
            else if (cmd == IDM_CTX_STARTUP_LOG) ShowStartupLogDialogWin32(hwnd, *ctx->controller, ctx->view->GetPalette());
            else if (cmd == IDM_CTX_ABOUT) ctx->view->OpenSettingsCenter(SettingsCategory::kAboutAndDiagnostics);
            InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

bool HandleCtxSettingsAndAdvanced(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel>& sel_task, bool has_sel, const std::string& sel) {
    if (cmd == IDM_CTX_MEGA_FOLDER_PICKER) return HandleCtxMegaFolderPicker(hwnd, ctx, cmd, sel_task, has_sel, sel);
    if (cmd == IDM_CTX_MANAGE_DEVICES || cmd == IDM_CTX_TORRENT_BLOCKLIST || cmd == IDM_CTX_TORRENT_RSS) return HandleCtxDevicesAndTorrentCfg(hwnd, ctx, cmd, sel_task, has_sel, sel);
    if (cmd == IDM_CTX_STATISTICS || cmd == IDM_CTX_TASK_DETAILS || cmd == IDM_CTX_FIRST_RUN_WIZARD || cmd == IDM_CTX_LOAD_THEME_JSON || cmd == IDM_CTX_EXTRACT_7ZIP || cmd == IDM_CTX_TORRENT_FIRST_LAST || cmd == IDM_CTX_TORRENT_LIMITS || cmd == IDM_CTX_TORRENT_SEED_LIMIT) return HandleCtxStatsAndWizard(hwnd, ctx, cmd, sel_task, has_sel, sel);
    if (cmd == IDM_CTX_MINI_MODE || cmd == IDM_CTX_SETTINGS || cmd == IDM_CTX_BROWSER_STAT || cmd == IDM_CTX_STARTUP_LOG || cmd == IDM_CTX_ABOUT) return HandleCtxMiniModeAndSettings(hwnd, ctx, cmd, sel_task, has_sel, sel);
    return false;
}

const std::unordered_map<int, ContextCmdHandler>& GetContextCommandTable() {
    static const std::unordered_map<int, ContextCmdHandler> kTable = {
        {IDM_CTX_START, &HandleCtxLifecycleAndFile},
        {IDM_CTX_PAUSE, &HandleCtxLifecycleAndFile},
        {IDM_CTX_RESUME, &HandleCtxLifecycleAndFile},
        {IDM_CTX_RETRY, &HandleCtxLifecycleAndFile},
        {IDM_CTX_CANCEL, &HandleCtxLifecycleAndFile},
        {IDM_CTX_OPEN_FILE, &HandleCtxLifecycleAndFile},
        {IDM_CTX_OPEN_FOLDER, &HandleCtxLifecycleAndFile},
        {IDM_CTX_PRIORITY_HIGH, &HandleCtxLifecycleAndFile},
        {IDM_CTX_PRIORITY_NORMAL, &HandleCtxLifecycleAndFile},
        {IDM_CTX_PRIORITY_LOW, &HandleCtxLifecycleAndFile},
        {IDM_CTX_RENAME, &HandleCtxLifecycleAndFile},
        {IDM_CTX_MOVE_TO, &HandleCtxLifecycleAndFile},
        {IDM_CTX_COPY_URL, &HandleCtxLifecycleAndFile},
        {IDM_CTX_COPY_FILE_DROP, &HandleCtxLifecycleAndFile},
        {IDM_CTX_REFRESH_URL, &HandleCtxLifecycleAndFile},
        {IDM_CTX_ADD_MIRROR, &HandleCtxLifecycleAndFile},
        {IDM_CTX_SPEED_LIMIT, &HandleCtxLifecycleAndFile},
        {IDM_CTX_SCHEDULE, &HandleCtxMediaAndArchive},
        {IDM_CTX_FILE_INTEGRITY, &HandleCtxMediaAndArchive},
        {IDM_CTX_REMOVE_LIST, &HandleCtxMediaAndArchive},
        {IDM_CTX_DELETE_DISK, &HandleCtxMediaAndArchive},
        {IDM_CTX_ANTIVIRUS, &HandleCtxMediaAndArchive},
        {IDM_CTX_ZIP_PREVIEW, &HandleCtxMediaAndArchive},
        {IDM_CTX_EXTRACT_ARCHIVE, &HandleCtxMediaAndArchive},
        {IDM_CTX_TRIM_VIDEO, &HandleCtxMediaAndArchive},
        {IDM_CTX_PREVIEW_DOWNLOAD, &HandleCtxTorrent},
        {IDM_CTX_RETRY_DEBRID, &HandleCtxTorrent},
        {IDM_CTX_VERIFY_REPAIR, &HandleCtxTorrent},
        {IDM_CTX_EXPORT_TASKS, &HandleCtxTorrent},
        {IDM_CTX_OPEN_TORRENT, &HandleCtxTorrent},
        {IDM_CTX_TORRENT_SWARM, &HandleCtxTorrent},
        {IDM_CTX_TORRENT_ADD_TRACKER, &HandleCtxBatchAndQueue},
        {IDM_CTX_TORRENT_ADD_WEBSEED, &HandleCtxBatchAndQueue},
        {IDM_CTX_TORRENT_SEQUENTIAL, &HandleCtxBatchAndQueue},
        {IDM_CTX_CREATE_TORRENT, &HandleCtxBatchAndQueue},
        {IDM_CTX_SITE_GRABBER, &HandleCtxBatchAndQueue},
        {IDM_CTX_BATCH_URL, &HandleCtxBatchAndQueue},
        {IDM_CTX_QUEUE_MANAGER, &HandleCtxBatchAndQueue},
        {IDM_CTX_DROP_TARGET, &HandleCtxBatchAndQueue},
        {IDM_CTX_TRAY_PROGRESS, &HandleCtxToolsAndLinks},
        {IDM_CTX_EXPORT_EF2, &HandleCtxToolsAndLinks},
        {IDM_CTX_IMPORT_EF2, &HandleCtxToolsAndLinks},
        {IDM_CTX_IMPORT_TASKS, &HandleCtxToolsAndLinks},
        {IDM_CTX_SUBTITLES_ONLY, &HandleCtxToolsAndLinks},
        {IDM_CTX_HELPER_TOOLS, &HandleCtxToolsAndLinks},
        {IDM_CTX_REPORT_BUG_DIAG, &HandleCtxToolsAndLinks},
        {IDM_CTX_LINK_GRABBER, &HandleCtxToolsAndLinks},
        {IDM_CTX_MEGA_FOLDER_PICKER, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_MANAGE_DEVICES, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_TORRENT_BLOCKLIST, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_TORRENT_RSS, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_STATISTICS, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_TASK_DETAILS, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_FIRST_RUN_WIZARD, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_LOAD_THEME_JSON, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_EXTRACT_7ZIP, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_TORRENT_FIRST_LAST, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_TORRENT_LIMITS, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_TORRENT_SEED_LIMIT, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_MINI_MODE, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_SETTINGS, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_BROWSER_STAT, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_STARTUP_LOG, &HandleCtxSettingsAndAdvanced},
        {IDM_CTX_ABOUT, &HandleCtxSettingsAndAdvanced},
    };
    return kTable;
}

} // namespace

void ExecuteContextCommandWin32(HWND hwnd, Win32WindowContext* ctx, int cmd, std::optional<TaskModel> sel_task) {
    if (!ctx || !ctx->view || !ctx->controller) return;
    const bool has_sel = sel_task.has_value();
    const std::string sel = has_sel ? sel_task->task_id : "";
    const auto& table = GetContextCommandTable();
    if (auto it = table.find(cmd); it != table.end()) {
        it->second(hwnd, ctx, cmd, sel_task, has_sel, sel);
    }
}

void ShowGlobalToolsMenuWin32(HWND hwnd, Win32WindowContext* ctx, POINT screen_pt) {
    if (!ctx || !ctx->view) return;
    HMENU hMenu = CreatePopupMenu();
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_LINK_GRABBER, L"Link Grabber (Classify && Queue)...");
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_MEGA_FOLDER_PICKER, L"MEGA Folder Picker...");
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_SITE_GRABBER, L"Site Grabber && Link Crawler...");
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_BATCH_URL, L"Add Batch URL Template ([01-10], {a,b})...");
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_QUEUE_MANAGER, L"Multi-Queue && Schedule Manager...");
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_DROP_TARGET, L"Show Floating Drop Target");
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_MINI_MODE, L"Toggle Mini Progress Window");
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_TRAY_PROGRESS, L"Show Active Transfer Summary");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    HMENU hImportExport = CreatePopupMenu();
    AppendMenuW(hImportExport, MF_STRING, IDM_CTX_IMPORT_TASKS, L"Import Tasks from File...");
    AppendMenuW(hImportExport, MF_STRING, IDM_CTX_EXPORT_TASKS, L"Export Tasks (JSON / CSV)...");
    AppendMenuW(hImportExport, MF_STRING, IDM_CTX_EXPORT_EF2, L"Export Tasks to IDM (.ef2)...");
    AppendMenuW(hImportExport, MF_STRING, IDM_CTX_IMPORT_EF2, L"Import Tasks from IDM (.ef2)...");
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hImportExport), L"Import / Export Tasks");

    HMENU hTorrentTools = CreatePopupMenu();
    AppendMenuW(hTorrentTools, MF_STRING, IDM_CTX_OPEN_TORRENT, L"Open Torrent File...");
    AppendMenuW(hTorrentTools, MF_STRING, IDM_CTX_CREATE_TORRENT, L"Create Torrent File...");
    AppendMenuW(hTorrentTools, MF_STRING, IDM_CTX_TORRENT_BLOCKLIST, L"Load IP Blocklist (P2P / .dat / CIDR)...");
    AppendMenuW(hTorrentTools, MF_STRING, IDM_CTX_TORRENT_RSS, L"Fetch Torrent RSS Feed...");
    AppendMenuW(hTorrentTools, MF_STRING, IDM_CTX_TORRENT_ADD_WEBSEED, L"Add WebSeed (BEP 19)...");
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hTorrentTools), L"Torrent Tools");

    HMENU hDiag = CreatePopupMenu();
    AppendMenuW(hDiag, MF_STRING, IDM_CTX_STATISTICS, L"Download Statistics...");
    AppendMenuW(hDiag, MF_STRING, IDM_CTX_MANAGE_DEVICES, L"Manage Paired Remote Devices...");
    AppendMenuW(hDiag, MF_STRING, IDM_CTX_HELPER_TOOLS, L"Managed Helper Tools Status (yt-dlp / ffmpeg)...");
    AppendMenuW(hDiag, MF_STRING, IDM_CTX_BROWSER_STAT, L"Browser Integration Diagnostics...");
    if (security::IsCurrentUserLocalAdmin()) {
        AppendMenuW(hDiag, MF_STRING, IDM_CTX_STARTUP_LOG, L"Download Startup Log (Admin)...");
    }
    AppendMenuW(hDiag, MF_STRING, IDM_CTX_REPORT_BUG_DIAG, L"Report Bug with Diagnostics...");
    AppendMenuW(hDiag, MF_STRING, IDM_CTX_ABOUT, L"About Radium Download Manager...");
    AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hDiag), L"Diagnostics && Logs");

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_SETTINGS, L"Settings && Configuration (Ctrl+,)...");

    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, screen_pt.x, screen_pt.y, 0, hwnd, nullptr);
    DestroyMenu(hMenu);
    if (cmd != 0) {
        ExecuteContextCommandWin32(hwnd, ctx, cmd, std::nullopt);
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

} // namespace radium::ui
#endif
