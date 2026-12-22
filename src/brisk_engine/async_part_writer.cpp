// SPDX-License-Identifier: Apache-2.0
#include "brisk_engine/async_part_writer.hpp"
#include "brisk_engine/http_integrity_helpers.hpp"

#include <algorithm>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace radium::brisk {

GlobalWriteBudget::GlobalWriteBudget(uint64_t capacity_bytes)
    : m_capacity(std::max<uint64_t>(65536ULL, capacity_bytes)) {}

uint64_t GlobalWriteBudget::ComputeSystemCappedCapacity() noexcept {
    constexpr uint64_t kMaxCap = 8ULL * 1024ULL * 1024ULL;
    constexpr uint64_t kMinCap = 8ULL * 1024ULL * 1024ULL;
#ifdef _WIN32
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms) && ms.ullAvailPhys > 0) {
        const uint64_t eighth_ram = ms.ullAvailPhys / 8ULL;
        return std::clamp<uint64_t>(eighth_ram, kMinCap, kMaxCap);
    }
#endif
    return kDefaultCapacityBytes;
}

std::shared_ptr<GlobalWriteBudget> GlobalWriteBudget::Shared() {
    static auto instance = std::make_shared<GlobalWriteBudget>(ComputeSystemCappedCapacity());
    return instance;
}

bool GlobalWriteBudget::Acquire(uint64_t bytes,
                                const std::atomic<bool>* cancel,
                                const std::atomic<bool>* pause) {
    if (bytes == 0) {
        return true;
    }
    const uint64_t effective = std::min(bytes, EffectiveCapacityBytes());
    std::unique_lock<std::mutex> lock(m_mu);
    auto ready = [&]() {
        if ((cancel && cancel->load(std::memory_order_acquire)) ||
            (pause && pause->load(std::memory_order_acquire))) {
            return true;
        }
        return (m_used == 0) || (m_used + effective <= EffectiveCapacityBytes());
    };
    while (!ready()) {
        if (cancel || pause) {
            m_cv.wait_for(lock, std::chrono::milliseconds(25), ready);
        } else {
            m_cv.wait(lock, ready);
        }
    }
    if ((cancel && cancel->load(std::memory_order_acquire)) ||
        (pause && pause->load(std::memory_order_acquire))) {
        return false;
    }
    m_used += bytes;
    m_used_approx.store(m_used, std::memory_order_relaxed);
    return true;
}

void GlobalWriteBudget::Release(uint64_t bytes) {
    if (bytes == 0) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_mu);
        m_used = (m_used >= bytes) ? (m_used - bytes) : 0;
        m_used_approx.store(m_used, std::memory_order_relaxed);
    }
    m_cv.notify_all();
}

void GlobalWriteBudget::NotifyAll() {
    m_cv.notify_all();
}

bool GlobalWriteBudget::UnderMemoryPressure() const noexcept {
    const uint64_t used = m_used_approx.load(std::memory_order_relaxed);
    // Pressure threshold: > 75% used (< 25% remaining).
    return (used * 4ULL) > (EffectiveCapacityBytes() * 3ULL);
}

uint64_t GlobalWriteBudget::UsedBytes() const noexcept {
    return m_used_approx.load(std::memory_order_relaxed);
}

uint64_t GlobalWriteBudget::AvailableBytes() const noexcept {
    const uint64_t used = m_used_approx.load(std::memory_order_relaxed);
    return (m_capacity > used) ? (m_capacity - used) : 0;
}

AsyncPartWriter::AsyncPartWriter(AsyncPartWriterConfig cfg)
    : m_cfg(std::move(cfg)),
      m_budget(m_cfg.budget ? m_cfg.budget : GlobalWriteBudget::Shared()),
      m_task_budget(std::make_unique<GlobalWriteBudget>(8ULL * 1024ULL * 1024ULL)) {
    if (m_cfg.coalesce_bytes == 0) {
        m_cfg.coalesce_bytes = 1048576;
    }
    if (m_cfg.idle_flush_interval.count() <= 0) {
        m_cfg.idle_flush_interval = std::chrono::milliseconds(200);
    }
}

AsyncPartWriter::~AsyncPartWriter() {
    if (m_is_open || m_writer_thread.joinable()) {
        Discard();
    }
#ifdef _WIN32
    if (m_write_event) {
        CloseHandle(static_cast<HANDLE>(m_write_event));
        m_write_event = nullptr;
    }
#endif
}

Result<void> AsyncPartWriter::Open(const std::filesystem::path& path, uint64_t preallocate_size) {
    if (m_is_open) {
        return Result<void>::Err("ERR_INVALID_STATE", "AsyncPartWriter is already open");
    }
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    m_path = path;
    m_discarding.store(false, std::memory_order_release);
    m_has_error.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(m_queue_mu);
        m_queue.clear();
        m_queue_head = 0;
        m_completed_barrier_id = 0;
        m_stop_requested = false;
    }

#ifdef _WIN32
    if (!m_write_event) {
        m_write_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!m_write_event) {
            return Result<void>::Err("ERR_IO_OPEN_FAILED", "CreateEventW failed for AsyncPartWriter");
        }
    }
    HANDLE h = CreateFileW(
        path.wstring().c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        return Result<void>::Err("ERR_IO_OPEN_FAILED",
                                 "CreateFileW failed (" + std::to_string(err) + "): " + path.string());
    }
    m_handle = h;
    m_sparse_active = false;
    if (preallocate_size > 0) {
        LARGE_INTEGER cur_size{};
        GetFileSizeEx(h, &cur_size);
        if (static_cast<uint64_t>(cur_size.QuadPart) < preallocate_size) {
            DWORD bytes_ret = 0;
            FILE_SET_SPARSE_BUFFER sparse_on{TRUE};
            OVERLAPPED sparse_ov{};
            sparse_ov.hEvent = m_write_event;
            ResetEvent(m_write_event);
            BOOL sparse_ok = DeviceIoControl(h, FSCTL_SET_SPARSE, &sparse_on, sizeof(sparse_on),
                                             nullptr, 0, &bytes_ret, &sparse_ov);
            if (!sparse_ok && GetLastError() == ERROR_IO_PENDING) {
                sparse_ok = GetOverlappedResult(h, &sparse_ov, &bytes_ret, TRUE);
            }
            if (sparse_ok) {
                m_sparse_active = true;
            }
            FILE_END_OF_FILE_INFO eof_info{};
            eof_info.EndOfFile.QuadPart = static_cast<LONGLONG>(preallocate_size);
            SetFileInformationByHandle(h, FileEndOfFileInfo, &eof_info, sizeof(eof_info));
        }
    }
#else
    int fd = ::open(path.c_str(), O_CREAT | O_RDWR, 0644);
    if (fd < 0) {
        return Result<void>::Err("ERR_IO_OPEN_FAILED", "Failed to open part file: " + path.string());
    }
    m_fd = fd;
    if (preallocate_size > 0) {
        (void)::ftruncate(m_fd, static_cast<off_t>(preallocate_size));
    }
#endif

    m_is_open = true;
    m_writer_thread = std::thread([this]() { WriterLoop(); });
    return Result<void>::Ok();
}

std::vector<uint8_t> AsyncPartWriter::AcquirePoolBuffer(size_t min_capacity) {
    std::lock_guard<std::mutex> lock(m_pool_mu);
    if (!m_spare_buffers.empty()) {
        auto buf = std::move(m_spare_buffers.back());
        m_spare_buffers.pop_back();
        buf.clear();
        if (buf.capacity() < min_capacity) {
            buf.reserve(min_capacity);
        }
        return buf;
    }
    std::vector<uint8_t> buf;
    buf.reserve(std::max<size_t>(min_capacity, kPoolBlockBytes));
    return buf;
}

void AsyncPartWriter::RecyclePoolBuffer(std::vector<uint8_t>&& buf) {
    if (buf.capacity() > 512ULL * 1024ULL) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_pool_mu);
    if (m_spare_buffers.size() < kMaxSpareBlocks) {
        buf.clear();
        m_spare_buffers.push_back(std::move(buf));
    }
}

bool AsyncPartWriter::IsBackpressured() const noexcept {
    return (m_task_budget && m_task_budget->UnderMemoryPressure()) ||
           (m_budget && m_budget->UnderMemoryPressure());
}

bool AsyncPartWriter::ShouldFlushToDisk(uint64_t bytes_since_sync,
                                        std::chrono::milliseconds elapsed_since_sync,
                                        std::chrono::milliseconds last_sync_took,
                                        uint64_t covered_bytes_last_sync) const noexcept {
    const uint64_t room = m_task_budget ? m_task_budget->AvailableBytes() : 0;
    return integrity::HasMemoryHeadroomForSync(
        room, bytes_since_sync, elapsed_since_sync.count(),
        last_sync_took.count(), covered_bytes_last_sync);
}

bool AsyncPartWriter::EnqueueWrite(int segment_id,
                                   uint64_t offset,
                                   const uint8_t* data,
                                   size_t size,
                                   const std::atomic<bool>* cancel,
                                   const std::atomic<bool>* pause) {
    if (size == 0) {
        return !m_has_error.load(std::memory_order_acquire) &&
               !m_discarding.load(std::memory_order_acquire);
    }
    if (!data) {
        return false;
    }
    std::vector<uint8_t> copy = AcquirePoolBuffer(size);
    copy.assign(data, data + size);
    return EnqueueWrite(segment_id, offset, std::move(copy), cancel, pause);
}

bool AsyncPartWriter::EnqueueWrite(int segment_id,
                                   uint64_t offset,
                                   std::vector<uint8_t>&& data,
                                   const std::atomic<bool>* cancel,
                                   const std::atomic<bool>* pause) {
    if (data.empty()) {
        return !m_has_error.load(std::memory_order_acquire) &&
               !m_discarding.load(std::memory_order_acquire);
    }
    if (!m_is_open || m_discarding.load(std::memory_order_acquire) ||
        m_has_error.load(std::memory_order_acquire)) {
        return false;
    }

    const uint64_t bytes = data.size();
    if (m_task_budget && !m_task_budget->Acquire(bytes, cancel, pause)) {
        return false;
    }
    if (!m_budget->Acquire(bytes, cancel, pause)) {
        if (m_task_budget) {
            m_task_budget->Release(bytes);
        }
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(m_queue_mu);
        if (m_stop_requested || m_discarding.load(std::memory_order_acquire) ||
            m_has_error.load(std::memory_order_acquire)) {
            m_budget->Release(bytes);
            if (m_task_budget) {
                m_task_budget->Release(bytes);
            }
            return false;
        }
        WriteOp op;
        op.kind = WriteOp::Kind::kData;
        op.segment_id = segment_id;
        op.offset = offset;
        op.data = std::move(data);
        m_queue.push_back(std::move(op));
    }
    m_queue_cv.notify_one();
    return true;
}

Result<void> AsyncPartWriter::FlushSegment(int segment_id) {
    if (!m_is_open || !m_writer_thread.joinable()) {
        return LastError();
    }
    if (m_discarding.load(std::memory_order_acquire)) {
        return Result<void>::Ok();
    }
    uint64_t my_barrier = 0;
    {
        std::lock_guard<std::mutex> lock(m_queue_mu);
        if (m_stop_requested || m_discarding.load(std::memory_order_acquire)) {
            return LastError();
        }
        my_barrier = m_next_barrier_id++;
        WriteOp op;
        op.kind = WriteOp::Kind::kFlushSegment;
        op.segment_id = segment_id;
        op.barrier_id = my_barrier;
        m_queue.push_back(std::move(op));
    }
    m_queue_cv.notify_one();

    std::unique_lock<std::mutex> lock(m_queue_mu);
    m_barrier_cv.wait(lock, [&]() {
        return m_completed_barrier_id >= my_barrier || m_stop_requested;
    });
    return LastError();
}

Result<void> AsyncPartWriter::Flush(bool sync_to_disk) {
    if (!m_is_open || !m_writer_thread.joinable()) {
        return LastError();
    }
    if (m_discarding.load(std::memory_order_acquire)) {
        return Result<void>::Ok();
    }
    uint64_t my_barrier = 0;
    {
        std::lock_guard<std::mutex> lock(m_queue_mu);
        if (m_stop_requested || m_discarding.load(std::memory_order_acquire)) {
            return LastError();
        }
        my_barrier = m_next_barrier_id++;
        WriteOp op;
        op.kind = WriteOp::Kind::kFlushAll;
        op.sync_to_disk = sync_to_disk;
        op.barrier_id = my_barrier;
        m_queue.push_back(std::move(op));
    }
    m_queue_cv.notify_one();

    std::unique_lock<std::mutex> lock(m_queue_mu);
    m_barrier_cv.wait(lock, [&]() {
        return m_completed_barrier_id >= my_barrier || m_stop_requested;
    });
    return LastError();
}

void AsyncPartWriter::Discard() {
    m_discarding.store(true, std::memory_order_release);
    uint64_t queued_bytes = 0;
    {
        std::lock_guard<std::mutex> lock(m_queue_mu);
        for (size_t i = m_queue_head; i < m_queue.size(); ++i) {
            if (m_queue[i].kind == WriteOp::Kind::kData) {
                queued_bytes += m_queue[i].data.size();
            }
        }
        m_queue.clear();
        m_queue_head = 0;
        m_stop_requested = true;
    }
    if (queued_bytes > 0) {
        m_budget->Release(queued_bytes);
        if (m_task_budget) {
            m_task_budget->Release(queued_bytes);
        }
    }
    m_budget->NotifyAll();
    if (m_task_budget) {
        m_task_budget->NotifyAll();
    }
    m_queue_cv.notify_all();
    m_barrier_cv.notify_all();

    if (m_writer_thread.joinable()) {
        m_writer_thread.join();
    }
    CloseHandleOnly();
    m_is_open = false;
}

Result<void> AsyncPartWriter::Close(bool complete, uint64_t final_size) {
    if (!m_is_open) {
        return LastError();
    }
    if (m_writer_thread.joinable()) {
        {
            std::lock_guard<std::mutex> lock(m_queue_mu);
            WriteOp op;
            op.kind = WriteOp::Kind::kShutdown;
            op.sync_to_disk = true;
            m_queue.push_back(std::move(op));
            m_stop_requested = true;
        }
        m_queue_cv.notify_all();
        m_writer_thread.join();
    }

    auto err = LastError();
#ifdef _WIN32
    HANDLE h = m_handle ? static_cast<HANDLE>(m_handle) : INVALID_HANDLE_VALUE;
    if (err.ok() && complete && h != INVALID_HANDLE_VALUE) {
        if (m_sparse_active) {
            DWORD bytes_ret = 0;
            FILE_SET_SPARSE_BUFFER sparse_off{FALSE};
            OVERLAPPED sparse_ov{};
            sparse_ov.hEvent = m_write_event;
            if (m_write_event) {
                ResetEvent(m_write_event);
            }
            BOOL ok = DeviceIoControl(h, FSCTL_SET_SPARSE, &sparse_off, sizeof(sparse_off),
                                      nullptr, 0, &bytes_ret, m_write_event ? &sparse_ov : nullptr);
            if (!ok && m_write_event && GetLastError() == ERROR_IO_PENDING) {
                (void)GetOverlappedResult(h, &sparse_ov, &bytes_ret, TRUE);
            }
            m_sparse_active = false;
        }
        if (final_size > 0) {
            FILE_END_OF_FILE_INFO eof_info{};
            eof_info.EndOfFile.QuadPart = static_cast<LONGLONG>(final_size);
            if (!SetFileInformationByHandle(h, FileEndOfFileInfo, &eof_info, sizeof(eof_info))) {
                DWORD win_err = GetLastError();
                RecordIoError("ERR_IO_TRUNCATE_FAILED",
                              "Failed to set final file size (" + std::to_string(win_err) + ")");
                err = LastError();
            }
        }
        if (err.ok()) {
            FlushFileBuffers(h);
        }
    }
#else
    if (err.ok() && complete && m_fd >= 0) {
        if (final_size > 0) {
            (void)::ftruncate(m_fd, static_cast<off_t>(final_size));
        }
        ::fsync(m_fd);
    }
#endif

    CloseHandleOnly();
    m_is_open = false;
    return err;
}

bool AsyncPartWriter::HasWriteError() const noexcept {
    return m_has_error.load(std::memory_order_acquire);
}

Result<void> AsyncPartWriter::LastError() const {
    if (!m_has_error.load(std::memory_order_acquire)) {
        return Result<void>::Ok();
    }
    std::lock_guard<std::mutex> lock(m_err_mu);
    return Result<void>::Err(m_err_code, m_err_msg);
}

AsyncPartWriterStats AsyncPartWriter::Stats() const noexcept {
    return AsyncPartWriterStats{
        m_stat_write_calls.load(std::memory_order_relaxed),
        m_stat_bytes_written.load(std::memory_order_relaxed),
        m_stat_write_total_us.load(std::memory_order_relaxed),
        m_stat_write_max_us.load(std::memory_order_relaxed),
        m_stat_coalesced_ops.load(std::memory_order_relaxed),
        m_stat_flush_syncs.load(std::memory_order_relaxed),
        m_stat_flush_skipped.load(std::memory_order_relaxed),
    };
}

namespace {

constexpr size_t kMaxInFlight = 6;
constexpr size_t kDirectAlign = 4096;
constexpr size_t kDirectSlabBytes = 2ULL * 1024ULL * 1024ULL; // 2 MiB max per direct slab

struct DirectSlab {
    void* ptr{nullptr};
    size_t cap{0};
};

struct InFlightWrite {
#ifdef _WIN32
    OVERLAPPED ov{};
    HANDLE event{nullptr};
    HANDLE handle{nullptr};
#endif
    std::vector<uint8_t> data;
    DirectSlab slab{};
    int segment_id{-1};
    uint64_t offset{0};
    size_t len{0};
    std::chrono::steady_clock::time_point t_start{};
};

struct WriterLoopState {
#ifdef _WIN32
    HANDLE h_direct{nullptr};
    std::vector<DirectSlab> free_slabs;
    std::vector<HANDLE> free_events;
    std::vector<std::unique_ptr<InFlightWrite>> inflight;
#endif
};

} // namespace

struct AsyncPartWriter::WriterIoState {
#ifdef _WIN32
    HANDLE h_direct{nullptr};
    std::vector<DirectSlab> free_slabs;
    std::vector<HANDLE> free_events;
    std::vector<std::unique_ptr<InFlightWrite>> inflight;
#endif
};

void AsyncPartWriter::InitWriterIoState(WriterIoState& state) {
#ifdef _WIN32
    state.h_direct = CreateFileW(
        m_path.wstring().c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED | FILE_FLAG_NO_BUFFERING,
        nullptr);
    if (state.h_direct == INVALID_HANDLE_VALUE) {
        state.h_direct = nullptr;
    }
    state.free_slabs.reserve(kMaxInFlight);
    state.free_events.reserve(kMaxInFlight);
    for (size_t i = 0; i < kMaxInFlight; ++i) {
        if (HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr)) {
            state.free_events.push_back(ev);
        }
    }
    state.inflight.reserve(kMaxInFlight);
#else
    (void)state;
#endif
}

void AsyncPartWriter::DestroyWriterIoState(WriterIoState& state) {
#ifdef _WIN32
    for (HANDLE ev : state.free_events) CloseHandle(ev);
    state.free_events.clear();
    for (auto& s : state.free_slabs) {
        if (s.ptr) VirtualFree(s.ptr, 0, MEM_RELEASE);
    }
    state.free_slabs.clear();
    if (state.h_direct) {
        CloseHandle(state.h_direct);
        state.h_direct = nullptr;
    }
#else
    (void)state;
#endif
}

void AsyncPartWriter::ReleasePendingBuffers(std::map<int, CoalesceBuf>& pending) {
    uint64_t bytes = 0;
    for (auto& [_, buf] : pending) bytes += buf.data.size();
    pending.clear();
    if (bytes > 0) {
        m_budget->Release(bytes);
        if (m_task_budget) m_task_budget->Release(bytes);
    }
}

void AsyncPartWriter::FinishInFlightSlot(WriterIoState& state, void* slot_ptr, bool ok) {
    auto& slot = *static_cast<InFlightWrite*>(slot_ptr);
    const auto t_end = std::chrono::steady_clock::now();
    const uint64_t us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(t_end - slot.t_start).count());
#ifdef _WIN32
    if (slot.slab.ptr) {
        state.free_slabs.push_back(slot.slab);
        slot.slab = DirectSlab{};
    }
    if (slot.event) {
        state.free_events.push_back(slot.event);
        slot.event = nullptr;
    }
#else
    (void)state;
#endif
    if (!slot.data.empty()) RecyclePoolBuffer(std::move(slot.data));
    m_budget->Release(slot.len);
    if (m_task_budget) m_task_budget->Release(slot.len);
    if (ok) {
        m_stat_write_calls.fetch_add(1, std::memory_order_relaxed);
        m_stat_bytes_written.fetch_add(slot.len, std::memory_order_relaxed);
        m_bytes_since_sync += slot.len;
        m_stat_write_total_us.fetch_add(us, std::memory_order_relaxed);
        uint64_t prev_max = m_stat_write_max_us.load(std::memory_order_relaxed);
        while (us > prev_max &&
               !m_stat_write_max_us.compare_exchange_weak(prev_max, us, std::memory_order_relaxed)) {
        }
        if (m_cfg.on_write_telemetry) m_cfg.on_write_telemetry(us, slot.len);
        if (m_cfg.on_written) m_cfg.on_written(slot.segment_id, slot.offset, slot.len);
    }
}

#ifdef _WIN32
bool AsyncPartWriter::CompleteInFlightSlot(WriterIoState& state, void* slot_ptr, int wait_flag) {
    auto& slot = *static_cast<InFlightWrite*>(slot_ptr);
    HANDLE h = slot.handle ? slot.handle : (m_handle ? static_cast<HANDLE>(m_handle) : INVALID_HANDLE_VALUE);
    DWORD written = 0;
    bool ok = false;
    if (h != INVALID_HANDLE_VALUE && GetOverlappedResult(h, &slot.ov, &written, wait_flag ? TRUE : FALSE)) {
        ok = (written == static_cast<DWORD>(slot.len));
        if (!ok) RecordIoError("ERR_IO_WRITE_FAILED", "Overlapped WriteFile short write");
    } else {
        RecordIoError("ERR_IO_WRITE_FAILED", "GetOverlappedResult failed (" + std::to_string(GetLastError()) + ")");
    }
    FinishInFlightSlot(state, &slot, ok);
    return ok;
}

bool AsyncPartWriter::DrainOneOldest(WriterIoState& state) {
    if (state.inflight.empty()) return true;
    size_t pick = 0;
    if (state.inflight.size() > 1) {
        bool found_ready = false;
        for (size_t i = 0; i < state.inflight.size(); ++i) {
            if (HasOverlappedIoCompleted(&state.inflight[i]->ov)) {
                pick = i;
                found_ready = true;
                break;
            }
        }
        if (!found_ready) {
            HANDLE wait_handles[kMaxInFlight]{};
            DWORD wait_count = 0;
            for (size_t i = 0; i < state.inflight.size() && i < kMaxInFlight; ++i) {
                if (state.inflight[i]->event) wait_handles[wait_count++] = state.inflight[i]->event;
            }
            if (wait_count == state.inflight.size()) {
                DWORD res = WaitForMultipleObjects(wait_count, wait_handles, FALSE, INFINITE);
                if (res >= WAIT_OBJECT_0 && res < WAIT_OBJECT_0 + wait_count) {
                    pick = static_cast<size_t>(res - WAIT_OBJECT_0);
                }
            }
        }
    }
    auto slot = std::move(state.inflight[pick]);
    state.inflight.erase(state.inflight.begin() + static_cast<ptrdiff_t>(pick));
    return CompleteInFlightSlot(state, slot.get(), 1);
}

void AsyncPartWriter::ReapCompletedWrites(WriterIoState& state) {
    for (size_t i = 0; i < state.inflight.size();) {
        if (HasOverlappedIoCompleted(&state.inflight[i]->ov)) {
            auto slot = std::move(state.inflight[i]);
            state.inflight.erase(state.inflight.begin() + static_cast<ptrdiff_t>(i));
            CompleteInFlightSlot(state, slot.get(), 0);
        } else {
            ++i;
        }
    }
}

bool AsyncPartWriter::DrainAllInFlight(WriterIoState& state) {
    bool all_ok = true;
    while (!state.inflight.empty()) {
        if (!DrainOneOldest(state)) all_ok = false;
    }
    return all_ok;
}
#endif

bool AsyncPartWriter::SubmitPendingBuffer(WriterIoState& state, int segment_id, CoalesceBuf& buf) {
#ifdef _WIN32
    if (buf.data.empty()) return true;
    if (buf.data.size() > 64ULL * 1024ULL * 1024ULL ||
        m_discarding.load(std::memory_order_acquire) ||
        m_has_error.load(std::memory_order_acquire) ||
        (state.free_events.empty() && state.inflight.empty())) {
        DrainAllInFlight(state);
        return FlushBuffer(segment_id, buf);
    }
    while (state.inflight.size() >= kMaxInFlight || state.free_events.empty()) {
        DrainOneOldest(state);
    }
    HANDLE h = m_handle ? static_cast<HANDLE>(m_handle) : INVALID_HANDLE_VALUE;
    if (h == INVALID_HANDLE_VALUE) {
        RecordIoError("ERR_IO_WRITE_FAILED", "Invalid file handle on write");
        RecyclePoolBuffer(std::move(buf.data));
        return false;
    }
    auto slot = std::make_unique<InFlightWrite>();
    slot->event = state.free_events.back();
    state.free_events.pop_back();
    ResetEvent(slot->event);
    slot->segment_id = segment_id;
    slot->offset = buf.start_offset;
    slot->len = buf.data.size();

    const bool can_direct = (state.h_direct != nullptr) &&
        ((slot->offset & (kDirectAlign - 1)) == 0) &&
        ((slot->len & (kDirectAlign - 1)) == 0) &&
        (slot->len >= kDirectAlign) && (slot->len <= kDirectSlabBytes);
    if (can_direct) {
        const size_t aligned = (slot->len + kDirectAlign - 1) & ~(kDirectAlign - 1);
        for (size_t i = 0; i < state.free_slabs.size(); ++i) {
            if (state.free_slabs[i].cap >= aligned) {
                slot->slab = state.free_slabs[i];
                state.free_slabs.erase(state.free_slabs.begin() + static_cast<ptrdiff_t>(i));
                break;
            }
        }
        if (!slot->slab.ptr && aligned <= kDirectSlabBytes) {
            const size_t alloc_sz = std::max<size_t>(aligned, 1024ULL * 1024ULL);
            if (void* p = VirtualAlloc(nullptr, alloc_sz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) {
                slot->slab = DirectSlab{p, alloc_sz};
            }
        }
    }

    const uint8_t* write_ptr = nullptr;
    if (slot->slab.ptr) {
        std::memcpy(slot->slab.ptr, buf.data.data(), slot->len);
        RecyclePoolBuffer(std::move(buf.data));
        write_ptr = static_cast<const uint8_t*>(slot->slab.ptr);
        slot->handle = state.h_direct;
    } else {
        slot->data = std::move(buf.data);
        write_ptr = slot->data.data();
        slot->handle = h;
    }

    slot->ov.Offset = static_cast<DWORD>(slot->offset & 0xFFFFFFFFULL);
    slot->ov.OffsetHigh = static_cast<DWORD>((slot->offset >> 32) & 0xFFFFFFFFULL);
    slot->ov.hEvent = slot->event;
    slot->t_start = std::chrono::steady_clock::now();

    DWORD written = 0;
    if (WriteFile(slot->handle, write_ptr, static_cast<DWORD>(slot->len), &written, &slot->ov)) {
        const bool full = (written == static_cast<DWORD>(slot->len));
        if (!full) RecordIoError("ERR_IO_WRITE_FAILED", "WriteFile short write");
        FinishInFlightSlot(state, slot.get(), full);
        return full;
    }
    DWORD err = GetLastError();
    if (err == ERROR_IO_PENDING) {
        state.inflight.push_back(std::move(slot));
        return true;
    }
    RecordIoError("ERR_IO_WRITE_FAILED", "WriteFile failed (" + std::to_string(err) + ")");
    FinishInFlightSlot(state, slot.get(), false);
    return false;
#else
    (void)state;
    return FlushBuffer(segment_id, buf);
#endif
}

bool AsyncPartWriter::SubmitAllPending(WriterIoState& state, std::map<int, CoalesceBuf>& pending) {
#ifdef _WIN32
    bool all_ok = true;
    for (auto& [seg_id, b] : pending) {
        if (!SubmitPendingBuffer(state, seg_id, b)) all_ok = false;
    }
    pending.clear();
    return all_ok;
#else
    (void)state;
    return FlushAllBuffers(pending);
#endif
}

void AsyncPartWriter::FlushLargestPending(WriterIoState& state, std::map<int, CoalesceBuf>& pending) {
    if (pending.empty()) return;
    auto best = pending.begin();
    for (auto it = std::next(pending.begin()); it != pending.end(); ++it) {
        if (it->second.data.size() > best->second.data.size()) best = it;
    }
    SubmitPendingBuffer(state, best->first, best->second);
    pending.erase(best);
}

bool AsyncPartWriter::DequeueNextWriteOp(WriterIoState& state, std::map<int, CoalesceBuf>& pending,
                                         WriteOp& op, bool& has_op, bool& timed_out, bool& stop_requested) {
    std::unique_lock<std::mutex> lock(m_queue_mu);
    if (m_queue_head >= m_queue.size()) {
        m_queue.clear();
        m_queue_head = 0;
        if (m_discarding.load(std::memory_order_acquire) || m_stop_requested) return false;
#ifdef _WIN32
        if (!state.inflight.empty()) {
            lock.unlock();
            DrainOneOldest(state);
            return true;
        }
#else
        (void)state;
#endif
        if (pending.empty()) {
            m_queue_cv.wait(lock, [&]() {
                return m_queue_head < m_queue.size() || m_stop_requested ||
                       m_discarding.load(std::memory_order_acquire);
            });
        } else {
            const auto now = std::chrono::steady_clock::now();
            auto earliest = now + m_cfg.idle_flush_interval;
            for (const auto& [_, buf] : pending) {
                earliest = std::min(earliest, buf.first_append + m_cfg.idle_flush_interval);
            }
            timed_out = !m_queue_cv.wait_until(lock, earliest, [&]() {
                return m_queue_head < m_queue.size() || m_stop_requested ||
                       m_discarding.load(std::memory_order_acquire) || IsBackpressured();
            });
        }
    }
    if (m_discarding.load(std::memory_order_acquire)) return false;
    if (m_queue_head < m_queue.size()) {
        op = std::move(m_queue[m_queue_head++]);
        has_op = true;
        if (m_queue_head >= m_queue.size()) {
            m_queue.clear();
            m_queue_head = 0;
        }
    }
    stop_requested = m_stop_requested;
    return true;
}

void AsyncPartWriter::HandleWriterDataOp(WriterIoState& state, std::map<int, CoalesceBuf>& pending, WriteOp& op) {
    auto it = pending.find(op.segment_id);
    if (it != pending.end()) {
        auto& buf = it->second;
        if (buf.start_offset + buf.data.size() == op.offset) {
            buf.data.insert(buf.data.end(), op.data.begin(), op.data.end());
            RecyclePoolBuffer(std::move(op.data));
            m_stat_coalesced_ops.fetch_add(1, std::memory_order_relaxed);
        } else {
            SubmitPendingBuffer(state, it->first, buf);
            buf.start_offset = op.offset;
            buf.data = std::move(op.data);
            buf.first_append = std::chrono::steady_clock::now();
        }
        if (buf.data.size() >= m_cfg.coalesce_bytes) {
            SubmitPendingBuffer(state, it->first, buf);
            pending.erase(it);
        } else if (IsBackpressured()) {
            FlushLargestPending(state, pending);
        }
    } else if (op.data.size() >= m_cfg.coalesce_bytes) {
        CoalesceBuf buf{op.offset, std::move(op.data), std::chrono::steady_clock::now()};
        SubmitPendingBuffer(state, op.segment_id, buf);
    } else {
        CoalesceBuf buf{op.offset, std::move(op.data), std::chrono::steady_clock::now()};
        pending.emplace(op.segment_id, std::move(buf));
        if (IsBackpressured()) FlushLargestPending(state, pending);
    }
}

void AsyncPartWriter::MaybeSyncDiskCheckpoint() {
    if (m_has_error.load(std::memory_order_acquire)) return;
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_last_sync_tp);
    if (ShouldFlushToDisk(m_bytes_since_sync, elapsed, m_last_sync_took, m_covered_bytes_last_sync)) {
        const auto sync_t0 = std::chrono::steady_clock::now();
        SyncFileToDisk();
        m_last_sync_took = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - sync_t0);
        m_covered_bytes_last_sync = m_bytes_since_sync;
        m_bytes_since_sync = 0;
        m_last_sync_tp = std::chrono::steady_clock::now();
        m_stat_flush_syncs.fetch_add(1, std::memory_order_relaxed);
    } else {
        m_stat_flush_skipped.fetch_add(1, std::memory_order_relaxed);
    }
}

void AsyncPartWriter::WriterLoop() {
    std::map<int, CoalesceBuf> pending;
    WriterIoState state;
    InitWriterIoState(state);

    for (;;) {
#ifdef _WIN32
        ReapCompletedWrites(state);
#endif
        WriteOp op;
        bool has_op = false;
        bool timed_out = false;
        bool stop_requested = false;
        if (!DequeueNextWriteOp(state, pending, op, has_op, timed_out, stop_requested)) break;
        if (m_discarding.load(std::memory_order_acquire)) break;

        if (!has_op) {
            if (timed_out || IsBackpressured()) {
                if (IsBackpressured()) {
                    FlushLargestPending(state, pending);
                } else {
                    const auto now = std::chrono::steady_clock::now();
                    for (auto it = pending.begin(); it != pending.end();) {
                        if (now - it->second.first_append >= m_cfg.idle_flush_interval) {
                            SubmitPendingBuffer(state, it->first, it->second);
                            it = pending.erase(it);
                        } else {
                            ++it;
                        }
                    }
                }
            }
            if (stop_requested) break;
            continue;
        }

        if (op.kind == WriteOp::Kind::kData) {
            HandleWriterDataOp(state, pending, op);
        } else if (op.kind == WriteOp::Kind::kFlushSegment) {
            if (auto it = pending.find(op.segment_id); it != pending.end()) {
                SubmitPendingBuffer(state, it->first, it->second);
                pending.erase(it);
            }
#ifdef _WIN32
            DrainAllInFlight(state);
#endif
            std::lock_guard<std::mutex> lock(m_queue_mu);
            m_completed_barrier_id = std::max(m_completed_barrier_id, op.barrier_id);
            m_barrier_cv.notify_all();
        } else if (op.kind == WriteOp::Kind::kFlushAll) {
            SubmitAllPending(state, pending);
#ifdef _WIN32
            DrainAllInFlight(state);
#endif
            if (op.sync_to_disk) MaybeSyncDiskCheckpoint();
            std::lock_guard<std::mutex> lock(m_queue_mu);
            m_completed_barrier_id = std::max(m_completed_barrier_id, op.barrier_id);
            m_barrier_cv.notify_all();
        } else if (op.kind == WriteOp::Kind::kShutdown) {
            SubmitAllPending(state, pending);
#ifdef _WIN32
            DrainAllInFlight(state);
#endif
            if (op.sync_to_disk && !m_has_error.load(std::memory_order_acquire)) {
                SyncFileToDisk();
                m_stat_flush_syncs.fetch_add(1, std::memory_order_relaxed);
            }
            break;
        }
    }

#ifdef _WIN32
    DrainAllInFlight(state);
#endif
    if (m_discarding.load(std::memory_order_acquire)) {
        ReleasePendingBuffers(pending);
    } else if (!pending.empty()) {
        FlushAllBuffers(pending);
        if (!m_has_error.load(std::memory_order_acquire)) SyncFileToDisk();
    }
    DestroyWriterIoState(state);
    {
        std::lock_guard<std::mutex> lock(m_queue_mu);
        m_stop_requested = true;
    }
    m_barrier_cv.notify_all();
}

bool AsyncPartWriter::FlushBuffer(int segment_id, CoalesceBuf& buf) {
    if (buf.data.empty()) {
        return true;
    }
    const size_t len = buf.data.size();
    const uint64_t offset = buf.start_offset;
    bool ok = false;
    if (!m_discarding.load(std::memory_order_acquire) &&
        !m_has_error.load(std::memory_order_acquire)) {
        ok = WriteAllAt(offset, buf.data.data(), len);
    }
    RecyclePoolBuffer(std::move(buf.data));
    m_budget->Release(len);
    if (m_task_budget) {
        m_task_budget->Release(len);
    }

    if (ok && m_cfg.on_written) {
        m_cfg.on_written(segment_id, offset, len);
    }
    if (ok && m_bytes_since_sync >= 256ULL * 1024ULL * 1024ULL &&
        !m_has_error.load(std::memory_order_acquire)) {
        const auto now = std::chrono::steady_clock::now();
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_last_sync_tp);
        if (elapsed.count() >= 5000 &&
            ShouldFlushToDisk(m_bytes_since_sync, elapsed, m_last_sync_took, m_covered_bytes_last_sync)) {
            const auto sync_t0 = std::chrono::steady_clock::now();
            SyncFileToDisk();
            m_last_sync_took = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - sync_t0);
            m_covered_bytes_last_sync = m_bytes_since_sync;
            m_bytes_since_sync = 0;
            m_last_sync_tp = std::chrono::steady_clock::now();
            m_stat_flush_syncs.fetch_add(1, std::memory_order_relaxed);
        } else {
            m_stat_flush_skipped.fetch_add(1, std::memory_order_relaxed);
        }
    }
    return ok;
}

bool AsyncPartWriter::FlushAllBuffers(std::map<int, CoalesceBuf>& pending) {
    bool all_ok = true;
    for (auto& [seg_id, buf] : pending) {
        if (!FlushBuffer(seg_id, buf)) {
            all_ok = false;
        }
    }
    pending.clear();
    return all_ok;
}

bool AsyncPartWriter::WriteAllAt(uint64_t offset, const uint8_t* data, size_t size) {
    if (!data || size == 0) {
        return true;
    }
    const auto t_start = std::chrono::steady_clock::now();

#ifdef _WIN32
    HANDLE h = m_handle ? static_cast<HANDLE>(m_handle) : INVALID_HANDLE_VALUE;
    if (h == INVALID_HANDLE_VALUE) {
        RecordIoError("ERR_IO_WRITE_FAILED", "Invalid file handle on write");
        return false;
    }
    size_t done = 0;
    while (done < size) {
        const size_t remaining = size - done;
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(remaining, 64ULL * 1024ULL * 1024ULL));
        const uint64_t cur_off = offset + done;
        OVERLAPPED ov{};
        ov.Offset = static_cast<DWORD>(cur_off & 0xFFFFFFFFULL);
        ov.OffsetHigh = static_cast<DWORD>((cur_off >> 32) & 0xFFFFFFFFULL);
        ov.hEvent = static_cast<HANDLE>(m_write_event);
        ResetEvent(ov.hEvent);

        DWORD written = 0;
        BOOL ok = WriteFile(h, data + done, chunk, &written, &ov);
        if (!ok) {
            DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                if (!GetOverlappedResult(h, &ov, &written, TRUE)) {
                    RecordIoError("ERR_IO_WRITE_FAILED",
                                  "GetOverlappedResult failed (" + std::to_string(GetLastError()) + ")");
                    return false;
                }
            } else {
                RecordIoError("ERR_IO_WRITE_FAILED",
                              "WriteFile failed (" + std::to_string(err) + ")");
                return false;
            }
        }
        if (written == 0) {
            RecordIoError("ERR_IO_WRITE_FAILED", "WriteFile wrote 0 bytes");
            return false;
        }
        done += written;
    }
#else
    if (m_fd < 0) {
        RecordIoError("ERR_IO_WRITE_FAILED", "Invalid file descriptor on write");
        return false;
    }
    size_t done = 0;
    while (done < size) {
        ssize_t n = ::pwrite(m_fd, data + done, size - done, static_cast<off_t>(offset + done));
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            RecordIoError("ERR_IO_WRITE_FAILED",
                          std::string("pwrite failed: ") + std::strerror(errno));
            return false;
        }
        if (n == 0) {
            RecordIoError("ERR_IO_WRITE_FAILED", "pwrite wrote 0 bytes");
            return false;
        }
        done += static_cast<size_t>(n);
    }
#endif

    const auto t_end = std::chrono::steady_clock::now();
    const uint64_t us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(t_end - t_start).count());
    m_stat_write_calls.fetch_add(1, std::memory_order_relaxed);
    m_stat_bytes_written.fetch_add(size, std::memory_order_relaxed);
    m_bytes_since_sync += size;
    m_stat_write_total_us.fetch_add(us, std::memory_order_relaxed);
    uint64_t prev_max = m_stat_write_max_us.load(std::memory_order_relaxed);
    while (us > prev_max &&
           !m_stat_write_max_us.compare_exchange_weak(prev_max, us, std::memory_order_relaxed)) {
    }
    if (m_cfg.on_write_telemetry) {
        m_cfg.on_write_telemetry(us, size);
    }
    return true;
}

bool AsyncPartWriter::SyncFileToDisk() {
    struct FlushScopeGuard {
        GlobalWriteBudget* global_b;
        GlobalWriteBudget* task_b;
        FlushScopeGuard(GlobalWriteBudget* g, GlobalWriteBudget* t) : global_b(g), task_b(t) {
            if (global_b) global_b->SetFlushing(true);
            if (task_b) task_b->SetFlushing(true);
        }
        ~FlushScopeGuard() {
            if (task_b) task_b->SetFlushing(false);
            if (global_b) global_b->SetFlushing(false);
        }
    } flush_guard(m_budget.get(), m_task_budget.get());

#ifdef _WIN32
    HANDLE h = m_handle ? static_cast<HANDLE>(m_handle) : INVALID_HANDLE_VALUE;
    if (h != INVALID_HANDLE_VALUE && !FlushFileBuffers(h)) {
        DWORD err = GetLastError();
        if (err != ERROR_INVALID_FUNCTION) {
            RecordIoError("ERR_IO_SYNC_FAILED",
                          "FlushFileBuffers failed (" + std::to_string(err) + ")");
            return false;
        }
    }
#else
    if (m_fd >= 0 && ::fsync(m_fd) != 0) {
        RecordIoError("ERR_IO_SYNC_FAILED",
                      std::string("fsync failed: ") + std::strerror(errno));
        return false;
    }
#endif
    return true;
}

void AsyncPartWriter::RecordIoError(const std::string& code, const std::string& message) {
    {
        std::lock_guard<std::mutex> lock(m_err_mu);
        if (!m_has_error.load(std::memory_order_acquire)) {
            m_err_code = code;
            m_err_msg = message;
            m_has_error.store(true, std::memory_order_release);
        }
    }
    m_budget->NotifyAll();
    if (m_task_budget) {
        m_task_budget->NotifyAll();
    }
}

void AsyncPartWriter::CloseHandleOnly() {
#ifdef _WIN32
    if (m_handle) {
        CloseHandle(static_cast<HANDLE>(m_handle));
        m_handle = nullptr;
    }
#else
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
#endif
}

} // namespace radium::brisk
