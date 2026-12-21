#pragma once
// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Telemetry-Free Bug Diagnostics Bundle Generator

#include <filesystem>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace radium::ui {

struct DiagnosticsBundleResult {
    bool ok{false};
    std::filesystem::path zip_path;
    std::filesystem::path staging_dir;
    std::string system_specs_summary;
    std::string github_issue_url;
    std::string error_message;
    bool log_included{false};
    bool host_policy_included{false};
};

// Bundles the last 5,000 lines of debug.log (redacted), a sanitized
// host_policy.db (schema + cap limits only, host strings redacted), and
// system specs into a temporary .zip archive.
DiagnosticsBundleResult CreateDiagnosticsBundle(
    const std::filesystem::path& state_db_path,
    const std::string& app_version);

// Launches the user's default browser with a pre-filled GitHub Issue URL
// and shows a confirmation dialog with the .zip path ready to drag-and-drop.
#ifdef _WIN32
void RunReportBugWithDiagnosticsFlow(
    HWND hwnd_parent,
    const std::filesystem::path& state_db_path,
    const std::string& app_version);
#endif

} // namespace radium::ui
