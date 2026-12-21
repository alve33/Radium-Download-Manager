// SPDX-License-Identifier: Apache-2.0
// Radium UI Layer — Bounded background task runner with deterministic shutdown.
#pragma once

#include <atomic>
#include <cassert>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace radium::ui {

class UiTaskRunner {
public:
    explicit UiTaskRunner(size_t max_workers = 4)
        : m_max_workers(max_workers == 0 ? 1 : max_workers),
          m_alive(std::make_shared<std::atomic<bool>>(true)) {}

    ~UiTaskRunner() { RequestStopAndJoin(); }

    UiTaskRunner(const UiTaskRunner&) = delete;
    UiTaskRunner& operator=(const UiTaskRunner&) = delete;
    UiTaskRunner(UiTaskRunner&&) = delete;
    UiTaskRunner& operator=(UiTaskRunner&&) = delete;

    std::shared_ptr<std::atomic<bool>> AliveFlag() const noexcept { return m_alive; }
    bool IsStopping() const noexcept { return m_stopping.load(std::memory_order_acquire); }

    bool Post(std::function<void()> task) {
        if (!task) return false;
        std::lock_guard<std::mutex> lock(m_mu);
        if (m_stopping.load(std::memory_order_relaxed)) {
            return false;
        }
        if (m_workers.size() < m_max_workers && m_workers.size() <= m_queue.size()) {
            m_workers.emplace_back([this]() { WorkerLoop(); });
        }
        m_queue.push_back(std::move(task));
        m_cv.notify_one();
        return true;
    }

    void RequestStop() noexcept {
        m_alive->store(false, std::memory_order_release);
        {
            std::lock_guard<std::mutex> lock(m_mu);
            m_stopping.store(true, std::memory_order_release);
            m_queue.clear();
        }
        m_cv.notify_all();
    }

    void RequestStopAndJoin() noexcept {
        RequestStop();
        std::vector<std::thread> to_join;
        {
            std::lock_guard<std::mutex> lock(m_mu);
            to_join.swap(m_workers);
        }
        for (auto& t : to_join) {
            if (!t.joinable()) continue;
            if (t.get_id() == std::this_thread::get_id()) {
                // Defensive guard: never destroy a joinable std::thread (std::terminate).
                // In debug builds, assert immediately so callers never trigger self-teardown.
                assert(false && "UiTaskRunner::RequestStopAndJoin() called from a worker thread");
                t.detach();
                continue;
            }
            t.join();
        }
    }

private:
    void WorkerLoop() {
        while (true) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(m_mu);
                m_cv.wait(lock, [this]() {
                    return m_stopping.load(std::memory_order_acquire) || !m_queue.empty();
                });
                if (m_stopping.load(std::memory_order_acquire) && m_queue.empty()) {
                    return;
                }
                if (m_queue.empty()) {
                    continue;
                }
                task = std::move(m_queue.front());
                m_queue.pop_front();
            }
            if (task) {
                task();
            }
        }
    }

    size_t m_max_workers;
    std::shared_ptr<std::atomic<bool>> m_alive;
    std::atomic<bool> m_stopping{false};
    std::mutex m_mu;
    std::condition_variable m_cv;
    std::deque<std::function<void()>> m_queue;
    std::vector<std::thread> m_workers;
};

} // namespace radium::ui
