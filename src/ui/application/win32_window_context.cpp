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

#include "ui/application/win32_window_context.hpp"
#include "ui/controls/custom_controls.hpp"
#include "ui/dialogs/add_torrent_dialog.hpp"

namespace radium::ui {

UINT g_msgTaskbarButtonCreated = 0;

void StartGitHubUpdateCheck(HWND hwnd, UiTaskRunner& runner, std::shared_ptr<std::atomic<bool>> alive_flag) {
    runner.Post([hwnd, alive_flag] {
        if (!alive_flag || !alive_flag->load(std::memory_order_acquire)) return;
        auto result = std::make_unique<UpdateCheckPayload>();
        result->title = L"Radium Update Check";
        std::atomic<bool> canceled{false};
        std::string response;
        int http_status = 0;
        std::map<std::string, std::string> response_headers;
        auto fetched = brisk::HttpClient::PerformGet(
            std::string(radium::config::UpdateAndReleaseConfig::kApiLatestReleaseUrl),
            {{"Accept", "application/vnd.github+json"},
             {"User-Agent", std::string(radium::config::NetworkPoliciesConfig::kUserAgent)}},
            std::nullopt, std::nullopt, 15000, false, canceled,
            [&http_status, &response_headers](const brisk::HttpResponseMeta& meta) {
                http_status = meta.status_code;
                response_headers = meta.raw_headers;
                return meta.status_code == 200 ? brisk::HeaderAction::kContinue : brisk::HeaderAction::kAbort;
            },
            [&response](const uint8_t* data, size_t len) {
                if (response.size() + len > 2 * 1024 * 1024) return false;
                response.append(reinterpret_cast<const char*>(data), len);
                return true;
            });
        if (http_status != 0) {
            auto eval = radium::core::UpdateManager::EvaluateGitHubReleaseResponse(
                http_status,
                response_headers,
                response,
                RADIUM_VERSION_STRING,
                radium::core::UpdateManager::CurrentArchitecture());
            if (eval.is_rate_limited || http_status == 403 || http_status == 429) {
                // Fallback to direct github.com/releases/latest redirect (zero api.github.com calls)
                std::string final_url;
                int web_status = 0;
                auto web_fetched = brisk::HttpClient::PerformGet(
                    std::string(radium::config::UpdateAndReleaseConfig::kReleasePrefixUrl) + "latest",
                    {{"User-Agent", std::string(radium::config::NetworkPoliciesConfig::kUserAgent)}},
                    std::nullopt, std::nullopt, 15000, false, canceled,
                    [&web_status, &final_url](const brisk::HttpResponseMeta& meta) {
                        web_status = meta.status_code;
                        final_url = meta.final_url;
                        return brisk::HeaderAction::kAbort;
                    },
                    [](const uint8_t*, size_t) { return false; });
                (void)web_fetched;
                if (web_status == 200 || web_status == 301 || web_status == 302) {
                    const std::string tag_marker = "/releases/tag/";
                    auto pos = final_url.find(tag_marker);
                    if (pos != std::string::npos) {
                        std::string tag = final_url.substr(pos + tag_marker.size());
                        auto qpos = tag.find_first_of("?#/");
                        if (qpos != std::string::npos) tag.resize(qpos);
                        auto cmp = radium::CompareSemanticVersions(tag, RADIUM_VERSION_STRING);
                        if (cmp.has_value()) {
                            if (*cmp <= 0) {
                                result->available = false;
                                result->message = Utf8ToW(
                                    "Radium " + std::string(RADIUM_VERSION_STRING) +
                                    " is up to date. Latest stable release: " + tag + ".");
                            } else {
                                result->available = true;
                                result->matching_installer = true;
                                result->release_url = Utf8ToW(final_url);
                                result->message = Utf8ToW(
                                    "A new version of Radium (" + tag + ") is available!\n\nOpen the official release page to download?");
                            }
                            PostOwnedPayload(hwnd, WM_RADIUM_UPDATE_CHECK_COMPLETE, std::move(result));
                            return;
                        }
                    } else if (final_url.find("/releases") != std::string::npos) {
                        result->message = L"No published GitHub releases were found for alve33/Radium-Download-Manager yet.";
                        PostOwnedPayload(hwnd, WM_RADIUM_UPDATE_CHECK_COMPLETE, std::move(result));
                        return;
                    }
                } else if (web_status == 404) {
                    result->message = L"No published GitHub releases were found for alve33/Radium-Download-Manager yet.";
                    PostOwnedPayload(hwnd, WM_RADIUM_UPDATE_CHECK_COMPLETE, std::move(result));
                    return;
                }
            }
            result->available = eval.update_available;
            result->matching_installer = eval.matching_installer;
            result->release_url = Utf8ToW(eval.release_url);
            result->message = Utf8ToW(eval.message);
        } else if (!fetched.ok()) {
            result->message = Utf8ToW(radium::core::UpdateManager::FormatNetworkCheckError(*fetched.error));
        } else {
            result->message = L"GitHub returned an unexpected empty response.";
        }
        if (alive_flag->load(std::memory_order_acquire)) {
            PostOwnedPayload(hwnd, WM_RADIUM_UPDATE_CHECK_COMPLETE, std::move(result));
        }
    });
}

bool IsRemoteTorrentUrl(std::string_view url) {
    auto parsed = brisk::HttpClient::ParseUrl(url);
    if (!parsed.ok()) return false;
    std::string path = parsed.value->path_and_query;
    const size_t query = path.find('?');
    if (query != std::string::npos) path.resize(query);
    std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return path.ends_with(".torrent");
}

bool IsRemoteTorrentOffer(const OfferNotificationData& offer) {
    if (IsRemoteTorrentUrl(offer.url)) return true;
    auto parsed = brisk::HttpClient::ParseUrl(offer.url);
    if (!parsed.ok()) return false;
    std::string file_name = offer.file_name;
    std::transform(file_name.begin(), file_name.end(), file_name.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return file_name.ends_with(".torrent");
}

Result<std::string> FetchTorrentMetainfo(const OfferNotificationData& offer) {
    std::map<std::string, std::string> headers = offer.headers;
    for (const auto& [name, value] : offer.auth_headers) headers[name] = value;
    std::string body;
    constexpr size_t kMaxTorrentMetainfoBytes = 16 * 1024 * 1024;
    std::atomic<bool> cancel{false};
    int http_status = 0;
    auto response = brisk::HttpClient::PerformGet(
        offer.url, headers, std::nullopt, std::nullopt, 10000, false, cancel,
        [&http_status](const brisk::HttpResponseMeta& meta) {
            http_status = meta.status_code;
            if (meta.status_code < 200 || meta.status_code >= 300) {
                return brisk::HeaderAction::kAbort;
            }
            return brisk::HeaderAction::kContinue;
        },
        [&body, kMaxTorrentMetainfoBytes](const uint8_t* data, size_t len) {
            if (len > kMaxTorrentMetainfoBytes - std::min(body.size(), kMaxTorrentMetainfoBytes)) return false;
            body.append(reinterpret_cast<const char*>(data), len);
            return true;
        });
    if (!response.ok()) {
        if (http_status >= 400) {
            return Result<std::string>::Err("ERR_TORRENT_HTTP_" + std::to_string(http_status),
                "Server returned HTTP " + std::to_string(http_status) + " while fetching torrent metadata");
        }
        return Result<std::string>::Err(response.error->code, response.error->message);
    }
    if (body.empty()) {
        return Result<std::string>::Err("ERR_TORRENT_EMPTY", "The server returned an empty torrent file");
    }

    std::error_code ec;
    const std::filesystem::path torrent_root = radium::PathSanitizer::GetDefaultAppDataDir() / L"tmp" / L"torrents";
    std::filesystem::create_directories(torrent_root, ec);
    if (ec) return Result<std::string>::Err("ERR_TORRENT_STORAGE", "Could not create the torrent metadata folder");

    GUID file_id{};
    if (CoCreateGuid(&file_id) != S_OK) {
        return Result<std::string>::Err("ERR_TORRENT_STORAGE", "Could not create a unique torrent metadata filename");
    }
    wchar_t guid_text[40]{};
    if (StringFromGUID2(file_id, guid_text, static_cast<int>(std::size(guid_text))) == 0) {
        return Result<std::string>::Err("ERR_TORRENT_STORAGE", "Could not create a unique torrent metadata filename");
    }
    std::wstring guid(guid_text);
    guid.erase(std::remove(guid.begin(), guid.end(), L'{'), guid.end());
    guid.erase(std::remove(guid.begin(), guid.end(), L'}'), guid.end());
    const auto task_dir = torrent_root / guid;
    std::filesystem::create_directories(task_dir, ec);
    if (ec) return Result<std::string>::Err("ERR_TORRENT_STORAGE", "Could not create the task metadata folder");
    const auto final_path = task_dir / L"metainfo.torrent";
    const auto pending_path = task_dir / L"metainfo.tmp";
    {
        std::ofstream output(pending_path, std::ios::binary | std::ios::trunc);
        if (!output || !output.write(body.data(), static_cast<std::streamsize>(body.size()))) {
            std::filesystem::remove(pending_path, ec);
            return Result<std::string>::Err("ERR_TORRENT_STORAGE", "Could not save the received torrent metadata");
        }
    }
    std::filesystem::rename(pending_path, final_path, ec);
    if (ec) {
        std::filesystem::remove(pending_path, ec);
        return Result<std::string>::Err("ERR_TORRENT_STORAGE", "Could not finalize the received torrent metadata");
    }
    return Result<std::string>::Ok(PathSanitizer::PathToUtf8(final_path));
}

ConflictDialogLayout ComputeConflictDialogLayout(int client_w, int client_h, int dpi) {
    const auto scale = [dpi](int v) { return MulDiv(v, dpi, 96); };
    const int width = std::min(scale(444), std::max(scale(280), client_w - scale(32)));
    const int height = std::min(scale(264), std::max(scale(226), client_h - scale(24)));
    const int left = (client_w - width) / 2;
    const int top = (client_h - height) / 2;
    const int pad_x = scale(18);
    ConflictDialogLayout l{};
    l.card = RECT{left, top, left + width, top + height};
    l.close = RECT{left + width - scale(32), top + scale(8), left + width - scale(8), top + scale(32)};
    l.path = RECT{left + pad_x, top + scale(40), left + width - pad_x, top + height - scale(142)};
    l.rename_edit = RECT{left + pad_x, top + height - scale(116), left + width - pad_x, top + height - scale(88)};
    l.checkbox = RECT{left + pad_x, top + height - scale(78), left + width - pad_x, top + height - scale(54)};
    const int button_h = scale(32), gap = scale(8), right = left + width - pad_x, bottom = top + height - scale(14);
    const int abort_w = scale(72), overwrite_w = scale(92), rename_w = scale(96);
    l.abort = RECT{right - abort_w, bottom - button_h, right, bottom};
    l.overwrite = RECT{l.abort.left - gap - overwrite_w, bottom - button_h, l.abort.left - gap, bottom};
    l.rename = RECT{l.overwrite.left - gap - rename_w, bottom - button_h, l.overwrite.left - gap, bottom};
    return l;
}

bool MarkTaskAsFileConflict(DownloadController& controller, const TaskModel& task) {
    TaskModel conflict = task;
    conflict.state = TaskState::kFailed;
    conflict.error_code = "ERR_FILE_EXISTS";
    conflict.error_message = "Destination file already exists: " +
        PathSanitizer::PathToUtf8(PathSanitizer::Utf8ToPath(conflict.save_dir) / PathSanitizer::Utf8ToPath(conflict.file_name));
    conflict.status_detail = "Waiting for a file conflict choice";
    return controller.UpdateTask(conflict).ok();
}

bool TryShowExistingConflictInsteadOfNewDownload(
    HWND main_hwnd,
    DownloadController& controller,
    const std::string& url,
    const std::string& suggested_filename,
    const std::string& requested_save_dir,
    const std::string& existing_task_id) {
    if (!main_hwnd || !IsWindow(main_hwnd) || url.empty() ||
        controller.GetSettings().conflict_policy != ConflictPolicy::kPrompt) return false;

    std::string filename = suggested_filename;
    if (filename.empty()) {
        if (url.find("youtube.com") != std::string::npos || url.find("youtu.be") != std::string::npos) {
            filename = "youtube_video.mp4";
        } else {
            filename = PathSanitizer::ExtractFromUrl(url);
        }
    }
    if (filename.empty()) return false;
    std::string save_dir = requested_save_dir.empty()
        ? controller.GetSettings().default_download_dir : requested_save_dir;

    auto normalize_cmp = [](std::string s) {
        const size_t hash_pos = s.find('#');
        if (hash_pos != std::string::npos) s.resize(hash_pos);
        for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return s;
    };
    const std::string norm_url = normalize_cmp(url);
    const std::string norm_target_path = normalize_cmp(
        PathSanitizer::PathToUtf8(PathSanitizer::Utf8ToPath(save_dir) / PathSanitizer::Utf8ToPath(filename)));

    bool exists_in_queue = false;
    for (const auto& existing : controller.ListTasks()) {
        if (!existing_task_id.empty() && existing.task_id == existing_task_id) continue;
        if (normalize_cmp(existing.url) == norm_url) {
            exists_in_queue = true;
            break;
        }
        const std::string existing_path = normalize_cmp(
            PathSanitizer::PathToUtf8(PathSanitizer::Utf8ToPath(existing.save_dir) / PathSanitizer::Utf8ToPath(existing.file_name)));
        if (!existing_path.empty() && existing_path == norm_target_path) {
            exists_in_queue = true;
            break;
        }
    }

    auto destination = PathSanitizer::ResolveSafeOutputPath(save_dir, filename, ConflictPolicy::kPrompt);
    const bool exists_on_disk = (!destination.ok() && destination.error->code == "ERR_FILE_EXISTS");
    if (!exists_on_disk && !exists_in_queue) return false;

    if (!existing_task_id.empty()) {
        auto offer_task = controller.GetTask(existing_task_id);
        if (offer_task.has_value()) {
            offer_task->file_name = filename;
            offer_task->save_dir = save_dir;
            if (!MarkTaskAsFileConflict(controller, *offer_task)) return false;
            SendMessageW(main_hwnd, WM_RADIUM_SHOW_CONFLICT, 0, 0);
            return true;
        }
    }

    TaskModel task;
    task.url = url;
    task.file_name = filename;
    task.save_dir = save_dir;
    auto added = controller.AddTask(std::move(task), false, false);
    if (!added.ok() || added.value->state != TaskState::kPaused) return false;
    if (!MarkTaskAsFileConflict(controller, *added.value)) return false;
    SendMessageW(main_hwnd, WM_RADIUM_SHOW_CONFLICT, 0, 0);
    return true;
}


void SyncConflictRenameEdit(Win32WindowContext& ctx, const std::string& suggested_name) {
    if (!ctx.hwnd || !IsWindow(ctx.hwnd)) return;
    const UINT dpi = GetDpiForWindow(ctx.hwnd);
    const ThemePalette pal = ctx.view ? ctx.view->GetPalette() : DesignSystem::GetRedesignPalette();
    const bool is_dark = (pal.mode == ThemeMode::kDark);
    RECT cr{};
    GetClientRect(ctx.hwnd, &cr);
    auto l = ComputeConflictDialogLayout(cr.right, cr.bottom, dpi);
    if (!ctx.hConflictRenameEdit) {
        ctx.hConflictRenameEdit = CreateWindowExW(
            0, L"EDIT", Utf8ToW(suggested_name).c_str(),
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
            l.rename_edit.left, l.rename_edit.top,
            l.rename_edit.right - l.rename_edit.left, l.rename_edit.bottom - l.rename_edit.top,
            ctx.hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CONFLICT_RENAME_EDIT)),
            GetModuleHandleW(nullptr), nullptr);
        if (ctx.hConflictRenameEdit) {
            if (ctx.hEditFont) {
                SendMessageW(ctx.hConflictRenameEdit, WM_SETFONT, reinterpret_cast<WPARAM>(ctx.hEditFont.get()), TRUE);
            }
            InstallModernEditControl(ctx.hConflictRenameEdit, dpi, pal);
            ApplyNativeEditTheme(ctx.hConflictRenameEdit, is_dark);
        }
    } else {
        MoveWindow(ctx.hConflictRenameEdit, l.rename_edit.left, l.rename_edit.top,
                   l.rename_edit.right - l.rename_edit.left, l.rename_edit.bottom - l.rename_edit.top, TRUE);
        UpdateModernEditPalette(ctx.hConflictRenameEdit, dpi, pal);
        ApplyNativeEditTheme(ctx.hConflictRenameEdit, is_dark);
        SetWindowTextW(ctx.hConflictRenameEdit, Utf8ToW(suggested_name).c_str());
        ShowWindow(ctx.hConflictRenameEdit, SW_SHOW);
        InvalidateRect(ctx.hConflictRenameEdit, nullptr, TRUE);
    }
}

void HideConflictRenameEdit(Win32WindowContext& ctx) {
    if (ctx.hConflictRenameEdit && IsWindow(ctx.hConflictRenameEdit)) {
        ShowWindow(ctx.hConflictRenameEdit, SW_HIDE);
    }
}

void ActivatePendingConflict(Win32WindowContext& ctx, const Win32WindowContext::PendingConflictItem& item) {
    ctx.conflict_dialog_task_id = item.draft_task.task_id;
    std::string display_path = item.report.target_path;
    if (display_path.empty()) {
        display_path = PathSanitizer::PathToUtf8(
            PathSanitizer::Utf8ToPath(item.draft_task.save_dir) / PathSanitizer::Utf8ToPath(item.draft_task.file_name));
    }
    if (!item.report.overwrite_allowed) {
        display_path += "\n(Destination is currently used by an active or paused download — overwrite is disabled)";
    } else if (item.report.kind == DownloadController::IncomingConflictKind::kResumablePartialExists) {
        display_path += "\n(A partial or paused download for this item already exists)";
    } else if (item.report.kind == DownloadController::IncomingConflictKind::kCompletedInHistory) {
        display_path += "\n(This download was previously completed)";
    }
    ctx.conflict_dialog_path = Utf8ToW(display_path);
    ctx.conflict_dialog_remember = false;
    ctx.conflict_validation_error.clear();
    std::string suggested = ctx.controller->ResolveAvailableFileName(
        item.draft_task.save_dir, item.draft_task.file_name,
        item.is_existing_controller_task ? item.draft_task.task_id : "");
    ctx.conflict_dialog_rename_number = 1;
    auto stem = PathSanitizer::Utf8ToPath(suggested).stem().wstring();
    auto open = stem.rfind(L" (");
    if (open != std::wstring::npos && !stem.empty() && stem.back() == L')') {
        try { ctx.conflict_dialog_rename_number = std::stoi(stem.substr(open + 2, stem.size() - open - 3)); }
        catch (const std::exception&) { ctx.conflict_dialog_rename_number = 1; }
    }
    SyncConflictRenameEdit(ctx, suggested);
}

void EnqueueConflictPrompt(Win32WindowContext& ctx, Win32WindowContext::PendingConflictItem item) {
    if (item.draft_task.task_id.empty()) {
        item.draft_task.task_id = GenerateUuidV4();
    }
    for (const auto& existing : ctx.pending_conflicts) {
        if ((!item.draft_task.task_id.empty() && existing.draft_task.task_id == item.draft_task.task_id) ||
            (!item.draft_task.correlation_id.empty() && existing.draft_task.correlation_id == item.draft_task.correlation_id)) {
            return;
        }
    }
    ctx.pending_conflicts.push_back(std::move(item));
    if (ctx.conflict_dialog_task_id.empty() && !ctx.pending_conflicts.empty()) {
        ActivatePendingConflict(ctx, ctx.pending_conflicts.front());
    }
}

void RefreshConflictDialog(Win32WindowContext& ctx) {
    if (!ctx.conflict_dialog_task_id.empty()) return;
    if (!ctx.pending_conflicts.empty()) {
        ActivatePendingConflict(ctx, ctx.pending_conflicts.front());
        return;
    }
    if (!ctx.controller) return;
    for (const auto& task : ctx.controller->ListTasks()) {
        if (task.state == TaskState::kFailed &&
            task.error_code == "ERR_FILE_EXISTS" &&
            task.conflict_policy == ConflictPolicy::kPrompt) {
            Win32WindowContext::PendingConflictItem item;
            item.draft_task = task;
            item.is_existing_controller_task = true;
            item.report.target_path = PathSanitizer::PathToUtf8(
                PathSanitizer::Utf8ToPath(task.save_dir) / PathSanitizer::Utf8ToPath(task.file_name));
            item.report.overwrite_allowed = true;
            item.report.kind = DownloadController::IncomingConflictKind::kExistsOnDisk;
            EnqueueConflictPrompt(ctx, std::move(item));
            return;
        }
    }
}

bool ResolveConflictDialog(Win32WindowContext& ctx, ConflictPolicy choice) {
    if (ctx.conflict_dialog_processing) {
        return false;
    }
    if (ctx.pending_conflicts.empty()) {
        ctx.conflict_dialog_task_id.clear();
        HideConflictRenameEdit(ctx);
        return false;
    }

    auto item = ctx.pending_conflicts.front();
    auto finish_item = [&]() {
        if (ctx.ipc_server && !item.draft_task.task_id.empty()) {
            ctx.ipc_server->ResolvePendingOffer(item.draft_task.task_id);
        }
        ctx.pending_conflicts.pop_front();
        ctx.conflict_dialog_task_id.clear();
        ctx.conflict_dialog_path.clear();
        ctx.conflict_dialog_remember = false;
        ctx.conflict_validation_error.clear();
        HideConflictRenameEdit(ctx);
        if (!ctx.pending_conflicts.empty()) {
            ActivatePendingConflict(ctx, ctx.pending_conflicts.front());
        }
    };

    if (choice == ConflictPolicy::kFailIfExists) {
        if (item.is_existing_controller_task) {
            ctx.controller->CancelTask(item.draft_task.task_id);
        }
        if (item.draft_task.url.rfind("blob:", 0) == 0 && !item.draft_task.part_path.empty()) {
            std::error_code rm_ec;
            std::filesystem::remove(PathSanitizer::Utf8ToPath(item.draft_task.part_path), rm_ec);
        }
        if (!item.torrent_metainfo_path.empty()) {
            std::error_code rm_ec;
            std::filesystem::remove_all(std::filesystem::path(item.torrent_metainfo_path).parent_path(), rm_ec);
        }
        finish_item();
        return true;
    }

    if (choice == ConflictPolicy::kOverwrite && !item.report.overwrite_allowed) {
        ctx.conflict_validation_error = "Cannot overwrite: destination is owned by an active or paused download.";
        return false;
    }

    if (choice == ConflictPolicy::kOverwrite) {
        auto reserved = ctx.controller->CheckDestinationConflict(
            item.draft_task.save_dir, item.draft_task.file_name,
            item.is_existing_controller_task ? item.draft_task.task_id : "");
        if (reserved.kind != core::DuplicateKind::kNone &&
            core::DuplicateDetector::IsTaskReservingDestination(reserved.matched_task.state)) {
            ctx.conflict_validation_error = "Cannot overwrite: destination is owned by an active or paused download.";
            return false;
        }
    }

    TaskModel resolved = item.draft_task;
    if (choice == ConflictPolicy::kAutoRename) {
        std::string chosen_name;
        if (ctx.hConflictRenameEdit && IsWindow(ctx.hConflictRenameEdit)) {
            wchar_t buf[512]{};
            GetWindowTextW(ctx.hConflictRenameEdit, buf, 511);
            chosen_name = WToUtf8(buf);
        }
        chosen_name = PathSanitizer::SanitizeFileName(chosen_name);
        if (chosen_name.empty()) {
            chosen_name = ctx.controller->ResolveAvailableFileName(
                resolved.save_dir, resolved.file_name,
                item.is_existing_controller_task ? resolved.task_id : "");
        } else {
            // Preserve original file extension if user omitted it
            std::filesystem::path orig_p = PathSanitizer::Utf8ToPath(resolved.file_name);
            std::filesystem::path new_p = PathSanitizer::Utf8ToPath(chosen_name);
            if (!orig_p.extension().empty() && new_p.extension().empty()) {
                chosen_name += PathSanitizer::PathToUtf8(orig_p.extension());
            }
        }
        // Verify new destination does not already exist on disk and is not reserved
        std::filesystem::path new_target = PathSanitizer::Utf8ToPath(resolved.save_dir) / PathSanitizer::Utf8ToPath(chosen_name);
        std::error_code ec;
        bool exists_disk = std::filesystem::exists(new_target, ec);
        auto reserved = ctx.controller->CheckDestinationConflict(
            resolved.save_dir, chosen_name,
            item.is_existing_controller_task ? resolved.task_id : "");
        bool is_reserved = (reserved.kind != core::DuplicateKind::kNone &&
                            core::DuplicateDetector::IsTaskReservingDestination(reserved.matched_task.state));
        if (exists_disk || is_reserved) {
            ctx.conflict_validation_error = "That destination already exists or is in use. Choose a different name.";
            return false;
        }
        resolved.file_name = chosen_name;
        resolved.user_edited_filename = true;
    } else if (choice == ConflictPolicy::kOverwrite) {
        resolved.user_edited_filename = true;
    }

    const bool remember_choice = ctx.conflict_dialog_remember;
    resolved.conflict_policy = choice;
    resolved.conflict_policy_explicit = true;

    bool success = false;
    if (item.torrent_info.has_value()) {
        if (remember_choice) {
            auto settings = ctx.controller->GetSettings();
            settings.conflict_policy = choice;
            auto saved = ctx.controller->UpdateSettings(settings);
            if (!saved.ok()) {
                std::wstring message = L"This download choice will be applied, but Radium could not remember it: " + Utf8ToW(saved.error->message);
                MessageBoxW(ctx.hwnd, message.c_str(), L"Could not save preference", MB_OK | MB_ICONWARNING);
            }
        }
        torrent::TorrentInfo tinfo = *item.torrent_info;
        if (choice == ConflictPolicy::kAutoRename) {
            tinfo.name = resolved.file_name;
            if (tinfo.files.size() == 1) {
                tinfo.files[0].relative_path = PathSanitizer::Utf8ToPath(resolved.file_name);
            }
        }
        std::string target_dir = resolved.save_dir;
        bool start_torrent = item.start_immediately;
        std::string selected_category = resolved.category;
        finish_item();
        AddTorrentDialogResult dlg_res;
        if (ShowAddTorrentDialogWin32(ctx.hwnd, *ctx.view, *ctx.controller, tinfo,
                                      resolved.url, target_dir, start_torrent,
                                      &target_dir, &start_torrent, &selected_category, &dlg_res)) {
            ApplyAddTorrentDialogResultToTask(resolved, tinfo, dlg_res, ctx.controller);
            auto add_res = ctx.controller->AddTask(std::move(resolved), start_torrent, true);
            if (add_res.ok()) {
                ctx.view->SelectTask(add_res.value->task_id);
                ctx.view->ScrollTaskIntoView(add_res.value->task_id, true);
                success = true;
            }
        } else if (!item.torrent_metainfo_path.empty()) {
            std::error_code rm_ec;
            std::filesystem::remove_all(std::filesystem::path(item.torrent_metainfo_path).parent_path(), rm_ec);
        }
        return success;
    }

    ctx.conflict_dialog_processing = true;
    ctx.conflict_dialog_processing_choice = choice;
    ctx.conflict_validation_error.clear();
    if (ctx.hwnd && IsWindow(ctx.hwnd)) {
        InvalidateRect(ctx.hwnd, nullptr, FALSE);
    }

    HWND target_hwnd = ctx.hwnd;
    DownloadController* ctrl = ctx.controller;
    auto alive_flag = ctx.alive_flag;
    const bool is_existing_task = item.is_existing_controller_task;
    const bool start_immediately = item.start_immediately;

    try {
        bool posted = ctx.task_runner.Post([target_hwnd, ctrl, alive_flag, resolved = std::move(resolved), choice, remember_choice, is_existing_task, start_immediately]() mutable {
            if (!alive_flag || !alive_flag->load(std::memory_order_acquire)) return;
            auto payload = std::make_unique<ConflictCommitPayload>();
            try {
                if (remember_choice) {
                    auto settings = ctrl->GetSettings();
                    settings.conflict_policy = choice;
                    auto saved = ctrl->UpdateSettings(settings);
                    if (!saved.ok()) {
                        payload->settings_warning = saved.error->message;
                    }
                }

                if (is_existing_task) {
                    auto changed = ctrl->UpdateTask(resolved);
                    if (changed.ok() && ctrl->RetryTask(resolved.task_id).ok()) {
                        payload->success = true;
                        payload->task_id = resolved.task_id;
                    } else {
                        payload->error_message = changed.ok()
                            ? "Could not restart task for the selected destination."
                            : changed.error->message;
                    }
                } else if (resolved.url.rfind("blob:", 0) == 0 && !resolved.part_path.empty()) {
                    std::filesystem::path staged = PathSanitizer::Utf8ToPath(resolved.part_path);
                    resolved.part_path.clear();
                    auto ingest_res = ctrl->IngestCompletedTask(std::move(resolved), staged);
                    if (ingest_res.ok()) {
                        payload->success = true;
                        payload->task_id = ingest_res.value->task_id;
                    } else {
                        payload->error_message = ingest_res.error->message;
                    }
                } else {
                    auto add_res = ctrl->AddTask(std::move(resolved), start_immediately, true);
                    if (add_res.ok()) {
                        payload->success = true;
                        payload->task_id = add_res.value->task_id;
                    } else {
                        payload->error_message = add_res.error->message;
                    }
                }
            } catch (const std::exception& ex) {
                payload->success = false;
                payload->error_message = ex.what();
            } catch (...) {
                RADIUM_LOG_ERROR("UI", "Unknown exception while applying conflict resolution.");
                payload->success = false;
                payload->error_message = "Unexpected error while applying conflict resolution.";
            }

            if (alive_flag->load(std::memory_order_acquire)) {
                PostOwnedPayload(target_hwnd, WM_RADIUM_CONFLICT_COMMIT_COMPLETE, std::move(payload));
            }
        });
        if (!posted) {
            ctx.conflict_dialog_processing = false;
            ctx.conflict_validation_error = "Window is shutting down; conflict resolution canceled.";
            return false;
        }
        return true;
    } catch (...) {
        RADIUM_LOG_ERROR("UI", "Unknown exception starting conflict resolution worker.");
        ctx.conflict_dialog_processing = false;
        ctx.conflict_validation_error = "Could not start background worker for conflict resolution.";
        return false;
    }
}

} // namespace radium::ui
#endif
