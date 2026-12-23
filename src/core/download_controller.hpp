// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Unified Download Controller, Queue Scheduler & Settings Service
// Combines ordinary HTTP/HTTPS downloads (Brisk engine) and HLS/DASH streams (N_m3u8DL-RE worker)
// into a single persistent queue and unified task model.
// Implements Phase 3, Phase 5, Phase 7, and Phase 8 requirements.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#include "archive/zip_preview.hpp"
#include "application/interfaces.hpp"
#include "core/features/feature_modules.hpp"
#include "brisk_engine/http_download_engine.hpp"
#include "brisk_engine/link_grabber.hpp"
#include "brisk_engine/relink_identity.hpp"
#include "common/types.hpp"
#include "core/duplicate_detector.hpp"
#include "crawler/site_grabber.hpp"
#include "engine_ftp/ftp_client.hpp"
#include "engine_stream/nm3u8dl_re_adapter.hpp"
#include "engine_stream/rtsp_mms_adapter.hpp"
#include "engine_stream/stream_prefetch_proxy.hpp"
#include "engine_torrent/torrent_creator.hpp"
#include "engine_torrent/torrent_engine.hpp"
#include "engine_torrent/torrent_parser.hpp"
#include "security/antivirus_scanner.hpp"
#include "storage/import_export.hpp"
#include "storage/sqlite_store.hpp"
#include "common/central_config.hpp"

namespace radium::torrent {
class TorrentWatchFolder;
}

namespace radium::core {
class RemoteControlFeatureModule;
class DebridFeatureModule;
struct DebridAccountStatus;
}

namespace radium {

// Sliding-window download quota ("Download no more than N MBytes every H hours")
class SlidingWindowQuota {
public:
    void Record(std::chrono::steady_clock::time_point now, const std::vector<std::pair<std::string, uint64_t>>& progress);
    uint64_t Used(std::chrono::steady_clock::time_point now, std::chrono::steady_clock::duration window);
    std::optional<bool> Check(std::chrono::steady_clock::time_point now, uint64_t limit_bytes, std::chrono::steady_clock::duration window);
    std::chrono::steady_clock::duration RoomIn(std::chrono::steady_clock::time_point now, uint64_t limit_bytes, std::chrono::steady_clock::duration window);

    bool blocked{false};
    std::vector<std::string> held_task_ids;

private:
    std::deque<std::pair<std::chrono::steady_clock::time_point, uint64_t>> m_samples;
    std::map<std::string, uint64_t> m_last_bytes;
};

struct ControllerConfig {
    std::filesystem::path state_db_path;
    std::filesystem::path default_download_dir;
    std::filesystem::path temp_root_dir;
    std::filesystem::path nm3u8dl_binary_path;
    std::filesystem::path ffmpeg_binary_path;
    uint32_t max_concurrent_tasks{radium::config::DefaultSettingsConfig::kMaxConcurrentTasks};
    uint64_t global_speed_limit_bps{radium::config::DefaultSettingsConfig::kSpeedLimitBps};
    bool allow_loopback{false};
    int stall_timeout_ms{radium::config::NetworkPoliciesConfig::kStallTimeoutMs};
    uint64_t min_split_bytes{radium::config::NetworkPoliciesConfig::kMinSplitBytes};
    torrent::TorrentMetadataSelectionCallback torrent_metadata_selection_callback;
    std::function<std::string()> local_time_override;
    std::function<Result<security::ScanReport>(const std::filesystem::path&)> av_scan_override;
    std::function<bool()> av_available_override;
    uint32_t torrent_cleanup_max_attempts{5};
    uint32_t torrent_cleanup_retry_delay_ms{250};
    uint32_t torrent_cleanup_initial_delay_ms{0};
    core::FeatureModuleConfig features;
};

struct TaskSummary {
    std::string task_id;
    TaskType task_type{TaskType::kHttpFile};
    TaskState state{TaskState::kQueued};
    PauseReason pause_reason{PauseReason::kNone};
    std::string category;
    std::string url;
    std::string page_url;
    std::string file_name;
    std::string save_dir;
    std::string status_detail;
    std::string error_code;
    std::string error_message;
    uint64_t total_bytes{0};
    uint64_t downloaded_bytes{0};
    uint64_t uploaded_bytes{0};
    uint64_t speed_bps{0};
    uint64_t upload_speed_bps{0};
    uint64_t speed_limit_bps{0};
    TaskPriority priority{TaskPriority::kNormal};
    int64_t created_at_ms{0};
    int64_t completed_at_ms{0};
    bool scheduled{false};
    bool range_supported{false};
    uint32_t total_segments{0};
    uint32_t completed_segments{0};
    double stream_percent{0.0};
    std::string schedule_time_local;
};

class DownloadController {
public:
    struct TaskNotification { std::string task_id; std::string file_name; bool success{false}; std::string message; };
    using TaskNotificationCallback = std::function<void(const TaskNotification&)>;
    explicit DownloadController(ControllerConfig cfg);
    ~DownloadController();

    Result<void> Initialize();
    void Shutdown();

    // Unified task creation (HTTP_FILE, STREAM_HLS, STREAM_DASH)
    // Automatically deduplicates active/queued tasks for the same URL unless force_duplicate=true.
    Result<TaskModel> AddTask(TaskModel task, bool start_immediately = true, bool force_duplicate = false);

    // Checks for duplicate tasks across 3 priority tiers: SAME_URL, SAME_NAME_AND_SIZE, SAME_ETAG (XDM pattern)
    core::DuplicateMatch CheckDuplicateTask(
        const std::string& url,
        const std::string& file_name = "",
        uint64_t file_size = 0,
        const std::string& etag = "",
        const std::string& exclude_task_id = "") const;

    // Checks for destination path conflict across existing tasks
    core::DuplicateMatch CheckDestinationConflict(
        const std::string& save_dir,
        const std::string& file_name,
        const std::string& exclude_task_id = "") const;

    enum class IncomingConflictKind {
        kNone = 0,
        kActiveOrQueuedSameDownload = 1,
        kCompletedInHistory = 2,
        kExistsOnDisk = 3,
        kReservedByAnotherTask = 4,
        kResumablePartialExists = 5
    };

    struct IncomingConflictReport {
        IncomingConflictKind kind{IncomingConflictKind::kNone};
        bool destination_exists_on_disk{false};
        bool destination_reserved_by_task{false};
        bool overwrite_allowed{true};
        std::string resolved_save_dir;
        std::string resolved_file_name;
        std::string target_path;
        std::optional<TaskModel> matched_task;
        std::vector<std::string> conflicting_torrent_files;

        bool has_conflict() const { return kind != IncomingConflictKind::kNone; }
    };

    // Pure, non-mutating preflight check for incoming downloads (distinguishes all 5 duplicate/conflict cases).
    IncomingConflictReport InspectIncomingDownload(
        const TaskModel& candidate,
        const std::string& exclude_task_id = "") const;

    // Pure, non-mutating preflight check for multi-file or single-file torrents.
    IncomingConflictReport InspectIncomingTorrent(
        const torrent::TorrentInfo& info,
        const std::string& save_dir,
        const std::string& exclude_task_id = "") const;

    // Finds a unique filename in save_dir that neither exists on disk nor is reserved by any active/paused task.
    std::string ResolveAvailableFileName(
        const std::string& save_dir,
        const std::string& file_name,
        const std::string& exclude_task_id = "") const;

    // Ingest an already completed/transferred file (e.g. from browser-generated Blob/Data transfer)
    // Moves staged file to final destination, runs AV scan, stores task in DB, and notifies UI.
    Result<TaskModel> IngestCompletedTask(TaskModel task, const std::filesystem::path& staged_file_path);

    // Batch add links (from browser text selection FR-010)
    Result<std::vector<TaskModel>> AddBatchTasks(
        const std::vector<std::string>& urls,
        const std::string& page_url,
        const std::map<std::string, std::string>& headers,
        const std::map<std::string, std::string>& auth_headers);

    // Probe a streaming manifest (HLS/DASH) and return available tracks (FR-019)
    Result<stream::StreamProbeResult> ProbeStream(
        const std::string& manifest_url,
        const std::map<std::string, std::string>& headers,
        const std::map<std::string, std::string>& auth_headers,
        const std::string& cached_manifest_body = "");

    // Unambiguous Task Lifecycle Controls (Phase 3):
    // - StartTask: Starts a Paused, Queued, or Scheduled task immediately
    // - PauseTask: Pauses an active or queued transfer while preserving .part / cached segments
    // - ResumeTask: Resumes a Paused transfer from saved byte/segment offsets
    // - RetryTask: Retries a Failed or Canceled transfer (increments retry_count, resets corrupted state if needed)
    // - CancelTask: Stops transfer, deletes .part/temp files, wipes credentials, marks CANCELED (never deletes completed files)
    // - RemoveTask: Removes task from queue & DB; only deletes completed output file on disk if delete_file == true
    // - ClearCompletedHistory: Removes all COMPLETED and CANCELED tasks from list & DB while keeping all files on disk
    Result<void> StartTask(const std::string& task_id);
    Result<void> PauseTask(const std::string& task_id);
    Result<void> ResumeTask(const std::string& task_id);
    Result<void> CancelTask(const std::string& task_id, bool wait_for_exit = true);
    Result<void> RetryTask(const std::string& task_id);
    Result<void> RemoveTask(const std::string& task_id, bool delete_file = false);
    Result<void> UpdateTask(const TaskModel& task);
    Result<int> ClearCompletedHistory();

    void PauseAllTasks();
    void ResumeAllTasks();
    void StartAllTasks();

    // Refresh expired signed download URL while preserving existing partial bytes (FR-006)
    Result<void> RefreshTaskUrl(
        const std::string& task_id,
        const std::string& new_url,
        const std::map<std::string, std::string>& new_headers = {},
        const std::map<std::string, std::string>& new_auth_headers = {});

    // Automatic expired-URL freshlink matching
    static std::string ExtractRegistrableDomain(const std::string& url);
    static bool IsExpiringSiteUrl(const std::string& url);
    std::optional<TaskModel> TryMatchFreshLink(const TaskModel& offer);
    Result<bool> TryAutoRefreshExpiredUrl(const std::string& task_id,
                                          std::string_view origin_html_override = {},
                                          const std::optional<brisk::relink::ResourceIdentity>& candidate_identity_override = std::nullopt);

    // Queue & bandwidth controls (FR-024, FR-025)
    void SetMaxConcurrentTasks(uint32_t max_tasks);
    uint32_t GetMaxConcurrentTasks() const;
    void SetGlobalSpeedLimit(uint64_t bps);
    uint64_t GetGlobalSpeedLimit() const;

    // Task-Specific Bandwidth Limiting (Phase 2 Feature A)
    Result<void> SetTaskSpeedLimit(const std::string& task_id, uint64_t bps);
    uint64_t GetTaskSpeedLimit(const std::string& task_id) const;

    // Task Priority Scheduling & Bandwidth Weighting (High / Normal / Low)
    Result<void> SetTaskPriority(const std::string& task_id, TaskPriority priority);
    TaskPriority GetTaskPriority(const std::string& task_id) const;

    // Alternate URLs / Mirrors (Phase 2 Feature B)
    Result<void> AddAlternateUrl(const std::string& task_id, const std::string& alt_url);
    std::vector<std::string> GetAlternateUrls(const std::string& task_id) const;

    // Task & Queue Scheduling (Phase 2 Feature D)
    Result<void> SetTaskSchedule(const std::string& task_id, const std::string& start_time_local, const std::string& stop_time_local);

    // Dynamic Categorization & Save Destinations (Phase 2 Feature E)
    std::string DetermineCategory(const std::string& filename, const std::string& url = "") const;
    std::filesystem::path ResolveCategorySaveDir(const std::string& category, const std::string& url = "") const;

    // Persistent Application Settings (Phase 3 & Phase 10)
    AppSettings GetSettings() const;
    Result<void> UpdateSettings(const AppSettings& settings);
    Result<AppSettings> RestoreDefaultSettings();
    Result<void> RememberDownloadDirectory(const std::string& directory);
    void SetTaskNotificationCallback(TaskNotificationCallback callback);

    // Persistent Browser Extension Onboarding & Installation State (stored independently of AppSettings)
    struct ExtensionOnboardingState {
        bool completed{false};
        std::string action;
        std::string installed_version;
        std::string installed_commit;
        std::string install_dir;
    };
    ExtensionOnboardingState GetExtensionOnboardingState() const;
    bool ShouldShowExtensionOnboarding() const;
    Result<void> MarkExtensionOnboardingDisplayed(const std::string& action);
    Result<void> RecordInstalledExtension(
        const std::string& version,
        const std::string& commit_sha,
        const std::string& install_dir);

    const ControllerConfig& GetConfig() const { return m_cfg; }
    const application::FeatureRegistry& GetFeatureRegistry() const noexcept { return m_features; }
    // Installs the UI-side selector used when a magnet link obtains multi-file metadata.
    // A null callback preserves the non-interactive/default-all behavior for headless clients.
    void SetTorrentMetadataSelectionCallback(torrent::TorrentMetadataSelectionCallback callback);
    bool AreWorkersAvailable() const;

    // Sleep / wake & network change recovery (Phase 8)
    void OnSystemSuspend();
    void OnSystemResume();

    // Advanced BitTorrent Capabilities (Creator, Swarm Inspector, Sequential Mode)
    Result<std::vector<uint8_t>> CreateTorrent(
        const std::filesystem::path& source_path,
        const torrent::TorrentCreatorOptions& options = torrent::TorrentCreatorOptions{});

    Result<void> CreateTorrentFile(
        const std::filesystem::path& source_path,
        const std::filesystem::path& output_torrent_path,
        const torrent::TorrentCreatorOptions& options = torrent::TorrentCreatorOptions{});

    Result<void> AddTrackersToTask(const std::string& task_id, const std::vector<std::string>& new_trackers);
    Result<void> AddWebSeedsToTask(const std::string& task_id, const std::vector<std::string>& web_seeds);
    Result<torrent::TorrentSwarmDetails> GetTorrentSwarmDetails(const std::string& task_id);
    Result<void> SetTorrentSequentialMode(const std::string& task_id, bool enable);

    // Torrent Watch-Folder, RSS Feed Auto-Import & Container Trimming
    void ConfigureTorrentWatchFolder(const std::filesystem::path& watch_dir);
    Result<int> ImportRssTorrentFeed(const std::string& xml_body, const std::string& filter_regex = "", bool auto_start = true);
    static std::vector<std::string> BuildTrimmedStreamCommand(
        const std::string& input_url,
        const std::filesystem::path& output_path,
        double start_sec,
        double end_sec);

    std::vector<TaskModel> ListTasks() const;
    std::vector<TaskModel> ListActiveTasks() const;
    std::vector<TaskSummary> ListTaskSummaries() const;
    uint64_t MetadataGeneration() const noexcept { return m_metadata_gen.load(std::memory_order_acquire); }
    uint64_t ProgressGeneration() const noexcept { return m_progress_gen.load(std::memory_order_acquire); }
    std::optional<TaskModel> GetTask(const std::string& task_id) const;
    bool HasActiveTasks() const;
    size_t GetTaskCount() const;

    // Multi-Queue Management (Phase 3 & Advanced Scheduler)
    Result<void> UpsertQueue(const QueueConfig& queue);
    std::vector<QueueConfig> ListQueues();
    Result<void> MoveTaskToQueue(const std::string& task_id, const std::string& new_queue_id);

    // Site Grabber & Crawler
    Result<std::vector<crawler::GrabbedItem>> CrawlSite(
        const crawler::SiteGrabberConfig& cfg,
        std::atomic<bool>& cancel_requested,
        crawler::GrabbedItemCallback on_item_found = nullptr);

    // Post-Download Antivirus Scan
    Result<security::ScanReport> ScanTaskFile(const std::string& task_id);

    // ZIP Archive Preview
    Result<archive::ZipArchiveSummary> PreviewZipArchive(const std::filesystem::path& zip_path);

    // Import / Export
    Result<std::string> ExportTasksData(storage::ExportFormat format, bool include_credentials = false);
    Result<int> ImportTasksData(const std::string& data, storage::ExportFormat format);

    // Waits until a specific task reaches a terminal/paused state (useful for CLI & integration tests)
    Result<TaskModel> WaitForTaskCompletion(const std::string& task_id, int timeout_ms = 30000);

    // Post-completion torrent leftover cleanup (removes 0-byte extensionless ADS-created phantoms)
    enum class LeftoverCleanupOutcome {
        kRemoved = 0,
        kNotFound = 1,
        kSkipped = 2,
        kRetryableError = 3,
        kPermanentError = 4
    };

    static bool IsTorrentLeftoverZoneIdentifier(std::string_view ads_content, const TaskModel& task);
    void ScheduleTorrentLeftoverCleanup(const std::string& task_id, uint32_t delay_ms = 0);
    LeftoverCleanupOutcome ProcessTorrentLeftoverCleanup(const std::string& task_id, std::string* out_reason = nullptr);
    bool IsTorrentLeftoverCleanupIdle() const;

    // Speculative background download transactions for intercepted browser offers
    enum class SpeculativeTxState {
        kReceived = 0,
        kPreflighting = 1,
        kConflictRejected = 2,
        kPrefetching = 3,
        kWaitingForUser = 4,
        kAccepted = 5,
        kCancelled = 6,
        kCompleted = 7
    };

    struct SpeculativeTxMetrics {
        int64_t t2_ipc_recv_us{0};
        int64_t t3_tx_created_us{0};
        int64_t t4_bg_queued_us{0};
        int64_t t5_dest_check_queued_us{0};
        int64_t t6_http_init_us{0};
        int64_t t7_first_byte_us{0};
        int64_t t8_dest_check_done_us{0};
        int64_t t9_dialog_visible_us{0};
        int64_t t10_user_download_us{0};
        int64_t t11_progress_visible_us{0};
        int64_t t12_user_cancel_us{0};
        int64_t t13_bg_stopped_us{0};
        uint64_t bytes_before_decision{0};
    };

    using SpeculativeDecisionCallback = std::function<void(
        const std::string& tx_id,
        const TaskModel& draft,
        const IncomingConflictReport& conflict)>;

    Result<std::string> BeginSpeculativeOffer(
        TaskModel draft_task,
        SpeculativeDecisionCallback on_decision,
        int64_t ipc_recv_qpc_us = 0);

    std::optional<TaskModel> GetSpeculativeSnapshot(const std::string& tx_id) const;
    std::optional<SpeculativeTxMetrics> GetSpeculativeMetrics(const std::string& tx_id) const;
    void RecordSpeculativeDialogVisible(const std::string& tx_id);

    Result<TaskModel> AcceptSpeculativeTransaction(
        const std::string& tx_id,
        const std::string& final_filename,
        const std::string& final_save_dir,
        bool start_immediately,
        bool scheduled,
        const std::string& schedule_time_local,
        ConflictPolicy conflict_policy);

    Result<void> CancelSpeculativeTransaction(const std::string& tx_id);

    // Preview while downloading (loopback range-prefetch proxy) & Link Grabber classification
    std::string GetPreviewUrl(const std::string& task_id);
    void StopPreviewServer();
    Result<void> ClearLearnedHostPolicies();
    Result<std::string> GenerateRemotePairingCode();
    bool IsRemoteControlRunning() const noexcept;
    struct PersistedPairedDevice {
        std::string token;
        std::string name;
        int64_t paired_at_epoch_s{0};
    };
    Result<void> PersistPairedDevice(const std::string& name, const std::string& raw_token, int64_t paired_at_epoch_s);
    std::vector<PersistedPairedDevice> LoadPersistedPairedDevices() const;
    Result<void> DeletePairedDeviceById(const std::string& device_id);
    bool ValidateRemoteToken(const std::string& token) const;
    Result<std::string> TestDebridConnection();
    std::optional<core::DebridAccountStatus> GetLastDebridAccountStatus() const;
    Result<void> RetryDebridResolution(const std::string& task_id);
    std::optional<std::string> FindWaitingTaskForClipboardUrl(std::string_view clipboard_url) const;
    brisk::relink::IdentityCheckResult VerifyRelinkIdentity(
        const std::string& task_id,
        const brisk::relink::ResourceIdentity& candidate) const;
    Result<size_t> VerifyAndRepairTask(
        const std::string& task_id,
        const std::vector<std::pair<uint64_t, uint64_t>>& damaged_ranges);
    Result<size_t> AutoVerifyAndRepairTask(
        const std::string& task_id,
        const std::vector<std::string>& expected_block_sha256s,
        uint64_t block_size,
        std::atomic<bool>& cancel_flag,
        uint64_t& bytes_repaired_out);
    void SetDebridMockResolver(std::function<Result<std::string>(const std::string&, std::atomic<bool>&)> fn);
    void SetDebridMockAccountVerifier(std::function<Result<core::DebridAccountStatus>(std::atomic<bool>&)> fn);
    static std::vector<brisk::grabber::GrabbedLink> ClassifyUrlsForGrabber(const std::string& text, size_t max_links = 5000);

private:
    struct ActiveTaskControl {
        std::atomic<bool> pause_requested{false};
        std::atomic<bool> cancel_requested{false};
        std::atomic<uint64_t> task_speed_limit_bps{0};
        std::atomic<int> task_priority{static_cast<int>(TaskPriority::kNormal)};
        std::atomic<uint64_t> priority_speed_limit_bps{0};
        std::thread worker_thread;
        std::atomic<bool> finished{false};
    };

    struct SpeculativeTransaction {
        std::string tx_id;
        TaskModel draft_task;
        std::shared_ptr<ActiveTaskControl> ctrl{std::make_shared<ActiveTaskControl>()};
        mutable std::mutex mu;
        std::condition_variable cv;
        SpeculativeTxState state{SpeculativeTxState::kReceived};
        bool speculative_eligible{false};
        bool accepted{false};
        bool registered_in_tasks{false};
        bool cancelled{false};
        bool engine_finished{false};
        bool engine_succeeded{false};
        bool dest_check_done{false};
        std::filesystem::path staging_dir;
        std::filesystem::path final_path;
        std::optional<Error> engine_error;
        IncomingConflictReport conflict_report;
        SpeculativeTxMetrics metrics;
        std::thread bg_thread;
        std::thread dest_thread;
    };

    size_t CountActiveSlotsLocked() const;
    void ProcessQueueLocked();
    void RebalanceActivePrioritiesLocked();
    void ScheduleLoop();
    void RunTaskWorker(std::string task_id, std::shared_ptr<ActiveTaskControl> ctrl);
    bool PreflightConflictCheck(TaskModel& local_task, bool is_youtube_task);
    void ExecuteMegaTask(const std::string& task_id, TaskModel& local_task, const std::shared_ptr<ActiveTaskControl>& ctrl);
    void ExecuteFtpTask(const std::string& task_id, TaskModel& local_task, const std::shared_ptr<ActiveTaskControl>& ctrl);
    void ExecuteTorrentTask(const std::string& task_id, TaskModel& local_task, const std::shared_ptr<ActiveTaskControl>& ctrl);
    void ExecuteRtspTask(const std::string& task_id, TaskModel& local_task, const std::shared_ptr<ActiveTaskControl>& ctrl);
    void ExecuteHttpTask(const std::string& task_id, TaskModel& local_task, const std::shared_ptr<ActiveTaskControl>& ctrl, int stall_timeout_ms, uint64_t min_split_bytes);
    void ExecuteStreamOrYouTubeTask(const std::string& task_id, TaskModel& local_task, const std::string& task_type_str, const std::shared_ptr<ActiveTaskControl>& ctrl);
    void FinalizeTaskOutcome(const std::string& task_id, TaskModel& local_task, const std::shared_ptr<ActiveTaskControl>& ctrl);
    void FinalizeAndScanCompletedTask(const std::string& task_id, TaskModel& local_task);
    static std::string DetermineCategoryImpl(const AppSettings& settings, const std::string& filename, const std::string& url);
    static std::filesystem::path ResolveCategorySaveDirImpl(const AppSettings& settings, const std::filesystem::path& default_dir, const std::string& category, const std::string& url);
    void LoadPersistedSettingsLocked();
    Result<void> SaveSettingsLocked();
    brisk::EngineConfig BuildHttpEngineConfig(const TaskModel& task, int stall_timeout_ms, uint64_t min_split_bytes) const;
    void PersistLoop();
    void FlushDirtyProgressOnce();

    struct TorrentCleanupJob {
        std::string task_id;
        uint32_t attempt{0};
        std::chrono::steady_clock::time_point not_before;
    };
    void TorrentCleanupLoop();

    ControllerConfig m_cfg;
    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_stopping{false};

    SqliteStore m_store;
    std::map<std::string, TaskModel> m_tasks;
    std::set<std::string> m_deleted_tasks;
    std::unordered_set<std::string> m_dirty_progress_ids;
    std::atomic<uint64_t> m_metadata_gen{1};
    std::atomic<uint64_t> m_progress_gen{1};
    std::map<std::string, std::shared_ptr<ActiveTaskControl>> m_active;
    std::map<std::string, std::shared_ptr<SpeculativeTransaction>> m_pending_txs;
    std::atomic<uint32_t> m_max_concurrent{3};
    std::atomic<uint64_t> m_global_speed_limit_bps{0};
    std::shared_ptr<brisk::TokenBucketLimiter> m_global_limiter{std::make_shared<brisk::TokenBucketLimiter>()};
    AppSettings m_settings;
    TaskNotificationCallback m_task_notification_callback;
    std::set<std::string> m_notified_task_ids;
    std::thread m_scheduler_thread;
    std::condition_variable m_persist_cv;
    std::thread m_persist_thread;
    mutable std::mutex m_cleanup_mu;
    std::condition_variable m_cleanup_cv;
    std::vector<TorrentCleanupJob> m_cleanup_queue;
    bool m_cleanup_stopping{false};
    bool m_cleanup_in_flight{false};
    std::thread m_cleanup_thread;
    SlidingWindowQuota m_quota;
    application::FeatureRegistry m_features;
    core::RemoteControlFeatureModule* m_remote_module{nullptr};
    core::DebridFeatureModule* m_debrid_module{nullptr};
    struct DebridResolveJob {
        std::string task_id;
        std::shared_ptr<std::atomic<bool>> cancel_flag;
        std::shared_ptr<std::atomic<bool>> done;
        std::thread thread;
    };
    std::vector<DebridResolveJob> m_debrid_jobs;
    std::map<std::string, int64_t> m_auto_refresh_last_ms;
    std::map<std::string, uint32_t> m_auto_refresh_attempts;
    std::optional<core::DebridAccountStatus> m_last_debrid_status;
    void StartDebridResolveJob(std::string task_id, std::string raw_url, bool is_magnet, bool auto_start, std::string prov);
    void ReapCompletedDebridJobs();
    void CancelPendingDebridLocked(const std::string& task_id);
    void CancelAndJoinAllDebridJobs();
    void SyncFeatureModulesFromSettings();
    std::unique_ptr<torrent::TorrentWatchFolder> m_watch_folder;
    std::unique_ptr<engine_stream::StreamPrefetchHttpServer> m_preview_server;
    mutable std::atomic<bool> m_workers_available_cached{false};
    mutable std::atomic<int64_t> m_workers_checked_ms{0};
};

} // namespace radium
