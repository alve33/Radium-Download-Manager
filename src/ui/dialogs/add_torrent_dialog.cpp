// SPDX-License-Identifier: Apache-2.0
#ifdef _WIN32
#include "ui/win32_main_window.hpp"
#include "ui/design/win32_theme_helpers.hpp"
#include "ui/localization.hpp"
#include "ui/render_cache.hpp"
#include "common/win32_raii.hpp"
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

#include "ui/dialogs/add_torrent_dialog.hpp"
#include "ui/controls/custom_controls.hpp"
#include "ui/rendering/icon_renderer.hpp"

namespace radium::ui {

// -----------------------------------------------------------------------------
// Radium Dedicated Add Torrent Dialog (qBittorrent Organization & Dark Glass Styling)
// -----------------------------------------------------------------------------
constexpr int kAddTorModeCombo       = 8201;
constexpr int kAddTorSaveDirEdit     = 8202;
constexpr int kAddTorBrowseBtn       = 8203;
constexpr int kAddTorIncompleteChk   = 8204;
constexpr int kAddTorRememberPathChk = 8205;
constexpr int kAddTorCategoryCombo   = 8206;
constexpr int kAddTorDefaultCatChk   = 8207;
constexpr int kAddTorTagsEdit        = 8208;
constexpr int kAddTorStartChk        = 8209;
constexpr int kAddTorStopCondCombo   = 8210;
constexpr int kAddTorQueueTopChk     = 8211;
constexpr int kAddTorSkipHashChk     = 8212;
constexpr int kAddTorSequentialChk   = 8213;
constexpr int kAddTorFirstLastChk    = 8214;
constexpr int kAddTorLayoutCombo     = 8215;
constexpr int kAddTorNeverShowChk    = 8216;
constexpr int kAddTorSaveTorrentBtn  = 8217;
constexpr int kAddTorSelectAllBtn    = 8218;
constexpr int kAddTorSelectNoneBtn   = 8219;
constexpr int kAddTorFilterEdit      = 8220;
constexpr int kAddTorFileList        = 8221;
constexpr int kAddTorOkBtn           = 8222;
constexpr int kAddTorCancelBtn       = 8223;

std::string FormatAddTorrentBytes(uint64_t bytes) {
    const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double value = static_cast<double>(bytes);
    size_t unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    std::ostringstream out;
    out << std::fixed << std::setprecision(unit == 0 ? 0 : 2) << value << ' ' << units[unit];
    return out.str();
}

struct AddTorrentTreeNode {
    int id{0};
    int parent_id{-1};
    int depth{0};
    bool is_dir{false};
    bool expanded{true};
    bool checked{true};
    int check_state{1}; // 0 = unchecked, 1 = checked, 2 = partial
    int file_idx{-1};
    uint64_t size{0};
    std::wstring name;
    std::string full_path;
    std::vector<int> children_ids;
};

struct AddTorrentDialogContext {
    HWND hDlg{nullptr};
    HWND owner{nullptr};
    DesktopView* view{nullptr};
    DownloadController* controller{nullptr};
    torrent::TorrentInfo* info{nullptr};
    std::string torrent_file_path;
    std::string target_save_dir;
    bool start_immediately{true};
    bool add_to_queue_top{false};
    bool skip_hash_check{false};
    bool sequential_download{false};
    bool first_last_piece_priority{false};
    bool remember_save_path{true};
    bool use_incomplete_path{false};
    bool never_show_again{false};
    std::string selected_category;
    std::string selected_tags;
    bool accepted{false};
    uint32_t dpi{96};

    // Controls
    HWND hModeCombo{nullptr};
    HWND hSaveDirEdit{nullptr};
    HWND hBrowseBtn{nullptr};
    HWND hIncompleteChk{nullptr};
    HWND hRememberPathChk{nullptr};
    HWND hCategoryCombo{nullptr};
    HWND hDefaultCatChk{nullptr};
    HWND hTagsEdit{nullptr};
    HWND hStartChk{nullptr};
    HWND hStopCondCombo{nullptr};
    HWND hQueueTopChk{nullptr};
    HWND hSkipHashChk{nullptr};
    HWND hSequentialChk{nullptr};
    HWND hFirstLastChk{nullptr};
    HWND hLayoutCombo{nullptr};
    HWND hNeverShowChk{nullptr};
    HWND hSaveTorrentBtn{nullptr};

    HWND hSelectAllBtn{nullptr};
    HWND hSelectNoneBtn{nullptr};
    HWND hFilterEdit{nullptr};
    HWND hFileList{nullptr};
    HWND hSummaryStatic{nullptr};

    HWND hOkBtn{nullptr};
    HWND hCancelBtn{nullptr};

    // Fonts & GDI Resources
    win32::UniqueHFont hFontTitle;
    win32::UniqueHFont hFontBody;
    win32::UniqueHFont hFontBold;
    win32::UniqueHFont hFontSmall;
    win32::UniqueHBrush hBgBrush;
    win32::UniqueHBrush hPanelBrush;
    win32::UniqueHBrush hEditBrush;

    // Tree data
    std::vector<AddTorrentTreeNode> all_nodes;
    std::vector<int> visible_node_indices;
    std::string filter_text;

    void BuildTree() {
        all_nodes.clear();
        if (!info) return;

        // Root node
        AddTorrentTreeNode root;
        root.id = 0;
        root.parent_id = -1;
        root.depth = 0;
        root.is_dir = true;
        root.expanded = true;
        root.checked = true;
        root.check_state = 1;
        root.name = Utf8ToW(info->name.empty() ? "Torrent Contents" : info->name);
        root.full_path = info->name;
        root.size = 0;
        all_nodes.push_back(root);

        for (size_t f_idx = 0; f_idx < info->files.size(); ++f_idx) {
            const auto& file = info->files[f_idx];
            std::string p_str = file.relative_path.generic_string();
            // Split path components
            std::vector<std::string> parts;
            std::string cur;
            for (char c : p_str) {
                if (c == '/' || c == '\\') {
                    if (!cur.empty()) { parts.push_back(cur); cur.clear(); }
                } else {
                    cur.push_back(c);
                }
            }
            if (!cur.empty()) parts.push_back(cur);

            int current_parent_id = 0;
            int current_depth = 1;
            std::string accumulated_path = info->name;

            for (size_t p_i = 0; p_i < parts.size(); ++p_i) {
                bool is_leaf = (p_i == parts.size() - 1);
                accumulated_path += "/" + parts[p_i];

                int found_child_id = -1;
                for (int cid : all_nodes[current_parent_id].children_ids) {
                    if (all_nodes[cid].name == Utf8ToW(parts[p_i])) {
                        found_child_id = cid;
                        break;
                    }
                }

                if (found_child_id == -1) {
                    AddTorrentTreeNode node;
                    node.id = static_cast<int>(all_nodes.size());
                    node.parent_id = current_parent_id;
                    node.depth = current_depth;
                    node.is_dir = !is_leaf;
                    node.expanded = true;
                    node.checked = is_leaf ? file.selected : true;
                    node.check_state = node.checked ? 1 : 0;
                    node.file_idx = is_leaf ? static_cast<int>(f_idx) : -1;
                    node.size = is_leaf ? file.length : 0;
                    node.name = Utf8ToW(parts[p_i]);
                    node.full_path = accumulated_path;

                    all_nodes[current_parent_id].children_ids.push_back(node.id);
                    all_nodes.push_back(node);
                    found_child_id = node.id;
                }
                current_parent_id = found_child_id;
                current_depth++;
            }
        }

        // Compute directory sizes
        RecalculateDirectorySizes(0);
        UpdateCheckStatesFromLeaves();
        RebuildVisibleList();
    }

    uint64_t RecalculateDirectorySizes(int node_id) {
        if (node_id < 0 || node_id >= static_cast<int>(all_nodes.size())) return 0;
        if (!all_nodes[node_id].is_dir) return all_nodes[node_id].size;
        uint64_t total = 0;
        for (int cid : all_nodes[node_id].children_ids) {
            total += RecalculateDirectorySizes(cid);
        }
        all_nodes[node_id].size = total;
        return total;
    }

    void UpdateCheckStatesFromLeaves() {
        for (int i = static_cast<int>(all_nodes.size()) - 1; i >= 0; --i) {
            if (all_nodes[i].is_dir) {
                if (all_nodes[i].children_ids.empty()) {
                    all_nodes[i].check_state = all_nodes[i].checked ? 1 : 0;
                    continue;
                }
                int checked_count = 0;
                int partial_count = 0;
                for (int cid : all_nodes[i].children_ids) {
                    if (all_nodes[cid].check_state == 1) checked_count++;
                    else if (all_nodes[cid].check_state == 2) partial_count++;
                }
                if (checked_count == static_cast<int>(all_nodes[i].children_ids.size())) {
                    all_nodes[i].check_state = 1;
                    all_nodes[i].checked = true;
                } else if (checked_count == 0 && partial_count == 0) {
                    all_nodes[i].check_state = 0;
                    all_nodes[i].checked = false;
                } else {
                    all_nodes[i].check_state = 2; // Partial
                    all_nodes[i].checked = true;
                }
            } else {
                all_nodes[i].check_state = all_nodes[i].checked ? 1 : 0;
            }
        }
    }

    void SetNodeChecked(int node_id, bool checked) {
        if (node_id < 0 || node_id >= static_cast<int>(all_nodes.size())) return;
        all_nodes[node_id].checked = checked;
        all_nodes[node_id].check_state = checked ? 1 : 0;
        for (int cid : all_nodes[node_id].children_ids) {
            SetNodeChecked(cid, checked);
        }
    }

    void ToggleNode(int node_id) {
        if (node_id < 0 || node_id >= static_cast<int>(all_nodes.size())) return;
        bool new_state = (all_nodes[node_id].check_state == 0);
        SetNodeChecked(node_id, new_state);
        UpdateCheckStatesFromLeaves();
        SyncToFileInfo();
        RebuildVisibleList();
    }

    void SyncToFileInfo() {
        if (!info) return;
        for (const auto& node : all_nodes) {
            if (!node.is_dir && node.file_idx >= 0 && static_cast<size_t>(node.file_idx) < info->files.size()) {
                info->files[static_cast<size_t>(node.file_idx)].selected = (node.check_state == 1);
            }
        }
    }

    void RebuildVisibleList() {
        visible_node_indices.clear();
        std::string filter_low = ToLower(filter_text);
        std::function<void(int)> collect = [&](int node_id) {
            if (node_id < 0 || node_id >= static_cast<int>(all_nodes.size())) return;
            const auto& node = all_nodes[node_id];

            bool matches_filter = true;
            if (!filter_low.empty()) {
                std::string full_low = ToLower(node.full_path);
                matches_filter = (full_low.find(filter_low) != std::string::npos);
            }

            if (matches_filter || filter_low.empty()) {
                visible_node_indices.push_back(node_id);
            }

            if (node.is_dir && (node.expanded || !filter_low.empty())) {
                for (int cid : node.children_ids) {
                    collect(cid);
                }
            }
        };

        if (!all_nodes.empty()) {
            collect(0);
        }

        if (hFileList && IsWindow(hFileList)) {
            SendMessageW(hFileList, LB_RESETCONTENT, 0, 0);
            SendMessageW(hFileList, LB_SETCOUNT, static_cast<WPARAM>(visible_node_indices.size()), 0);
            InvalidateRect(hFileList, nullptr, FALSE);
        }
    }

    std::wstring GetSummaryText() const {
        if (!info) return L"";
        uint64_t sel_bytes = 0;
        size_t sel_files = 0;
        for (const auto& f : info->files) {
            if (f.selected) {
                sel_bytes += f.length;
                sel_files++;
            }
        }
        std::string s = "Selected " + FormatAddTorrentBytes(sel_bytes) + " of " + FormatAddTorrentBytes(info->total_length) +
                        " (" + std::to_string(sel_files) + "/" + std::to_string(info->files.size()) + " files)";
        return Utf8ToW(s);
    }
};

LRESULT CALLBACK AddTorrentDialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<AddTorrentDialogContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        ctx = static_cast<AddTorrentDialogContext*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        if (ctx) ctx->hDlg = hwnd;
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_CREATE: {
            HINSTANCE hInst = GetModuleHandleW(nullptr);
            ctx->dpi = ctx->view ? ctx->view->GetMetrics().dpi : 96;
            if (ctx->dpi == 0) ctx->dpi = 96;

            int f_title_sz = -DesignSystem::ScaleForDpi(16, ctx->dpi);
            int f_body_sz  = -DesignSystem::ScaleForDpi(12, ctx->dpi);
            int f_small_sz = -DesignSystem::ScaleForDpi(11, ctx->dpi);

            ctx->hFontTitle.reset(CreateFontW(f_title_sz, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));
            ctx->hFontBold.reset(CreateFontW(f_body_sz, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));
            ctx->hFontBody.reset(CreateFontW(f_body_sz, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));
            ctx->hFontSmall.reset(CreateFontW(f_small_sz, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));

            const auto& palette = ctx->view->GetPalette();
            ctx->hBgBrush.reset(CreateSolidBrush(palette.app_background.ToWin32ColorRef()));
            ctx->hPanelBrush.reset(CreateSolidBrush(palette.surface_primary.ToWin32ColorRef()));
            ctx->hEditBrush.reset(CreateSolidBrush(palette.surface_elevated.ToWin32ColorRef()));

            RECT rcClient{};
            GetClientRect(hwnd, &rcClient);
            int w = rcClient.right - rcClient.left;
            int h = rcClient.bottom - rcClient.top;

            int left_w = DesignSystem::ScaleForDpi(330, ctx->dpi);
            int margin = DesignSystem::ScaleForDpi(14, ctx->dpi);
            int ctrl_h = DesignSystem::ScaleForDpi(26, ctx->dpi);
            int combo_h = DesignSystem::ScaleForDpi(200, ctx->dpi);

            // --- LEFT PANE CONTROLS ---
            int left_x = margin + DesignSystem::ScaleForDpi(12, ctx->dpi);
            int left_ctrl_w = left_w - DesignSystem::ScaleForDpi(24, ctx->dpi);

            // 1. Management Mode (label at 24, combo at 42)
            ctx->hModeCombo = CreateWindowExW(0, L"COMBOBOX", L"",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(42, ctx->dpi), left_ctrl_w, combo_h,
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorModeCombo)), hInst, nullptr);
            SendMessageW(ctx->hModeCombo, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            SendMessageW(ctx->hModeCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Manual"));
            SendMessageW(ctx->hModeCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Automatic"));
            SendMessageW(ctx->hModeCombo, CB_SETCURSEL, 0, 0);
            InstallModernComboBox(ctx->hModeCombo, ctx->dpi, palette, palette.surface_primary);

            // 2. Save Path (label at 78, edit at 96, checkboxes at 128, 150)
            int y_save = DesignSystem::ScaleForDpi(96, ctx->dpi);
            int edit_w = left_ctrl_w - DesignSystem::ScaleForDpi(34, ctx->dpi);
            ctx->hSaveDirEdit = CreateWindowExW(0, L"EDIT", Utf8ToW(ctx->target_save_dir).c_str(),
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
                left_x, y_save, edit_w, ctrl_h,
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorSaveDirEdit)), hInst, nullptr);
            SendMessageW(ctx->hSaveDirEdit, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            InstallModernEditControl(ctx->hSaveDirEdit, ctx->dpi, palette);

            ctx->hBrowseBtn = CreateWindowExW(0, L"BUTTON", L"...",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | BS_OWNERDRAW | WS_TABSTOP,
                left_x + edit_w + DesignSystem::ScaleForDpi(6, ctx->dpi), y_save, DesignSystem::ScaleForDpi(28, ctx->dpi), ctrl_h,
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorBrowseBtn)), hInst, nullptr);

            ctx->hIncompleteChk = CreateWindowExW(0, L"BUTTON", L"Use another path for incomplete torrent",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(128, ctx->dpi), left_ctrl_w, DesignSystem::ScaleForDpi(20, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorIncompleteChk)), hInst, nullptr);
            SendMessageW(ctx->hIncompleteChk, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontSmall.get()), TRUE);
            InstallModernCheckBox(ctx->hIncompleteChk, ctx->dpi, palette, palette.surface_primary);

            ctx->hRememberPathChk = CreateWindowExW(0, L"BUTTON", L"Remember last used save path",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(150, ctx->dpi), left_ctrl_w, DesignSystem::ScaleForDpi(20, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorRememberPathChk)), hInst, nullptr);
            SendMessageW(ctx->hRememberPathChk, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontSmall.get()), TRUE);
            SendMessageW(ctx->hRememberPathChk, BM_SETCHECK, BST_CHECKED, 0);
            InstallModernCheckBox(ctx->hRememberPathChk, ctx->dpi, palette, palette.surface_primary);

            // 3. Category (label at 180, combo at 198, chk at 230)
            ctx->hCategoryCombo = CreateWindowExW(0, L"COMBOBOX", L"",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(198, ctx->dpi), left_ctrl_w, combo_h,
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorCategoryCombo)), hInst, nullptr);
            SendMessageW(ctx->hCategoryCombo, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            SendMessageW(ctx->hCategoryCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"(None)"));
            SendMessageW(ctx->hCategoryCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Torrents"));
            SendMessageW(ctx->hCategoryCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Video"));
            SendMessageW(ctx->hCategoryCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Music"));
            SendMessageW(ctx->hCategoryCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Software"));
            SendMessageW(ctx->hCategoryCombo, CB_SETCURSEL, 1, 0);
            InstallModernComboBox(ctx->hCategoryCombo, ctx->dpi, palette, palette.surface_primary);

            ctx->hDefaultCatChk = CreateWindowExW(0, L"BUTTON", L"Set as default category",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(230, ctx->dpi), left_ctrl_w, DesignSystem::ScaleForDpi(20, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorDefaultCatChk)), hInst, nullptr);
            SendMessageW(ctx->hDefaultCatChk, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontSmall.get()), TRUE);
            InstallModernCheckBox(ctx->hDefaultCatChk, ctx->dpi, palette, palette.surface_primary);

            // 4. Tags (label at 260, edit at 278)
            ctx->hTagsEdit = CreateWindowExW(0, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(278, ctx->dpi), left_ctrl_w, ctrl_h,
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorTagsEdit)), hInst, nullptr);
            SendMessageW(ctx->hTagsEdit, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            SendMessageW(ctx->hTagsEdit, 0x1501 /* EM_SETCUEBANNER */, TRUE, reinterpret_cast<LPARAM>(L"e.g., anime, 1080p, season-1"));
            InstallModernEditControl(ctx->hTagsEdit, ctx->dpi, palette);

            // 5. Transfer & Queue (label at 314, start chk at 332)
            ctx->hStartChk = CreateWindowExW(0, L"BUTTON", L"Start torrent",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(332, ctx->dpi), left_ctrl_w, DesignSystem::ScaleForDpi(20, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorStartChk)), hInst, nullptr);
            SendMessageW(ctx->hStartChk, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBold.get()), TRUE);
            SendMessageW(ctx->hStartChk, BM_SETCHECK, ctx->start_immediately ? BST_CHECKED : BST_UNCHECKED, 0);
            InstallModernCheckBox(ctx->hStartChk, ctx->dpi, palette, palette.surface_primary);

            // 6. Stop Condition (label at 360, combo at 378, checkboxes at 410..476)
            ctx->hStopCondCombo = CreateWindowExW(0, L"COMBOBOX", L"",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(378, ctx->dpi), left_ctrl_w, combo_h,
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorStopCondCombo)), hInst, nullptr);
            SendMessageW(ctx->hStopCondCombo, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            SendMessageW(ctx->hStopCondCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"None"));
            SendMessageW(ctx->hStopCondCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Metadata received"));
            SendMessageW(ctx->hStopCondCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Files checked"));
            SendMessageW(ctx->hStopCondCombo, CB_SETCURSEL, 0, 0);
            InstallModernComboBox(ctx->hStopCondCombo, ctx->dpi, palette, palette.surface_primary);

            ctx->hQueueTopChk = CreateWindowExW(0, L"BUTTON", L"Add to top of queue",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(410, ctx->dpi), left_ctrl_w, DesignSystem::ScaleForDpi(20, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorQueueTopChk)), hInst, nullptr);
            SendMessageW(ctx->hQueueTopChk, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontSmall.get()), TRUE);
            InstallModernCheckBox(ctx->hQueueTopChk, ctx->dpi, palette, palette.surface_primary);

            ctx->hSkipHashChk = CreateWindowExW(0, L"BUTTON", L"Skip hash check",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(432, ctx->dpi), left_ctrl_w, DesignSystem::ScaleForDpi(20, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorSkipHashChk)), hInst, nullptr);
            SendMessageW(ctx->hSkipHashChk, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontSmall.get()), TRUE);
            InstallModernCheckBox(ctx->hSkipHashChk, ctx->dpi, palette, palette.surface_primary);

            ctx->hSequentialChk = CreateWindowExW(0, L"BUTTON", L"Download in sequential order",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(454, ctx->dpi), left_ctrl_w, DesignSystem::ScaleForDpi(20, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorSequentialChk)), hInst, nullptr);
            SendMessageW(ctx->hSequentialChk, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontSmall.get()), TRUE);
            InstallModernCheckBox(ctx->hSequentialChk, ctx->dpi, palette, palette.surface_primary);

            ctx->hFirstLastChk = CreateWindowExW(0, L"BUTTON", L"Download first and last pieces first",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(476, ctx->dpi), left_ctrl_w, DesignSystem::ScaleForDpi(20, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorFirstLastChk)), hInst, nullptr);
            SendMessageW(ctx->hFirstLastChk, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontSmall.get()), TRUE);
            InstallModernCheckBox(ctx->hFirstLastChk, ctx->dpi, palette, palette.surface_primary);

            // 7. Content Layout (label at 504, combo at 522)
            ctx->hLayoutCombo = CreateWindowExW(0, L"COMBOBOX", L"",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
                left_x, DesignSystem::ScaleForDpi(522, ctx->dpi), left_ctrl_w, combo_h,
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorLayoutCombo)), hInst, nullptr);
            SendMessageW(ctx->hLayoutCombo, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            SendMessageW(ctx->hLayoutCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Original"));
            SendMessageW(ctx->hLayoutCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Create subfolder"));
            SendMessageW(ctx->hLayoutCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Don't create subfolder"));
            SendMessageW(ctx->hLayoutCombo, CB_SETCURSEL, 0, 0);
            InstallModernComboBox(ctx->hLayoutCombo, ctx->dpi, palette, palette.surface_primary);

            // Bottom left (inside 56px footer bar)
            ColorRgba footer_bg = (palette.mode == ThemeMode::kLight)
                ? palette.surface_primary : ColorRgba{0x14, 0x14, 0x17, 255};
            int bot_y = h - DesignSystem::ScaleForDpi(45, ctx->dpi);
            ctx->hNeverShowChk = CreateWindowExW(0, L"BUTTON", L"Never show again",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                margin, bot_y + DesignSystem::ScaleForDpi(6, ctx->dpi), DesignSystem::ScaleForDpi(140, ctx->dpi), DesignSystem::ScaleForDpi(22, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorNeverShowChk)), hInst, nullptr);
            SendMessageW(ctx->hNeverShowChk, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontSmall.get()), TRUE);
            InstallModernCheckBox(ctx->hNeverShowChk, ctx->dpi, palette, footer_bg);

            ctx->hSaveTorrentBtn = CreateWindowExW(0, L"BUTTON", L"Save .torrent...",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | BS_OWNERDRAW | WS_TABSTOP,
                margin + DesignSystem::ScaleForDpi(150, ctx->dpi), bot_y, DesignSystem::ScaleForDpi(130, ctx->dpi), DesignSystem::ScaleForDpi(34, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorSaveTorrentBtn)), hInst, nullptr);

            // --- RIGHT PANE CONTROLS ---
            int right_x = margin + left_w + DesignSystem::ScaleForDpi(12, ctx->dpi);
            int right_w = w - right_x - margin;

            // Toolbar
            int r_top = DesignSystem::ScaleForDpi(14, ctx->dpi);
            ctx->hSelectAllBtn = CreateWindowExW(0, L"BUTTON", L"Select All",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | BS_OWNERDRAW | WS_TABSTOP,
                right_x, r_top, DesignSystem::ScaleForDpi(90, ctx->dpi), DesignSystem::ScaleForDpi(28, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorSelectAllBtn)), hInst, nullptr);

            ctx->hSelectNoneBtn = CreateWindowExW(0, L"BUTTON", L"Select None",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | BS_OWNERDRAW | WS_TABSTOP,
                right_x + DesignSystem::ScaleForDpi(98, ctx->dpi), r_top, DesignSystem::ScaleForDpi(90, ctx->dpi), DesignSystem::ScaleForDpi(28, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorSelectNoneBtn)), hInst, nullptr);

            int filter_x = right_x + DesignSystem::ScaleForDpi(200, ctx->dpi);
            int filter_w = right_w - DesignSystem::ScaleForDpi(200, ctx->dpi);
            ctx->hFilterEdit = CreateWindowExW(0, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
                filter_x, r_top, filter_w, DesignSystem::ScaleForDpi(28, ctx->dpi),
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorFilterEdit)), hInst, nullptr);
            SendMessageW(ctx->hFilterEdit, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody.get()), TRUE);
            SendMessageW(ctx->hFilterEdit, 0x1501 /* EM_SETCUEBANNER */, TRUE, reinterpret_cast<LPARAM>(L"Filter files in torrent..."));
            InstallModernEditControl(ctx->hFilterEdit, ctx->dpi, ctx->view->GetPalette());

            // File list
            int list_top = r_top + DesignSystem::ScaleForDpi(62, ctx->dpi);
            int list_h = h - list_top - DesignSystem::ScaleForDpi(80, ctx->dpi);
            ctx->hFileList = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_OWNERDRAWFIXED | LBS_NODATA | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                right_x, list_top, right_w, list_h,
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorFileList)), hInst, nullptr);
            SendMessageW(ctx->hFileList, LB_SETITEMHEIGHT, 0, DesignSystem::ScaleForDpi(28, ctx->dpi));

            // Summary
            int sum_y = list_top + list_h + DesignSystem::ScaleForDpi(8, ctx->dpi);
            ctx->hSummaryStatic = CreateWindowExW(0, L"STATIC", ctx->GetSummaryText().c_str(),
                WS_CHILD | WS_VISIBLE | SS_LEFT,
                right_x, sum_y, right_w, DesignSystem::ScaleForDpi(20, ctx->dpi),
                hwnd, nullptr, hInst, nullptr);
            SendMessageW(ctx->hSummaryStatic, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBold.get()), TRUE);

            // Bottom action buttons
            int btn_h = DesignSystem::ScaleForDpi(34, ctx->dpi);
            int ok_w = DesignSystem::ScaleForDpi(130, ctx->dpi);
            int can_w = DesignSystem::ScaleForDpi(100, ctx->dpi);
            int can_x = right_x + right_w - can_w;
            int ok_x = can_x - ok_w - DesignSystem::ScaleForDpi(10, ctx->dpi);
            int action_y = h - DesignSystem::ScaleForDpi(46, ctx->dpi);

            ctx->hOkBtn = CreateWindowExW(0, L"BUTTON", L"Add Torrent",
                WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | BS_OWNERDRAW | WS_TABSTOP,
                ok_x, action_y, ok_w, btn_h,
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorOkBtn)), hInst, nullptr);

            ctx->hCancelBtn = CreateWindowExW(0, L"BUTTON", L"Cancel",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | BS_OWNERDRAW | WS_TABSTOP,
                can_x, action_y, can_w, btn_h,
                hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAddTorCancelBtn)), hInst, nullptr);

            ctx->BuildTree();
            return 0;
        }

        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            HWND hCtl = reinterpret_cast<HWND>(lParam);
            if (hCtl == ctx->hModeCombo || hCtl == ctx->hCategoryCombo ||
                hCtl == ctx->hStopCondCombo || hCtl == ctx->hLayoutCombo) {
                const auto& palette = ctx->view->GetPalette();
                SetBkMode(hdc, OPAQUE);
                SetBkColor(hdc, palette.surface_elevated.ToWin32ColorRef());
                SetTextColor(hdc, palette.text_primary.ToWin32ColorRef());
                return reinterpret_cast<INT_PTR>(ctx->hEditBrush.get());
            }
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, ctx->view->GetPalette().text_secondary.ToWin32ColorRef());
            return reinterpret_cast<INT_PTR>(ctx->hBgBrush.get());
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            const auto& palette = ctx->view->GetPalette();
            SetBkMode(hdc, OPAQUE);
            SetBkColor(hdc, palette.surface_elevated.ToWin32ColorRef());
            SetTextColor(hdc, palette.text_primary.ToWin32ColorRef());
            return reinterpret_cast<INT_PTR>(ctx->hEditBrush.get());
        }

        case WM_CTLCOLORLISTBOX: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            const auto& palette = ctx->view->GetPalette();
            SetBkMode(hdc, OPAQUE);
            SetBkColor(hdc, palette.surface_primary.ToWin32ColorRef());
            SetTextColor(hdc, palette.text_primary.ToWin32ColorRef());
            return reinterpret_cast<INT_PTR>(ctx->hPanelBrush.get());
        }

        case WM_SIZE: {
            if (!ctx || !ctx->hFileList) break;
            RECT rc{};
            GetClientRect(hwnd, &rc);
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;
            uint32_t dpi = ctx->dpi ? ctx->dpi : 96;

            int left_w = DesignSystem::ScaleForDpi(330, dpi);
            int margin = DesignSystem::ScaleForDpi(14, dpi);
            int right_x = margin + left_w + margin;
            int right_w = w - right_x - margin;
            if (right_w < DesignSystem::ScaleForDpi(200, dpi)) right_w = DesignSystem::ScaleForDpi(200, dpi);

            int r_top = DesignSystem::ScaleForDpi(18, dpi);
            int filter_x = right_x + DesignSystem::ScaleForDpi(200, dpi);
            int filter_w = std::max(DesignSystem::ScaleForDpi(100, dpi), right_w - DesignSystem::ScaleForDpi(200, dpi));
            SetWindowPos(ctx->hSelectAllBtn, nullptr, right_x, r_top, DesignSystem::ScaleForDpi(90, dpi), DesignSystem::ScaleForDpi(28, dpi), SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(ctx->hSelectNoneBtn, nullptr, right_x + DesignSystem::ScaleForDpi(98, dpi), r_top, DesignSystem::ScaleForDpi(90, dpi), DesignSystem::ScaleForDpi(28, dpi), SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(ctx->hFilterEdit, nullptr, filter_x, r_top, filter_w, DesignSystem::ScaleForDpi(28, dpi), SWP_NOZORDER | SWP_NOACTIVATE);

            int list_top = r_top + DesignSystem::ScaleForDpi(62, dpi);
            int list_h = std::max(DesignSystem::ScaleForDpi(100, dpi), h - list_top - DesignSystem::ScaleForDpi(80, dpi));
            SetWindowPos(ctx->hFileList, nullptr, right_x, list_top, right_w, list_h, SWP_NOZORDER | SWP_NOACTIVATE);

            int sum_y = list_top + list_h + DesignSystem::ScaleForDpi(8, dpi);
            SetWindowPos(ctx->hSummaryStatic, nullptr, right_x, sum_y, right_w, DesignSystem::ScaleForDpi(20, dpi), SWP_NOZORDER | SWP_NOACTIVATE);

            int bot_y = h - DesignSystem::ScaleForDpi(45, dpi);
            SetWindowPos(ctx->hNeverShowChk, nullptr, margin, bot_y + DesignSystem::ScaleForDpi(6, dpi), DesignSystem::ScaleForDpi(140, dpi), DesignSystem::ScaleForDpi(22, dpi), SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(ctx->hSaveTorrentBtn, nullptr, margin + DesignSystem::ScaleForDpi(150, dpi), bot_y, DesignSystem::ScaleForDpi(130, dpi), DesignSystem::ScaleForDpi(34, dpi), SWP_NOZORDER | SWP_NOACTIVATE);

            int btn_h = DesignSystem::ScaleForDpi(34, dpi);
            int ok_w = DesignSystem::ScaleForDpi(130, dpi);
            int can_w = DesignSystem::ScaleForDpi(100, dpi);
            int can_x = right_x + right_w - can_w;
            int ok_x = can_x - ok_w - DesignSystem::ScaleForDpi(10, dpi);
            int action_y = h - DesignSystem::ScaleForDpi(45, dpi);
            SetWindowPos(ctx->hCancelBtn, nullptr, can_x, action_y, can_w, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(ctx->hOkBtn, nullptr, ok_x, action_y, ok_w, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);

            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }

        case WM_MEASUREITEM: {
            auto* mi = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
            if (mi->CtlID == kAddTorFileList) {
                mi->itemHeight = DesignSystem::ScaleForDpi(28, ctx->dpi);
                return TRUE;
            }
            return FALSE;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rcClient{};
            GetClientRect(hwnd, &rcClient);
            FillRect(hdc, &rcClient, ctx->hBgBrush.get());

            const auto& pal = ctx->view ? ctx->view->GetPalette() : DesignSystem::GetRedesignPalette();
            int left_w = DesignSystem::ScaleForDpi(330, ctx->dpi);
            int margin = DesignSystem::ScaleForDpi(14, ctx->dpi);
            int footer_h = DesignSystem::ScaleForDpi(56, ctx->dpi);
            int footer_top = rcClient.bottom - footer_h;

            // Left pane card (clean rounded surface above the footer bar)
            RECT left_card{margin, margin, margin + left_w, std::max(margin + 20, footer_top - margin)};
            DrawRoundedBoxGdi(hdc, left_card, DesignSystem::ScaleForDpi(10, ctx->dpi),
                              pal.surface_primary, pal.border_subtle, 1);

            // Group labels on left pane (exact match to WM_CREATE control positions)
            SelectObject(hdc, ctx->hFontBold.get());
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());

            int lbl_x = margin + DesignSystem::ScaleForDpi(12, ctx->dpi);
            TextOutW(hdc, lbl_x, DesignSystem::ScaleForDpi(24, ctx->dpi), L"Management Mode", 15);
            TextOutW(hdc, lbl_x, DesignSystem::ScaleForDpi(78, ctx->dpi), L"Save Path", 9);
            TextOutW(hdc, lbl_x, DesignSystem::ScaleForDpi(180, ctx->dpi), L"Category", 8);
            TextOutW(hdc, lbl_x, DesignSystem::ScaleForDpi(260, ctx->dpi), L"Tags", 4);
            TextOutW(hdc, lbl_x, DesignSystem::ScaleForDpi(314, ctx->dpi), L"Transfer & Queue", 16);
            TextOutW(hdc, lbl_x, DesignSystem::ScaleForDpi(360, ctx->dpi), L"Stop Condition", 14);
            TextOutW(hdc, lbl_x, DesignSystem::ScaleForDpi(504, ctx->dpi), L"Content Layout", 14);

            // Header for file list on right pane
            int right_x = margin + left_w + DesignSystem::ScaleForDpi(12, ctx->dpi);
            int right_w = rcClient.right - right_x - margin;
            int hdr_y = DesignSystem::ScaleForDpi(50, ctx->dpi);
            int hdr_h = DesignSystem::ScaleForDpi(24, ctx->dpi);
            RECT hdr_rc{right_x, hdr_y, right_x + right_w, hdr_y + hdr_h};
            DrawRoundedBoxGdi(hdc, hdr_rc, DesignSystem::ScaleForDpi(4, ctx->dpi),
                              pal.surface_elevated, pal.border_subtle, 1);

            // Dedicated full-width bottom footer bar with 1px top hairline
            if (footer_top < rcClient.bottom) {
                ColorRgba footer_bg = (pal.mode == ThemeMode::kLight)
                    ? pal.surface_primary : ColorRgba{0x14, 0x14, 0x17, 255};
                ColorRgba hairline = (pal.mode == ThemeMode::kLight)
                    ? pal.border_subtle : ColorRgba{0xFF, 0xFF, 0xFF, 18};
                RECT footer_rc{0, footer_top, rcClient.right, rcClient.bottom};
                FillRectSolid(hdc, footer_rc, footer_bg);
                RECT footer_line{0, footer_top, rcClient.right, footer_top + 1};
                FillRectSolid(hdc, footer_line, hairline);
            }

            SelectObject(hdc, ctx->hFontBold.get());
            SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
            TextOutW(hdc, right_x + DesignSystem::ScaleForDpi(38, ctx->dpi), hdr_y + DesignSystem::ScaleForDpi(4, ctx->dpi), L"Name", 4);

            int size_col_w = DesignSystem::ScaleForDpi(110, ctx->dpi);
            int prio_col_w = DesignSystem::ScaleForDpi(90, ctx->dpi);
            int size_x = right_x + right_w - size_col_w - prio_col_w;
            int prio_x = right_x + right_w - prio_col_w;

            TextOutW(hdc, size_x, hdr_y + DesignSystem::ScaleForDpi(4, ctx->dpi), L"Size", 4);
            TextOutW(hdc, prio_x, hdr_y + DesignSystem::ScaleForDpi(4, ctx->dpi), L"Priority", 8);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
            if (!dis) return FALSE;

            if (dis->CtlID == kAddTorFileList) {
                if (dis->itemID == static_cast<UINT>(-1) || dis->itemID >= ctx->visible_node_indices.size()) return FALSE;
                int node_id = ctx->visible_node_indices[dis->itemID];
                const auto& node = ctx->all_nodes[node_id];

                HDC hdcItem = dis->hDC;
                RECT rc = dis->rcItem;

                const ThemePalette pal = ctx->view ? ctx->view->GetPalette() : DesignSystem::GetRedesignPalette();
                bool is_selected = (dis->itemState & ODS_SELECTED) != 0;
                ColorRgba row_bg = is_selected ? pal.surface_selected : ((dis->itemID % 2 == 0) ? pal.surface_primary : pal.app_background);
                win32::UniqueHBrush brBg(CreateSolidBrush(row_bg.ToWin32ColorRef()));
                FillRect(hdcItem, &rc, brBg.get());
                if (is_selected) {
                    RECT accent_bar{rc.left, rc.top, rc.left + DesignSystem::ScaleForDpi(3, ctx->dpi), rc.bottom};
                    FillRectSolid(hdcItem, accent_bar, pal.accent_primary);
                }

                int indent = node.depth * DesignSystem::ScaleForDpi(18, ctx->dpi) + DesignSystem::ScaleForDpi(8, ctx->dpi);

                // Caret expand/collapse glyph if folder
                if (node.is_dir) {
                    RECT caret_rc{rc.left + indent - DesignSystem::ScaleForDpi(14, ctx->dpi), rc.top + (rc.bottom - rc.top) / 2 - 4,
                                  rc.left + indent - DesignSystem::ScaleForDpi(6, ctx->dpi), rc.top + (rc.bottom - rc.top) / 2 + 4};
                    int cx = (caret_rc.left + caret_rc.right) / 2;
                    int cy = (caret_rc.top + caret_rc.bottom) / 2;
                    DrawCaretGlyphGdi(hdcItem, cx, cy, pal.text_muted, !node.expanded);
                }

                // Checkbox
                RECT chk_rc{rc.left + indent, rc.top + (rc.bottom - rc.top) / 2 - DesignSystem::ScaleForDpi(7, ctx->dpi),
                            rc.left + indent + DesignSystem::ScaleForDpi(14, ctx->dpi), rc.top + (rc.bottom - rc.top) / 2 + DesignSystem::ScaleForDpi(7, ctx->dpi)};

                if (node.check_state == 1) {
                    DrawCheckboxGdi(hdcItem, chk_rc, true, pal);
                } else if (node.check_state == 2) { // Partial
                    DrawRoundedBoxGdi(hdcItem, chk_rc, 4, ColorRgba{pal.accent_primary.r, pal.accent_primary.g, pal.accent_primary.b, 200}, pal.accent_primary, 1);
                    RECT bar{chk_rc.left + 3, chk_rc.top + (chk_rc.bottom - chk_rc.top) / 2 - 1, chk_rc.right - 3, chk_rc.top + (chk_rc.bottom - chk_rc.top) / 2 + 1};
                    FillRectSolid(hdcItem, bar, ColorRgba{255, 255, 255, 255});
                } else {
                    DrawCheckboxGdi(hdcItem, chk_rc, false, pal);
                }

                // Icon
                int icon_x = rc.left + indent + DesignSystem::ScaleForDpi(20, ctx->dpi);
                int icon_y = rc.top + (rc.bottom - rc.top) / 2 - DesignSystem::ScaleForDpi(8, ctx->dpi);
                int icon_sz = DesignSystem::ScaleForDpi(16, ctx->dpi);

                if (node.is_dir) {
                    // Golden yellow folder icon
                    RECT f_top{icon_x, icon_y + 1, icon_x + icon_sz / 2, icon_y + 4};
                    FillRectSolid(hdcItem, f_top, ColorRgba{0xF5, 0xB0, 0x41, 255});
                    RECT f_body{icon_x, icon_y + 3, icon_x + icon_sz, icon_y + icon_sz};
                    DrawRoundedBoxGdi(hdcItem, f_body, 3, ColorRgba{0xFA, 0xCA, 0x64, 255}, ColorRgba{0xE6, 0x9B, 0x20, 255}, 1);
                } else {
                    // Colorful file type icon
                    FormattedTaskRow dummy_row;
                    dummy_row.display_filename = WToUtf8(node.name);
                    DrawFileTypeIconGdi(hdcItem, icon_x, icon_y, icon_sz, icon_sz, dummy_row, ctx->view ? ctx->view->GetPalette() : DesignSystem::GetRedesignPalette());
                }

                // File name
                int name_x = icon_x + icon_sz + DesignSystem::ScaleForDpi(8, ctx->dpi);
                int size_col_w = DesignSystem::ScaleForDpi(110, ctx->dpi);
                int prio_col_w = DesignSystem::ScaleForDpi(90, ctx->dpi);
                int size_x = rc.right - size_col_w - prio_col_w;
                int prio_x = rc.right - prio_col_w;

                RECT name_rc{name_x, rc.top, size_x - DesignSystem::ScaleForDpi(6, ctx->dpi), rc.bottom};
                SelectObject(hdcItem, node.is_dir ? ctx->hFontBold.get() : ctx->hFontBody.get());
                SetBkMode(hdcItem, TRANSPARENT);
                SetTextColor(hdcItem, is_selected ? pal.text_primary.ToWin32ColorRef() : (node.is_dir ? pal.text_primary.ToWin32ColorRef() : pal.text_secondary.ToWin32ColorRef()));
                DrawTextW(hdcItem, node.name.c_str(), -1, &name_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                // Size
                RECT sz_rc{size_x, rc.top, prio_x - DesignSystem::ScaleForDpi(6, ctx->dpi), rc.bottom};
                SelectObject(hdcItem, ctx->hFontSmall.get());
                SetTextColor(hdcItem, pal.text_secondary.ToWin32ColorRef());
                std::wstring sz_txt = Utf8ToW(FormatAddTorrentBytes(node.size));
                DrawTextW(hdcItem, sz_txt.c_str(), -1, &sz_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

                // Priority
                RECT prio_rc{prio_x, rc.top, rc.right - DesignSystem::ScaleForDpi(6, ctx->dpi), rc.bottom};
                DrawTextW(hdcItem, node.is_dir ? L"" : L"Normal", -1, &prio_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

                return TRUE;
            }

            // Buttons
            HDC hdcBtn = dis->hDC;
            RECT rcBtn = dis->rcItem;
            bool is_selected = (dis->itemState & ODS_SELECTED) != 0;
            bool is_focused  = (dis->itemState & ODS_FOCUS) != 0;
            FillRect(hdcBtn, &rcBtn, ctx->hBgBrush.get());

            if (dis->CtlID == kAddTorOkBtn) { // Primary Coral Red
                const auto& accent = ctx->view->GetPalette().accent_primary;
                ColorRgba bg_col = is_selected ? accent.Interpolate(ColorRgba{0, 0, 0, 255}, 0.15f) : (is_focused ? accent.Interpolate(ColorRgba{255, 255, 255, 255}, 0.12f) : accent);
                DrawRoundedBoxGdi(hdcBtn, rcBtn, DesignSystem::ScaleForDpi(8, ctx->dpi), bg_col, bg_col, 0);
                SelectObject(hdcBtn, ctx->hFontBold.get());
                SetTextColor(hdcBtn, RGB(255, 255, 255));
                SetBkMode(hdcBtn, TRANSPARENT);
                DrawTextW(hdcBtn, L"Add Torrent", -1, &rcBtn, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                return TRUE;
            } else if (dis->CtlID == kAddTorCancelBtn || dis->CtlID == kAddTorBrowseBtn ||
                       dis->CtlID == kAddTorSelectAllBtn || dis->CtlID == kAddTorSelectNoneBtn || dis->CtlID == kAddTorSaveTorrentBtn) {
                const auto& pal = ctx->view->GetPalette();
                ColorRgba bg_col = is_selected ? pal.surface_pressed : pal.surface_primary;
                ColorRgba border_col = is_focused ? pal.border_focus : pal.border_subtle;
                DrawRoundedBoxGdi(hdcBtn, rcBtn, DesignSystem::ScaleForDpi(6, ctx->dpi), bg_col, border_col, 1);
                SelectObject(hdcBtn, ctx->hFontBody.get());
                SetTextColor(hdcBtn, pal.text_primary.ToWin32ColorRef());
                SetBkMode(hdcBtn, TRANSPARENT);

                const wchar_t* label = L"";
                if (dis->CtlID == kAddTorCancelBtn) label = L"Cancel";
                else if (dis->CtlID == kAddTorBrowseBtn) label = L"...";
                else if (dis->CtlID == kAddTorSelectAllBtn) label = L"Select All";
                else if (dis->CtlID == kAddTorSelectNoneBtn) label = L"Select None";
                else if (dis->CtlID == kAddTorSaveTorrentBtn) label = L"Save .torrent...";

                DrawTextW(hdcBtn, label, -1, &rcBtn, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                return TRUE;
            }
            return FALSE;
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);

            if (id == kAddTorBrowseBtn && code == BN_CLICKED) {
                std::string chosen = ctx->target_save_dir;
                if (SelectFolderWithDialogWin32(hwnd, chosen)) {
                    ctx->target_save_dir = chosen;
                    SetWindowTextW(ctx->hSaveDirEdit, Utf8ToW(chosen).c_str());
                }
                return 0;
            } else if (id == kAddTorSaveTorrentBtn && code == BN_CLICKED) {
                std::filesystem::path source(ctx->torrent_file_path);
                if (source.empty() || !std::filesystem::is_regular_file(source)) {
                    MessageBoxW(hwnd, L"The source torrent file is no longer available.", L"Save Torrent", MB_OK | MB_ICONWARNING);
                    return 0;
                }
                std::wstring source_name = source.filename().wstring();
                std::array<wchar_t, MAX_PATH> destination{};
                const size_t copy_len = std::min(source_name.size(), destination.size() - 1);
                std::copy_n(source_name.data(), copy_len, destination.data());
                OPENFILENAMEW dialog{};
                dialog.lStructSize = sizeof(dialog);
                dialog.hwndOwner = hwnd;
                dialog.lpstrFile = destination.data();
                dialog.nMaxFile = static_cast<DWORD>(destination.size());
                dialog.lpstrFilter = L"BitTorrent files (*.torrent)\0*.torrent\0All files (*.*)\0*.*\0\0";
                dialog.nFilterIndex = 1;
                dialog.lpstrDefExt = L"torrent";
                dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT;
                if (GetSaveFileNameW(&dialog) && !CopyFileW(source.c_str(), destination.data(), FALSE)) {
                    DWORD error = GetLastError();
                    std::wstring message = L"Could not save the torrent file (Windows error " + std::to_wstring(error) + L").";
                    MessageBoxW(hwnd, message.c_str(), L"Save Torrent", MB_OK | MB_ICONERROR);
                }
                return 0;
            } else if (id == kAddTorSelectAllBtn && code == BN_CLICKED) {
                if (!ctx->all_nodes.empty()) {
                    ctx->SetNodeChecked(0, true);
                    ctx->UpdateCheckStatesFromLeaves();
                    ctx->SyncToFileInfo();
                    ctx->RebuildVisibleList();
                    SetWindowTextW(ctx->hSummaryStatic, ctx->GetSummaryText().c_str());
                }
                return 0;
            } else if (id == kAddTorSelectNoneBtn && code == BN_CLICKED) {
                if (!ctx->all_nodes.empty()) {
                    ctx->SetNodeChecked(0, false);
                    ctx->UpdateCheckStatesFromLeaves();
                    ctx->SyncToFileInfo();
                    ctx->RebuildVisibleList();
                    SetWindowTextW(ctx->hSummaryStatic, ctx->GetSummaryText().c_str());
                }
                return 0;
            } else if (id == kAddTorFilterEdit && code == EN_CHANGE) {
                wchar_t buf[256]{};
                GetWindowTextW(ctx->hFilterEdit, buf, 255);
                ctx->filter_text = WToUtf8(buf);
                ctx->RebuildVisibleList();
                return 0;
            } else if (id == kAddTorFileList && code == LBN_SELCHANGE) {
                LRESULT cur = SendMessageW(ctx->hFileList, LB_GETCURSEL, 0, 0);
                if (cur >= 0 && static_cast<size_t>(cur) < ctx->visible_node_indices.size()) {
                    int node_id = ctx->visible_node_indices[static_cast<size_t>(cur)];
                    ctx->ToggleNode(node_id);
                    SetWindowTextW(ctx->hSummaryStatic, ctx->GetSummaryText().c_str());
                }
                return 0;
            } else if (id == kAddTorFileList && code == LBN_DBLCLK) {
                LRESULT cur = SendMessageW(ctx->hFileList, LB_GETCURSEL, 0, 0);
                if (cur >= 0 && static_cast<size_t>(cur) < ctx->visible_node_indices.size()) {
                    int node_id = ctx->visible_node_indices[static_cast<size_t>(cur)];
                    if (ctx->all_nodes[node_id].is_dir) {
                        ctx->all_nodes[node_id].expanded = !ctx->all_nodes[node_id].expanded;
                        ctx->RebuildVisibleList();
                    }
                }
                return 0;
            } else if ((id == kAddTorOkBtn || id == IDOK) && (code == BN_CLICKED || code == 0 || code == 1)) {
                // Ensure at least one file is selected
                bool any_selected = false;
                if (ctx->info) {
                    for (const auto& f : ctx->info->files) {
                        if (f.selected) { any_selected = true; break; }
                    }
                }
                if (!any_selected) {
                    MessageBoxW(hwnd, L"Select at least one file to continue download.", L"No Files Selected", MB_OK | MB_ICONWARNING);
                    return 0;
                }

                // Read save dir
                wchar_t dir_buf[MAX_PATH]{};
                GetWindowTextW(ctx->hSaveDirEdit, dir_buf, MAX_PATH - 1);
                std::string sd = WToUtf8(dir_buf);
                if (!sd.empty()) ctx->target_save_dir = sd;

                ctx->start_immediately = (SendMessageW(ctx->hStartChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                ctx->add_to_queue_top = (SendMessageW(ctx->hQueueTopChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                ctx->skip_hash_check = (SendMessageW(ctx->hSkipHashChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                ctx->sequential_download = (SendMessageW(ctx->hSequentialChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                ctx->first_last_piece_priority = (SendMessageW(ctx->hFirstLastChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                ctx->remember_save_path = (SendMessageW(ctx->hRememberPathChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                ctx->use_incomplete_path = (SendMessageW(ctx->hIncompleteChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                ctx->never_show_again = (SendMessageW(ctx->hNeverShowChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
                wchar_t category_buf[64]{};
                const LRESULT category_index = SendMessageW(ctx->hCategoryCombo, CB_GETCURSEL, 0, 0);
                if (category_index >= 0) {
                    SendMessageW(ctx->hCategoryCombo, CB_GETLBTEXT, category_index, reinterpret_cast<LPARAM>(category_buf));
                    ctx->selected_category = WToUtf8(category_buf);
                    if (ctx->selected_category == "(None)") ctx->selected_category = "General";
                }

                ctx->accepted = true;
                DestroyWindow(hwnd);
                return 0;
            } else if ((id == kAddTorCancelBtn || id == IDCANCEL) && (code == BN_CLICKED || code == 0 || code == 1)) {
                ctx->accepted = false;
                DestroyWindow(hwnd);
                return 0;
            }
            return 0;
        }

        case WM_CLOSE:
            ctx->accepted = false;
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            ctx->hFontTitle.reset();
            ctx->hFontBody.reset();
            ctx->hFontBold.reset();
            ctx->hFontSmall.reset();
            ctx->hBgBrush.reset();
            ctx->hPanelBrush.reset();
            ctx->hEditBrush.reset();
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool ShowAddTorrentDialogWin32(
    HWND hwnd_parent,
    DesktopView& view,
    DownloadController& controller,
    torrent::TorrentInfo& info,
    const std::string& torrent_file_path,
    const std::string& initial_save_dir,
    bool start_immediately,
    std::string* selected_save_dir,
    bool* selected_start_immediately,
    std::string* selected_category) {

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    static bool class_registered = false;
    if (!class_registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = AddTorrentDialogProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        HICON hAppIcon = CreateRadiumAppIcon();
        wc.hIcon = hAppIcon ? hAppIcon : LoadIconW(nullptr, IDI_APPLICATION);
        wc.hIconSm = hAppIcon;
        wc.lpszClassName = L"Radium_AddTorrentDlgClass";
        RegisterClassExW(&wc);
        class_registered = true;
    }

    uint32_t dpi = view.GetMetrics().dpi;
    if (dpi == 0) dpi = 96;

    std::string s_dir = initial_save_dir;
    if (s_dir.empty()) {
        auto settings = controller.GetSettings();
        s_dir = settings.last_download_dir.empty() ? settings.default_download_dir : settings.last_download_dir;
    }

    AddTorrentDialogContext ctx;
    ctx.owner = hwnd_parent;
    ctx.view = &view;
    ctx.controller = &controller;
    ctx.info = &info;
    ctx.torrent_file_path = torrent_file_path;
    ctx.target_save_dir = s_dir;
    ctx.start_immediately = start_immediately;
    ctx.dpi = dpi;

    int dlg_w = DesignSystem::ScaleForDpi(1040, dpi);
    int dlg_h = DesignSystem::ScaleForDpi(660, dpi);

    RECT work_rc{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work_rc, 0);
    int screen_w = work_rc.right - work_rc.left;
    int screen_h = work_rc.bottom - work_rc.top;
    if (screen_w <= 0) screen_w = GetSystemMetrics(SM_CXSCREEN);
    if (screen_h <= 0) screen_h = GetSystemMetrics(SM_CYSCREEN);

    int dlg_x = work_rc.left + (screen_w - dlg_w) / 2;
    int dlg_y = work_rc.top + (screen_h - dlg_h) / 2;

    HWND hDlg = CreateWindowExW(
        (hwnd_parent ? 0 : WS_EX_APPWINDOW) | WS_EX_CONTROLPARENT,
        L"Radium_AddTorrentDlgClass",
        Utf8ToW("Add Torrent \u2014 " + (info.name.empty() ? "Radium" : info.name)).c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        dlg_x, dlg_y, dlg_w, dlg_h,
        hwnd_parent, nullptr, hInst, &ctx);

    if (!hDlg) return false;
    ctx.hDlg = hDlg;

    ApplyWindowGlassBackdropWin32(hDlg, view.GetPalette(), true);

    if (hwnd_parent && IsWindow(hwnd_parent)) {
        EnableWindow(hwnd_parent, FALSE);
    }

    ShowWindow(hDlg, SW_SHOWNORMAL);
    BringWindowToTop(hDlg);
    SetForegroundWindow(hDlg);
    SetActiveWindow(hDlg);
    SetFocus(ctx.hFilterEdit);

    MSG msg{};
    while (IsWindow(hDlg) && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                SendMessageW(hDlg, WM_COMMAND, MAKEWPARAM(kAddTorCancelBtn, BN_CLICKED), reinterpret_cast<LPARAM>(ctx.hCancelBtn));
                break;
            } else if (msg.wParam == VK_RETURN && GetFocus() != ctx.hBrowseBtn && GetFocus() != ctx.hCancelBtn) {
                SendMessageW(hDlg, WM_COMMAND, MAKEWPARAM(kAddTorOkBtn, BN_CLICKED), reinterpret_cast<LPARAM>(ctx.hOkBtn));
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

    if (hwnd_parent && IsWindow(hwnd_parent)) {
        EnableWindow(hwnd_parent, TRUE);
        SetForegroundWindow(hwnd_parent);
        InvalidateRect(hwnd_parent, nullptr, TRUE);
    }

    if (ctx.accepted) {
        if (selected_save_dir) *selected_save_dir = ctx.target_save_dir;
        if (selected_start_immediately) *selected_start_immediately = ctx.start_immediately;
        if (selected_category) *selected_category = ctx.selected_category;
    }

    return ctx.accepted;
}


} // namespace radium::ui
#endif
