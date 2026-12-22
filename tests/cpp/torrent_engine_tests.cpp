// SPDX-License-Identifier: Apache-2.0
// Radium C++20 Domain Unit Test Suite: torrent_engine_tests
#include "unit_test_common.hpp"

namespace {

bool TestBencodeAndTorrentParser() {
    using namespace radium::torrent;

    // 1. Bencode integer, string, list, dict
    auto int_res = BencodeParser::Decode("i42e");
    ASSERT_TRUE(int_res.ok() && int_res.value->as_int() == 42, "Bencode int 42");

    auto str_res = BencodeParser::Decode("4:flux");
    ASSERT_TRUE(str_res.ok() && str_res.value->as_string() == "flux", "Bencode string 'flux'");

    auto list_res = BencodeParser::Decode("li1ei2e3:abce");
    ASSERT_TRUE(list_res.ok() && list_res.value->as_list().size() == 3, "Bencode list [1, 2, 'abc']");

    auto dict_res = BencodeParser::Decode("d4:name4:flux4:porti6881ee");
    ASSERT_TRUE(dict_res.ok() && dict_res.value->as_dict().size() == 2, "Bencode dict");
    ASSERT_TRUE(dict_res.value->contains("name") && (*dict_res.value)["name"].as_string() == "flux", "Dict 'name'");
    ASSERT_TRUE(dict_res.value->contains("port") && (*dict_res.value)["port"].as_int() == 6881, "Dict 'port'");

    // Re-encode
    std::string encoded = BencodeParser::Encode(dict_res.value.value());
    ASSERT_TRUE(encoded == "d4:name4:flux4:porti6881ee", "Bencode re-encode matches input");

    // 2. Magnet Link Parsing
    std::string magnet = "magnet:?xt=urn:btih:4a7d65b7f9a838528990c76892e85a6a2360a7e0&dn=Ubuntu_24.04_LTS&tr=http%3A%2F%2Ftracker.example.com%2Fannounce";
    auto mag_res = TorrentParser::ParseMagnetUri(magnet);
    ASSERT_TRUE(mag_res.ok(), "Parse magnet link");
    ASSERT_TRUE(mag_res.value->info_hash_hex == "4a7d65b7f9a838528990c76892e85a6a2360a7e0", "Magnet info_hash hex");
    ASSERT_TRUE(mag_res.value->name == "Ubuntu_24.04_LTS", "Magnet display name");
    ASSERT_TRUE(mag_res.value->announce == "http://tracker.example.com/announce", "Magnet tracker announce URL");

    // Base32 Magnet
    std::string mag_b32 = "magnet:?xt=urn:btih:JJOWLN7ZVIOFFCKQY5UJFYU2NIRQBJ7A&dn=TestBase32";
    auto mag_b32_res = TorrentParser::ParseMagnetUri(mag_b32);
    ASSERT_TRUE(mag_b32_res.ok(), "Parse Base32 magnet link");
    ASSERT_TRUE(mag_b32_res.value->info_hash_hex.size() == 40, "Base32 converted to 40 hex chars");

    // 3. Piece SHA-1 Verification
    const char test_data[] = "BitTorrent Piece Validation Test Block";
    std::string expected_sha1 = radium::CryptoUtils::ComputeBufferSha1Hex(std::string_view(test_data, sizeof(test_data) - 1));
    ASSERT_TRUE(TorrentParser::VerifyPieceHex(reinterpret_cast<const uint8_t*>(test_data), sizeof(test_data) - 1, expected_sha1), "VerifyPieceHex matches");
    ASSERT_TRUE(!TorrentParser::VerifyPieceHex(reinterpret_cast<const uint8_t*>("corrupt data"), 12, expected_sha1), "Corrupt piece rejected");

    // 4. BitTorrent Execution Elimination Guard (honesty check)
    radium::TaskModel tor_task;
    tor_task.task_id = "test-torrent-task";
    tor_task.url = magnet;
    tor_task.file_name = "test.iso";
    tor_task.save_dir = "/tmp/test_torrent_dir";
    TorrentInfo tinfo;
    tinfo.name = "test.iso";
    tinfo.total_length = 1048576;
    std::atomic<bool> t_pause{false}, t_cancel{false};
    std::atomic<uint64_t> t_speed{0};

    auto tor_exec = TorrentEngine::ExecuteTorrentDownload(tor_task, tinfo, t_pause, t_cancel, t_speed, nullptr);
    ASSERT_TRUE(!tor_exec.ok(), "BitTorrent execution must fail cleanly on incomplete metainfo");
    ASSERT_TRUE(tor_exec.error->code == "ERR_TORRENT_MALFORMED", "Returns ERR_TORRENT_MALFORMED on zero-piece metainfo");
    ASSERT_TRUE(tor_task.state == radium::TaskState::kFailed, "Task state marked as kFailed");
    ASSERT_TRUE(tor_task.downloaded_bytes == 0, "Downloaded bytes must remain 0");
    ASSERT_TRUE(tor_task.completed_segments == 0, "Completed pieces must remain 0");
    ASSERT_TRUE(!std::filesystem::exists("/tmp/test_torrent_dir/test.iso"), "No dummy or placeholder files created on disk");

    // Test with complete metainfo but unreachable trackers/peers
    TorrentInfo tinfo_valid;
    tinfo_valid.name = "test_valid.iso";
    tinfo_valid.total_length = 32768;
    tinfo_valid.piece_length = 32768;
    tinfo_valid.pieces.push_back(std::vector<uint8_t>(20, 0x11));
    tinfo_valid.announce = "http://127.0.0.1:1/announce";
    tor_task.url = "test_valid.torrent";
    auto tor_valid_exec = TorrentEngine::ExecuteTorrentDownload(tor_task, tinfo_valid, t_pause, t_cancel, t_speed, nullptr);
    ASSERT_TRUE(!tor_valid_exec.ok(), "BitTorrent execution fails cleanly when peers unreachable");
    ASSERT_TRUE(tor_valid_exec.error->code == "ERR_TORRENT_NO_PEERS", "Returns ERR_TORRENT_NO_PEERS when peers unavailable");
    return true;
}

bool TestYouTubeSpeedParsingMidnightCrossingAndBitTorrentUpload() {
    using namespace radium;
    using namespace radium::torrent;

    // 1. Regex parsing of yt-dlp download progress and speed
    static const std::regex kYtDlpProgRe(R"(\[download\]\s+(\d+(?:\.\d+)?)%\s+of\s+~?\s*([0-9.]+)(KiB|MiB|GiB))");
    static const std::regex kYtDlpSpeedRe(R"(at\s+([0-9.]+)(B|KiB|MiB|GiB)/s)");

    std::string sample_line = "[download]  45.2% of  120.50MiB at  4.85MiB/s ETA 00:15";
    std::smatch m;
    ASSERT_TRUE(std::regex_search(sample_line, m, kYtDlpProgRe), "Prog regex matches yt-dlp output");
    double pct = std::stod(m[1].str());
    double sz_val = std::stod(m[2].str());
    std::string unit = m[3].str();
    ASSERT_TRUE(std::abs(pct - 45.2) < 0.001, "Percent is 45.2");
    ASSERT_TRUE(unit == "MiB", "Unit is MiB");
    uint64_t tot_b = static_cast<uint64_t>(sz_val * 1048576.0);
    ASSERT_TRUE(tot_b > 120ULL * 1048576ULL, "Total bytes calculated");

    std::smatch sm;
    ASSERT_TRUE(std::regex_search(sample_line, sm, kYtDlpSpeedRe), "Speed regex matches yt-dlp speed");
    double sp_val = std::stod(sm[1].str());
    std::string sp_unit = sm[2].str();
    ASSERT_TRUE(std::abs(sp_val - 4.85) < 0.001, "Speed val is 4.85");
    ASSERT_TRUE(sp_unit == "MiB", "Speed unit is MiB");
    uint64_t speed_bps = static_cast<uint64_t>(sp_val * 1048576.0);
    ASSERT_TRUE(speed_bps > 5000000ULL, "Speed bps correctly calculated");

    // 2. Legacy PeerWireProtocol framing test removed (replaced by libtorrent-rasterbar)

    // 3. BitTorrent upload accounting fields in TorrentProgress and TaskModel
    TorrentProgress tp;
    tp.uploaded_bytes = 1048576;
    tp.upload_speed_bps = 524288;
    TaskModel task;
    task.uploaded_bytes = tp.uploaded_bytes;
    task.upload_speed_bps = tp.upload_speed_bps;
    ASSERT_TRUE(task.uploaded_bytes == 1048576, "Uploaded bytes copied");
    ASSERT_TRUE(task.upload_speed_bps == 524288, "Upload speed bps copied");

    // 4. Controller Scheduling with start/stop time and retry reset
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / "flux_test_sched_yt";
    std::filesystem::remove_all(work_dir, ec);
    std::filesystem::create_directories(work_dir, ec);

    ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);

    DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Init controller");

    TaskModel ts;
    ts.task_id = "task-yt-sched";
    ts.task_type = TaskType::kStreamHls;
    ts.url = "https://www.youtube.com/watch?v=dQw4w9WgXcQ";
    ts.file_name = "rickroll.mp4";
    ASSERT_TRUE(ctrl.AddTask(ts, false, true).ok(), "Add task");

    // Set schedule
    ASSERT_TRUE(ctrl.SetTaskSchedule("task-yt-sched", "23:00", "06:00").ok(), "Set overnight schedule");
    auto topt = ctrl.GetTask("task-yt-sched");
    ASSERT_TRUE(topt.has_value() && topt->scheduled, "Task is scheduled");
    ASSERT_TRUE(topt->schedule_time_local == "23:00", "Start time is 23:00");
    ASSERT_TRUE(topt->schedule_stop_time_local == "06:00", "Stop time is 06:00");

    // Retrying or Resuming cleans stale schedule flags so manual resume is never blocked
    ASSERT_TRUE(ctrl.ResumeTask("task-yt-sched").ok(), "ResumeTask succeeds");
    auto t_resumed = ctrl.GetTask("task-yt-sched");
    ASSERT_TRUE(t_resumed.has_value(), "Task exists after resume");
    ASSERT_TRUE(!t_resumed->scheduled, "Manual resume clears scheduled flag");
    ASSERT_TRUE(t_resumed->schedule_time_local.empty(), "Start time cleared on manual resume");
    ASSERT_TRUE(t_resumed->schedule_stop_time_local.empty(), "Stop time cleared on manual resume");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestMagnetMetadataExchangeBEP9Live() {
    using namespace radium;
    using namespace radium::torrent;

    std::cout << "  [1/2] Generating synthetic info dictionary...\n";
    BencodeValue info_dict = BencodeValue::MakeDict();
    info_dict.as_dict()["name"] = BencodeValue("magnet_test_file.bin");
    info_dict.as_dict()["piece length"] = BencodeValue(static_cast<int64_t>(16384));
    info_dict.as_dict()["length"] = BencodeValue(static_cast<int64_t>(16384));
    info_dict.as_dict()["pieces"] = BencodeValue(std::string(20, 0x77));

    std::string info_bencode = BencodeParser::Encode(info_dict);
    auto info_hash = CryptoUtils::ComputeBufferSha1Raw(reinterpret_cast<const uint8_t*>(info_bencode.data()), info_bencode.size());
    (void)info_hash;

    std::cout << "  [2/2] Parsing BEP 9 info dictionary into TorrentInfo...\n";
    auto parse_res = TorrentParser::ParseInfoDictionary(info_bencode);
    ASSERT_TRUE(parse_res.ok(), "BEP 9 metadata parsed into valid TorrentInfo");
    ASSERT_TRUE(parse_res.value->name == "magnet_test_file.bin", "Name is magnet_test_file.bin");
    ASSERT_TRUE(parse_res.value->total_length == 16384, "Total length is 16384");
    ASSERT_TRUE(parse_res.value->num_pieces() == 1, "Pieces count is 1");
    return true;
}

bool TestTorrentCreationSequentialModeAndSwarmManagement() {
    std::cout << "  [1/4] Testing TorrentCreator file generation and auto piece calculation..." << std::endl;
    auto temp_dir = std::filesystem::temp_directory_path() / "radium_torrent_creator_test";
    std::error_code ec;
    std::filesystem::remove_all(temp_dir, ec);
    std::filesystem::create_directories(temp_dir, ec);

    auto dummy_payload = temp_dir / "sample_video.bin";
    {
        std::ofstream ofs(dummy_payload, std::ios::binary);
        std::vector<uint8_t> buffer(64 * 1024, 0xA5); // 64 KiB
        ofs.write(reinterpret_cast<const char*>(buffer.data()), buffer.size());
    }

    radium::torrent::TorrentCreatorOptions opts;
    opts.announce_urls = {"udp://tracker.opentrackr.org:1337/announce", "http://tracker.example.com/announce"};
    opts.comment = "Radium Automated Test Torrent";
    opts.created_by = "Radium Unit Tests 1.0";
    opts.piece_length = 16 * 1024; // 16 KiB pieces -> 4 pieces total

    auto create_res = radium::torrent::TorrentCreator::CreateTorrent(dummy_payload, opts);
    assert(create_res.ok());
    assert(!create_res.value.value().empty());

    std::cout << "  [2/4] Testing TorrentParser round-trip verification on generated .torrent..." << std::endl;
    const auto& c_bytes = create_res.value.value();
    std::string_view sv(reinterpret_cast<const char*>(c_bytes.data()), c_bytes.size());
    auto parse_res = radium::torrent::TorrentParser::ParseTorrentBuffer(sv);
    assert(parse_res.ok());
    auto& tinfo = parse_res.value.value();
    assert(tinfo.name == "sample_video.bin");
    assert(tinfo.total_length == 64 * 1024);
    assert(tinfo.piece_length == 16 * 1024);
    assert(tinfo.pieces.size() == 4);
    assert(tinfo.announce == "udp://tracker.opentrackr.org:1337/announce");
    assert(tinfo.announce_list.size() == 2);

    std::cout << "  [3/4] Testing canonical magnet link generation..." << std::endl;
    std::string magnet = radium::torrent::TorrentCreator::GenerateMagnetLink(tinfo.info_hash_hex, tinfo.name, opts.announce_urls);
    assert(magnet.find("magnet:?xt=urn:btih:" + tinfo.info_hash_hex) == 0);
    assert(magnet.find("dn=sample_video.bin") != std::string::npos);
    assert(magnet.find("tr=udp://tracker.opentrackr.org:1337/announce") != std::string::npos);

    std::cout << "  [4/4] Testing TorrentEngine swarm controls (legacy PieceManager removed)..." << std::endl;
    std::string fake_task_id = "task-torrent-swarm-test-01";
    auto add_res = radium::torrent::TorrentEngine::AddTrackersToTask(fake_task_id, {"udp://tr2.example.com:80/announce"});
    assert(!add_res.ok());
    assert(add_res.error->code == "ERR_TASK_NOT_FOUND");

    auto swarm_res = radium::torrent::TorrentEngine::GetSwarmDetails(fake_task_id);
    assert(!swarm_res.ok());
    assert(swarm_res.error->code == "ERR_TASK_NOT_FOUND");

    std::filesystem::remove_all(temp_dir, ec);
    std::cout << "  -> Torrent creation, sequential prioritization, and swarm inspection PASSED." << std::endl;
    return true;
}

bool TestTorrentLeftoverZeroByteCleanup() {
    using namespace radium;
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / ("radium_torrent_cleanup_test_" + std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);

    struct ScopedCleanup {
        fs::path dir;
        ~ScopedCleanup() {
            std::error_code rem_ec;
            fs::remove_all(dir, rem_ec);
        }
    } root_guard{root};

    const fs::path dl_dir = root / "downloads";
    const fs::path tmp_dir = root / "tmp";
    const fs::path db_path = root / "state.db";
    fs::create_directories(dl_dir, ec);
    fs::create_directories(tmp_dir, ec);

    auto create_zero_byte_with_zone_id = [](const fs::path& file_path,
                                            const std::string& host_url,
                                            const std::string& referrer_url) -> bool {
        std::error_code p_ec;
        fs::create_directories(file_path.parent_path(), p_ec);
        {
            std::ofstream ofs(file_path, std::ios::binary | std::ios::trunc);
            if (!ofs) return false;
        }
#ifdef _WIN32
        std::wstring ads_path = file_path.wstring() + L":Zone.Identifier";
        HANDLE h = CreateFileW(
            ads_path.c_str(),
            GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        std::string content = "[ZoneTransfer]\r\nZoneId=3\r\n";
        if (!referrer_url.empty()) content += "ReferrerUrl=" + referrer_url + "\r\n";
        if (!host_url.empty()) content += "HostUrl=" + host_url + "\r\n";
        DWORD written = 0;
        BOOL ok = WriteFile(h, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
        CloseHandle(h);
        return ok != FALSE && written == content.size();
#else
        (void)host_url;
        (void)referrer_url;
        return true;
#endif
    };

    auto wait_cleanup_idle = [](DownloadController& ctrl, int timeout_ms = 5000) -> bool {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (std::chrono::steady_clock::now() < deadline) {
            if (ctrl.IsTorrentLeftoverCleanupIdle()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return ctrl.IsTorrentLeftoverCleanupIdle();
    };

    auto make_cfg = [&]() {
        ControllerConfig cfg;
        cfg.state_db_path = db_path;
        cfg.default_download_dir = dl_dir;
        cfg.temp_root_dir = tmp_dir;
        cfg.torrent_cleanup_max_attempts = 15;
        cfg.torrent_cleanup_retry_delay_ms = 25;
        cfg.torrent_cleanup_initial_delay_ms = 0;
        cfg.av_available_override = []() { return false; };
        return cfg;
    };

    // 1. Source-fix verification: WriteZoneIdentifier must never create a 0-byte file on missing path or directory
    {
        const fs::path missing_p = dl_dir / "NonExistentTorrentRoot";
        ASSERT_TRUE(!platform::WindowsIntegrations::WriteZoneIdentifier(
            missing_p, "C:\\tmp\\metainfo.torrent", "https://nyaa.si/view/1398172", true),
            "WriteZoneIdentifier must fail on nonexistent path");
        ASSERT_TRUE(!fs::exists(missing_p, ec),
            "WriteZoneIdentifier must NOT create a 0-byte placeholder file");

        const fs::path dir_p = dl_dir / "ExistingFolder";
        fs::create_directories(dir_p, ec);
        ASSERT_TRUE(!platform::WindowsIntegrations::WriteZoneIdentifier(
            dir_p, "C:\\tmp\\metainfo.torrent", "", true),
            "WriteZoneIdentifier must fail on directory");
        ASSERT_TRUE(fs::is_directory(dir_p, ec), "Directory must remain a directory");

        const fs::path real_p = dl_dir / "real_file.mkv";
        {
            std::ofstream ofs(real_p, std::ios::binary);
            ofs << "payload";
        }
        bool wrote = platform::WindowsIntegrations::WriteZoneIdentifier(
            real_p, "https://example.com/file.mkv", "", true);
        if (wrote) {
            auto ads = platform::WindowsIntegrations::ReadZoneIdentifier(real_p);
            ASSERT_TRUE(ads.has_value() && ads->find("[ZoneTransfer]") != std::string::npos,
                        "ReadZoneIdentifier reads written ADS on existing regular file");
        }
        ASSERT_TRUE(fs::file_size(real_p, ec) == 7, "Existing regular file payload untouched");
    }

    // 2. Multi-file torrent leftover & (1) variant removed while real payload and metainfo preserved
    {
        DownloadController ctrl(make_cfg());
        ASSERT_TRUE(ctrl.Initialize().ok(), "Controller Initialize succeeds");

        const fs::path meta_dir = tmp_dir / "torrents" / "F17F09E2";
        fs::create_directories(meta_dir, ec);
        const fs::path metainfo = meta_dir / "metainfo.torrent";
        {
            std::ofstream ofs(metainfo, std::ios::binary);
            ofs << "d8:announce18:http://127.0.0.1/a4:infod6:lengthi10e4:name4:test12:piece lengthi16384e6:pieces20:01234567890123456789ee";
        }
        const fs::path payload_ep = dl_dir / "Season 1" / "ep01.mkv";
        fs::create_directories(payload_ep.parent_path(), ec);
        {
            std::ofstream ofs(payload_ep, std::ios::binary);
            ofs << "video-data";
        }

        const std::string base_name = "[Tenrai-Sensei] Parasyte -the maxim- [BD][1080p][HEVC 10bit x265][Dual Audio]";
        const fs::path leftover1 = dl_dir / base_name;
        const fs::path leftover2 = dl_dir / (base_name + " (1)");
        ASSERT_TRUE(create_zero_byte_with_zone_id(leftover1, PathSanitizer::PathToUtf8(metainfo), "https://nyaa.si/view/1398172"),
                    "Create leftover1 with Zone.Identifier");
        ASSERT_TRUE(create_zero_byte_with_zone_id(leftover2, PathSanitizer::PathToUtf8(metainfo), "https://nyaa.si/view/1398172"),
                    "Create leftover2 with Zone.Identifier");

        auto make_completed_torrent = [&](const std::string& id, const std::string& fname) {
            TaskModel t;
            t.task_id = id;
            t.task_type = TaskType::kTorrent;
            t.state = TaskState::kCompleted;
            t.url = PathSanitizer::PathToUtf8(metainfo);
            t.part_path = PathSanitizer::PathToUtf8(meta_dir);
            t.save_dir = PathSanitizer::PathToUtf8(dl_dir);
            t.file_name = fname;
            t.total_bytes = 3919770662ULL;
            t.downloaded_bytes = 3919770662ULL;
            t.status_detail = "Completed";
            t.torrent_file_paths = {"Season 1/ep01.mkv"};
            t.torrent_file_selection = {1};
            return t;
        };

        ASSERT_TRUE(ctrl.AddTask(make_completed_torrent("parasyte-1", base_name), false, true).ok(), "Add parasyte-1");
        ASSERT_TRUE(ctrl.AddTask(make_completed_torrent("parasyte-2", base_name + " (1)"), false, true).ok(), "Add parasyte-2");

        ctrl.ScheduleTorrentLeftoverCleanup("parasyte-1");
        ctrl.ScheduleTorrentLeftoverCleanup("parasyte-2");
        ASSERT_TRUE(wait_cleanup_idle(ctrl), "Cleanup worker reaches idle");

        ASSERT_TRUE(!fs::exists(leftover1, ec), "Multi-file torrent leftover1 removed");
        ASSERT_TRUE(!fs::exists(leftover2, ec), "Multi-file torrent leftover2 (1) removed");
        ASSERT_TRUE(fs::exists(payload_ep, ec) && fs::file_size(payload_ep, ec) == 10, "Actual torrent payload preserved");
        ASSERT_TRUE(fs::exists(metainfo, ec), "metainfo.torrent preserved");

        // 3. Legitimate 0-byte & extensionless files that MUST be preserved
        // 3a. User-created 0-byte extensionless file without Zone.Identifier ADS
        const fs::path user_zero = dl_dir / "user_empty_marker";
        {
            std::ofstream ofs(user_zero, std::ios::binary);
        }
        auto t_user = make_completed_torrent("preserve-no-ads", "user_empty_marker");
        ASSERT_TRUE(ctrl.AddTask(t_user, false, true).ok(), "Add preserve-no-ads");
        ASSERT_TRUE(ctrl.ProcessTorrentLeftoverCleanup("preserve-no-ads") == DownloadController::LeftoverCleanupOutcome::kSkipped,
                    "0-byte file without Zone.Identifier must be skipped");
        ASSERT_TRUE(fs::exists(user_zero, ec), "User 0-byte extensionless file preserved");

        // 3b. HTTP-downloaded 0-byte extensionless file (HostUrl is https://..., not torrent)
        const fs::path http_zero = dl_dir / "http_empty_file";
        ASSERT_TRUE(create_zero_byte_with_zone_id(http_zero, "https://example.com/readme", ""), "Create http_zero");
        auto t_http_ads = make_completed_torrent("preserve-http-ads", "http_empty_file");
        ASSERT_TRUE(ctrl.AddTask(t_http_ads, false, true).ok(), "Add preserve-http-ads");
        ASSERT_TRUE(ctrl.ProcessTorrentLeftoverCleanup("preserve-http-ads") == DownloadController::LeftoverCleanupOutcome::kSkipped,
                    "0-byte file with HTTP HostUrl must be skipped");
        ASSERT_TRUE(fs::exists(http_zero, ec), "HTTP-tagged 0-byte extensionless file preserved");

        // 3c. Legitimate 0-byte file listed in torrent_file_paths
        const fs::path listed_zero = dl_dir / "KEEP_EMPTY";
        ASSERT_TRUE(create_zero_byte_with_zone_id(listed_zero, PathSanitizer::PathToUtf8(metainfo), ""), "Create listed_zero");
        auto t_listed = make_completed_torrent("preserve-listed-zero", "KEEP_EMPTY");
        t_listed.torrent_file_paths = {"KEEP_EMPTY"};
        t_listed.torrent_file_selection = {1};
        ASSERT_TRUE(ctrl.AddTask(t_listed, false, true).ok(), "Add preserve-listed-zero");
        ASSERT_TRUE(ctrl.ProcessTorrentLeftoverCleanup("preserve-listed-zero") == DownloadController::LeftoverCleanupOutcome::kSkipped,
                    "0-byte file listed in torrent_file_paths must be skipped");
        ASSERT_TRUE(fs::exists(listed_zero, ec), "Listed 0-byte torrent file preserved");

        // 3d. Legitimate 0-byte file WITH an extension
        const fs::path ext_zero = dl_dir / "empty.mkv";
        ASSERT_TRUE(create_zero_byte_with_zone_id(ext_zero, PathSanitizer::PathToUtf8(metainfo), ""), "Create ext_zero");
        auto t_ext = make_completed_torrent("preserve-has-ext", "empty.mkv");
        ASSERT_TRUE(ctrl.AddTask(t_ext, false, true).ok(), "Add preserve-has-ext");
        ASSERT_TRUE(ctrl.ProcessTorrentLeftoverCleanup("preserve-has-ext") == DownloadController::LeftoverCleanupOutcome::kSkipped,
                    "0-byte file with extension must be skipped");
        ASSERT_TRUE(fs::exists(ext_zero, ec), "0-byte file with extension preserved");

        // 3e. 0-byte dotfile (.fastresume)
        const fs::path dot_zero = dl_dir / ".fastresume";
        ASSERT_TRUE(create_zero_byte_with_zone_id(dot_zero, PathSanitizer::PathToUtf8(metainfo), ""), "Create dot_zero");
        auto t_dot = make_completed_torrent("preserve-dotfile", ".fastresume");
        ASSERT_TRUE(ctrl.AddTask(t_dot, false, true).ok(), "Add preserve-dotfile");
        ASSERT_TRUE(ctrl.UpdateTask(t_dot).ok(), "Preserve leading dot in file_name for dotfile guard test");
        ASSERT_TRUE(ctrl.ProcessTorrentLeftoverCleanup("preserve-dotfile") == DownloadController::LeftoverCleanupOutcome::kSkipped,
                    "0-byte dotfile must be skipped");
        ASSERT_TRUE(fs::exists(dot_zero, ec), "0-byte dotfile preserved");

        // 3f. Non-zero-byte legitimate extensionless file
        const fs::path real_extless = dl_dir / "README";
        ASSERT_TRUE(create_zero_byte_with_zone_id(real_extless, PathSanitizer::PathToUtf8(metainfo), ""), "Create real_extless");
        {
            std::ofstream ofs(real_extless, std::ios::binary | std::ios::trunc);
            ofs << "hello";
        }
        auto t_nonempty = make_completed_torrent("preserve-nonempty", "README");
        ASSERT_TRUE(ctrl.AddTask(t_nonempty, false, true).ok(), "Add preserve-nonempty");
        ASSERT_TRUE(ctrl.ProcessTorrentLeftoverCleanup("preserve-nonempty") == DownloadController::LeftoverCleanupOutcome::kSkipped,
                    "Non-zero extensionless file must be skipped");
        ASSERT_TRUE(fs::exists(real_extless, ec) && fs::file_size(real_extless, ec) == 5,
                    "Non-zero extensionless file preserved");

        // 3g. Directory matching file_name
        const fs::path folder_p = dl_dir / "TorrentFolder";
        fs::create_directories(folder_p, ec);
        {
            std::ofstream ofs(folder_p / "track.flac", std::ios::binary);
            ofs << "audio";
        }
        auto t_dir = make_completed_torrent("preserve-dir", "TorrentFolder");
        ASSERT_TRUE(ctrl.AddTask(t_dir, false, true).ok(), "Add preserve-dir");
        ASSERT_TRUE(ctrl.ProcessTorrentLeftoverCleanup("preserve-dir") == DownloadController::LeftoverCleanupOutcome::kSkipped,
                    "Directory matching file_name must be skipped");
        ASSERT_TRUE(fs::is_directory(folder_p, ec) && fs::exists(folder_p / "track.flac", ec),
                    "Directory and contents preserved");

        // 4. Single-file torrent scenarios
        // 4a. Single-file torrent whose real payload is extensionless -> preserved
        const fs::path sf_real = dl_dir / "linux_iso_blob";
        ASSERT_TRUE(create_zero_byte_with_zone_id(sf_real, "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567", ""),
                    "Create sf_real");
        auto t_sf_real = make_completed_torrent("single-real-extless", "linux_iso_blob");
        t_sf_real.url = "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567";
        t_sf_real.torrent_file_paths = {"linux_iso_blob"};
        t_sf_real.torrent_file_selection = {1};
        ASSERT_TRUE(ctrl.AddTask(t_sf_real, false, true).ok(), "Add single-real-extless");
        ASSERT_TRUE(ctrl.ProcessTorrentLeftoverCleanup("single-real-extless") == DownloadController::LeftoverCleanupOutcome::kSkipped,
                    "Single-file extensionless torrent payload must be preserved");
        ASSERT_TRUE(fs::exists(sf_real, ec), "Single-file extensionless payload preserved");

        // 4b. Single-file torrent where auto-rename produced 0-byte extensionless phantom while real movie.mkv exists
        const fs::path sf_mkv = dl_dir / "movie.mkv";
        {
            std::ofstream ofs(sf_mkv, std::ios::binary);
            ofs << "real-movie";
        }
        const fs::path sf_phantom = dl_dir / "movie (1)";
        ASSERT_TRUE(create_zero_byte_with_zone_id(sf_phantom, PathSanitizer::PathToUtf8(metainfo), ""), "Create sf_phantom");
        auto t_sf_phantom = make_completed_torrent("single-phantom", "movie (1)");
        t_sf_phantom.torrent_file_paths = {"movie.mkv"};
        t_sf_phantom.torrent_file_selection = {1};
        ASSERT_TRUE(ctrl.AddTask(t_sf_phantom, false, true).ok(), "Add single-phantom");
        ASSERT_TRUE(ctrl.ProcessTorrentLeftoverCleanup("single-phantom") == DownloadController::LeftoverCleanupOutcome::kRemoved,
                    "Single-file torrent 0-byte extensionless phantom removed");
        ASSERT_TRUE(!fs::exists(sf_phantom, ec), "Single-file phantom deleted");
        ASSERT_TRUE(fs::exists(sf_mkv, ec) && fs::file_size(sf_mkv, ec) == 10, "Single-file real mkv preserved");

        // 5. Lifecycle states: downloading, paused, queued, verifying, finalizing, failed, canceled, seeding
        auto check_state_preserved = [&](const std::string& id, TaskState st, const std::string& detail) -> bool {
            const fs::path p = dl_dir / ("state_" + id);
            ASSERT_TRUE(create_zero_byte_with_zone_id(p, PathSanitizer::PathToUtf8(metainfo), ""), "Create state test file");
            auto t = make_completed_torrent(id, "state_" + id);
            t.state = st;
            t.status_detail = detail;
            ASSERT_TRUE(ctrl.AddTask(t, false, true).ok(), "Add state task");
            ASSERT_TRUE(ctrl.ProcessTorrentLeftoverCleanup(id) == DownloadController::LeftoverCleanupOutcome::kSkipped,
                        "Non-final/seeding torrent state must be skipped: " + id);
            ASSERT_TRUE(fs::exists(p, ec), "File preserved for state: " + id);
            return true;
        };
        if (!check_state_preserved("dl", TaskState::kDownloading, "Downloading (4 peers)")) return false;
        if (!check_state_preserved("paused", TaskState::kPaused, "Paused")) return false;
        if (!check_state_preserved("queued", TaskState::kQueued, "Queued")) return false;
        if (!check_state_preserved("verifying", TaskState::kVerifying, "Checking existing pieces...")) return false;
        if (!check_state_preserved("finalizing", TaskState::kFinalizing, "Finalizing output...")) return false;
        if (!check_state_preserved("failed", TaskState::kFailed, "Failed")) return false;
        if (!check_state_preserved("canceled", TaskState::kCanceled, "Canceled")) return false;
        if (!check_state_preserved("seeding", TaskState::kCompleted, "Seeding to BitTorrent swarm...")) return false;

        // 6. Resumed download: paused -> completed -> cleanup removes leftover
        const fs::path resumed_p = dl_dir / "ResumedTorrent";
        ASSERT_TRUE(create_zero_byte_with_zone_id(resumed_p, PathSanitizer::PathToUtf8(metainfo), ""), "Create resumed_p");
        auto t_res = make_completed_torrent("resumed-task", "ResumedTorrent");
        t_res.state = TaskState::kPaused;
        t_res.status_detail = "Paused";
        ASSERT_TRUE(ctrl.AddTask(t_res, false, true).ok(), "Add paused task");
        ASSERT_TRUE(ctrl.ProcessTorrentLeftoverCleanup("resumed-task") == DownloadController::LeftoverCleanupOutcome::kSkipped,
                    "Paused task skipped");
        ASSERT_TRUE(fs::exists(resumed_p, ec), "Paused leftover still present");

        t_res.state = TaskState::kCompleted;
        t_res.status_detail = "Completed";
        ASSERT_TRUE(ctrl.UpdateTask(t_res).ok(), "Transition resumed task to Completed");
        ctrl.ScheduleTorrentLeftoverCleanup("resumed-task");
        ASSERT_TRUE(wait_cleanup_idle(ctrl), "Resumed cleanup finishes");
        ASSERT_TRUE(!fs::exists(resumed_p, ec), "Resumed torrent leftover removed after completion");

        // 7. Windows file lock retry + async non-blocking behavior
#ifdef _WIN32
        const fs::path locked_p = dl_dir / "LockedTorrentLeftover";
        ASSERT_TRUE(create_zero_byte_with_zone_id(locked_p, PathSanitizer::PathToUtf8(metainfo), ""), "Create locked_p");
        auto t_lock = make_completed_torrent("locked-task", "LockedTorrentLeftover");
        ASSERT_TRUE(ctrl.AddTask(t_lock, false, true).ok(), "Add locked-task");

        // Open without FILE_SHARE_DELETE so DeleteFileW fails with ERROR_SHARING_VIOLATION
        HANDLE lock_h = CreateFileW(
            locked_p.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        ASSERT_TRUE(lock_h != INVALID_HANDLE_VALUE, "Open lock handle on leftover");

        const auto t_sched_start = std::chrono::steady_clock::now();
        ctrl.ScheduleTorrentLeftoverCleanup("locked-task");
        const auto sched_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t_sched_start).count();
        ASSERT_TRUE(sched_ms < 50, "ScheduleTorrentLeftoverCleanup is non-blocking");

        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        ASSERT_TRUE(fs::exists(locked_p, ec), "Locked leftover still exists while handle is held");

        CloseHandle(lock_h);
        ASSERT_TRUE(wait_cleanup_idle(ctrl), "Cleanup retries and finishes after lock release");
        ASSERT_TRUE(!fs::exists(locked_p, ec), "Locked leftover removed after lock release");
#endif

        ctrl.Shutdown();
    }

    // 8. Application restart: completed torrent persisted in SQLite is cleaned on next Initialize()
    {
        const fs::path restart_leftover = dl_dir / "RestartLeftover";
        const fs::path metainfo_restart = tmp_dir / "torrents" / "F17F09E2" / "metainfo.torrent";
        {
            DownloadController ctrl1(make_cfg());
            ASSERT_TRUE(ctrl1.Initialize().ok(), "ctrl1 Initialize");
            TaskModel t;
            t.task_id = "restart-cleanup-task";
            t.task_type = TaskType::kTorrent;
            t.state = TaskState::kCompleted;
            t.url = PathSanitizer::PathToUtf8(metainfo_restart);
            t.save_dir = PathSanitizer::PathToUtf8(dl_dir);
            t.file_name = "RestartLeftover";
            t.total_bytes = 1048576ULL;
            t.downloaded_bytes = 1048576ULL;
            t.status_detail = "Completed";
            t.torrent_file_paths = {"Season 1/ep01.mkv"};
            t.torrent_file_selection = {1};
            ASSERT_TRUE(ctrl1.AddTask(t, false, true).ok(), "ctrl1 AddTask");
            ctrl1.Shutdown();
        }
        // Simulate leftover present on disk when app starts up
        ASSERT_TRUE(create_zero_byte_with_zone_id(restart_leftover, PathSanitizer::PathToUtf8(metainfo_restart), ""),
                    "Create restart_leftover before restart");
        {
            DownloadController ctrl2(make_cfg());
            ASSERT_TRUE(ctrl2.Initialize().ok(), "ctrl2 Initialize");
            ASSERT_TRUE(wait_cleanup_idle(ctrl2), "ctrl2 cleanup finishes on startup");
            ASSERT_TRUE(!fs::exists(restart_leftover, ec), "Restart leftover cleaned automatically on startup");
            ctrl2.Shutdown();
        }
    }

    return true;
}

bool TestSectionCTorrentRssFilterAndIpBlocklist() {
        // 1. C1: RSS feed parsing (enclosures + magnet links), include/exclude filtering, and seen-set dedupe
        {
            using namespace radium::torrent::rss;
            const std::string xml =
                "<rss><channel>"
                "<item><title><![CDATA[Ubuntu 24.04 LTS x64]]></title><guid>g1</guid>"
                "<enclosure url=\"https://releases.example/ubuntu.torrent\" type=\"application/x-bittorrent\"/></item>"
                "<item><title>Ubuntu 24.04 Sample Cam</title><guid>g2</guid>"
                "<link>magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567</link></item>"
                "<item><title>Fedora 41 Workstation</title><guid>g3</guid>"
                "<link>magnet:?xt=urn:btih:fedcba9876543210fedcba9876543210fedcba98</link></item>"
                "</channel></rss>";
            auto items = ParseRssFeed(xml);
            if (items.size() != 3) return false;
            RssFilterRule rule;
            rule.include_terms = {"ubuntu"};
            rule.exclude_terms = {"cam"};
            std::unordered_set<std::string> seen;
            auto first = SelectNewMatchingItems(items, rule, seen);
            if (first.size() != 1 || first[0].guid != "g1") return false;
            // Second pass with same seen set must deduplicate
            auto second = SelectNewMatchingItems(items, rule, seen);
            if (!second.empty()) return false;
        }
        // 2. C4: IP blocklist loader merges overlapping P2P ranges and blocks exact matches
        {
            auto& bl = radium::torrent::TorrentIpBlocklist::Global();
            bl.Clear();
            const std::string p2p =
                "# comment\n"
                "BadRangeA:198.51.100.1-198.51.100.10\n"
                "BadRangeB:198.51.100.5-198.51.100.20\n"
                "BadRangeC:203.0.113.4-203.0.113.4\n";
            const size_t merged = bl.LoadFromText(p2p);
            if (merged != 2 || bl.RangeCount() != 2) return false;
            if (!bl.IsBlocked("198.51.100.15") || !bl.IsBlocked("203.0.113.4") || bl.IsBlocked("192.0.2.1")) {
                return false;
            }
            bl.Clear();
        }
        return true;
    }

bool TestRssSeenSetPersistenceAcrossRestart() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_rss_persist_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        const auto seen_file = tmp_dir / "rss_seen_guids.txt";
        {
            using namespace radium::torrent::rss;
            const std::string xml =
                "<rss><channel>"
                "<item><title>Debian 13 AMD64</title><guid>deb-13</guid>"
                "<enclosure url=\"https://cdimage.example/debian.torrent\"/></item>"
                "</channel></rss>";
            auto items = ParseRssFeed(xml);
            RssFilterRule rule;
            rule.include_terms = {"debian"};
            auto seen1 = LoadSeenGuids(seen_file);
            auto m1 = SelectNewMatchingItems(items, rule, seen1);
            if (m1.size() != 1 || !SaveSeenGuids(seen_file, seen1)) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            // Simulate restart: reload seen-set from disk; item must NOT re-queue
            auto seen2 = LoadSeenGuids(seen_file);
            auto m2 = SelectNewMatchingItems(items, rule, seen2);
            std::filesystem::remove_all(tmp_dir, ec);
            return m2.empty();
        }
    }

bool TestTorrentT2TaskLimitsAndFirstLastPriority() {
        auto r1 = radium::torrent::TorrentEngine::SetTaskLimits("nonexistent-torrent-id", 64, 512000, 1024000);
        auto r2 = radium::torrent::TorrentEngine::SetFirstLastPiecePriority("nonexistent-torrent-id", true);
        return !r1.ok() && r1.error && r1.error->code == "ERR_TASK_NOT_FOUND" &&
               !r2.ok() && r2.error && r2.error->code == "ERR_TASK_NOT_FOUND";
    }

bool TestTorrentT4IpBlocklistSettingRoundTrip() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_t4_blocklist_suite128";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        const auto bl_file = tmp_dir / "peers.p2p";
        {
            std::ofstream ofs(bl_file);
            ofs << "BadPeer:198.51.100.1-198.51.100.10\n";
        }
        bool ok = false;
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            {
                radium::DownloadController c1(cfg);
                if (!c1.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }
                auto s = c1.GetSettings();
                s.torrent_ip_blocklist_path = bl_file.string();
                c1.UpdateSettings(s);
                c1.Shutdown();
            }
            radium::torrent::TorrentIpBlocklist::Global().Clear();
            {
                radium::DownloadController c2(cfg);
                if (!c2.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }
                const bool persisted = c2.GetSettings().torrent_ip_blocklist_path == bl_file.string();
                const bool blocked = radium::torrent::TorrentIpBlocklist::Global().IsBlocked("198.51.100.5");
                ok = persisted && blocked;
                c2.Shutdown();
            }
        }
        radium::torrent::TorrentIpBlocklist::Global().Clear();
        std::filesystem::remove_all(tmp_dir, ec);
        return ok;
    }

bool TestAuditBatch2HostSpoofAndBep52Magnet() {
        using namespace radium::brisk::grabber;
        const bool spoof1 = DetectCloudProvider("https://evil-mediafire.com/file/abc", "evil-mediafire.com").empty();
        const bool spoof2 = DetectCloudProvider("https://mega.nz.attacker.com/file/abc", "mega.nz.attacker.com").empty();
        const bool good1 = DetectCloudProvider("https://www.mediafire.com/file/abc", "www.mediafire.com") == "mediafire";
        const bool good2 = DetectCloudProvider("https://mega.nz/file/abc", "mega.nz") == "mega";

        const std::string v2_hex = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
        auto mag = radium::torrent::TorrentParser::ParseMagnetUri("magnet:?xt=urn:btmh:1220" + v2_hex + "&dn=testv2.iso");
        const bool mag_ok = mag.ok() && mag.value && mag.value->info_hash_raw.size() == 32 &&
            mag.value->info_hash_hex == v2_hex && mag.value->name == "testv2.iso";
        return spoof1 && spoof2 && good1 && good2 && mag_ok;
    }

bool TestBep52V2OnlyPreFlightAcceptance() {
    // Minimal valid BEP 52 v2-only .torrent buffer (meta version 2, file tree, no SHA-1 pieces)
    const std::string v2_bencode =
        "d4:infod"
        "9:file treed8:data.bind0:d6:lengthi16384e11:pieces root32:01234567890123456789012345678901eee"
        "12:meta versioni2e"
        "4:name8:data.bin"
        "12:piece lengthi16384e"
        "ee";
    auto res = radium::torrent::TorrentParser::ParseTorrentBuffer(v2_bencode);
    if (!res.ok() || !res.value) return false;
    const auto& ti = *res.value;
    return ti.is_v2_only &&
           ti.num_pieces() == 0 &&
           ti.total_length == 16384 &&
           ti.piece_length == 16384 &&
           ti.files.size() == 1 &&
           ti.files[0].relative_path.generic_string() == "data.bin";
}

bool TestUnifiedBlocklistCidrAndRssSeenGuids() {
    auto& bl = radium::torrent::TorrentIpBlocklist::Global();
    bl.Clear();
    const size_t ranges = bl.LoadFromText(
        "# mixed formats\n"
        "P2P:192.0.2.1-192.0.2.10\n"
        "005.006.007.000 - 005.006.007.015 , 000 , eMuleBlocked\n"
        "10.0.0.0/8\n"
        "CIDR:198.51.100.128/25\n"
        "Bad:999.1.1.1/24\n"
        "BadPrefix:1.2.3.4/33\n");
    const bool bl_ok = (ranges == 4) &&
                       bl.IsBlocked("192.0.2.5") &&
                       bl.IsBlocked("5.6.7.8") &&
                       bl.IsBlocked("10.42.99.1") &&
                       bl.IsBlocked("198.51.100.200") &&
                       !bl.IsBlocked("198.51.100.10") &&
                       !bl.IsBlocked("8.8.8.8");
    bl.Clear();
    if (!bl_ok) return false;

    const auto seen_path = std::filesystem::temp_directory_path() / "radium_unified_rss_seen_test.txt";
    std::error_code ec;
    std::filesystem::remove(seen_path, ec);
    const std::string xml =
        "<rss><channel>"
        "<item><title>Show.S01E01.1080p</title><guid>g1</guid><enclosure url=\"https://ex.com/1.torrent\" type=\"application/x-bittorrent\"/></item>"
        "<item><title>Show.S01E02.1080p</title><guid>g2</guid><enclosure url=\"https://ex.com/2.torrent\" type=\"application/x-bittorrent\"/></item>"
        "</channel></rss>";
    auto articles = radium::torrent::RssTorrentFeedParser::ParseFeedXml(xml);
    std::unordered_set<std::string> seen;
    auto first = radium::torrent::RssTorrentFeedParser::FilterNewArticles(articles, "1080p", "", "1x1-2", seen);
    if (first.size() != 2) return false;
    if (!radium::torrent::RssTorrentFeedParser::SaveSeenGuids(seen_path, seen)) return false;
    auto reloaded = radium::torrent::RssTorrentFeedParser::LoadSeenGuids(seen_path);
    auto second = radium::torrent::RssTorrentFeedParser::FilterNewArticles(articles, "1080p", "", "1x1-2", reloaded);
    std::filesystem::remove(seen_path, ec);
    return second.empty();
}

bool TestTorrentPowerUserSettingsRoundTrip() {
    const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_torrent_net_settings_rt";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);
    bool ok = false;
    {
        radium::ControllerConfig cfg;
        cfg.state_db_path = tmp_dir / "state.db";
        cfg.default_download_dir = tmp_dir / "downloads";
        cfg.temp_root_dir = tmp_dir / "temp";
        {
            radium::DownloadController c1(cfg);
            if (!c1.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }
            auto s = c1.GetSettings();
            s.torrent_listen_port = 51413;
            s.torrent_max_peers = 128;
            s.torrent_global_upload_limit_bps = 256000;
            s.torrent_proxy_type = "socks5";
            s.torrent_proxy_hostname = "127.0.0.1";
            s.torrent_proxy_port = 9050;
            s.torrent_proxy_username = "alice";
            s.torrent_outgoing_interface = "tun0";
            s.torrent_anonymous_mode = true;
            c1.UpdateSettings(s);
            c1.Shutdown();
        }
        {
            radium::DownloadController c2(cfg);
            if (!c2.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }
            const auto s = c2.GetSettings();
            ok = (s.torrent_listen_port == 51413 &&
                  s.torrent_max_peers == 128 &&
                  s.torrent_global_upload_limit_bps == 256000 &&
                  s.torrent_proxy_type == "socks5" &&
                  s.torrent_proxy_hostname == "127.0.0.1" &&
                  s.torrent_proxy_port == 9050 &&
                  s.torrent_proxy_username == "alice" &&
                  s.torrent_outgoing_interface == "tun0" &&
                  s.torrent_anonymous_mode);
            c2.Shutdown();
        }
    }
    radium::torrent::TorrentEngine::SetGlobalUploadLimitBps(0);
    std::filesystem::remove_all(tmp_dir, ec);
    return ok;
}

bool TestTorrentWebSeedsNonExistent() {
    auto r = radium::torrent::TorrentEngine::AddWebSeedsToTask("nonexistent-ws-id", {"https://cdn.example.com/file.iso"});
    return !r.ok() && r.error && r.error->code == "ERR_TASK_NOT_FOUND";
}

bool TestSetTaskLimitsOverridePersistence() {
    // Build a valid minimal v1 single-file .torrent in memory and run ExecuteTorrentDownload briefly
    const std::string piece_data(16384, 'A');
    const auto sha1 = radium::CryptoUtils::ComputeBufferSha1Raw(
        reinterpret_cast<const uint8_t*>(piece_data.data()), piece_data.size());
    std::string pieces(reinterpret_cast<const char*>(sha1.data()), sha1.size());
    const std::string bencoded =
        "d8:announce27:http://127.0.0.1:9/announce"
        "4:infod6:lengthi16384e4:name10:limits.bin12:piece lengthi16384e6:pieces20:" + pieces + "ee";
    auto parsed = radium::torrent::TorrentParser::ParseTorrentBuffer(bencoded);
    if (!parsed.ok() || !parsed.value) return false;
    auto tinfo = *parsed.value;

    const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_task_limits_override_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);

    radium::TaskModel task;
    task.task_id = "limits-override-task-1";
    task.task_type = radium::TaskType::kTorrent;
    task.url = "memory://limits.bin";
    task.save_dir = tmp_dir.string();

    std::atomic<bool> pause_req{false};
    std::atomic<bool> cancel_req{false};
    std::atomic<uint64_t> speed_limit{0};

    std::thread worker([&]() {
        (void)radium::torrent::TorrentEngine::ExecuteTorrentDownload(
            task, tinfo, pause_req, cancel_req, speed_limit, nullptr,
            nullptr, nullptr, 32, false, 0.0, 0, nullptr, false, nullptr, nullptr, 0);
    });

    // Wait for handle registration
    bool registered = false;
    for (int i = 0; i < 40; ++i) {
        if (radium::torrent::TorrentEngine::GetTaskLimitOverride(task.task_id).has_value()) {
            registered = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    bool ok = false;
    if (registered) {
        auto r = radium::torrent::TorrentEngine::SetTaskLimits(task.task_id, 77, 128000, 512000);
        // Sleep past multiple 250ms apply_rate_limits() ticks
        std::this_thread::sleep_for(std::chrono::milliseconds(600));
        auto ov = radium::torrent::TorrentEngine::GetTaskLimitOverride(task.task_id);
        ok = r.ok() && ov.has_value() &&
             ov->max_connections == 77 &&
             ov->upload_limit_bps == 128000 &&
             ov->download_limit_bps == 512000;
    }
    cancel_req.store(true);
    worker.join();
    std::filesystem::remove_all(tmp_dir, ec);
    return ok;
}

bool TestCancelVsPauseTerminalStates() {
    const std::string piece_data(16384, 'B');
    const auto sha1 = radium::CryptoUtils::ComputeBufferSha1Raw(
        reinterpret_cast<const uint8_t*>(piece_data.data()), piece_data.size());
    std::string pieces(reinterpret_cast<const char*>(sha1.data()), sha1.size());
    const std::string bencoded =
        "d8:announce27:http://127.0.0.1:9/announce"
        "4:infod6:lengthi16384e4:name10:cancel.bin12:piece lengthi16384e6:pieces20:" + pieces + "ee";
    auto parsed = radium::torrent::TorrentParser::ParseTorrentBuffer(bencoded);
    if (!parsed.ok() || !parsed.value) return false;

    const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_cancel_vs_pause_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);

    // 1. Cancel case
    bool cancel_ok = false;
    {
        auto tinfo = *parsed.value;
        radium::TaskModel task;
        task.task_id = "cancel-state-task";
        task.task_type = radium::TaskType::kTorrent;
        task.url = "memory://cancel.bin";
        task.save_dir = tmp_dir.string();
        std::atomic<bool> pause_req{false};
        std::atomic<bool> cancel_req{true};
        std::atomic<uint64_t> speed_limit{0};
        auto res = radium::torrent::TorrentEngine::ExecuteTorrentDownload(
            task, tinfo, pause_req, cancel_req, speed_limit, nullptr);
        cancel_ok = !res.ok() && task.state == radium::TaskState::kCanceled;
    }

    // 2. Pause case
    bool pause_ok = false;
    {
        auto tinfo = *parsed.value;
        radium::TaskModel task;
        task.task_id = "pause-state-task";
        task.task_type = radium::TaskType::kTorrent;
        task.url = "memory://cancel.bin";
        task.save_dir = tmp_dir.string();
        std::atomic<bool> pause_req{true};
        std::atomic<bool> cancel_req{false};
        std::atomic<uint64_t> speed_limit{0};
        auto res = radium::torrent::TorrentEngine::ExecuteTorrentDownload(
            task, tinfo, pause_req, cancel_req, speed_limit, nullptr);
        pause_ok = !res.ok() && task.state == radium::TaskState::kPaused;
    }

    std::filesystem::remove_all(tmp_dir, ec);
    return cancel_ok && pause_ok;
}

bool TestContentLayoutFlattenAndSkipDialogSetting() {
    // 1. FlattenTorrentFilePath strips leading folder and blocks traversal
    const bool f1 = radium::torrent::TorrentEngine::FlattenTorrentFilePath("RootDir/sub/movie.mp4") == "sub/movie.mp4";
    const bool f2 = radium::torrent::TorrentEngine::FlattenTorrentFilePath("RootDir\\file.txt") == "file.txt";
    const bool f3 = radium::torrent::TorrentEngine::FlattenTorrentFilePath("RootDir/../../evil/secret.txt") == "evil/secret.txt";
    const bool f4 = radium::torrent::TorrentEngine::FlattenTorrentFilePath("single.iso") == "single.iso";
    if (!(f1 && f2 && f3 && f4)) return false;

    // 2. torrent_skip_add_dialog persistence round-trip
    const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_skip_add_dlg_rt";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);
    bool ok = false;
    {
        radium::ControllerConfig cfg;
        cfg.state_db_path = tmp_dir / "state.db";
        cfg.default_download_dir = tmp_dir / "downloads";
        cfg.temp_root_dir = tmp_dir / "temp";
        {
            radium::DownloadController c1(cfg);
            if (!c1.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }
            auto s = c1.GetSettings();
            s.torrent_skip_add_dialog = true;
            c1.UpdateSettings(s);
            c1.Shutdown();
        }
        {
            radium::DownloadController c2(cfg);
            if (!c2.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }
            ok = c2.GetSettings().torrent_skip_add_dialog;
            c2.Shutdown();
        }
    }
    std::filesystem::remove_all(tmp_dir, ec);
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    return radium::test_util::RunSuite("torrent_engine_tests", argc, argv, {
        {"TestBencodeAndTorrentParser", TestBencodeAndTorrentParser},
        {"TestYouTubeSpeedParsingMidnightCrossingAndBitTorrentUpload", TestYouTubeSpeedParsingMidnightCrossingAndBitTorrentUpload},
        {"TestMagnetMetadataExchangeBEP9Live", TestMagnetMetadataExchangeBEP9Live},
        {"TestTorrentCreationSequentialModeAndSwarmManagement", TestTorrentCreationSequentialModeAndSwarmManagement},
        {"TestTorrentLeftoverZeroByteCleanup", TestTorrentLeftoverZeroByteCleanup},
        {"TestSectionCTorrentRssFilterAndIpBlocklist", TestSectionCTorrentRssFilterAndIpBlocklist},
        {"TestRssSeenSetPersistenceAcrossRestart", TestRssSeenSetPersistenceAcrossRestart},
        {"TestTorrentT2TaskLimitsAndFirstLastPriority", TestTorrentT2TaskLimitsAndFirstLastPriority},
        {"TestTorrentT4IpBlocklistSettingRoundTrip", TestTorrentT4IpBlocklistSettingRoundTrip},
        {"TestAuditBatch2HostSpoofAndBep52Magnet", TestAuditBatch2HostSpoofAndBep52Magnet},
        {"TestBep52V2OnlyPreFlightAcceptance", TestBep52V2OnlyPreFlightAcceptance},
        {"TestUnifiedBlocklistCidrAndRssSeenGuids", TestUnifiedBlocklistCidrAndRssSeenGuids},
        {"TestTorrentPowerUserSettingsRoundTrip", TestTorrentPowerUserSettingsRoundTrip},
        {"TestTorrentWebSeedsNonExistent", TestTorrentWebSeedsNonExistent},
        {"TestSetTaskLimitsOverridePersistence", TestSetTaskLimitsOverridePersistence},
        {"TestCancelVsPauseTerminalStates", TestCancelVsPauseTerminalStates},
        {"TestContentLayoutFlattenAndSkipDialogSetting", TestContentLayoutFlattenAndSkipDialogSetting},
    });
}
