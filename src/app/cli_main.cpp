// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Standalone Console CLI (`radium-cli`)
#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "archive/zip_preview.hpp"
#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"
#include "common/logger.hpp"
#include "common/path_sanitizer.hpp"
#include "common/version.hpp"
#include "core/download_controller.hpp"
#include "packs/specialized_packs.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#endif

namespace {

int RunLoopbackRemoteCommand(
    const std::string& cmd,
    const std::string& target,
    const std::filesystem::path& out_dir,
    uint16_t port,
    const std::string& token) {
    (void)out_dir;
#ifdef _WIN32
    if (token.empty()) {
        std::cerr << "Error: --remote-port requires --token <bearer_token>.\n";
        return 2;
    }
    std::string method = "GET";
    std::string path = "/api/tasks";
    std::string body;
    if (cmd == "list" || cmd == "tasks") {
        method = "GET";
        path = "/api/tasks";
    } else if (cmd == "add" || cmd == "download") {
        if (target.empty()) {
            std::cerr << "Missing URL for remote " << cmd << ".\n";
            return 2;
        }
        method = "POST";
        path = "/api/add";
        radium::json::Object req;
        req["url"] = target;
        body = radium::json::Value(std::move(req)).dump();
    } else if (cmd == "pause" || cmd == "resume" || cmd == "remove") {
        if (target.empty()) {
            std::cerr << "Missing task_id for remote " << cmd << ".\n";
            return 2;
        }
        method = "POST";
        path = "/api/" + cmd;
        radium::json::Object req;
        req["id"] = target;
        body = radium::json::Value(std::move(req)).dump();
    } else {
        std::cerr << "Unsupported command in --remote-port mode: " << cmd << "\n";
        return 2;
    }

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::cerr << "WSAStartup failed.\n";
        return 1;
    }
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        WSACleanup();
        std::cerr << "Failed to create loopback socket.\n";
        return 1;
    }
    DWORD timeout_ms = 5000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK); // Strictly 127.0.0.1 only
    if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        closesocket(s);
        WSACleanup();
        std::cerr << "Failed to connect to running Radium on 127.0.0.1:" << port << "\n";
        return 1;
    }

    std::string req = method + " " + path + " HTTP/1.1\r\n"
                      "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
                      "Authorization: Bearer " + token + "\r\n"
                      "Content-Type: application/json\r\n"
                      "Content-Length: " + std::to_string(body.size()) + "\r\n"
                      "Connection: close\r\n\r\n" + body;
    send(s, req.data(), static_cast<int>(req.size()), 0);
    std::string resp;
    char buf[4096];
    int n = 0;
    while ((n = recv(s, buf, sizeof(buf), 0)) > 0) {
        resp.append(buf, static_cast<size_t>(n));
    }
    closesocket(s);
    WSACleanup();

    const size_t sep = resp.find("\r\n\r\n");
    const std::string status_line = resp.substr(0, resp.find("\r\n"));
    const std::string resp_body = (sep == std::string::npos) ? "" : resp.substr(sep + 4);
    if (!resp_body.empty()) std::cout << resp_body << "\n";
    return (status_line.find(" 200 ") != std::string::npos || status_line.find(" 201 ") != std::string::npos) ? 0 : 1;
#else
    (void)cmd; (void)target; (void)out_dir; (void)port; (void)token;
    return 1;
#endif
}

void PrintUsage() {
    std::cout
        << "Radium CLI v" << RADIUM_VERSION_STRING << "\n"
        << "Usage:\n"
        << "  radium-cli add <url> [--out <dir>] [--connections <n>] [--db <path>] [--remote-port <p> --token <t>] [--json]\n"
        << "  radium-cli list [--db <path>] [--remote-port <p> --token <t>] [--json]\n"
        << "  radium-cli status <task_id> [--db <path>] [--json]\n"
        << "  radium-cli pause <task_id> [--db <path>] [--json]\n"
        << "  radium-cli resume <task_id> [--db <path>] [--json]\n"
        << "  radium-cli remove <task_id> [--db <path>] [--json]\n"
        << "  radium-cli download <url> [--out <dir>] [--connections <n>] [--json]\n"
        << "  radium-cli stream <url> [--out <dir>] [--json]\n"
        << "  radium-cli verify <file> [--sha256 <hex> | --crc32 <hex>] [--json]\n"
        << "  radium-cli extract <archive> [--out <dir>] [--json]\n"
        << "  radium-cli tasks [--db <path>] [--json]\n"
        << "  radium-cli /d <url> [/p <dir>] [/f <name>] [/n] [/a] [/s] [/q]  (IDM-compatible switches)\n"
        << "  radium-cli --version\n";
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        PrintUsage();
        return 0;
    }

    std::string cmd = argv[1];
    if (cmd == "--version" || cmd == "-v") {
        std::cout << "radium-cli " << RADIUM_VERSION_STRING << "\n";
        return 0;
    }
    if (cmd == "--help" || cmd == "-h") {
        PrintUsage();
        return 0;
    }

    std::string target;
    std::filesystem::path exe_dir = radium::PathSanitizer::GetExecutableDir(argv[0]);
    std::filesystem::path app_data = radium::PathSanitizer::GetDefaultAppDataDir();
    std::filesystem::path db_path = app_data / "state.db";
    std::filesystem::path out_dir = radium::PathSanitizer::GetDefaultDownloadsDir(exe_dir);
    uint32_t connections = 8;
    bool json_out = false;
    std::string expected_sha256;
    std::string expected_crc32;
    std::string custom_file_name;
    bool idm_silent = false;
    bool idm_queue_only = false;
    uint16_t remote_port = 0;
    std::string remote_token;

    // IDM-compatible Windows switch normalization: /d <url> [/p <dir>] [/f <name>] [/n] [/a] [/s] [/q]
    auto is_idm_switch = [](const std::string& s) {
        return s.size() == 2 && (s[0] == '/' || s[0] == '-') &&
               (s[1] == 'd' || s[1] == 'D' || s[1] == 'p' || s[1] == 'P' ||
                s[1] == 'f' || s[1] == 'F' || s[1] == 'n' || s[1] == 'N' ||
                s[1] == 'a' || s[1] == 'A' || s[1] == 's' || s[1] == 'S' ||
                s[1] == 'q' || s[1] == 'Q');
    };
    if (is_idm_switch(cmd)) {
        cmd = "download";
        for (int i = 1; i < argc; ++i) {
            std::string a = argv[i];
            if ((a == "/d" || a == "/D" || a == "-d") && i + 1 < argc) target = argv[++i];
            else if ((a == "/p" || a == "/P" || a == "-p") && i + 1 < argc) out_dir = argv[++i];
            else if ((a == "/f" || a == "/F" || a == "-f") && i + 1 < argc) custom_file_name = argv[++i];
            else if (a == "/n" || a == "/N" || a == "-n") idm_silent = true;
            else if (a == "/a" || a == "/A" || a == "-a") idm_queue_only = true;
            else if (a == "/s" || a == "/S" || a == "-s") idm_queue_only = false;
            else if (a == "/q" || a == "/Q" || a == "-q") { (void)idm_silent; }
            else if (a == "--json") json_out = true;
        }
    } else {
        for (int i = 2; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "--out" && i + 1 < argc) out_dir = argv[++i];
            else if (a == "--db" && i + 1 < argc) db_path = argv[++i];
            else if (a == "--connections" && i + 1 < argc) {
                try {
                    auto n = std::stoul(argv[++i]);
                    connections = static_cast<uint32_t>(std::clamp<unsigned long>(n, 1UL, 32UL));
                } catch (const std::exception& ex) {
                    RADIUM_LOG_WARN("CLI", std::string("Invalid --connections value, defaulting to 8: ") + ex.what());
                    connections = 8;
                }
            }
            else if (a == "--sha256" && i + 1 < argc) expected_sha256 = argv[++i];
            else if (a == "--crc32" && i + 1 < argc) expected_crc32 = argv[++i];
            else if (a == "--remote-port" && i + 1 < argc) {
                try {
                    const auto p = std::stoul(argv[++i]);
                    if (p > 0 && p <= 65535) remote_port = static_cast<uint16_t>(p);
                } catch (const std::exception&) {}
            }
            else if (a == "--token" && i + 1 < argc) remote_token = argv[++i];
            else if (a == "--json") json_out = true;
            else if (target.empty() && !a.empty() && a[0] != '-') target = a;
        }
    }

    if (cmd == "verify") {
        if (target.empty()) {
            std::cerr << "Missing file path for verify.\n";
            return 2;
        }
        auto sha = radium::CryptoUtils::ComputeFileSha256Hex(target);
        auto crc = radium::CryptoUtils::ComputeFileCrc32Hex(target);
        if (!sha.ok() || !crc.ok()) {
            std::cerr << "Failed to hash file: " << target << "\n";
            return 1;
        }
        bool ok = true;
        if (!expected_sha256.empty()) ok = ok && (*sha.value == expected_sha256);
        if (!expected_crc32.empty()) ok = ok && (*crc.value == expected_crc32);
        if (json_out) {
            radium::json::Object obj;
            obj["file"] = target;
            obj["sha256"] = *sha.value;
            obj["crc32"] = *crc.value;
            obj["verified"] = ok;
            std::cout << radium::json::Value(std::move(obj)).dump() << "\n";
        } else {
            std::cout << "SHA-256: " << *sha.value << "\nCRC32:   " << *crc.value << "\n";
        }
        return ok ? 0 : 3;
    }

    if (cmd == "extract") {
        if (target.empty()) {
            std::cerr << "Missing archive path for extract.\n";
            return 2;
        }
        auto res = radium::archive::ArchiveExtractor::ExtractArchive(target, out_dir);
        if (!res.ok()) {
            std::cerr << "Extract failed: " << (res.error ? res.error->message : "unknown") << "\n";
            return 1;
        }
        if (json_out) {
            radium::json::Object obj;
            obj["ok"] = true;
            obj["destination"] = radium::PathSanitizer::PathToUtf8(*res.value);
            std::cout << radium::json::Value(std::move(obj)).dump() << "\n";
        } else {
            std::cout << "Extracted to: " << radium::PathSanitizer::PathToUtf8(*res.value) << "\n";
        }
        return 0;
    }

    if (remote_port > 0) {
        return RunLoopbackRemoteCommand(cmd, target, out_dir, remote_port, remote_token);
    }

    radium::ControllerConfig cfg;
    cfg.state_db_path = db_path;
    cfg.default_download_dir = out_dir;
    cfg.temp_root_dir = db_path.parent_path() / "tmp";
    cfg.nm3u8dl_binary_path = radium::PathSanitizer::FindWorkerBinary("N_m3u8DL-RE", exe_dir);
    cfg.ffmpeg_binary_path = radium::PathSanitizer::FindWorkerBinary("ffmpeg", exe_dir);

    radium::DownloadController controller(cfg);
    auto init_res = controller.Initialize();
    if (!init_res.ok()) {
        std::cerr << "Controller init failed: " << (init_res.error ? init_res.error->message : "unknown") << "\n";
        return 1;
    }

    if (cmd == "tasks" || cmd == "list") {
        auto list = controller.ListTasks();
        if (json_out) {
            radium::json::Array arr;
            for (const auto& t : list) {
                radium::json::Object o;
                o["id"] = t.task_id;
                o["url"] = t.url;
                o["file"] = t.file_name;
                o["state"] = radium::TaskStateToString(t.state);
                o["downloaded"] = static_cast<int64_t>(t.downloaded_bytes);
                o["total"] = static_cast<int64_t>(t.total_bytes);
                arr.push_back(radium::json::Value(std::move(o)));
            }
            std::cout << radium::json::Value(std::move(arr)).dump() << "\n";
        } else {
            for (const auto& t : list) {
                std::cout << t.task_id << " [" << radium::TaskStateToString(t.state) << "] " << t.file_name << "\n";
            }
        }
        controller.Shutdown();
        return 0;
    }

    if (cmd == "add") {
        if (target.empty()) {
            std::cerr << "Missing URL for add.\n";
            controller.Shutdown();
            return 2;
        }
        radium::TaskModel tm;
        tm.url = target;
        tm.save_dir = radium::PathSanitizer::PathToUtf8(out_dir);
        if (!custom_file_name.empty()) {
            tm.file_name = radium::PathSanitizer::SanitizeFileName(custom_file_name);
        }
        tm.max_connections = connections;
        auto add_res = controller.AddTask(std::move(tm), /*start_immediately=*/false);
        if (!add_res.ok()) {
            if (json_out) {
                radium::json::Object o;
                o["ok"] = false;
                o["error"] = add_res.error ? add_res.error->message : "AddTask failed";
                std::cout << radium::json::Value(std::move(o)).dump() << "\n";
            } else {
                std::cerr << "Add failed: " << (add_res.error ? add_res.error->message : "unknown") << "\n";
            }
            controller.Shutdown();
            return 1;
        }
        if (json_out) {
            radium::json::Object o;
            o["ok"] = true;
            o["id"] = add_res.value->task_id;
            o["file"] = add_res.value->file_name;
            o["state"] = radium::TaskStateToString(add_res.value->state);
            std::cout << radium::json::Value(std::move(o)).dump() << "\n";
        } else {
            std::cout << add_res.value->task_id << " [" << radium::TaskStateToString(add_res.value->state) << "] " << add_res.value->file_name << "\n";
        }
        controller.Shutdown();
        return 0;
    }

    if (cmd == "status") {
        if (target.empty()) {
            std::cerr << "Missing task_id for status.\n";
            controller.Shutdown();
            return 2;
        }
        auto t = controller.GetTask(target);
        if (!t.has_value()) {
            if (json_out) {
                radium::json::Object o;
                o["ok"] = false;
                o["error"] = "Task not found";
                std::cout << radium::json::Value(std::move(o)).dump() << "\n";
            } else {
                std::cerr << "Task not found: " << target << "\n";
            }
            controller.Shutdown();
            return 3;
        }
        if (json_out) {
            radium::json::Object o;
            o["ok"] = true;
            o["id"] = t->task_id;
            o["url"] = t->url;
            o["file"] = t->file_name;
            o["state"] = radium::TaskStateToString(t->state);
            o["downloaded"] = static_cast<int64_t>(t->downloaded_bytes);
            o["total"] = static_cast<int64_t>(t->total_bytes);
            o["status_detail"] = t->status_detail;
            std::cout << radium::json::Value(std::move(o)).dump() << "\n";
        } else {
            std::cout << t->task_id << " [" << radium::TaskStateToString(t->state) << "] "
                      << t->file_name << " (" << t->downloaded_bytes << "/" << t->total_bytes << ")\n";
        }
        controller.Shutdown();
        return 0;
    }

    if (cmd == "pause" || cmd == "resume" || cmd == "remove") {
        if (target.empty()) {
            std::cerr << "Missing task_id for " << cmd << ".\n";
            controller.Shutdown();
            return 2;
        }
        radium::Result<void> r = radium::Result<void>::Err("ERR_INVALID", "Invalid action");
        if (cmd == "pause") r = controller.PauseTask(target);
        else if (cmd == "resume") r = controller.ResumeTask(target);
        else if (cmd == "remove") r = controller.RemoveTask(target, false);
        if (json_out) {
            radium::json::Object o;
            o["ok"] = r.ok();
            o["id"] = target;
            o["action"] = cmd;
            if (!r.ok()) o["error"] = r.error ? r.error->message : "Action failed";
            std::cout << radium::json::Value(std::move(o)).dump() << "\n";
        } else if (r.ok()) {
            std::cout << target << " -> " << cmd << " OK\n";
        } else {
            std::cerr << cmd << " failed: " << (r.error ? r.error->message : "unknown") << "\n";
        }
        controller.Shutdown();
        return r.ok() ? 0 : 1;
    }

    if (cmd == "download" || cmd == "stream") {
        if (target.empty()) {
            std::cerr << "Missing URL.\n";
            controller.Shutdown();
            return 2;
        }
        radium::TaskModel tm;
        tm.url = target;
        tm.save_dir = radium::PathSanitizer::PathToUtf8(out_dir);
        if (!custom_file_name.empty()) {
            tm.file_name = radium::PathSanitizer::SanitizeFileName(custom_file_name);
        }
        tm.max_connections = connections;
        if (cmd == "stream") tm.task_type = radium::TaskType::kStreamHls;
        auto add_res = controller.AddTask(std::move(tm), !idm_queue_only);
        if (!add_res.ok()) {
            std::cerr << "AddTask failed: " << (add_res.error ? add_res.error->message : "unknown") << "\n";
            controller.Shutdown();
            return 1;
        }
        const std::string tid = add_res.value->task_id;
        if (idm_queue_only) {
            if (json_out) {
                radium::json::Object obj;
                obj["task_id"] = tid;
                obj["queued"] = true;
                std::cout << radium::json::Value(std::move(obj)).dump() << "\n";
            } else {
                std::cout << tid << " -> QUEUED\n";
            }
            controller.Shutdown();
            return 0;
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(300000);
        std::optional<radium::TaskModel> final_t;
        while (std::chrono::steady_clock::now() < deadline) {
            final_t = controller.GetTask(tid);
            if (final_t.has_value() &&
                (final_t->state == radium::TaskState::kCompleted ||
                 final_t->state == radium::TaskState::kFailed ||
                 final_t->state == radium::TaskState::kCanceled)) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        const bool ok = final_t.has_value() && final_t->state == radium::TaskState::kCompleted;
        if (json_out) {
            radium::json::Object obj;
            obj["task_id"] = tid;
            obj["ok"] = ok;
            if (final_t.has_value()) {
                obj["state"] = radium::TaskStateToString(final_t->state);
                obj["file"] = final_t->file_name;
                obj["bytes"] = static_cast<int64_t>(final_t->downloaded_bytes);
            }
            std::cout << radium::json::Value(std::move(obj)).dump() << "\n";
        } else if (final_t.has_value()) {
            std::cout << tid << " -> " << radium::TaskStateToString(final_t->state)
                      << " (" << final_t->file_name << ", " << final_t->downloaded_bytes << " bytes)\n";
        }
        controller.Shutdown();
        return ok ? 0 : 1;
    }

    PrintUsage();
    controller.Shutdown();
    return 2;
}
