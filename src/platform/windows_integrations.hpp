// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Windows OS & Workflow Integrations
// Covers Mark-of-the-Web (Zone.Identifier), Sleep Inhibition, Run-at-Login,
// radium:// URL Scheme, .torrent Association, OLE IDropTarget, and Post-Completion Actions.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "application/interfaces.hpp"
#include "common/types.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace radium::platform {

class WindowsIntegrations {
public:
    // Mark-of-the-Web (Zone.Identifier ADS)
    static bool KeepsZoneInformation(std::optional<uint32_t> machine_policy, std::optional<uint32_t> user_policy);
    static bool WriteZoneIdentifier(
        const std::filesystem::path& file_path,
        const std::string& url,
        const std::string& referrer = "",
        bool user_option_enabled = true);
    // Reads the :Zone.Identifier NTFS ADS for an existing regular file (returns std::nullopt if absent or non-Windows).
    static std::optional<std::string> ReadZoneIdentifier(const std::filesystem::path& file_path);

    // System Sleep Inhibition while downloads are active
    static void SetDownloadKeepAlive(bool active);
    // Returns true when the active Windows network connection is metered (fixed/variable/roaming/over-limit).
    static bool IsMeteredNetwork();

    // Run-at-Login (HKCU\Software\Microsoft\Windows\CurrentVersion\Run)
    static bool SetRunAtLogin(bool enable);
    static bool IsRunAtLoginEnabled();

    // radium:// URL scheme & .torrent file association (HKCU\Software\Classes)
    static bool RegisterUrlScheme(const std::string& scheme = "radium");
    static bool UnregisterUrlScheme(const std::string& scheme = "radium");
    static bool RegisterTorrentAssociation();

    // Parses a radium:// URI (e.g. "radium://add?url=https%3A%2F%2F..." or "radium://wake")
    struct LaunchUri {
        bool valid{false};
        bool wake_only{false};
        std::string url;
    };
    static LaunchUri ParseLaunchUri(const std::string& raw);

    // Case-insensitive helpers for .torrent file paths, magnet URIs, and GUI CLI launch targets
    static bool IsTorrentFilePath(std::string_view path);
    static bool IsMagnetUri(std::string_view uri);
    static std::vector<std::string> ExtractGuiLaunchTargets(int argc, const char* const* argv);

    // Post-completion per-task action (Open file, Open folder, Restart system)
    static void ExecutePostCompletionAction(
        PostCompletionAction action,
        const std::filesystem::path& target_path);

#ifdef _WIN32
    // Query a REG_SZ value with optional WOW64 view (0 = default, 32 = WOW64_32KEY, 64 = WOW64_64KEY).
    static std::optional<std::wstring> ReadRegistryStringWow64(
        HKEY root,
        const std::wstring& subkey,
        const std::wstring& value_name,
        int wow64_bits = 0);

    // Native Windows WinRT Toast Notification (returns false if Toast API/AppID is unavailable
    // so callers can fall back to Shell_NotifyIconW balloon notifications).
    static bool ShowToastNotification(
        const std::wstring& title,
        const std::wstring& body,
        const std::wstring& app_id = L"Radium.DownloadManager");

    // COM OLE IDropTarget supporting UniformResourceLocatorW, CF_UNICODETEXT, and CF_HDROP
    static bool RegisterWindowDropTarget(
        HWND hwnd,
        std::function<void(const std::string&)> on_drop,
        std::function<void(bool)> on_drag_state = nullptr);
    static bool IsProcessElevated();
    static void RevokeWindowDropTarget(HWND hwnd);
#endif
};

// Concrete implementation of application::IPlatformServices for Win32
class WindowsPlatformServices final : public application::IPlatformServices {
public:
    void TriggerSystemShutdown() override {
        WindowsIntegrations::ExecutePostCompletionAction(PostCompletionAction::kRestartSystem, {});
    }
    void TriggerSystemSleep() override {
        WindowsIntegrations::SetDownloadKeepAlive(false);
    }
    bool IsElevatedOrAdmin() const override {
        return WindowsIntegrations::IsProcessElevated();
    }
};

} // namespace radium::platform
