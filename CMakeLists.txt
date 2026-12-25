# SPDX-License-Identifier: Apache-2.0
# Radium Download Manager — Native C++20 / Win32 Build Orchestration
cmake_minimum_required(VERSION 3.24)
# Read authoritative VERSION file
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" RADIUM_AUTHORITATIVE_VERSION)
string(STRIP "${RADIUM_AUTHORITATIVE_VERSION}" RADIUM_AUTHORITATIVE_VERSION)
if(NOT RADIUM_AUTHORITATIVE_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+")
    message(FATAL_ERROR "Authoritative VERSION file is missing or invalid: '${RADIUM_AUTHORITATIVE_VERSION}'")
endif()

# Verify generated files are synchronized with VERSION (never mutate tracked files at configure time)
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_FOUND)
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_config.py" --check
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        RESULT_VARIABLE GEN_RESULT
    )
    if(NOT GEN_RESULT EQUAL 0)
        message(FATAL_ERROR "Generated configuration files are out of sync with VERSION. Run 'python scripts/generate_config.py' to update them.")
    endif()
endif()

project(Radium VERSION ${RADIUM_AUTHORITATIVE_VERSION} LANGUAGES C CXX)

# Locate vcpkg-installed dependencies (e.g. libtorrent-rasterbar) when available
if(EXISTS "${CMAKE_BINARY_DIR}/vcpkg_installed/x64-windows-static-md")
    list(APPEND CMAKE_PREFIX_PATH "${CMAKE_BINARY_DIR}/vcpkg_installed/x64-windows-static-md")
endif()
find_package(LibtorrentRasterbar CONFIG REQUIRED)
if(NOT ZLIB_LIBRARY)
  find_library(ZLIB_LIBRARY NAMES zlib libzs)
endif()
find_package(CURL CONFIG REQUIRED)
add_compile_definitions(
    RADIUM_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    RADIUM_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    RADIUM_VERSION_PATCH=${PROJECT_VERSION_PATCH}
    RADIUM_VERSION_STRING="${PROJECT_VERSION}"
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)

if(MSVC)
    enable_language(RC)
    add_compile_options(/W4 /WX /permissive- /utf-8 /EHsc /wd4996 /D_CRT_SECURE_NO_WARNINGS /MP /Gw /Gy /guard:cf)
    add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
    add_link_options(
        /DYNAMICBASE
        /HIGHENTROPYVA
        /NXCOMPAT
        /guard:cf
        "$<$<CONFIG:Release>:/OPT:REF>"
        "$<$<CONFIG:Release>:/OPT:ICF>"
    )
    if(NOT CMAKE_GENERATOR_PLATFORM MATCHES "ARM64" AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64|aarch64|ARM")
        add_link_options(/CETCOMPAT)
    endif()
else()
    add_compile_options(-Wall -Wextra -Werror -pthread)
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src)

# SQLite 3 Amalgamation
add_library(sqlite3 STATIC src/third_party/sqlite3/sqlite3.c)
target_include_directories(sqlite3 PUBLIC src/third_party/sqlite3)
if(MSVC)
    target_compile_definitions(sqlite3 PRIVATE SQLITE_ENABLE_WAL=1 SQLITE_ENABLE_COLUMN_METADATA=1 _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sqlite3 PRIVATE /W3 /wd4100 /wd4127 /wd4244 /wd4701 /wd4706)
else()
    target_compile_definitions(sqlite3 PRIVATE SQLITE_ENABLE_WAL=1 SQLITE_ENABLE_COLUMN_METADATA=1)
    target_compile_options(sqlite3 PRIVATE -w)
endif()

set(RADIUM_RC_SOURCES "")
if(WIN32 AND MSVC)
    set(RADIUM_RC_SOURCES src/app/radium.rc)
endif()

# Isolated MEGA Download Module
add_subdirectory(src/mega)

# ==============================================================================
# Modular Layered Libraries (Domain -> Common/Storage/Platform/Engines -> App -> IPC -> UI)
# ==============================================================================

add_library(radium_domain STATIC
    src/domain/validation.cpp
)
target_include_directories(radium_domain PUBLIC src)

add_library(radium_common STATIC
    src/common/path_sanitizer.cpp
    src/common/logger.cpp
    src/common/crypto_utils.cpp
)
target_include_directories(radium_common PUBLIC src)
target_link_libraries(radium_common PUBLIC radium_domain)
if(WIN32 AND MSVC)
    target_link_libraries(radium_common PUBLIC crypt32 bcrypt)
endif()

add_library(radium_storage STATIC
    src/storage/sqlite_store.cpp
    src/storage/import_export.cpp
)
target_include_directories(radium_storage PUBLIC src)
target_link_libraries(radium_storage PUBLIC radium_common PRIVATE sqlite3)

add_library(radium_platform_win STATIC
    src/platform/windows_integrations.cpp
    src/platform/windows/crash_handler.cpp
    src/security/antivirus_scanner.cpp
    src/security/binary_verifier.cpp
)
target_include_directories(radium_platform_win PUBLIC src)
target_link_libraries(radium_platform_win PUBLIC radium_common)
if(WIN32 AND MSVC)
    target_link_libraries(radium_platform_win PUBLIC shell32 ole32 advapi32 wintrust)
endif()

add_library(radium_engines STATIC
    src/archive/zip_preview.cpp
    src/archive/zip_selective_extract.cpp
    src/archive/external_archive_extractor.cpp
    src/crawler/site_grabber.cpp
    src/engine_ftp/ftp_client.cpp
    src/engine_torrent/torrent_creator.cpp
    src/engine_torrent/torrent_parser.cpp
    src/engine_torrent/torrent_engine.cpp
    src/engine_torrent/torrent_watch_folder.cpp
    src/engine_stream/container_trim.cpp
    src/engine_stream/rtsp_mms_adapter.cpp
    src/engine_stream/stream_prefetch_proxy.cpp
    src/brisk_engine/segment_scheduler.cpp
    src/brisk_engine/async_part_writer.cpp
    src/brisk_engine/http_client.cpp
    src/brisk_engine/mirror_pool.cpp
    src/brisk_engine/network_route_policy.cpp
    src/brisk_engine/range_repair.cpp
    src/brisk_engine/site_handlers.cpp
    src/brisk_engine/http_download_engine.cpp
    src/brisk_engine/segment_planner.cpp
    src/engine_stream/manifest_safety.cpp
    src/engine_stream/nm3u8dl_command_builder.cpp
    src/engine_stream/nm3u8dl_progress_parser.cpp
    src/engine_stream/nm3u8dl_re_adapter.cpp
    src/engine_stream/format_selector.cpp
    src/engine_stream/video_extractor.cpp
    src/packs/specialized_packs.cpp
    src/remote/aria2_notify.cpp
    src/remote/remote_control.cpp
)
target_include_directories(radium_engines PUBLIC src third_party)
target_link_libraries(radium_engines PUBLIC radium_common radium_mega radium_platform_win PRIVATE LibtorrentRasterbar::torrent-rasterbar CURL::libcurl)
target_compile_definitions(radium_engines PUBLIC RADIUM_HAS_LIBTORRENT=1 RADIUM_HAS_LIBCURL=1)
if(ZLIB_LIBRARY)
    if(TARGET ZLIB::ZLIB)
        target_link_libraries(radium_engines PRIVATE ZLIB::ZLIB)
    else()
        target_link_libraries(radium_engines PRIVATE ${ZLIB_LIBRARY})
    endif()
    target_include_directories(radium_engines PRIVATE "${CMAKE_BINARY_DIR}/vcpkg_installed/x64-windows-static-md/include")
    target_compile_definitions(radium_engines PRIVATE RADIUM_HAS_ZLIB=1)
endif()
if(WIN32 AND MSVC)
    target_link_libraries(radium_engines PUBLIC winhttp ws2_32)
endif()

add_library(radium_application STATIC
    src/core/detail/controller_helpers.cpp
    src/core/persistence/persistence_coordinator.cpp
    src/core/downloads/category_conflict_service.cpp
    src/core/scheduling/scheduler.cpp
    src/core/workers/task_worker_executor.cpp
    src/core/downloads/speculative_offer_coordinator.cpp
    src/core/features/feature_modules.cpp
    src/core/download_controller.cpp
    src/core/update_manager.cpp
    src/core/extension_installer.cpp
)
target_include_directories(radium_application PUBLIC src)
target_link_libraries(radium_application PUBLIC radium_domain radium_common radium_storage radium_platform_win radium_engines)

add_library(radium_ipc STATIC
    src/ipc/ipc_server.cpp
)
target_include_directories(radium_ipc PUBLIC src)
target_link_libraries(radium_ipc PUBLIC radium_application)

add_library(radium_ui STATIC
    src/ui/startup_log_dialog.cpp
    src/ui/extension_setup_dialog.cpp
    src/ui/diagnostics_bundle.cpp
    src/ui/localization.cpp
    src/ui/design/win32_theme_helpers.cpp
    src/ui/layout/desktop_layout_engine.cpp
    src/ui/views/settings_center_model.cpp
    src/ui/views/desktop_actions_controller.cpp
    src/ui/controls/custom_controls.cpp
    src/ui/application/win32_window_context.cpp
    src/ui/application/context_menu_handler.cpp
    src/ui/rendering/icon_renderer.cpp
    src/ui/rendering/paint_manager.cpp
    src/ui/dialogs/common_dialogs.cpp
    src/ui/dialogs/new_download_dialog.cpp
    src/ui/dialogs/add_torrent_dialog.cpp
    src/ui/win32_main_window.cpp
)
target_include_directories(radium_ui PUBLIC src)
target_link_libraries(radium_ui PUBLIC radium_application radium_ipc)
if(WIN32 AND MSVC)
    target_link_libraries(radium_ui PUBLIC comctl32 user32 gdi32 gdiplus dwmapi msimg32 ole32 oleacc winmm dbghelp)
endif()

add_library(radium_headless_core INTERFACE)
target_link_libraries(radium_headless_core INTERFACE radium_ipc radium_application radium_engines radium_storage radium_platform_win radium_common radium_domain)

add_library(radium_desktop_core INTERFACE)
target_link_libraries(radium_desktop_core INTERFACE radium_ui radium_headless_core)

# Primary Radium Targets
add_executable(radium src/app/main.cpp ${RADIUM_RC_SOURCES})
target_link_libraries(radium PRIVATE radium_desktop_core)
add_executable(radium-cli src/app/cli_main.cpp ${RADIUM_RC_SOURCES})
target_link_libraries(radium-cli PRIVATE radium_headless_core)
add_executable(radium-nmh src/nmh/main.cpp ${RADIUM_RC_SOURCES})
add_executable(radium_http_engine_tests tests/cpp/http_engine_tests.cpp)
target_link_libraries(radium_http_engine_tests PRIVATE radium_headless_core)
add_executable(radium_stream_engine_tests tests/cpp/stream_engine_tests.cpp)
target_link_libraries(radium_stream_engine_tests PRIVATE radium_headless_core)
add_executable(radium_torrent_engine_tests tests/cpp/torrent_engine_tests.cpp)
target_link_libraries(radium_torrent_engine_tests PRIVATE radium_headless_core)
add_executable(radium_ipc_tests tests/cpp/ipc_tests.cpp)
target_link_libraries(radium_ipc_tests PRIVATE radium_headless_core)
add_executable(radium_storage_tests tests/cpp/storage_tests.cpp)
target_link_libraries(radium_storage_tests PRIVATE radium_headless_core)
add_executable(radium_ui_model_tests tests/cpp/ui_model_tests.cpp)
target_link_libraries(radium_ui_model_tests PRIVATE radium_desktop_core)
add_executable(radium_core_tests tests/unit/core_unit_tests.cpp)
target_link_libraries(radium_core_tests PRIVATE radium_desktop_core)
add_executable(radium_mega_tests tests/unit/mega_unit_tests.cpp)
target_link_libraries(radium_mega_tests PRIVATE radium_headless_core)
add_executable(radium_brisk_repair_route_tests tests/unit/brisk_repair_route_tests.cpp)
target_link_libraries(radium_brisk_repair_route_tests PRIVATE radium_engines radium_common)
add_executable(radium_stream_prefetch_proxy_tests tests/unit/stream_prefetch_proxy_tests.cpp)
target_link_libraries(radium_stream_prefetch_proxy_tests PRIVATE radium_engines radium_common)
add_executable(radium_zip_selective_extract_tests tests/unit/zip_selective_extract_tests.cpp)
target_link_libraries(radium_zip_selective_extract_tests PRIVATE radium_engines radium_common)
add_executable(radium_remote_security_tests tests/unit/remote_security_tests.cpp)
target_link_libraries(radium_remote_security_tests PRIVATE radium_headless_core)
add_executable(radium_mdm_parity_tests tests/unit/mdm_parity_tests.cpp)
target_link_libraries(radium_mdm_parity_tests PRIVATE radium_engines radium_common)
add_executable(radium_architecture_tests tests/architecture/architecture_tests.cpp)
target_link_libraries(radium_architecture_tests PRIVATE radium_domain)
target_compile_definitions(radium_architecture_tests PRIVATE RADIUM_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
add_executable(N_m3u8DL-RE src/worker_stream/nm3u8dl_re_worker.cpp)
target_link_libraries(N_m3u8DL-RE PRIVATE radium_engines radium_common)

# Build prerequisite: unit tests expect worker binary to be available
foreach(t
    radium_http_engine_tests
    radium_stream_engine_tests
    radium_torrent_engine_tests
    radium_ipc_tests
    radium_storage_tests
    radium_ui_model_tests
    radium_core_tests)
    add_dependencies(${t} N_m3u8DL-RE)
endforeach()

add_executable(radium_fault_injection_tests tests/cpp/fault_injection_tests.cpp)
target_link_libraries(radium_fault_injection_tests PRIVATE radium_ipc radium_application)
add_dependencies(radium_fault_injection_tests radium-nmh)

add_executable(radium_fuzz_smoke_tests
    tests/fuzz/fuzz_smoke_runner.cpp
    tests/fuzz/fuzz_repr_digest.cpp
    tests/fuzz/fuzz_ipc_framing.cpp
    tests/fuzz/fuzz_torrent_rss_blocklist.cpp
    tests/fuzz/fuzz_dash_xml_dom.cpp
    tests/fuzz/fuzz_hls_m3u8.cpp
    tests/fuzz/fuzz_content_disposition.cpp
    tests/fuzz/fuzz_url_parser.cpp
    tests/fuzz/fuzz_chunked_decoder.cpp
    tests/fuzz/fuzz_zip_eocd.cpp
    tests/fuzz/fuzz_settings_json.cpp
    tests/fuzz/fuzz_bencode.cpp
    tests/fuzz/fuzz_manifest_parser.cpp
    tests/fuzz/fuzz_path_sanitizer.cpp
    tests/fuzz/fuzz_json_mini.cpp
)
target_compile_definitions(radium_fuzz_smoke_tests PRIVATE RADIUM_FUZZ_NO_MAIN=1)
target_link_libraries(radium_fuzz_smoke_tests PRIVATE radium_engines radium_common)


if(WIN32)
    set_target_properties(radium PROPERTIES WIN32_EXECUTABLE TRUE)
    target_link_libraries(radium-nmh PRIVATE advapi32)
else()
    find_package(OpenSSL REQUIRED)
    target_link_libraries(radium_headless_core INTERFACE OpenSSL::SSL OpenSSL::Crypto pthread)
    target_link_libraries(radium-nmh PRIVATE sqlite3 OpenSSL::SSL OpenSSL::Crypto pthread)
    target_link_libraries(N_m3u8DL-RE PRIVATE OpenSSL::SSL OpenSSL::Crypto pthread)
endif()

foreach(target radium radium_ui_model_tests radium_storage_tests radium_core_tests)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>/translations"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/translations/desktop.json"
            "$<TARGET_FILE_DIR:${target}>/translations/desktop.json"
        VERBATIM)
endforeach()

enable_testing()
add_test(NAME RadiumArchitectureTests COMMAND radium_architecture_tests)
add_test(NAME RadiumCoreUnitTests COMMAND radium_core_tests)
add_test(NAME RadiumHttpEngineTests COMMAND radium_http_engine_tests WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME RadiumStreamEngineTests COMMAND radium_stream_engine_tests WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME RadiumTorrentEngineTests COMMAND radium_torrent_engine_tests WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME RadiumIpcTests COMMAND radium_ipc_tests WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME RadiumStorageTests COMMAND radium_storage_tests WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME RadiumUiModelTests COMMAND radium_ui_model_tests WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME RadiumMegaUnitTests COMMAND radium_mega_tests)
add_test(NAME RadiumBriskRepairRouteTests COMMAND radium_brisk_repair_route_tests)
add_test(NAME RadiumStreamPrefetchProxyTests COMMAND radium_stream_prefetch_proxy_tests)
add_test(NAME RadiumZipSelectiveExtractTests COMMAND radium_zip_selective_extract_tests)
add_test(NAME RadiumRemoteSecurityTests COMMAND radium_remote_security_tests)
add_test(NAME RadiumMdmParityTests COMMAND radium_mdm_parity_tests)
add_test(NAME RadiumFaultInjectionTests COMMAND radium_fault_injection_tests WORKING_DIRECTORY $<TARGET_FILE_DIR:radium_fault_injection_tests>)
add_test(NAME RadiumFuzzSmokeTests COMMAND radium_fuzz_smoke_tests)
if(Python3_FOUND)
    add_test(NAME RadiumVersionAndConfigValidation COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_config.py" --check)
    add_test(NAME RadiumFunctionLengthGuard COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_function_lengths.py" --report-only)
endif()
