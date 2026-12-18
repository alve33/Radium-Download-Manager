// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Aria2 Snapshot Diff Notifier
#include "remote/aria2_notify.hpp"

#include "common/json_mini.hpp"

#include <unordered_set>

namespace radium::remote {

Aria2SeenState Aria2SeenState::FromSnapshot(const Aria2Snapshot& snap) {
    Aria2SeenState state;
    state.m_entries.reserve(snap.rows.size());
    for (const auto& r : snap.rows) {
        state.m_entries[r.gid] = Entry{r.status, r.is_bt_seeder};
    }
    return state;
}

std::vector<Aria2Notification> DiffAria2Notifications(
    const Aria2SeenState& before,
    const Aria2Snapshot& now) {
    std::vector<Aria2Notification> out;
    const auto& prev_map = before.Entries();
    std::unordered_set<std::string> seen_now;
    seen_now.reserve(now.rows.size());

    for (const auto& r : now.rows) {
        seen_now.insert(r.gid);
        auto it = prev_map.find(r.gid);
        const bool existed = (it != prev_map.end());
        const std::string& was = existed ? it->second.status : std::string();
        const bool was_seeder = existed && it->second.is_bt_seeder;

        if (r.status == "active") {
            if (was != "active") {
                out.push_back(Aria2Notification{"aria2.onDownloadStart", r.gid});
            }
            if (r.is_bt_seeder && !(existed && was == "active" && was_seeder)) {
                out.push_back(Aria2Notification{"aria2.onBtDownloadComplete", r.gid});
            }
        } else if (r.status == "paused") {
            if (was == "active" || was == "waiting") {
                out.push_back(Aria2Notification{"aria2.onDownloadPause", r.gid});
            }
        } else if (r.status == "removed") {
            if (was == "active" || was == "waiting" || was == "paused") {
                out.push_back(Aria2Notification{"aria2.onDownloadStop", r.gid});
            }
        } else if (r.status == "complete") {
            if (!existed) {
                out.push_back(Aria2Notification{"aria2.onDownloadStart", r.gid});
                out.push_back(Aria2Notification{"aria2.onDownloadComplete", r.gid});
            } else if (was != "complete") {
                out.push_back(Aria2Notification{"aria2.onDownloadComplete", r.gid});
            }
        } else if (r.status == "error") {
            if (!existed) {
                out.push_back(Aria2Notification{"aria2.onDownloadStart", r.gid});
                out.push_back(Aria2Notification{"aria2.onDownloadError", r.gid});
            } else if (was != "error") {
                out.push_back(Aria2Notification{"aria2.onDownloadError", r.gid});
            }
        }
    }

    for (const auto& [gid, entry] : prev_map) {
        if ((entry.status == "active" || entry.status == "waiting" || entry.status == "paused") &&
            seen_now.find(gid) == seen_now.end()) {
            out.push_back(Aria2Notification{"aria2.onDownloadStop", gid});
        }
    }

    return out;
}

std::string FormatAria2NotificationJson(const Aria2Notification& note) {
    json::Object event;
    event["gid"] = note.gid;
    json::Array params;
    params.push_back(json::Value(std::move(event)));

    json::Object root;
    root["jsonrpc"] = "2.0";
    root["method"] = note.method;
    root["params"] = json::Value(std::move(params));
    return json::Value(std::move(root)).dump();
}

} // namespace radium::remote
