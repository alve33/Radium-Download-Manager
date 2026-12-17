// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>

namespace radium {

/**
 * @brief Thread-safe continuous-time EWMA transfer speed meter.
 *
 * Adapted from misterdownloadmanager's Speed/average() (continuous-time EWMA
 * with bias correction and synchronized display tick) and ghost-downloader-3's
 * explicit start/stop/reset lifecycle, with sub-50ms coalescing to prevent
 * short-interval spikes.
 */
class TransferSpeedMeter {
public:
    using Clock = std::chrono::steady_clock;

    static constexpr double kSpeedTauSec = 3.0;
    static constexpr double kStillTimeoutSec = 5.0;
    static constexpr double kShownEverySec = 0.25;
    static constexpr auto kMinSampleInterval = std::chrono::milliseconds(50);

    static double Average(double avg, uint64_t bytes, double dt_sec, double tau_sec = kSpeedTauSec) noexcept {
        if (dt_sec <= 0.0 || tau_sec <= 0.0) {
            return avg;
        }
        const double k = 1.0 - std::exp(-dt_sec / tau_sec);
        return avg + (static_cast<double>(bytes) / dt_sec - avg) * k;
    }

    static double AverageRate(double avg, double rate_bps, double dt_sec, double tau_sec = kSpeedTauSec) noexcept {
        if (dt_sec <= 0.0 || tau_sec <= 0.0) {
            return avg;
        }
        const double k = 1.0 - std::exp(-dt_sec / tau_sec);
        return avg + (rate_bps - avg) * k;
    }

    static uint64_t ShownTick(Clock::time_point now) noexcept {
        const double secs = std::chrono::duration<double>(now.time_since_epoch()).count();
        if (secs <= 0.0 || !std::isfinite(secs)) {
            return 0;
        }
        return static_cast<uint64_t>(secs / kShownEverySec);
    }

    void Reset(uint64_t initial_bytes = 0, Clock::time_point now = Clock::now()) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_initialized = true;
        m_avg = 0.0;
        m_weight = 0.0;
        m_last_time = now;
        m_last_bytes = initial_bytes;
        m_moved_time = now;
        m_shown = 0.0;
        m_tick.reset();
    }

    uint64_t Update(uint64_t cumulative_bytes, Clock::time_point now = Clock::now()) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_initialized) {
            m_initialized = true;
            m_avg = 0.0;
            m_weight = 0.0;
            m_last_time = now;
            m_last_bytes = cumulative_bytes;
            m_moved_time = now;
            m_shown = 0.0;
            m_tick = ShownTick(now);
            return 0;
        }

        if (now < m_last_time) {
            m_last_time = now;
            m_last_bytes = cumulative_bytes;
            m_moved_time = now;
            return CurrentUnlocked();
        }

        if (cumulative_bytes < m_last_bytes) {
            // Counter rollback/reset: reseed without unsigned underflow or spike,
            // preserving the smoothed average while continuing from the new offset.
            m_last_time = now;
            m_last_bytes = cumulative_bytes;
            UpdateShownTickUnlocked(now);
            return CurrentUnlocked();
        }

        if (m_weight == 0.0 && cumulative_bytes == m_last_bytes) {
            // Wait for first byte without averaging in pre-transfer idle time.
            m_last_time = now;
            m_moved_time = now;
            return 0;
        }

        const auto elapsed = now - m_last_time;
        if (elapsed < kMinSampleInterval) {
            UpdateShownTickUnlocked(now);
            return CurrentUnlocked();
        }

        const double dt_sec = std::chrono::duration<double>(elapsed).count();
        const uint64_t delta = cumulative_bytes - m_last_bytes;
        const double k = 1.0 - std::exp(-dt_sec / kSpeedTauSec);
        m_avg = Average(m_avg, delta, dt_sec, kSpeedTauSec);
        m_weight += (1.0 - m_weight) * k;
        m_last_time = now;
        m_last_bytes = cumulative_bytes;

        if (delta > 0) {
            m_moved_time = now;
        } else if (std::chrono::duration<double>(now - m_moved_time).count() >= kStillTimeoutSec) {
            m_avg = 0.0;
            m_weight = 0.0;
            m_shown = 0.0;
            m_tick.reset();
        }

        UpdateShownTickUnlocked(now);
        return CurrentUnlocked();
    }

    uint64_t UpdateFromRate(double measured_bps, Clock::time_point now = Clock::now()) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!std::isfinite(measured_bps) || measured_bps < 0.0) {
            measured_bps = 0.0;
        }

        if (!m_initialized) {
            m_initialized = true;
            m_avg = 0.0;
            m_weight = 0.0;
            m_last_time = now;
            m_last_bytes = 0;
            m_moved_time = now;
            m_shown = 0.0;
            m_tick = ShownTick(now);
            if (measured_bps > 0.0) {
                const double dt_seed = std::chrono::duration<double>(kMinSampleInterval).count();
                const double k = 1.0 - std::exp(-dt_seed / kSpeedTauSec);
                m_avg = AverageRate(0.0, measured_bps, dt_seed, kSpeedTauSec);
                m_weight = k;
                m_shown = AverageUnlocked();
            }
            return CurrentUnlocked();
        }

        if (now < m_last_time) {
            m_last_time = now;
            m_moved_time = now;
            return CurrentUnlocked();
        }

        if (m_weight == 0.0 && measured_bps == 0.0) {
            m_last_time = now;
            m_moved_time = now;
            return 0;
        }

        const auto elapsed = now - m_last_time;
        if (elapsed < kMinSampleInterval) {
            UpdateShownTickUnlocked(now);
            return CurrentUnlocked();
        }

        const double dt_sec = std::chrono::duration<double>(elapsed).count();
        const double k = 1.0 - std::exp(-dt_sec / kSpeedTauSec);
        m_avg = AverageRate(m_avg, measured_bps, dt_sec, kSpeedTauSec);
        m_weight += (1.0 - m_weight) * k;
        m_last_time = now;

        if (measured_bps > 0.0) {
            m_moved_time = now;
        } else if (std::chrono::duration<double>(now - m_moved_time).count() >= kStillTimeoutSec) {
            m_avg = 0.0;
            m_weight = 0.0;
            m_shown = 0.0;
            m_tick.reset();
        }

        UpdateShownTickUnlocked(now);
        return CurrentUnlocked();
    }

    uint64_t Current() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return CurrentUnlocked();
    }

    double AverageBps() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return AverageUnlocked();
    }

private:
    double AverageUnlocked() const noexcept {
        if (m_weight > 0.0) {
            return m_avg / m_weight;
        }
        return 0.0;
    }

    void UpdateShownTickUnlocked(Clock::time_point now) noexcept {
        const uint64_t tick = ShownTick(now);
        const double avg_now = AverageUnlocked();
        if (!m_tick.has_value() || *m_tick != tick || (m_shown == 0.0 && avg_now > 0.0)) {
            m_tick = tick;
            m_shown = avg_now;
        }
    }

    uint64_t CurrentUnlocked() const noexcept {
        if (m_shown <= 0.0 || !std::isfinite(m_shown)) {
            return 0;
        }
        if (m_shown < 1.0) {
            return 1;
        }
        const double max_u64 = static_cast<double>(std::numeric_limits<uint64_t>::max());
        if (m_shown >= max_u64) {
            return std::numeric_limits<uint64_t>::max();
        }
        return static_cast<uint64_t>(std::llround(m_shown));
    }

    mutable std::mutex m_mutex;
    bool m_initialized{false};
    double m_avg{0.0};
    double m_weight{0.0};
    Clock::time_point m_last_time{};
    uint64_t m_last_bytes{0};
    Clock::time_point m_moved_time{};
    double m_shown{0.0};
    std::optional<uint64_t> m_tick;
};

} // namespace radium
