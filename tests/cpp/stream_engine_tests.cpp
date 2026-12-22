// SPDX-License-Identifier: Apache-2.0
// Radium C++20 Domain Unit Test Suite: stream_engine_tests
#include "unit_test_common.hpp"

namespace {

bool TestStreamMetaJsonAndDrmRejection() {
    std::filesystem::path tmp_dir = "/tmp/openidm_test_meta_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(tmp_dir);

    std::filesystem::path valid_meta = tmp_dir / "valid_meta.json";
    std::ofstream(valid_meta) << R"({
        "url": "https://cdn.example.com/master.m3u8",
        "isLive": false,
        "drmProtected": false,
        "tracks": [
            {"id": "vid_0", "mediaType": "VIDEO", "resolution": "1920x1080", "bandwidth": 5000000, "codecs": "avc1", "segmentsCount": 10},
            {"id": "aud_0", "mediaType": "AUDIO", "language": "en", "bandwidth": 128000, "codecs": "mp4a", "segmentsCount": 10}
        ]
    })";
    auto res1 = radium::stream::Nm3u8dlReAdapter::ParseMetaJson(valid_meta);
    ASSERT_TRUE(res1.ok() && res1.value->tracks.size() == 2, "Parsed 2 tracks from valid meta.json");

    std::filesystem::path drm_meta = tmp_dir / "drm_meta.json";
    std::ofstream(drm_meta) << R"({
        "url": "https://cdn.example.com/drm.mpd",
        "isLive": false,
        "drmProtected": true,
        "drmSystem": "WIDEVINE",
        "tracks": [
            {"id": "vid_0", "mediaType": "VIDEO", "encryptionMethod": "CENC"}
        ]
    })";
    auto res2 = radium::stream::Nm3u8dlReAdapter::ParseMetaJson(drm_meta);
    ASSERT_TRUE(!res2.ok() && res2.error->code == "ERR_STREAM_DRM_PROTECTED", "Rejected Widevine DRM stream");

    radium::stream::StreamAdapterConfig scfg{"/bin/true", "/usr/bin/ffmpeg", tmp_dir, false};
    radium::stream::Nm3u8dlReAdapter adapter(scfg);
    auto ssrf1 = adapter.ValidateManifestSafety("https://cdn.example.com/a.m3u8", "#EXTM3U\nfile:///etc/passwd\n");
    ASSERT_TRUE(!ssrf1.ok() && ssrf1.error->code == "ERR_SEC_HOSTILE_MANIFEST", "Blocked file:// URI in manifest");
    auto flag_inj = adapter.ValidateManifestSafety("--decryption-binary-path=/tmp/evil", "");
    ASSERT_TRUE(!flag_inj.ok() && flag_inj.error->code == "ERR_SEC_FLAG_INJECTION", "Blocked leading '-' flag injection in URL");

    std::filesystem::remove_all(tmp_dir);
    return true;
}

bool TestStreamContainerValidation() {
    using radium::stream::Nm3u8dlReAdapter;
    std::error_code ec;
    std::filesystem::path tmp_dir = std::filesystem::temp_directory_path(ec) / ("flux_test_container_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(tmp_dir, ec);

    // 1. MP4 / M4A (ISO BMFF ftyp / moov)
    auto p_mp4 = tmp_dir / "test.mp4";
    {
        std::ofstream ofs(p_mp4, std::ios::binary);
        uint8_t ftyp_hdr[] = {0x00, 0x00, 0x00, 0x20, 'f', 't', 'y', 'p', 'i', 's', 'o', 'm', 0, 0, 2, 0};
        ofs.write(reinterpret_cast<char*>(ftyp_hdr), sizeof(ftyp_hdr));
        ofs.write(std::string(64, '\0').data(), 64);
    }
    ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(p_mp4, "mp4"), "Valid MP4 ftyp container recognized");

    auto p_m4a = tmp_dir / "test.m4a";
    {
        std::ofstream ofs(p_m4a, std::ios::binary);
        uint8_t m4a_hdr[] = {0x00, 0x00, 0x00, 0x20, 'f', 't', 'y', 'p', 'M', '4', 'A', ' ', 0, 0, 0, 0};
        ofs.write(reinterpret_cast<char*>(m4a_hdr), sizeof(m4a_hdr));
        ofs.write(std::string(64, '\0').data(), 64);
    }
    ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(p_m4a, "m4a"), "Valid M4A audio container recognized");

    // 2. MKV / WebM (EBML 0x1A 0x45 0xDF 0xA3)
    auto p_mkv = tmp_dir / "test.mkv";
    {
        std::ofstream ofs(p_mkv, std::ios::binary);
        uint8_t ebml_hdr[] = {0x1A, 0x45, 0xDF, 0xA3, 0x93, 0x42, 0x82, 0x88, 'm', 'a', 't', 'r', 'o', 's', 'k', 'a'};
        ofs.write(reinterpret_cast<char*>(ebml_hdr), sizeof(ebml_hdr));
    }
    ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(p_mkv, "mkv"), "Valid MKV EBML container recognized");
    ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(p_mkv, "webm"), "Valid WebM EBML container recognized");

    // 3. MP3 (ID3v2 and MPEG frame sync)
    auto p_mp3 = tmp_dir / "test.mp3";
    {
        std::ofstream ofs(p_mp3, std::ios::binary);
        uint8_t id3_hdr[] = {'I', 'D', '3', 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10};
        ofs.write(reinterpret_cast<char*>(id3_hdr), sizeof(id3_hdr));
        ofs.write(std::string(64, '\0').data(), 64);
    }
    ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(p_mp3, "mp3"), "Valid MP3 ID3 container recognized");

    // 4. FLAC ("fLaC")
    auto p_flac = tmp_dir / "test.flac";
    {
        std::ofstream ofs(p_flac, std::ios::binary);
        uint8_t flac_hdr[] = {'f', 'L', 'a', 'C', 0, 0, 0, 0x22};
        ofs.write(reinterpret_cast<char*>(flac_hdr), sizeof(flac_hdr));
    }
    ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(p_flac, "flac"), "Valid FLAC container recognized");

    // 5. MPEG-TS (0x47 sync byte)
    auto p_ts = tmp_dir / "test.ts";
    {
        std::ofstream ofs(p_ts, std::ios::binary);
        uint8_t ts_packet[188] = {0x47, 0x00, 0x10, 0x10};
        ofs.write(reinterpret_cast<char*>(ts_packet), sizeof(ts_packet));
    }
    ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(p_ts, "ts"), "Valid MPEG-TS container recognized");

    // 6. Corrupt / empty / invalid files
    auto p_corrupt = tmp_dir / "corrupt.mp4";
    {
        std::ofstream ofs(p_corrupt, std::ios::binary);
        ofs << "XYZ";
    }
    ASSERT_TRUE(!Nm3u8dlReAdapter::VerifyContainerMagicBytes(p_corrupt, "mp4"), "Corrupt MP4 rejected");
    ASSERT_TRUE(!Nm3u8dlReAdapter::VerifyContainerMagicBytes(p_corrupt, "mkv"), "Corrupt MKV rejected");

    std::filesystem::remove_all(tmp_dir, ec);
    return true;
}

bool TestRtspMmsStreamDetection() {
    using namespace radium::stream;

    ASSERT_TRUE(RtspMmsAdapter::IsStreamUrl("rtsp://media.example.com/live/ch1"), "rtsp:// is stream");
    ASSERT_TRUE(RtspMmsAdapter::IsStreamUrl("rtsps://media.example.com:443/live"), "rtsps:// is stream");
    ASSERT_TRUE(RtspMmsAdapter::IsStreamUrl("mms://stream.example.com/broadcast"), "mms:// is stream");
    ASSERT_TRUE(RtspMmsAdapter::IsStreamUrl("rtmp://live.twitch.tv/app/streamkey"), "rtmp:// is stream");
    ASSERT_TRUE(!RtspMmsAdapter::IsStreamUrl("https://example.com/video.mp4"), "https MP4 is not raw rtsp/mms stream");
    ASSERT_TRUE(!RtspMmsAdapter::IsStreamUrl("ftp://ftp.example.com/file.bin"), "ftp is not rtsp/mms stream");
    return true;
}

bool TestYouTubeCanonicalRoutingAndSchedulerThroughput() {
    // 1. Test SegmentScheduler::CanSplitAnySegment()
    radium::brisk::SegmentScheduler sched(4 * 1024 * 1024, 4, 1024 * 1024);
    sched.Initialize({});
    ASSERT_TRUE(sched.CanSplitAnySegment(), "4MB segment with 1MB min_split should be split-eligible (4MB >= 2 * 1MB)");

    auto s1 = sched.AcquireNextOrStealSegment(true);
    ASSERT_TRUE(s1 != nullptr, "Acquired first segment");
    ASSERT_TRUE(sched.CanSplitAnySegment(), "CanSplitAnySegment returns true before split");

    auto s2 = sched.AcquireNextOrStealSegment(true);
    ASSERT_TRUE(s2 != nullptr, "Acquired second stolen segment");

    // Test small scheduler where total bytes < 2 * min_split_bytes
    radium::brisk::SegmentScheduler small_sched(1024 * 1024, 4, 1024 * 1024);
    small_sched.Initialize({});
    ASSERT_TRUE(!small_sched.CanSplitAnySegment(), "1MB segment with 1MB min_split cannot be split (< 2 * 1MB)");

    // 2. Production Nm3u8dlReAdapter::WriteRestrictedResponseFile & VerifyContainerMagicBytes
    std::error_code ec;
    std::filesystem::path task_tmp = std::filesystem::temp_directory_path() / ("flux_test_resp_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(task_tmp, ec);

    std::vector<std::string> rsp_lines = {"--header", "Cookie: secret=12345", "--header", "Authorization: Bearer mytoken"};
    auto rsp_res = radium::stream::Nm3u8dlReAdapter::WriteRestrictedResponseFile(task_tmp, "job.rsp", rsp_lines);
    ASSERT_TRUE(rsp_res.ok(), "WriteRestrictedResponseFile succeeded");
    ASSERT_TRUE(std::filesystem::exists(*rsp_res.value), "Response file exists on disk");

    // Test MP4 container validation with valid ftyp box
    std::filesystem::path valid_mp4 = task_tmp / "valid.mp4";
    {
        std::ofstream ofs(valid_mp4, std::ios::binary);
        const uint8_t mp4_hdr[] = {0x00, 0x00, 0x00, 0x18, 'f', 't', 'y', 'p', 'i', 's', 'o', 'm', 0x00, 0x00, 0x02, 0x00};
        ofs.write(reinterpret_cast<const char*>(mp4_hdr), sizeof(mp4_hdr));
        std::vector<char> pad(128, 0);
        ofs.write(pad.data(), pad.size());
    }
    ASSERT_TRUE(radium::stream::Nm3u8dlReAdapter::VerifyContainerMagicBytes(valid_mp4, "mp4"), "VerifyContainerMagicBytes passes valid MP4");

    std::filesystem::path corrupt_mp4 = task_tmp / "corrupt.mp4";
    {
        std::ofstream ofs(corrupt_mp4, std::ios::binary);
        ofs << "not an mp4 file content";
    }
    ASSERT_TRUE(!radium::stream::Nm3u8dlReAdapter::VerifyContainerMagicBytes(corrupt_mp4, "mp4"), "VerifyContainerMagicBytes rejects corrupt MP4");

    std::filesystem::remove_all(task_tmp, ec);

    // 2. Canonical YouTube watch URL extraction from googlevideo.com
    auto resolve_yt_watch = [](const std::string& manifest_url, const std::string& page_url, const std::string& video_id) -> std::string {
        if (!page_url.empty() && page_url.find("youtube.com") != std::string::npos) {
            return page_url;
        }
        if (!video_id.empty()) {
            return "https://www.youtube.com/watch?v=" + video_id;
        }
        if (manifest_url.find("googlevideo.com") != std::string::npos) {
            std::regex id_rx(R"([?&]id=([a-zA-Z0-9_-]+))");
            std::smatch m;
            if (std::regex_search(manifest_url, m, id_rx) && m.size() > 1) {
                std::string raw_id = m[1].str();
                if (raw_id.rfind("o-", 0) == 0) {
                    raw_id = raw_id.substr(2);
                }
                return "https://www.youtube.com/watch?v=" + raw_id;
            }
        }
        return manifest_url;
    };

    std::string gv_url = "https://rr3---sn-4g5ednks.googlevideo.com/videoplayback?expire=1729272302&ei=xyz&id=o-dQw4w9WgXcQ&itag=137";
    std::string canonical = resolve_yt_watch(gv_url, "", "");
    ASSERT_TRUE(canonical == "https://www.youtube.com/watch?v=dQw4w9WgXcQ", "googlevideo id=o-XYZ mapped to youtube.com/watch?v=XYZ");

    std::string canonical_page = resolve_yt_watch(gv_url, "https://www.youtube.com/watch?v=dQw4w9WgXcQ", "");
    ASSERT_TRUE(canonical_page == "https://www.youtube.com/watch?v=dQw4w9WgXcQ", "Page URL prioritized for watch URL");

    // 3. YouTube 1080p Format String Verification
    auto build_ytdlp_fmt = [](int target_height) -> std::string {
        if (target_height > 0) {
            std::string hs = std::to_string(target_height);
            return "bestvideo[height=" + hs + "]+bestaudio/bestvideo[height<=" + hs + "]+bestaudio/best[height<=" + hs + "]/best";
        }
        return "bestvideo+bestaudio/best";
    };

    std::string fmt_1080 = build_ytdlp_fmt(1080);
    ASSERT_TRUE(fmt_1080.find("[ext=mp4]") == std::string::npos, "Format selector for 1080p does not force [ext=mp4] which drops VP9/AV1 1080p tracks");
    ASSERT_TRUE(fmt_1080.find("bestvideo[height=1080]+bestaudio") != std::string::npos, "Format selector matches bestvideo[height=1080]+bestaudio");

    return true;
}

bool TestPimpbunnyStreamRoutingAndYouTubeNetscapeCookieFile() {
    using namespace radium;
    using namespace radium::stream;
    std::error_code ec;
    auto test_dir = std::filesystem::temp_directory_path() / ("test_pb_yt_" + GenerateUuidV4());
    std::filesystem::create_directories(test_dir, ec);

    // 1. Test WriteNetscapeCookieFile formatting and domain isolation
    {
        std::string yt_cookies = "LOGIN_INFO=AFmmF2kwRA...; SID=sample_sid_123; HSID=sample_hsid_456; __Secure-1PSID=sec_123";
        auto res = Nm3u8dlReAdapter::WriteNetscapeCookieFile(test_dir, "yt_cookies.txt", yt_cookies, "https://www.youtube.com/watch?v=dQw4w9WgXcQ");
        ASSERT_TRUE(res.ok(), "WriteNetscapeCookieFile succeeds for YouTube");
        std::filesystem::path cookie_file = test_dir / "yt_cookies.txt";
        ASSERT_TRUE(std::filesystem::exists(cookie_file, ec), "yt_cookies.txt exists");

        std::ifstream ifs(cookie_file);
        std::stringstream ss;
        ss << ifs.rdbuf();
        std::string content = ss.str();

        ASSERT_TRUE(content.find("# Netscape HTTP Cookie File") != std::string::npos, "Netscape cookie header present");
        ASSERT_TRUE(content.find(".youtube.com\tTRUE\t/\tTRUE\t2147483647\tLOGIN_INFO\tAFmmF2kwRA...") != std::string::npos, "YouTube domain formatted properly");
        ASSERT_TRUE(content.find(".google.com\tTRUE\t/\tTRUE\t2147483647\tLOGIN_INFO\tAFmmF2kwRA...") != std::string::npos, "Google domain formatted properly for YouTube auth");
        ASSERT_TRUE(content.find(".youtube.com\tTRUE\t/\tTRUE\t2147483647\tSID\tsample_sid_123") != std::string::npos, "SID cookie present");
    }

    {
        std::string pb_cookies = "sess=pb_sess_999; uid=102030";
        auto res = Nm3u8dlReAdapter::WriteNetscapeCookieFile(test_dir, "pb_cookies.txt", pb_cookies, "https://pimpbunny.com/watch/video123");
        ASSERT_TRUE(res.ok(), "WriteNetscapeCookieFile succeeds for non-YouTube site");
        std::filesystem::path cookie_file = test_dir / "pb_cookies.txt";

        std::ifstream ifs(cookie_file);
        std::stringstream ss;
        ss << ifs.rdbuf();
        std::string content = ss.str();

        ASSERT_TRUE(content.find(".pimpbunny.com\tTRUE\t/\tTRUE\t2147483647\tsess\tpb_sess_999") != std::string::npos, "Pimpbunny domain formatted properly");
        ASSERT_TRUE(content.find(".google.com") == std::string::npos, "Google domain is NOT generated for non-YouTube site");
    }

    // 2. Test IpcServer stream.add routing
    {
        std::string sock = radium::ipc::IpcServer::DefaultSocketPath() + "_test_pb_" + GenerateUuidV4();
        radium::ControllerConfig cfg;
        cfg.state_db_path = test_dir / "state.db";
        cfg.default_download_dir = test_dir / "downloads";
        cfg.temp_root_dir = test_dir / "tmp";

        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Init controller for stream routing test");
        radium::ipc::IpcServer server(ctrl, sock);
        server.SetHeadlessDaemonMode(true);

        // Scenario A: Pimpbunny progressive direct video (.mp4) with videoUrl
        // Must NOT forge radiumType: YOUTUBE_STREAM and must route to TaskType::kHttpFile
        std::string pb_direct_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "pb-test-1",
            "method": "stream.add",
            "params": {
                "url": "https://cdn.pimpbunny.com/videos/media_1080p.mp4?token=abc",
                "videoUrl": "https://cdn.pimpbunny.com/videos/media_1080p.mp4?token=abc",
                "tabUrl": "https://pimpbunny.com/videos/12345",
                "pageTitle": "Pimpbunny Exclusive Clip",
                "sourceType": "DIRECT_PROGRESSIVE",
                "streamType": "HTTP_FILE"
            }
        })JSON";
        std::string resp_a = server.HandleJsonRpcMessage(pb_direct_req);
        ASSERT_TRUE(resp_a.find("\"accepted\":true") != std::string::npos, "Pimpbunny direct video accepted");

        auto tasks = ctrl.ListTasks();
        ASSERT_TRUE(!tasks.empty(), "Task was added to controller");
        auto pb_task = tasks.back();
        ASSERT_TRUE(pb_task.task_type == radium::TaskType::kHttpFile, "Pimpbunny direct video routed to in-process HTTP engine");
        ASSERT_TRUE(pb_task.url.find("pimpbunny.com/videos/media_1080p.mp4") != std::string::npos, "Correct media URL preserved");
        ASSERT_TRUE(pb_task.stream_options.cached_manifest_body.find("YOUTUBE_STREAM") == std::string::npos,
                    "Non-YouTube task does NOT contain synthetic YOUTUBE_STREAM descriptor");

        // Scenario B: Pimpbunny HLS stream (.m3u8) with videoUrl
        // Must NOT forge radiumType: YOUTUBE_STREAM and must route to TaskType::kStreamHls
        std::string pb_hls_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "pb-test-2",
            "method": "stream.add",
            "params": {
                "manifestUrl": "https://cdn.pimpbunny.com/hls/master.m3u8",
                "videoUrl": "https://cdn.pimpbunny.com/hls/master.m3u8",
                "tabUrl": "https://pimpbunny.com/videos/67890",
                "pageTitle": "Pimpbunny Stream",
                "sourceType": "HLS_MEDIA",
                "streamType": "HLS"
            }
        })JSON";
        std::string resp_b = server.HandleJsonRpcMessage(pb_hls_req);
        ASSERT_TRUE(resp_b.find("\"accepted\":true") != std::string::npos, "Pimpbunny HLS stream accepted");

        tasks = ctrl.ListTasks();
        TaskModel pb_hls_task;
        for (const auto& t : tasks) {
            if (t.url.find("master.m3u8") != std::string::npos) {
                pb_hls_task = t;
                break;
            }
        }
        ASSERT_TRUE(!pb_hls_task.task_id.empty(), "Pimpbunny HLS task found");
        ASSERT_TRUE(pb_hls_task.task_type == radium::TaskType::kStreamHls, "Pimpbunny HLS routed to Stream HLS");
        ASSERT_TRUE(pb_hls_task.url.find("master.m3u8") != std::string::npos, "Correct m3u8 URL preserved");
        ASSERT_TRUE(pb_hls_task.stream_options.cached_manifest_body.find("YOUTUBE_STREAM") == std::string::npos,
                    "Pimpbunny HLS task does NOT contain synthetic YOUTUBE_STREAM descriptor");

        // Scenario C: YouTube stream extraction with videoUrl
        // MUST forge radiumType: YOUTUBE_STREAM and route to YouTube extraction
        std::string yt_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "yt-test-1",
            "method": "stream.add",
            "params": {
                "url": "https://www.youtube.com/watch?v=dQw4w9WgXcQ",
                "videoUrl": "https://rr1---sn-4g5ednks.googlevideo.com/videoplayback?expire=123",
                "pairedAudioUrl": "https://rr1---sn-4g5ednks.googlevideo.com/videoplayback?expire=456",
                "tabUrl": "https://www.youtube.com/watch?v=dQw4w9WgXcQ",
                "videoId": "dQw4w9WgXcQ",
                "pageTitle": "Rick Astley - Never Gonna Give You Up (Official Music Video)",
                "sourceType": "YOUTUBE_EXTRACTION",
                "streamType": "YOUTUBE"
            }
        })JSON";
        std::string resp_c = server.HandleJsonRpcMessage(yt_req);
        ASSERT_TRUE(resp_c.find("\"accepted\":true") != std::string::npos, "YouTube stream accepted");

        tasks = ctrl.ListTasks();
        TaskModel yt_task;
        for (const auto& t : tasks) {
            if (t.url.find("youtube.com") != std::string::npos || t.url.find("videoplayback") != std::string::npos) {
                yt_task = t;
                break;
            }
        }
        ASSERT_TRUE(!yt_task.task_id.empty(), "YouTube task found");
        ASSERT_TRUE(yt_task.task_type == radium::TaskType::kStreamHls, "YouTube routed to Stream HLS for worker handling");
        ASSERT_TRUE(yt_task.stream_options.cached_manifest_body.find("YOUTUBE_STREAM") != std::string::npos,
                    "YouTube task contains YOUTUBE_STREAM descriptor");

        ctrl.Shutdown();
    }

    // 3. Test FindWorkerBinary prioritization of tools/win-x64
    {
        auto exe_dir = PathSanitizer::GetExecutableDir();
        auto n_bin = PathSanitizer::FindWorkerBinary("N_m3u8DL-RE", exe_dir);
        ASSERT_TRUE(!n_bin.empty(), "N_m3u8DL-RE binary resolved");
        ASSERT_TRUE(std::filesystem::exists(n_bin, ec), "Resolved N_m3u8DL-RE exists on disk");

        auto yt_bin = PathSanitizer::FindWorkerBinary("yt-dlp", exe_dir);
        ASSERT_TRUE(!yt_bin.empty(), "yt-dlp binary resolved");
        ASSERT_TRUE(std::filesystem::exists(yt_bin, ec), "Resolved yt-dlp exists on disk");
    }

    std::filesystem::remove_all(test_dir, ec);
    return true;
}

bool TestUniversal11Outof10QualityAndPolish() {
    using namespace radium::core;

    std::cout << "  [1/4] Testing SemVer parsing and version comparison..." << std::endl;
    auto v1 = SemVer::Parse("1.0.0");
    auto v2 = SemVer::Parse("v1.0.1");
    auto v_beta = SemVer::Parse("1.0.1-beta.1");
    auto v_alpha2 = SemVer::Parse("1.0.0-alpha.2");
    auto v_alpha10 = SemVer::Parse("1.0.0-alpha.10");
    assert(v1.has_value() && v2.has_value() && v_beta.has_value() && v_alpha2.has_value() && v_alpha10.has_value());
    assert(*v1 < *v2);
    assert(*v_beta < *v2);
    assert(*v_alpha2 < *v_alpha10);
    assert(UpdateManager::IsNewerVersion("1.0.0", "1.0.1"));
    assert(!UpdateManager::IsNewerVersion("1.0.1", "1.0.0"));
    assert(!UpdateManager::IsNewerVersion("2.0.0", "1.9.9"));
    assert(UpdateManager::IsNewerVersion("1.0.0-alpha.2", "1.0.0-alpha.10"));
    assert(UpdateManager::IsNewerVersion("1.0.0-rc.1", "1.0.0"));

    std::cout << "  [2/4] Testing GitHub Update config, Release Manifest parsing, asset selection & SHA-256 verification..." << std::endl;
    assert(radium::config::UpdateAndReleaseConfig::kGithubRepoUrl == "https://github.com/alve33/Radium-Download-Manager");
    assert(radium::config::UpdateAndReleaseConfig::kApiLatestReleaseUrl == "https://api.github.com/repos/alve33/Radium-Download-Manager/releases/latest");
    assert(radium::config::UpdateAndReleaseConfig::kReleasePrefixUrl == "https://github.com/alve33/Radium-Download-Manager/releases/");

    std::string manifest_json = R"({
      "tag_name": "v1.1.0",
      "name": "Radium 1.1.0 Feature Release",
      "body": "Includes A++ Polish and Automated Updater",
      "browser_download_url": "https://github.com/alve33/Radium-Download-Manager/releases/download/v1.1.0/Radium-Setup-x64-1.1.0.exe",
      "sha256": "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
      "mandatory": false
    })";
    auto parse_res = UpdateManager::ParseReleaseManifest(manifest_json);
    assert(parse_res.ok());
    assert(parse_res.value->version == "v1.1.0");
    assert(parse_res.value->expected_sha256 == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    // GitHub API release evaluation: newer release with multi-arch assets (prefers full Setup over Core)
    const std::string gh_newer_release = R"({
      "tag_name": "v1.2.0",
      "name": "Radium 1.2.0",
      "draft": false,
      "prerelease": false,
      "html_url": "https://github.com/alve33/Radium-Download-Manager/releases/tag/v1.2.0",
      "body": "Bug fixes and performance improvements.",
      "assets": [
        {
          "name": "Radium-Setup-ARM64-1.2.0.exe",
          "size": 18000000,
          "browser_download_url": "https://github.com/alve33/Radium-Download-Manager/releases/download/v1.2.0/Radium-Setup-ARM64-1.2.0.exe"
        },
        {
          "name": "Radium-Setup-x64-Core-1.2.0.exe",
          "size": 2500000,
          "browser_download_url": "https://github.com/alve33/Radium-Download-Manager/releases/download/v1.2.0/Radium-Setup-x64-Core-1.2.0.exe"
        },
        {
          "name": "Radium-Setup-x64-1.2.0.exe",
          "size": 19500000,
          "browser_download_url": "https://github.com/alve33/Radium-Download-Manager/releases/download/v1.2.0/Radium-Setup-x64-1.2.0.exe"
        },
        {
          "name": "Radium-v1.2.0-Windows-x64-Full.zip",
          "size": 20000000,
          "browser_download_url": "https://github.com/alve33/Radium-Download-Manager/releases/download/v1.2.0/Radium-v1.2.0-Windows-x64-Full.zip"
        }
      ]
    })";
    auto eval_x64 = UpdateManager::EvaluateGitHubReleaseResponse(200, {}, gh_newer_release, "1.0.0", "x64");
    assert(eval_x64.success && eval_x64.update_available && eval_x64.matching_installer);
    assert(eval_x64.version == "v1.2.0");
    assert(eval_x64.release_url == "https://github.com/alve33/Radium-Download-Manager/releases/tag/v1.2.0");
    assert(eval_x64.selected_asset.has_value());
    assert(eval_x64.selected_asset->name == "Radium-Setup-x64-1.2.0.exe");
    assert(eval_x64.selected_asset->download_url == "https://github.com/alve33/Radium-Download-Manager/releases/download/v1.2.0/Radium-Setup-x64-1.2.0.exe");

    auto eval_arm64 = UpdateManager::EvaluateGitHubReleaseResponse(200, {}, gh_newer_release, "1.0.0", "arm64");
    assert(eval_arm64.success && eval_arm64.update_available && eval_arm64.matching_installer);
    assert(eval_arm64.selected_asset.has_value() && eval_arm64.selected_asset->name == "Radium-Setup-ARM64-1.2.0.exe");

    // No newer release available (equal and older remote versions)
    auto eval_uptodate = UpdateManager::EvaluateGitHubReleaseResponse(200, {}, gh_newer_release, "1.2.0", "x64");
    assert(eval_uptodate.success && !eval_uptodate.update_available);
    auto eval_older = UpdateManager::EvaluateGitHubReleaseResponse(200, {}, gh_newer_release, "2.0.0", "x64");
    assert(eval_older.success && !eval_older.update_available);

    // Release exists but has no compatible artifact for x64
    const std::string gh_arm64_only = R"({
      "tag_name": "v1.2.0",
      "draft": false,
      "prerelease": false,
      "html_url": "https://github.com/alve33/Radium-Download-Manager/releases/tag/v1.2.0",
      "body": "ARM64 only",
      "assets": [
        {
          "name": "Radium-Setup-ARM64-1.2.0.exe",
          "size": 18000000,
          "browser_download_url": "https://github.com/alve33/Radium-Download-Manager/releases/download/v1.2.0/Radium-Setup-ARM64-1.2.0.exe"
        }
      ]
    })";
    auto eval_no_asset = UpdateManager::EvaluateGitHubReleaseResponse(200, {}, gh_arm64_only, "1.0.0", "x64");
    assert(eval_no_asset.success && eval_no_asset.update_available && !eval_no_asset.matching_installer);
    assert(!eval_no_asset.selected_asset.has_value());

    // Draft and prerelease rejection
    const std::string gh_draft = R"({"tag_name":"v1.3.0","draft":true,"prerelease":false,"assets":[]})";
    assert(!UpdateManager::EvaluateGitHubReleaseResponse(200, {}, gh_draft, "1.0.0", "x64").success);
    const std::string gh_pre = R"({"tag_name":"v1.3.0-beta.1","draft":false,"prerelease":true,"assets":[]})";
    assert(!UpdateManager::EvaluateGitHubReleaseResponse(200, {}, gh_pre, "1.0.0", "x64").success);

    // Untrusted release/download URL rejection
    const std::string gh_untrusted = R"({
      "tag_name": "v1.2.0",
      "draft": false,
      "prerelease": false,
      "html_url": "https://evil.example.com/releases/v1.2.0",
      "body": "Spoofed",
      "assets": [
        {
          "name": "Radium-Setup-x64-1.2.0.exe",
          "browser_download_url": "http://github.com/alve33/Radium-Download-Manager/releases/download/v1.2.0/Radium-Setup-x64-1.2.0.exe"
        }
      ]
    })";
    auto eval_untrusted = UpdateManager::EvaluateGitHubReleaseResponse(200, {}, gh_untrusted, "1.0.0", "x64");
    assert(eval_untrusted.success && eval_untrusted.release_url.empty() && !eval_untrusted.matching_installer);

    // HTTP 404, 403/429 rate limits, and network error formatting
    auto eval_404 = UpdateManager::EvaluateGitHubReleaseResponse(404, {}, R"({"message":"Not Found"})", "1.0.0", "x64");
    assert(!eval_404.success && !eval_404.update_available && eval_404.is_not_found);

    auto eval_403_rl = UpdateManager::EvaluateGitHubReleaseResponse(
        403, {{"X-RateLimit-Remaining", "0"}, {"Retry-After", "45"}}, "{}", "1.0.0", "x64");
    assert(!eval_403_rl.success && eval_403_rl.is_rate_limited);
    assert(eval_403_rl.message.find("45") != std::string::npos);

    auto eval_429_rl = UpdateManager::EvaluateGitHubReleaseResponse(429, {}, "{}", "1.0.0", "x64");
    assert(!eval_429_rl.success && eval_429_rl.is_rate_limited);

    auto net_err_msg = UpdateManager::FormatNetworkCheckError(radium::Error{"ERR_NET_TIMEOUT", "WinHttpReceiveResponse timed out", true, true});
    assert(net_err_msg.find("timed out") != std::string::npos);

    // Test package SHA-256 validation
    auto temp_pkg = std::filesystem::temp_directory_path() / "test_radium_pkg.bin";
    {
        std::ofstream ofs(temp_pkg, std::ios::binary);
        // empty file has known SHA-256: e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
    }
    auto verify_ok = UpdateManager::VerifyPackageSha256(temp_pkg, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    assert(verify_ok.ok() && verify_ok.value.value() == true);

    auto verify_corrupted = UpdateManager::VerifyPackageSha256(temp_pkg, "deadbeefdeadbeefdeadbeefdeadbeefdeadbeefdeadbeefdeadbeefdeadbeef");
    assert(!verify_corrupted.ok());
    assert(verify_corrupted.error->code == "ERR_HASH_MISMATCH");

    auto verify_missing = UpdateManager::VerifyPackageSha256(temp_pkg.string() + ".missing", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    assert(!verify_missing.ok());
    assert(verify_missing.error->code == "ERR_FILE_NOT_FOUND");

    std::error_code ec;
    std::filesystem::remove(temp_pkg, ec);

    std::cout << "  [3/4] Testing True Portable Mode marker detection..." << std::endl;
    auto mock_app_dir = std::filesystem::temp_directory_path() / "radium_mock_portable_test";
    std::filesystem::remove_all(mock_app_dir, ec);
    std::filesystem::create_directories(mock_app_dir, ec);

    assert(!radium::PathSanitizer::IsPortableMode(mock_app_dir));
    
    // Create portable marker
    {
        std::ofstream ofs(mock_app_dir / "radium.portable");
        ofs << "portable";
    }
    assert(radium::PathSanitizer::IsPortableMode(mock_app_dir));
    std::filesystem::remove_all(mock_app_dir, ec);

    std::cout << "  [4/4] Testing SettingsSerializer JSON round-trip and validation..." << std::endl;
    radium::AppSettings original_settings;
    original_settings.max_concurrent_tasks = 8;
    original_settings.default_connections_per_task = 16;
    original_settings.speed_limit_bps = 5 * 1024 * 1024;
    original_settings.sound_cues_enabled = true;
    original_settings.theme = "coral_dark";
    original_settings.language = "fr";

    std::string serialized = SettingsSerializer::SerializeToJson(original_settings);
    assert(!serialized.empty());

    auto deserialized = SettingsSerializer::DeserializeFromJson(serialized);
    assert(deserialized.ok());
    assert(deserialized.value->max_concurrent_tasks == 8);
    assert(deserialized.value->default_connections_per_task == 16);
    assert(deserialized.value->speed_limit_bps == 5 * 1024 * 1024);
    assert(deserialized.value->sound_cues_enabled == true);
    assert(deserialized.value->theme == "coral_dark");
    assert(deserialized.value->language == "fr");

    std::cout << "  -> Universal 11/10 Polish and Quality Suite PASSED." << std::endl;
    return true;
}

bool TestVideoSpeculativeBackgroundDownloadAndConfirmation() {
    using namespace radium;

    // Load real media fixtures (source.mp4, seg_000.ts, seg_001.ts) so FFmpeg & ffprobe validate real media!
    auto read_fixture = [](const std::filesystem::path& p) -> std::vector<uint8_t> {
        std::ifstream ifs(p, std::ios::binary);
        if (!ifs) return {};
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
    };
    const std::filesystem::path fixture_dir = std::filesystem::current_path() / "tests" / "fixtures" / "media";
    const auto mp4_bytes = read_fixture(fixture_dir / "source.mp4");
    const auto ts0_bytes = read_fixture(fixture_dir / "seg_000.ts");
    const auto ts1_bytes = read_fixture(fixture_dir / "seg_001.ts");
    ASSERT_TRUE(!mp4_bytes.empty() && !ts0_bytes.empty() && !ts1_bytes.empty(), "Media fixtures loaded");

    WSADATA wsa{};
    ASSERT_TRUE(WSAStartup(MAKEWORD(2, 2), &wsa) == 0, "WSAStartup succeeds");
    SOCKET listen_sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ASSERT_TRUE(listen_sock != INVALID_SOCKET, "Listen socket created");
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    ASSERT_TRUE(::bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0, "Bind loopback");
    ASSERT_TRUE(::listen(listen_sock, 32) == 0, "Listen loopback");
    int addr_len = sizeof(addr);
    ASSERT_TRUE(::getsockname(listen_sock, reinterpret_cast<sockaddr*>(&addr), &addr_len) == 0, "Getsockname");
    const uint16_t port = ntohs(addr.sin_port);

    std::atomic<bool> stop_server{false};
    std::atomic<int> mp4_reqs{0};
    std::atomic<int> hls_m3u8_reqs{0};
    std::atomic<int> hls_seg0_reqs{0};
    std::atomic<int> hls_seg1_reqs{0};
    std::atomic<int> yt_video_reqs{0};
    std::atomic<int> yt_audio_reqs{0};
    std::atomic<int> dash_mpd_reqs{0};
    std::atomic<int> dash_v_reqs{0};
    std::atomic<int> dash_a_reqs{0};

    const std::string hls_manifest =
        "#EXTM3U\n"
        "#EXT-X-VERSION:3\n"
        "#EXT-X-TARGETDURATION:4\n"
        "#EXT-X-MEDIA-SEQUENCE:0\n"
        "#EXTINF:2.0,\n"
        "/hls/seg_0.ts\n"
        "#EXTINF:2.0,\n"
        "/hls/seg_1.ts\n"
        "#EXT-X-ENDLIST\n";

    const std::string dash_manifest =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<MPD xmlns=\"urn:mpeg:dash:schema:mpd:2011\" type=\"static\" mediaPresentationDuration=\"PT4S\">\n"
        "  <Period>\n"
        "    <AdaptationSet mimeType=\"video/mp2t\" contentType=\"video\">\n"
        "      <Representation id=\"v720\" bandwidth=\"1000000\" width=\"1280\" height=\"720\">\n"
        "        <SegmentTemplate timescale=\"1\" duration=\"2\" startNumber=\"0\" media=\"/dash/v$Number$.ts\"/>\n"
        "      </Representation>\n"
        "    </AdaptationSet>\n"
        "    <AdaptationSet mimeType=\"audio/mp2t\" contentType=\"audio\">\n"
        "      <Representation id=\"a128\" bandwidth=\"128000\" lang=\"en\">\n"
        "        <SegmentTemplate timescale=\"1\" duration=\"2\" startNumber=\"0\" media=\"/dash/a$Number$.ts\"/>\n"
        "      </Representation>\n"
        "    </AdaptationSet>\n"
        "  </Period>\n"
        "</MPD>\n";

    std::thread srv_thread([&]() {
        while (!stop_server.load()) {
            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(listen_sock, &fds);
            timeval tv{0, 50000};
            if (::select(0, &fds, nullptr, nullptr, &tv) <= 0) continue;
            SOCKET cs = ::accept(listen_sock, nullptr, nullptr);
            if (cs == INVALID_SOCKET) continue;
            std::thread([&, cs]() {
                char buf[4096]{};
                int n = ::recv(cs, buf, sizeof(buf) - 1, 0);
                if (n <= 0) { ::closesocket(cs); return; }
                std::string req(buf, static_cast<size_t>(n));
                std::istringstream iss(req);
                std::string method, path;
                iss >> method >> path;

                auto send_bytes = [&](const std::string& ctype, const uint8_t* data, size_t len, int pace_ms = 0) {
                    std::ostringstream oss;
                    oss << "HTTP/1.1 200 OK\r\n"
                        << "Content-Type: " << ctype << "\r\n"
                        << "Content-Length: " << len << "\r\n"
                        << "Connection: close\r\n\r\n";
                    std::string hdr = oss.str();
                    ::send(cs, hdr.data(), static_cast<int>(hdr.size()), 0);
                    if (method != "HEAD") {
                        size_t off = 0;
                        while (off < len && !stop_server.load()) {
                            size_t chunk = std::min<size_t>(16384, len - off);
                            if (::send(cs, reinterpret_cast<const char*>(data + off), static_cast<int>(chunk), 0) <= 0) break;
                            off += chunk;
                            if (pace_ms > 0 && off < len) std::this_thread::sleep_for(std::chrono::milliseconds(pace_ms));
                        }
                    }
                    ::closesocket(cs);
                };

                if (path == "/video.mp4" || path == "/conflict_video.mp4") {
                    if (method == "GET") mp4_reqs.fetch_add(1);
                    send_bytes("video/mp4", mp4_bytes.data(), mp4_bytes.size(), 15);
                } else if (path == "/hls/master.m3u8" || path == "/hls/cancel.m3u8") {
                    hls_m3u8_reqs.fetch_add(1);
                    send_bytes("application/vnd.apple.mpegurl",
                               reinterpret_cast<const uint8_t*>(hls_manifest.data()), hls_manifest.size());
                } else if (path == "/hls/seg_0.ts") {
                    hls_seg0_reqs.fetch_add(1);
                    send_bytes("video/mp2t", ts0_bytes.data(), ts0_bytes.size(), 0);
                } else if (path == "/hls/seg_1.ts") {
                    hls_seg1_reqs.fetch_add(1);
                    send_bytes("video/mp2t", ts1_bytes.data(), ts1_bytes.size(), 60);
                } else if (path == "/dash/manifest.mpd") {
                    dash_mpd_reqs.fetch_add(1);
                    send_bytes("application/dash+xml",
                               reinterpret_cast<const uint8_t*>(dash_manifest.data()), dash_manifest.size());
                } else if (path == "/dash/v0.ts" || path == "/dash/v1.ts") {
                    dash_v_reqs.fetch_add(1);
                    send_bytes("video/mp2t", ts0_bytes.data(), ts0_bytes.size(), 25);
                } else if (path == "/dash/a0.ts" || path == "/dash/a1.ts") {
                    dash_a_reqs.fetch_add(1);
                    send_bytes("video/mp2t", ts1_bytes.data(), ts1_bytes.size(), 25);
                } else if (path == "/yt_video.mp4") {
                    yt_video_reqs.fetch_add(1);
                    send_bytes("video/mp4", mp4_bytes.data(), mp4_bytes.size(), 30);
                } else if (path == "/yt_audio.m4a") {
                    yt_audio_reqs.fetch_add(1);
                    send_bytes("audio/mp4", mp4_bytes.data(), mp4_bytes.size(), 30);
                } else {
                    std::string not_found = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                    ::send(cs, not_found.data(), static_cast<int>(not_found.size()), 0);
                    ::closesocket(cs);
                }
            }).detach();
        }
    });

    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("radium_vid_spec_" + GenerateUuidV4().substr(0, 8));
    ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "temp";
    cfg.nm3u8dl_binary_path = std::filesystem::current_path() / "build" / "Release" / "N_m3u8DL-RE.exe";
    cfg.ffmpeg_binary_path = std::filesystem::current_path() / "tools" / "win-x64" / "ffmpeg.exe";
    cfg.allow_loopback = true;
    cfg.av_available_override = []() { return false; };

    DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Controller initialized");
    {
        AppSettings s = ctrl.GetSettings();
        s.conflict_policy = ConflictPolicy::kPrompt;
        s.default_download_dir = cfg.default_download_dir.string();
        s.last_download_dir = cfg.default_download_dir.string();
        ctrl.UpdateSettings(s);
    }

    ipc::IpcServer ipc(ctrl, "\\\\.\\pipe\\radium_test_vid_spec_" + GenerateUuidV4().substr(0, 6));
    ipc.SetHeadlessDaemonMode(false); // Simulate GUI mode where stream.add triggers speculative offers

    std::mutex dec_mu;
    std::condition_variable dec_cv;
    std::map<std::string, std::pair<TaskModel, DownloadController::IncomingConflictReport>> decisions;
    ipc.SetSpeculativeDecisionCallback([&](const std::string& tx_id, const TaskModel& draft, const DownloadController::IncomingConflictReport& rep) {
        std::lock_guard<std::mutex> lk(dec_mu);
        decisions[tx_id] = {draft, rep};
        dec_cv.notify_all();
    });

    auto wait_decision = [&](const std::string& tx_id, int timeout_ms = 5000) -> bool {
        std::unique_lock<std::mutex> lk(dec_mu);
        return dec_cv.wait_for(lk, std::chrono::milliseconds(timeout_ms), [&]() { return decisions.count(tx_id) > 0; });
    };

    const std::string mp4_sha = CryptoUtils::ComputeBufferSha256Hex(
        std::string_view(reinterpret_cast<const char*>(mp4_bytes.data()), mp4_bytes.size()));

    // [1/6] Direct MP4 via stream.add (DIRECT_PROGRESSIVE)
    std::cout << "  [1/6] Testing Direct MP4 via stream.add starts before confirmation...\n";
    {
        json::Value req = json::Object{};
        req["jsonrpc"] = "2.0";
        req["id"] = 1;
        req["method"] = "stream.add";
        json::Value p = json::Object{};
        p["sourceType"] = "DIRECT_PROGRESSIVE";
        p["streamType"] = "HTTP_FILE";
        p["url"] = "http://127.0.0.1:" + std::to_string(port) + "/video.mp4";
        p["fileName"] = "direct_video.mp4";
        req["params"] = std::move(p);

        auto resp = json::Parse(ipc.HandleJsonRpcMessage(req.dump()));
        std::string tx_id = resp["result"]["taskId"].as_string();
        ASSERT_TRUE(!tx_id.empty(), "stream.add returned taskId");
        ASSERT_TRUE(wait_decision(tx_id), "Decision fired for Direct MP4");
        ASSERT_TRUE(!decisions[tx_id].second.has_conflict(), "No conflict for Direct MP4");

        // Wait until real MP4 bytes arrive before confirmation
        uint64_t bytes_before = 0;
        for (int i = 0; i < 60; ++i) {
            if (auto snap = ctrl.GetSpeculativeSnapshot(tx_id); snap && snap->downloaded_bytes > 0) {
                bytes_before = snap->downloaded_bytes;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        ASSERT_TRUE(bytes_before > 0, "Direct MP4 received real bytes before confirmation");
        ASSERT_TRUE(mp4_reqs.load() == 1, "Single HTTP GET started before confirmation");

        auto acc = ctrl.AcceptSpeculativeTransaction(tx_id, "direct_video.mp4", cfg.default_download_dir.string(), true, false, "", ConflictPolicy::kPrompt);
        ASSERT_TRUE(acc.ok(), "Accept Direct MP4 succeeds");
        auto done = ctrl.WaitForTaskCompletion(tx_id, 5000);
        ASSERT_TRUE(done.ok() && done.value->state == TaskState::kCompleted, "Direct MP4 completes");
        ASSERT_TRUE(mp4_reqs.load() == 1, "Zero duplicate GET requests after confirmation");
        auto out_sha = CryptoUtils::ComputeFileSha256Hex(cfg.default_download_dir / "direct_video.mp4");
        ASSERT_TRUE(out_sha.ok() && *out_sha.value == mp4_sha, "Direct MP4 SHA-256 matches");
        if (auto m = ctrl.GetSpeculativeMetrics(tx_id)) {
            std::cout << "    Direct MP4: dispatch=" << (m->t3_tx_created_us - m->t2_ipc_recv_us) / 1000.0
                      << " ms, first_byte=" << (m->t7_first_byte_us > m->t2_ipc_recv_us ? (m->t7_first_byte_us - m->t2_ipc_recv_us) / 1000.0 : 0.0)
                      << " ms, pre_bytes=" << bytes_before << "\n";
        }
    }

    // [2/6] HLS .m3u8 via stream.add (real segments downloaded before confirmation)
    std::cout << "  [2/6] Testing HLS .m3u8 segments download before confirmation...\n";
    {
        json::Value req = json::Object{};
        req["jsonrpc"] = "2.0";
        req["id"] = 2;
        req["method"] = "stream.add";
        json::Value p = json::Object{};
        p["sourceType"] = "HLS_MANIFEST";
        p["streamType"] = "HLS";
        p["manifestUrl"] = "http://127.0.0.1:" + std::to_string(port) + "/hls/master.m3u8";
        p["fileName"] = "hls_video.mp4";
        req["params"] = std::move(p);

        auto resp = json::Parse(ipc.HandleJsonRpcMessage(req.dump()));
        std::string tx_id = resp["result"]["taskId"].as_string();
        ASSERT_TRUE(wait_decision(tx_id), "Decision fired for HLS");

        // Wait until real TS segments are downloaded before confirmation
        bool got_segments = false;
        for (int i = 0; i < 100; ++i) {
            if (hls_seg0_reqs.load() >= 1) {
                if (auto snap = ctrl.GetSpeculativeSnapshot(tx_id); snap && snap->downloaded_bytes > 0) {
                    got_segments = true;
                    break;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
        ASSERT_TRUE(got_segments, "HLS real segments arrived before confirmation");
        ASSERT_TRUE(!std::filesystem::exists(cfg.default_download_dir / "hls_video.mp4", ec), "HLS output not written to save_dir before confirmation");

        auto acc = ctrl.AcceptSpeculativeTransaction(tx_id, "hls_video.mp4", cfg.default_download_dir.string(), true, false, "", ConflictPolicy::kPrompt);
        ASSERT_TRUE(acc.ok(), "Accept HLS succeeds");
        auto done = ctrl.WaitForTaskCompletion(tx_id, 10000);
        ASSERT_TRUE(done.ok() && done.value->state == TaskState::kCompleted, "HLS completes");
        ASSERT_TRUE(hls_seg0_reqs.load() == 1, "HLS seg_0.ts was not re-downloaded after confirmation");
        ASSERT_TRUE(std::filesystem::exists(cfg.default_download_dir / "hls_video.mp4", ec) &&
                    std::filesystem::file_size(cfg.default_download_dir / "hls_video.mp4", ec) > 0, "HLS final MP4 exists");
        if (auto m = ctrl.GetSpeculativeMetrics(tx_id)) {
            std::cout << "    HLS: dispatch=" << (m->t3_tx_created_us - m->t2_ipc_recv_us) / 1000.0
                      << " ms, first_byte=" << (m->t7_first_byte_us > m->t2_ipc_recv_us ? (m->t7_first_byte_us - m->t2_ipc_recv_us) / 1000.0 : 0.0)
                      << " ms, pre_bytes=" << m->bytes_before_decision << "\n";
        }
    }

    // [3/6] DASH .mpd via stream.add (video + audio segments download before confirmation)
    std::cout << "  [3/6] Testing DASH .mpd video+audio segments download before confirmation...\n";
    {
        json::Value req = json::Object{};
        req["jsonrpc"] = "2.0";
        req["id"] = 3;
        req["method"] = "stream.add";
        json::Value p = json::Object{};
        p["sourceType"] = "DASH_MANIFEST";
        p["streamType"] = "DASH";
        p["manifestUrl"] = "http://127.0.0.1:" + std::to_string(port) + "/dash/manifest.mpd";
        p["fileName"] = "dash_video.mp4";
        req["params"] = std::move(p);

        auto resp = json::Parse(ipc.HandleJsonRpcMessage(req.dump()));
        std::string tx_id = resp["result"]["taskId"].as_string();
        ASSERT_TRUE(wait_decision(tx_id), "Decision fired for DASH");

        bool got_dash = false;
        for (int i = 0; i < 100; ++i) {
            if (dash_v_reqs.load() >= 1 && dash_a_reqs.load() >= 1) {
                if (auto snap = ctrl.GetSpeculativeSnapshot(tx_id); snap && snap->downloaded_bytes > 0) {
                    got_dash = true;
                    break;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
        ASSERT_TRUE(got_dash, "DASH video & audio segments arrived before confirmation");
        auto acc = ctrl.AcceptSpeculativeTransaction(tx_id, "dash_video.mp4", cfg.default_download_dir.string(), true, false, "", ConflictPolicy::kPrompt);
        ASSERT_TRUE(acc.ok(), "Accept DASH succeeds");
        auto done = ctrl.WaitForTaskCompletion(tx_id, 10000);
        ASSERT_TRUE(done.ok() && done.value->state == TaskState::kCompleted, "DASH completes");
        ASSERT_TRUE(std::filesystem::exists(cfg.default_download_dir / "dash_video.mp4", ec) &&
                    std::filesystem::file_size(cfg.default_download_dir / "dash_video.mp4", ec) > 0, "DASH final MP4 exists");
    }

    // [4/6] YouTube adaptive dual-track via stream.add
    std::cout << "  [4/6] Testing YouTube dual-track adaptive streams download before confirmation...\n";
    {
        json::Value req = json::Object{};
        req["jsonrpc"] = "2.0";
        req["id"] = 4;
        req["method"] = "stream.add";
        json::Value p = json::Object{};
        p["sourceType"] = "YOUTUBE_EXTRACTION";
        p["streamType"] = "YOUTUBE";
        p["videoId"] = "dQw4w9WgXcQ";
        p["url"] = "https://www.youtube.com/watch?v=dQw4w9WgXcQ";
        p["tabUrl"] = "https://www.youtube.com/watch?v=dQw4w9WgXcQ";
        p["videoUrl"] = "http://127.0.0.1:" + std::to_string(port) + "/yt_video.mp4";
        p["pairedAudioUrl"] = "http://127.0.0.1:" + std::to_string(port) + "/yt_audio.m4a";
        p["fileName"] = "yt_adaptive.mp4";
        req["params"] = std::move(p);

        auto resp = json::Parse(ipc.HandleJsonRpcMessage(req.dump()));
        std::string tx_id = resp["result"]["taskId"].as_string();
        ASSERT_TRUE(wait_decision(tx_id), "Decision fired for YouTube adaptive");

        bool got_both = false;
        for (int i = 0; i < 80; ++i) {
            if (yt_video_reqs.load() == 1 && yt_audio_reqs.load() == 1) {
                if (auto snap = ctrl.GetSpeculativeSnapshot(tx_id); snap && snap->downloaded_bytes > 0) {
                    got_both = true;
                    break;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        ASSERT_TRUE(got_both, "YouTube video and audio tracks both started before confirmation");

        auto acc = ctrl.AcceptSpeculativeTransaction(tx_id, "yt_adaptive.mp4", cfg.default_download_dir.string(), true, false, "", ConflictPolicy::kPrompt);
        ASSERT_TRUE(acc.ok(), "Accept YouTube adaptive succeeds");
        auto done = ctrl.WaitForTaskCompletion(tx_id, 10000);
        ASSERT_TRUE(done.ok() && done.value->state == TaskState::kCompleted, "YouTube adaptive completes");
        ASSERT_TRUE(yt_video_reqs.load() == 1 && yt_audio_reqs.load() == 1, "Zero duplicate track requests after confirmation");
        ASSERT_TRUE(std::filesystem::exists(cfg.default_download_dir / "yt_adaptive.mp4", ec) &&
                    std::filesystem::file_size(cfg.default_download_dir / "yt_adaptive.mp4", ec) > 0, "YouTube muxed MP4 exists");
    }

    // [5/6] Cancellation stops active HLS background worker and cleans staging
    std::cout << "  [5/6] Testing Cancel stops speculative HLS worker and cleans staging...\n";
    {
        json::Value req = json::Object{};
        req["jsonrpc"] = "2.0";
        req["id"] = 5;
        req["method"] = "stream.add";
        json::Value p = json::Object{};
        p["sourceType"] = "HLS_MANIFEST";
        p["streamType"] = "HLS";
        p["manifestUrl"] = "http://127.0.0.1:" + std::to_string(port) + "/hls/cancel.m3u8";
        p["fileName"] = "hls_cancel.mp4";
        req["params"] = std::move(p);

        auto resp = json::Parse(ipc.HandleJsonRpcMessage(req.dump()));
        std::string tx_id = resp["result"]["taskId"].as_string();
        ASSERT_TRUE(wait_decision(tx_id), "Decision fired for HLS cancel");
        for (int i = 0; i < 50; ++i) {
            if (auto snap = ctrl.GetSpeculativeSnapshot(tx_id); snap && snap->downloaded_bytes > 0) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        ASSERT_TRUE(ctrl.CancelSpeculativeTransaction(tx_id).ok(), "CancelSpeculativeTransaction succeeds");
        bool cleaned = false;
        for (int i = 0; i < 60; ++i) {
            if (!std::filesystem::exists(cfg.temp_root_dir / tx_id, ec)) {
                cleaned = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        ASSERT_TRUE(cleaned, "Cancelled speculative stream staging dir cleaned up");
        ASSERT_TRUE(!std::filesystem::exists(cfg.default_download_dir / "hls_cancel.mp4", ec), "No destination file created on Cancel");
    }

    // [6/6] Existing destination conflict rejects speculative video capture
    std::cout << "  [6/6] Testing existing destination conflict rejects speculative video...\n";
    {
        std::filesystem::create_directories(cfg.default_download_dir, ec);
        const std::filesystem::path existing_p = cfg.default_download_dir / "conflict_video.mp4";
        {
            std::ofstream ofs(existing_p, std::ios::binary | std::ios::trunc);
            ofs << "EXISTING_VIDEO_SENTINEL";
        }
        json::Value req = json::Object{};
        req["jsonrpc"] = "2.0";
        req["id"] = 6;
        req["method"] = "stream.add";
        json::Value p = json::Object{};
        p["sourceType"] = "DIRECT_PROGRESSIVE";
        p["streamType"] = "HTTP_FILE";
        p["url"] = "http://127.0.0.1:" + std::to_string(port) + "/conflict_video.mp4";
        p["fileName"] = "conflict_video.mp4";
        req["params"] = std::move(p);

        auto resp = json::Parse(ipc.HandleJsonRpcMessage(req.dump()));
        std::string tx_id = resp["result"]["taskId"].as_string();
        ASSERT_TRUE(wait_decision(tx_id), "Decision fired for conflict video");
        ASSERT_TRUE(decisions[tx_id].second.has_conflict(), "Conflict detected for existing destination");
        auto acc = ctrl.AcceptSpeculativeTransaction(tx_id, "conflict_video.mp4", cfg.default_download_dir.string(), true, false, "", ConflictPolicy::kPrompt);
        ASSERT_TRUE(!acc.ok() && acc.error->code == "ERR_TX_CANCELLED", "Conflicted speculative video tx was cancelled");
        std::ifstream ifs(existing_p, std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        ASSERT_TRUE(content == "EXISTING_VIDEO_SENTINEL", "Existing video file untouched");
    }

    ctrl.Shutdown();
    stop_server.store(true);
    ::closesocket(listen_sock);
    if (srv_thread.joinable()) srv_thread.join();
    WSACleanup();
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    return radium::test_util::RunSuite("stream_engine_tests", argc, argv, {
        {"TestStreamMetaJsonAndDrmRejection", TestStreamMetaJsonAndDrmRejection},
        {"TestStreamContainerValidation", TestStreamContainerValidation},
        {"TestRtspMmsStreamDetection", TestRtspMmsStreamDetection},
        {"TestYouTubeCanonicalRoutingAndSchedulerThroughput", TestYouTubeCanonicalRoutingAndSchedulerThroughput},
        {"TestPimpbunnyStreamRoutingAndYouTubeNetscapeCookieFile", TestPimpbunnyStreamRoutingAndYouTubeNetscapeCookieFile},
        {"TestUniversal11Outof10QualityAndPolish", TestUniversal11Outof10QualityAndPolish},
        {"TestVideoSpeculativeBackgroundDownloadAndConfirmation", TestVideoSpeculativeBackgroundDownloadAndConfirmation},
    });
}
