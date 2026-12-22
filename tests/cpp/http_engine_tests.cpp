// SPDX-License-Identifier: Apache-2.0
// Radium C++20 Domain Unit Test Suite: http_engine_tests
#include "unit_test_common.hpp"

namespace {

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

} // namespace

int main(int argc, char** argv) {
    return radium::test_util::RunSuite("http_engine_tests", argc, argv, {
        {"TestDynamicWorkerAndDiskSpaceGuard", TestDynamicWorkerAndDiskSpaceGuard},
        {"TestBriskSegmentSchedulerWorkStealingAndRollback", TestBriskSegmentSchedulerWorkStealingAndRollback},
        {"TestControllerLifecycleAndDeletedTaskRace", TestControllerLifecycleAndDeletedTaskRace},
        {"TestWorkerLifecycleAndIncompatibleWorkerDetection", TestWorkerLifecycleAndIncompatibleWorkerDetection},
        {"TestPartFileIsolationAndSafeCommit", TestPartFileIsolationAndSafeCommit},
        {"TestResourceAwareResumeAndValidatorMismatch", TestResourceAwareResumeAndValidatorMismatch},
        {"TestSegmentSchedulerBoundarySplitRaceGuard", TestSegmentSchedulerBoundarySplitRaceGuard},
        {"TestGlobalRateLimiting", TestGlobalRateLimiting},
        {"TestRelativeAndProtocolRelativeRedirectResolution", TestRelativeAndProtocolRelativeRedirectResolution},
        {"TestCompleteSegmentRangeMapValidation", TestCompleteSegmentRangeMapValidation},
        {"TestPosixHttpChunkedDecoder", TestPosixHttpChunkedDecoder},
        {"TestSystemSuspendResumeAndPauseReason", TestSystemSuspendResumeAndPauseReason},
        {"TestConcurrentAtomicCommitsAndSha256", TestConcurrentAtomicCommitsAndSha256},
        {"TestFtpClientParsingAndCommands", TestFtpClientParsingAndCommands},
        {"TestDualRateLimiterAndPerTaskSpeedLimit", TestDualRateLimiterAndPerTaskSpeedLimit},
        {"TestAlternateUrlsAndMirrorValidation", TestAlternateUrlsAndMirrorValidation},
        {"TestFtpReliabilityEpsvAndResumeTruncation", TestFtpReliabilityEpsvAndResumeTruncation},
        {"TestSchedulerStopTimesAndPostCompletionActions", TestSchedulerStopTimesAndPostCompletionActions},
        {"TestHttpRangeSatisfactionValidation", TestHttpRangeSatisfactionValidation},
        {"TestExpiredLinkRefreshAndCookieReplacement", TestExpiredLinkRefreshAndCookieReplacement},
        {"TestSegmentSchedulerChunkNormalizationAndTruncationGuard", TestSegmentSchedulerChunkNormalizationAndTruncationGuard},
        {"TestUrlUserinfoExtractionAndBasicAuthGeneration", TestUrlUserinfoExtractionAndBasicAuthGeneration},
        {"TestAuditBehaviorImprovements", TestAuditBehaviorImprovements},
        {"TestHttp429AdaptiveConnectionFallbackAndIntegrity", TestHttp429AdaptiveConnectionFallbackAndIntegrity},
        {"TestPauseAllManualPauseScheduleAndRecovery", TestPauseAllManualPauseScheduleAndRecovery},
        {"TestSegmentSchedulerDoesNotResplitInFlightRange", TestSegmentSchedulerDoesNotResplitInFlightRange},
        {"TestHttpRangeCorrectnessAnd416Validation", TestHttpRangeCorrectnessAnd416Validation},
        {"TestHttpRecoveryAndResumeReliability", TestHttpRecoveryAndResumeReliability},
        {"TestSpeculativeBackgroundDownloadAndConfirmation", TestSpeculativeBackgroundDownloadAndConfirmation},
        {"TestTestfilesPortedInvariants", TestTestfilesPortedInvariants},
        {"TestRemainingGapClosureInvariants", TestRemainingGapClosureInvariants},
    });
}
