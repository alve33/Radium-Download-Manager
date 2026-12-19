// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Persistent SQLite 3 Storage Layer (WAL Mode + DPAPI/AES Secret Protection)
// Implements DATA_MODEL_AND_STORAGE.md, ADR-0007, NFR-005, NFR-009.
#pragma once

#include <filesystem>
#include <mutex>
#include <string>
#include <vector>
#include "brisk_engine/host_concurrency_policy.hpp"
#include "common/types.hpp"

struct sqlite3;
struct sqlite3_stmt;

namespace radium {

struct TaskProgressRecord {
    std::string task_id;
    TaskState state{TaskState::kQueued};
    uint64_t downloaded_bytes{0};
    uint64_t total_bytes{0};
    bool range_supported{false};
    std::vector<Segment> segments;
    std::string error_code;
    std::string error_message;
    std::string part_path;
    std::string file_name;
    std::string etag;
    std::string last_modified;
};

class SqliteStore {
public:
    SqliteStore() = default;
    ~SqliteStore();

    SqliteStore(const SqliteStore&) = delete;
    SqliteStore& operator=(const SqliteStore&) = delete;

    Result<void> Open(const std::filesystem::path& db_path);
    void Close();

    Result<void> UpsertTask(const TaskModel& task);
    Result<void> UpsertTasksBatch(const std::vector<TaskModel>& tasks);
    Result<void> UpdateTaskProgressAndSegments(
        const std::string& task_id,
        TaskState state,
        uint64_t downloaded_bytes,
        uint64_t total_bytes,
        bool range_supported,
        const std::vector<Segment>& segments,
        const std::string& error_code = "",
        const std::string& error_message = "",
        const std::string& part_path = "",
        const std::string& file_name = "",
        const std::string& etag = "",
        const std::string& last_modified = "");
    Result<void> UpdateProgressBatch(const std::vector<TaskProgressRecord>& updates);

    Result<std::optional<TaskModel>> GetTask(const std::string& task_id);
    Result<std::vector<TaskModel>> ListTasks();
    Result<void> DeleteTask(const std::string& task_id);
    Result<void> DeleteTasksBatch(const std::vector<std::string>& task_ids);
    Result<void> CheckpointWalTruncate();

    // Crash recovery protocol: transitions stale DOWNLOADING/PROBING/MUXING tasks to PAUSED
    // and rolls back incomplete segment current_offset by 64 KiB safety margin.
    Result<int> RecoverInterruptedTasks(uint64_t rollback_margin_bytes = 65536);

    Result<void> SetSetting(const std::string& key, const std::string& value_json);
    Result<std::string> GetSetting(const std::string& key, const std::string& default_json = "{}") const;

    Result<void> UpsertQueue(const QueueConfig& queue);
    Result<std::vector<QueueConfig>> ListQueues();

    // Schema v3: persistent host-level concurrency policy (host only, never full URL)
    Result<void> UpsertHostPolicies(const std::vector<brisk::policy::HostPolicyRow>& rows);
    Result<std::vector<brisk::policy::HostPolicyRow>> LoadHostPolicies();
    Result<void> ClearHostPolicies();

    // Persistent paired remote-control devices (tokens stored DPAPI-protected at rest)
    struct PairedDeviceRow {
        std::string device_id;      // SHA-256 hex of raw token
        std::string name;
        std::string token_dpapi;    // "dpapi:<base64>"
        int64_t paired_at_epoch_s{0};
    };
    Result<void> UpsertPairedDevice(const PairedDeviceRow& row);
    Result<std::vector<PairedDeviceRow>> LoadPairedDevices();
    Result<void> DeletePairedDevice(const std::string& device_id);

private:
    Result<void> ExecSql(const std::string& sql);
    void FinalizeCachedStatementsLocked();
    Result<void> UpsertTaskNoTxLocked(const TaskModel& task);
    Result<void> UpdateTaskProgressNoTxLocked(const TaskProgressRecord& rec);
    Result<void> DeleteSegmentsNoTxLocked(const std::string& task_id);
    Result<std::vector<Segment>> LoadSegmentsLocked(const std::string& task_id);
    Result<void> SaveSegmentsNoTxLocked(const std::string& task_id, const std::vector<Segment>& segments);
    Result<void> SaveSegmentsLocked(const std::string& task_id, const std::vector<Segment>& segments);

    mutable std::mutex m_mutex;
    sqlite3* m_db{nullptr};
    sqlite3_stmt* m_stmt_upsert_task{nullptr};
    sqlite3_stmt* m_stmt_del_segments{nullptr};
    sqlite3_stmt* m_stmt_ins_segment{nullptr};
    sqlite3_stmt* m_stmt_update_progress{nullptr};
    sqlite3_stmt* m_stmt_delete_task{nullptr};
};

} // namespace radium
