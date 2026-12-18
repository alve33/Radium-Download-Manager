// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Selective Remote-ZIP Validation & Safe Stored Extraction
// Inspired by MDM's crates/engine/src/remotezip.rs and crates/extract/src/safe.rs.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

#include "archive/zip_preview.hpp"
#include "common/types.hpp"

namespace radium::archive {

static constexpr uint64_t kMaxRemoteZipDirectoryBytes = 32ULL * 1024 * 1024;
static constexpr uint64_t kMaxRemoteZipEntries = 100000;
static constexpr size_t kMaxZipEntryNameBytes = 4096;
static constexpr uint64_t kLocalHeaderFixedBytes = 30;

// Standard IEEE 802.3 CRC-32 checksum.
uint32_t ComputeCrc32(const uint8_t* data, size_t len) noexcept;

// Defensively validates that an archive entry name is a plain relative path:
// rejects empty names, `..`, leading `/` or `\`, drive letters, NTFS ADS (`:`),
// control characters, NUL bytes, and names longer than kMaxZipEntryNameBytes.
bool IsSafeArchiveRelativePath(std::string_view entry_name) noexcept;

// Verifies entry count limit, central-directory boundary, and pairwise
// non-overlapping byte intervals (defends against overlapping ZIP-bomb entries).
Result<void> ValidateNonOverlappingEntries(
    const std::vector<ZipEntryInfo>& entries,
    uint64_t central_dir_offset);

struct ParsedLocalHeader {
    uint16_t compression_method{0};
    uint32_t crc32{0};
    uint64_t compressed_size{0};
    uint64_t uncompressed_size{0};
    uint16_t file_name_len{0};
    uint16_t extra_field_len{0};
    bool is_encrypted{false};
};

// Verifies PK\x03\x04 local file header signature, flags, and agreement with
// the expected Central Directory metadata.
Result<ParsedLocalHeader> ParseAndVerifyLocalHeader(
    const uint8_t* data,
    size_t len,
    const ZipEntryInfo& expected);

// Extracts and CRC-32-verifies a Stored (method 0) ZIP entry payload directly
// from its local file record bytes.
Result<std::vector<uint8_t>> ExtractStoredEntryPayload(
    const uint8_t* local_file_bytes,
    size_t total_len,
    const ZipEntryInfo& expected);

// Extracts and CRC-32-verifies either a Stored (method 0) or Deflate (method 8)
// ZIP entry payload directly from its local file record bytes, enforcing an
// upper bound on inflated output bytes to defend against ZIP bombs.
Result<std::vector<uint8_t>> ExtractZipEntryPayload(
    const uint8_t* local_file_bytes,
    size_t total_len,
    const ZipEntryInfo& expected,
    uint64_t max_uncompressed_bytes = 256ULL * 1024 * 1024);

// Atomically writes a validated payload into `output_dir / entry_name` after
// re-checking path safety and canonical containment.
Result<void> WriteValidatedEntryToDir(
    const std::filesystem::path& output_dir,
    std::string_view entry_name,
    const std::vector<uint8_t>& payload);

} // namespace radium::archive
