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
#include "common/path_sanitizer.hpp"
#include "common/version.hpp"
#include "core/download_controller.hpp"
#include "packs/specialized_packs.hpp"

namespace {

void PrintUsage() {
    std::cout
        << "Radium CLI v" << RADIUM_VERSION_STRING << "\n"
        << "Usage:\n"
        << "  radium-cli download <url> [--out <dir>] [--connections <n>] [--json]\n"
        << "  radium-cli stream <url> [--out <dir>] [--json]\n"
        << "  radium-cli verify <file> [--sha256 <hex> | --crc32 <hex>] [--json]\n"
        << "  radium-cli extract <archive> [--out <dir>] [--json]\n"
        << "  radium-cli tasks [--db <path>] [--json]\n"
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

    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--out" && i + 1 < argc) out_dir = argv[++i];
        else if (a == "--db" && i + 1 < argc) db_path = argv[++i];
        else if (a == "--connections" && i + 1 < argc) connections = static_cast<uint32_t>(std::stoul(argv[++i]));
        else if (a == "--sha256" && i + 1 < argc) expected_sha256 = argv[++i];
        else if (a == "--crc32" && i + 1 < argc) expected_crc32 = argv[++i];
        else if (a == "--json") json_out = true;
        else if (target.empty() && !a.empty() && a[0] != '-') target = a;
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

    if (cmd == "tasks") {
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

    if (cmd == "download" || cmd == "stream") {
        if (target.empty()) {
            std::cerr << "Missing URL.\n";
            controller.Shutdown();
            return 2;
        }
        radium::TaskModel tm;
        tm.url = target;
        tm.save_dir = radium::PathSanitizer::PathToUtf8(out_dir);
        tm.max_connections = connections;
        if (cmd == "stream") tm.task_type = radium::TaskType::kStreamHls;
        auto add_res = controller.AddTask(std::move(tm), true);
        if (!add_res.ok()) {
            std::cerr << "AddTask failed: " << (add_res.error ? add_res.error->message : "unknown") << "\n";
            controller.Shutdown();
            return 1;
        }
        const std::string tid = add_res.value->task_id;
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
