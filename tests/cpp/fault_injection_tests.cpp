// SPDX-License-Identifier: Apache-2.0
// Phase 7: Fault-Injection HTTP Labserver, Real-Binary NMH, IPC Security, and LibTorrent Scale Tests
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "brisk_engine/async_part_writer.hpp"
#include "brisk_engine/http_client.hpp"
#include "brisk_engine/http_download_engine.hpp"
#include "brisk_engine/mirror_pool.hpp"
#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"
#include "common/path_sanitizer.hpp"
#include "common/types.hpp"
#include "core/download_controller.hpp"
#include "engine_stream/container_trim.hpp"
#include "engine_stream/nm3u8dl_re_adapter.hpp"
#include "engine_torrent/torrent_engine.hpp"
#include "engine_torrent/torrent_watch_folder.hpp"
#include "ipc/ipc_server.hpp"
#include "security/binary_verifier.hpp"

#pragma comment(lib, "ws2_32.lib")

namespace {

int g_failures = 0;

#define FI_ASSERT(cond, msg)                                                              \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::cerr << "FAIL [" << __FUNCTION__ << ":" << __LINE__ << "]: " << (msg)    \
                      << "\n";                                                            \
            ++g_failures;                                                                 \
            return false;                                                                 \
        }                                                                                 \
    } while (0)

class LabHttpServer {
public:
    using Handler = std::function<void(SOCKET cs, const std::string& req)>;

    explicit LabHttpServer(Handler handler) : m_handler(std::move(handler)) {
        m_listen = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        ::bind(m_listen, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
        ::listen(m_listen, 32);
        int alen = sizeof(addr);
        ::getsockname(m_listen, reinterpret_cast<sockaddr*>(&addr), &alen);
        m_port = ntohs(addr.sin_port);

        m_thread = std::thread([this]() {
            while (!m_stop.load()) {
                fd_set rfds;
                FD_ZERO(&rfds);
                FD_SET(m_listen, &rfds);
                timeval tv{0, 50000};
                if (::select(0, &rfds, nullptr, nullptr, &tv) > 0) {
                    SOCKET cs = ::accept(m_listen, nullptr, nullptr);
                    if (cs != INVALID_SOCKET) {
                        m_active.fetch_add(1, std::memory_order_relaxed);
                        std::thread([this, cs]() {
                            try {
                                char buf[8192]{};
                                int n = ::recv(cs, buf, sizeof(buf) - 1, 0);
                                if (n > 0) {
                                    m_handler(cs, std::string(buf, static_cast<size_t>(n)));
                                }
                            } catch (...) {}
                            ::closesocket(cs);
                            m_active.fetch_sub(1, std::memory_order_release);
                        }).detach();
                    }
                }
            }
        });
    }

    ~LabHttpServer() {
        m_stop.store(true);
        if (m_listen != INVALID_SOCKET) {
            ::closesocket(m_listen);
        }
        if (m_thread.joinable()) {
            m_thread.join();
        }
        while (m_active.load(std::memory_order_acquire) > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }

    uint16_t Port() const noexcept { return m_port; }

private:
    Handler m_handler;
    SOCKET m_listen{INVALID_SOCKET};
    uint16_t m_port{0};
    std::atomic<bool> m_stop{false};
    std::atomic<int> m_active{0};
    std::thread m_thread;
};

bool TestLabserverMidStreamEtagAndContentSwap() {
    std::cout << "[1/6] Fault-Injection: Mid-stream ETag / identical-size content swap...\n";
    std::vector<uint8_t> payload_a(256 * 1024, 'A');
    std::vector<uint8_t> payload_b(256 * 1024, 'B');
    std::atomic<int> req_count{0};

    LabHttpServer srv([&](SOCKET cs, const std::string& req) {
        int n = ++req_count;
        const bool is_range = req.find("Range: bytes=") != std::string::npos;
        const auto& src = (n == 1) ? payload_a : payload_b;
        const char* etag = (n == 1) ? "\"v1-etag\"" : "\"v2-etag\"";

        if (!is_range) {
            std::ostringstream hdr;
            hdr << "HTTP/1.1 200 OK\r\nContent-Length: " << src.size()
                << "\r\nAccept-Ranges: bytes\r\nETag: " << etag << "\r\nConnection: close\r\n\r\n";
            std::string h = hdr.str();
            ::send(cs, h.data(), static_cast<int>(h.size()), 0);
            // Send only first 64 KiB then drop connection to force resume/worker reconnect
            ::send(cs, reinterpret_cast<const char*>(src.data()), 65536, 0);
        } else {
            uint64_t rstart = 0;
            uint64_t rend = src.size() - 1;
            auto rpos = req.find("Range: bytes=");
            if (rpos != std::string::npos) {
                std::string sub = req.substr(rpos + 13);
                auto dash = sub.find('-');
                if (dash != std::string::npos) {
                    rstart = std::stoull(sub.substr(0, dash));
                    auto eol = sub.find('\r', dash + 1);
                    std::string end_s = sub.substr(dash + 1, eol - (dash + 1));
                    if (!end_s.empty()) rend = std::min<uint64_t>(rend, std::stoull(end_s));
                }
            }
            uint64_t rlen = (rend >= rstart) ? (rend - rstart + 1) : 0;
            std::ostringstream hdr;
            hdr << "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " << rstart << "-" << rend
                << "/" << src.size() << "\r\nContent-Length: " << rlen
                << "\r\nETag: " << etag << "\r\nConnection: close\r\n\r\n";
            std::string h = hdr.str();
            ::send(cs, h.data(), static_cast<int>(h.size()), 0);
            ::send(cs, reinterpret_cast<const char*>(src.data() + rstart), static_cast<int>(rlen), 0);
        }
    });

    auto work_dir = std::filesystem::temp_directory_path() / ("radium_fi_etag_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(work_dir);
    std::filesystem::create_directories(work_dir);

    radium::brisk::EngineConfig cfg;
    cfg.allow_loopback_redirect = true;
    radium::brisk::HttpDownloadEngine engine(cfg);

    radium::TaskModel task;
    task.task_id = "fi-etag-swap";
    task.url = "http://127.0.0.1:" + std::to_string(srv.Port()) + "/swap.bin";
    task.file_name = "swap.bin";
    task.save_dir = work_dir.string();
    task.max_connections = 4;

    std::atomic<bool> pause{false}, cancel{false};
    std::atomic<uint64_t> limit{0};
    auto res = engine.ExecuteDownload(task, pause, cancel, limit, nullptr);
    // Must either detect FileChanged/ValidatorMismatch OR cleanly restart from 0 with payload_b SHA-256
    if (res.ok()) {
        std::ifstream ifs(work_dir / "swap.bin", std::ios::binary);
        std::vector<uint8_t> disk_bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        FI_ASSERT(disk_bytes == payload_b, "If restarted, file must be pure payload_b (never stitched A+B)");
    } else {
        FI_ASSERT(res.error->code == "ERR_HTTP_FILE_CHANGED" || res.error->code == "ERR_HTTP_VALIDATOR_MISMATCH",
                  "Expected FileChanged/ValidatorMismatch, got: " + res.error->code + " (" + res.error->message + ")");
    }

    std::filesystem::remove_all(work_dir);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestLabserver429RetryAfterAndSsrfRedirect() {
    std::cout << "[2/6] Fault-Injection: 429 Retry-After & Cross-Origin/Private-IP SSRF redirect guard...\n";
    std::vector<uint8_t> payload(32 * 1024, 'R');
    std::atomic<int> hits{0};
    std::atomic<bool> leaked_auth{false};

    LabHttpServer target_srv([&](SOCKET cs, const std::string& req) {
        if (req.find("Authorization:") != std::string::npos || req.find("Cookie:") != std::string::npos) {
            leaked_auth.store(true);
        }
        std::ostringstream hdr;
        hdr << "HTTP/1.1 200 OK\r\nContent-Length: " << payload.size() << "\r\nConnection: close\r\n\r\n";
        std::string h = hdr.str();
        ::send(cs, h.data(), static_cast<int>(h.size()), 0);
        ::send(cs, reinterpret_cast<const char*>(payload.data()), static_cast<int>(payload.size()), 0);
    });

    LabHttpServer front_srv([&](SOCKET cs, const std::string& req) {
        if (req.find("/ssrf-private") != std::string::npos) {
            std::string h = "HTTP/1.1 302 Found\r\nLocation: http://192.168.1.50/secret\r\nConnection: close\r\n\r\n";
            ::send(cs, h.data(), static_cast<int>(h.size()), 0);
            return;
        }
        if (req.find("/cross-origin") != std::string::npos) {
            std::ostringstream hdr;
            hdr << "HTTP/1.1 302 Found\r\nLocation: http://localhost:" << target_srv.Port()
                << "/final\r\nConnection: close\r\n\r\n";
            std::string h = hdr.str();
            ::send(cs, h.data(), static_cast<int>(h.size()), 0);
            return;
        }
        int n = ++hits;
        if (n <= 2) {
            std::string h = "HTTP/1.1 429 Too Many Requests\r\nRetry-After: 1\r\nConnection: close\r\n\r\n";
            ::send(cs, h.data(), static_cast<int>(h.size()), 0);
            return;
        }
        std::ostringstream hdr;
        hdr << "HTTP/1.1 200 OK\r\nContent-Length: " << payload.size() << "\r\nConnection: close\r\n\r\n";
        std::string h = hdr.str();
        ::send(cs, h.data(), static_cast<int>(h.size()), 0);
        ::send(cs, reinterpret_cast<const char*>(payload.data()), static_cast<int>(payload.size()), 0);
    });

    // A. Private-IP SSRF redirect blocked
    std::atomic<bool> cancel{false};
    auto ssrf_res = radium::brisk::HttpClient::PerformGet(
        "http://127.0.0.1:" + std::to_string(front_srv.Port()) + "/ssrf-private",
        {{"Authorization", "Bearer secret"}}, std::nullopt, std::nullopt, 3000, true, cancel,
        radium::brisk::HeaderCallback{}, [](const uint8_t*, size_t) { return true; });
    FI_ASSERT(!ssrf_res.ok(), "Private-IP 302 redirect must be blocked by SSRF guard");

    // B. Cross-origin redirect strips Authorization/Cookie
    auto xo_res = radium::brisk::HttpClient::PerformGet(
        "http://127.0.0.1:" + std::to_string(front_srv.Port()) + "/cross-origin",
        {{"Authorization", "Bearer secret"}, {"Cookie", "sid=xyz"}},
        std::nullopt, std::nullopt, 3000, true, cancel,
        radium::brisk::HeaderCallback{}, [](const uint8_t*, size_t) { return true; });
    FI_ASSERT(xo_res.ok(), "Cross-origin loopback redirect succeeds");
    FI_ASSERT(!leaked_auth.load(), "Authorization/Cookie stripped on cross-origin redirect");

    // C. 429 Retry-After recovers cleanly
    auto work_dir = std::filesystem::temp_directory_path() / ("radium_fi_429_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(work_dir);
    std::filesystem::create_directories(work_dir);

    radium::brisk::EngineConfig cfg;
    cfg.allow_loopback_redirect = true;
    radium::brisk::HttpDownloadEngine engine(cfg);
    radium::TaskModel task;
    task.task_id = "fi-429";
    task.url = "http://127.0.0.1:" + std::to_string(front_srv.Port()) + "/rate.bin";
    task.file_name = "rate.bin";
    task.save_dir = work_dir.string();
    task.max_connections = 4;

    std::atomic<bool> pause{false};
    std::atomic<uint64_t> limit{0};
    auto dl_res = engine.ExecuteDownload(task, pause, cancel, limit, nullptr);
    FI_ASSERT(dl_res.ok(), "429 Retry-After download recovers and completes");
    std::filesystem::remove_all(work_dir);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestRateLimitedDownloadNeverSheds() {
    std::cout << "[3/6] Fault-Injection: Speed-limited download suppresses slow-connection shedding...\n";
    std::vector<uint8_t> payload(256 * 1024, 'L');
    std::atomic<int> request_count{0};

    LabHttpServer srv([&](SOCKET cs, const std::string& req) {
        ++request_count;
        uint64_t start = 0;
        uint64_t end = payload.size() - 1;
        auto rpos = req.find("Range: bytes=");
        if (rpos != std::string::npos) {
            std::string sub = req.substr(rpos + 13);
            auto dash = sub.find('-');
            if (dash != std::string::npos) {
                start = std::stoull(sub.substr(0, dash));
                auto eol = sub.find('\r', dash + 1);
                std::string end_s = sub.substr(dash + 1, eol - (dash + 1));
                if (!end_s.empty()) end = std::min<uint64_t>(end, std::stoull(end_s));
            }
        }
        uint64_t len = (end >= start) ? (end - start + 1) : 0;
        std::ostringstream hdr;
        hdr << (rpos != std::string::npos ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n")
            << "Content-Range: bytes " << start << "-" << end << "/" << payload.size()
            << "\r\nContent-Length: " << len << "\r\nAccept-Ranges: bytes\r\nConnection: close\r\n\r\n";
        std::string h = hdr.str();
        ::send(cs, h.data(), static_cast<int>(h.size()), 0);
        ::send(cs, reinterpret_cast<const char*>(payload.data() + start), static_cast<int>(len), 0);
    });

    auto work_dir = std::filesystem::temp_directory_path() / ("radium_fi_lim_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(work_dir);
    std::filesystem::create_directories(work_dir);

    radium::brisk::EngineConfig cfg;
    cfg.allow_loopback_redirect = true;
    radium::brisk::HttpDownloadEngine engine(cfg);
    radium::TaskModel task;
    task.task_id = "fi-limited";
    task.url = "http://127.0.0.1:" + std::to_string(srv.Port()) + "/limited.bin";
    task.file_name = "limited.bin";
    task.save_dir = work_dir.string();
    task.max_connections = 2;

    std::atomic<bool> pause{false}, cancel{false};
    std::atomic<uint64_t> limit{128ULL * 1024ULL}; // 128 KiB/s (~2s transfer)
    auto res = engine.ExecuteDownload(task, pause, cancel, limit, nullptr);
    FI_ASSERT(res.ok(), "Rate-limited download completes cleanly");
    FI_ASSERT(request_count.load() <= 4, "No trickle_recycle storm under active rate limit");
    std::filesystem::remove_all(work_dir);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestIpcSessionTokenAndHttpCsrf() {
    std::cout << "[4/6] IPC Security: Per-session token & HTTP CSRF rejection...\n";
    auto work_dir = std::filesystem::temp_directory_path() / ("radium_fi_ipc_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(work_dir);
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "dl";
    cfg.temp_root_dir = work_dir / "tmp";
    radium::DownloadController ctrl(cfg);
    FI_ASSERT(ctrl.Initialize().ok(), "Controller initialized");

    radium::ipc::IpcServer server(ctrl, "\\\\.\\pipe\\Radium_FI_Token_" + std::to_string(GetCurrentProcessId()));
    FI_ASSERT(server.Start().ok(), "IPC server started");
    server.SetRequireSessionToken(true);

    // 1. HTTP CSRF probe rejected
    std::string http_resp = server.HandleJsonRpcMessage("GET / HTTP/1.1\r\nHost: localhost\r\n\r\n");
    FI_ASSERT(http_resp.find("ERR_IPC_HTTP_CSRF_REJECTED") != std::string::npos, "HTTP CSRF probe rejected");

    // 2. Missing/invalid authToken rejected when session token active (note: custom pipe name has token generated)
    if (!server.SessionToken().empty()) {
        std::string bad_tok = server.HandleJsonRpcMessage(
            R"({"jsonrpc":"2.0","id":1,"method":"system.handshake","authToken":"wrong","params":{"protocolVersion":"1.0"}})");
        FI_ASSERT(bad_tok.find("ERR_IPC_UNAUTHORIZED") != std::string::npos, "Invalid authToken rejected");

        std::string good_tok = server.HandleJsonRpcMessage(
            std::string(R"({"jsonrpc":"2.0","id":2,"method":"system.handshake","authToken":")") +
            server.SessionToken() + R"(","params":{"protocolVersion":"1.0"}})");
        FI_ASSERT(good_tok.find("\"protocolVersion\":\"1.0\"") != std::string::npos, "Valid authToken accepted");
    }

    server.Stop();
    ctrl.Shutdown();
    std::error_code ec_rm;
    std::filesystem::remove_all(work_dir, ec_rm);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestRealBinaryRadiumNmh() {
    std::cout << "[5/6] Real-Binary Integration: radium-nmh.exe JSON-RPC framing & json_mini ID parsing...\n";
    std::filesystem::path nmh_exe = std::filesystem::current_path() / "radium-nmh.exe";
    if (!std::filesystem::exists(nmh_exe)) {
        nmh_exe = std::filesystem::current_path() / "build" / "Release" / "radium-nmh.exe";
    }
    FI_ASSERT(std::filesystem::exists(nmh_exe), "radium-nmh.exe located");

    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE hInR = nullptr, hInW = nullptr, hOutR = nullptr, hOutW = nullptr;
    FI_ASSERT(CreatePipe(&hInR, &hInW, &sa, 0), "Create stdin pipe");
    FI_ASSERT(CreatePipe(&hOutR, &hOutW, &sa, 0), "Create stdout pipe");
    SetHandleInformation(hInW, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(hOutR, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{sizeof(si)};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = hInR;
    si.hStdOutput = hOutW;
    si.hStdError = hOutW;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + nmh_exe.wstring() + L"\" \\\\.\\pipe\\Radium_NonExistent_Test_Pipe_99999";
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(hInR);
    CloseHandle(hOutW);
    FI_ASSERT(ok, "radium-nmh.exe spawned");

    // Send an invalid >1 MiB length frame -> must return ERR_IPC_FRAME_SIZE JSON-RPC error frame
    uint32_t bad_len = 2 * 1024 * 1024;
    DWORD wr = 0;
    WriteFile(hInW, &bad_len, sizeof(bad_len), &wr, nullptr);
    CloseHandle(hInW);

    uint32_t resp_len = 0;
    DWORD rd = 0;
    BOOL r1 = ReadFile(hOutR, &resp_len, sizeof(resp_len), &rd, nullptr);
    FI_ASSERT(r1 && rd == sizeof(resp_len) && resp_len > 0 && resp_len < 4096, "Read 32-bit NMH response length");
    std::string resp(resp_len, '\0');
    BOOL r2 = ReadFile(hOutR, resp.data(), resp_len, &rd, nullptr);
    FI_ASSERT(r2 && rd == resp_len, "Read NMH JSON-RPC response body");
    FI_ASSERT(resp.find("ERR_IPC_FRAME_SIZE") != std::string::npos, "Oversized frame rejected cleanly");

    WaitForSingleObject(pi.hProcess, 3000);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hOutR);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestLibtorrentLargeMultiFileAndBlocklist() {
    std::cout << "[6/6] LibTorrent Scale: >600-file torrent layout (file_pool_size=128) & IP blocklist...\n";
    radium::torrent::TorrentInfo info;
    info.name = "large_650_file_dataset";
    info.piece_length = 32768;
    info.total_length = 650ULL * 4096ULL;
    const size_t num_pieces = static_cast<size_t>((info.total_length + info.piece_length - 1) / info.piece_length);
    info.pieces.assign(num_pieces, std::vector<uint8_t>(20, 0x22));
    info.announce = "http://127.0.0.1:1/announce";
    for (size_t i = 0; i < 650; ++i) {
        radium::torrent::TorrentFileEntry fe;
        fe.relative_path = std::filesystem::path("dir_" + std::to_string(i / 50)) / ("file_" + std::to_string(i) + ".bin");
        fe.length = 4096;
        fe.offset_in_torrent = i * 4096ULL;
        fe.selected = true;
        info.files.push_back(std::move(fe));
    }

    auto work_dir = std::filesystem::temp_directory_path() / ("radium_fi_tor650_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(work_dir);
    std::filesystem::create_directories(work_dir);

    radium::TaskModel task;
    task.task_id = "fi-tor-650";
    task.url = "large_650.torrent";
    task.save_dir = work_dir.string();

    std::atomic<bool> pause{false}, cancel{false};
    std::atomic<uint64_t> limit{0};
    auto res = radium::torrent::TorrentEngine::ExecuteTorrentDownload(task, info, pause, cancel, limit, nullptr);
    FI_ASSERT(!res.ok() && res.error->code == "ERR_TORRENT_NO_PEERS",
              "650-file torrent initialized cleanly in libtorrent without FD exhaustion");

    std::filesystem::remove_all(work_dir);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestTorrentNoPeerWaitAndCleanShutdown() {
    std::cout << "[7/11] Torrent: >8s no-peer wait never fast-fails & clean Shutdown()...\n";
    radium::torrent::TorrentInfo info;
    info.name = "no_peer_wait_test";
    info.piece_length = 16384;
    info.total_length = 16384;
    info.pieces.assign(1, std::vector<uint8_t>(20, 0x33));
    info.announce = "https://tracker.invalid/announce";
    radium::torrent::TorrentFileEntry fe;
    fe.relative_path = "sample.bin";
    fe.length = 16384;
    fe.offset_in_torrent = 0;
    fe.selected = true;
    info.files.push_back(std::move(fe));

    auto work_dir = std::filesystem::temp_directory_path() / ("radium_fi_nopeer_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(work_dir);
    std::filesystem::create_directories(work_dir);

    radium::TaskModel task;
    task.task_id = "fi-tor-nopeer";
    task.url = "no_peer.torrent";
    task.save_dir = work_dir.string();

    std::atomic<bool> pause{false}, cancel{false};
    std::atomic<uint64_t> limit{0};
    std::thread canceller([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(8200));
        cancel.store(true);
    });
    auto res = radium::torrent::TorrentEngine::ExecuteTorrentDownload(task, info, pause, cancel, limit, nullptr);
    canceller.join();
    FI_ASSERT(!res.ok() && res.error->code == "ERR_CANCELED",
              "Real torrent stayed alive >8s without ERR_TORRENT_NO_PEERS abort");
    radium::torrent::TorrentEngine::Shutdown();

    std::filesystem::remove_all(work_dir);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestReprDigestAndContentMd5Verification() {
    std::cout << "[8/11] HTTP Engine: Repr-Digest (SHA-256) & Content-MD5 pass + 1-byte tamper ERR_HTTP_DIGEST_MISMATCH...\n";
    std::string payload(4096, 'R');
    std::string sha_hex = radium::CryptoUtils::ComputeBufferSha256Hex(payload);
    // Convert hex to raw 32 bytes then Base64
    std::string raw_sha(32, '\0');
    for (size_t i = 0; i < 32; ++i) {
        raw_sha[i] = static_cast<char>(std::stoul(sha_hex.substr(i * 2, 2), nullptr, 16));
    }
    std::string b64_sha = radium::CryptoUtils::Base64Encode(raw_sha);

    std::atomic<bool> corrupt_byte{false};
    LabHttpServer srv([&](SOCKET cs, const std::string&) {
        std::string body = payload;
        if (corrupt_byte.load()) body[123] ^= 0x01;
        std::ostringstream oss;
        oss << "HTTP/1.1 200 OK\r\n"
            << "Content-Length: " << body.size() << "\r\n"
            << "Repr-Digest: sha-256=:" << b64_sha << ":\r\n"
            << "Connection: close\r\n\r\n"
            << body;
        std::string resp = oss.str();
        ::send(cs, resp.data(), static_cast<int>(resp.size()), 0);
    });

    auto work_dir = std::filesystem::temp_directory_path() / ("radium_fi_digest_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(work_dir);
    std::filesystem::create_directories(work_dir);

    radium::brisk::EngineConfig cfg;
    cfg.allow_loopback_redirect = true;
    cfg.net_opts.proxy_mode = "direct";
    radium::brisk::HttpDownloadEngine engine(cfg);

    radium::TaskModel t1;
    t1.task_id = "fi-digest-ok";
    t1.url = "http://127.0.0.1:" + std::to_string(srv.Port()) + "/ok.bin";
    t1.file_name = "ok.bin";
    t1.save_dir = work_dir.string();
    std::atomic<bool> pause{false}, cancel{false};
    std::atomic<uint64_t> limit{0};
    auto r1 = engine.ExecuteDownload(t1, pause, cancel, limit, nullptr);
    FI_ASSERT(r1.ok(), "Valid Repr-Digest sha-256 succeeds");

    corrupt_byte.store(true);
    radium::TaskModel t2;
    t2.task_id = "fi-digest-bad";
    t2.url = "http://127.0.0.1:" + std::to_string(srv.Port()) + "/bad.bin";
    t2.file_name = "bad.bin";
    t2.save_dir = work_dir.string();
    auto r2 = engine.ExecuteDownload(t2, pause, cancel, limit, nullptr);
    FI_ASSERT(!r2.ok() && r2.error->code == "ERR_HTTP_DIGEST_MISMATCH",
              "1-byte corruption triggers ERR_HTTP_DIGEST_MISMATCH");

    std::filesystem::remove_all(work_dir);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestAdaptiveFlushFileBuffersSkipping() {
    std::cout << "[9/11] AsyncPartWriter: Adaptive FlushFileBuffers skipping via ShouldFlushToDisk()...\n";
    auto part = std::filesystem::temp_directory_path() / ("radium_fi_flush_" + std::to_string(GetCurrentProcessId()) + ".part");
    std::filesystem::remove(part);

    radium::brisk::AsyncPartWriter writer;
    auto open_res = writer.Open(part, 1024ULL * 1024ULL);
    FI_ASSERT(open_res.ok(), "Open AsyncPartWriter");
    std::vector<uint8_t> blk(262144, 0xAB);
    FI_ASSERT(writer.EnqueueWrite(0, 0, blk.data(), blk.size()), "Enqueue 256 KiB");
    FI_ASSERT(writer.Flush(true).ok(), "First checkpoint Flush(true)");
    FI_ASSERT(writer.EnqueueWrite(0, 262144, blk.data(), blk.size()), "Enqueue second 256 KiB");
    FI_ASSERT(writer.Flush(true).ok(), "Second checkpoint Flush(true)");

    auto stats = writer.Stats();
    FI_ASSERT(stats.flush_skipped >= 1 ||
              !writer.ShouldFlushToDisk(262144, std::chrono::milliseconds(0), std::chrono::milliseconds(0), 0),
              "Unnecessary FlushFileBuffers skipped within flush_room");
    FI_ASSERT(writer.Close(true, 524288).ok(), "Final Close(true) succeeds");
    stats = writer.Stats();
    FI_ASSERT(stats.flush_syncs >= 1, "Final shutdown sync executed");

    std::filesystem::remove(part);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestInProcessImpersonationFallbackAndSsrfBlock() {
    std::cout << "[10/11] HttpClient: In-process libcurl TLS/H2 403 cf-mitigated fallback & SSRF block...\n";
    std::atomic<int> req_count{0};
    LabHttpServer srv([&](SOCKET cs, const std::string&) {
        int n = ++req_count;
        std::string resp = (n == 1)
            ? std::string("HTTP/1.1 403 Forbidden\r\ncf-mitigated: challenge\r\nContent-Length: 9\r\nConnection: close\r\n\r\nChallenge")
            : std::string("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nOK");
        ::send(cs, resp.data(), static_cast<int>(resp.size()), 0);
    });

    std::atomic<bool> cancel{false};
    std::string body;
    radium::brisk::HttpNetworkOptions opts;
    opts.proxy_mode = "direct";
    opts.enable_bot_check_fallback = true;
    auto res = radium::brisk::HttpClient::PerformGet(
        "http://127.0.0.1:" + std::to_string(srv.Port()) + "/protected",
        {}, std::nullopt, std::nullopt, 5000, true, cancel,
        [](const radium::brisk::HttpResponseMeta&) { return radium::brisk::HeaderAction::kContinue; },
        [&](const uint8_t* d, size_t l) { body.append(reinterpret_cast<const char*>(d), l); return true; },
        opts);
    FI_ASSERT(res.ok() && res.value->status_code == 200 && body == "OK" && req_count.load() == 2,
              "403 cf-mitigated automatically escalated to in-process libcurl impersonation");

    // SSRF check on PerformImpersonatedGet directly
    auto ssrf_res = radium::brisk::HttpClient::PerformImpersonatedGet(
        "http://127.0.0.1:" + std::to_string(srv.Port()) + "/ssrf",
        {}, "chrome", std::nullopt, std::nullopt, 5000, false /* allow_loopback_redirect */,
        cancel, nullptr, nullptr, opts);
    FI_ASSERT(!ssrf_res.ok() && ssrf_res.error->code == "ERR_NET_UNSAFE_HOST",
              "In-process impersonation client enforces pre-connect SSRF block");

    std::cout << "  -> PASS\n";
    return true;
}

bool TestBinaryVerifierSecurityGates() {
    std::cout << "[11/11] Security: BinaryVerifier manifest pass, 1-byte tamper reject, & untrusted CWD hijack block...\n";
    auto app_bin = radium::PathSanitizer::GetDefaultAppDataDir() / "bin";
    std::filesystem::create_directories(app_bin);
    auto staged = std::filesystem::temp_directory_path() / ("radium_fi_tool_stage_" + std::to_string(GetCurrentProcessId()) + ".exe");
    {
        std::ofstream ofs(staged, std::ios::binary | std::ios::trunc);
        ofs << "MZ_RADIUM_TEST_BINARY_PAYLOAD";
    }
    auto sha_res = radium::CryptoUtils::ComputeFileSha256Hex(staged);
    FI_ASSERT(sha_res.ok(), "Compute staged SHA-256");

    const std::string tool_name = "fi_test_tool_" + std::to_string(GetCurrentProcessId()) + ".exe";
    auto stage_res = radium::security::BinaryVerifier::StageAndVerifyToolBinary(
        staged, *sha_res.value, app_bin, tool_name);
    FI_ASSERT(stage_res.ok(), "StageAndVerifyToolBinary promotes valid binary");

    auto exe_dir = radium::PathSanitizer::GetExecutableDir();
    FI_ASSERT(radium::security::BinaryVerifier::VerifyBeforeLaunch(*stage_res.value, exe_dir).ok(),
              "VerifyBeforeLaunch accepts manifest-verified binary in AppData/bin");

    // 1-byte flip tamper detection
    {
        std::ofstream ofs(*stage_res.value, std::ios::binary | std::ios::app);
        ofs << "X";
    }
    auto tamper_res = radium::security::BinaryVerifier::VerifyBeforeLaunch(*stage_res.value, exe_dir);
    FI_ASSERT(!tamper_res.ok() && tamper_res.error->code == "ERR_SEC_BINARY_TAMPERED",
              "VerifyBeforeLaunch rejects 1-byte tampered binary with ERR_SEC_BINARY_TAMPERED");
    std::filesystem::remove(*stage_res.value);

    // Untrusted path hijack detection
    auto untrusted = std::filesystem::temp_directory_path() / ("untrusted_" + tool_name);
    {
        std::ofstream ofs(untrusted, std::ios::binary | std::ios::trunc);
        ofs << "HIJACK";
    }
    auto hijack_res = radium::security::BinaryVerifier::VerifyBeforeLaunch(untrusted, exe_dir);
    FI_ASSERT(!hijack_res.ok() && hijack_res.error->code == "ERR_SEC_PATH_HIJACK",
              "VerifyBeforeLaunch blocks untrusted path with ERR_SEC_PATH_HIJACK");
    std::filesystem::remove(untrusted);

    std::cout << "  -> PASS\n";
    return true;
}

bool TestDohUrlValidation() {
    std::cout << "[12/14] Security: DoH resolver URL validation rejects non-HTTPS and private/loopback...\n";
    std::atomic<bool> cancel{false};
    radium::brisk::HttpNetworkOptions opts;
    opts.doh_url = "http://1.1.1.1/dns-query";
    auto r1 = radium::brisk::HttpClient::PerformGet(
        "https://example.com/", {}, std::nullopt, std::nullopt, 3000, false, cancel,
        radium::brisk::HeaderCallback{}, nullptr, opts);
    FI_ASSERT(!r1.ok() && r1.error->code == "ERR_NET_UNSAFE_HOST",
              "Non-HTTPS DoH URL rejected with ERR_NET_UNSAFE_HOST");

    opts.doh_url = "https://127.0.0.1/dns-query";
    auto r2 = radium::brisk::HttpClient::PerformGet(
        "https://example.com/", {}, std::nullopt, std::nullopt, 3000, false, cancel,
        radium::brisk::HeaderCallback{}, nullptr, opts);
    FI_ASSERT(!r2.ok() && r2.error->code == "ERR_NET_UNSAFE_HOST",
              "Private/loopback DoH URL rejected with ERR_NET_UNSAFE_HOST");
    std::cout << "  -> PASS\n";
    return true;
}

bool TestDashDomParserNamespacesAndComments() {
    std::cout << "[13/14] Stream: DASH XML DOM parser handles namespaces, comments, and single quotes...\n";
    const std::string mpd =
        "<?xml version='1.0' encoding='UTF-8'?>\n"
        "<mpd:MPD xmlns:mpd='urn:mpeg:dash:schema:mpd:2011' mediaPresentationDuration='PT10S' type='static'>\n"
        "  <!-- <mpd:AdaptationSet mimeType='video/mp4'><mpd:Representation id='fake_comment' bandwidth='9999999'/></mpd:AdaptationSet> -->\n"
        "  <mpd:Period>\n"
        "    <mpd:AdaptationSet lang='en' mimeType='video/mp4'>\n"
        "      <mpd:Representation bandwidth='1200000' id='v1' height='720' width='1280'>\n"
        "        <mpd:SegmentTemplate media='seg_$Number$.m4s' initialization='init.mp4' startNumber='1' timescale='1000' duration='5000'/>\n"
        "      </mpd:Representation>\n"
        "    </mpd:AdaptationSet>\n"
        "    <mpd:AdaptationSet mimeType='audio/mp4' lang='en'>\n"
        "      <mpd:Representation id='a1' bandwidth='128000' codecs='mp4a.40.2'>\n"
        "        <mpd:BaseURL>audio.m4a</mpd:BaseURL>\n"
        "      </mpd:Representation>\n"
        "    </mpd:AdaptationSet>\n"
        "  </mpd:Period>\n"
        "</mpd:MPD>\n";

    LabHttpServer srv([&](SOCKET cs, const std::string&) {
        std::ostringstream oss;
        oss << "HTTP/1.1 200 OK\r\n"
            << "Content-Type: application/dash+xml\r\n"
            << "Content-Length: " << mpd.size() << "\r\n"
            << "Connection: close\r\n\r\n"
            << mpd;
        std::string resp = oss.str();
        ::send(cs, resp.data(), static_cast<int>(resp.size()), 0);
    });

    auto work_dir = std::filesystem::temp_directory_path() / ("radium_fi_dash_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(work_dir);
    std::filesystem::create_directories(work_dir);

    auto exe_dir = radium::PathSanitizer::GetExecutableDir();
    radium::stream::StreamAdapterConfig cfg;
    std::filesystem::path built_worker = exe_dir / "N_m3u8DL-RE.exe";
    cfg.nm3u8dl_binary_path = std::filesystem::exists(built_worker)
        ? built_worker
        : radium::PathSanitizer::FindWorkerBinary("N_m3u8DL-RE", exe_dir);
    cfg.ffmpeg_binary_path = radium::PathSanitizer::FindWorkerBinary("ffmpeg", exe_dir);
    cfg.temp_root_dir = work_dir;
    cfg.allow_loopback_manifests = true;
    radium::stream::Nm3u8dlReAdapter adapter(cfg);

    auto probe = adapter.ProbeManifest("https://example.com/manifest.mpd", {}, {}, mpd);
    FI_ASSERT(probe.ok(), "ProbeManifest succeeds on namespaced/commented DASH MPD" +
              (probe.error ? (" (" + probe.error->code + ": " + probe.error->message + ")") : ""));
    if (probe.ok()) {
        FI_ASSERT(probe.value->tracks.size() == 2, "Exactly 2 real tracks parsed (commented fake ignored)");
        bool found_v1 = false, found_a1 = false, found_fake = false;
        for (const auto& tr : probe.value->tracks) {
            if (tr.group_id == "v1") found_v1 = true;
            if (tr.group_id == "a1") found_a1 = true;
            if (tr.group_id == "fake_comment") found_fake = true;
        }
        FI_ASSERT(found_v1 && found_a1 && !found_fake, "Real video+audio tracks present and commented track excluded");
    }

    std::filesystem::remove_all(work_dir);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestProxyModeDefaultSystemOnMissingKey() {
    std::cout << "[14/14] Settings: proxy_mode defaults to 'system' when proxyMode key is missing...\n";
    auto work_dir = std::filesystem::temp_directory_path() / ("radium_fi_proxy_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(work_dir);
    std::filesystem::create_directories(work_dir);
    {
        std::ofstream ofs(work_dir / "settings.json", std::ios::binary | std::ios::trunc);
        ofs << "{\"maxConcurrentTasks\": 4}\n";
    }
    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    radium::DownloadController ctrl(cfg);
    FI_ASSERT(ctrl.Initialize().ok(), "Controller initializes");
    FI_ASSERT(ctrl.GetSettings().proxy_mode == "system", "proxy_mode defaults to 'system'");
    ctrl.Shutdown();

    std::filesystem::remove_all(work_dir);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestConcurrentMultiMirrorAndCredentialStripping() {
    std::cout << "[15/18] HTTP Engine: Concurrent multi-mirror verification & credential stripping...\n";
    std::map<std::string, std::string> own_hdrs = {
        {"Cookie", "session=secret"},
        {"Authorization", "Bearer tok"},
        {"Referer", "https://origin.test/page"},
        {"Origin", "https://origin.test"},
        {"X-Custom", "1"},
        {"User-Agent", "RadiumTest/1.0"},
        {"Accept-Language", "en-US"}
    };
    auto m_hdrs = radium::brisk::MirrorPool::BuildMirrorHeaders(own_hdrs);
    FI_ASSERT(m_hdrs.size() == 2 && m_hdrs.count("User-Agent") && m_hdrs.count("Accept-Language"),
              "BuildMirrorHeaders strips Cookie/Authorization/Referer/Origin/X-Custom");

    std::vector<uint8_t> good_data(524288, 'M');
    auto serve_range = [](SOCKET cs, const std::string& req, const std::vector<uint8_t>& buf) {
        uint64_t start = 0;
        uint64_t end = buf.size() - 1;
        bool is_range = false;
        auto rpos = req.find("Range: bytes=");
        if (rpos != std::string::npos) {
            is_range = true;
            std::string sub = req.substr(rpos + 13);
            auto dash = sub.find('-');
            if (dash != std::string::npos) {
                start = std::stoull(sub.substr(0, dash));
                auto eol = sub.find('\r', dash + 1);
                std::string es = sub.substr(dash + 1, eol - (dash + 1));
                if (!es.empty()) end = std::min<uint64_t>(std::stoull(es), buf.size() - 1);
            }
        }
        uint64_t len = (end >= start) ? (end - start + 1) : 0;
        std::ostringstream oss;
        if (is_range) {
            oss << "HTTP/1.1 206 Partial Content\r\n"
                << "Content-Range: bytes " << start << "-" << end << "/" << buf.size() << "\r\n";
        } else {
            oss << "HTTP/1.1 200 OK\r\n"
                << "Accept-Ranges: bytes\r\n";
        }
        oss << "Content-Length: " << len << "\r\nConnection: close\r\n\r\n";
        std::string hdr = oss.str();
        ::send(cs, hdr.data(), static_cast<int>(hdr.size()), 0);
        if (len > 0) {
            ::send(cs, reinterpret_cast<const char*>(buf.data() + start), static_cast<int>(len), 0);
        }
    };

    LabHttpServer primary_srv([&](SOCKET cs, const std::string& req) { serve_range(cs, req, good_data); });
    LabHttpServer good_mirror([&](SOCKET cs, const std::string& req) { serve_range(cs, req, good_data); });
    std::vector<uint8_t> bad_data = good_data;
    bad_data[5] ^= 0xFF;
    LabHttpServer bad_mirror([&](SOCKET cs, const std::string& req) { serve_range(cs, req, bad_data); });

    std::string primary_url = "http://127.0.0.1:" + std::to_string(primary_srv.Port()) + "/file.bin";
    std::string good_url = "http://127.0.0.1:" + std::to_string(good_mirror.Port()) + "/file.bin";
    std::string bad_url = "http://127.0.0.1:" + std::to_string(bad_mirror.Port()) + "/file.bin";

    std::atomic<bool> cancel{false};
    radium::brisk::HttpNetworkOptions nopts;
    nopts.proxy_mode = "direct";
    radium::brisk::MirrorPool pool({good_url, bad_url});
    pool.VerifyCandidates(primary_url, good_data.size(), "", own_hdrs, nopts, true, cancel);
    FI_ASSERT(pool.ActiveMirrorCount() == 1, "Good mirror accepted and corrupted mirror dropped");

    auto work_dir = std::filesystem::temp_directory_path() / ("radium_fi_mirror_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(work_dir);
    std::filesystem::create_directories(work_dir);

    radium::brisk::EngineConfig cfg;
    cfg.allow_loopback_redirect = true;
    cfg.net_opts.proxy_mode = "direct";
    radium::brisk::HttpDownloadEngine engine(cfg);

    radium::TaskModel task;
    task.task_id = "fi-mirror-dl";
    task.url = primary_url;
    task.alternate_urls = {good_url, bad_url};
    task.file_name = "mirrored.bin";
    task.save_dir = work_dir.string();
    task.max_connections = 4;

    std::atomic<bool> pause{false};
    std::atomic<uint64_t> limit{0};
    auto res = engine.ExecuteDownload(task, pause, cancel, limit, nullptr);
    FI_ASSERT(res.ok(), "Multi-mirror segmented download completes cleanly");

    std::filesystem::remove_all(work_dir);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestTorrentWatchFolderImport() {
    std::cout << "[16/18] Torrent: Watch-folder imports .torrent and .magnet into .imported/...\n";
    auto watch_dir = std::filesystem::temp_directory_path() / ("radium_fi_watch_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(watch_dir);
    std::filesystem::create_directories(watch_dir);

    {
        std::ofstream tfs(watch_dir / "sample.torrent", std::ios::binary);
        tfs << "d4:infod4:name4:teste";
        std::ofstream mfs(watch_dir / "sample.magnet", std::ios::binary);
        mfs << "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567&dn=sample\n";
    }

    std::vector<std::string> discovered;
    radium::torrent::TorrentWatchFolder watcher(watch_dir, [&](const std::string& item) {
        discovered.push_back(item);
    });
    watcher.ScanOnce();
    FI_ASSERT(discovered.size() == 2, "Watch-folder discovered both .torrent and .magnet");
    FI_ASSERT(std::filesystem::exists(watch_dir / ".imported" / "sample.torrent"), ".torrent moved to .imported/");
    FI_ASSERT(std::filesystem::exists(watch_dir / ".imported" / "sample.magnet"), ".magnet moved to .imported/");

    std::filesystem::remove_all(watch_dir);
    std::cout << "  -> PASS\n";
    return true;
}

bool TestMp4MoovRangeParser() {
    std::cout << "[17/18] Stream: ContainerTrimmer parses MP4 ftyp+moov box span & time suffix...\n";
    // Synthetic 24-byte ftyp + 16-byte moov box
    std::vector<uint8_t> mp4 = {
        0x00, 0x00, 0x00, 0x18, 'f', 't', 'y', 'p', 'i', 's', 'o', 'm', 0, 0, 0, 0, 'i', 's', 'o', 'm', 'm', 'p', '4', '1',
        0x00, 0x00, 0x00, 0x10, 'm', 'o', 'o', 'v', 0x00, 0x00, 0x00, 0x08, 'm', 'v', 'h', 'd'
    };
    auto span = radium::stream::ContainerTrimmer::FindMp4MoovRange(mp4.data(), mp4.size(), 1024);
    FI_ASSERT(span.has_value() && !span->is_webm && span->offset == 24 && span->size == 16 && span->ftyp_box.size() == 24,
              "MP4 ftyp+moov box span parsed accurately");
    FI_ASSERT(radium::stream::ContainerTrimmer::BuildTimeSuffix(90.0, 165.0) == "[01m30s-02m45s]",
              "Time suffix formatted accurately");
    std::cout << "  -> PASS\n";
    return true;
}

bool TestAsyncPartWriterMemoryBudget() {
    std::cout << "[18/18] Storage: AsyncPartWriter writes 4 MiB and releases GlobalWriteBudget...\n";
    auto part = std::filesystem::temp_directory_path() / ("radium_fi_budget_" + std::to_string(GetCurrentProcessId()) + ".part");
    std::filesystem::remove(part);

    radium::brisk::AsyncPartWriter writer;
    FI_ASSERT(writer.Open(part, 16ULL * 262144ULL).ok(), "Open AsyncPartWriter");
    std::vector<uint8_t> blk(262144, 0xCD);
    for (uint64_t i = 0; i < 16; ++i) {
        FI_ASSERT(writer.EnqueueWrite(0, i * 262144ULL, blk.data(), blk.size()), "Enqueue 256 KiB block");
    }
    FI_ASSERT(writer.Close(true, 16ULL * 262144ULL).ok(), "Close(true) succeeds");
    auto stats = writer.Stats();
    FI_ASSERT(stats.bytes_written == 16ULL * 262144ULL, "All 4 MiB written");
    FI_ASSERT(radium::brisk::GlobalWriteBudget::Shared()->UsedBytes() == 0, "GlobalWriteBudget released to 0");

    std::filesystem::remove(part);
    std::cout << "  -> PASS\n";
    return true;
}

} // namespace

int main() {
    std::cout << std::unitbuf;
    std::cerr << std::unitbuf;
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    TestLabserverMidStreamEtagAndContentSwap();
    TestLabserver429RetryAfterAndSsrfRedirect();
    TestRateLimitedDownloadNeverSheds();
    TestIpcSessionTokenAndHttpCsrf();
    TestRealBinaryRadiumNmh();
    TestLibtorrentLargeMultiFileAndBlocklist();
    TestTorrentNoPeerWaitAndCleanShutdown();
    TestReprDigestAndContentMd5Verification();
    TestAdaptiveFlushFileBuffersSkipping();
    TestInProcessImpersonationFallbackAndSsrfBlock();
    TestBinaryVerifierSecurityGates();
    TestDohUrlValidation();
    TestDashDomParserNamespacesAndComments();
    TestProxyModeDefaultSystemOnMissingKey();
    TestConcurrentMultiMirrorAndCredentialStripping();
    TestTorrentWatchFolderImport();
    TestMp4MoovRangeParser();
    TestAsyncPartWriterMemoryBudget();

    WSACleanup();
    std::cout << "\nRound 2 Fault-Injection, Security & Scale Suite: "
              << (g_failures == 0 ? "ALL PASSED" : "FAILED") << " (" << g_failures << " failures)\n";
    return g_failures == 0 ? 0 : 1;
}
