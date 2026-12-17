// SPDX-License-Identifier: Apache-2.0
// Radium Infrastructure Layer — SQLite implementation of IDownloadRepository
#pragma once

#include "application/interfaces.hpp"
#include "storage/sqlite_store.hpp"

namespace radium::infrastructure {

class SqliteDownloadRepository final : public application::IDownloadRepository {
public:
    explicit SqliteDownloadRepository(SqliteStore& store) : m_store(store) {}

    Result<void> Open(const std::filesystem::path& db_path) override {
        return m_store.Open(db_path);
    }

    void Close() override {
        m_store.Close();
    }

    Result<void> UpsertTask(const TaskModel& task) override {
        return m_store.UpsertTask(task);
    }

    Result<void> UpsertTasksBatch(const std::vector<TaskModel>& tasks) override {
        return m_store.UpsertTasksBatch(tasks);
    }

    Result<std::optional<TaskModel>> GetTask(const std::string& task_id) override {
        return m_store.GetTask(task_id);
    }

    Result<std::vector<TaskModel>> ListTasks() override {
        return m_store.ListTasks();
    }

    Result<void> DeleteTask(const std::string& task_id) override {
        return m_store.DeleteTask(task_id);
    }

    Result<void> UpsertQueue(const QueueConfig& queue) override {
        return m_store.UpsertQueue(queue);
    }

    Result<std::vector<QueueConfig>> ListQueues() override {
        return m_store.ListQueues();
    }

    Result<void> SetSetting(const std::string& key, const std::string& value) override {
        return m_store.SetSetting(key, value);
    }

    Result<std::string> GetSetting(const std::string& key, const std::string& default_value) override {
        return m_store.GetSetting(key, default_value);
    }

private:
    SqliteStore& m_store;
};

} // namespace radium::infrastructure
