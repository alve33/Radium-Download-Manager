// SPDX-License-Identifier: Apache-2.0
// Radium Architecture Boundary Tests
// Linked ONLY against radium_domain (zero Win32, zero SQLite, zero UI).
#include "domain/errors.hpp"
#include "domain/validation.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string ReadFileText(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}

bool ContainsForbiddenInclude(const fs::path& file, const std::vector<std::string>& forbidden, std::string& out_hit) {
    const std::string text = ReadFileText(file);
    for (const auto& inc : forbidden) {
        if (text.find(inc) != std::string::npos) {
            out_hit = inc;
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    const fs::path src_root = fs::path(RADIUM_SOURCE_DIR) / "src";
    int failures = 0;

    // 1. Domain layer must never include Win32, WinHTTP, SQLite, Storage, or UI headers
    const std::vector<std::string> domain_forbidden = {
        "<windows.h>", "<winhttp.h>", "sqlite3.h", "storage/", "ui/", "platform/"
    };
    for (const auto& entry : fs::recursive_directory_iterator(src_root / "domain")) {
        if (!entry.is_regular_file()) continue;
        std::string hit;
        if (ContainsForbiddenInclude(entry.path(), domain_forbidden, hit)) {
            std::cerr << "ARCH VIOLATION [domain]: " << entry.path().string() << " includes " << hit << "\n";
            ++failures;
        }
    }

    // 2. Application layer must never include Win32, SQLite, or UI headers
    const std::vector<std::string> app_forbidden = {
        "<windows.h>", "<winhttp.h>", "sqlite3.h", "ui/"
    };
    for (const auto& entry : fs::recursive_directory_iterator(src_root / "application")) {
        if (!entry.is_regular_file()) continue;
        std::string hit;
        if (ContainsForbiddenInclude(entry.path(), app_forbidden, hit)) {
            std::cerr << "ARCH VIOLATION [application]: " << entry.path().string() << " includes " << hit << "\n";
            ++failures;
        }
    }

    // 3. UI layer must never directly include SQLite or storage implementation headers
    const std::vector<std::string> ui_forbidden = {
        "sqlite3.h", "storage/sqlite_store.hpp"
    };
    for (const auto& entry : fs::recursive_directory_iterator(src_root / "ui")) {
        if (!entry.is_regular_file()) continue;
        std::string hit;
        if (ContainsForbiddenInclude(entry.path(), ui_forbidden, hit)) {
            std::cerr << "ARCH VIOLATION [ui]: " << entry.path().string() << " includes " << hit << "\n";
            ++failures;
        }
    }

    // 3b. Core layer must never include UI headers
    const std::vector<std::string> core_forbidden = {
        "ui/"
    };
    for (const auto& entry : fs::recursive_directory_iterator(src_root / "core")) {
        if (!entry.is_regular_file()) continue;
        std::string hit;
        if (ContainsForbiddenInclude(entry.path(), core_forbidden, hit)) {
            std::cerr << "ARCH VIOLATION [core]: " << entry.path().string() << " includes " << hit << "\n";
            ++failures;
        }
    }

    // 3c. Core feature modules must never include SQLite or storage headers
    const std::vector<std::string> features_forbidden = {
        "sqlite3.h", "storage/"
    };
    for (const auto& entry : fs::recursive_directory_iterator(src_root / "core" / "features")) {
        if (!entry.is_regular_file()) continue;
        std::string hit;
        if (ContainsForbiddenInclude(entry.path(), features_forbidden, hit)) {
            std::cerr << "ARCH VIOLATION [core/features]: " << entry.path().string() << " includes " << hit << "\n";
            ++failures;
        }
    }

    // 3d. Control surfaces (IPC, Remote, CLI) must never directly include SQLite or storage impl headers
    const std::vector<std::string> surface_forbidden = {
        "sqlite3.h", "storage/sqlite_store.hpp"
    };
    for (const auto& dir_name : {"ipc", "remote"}) {
        for (const auto& entry : fs::recursive_directory_iterator(src_root / dir_name)) {
            if (!entry.is_regular_file()) continue;
            std::string hit;
            if (ContainsForbiddenInclude(entry.path(), surface_forbidden, hit)) {
                std::cerr << "ARCH VIOLATION [" << dir_name << "]: " << entry.path().string() << " includes " << hit << "\n";
                ++failures;
            }
        }
    }
    {
        std::string hit;
        const fs::path cli_main = src_root / "app" / "cli_main.cpp";
        if (fs::exists(cli_main) && ContainsForbiddenInclude(cli_main, surface_forbidden, hit)) {
            std::cerr << "ARCH VIOLATION [cli]: " << cli_main.string() << " includes " << hit << "\n";
            ++failures;
        }
    }

    // 4. Verify pure domain rules execute without Win32 or SQLite
    if (!radium::domain::IsValidTimeFormat("14:30") || radium::domain::IsValidTimeFormat("25:99")) {
        std::cerr << "DOMAIN RULE FAILURE: IsValidTimeFormat\n";
        ++failures;
    }
    if (!radium::domain::IsTimeInScheduledWindow("02:00", "23:00", "06:00")) {
        std::cerr << "DOMAIN RULE FAILURE: Overnight schedule window\n";
        ++failures;
    }
    if (radium::ClassifyErrorCode("ERR_HTTP_429") != radium::ErrorCategory::kNetwork ||
        radium::ClassifyErrorCode("ERR_FILE_EXISTS") != radium::ErrorCategory::kConflict ||
        radium::ClassifyErrorCode("ERR_DB_LOCKED") != radium::ErrorCategory::kDatabase) {
        std::cerr << "DOMAIN RULE FAILURE: ErrorCategory classification\n";
        ++failures;
    }

    if (failures > 0) {
        std::cerr << "Architecture tests FAILED with " << failures << " violation(s).\n";
        return 1;
    }
    std::cout << "Architecture boundary tests PASSED (0 violations).\n";
    return 0;
}
