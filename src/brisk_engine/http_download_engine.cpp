// SPDX-License-Identifier: Apache-2.0
#include "brisk_engine/http_download_engine.hpp"
#include "brisk_engine/portable_part_handoff.hpp"
#include "brisk_engine/range_repair.hpp"
#include "brisk_engine/single_use_url.hpp"
#include "brisk_engine/site_handlers.hpp"
#include "brisk_engine/site_rule_engine.hpp"
#include "brisk_engine/http_integrity_helpers.hpp"
#include "brisk_engine/lightweight_thread.hpp"
#include "brisk_engine/link_throughput_monitor.hpp"
#include "brisk_engine/mirror_pool.hpp"

#include "brisk_engine/async_part_writer.hpp"
#include "brisk_engine/http_client.hpp"
#include "common/crypto_utils.hpp"
#include "common/logger.hpp"
#include "common/path_sanitizer.hpp"
#include "common/speed_meter.hpp"
#include "common/startup_diagnostic.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <winioctl.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace radium::brisk {

namespace {

bool IsPathOnFat32Volume(const std::filesystem::path& path) {
#ifdef _WIN32
    wchar_t fs_name[64]{};
    HANDLE h = CreateFileW(
        path.wstring().c_str(),
        FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        BOOL ok = GetVolumeInformationByHandleW(h, nullptr, 0, nullptr, nullptr, nullptr, fs_name, 64);
        CloseHandle(h);
        if (ok) {
            return _wcsicmp(fs_name, L"FAT32") == 0;
        }
    }
    std::wstring probe = path.has_parent_path() ? path.parent_path().wstring() : L".";
    if (!probe.empty() && probe.back() != L'\\' && probe.back() != L'/') {
        probe.push_back(L'\\');
    }
    wchar_t root_path[MAX_PATH]{};
    if (GetVolumePathNameW(probe.c_str(), root_path, MAX_PATH) &&
        GetVolumeInformationW(root_path, nullptr, 0, nullptr, nullptr, nullptr, fs_name, 64)) {
        return _wcsicmp(fs_name, L"FAT32") == 0;
    }
#else
    (void)path;
#endif
    return false;
}

bool ReadPartFileSlice(const std::filesystem::path& path, uint8_t* data, size_t len, uint64_t offset) {
    if (!data || len == 0) {
        return true;
    }
#ifdef _WIN32
    HANDLE h = CreateFileW(
        path.wstring().c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    OVERLAPPED ov{};
    ov.Offset = static_cast<DWORD>(offset & 0xFFFFFFFFULL);
    ov.OffsetHigh = static_cast<DWORD>((offset >> 32) & 0xFFFFFFFFULL);
    DWORD read_bytes = 0;
    const BOOL ok = ReadFile(h, data, static_cast<DWORD>(len), &read_bytes, &ov);
    CloseHandle(h);
    return ok && read_bytes == static_cast<DWORD>(len);
#else
    int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) {
        return false;
    }
    ssize_t r = ::pread(fd, data, len, static_cast<off_t>(offset));
    ::close(fd);
    return r == static_cast<ssize_t>(len);
#endif
}

bool IsStrongEtag(const std::string& etag) noexcept {
    if (etag.size() < 2 || etag.front() != '"' || etag.back() != '"') {
        return false;
    }
    return etag.find('"', 1) == etag.size() - 1;
}

bool ValidateResponseValidators(const std::string& expected_etag,
                                const std::string& expected_etag_host,
                                const std::string& current_host,
                                const std::string& expected_last_modified,
                                uint64_t expected_total_bytes,
                                const HttpResponseMeta& meta,
                                std::string& mismatch_reason) {
    if (!expected_etag.empty() && IsStrongEtag(expected_etag) &&
        !meta.etag.empty() && IsStrongEtag(meta.etag)) {
        if (expected_etag_host.empty() || expected_etag_host == current_host) {
            if (expected_etag != meta.etag) {
                mismatch_reason = "Remote ETag changed from " + expected_etag + " to " + meta.etag;
                return false;
            }
        }
    }
    if (!expected_last_modified.empty() && !meta.last_modified.empty() &&
        expected_last_modified != meta.last_modified) {
        mismatch_reason = "Remote Last-Modified changed from " + expected_last_modified +
                          " to " + meta.last_modified;
        return false;
    }
    if (expected_total_bytes > 0 && meta.range_total > 0 && meta.range_total != expected_total_bytes) {
        mismatch_reason = "Remote file size changed (expected " + std::to_string(expected_total_bytes) +
                          ", got " + std::to_string(meta.range_total) + ")";
        return false;
    }
    return true;
}

// Sliding-window aggregate link throughput meter backed by clean-room AggregateThroughputTracker.
// Measures 1-second non-stalled intervals and applies 7/8 exponential decay to prevent
// transient startup bursts from skewing slow-worker recycling thresholds.
class SlidingLinkMeter {
public:
    static constexpr int64_t kWindowMs = 1000;

    void Note(uint64_t total_received, bool disk_held_recently) {
        m_tracker.RecordSample(total_received, disk_held_recently);
    }

    uint64_t BestBps() const {
        return m_tracker.PeakBps();
    }

private:
    throughput::AggregateThroughputTracker m_tracker;
};

} // namespace

namespace {
bool HttpRangeTraceEnabled() {
    static const bool enabled = (std::getenv("RADIUM_HTTP_RANGE_TRACE") != nullptr);
    return enabled;
}

bool ApplyLastModifiedTimestamp(const std::filesystem::path& file_path, std::string_view http_date) {
    if (http_date.empty()) return false;
    std::tm tm{};
    std::istringstream iss{std::string(http_date)};
    // RFC 7231 IMF-fixdate: "Wed, 21 Oct 2015 07:28:00 GMT"
    iss >> std::get_time(&tm, "%a, %d %b %Y %H:%M:%S");
    if (iss.fail()) return false;
#ifdef _WIN32
    time_t epoch_sec = _mkgmtime(&tm);
    if (epoch_sec <= 0) return false;
    uint64_t win_time = (static_cast<uint64_t>(epoch_sec) + 11644473600ULL) * 10000000ULL;
    FILETIME ft{};
    ft.dwLowDateTime = static_cast<DWORD>(win_time & 0xFFFFFFFFULL);
    ft.dwHighDateTime = static_cast<DWORD>(win_time >> 32);
    HANDLE hFile = CreateFileW(file_path.wstring().c_str(), FILE_WRITE_ATTRIBUTES,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    BOOL ok = SetFileTime(hFile, nullptr, nullptr, &ft);
    CloseHandle(hFile);
    return ok != 0;
#else
    time_t epoch_sec = timegm(&tm);
    if (epoch_sec <= 0) return false;
    struct timeval tv[2]{};
    tv[0].tv_sec = epoch_sec;
    tv[1].tv_sec = epoch_sec;
    return ::utimes(file_path.c_str(), tv) == 0;
#endif
}

uint64_t TraceEpochMilliseconds() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
}

uint64_t TraceElapsedMicroseconds(const std::chrono::steady_clock::time_point& origin) {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - origin).count());
}

void EmitRuntimeTrace(const std::string& event) {
    if (HttpRangeTraceEnabled()) {
        std::string timed_event = event;
        if (!timed_event.empty() && timed_event.back() == '}') {
            timed_event.pop_back();
            const auto steady_tick_us = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            timed_event += ",\"steady_tick_us\":" + std::to_string(steady_tick_us) + "}";
        }
        RADIUM_LOG_INFO("HttpRangeTrace", "HTTP_RUNTIME_TRACE " + timed_event);
    }
}

void EmitHttpPhaseTrace(const char* phase, const std::chrono::steady_clock::time_point& origin) {
    if (HttpRangeTraceEnabled()) {
        RADIUM_LOG_INFO("HttpRangeTrace", std::string("HTTP_PHASE_TRACE phase=") + phase +
            " elapsed_us=" + std::to_string(TraceElapsedMicroseconds(origin)));
    }
}

class RuntimeTimedLock {
public:
    RuntimeTimedLock(std::mutex& mutex, const char* lock_name, const char* operation,
                     uint64_t request_id = 0, uint32_t worker = 0, uint32_t segment = 0)
        : m_lock(mutex, std::defer_lock), m_lock_name(lock_name), m_operation(operation),
          m_request_id(request_id), m_worker(worker), m_segment(segment), m_enabled(HttpRangeTraceEnabled()) {
        const auto wait_start = m_enabled ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        m_lock.lock();
        if (m_enabled) {
            m_acquired = std::chrono::steady_clock::now();
            m_wait_us = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(m_acquired - wait_start).count());
        }
    }

    void Unlock() {
        if (!m_lock.owns_lock()) return;
        if (m_enabled) {
            const auto released = std::chrono::steady_clock::now();
            const uint64_t hold_us = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(released - m_acquired).count());
            m_lock.unlock();
            EmitRuntimeTrace("{\"event\":\"lock_timing\",\"lock\":\"" + std::string(m_lock_name) +
                "\",\"operation\":\"" + m_operation + "\",\"request_id\":" + std::to_string(m_request_id) +
                ",\"worker\":" + std::to_string(m_worker) + ",\"segment\":" + std::to_string(m_segment) +
                ",\"wait_us\":" + std::to_string(m_wait_us) + ",\"hold_us\":" + std::to_string(hold_us) + "}");
        } else {
            m_lock.unlock();
        }
    }

    ~RuntimeTimedLock() {
        Unlock();
    }

    RuntimeTimedLock(const RuntimeTimedLock&) = delete;
    RuntimeTimedLock& operator=(const RuntimeTimedLock&) = delete;

private:
    std::unique_lock<std::mutex> m_lock;
    const char* m_lock_name;
    const char* m_operation;
    uint64_t m_request_id{0};
    uint32_t m_worker{0};
    uint32_t m_segment{0};
    bool m_enabled{false};
    uint64_t m_wait_us{0};
    std::chrono::steady_clock::time_point m_acquired{};
};

class RuntimeDurationAccumulator {
public:
    RuntimeDurationAccumulator(uint64_t& total_us, bool enabled)
        : m_total_us(total_us), m_enabled(enabled), m_start(enabled ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{}) {}
    ~RuntimeDurationAccumulator() {
        if (m_enabled) {
            m_total_us += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - m_start).count());
        }
    }
    RuntimeDurationAccumulator(const RuntimeDurationAccumulator&) = delete;
    RuntimeDurationAccumulator& operator=(const RuntimeDurationAccumulator&) = delete;
private:
    uint64_t& m_total_us;
    bool m_enabled{false};
    std::chrono::steady_clock::time_point m_start{};
};
} // namespace

HostLimits& HostLimits::Global() {
    static HostLimits instance;
    return instance;
}

std::optional<uint32_t> HostLimits::GetCap(const std::string& host) {
    return m_policy.QueryLimit(host);
}

std::optional<uint32_t> HostLimits::RecordRefusal(const std::string& host, uint32_t working) {
    return m_policy.NotifyConnectionRefused(host, working);
}

void HostLimits::RecordWorking(const std::string& host, uint32_t working) {
    m_policy.NotifyActiveTransfers(host, working);
}

OwnConnection::OwnConnection(const std::string& server) {
    if (!server.empty()) {
        m_lease.emplace(server);
    }
}

OwnConnection::OwnConnection(OwnConnection&& other) noexcept = default;
OwnConnection::~OwnConnection() = default;

uint32_t OwnConnection::OpenCount(const std::string& server) {
    return policy::ActiveEndpointRegistry::ActiveCount(server);
}

bool OwnConnection::WaitForEnd(const std::string& server, int timeout_ms) {
    return policy::ActiveEndpointRegistry::WaitForSlotRelease(server, timeout_ms);
}

HttpDownloadEngine::HttpDownloadEngine(EngineConfig cfg) : m_cfg(cfg) {}
HttpDownloadEngine::~HttpDownloadEngine() = default;

Result<std::filesystem::path> HttpDownloadEngine::ExecuteDownload(
    TaskModel& task,
    std::atomic<bool>& pause_requested,
    std::atomic<bool>& cancel_requested,
    std::atomic<uint64_t>& task_speed_limit_bps,
    ProgressCallback on_progress,
    std::shared_ptr<TokenBucketLimiter> global_limiter,
    std::atomic<uint64_t>* global_speed_limit_bps,
    const SpeculativeHooks* speculative_hooks,
    std::atomic<int>* task_priority,
    std::atomic<uint64_t>* priority_speed_limit_bps) {

    const bool http_trace_enabled = HttpRangeTraceEnabled();
    const auto engine_start_tp = std::chrono::steady_clock::now();
    std::atomic<int64_t> t_probe_ms{0};
    std::atomic<int64_t> t_connect_ms{0};
    std::atomic<int64_t> t_disk_alloc_ms{0};
    std::atomic<int64_t> t_first_byte_ms{0};
    std::atomic<uint64_t> next_trace_request_id{0};
    std::atomic<uint32_t> active_http_requests{0};
    std::atomic<bool> first_request_recorded{false};
    std::atomic<bool> first_byte_recorded{false};
    std::atomic<bool> first_write_recorded{false};
    EmitHttpPhaseTrace("initialization_start", engine_start_tp);

    auto task_limiter = std::make_shared<TokenBucketLimiter>();
    auto priority_limiter = std::make_shared<TokenBucketLimiter>();

    auto consume_both_limiters = [&](size_t bytes, std::atomic<bool>& cancel_flag) {
        if (bytes == 0) return;
        if (task_speed_limit_bps.load(std::memory_order_relaxed) > 0) {
            task_limiter->Consume(bytes, task_speed_limit_bps, cancel_flag);
        }
        if (priority_speed_limit_bps && priority_speed_limit_bps->load(std::memory_order_relaxed) > 0) {
            priority_limiter->Consume(bytes, *priority_speed_limit_bps, cancel_flag);
        }
        if (global_limiter && global_speed_limit_bps && global_speed_limit_bps->load(std::memory_order_relaxed) > 0) {
            global_limiter->Consume(bytes, *global_speed_limit_bps, cancel_flag);
        }
    };

    auto is_rate_limited = [&]() -> bool {
        if (task_speed_limit_bps.load(std::memory_order_relaxed) > 0) return true;
        if (priority_speed_limit_bps && priority_speed_limit_bps->load(std::memory_order_relaxed) > 0) return true;
        if (global_limiter && global_speed_limit_bps && global_speed_limit_bps->load(std::memory_order_relaxed) > 0) return true;
        return false;
    };

    const bool is_single_use_signed = m_cfg.single_use_url_auto_detect && IsLikelySingleUseSignedUrl(task.url);
    if (is_single_use_signed) {
        RADIUM_LOG_INFO("BriskEngine", "Detected single-use/signed URL; skipping speculative probe");
    }
    std::map<std::string, std::string> req_headers;
    for (const auto& [k, v] : task.headers) {
        if (!IsSensitiveRuleHeader(k)) {
            req_headers[k] = v;
        }
    }
    for (const auto& [k, v] : task.auth_headers) {
        req_headers[k] = v;
    }

    // -------------------------------------------------------------------------
    // Early GET & Streaming Response Reuse Pipeline (Requirement R2)
    // Eliminates preliminary probe roundtrip by dispatching Worker 0 directly
    // with the actual GET request. Pre-allocates sparse file and initializes
    // SegmentScheduler upon response headers, streaming first segment bytes
    // without destroying the TCP/TLS connection.
    // -------------------------------------------------------------------------
    std::unique_ptr<AsyncPartWriter> part_writer;
    std::filesystem::path part_path;
    {
        std::error_code ec_part;
        if (speculative_hooks && speculative_hooks->use_explicit_part_path && !task.part_path.empty()) {
            part_path = PathSanitizer::Utf8ToPath(task.part_path);
        } else if (!task.part_path.empty() && std::filesystem::exists(task.part_path, ec_part) &&
                   task.part_path.find(task.task_id) != std::string::npos) {
            part_path = task.part_path;
        } else {
            part_path = std::filesystem::path(task.save_dir) / (task.file_name + "." + task.task_id + ".part");
        }
    }
    std::error_code ec_exist;
    const bool part_exists_on_disk = !part_path.empty() && std::filesystem::exists(part_path, ec_exist);
    const uint64_t actual_part_bytes = part_exists_on_disk ? std::filesystem::file_size(part_path, ec_exist) : 0;

    // Portable `.radpart.json` handoff: reconstruct segments from sidecar when moving a .part across PCs/folders
    if (task.segments.empty() && part_exists_on_disk && actual_part_bytes > 0) {
        std::filesystem::path sidecar = part_path;
        sidecar += ".radpart.json";
        if (auto loaded = handoff::LoadManifestFile(sidecar); loaded.has_value() && loaded->total_bytes > 0) {
            uint32_t sid = 0;
            uint64_t dl_sum = 0;
            for (const auto& r : loaded->completed_ranges) {
                const uint64_t end = std::min<uint64_t>(r.end_inclusive, loaded->total_bytes - 1);
                if (r.start <= end) {
                    const uint64_t clamped_end = std::min<uint64_t>(end, actual_part_bytes - 1);
                    task.segments.push_back(Segment{sid++, r.start, clamped_end + 1, end, clamped_end == end});
                    dl_sum += (clamped_end - r.start + 1);
                }
            }
            if (task.total_bytes == 0) task.total_bytes = loaded->total_bytes;
            if (task.downloaded_bytes == 0) task.downloaded_bytes = dl_sum;
        }
    }

    if (task.segments.empty() && task.downloaded_bytes > 0 && task.range_supported &&
        task.total_bytes > 0 && part_exists_on_disk && actual_part_bytes > 0) {
        uint64_t clamped = std::min(task.downloaded_bytes, actual_part_bytes);
        task.segments = { Segment{0, 0, clamped, task.total_bytes - 1, false} };
        task.downloaded_bytes = clamped;
    }

    bool is_resume = !task.segments.empty() && task.downloaded_bytes > 0 && part_exists_on_disk && actual_part_bytes > 0;
    uint64_t resume_start = 0;
    std::optional<uint64_t> resume_end = std::nullopt;

    if (is_resume) {
        uint64_t recomputed_dl = 0;
        for (auto& s : task.segments) {
            if (s.current_offset > actual_part_bytes) {
                s.current_offset = std::max(s.start_offset, actual_part_bytes);
                s.completed = (s.current_offset > s.end_offset);
            }
            recomputed_dl += s.downloaded_bytes();
        }
        task.downloaded_bytes = recomputed_dl;
        for (const auto& s : task.segments) {
            if (!s.completed && s.current_offset <= s.end_offset) {
                resume_start = s.current_offset;
                resume_end = s.end_offset;
                break;
            }
        }
        if (!task.etag.empty() && task.etag.rfind("W/", 0) != 0) {
            req_headers["If-Range"] = task.etag;
        } else if (!task.last_modified.empty()) {
            req_headers["If-Range"] = task.last_modified;
        }
    } else if (!part_exists_on_disk || actual_part_bytes == 0) {
        task.segments.clear();
        task.downloaded_bytes = 0;
    }

    // Shared state between Worker 0 and secondary workers
    std::shared_ptr<LiveSegment> seg0;
    bool is_segmented = false;
    std::atomic<bool> fatal_abort{false};
    std::atomic<bool> disable_splitting{false};
    std::atomic<uint32_t> running_workers{0};
    std::mutex err_mu;
    std::optional<Error> fatal_error;
    std::vector<LightweightThread> secondary_workers;
    std::unique_ptr<MirrorPool> mirror_pool;
    uint64_t single_stream_written = is_resume ? resume_start : 0;
    uint64_t single_stream_speed = 0;
    auto transfer_start_tp = std::chrono::steady_clock::now();
    radium::TransferSpeedMeter speed_meter;
    speed_meter.Reset(single_stream_written, transfer_start_tp);
    std::mutex progress_mu;
    auto last_emit_tp = transfer_start_tp;
    bool seg_first_progress_emitted = false;
    uint32_t base_max_conns = std::clamp(task.max_connections > 0 ? task.max_connections : 8u, 1u, 128u);
    std::string target_host;
    std::string target_server;
    if (auto pu = HttpClient::ParseUrl(task.url); pu.ok()) {
        target_host = pu.value->host;
        target_server = target_host + ":" + std::to_string(pu.value->port);
        if (auto learned_cap = HostLimits::Global().GetCap(target_host)) {
            base_max_conns = std::min(base_max_conns, *learned_cap);
        }
    }
    uint32_t max_conns = base_max_conns;
    const int initial_prio = task_priority ? task_priority->load(std::memory_order_relaxed) : static_cast<int>(task.priority);
    if (initial_prio == static_cast<int>(TaskPriority::kLow)) {
        max_conns = std::max<uint32_t>(1u, base_max_conns / 2);
    }
    std::atomic<uint64_t> best_single_bps{0};
    std::atomic<uint64_t> total_net_rx_bytes{0};
    std::atomic<uint32_t> active_receiving_workers{0};
    std::atomic<int64_t> last_disk_held_ms{0};
    SlidingLinkMeter link_meter;
    std::unique_ptr<SegmentScheduler> scheduler;

    auto make_writer_config = [&]() {
        AsyncPartWriterConfig wcfg;
        wcfg.coalesce_bytes = 1048576; // 1 MiB coalesced sequential writes
        wcfg.idle_flush_interval = std::chrono::milliseconds(200);
        wcfg.budget = GlobalWriteBudget::Shared();
        wcfg.on_written = [&scheduler](int seg_id, uint64_t offset, uint64_t len) {
            if (scheduler && seg_id >= 0) {
                scheduler->MarkWritten(static_cast<uint32_t>(seg_id), offset, len);
            }
        };
        return wcfg;
    };

    auto emit_segmented_progress_if_due = [&](bool force_first) {
        if (!on_progress || !scheduler) return;
        std::unique_lock<std::mutex> plk(progress_mu, std::try_to_lock);
        if (!plk.owns_lock()) return;
        auto now = std::chrono::steady_clock::now();
        auto diff_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_emit_tp).count();
        if (!force_first && seg_first_progress_emitted && diff_ms < 250) {
            return;
        }
        uint64_t dl = scheduler->TotalDownloadedBytes();
        if (dl == 0) return;
        seg_first_progress_emitted = true;
        uint64_t physical_bps = speed_meter.Update(dl, now);
        last_emit_tp = now;

        EngineProgress ep;
        ep.task_id = task.task_id;
        ep.state = TaskState::kDownloading;
        ep.downloaded_bytes = dl;
        ep.total_bytes = task.total_bytes;
        ep.speed_bps = physical_bps;
        ep.range_supported = true;
        ep.resolved_filename = task.file_name;
        ep.part_path = task.part_path;
        ep.etag = task.etag;
        ep.last_modified = task.last_modified;
        ep.status_detail = "Downloading (" + std::to_string(std::max<size_t>(1, scheduler->ActiveWorkerCount())) + " active connections)";
        ep.segments = scheduler->GetSnapshots();
        ep.durable_segments = scheduler->GetDurableSnapshots();
        plk.unlock();
        on_progress(ep);
    };

    // Secondary worker function (Workers 1..N-1)
    auto worker_fn = [&](uint32_t worker_idx) {
        running_workers.fetch_add(1, std::memory_order_relaxed);
        if (http_trace_enabled) {
            EmitRuntimeTrace("{\"event\":\"worker_start\",\"worker\":" + std::to_string(worker_idx) +
                ",\"elapsed_us\":" + std::to_string(TraceElapsedMicroseconds(engine_start_tp)) +
                ",\"active_workers\":" + std::to_string(running_workers.load()) + "}");
        }
        uint64_t idle_wait_us = 0;
        uint64_t queue_wait_us = 0;
        uint64_t queue_wait_count = 0;
        auto stop_worker = [&]() {
            const uint32_t active_workers = running_workers.fetch_sub(1, std::memory_order_relaxed) - 1;
            if (http_trace_enabled) {
                EmitRuntimeTrace("{\"event\":\"worker_stop\",\"worker\":" + std::to_string(worker_idx) +
                    ",\"elapsed_us\":" + std::to_string(TraceElapsedMicroseconds(engine_start_tp)) +
                    ",\"active_workers\":" + std::to_string(active_workers) +
                    ",\"idle_wait_us\":" + std::to_string(idle_wait_us) +
                    ",\"queue_wait_us\":" + std::to_string(queue_wait_us) +
                    ",\"queue_wait_count\":" + std::to_string(queue_wait_count) + "}");
            }
        };

        while (!fatal_abort.load() && !pause_requested.load() && !cancel_requested.load() && scheduler) {
            const auto wait_started = std::chrono::steady_clock::now();
            auto seg = scheduler->AcquireNextOrStealSegment(!disable_splitting.load());
            const bool initially_waiting_for_segment = !seg;
            if (!seg) {
                if (scheduler->AllCompleted()) {
                    break;
                }
                bool acquired = false;
                auto wait_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
                while (!fatal_abort.load() && !pause_requested.load() && !cancel_requested.load() &&
                       !scheduler->AllCompleted() && std::chrono::steady_clock::now() < wait_deadline) {
                    scheduler->WaitForWork(50, [&]() {
                        return fatal_abort.load() || pause_requested.load() || cancel_requested.load();
                    });
                    if (fatal_abort.load() || pause_requested.load() || cancel_requested.load() || scheduler->AllCompleted()) {
                        break;
                    }
                    if (scheduler->CanSplitAnySegment() || scheduler->HasIncompleteUnassignedSegment()) {
                        seg = scheduler->AcquireNextOrStealSegment(!disable_splitting.load());
                        if (seg) {
                            acquired = true;
                            break;
                        }
                    }
                }
                if (!acquired && !seg) {
                    const uint64_t wait_us = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - wait_started).count());
                    idle_wait_us += wait_us;
                    queue_wait_us += wait_us;
                    ++queue_wait_count;
                    break;
                }
            }
            const uint64_t acquisition_wait_us = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - wait_started).count());
            idle_wait_us += acquisition_wait_us;
            if (initially_waiting_for_segment) {
                queue_wait_us += acquisition_wait_us;
                ++queue_wait_count;
            }

            int retries = 0;
            uint64_t last_progress_offset = seg->current_offset.load();
            const uint64_t my_owner_gen = seg->owner_generation.load(std::memory_order_acquire);
            bool need_overlap_verify = true;
            while (!fatal_abort.load() && !pause_requested.load() && !cancel_requested.load()) {
                if (seg->owner_generation.load(std::memory_order_acquire) != my_owner_gen) {
                    // Preempted by another worker due to slow TTFB
                    break;
                }
                uint64_t curr = seg->current_offset.load();
                uint64_t end = seg->end_offset.load();
                if (curr > end) {
                    seg->ClearRequestEndHint();
                    seg->completed.store(true);
                    seg->active_worker.store(false);
                    scheduler->NotifyAll();
                    break;
                }

                // Prism adaptive windowed range [4 MiB, 16 MiB] (~2s per request)
                // Keeps TCP/TLS sockets in WinHTTP Keep-Alive pool and prevents split cancellations.
                // Before the first speed measurement settles (cur_task_bps == 0), start at 16 MiB
                // so initial equipartitioned requests are not fragmented into 4 MiB chunks.
                constexpr uint64_t kMinWindowBytes = 4ULL * 1024ULL * 1024ULL;
                constexpr uint64_t kMaxWindowBytes = 256ULL * 1024ULL * 1024ULL;
                const uint64_t cur_task_bps = speed_meter.Current();
                uint64_t window_bytes = kMaxWindowBytes;
                if (cur_task_bps > 0) {
                    const uint64_t active_w = std::max<uint64_t>(1ULL, scheduler->ActiveWorkerCount());
                    const uint64_t per_worker_bps = cur_task_bps / active_w;
                    window_bytes = std::clamp<uint64_t>(
                        per_worker_bps * 2ULL, kMinWindowBytes, kMaxWindowBytes);
                }
                uint64_t req_end = end;
                if (!disable_splitting.load() && (end - curr + 1ULL) > window_bytes) {
                    const uint64_t aligned_len = (window_bytes + 4095ULL) & ~4095ULL;
                    req_end = std::min<uint64_t>(end, curr + aligned_len - 1ULL);
                }
                seg->SetRequestEndHint(req_end);

                // Byte-level overlap verification on resumed/stolen/retried segments with >= 64 written bytes.
                // Skip redundant disk flush + readback on clean, unbroken window continuations on the same segment.
                const uint64_t worker_overlap_bytes = need_overlap_verify
                    ? integrity::ComputeResumeOverlapWindow(curr, seg->start_offset)
                    : 0ULL;
                uint64_t worker_overlap_rem = worker_overlap_bytes;
                std::vector<uint8_t> worker_overlap_rx;
                const uint64_t req_range_start = curr - worker_overlap_bytes;

                std::atomic<bool> req_cancel{false};
                bool worker_counted_receiving = false;
                std::optional<OwnConnection> own_conn;
                seg->AttachCancelFlag(&req_cancel);
                bool server_ignored_range = false;
                int captured_retry_after_sec_w = 0;
                const uint64_t trace_request_id = http_trace_enabled
                    ? next_trace_request_id.fetch_add(1, std::memory_order_relaxed) + 1 : 0;
                const auto request_start_tp = std::chrono::steady_clock::now();
                std::atomic<int64_t> first_header_steady_ms{0};
                const uint32_t active_at_start = active_http_requests.fetch_add(1, std::memory_order_relaxed) + 1;
                uint64_t client_bytes_received = 0;
                uint64_t file_bytes_written = 0;
                uint64_t file_write_duration_us = 0;
                uint64_t file_write_max_duration_us = 0;
                uint64_t file_write_count = 0;
                uint64_t callback_processing_us = 0;
                uint64_t limiter_wait_us = 0;
                uint64_t response_content_length = 0;
                uint64_t response_range_start = 0;
                uint64_t response_range_end = 0;
                int response_status = 0;
                std::string cancel_reason;

                if (http_trace_enabled) {
                    EmitRuntimeTrace("{\"event\":\"request_start\",\"request_id\":" + std::to_string(trace_request_id) +
                        ",\"worker\":" + std::to_string(worker_idx) + ",\"segment\":" + std::to_string(seg->segment_id) +
                        ",\"range_start\":" + std::to_string(req_range_start) + ",\"range_end\":" + std::to_string(req_end) +
                        ",\"elapsed_us\":" + std::to_string(TraceElapsedMicroseconds(engine_start_tp)) +
                        ",\"active_requests\":" + std::to_string(active_at_start) + "}");
                }

                auto mirror_idx = mirror_pool ? mirror_pool->SourceForWorker(worker_idx) : std::nullopt;
                const std::string active_url = mirror_idx.has_value() ? mirror_pool->UrlFor(*mirror_idx) : task.url;
                const auto active_hdrs = mirror_idx.has_value() ? MirrorPool::BuildMirrorHeaders(req_headers) : req_headers;

                auto res = HttpClient::PerformGet(
                    active_url,
                    active_hdrs,
                    req_range_start,
                    req_end,
                    m_cfg.stall_timeout_ms,
                    m_cfg.allow_loopback_redirect,
                    req_cancel,
                    [&](const HttpResponseMeta& meta) -> HeaderAction {
                        first_header_steady_ms.store(
                            std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now().time_since_epoch()).count(),
                            std::memory_order_relaxed);
                        response_status = meta.status_code;
                        response_content_length = meta.content_length;
                        response_range_start = meta.range_start;
                        response_range_end = meta.range_end;
                        captured_retry_after_sec_w = meta.retry_after_sec;
                        if (meta.status_code == 428 || meta.status_code == 429 || meta.status_code >= 500) {
                            return HeaderAction::kAbort;
                        }
                        if (meta.status_code == 416) {
                            if (curr == 0 && task.total_bytes == 0 && meta.is_unsatisfied_range && meta.has_range_total && meta.range_total == 0) {
                                seg->completed.store(true);
                                return HeaderAction::kStopSuccess;
                            }
                            std::lock_guard<std::mutex> lk(err_mu);
                            fatal_error = Error{"ERR_HTTP_RANGE_NOT_SATISFIABLE", "HTTP 416 Range Not Satisfiable on active segment", false, true};
                            fatal_abort.store(true);
                            return HeaderAction::kAbort;
                        }
                        if (meta.status_code == 200) {
                            server_ignored_range = true;
                            disable_splitting.store(true);
                            RADIUM_LOG_WARN("BriskEngine", "Server returned 200 OK to range request on worker (expected " +
                                std::to_string(curr) + "-" + std::to_string(end) + "); aborting secondary stream");
                            return HeaderAction::kAbort;
                        }
                        if (meta.status_code >= 400) {
                            return HeaderAction::kAbort;
                        }
                        if (meta.status_code != 206 || !meta.is_partial_content || meta.content_range_malformed) {
                            std::lock_guard<std::mutex> lk(err_mu);
                            fatal_error = Error{"ERR_HTTP_RANGE_PROTOCOL", "Server returned invalid or malformed Content-Range header", false, false};
                            fatal_abort.store(true);
                            return HeaderAction::kAbort;
                        }
                        if (meta.range_start != req_range_start) {
                            server_ignored_range = true;
                            disable_splitting.store(true);
                            RADIUM_LOG_WARN("BriskEngine", "Server range_start mismatch (got " +
                                std::to_string(meta.range_start) + ", expected " + std::to_string(req_range_start) + "); aborting secondary stream");
                            return HeaderAction::kAbort;
                        }
                        {
                            if (mirror_idx.has_value()) {
                                if (task.total_bytes > 0 && meta.has_range_total && meta.range_total != task.total_bytes) {
                                    mirror_pool->RecordFailure(*mirror_idx, "ERR_HTTP_FILE_CHANGED", meta.status_code);
                                    return HeaderAction::kAbort;
                                }
                            } else {
                                std::string mismatch_reason;
                                if (!ValidateResponseValidators(task.etag, target_host, target_host,
                                                                task.last_modified, task.total_bytes,
                                                                meta, mismatch_reason)) {
                                    std::lock_guard<std::mutex> lk(err_mu);
                                    fatal_error = Error{"ERR_HTTP_FILE_CHANGED", mismatch_reason, false, false};
                                    fatal_abort.store(true);
                                    return HeaderAction::kAbort;
                                }
                            }
                        }
                        if (meta.range_end < meta.range_start || (task.total_bytes > 0 && meta.range_end >= task.total_bytes)) {
                            std::lock_guard<std::mutex> lk(err_mu);
                            fatal_error = Error{"ERR_HTTP_RANGE_PROTOCOL", "Server returned impossible range bounds (end < start or end >= total)", false, false};
                            fatal_abort.store(true);
                            return HeaderAction::kAbort;
                        }
                        if (task.total_bytes > 0 && meta.range_total > 0 && meta.range_total != task.total_bytes) {
                            std::lock_guard<std::mutex> lk(err_mu);
                            fatal_error = Error{"ERR_HTTP_VALIDATOR_MISMATCH",
                                "Remote entity length changed mid-download (expected " +
                                std::to_string(task.total_bytes) + ", got " + std::to_string(meta.range_total) + ")", false, false};
                            fatal_abort.store(true);
                            return HeaderAction::kAbort;
                        }
                        uint64_t expected_span = meta.range_end - meta.range_start + 1;
                        if (meta.has_content_length && meta.content_length != expected_span) {
                            std::lock_guard<std::mutex> lk(err_mu);
                            fatal_error = Error{"ERR_HTTP_RANGE_PROTOCOL",
                                "Content-Length (" + std::to_string(meta.content_length) +
                                ") does not match Content-Range span (" + std::to_string(expected_span) + ")", false, false};
                            fatal_abort.store(true);
                            return HeaderAction::kAbort;
                        }
                        {
                            RuntimeTimedLock split_lock(seg->write_mu, "segment_write", "header_split_check",
                                trace_request_id, worker_idx, seg->segment_id);
                            if (seg->end_offset.load() >= req_end) {
                                seg->split_pending.store(false);
                            }
                        }
                        return HeaderAction::kContinue;
                    },
                    [&](const uint8_t* data, size_t len) -> bool {
                        RuntimeDurationAccumulator callback_timer(callback_processing_us, http_trace_enabled);
                        seg->receiving.store(true, std::memory_order_relaxed);
                        if (!worker_counted_receiving) {
                            worker_counted_receiving = true;
                            if (!target_server.empty()) own_conn.emplace(target_server);
                            const uint32_t rx_cnt = (std::max)(
                                active_receiving_workers.fetch_add(1, std::memory_order_relaxed) + 1,
                                OwnConnection::OpenCount(target_server));
                            if (!target_host.empty()) {
                                HostLimits::Global().RecordWorking(target_host, rx_cnt);
                            }
                        }
                        seg->TouchDataActivity();
                        client_bytes_received += static_cast<uint64_t>(len);
                        const uint64_t agg_rx = total_net_rx_bytes.fetch_add(static_cast<uint64_t>(len), std::memory_order_relaxed) + static_cast<uint64_t>(len);
                        if (fatal_abort.load() || pause_requested.load() || cancel_requested.load() ||
                            seg->owner_generation.load(std::memory_order_acquire) != my_owner_gen) {
                            cancel_reason = pause_requested.load() ? "user_pause" :
                                (cancel_requested.load() ? "user_cancel" : "fatal_abort");
                            req_cancel.store(true);
                            return false;
                        }

                        // Verify byte-level overlap before advancing/writing segment
                        if (worker_overlap_rem > 0) {
                            const size_t take = static_cast<size_t>(std::min<uint64_t>(worker_overlap_rem, static_cast<uint64_t>(len)));
                            worker_overlap_rx.insert(worker_overlap_rx.end(), data, data + take);
                            worker_overlap_rem -= take;
                            data += take;
                            len -= take;
                            if (worker_overlap_rem == 0) {
                                if (part_writer) {
                                    part_writer->FlushSegment(static_cast<int>(seg->segment_id));
                                }
                                std::vector<uint8_t> disk_slice(worker_overlap_bytes);
                                bool read_ok = ReadPartFileSlice(part_path, disk_slice.data(), worker_overlap_bytes, req_range_start);
                                if ((!read_ok || std::memcmp(disk_slice.data(), worker_overlap_rx.data(), worker_overlap_bytes) != 0) && part_writer) {
                                    part_writer->Flush(false);
                                    read_ok = ReadPartFileSlice(part_path, disk_slice.data(), worker_overlap_bytes, req_range_start);
                                }
                                if (!read_ok || std::memcmp(disk_slice.data(), worker_overlap_rx.data(), worker_overlap_bytes) != 0) {
                                    std::lock_guard<std::mutex> lk(err_mu);
                                    fatal_error = Error{"ERR_HTTP_FILE_CHANGED",
                                        "Remote file bytes changed on segment overlap verification", false, false};
                                    fatal_abort.store(true);
                                    scheduler->NotifyAll();
                                    cancel_reason = "file_changed";
                                    req_cancel.store(true);
                                    return false;
                                }
                                std::vector<uint8_t>().swap(worker_overlap_rx);
                            }
                            if (len == 0) {
                                return true;
                            }
                        }

                        const auto limiter_started = std::chrono::steady_clock::now();
                        consume_both_limiters(len, req_cancel);
                        limiter_wait_us += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now() - limiter_started).count());

                        RuntimeTimedLock write_lk(seg->write_mu, "segment_write", "body_write_callback",
                            trace_request_id, worker_idx, seg->segment_id);
                        uint64_t write_pos = seg->current_offset.load();
                        uint64_t current_end = seg->end_offset.load();
                        if (write_pos > current_end) {
                            seg->completed.store(true);
                            cancel_reason = current_end < req_end ? "range_split" : "segment_complete";
                            req_cancel.store(true);
                            return false;
                        }

                        uint64_t max_writable = (current_end >= write_pos) ? (current_end - write_pos + 1) : 0;
                        if (max_writable == 0) {
                            seg->completed.store(true);
                            cancel_reason = current_end < req_end ? "range_split" : "segment_complete";
                            req_cancel.store(true);
                            return false;
                        }
                        size_t to_write = static_cast<size_t>(std::min<uint64_t>(static_cast<uint64_t>(len), max_writable));

                        seg->current_offset.fetch_add(to_write);
                        const bool hit_seg_end = (seg->current_offset.load() > current_end);
                        const bool should_terminate_chunk = (to_write < len || hit_seg_end);
                        if (should_terminate_chunk) {
                            cancel_reason = (current_end < req_end) ? "range_split" : "segment_complete";
                            if (hit_seg_end) {
                                seg->completed.store(true);
                            }
                            req_cancel.store(true);
                        }
                        // Unlock segment write lock before enqueuing to AsyncPartWriter (64 MiB GlobalWriteBudget)
                        write_lk.Unlock();

                        const auto file_write_start = std::chrono::steady_clock::now();
                        const int64_t fw_start_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            file_write_start.time_since_epoch()).count();
                        seg->PauseForDiskWait(fw_start_ms);
                        const bool enqueue_ok = part_writer &&
                            part_writer->EnqueueWrite(
                                static_cast<int>(seg->segment_id),
                                write_pos,
                                data,
                                to_write,
                                &cancel_requested,
                                &pause_requested);
                        seg->ResumeFromDiskWait(std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch()).count());
                        if (enqueue_ok && !first_write_recorded.exchange(true)) {
                            diagnostics::StartupDiagnosticRecorder::Instance().RecordEvent(
                                task.task_id, "First bytes queued to writer",
                                "Segment worker " + std::to_string(worker_idx) + " queued " + std::to_string(to_write) +
                                " bytes at offset " + std::to_string(write_pos));
                        }
                        {
                            const auto file_write_end = std::chrono::steady_clock::now();
                            const uint64_t write_us = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                file_write_end - file_write_start).count());
                            file_write_duration_us += write_us;
                            file_write_max_duration_us = std::max(file_write_max_duration_us, write_us);
                            ++file_write_count;
                            if (write_us > 5000ULL || (part_writer && part_writer->IsBackpressured())) {
                                last_disk_held_ms.store(
                                    std::chrono::duration_cast<std::chrono::milliseconds>(
                                        file_write_end.time_since_epoch()).count(),
                                    std::memory_order_relaxed);
                            }
                        }
                        if (!enqueue_ok) {
                            if (pause_requested.load() || cancel_requested.load()) {
                                cancel_reason = pause_requested.load() ? "user_pause" : "user_cancel";
                                req_cancel.store(true);
                                return false;
                            }
                            std::lock_guard<std::mutex> lk(err_mu);
                            auto werr = part_writer ? part_writer->LastError() : Result<void>::Err("ERR_DISK_FULL", "AsyncPartWriter error");
                            fatal_error = Error{werr.error ? werr.error->code : "ERR_DISK_FULL",
                                                werr.error ? werr.error->message : "Disk write failed on segment", false, true};
                            fatal_abort.store(true);
                            scheduler->NotifyAll();
                            req_cancel.store(true);
                            cancel_reason = "disk_write_error";
                            return false;
                        }
                        file_bytes_written += static_cast<uint64_t>(to_write);

                        if (!should_terminate_chunk && client_bytes_received > 0) {
                            const auto now_tp = std::chrono::steady_clock::now();
                            const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now_tp.time_since_epoch()).count();
                            const int64_t held_ms = last_disk_held_ms.load(std::memory_order_relaxed);
                            const bool disk_held_recently = (held_ms > 0) && ((now_ms - held_ms) < 2000LL);
                            link_meter.Note(agg_rx, disk_held_recently);

                            const int64_t wall_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                now_tp - request_start_tp).count();
                            // Throughput yardstick: require >= 500ms & >= 256 KiB before recording single-worker peak
                            if (wall_ms >= 500 && client_bytes_received >= 262144ULL) {
                                uint64_t yard_bps = client_bytes_received * 1000ULL / static_cast<uint64_t>(wall_ms);
                                seg->last_speed_bps.store(yard_bps, std::memory_order_relaxed);
                                uint64_t prev_best = best_single_bps.load(std::memory_order_relaxed);
                                while (yard_bps > prev_best &&
                                       !best_single_bps.compare_exchange_weak(prev_best, yard_bps, std::memory_order_relaxed)) {}
                            }

                            const int64_t req_start_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                request_start_tp.time_since_epoch()).count();
                            const int64_t hdr_ms = first_header_steady_ms.load(std::memory_order_relaxed);
                            const int64_t connect_ms = (hdr_ms > req_start_ms) ? (hdr_ms - req_start_ms) : 0;
                            const int64_t excluded_ms = connect_ms + static_cast<int64_t>((limiter_wait_us + file_write_duration_us) / 1000ULL);
                            const int64_t on_net_ms = wall_ms - excluded_ms;
                            const uint64_t rem_bytes = (seg->end_offset.load() > seg->current_offset.load())
                                ? (seg->end_offset.load() - seg->current_offset.load() + 1) : 0;

                            throughput::WorkerHealthInput health_in{};
                            health_in.active_net_ms = on_net_ms;
                            health_in.bytes_received = client_bytes_received;
                            health_in.remaining_bytes = rem_bytes;
                            health_in.single_worker_best_bps = best_single_bps.load(std::memory_order_relaxed);
                            health_in.aggregate_best_bps = link_meter.BestBps();
                            health_in.active_workers = scheduler ? static_cast<uint32_t>(scheduler->ActiveWorkerCount()) : 0U;
                            health_in.consecutive_failures = scheduler ? static_cast<uint32_t>(scheduler->GetConsecutiveFailures()) : 0U;
                            health_in.rate_limited = is_rate_limited();
                            health_in.disk_stalled_recently = disk_held_recently;

                            const bool other_workers_active =
                                active_receiving_workers.load(std::memory_order_relaxed) > 1U;
                            if (throughput::ShouldRecycleSlowWorker(health_in) ||
                                (other_workers_active && !disk_held_recently && !is_rate_limited() &&
                                 seg->IsAdaptiveStalled(now_ms))) {
                                cancel_reason = "trickle_recycle";
                                req_cancel.store(true);
                                return false;
                            }
                        }
                        return !should_terminate_chunk;
                    },
                    m_cfg.net_opts);

                seg->DetachCancelFlag();
                own_conn.reset();
                if (worker_counted_receiving) {
                    active_receiving_workers.fetch_sub(1, std::memory_order_relaxed);
                }
                const uint32_t active_after_request = active_http_requests.fetch_sub(1, std::memory_order_relaxed) - 1;

                if (http_trace_enabled) {
                    const auto request_end_tp = std::chrono::steady_clock::now();
                    const bool body_complete = response_status > 0 && response_content_length > 0 &&
                        client_bytes_received >= response_content_length;
                    const std::string outcome = body_complete ? "complete" :
                        (!cancel_reason.empty() ? "cancelled" : "failed");
                    EmitRuntimeTrace("{\"event\":\"request_end\",\"request_id\":" + std::to_string(trace_request_id) +
                        ",\"worker\":" + std::to_string(worker_idx) + ",\"status\":" + std::to_string(response_status) +
                        ",\"response_start\":" + std::to_string(response_range_start) +
                        ",\"response_end\":" + std::to_string(response_range_end) +
                        ",\"response_content_length\":" + std::to_string(response_content_length) +
                        ",\"client_bytes_received\":" + std::to_string(client_bytes_received) +
                        ",\"file_bytes_written\":" + std::to_string(file_bytes_written) +
                        ",\"file_write_duration_us\":" + std::to_string(file_write_duration_us) +
                        ",\"file_write_max_duration_us\":" + std::to_string(file_write_max_duration_us) +
                        ",\"file_write_count\":" + std::to_string(file_write_count) +
                        ",\"callback_processing_us\":" + std::to_string(callback_processing_us) +
                        ",\"limiter_wait_us\":" + std::to_string(limiter_wait_us) +
                        ",\"elapsed_us\":" + std::to_string(TraceElapsedMicroseconds(engine_start_tp)) +
                        ",\"duration_us\":" + std::to_string(std::chrono::duration_cast<std::chrono::microseconds>(request_end_tp - request_start_tp).count()) +
                        ",\"active_requests\":" + std::to_string(active_after_request) +
                        ",\"outcome\":\"" + outcome + "\",\"cancel_reason\":\"" + cancel_reason + "\"}");
                }

                if (seg->current_offset.load() > seg->end_offset.load()) {
                    seg->ClearRequestEndHint();
                    seg->completed.store(true);
                    seg->active_worker.store(false);
                    scheduler->NotifyAll();
                    break;
                }

                if (seg->owner_generation.load(std::memory_order_acquire) != my_owner_gen) {
                    // Preempted by another worker; exit cleanly without clearing active_worker or counting as failure.
                    break;
                }

                if (cancel_reason == "range_split") {
                    seg->split_pending.store(false);
                }

                if (pause_requested.load() || cancel_requested.load() || fatal_abort.load()) {
                    seg->ClearRequestEndHint();
                    seg->active_worker.store(false);
                    break;
                }

                if (server_ignored_range) {
                    seg->ClearRequestEndHint();
                    if (!scheduler->RollbackUnstartedStolenSegment(seg->segment_id)) {
                        std::lock_guard<std::mutex> lk(err_mu);
                        fatal_error = Error{"ERR_HTTP_RANGE_PROTOCOL", "Server failed range check on active segment", false, false};
                        fatal_abort.store(true);
                        scheduler->NotifyAll();
                    }
                    break;
                }

                uint64_t cur_pos = seg->current_offset.load();
                if (cur_pos > last_progress_offset) {
                    last_progress_offset = cur_pos;
                    retries = 0;
                    scheduler->RecordSuccess();
                    if (!disable_splitting.load()) {
                        scheduler->TryRampUpConnections(max_conns);
                    }
                }

                if (cancel_reason == "trickle_recycle") {
                    // Immediately reconnect on a fresh TCP socket without penalty
                    need_overlap_verify = true;
                    continue;
                }
                if (cancel_reason == "range_split") {
                    need_overlap_verify = true;
                    if (seg->current_offset.load() <= seg->end_offset.load()) {
                        continue;
                    }
                    break;
                }
                if (cancel_reason == "segment_complete") {
                    break;
                }

                if (!res.ok()) {
                    need_overlap_verify = true;
                    if (mirror_idx.has_value()) {
                        mirror_pool->RecordFailure(*mirror_idx, res.error->code, response_status);
                        continue;
                    }
                    uint32_t fail_streak = scheduler->IncrementConsecutiveFailures();
                    int retry_after_ms = 0;

                    bool is_server_overloaded = (res.error->code == "ERR_HTTP_429_RATE_LIMITED" ||
                                                 (response_status == 503 && res.error->code == "ERR_HTTP_5XX_TRANSIENT"));

                    if (is_server_overloaded) {
                        if (response_status == 428) {
                            scheduler->SetMaxConnections(1);
                            disable_splitting.store(true);
                        } else {
                            scheduler->ReduceConnectionsStepped();
                        }
                        uint32_t reduced_max = scheduler->GetMaxConnections();
                        if (reduced_max <= 1) {
                            disable_splitting.store(true);
                        }
                        if (!target_host.empty()) {
                            const uint32_t rx_cnt = (std::max)({
                                1u,
                                active_receiving_workers.load(std::memory_order_relaxed),
                                OwnConnection::OpenCount(target_server)
                            });
                            if (auto cap = HostLimits::Global().RecordRefusal(target_host, rx_cnt)) {
                                scheduler->SetMaxConnections(std::min(reduced_max, *cap));
                            }
                        }
                        if (captured_retry_after_sec_w > 60) {
                            seg->active_worker.store(false);
                            std::lock_guard<std::mutex> lk(err_mu);
                            fatal_error = Error{
                                (response_status == 428 || response_status == 429) ? "ERR_HTTP_429_RATE_LIMITED" : "ERR_HTTP_503",
                                "Server requested Retry-After delay of " + std::to_string(captured_retry_after_sec_w) + "s",
                                true, true
                            };
                            fatal_abort.store(true);
                            stop_worker();
                            return;
                        }

                        retry_after_ms = (captured_retry_after_sec_w > 0)
                                            ? (captured_retry_after_sec_w * 1000)
                                            : 2000;
                        RADIUM_LOG_WARN("BriskEngine", "Server overload/rate limit (HTTP " +
                            std::to_string(response_status) + ") on segment #" +
                            std::to_string(seg->segment_id) + "; reduced target concurrency to " +
                            std::to_string(scheduler->GetMaxConnections()) + ", waiting " +
                            std::to_string(retry_after_ms) + " ms");

                        uint32_t current_max = scheduler->GetMaxConnections();
                        if (running_workers.load() > current_max && running_workers.load() > 1) {
                            seg->active_worker.store(false);
                            stop_worker();
                            return;
                        }
                    } else if (res.error->code == "ERR_NET_CONNECTION_RESET" ||
                               res.error->code == "ERR_NET_CONNECT" ||
                               res.error->code == "ERR_NET_TIMEOUT" ||
                               res.error->code == "ERR_NET_SEND") {
                        // Do not permanently halve connections on transient TCP/stall timeouts;
                        // only back off if we see a severe streak (>= 8) and let TryRampUpConnections recover.
                        if (fail_streak >= 8) {
                            scheduler->ReduceConnectionsStepped();
                        }
                    }

                    int max_retries = is_server_overloaded ? 8 : m_cfg.max_retries_per_worker;
                    uint32_t max_streak = is_server_overloaded
                        ? 24u
                        : std::max<uint32_t>(24u, max_conns * 3u);

                    if (!res.error->retryable || retries >= max_retries ||
                        (fail_streak > max_streak && scheduler->GetMaxConnections() <= 1)) {
                        RADIUM_LOG_ERROR("BriskEngine", "Task " + task.task_id + " segment #" +
                            std::to_string(seg->segment_id) + " fatal error: " + res.error->code +
                            " (" + res.error->message + "), cancel_reason=" + cancel_reason +
                            ", retries=" + std::to_string(retries) + ", fail_streak=" + std::to_string(fail_streak));
                        seg->active_worker.store(false);
                        std::lock_guard<std::mutex> lk(err_mu);
                        if (!fatal_error.has_value()) {
                            fatal_error = res.error;
                        }
                        fatal_abort.store(true);
                        break;
                    }
                    ++retries;
                    thread_local std::mt19937 rng{std::random_device{}()};
                    std::uniform_int_distribution<int> jitter_dist(0, 149);
                    int exp_backoff = (100 * (1 << std::min(retries, 6))) + jitter_dist(rng);
                    int backoff_ms = (retry_after_ms > 0) ? retry_after_ms : std::min(exp_backoff, 15000);
                    const auto backoff_started = std::chrono::steady_clock::now();

                    for (int slept = 0; slept < backoff_ms; slept += 50) {
                        if (fatal_abort.load() || pause_requested.load() || cancel_requested.load()) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(std::min(50, backoff_ms - slept)));
                    }
                    if (http_trace_enabled) {
                        const auto actual_wait_us = std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now() - backoff_started).count();
                        EmitRuntimeTrace("{\"event\":\"retry_wait\",\"worker\":" + std::to_string(worker_idx) +
                            ",\"segment\":" + std::to_string(seg->segment_id) + ",\"retry\":" + std::to_string(retries) +
                            ",\"requested_wait_ms\":" + std::to_string(backoff_ms) +
                            ",\"actual_wait_us\":" + std::to_string(actual_wait_us) +
                            ",\"elapsed_us\":" + std::to_string(TraceElapsedMicroseconds(engine_start_tp)) + "}");
                    }
                } else {
                    if (mirror_idx.has_value()) {
                        mirror_pool->RecordSuccess(*mirror_idx, client_bytes_received);
                    }
                    scheduler->ResetConsecutiveFailures();
                    need_overlap_verify = false;
                }
            }
        }
        stop_worker();
    };

    // Dispatch Worker 0 directly with the actual GET request
    if (!first_request_recorded.exchange(true)) {
        diagnostics::StartupDiagnosticRecorder::Instance().RecordEvent(
            task.task_id, "First HTTP request dispatched",
            "Worker 0 requesting " + (is_resume ? ("resume bytes " + std::to_string(resume_start) + "-") : "bytes 0-") + " to " + task.url);
    }

    constexpr int kMaxInitialAttempts = 5;
    Result<HttpResponseMeta> initial_res = Result<HttpResponseMeta>::Ok({});
    int captured_retry_after_sec = 0;
    bool single_stream_resuming = false;
    bool restart_from_zero = false;
    bool force_range_zero_on_403 = false;
    std::string captured_server_digest_algo;
    std::string captured_server_digest_hex;
    uint64_t seg0_owner_gen = 0;

    auto stop_attempt_workers = [&]() {
        if (!secondary_workers.empty()) {
            fatal_abort.store(true);
            if (scheduler) {
                scheduler->NotifyAll();
            }
            for (auto& t : secondary_workers) {
                if (t.joinable()) {
                    t.join();
                }
            }
            secondary_workers.clear();
            fatal_abort.store(false);
        }
        if (seg0) {
            seg0->DetachCancelFlag();
        }
        seg0.reset();
        scheduler.reset();
        is_segmented = false;
    };

    for (int initial_attempt = 1; initial_attempt <= kMaxInitialAttempts; ++initial_attempt) {
        captured_retry_after_sec = 0;
        restart_from_zero = false;
        std::atomic<bool> req_cancel{false};
        seg0_owner_gen = 0;
        std::atomic<bool> cancel_watch_stop{false};
        std::thread cancel_watcher([&]() {
            while (!cancel_watch_stop.load(std::memory_order_acquire)) {
                if (pause_requested.load(std::memory_order_acquire) ||
                    cancel_requested.load(std::memory_order_acquire) ||
                    fatal_abort.load(std::memory_order_acquire)) {
                    req_cancel.store(true, std::memory_order_release);
                    if (scheduler) {
                        scheduler->CancelAllActiveSegments();
                        scheduler->NotifyAll();
                    }
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        });
        struct CancelWatchJoin {
            std::atomic<bool>& stop;
            std::thread& th;
            ~CancelWatchJoin() {
                stop.store(true, std::memory_order_release);
                if (th.joinable()) th.join();
            }
        } cancel_watch_guard{cancel_watch_stop, cancel_watcher};

        const uint64_t overlap_bytes = (!single_stream_resuming && is_resume && resume_start >= 64ULL)
            ? std::min<uint64_t>(resume_start, 512ULL)
            : 0ULL;
        uint64_t overlap_remaining = overlap_bytes;
        uint32_t pending_secondary_workers = 0;
        std::vector<uint8_t> overlap_rx_buf;

        // Plain GET on fresh downloads; Range on resume or after a 403 retry.
        std::optional<uint64_t> req_start = single_stream_resuming
            ? std::optional<uint64_t>(single_stream_written)
            : (is_resume ? std::optional<uint64_t>(resume_start - overlap_bytes)
                         : (force_range_zero_on_403 ? std::optional<uint64_t>(0) : std::nullopt));
        std::optional<uint64_t> req_end = (!single_stream_resuming && is_resume) ? resume_end : std::nullopt;

        initial_res = HttpClient::PerformGet(
            task.url,
            req_headers,
            req_start,
            req_end,
            m_cfg.stall_timeout_ms,
            m_cfg.allow_loopback_redirect,
            req_cancel,
            [&](const HttpResponseMeta& meta) -> HeaderAction {
                if (meta.status_code == 429 || meta.status_code == 503) {
                    captured_retry_after_sec = meta.retry_after_sec;
                    return HeaderAction::kAbort;
                }

                if (meta.status_code == 416) {
                    if (meta.is_unsatisfied_range && meta.has_range_total && meta.range_total == 0) {
                        task.total_bytes = 0;
                        task.range_supported = false;
                        return HeaderAction::kStopSuccess;
                    }
                    std::lock_guard<std::mutex> lk(err_mu);
                    fatal_error = Error{"ERR_HTTP_RANGE_NOT_SATISFIABLE", "HTTP 416 Range Not Satisfiable on initial request", false, true};
                    fatal_abort.store(true);
                    return HeaderAction::kAbort;
                }

                if (meta.status_code >= 400) {
                    return HeaderAction::kAbort;
                }

                // Detect HTML error/login pages returned instead of an expected non-HTML binary/media/archive file
                {
                    std::string ct_low = meta.content_type;
                    for (char& ch : ct_low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    if (ct_low.rfind("text/html", 0) == 0 || ct_low.rfind("application/xhtml+xml", 0) == 0) {
                        std::string fn_low = task.file_name;
                        for (char& ch : fn_low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                        auto dot = fn_low.rfind('.');
                        std::string fext = (dot != std::string::npos) ? fn_low.substr(dot) : "";
                        bool expects_html = (fext == ".html" || fext == ".htm" || fext == ".xhtml");
                        if (!expects_html && !fext.empty()) {
                            std::lock_guard<std::mutex> lk(err_mu);
                            fatal_error = Error{
                                "ERR_HTTP_HTML_ERROR_PAGE",
                                "Server returned an HTML page instead of '" + task.file_name + "' (link or session may have expired)",
                                false,
                                true
                            };
                            fatal_abort.store(true);
                            return HeaderAction::kAbort;
                        }
                    }
                }

                if (!meta.final_url.empty() && meta.final_url != task.url) {
                    auto orig_u = HttpClient::ParseUrl(task.url);
                    auto final_u = HttpClient::ParseUrl(meta.final_url);
                    if (orig_u.ok() && final_u.ok()) {
                        if (!final_u.value->host.empty()) {
                            target_host = final_u.value->host;
                            if (auto learned_cap = HostLimits::Global().GetCap(target_host)) {
                                base_max_conns = std::min(base_max_conns, *learned_cap);
                                max_conns = std::min(max_conns, *learned_cap);
                            }
                        }
                        bool cross_origin = (orig_u.value->scheme != final_u.value->scheme ||
                                             orig_u.value->host != final_u.value->host ||
                                             orig_u.value->port != final_u.value->port);
                        if (cross_origin) {
                            const bool same_party = SiteHandlers::SameParty(task.url, meta.final_url);
                            const bool https_downgrade = (orig_u.value->scheme == "https" && final_u.value->scheme != "https");
                            const bool scrub_cookies = (!same_party || https_downgrade);
                            RADIUM_LOG_INFO("HttpEngine", std::string("Cross-origin redirect detected (") + task.url + " -> " + meta.final_url +
                                (scrub_cookies ? "); scrubbing credentials" : "); preserving same-site cookies, scrubbing auth headers"));
                            static const char* kAuthHeaders[] = {
                                "authorization", "proxy-authorization",
                                "Authorization", "Proxy-Authorization"
                            };
                            for (const char* h : kAuthHeaders) {
                                req_headers.erase(h);
                                task.headers.erase(h);
                                task.auth_headers.erase(h);
                            }
                            if (scrub_cookies) {
                                static const char* kCookieHeaders[] = {
                                    "cookie", "cookie2", "Cookie", "Cookie2"
                                };
                                for (const char* h : kCookieHeaders) {
                                    req_headers.erase(h);
                                    task.headers.erase(h);
                                    task.auth_headers.erase(h);
                                }
                            }
                        }
                    }
                    task.url = meta.final_url;
                }

                bool range_supported = (meta.status_code == 206 && meta.is_partial_content);
                uint64_t total_bytes = 0;
                if (range_supported && meta.range_total > 0) {
                    total_bytes = meta.range_total;
                } else if (meta.has_content_length) {
                    total_bytes = meta.content_length;
                }
                if (!range_supported && !meta.accept_ranges_none &&
                    (meta.accept_ranges_bytes || task.range_supported)) {
                    range_supported = true;
                }

                const uint64_t prev_total_bytes = task.total_bytes;
                const std::string prev_etag = task.etag;
                const std::string prev_last_modified = task.last_modified;

                task.range_supported = range_supported;
                task.total_bytes = total_bytes;
                if (!meta.etag.empty()) task.etag = meta.etag;
                if (!meta.last_modified.empty()) task.last_modified = meta.last_modified;

                t_connect_ms.store(std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - engine_start_tp).count(), std::memory_order_relaxed);
                diagnostics::StartupDiagnosticRecorder::Instance().RecordEvent(
                    task.task_id, "Response headers received",
                    "HTTP " + std::to_string(meta.status_code) + " Content-Length=" + std::to_string(total_bytes) +
                    (range_supported ? " (Range supported)" : " (No Range)"));

                if (!task.user_edited_filename && !meta.content_disposition.empty()) {
                    std::string cd_name = PathSanitizer::ExtractFromContentDisposition(meta.content_disposition);
                    if (!cd_name.empty()) {
                        auto is_opaque_hash = [](const std::string& fn) {
                            auto dot = fn.rfind('.');
                            std::string stem = (dot != std::string::npos) ? fn.substr(0, dot) : fn;
                            if (stem.size() < 16) return false;
                            for (unsigned char ch : stem) {
                                if (!std::isxdigit(ch) && ch != '-') return false;
                            }
                            return true;
                        };
                        bool keep_existing = !task.file_name.empty() &&
                                             task.file_name != "download" &&
                                             task.file_name != "download.bin" &&
                                             task.file_name != "video" &&
                                             task.file_name != "video.mp4" &&
                                             task.file_name != "index.html" &&
                                             task.file_name != "file" &&
                                             is_opaque_hash(cd_name) &&
                                             !is_opaque_hash(task.file_name);
                        if (!keep_existing) {
                            task.file_name = cd_name;
                        }
                    }
                }
                if (task.file_name.empty() || (!task.user_edited_filename && (task.file_name == "download" || task.file_name == "index.html" || task.file_name == "file"))) {
                    std::string url_name = PathSanitizer::ExtractFromUrl(task.url);
                    if (!url_name.empty() && url_name != "download") task.file_name = url_name;
                }
                if (task.file_name.empty()) task.file_name = "download.bin";
                task.file_name = PathSanitizer::SanitizeFileName(task.file_name);
                if (!meta.server_digest_hex.empty()) {
                    captured_server_digest_algo = meta.server_digest_algo;
                    captured_server_digest_hex = meta.server_digest_hex;
                }

                if (task.conflict_policy == ConflictPolicy::kPrompt || task.conflict_policy == ConflictPolicy::kFailIfExists) {
                    auto pre_dest = PathSanitizer::ResolveSafeOutputPath(task.save_dir, task.file_name, task.conflict_policy);
                    if (!pre_dest.ok() && pre_dest.error->code == "ERR_FILE_EXISTS") {
                        std::lock_guard<std::mutex> lk(err_mu);
                        fatal_error = Error{"ERR_FILE_EXISTS", "Destination file already exists: " + PathSanitizer::PathToUtf8(std::filesystem::path(task.save_dir) / task.file_name), false, false};
                        fatal_abort.store(true);
                        return HeaderAction::kAbort;
                    }
                }

                if (task.category.empty() || task.category == "General") {
                    std::string fn_cat = InferCategoryFromFilename(task.file_name);
                    if (fn_cat != "General") {
                        task.category = fn_cat;
                    } else if (!meta.content_type.empty()) {
                        std::string mime_cat = InferCategoryFromMime(meta.content_type);
                        if (mime_cat != "General") task.category = mime_cat;
                    }
                }

                uint64_t remaining_to_download = (total_bytes > task.downloaded_bytes) ? (total_bytes - task.downloaded_bytes) : total_bytes;
                auto space_res = PathSanitizer::CheckAvailableDiskSpace(task.save_dir, remaining_to_download);
                if (!space_res.ok()) {
                    std::lock_guard<std::mutex> lk(err_mu);
                    fatal_error = *space_res.error;
                    fatal_abort.store(true);
                    return HeaderAction::kAbort;
                }

                std::error_code ec;
                if (speculative_hooks && speculative_hooks->use_explicit_part_path && !task.part_path.empty()) {
                    part_path = PathSanitizer::Utf8ToPath(task.part_path);
                    std::filesystem::create_directories(part_path.parent_path(), ec);
                } else {
                    std::filesystem::create_directories(task.save_dir, ec);
                    if (!task.part_path.empty() && std::filesystem::exists(task.part_path, ec) &&
                        task.part_path.find(task.task_id) != std::string::npos) {
                        part_path = task.part_path;
                    } else {
                        part_path = std::filesystem::path(task.save_dir) / (task.file_name + "." + task.task_id + ".part");
                        task.part_path = part_path.string();
                    }
                }

                if (is_resume) {
                    bool validator_mismatch = false;
                    std::string mismatch_reason;
                    if (!prev_etag.empty() && !meta.etag.empty() &&
                        meta.etag.rfind("W/", 0) != 0 && prev_etag != meta.etag) {
                        validator_mismatch = true;
                        mismatch_reason = "Remote ETag changed from " + prev_etag + " to " + meta.etag;
                    } else if (!prev_last_modified.empty() && !meta.last_modified.empty() &&
                               prev_last_modified != meta.last_modified) {
                        validator_mismatch = true;
                        mismatch_reason = "Remote Last-Modified changed from " + prev_last_modified + " to " + meta.last_modified;
                    } else if (prev_total_bytes > 0 && total_bytes > 0 && prev_total_bytes != total_bytes) {
                        validator_mismatch = true;
                        mismatch_reason = "Remote file size changed on resume (expected " +
                                          std::to_string(prev_total_bytes) + ", got " + std::to_string(total_bytes) + ")";
                    } else if (meta.status_code == 200) {
                        validator_mismatch = true;
                        mismatch_reason = "Server returned 200 OK instead of 206 Partial Content on resume";
                    }

                    if (validator_mismatch) {
                        RADIUM_LOG_WARN("HttpEngine", "Validator mismatch detected (" + mismatch_reason + "); aborting stale resume stream and restarting from byte 0");
                        task.segments.clear();
                        task.downloaded_bytes = 0;
                        is_resume = false;
                        restart_from_zero = true;
                        if (!part_path.empty()) {
                            std::error_code ec_remove;
                            std::filesystem::remove(part_path, ec_remove);
                        }
                        return HeaderAction::kAbort;
                    }
                }

                if (total_bytes > 4294967295ULL && IsPathOnFat32Volume(part_path)) {
                    std::lock_guard<std::mutex> lk(err_mu);
                    fatal_error = Error{"ERR_DISK_FAT32_LIMIT", "File exceeds FAT32 4 GiB - 1 maximum file size", false, false};
                    fatal_abort.store(true);
                    return HeaderAction::kAbort;
                }

                if (single_stream_resuming) {
                    if (meta.status_code != 206 || meta.range_start != single_stream_written) {
                        single_stream_written = 0;
                        single_stream_resuming = false;
                        speed_meter.Reset(0);
                        if (!part_path.empty()) {
                            std::error_code ec_trunc;
                            std::filesystem::resize_file(part_path, 0, ec_trunc);
                        }
                    }
                }

                uint64_t prealloc_bytes = 0;
                if (total_bytes > 0 && !single_stream_resuming) {
                    if (!is_resume || actual_part_bytes != total_bytes) {
                        prealloc_bytes = total_bytes;
                    }
                }
                auto alloc_t0 = std::chrono::steady_clock::now();
                if (prealloc_bytes > 0) {
                    diagnostics::StartupDiagnosticRecorder::Instance().RecordEvent(
                        task.task_id, "Storage allocation begins", "Allocating " + std::to_string(total_bytes) + " bytes using sparse async writer");
                }
                part_writer = std::make_unique<AsyncPartWriter>(make_writer_config());
                auto open_res = part_writer->Open(part_path, prealloc_bytes);
                if (!open_res.ok()) {
                    part_writer.reset();
                    std::lock_guard<std::mutex> lk(err_mu);
                    fatal_error = Error{"ERR_STORAGE_OPEN", open_res.error ? open_res.error->message : ("Failed to open part file: " + part_path.string()), false, false};
                    fatal_abort.store(true);
                    return HeaderAction::kAbort;
                }
                if (prealloc_bytes > 0) {
                    auto alloc_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - alloc_t0).count();
                    t_disk_alloc_ms.store(alloc_ms, std::memory_order_relaxed);
                    diagnostics::StartupDiagnosticRecorder::Instance().RecordEvent(
                        task.task_id, "Storage allocation completed", "Completed in " + std::to_string(alloc_ms) + " ms");
                    RADIUM_LOG_INFO("HttpEngine", "Task " + task.task_id + ": Storage allocation completed in " + std::to_string(alloc_ms) + " ms");
                }

                task.state = TaskState::kDownloading;

                if (!SegmentPlanner::ShouldFallbackToSingleStream(range_supported, total_bytes, m_cfg.min_split_bytes) &&
                    max_conns > 1) {
                    is_segmented = true;
                    uint32_t initial_conns = SegmentPlanner::ComputeAdaptiveConnectionCount(
                        total_bytes, range_supported, max_conns, 0, m_cfg.min_split_bytes);
                    if (!is_resume) {
                        if (total_bytes <= 512ULL * 1024ULL) initial_conns = 1u;
                        else if (total_bytes <= 2ULL * 1024ULL * 1024ULL) initial_conns = std::min(initial_conns, 2u);
                    }
                    scheduler = std::make_unique<SegmentScheduler>(total_bytes, max_conns, m_cfg.min_split_bytes);
    scheduler->SetTailRaceEnabled(m_cfg.tail_race_enabled && !is_single_use_signed);
                    scheduler->SetPreemptAfterMs(std::max<int64_t>(1000, 4 * t_connect_ms.load(std::memory_order_relaxed)));
                    if (is_resume && !task.segments.empty()) {
                        scheduler->Initialize(task.segments);
                        if (max_conns > 1) {
                            scheduler->SpreadOpenSegments(max_conns);
                        }
                    } else {
                        scheduler->InitializeEquipartition(initial_conns);
                    }
                    speed_meter.Reset(scheduler->TotalDownloadedBytes());
                    {
                        std::lock_guard<std::mutex> plk(progress_mu);
                        last_emit_tp = std::chrono::steady_clock::now();
                    }
                    seg0 = scheduler->AcquireNextOrStealSegment(false);
                    if (seg0) {
                        seg0->active_worker.store(true);
                        seg0->AttachCancelFlag(&req_cancel);
                        seg0_owner_gen = seg0->owner_generation.load(std::memory_order_acquire);
                    }
                    task.status_detail = "Downloading (" + std::to_string(initial_conns) + " connections)";
                    task.segments = scheduler->GetSnapshots();
                    if (on_progress) {
                        EngineProgress ep;
                        ep.task_id = task.task_id;
                        ep.state = TaskState::kDownloading;
                        ep.downloaded_bytes = scheduler->TotalDownloadedBytes();
                        ep.total_bytes = task.total_bytes;
                        ep.speed_bps = 0;
                        ep.range_supported = true;
                        ep.resolved_filename = task.file_name;
                        ep.part_path = task.part_path;
                        ep.etag = task.etag;
                        ep.last_modified = task.last_modified;
                        ep.status_detail = task.status_detail;
                        ep.segments = task.segments;
                        ep.durable_segments = scheduler->GetDurableSnapshots();
                        on_progress(ep);
                    }
                    diagnostics::StartupDiagnosticRecorder::Instance().RecordEvent(
                        task.task_id, "Worker initialization begins", "Spawning " + std::to_string(initial_conns) + " download worker connections");

                    if (!mirror_pool && !task.alternate_urls.empty() && total_bytes >= 1024ULL) {
                        auto mp = std::make_unique<MirrorPool>(task.alternate_urls);
                        mp->VerifyCandidates(task.url, total_bytes, captured_server_digest_hex,
                                             req_headers, m_cfg.net_opts, m_cfg.allow_loopback_redirect,
                                             cancel_requested);
                        if (mp->ActiveMirrorCount() > 0) {
                            mirror_pool = std::move(mp);
                        }
                    }

                    // Defer spawning secondary workers until resume overlap verification succeeds.
                    if (overlap_remaining == 0) {
                        for (uint32_t i = 1; i < initial_conns; ++i) {
                            secondary_workers.emplace_back(worker_fn, i);
                        }
                    } else {
                        pending_secondary_workers = initial_conns;
                    }
                } else {
                    is_segmented = false;
                    speed_meter.Reset(single_stream_written);
                    {
                        std::lock_guard<std::mutex> plk(progress_mu);
                        last_emit_tp = std::chrono::steady_clock::now();
                    }
                    task.status_detail = "Downloading (1 connection)";
                    if (on_progress) {
                        EngineProgress ep;
                        ep.task_id = task.task_id;
                        ep.state = TaskState::kDownloading;
                        ep.downloaded_bytes = single_stream_written;
                        ep.total_bytes = task.total_bytes;
                        ep.speed_bps = 0;
                        ep.range_supported = task.range_supported;
                        ep.resolved_filename = task.file_name;
                        ep.part_path = task.part_path;
                        ep.etag = task.etag;
                        ep.last_modified = task.last_modified;
                        ep.status_detail = task.status_detail;
                        if (task.total_bytes > 0 && task.range_supported) {
                            ep.segments = { Segment{0, 0, single_stream_written, task.total_bytes - 1, false} };
                        }
                        on_progress(ep);
                    }
                }

                return HeaderAction::kContinue;
            },
            [&](const uint8_t* data, size_t len) -> bool {
                if (fatal_abort.load() || pause_requested.load() || cancel_requested.load()) {
                    req_cancel.store(true);
                    return false;
                }
                if (overlap_remaining > 0) {
                    size_t take = static_cast<size_t>(std::min<uint64_t>(len, overlap_remaining));
                    overlap_rx_buf.insert(overlap_rx_buf.end(), data, data + take);
                    overlap_remaining -= take;
                    data += take;
                    len -= take;
                    if (overlap_remaining == 0) {
                        std::vector<uint8_t> disk_buf(overlap_bytes);
                        if (!ReadPartFileSlice(part_path, disk_buf.data(), overlap_bytes, resume_start - overlap_bytes) ||
                            disk_buf != overlap_rx_buf) {
                            RADIUM_LOG_WARN("HttpEngine", "Resume overlap verification failed; restarting from byte 0");
                            task.segments.clear();
                            task.downloaded_bytes = 0;
                            is_resume = false;
                            restart_from_zero = true;
                            req_cancel.store(true);
                            return false;
                        }
                        if (pending_secondary_workers > 1 && is_segmented && scheduler) {
                            for (uint32_t i = 1; i < pending_secondary_workers; ++i) {
                                secondary_workers.emplace_back(worker_fn, i);
                            }
                            pending_secondary_workers = 0;
                        }
                    }
                    if (len == 0) return true;
                }
                if (!first_byte_recorded.exchange(true)) {
                    diagnostics::StartupDiagnosticRecorder::Instance().RecordEvent(
                        task.task_id, "First data bytes received",
                        "Initial transfer received payload (" + std::to_string(len) + " bytes)");
                }
                consume_both_limiters(len, req_cancel);

                if (is_segmented && seg0) {
                    if (!seg0->receiving.exchange(true, std::memory_order_release)) {
                        const uint32_t rx_cnt = active_receiving_workers.fetch_add(1, std::memory_order_relaxed) + 1;
                        if (!target_host.empty()) {
                            HostLimits::Global().RecordWorking(target_host, rx_cnt);
                        }
                    }
                    RuntimeTimedLock write_lk(seg0->write_mu, "segment_write", "worker0_body_write");
                    if (seg0->owner_generation.load(std::memory_order_acquire) != seg0_owner_gen) {
                        seg0->active_worker.store(false);
                        req_cancel.store(true);
                        return false;
                    }
                    uint64_t write_pos = seg0->current_offset.load();
                    uint64_t current_end = seg0->end_offset.load();
                    if (write_pos > current_end) {
                        seg0->completed.store(true);
                        seg0->active_worker.store(false);
                        req_cancel.store(true);
                        return false;
                    }
                    uint64_t max_writable = (current_end >= write_pos) ? (current_end - write_pos + 1) : 0;
                    if (max_writable == 0) {
                        seg0->completed.store(true);
                        seg0->active_worker.store(false);
                        req_cancel.store(true);
                        return false;
                    }
                    size_t to_write = static_cast<size_t>(std::min<uint64_t>(static_cast<uint64_t>(len), max_writable));
                    const uint32_t seg0_id = seg0->segment_id;
                    seg0->TouchDataActivity();
                    seg0->current_offset.fetch_add(to_write);
                    const bool seg0_done = (seg0->current_offset.load() > current_end);
                    if (seg0_done) {
                        seg0->completed.store(true);
                        seg0->active_worker.store(false);
                        req_cancel.store(true);
                    }
                    write_lk.Unlock();

                    if (!part_writer || !part_writer->EnqueueWrite(
                            static_cast<int>(seg0_id), write_pos, data, to_write, &cancel_requested, &pause_requested)) {
                        if (!pause_requested.load() && !cancel_requested.load()) {
                            std::lock_guard<std::mutex> lk(err_mu);
                            auto werr = part_writer ? part_writer->LastError() : Result<void>::Err("ERR_DISK_FULL", "Disk write failed on Worker 0");
                            fatal_error = Error{werr.error ? werr.error->code : "ERR_DISK_FULL",
                                                werr.error ? werr.error->message : "Disk write failed on Worker 0", false, true};
                            fatal_abort.store(true);
                            if (scheduler) scheduler->NotifyAll();
                        }
                        req_cancel.store(true);
                        return false;
                    }
                    bool is_first_w0 = false;
                    if (!first_write_recorded.exchange(true)) {
                        is_first_w0 = true;
                        const auto first_byte_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - engine_start_tp).count();
                        t_first_byte_ms.store(first_byte_ms, std::memory_order_relaxed);
                        RADIUM_LOG_INFO("HttpStartupProfile",
                            "task=" + task.task_id +
                            " t_probe_ms=" + std::to_string(t_probe_ms.load(std::memory_order_relaxed)) +
                            " t_disk_alloc_ms=" + std::to_string(t_disk_alloc_ms.load(std::memory_order_relaxed)) +
                            " t_connect_ms=" + std::to_string(t_connect_ms.load(std::memory_order_relaxed)) +
                            " t_first_byte_ms=" + std::to_string(first_byte_ms));
                        diagnostics::StartupDiagnosticRecorder::Instance().RecordEvent(
                            task.task_id, "First bytes queued to writer",
                            "Worker 0 queued " + std::to_string(to_write) + " bytes at offset " + std::to_string(write_pos) +
                            " (t_first_byte_ms=" + std::to_string(first_byte_ms) + ")");
                    }
                    emit_segmented_progress_if_due(is_first_w0);
                    if (seg0_done) {
                        if (scheduler) scheduler->NotifyAll();
                        return false;
                    }
                } else {
                    bool is_first_single = false;
                    if (!part_writer || !part_writer->EnqueueWrite(
                            0, single_stream_written, data, len, &cancel_requested, &pause_requested)) {
                        if (!pause_requested.load() && !cancel_requested.load()) {
                            std::lock_guard<std::mutex> lk(err_mu);
                            auto werr = part_writer ? part_writer->LastError() : Result<void>::Err("ERR_DISK_FULL", "Disk write failed in single stream");
                            fatal_error = Error{werr.error ? werr.error->code : "ERR_DISK_FULL",
                                                werr.error ? werr.error->message : "Disk write failed in single stream", false, true};
                            fatal_abort.store(true);
                        }
                        req_cancel.store(true);
                        return false;
                    }
                    if (!first_write_recorded.exchange(true)) {
                        is_first_single = true;
                        const auto first_byte_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - engine_start_tp).count();
                        t_first_byte_ms.store(first_byte_ms, std::memory_order_relaxed);
                        RADIUM_LOG_INFO("HttpStartupProfile",
                            "task=" + task.task_id +
                            " t_probe_ms=" + std::to_string(t_probe_ms.load(std::memory_order_relaxed)) +
                            " t_disk_alloc_ms=" + std::to_string(t_disk_alloc_ms.load(std::memory_order_relaxed)) +
                            " t_connect_ms=" + std::to_string(t_connect_ms.load(std::memory_order_relaxed)) +
                            " t_first_byte_ms=" + std::to_string(first_byte_ms));
                        diagnostics::StartupDiagnosticRecorder::Instance().RecordEvent(
                            task.task_id, "First bytes queued to writer",
                            "Single stream queued " + std::to_string(len) + " bytes at offset " + std::to_string(single_stream_written) +
                            " (t_first_byte_ms=" + std::to_string(first_byte_ms) + ")");
                    }
                    single_stream_written += len;
                    task.downloaded_bytes = single_stream_written;

                    auto now = std::chrono::steady_clock::now();
                    auto diff_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_emit_tp).count();
                    if ((is_first_single || diff_ms >= 250) && on_progress) {
                        single_stream_speed = speed_meter.Update(single_stream_written, now);
                        last_emit_tp = now;

                        EngineProgress ep;
                        ep.task_id = task.task_id;
                        ep.state = TaskState::kDownloading;
                        ep.downloaded_bytes = single_stream_written;
                        ep.total_bytes = task.total_bytes;
                        ep.speed_bps = single_stream_speed;
                        ep.range_supported = task.range_supported;
                        ep.resolved_filename = task.file_name;
                        ep.part_path = task.part_path;
                        ep.etag = task.etag;
                        ep.last_modified = task.last_modified;
                        if (task.total_bytes > 0 && task.range_supported) {
                            ep.segments = { Segment{0, 0, single_stream_written, task.total_bytes - 1, false} };
                        }
                        on_progress(ep);
                    }
                }
                return true;
            },
            m_cfg.net_opts);

        if (restart_from_zero && initial_attempt < kMaxInitialAttempts) {
            stop_attempt_workers();
            if (part_writer) {
                part_writer->Discard();
                part_writer.reset();
            }
            req_headers.erase("If-Range");
            is_resume = false;
            single_stream_resuming = false;
            single_stream_written = 0;
            speed_meter.Reset(0);
            if (!part_path.empty()) {
                std::error_code ec_rm;
                std::filesystem::remove(part_path, ec_rm);
            }
            continue;
        }

        // Some video CDNs (e.g. BunnyCDN/KVS) return HTTP 403 to plain GET without Range,
        // while serving 206 Partial Content to browser-style Range: bytes=0- requests.
        if (!initial_res.ok() && initial_res.error &&
            initial_res.error->code == "ERR_HTTP_403_EXPIRED_OR_AUTH" &&
            !req_start.has_value() && !force_range_zero_on_403 &&
            !cancel_requested.load() && !pause_requested.load()) {
            force_range_zero_on_403 = true;
            RADIUM_LOG_WARN("HttpEngine", "Task " + task.task_id +
                ": Initial plain GET returned HTTP 403; retrying once with Range: bytes=0-");
            continue;
        }

        if (captured_retry_after_sec > 0 ||
            (!initial_res.ok() && initial_res.error &&
             (initial_res.error->code == "ERR_HTTP_429_RATE_LIMITED" || initial_res.error->code == "ERR_HTTP_5XX_TRANSIENT"))) {
            stop_attempt_workers();
            if (part_writer) {
                part_writer->Discard();
                part_writer.reset();
            }
            if (captured_retry_after_sec > 30) {
                RADIUM_LOG_WARN("HttpEngine", "Task " + task.task_id + ": Initial request received HTTP " +
                    (initial_res.error ? initial_res.error->code : "429") + " with Retry-After: " + std::to_string(captured_retry_after_sec) + "s > 30s");
                task.state = TaskState::kPaused;
                task.pause_reason = PauseReason::kError;
                task.error_code = (initial_res.error ? initial_res.error->code : "ERR_HTTP_429_RATE_LIMITED");
                task.error_message = "Server requested wait of " + std::to_string(captured_retry_after_sec) + "s";
                task.status_detail = task.error_message;
                return Result<std::filesystem::path>::Err(task.error_code, task.error_message, true, true);
            }
            int wait_sec = (captured_retry_after_sec > 0) ? captured_retry_after_sec : (initial_attempt * 2);
            RADIUM_LOG_WARN("HttpEngine", "Task " + task.task_id + ": Initial request rate limited; waiting " + std::to_string(wait_sec) + "s before retry...");
            for (int slept = 0; slept < wait_sec * 1000; slept += 50) {
                if (pause_requested.load() || cancel_requested.load()) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(std::min(50, wait_sec * 1000 - slept)));
            }
            if (pause_requested.load() || cancel_requested.load()) break;
            continue;
        }

        // Single-stream automatic retry & resume on transient connection resets / timeouts / premature EOF
        bool non_retryable_initial_err = (!initial_res.ok() && initial_res.error && !initial_res.error->retryable);
        bool single_stream_incomplete = (!is_segmented && !non_retryable_initial_err && task.total_bytes > 0 && single_stream_written < task.total_bytes);
        bool retryable_net_err = (!initial_res.ok() && initial_res.error && initial_res.error->retryable);
        if (!is_segmented && !fatal_abort.load() && !pause_requested.load() && !cancel_requested.load() &&
            initial_attempt < kMaxInitialAttempts && (single_stream_incomplete || retryable_net_err)) {
            if (part_writer) {
                if (single_stream_written > 0 && task.range_supported) {
                    (void)part_writer->Close(false, 0);
                } else {
                    part_writer->Discard();
                }
                part_writer.reset();
            }
            if (single_stream_written > 0 && task.range_supported) {
                single_stream_resuming = true;
                if (!task.etag.empty() && task.etag.rfind("W/", 0) != 0) {
                    req_headers["If-Range"] = task.etag;
                } else if (!task.last_modified.empty()) {
                    req_headers["If-Range"] = task.last_modified;
                }
            } else {
                single_stream_written = 0;
                single_stream_resuming = false;
                speed_meter.Reset(0);
                // Some CDNs (e.g. Cloudflare-fronted video hosts like pornenix.com) stall plain GETs
                // with 0 bytes while serving Range: bytes=0- immediately.
                if (retryable_net_err && !req_start.has_value() && !force_range_zero_on_403) {
                    force_range_zero_on_403 = true;
                    RADIUM_LOG_WARN("HttpEngine", "Task " + task.task_id +
                        ": Initial plain GET failed at 0 bytes; retrying with Range: bytes=0-");
                }
            }
            int backoff_ms = std::min(8000, 500 * (1 << (initial_attempt - 1)));
            RADIUM_LOG_WARN("HttpEngine", "Task " + task.task_id + ": Single-stream interrupted at " +
                std::to_string(single_stream_written) + "/" + std::to_string(task.total_bytes) +
                " bytes; retrying in " + std::to_string(backoff_ms) + " ms (attempt " +
                std::to_string(initial_attempt + 1) + "/" + std::to_string(kMaxInitialAttempts) + ")");
            for (int slept = 0; slept < backoff_ms; slept += 50) {
                if (pause_requested.load() || cancel_requested.load()) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(std::min(50, backoff_ms - slept)));
            }
            if (pause_requested.load() || cancel_requested.load()) break;
            continue;
        }
        break;
    }

    if (is_segmented && scheduler) {
        if (seg0) {
            if (seg0->receiving.exchange(false, std::memory_order_acq_rel)) {
                active_receiving_workers.fetch_sub(1, std::memory_order_relaxed);
            }
            if (seg0->owner_generation.load(std::memory_order_acquire) == seg0_owner_gen) {
                if (seg0->current_offset.load() > seg0->end_offset.load()) {
                    seg0->completed.store(true);
                }
                seg0->active_worker.store(false);
            }
            scheduler->NotifyAll();
        }
        // Worker 0 transitions into the stealing pool if any segments remain
        if (!scheduler->AllCompleted() && !fatal_abort.load() && !pause_requested.load() && !cancel_requested.load()) {
            secondary_workers.emplace_back(worker_fn, 0);
        }
        uint64_t current_speed = speed_meter.Current();
        uint32_t spawned = static_cast<uint32_t>(secondary_workers.size() + 1);

        while (!scheduler->AllCompleted() && !fatal_abort.load() && !pause_requested.load() && !cancel_requested.load()) {
            scheduler->WaitForCompletionOrTick(200, [&]() {
                return fatal_abort.load() || pause_requested.load() || cancel_requested.load();
            });
            auto now = std::chrono::steady_clock::now();
            const int live_prio = task_priority ? task_priority->load(std::memory_order_relaxed) : initial_prio;
            const uint32_t prio_max_conns = (live_prio == static_cast<int>(TaskPriority::kLow))
                ? std::max<uint32_t>(1u, base_max_conns / 2)
                : base_max_conns;
            if (live_prio != static_cast<int>(TaskPriority::kLow) && scheduler->GetMaxConnections() < prio_max_conns) {
                scheduler->TryRampUpConnections(prio_max_conns);
            }
            uint32_t dynamic_max = std::min(prio_max_conns, scheduler->GetMaxConnections());
            if (running_workers.load() < dynamic_max && spawned < 256 &&
                (scheduler->HasIncompleteUnassignedSegment() || (!disable_splitting.load() && scheduler->CanSplitAnySegment()))) {
                secondary_workers.emplace_back(worker_fn, spawned++);
            }

            std::unique_lock<std::mutex> plk(progress_mu);
            auto diff_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_emit_tp).count();
            if (diff_ms >= 250) {
                uint64_t dl = scheduler->TotalDownloadedBytes();
                task.downloaded_bytes = dl;
                task.segments = scheduler->GetSnapshots();
                task.status_detail = "Downloading (" + std::to_string(scheduler->ActiveWorkerCount()) + " active connections)";
                current_speed = speed_meter.Update(dl, now);
                last_emit_tp = now;
                plk.unlock();

                if (on_progress) {
                    EngineProgress ep;
                    ep.task_id = task.task_id;
                    ep.state = TaskState::kDownloading;
                    ep.downloaded_bytes = dl;
                    ep.total_bytes = task.total_bytes;
                    ep.speed_bps = current_speed;
                    ep.range_supported = true;
                    ep.resolved_filename = task.file_name;
                    ep.part_path = task.part_path;
                    ep.etag = task.etag;
                    ep.last_modified = task.last_modified;
                    ep.status_detail = task.status_detail;
                    ep.segments = task.segments;
                    ep.durable_segments = scheduler->GetDurableSnapshots();
                    on_progress(ep);
                }
            }
        }

        for (auto& t : secondary_workers) {
            if (t.joinable()) t.join();
        }

        if (part_writer) {
            if (cancel_requested.load()) {
                part_writer->Discard();
            } else {
                const bool complete_ok = !fatal_abort.load() && !pause_requested.load() && scheduler->AllCompleted();
                auto close_res = part_writer->Close(complete_ok, complete_ok ? task.total_bytes : 0);
                if (!close_res.ok() && !fatal_abort.load() && !pause_requested.load()) {
                    std::lock_guard<std::mutex> lk(err_mu);
                    fatal_error = Error{close_res.error ? close_res.error->code : "ERR_IO_SYNC_FAILED",
                                        close_res.error ? close_res.error->message : "Failed to flush/close part file",
                                        false, true};
                    fatal_abort.store(true);
                }
                if (!complete_ok) {
                    scheduler->RewindToWrittenOffsets();
                }
            }
            part_writer.reset();
        }
        task.downloaded_bytes = scheduler->TotalWrittenBytes();
        task.segments = scheduler->GetDurableSnapshots();
    } else {
        if (part_writer) {
            if (cancel_requested.load()) {
                part_writer->Discard();
            } else {
                const bool complete_ok = !fatal_abort.load() && !pause_requested.load() && initial_res.ok() &&
                    (task.total_bytes == 0 || single_stream_written >= task.total_bytes);
                auto close_res = part_writer->Close(complete_ok, complete_ok ? single_stream_written : 0);
                if (!close_res.ok() && !fatal_abort.load() && !pause_requested.load()) {
                    std::lock_guard<std::mutex> lk(err_mu);
                    fatal_error = Error{close_res.error ? close_res.error->code : "ERR_IO_SYNC_FAILED",
                                        close_res.error ? close_res.error->message : "Failed to flush/close part file",
                                        false, true};
                    fatal_abort.store(true);
                }
            }
            part_writer.reset();
        }
        if (pause_requested.load()) {
            if (single_stream_written > 0 && task.total_bytes > 0 && task.range_supported) {
                task.segments = { Segment{0, 0, single_stream_written, task.total_bytes - 1, false} };
                task.downloaded_bytes = single_stream_written;
            } else if (!is_resume && single_stream_written > 0) {
                task.downloaded_bytes = single_stream_written;
            }
            // If paused while connecting/probing on resume (single_stream_written == 0),
            // preserve existing task.total_bytes, task.downloaded_bytes, and task.segments.
        } else if (!fatal_abort.load() && !initial_res.ok() && initial_res.error && (!initial_res.error->retryable || single_stream_written == 0) && !cancel_requested.load()) {
            task.state = initial_res.error->user_action_resumable ? TaskState::kPaused : TaskState::kFailed;
            task.error_code = initial_res.error->code;
            task.error_message = initial_res.error->message;
            task.status_detail = task.error_message;
            return Result<std::filesystem::path>::Err(
                initial_res.error->code, initial_res.error->message,
                initial_res.error->retryable, initial_res.error->user_action_resumable);
        } else if (task.total_bytes > 0 && single_stream_written < task.total_bytes && !cancel_requested.load()) {
            task.state = TaskState::kFailed;
            task.error_code = "ERR_CONNECTION_CLOSED_PREMATURELY";
            task.error_message = "Single-stream transfer closed before receiving advertised content length";
            task.status_detail = task.error_message;
            return Result<std::filesystem::path>::Err(task.error_code, task.error_message);
        } else if (!cancel_requested.load()) {
            task.total_bytes = single_stream_written;
            task.downloaded_bytes = single_stream_written;
        }
    }

    auto save_radpart_manifest = [&]() {
        if (part_path.empty() || task.total_bytes == 0 || task.downloaded_bytes == 0 ||
            task.url.empty() || (task.url.rfind("http://", 0) != 0 && task.url.rfind("https://", 0) != 0)) {
            return;
        }
        handoff::PortablePartManifest m;
        // Strip signed/token query parameters before writing a shareable sidecar file.
        m.url = handoff::RedactSensitiveQueryParams(task.url);
        m.file_name = task.file_name;
        m.total_bytes = task.total_bytes;
        m.etag = task.etag;
        m.sha256_hex = task.expected_sha256;
        // Always source completed ranges from durable written offsets (never speculative current_offset).
        const std::vector<Segment> durable = (is_segmented && scheduler)
                                                 ? scheduler->GetDurableSnapshots()
                                                 : task.segments;
        for (const auto& s : durable) {
            if (s.current_offset > s.start_offset) {
                m.completed_ranges.push_back(handoff::ByteRange{s.start_offset, s.current_offset - 1});
            }
        }
        if (m.completed_ranges.empty()) return;
        std::filesystem::path sidecar = part_path;
        sidecar += ".radpart.json";
        handoff::SaveManifestAtomic(sidecar, m);
    };
    auto remove_radpart_manifest = [&]() {
        if (part_path.empty()) return;
        std::filesystem::path sidecar = part_path;
        sidecar += ".radpart.json";
        std::error_code ec_rm;
        std::filesystem::remove(sidecar, ec_rm);
    };

    if (cancel_requested.load()) {
        std::error_code ec;
        std::filesystem::remove(part_path, ec);
        remove_radpart_manifest();
        task.state = TaskState::kCanceled;
        task.status_detail = "Canceled";
        return Result<std::filesystem::path>::Err("ERR_CANCELED", "Task canceled by user");
    }
    if (pause_requested.load()) {
        save_radpart_manifest();
        task.state = TaskState::kPaused;
        task.status_detail = "Paused";
        return Result<std::filesystem::path>::Err("ERR_PAUSED", "Task paused by user");
    }
    if (fatal_abort.load() || (is_segmented && scheduler && !scheduler->AllCompleted())) {
        save_radpart_manifest();
        std::lock_guard<std::mutex> lk(err_mu);
        Error err = fatal_error.value_or(Error{"ERR_NET_INCOMPLETE", "Segments did not complete", true, true});
        task.state = err.user_action_resumable ? TaskState::kPaused : TaskState::kFailed;
        task.error_code = err.code;
        task.error_message = err.message;
        task.status_detail = task.error_message;
        return Result<std::filesystem::path>::Err(err.code, err.message, err.retryable, err.user_action_resumable);
    }
    if (!initial_res.ok() && fatal_error.has_value()) {
        save_radpart_manifest();
        task.state = fatal_error->user_action_resumable ? TaskState::kPaused : TaskState::kFailed;
        task.error_code = fatal_error->code;
        task.error_message = fatal_error->message;
        task.status_detail = task.error_message;
        return Result<std::filesystem::path>::Err(fatal_error->code, fatal_error->message, fatal_error->retryable, fatal_error->user_action_resumable);
    }

    if (speculative_hooks && speculative_hooks->wait_for_acceptance) {
        if (!speculative_hooks->wait_for_acceptance(cancel_requested, task)) {
            std::error_code ec;
            std::filesystem::remove(part_path, ec);
            remove_radpart_manifest();
            task.state = TaskState::kCanceled;
            task.status_detail = "Canceled";
            return Result<std::filesystem::path>::Err("ERR_CANCELED", "Task canceled by user");
        }
        if (pause_requested.load()) {
            save_radpart_manifest();
            task.state = TaskState::kPaused;
            task.status_detail = "Paused";
            return Result<std::filesystem::path>::Err("ERR_PAUSED", "Task paused by user");
        }
    }
    if (speculative_hooks && speculative_hooks->sync_before_commit) {
        speculative_hooks->sync_before_commit(task);
    }

    // -------------------------------------------------------------------------
    // Phase 3: File Verification & Atomic Rename (FR-007, FR-026)
    // -------------------------------------------------------------------------
    EmitHttpPhaseTrace("finalization_start", engine_start_tp);
    task.state = TaskState::kVerifying;
    task.status_detail = "Verifying file integrity...";
    if (!task.expected_sha256.empty()) {
        auto sha_res = CryptoUtils::ComputeFileSha256Hex(part_path);
        if (!sha_res.ok()) {
            task.state = TaskState::kFailed;
            task.error_code = sha_res.error->code;
            task.error_message = sha_res.error->message;
            task.status_detail = task.error_message;
            return Result<std::filesystem::path>::Err(sha_res.error->code, sha_res.error->message);
        }
        std::string actual_sha = *sha_res.value;
        std::string expected_lower = task.expected_sha256;
        for (char& c : expected_lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (actual_sha != expected_lower) {
            task.state = TaskState::kFailed;
            task.error_code = "ERR_STORAGE_PART_CORRUPTED";
            task.error_message = "SHA-256 mismatch: expected " + expected_lower + ", got " + actual_sha;
            task.status_detail = task.error_message;
            return Result<std::filesystem::path>::Err("ERR_STORAGE_PART_CORRUPTED", task.error_message, false, true);
        }
    }
    if (!task.expected_md5.empty()) {
        auto md5_res = CryptoUtils::ComputeFileMd5Hex(part_path);
        if (!md5_res.ok()) {
            task.state = TaskState::kFailed;
            task.error_code = md5_res.error->code;
            task.error_message = md5_res.error->message;
            task.status_detail = task.error_message;
            return Result<std::filesystem::path>::Err(md5_res.error->code, md5_res.error->message);
        }
        std::string actual_md5 = *md5_res.value;
        std::string expected_md5_lower = task.expected_md5;
        for (char& c : expected_md5_lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (actual_md5 != expected_md5_lower) {
            task.state = TaskState::kFailed;
            task.error_code = "ERR_STORAGE_PART_CORRUPTED";
            task.error_message = "MD5 mismatch: expected " + expected_md5_lower + ", got " + actual_md5;
            task.status_detail = task.error_message;
            return Result<std::filesystem::path>::Err("ERR_STORAGE_PART_CORRUPTED", task.error_message, false, true);
        }
    }
    if (!captured_server_digest_hex.empty()) {
        Result<std::string> srv_hash_res = Result<std::string>::Err("ERR_UNSUPPORTED", "Unsupported digest algorithm");
        if (captured_server_digest_algo == "sha-512") {
            srv_hash_res = CryptoUtils::ComputeFileSha512Hex(part_path);
        } else if (captured_server_digest_algo == "sha-256") {
            srv_hash_res = CryptoUtils::ComputeFileSha256Hex(part_path);
        } else if (captured_server_digest_algo == "sha-1") {
            srv_hash_res = CryptoUtils::ComputeFileSha1Hex(part_path);
        } else if (captured_server_digest_algo == "md5") {
            srv_hash_res = CryptoUtils::ComputeFileMd5Hex(part_path);
        } else if (captured_server_digest_algo == "crc32" || captured_server_digest_algo == "crc32c") {
            srv_hash_res = CryptoUtils::ComputeFileCrc32Hex(part_path);
        }
        if (srv_hash_res.ok() && *srv_hash_res.value != captured_server_digest_hex) {
            task.state = TaskState::kFailed;
            task.error_code = "ERR_HTTP_DIGEST_MISMATCH";
            task.error_message = "Server " + captured_server_digest_algo + " digest mismatch: expected " +
                                 captured_server_digest_hex + ", got " + *srv_hash_res.value;
            task.status_detail = task.error_message;
            return Result<std::filesystem::path>::Err("ERR_HTTP_DIGEST_MISMATCH", task.error_message, false, true);
        }
    }

    // Media payload sanity gate: never commit an HTML error page, JSON error,
    // HLS/DASH manifest, invalid container, or tiny (<100KB) decoy clip as a completed video.
    {
        std::string lower_name = task.file_name;
        for (char& c : lower_name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        auto ends_with = [&](std::string_view suffix) {
            return lower_name.size() >= suffix.size() &&
                   lower_name.compare(lower_name.size() - suffix.size(), suffix.size(), suffix) == 0;
        };
        const bool is_mp4_ext = ends_with(".mp4") || ends_with(".m4v") || ends_with(".mov");
        const bool is_ebml_ext = ends_with(".mkv") || ends_with(".webm");
        const bool is_flv_ext = ends_with(".flv");
        const bool is_avi_ext = ends_with(".avi");
        const bool is_video_ext = is_mp4_ext || is_ebml_ext || is_flv_ext || is_avi_ext;

        if (is_video_ext && task.category == "Video") {
            std::error_code sz_ec;
            uint64_t part_sz = std::filesystem::file_size(part_path, sz_ec);
            if (!sz_ec) {
                std::ifstream ifs(part_path, std::ios::binary);
                uint8_t hdr[128]{};
                size_t got = 0;
                if (ifs) {
                    ifs.read(reinterpret_cast<char*>(hdr), sizeof(hdr));
                    got = static_cast<size_t>(ifs.gcount());
                }
                std::string head(reinterpret_cast<const char*>(hdr), got);
                size_t first_non_ws = head.find_first_not_of(" \t\r\n");
                std::string trimmed_low = (first_non_ws == std::string::npos) ? "" : head.substr(first_non_ws);
                for (char& c : trimmed_low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

                auto fail_media = [&](const char* code, const std::string& msg) {
                    task.state = TaskState::kFailed;
                    task.error_code = code;
                    task.error_message = msg;
                    task.status_detail = msg;
                    task.downloaded_bytes = part_sz;
                    return Result<std::filesystem::path>::Err(code, msg, false, true);
                };

                if (trimmed_low.rfind("#extm3u", 0) == 0) {
                    return fail_media("ERR_STREAM_MANIFEST_NOT_VIDEO",
                        "Server returned an HLS playlist (#EXTM3U, " + std::to_string(part_sz) +
                        " bytes) instead of a video file. Retry as HLS stream.");
                }
                if (trimmed_low.rfind("<mpd", 0) == 0 ||
                    (trimmed_low.rfind("<?xml", 0) == 0 && trimmed_low.find("<mpd") != std::string::npos)) {
                    return fail_media("ERR_STREAM_MANIFEST_NOT_VIDEO",
                        "Server returned a DASH manifest (<MPD>, " + std::to_string(part_sz) +
                        " bytes) instead of a video file. Retry as DASH stream.");
                }
                if (trimmed_low.rfind("<!doctype html", 0) == 0 || trimmed_low.rfind("<html", 0) == 0 ||
                    trimmed_low.rfind("<head", 0) == 0 || trimmed_low.rfind("<body", 0) == 0) {
                    return fail_media("ERR_HTTP_HTML_NOT_MEDIA",
                        "Server returned an HTML page (" + std::to_string(part_sz) +
                        " bytes) instead of video data (possible block/login/expired link).");
                }
                if (!trimmed_low.empty() && (trimmed_low[0] == '{' || trimmed_low[0] == '[')) {
                    return fail_media("ERR_HTTP_JSON_NOT_MEDIA",
                        "Server returned a JSON payload (" + std::to_string(part_sz) +
                        " bytes) instead of video data.");
                }

                bool valid_magic = true;
                if (is_mp4_ext) {
                    valid_magic = (got >= 8 &&
                        (std::memcmp(hdr + 4, "ftyp", 4) == 0 ||
                         std::memcmp(hdr + 4, "moov", 4) == 0 ||
                         std::memcmp(hdr + 4, "free", 4) == 0 ||
                         std::memcmp(hdr + 4, "mdat", 4) == 0 ||
                         std::memcmp(hdr + 4, "styp", 4) == 0));
                } else if (is_ebml_ext) {
                    valid_magic = (got >= 4 && hdr[0] == 0x1A && hdr[1] == 0x45 && hdr[2] == 0xDF && hdr[3] == 0xA3);
                } else if (is_flv_ext) {
                    valid_magic = (got >= 3 && hdr[0] == 'F' && hdr[1] == 'L' && hdr[2] == 'V');
                } else if (is_avi_ext) {
                    valid_magic = (got >= 12 && std::memcmp(hdr, "RIFF", 4) == 0 && std::memcmp(hdr + 8, "AVI ", 4) == 0);
                }
                if (!valid_magic) {
                    return fail_media("ERR_STREAM_CONTAINER_INVALID",
                        "Output container validation failed for " + task.file_name +
                        ": invalid magic bytes (" + std::to_string(part_sz) + " bytes received).");
                }
                const bool is_loopback_src =
                    (task.url.find("://127.0.0.1") != std::string::npos ||
                     task.url.find("://localhost") != std::string::npos ||
                     task.url.find("://[::1]") != std::string::npos);
                if (!is_loopback_src && part_sz < 102400ULL) {
                    return fail_media("ERR_STREAM_TOO_SMALL",
                        "Downloaded video file is suspiciously small (" + std::to_string(part_sz) +
                        " bytes < 100 KB; likely an ad clip, preview, or error response).");
                }
            }
        }
    }

    auto commit_res = PathSanitizer::CommitPartFile(part_path, task.save_dir, task.file_name, task.conflict_policy, task.total_bytes);
    if (!commit_res.ok()) {
        task.state = TaskState::kFailed;
        task.error_code = commit_res.error->code;
        task.error_message = commit_res.error->message;
        task.status_detail = task.error_message;
        return commit_res;
    }

    std::filesystem::path final_path = *commit_res.value;
    remove_radpart_manifest();
    ApplyLastModifiedTimestamp(final_path, task.last_modified);
    task.file_name = PathSanitizer::PathToUtf8(final_path.filename());
    task.part_path.clear();
    task.state = TaskState::kCompleted;
    task.status_detail = "Completed";
    task.completed_at_ms = NowEpochMs();
    task.auth_headers.clear();
    EmitHttpPhaseTrace("finalization_end", engine_start_tp);
    return Result<std::filesystem::path>::Ok(final_path);
}

Result<size_t> HttpDownloadEngine::RepairDamagedZipRanges(
    const std::string& url,
    const std::filesystem::path& target_path,
    uint64_t total_bytes,
    const std::vector<std::pair<uint64_t, uint64_t>>& damaged_ranges) {
    std::vector<ByteRange> bad;
    bad.reserve(damaged_ranges.size());
    for (const auto& [s, e] : damaged_ranges) {
        bad.push_back(ByteRange{s, e});
    }
    auto repair_segs_opt = BuildRepairSegments(total_bytes, bad);
    if (!repair_segs_opt.has_value() || repair_segs_opt->empty()) {
        return Result<size_t>::Ok(0);
    }

    std::fstream file(target_path, std::ios::binary | std::ios::in | std::ios::out);
    if (!file.is_open()) {
        return Result<size_t>::Err("ERR_FILE_OPEN", "Failed to open target file for partial repair");
    }

    std::atomic<bool> cancel_flag{false};
    size_t repaired = 0;
    for (const auto& rseg : *repair_segs_opt) {
        // BuildRepairSegments marks intact regions with cursor == end; only fetch damaged ranges.
        if (rseg.cursor >= rseg.end || rseg.end == 0) {
            continue;
        }
        const uint64_t fetch_start = rseg.start;
        const uint64_t fetch_end_inclusive = rseg.end - 1;
        const uint64_t expected_len = (fetch_end_inclusive - fetch_start) + 1;
        std::vector<uint8_t> buf;
        buf.reserve(static_cast<size_t>(std::min<uint64_t>(expected_len, 4ULL * 1024ULL * 1024ULL)));
        auto res = HttpClient::PerformGet(
            url, {}, fetch_start, fetch_end_inclusive, 15000, m_cfg.allow_loopback_redirect,
            cancel_flag,
            [](const HttpResponseMeta& meta) { return meta.status_code == 206; },
            [&](const uint8_t* data, size_t len) {
                buf.insert(buf.end(), data, data + len);
                return buf.size() <= expected_len;
            },
            m_cfg.net_opts);
        if (!res.ok() || buf.size() != expected_len) {
            return Result<size_t>::Err(
                "ERR_PARTIAL_REPAIR_FAILED",
                "Failed to re-fetch damaged byte range [" + std::to_string(fetch_start) + "-" +
                    std::to_string(fetch_end_inclusive) + "]");
        }
        file.seekp(static_cast<std::streamoff>(fetch_start), std::ios::beg);
        file.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        if (!file.good()) {
            return Result<size_t>::Err("ERR_PARTIAL_REPAIR_IO", "Failed to write repaired byte range to disk");
        }
        ++repaired;
    }
    file.flush();
    return Result<size_t>::Ok(repaired);
}

Result<size_t> HttpDownloadEngine::VerifyAndAutoRepairByBlockHashes(
    const std::string& url,
    const std::filesystem::path& target_path,
    uint64_t total_bytes,
    const std::vector<std::string>& expected_block_sha256s,
    uint64_t block_size,
    std::atomic<bool>& cancel_flag,
    uint64_t& bytes_repaired_out) {
    bytes_repaired_out = 0;
    if (expected_block_sha256s.empty() || block_size == 0 || total_bytes == 0) {
        return Result<size_t>::Err("ERR_REPAIR_INVALID", "Missing block hashes, block size, or total file size.");
    }
    std::ifstream ifs(target_path, std::ios::binary);
    if (!ifs.is_open()) {
        return Result<size_t>::Err("ERR_FILE_OPEN", "Failed to open target file for integrity scan.");
    }

    std::vector<std::pair<uint64_t, uint64_t>> damaged_ranges;
    std::vector<size_t> damaged_indices;
    std::vector<uint8_t> buf;
    for (size_t i = 0; i < expected_block_sha256s.size(); ++i) {
        if (cancel_flag.load(std::memory_order_acquire)) {
            return Result<size_t>::Err("ERR_CANCELED", "Verify and repair canceled.");
        }
        const uint64_t start = static_cast<uint64_t>(i) * block_size;
        if (start >= total_bytes) break;
        const uint64_t end = std::min<uint64_t>(start + block_size, total_bytes);
        const size_t len = static_cast<size_t>(end - start);
        buf.resize(len);
        ifs.clear();
        ifs.seekg(static_cast<std::streamoff>(start), std::ios::beg);
        ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(len));
        const bool read_ok = (static_cast<size_t>(ifs.gcount()) == len);
        const std::string actual = read_ok
            ? CryptoUtils::ComputeBufferSha256Hex(std::string_view(reinterpret_cast<const char*>(buf.data()), buf.size()))
            : "";
        if (!read_ok || actual != expected_block_sha256s[i]) {
            damaged_ranges.push_back({start, end});
            damaged_indices.push_back(i);
            bytes_repaired_out += (end - start);
        }
    }
    ifs.close();

    if (damaged_ranges.empty()) {
        return Result<size_t>::Ok(0);
    }
    if (cancel_flag.load(std::memory_order_acquire)) {
        bytes_repaired_out = 0;
        return Result<size_t>::Err("ERR_CANCELED", "Verify and repair canceled before range fetch.");
    }

    auto rep = RepairDamagedZipRanges(url, target_path, total_bytes, damaged_ranges);
    if (!rep.ok()) {
        bytes_repaired_out = 0;
        return rep;
    }

    // Re-verify every repaired block hash on disk before declaring success.
    std::ifstream vifs(target_path, std::ios::binary);
    if (!vifs.is_open()) {
        bytes_repaired_out = 0;
        return Result<size_t>::Err("ERR_FILE_OPEN", "Failed to re-open target file for post-repair verification.");
    }
    for (size_t idx : damaged_indices) {
        const uint64_t start = static_cast<uint64_t>(idx) * block_size;
        const uint64_t end = std::min<uint64_t>(start + block_size, total_bytes);
        const size_t len = static_cast<size_t>(end - start);
        buf.resize(len);
        vifs.clear();
        vifs.seekg(static_cast<std::streamoff>(start), std::ios::beg);
        vifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(len));
        if (static_cast<size_t>(vifs.gcount()) != len ||
            CryptoUtils::ComputeBufferSha256Hex(std::string_view(reinterpret_cast<const char*>(buf.data()), buf.size())) != expected_block_sha256s[idx]) {
            bytes_repaired_out = 0;
            return Result<size_t>::Err("ERR_REPAIR_VERIFY_FAILED",
                "Post-repair hash verification failed at block " + std::to_string(idx));
        }
    }
    return Result<size_t>::Ok(damaged_indices.size());
}

Result<application::DownloadMetadata> HttpDownloadEngineAdapter::Inspect(
    const application::DownloadRequest& request) {
    if (m_cfg.single_use_url_auto_detect && IsLikelySingleUseSignedUrl(request.url)) {
        application::DownloadMetadata meta;
        meta.file_name = PathSanitizer::SanitizeFileName("");
        meta.total_bytes = 0;
        meta.range_supported = false;
        return Result<application::DownloadMetadata>::Ok(std::move(meta));
    }
    auto probe = HttpClient::ProbeResource(
        request.url, request.headers, request.auth_headers,
        m_cfg.net_opts, m_cfg.allow_loopback_redirect);
    if (!probe.ok()) {
        return Result<application::DownloadMetadata>::Err(
            probe.error ? probe.error->code : "ERR_PROBE_FAILED",
            probe.error ? probe.error->message : "Resource probe failed");
    }
    application::DownloadMetadata meta;
    std::string cd_name = PathSanitizer::ExtractFromContentDisposition(probe.value->content_disposition);
    meta.file_name = cd_name.empty() ? PathSanitizer::SanitizeFileName("") : std::move(cd_name);
    meta.total_bytes = probe.value->content_length;
    meta.range_supported = probe.value->accept_ranges_bytes;
    meta.etag = probe.value->etag;
    meta.last_modified = probe.value->last_modified;
    meta.content_type = probe.value->content_type;
    return Result<application::DownloadMetadata>::Ok(std::move(meta));
}

} // namespace radium::brisk
