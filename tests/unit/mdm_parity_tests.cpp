// SPDX-License-Identifier: Apache-2.0
#include "archive/external_archive_extractor.hpp"
#include "engine_stream/stream_prefetch_proxy.hpp"
#include "remote/aria2_notify.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

void TestExternalArchiveExtractor() {
    using namespace radium::archive;

    auto cands = Get7ZipCandidatePaths([](std::string_view var) -> std::optional<std::string> {
        if (var == "ProgramFiles") return R"(C:\Program Files)";
        if (var == "PATH") return R"(C:\tools)";
        return std::nullopt;
    });
    Check(!cands.empty(), "7-Zip candidate discovery returns entries");
    bool has_pf = false;
    bool has_peazip = false;
    for (const auto& p : cands) {
        const std::string s = p.generic_string();
        if (s.find("7-Zip/7z.exe") != std::string::npos) has_pf = true;
        if (s.find("PeaZip") != std::string::npos) has_peazip = true;
    }
    Check(has_pf, "Program Files 7-Zip candidate included");
    Check(has_peazip, "PeaZip fallback candidate included");

    auto args = Build7ZipExtractArgs("demo.7z", "staging", false);
    Check(std::find(args.begin(), args.end(), "x") != args.end(), "extract mode passes x");
    Check(std::find(args.begin(), args.end(), "-y") != args.end(), "extract mode passes -y");
    bool has_password_flag = false;
    for (const auto& a : args) {
        if (a.size() >= 2 && a[0] == '-' && a[1] == 'p') has_password_flag = true;
    }
    Check(!has_password_flag, "password is never placed on command line");

    const auto root = std::filesystem::temp_directory_path() / "radium_ext_extract_test";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root / "dir", ec);
    {
        std::ofstream f(root / "dir" / "ok.bin", std::ios::binary);
        f << std::string(128, 'Z');
    }

    auto ok = ValidateExtractedTree(root, ExtractLimits{1024, 10, 5000});
    Check(ok.ok() && ok.value.has_value() && ok.value->extracted_files == 1 && ok.value->extracted_bytes == 128,
          "ValidateExtractedTree accepts valid tree");

    auto too_big = ValidateExtractedTree(root, ExtractLimits{64, 10, 5000});
    Check(!too_big.ok(), "ValidateExtractedTree enforces byte limit");

    std::filesystem::remove_all(root, ec);
}

void TestAria2Notifications() {
    using namespace radium::remote;

    Aria2Snapshot s1;
    s1.rows = {
        {"g1", "active", false},
        {"g2", "waiting", false},
        {"g3", "active", false},
    };
    const auto seen = Aria2SeenState::FromSnapshot(s1);

    Aria2Snapshot s2;
    s2.rows = {
        {"g1", "paused", false},   // -> onDownloadPause
        {"g2", "active", true},    // -> onDownloadStart + onBtDownloadComplete
        // g3 disappeared while active -> onDownloadStop
        {"g4", "complete", false}, // new + complete -> onDownloadStart + onDownloadComplete
        {"g5", "error", false},    // new + error -> onDownloadStart + onDownloadError
    };
    auto notes = DiffAria2Notifications(seen, s2);

    auto has = [&](const char* method, const char* gid) {
        for (const auto& n : notes) {
            if (n.method == method && n.gid == gid) return true;
        }
        return false;
    };

    Check(has("aria2.onDownloadPause", "g1"), "active->paused emits onDownloadPause");
    Check(has("aria2.onDownloadStart", "g2"), "waiting->active emits onDownloadStart");
    Check(has("aria2.onBtDownloadComplete", "g2"), "bt seeder transition emits onBtDownloadComplete");
    Check(has("aria2.onDownloadStop", "g3"), "removed active task emits onDownloadStop");
    Check(has("aria2.onDownloadStart", "g4") && has("aria2.onDownloadComplete", "g4"),
          "new complete task emits start+complete");
    Check(has("aria2.onDownloadStart", "g5") && has("aria2.onDownloadError", "g5"),
          "new error task emits start+error");

    const std::string json_frame = FormatAria2NotificationJson({"aria2.onDownloadComplete", "g4"});
    Check(json_frame.find("aria2.onDownloadComplete") != std::string::npos &&
          json_frame.find("g4") != std::string::npos &&
          json_frame.find("2.0") != std::string::npos,
          "FormatAria2NotificationJson emits valid JSON-RPC 2.0 frame");
}

#ifdef _WIN32
std::string RawLoopbackGet(uint16_t port, const std::string& path) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return {};
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        closesocket(s);
        return {};
    }
    const std::string req = "GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
    send(s, req.data(), static_cast<int>(req.size()), 0);
    std::string resp;
    char buf[1024];
    int n = 0;
    while ((n = recv(s, buf, sizeof(buf), 0)) > 0) {
        resp.append(buf, static_cast<size_t>(n));
    }
    closesocket(s);
    return resp;
}
#endif

void TestStreamPrefetchLoopbackServer() {
#ifdef _WIN32
    using namespace radium::engine_stream;

    StreamPrefetchHttpServer server;
    Check(server.Start(), "StreamPrefetchHttpServer binds 127.0.0.1:0");
    Check(server.Port() != 0, "ephemeral loopback port assigned");

    PrefetchSource src;
    src.url = "https://example.com/video.mp4";
    src.format_id = "137";
    const std::string proxy_url = server.RegisterSourceUrl(src);
    Check(proxy_url.find("http://127.0.0.1:") == 0, "registered proxy URL is loopback HTTP");

    const std::string bad_resp = RawLoopbackGet(server.Port(), "/deadbeef/1");
    Check(bad_resp.find("403") != std::string::npos, "bad token rejected with HTTP 403");

    server.Stop();
    Check(!server.IsRunning(), "StreamPrefetchHttpServer stops cleanly");
#endif
}

} // namespace

int main() {
    TestExternalArchiveExtractor();
    TestAria2Notifications();
    TestStreamPrefetchLoopbackServer();

    if (g_failures != 0) {
        std::cerr << g_failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "All mdm_parity_tests passed.\n";
    return 0;
}
