// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Aria2 Snapshot Diff Notifier
// Inspired by MDM's crates/aria2/src/notify.rs.
#pragma once

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace radium::remote {

struct Aria2RowState {
    std::string gid;
    std::string status; // "active", "waiting", "paused", "complete", "error", "removed"
    bool is_bt_seeder{false};
};

struct Aria2Snapshot {
    std::vector<Aria2RowState> rows;
};

struct Aria2Notification {
    std::string method; // e.g. "aria2.onDownloadStart"
    std::string gid;
};

class Aria2SeenState {
public:
    static Aria2SeenState FromSnapshot(const Aria2Snapshot& snap);

    struct Entry {
        std::string status;
        bool is_bt_seeder{false};
    };

    const std::unordered_map<std::string, Entry>& Entries() const noexcept { return m_entries; }

private:
    std::unordered_map<std::string, Entry> m_entries;
};

// Computes aria2 lifecycle notifications between two consecutive snapshots.
// Handles newly added tasks that finish/error within one polling interval,
// BitTorrent seeding transitions, and tasks removed while active/waiting/paused.
std::vector<Aria2Notification> DiffAria2Notifications(
    const Aria2SeenState& before,
    const Aria2Snapshot& now);

// Serializes a single aria2 JSON-RPC 2.0 WebSocket notification frame.
std::string FormatAria2NotificationJson(const Aria2Notification& note);

} // namespace radium::remote
