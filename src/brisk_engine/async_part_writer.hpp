// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "common/types.hpp"

namespace radium::brisk {

class GlobalWriteBudget {
public:
    static constexpr uint64_t kDefaultCapacityBytes = 8ULL * 1024ULL * 1024ULL; // 8 MiB
    // Two-tier dynamic budget: bounds queued backlog for low RSS while keeping QD=6 NTFS writes saturated.
    static constexpr uint64_t kHoldSteadyBytes = 8ULL * 1024ULL * 1024ULL;
    static constexpr uint64_t kHoldMaxBytes = 10ULL * 1024ULL * 1024ULL;

    explicit GlobalWriteBudget(uint64_t capacity_bytes = kDefaultCapacityBytes);

    static std::shared_ptr<GlobalWriteBudget> Shared();
    static uint64_t ComputeSystemCappedCapacity() noexcept;

    bool Acquire(uint64_t bytes,
                 const std::atomic<bool>* cancel = nullptr,
                 const std::atomic<bool>* pause = nullptr);
    void Release(uint64_t bytes);
    void NotifyAll();

    void SetFlushing(bool flushing) noexcept {
        m_flushing.store(flushing, std::memory_order_release);
        if (flushing) m_cv.notify_all();
    }
    bool IsFlushing() const noexcept { return m_flushing.load(std::memory_order_acquire); }
    uint64_t EffectiveCapacityBytes() const noexcept {
        return m_flushing.load(std::memory_order_acquire)
            ? std::max(m_capacity, std::min(kHoldMaxBytes, ComputeSystemCappedCapacity()))
            : m_capacity;
    }

    bool UnderMemoryPressure() const noexcept;
    uint64_t UsedBytes() const noexcept;
    uint64_t AvailableBytes() const noexcept;
    uint64_t CapacityBytes() const noexcept { return m_capacity; }

private:
    uint64_t m_capacity{kDefaultCapacityBytes};
    mutable std::mutex m_mu;
    std::condition_variable m_cv;
    uint64_t m_used{0};
    std::atomic<uint64_t> m_used_approx{0};
    std::atomic<bool> m_flushing{false};
};

struct AsyncPartWriterStats {
    uint64_t write_calls{0};
    uint64_t bytes_written{0};
    uint64_t write_total_us{0};
    uint64_t write_max_us{0};
    uint64_t coalesced_ops{0};
    uint64_t flush_syncs{0};
    uint64_t flush_skipped{0};
};

struct AsyncPartWriterConfig {
    size_t coalesce_bytes{1048576};                          // 1 MiB per segment (optimal NTFS extent-lock throughput)
    std::chrono::milliseconds idle_flush_interval{200};
    std::shared_ptr<GlobalWriteBudget> budget;
    std::function<void(int segment_id, uint64_t offset, uint64_t length)> on_written;
    std::function<void(uint64_t write_us, uint64_t bytes)> on_write_telemetry;
};

class AsyncPartWriter {
public:
    explicit AsyncPartWriter(AsyncPartWriterConfig cfg = {});
    ~AsyncPartWriter();

    AsyncPartWriter(const AsyncPartWriter&) = delete;
    AsyncPartWriter& operator=(const AsyncPartWriter&) = delete;

    Result<void> Open(const std::filesystem::path& path, uint64_t preallocate_size = 0);

    bool EnqueueWrite(int segment_id,
                      uint64_t offset,
                      const uint8_t* data,
                      size_t size,
                      const std::atomic<bool>* cancel = nullptr,
                      const std::atomic<bool>* pause = nullptr);

    bool EnqueueWrite(int segment_id,
                      uint64_t offset,
                      std::vector<uint8_t>&& data,
                      const std::atomic<bool>* cancel = nullptr,
                      const std::atomic<bool>* pause = nullptr);

    Result<void> FlushSegment(int segment_id);
    Result<void> Flush(bool sync_to_disk = true);
    void Discard();
    Result<void> Close(bool complete, uint64_t final_size = 0);

    bool HasWriteError() const noexcept;
    bool IsBackpressured() const noexcept;
    bool ShouldFlushToDisk(uint64_t bytes_since_sync,
                           std::chrono::milliseconds elapsed_since_sync,
                           std::chrono::milliseconds last_sync_took,
                           uint64_t covered_bytes_last_sync) const noexcept;
    Result<void> LastError() const;
    AsyncPartWriterStats Stats() const noexcept;

private:
    struct WriteOp {
        enum class Kind : uint8_t {
            kData,
            kFlushSegment,
            kFlushAll,
            kShutdown,
        };
        Kind kind{Kind::kData};
        int segment_id{-1};
        uint64_t offset{0};
        std::vector<uint8_t> data;
        bool sync_to_disk{false};
        uint64_t barrier_id{0};
    };

    struct CoalesceBuf {
        uint64_t start_offset{0};
        std::vector<uint8_t> data;
        std::chrono::steady_clock::time_point first_append{};
    };

    struct WriterIoState;
    void WriterLoop();
    void InitWriterIoState(WriterIoState& state);
    void DestroyWriterIoState(WriterIoState& state);
    void ReleasePendingBuffers(std::map<int, CoalesceBuf>& pending);
    void FinishInFlightSlot(WriterIoState& state, void* slot_ptr, bool ok);
#ifdef _WIN32
    bool CompleteInFlightSlot(WriterIoState& state, void* slot_ptr, int wait_flag);
    bool DrainOneOldest(WriterIoState& state);
    void ReapCompletedWrites(WriterIoState& state);
    bool DrainAllInFlight(WriterIoState& state);
#endif
    bool SubmitPendingBuffer(WriterIoState& state, int segment_id, CoalesceBuf& buf);
    bool SubmitAllPending(WriterIoState& state, std::map<int, CoalesceBuf>& pending);
    void FlushLargestPending(WriterIoState& state, std::map<int, CoalesceBuf>& pending);
    bool DequeueNextWriteOp(WriterIoState& state, std::map<int, CoalesceBuf>& pending,
                            WriteOp& op, bool& has_op, bool& timed_out, bool& stop_requested);
    void HandleWriterDataOp(WriterIoState& state, std::map<int, CoalesceBuf>& pending, WriteOp& op);
    void MaybeSyncDiskCheckpoint();
    bool FlushBuffer(int segment_id, CoalesceBuf& buf);
    bool FlushAllBuffers(std::map<int, CoalesceBuf>& pending);
    bool WriteAllAt(uint64_t offset, const uint8_t* data, size_t size);
    bool SyncFileToDisk();
    void RecordIoError(const std::string& code, const std::string& message);
    void CloseHandleOnly();
    std::vector<uint8_t> AcquirePoolBuffer(size_t min_capacity);
    void RecyclePoolBuffer(std::vector<uint8_t>&& buf);

    AsyncPartWriterConfig m_cfg;
    std::shared_ptr<GlobalWriteBudget> m_budget;
    std::unique_ptr<GlobalWriteBudget> m_task_budget;
    std::filesystem::path m_path;

#ifdef _WIN32
    void* m_handle{nullptr};
    void* m_write_event{nullptr};
#else
    int m_fd{-1};
#endif
    bool m_sparse_active{false};
    bool m_is_open{false};

    mutable std::mutex m_queue_mu;
    std::condition_variable m_queue_cv;
    std::condition_variable m_barrier_cv;
    std::vector<WriteOp> m_queue;
    size_t m_queue_head{0};
    uint64_t m_next_barrier_id{1};
    uint64_t m_completed_barrier_id{0};
    bool m_stop_requested{false};
    std::atomic<bool> m_discarding{false};

    mutable std::mutex m_err_mu;
    std::atomic<bool> m_has_error{false};
    std::string m_err_code{"ERR_IO_WRITE_FAILED"};
    std::string m_err_msg;

    std::atomic<uint64_t> m_stat_write_calls{0};
    std::atomic<uint64_t> m_stat_bytes_written{0};
    std::atomic<uint64_t> m_stat_write_total_us{0};
    std::atomic<uint64_t> m_stat_write_max_us{0};
    std::atomic<uint64_t> m_stat_coalesced_ops{0};
    std::atomic<uint64_t> m_stat_flush_syncs{0};
    std::atomic<uint64_t> m_stat_flush_skipped{0};

    uint64_t m_bytes_since_sync{0};
    std::chrono::steady_clock::time_point m_last_sync_tp{std::chrono::steady_clock::now()};
    std::chrono::milliseconds m_last_sync_took{0};
    uint64_t m_covered_bytes_last_sync{0};

    static constexpr size_t kPoolBlockBytes = 262144;
    static constexpr size_t kMaxSpareBlocks = 4;
    mutable std::mutex m_pool_mu;
    std::vector<std::vector<uint8_t>> m_spare_buffers;

    std::thread m_writer_thread;
};

} // namespace radium::brisk
