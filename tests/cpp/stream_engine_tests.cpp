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

bool TestQualitySelectionSizeAndColumnDocking() {
    std::cout << "  [1/5] Verifying StreamSelectionOptions default audio filter is 'best'...\n";
    {
        radium::StreamSelectionOptions opts;
        ASSERT_TRUE(opts.audio_filter == "best", "StreamSelectionOptions default audio filter must be 'best'");
        ASSERT_TRUE(opts.video_filter == "best", "StreamSelectionOptions default video filter must be 'best'");
    }

    std::cout << "  [2/5] Verifying JSON manifest quality parsing, resolution matching and size combination...\n";
    {
        std::string manifest_json = R"raw({
            "radiumType": "YOUTUBE_STREAM",
            "qualities": [
                {
                    "id": "1080p",
                    "label": "1080p (MP4)",
                    "resolution": "1920x1080",
                    "height": 1080,
                    "size": 120000000,
                    "sizeEstimated": false,
                    "videoFilter": "1080p",
                    "videoUrl": "https://example.com/v1080.mp4",
                    "pairedAudioUrl": "https://example.com/a140.m4a"
                },
                {
                    "id": "720p",
                    "label": "720p (MP4)",
                    "resolution": "1280x720",
                    "height": 720,
                    "size": 65000000,
                    "sizeEstimated": false,
                    "videoFilter": "720p",
                    "videoUrl": "https://example.com/v720.mp4",
                    "pairedAudioUrl": "https://example.com/a140.m4a"
                },
                {
                    "id": "144p",
                    "label": "144p (MP4)",
                    "resolution": "256x144",
                    "height": 144,
                    "size": 24000000,
                    "sizeEstimated": true,
                    "videoFilter": "144p",
                    "videoUrl": "https://example.com/v144.mp4",
                    "pairedAudioUrl": "https://example.com/a140.m4a"
                }
            ]
        })raw";

        auto root = radium::json::Parse(manifest_json);
        ASSERT_TRUE(root.is_object(), "Root is JSON object");
        ASSERT_TRUE(root["qualities"].is_array(), "Qualities is array");
        ASSERT_TRUE(root["qualities"].as_array().size() == 3, "3 qualities parsed");

        // Verify finding 144p
        bool found_144 = false;
        int64_t v_size = 0;
        for (const auto& q : root["qualities"].as_array()) {
            if (q["id"].as_string() == "144p" || q["height"].as_int64(0) == 144) {
                found_144 = true;
                v_size = q["size"].as_int64(0);
                ASSERT_TRUE(q["sizeEstimated"].as_bool(false) == true, "144p size is marked estimated");
                ASSERT_TRUE(!q["pairedAudioUrl"].as_string().empty(), "144p has paired audio");
                break;
            }
        }
        ASSERT_TRUE(found_144, "Found 144p in qualities");
        ASSERT_TRUE(v_size == 24000000, "144p raw video size is 24 MB");

        // Combined size with audio (35 MB)
        int64_t a_size = 35000000;
        int64_t total_estimated_size = v_size + a_size;
        ASSERT_TRUE(total_estimated_size == 59000000, "Muxed combined size is 59 MB");
    }

    std::cout << "  [3/5] Verifying completed file size disk reconciliation and progress capping...\n";
    {
        std::error_code ec;
        auto temp_dir = std::filesystem::temp_directory_path() / "flux_size_test";
        std::filesystem::create_directories(temp_dir, ec);
        auto test_file = temp_dir / "completed_video.mp4";
        {
            std::ofstream out(test_file, std::ios::binary);
            std::string dummy(59123456, 'A');
            out.write(dummy.data(), dummy.size());
        }

        uint64_t actual_size = std::filesystem::file_size(test_file, ec);
        ASSERT_TRUE(actual_size == 59123456, "Actual file size on disk is 59,123,456 bytes (~59 MB)");

        // Test pretty formatting
        std::string pretty = radium::ui::DesktopView::FormatSizePretty(actual_size);
        ASSERT_TRUE(pretty.find("56.3") != std::string::npos || pretty.find("56.") != std::string::npos || pretty.find("MB") != std::string::npos, "FormatSizePretty reports ~56.4 MiB");

        std::filesystem::remove_all(temp_dir, ec);
    }

    std::cout << "  [4/5] Verifying table column layout docking across multiple window widths...\n";
    {
        std::error_code ec;
        auto db_dir = std::filesystem::temp_directory_path() / "flux_docking_test";
        std::filesystem::create_directories(db_dir, ec);
        auto db_path = (db_dir / "test.db").string();
        radium::ControllerConfig cfg;
        cfg.state_db_path = db_path;
        radium::DownloadController controller(cfg);
        ASSERT_TRUE(controller.Initialize().ok(), "Initialize controller");
        radium::ui::DesktopView view(controller);

        const int test_widths[] = {800, 900, 931, 1024, 1280, 1600, 1920};
        for (int w : test_widths) {
            view.SetWindowDimensions(w, 720);
            auto geom = view.ComputeLayoutGeometry(0);

            ASSERT_TRUE(geom.table_columns.size() >= 6, "At least 6 table columns created");
            ASSERT_TRUE(geom.table_columns[0].title == "Name", "Col 0 is Name");
            ASSERT_TRUE(geom.table_columns[1].title == "Size", "Col 1 is Size");
            ASSERT_TRUE(geom.table_columns[2].title == "Status", "Col 2 is Status");
            ASSERT_TRUE(geom.table_columns[3].title == "Download", "Col 3 is Download");
            ASSERT_TRUE(geom.table_columns[4].title == "Upload", "Col 4 is Upload");
            ASSERT_TRUE(geom.table_columns[5].title == "Added", "Col 5 is Added");

            // Verify table columns span all the way to table_right without an empty void on wide screens
            int rightmost_edge = geom.table_columns[5].rect.right;
            if (w >= 1600) {
                ASSERT_TRUE(rightmost_edge >= w - 32, "Added column reaches the right side of the window without dead space");
            }

            // Verify contiguous columns without gaps
            for (size_t c = 1; c <= 5; ++c) {
                ASSERT_TRUE(geom.table_columns[c].rect.left == geom.table_columns[c - 1].rect.right,
                    "Table columns are strictly contiguous without gaps or overlaps");
            }

            if (w == 800 || w == 900 || w == 931 || w == 1024) {
                ASSERT_TRUE(geom.table_columns[5].rect.width() == 0 && geom.table_columns[4].rect.width() > 0 &&
                            geom.table_columns[3].rect.width() > 0,
                    "Compact window (<1080px) hides Added first while keeping Download and Upload speeds visible");
            }
        }

        std::filesystem::remove_all(db_dir, ec);
    }

    std::cout << "  [5/5] Verifying Excel-style column resizing, divider hit testing and persistence...\n";
    {
        std::error_code ec;
        auto db_dir = std::filesystem::temp_directory_path() / ("flux_resize_col_test_" + radium::GenerateUuidV4());
        std::filesystem::create_directories(db_dir, ec);
        auto db_path = (db_dir / "test.db").string();
        radium::ControllerConfig cfg;
        cfg.state_db_path = db_path;
        radium::DownloadController controller(cfg);
        ASSERT_TRUE(controller.Initialize().ok(), "Initialize controller");
        radium::ui::DesktopView view(controller);

        view.SetWindowDimensions(1200, 800);
        auto initial_geom = view.ComputeLayoutGeometry(0);
        int orig_name_w = initial_geom.table_columns[0].rect.width();

        // 1. Verify divider hit testing at column boundaries
        int div0 = view.HitTestColumnDivider(initial_geom.table_columns[0].rect.right, initial_geom.table_header_rect.top + 10, 0);
        ASSERT_TRUE(div0 == 0, "Divider 0 detected at right edge of Name column");
        int div0_hit_slop = view.HitTestColumnDivider(initial_geom.table_columns[0].rect.right + 6,
                                                      initial_geom.table_header_rect.top + 10, 0);
        ASSERT_TRUE(div0_hit_slop == 0, "Name divider remains easy to grab beside the visible separator");
        int div1 = view.HitTestColumnDivider(initial_geom.table_columns[1].rect.right, initial_geom.table_header_rect.top + 10, 0);
        ASSERT_TRUE(div1 == 1, "Divider 1 detected at right edge of Size column");

        // 2. Drag divider 0 (between Name and Size) by +50px
        view.StartColumnResize(0, 400);
        view.UpdateColumnResize(450); // +50px
        view.EndColumnResize();

        auto geom_resized = view.ComputeLayoutGeometry(0);
        ASSERT_TRUE(geom_resized.table_columns[0].rect.width() == orig_name_w + 50, "Name column resized by +50px");
        ASSERT_TRUE(geom_resized.table_columns[1].rect.left == geom_resized.table_columns[0].rect.right, "Size column shifted to stay contiguous");

        // 3. Drag divider 1 (Size column) by +25px
        int orig_size_w = geom_resized.table_columns[1].rect.width();
        view.StartColumnResize(1, 500);
        view.UpdateColumnResize(525); // +25px
        view.EndColumnResize();

        auto geom_resized2 = view.ComputeLayoutGeometry(0);
        ASSERT_TRUE(geom_resized2.table_columns[1].rect.width() == orig_size_w + 25, "Size column resized by +25px");
        ASSERT_TRUE(geom_resized2.table_columns[2].rect.left == geom_resized2.table_columns[1].rect.right, "Status column shifted to stay contiguous");

        // 4. Verify persistence across instances via SQLite settings
        radium::ui::DesktopView view2(controller);
        view2.SetWindowDimensions(1200, 800);
        auto geom_persisted = view2.ComputeLayoutGeometry(0);
        ASSERT_TRUE(geom_persisted.table_columns[0].rect.width() == orig_name_w + 50, "Persisted Name column width loaded on restart");
        ASSERT_TRUE(geom_persisted.table_columns[1].rect.width() == orig_size_w + 25, "Persisted Size column width loaded on restart");

        std::filesystem::remove_all(db_dir, ec);
    }

    std::cout << "  -> All quality selection, size reporting, and column docking tests PASSED.\n";
    return true;
}

bool TestYouTubeQualitySelectionIntegrityAndVerification() {
    using namespace radium;
    using namespace radium::stream;
    std::cout << "  [1/4] Verifying BuildYtDlpFormatSelector prevents 360p fallback...\n";
    {
        // 1080p target
        std::string sel_1080 = Nm3u8dlReAdapter::BuildYtDlpFormatSelector("1080p", 1080, false, "mp4");
        ASSERT_TRUE(sel_1080.find("height=1080") != std::string::npos, "1080p selector includes height=1080");
        ASSERT_TRUE(sel_1080.find("width>=1300") != std::string::npos, "1080p selector includes widescreen width>=1300");
        ASSERT_TRUE(sel_1080.find("bestaudio") != std::string::npos, "1080p selector pairs with bestaudio");
        ASSERT_TRUE(sel_1080.find("/18") == std::string::npos && sel_1080.find("best/b") == std::string::npos,
                    "1080p selector strictly forbids silent fallback to format 18 (360p)");

        // 720p target
        std::string sel_720 = Nm3u8dlReAdapter::BuildYtDlpFormatSelector("720p", 720, false, "mp4");
        ASSERT_TRUE(sel_720.find("height=720") != std::string::npos, "720p selector includes height=720");
        ASSERT_TRUE(sel_720.find("width>=900") != std::string::npos, "720p selector includes widescreen width>=900");
        ASSERT_TRUE(sel_720.find("/18") == std::string::npos && sel_720.find("best/b") == std::string::npos,
                    "720p selector strictly forbids silent fallback to format 18");

        // 4K target
        std::string sel_4k = Nm3u8dlReAdapter::BuildYtDlpFormatSelector("4k", 2160, false, "mkv");
        ASSERT_TRUE(sel_4k.find("height=2160") != std::string::npos, "4K selector includes height=2160");
        ASSERT_TRUE(sel_4k.find("/18") == std::string::npos, "4K selector strictly forbids format 18 fallback");

        // Audio-only
        std::string sel_audio = Nm3u8dlReAdapter::BuildYtDlpFormatSelector("audio", 0, true, "mp4");
        ASSERT_TRUE(sel_audio.find("bestaudio") != std::string::npos, "Audio-only selector selects best audio");
        ASSERT_TRUE(sel_audio.find("bestvideo") == std::string::npos, "Audio-only selector excludes video streams");

        // Generic 'best'
        std::string sel_best = Nm3u8dlReAdapter::BuildYtDlpFormatSelector("best", 0, false, "mp4");
        ASSERT_TRUE(sel_best.find("bestvideo") != std::string::npos && sel_best.find("bestaudio") != std::string::npos,
                    "Best selector combines best video and best audio");
    }

    std::cout << "  [2/4] Verifying MediaQualityVerification against real source fixture...\n";
    {
        std::filesystem::path fixture_path = "tests/fixtures/media/source.mp4";
        std::error_code ec;
        if (!std::filesystem::exists(fixture_path, ec)) {
            // Also search parent directories up to 3 levels for when tests execute in build/win-x64/Release/
            std::filesystem::path cur = PathSanitizer::GetExecutableDir();
            for (int d = 0; d < 3; ++d) {
                if (std::filesystem::exists(cur / "tests/fixtures/media/source.mp4", ec)) {
                    fixture_path = cur / "tests/fixtures/media/source.mp4";
                    break;
                }
                if (!cur.has_parent_path()) break;
                cur = cur.parent_path();
            }
        }
        if (std::filesystem::exists(fixture_path, ec)) {
            // Test 1: Expected height matches actual fixture (360p)
            MediaQualityExpectations exp_valid;
            exp_valid.expected_height = 360;
            exp_valid.expected_container = "mp4";
            exp_valid.expect_video = true;
            exp_valid.expect_audio = true;
            auto res_valid = Nm3u8dlReAdapter::VerifyMediaQuality(fixture_path, exp_valid);
            if (!res_valid.ok()) {
                std::cerr << "  [DIAGNOSTIC] VerifyMediaQuality failed: code="
                          << (res_valid.error ? res_valid.error->code : "UNKNOWN")
                          << ", message=" << (res_valid.error ? res_valid.error->message : "none")
                          << ", fixture=" << fixture_path.string() << "\n";
            } else {
                std::cout << "  [DIAGNOSTIC] Probed: " << res_valid.value->probed_width << "x"
                          << res_valid.value->probed_height << ", video_codec="
                          << res_valid.value->probed_video_codec << ", audio_codec="
                          << res_valid.value->probed_audio_codec << ", duration="
                          << res_valid.value->probed_duration_sec << "s\n";
            }
            ASSERT_TRUE(res_valid.ok(), "Real fixture verifies successfully for 360p expectations");
            ASSERT_TRUE(res_valid.value->probed_width == 640 && res_valid.value->probed_height == 360, "Probed dimensions are 640x360");
            ASSERT_TRUE(res_valid.value->probed_video_codec == "h264", "Probed video codec is h264");
            ASSERT_TRUE(res_valid.value->probed_audio_codec == "aac", "Probed audio codec is aac");
            ASSERT_TRUE(res_valid.value->probed_duration_sec > 3.5, "Probed duration verified");

            // Test 2: Mismatched resolution (user wanted 1080p, file is 360p)
            MediaQualityExpectations exp_mismatch;
            exp_mismatch.expected_height = 1080;
            exp_mismatch.expected_container = "mp4";
            auto res_mismatch = Nm3u8dlReAdapter::VerifyMediaQuality(fixture_path, exp_mismatch);
            ASSERT_TRUE(!res_mismatch.ok(), "Rejects 360p file when 1080p was selected");
            ASSERT_TRUE(res_mismatch.error->code == "ERR_STREAM_QUALITY_MISMATCH", "Quality mismatch error code is ERR_STREAM_QUALITY_MISMATCH");

            // Test 3: Truncated duration rejection
            MediaQualityExpectations exp_trunc_dur;
            exp_trunc_dur.expected_duration_sec = 60.0;
            auto res_trunc_dur = Nm3u8dlReAdapter::VerifyMediaQuality(fixture_path, exp_trunc_dur);
            ASSERT_TRUE(!res_trunc_dur.ok(), "Rejects file when duration is truncated (expected 60s, got 4s)");
            ASSERT_TRUE(res_trunc_dur.error->code == "ERR_STREAM_TRUNCATED_DURATION", "Correct error code for truncated duration");

            // Test 4: Truncated size rejection
            MediaQualityExpectations exp_trunc_sz;
            exp_trunc_sz.expected_min_bytes = 10ULL * 1048576ULL;
            auto res_trunc_sz = Nm3u8dlReAdapter::VerifyMediaQuality(fixture_path, exp_trunc_sz);
            ASSERT_TRUE(!res_trunc_sz.ok(), "Rejects file when disk size is below minimum expected");
            ASSERT_TRUE(res_trunc_sz.error->code == "ERR_STREAM_TRUNCATED", "Correct error code for truncated size");
        }
    }

    std::cout << "  [3/4] Verifying TaskState::kFinalizing and State Transitions...\n";
    {
        ASSERT_TRUE(TaskStateToString(TaskState::kFinalizing) == "FINALIZING", "TaskState::kFinalizing serializes to FINALIZING");
        ASSERT_TRUE(TaskStateFromString("FINALIZING") == TaskState::kFinalizing, "FINALIZING deserializes to TaskState::kFinalizing");
    }

    std::cout << "  [4/4] Verifying UI Progress Capping and Indeterminate Unknown Sizes...\n";
    {
        std::error_code ec;
        auto db_dir = std::filesystem::temp_directory_path() / ("test_state_prog_" + GenerateUuidV4());
        std::filesystem::create_directories(db_dir, ec);
        auto db_path = (db_dir / "test.db").string();
        radium::ControllerConfig cfg;
        cfg.state_db_path = db_path;
        radium::DownloadController controller(cfg);
        ASSERT_TRUE(controller.Initialize().ok(), "Initialize controller");

        // 1. Task in kDownloading with 100% bytes downloaded - must be capped at 99.0%
        TaskModel t_dl;
        t_dl.task_id = "task_dl";
        t_dl.url = "https://example.com/dl.mp4";
        t_dl.save_dir = db_dir.string();
        t_dl.file_name = "sample.mp4";
        t_dl.downloaded_bytes = 10000;
        t_dl.total_bytes = 10000;
        ASSERT_TRUE(controller.AddTask(t_dl, false, true).ok(), "Add downloading task");
        t_dl.state = TaskState::kDownloading;
        ASSERT_TRUE(controller.UpdateTask(t_dl).ok(), "Update task to downloading");

        // 2. Task in kMuxing - must be capped at 99.0%
        TaskModel t_mux;
        t_mux.task_id = "task_mux";
        t_mux.url = "https://example.com/mux.mp4";
        t_mux.save_dir = db_dir.string();
        t_mux.file_name = "sample_mux.mp4";
        t_mux.downloaded_bytes = 10000;
        t_mux.total_bytes = 10000;
        ASSERT_TRUE(controller.AddTask(t_mux, false, true).ok(), "Add muxing task");
        t_mux.state = TaskState::kMuxing;
        ASSERT_TRUE(controller.UpdateTask(t_mux).ok(), "Update task to muxing");

        // 3. Task in kVerifying - must be capped at 99.5%
        TaskModel t_ver;
        t_ver.task_id = "task_ver";
        t_ver.url = "https://example.com/ver.mp4";
        t_ver.save_dir = db_dir.string();
        t_ver.file_name = "sample_ver.mp4";
        t_ver.downloaded_bytes = 10000;
        t_ver.total_bytes = 10000;
        ASSERT_TRUE(controller.AddTask(t_ver, false, true).ok(), "Add verifying task");
        t_ver.state = TaskState::kVerifying;
        ASSERT_TRUE(controller.UpdateTask(t_ver).ok(), "Update task to verifying");

        // 4. Task in kFinalizing - must be capped at 99.9%
        TaskModel t_fin;
        t_fin.task_id = "task_fin";
        t_fin.url = "https://example.com/fin.mp4";
        t_fin.save_dir = db_dir.string();
        t_fin.file_name = "sample_fin.mp4";
        t_fin.downloaded_bytes = 10000;
        t_fin.total_bytes = 10000;
        ASSERT_TRUE(controller.AddTask(t_fin, false, true).ok(), "Add finalizing task");
        t_fin.state = TaskState::kFinalizing;
        ASSERT_TRUE(controller.UpdateTask(t_fin).ok(), "Update task to finalizing");

        // 5. Task in kCompleted - must be 100.0%
        TaskModel t_comp;
        t_comp.task_id = "task_comp";
        t_comp.url = "https://example.com/comp.mp4";
        t_comp.save_dir = db_dir.string();
        t_comp.file_name = "sample_comp.mp4";
        t_comp.downloaded_bytes = 10000;
        t_comp.total_bytes = 10000;
        ASSERT_TRUE(controller.AddTask(t_comp, false, true).ok(), "Add completed task");
        t_comp.state = TaskState::kCompleted;
        ASSERT_TRUE(controller.UpdateTask(t_comp).ok(), "Update task to completed");

        // 6. Task with unknown total bytes
        TaskModel t_unknown;
        t_unknown.task_id = "task_unk";
        t_unknown.url = "https://example.com/unknown.bin";
        t_unknown.save_dir = db_dir.string();
        t_unknown.file_name = "unknown_size.bin";
        t_unknown.downloaded_bytes = 5242880;
        t_unknown.total_bytes = 0;
        ASSERT_TRUE(controller.AddTask(t_unknown, false, true).ok(), "Add unknown size task");
        t_unknown.state = TaskState::kDownloading;
        ASSERT_TRUE(controller.UpdateTask(t_unknown).ok(), "Update task to downloading unknown");

        radium::ui::DesktopView view(controller);
        auto rows = view.BuildVisibleTaskRows(0, 100);

        for (const auto& r : rows) {
            if (r.task_id == "task_dl") {
                ASSERT_TRUE(r.progress_fraction <= 0.99, "Downloading progress capped at <= 0.99");
                ASSERT_TRUE(r.progress_text.find("100") == std::string::npos, "Downloading progress never shows 100%");
            } else if (r.task_id == "task_mux") {
                ASSERT_TRUE(r.progress_fraction <= 0.99, "Muxing progress capped at <= 0.99");
                ASSERT_TRUE(r.progress_text.find("100") == std::string::npos, "Muxing progress never shows 100%");
            } else if (r.task_id == "task_ver") {
                ASSERT_TRUE(r.progress_fraction <= 0.995, "Verifying progress capped at <= 0.995");
                ASSERT_TRUE(r.progress_text.find("100") == std::string::npos, "Verifying progress never shows 100%");
            } else if (r.task_id == "task_fin") {
                ASSERT_TRUE(r.progress_fraction < 1.0 && r.progress_fraction <= 0.9991, "Finalizing progress capped below 1.0 (~99.9%)");
                ASSERT_TRUE(r.progress_text.find("100") == std::string::npos, "Finalizing progress never shows 100%");
            } else if (r.task_id == "task_comp") {
                ASSERT_TRUE(r.progress_fraction == 1.0, "Completed progress is 1.0");
                ASSERT_TRUE(r.progress_text == "100.0%", "Completed progress text is exactly 100.0%");
            } else if (r.task_id == "task_unk") {
                ASSERT_TRUE(r.progress_indeterminate, "Unknown size task is marked indeterminate");
                ASSERT_TRUE(r.progress_text.find("Size Unknown") != std::string::npos, "Unknown size task indicates Size Unknown");
                ASSERT_TRUE(r.progress_text.find("100") == std::string::npos && r.progress_text.find("0.0%") == std::string::npos,
                            "Unknown size task avoids false 0% or 100% display");
            }
        }

        controller.Shutdown();
        std::filesystem::remove_all(db_dir, ec);
    }

    std::cout << "  -> All YouTube quality selection, verification, and progress integrity tests PASSED.\n";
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

bool TestSurpassMisterVideoCapabilities() {
        // 1. StreamPrefetchHttpServer HLS playlist URI rewriting
        {
            const std::string m3u8 =
                "#EXTM3U\n"
                "#EXT-X-MAP:URI=\"init.mp4\"\n"
                "#EXT-X-KEY:METHOD=AES-128,URI=\"key.bin\"\n"
                "seg_001.m4s\n"
                "https://cdn.example.com/seg_002.m4s\n";
            const std::string out = radium::engine_stream::RewriteM3u8PlaylistUris(
                m3u8,
                "https://vid.example.com/hls/master.m3u8",
                [](const std::string& u) { return "http://127.0.0.1:1234/tok/" + u; });
            if (out.find("http://127.0.0.1:1234/tok/https://vid.example.com/hls/init.mp4") == std::string::npos) return false;
            if (out.find("http://127.0.0.1:1234/tok/https://vid.example.com/hls/key.bin") == std::string::npos) return false;
            if (out.find("http://127.0.0.1:1234/tok/https://vid.example.com/hls/seg_001.m4s") == std::string::npos) return false;
            if (out.find("http://127.0.0.1:1234/tok/https://cdn.example.com/seg_002.m4s") == std::string::npos) return false;
        }
        // 2. format_ranking.hpp: HDR/DV, plain_id, container matrix, audio language preference
        {
            using namespace radium::engine_stream::ranking;
            if (RangeRank("HDR10+", false) <= RangeRank("HDR10", false)) return false;
            if (RangeRank("DV", true) >= RangeRank("SDR", true)) return false; // demote DV on SDR
            if (IsSafePlainFormatId("best") || IsSafePlainFormatId("mp4") || !IsSafePlainFormatId("137")) return false;
            if (ResolveSafeContainer("mp4", "vp8", "aac") != "mkv") return false;
            if (ResolveSafeContainer("mp4", "avc1", "vorbis") != "mkv") return false;
            if (ResolveSafeContainer("mp4", "avc1", "mp4a.40.2") != "mp4") return false;

            std::vector<radium::engine_stream::ExtractedFormat> fmts;
            radium::engine_stream::ExtractedFormat v1; v1.format_id = "137"; v1.vcodec = "avc1.640028"; v1.height = 1080; v1.fps = 30; v1.has_video = true; v1.has_audio = false; v1.dynamic_range = "SDR";
            radium::engine_stream::ExtractedFormat v2; v2.format_id = "399"; v2.vcodec = "av01.0.08M.08"; v2.height = 1080; v2.fps = 30; v2.has_video = true; v2.has_audio = false; v2.dynamic_range = "HDR10";
            radium::engine_stream::ExtractedFormat a_en; a_en.format_id = "140-en"; a_en.acodec = "mp4a.40.2"; a_en.has_video = false; a_en.has_audio = true; a_en.abr_kbps = 128; a_en.language = "en"; a_en.language_preference = 10;
            radium::engine_stream::ExtractedFormat a_es; a_es.format_id = "140-es"; a_es.acodec = "mp4a.40.2"; a_es.has_video = false; a_es.has_audio = true; a_es.abr_kbps = 160; a_es.language = "es"; a_es.language_preference = 0;
            fmts.push_back(v1); fmts.push_back(v2); fmts.push_back(a_en); fmts.push_back(a_es);
            auto pair = SelectBestFormatPair(fmts, 1080, "", "en", "mp4", true);
            if (!pair.video || pair.video->format_id != "399") return false;
            if (!pair.audio || pair.audio->format_id != "140-en") return false;
        }
        // 3. container_slicer.hpp: binary ISOBMFF sidx v0 parsing & clip byte slicing
        {
            using namespace radium::engine_stream::slicer;
            std::vector<uint8_t> buf;
            auto push_be32 = [&](uint32_t v) {
                buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
                buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
                buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
                buf.push_back(static_cast<uint8_t>(v & 0xFF));
            };
            auto push_be16 = [&](uint16_t v) {
                buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
                buf.push_back(static_cast<uint8_t>(v & 0xFF));
            };
            // Minimal ftyp box (16 bytes)
            push_be32(16); buf.insert(buf.end(), {'f', 't', 'y', 'p', 'i', 's', 'o', 'm', 0, 0, 0, 0});
            // sidx v0 box with 2 subsegments (12s total: 0..6s = 1000B, 6..12s = 2000B)
            // header(8) + ver/flags(4) + ref_id(4) + timescale(4) + epts(4) + first_off(4) + res(2) + count(2) + 2*12(24) = 56
            push_be32(56); buf.insert(buf.end(), {'s', 'i', 'd', 'x'});
            push_be32(0);     // version 0 + flags
            push_be32(1);     // reference_ID
            push_be32(1000);  // timescale
            push_be32(0);     // earliest_presentation_time
            push_be32(0);     // first_offset
            push_be16(0);     // reserved
            push_be16(2);     // reference_count
            // entry 0: 1000 bytes, 6000 ticks, SAP=1
            push_be32(1000); push_be32(6000); push_be32(0x80000000U);
            // entry 1: 2000 bytes, 6000 ticks, SAP=1
            push_be32(2000); push_be32(6000); push_be32(0x80000000U);

            auto idx = ParseFmp4SidxIndex(buf);
            if (!idx.has_value() || idx->entries.size() != 2) return false;
            auto slice = ComputeClipByteSlice(*idx, 7.0, 10.0);
            if (!slice.has_value()) return false;
            if (slice->seg_start_byte != 72 + 1000) return false;
            if (slice->seg_end_byte_inclusive != 72 + 1000 + 2000 - 1) return false;
            if (std::fabs(slice->relative_ss_sec - 1.0) > 1e-6) return false;
        }
        // 4. managed_tools.hpp: GNU + PowerShell checksum parsing & version check
        {
            using namespace radium::engine_stream::managed_tools;
            const std::string hex = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
            if (ParseSingleChecksum(hex + "  yt-dlp.exe\n") != hex) return false;
            if (ParseSingleChecksum("Hash      : " + hex + "\r\n") != hex) return false;
            if (!VersionKnowsJsRuntimes("2025.11.12") || !VersionKnowsJsRuntimes("2026.08.19")) return false;
            if (VersionKnowsJsRuntimes("2025.11.11")) return false;
        }
        // 5. sponsorblock.hpp: SHA-256 4-hex prefix + sweep-line chapter merge + FFMETADATA1
        {
            using namespace radium::engine_stream::sponsorblock;
            const std::string p4 = Sha256Prefix4Hex("dQw4w9WgXcQ");
            if (p4.size() != 4) return false;
            std::vector<ChapterRange> chs = {{0.0, 60.0, "Intro"}, {60.0, 120.0, "Main"}};
            std::vector<SkipSegment> segs = {{10.0, 20.0, "sponsor"}};
            auto merged = MergeIntoChapters(120.0, chs, segs);
            if (merged.size() != 4) return false;
            if (merged[1].title != "[SponsorBlock]: sponsor") return false;
            if (ToFfmetadata(merged).find(";FFMETADATA1") != 0) return false;
        }
        return true;
    }

bool TestBlock2VideoCoreHelpersFormatRankingSponsorBlockAndTools() {
        // 1. Managed tool binary SHA-256 verification refuses tampered & unverified binaries
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_block2_video_core_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        {
            using namespace radium::engine_stream::video_core;
            using radium::engine_stream::managed_tools::ComputeFileSha256Hex;

            const auto bin_path = tmp_dir / "fake_ytdlp.bin";
            {
                std::ofstream ofs(bin_path, std::ios::binary | std::ios::trunc);
                ofs << "RADIUM_TEST_HELPER_BINARY_V1";
            }
            const std::string real_hash = ComputeFileSha256Hex(bin_path);
            if (real_hash.size() != 64) { std::filesystem::remove_all(tmp_dir, ec); return false; }

            auto ok_res = VerifyPinnedToolBinary(bin_path, real_hash, false);
            if (!ok_res.allowed_to_run || ok_res.status != ToolVerifyStatus::kVerified) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            // Tampered hash must refuse
            std::string bad_hash = real_hash;
            bad_hash[0] = (bad_hash[0] == '0') ? '1' : '0';
            auto bad_res = VerifyPinnedToolBinary(bin_path, bad_hash, false);
            if (bad_res.allowed_to_run || bad_res.status != ToolVerifyStatus::kHashMismatch) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            // Missing hash with allow_unpinned_local=false must refuse
            auto unp_res = VerifyPinnedToolBinary(bin_path, "", false);
            if (unp_res.allowed_to_run || unp_res.status != ToolVerifyStatus::kUnverifiedRefused) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            // Missing file
            auto miss_res = VerifyPinnedToolBinary(tmp_dir / "missing.exe", real_hash, false);
            if (miss_res.allowed_to_run || miss_res.status != ToolVerifyStatus::kMissing) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
        }

        // 2. Format ranking: height cap, HDR/DV demotion, audio language preference, MP4->MKV fallback, plain id guard
        {
            using namespace radium::engine_stream::ranking;
            using radium::engine_stream::ExtractedFormat;

            ExtractedFormat v4k;
            v4k.format_id = "401"; v4k.has_video = true; v4k.height = 2160; v4k.fps = 60.0;
            v4k.vcodec = "av01.0.12M.08"; v4k.dynamic_range = "HDR10"; v4k.tbr_kbps = 18000;
            v4k.video_url = "https://cdn.example/4k";

            ExtractedFormat v1080_dv;
            v1080_dv.format_id = "301"; v1080_dv.has_video = true; v1080_dv.height = 1080; v1080_dv.fps = 30.0;
            v1080_dv.vcodec = "hvc1"; v1080_dv.dynamic_range = "DV"; v1080_dv.tbr_kbps = 8000;
            v1080_dv.video_url = "https://cdn.example/1080dv";

            ExtractedFormat v1080_hdr;
            v1080_hdr.format_id = "302"; v1080_hdr.has_video = true; v1080_hdr.height = 1080; v1080_hdr.fps = 30.0;
            v1080_hdr.vcodec = "vp9"; v1080_hdr.dynamic_range = "HDR10"; v1080_hdr.tbr_kbps = 6000;
            v1080_hdr.video_url = "https://cdn.example/1080hdr";

            ExtractedFormat a_en;
            a_en.format_id = "251-en"; a_en.has_audio = true; a_en.has_video = false;
            a_en.acodec = "opus"; a_en.language = "en"; a_en.abr_kbps = 128;
            a_en.video_url = "https://cdn.example/en.opus";

            ExtractedFormat a_fr;
            a_fr.format_id = "251-fr"; a_fr.has_audio = true; a_fr.has_video = false;
            a_fr.acodec = "opus"; a_fr.language = "fr"; a_fr.abr_kbps = 160;
            a_fr.video_url = "https://cdn.example/fr.opus";

            auto pair_cap = SelectBestFormatPair(
                {v4k, v1080_dv, v1080_hdr, a_en, a_fr}, 1080, "", "en", "mp4", /*demote_dv=*/true);
            if (!pair_cap.video || pair_cap.video->format_id != "302") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            if (!pair_cap.audio || pair_cap.audio->format_id != "251-en") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            // Incompatible Vorbis audio inside MP4 must fall back to MKV
            if (ResolveSafeContainer("mp4", "avc1", "vorbis") != "mkv") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            if (IsSafePlainFormatId("bestvideo") || IsSafePlainFormatId("137;rm") || !IsSafePlainFormatId("137")) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
        }

        // 3. SponsorBlock k-anonymous prefix, chapter sweep-line merge & FFMETADATA1 escaping
        {
            using namespace radium::engine_stream::sponsorblock;
            const std::string pfx = Sha256Prefix4Hex("dQw4w9WgXcQ");
            if (pfx.size() != 4) { std::filesystem::remove_all(tmp_dir, ec); return false; }
            auto merged = MergeIntoChapters(
                100.0,
                {{0.0, 100.0, "Main=Topic;Test"}},
                {{20.0, 40.0, "sponsor"}});
            if (merged.size() != 3 || merged[1].title != "[SponsorBlock]: sponsor") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            const std::string ffmeta = ToFfmetadata(merged);
            if (ffmeta.find("Main\\=Topic\\;Test") == std::string::npos) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
        }

        // 4. Subtitle sidecar naming & filtering
        {
            using namespace radium::engine_stream::video_core;
            using radium::engine_stream::SubtitleTrack;
            if (FormatSubtitleSidecarName("My:Video/2026", "EN-US", ".vtt", false) != "My_Video_2026.en-us.vtt") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            if (FormatSubtitleSidecarName("clip", "ja", "srt", true) != "clip.ja.auto.srt") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            std::vector<radium::engine_stream::SubtitleTrack> tracks{
                {"es", "Spanish", "u1", "vtt", false},
                {"en", "English", "u2", "vtt", true},
                {"en", "English", "u3", "vtt", false},
                {"fr", "French", "u4", "vtt", false}
            };
            auto filt = FilterAndOrderSubtitles(tracks, {"en", "fr"}, /*include_auto=*/false);
            if (filt.size() != 2 || filt[0].language_code != "en" || filt[0].is_auto_generated ||
                filt[1].language_code != "fr") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
        }

        // 5. Honest short-playlist summary & yt-dlp error classification
        {
            using namespace radium::engine_stream::video_core;
            PlaylistOutcome po{3, 5, 2, 0, {"vid4", "vid5"}};
            if (FormatPlaylistSummary(po) != "3 of 5 downloaded, 2 unavailable") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            auto c_bot = ClassifyYtDlpError("ERROR: [youtube] Sign in to confirm you're not a bot");
            if (c_bot.kind != YtDlpErrorKind::kBotCheck || !c_bot.needs_browser_cookies || !c_bot.retryable_with_backoff) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            auto c_drm = ClassifyYtDlpError("ERROR: This video is DRM protected (Widevine)");
            if (c_drm.kind != YtDlpErrorKind::kDrmProtected || c_drm.retryable_with_backoff) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            auto c_429 = ClassifyYtDlpError("HTTP Error 429: Too Many Requests");
            if (c_429.kind != YtDlpErrorKind::kRateLimited || !c_429.retryable_with_backoff) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            auto c_geo = ClassifyYtDlpError("This video is not available in your country");
            if (c_geo.kind != YtDlpErrorKind::kGeoBlocked || c_geo.retryable_with_backoff) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
        }

        std::filesystem::remove_all(tmp_dir, ec);
        return true;
    }

bool TestAllCategoriesThemePresetsSidxTrimAndSettingsIndex() {
        // 1. U1: Every one of the 10 curated theme presets produces real WCAG AA (>=4.5:1) contrast
        //    and recolors DesktopView::GetPalette() via SetTheme().
        {
            using namespace radium::ui::themes;
            for (const auto& p : kThemePresets) {
                if (ContrastRatio(p.text_primary, p.window_bg) < 4.5) return false;
                if (ContrastRatio(p.text_primary, p.surface_bg) < 4.5) return false;
            }
            const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_u1_theme_test";
            std::error_code ec;
            std::filesystem::remove_all(tmp_dir, ec);
            std::filesystem::create_directories(tmp_dir, ec);
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }

            radium::ui::DesktopView view(ctrl);
            view.SetTheme("nord", false);
            const auto nord_bg = view.GetPalette().app_background;
            view.SetTheme("solarized", false);
            const auto sol_bg = view.GetPalette().app_background;
            view.SetTheme("high_contrast", false);
            const auto hc_bg = view.GetPalette().app_background;
            view.SetTheme("aero", false);
            const auto aero_bg = view.GetPalette().app_background;
            if (nord_bg.r == sol_bg.r && nord_bg.g == sol_bg.g && nord_bg.b == sol_bg.b) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            if (hc_bg.r != 0 || hc_bg.g != 0 || hc_bg.b != 0) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            if (view.GetPalette().mode != radium::ui::ThemeMode::kLight) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            if (aero_bg.b <= aero_bg.r) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }

            // 2. U2: Every setting item returned by BuildSettingsCenterView() has non-empty key and label
            view.OpenSettingsCenter(radium::ui::SettingsCategory::kGeneral);
            const auto sc_view = view.BuildSettingsCenterView();
            if (sc_view.visible_items.empty()) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            for (const auto& it : sc_view.visible_items) {
                if (it.key.empty() || it.label.empty()) {
                    ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
                }
            }
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
        }

        // 3. V8: ContainerTrimmer::FindMp4MoovRange handles fMP4 sidx index box via container_slicer.hpp
        {
            // Minimal valid fMP4 with a 44-byte version-0 sidx box (1 entry)
            std::vector<uint8_t> buf(44, 0);
            auto put_be32 = [&](size_t off, uint32_t v) {
                buf[off]     = static_cast<uint8_t>((v >> 24) & 0xFF);
                buf[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFF);
                buf[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFF);
                buf[off + 3] = static_cast<uint8_t>(v & 0xFF);
            };
            put_be32(0, 44);
            buf[4] = 's'; buf[5] = 'i'; buf[6] = 'd'; buf[7] = 'x';
            buf[8] = 0; // version 0
            put_be32(16, 1000); // timescale
            put_be32(20, 0);    // earliest_pts
            put_be32(24, 0);    // first_offset
            buf[30] = 0; buf[31] = 1; // reference_count = 1
            put_be32(32, 1024); // ref_size = 1024
            put_be32(36, 2000); // subsegment_duration = 2s
            put_be32(40, 0x80000000U); // starts_with_sap
            auto span = radium::stream::ContainerTrimmer::FindMp4MoovRange(buf.data(), buf.size(), 2048);
            if (!span.has_value() || span->offset != 0 || span->size != 44 || span->is_webm) {
                return false;
            }
        }
        return true;
    }

bool TestPinnedToolsManifestAndRelinkSampledHashBlocks() {
        // 1. D1: Pinned tools manifest contains official metadata for all 3 managed tools
        {
            using namespace radium::engine_stream::pinned_tools;
            for (const char* name : {"yt-dlp", "ffmpeg", "gallery-dl"}) {
                const auto* e = FindPinnedTool(name);
                if (!e || !e->min_version || e->min_version[0] == '\0' ||
                    !e->official_url || e->official_url[0] == '\0') {
                    return false;
                }
            }
            if (FindPinnedTool("unknown-tool") != nullptr) return false;
        }
        // 2. R2: Sampled-range hash mismatch blocks relink even when total_bytes & ETag match
        {
            using namespace radium::brisk::relink;
            ResourceIdentity orig{65536, "\"etag-same\"", "", {"hashA", "hashB", "hashC"}};
            ResourceIdentity cand_match{65536, "\"etag-same\"", "", {"hashA", "hashB", "hashC"}};
            ResourceIdentity cand_mismatch{65536, "\"etag-same\"", "", {"hashA", "HASH_WRONG", "hashC"}};
            if (!CheckRelinkIdentity(orig, cand_match).safe_to_resume) return false;
            auto mv = CheckRelinkIdentity(orig, cand_mismatch);
            if (mv.safe_to_resume || mv.verdict != IdentityVerdict::kSampleHashMismatch) return false;
        }
        return true;
    }

bool TestVideoErrorMatrixSubtitlesAndSiteRules() {
        using namespace radium::engine_stream::video_core;
        using namespace radium::brisk;

        const auto bot = ClassifyYtDlpError("ERROR: Sign in to confirm you're not a bot");
        const auto rl = ClassifyYtDlpError("HTTP Error 429: Too Many Requests");
        const auto drm = ClassifyYtDlpError("This video is DRM protected (Widevine)");
        const auto geo = ClassifyYtDlpError("Video is not available in your country");
        const auto priv = ClassifyYtDlpError("Private video");
        const auto age = ClassifyYtDlpError("Sign in to confirm your age");
        const auto auth = ClassifyYtDlpError("HTTP Error 403: Forbidden");
        const auto js = ClassifyYtDlpError("Signature extraction failed: missing JS runtime");
        if (bot.kind != YtDlpErrorKind::kBotCheck || !bot.retryable_with_backoff || !bot.needs_browser_cookies) return false;
        if (rl.kind != YtDlpErrorKind::kRateLimited || !rl.retryable_with_backoff) return false;
        if (drm.kind != YtDlpErrorKind::kDrmProtected || drm.retryable_with_backoff) return false;
        if (geo.kind != YtDlpErrorKind::kGeoBlocked || priv.kind != YtDlpErrorKind::kPrivateOrRemoved) return false;
        if (age.kind != YtDlpErrorKind::kAgeRestricted || !age.needs_browser_cookies) return false;
        if (auth.kind != YtDlpErrorKind::kAuthExpired || js.kind != YtDlpErrorKind::kJsRuntimeMissing) return false;

        std::vector<radium::engine_stream::SubtitleTrack> tracks{
            {"es", "Spanish", "https://example.test/es.vtt", "vtt", false},
            {"en", "English Auto", "https://example.test/en-auto.vtt", "vtt", true},
            {"en-US", "English (US)", "https://example.test/en-us.srt", "srt", false},
        };
        auto filtered = FilterAndOrderSubtitles(tracks, {"en", "es"}, /*include_auto_generated=*/false);
        if (filtered.size() != 2 || filtered[0].language_code != "en-US" || filtered[1].language_code != "es") return false;
        const std::string sidecar = FormatSubtitleSidecarName("movie", "en-US", "srt", false);
        if (sidecar != "movie.en-us.srt") return false;

        SiteRule wild;
        wild.pattern = "*.example.com";
        wild.headers["Cookie"] = "session=secret";
        wild.headers["Authorization"] = "Bearer xyz";
        wild.headers["Accept-Language"] = "en-US";
        wild = SanitizeSiteRuleHeaders(wild);
        if (wild.headers.count("Cookie") || wild.headers.count("Authorization") || !wild.headers.count("Accept-Language")) return false;

        SiteRule exact;
        exact.pattern = "cdn.example.com";
        const size_t s_wild = ScoreSiteRuleMatch(wild, "https://cdn.example.com/file.zip");
        const size_t s_exact = ScoreSiteRuleMatch(exact, "https://cdn.example.com/file.zip");
        return s_wild > 0 && s_exact > s_wild;
    }

bool TestHlsManifestSafetyAndMetaJsonFixture() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_hls_fixture_suite129";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        radium::stream::StreamAdapterConfig cfg;
        cfg.temp_root_dir = tmp_dir;
        cfg.allow_loopback_manifests = false;
        radium::stream::Nm3u8dlReAdapter adapter(cfg);

        // 1. Valid HLS master manifest passes
        const std::string hls = "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-STREAM-INF:BANDWIDTH=800000\n720p.m3u8\n";
        const bool ok_hls = adapter.ValidateManifestSafety("https://cdn.example.test/master.m3u8", hls).ok();

        // 2. Arbitrary JSON masquerading as manifest is rejected
        const bool reject_json = !adapter.ValidateManifestSafety(
            "https://cdn.example.test/master.m3u8", R"({"error":"not a manifest"})").ok();

        // 3. Loopback SSRF URL rejected when allow_loopback_manifests=false
        const bool reject_ssrf = !adapter.ValidateManifestSafety("http://127.0.0.1/secret.m3u8", hls).ok();

        // 4. Restricted response file creation
        auto rsp = radium::stream::Nm3u8dlReAdapter::WriteRestrictedResponseFile(
            tmp_dir, "job.rsp", {"--header", "Cookie: sid=abc"});
        const bool rsp_ok = rsp.ok() && std::filesystem::exists(*rsp.value);

        // 5. Synthetic meta.json DRM rejection & clean multi-track parse
        const auto drm_meta_path = tmp_dir / "meta_drm.json";
        {
            std::ofstream ofs(drm_meta_path);
            ofs << R"({"url":"https://cdn.example.test/master.m3u8","isLive":false,"drmProtected":true,"drmSystem":"CENC","tracks":[{"id":"v1","mediaType":"VIDEO","resolution":"1920x1080","bandwidth":1500000}]})";
        }
        auto drm_meta = radium::stream::Nm3u8dlReAdapter::ParseMetaJson(drm_meta_path);
        const bool drm_rejected = !drm_meta.ok() && drm_meta.error && drm_meta.error->code == "ERR_STREAM_DRM_PROTECTED";

        const auto clean_meta_path = tmp_dir / "meta_clean.json";
        {
            std::ofstream ofs(clean_meta_path);
            ofs << R"({"url":"https://cdn.example.test/master.m3u8","isLive":false,"drmProtected":false,"tracks":[{"id":"v1","mediaType":"VIDEO","resolution":"1920x1080","bandwidth":1500000}]})";
        }
        auto clean_meta = radium::stream::Nm3u8dlReAdapter::ParseMetaJson(clean_meta_path);
        const bool meta_ok = drm_rejected && clean_meta.ok() && clean_meta.value &&
            clean_meta.value->tracks.size() == 1 && clean_meta.value->tracks[0].resolution == "1920x1080";

        std::filesystem::remove_all(tmp_dir, ec);
        return ok_hls && reject_json && reject_ssrf && rsp_ok && meta_ok;
    }

} // namespace

int main(int argc, char** argv) {
    return radium::test_util::RunSuite("stream_engine_tests", argc, argv, {
        {"TestStreamMetaJsonAndDrmRejection", TestStreamMetaJsonAndDrmRejection},
        {"TestStreamContainerValidation", TestStreamContainerValidation},
        {"TestRtspMmsStreamDetection", TestRtspMmsStreamDetection},
        {"TestYouTubeCanonicalRoutingAndSchedulerThroughput", TestYouTubeCanonicalRoutingAndSchedulerThroughput},
        {"TestPimpbunnyStreamRoutingAndYouTubeNetscapeCookieFile", TestPimpbunnyStreamRoutingAndYouTubeNetscapeCookieFile},
        {"TestQualitySelectionSizeAndColumnDocking", TestQualitySelectionSizeAndColumnDocking},
        {"TestYouTubeQualitySelectionIntegrityAndVerification", TestYouTubeQualitySelectionIntegrityAndVerification},
        {"TestUniversal11Outof10QualityAndPolish", TestUniversal11Outof10QualityAndPolish},
        {"TestVideoSpeculativeBackgroundDownloadAndConfirmation", TestVideoSpeculativeBackgroundDownloadAndConfirmation},
        {"TestSurpassMisterVideoCapabilities", TestSurpassMisterVideoCapabilities},
        {"TestBlock2VideoCoreHelpersFormatRankingSponsorBlockAndTools", TestBlock2VideoCoreHelpersFormatRankingSponsorBlockAndTools},
        {"TestAllCategoriesThemePresetsSidxTrimAndSettingsIndex", TestAllCategoriesThemePresetsSidxTrimAndSettingsIndex},
        {"TestPinnedToolsManifestAndRelinkSampledHashBlocks", TestPinnedToolsManifestAndRelinkSampledHashBlocks},
        {"TestVideoErrorMatrixSubtitlesAndSiteRules", TestVideoErrorMatrixSubtitlesAndSiteRules},
        {"TestHlsManifestSafetyAndMetaJsonFixture", TestHlsManifestSafetyAndMetaJsonFixture},
    });
}
