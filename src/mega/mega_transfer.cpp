// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA Chunked Transfer & Integrity Verifier

#include "mega/mega_transfer.h"

#include "mega/mega_crypto.h"
#include "mega/mega_resume.h"
#include "common/speed_meter.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace radium::mega {

namespace {

struct ChunkJob {
    size_t index{0};
    uint64_t start{0};
    uint64_t end{0};
};

} // namespace

MegaResult<void> MegaTransfer::VerifyFileMetaMac(
    const std::filesystem::path& file_path,
    const std::vector<uint8_t>& raw_file_key) {
    std::array<uint8_t, 16> aes_key{};
    std::array<uint8_t, 8> nonce{};
    std::array<uint8_t, 8> expected_mac{};
    auto key_res = MegaCrypto::UnmergeFileKey(raw_file_key, aes_key, nonce, expected_mac);
    if (!key_res.ok()) return key_res;

    std::ifstream ifs(file_path, std::ios::binary);
    if (!ifs.is_open()) {
        return MegaResult<void>::Err("ERR_MEGA_IO", "Failed to open downloaded file for Meta-MAC verification");
    }

    MegaMetaMac mac(aes_key, nonce);
    std::vector<uint8_t> buf(262144); // 256 KB streaming buffer
    while (ifs.good()) {
        ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        std::streamsize got = ifs.gcount();
        if (got > 0) {
            auto up_res = mac.Update(buf.data(), static_cast<size_t>(got));
            if (!up_res.ok()) return up_res;
        }
    }

    auto fin_res = mac.Finalize();
    if (!fin_res.ok()) {
        return MegaResult<void>::Err(fin_res.error->code, fin_res.error->message);
    }

    if (!MegaCrypto::ConstantTimeEqual(fin_res.value->data(), expected_mac.data(), 8)) {
        return MegaResult<void>::Err(
            "ERR_MEGA_MAC_MISMATCH",
            "MEGA Meta-MAC integrity verification failed; file may be corrupted or key is invalid");
    }
    return MegaResult<void>::Ok();
}

MegaResult<uint64_t> MegaTransfer::DownloadSingleFile(
    MegaApiClient& api,
    const MegaNode& node,
    const std::string& source_url,
    const std::filesystem::path& part_path,
    const MegaTransferOptions& options,
    const std::atomic<bool>& pause_flag,
    const std::atomic<bool>& cancel_flag,
    const std::atomic<uint64_t>* dynamic_speed_limit_bps,
    uint64_t base_completed_bytes,
    uint64_t overall_total_bytes,
    size_t completed_files_count,
    size_t total_files_count,
    const MegaProgressCallback& progress_cb) {
    if (cancel_flag.load()) {
        return MegaResult<uint64_t>::Err("ERR_MEGA_CANCELED", "Download canceled");
    }
    if (pause_flag.load()) {
        return MegaResult<uint64_t>::Err("ERR_MEGA_PAUSED", "Download paused");
    }

    std::array<uint8_t, 16> aes_key{};
    std::array<uint8_t, 8> nonce{};
    std::array<uint8_t, 8> expected_mac{};
    auto key_res = MegaCrypto::UnmergeFileKey(node.key, aes_key, nonce, expected_mac);
    if (!key_res.ok()) {
        return MegaResult<uint64_t>::Err(key_res.error->code, key_res.error->message);
    }

    std::error_code ec;
    if (part_path.has_parent_path()) {
        std::filesystem::create_directories(part_path.parent_path(), ec);
    }

    // Handle 0-byte files cleanly
    if (node.size == 0) {
        std::ofstream ofs(part_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return MegaResult<uint64_t>::Err("ERR_MEGA_IO", "Failed to create empty .part file");
        }
        ofs.close();
        if (options.verify_mac) {
            auto mac_res = VerifyFileMetaMac(part_path, node.key);
            if (!mac_res.ok()) {
                return MegaResult<uint64_t>::Err(mac_res.error->code, mac_res.error->message);
            }
        }
        MegaResumeStore::Remove(part_path);
        return MegaResult<uint64_t>::Ok(0);
    }

    uint64_t resume_offset = 0;
    if (auto saved = MegaResumeStore::LoadAndValidate(part_path, node.handle, node.size)) {
        resume_offset = saved->verified_offset;
    }

    // Open .part file for writing at resume_offset
    std::fstream fs;
    if (resume_offset > 0 && std::filesystem::exists(part_path, ec)) {
        fs.open(part_path, std::ios::binary | std::ios::in | std::ios::out);
        if (fs.is_open()) {
            fs.seekp(static_cast<std::streamoff>(resume_offset), std::ios::beg);
        } else {
            resume_offset = 0;
        }
    }
    if (resume_offset == 0) {
        fs.open(part_path, std::ios::binary | std::ios::out | std::ios::trunc);
    }
    if (!fs.is_open()) {
        return MegaResult<uint64_t>::Err("ERR_MEGA_IO", "Failed to open .part file for writing");
    }

    uint64_t written_offset = resume_offset;
    if (written_offset < node.size) {
        uint32_t max_conns = std::max<uint32_t>(1, std::min<uint32_t>(options.max_connections, 8));
        uint64_t chunk_size = std::max<uint64_t>(16384, options.initial_chunk_size);
        uint64_t max_chunk = std::max<uint64_t>(chunk_size, options.max_chunk_size);

        std::mutex mu;
        std::condition_variable cv;
        uint64_t next_dispatch_offset = written_offset;
        size_t next_dispatch_index = 0;
        size_t next_flush_index = 0;
        std::map<size_t, std::pair<uint64_t, std::vector<uint8_t>>> ready_chunks;
        std::optional<MegaError> fatal_error;
        bool all_dispatched = false;

        radium::TransferSpeedMeter mega_speed_meter;
        mega_speed_meter.Reset(written_offset);
        uint64_t current_speed_bps = 0;

        auto report_progress = [&](uint64_t cur_file_bytes, const std::string& detail) {
            if (!progress_cb) return;
            MegaProgress p;
            p.downloaded_bytes = base_completed_bytes + cur_file_bytes;
            p.total_bytes = overall_total_bytes;
            p.speed_bps = current_speed_bps;
            p.current_file = node.name;
            p.completed_files = completed_files_count;
            p.total_files = total_files_count;
            p.status_detail = detail;
            progress_cb(p);
        };

        report_progress(written_offset, "Downloading " + node.name);

        auto worker_fn = [&]() {
            while (true) {
                ChunkJob job;
                {
                    std::unique_lock<std::mutex> lock(mu);
                    cv.wait(lock, [&]() {
                        if (cancel_flag.load() || pause_flag.load() || fatal_error.has_value()) return true;
                        if (next_dispatch_offset >= node.size) return true;
                        // Backpressure: cap buffered out-of-order chunks to keep RAM bounded
                        return ready_chunks.size() < static_cast<size_t>(max_conns) * 2;
                    });

                    if (cancel_flag.load() || pause_flag.load() || fatal_error.has_value()) {
                        return;
                    }
                    if (next_dispatch_offset >= node.size) {
                        all_dispatched = true;
                        return;
                    }

                    job.index = next_dispatch_index++;
                    job.start = next_dispatch_offset;
                    uint64_t remaining = node.size - job.start;
                    uint64_t take = std::min(chunk_size, remaining);
                    job.end = job.start + take - 1;
                    next_dispatch_offset = job.end + 1;
                    if (chunk_size < max_chunk) {
                        chunk_size = std::min(max_chunk, chunk_size + options.chunk_size_increment);
                    }
                }

                auto dl_res = api.DownloadChunk(node.download_url, job.start, job.end, cancel_flag, pause_flag);
                if (!dl_res.ok()) {
                    std::lock_guard<std::mutex> lock(mu);
                    if (!fatal_error.has_value()) {
                        fatal_error = *dl_res.error;
                    }
                    cv.notify_all();
                    return;
                }

                // Decrypt chunk in-place at its exact byte offset
                auto& data = *dl_res.value;
                auto ctr_res = MegaCrypto::Aes128CtrCrypt(aes_key, nonce, job.start, data.data(), data.size());
                if (!ctr_res.ok()) {
                    std::lock_guard<std::mutex> lock(mu);
                    if (!fatal_error.has_value()) {
                        fatal_error = *ctr_res.error;
                    }
                    cv.notify_all();
                    return;
                }

                // Simple per-task speed cap if configured
                uint64_t limit_bps = dynamic_speed_limit_bps ? dynamic_speed_limit_bps->load() : options.speed_limit_bps;
                if (limit_bps > 0) {
                    uint64_t bytes_per_sec = std::max<uint64_t>(1024, limit_bps / 8);
                    uint64_t sleep_ms = (data.size() * 1000ULL) / bytes_per_sec;
                    if (sleep_ms > 0 && sleep_ms < 5000) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(sleep_ms));
                    }
                }

                {
                    std::lock_guard<std::mutex> lock(mu);
                    ready_chunks[job.index] = std::make_pair(job.start, std::move(data));
                    cv.notify_all();
                }
            }
        };

        std::vector<std::thread> workers;
        workers.reserve(max_conns);
        for (uint32_t i = 0; i < max_conns; ++i) {
            workers.emplace_back(worker_fn);
        }

        // Sequential writer loop on calling thread
        while (written_offset < node.size) {
            std::vector<std::pair<uint64_t, std::vector<uint8_t>>> to_flush;
            {
                std::unique_lock<std::mutex> lock(mu);
                cv.wait(lock, [&]() {
                    if (cancel_flag.load() || pause_flag.load() || fatal_error.has_value()) return true;
                    return ready_chunks.find(next_flush_index) != ready_chunks.end();
                });

                while (true) {
                    auto it = ready_chunks.find(next_flush_index);
                    if (it == ready_chunks.end()) break;
                    to_flush.push_back(std::move(it->second));
                    ready_chunks.erase(it);
                    ++next_flush_index;
                }

                if (!to_flush.empty()) {
                    cv.notify_all();
                }

                if (to_flush.empty() && (cancel_flag.load() || pause_flag.load() || fatal_error.has_value())) {
                    break;
                }
            }

            for (const auto& [offset, chunk_data] : to_flush) {
                (void)offset;
                fs.write(reinterpret_cast<const char*>(chunk_data.data()), static_cast<std::streamsize>(chunk_data.size()));
                if (!fs.good()) {
                    std::lock_guard<std::mutex> lock(mu);
                    fatal_error = MegaError{"ERR_MEGA_IO", "Failed to write decrypted chunk to .part file", 0, 0, false};
                    cv.notify_all();
                    break;
                }
                written_offset += chunk_data.size();
            }

            if (!to_flush.empty()) {
                fs.flush();
                MegaResumeState rstate;
                rstate.url = source_url;
                rstate.handle = node.handle;
                rstate.node_handle = node.handle;
                rstate.file_size = node.size;
                rstate.verified_offset = written_offset;
                MegaResumeStore::Save(part_path, rstate);

                current_speed_bps = mega_speed_meter.Update(written_offset);
                report_progress(written_offset, "Downloading " + node.name);
            }

            {
                std::lock_guard<std::mutex> lock(mu);
                if (fatal_error.has_value()) break;
            }
        }

        {
            std::lock_guard<std::mutex> lock(mu);
            cv.notify_all();
        }
        for (auto& w : workers) {
            if (w.joinable()) w.join();
        }
        (void)all_dispatched;

        fs.flush();
        fs.close();

        if (cancel_flag.load()) {
            return MegaResult<uint64_t>::Err("ERR_MEGA_CANCELED", "Download canceled");
        }
        if (pause_flag.load() || (fatal_error.has_value() && fatal_error->code == "ERR_MEGA_PAUSED")) {
            MegaResumeState rstate;
            rstate.url = source_url;
            rstate.handle = node.handle;
            rstate.node_handle = node.handle;
            rstate.file_size = node.size;
            rstate.verified_offset = written_offset;
            MegaResumeStore::Save(part_path, rstate);
            return MegaResult<uint64_t>::Err("ERR_MEGA_PAUSED", "Download paused");
        }
        if (fatal_error.has_value()) {
            return MegaResult<uint64_t>::Err(
                fatal_error->code,
                fatal_error->message,
                fatal_error->api_code,
                fatal_error->http_status,
                fatal_error->retryable);
        }
    } else {
        fs.close();
    }

    if (written_offset != node.size) {
        return MegaResult<uint64_t>::Err(
            "ERR_MEGA_INCOMPLETE",
            "Downloaded size (" + std::to_string(written_offset) + ") does not match expected size (" + std::to_string(node.size) + ")");
    }

    if (options.verify_mac) {
        if (progress_cb) {
            MegaProgress vp;
            vp.downloaded_bytes = base_completed_bytes + written_offset;
            vp.total_bytes = overall_total_bytes;
            vp.speed_bps = 0;
            vp.current_file = node.name;
            vp.completed_files = completed_files_count;
            vp.total_files = total_files_count;
            vp.status_detail = "Verifying integrity (" + node.name + ")";
            progress_cb(vp);
        }
        auto mac_res = VerifyFileMetaMac(part_path, node.key);
        if (!mac_res.ok()) {
            return MegaResult<uint64_t>::Err(mac_res.error->code, mac_res.error->message);
        }
    }

    MegaResumeStore::Remove(part_path);
    return MegaResult<uint64_t>::Ok(written_offset);
}

} // namespace radium::mega
