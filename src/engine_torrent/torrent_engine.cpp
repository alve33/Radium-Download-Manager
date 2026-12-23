// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — BitTorrent Engine Coordinator (libtorrent-rasterbar)
// Supports BEP 52 v2 & hybrid torrents, uTP, MSE/PE encryption, PEX, LSD, UPnP/NAT-PMP,
// IPv6, Web Seeds, persistent DHT, bounded file_pool_size, fast-resume, and IP blocklist filtering.
#include "engine_torrent/torrent_controls.hpp"
#include "engine_torrent/torrent_engine.hpp"
#include "platform/windows_integrations.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#pragma warning(push, 0)
#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/alert_types.hpp>
#include <libtorrent/bencode.hpp>
#include <libtorrent/create_torrent.hpp>
#include <libtorrent/entry.hpp>
#include <libtorrent/error_code.hpp>
#include <libtorrent/ip_filter.hpp>
#include <libtorrent/load_torrent.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/peer_info.hpp>
#include <libtorrent/read_resume_data.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/session_params.hpp>
#include <libtorrent/settings_pack.hpp>
#include <libtorrent/torrent_handle.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/torrent_status.hpp>
#include <libtorrent/version.hpp>
#include <libtorrent/write_resume_data.hpp>
#pragma warning(pop)

#include "common/logger.hpp"
#include "common/path_sanitizer.hpp"

namespace radium::torrent {

namespace {

std::filesystem::path GetTorrentStateDir() {
#ifdef _WIN32
    if (const char* local_app = std::getenv("LOCALAPPDATA")) {
        std::filesystem::path p = std::filesystem::path(local_app) / "Radium" / "torrent";
        std::error_code ec;
        std::filesystem::create_directories(p, ec);
        return p;
    }
#endif
    std::error_code ec;
    auto p = std::filesystem::temp_directory_path(ec) / "radium_torrent";
    std::filesystem::create_directories(p, ec);
    return p;
}

std::filesystem::path GetDhtStatePath() {
    return GetTorrentStateDir() / "bt_dht_state.dat";
}

std::filesystem::path GetFastResumePath(const std::filesystem::path& save_dir, const std::string& task_id) {
    return save_dir / ("." + task_id + ".fastresume");
}

bool WriteFileAtomic(const std::filesystem::path& target, const std::vector<char>& bytes) {
    std::error_code ec;
    if (target.has_parent_path()) {
        std::filesystem::create_directories(target.parent_path(), ec);
    }
    auto tmp = target;
    tmp += ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs) return false;
        if (!bytes.empty()) {
            ofs.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        }
        ofs.flush();
        if (!ofs.good()) return false;
    }
#ifdef _WIN32
    if (!MoveFileExW(tmp.wstring().c_str(), target.wstring().c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
#else
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        std::filesystem::remove(target, ec);
        ec.clear();
        std::filesystem::rename(tmp, target, ec);
    }
    return !ec;
#endif
}

std::vector<char> ReadFileBytes(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) return {};
    const auto sz = ifs.tellg();
    if (sz <= 0) return {};
    ifs.seekg(0, std::ios::beg);
    std::vector<char> buf(static_cast<size_t>(sz));
    if (!ifs.read(buf.data(), sz)) return {};
    return buf;
}

lt::ip_filter BuildIpFilter(bool allow_loopback) {
    lt::ip_filter filter;
    auto block_v4 = [&](const char* lo, const char* hi) {
        lt::error_code ec;
        auto a = lt::make_address_v4(lo, ec);
        auto b = lt::make_address_v4(hi, ec);
        if (!ec) {
            filter.add_rule(a, b, lt::ip_filter::blocked);
        }
    };
    auto block_v6 = [&](const char* lo, const char* hi) {
        lt::error_code ec;
        auto a = lt::make_address_v6(lo, ec);
        auto b = lt::make_address_v6(hi, ec);
        if (!ec) {
            filter.add_rule(a, b, lt::ip_filter::blocked);
        }
    };
    if (!allow_loopback) {
        block_v4("127.0.0.0", "127.255.255.255");
        block_v6("::1", "::1");
    }
    // Keep RFC 1918 open so Local Service Discovery (LSD) works, while blocking link-local and IPv6 private ranges.
    block_v4("169.254.0.0", "169.254.255.255");
    block_v6("::", "::");
    block_v6("fc00::", "fdff:ffff:ffff:ffff:ffff:ffff:ffff:ffff");
    block_v6("fe80::", "febf:ffff:ffff:ffff:ffff:ffff:ffff:ffff");
    for (const auto& [lo, hi] : TorrentIpBlocklist::Global().SnapshotV4Ranges()) {
        filter.add_rule(lt::address_v4(lo), lt::address_v4(hi), lt::ip_filter::blocked);
    }
    return filter;
}

std::atomic<int64_t> g_global_upload_limit_bps{0};

std::shared_ptr<const lt::torrent_info> BuildLibtorrentInfo(const TaskModel& task, const TorrentInfo& info) {
    // 1. If task.url points to an existing .torrent file on disk, read bytes via std::filesystem::path
    //    (handles Unicode paths on Windows) and load directly (preserves v2/hybrid & web seeds).
    if (!task.url.empty()) {
        std::error_code ec_fs;
        auto p = PathSanitizer::Utf8ToPath(task.url);
        if (std::filesystem::exists(p, ec_fs) && std::filesystem::is_regular_file(p, ec_fs)) {
            auto bytes = ReadFileBytes(p);
            if (!bytes.empty()) {
                lt::error_code ec;
                auto loaded = lt::load_torrent_buffer(bytes, ec, lt::load_torrent_limits{});
                if (!ec && loaded.ti && loaded.ti->is_valid()) {
                    return loaded.ti;
                }
                RADIUM_LOG_WARN("TorrentEngine", "lt::load_torrent_buffer failed for " + task.url + ": " + ec.message());
            }
        }
    }

    // 2. Synthesize a valid bencoded metainfo from in-memory TorrentInfo
    lt::entry root(lt::entry::dictionary_t);
    if (!info.announce.empty()) {
        root["announce"] = info.announce;
    }
    if (!info.announce_list.empty()) {
        lt::entry::list_type tiers;
        for (const auto& tr : info.announce_list) {
            lt::entry::list_type tier;
            tier.emplace_back(tr);
            tiers.emplace_back(std::move(tier));
        }
        root["announce-list"] = std::move(tiers);
    }

    lt::entry info_dict(lt::entry::dictionary_t);
    info_dict["name"] = info.name.empty() ? std::string("torrent_download") : info.name;
    info_dict["piece length"] = static_cast<std::int64_t>(info.piece_length);

    std::string pieces_blob;
    pieces_blob.reserve(info.pieces.size() * 20);
    for (const auto& h : info.pieces) {
        if (h.size() == 20) {
            pieces_blob.append(reinterpret_cast<const char*>(h.data()), 20);
        }
    }
    info_dict["pieces"] = std::move(pieces_blob);

    if (info.files.size() > 1) {
        lt::entry::list_type files_list;
        for (const auto& f : info.files) {
            lt::entry f_dict(lt::entry::dictionary_t);
            f_dict["length"] = static_cast<std::int64_t>(f.length);
            lt::entry::list_type path_parts;
            for (const auto& part : f.relative_path) {
                if (!part.empty() && part != ".") {
                    path_parts.emplace_back(part.string());
                }
            }
            if (path_parts.empty()) {
                path_parts.emplace_back(f.relative_path.filename().string());
            }
            f_dict["path"] = std::move(path_parts);
            files_list.emplace_back(std::move(f_dict));
        }
        info_dict["files"] = std::move(files_list);
    } else if (info.files.size() == 1) {
        info_dict["length"] = static_cast<std::int64_t>(info.files[0].length);
    } else {
        info_dict["length"] = static_cast<std::int64_t>(info.total_length);
    }

    root["info"] = std::move(info_dict);
    std::vector<char> encoded;
    lt::bencode(std::back_inserter(encoded), root);

    lt::error_code ec;
    auto loaded = lt::load_torrent_buffer(encoded, ec, lt::load_torrent_limits{});
    if (ec || !loaded.ti || !loaded.ti->is_valid()) {
        return nullptr;
    }
    return loaded.ti;
}

class LibtorrentSessionManager {
public:
    static LibtorrentSessionManager& Instance() {
        static LibtorrentSessionManager inst;
        return inst;
    }

    lt::session& Session() {
        std::lock_guard<std::mutex> lk(m_init_mu);
        if (!m_session) {
            lt::session_params params;
            auto dht_bytes = ReadFileBytes(GetDhtStatePath());
            if (!dht_bytes.empty()) {
                lt::error_code ec;
                params = lt::read_session_params(dht_bytes, lt::session::save_dht_state);
            }

            lt::settings_pack& sp = params.settings;
            sp.set_str(lt::settings_pack::user_agent,
                       std::string("Radium/") + RADIUM_VERSION_STRING + " libtorrent/" + LIBTORRENT_VERSION);
            PopulateNetworkSettingsPack(sp, m_net_settings);
            sp.set_str(lt::settings_pack::dht_bootstrap_nodes,
                       "router.bittorrent.com:6881,router.utorrent.com:6881,dht.transmissionbt.com:6881,dht.libtorrent.org:25401");
            sp.set_bool(lt::settings_pack::enable_dht, true);
            sp.set_bool(lt::settings_pack::enable_lsd, true);
            sp.set_bool(lt::settings_pack::enable_upnp, true);
            sp.set_bool(lt::settings_pack::enable_natpmp, true);
            sp.set_bool(lt::settings_pack::enable_incoming_utp, true);
            sp.set_bool(lt::settings_pack::enable_outgoing_utp, true);
            // Modern libtorrent 2.x security & privacy hardening
            sp.set_bool(lt::settings_pack::validate_https_trackers, true);
            sp.set_bool(lt::settings_pack::ssrf_mitigation, true);
            sp.set_bool(lt::settings_pack::allow_multiple_connections_per_ip, false);
            sp.set_bool(lt::settings_pack::close_redundant_connections, true);
            sp.set_bool(lt::settings_pack::strict_end_game_mode, true);
            sp.set_bool(lt::settings_pack::no_atime_storage, true);
            sp.set_int(lt::settings_pack::in_enc_policy, lt::settings_pack::pe_enabled);
            sp.set_int(lt::settings_pack::out_enc_policy, lt::settings_pack::pe_enabled);
            sp.set_int(lt::settings_pack::allowed_enc_level, lt::settings_pack::pe_both);
            // Do not prefer deprecated RC4 over stronger/standard framing when PE is enabled
            sp.set_bool(lt::settings_pack::prefer_rc4, false);
            sp.set_bool(lt::settings_pack::announce_to_all_trackers, true);
            sp.set_bool(lt::settings_pack::announce_to_all_tiers, true);
            // Explicitly bound open-file handles to avoid Windows 512-FD CRT exhaustion on >500-file torrents
            sp.set_int(lt::settings_pack::file_pool_size, 128);
            sp.set_int(lt::settings_pack::max_out_request_queue, 1500);
            sp.set_int(lt::settings_pack::active_downloads, -1);
            sp.set_int(lt::settings_pack::active_seeds, -1);
            sp.set_int(lt::settings_pack::active_limit, -1);
            sp.set_int(lt::settings_pack::active_checking, -1);
            sp.set_int(lt::settings_pack::mixed_mode_algorithm, lt::settings_pack::prefer_tcp);
            sp.set_int(lt::settings_pack::alert_mask,
                       lt::alert_category::status | lt::alert_category::error |
                       lt::alert_category::storage | lt::alert_category::tracker |
                       lt::alert_category::peer);

            m_session = std::make_unique<lt::session>(std::move(params));
            m_session->set_ip_filter(BuildIpFilter(false));
        }
        return *m_session;
    }

    void EnsureLoopbackAllowed(bool allow) {
        std::lock_guard<std::mutex> lk(m_init_mu);
        if (m_session && allow && !m_loopback_allowed) {
            m_session->set_ip_filter(BuildIpFilter(true));
            m_loopback_allowed = true;
        }
    }

    void ApplyIpFilter() {
        std::lock_guard<std::mutex> lk(m_init_mu);
        if (m_session) {
            m_session->set_ip_filter(BuildIpFilter(m_loopback_allowed));
        }
    }

    void SaveDhtState() {
        std::lock_guard<std::mutex> lk(m_init_mu);
        if (!m_session) return;
        try {
            auto params = m_session->session_state(lt::session::save_dht_state);
            auto buf = lt::write_session_params_buf(params, lt::session::save_dht_state);
            WriteFileAtomic(GetDhtStatePath(), buf);
        } catch (const std::exception&) {}
    }

    void RegisterHandle(const std::string& task_id, const lt::torrent_handle& h, const std::filesystem::path& resume_path = {}) {
        std::lock_guard<std::mutex> lk(m_reg_mu);
        m_handles[task_id] = ActiveHandleEntry{h, resume_path};
    }

    void UnregisterHandle(const std::string& task_id) {
        lt::torrent_handle h;
        {
            std::lock_guard<std::mutex> lk(m_reg_mu);
            auto it = m_handles.find(task_id);
            if (it != m_handles.end()) {
                h = it->second.handle;
                m_handles.erase(it);
            }
        }
        if (h.is_valid()) {
            std::lock_guard<std::mutex> alk(m_alert_mu);
            m_alert_inboxes.erase(h.id());
        }
    }

    struct PendingTorrentAlert {
        enum class Kind : uint8_t {
            kTrackerError,
            kTorrentError,
            kResumeSaved,
            kResumeFailed
        };
        Kind kind{Kind::kTrackerError};
        std::string error_msg;
        std::vector<char> resume_buf;
    };

    std::vector<PendingTorrentAlert> DrainAlertsFor(const lt::torrent_handle& target) {
        static constexpr size_t kMaxPendingAlertsPerHandle = 256;
        auto push_bounded = [&](uint32_t id, PendingTorrentAlert item) {
            auto& q = m_alert_inboxes[id];
            if (q.size() >= kMaxPendingAlertsPerHandle) {
                q.erase(q.begin());
            }
            q.push_back(std::move(item));
        };
        std::lock_guard<std::mutex> alk(m_alert_mu);
        if (m_session) {
            std::vector<lt::alert*> alerts;
            m_session->pop_alerts(&alerts);
            for (lt::alert* a : alerts) {
                if (auto* te = lt::alert_cast<lt::tracker_error_alert>(a)) {
                    RADIUM_LOG_WARN("TorrentEngine", std::string("Tracker error [") + te->tracker_url() + "]: " + te->error.message());
                    push_bounded(te->handle.id(),
                        PendingTorrentAlert{PendingTorrentAlert::Kind::kTrackerError, te->error.message(), {}});
                } else if (auto* se = lt::alert_cast<lt::torrent_error_alert>(a)) {
                    RADIUM_LOG_ERROR("TorrentEngine", "Torrent error: " + se->error.message());
                    push_bounded(se->handle.id(),
                        PendingTorrentAlert{PendingTorrentAlert::Kind::kTorrentError, se->error.message(), {}});
                } else if (auto* rd = lt::alert_cast<lt::save_resume_data_alert>(a)) {
                    PendingTorrentAlert item;
                    item.kind = PendingTorrentAlert::Kind::kResumeSaved;
                    item.resume_buf = lt::write_resume_data_buf(rd->params);
                    push_bounded(rd->handle.id(), std::move(item));
                } else if (auto* rf = lt::alert_cast<lt::save_resume_data_failed_alert>(a)) {
                    push_bounded(rf->handle.id(),
                        PendingTorrentAlert{PendingTorrentAlert::Kind::kResumeFailed, rf->error.message(), {}});
                }
            }
        }
        std::vector<PendingTorrentAlert> out;
        auto it = m_alert_inboxes.find(target.id());
        if (it != m_alert_inboxes.end()) {
            out = std::move(it->second);
            m_alert_inboxes.erase(it);
        }
        return out;
    }

    struct TaskLimitOverrides {
        int max_connections{0};   // 0 = not overridden (use default/priority)
        int upload_limit{-1};     // -1 = not overridden
        int download_limit{-1};   // -1 = not overridden
    };

    lt::torrent_handle SetTaskLimitOverrides(
        const std::string& task_id,
        int max_connections,
        int upload_limit_bps,
        int download_limit_bps) {
        std::lock_guard<std::mutex> lk(m_reg_mu);
        auto it = m_handles.find(task_id);
        if (it == m_handles.end()) return lt::torrent_handle{};
        it->second.max_connections_override = max_connections > 0 ? max_connections : 0;
        it->second.upload_limit_override = upload_limit_bps > 0 ? upload_limit_bps : -1;
        it->second.download_limit_override = download_limit_bps > 0 ? download_limit_bps : -1;
        return it->second.handle;
    }

    TaskLimitOverrides GetTaskLimitOverrides(const std::string& task_id) const {
        std::lock_guard<std::mutex> lk(m_reg_mu);
        auto it = m_handles.find(task_id);
        if (it == m_handles.end()) return {};
        return TaskLimitOverrides{
            it->second.max_connections_override,
            it->second.upload_limit_override,
            it->second.download_limit_override
        };
    }

    lt::torrent_handle FindHandle(const std::string& task_id) {
        std::lock_guard<std::mutex> lk(m_reg_mu);
        auto it = m_handles.find(task_id);
        return (it != m_handles.end()) ? it->second.handle : lt::torrent_handle{};
    }

    std::optional<std::filesystem::path> FindResumePath(const lt::torrent_handle& h) {
        std::lock_guard<std::mutex> lk(m_reg_mu);
        for (const auto& [_, entry] : m_handles) {
            if (entry.handle == h && !entry.resume_path.empty()) {
                return entry.resume_path;
            }
        }
        return std::nullopt;
    }

    void ApplyNetworkSettings(const TorrentSessionSettings& settings) {
        std::lock_guard<std::mutex> lk(m_init_mu);
        m_net_settings = settings;
        if (!m_session) return;
        lt::settings_pack sp;
        PopulateNetworkSettingsPack(sp, m_net_settings);
        m_session->apply_settings(std::move(sp));
    }

    void ApplyGlobalUploadLimit(int ul_bps) {
        std::lock_guard<std::mutex> lk(m_init_mu);
        if (!m_session) return;
        m_last_global_ul = ul_bps;
        lt::settings_pack sp;
        sp.set_int(lt::settings_pack::upload_rate_limit, ul_bps > 0 ? ul_bps : 0);
        m_session->apply_settings(std::move(sp));
    }

    void SetGlobalRateLimits(int dl_bps, int ul_bps) {
        std::lock_guard<std::mutex> lk(m_init_mu);
        if (!m_session) return;
        if (dl_bps == m_last_global_dl && ul_bps == m_last_global_ul) return;
        m_last_global_dl = dl_bps;
        m_last_global_ul = ul_bps;
        lt::settings_pack sp;
        sp.set_int(lt::settings_pack::download_rate_limit, dl_bps > 0 ? dl_bps : 0);
        sp.set_int(lt::settings_pack::upload_rate_limit, ul_bps > 0 ? ul_bps : 0);
        m_session->apply_settings(std::move(sp));
    }

    void Shutdown() {
        std::unique_ptr<lt::session> ses_to_close;
        std::map<std::string, ActiveHandleEntry> handles_copy;
        {
            std::lock_guard<std::mutex> lk(m_init_mu);
            if (!m_session) return;
            {
                std::lock_guard<std::mutex> rlk(m_reg_mu);
                handles_copy = m_handles;
                m_handles.clear();
            }
            m_session->pause();

            int outstanding = 0;
            for (const auto& [tid, entry] : handles_copy) {
                if (entry.handle.is_valid() && !entry.resume_path.empty()) {
                    entry.handle.save_resume_data(lt::torrent_handle::save_info_dict);
                    ++outstanding;
                }
            }
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            while (outstanding > 0 && std::chrono::steady_clock::now() < deadline) {
                std::lock_guard<std::mutex> alk(m_alert_mu);
                std::vector<lt::alert*> alerts;
                m_session->pop_alerts(&alerts);
                for (lt::alert* a : alerts) {
                    if (auto* rd = lt::alert_cast<lt::save_resume_data_alert>(a)) {
                        for (const auto& [tid, entry] : handles_copy) {
                            if (entry.handle == rd->handle && !entry.resume_path.empty()) {
                                WriteFileAtomic(entry.resume_path, lt::write_resume_data_buf(rd->params));
                            }
                        }
                        --outstanding;
                    } else if (lt::alert_cast<lt::save_resume_data_failed_alert>(a)) {
                        --outstanding;
                    }
                }
                if (outstanding > 0) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
            }

            try {
                auto params = m_session->session_state(lt::session::save_dht_state);
                auto buf = lt::write_session_params_buf(params, lt::session::save_dht_state);
                WriteFileAtomic(GetDhtStatePath(), buf);
            } catch (const std::exception&) {}

            m_session->abort();
            ses_to_close = std::move(m_session);
        }
        ses_to_close.reset();
    }

    std::mutex& AlertMutex() { return m_alert_mu; }

private:
    struct ActiveHandleEntry {
        lt::torrent_handle handle;
        std::filesystem::path resume_path;
        int max_connections_override{0};
        int upload_limit_override{-1};
        int download_limit_override{-1};
    };

    LibtorrentSessionManager() = default;
    ~LibtorrentSessionManager() {
        Shutdown();
    }

    std::mutex m_init_mu;
    mutable std::mutex m_reg_mu;
    std::mutex m_alert_mu;
    std::unique_ptr<lt::session> m_session;
    std::map<std::string, ActiveHandleEntry> m_handles;
    std::map<uint32_t, std::vector<PendingTorrentAlert>> m_alert_inboxes;
    static void PopulateNetworkSettingsPack(lt::settings_pack& sp, const TorrentSessionSettings& s) {
        const std::string port_str = std::to_string(s.listen_port);
        if (!s.outgoing_interface.empty()) {
            sp.set_str(lt::settings_pack::outgoing_interfaces, s.outgoing_interface);
            sp.set_str(lt::settings_pack::listen_interfaces, s.outgoing_interface + ":" + port_str);
        } else {
            sp.set_str(lt::settings_pack::listen_interfaces, "0.0.0.0:" + port_str + ",[::]:" + port_str);
        }
        std::string ptype = s.proxy_type;
        for (char& c : ptype) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const bool has_host = !s.proxy_hostname.empty();
        bool proxy_active = false;
        if (has_host && ptype == "socks5") {
            sp.set_int(lt::settings_pack::proxy_type,
                       s.proxy_username.empty() ? lt::settings_pack::socks5 : lt::settings_pack::socks5_pw);
            proxy_active = true;
        } else if (has_host && ptype == "http") {
            sp.set_int(lt::settings_pack::proxy_type,
                       s.proxy_username.empty() ? lt::settings_pack::http : lt::settings_pack::http_pw);
            proxy_active = true;
        } else {
            sp.set_int(lt::settings_pack::proxy_type, lt::settings_pack::none);
        }
        if (proxy_active) {
            sp.set_str(lt::settings_pack::proxy_hostname, s.proxy_hostname);
            sp.set_int(lt::settings_pack::proxy_port, static_cast<int>(s.proxy_port > 0 ? s.proxy_port : 1080));
            sp.set_str(lt::settings_pack::proxy_username, s.proxy_username);
            sp.set_str(lt::settings_pack::proxy_password, s.proxy_password);
            sp.set_bool(lt::settings_pack::proxy_peer_connections, true);
            sp.set_bool(lt::settings_pack::proxy_tracker_connections, true);
            sp.set_bool(lt::settings_pack::proxy_hostnames, true);
            sp.set_bool(lt::settings_pack::anonymous_mode, s.anonymous_mode);
        } else {
            sp.set_str(lt::settings_pack::proxy_hostname, "");
            sp.set_int(lt::settings_pack::proxy_port, 0);
            sp.set_str(lt::settings_pack::proxy_username, "");
            sp.set_str(lt::settings_pack::proxy_password, "");
            sp.set_bool(lt::settings_pack::anonymous_mode, false);
        }
    }

    TorrentSessionSettings m_net_settings;
    bool m_loopback_allowed{false};
    int m_last_global_dl{-1};
    int m_last_global_ul{-1};
};

} // namespace

Result<void> TorrentEngine::ExecuteTorrentDownload(
    TaskModel& task,
    TorrentInfo& torrent_info,
    std::atomic<bool>& pause_requested,
    std::atomic<bool>& cancel_requested,
    std::atomic<uint64_t>& speed_limit_bps,
    TorrentProgressCallback on_progress,
    std::shared_ptr<brisk::TokenBucketLimiter> global_limiter,
    std::atomic<uint64_t>* global_speed_limit_bps,
    uint32_t max_peers,
    bool seed_after_completion,
    double max_seed_ratio,
    uint32_t max_seed_time_sec,
    TorrentMetadataSelectionCallback on_metadata,
    bool sequential_download,
    std::atomic<int>* task_priority,
    std::atomic<uint64_t>* priority_speed_limit_bps,
    int magnet_metadata_timeout_sec,
    bool skip_hash_check,
    bool first_last_piece_priority,
    int content_layout) {

    // Wire global_limiter, task_priority, and upload/download limits directly into libtorrent
    auto compute_priority_connections = [&](uint32_t base_peers) -> int {
        const int prio = task_priority
            ? task_priority->load(std::memory_order_relaxed)
            : static_cast<int>(task.priority);
        if (prio == static_cast<int>(TaskPriority::kHigh)) {
            return static_cast<int>(std::max<uint32_t>(16u, (base_peers * 3u) / 2u));
        }
        if (prio == static_cast<int>(TaskPriority::kLow)) {
            return static_cast<int>(std::max<uint32_t>(4u, base_peers / 2u));
        }
        return static_cast<int>(std::max<uint32_t>(8u, base_peers));
    };

    // 1. Pre-flight validation for non-magnet torrents
    if (!torrent_info.is_magnet) {
        const bool missing_pieces = !torrent_info.is_v2_only && torrent_info.num_pieces() == 0;
        if (torrent_info.total_length == 0 || missing_pieces || torrent_info.piece_length == 0) {
            task.state = TaskState::kFailed;
            task.error_code = "ERR_TORRENT_MALFORMED";
            task.error_message = "Invalid torrent metainfo: zero length or zero pieces";
            task.status_detail = "Failed: Invalid metainfo";
            task.downloaded_bytes = 0;
            task.completed_segments = 0;
            RADIUM_LOG_ERROR("TorrentEngine", "Malformed metainfo for task " + task.task_id);
            return Result<void>::Err("ERR_TORRENT_MALFORMED", task.error_message);
        }
        if (!torrent_info.has_selected_files()) {
            task.state = TaskState::kFailed;
            task.error_code = "ERR_TORRENT_NO_FILES_SELECTED";
            task.error_message = "At least one torrent file must be selected";
            task.status_detail = "Failed: No files selected";
            return Result<void>::Err(task.error_code, task.error_message);
        }
    }

    auto& mgr = LibtorrentSessionManager::Instance();
    lt::session& ses = mgr.Session();

    const bool uses_loopback_tracker =
        (task.url.find("127.0.0.1") != std::string::npos ||
         torrent_info.announce.find("127.0.0.1") != std::string::npos ||
         std::any_of(torrent_info.announce_list.begin(), torrent_info.announce_list.end(),
                     [](const std::string& t) { return t.find("127.0.0.1") != std::string::npos; }));
    if (uses_loopback_tracker) {
        mgr.EnsureLoopbackAllowed(true);
    }

    std::filesystem::path save_dir = PathSanitizer::Utf8ToPath(task.save_dir.empty() ? "." : task.save_dir);
    if (content_layout == 1 && !torrent_info.name.empty()) {
        const auto safe_folder = PathSanitizer::Utf8ToPath(PathSanitizer::SanitizeFileName(torrent_info.name));
        if (!safe_folder.empty() && save_dir.filename() != safe_folder) {
            save_dir /= safe_folder;
        }
    }
    std::error_code ec_dir;
    std::filesystem::create_directories(save_dir, ec_dir);

    lt::add_torrent_params atp;
    atp.save_path = PathSanitizer::PathToUtf8(save_dir);
    if (sequential_download) {
        atp.flags |= lt::torrent_flags::sequential_download;
    }
    if (skip_hash_check) {
        atp.flags |= lt::torrent_flags::seed_mode;
    }

    // Load fast-resume if present
    const auto resume_path = GetFastResumePath(save_dir, task.task_id);
    if (uses_loopback_tracker) {
        atp.flags |= lt::torrent_flags::disable_dht;
    }
    if (std::filesystem::exists(resume_path, ec_dir)) {
        auto resume_bytes = ReadFileBytes(resume_path);
        if (!resume_bytes.empty()) {
            lt::error_code ec_res;
            lt::add_torrent_params loaded = lt::read_resume_data(resume_bytes, ec_res);
            if (!ec_res) {
                atp = std::move(loaded);
                atp.save_path = PathSanitizer::PathToUtf8(save_dir);
            }
        }
    }

    if (torrent_info.is_magnet) {
        lt::error_code ec_mag;
        lt::add_torrent_params mag_atp = lt::parse_magnet_uri(task.url, ec_mag);
        if (ec_mag) {
            task.state = TaskState::kFailed;
            task.error_code = "ERR_MAGNET_METADATA_UNSUPPORTED";
            task.error_message = "Failed to parse magnet URI: " + ec_mag.message();
            task.status_detail = "Failed: Invalid magnet URI";
            return Result<void>::Err("ERR_MAGNET_METADATA_UNSUPPORTED", task.error_message);
        }
        atp.info_hashes = mag_atp.info_hashes;
        atp.name = mag_atp.name;
        for (auto& tr : mag_atp.trackers) {
            if (std::find(atp.trackers.begin(), atp.trackers.end(), tr) == atp.trackers.end()) {
                atp.trackers.push_back(std::move(tr));
            }
        }
        for (const auto& tr : torrent_info.announce_list) {
            if (std::find(atp.trackers.begin(), atp.trackers.end(), tr) == atp.trackers.end()) {
                atp.trackers.push_back(tr);
            }
        }
    } else {
        auto ti = BuildLibtorrentInfo(task, torrent_info);
        if (!ti) {
            task.state = TaskState::kFailed;
            task.error_code = "ERR_TORRENT_MALFORMED";
            task.error_message = "Failed to build libtorrent metainfo";
            task.status_detail = "Failed: Invalid metainfo";
            return Result<void>::Err("ERR_TORRENT_MALFORMED", task.error_message);
        }
        atp.ti = ti;
        if (!torrent_info.files.empty()) {
            atp.file_priorities.resize(static_cast<size_t>(ti->num_files()), lt::default_priority);
            for (size_t i = 0; i < std::min(torrent_info.files.size(), atp.file_priorities.size()); ++i) {
                if (!torrent_info.files[i].selected) {
                    atp.file_priorities[i] = lt::dont_download;
                } else {
                    const uint8_t raw_p = torrent_info.files[i].priority;
                    atp.file_priorities[i] = (raw_p >= 1 && raw_p <= 7)
                        ? static_cast<lt::download_priority_t>(raw_p)
                        : lt::default_priority;
                }
            }
        }
        if (content_layout == 2 && ti->num_files() > 1) {
            const auto& fs = ti->layout();
            for (int i = 0; i < fs.num_files(); ++i) {
                const lt::file_index_t fi(i);
                const std::string flat = TorrentEngine::FlattenTorrentFilePath(fs.file_path(fi));
                if (!flat.empty()) {
                    atp.renamed_files[fi] = flat;
                }
            }
        }
    }

    lt::error_code ec_add;
    lt::torrent_handle handle = ses.add_torrent(std::move(atp), ec_add);
    if (ec_add || !handle.is_valid()) {
        task.state = TaskState::kFailed;
        task.error_code = "ERR_TORRENT_MALFORMED";
        task.error_message = "libtorrent add_torrent failed: " + ec_add.message();
        task.status_detail = "Failed: " + task.error_message;
        return Result<void>::Err(task.error_code, task.error_message);
    }

    handle.set_max_connections(compute_priority_connections(max_peers));
    mgr.RegisterHandle(task.task_id, handle, resume_path);
    if (first_last_piece_priority && !torrent_info.is_magnet) {
        (void)SetFirstLastPiecePriority(task.task_id, true);
    }

    auto cleanup_handle = [&](bool remove_files) {
        mgr.UnregisterHandle(task.task_id);
        if (handle.is_valid()) {
            ses.remove_torrent(handle, remove_files ? lt::session::delete_files : lt::remove_flags_t{});
        }
    };

    // 2. Magnet metadata wait
    if (torrent_info.is_magnet && !handle.status().has_metadata) {
        task.state = TaskState::kDownloading;
        task.status_detail = "Fetching magnet metadata (DHT / PEX / Trackers)...";
        const auto meta_start = std::chrono::steady_clock::now();

        while (!handle.status().has_metadata) {
            if (pause_requested.load() || cancel_requested.load()) {
                cleanup_handle(false);
                task.state = cancel_requested.load() ? TaskState::kCanceled : TaskState::kPaused;
                task.pause_reason = cancel_requested.load() ? PauseReason::kNone : PauseReason::kUser;
                return Result<void>::Err("ERR_CANCELED", "Magnet metadata fetch interrupted");
            }
            for (const auto& ev : mgr.DrainAlertsFor(handle)) {
                if (ev.kind == LibtorrentSessionManager::PendingTorrentAlert::Kind::kTorrentError) {
                    cleanup_handle(false);
                    task.state = TaskState::kFailed;
                    task.error_code = "ERR_STORAGE_WRITE";
                    task.error_message = ev.error_msg;
                    return Result<void>::Err(task.error_code, task.error_message);
                }
            }
            const auto meta_elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::steady_clock::now() - meta_start).count();
            if (meta_elapsed > 0) {
                task.status_detail = "Fetching metadata (" + std::to_string(meta_elapsed) + "s)";
            }
            if (magnet_metadata_timeout_sec > 0) {
                if (meta_elapsed >= magnet_metadata_timeout_sec) {
                    cleanup_handle(true);
                    task.state = TaskState::kFailed;
                    task.error_code = "ERR_MAGNET_METADATA_UNSUPPORTED";
                    task.error_message = "Failed to retrieve magnet metainfo from available peers or DHT";
                    task.status_detail = "Failed: Magnet metadata retrieval timed out after " +
                                         std::to_string(meta_elapsed) + "s";
                    return Result<void>::Err("ERR_MAGNET_METADATA_UNSUPPORTED", task.error_message);
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        auto ti_ptr = handle.torrent_file();
        if (ti_ptr && ti_ptr->is_valid()) {
            torrent_info.name = ti_ptr->name();
            torrent_info.total_length = static_cast<uint64_t>(ti_ptr->total_size());
            torrent_info.piece_length = static_cast<uint64_t>(ti_ptr->piece_length());
            torrent_info.is_v2_only = !ti_ptr->info_hashes().has_v1() && ti_ptr->info_hashes().has_v2();
            if (!torrent_info.is_v2_only) {
                torrent_info.pieces.assign(static_cast<size_t>(ti_ptr->num_pieces()), std::vector<uint8_t>(20, 0));
            }
            torrent_info.files.clear();
            const auto& fs = ti_ptr->layout();
            for (int i = 0; i < fs.num_files(); ++i) {
                TorrentFileEntry fe;
                fe.relative_path = fs.file_path(lt::file_index_t(i));
                fe.length = static_cast<uint64_t>(fs.file_size(lt::file_index_t(i)));
                fe.offset_in_torrent = static_cast<uint64_t>(fs.file_offset(lt::file_index_t(i)));
                fe.selected = true;
                torrent_info.files.push_back(std::move(fe));
            }
            if (!task.part_path.empty()) {
                try {
                    const auto info_sec = ti_ptr->info_section();
                    if (!info_sec.empty()) {
                        std::vector<char> meta_buf;
                        const std::string prefix = "d4:info";
                        meta_buf.reserve(prefix.size() + static_cast<size_t>(info_sec.size()) + 1);
                        meta_buf.insert(meta_buf.end(), prefix.begin(), prefix.end());
                        meta_buf.insert(meta_buf.end(), info_sec.begin(), info_sec.end());
                        meta_buf.push_back('e');
                        WriteFileAtomic(PathSanitizer::Utf8ToPath(task.part_path), meta_buf);
                    }
                } catch (const std::exception& ex) {
                    RADIUM_LOG_WARN("TorrentEngine", std::string("Failed to cache magnet metainfo: ") + ex.what());
                }
            }
        }

        if (on_metadata) {
            auto sel_res = on_metadata(torrent_info);
            if (!sel_res.ok()) {
                cleanup_handle(false);
                task.state = TaskState::kPaused;
                task.pause_reason = PauseReason::kUser;
                task.error_code = sel_res.error->code;
                task.error_message = sel_res.error->message;
                return sel_res;
            }
            std::vector<lt::download_priority_t> prios(torrent_info.files.size(), lt::default_priority);
            task.torrent_file_paths.clear();
            task.torrent_file_selection.clear();
            for (size_t i = 0; i < torrent_info.files.size(); ++i) {
                prios[i] = torrent_info.files[i].selected ? lt::default_priority : lt::dont_download;
                task.torrent_file_paths.push_back(torrent_info.files[i].relative_path.generic_string());
                task.torrent_file_selection.push_back(torrent_info.files[i].selected ? 1 : 0);
            }
            handle.prioritize_files(prios);
        }
        if (first_last_piece_priority) {
            (void)SetFirstLastPiecePriority(task.task_id, true);
        }
    }

    uint64_t total_bytes = torrent_info.selected_bytes();
    task.total_bytes = total_bytes;
    task.total_segments = static_cast<uint32_t>(torrent_info.num_pieces());
    task.state = TaskState::kDownloading;

    bool ever_discovered_peer = false;
    bool tracker_errored = false;
    const auto dl_start = std::chrono::steady_clock::now();

    (void)global_limiter;
    auto apply_rate_limits = [&]() {
        const uint64_t g_dl = global_speed_limit_bps ? global_speed_limit_bps->load(std::memory_order_relaxed) : 0;
        const int64_t g_ul = g_global_upload_limit_bps.load(std::memory_order_relaxed);
        mgr.SetGlobalRateLimits(
            g_dl > 0 ? static_cast<int>(std::min<uint64_t>(g_dl, INT_MAX)) : 0,
            g_ul > 0 ? static_cast<int>(std::min<int64_t>(g_ul, INT_MAX)) : 0);

        const auto overrides = mgr.GetTaskLimitOverrides(task.task_id);

        uint64_t eff_dl = speed_limit_bps.load(std::memory_order_relaxed);
        if (overrides.download_limit > 0) {
            eff_dl = static_cast<uint64_t>(overrides.download_limit);
        }
        if (g_dl > 0 && (eff_dl == 0 || g_dl < eff_dl)) eff_dl = g_dl;
        if (priority_speed_limit_bps && overrides.download_limit <= 0) {
            uint64_t p = priority_speed_limit_bps->load(std::memory_order_relaxed);
            if (p > 0 && (eff_dl == 0 || p < eff_dl)) eff_dl = p;
        }
        handle.set_download_limit(eff_dl > 0 ? static_cast<int>(std::min<uint64_t>(eff_dl, INT_MAX)) : -1);

        if (overrides.upload_limit > 0) {
            int eff_ul = overrides.upload_limit;
            if (g_ul > 0 && g_ul < eff_ul) eff_ul = static_cast<int>(g_ul);
            handle.set_upload_limit(eff_ul);
        }

        const int target_conns = (overrides.max_connections > 0)
            ? overrides.max_connections
            : compute_priority_connections(max_peers);
        handle.set_max_connections(target_conns);
    };

    // 3. Download loop
    while (!pause_requested.load() && !cancel_requested.load()) {
        lt::torrent_status st = handle.status();
        apply_rate_limits();

        {
            for (const auto& ev : mgr.DrainAlertsFor(handle)) {
                if (ev.kind == LibtorrentSessionManager::PendingTorrentAlert::Kind::kTrackerError) {
                    tracker_errored = true;
                } else if (ev.kind == LibtorrentSessionManager::PendingTorrentAlert::Kind::kTorrentError) {
                    task.state = TaskState::kFailed;
                    task.error_code = "ERR_STORAGE_WRITE";
                    task.error_message = ev.error_msg;
                    cleanup_handle(false);
                    return Result<void>::Err(task.error_code, task.error_message);
                } else if (ev.kind == LibtorrentSessionManager::PendingTorrentAlert::Kind::kResumeSaved && !resume_path.empty()) {
                    WriteFileAtomic(resume_path, ev.resume_buf);
                }
            }
        }

        if (st.num_peers > 0 || st.num_seeds > 0) {
            ever_discovered_peer = true;
        }

        task.downloaded_bytes = static_cast<uint64_t>(st.total_wanted_done);
        task.total_bytes = static_cast<uint64_t>(st.total_wanted > 0 ? st.total_wanted : total_bytes);
        task.speed_bps = static_cast<uint64_t>(std::max(0, st.download_payload_rate));
        task.uploaded_bytes = static_cast<uint64_t>(st.total_payload_upload);
        task.upload_speed_bps = static_cast<uint64_t>(std::max(0, st.upload_payload_rate));
        task.completed_segments = static_cast<uint32_t>(std::max(0, st.num_pieces));
        task.status_detail = (st.state == lt::torrent_status::checking_files)
            ? "Checking existing pieces..."
            : (st.num_peers == 0
                ? "Searching for peers (DHT / PEX / Trackers)..."
                : ("Downloading (" + std::to_string(st.num_peers) + " peers)"));

        if (on_progress) {
            TorrentProgress tp;
            tp.task_id = task.task_id;
            tp.state = TaskState::kDownloading;
            tp.downloaded_bytes = task.downloaded_bytes;
            tp.received_bytes = task.downloaded_bytes;
            tp.total_bytes = task.total_bytes;
            tp.speed_bps = task.speed_bps;
            tp.uploaded_bytes = task.uploaded_bytes;
            tp.upload_speed_bps = task.upload_speed_bps;
            tp.completed_pieces = task.completed_segments;
            tp.total_pieces = task.total_segments;
            tp.status_detail = task.status_detail;
            on_progress(tp);
        }

        if (st.is_finished || st.is_seeding) {
            break;
        }

        // Real-world torrents keep searching via DHT/PEX/LSD/trackers without a 6s false-fail.
        // Only fail fast when DHT is disabled (e.g. unreachable loopback test tracker).
        const auto elapsed_s = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - dl_start).count();
        if (uses_loopback_tracker && !ever_discovered_peer && (tracker_errored || elapsed_s >= 4)) {
            cleanup_handle(false);
            task.state = TaskState::kFailed;
            task.speed_bps = 0;
            task.upload_speed_bps = 0;
            task.error_code = "ERR_TORRENT_NO_PEERS";
            task.error_message = "No BitTorrent peers available from announce trackers or DHT";
            task.status_detail = "Failed: No peers available";
            return Result<void>::Err("ERR_TORRENT_NO_PEERS", task.error_message);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }

    if (pause_requested.load() || cancel_requested.load()) {
        if (pause_requested.load()) {
            handle.save_resume_data(lt::torrent_handle::save_info_dict);
            bool saved_or_failed = false;
            const auto save_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            while (!saved_or_failed && std::chrono::steady_clock::now() < save_deadline) {
                for (const auto& ev : mgr.DrainAlertsFor(handle)) {
                    if (ev.kind == LibtorrentSessionManager::PendingTorrentAlert::Kind::kResumeSaved) {
                        WriteFileAtomic(resume_path, ev.resume_buf);
                        saved_or_failed = true;
                    } else if (ev.kind == LibtorrentSessionManager::PendingTorrentAlert::Kind::kResumeFailed) {
                        saved_or_failed = true;
                    }
                }
                if (!saved_or_failed) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(25));
                }
            }
            task.state = TaskState::kPaused;
            task.pause_reason = PauseReason::kUser;
        } else {
            task.state = TaskState::kCanceled;
        }
        cleanup_handle(false);
        return Result<void>::Err("ERR_CANCELED", "Torrent download paused or canceled");
    }

    // 4. Optional seeding loop
    task.state = TaskState::kCompleted;
    task.downloaded_bytes = task.total_bytes;
    task.status_detail = seed_after_completion ? "Seeding to BitTorrent swarm..." : "Completed";
    if (seed_after_completion) {
        const auto seed_start = std::chrono::steady_clock::now();
        bool paused_for_metered = false;
        auto last_meter_check = std::chrono::steady_clock::now() - std::chrono::seconds(10);
        while (!pause_requested.load() && !cancel_requested.load()) {
            const auto now_seed = std::chrono::steady_clock::now();
            if (now_seed - last_meter_check >= std::chrono::seconds(5)) {
                last_meter_check = now_seed;
                const bool metered = platform::WindowsIntegrations::IsMeteredNetwork();
                if (metered && !paused_for_metered) {
                    handle.pause();
                    paused_for_metered = true;
                    task.status_detail = "Seeding paused (metered network)";
                } else if (!metered && paused_for_metered) {
                    handle.resume();
                    paused_for_metered = false;
                    task.status_detail = "Seeding to BitTorrent swarm...";
                }
            }
            lt::torrent_status st = handle.status();
            apply_rate_limits();
            task.uploaded_bytes = static_cast<uint64_t>(st.total_payload_upload);
            task.upload_speed_bps = static_cast<uint64_t>(std::max(0, st.upload_payload_rate));
            if (on_progress) {
                TorrentProgress tp;
                tp.task_id = task.task_id;
                tp.state = TaskState::kCompleted;
                tp.downloaded_bytes = task.total_bytes;
                tp.received_bytes = task.total_bytes;
                tp.total_bytes = task.total_bytes;
                tp.uploaded_bytes = task.uploaded_bytes;
                tp.upload_speed_bps = task.upload_speed_bps;
                tp.completed_pieces = task.total_segments;
                tp.total_pieces = task.total_segments;
                tp.status_detail = task.status_detail;
                on_progress(tp);
            }
            const double ratio = (task.total_bytes > 0)
                ? (static_cast<double>(task.uploaded_bytes) / static_cast<double>(task.total_bytes))
                : 0.0;
            if (max_seed_ratio > 0.0 && ratio >= max_seed_ratio) {
                task.status_detail = "Seeding complete (ratio limit reached)";
                break;
            }
            if (max_seed_time_sec > 0) {
                auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::steady_clock::now() - seed_start).count();
                if (elapsed >= max_seed_time_sec) {
                    task.status_detail = "Seeding complete (time limit reached)";
                    break;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
    }

    mgr.SaveDhtState();
    cleanup_handle(false);
    return Result<void>::Ok();
}

Result<void> TorrentEngine::AddTrackersToTask(const std::string& task_id, const std::vector<std::string>& new_trackers) {
    auto handle = LibtorrentSessionManager::Instance().FindHandle(task_id);
    if (!handle.is_valid()) {
        return Result<void>::Err("ERR_TASK_NOT_FOUND", "Torrent task is not actively downloading or seeding: " + task_id);
    }
    const auto normalized = torrent::NormalizeTrackerList(new_trackers);
    int tier = static_cast<int>(handle.trackers().size());
    for (const auto& tr : normalized) {
        lt::announce_entry ae(tr);
        ae.tier = static_cast<std::uint8_t>(std::min(tier++, 255));
        handle.add_tracker(ae);
    }
    return Result<void>::Ok();
}

Result<void> TorrentEngine::AddWebSeedsToTask(const std::string& task_id, const std::vector<std::string>& web_seeds) {
    auto handle = LibtorrentSessionManager::Instance().FindHandle(task_id);
    if (!handle.is_valid()) {
        return Result<void>::Err("ERR_TASK_NOT_FOUND", "Torrent task is not actively downloading or seeding: " + task_id);
    }
    const auto normalized = torrent::NormalizeWebSeeds(web_seeds);
    for (const auto& ws : normalized) {
        handle.add_url_seed(ws);
    }
    return Result<void>::Ok();
}

Result<TorrentSwarmDetails> TorrentEngine::GetSwarmDetails(const std::string& task_id) {
    auto handle = LibtorrentSessionManager::Instance().FindHandle(task_id);
    if (!handle.is_valid()) {
        return Result<TorrentSwarmDetails>::Err("ERR_TASK_NOT_FOUND", "Torrent task not found in active session registry");
    }
    TorrentSwarmDetails details;
    details.task_id = task_id;
    lt::torrent_status st = handle.status();
    details.sequential_mode = static_cast<bool>(st.flags & lt::torrent_flags::sequential_download);

    for (const auto& ae : handle.trackers()) {
        TrackerEndpointInfo ti;
        ti.url = ae.url;
        ti.tier = ae.tier;
        ti.status = ae.verified ? "Active" : "Announcing";
        if (!ae.endpoints.empty()) {
            uint32_t tr_seeds = 0;
            uint32_t tr_leechers = 0;
            for (const auto& ep : ae.endpoints) {
                for (lt::protocol_version ver : {lt::protocol_version::V1, lt::protocol_version::V2}) {
                    const auto& ih = ep.info_hashes[ver];
                    tr_seeds = std::max(tr_seeds, static_cast<uint32_t>(std::max(0, ih.scrape_complete)));
                    tr_leechers = std::max(tr_leechers, static_cast<uint32_t>(std::max(0, ih.scrape_incomplete)));
                }
            }
            ti.seeders = tr_seeds;
            ti.leechers = tr_leechers;
            details.total_seeds = std::max(details.total_seeds, ti.seeders);
            details.total_leechers = std::max(details.total_leechers, ti.leechers);
        }
        details.trackers.push_back(std::move(ti));
    }
    details.total_seeds = std::max(details.total_seeds, static_cast<uint32_t>(std::max(0, st.list_seeds)));
    details.total_leechers = std::max(details.total_leechers, static_cast<uint32_t>(std::max(0, st.list_peers)));

    std::vector<lt::peer_info> peers;
    handle.get_peer_info(peers);
    for (const auto& p : peers) {
        PeerDiagnosticsInfo pi;
        const auto ep = p.remote_endpoint();
        pi.ip = ep.address().to_string();
        pi.port = ep.port();
        pi.endpoint = pi.ip + ":" + std::to_string(pi.port);
        pi.client_name = p.client;
        pi.download_bps = static_cast<uint64_t>(std::max(0, p.down_speed));
        pi.upload_bps = static_cast<uint64_t>(std::max(0, p.up_speed));
        pi.progress = static_cast<double>(p.progress);
        pi.is_choked = static_cast<bool>(p.flags & lt::peer_info::choked);
        pi.is_snubbed = static_cast<bool>(p.flags & lt::peer_info::snubbed);
        details.peers.push_back(std::move(pi));
    }
    details.active_peer_count = static_cast<uint32_t>(details.peers.size());
    return Result<TorrentSwarmDetails>::Ok(std::move(details));
}

Result<void> TorrentEngine::SetSequentialMode(const std::string& task_id, bool enable) {
    auto handle = LibtorrentSessionManager::Instance().FindHandle(task_id);
    if (!handle.is_valid()) {
        return Result<void>::Err("ERR_TASK_NOT_FOUND", "Torrent task not found in active session registry");
    }
    if (enable) {
        handle.set_flags(lt::torrent_flags::sequential_download);
    } else {
        handle.unset_flags(lt::torrent_flags::sequential_download);
    }
    return Result<void>::Ok();
}

Result<void> TorrentEngine::SetTaskLimits(
    const std::string& task_id,
    int max_connections,
    int upload_limit_bps,
    int download_limit_bps) {
    auto handle = LibtorrentSessionManager::Instance().SetTaskLimitOverrides(
        task_id, max_connections, upload_limit_bps, download_limit_bps);
    if (!handle.is_valid()) {
        return Result<void>::Err("ERR_TASK_NOT_FOUND", "Torrent task not found in active session registry");
    }
    handle.set_max_connections(max_connections > 0 ? max_connections : -1);
    handle.set_upload_limit(upload_limit_bps > 0 ? upload_limit_bps : -1);
    handle.set_download_limit(download_limit_bps > 0 ? download_limit_bps : -1);
    return Result<void>::Ok();
}

std::optional<TaskLimitOverride> TorrentEngine::GetTaskLimitOverride(const std::string& task_id) {
    auto handle = LibtorrentSessionManager::Instance().FindHandle(task_id);
    if (!handle.is_valid()) return std::nullopt;
    const auto ov = LibtorrentSessionManager::Instance().GetTaskLimitOverrides(task_id);
    return TaskLimitOverride{ov.max_connections, ov.upload_limit, ov.download_limit};
}

std::string TorrentEngine::FlattenTorrentFilePath(std::string_view file_path) {
    // Split on '/' and '\', drop empty/'.'/'..' segments for traversal safety.
    std::vector<std::string> parts;
    std::string cur;
    auto flush = [&]() {
        if (!cur.empty()) {
            if (cur != "." && cur != "..") {
                const std::string clean = PathSanitizer::SanitizeFileName(cur);
                if (!clean.empty() && clean != "." && clean != "..") {
                    parts.push_back(clean);
                }
            }
            cur.clear();
        }
    };
    for (char c : file_path) {
        if (c == '/' || c == '\\') {
            flush();
        } else {
            cur.push_back(c);
        }
    }
    flush();
    if (parts.empty()) return {};
    // Strip the leading root folder component if there are multiple segments.
    const size_t start = (parts.size() > 1) ? 1 : 0;
    std::string out;
    for (size_t i = start; i < parts.size(); ++i) {
        if (!out.empty()) out.push_back('/');
        out += parts[i];
    }
    return out;
}

Result<void> TorrentEngine::SetFirstLastPiecePriority(const std::string& task_id, bool high_priority) {
    auto handle = LibtorrentSessionManager::Instance().FindHandle(task_id);
    if (!handle.is_valid()) {
        return Result<void>::Err("ERR_TASK_NOT_FOUND", "Torrent task not found in active session registry");
    }
    auto ti = handle.torrent_file();
    if (!ti || ti->num_pieces() <= 0) {
        return Result<void>::Err("ERR_NO_METADATA", "Torrent metadata is not yet available");
    }
    const lt::download_priority_t prio = high_priority ? lt::top_priority : lt::default_priority;
    const auto& fs = ti->layout();
    const int num_files = fs.num_files();
    bool prioritized_any = false;
    for (int i = 0; i < num_files; ++i) {
        const lt::file_index_t fi(i);
        if (handle.file_priority(fi) == lt::dont_download) continue;
        const std::int64_t fsize = fs.file_size(fi);
        if (fsize <= 0) continue;
        const auto first_req = fs.map_file(fi, 0, 1);
        const auto last_req = fs.map_file(fi, fsize - 1, 1);
        if (static_cast<int>(first_req.piece) >= 0 && static_cast<int>(first_req.piece) < ti->num_pieces()) {
            handle.piece_priority(first_req.piece, prio);
            prioritized_any = true;
        }
        if (last_req.piece != first_req.piece &&
            static_cast<int>(last_req.piece) >= 0 && static_cast<int>(last_req.piece) < ti->num_pieces()) {
            handle.piece_priority(last_req.piece, prio);
            prioritized_any = true;
        }
    }
    if (!prioritized_any) {
        const int n = ti->num_pieces();
        handle.piece_priority(lt::piece_index_t{0}, prio);
        if (n > 1) {
            handle.piece_priority(lt::piece_index_t{n - 1}, prio);
        }
    }
    return Result<void>::Ok();
}

void TorrentEngine::Shutdown() {
    LibtorrentSessionManager::Instance().Shutdown();
}

// ============================================================================
// TorrentIpBlocklist (PeerGuardian P2P & eMule .dat)
// ============================================================================

namespace {

inline bool IsAsciiSpaceBl(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

inline std::string_view TrimAsciiWhitespaceBl(std::string_view sv) noexcept {
    while (!sv.empty() && IsAsciiSpaceBl(sv.front())) sv.remove_prefix(1);
    while (!sv.empty() && IsAsciiSpaceBl(sv.back())) sv.remove_suffix(1);
    return sv;
}

static bool ParseIpv4HostOrder(std::string_view s, uint32_t& out) {
    s = TrimAsciiWhitespaceBl(s);
    if (s.empty()) return false;

    uint32_t result = 0;
    size_t pos = 0;
    for (int octet = 0; octet < 4; ++octet) {
        if (pos >= s.size()) return false;
        uint32_t value = 0;
        int digits = 0;
        while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
            if (++digits > 3) return false;
            value = value * 10u + static_cast<uint32_t>(s[pos] - '0');
            ++pos;
        }
        if (digits == 0 || value > 255u) return false;
        result = (result << 8) | value;
        if (octet < 3) {
            if (pos >= s.size() || s[pos] != '.') return false;
            ++pos;
        }
    }
    if (pos != s.size()) return false;
    out = result;
    return true;
}

bool ParseRangePairBl(std::string_view range_sv, uint32_t& out_start, uint32_t& out_end) noexcept {
    const size_t dash_pos = range_sv.find('-');
    if (dash_pos == std::string_view::npos) return false;
    uint32_t start = 0;
    uint32_t end = 0;
    if (!ParseIpv4HostOrder(TrimAsciiWhitespaceBl(range_sv.substr(0, dash_pos)), start) ||
        !ParseIpv4HostOrder(TrimAsciiWhitespaceBl(range_sv.substr(dash_pos + 1)), end)) {
        return false;
    }
    if (start > end) std::swap(start, end);
    out_start = start;
    out_end = end;
    return true;
}

bool ParseUnsignedIntBl(std::string_view sv, uint32_t& out) noexcept {
    sv = TrimAsciiWhitespaceBl(sv);
    if (sv.empty()) return false;
    uint64_t value = 0;
    for (const char ch : sv) {
        if (ch < '0' || ch > '9') return false;
        value = value * 10u + static_cast<uint64_t>(ch - '0');
        if (value > std::numeric_limits<uint32_t>::max()) return false;
    }
    out = static_cast<uint32_t>(value);
    return true;
}

} // namespace

TorrentIpBlocklist& TorrentIpBlocklist::Global() {
    static TorrentIpBlocklist inst;
    return inst;
}

void TorrentIpBlocklist::Clear() {
    std::lock_guard<std::mutex> lk(m_mu);
    m_v4_ranges.clear();
}

size_t TorrentIpBlocklist::RangeCount() const {
    std::lock_guard<std::mutex> lk(m_mu);
    return m_v4_ranges.size();
}

size_t TorrentIpBlocklist::LoadFromText(const std::string& text) {
    std::vector<V4Range> parsed;
    size_t line_start = 0;
    while (line_start <= text.size()) {
        size_t line_end = text.find('\n', line_start);
        if (line_end == std::string::npos) line_end = text.size();
        const std::string_view raw_line(text.data() + line_start, line_end - line_start);
        line_start = (line_end < text.size()) ? (line_end + 1) : (text.size() + 1);

        const std::string_view line = TrimAsciiWhitespaceBl(raw_line);
        if (line.empty() || line.front() == '#' || (line.size() >= 2 && line[0] == '/' && line[1] == '/')) {
            continue;
        }

        uint32_t start = 0;
        uint32_t end = 0;
        const size_t colon_pos = line.rfind(':');
        if (colon_pos != std::string_view::npos) {
            const std::string_view candidate_range = TrimAsciiWhitespaceBl(line.substr(colon_pos + 1));
            if (ParseRangePairBl(candidate_range, start, end)) {
                parsed.push_back(V4Range{start, end});
                continue;
            }
            const size_t slash_after_colon = candidate_range.find('/');
            if (slash_after_colon != std::string_view::npos) {
                uint32_t base = 0;
                uint32_t prefix = 0;
                if (ParseIpv4HostOrder(candidate_range.substr(0, slash_after_colon), base) &&
                    ParseUnsignedIntBl(candidate_range.substr(slash_after_colon + 1), prefix) &&
                    prefix <= 32u) {
                    const uint32_t mask = (prefix == 0u) ? 0u : (~0u << (32u - prefix));
                    const uint32_t a = base & mask;
                    const uint32_t b = a | (~mask);
                    parsed.push_back(V4Range{a, b});
                    continue;
                }
            }
        }

        const size_t slash_pos = line.find('/');
        if (slash_pos != std::string_view::npos) {
            uint32_t base = 0;
            uint32_t prefix = 0;
            if (ParseIpv4HostOrder(line.substr(0, slash_pos), base) &&
                ParseUnsignedIntBl(line.substr(slash_pos + 1), prefix) &&
                prefix <= 32u) {
                const uint32_t mask = (prefix == 0u) ? 0u : (~0u << (32u - prefix));
                const uint32_t a = base & mask;
                const uint32_t b = a | (~mask);
                parsed.push_back(V4Range{a, b});
                continue;
            }
        }

        if (ParseRangePairBl(line, start, end)) {
            parsed.push_back(V4Range{start, end});
            continue;
        }

        const size_t comma1 = line.find(',');
        if (comma1 != std::string_view::npos) {
            const std::string_view range_sv = TrimAsciiWhitespaceBl(line.substr(0, comma1));
            if (!ParseRangePairBl(range_sv, start, end)) continue;
            const std::string_view rest = line.substr(comma1 + 1);
            const size_t comma2 = rest.find(',');
            const std::string_view level_sv = (comma2 != std::string_view::npos) ? rest.substr(0, comma2) : rest;
            uint32_t level = 0;
            if (!ParseUnsignedIntBl(level_sv, level) || level > 127u) continue;
            parsed.push_back(V4Range{start, end});
        }
    }

    std::vector<V4Range> merged;
    if (!parsed.empty()) {
        std::sort(parsed.begin(), parsed.end(), [](const V4Range& a, const V4Range& b) {
            return a.start != b.start ? a.start < b.start : a.end < b.end;
        });
        merged.reserve(parsed.size());
        merged.push_back(parsed.front());
        for (size_t i = 1; i < parsed.size(); ++i) {
            const V4Range& cur = parsed[i];
            V4Range& back = merged.back();
            const bool overlaps_or_adjacent =
                back.end == std::numeric_limits<uint32_t>::max() || cur.start <= back.end + 1u;
            if (overlaps_or_adjacent) {
                if (cur.end > back.end) back.end = cur.end;
            } else {
                merged.push_back(cur);
            }
        }
    }

    std::lock_guard<std::mutex> lk(m_mu);
    m_v4_ranges = std::move(merged);
    return m_v4_ranges.size();
}

void TorrentEngine::SetGlobalUploadLimitBps(int64_t bps) {
    const int64_t clamped = bps > 0 ? bps : 0;
    g_global_upload_limit_bps.store(clamped, std::memory_order_relaxed);
    LibtorrentSessionManager::Instance().ApplyGlobalUploadLimit(
        clamped > 0 ? static_cast<int>(std::min<int64_t>(clamped, INT_MAX)) : 0);
}

void TorrentEngine::ApplySessionSettings(const TorrentSessionSettings& settings) {
    LibtorrentSessionManager::Instance().ApplyNetworkSettings(settings);
}

void TorrentEngine::RefreshIpFilter() {
    LibtorrentSessionManager::Instance().ApplyIpFilter();
}

std::vector<std::pair<uint32_t, uint32_t>> TorrentIpBlocklist::SnapshotV4Ranges() const {
    std::lock_guard<std::mutex> lk(m_mu);
    std::vector<std::pair<uint32_t, uint32_t>> out;
    out.reserve(m_v4_ranges.size());
    for (const auto& r : m_v4_ranges) out.emplace_back(r.start, r.end);
    return out;
}

bool TorrentIpBlocklist::IsBlocked(const std::string& ip_str) const {
    uint32_t ip = 0;
    if (!ParseIpv4HostOrder(ip_str, ip)) return false;
    std::lock_guard<std::mutex> lk(m_mu);
    if (m_v4_ranges.empty()) return false;
    const auto it = std::upper_bound(m_v4_ranges.begin(), m_v4_ranges.end(), ip,
        [](uint32_t value, const V4Range& range) { return value < range.start; });
    if (it == m_v4_ranges.begin()) return false;
    const V4Range& candidate = *std::prev(it);
    return ip >= candidate.start && ip <= candidate.end;
}

// ============================================================================
// RssTorrentFeedParser
// ============================================================================

namespace {

static std::string ExtractXmlTagContent(const std::string& block, const std::string& tag) {
    if (tag.empty()) return {};
    const std::string open_prefix = "<" + tag;
    size_t search_pos = 0;
    while (search_pos < block.size()) {
        const size_t open_pos = block.find(open_prefix, search_pos);
        if (open_pos == std::string::npos) return {};
        const size_t after_name = open_pos + open_prefix.size();
        if (after_name >= block.size()) return {};
        const char boundary = block[after_name];
        if (boundary != '>' && boundary != '/' && !IsAsciiSpaceBl(boundary)) {
            search_pos = after_name;
            continue;
        }
        const size_t gt_pos = block.find('>', after_name);
        if (gt_pos == std::string::npos) return {};
        size_t before_gt = gt_pos;
        while (before_gt > after_name && IsAsciiSpaceBl(block[before_gt - 1])) --before_gt;
        if (before_gt > after_name && block[before_gt - 1] == '/') return {};

        const size_t content_start = gt_pos + 1;
        const std::string close_prefix = "</" + tag;
        size_t close_search = content_start;
        while (close_search < block.size()) {
            const size_t close_pos = block.find(close_prefix, close_search);
            if (close_pos == std::string::npos) return {};
            size_t close_after = close_pos + close_prefix.size();
            while (close_after < block.size() && IsAsciiSpaceBl(block[close_after])) ++close_after;
            if (close_after < block.size() && block[close_after] == '>') {
                std::string_view content(block.data() + content_start, close_pos - content_start);
                content = TrimAsciiWhitespaceBl(content);
                constexpr std::string_view kCdataStart = "<![CDATA[";
                constexpr std::string_view kCdataEnd = "]]>";
                if (content.size() >= kCdataStart.size() + kCdataEnd.size() &&
                    content.substr(0, kCdataStart.size()) == kCdataStart &&
                    content.substr(content.size() - kCdataEnd.size()) == kCdataEnd) {
                    content.remove_prefix(kCdataStart.size());
                    content.remove_suffix(kCdataEnd.size());
                    content = TrimAsciiWhitespaceBl(content);
                }
                return std::string(content);
            }
            close_search = close_pos + close_prefix.size();
        }
        return {};
    }
    return {};
}

static std::string ExtractXmlAttrValue(const std::string& tag_text, const std::string& attr) {
    std::regex re("\\b" + attr + "\\s*=\\s*[\"']([^\"']*)[\"']");
    std::smatch m;
    if (std::regex_search(tag_text, m, re)) return m[1].str();
    return "";
}

static std::string ToLowerAsciiRss(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

std::vector<RssTorrentArticle> RssTorrentFeedParser::ParseFeedXml(const std::string& xml) {
    std::vector<RssTorrentArticle> out;
    if (xml.find("<!ENTITY") != std::string::npos) {
        return out;
    }

    static const std::regex kItemRe(R"(<(?:item|entry)\b[^>]*>([\s\S]*?)</(?:item|entry)>)");
    static const std::regex kEncRe(R"(<(?:enclosure|link)\b([^>]*)/?>)");

    auto begin = std::sregex_iterator(xml.begin(), xml.end(), kItemRe);
    auto end = std::sregex_iterator();
    for (auto it = begin; it != end && out.size() < 200; ++it) {
        std::string body = (*it)[1].str();
        RssTorrentArticle art;
        art.title = ExtractXmlTagContent(body, "title");
        art.id = ExtractXmlTagContent(body, "guid");
        if (art.id.empty()) art.id = ExtractXmlTagContent(body, "id");
        art.date = ExtractXmlTagContent(body, "pubDate");
        if (art.date.empty()) art.date = ExtractXmlTagContent(body, "updated");

        std::string magnet = ExtractXmlTagContent(body, "magnetURI");
        if (!magnet.empty() && magnet.rfind("magnet:?", 0) == 0) {
            art.torrent_url = magnet;
        }
        if (art.torrent_url.empty()) {
            auto eb = std::sregex_iterator(body.begin(), body.end(), kEncRe);
            auto ee = std::sregex_iterator();
            for (auto eit = eb; eit != ee; ++eit) {
                std::string attrs = (*eit)[1].str();
                std::string u = ExtractXmlAttrValue(attrs, "url");
                if (u.empty()) u = ExtractXmlAttrValue(attrs, "href");
                std::string type = ToLowerAsciiRss(ExtractXmlAttrValue(attrs, "type"));
                std::string lu = ToLowerAsciiRss(u);
                if (type == "application/x-bittorrent" || lu.rfind("magnet:?", 0) == 0 || lu.find(".torrent") != std::string::npos) {
                    art.torrent_url = u;
                    std::string len_s = ExtractXmlAttrValue(attrs, "length");
                    if (!len_s.empty()) {
                        try { art.size_bytes = std::stoull(len_s); } catch (const std::exception&) {}
                    }
                    break;
                }
            }
        }
        if (art.torrent_url.empty()) {
            std::string link = ExtractXmlTagContent(body, "link");
            std::string ll = ToLowerAsciiRss(link);
            if (ll.rfind("magnet:?", 0) == 0 || ll.find(".torrent") != std::string::npos) {
                art.torrent_url = link;
            }
        }
        if (art.id.empty()) art.id = !art.torrent_url.empty() ? art.torrent_url : art.title;
        if (!art.title.empty() || !art.torrent_url.empty()) {
            out.push_back(std::move(art));
        }
    }
    return out;
}

std::optional<RssEpisode> RssTorrentFeedParser::ExtractEpisode(const std::string& title) {
    static const std::regex kSxE(R"((?:^|[^0-9a-zA-Z])[sS](\d{1,3})[eE](\d{1,4})(?:[^0-9]|$))");
    static const std::regex kX(R"((?:^|[^0-9a-zA-Z])(\d{1,3})[xX](\d{1,4})(?:[^0-9]|$))");
    std::smatch m;
    if (std::regex_search(title, m, kSxE) || std::regex_search(title, m, kX)) {
        try {
            return RssEpisode{
                static_cast<uint32_t>(std::stoul(m[1].str())),
                static_cast<uint32_t>(std::stoul(m[2].str()))
            };
        } catch (const std::exception&) {}
    }
    return std::nullopt;
}

bool RssTorrentFeedParser::MatchesFilter(
    const std::string& title,
    const std::string& include_words,
    const std::string& exclude_words,
    const std::string& episode_filter) {
    std::string low_title = ToLowerAsciiRss(title);
    if (!include_words.empty()) {
        std::istringstream iss(include_words);
        std::string group;
        while (iss >> group) {
            bool any_alt = false;
            std::istringstream gss(group);
            std::string alt;
            while (std::getline(gss, alt, '|')) {
                if (!alt.empty() && low_title.find(ToLowerAsciiRss(alt)) != std::string::npos) {
                    any_alt = true;
                    break;
                }
            }
            if (!any_alt) return false;
        }
    }
    if (!exclude_words.empty()) {
        std::istringstream iss(exclude_words);
        std::string word;
        while (iss >> word) {
            if (!word.empty() && low_title.find(ToLowerAsciiRss(word)) != std::string::npos) {
                return false;
            }
        }
    }
    if (!episode_filter.empty()) {
        auto ep = ExtractEpisode(title);
        if (!ep) return false;
        bool matched = false;
        std::istringstream fss(episode_filter);
        std::string clause;
        while (std::getline(fss, clause, ';')) {
            auto x = clause.find_first_of("xX");
            if (x == std::string::npos) continue;
            try {
                uint32_t s = static_cast<uint32_t>(std::stoul(clause.substr(0, x)));
                if (s != ep->season) continue;
                std::string er = clause.substr(x + 1);
                auto dash = er.find('-');
                if (dash == std::string::npos) {
                    if (ep->episode == static_cast<uint32_t>(std::stoul(er))) {
                        matched = true;
                        break;
                    }
                } else {
                    uint32_t lo = static_cast<uint32_t>(std::stoul(er.substr(0, dash)));
                    std::string hi_s = er.substr(dash + 1);
                    uint32_t hi = hi_s.empty() ? UINT32_MAX : static_cast<uint32_t>(std::stoul(hi_s));
                    if (ep->episode >= lo && ep->episode <= hi) {
                        matched = true;
                        break;
                    }
                }
            } catch (const std::exception&) {}
        }
        if (!matched) return false;
    }
    return true;
}

std::unordered_set<std::string> RssTorrentFeedParser::LoadSeenGuids(const std::filesystem::path& path) {
    std::unordered_set<std::string> out;
    std::ifstream ifs(path);
    std::string line;
    while (std::getline(ifs, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (!line.empty()) out.insert(std::move(line));
    }
    return out;
}

bool RssTorrentFeedParser::SaveSeenGuids(
    const std::filesystem::path& path,
    const std::unordered_set<std::string>& seen) {
    std::error_code ec;
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    for (const auto& g : seen) {
        ofs << g << '\n';
    }
    return ofs.good();
}

std::vector<RssTorrentArticle> RssTorrentFeedParser::FilterNewArticles(
    const std::vector<RssTorrentArticle>& articles,
    const std::string& include_words,
    const std::string& exclude_words,
    const std::string& episode_filter,
    std::unordered_set<std::string>& seen_guids) {
    std::vector<RssTorrentArticle> out;
    for (const auto& art : articles) {
        if (art.id.empty() || seen_guids.count(art.id)) continue;
        if (!MatchesFilter(art.title, include_words, exclude_words, episode_filter)) continue;
        seen_guids.insert(art.id);
        out.push_back(art);
    }
    return out;
}

} // namespace radium::torrent
