// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Supervised External Archive Extractor (7-Zip / NanaZip / PeaZip)
// Inspired by MDM's crates/extract/src/external.rs and crates/extract/src/supervise.rs.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "common/types.hpp"

namespace radium::archive {

struct ExtractLimits {
    uint64_t max_total_bytes{10ULL * 1024 * 1024 * 1024}; // 10 GiB default
    uint64_t max_entries{100000};
    uint32_t timeout_ms{120000};
};

struct ExtractReport {
    uint64_t extracted_files{0};
    uint64_t extracted_bytes{0};
    std::vector<std::string> relative_paths;
};

// Returns candidate 7-Zip executable paths in lookup order using an injectable
// environment lookup function (makes discovery testable without touching the host).
std::vector<std::filesystem::path> Get7ZipCandidatePaths(
    const std::function<std::optional<std::string>(std::string_view)>& getenv_fn);

// Locates the first existing 7-Zip / 7za / NanaZipC / PeaZip 7z executable on disk.
std::optional<std::filesystem::path> Find7ZipBinary();

// Audits an entire extracted directory tree against safe relative-path rules
// (no `..`, no ADS, no symlinks escaping root) and enforces byte/entry limits.
Result<ExtractReport> ValidateExtractedTree(
    const std::filesystem::path& staging_dir,
    const ExtractLimits& limits = {});

// Builds the 7-Zip command line arguments without ever placing passwords on the
// command line (passwords are fed via stdin when present).
std::vector<std::string> Build7ZipExtractArgs(
    const std::filesystem::path& archive_path,
    const std::filesystem::path& staging_dir,
    bool test_only);

// Runs 7-Zip inside a Windows Job Object (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE),
// feeding optional password on stdin, enforcing timeout/cancel and staging limits,
// and validating the resulting file tree before returning.
Result<ExtractReport> RunSupervised7Zip(
    const std::filesystem::path& tool_path,
    const std::filesystem::path& archive_path,
    const std::filesystem::path& staging_dir,
    const std::optional<std::string>& password,
    bool test_only,
    std::atomic<bool>& cancel_flag,
    const ExtractLimits& limits = {});

// Tries extracting or testing an archive without a password first, then iterates through
// a saved password list (passwords are fed strictly via stdin, never command line).
Result<ExtractReport> RunSupervised7ZipWithPasswordList(
    const std::filesystem::path& tool_path,
    const std::filesystem::path& archive_path,
    const std::filesystem::path& staging_dir,
    const std::vector<std::string>& saved_passwords,
    bool test_only,
    std::atomic<bool>& cancel_flag,
    std::optional<std::string>* out_matched_password = nullptr,
    const ExtractLimits& limits = {});

// Moves a file or directory to the Windows Recycle Bin (FOF_ALLOWUNDO | FOF_SILENT).
bool MoveToRecycleBinWindows(const std::filesystem::path& path);

// Safe in-place archive extraction using hatch_inplace.hpp planner + password-list retry.
// Optionally moves the source archive to the Windows Recycle Bin only on full success.
Result<ExtractReport> RunInPlace7ZipExtract(
    const std::filesystem::path& tool_path,
    const std::filesystem::path& archive_path,
    const std::vector<std::string>& saved_passwords,
    bool delete_archive_on_success,
    std::atomic<bool>& cancel_flag,
    std::filesystem::path* out_extracted_dir = nullptr,
    const ExtractLimits& limits = {});

} // namespace radium::archive
