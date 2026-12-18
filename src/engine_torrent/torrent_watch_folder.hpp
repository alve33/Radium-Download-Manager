// SPDX-License-Identifier: Apache-2.0
// Torrent Watch-Folder Automation (.torrent & .magnet auto-import)
#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>

namespace radium::torrent {

class TorrentWatchFolder {
public:
    TorrentWatchFolder(
        std::filesystem::path watch_dir,
        std::function<void(const std::string&)> on_discovered,
        std::chrono::milliseconds poll_interval = std::chrono::milliseconds(2000));
    ~TorrentWatchFolder();

    TorrentWatchFolder(const TorrentWatchFolder&) = delete;
    TorrentWatchFolder& operator=(const TorrentWatchFolder&) = delete;

    // Scans watch_dir once for .torrent and .magnet files, invokes callback,
    // and moves imported files atomically into watch_dir/.imported/.
    void ScanOnce();

    void Start();
    void Stop();

private:
    std::filesystem::path m_watch_dir;
    std::function<void(const std::string&)> m_on_discovered;
    std::chrono::milliseconds m_poll_interval;
    std::atomic<bool> m_running{false};
    std::thread m_thread;
};

} // namespace radium::torrent
