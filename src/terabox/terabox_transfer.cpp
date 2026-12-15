// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Segmented & Resumable File Transfer
#include "terabox/terabox_transfer.h"

#include "terabox/terabox_resume.h"
#include "common/speed_meter.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

namespace radium::terabox {

namespace {

void SleepCancelableMs(uint32_t ms, const std::atomic<bool>& cancel_flag, const std::atomic<bool>& pause_flag) {
    uint32_t elapsed = 0;
    while (elapsed < ms && !cancel_flag.load() && !pause_flag.load()) {
        uint32_t step = std::min<uint32_t>(50, ms - elapsed);
        std::this_thread::sleep_for(std::chrono::milliseconds(step));
        elapsed += step;
    }
}

struct SegmentRange {
    uint32_t index{0};
    uint64_t start{0};
    uint64_t end_inclusive{0};
    uint64_t length() const { return end_inclusive - start + 1; }
};

std::map<std::string, std::string> BuildCdnHeaders(const TeraBoxApiClient& api) {
    std::map<std::string, std::string> h;
    h["User-Agent"] = api.Auth().GetUserAgent();
    h["Accept"] = "*/*";
    h["Referer"] = api.Auth().GetBaseUrl() + "/";
    std::string cookie = api.Auth().BuildCookieHeader();
    if (!cookie.empty()) {
        h["Cookie"] = cookie;
    }
    return h;
}

} // namespace

TeraBoxResult<uint64_t> TeraBoxTransfer::DownloadFile(
    TeraBoxApiClient& api,
    const TeraBoxNode& node,
    const std::filesystem::path& part_path,
    const TeraBoxTransferOptions& options,
    const std::atomic<bool>& pause_flag,
    const std::atomic<bool>& cancel_flag,
    const std::atomic<uint64_t>* dynamic_speed_limit_bps,
    const BytesCallback& progress_cb,
    const RefreshDlinkCallback& refresh_dlink_cb) {
    if (cancel_flag.load()) return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_CANCELED", "Canceled");
    if (pause_flag.load()) return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_PAUSED", "Paused");

    std::error_code ec;
    if (part_path.has_parent_path()) {
        std::filesystem::create_directories(part_path.parent_path(), ec);
        if (ec) {
            return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_DISK_WRITE", "Failed to create directory: " + ec.message());
        }
    }

    if (node.size == 0) {
        std::ofstream empty_ofs(part_path, std::ios::binary | std::ios::trunc);
        if (!empty_ofs.is_open()) {
            return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_DISK_WRITE", "Failed to create empty file");
        }
        TeraBoxResumeState::Remove(part_path);
        if (progress_cb) progress_cb(0, 0);
        return TeraBoxResult<uint64_t>::Ok(0);
    }

    std::string active_dlink = node.dlink;
    if (active_dlink.empty() && refresh_dlink_cb) {
        auto ref = refresh_dlink_cb();
        if (!ref.ok()) {
            return TeraBoxResult<uint64_t>::Err(ref.error->code, ref.error->message, ref.error->api_errno, ref.error->http_status);
        }
        active_dlink = *ref.value;
    }
    if (active_dlink.empty()) {
        return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_NO_DLINK", "Missing direct download URL for " + node.server_filename);
    }

    const uint64_t seg_size = std::max<uint64_t>(options.segment_size, 512ULL * 1024ULL);
    const uint32_t max_conns = std::clamp<uint32_t>(options.max_connections, 1u, 8u);

    TeraBoxResumeState resume;
    bool has_resume = false;
    {
        auto loaded = TeraBoxResumeState::Load(part_path);
        if (loaded.ok() &&
            loaded.value->fs_id == node.fs_id &&
            loaded.value->total_bytes == node.size &&
            loaded.value->segment_size == seg_size &&
            std::filesystem::exists(part_path, ec)) {
            resume = *loaded.value;
            has_resume = true;
        }
    }

    if (!has_resume) {
        resume.url = active_dlink;
        resume.fs_id = node.fs_id;
        resume.file_name = node.server_filename;
        resume.total_bytes = node.size;
        resume.segment_size = seg_size;
        resume.completed_segments.clear();
        resume.single_stream_offset = 0;

        std::ofstream init_ofs(part_path, std::ios::binary | std::ios::trunc);
        if (!init_ofs.is_open()) {
            return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_DISK_WRITE", "Failed to open .part file for writing");
        }
        init_ofs.close();
        std::filesystem::resize_file(part_path, node.size, ec);
        if (ec) {
            return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_DISK_WRITE", "Failed to preallocate .part file: " + ec.message());
        }
    }

    // Build segment table
    std::vector<SegmentRange> segments;
    uint32_t seg_idx = 0;
    for (uint64_t offset = 0; offset < node.size; offset += seg_size) {
        uint64_t end = std::min<uint64_t>(offset + seg_size - 1, node.size - 1);
        segments.push_back(SegmentRange{seg_idx++, offset, end});
    }

    uint64_t initial_completed = 0;
    std::vector<SegmentRange> pending_segments;
    for (const auto& seg : segments) {
        if (resume.completed_segments.count(seg.index)) {
            initial_completed += seg.length();
        } else {
            pending_segments.push_back(seg);
        }
    }

    if (pending_segments.empty()) {
        TeraBoxResumeState::Remove(part_path);
        if (progress_cb) progress_cb(node.size, 0);
        return TeraBoxResult<uint64_t>::Ok(node.size);
    }

    std::fstream file_stream(part_path, std::ios::binary | std::ios::in | std::ios::out);
    if (!file_stream.is_open()) {
        return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_DISK_WRITE", "Failed to open .part file for random-access write");
    }

    std::mutex file_mutex;
    std::mutex state_mutex;
    std::atomic<uint64_t> total_written_bytes{initial_completed};
    std::atomic<uint64_t> session_new_bytes{0};
    auto session_start = std::chrono::steady_clock::now();
    radium::TransferSpeedMeter tb_speed_meter;
    tb_speed_meter.Reset(initial_completed, session_start);

    auto report_progress = [&]() {
        if (!progress_cb) return;
        const uint64_t cur_total = std::min<uint64_t>(total_written_bytes.load(), node.size);
        const uint64_t speed_bps = tb_speed_meter.Update(cur_total);
        progress_cb(cur_total, speed_bps);
    };

    auto apply_speed_limit = [&](size_t chunk_len) {
        uint64_t limit = options.speed_limit_bps;
        if (dynamic_speed_limit_bps && dynamic_speed_limit_bps->load() > 0) {
            limit = dynamic_speed_limit_bps->load();
        }
        if (limit == 0) return;
        auto now = std::chrono::steady_clock::now();
        double elapsed_s = std::chrono::duration<double>(now - session_start).count();
        double expected_s = static_cast<double>(session_new_bytes.load() + chunk_len) / static_cast<double>(limit);
        if (expected_s > elapsed_s) {
            auto sleep_ms = static_cast<uint32_t>((expected_s - elapsed_s) * 1000.0);
            if (sleep_ms > 0) {
                SleepCancelableMs(std::min<uint32_t>(sleep_ms, 500u), cancel_flag, pause_flag);
            }
        }
    };

    // Probe segment 0 first to determine whether server supports 206 Partial Content
    bool range_supported = (segments.size() > 1 && max_conns > 1);
    bool fell_back_to_full_stream = false;

    if (range_supported) {
        const SegmentRange first_seg = pending_segments.front();
        bool seg_ok = false;
        TeraBoxError last_err;

        for (uint32_t attempt = 0; attempt <= options.max_retries; ++attempt) {
            if (cancel_flag.load() || pause_flag.load()) break;

            uint64_t write_pos = first_seg.start;
            uint64_t attempt_bytes = 0;
            bool is_full_200 = false;
            bool checked_status = false;

            std::string url_copy;
            {
                std::lock_guard<std::mutex> lk(state_mutex);
                url_copy = active_dlink;
            }

            auto dl_res = api.Transport().DownloadRange(
                url_copy,
                first_seg.start,
                first_seg.end_inclusive,
                BuildCdnHeaders(api),
                cancel_flag,
                pause_flag,
                [&](const uint8_t* data, size_t len) -> bool {
                    if (!checked_status) {
                        checked_status = true;
                    }
                    apply_speed_limit(len);
                    std::lock_guard<std::mutex> lk(file_mutex);
                    file_stream.seekp(static_cast<std::streamoff>(write_pos));
                    file_stream.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(len));
                    if (!file_stream.good()) return false;
                    write_pos += len;
                    attempt_bytes += len;
                    total_written_bytes.fetch_add(len);
                    session_new_bytes.fetch_add(len);
                    report_progress();
                    return true;
                });

            if (dl_res.ok()) {
                is_full_200 = (dl_res.value->status_code == 200);
                if (is_full_200 && first_seg.start == 0) {
                    // Server ignored Range and sent the entire file!
                    fell_back_to_full_stream = true;
                    seg_ok = true;
                    break;
                }
                if (attempt_bytes == first_seg.length()) {
                    std::lock_guard<std::mutex> lk(state_mutex);
                    resume.completed_segments.insert(first_seg.index);
                    resume.Save(part_path);
                    seg_ok = true;
                    break;
                }
            }

            // Roll back uncompleted attempt bytes from counters so failed retries never inflate progress/speed
            if (attempt_bytes > 0) {
                total_written_bytes.fetch_sub(attempt_bytes);
                session_new_bytes.fetch_sub(attempt_bytes);
            }

            if (!dl_res.ok()) {
                last_err = *dl_res.error;
                if (last_err.code == "ERR_TERABOX_CANCELED" || last_err.code == "ERR_TERABOX_PAUSED") {
                    return TeraBoxResult<uint64_t>::Err(last_err.code, last_err.message);
                }
                if (last_err.code == "ERR_TERABOX_LINK_EXPIRED" && refresh_dlink_cb) {
                    auto ref = refresh_dlink_cb();
                    if (ref.ok()) {
                        std::lock_guard<std::mutex> lk(state_mutex);
                        active_dlink = *ref.value;
                    }
                }
                if (!last_err.retryable && last_err.code != "ERR_TERABOX_LINK_EXPIRED") break;
            }
            if (attempt < options.max_retries) {
                SleepCancelableMs(options.retry_base_delay_ms * (1u << std::min<uint32_t>(attempt, 4u)), cancel_flag, pause_flag);
            }
        }

        if (cancel_flag.load()) return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_CANCELED", "Canceled");
        if (pause_flag.load()) return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_PAUSED", "Paused");
        if (!seg_ok) {
            return TeraBoxResult<uint64_t>::Err(
                last_err.code.empty() ? "ERR_TERABOX_DOWNLOAD_FAILED" : last_err.code,
                last_err.message.empty() ? "Failed downloading initial segment" : last_err.message,
                last_err.api_errno, last_err.http_status, last_err.retryable);
        }

        if (fell_back_to_full_stream) {
            file_stream.flush();
            file_stream.close();
            TeraBoxResumeState::Remove(part_path);
            if (progress_cb) progress_cb(node.size, 0);
            return TeraBoxResult<uint64_t>::Ok(node.size);
        }

        pending_segments.erase(pending_segments.begin());
    }

    if (!range_supported) {
        // Single-stream download (either small file, max_conns == 1, or Range not used)
        bool ok = false;
        TeraBoxError last_err;
        for (uint32_t attempt = 0; attempt <= options.max_retries; ++attempt) {
            if (cancel_flag.load() || pause_flag.load()) break;
            uint64_t write_pos = 0;
            uint64_t attempt_bytes = 0;

            auto dl_res = api.Transport().DownloadRange(
                active_dlink,
                0,
                std::nullopt,
                BuildCdnHeaders(api),
                cancel_flag,
                pause_flag,
                [&](const uint8_t* data, size_t len) -> bool {
                    apply_speed_limit(len);
                    std::lock_guard<std::mutex> lk(file_mutex);
                    file_stream.seekp(static_cast<std::streamoff>(write_pos));
                    file_stream.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(len));
                    if (!file_stream.good()) return false;
                    write_pos += len;
                    attempt_bytes += len;
                    total_written_bytes.store(write_pos);
                    session_new_bytes.fetch_add(len);
                    report_progress();
                    return true;
                });

            if (dl_res.ok() && write_pos == node.size) {
                ok = true;
                break;
            }
            if (attempt_bytes > 0) {
                session_new_bytes.fetch_sub(attempt_bytes);
            }
            if (!dl_res.ok()) {
                last_err = *dl_res.error;
                if (last_err.code == "ERR_TERABOX_CANCELED" || last_err.code == "ERR_TERABOX_PAUSED") {
                    return TeraBoxResult<uint64_t>::Err(last_err.code, last_err.message);
                }
                if (last_err.code == "ERR_TERABOX_LINK_EXPIRED" && refresh_dlink_cb) {
                    auto ref = refresh_dlink_cb();
                    if (ref.ok()) active_dlink = *ref.value;
                }
                if (!last_err.retryable && last_err.code != "ERR_TERABOX_LINK_EXPIRED") break;
            }
            if (attempt < options.max_retries) {
                SleepCancelableMs(options.retry_base_delay_ms * (1u << std::min<uint32_t>(attempt, 4u)), cancel_flag, pause_flag);
            }
        }

        if (cancel_flag.load()) return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_CANCELED", "Canceled");
        if (pause_flag.load()) return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_PAUSED", "Paused");
        if (!ok) {
            return TeraBoxResult<uint64_t>::Err(
                last_err.code.empty() ? "ERR_TERABOX_DOWNLOAD_FAILED" : last_err.code,
                last_err.message.empty() ? "TeraBox single-stream download failed" : last_err.message,
                last_err.api_errno, last_err.http_status, last_err.retryable);
        }

        file_stream.flush();
        file_stream.close();
        TeraBoxResumeState::Remove(part_path);
        return TeraBoxResult<uint64_t>::Ok(node.size);
    }

    // Parallel worker pool for remaining segments
    std::atomic<size_t> next_seg_idx{0};
    std::mutex err_mutex;
    std::optional<TeraBoxError> fatal_err;

    uint32_t worker_count = std::min<uint32_t>(max_conns, static_cast<uint32_t>(pending_segments.size()));
    std::vector<std::thread> workers;
    workers.reserve(worker_count);

    for (uint32_t w = 0; w < worker_count; ++w) {
        workers.emplace_back([&]() {
            while (!cancel_flag.load() && !pause_flag.load()) {
                {
                    std::lock_guard<std::mutex> lk(err_mutex);
                    if (fatal_err.has_value()) break;
                }
                size_t idx = next_seg_idx.fetch_add(1);
                if (idx >= pending_segments.size()) break;
                const SegmentRange seg = pending_segments[idx];

                bool seg_done = false;
                TeraBoxError seg_err;
                for (uint32_t attempt = 0; attempt <= options.max_retries; ++attempt) {
                    if (cancel_flag.load() || pause_flag.load()) break;

                    uint64_t write_pos = seg.start;
                    uint64_t attempt_bytes = 0;
                    std::string url_copy;
                    {
                        std::lock_guard<std::mutex> lk(state_mutex);
                        url_copy = active_dlink;
                    }

                    auto dl_res = api.Transport().DownloadRange(
                        url_copy,
                        seg.start,
                        seg.end_inclusive,
                        BuildCdnHeaders(api),
                        cancel_flag,
                        pause_flag,
                        [&](const uint8_t* data, size_t len) -> bool {
                            apply_speed_limit(len);
                            std::lock_guard<std::mutex> lk(file_mutex);
                            file_stream.seekp(static_cast<std::streamoff>(write_pos));
                            file_stream.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(len));
                            if (!file_stream.good()) return false;
                            write_pos += len;
                            attempt_bytes += len;
                            total_written_bytes.fetch_add(len);
                            session_new_bytes.fetch_add(len);
                            report_progress();
                            return true;
                        });

                    if (dl_res.ok() && attempt_bytes == seg.length()) {
                        std::lock_guard<std::mutex> lk(state_mutex);
                        resume.completed_segments.insert(seg.index);
                        resume.Save(part_path);
                        seg_done = true;
                        break;
                    }

                    if (attempt_bytes > 0) {
                        total_written_bytes.fetch_sub(attempt_bytes);
                        session_new_bytes.fetch_sub(attempt_bytes);
                    }

                    if (!dl_res.ok()) {
                        seg_err = *dl_res.error;
                        if (seg_err.code == "ERR_TERABOX_CANCELED" || seg_err.code == "ERR_TERABOX_PAUSED") {
                            return;
                        }
                        if (seg_err.code == "ERR_TERABOX_LINK_EXPIRED" && refresh_dlink_cb) {
                            auto ref = refresh_dlink_cb();
                            if (ref.ok()) {
                                std::lock_guard<std::mutex> lk(state_mutex);
                                active_dlink = *ref.value;
                            }
                        }
                        if (!seg_err.retryable && seg_err.code != "ERR_TERABOX_LINK_EXPIRED") break;
                    }
                    if (attempt < options.max_retries) {
                        SleepCancelableMs(options.retry_base_delay_ms * (1u << std::min<uint32_t>(attempt, 4u)), cancel_flag, pause_flag);
                    }
                }

                if (!seg_done && !cancel_flag.load() && !pause_flag.load()) {
                    std::lock_guard<std::mutex> lk(err_mutex);
                    if (!fatal_err.has_value()) {
                        fatal_err = seg_err.code.empty()
                            ? TeraBoxError{"ERR_TERABOX_SEGMENT_FAILED", "Segment download failed", 0, 0, true}
                            : seg_err;
                    }
                    break;
                }
            }
        });
    }

    for (auto& t : workers) {
        if (t.joinable()) t.join();
    }

    file_stream.flush();
    file_stream.close();

    if (cancel_flag.load()) {
        return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_CANCELED", "Canceled");
    }
    if (pause_flag.load()) {
        std::lock_guard<std::mutex> lk(state_mutex);
        resume.Save(part_path);
        return TeraBoxResult<uint64_t>::Err("ERR_TERABOX_PAUSED", "Paused");
    }
    if (fatal_err.has_value()) {
        return TeraBoxResult<uint64_t>::Err(
            fatal_err->code, fatal_err->message, fatal_err->api_errno, fatal_err->http_status, fatal_err->retryable);
    }

    TeraBoxResumeState::Remove(part_path);
    return TeraBoxResult<uint64_t>::Ok(node.size);
}

} // namespace radium::terabox
