// SPDX-License-Identifier: Apache-2.0
#include "engine_torrent/torrent_watch_folder.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace radium::torrent {

namespace {

std::string ToLowerExt(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string TrimUri(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) {
        s.pop_back();
    }
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) {
        ++start;
    }
    return (start > 0) ? s.substr(start) : s;
}

bool MoveIntoImported(const std::filesystem::path& src, const std::filesystem::path& dest) {
    std::error_code ec;
    std::filesystem::create_directories(dest.parent_path(), ec);
#ifdef _WIN32
    if (MoveFileExW(src.wstring().c_str(), dest.wstring().c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH | MOVEFILE_COPY_ALLOWED)) {
        return true;
    }
#endif
    std::filesystem::rename(src, dest, ec);
    return !ec;
}

} // namespace

TorrentWatchFolder::TorrentWatchFolder(
    std::filesystem::path watch_dir,
    std::function<void(const std::string&)> on_discovered,
    std::chrono::milliseconds poll_interval)
    : m_watch_dir(std::move(watch_dir)),
      m_on_discovered(std::move(on_discovered)),
      m_poll_interval(poll_interval) {}

TorrentWatchFolder::~TorrentWatchFolder() {
    Stop();
}

void TorrentWatchFolder::ScanOnce() {
    std::error_code ec;
    if (m_watch_dir.empty() || !std::filesystem::exists(m_watch_dir, ec) ||
        !std::filesystem::is_directory(m_watch_dir, ec)) {
        return;
    }

    const std::filesystem::path imported_dir = m_watch_dir / ".imported";
    for (const auto& entry : std::filesystem::directory_iterator(m_watch_dir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        const auto ext = ToLowerExt(entry.path().extension().string());
        if (ext != ".torrent" && ext != ".magnet") continue;

        std::string target;
        if (ext == ".magnet") {
            std::ifstream ifs(entry.path(), std::ios::binary);
            std::ostringstream ss;
            ss << ifs.rdbuf();
            target = TrimUri(ss.str());
            if (target.rfind("magnet:?", 0) != 0) continue;
        }

        const std::filesystem::path dest = imported_dir / entry.path().filename();
        if (!MoveIntoImported(entry.path(), dest)) {
            continue;
        }
        if (ext == ".torrent") {
            target = dest.string();
        }
        if (!target.empty() && m_on_discovered) {
            m_on_discovered(target);
        }
    }
}

void TorrentWatchFolder::Start() {
    if (m_running.exchange(true)) return;
    m_thread = std::thread([this]() {
        while (m_running.load(std::memory_order_acquire)) {
            ScanOnce();
            for (int slept = 0; slept < m_poll_interval.count() && m_running.load(std::memory_order_acquire); slept += 100) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
    });
}

void TorrentWatchFolder::Stop() {
    m_running.store(false, std::memory_order_release);
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

} // namespace radium::torrent
