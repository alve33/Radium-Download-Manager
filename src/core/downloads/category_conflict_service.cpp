// SPDX-License-Identifier: Apache-2.0
#include "core/download_controller.hpp"
#include "core/detail/controller_helpers.hpp"
#include "brisk_engine/http_client.hpp"
#include "engine_stream/video_extractor.hpp"
#include "mega/mega_engine.h"
#include "mega/mega_url_parser.h"

#include "common/central_config.hpp"
#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"
#include "common/logger.hpp"
#include "common/path_sanitizer.hpp"
#include "common/startup_diagnostic.hpp"
#include "platform/windows_integrations.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <iomanip>
#include <optional>
#include <set>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace radium {

using namespace radium::detail;

std::string DownloadController::DetermineCategoryImpl(const AppSettings& settings, const std::string& filename, const std::string& url) {
    // 1. Site rules: Domain -> Category check
    if (!url.empty()) {
        std::string host = ExtractHostFromUrl(url);
        if (!host.empty()) {
            auto it = settings.site_rules.find(host);
            if (it != settings.site_rules.end()) {
                const std::string& val = it->second;
                if (val == "Video" || val == "Audio" || val == "Compressed" ||
                    val == "Documents" || val == "Programs" || val == "General") {
                    return val;
                }
            }
        }
    }

    // 2. Custom extension mapping
    std::string ext = ExtractExtensionLower(filename);
    if (!ext.empty()) {
        auto it = settings.custom_extension_categories.find(ext);
        if (it != settings.custom_extension_categories.end() && !it->second.empty()) {
            return it->second;
        }
    }

    // 3. Fallback to standard extension inference
    return InferCategoryFromFilename(filename);
}

std::string DownloadController::DetermineCategory(const std::string& filename, const std::string& url) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return DetermineCategoryImpl(m_settings, filename, url);
}

std::filesystem::path DownloadController::ResolveCategorySaveDirImpl(
    const AppSettings& settings, const std::filesystem::path& default_dir, const std::string& category, const std::string& url) {
    (void)url;
    if (!settings.enable_category_subfolders) {
        return default_dir;
    }
    if (category.empty() || category == "General" || category == "All") {
        return default_dir;
    }
    std::string safe_cat = PathSanitizer::SanitizeFileName(category);
    if (safe_cat.empty() || safe_cat == "." || safe_cat == "..") {
        return default_dir;
    }
    return default_dir / safe_cat;
}

std::filesystem::path DownloadController::ResolveCategorySaveDir(const std::string& category, const std::string& url) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return ResolveCategorySaveDirImpl(m_settings, m_cfg.default_download_dir, category, url);
}


core::DuplicateMatch DownloadController::CheckDuplicateTask(
    const std::string& url,
    const std::string& file_name,
    uint64_t file_size,
    const std::string& etag,
    const std::string& exclude_task_id) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return core::DuplicateDetector::FindDuplicate(m_tasks, url, file_name, file_size, etag, exclude_task_id);
}

core::DuplicateMatch DownloadController::CheckDestinationConflict(
    const std::string& save_dir,
    const std::string& file_name,
    const std::string& exclude_task_id) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return core::DuplicateDetector::FindDestinationConflict(m_tasks, save_dir, file_name, exclude_task_id);
}

std::string DownloadController::ResolveAvailableFileName(
    const std::string& save_dir,
    const std::string& file_name,
    const std::string& exclude_task_id) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::string base_name = PathSanitizer::SanitizeFileName(file_name);
    if (base_name.empty()) base_name = "download.bin";
    std::string dir = save_dir.empty()
        ? (m_settings.last_download_dir.empty() ? m_settings.default_download_dir : m_settings.last_download_dir)
        : save_dir;
    if (dir.empty()) dir = m_cfg.default_download_dir.string();

    std::error_code ec;
    auto is_free = [&](const std::string& cand) {
        std::filesystem::path p = PathSanitizer::Utf8ToPath(dir) / PathSanitizer::Utf8ToPath(cand);
        std::filesystem::path part_p = p;
        part_p += ".part";
        if (std::filesystem::exists(p, ec) || std::filesystem::exists(part_p, ec)) {
            return false;
        }
        return core::DuplicateDetector::FindDestinationConflict(m_tasks, dir, cand, exclude_task_id, true).kind ==
               core::DuplicateKind::kNone;
    };

    if (is_free(base_name)) return base_name;

    std::filesystem::path bp = PathSanitizer::Utf8ToPath(base_name);
    std::string stem = PathSanitizer::PathToUtf8(bp.stem());
    std::string ext = PathSanitizer::PathToUtf8(bp.extension());
    for (int i = 1; i <= 9999; ++i) {
        std::string cand = stem + " (" + std::to_string(i) + ")" + ext;
        if (is_free(cand)) return cand;
    }
    return base_name;
}

DownloadController::IncomingConflictReport DownloadController::InspectIncomingDownload(
    const TaskModel& candidate,
    const std::string& exclude_task_id) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    IncomingConflictReport report;

    std::string fn = candidate.file_name;
    if (fn.empty()) {
        if (candidate.url.find("youtube.com") != std::string::npos || candidate.url.find("youtu.be") != std::string::npos) {
            fn = "youtube_video.mp4";
        } else {
            std::string fallback_ext = (candidate.task_type == TaskType::kHttpFile) ? "" : candidate.stream_options.output_format;
            fn = PathSanitizer::ExtractFromUrl(candidate.url, fallback_ext);
        }
    } else {
        fn = PathSanitizer::SanitizeFileName(fn);
    }

    std::string cat = candidate.category;
    if (cat.empty() || cat == "General") {
        cat = DetermineCategoryImpl(m_settings, fn, candidate.url);
    }

    std::string sd = candidate.save_dir;
    if (sd.empty()) {
        if (!m_settings.last_download_dir.empty()) {
            sd = m_settings.last_download_dir;
        } else {
            sd = ResolveCategorySaveDirImpl(m_settings, m_cfg.default_download_dir, cat, candidate.url).string();
        }
    }

    report.resolved_save_dir = sd;
    report.resolved_file_name = fn;
    if (!sd.empty() && !fn.empty()) {
        report.target_path = PathSanitizer::PathToUtf8(PathSanitizer::Utf8ToPath(sd) / PathSanitizer::Utf8ToPath(fn));
    }

    // 1. Check URL / Name+Size / ETag duplicate across existing tasks
    auto dup = core::DuplicateDetector::FindDuplicate(
        m_tasks, candidate.url, fn, candidate.total_bytes, candidate.etag, exclude_task_id);

    // 2. Check destination reservation by active/queued/paused tasks
    auto reserved = (!sd.empty() && !fn.empty())
        ? core::DuplicateDetector::FindDestinationConflict(m_tasks, sd, fn, exclude_task_id, true)
        : core::DuplicateMatch{core::DuplicateKind::kNone, {}};
    if (reserved.kind != core::DuplicateKind::kNone) {
        report.destination_reserved_by_task = true;
        report.overwrite_allowed = false;
    }

    // 2b. Check concurrent pending speculative transactions
    int64_t my_tx_created_us = 0;
    if (!exclude_task_id.empty()) {
        auto my_it = m_pending_txs.find(exclude_task_id);
        if (my_it != m_pending_txs.end()) {
            my_tx_created_us = my_it->second->metrics.t3_tx_created_us;
        }
    }
    std::optional<TaskModel> pending_same_url;
    std::optional<TaskModel> pending_same_dest;
    for (const auto& [tx_id, tx] : m_pending_txs) {
        if (!exclude_task_id.empty() && tx_id == exclude_task_id) continue;
        std::lock_guard<std::mutex> tx_lk(tx->mu);
        if (tx->cancelled || tx->state == SpeculativeTxState::kConflictRejected || tx->accepted) continue;
        if (my_tx_created_us > 0 &&
            (tx->metrics.t3_tx_created_us > my_tx_created_us ||
             (tx->metrics.t3_tx_created_us == my_tx_created_us && tx_id > exclude_task_id))) {
            continue;
        }
        if (!candidate.url.empty() && tx->draft_task.url == candidate.url && !pending_same_url.has_value()) {
            pending_same_url = tx->draft_task;
        }
        if (!sd.empty() && !fn.empty() &&
            tx->draft_task.save_dir == sd && tx->draft_task.file_name == fn &&
            !pending_same_dest.has_value()) {
            pending_same_dest = tx->draft_task;
            report.destination_reserved_by_task = true;
            report.overwrite_allowed = false;
        }
    }

    // 3. Check physical file on disk
    std::error_code ec;
    if (!sd.empty() && !fn.empty()) {
        std::filesystem::path target_p = PathSanitizer::Utf8ToPath(sd) / PathSanitizer::Utf8ToPath(fn);
        if (std::filesystem::exists(target_p, ec)) {
            report.destination_exists_on_disk = true;
        }
    }

    // Classify in strict priority order:
    // (a) Same download already active/queued
    if (dup.kind != core::DuplicateKind::kNone &&
        (dup.matched_task.state == TaskState::kQueued ||
         dup.matched_task.state == TaskState::kProbing ||
         dup.matched_task.state == TaskState::kDownloading ||
         dup.matched_task.state == TaskState::kMuxing ||
         dup.matched_task.state == TaskState::kVerifying ||
         dup.matched_task.state == TaskState::kFinalizing)) {
        report.kind = IncomingConflictKind::kActiveOrQueuedSameDownload;
        report.matched_task = dup.matched_task;
        report.overwrite_allowed = false;
        return report;
    }

    // (b) Previous partial download exists (paused/failed task with progress/part_path, or .part on disk)
    if (dup.kind != core::DuplicateKind::kNone &&
        (dup.matched_task.state == TaskState::kPaused || dup.matched_task.state == TaskState::kFailed)) {
        bool has_part = !dup.matched_task.part_path.empty() &&
                        std::filesystem::exists(PathSanitizer::Utf8ToPath(dup.matched_task.part_path), ec);
        if (has_part || dup.matched_task.downloaded_bytes > 0 || dup.matched_task.state == TaskState::kPaused) {
            report.kind = IncomingConflictKind::kResumablePartialExists;
            report.matched_task = dup.matched_task;
            if (dup.matched_task.state == TaskState::kPaused) {
                report.overwrite_allowed = false;
            }
            return report;
        }
    }

    // (c) Another active/paused task (or pending speculative transaction) has reserved the exact same destination
    if (reserved.kind != core::DuplicateKind::kNone) {
        report.kind = IncomingConflictKind::kReservedByAnotherTask;
        report.matched_task = reserved.matched_task;
        report.overwrite_allowed = false;
        return report;
    }
    if (pending_same_dest.has_value()) {
        report.kind = IncomingConflictKind::kReservedByAnotherTask;
        report.matched_task = *pending_same_dest;
        report.overwrite_allowed = false;
        return report;
    }
    if (pending_same_url.has_value()) {
        report.kind = IncomingConflictKind::kActiveOrQueuedSameDownload;
        report.matched_task = *pending_same_url;
        report.overwrite_allowed = false;
        return report;
    }

    // (d) File already exists on disk (also record completed history match if any)
    if (report.destination_exists_on_disk) {
        report.kind = IncomingConflictKind::kExistsOnDisk;
        if (dup.kind != core::DuplicateKind::kNone) {
            report.matched_task = dup.matched_task;
        }
        return report;
    }

    // (e) Completed download exists in history (even if file was moved/deleted from disk)
    if (dup.kind != core::DuplicateKind::kNone && dup.matched_task.state == TaskState::kCompleted) {
        report.kind = IncomingConflictKind::kCompletedInHistory;
        report.matched_task = dup.matched_task;
        return report;
    }

    return report;
}

DownloadController::IncomingConflictReport DownloadController::InspectIncomingTorrent(
    const torrent::TorrentInfo& info,
    const std::string& save_dir,
    const std::string& exclude_task_id) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    IncomingConflictReport report;

    std::string sd = save_dir;
    if (sd.empty()) {
        sd = !m_settings.last_download_dir.empty()
            ? m_settings.last_download_dir
            : m_cfg.default_download_dir.string();
    }
    report.resolved_save_dir = sd;
    report.resolved_file_name = info.name;
    if (!sd.empty() && !info.name.empty()) {
        report.target_path = PathSanitizer::PathToUtf8(PathSanitizer::Utf8ToPath(sd) / PathSanitizer::Utf8ToPath(info.name));
    }

    // Check magnet/infohash duplicate across existing tasks
    if (!info.info_hash_hex.empty()) {
        std::string mag = "magnet:?xt=urn:btih:" + info.info_hash_hex;
        auto dup = core::DuplicateDetector::FindDuplicate(m_tasks, mag, info.name, info.total_length, "", exclude_task_id);
        if (dup.kind != core::DuplicateKind::kNone) {
            report.matched_task = dup.matched_task;
            if (dup.matched_task.state == TaskState::kQueued ||
                dup.matched_task.state == TaskState::kDownloading ||
                dup.matched_task.state == TaskState::kProbing) {
                report.kind = IncomingConflictKind::kActiveOrQueuedSameDownload;
                report.overwrite_allowed = false;
                return report;
            }
            if (dup.matched_task.state == TaskState::kPaused) {
                report.kind = IncomingConflictKind::kResumablePartialExists;
                report.overwrite_allowed = false;
                return report;
            }
        }
    }

    std::error_code ec;
    std::filesystem::path base_dir = PathSanitizer::Utf8ToPath(sd);
    for (const auto& f : info.files) {
        if (!f.selected) continue;
        std::filesystem::path target_p = base_dir / f.relative_path;
        if (std::filesystem::exists(target_p, ec)) {
            report.destination_exists_on_disk = true;
            report.conflicting_torrent_files.push_back(f.relative_path.generic_string());
        }
        // Check if another active/paused task owns this exact path or torrent root
        for (const auto& [tid, existing] : m_tasks) {
            if (!exclude_task_id.empty() && tid == exclude_task_id) continue;
            if (!core::DuplicateDetector::IsTaskReservingDestination(existing.state)) continue;
            std::filesystem::path existing_root = PathSanitizer::Utf8ToPath(existing.save_dir) / PathSanitizer::Utf8ToPath(existing.file_name);
            if (PathSanitizer::PathsEquivalent(target_p, existing_root)) {
                report.destination_reserved_by_task = true;
                report.overwrite_allowed = false;
                if (!report.matched_task.has_value()) report.matched_task = existing;
            }
        }
    }

    if (report.destination_reserved_by_task) {
        report.kind = IncomingConflictKind::kReservedByAnotherTask;
        return report;
    }
    if (report.destination_exists_on_disk) {
        report.kind = IncomingConflictKind::kExistsOnDisk;
        if (report.conflicting_torrent_files.size() == 1) {
            report.target_path = PathSanitizer::PathToUtf8(base_dir / report.conflicting_torrent_files.front());
        }
        return report;
    }
    return report;
}


} // namespace radium
