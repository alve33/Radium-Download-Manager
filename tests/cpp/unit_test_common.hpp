// SPDX-License-Identifier: Apache-2.0
// Shared test preamble for split C++20 domain unit test suites.
#pragma once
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
#include "engine_torrent/torrent_engine.hpp"
#include "engine_torrent/torrent_rss_filter.hpp"
#include "engine_torrent/torrent_parser.hpp"
#include <array>
#include <utility>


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


#include <functional>
#include <utility>

namespace radium::test_util {
inline int RunSuite(const char* suite_name, int argc, char** argv,
                    const std::vector<std::pair<const char*, std::function<bool()>>>& tests) {
    std::string filter;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--filter" && i + 1 < argc) {
            filter = argv[++i];
        } else if (arg.rfind("--filter=", 0) == 0) {
            filter = arg.substr(9);
        }
    }
    int passed = 0;
    int total = 0;
    for (size_t idx = 0; idx < tests.size(); ++idx) {
        const auto& [name, fn] = tests[idx];
        if (!filter.empty() && std::string(name).find(filter) == std::string::npos) {
            continue;
        }
        ++total;
        std::cout << "[" << (idx + 1) << "/" << tests.size() << "] Running " << name << "..." << std::endl;
        if (fn()) {
            std::cout << "  -> PASS" << std::endl;
            ++passed;
        }
    }
    std::cout << "\n" << suite_name << " Summary: " << passed << " / " << total << " suites PASSED.\n";
    return (passed == total) ? 0 : 1;
}
} // namespace radium::test_util
