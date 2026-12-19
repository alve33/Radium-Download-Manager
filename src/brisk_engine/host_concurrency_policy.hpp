// SPDX-License-Identifier: Apache-2.0
// Per-host concurrency limiting and cross-download active endpoint tracking.
#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace radium::brisk::policy {

struct HostPolicyRow {
    std::string host;
    uint32_t ceiling{8};
    uint32_t peak_active{0};
    uint32_t refusal_count{0};
    uint32_t success_count{0};
    int32_t h2_ok{-1};
    int32_t range_ok{-1};
    int64_t updated_at_ms{0};
};

// Adaptive per-host concurrency limiter with LRU eviction and inactivity TTL.
class EndpointConcurrencyLimiter {
public:
    static constexpr size_t kMaxHosts = 1024;
    static constexpr uint32_t kRefusalThreshold = 2;
    static constexpr auto kInactivityTtl = std::chrono::minutes(10);

    std::optional<uint32_t> QueryLimit(const std::string& host) {
        if (host.empty()) {
            return std::nullopt;
        }

        const auto now = Clock::now();
        {
            std::shared_lock lock(m_mutex);
            const auto it = m_entries.find(host);
            if (it == m_entries.end()) {
                return QueryGlobalPersistedLimit(host);
            }
            if (!IsExpired(it->second, now)) {
                if (it->second.refusal_count >= kRefusalThreshold) {
                    return it->second.ceiling;
                }
                return std::nullopt;
            }
        }

        // Entry appeared expired under shared lock; re-check and prune under unique lock.
        std::unique_lock write_lock(m_mutex);
        const auto it = m_entries.find(host);
        if (it == m_entries.end()) {
            return std::nullopt;
        }
        const auto write_now = Clock::now();
        if (IsExpired(it->second, write_now)) {
            m_lru.erase(it->second.lru_it);
            m_entries.erase(it);
            return std::nullopt;
        }
        if (it->second.refusal_count >= kRefusalThreshold) {
            return it->second.ceiling;
        }
        return std::nullopt;
    }

    std::optional<uint32_t> NotifyConnectionRefused(const std::string& host,
                                                    uint32_t active_transfers) {
        if (host.empty()) {
            return std::nullopt;
        }

        const uint32_t clamped = std::max<uint32_t>(1, active_transfers);
        const auto now = Clock::now();

        std::unique_lock lock(m_mutex);
        HostEntry& entry = TouchOrInsertLocked(host, now);
        entry.ceiling = std::max({entry.ceiling, clamped, entry.peak_active});
        if (entry.refusal_count < UINT32_MAX) {
            ++entry.refusal_count;
        }
        entry.last_updated = now;

        const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        RecordGlobalPolicyUpdate(HostPolicyRow{
            host,
            entry.ceiling > 0 ? entry.ceiling : clamped,
            entry.peak_active,
            entry.refusal_count,
            0, -1, -1,
            now_ms
        });

        if (entry.refusal_count >= kRefusalThreshold) {
            return entry.ceiling;
        }
        return std::nullopt;
    }

    static std::vector<HostPolicyRow> ExportGlobalDirtyPolicies() {
        auto& g = GlobalState();
        std::unique_lock lock(g.mutex);
        std::vector<HostPolicyRow> out;
        out.reserve(g.dirty.size());
        for (const auto& [host, row] : g.dirty) {
            out.push_back(row);
        }
        g.dirty.clear();
        return out;
    }

    static void ImportGlobalPolicies(const std::vector<HostPolicyRow>& rows, int64_t now_epoch_ms) {
        constexpr int64_t kDayMs = 86400LL * 1000LL;
        constexpr int64_t kWeekMs = 7LL * kDayMs;
        auto& g = GlobalState();
        std::unique_lock lock(g.mutex);
        for (const auto& r : rows) {
            if (r.host.empty()) continue;
            if (r.updated_at_ms > 0 && now_epoch_ms > r.updated_at_ms &&
                (now_epoch_ms - r.updated_at_ms) > kWeekMs) {
                continue; // Drop policies older than 7 days
            }
            HostPolicyRow decayed = r;
            if (r.updated_at_ms > 0 && now_epoch_ms > r.updated_at_ms + kDayMs) {
                const int64_t days = (now_epoch_ms - r.updated_at_ms) / kDayMs;
                if (decayed.ceiling > 8u) {
                    const uint32_t drop = static_cast<uint32_t>(std::min<int64_t>(days, decayed.ceiling - 8u));
                    decayed.ceiling -= drop;
                } else if (decayed.ceiling < 8u && decayed.ceiling > 0u) {
                    const uint32_t lift = static_cast<uint32_t>(std::min<int64_t>(days, 8u - decayed.ceiling));
                    decayed.ceiling += lift;
                }
            }
            decayed.ceiling = std::clamp<uint32_t>(decayed.ceiling, 1u, 128u);
            g.loaded[decayed.host] = std::move(decayed);
        }
    }

    static std::optional<uint32_t> QueryGlobalPersistedLimit(const std::string& host) {
        if (host.empty()) return std::nullopt;
        auto& g = GlobalState();
        std::shared_lock lock(g.mutex);
        auto it = g.loaded.find(host);
        if (it == g.loaded.end()) return std::nullopt;
        if (it->second.refusal_count >= kRefusalThreshold && it->second.ceiling > 0) {
            return it->second.ceiling;
        }
        return std::nullopt;
    }

    static void ClearGlobalPolicies() {
        auto& g = GlobalState();
        std::unique_lock lock(g.mutex);
        g.loaded.clear();
        g.dirty.clear();
    }

    static void RecordGlobalPolicyUpdate(const HostPolicyRow& row) {
        if (row.host.empty()) return;
        auto& g = GlobalState();
        std::unique_lock lock(g.mutex);
        if (g.loaded.size() >= kMaxHosts && g.loaded.find(row.host) == g.loaded.end()) {
            g.loaded.erase(g.loaded.begin());
        }
        g.loaded[row.host] = row;
        g.dirty[row.host] = row;
    }

    void NotifyActiveTransfers(const std::string& host, uint32_t active_transfers) {
        if (host.empty()) {
            return;
        }

        const uint32_t clamped = std::max<uint32_t>(1, active_transfers);
        const auto now = Clock::now();

        std::unique_lock lock(m_mutex);
        HostEntry& entry = TouchOrInsertLocked(host, now);
        entry.peak_active = std::max(entry.peak_active, clamped);
        if (entry.ceiling > 0) {
            entry.ceiling = std::max(entry.ceiling, entry.peak_active);
        }
        entry.last_updated = now;
    }

private:
    using Clock = std::chrono::steady_clock;

    struct HostEntry {
        uint32_t peak_active{0};
        uint32_t ceiling{0};
        uint32_t refusal_count{0};
        Clock::time_point last_updated{};
        std::list<std::string>::iterator lru_it;
    };

    static bool IsExpired(const HostEntry& entry, Clock::time_point now) noexcept {
        return (now - entry.last_updated) > kInactivityTtl;
    }

    HostEntry& TouchOrInsertLocked(const std::string& host, Clock::time_point now) {
        auto it = m_entries.find(host);
        if (it != m_entries.end()) {
            if (IsExpired(it->second, now)) {
                it->second.peak_active = 0;
                it->second.ceiling = 0;
                it->second.refusal_count = 0;
            }
            m_lru.splice(m_lru.begin(), m_lru, it->second.lru_it);
            return it->second;
        }

        if (m_entries.size() >= kMaxHosts && !m_lru.empty()) {
            m_entries.erase(m_lru.back());
            m_lru.pop_back();
        }

        m_lru.push_front(host);
        HostEntry entry;
        entry.last_updated = now;
        entry.lru_it = m_lru.begin();
        auto [inserted_it, _] = m_entries.emplace(host, std::move(entry));
        return inserted_it->second;
    }

    mutable std::shared_mutex m_mutex;
    std::list<std::string> m_lru;
    std::unordered_map<std::string, HostEntry> m_entries;

    struct GlobalPolicyState {
        mutable std::shared_mutex mutex;
        std::unordered_map<std::string, HostPolicyRow> loaded;
        std::unordered_map<std::string, HostPolicyRow> dirty;
    };
    static GlobalPolicyState& GlobalState() {
        static auto* s = new GlobalPolicyState();
        return *s;
    }
};

// Cross-download registry tracking active transfers per server key (host:port).
class ActiveEndpointRegistry {
private:
    struct ServerState {
        std::mutex mutex;
        std::condition_variable cv;
        uint32_t active_count{0};
        uint64_t release_seq{0};
    };

    struct RegistryState {
        std::mutex map_mutex;
        std::unordered_map<std::string, std::shared_ptr<ServerState>> servers;
    };

    static RegistryState& Instance() {
        static auto* s_registry = new RegistryState();
        return *s_registry;
    }

    static std::shared_ptr<ServerState> GetOrCreateLocked(RegistryState& reg,
                                                          const std::string& server) {
        auto it = reg.servers.find(server);
        if (it != reg.servers.end()) {
            return it->second;
        }
        auto state = std::make_shared<ServerState>();
        reg.servers.emplace(server, state);
        return state;
    }

    static void PruneIfIdle(RegistryState& reg,
                            const std::string& server,
                            const std::shared_ptr<ServerState>& state) {
        std::lock_guard<std::mutex> map_lock(reg.map_mutex);
        std::lock_guard<std::mutex> state_lock(state->mutex);
        if (state->active_count == 0) {
            auto it = reg.servers.find(server);
            if (it != reg.servers.end() && it->second == state) {
                reg.servers.erase(it);
            }
        }
    }

public:
    class TransferLease {
    public:
        TransferLease() noexcept = default;

        explicit TransferLease(const std::string& server) {
            if (server.empty()) {
                return;
            }
            auto& reg = Instance();
            std::shared_ptr<ServerState> state;
            {
                std::lock_guard<std::mutex> map_lock(reg.map_mutex);
                state = GetOrCreateLocked(reg, server);
                std::lock_guard<std::mutex> state_lock(state->mutex);
                ++state->active_count;
            }
            m_server = server;
            m_state = std::move(state);
        }

        ~TransferLease() {
            if (!m_state) {
                return;
            }
            auto& reg = Instance();
            {
                std::lock_guard<std::mutex> map_lock(reg.map_mutex);
                std::lock_guard<std::mutex> state_lock(m_state->mutex);
                if (m_state->active_count > 0) {
                    --m_state->active_count;
                }
                ++m_state->release_seq;
                if (m_state->active_count == 0) {
                    auto it = reg.servers.find(m_server);
                    if (it != reg.servers.end() && it->second == m_state) {
                        reg.servers.erase(it);
                    }
                }
            }
            m_state->cv.notify_one();
        }

        TransferLease(TransferLease&& other) noexcept
            : m_server(std::move(other.m_server)), m_state(std::move(other.m_state)) {}

        TransferLease(const TransferLease&) = delete;
        TransferLease& operator=(const TransferLease&) = delete;
        TransferLease& operator=(TransferLease&&) = delete;

    private:
        std::string m_server;
        std::shared_ptr<ServerState> m_state;
    };

    static uint32_t ActiveCount(const std::string& server) {
        if (server.empty()) {
            return 0;
        }
        auto& reg = Instance();
        std::shared_ptr<ServerState> state;
        {
            std::lock_guard<std::mutex> map_lock(reg.map_mutex);
            auto it = reg.servers.find(server);
            if (it == reg.servers.end()) {
                return 0;
            }
            state = it->second;
        }
        std::lock_guard<std::mutex> state_lock(state->mutex);
        return state->active_count;
    }

    static bool WaitForSlotRelease(const std::string& server, int timeout_ms) {
        if (server.empty() || timeout_ms <= 0) {
            return false;
        }
        auto& reg = Instance();
        std::shared_ptr<ServerState> state;
        uint64_t initial_seq = 0;

        {
            std::unique_lock<std::mutex> map_lock(reg.map_mutex);
            state = GetOrCreateLocked(reg, server);
            state->mutex.lock();
            initial_seq = state->release_seq;
        }

        bool notified = false;
        {
            std::unique_lock<std::mutex> state_lock(state->mutex, std::adopt_lock);
            notified = state->cv.wait_for(
                state_lock,
                std::chrono::milliseconds(timeout_ms),
                [&] { return state->release_seq != initial_seq; });
        }

        PruneIfIdle(reg, server, state);
        return notified;
    }
};

}  // namespace radium::brisk::policy
