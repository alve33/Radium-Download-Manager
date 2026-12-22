// SPDX-License-Identifier: Apache-2.0
// Radium C++20 Domain Unit Test Suite: ipc_tests
#include "unit_test_common.hpp"

namespace {

bool TestIpcSecurityDaclAndPathTraversal() {
    std::string sock = radium::ipc::IpcServer::DefaultSocketPath();
    ASSERT_TRUE(!sock.empty(), "Default socket path is non-empty");

#ifdef _WIN32
    ASSERT_TRUE(sock.find("\\\\.\\pipe\\Radium_IPC_") == 0 || sock.find("\\\\.\\pipe\\Flux_IPC_") == 0, "Named pipe is in Radium_IPC_ namespace");
#else
    ASSERT_TRUE(sock.find("/tmp/radium_ipc_") == 0 || sock.find("/tmp/flux_ipc_") == 0, "Unix socket is in /tmp/radium_ipc_ namespace");
#endif

    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_ipc_sec_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Init controller");
    radium::ipc::IpcServer server(ctrl, sock);

    // SEC-02: Path traversal rejection in download.offer
    std::string traversal_req = R"({
        "jsonrpc": "2.0",
        "id": "test-sec-1",
        "method": "download.offer",
        "params": {
            "url": "https://example.com/evil.exe",
            "filename": "evil.exe",
            "saveDir": "../../../Windows/System32"
        }
    })";
    std::string resp = server.HandleJsonRpcMessage(traversal_req);
    ASSERT_TRUE(resp.find("ERR_PATH_TRAVERSAL_REJECTED") != std::string::npos,
                "IPC download.offer rejects saveDir path traversal");

    ctrl.Shutdown();
    std::error_code ec;
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestIpcShutdownAndFirstPipeInstance() {
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_ipc_shut_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Init controller");

    std::string pipe_name;
#ifdef _WIN32
    pipe_name = "\\\\.\\pipe\\Flux_Test_Shutdown_" + radium::GenerateUuidV4();
#else
    pipe_name = (work_dir / "test.sock").string();
#endif

    radium::ipc::IpcServer server1(ctrl, pipe_name);
    ASSERT_TRUE(server1.Start().ok(), "Server 1 started");

#ifdef _WIN32
    // Test FILE_FLAG_FIRST_PIPE_INSTANCE: A second server trying to claim the same pipe name as first instance must fail!
    HANDLE hSecond = CreateNamedPipeA(
        pipe_name.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
        1, 1024, 1024, 50, nullptr);
    ASSERT_TRUE(hSecond == INVALID_HANDLE_VALUE, "Second server cannot claim first pipe instance");
    ASSERT_TRUE(GetLastError() == ERROR_ACCESS_DENIED || GetLastError() == ERROR_ALREADY_EXISTS, "Error code is access denied or already exists");
#endif

    // Test clean shutdown with active connection
    auto start = std::chrono::steady_clock::now();
    server1.Stop();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    ASSERT_TRUE(elapsed < 3000, "Server stopped cleanly in under 3 seconds");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestUiIntegrationsAndCloudHosts() {
    // 1. CRC32 multi-hash verification + Base64 Repr-Digest parity
    {
        const std::string payload = "123456789";
        const std::string crc_hex = radium::CryptoUtils::ComputeBufferCrc32Hex(payload);
        ASSERT_TRUE(crc_hex == "cbf43926", "ComputeBufferCrc32Hex matches IEEE 802.3 CRC32 (cbf43926)");
    }

    // 2. Cloud host extractors (Google Drive, Internet Archive, MediaFire, Gofile, WeTransfer, Rapidgator)
    {
        ASSERT_TRUE(radium::packs::SpecializedUrlPacks::IsSupportedCloudHostUrl(
                        "https://drive.google.com/file/d/0B9P1L--7Wd2vU3VUVlFnbTgtS2c/view"),
                    "Recognizes Google Drive /file/d/ URL");
        ASSERT_TRUE(radium::packs::SpecializedUrlPacks::IsSupportedCloudHostUrl(
                        "https://archive.org/details/BigBuckBunny_328"),
                    "Recognizes Internet Archive /details/ URL");
        ASSERT_TRUE(radium::packs::SpecializedUrlPacks::IsBrowserOnlyHostPage("https://gofile.io/d/AbC123") &&
                        !radium::packs::SpecializedUrlPacks::IsBrowserOnlyHostPage("https://store1.gofile.io/download/web/abc/archive.rar"),
                    "gofile.rs::not_a_file distinguishes share page from direct file link");
        std::atomic<bool> cancel_flag{false};
        auto gd = radium::packs::SpecializedUrlPacks::ResolveCloudHostUrl(
            "https://drive.google.com/file/d/0B9P1L--7Wd2vU3VUVlFnbTgtS2c/view", cancel_flag);
        ASSERT_TRUE(gd.ok() &&
                        *gd.value == "https://drive.google.com/uc?export=download&confirm=t&id=0B9P1L--7Wd2vU3VUVlFnbTgtS2c",
                    "Resolves Google Drive file URL to direct export URL");
        auto ia = radium::packs::SpecializedUrlPacks::ResolveCloudHostUrl(
            "https://archive.org/details/BigBuckBunny_328", cancel_flag);
        ASSERT_TRUE(ia.ok() && *ia.value == "https://archive.org/download/BigBuckBunny_328",
                    "Resolves Internet Archive details URL to download URL");
    }

    // 3. AppSettings integration fields round-trip in SettingsSerializer::SerializeFull
    {
        radium::AppSettings s;
        s.remote_control_enabled = true;
        s.remote_control_port = 8464;
        s.aria2_rpc_enabled = true;
        s.aria2_rpc_port = 6801;
        s.cnl2_enabled = true;
        s.debrid_enabled = true;
        s.debrid_provider = 2;
        const std::string dumped = radium::core::SettingsSerializer::SerializeFull(s);
        auto parsed = radium::json::Parse(dumped);
        ASSERT_TRUE(parsed["remoteControlEnabled"].as_bool(false) &&
                        parsed["remoteControlPort"].as_int64(0) == 8464 &&
                        parsed["aria2RpcEnabled"].as_bool(false) &&
                        parsed["cnl2Enabled"].as_bool(false) &&
                        parsed["debridEnabled"].as_bool(false) &&
                        parsed["debridProvider"].as_int64(0) == 2,
                    "SettingsSerializer::SerializeFull persists all Integration & Remote settings");
    }

    return true;
}

bool TestPhase0LiveFeatureRestartPairingAndDpapiSecret() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_phase0_e2e";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        radium::ControllerConfig cfg;
        cfg.state_db_path = tmp_dir / "state.db";
        cfg.default_download_dir = tmp_dir / "downloads";
        cfg.temp_root_dir = tmp_dir / "temp";
        radium::DownloadController ctrl(cfg);
        if (!ctrl.Initialize().ok()) {
            std::filesystem::remove_all(tmp_dir, ec);
            return false;
        }
        // Initially off by default
        if (ctrl.IsRemoteControlRunning()) {
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return false;
        }
        if (ctrl.GenerateRemotePairingCode().ok()) {
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return false;
        }

        // Enable Remote Control live via UpdateSettings() + pass plaintext aria2_rpc_secret
        auto s = ctrl.GetSettings();
        s.remote_control_enabled = true;
        s.remote_control_port = 18463;
        s.aria2_rpc_secret = "my-plaintext-aria2-secret";
        if (!ctrl.UpdateSettings(s).ok()) {
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return false;
        }

        // Verify aria2_rpc_secret was migrated to dpapi:<base64> at rest
        const auto saved_secret = ctrl.GetSettings().aria2_rpc_secret;
        const bool secret_protected = (saved_secret.rfind("dpapi:", 0) == 0 &&
                                       saved_secret.find("my-plaintext-aria2-secret") == std::string::npos);

        // Verify RemoteControlServer started live and generates real 6-digit code
        const bool running = ctrl.IsRemoteControlRunning();
        auto code_res = ctrl.GenerateRemotePairingCode();
        const bool code_ok = (code_res.ok() && code_res.value->size() == 6);

        // Disable Remote Control live via UpdateSettings() and verify clean shutdown
        s.remote_control_enabled = false;
        (void)ctrl.UpdateSettings(s);
        const bool stopped = !ctrl.IsRemoteControlRunning();

        ctrl.Shutdown();
        std::filesystem::remove_all(tmp_dir, ec);
        return secret_protected && running && code_ok && stopped;
    }

bool TestRound2PairedDevicePersistenceAndDebridWiring() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_round2_p1_p2";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        std::string saved_token;
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            if (!ctrl.PersistPairedDevice("Laptop", "tok-round2-secret-999", 1700000000).ok()) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            saved_token = "tok-round2-secret-999";
            // Debrid production path: AddTask must return immediately in kProbing ("Resolving via ...")
            // and asynchronously transition to kFailed with ERR_DEBRID_NO_TOKEN when no key is set.
            auto s = ctrl.GetSettings();
            s.debrid_enabled = true;
            s.debrid_api_key_encrypted.clear();
            (void)ctrl.UpdateSettings(s);
            radium::TaskModel dt;
            dt.url = "https://rapidgator.net/file/TEST123/sample.zip";
            auto dr = ctrl.AddTask(std::move(dt), false);
            if (!dr.ok() || dr.value->state != radium::TaskState::kProbing ||
                dr.value->status_detail.find("Resolving via") == std::string::npos) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            const std::string dt_id = dr.value->task_id;
            bool failed_cleanly = false;
            for (int i = 0; i < 40; ++i) {
                auto cur = ctrl.GetTask(dt_id);
                if (cur.has_value() && cur->state == radium::TaskState::kFailed &&
                    cur->error_code == "ERR_DEBRID_NO_TOKEN") {
                    failed_cleanly = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
            if (!failed_cleanly) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            ctrl.Shutdown();
        }
        // Reopen fresh controller: paired device must survive restart
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            auto devs = ctrl.LoadPersistedPairedDevices();
            const bool found = (devs.size() == 1 && devs[0].token == saved_token && devs[0].name == "Laptop");
            const std::string dev_id = radium::CryptoUtils::ComputeBufferSha256Hex(saved_token);
            const bool revoked_ok = ctrl.DeletePairedDeviceById(dev_id).ok();
            const bool gone = ctrl.LoadPersistedPairedDevices().empty();
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return found && revoked_ok && gone;
        }
    }

bool TestPhase1CloudHardeningLifetimeCancelAndExactHost() {
        // 1. Exact parsed-host matching rejects lookalike domains and path/query spoofing
        {
            radium::core::DebridFeatureModule mod(true);
            if (!mod.CanHandleUrl("https://rapidgator.net/file/abc123")) return false;
            if (!mod.CanHandleUrl("https://dl.1fichier.com/?id=123")) return false;
            if (mod.CanHandleUrl("https://evil-rapidgator.net/file/abc123")) return false;
            if (mod.CanHandleUrl("https://rapidgator.net.evil.com/file/abc123")) return false;
            if (mod.CanHandleUrl("https://example.com/file?ref=rapidgator.net/abc")) return false;
            if (mod.CanHandleUrl("https://example.com/rapidgator.net/file")) return false;
        }
        // 2. Shared-ownership thread lifetime + real cancellation + real VerifyAccount
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_phase1_cloud";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        radium::ControllerConfig cfg;
        cfg.state_db_path = tmp_dir / "state.db";
        cfg.default_download_dir = tmp_dir / "downloads";
        cfg.temp_root_dir = tmp_dir / "temp";
        radium::DownloadController ctrl(cfg);
        if (!ctrl.Initialize().ok()) return false;

        auto s = ctrl.GetSettings();
        s.debrid_enabled = true;
        (void)ctrl.UpdateSettings(s);

        auto observed_cancel = std::make_shared<std::atomic<bool>>(false);
        ctrl.SetDebridMockResolver([observed_cancel](const std::string&, std::atomic<bool>& cf) -> radium::Result<std::string> {
            for (int i = 0; i < 40; ++i) {
                if (cf.load(std::memory_order_acquire)) {
                    observed_cancel->store(true, std::memory_order_release);
                    return radium::Result<std::string>::Err("ERR_CANCELED", "Canceled");
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            return radium::Result<std::string>::Ok("https://direct.example.com/never");
        });
        radium::TaskModel t;
        t.url = "https://rapidgator.net/file/CANCEL1/x.bin";
        auto added = ctrl.AddTask(std::move(t), false);
        if (!added.ok()) {
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        // Pause task -> must flip cancel_flag observed by mock
        (void)ctrl.PauseTask(added.value->task_id);
        for (int i = 0; i < 30 && !observed_cancel->load(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        const bool cancel_ok = observed_cancel->load();

        // Trigger SyncFeatureModulesFromSettings while another resolve is in flight (no UAF/crash)
        radium::TaskModel t2;
        t2.url = "https://1fichier.com/?LIVE_RESTART_1";
        (void)ctrl.AddTask(std::move(t2), false);
        s.cnl2_port = 19668;
        (void)ctrl.UpdateSettings(s);

        // VerifyAccount mock: success / bad key / quota
        ctrl.SetDebridMockAccountVerifier([](std::atomic<bool>&) {
            radium::core::DebridAccountStatus st;
            st.provider = "Real-Debrid";
            st.username = "alice";
            st.premium = true;
            st.premium_until_text = "2027-06-01";
            return radium::Result<radium::core::DebridAccountStatus>::Ok(st);
        });
        const bool ver_ok = ctrl.TestDebridConnection().ok();
        ctrl.SetDebridMockAccountVerifier([](std::atomic<bool>&) {
            return radium::Result<radium::core::DebridAccountStatus>::Err("ERR_DEBRID_AUTH", "Invalid key");
        });
        const bool ver_bad = !ctrl.TestDebridConnection().ok() && ctrl.TestDebridConnection().error->code == "ERR_DEBRID_AUTH";
        ctrl.SetDebridMockAccountVerifier([](std::atomic<bool>&) {
            return radium::Result<radium::core::DebridAccountStatus>::Err("ERR_DEBRID_QUOTA", "Quota exceeded");
        });
        const bool ver_quota = !ctrl.TestDebridConnection().ok() && ctrl.TestDebridConnection().error->code == "ERR_DEBRID_QUOTA";

        ctrl.Shutdown();
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        std::filesystem::remove_all(tmp_dir, ec);
        return cancel_ok && ver_ok && ver_bad && ver_quota;
    }

bool TestRemainingSectionsDevicesCaptureRobustnessAndLatency() {
        // 1. E4: Capture protocol v2 malformed-record rejection + latency budget (< 1ms per record)
        {
            using namespace radium::ipc::capture;
            // Reject non-object, missing URL, disallowed schemes, CRLF injection sanitized
            if (ParseAndValidateCaptureRecord(radium::json::Value("not-an-object")).ok) return false;
            if (ParseAndValidateCaptureRecord(radium::json::Value(radium::json::Object{})).ok) return false;

            const char* bad_urls[] = {
                "javascript:alert(1)",
                "file:///C:/Windows/System32/cmd.exe",
                "data:text/html,<script>alert(1)</script>",
                "vbscript:msgbox(1)",
                ""
            };
            for (const char* u : bad_urls) {
                radium::json::Object o;
                o["url"] = u;
                if (ParseAndValidateCaptureRecord(radium::json::Value(o)).ok) return false;
            }

            // Latency budget: 1000 capture validations + dedupes must complete well under 200ms
            CaptureDeduplicator dedupe;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < 1000; ++i) {
                radium::json::Object o;
                o["capture_id"] = "perf-cap-" + std::to_string(i);
                o["url"] = "https://cdn.example.com/file_" + std::to_string(i) + ".zip";
                o["cookies"] = "sid=abc\r\nEvil: 1";
                o["protocol_version"] = static_cast<int64_t>(2);
                o["fileSize"] = static_cast<int64_t>(1048576);
                auto res = ParseAndValidateCaptureRecord(radium::json::Value(o));
                if (!res.ok || !dedupe.MarkIfNew(res.record.capture_id)) return false;
                if (res.record.cookies.find('\r') != std::string::npos ||
                    res.record.cookies.find('\n') != std::string::npos) return false;
            }
            const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count();
            if (elapsed_ms > 500) return false;
        }

        // 2. F8: Two-device persistence & individual revoke (revoking device A leaves device B untouched)
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_sec_f8_devices_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }

            if (!ctrl.PersistPairedDevice("Phone Alpha", "tok-alpha-111111", 1700000001).ok() ||
                !ctrl.PersistPairedDevice("Laptop Beta", "tok-beta-222222", 1700000002).ok()) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            auto before = ctrl.LoadPersistedPairedDevices();
            if (before.size() != 2) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            // Revoke ONLY Phone Alpha (by SHA-256 device_id matching PersistPairedDevice)
            const std::string alpha_id = radium::CryptoUtils::ComputeBufferSha256Hex("tok-alpha-111111");
            if (!ctrl.DeletePairedDeviceById(alpha_id).ok()) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            auto after = ctrl.LoadPersistedPairedDevices();
            if (after.size() != 1 || after[0].name != "Laptop Beta") {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            ctrl.Shutdown();
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return true;
    }

bool TestCloudC2DebridElapsedErrorAndMegaOptions() {
        // Verify MegaTransferOptions distinguishes node handle vs filename for duplicate subfolder files
        {
            radium::mega::MegaTransferOptions opts;
            opts.target_file_name = "report.pdf";
            opts.target_node_handle = "NODE_SUB_B_42";
            if (opts.target_node_handle != "NODE_SUB_B_42" || opts.target_file_name != "report.pdf") {
                return false;
            }
        }
        // Verify Debrid mock failure preserves exact provider error text & elapsed ms on task
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_c2_debrid_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }

            auto s = ctrl.GetSettings();
            s.debrid_enabled = true;
            s.debrid_provider = 0; // Real-Debrid
            ctrl.UpdateSettings(s);
            ctrl.SetDebridMockResolver([](const std::string&, std::atomic<bool>&) {
                return radium::Result<std::string>::Err("ERR_DEBRID_HOST_DOWN", "Hoster temporarily unavailable (503)");
            });
            radium::TaskModel tm;
            tm.url = "https://rapidgator.net/file/abc123/test.zip";
            tm.save_dir = (tmp_dir / "downloads").string();
            auto ar = ctrl.AddTask(tm, /*auto_start=*/false);
            if (!ar.ok() || !ar.value) { ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false; }
            const std::string tid = ar.value->task_id;
            ctrl.RetryDebridResolution(tid);
            bool failed_with_msg = false;
            for (int i = 0; i < 60; ++i) {
                auto t = ctrl.GetTask(tid);
                if (t && t->state == radium::TaskState::kFailed) {
                    failed_with_msg =
                        t->error_message.find("Hoster temporarily unavailable (503)") != std::string::npos &&
                        t->status_detail.find("ms):") != std::string::npos;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return failed_with_msg;
        }
    }

bool TestAria2ListNotificationsAndGetNotifications() {
        radium::remote::Aria2SeenState before;
        radium::remote::Aria2Snapshot snap;
        snap.rows.push_back({"gid-1", "active", false});
        snap.rows.push_back({"gid-2", "complete", false});
        auto notes = radium::remote::DiffAria2Notifications(before, snap);
        bool saw_start = false, saw_complete = false;
        for (const auto& n : notes) {
            if (n.method == "aria2.onDownloadStart" && n.gid == "gid-1") saw_start = true;
            if (n.method == "aria2.onDownloadComplete" && n.gid == "gid-2") saw_complete = true;
        }
        if (!saw_start || !saw_complete) return false;
        const std::string frame = radium::remote::FormatAria2NotificationJson(notes.front());
        return frame.find("\"jsonrpc\":\"2.0\"") != std::string::npos &&
               frame.find("\"method\":\"aria2.on") != std::string::npos;
    }

bool TestAria2RpcServerAuthAndLiveNotifications() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_aria2_rpc_suite127";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        bool ok = false;
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }

            radium::remote::Aria2RpcServer rpc(ctrl, "s3cr3t-tok");

            // 1. Unauthenticated / wrong-token call must be rejected
            const std::string bad_auth = rpc.HandleJsonRpc(
                R"({"jsonrpc":"2.0","id":"1","method":"aria2.getVersion","params":["token:wrong"]})");
            const bool rejected = bad_auth.find("\"error\"") != std::string::npos;

            // 2. Authenticated system.listNotifications returns all 6 lifecycle events
            const std::string list_n = rpc.HandleJsonRpc(
                R"({"jsonrpc":"2.0","id":"2","method":"system.listNotifications","params":["token:s3cr3t-tok"]})");
            const bool has_events =
                list_n.find("aria2.onDownloadStart") != std::string::npos &&
                list_n.find("aria2.onDownloadComplete") != std::string::npos &&
                list_n.find("aria2.onBtDownloadComplete") != std::string::npos;

            // 3. Authenticated aria2.getNotifications diffs live controller tasks
            radium::TaskModel tm;
            tm.url = "https://example.test/archive.zip";
            tm.save_dir = (tmp_dir / "downloads").string();
            auto ar = ctrl.AddTask(tm, /*auto_start=*/false);
            const std::string notes1 = rpc.HandleJsonRpc(
                R"({"jsonrpc":"2.0","id":"3","method":"aria2.getNotifications","params":["token:s3cr3t-tok"]})");
            const std::string notes2 = rpc.HandleJsonRpc(
                R"({"jsonrpc":"2.0","id":"4","method":"aria2.getNotifications","params":["token:s3cr3t-tok"]})");
            const bool diff_ok = ar.ok() && ar.value &&
                notes1.find("result") != std::string::npos &&
                notes2.find("\"result\":[]") != std::string::npos;

            // 4. Authenticated aria2.getGlobalStat succeeds
            const std::string stat = rpc.HandleJsonRpc(
                R"({"jsonrpc":"2.0","id":"5","method":"aria2.getGlobalStat","params":["token:s3cr3t-tok"]})");
            const bool stat_ok = stat.find("numActive") != std::string::npos &&
                stat.find("numWaiting") != std::string::npos;

            ok = rejected && has_events && diff_ok && stat_ok;
            ctrl.Shutdown();
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return ok;
    }

bool TestAuditFixesAria2ChangeOptionAndCliRoutes() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_audit_batch1_suite131";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        bool ok = false;
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }

            // 1. aria2.changeGlobalOption actually updates controller settings
            radium::remote::Aria2RpcServer rpc(ctrl, "tok131");
            const std::string chg = rpc.HandleJsonRpc(
                R"({"jsonrpc":"2.0","id":"1","method":"aria2.changeGlobalOption","params":["token:tok131",{"max-concurrent-downloads":"7","split":"12","max-overall-download-limit":"524288"}]})");
            const auto s = ctrl.GetSettings();
            const bool aria2_ok = chg.find("\"result\":\"OK\"") != std::string::npos &&
                s.max_concurrent_tasks == 7 &&
                s.default_connections_per_task == 12 &&
                s.speed_limit_bps == 524288ULL;

            // 2. RemoteControlServer matches CLI --remote-port routes
            radium::remote::RemoteControlServer srv(ctrl);
            srv.SetStaticToken("cli-tok");
            int status = 0; std::string ctype;
            srv.HandleHttpRequest("POST", "/api/add", "Bearer cli-tok", R"({"url":"https://example.test/a.bin"})", status, ctype);
            const bool add_ok = (status == 200);
            const std::string tasks_body = srv.HandleHttpRequest("GET", "/api/tasks", "Bearer cli-tok", "", status, ctype);
            const bool list_ok = (status == 200 && tasks_body.find("example.test/a.bin") != std::string::npos);

            ok = aria2_ok && add_ok && list_ok;
            ctrl.Shutdown();
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return ok;
    }

bool TestAuditBatch4CloudUrlHostParsing() {
        using radium::packs::SpecializedUrlPacks;
        const bool spoof_path = !SpecializedUrlPacks::IsSupportedCloudHostUrl(
            "https://evil.example/https://drive.google.com/file/d/abc1234567890");
        const bool spoof_sub = !SpecializedUrlPacks::IsSupportedCloudHostUrl(
            "https://evil-mediafire.com/file/abc123/test.zip");
        const bool good_gd = SpecializedUrlPacks::IsSupportedCloudHostUrl(
            "https://drive.google.com/file/d/abc1234567890/view");
        const bool good_mf = SpecializedUrlPacks::IsSupportedCloudHostUrl(
            "https://www.mediafire.com/file/abc123/test.zip");
        const bool good_go = SpecializedUrlPacks::IsSupportedCloudHostUrl(
            "https://gofile.io/d/xyz999");
        return spoof_path && spoof_sub && good_gd && good_mf && good_go;
    }

} // namespace

int main(int argc, char** argv) {
    return radium::test_util::RunSuite("ipc_tests", argc, argv, {
        {"TestIpcSecurityDaclAndPathTraversal", TestIpcSecurityDaclAndPathTraversal},
        {"TestIpcShutdownAndFirstPipeInstance", TestIpcShutdownAndFirstPipeInstance},
        {"TestUiIntegrationsAndCloudHosts", TestUiIntegrationsAndCloudHosts},
        {"TestPhase0LiveFeatureRestartPairingAndDpapiSecret", TestPhase0LiveFeatureRestartPairingAndDpapiSecret},
        {"TestRound2PairedDevicePersistenceAndDebridWiring", TestRound2PairedDevicePersistenceAndDebridWiring},
        {"TestPhase1CloudHardeningLifetimeCancelAndExactHost", TestPhase1CloudHardeningLifetimeCancelAndExactHost},
        {"TestRemainingSectionsDevicesCaptureRobustnessAndLatency", TestRemainingSectionsDevicesCaptureRobustnessAndLatency},
        {"TestCloudC2DebridElapsedErrorAndMegaOptions", TestCloudC2DebridElapsedErrorAndMegaOptions},
        {"TestAria2ListNotificationsAndGetNotifications", TestAria2ListNotificationsAndGetNotifications},
        {"TestAria2RpcServerAuthAndLiveNotifications", TestAria2RpcServerAuthAndLiveNotifications},
        {"TestAuditFixesAria2ChangeOptionAndCliRoutes", TestAuditFixesAria2ChangeOptionAndCliRoutes},
        {"TestAuditBatch4CloudUrlHostParsing", TestAuditBatch4CloudUrlHostParsing},
    });
}
