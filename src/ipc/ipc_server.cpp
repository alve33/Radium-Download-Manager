// SPDX-License-Identifier: Apache-2.0
#include "ipc/ipc_server.hpp"
#include "ipc/capture_protocol.hpp"
#include "engine_stream/youtube_stream_prewarmer.hpp"
#include "common/path_sanitizer.hpp"
#include "common/version.hpp"
#include "common/ipc_path.hpp"

#include "common/json_mini.hpp"
#include "common/logger.hpp"
#include "common/startup_diagnostic.hpp"

#include <algorithm>
#include <cstring>
#include <unordered_map>

#ifdef _WIN32
#include <windows.h>
#include <sddl.h>
#include <bcrypt.h>
#else
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace radium::ipc {

namespace {



json::Value TaskToJson(const TaskModel& t) {
    json::Value obj = json::Object{};
    obj["taskId"] = t.task_id;
    obj["correlationId"] = t.correlation_id.empty() ? t.task_id : t.correlation_id;
    obj["taskType"] = TaskTypeToString(t.task_type);
    obj["state"] = TaskStateToString(t.state);
    obj["category"] = t.category;
    obj["url"] = t.url;
    obj["pageUrl"] = t.page_url;
    obj["fileName"] = t.file_name;
    obj["saveDir"] = t.save_dir;
    obj["totalBytes"] = t.total_bytes;
    obj["downloadedBytes"] = t.downloaded_bytes;
    obj["speedBps"] = t.speed_bps;
    obj["streamPercent"] = t.stream_percent;
    obj["completedSegments"] = static_cast<int64_t>(t.completed_segments);
    obj["totalSegments"] = static_cast<int64_t>(t.total_segments);
    obj["statusDetail"] = t.status_detail;
    obj["rangeSupported"] = t.range_supported;
    obj["retryCount"] = static_cast<int64_t>(t.retry_count);
    obj["errorCode"] = t.error_code;
    obj["errorMessage"] = t.error_message;
    return obj;
}

json::Value MakeRpcError(const json::Value& id, int code, const std::string& message) {
    json::Value resp = json::Object{};
    resp["jsonrpc"] = "2.0";
    resp["id"] = id;
    json::Value err = json::Object{};
    err["code"] = code;
    err["message"] = message;
    resp["error"] = std::move(err);
    return resp;
}

json::Value MakeRpcResult(const json::Value& id, json::Value result) {
    json::Value resp = json::Object{};
    resp["jsonrpc"] = "2.0";
    resp["id"] = id;
    resp["result"] = std::move(result);
    return resp;
}

void ExtractHeadersMap(
    const json::Value& hdrs_val,
    std::map<std::string, std::string>& normal_headers,
    std::map<std::string, std::string>& auth_headers) {
    for (const auto& [k, v] : hdrs_val.as_object()) {
        std::string val = v.as_string();
        if (val.empty()) continue;
        std::string kl = k;
        for (char& c : kl) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (kl == "cookie" || kl == "authorization" || kl == "proxy-authorization") {
            auth_headers[k] = val;
        } else {
            normal_headers[k] = val;
        }
    }
}

std::vector<uint8_t> Base64Decode(std::string_view input) {
    static const int8_t kLookup[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
        52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
        15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
        41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
    };
    std::vector<uint8_t> out;
    out.reserve((input.size() * 3) / 4);
    uint32_t val = 0;
    int valb = -8;
    for (char c : input) {
        if (c == '=' || c == '\r' || c == '\n' || c == ' ') continue;
        int8_t d = kLookup[static_cast<uint8_t>(c)];
        if (d == -1) continue;
        val = (val << 6) | static_cast<uint32_t>(d);
        valb += 6;
        if (valb >= 0) {
            out.push_back(static_cast<uint8_t>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

} // namespace

std::string IpcServer::DefaultSocketPath() {
    return GetDefaultIpcSocketPath();
}

IpcServer::IpcServer(DownloadController& controller, std::string socket_path)
    : m_controller(controller),
      m_socket_path(socket_path.empty() ? DefaultSocketPath() : std::move(socket_path)) {
    m_capture_enabled.store(m_controller.GetSettings().browser_capture_enabled);
}

IpcServer::~IpcServer() {
    Stop();
}

Result<void> IpcServer::Start() {
    if (m_running.load()) return Result<void>::Ok();

#ifdef _WIN32
    std::wstring wpipe(m_socket_path.begin(), m_socket_path.end());

    PSECURITY_DESCRIPTOR pSD = nullptr;
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = FALSE;

    std::string user_sid = GetCurrentUserSidString();
    if (user_sid.empty()) {
        return Result<void>::Err("ERR_IPC_NO_SID", "Cannot resolve current Windows user SID; failing closed");
    }
    std::wstring wSid(user_sid.begin(), user_sid.end());
    std::wstring sddl = L"D:(A;;GA;;;" + wSid + L")(A;;GA;;;BA)";
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl.c_str(), SDDL_REVISION_1, &pSD, nullptr)) {
        sa.lpSecurityDescriptor = pSD;
    } else {
        return Result<void>::Err("ERR_IPC_DACL", "Failed to build user-SID security descriptor");
    }

    // Generate 256-bit CSPRNG session token & write user-SID-only ipc.token
    {
        uint8_t raw_tok[32]{};
        if (BCryptGenRandom(nullptr, raw_tok, sizeof(raw_tok), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
            if (pSD) LocalFree(pSD);
            return Result<void>::Err("ERR_IPC_RNG", "CSPRNG failed while generating IPC session token");
        }
        static constexpr char kHex[] = "0123456789abcdef";
        m_session_token.clear();
        m_session_token.reserve(64);
        for (uint8_t b : raw_tok) {
            m_session_token.push_back(kHex[(b >> 4) & 0xF]);
            m_session_token.push_back(kHex[b & 0xF]);
        }
        if (m_socket_path == DefaultSocketPath()) {
            m_token_file_path = DefaultTokenFilePath();
            std::error_code ec_tok;
            const auto tok_parent = m_token_file_path.parent_path();
            if (!tok_parent.empty()) {
                if (std::filesystem::exists(tok_parent, ec_tok) &&
                    !std::filesystem::is_directory(tok_parent, ec_tok)) {
                    RADIUM_LOG_ERROR("IpcServer", "IPC token parent path exists but is not a directory: " + tok_parent.string());
                    m_require_session_token.store(true);
                    if (pSD) LocalFree(pSD);
                    return Result<void>::Err("ERR_IPC_TOKEN_PARENT_INVALID", "IPC token parent path is not a directory: " + tok_parent.string());
                }
                ec_tok.clear();
                std::filesystem::create_directories(tok_parent, ec_tok);
                if (ec_tok) {
                    RADIUM_LOG_ERROR("IpcServer", "Failed to create IPC token directory (" + ec_tok.message() + "): " + tok_parent.string());
                    m_require_session_token.store(true);
                    if (pSD) LocalFree(pSD);
                    return Result<void>::Err("ERR_IPC_TOKEN_DIR", "Failed to create IPC token directory: " + tok_parent.string());
                }
            }
            HANDLE hTok = CreateFileW(
                m_token_file_path.wstring().c_str(),
                GENERIC_WRITE,
                0,
                &sa,
                CREATE_ALWAYS,
                FILE_ATTRIBUTE_NORMAL,
                nullptr);
            if (hTok != INVALID_HANDLE_VALUE) {
                DWORD wr = 0;
                const DWORD tok_len = static_cast<DWORD>(m_session_token.size());
                const BOOL ok = WriteFile(hTok, m_session_token.data(), tok_len, &wr, nullptr);
                CloseHandle(hTok);
                if (ok && wr == tok_len) {
                    m_require_session_token.store(true);
                } else {
                    RADIUM_LOG_ERROR("IpcServer", "Failed to write complete IPC session token file: " + m_token_file_path.string());
                    m_require_session_token.store(true);
                    if (pSD) LocalFree(pSD);
                    return Result<void>::Err("ERR_IPC_TOKEN_WRITE", "Failed to write complete IPC session token file: " + m_token_file_path.string());
                }
            } else {
                const DWORD err = GetLastError();
                RADIUM_LOG_ERROR("IpcServer", "Failed to create IPC session token file (error=" + std::to_string(err) + "): " + m_token_file_path.string());
                m_require_session_token.store(true);
                if (pSD) LocalFree(pSD);
                return Result<void>::Err("ERR_IPC_TOKEN_WRITE", "Failed to create IPC session token file (error=" + std::to_string(err) + ")");
            }
        }
    }

    HANDLE hFirst = CreateNamedPipeW(
        wpipe.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        PIPE_UNLIMITED_INSTANCES,
        65536,
        65536,
        50,
        sa.lpSecurityDescriptor ? &sa : nullptr);
    if (pSD) LocalFree(pSD);

    if (hFirst == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        return Result<void>::Err("ERR_IPC_PIPE_CLAIM", "Failed to claim first pipe instance for " + m_socket_path + " (error=" + std::to_string(err) + ")");
    }

    m_first_pipe_handle.store(hFirst, std::memory_order_release);
    m_running.store(true);
    m_accept_thread = std::thread(&IpcServer::AcceptLoop, this);
    return Result<void>::Ok();
#else
    ::unlink(m_socket_path.c_str());
    m_listen_fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (m_listen_fd < 0) {
        return Result<void>::Err("ERR_IPC_SOCKET", "Failed to create UNIX domain socket");
    }

    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, m_socket_path.c_str(), sizeof(addr.sun_path) - 1);

    if (::bind(m_listen_fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(m_listen_fd);
        m_listen_fd = -1;
        return Result<void>::Err("ERR_IPC_BIND", "Failed to bind IPC socket: " + m_socket_path);
    }

    ::chmod(m_socket_path.c_str(), 0600);

    if (::listen(m_listen_fd, 16) != 0) {
        ::close(m_listen_fd);
        m_listen_fd = -1;
        return Result<void>::Err("ERR_IPC_LISTEN", "Failed to listen on IPC socket");
    }

    m_running.store(true);
    m_accept_thread = std::thread(&IpcServer::AcceptLoop, this);
    return Result<void>::Ok();
#endif
}

void IpcServer::Stop() {
    if (!m_running.exchange(false)) return;
#ifdef _WIN32
    HANDLE hFirst = m_first_pipe_handle.exchange(INVALID_HANDLE_VALUE, std::memory_order_acq_rel);
    if (hFirst != INVALID_HANDLE_VALUE) {
        CloseHandle(hFirst);
    }
    if (m_accept_thread.joinable()) {
        CancelSynchronousIo(m_accept_thread.native_handle());
        std::wstring wpipe(m_socket_path.begin(), m_socket_path.end());
        HANDLE hDummy = CreateFileW(wpipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (hDummy != INVALID_HANDLE_VALUE) {
            CloseHandle(hDummy);
        }
        CancelSynchronousIo(m_accept_thread.native_handle());
        m_accept_thread.join();
    }

    {
        std::lock_guard<std::mutex> lk(m_clients_mutex);
        for (HANDLE h : m_active_pipe_handles) {
            CancelIoEx(h, nullptr);
            DisconnectNamedPipe(h);
        }
    }

    for (auto& entry : m_client_threads) {
        if (entry.thread.joinable()) {
            entry.thread.join();
        }
    }
    m_client_threads.clear();
    m_active_pipe_handles.clear();
    if (!m_token_file_path.empty()) {
        std::error_code ec_rm;
        std::filesystem::remove(m_token_file_path, ec_rm);
        m_token_file_path.clear();
    }
#else
    if (m_listen_fd >= 0) {
        ::shutdown(m_listen_fd, SHUT_RDWR);
        ::close(m_listen_fd);
        m_listen_fd = -1;
    }
    if (m_accept_thread.joinable()) {
        m_accept_thread.join();
    }
    ::unlink(m_socket_path.c_str());

    {
        std::lock_guard<std::mutex> lk(m_clients_mutex);
        for (int fd : m_active_client_fds) {
            ::shutdown(fd, SHUT_RDWR);
            ::close(fd);
        }
    }

    for (auto& entry : m_client_threads) {
        if (entry.thread.joinable()) {
            entry.thread.join();
        }
    }
    m_client_threads.clear();
    m_active_client_fds.clear();
#endif

    {
        std::lock_guard<std::mutex> lk(m_staging_mutex);
        for (auto& [tid, sess] : m_staging_sessions) {
            if (sess.file_stream && sess.file_stream->is_open()) {
                sess.file_stream->close();
            }
            std::error_code ec;
            std::filesystem::remove(sess.staging_path, ec);
        }
        m_staging_sessions.clear();
    }
}

void IpcServer::AcceptLoop() {
#ifdef _WIN32
    std::wstring wpipe(m_socket_path.begin(), m_socket_path.end());

    PSECURITY_DESCRIPTOR pSD = nullptr;
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = FALSE;

    std::string user_sid = GetCurrentUserSidString();
    if (user_sid.empty()) {
        return;
    }
    std::wstring wSid(user_sid.begin(), user_sid.end());
    std::wstring sddl = L"D:(A;;GA;;;" + wSid + L")(A;;GA;;;BA)";
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl.c_str(), SDDL_REVISION_1, &pSD, nullptr)) {
        sa.lpSecurityDescriptor = pSD;
    } else {
        return;
    }

    HANDLE hPipe = m_first_pipe_handle.exchange(INVALID_HANDLE_VALUE, std::memory_order_acq_rel);

    while (m_running.load()) {
        if (hPipe == INVALID_HANDLE_VALUE) {
            hPipe = CreateNamedPipeW(
                wpipe.c_str(),
                PIPE_ACCESS_DUPLEX,
                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                PIPE_UNLIMITED_INSTANCES,
                65536,
                65536,
                50,
                sa.lpSecurityDescriptor ? &sa : nullptr);
            if (hPipe == INVALID_HANDLE_VALUE) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
        }

        BOOL connected = ConnectNamedPipe(hPipe, nullptr) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
        if (!connected || !m_running.load()) {
            CloseHandle(hPipe);
            hPipe = INVALID_HANDLE_VALUE;
            continue;
        }

        {
            std::lock_guard<std::mutex> lk(m_clients_mutex);
            m_active_pipe_handles.push_back(hPipe);
        }

        HANDLE clientPipe = hPipe;
        hPipe = INVALID_HANDLE_VALUE;

        auto done_flag = std::make_shared<std::atomic<bool>>(false);
        std::thread t([this, clientPipe, done_flag]() {
            while (m_running.load()) {
                uint32_t msg_len = 0;
                DWORD got = 0;
                if (!ReadFile(clientPipe, &msg_len, sizeof(msg_len), &got, nullptr) || got != sizeof(msg_len)) break;
                if (msg_len == 0 || msg_len > 1048576) break;
                std::string payload(msg_len, '\0');
                DWORD total_read = 0;
                while (total_read < msg_len) {
                    DWORD chunk = 0;
                    if (!ReadFile(clientPipe, payload.data() + total_read, msg_len - total_read, &chunk, nullptr) || chunk == 0) break;
                    total_read += chunk;
                }
                if (total_read != msg_len) break;
                std::string resp = HandleJsonRpcMessage(payload);
                uint32_t resp_len = static_cast<uint32_t>(resp.size());
                auto write_all = [&](const char* buf, DWORD len) -> bool {
                    DWORD total = 0;
                    while (total < len) {
                        DWORD chunk = 0;
                        if (!WriteFile(clientPipe, buf + total, len - total, &chunk, nullptr) || chunk == 0) {
                            return false;
                        }
                        total += chunk;
                    }
                    return true;
                };
                if (!write_all(reinterpret_cast<const char*>(&resp_len), sizeof(resp_len))) break;
                if (!write_all(resp.data(), resp_len)) break;
            }
            {
                std::lock_guard<std::mutex> lk(m_clients_mutex);
                auto it = std::find(m_active_pipe_handles.begin(), m_active_pipe_handles.end(), clientPipe);
                if (it != m_active_pipe_handles.end()) {
                    m_active_pipe_handles.erase(it);
                }
            }
            DisconnectNamedPipe(clientPipe);
            CloseHandle(clientPipe);
            done_flag->store(true);
        });

        {
            std::lock_guard<std::mutex> lk(m_clients_mutex);
            for (auto it = m_client_threads.begin(); it != m_client_threads.end();) {
                if (it->done->load() && it->thread.joinable()) {
                    it->thread.join();
                    it = m_client_threads.erase(it);
                } else {
                    ++it;
                }
            }
            m_client_threads.push_back({std::move(t), done_flag});
        }
    }
    if (pSD) {
        LocalFree(pSD);
        pSD = nullptr;
    }
#else
    while (m_running.load()) {
        struct pollfd pfd{};
        pfd.fd = m_listen_fd;
        pfd.events = POLLIN;
        int pr = ::poll(&pfd, 1, 50);
        if (pr <= 0 || !(pfd.revents & POLLIN)) {
            continue;
        }
        int client_fd = ::accept(m_listen_fd, nullptr, nullptr);
        if (client_fd < 0) {
            if (!m_running.load()) break;
            continue;
        }

        {
            std::lock_guard<std::mutex> lk(m_clients_mutex);
            m_active_client_fds.push_back(client_fd);
        }

        auto done_flag = std::make_shared<std::atomic<bool>>(false);
        std::thread t([this, client_fd, done_flag]() {
            HandleClientConnection(client_fd);
            done_flag->store(true);
        });
        {
            std::lock_guard<std::mutex> lk(m_clients_mutex);
            for (auto it = m_client_threads.begin(); it != m_client_threads.end();) {
                if (it->done->load() && it->thread.joinable()) {
                    it->thread.join();
                    it = m_client_threads.erase(it);
                } else {
                    ++it;
                }
            }
            m_client_threads.push_back({std::move(t), done_flag});
        }
    }
#endif
}

void IpcServer::HandleClientConnection(int client_fd) {
#ifndef _WIN32
    while (m_running.load()) {
        uint32_t msg_len = 0;
        ssize_t n = ::recv(client_fd, &msg_len, sizeof(msg_len), MSG_WAITALL);
        if (n != sizeof(msg_len)) break;
        if (msg_len == 0 || msg_len > 1048576) {
            RADIUM_LOG_WARN("IpcServer", "Rejected frame exceeding 1 MiB limit");
            break;
        }
        std::string payload(msg_len, '\0');
        ssize_t got = ::recv(client_fd, payload.data(), msg_len, MSG_WAITALL);
        if (got != static_cast<ssize_t>(msg_len)) break;

        std::string resp = HandleJsonRpcMessage(payload);
        uint32_t resp_len = static_cast<uint32_t>(resp.size());
#ifdef MSG_NOSIGNAL
        int send_flags = MSG_NOSIGNAL;
#else
        int send_flags = 0;
#endif
        if (::send(client_fd, &resp_len, sizeof(resp_len), send_flags) != sizeof(resp_len)) break;
        if (::send(client_fd, resp.data(), resp.size(), send_flags) != static_cast<ssize_t>(resp.size())) break;
    }
    ::close(client_fd);

    {
        std::lock_guard<std::mutex> lk(m_clients_mutex);
        auto it = std::find(m_active_client_fds.begin(), m_active_client_fds.end(), client_fd);
        if (it != m_active_client_fds.end()) {
            m_active_client_fds.erase(it);
        }
    }
#else
    (void)client_fd;
#endif
}

std::filesystem::path IpcServer::DefaultTokenFilePath() {
#ifdef _WIN32
    if (const char* local_app = std::getenv("LOCALAPPDATA")) {
        return std::filesystem::path(local_app) / "Radium" / "ipc.token";
    }
#endif
    std::error_code ec;
    return std::filesystem::temp_directory_path(ec) / "radium_ipc.token";
}

namespace {
bool LooksLikeHttpRequest(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    static constexpr const char* kVerbs[] = {
        "GET ", "POST ", "HEAD ", "PUT ", "DELETE ", "OPTIONS ", "CONNECT ", "TRACE ", "PATCH "
    };
    for (const char* v : kVerbs) {
        if (sv.rfind(v, 0) == 0) return true;
    }
    return false;
}

bool ConstantTimeEquals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size() || a.empty()) return false;
    volatile uint8_t diff = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<uint8_t>(a[i] ^ b[i]);
    }
    return diff == 0;
}
} // namespace

struct IpcRpcDispatch {
    using HandlerFn = std::string(*)(IpcServer&, std::string_view, const json::Value&, const json::Value&);

    static bool IsSafeSaveDir(const std::string& sd) {
        bool safe = !sd.empty() && sd.find("..") == std::string::npos &&
                    sd.rfind("\\\\", 0) != 0 && sd.rfind("//", 0) != 0;
#ifdef _WIN32
        for (size_t i = 0; safe && i < sd.size(); ++i) {
            if (sd[i] == ':') {
                if (i != 1 || !std::isalpha(static_cast<unsigned char>(sd[0]))) {
                    safe = false;
                }
            }
        }
#else
        if (safe && sd.find(':') != std::string::npos) {
            safe = false;
        }
#endif
        return safe;
    }

    static std::string HandleSystemHandshake(IpcServer& self, std::string_view, const json::Value& id, const json::Value& params) {
        std::string proto_ver = params["protocolVersion"].as_string("1.0");
        if (proto_ver.rfind("1.", 0) != 0) {
            return MakeRpcError(id, -32001, "ERR_IPC_VERSION_MISMATCH: Expected protocol 1.x, got " + proto_ver).dump();
        }
        auto s = self.m_controller.GetSettings();
        json::Value res = json::Object{};
        res["appVersion"] = RADIUM_VERSION_STRING;
        res["protocolVersion"] = "1.0";
        res["captureEnabled"] = self.m_capture_enabled.load();
        res["workersAvailable"] = self.m_controller.AreWorkersAvailable();
        res["videoLookup"] = true;
        res["sponsorBlock"] = true;
        res["sidxClipSlicing"] = true;
        res["localPartPreview"] = true;
        res["captureProtocolV2"] = true;
        res["captureDedupe"] = true;
        json::Array exts = {"zip", "rar", "7z", "iso", "exe", "msi", "mp4", "mkv", "webm", "mp3", "flac", "pdf", "tar", "gz", "bin"};
        res["interceptExtensions"] = std::move(exts);
        res["minCaptureSizeBytes"] = static_cast<int64_t>(s.min_capture_size_bytes);
        json::Array paused_sites;
        for (const auto& [host, cat] : s.site_rules) {
            std::string lower_cat = cat;
            std::transform(lower_cat.begin(), lower_cat.end(), lower_cat.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (lower_cat == "pause" || lower_cat == "paused" || lower_cat == "ignore" || lower_cat == "skip") {
                paused_sites.push_back(host);
            }
        }
        res["pausedSites"] = std::move(paused_sites);
        res["serverEpochMs"] = static_cast<int64_t>(NowEpochMs());
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::string HandleDownloadOffer(IpcServer& self, std::string_view, const json::Value& id, const json::Value& params) {
        if (!self.m_capture_enabled.load() || params["bypassModifier"].as_bool(false)) {
            json::Value res = json::Object{};
            res["accepted"] = false;
            res["reason"] = "ERR_IPC_CAPTURE_DISABLED";
            return MakeRpcResult(id, std::move(res)).dump();
        }

        std::string url = params["url"].as_string();
        if (url.rfind("blob:", 0) == 0 || url.rfind("data:", 0) == 0) {
            json::Value res = json::Object{};
            res["accepted"] = false;
            res["reason"] = "BLOB_OR_DATA_URL_MUST_STAY_IN_BROWSER";
            return MakeRpcResult(id, std::move(res)).dump();
        }
        const auto cap_val = capture::ParseAndValidateCaptureRecord(params);
        if (!cap_val.ok) {
            json::Value res = json::Object{};
            res["accepted"] = false;
            res["reason"] = cap_val.error_code;
            return MakeRpcResult(id, std::move(res)).dump();
        }
        static std::mutex s_dedupe_mu;
        static capture::CaptureDeduplicator s_deduper;
        if (!cap_val.record.capture_id.empty()) {
            std::lock_guard<std::mutex> dlk(s_dedupe_mu);
            if (!s_deduper.MarkIfNew(cap_val.record.capture_id)) {
                json::Value res = json::Object{};
                res["accepted"] = false;
                res["reason"] = "DUPLICATE_CAPTURE_ID";
                return MakeRpcResult(id, std::move(res)).dump();
            }
        }

        TaskModel t;
        std::string tab_url = params["tabUrl"].as_string();
        bool is_youtube_watch = (url.find("youtube.com/watch") != std::string::npos ||
                                 url.find("youtu.be/") != std::string::npos ||
                                 url.find("youtube.com/shorts/") != std::string::npos);
        std::string url_lower = url;
        std::transform(url_lower.begin(), url_lower.end(), url_lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::string url_path_lower = url_lower;
        if (auto qpos = url_path_lower.find_first_of("?#"); qpos != std::string::npos) {
            url_path_lower.resize(qpos);
        }
        std::string mime_lower = params["mime"].as_string();
        std::transform(mime_lower.begin(), mime_lower.end(), mime_lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        bool is_magnet = (url_lower.rfind("magnet:?", 0) == 0);
        bool is_torrent_url = (url_path_lower.size() >= 8 &&
                               url_path_lower.compare(url_path_lower.size() - 8, 8, ".torrent") == 0) ||
                              (mime_lower == "application/x-bittorrent");
        if (is_magnet || is_torrent_url) {
            t.task_type = TaskType::kTorrent;
            t.category = "Torrents";
        } else if (url.find(".mpd") != std::string::npos) {
            t.task_type = TaskType::kStreamDash;
            t.category = "Video";
            t.stream_options.video_filter = "best";
            t.stream_options.audio_filter = "all";
            t.stream_options.output_format = "mp4";
        } else if (url.find(".m3u8") != std::string::npos || is_youtube_watch) {
            t.task_type = TaskType::kStreamHls;
            t.category = "Video";
            t.stream_options.video_filter = "best";
            t.stream_options.audio_filter = "all";
            t.stream_options.output_format = "mp4";
        } else {
            t.task_type = TaskType::kHttpFile;
        }
        t.url = url;
        t.page_url = tab_url;
        t.correlation_id = params["correlationId"].as_string();
        t.file_name = PathSanitizer::SanitizeFileName(params["filename"].as_string());
        if (t.file_name.empty() && is_youtube_watch) {
            t.file_name = "youtube_video.mp4";
        }
        if (params.contains("saveDir")) {
            std::string sd = params["saveDir"].as_string();
            if (!IsSafeSaveDir(sd)) {
                json::Value res = json::Object{};
                res["accepted"] = false;
                res["reason"] = "ERR_PATH_TRAVERSAL_REJECTED";
                return MakeRpcResult(id, std::move(res)).dump();
            }
            t.save_dir = sd;
        }
        ExtractHeadersMap(params["headers"], t.headers, t.auth_headers);
        if (params.contains("post") && params["post"].is_string()) {
            std::string post_data = params["post"].as_string();
            constexpr size_t kMaxPostBodyBytes = 2 * 1024 * 1024;
            if (post_data.size() <= kMaxPostBodyBytes) {
                t.http_method = "POST";
                t.post_body = std::move(post_data);
                if (params.contains("postType") && params["postType"].is_string()) {
                    t.post_content_type = params["postType"].as_string();
                } else {
                    t.post_content_type = "application/x-www-form-urlencoded";
                }
            }
        }
        if (params.contains("fileSize") && params["fileSize"].as_int64(0) > 0) {
            t.total_bytes = static_cast<uint64_t>(params["fileSize"].as_int64(0));
        }

        const auto& settings = self.m_controller.GetSettings();
        if (t.save_dir.empty()) {
            t.save_dir = !settings.last_download_dir.empty()
                ? settings.last_download_dir
                : (settings.default_download_dir.empty() ? self.m_controller.GetConfig().default_download_dir.string() : settings.default_download_dir);
        }
        bool auto_start = self.m_is_headless.load();
        uint64_t client_click_ms = static_cast<uint64_t>(params["clientClickTime"].as_int64(0));
        std::string correlation_id = t.correlation_id;
        std::string raw_url = t.url;
        std::string raw_fn = t.file_name;
        uint64_t raw_sz = t.total_bytes;

        if (!auto_start && !correlation_id.empty()) {
            const int64_t now_ms = NowEpochMs();
            std::lock_guard<std::mutex> lock(self.m_offer_mutex);
            for (auto it = self.m_recent_offer_correlations.begin(); it != self.m_recent_offer_correlations.end();) {
                if (now_ms - it->second.created_at_ms > 60000) {
                    it = self.m_recent_offer_correlations.erase(it);
                } else {
                    ++it;
                }
            }
            auto seen_it = self.m_recent_offer_correlations.find(correlation_id);
            if (seen_it != self.m_recent_offer_correlations.end() &&
                self.m_gui_pending_offers.count(seen_it->second.task_id) > 0) {
                json::Value res = json::Object{};
                res["accepted"] = true;
                res["started"] = false;
                res["duplicateSuppressed"] = true;
                res["status"] = "pending_user";
                res["taskId"] = seen_it->second.task_id;
                res["fileName"] = seen_it->second.file_name;
                res["correlationId"] = correlation_id;
                return MakeRpcResult(id, std::move(res)).dump();
            }
        }

        if (t.task_id.empty()) {
            t.task_id = GenerateUuidV4();
        }
        std::string task_id = t.task_id;

        diagnostics::StartupDiagnosticRecorder::Instance().StartSession(
            task_id, correlation_id, t.page_url, raw_url,
            raw_fn, "HTTP", "", raw_sz, client_click_ms);
        diagnostics::StartupDiagnosticRecorder::Instance().RecordEvent(
            task_id, "Native messaging host receives the request",
            "NMH bridged download.offer to Radium core via named pipe");

        if (!auto_start) {
            if (t.task_type == TaskType::kHttpFile) {
                if (auto matched = self.m_controller.TryMatchFreshLink(t)) {
                    json::Value res = json::Object{};
                    res["accepted"] = true;
                    res["started"] = true;
                    res["freshlinkResumed"] = true;
                    res["status"] = "started";
                    res["taskId"] = matched->task_id;
                    res["fileName"] = matched->file_name;
                    res["correlationId"] = correlation_id;
                    return MakeRpcResult(id, std::move(res)).dump();
                }
            }
            if (params.contains("deadline") && params["deadline"].is_number()) {
                const int64_t deadline_ms = static_cast<int64_t>(params["deadline"].as_double());
                if (deadline_ms > 0 && NowEpochMs() > deadline_ms) {
                    json::Value late = json::Object{};
                    late["accepted"] = false;
                    late["started"] = false;
                    late["reason"] = "late";
                    late["correlationId"] = correlation_id;
                    return MakeRpcResult(id, std::move(late)).dump();
                }
            }
            if (t.file_name.empty()) {
                std::string fallback_ext = (t.task_type == TaskType::kHttpFile) ? "" : t.stream_options.output_format;
                t.file_name = PathSanitizer::ExtractFromUrl(t.url, fallback_ext);
            }
            IpcServer::SpeculativeDecisionCallback spec_cb;
            {
                std::lock_guard<std::mutex> lock(self.m_offer_mutex);
                if (!correlation_id.empty()) {
                    self.m_recent_offer_correlations[correlation_id] = {t.task_id, t.file_name, NowEpochMs()};
                }
                self.m_gui_pending_offers[t.task_id] = t;
                spec_cb = self.m_speculative_cb;
            }
            if (spec_cb) {
                auto spec_res = self.m_controller.BeginSpeculativeOffer(t, std::move(spec_cb));
                if (!spec_res.ok()) {
                    std::lock_guard<std::mutex> lock(self.m_offer_mutex);
                    if (self.m_offer_cb) {
                        self.m_offer_cb(t);
                    } else {
                        self.m_pending_offers.push_back(t);
                    }
                }
            } else {
                std::lock_guard<std::mutex> lock(self.m_offer_mutex);
                if (self.m_offer_cb) {
                    self.m_offer_cb(t);
                } else {
                    self.m_pending_offers.push_back(t);
                }
            }
            json::Value res = json::Object{};
            res["accepted"] = true;
            res["started"] = false;
            res["freshlinkResumed"] = false;
            res["status"] = "pending_user";
            res["taskId"] = t.task_id;
            res["fileName"] = t.file_name;
            res["correlationId"] = t.correlation_id;
            return MakeRpcResult(id, std::move(res)).dump();
        }

        auto add_res = self.m_controller.AddTask(std::move(t), auto_start, false);
        if (!add_res.ok()) {
            json::Value res = json::Object{};
            res["accepted"] = false;
            res["started"] = false;
            res["reason"] = add_res.error->code + ": " + add_res.error->message;
            return MakeRpcResult(id, std::move(res)).dump();
        }
        const bool freshlink_resumed = (add_res.value->task_id != task_id);
        json::Value res = json::Object{};
        res["accepted"] = true;
        res["started"] = auto_start || freshlink_resumed;
        res["freshlinkResumed"] = freshlink_resumed;
        res["status"] = "started";
        res["taskId"] = add_res.value->task_id;
        res["fileName"] = add_res.value->file_name;
        res["correlationId"] = add_res.value->correlation_id;
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::string HandleDownloadGetDecision(IpcServer& self, std::string_view, const json::Value& id, const json::Value& params) {
        std::string tid = params["taskId"].as_string();
        {
            std::lock_guard<std::mutex> lock(self.m_offer_mutex);
            if (self.m_gui_pending_offers.count(tid) > 0) {
                json::Value res = json::Object{};
                res["taskId"] = tid;
                res["decision"] = "PENDING";
                res["state"] = "PENDING";
                return MakeRpcResult(id, std::move(res)).dump();
            }
        }
        auto task_opt = self.m_controller.GetTask(tid);
        json::Value res = json::Object{};
        res["taskId"] = tid;
        if (!task_opt.has_value()) {
            res["decision"] = "CANCELLED";
            res["state"] = "CANCELLED";
            return MakeRpcResult(id, std::move(res)).dump();
        }
        auto state = task_opt->state;
        if (state == TaskState::kCanceled) {
            res["decision"] = "CANCELLED";
            res["state"] = TaskStateToString(state);
            return MakeRpcResult(id, std::move(res)).dump();
        }
        if (state == TaskState::kDownloading || state == TaskState::kProbing ||
            state == TaskState::kMuxing || state == TaskState::kVerifying ||
            state == TaskState::kFinalizing ||
            state == TaskState::kCompleted || state == TaskState::kFailed) {
            res["decision"] = "ACCEPTED";
            res["state"] = TaskStateToString(state);
            return MakeRpcResult(id, std::move(res)).dump();
        }
        res["decision"] = "PENDING";
        res["state"] = TaskStateToString(state);
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::string HandleStartChunkedTransfer(IpcServer& self, std::string_view, const json::Value& id, const json::Value& params) {
        if (!self.m_capture_enabled.load()) {
            json::Value res = json::Object{};
            res["accepted"] = false;
            res["reason"] = "ERR_IPC_CAPTURE_DISABLED";
            return MakeRpcResult(id, std::move(res)).dump();
        }
        std::string task_id = params["taskId"].as_string();
        if (task_id.empty()) {
            task_id = GenerateUuidV4();
        }
        task_id = PathSanitizer::SanitizeFileName(task_id);
        if (task_id.empty() || task_id.find("..") != std::string::npos) {
            task_id = GenerateUuidV4();
        }
        std::string filename = PathSanitizer::SanitizeFileName(params["filename"].as_string());
        if (filename.empty()) {
            filename = "browser_file_" + task_id.substr(0, 8);
        }
        int64_t total_bytes = params["totalBytes"].as_int64(0);
        std::string page_url = params["pageUrl"].as_string();
        std::string correlation_id = params["correlationId"].as_string();
        std::string custom_save_dir;
        if (params.contains("saveDir")) {
            std::string sd = params["saveDir"].as_string();
            if (!IsSafeSaveDir(sd)) {
                json::Value res = json::Object{};
                res["accepted"] = false;
                res["reason"] = "ERR_PATH_TRAVERSAL_REJECTED";
                return MakeRpcResult(id, std::move(res)).dump();
            }
            custom_save_dir = sd;
        }

        std::filesystem::path staging_dir = self.m_controller.GetConfig().temp_root_dir;
        std::error_code ec;
        std::filesystem::create_directories(staging_dir, ec);
        std::filesystem::path staging_file = staging_dir / ("staged_" + task_id + ".tmp");

        auto stream = std::make_shared<std::ofstream>(staging_file, std::ios::binary | std::ios::trunc);
        if (!stream->is_open()) {
            json::Value res = json::Object{};
            res["accepted"] = false;
            res["reason"] = "ERR_CANNOT_CREATE_STAGING_FILE";
            return MakeRpcResult(id, std::move(res)).dump();
        }

        {
            std::lock_guard<std::mutex> lk(self.m_staging_mutex);
            int64_t now_ms = NowEpochMs();
            for (auto sit = self.m_staging_sessions.begin(); sit != self.m_staging_sessions.end();) {
                if (now_ms - sit->second.created_at_ms > 300000) {
                    if (sit->second.file_stream && sit->second.file_stream->is_open()) {
                        sit->second.file_stream->close();
                    }
                    std::error_code ignore_ec;
                    std::filesystem::remove(sit->second.staging_path, ignore_ec);
                    sit = self.m_staging_sessions.erase(sit);
                } else {
                    ++sit;
                }
            }

            auto it = self.m_staging_sessions.find(task_id);
            if (it != self.m_staging_sessions.end()) {
                if (it->second.file_stream && it->second.file_stream->is_open()) {
                    it->second.file_stream->close();
                }
                std::filesystem::remove(it->second.staging_path, ec);
            }

            IpcServer::StagingSession sess;
            sess.task_id = task_id;
            sess.filename = filename;
            sess.page_url = page_url;
            sess.correlation_id = correlation_id.empty() ? task_id : correlation_id;
            sess.save_dir = custom_save_dir;
            sess.expected_total_bytes = static_cast<uint64_t>(std::max<int64_t>(0, total_bytes));
            sess.bytes_written = 0;
            sess.next_chunk_index = 0;
            sess.staging_path = staging_file;
            sess.file_stream = stream;
            sess.created_at_ms = now_ms;
            self.m_staging_sessions[task_id] = std::move(sess);
        }

        json::Value res = json::Object{};
        res["accepted"] = true;
        res["taskId"] = task_id;
        res["chunkSize"] = 262144;
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::string HandleTransferChunk(IpcServer& self, std::string_view, const json::Value& id, const json::Value& params) {
        std::string task_id = params["taskId"].as_string();
        int64_t chunk_index = params["chunkIndex"].as_int64(-1);
        std::string data_b64 = params["dataBase64"].as_string();
        std::vector<uint8_t> decoded = Base64Decode(data_b64);

        uint64_t bytes_written_total = 0;
        {
            std::lock_guard<std::mutex> lk(self.m_staging_mutex);
            auto it = self.m_staging_sessions.find(task_id);
            if (it == self.m_staging_sessions.end()) {
                json::Value res = json::Object{};
                res["received"] = false;
                res["error"] = "ERR_STAGING_SESSION_NOT_FOUND";
                return MakeRpcResult(id, std::move(res)).dump();
            }

            if (chunk_index < 0 || static_cast<uint32_t>(chunk_index) != it->second.next_chunk_index) {
                json::Value res = json::Object{};
                res["received"] = false;
                res["error"] = "ERR_CHUNK_OUT_OF_ORDER";
                return MakeRpcResult(id, std::move(res)).dump();
            }

            auto stream = it->second.file_stream;
            if (!stream || !stream->is_open()) {
                json::Value res = json::Object{};
                res["received"] = false;
                res["error"] = "ERR_STAGING_FILE_NOT_OPEN";
                return MakeRpcResult(id, std::move(res)).dump();
            }

            if (!decoded.empty()) {
                stream->write(reinterpret_cast<const char*>(decoded.data()), decoded.size());
                if (!stream->good()) {
                    stream->close();
                    std::error_code ec;
                    std::filesystem::remove(it->second.staging_path, ec);
                    self.m_staging_sessions.erase(it);
                    json::Value res = json::Object{};
                    res["received"] = false;
                    res["error"] = "ERR_DISK_WRITE_FAILED";
                    return MakeRpcResult(id, std::move(res)).dump();
                }
                it->second.bytes_written += decoded.size();
            }
            it->second.next_chunk_index = static_cast<uint32_t>(chunk_index + 1);
            bytes_written_total = it->second.bytes_written;
        }

        json::Value res = json::Object{};
        res["received"] = true;
        res["chunkIndex"] = chunk_index;
        res["bytesWritten"] = static_cast<int64_t>(bytes_written_total);
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::string HandleCompleteChunkedTransfer(IpcServer& self, std::string_view, const json::Value& id, const json::Value& params) {
        std::string task_id = params["taskId"].as_string();
        int64_t reported_bytes = params["totalBytes"].as_int64(0);

        IpcServer::StagingSession sess;
        {
            std::lock_guard<std::mutex> lk(self.m_staging_mutex);
            auto it = self.m_staging_sessions.find(task_id);
            if (it == self.m_staging_sessions.end()) {
                json::Value res = json::Object{};
                res["success"] = false;
                res["error"] = "ERR_STAGING_SESSION_NOT_FOUND";
                return MakeRpcResult(id, std::move(res)).dump();
            }
            sess = std::move(it->second);
            self.m_staging_sessions.erase(it);
        }

        if (sess.file_stream && sess.file_stream->is_open()) {
            sess.file_stream->flush();
            sess.file_stream->close();
        }

        if (sess.expected_total_bytes > 0 && sess.bytes_written != sess.expected_total_bytes) {
            std::error_code ec;
            std::filesystem::remove(sess.staging_path, ec);
            json::Value res = json::Object{};
            res["success"] = false;
            res["error"] = "ERR_CHUNKED_TRANSFER_SIZE_MISMATCH";
            return MakeRpcResult(id, std::move(res)).dump();
        }

        if (reported_bytes > 0 && sess.bytes_written != static_cast<uint64_t>(reported_bytes)) {
            std::error_code ec;
            std::filesystem::remove(sess.staging_path, ec);
            json::Value res = json::Object{};
            res["success"] = false;
            res["error"] = "ERR_CHUNKED_TRANSFER_SIZE_MISMATCH";
            return MakeRpcResult(id, std::move(res)).dump();
        }

        TaskModel t;
        t.task_id = sess.task_id;
        t.task_type = TaskType::kHttpFile;
        t.file_name = sess.filename;
        t.page_url = sess.page_url;
        t.save_dir = sess.save_dir;
        t.url = "blob:" + (sess.page_url.empty() ? "browser" : sess.page_url) + "#" + sess.task_id;
        t.correlation_id = sess.correlation_id;
        t.total_bytes = sess.bytes_written;

        if (self.m_is_headless.load()) {
            auto ingest_res = self.m_controller.IngestCompletedTask(std::move(t), sess.staging_path);
            if (!ingest_res.ok()) {
                std::error_code ec;
                std::filesystem::remove(sess.staging_path, ec);
                json::Value res = json::Object{};
                res["success"] = false;
                res["error"] = ingest_res.error->code + ": " + ingest_res.error->message;
                return MakeRpcResult(id, std::move(res)).dump();
            }
            json::Value res = json::Object{};
            res["success"] = true;
            res["taskId"] = ingest_res.value->task_id;
            res["fileName"] = ingest_res.value->file_name;
            res["saveDir"] = ingest_res.value->save_dir;
            res["totalBytes"] = static_cast<int64_t>(ingest_res.value->total_bytes);
            return MakeRpcResult(id, std::move(res)).dump();
        }

        t.part_path = PathSanitizer::PathToUtf8(sess.staging_path);
        t.downloaded_bytes = 0;
        if (t.save_dir.empty()) {
            const auto& settings = self.m_controller.GetSettings();
            t.save_dir = !settings.last_download_dir.empty()
                ? settings.last_download_dir
                : (settings.default_download_dir.empty()
                    ? self.m_controller.GetConfig().default_download_dir.string()
                    : settings.default_download_dir);
        }
        {
            std::lock_guard<std::mutex> lock(self.m_offer_mutex);
            self.m_gui_pending_offers[t.task_id] = t;
            if (self.m_offer_cb) {
                self.m_offer_cb(t);
            } else {
                self.m_pending_offers.push_back(t);
            }
        }

        json::Value res = json::Object{};
        res["success"] = true;
        res["taskId"] = t.task_id;
        res["fileName"] = t.file_name;
        res["saveDir"] = t.save_dir;
        res["totalBytes"] = static_cast<int64_t>(t.total_bytes);
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::string HandleAbortChunkedTransfer(IpcServer& self, std::string_view, const json::Value& id, const json::Value& params) {
        std::string task_id = params["taskId"].as_string();
        std::error_code ec;
        {
            std::lock_guard<std::mutex> lk(self.m_staging_mutex);
            auto it = self.m_staging_sessions.find(task_id);
            if (it != self.m_staging_sessions.end()) {
                if (it->second.file_stream && it->second.file_stream->is_open()) {
                    it->second.file_stream->close();
                }
                std::filesystem::remove(it->second.staging_path, ec);
                self.m_staging_sessions.erase(it);
            }
        }
        json::Value res = json::Object{};
        res["aborted"] = true;
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::string HandleDownloadBatchAdd(IpcServer& self, std::string_view, const json::Value& id, const json::Value& params) {
        std::vector<std::string> urls;
        for (const auto& u : params["urls"].as_array()) {
            std::string us = u.as_string();
            if (!us.empty()) urls.push_back(us);
        }
        std::map<std::string, std::string> hdrs, auth_hdrs;
        ExtractHeadersMap(params["headers"], hdrs, auth_hdrs);
        auto batch_res = self.m_controller.AddBatchTasks(urls, params["tabUrl"].as_string(), hdrs, auth_hdrs);
        json::Value res = json::Object{};
        json::Array task_ids;
        if (batch_res.ok()) {
            for (const auto& t : *batch_res.value) {
                task_ids.push_back(t.task_id);
            }
        }
        res["addedCount"] = static_cast<int64_t>(task_ids.size());
        res["taskIds"] = std::move(task_ids);
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::string HandleStreamPrewarm(IpcServer&, std::string_view, const json::Value& id, const json::Value& params) {
        std::string vid = params["videoId"].as_string();
        std::string url = params.contains("url") ? params["url"].as_string() : params["watchUrl"].as_string();
        std::string cookies = params.contains("cookies") ? params["cookies"].as_string() : "";
        stream::YouTubeStreamPrewarmer::Instance().PrewarmAsync(vid, url, cookies);
        json::Value res = json::Object{};
        res["prewarming"] = true;
        res["videoId"] = vid;
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::string HandleVideoLookupOrPoll(IpcServer&, std::string_view method, const json::Value& id, const json::Value& params) {
        std::string url = params.contains("url") ? params["url"].as_string() : params["watchUrl"].as_string();
        std::string vid = params["videoId"].as_string();
        if (vid.empty() && !url.empty()) {
            const auto vpos = url.find("v=");
            if (vpos != std::string::npos) {
                vid = url.substr(vpos + 2, 11);
            }
        }
        std::string cookies = params.contains("cookies") ? params["cookies"].as_string() : "";
        const bool is_private = params["private"].as_bool(false) || params["incognito"].as_bool(false);
        if (is_private) cookies.clear();

        auto& prewarmer = stream::YouTubeStreamPrewarmer::Instance();
        stream::PrewarmedVideoEntry entry;
        const auto wait_ms = (method == "video.poll")
            ? std::chrono::milliseconds(1500)
            : std::chrono::milliseconds(0);
        const bool ready = !vid.empty() && prewarmer.LookupEntry(vid, entry, wait_ms);
        if (!ready && method == "video.lookup" && !vid.empty()) {
            prewarmer.PrewarmAsync(vid, url, cookies);
        }

        json::Value res = json::Object{};
        res["token"] = vid;
        res["ready"] = ready;
        res["pending"] = !ready && !vid.empty();
        res["private"] = is_private;
        if (ready) {
            res["title"] = entry.title;
            json::Array qualities;
            for (const auto& [label, q] : entry.qualities_by_res) {
                json::Value qo = json::Object{};
                qo["label"] = label;
                qo["formatId"] = q.format_id;
                qo["height"] = static_cast<int64_t>(q.height);
                qo["ext"] = q.ext;
                qo["audioOnly"] = q.is_audio_only;
                qualities.push_back(std::move(qo));
            }
            res["qualities"] = std::move(qualities);
        }
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::string HandleStreamProbe(IpcServer& self, std::string_view, const json::Value& id, const json::Value& params) {
        std::string manifest_url = params["manifestUrl"].as_string();
        std::string cached_body = params["cachedManifestBody"].as_string();
        std::map<std::string, std::string> hdrs, auth_hdrs;
        ExtractHeadersMap(params["headers"], hdrs, auth_hdrs);

        auto probe_res = self.m_controller.ProbeStream(manifest_url, hdrs, auth_hdrs, cached_body);
        if (!probe_res.ok()) {
            return MakeRpcError(id, -32004, probe_res.error->code + ": " + probe_res.error->message).dump();
        }
        json::Value res = json::Object{};
        res["manifestUrl"] = probe_res.value->manifest_url;
        res["isLive"] = probe_res.value->is_live;
        json::Array tracks_arr;
        for (const auto& tr : probe_res.value->tracks) {
            json::Value tobj = json::Object{};
            tobj["id"] = tr.id;
            tobj["mediaType"] = tr.media_type;
            tobj["groupId"] = tr.group_id;
            tobj["language"] = tr.language;
            tobj["name"] = tr.name;
            tobj["codecs"] = tr.codecs;
            tobj["resolution"] = tr.resolution;
            tobj["bandwidth"] = tr.bandwidth;
            tobj["frameRate"] = tr.frame_rate;
            tobj["segmentsCount"] = tr.segments_count;
            tobj["durationSec"] = tr.duration_sec;
            tobj["encrypted"] = tr.encrypted;
            tobj["encryptionMethod"] = tr.encryption_method;
            tracks_arr.push_back(std::move(tobj));
        }
        res["tracks"] = std::move(tracks_arr);
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::optional<std::string> ValidateCachedManifestBody(
        const json::Value& id,
        std::string_view stream_type,
        std::string_view cached_body) {
        if (cached_body.empty()) return std::nullopt;
        std::string_view trimmed = cached_body;
        while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t' || trimmed.front() == '\r' || trimmed.front() == '\n')) {
            trimmed.remove_prefix(1);
        }
        if (stream_type == "HLS" && !trimmed.starts_with("#EXTM3U")) {
            return MakeRpcError(id, -32602, "ERR_STREAM_INVALID_MANIFEST: Manifest body does not begin with #EXTM3U").dump();
        }
        if (stream_type == "DASH" &&
            trimmed.find("<MPD") == std::string_view::npos &&
            trimmed.find("<mpd") == std::string_view::npos) {
            return MakeRpcError(id, -32602, "ERR_STREAM_INVALID_MANIFEST: Manifest body does not contain <MPD> root tag").dump();
        }
        return std::nullopt;
    }

    static std::string ResolveStreamFilename(
        const json::Value& params,
        bool is_explicit_youtube,
        const std::string& vid,
        const std::string& url,
        const std::string& out_fmt) {
        std::string title = params["pageTitle"].as_string();
        std::replace(title.begin(), title.end(), '/', '-');
        std::replace(title.begin(), title.end(), '\\', '-');
        auto yt_suffix = title.rfind(" - YouTube");
        if (yt_suffix != std::string::npos && yt_suffix + 10 == title.size()) {
            title = title.substr(0, yt_suffix);
        }
        if (is_explicit_youtube && !vid.empty()) {
            std::string pre_t = stream::YouTubeStreamPrewarmer::Instance().GetTitle(vid);
            if (!pre_t.empty() && (title.empty() || title == "video" || title == "youtube_video")) {
                title = pre_t;
            }
        }
        std::string file_name;
        auto is_fragment_name = [](const std::string& fn) {
            auto dot = fn.rfind('.');
            std::string stem = (dot == std::string::npos) ? fn : fn.substr(0, dot);
            if (stem.size() >= 4) return false;
            return std::any_of(stem.begin(), stem.end(), [](unsigned char c) { return !std::isalnum(c); });
        };
        if (params.contains("fileName") && !params["fileName"].as_string().empty() &&
            params["fileName"].as_string() != "video.mp4" && params["fileName"].as_string() != "youtube_video.mp4" &&
            !is_fragment_name(params["fileName"].as_string())) {
            std::string raw_fn = params["fileName"].as_string();
            std::replace(raw_fn.begin(), raw_fn.end(), '/', '-');
            std::replace(raw_fn.begin(), raw_fn.end(), '\\', '-');
            file_name = PathSanitizer::SanitizeFileName(raw_fn);
        } else if (!title.empty()) {
            std::string sanitized_title = PathSanitizer::SanitizeFileName(title);
            std::string dot_ext = "." + out_fmt;
            if (sanitized_title.size() > dot_ext.size() &&
                sanitized_title.substr(sanitized_title.size() - dot_ext.size()) == dot_ext) {
                file_name = sanitized_title;
            } else {
                file_name = sanitized_title + dot_ext;
            }
        }
        if (file_name.empty()) {
            std::string raw_target = url;
            auto qpos = raw_target.find('?');
            if (qpos != std::string::npos) raw_target = raw_target.substr(0, qpos);
            auto spos = raw_target.rfind('/');
            std::string leaf = (spos != std::string::npos) ? raw_target.substr(spos + 1) : "";
            if (!leaf.empty() && leaf.find('.') != std::string::npos) {
                file_name = PathSanitizer::SanitizeFileName(leaf);
            } else {
                file_name = "video." + out_fmt;
            }
        }
        return file_name;
    }

    static std::string HandleStreamAdd(IpcServer& self, std::string_view, const json::Value& id, const json::Value& params) {
        std::string stream_type = params["streamType"].as_string("HLS");
        std::string source_type = params["sourceType"].as_string();
        if (source_type == "YOUTUBE_EXTRACTION") {
            stream_type = "YOUTUBE";
        }
        std::string manifest_url = params["manifestUrl"].as_string();
        if (manifest_url.empty()) manifest_url = params["url"].as_string();
        std::string cached_body = params["cachedManifestBody"].as_string();
        if (cached_body.empty() && params.contains("extractorJson") && !params["extractorJson"].as_string().empty()) {
            cached_body = params["extractorJson"].as_string();
        }

        std::string low_url = manifest_url;
        for (char& c : low_url) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

        bool is_explicit_youtube = (source_type == "YOUTUBE_EXTRACTION" || stream_type == "YOUTUBE" ||
                                    low_url.find("youtube.com") != std::string::npos ||
                                    low_url.find("youtu.be") != std::string::npos ||
                                    low_url.find("googlevideo.com") != std::string::npos ||
                                    low_url.find("videoplayback") != std::string::npos ||
                                    !params["videoId"].as_string().empty());

        if (is_explicit_youtube && source_type != "HLS_MANIFEST" && source_type != "DASH_MANIFEST") {
            stream_type = "YOUTUBE";
        }

        std::string vid = params.contains("videoId") ? params["videoId"].as_string() : "";
        if (vid.empty() && is_explicit_youtube) {
            static const std::regex kVidRe(R"((?:v=|\/shorts\/|\/embed\/|youtu\.be\/)([a-zA-Z0-9_-]{11}))");
            std::smatch vm;
            if (std::regex_search(manifest_url, vm, kVidRe)) vid = vm[1].str();
            else if (std::regex_search(low_url, vm, kVidRe)) vid = vm[1].str();
        }

        std::string pre_v, pre_a, pre_res, pre_cookies;
        std::map<std::string, std::string> pre_vh, pre_ah;
        bool has_prewarmed_direct = false;
        if (is_explicit_youtube && !vid.empty()) {
            std::string req_res = params.contains("resolution") ? params["resolution"].as_string() : (params.contains("qualityId") ? params["qualityId"].as_string() : (params.contains("videoFilter") ? params["videoFilter"].as_string() : "best"));
            if (stream::YouTubeStreamPrewarmer::Instance().GetDirectUrls(vid, req_res, pre_v, pre_a, pre_res, &pre_cookies, &pre_vh, &pre_ah)) {
                has_prewarmed_direct = true;
            }
        }

        bool cached_has_direct = !cached_body.empty() && cached_body.find("\"videoUrl\":\"http") != std::string::npos;
        if (has_prewarmed_direct || !cached_has_direct) {
            std::string vu = has_prewarmed_direct ? pre_v : (params.contains("videoUrl") ? params["videoUrl"].as_string() : "");
            std::string au = has_prewarmed_direct ? pre_a : (params.contains("pairedAudioUrl") ? params["pairedAudioUrl"].as_string() : "");
            if (!vu.empty() || !au.empty()) {
                if (is_explicit_youtube) {
                    json::Object jdesc;
                    jdesc["radiumType"] = "YOUTUBE_STREAM";
                    jdesc["videoUrl"] = vu;
                    jdesc["audioUrl"] = au;
                    jdesc["watchUrl"] = params["tabUrl"].as_string();
                    jdesc["videoId"] = vid.empty() ? params["videoId"].as_string() : vid;
                    if (params.contains("resolution")) jdesc["resolution"] = params["resolution"].as_string();
                    else if (!pre_res.empty()) jdesc["resolution"] = pre_res;
                    if (params.contains("itag")) jdesc["selectedItag"] = params["itag"].as_int64(0);
                    else if (params.contains("selectedItag")) jdesc["selectedItag"] = params["selectedItag"].as_int64(0);
                    if (!pre_vh.empty()) {
                        json::Object vh_obj;
                        for (const auto& [k, v] : pre_vh) vh_obj[k] = v;
                        jdesc["videoHeaders"] = std::move(vh_obj);
                    }
                    if (!pre_ah.empty()) {
                        json::Object ah_obj;
                        for (const auto& [k, v] : pre_ah) ah_obj[k] = v;
                        jdesc["audioHeaders"] = std::move(ah_obj);
                    }
                    if (!pre_cookies.empty()) {
                        jdesc["cookies"] = pre_cookies;
                    }
                    cached_body = json::Value(std::move(jdesc)).dump();
                } else if (manifest_url.empty() || manifest_url == params["tabUrl"].as_string()) {
                    manifest_url = vu.empty() ? au : vu;
                    low_url = manifest_url;
                    for (char& c : low_url) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                }
            }
        }

        if (auto err = ValidateCachedManifestBody(id, stream_type, cached_body)) {
            return *err;
        }

        TaskModel t;

        bool is_youtube_watch = (is_explicit_youtube ||
                                 low_url.find("youtube.com/watch") != std::string::npos ||
                                 low_url.find("youtu.be/") != std::string::npos ||
                                 low_url.find("youtube.com/shorts/") != std::string::npos ||
                                 low_url.find("googlevideo.com") != std::string::npos ||
                                 low_url.find("videoplayback") != std::string::npos ||
                                 (!cached_body.empty() && (cached_body.find("\"radiumType\":\"YOUTUBE_STREAM\"") != std::string::npos || cached_body.find("\"fluxType\":\"YOUTUBE_STREAM\"") != std::string::npos || cached_body.find("\"fluxType\": \"YOUTUBE_STREAM\"") != std::string::npos)));

        bool is_direct_video = !is_youtube_watch &&
                               (stream_type == "HTTP_FILE" || source_type == "DIRECT_PROGRESSIVE" ||
                                low_url.find(".mp4") != std::string::npos || low_url.find(".webm") != std::string::npos ||
                                low_url.find(".mkv") != std::string::npos || low_url.find(".mov") != std::string::npos ||
                                low_url.find(".avi") != std::string::npos || low_url.find(".flv") != std::string::npos ||
                                low_url.find(".mp3") != std::string::npos || low_url.find(".m4a") != std::string::npos ||
                                low_url.find(".aac") != std::string::npos || low_url.find(".flac") != std::string::npos) &&
                               (low_url.find(".m3u8") == std::string::npos && low_url.find(".mpd") == std::string::npos);

        bool has_disguised_hls = (low_url.find("media=hls") != std::string::npos ||
                                  low_url.find("media%3dhls") != std::string::npos ||
                                  (low_url.find("key=") != std::string::npos && low_url.find("/hls2/") != std::string::npos) ||
                                  (low_url.find("key%3d") != std::string::npos && low_url.find("%2fhls2%2f") != std::string::npos));

        bool is_dash = !is_youtube_watch &&
                       (stream_type == "DASH" || low_url.find(".mpd") != std::string::npos ||
                        (!cached_body.empty() && (cached_body.find("<MPD") != std::string::npos || cached_body.find("<mpd") != std::string::npos)));

        bool is_hls = !is_youtube_watch &&
                      (stream_type == "HLS" || low_url.find(".m3u8") != std::string::npos || has_disguised_hls ||
                       (!cached_body.empty() && cached_body.find("#EXTM3U") != std::string::npos));

        if (is_youtube_watch) {
            t.task_type = TaskType::kStreamHls;
            t.category = "Video";
        } else if (is_direct_video && !is_dash && !is_hls) {
            t.task_type = TaskType::kHttpFile;
            bool is_audio = (low_url.find(".mp3") != std::string::npos || low_url.find(".m4a") != std::string::npos ||
                             low_url.find(".aac") != std::string::npos || low_url.find(".flac") != std::string::npos);
            t.category = is_audio ? "Audio" : "Video";
        } else if (is_dash) {
            t.task_type = TaskType::kStreamDash;
            t.category = "Video";
        } else if (is_hls) {
            t.task_type = TaskType::kStreamHls;
            t.category = "Video";
        } else {
            t.task_type = TaskType::kHttpFile;
        }
        t.url = manifest_url;
        t.page_url = params["tabUrl"].as_string();

        if (is_youtube_watch) {
            bool is_raw_googlevideo = (manifest_url.find("googlevideo.com") != std::string::npos ||
                                       manifest_url.find("videoplayback") != std::string::npos);
            if (is_raw_googlevideo) {
                if (!t.page_url.empty() && t.page_url.find("googlevideo.com") == std::string::npos) {
                    t.url = t.page_url;
                } else if (params.contains("watchUrl") && !params["watchUrl"].as_string().empty()) {
                    t.url = params["watchUrl"].as_string();
                } else if (params.contains("videoId") && !params["videoId"].as_string().empty()) {
                    t.url = "https://www.youtube.com/watch?v=" + params["videoId"].as_string();
                }
            }
        }

        std::string out_fmt = params["outputFormat"].as_string("mp4");
        t.file_name = ResolveStreamFilename(params, is_explicit_youtube, vid, t.url, out_fmt);
        ExtractHeadersMap(params["headers"], t.headers, t.auth_headers);

        if (params.contains("size")) {
            t.total_bytes = static_cast<uint64_t>(params["size"].as_int64(0));
        } else if (params.contains("fileSize")) {
            t.total_bytes = static_cast<uint64_t>(params["fileSize"].as_int64(0));
        } else if (params.contains("contentLength")) {
            t.total_bytes = static_cast<uint64_t>(params["contentLength"].as_int64(0));
        }

        t.stream_options.video_filter = params["videoFilter"].as_string("best");
        if ((t.stream_options.video_filter.empty() || t.stream_options.video_filter == "best") && params.contains("resolution")) {
            std::string res_str = params["resolution"].as_string();
            if (!res_str.empty() && res_str != "Auto" && res_str != "best") {
                t.stream_options.video_filter = res_str;
            }
        }
        if ((t.stream_options.video_filter.empty() || t.stream_options.video_filter == "best") && params.contains("qualityId")) {
            std::string qid_str = params["qualityId"].as_string();
            if (!qid_str.empty() && qid_str != "Auto" && qid_str != "best") {
                t.stream_options.video_filter = qid_str;
            }
        }
        t.stream_options.audio_filter = params["audioFilter"].as_string("best");
        t.stream_options.subtitle_filter = params["subtitleFilter"].as_string("all");
        t.stream_options.output_format = out_fmt;
        t.stream_options.custom_hls_key_hex = params["customKeyHex"].as_string("");
        t.stream_options.cached_manifest_body = cached_body;

        bool auto_start = self.m_is_headless.load();
        uint64_t client_click_ms = static_cast<uint64_t>(params["clientClickTime"].as_int64(0));
        t.correlation_id = params["correlationId"].as_string();
        std::string correlation_id = t.correlation_id;
        std::string raw_url = t.url;
        std::string raw_fn = t.file_name;
        std::string stream_res = t.stream_options.video_filter;
        std::string effective_type = is_explicit_youtube ? "YouTube" : (stream_type == "DASH" ? "DASH" : "HLS");

        if (!auto_start && !correlation_id.empty()) {
            const int64_t now_ms = NowEpochMs();
            std::lock_guard<std::mutex> lock(self.m_offer_mutex);
            auto seen_it = self.m_recent_offer_correlations.find(correlation_id);
            if (seen_it != self.m_recent_offer_correlations.end() &&
                now_ms - seen_it->second.created_at_ms <= 60000 &&
                self.m_gui_pending_offers.count(seen_it->second.task_id) > 0) {
                json::Value res = json::Object{};
                res["accepted"] = true;
                res["taskId"] = seen_it->second.task_id;
                res["fileName"] = seen_it->second.file_name;
                res["status"] = "PENDING";
                res["duplicateSuppressed"] = true;
                res["taskType"] = params.contains("sourceType") ? params["sourceType"].as_string() : TaskTypeToString(t.task_type);
                return MakeRpcResult(id, std::move(res)).dump();
            }
        }

        if (t.task_id.empty()) {
            t.task_id = GenerateUuidV4();
        }
        std::string task_id = t.task_id;

        diagnostics::StartupDiagnosticRecorder::Instance().StartSession(
            task_id, correlation_id, t.page_url, raw_url,
            raw_fn, effective_type, stream_res, 0, client_click_ms);
        diagnostics::StartupDiagnosticRecorder::Instance().RecordEvent(
            task_id, "Native messaging host receives the request",
            "NMH bridged stream.add (" + effective_type + ") to Radium core via named pipe");

        if (!auto_start) {
            if (t.save_dir.empty()) {
                const auto& settings = self.m_controller.GetSettings();
                t.save_dir = !settings.last_download_dir.empty()
                    ? settings.last_download_dir
                    : (settings.default_download_dir.empty() ? self.m_controller.GetConfig().default_download_dir.string() : settings.default_download_dir);
            }
            IpcServer::SpeculativeDecisionCallback spec_cb;
            {
                std::lock_guard<std::mutex> lock(self.m_offer_mutex);
                if (!correlation_id.empty()) {
                    self.m_recent_offer_correlations[correlation_id] = {t.task_id, t.file_name, NowEpochMs()};
                }
                self.m_gui_pending_offers[t.task_id] = t;
                spec_cb = self.m_speculative_cb;
            }
            if (spec_cb) {
                auto spec_res = self.m_controller.BeginSpeculativeOffer(t, std::move(spec_cb));
                if (!spec_res.ok()) {
                    std::lock_guard<std::mutex> lock(self.m_offer_mutex);
                    if (self.m_offer_cb) {
                        self.m_offer_cb(t);
                    } else {
                        self.m_pending_offers.push_back(t);
                    }
                }
            } else {
                std::lock_guard<std::mutex> lock(self.m_offer_mutex);
                if (self.m_offer_cb) {
                    self.m_offer_cb(t);
                } else {
                    self.m_pending_offers.push_back(t);
                }
            }
            json::Value res = json::Object{};
            res["accepted"] = true;
            res["taskId"] = t.task_id;
            res["fileName"] = t.file_name;
            res["status"] = "PENDING";
            res["taskType"] = params.contains("sourceType") ? params["sourceType"].as_string() : TaskTypeToString(t.task_type);
            return MakeRpcResult(id, std::move(res)).dump();
        }

        auto add_res = self.m_controller.AddTask(std::move(t), auto_start, false);
        if (!add_res.ok()) {
            return MakeRpcError(id, -32602, add_res.error->code + ": " + add_res.error->message).dump();
        }

        json::Value res = json::Object{};
        res["accepted"] = true;
        res["taskId"] = add_res.value->task_id;
        res["fileName"] = add_res.value->file_name;
        res["status"] = TaskStateToString(add_res.value->state);
        res["taskType"] = params.contains("sourceType") ? params["sourceType"].as_string() : TaskTypeToString(add_res.value->task_type);
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::string HandleTaskList(IpcServer& self, std::string_view, const json::Value& id, const json::Value&) {
        json::Array arr;
        for (const auto& t : self.m_controller.ListTasks()) {
            arr.push_back(TaskToJson(t));
        }
        json::Value res = json::Object{};
        res["tasks"] = std::move(arr);
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static std::string HandleTaskControl(IpcServer& self, std::string_view, const json::Value& id, const json::Value& params) {
        std::string tid = params["taskId"].as_string();
        std::string action = params["action"].as_string();
        if (action == "clearCompleted") {
            auto cr = self.m_controller.ClearCompletedHistory();
            json::Value res = json::Object{};
            res["ok"] = cr.ok();
            res["clearedCount"] = cr.ok() ? static_cast<int64_t>(*cr.value) : 0;
            return MakeRpcResult(id, std::move(res)).dump();
        }
        if (action == "pauseAll") {
            self.m_controller.PauseAllTasks();
            json::Value res = json::Object{};
            res["ok"] = true;
            return MakeRpcResult(id, std::move(res)).dump();
        }
        if (action == "resumeAll" || action == "startAll") {
            self.m_controller.StartAllTasks();
            json::Value res = json::Object{};
            res["ok"] = true;
            return MakeRpcResult(id, std::move(res)).dump();
        }

        Result<void> r = Result<void>::Err("ERR_INVALID_ACTION", "Unknown action");
        if (action == "start") r = self.m_controller.StartTask(tid);
        else if (action == "pause") r = self.m_controller.PauseTask(tid);
        else if (action == "resume") r = self.m_controller.ResumeTask(tid);
        else if (action == "cancel") r = self.m_controller.CancelTask(tid);
        else if (action == "retry") r = self.m_controller.RetryTask(tid);
        else if (action == "remove") r = self.m_controller.RemoveTask(tid, params["deleteFile"].as_bool(false));
        else if (action == "refreshUrl") {
            std::map<std::string, std::string> hdrs, auth_hdrs;
            ExtractHeadersMap(params["headers"], hdrs, auth_hdrs);
            r = self.m_controller.RefreshTaskUrl(tid, params["newUrl"].as_string(), hdrs, auth_hdrs);
        }
        if (!r.ok()) {
            return MakeRpcError(id, -32005, r.error->code + ": " + r.error->message).dump();
        }
        json::Value res = json::Object{};
        res["ok"] = true;
        return MakeRpcResult(id, std::move(res)).dump();
    }

    static const std::unordered_map<std::string_view, HandlerFn>& Handlers() {
        static const std::unordered_map<std::string_view, HandlerFn> kHandlers = {
            {"system.handshake", &HandleSystemHandshake},
            {"download.offer", &HandleDownloadOffer},
            {"download.getDecision", &HandleDownloadGetDecision},
            {"download.startChunkedTransfer", &HandleStartChunkedTransfer},
            {"download.transferChunk", &HandleTransferChunk},
            {"download.completeChunkedTransfer", &HandleCompleteChunkedTransfer},
            {"download.abortChunkedTransfer", &HandleAbortChunkedTransfer},
            {"download.batchAdd", &HandleDownloadBatchAdd},
            {"stream.prewarm", &HandleStreamPrewarm},
            {"video.lookup", &HandleVideoLookupOrPoll},
            {"video.poll", &HandleVideoLookupOrPoll},
            {"stream.probe", &HandleStreamProbe},
            {"stream.add", &HandleStreamAdd},
            {"task.list", &HandleTaskList},
            {"task.control", &HandleTaskControl},
        };
        return kHandlers;
    }
};

std::string IpcServer::HandleJsonRpcMessage(std::string_view raw_json) {
    if (raw_json.empty() || raw_json.size() > 1048576) {
        return MakeRpcError(nullptr, -32600, "Message size out of bounds").dump();
    }
    if (LooksLikeHttpRequest(raw_json)) {
        return MakeRpcError(nullptr, -32600, "ERR_IPC_HTTP_CSRF_REJECTED").dump();
    }

    json::Value req;
    try {
        req = json::Parse(raw_json);
    } catch (const std::exception& e) {
        return MakeRpcError(nullptr, -32700, std::string("Parse error: ") + e.what()).dump();
    }

    if (!req.is_object() || req["jsonrpc"].as_string() != "2.0") {
        return MakeRpcError(req["id"], -32600, "Invalid JSON-RPC 2.0 envelope").dump();
    }

    if (m_require_session_token.load(std::memory_order_acquire) && !m_session_token.empty()) {
        std::string provided = req["authToken"].as_string();
        if (provided.empty() && req["params"].is_object()) {
            provided = req["params"]["authToken"].as_string();
        }
        if (!ConstantTimeEquals(provided, m_session_token)) {
            return MakeRpcError(req["id"], -32001, "ERR_IPC_UNAUTHORIZED").dump();
        }
    }

    const json::Value id = req["id"];
    const std::string method = req["method"].as_string();
    const json::Value& params = req["params"];

    const auto& handlers = IpcRpcDispatch::Handlers();
    auto it = handlers.find(method);
    if (it == handlers.end()) {
        return MakeRpcError(id, -32601, "Method not found: " + method).dump();
    }
    return it->second(*this, method, id, params);
}

} // namespace radium::ipc
