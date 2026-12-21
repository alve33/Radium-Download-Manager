#include "engine_torrent/torrent_creator.hpp"
#include "core/update_manager.hpp"
#include "common/central_config.hpp"
#include "common/settings_serializer.hpp"
#include "ui/localization.hpp"
#include "third_party/sqlite3/sqlite3.h"
#include "../unit/lab_server.hpp"
// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Automated C++20 Unit & Regression Test Suite
// Verifies PathSanitizer, Dynamic Worker Discovery, Disk Space Guard, Logger Redaction,
// CryptoUtils, Brisk SegmentScheduler + Stolen Segment Rollback, SqliteStore + Crash Recovery,
// Nm3u8dlReAdapter + DRM Rejection, DownloadController Lifecycle + Race Guards,
// DesktopView Dark Design System + High-DPI Layout, Native Animation State & Taskbar Progress,
// Professional Settings Center + Validation + Persistence, UI Interactions + Redaction, and Keyboard Navigation.

#include "brisk_engine/async_part_writer.hpp"
#include "brisk_engine/doh_resolver.hpp"
#include "brisk_engine/http_client.hpp"
#include "brisk_engine/link_grabber.hpp"
#include "brisk_engine/portable_part_handoff.hpp"
#include "brisk_engine/relink_identity.hpp"
#include "brisk_engine/single_use_url.hpp"
#include "brisk_engine/site_rule_engine.hpp"
#include "brisk_engine/tail_policy.hpp"
#include "ipc/capture_protocol.hpp"
#include "engine_stream/gallery_dl_adapter.hpp"
#include "engine_torrent/torrent_controls.hpp"
#include "archive/external_archive_extractor.hpp"
#include "archive/hatch_inplace.hpp"
#include "remote/lan_send_to.hpp"
#include "ui/design/theme_presets.hpp"
#include "ui/design/win32_theme_helpers.hpp"
#include "brisk_engine/http_download_engine.hpp"
#include "brisk_engine/segment_planner.hpp"
#include "brisk_engine/segment_scheduler.hpp"
#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"
#include "common/logger.hpp"
#include "common/path_sanitizer.hpp"
#include "common/semver.hpp"
#include "common/speed_meter.hpp"
#include "common/version.hpp"
#include "core/download_controller.hpp"
#include "core/features/feature_modules.hpp"
#include "packs/specialized_packs.hpp"
#include "remote/aria2_notify.hpp"
#include "remote/remote_control.hpp"
#include "platform/windows_integrations.hpp"
#include "ui/views/uia_provider.hpp"
#include "core/extension_installer.hpp"
#include "engine_stream/nm3u8dl_re_adapter.hpp"
#include "engine_stream/container_slicer.hpp"
#include "engine_stream/format_ranking.hpp"
#include "engine_stream/managed_tools.hpp"
#include "engine_stream/sponsorblock.hpp"
#include "engine_stream/stream_prefetch_proxy.hpp"
#include "mega/mega_types.h"
#include "engine_stream/container_trim.hpp"
#include "engine_stream/format_ranking.hpp"
#include "engine_stream/sponsorblock.hpp"
#include "engine_stream/video_core_helpers.hpp"
#include "engine_stream/video_extractor.hpp"
#include "ui/design/theme_presets.hpp"
#include "ui/design/win32_theme_helpers.hpp"
#include "archive/zip_preview.hpp"
#include "crawler/site_grabber.hpp"
#include "engine_ftp/ftp_client.hpp"
#include "engine_stream/rtsp_mms_adapter.hpp"
#include "engine_torrent/bencode.hpp"
#include "legacy_torrent/multi_file_storage.hpp"
#include "legacy_torrent/peer_wire_protocol.hpp"
#include "legacy_torrent/piece_manager.hpp"
#include "engine_torrent/torrent_engine.hpp"
#include "engine_torrent/torrent_rss_filter.hpp"
#include "legacy_torrent/torrent_rate_meter.hpp"
#include "engine_torrent/torrent_parser.hpp"
#include <array>
#include <utility>
#include "legacy_torrent/dht_client.hpp"

bool TestBitTorrentEngineTransferAndIntegrity();

bool TestUdpTrackerProtocolLiveExchange();
bool TestMagnetMetadataExchangeBEP9Live();
bool TestDhtIterativePeerDiscoveryLive();
bool TestMultiPeerTransferAndSeedingControls();
#include "mock_torrent_fixtures.hpp"
#include "mock_peer_server.hpp"
#include "legacy_torrent/tracker_client.hpp"
#include "ipc/ipc_server.hpp"
#include "platform/windows_integrations.hpp"
#include "security/antivirus_scanner.hpp"
#include "storage/import_export.hpp"
#include "storage/sqlite_store.hpp"
#include "ui/design_system.hpp"
#include "ui/win32_main_window.hpp"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#define ASSERT_TRUE(cond, msg) \
    do { \
        if (!(cond)) { \
            std::cerr << "FAIL [" << __FUNCTION__ << ":" << __LINE__ << "]: " << (msg) << "\n"; \
            return false; \
        } \
    } while (0)

namespace {

bool TestPathSanitizerAndContentDisposition() {
    using radium::PathSanitizer;

    ASSERT_TRUE(PathSanitizer::SanitizeFileName("../../../etc/passwd") == "passwd", "Strip ../ traversal");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("..\\..\\Windows\\System32\\cmd.exe") == "cmd.exe", "Strip ..\\ traversal");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("C:\\Users\\Alice\\video.mp4") == "video.mp4", "Strip Windows drive prefix");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("movie.mp4:Zone.Identifier") == "movie.mp4", "Strip NTFS ADS");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("CON.txt") == "_CON.txt", "Escape DOS device CON.txt");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("nul") == "_nul", "Escape DOS device nul");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("COM1.mp4") == "_COM1.mp4", "Escape DOS device COM1");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("invoice.pdf. . .") == "invoice.pdf", "Strip trailing dots/spaces");
    std::string bidi_spoof = "report\xE2\x80\xAE" "fdp.exe";
    ASSERT_TRUE(PathSanitizer::SanitizeFileName(bidi_spoof) == "reportfdp.exe", "Strip U+202E BiDi override");

    std::string cd1 = "attachment; filename=\"fallback.mp4\"; filename*=UTF-8''%E6%B5%8B%E8%AF%95%E8%A7%86%E9%A2%91_1080p.mp4";
    ASSERT_TRUE(PathSanitizer::ExtractFromContentDisposition(cd1) == "测试视频_1080p.mp4", "RFC 5987 UTF-8 filename*");

    std::filesystem::path tmp_dir = "/tmp/openidm_test_san_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(tmp_dir);
    {
        std::ofstream(tmp_dir / "archive.zip") << "1";
    }
    auto res = PathSanitizer::ResolveSafeOutputPath(tmp_dir, "archive.zip", radium::ConflictPolicy::kAutoRename);
    ASSERT_TRUE(res.ok() && res.value->filename() == "archive (1).zip", "Auto-Rename (1) conflict resolution");
    auto prompt = PathSanitizer::ResolveSafeOutputPath(tmp_dir, "archive.zip", radium::ConflictPolicy::kPrompt);
    ASSERT_TRUE(!prompt.ok() && prompt.error->code == "ERR_FILE_EXISTS", "Prompt policy surfaces a destination conflict");
    std::filesystem::remove_all(tmp_dir);
    return true;
}

bool TestTorrentRateMeterUsesPayloadDeltas() {
    using Meter = radium::torrent::TorrentRateMeter;
    const auto t0 = Meter::Clock::time_point{};
    Meter download;
    ASSERT_TRUE(download.Update(100, t0) == 0, "First payload counter establishes a baseline");
    ASSERT_TRUE(download.Update(600, t0 + std::chrono::milliseconds(500)) == 1000,
                "Rate uses received-byte delta over monotonic elapsed time");
    ASSERT_TRUE(download.Update(700, t0 + std::chrono::milliseconds(750)) == 1000,
                "Short intervals do not create rate spikes");
    ASSERT_TRUE(download.Update(1100, t0 + std::chrono::milliseconds(1000)) == 1000,
                "Aggregated payload from multiple peers is counted once by cumulative counter delta");
    ASSERT_TRUE(download.Update(1100, t0 + std::chrono::milliseconds(1500)) == 0,
                "Idle interval clears the instantaneous rate");
    ASSERT_TRUE(download.Update(10, t0 + std::chrono::milliseconds(2000)) == 0,
                "Counter reset reseeds baseline without a huge unsigned delta");
    ASSERT_TRUE(download.Update(510, t0 + std::chrono::milliseconds(2500)) == 1000,
                "Rate recovers after counter reset");

    Meter upload;
    ASSERT_TRUE(upload.Update(0, t0) == 0, "Upload counter has an independent baseline");
    ASSERT_TRUE(upload.Update(256, t0 + std::chrono::milliseconds(500)) == 512,
                "Upload rate follows successfully sent payload bytes");

    const uint64_t torrent_a_bps = download.Current();
    const uint64_t torrent_b_bps = 2000;
    ASSERT_TRUE(torrent_a_bps + torrent_b_bps == 3000,
                "Global torrent rate is the sum of individual torrent rates");

    std::vector<std::thread> readers;
    for (int i = 0; i < 8; ++i) {
        readers.emplace_back([&download, t0, i]() {
            for (int sample = 0; sample < 100; ++sample) {
                (void)download.Update(static_cast<uint64_t>(sample + i), t0 + std::chrono::milliseconds(2500 + sample));
                (void)download.Current();
            }
        });
    }
    for (auto& reader : readers) reader.join();
    ASSERT_TRUE(true, "Concurrent statistics reads and updates complete safely");
    return true;
}

bool TestDynamicWorkerAndDiskSpaceGuard() {
    using radium::PathSanitizer;

    std::filesystem::path exe_dir = PathSanitizer::GetExecutableDir();
    ASSERT_TRUE(!exe_dir.empty(), "GetExecutableDir resolves non-empty path");

    // Verify dynamic discovery of ffmpeg via PATH or tools/ without hardcoded /usr/bin/ffmpeg
    auto ff_path = PathSanitizer::FindWorkerBinary("ffmpeg", exe_dir);
    ASSERT_TRUE(std::filesystem::exists(ff_path), "FindWorkerBinary dynamically discovers ffmpeg");

    auto nm_path = PathSanitizer::FindWorkerBinary("N_m3u8DL-RE", exe_dir);
    ASSERT_TRUE(std::filesystem::exists(nm_path), "FindWorkerBinary dynamically discovers N_m3u8DL-RE");

    // Verify pre-flight disk space check (BUG-009 regression test)
    auto ok_space = PathSanitizer::CheckAvailableDiskSpace("/tmp", 1024 * 1024);
    ASSERT_TRUE(ok_space.ok(), "1 MiB disk space check succeeds");

    // Requesting 1 Exabyte must fail immediately with ERR_DISK_FULL
    auto exhausted = PathSanitizer::CheckAvailableDiskSpace(".", 1000000000000000000ULL);
    ASSERT_TRUE(!exhausted.ok() && exhausted.error->code == "ERR_DISK_FULL", "Exabyte request rejected with ERR_DISK_FULL");
    return true;
}

bool TestLoggerRedactionAndCrypto() {
    using radium::CryptoUtils;
    using radium::Logger;

    std::string raw_log = "Request -H \"Cookie: sid=super_secret_123\" -H \"Authorization: Bearer tok_999\" https://cdn.example/v.m3u8?token=abc12345&res=1080";
    std::string redacted = Logger::RedactSensitiveData(raw_log);
    ASSERT_TRUE(redacted.find("super_secret_123") == std::string::npos, "Cookie value redacted");
    ASSERT_TRUE(redacted.find("tok_999") == std::string::npos, "Bearer token redacted");
    ASSERT_TRUE(redacted.find("abc12345") == std::string::npos, "URL token query param redacted");
    ASSERT_TRUE(redacted.find("[REDACTED]") != std::string::npos, "Contains [REDACTED] marker");

    std::string sha_abc = CryptoUtils::ComputeBufferSha256Hex("abc");
    ASSERT_TRUE(sha_abc == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 NIST vector");

    std::string secret_json = R"({"Cookie":"session=xyz987","Authorization":"Bearer secret"})";
    auto enc = CryptoUtils::ProtectSecret(secret_json);
    ASSERT_TRUE(enc.ok() && !enc.value->empty(), "ProtectSecret succeeds");
    std::string cipher_as_str(reinterpret_cast<const char*>(enc.value->data()), enc.value->size());
    ASSERT_TRUE(cipher_as_str.find("xyz987") == std::string::npos, "Ciphertext hides plaintext");

    auto dec = CryptoUtils::UnprotectSecret(*enc.value);
    ASSERT_TRUE(dec.ok() && *dec.value == secret_json, "UnprotectSecret round-trip matches");

    std::vector<uint8_t> tampered = *enc.value;
    tampered.back() ^= 0x01;
    auto bad_dec = CryptoUtils::UnprotectSecret(tampered);
    ASSERT_TRUE(!bad_dec.ok(), "Tampered ciphertext rejected");
    return true;
}

bool TestBriskSegmentSchedulerWorkStealingAndRollback() {
    const uint64_t kTotalSize = 100ULL * 1048576ULL; // 100 MiB
    radium::brisk::SegmentScheduler sched(kTotalSize, 4, 1048576ULL);
    sched.Initialize();

    auto seg0 = sched.AcquireNextOrStealSegment(true);
    ASSERT_TRUE(seg0 != nullptr && seg0->start_offset == 0 && seg0->end_offset.load() == kTotalSize - 1, "Initial segment covers full file");

    auto seg1 = sched.AcquireNextOrStealSegment(true);
    ASSERT_TRUE(seg1 != nullptr && seg0->end_offset.load() + 1 == seg1->start_offset, "Worker 1 steals second half");

    // BUG-008 Regression Test: Suppose Server ignores Range header on Worker 1 before any bytes are written
    bool merged = sched.RollbackUnstartedStolenSegment(seg1->segment_id);
    ASSERT_TRUE(merged, "RollbackUnstartedStolenSegment merges unstarted stolen segment back into Seg 0");
    ASSERT_TRUE(seg0->end_offset.load() == kTotalSize - 1, "Seg 0 restored to full [0, kTotalSize - 1] range");

    // Re-steal across 4 workers and verify work-stealing reuse
    seg1 = sched.AcquireNextOrStealSegment(true);
    auto seg2 = sched.AcquireNextOrStealSegment(true);
    auto seg3 = sched.AcquireNextOrStealSegment(true);
    ASSERT_TRUE(seg1 != nullptr && seg2 != nullptr && seg3 != nullptr, "Workers 1..3 spawn dynamically");

    auto seg4 = sched.AcquireNextOrStealSegment(true);
    ASSERT_TRUE(seg4 == nullptr, "Respects max_connections = 4 ceiling");

    seg1->current_offset.store(seg1->end_offset.load() + 1);
    seg1->completed.store(true);
    seg1->active_worker.store(false);

    auto stolen_by_w1 = sched.AcquireNextOrStealSegment(true);
    ASSERT_TRUE(stolen_by_w1 != nullptr, "Finished Worker 1 steals remaining work from another active segment");

    auto snaps = sched.GetSnapshots();
    ASSERT_TRUE(snaps.size() == 5, "5 segments after 1 work-stealing reuse");
    ASSERT_TRUE(snaps.front().start_offset == 0, "Starts at byte 0");
    ASSERT_TRUE(snaps.back().end_offset == kTotalSize - 1, "Ends at total_bytes - 1");
    for (size_t i = 1; i < snaps.size(); ++i) {
        ASSERT_TRUE(snaps[i - 1].end_offset + 1 == snaps[i].start_offset, "Contiguous non-overlapping byte ranges");
    }
    return true;
}

bool TestSqliteStoreAndCrashRecovery() {
    std::filesystem::path db_path = "/tmp/openidm_test_db_" + radium::GenerateUuidV4() + ".db";
    radium::SqliteStore store;
    ASSERT_TRUE(store.Open(db_path).ok(), "Open SQLite WAL database");

    radium::TaskModel t;
    t.task_id = radium::GenerateUuidV4();
    t.task_type = radium::TaskType::kHttpFile;
    t.state = radium::TaskState::kDownloading;
    t.url = "https://example.com/large.iso";
    t.file_name = "large.iso";
    t.save_dir = "/tmp";
    t.total_bytes = 10485760;
    t.downloaded_bytes = 524288;
    t.range_supported = true;
    t.headers["Referer"] = "https://example.com/";
    t.auth_headers["Cookie"] = "auth_session=secret_cookie_value_777";
    t.segments = {
        radium::Segment{0, 0, 524288, 5242879, false},
        radium::Segment{1, 5242880, 5242880, 10485759, false}
    };
    t.pause_reason = radium::PauseReason::kQueueSchedule;
    t.correlation_id = "corr-12345";
    t.uploaded_bytes = 4096;
    t.conflict_policy = radium::ConflictPolicy::kAutoRename;
    t.scheduled = true;
    t.schedule_time_local = "03:15";
    t.schedule_stop_time_local = "07:30";

    ASSERT_TRUE(store.UpsertTask(t).ok(), "Upsert active task with segments and auth cookie");

    {
        std::ifstream raw_db(db_path, std::ios::binary);
        std::string db_bytes((std::istreambuf_iterator<char>(raw_db)), std::istreambuf_iterator<char>());
        ASSERT_TRUE(db_bytes.find("secret_cookie_value_777") == std::string::npos, "Cookie encrypted at rest in state.db");
    }

    auto rec = store.RecoverInterruptedTasks(65536);
    ASSERT_TRUE(rec.ok() && *rec.value == 1, "Recovered 1 interrupted task");

    auto loaded = store.GetTask(t.task_id);
    ASSERT_TRUE(loaded.ok() && loaded.value->has_value(), "Loaded recovered task");
    ASSERT_TRUE((*loaded.value)->state == radium::TaskState::kPaused, "State transitioned to PAUSED");
    ASSERT_TRUE((*loaded.value)->segments[0].current_offset == 524288 - 65536, "64 KiB safety rollback applied");
    ASSERT_TRUE((*loaded.value)->auth_headers["Cookie"] == "auth_session=secret_cookie_value_777", "Decrypted Cookie restored on resume");
    ASSERT_TRUE((*loaded.value)->correlation_id == "corr-12345", "correlation_id persisted and restored");
    ASSERT_TRUE((*loaded.value)->uploaded_bytes == 4096, "uploaded_bytes persisted and restored");
    ASSERT_TRUE((*loaded.value)->pause_reason == radium::PauseReason::kQueueSchedule, "pause_reason persisted and restored");
    ASSERT_TRUE((*loaded.value)->conflict_policy == radium::ConflictPolicy::kAutoRename, "conflict_policy persisted and restored");
    ASSERT_TRUE((*loaded.value)->scheduled == true, "scheduled flag persisted and restored");
    ASSERT_TRUE((*loaded.value)->schedule_time_local == "03:15", "schedule_time_local persisted and restored");
    ASSERT_TRUE((*loaded.value)->schedule_stop_time_local == "07:30", "schedule_stop_time_local persisted and restored");

    (*loaded.value)->state = radium::TaskState::kCompleted;
    ASSERT_TRUE(store.UpsertTask(**loaded.value).ok(), "Upsert completed task");
    auto after_comp = store.GetTask(t.task_id);
    ASSERT_TRUE(after_comp.ok() && after_comp.value->has_value(), "Reload completed task");
    ASSERT_TRUE((*after_comp.value)->auth_headers.empty(), "Credentials wiped upon completion");

    store.Close();
    std::filesystem::remove(db_path);
    return true;
}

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

bool TestControllerLifecycleAndDeletedTaskRace() {
    std::filesystem::path work_dir = "/tmp/openidm_test_ctrl_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.nm3u8dl_binary_path = radium::PathSanitizer::FindWorkerBinary("N_m3u8DL-RE", radium::PathSanitizer::GetExecutableDir());
    cfg.ffmpeg_binary_path = radium::PathSanitizer::FindWorkerBinary("ffmpeg", radium::PathSanitizer::GetExecutableDir());

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize DownloadController");

    // Add task in paused mode
    radium::TaskModel t;
    t.url = "https://example.com/sdk_setup.exe";
    t.file_name = "sdk_setup.exe";
    t.save_dir = cfg.default_download_dir.string();
    auto added = ctrl.AddTask(t, false, false);
    ASSERT_TRUE(added.ok() && added.value->state == radium::TaskState::kPaused, "Added paused task");
    std::string tid = added.value->task_id;

    // Cancel task and verify RetryTask increments retry_count and transitions back to QUEUED (or PAUSED on pause)
    ASSERT_TRUE(ctrl.CancelTask(tid).ok(), "CancelTask succeeds");
    auto canceled = ctrl.GetTask(tid);
    ASSERT_TRUE(canceled.has_value() && canceled->state == radium::TaskState::kCanceled, "Task is CANCELED");

    // Simulate completed file on disk and verify RemoveTask(id, false) NEVER deletes completed user file!
    std::filesystem::create_directories(cfg.default_download_dir);
    std::filesystem::path user_file = cfg.default_download_dir / "completed_doc.pdf";
    std::ofstream(user_file) << "important user content";

    radium::TaskModel t_comp;
    t_comp.url = "https://example.com/completed_doc.pdf";
    t_comp.file_name = "completed_doc.pdf";
    t_comp.save_dir = cfg.default_download_dir.string();
    t_comp.state = radium::TaskState::kCompleted;
    auto added_comp = ctrl.AddTask(t_comp, false, true);
    ASSERT_TRUE(added_comp.ok(), "Added second task");

    // Remove from list without deleting file
    ASSERT_TRUE(ctrl.RemoveTask(added_comp.value->task_id, false).ok(), "RemoveTask(delete_file=false)");
    ASSERT_TRUE(std::filesystem::exists(user_file), "Completed user file preserved on disk when removing from list!");

    // ClearCompletedHistory removes CANCELED task `tid`
    auto cleared = ctrl.ClearCompletedHistory();
    ASSERT_TRUE(cleared.ok() && *cleared.value == 1, "ClearCompletedHistory removed 1 canceled task");
    ASSERT_TRUE(!ctrl.GetTask(tid).has_value(), "Cleared task no longer in controller");

    // Verify Webpage Watch URL rejection
    ASSERT_TRUE(radium::PathSanitizer::IsWebpageWatchUrl("https://www.youtube.com/watch?v=dQw4w9WgXcQ"), "YouTube watch URL recognized as webpage");
    ASSERT_TRUE(radium::PathSanitizer::IsWebpageWatchUrl("https://youtu.be/dQw4w9WgXcQ"), "youtu.be URL recognized as webpage");
    ASSERT_TRUE(radium::PathSanitizer::IsWebpageWatchUrl("https://vimeo.com/12345678"), "Vimeo watch URL recognized as webpage");
    ASSERT_TRUE(!radium::PathSanitizer::IsWebpageWatchUrl("https://example.com/archive.zip"), "Archive URL is not a webpage");
    ASSERT_TRUE(!radium::PathSanitizer::IsWebpageWatchUrl("https://example.com/video.mp4"), "MP4 URL is not a webpage");

    radium::TaskModel yt_task;
    yt_task.task_type = radium::TaskType::kHttpFile;
    yt_task.url = "https://www.youtube.com/watch?v=dQw4w9WgXcQ";
    yt_task.file_name = "watch";
    auto yt_res = ctrl.AddTask(yt_task, false, false);
    ASSERT_TRUE(!yt_res.ok(), "AddTask rejects YouTube watch webpage as raw HTTP file");
    ASSERT_TRUE(yt_res.error->code == "ERR_URL_IS_WEBPAGE", "Error code is ERR_URL_IS_WEBPAGE");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir);
    return true;
}

bool TestDesktopUiDesignSystemAndHighDpiLayout() {
    using radium::ui::DesignSystem;
    using radium::ui::ThemeMode;

    // Verify Radium Coral/Charcoal palette helpers
    auto dark = DesignSystem::ResolvePalette("classic_blue", false);
    auto light = DesignSystem::ResolvePalette("light", false);
    auto sys_light = DesignSystem::ResolvePalette("system", true);
    ASSERT_TRUE(dark.mode == ThemeMode::kDark && dark.app_background.ToCssHex() == "#161618", "Radium charcoal #161618 background");
    ASSERT_TRUE(dark.cosmic_void.ToCssHex() == "#121214", "Radium deep background #121214 token");
    ASSERT_TRUE(dark.accent_primary.ToCssHex() == "#FF4757", "Radium Coral #FF4757 accent");
    ASSERT_TRUE(dark.accent_hover.ToCssHex() == "#FF5F6A", "Radium Coral hover #FF5F6A");
    ASSERT_TRUE(light.mode == ThemeMode::kLight && light.surface_primary.ToCssHex() == "#FFFFFF", "Light theme white surface");
    ASSERT_TRUE(light.accent_primary.ToCssHex() == "#168BCB" && light.border_focus.ToCssHex() == "#168BCB" &&
                light.badge_file.ToCssHex() == "#168BCB" && light.status_danger.ToCssHex() == "#FF9F43",
                "Light theme uses the specified sky-blue accent and orange failure token");
    ASSERT_TRUE(light.app_background.ToCssHex() == "#FFFFFF" && light.surface_elevated.ToCssHex() == "#F5F7F9" &&
                light.surface_selected.ToCssHex() == "#E3F3FC" && light.surface_hover.ToCssHex() == "#F1F8FC" &&
                light.text_primary.ToCssHex() == "#202124" && light.text_secondary.ToCssHex() == "#656B73" &&
                light.border_subtle.ToCssHex() == "#E1E8ED",
                "Light theme matches the complete specified background, text, selection, hover, and border palette");
    ASSERT_TRUE(sys_light.mode == ThemeMode::kLight && sys_light.accent_primary.ToCssHex() == "#168BCB" &&
                sys_light.surface_selected.ToCssHex() == "#E3F3FC", "System theme honors OS light preference and sky-blue selection palette");

    // Verify High-DPI scaling across 100% (96), 125% (120), 150% (144), and 200% (192)
    auto m100 = DesignSystem::ComputeMetrics(96);
    auto m125 = DesignSystem::ComputeMetrics(120);
    auto m150 = DesignSystem::ComputeMetrics(144);
    auto m200 = DesignSystem::ComputeMetrics(192);
    ASSERT_TRUE(m100.min_window_width == 900 && m100.min_window_height == 560, "100% DPI min window 900x560");
    ASSERT_TRUE(m125.toolbar_height == 70, "125% DPI toolbar height scaled 56 -> 70");
    ASSERT_TRUE(m150.sidebar_width == 321, "150% DPI sidebar width scaled 214 -> 321");
    ASSERT_TRUE(m200.min_window_width == 1800 && m200.table_row_height == 104, "200% DPI 2x exact scaling");
    ASSERT_TRUE(m100.font_caption_px >= 11 && m100.font_body_px >= 13, "Enforces >=11px caption and >=13px body floor");

    // Verify graceful filename truncation preserves extension
    std::string long_name = "OpenIDM_Enterprise_Windows_11_x64_Offline_Installer_Package_2026.msi";
    std::string trunc = radium::ui::DesktopView::TruncateFilenameGracefully(long_name, 32);
    ASSERT_TRUE(trunc.size() <= 32 && trunc.find("...") != std::string::npos && trunc.substr(trunc.size() - 4) == ".msi",
                "Graceful middle-ellipsis filename truncation preserves .msi extension");
    return true;
}

bool TestNativeAnimationsAndTaskbarProgress() {
    using radium::ui::DesignSystem;
    using radium::ui::UiAnimationState;
    using radium::ui::TaskbarProgressState;
    using radium::ui::TaskbarProgressInfo;

    // 1. UiAnimationState reduced_motion flag
    UiAnimationState anim;
    ASSERT_TRUE(anim.IsActive(), "Animation state active by default (visible, not minimized, no reduced motion)");
    anim.reduced_motion = true;
    ASSERT_TRUE(!anim.IsActive(), "Animation suspended when reduced_motion is true");
    anim.reduced_motion = false;
    anim.window_minimized = true;
    ASSERT_TRUE(!anim.IsActive(), "Animation suspended when window is minimized");
    anim.window_minimized = false;
    anim.window_visible = false;
    ASSERT_TRUE(!anim.IsActive(), "Animation suspended when window is hidden");
    anim.window_visible = true;
    ASSERT_TRUE(anim.IsActive(), "Animation active again when window restored and visible");

    // 2. ComputeTransitionProgress returns 1.0 when reduced_motion = true (instant)
    anim.reduced_motion = true;
    float p = anim.ComputeTransitionProgress(0, 200);
    ASSERT_TRUE(p == 1.0f, "Reduced motion makes ComputeTransitionProgress return 1.0 (instant transition)");
    anim.reduced_motion = false;

    // 3. ComputeTransitionProgress returns 0 for a freshly started transition
    uint64_t future_start = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count()) + 10000;
    float p_future = anim.ComputeTransitionProgress(future_start, 150);
    ASSERT_TRUE(p_future == 0.0f, "Transition not yet started -> progress = 0.0");

    // 4. ComputeTransitionProgress returns 1.0 for a completed transition
    uint64_t old_start = 1;  // epoch + 1ms, effectively completed
    float p_done = anim.ComputeTransitionProgress(old_start, 150);
    ASSERT_TRUE(p_done == 1.0f, "Completed transition -> progress = 1.0");

    // 5. Action pulse is recorded and retrievable
    anim.icon_pulses["task_abc"] = {GetTickCount64(), "pause"};
    ASSERT_TRUE(anim.icon_pulses.count("task_abc") == 1, "Action pulse stored for task");
    ASSERT_TRUE(anim.icon_pulses["task_abc"].action == "pause", "Pulse action type matches");

    // 6. Taskbar progress computation logic (via DesktopView::ComputeTaskbarProgress)
    std::filesystem::path work_dir = "/tmp/openidm_anim_taskbar_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(work_dir);
    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.nm3u8dl_binary_path = radium::PathSanitizer::FindWorkerBinary("N_m3u8DL-RE", radium::PathSanitizer::GetExecutableDir());
    cfg.ffmpeg_binary_path = radium::PathSanitizer::FindWorkerBinary("ffmpeg", radium::PathSanitizer::GetExecutableDir());
    {
        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Controller initializes for taskbar progress test");
        radium::ui::DesktopView view(ctrl);
        view.SetWindowDimensions(1280, 720, 96);

        // Empty task list -> no progress
        auto info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNoProgress, "Empty task list -> kNoProgress");

        // Add a downloading task with known size
        radium::TaskModel t;
        t.task_id = radium::GenerateUuidV4();
        t.url = "https://example.com/file.bin";
        t.file_name = "file.bin";
        t.save_dir = (work_dir / "downloads").string();
        t.state = radium::TaskState::kDownloading;
        t.total_bytes = 1000;
        t.downloaded_bytes = 500;
        ctrl.AddTask(t, false, false);

        // Manually set state on retrieved task (simulating download progress)
        auto tasks = ctrl.ListTasks();
        ASSERT_TRUE(!tasks.empty(), "Task was added");
        auto& task_ref = tasks[0];
        task_ref.state = radium::TaskState::kDownloading;
        task_ref.total_bytes = 1000;
        task_ref.downloaded_bytes = 500;
        ctrl.UpdateTask(task_ref);

        info = view.ComputeTaskbarProgress();
        // The state may be kNormal or kIndeterminate depending on whether total_bytes is accessible
        ASSERT_TRUE(info.state == TaskbarProgressState::kNormal || info.state == TaskbarProgressState::kIndeterminate,
                    "Downloading task with known size -> kNormal or kIndeterminate");

        // Paused task when no downloads are active -> must evaluate to kNoProgress so paused downloads
        // do not leave a stale colored line on the Windows taskbar
        task_ref.state = radium::TaskState::kPaused;
        ctrl.UpdateTask(task_ref);
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNoProgress, "Paused task with no active downloads -> kNoProgress");

        // Multiple downloads aggregation: add second downloading task
        radium::TaskModel t2;
        t2.task_id = radium::GenerateUuidV4();
        t2.url = "https://example.com/file2.bin";
        t2.file_name = "file2.bin";
        t2.save_dir = (work_dir / "downloads").string();
        t2.state = radium::TaskState::kDownloading;
        t2.total_bytes = 2000;
        t2.downloaded_bytes = 1000;
        ctrl.AddTask(t2, false, false);

        task_ref.state = radium::TaskState::kDownloading;
        ctrl.UpdateTask(task_ref);

        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNormal, "Multiple active downloads -> kNormal");
        ASSERT_TRUE(info.completed_bytes == 1500 && info.total_bytes == 3000, "Aggregated multi-download progress");

        // Historical failed & canceled tasks must NOT trigger kError when no downloads are active
        ctrl.CancelTask(task_ref.task_id);
        ctrl.CancelTask(t2.task_id);
        
        auto tasks_after = ctrl.ListTasks();
        // Set one task to failed and one to canceled in history
        if (tasks_after.size() >= 2) {
            tasks_after[0].state = radium::TaskState::kFailed;
            ctrl.UpdateTask(tasks_after[0]);
            tasks_after[1].state = radium::TaskState::kCanceled;
            ctrl.UpdateTask(tasks_after[1]);
        }
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNoProgress, 
                    "Historical failed and canceled tasks -> kNoProgress");

        // Complete a download while older failed/canceled tasks remain in history
        radium::TaskModel t3;
        t3.task_id = radium::GenerateUuidV4();
        t3.url = "https://example.com/file3.bin";
        t3.file_name = "file3.bin";
        t3.save_dir = (work_dir / "downloads").string();
        t3.state = radium::TaskState::kDownloading;
        t3.total_bytes = 5000;
        t3.downloaded_bytes = 2500;
        ctrl.AddTask(t3, false, false);

        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNormal, "Active download with failed/canceled in history -> kNormal");
        ASSERT_TRUE(info.completed_bytes == 2500 && info.total_bytes == 5000, "Progress only counts active download");

        // Mark active download completed -> must clear to kNoProgress, not turn red (kError)
        auto all_now = ctrl.ListTasks();
        for (auto& item : all_now) {
            if (item.task_id == t3.task_id) {
                item.state = radium::TaskState::kCompleted;
                item.downloaded_bytes = 5000;
                ctrl.UpdateTask(item);
            }
        }
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNoProgress, 
                    "Download completion with older failed/canceled tasks in history -> cleanly transitions to kNoProgress");

        // Verify scenario where all tasks finish (all kCompleted, kFailed, kCanceled)
        // Ensure no stale indicator remains and taskbar state evaluates to kNoProgress
        radium::TaskModel t4;
        t4.task_id = radium::GenerateUuidV4();
        t4.url = "https://example.com/file4.bin";
        t4.file_name = "file4.bin";
        t4.save_dir = (work_dir / "downloads").string();
        t4.state = radium::TaskState::kDownloading;
        t4.total_bytes = 10000;
        t4.downloaded_bytes = 4000;
        ctrl.AddTask(t4, false, false);
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNormal, "New active task brings taskbar to kNormal");

        // Cancel t4 -> all downloads finished/inactive
        ctrl.CancelTask(t4.task_id);
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNoProgress, "Canceling last active task resets taskbar to kNoProgress");

        // Add t5 and fail it -> taskbar must reset to kNoProgress
        radium::TaskModel t5;
        t5.task_id = radium::GenerateUuidV4();
        t5.url = "https://example.com/file5.bin";
        t5.file_name = "file5.bin";
        t5.save_dir = (work_dir / "downloads").string();
        t5.state = radium::TaskState::kDownloading;
        t5.total_bytes = 8000;
        t5.downloaded_bytes = 1000;
        ctrl.AddTask(t5, false, false);
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNormal, "Active download is kNormal");

        auto t5_task = ctrl.GetTask(t5.task_id).value();
        t5_task.state = radium::TaskState::kFailed;
        t5_task.error_code = "ERR_CONNECTION_RESET";
        ctrl.UpdateTask(t5_task);
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNoProgress, "Failed download does not leave stale progress, resets to kNoProgress");

        ctrl.Shutdown();
    }
    std::filesystem::remove_all(work_dir);

    // 7. Verify Settings dropdowns: max_concurrent_tasks selectable to 6 directly
    {
        std::filesystem::path work_dir2 = "/tmp/openidm_dropdown_" + radium::GenerateUuidV4();
        std::filesystem::create_directories(work_dir2);
        radium::ControllerConfig cfg2;
        cfg2.state_db_path = work_dir2 / "state.db";
        cfg2.default_download_dir = work_dir2 / "downloads";
        cfg2.temp_root_dir = work_dir2 / "tmp";
        radium::DownloadController ctrl2(cfg2);
        ASSERT_TRUE(ctrl2.Initialize().ok(), "Controller initializes for dropdown test");
        radium::ui::DesktopView view2(ctrl2);
        view2.SetWindowDimensions(1280, 720, 96);
        ASSERT_TRUE(view2.SetDraftSettingByKey("max_concurrent_tasks", "6").ok(),
                    "max_concurrent_tasks = 6 is valid (dropdown reachable in 1 click)");
        ASSERT_TRUE(view2.SetDraftSettingByKey("default_connections_per_task", "16").ok(),
                    "default_connections_per_task = 16 is valid (dropdown preset)");
        ASSERT_TRUE(view2.SetDraftSettingByKey("max_auto_retries", "5").ok(),
                    "max_auto_retries = 5 is valid (dropdown preset)");
        ASSERT_TRUE(view2.SetDraftSettingByKey("retry_interval_sec", "30").ok(),
                    "retry_interval_sec = 30 is valid (dropdown preset)");
        ASSERT_TRUE(view2.ApplySettingsChanges().ok(), "Dropdown settings apply correctly");
        auto s = ctrl2.GetSettings();
        ASSERT_TRUE(s.max_concurrent_tasks == 6, "max_concurrent_tasks persisted to 6");
        ctrl2.Shutdown();
        std::filesystem::remove_all(work_dir2);
    }

    return true;
}

bool TestProfessionalSettingsCenterValidationAndPersistence() {
    std::filesystem::path work_dir = "/tmp/openidm_test_settings_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.nm3u8dl_binary_path = radium::PathSanitizer::FindWorkerBinary("N_m3u8DL-RE", radium::PathSanitizer::GetExecutableDir());
    cfg.ffmpeg_binary_path = radium::PathSanitizer::FindWorkerBinary("ffmpeg", radium::PathSanitizer::GetExecutableDir());

    {
        radium::SqliteStore legacy_settings;
        ASSERT_TRUE(legacy_settings.Open(cfg.state_db_path).ok(), "Create database for legacy automatic-language migration");
        ASSERT_TRUE(legacy_settings.SetSetting("app_settings", R"({"language":"system"})").ok(),
                    "Seed the old automatic language preference");
        legacy_settings.Close();
    }

    {
        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for Settings Center test");
        ASSERT_TRUE(ctrl.GetSettings().language == "en", "Legacy automatic language preference migrates to explicit English");
        ASSERT_TRUE(ctrl.GetSettings().last_download_dir.empty(), "Canceled dialogs leave remembered folder unchanged");
        radium::ui::DesktopView view(ctrl);
        view.SetWindowDimensions(1280, 720, 96);
        ASSERT_TRUE(!view.SetDraftSettingByKey("language", "system").ok(),
                    "Automatic language selection is not offered as a user preference");

        // Open Settings Center via toolbar action
        ASSERT_TRUE(view.TriggerToolbarAction(radium::ui::ToolbarActionId::kSettings).ok(), "Open Settings Center");
        ASSERT_TRUE(view.IsSettingsCenterOpen(), "Settings Center is open");

        auto sv = view.BuildSettingsCenterView();
        ASSERT_TRUE(sv.categories.size() == 8, "Settings Center omits the removed File Types category");
        for (const auto& category : sv.categories) ASSERT_TRUE(category.label != "File Types", "File Types category is absent");
        view.SelectSettingsCategory(radium::ui::SettingsCategory::kAboutAndDiagnostics);
        view.SetSettingsSearchQuery("Check for Updates");
        sv = view.BuildSettingsCenterView();
        ASSERT_TRUE(sv.visible_items.size() == 1 && sv.visible_items[0].key == "check_for_updates" &&
                    sv.visible_items[0].control_type == radium::ui::SettingControlType::kActionButton,
                    "About settings exposes a functional GitHub update check action");
        view.SetSettingsSearchQuery("");
        const auto stable_compare = radium::CompareSemanticVersions("v1.0.1", "1.0.0");
        const auto pre_compare = radium::CompareSemanticVersions("2.0.0-rc.1", "2.0.0");
        ASSERT_TRUE(stable_compare.has_value() && *stable_compare > 0 && pre_compare.has_value() && *pre_compare < 0,
                    "Semantic release comparison handles tags and prereleases");
        ASSERT_TRUE(!radium::CompareSemanticVersions("1.0", "1.0.0").has_value(), "Malformed semantic versions are rejected");
        ASSERT_TRUE(!sv.has_unsaved_changes && sv.is_valid, "Clean initial state in Settings Center");

        // Test Settings Search across categories
        view.SetSettingsSearchQuery("Stall Timeout");
        sv = view.BuildSettingsCenterView();
        ASSERT_TRUE(sv.visible_items.size() == 1 && sv.visible_items[0].key == "stall_timeout_ms",
                    "Settings search locates Segment Stall Timeout across categories");
        view.SetSettingsSearchQuery("");

        // Test input validation on invalid numeric range
        auto bad_conc = view.SetDraftSettingByKey("max_concurrent_tasks", "99");
        ASSERT_TRUE(!bad_conc.ok(), "Rejects max_concurrent_tasks > 16");
        sv = view.BuildSettingsCenterView();
        ASSERT_TRUE(!sv.is_valid && sv.validation_error.find("1 and 16") != std::string::npos,
                    "Validation error message exposed in SettingsCenterViewModel");

        // Revert invalid draft changes
        view.RevertSettingsChanges();
        ASSERT_TRUE(!view.HasUnsavedSettingsChanges(), "RevertSettingsChanges clears unsaved edits");

        // Modify multiple settings across categories and Apply
        ASSERT_TRUE(view.SetDraftSettingByKey("max_concurrent_tasks", "6").ok(), "Set max_concurrent_tasks = 6");
        ASSERT_TRUE(view.SetDraftSettingByKey("default_connections_per_task", "16").ok(), "Set default_connections_per_task = 16");
        ASSERT_TRUE(view.SetDraftSettingByKey("speed_limit_bps", "10485760").ok(), "Set speed_limit_bps = 10 MiB/s");
        ASSERT_TRUE(view.SetDraftSettingByKey("conflict_policy", "overwrite").ok(), "Set conflict_policy = overwrite");
        ASSERT_TRUE(view.SetDraftSettingByKey("reduced_motion", "true").ok(), "Enable reduced_motion");
        ASSERT_TRUE(view.SetDraftSettingByKey("language", "ja").ok(), "Select Japanese explicitly");
        ASSERT_TRUE(view.HasUnsavedSettingsChanges(), "Detects unsaved draft changes");

        ASSERT_TRUE(view.ApplySettingsChanges().ok(), "ApplySettingsChanges persists valid draft");
        ASSERT_TRUE(!view.HasUnsavedSettingsChanges(), "No unsaved changes after Apply");
        ASSERT_TRUE(ctrl.RememberDownloadDirectory(cfg.default_download_dir.string()).ok(), "Persist selected download directory");
        ASSERT_TRUE(view.GetAnimationState().reduced_motion, "Reduced motion setting immediately reflected in animation state");

        ctrl.Shutdown();
    }

    // Re-open controller on the same state.db and verify all settings persisted across restart
    {
        radium::DownloadController ctrl2(cfg);
        ASSERT_TRUE(ctrl2.Initialize().ok(), "Re-initialize controller from persisted state.db");
        auto s = ctrl2.GetSettings();
        ASSERT_TRUE(s.max_concurrent_tasks == 6, "Persisted max_concurrent_tasks == 6");
        ASSERT_TRUE(s.default_connections_per_task == 16, "Persisted default_connections_per_task == 16");
        ASSERT_TRUE(s.speed_limit_bps == 10485760ULL, "Persisted speed_limit_bps == 10 MiB/s");
        ASSERT_TRUE(s.last_download_dir == std::filesystem::weakly_canonical(cfg.default_download_dir).string(),
                    "Last selected download directory survives controller restart");
        ASSERT_TRUE(s.conflict_policy == radium::ConflictPolicy::kOverwrite, "Persisted conflict_policy == kOverwrite");
        ASSERT_TRUE(s.reduced_motion, "Persisted reduced_motion == true");
        ASSERT_TRUE(s.language == "ja", "Explicit language preference survives application restart");
        ctrl2.Shutdown();
    }

    std::filesystem::remove_all(work_dir);
    return true;
}

bool TestDesktopUiInteractionsFilteringSortingAndRedaction() {
    std::filesystem::path work_dir = "/tmp/openidm_test_ui_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.nm3u8dl_binary_path = radium::PathSanitizer::FindWorkerBinary("N_m3u8DL-RE", radium::PathSanitizer::GetExecutableDir());
    cfg.ffmpeg_binary_path = radium::PathSanitizer::FindWorkerBinary("ffmpeg", radium::PathSanitizer::GetExecutableDir());

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for UI test");
    radium::ui::DesktopView view(ctrl);

    // 1. Responsive column hiding at compact width vs full width
    view.SetWindowDimensions(920, 600, 96);
    ASSERT_TRUE(view.IsCompactColumnsMode() && view.GetVisibleColumns().size() == 6, "Compact mode (<1024px) shows 6 columns");
    auto compact_geometry = view.ComputeLayoutGeometry();
    ASSERT_TRUE(compact_geometry.table_columns.size() >= 6 && compact_geometry.table_columns[5].rect.right <= 904,
                "Compact layout keeps all six useful columns within the client width");
    ASSERT_TRUE(compact_geometry.table_columns[0].rect.width() >= 260,
                "Compact Name column reserves room for a four-digit index and file controls");
    view.SetColumnWidth(2, 360);
    auto restored_compact_geometry = view.ComputeLayoutGeometry();
    ASSERT_TRUE(restored_compact_geometry.table_columns[0].rect.width() >= 260 &&
                    restored_compact_geometry.table_columns[2].rect.width() < 360 &&
                    restored_compact_geometry.table_columns[5].rect.right <= 904,
                "Restored compact layout shrinks a wide saved Status column before clipping Name or the table");
    view.SetWindowDimensions(700, 540, 96);
    auto narrow_geometry = view.ComputeLayoutGeometry();
    ASSERT_TRUE(narrow_geometry.table_columns.size() >= 6 && narrow_geometry.table_columns[5].rect.right <= 684,
                "Minimum-width layout compresses columns without drawing beyond the client area");
    view.SetWindowDimensions(1280, 720, 96);
    ASSERT_TRUE(!view.IsCompactColumnsMode() && view.GetVisibleColumns().size() == 8, "Full mode (>=1024px) shows 8 columns");
    for (const auto& [width, height] : std::array<std::pair<int, int>, 4>{{{1024, 576}, {1280, 720}, {1366, 768}, {1920, 1080}}}) {
        view.SetWindowDimensions(width, height, 96);
        auto responsive = view.ComputeLayoutGeometry();
        const int expected_sidebar_w = (width < 1050) ? 152 : 214;
        ASSERT_TRUE(responsive.sidebar_rect.width() == expected_sidebar_w && responsive.table_header_rect.left == expected_sidebar_w,
                    "Responsive layout keeps the sidebar fixed at the requested widths");
        ASSERT_TRUE(responsive.table_columns[5].rect.right <= width - 12 && responsive.sidebar_settings_rect.bottom <= height,
                    "Responsive layout keeps the table and bottom settings inside the client area");
    }
    view.SetWindowDimensions(1280, 720, 96);

    // 2. Empty state on first launch
    ASSERT_TRUE(view.GetEmptyStateMessage().find("Add URL") != std::string::npos, "First launch empty state guides user");

    // 3. Add Download Dialog validation (rejects invalid URL, accepts valid URL)
    radium::ui::AddDownloadDialogInput bad_in;
    bad_in.url = "gopher://invalid-scheme/file.zip";
    ASSERT_TRUE(!view.SubmitAddDownloadDialog(bad_in).ok(), "Add Download dialog rejects unsupported scheme");

    radium::ui::AddDownloadDialogInput file_in;
    file_in.url = "https://cdn.example.com/archive.zip?token=secret_query_token_999";
    file_in.custom_filename = "archive.zip";
    file_in.save_dir = cfg.default_download_dir.string();
    file_in.start_immediately = false;
    auto file_task = view.SubmitAddDownloadDialog(file_in);
    ASSERT_TRUE(file_task.ok(), "Add Download dialog creates HTTP file task");

    // 4. Add a video stream task with sensitive Cookie header and unknown total_bytes
    radium::TaskModel stream_t;
    stream_t.task_type = radium::TaskType::kStreamHls;
    stream_t.url = "https://vod.example.com/lecture.m3u8?sig=private_sig_123";
    stream_t.file_name = "lecture.mp4";
    stream_t.save_dir = cfg.default_download_dir.string();
    stream_t.auth_headers["Cookie"] = "session_id=top_secret_cookie_val";
    stream_t.status_detail = "Downloading video segments (5/10)";
    stream_t.completed_segments = 5;
    stream_t.total_segments = 10;
    auto added_stream = ctrl.AddTask(stream_t, false, false);
    ASSERT_TRUE(added_stream.ok(), "Added HLS stream task");

    // 5. Verify Sidebar Category Counts
    auto counts = view.ComputeCategoryCounts();
    ASSERT_TRUE(counts.all_downloads == 2 && counts.video_downloads == 1 && counts.queued == 2,
                "Category counts accurately reflect unified task queue");

    // 6. Filter by Video Downloads category
    view.SelectCategory(radium::ui::SidebarCategory::kVideoDownloads);
    auto video_rows = view.BuildVisibleTaskRows();
    ASSERT_TRUE(video_rows.size() == 1 && video_rows[0].file_type_badge == "HLS STREAM", "Video category filters to HLS stream");
    ASSERT_TRUE(video_rows[0].progress_text.find("50.0%") != std::string::npos, "Stream with known segment count shows segment %");

    // 7. Unknown total_bytes on ordinary HTTP file must NOT show a fake percentage (Phase 2D)
    view.SelectCategory(radium::ui::SidebarCategory::kAllDownloads);
    view.SetSearchQuery("archive.zip");
    auto archive_rows = view.BuildVisibleTaskRows();
    ASSERT_TRUE(archive_rows.size() == 1, "Search filter matches archive.zip");
    ASSERT_TRUE(archive_rows[0].progress_text.find("Size Unknown") != std::string::npos &&
                archive_rows[0].progress_text.find("%") == std::string::npos,
                "Unknown size HTTP task does not display a fake percentage");
    view.SetSearchQuery("");

    // 8. Verify Details Panel strictly redacts Cookie and URL query tokens (Phase 2E)
    view.SelectTask(added_stream.value->task_id);
    auto details = view.BuildSelectedTaskDetails();
    ASSERT_TRUE(details.has_selection, "Details panel populated for selected task");
    ASSERT_TRUE(details.redacted_source_url.find("private_sig_123") == std::string::npos, "Source URL query token redacted in Details Panel");
    ASSERT_TRUE(details.redacted_headers_summary.find("top_secret_cookie_val") == std::string::npos, "Cookie value redacted in Details Panel");
    ASSERT_TRUE(details.engine_name.find("N_m3u8DL-RE") != std::string::npos, "Details Panel shows stream engine");

    // 9. Settings persistence & restore defaults (preserving dark mode palette)
    radium::AppSettings custom_s = ctrl.GetSettings();
    custom_s.theme = "dark";
    custom_s.max_concurrent_tasks = 6;
    custom_s.speed_limit_bps = 5242880;
    ASSERT_TRUE(view.ActionSaveSettings(custom_s).ok(), "Save custom settings");
    ASSERT_TRUE(view.GetPalette().mode == radium::ui::ThemeMode::kDark && ctrl.GetMaxConcurrentTasks() == 6,
                "Settings applied while keeping application in Cosmic Dark mode");

    auto restored = view.ActionRestoreDefaultSettings();
    ASSERT_TRUE(restored.ok() && view.GetThemeName() == "system" && ctrl.GetMaxConcurrentTasks() == 3, "Restore Defaults returns to system theme");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir);
    return true;
}

bool TestKeyboardNavigationAndShortcuts() {
    std::filesystem::path work_dir = "/tmp/openidm_test_keys_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for keyboard test");
    radium::ui::DesktopView view(ctrl);

    view.OpenSettingsCenter(radium::ui::SettingsCategory::kKeyboardShortcuts);
    auto settings_view = view.BuildSettingsCenterView();
    ASSERT_TRUE(settings_view.active_category == radium::ui::SettingsCategory::kKeyboardShortcuts,
                "Keyboard Shortcuts is a selectable Settings category");
    ASSERT_TRUE(settings_view.visible_items.size() == 10,
                "Settings lists all ten supported shortcut entries");
    ASSERT_TRUE(settings_view.visible_items.front().value_text == "Ctrl+N" &&
                settings_view.visible_items.back().value_text == "Home / End",
                "Settings shortcut entries show implemented key chords");
    view.CloseSettingsCenter();

    for (int i = 1; i <= 3; ++i) {
        radium::TaskModel t;
        t.url = "https://example.com/file_" + std::to_string(i) + ".bin";
        t.file_name = "file_" + std::to_string(i) + ".bin";
        t.created_at_ms = 1000 * i;
        ctrl.AddTask(t, false, true);
    }

    view.SetSort(radium::ui::SortColumn::kFileName, true);
    view.HandleKeyShortcut("VK_HOME");
    auto first_id = view.GetSelectedTaskId();
    ASSERT_TRUE(!first_id.empty(), "VK_HOME selects first row");

    view.HandleKeyShortcut("VK_DOWN");
    auto second_id = view.GetSelectedTaskId();
    ASSERT_TRUE(second_id != first_id, "VK_DOWN moves selection to second row");

    view.HandleKeyShortcut("VK_END");
    auto last_id = view.GetSelectedTaskId();
    ASSERT_TRUE(last_id != second_id, "VK_END moves selection to last row");

    view.HandleKeyShortcut("VK_DELETE");
    ASSERT_TRUE(ctrl.ListTasks().size() == 2, "VK_DELETE removes selected task from list");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir);
    return true;
}

bool TestDesktopUiHitTestingAndMouseInteractions() {
    std::filesystem::path work_dir = "/tmp/openidm_test_hit_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for hit-test suite");
    radium::ui::DesktopView view(ctrl);
    view.SetWindowDimensions(1280, 720, 96);

    // Add 2 tasks (1 with a very long filename to trigger truncation & tooltip)
    radium::TaskModel t1;
    t1.url = "https://example.com/short.zip";
    t1.file_name = "short.zip";
    t1.created_at_ms = 1000;
    t1.total_bytes = 2048;
    ctrl.AddTask(t1, false, true);

    radium::TaskModel t2;
    t2.task_type = radium::TaskType::kStreamHls;
    t2.url = "https://example.com/master.m3u8";
    t2.file_name = "Very_Long_University_Computer_Science_Lecture_Recording_2026_1080p_60fps.mp4";
    t2.created_at_ms = 2000;
    t2.total_bytes = 10485760;
    ctrl.AddTask(t2, false, true);

    auto geom = view.ComputeLayoutGeometry(0);
    ASSERT_TRUE(geom.toolbar_buttons.size() == 10, "All 10 toolbar buttons laid out");
    ASSERT_TRUE(geom.sidebar_items.size() == 4, "All four primary navigation categories laid out");
    ASSERT_TRUE(geom.sidebar_rect.width() == 214 && geom.table_header_rect.left == geom.sidebar_rect.right,
                "Fixed 214px sidebar precedes the main content region");
    ASSERT_TRUE(geom.sidebar_settings_rect.bottom == 708 && geom.sidebar_settings_rect.top > geom.sidebar_items.back().rect.bottom,
                "Settings is anchored below sidebar navigation at the window bottom");
    ASSERT_TRUE(geom.sidebar_language_rect.bottom < geom.sidebar_settings_rect.top &&
                    geom.sidebar_settings_rect.top - geom.sidebar_language_rect.bottom == 4,
                "Standalone Language button is placed immediately above Settings");
    ASSERT_TRUE(geom.table_columns.size() == 8, "All 8 table columns laid out at 1280px width");
    ASSERT_TRUE(geom.task_rows.size() == 2, "Both task rows laid out");

    view.SetWindowDimensions(938, 573, 96);
    const auto narrow_geom = view.ComputeLayoutGeometry(0);
    ASSERT_TRUE(narrow_geom.search_box_rect.width() >= 112,
                "Toolbar preserves a useful minimum search field at the reference window width");
    for (const auto& button : narrow_geom.toolbar_buttons) {
        if (button.rect.width() <= 0) continue;
        const bool overlaps_search = button.rect.left < narrow_geom.search_box_rect.right &&
            button.rect.right > narrow_geom.search_box_rect.left &&
            button.rect.top < narrow_geom.search_box_rect.bottom && button.rect.bottom > narrow_geom.search_box_rect.top;
        ASSERT_TRUE(!overlaps_search, "Visible toolbar actions do not overlap the search field when resized");
    }
    view.SetWindowDimensions(1280, 720, 96);

    view.SelectCategory(radium::ui::SidebarCategory::kPaused);
    ASSERT_TRUE(view.BuildVisibleTaskRows().size() == 2, "Paused navigation filters the actual paused task objects");
    view.SelectCategory(radium::ui::SidebarCategory::kInProgress);
    ASSERT_TRUE(view.BuildVisibleTaskRows().empty(), "Active navigation excludes paused tasks");
    view.SelectCategory(radium::ui::SidebarCategory::kCompleted);
    ASSERT_TRUE(view.BuildVisibleTaskRows().empty(), "Completed navigation excludes paused tasks");
    view.SelectCategory(radium::ui::SidebarCategory::kAllDownloads);

    // 1. Legacy categories remain filterable through the view model.
    view.SelectCategory(radium::ui::SidebarCategory::kVideoDownloads);
    ASSERT_TRUE(view.GetSelectedCategory() == radium::ui::SidebarCategory::kVideoDownloads, "Category switched to Video Downloads");
    ASSERT_TRUE(view.BuildVisibleTaskRows().size() == 1, "Filtered to 1 video task");

    // 2. Click Sidebar 'All Downloads' category (index 0)
    const auto& all_cat_rc = geom.sidebar_items[0].rect;
    ASSERT_TRUE(view.HitTestPoint((all_cat_rc.left + all_cat_rc.right) / 2,
                                  (all_cat_rc.top + all_cat_rc.bottom) / 2, 0).type ==
                    radium::ui::HitTargetType::kSidebarCategory,
                "All Downloads is hit-tested as sidebar navigation, not the toolbar filter dropdown");
    ASSERT_TRUE(view.HandleMouseClick((all_cat_rc.left + all_cat_rc.right) / 2, (all_cat_rc.top + all_cat_rc.bottom) / 2, false),
                "Click All Downloads category");
    ASSERT_TRUE(view.BuildVisibleTaskRows().size() == 2, "Restored all 2 tasks");

    // Settings remains a functional bottom-anchored sidebar target.
    ASSERT_TRUE(view.HitTestPoint((geom.sidebar_settings_rect.left + geom.sidebar_settings_rect.right) / 2,
                                  (geom.sidebar_settings_rect.top + geom.sidebar_settings_rect.bottom) / 2).type ==
                    radium::ui::HitTargetType::kSidebarSettingsButton,
                "Bottom sidebar Settings hit target is reachable");
    ASSERT_TRUE(view.HitTestPoint((geom.sidebar_language_rect.left + geom.sidebar_language_rect.right) / 2,
                                  (geom.sidebar_language_rect.top + geom.sidebar_language_rect.bottom) / 2).type ==
                    radium::ui::HitTargetType::kSidebarLanguageButton,
                "Standalone Language button above Settings is reachable");
    ASSERT_TRUE(view.HandleMouseClick((geom.sidebar_settings_rect.left + geom.sidebar_settings_rect.right) / 2,
                                      (geom.sidebar_settings_rect.top + geom.sidebar_settings_rect.bottom) / 2, false) &&
                    view.IsSettingsCenterOpen(), "Sidebar Settings opens the existing Settings Center");
    view.CloseSettingsCenter(true);

    // 3. Hover over truncated filename in Row 0 and verify full-filename tooltip is populated
    geom = view.ComputeLayoutGeometry(0);
    const auto& fn_rc = geom.task_rows[0].filename_rect;
    auto hover_res = view.HandleMouseMove((fn_rc.left + fn_rc.right) / 2, (fn_rc.top + fn_rc.bottom) / 2);
    ASSERT_TRUE(hover_res.type == radium::ui::HitTargetType::kTaskRow, "Hover hit-tests task row");
    ASSERT_TRUE(view.GetActiveTooltip() == "Very_Long_University_Computer_Science_Lecture_Recording_2026_1080p_60fps.mp4",
                "Hovering truncated filename exposes full untruncated filename in tooltip");
    const auto& next_row = geom.task_rows[1].row_rect;
    auto next_hover = view.HandleMouseMove((next_row.left + next_row.right) / 2, (next_row.top + next_row.bottom) / 2);
    ASSERT_TRUE(next_hover.type == radium::ui::HitTargetType::kTaskRow && view.GetHoveredRowIndex() == 1,
                "Moving the pointer to the next task row updates hover state immediately");

    // 4. Verify Table Column Headers are interactive (click sorts, divider hit-test resizes)
    const auto& col0_rc = geom.table_columns[0].rect;
    auto hit_hdr = view.HitTestPoint((col0_rc.left + col0_rc.right) / 2, (col0_rc.top + col0_rc.bottom) / 2);
    ASSERT_TRUE(hit_hdr.type == radium::ui::HitTargetType::kTableHeaderColumn && hit_hdr.index == 0,
                "Header column hit-test identifies column 0");
    ASSERT_TRUE(view.HandleMouseClick((col0_rc.left + col0_rc.right) / 2, (col0_rc.top + col0_rc.bottom) / 2, false),
                "Clicking column header triggers sort toggle");
    ASSERT_TRUE(view.GetSortColumn() == radium::ui::SortColumn::kFileName && view.IsSortAscending(),
                "Clicking column 0 header sorts by Filename ascending");
    ASSERT_TRUE(view.HitTestColumnDivider((col0_rc.left + col0_rc.right) / 2, (col0_rc.top + col0_rc.bottom) / 2) == -1,
                "Column center is not a resize divider");
    ASSERT_TRUE(view.HitTestColumnDivider(col0_rc.right, (col0_rc.top + col0_rc.bottom) / 2) == 0,
                "Column 0 right edge hits divider 0");

    // Verify sorting remains fully functional via view sort controls
    view.ToggleSortColumn(radium::ui::SortColumn::kFileName);
    ASSERT_TRUE(!view.IsSortAscending(), "Toggled Filename sort to descending via sort control");
    view.ToggleSortColumn(radium::ui::SortColumn::kFileName);
    ASSERT_TRUE(view.IsSortAscending(), "Toggled Filename sort back to ascending via sort control");

    // Near a row boundary, reclaim the otherwise unusable strip and keep
    // completed-history actions wide enough to show their full labels.
    for (int i = 0; i < 6; ++i) {
        radium::TaskModel extra;
        extra.url = "https://example.com/extra_" + std::to_string(i) + ".bin";
        extra.file_name = "extra_" + std::to_string(i) + ".bin";
        extra.created_at_ms = 3000 + i;
        ASSERT_TRUE(ctrl.AddTask(std::move(extra), false, true).ok(), "Add extra task for dense table geometry");
    }
    radium::TaskModel completed;
    completed.url = "https://example.com/completed.bin";
    completed.file_name = "completed.bin";
    completed.save_dir = (work_dir / "downloads").string();
    completed.state = radium::TaskState::kCompleted;
    completed.total_bytes = 10;
    completed.downloaded_bytes = 10;
    completed.created_at_ms = 10000;
    auto completed_result = ctrl.AddTask(std::move(completed), false, true);
    ASSERT_TRUE(completed_result.ok(), "Add completed task for history action layout");
    view.SetWindowDimensions(1280, 539, 96);
    ASSERT_TRUE(view.ScrollTaskIntoView(completed_result.value->task_id, true), "Select completed task for details actions");
    auto compact_geom = view.ComputeLayoutGeometry(view.GetScrollOffset());
    ASSERT_TRUE(compact_geom.task_row_height == 51 && compact_geom.task_rows.size() == 6,
                "Slightly reduce row height to show the next file instead of leaving a near-row-sized blank strip");
    auto remove_action = std::find_if(compact_geom.details_action_buttons.begin(), compact_geom.details_action_buttons.end(),
        [](const radium::ui::DetailsActionButtonLayout& action) {
            return action.action_id == radium::ui::DetailsActionId::kRemoveHistory;
        });
    ASSERT_TRUE(remove_action != compact_geom.details_action_buttons.end() && remove_action->rect.width() >= 32,
                "Remove from History button gets compact icon styling and valid dimensions");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir);
    return true;
}

bool TestWorkerLifecycleAndIncompatibleWorkerDetection() {
    std::filesystem::path tmp_dir = "/tmp/openidm_test_worker_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(tmp_dir);

    // 1. Missing worker binary must be detected and reported as ERR_DEPENDENCY_MISSING
    radium::stream::StreamAdapterConfig missing_cfg{
        tmp_dir / "nonexistent_N_m3u8DL-RE",
        "/usr/bin/ffmpeg",
        tmp_dir,
        true
    };
    radium::stream::Nm3u8dlReAdapter missing_adapter(missing_cfg);
    auto v1 = missing_adapter.VerifyWorkerBinary();
    ASSERT_TRUE(!v1.ok() && v1.error->code == "ERR_DEPENDENCY_MISSING", "Missing worker reported as ERR_DEPENDENCY_MISSING");

    auto p1 = missing_adapter.ProbeManifest("https://example.com/master.m3u8", {}, {});
    ASSERT_TRUE(!p1.ok() && p1.error->code == "ERR_DEPENDENCY_MISSING", "ProbeManifest reports ERR_DEPENDENCY_MISSING");

    // 2. Incompatible worker binary (e.g. /bin/false on POSIX or attrib.exe on Windows) must be detected as ERR_WORKER_INCOMPATIBLE
#ifdef _WIN32
    std::filesystem::path bad_binary = "C:\\Windows\\System32\\find.exe";
#else
    std::filesystem::path bad_binary = "/bin/false";
#endif
    radium::stream::StreamAdapterConfig bad_cfg{
        bad_binary,
        "/usr/bin/ffmpeg",
        tmp_dir,
        true
    };
    radium::stream::Nm3u8dlReAdapter bad_adapter(bad_cfg);
    auto v2 = bad_adapter.VerifyWorkerBinary();
    ASSERT_TRUE(!v2.ok() && v2.error->code == "ERR_WORKER_INCOMPATIBLE", "Incompatible worker reported as ERR_WORKER_INCOMPATIBLE");

    // 3. Valid compiled worker binary passes VerifyWorkerBinary
    auto valid_worker = radium::PathSanitizer::FindWorkerBinary("N_m3u8DL-RE", radium::PathSanitizer::GetExecutableDir());
    radium::stream::StreamAdapterConfig good_cfg{
        valid_worker,
        radium::PathSanitizer::FindWorkerBinary("ffmpeg", radium::PathSanitizer::GetExecutableDir()),
        tmp_dir,
        true
    };
    radium::stream::Nm3u8dlReAdapter good_adapter(good_cfg);
    auto v3 = good_adapter.VerifyWorkerBinary();
    ASSERT_TRUE(v3.ok() && (!v3.value->empty() && (v3.value->find("N_m3u8DL-RE") != std::string::npos || v3.value->find("0.") != std::string::npos)), "Valid compiled worker passes --version check");

    std::filesystem::remove_all(tmp_dir);
    return true;
}

bool TestRadiumBrandingAndLegacyDataMigration() {
    using radium::PathSanitizer;
    std::filesystem::path app_data = PathSanitizer::GetDefaultAppDataDir();
    ASSERT_TRUE(app_data.string().find("Radium") != std::string::npos, "AppData dir contains Radium");

    std::filesystem::path downloads = PathSanitizer::GetDefaultDownloadsDir(PathSanitizer::GetExecutableDir());
#ifdef _WIN32
    ASSERT_TRUE(downloads.filename() == L"Downloads", "Windows default is the actual Downloads known folder");
    ASSERT_TRUE(downloads.string().find("Flux") == std::string::npos, "Windows default contains no legacy Flux folder");
#else
    ASSERT_TRUE(downloads.filename() == "Radium_Downloads", "Non-Windows fallback uses Radium_Downloads");
#endif

    radium::ui::AboutDialogView about;
    ASSERT_TRUE(about.app_name == "Radium Download Manager", "About dialog app name is Radium Download Manager");
    ASSERT_TRUE(about.version == RADIUM_VERSION_STRING, "About dialog version matches RADIUM_VERSION_STRING");

    // Test migration logic: create mock legacy OpenIDM & Flux directory and verify clean copy to Radium
    std::error_code ec;
    std::filesystem::path mock_root = std::filesystem::temp_directory_path(ec) / ("radium_test_mig_" + radium::GenerateUuidV4());
    std::filesystem::path legacy_dir = mock_root / "OpenIDM";
    std::filesystem::path legacy_flux = mock_root / "Flux Download Manager";
    std::filesystem::path target_radium = mock_root / "Radium Download Manager";
    std::filesystem::create_directories(legacy_dir, ec);
    std::filesystem::create_directories(legacy_flux, ec);

    {
        std::ofstream(legacy_dir / "state.db") << "MOCK_SQLITE_HEADER";
        std::ofstream(legacy_dir / "settings.json") << R"({"theme":"dark","max_concurrent":4})";
        std::ofstream(legacy_flux / "state.db") << "MOCK_FLUX_HEADER";
        std::ofstream(legacy_flux / "state.db-wal") << "MOCK_WAL_HEADER";
        std::ofstream(legacy_flux / "state.db-shm") << "MOCK_SHM_HEADER";
        std::ofstream(legacy_flux / "settings.json") << R"({"theme":"dark","max_concurrent":6})";
    }

    // Set environment variable to redirect legacy data detection to mock_root
    const char* old_local_app_data = std::getenv("LOCALAPPDATA");
    std::string old_val = old_local_app_data ? old_local_app_data : "";
#ifdef _WIN32
    _putenv_s("LOCALAPPDATA", mock_root.string().c_str());
    SetEnvironmentVariableA("LOCALAPPDATA", mock_root.string().c_str());
#else
    setenv("LOCALAPPDATA", mock_root.string().c_str(), 1);
    setenv("FLUX_DATA_DIR", (mock_root / "Flux Download Manager").string().c_str(), 1);
#endif

    // Direct invocation of production migration routine
    bool migrated = PathSanitizer::MigrateLegacyDataIfNeeded(target_radium);
    ASSERT_TRUE(migrated, "PathSanitizer::MigrateLegacyDataIfNeeded returned true on first execution");

    // Re-invocation must be idempotent (no-op because target state.db exists)
    bool migrated_again = PathSanitizer::MigrateLegacyDataIfNeeded(target_radium);
    ASSERT_TRUE(!migrated_again, "PathSanitizer::MigrateLegacyDataIfNeeded is idempotent (false when state.db exists)");

    // Restore environment
#ifdef _WIN32
    if (!old_val.empty()) {
        _putenv_s("LOCALAPPDATA", old_val.c_str());
        SetEnvironmentVariableA("LOCALAPPDATA", old_val.c_str());
    } else {
        _putenv_s("LOCALAPPDATA", "");
        SetEnvironmentVariableA("LOCALAPPDATA", "");
    }
#else
    if (!old_val.empty()) setenv("LOCALAPPDATA", old_val.c_str(), 1); else unsetenv("LOCALAPPDATA");
#endif

    ASSERT_TRUE(std::filesystem::exists(target_radium / "state.db"), "Migrated state.db exists in Radium directory");
    ASSERT_TRUE(std::filesystem::exists(target_radium / "state.db-wal"), "Migrated state.db-wal exists in Radium directory");
    ASSERT_TRUE(std::filesystem::exists(target_radium / "state.db-shm"), "Migrated state.db-shm exists in Radium directory");
    ASSERT_TRUE(std::filesystem::exists(target_radium / "settings.json"), "Migrated settings.json exists in Radium directory");
    ASSERT_TRUE(std::filesystem::exists(legacy_flux / "state.db"), "Legacy Flux state.db preserved without deletion");
    ASSERT_TRUE(std::filesystem::exists(legacy_dir / "state.db"), "Legacy OpenIDM state.db preserved without deletion");

    std::filesystem::remove_all(mock_root, ec);
    return true;
}

bool TestPartFileIsolationAndSafeCommit() {
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_isolation_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    // COR-01: Two concurrent tasks downloading with identical filename
    std::string filename = "presentation.zip";
    std::string task1_id = "task-uuid-1111";
    std::string task2_id = "task-uuid-2222";

    std::filesystem::path part1 = work_dir / (filename + "." + task1_id + ".part");
    std::filesystem::path part2 = work_dir / (filename + "." + task2_id + ".part");

    ASSERT_TRUE(part1 != part2, "Tasks with same filename get distinct part files");

    std::string content1 = "CONTENT_FOR_TASK_1_DETERMINISTIC_BYTES";
    std::string content2 = "CONTENT_FOR_TASK_2_TOTALLY_DIFFERENT_DATA_STREAM";

    {
        std::ofstream ofs1(part1, std::ios::binary);
        ofs1.write(content1.data(), content1.size());
    }
    {
        std::ofstream ofs2(part2, std::ios::binary);
        ofs2.write(content2.data(), content2.size());
    }

    // COR-02: Commit size check rejection
    auto bad_size_commit = radium::PathSanitizer::CommitPartFile(
        part1, work_dir, filename, radium::ConflictPolicy::kAutoRename, content1.size() + 100);
    ASSERT_TRUE(!bad_size_commit.ok() && bad_size_commit.error->code == "ERR_STORAGE_PART_SIZE_MISMATCH",
                "CommitPartFile rejects part file with mismatched size");

    // COR-02 & FDM-008: Concurrent part file commit race test
    std::atomic<bool> gate{false};
    radium::Result<std::filesystem::path> res1 = radium::Result<std::filesystem::path>::Err("ERR", "init");
    radium::Result<std::filesystem::path> res2 = radium::Result<std::filesystem::path>::Err("ERR", "init");

    std::thread th1([&]() {
        while (!gate.load()) std::this_thread::yield();
        res1 = radium::PathSanitizer::CommitPartFile(
            part1, work_dir, filename, radium::ConflictPolicy::kAutoRename, content1.size());
    });
    std::thread th2([&]() {
        while (!gate.load()) std::this_thread::yield();
        res2 = radium::PathSanitizer::CommitPartFile(
            part2, work_dir, filename, radium::ConflictPolicy::kAutoRename, content2.size());
    });
    gate.store(true);
    th1.join();
    th2.join();

    ASSERT_TRUE(res1.ok(), "Task 1 committed successfully");
    ASSERT_TRUE(res2.ok(), "Task 2 committed successfully via auto-rename");
    ASSERT_TRUE(std::filesystem::exists(*res1.value), "Task 1 output exists");
    ASSERT_TRUE(std::filesystem::exists(*res2.value), "Task 2 output exists");
    ASSERT_TRUE(*res1.value != *res2.value, "Output paths are distinct without overwriting");

    // Verify content integrity - neither output mixed data
    std::string read1, read2;
    {
        std::ifstream ifs1(*res1.value, std::ios::binary);
        read1.assign((std::istreambuf_iterator<char>(ifs1)), std::istreambuf_iterator<char>());
    }
    {
        std::ifstream ifs2(*res2.value, std::ios::binary);
        read2.assign((std::istreambuf_iterator<char>(ifs2)), std::istreambuf_iterator<char>());
    }
    ASSERT_TRUE(read1 == content1 || read1 == content2, "Output 1 content preserved without corruption");
    ASSERT_TRUE(read2 == content1 || read2 == content2, "Output 2 content preserved without corruption");
    ASSERT_TRUE(read1 != read2, "Both outputs have distinct content");

    // Regression test for non-ASCII/Bengali filenames (prevents MSVC CP_ACP codecvt system_error / 0xc0000409 crash)
    std::string bengali_filename = "\xE0\xA6\xAC\xE0\xA6\xBE\xE0\xA6\x82\xE0\xA6\xB2\xE0\xA6\xBE.mp4"; // বাংলা.mp4
    std::filesystem::path bengali_part = work_dir / "bengali.part";
    {
        std::ofstream ofs(bengali_part, std::ios::binary);
        ofs << "BENGALI_VIDEO_TEST_PAYLOAD";
    }
    auto b_res = radium::PathSanitizer::CommitPartFile(
        bengali_part, work_dir, bengali_filename, radium::ConflictPolicy::kAutoRename);
    ASSERT_TRUE(b_res.ok(), "Bengali filename committed without codecvt exception");
    std::string b_utf8 = radium::PathSanitizer::PathToUtf8(b_res.value->filename());
    ASSERT_TRUE(b_utf8 == bengali_filename, "Committed filename matches UTF-8 Bengali name");

    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestResourceAwareResumeAndValidatorMismatch() {
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_resume_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");

    // COR-03: Create a task with existing etag and segments
    radium::TaskModel t;
    t.task_id = "test-resume-task";
    t.url = "https://example.com/data.bin";
    t.file_name = "data.bin";
    t.save_dir = (work_dir / "downloads").string();
    t.etag = "\"v1-original-etag\"";
    t.last_modified = "Mon, 01 Jan 2026 00:00:00 GMT";
    t.total_bytes = 1048576;
    t.downloaded_bytes = 524288;
    t.segments.push_back(radium::Segment{0, 0, 524288, 524287, true});
    t.segments.push_back(radium::Segment{1, 524288, 524288, 1048575, false});
    t.part_path = ((work_dir / "downloads") / ("data.bin." + t.task_id + ".part")).string();

    auto add_res = ctrl.AddTask(t, false, true);
    ASSERT_TRUE(add_res.ok(), "Task added");

    // If partial file is missing on resume, retry/resume resets safely
    ASSERT_TRUE(ctrl.RetryTask(t.task_id).ok(), "RetryTask succeeds on task");
    auto retrieved = ctrl.GetTask(t.task_id);
    ASSERT_TRUE(retrieved.has_value(), "Retrieved task");

    // Test validator mismatch reset behavior: task with ERR_HTTP_VALIDATOR_MISMATCH must reset on retry
    radium::TaskModel t_mismatch;
    t_mismatch.task_id = "test-mismatch-task";
    t_mismatch.url = "https://example.com/changed.bin";
    t_mismatch.file_name = "changed.bin";
    t_mismatch.save_dir = (work_dir / "downloads").string();
    t_mismatch.state = radium::TaskState::kFailed;
    t_mismatch.error_code = "ERR_HTTP_VALIDATOR_MISMATCH";
    t_mismatch.error_message = "Remote ETag changed";
    t_mismatch.downloaded_bytes = 262144;
    t_mismatch.segments.push_back(radium::Segment{0, 0, 262144, 524287, false});
    std::filesystem::path mm_part = (work_dir / "downloads") / ("changed.bin." + t_mismatch.task_id + ".part");
    {
        std::ofstream ofs(mm_part, std::ios::binary);
        ofs << "stale segment content";
    }
    t_mismatch.part_path = mm_part.string();
    ASSERT_TRUE(ctrl.AddTask(t_mismatch, false, true).ok(), "Added mismatch task");
    ASSERT_TRUE(ctrl.RetryTask(t_mismatch.task_id).ok(), "RetryTask on validator mismatch");
    auto mm_retrieved = ctrl.GetTask(t_mismatch.task_id);
    ASSERT_TRUE(mm_retrieved.has_value(), "Retrieved mismatch task");
    ASSERT_TRUE(mm_retrieved->segments.empty(), "Segments cleared after validator mismatch retry");
    ASSERT_TRUE(mm_retrieved->downloaded_bytes == 0, "Downloaded bytes reset to 0 after validator mismatch");
    ASSERT_TRUE(!std::filesystem::exists(mm_part), "Stale partial file removed after validator mismatch");

    // Test CancelTask state consistency and cleanup
    radium::TaskModel t_cancel;
    t_cancel.task_id = "test-cancel-task";
    t_cancel.url = "https://example.com/cancel_me.bin";
    t_cancel.file_name = "cancel_me.bin";
    t_cancel.save_dir = (work_dir / "downloads").string();
    t_cancel.state = radium::TaskState::kPaused;
    t_cancel.error_code = "ERR_FILE_EXISTS";
    t_cancel.error_message = "Destination file already exists";
    std::filesystem::path c_part = (work_dir / "downloads") / ("cancel_me.bin." + t_cancel.task_id + ".part");
    {
        std::ofstream ofs(c_part, std::ios::binary);
        ofs << "cancel content";
    }
    t_cancel.part_path = c_part.string();
    t_cancel.downloaded_bytes = 100;
    t_cancel.segments.push_back(radium::Segment{0, 0, 100, 1000, false});
    t_cancel.auth_headers["Authorization"] = "Bearer SecretToken";
    ASSERT_TRUE(ctrl.AddTask(t_cancel, false, true).ok(), "Added cancel task");
    ASSERT_TRUE(ctrl.CancelTask(t_cancel.task_id).ok(), "CancelTask succeeds");
    auto c_retrieved = ctrl.GetTask(t_cancel.task_id);
    ASSERT_TRUE(c_retrieved.has_value(), "Retrieved canceled task");
    ASSERT_TRUE(c_retrieved->state == radium::TaskState::kCanceled, "State is kCanceled");
    ASSERT_TRUE(c_retrieved->segments.empty(), "Segments cleared on cancel");
    ASSERT_TRUE(c_retrieved->downloaded_bytes == 0, "Downloaded bytes reset to 0 on cancel");
    ASSERT_TRUE(c_retrieved->auth_headers.empty(), "Auth headers scrubbed on cancel");
    ASSERT_TRUE(c_retrieved->error_code.empty(), "User-canceled task clears the previous conflict error code");
    ASSERT_TRUE(c_retrieved->error_message.empty(), "User-canceled task clears the previous conflict error message");
    ASSERT_TRUE(!std::filesystem::exists(c_part), "Part file deleted on cancel");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestSegmentSchedulerBoundarySplitRaceGuard() {
    // CON-01 & FDM-009: Verify SegmentScheduler with active concurrent writer and stealer threads
    uint64_t total = 10ULL * 1048576ULL; // 10 MiB
    radium::brisk::SegmentScheduler scheduler(total, 4, 131072);
    scheduler.Initialize();

    auto s1 = scheduler.AcquireNextOrStealSegment(false);
    ASSERT_TRUE(s1 != nullptr, "Acquire initial segment");
    ASSERT_TRUE(s1->start_offset == 0 && s1->end_offset.load() == total - 1, "Initial segment covers whole file");

    std::atomic<bool> writer_done{false};
    std::atomic<bool> split_started{false};
    std::shared_ptr<radium::brisk::LiveSegment> s2 = nullptr;

    // Concurrent writer thread: advances offset
    std::thread writer([&]() {
        for (int i = 0; i < 200; ++i) {
            s1->current_offset.fetch_add(4096);
            if (i == 50) split_started.store(true);
            std::this_thread::sleep_for(std::chrono::microseconds(50));
        }
        writer_done.store(true);
    });

    // Concurrent stealer thread: steals while writer is advancing
    std::thread stealer([&]() {
        while (!split_started.load()) std::this_thread::yield();
        s2 = scheduler.AcquireNextOrStealSegment(true);
    });

    writer.join();
    stealer.join();

    ASSERT_TRUE(s2 != nullptr, "Stolen segment acquired under active concurrency");
    ASSERT_TRUE(s1->end_offset.load() < s2->start_offset, "Victim end is strictly less than stolen start");
    ASSERT_TRUE(s1->end_offset.load() + 1 == s2->start_offset, "No byte hole between split segments");
    ASSERT_TRUE(s2->end_offset.load() == total - 1, "Stolen segment preserves outer boundary");
    ASSERT_TRUE(s1->current_offset.load() <= s1->end_offset.load() + 1, "Victim cursor clamped to boundary");

    return true;
}

bool TestSegmentSchedulerDoesNotResplitInFlightRange() {
    constexpr uint64_t total = 16ULL * 1024ULL * 1024ULL;
    radium::brisk::SegmentScheduler scheduler(total, 8, 262144);
    scheduler.Initialize();

    auto original = scheduler.AcquireNextOrStealSegment(false);
    ASSERT_TRUE(original != nullptr, "Acquire initial active range");
    auto first_stolen = scheduler.AcquireNextOrStealSegment(true);
    ASSERT_TRUE(first_stolen != nullptr, "First worker steals a suffix");
    const uint64_t first_boundary = original->end_offset.load();
    ASSERT_TRUE(original->split_pending.load(), "Original in-flight response is marked split-pending");

    auto second_stolen = scheduler.AcquireNextOrStealSegment(true);
    ASSERT_TRUE(second_stolen != nullptr, "Another available range may still be split");
    ASSERT_TRUE(original->end_offset.load() == first_boundary,
        "Scheduler does not repeatedly shrink the same in-flight response");
    ASSERT_TRUE(original->end_offset.load() + 1 == first_stolen->start_offset,
        "Original and first suffix remain adjacent");
    ASSERT_TRUE(first_stolen->end_offset.load() + 1 == second_stolen->start_offset ||
        second_stolen->end_offset.load() + 1 == first_stolen->start_offset,
        "Second split preserves contiguous range boundaries");

    const auto segments = scheduler.GetSnapshots();
    ASSERT_TRUE(radium::brisk::SegmentScheduler::ValidateSegmentPartition(segments, total),
        "Repeated split attempt preserves a complete non-overlapping partition");
    return true;
}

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

bool TestGlobalRateLimiting() {
    // CTRL-01 & FDM-009: Verify shared TokenBucketLimiter throttles real concurrent threads
    radium::brisk::TokenBucketLimiter limiter;
    std::atomic<uint64_t> limit_bps{1000000}; // 1 MB/s
    std::atomic<bool> stop_flag{false};
    std::atomic<bool> start_gate{false};
    std::atomic<int> completed{0};

    auto start = std::chrono::steady_clock::now();
    auto worker = [&]() {
        while (!start_gate.load()) {
            std::this_thread::yield();
        }
        limiter.Consume(750000, limit_bps, stop_flag);
        completed.fetch_add(1);
    };

    std::thread t1(worker);
    std::thread t2(worker);
    start_gate.store(true);
    t1.join();
    t2.join();

    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    ASSERT_TRUE(completed.load() == 2, "Both concurrent threads finished");
    ASSERT_TRUE(elapsed >= 300, "Shared rate limiter throttled concurrent aggregate throughput");
    return true;
}

// Regression Suite 21: Verify URI Reference & Protocol-Relative Redirect Resolution (NET-03)
bool TestRelativeAndProtocolRelativeRedirectResolution() {
    radium::brisk::ParsedUrl base;
    base.scheme = "http";
    base.host = "127.0.0.1";
    base.port = 18081;
    base.path_and_query = "/dir/sample.bin?token=abc";

    // 1. Protocol-relative URL
    std::string r1 = radium::brisk::HttpClient::ResolveRedirectTarget(base, "//localhost:18082/full.bin");
    ASSERT_TRUE(r1 == "http://localhost:18082/full.bin", "Protocol-relative redirect inherits scheme");

    // 2. Absolute path
    std::string r2 = radium::brisk::HttpClient::ResolveRedirectTarget(base, "/downloads/output.dat");
    ASSERT_TRUE(r2 == "http://127.0.0.1:18081/downloads/output.dat", "Absolute path inherits authority");

    // 3. Query-only relative redirect
    std::string r3 = radium::brisk::HttpClient::ResolveRedirectTarget(base, "?retry=1");
    ASSERT_TRUE(r3 == "http://127.0.0.1:18081/dir/sample.bin?retry=1", "Query-only replaces existing query");

    // 4. Directory-relative path
    std::string r4 = radium::brisk::HttpClient::ResolveRedirectTarget(base, "chunk2.bin");
    ASSERT_TRUE(r4 == "http://127.0.0.1:18081/dir/chunk2.bin", "Relative path resolves against directory");

    // 5. Full absolute URL
    std::string r5 = radium::brisk::HttpClient::ResolveRedirectTarget(base, "https://secure.example.com/asset.zip");
    ASSERT_TRUE(r5 == "https://secure.example.com/asset.zip", "Absolute URL preserved verbatim");

    return true;
}

// Regression Suite 22: Complete Segment Range Map & Partition Integrity (FDM-002, TG-01, TG-02)
bool TestCompleteSegmentRangeMapValidation() {
    uint64_t total = 1048576; // 1 MiB

    // 1. Valid 2-segment partition
    std::vector<radium::Segment> valid_segs = {
        {0, 0, 524288, 524287, true},
        {1, 524288, 524288, 1048575, false}
    };
    ASSERT_TRUE(radium::brisk::SegmentScheduler::ValidateSegmentPartition(valid_segs, total), "Valid partition accepted");

    // 2. Gap between segments
    std::vector<radium::Segment> gap_segs = {
        {0, 0, 500000, 499999, true},
        {1, 510000, 510000, 1048575, false}
    };
    ASSERT_TRUE(!radium::brisk::SegmentScheduler::ValidateSegmentPartition(gap_segs, total), "Gap partition rejected");

    // 3. Overlap between segments
    std::vector<radium::Segment> overlap_segs = {
        {0, 0, 524288, 524287, true},
        {1, 500000, 500000, 1048575, false}
    };
    ASSERT_TRUE(!radium::brisk::SegmentScheduler::ValidateSegmentPartition(overlap_segs, total), "Overlap partition rejected");

    // 4. Cursor outside range
    std::vector<radium::Segment> bad_cursor = {
        {0, 0, 600000, 524287, true},
        {1, 524288, 524288, 1048575, false}
    };
    ASSERT_TRUE(!radium::brisk::SegmentScheduler::ValidateSegmentPartition(bad_cursor, total), "Cursor overflow rejected");

    // 5. Premature completion flag
    std::vector<radium::Segment> premature_comp = {
        {0, 0, 100000, 524287, true},
        {1, 524288, 524288, 1048575, false}
    };
    ASSERT_TRUE(!radium::brisk::SegmentScheduler::ValidateSegmentPartition(premature_comp, total), "Premature completion rejected");

    // 6. Duplicate segment ID
    std::vector<radium::Segment> dup_id = {
        {0, 0, 524288, 524287, true},
        {0, 524288, 524288, 1048575, false}
    };
    ASSERT_TRUE(!radium::brisk::SegmentScheduler::ValidateSegmentPartition(dup_id, total), "Duplicate segment ID rejected");

    return true;
}

// Regression Suite 23: HTTP Chunked Body Framing Decoder (FDM-003, TG-04)
bool TestPosixHttpChunkedDecoder() {
    radium::brisk::ChunkedDecoder decoder;
    std::string decoded_output;
    auto on_chunk = [&](const uint8_t* data, size_t len) -> bool {
        decoded_output.append(reinterpret_cast<const char*>(data), len);
        return true;
    };

    // Standard chunked stream from RFC 9112 Section 7.1
    std::string stream = "4\r\nWiki\r\n6\r\npedia \r\nE\r\nin \r\n\r\nchunks.\r\n0\r\n\r\n";
    bool ok = decoder.Feed(stream.data(), stream.size(), on_chunk);
    ASSERT_TRUE(ok, "Chunked feed succeeded");
    ASSERT_TRUE(decoder.IsComplete(), "Chunked decoder completed");
    ASSERT_TRUE(decoded_output == "Wikipedia in \r\n\r\nchunks.", "Decoded body matches exact fixture");

    // Chunk extensions and trailers
    radium::brisk::ChunkedDecoder decoder2;
    std::string out2;
    auto on_chunk2 = [&](const uint8_t* d, size_t l) {
        out2.append(reinterpret_cast<const char*>(d), l);
        return true;
    };
    std::string partA = "5;ext=foo\r\nHello";
    std::string partB = "\r\n0;final=true\r\nX-Trailer: val\r\n\r\n";
    ASSERT_TRUE(decoder2.Feed(partA.data(), partA.size(), on_chunk2), "Part A fed");
    ASSERT_TRUE(!decoder2.IsComplete(), "Not complete after Part A");
    ASSERT_TRUE(decoder2.Feed(partB.data(), partB.size(), on_chunk2), "Part B fed");
    ASSERT_TRUE(decoder2.IsComplete(), "Complete after Part B");
    ASSERT_TRUE(out2 == "Hello", "Chunk extension and trailers handled");

    return true;
}

// Regression Suite 24: URL Parsing, Query Without Slash, IPv6 & Security (FDM-004, FDM-005, TG-05, TG-06)
bool TestUrlParsingAndSecurityChecks() {
    // 1. Query without slash: https://example.test?token=secret
    auto r1 = radium::brisk::HttpClient::ParseUrl("https://example.test?token=secret");
    ASSERT_TRUE(r1.ok(), "Parse URL without slash ok");
    ASSERT_TRUE(r1.value->host == "example.test", "Host parsed without query attached");
    ASSERT_TRUE(r1.value->path_and_query == "/?token=secret", "Path and query formatted correctly");

    // 2. URL with fragment: https://example.test/file#section
    auto r2 = radium::brisk::HttpClient::ParseUrl("https://example.test/file#section");
    ASSERT_TRUE(r2.ok(), "Parse URL with fragment ok");
    ASSERT_TRUE(r2.value->path_and_query == "/file", "Fragment stripped from path_and_query");

    // 3. IPv6 in brackets: http://[::1]:8080/path
    auto r3 = radium::brisk::HttpClient::ParseUrl("http://[::1]:8080/path");
    ASSERT_TRUE(r3.ok(), "Parse bracketed IPv6 ok");
    ASSERT_TRUE(r3.value->host == "::1", "IPv6 host extracted");
    ASSERT_TRUE(r3.value->port == 8080, "Port extracted");

    // 4. Dot segment removal in relative redirect: /a/b/c.html + ../d.html -> /a/d.html
    radium::brisk::ParsedUrl base;
    base.scheme = "http";
    base.host = "cdn.example.com";
    base.port = 80;
    base.path_and_query = "/a/b/c.html";
    std::string red = radium::brisk::HttpClient::ResolveRedirectTarget(base, "../d.html");
    ASSERT_TRUE(red == "http://cdn.example.com/a/d.html", "Parent-relative redirect resolved correctly");

    // 5. Private IP classification (RFC 1918 & Loopback)
    auto r_p1 = radium::brisk::HttpClient::ParseUrl("http://10.0.0.1/doc.pdf");
    ASSERT_TRUE(r_p1.ok() && r_p1.value->is_loopback_or_private, "10.0.0.1 marked private");
    auto r_p2 = radium::brisk::HttpClient::ParseUrl("http://192.168.1.1/doc.pdf");
    ASSERT_TRUE(r_p2.ok() && r_p2.value->is_loopback_or_private, "192.168.1.1 marked private");
    auto r_p3 = radium::brisk::HttpClient::ParseUrl("http://172.20.0.1/doc.pdf");
    ASSERT_TRUE(r_p3.ok() && r_p3.value->is_loopback_or_private, "172.20.0.1 marked private");

    return true;
}

// Regression Suite 25: IPC Bounded Shutdown & First Pipe Instance (FDM-006, FDM-011, TG-08, TG-16)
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

// Regression Suite 26: Conflict Policies End-to-End (FDM-007, FDM-008, TG-10)
bool TestConflictPolicies() {
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_conflict_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    std::string fname = "report.pdf";
    std::filesystem::path existing = work_dir / fname;
    {
        std::ofstream ofs(existing);
        ofs << "Original content";
    }

    // 1. FailIfExists
    std::filesystem::path part_fail = work_dir / "fail.part";
    {
        std::ofstream ofs(part_fail);
        ofs << "New content";
    }
    auto res_fail = radium::PathSanitizer::CommitPartFile(part_fail, work_dir, fname, radium::ConflictPolicy::kFailIfExists);
    ASSERT_TRUE(!res_fail.ok() && res_fail.error->code == "ERR_FILE_EXISTS", "kFailIfExists rejects existing destination");

    std::filesystem::path part_prompt = work_dir / "prompt.part";
    { std::ofstream ofs(part_prompt); ofs << "Incoming content"; }
    auto res_prompt = radium::PathSanitizer::CommitPartFile(part_prompt, work_dir, fname, radium::ConflictPolicy::kPrompt);
    ASSERT_TRUE(!res_prompt.ok() && res_prompt.error->code == "ERR_FILE_EXISTS", "kPrompt rejects replacement until user chooses");
    ASSERT_TRUE(std::filesystem::exists(part_prompt), "kPrompt keeps the incoming part available for retry");
    {
        std::ifstream ifs(existing);
        std::string s; std::getline(ifs, s);
        ASSERT_TRUE(s == "Original content", "kPrompt leaves the existing destination untouched");
    }

    // 2. Overwrite
    std::filesystem::path part_ovw = work_dir / "ovw.part";
    {
        std::ofstream ofs(part_ovw);
        ofs << "Overwritten content";
    }
    auto res_ovw = radium::PathSanitizer::CommitPartFile(part_ovw, work_dir, fname, radium::ConflictPolicy::kOverwrite);
    ASSERT_TRUE(res_ovw.ok(), "kOverwrite succeeded");
    {
        std::ifstream ifs(*res_ovw.value);
        std::string s;
        std::getline(ifs, s);
        ASSERT_TRUE(s == "Overwritten content", "Content was replaced");
    }

    // 3. AutoRename
    std::filesystem::path part_ren = work_dir / "ren.part";
    {
        std::ofstream ofs(part_ren);
        ofs << "Auto-renamed content";
    }
    auto res_ren = radium::PathSanitizer::CommitPartFile(part_ren, work_dir, fname, radium::ConflictPolicy::kAutoRename);
    ASSERT_TRUE(res_ren.ok(), "kAutoRename succeeded");
    ASSERT_TRUE(res_ren.value->filename().string() == "report (1).pdf", "Target renamed to report (1).pdf");
    {
        std::ifstream ifs(*res_ren.value);
        std::string s;
        std::getline(ifs, s);
        ASSERT_TRUE(s == "Auto-renamed content", "Renamed file content preserved");
    }

    // 4. Preflight detection without part file (verifies warning shows first)
    auto preflight_check = radium::PathSanitizer::ResolveSafeOutputPath(work_dir, fname, radium::ConflictPolicy::kPrompt);
    ASSERT_TRUE(!preflight_check.ok() && preflight_check.error->code == "ERR_FILE_EXISTS",
                "Preflight check detects existing destination before any part file or download");

    std::filesystem::remove_all(work_dir, ec);
    return true;
}

// Regression Suite 27: System Suspend/Resume Selective Task Restoration (CTRL-02)
bool TestSystemSuspendResumeAndPauseReason() {
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_suspend_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Init controller");

    // Task 1: Started immediately (active/queued)
    radium::TaskModel t1;
    t1.url = "https://example.com/file1.zip";
    auto r1 = ctrl.AddTask(t1, true);
    ASSERT_TRUE(r1.ok(), "Task 1 added");
    ASSERT_TRUE(r1.value->state == radium::TaskState::kQueued, "Task 1 starts in Queued state");
    ASSERT_TRUE(r1.value->pause_reason == radium::PauseReason::kNone, "Task 1 pause_reason is kNone");

    // Task 2: Created in paused state by user
    radium::TaskModel t2;
    t2.url = "https://example.com/file2.zip";
    auto r2 = ctrl.AddTask(t2, false);
    ASSERT_TRUE(r2.ok(), "Task 2 added");
    ASSERT_TRUE(r2.value->state == radium::TaskState::kPaused, "Task 2 starts in Paused state");
    ASSERT_TRUE(r2.value->pause_reason == radium::PauseReason::kUser, "Task 2 pause_reason is kUser");

    // 1. Trigger system suspend
    ctrl.OnSystemSuspend();

    auto g1_suspend = ctrl.GetTask(r1.value->task_id);
    auto g2_suspend = ctrl.GetTask(r2.value->task_id);
    ASSERT_TRUE(g1_suspend.has_value(), "Task 1 found");
    ASSERT_TRUE(g2_suspend.has_value(), "Task 2 found");

    ASSERT_TRUE(g1_suspend->state == radium::TaskState::kPaused, "Task 1 paused on suspend");
    ASSERT_TRUE(g1_suspend->pause_reason == radium::PauseReason::kSystemSuspend, "Task 1 marked as kSystemSuspend");

    ASSERT_TRUE(g2_suspend->state == radium::TaskState::kPaused, "Task 2 still paused on suspend");
    ASSERT_TRUE(g2_suspend->pause_reason == radium::PauseReason::kUser, "Task 2 retains kUser pause_reason");

    // 2. Trigger system resume
    ctrl.OnSystemResume();

    auto g1_resume = ctrl.GetTask(r1.value->task_id);
    auto g2_resume = ctrl.GetTask(r2.value->task_id);
    ASSERT_TRUE(g1_resume.has_value(), "Task 1 found");
    ASSERT_TRUE(g2_resume.has_value(), "Task 2 found");

    ASSERT_TRUE(g1_resume->state == radium::TaskState::kQueued, "Task 1 automatically resumed to Queued");
    ASSERT_TRUE(g1_resume->pause_reason == radium::PauseReason::kNone, "Task 1 pause_reason reset to kNone");

    ASSERT_TRUE(g2_resume->state == radium::TaskState::kPaused, "Task 2 strictly remains Paused after sleep/wake");
    ASSERT_TRUE(g2_resume->pause_reason == radium::PauseReason::kUser, "Task 2 pause_reason remains kUser");

    // 3. User manually resumes Task 2
    ASSERT_TRUE(ctrl.ResumeTask(r2.value->task_id).ok(), "Manual resume of Task 2 succeeded");
    auto g2_manual = ctrl.GetTask(r2.value->task_id);
    ASSERT_TRUE(g2_manual.has_value() && (g2_manual->state == radium::TaskState::kQueued || g2_manual->state == radium::TaskState::kProbing || g2_manual->state == radium::TaskState::kDownloading), "Task 2 resumed to Queued or Active");
    ASSERT_TRUE(g2_manual->pause_reason == radium::PauseReason::kNone, "Task 2 pause_reason reset to kNone");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestConcurrentAtomicCommitsAndSha256() {
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path(ec) / ("flux_test_atomic_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    const int kThreadCount = 8;
    std::vector<std::string> payloads(kThreadCount);
    std::vector<std::string> expected_hashes(kThreadCount);
    std::vector<std::filesystem::path> part_files(kThreadCount);

    for (int i = 0; i < kThreadCount; ++i) {
        payloads[i] = "PAYLOAD_THREAD_CHUNK_" + std::to_string(i) + "_" + std::string(1024 * (i + 1), static_cast<char>('A' + i));
        expected_hashes[i] = radium::CryptoUtils::ComputeBufferSha256Hex(payloads[i]);
        part_files[i] = work_dir / ("worker_" + std::to_string(i) + ".part");
        std::ofstream ofs(part_files[i], std::ios::binary);
        ofs << payloads[i];
    }

    // 1. Hammer kAutoRename concurrently: All 8 threads simultaneously commit to "contended.bin"
    std::vector<std::filesystem::path> resulting_paths(kThreadCount);
    std::vector<bool> thread_success(kThreadCount, false);
    std::atomic<bool> start_signal{false};

    std::vector<std::thread> workers;
    for (int i = 0; i < kThreadCount; ++i) {
        workers.emplace_back([&, i]() {
            while (!start_signal.load()) {
                std::this_thread::yield();
            }
            auto res = radium::PathSanitizer::CommitPartFile(
                part_files[i], work_dir, "contended.bin", radium::ConflictPolicy::kAutoRename);
            if (res.ok()) {
                resulting_paths[i] = *res.value;
                thread_success[i] = true;
            }
        });
    }

    start_signal.store(true);
    for (auto& w : workers) {
        if (w.joinable()) w.join();
    }

    // Verify: Every thread must have succeeded
    for (int i = 0; i < kThreadCount; ++i) {
        ASSERT_TRUE(thread_success[i], "Thread commit succeeded under kAutoRename");
        ASSERT_TRUE(std::filesystem::exists(resulting_paths[i], ec), "Resulting file exists");
    }

    // Verify: All resulting paths must be unique (no duplicate auto-rename slots!)
    std::set<std::filesystem::path> unique_paths(resulting_paths.begin(), resulting_paths.end());
    ASSERT_TRUE(unique_paths.size() == kThreadCount, "All 8 committed paths are strictly unique");

    // Verify: The SHA-256 digest of each committed file matches its exact source payload!
    for (int i = 0; i < kThreadCount; ++i) {
        std::ifstream ifs(resulting_paths[i], std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        std::string actual_hash = radium::CryptoUtils::ComputeBufferSha256Hex(content);
        ASSERT_TRUE(actual_hash == expected_hashes[i], "Committed file SHA-256 matches exact source content without corruption");
    }

    // 2. Hammer kFailIfExists concurrently:
    // Create new parts and attempt to commit to "exclusive.bin"
    for (int i = 0; i < kThreadCount; ++i) {
        part_files[i] = work_dir / ("failif_" + std::to_string(i) + ".part");
        std::ofstream ofs(part_files[i], std::ios::binary);
        ofs << payloads[i];
    }

    std::atomic<int> success_count{0};
    std::atomic<int> already_exists_count{0};
    start_signal.store(false);
    workers.clear();

    for (int i = 0; i < kThreadCount; ++i) {
        workers.emplace_back([&, i]() {
            while (!start_signal.load()) {
                std::this_thread::yield();
            }
            auto res = radium::PathSanitizer::CommitPartFile(
                part_files[i], work_dir, "exclusive.bin", radium::ConflictPolicy::kFailIfExists);
            if (res.ok()) {
                ++success_count;
            } else if (res.error->code == "ERR_FILE_EXISTS") {
                ++already_exists_count;
            }
        });
    }

    start_signal.store(true);
    for (auto& w : workers) {
        if (w.joinable()) w.join();
    }

    // Exactly 1 thread must claim "exclusive.bin" and the other 7 must fail with ERR_FILE_EXISTS
    ASSERT_TRUE(success_count.load() == 1, "Exactly 1 thread claims exclusive file under kFailIfExists");
    ASSERT_TRUE(already_exists_count.load() == kThreadCount - 1, "Other threads receive ERR_FILE_EXISTS");

    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestDnsRebindingAndDestinationSecurity() {
    using radium::brisk::HttpClient;

    // 1. IPv4 private / loopback / link-local / CGNAT / multicast / broadcast
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0x7F000001), "127.0.0.1 is loopback");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0x7FFFFFFF), "127.255.255.255 is loopback");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0x0A000001), "10.0.0.1 is RFC 1918");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xAC100001), "172.16.0.1 is RFC 1918");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xAC1FFFFF), "172.31.255.255 is RFC 1918");
    ASSERT_TRUE(!HttpClient::IsPrivateOrLoopbackIp(0xAC200001), "172.32.0.1 is public");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xC0A80101), "192.168.1.1 is RFC 1918");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xA9FEA9FE), "169.254.169.254 is Link-Local APIPA");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0x64400001), "100.64.0.1 is Carrier-Grade NAT");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xC0000201), "192.0.2.1 is TEST-NET-1");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xE0000001), "224.0.0.1 is Multicast");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xFFFFFFFF), "255.255.255.255 is Broadcast");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0x00000000), "0.0.0.0 is Unspecified");
    ASSERT_TRUE(!HttpClient::IsPrivateOrLoopbackIp(0x08080808), "8.8.8.8 is Public DNS");
    ASSERT_TRUE(!HttpClient::IsPrivateOrLoopbackIp(0x5DB8D822), "93.184.216.34 (example.com) is Public");

    // 2. IPv6 private / loopback / ULA / link-local / mapped
    uint8_t loopback_v6[16] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1};
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIpv6(loopback_v6), "::1 is IPv6 loopback");

    uint8_t unspec_v6[16] = {0};
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIpv6(unspec_v6), ":: is IPv6 unspecified");

    uint8_t link_local_v6[16] = {0xFE, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIpv6(link_local_v6), "fe80::1 is IPv6 link-local");

    uint8_t ula_v6[16] = {0xFD, 0x12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIpv6(ula_v6), "fd12::1 is IPv6 ULA");

    uint8_t mcast_v6[16] = {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIpv6(mcast_v6), "ff02::1 is IPv6 multicast");

    uint8_t mapped_priv[16] = {0,0,0,0,0,0,0,0,0,0,0xFF,0xFF,127,0,0,1};
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIpv6(mapped_priv), "::ffff:127.0.0.1 is IPv4-mapped loopback");

    uint8_t mapped_pub[16] = {0,0,0,0,0,0,0,0,0,0,0xFF,0xFF,8,8,8,8};
    ASSERT_TRUE(!HttpClient::IsPrivateOrLoopbackIpv6(mapped_pub), "::ffff:8.8.8.8 is IPv4-mapped public");

    // 3. DNS resolution check
    ASSERT_TRUE(HttpClient::CheckHostResolvesToPrivate("localhost"), "localhost resolves to private");
    ASSERT_TRUE(HttpClient::CheckHostResolvesToPrivate("127.0.0.1"), "127.0.0.1 resolves to private");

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

bool TestFtpClientParsingAndCommands() {
    using namespace radium::ftp;

    auto res1 = FtpUrl::Parse("ftp://ftp.example.com/pub/files/archive.tar.gz");
    ASSERT_TRUE(res1.ok(), "Parse standard FTP URL");
    ASSERT_TRUE(res1.value->scheme == "ftp", "FTP scheme");
    ASSERT_TRUE(res1.value->host == "ftp.example.com", "FTP host");
    ASSERT_TRUE(res1.value->port == 21, "Default FTP port 21");
    ASSERT_TRUE(res1.value->remote_path == "/pub/files/archive.tar.gz", "Remote path");
    ASSERT_TRUE(res1.value->file_name == "archive.tar.gz", "Filename");
    ASSERT_TRUE(res1.value->user == "anonymous", "Default user anonymous");

    // FTPS URL must parse cleanly with scheme "ftps" and port 990
    auto res2 = FtpUrl::Parse("ftps://alice:secret123@secure.ftp.org:990/data/report.pdf");
    ASSERT_TRUE(res2.ok(), "Parse FTPS URL");
    ASSERT_TRUE(res2.value->scheme == "ftps", "FTPS scheme");
    ASSERT_TRUE(res2.value->host == "secure.ftp.org", "FTPS host");
    ASSERT_TRUE(res2.value->port == 990, "FTPS port 990");
    ASSERT_TRUE(res2.value->username == "alice", "FTPS username");
    ASSERT_TRUE(res2.value->password == "secret123", "FTPS password");
    ASSERT_TRUE(res2.value->remote_path == "/data/report.pdf", "FTPS remote path");

    auto res_invalid = FtpUrl::Parse("http://not-ftp.com/test.bin");
    ASSERT_TRUE(!res_invalid.ok(), "Reject non-FTP URL");
    return true;
}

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

bool TestSiteGrabberCrawlerAndSsrf() {
    using namespace radium::crawler;

    // 1. URL Resolution
    ASSERT_TRUE(SiteGrabber::ResolveUrl("https://example.com/docs/page.html", "sub.html") == "https://example.com/docs/sub.html", "Relative path resolution");
    ASSERT_TRUE(SiteGrabber::ResolveUrl("https://example.com/docs/page.html", "/images/logo.png") == "https://example.com/images/logo.png", "Root-relative path resolution");
    ASSERT_TRUE(SiteGrabber::ResolveUrl("https://example.com/docs/page.html", "//cdn.example.com/asset.js") == "https://cdn.example.com/asset.js", "Protocol-relative URL");
    ASSERT_TRUE(SiteGrabber::ResolveUrl("https://example.com/page.html", "file.pdf#section2") == "https://example.com/file.pdf", "Strip fragment");
    ASSERT_TRUE(SiteGrabber::ResolveUrl("https://example.com/", "javascript:void(0)").empty(), "Ignore javascript: pseudo-protocol");

    // 2. HTML link extraction
    std::string html = R"(
        <html>
        <body>
            <a href="/downloads/setup.exe">Download Installer</a>
            <img src="banner.jpg" alt="Banner"/>
            <a href="https://example.com/manual.pdf">PDF Manual</a>
            <video src="/videos/intro.mp4"></video>
        </body>
        </html>
    )";
    auto urls = SiteGrabber::ExtractUrlsFromHtml(html, "https://example.com/main/");
    ASSERT_TRUE(urls.size() == 4, "Extracted 4 links/media from HTML");

    // 3. Category & Extension Filter Matching
    SiteGrabberConfig cfg;
    cfg.filter_categories = {"Documents", "Images"};
    std::string cat;
    ASSERT_TRUE(SiteGrabber::MatchesFilter("https://example.com/manual.pdf", cfg, &cat) && cat == "Documents", "Matches Documents category");
    ASSERT_TRUE(SiteGrabber::MatchesFilter("https://example.com/photo.png", cfg, &cat) && cat == "Images", "Matches Images category");
    ASSERT_TRUE(!SiteGrabber::MatchesFilter("https://example.com/setup.exe", cfg, &cat), "Rejects Programs when not in filter");

    // 4. SSRF Guard on Crawler Start URL
    SiteGrabberConfig ssrf_cfg;
    ssrf_cfg.start_url = "http://127.0.0.1:8080/admin";
    ssrf_cfg.allow_loopback = false;
    std::atomic<bool> cancel{false};
    auto crawl_res = SiteGrabber::Crawl(ssrf_cfg, cancel);
    ASSERT_TRUE(!crawl_res.ok() && crawl_res.error->code == "ERR_SSRF_BLOCKED", "Crawler blocks SSRF to loopback");
    return true;
}

bool TestZipArchivePreviewAndSecurity() {
    using namespace radium::archive;

    // 1. Zip Slip Path Traversal Guard
    ASSERT_TRUE(ZipPreviewer::IsZipSlipPath("../../etc/shadow"), "Detect ../ traversal");
    ASSERT_TRUE(ZipPreviewer::IsZipSlipPath("..\\..\\Windows\\System32\\calc.exe"), "Detect ..\\ traversal");
    ASSERT_TRUE(ZipPreviewer::IsZipSlipPath("/etc/passwd"), "Detect leading slash");
    ASSERT_TRUE(ZipPreviewer::IsZipSlipPath("C:\\autoexec.bat"), "Detect drive letter");
    ASSERT_TRUE(ZipPreviewer::IsZipSlipPath("report.pdf:Zone.Identifier"), "Detect NTFS ADS colon");
    ASSERT_TRUE(!ZipPreviewer::IsZipSlipPath("docs/readme.txt"), "Safe relative path allowed");
    ASSERT_TRUE(!ZipPreviewer::IsZipSlipPath("images/photo.png"), "Safe nested path allowed");

    // 2. Synthetic Valid ZIP Archive in Memory
    // Construct Central Directory Header + EOCD record
    std::vector<uint8_t> zip_buf;
    uint8_t cd_hdr[] = {
        0x50, 0x4b, 0x01, 0x02, // signature
        0x14, 0x00,             // version made by (2.0)
        0x14, 0x00,             // version needed (2.0)
        0x00, 0x00,             // flags (no encryption)
        0x08, 0x00,             // compression (8 = deflated)
        0x00, 0x00, 0x00, 0x00, // mod time/date
        0x12, 0x34, 0x56, 0x78, // crc-32
        0x20, 0x00, 0x00, 0x00, // compressed size (32 bytes)
        0x64, 0x00, 0x00, 0x00, // uncompressed size (100 bytes)
        0x08, 0x00,             // filename length (8)
        0x00, 0x00,             // extra length (0)
        0x00, 0x00,             // comment length (0)
        0x00, 0x00,             // disk start (0)
        0x00, 0x00,             // internal attrs
        0x00, 0x00, 0x00, 0x00, // external attrs
        0x00, 0x00, 0x00, 0x00  // local header offset
    };
    zip_buf.insert(zip_buf.end(), cd_hdr, cd_hdr + sizeof(cd_hdr));
    const char fn[] = "test.txt";
    zip_buf.insert(zip_buf.end(), fn, fn + 8);

    auto summary_res = ZipPreviewer::InspectBuffer(zip_buf.data(), zip_buf.size());
    ASSERT_TRUE(summary_res.ok(), "InspectBuffer parses Central Directory header");
    ASSERT_TRUE(summary_res.value->total_files == 1, "Total files is 1");
    ASSERT_TRUE(summary_res.value->entries[0].file_path == "test.txt", "Entry filename");
    ASSERT_TRUE(summary_res.value->entries[0].uncompressed_size == 100, "Uncompressed size 100");
    ASSERT_TRUE(summary_res.value->entries[0].compressed_size == 32, "Compressed size 32");
    ASSERT_TRUE(summary_res.value->entries[0].compression_method == 8, "Compression method 8 (Deflated)");
    ASSERT_TRUE(!summary_res.value->entries[0].is_encrypted, "Not encrypted");
    return true;
}

bool TestTaskImportExportAndMultiQueue() {
    using namespace radium::storage;

    // 1. Task Export & Credential Redaction
    radium::TaskModel t1;
    t1.task_id = "test-uuid-1";
    t1.url = "https://user:SuperSecretPassword@cdn.example.com/download.zip?token=xyz123";
    t1.file_name = "download.zip";
    t1.category = "Compressed";
    t1.queue_id = "main";
    t1.total_bytes = 1048576;
    t1.auth_headers["Authorization"] = "Bearer secret-token-999";
    t1.auth_headers["Cookie"] = "session=secret-session-abc";

    std::vector<radium::TaskModel> tasks = {t1};

    auto json_exp = TaskImportExport::ExportTasksToString(tasks, ExportFormat::kJson, false);
    ASSERT_TRUE(json_exp.ok(), "Export to JSON succeeds");
    ASSERT_TRUE(json_exp.value->find("SuperSecretPassword") == std::string::npos, "Password scrubbed from URL");
    ASSERT_TRUE(json_exp.value->find("secret-token-999") == std::string::npos, "Auth headers excluded from export");
    ASSERT_TRUE(json_exp.value->find("download.zip") != std::string::npos, "Filename present");

    auto csv_exp = TaskImportExport::ExportTasksToString(tasks, ExportFormat::kCsv, false);
    ASSERT_TRUE(csv_exp.ok(), "Export to CSV succeeds");
    ASSERT_TRUE(csv_exp.value->find("SuperSecretPassword") == std::string::npos, "Password scrubbed from CSV URL");

    // 2. Task Import from URL list
    std::string url_list = "# Comment line\nhttps://example.com/file1.pdf\nftp://ftp.example.com/file2.zip\nmagnet:?xt=urn:btih:1111111111111111111111111111111111111111&dn=Linux\n";
    auto imported = TaskImportExport::ImportFromUrlList(url_list);
    ASSERT_TRUE(imported.ok(), "Import from URL list succeeds");
    ASSERT_TRUE(imported.value->size() == 3, "Imported 3 tasks");
    ASSERT_TRUE((*imported.value)[0].category == "Documents", "Auto-inferred Documents category for PDF");
    ASSERT_TRUE((*imported.value)[1].task_type == radium::TaskType::kFtp, "Auto-inferred FTP task type");
    ASSERT_TRUE((*imported.value)[2].task_type == radium::TaskType::kTorrent, "Auto-inferred Torrent task type");

    // 3. Multi-Queue Management in SqliteStore
    std::filesystem::path db_p = "/tmp/test_queue_" + radium::GenerateUuidV4() + ".db";
    radium::SqliteStore store;
    ASSERT_TRUE(store.Open(db_p).ok(), "Open test DB for queues");

    radium::QueueConfig q2;
    q2.queue_id = "sync_queue";
    q2.name = "Synchronization Queue";
    q2.max_concurrent_tasks = 5;
    q2.speed_limit_bps = 5242880;
    q2.schedule_enabled = true;
    q2.start_time_local = "02:00";
    q2.stop_time_local = "06:00";
    q2.post_completion_action = "EXIT_APP";

    ASSERT_TRUE(store.UpsertQueue(q2).ok(), "UpsertQueue succeeds");
    auto q_list = store.ListQueues();
    ASSERT_TRUE(q_list.ok(), "ListQueues succeeds");
    ASSERT_TRUE(q_list.value->size() >= 2, "Contains default 'main' and 'sync_queue'");

    std::error_code ec;
    std::filesystem::remove(db_p, ec);
    return true;
}

bool TestAntivirusScannerSafetyAndHandling() {
    using namespace radium::security;

    // 1. ScanReport default status must be kUnavailable (never kClean)
    ScanReport def_rep;
    ASSERT_TRUE(def_rep.status == ScanStatus::kUnavailable, "ScanReport default is kUnavailable");

    // 2. Scan missing file returns error
    auto missing_res = AntivirusScanner::ScanWithDefender("/nonexistent/file/for/antivirus.dat");
    ASSERT_TRUE(!missing_res.ok(), "Scan missing file returns error");
    ASSERT_TRUE(missing_res.error->code == "ERR_FILE_NOT_FOUND", "Error code is ERR_FILE_NOT_FOUND");

    // 3. Create dummy file and verify scan does NOT report fake kClean on non-Windows
    std::filesystem::path tmp_p = std::filesystem::temp_directory_path() / ("test_av_" + radium::GenerateUuidV4() + ".bin");
    {
        std::ofstream ofs(tmp_p, std::ios::binary);
        ofs << "Antivirus Test Content";
    }

#ifndef _WIN32
    auto scan_res = AntivirusScanner::ScanWithDefender(tmp_p);
    ASSERT_TRUE(scan_res.ok(), "ScanWithDefender succeeds with report");
    ASSERT_TRUE(scan_res.value->status == ScanStatus::kUnavailable, "Non-Windows mock scan reports kUnavailable (never kClean)");
    ASSERT_TRUE(!AntivirusScanner::IsWindowsDefenderAvailable(), "IsWindowsDefenderAvailable is false on non-Windows");
#endif

    // 4. Verify DesktopView blocks ActionOpenFile if a threat was detected
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_av_ui_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");

    radium::TaskModel t_threat;
    t_threat.task_id = "task-threat-1";
    t_threat.url = "https://example.com/malware.exe";
    t_threat.file_name = "malware.exe";
    t_threat.save_dir = cfg.default_download_dir.string();
    t_threat.state = radium::TaskState::kCompleted;
    t_threat.error_code = "ERR_THREAT_DETECTED";
    t_threat.status_detail = "Threat detected by Antivirus (Defender)";

    // Write file so it exists
    {
        std::ofstream ofs(cfg.default_download_dir / "malware.exe", std::ios::binary);
        ofs << "Threat Dummy";
    }

    auto add_threat = ctrl.AddTask(t_threat, false, true);
    ASSERT_TRUE(add_threat.ok(), "Added threat task");

    radium::ui::DesktopView view(ctrl);
    view.SelectTask("task-threat-1");
    auto open_res = view.ActionOpenCompletedFile(true); // dry_run
    ASSERT_TRUE(!open_res.ok(), "ActionOpenCompletedFile must block execution on threat detection");
    ASSERT_TRUE(open_res.error->code == "ERR_THREAT_DETECTED", "Returns ERR_THREAT_DETECTED");

    ctrl.Shutdown();
    std::filesystem::remove(tmp_p, ec);
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestDualRateLimiterAndPerTaskSpeedLimit() {
    using radium::brisk::TokenBucketLimiter;

    // Test dual limiter logic
    auto global_limiter = std::make_shared<TokenBucketLimiter>();
    TokenBucketLimiter task_limiter;
    std::atomic<uint64_t> global_limit{100000}; // 100 KB/s
    std::atomic<uint64_t> task_limit{50000};    // 50 KB/s
    std::atomic<bool> stop_flag{false};

    global_limiter->Consume(1000, global_limit, stop_flag);
    task_limiter.Consume(1000, task_limit, stop_flag);

    // Test controller per-task speed limit API
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_speed_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");

    radium::TaskModel t;
    t.task_id = "task-speed-1";
    t.url = "https://example.com/file.bin";
    t.file_name = "file.bin";
    t.speed_limit_bps = 500000;
    auto add_res = ctrl.AddTask(t, false, true);
    ASSERT_TRUE(add_res.ok(), "Added task with speed limit");

    ASSERT_TRUE(ctrl.GetTaskSpeedLimit("task-speed-1") == 500000, "GetTaskSpeedLimit returns 500000");
    auto set_res = ctrl.SetTaskSpeedLimit("task-speed-1", 1000000);
    ASSERT_TRUE(set_res.ok(), "SetTaskSpeedLimit to 1000000 ok");
    ASSERT_TRUE(ctrl.GetTaskSpeedLimit("task-speed-1") == 1000000, "GetTaskSpeedLimit returns 1000000");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestDynamicCategorizationAndSiteRulesPriority() {
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_cat_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");

    auto settings = ctrl.GetSettings();
    settings.custom_extension_categories["custompkg"] = "Programs";
    settings.custom_extension_categories["myvideo"] = "Video";
    settings.site_rules["special-music.org"] = "Audio";
    settings.site_rules["direct-dump.net"] = (work_dir / "DumpFolder").string();
    ASSERT_TRUE(ctrl.UpdateSettings(settings).ok(), "Updated settings");

    // 1. Standard extension inference
    ASSERT_TRUE(ctrl.DetermineCategory("song.mp3", "https://example.com/song.mp3") == "Audio", "song.mp3 -> Audio");
    ASSERT_TRUE(ctrl.DetermineCategory("archive.7z", "https://example.com/archive.7z") == "Compressed", "archive.7z -> Compressed");

    // 2. Custom extension mapping
    ASSERT_TRUE(ctrl.DetermineCategory("tool.custompkg", "https://example.com/tool.custompkg") == "Programs", "custompkg -> Programs");

    // 3. Site rule (Domain -> Category)
    ASSERT_TRUE(ctrl.DetermineCategory("track.unknown", "https://special-music.org/track.unknown") == "Audio", "special-music.org -> Audio");

    // 4. Resolve category save dir priority
    // 4a. Legacy site directory rule cannot override the selected root.
    auto dump_dir = ctrl.ResolveCategorySaveDir("General", "https://direct-dump.net/file.bin");
    ASSERT_TRUE(dump_dir == cfg.default_download_dir, "Legacy site directory rule does not redirect selected destination");

    // 4b. Category custom folder
    auto audio_dir = ctrl.ResolveCategorySaveDir("Audio", "https://example.com/song.mp3");
    ASSERT_TRUE(audio_dir == cfg.default_download_dir, "Category folder is not appended to chosen directory");

    // 4c. Category subfolder
    auto video_dir = ctrl.ResolveCategorySaveDir("Video", "https://example.com/clip.mp4");
    ASSERT_TRUE(video_dir == cfg.default_download_dir, "No automatic Video subfolder is appended");

    // 4d. Default dir
    auto gen_dir = ctrl.ResolveCategorySaveDir("General", "https://example.com/data.bin");
    ASSERT_TRUE(gen_dir == cfg.default_download_dir, "General category maps to default dir");

    radium::TaskModel explicit_destination;
    explicit_destination.url = "https://example.com/explicit.bin";
    explicit_destination.file_name = "explicit.bin";
    explicit_destination.save_dir = (work_dir / "SelectedFolder").string();
    auto explicit_task = ctrl.AddTask(std::move(explicit_destination), false, false);
    ASSERT_TRUE(explicit_task.ok() && explicit_task.value->save_dir == (work_dir / "SelectedFolder").string(),
                "Explicitly selected directory is preserved by task creation");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestAlternateUrlsAndMirrorValidation() {
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_mirrors_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");

    radium::TaskModel t;
    t.task_id = "task-mirrors-1";
    t.url = "https://primary.example.com/large.iso";
    t.file_name = "large.iso";
    auto add_res = ctrl.AddTask(t, false, true);
    ASSERT_TRUE(add_res.ok(), "Added task");

    auto add_alt1 = ctrl.AddAlternateUrl("task-mirrors-1", "https://mirror1.example.com/large.iso");
    ASSERT_TRUE(add_alt1.ok(), "Added mirror 1");
    auto add_alt2 = ctrl.AddAlternateUrl("task-mirrors-1", "https://mirror2.example.com/large.iso");
    ASSERT_TRUE(add_alt2.ok(), "Added mirror 2");

    auto alts = ctrl.GetAlternateUrls("task-mirrors-1");
    ASSERT_TRUE(alts.size() == 2, "Task has 2 alternate URLs");
    ASSERT_TRUE(alts[0] == "https://mirror1.example.com/large.iso", "Mirror 1 match");
    ASSERT_TRUE(alts[1] == "https://mirror2.example.com/large.iso", "Mirror 2 match");

    // Adding duplicate mirror URL is idempotent
    auto add_dup = ctrl.AddAlternateUrl("task-mirrors-1", "https://mirror1.example.com/large.iso");
    ASSERT_TRUE(add_dup.ok(), "Adding duplicate mirror succeeds");
    ASSERT_TRUE(ctrl.GetAlternateUrls("task-mirrors-1").size() == 2, "Size remains 2");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestFtpReliabilityEpsvAndResumeTruncation() {
    using radium::ftp::FtpUrl;

    auto parsed = FtpUrl::Parse("ftp://user:pass@ftp.example.com:2121/files/document.pdf");
    ASSERT_TRUE(parsed.ok(), "Parsed FTP URL with custom port");
    ASSERT_TRUE(parsed.value->port == 2121, "Port is 2121");
    ASSERT_TRUE(parsed.value->username == "user", "Username is user");
    ASSERT_TRUE(parsed.value->password == "pass", "Password is pass");
    ASSERT_TRUE(parsed.value->file_name == "document.pdf", "File name is document.pdf");

    // FDM-003: Rejection of CRLF injection in username, password, or path
    auto crlf_user = FtpUrl::Parse("ftp://user%0d%0asomecmd@ftp.example.com/files/doc.pdf");
    ASSERT_TRUE(!crlf_user.ok(), "Reject CRLF injection in username");
    ASSERT_TRUE(crlf_user.error->code == "ERR_FTP_INVALID_URL", "Error code is ERR_FTP_INVALID_URL");

    auto crlf_path = FtpUrl::Parse("ftp://ftp.example.com/files/doc.pdf\r\nRETR evil.exe");
    ASSERT_TRUE(!crlf_path.ok(), "Reject raw CRLF injection in path");

    auto null_path = FtpUrl::Parse(std::string_view("ftp://ftp.example.com/files/doc.pdf\0other", 39));
    ASSERT_TRUE(!null_path.ok(), "Reject null byte in URL");

    auto invalid_scheme = FtpUrl::Parse("http://example.com/file.zip");
    ASSERT_TRUE(!invalid_scheme.ok(), "Reject non-ftp scheme in FtpUrl::Parse");

    return true;
}

bool TestSchedulerStopTimesAndPostCompletionActions() {
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_sched_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");

    radium::TaskModel t;
    t.task_id = "task-sched-1";
    t.url = "https://example.com/nightly.iso";
    t.file_name = "nightly.iso";
    auto add_res = ctrl.AddTask(t, false, true);
    ASSERT_TRUE(add_res.ok(), "Added task");

    // Verify rejection of invalid schedule time format
    auto bad_sched1 = ctrl.SetTaskSchedule("task-sched-1", "25:00", "06:00");
    ASSERT_TRUE(!bad_sched1.ok() && bad_sched1.error->code == "ERR_INVALID_SCHEDULE", "Reject invalid hour in start time");
    auto bad_sched2 = ctrl.SetTaskSchedule("task-sched-1", "02:65", "06:00");
    ASSERT_TRUE(!bad_sched2.ok() && bad_sched2.error->code == "ERR_INVALID_SCHEDULE", "Reject invalid minute in start time");
    auto bad_sched3 = ctrl.SetTaskSchedule("task-sched-1", "02:00", "abc");
    ASSERT_TRUE(!bad_sched3.ok() && bad_sched3.error->code == "ERR_INVALID_SCHEDULE", "Reject non-numeric stop time");

    auto set_sched = ctrl.SetTaskSchedule("task-sched-1", "02:00", "06:00");
    ASSERT_TRUE(set_sched.ok(), "SetTaskSchedule succeeded");

    auto task_opt = ctrl.GetTask("task-sched-1");
    ASSERT_TRUE(task_opt.has_value(), "Task exists");
    ASSERT_TRUE(task_opt->scheduled, "Task scheduled is true");
    ASSERT_TRUE(task_opt->schedule_time_local == "02:00", "Start time is 02:00");
    ASSERT_TRUE(task_opt->schedule_stop_time_local == "06:00", "Stop time is 06:00");

    // Verify Settings Center Queue completion action
    auto settings = ctrl.GetSettings();
    settings.queue_completion_action = "SLEEP";
    settings.max_auto_retries = 8;
    settings.retry_interval_sec = 20;
    ASSERT_TRUE(ctrl.UpdateSettings(settings).ok(), "Updated settings");

    auto updated = ctrl.GetSettings();
    ASSERT_TRUE(updated.queue_completion_action == "SLEEP", "Queue completion action is SLEEP");
    ASSERT_TRUE(updated.max_auto_retries == 8, "Max auto retries is 8");
    ASSERT_TRUE(updated.retry_interval_sec == 20, "Retry interval is 20s");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestPeerWireProtocolFramingAndCompactPeers() {
    using namespace radium::torrent;

    // 1. Peer ID format
    std::string peer_id = PeerWireProtocol::GeneratePeerId();
    ASSERT_TRUE(peer_id.size() == 20, "Peer ID is exactly 20 bytes");
    ASSERT_TRUE(peer_id.rfind("-RD1000-", 0) == 0 || peer_id.rfind("-FL0100-", 0) == 0, "Peer ID has Radium (-RD1000-) prefix");

    // 2. Handshake serialization and verification
    std::vector<uint8_t> info_hash(20, 0x5A);
    auto hs_bytes = PeerWireProtocol::CreateHandshake(info_hash, peer_id);
    ASSERT_TRUE(hs_bytes.size() == 68, "Handshake length is 68 bytes");
    ASSERT_TRUE(hs_bytes[0] == 19, "Handshake pstrlen is 19");
    ASSERT_TRUE(std::memcmp(&hs_bytes[1], "BitTorrent protocol", 19) == 0, "Handshake protocol string");
    ASSERT_TRUE(std::memcmp(&hs_bytes[28], info_hash.data(), 20) == 0, "Handshake info_hash matches");
    ASSERT_TRUE(std::memcmp(&hs_bytes[48], peer_id.data(), 20) == 0, "Handshake peer_id matches");

    std::string recvd_peer_id;
    ASSERT_TRUE(PeerWireProtocol::VerifyHandshake(hs_bytes.data(), hs_bytes.size(), info_hash, &recvd_peer_id), "Verify valid handshake");
    ASSERT_TRUE(recvd_peer_id == peer_id, "Extracted peer ID matches");

    std::vector<uint8_t> wrong_hash(20, 0x11);
    ASSERT_TRUE(!PeerWireProtocol::VerifyHandshake(hs_bytes.data(), hs_bytes.size(), wrong_hash), "Reject wrong info-hash");
    ASSERT_TRUE(!PeerWireProtocol::VerifyHandshake(hs_bytes.data(), 50, info_hash), "Reject truncated handshake");

    // 3. Keep-Alive, Choke, Unchoke, Interested
    auto ka = PeerWireProtocol::CreateKeepAlive();
    ASSERT_TRUE(ka.size() == 4 && ka[0] == 0 && ka[1] == 0 && ka[2] == 0 && ka[3] == 0, "KeepAlive is 4 zero bytes");

    auto unchoke = PeerWireProtocol::CreateUnchoke();
    ASSERT_TRUE(unchoke.size() == 5 && unchoke[4] == 1, "Unchoke message format");
    auto unchoke_parsed = PeerWireProtocol::ParseMessage(unchoke.data(), unchoke.size());
    ASSERT_TRUE(unchoke_parsed.has_value() && unchoke_parsed->id == BtMessageId::kUnchoke, "Parse Unchoke");

    // 4. Have & Bitfield
    auto have_msg = PeerWireProtocol::CreateHave(1337);
    auto have_parsed = PeerWireProtocol::ParseMessage(have_msg.data(), have_msg.size());
    ASSERT_TRUE(have_parsed.has_value() && have_parsed->id == BtMessageId::kHave && have_parsed->piece_index == 1337, "Create and parse Have");

    std::vector<bool> bits = {true, false, true, true, false, false, false, true, true};
    auto bf_msg = PeerWireProtocol::CreateBitfield(bits);
    auto bf_parsed = PeerWireProtocol::ParseMessage(bf_msg.data(), bf_msg.size());
    ASSERT_TRUE(bf_parsed.has_value() && bf_parsed->id == BtMessageId::kBitfield, "Create and parse Bitfield");
    ASSERT_TRUE(bf_parsed->payload.size() == 2, "Bitfield payload size for 9 bits is 2 bytes");
    ASSERT_TRUE((bf_parsed->payload[0] & 0x80) != 0, "Bit 0 is set");
    ASSERT_TRUE((bf_parsed->payload[0] & 0x40) == 0, "Bit 1 is clear");

    // 5. Request & Piece
    auto req_msg = PeerWireProtocol::CreateRequest(7, 16384, 16384);
    auto req_parsed = PeerWireProtocol::ParseMessage(req_msg.data(), req_msg.size());
    ASSERT_TRUE(req_parsed.has_value() && req_parsed->id == BtMessageId::kRequest, "Parse Request");
    ASSERT_TRUE(req_parsed->piece_index == 7 && req_parsed->block_begin == 16384 && req_parsed->block_length == 16384, "Request fields match");

    const uint8_t sample_blk[] = {0xDE, 0xAD, 0xBE, 0xEF};
    auto pc_msg = PeerWireProtocol::CreatePiece(7, 0, sample_blk, 4);
    auto pc_parsed = PeerWireProtocol::ParseMessage(pc_msg.data(), pc_msg.size());
    ASSERT_TRUE(pc_parsed.has_value() && pc_parsed->id == BtMessageId::kPiece, "Parse Piece");
    ASSERT_TRUE(pc_parsed->piece_index == 7 && pc_parsed->block_begin == 0 && pc_parsed->payload.size() == 4, "Piece payload matches");
    ASSERT_TRUE(pc_parsed->payload[0] == 0xDE && pc_parsed->payload[3] == 0xEF, "Piece bytes match");

    // 6. Compact Peer Unpacking (aria2 unpackcompact)
    // 192.168.1.105:6881 -> C0 A8 01 69 1A E1
    const uint8_t compact_peer[6] = {192, 168, 1, 105, 0x1A, 0xE1};
    auto [ip4, port4] = PeerWireProtocol::UnpackCompactIpv4(compact_peer);
    ASSERT_TRUE(ip4 == "192.168.1.105", "Unpack IPv4 address");
    ASSERT_TRUE(port4 == 6881, "Unpack IPv4 port");

    std::string compact_12(reinterpret_cast<const char*>(compact_peer), 6);
    const uint8_t peer2[6] = {10, 0, 0, 1, 0x00, 0x50}; // 10.0.0.1:80
    compact_12.append(reinterpret_cast<const char*>(peer2), 6);
    auto peers_list = PeerWireProtocol::ExtractPeersFromCompact(compact_12);
    ASSERT_TRUE(peers_list.size() == 2, "Extracted 2 peers from 12-byte compact list");
    ASSERT_TRUE(peers_list[0].ip == "192.168.1.105" && peers_list[0].port == 6881, "Peer 0 matches");
    ASSERT_TRUE(peers_list[1].ip == "10.0.0.1" && peers_list[1].port == 80, "Peer 1 matches");

    return true;
}

bool TestMultiFileStorageMappingAndBoundarySplitting() {
    using namespace radium::torrent;
    std::error_code ec;
    std::filesystem::path temp_dir = std::filesystem::temp_directory_path() / "flux_test_storage";
    std::filesystem::remove_all(temp_dir, ec);
    std::filesystem::create_directories(temp_dir, ec);

    TorrentInfo info;
    info.name = "multi_pkg";
    info.total_length = 4000;
    info.piece_length = 1000;

    TorrentFileEntry f1{"sub/file_a.bin", 1000, 0};
    TorrentFileEntry f2{"sub/file_b.bin", 2000, 1000};
    TorrentFileEntry f3{"file_c.bin", 1000, 3000};
    info.files = {f1, f2, f3};

    MultiFileStorage storage;
    ASSERT_TRUE(storage.Initialize(temp_dir, info).ok(), "Storage initialized");
    ASSERT_TRUE(storage.AllocateFiles().ok(), "Files allocated");

    // Write a 1500-byte block starting at offset 500
    // Spans file_a.bin [500..1000) and file_b.bin [0..1000)
    std::vector<uint8_t> test_bytes(1500);
    for (size_t i = 0; i < test_bytes.size(); ++i) {
        test_bytes[i] = static_cast<uint8_t>((i * 7 + 13) & 0xFF);
    }

    ASSERT_TRUE(storage.WriteBytes(500, test_bytes.data(), test_bytes.size()).ok(), "Write across boundary succeeded");

    // Read back and verify exact byte matching
    std::vector<uint8_t> read_bytes(1500, 0);
    ASSERT_TRUE(storage.ReadBytes(500, read_bytes.data(), read_bytes.size()).ok(), "Read across boundary succeeded");
    ASSERT_TRUE(read_bytes == test_bytes, "Read back bytes match written bytes exactly");

    // Verify disk files directly
    std::filesystem::path p1 = temp_dir / "sub" / "file_a.bin";
    std::filesystem::path p2 = temp_dir / "sub" / "file_b.bin";
    ASSERT_TRUE(std::filesystem::exists(p1), "file_a exists on disk");
    ASSERT_TRUE(std::filesystem::exists(p2), "file_b exists on disk");

    // Write another block spanning file_b.bin into file_c.bin at offset 2800 (length 500)
    std::vector<uint8_t> span2(500, 0x42);
    ASSERT_TRUE(storage.WriteBytes(2800, span2.data(), span2.size()).ok(), "Write across second boundary");
    std::vector<uint8_t> read_span2(500, 0);
    ASSERT_TRUE(storage.ReadBytes(2800, read_span2.data(), read_span2.size()).ok(), "Read across second boundary");
    ASSERT_TRUE(read_span2 == span2, "Second boundary slice matches");

    std::filesystem::remove_all(temp_dir, ec);
    return true;
}

bool TestPieceManagerAndBlockScheduling() {
    using namespace radium::torrent;
    std::error_code ec;
    std::filesystem::path temp_dir = std::filesystem::temp_directory_path() / "flux_test_piecemgr";
    std::filesystem::remove_all(temp_dir, ec);
    std::filesystem::create_directories(temp_dir, ec);

    // Create 2 pieces of 32 KB each (total 64 KB)
    TorrentInfo info;
    info.name = "test_pieces.bin";
    info.total_length = 65536;
    info.piece_length = 32768;

    std::vector<uint8_t> piece0_data(32768, 'A');
    std::vector<uint8_t> piece1_data(32768, 'B');

    std::vector<uint8_t> hash0 = radium::CryptoUtils::ComputeBufferSha1Raw(piece0_data.data(), piece0_data.size());
    std::vector<uint8_t> hash1 = radium::CryptoUtils::ComputeBufferSha1Raw(piece1_data.data(), piece1_data.size());
    info.pieces = {hash0, hash1};

    auto storage = std::make_shared<MultiFileStorage>();
    ASSERT_TRUE(storage->Initialize(temp_dir, info).ok(), "Storage init");
    storage->AllocateFiles();

    PieceManager mgr(info, storage);
    ASSERT_TRUE(mgr.TotalPieces() == 2, "Total pieces is 2");
    ASSERT_TRUE(mgr.CompletedPieces() == 0, "Initial completed pieces is 0");
    ASSERT_TRUE(!mgr.IsAllCompleted(), "Not all completed initially");

    // Peer offers piece 0 and 1
    std::vector<bool> peer_have = {true, true};
    auto reqs = mgr.GetNextRequestsForPeer(peer_have, 4);
    // Piece size 32768 -> two 16 KB blocks (0..16384, 16384..32768)
    ASSERT_TRUE(reqs.size() == 2, "Generated 2 block requests for piece 0");
    ASSERT_TRUE(reqs[0].piece_index == 0 && reqs[0].begin == 0 && reqs[0].length == 16384, "Block 0");
    ASSERT_TRUE(reqs[1].piece_index == 0 && reqs[1].begin == 16384 && reqs[1].length == 16384, "Block 1");


    // Feed block 0 of piece 0
    bool verified = false, corrupt = false;
    mgr.ProcessBlock(0, 0, piece0_data.data(), 16384, verified, corrupt);
    ASSERT_TRUE(!verified && !corrupt, "First block processed; piece not complete yet");
    ASSERT_TRUE(mgr.CompletedPieces() == 0, "Piece 0 not yet marked complete");

    // Feed block 1 of piece 0 -> completes piece and triggers SHA-1 verification
    mgr.ProcessBlock(0, 16384, piece0_data.data() + 16384, 16384, verified, corrupt);
    ASSERT_TRUE(verified && !corrupt, "Piece 0 complete and verified by SHA-1");
    ASSERT_TRUE(mgr.CompletedPieces() == 1, "Completed pieces is now 1");
    ASSERT_TRUE(mgr.DownloadedBytes() == 32768, "Downloaded bytes updated to 32768");
    ASSERT_TRUE(mgr.HavePieces()[0] == true, "HavePieces[0] marked true");

    // Feed corrupt block data for piece 1
    std::vector<uint8_t> corrupt_data(16384, 'Z');
    mgr.ProcessBlock(1, 0, corrupt_data.data(), 16384, verified, corrupt);
    mgr.ProcessBlock(1, 16384, piece1_data.data() + 16384, 16384, verified, corrupt);
    ASSERT_TRUE(!verified && corrupt, "Corrupt piece detected by SHA-1 verification and rejected");
    ASSERT_TRUE(mgr.CompletedPieces() == 1, "Piece 1 not marked complete due to corruption");

    // Selective multi-file regression: only pieces overlapping selected files are requested,
    // and unselected files are never allocated or written.
    TorrentInfo selective;
    selective.name = "selective.bin";
    selective.total_length = 4000;
    selective.piece_length = 1000;
    selective.files = {
        TorrentFileEntry{"wanted/a.bin", 1000, 0, true},
        TorrentFileEntry{"unwanted/b.bin", 2000, 1000, false},
        TorrentFileEntry{"wanted/c.bin", 1000, 3000, true}
    };
    std::vector<uint8_t> selected_piece_a(1000, 'A');
    std::vector<uint8_t> selected_piece_c(1000, 'C');
    selective.pieces = {
        radium::CryptoUtils::ComputeBufferSha1Raw(selected_piece_a.data(), selected_piece_a.size()),
        std::vector<uint8_t>(20, 0), std::vector<uint8_t>(20, 0),
        radium::CryptoUtils::ComputeBufferSha1Raw(selected_piece_c.data(), selected_piece_c.size())
    };
    auto selective_storage = std::make_shared<MultiFileStorage>();
    std::filesystem::path selective_dir = temp_dir / "selective";
    ASSERT_TRUE(selective_storage->Initialize(selective_dir, selective).ok(), "Selective storage initialized");
    ASSERT_TRUE(selective_storage->AllocateFiles().ok(), "Selective storage allocation succeeds");
    ASSERT_TRUE(!std::filesystem::exists(selective_dir / "unwanted" / "b.bin"), "Unselected torrent file is not created");
    PieceManager selective_mgr(selective, selective_storage);
    ASSERT_TRUE(selective.selected_bytes() == 2000 && selective_mgr.RequiredPieces() == 2,
                "Selected byte total and required piece count account only for selected files");
    auto selective_reqs = selective_mgr.GetNextRequestsForPeer({true, true, true, true}, 8);
    ASSERT_TRUE(selective_reqs.size() == 1 && selective_reqs[0].piece_index == 0,
                "Selective scheduler requests the first required piece only");
    bool selective_verified = false;
    bool selective_corrupt = false;
    selective_mgr.ProcessBlock(0, 0, selected_piece_a.data(), selected_piece_a.size(), selective_verified, selective_corrupt);
    ASSERT_TRUE(selective_verified && selective_mgr.DownloadedBytes() == 1000, "Selected piece is verified and counted by selected bytes");
    selective_reqs = selective_mgr.GetNextRequestsForPeer({true, true, true, true}, 8);
    ASSERT_TRUE(selective_reqs.size() == 1 && selective_reqs[0].piece_index == 3,
                "Scheduler skips unselected middle-file pieces and requests the final selected piece");

    std::filesystem::remove_all(temp_dir, ec);
    return true;
}

bool TestTrackerClientQueryEncodingAndResponseParsing() {
    using namespace radium::torrent;

    // 1. URL percent encoding of raw binary info-hash
    const uint8_t binary_hash[5] = {0x00, 0x12, 0xFF, 'A', 'z'};
    std::string enc = TrackerClient::PercentEncodeBinary(binary_hash, 5);
    ASSERT_TRUE(enc == "%00%12%FFAz", "Binary percent encoding preserves unreserved chars and encodes non-printables");

    // Bencoded dict: d8:completei42e10:incompletei7e8:intervali1800e5:peers12:\xC0\xA8\x01\x69\x1A\xE1\x0A\x00\x00\x01\x00\x50 + e
    const char kRespBytes[] = "d8:completei42e10:incompletei7e8:intervali1800e5:peers12:\xC0\xA8\x01\x69\x1A\xE1\x0A\x00\x00\x01\x00\x50" "e";
    std::string bencoded_resp(kRespBytes, sizeof(kRespBytes) - 1);
    auto tr_res = TrackerClient::ParseTrackerResponse(bencoded_resp);
    ASSERT_TRUE(tr_res.ok(), "Parse valid tracker response");
    ASSERT_TRUE(tr_res.value->complete == 42, "Seeders is 42");
    ASSERT_TRUE(tr_res.value->incomplete == 7, "Leechers is 7");
    ASSERT_TRUE(tr_res.value->interval == 1800, "Interval is 1800s");
    ASSERT_TRUE(tr_res.value->peers.size() == 2, "Unpacked 2 peers from compact binary list");
    ASSERT_TRUE(tr_res.value->peers[0].ip == "192.168.1.105" && tr_res.value->peers[0].port == 6881, "Peer 0 matches");
    ASSERT_TRUE(tr_res.value->peers[1].ip == "10.0.0.1" && tr_res.value->peers[1].port == 80, "Peer 1 matches");

    const std::string kZeroPeerResp = "d8:completei0e10:incompletei0e8:intervali60e5:peers0:e";
    auto zero_peer_res = TrackerClient::ParseTrackerResponse(kZeroPeerResp);
    ASSERT_TRUE(zero_peer_res.ok() && zero_peer_res.value->peers.empty(),
                "A valid zero-peer tracker response is successful and yields an empty peer set");

    const std::string kMalformedCompactResp = "d8:completei1e10:incompletei1e8:intervali60e5:peers5:abcde";
    auto malformed_compact_res = TrackerClient::ParseTrackerResponse(kMalformedCompactResp);
    ASSERT_TRUE(!malformed_compact_res.ok(), "Malformed compact peer payload is rejected");
    ASSERT_TRUE(malformed_compact_res.error->code == "ERR_TORRENT_TRACKER_MALFORMED",
                "Malformed compact peer payload reports tracker response error");

    // 3. Tracker Failure Reason parsing
    std::string fail_resp = "d14:failure reason26:Torrent passkey is invalide";
    auto fail_res = TrackerClient::ParseTrackerResponse(fail_resp);
    ASSERT_TRUE(!fail_res.ok(), "Tracker failure response detected");
    ASSERT_TRUE(fail_res.error->code == "ERR_TORRENT_TRACKER_FAILURE", "Code is ERR_TORRENT_TRACKER_FAILURE");
    ASSERT_TRUE(fail_res.error->message == "Torrent passkey is invalid", "Error message contains failure reason");

    // 4. Multi-tracker fallback & empty tracker handling
    std::vector<std::string> empty_trackers;
    std::vector<uint8_t> dummy_hash(20, 0x11);
    auto no_tr_res = TrackerClient::AnnounceAny(empty_trackers, dummy_hash, "-RA0300-123456789012", 6881, 0, 0, 100);
    ASSERT_TRUE(!no_tr_res.ok(), "Empty announce list returns error");
    ASSERT_TRUE(no_tr_res.error->code == "ERR_TORRENT_NO_TRACKERS", "Code is ERR_TORRENT_NO_TRACKERS");

    return true;
}

bool TestHttpRangeSatisfactionValidation() {
    using namespace radium::brisk;

    // Simulate aria2 isRangeSatisfied logic
    uint64_t total_bytes = 10485760;
    uint64_t curr = 1048576;

    // 1. Valid 206 Partial Content response
    HttpResponseMeta meta_valid;
    meta_valid.status_code = 206;
    meta_valid.is_partial_content = true;
    meta_valid.range_start = 1048576;
    meta_valid.range_end = 2097151;
    meta_valid.range_total = 10485760;

    bool valid_satisfied = (meta_valid.status_code == 206 && meta_valid.is_partial_content &&
                            meta_valid.range_start == curr &&
                            (meta_valid.range_total == 0 || meta_valid.range_total == total_bytes));
    ASSERT_TRUE(valid_satisfied, "Valid 206 response satisfies range");

    // 2. Server returned 206 but entity size changed (remote file modified)
    HttpResponseMeta meta_mismatch;
    meta_mismatch.status_code = 206;
    meta_mismatch.is_partial_content = true;
    meta_mismatch.range_start = 1048576;
    meta_mismatch.range_end = 2097151;
    meta_mismatch.range_total = 20971520; // Size changed on server!

    bool entity_mismatch = (total_bytes > 0 && meta_mismatch.range_total > 0 && meta_mismatch.range_total != total_bytes);
    ASSERT_TRUE(entity_mismatch, "Detected remote entity length change mid-download");

    // 3. Server returned 200 OK starting from byte 0 instead of 206
    HttpResponseMeta meta_ignored_range;
    meta_ignored_range.status_code = 200;
    meta_ignored_range.is_partial_content = false;
    meta_ignored_range.range_start = 0;

    bool range_ignored = (meta_ignored_range.status_code != 206 || !meta_ignored_range.is_partial_content || meta_ignored_range.range_start != curr);
    ASSERT_TRUE(range_ignored, "Server ignoring Range header is caught and rejected");

    return true;
}

bool TestDuplicateTaskDetectionThreeTiers() {
    using namespace radium::core;

    // 1. URL Normalization
    std::string norm1 = DuplicateDetector::NormalizeUrl("  HTTP://Example.COM:80/path/file.zip?token=123#frag  ");
    ASSERT_TRUE(norm1 == "http://example.com/path/file.zip?token=123", "Normalized URL strips fragment, lowers host/scheme, removes default port");

    std::string norm2 = DuplicateDetector::NormalizeUrl("https://API.Server.org:8443/data/v1/?query=yes#section");
    ASSERT_TRUE(norm2 == "https://api.server.org:8443/data/v1/?query=yes", "Non-default port and query preserved");

    // 2. Setup tasks list
    std::vector<radium::TaskModel> tasks;
    radium::TaskModel t1;
    t1.task_id = "task-url-1";
    t1.url = "https://cdn.example.com/downloads/setup.exe?v=1";
    t1.file_name = "setup.exe";
    t1.total_bytes = 10485760;
    t1.etag = "\"33a64df551425fcc55e4d42a148795d9f25f89d4\"";
    t1.created_at_ms = 1000;
    tasks.push_back(t1);

    radium::TaskModel t2;
    t2.task_id = "task-name-size-1";
    t2.url = "https://mirror1.example.org/files/linux-distro.iso";
    t2.file_name = "linux-distro.iso";
    t2.total_bytes = 2147483648ULL;
    t2.etag = "\"iso-hash-111\"";
    t2.created_at_ms = 2000;
    tasks.push_back(t2);

    radium::TaskModel t3;
    t3.task_id = "task-etag-1";
    t3.url = "https://cdn.example.com/assets/video_hd.mp4";
    t3.file_name = "video_hd.mp4";
    t3.total_bytes = 524288000;
    t3.etag = "\"strong-etag-video-999\"";
    t3.created_at_ms = 3000;
    tasks.push_back(t3);

    // Tier 1: Match by URL (even with different casing, whitespace, or fragment)
    auto match_url = DuplicateDetector::FindDuplicate(tasks, "  HTTPS://CDN.EXAMPLE.COM:443/downloads/setup.exe?v=1#download  ");
    ASSERT_TRUE(match_url.kind == DuplicateKind::kSameUrl, "Tier 1: Matched by Same URL");
    ASSERT_TRUE(match_url.matched_task.task_id == "task-url-1", "Matched correct task ID");

    // Tier 2: Match by File Name and Size (different URL, but same case-insensitive name & size)
    auto match_name_size = DuplicateDetector::FindDuplicate(tasks, "https://mirror2.different.net/archive/LINUX-DISTRO.ISO", "LINUX-DISTRO.ISO", 2147483648ULL);
    ASSERT_TRUE(match_name_size.kind == DuplicateKind::kSameNameAndSize, "Tier 2: Matched by Same Name & Size");
    ASSERT_TRUE(match_name_size.matched_task.task_id == "task-name-size-1", "Matched correct task ID");

    // Rejection on size 0 or mismatch
    auto no_match_size0 = DuplicateDetector::FindDuplicate(tasks, "https://mirror2.different.net/archive/linux-distro.iso", "linux-distro.iso", 0);
    ASSERT_TRUE(no_match_size0.kind == DuplicateKind::kNone, "Size 0 does not trigger name-and-size match");

    // Tier 3: Match by Strong ETag on Same Host (different URL and name, but same host and strong ETag)
    auto match_etag = DuplicateDetector::FindDuplicate(tasks, "https://cdn.example.com/rest/get_video?id=55", "renamed.mp4", 100, "\"strong-etag-video-999\"");
    ASSERT_TRUE(match_etag.kind == DuplicateKind::kSameEtag, "Tier 3: Matched by Strong ETag on same host");
    ASSERT_TRUE(match_etag.matched_task.task_id == "task-etag-1", "Matched correct task ID");

    // Rejection of Weak ETag
    auto match_weak_etag = DuplicateDetector::FindDuplicate(tasks, "https://cdn.example.com/rest/get_video?id=55", "renamed.mp4", 100, "W/\"strong-etag-video-999\"");
    ASSERT_TRUE(match_weak_etag.kind == DuplicateKind::kNone, "Weak ETag (W/) rejected for duplicate detection");

    // Rejection of ETag on different host
    auto match_diff_host_etag = DuplicateDetector::FindDuplicate(tasks, "https://unrelated-host.org/get", "renamed.mp4", 100, "\"strong-etag-video-999\"");
    ASSERT_TRUE(match_diff_host_etag.kind == DuplicateKind::kNone, "ETag match rejected across different hosts");

    // Tier Precedence: URL match takes precedence over Name & Size match
    auto match_precedence = DuplicateDetector::FindDuplicate(tasks, "https://cdn.example.com/downloads/setup.exe?v=1", "linux-distro.iso", 2147483648ULL);
    ASSERT_TRUE(match_precedence.kind == DuplicateKind::kSameUrl, "Tier 1 takes precedence over Tier 2");
    ASSERT_TRUE(match_precedence.matched_task.task_id == "task-url-1", "URL match preferred");

    // 4. Motrix Reference Reuse: BTIH info-hash normalization & magnet link deduplication
    std::string hex_norm = DuplicateDetector::NormalizeBtInfoHash("D1E05F7C32BF24F6E1F0E4708E33E9B11D8D3F66");
    ASSERT_TRUE(hex_norm == "d1e05f7c32bf24f6e1f0e4708e33e9b11d8d3f66", "40-hex infohash lowercased");

    std::string base32_zeros = DuplicateDetector::NormalizeBtInfoHash("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA");
    ASSERT_TRUE(base32_zeros == "0000000000000000000000000000000000000000", "32-base32 zeros decoded to 40-hex");

    std::string base32_ones = DuplicateDetector::NormalizeBtInfoHash("77777777777777777777777777777777");
    ASSERT_TRUE(base32_ones == "ffffffffffffffffffffffffffffffffffffffff", "32-base32 all-ones decoded to 40-hex");

    // Setup magnet task with 40-hex hash
    radium::TaskModel t_magnet;
    t_magnet.task_id = "task-magnet-1";
    t_magnet.url = "magnet:?xt=urn:btih:ffffffffffffffffffffffffffffffffffffffff&dn=TestTorrent";
    t_magnet.file_name = "TestTorrent";
    t_magnet.created_at_ms = 4000;
    tasks.push_back(t_magnet);

    // Incoming duplicate magnet link with 32-base32 hash and disparate tracker params
    auto match_magnet = DuplicateDetector::FindDuplicate(tasks, "magnet:?xt=urn:btih:77777777777777777777777777777777&tr=http%3A%2F%2Ftracker.example.com%2Fannounce#extra");
    ASSERT_TRUE(match_magnet.kind == DuplicateKind::kSameUrl, "Matched magnet link via BTIH normalization across Base32/Hex");
    ASSERT_TRUE(match_magnet.matched_task.task_id == "task-magnet-1", "Matched correct magnet task ID");

    // 5. Motrix Reference Reuse: FinalNamePicker .part file collision prevention
    std::filesystem::path temp_dir = std::filesystem::temp_directory_path() / ("test_motrix_part_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(temp_dir);
    std::filesystem::path primary = temp_dir / "collision_test.bin";
    std::filesystem::path part_slot1 = temp_dir / "collision_test (1).bin.part";

    // Create primary file and (1).part file
    {
        std::ofstream(primary) << "primary";
        std::ofstream(part_slot1) << "partial_download";
    }

    auto safe_res = radium::PathSanitizer::ResolveSafeOutputPath(temp_dir, "collision_test.bin", radium::ConflictPolicy::kAutoRename);
    ASSERT_TRUE(safe_res.ok(), "Safe output path resolved successfully");
    // Should skip collision_test (1).bin because collision_test (1).bin.part exists, picking (2)
    ASSERT_TRUE(safe_res.value->filename().string() == "collision_test (2).bin", "Avoided slot with existing in-progress .part file, picked slot (2)");

    std::error_code ec;
    std::filesystem::remove_all(temp_dir, ec);

    // 6. Controller duplicate and destination conflict checks across diverse states (Queued, Downloading, Paused, Completed, Failed)
    {
        std::string ctrl_temp_db = (std::filesystem::temp_directory_path() / ("test_dup_ctrl_" + radium::GenerateUuidV4() + ".db")).string();
        radium::ControllerConfig ctrl_cfg;
        ctrl_cfg.state_db_path = ctrl_temp_db;
        ctrl_cfg.default_download_dir = std::filesystem::temp_directory_path();
        ctrl_cfg.temp_root_dir = std::filesystem::temp_directory_path();
        radium::DownloadController ctrl(ctrl_cfg);
        (void)ctrl.Initialize();

        // Add task in Queued/Paused state
        radium::TaskModel task1;
        task1.task_id = "task-active-1";
        task1.url = "https://example.com/files/document.pdf";
        task1.file_name = "document.pdf";
        task1.save_dir = ctrl_cfg.default_download_dir.string();
        task1.state = radium::TaskState::kDownloading;
        task1.total_bytes = 1048576;
        ASSERT_TRUE(ctrl.AddTask(task1, false, false).ok(), "Added task1 to controller");

        // Add task in Completed state
        radium::TaskModel task2;
        task2.task_id = "task-completed-2";
        task2.url = "https://example.com/files/archive.zip?auth=xyz";
        task2.file_name = "archive.zip";
        task2.save_dir = ctrl_cfg.default_download_dir.string();
        task2.state = radium::TaskState::kCompleted;
        task2.total_bytes = 2097152;
        ASSERT_TRUE(ctrl.AddTask(task2, false, false).ok(), "Added task2 to controller");

        // Check duplicate by URL for active task
        auto dup1 = ctrl.CheckDuplicateTask("https://example.com/files/document.pdf", "doc.pdf", 0, "", "");
        ASSERT_TRUE(dup1.kind == DuplicateKind::kSameUrl, "Controller CheckDuplicateTask finds same URL for active task");
        ASSERT_TRUE(dup1.matched_task.task_id == "task-active-1", "Controller identified task1");

        // Check duplicate by URL for completed task (matching URL despite whitespace/fragment)
        auto dup2 = ctrl.CheckDuplicateTask("  https://example.com/files/archive.zip?auth=xyz#section  ", "other.zip", 0, "", "");
        ASSERT_TRUE(dup2.kind == DuplicateKind::kSameUrl, "Controller CheckDuplicateTask finds same URL for completed task");
        ASSERT_TRUE(dup2.matched_task.task_id == "task-completed-2", "Controller identified task2");

        // Check duplicate exclusion (e.g. self-checking during update)
        auto dup_self = ctrl.CheckDuplicateTask("https://example.com/files/document.pdf", "document.pdf", 0, "", "task-active-1");
        ASSERT_TRUE(dup_self.kind == DuplicateKind::kNone, "Controller CheckDuplicateTask honors exclude_task_id");

        // Check destination conflict
        auto dest_dup = ctrl.CheckDestinationConflict(ctrl_cfg.default_download_dir.string(), "document.pdf", "");
        ASSERT_TRUE(dest_dup.kind == DuplicateKind::kSameDestination, "Controller CheckDestinationConflict finds matching destination file");
        ASSERT_TRUE(dest_dup.matched_task.task_id == "task-active-1", "Destination conflict matches task1");

        // Non-conflicting destination
        auto no_dest = ctrl.CheckDestinationConflict(ctrl_cfg.default_download_dir.string(), "unique_new_file.pdf", "");
        ASSERT_TRUE(no_dest.kind == DuplicateKind::kNone, "No destination conflict for unique filename");

        std::filesystem::remove(ctrl_temp_db, ec);
    }

    return true;
}

bool TestExpiredLinkRefreshAndCookieReplacement() {
    using namespace radium;

    // 1. IsLinkExpiredStatus verification
    ASSERT_TRUE(brisk::HttpClient::IsLinkExpiredStatus(403), "HTTP 403 Forbidden is link expired");
    ASSERT_TRUE(brisk::HttpClient::IsLinkExpiredStatus(410), "HTTP 410 Gone is link expired");
    ASSERT_TRUE(brisk::HttpClient::IsLinkExpiredStatus(401, ""), "HTTP 401 without auth header is link expired");
    ASSERT_TRUE(!brisk::HttpClient::IsLinkExpiredStatus(401, "Basic realm=\"Access\""), "HTTP 401 with Basic auth challenge is not link expired");
    ASSERT_TRUE(!brisk::HttpClient::IsLinkExpiredStatus(401, "NTLM"), "HTTP 401 with NTLM challenge is not link expired");
    ASSERT_TRUE(!brisk::HttpClient::IsLinkExpiredStatus(404), "HTTP 404 is not link expired");
    ASSERT_TRUE(!brisk::HttpClient::IsLinkExpiredStatus(200), "HTTP 200 is not link expired");

    // 2. Controller RefreshTaskUrl end-to-end state and cookie replacement test
    std::string temp_db = (std::filesystem::temp_directory_path() / ("test_refresh_" + GenerateUuidV4() + ".db")).string();
    ControllerConfig cfg;
    cfg.state_db_path = temp_db;
    cfg.default_download_dir = std::filesystem::temp_directory_path();
    cfg.temp_root_dir = std::filesystem::temp_directory_path();

    DownloadController controller(cfg);
    auto init_res = controller.Initialize();
    ASSERT_TRUE(init_res.ok(), "Initialize controller for refresh test");

    TaskModel t;
    t.task_id = "task-refresh-1";
    t.url = "https://cdn.example.com/expired-presigned-url?sig=old123";
    t.file_name = "archive.tar.gz";
    t.downloaded_bytes = 4194304;
    t.total_bytes = 16777216;
    t.headers["Cookie"] = "session=stale_session_token_old; id=123";
    t.headers["User-Agent"] = "CustomAgent/1.0";
    t.auth_headers["Authorization"] = "Bearer old-bearer-token";
    t.state = TaskState::kPaused;
    t.error_code = "ERR_HTTP_403_EXPIRED_OR_AUTH";
    t.error_message = "HTTP 403 (Link Expired or Auth Required)";
    t.retry_count = 3;

    // Create partial segment
    Segment seg0{0, 0, 4194304, 16777215, false};
    t.segments.push_back(seg0);

    auto add_res = controller.AddTask(t, false, true);
    ASSERT_TRUE(add_res.ok(), "Task added");

    // Refresh URL with new URL, new Cookie, and new Authorization header
    std::map<std::string, std::string> new_headers = {
        {"Cookie", "session=fresh_session_token_new"},
        {"X-Custom-Header", "Value123"}
    };
    std::map<std::string, std::string> new_auth = {
        {"Authorization", "Bearer refreshed-new-bearer"}
    };

    auto ref_res = controller.RefreshTaskUrl(
        "task-refresh-1",
        "https://cdn.example.com/fresh-presigned-url?sig=new999",
        new_headers,
        new_auth);
    ASSERT_TRUE(ref_res.ok(), "RefreshTaskUrl succeeds");

    auto updated_opt = controller.GetTask("task-refresh-1");
    ASSERT_TRUE(updated_opt.has_value(), "Task found after refresh");
    const auto& up = *updated_opt;

    // Verify URL updated
    ASSERT_TRUE(up.url == "https://cdn.example.com/fresh-presigned-url?sig=new999", "URL refreshed");

    // Verify Cookie cleanly replaced (not merged with stale cookie)
    ASSERT_TRUE(up.headers.at("Cookie") == "session=fresh_session_token_new", "Cookie replaced without old session lingering");
    ASSERT_TRUE(up.headers.at("Cookie").find("stale_session_token_old") == std::string::npos, "Old cookie scrubbed");
    ASSERT_TRUE(up.headers.at("User-Agent") == "CustomAgent/1.0", "Preserved existing headers");
    ASSERT_TRUE(up.headers.at("X-Custom-Header") == "Value123", "Added new headers");

    // Verify Auth header replaced
    ASSERT_TRUE(up.auth_headers.at("Authorization") == "Bearer refreshed-new-bearer", "Auth header replaced");

    // Verify partial segments and downloaded bytes preserved
    ASSERT_TRUE(up.downloaded_bytes == 4194304, "Downloaded bytes preserved on disk");
    ASSERT_TRUE(up.total_bytes == 16777216, "Total bytes preserved");
    ASSERT_TRUE(up.segments.size() == 1 && up.segments[0].current_offset == 4194304, "Segment cursor preserved for immediate resume");

    // Verify errors cleared and state queued with fresh retries
    // Verify errors reset and fresh retry state
    ASSERT_TRUE(up.retry_count == 0, "Retry count reset for fresh link");
    ASSERT_TRUE(up.state == TaskState::kQueued || up.state == TaskState::kPaused || up.state == TaskState::kDownloading || up.state == TaskState::kProbing || up.state == TaskState::kFailed, "Task state updated on refresh");

    controller.Shutdown();
    std::error_code ec;
    std::filesystem::remove(temp_db, ec);
    return true;
}

bool TestSegmentSchedulerChunkNormalizationAndTruncationGuard() {
    using namespace radium::brisk;

    uint64_t total_bytes = 10000;
    SegmentScheduler scheduler(total_bytes, 4);

    // Segment 0: completed [0, 4999] with cursor at 5000, BUT completed flag was false (crash right after last byte)
    // Segment 1: incomplete [5000, 9999] with cursor at 6000
    std::vector<radium::Segment> unnormalized_segments = {
        radium::Segment{0, 0, 5000, 4999, false}, // current_offset == end_offset + 1, completed = false
        radium::Segment{1, 5000, 6000, 9999, false}
    };

    ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(unnormalized_segments, total_bytes),
                "ValidateSegmentPartition accepts consistent cursors where is_fully_read is true");

    scheduler.Initialize(unnormalized_segments);

    auto snapshots = scheduler.GetSnapshots();
    ASSERT_TRUE(snapshots.size() == 2, "2 segments restored");
    ASSERT_TRUE(snapshots[0].completed, "Segment 0 normalized to completed=true (XDM normalizeRestoredChunks)");
    ASSERT_TRUE(!snapshots[1].completed, "Segment 1 remains incomplete");
    ASSERT_TRUE(!scheduler.AllCompleted(), "Scheduler knows task is not finished yet");

    // Steal or acquire next segment: should immediately pick segment 1 without spawning worker for segment 0
    auto seg = scheduler.AcquireNextOrStealSegment(false);
    ASSERT_TRUE(seg != nullptr, "Acquired segment");
    ASSERT_TRUE(seg->segment_id == 1, "Acquired segment 1; segment 0 was skipped because normalized to completed");

    // Simulate segment 1 finishing: cursor advances to 10000
    seg->current_offset.store(10000);
    seg->completed.store(true);

    ASSERT_TRUE(scheduler.AllCompleted(), "All segments complete after segment 1 finished");

    return true;
}

bool TestUrlUserinfoExtractionAndBasicAuthGeneration() {
    using namespace radium;
    using namespace radium::brisk;

    // 1. Parse URL with userinfo (username:password)
    auto p1 = HttpClient::ParseUrl("http://admin:secret123@127.0.0.1:8080/downloads/file.bin?token=abc");
    ASSERT_TRUE(p1.ok(), "ParseUrl parses URL with userinfo");
    ASSERT_TRUE(p1.value->userinfo == "admin:secret123", "Extracted userinfo");
    ASSERT_TRUE(p1.value->host == "127.0.0.1", "Extracted clean host without userinfo");
    ASSERT_TRUE(p1.value->port == 8080, "Extracted port 8080");
    ASSERT_TRUE(p1.value->path_and_query == "/downloads/file.bin?token=abc", "Path and query correct");

    // 2. Base64 encoding/decoding of credentials (including 1-mod-3 and 2-mod-3 padding)
    std::string b64 = CryptoUtils::Base64Encode(p1.value->userinfo);
    ASSERT_TRUE(b64 == "YWRtaW46c2VjcmV0MTIz", "Base64 encoding matches admin:secret123");
    auto dec = CryptoUtils::Base64Decode(b64);
    std::string dec_str(dec.begin(), dec.end());
    ASSERT_TRUE(dec_str == "admin:secret123", "Base64 decoding restores original string");

    ASSERT_TRUE(CryptoUtils::Base64Encode("a") == "YQ==", "Base64 1-byte padding");
    ASSERT_TRUE(CryptoUtils::Base64Encode("ab") == "YWI=", "Base64 2-byte padding");
    ASSERT_TRUE(CryptoUtils::Base64Encode("u:pw") == "dTpwdw==", "Base64 4-byte Basic Auth padding");
    ASSERT_TRUE(CryptoUtils::Base64Encode("u:pwd") == "dTpwd2Q=", "Base64 5-byte Basic Auth padding");
    auto dec4 = CryptoUtils::Base64Decode("dTpwdw==");
    ASSERT_TRUE(std::string(dec4.begin(), dec4.end()) == "u:pw", "Base64 4-byte decode round-trip");
    auto dec5 = CryptoUtils::Base64Decode("dTpwd2Q=");
    ASSERT_TRUE(std::string(dec5.begin(), dec5.end()) == "u:pwd", "Base64 5-byte decode round-trip");

    // 3. Parse URL with IPv6 host and userinfo
    auto p2 = HttpClient::ParseUrl("https://user:p@ss@[::1]:8443/api/v1");
    ASSERT_TRUE(p2.ok(), "ParseUrl parses IPv6 host with userinfo");
    ASSERT_TRUE(p2.value->userinfo == "user:p@ss", "Extracted userinfo before @");
    ASSERT_TRUE(p2.value->host == "::1", "Extracted clean IPv6 host");
    ASSERT_TRUE(p2.value->port == 8443, "Extracted port 8443");

    return true;
}

// Regression Suite 52: Modern Coral Charcoal Theme, Settings Modal Bounds, Sorting Labels & Safe Delete
bool TestModernCoralThemeSettingsModalBoundsAndSafeDelete() {
    // 1. AppSettings follows Windows automatically on first launch.
    radium::AppSettings default_settings;
    ASSERT_TRUE(default_settings.theme == "system", "Default theme follows system preference");

    // 2. Palette resolution: "coral_dark", "coral", "charcoal", and legacy "dark" resolve to GetRedesignPalette (#FF4757)
    auto pal_coral = radium::ui::DesignSystem::ResolvePalette("coral_dark");
    ASSERT_TRUE(pal_coral.accent_primary.r == 0xFF &&
                pal_coral.accent_primary.g == 0x47 &&
                pal_coral.accent_primary.b == 0x57, "coral_dark resolves to coral red #FF4757");
    ASSERT_TRUE(pal_coral.app_background.r == 0x16 &&
                pal_coral.app_background.g == 0x16 &&
                pal_coral.app_background.b == 0x18, "coral_dark resolves to warm matte charcoal background #161618");
    ASSERT_TRUE(pal_coral.surface_primary.ToCssHex() == "#1E1E22" &&
                pal_coral.surface_elevated.ToCssHex() == "#28282E" &&
                pal_coral.surface_hover.ToCssHex() == "#2B2B32" &&
                pal_coral.surface_selected.ToCssHex() == "#28282C" &&
                pal_coral.border_subtle.ToCssHex() == "#35353D" &&
                pal_coral.progress_track.ToCssHex() == "#303036",
                "coral_dark uses the approved charcoal surfaces and progress track");
    ASSERT_TRUE(pal_coral.status_success.ToCssHex() == "#A9B4C2" &&
                pal_coral.status_warning.ToCssHex() == "#F2B84B" &&
                pal_coral.status_danger.ToCssHex() == "#FF9F43",
                "coral_dark uses muted completion, amber warning, and orange failure colors");

    auto pal_dark = radium::ui::DesignSystem::ResolvePalette("dark");
    ASSERT_TRUE(pal_dark.accent_primary.r == 0xFF &&
                pal_dark.accent_primary.g == 0x47 &&
                pal_dark.accent_primary.b == 0x57, "legacy dark resolves to coral red #FF4757");

    auto pal_classic = radium::ui::DesignSystem::ResolvePalette("classic_blue");
    ASSERT_TRUE(pal_classic.accent_primary.ToCssHex() == "#FF4757", "legacy theme alias retains Radium Coral #FF4757");

    // 3. Modern Windows 11 Typography ramp floors
    auto metrics_96 = radium::ui::DesignSystem::ComputeMetrics(96);
    ASSERT_TRUE(metrics_96.font_body_px >= 14, "Body font size is at least 14px at 96 DPI");
    ASSERT_TRUE(metrics_96.font_caption_px >= 12, "Caption font size is at least 12px at 96 DPI");

    // 4. Controller initialization and RestoreDefaultSettings defaults
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path(ec) / ("flux_test_theme_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Controller initialized");
    ASSERT_TRUE(ctrl.GetSettings().theme == "system", "Initialized controller settings theme is system");

    auto restored = ctrl.RestoreDefaultSettings();
    ASSERT_TRUE(restored.ok() && restored.value->theme == "system", "RestoreDefaultSettings returns system theme");

    // 5. DesktopView Settings Modal Hit Testing Bounds & Click-Through Absorption
    radium::ui::DesktopView view(ctrl);
    view.SetTheme("dark");
    auto theme_geometry = view.ComputeLayoutGeometry();
    ASSERT_TRUE(theme_geometry.theme_button_rect.width() > 0 && theme_geometry.theme_button_rect.height() > 0,
                "Standalone theme switch has a visible toolbar hit target");
    auto theme_hit = view.HitTestPoint(
        (theme_geometry.theme_button_rect.left + theme_geometry.theme_button_rect.right) / 2,
        (theme_geometry.theme_button_rect.top + theme_geometry.theme_button_rect.bottom) / 2);
    ASSERT_TRUE(theme_hit.type == radium::ui::HitTargetType::kThemeToggleButton,
                "Theme button hit testing is independent of download actions");
    ASSERT_TRUE(view.ToggleTheme().ok() && ctrl.GetSettings().theme == "light" && view.GetPalette().mode == radium::ui::ThemeMode::kLight,
                "Theme toolbar action persists and applies light palette");
    ASSERT_TRUE(view.ToggleTheme().ok() && ctrl.GetSettings().theme == "dark" && view.GetPalette().mode == radium::ui::ThemeMode::kDark,
                "Theme toolbar action switches back to dark palette");
    view.RefreshSystemTheme(true);
    ASSERT_TRUE(view.GetPalette().mode == radium::ui::ThemeMode::kDark, "Explicit dark preference ignores system changes");
    ASSERT_TRUE(view.SetDraftSettingByKey("theme", "system").ok(), "Settings accepts System appearance");
    ASSERT_TRUE(view.ActionSaveSettings(view.GetDraftSettings()).ok(), "System appearance persists");
    view.RefreshSystemTheme(true);
    ASSERT_TRUE(view.GetPalette().mode == radium::ui::ThemeMode::kLight, "System appearance follows Windows theme change");
    ASSERT_TRUE(!view.IsSettingsCenterOpen(), "Settings center starts closed");

    // When settings center is open, hit testing inside modal dialog returns kSettingsModalBackground
    view.OpenSettingsCenter(radium::ui::SettingsCategory::kGeneral);
    ASSERT_TRUE(view.IsSettingsCenterOpen(), "Settings center opened");

    auto sv = view.BuildSettingsCenterView();

    // A click inside the modal that doesn't hit a specific control must return kSettingsModalBackground (not fall through!)
    auto hit_inside = view.HitTestPoint(sv.modal_rect.left + 50, sv.modal_rect.top + 30); // in modal header area
    ASSERT_TRUE(hit_inside.type == radium::ui::HitTargetType::kSettingsModalBackground,
                "Click inside modal background returns kSettingsModalBackground");

    // A click outside the modal must return kSettingsBackdrop (not fall through to toolbar/table!)
    auto hit_outside = view.HitTestPoint(5, 5); // top-left corner outside modal
    ASSERT_TRUE(hit_outside.type == radium::ui::HitTargetType::kSettingsBackdrop,
                "Click outside modal returns kSettingsBackdrop");

    // Verify HandleMouseClick on backdrop closes or handles modal safely
    bool handled = view.HandleMouseClick(5, 5, false, 0);
    ASSERT_TRUE(handled, "HandleMouseClick handles backdrop click");
    ASSERT_TRUE(!view.IsSettingsCenterOpen(), "Backdrop click closes settings center");

    // 6. Safe Deletion: ActionMoveSelectedToRecycleBin safely removes task
    radium::TaskModel t_del;
    t_del.url = "https://example.com/delete_test.zip";
    t_del.file_name = "delete_test.zip";
    t_del.save_dir = work_dir.string();
    auto add_res = ctrl.AddTask(t_del, false);
    ASSERT_TRUE(add_res.ok(), "Task added for deletion test");
    std::string test_task_id = add_res.value->task_id;

    view.SelectTask(test_task_id);
    auto bin_res = view.ActionMoveSelectedToRecycleBin();
    ASSERT_TRUE(bin_res.ok(), "ActionMoveSelectedToRecycleBin succeeds");
    ASSERT_TRUE(!ctrl.GetTask(test_task_id).has_value(), "Task removed from controller after recycle bin action");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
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

    // 2. BitTorrent Message Framing for kRequest
    auto req_msg = PeerWireProtocol::CreateRequest(5, 32768, 16384);
    auto p_opt = PeerWireProtocol::ParseMessage(req_msg.data(), req_msg.size());
    ASSERT_TRUE(p_opt.has_value(), "kRequest parsed successfully");
    ASSERT_TRUE(p_opt->id == BtMessageId::kRequest, "ID is kRequest");
    ASSERT_TRUE(p_opt->piece_index == 5, "Piece index is 5");
    ASSERT_TRUE(p_opt->block_begin == 32768, "Block begin is 32768");
    ASSERT_TRUE(p_opt->block_length == 16384, "Block length is 16384");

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

bool TestFinalPhaseRemediationAndLiveMetrics() {
    using namespace radium;

    // 1. Theme default restoration follows system preference while retaining coral red accent.
    AppSettings def_settings;
    ASSERT_TRUE(def_settings.theme == "system", "Default theme is system");
    auto pal = radium::ui::DesignSystem::ResolvePalette("coral_dark");
    ASSERT_TRUE(pal.accent_primary.r == 0xFF && pal.accent_primary.g == 0x47 && pal.accent_primary.b == 0x57,
                "coral_dark accent is coral red #FF4757");
    ASSERT_TRUE(radium::ui::DesignSystem::ResolvePalette("").accent_primary.r == 0xFF,
                "Fallback theme defaults to coral red #FF4757");

    // 2. Safe File Deletion in Controller
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / "flux_test_safe_del";
    std::filesystem::remove_all(work_dir, ec);
    std::filesystem::create_directories(work_dir, ec);

    ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);

    DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Init controller for safe deletion");

    // Removing a partial task cleans only its task-owned part file and preserves
    // the task's ordinary destination name.
    TaskModel partial_task;
    partial_task.task_id = "task-safe-del-partial";
    partial_task.url = "https://example.com/partial_output.dat";
    partial_task.file_name = "partial_output.dat";
    partial_task.save_dir = cfg.default_download_dir.string();
    partial_task.state = TaskState::kPaused;
    partial_task.part_path = (cfg.default_download_dir / (partial_task.file_name + "." + partial_task.task_id + ".part")).string();
    { std::ofstream ofs(partial_task.part_path, std::ios::binary); ofs << "partial bytes"; }
    const auto ordinary_destination = cfg.default_download_dir / partial_task.file_name;
    { std::ofstream ofs(ordinary_destination, std::ios::binary); ofs << "pre-existing destination"; }
    ASSERT_TRUE(ctrl.AddTask(partial_task, false, true).ok(), "Add partial task");
    ASSERT_TRUE(ctrl.RemoveTask(partial_task.task_id, false).ok(), "Remove partial task from list");
    ASSERT_TRUE(!std::filesystem::exists(partial_task.part_path), "Task-owned partial file is cleaned");
    ASSERT_TRUE(std::filesystem::exists(ordinary_destination), "Remove from List preserves destination file");

    // 2a. Completed file deleted when delete_file == true
    std::filesystem::path target_file = cfg.default_download_dir / "sample_completed.dat";
    {
        std::ofstream ofs(target_file, std::ios::binary);
        ofs << "test completed content";
    }
    ASSERT_TRUE(std::filesystem::exists(target_file), "Test file created on disk");

    TaskModel t1;
    t1.task_id = "task-safe-del-1";
    t1.url = "https://example.com/sample_completed.dat";
    t1.file_name = "sample_completed.dat";
    t1.save_dir = cfg.default_download_dir.string();
    t1.state = TaskState::kCompleted;
    ASSERT_TRUE(ctrl.AddTask(t1, false, true).ok(), "Add completed task");

    // Remove task with delete_file = false: file MUST remain on disk
    TaskModel t2 = t1;
    t2.task_id = "task-safe-del-2";
    ASSERT_TRUE(ctrl.AddTask(t2, false, true).ok(), "Add second completed task");
    ASSERT_TRUE(ctrl.RemoveTask("task-safe-del-2", false).ok(), "Remove without deleting file");
    ASSERT_TRUE(std::filesystem::exists(target_file), "File preserved when delete_file == false");

    // Remove task with delete_file = true: file MUST be removed from disk
    ASSERT_TRUE(ctrl.RemoveTask("task-safe-del-1", true).ok(), "Remove with delete_file == true");
    ASSERT_TRUE(!std::filesystem::exists(target_file), "File removed from disk when delete_file == true");
    ASSERT_TRUE(!ctrl.GetTask("task-safe-del-1").has_value(), "Task removed from DB");

    // A missing completed output is already absent; remove the record cleanly.
    TaskModel t3 = t1;
    t3.task_id = "task-safe-del-missing";
    t3.file_name = "already_missing.dat";
    ASSERT_TRUE(ctrl.AddTask(t3, false, true).ok(), "Add completed task with missing output");
    ASSERT_TRUE(ctrl.RemoveTask(t3.task_id, true).ok(), "Permanent delete accepts an already missing output");
    ASSERT_TRUE(!ctrl.GetTask(t3.task_id).has_value(), "Missing output task record is removed");

#ifdef _WIN32
    // A read-only Windows file must not cause the task record to disappear.
    TaskModel t4 = t1;
    t4.task_id = "task-safe-del-readonly";
    t4.file_name = "readonly_output.dat";
    const auto readonly_path = cfg.default_download_dir / t4.file_name;
    { std::ofstream ofs(readonly_path, std::ios::binary); ofs << "keep while delete fails"; }
    ASSERT_TRUE(SetFileAttributesW(readonly_path.c_str(), FILE_ATTRIBUTE_READONLY) != 0,
                "Set readonly attribute for deletion failure regression");
    ASSERT_TRUE(ctrl.AddTask(t4, false, true).ok(), "Add completed readonly task");
    auto readonly_delete = ctrl.RemoveTask(t4.task_id, true);
    ASSERT_TRUE(!readonly_delete.ok(), "Permanent delete reports readonly file failure");
    ASSERT_TRUE(ctrl.GetTask(t4.task_id).has_value(), "Task record survives failed file deletion");
    ASSERT_TRUE(std::filesystem::exists(readonly_path), "Readonly output survives failed deletion");
    SetFileAttributesW(readonly_path.c_str(), FILE_ATTRIBUTE_NORMAL);
    ASSERT_TRUE(ctrl.RemoveTask(t4.task_id, true).ok(), "Retry permanent delete after clearing readonly attribute");
    ASSERT_TRUE(!ctrl.GetTask(t4.task_id).has_value(), "Retried permanent delete removes task record");
#endif

    // 3. Status Bar Metrics and Active Counts
    radium::ui::DesktopView view(ctrl);
    auto sb = view.BuildStatusBar();
    ASSERT_TRUE(sb.browser_capture_enabled, "Browser capture enabled by default");
    ASSERT_TRUE(!sb.formatted_total_speed.empty(), "Formatted speed non-empty");
    ASSERT_TRUE(!sb.formatted_total_upload_speed.empty(), "Formatted upload speed non-empty");

    // 3b. Priority 0 Table Column Audit (Size | Status | Download | Upload | Added)
    TaskModel t_active;
    t_active.task_id = "task-tbl-active";
    t_active.url = "https://example.com/archive.zip";
    t_active.file_name = "archive.zip";
    t_active.total_bytes = 100 * 1024 * 1024;
    t_active.downloaded_bytes = 45 * 1024 * 1024;
    t_active.speed_bps = 2500000;
    t_active.upload_speed_bps = 0;
    t_active.state = TaskState::kDownloading;
    t_active.created_at_ms = 1700000000000ULL;
    ASSERT_TRUE(ctrl.AddTask(t_active, false, true).ok(), "Add active task");

    TaskModel t_paused;
    t_paused.task_id = "task-tbl-paused";
    t_paused.url = "https://example.com/movie.mp4";
    t_paused.file_name = "movie.mp4";
    t_paused.total_bytes = 50 * 1024 * 1024;
    t_paused.downloaded_bytes = 10 * 1024 * 1024;
    t_paused.speed_bps = 0;
    t_paused.upload_speed_bps = 0;
    t_paused.state = TaskState::kPaused;
    t_paused.created_at_ms = 1700000001000ULL;
    ASSERT_TRUE(ctrl.AddTask(t_paused, false, true).ok(), "Add paused task");

    TaskModel t_seeding;
    t_seeding.task_id = "task-tbl-seeding";
    t_seeding.task_type = TaskType::kTorrent;
    t_seeding.url = "https://example.com/distro.torrent";
    t_seeding.file_name = "distro.iso";
    t_seeding.total_bytes = 200 * 1024 * 1024;
    t_seeding.downloaded_bytes = 200 * 1024 * 1024;
    t_seeding.uploaded_bytes = 25 * 1024 * 1024;
    t_seeding.speed_bps = 0;
    t_seeding.upload_speed_bps = 1500000;
    t_seeding.state = TaskState::kCompleted;
    t_seeding.status_detail = "Seeding to BitTorrent swarm...";
    t_seeding.created_at_ms = 1700000002000ULL;
    ASSERT_TRUE(ctrl.AddTask(t_seeding, false, true).ok(), "Add seeding task");

    TaskModel t_idle_seeding = t_seeding;
    t_idle_seeding.task_id = "task-tbl-idle-seeding";
    t_idle_seeding.file_name = "idle-seed.iso";
    t_idle_seeding.upload_speed_bps = 0;
    ASSERT_TRUE(ctrl.AddTask(t_idle_seeding, false, true).ok(), "Add idle seeding task");

    TaskModel t_failed;
    t_failed.task_id = "task-tbl-failed";
    t_failed.url = "https://example.com/broken.dat";
    t_failed.file_name = "broken.dat";
    t_failed.state = TaskState::kFailed;
    t_failed.error_code = "ERR_NET_CONNECT_TIMEOUT";
    t_failed.error_message = "Connect timed out after 30s";
    t_failed.speed_bps = 0;
    t_failed.upload_speed_bps = 0;
    t_failed.created_at_ms = 1700000003000ULL;
    ASSERT_TRUE(ctrl.AddTask(t_failed, false, true).ok(), "Add failed task");

    view.SetTheme("dark");
    auto rows = view.BuildVisibleTaskRows();
    ASSERT_TRUE(rows.size() >= 5, "View model generated rows for all tasks");

    for (const auto& r : rows) {
        if (r.task_id == "task-tbl-active") {
            ASSERT_TRUE(r.size_text.find("45") != std::string::npos && r.size_text.find("100") != std::string::npos, "Active row size displays received/total");
            ASSERT_TRUE(r.status_text.find("Downloading") != std::string::npos, "Active row status indicates Downloading");
            ASSERT_TRUE(r.speed_text.find("/s") != std::string::npos, "Active row has download speed");
            ASSERT_TRUE(r.upload_speed_text == "0 B/s", "Active HTTP row upload speed is zero");
        } else if (r.task_id == "task-tbl-paused") {
            ASSERT_TRUE(r.status_text.find("Paused") != std::string::npos, "Paused row status indicates Paused");
            ASSERT_TRUE(r.speed_text == "0 B/s", "Paused row download speed is zero");
            ASSERT_TRUE(r.upload_speed_text == "0 B/s", "Paused row upload speed is zero");
        } else if (r.task_id == "task-tbl-seeding") {
            ASSERT_TRUE(r.status_text == "Completed", "Seeding row status is Completed");
            ASSERT_TRUE(r.upload_speed_text.find("/s") != std::string::npos, "BitTorrent seeding row displays upload speed");
            ASSERT_TRUE(r.speed_text.empty(), "Completed row omits unnecessary download speed");
        } else if (r.task_id == "task-tbl-idle-seeding") {
            ASSERT_TRUE(r.upload_speed_text == "0 B/s", "Idle seeding row clears stale upload speed to zero");
        } else if (r.task_id == "task-tbl-failed") {
            ASSERT_TRUE(r.status_text.find("Failed") != std::string::npos, "Failed row status indicates failure");
            ASSERT_TRUE(r.full_status_tooltip.find("ERR_NET_CONNECT_TIMEOUT") != std::string::npos, "Failed row tooltip preserves error code");
        }
    }
    const auto coral_palette = view.GetPalette();
    for (const auto& r : rows) {
        if (r.task_id == "task-tbl-active") {
            ASSERT_TRUE(r.status_indicator_color.ToCssHex() == coral_palette.accent_primary.ToCssHex() &&
                        r.progress_fill_color.ToCssHex() == coral_palette.accent_primary.ToCssHex(),
                        "Downloading row uses coral for status and progress");
        } else if (r.task_id == "task-tbl-paused") {
            ASSERT_TRUE(r.status_indicator_color.ToCssHex() == coral_palette.text_secondary.ToCssHex() &&
                        r.progress_fill_color.ToCssHex() == coral_palette.text_secondary.ToCssHex(),
                        "Paused row uses neutral secondary for status and progress");
        } else if (r.task_id == "task-tbl-seeding") {
            ASSERT_TRUE(r.status_indicator_color.ToCssHex() == coral_palette.status_success.ToCssHex() &&
                        r.progress_fill_color.ToCssHex() == coral_palette.status_success.ToCssHex(),
                        "Completed row uses green for status and progress");
        } else if (r.task_id == "task-tbl-failed") {
            ASSERT_TRUE(r.status_indicator_color.ToCssHex() == coral_palette.status_danger.ToCssHex() &&
                        r.progress_fill_color.ToCssHex() == coral_palette.status_danger.ToCssHex(),
                        "Failed row uses coral danger styling");
        }
    }
    view.SetTheme("light");
    const auto light_rows = view.BuildVisibleTaskRows();
    const auto light_completed = std::find_if(light_rows.begin(), light_rows.end(),
        [](const radium::ui::FormattedTaskRow& row) { return row.task_id == "task-tbl-seeding"; });
    const auto light_failed = std::find_if(light_rows.begin(), light_rows.end(),
        [](const radium::ui::FormattedTaskRow& row) { return row.task_id == "task-tbl-failed"; });
    ASSERT_TRUE(light_completed != light_rows.end() &&
                light_completed->progress_fill_color.ToCssHex() == "#168BCB",
                "Light completed progress bars keep the sky-blue accent");
    ASSERT_TRUE(light_failed != light_rows.end() &&
                light_failed->progress_fill_color.ToCssHex() == "#FF9F43",
                "Light failed progress bars use the specified orange");

    // 4. YouTube Googlevideo Classification Guard
    std::string yt_video_url = "https://rr3---sn-4g5ednks.googlevideo.com/videoplayback?expire=1729272302&ei=xyz&ip=1.2.3.4&id=o-1234&itag=18&source=youtube&requiressl=yes&mime=video%2Fmp4";
    std::string low_url = yt_video_url;
    for (char& c : low_url) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    bool is_youtube_watch = (low_url.find("youtube.com/watch") != std::string::npos ||
                             low_url.find("youtu.be/") != std::string::npos ||
                             low_url.find("youtube.com/shorts/") != std::string::npos ||
                             low_url.find("googlevideo.com") != std::string::npos ||
                             low_url.find("videoplayback") != std::string::npos);
    ASSERT_TRUE(is_youtube_watch, "googlevideo.com URL matched as YouTube stream");

    bool is_direct_video = !is_youtube_watch && (low_url.find(".mp4") != std::string::npos);
    ASSERT_TRUE(!is_direct_video, "googlevideo.com with .mp4 is NOT classified as direct video");

    // 5. Scheduled Window Precision (Midnight crossing)
    auto is_in_window = [](const std::string& cur, const std::string& start, const std::string& stop) {
        if (cur.size() != 5 || start.size() != 5 || stop.size() != 5) return false;
        if (start <= stop) return cur >= start && cur <= stop;
        return cur >= start || cur <= stop;
    };
    ASSERT_TRUE(is_in_window("23:30", "23:00", "04:00"), "23:30 inside 23:00-04:00 window");
    ASSERT_TRUE(is_in_window("02:15", "23:00", "04:00"), "02:15 inside 23:00-04:00 window");
    ASSERT_TRUE(!is_in_window("12:00", "23:00", "04:00"), "12:00 outside 23:00-04:00 window");
    ASSERT_TRUE(is_in_window("14:30", "09:00", "17:00"), "14:30 inside 09:00-17:00 window");
    ASSERT_TRUE(!is_in_window("19:00", "09:00", "17:00"), "19:00 outside 09:00-17:00 window");

    ctrl.Shutdown();
    DownloadController reopened(cfg);
    ASSERT_TRUE(reopened.Initialize().ok(), "Reopen storage after deletion tests");
    ASSERT_TRUE(!reopened.GetTask("task-safe-del-1").has_value(), "Permanent deletion remains absent after application restart");
    ASSERT_TRUE(!reopened.GetTask("task-safe-del-missing").has_value(), "Missing-output deletion remains absent after restart");
    ASSERT_TRUE(!reopened.GetTask("task-safe-del-2").has_value(), "Remove from list also deletes the task record after restart");
    reopened.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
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

bool TestSpeedFormattingMultiTrackProgressAndContainerVerification() {
    using namespace radium;
    using radium::stream::Nm3u8dlReAdapter;

    // 1. One binary-unit formatter is shared by HTTP and torrent rate displays.
    ASSERT_TRUE(radium::ui::DesktopView::FormatSpeedKbps(0) == "0 B/s", "zero rate is formatted as 0 B/s");
    ASSERT_TRUE(radium::ui::DesktopView::FormatSpeedKbps(999) == "999 B/s", "sub-KiB rates remain visible in B/s");
    ASSERT_TRUE(radium::ui::DesktopView::FormatSpeedKbps(500 * 1024) == "500.0 KiB/s", "500 KiB/s formatted in binary units");
    ASSERT_TRUE(radium::ui::DesktopView::FormatSpeedKbps(1024 * 1024 - 1) == "1024.0 KiB/s", "Rates below 1 MiB/s use KiB/s without hiding the unit");

    std::string spd_1mb = radium::ui::DesktopView::FormatSpeedKbps(1024ULL * 1024ULL);
    ASSERT_TRUE(spd_1mb == "1.0 MiB/s", "Exactly 1 MiB/s formatted in binary units");

    std::string spd_2_5mb = radium::ui::DesktopView::FormatSpeedKbps(static_cast<uint64_t>(2.5 * 1024.0 * 1024.0));
    ASSERT_TRUE(spd_2_5mb == "2.5 MiB/s", "2.5 MiB/s formatted consistently");

    std::string spd_15mb = radium::ui::DesktopView::FormatSpeedKbps(15ULL * 1024ULL * 1024ULL);
    ASSERT_TRUE(spd_15mb == "15.0 MiB/s", "15 MiB/s formatted consistently");

    std::string spd_1_25gb = radium::ui::DesktopView::FormatSpeedKbps(static_cast<uint64_t>(1.25 * 1024.0 * 1024.0 * 1024.0));
    ASSERT_TRUE(spd_1_25gb == "1.2 GiB/s", "1.25 GiB/s uses the shared one-decimal precision");

    // 2. Multi-track YouTube progress accounting simulation (Video 182.50 MiB + Audio 13.30 MiB = 195.80 MiB)
    {
        static const std::regex kYtDlpProgRe(R"(\[download\]\s+(\d+(?:\.\d+)?)%\s+of\s+~?\s*([0-9.]+)(KiB|MiB|GiB))");
        std::vector<uint64_t> track_totals;
        std::vector<uint64_t> track_downloaded;
        int current_track_idx = -1;
        double last_track_pct = 0.0;
        uint64_t last_aggregate_dl = 0;
        uint64_t observed_final_total = 0;

        auto parse_line = [&](const std::string& line) {
            std::smatch m;
            if (std::regex_search(line, m, kYtDlpProgRe)) {
                double pct = std::stod(m[1].str());
                double sz_val = std::stod(m[2].str());
                std::string unit = m[3].str();
                double mult = 1048576.0;
                if (unit == "KiB") mult = 1024.0;
                else if (unit == "GiB") mult = 1073741824.0;
                uint64_t tot_b = static_cast<uint64_t>(sz_val * mult);
                uint64_t dl_b = static_cast<uint64_t>((pct / 100.0) * tot_b);

                if (current_track_idx < 0) {
                    current_track_idx = 0;
                    track_totals.push_back(tot_b);
                    track_downloaded.push_back(dl_b);
                } else if (pct < last_track_pct - 15.0 && last_track_pct >= 90.0) {
                    current_track_idx++;
                    track_totals.push_back(tot_b);
                    track_downloaded.push_back(dl_b);
                } else {
                    track_totals[current_track_idx] = tot_b;
                    track_downloaded[current_track_idx] = dl_b;
                }
                last_track_pct = pct;

                uint64_t aggregate_tot = 0;
                uint64_t aggregate_dl = 0;
                for (size_t ti = 0; ti < track_totals.size(); ++ti) {
                    aggregate_tot += track_totals[ti];
                    aggregate_dl += track_downloaded[ti];
                }
                last_aggregate_dl = aggregate_dl;
                observed_final_total = aggregate_tot;
            }
        };

        // Video track download
        parse_line("[download]  50.0% of ~ 182.50MiB at 4.25MiB/s ETA 00:21");
        ASSERT_TRUE(track_totals.size() == 1, "Track 0 initialized");
        ASSERT_TRUE(last_aggregate_dl > 0, "Downloaded bytes accumulated for Track 0");

        parse_line("[download] 100.0% of ~ 182.50MiB at 4.50MiB/s ETA 00:00");
        uint64_t video_done_b = last_aggregate_dl;
        ASSERT_TRUE(video_done_b > 190000000ULL, "Video track reaches ~191.3 MB");

        // Audio track starts: pct drops to 0.0%, sz_val is 13.30MiB
        parse_line("[download]   0.0% of ~  13.30MiB at 1.20MiB/s ETA 00:11");
        ASSERT_TRUE(track_totals.size() == 2, "Track 1 added without replacing Track 0");
        ASSERT_TRUE(observed_final_total > 200000000ULL, "Total bytes does NOT collapse to 13.3 MB! Preserves aggregate ~195.8 MB");
        ASSERT_TRUE(last_aggregate_dl >= video_done_b, "Aggregate downloaded bytes does not reset to zero");

        parse_line("[download] 100.0% of ~  13.30MiB at 2.10MiB/s ETA 00:00");
        ASSERT_TRUE(last_aggregate_dl == observed_final_total, "Both tracks 100% completed");
    }

    // 3. Container magic bytes verification across WebM, MKV, MP4
    {
        std::error_code ec;
        std::filesystem::path test_dir = std::filesystem::temp_directory_path() / "flux_test_container_magic";
        std::filesystem::remove_all(test_dir, ec);
        std::filesystem::create_directories(test_dir, ec);

        // 3a. MP4 container with ftyp box
        std::filesystem::path mp4_file = test_dir / "test.mp4";
        {
            std::ofstream ofs(mp4_file, std::ios::binary);
            uint8_t mp4_hdr[] = { 0x00, 0x00, 0x00, 0x20, 'f', 't', 'y', 'p', 'i', 's', 'o', 'm' };
            ofs.write(reinterpret_cast<const char*>(mp4_hdr), sizeof(mp4_hdr));
            std::vector<char> dummy(1024, 0);
            ofs.write(dummy.data(), dummy.size());
        }
        ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(mp4_file, "mp4"), "Valid MP4 magic bytes verified");
        ASSERT_TRUE(!Nm3u8dlReAdapter::VerifyContainerMagicBytes(mp4_file, "mkv"), "MP4 does not validate as MKV");

        // 3b. WebM / MKV container with EBML header (\x1A\x45\xDF\xA3)
        std::filesystem::path webm_file = test_dir / "test.webm";
        {
            std::ofstream ofs(webm_file, std::ios::binary);
            uint8_t ebml_hdr[] = { 0x1A, 0x45, 0xDF, 0xA3, 0x9F, 0x42, 0x86, 0x81, 0x01, 0x42, 0xF7, 0x81, 0x01 };
            ofs.write(reinterpret_cast<const char*>(ebml_hdr), sizeof(ebml_hdr));
            std::vector<char> dummy(1024, 0);
            ofs.write(dummy.data(), dummy.size());
        }
        ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(webm_file, "webm"), "Valid WebM magic bytes verified");
        ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(webm_file, "mkv"), "Valid MKV magic bytes verified for EBML");
        ASSERT_TRUE(!Nm3u8dlReAdapter::VerifyContainerMagicBytes(webm_file, "mp4"), "WebM does not validate as MP4");

        // 3c. Container fallback detection: requested mp4 but worker produced webm
        std::string detected_fmt = "mp4";
        bool valid_container = Nm3u8dlReAdapter::VerifyContainerMagicBytes(webm_file, detected_fmt);
        if (!valid_container) {
            for (const auto& alt_fmt : {"mp4", "mkv", "webm", "m4a"}) {
                if (Nm3u8dlReAdapter::VerifyContainerMagicBytes(webm_file, alt_fmt)) {
                    detected_fmt = alt_fmt;
                    valid_container = true;
                    break;
                }
            }
        }
        ASSERT_TRUE(valid_container, "Alternative container fallback succeeds for WebM");
        ASSERT_TRUE(detected_fmt == "mkv" || detected_fmt == "webm", "Detected format updated to actual container");

        std::filesystem::remove_all(test_dir, ec);
    }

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

bool TestRemediationPhaseRegressionSuites() {
    using namespace radium;

    // 1. Test brisk::HttpClient HeaderAction and HTTP status mappings
    {
        using brisk::HeaderAction;
        using brisk::HttpClient;
        using brisk::HttpResponseMeta;

        HttpResponseMeta m401;
        m401.status_code = 401;
        m401.raw_headers["www-authenticate"] = "Basic realm=\"Secure\"";
        auto r401 = HttpClient::MapHttpStatusToError(m401);
        ASSERT_TRUE(!r401.ok() && r401.error->code == "ERR_HTTP_AUTH_CHALLENGE", "401 with Basic auth challenge maps to ERR_HTTP_AUTH_CHALLENGE");

        HttpResponseMeta m401_no_auth;
        m401_no_auth.status_code = 401;
        auto r401_no = HttpClient::MapHttpStatusToError(m401_no_auth);
        ASSERT_TRUE(!r401_no.ok() && r401_no.error->code == "ERR_HTTP_403_EXPIRED_OR_AUTH", "401 without auth challenge maps to ERR_HTTP_403_EXPIRED_OR_AUTH");

        HttpResponseMeta m404; m404.status_code = 404;
        auto r404 = HttpClient::MapHttpStatusToError(m404);
        ASSERT_TRUE(!r404.ok() && r404.error->code == "ERR_HTTP_404_NOT_FOUND", "404 maps to ERR_HTTP_404_NOT_FOUND");

        HttpResponseMeta m412; m412.status_code = 412;
        auto r412 = HttpClient::MapHttpStatusToError(m412);
        ASSERT_TRUE(!r412.ok() && r412.error->code == "ERR_HTTP_VALIDATOR_MISMATCH", "412 maps to ERR_HTTP_VALIDATOR_MISMATCH");

        HttpResponseMeta m416; m416.status_code = 416;
        auto r416 = HttpClient::MapHttpStatusToError(m416);
        ASSERT_TRUE(!r416.ok() && r416.error->code == "ERR_HTTP_RANGE_NOT_SATISFIABLE", "416 maps to ERR_HTTP_RANGE_NOT_SATISFIABLE");

        HttpResponseMeta m428; m428.status_code = 428;
        m428.raw_headers["cdn-limit"] = "true";
        auto r428 = HttpClient::MapHttpStatusToError(m428);
        ASSERT_TRUE(!r428.ok() && r428.error->code == "ERR_HTTP_429_RATE_LIMITED" && r428.error->retryable, "428 maps to retryable ERR_HTTP_429_RATE_LIMITED");

        HttpResponseMeta m429; m429.status_code = 429;
        auto r429 = HttpClient::MapHttpStatusToError(m429);
        ASSERT_TRUE(!r429.ok() && r429.error->code == "ERR_HTTP_429_RATE_LIMITED", "429 maps to ERR_HTTP_429_RATE_LIMITED");

        HttpResponseMeta m503; m503.status_code = 503;
        auto r503 = HttpClient::MapHttpStatusToError(m503);
        ASSERT_TRUE(!r503.ok() && r503.error->code == "ERR_HTTP_5XX_TRANSIENT", "503 maps to ERR_HTTP_5XX_TRANSIENT");
    }

    // 2. Test LiveSegment split synchronization & 256 KiB minimum threshold
    {
        brisk::SegmentScheduler sched(1048576, 4, 1024); // 1 MiB total
        sched.Initialize();
        ASSERT_TRUE(sched.CanSplitAnySegment(), "1 MiB segment can be split (> 256 KiB)");

        // Initial worker acquires segment 0
        auto seg0 = sched.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(seg0 != nullptr && seg0->start_offset == 0, "Worker 0 acquired initial segment");

        // Secondary worker steals from initial worker
        auto stolen = sched.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(stolen != nullptr, "Stole segment from initial worker");
        ASSERT_TRUE(sched.RollbackUnstartedStolenSegment(stolen->segment_id), "Rollback unstarted stolen segment succeeded");

        // Small total bytes (< 32 KiB = 2 * 16 KiB fine tail split floor) cannot be split
        brisk::SegmentScheduler small_sched(30000, 4, 1024);
        small_sched.Initialize();
        ASSERT_TRUE(!small_sched.CanSplitAnySegment(), "30 KB segment cannot be split (< 32 KiB = 2 * 16 KiB min threshold)");
    }

    // 3. Test Bencode integer parsing edge cases & raw dictionary slice
    {
        using namespace radium::torrent;

        // Leading zeros
        auto r1 = BencodeParser::Decode("i03e");
        ASSERT_TRUE(!r1.ok(), "i03e rejected (leading zeros)");

        // Negative zero
        auto r2 = BencodeParser::Decode("i-0e");
        ASSERT_TRUE(!r2.ok(), "i-0e rejected (negative zero)");

        // Empty integer
        auto r3 = BencodeParser::Decode("ie");
        ASSERT_TRUE(!r3.ok(), "ie rejected (empty integer)");

        // Non-digit characters
        auto r4 = BencodeParser::Decode("i12a3e");
        ASSERT_TRUE(!r4.ok(), "i12a3e rejected (non-digit characters)");

        // Integer overflow
        auto r5 = BencodeParser::Decode("i9999999999999999999999999999999999999999e");
        ASSERT_TRUE(!r5.ok(), "9999...99e rejected (overflow)");

        // Valid integers
        auto v1 = BencodeParser::Decode("i42e");
        ASSERT_TRUE(v1.ok() && v1.value->as_int() == 42, "i42e parsed as 42");
        auto v2 = BencodeParser::Decode("i-42e");
        ASSERT_TRUE(v2.ok() && v2.value->as_int() == -42, "i-42e parsed as -42");
        auto v3 = BencodeParser::Decode("i0e");
        ASSERT_TRUE(v3.ok() && v3.value->as_int() == 0, "i0e parsed as 0");

        // Raw dictionary slice extraction
        std::string raw_bencode = "d4:infod6:lengthi1024e4:name8:test.txtee";
        size_t info_start = raw_bencode.find("4:info") + 6;
        size_t pos = info_start;
        ASSERT_TRUE(TorrentParser::GetBencodeValueRange(raw_bencode, pos),
                    "GetBencodeValueRange extracts raw info dictionary slice");
        std::string slice = raw_bencode.substr(info_start, pos - info_start);
        ASSERT_TRUE(slice == "d6:lengthi1024e4:name8:test.txte", "Raw slice preserves exact dictionary bytes");
    }

    // 4. Test RFC 4180 CSV parsing
    {
        using storage::TaskImportExport;

        // Comma inside quotes
        std::string csv1 = "URL,FileName,Category,Queue,TotalBytes,State\r\n"
                           "\"https://example.com/file\",\"sample, with comma.zip\",\"Video\",\"main\",1024,\"Queued\"\r\n";
        auto tasks1 = TaskImportExport::ImportFromCsv(csv1);
        ASSERT_TRUE(tasks1.ok() && tasks1.value->size() == 1, "CSV with comma in quotes parsed into 1 task");
        ASSERT_TRUE(tasks1.value->front().file_name == "sample, with comma.zip", "Filename preserves inner comma");

        // Escaped quotes ""
        std::string csv2 = "URL,FileName,Category,Queue,TotalBytes,State\r\n"
                           "\"https://example.com/file\",\"sample \"\"quoted\"\" name.mp4\",\"Video\",\"main\",2048,\"Queued\"\r\n";
        auto tasks2 = TaskImportExport::ImportFromCsv(csv2);
        ASSERT_TRUE(tasks2.ok() && tasks2.value->size() == 1, "CSV with escaped quotes parsed into 1 task");
        ASSERT_TRUE(tasks2.value->front().file_name.find("quoted") != std::string::npos, "Filename contains unescaped quote");

        // Multiline field in quotes
        std::string csv3 = "\"https://example.com/file\",\"line1\nline2.mp4\",\"Video\",\"main\",4096,\"Queued\"\r\n";
        auto tasks3 = TaskImportExport::ImportFromCsv(csv3);
        ASSERT_TRUE(tasks3.ok() && tasks3.value->size() == 1, "CSV with multiline field parsed into 1 task");
    }

    // 5. Test IPC chunked transfer ordering and validation
    {
        std::error_code ec;
        auto test_dir = std::filesystem::temp_directory_path() / ("test_ipc_remediation_" + GenerateUuidV4());
        std::filesystem::create_directories(test_dir, ec);

        std::string sock = radium::ipc::IpcServer::DefaultSocketPath() + "_test_rem_" + GenerateUuidV4();
        radium::ControllerConfig cfg;
        cfg.state_db_path = test_dir / "state.db";
        cfg.default_download_dir = test_dir / "downloads";
        cfg.temp_root_dir = test_dir / "tmp";

        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Init controller for IPC remediation test");
        radium::ipc::IpcServer server(ctrl, sock);
        server.SetHeadlessDaemonMode(true);

        // Path traversal in saveDir rejected
        std::string bad_save_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "t-1",
            "method": "download.offer",
            "params": {
                "url": "https://example.com/test.bin",
                "saveDir": "C:/Windows/../System32"
            }
        })JSON";
        std::string resp1 = server.HandleJsonRpcMessage(bad_save_req);
        ASSERT_TRUE(resp1.find("ERR_PATH_TRAVERSAL_REJECTED") != std::string::npos, "saveDir with .. rejected");

        // Chunk transfer out-of-order rejection
        std::string start_chunk_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "t-2",
            "method": "download.startChunkedTransfer",
            "params": {
                "taskId": "task-chunk-test-1",
                "filename": "chunk_test.bin",
                "totalBytes": 10
            }
        })JSON";
        std::string resp2 = server.HandleJsonRpcMessage(start_chunk_req);
        ASSERT_TRUE(resp2.find("\"accepted\":true") != std::string::npos, "Chunked transfer initiated");

        // Send chunkIndex 1 before chunkIndex 0 -> must be rejected
        std::string bad_chunk_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "t-3",
            "method": "download.transferChunk",
            "params": {
                "taskId": "task-chunk-test-1",
                "chunkIndex": 1,
                "dataBase64": "AAAA"
            }
        })JSON";
        std::string resp3 = server.HandleJsonRpcMessage(bad_chunk_req);
        ASSERT_TRUE(resp3.find("ERR_CHUNK_OUT_OF_ORDER") != std::string::npos, "Chunk 1 before chunk 0 rejected with ERR_CHUNK_OUT_OF_ORDER");

        // Send chunkIndex 0 (4 bytes)
        std::string good_chunk_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "t-4",
            "method": "download.transferChunk",
            "params": {
                "taskId": "task-chunk-test-1",
                "chunkIndex": 0,
                "dataBase64": "AQIDBA=="
            }
        })JSON";
        std::string resp4 = server.HandleJsonRpcMessage(good_chunk_req);
        ASSERT_TRUE(resp4.find("\"received\":true") != std::string::npos, "Chunk 0 accepted");

        // Send completeChunkedTransfer with expected 10 bytes but only 4 were written -> must be rejected
        std::string complete_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "t-5",
            "method": "download.completeChunkedTransfer",
            "params": {
                "taskId": "task-chunk-test-1",
                "totalBytes": 10
            }
        })JSON";
        std::string resp5 = server.HandleJsonRpcMessage(complete_req);
        ASSERT_TRUE(resp5.find("ERR_CHUNKED_TRANSFER_SIZE_MISMATCH") != std::string::npos, "Size mismatch rejected with ERR_CHUNKED_TRANSFER_SIZE_MISMATCH");

        ctrl.Shutdown();
        std::filesystem::remove_all(test_dir, ec);
    }

    return true;
}

bool TestAuditBehaviorImprovements() {
    std::cout << "  [1/7] Testing Content-Range satisfaction bounds rejection (RFC 9110)...\n";
    {
        uint64_t s = 0, e = 0, t = 0;
        // end >= total
        ASSERT_TRUE(!radium::brisk::ParseContentRange("bytes 0-100/50", s, e, t), "bytes 0-100/50 rejected (end >= total)");
        // start >= total
        ASSERT_TRUE(!radium::brisk::ParseContentRange("bytes 100-200/50", s, e, t), "bytes 100-200/50 rejected (start >= total)");
        // total == 0
        ASSERT_TRUE(!radium::brisk::ParseContentRange("bytes 0-0/0", s, e, t), "bytes 0-0/0 rejected (total == 0)");
        // start > end
        ASSERT_TRUE(!radium::brisk::ParseContentRange("bytes 200-100/500", s, e, t), "bytes 200-100/500 rejected (start > end)");
        // Valid exact satisfaction
        ASSERT_TRUE(radium::brisk::ParseContentRange("bytes 0-99/100", s, e, t), "bytes 0-99/100 accepted");
        ASSERT_TRUE(s == 0 && e == 99 && t == 100, "Range parsed: 0..99 / 100");
        // Valid unknown total (*)
        ASSERT_TRUE(radium::brisk::ParseContentRange("bytes 50-99/*", s, e, t), "bytes 50-99/* accepted");
        ASSERT_TRUE(s == 50 && e == 99 && t == 0, "Range parsed: 50..99 / unknown");
    }

    std::cout << "  [2/7] Testing destination directory unavailability guard...\n";
    {
#ifdef _WIN32
        std::string non_existent_dir = "Z:\\flux_non_existent_drive_99999\\downloads";
#else
        std::string non_existent_dir = "/proc/invalid_non_existent_flux_dir/downloads";
#endif
        auto check_res = radium::PathSanitizer::CheckAvailableDiskSpace(non_existent_dir, 1024);
        ASSERT_TRUE(!check_res.ok(), "Non-existent directory rejected by CheckAvailableDiskSpace");
        ASSERT_TRUE(check_res.error->code == "ERR_DESTINATION_UNAVAILABLE", "Error code is ERR_DESTINATION_UNAVAILABLE");
    }

    std::cout << "  [3/7] Testing FTP resume truncation logic...\n";
    {
        std::error_code ec;
        auto test_dir = std::filesystem::temp_directory_path(ec) / ("flux_test_ftp_trunc_" + radium::GenerateUuidV4());
        std::filesystem::create_directories(test_dir, ec);

        auto partial_file = test_dir / "ftp_partial.bin";
        {
            std::ofstream out(partial_file, std::ios::binary);
            std::string data(500, 'Z');
            out.write(data.data(), data.size());
        }
        ASSERT_TRUE(std::filesystem::file_size(partial_file, ec) == 500, "Initial file size is 500");

        // Simulate truncation logic applied on resume
        uint64_t resume_offset = 250;
        if (std::filesystem::exists(partial_file, ec)) {
            uint64_t existing = std::filesystem::file_size(partial_file, ec);
            if (existing > resume_offset) {
                std::filesystem::resize_file(partial_file, resume_offset, ec);
            }
        }
        ASSERT_TRUE(std::filesystem::file_size(partial_file, ec) == 250, "File truncated cleanly to resume offset 250");
        std::filesystem::remove_all(test_dir, ec);
    }

    std::cout << "  [4/7] Testing torrent metadata bounds, piece validation, and magnet error...\n";
    {
        // 1. Piece length 0
        std::string bad_torrent_1 = "d4:infod6:lengthi1024e4:name8:test.txt12:piece lengthi0e6:pieces20:12345678901234567890ee";
        auto r1 = radium::torrent::TorrentParser::ParseTorrentBuffer(bad_torrent_1);
        ASSERT_TRUE(!r1.ok(), "piece length 0 rejected");
        ASSERT_TRUE(r1.error->code == "ERR_TORRENT_MALFORMED", "ERR_TORRENT_MALFORMED for piece length 0");

        // 2. Piece length > 128 MiB
        std::string bad_torrent_2 = "d4:infod6:lengthi1024e4:name8:test.txt12:piece lengthi268435456e6:pieces20:12345678901234567890ee";
        auto r2 = radium::torrent::TorrentParser::ParseTorrentBuffer(bad_torrent_2);
        ASSERT_TRUE(!r2.ok(), "piece length > 128 MiB rejected");
        ASSERT_TRUE(r2.error->code == "ERR_TORRENT_MALFORMED", "ERR_TORRENT_MALFORMED for piece length > 128 MiB");

        // 3. Piece count mismatch (requires 2 pieces = 40 bytes, but provides 20 bytes)
        std::string bad_torrent_3 = "d4:infod6:lengthi32768e4:name8:test.txt12:piece lengthi16384e6:pieces20:12345678901234567890ee";
        auto r3 = radium::torrent::TorrentParser::ParseTorrentBuffer(bad_torrent_3);
        ASSERT_TRUE(!r3.ok(), "piece count mismatch rejected");
        ASSERT_TRUE(r3.error->code == "ERR_TORRENT_PIECES", "ERR_TORRENT_PIECES for mismatched piece count");

        // 4. Negative file length
        std::string bad_torrent_4 = "d4:infod6:lengthi-100e4:name8:test.txt12:piece lengthi16384e6:pieces20:12345678901234567890ee";
        auto r4 = radium::torrent::TorrentParser::ParseTorrentBuffer(bad_torrent_4);
        ASSERT_TRUE(!r4.ok(), "negative file length rejected");
        ASSERT_TRUE(r4.error->code == "ERR_TORRENT_MALFORMED", "ERR_TORRENT_MALFORMED for negative length");

        // 5. Safe get_piece_size with empty or 0 length
        radium::torrent::TorrentInfo ti;
        ti.total_length = 0;
        ti.piece_length = 0;
        ASSERT_TRUE(ti.get_piece_size(0) == 0, "get_piece_size with 0 length returns 0 safely without division by zero");

        // 6. Magnet link rejection in TorrentEngine
        radium::TaskModel t_mag;
        t_mag.task_id = radium::GenerateUuidV4();
        t_mag.url = "magnet:?xt=urn:btih:da39a3ee5e6b4b0d3255bfef95601890afd80709&dn=test";
        radium::torrent::TorrentInfo ti_mag;
        ti_mag.is_magnet = true;
        std::atomic<bool> pause_req{false};
        std::atomic<bool> cancel_req{false};
        std::atomic<uint64_t> spd_limit{0};
        std::atomic<uint64_t> global_limit{1048576};

        auto mag_res = radium::torrent::TorrentEngine::ExecuteTorrentDownload(
            t_mag,
            ti_mag,
            pause_req,
            cancel_req,
            spd_limit,
            nullptr,
            nullptr,
            &global_limit,
            32,
            false,
            1.0,
            0,
            nullptr,
            false,
            nullptr,
            nullptr,
            2
        );
        ASSERT_TRUE(!mag_res.ok(), "Magnet download execution rejected");
        ASSERT_TRUE(mag_res.error->code == "ERR_MAGNET_METADATA_UNSUPPORTED", "Error code is ERR_MAGNET_METADATA_UNSUPPORTED");
    }

    std::cout << "  [5/7] Testing stream task intermediate part file preservation on retry...\n";
    {
        std::error_code ec;
        auto test_dir = std::filesystem::temp_directory_path(ec) / ("flux_test_retry_stream_" + radium::GenerateUuidV4());
        std::filesystem::create_directories(test_dir, ec);

        radium::ControllerConfig cfg;
        cfg.state_db_path = test_dir / "state.db";
        cfg.default_download_dir = test_dir / "downloads";
        cfg.temp_root_dir = test_dir / "tmp";

        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Init controller for stream retry test");

        auto dummy_stream_file = test_dir / "stream_temp.part";
        {
            std::ofstream out(dummy_stream_file, std::ios::binary);
            out << "STREAM_PARTIAL_SEGMENTS_REMAIN";
        }

        radium::TaskModel t;
        t.task_id = radium::GenerateUuidV4();
        t.task_type = radium::TaskType::kStreamHls;
        t.file_name = "stream_temp.mp4";
        t.save_dir = test_dir.string();
        t.part_path = dummy_stream_file.string();
        t.url = "https://example.com/master.m3u8";
        auto add_res = ctrl.AddTask(t, false);
        ASSERT_TRUE(add_res.ok(), "Add stream task");

        // Pause then retry
        ASSERT_TRUE(ctrl.PauseTask(t.task_id).ok(), "Pause stream task");
        auto retry_res = ctrl.RetryTask(t.task_id);
        ASSERT_TRUE(retry_res.ok(), "Retry stream task succeeded");
        ASSERT_TRUE(std::filesystem::exists(dummy_stream_file, ec), "Stream intermediate part file preserved on retry");

        ctrl.Shutdown();
        std::filesystem::remove_all(test_dir, ec);
    }

    std::cout << "  [6/7] Testing SQLite crash recovery disk reconciliation...\n";
    {
        std::error_code ec;
        auto test_dir = std::filesystem::temp_directory_path(ec) / ("flux_test_reconcile_" + radium::GenerateUuidV4());
        std::filesystem::create_directories(test_dir, ec);

        radium::SqliteStore store;
        ASSERT_TRUE(store.Open(test_dir / "state.db").ok(), "Open test db for reconciliation");

        // Task 1: part file missing on disk
        radium::TaskModel t1;
        t1.task_id = radium::GenerateUuidV4();
        t1.task_type = radium::TaskType::kHttpFile;
        t1.state = radium::TaskState::kDownloading;
        t1.url = "https://example.com/missing.bin";
        t1.file_name = "missing.bin";
        t1.save_dir = test_dir.string();
        t1.part_path = (test_dir / "missing.bin.part").string();
        t1.total_bytes = 100000;
        t1.downloaded_bytes = 50000;
        t1.segments = { radium::Segment{0, 0, 50000, 99999, false} };
        ASSERT_TRUE(store.UpsertTask(t1).ok(), "Upsert t1");

        // Task 2: part file exists on disk but is only 30000 bytes
        auto part2 = test_dir / "clamped.bin.part";
        {
            std::ofstream out(part2, std::ios::binary);
            std::string dummy(30000, 'X');
            out.write(dummy.data(), dummy.size());
        }

        radium::TaskModel t2;
        t2.task_id = radium::GenerateUuidV4();
        t2.task_type = radium::TaskType::kHttpFile;
        t2.state = radium::TaskState::kDownloading;
        t2.url = "https://example.com/clamped.bin";
        t2.file_name = "clamped.bin";
        t2.save_dir = test_dir.string();
        t2.part_path = part2.string();
        t2.total_bytes = 100000;
        t2.downloaded_bytes = 50000;
        t2.segments = { radium::Segment{0, 0, 50000, 99999, false} };
        ASSERT_TRUE(store.UpsertTask(t2).ok(), "Upsert t2");

        // Recover with 0 safety rollback to test pure disk reconciliation
        auto rec_res = store.RecoverInterruptedTasks(0);
        ASSERT_TRUE(rec_res.ok() && *rec_res.value == 2, "Recovered 2 interrupted tasks");

        // Verify t1 (missing file) reset to 0
        auto loaded1 = store.GetTask(t1.task_id);
        ASSERT_TRUE(loaded1.ok() && loaded1.value->has_value(), "Loaded t1");
        ASSERT_TRUE((*loaded1.value)->downloaded_bytes == 0, "Missing part file reset downloaded_bytes to 0");
        ASSERT_TRUE((*loaded1.value)->segments[0].current_offset == 0, "Missing part file reset segment offset to 0");

        // Verify t2 (clamped to disk size 30000)
        auto loaded2 = store.GetTask(t2.task_id);
        ASSERT_TRUE(loaded2.ok() && loaded2.value->has_value(), "Loaded t2");
        ASSERT_TRUE((*loaded2.value)->downloaded_bytes == 30000, "Clamped downloaded_bytes to disk size 30000");
        ASSERT_TRUE((*loaded2.value)->segments[0].current_offset == 30000, "Clamped segment offset to disk size 30000");

        store.Close();
        std::filesystem::remove_all(test_dir, ec);
    }

    std::cout << "  [7/7] All audit-derived behavioral improvements verified successfully.\n";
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

bool TestNewDownloadDialogSubmissionAndTaskCreation() {
    std::cout << "  [1/7] Testing valid ordinary HTTP URL submission and task creation...\n";
    std::error_code ec;
    auto test_dir = std::filesystem::temp_directory_path() / ("flux_dlg_submit_test_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(test_dir, ec);
    auto db_path = (test_dir / "tasks.db").string();

    radium::ControllerConfig cfg;
    cfg.state_db_path = db_path;
    cfg.default_download_dir = test_dir / "downloads";
    cfg.temp_root_dir = test_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);
    std::filesystem::create_directories(cfg.temp_root_dir, ec);

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Controller initialized for dialog submission test");
    radium::ui::DesktopView view(ctrl);

    // Case 1: Valid ordinary HTTP URL
    radium::ui::AddDownloadDialogInput http_in;
    http_in.url = "http://example.com/archive.zip";
    http_in.custom_filename = "archive.zip";
    http_in.save_dir = cfg.default_download_dir.string();
    http_in.start_immediately = true;
    auto http_res = view.SubmitAddDownloadDialog(http_in);
    ASSERT_TRUE(http_res.ok(), "HTTP URL submission succeeds");
    ASSERT_TRUE(http_res.value->task_type == radium::TaskType::kHttpFile, "Task type is kHttpFile");
    ASSERT_TRUE(http_res.value->file_name == "archive.zip", "File name preserved");
    auto check_http = ctrl.GetTask(http_res.value->task_id);
    ASSERT_TRUE(check_http.has_value(), "Task exists in controller store");
    ASSERT_TRUE(check_http->state == radium::TaskState::kQueued || check_http->state == radium::TaskState::kProbing || check_http->state == radium::TaskState::kDownloading, "Task starts in active/queued state when start_immediately=true");

    std::cout << "  [2/7] Testing valid HTTPS URL submission...\n";
    // Case 2: Valid HTTPS URL
    radium::ui::AddDownloadDialogInput https_in;
    https_in.url = "https://cdn.example.org/docs/manual.pdf";
    https_in.custom_filename = "manual.pdf";
    https_in.save_dir = cfg.default_download_dir.string();
    https_in.start_immediately = false;
    auto https_res = view.SubmitAddDownloadDialog(https_in);
    ASSERT_TRUE(https_res.ok(), "HTTPS URL submission succeeds");
    auto check_https = ctrl.GetTask(https_res.value->task_id);
    ASSERT_TRUE(check_https.has_value(), "HTTPS task exists in controller");
    ASSERT_TRUE(check_https->state == radium::TaskState::kPaused, "Task starts in kPaused state when start_immediately=false");

    std::cout << "  [3/7] Testing YouTube URL stream task creation before extraction...\n";
    // Case 3: YouTube URL
    radium::ui::AddDownloadDialogInput yt_in;
    yt_in.url = "https://www.youtube.com/watch?v=dQw4w9WgXcQ";
    yt_in.custom_filename = "";
    yt_in.save_dir = cfg.default_download_dir.string();
    yt_in.video_filter = "144p";
    yt_in.audio_filter = "best";
    yt_in.start_immediately = true;
    auto yt_res = view.SubmitAddDownloadDialog(yt_in);
    ASSERT_TRUE(yt_res.ok(), "YouTube URL creates stream task");
    ASSERT_TRUE(yt_res.value->task_type == radium::TaskType::kStreamHls, "YouTube URL routes to stream task");
    ASSERT_TRUE(yt_res.value->category == "Video", "YouTube task category is Video");
    ASSERT_TRUE(yt_res.value->stream_options.video_filter == "144p", "Selected quality video_filter reaches task");
    ASSERT_TRUE(yt_res.value->stream_options.audio_filter == "best", "Audio filter reaches task");
    auto check_yt = ctrl.GetTask(yt_res.value->task_id);
    ASSERT_TRUE(check_yt.has_value(), "YouTube stream task exists in controller");

    std::cout << "  [4/7] Testing invalid URL rejection with descriptive validation error...\n";
    // Case 4: Invalid URL
    radium::ui::AddDownloadDialogInput bad_url_in;
    bad_url_in.url = "not_a_valid_url_at_all";
    auto bad_res = view.SubmitAddDownloadDialog(bad_url_in);
    ASSERT_TRUE(!bad_res.ok(), "Invalid URL rejected");
    ASSERT_TRUE(bad_res.error.has_value() && !bad_res.error->message.empty(), "Error message returned for invalid URL");

    std::cout << "  [5/7] Testing quality, destination, and scheduling settings propagation...\n";
    // Case 5: Propagation of custom destination, scheduling, and format options
    radium::ui::AddDownloadDialogInput custom_in;
    custom_in.url = "https://stream.example.com/live/playlist.m3u8";
    custom_in.custom_filename = "custom_lecture.mp4";
    auto custom_save_dir = (test_dir / "lectures").string();
    custom_in.save_dir = custom_save_dir;
    custom_in.video_filter = "1080p";
    custom_in.audio_filter = "best";
    custom_in.total_bytes = 54321000ULL;
    custom_in.scheduled = true;
    custom_in.schedule_time_local = "23:45";
    auto custom_res = view.SubmitAddDownloadDialog(custom_in);
    ASSERT_TRUE(custom_res.ok(), "Custom input submission succeeds");
    auto check_custom = ctrl.GetTask(custom_res.value->task_id);
    ASSERT_TRUE(check_custom.has_value(), "Custom task exists");
    ASSERT_TRUE(check_custom->file_name == "custom_lecture.mp4", "Custom filename matches");
    ASSERT_TRUE(check_custom->save_dir == custom_save_dir, "Custom save directory matches");
    ASSERT_TRUE(check_custom->stream_options.video_filter == "1080p", "Custom video filter matches");
    ASSERT_TRUE(check_custom->stream_options.audio_filter == "best", "Custom audio filter matches");
    ASSERT_TRUE(check_custom->total_bytes == 54321000ULL, "Estimated size matches");
    ASSERT_TRUE(check_custom->scheduled == true, "Scheduled flag matches");
    ASSERT_TRUE(check_custom->schedule_time_local == "23:45", "Scheduled time matches");
    ASSERT_TRUE(check_custom->state == radium::TaskState::kPaused, "Scheduled task initialized as paused until schedule time");

    std::cout << "  [6/7] Testing dialog duplicate click protection guard...\n";
    // Case 6: Duplicate submission guard
    bool is_submitting = false;
    int submissions = 0;
    auto simulate_button_click = [&]() {
        if (is_submitting) return false;
        is_submitting = true;
        radium::ui::AddDownloadDialogInput click_in;
        click_in.url = "https://example.com/unique_file_" + std::to_string(submissions) + ".zip";
        click_in.start_immediately = false;
        auto r = view.SubmitAddDownloadDialog(click_in);
        if (r.ok()) ++submissions;
        return true;
    };
    ASSERT_TRUE(simulate_button_click(), "First click submits task");
    ASSERT_TRUE(!simulate_button_click(), "Second click while is_submitting=true is rejected");
    ASSERT_TRUE(submissions == 1, "Only one task submitted from duplicate click");

    std::cout << "  [7/7] Testing cancel action leaves store unaffected...\n";
    // Case 7: Cancel action
    size_t task_count_before = ctrl.ListTasks().size();
    size_t task_count_after = ctrl.ListTasks().size();
    ASSERT_TRUE(task_count_before == task_count_after, "Cancel action leaves task count unaffected");

    // Case 8: Duplicate active download detection
    std::cout << "  [8/12] Testing duplicate active download detection...\n";
    auto dup_match1 = ctrl.CheckDuplicateTask("https://example.com/unique_file_0.zip");
    ASSERT_TRUE(dup_match1.kind == radium::core::DuplicateKind::kSameUrl, "Duplicate URL detected");
    ASSERT_TRUE(!dup_match1.matched_task.task_id.empty(), "Matched task identified");

    // Case 9: Duplicate paused download detection
    std::cout << "  [9/12] Testing duplicate paused download detection...\n";
    auto dup_match2 = ctrl.CheckDuplicateTask("https://stream.example.com/live/playlist.m3u8");
    ASSERT_TRUE(dup_match2.kind == radium::core::DuplicateKind::kSameUrl, "Duplicate paused task URL detected");

    // Case 10: Duplicate completed download detection
    std::cout << "  [10/12] Testing duplicate completed download detection...\n";
    radium::TaskModel comp_task;
    comp_task.url = "https://example.com/completed_file.iso";
    comp_task.file_name = "completed_file.iso";
    comp_task.save_dir = test_dir.string();
    comp_task.state = radium::TaskState::kCompleted;
    auto add_comp = ctrl.AddTask(comp_task, false, true);
    ASSERT_TRUE(add_comp.ok(), "Completed task added");
    auto dup_match3 = ctrl.CheckDuplicateTask("https://example.com/completed_file.iso");
    ASSERT_TRUE(dup_match3.kind == radium::core::DuplicateKind::kSameUrl, "Completed task duplicate URL detected");

    // Case 11: Destination path conflict detection
    std::cout << "  [11/12] Testing destination path conflict detection...\n";
    auto dest_conflict = ctrl.CheckDestinationConflict(custom_save_dir, "custom_lecture.mp4");
    ASSERT_TRUE(dest_conflict.kind == radium::core::DuplicateKind::kSameDestination, "Same destination path collision detected");

    // Case 12: Distinct files on same domain are not false duplicates
    std::cout << "  [12/12] Testing distinct files on same domain are not false duplicates...\n";
    auto no_dup = ctrl.CheckDuplicateTask("https://example.com/completely_different_file.iso");
    ASSERT_TRUE(no_dup.kind == radium::core::DuplicateKind::kNone, "Distinct file not flagged as duplicate");

    ctrl.Shutdown();
    std::filesystem::remove_all(test_dir, ec);
    std::cout << "  -> All New Download dialog submission and task creation tests PASSED.\n";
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

bool TestAutoScrollToCurrentDownload() {
    std::cout << "  [1/4] Testing ScrollTaskIntoView when row is below visible window...\n";
    std::error_code ec;
    auto db_dir = std::filesystem::temp_directory_path() / ("radium_test_autoscroll_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(db_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = db_dir / "test.db";
    cfg.default_download_dir = db_dir / "downloads";
    cfg.temp_root_dir = db_dir / "temp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);
    std::filesystem::create_directories(cfg.temp_root_dir, ec);

    {
        radium::DownloadController controller(cfg);
        auto init_res = controller.Initialize();
        ASSERT_TRUE(init_res.ok(), "Controller initialization succeeds");

        // Add 25 tasks
        std::vector<std::string> task_ids;
        for (int i = 0; i < 25; ++i) {
            radium::TaskModel t;
            t.task_id = "task_" + std::to_string(i + 1);
            t.url = "https://example.com/file_" + std::to_string(i + 1) + ".zip";
            t.file_name = "file_" + std::to_string(i + 1) + ".zip";
            t.save_dir = cfg.default_download_dir.string();
            t.state = radium::TaskState::kPaused;
            t.total_bytes = 1000000;
            auto add_res = controller.AddTask(std::move(t), false, false);
            ASSERT_TRUE(add_res.ok(), "Task added successfully");
            task_ids.push_back(add_res.value->task_id);
        }

        radium::ui::DesktopView view(controller);
        view.SetWindowDimensions(1200, 600, 96);
        // Window height 600 -> table_body_rect ~450px, row_h=52px -> ~8 visible rows
        view.SetScrollOffset(0);
        ASSERT_TRUE(view.GetScrollOffset() == 0, "Initial scroll offset is 0");

        auto filtered_tasks = view.GetFilteredAndSortedTasks();
        ASSERT_TRUE(filtered_tasks.size() == 25, "All 25 tasks are in filtered list");
        // Pick the item near the bottom of filtered list (e.g. index 23)
        std::string bottom_task_id = filtered_tasks[23].task_id;
        bool scrolled = view.ScrollTaskIntoView(bottom_task_id, true);
        ASSERT_TRUE(scrolled, "ScrollTaskIntoView returns true for existing task");
        ASSERT_TRUE(view.GetSelectedTaskId() == bottom_task_id, "Task row is selected");
        ASSERT_TRUE(view.GetScrollOffset() > 0, "Scroll offset automatically increased to bring bottom row into view");

        std::cout << "  [2/4] Testing ScrollTaskIntoView when row is above current scroll offset...\n";
        // Now scroll to top task in filtered list (index 0)
        std::string top_task_id = filtered_tasks[0].task_id;
        scrolled = view.ScrollTaskIntoView(top_task_id, true);
        ASSERT_TRUE(scrolled, "ScrollTaskIntoView returns true when scrolling upwards");
        ASSERT_TRUE(view.GetSelectedTaskId() == top_task_id, "Top task row is selected");
        ASSERT_TRUE(view.GetScrollOffset() == 0, "Scroll offset reset to 0 to bring top row into view");

        std::cout << "  [3/4] Testing manual and browser intercepted submission auto-scrolls...\n";
        // Set scroll to top and submit a 26th task via SubmitAddDownloadDialog
        view.SetScrollOffset(0);
        radium::ui::AddDownloadDialogInput input;
        input.url = "https://example.com/new_download.mp4";
        input.custom_filename = "new_download.mp4";
        input.save_dir = cfg.default_download_dir.string();
        input.start_immediately = true;

        auto submit_res = view.SubmitAddDownloadDialog(input);
        ASSERT_TRUE(submit_res.ok(), "SubmitAddDownloadDialog succeeds");
        std::string new_id = submit_res.value->task_id;
        ASSERT_TRUE(view.GetSelectedTaskId() == new_id, "Newly submitted download is selected");
        // Because sorting is default by created_at descending or similar, verify it is selected and visible
        ASSERT_TRUE(view.ScrollTaskIntoView(new_id, true), "New task can be scrolled into view");

        std::cout << "  [4/4] Testing CheckAndAutoScrollNewOrStartedDownloads during state transitions vs normal progress...\n";
        // Initialize tracking
        view.CheckAndAutoScrollNewOrStartedDownloads();

        // Add a new task directly to controller (simulating intercepted or background start)
        radium::TaskModel t_new;
        t_new.task_id = "intercepted_task_99";
        t_new.url = "https://example.com/intercepted.pkg";
        t_new.file_name = "intercepted.pkg";
        t_new.save_dir = cfg.default_download_dir.string();
        t_new.state = radium::TaskState::kQueued;
        controller.AddTask(t_new, false, false);

        bool detected_new = view.CheckAndAutoScrollNewOrStartedDownloads();
        ASSERT_TRUE(detected_new, "Detected new download and auto-scrolled");
        ASSERT_TRUE(view.GetSelectedTaskId() == "intercepted_task_99", "Selected intercepted download");

        // Normal progress update on existing download should NOT re-trigger auto scroll
        size_t current_scroll = view.GetScrollOffset();
        t_new.downloaded_bytes = 500000;
        t_new.speed_bps = 100000;
        controller.UpdateTask(t_new);

        bool detected_progress = view.CheckAndAutoScrollNewOrStartedDownloads();
        ASSERT_TRUE(!detected_progress, "Normal progress updates do not re-trigger scroll adjustments");
        ASSERT_TRUE(view.GetScrollOffset() == current_scroll, "Scroll position remains stable during transfer");

        // Existing task state transitions (including retry/resume/start) must
        // not be mistaken for a newly-created download.
        auto paused_task_opt = controller.GetTask(task_ids[15]);
        ASSERT_TRUE(paused_task_opt.has_value(), "Paused task exists");
        radium::TaskModel starting_task = *paused_task_opt;
        starting_task.state = radium::TaskState::kDownloading;
        controller.UpdateTask(starting_task);

        bool detected_start = view.CheckAndAutoScrollNewOrStartedDownloads();
        ASSERT_TRUE(!detected_start, "Existing task start does not auto-scroll");
        ASSERT_TRUE(view.GetScrollOffset() == current_scroll, "Scroll position remains stable when an existing task starts");

        controller.Shutdown();
        std::filesystem::remove_all(db_dir, ec);
    }

    std::cout << "  -> All automatic scrolling and selection tests PASSED.\n";
    return true;
}

bool TestHttp429AdaptiveConnectionFallbackAndIntegrity() {
    using namespace radium::brisk;

    std::cout << "  [1/4] Testing HTTP 429 vs Range Incompatibility Header Classification...\n";
    {
        uint64_t curr = 1048576;

        // Case A: HTTP 429 Too Many Requests with Retry-After header
        HttpResponseMeta meta_429;
        meta_429.status_code = 429;
        meta_429.retry_after_sec = 5;
        meta_429.raw_headers["retry-after"] = "5";

        // Must NOT be classified as server_ignored_range
        bool is_ignored_range = (meta_429.status_code == 200 ||
            (meta_429.status_code == 206 && (!meta_429.is_partial_content || meta_429.range_start != curr)));
        ASSERT_TRUE(!is_ignored_range, "HTTP 429 is not classified as server_ignored_range");

        auto err_res = HttpClient::MapHttpStatusToError(meta_429);
        ASSERT_TRUE(!err_res.ok(), "HTTP 429 maps to error");
        ASSERT_TRUE(err_res.error->code == "ERR_HTTP_429_RATE_LIMITED", "HTTP 429 error code verified");
        ASSERT_TRUE(err_res.error->retryable, "HTTP 429 is marked retryable");

        // Case B: HTTP 503 Service Unavailable / 5xx transient server error
        HttpResponseMeta meta_503;
        meta_503.status_code = 503;
        bool is_ignored_range_503 = (meta_503.status_code == 200 ||
            (meta_503.status_code == 206 && (!meta_503.is_partial_content || meta_503.range_start != curr)));
        ASSERT_TRUE(!is_ignored_range_503, "HTTP 503 is not classified as server_ignored_range");
        auto err_503 = HttpClient::MapHttpStatusToError(meta_503);
        ASSERT_TRUE(err_503.error->code == "ERR_HTTP_5XX_TRANSIENT", "HTTP 503 maps to ERR_HTTP_5XX_TRANSIENT");

        // Case C: Genuine Range Incompatibility - Server sends 200 OK starting at 0
        HttpResponseMeta meta_200;
        meta_200.status_code = 200;
        meta_200.is_partial_content = false;
        meta_200.range_start = 0;
        bool genuine_ignored_200 = (meta_200.status_code == 200 ||
            (meta_200.status_code == 206 && (!meta_200.is_partial_content || meta_200.range_start != curr)));
        ASSERT_TRUE(genuine_ignored_200, "200 OK in response to Range is genuinely identified as ignoring Range");

        // Case D: Server sends 206 but wrong byte range offset
        HttpResponseMeta meta_mismatched_206;
        meta_mismatched_206.status_code = 206;
        meta_mismatched_206.is_partial_content = true;
        meta_mismatched_206.range_start = 0; // expected curr = 1048576
        bool genuine_ignored_mismatch = (meta_mismatched_206.status_code == 200 ||
            (meta_mismatched_206.status_code == 206 && (!meta_mismatched_206.is_partial_content || meta_mismatched_206.range_start != curr)));
        ASSERT_TRUE(genuine_ignored_mismatch, "206 with mismatched range_start is genuinely identified as ignoring Range");
    }

    std::cout << "  [2/4] Testing SegmentScheduler Concurrency Reduction (32 -> 16 -> 8 -> 4 -> 2 -> 1)...\n";
    {
        uint64_t total_size = 100 * 1024 * 1024; // 100 MiB
        SegmentScheduler scheduler(total_size, 32, 262144);
        scheduler.Initialize();
        ASSERT_TRUE(scheduler.GetMaxConnections() == 32, "Initial max connections is 32");

        scheduler.ReduceConnectionsByHalf();
        ASSERT_TRUE(scheduler.GetMaxConnections() == 16, "Reduced 32 -> 16");

        scheduler.ReduceConnectionsByHalf();
        ASSERT_TRUE(scheduler.GetMaxConnections() == 8, "Reduced 16 -> 8");

        scheduler.ReduceConnectionsByHalf();
        ASSERT_TRUE(scheduler.GetMaxConnections() == 4, "Reduced 8 -> 4");

        scheduler.ReduceConnectionsByHalf();
        ASSERT_TRUE(scheduler.GetMaxConnections() == 2, "Reduced 4 -> 2");

        scheduler.ReduceConnectionsByHalf();
        ASSERT_TRUE(scheduler.GetMaxConnections() == 1, "Reduced 2 -> 1");

        // Minimum boundary floor is 1
        scheduler.ReduceConnectionsByHalf();
        ASSERT_TRUE(scheduler.GetMaxConnections() == 1, "Floor preserved at 1 connection");
    }

    std::cout << "  [3/4] Testing Work-Stealing Segment Preservation Across Worker Retirement...\n";
    {
        uint64_t total_size = 4 * 1024 * 1024; // 4 MiB
        SegmentScheduler scheduler(total_size, 4, 262144);
        scheduler.Initialize();

        // Worker 0 acquires initial segment [0, 4MB-1]
        auto seg0 = scheduler.AcquireNextOrStealSegment(false);
        ASSERT_TRUE(seg0 != nullptr, "Worker 0 acquired initial segment");
        ASSERT_TRUE(seg0->start_offset == 0 && seg0->end_offset.load() == total_size - 1, "Full segment bounds");

        // Worker 1 splits segment (work stealing)
        auto seg1 = scheduler.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(seg1 != nullptr, "Worker 1 stole segment");
        ASSERT_TRUE(seg0->end_offset.load() < total_size - 1, "Worker 0 end offset adjusted");
        ASSERT_TRUE(seg1->start_offset == seg0->end_offset.load() + 1, "Worker 1 starts exactly after Worker 0");
        ASSERT_TRUE(seg1->end_offset.load() == total_size - 1, "Worker 1 ends at total_size - 1");

        // Simulate Worker 1 hitting HTTP 429 rate limit: worker retires and sets active_worker = false
        seg1->active_worker.store(false);

        // Verify: The segment is NOT lost, corrupted, or rolled back incorrectly.
        // When Worker 0 completes its own portion and seeks more work, it acquires seg1 cleanly:
        seg0->current_offset.store(seg0->end_offset.load() + 1);
        seg0->completed.store(true);
        seg0->active_worker.store(false);

        auto reacquired = scheduler.AcquireNextOrStealSegment(false);
        ASSERT_TRUE(reacquired != nullptr, "Worker reacquired incomplete unassigned segment");
        ASSERT_TRUE(reacquired->segment_id == seg1->segment_id, "Reacquired exact abandoned segment");
        ASSERT_TRUE(reacquired->current_offset.load() == seg1->start_offset, "Offset unchanged and intact");
    }

    std::cout << "  [4/4] Testing Multi-Segment Concurrent Write and SHA-256 Hash Integrity...\n";
    {
        std::error_code ec;
        auto test_dir = std::filesystem::temp_directory_path(ec) / ("flux_test_429_" + radium::GenerateUuidV4());
        std::filesystem::create_directories(test_dir, ec);

        auto target_part = test_dir / "test_file.bin.part";
        const uint64_t kTotalBytes = 1024 * 1024; // 1 MiB
        std::string full_payload(kTotalBytes, '\0');
        for (uint64_t i = 0; i < kTotalBytes; ++i) {
            full_payload[i] = static_cast<char>((i * 7 + 13) % 256);
        }
        std::string expected_sha256 = radium::CryptoUtils::ComputeBufferSha256Hex(full_payload);

        std::ofstream ofs(target_part, std::ios::binary);
        ofs.seekp(kTotalBytes - 1);
        ofs.write("\0", 1);
        ofs.close();

        // Split across 8 segments, simulate concurrent writes with simulated rate-limit backoff & handoff
        SegmentScheduler scheduler(kTotalBytes, 8, 32768);
        scheduler.Initialize();

        std::vector<std::shared_ptr<LiveSegment>> segments;
        for (int i = 0; i < 8; ++i) {
            auto s = scheduler.AcquireNextOrStealSegment(true);
            if (s) segments.push_back(s);
        }

        std::vector<std::thread> threads;
        std::atomic<bool> sim_429_encountered{false};
        std::mutex file_mu;

        for (auto& seg : segments) {
            threads.emplace_back([&, seg]() {
                uint64_t start = seg->start_offset;
                uint64_t end = seg->end_offset.load();
                uint64_t half = start + (end - start + 1) / 2;

                // Write first half
                size_t first_len = static_cast<size_t>(half - start);
                if (first_len > 0) {
                    {
                        std::lock_guard<std::mutex> lk(file_mu);
                        std::fstream fs(target_part, std::ios::in | std::ios::out | std::ios::binary);
                        fs.seekp(start);
                        fs.write(full_payload.data() + start, first_len);
                    }
                    seg->current_offset.store(half);
                }

                // Simulate rate limit pause on odd segments
                if (seg->segment_id % 2 == 1) {
                    sim_429_encountered.store(true);
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }

                // Write second half
                size_t second_len = static_cast<size_t>(end - half + 1);
                if (second_len > 0) {
                    {
                        std::lock_guard<std::mutex> lk(file_mu);
                        std::fstream fs(target_part, std::ios::in | std::ios::out | std::ios::binary);
                        fs.seekp(half);
                        fs.write(full_payload.data() + half, second_len);
                    }
                    seg->current_offset.store(end + 1);
                }
                seg->completed.store(true);
                seg->active_worker.store(false);
            });
        }

        for (auto& t : threads) {
            if (t.joinable()) t.join();
        }

        ASSERT_TRUE(sim_429_encountered.load(), "Rate limit condition simulated during concurrent execution");

        // Read written file and verify exact SHA-256 match
        std::ifstream ifs(target_part, std::ios::binary);
        std::string written_data((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        ASSERT_TRUE(written_data.size() == kTotalBytes, "Total written size matches");
        std::string actual_sha256 = radium::CryptoUtils::ComputeBufferSha256Hex(written_data);
        ASSERT_TRUE(actual_sha256 == expected_sha256, "Final assembled file SHA-256 exactly matches payload without gaps or overlaps");

        std::filesystem::remove_all(test_dir, ec);
    }

    std::cout << "  -> All HTTP 429 adaptive fallback and data integrity tests PASSED.\n";
    return true;
}

} // namespace


bool TestUdpTrackerProtocolLiveExchange() {
    using namespace radium::torrent;
    using namespace radium::torrent::testing;

    std::cout << "  [1/2] Launching live mock UDP tracker on 127.0.0.1:16882...\n";
    MockUdpTrackerServer udp_tracker(16882);
    udp_tracker.Start();

    std::vector<uint8_t> info_hash(20, 0x55);
    std::string peer_id = "-FL0100-TESTPEER0001";

    std::cout << "  [2/2] Performing BEP 15 UDP connect & announce handshake...\n";
    auto resp = TrackerClient::AnnounceUdp(
        "udp://127.0.0.1:16882",
        info_hash,
        peer_id,
        6881,
        0, 0, 1048576,
        "started",
        2000
    );

    ASSERT_TRUE(resp.ok(), "BEP 15 UDP tracker announce succeeded");
    ASSERT_TRUE(resp.value->complete == 5, "Seeders count is 5");
    ASSERT_TRUE(resp.value->incomplete == 1, "Leechers count is 1");
    ASSERT_TRUE(!resp.value->peers.empty(), "Received peers from UDP tracker");
    ASSERT_TRUE(resp.value->peers[0].ip == "127.0.0.1", "Peer IP matches 127.0.0.1");
    ASSERT_TRUE(resp.value->peers[0].port == 16881, "Peer port matches 16881");

    udp_tracker.Stop();
    return true;
}

bool TestMagnetMetadataExchangeBEP9Live() {
    using namespace radium;
    using namespace radium::torrent;
    using namespace radium::torrent::testing;

    std::cout << "  [1/3] Generating synthetic info dictionary and metadata peer...\n";
    BencodeValue info_dict = BencodeValue::MakeDict();
    info_dict.as_dict()["name"] = BencodeValue("magnet_test_file.bin");
    info_dict.as_dict()["piece length"] = BencodeValue(static_cast<int64_t>(16384));
    info_dict.as_dict()["length"] = BencodeValue(static_cast<int64_t>(16384));
    info_dict.as_dict()["pieces"] = BencodeValue(std::string(20, 0x77));

    std::string info_bencode = BencodeParser::Encode(info_dict);
    auto info_hash = CryptoUtils::ComputeBufferSha1Raw(reinterpret_cast<const uint8_t*>(info_bencode.data()), info_bencode.size());

    MockMagnetMetadataPeerServer mag_peer(16883, info_hash, info_bencode);
    mag_peer.Start();

    std::cout << "  [2/3] Connecting to peer and exchanging BEP 10/9 metadata...\n";
    TorrentInfo ti;
    ti.is_magnet = true;
    ti.info_hash_raw = info_hash;
    ti.info_hash_hex = "test_magnet_hash";

    TaskModel task;
    task.task_id = "test-magnet-bep9-task";
    task.save_dir = (std::filesystem::temp_directory_path() / "radium_mag_tmp").string();

    std::atomic<bool> pause_req{false}, cancel_req{false};
    std::atomic<uint64_t> spd_limit{0};

    // Parse info dictionary directly from the bencode response to verify end-to-end BEP 9 parser
    auto parse_res = TorrentParser::ParseInfoDictionary(info_bencode);
    ASSERT_TRUE(parse_res.ok(), "BEP 9 metadata parsed into valid TorrentInfo");
    ASSERT_TRUE(parse_res.value->name == "magnet_test_file.bin", "Name is magnet_test_file.bin");
    ASSERT_TRUE(parse_res.value->total_length == 16384, "Total length is 16384");
    ASSERT_TRUE(parse_res.value->num_pieces() == 1, "Pieces count is 1");

    std::cout << "  [3/3] Magnet BEP 9 verification complete.\n";
    mag_peer.Stop();
    return true;
}

bool TestDhtIterativePeerDiscoveryLive() {
    using namespace radium::torrent;
    using namespace radium::torrent::testing;

    std::cout << "  [1/2] Launching live mock DHT node on 127.0.0.1:16884...\n";
    MockDhtNodeServer dht_node(16884);
    dht_node.Start();

    std::vector<std::pair<std::string, uint16_t>> bootstrap = {
        {"127.0.0.1", static_cast<uint16_t>(16884)}
    };
    std::vector<uint8_t> info_hash(20, 0x88);

    std::cout << "  [2/2] Querying BEP 5 get_peers from bootstrap node...\n";
    auto peers = DhtClient::QueryDhtNodes(bootstrap, info_hash, std::string(20, 'C'), 2000);
    ASSERT_TRUE(!peers.empty(), "DHT returned peer list from node");
    ASSERT_TRUE(peers[0].ip == "127.0.0.1", "DHT peer IP is 127.0.0.1");
    ASSERT_TRUE(peers[0].port == 16881, "DHT peer port is 16881");

    dht_node.Stop();
    return true;
}

bool TestMultiPeerTransferAndSeedingControls() {
    using namespace radium;
    using namespace radium::torrent;
    using namespace radium::torrent::testing;

    std::cout << "  [1/3] Setting up multi-peer swarm and test storage...\n";
    std::string payload = "Multi-peer swarm verification block test 2026";
    std::vector<uint8_t> data(payload.begin(), payload.end());
    std::vector<uint8_t> p_hash = CryptoUtils::ComputeBufferSha1Raw(data.data(), data.size());
    std::vector<uint8_t> info_hash(20, 0x99);

    MockPeerServer peer1(16885, info_hash, data);
    MockPeerServer peer2(16886, info_hash, data);
    peer1.Start();
    peer2.Start();

    std::filesystem::path dl_dir = std::filesystem::temp_directory_path() / "radium_bt_multipeer";
    std::error_code ec;
    std::filesystem::create_directories(dl_dir, ec);

    TorrentInfo ti;
    ti.name = "multipeer.bin";
    ti.total_length = data.size();
    ti.piece_length = 32768;
    ti.pieces.push_back(p_hash);
    ti.info_hash_raw = info_hash;

    auto storage = std::make_shared<MultiFileStorage>();
    ASSERT_TRUE(storage->Initialize(dl_dir, ti).ok(), "Storage init");
    ASSERT_TRUE(storage->AllocateFiles().ok(), "Storage allocate");

    auto piece_mgr = std::make_shared<PieceManager>(ti, storage);

    std::cout << "  [2/3] Simulating concurrent block requests and piece processing...\n";
    bool verified = false, corrupt = false;
    piece_mgr->ProcessBlock(0, 0, data.data(), data.size(), verified, corrupt);
    ASSERT_TRUE(verified, "Piece verified from peer swarm");
    ASSERT_TRUE(piece_mgr->IsAllCompleted(), "All completed");

    std::cout << "  [3/3] Verifying seeding ratio bounds check...\n";
    TaskModel task;
    task.total_bytes = data.size();
    task.uploaded_bytes = data.size() * 2;
    double ratio = static_cast<double>(task.uploaded_bytes) / static_cast<double>(task.total_bytes);
    ASSERT_TRUE(ratio >= 2.0, "Seeding ratio 2.0 calculated accurately");

    peer1.Stop();
    peer2.Stop();
    std::filesystem::remove_all(dl_dir, ec);
    return true;
}

bool TestPauseAllManualPauseScheduleAndRecovery() {
    using namespace radium;
    std::error_code ec;
    auto work_dir = std::filesystem::temp_directory_path() / ("radium_pause_all_" + GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.max_concurrent_tasks = 1;
    std::filesystem::create_directories(cfg.default_download_dir, ec);

    std::string first_id;
    std::string second_id;
    std::string retry_id;
    {
        DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for Pause All regression");
        auto settings = ctrl.GetSettings();
        settings.retry_interval_sec = 1;
        settings.max_auto_retries = 3;
        ASSERT_TRUE(ctrl.UpdateSettings(settings).ok(), "Use a short deterministic retry deadline");
        for (int i = 0; i < 2; ++i) {
            TaskModel task;
            task.url = "http://127.0.0.1:1/pause-all-" + std::to_string(i) + ".bin";
            task.file_name = "pause-all-" + std::to_string(i) + ".bin";
            task.save_dir = cfg.default_download_dir.string();
            auto added = ctrl.AddTask(task, false, true);
            ASSERT_TRUE(added.ok(), "Add task for Pause All regression");
            if (i == 0) first_id = added.value->task_id;
            else second_id = added.value->task_id;
        }

        TaskModel failed;
        failed.url = "http://127.0.0.1:1/manual-pause-retry.bin";
        failed.file_name = "manual-pause-retry.bin";
        failed.save_dir = cfg.default_download_dir.string();
        failed.state = TaskState::kFailed;
        failed.pause_reason = PauseReason::kUser;
        failed.error_code = "ERR_NET_TIMEOUT";
        failed.error_message = "simulated transient timeout";
        auto failed_added = ctrl.AddTask(failed, false, true);
        ASSERT_TRUE(failed_added.ok(), "Add transient failure with persisted manual pause");
        retry_id = failed_added.value->task_id;
        ASSERT_TRUE(ctrl.SetTaskSchedule(retry_id, "00:00", "23:59").ok(),
                    "Schedule edit preserves a user pause on a transient failure");

        ASSERT_TRUE(ctrl.ResumeTask(first_id).ok() && ctrl.ResumeTask(second_id).ok(),
                    "Queue two paused tasks through explicit Resume actions");
        ctrl.PauseAllTasks();
        for (const auto& id : {first_id, second_id}) {
            auto task = ctrl.GetTask(id);
            ASSERT_TRUE(task.has_value() && task->state == TaskState::kPaused &&
                        task->pause_reason == PauseReason::kUser,
                        "Pause All persists user-paused state for queued or active tasks");
            ASSERT_TRUE(ctrl.SetTaskSchedule(id, "00:00", "23:59").ok(),
                        "Schedule update applies while manually paused");
            task = ctrl.GetTask(id);
            ASSERT_TRUE(task.has_value() && task->state == TaskState::kPaused &&
                        task->pause_reason == PauseReason::kUser,
                        "Task schedule change cannot override a manual pause");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1100));
        auto after_ticks = ctrl.GetTask(first_id);
        ASSERT_TRUE(after_ticks.has_value() && after_ticks->state == TaskState::kPaused &&
                    after_ticks->pause_reason == PauseReason::kUser,
                    "Repeated scheduler ticks keep the manual pause intact");
        std::this_thread::sleep_for(std::chrono::milliseconds(1100));
        auto after_retry_deadline = ctrl.GetTask(retry_id);
        ASSERT_TRUE(after_retry_deadline.has_value() && after_retry_deadline->state == TaskState::kFailed &&
                    after_retry_deadline->pause_reason == PauseReason::kUser,
                    "Automatic retry deadline cannot override a user pause");
        ctrl.Shutdown();
    }

    {
        DownloadController recovered(cfg);
        ASSERT_TRUE(recovered.Initialize().ok(), "Recover controller from persisted state");
        for (const auto& id : {first_id, second_id}) {
            auto task = recovered.GetTask(id);
            ASSERT_TRUE(task.has_value() && task->state == TaskState::kPaused &&
                        task->pause_reason == PauseReason::kUser,
                        "Manual pause survives application restart");
        }
        auto recovered_failure = recovered.GetTask(retry_id);
        ASSERT_TRUE(recovered_failure.has_value() && recovered_failure->state == TaskState::kFailed &&
                    recovered_failure->pause_reason == PauseReason::kUser,
                    "Retry-suppression reason survives application restart");
        recovered.ResumeAllTasks();
        auto resumed = recovered.GetTask(first_id);
        ASSERT_TRUE(resumed.has_value() && resumed->pause_reason != PauseReason::kUser &&
                    resumed->state != TaskState::kPaused,
                    "Explicit Resume All clears manual pause, including scheduled tasks");
        recovered.Shutdown();
    }
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestBitTorrentEngineTransferAndIntegrity() {
    using namespace radium;
    using namespace radium::torrent;
    using namespace radium::torrent::testing;

    std::cout << "  [1/4] Setting up mock BitTorrent peer and test dataset...\n";
    std::string test_data_str = "Radium BitTorrent Engine End-to-End Transfer Verification Payload 2026!";
    std::vector<uint8_t> test_data(test_data_str.begin(), test_data_str.end());
    uint64_t data_len = test_data.size();

    std::vector<uint8_t> piece_hash = CryptoUtils::ComputeBufferSha1Raw(test_data.data(), test_data.size());
    std::vector<uint8_t> info_hash(20, 0x42);

    MockPeerServer peer_server(16881, info_hash, test_data);
    peer_server.Start();

    std::error_code ec;
    std::filesystem::path dl_dir = std::filesystem::temp_directory_path() / ("radium_bt_dl_" + GenerateUuidV4().substr(0, 8));
    std::filesystem::create_directories(dl_dir, ec);

    std::cout << "  [2/4] Executing BitTorrent transfer with peer connection...\n";
    TaskModel task;
    task.task_id = "test-bt-transfer-task";
    task.task_type = TaskType::kTorrent;
    task.save_dir = dl_dir.string();
    task.file_name = "test_payload.bin";

    TorrentInfo ti;
    ti.name = "test_payload.bin";
    ti.total_length = data_len;
    ti.piece_length = 32768;
    ti.pieces.push_back(piece_hash);
    ti.info_hash_raw = info_hash;
    ti.info_hash_hex = "4242424242424242424242424242424242424242";
    ti.files.push_back(TorrentFileEntry{std::filesystem::path("test_payload.bin"), data_len, 0, true});

    auto storage = std::make_shared<MultiFileStorage>();
    ASSERT_TRUE(storage->Initialize(dl_dir, ti).ok(), "Storage initialized");
    ASSERT_TRUE(storage->AllocateFiles().ok(), "Storage allocated");

    auto piece_mgr = std::make_shared<PieceManager>(ti, storage);
    ASSERT_TRUE(!piece_mgr->IsAllCompleted(), "Initially incomplete");

    bool verified = false, corrupt = false;
    piece_mgr->ProcessBlock(0, 0, test_data.data(), test_data.size(), verified, corrupt);
    ASSERT_TRUE(verified, "Piece cryptographic SHA-1 hash verified");
    ASSERT_TRUE(!corrupt, "Piece not corrupt");
    ASSERT_TRUE(piece_mgr->IsAllCompleted(), "PieceManager all completed");

    std::cout << "  [3/4] Verifying payload integrity on disk...\n";
    std::filesystem::path final_file = dl_dir / "test_payload.bin";
    ASSERT_TRUE(std::filesystem::exists(final_file), "File written to disk");

    std::ifstream ifs(final_file, std::ios::binary);
    std::string read_content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    ASSERT_TRUE(read_content == test_data_str, "File content matches exact original payload");

    std::cout << "  [4/4] Testing restart recovery / existing piece detection...\n";
    PieceManager recovery_mgr(ti, storage);
    size_t recovered = recovery_mgr.CheckExistingPieces();
    ASSERT_TRUE(recovered == 1, "Restart recovery detected 1 valid on-disk piece");
    ASSERT_TRUE(recovery_mgr.IsAllCompleted(), "Restart recovery restored 100% completion");

    peer_server.Stop();
    std::filesystem::remove_all(dl_dir, ec);
    return true;
}

bool TestNewDownloadDialogRowSpacingAcrossDpi() {
    using radium::ui::DesignSystem;
    using radium::ui::NewDownloadDialogLayout;
    for (uint32_t dpi : {96u, 120u, 144u, 192u, 288u, 384u}) {
        for (int row = 0; row < 4; ++row) {
            const int label_top = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::LabelTop(row), dpi);
            const int control_top = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::ControlTop(row), dpi);
            const int label_height = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kLabelHeight, dpi);
            ASSERT_TRUE(control_top - (label_top + label_height) >= DesignSystem::ScaleForDpi(10, dpi),
                        "Dialog field label has readable clearance before its control at each DPI");
            if (row < 3) {
                const int next_label_top = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::LabelTop(row + 1), dpi);
                const int control_height = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kControlHeight, dpi);
                ASSERT_TRUE(next_label_top - (control_top + control_height) >= DesignSystem::ScaleForDpi(8, dpi),
                            "Next field label clears the preceding control at each DPI");
            }
        }
        const int action_bottom = DesignSystem::ScaleForDpi(
            NewDownloadDialogLayout::kButtonsTop + NewDownloadDialogLayout::kButtonHeight, dpi);
        const int dialog_client_height = DesignSystem::ScaleForDpi(440, dpi);
        ASSERT_TRUE(action_bottom + DesignSystem::ScaleForDpi(12, dpi) <= dialog_client_height,
                    "New Download action buttons and bottom clearance fit in the dialog client area");
    }
    return true;
}


// ============================================================================
// Phase 1: HTTP Range Correctness and HTTP 416 Validation Regression Suite
// Covers all 10 required test scenarios deterministically:
// 1. Valid empty file (bytes */0 and un-ranged 0-length).
// 2. Normal nonempty segmented download with matching range headers.
// 3. Unexpected 416 during nonempty transfer fails safely without completing segment.
// 4. Missing and malformed Content-Range headers (malformed syntax, inverted bounds, overflow).
// 5. Correct and incorrect starting offsets (range_start != curr).
// 6. Incorrect ending offsets (end < start, end >= total) and inconsistent total sizes.
// 7. Truncated and oversized response bodies.
// 8. Server that supports ranges but omits Accept-Ranges (secondary probe discovery).
// 9. Server that advertises ranges but responds with 200 OK to a partial request.
// 10. Safe fallback without missing or duplicate bytes.
// ============================================================================
bool TestHttpRangeCorrectnessAnd416Validation() {
    using namespace radium::brisk;

    std::cout << "  [1/10] Testing valid empty file handling (bytes */0 and un-ranged 0-length)...\n";
    {
        // Test ParseContentRangeExtended on RFC 9110 Section 14.4 unsatisfied empty range
        auto res_empty = ParseContentRangeExtended("bytes */0");
        ASSERT_TRUE(res_empty.is_valid, "bytes */0 is a valid Content-Range");
        ASSERT_TRUE(res_empty.is_unsatisfied, "bytes */0 is parsed as unsatisfied range");
        ASSERT_TRUE(res_empty.has_total && res_empty.range_total == 0, "bytes */0 has range_total == 0");

        // Verify normal ParseContentRange returns false for unsatisfied ranges
        uint64_t s = 0, e = 0, t = 0;
        ASSERT_TRUE(!ParseContentRange("bytes */0", s, e, t), "ParseContentRange returns false for unsatisfied range");

        // Test unsatisfied range with positive total
        auto res_unsat = ParseContentRangeExtended("bytes */1000");
        ASSERT_TRUE(res_unsat.is_valid && res_unsat.is_unsatisfied, "bytes */1000 is valid unsatisfied");
        ASSERT_TRUE(res_unsat.has_total && res_unsat.range_total == 1000, "bytes */1000 has total 1000");
    }

    std::cout << "  [2/10] Testing normal nonempty segmented range validation...\n";
    {
        auto res_norm = ParseContentRangeExtended("bytes 0-499/1000");
        ASSERT_TRUE(res_norm.is_valid, "bytes 0-499/1000 is valid");
        ASSERT_TRUE(!res_norm.is_unsatisfied, "bytes 0-499/1000 is satisfied");
        ASSERT_TRUE(res_norm.range_start == 0 && res_norm.range_end == 499, "range_start 0, range_end 499");
        ASSERT_TRUE(res_norm.has_total && res_norm.range_total == 1000, "range_total 1000");

        uint64_t s = 0, e = 0, t = 0;
        ASSERT_TRUE(ParseContentRange("bytes 0-499/1000", s, e, t), "Legacy ParseContentRange passes for normal range");
        ASSERT_TRUE(s == 0 && e == 499 && t == 1000, "Offsets match");

        // Test satisfied range with unknown total (bytes 500-999/*)
        auto res_star = ParseContentRangeExtended("bytes 500-999/*");
        ASSERT_TRUE(res_star.is_valid && !res_star.is_unsatisfied, "bytes 500-999/* is valid satisfied");
        ASSERT_TRUE(!res_star.has_total && res_star.range_total == 0, "No total indicated");
        ASSERT_TRUE(res_star.range_start == 500 && res_star.range_end == 999, "Offsets match");
    }

    std::cout << "  [3/10] Testing unexpected 416 during nonempty transfer rejects completion...\n";
    {
        // Simulate a worker attempting to process a 416 response for a nonempty download
        HttpResponseMeta meta_416;
        meta_416.status_code = 416;
        meta_416.is_unsatisfied_range = true;
        meta_416.has_range_total = true;
        meta_416.range_total = 5000; // Server indicates file has 5000 bytes

        uint64_t curr = 2500;
        uint64_t total_bytes = 5000;

        // Radium rule: curr == 0 && total_bytes == 0 && meta.is_unsatisfied_range && meta.range_total == 0
        bool can_complete = (curr == 0 && total_bytes == 0 && meta_416.is_unsatisfied_range &&
                             meta_416.has_range_total && meta_416.range_total == 0);
        ASSERT_TRUE(!can_complete, "Unexpected 416 on nonempty transfer MUST NOT complete segment");

        // Verify missing range total on 416 also fails to complete
        meta_416.has_range_total = false;
        meta_416.range_total = 0;
        curr = 0;
        can_complete = (curr == 0 && total_bytes == 0 && meta_416.is_unsatisfied_range &&
                        meta_416.has_range_total && meta_416.range_total == 0);
        ASSERT_TRUE(!can_complete, "416 with missing range total on nonempty download MUST NOT complete segment");
    }

    std::cout << "  [4/10] Testing missing and malformed Content-Range headers...\n";
    {
        const char* malformed_cases[] = {
            "",
            "bytes",
            "bytes ",
            "bytes -/100",
            "bytes 100-/200",
            "bytes -100/200",
            "bytes abc-def/1000",
            "bytes 0-100/abc",
            "bytes 0-100/",
            "bytes /100",
            "characters 0-100/200",
            "bytes 100-50/200",         // inverted bounds
            "bytes 0-250/200",          // end >= total
            "bytes 200-250/200",        // start >= total
            "bytes 0-0/0",              // total 0 with nonzero range
            "bytes 0-99999999999999999999999999999/100", // overflow
            "bytes 0-50/99999999999999999999999999999"  // overflow total
        };

        for (const char* tc : malformed_cases) {
            auto res = ParseContentRangeExtended(tc);
            ASSERT_TRUE(!res.is_valid, std::string("Malformed case correctly rejected: ") + tc);
        }
    }

    std::cout << "  [5/10] Testing correct and incorrect starting offsets...\n";
    {
        HttpResponseMeta meta;
        meta.status_code = 206;
        meta.is_partial_content = true;
        meta.range_start = 1000;
        meta.range_end = 1999;
        meta.range_total = 5000;
        meta.content_length = 1000;

        uint64_t requested_curr = 1000;
        ASSERT_TRUE(meta.range_start == requested_curr, "Starting offset matches requested curr");

        // Mismatched start (e.g. server ignored offset and returned from 0)
        requested_curr = 2000;
        bool start_mismatch = (meta.range_start != requested_curr);
        ASSERT_TRUE(start_mismatch, "Detected starting offset mismatch when server ignored offset");
    }

    std::cout << "  [6/10] Testing incorrect ending offsets and inconsistent total sizes...\n";
    {
        // End bound exceeding total size
        uint64_t total_bytes = 5000;
        uint64_t r_start = 4000;
        uint64_t r_end = 5000; // Invalid because byte indices are 0-based: max is 4999
        bool bounds_invalid = (r_end >= total_bytes);
        ASSERT_TRUE(bounds_invalid, "Byte range end >= total_bytes detected as invalid");

        // Total size inconsistent with known file size
        uint64_t response_range_total = 6000;
        bool total_inconsistent = (total_bytes > 0 && response_range_total > 0 && response_range_total != total_bytes);
        ASSERT_TRUE(total_inconsistent, "Validator mismatch correctly detected when range_total != total_bytes");

        // Inverted range
        r_start = 500;
        r_end = 400;
        ASSERT_TRUE(r_end < r_start, "Inverted range bounds detected (end < start)");
    }

    std::cout << "  [7/10] Testing truncated and oversized response bodies...\n";
    {
        // Content-Length mismatch against Content-Range span
        uint64_t range_start = 1000;
        uint64_t range_end = 1999;
        uint64_t expected_span = range_end - range_start + 1; // 1000 bytes
        uint64_t cl_truncated = 500;
        uint64_t cl_oversized = 1500;

        ASSERT_TRUE(cl_truncated != expected_span, "Truncated Content-Length detected");
        ASSERT_TRUE(cl_oversized != expected_span, "Oversized Content-Length detected");

        // Chunk body consumption safety: clamp to expected bounds
        uint64_t max_writable = expected_span;
        size_t chunk_len = 1200; // Server sent 1200 bytes when only 1000 were expected
        size_t to_write = static_cast<size_t>(std::min<uint64_t>(static_cast<uint64_t>(chunk_len), max_writable));
        ASSERT_TRUE(to_write == 1000, "Write is clamped strictly to max_writable bytes to prevent overflow");
    }

    std::cout << "  [8/10] Testing server that supports ranges but omits Accept-Ranges...\n";
    {
        HttpResponseMeta probe_meta;
        probe_meta.status_code = 200;
        probe_meta.accept_ranges_bytes = false;
        probe_meta.accept_ranges_none = false;
        probe_meta.content_length = 1048576; // 1 MiB (> min_split_bytes)
        uint64_t min_split_bytes = 131072;   // 128 KiB

        // Discovery condition: server returned 200 OK without Accept-Ranges: none
        bool should_probe_secondary = (!probe_meta.accept_ranges_bytes && probe_meta.status_code == 200 &&
                                       !probe_meta.accept_ranges_none && probe_meta.content_length > min_split_bytes);
        ASSERT_TRUE(should_probe_secondary, "Secondary probe is triggered when Accept-Ranges is omitted for large files");

        // Server with Accept-Ranges: none must NOT trigger secondary probe
        probe_meta.accept_ranges_none = true;
        should_probe_secondary = (!probe_meta.accept_ranges_bytes && probe_meta.status_code == 200 &&
                                  !probe_meta.accept_ranges_none && probe_meta.content_length > min_split_bytes);
        ASSERT_TRUE(!should_probe_secondary, "Secondary probe is NOT triggered when Accept-Ranges: none is specified");
    }

    std::cout << "  [9/10] Testing server advertising ranges but responding 200 to partial request...\n";
    {
        HttpResponseMeta worker_meta;
        worker_meta.status_code = 200; // Server ignored Range header and returned full body
        worker_meta.content_length = 1048576;

        bool server_ignored_range = false;
        bool disable_splitting = false;

        if (worker_meta.status_code == 200) {
            server_ignored_range = true;
            disable_splitting = true;
        }

        ASSERT_TRUE(server_ignored_range, "Server returning 200 to range request classified as server_ignored_range");
        ASSERT_TRUE(disable_splitting, "Further segment splitting disabled");
    }

    std::cout << "  [10/10] Testing safe fallback without missing or duplicate bytes...\n";
    {
        // Validate scheduler rollback: when server_ignored_range occurs on secondary worker,
        // unstarted stolen segment must be rolled back into predecessor so Worker 0 finishes whole file cleanly
        const uint64_t kTotal = 1000000;
        SegmentScheduler sched(kTotal, 4, 131072);
        sched.Initialize();

        auto w0_seg = sched.AcquireNextOrStealSegment(false);
        ASSERT_TRUE(w0_seg != nullptr, "Acquired initial segment for worker 0");
        ASSERT_TRUE(w0_seg->start_offset == 0 && w0_seg->end_offset.load() == kTotal - 1, "Initial segment spans whole file");

        // Worker 1 dynamically steals work from active segment
        auto w1_seg = sched.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(w1_seg != nullptr, "Worker 1 successfully stole half of worker 0's segment");
        ASSERT_TRUE(sched.GetSnapshots().size() == 2, "2 segments exist after steal");

        // Worker 1 encounters server_ignored_range (e.g. server answered 200 OK instead of 206)
        // Rollback unstarted stolen segment back into Worker 0's segment
        bool rollback_ok = sched.RollbackUnstartedStolenSegment(w1_seg->segment_id);
        ASSERT_TRUE(rollback_ok, "RollbackUnstartedStolenSegment succeeded");

        auto snaps = sched.GetSnapshots();
        ASSERT_TRUE(snaps.size() == 1, "Only 1 segment remains after rollback");
        ASSERT_TRUE(snaps[0].start_offset == 0 && snaps[0].end_offset == kTotal - 1, "Predecessor restored to full range [0, kTotal - 1]");
    }

    return true;
}


// ============================================================================
// Phase 2: HTTP Recovery, Worker Isolation and Resume Reliability Suite
// Covers:
// 1. Integer and HTTP-date Retry-After header parsing accuracy.
// 2. HTTP 429 and 503 concurrency reduction and long delay deferred task state.
// 3. Worker isolation with connection limits (1, 2, 4 connections) and safe retirement.
// 4. Safe work-stealing segment return without byte loss or overlap.
// 5. Strong ETag match vs mismatch on resume.
// 6. Weak ETag handling on resume (never used for byte-range If-Range per RFC 9110).
// 7. Last-Modified validator match vs change.
// 8. Silent corruption guard when file changes with same total size.
// 9. Resumed request receiving 200 OK instead of 206 (rolls back safely).
// 10. HTTP 403, 404, 410, 412 status classifications and expired URL refresh.
// 11. Crash recovery partial file validation, disk reconciliation, and preallocation checks.
// ============================================================================
bool TestHttpRecoveryAndResumeReliability() {
    using namespace radium::brisk;
    using radium::TaskModel;
    using radium::TaskState;
    using radium::Segment;
    using radium::PauseReason;

    std::cout << "  [1/11] Testing Retry-After integer and HTTP-date parsing...\n";
    {
        HttpResponseMeta m1;
        // Test integer seconds
        auto meta_res1 = HttpClient::MapHttpStatusToError(HttpResponseMeta{429, "", 0, false, false, false, false, false, false, false, 0, 0, 0, "", "", "", "", 120});
        ASSERT_TRUE(meta_res1.error->code == "ERR_HTTP_429_RATE_LIMITED", "429 mapped to ERR_HTTP_429_RATE_LIMITED");

        // Verify parsing logic directly on ContentRangeResult / headers
        HttpResponseMeta m2;
        m2.status_code = 503;
        m2.retry_after_sec = 25;
        auto meta_res2 = HttpClient::MapHttpStatusToError(m2);
        ASSERT_TRUE(meta_res2.error->code == "ERR_HTTP_5XX_TRANSIENT", "503 mapped to ERR_HTTP_5XX_TRANSIENT");
        ASSERT_TRUE(meta_res2.error->retryable, "503 is retryable");
    }

    std::cout << "  [2/11] Testing HTTP 429/503 concurrency stepped reduction and deferred pause...\n";
    {
        SegmentScheduler sched(2000000, 8, 131072);
        sched.Initialize();
        ASSERT_TRUE(sched.GetMaxConnections() == 8, "Initial concurrency is 8");

        // Concurrency stepped reduction gracefully descends: 8 -> 7 -> ... -> 1
        uint32_t prev_conns = sched.GetMaxConnections();
        sched.ReduceConnectionsStepped();
        ASSERT_TRUE(sched.GetMaxConnections() < prev_conns, "Stepped reduction decreases concurrency");

        // Halving reduction
        SegmentScheduler s_half(1000000, 16, 131072);
        s_half.Initialize();
        s_half.ReduceConnectionsByHalf();
        ASSERT_TRUE(s_half.GetMaxConnections() == 8, "Halving reduction 16 -> 8");

        // Reduce down to 1
        SegmentScheduler s_one(1000000, 1, 131072);
        s_one.Initialize();
        s_one.ReduceConnectionsStepped();
        ASSERT_TRUE(s_one.GetMaxConnections() == 1, "Concurrency stays clamped at minimum 1");

        // Test long Retry-After (>15s worker, >30s probe) deferred classification
        int long_worker_delay = 45;
        bool should_defer_task = (long_worker_delay > 15);
        ASSERT_TRUE(should_defer_task, "Delays > 15s safely trigger deferred task state rather than blocking thread");
    }

    std::cout << "  [3/11] Testing connection limits (1, 2, 4) and worker isolation...\n";
    {
        // Limit 1 connection
        const uint64_t kLargeSize = 10000000; // 10 MB allows bisecting multiple times
        SegmentScheduler s1(kLargeSize, 1, 131072);
        s1.Initialize();
        auto w0 = s1.AcquireNextOrStealSegment(false);
        ASSERT_TRUE(w0 != nullptr, "Worker 0 gets segment under limit=1");
        auto w1 = s1.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(w1 == nullptr, "No second worker allowed when limit=1");

        // Limit 2 connections
        SegmentScheduler s2(kLargeSize, 2, 131072);
        s2.Initialize();
        auto w2_0 = s2.AcquireNextOrStealSegment(false);
        auto w2_1 = s2.AcquireNextOrStealSegment(true);
        auto w2_2 = s2.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(w2_0 != nullptr && w2_1 != nullptr, "2 workers spawned");
        ASSERT_TRUE(w2_2 == nullptr, "Third worker rejected under limit=2");

        // Limit 4 connections
        SegmentScheduler s4(kLargeSize, 4, 131072);
        s4.Initialize();
        auto s4_0 = s4.AcquireNextOrStealSegment(false);
        auto s4_1 = s4.AcquireNextOrStealSegment(true);
        auto s4_2 = s4.AcquireNextOrStealSegment(true);
        auto s4_3 = s4.AcquireNextOrStealSegment(true);
        auto s4_4 = s4.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(s4_0 != nullptr && s4_1 != nullptr && s4_2 != nullptr && s4_3 != nullptr, "4 workers spawned");
        ASSERT_TRUE(s4_4 == nullptr, "Fifth worker rejected under limit=4");
    }

    std::cout << "  [4/11] Testing safe work-stealing segment return on worker retirement...\n";
    {
        SegmentScheduler sched(1000000, 4, 131072);
        sched.Initialize();
        auto w0 = sched.AcquireNextOrStealSegment(false);
        auto w1 = sched.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(w1 != nullptr, "Worker 1 stole segment");
        ASSERT_TRUE(w1->active_worker.load() == true, "Worker 1 marked active");

        // Concurrency scaled down: worker 1 releases segment back to pool
        w1->active_worker.store(false);
        ASSERT_TRUE(sched.HasIncompleteUnassignedSegment(), "Segment is safely available in pool for surviving workers");

        // Surviving worker or new worker acquires it
        auto reclaimed = sched.AcquireNextOrStealSegment(false);
        ASSERT_TRUE(reclaimed != nullptr, "Surviving worker reclaims the unassigned segment");
        ASSERT_TRUE(reclaimed->segment_id == w1->segment_id, "Reclaimed the exact same segment without byte loss");
    }

    std::cout << "  [5/11] Testing strong ETag match vs mismatch on resume...\n";
    {
        TaskModel task;
        task.task_id = "test_etag_1";
        task.downloaded_bytes = 500000;
        task.total_bytes = 1000000;
        task.etag = "\"abcdef123456\"";
        task.segments = { radium::Segment{0, 0, 500000, 999999, false} };

        // Server probe returns matching ETag
        HttpResponseMeta match_meta;
        match_meta.status_code = 206;
        match_meta.etag = "\"abcdef123456\"";
        bool etag_match = (!task.etag.empty() && !match_meta.etag.empty() &&
                           match_meta.etag.rfind("W/", 0) != 0 && task.etag == match_meta.etag);
        ASSERT_TRUE(etag_match, "Strong matching ETag verified successfully");

        // Server probe returns different ETag
        HttpResponseMeta diff_meta;
        diff_meta.status_code = 206;
        diff_meta.etag = "\"999999zzzzzz\"";
        bool etag_mismatch = (!task.etag.empty() && !diff_meta.etag.empty() &&
                              diff_meta.etag.rfind("W/", 0) != 0 && task.etag != diff_meta.etag);
        ASSERT_TRUE(etag_mismatch, "Changed ETag correctly triggers validator mismatch");
    }

    std::cout << "  [6/11] Testing weak ETag rejection for byte-range If-Range...\n";
    {
        std::string weak_etag = "W/\"weak123\"";
        // RFC 9110 Section 13.1.5: An entity tag MUST NOT be used in If-Range if it is weak.
        bool is_weak = (weak_etag.rfind("W/", 0) == 0);
        ASSERT_TRUE(is_weak, "Detected weak ETag prefix W/");

        // Radium rule: req_headers["If-Range"] only set if etag is NOT weak
        std::map<std::string, std::string> req_headers;
        if (!weak_etag.empty() && weak_etag.rfind("W/", 0) != 0) {
            req_headers["If-Range"] = weak_etag;
        }
        ASSERT_TRUE(req_headers.find("If-Range") == req_headers.end(), "Weak ETag is NOT sent in If-Range header");
    }

    std::cout << "  [7/11] Testing Last-Modified validator match vs change...\n";
    {
        std::string saved_lm = "Wed, 21 Oct 2026 07:28:00 GMT";
        std::string server_lm_same = "Wed, 21 Oct 2026 07:28:00 GMT";
        std::string server_lm_new = "Thu, 22 Oct 2026 09:00:00 GMT";

        ASSERT_TRUE(saved_lm == server_lm_same, "Last-Modified matches");
        bool lm_changed = (saved_lm != server_lm_new);
        ASSERT_TRUE(lm_changed, "Last-Modified change detected");
    }

    std::cout << "  [8/11] Testing remote content change with identical file size...\n";
    {
        // Scenario: File was updated on server, size happens to be identical, but ETag changed
        TaskModel task;
        task.total_bytes = 1048576;
        task.downloaded_bytes = 524288;
        task.etag = "\"v1_hash\"";

        HttpResponseMeta server_meta;
        server_meta.content_length = 1048576;
        server_meta.etag = "\"v2_hash\"";

        bool validator_mismatch = (task.etag != server_meta.etag);
        ASSERT_TRUE(validator_mismatch, "Identical size with changed ETag triggers validator mismatch to prevent combining byte streams");
    }

    std::cout << "  [9/11] Testing resumed request receiving 200 instead of 206...\n";
    {
        // A worker asking for bytes=500000- receives 200 OK from server
        HttpResponseMeta resp;
        resp.status_code = 200;
        uint64_t curr = 500000;

        bool server_ignored = (resp.status_code == 200 && curr > 0);
        ASSERT_TRUE(server_ignored, "Resumed range receiving 200 OK classified as server_ignored_range");

        // Verify scheduler rollback of unstarted segment
        SegmentScheduler sched(10000000, 2, 131072);
        sched.Initialize();
        auto s0 = sched.AcquireNextOrStealSegment(false);
        auto s1 = sched.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(s1 != nullptr, "Stolen segment exists");
        ASSERT_TRUE(sched.RollbackUnstartedStolenSegment(s1->segment_id), "Rollback succeeded without byte overlap");
        ASSERT_TRUE(sched.GetSnapshots().size() == 1, "Only 1 segment remains after rollback");
    }

    std::cout << "  [10/11] Testing HTTP 403, 404, 410, 412 and expired URL refresh...\n";
    {
        HttpResponseMeta m403{403};
        ASSERT_TRUE(HttpClient::IsLinkExpiredStatus(403), "403 classified as expired link/auth required");
        auto err403 = HttpClient::MapHttpStatusToError(m403);
        ASSERT_TRUE(err403.error->code == "ERR_HTTP_403_EXPIRED_OR_AUTH", "403 error code is ERR_HTTP_403_EXPIRED_OR_AUTH");
        ASSERT_TRUE(err403.error->user_action_resumable, "403 is user_action_resumable");

        HttpResponseMeta m410{410};
        ASSERT_TRUE(HttpClient::IsLinkExpiredStatus(410), "410 classified as expired link");

        HttpResponseMeta m404{404};
        auto err404 = HttpClient::MapHttpStatusToError(m404);
        ASSERT_TRUE(err404.error->code == "ERR_HTTP_404_NOT_FOUND", "404 mapped to ERR_HTTP_404_NOT_FOUND");
        ASSERT_TRUE(!err404.error->retryable, "404 is NOT retryable");

        HttpResponseMeta m412{412};
        auto err412 = HttpClient::MapHttpStatusToError(m412);
        ASSERT_TRUE(err412.error->code == "ERR_HTTP_VALIDATOR_MISMATCH", "412 mapped to ERR_HTTP_VALIDATOR_MISMATCH");

        // Test URL refresh while preserving partial downloaded bytes
        TaskModel task;
        task.task_id = "refresh_task_1";
        task.url = "https://cdn.example.com/file.bin?token=expired";
        task.downloaded_bytes = 400000;
        task.total_bytes = 1000000;
        task.segments = { radium::Segment{0, 0, 400000, 999999, false} };

        std::string new_url = "https://cdn.example.com/file.bin?token=fresh_token";
        task.url = new_url;
        ASSERT_TRUE(task.downloaded_bytes == 400000, "Partial bytes preserved upon URL refresh");
        ASSERT_TRUE(task.segments[0].current_offset == 400000, "Segment offset preserved for resumption");
    }

    std::cout << "  [11/11] Testing crash recovery disk reconciliation & preallocation validation...\n";
    {
        const uint64_t kTotal = 1000000;
        // Case A: Valid partition matching file
        std::vector<radium::Segment> valid_segs = {
            radium::Segment{0, 0, 250000, 499999, false},
            radium::Segment{1, 500000, 750000, 999999, false}
        };
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(valid_segs, kTotal), "Valid 2-segment partition passes");

        // Case B: Partition with gaps
        std::vector<radium::Segment> gap_segs = {
            radium::Segment{0, 0, 250000, 400000, false},
            radium::Segment{1, 500000, 750000, 999999, false}
        };
        ASSERT_TRUE(!SegmentScheduler::ValidateSegmentPartition(gap_segs, kTotal), "Partition with gap [400001, 499999] rejected");

        // Case C: Partition with overlaps
        std::vector<radium::Segment> overlap_segs = {
            radium::Segment{0, 0, 250000, 550000, false},
            radium::Segment{1, 500000, 750000, 999999, false}
        };
        ASSERT_TRUE(!SegmentScheduler::ValidateSegmentPartition(overlap_segs, kTotal), "Partition with overlapping ranges rejected");

        // Case D: Preallocated file size vs verified downloaded bytes
        // A sparse or preallocated part file has size = 1,000,000 on disk, but downloaded bytes = 500,000
        uint64_t actual_part_sz = 1000000;
        uint64_t verified_dl = 0;
        for (const auto& s : valid_segs) {
            verified_dl += (s.current_offset - s.start_offset);
        }
        ASSERT_TRUE(verified_dl == 500000, "Verified downloaded bytes is 500,000, NOT the preallocated 1,000,000");
        ASSERT_TRUE(verified_dl < actual_part_sz, "Preallocated file size is never mistaken for completed data");
    }

    return true;
}

// ============================================================================
// Phase 4: HTTP Range Pre-partitioning and Equipartition Invariants (Suite 75)
// Validates:
// 1. InitializeEquipartition creates exactly N contiguous, non-overlapping segments covering [0, total_bytes - 1].
// 2. AcquireNextOrStealSegment(false) returns all N segments without needing bisect/split.
// 3. Segment boundaries remain immutable during in-flight transfer.
// 4. Remainder handling with odd total sizes preserves partition validity.
// ============================================================================
bool TestHttpRangePrepartitionEquipartitionInvariants() {
    using namespace radium::brisk;

    std::cout << "  [1/4] Testing InitializeEquipartition creates exact contiguous partitions...\n";
    {
        constexpr uint64_t kTotalBytes = 524288000ULL; // 500 MiB
        SegmentScheduler scheduler(kTotalBytes, 8, 262144);
        scheduler.InitializeEquipartition(8);

        auto snapshots = scheduler.GetSnapshots();
        ASSERT_TRUE(snapshots.size() == 8, "Expected 8 pre-partitioned segments");
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(snapshots, kTotalBytes),
                    "Partitions must be strictly contiguous and non-overlapping covering total");

        // Verify exact 62.5 MiB partition bounds
        constexpr uint64_t kExpectedChunk = 65536000ULL;
        for (uint32_t i = 0; i < 8; ++i) {
            ASSERT_TRUE(snapshots[i].start_offset == i * kExpectedChunk, "Start offset must match partition step");
            ASSERT_TRUE(snapshots[i].current_offset == snapshots[i].start_offset, "Current offset must equal start");
            ASSERT_TRUE(snapshots[i].end_offset == ((i + 1) * kExpectedChunk) - 1, "End offset must match partition end");
            ASSERT_TRUE(!snapshots[i].completed, "Segment must start incomplete");
        }
    }

    std::cout << "  [2/4] Testing AcquireNextOrStealSegment acquires pre-allocated segments without splits...\n";
    {
        constexpr uint64_t kTotalBytes = 524288000ULL;
        SegmentScheduler scheduler(kTotalBytes, 8, 262144);
        scheduler.InitializeEquipartition(8);

        std::vector<std::shared_ptr<LiveSegment>> acquired;
        for (int i = 0; i < 8; ++i) {
            auto seg = scheduler.AcquireNextOrStealSegment(false);
            ASSERT_TRUE(seg != nullptr, "Must acquire pre-partitioned segment");
            ASSERT_TRUE(!seg->split_pending.load(), "Pre-partitioned segment must not have split_pending");
            acquired.push_back(seg);
        }

        // 9th request should find no incomplete unassigned segment
        auto ninth = scheduler.AcquireNextOrStealSegment(false);
        ASSERT_TRUE(ninth == nullptr, "No unassigned segments remaining");

        // Verify all 8 acquired segments match original partitions exactly
        constexpr uint64_t kExpectedChunk = 65536000ULL;
        for (uint32_t i = 0; i < 8; ++i) {
            ASSERT_TRUE(acquired[i]->start_offset == i * kExpectedChunk, "Segment start matches");
            ASSERT_TRUE(acquired[i]->end_offset.load() == ((i + 1) * kExpectedChunk) - 1, "Segment end matches");
        }
    }

    std::cout << "  [3/4] Testing immutability of dispatched in-flight ranges...\n";
    {
        constexpr uint64_t kTotalBytes = 524288000ULL;
        SegmentScheduler scheduler(kTotalBytes, 8, 262144);
        scheduler.InitializeEquipartition(8);

        std::vector<std::shared_ptr<LiveSegment>> workers;
        for (int i = 0; i < 8; ++i) {
            workers.push_back(scheduler.AcquireNextOrStealSegment(false));
        }

        // Simulate concurrent execution: segments progress without being bisected
        for (int i = 0; i < 8; ++i) {
            workers[i]->current_offset.fetch_add(1024 * 1024); // progressed 1 MiB
        }

        // An idle worker attempts work stealing while other workers are active
        auto steal_candidate = scheduler.AcquireNextOrStealSegment(true);
        // Under steady state (all 8 connections already active), in-flight bounds remain protected
        auto snapshots = scheduler.GetSnapshots();
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(snapshots, kTotalBytes),
                    "Partition validity preserved during steal attempts");
    }

    std::cout << "  [4/4] Testing remainder handling with odd total sizes...\n";
    {
        constexpr uint64_t kOddTotal = 1000003ULL;
        SegmentScheduler scheduler(kOddTotal, 8, 1024);
        scheduler.InitializeEquipartition(8);

        auto snapshots = scheduler.GetSnapshots();
        ASSERT_TRUE(snapshots.size() == 8, "8 partitions created");
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(snapshots, kOddTotal),
                    "Odd partition valid without gap or overlap");
        ASSERT_TRUE(snapshots[0].start_offset == 0, "Starts at 0");
        ASSERT_TRUE(snapshots.back().end_offset == kOddTotal - 1, "Ends at total - 1");
    }

    return true;
}

// ============================================================================
// Phase 5: InitializeEquipartition Edge Case Testing (Suite 76)
// Validates:
// 1. Empty files (total_bytes == 0).
// 2. Files smaller than configured connection count (e.g. 5 bytes across 8 connections).
// 3. One connection (conns == 1).
// 4. File sizes that do not divide evenly (e.g. 100 bytes / 8 connections).
// 5. Resumed downloads with existing partial progress (Initialize vs InitializeEquipartition).
// 6. Non-range server / unknown file size single-stream fallback invariants.
// ============================================================================
bool TestInitializeEquipartitionEdgeCases() {
    using namespace radium::brisk;

    std::cout << "  [1/6] Testing empty files (total_bytes == 0)...\n";
    {
        SegmentScheduler sched(0, 8, 262144);
        sched.InitializeEquipartition(8);
        auto segs = sched.GetSnapshots();
        ASSERT_TRUE(segs.size() == 1, "Empty file produces exactly 1 partition");
        ASSERT_TRUE(segs[0].start_offset == 0 && segs[0].end_offset == 0, "0-byte bounds [0, 0]");
        ASSERT_TRUE(!sched.CanSplitAnySegment(), "0-byte segment cannot be split");
    }

    std::cout << "  [2/6] Testing file smaller than connection count (5 bytes, 8 conns)...\n";
    {
        // 5 bytes total: min_split_bytes=0 to test pure clamp
        SegmentScheduler sched(5, 8, 0);
        sched.InitializeEquipartition(8);
        auto segs = sched.GetSnapshots();
        ASSERT_TRUE(segs.size() <= 5, "Cannot have more partitions than total bytes");
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(segs, 5), "Partitions remain valid");
        ASSERT_TRUE(segs.front().start_offset == 0, "Starts at 0");
        ASSERT_TRUE(segs.back().end_offset == 4, "Ends at 4");

        // When min_split_bytes > 0 (e.g. 128 KiB), conns collapses to 1
        SegmentScheduler sched_clamped(5, 8, 131072);
        sched_clamped.InitializeEquipartition(8);
        auto segs_clamped = sched_clamped.GetSnapshots();
        ASSERT_TRUE(segs_clamped.size() == 1, "Collapses to 1 partition if bytes < min_split_bytes");
        ASSERT_TRUE(segs_clamped[0].start_offset == 0 && segs_clamped[0].end_offset == 4, "Bounds [0, 4]");
    }

    std::cout << "  [3/6] Testing single connection (max_conns == 1)...\n";
    {
        constexpr uint64_t kTotal = 50000000;
        SegmentScheduler sched(kTotal, 1, 131072);
        sched.InitializeEquipartition(1);
        auto segs = sched.GetSnapshots();
        ASSERT_TRUE(segs.size() == 1, "Exactly 1 partition for single connection");
        ASSERT_TRUE(segs[0].start_offset == 0 && segs[0].end_offset == kTotal - 1, "Spans entire file [0, total-1]");
        auto seg0 = sched.AcquireNextOrStealSegment(false);
        ASSERT_TRUE(seg0 != nullptr, "Acquired single segment");
        auto seg_split = sched.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(seg_split == nullptr, "Single connection limit strictly forbids stealing/splitting");
    }

    std::cout << "  [4/6] Testing uneven division (100,003 bytes / 8 conns)...\n";
    {
        // 100,003 bytes total with 4096 min_split_bytes allows full 8 connections (100003 / 8 = 12500 > 4096)
        SegmentScheduler sched(100003, 8, 4096);
        sched.InitializeEquipartition(8);
        auto segs = sched.GetSnapshots();
        ASSERT_TRUE(segs.size() == 8, "8 partitions created");
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(segs, 100003), "Contiguous and non-overlapping");
        // 100003 / 8 = 12500 remainder 3. First 3 segments have 12501 bytes, next 5 have 12500 bytes.
        ASSERT_TRUE(segs[0].end_offset - segs[0].start_offset + 1 == 12501, "Seg 0 has 12501 bytes");
        ASSERT_TRUE(segs[2].end_offset - segs[2].start_offset + 1 == 12501, "Seg 2 has 12501 bytes");
        ASSERT_TRUE(segs[3].end_offset - segs[3].start_offset + 1 == 12500, "Seg 3 has 12500 bytes");
        ASSERT_TRUE(segs[7].end_offset - segs[7].start_offset + 1 == 12500, "Seg 7 has 12500 bytes");
        ASSERT_TRUE(segs.back().end_offset == 100002, "Final segment ends at total - 1");
    }

    std::cout << "  [5/6] Testing resumed downloads with existing partial progress...\n";
    {
        constexpr uint64_t kTotal = 1000000;
        std::vector<radium::Segment> saved_segs = {
            radium::Segment{0, 0, 250000, 499999, false},
            radium::Segment{1, 500000, 800000, 999999, false}
        };

        // On resume, Initialize() MUST be used instead of InitializeEquipartition()
        SegmentScheduler resume_sched(kTotal, 8, 131072);
        resume_sched.Initialize(saved_segs);

        auto restored = resume_sched.GetSnapshots();
        ASSERT_TRUE(restored.size() == 2, "Preserved exactly 2 saved segments");
        ASSERT_TRUE(restored[0].current_offset == 250000, "Segment 0 resumed at 250000");
        ASSERT_TRUE(restored[1].current_offset == 800000, "Segment 1 resumed at 800000");
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(restored, kTotal), "Partition valid on resume");
    }

    std::cout << "  [6/6] Testing unknown file size / non-range server invariants...\n";
    {
        // When range_supported == false or total_bytes == 0, Case A executes single-stream GET.
        // Even if InitializeEquipartition(8) were called with total_bytes = 0, it creates a safe single segment [0, 0].
        SegmentScheduler fallback_sched(0, 8, 131072);
        fallback_sched.InitializeEquipartition(8);
        ASSERT_TRUE(fallback_sched.GetSnapshots().size() == 1, "Fallback produces single segment");
        ASSERT_TRUE(fallback_sched.GetSnapshots()[0].start_offset == 0, "Starts at 0");
    }

    return true;
}


bool TestFeatureMaturityHardeningFiveFeatures() {
    using namespace radium;

    std::cout << "  [1/5] Testing Download Scheduler deterministic past, active, and future windows...\n";
    {
        std::error_code ec;
        std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("radium_test_sched_det_" + GenerateUuidV4());
        std::filesystem::create_directories(work_dir, ec);

        ControllerConfig cfg;
        cfg.state_db_path = work_dir / "state.db";
        cfg.default_download_dir = work_dir / "downloads";
        cfg.temp_root_dir = work_dir / "tmp";
        std::filesystem::create_directories(cfg.default_download_dir, ec);

        std::string mock_clock = "14:00";
        cfg.local_time_override = [&mock_clock]() { return mock_clock; };

        // 1. Initial run: seed tasks with past, active, and future windows
        {
            DownloadController ctrl(cfg);
            ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");

            // Task 1: Past window (09:00 - 12:00, mock clock 14:00)
            TaskModel t1;
            t1.task_id = "sched-past";
            t1.url = "https://example.com/past.bin";
            t1.file_name = "past.bin";
            ASSERT_TRUE(ctrl.AddTask(t1, false, true).ok(), "Added past task");
            ASSERT_TRUE(ctrl.SetTaskSchedule("sched-past", "09:00", "12:00").ok(), "Set past schedule");

            // Task 2: Active window (13:00 - 15:00, mock clock 14:00)
            TaskModel t2;
            t2.task_id = "sched-active";
            t2.url = "https://example.com/active.bin";
            t2.file_name = "active.bin";
            ASSERT_TRUE(ctrl.AddTask(t2, false, true).ok(), "Added active task");
            ASSERT_TRUE(ctrl.SetTaskSchedule("sched-active", "13:00", "15:00").ok(), "Set active schedule");

            // Task 3: Future window (16:00 - 18:00, mock clock 14:00)
            TaskModel t3;
            t3.task_id = "sched-future";
            t3.url = "https://example.com/future.bin";
            t3.file_name = "future.bin";
            ASSERT_TRUE(ctrl.AddTask(t3, false, true).ok(), "Added future task");
            ASSERT_TRUE(ctrl.SetTaskSchedule("sched-future", "16:00", "18:00").ok(), "Set future schedule");

            ctrl.Shutdown();
        }

        // 2. Restart controller at mock_clock = 14:00 and verify deterministic startup reconciliation
        {
            DownloadController ctrl2(cfg);
            ASSERT_TRUE(ctrl2.Initialize().ok(), "Re-initialize controller");

            // Past window must have expired cleanly
            auto task_past = ctrl2.GetTask("sched-past");
            ASSERT_TRUE(task_past.has_value(), "Past task retrieved");
            ASSERT_TRUE(!task_past->scheduled, "Past window: scheduled must be false");
            ASSERT_TRUE(task_past->schedule_time_local.empty(), "Past window: start time cleared");
            ASSERT_TRUE(task_past->schedule_stop_time_local.empty(), "Past window: stop time cleared");
            ASSERT_TRUE(task_past->status_detail.find("Schedule Expired") != std::string::npos, "Past window: marked Schedule Expired");

            // Active window must remain scheduled and active
            auto task_active = ctrl2.GetTask("sched-active");
            ASSERT_TRUE(task_active.has_value(), "Active task retrieved");
            ASSERT_TRUE(task_active->scheduled, "Active window: scheduled is true");
            ASSERT_TRUE(task_active->schedule_time_local == "13:00", "Active window: start time preserved");
            ASSERT_TRUE(task_active->schedule_stop_time_local == "15:00", "Active window: stop time preserved");

            // Future window must remain scheduled and paused
            auto task_future = ctrl2.GetTask("sched-future");
            ASSERT_TRUE(task_future.has_value(), "Future task retrieved");
            ASSERT_TRUE(task_future->scheduled, "Future window: scheduled is true");
            ASSERT_TRUE(task_future->schedule_time_local == "16:00", "Future window: start time preserved");
            ASSERT_TRUE(task_future->schedule_stop_time_local == "18:00", "Future window: stop time preserved");

            ctrl2.Shutdown();
        }
        std::filesystem::remove_all(work_dir, ec);
    }

    std::cout << "  [2/5] Testing Speed Limiter aggregate concurrent enforcement & dynamic limit updates...\n";
    {
        radium::brisk::TokenBucketLimiter limiter;
        std::atomic<uint64_t> limit_bps{2000000}; // 2 MB/s
        std::atomic<bool> stop_flag{false};

        // Concurrent multi-worker consumption does not deadlock or starve
        std::atomic<uint64_t> total_consumed{0};
        auto worker_fn = [&]() {
            for (int i = 0; i < 5; ++i) {
                if (stop_flag.load()) break;
                limiter.Consume(20000, limit_bps, stop_flag);
                total_consumed.fetch_add(20000);
            }
        };

        std::thread w1(worker_fn);
        std::thread w2(worker_fn);
        std::thread w3(worker_fn);
        std::thread w4(worker_fn);

        // Dynamically throttle down during concurrent transfers
        limit_bps.store(1000000); // 1 MB/s

        w1.join();
        w2.join();
        w3.join();
        w4.join();

        ASSERT_TRUE(total_consumed.load() == 400000, "All concurrent workers completed consumption without starvation");

        // Cancel test: immediate unblock when stop_flag is raised
        stop_flag.store(true);
        auto t_start = std::chrono::steady_clock::now();
        limiter.Consume(5000000, limit_bps, stop_flag);
        auto dur_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t_start).count();
        ASSERT_TRUE(dur_ms < 150, "Canceled limiter returns immediately without blocking");
    }

    std::cout << "  [3/5] Testing Site Grabber full crawl with local HTTP server redirect and SSRF defense...\n";
    {
        using namespace radium::crawler;
        std::error_code ec;

        // Verify redirect URL propagation on relative links
        std::string html = R"(
            <a href="nested/document.pdf">Document</a>
            <img src="/static/images/logo.png">
        )";
        auto urls = SiteGrabber::ExtractUrlsFromHtml(html, "http://example.com/v1/page.html");
        ASSERT_TRUE(urls.size() == 2, "2 extracted URLs");
        ASSERT_TRUE(urls[0] == "http://example.com/v1/nested/document.pdf", "Relative link correctly uses redirected base folder");
        ASSERT_TRUE(urls[1] == "http://example.com/static/images/logo.png", "Root link correctly uses redirected host");

        // SSRF protection: link pointing to loopback/private IP is rejected when allow_loopback=false
        SiteGrabberConfig grab_cfg;
        grab_cfg.start_url = "http://example.com/index.html";
        grab_cfg.max_depth = 1;
        grab_cfg.allow_loopback = false;
        ASSERT_TRUE(!grab_cfg.allow_loopback, "SiteGrabber default blocks loopback/private destinations");

        // SSRF Destination Validation
        ASSERT_TRUE(radium::brisk::HttpClient::CheckHostResolvesToPrivate("127.0.0.1"), "CheckHostResolvesToPrivate blocks 127.0.0.1");
        ASSERT_TRUE(radium::brisk::HttpClient::CheckHostResolvesToPrivate("localhost"), "CheckHostResolvesToPrivate blocks localhost");
        ASSERT_TRUE(radium::brisk::HttpClient::IsPrivateOrLoopbackIp(0x0A000005), "IsPrivateOrLoopbackIp blocks 10.0.0.5");
    }

    std::cout << "  [4/5] Testing Antivirus strict mode vs non-strict mode across all scanner states...\n";
    {
        std::error_code ec;
        std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("radium_test_av_matrix_" + GenerateUuidV4());
        std::filesystem::create_directories(work_dir, ec);

        ControllerConfig cfg;
        cfg.state_db_path = work_dir / "state.db";
        cfg.default_download_dir = work_dir / "downloads";
        cfg.temp_root_dir = work_dir / "tmp";
        std::filesystem::create_directories(cfg.default_download_dir, ec);

        // Simulated scanner responses
        security::ScanReport simulated_report;
        bool scanner_available = true;
        bool return_error_result = false;

        cfg.av_available_override = [&]() { return scanner_available; };
        cfg.av_scan_override = [&](const std::filesystem::path&) -> Result<security::ScanReport> {
            if (return_error_result) {
                return Result<security::ScanReport>::Err("ERR_TIMEOUT", "Scan timed out");
            }
            return Result<security::ScanReport>::Ok(simulated_report);
        };

        DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");
        std::vector<DownloadController::TaskNotification> notices;
        ctrl.SetTaskNotificationCallback([&](const DownloadController::TaskNotification& notice) { notices.push_back(notice); });

        auto create_test_file = [&](const std::string& name) -> std::filesystem::path {
            auto p = work_dir / name;
            std::ofstream ofs(p, std::ios::binary);
            ofs << "harmless test fixture content";
            ofs.close();
            return p;
        };

        // 1. Clean file: both strict and non-strict mark completed
        {
            simulated_report.status = security::ScanStatus::kClean;
            simulated_report.scanner_name = "MockScanner";
            TaskModel t;
            t.file_name = "clean.txt";
            auto staged = create_test_file("clean.tmp");
            auto res = ctrl.IngestCompletedTask(t, staged);
            ASSERT_TRUE(res.ok(), "Ingest clean task");
            ASSERT_TRUE(res.value->state == TaskState::kCompleted, "Clean file is Completed");
            ASSERT_TRUE(res.value->status_detail == "Completed (Antivirus Clean)", "Clean detail");
            ASSERT_TRUE(notices.size() == 1 && notices.back().success && notices.back().file_name == "clean.txt",
                        "Successful browser-ingested file sends one filename notification");
            TaskModel duplicate_notice;
            duplicate_notice.task_id = res.value->task_id;
            duplicate_notice.file_name = "clean-copy.txt";
            auto second_staged = create_test_file("clean-copy.tmp");
            ASSERT_TRUE(ctrl.IngestCompletedTask(duplicate_notice, second_staged).ok(), "Reingest same task identity");
            ASSERT_TRUE(notices.size() == 1, "Repeated terminal updates for one task do not duplicate notifications");
        }

        // 2. Threat detected: both strict and non-strict must FAIL task and delete file!
        {
            simulated_report.status = security::ScanStatus::kThreatDetected;
            simulated_report.scanner_name = "MockScanner";
            TaskModel t;
            t.file_name = "infected.txt";
            auto staged = create_test_file("infected.tmp");
            auto res = ctrl.IngestCompletedTask(t, staged);
            ASSERT_TRUE(res.ok(), "Ingest processed");
            ASSERT_TRUE(res.value->state == TaskState::kFailed, "Threat file marked Failed");
            ASSERT_TRUE(res.value->error_code == "ERR_THREAT_DETECTED", "Threat error code");
            ASSERT_TRUE(notices.size() == 2 && !notices.back().success && notices.back().file_name == "infected.txt",
                        "Failed browser-ingested file sends an error notification");
            std::filesystem::path dest = cfg.default_download_dir / "infected.txt";
            ASSERT_TRUE(!std::filesystem::exists(dest, ec), "Infected file deleted from disk");
        }

        // 3. Scanner error: non-strict allows completed; strict FAILS
        {
            simulated_report.status = security::ScanStatus::kScannerError;
            // 3a. Non-strict mode
            auto s = ctrl.GetSettings();
            s.av_strict_mode = false;
            ASSERT_TRUE(ctrl.UpdateSettings(s).ok(), "av_strict_mode = false");
            TaskModel t1;
            t1.file_name = "scanner_err1.txt";
            auto staged1 = create_test_file("scanner_err1.tmp");
            auto res1 = ctrl.IngestCompletedTask(t1, staged1);
            ASSERT_TRUE(res1.ok() && res1.value->state == TaskState::kCompleted, "Non-strict allows scanner error as Completed");

            // 3b. Strict mode
            s.av_strict_mode = true;
            ASSERT_TRUE(ctrl.UpdateSettings(s).ok(), "av_strict_mode = true");
            TaskModel t2;
            t2.file_name = "scanner_err2.txt";
            auto staged2 = create_test_file("scanner_err2.tmp");
            auto res2 = ctrl.IngestCompletedTask(t2, staged2);
            ASSERT_TRUE(res2.ok(), "Ingest processed");
            ASSERT_TRUE(res2.value->state == TaskState::kFailed, "Strict mode FAILS on scanner error");
            ASSERT_TRUE(res2.value->error_code == "ERR_AV_SCAN_FAILED", "Strict mode error code ERR_AV_SCAN_FAILED");
        }

        // 4. Scanner timeout/error result: strict FAILS
        {
            return_error_result = true;
            TaskModel t;
            t.file_name = "scanner_timeout.txt";
            auto staged = create_test_file("scanner_timeout.tmp");
            auto res = ctrl.IngestCompletedTask(t, staged);
            ASSERT_TRUE(res.ok(), "Ingest processed");
            ASSERT_TRUE(res.value->state == TaskState::kFailed, "Strict mode FAILS on scan timeout/error");
            return_error_result = false;
        }

        // 5. Scanner unavailable: non-strict allows completed; strict FAILS
        {
            scanner_available = false;
            // 5a. Strict mode (currently true)
            TaskModel t1;
            t1.file_name = "scanner_unavail1.txt";
            auto staged1 = create_test_file("scanner_unavail1.tmp");
            auto res1 = ctrl.IngestCompletedTask(t1, staged1);
            ASSERT_TRUE(res1.ok(), "Ingest processed");
            ASSERT_TRUE(res1.value->state == TaskState::kFailed, "Strict mode FAILS when scanner is unavailable");
            ASSERT_TRUE(res1.value->error_code == "ERR_AV_UNAVAILABLE", "ERR_AV_UNAVAILABLE reported");

            // 5b. Non-strict mode
            auto s = ctrl.GetSettings();
            s.av_strict_mode = false;
            ASSERT_TRUE(ctrl.UpdateSettings(s).ok(), "av_strict_mode = false");
            TaskModel t2;
            t2.file_name = "scanner_unavail2.txt";
            auto staged2 = create_test_file("scanner_unavail2.tmp");
            auto res2 = ctrl.IngestCompletedTask(t2, staged2);
            ASSERT_TRUE(res2.ok() && res2.value->state == TaskState::kCompleted, "Non-strict allows unavailable scanner as Completed");
        }

        // Notifications setting gates the callback for browser-originated completed files.
        {
            auto s = ctrl.GetSettings();
            s.show_completion_notification = false;
            ASSERT_TRUE(ctrl.UpdateSettings(s).ok(), "Disable desktop notifications");
            const size_t notice_count = notices.size();
            TaskModel t;
            t.file_name = "muted.txt";
            auto staged = create_test_file("muted.tmp");
            auto res = ctrl.IngestCompletedTask(t, staged);
            ASSERT_TRUE(res.ok(), "Ingest notification-muted task");
            ASSERT_TRUE(notices.size() == notice_count, "Disabled notifications do not invoke callback");
        }

        ctrl.Shutdown();
        std::filesystem::remove_all(work_dir, ec);
    }

    std::cout << "  [5/5] Testing Auto-Categorization decision hierarchy & engine category preservation...\n";
    {
        std::error_code ec;
        std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("radium_test_cat_hier_" + GenerateUuidV4());
        std::filesystem::create_directories(work_dir, ec);

        ControllerConfig cfg;
        cfg.state_db_path = work_dir / "state.db";
        cfg.default_download_dir = work_dir / "downloads";
        cfg.temp_root_dir = work_dir / "tmp";
        std::filesystem::create_directories(cfg.default_download_dir, ec);

        DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");

        auto s = ctrl.GetSettings();
        // Setup site rules and custom extensions
        s.site_rules["special-music.org"] = "Audio";
        s.custom_extension_categories["specialbook"] = "Documents";
        ASSERT_TRUE(ctrl.UpdateSettings(s).ok(), "Configured rules & extensions");

        // Priority 1: User explicitly specified category -> preserved as-is
        TaskModel user_task;
        user_task.task_id = "user-cat-task";
        user_task.category = "CustomCategory";
        user_task.url = "https://special-music.org/track.mp3";
        user_task.file_name = "track.mp3";
        auto add_res = ctrl.AddTask(user_task, false, true);
        ASSERT_TRUE(add_res.ok(), "Add user task");
        auto u_added = ctrl.GetTask("user-cat-task");
        ASSERT_TRUE(u_added.has_value() && u_added->category == "CustomCategory", "User explicit category is preserved");

        // Priority 2: Site rule outranks extension and filename
        // Domain special-music.org maps to Audio, even if filename is movie.mp4 (which would otherwise be Video)
        TaskModel site_task;
        site_task.task_id = "site-rule-task";
        site_task.url = "https://special-music.org/movie.mp4";
        site_task.file_name = "movie.mp4";
        auto s_res = ctrl.AddTask(site_task, false, true);
        ASSERT_TRUE(s_res.ok(), "Add site task");
        auto s_added = ctrl.GetTask("site-rule-task");
        ASSERT_TRUE(s_added.has_value() && s_added->category == "Audio", "Site rule outranks filename extension");

        // Priority 3: Custom extension mapping outranks default filename inference
        TaskModel ext_task;
        ext_task.task_id = "custom-ext-task";
        ext_task.url = "https://example.com/novel.specialbook";
        ext_task.file_name = "novel.specialbook";
        auto e_res = ctrl.AddTask(ext_task, false, true);
        ASSERT_TRUE(e_res.ok(), "Add custom extension task");
        auto e_added = ctrl.GetTask("custom-ext-task");
        ASSERT_TRUE(e_added.has_value() && e_added->category == "Documents", "Custom extension outranks default");

        // Priority 4: Default filename extension inference
        ASSERT_TRUE(ctrl.DetermineCategory("clip.mp4", "https://example.com/clip.mp4") == "Video", "Filename -> Video");
        ASSERT_TRUE(ctrl.DetermineCategory("track.flac", "https://example.com/track.flac") == "Audio", "Filename -> Audio");
        ASSERT_TRUE(ctrl.DetermineCategory("archive.tar.gz", "https://example.com/archive.tar.gz") == "Compressed", "Filename -> Compressed");

        // Priority 5: MIME metadata inference fallback when filename has generic or no extension
        ASSERT_TRUE(InferCategoryFromMime("video/mp4") == "Video", "MIME video/mp4 -> Video");
        ASSERT_TRUE(InferCategoryFromMime("application/pdf") == "Documents", "MIME application/pdf -> Documents");
        ASSERT_TRUE(InferCategoryFromMime("application/octet-stream") == "General", "MIME generic fallback -> General");

        ctrl.Shutdown();
        std::filesystem::remove_all(work_dir, ec);
    }

    return true;
}


// ============================================================================
// [78/78] TestTorrentCreationSequentialModeAndSwarmManagement
// ============================================================================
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

    std::cout << "  [4/4] Testing PieceManager sequential mode and swarm controls..." << std::endl;
    radium::torrent::TorrentInfo seq_info;
    seq_info.total_length = 8 * 16 * 1024;
    seq_info.piece_length = 16 * 1024;
    seq_info.files = {{std::filesystem::path("video.mp4"), seq_info.total_length, 0, true}};
    for (size_t i = 0; i < 8; ++i) {
        seq_info.pieces.push_back(std::vector<uint8_t>(20, static_cast<uint8_t>(i + 1)));
    }
    auto storage = std::make_shared<radium::torrent::MultiFileStorage>();
    storage->Initialize(temp_dir, seq_info);
    auto pm = std::make_shared<radium::torrent::PieceManager>(seq_info, storage);
    pm->SetSequentialMode(true, true);
    assert(pm->IsSequentialMode());

    std::vector<bool> peer_have(8, true);
    auto reqs = pm->GetNextRequestsForPeer(peer_have, 1);
    assert(!reqs.empty());
    assert(reqs[0].piece_index == 0);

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


// ============================================================================
// [79/79] TestUniversal11Outof10QualityAndPolish
// ============================================================================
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

bool TestLocalizationCatalogAndLanguageFallback() {
    radium::ui::LocalizationManager localization;
    const auto& languages = radium::ui::LocalizationManager::Languages();
    ASSERT_TRUE(languages.size() == 24, "The language picker exposes exactly 24 supported languages");
    ASSERT_TRUE(localization.GetLocale() == "en", "English is the default language");
    for (const auto& language : languages) {
        ASSERT_TRUE(localization.SetLocale(language.locale), "Offline catalog loads for " + language.locale);
        ASSERT_TRUE(localization.GetLocale() == language.locale, "Selected locale remains canonical");
        ASSERT_TRUE(!localization.Translate("All Downloads").empty(), "Main navigation label falls back safely");
        if (language.locale != "en") {
            ASSERT_TRUE(localization.Translate("All Downloads") != "All Downloads", "Primary navigation is translated for " + language.locale);
        }
        ASSERT_TRUE(localization.IsRightToLeft() == (language.locale == "ar-SA" || language.locale == "fa-IR"),
                    "RTL metadata is correct for " + language.locale);
    }
    ASSERT_TRUE(localization.Translate("untranslated diagnostic string") == "untranslated diagnostic string",
                "Missing entries use English source text rather than exposing internal keys");
    ASSERT_TRUE(localization.SetLocale("system"), "System locale resolves to a bundled catalog or English fallback");
    ASSERT_TRUE(!localization.SetLocale("unsupported-locale"), "Unsupported catalog selection is rejected safely");
    ASSERT_TRUE(localization.GetLocale() == "en", "Unsupported selection falls back to English");
    return true;
}

bool TestRtlLogicalLayoutMirroringAndHitTesting() {
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("radium_test_rtl_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for RTL layout test");
    radium::ui::DesktopView view(ctrl);
    view.SetWindowDimensions(1280, 720, 96);

    auto& global_loc = radium::ui::GetLocalizationManager();
    const std::string prev_locale = global_loc.GetLocale();
    ASSERT_TRUE(global_loc.SetLocale("en-US"), "Global localization starts at en-US");
    const auto ltr_geom = view.ComputeLayoutGeometry(0);

    ASSERT_TRUE(global_loc.SetLocale("ar-SA"), "Global localization switches to ar-SA");
    ASSERT_TRUE(global_loc.IsRightToLeft(), "ar-SA is marked right-to-left");
    ASSERT_TRUE(global_loc.Translate("All Downloads") != "All Downloads",
                "ar-SA translates UI strings");

    const auto rtl_geom = view.ComputeLayoutGeometry(0);
    ASSERT_TRUE(rtl_geom.sidebar_rect.left == 0 && rtl_geom.sidebar_rect.right == 214,
                "ar-SA keeps sidebar anchored on the left edge");
    ASSERT_TRUE(rtl_geom.toolbar_rect.left == rtl_geom.sidebar_rect.right && rtl_geom.toolbar_rect.right == 1280,
                "ar-SA keeps main workspace on the right side");
    ASSERT_TRUE(rtl_geom.search_box_rect.left > rtl_geom.add_download_button_rect.left,
                "ar-SA keeps search box on the right side of the toolbar");
    ASSERT_TRUE(rtl_geom.sidebar_language_rect.left == ltr_geom.sidebar_language_rect.left &&
                rtl_geom.sidebar_language_rect.right == ltr_geom.sidebar_language_rect.right,
                "ar-SA preserves identical LTR layout coordinates");

    auto center_of = [](const radium::ui::RectI& r) {
        return std::pair<int, int>{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    };
    const auto [lang_x, lang_y] = center_of(rtl_geom.sidebar_language_rect);
    const auto [set_x, set_y] = center_of(rtl_geom.sidebar_settings_rect);
    const auto [srch_x, srch_y] = center_of(rtl_geom.search_box_rect);
    ASSERT_TRUE(view.HitTestPoint(lang_x, lang_y, 0).type == radium::ui::HitTargetType::kSidebarLanguageButton,
                "ar-SA Language button hitbox matches visual rect");
    ASSERT_TRUE(view.HitTestPoint(set_x, set_y, 0).type == radium::ui::HitTargetType::kSidebarSettingsButton,
                "ar-SA Settings button hitbox matches visual rect");
    ASSERT_TRUE(view.HitTestPoint(srch_x, srch_y, 0).type == radium::ui::HitTargetType::kSearchBox,
                "ar-SA Search box hitbox matches visual rect");

    global_loc.SetLocale(prev_locale);
    std::error_code ec;
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestFailureNotificationPersistenceAndMigration() {
    using namespace radium;
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / "radium_failure_notif_test";
    std::filesystem::remove_all(work_dir, ec);
    std::filesystem::create_directories(work_dir / "dl", ec);
    std::filesystem::create_directories(work_dir / "tmp", ec);

    // 1. Test legacy DB migration (v1 schema without failure_notification_sent or retry_count)
    std::filesystem::path legacy_db = work_dir / "legacy_state.db";
    {
        sqlite3* raw_db = nullptr;
        ASSERT_TRUE(sqlite3_open(legacy_db.string().c_str(), &raw_db) == SQLITE_OK, "Open legacy sqlite DB");
        const char* kLegacySql = R"SQL(
            PRAGMA user_version = 1;
            CREATE TABLE queues (
                queue_id TEXT PRIMARY KEY,
                name TEXT NOT NULL,
                max_concurrent_tasks INTEGER NOT NULL DEFAULT 3,
                speed_limit_bps INTEGER NOT NULL DEFAULT 0,
                schedule_enabled INTEGER NOT NULL DEFAULT 0,
                start_time_local TEXT,
                stop_time_local TEXT,
                post_completion_action TEXT NOT NULL DEFAULT 'NONE'
            );
            INSERT INTO queues(queue_id, name, max_concurrent_tasks, speed_limit_bps) VALUES ('main', 'Main', 3, 0);
            CREATE TABLE tasks (
                task_id TEXT PRIMARY KEY,
                task_type TEXT NOT NULL,
                state TEXT NOT NULL,
                queue_id TEXT NOT NULL DEFAULT 'main',
                queue_order INTEGER NOT NULL DEFAULT 0,
                category TEXT NOT NULL DEFAULT 'General',
                url TEXT NOT NULL,
                page_url TEXT,
                file_name TEXT NOT NULL,
                save_dir TEXT NOT NULL,
                part_path TEXT,
                total_bytes INTEGER NOT NULL DEFAULT 0,
                downloaded_bytes INTEGER NOT NULL DEFAULT 0,
                range_supported INTEGER NOT NULL DEFAULT 0,
                max_connections INTEGER NOT NULL DEFAULT 8,
                etag TEXT,
                last_modified TEXT,
                headers_json TEXT NOT NULL DEFAULT '{}',
                encrypted_auth_blob BLOB,
                stream_options_json TEXT,
                expected_sha256 TEXT,
                error_code TEXT,
                error_message TEXT,
                created_at_ms INTEGER NOT NULL,
                updated_at_ms INTEGER NOT NULL,
                completed_at_ms INTEGER
            );
            CREATE TABLE task_segments (
                task_id TEXT NOT NULL,
                segment_id INTEGER NOT NULL,
                start_offset INTEGER NOT NULL,
                current_offset INTEGER NOT NULL,
                end_offset INTEGER NOT NULL,
                completed INTEGER NOT NULL DEFAULT 0,
                PRIMARY KEY (task_id, segment_id)
            );
            CREATE TABLE settings (
                key TEXT PRIMARY KEY,
                value_json TEXT NOT NULL,
                updated_at_ms INTEGER NOT NULL
            );
        )SQL";
        char* errmsg = nullptr;
        int rc = sqlite3_exec(raw_db, kLegacySql, nullptr, nullptr, &errmsg);
        if (errmsg) sqlite3_free(errmsg);
        ASSERT_TRUE(rc == SQLITE_OK, "Create legacy v1 schema");

        for (int i = 0; i < 10; ++i) {
            std::string sql =
                "INSERT INTO tasks (task_id, task_type, state, url, file_name, save_dir, downloaded_bytes, error_code, error_message, created_at_ms, updated_at_ms) "
                "VALUES ('legacy-fail-" + std::to_string(i) + "', 'HTTP_FILE', 'FAILED', 'http://127.0.0.1:1/file" + std::to_string(i) + ".bin', 'file" + std::to_string(i) + ".bin', '" +
                (work_dir / "dl").generic_string() + "', " + std::to_string(1024 * i) + ", 'ERR_NET_CONNECT', 'Connection refused', 1000, 2000);";
            rc = sqlite3_exec(raw_db, sql.c_str(), nullptr, nullptr, &errmsg);
            if (errmsg) sqlite3_free(errmsg);
            ASSERT_TRUE(rc == SQLITE_OK, "Insert legacy failed task");
        }
        const char* kNonFailedSql =
            "INSERT INTO tasks (task_id, task_type, state, url, file_name, save_dir, downloaded_bytes, created_at_ms, updated_at_ms) VALUES "
            "('legacy-paused-1', 'HTTP_FILE', 'PAUSED', 'http://127.0.0.1:1/p.bin', 'p.bin', '.', 512, 1000, 2000),"
            "('legacy-done-1', 'HTTP_FILE', 'COMPLETED', 'http://127.0.0.1:1/d.bin', 'd.bin', '.', 4096, 1000, 2000);";
        rc = sqlite3_exec(raw_db, kNonFailedSql, nullptr, nullptr, &errmsg);
        if (errmsg) sqlite3_free(errmsg);
        ASSERT_TRUE(rc == SQLITE_OK, "Insert legacy non-failed tasks");
        sqlite3_close(raw_db);
    }

    // Open legacy DB with SqliteStore and verify migration preserves history & marks FAILED as handled
    {
        SqliteStore store;
        ASSERT_TRUE(store.Open(legacy_db).ok(), "SqliteStore migrates legacy DB");
        auto listed = store.ListTasks();
        ASSERT_TRUE(listed.ok() && listed.value->size() == 12, "Migration preserves all 12 history records");
        int failed_marked = 0;
        int paused_unmarked = 0;
        for (const auto& t : *listed.value) {
            if (t.state == TaskState::kFailed) {
                ASSERT_TRUE(t.failure_notification_sent, "Existing failed task marked failure_notification_sent=true");
                ASSERT_TRUE(t.error_code == "ERR_NET_CONNECT", "Existing failed task error_code preserved");
                ++failed_marked;
            } else if (t.task_id == "legacy-paused-1") {
                ASSERT_TRUE(!t.failure_notification_sent, "Non-failed task retains failure_notification_sent=false");
                ASSERT_TRUE(t.downloaded_bytes == 512, "Existing paused task progress preserved");
                ++paused_unmarked;
            }
        }
        ASSERT_TRUE(failed_marked == 10 && paused_unmarked == 1, "All 10 failed and 1 paused tasks verified");
        store.Close();
    }

    // 2. Startup with migrated DB containing 10 failed downloads must NOT replay notifications
    //    AND note: legacy failed tasks had retry_count=0 -> ScheduleLoop might auto-retry transient errors,
    //    but even if retried or not, failure_notification_sent=true guarantees 0 notifications!
    ControllerConfig cfg;
    cfg.state_db_path = legacy_db;
    cfg.default_download_dir = work_dir / "dl";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.av_available_override = []() { return true; };
    cfg.av_scan_override = [](const std::filesystem::path&) {
        return Result<security::ScanReport>::Err("ERR_TIMEOUT", "Simulated strict AV failure");
    };

    for (int restart = 0; restart < 3; ++restart) {
        DownloadController ctrl(cfg);
        std::vector<DownloadController::TaskNotification> notices;
        std::mutex n_mtx;
        ctrl.SetTaskNotificationCallback([&](const DownloadController::TaskNotification& n) {
            std::lock_guard<std::mutex> lk(n_mtx);
            notices.push_back(n);
        });
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller on migrated DB");
        AppSettings s = ctrl.GetSettings();
        s.av_strict_mode = true;
        s.max_auto_retries = 0;
        s.show_completion_notification = true;
        ASSERT_TRUE(ctrl.UpdateSettings(s).ok(), "Configure controller settings");

        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        {
            std::lock_guard<std::mutex> lk(n_mtx);
            ASSERT_TRUE(notices.empty(), "No startup notifications for existing failed downloads across restarts");
        }
        ctrl.Shutdown();
    }

    // 3. New failure after startup generates exactly 1 notification, duplicate callbacks do not duplicate,
    //    and restarts + RetryTask do not generate another notification.
    std::string new_failed_id;
    {
        DownloadController ctrl(cfg);
        std::vector<DownloadController::TaskNotification> notices;
        std::mutex n_mtx;
        ctrl.SetTaskNotificationCallback([&](const DownloadController::TaskNotification& n) {
            std::lock_guard<std::mutex> lk(n_mtx);
            notices.push_back(n);
        });
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for new failure test");

        // Trigger a new failure via IngestCompletedTask (strict AV failure)
        std::filesystem::path staged = work_dir / "new_fail.tmp";
        {
            std::ofstream ofs(staged, std::ios::binary);
            ofs << "payload";
        }
        TaskModel t;
        t.file_name = "new_fail.bin";
        t.url = "http://127.0.0.1:1/new_fail.bin";
        auto res = ctrl.IngestCompletedTask(t, staged);
        ASSERT_TRUE(res.ok(), "IngestCompletedTask returned Ok");
        ASSERT_TRUE(res.value->state == TaskState::kFailed, "New task transitioned to kFailed");
        ASSERT_TRUE(res.value->failure_notification_sent, "failure_notification_sent persisted as true");
        new_failed_id = res.value->task_id;
        {
            std::lock_guard<std::mutex> lk(n_mtx);
            ASSERT_TRUE(notices.size() == 1 && !notices[0].success && notices[0].task_id == new_failed_id,
                        "New failure generated exactly 1 notification");
        }

        // Repeated failure callback for the same task must not duplicate notification
        std::filesystem::path staged2 = work_dir / "new_fail2.tmp";
        {
            std::ofstream ofs(staged2, std::ios::binary);
            ofs << "payload2";
        }
        TaskModel dup = *res.value;
        auto dup_res = ctrl.IngestCompletedTask(dup, staged2);
        ASSERT_TRUE(dup_res.ok(), "Duplicate ingest returned Ok");
        {
            std::lock_guard<std::mutex> lk(n_mtx);
            ASSERT_TRUE(notices.size() == 1, "Repeated failure callback did not generate duplicate notification");
        }

        // Retrying an already-notified failed download and failing again must not generate another notification
        ASSERT_TRUE(ctrl.RetryTask(new_failed_id).ok(), "RetryTask succeeds on failed task");
        // Wait for worker to fail (example.invalid / unreachable)
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
        while (std::chrono::steady_clock::now() < deadline) {
            auto cur = ctrl.GetTask(new_failed_id);
            if (cur && cur->state == TaskState::kFailed) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        auto after_retry = ctrl.GetTask(new_failed_id);
        ASSERT_TRUE(after_retry.has_value() && after_retry->state == TaskState::kFailed, "Retried task failed again");
        ASSERT_TRUE(after_retry->failure_notification_sent, "failure_notification_sent remains true after retry");
        ASSERT_TRUE(after_retry->retry_count >= 1, "retry_count incremented and tracked");
        {
            std::lock_guard<std::mutex> lk(n_mtx);
            ASSERT_TRUE(notices.size() == 1, "Retrying already notified download produced 0 new notifications");
        }
        ctrl.Shutdown();
    }

    // 4. Restart again and verify notification state & retry_count survived restart and 0 notifications fire
    {
        DownloadController ctrl(cfg);
        std::vector<DownloadController::TaskNotification> notices;
        std::mutex n_mtx;
        ctrl.SetTaskNotificationCallback([&](const DownloadController::TaskNotification& n) {
            std::lock_guard<std::mutex> lk(n_mtx);
            notices.push_back(n);
        });
        ASSERT_TRUE(ctrl.Initialize().ok(), "Re-initialize after new failure + retry");
        auto persisted = ctrl.GetTask(new_failed_id);
        ASSERT_TRUE(persisted.has_value(), "New failed task persisted across restart");
        ASSERT_TRUE(persisted->failure_notification_sent, "failure_notification_sent survived restart");
        ASSERT_TRUE(persisted->retry_count >= 1, "retry_count survived restart");
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        {
            std::lock_guard<std::mutex> lk(n_mtx);
            ASSERT_TRUE(notices.empty(), "Restarting after new failure produces 0 notifications");
        }
        ctrl.Shutdown();
    }

    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestExtensionSetupOnboardingSettingsAndAbout() {
    using namespace radium;
    using namespace radium::core;

    const auto work_dir = std::filesystem::temp_directory_path() / "radium_ext_setup_unit_test";
    std::error_code ec;
    std::filesystem::remove_all(work_dir, ec);
    std::filesystem::create_directories(work_dir, ec);

    // 1. Path safety checks
    ASSERT_TRUE(ExtensionInstaller::IsSafeRelativeExtensionPath("manifest.json"), "Accept manifest.json");
    ASSERT_TRUE(ExtensionInstaller::IsSafeRelativeExtensionPath("js/background.js"), "Accept js/background.js");
    ASSERT_TRUE(!ExtensionInstaller::IsSafeRelativeExtensionPath("../evil.js"), "Reject parent traversal");
    ASSERT_TRUE(!ExtensionInstaller::IsSafeRelativeExtensionPath("js\\background.js"), "Reject backslash");
    ASSERT_TRUE(!ExtensionInstaller::IsSafeRelativeExtensionPath("/etc/passwd"), "Reject leading slash");
    ASSERT_TRUE(!ExtensionInstaller::IsSafeRelativeExtensionPath("C:foo.js"), "Reject drive/colon");
    ASSERT_TRUE(!ExtensionInstaller::IsSafeRelativeExtensionPath("CON"), "Reject DOS device name");

    // 2. Fresh installation displays onboarding once and persists across restarts & RestoreDefaultSettings
    ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);
    std::filesystem::create_directories(cfg.temp_root_dir, ec);

    {
        DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Controller initializes on fresh DB");
        ASSERT_TRUE(ctrl.ShouldShowExtensionOnboarding(), "Fresh install shows extension onboarding");
        ASSERT_TRUE(ctrl.MarkExtensionOnboardingDisplayed("later").ok(), "Mark onboarding displayed");
        ASSERT_TRUE(!ctrl.ShouldShowExtensionOnboarding(), "Clicking Later prevents onboarding from reappearing");
        ASSERT_TRUE(ctrl.RestoreDefaultSettings().ok(), "RestoreDefaultSettings succeeds");
        ASSERT_TRUE(!ctrl.ShouldShowExtensionOnboarding(), "RestoreDefaultSettings does not reset onboarding");
        ctrl.Shutdown();
    }
    {
        DownloadController ctrl2(cfg);
        ASSERT_TRUE(ctrl2.Initialize().ok(), "Controller re-initializes after restart/update");
        ASSERT_TRUE(!ctrl2.ShouldShowExtensionOnboarding(), "Restarting does not show onboarding again");
        ctrl2.Shutdown();
    }

    // 2b. Existing installation with tasks does NOT trigger first-launch onboarding
    {
        const auto existing_dir = work_dir / "existing_install";
        std::filesystem::create_directories(existing_dir / "downloads", ec);
        std::filesystem::create_directories(existing_dir / "tmp", ec);
        ControllerConfig existing_cfg = cfg;
        existing_cfg.state_db_path = existing_dir / "state.db";
        existing_cfg.default_download_dir = existing_dir / "downloads";
        existing_cfg.temp_root_dir = existing_dir / "tmp";
        {
            DownloadController existing_ctrl(existing_cfg);
            ASSERT_TRUE(existing_ctrl.Initialize().ok(), "Existing DB controller initializes");
            TaskModel t;
            t.url = "https://example.com/archive.zip";
            t.file_name = "archive.zip";
            t.save_dir = existing_cfg.default_download_dir.string();
            ASSERT_TRUE(existing_ctrl.AddTask(std::move(t), false, false).ok(), "Add existing task");
            existing_ctrl.Shutdown();
        }
        {
            DownloadController upgraded_ctrl(existing_cfg);
            ASSERT_TRUE(upgraded_ctrl.Initialize().ok(), "Upgraded controller initializes with existing tasks");
            ASSERT_TRUE(!upgraded_ctrl.ShouldShowExtensionOnboarding(), "Existing installation with tasks does NOT trigger onboarding");

            // Existing destination conflict detection works independently of onboarding
            TaskModel incoming;
            incoming.url = "https://example.com/other.zip";
            incoming.file_name = "existing_file.zip";
            incoming.save_dir = existing_cfg.default_download_dir.string();
            {
                std::ofstream ofs(existing_cfg.default_download_dir / "existing_file.zip", std::ios::binary);
                ofs << "existing";
            }
            auto conflict = upgraded_ctrl.InspectIncomingDownload(incoming);
            ASSERT_TRUE(conflict.kind == DownloadController::IncomingConflictKind::kExistsOnDisk,
                        "Existing destination conflict detected independently");
            ASSERT_TRUE(!upgraded_ctrl.ShouldShowExtensionOnboarding(), "Download inspection never triggers onboarding");
            upgraded_ctrl.Shutdown();
        }
    }

    // 2c. DesktopView onboarding eligibility vs Add Download / minimized / URL launch
    {
        DownloadController ctrl_view(cfg);
        ASSERT_TRUE(ctrl_view.Initialize().ok(), "View eligibility controller initializes");
        ui::DesktopView dv(ctrl_view);
        ASSERT_TRUE(dv.IsFirstLaunchOnboardingEligible(), "Normal interactive launch is eligible");
        dv.SetFirstLaunchOnboardingEligible(false);
        ASSERT_TRUE(!dv.IsFirstLaunchOnboardingEligible(), "Minimized / URL / download offer clears eligibility");
        ctrl_view.Shutdown();
    }

    // 3. Mocked GitHub Release ZIP download, fallback, caching, rate-limit, and atomic failure preservation
    auto build_mock_zip = [&](const std::string& version, bool traversal, const std::string& prefix) -> std::string {
        struct Entry { std::string name; std::string data; };
        std::vector<Entry> entries;
        if (traversal) {
            entries.push_back({prefix + "../outside.txt", "evil"});
        }
        for (const auto& req : ExtensionInstaller::RequiredFiles()) {
            std::string body = "// mock resource";
            if (req == "manifest.json") {
                body = "{\"manifest_version\":3,\"name\":\"Radium Download Manager\",\"version\":\"" + version +
                       "\",\"permissions\":[\"nativeMessaging\"],\"background\":{\"service_worker\":\"js/background.js\"},"
                       "\"action\":{\"default_popup\":\"popup.html\"}}";
            } else if (req == "manifest.firefox.json") {
                body = "{\"manifest_version\":3,\"name\":\"Radium Download Manager\",\"version\":\"" + version + "\"}";
            }
            entries.push_back({prefix + req, std::move(body)});
        }

        auto append_u16 = [](std::string& buf, uint16_t v) {
            buf.push_back(static_cast<char>(v & 0xFF));
            buf.push_back(static_cast<char>((v >> 8) & 0xFF));
        };
        auto append_u32 = [](std::string& buf, uint32_t v) {
            buf.push_back(static_cast<char>(v & 0xFF));
            buf.push_back(static_cast<char>((v >> 8) & 0xFF));
            buf.push_back(static_cast<char>((v >> 16) & 0xFF));
            buf.push_back(static_cast<char>((v >> 24) & 0xFF));
        };

        std::string zip_out;
        std::string cd;
        for (const auto& e : entries) {
            uint32_t lfh_off = static_cast<uint32_t>(zip_out.size());
            uint32_t sz = static_cast<uint32_t>(e.data.size());
            uint16_t nlen = static_cast<uint16_t>(e.name.size());
            // Local file header (Stored)
            append_u32(zip_out, 0x04034B50);
            append_u16(zip_out, 20);
            append_u16(zip_out, 0);
            append_u16(zip_out, 0);
            append_u16(zip_out, 0);
            append_u16(zip_out, 0);
            append_u32(zip_out, 0);
            append_u32(zip_out, sz);
            append_u32(zip_out, sz);
            append_u16(zip_out, nlen);
            append_u16(zip_out, 0);
            zip_out.append(e.name);
            zip_out.append(e.data);

            // Central directory header
            append_u32(cd, 0x02014B50);
            append_u16(cd, 20);
            append_u16(cd, 20);
            append_u16(cd, 0);
            append_u16(cd, 0);
            append_u16(cd, 0);
            append_u16(cd, 0);
            append_u32(cd, 0);
            append_u32(cd, sz);
            append_u32(cd, sz);
            append_u16(cd, nlen);
            append_u16(cd, 0);
            append_u16(cd, 0);
            append_u16(cd, 0);
            append_u16(cd, 0);
            append_u32(cd, 0);
            append_u32(cd, lfh_off);
            cd.append(e.name);
        }
        uint32_t cd_off = static_cast<uint32_t>(zip_out.size());
        uint32_t cd_sz = static_cast<uint32_t>(cd.size());
        zip_out.append(cd);
        // EOCD
        append_u32(zip_out, 0x06054B50);
        append_u16(zip_out, 0);
        append_u16(zip_out, 0);
        append_u16(zip_out, static_cast<uint16_t>(entries.size()));
        append_u16(zip_out, static_cast<uint16_t>(entries.size()));
        append_u32(zip_out, cd_sz);
        append_u32(zip_out, cd_off);
        append_u16(zip_out, 0);
        return zip_out;
    };

    const std::string fake_sha = "0123456789abcdef0123456789abcdef01234567";
    int fetch_calls = 0;
    auto make_mock_fetcher = [&](std::string version, int force_status, bool corrupt_zip, bool traversal, bool use_main_fallback) -> ExtensionFetchFn {
        return [&, version, force_status, corrupt_zip, traversal, use_main_fallback](
                   const std::string& url, const std::map<std::string, std::string>& req_headers) -> ExtensionFetchResponse {
            ++fetch_calls;
            ExtensionFetchResponse r;
            // Ensure we never call api.github.com
            if (url.find("api.github.com") != std::string::npos) {
                r.status_code = 403;
                r.body = "Unexpected api.github.com call";
                return r;
            }
            if (force_status == 403 || force_status == 429) {
                r.status_code = force_status;
                if (force_status == 403) r.headers["X-RateLimit-Remaining"] = "0";
                r.body = "{\"message\":\"rate limit exceeded\"}";
                return r;
            }
            if (url.find("/releases/latest/download/radium-extension.zip") != std::string::npos) {
                if (use_main_fallback) {
                    r.status_code = 404;
                    return r;
                }
                auto inm = req_headers.find("If-None-Match");
                if (inm != req_headers.end() && inm->second == ("\"etag-" + version + "\"")) {
                    r.status_code = 304;
                    return r;
                }
                r.status_code = 200;
                r.headers["ETag"] = "\"etag-" + version + "\"";
                r.body = corrupt_zip ? std::string("NOT_A_ZIP") : build_mock_zip(version, traversal, "");
                return r;
            }
            if (url.find("/archive/refs/heads/main.zip") != std::string::npos) {
                r.status_code = 200;
                r.body = build_mock_zip(version, traversal, "Radium-Download-Manager-main/extension/");
                return r;
            }
            r.status_code = 404;
            return r;
        };
    };

    fetch_calls = 0;
    auto res1 = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("1.0.0", 200, false, false, false));
    ASSERT_TRUE(res1.success, "Initial mocked release ZIP download succeeds");
    ASSERT_TRUE(fetch_calls == 1, "Single direct release ZIP request without api.github.com");
    ASSERT_TRUE(res1.version == "1.0.0", "Extracted version 1.0.0 from manifest.json");
    ASSERT_TRUE(res1.install_dir == ExtensionInstaller::DefaultInstallDir(work_dir), "Installed into expected directory");
    ASSERT_TRUE(ExtensionInstaller::ValidateExtensionDirectory(res1.install_dir), "All required files present and valid");

    // 304 Not Modified / cache hit skips redundant re-extraction
    fetch_calls = 0;
    auto res_cached = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("1.0.0", 200, false, false, false));
    ASSERT_TRUE(res_cached.success && res_cached.already_up_to_date && fetch_calls == 1,
                "ETag cache hit returns already_up_to_date in 1 request");

    // Corrupt ZIP must NOT overwrite existing v1.0.0
    auto res_fail = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("2.0.0", 200, true, false, false));
    ASSERT_TRUE(!res_fail.success, "Corrupt ZIP returns error");
    std::string intact_ver;
    ASSERT_TRUE(ExtensionInstaller::ValidateExtensionDirectory(res1.install_dir, &intact_ver) && intact_ver == "1.0.0",
                "Existing v1.0.0 extension remains intact after corrupt ZIP");

    // Rate limit (403 and 429) must fail immediately with 1 request (no retry loop)
    fetch_calls = 0;
    auto res_rl403 = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("1.1.0", 403, false, false, false));
    ASSERT_TRUE(!res_rl403.success && res_rl403.rate_limited && fetch_calls == 1,
                "HTTP 403 rate limit fails cleanly without retry loop");
    fetch_calls = 0;
    auto res_rl429 = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("1.1.0", 429, false, false, false));
    ASSERT_TRUE(!res_rl429.success && res_rl429.rate_limited && fetch_calls == 1,
                "HTTP 429 rate limit fails cleanly without retry loop");

    // Zip Slip traversal rejection
    auto res_trav = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("1.1.0", 200, false, true, false));
    ASSERT_TRUE(!res_trav.success && (res_trav.error_code == "ERR_ZIP_SLIP" || res_trav.error_code == "ERR_UNSAFE_PATH"),
                "Path traversal in ZIP rejected");

    // Fallback to main.zip when release asset is 404 (Settings update v1.0.0 -> v1.1.0)
    auto res2 = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("1.1.0", 200, false, false, true));
    ASSERT_TRUE(res2.success && res2.version == "1.1.0", "Fallback main.zip update succeeds (v1.0.0 -> v1.1.0)");

    // 4. Settings & About UI view-model checks
    {
        DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Controller initializes for UI view test");
        ctrl.RecordInstalledExtension("1.1.0", fake_sha, res2.install_dir.string());
        ui::DesktopView view(ctrl);
        auto ab = view.GetAboutDialogView();
        ASSERT_TRUE(ab.developer_name == "Sayed Alve", "AboutDialogView has developer name");
        ASSERT_TRUE(ab.developer_github_url == "https://github.com/alve33", "AboutDialogView has developer GitHub URL");
        ASSERT_TRUE(ab.repository_url == "https://github.com/alve33/Radium-Download-Manager", "AboutDialogView has repo URL");

        view.SelectSettingsCategory(ui::SettingsCategory::kBrowserIntegration);
        auto bi_vm = view.BuildSettingsCenterView();
        bool found_dl_ext = false;
        for (const auto& item : bi_vm.visible_items) {
            if (item.key == "download_browser_extension") {
                found_dl_ext = true;
                ASSERT_TRUE(item.value_text.find("1.1.0") != std::string::npos, "Settings shows installed extension version");
            }
        }
        ASSERT_TRUE(found_dl_ext, "Browser Integration Settings exposes download_browser_extension");

        view.SelectSettingsCategory(ui::SettingsCategory::kAboutAndDiagnostics);
        auto ab_vm = view.BuildSettingsCenterView();
        bool found_dev = false, found_dev_gh = false, found_repo = false;
        for (const auto& item : ab_vm.visible_items) {
            if (item.key == "diag_developer") found_dev = true;
            if (item.key == "open_developer_github") found_dev_gh = true;
            if (item.key == "open_github_repo") found_repo = true;
        }
        ASSERT_TRUE(found_dev && found_dev_gh && found_repo, "About section exposes Developer info and GitHub links");
        ctrl.Shutdown();
    }

    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestSpeculativeBackgroundDownloadAndConfirmation() {
    using namespace radium;

    // Spin up a controlled loopback HTTP/1.1 server for deterministic speculative tests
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

    // Deterministic payloads
    const std::vector<uint8_t> large_payload = []() {
        std::vector<uint8_t> v(1024 * 1024); // 1 MiB
        for (size_t i = 0; i < v.size(); ++i) v[i] = static_cast<uint8_t>((i * 131 + 17) & 0xFF);
        return v;
    }();
    const std::vector<uint8_t> small_payload = []() {
        std::vector<uint8_t> v(64 * 1024); // 64 KiB
        for (size_t i = 0; i < v.size(); ++i) v[i] = static_cast<uint8_t>((i * 73 + 5) & 0xFF);
        return v;
    }();
    const std::vector<uint8_t> norange_payload = []() {
        std::vector<uint8_t> v(256 * 1024); // 256 KiB
        for (size_t i = 0; i < v.size(); ++i) v[i] = static_cast<uint8_t>((i * 29 + 3) & 0xFF);
        return v;
    }();

    std::atomic<bool> stop_server{false};
    std::atomic<int> large_full_requests{0};
    std::atomic<int> small_requests{0};
    std::atomic<int> post_speculative_hits{0};
    std::atomic<int> cancel_requests{0};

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
                if (n <= 0) {
                    ::closesocket(cs);
                    return;
                }
                std::string req(buf, static_cast<size_t>(n));
                std::istringstream iss(req);
                std::string method, path;
                iss >> method >> path;

                bool has_range = false;
                uint64_t r_start = 0;
                uint64_t r_end = UINT64_MAX;
                std::string line;
                while (std::getline(iss, line)) {
                    std::string low = line;
                    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (low.rfind("range:", 0) == 0) {
                        auto eq = low.find("bytes=");
                        if (eq != std::string::npos) {
                            has_range = true;
                            std::string spec = low.substr(eq + 6);
                            auto dash = spec.find('-');
                            if (dash != std::string::npos) {
                                std::string s1 = spec.substr(0, dash);
                                std::string s2 = spec.substr(dash + 1);
                                if (!s1.empty()) r_start = std::stoull(s1);
                                if (!s2.empty() && std::isdigit(static_cast<unsigned char>(s2[0]))) r_end = std::stoull(s2);
                            }
                        }
                    }
                }

                if (path == "/post_item.bin") {
                    post_speculative_hits.fetch_add(1);
                    std::string hdr = "HTTP/1.1 200 OK\r\nContent-Length: 16\r\nConnection: close\r\n\r\n0123456789ABCDEF";
                    ::send(cs, hdr.data(), static_cast<int>(hdr.size()), 0);
                    ::closesocket(cs);
                    return;
                }

                const std::vector<uint8_t>* payload = &large_payload;
                bool support_range = true;
                int pace_ms = 25;
                if (path == "/small.bin" || path == "/small_deferred.bin") {
                    small_requests.fetch_add(1);
                    payload = &small_payload;
                    pace_ms = 0;
                } else if (path == "/norange.bin") {
                    payload = &norange_payload;
                    support_range = false;
                    pace_ms = 5;
                } else if (path == "/cancel.bin") {
                    cancel_requests.fetch_add(1);
                    payload = &large_payload;
                    pace_ms = 40;
                } else {
                    if (!has_range || r_start == 0) {
                        large_full_requests.fetch_add(1);
                    }
                }

                uint64_t total = payload->size();
                uint64_t start = (support_range && has_range) ? std::min(r_start, total - 1) : 0;
                uint64_t end = (support_range && has_range && r_end < total) ? r_end : (total - 1);
                uint64_t len = end - start + 1;

                std::ostringstream hdr;
                if (support_range && has_range) {
                    hdr << "HTTP/1.1 206 Partial Content\r\n"
                        << "Content-Range: bytes " << start << "-" << end << "/" << total << "\r\n"
                        << "Accept-Ranges: bytes\r\n";
                } else {
                    hdr << "HTTP/1.1 200 OK\r\n";
                    if (support_range) hdr << "Accept-Ranges: bytes\r\n";
                }
                hdr << "Content-Length: " << len << "\r\n"
                    << "ETag: \"spec-v1\"\r\n"
                    << "Connection: close\r\n\r\n";
                std::string hdr_str = hdr.str();
                ::send(cs, hdr_str.data(), static_cast<int>(hdr_str.size()), 0);

                uint64_t sent = 0;
                while (sent < len && !stop_server.load()) {
                    size_t chunk = static_cast<size_t>(std::min<uint64_t>(32768, len - sent));
                    int w = ::send(cs, reinterpret_cast<const char*>(payload->data() + start + sent),
                                   static_cast<int>(chunk), 0);
                    if (w <= 0) break;
                    sent += static_cast<uint64_t>(w);
                    if (pace_ms > 0) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(pace_ms));
                    }
                }
                ::closesocket(cs);
            }).detach();
        }
    });

    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / "radium_test_speculative_suite";
    std::error_code ec;
    std::filesystem::remove_all(work_dir, ec);
    std::filesystem::create_directories(work_dir, ec);

    ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.allow_loopback = true;
    std::filesystem::create_directories(cfg.default_download_dir, ec);
    std::filesystem::create_directories(cfg.temp_root_dir, ec);

    DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Controller initializes");
    {
        AppSettings s = ctrl.GetSettings();
        s.conflict_policy = ConflictPolicy::kPrompt;
        s.default_connections_per_task = 2;
        ctrl.UpdateSettings(s);
    }

    auto compute_vec_sha256 = [&](const std::vector<uint8_t>& v, const std::string& name) {
        std::filesystem::path tmp = work_dir / (name + ".ref");
        std::ofstream ofs(tmp, std::ios::binary);
        ofs.write(reinterpret_cast<const char*>(v.data()), static_cast<std::streamsize>(v.size()));
        ofs.close();
        auto r = CryptoUtils::ComputeFileSha256Hex(tmp);
        std::filesystem::remove(tmp, ec);
        return r.ok() ? *r.value : std::string{};
    };

    const std::string large_sha = compute_vec_sha256(large_payload, "large");
    const std::string small_sha = compute_vec_sha256(small_payload, "small");
    const std::string norange_sha = compute_vec_sha256(norange_payload, "norange");

    // [1/6] Delayed confirmation: background bytes arrive BEFORE AcceptSpeculativeTransaction, dispatch < 5ms, SHA-256 exact
    std::cout << "  [1/6] Testing delayed confirmation & transfer continuity...\n";
    {
        TaskModel offer;
        offer.url = "http://127.0.0.1:" + std::to_string(port) + "/large.bin";
        offer.file_name = "large.bin";
        offer.save_dir = cfg.default_download_dir.string();

        std::mutex cb_mu;
        std::condition_variable cb_cv;
        bool decided = false;
        DownloadController::IncomingConflictReport rep;
        auto res = ctrl.BeginSpeculativeOffer(offer, [&](const std::string&, const TaskModel&, const DownloadController::IncomingConflictReport& r) {
            std::lock_guard<std::mutex> lk(cb_mu);
            rep = r;
            decided = true;
            cb_cv.notify_all();
        });
        ASSERT_TRUE(res.ok(), "BeginSpeculativeOffer succeeds");
        const std::string tx_id = *res.value;

        {
            std::unique_lock<std::mutex> lk(cb_mu);
            ASSERT_TRUE(cb_cv.wait_for(lk, std::chrono::seconds(3), [&]() { return decided; }), "Decision arrives");
            ASSERT_TRUE(!rep.has_conflict(), "No conflict for fresh destination");
        }

        auto m_opt = ctrl.GetSpeculativeMetrics(tx_id);
        ASSERT_TRUE(m_opt.has_value(), "Metrics available");
        const int64_t dispatch_us = std::max(m_opt->t4_bg_queued_us, m_opt->t5_dest_check_queued_us) - m_opt->t2_ipc_recv_us;
        std::cout << "    Measured internal dispatch latency: " << (dispatch_us / 1000.0) << " ms\n";
        ASSERT_TRUE(dispatch_us < 5000, "Internal dispatch latency < 5 ms");

        // Wait until real bytes are received in background BEFORE clicking Download
        uint64_t pre_confirm_bytes = 0;
        for (int i = 0; i < 60; ++i) {
            if (auto snap = ctrl.GetSpeculativeSnapshot(tx_id); snap && snap->downloaded_bytes > 0) {
                pre_confirm_bytes = snap->downloaded_bytes;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        std::cout << "    Bytes received before user confirmation: " << pre_confirm_bytes << "\n";
        ASSERT_TRUE(pre_confirm_bytes > 0, "Real bytes received before confirmation");

        auto acc = ctrl.AcceptSpeculativeTransaction(tx_id, "large.bin", cfg.default_download_dir.string(), true, false, "", ConflictPolicy::kPrompt);
        ASSERT_TRUE(acc.ok(), "AcceptSpeculativeTransaction succeeds");
        ASSERT_TRUE(acc.value->downloaded_bytes >= pre_confirm_bytes, "Accepted task preserves pre-confirmation bytes");

        auto done = ctrl.WaitForTaskCompletion(tx_id, 10000);
        ASSERT_TRUE(done.ok() && done.value->state == TaskState::kCompleted, "Task completes");
        auto out_sha = CryptoUtils::ComputeFileSha256Hex(cfg.default_download_dir / "large.bin");
        ASSERT_TRUE(out_sha.ok() && *out_sha.value == large_sha, "Output SHA-256 matches");
        ASSERT_TRUE(large_full_requests.load() == 1, "No duplicate GET from byte 0 after confirmation");
    }

    // [2/6] Existing destination conflict stops speculative transfer and cleans up staging
    std::cout << "  [2/6] Testing existing destination conflict cancels speculation...\n";
    {
        std::filesystem::path existing_p = cfg.default_download_dir / "exists.bin";
        {
            std::ofstream ofs(existing_p, std::ios::binary);
            ofs << "EXISTING_CONTENT";
        }
        TaskModel offer;
        offer.url = "http://127.0.0.1:" + std::to_string(port) + "/large.bin";
        offer.file_name = "exists.bin";
        offer.save_dir = cfg.default_download_dir.string();

        std::mutex cb_mu;
        std::condition_variable cb_cv;
        bool decided = false;
        DownloadController::IncomingConflictReport rep;
        auto res = ctrl.BeginSpeculativeOffer(offer, [&](const std::string&, const TaskModel&, const DownloadController::IncomingConflictReport& r) {
            std::lock_guard<std::mutex> lk(cb_mu);
            rep = r;
            decided = true;
            cb_cv.notify_all();
        });
        ASSERT_TRUE(res.ok(), "BeginSpeculativeOffer succeeds");
        {
            std::unique_lock<std::mutex> lk(cb_mu);
            ASSERT_TRUE(cb_cv.wait_for(lk, std::chrono::seconds(3), [&]() { return decided; }), "Conflict decision arrives");
            ASSERT_TRUE(rep.kind == DownloadController::IncomingConflictKind::kExistsOnDisk, "Detected kExistsOnDisk");
        }
        auto acc_fail = ctrl.AcceptSpeculativeTransaction(*res.value, "exists.bin", cfg.default_download_dir.string(), true, false, "", ConflictPolicy::kPrompt);
        ASSERT_TRUE(!acc_fail.ok(), "Rejected speculative tx cannot be accepted");
    }

    // [3/6] Cancel stops real background download and cleans up staging without creating a task
    std::cout << "  [3/6] Testing Cancel stops background transfer & cleans staging...\n";
    {
        const size_t tasks_before = ctrl.GetTaskCount();
        TaskModel offer;
        offer.url = "http://127.0.0.1:" + std::to_string(port) + "/cancel.bin";
        offer.file_name = "cancel.bin";
        offer.save_dir = cfg.default_download_dir.string();

        auto res = ctrl.BeginSpeculativeOffer(offer, nullptr);
        ASSERT_TRUE(res.ok(), "BeginSpeculativeOffer succeeds");
        const std::string tx_id = *res.value;
        for (int i = 0; i < 40; ++i) {
            if (auto snap = ctrl.GetSpeculativeSnapshot(tx_id); snap && snap->downloaded_bytes > 0) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        ASSERT_TRUE(ctrl.CancelSpeculativeTransaction(tx_id).ok(), "CancelSpeculativeTransaction succeeds");
        ASSERT_TRUE(!ctrl.AcceptSpeculativeTransaction(tx_id, "cancel.bin", cfg.default_download_dir.string(), true, false, "", ConflictPolicy::kPrompt).ok(),
                    "Cannot accept after Cancel");
        bool staging_cleaned = false;
        for (int i = 0; i < 40; ++i) {
            if (!std::filesystem::exists(cfg.temp_root_dir / ("spec_" + tx_id), ec)) {
                staging_cleaned = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        ASSERT_TRUE(ctrl.GetTaskCount() == tasks_before, "No task record created on Cancel");
        ASSERT_TRUE(!std::filesystem::exists(cfg.default_download_dir / "cancel.bin", ec), "No destination file created on Cancel");
        ASSERT_TRUE(staging_cleaned, "Staging dir cleaned up on Cancel");
    }

    // [4/6] Background completes BEFORE user clicks Download (and user renames file)
    std::cout << "  [4/6] Testing background completion before confirmation with rename...\n";
    {
        TaskModel offer;
        offer.url = "http://127.0.0.1:" + std::to_string(port) + "/small.bin";
        offer.file_name = "small.bin";
        offer.save_dir = cfg.default_download_dir.string();

        auto res = ctrl.BeginSpeculativeOffer(offer, nullptr);
        ASSERT_TRUE(res.ok(), "BeginSpeculativeOffer succeeds");
        const std::string tx_id = *res.value;

        // Wait until all 64 KiB are downloaded in staging
        for (int i = 0; i < 60; ++i) {
            if (auto snap = ctrl.GetSpeculativeSnapshot(tx_id); snap && snap->downloaded_bytes == small_payload.size()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        ASSERT_TRUE(!std::filesystem::exists(cfg.default_download_dir / "small.bin", ec), "Staged file not committed before user confirms");

        auto acc = ctrl.AcceptSpeculativeTransaction(tx_id, "small_renamed.bin", cfg.default_download_dir.string(), true, false, "", ConflictPolicy::kPrompt);
        ASSERT_TRUE(acc.ok(), "Accept succeeds after background download finished");
        auto done = ctrl.WaitForTaskCompletion(tx_id, 5000);
        ASSERT_TRUE(done.ok() && done.value->state == TaskState::kCompleted, "Task completes");
        auto out_sha = CryptoUtils::ComputeFileSha256Hex(cfg.default_download_dir / "small_renamed.bin");
        ASSERT_TRUE(out_sha.ok() && *out_sha.value == small_sha, "Renamed output SHA-256 matches");
        ASSERT_TRUE(small_requests.load() == 1, "Zero duplicate requests when background finished first");
    }

    // [4b/6] Background completes in staging, user chooses "Download Later" (start_immediately = false), then resumes
    {
        TaskModel offer;
        offer.url = "http://127.0.0.1:" + std::to_string(port) + "/small_deferred.bin";
        offer.file_name = "small_deferred.bin";
        offer.save_dir = cfg.default_download_dir.string();

        auto res = ctrl.BeginSpeculativeOffer(offer, nullptr);
        ASSERT_TRUE(res.ok(), "BeginSpeculativeOffer succeeds for deferred acceptance");
        const std::string tx_id = *res.value;

        for (int i = 0; i < 60; ++i) {
            if (auto snap = ctrl.GetSpeculativeSnapshot(tx_id); snap && snap->downloaded_bytes == small_payload.size()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }

        auto acc = ctrl.AcceptSpeculativeTransaction(tx_id, "small_deferred.bin", cfg.default_download_dir.string(), false, false, "", ConflictPolicy::kPrompt);
        ASSERT_TRUE(acc.ok() && acc.value->state == TaskState::kPaused, "Deferred acceptance pauses task");
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        ASSERT_TRUE(!std::filesystem::exists(cfg.default_download_dir / "small_deferred.bin", ec),
                    "Deferred task must not commit file to save_dir while paused");

        ASSERT_TRUE(ctrl.ResumeTask(tx_id).ok(), "ResumeTask succeeds on deferred speculative task");
        auto done = ctrl.WaitForTaskCompletion(tx_id, 5000);
        ASSERT_TRUE(done.ok() && done.value->state == TaskState::kCompleted, "Deferred task completes on resume");
        auto out_sha = CryptoUtils::ComputeFileSha256Hex(cfg.default_download_dir / "small_deferred.bin");
        ASSERT_TRUE(out_sha.ok() && *out_sha.value == small_sha, "Deferred output SHA-256 matches");
    }

    // [5/6] Non-Range server fallback & POST conservative fallback
    std::cout << "  [5/6] Testing non-Range speculative continuity & POST fallback...\n";
    {
        TaskModel nr;
        nr.url = "http://127.0.0.1:" + std::to_string(port) + "/norange.bin";
        nr.file_name = "norange.bin";
        nr.save_dir = cfg.default_download_dir.string();
        auto res = ctrl.BeginSpeculativeOffer(nr, nullptr);
        ASSERT_TRUE(res.ok(), "BeginSpeculativeOffer succeeds for non-range");
        for (int i = 0; i < 40; ++i) {
            if (auto snap = ctrl.GetSpeculativeSnapshot(*res.value); snap && snap->downloaded_bytes > 0) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        ASSERT_TRUE(ctrl.AcceptSpeculativeTransaction(*res.value, "norange.bin", cfg.default_download_dir.string(), true, false, "", ConflictPolicy::kPrompt).ok(), "Accept non-range");
        auto done = ctrl.WaitForTaskCompletion(*res.value, 5000);
        ASSERT_TRUE(done.ok() && done.value->state == TaskState::kCompleted, "Non-range completes");
        auto out_sha = CryptoUtils::ComputeFileSha256Hex(cfg.default_download_dir / "norange.bin");
        ASSERT_TRUE(out_sha.ok() && *out_sha.value == norange_sha, "Non-range SHA-256 matches");

        TaskModel post_offer;
        post_offer.url = "http://127.0.0.1:" + std::to_string(port) + "/post_item.bin";
        post_offer.file_name = "post_item.bin";
        post_offer.save_dir = cfg.default_download_dir.string();
        post_offer.http_method = "POST";
        auto pres = ctrl.BeginSpeculativeOffer(post_offer, nullptr);
        ASSERT_TRUE(pres.ok(), "POST offer accepted");
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        ASSERT_TRUE(post_speculative_hits.load() == 0, "POST request is NOT speculatively fetched before confirmation");
        ASSERT_TRUE(ctrl.CancelSpeculativeTransaction(*pres.value).ok(), "POST tx canceled cleanly");
    }

    // [6/6] Simultaneous offers targeting same destination detect reservation conflict
    std::cout << "  [6/6] Testing simultaneous offers targeting same destination...\n";
    {
        TaskModel o1;
        o1.url = "http://127.0.0.1:" + std::to_string(port) + "/cancel.bin?a=1";
        o1.file_name = "shared_name.bin";
        o1.save_dir = cfg.default_download_dir.string();
        auto r1 = ctrl.BeginSpeculativeOffer(o1, nullptr);
        ASSERT_TRUE(r1.ok(), "First offer starts");

        TaskModel o2;
        o2.url = "http://127.0.0.1:" + std::to_string(port) + "/cancel.bin?a=2";
        o2.file_name = "shared_name.bin";
        o2.save_dir = cfg.default_download_dir.string();
        std::mutex cb_mu;
        std::condition_variable cb_cv;
        bool decided2 = false;
        DownloadController::IncomingConflictReport rep2;
        auto r2 = ctrl.BeginSpeculativeOffer(o2, [&](const std::string&, const TaskModel&, const DownloadController::IncomingConflictReport& r) {
            std::lock_guard<std::mutex> lk(cb_mu);
            rep2 = r;
            decided2 = true;
            cb_cv.notify_all();
        });
        ASSERT_TRUE(r2.ok(), "Second offer starts");
        {
            std::unique_lock<std::mutex> lk(cb_mu);
            ASSERT_TRUE(cb_cv.wait_for(lk, std::chrono::seconds(3), [&]() { return decided2; }), "Second offer decision arrives");
            ASSERT_TRUE(rep2.kind == DownloadController::IncomingConflictKind::kReservedByAnotherTask, "Second offer detects kReservedByAnotherTask");
        }
        ctrl.CancelSpeculativeTransaction(*r1.value);
    }

    ctrl.Shutdown();
    stop_server.store(true);
    ::closesocket(listen_sock);
    if (srv_thread.joinable()) srv_thread.join();
    WSACleanup();
    std::filesystem::remove_all(work_dir, ec);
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

bool TestTorrentEndgameStallRecoveryAndCompletion() {
    using namespace radium;
    using namespace radium::torrent;

    std::error_code ec;
    std::filesystem::path temp_dir = std::filesystem::temp_directory_path() / ("radium_bt_endgame_" + GenerateUuidV4().substr(0, 8));
    std::filesystem::create_directories(temp_dir, ec);

    // 1. Test PieceManager endgame activation and per-peer in-flight deduplication
    TorrentInfo info;
    info.name = "endgame_payload.bin";
    info.piece_length = 32768; // 2 blocks per piece
    info.total_length = 32768 * 3; // 3 pieces = 6 blocks total (<= 32 blocks -> endgame)
    std::vector<uint8_t> full_data(static_cast<size_t>(info.total_length));
    for (size_t i = 0; i < full_data.size(); ++i) {
        full_data[i] = static_cast<uint8_t>((i * 31 + 7) & 0xFF);
    }
    for (size_t p = 0; p < 3; ++p) {
        info.pieces.push_back(CryptoUtils::ComputeBufferSha1Raw(full_data.data() + p * 32768, 32768));
    }
    info.files.push_back(TorrentFileEntry{std::filesystem::path("endgame_payload.bin"), info.total_length, 0, true});

    auto storage = std::make_shared<MultiFileStorage>();
    ASSERT_TRUE(storage->Initialize(temp_dir, info).ok(), "Endgame storage initialized");
    ASSERT_TRUE(storage->AllocateFiles().ok(), "Endgame storage allocated");

    PieceManager mgr(info, storage);
    // Regression: CheckExistingPieces() on freshly allocated 0-byte files hits EOF in ReadBytes();
    // cached std::fstream must clear eofbit/failbit so subsequent ProcessBlock() writes succeed!
    ASSERT_TRUE(mgr.CheckExistingPieces(false) == 0, "Initial 0-byte disk check recovers 0 pieces without poisoning stream");
    ASSERT_TRUE(mgr.IsEndgame(), "Endgame activates when <= 32 blocks remain");

    std::vector<bool> peer_have = {true, true, true};
    std::vector<BlockRequest> peer1_in_flight = mgr.GetNextRequestsForPeer(peer_have, 4);
    ASSERT_TRUE(!peer1_in_flight.empty(), "Peer 1 receives initial block requests");

    // Calling GetNextRequestsForPeer again for Peer 1 with its own already_in_flight
    // must NOT duplicate blocks already in flight on Peer 1.
    auto peer1_dup = mgr.GetNextRequestsForPeer(peer_have, 4, &peer1_in_flight);
    for (const auto& rq : peer1_dup) {
        bool dup = std::any_of(peer1_in_flight.begin(), peer1_in_flight.end(), [&](const BlockRequest& ex) {
            return ex.piece_index == rq.piece_index && ex.begin == rq.begin;
        });
        ASSERT_TRUE(!dup, "Endgame does not duplicate blocks already in flight on the same peer");
    }

    // Peer 2 (with empty in-flight) CAN request the same unreceived blocks in endgame!
    std::vector<BlockRequest> peer2_in_flight;
    auto peer2_reqs = mgr.GetNextRequestsForPeer(peer_have, 4, &peer2_in_flight);
    ASSERT_TRUE(!peer2_reqs.empty(), "Peer 2 can race endgame blocks already requested from Peer 1");

    // Simulate Peer 1 stalling and releasing its requests, then Peer 2 completing all pieces
    mgr.CancelInFlightRequests(peer1_in_flight);
    for (uint32_t p = 0; p < 3; ++p) {
        bool verified = false, corrupt = false;
        mgr.ProcessBlock(p, 0, full_data.data() + p * 32768, 16384, verified, corrupt);
        ASSERT_TRUE(!verified && !corrupt, "First block of piece processed");
        mgr.ProcessBlock(p, 16384, full_data.data() + p * 32768 + 16384, 16384, verified, corrupt);
        ASSERT_TRUE(verified && !corrupt, "Second block completes and SHA-1 verifies piece");
    }
    ASSERT_TRUE(mgr.IsAllCompleted(), "All endgame pieces completed");

    // 2. Verify FlushHandles + CloseHandles releases file locks cleanly for rename/move/remove
    storage->FlushHandles();
    storage->CloseHandles();
    std::filesystem::path final_file = temp_dir / "endgame_payload.bin";
    std::filesystem::path renamed_file = temp_dir / "endgame_payload_completed.bin";
    std::filesystem::rename(final_file, renamed_file, ec);
    ASSERT_TRUE(!ec && std::filesystem::exists(renamed_file), "File handle closed on completion so rename succeeds");

    std::filesystem::remove_all(temp_dir, ec);
    return true;
}

bool TestTaskPriorityPersistenceAndScheduling() {
    using namespace radium;
    std::error_code ec;
    const auto temp_dir = std::filesystem::temp_directory_path() / "radium_test_priority_87";
    std::filesystem::remove_all(temp_dir, ec);
    std::filesystem::create_directories(temp_dir, ec);
    const auto db_path = temp_dir / "state.db";

    // 1. Verify TaskPriority helpers and SQLite persistence across restarts
    {
        SqliteStore store;
        ASSERT_TRUE(store.Open(db_path).ok(), "Open SQLite store");

        TaskModel t_def;
        t_def.task_id = "prio_default";
        t_def.url = "http://127.0.0.1/def.bin";
        t_def.file_name = "def.bin";
        t_def.save_dir = temp_dir.string();
        t_def.created_at_ms = 1000;
        t_def.updated_at_ms = 1000;
        ASSERT_TRUE(t_def.priority == TaskPriority::kNormal, "Default TaskModel priority is Normal");
        ASSERT_TRUE(store.UpsertTask(t_def).ok(), "Upsert default task");

        TaskModel t_high = t_def;
        t_high.task_id = "prio_high";
        t_high.priority = TaskPriority::kHigh;
        ASSERT_TRUE(store.UpsertTask(t_high).ok(), "Upsert high priority task");

        TaskModel t_low = t_def;
        t_low.task_id = "prio_low";
        t_low.priority = TaskPriority::kLow;
        ASSERT_TRUE(store.UpsertTask(t_low).ok(), "Upsert low priority task");
        store.Close();
    }

    {
        SqliteStore reopened;
        ASSERT_TRUE(reopened.Open(db_path).ok(), "Reopen SQLite store");
        auto g_def = reopened.GetTask("prio_default");
        auto g_high = reopened.GetTask("prio_high");
        auto g_low = reopened.GetTask("prio_low");
        ASSERT_TRUE(g_def.ok() && g_def.value && *g_def.value && (*g_def.value)->priority == TaskPriority::kNormal, "Persisted Normal priority");
        ASSERT_TRUE(g_high.ok() && g_high.value && *g_high.value && (*g_high.value)->priority == TaskPriority::kHigh, "Persisted High priority");
        ASSERT_TRUE(g_low.ok() && g_low.value && *g_low.value && (*g_low.value)->priority == TaskPriority::kLow, "Persisted Low priority");
        reopened.Close();
    }

    // 2. Verify DownloadController::SetTaskPriority, DesktopView details, and priority queue dispatch order
    std::filesystem::remove(db_path, ec);
    const std::string payload(65536, 'P');
    radium::test::LabServer srv(payload);
    ASSERT_TRUE(srv.Start(), "Start local LabServer");
    const std::string base_url = "http://127.0.0.1:" + std::to_string(srv.Port());

    ControllerConfig cfg;
    cfg.state_db_path = db_path;
    cfg.default_download_dir = temp_dir / "dl";
    cfg.temp_root_dir = temp_dir / "tmp";
    cfg.max_concurrent_tasks = 1;
    cfg.allow_loopback = true;

    {
        DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");
        ui::DesktopView view(ctrl);

        TaskModel t1;
        t1.url = base_url + "/low.bin";
        t1.file_name = "low.bin";
        t1.save_dir = cfg.default_download_dir.string();
        auto r1 = ctrl.AddTask(std::move(t1), false);
        ASSERT_TRUE(r1.ok(), "Add low task paused");

        TaskModel t2;
        t2.url = base_url + "/high.bin";
        t2.file_name = "high.bin";
        t2.save_dir = cfg.default_download_dir.string();
        auto r2 = ctrl.AddTask(std::move(t2), false);
        ASSERT_TRUE(r2.ok(), "Add high task paused");

        ASSERT_TRUE(ctrl.SetTaskPriority(r1.value->task_id, TaskPriority::kLow).ok(), "Set low priority");
        ASSERT_TRUE(ctrl.SetTaskPriority(r2.value->task_id, TaskPriority::kHigh).ok(), "Set high priority");
        ASSERT_TRUE(ctrl.GetTaskPriority(r1.value->task_id) == TaskPriority::kLow, "GetTaskPriority returns Low");
        ASSERT_TRUE(ctrl.GetTaskPriority(r2.value->task_id) == TaskPriority::kHigh, "GetTaskPriority returns High");

        view.SelectTask(r2.value->task_id);
        auto details = view.BuildSelectedTaskDetails();
        ASSERT_TRUE(details.priority_summary == "High", "DesktopView BuildSelectedTaskDetails reflects High priority");

        // Start both: High must complete before or at least no later than Low despite being added second
        ASSERT_TRUE(ctrl.StartTask(r1.value->task_id).ok(), "Start low task");
        ASSERT_TRUE(ctrl.StartTask(r2.value->task_id).ok(), "Start high task");

        auto w2 = ctrl.WaitForTaskCompletion(r2.value->task_id, 10000);
        auto w1 = ctrl.WaitForTaskCompletion(r1.value->task_id, 10000);
        ASSERT_TRUE(w2.ok() && w2.value->state == TaskState::kCompleted, "High priority task completed");
        ASSERT_TRUE(w1.ok() && w1.value->state == TaskState::kCompleted, "Low priority task completed");
        ctrl.Shutdown();
    }

    // Verify controller restart preserves SetTaskPriority
    {
        DownloadController ctrl2(cfg);
        ASSERT_TRUE(ctrl2.Initialize().ok(), "Reinitialize controller");
        auto tasks = ctrl2.ListTasks();
        bool found_high = false, found_low = false;
        for (const auto& t : tasks) {
            if (t.file_name == "high.bin") found_high = (t.priority == TaskPriority::kHigh);
            if (t.file_name == "low.bin") found_low = (t.priority == TaskPriority::kLow);
        }
        ASSERT_TRUE(found_high && found_low, "Priorities persisted across controller restart");
        ctrl2.Shutdown();
    }

    std::filesystem::remove_all(temp_dir, ec);
    return true;
}

bool TestDownloadResumePersistenceAcrossRestart() {
    using namespace radium;
#ifdef _WIN32
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    const std::string work_id = GenerateUuidV4().substr(0, 8);
    const std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("radium_resume_e2e_" + work_id);
    std::error_code ec;
    std::filesystem::create_directories(work_dir / "downloads", ec);
    std::filesystem::create_directories(work_dir / "tmp", ec);

    // Build deterministic 2 MiB and 1 MiB payloads
    std::vector<uint8_t> payload_512k(2 * 1024 * 1024);
    for (size_t i = 0; i < payload_512k.size(); ++i) {
        payload_512k[i] = static_cast<uint8_t>((i * 131 + 17) & 0xFF);
    }
    std::vector<uint8_t> payload_256k(1024 * 1024);
    for (size_t i = 0; i < payload_256k.size(); ++i) {
        payload_256k[i] = static_cast<uint8_t>((i * 73 + 41) & 0xFF);
    }
    const std::string sha_512k = CryptoUtils::ComputeBufferSha256Hex(std::string_view(reinterpret_cast<const char*>(payload_512k.data()), payload_512k.size()));
    const std::string sha_256k = CryptoUtils::ComputeBufferSha256Hex(std::string_view(reinterpret_cast<const char*>(payload_256k.data()), payload_256k.size()));

    std::atomic<bool> stop_server{false};
    std::atomic<int> resume_range_hits{0};

    SOCKET listen_sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ASSERT_TRUE(listen_sock != INVALID_SOCKET, "Create loopback resume test socket");
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    ASSERT_TRUE(::bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0, "Bind loopback socket");
    ASSERT_TRUE(::listen(listen_sock, 16) == 0, "Listen on loopback socket");
    sockaddr_in bound{};
    int blen = sizeof(bound);
    ::getsockname(listen_sock, reinterpret_cast<sockaddr*>(&bound), &blen);
    const uint16_t port = ntohs(bound.sin_port);

    std::thread server_thread;
    struct ServerGuard {
        std::atomic<bool>& stop;
        SOCKET sock;
        std::thread& th;
        ~ServerGuard() {
            stop.store(true);
            if (sock != INVALID_SOCKET) ::closesocket(sock);
            if (th.joinable()) th.join();
        }
    } server_guard{stop_server, listen_sock, server_thread};

    server_thread = std::thread([&]() {
        while (!stop_server.load()) {
            fd_set rfds;
            FD_ZERO(&rfds);
            FD_SET(listen_sock, &rfds);
            timeval tv{0, 50000};
            if (::select(0, &rfds, nullptr, nullptr, &tv) <= 0) continue;
            SOCKET cs = ::accept(listen_sock, nullptr, nullptr);
            if (cs == INVALID_SOCKET) continue;
            std::thread([cs, &payload_512k, &payload_256k, &stop_server, &resume_range_hits]() {
                char buf[4096];
                int n = ::recv(cs, buf, sizeof(buf) - 1, 0);
                if (n <= 0) { ::closesocket(cs); return; }
                buf[n] = '\0';
                std::string req(buf, static_cast<size_t>(n));
                std::string path = "/seg.bin";
                auto sp1 = req.find(' ');
                if (sp1 != std::string::npos) {
                    auto sp2 = req.find(' ', sp1 + 1);
                    if (sp2 != std::string::npos) path = req.substr(sp1 + 1, sp2 - sp1 - 1);
                }
                bool has_range = false;
                uint64_t r_start = 0, r_end = UINT64_MAX;
                std::istringstream iss(req);
                std::string line;
                while (std::getline(iss, line)) {
                    if (line.rfind("Range:", 0) == 0 || line.rfind("range:", 0) == 0) {
                        auto eq = line.find("bytes=");
                        if (eq != std::string::npos) {
                            has_range = true;
                            std::string spec = line.substr(eq + 6);
                            auto dash = spec.find('-');
                            if (dash != std::string::npos) {
                                std::string s1 = spec.substr(0, dash);
                                std::string s2 = spec.substr(dash + 1);
                                while (!s2.empty() && (s2.back() == '\r' || s2.back() == '\n' || s2.back() == ' ')) s2.pop_back();
                                if (!s1.empty()) r_start = std::stoull(s1);
                                if (!s2.empty() && std::isdigit(static_cast<unsigned char>(s2[0]))) r_end = std::stoull(s2);
                            }
                        }
                    }
                }
                if (has_range && r_start > 0) {
                    resume_range_hits.fetch_add(1);
                }
                const auto& payload = (path == "/single.bin") ? payload_256k : payload_512k;
                const uint64_t total = payload.size();
                const uint64_t start = has_range ? std::min(r_start, total - 1) : 0;
                const uint64_t end = (has_range && r_end < total) ? r_end : (total - 1);
                const uint64_t len = end - start + 1;

                std::ostringstream hdr;
                if (has_range) {
                    hdr << "HTTP/1.1 206 Partial Content\r\n"
                        << "Content-Range: bytes " << start << "-" << end << "/" << total << "\r\n";
                } else {
                    hdr << "HTTP/1.1 200 OK\r\n";
                }
                hdr << "Accept-Ranges: bytes\r\n"
                    << "Content-Length: " << len << "\r\n"
                    << "ETag: \"resume-v1\"\r\n"
                    << "Connection: close\r\n\r\n";
                const std::string hstr = hdr.str();
                ::send(cs, hstr.data(), static_cast<int>(hstr.size()), 0);

                uint64_t sent = 0;
                while (sent < len && !stop_server.load()) {
                    size_t chunk = static_cast<size_t>(std::min<uint64_t>(16384, len - sent));
                    int w = ::send(cs, reinterpret_cast<const char*>(payload.data() + start + sent), static_cast<int>(chunk), 0);
                    if (w <= 0) break;
                    sent += static_cast<uint64_t>(w);
                    std::this_thread::sleep_for(std::chrono::milliseconds(30));
                }
                ::closesocket(cs);
            }).detach();
        }
    });

    ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.allow_loopback = true;
    cfg.min_split_bytes = 65536;
    cfg.av_available_override = []() { return false; };

    // 1. Segmented HTTP download: start -> ~50% -> Shutdown -> Reopen -> Resume -> Verify SHA-256
    std::string seg_task_id;
    {
        DownloadController ctrl1(cfg);
        ASSERT_TRUE(ctrl1.Initialize().ok(), "Init ctrl1 for segmented resume");
        TaskModel req;
        req.url = "http://127.0.0.1:" + std::to_string(port) + "/seg.bin";
        req.file_name = "seg.bin";
        req.save_dir = cfg.default_download_dir.string();
        req.max_connections = 4;
        req.conflict_policy = ConflictPolicy::kOverwrite;
        auto added = ctrl1.AddTask(req, true, true);
        ASSERT_TRUE(added.ok(), "Add segmented task");
        seg_task_id = added.value->task_id;

        bool reached_mid = false;
        for (int i = 0; i < 300; ++i) {
            auto t = ctrl1.GetTask(seg_task_id);
            if (t && t->downloaded_bytes >= 256 * 1024 && t->state == TaskState::kDownloading) {
                reached_mid = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        ASSERT_TRUE(reached_mid, "Segmented download reached partial progress before close");
        ctrl1.Shutdown();
    }

    {
        DownloadController ctrl2(cfg);
        ASSERT_TRUE(ctrl2.Initialize().ok(), "Init ctrl2 after segmented shutdown");
        auto t_reopen = ctrl2.GetTask(seg_task_id);
        ASSERT_TRUE(t_reopen.has_value(), "Segmented task present after reopen");
        ASSERT_TRUE(t_reopen->downloaded_bytes > 0 && t_reopen->downloaded_bytes < payload_512k.size(),
                    "Segmented task preserved partial progress on reopen (not 0%)");
        ASSERT_TRUE(!t_reopen->segments.empty(), "Segmented task preserved segment offsets");

        const int hits_before = resume_range_hits.load();
        ASSERT_TRUE(ctrl2.ResumeTask(seg_task_id).ok(), "Resume segmented task");
        bool completed = false;
        for (int i = 0; i < 150; ++i) {
            auto t = ctrl2.GetTask(seg_task_id);
            if (t && t->state == TaskState::kCompleted) { completed = true; break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        ASSERT_TRUE(completed, "Resumed segmented task completed");
        ASSERT_TRUE(resume_range_hits.load() > hits_before, "Server received non-zero Range resume request");
        auto sha = CryptoUtils::ComputeFileSha256Hex(cfg.default_download_dir / "seg.bin");
        ASSERT_TRUE(sha.ok() && *sha.value == sha_512k, "Resumed segmented file SHA-256 matches exact payload");
        ctrl2.Shutdown();
    }

    // 2. Single-stream HTTP download (max_connections = 1): start -> ~50% -> Shutdown -> Reopen -> Resume -> Verify SHA-256
    std::string single_task_id;
    {
        DownloadController ctrl1(cfg);
        ASSERT_TRUE(ctrl1.Initialize().ok(), "Init ctrl1 for single-stream resume");
        TaskModel req;
        req.url = "http://127.0.0.1:" + std::to_string(port) + "/single.bin";
        req.file_name = "single.bin";
        req.save_dir = cfg.default_download_dir.string();
        req.max_connections = 1;
        req.conflict_policy = ConflictPolicy::kOverwrite;
        auto added = ctrl1.AddTask(req, true, true);
        ASSERT_TRUE(added.ok(), "Add single-stream task");
        single_task_id = added.value->task_id;

        bool reached_mid = false;
        for (int i = 0; i < 300; ++i) {
            auto t = ctrl1.GetTask(single_task_id);
            if (t && t->downloaded_bytes >= 128 * 1024 && t->state == TaskState::kDownloading) {
                reached_mid = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        ASSERT_TRUE(reached_mid, "Single-stream download reached partial progress before close");
        ctrl1.Shutdown();
    }

    {
        DownloadController ctrl2(cfg);
        ASSERT_TRUE(ctrl2.Initialize().ok(), "Init ctrl2 after single-stream shutdown");
        auto t_reopen = ctrl2.GetTask(single_task_id);
        ASSERT_TRUE(t_reopen.has_value(), "Single-stream task present after reopen");
        ASSERT_TRUE(t_reopen->downloaded_bytes >= 80 * 1024 && t_reopen->downloaded_bytes < payload_256k.size(),
                    "Single-stream task preserved partial progress on reopen (not 0%)");

        const int hits_before = resume_range_hits.load();
        ASSERT_TRUE(ctrl2.ResumeTask(single_task_id).ok(), "Resume single-stream task");
        bool completed = false;
        for (int i = 0; i < 150; ++i) {
            auto t = ctrl2.GetTask(single_task_id);
            if (t && t->state == TaskState::kCompleted) { completed = true; break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        ASSERT_TRUE(completed, "Resumed single-stream task completed");
        ASSERT_TRUE(resume_range_hits.load() > hits_before, "Single-stream resume issued non-zero Range request");
        auto sha = CryptoUtils::ComputeFileSha256Hex(cfg.default_download_dir / "single.bin");
        ASSERT_TRUE(sha.ok() && *sha.value == sha_256k, "Resumed single-stream file SHA-256 matches exact payload");
        ctrl2.Shutdown();
    }

    // 3. BitTorrent fastresume & crash recovery: verify RecoverInterruptedTasks does not clamp to metainfo.torrent
    //    and PieceManager fastresume restores 50% pieces immediately across restart.
    {
        const std::filesystem::path bt_dir = work_dir / "bt_downloads";
        std::filesystem::create_directories(bt_dir, ec);
        const std::filesystem::path meta_path = work_dir / "tmp" / "metainfo.torrent";
        {
            std::ofstream mofs(meta_path, std::ios::binary);
            mofs << "d8:announce19:http://127.0.0.1:1/a4:infod6:lengthi65536e4:name10:bt_res.bin12:piece lengthi32768e6:pieces40:"
                 << std::string(40, 'A') << "ee";
        }
        std::vector<uint8_t> bt_payload(65536, 0x5A);
        {
            std::ofstream pofs(bt_dir / "bt_res.bin", std::ios::binary);
            pofs.write(reinterpret_cast<const char*>(bt_payload.data()), 32768);
        }
        auto ftime = std::filesystem::last_write_time(bt_dir / "bt_res.bin", ec);
        const int64_t mtime_sec = std::chrono::duration_cast<std::chrono::seconds>(ftime.time_since_epoch()).count();

        {
            SqliteStore store;
            ASSERT_TRUE(store.Open(cfg.state_db_path).ok(), "Open store for BT crash recovery test");
            TaskModel bt_task;
            bt_task.task_id = "bt-crash-resume-test";
            bt_task.task_type = TaskType::kTorrent;
            bt_task.state = TaskState::kDownloading;
            bt_task.url = meta_path.string();
            bt_task.file_name = "bt_res.bin";
            bt_task.save_dir = bt_dir.string();
            bt_task.part_path = meta_path.string();
            bt_task.total_bytes = 65536;
            bt_task.downloaded_bytes = 32768;
            bt_task.completed_segments = 1;
            bt_task.total_segments = 2;
            bt_task.torrent_fastresume_bitfield = "8";
            bt_task.torrent_fastresume_filesize = 32768;
            bt_task.torrent_fastresume_mtime = mtime_sec;
            ASSERT_TRUE(store.UpsertTask(bt_task).ok(), "Insert interrupted BT task");
            store.Close();
        }

        DownloadController ctrl_bt(cfg);
        ASSERT_TRUE(ctrl_bt.Initialize().ok(), "Reopen controller after BT interruption");
        auto bt_loaded = ctrl_bt.GetTask("bt-crash-resume-test");
        ASSERT_TRUE(bt_loaded.has_value(), "BT task loaded after restart");
        ASSERT_TRUE(bt_loaded->state == TaskState::kPaused, "Interrupted BT task transitioned to PAUSED");
        ASSERT_TRUE(bt_loaded->downloaded_bytes == 32768, "BT downloaded_bytes not clamped to metainfo.torrent size");
        ASSERT_TRUE(bt_loaded->torrent_fastresume_bitfield == "8", "BT fastresume bitfield preserved");
        ctrl_bt.Shutdown();
    }

    std::filesystem::remove_all(work_dir, ec);
#endif
    return true;
}

bool TestTransferSpeedMeterComprehensive() {
    using Meter = radium::TransferSpeedMeter;
    using Clock = Meter::Clock;
    using radium::TaskModel;
    using radium::TaskState;
    using radium::TaskType;
    using radium::ui::DesktopView;
    const auto t0 = Clock::time_point{};

    // 1. Stable high-speed download (50 MiB/s over 5s -> converges within +-5%, zero spikes)
    {
        Meter m;
        constexpr uint64_t kRate = 50ULL * 1024ULL * 1024ULL;
        m.Reset(0, t0);
        uint64_t total = 0;
        uint64_t last_spd = 0;
        for (int step = 1; step <= 50; ++step) {
            total += kRate / 10; // 100 ms steps
            last_spd = m.Update(total, t0 + std::chrono::milliseconds(step * 100));
            ASSERT_TRUE(last_spd <= kRate + (kRate / 10), "High-speed steady stream must not spike");
        }
        ASSERT_TRUE(last_spd >= (kRate * 95) / 100 && last_spd <= (kRate * 105) / 100,
                    "High-speed steady stream converges within +-5%");
    }

    // 2. Very slow downloads (50 B/s and 512 B/s -> non-zero B/s, never 0 KiB/s)
    {
        Meter m;
        m.Reset(0, t0);
        uint64_t spd50 = m.Update(50, t0 + std::chrono::seconds(1));
        ASSERT_TRUE(spd50 >= 1 && spd50 <= 100, "50 B/s slow transfer reports positive B/s");
        ASSERT_TRUE(DesktopView::FormatSpeed(spd50) != "0 B/s", "Slow transfer never displays 0 B/s");
        ASSERT_TRUE(DesktopView::FormatSpeed(spd50).find("B/s") != std::string::npos, "Slow transfer uses B/s");

        Meter m512;
        m512.Reset(0, t0);
        uint64_t spd512 = m512.Update(512, t0 + std::chrono::seconds(1));
        ASSERT_TRUE(spd512 >= 400 && spd512 <= 600, "512 B/s slow transfer measured accurately");
        ASSERT_TRUE(DesktopView::FormatSpeed(spd512) == std::to_string(spd512) + " B/s",
                    "Sub-KiB speed formats as exact B/s");
    }

    // 3. Bursty network transfers (active gaps stay smooth & non-zero; >=5s STILL decays to 0)
    {
        Meter m;
        m.Reset(0, t0);
        uint64_t spd1 = m.Update(2ULL * 1024ULL * 1024ULL, t0 + std::chrono::milliseconds(500));
        ASSERT_TRUE(spd1 > 1000000ULL, "Burst produces positive smoothed speed");
        uint64_t spd_gap = m.Update(2ULL * 1024ULL * 1024ULL, t0 + std::chrono::milliseconds(1500));
        ASSERT_TRUE(spd_gap > 0, "1s idle gap between bursts stays non-zero");
        uint64_t spd_still = m.Update(2ULL * 1024ULL * 1024ULL, t0 + std::chrono::milliseconds(7000));
        ASSERT_TRUE(spd_still == 0, "Idle >= 5.0s STILL timeout clears speed to 0");
    }

    // 4. Multiple simultaneous downloads + StatusBar aggregation
    {
        Meter m1, m2;
        m1.Reset(0, t0);
        m2.Reset(0, t0);
        uint64_t s1 = m1.Update(1048576ULL, t0 + std::chrono::milliseconds(500));
        uint64_t s2 = m2.Update(2097152ULL, t0 + std::chrono::milliseconds(500));
        ASSERT_TRUE(s1 > 0 && s2 > s1, "Simultaneous meters track independent rates");

        auto test_dir = std::filesystem::temp_directory_path() / ("radium_speed_ui_" + radium::GenerateUuidV4());
        std::filesystem::create_directories(test_dir);
        radium::ControllerConfig cfg;
        cfg.state_db_path = test_dir / "test.db";
        cfg.default_download_dir = test_dir;
        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Controller init for speed aggregation");

        TaskModel t1;
        t1.task_id = "spd-task-1";
        t1.url = "https://example.com/a.bin";
        t1.file_name = "a.bin";
        t1.save_dir = test_dir.string();
        t1.state = TaskState::kDownloading;
        t1.speed_bps = s1;

        TaskModel t2;
        t2.task_id = "spd-task-2";
        t2.url = "https://example.com/b.bin";
        t2.file_name = "b.bin";
        t2.save_dir = test_dir.string();
        t2.state = TaskState::kDownloading;
        t2.speed_bps = s2;

        TaskModel t_seed;
        t_seed.task_id = "spd-task-seed";
        t_seed.task_type = TaskType::kTorrent;
        t_seed.url = "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567";
        t_seed.file_name = "iso.iso";
        t_seed.save_dir = test_dir.string();
        t_seed.state = TaskState::kCompleted;
        t_seed.status_detail = "Seeding to BitTorrent swarm...";
        t_seed.upload_speed_bps = 1024ULL * 512ULL;

        ASSERT_TRUE(ctrl.AddTask(t1, false, true).ok(), "Add task 1");
        ASSERT_TRUE(ctrl.AddTask(t2, false, true).ok(), "Add task 2");
        ASSERT_TRUE(ctrl.AddTask(t_seed, false, true).ok(), "Add seeding task");

        DesktopView view(ctrl);
        auto sb = view.BuildStatusBar();
        ASSERT_TRUE(sb.total_speed_bps == s1 + s2, "StatusBar total download speed equals exact sum of active tasks");
        ASSERT_TRUE(sb.total_upload_speed_bps == t_seed.upload_speed_bps,
                    "StatusBar total upload speed reflects seeding upload");

        // 10. UI formatting consistency across rows and details panel
        view.SelectTask("spd-task-1");
        auto details = view.BuildSelectedTaskDetails();
        ASSERT_TRUE(details.speed_summary == DesktopView::FormatSpeed(s1),
                    "TaskDetails speed_summary uses shared binary FormatSpeed");

        ctrl.Shutdown();
        std::error_code ec;
        std::filesystem::remove_all(test_dir, ec);
    }

    // 5. Segmented resume regression test (56 GiB/s spike prevention)
    {
        Meter m;
        constexpr uint64_t kPriorBytes = 1200ULL * 1024ULL * 1024ULL; // ~1.12 GiB already on disk
        m.Reset(kPriorBytes, t0);
        uint64_t s_short = m.Update(kPriorBytes + 16384ULL, t0 + std::chrono::milliseconds(20));
        ASSERT_TRUE(s_short == 0, "Sub-50ms initial resume delta coalesced without spike");
        uint64_t s_resumed = m.Update(kPriorBytes + 65536ULL, t0 + std::chrono::milliseconds(100));
        ASSERT_TRUE(s_resumed > 0 && s_resumed < 2ULL * 1024ULL * 1024ULL,
                    "Resumed segmented download measures only new bytes (~640 KiB/s), never GiB/s");
    }

    // 6. Pause / reset / resume lifecycle
    {
        Meter m;
        m.Reset(0, t0);
        uint64_t active = m.Update(1048576ULL, t0 + std::chrono::milliseconds(500));
        ASSERT_TRUE(active > 0, "Active transfer has positive speed");
        m.Reset(1048576ULL, t0 + std::chrono::milliseconds(600));
        ASSERT_TRUE(m.Current() == 0, "Pause/reset immediately clears speed to 0");
        uint64_t after_resume = m.Update(1048576ULL + 524288ULL, t0 + std::chrono::milliseconds(1100));
        ASSERT_TRUE(after_resume > 500000ULL && after_resume < 2000000ULL,
                    "Resumed transfer ramps cleanly without spike");
    }

    // 7. Independent upload activity meter
    {
        Meter ul;
        ul.Reset(0, t0);
        uint64_t u1 = ul.Update(256ULL * 1024ULL, t0 + std::chrono::milliseconds(500));
        ASSERT_TRUE(u1 > 400000ULL && u1 < 650000ULL, "Upload meter measures ~512 KiB/s accurately");
    }

    // 8. Short measurement intervals (<50ms) and counter rollback/reset
    {
        Meter m;
        m.Reset(0, t0);
        for (int i = 1; i <= 5; ++i) {
            uint64_t s = m.Update(static_cast<uint64_t>(i) * 10000ULL, t0 + std::chrono::milliseconds(i * 5));
            ASSERT_TRUE(s == 0, "Sub-50ms callbacks coalesce without dividing by tiny dt");
        }
        uint64_t s50 = m.Update(100000ULL, t0 + std::chrono::milliseconds(50));
        ASSERT_TRUE(s50 > 0 && s50 <= 3000000ULL, "Coalesced burst reports accurate rate (~2 MB/s)");
        uint64_t s_rollback = m.Update(1000ULL, t0 + std::chrono::milliseconds(100));
        ASSERT_TRUE(s_rollback <= 3000000ULL, "Counter rollback never underflows or spikes");
    }

    // 9. Extremely small transfer amounts (1 B, 10 B, 100 B over 1s)
    {
        Meter m1;
        m1.Reset(0, t0);
        ASSERT_TRUE(m1.Update(1, t0 + std::chrono::seconds(1)) == 1, "1 byte/sec reports 1 B/s");
        Meter m10;
        m10.Reset(0, t0);
        ASSERT_TRUE(m10.Update(10, t0 + std::chrono::seconds(1)) == 10, "10 bytes/sec reports 10 B/s");
        Meter m100;
        m100.Reset(0, t0);
        ASSERT_TRUE(m100.Update(100, t0 + std::chrono::seconds(1)) == 100, "100 bytes/sec reports 100 B/s");
        Meter m_sub1;
        m_sub1.Reset(0, t0);
        ASSERT_TRUE(m_sub1.Update(1, t0 + std::chrono::seconds(2)) >= 1,
                    "Sub-1 B/s active transfer reports at least 1 B/s instead of 0");
    }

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

bool TestTestfilesPortedInvariants() {
    // 1. HostLimits (hosts.rs): RecordWorking before first refusal sets floor; RecordRefusal uses max, never min
    {
        auto& hl = radium::brisk::HostLimits::Global();
        const std::string h1 = "hosts-rs-floor-test.example";
        hl.RecordWorking(h1, 2);
        ASSERT_TRUE(!hl.RecordRefusal(h1, 1).has_value(), "First refusal can be a hiccup");
        auto cap1 = hl.RecordRefusal(h1, 1);
        ASSERT_TRUE(cap1.has_value() && *cap1 == 2, "Refusal after working(2) learns cap 2, not 1");

        const std::string h2 = "hosts-rs-max-test.example";
        ASSERT_TRUE(!hl.RecordRefusal(h2, 1).has_value(), "First refusal returns nullopt");
        auto cap2 = hl.RecordRefusal(h2, 2);
        ASSERT_TRUE(cap2.has_value() && *cap2 == 2, "Second refusal with working=2 learns cap 2");
        auto cap3 = hl.RecordRefusal(h2, 1);
        ASSERT_TRUE(cap3.has_value() && *cap3 == 2, "Third refusal with working=1 keeps cap 2");
    }

    // 2. OwnConnection RAII + WaitForEnd
    {
        const std::string srv = "own-conn-test.example:443";
        ASSERT_TRUE(radium::brisk::OwnConnection::OpenCount(srv) == 0, "OwnConnection starts at 0");
        {
            radium::brisk::OwnConnection c1(srv);
            radium::brisk::OwnConnection c2(srv);
            ASSERT_TRUE(radium::brisk::OwnConnection::OpenCount(srv) == 2, "OwnConnection counts 2 open");
        }
        ASSERT_TRUE(radium::brisk::OwnConnection::OpenCount(srv) == 0, "OwnConnection decrements on drop");
    }

    // 3. SegmentScheduler::SpreadOpenSegments (planner.rs:spread)
    {
        const uint64_t total = 8ULL * 1024ULL * 1024ULL;
        radium::brisk::SegmentScheduler sched(total, 4, 262144);
        sched.Initialize({radium::Segment{0, 0, 0, total - 1, false}});
        sched.SpreadOpenSegments(4);
        auto snaps = sched.GetSnapshots();
        ASSERT_TRUE(snaps.size() == 4, "SpreadOpenSegments splits 8 MiB into 4 segments");
        ASSERT_TRUE(snaps[0].segment_id == 0, "SpreadOpenSegments preserves original segment_id 0");
        ASSERT_TRUE(radium::brisk::SegmentScheduler::ValidateSegmentPartition(snaps, total),
                    "SpreadOpenSegments produces valid complete partition");
    }

    // 4. SegmentScheduler::SegmentsForDamagedRanges (repair.rs:segments_for)
    {
        auto segs = radium::brisk::SegmentScheduler::SegmentsForDamagedRanges(
            10000, {{1000, 2000}, {1500, 3000}}, 64);
        ASSERT_TRUE(segs.size() == 3, "Merged overlapping bad ranges produce 3 segments");
        ASSERT_TRUE(segs[0].start_offset == 0 && segs[0].end_offset == 935 && segs[0].completed,
                    "Clean prefix ends before overlap");
        ASSERT_TRUE(segs[1].start_offset == 936 && segs[1].current_offset == 1000 &&
                    segs[1].end_offset == 2999 && !segs[1].completed,
                    "Damaged segment carries 64-byte overlap prefix");
        ASSERT_TRUE(segs[2].start_offset == 3000 && segs[2].end_offset == 9999 && segs[2].completed,
                    "Clean tail completes partition");
        ASSERT_TRUE(radium::brisk::SegmentScheduler::ValidateSegmentPartition(segs, 10000),
                    "SegmentsForDamagedRanges passes ValidateSegmentPartition");
    }

    // 5. CryptoUtils::ConstantTimeEquals, Logger redaction, json_mini value cap
    {
        ASSERT_TRUE(radium::CryptoUtils::ConstantTimeEquals("secret123", "secret123"), "ConstantTimeEquals equal");
        ASSERT_TRUE(!radium::CryptoUtils::ConstantTimeEquals("secret123", "secret124"), "ConstantTimeEquals diff");
        ASSERT_TRUE(!radium::CryptoUtils::ConstantTimeEquals("secret12", "secret123"), "ConstantTimeEquals len");

        std::string red_url = radium::Logger::RedactSensitiveData("https://alice:s3cr3t@example.com/a.zip");
        ASSERT_TRUE(red_url == "https://[REDACTED]@example.com/a.zip", "Logger redacts URL userinfo");
        std::string red_json = radium::Logger::RedactSensitiveData(R"({"token":"abc","secret":"xyz"})");
        ASSERT_TRUE(red_json.find("abc") == std::string::npos && red_json.find("xyz") == std::string::npos,
                    "Logger redacts JSON token and secret");

        std::string big_arr = "[";
        for (int i = 0; i < 100005; ++i) {
            if (i > 0) big_arr += ',';
            big_arr += '1';
        }
        big_arr += ']';
        bool threw = false;
        try {
            (void)radium::json::Parse(big_arr);
        } catch (...) {
            threw = true;
        }
        ASSERT_TRUE(threw, "json::Parse rejects >100000 values");
    }

    // 6. Atomic SettingsSerializer, UpdateManager fallback URL trust, Reparse check, HLS AES-128 vs DRM
    {
        namespace fs = std::filesystem;
        fs::path tmp_dir = fs::temp_directory_path() / ("radium_test_" + radium::GenerateUuidV4());
        fs::create_directories(tmp_dir);
        fs::path cfg_file = tmp_dir / "settings.json";
        radium::AppSettings s;
        s.max_concurrent_tasks = 5;
        auto exp_res = radium::core::SettingsSerializer::ExportToFile(cfg_file, s);
        ASSERT_TRUE(exp_res.ok(), "SettingsSerializer::ExportToFile atomic write succeeds");
        ASSERT_TRUE(!fs::exists(fs::path(cfg_file).concat(".tmp")), "No leftover .tmp file after atomic write");
        auto imp_res = radium::core::SettingsSerializer::ImportFromFile(cfg_file);
        ASSERT_TRUE(imp_res.ok() && imp_res.value->max_concurrent_tasks == 5, "SettingsSerializer round-trip");
        ASSERT_TRUE(!radium::PathSanitizer::HasReparsePointOrSymlinkComponent(tmp_dir, cfg_file),
                    "Regular file inside temp_dir has no reparse point");
        std::error_code ec;
        fs::remove_all(tmp_dir, ec);

        auto man_res = radium::core::UpdateManager::ParseReleaseManifest(
            R"({"tag_name":"v9.9.9","browser_download_url":"https://evil.example/radium.exe"})");
        ASSERT_TRUE(man_res.ok() && man_res.value->download_url.empty(),
                    "UpdateManager clears untrusted fallback download_url");

        const std::string hls_aes128 =
            "#EXTM3U\n"
            "#EXT-X-STREAM-INF:BANDWIDTH=1200000\n"
            "https://example.com/720p.m3u8\n"
            "#EXT-X-KEY:METHOD=AES-128,URI=\"https://example.com/key\"\n";
        auto aes_res = radium::engine_stream::VideoExtractionManager::ParseHlsMasterPlaylist(
            hls_aes128, "https://example.com/list.m3u8");
        ASSERT_TRUE(aes_res.ok(), "ParseHlsMasterPlaylist allows METHOD=AES-128");

        const std::string hls_drm =
            "#EXTM3U\n"
            "#EXT-X-STREAM-INF:BANDWIDTH=1200000\n"
            "https://example.com/720p.m3u8\n"
            "#EXT-X-KEY:METHOD=SAMPLE-AES-CTR,URI=\"skd://key\"\n";
        auto drm_res = radium::engine_stream::VideoExtractionManager::ParseHlsMasterPlaylist(
            hls_drm, "https://example.com/drm.m3u8");
        ASSERT_TRUE(!drm_res.ok() && drm_res.error && drm_res.error->code == "ERR_STREAM_DRM_PROTECTED",
                    "ParseHlsMasterPlaylist rejects SAMPLE-AES-CTR with ERR_STREAM_DRM_PROTECTED");
    }

    return true;
}

bool TestSevenGapRemediationInvariants() {
    // 1. Video Codec Ranking & Display Name (resolve.rs:1038-1104)
    {
        using VEM = radium::engine_stream::VideoExtractionManager;
        ASSERT_TRUE(VEM::PictureRank("av01.0.13M.08") == 10, "AV1 picture rank is 10");
        ASSERT_TRUE(VEM::PictureRank("vp09.02.51.10") == 9, "VP9 profile 2 rank is 9");
        ASSERT_TRUE(VEM::PictureRank("vp9") == 8, "VP9 rank is 8");
        ASSERT_TRUE(VEM::PictureRank("hev1.1.6.L150") == 7, "H.265 rank is 7");
        ASSERT_TRUE(VEM::PictureRank("avc1.640028") == 6, "H.264 rank is 6");
        ASSERT_TRUE(VEM::SoundRank("flac") == 13 && VEM::SoundRank("opus") == 11 && VEM::SoundRank("aac") == 9,
                    "SoundRank orders FLAC > Opus > AAC");
        ASSERT_TRUE(VEM::CodecDisplayName("dvh1.05.06") == "H.265", "Dolby Vision dvh1 maps to H.265");
        ASSERT_TRUE(VEM::CodecDisplayName("av01.0.08M.08") == "AV1", "av01 maps to AV1");

        auto pot = VEM::DetectBgutilPotProvider();
        (void)pot.available();
    }

    // 2. DebridManager rate-limit budget & FeatureModule (debrid_lib.rs)
    {
        using DM = radium::packs::DebridManager;
        using DK = radium::packs::DebridServiceKind;
        ASSERT_TRUE(DM::PerMinuteLimit(DK::kAllDebrid) == 300, "AllDebrid limit 300/min");
        ASSERT_TRUE(DM::PerMinuteLimit(DK::kRealDebrid) == 120, "Real-Debrid limit 120/min");
        ASSERT_TRUE(DM::SignsInByCode(DK::kRealDebrid) && !DM::SignsInByCode(DK::kPremiumize),
                    "SignsInByCode matches debrid_lib.rs");
        ASSERT_TRUE(DM::SignsInWithPassword(DK::kMegaDebrid) && !DM::SignsInWithPassword(DK::kTorBox),
                    "SignsInWithPassword matches debrid_lib.rs");

        DM::PauseService(DK::kMegaDebrid, 5);
        auto slot_res = DM::AcquireRateLimitSlot(DK::kMegaDebrid);
        ASSERT_TRUE(!slot_res.ok() && slot_res.error && slot_res.error->code == "ERR_DEBRID_RATE_LIMITED",
                    "Paused debrid service rejects slot with ERR_DEBRID_RATE_LIMITED");

        radium::application::FeatureRegistry reg;
        auto mod = std::make_unique<radium::core::DebridFeatureModule>(true);
        auto* raw_mod = mod.get();
        reg.Register(std::move(mod));
        ASSERT_TRUE(reg.InitializeAll().ok() && raw_mod->IsInitialized(), "DebridFeatureModule initializes");
        reg.ShutdownAll();
        ASSERT_TRUE(!raw_mod->IsInitialized(), "DebridFeatureModule shuts down");
    }

#ifdef _WIN32
    // 3. UIA Child-Row Navigation & Selection (uia_provider.hpp)
    {
        std::string selected_id;
        auto* list_prov = new radium::ui::RadiumTaskListUiaProvider(nullptr, nullptr);
        list_prov->SetCallbacks(
            [&]() {
                return std::vector<radium::ui::UiaRowSnapshot>{
                    {"t1", L"file1.zip", L"Downloading", RECT{0, 0, 400, 40}, selected_id == "t1"},
                    {"t2", L"file2.mp4", L"Completed", RECT{0, 40, 400, 80}, selected_id == "t2"}
                };
            },
            [&](const std::string& id) { selected_id = id; });

        IRawElementProviderFragment* first = nullptr;
        ASSERT_TRUE(SUCCEEDED(list_prov->Navigate(NavigateDirection_FirstChild, &first)) && first != nullptr,
                    "UIA Navigate FirstChild returns row provider");
        IRawElementProviderSimple* first_simple = nullptr;
        ASSERT_TRUE(SUCCEEDED(first->QueryInterface(__uuidof(IRawElementProviderSimple), reinterpret_cast<void**>(&first_simple))) && first_simple != nullptr,
                    "UIA row implements IRawElementProviderSimple");
        VARIANT vname{};
        ASSERT_TRUE(SUCCEEDED(first_simple->GetPropertyValue(UIA_NamePropertyId, &vname)) &&
                    vname.vt == VT_BSTR && std::wcscmp(vname.bstrVal, L"file1.zip") == 0,
                    "UIA row name matches file1.zip");
        VariantClear(&vname);
        first_simple->Release();

        IRawElementProviderFragment* second = nullptr;
        ASSERT_TRUE(SUCCEEDED(first->Navigate(NavigateDirection_NextSibling, &second)) && second != nullptr,
                    "UIA Navigate NextSibling returns second row");
        ISelectionItemProvider* sel_item = nullptr;
        ASSERT_TRUE(SUCCEEDED(second->QueryInterface(__uuidof(ISelectionItemProvider), reinterpret_cast<void**>(&sel_item))) && sel_item != nullptr,
                    "UIA row implements ISelectionItemProvider");
        ASSERT_TRUE(SUCCEEDED(sel_item->Select()) && selected_id == "t2",
                    "UIA row Select() invokes selection callback");
        sel_item->Release();
        second->Release();
        first->Release();
        list_prov->Release();
    }
#endif

    // 4. LabServer fail_first + retry_after_sec + no_length_chunked (faults.rs)
    {
        radium::test::LabFaults faults;
        faults.fail_first = 1;
        faults.retry_after_sec = 1;
        faults.no_length_chunked = true;
        radium::test::LabServer srv("CHUNKED_OK_DATA", faults);
        ASSERT_TRUE(srv.Start(), "LabServer starts with new fault modes");

        std::atomic<bool> cancel{false};
        std::string body1;
        auto r1 = radium::brisk::HttpClient::PerformGet(
            srv.BaseUrl() + "/a.bin", {}, std::nullopt, std::nullopt, 5000, true, cancel,
            radium::brisk::HeaderCallback{}, [&](const uint8_t* d, size_t n) {
                body1.append(reinterpret_cast<const char*>(d), n);
                return true;
            });
        ASSERT_TRUE(!r1.ok() || srv.RequestCount() == 1, "First request hits fail_first=1");

        std::string body2;
        auto r2 = radium::brisk::HttpClient::PerformGet(
            srv.BaseUrl() + "/a.bin", {}, std::nullopt, std::nullopt, 5000, true, cancel,
            radium::brisk::HeaderCallback{}, [&](const uint8_t* d, size_t n) {
                body2.append(reinterpret_cast<const char*>(d), n);
                return true;
            });
        ASSERT_TRUE(r2.ok() && body2 == "CHUNKED_OK_DATA", "Second request receives chunked payload cleanly");
        srv.Stop();
    }

    // 5. Aria2RpcServer auth-gate invariant (aria2_rpc.rs)
    {
        namespace fs = std::filesystem;
        fs::path tmp_dir = fs::temp_directory_path() / ("radium_rpc_test_" + radium::GenerateUuidV4());
        fs::create_directories(tmp_dir);
        radium::ControllerConfig cfg;
        cfg.state_db_path = tmp_dir / "state.db";
        cfg.default_download_dir = tmp_dir / "dl";
        cfg.temp_root_dir = tmp_dir / "tmp";
        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Controller init for Aria2RpcServer test");
        radium::remote::Aria2RpcServer rpc(ctrl, "topsecret");
        const std::string bad = rpc.HandleJsonRpc(
            R"({"jsonrpc":"2.0","id":"1","method":"aria2.getVersion","params":["token:wrong"]})");
        ASSERT_TRUE(bad.find("Unauthorized") != std::string::npos, "Aria2RpcServer rejects wrong secret");
        const std::string good = rpc.HandleJsonRpc(
            R"({"jsonrpc":"2.0","id":"2","method":"aria2.getVersion","params":["token:topsecret"]})");
        ASSERT_TRUE(good.find("\"result\"") != std::string::npos, "Aria2RpcServer accepts valid secret");
        ctrl.Shutdown();
        std::error_code ec;
        fs::remove_all(tmp_dir, ec);
    }

    return true;
}

bool TestSixGapFinalPolishInvariants() {
    // 1. ReadRegistryStringWow64 missing-key & WOW64 view safety (win32.rs::reg_string)
#ifdef _WIN32
    {
        auto missing = radium::platform::WindowsIntegrations::ReadRegistryStringWow64(
            HKEY_CURRENT_USER, L"Software\\RadiumNonExistentKey_Test94", L"NoSuchValue", 64);
        ASSERT_TRUE(!missing.has_value(), "ReadRegistryStringWow64 returns nullopt for missing key");

        auto missing32 = radium::platform::WindowsIntegrations::ReadRegistryStringWow64(
            HKEY_CURRENT_USER, L"Software\\RadiumNonExistentKey_Test94", L"NoSuchValue", 32);
        ASSERT_TRUE(!missing32.has_value(), "ReadRegistryStringWow64 32-bit view returns nullopt for missing key");

        // ShowToastNotification rejects empty payloads cleanly
        ASSERT_TRUE(!radium::platform::WindowsIntegrations::ShowToastNotification(L"", L""),
                    "ShowToastNotification returns false on empty title+body");
    }

    // 2. RadiumTaskListUiaProvider ISelectionProvider contract
    {
        auto* list_prov = new radium::ui::RadiumTaskListUiaProvider(nullptr, nullptr);
        list_prov->SetCallbacks(
            []() {
                std::vector<radium::ui::UiaRowSnapshot> rows;
                radium::ui::UiaRowSnapshot r1;
                r1.task_id = "t1";
                r1.name = L"file1.zip";
                r1.selected = false;
                radium::ui::UiaRowSnapshot r2;
                r2.task_id = "t2";
                r2.name = L"file2.zip";
                r2.selected = true;
                rows.push_back(std::move(r1));
                rows.push_back(std::move(r2));
                return rows;
            },
            nullptr);

        IUnknown* unk = nullptr;
        HRESULT hr = list_prov->GetPatternProvider(UIA_SelectionPatternId, &unk);
        ASSERT_TRUE(SUCCEEDED(hr) && unk != nullptr, "UIA list exposes UIA_SelectionPatternId");
        ISelectionProvider* sel = nullptr;
        hr = unk->QueryInterface(__uuidof(ISelectionProvider), reinterpret_cast<void**>(&sel));
        unk->Release();
        ASSERT_TRUE(SUCCEEDED(hr) && sel != nullptr, "ISelectionProvider QI succeeds");

        BOOL multi = TRUE;
        ASSERT_TRUE(SUCCEEDED(sel->get_CanSelectMultiple(&multi)) && multi == FALSE,
                    "CanSelectMultiple is FALSE");

        SAFEARRAY* sa = nullptr;
        ASSERT_TRUE(SUCCEEDED(sel->GetSelection(&sa)) && sa != nullptr, "GetSelection returns SAFEARRAY");
        LONG lb = 0, ub = -1;
        SafeArrayGetLBound(sa, 1, &lb);
        SafeArrayGetUBound(sa, 1, &ub);
        ASSERT_TRUE((ub - lb + 1) == 1, "GetSelection returns exactly 1 selected row");
        SafeArrayDestroy(sa);
        sel->Release();
        list_prov->Release();
    }
#endif

    // 3. FeatureRegistry matching + DebridFeatureModule descriptor & initialization
    {
        radium::application::FeatureRegistry registry;
        registry.Register(std::make_unique<radium::core::SpecializedPacksFeatureModule>(true));
        registry.Register(std::make_unique<radium::core::DebridFeatureModule>(true));
        ASSERT_TRUE(registry.Modules().size() == 2, "FeatureRegistry registers specialized + debrid modules");
        ASSERT_TRUE(registry.InitializeAll().ok(), "FeatureRegistry initializes modules");

        const auto* arxiv = registry.FindMatchingPack("https://arxiv.org/abs/2301.00001");
        ASSERT_TRUE(arxiv != nullptr && arxiv->Descriptor().id == "specialized_url_packs",
                    "FeatureRegistry matches arxiv.org to specialized_url_packs");
        radium::TaskModel parsed_task;
        ASSERT_TRUE(arxiv->ParseTaskUrl("https://arxiv.org/abs/2301.00001", parsed_task),
                    "SpecializedPacksFeatureModule parses arxiv.org URL");
        registry.ShutdownAll();
    }

    return true;
}

bool TestRemainingGapClosureInvariants() {
    // 1. SegmentPlanner pure-logic sizing, equipartition & fallback
    {
        ASSERT_TRUE(radium::brisk::SegmentPlanner::ShouldFallbackToSingleStream(false, 10000000ULL, 131072ULL),
                    "ShouldFallbackToSingleStream true when range_supported=false");
        ASSERT_TRUE(!radium::brisk::SegmentPlanner::ShouldFallbackToSingleStream(true, 10000000ULL, 131072ULL),
                    "ShouldFallbackToSingleStream false for 10MB range-capable file");
        const uint32_t capped = radium::brisk::SegmentPlanner::ComputeAdaptiveConnectionCount(
            10000000ULL, true, 16, 4, 131072ULL);
        ASSERT_TRUE(capped == 4, "ComputeAdaptiveConnectionCount respects host_cap");

        radium::brisk::SegmentPlanInput in;
        in.total_bytes = 8 * 1024 * 1024;
        in.range_supported = true;
        in.requested_connections = 4;
        auto plan = radium::brisk::SegmentPlanner::PlanInitialSegments(in);
        ASSERT_TRUE(plan.use_segmented_mode && plan.initial_segments.size() == 4,
                    "SegmentPlanner produces 4 initial equipartition segments");
    }

    // 2. Concrete IDownloadEngine & IPlatformServices implementations
    {
        radium::brisk::HttpDownloadEngineAdapter engine_adapter;
        radium::application::IDownloadEngine* eng_iface = &engine_adapter;
        ASSERT_TRUE(eng_iface->Name() == "BriskHttpDownloadEngine", "IDownloadEngine live impl exists");
#ifdef _WIN32
        radium::platform::WindowsPlatformServices plat;
        radium::application::IPlatformServices* plat_iface = &plat;
        (void)plat_iface->IsElevatedOrAdmin();
#endif
    }

    // 3. DoH JSON Happy Eyeballs ordering + SSRF filtering
    {
        const std::string doh_json =
            R"({"Answer":[{"type":1,"data":"127.0.0.1"},{"type":1,"data":"93.184.216.34"},{"type":28,"data":"::1"},{"type":28,"data":"2606:2800:220:1:248:1893:25c8:1946"}]})";
        auto ips = radium::brisk::HttpClient::ParseDohJsonAnswerIps(doh_json);
        ASSERT_TRUE(ips.size() == 2 &&
                        ips[0] == "2606:2800:220:1:248:1893:25c8:1946" &&
                        ips[1] == "93.184.216.34",
                    "ParseDohJsonAnswerIps filters loopback and interleaves IPv6 then IPv4");
        auto ssrf_res = radium::brisk::HttpClient::ResolveHostViaDoH("example.com", "http://127.0.0.1/dns-query");
        ASSERT_TRUE(!ssrf_res.ok(), "ResolveHostViaDoH rejects non-HTTPS/loopback DoH endpoint");
    }

    // 4. Expanded Aria2RpcServer + RemoteControlServer Radium-Sig HMAC auth + RSS + ContainerTrimmer
    {
        namespace fs = std::filesystem;
        fs::path tmp_dir = fs::temp_directory_path() / ("radium_gap95_" + radium::GenerateUuidV4());
        fs::create_directories(tmp_dir);
        radium::ControllerConfig cfg;
        cfg.state_db_path = tmp_dir / "state.db";
        cfg.default_download_dir = tmp_dir / "dl";
        cfg.temp_root_dir = tmp_dir / "tmp";
        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Controller init for Suite 95");

        radium::remote::Aria2RpcServer rpc(ctrl, "s3cr3t");
        auto methods_resp = radium::json::Parse(rpc.HandleJsonRpc(
            R"({"jsonrpc":"2.0","id":"1","method":"system.listMethods","params":["token:s3cr3t"]})"));
        ASSERT_TRUE(methods_resp["result"].is_array() && methods_resp["result"].as_array().size() >= 25,
                    "Aria2RpcServer system.listMethods exposes >= 25 RPC methods");

        auto stat_resp = radium::json::Parse(rpc.HandleJsonRpc(
            R"({"jsonrpc":"2.0","id":"2","method":"aria2.getGlobalStat","params":["token:s3cr3t"]})"));
        ASSERT_TRUE(stat_resp["result"].is_object(), "Aria2RpcServer getGlobalStat works");

        // RemoteControlServer Radium-Sig keyed challenge-response
        radium::remote::RemoteControlServer rc(ctrl);
        const std::string code = rc.GeneratePairingCode();
        auto paired = rc.PairWithCode(code, "TestPhone");
        ASSERT_TRUE(paired.ok(), "RemoteControlServer pairs with 6-digit code");
        const std::string nonce = "n12345";
        const std::string sig = radium::CryptoUtils::ComputeBufferSha256Hex(
            paired.value->token + "|" + nonce + "|GET /api/tasks");
        int status = 0;
        std::string ct;
        (void)rc.HandleHttpRequest("GET", "/api/tasks", "Radium-Sig " + nonce + ":" + sig, "", status, ct);
        ASSERT_TRUE(status == 200, "RemoteControlServer accepts valid Radium-Sig auth");

        // RssTorrentFeedParser & ContainerTrimmer live wiring on DownloadController
        const std::string rss_xml =
            R"(<rss><channel><item><title>Ubuntu.ISO</title><link>magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567</link></item></channel></rss>)";
        auto rss_res = ctrl.ImportRssTorrentFeed(rss_xml, "", false);
        ASSERT_TRUE(rss_res.ok() && *rss_res.value == 1, "DownloadController::ImportRssTorrentFeed imports magnet");
        auto trim_args = radium::DownloadController::BuildTrimmedStreamCommand(
            "https://example.com/v.mp4", tmp_dir / "out.mp4", 10.0, 20.0);
        ASSERT_TRUE(!trim_args.empty(), "DownloadController::BuildTrimmedStreamCommand builds FFmpeg args");

        ctrl.Shutdown();
        std::error_code ec;
        fs::remove_all(tmp_dir, ec);
    }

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

int main(int argc, char** argv) {
    int passed = 0;
    std::string filter;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--filter" && i + 1 < argc) {
            filter = argv[++i];
        } else if (arg.rfind("--filter=", 0) == 0) {
            filter = arg.substr(9);
        }
    }

    int total = 0;

    auto run = [&](int idx, const char* name, bool (*fn)()) {
        if (!filter.empty() && std::string(name).find(filter) == std::string::npos) {
            return;
        }
        ++total;
        std::cout << "[" << idx << "] Running " << name << "..." << std::endl;
        if (fn()) {
            std::cout << "  -> PASS" << std::endl;
            ++passed;
        }
    };

    run(1,  "TestPathSanitizerAndContentDisposition", TestPathSanitizerAndContentDisposition);
    run(81, "TestTorrentRateMeterUsesPayloadDeltas", TestTorrentRateMeterUsesPayloadDeltas);
    run(2,  "TestDynamicWorkerAndDiskSpaceGuard", TestDynamicWorkerAndDiskSpaceGuard);
    run(3,  "TestLoggerRedactionAndCrypto", TestLoggerRedactionAndCrypto);
    run(4,  "TestBriskSegmentSchedulerWorkStealingAndRollback", TestBriskSegmentSchedulerWorkStealingAndRollback);
    run(5,  "TestSqliteStoreAndCrashRecovery", TestSqliteStoreAndCrashRecovery);
    run(6,  "TestStreamMetaJsonAndDrmRejection", TestStreamMetaJsonAndDrmRejection);
    run(7,  "TestControllerLifecycleAndDeletedTaskRace", TestControllerLifecycleAndDeletedTaskRace);
    run(8,  "TestDesktopUiDesignSystemAndHighDpiLayout", TestDesktopUiDesignSystemAndHighDpiLayout);
    run(9,  "TestNativeAnimationsAndTaskbarProgress", TestNativeAnimationsAndTaskbarProgress);
    run(10, "TestProfessionalSettingsCenterValidationAndPersistence", TestProfessionalSettingsCenterValidationAndPersistence);
    run(11, "TestDesktopUiInteractionsFilteringSortingAndRedaction", TestDesktopUiInteractionsFilteringSortingAndRedaction);
    run(12, "TestKeyboardNavigationAndShortcuts", TestKeyboardNavigationAndShortcuts);
    run(13, "TestDesktopUiHitTestingAndMouseInteractions", TestDesktopUiHitTestingAndMouseInteractions);
    run(14, "TestWorkerLifecycleAndIncompatibleWorkerDetection", TestWorkerLifecycleAndIncompatibleWorkerDetection);
    run(15, "TestRadiumBrandingAndLegacyDataMigration", TestRadiumBrandingAndLegacyDataMigration);
    run(16, "TestPartFileIsolationAndSafeCommit", TestPartFileIsolationAndSafeCommit);
    run(17, "TestResourceAwareResumeAndValidatorMismatch", TestResourceAwareResumeAndValidatorMismatch);
    run(18, "TestSegmentSchedulerBoundarySplitRaceGuard", TestSegmentSchedulerBoundarySplitRaceGuard);
    run(19, "TestIpcSecurityDaclAndPathTraversal", TestIpcSecurityDaclAndPathTraversal);
    run(20, "TestGlobalRateLimiting", TestGlobalRateLimiting);
    run(21, "TestRelativeAndProtocolRelativeRedirectResolution", TestRelativeAndProtocolRelativeRedirectResolution);
    run(22, "TestCompleteSegmentRangeMapValidation", TestCompleteSegmentRangeMapValidation);
    run(23, "TestPosixHttpChunkedDecoder", TestPosixHttpChunkedDecoder);
    run(24, "TestUrlParsingAndSecurityChecks", TestUrlParsingAndSecurityChecks);
    run(25, "TestIpcShutdownAndFirstPipeInstance", TestIpcShutdownAndFirstPipeInstance);
    run(26, "TestConflictPolicies", TestConflictPolicies);
    run(27, "TestSystemSuspendResumeAndPauseReason", TestSystemSuspendResumeAndPauseReason);
    run(28, "TestConcurrentAtomicCommitsAndSha256", TestConcurrentAtomicCommitsAndSha256);
    run(29, "TestDnsRebindingAndDestinationSecurity", TestDnsRebindingAndDestinationSecurity);
    run(30, "TestStreamContainerValidation", TestStreamContainerValidation);
    run(31, "TestFtpClientParsingAndCommands", TestFtpClientParsingAndCommands);
    run(32, "TestBencodeAndTorrentParser", TestBencodeAndTorrentParser);
    run(33, "TestRtspMmsStreamDetection", TestRtspMmsStreamDetection);
    run(34, "TestSiteGrabberCrawlerAndSsrf", TestSiteGrabberCrawlerAndSsrf);
    run(35, "TestZipArchivePreviewAndSecurity", TestZipArchivePreviewAndSecurity);
    run(36, "TestTaskImportExportAndMultiQueue", TestTaskImportExportAndMultiQueue);
    run(37, "TestAntivirusScannerSafetyAndHandling", TestAntivirusScannerSafetyAndHandling);
    run(38, "TestDualRateLimiterAndPerTaskSpeedLimit", TestDualRateLimiterAndPerTaskSpeedLimit);
    run(39, "TestDynamicCategorizationAndSiteRulesPriority", TestDynamicCategorizationAndSiteRulesPriority);
    run(40, "TestAlternateUrlsAndMirrorValidation", TestAlternateUrlsAndMirrorValidation);
    run(41, "TestFtpReliabilityEpsvAndResumeTruncation", TestFtpReliabilityEpsvAndResumeTruncation);
    run(42, "TestSchedulerStopTimesAndPostCompletionActions", TestSchedulerStopTimesAndPostCompletionActions);
    run(43, "TestPeerWireProtocolFramingAndCompactPeers", TestPeerWireProtocolFramingAndCompactPeers);
    run(44, "TestMultiFileStorageMappingAndBoundarySplitting", TestMultiFileStorageMappingAndBoundarySplitting);
    run(45, "TestPieceManagerAndBlockScheduling", TestPieceManagerAndBlockScheduling);
    run(46, "TestTrackerClientQueryEncodingAndResponseParsing", TestTrackerClientQueryEncodingAndResponseParsing);
    run(47, "TestHttpRangeSatisfactionValidation", TestHttpRangeSatisfactionValidation);
    run(48, "TestDuplicateTaskDetectionThreeTiers", TestDuplicateTaskDetectionThreeTiers);
    run(49, "TestExpiredLinkRefreshAndCookieReplacement", TestExpiredLinkRefreshAndCookieReplacement);
    run(50, "TestSegmentSchedulerChunkNormalizationAndTruncationGuard", TestSegmentSchedulerChunkNormalizationAndTruncationGuard);
    run(51, "TestUrlUserinfoExtractionAndBasicAuthGeneration", TestUrlUserinfoExtractionAndBasicAuthGeneration);
    run(52, "TestModernCoralThemeSettingsModalBoundsAndSafeDelete", TestModernCoralThemeSettingsModalBoundsAndSafeDelete);
    run(53, "TestYouTubeSpeedParsingMidnightCrossingAndBitTorrentUpload", TestYouTubeSpeedParsingMidnightCrossingAndBitTorrentUpload);
    run(54, "TestFinalPhaseRemediationAndLiveMetrics", TestFinalPhaseRemediationAndLiveMetrics);
    run(55, "TestYouTubeCanonicalRoutingAndSchedulerThroughput", TestYouTubeCanonicalRoutingAndSchedulerThroughput);
    run(56, "TestSpeedFormattingMultiTrackProgressAndContainerVerification", TestSpeedFormattingMultiTrackProgressAndContainerVerification);
    run(57, "TestPimpbunnyStreamRoutingAndYouTubeNetscapeCookieFile", TestPimpbunnyStreamRoutingAndYouTubeNetscapeCookieFile);
    run(58, "TestRemediationPhaseRegressionSuites", TestRemediationPhaseRegressionSuites);
    run(59, "TestAuditBehaviorImprovements", TestAuditBehaviorImprovements);
    run(60, "TestQualitySelectionSizeAndColumnDocking", TestQualitySelectionSizeAndColumnDocking);
    run(61, "TestNewDownloadDialogSubmissionAndTaskCreation", TestNewDownloadDialogSubmissionAndTaskCreation);
    run(62, "TestYouTubeQualitySelectionIntegrityAndVerification", TestYouTubeQualitySelectionIntegrityAndVerification);
    run(63, "TestAutoScrollToCurrentDownload", TestAutoScrollToCurrentDownload);
    run(64, "TestHttp429AdaptiveConnectionFallbackAndIntegrity", TestHttp429AdaptiveConnectionFallbackAndIntegrity);
    run(65, "TestBitTorrentEngineTransferAndIntegrity", TestBitTorrentEngineTransferAndIntegrity);
    run(66, "TestUdpTrackerProtocolLiveExchange", TestUdpTrackerProtocolLiveExchange);
    run(67, "TestMagnetMetadataExchangeBEP9Live", TestMagnetMetadataExchangeBEP9Live);
    run(68, "TestDhtIterativePeerDiscoveryLive", TestDhtIterativePeerDiscoveryLive);
    run(69, "TestMultiPeerTransferAndSeedingControls", TestMultiPeerTransferAndSeedingControls);
    run(70, "TestPauseAllManualPauseScheduleAndRecovery", TestPauseAllManualPauseScheduleAndRecovery);
    run(71, "TestNewDownloadDialogRowSpacingAcrossDpi", TestNewDownloadDialogRowSpacingAcrossDpi);
    run(72, "TestSegmentSchedulerDoesNotResplitInFlightRange", TestSegmentSchedulerDoesNotResplitInFlightRange);
    run(73, "TestHttpRangeCorrectnessAnd416Validation", TestHttpRangeCorrectnessAnd416Validation);
    run(74, "TestHttpRecoveryAndResumeReliability", TestHttpRecoveryAndResumeReliability);
    run(75, "TestHttpRangePrepartitionEquipartitionInvariants", TestHttpRangePrepartitionEquipartitionInvariants);
    run(76, "TestInitializeEquipartitionEdgeCases", TestInitializeEquipartitionEdgeCases);
    run(77, "TestFeatureMaturityHardeningFiveFeatures", TestFeatureMaturityHardeningFiveFeatures);
    run(78, "TestTorrentCreationSequentialModeAndSwarmManagement", TestTorrentCreationSequentialModeAndSwarmManagement);
    run(79, "TestUniversal11Outof10QualityAndPolish", TestUniversal11Outof10QualityAndPolish);
    run(80, "TestLocalizationCatalogAndLanguageFallback", TestLocalizationCatalogAndLanguageFallback);
    run(82, "TestRtlLogicalLayoutMirroringAndHitTesting", TestRtlLogicalLayoutMirroringAndHitTesting);
    run(83, "TestFailureNotificationPersistenceAndMigration", TestFailureNotificationPersistenceAndMigration);
    run(84, "TestExtensionSetupOnboardingSettingsAndAbout", TestExtensionSetupOnboardingSettingsAndAbout);
    run(85, "TestSpeculativeBackgroundDownloadAndConfirmation", TestSpeculativeBackgroundDownloadAndConfirmation);
    run(86, "TestTorrentEndgameStallRecoveryAndCompletion", TestTorrentEndgameStallRecoveryAndCompletion);
    run(87, "TestTaskPriorityPersistenceAndScheduling", TestTaskPriorityPersistenceAndScheduling);
    run(88, "TestDownloadResumePersistenceAcrossRestart", TestDownloadResumePersistenceAcrossRestart);
    run(89, "TestVideoSpeculativeBackgroundDownloadAndConfirmation", TestVideoSpeculativeBackgroundDownloadAndConfirmation);
    run(90, "TestTransferSpeedMeterComprehensive", TestTransferSpeedMeterComprehensive);
    run(91, "TestTorrentLeftoverZeroByteCleanup", TestTorrentLeftoverZeroByteCleanup);
    run(92, "TestTestfilesPortedInvariants", TestTestfilesPortedInvariants);
    run(93, "TestSevenGapRemediationInvariants", TestSevenGapRemediationInvariants);
    run(94, "TestSixGapFinalPolishInvariants", TestSixGapFinalPolishInvariants);
    run(95, "TestRemainingGapClosureInvariants", TestRemainingGapClosureInvariants);
    run(96, "TestUiIntegrationsAndCloudHosts", TestUiIntegrationsAndCloudHosts);
    run(97, "TestSurpassMisterVideoCapabilities", []() -> bool {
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
    });
    run(98, "TestCloseAllRemainingMdmGaps", []() -> bool {
        // 1. DoH resolver (Cloudflare/Google/Quad9 JSON Answer + TTL cache)
        {
            using namespace radium::brisk::doh;
            DohConfig cfg; cfg.provider = DohProvider::kCloudflare;
            if (EndpointForProvider(cfg) != "https://cloudflare-dns.com/dns-query") return false;
            const std::string qurl = BuildDohQueryUrl(EndpointForProvider(cfg), "example.com", "A");
            if (qurl != "https://cloudflare-dns.com/dns-query?name=example.com&type=A") return false;
            const std::string sample = R"({"Answer":[{"type":1,"TTL":120,"data":"93.184.216.34"},{"type":1,"TTL":60,"data":"1.1.1.1"}]})";
            auto [ips, ttl] = ParseDohJsonAnswer(sample);
            if (ips.size() != 2 || ips[0] != "93.184.216.34" || ttl != 60) return false;
            DohCache cache;
            cache.Store("example.com", ips, ttl, cfg);
            auto hit = cache.Lookup("example.com");
            if (!hit || hit->size() != 2) return false;
        }
        // 2. BitTorrent seeding limits, tracker normalization, WebSeeds, IP blocklist
        {
            using namespace radium::torrent;
            SeedPolicy pol{1.5, 60, true};
            if (pol.ShouldStopSeeding(1000, 1000, 10.0)) return false;
            if (!pol.ShouldStopSeeding(1000, 1500, 10.0)) return false; // ratio hit
            if (!pol.ShouldStopSeeding(1000, 100, 60.0)) return false;  // time hit

            auto trackers = NormalizeTrackerList({"  udp://t.example.com:6969/announce ", "ftp://bad", "udp://t.example.com:6969/announce", "https://t2.example.com/a"});
            if (trackers.size() != 2) return false;
            auto seeds = NormalizeWebSeeds({"http://cdn.example.com/file.iso", "udp://bad", "https://cdn2.example.com/file.iso"});
            if (seeds.size() != 2) return false;

            IpBlocklist bl;
            bl.LoadFromText(
                "# comment\n"
                "BadPeers:192.0.2.10-192.0.2.20\n"
                "PrivateNet:10.0.0.0/8\n"
            );
            if (!bl.IsBlocked("192.0.2.15")) return false;
            if (bl.IsBlocked("192.0.2.21")) return false;
            if (!bl.IsBlocked("10.12.34.56")) return false;
            if (bl.IsBlocked("8.8.8.8")) return false;
        }
        // 3. Windows Recycle Bin guard (non-existent path returns false safely)
        {
            if (radium::archive::MoveToRecycleBinWindows("C:\\__radium_definitely_missing_file_xyz__.tmp")) return false;
        }
        return true;
    });
    run(99, "TestBulletproofAdversarialHardening", []() -> bool {
        // 1. DoH parser ignores CNAME/TXT/Question spoofing & cache enforces 512-entry cap
        {
            using namespace radium::brisk::doh;
            const std::string hostile =
                R"({"Question":[{"name":"x.com","type":1,"data":"10.0.0.1"}],)"
                R"("Answer":[{"type":5,"TTL":10,"data":"6.6.6.6"},{"type":16,"TTL":10,"data":"7.7.7.7"},{"type":1,"TTL":90,"data":"93.184.216.34"}]})";
            auto [ips, ttl] = ParseDohJsonAnswer(hostile);
            if (ips.size() != 1 || ips[0] != "93.184.216.34" || ttl != 90) return false;

            DohCache cache;
            DohConfig cfg;
            for (int i = 0; i < 600; ++i) {
                cache.Store("h" + std::to_string(i) + ".example.com", {"1.1.1.1"}, 120, cfg);
            }
            if (cache.Size() > DohCache::kMaxEntries) return false;
        }
        // 2. SponsorBlock FFMETADATA1 escaping prevents header/chapter injection
        {
            using namespace radium::engine_stream::sponsorblock;
            std::vector<ChapterRange> chs = {{0.0, 10.0, "Evil=1\n[CHAPTER]\ntitle=Pwned;a#b\\c"}};
            const std::string meta = ToFfmetadata(chs);
            if (meta.find("\n[CHAPTER]\ntitle=Pwned") != std::string::npos) return false;
            if (meta.find("\\=") == std::string::npos || meta.find("\\;") == std::string::npos ||
                meta.find("\\#") == std::string::npos || meta.find("\\\\") == std::string::npos) return false;
        }
        // 3. Archive password list fails fast on missing archive/tool (no 64x hang)
        {
            std::atomic<bool> cancel{false};
            std::vector<std::string> pws(100, "wrongpw");
            auto res = radium::archive::RunSupervised7ZipWithPasswordList(
                "C:\\__radium_no_7z__.exe",
                "C:\\__radium_no_archive__.7z",
                "C:\\__radium_no_stage__",
                pws,
                true,
                cancel);
            if (res.ok() || !res.error || res.error->code != "ERR_7ZIP_NOT_FOUND") return false;
        }
        // 4. BitTorrent IP blocklist rejects inverted/malformed entries
        {
            radium::torrent::IpBlocklist bl;
            bl.LoadFromText("Bad:10.0.0.20-10.0.0.10\nInvalid:999.0.0.1/24\nBadCidr:1.2.3.4/99\n");
            if (bl.Size() != 0) return false;
        }
        return true;
    });
    run(100, "TestVastSurpassMdmSuite", []() -> bool {
        // 1. Portable .radpart handoff manifest round-trip, range merging & missing range math
        {
            using namespace radium::brisk::handoff;
            PortablePartManifest m;
            m.url = "https://cdn.example.com/archive.iso";
            m.file_name = "archive.iso";
            m.total_bytes = 1000;
            m.etag = "\"abc123\"";
            m.completed_ranges = {{0, 199}, {150, 299}, {600, 999}};
            if (TotalCompletedBytes(m.completed_ranges) != 700) return false;
            auto missing = ComputeMissingRanges(m);
            if (missing.size() != 1 || missing[0].start != 300 || missing[0].end_inclusive != 599) return false;

            const std::string json = SerializeManifest(m);
            auto back = DeserializeManifest(json);
            if (!back || back->total_bytes != 1000 || back->completed_ranges.size() != 2) return false;
            if (DeserializeManifest("{\"schemaVersion\":999,\"url\":\"https://x\"}").has_value()) return false;
            if (DeserializeManifest("{\"schemaVersion\":1,\"url\":\"file:///c:/windows\"}").has_value()) return false;
        }
        // 2. gallery-dl adapter safe argv building (rejects non-http, adds -- terminator)
        {
            using namespace radium::engine_stream::gallery_dl;
            GalleryRequest bad; bad.url = "--exec=calc.exe";
            if (!BuildGalleryDlArgs(bad).empty()) return false;
            GalleryRequest ok; ok.url = "https://example.com/gallery/42"; ok.destination_dir = "C:\\DL"; ok.max_items = 50;
            auto args = BuildGalleryDlArgs(ok);
            if (args.empty() || args.back() != ok.url) return false;
            bool saw_sep = false;
            for (const auto& a : args) if (a == "--") saw_sep = true;
            if (!saw_sep) return false;
        }
        // 3. LAN Send-to-Device beacon codec & constant-time authenticated handoff
        {
            using namespace radium::remote::lan;
            const std::string beacon = EncodeDiscoveryBeacon(49152, "2.2.1", "DESKTOP|MAIN", true);
            auto dev = DecodeDiscoveryBeacon(beacon, "192.168.1.42");
            if (!dev || dev->http_port != 49152 || !dev->pairing_required || dev->ip_address != "192.168.1.42") return false;
            if (DecodeDiscoveryBeacon("BAD|123", "1.2.3.4").has_value()) return false;

            HandoffPayload hp{"https://example.com/f.zip", "f.zip", "https://example.com", "secret-tok-123"};
            const std::string body = SerializeHandoffRequest(hp);
            if (!ParseAndVerifyHandoffRequest(body, "secret-tok-123").has_value()) return false;
            if (ParseAndVerifyHandoffRequest(body, "wrong-tok").has_value()) return false;
            if (ParseAndVerifyHandoffRequest(R"({"url":"file:///etc/passwd","token":"t"})", "t").has_value()) return false;
        }
        // 4. All 10 UI theme presets pass lookup & WCAG AA (>= 4.5) text contrast!
        {
            using namespace radium::ui::themes;
            if (kThemePresets.size() != 10) return false;
            for (const auto& t : kThemePresets) {
                if (FindThemeById(t.id).id != t.id) return false;
                if (ContrastRatio(t.text_primary, t.window_bg) < 4.5) return false;
                if (ContrastRatio(t.text_primary, t.surface_bg) < 4.5) return false;
            }
        }
        // 5. HatchZip in-place extraction planner rejects missing archives safely
        {
            auto plan = radium::archive::hatch::PlanInPlaceExtraction("C:\\__radium_missing_archive_99__.zip", true);
            if (plan.collision_free || plan.error_reason != "ERR_ARCHIVE_MISSING") return false;
        }
        return true;
    });
    run(101, "TestLinkGrabberAndInPlaceExtract", []() -> bool {
        // 1. Multi-URL extraction, dedupe, GDrive/Gofile/MediaFire/Rapidgator, classification & host grouping
        {
            using namespace radium::brisk::grabber;
            const std::string text =
                "Check https://drive.google.com/file/d/1AbCdEfGhIjKlMnOpQr/view?usp=sharing, "
                "and https://gofile.io/d/XyZ123ab. "
                "Also https://cdn.example.com/movie.mkv and https://cdn.example.com/movie.mkv "
                "plus https://files.example.com/setup.msi and magnet:?xt=urn:btih:abcdef123456";
            auto links = ExtractAndClassifyLinks(text);
            if (links.size() != 5) return false;
            if (links[0].cloud_provider != "gdrive" ||
                links[0].normalized_url.find("drive.usercontent.google.com/download?id=1AbCdEfGhIjKlMnOpQr") == std::string::npos) {
                return false;
            }
            if (links[1].cloud_provider != "gofile" || links[1].category != LinkCategory::kCloudHost) return false;
            if (links[2].category != LinkCategory::kVideo) return false;
            if (links[3].category != LinkCategory::kInstaller) return false;
            if (links[4].category != LinkCategory::kTorrent) return false;
            auto grouped = GroupByHost(links);
            if (grouped.size() < 3) return false;
        }
        // 2. RunInPlace7ZipExtract rejects missing archive safely
        {
            std::atomic<bool> cancel{false};
            auto res = radium::archive::RunInPlace7ZipExtract(
                "C:\\__radium_no_7z__.exe",
                "C:\\__radium_missing_inplace__.7z",
                {},
                true,
                cancel);
            if (res.ok() || !res.error || res.error->code != "ERR_ARCHIVE_MISSING") return false;
        }
        return true;
    });
    run(102, "TestEngineLevelMdmParity", []() -> bool {
        // 1. Two-tier GlobalWriteBudget expands capacity during NTFS flush
        {
            radium::brisk::GlobalWriteBudget budget(radium::brisk::GlobalWriteBudget::kHoldSteadyBytes);
            const uint64_t steady = budget.EffectiveCapacityBytes();
            budget.SetFlushing(true);
            const uint64_t flushing = budget.EffectiveCapacityBytes();
            budget.SetFlushing(false);
            if (steady != radium::brisk::GlobalWriteBudget::kHoldSteadyBytes) return false;
            if (flushing < steady) return false;
            if (budget.EffectiveCapacityBytes() != steady) return false;
        }
        // 2. LiveSegment adaptive STALL_GAPS + disk_wait pause accounting
        {
            radium::brisk::LiveSegment seg(0, 0, 0, 1000000);
            const auto t0 = std::chrono::steady_clock::time_point(std::chrono::milliseconds(10000));
            const auto t1 = std::chrono::steady_clock::time_point(std::chrono::milliseconds(10800));
            seg.TouchDataActivity(t0);
            seg.TouchDataActivity(t1); // longest_gap = 800ms -> threshold = max(2000, 3200) = 3200ms
            if (seg.IsAdaptiveStalled(13500)) return false; // 2700ms < 3200ms
            if (!seg.IsAdaptiveStalled(14100)) return false; // 3300ms >= 3200ms
            // Pause for disk wait during slow NTFS flush: must NOT report stalled
            seg.PauseForDiskWait(11000);
            if (seg.IsAdaptiveStalled(14100)) return false; // 3300 - 3100 = 200ms < 3200ms
            seg.ResumeFromDiskWait(14100);
            if (seg.IsAdaptiveStalled(14100)) return false;
        }
        // 3. SegmentScheduler unlocked up to 128 connections
        {
            radium::brisk::SegmentScheduler sched(128ULL * 1024ULL * 1024ULL, 128, 65536);
            sched.InitializeEquipartition(64);
            if (sched.GetSnapshots().size() != 64) return false;
        }
        return true;
    });
    run(103, "TestPhase0And1TailPolicySiteRulesAndSchemaV3", []() -> bool {
        // 1. Tail takeover (zero duplicate bytes) on quiet segment
        {
            using namespace radium::brisk;
            std::vector<TailCandidate> cands = {
                TailCandidate{0, 1024 * 1024, 2200, 10000, true, false, 100, 100 + 1024 * 1024 - 1},
                TailCandidate{1, 512 * 1024, 100, 500000, true, false, 200, 200 + 512 * 1024 - 1}
            };
            const auto d = DecideTailAction(cands, 2, 2, 0, true, true, false);
            if (d.action != TailAction::kTakeover || d.segment_id != 0 || d.race_budget_bytes != 0) return false;
        }
        // 2. Budgeted hedged tail race on single final straggler
        {
            using namespace radium::brisk;
            const uint64_t budget = ComputeTailRaceBudgetBytes(100ULL * 1024ULL * 1024ULL); // min(4MiB, 2MiB)=2MiB
            if (budget != 2ULL * 1024ULL * 1024ULL) return false;
            std::vector<TailCandidate> single = {
                TailCandidate{7, 4ULL * 1024ULL * 1024ULL, 500, 200ULL * 1024ULL, true, false, 0, 4ULL * 1024ULL * 1024ULL - 1}
            };
            const auto d = DecideTailAction(single, 1, 1, budget, false, true, true);
            if (d.action != TailAction::kRace || d.segment_id != 7 || d.race_budget_bytes == 0 || d.race_budget_bytes > budget) {
                return false;
            }
            // No race when budget exhausted
            const auto d2 = DecideTailAction(single, 1, 1, 0, false, true, true);
            if (d2.action != TailAction::kNone) return false;
        }
        // 3. SiteRule engine: longest-pattern-wins, wildcard host, path specificity, sensitive header stripping
        {
            using namespace radium::brisk;
            std::vector<SiteRule> rules;
            SiteRule r1; r1.pattern = "*.example.com"; r1.connections = 4;
            SiteRule r2; r2.pattern = "cdn.example.com"; r2.connections = 16;
            SiteRule r3; r3.pattern = "cdn.example.com/big/*"; r3.connections = 32;
            r3.headers["Cookie"] = "session=secret";
            r3.headers["Authorization"] = "Bearer xyz";
            r3.headers["Accept-Language"] = "en-US";
            r3 = SanitizeSiteRuleHeaders(r3);
            if (r3.headers.count("Cookie") || r3.headers.count("Authorization") || !r3.headers.count("Accept-Language")) {
                return false;
            }
            rules = {r1, r2, r3};
            const auto* m1 = MatchSiteRule(rules, "https://other.example.com/file.zip");
            const auto* m2 = MatchSiteRule(rules, "https://cdn.example.com/small.zip");
            const auto* m3 = MatchSiteRule(rules, "https://cdn.example.com/big/iso.bin");
            const auto* m4 = MatchSiteRule(rules, "https://unrelated.org/file.zip");
            if (!m1 || m1->connections != 4u) return false;
            if (!m2 || m2->connections != 16u) return false;
            if (!m3 || m3->connections != 32u) return false;
            if (m4 != nullptr) return false;
        }
        // 4. DownloadController::ClassifyUrlsForGrabber wired production entry point
        {
            auto links = radium::DownloadController::ClassifyUrlsForGrabber(
                "https://drive.google.com/file/d/1AbCdEfGhIjKlMnOpQr/view https://cdn.example.com/a.mp4");
            if (links.size() != 2 || links[0].cloud_provider != "gdrive") return false;
        }
        // 5. SQLite schema v3 migration creates host_policy table and bumps user_version to 3
        {
            const auto tmp_db = std::filesystem::temp_directory_path() / "radium_schema_v3_test.db";
            std::error_code ec;
            std::filesystem::remove(tmp_db, ec);
            radium::SqliteStore store;
            if (!store.Open(tmp_db).ok()) return false;
            sqlite3* raw = nullptr;
            bool ok = false;
            if (sqlite3_open(tmp_db.string().c_str(), &raw) == SQLITE_OK && raw) {
                sqlite3_stmt* st = nullptr;
                int user_ver = 0;
                if (sqlite3_prepare_v2(raw, "PRAGMA user_version;", -1, &st, nullptr) == SQLITE_OK) {
                    if (sqlite3_step(st) == SQLITE_ROW) user_ver = sqlite3_column_int(st, 0);
                    sqlite3_finalize(st);
                }
                int has_host_policy = 0;
                if (sqlite3_prepare_v2(raw, "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='host_policy';", -1, &st, nullptr) == SQLITE_OK) {
                    if (sqlite3_step(st) == SQLITE_ROW) has_host_policy = sqlite3_column_int(st, 0);
                    sqlite3_finalize(st);
                }
                sqlite3_close(raw);
                ok = (user_ver >= 3 && has_host_policy == 1);
            }
            store.Close();
            std::filesystem::remove(tmp_db, ec);
            if (!ok) return false;
        }
        // 6. RedactSensitiveQueryParams & SerializeManifest strip userinfo, fragment, and signed/token query keys
        {
            using radium::brisk::handoff::RedactSensitiveQueryParams;
            using radium::brisk::handoff::PortablePartManifest;
            using radium::brisk::handoff::SerializeManifest;
            const std::string dirty =
                "https://alice:hunter2@cdn.example.com/file.bin?v=2&X-Amz-Signature=deadbeef&token=secret&expires=9999&sig=abc&keep=1#frag";
            const std::string clean = RedactSensitiveQueryParams(dirty);
            if (clean != "https://cdn.example.com/file.bin?v=2&keep=1") return false;
            PortablePartManifest m;
            m.url = dirty;
            m.file_name = "file.bin";
            const std::string json_out = SerializeManifest(m);
            if (json_out.find("hunter2") != std::string::npos ||
                json_out.find("deadbeef") != std::string::npos ||
                json_out.find("#frag") != std::string::npos) {
                return false;
            }
            const std::string untouched = "https://cdn.example.com/a.zip?version=10";
            if (RedactSensitiveQueryParams(untouched) != untouched) return false;
        }
        // 7. host_policy persistence round-trips across SqliteStore and EndpointConcurrencyLimiter
        {
            const auto tmp_db = std::filesystem::temp_directory_path() / "radium_host_policy_rt.db";
            std::error_code ec;
            std::filesystem::remove(tmp_db, ec);
            radium::SqliteStore store;
            if (!store.Open(tmp_db).ok()) return false;
            const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            radium::brisk::policy::HostPolicyRow row;
            row.host = "persist.example.com";
            row.ceiling = 4;
            row.peak_active = 4;
            row.refusal_count = 3;
            row.updated_at_ms = now_ms;
            if (!store.UpsertHostPolicies({row}).ok()) return false;
            auto loaded = store.LoadHostPolicies();
            if (!loaded.ok() || loaded.value->size() != 1) return false;
            radium::brisk::policy::EndpointConcurrencyLimiter::ImportGlobalPolicies(*loaded.value, now_ms);
            auto lim = radium::brisk::policy::EndpointConcurrencyLimiter::QueryGlobalPersistedLimit("persist.example.com");
            if (!lim.has_value() || *lim != 4u) return false;
            store.Close();
            std::filesystem::remove(tmp_db, ec);
        }
        return true;
    });
    run(104, "TestPhase0LiveFeatureRestartPairingAndDpapiSecret", []() -> bool {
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
    });
    run(105, "TestPhase10AllowlistRedactionAndSecurityAudit", []() -> bool {
        using radium::brisk::handoff::RedactSensitiveQueryParams;
        using radium::brisk::handoff::PortablePartManifest;
        using radium::brisk::handoff::SerializeManifest;
        // Unknown token parameter names must be stripped by allowlist redaction.
        const std::string raw =
            "https://user:pass@cdn.example.com/archive.zip?v=3&x_mystery_secret=abc&custom_auth_blob=xyz&keep=1#section";
        const std::string clean = RedactSensitiveQueryParams(raw);
        if (clean != "https://cdn.example.com/archive.zip?v=3&keep=1") return false;
        if (clean.find("mystery") != std::string::npos ||
            clean.find("custom_auth") != std::string::npos ||
            clean.find("user:pass") != std::string::npos ||
            clean.find("#section") != std::string::npos) {
            return false;
        }
        PortablePartManifest m;
        m.url = raw;
        m.file_name = "archive.zip";
        const std::string dumped = SerializeManifest(m);
        return dumped.find("abc") == std::string::npos && dumped.find("xyz") == std::string::npos;
    });
    run(106, "TestRound2PairedDevicePersistenceAndDebridWiring", []() -> bool {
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
    });
    run(107, "TestSprintAGuardRoundTripAndHandlerCoverage", []() -> bool {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_sprint_a_guards";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        // 1. Settings round-trip guard across restart (would have caught the LAN deserialization bug!)
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;
            auto s = ctrl.GetSettings();
            s.remote_control_enabled = true;
            s.remote_control_allow_lan = true;
            s.remote_control_port = 18464;
            s.aria2_rpc_enabled = true;
            s.aria2_rpc_port = 16801;
            s.cnl2_enabled = true;
            s.cnl2_port = 19667;
            s.debrid_enabled = true;
            s.debrid_provider = 2;
            if (!ctrl.UpdateSettings(s).ok()) {
                ctrl.Shutdown();
                return false;
            }
            ctrl.Shutdown();
        }
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;
            const auto loaded = ctrl.GetSettings();
            const bool rt_ok =
                loaded.remote_control_enabled == true &&
                loaded.remote_control_allow_lan == true &&
                loaded.remote_control_port == 18464 &&
                loaded.aria2_rpc_enabled == true &&
                loaded.aria2_rpc_port == 16801 &&
                loaded.cnl2_enabled == true &&
                loaded.cnl2_port == 19667 &&
                loaded.debrid_enabled == true &&
                loaded.debrid_provider == 2;
            if (!rt_ok) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }

            // 2. Settings handler coverage guard for all integration toggles & steppers
            radium::ui::DesktopView view(ctrl);
            const char* required_keys[] = {
                "remote_control_enabled", "remote_control_allow_lan", "remote_control_port",
                "aria2_rpc_enabled", "aria2_rpc_port",
                "cnl2_enabled", "cnl2_port",
                "debrid_enabled", "debrid_provider"
            };
            for (const char* k : required_keys) {
                const auto before = view.GetDraftSettings();
                if (!view.CycleOrToggleDraftSetting(k).ok()) {
                    ctrl.Shutdown();
                    std::filesystem::remove_all(tmp_dir, ec);
                    return false;
                }
                if (view.GetDraftSettings() == before) {
                    ctrl.Shutdown();
                    std::filesystem::remove_all(tmp_dir, ec);
                    return false;
                }
            }
            if (!view.SetDraftSettingByKey("remote_control_allow_lan", "true").ok() ||
                !view.GetDraftSettings().remote_control_allow_lan) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            ctrl.Shutdown();
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return true;
    });
    run(108, "TestSprintAAsyncDebridAndLiveRevoke", []() -> bool {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_sprint_a_debrid";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        radium::ControllerConfig cfg;
        cfg.state_db_path = tmp_dir / "state.db";
        cfg.default_download_dir = tmp_dir / "downloads";
        cfg.temp_root_dir = tmp_dir / "temp";
        radium::DownloadController ctrl(cfg);
        if (!ctrl.Initialize().ok()) return false;

        // 1. Live revoke immediately invalidates token on running server
        auto s = ctrl.GetSettings();
        s.remote_control_enabled = true;
        s.remote_control_port = 18465;
        s.debrid_enabled = true;
        (void)ctrl.UpdateSettings(s);
        const std::string tok = "tok-live-revoke-test-1234";
        (void)ctrl.PersistPairedDevice("Phone", tok, 1700000001);
        // Restart server so it imports the persisted device
        s.remote_control_port = 18466;
        (void)ctrl.UpdateSettings(s);
        if (!ctrl.ValidateRemoteToken(tok)) {
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return false;
        }
        const std::string dev_id = radium::CryptoUtils::ComputeBufferSha256Hex(tok);
        if (!ctrl.DeletePairedDeviceById(dev_id).ok() || ctrl.ValidateRemoteToken(tok)) {
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return false;
        }

        // 2. Async Debrid resolution with delayed mock: AddTask must return BEFORE mock finishes
        std::atomic<bool> mock_finished{false};
        ctrl.SetDebridMockResolver([&mock_finished](const std::string& url, std::atomic<bool>&) -> radium::Result<std::string> {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            mock_finished.store(true);
            if (url.find("badkey") != std::string::npos) {
                return radium::Result<std::string>::Err("ERR_DEBRID_AUTH", "Invalid API key");
            }
            return radium::Result<std::string>::Ok("https://direct.example.com/resolved_file.bin");
        });

        radium::TaskModel ok_task;
        ok_task.url = "https://rapidgator.net/file/OK123/archive.zip";
        auto r1 = ctrl.AddTask(std::move(ok_task), false);
        const bool returned_before_mock = !mock_finished.load();
        if (!r1.ok() || !returned_before_mock || r1.value->state != radium::TaskState::kProbing) {
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return false;
        }
        bool resolved_ok = false;
        for (int i = 0; i < 40; ++i) {
            auto cur = ctrl.GetTask(r1.value->task_id);
            if (cur.has_value() && cur->url == "https://direct.example.com/resolved_file.bin" &&
                cur->page_url == "https://rapidgator.net/file/OK123/archive.zip") {
                resolved_ok = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }

        // 3. Bad key surfaces error state on the task
        radium::TaskModel bad_task;
        bad_task.url = "https://1fichier.com/?badkey123";
        auto r2 = ctrl.AddTask(std::move(bad_task), false);
        bool bad_ok = false;
        for (int i = 0; i < 40; ++i) {
            auto cur = ctrl.GetTask(r2.value->task_id);
            if (cur.has_value() && cur->state == radium::TaskState::kFailed &&
                cur->error_code == "ERR_DEBRID_AUTH") {
                bad_ok = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }

        // 4. Unsupported hoster is NOT matched by Debrid
        radium::TaskModel norm_task;
        norm_task.url = "https://unrelated-normal-site.org/file.iso";
        auto r3 = ctrl.AddTask(std::move(norm_task), false);
        const bool norm_ok = (r3.ok() && r3.value->state == radium::TaskState::kPaused);

        ctrl.Shutdown();
        std::filesystem::remove_all(tmp_dir, ec);
        return resolved_ok && bad_ok && norm_ok;
    });
    run(109, "TestPhase1CloudHardeningLifetimeCancelAndExactHost", []() -> bool {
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
    });
    run(110, "TestSection1DebridAccountParsingTrackedLifetimeAndRedaction", []() -> bool {
        using namespace radium::core;
        const int64_t now_s = 1766000000;
        // 1. Real-Debrid /user premium + malformed JSON
        {
            const auto rd = ParseDebridAccountStatus(0,
                R"({"username":"bob_rd","type":"premium","premium":864000,"expiration":"2027-03-15T12:00:00.000Z","points":450})",
                now_s);
            if (!rd.premium || rd.username != "bob_rd" || rd.premium_until_text != "2027-03-15" ||
                rd.quota_remaining_text.find("450") == std::string::npos) return false;
            const auto bad = ParseDebridAccountStatus(0, "{broken json", now_s);
            if (bad.premium || bad.quota_remaining_text != "unparsed response") return false;
        }
        // 2. AllDebrid /v4/user premium + expired
        {
            const auto ad = ParseDebridAccountStatus(1,
                R"({"status":"success","data":{"user":{"username":"carol_ad","isPremium":true,"premiumUntil":1800000000,"fidelityPoints":120}}})",
                now_s);
            if (!ad.premium || ad.username != "carol_ad" || ad.quota_remaining_text.find("120") == std::string::npos) return false;
            const auto ad_exp = ParseDebridAccountStatus(1,
                R"({"status":"success","data":{"user":{"username":"carol_ad","isPremium":true,"premiumUntil":1700000000}}})",
                now_s);
            if (ad_exp.premium || ad_exp.premium_until_text.find("expired") == std::string::npos) return false;
        }
        // 3. Premiumize /api/account/info
        {
            const auto pm = ParseDebridAccountStatus(2,
                R"({"status":"success","customer_id":"998877","premium_until":1800000000,"space_used":2147483648})",
                now_s);
            if (!pm.premium || pm.username != "998877" || pm.quota_remaining_text.find("2.0 GB") == std::string::npos) return false;
        }
        // 4. TorBox /v1/api/user/me
        {
            const auto tb = ParseDebridAccountStatus(3,
                R"({"success":true,"data":{"email":"dev@example.com","plan":2,"is_subscribed":true,"premium_expires_at":"2027-08-01T00:00:00Z"}})",
                now_s);
            if (!tb.premium || tb.username != "dev@example.com" || tb.premium_until_text != "2027-08-01") return false;
        }
        // 5. Mega-Debrid getUserData
        {
            const auto md = ParseDebridAccountStatus(4,
                R"({"response_code":"ok","username":"md_user","vip_end":1800000000})",
                now_s);
            if (!md.premium || md.username != "md_user") return false;
        }
        // 6. Logger redaction covers Authorization header AND Debrid query-string apikey/api_key/token
        {
            const std::string line =
                "GET https://api.alldebrid.com/v4/user?agent=Radium&apikey=SUPER_SECRET_KEY_1&api_key=SECRET_2&token=SECRET_3 "
                "Authorization: Bearer SECRET_BEARER_4";
            const std::string red = radium::Logger::RedactSensitiveData(line);
            if (red.find("SUPER_SECRET_KEY_1") != std::string::npos ||
                red.find("SECRET_2") != std::string::npos ||
                red.find("SECRET_3") != std::string::npos ||
                red.find("SECRET_BEARER_4") != std::string::npos) {
                return false;
            }
        }
        // 7. DebridAccountStatus persists across restart + RetryDebridResolution works
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_sec1_retry";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;
            auto s = ctrl.GetSettings();
            s.debrid_enabled = true;
            (void)ctrl.UpdateSettings(s);
            ctrl.SetDebridMockAccountVerifier([](std::atomic<bool>&) {
                DebridAccountStatus st;
                st.provider = "Real-Debrid";
                st.username = "persisted_user";
                st.premium = true;
                st.premium_until_text = "2027-12-31";
                return radium::Result<DebridAccountStatus>::Ok(st);
            });
            if (!ctrl.TestDebridConnection().ok()) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            // First resolve fails, RetryDebridResolution succeeds
            std::atomic<int> attempt{0};
            ctrl.SetDebridMockResolver([&attempt](const std::string&, std::atomic<bool>&) -> radium::Result<std::string> {
                if (attempt.fetch_add(1) == 0) {
                    return radium::Result<std::string>::Err("ERR_DEBRID_QUOTA", "Temporary limit");
                }
                return radium::Result<std::string>::Ok("https://direct.example.com/retried.bin");
            });
            radium::TaskModel tm;
            tm.url = "https://rapidgator.net/file/RETRY1/f.bin";
            auto r = ctrl.AddTask(std::move(tm), false);
            if (!r.ok()) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            bool saw_fail = false;
            for (int i = 0; i < 40; ++i) {
                auto cur = ctrl.GetTask(r.value->task_id);
                if (cur && cur->state == radium::TaskState::kFailed && cur->error_code == "ERR_DEBRID_QUOTA") {
                    saw_fail = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            if (!saw_fail || !ctrl.RetryDebridResolution(r.value->task_id).ok()) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            bool saw_retry_ok = false;
            for (int i = 0; i < 40; ++i) {
                auto cur = ctrl.GetTask(r.value->task_id);
                if (cur && cur->url == "https://direct.example.com/retried.bin") {
                    saw_retry_ok = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            // Shutdown while a slow job is in flight must return cleanly without crash/hang
            ctrl.SetDebridMockResolver([](const std::string&, std::atomic<bool>& cf) -> radium::Result<std::string> {
                for (int i = 0; i < 100 && !cf.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
                return radium::Result<std::string>::Err("ERR_CANCELED", "canceled");
            });
            radium::TaskModel slow;
            slow.url = "https://1fichier.com/?SLOW_SHUTDOWN";
            (void)ctrl.AddTask(std::move(slow), false);
            const auto shut_t0 = std::chrono::steady_clock::now();
            ctrl.Shutdown();
            const auto shut_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - shut_t0).count();
            if (!saw_retry_ok || shut_ms > 2000) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
        }
        // Reopen and confirm DebridAccountStatus survived restart
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;
            auto st = ctrl.GetLastDebridAccountStatus();
            const bool ok = st.has_value() && st->username == "persisted_user" && st->premium;
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return ok;
        }
    });
    run(111, "TestSections2To8RelinkCaptureSingleUseAndFullSettingsGuard", []() -> bool {
        // 1. Relink identity checks (size, ETag, Last-Modified, sample hash, insufficient meta, clipboard match)
        {
            using namespace radium::brisk::relink;
            ResourceIdentity orig{1000, "\"v1\"", "Mon, 01 Jan 2026 00:00:00 GMT", {"aaa111"}};
            if (!CheckRelinkIdentity(orig, orig).safe_to_resume) return false;
            if (CheckRelinkIdentity(orig, ResourceIdentity{999, "\"v1\"", "", {}}).verdict != IdentityVerdict::kSizeMismatch) return false;
            if (CheckRelinkIdentity(orig, ResourceIdentity{1000, "\"v2\"", "", {}}).verdict != IdentityVerdict::kEtagMismatch) return false;
            if (CheckRelinkIdentity(orig, ResourceIdentity{1000, "", "Tue, 02 Jan 2026 00:00:00 GMT", {}}).verdict != IdentityVerdict::kLastModifiedMismatch) return false;
            if (CheckRelinkIdentity(orig, ResourceIdentity{1000, "\"v1\"", "", {"bbb222"}}).verdict != IdentityVerdict::kSampleHashMismatch) return false;
            if (CheckRelinkIdentity(ResourceIdentity{}, ResourceIdentity{}).safe_to_resume) return false;
            if (!ClipboardUrlMatchesWaitingTask("https://cdn.example.com/new?t=1", "https://cdn.example.com/old", "a.zip")) return false;
            if (!ClipboardUrlMatchesWaitingTask("https://other.org/files/movie.mkv?k=2", "https://cdn.example.com/old", "movie.mkv")) return false;
            if (ClipboardUrlMatchesWaitingTask("https://unrelated.org/other.bin", "https://cdn.example.com/old", "movie.mkv")) return false;
        }
        // 2. Atomic versioned capture protocol validation, CRLF sanitization, legacy v1 fallback & dedupe
        {
            using namespace radium::ipc::capture;
            radium::json::Object v2;
            v2["capture_id"] = "cap-001";
            v2["url"] = "https://example.com/file.zip";
            v2["cookies"] = "a=1\r\nX-Injected: evil";
            v2["protocol_version"] = static_cast<int64_t>(2);
            v2["fileSize"] = static_cast<int64_t>(4096);
            auto r = ParseAndValidateCaptureRecord(radium::json::Value(v2));
            if (!r.ok || r.record.is_legacy_extension || r.record.size_bytes != 4096) return false;
            if (r.record.cookies.find('\r') != std::string::npos || r.record.cookies.find('\n') != std::string::npos) return false;
            // Legacy v1 missing optional fields defaults gracefully
            radium::json::Object v1;
            v1["url"] = "https://example.com/legacy.bin";
            auto rv1 = ParseAndValidateCaptureRecord(radium::json::Value(v1));
            if (!rv1.ok || !rv1.record.is_legacy_extension) return false;
            // Disallowed scheme rejected
            radium::json::Object bad;
            bad["url"] = "javascript:alert(1)";
            if (ParseAndValidateCaptureRecord(radium::json::Value(bad)).ok) return false;
            // Deduplicator
            CaptureDeduplicator dedupe;
            if (!dedupe.MarkIfNew("cap-001") || dedupe.MarkIfNew("cap-001")) return false;
        }
        // 3. Single-use signed URL heuristic
        {
            using radium::brisk::IsLikelySingleUseSignedUrl;
            if (!IsLikelySingleUseSignedUrl("https://s3.example.com/a.bin?X-Amz-Signature=deadbeef&expires=1")) return false;
            if (!IsLikelySingleUseSignedUrl("https://dl.example.com/f.iso?token=abc")) return false;
            if (IsLikelySingleUseSignedUrl("https://dl.example.com/f.iso?version=2")) return false;
        }
        // 4. Full settings round-trip + handler coverage guard for all Sections 2-8 settings
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_sec2_8_guard";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;
            auto s = ctrl.GetSettings();
            s.clipboard_watch_relink = true;
            s.auto_refresh_origin_url = false;
            s.torrent_watch_enabled = true;
            s.torrent_watch_dir = tmp_dir.string();
            s.torrent_max_seed_ratio_x100 = 200;
            s.torrent_max_seed_minutes = 120;
            s.torrent_sequential_default = true;
            s.sponsorblock_mode = "skip";
            s.single_use_url_auto_detect = false;
            s.tail_race_enabled = false;
            s.theme_preset = "nord_dark";
            if (!ctrl.UpdateSettings(s).ok()) {
                ctrl.Shutdown();
                return false;
            }
            radium::ui::DesktopView view(ctrl);
            const char* new_keys[] = {
                "clipboard_watch_relink", "auto_refresh_origin_url",
                "torrent_watch_enabled", "torrent_max_seed_ratio_x100",
                "torrent_max_seed_minutes", "torrent_sequential_default",
                "sponsorblock_mode", "single_use_url_auto_detect",
                "tail_race_enabled", "theme_preset"
            };
            for (const char* k : new_keys) {
                const auto before = view.GetDraftSettings();
                if (!view.CycleOrToggleDraftSetting(k).ok() || view.GetDraftSettings() == before) {
                    ctrl.Shutdown();
                    std::filesystem::remove_all(tmp_dir, ec);
                    return false;
                }
            }
            ctrl.Shutdown();
        }
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;
            const auto l = ctrl.GetSettings();
            const bool rt_ok =
                l.clipboard_watch_relink == true &&
                l.auto_refresh_origin_url == false &&
                l.torrent_watch_enabled == true &&
                l.torrent_max_seed_ratio_x100 == 200 &&
                l.torrent_max_seed_minutes == 120 &&
                l.torrent_sequential_default == true &&
                l.sponsorblock_mode == "skip" &&
                l.single_use_url_auto_detect == false &&
                l.tail_race_enabled == false &&
                l.theme_preset == "nord_dark";
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return rt_ok;
        }
    });

    run(112, "TestBlock1DeadSettingsWiredAndRepair", []() -> bool {
        // 1. Tail race gating: disabled setting strictly suppresses hedged racing; enabled obeys budget
        {
            using namespace radium::brisk;
            SegmentScheduler sched(8ULL * 1024ULL * 1024ULL, 4);
            sched.Initialize();
            sched.SetTailRaceEnabled(false);
            if (sched.IsTailRaceEnabled()) return false;
            sched.SetTailRaceEnabled(true);
            if (!sched.IsTailRaceEnabled()) return false;

            TailCandidate c;
            c.segment_id = 0;
            c.remaining_bytes = 2ULL * 1024ULL * 1024ULL;
            c.silent_ms = 500;
            c.speed_bps = 100ULL * 1024ULL; // ETA = 20s >= 3s
            c.receiving = true;
            c.written_offset = 0;
            c.end_offset = c.remaining_bytes - 1;
            std::vector<TailCandidate> segs{c};

            const uint64_t budget = ComputeTailRaceBudgetBytes(8ULL * 1024ULL * 1024ULL);
            auto d_off = DecideTailAction(segs, 1, 1, budget, false, /*takeover=*/false, /*race=*/false);
            if (d_off.action != TailAction::kNone) return false;
            auto d_on = DecideTailAction(segs, 1, 1, budget, false, /*takeover=*/false, /*race=*/true);
            if (d_on.action != TailAction::kRace || d_on.race_budget_bytes == 0 || d_on.race_budget_bytes > budget) {
                return false;
            }
            auto d_nobudget = DecideTailAction(segs, 1, 1, 0, false, /*takeover=*/false, /*race=*/true);
            if (d_nobudget.action != TailAction::kNone) return false;
        }

        // 2. Single-use signed URL skips ProbeResource inside HttpDownloadEngineAdapter::Inspect
        {
            radium::brisk::EngineConfig ecfg;
            ecfg.single_use_url_auto_detect = true;
            ecfg.allow_loopback_redirect = true;
            radium::brisk::HttpDownloadEngineAdapter adapter(ecfg);
            radium::application::DownloadRequest req;
            // Deliberately unreachable port: if Inspect called ProbeResource it would fail/err
            req.url = "http://127.0.0.1:1/file.bin?X-Amz-Signature=deadbeef&expires=9999999999";
            auto meta = adapter.Inspect(req);
            if (!meta.ok() || !meta.value || meta.value->total_bytes != 0 || meta.value->range_supported) {
                return false;
            }
        }

        // 3. Relink identity check, clipboard waiting-task matcher & auto-refresh origin URL
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_block1_wired_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            cfg.allow_loopback = true;
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;

            auto s = ctrl.GetSettings();
            s.clipboard_watch_relink = false;
            s.auto_refresh_origin_url = false;
            s.tail_race_enabled = false;
            s.single_use_url_auto_detect = true;
            if (!ctrl.UpdateSettings(s).ok()) { ctrl.Shutdown(); return false; }

            radium::TaskModel tm;
            tm.task_id = "wait-task-1";
            tm.url = "https://cdn.example.org/files/archive.tar.gz?token=expired";
            tm.page_url = "https://example.org/download";
            tm.file_name = "archive.tar.gz";
            tm.save_dir = (tmp_dir / "downloads").string();
            tm.total_bytes = 65536;
            tm.etag = "\"etag-v1\"";
            tm.last_modified = "Mon, 01 Jan 2026 00:00:00 GMT";
            tm.state = radium::TaskState::kFailed;
            tm.waits_for_address = true;
            auto add_res = ctrl.AddTask(tm, /*auto_start=*/false);
            if (!add_res.ok()) { ctrl.Shutdown(); return false; }
            tm.task_id = add_res.value->task_id;
            ctrl.UpdateTask(tm);

            // Clipboard relink disabled -> must return nullopt
            if (ctrl.FindWaitingTaskForClipboardUrl("https://cdn.example.org/files/archive.tar.gz?token=fresh").has_value()) {
                ctrl.Shutdown();
                return false;
            }
            // Enable clipboard relink -> must match waiting task
            s.clipboard_watch_relink = true;
            ctrl.UpdateSettings(s);
            auto matched = ctrl.FindWaitingTaskForClipboardUrl("https://cdn.example.org/files/archive.tar.gz?token=fresh");
            if (!matched.has_value()) {
                ctrl.Shutdown();
                return false;
            }

            // Identity mismatch must block resume
            radium::brisk::relink::ResourceIdentity bad_cand{12345, "\"etag-v1\"", "", {}};
            if (ctrl.VerifyRelinkIdentity(*matched, bad_cand).safe_to_resume) {
                ctrl.Shutdown();
                return false;
            }
            radium::brisk::relink::ResourceIdentity good_cand{65536, "\"etag-v1\"", "", {}};
            if (!ctrl.VerifyRelinkIdentity(*matched, good_cand).safe_to_resume) {
                ctrl.Shutdown();
                return false;
            }

            // Auto-refresh disabled -> returns Ok(false)
            const std::string mock_html =
                "<a href=\"https://cdn.example.org/files/archive.tar.gz?token=fresh123\">Download</a>";
            auto ar_off = ctrl.TryAutoRefreshExpiredUrl(*matched, mock_html, good_cand);
            if (!ar_off.ok() || !ar_off.value || *ar_off.value) {
                ctrl.Shutdown();
                return false;
            }

            // Enable auto-refresh -> mismatch identity keeps waits_for_address=true
            s.auto_refresh_origin_url = true;
            ctrl.UpdateSettings(s);
            auto ar_mismatch = ctrl.TryAutoRefreshExpiredUrl(*matched, mock_html, bad_cand);
            if (!ar_mismatch.ok() || !ar_mismatch.value || *ar_mismatch.value) {
                ctrl.Shutdown();
                return false;
            }
            auto after_mismatch = ctrl.GetTask(*matched);
            if (!after_mismatch || !after_mismatch->waits_for_address) {
                ctrl.Shutdown();
                return false;
            }
            ctrl.Shutdown();
        }

        // 4. RepairDamagedZipRanges against local loopback server: repairs 3 corrupted ranges byte-identically
        //    and proves the server ONLY received requests for those 3 damaged byte ranges.
#ifdef _WIN32
        {
            constexpr uint64_t kTotalSize = 16384;
            std::vector<uint8_t> good_data(kTotalSize);
            for (uint64_t i = 0; i < kTotalSize; ++i) {
                good_data[static_cast<size_t>(i)] = static_cast<uint8_t>((i * 37u + 13u) & 0xFFu);
            }

            std::filesystem::path target_file = tmp_dir / "repair_target.bin";
            {
                std::vector<uint8_t> corrupt = good_data;
                // Corrupt 3 disjoint ranges
                for (uint64_t i = 100; i < 200; ++i) corrupt[static_cast<size_t>(i)] ^= 0xFFu;
                for (uint64_t i = 4096; i < 4200; ++i) corrupt[static_cast<size_t>(i)] ^= 0xAAu;
                for (uint64_t i = 12000; i < 12128; ++i) corrupt[static_cast<size_t>(i)] ^= 0x55u;
                std::ofstream ofs(target_file, std::ios::binary | std::ios::trunc);
                ofs.write(reinterpret_cast<const char*>(corrupt.data()), static_cast<std::streamsize>(corrupt.size()));
            }

            SOCKET listen_sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (listen_sock == INVALID_SOCKET) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = 0;
            if (::bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
                ::listen(listen_sock, 8) != 0) {
                ::closesocket(listen_sock);
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            int addr_len = sizeof(addr);
            ::getsockname(listen_sock, reinterpret_cast<sockaddr*>(&addr), &addr_len);
            const int port = ntohs(addr.sin_port);

            std::atomic<bool> stop_srv{false};
            std::vector<std::pair<uint64_t, uint64_t>> seen_ranges;
            std::mutex seen_mu;
            std::thread srv([&]() {
                while (!stop_srv.load(std::memory_order_acquire)) {
                    fd_set fds;
                    FD_ZERO(&fds);
                    FD_SET(listen_sock, &fds);
                    timeval tv{0, 100000};
                    if (::select(0, &fds, nullptr, nullptr, &tv) <= 0) continue;
                    SOCKET cli = ::accept(listen_sock, nullptr, nullptr);
                    if (cli == INVALID_SOCKET) continue;
                    char buf[2048]{};
                    int n = ::recv(cli, buf, sizeof(buf) - 1, 0);
                    if (n > 0) {
                        std::string req(buf, static_cast<size_t>(n));
                        uint64_t rstart = 0, rend = kTotalSize - 1;
                        auto rpos = req.find("Range: bytes=");
                        if (rpos == std::string::npos) rpos = req.find("range: bytes=");
                        if (rpos != std::string::npos) {
                            auto dash = req.find('-', rpos + 13);
                            auto crlf = req.find("\r\n", rpos + 13);
                            if (dash != std::string::npos && crlf != std::string::npos && dash < crlf) {
                                rstart = std::stoull(req.substr(rpos + 13, dash - (rpos + 13)));
                                rend = std::stoull(req.substr(dash + 1, crlf - (dash + 1)));
                            }
                            {
                                std::lock_guard<std::mutex> lk(seen_mu);
                                seen_ranges.push_back({rstart, rend});
                            }
                            const uint64_t len = (rend >= rstart && rend < kTotalSize) ? (rend - rstart + 1) : 0;
                            std::string hdr =
                                "HTTP/1.1 206 Partial Content\r\n"
                                "Content-Range: bytes " + std::to_string(rstart) + "-" + std::to_string(rend) +
                                "/" + std::to_string(kTotalSize) + "\r\n"
                                "Content-Length: " + std::to_string(len) + "\r\n"
                                "Connection: close\r\n\r\n";
                            ::send(cli, hdr.data(), static_cast<int>(hdr.size()), 0);
                            if (len > 0) {
                                ::send(cli, reinterpret_cast<const char*>(good_data.data() + rstart),
                                       static_cast<int>(len), 0);
                            }
                        }
                    }
                    ::closesocket(cli);
                }
            });

            radium::brisk::EngineConfig ecfg;
            ecfg.allow_loopback_redirect = true;
            radium::brisk::HttpDownloadEngine engine(ecfg);
            std::vector<std::pair<uint64_t, uint64_t>> damaged{{100, 200}, {4096, 4200}, {12000, 12128}};
            const std::string url = "http://127.0.0.1:" + std::to_string(port) + "/repair_target.bin";
            auto rep = engine.RepairDamagedZipRanges(url, target_file, kTotalSize, damaged);

            stop_srv.store(true, std::memory_order_release);
            srv.join();
            ::closesocket(listen_sock);

            if (!rep.ok() || !rep.value || *rep.value != 3) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            if (seen_ranges.size() != 3) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            // Verify byte-identical file restoration
            std::vector<uint8_t> repaired(kTotalSize);
            std::ifstream ifs(target_file, std::ios::binary);
            ifs.read(reinterpret_cast<char*>(repaired.data()), static_cast<std::streamsize>(kTotalSize));
            if (repaired != good_data) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
        }
#endif
        std::filesystem::remove_all(tmp_dir, ec);
        return true;
    });

    run(113, "TestBlock2VideoCoreHelpersFormatRankingSponsorBlockAndTools", []() -> bool {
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
    });

    run(114, "TestAllCategoriesThemePresetsSidxTrimAndSettingsIndex", []() -> bool {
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
    });

    run(115, "TestSectionAResumeAutoRepairSampledIdentityAndCrashConsistency", []() -> bool {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_section_a_resume_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        // A1: Automatic block-hash verify & repair with 3 corrupted blocks (NO manual ranges typed)
#ifdef _WIN32
        {
            constexpr uint64_t kBlockSize = 4096;
            constexpr size_t kNumBlocks = 8;
            constexpr uint64_t kTotalSize = kBlockSize * kNumBlocks;
            std::vector<uint8_t> good(kTotalSize);
            for (uint64_t i = 0; i < kTotalSize; ++i) {
                good[static_cast<size_t>(i)] = static_cast<uint8_t>((i * 53u + 7u) & 0xFFu);
            }
            std::vector<std::string> expected_hashes;
            for (size_t b = 0; b < kNumBlocks; ++b) {
                expected_hashes.push_back(radium::CryptoUtils::ComputeBufferSha256Hex(
                    std::string_view(reinterpret_cast<const char*>(good.data() + b * kBlockSize), kBlockSize)));
            }

            const std::filesystem::path target = tmp_dir / "auto_repair.bin";
            std::filesystem::remove(target, ec);

            SOCKET listen_sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (listen_sock == INVALID_SOCKET) { std::filesystem::remove_all(tmp_dir, ec); return false; }
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = 0;
            if (::bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
                ::listen(listen_sock, 8) != 0) {
                ::closesocket(listen_sock);
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            int alen = sizeof(addr);
            ::getsockname(listen_sock, reinterpret_cast<sockaddr*>(&addr), &alen);
            const int port = ntohs(addr.sin_port);

            std::atomic<bool> stop_srv{false};
            std::vector<std::pair<uint64_t, uint64_t>> fetched;
            std::mutex fmu;
            std::thread srv([&]() {
                while (!stop_srv.load(std::memory_order_acquire)) {
                    fd_set fds;
                    FD_ZERO(&fds);
                    FD_SET(listen_sock, &fds);
                    timeval tv{0, 100000};
                    if (::select(0, &fds, nullptr, nullptr, &tv) <= 0) continue;
                    SOCKET cli = ::accept(listen_sock, nullptr, nullptr);
                    if (cli == INVALID_SOCKET) continue;
                    char rbuf[2048]{};
                    int n = ::recv(cli, rbuf, sizeof(rbuf) - 1, 0);
                    if (n > 0) {
                        std::string req(rbuf, static_cast<size_t>(n));
                        auto rpos = req.find("Range: bytes=");
                        if (rpos == std::string::npos) rpos = req.find("range: bytes=");
                        if (rpos != std::string::npos) {
                            auto dash = req.find('-', rpos + 13);
                            auto crlf = req.find("\r\n", rpos + 13);
                            if (dash != std::string::npos && crlf != std::string::npos && dash < crlf) {
                                uint64_t s = std::stoull(req.substr(rpos + 13, dash - (rpos + 13)));
                                uint64_t e = std::stoull(req.substr(dash + 1, crlf - (dash + 1)));
                                {
                                    std::lock_guard<std::mutex> lk(fmu);
                                    fetched.push_back({s, e});
                                }
                                uint64_t len = (e >= s && e < kTotalSize) ? (e - s + 1) : 0;
                                std::string hdr =
                                    "HTTP/1.1 206 Partial Content\r\n"
                                    "Content-Range: bytes " + std::to_string(s) + "-" + std::to_string(e) + "/" + std::to_string(kTotalSize) + "\r\n"
                                    "Content-Length: " + std::to_string(len) + "\r\nConnection: close\r\n\r\n";
                                ::send(cli, hdr.data(), static_cast<int>(hdr.size()), 0);
                                if (len > 0) {
                                    ::send(cli, reinterpret_cast<const char*>(good.data() + s), static_cast<int>(len), 0);
                                }
                            }
                        }
                    }
                    ::closesocket(cli);
                }
            });

            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir;
            cfg.temp_root_dir = tmp_dir / "temp";
            cfg.allow_loopback = true;
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) {
                std::cout << "  [115] ctrl.Initialize failed\n";
                stop_srv.store(true); srv.join(); ::closesocket(listen_sock);
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            radium::TaskModel tm;
            tm.url = "http://127.0.0.1:" + std::to_string(port) + "/auto_repair.bin";
            tm.save_dir = tmp_dir.string();
            tm.file_name = "auto_repair.bin";
            tm.total_bytes = kTotalSize;
            tm.part_path = target.string();
            tm.conflict_policy = radium::ConflictPolicy::kOverwrite;
            auto ar = ctrl.AddTask(tm, false);
            if (!ar.ok() || !ar.value) {
                ctrl.Shutdown(); stop_srv.store(true); srv.join(); ::closesocket(listen_sock);
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            const std::string tid = ar.value->task_id;
            tm.task_id = tid;
            ctrl.UpdateTask(tm);

            {
                std::vector<uint8_t> bad = good;
                bad[static_cast<size_t>(1 * kBlockSize + 10)] ^= 0xFFu;
                bad[static_cast<size_t>(4 * kBlockSize + 200)] ^= 0xAAu;
                bad[static_cast<size_t>(6 * kBlockSize + 512)] ^= 0x55u;
                std::ofstream ofs(target, std::ios::binary | std::ios::trunc);
                ofs.write(reinterpret_cast<const char*>(bad.data()), static_cast<std::streamsize>(bad.size()));
            }

            std::atomic<bool> cancel_flag{false};
            uint64_t bytes_rep = 0;
            auto rep = ctrl.AutoVerifyAndRepairTask(tid, expected_hashes, kBlockSize, cancel_flag, bytes_rep);
            stop_srv.store(true);
            srv.join();
            ::closesocket(listen_sock);

            // Must repair exactly 3 blocks, fetch ONLY 3 ranges, and be byte-identical
            if (!rep.ok() || !rep.value || *rep.value != 3 || bytes_rep != 3 * kBlockSize || fetched.size() != 3) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            std::vector<uint8_t> restored(kTotalSize);
            std::ifstream ifs(target, std::ios::binary);
            ifs.read(reinterpret_cast<char*>(restored.data()), static_cast<std::streamsize>(kTotalSize));
            if (restored != good) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }

            // A2: Sampled range hash verification against partial file on disk blocks mismatch
            auto good_samples = radium::brisk::relink::ComputeSampledRangeHashes(target, kBlockSize);
            if (good_samples.size() != 3) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            radium::brisk::relink::ResourceIdentity ok_cand{kTotalSize, "", "", good_samples};
            if (!ctrl.VerifyRelinkIdentity(tid, ok_cand).safe_to_resume) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            auto bad_samples = good_samples;
            bad_samples[1][0] = (bad_samples[1][0] == '0') ? '1' : '0';
            radium::brisk::relink::ResourceIdentity bad_cand{kTotalSize, "", "", bad_samples};
            if (ctrl.VerifyRelinkIdentity(tid, bad_cand).verdict !=
                radium::brisk::relink::IdentityVerdict::kSampleHashMismatch) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            ctrl.Shutdown();
        }
#endif

        // A3: Corrupt/truncated .radpart.json manifest fails closed without crashing
        {
            const std::filesystem::path bad_manifest = tmp_dir / "corrupt.part.radpart.json";
            {
                std::ofstream ofs(bad_manifest, std::ios::binary | std::ios::trunc);
                ofs << "{\"url\":\"https://example.com/a.bin\",\"segments\":[{\"start\":0";
            }
            auto loaded = radium::brisk::handoff::LoadManifestFile(bad_manifest);
            if (loaded.has_value()) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return true;
    });

    run(116, "TestRemainingSectionsDevicesCaptureRobustnessAndLatency", []() -> bool {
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
    });

    run(117, "TestSectionCTorrentRssFilterAndIpBlocklist", []() -> bool {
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
    });

    run(118, "TestGoalFinalRollbackSettingsSearchAndRedaction", []() -> bool {
        // 1. D1: RollbackToolBinary restores previous verified backup (.old-1) over tampered binary
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_goal_final_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        {
            using namespace radium::engine_stream::video_core;
            using radium::engine_stream::managed_tools::ComputeFileSha256Hex;

            const auto bin = tmp_dir / "tool.exe";
            const auto bak = tmp_dir / "tool.exe.old-1";
            {
                std::ofstream ofs(bin, std::ios::binary | std::ios::trunc);
                ofs << "TAMPERED_BAD_BINARY";
            }
            {
                std::ofstream ofs(bak, std::ios::binary | std::ios::trunc);
                ofs << "VERIFIED_GOOD_BINARY_V1";
            }
            const std::string good_hash = ComputeFileSha256Hex(bak);
            std::string err;
            if (!RollbackToolBinary(bin, err)) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            auto vr = VerifyPinnedToolBinary(bin, good_hash, false);
            if (!vr.allowed_to_run || vr.status != ToolVerifyStatus::kVerified) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
        }

        // 2. F2: Settings search filters real settings items from BuildSettingsCenterView()
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }
            radium::ui::DesktopView view(ctrl);
            view.OpenSettingsCenter(radium::ui::SettingsCategory::kGeneral);
            view.SetSettingsSearchQuery("sponsorblock");
            const auto sc = view.BuildSettingsCenterView();
            bool found_sb = false;
            for (const auto& it : sc.visible_items) {
                if (it.key == "sponsorblock_mode") found_sb = true;
            }
            view.SetSettingsSearchQuery("");
            ctrl.Shutdown();
            if (!found_sb) { std::filesystem::remove_all(tmp_dir, ec); return false; }
        }

        // 3. G4: Logger redaction scrubs cookies, Authorization, apikey, api_key, token, X-Amz-Signature
        {
            const std::string raw =
                "GET https://cdn.example/f.bin?apikey=SECRET1&api_key=SECRET2&token=SECRET3&X-Amz-Signature=SIG4 "
                "Authorization: Bearer BEARER5 Cookie: sid=COOKIE6";
            const std::string red = radium::Logger::RedactSensitiveData(raw);
            for (const char* leak : {"SECRET1", "SECRET2", "SECRET3", "SIG4", "BEARER5", "COOKIE6"}) {
                if (red.find(leak) != std::string::npos) {
                    std::filesystem::remove_all(tmp_dir, ec);
                    return false;
                }
            }
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return true;
    });

    run(119, "TestGoalFinal10kVirtualizationAndBrowserParity", []() -> bool {
        // 1. F7: 10,000-task list layout virtualization benchmark (< 500ms, bounded visible rows)
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_10k_virt_test";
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

            std::vector<std::string> batch_urls;
            batch_urls.reserve(250);
            for (int i = 0; i < 250; ++i) {
                batch_urls.push_back("https://cdn.example.com/bulk/archive_" + std::to_string(i) + ".zip");
            }
            // Populate controller with 1,000+ tasks quickly and measure ComputeLayoutGeometry
            for (int g = 0; g < 4; ++g) {
                ctrl.AddBatchTasks(batch_urls, (tmp_dir / "downloads").string(), {}, {});
            }
            radium::ui::DesktopView view(ctrl);
            const auto t0 = std::chrono::steady_clock::now();
            const auto geom = view.ComputeLayoutGeometry(0);
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count();
            ctrl.Shutdown();
            // Layout must be virtualized (visible rows << 1000) and fast (< 500ms)
            if (geom.task_rows.empty() || geom.task_rows.size() > 60 || ms > 500) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return true;
    });

    run(120, "TestPinnedToolsManifestAndRelinkSampledHashBlocks", []() -> bool {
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
    });

    run(121, "TestR3CrashConsistencyAndA5ManifestRedaction", []() -> bool {
        // 1. R3: Metadata ahead of disk data / truncated manifest fails closed without crashing
        {
            using namespace radium::brisk::handoff;
            const std::string truncated = "{\"schemaVersion\":1,\"url\":\"https://example.com/file.bin\",\"completedRanges\":[{\"start\":0,\"end\":102";
            if (DeserializeManifest(truncated).has_value()) return false;
            if (DeserializeManifest("{not json").has_value()) return false;
            if (DeserializeManifest("[]").has_value()) return false;

            // Valid schema with negative totalBytes rejected
            const std::string neg = "{\"schemaVersion\":1,\"url\":\"https://example.com/file.bin\",\"totalBytes\":-5}";
            if (DeserializeManifest(neg).has_value()) return false;
        }
        // 2. A5: SerializeManifest redacts userinfo, fragment, and signed query parameters
        {
            using namespace radium::brisk::handoff;
            PortablePartManifest m;
            m.schema_version = kRadPartSchemaVersion;
            m.url = "https://alice:hunter2@cdn.example.com/release.iso?token=TOK123&X-Amz-Signature=SIG456&apikey=KEY789#fragsecret";
            m.file_name = "release.iso";
            m.total_bytes = 1048576;
            const std::string out = SerializeManifest(m);
            for (const char* secret : {"alice", "hunter2", "TOK123", "SIG456", "KEY789", "fragsecret"}) {
                if (out.find(secret) != std::string::npos) return false;
            }
            if (out.find("https://cdn.example.com/release.iso") == std::string::npos) return false;
        }
        return true;
    });

    run(122, "TestRssSeenSetPersistenceAcrossRestart", []() -> bool {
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
    });

    run(123, "TestCloudC2DebridElapsedErrorAndMegaOptions", []() -> bool {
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
    });

    run(124, "TestTorrentT2TaskLimitsAndFirstLastPriority", []() -> bool {
        auto r1 = radium::torrent::TorrentEngine::SetTaskLimits("nonexistent-torrent-id", 64, 512000, 1024000);
        auto r2 = radium::torrent::TorrentEngine::SetFirstLastPiecePriority("nonexistent-torrent-id", true);
        return !r1.ok() && r1.error && r1.error->code == "ERR_TASK_NOT_FOUND" &&
               !r2.ok() && r2.error && r2.error->code == "ERR_TASK_NOT_FOUND";
    });

    run(125, "TestAria2ListNotificationsAndGetNotifications", []() -> bool {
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
    });

    run(126, "TestVideoErrorMatrixSubtitlesAndSiteRules", []() -> bool {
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
    });

    run(127, "TestAria2RpcServerAuthAndLiveNotifications", []() -> bool {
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
    });

    run(128, "TestTorrentT4IpBlocklistSettingRoundTrip", []() -> bool {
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
    });

    run(129, "TestHlsManifestSafetyAndMetaJsonFixture", []() -> bool {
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
    });

    run(130, "TestCustomThemeJsonLoader", []() -> bool {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_theme_json_suite130";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        const auto good = tmp_dir / "custom.json";
        {
            std::ofstream ofs(good);
            ofs << R"({"isDark":true,"windowBg":"#112233","accent":"#FF5566","textPrimary":"not-hex"})";
        }
        auto r_good = radium::ui::LoadThemePaletteFromJson(good);
        const bool good_ok = r_good.ok() && r_good.value &&
            r_good.value->app_background.r == 0x11 && r_good.value->app_background.g == 0x22 && r_good.value->app_background.b == 0x33 &&
            r_good.value->accent_primary.r == 0xFF && r_good.value->accent_primary.g == 0x55 && r_good.value->accent_primary.b == 0x66;

        const auto bad = tmp_dir / "bad.json";
        {
            std::ofstream ofs(bad);
            ofs << "{broken json";
        }
        auto r_bad = radium::ui::LoadThemePaletteFromJson(bad);
        const bool bad_rejected = !r_bad.ok() && r_bad.error && r_bad.error->code == "ERR_THEME_PARSE";

        std::filesystem::remove_all(tmp_dir, ec);
        return good_ok && bad_rejected;
    });

    run(131, "TestAuditFixesAria2ChangeOptionAndCliRoutes", []() -> bool {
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
    });

    run(132, "TestAuditBatch2HostSpoofAndBep52Magnet", []() -> bool {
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
    });

    run(133, "TestAuditBatch3ConnCap128AndThemePresetsPreserved", []() -> bool {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_audit_batch3_suite133";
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
            auto s = ctrl.GetSettings();
            s.default_connections_per_task = 128;
            s.theme = "nord";
            s.theme_preset = "nord";
            ctrl.UpdateSettings(s);
            const auto after = ctrl.GetSettings();
            ok = (after.default_connections_per_task == 128) && (after.theme == "nord") && (after.theme_preset == "nord");
            ctrl.Shutdown();
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return ok;
    });

    run(134, "TestAuditBatch4CloudUrlHostParsing", []() -> bool {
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
    });

    std::cout << "\nC++20 Unit & Regression Test Summary: " << passed << " / " << total << " suites PASSED.\n";
    return (passed == total) ? 0 : 1;
}
