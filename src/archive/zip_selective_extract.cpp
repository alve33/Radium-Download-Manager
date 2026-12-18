// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Selective Remote-ZIP Validation & Safe Stored Extraction
#include "archive/zip_selective_extract.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <system_error>
#ifdef RADIUM_HAS_ZLIB
#include <zlib.h>
#endif

namespace radium::archive {

namespace {

uint16_t ReadLe16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t ReadLe32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

const std::array<uint32_t, 256>& GetCrc32Table() noexcept {
    static const std::array<uint32_t, 256> kTable = []() {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int bit = 0; bit < 8; ++bit) {
                if ((c & 1u) != 0u) {
                    c = 0xEDB88320u ^ (c >> 1);
                } else {
                    c >>= 1;
                }
            }
            t[i] = c;
        }
        return t;
    }();
    return kTable;
}

bool IsPathWithinRoot(
    const std::filesystem::path& root_norm,
    const std::filesystem::path& candidate_norm) {
    auto r_it = root_norm.begin();
    auto c_it = candidate_norm.begin();
    for (; r_it != root_norm.end(); ++r_it, ++c_it) {
        if (c_it == candidate_norm.end() || *r_it != *c_it) {
            return false;
        }
    }
    return true;
}

} // namespace

uint32_t ComputeCrc32(const uint8_t* data, size_t len) noexcept {
    const auto& table = GetCrc32Table();
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        const uint8_t idx = static_cast<uint8_t>((crc ^ data[i]) & 0xFFu);
        crc = table[idx] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

bool IsSafeArchiveRelativePath(std::string_view entry_name) noexcept {
    if (entry_name.empty() || entry_name.size() > kMaxZipEntryNameBytes) {
        return false;
    }
    if (entry_name.front() == '/' || entry_name.front() == '\\') {
        return false;
    }

    for (char ch : entry_name) {
        const unsigned char uch = static_cast<unsigned char>(ch);
        if (uch < 0x20u || uch == 0x7Fu) {
            return false;
        }
        // Reject Windows drive prefixes (e.g. C:) and NTFS alternate data streams (foo:bar).
        if (ch == ':') {
            return false;
        }
    }

    // Validate each path component separated by '/' or '\'.
    size_t start = 0;
    while (start <= entry_name.size()) {
        size_t sep = entry_name.find_first_of("/\\", start);
        if (sep == std::string_view::npos) {
            sep = entry_name.size();
        }
        const std::string_view segment = entry_name.substr(start, sep - start);
        if (segment == "..") {
            return false;
        }
        if (sep == entry_name.size()) {
            break;
        }
        start = sep + 1;
    }
    return true;
}

Result<void> ValidateNonOverlappingEntries(
    const std::vector<ZipEntryInfo>& entries,
    uint64_t central_dir_offset) {
    if (entries.size() > kMaxRemoteZipEntries) {
        return Result<void>::Err("ERR_ZIP_TOO_MANY_ENTRIES", "Archive exceeds maximum entry limit");
    }

    struct Interval {
        uint64_t start{0};
        uint64_t end{0};
    };

    std::vector<Interval> intervals;
    intervals.reserve(entries.size());

    for (const auto& entry : entries) {
        if (entry.is_directory) {
            continue;
        }
        const uint64_t name_len = static_cast<uint64_t>(entry.file_path.size());
        if (entry.local_header_offset > central_dir_offset) {
            return Result<void>::Err("ERR_ZIP_OFFSET_OOB", "Entry header offset exceeds central directory");
        }
        if (kLocalHeaderFixedBytes > central_dir_offset - entry.local_header_offset) {
            return Result<void>::Err("ERR_ZIP_HEADER_OOB", "Entry local header crosses central directory");
        }
        const uint64_t after_fixed = entry.local_header_offset + kLocalHeaderFixedBytes;
        if (name_len > central_dir_offset - after_fixed) {
            return Result<void>::Err("ERR_ZIP_NAME_OOB", "Entry name crosses central directory");
        }
        const uint64_t min_data_start = after_fixed + name_len;
        if (entry.compressed_size > central_dir_offset - min_data_start) {
            return Result<void>::Err("ERR_ZIP_PAYLOAD_OOB", "Entry payload crosses central directory");
        }
        const uint64_t min_end = min_data_start + entry.compressed_size;
        intervals.push_back(Interval{entry.local_header_offset, min_end});
    }

    std::sort(intervals.begin(), intervals.end(), [](const Interval& a, const Interval& b) {
        if (a.start != b.start) return a.start < b.start;
        return a.end < b.end;
    });

    for (size_t i = 1; i < intervals.size(); ++i) {
        if (intervals[i].start < intervals[i - 1].end) {
            return Result<void>::Err("ERR_ZIP_OVERLAPPING_ENTRIES", "Archive contains overlapping entries");
        }
    }

    return Result<void>::Ok();
}

Result<ParsedLocalHeader> ParseAndVerifyLocalHeader(
    const uint8_t* data,
    size_t len,
    const ZipEntryInfo& expected) {
    if (data == nullptr || len < kLocalHeaderFixedBytes) {
        return Result<ParsedLocalHeader>::Err("ERR_ZIP_TRUNCATED_HEADER", "Local header shorter than 30 bytes");
    }
    if (data[0] != 'P' || data[1] != 'K' || data[2] != 0x03 || data[3] != 0x04) {
        return Result<ParsedLocalHeader>::Err("ERR_ZIP_BAD_SIGNATURE", "Invalid local file header signature");
    }

    const uint16_t flags = ReadLe16(data + 6);
    const bool is_encrypted = (flags & 0x0001u) != 0u;
    if (is_encrypted) {
        return Result<ParsedLocalHeader>::Err("ERR_ZIP_ENCRYPTED", "Encrypted ZIP entries are not supported");
    }

    ParsedLocalHeader hdr;
    hdr.compression_method = ReadLe16(data + 8);
    hdr.crc32 = ReadLe32(data + 14);
    hdr.compressed_size = ReadLe32(data + 18);
    hdr.uncompressed_size = ReadLe32(data + 22);
    hdr.file_name_len = ReadLe16(data + 26);
    hdr.extra_field_len = ReadLe16(data + 28);
    hdr.is_encrypted = is_encrypted;

    if (hdr.compression_method != expected.compression_method) {
        return Result<ParsedLocalHeader>::Err("ERR_ZIP_METHOD_MISMATCH", "Local header compression method mismatch");
    }

    const uint64_t header_total = kLocalHeaderFixedBytes +
                                  static_cast<uint64_t>(hdr.file_name_len) +
                                  static_cast<uint64_t>(hdr.extra_field_len);
    if (header_total > len) {
        return Result<ParsedLocalHeader>::Err("ERR_ZIP_TRUNCATED_HEADER_FIELDS", "Local header name/extra out of bounds");
    }

    return Result<ParsedLocalHeader>::Ok(hdr);
}

Result<std::vector<uint8_t>> ExtractStoredEntryPayload(
    const uint8_t* local_file_bytes,
    size_t total_len,
    const ZipEntryInfo& expected) {
    auto hdr_res = ParseAndVerifyLocalHeader(local_file_bytes, total_len, expected);
    if (!hdr_res.ok()) {
        return Result<std::vector<uint8_t>>::FromError(*hdr_res.error);
    }

    const auto& hdr = *hdr_res.value;
    if (hdr.compression_method != 0u) {
        return Result<std::vector<uint8_t>>::Err(
            "ERR_UNSUPPORTED_METHOD",
            "Only Stored (method 0) entries are supported for direct range extraction");
    }

    const size_t data_offset = static_cast<size_t>(kLocalHeaderFixedBytes) +
                               static_cast<size_t>(hdr.file_name_len) +
                               static_cast<size_t>(hdr.extra_field_len);
    if (data_offset > total_len) {
        return Result<std::vector<uint8_t>>::Err("ERR_ZIP_TRUNCATED_DATA", "Entry payload offset out of bounds");
    }
    const size_t remaining = total_len - data_offset;
    if (expected.uncompressed_size > remaining) {
        return Result<std::vector<uint8_t>>::Err("ERR_ZIP_TRUNCATED_DATA", "Entry payload shorter than expected size");
    }

    const uint8_t* payload_ptr = local_file_bytes + data_offset;
    const size_t payload_len = static_cast<size_t>(expected.uncompressed_size);
    const uint32_t actual_crc = ComputeCrc32(payload_ptr, payload_len);
    if (actual_crc != expected.crc32) {
        return Result<std::vector<uint8_t>>::Err("ERR_ZIP_CRC_MISMATCH", "Extracted payload CRC-32 mismatch");
    }

    std::vector<uint8_t> out(payload_ptr, payload_ptr + payload_len);
    return Result<std::vector<uint8_t>>::Ok(std::move(out));
}

Result<std::vector<uint8_t>> ExtractZipEntryPayload(
    const uint8_t* local_file_bytes,
    size_t total_len,
    const ZipEntryInfo& expected,
    uint64_t max_uncompressed_bytes) {
    if (expected.uncompressed_size > max_uncompressed_bytes) {
        return Result<std::vector<uint8_t>>::Err("ERR_ZIP_BOMB_LIMIT", "Entry uncompressed size exceeds safety limit");
    }

    auto hdr_res = ParseAndVerifyLocalHeader(local_file_bytes, total_len, expected);
    if (!hdr_res.ok()) {
        return Result<std::vector<uint8_t>>::FromError(*hdr_res.error);
    }

    const auto& hdr = *hdr_res.value;
    if (hdr.compression_method == 0u) {
        return ExtractStoredEntryPayload(local_file_bytes, total_len, expected);
    }
    if (hdr.compression_method != 8u) {
        return Result<std::vector<uint8_t>>::Err(
            "ERR_UNSUPPORTED_METHOD",
            "Only Stored (method 0) and Deflate (method 8) entries are supported");
    }

#ifndef RADIUM_HAS_ZLIB
    return Result<std::vector<uint8_t>>::Err(
        "ERR_ZLIB_UNAVAILABLE",
        "Deflate extraction requires zlib support");
#else
    const size_t data_offset = static_cast<size_t>(kLocalHeaderFixedBytes) +
                               static_cast<size_t>(hdr.file_name_len) +
                               static_cast<size_t>(hdr.extra_field_len);
    if (data_offset > total_len) {
        return Result<std::vector<uint8_t>>::Err("ERR_ZIP_TRUNCATED_DATA", "Entry payload offset out of bounds");
    }
    const size_t remaining = total_len - data_offset;
    if (expected.compressed_size > remaining) {
        return Result<std::vector<uint8_t>>::Err("ERR_ZIP_TRUNCATED_DATA", "Compressed payload shorter than expected");
    }

    std::vector<uint8_t> out;
    out.resize(static_cast<size_t>(expected.uncompressed_size));

    z_stream zs{};
    zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(local_file_bytes + data_offset));
    zs.avail_in = static_cast<uInt>(expected.compressed_size);
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
        return Result<std::vector<uint8_t>>::Err("ERR_ZIP_INFLATE_INIT", "Failed to initialize zlib deflate stream");
    }

    int zret = Z_OK;
    if (!out.empty()) {
        zs.next_out = reinterpret_cast<Bytef*>(out.data());
        zs.avail_out = static_cast<uInt>(out.size());
        zret = inflate(&zs, Z_FINISH);
    } else {
        uint8_t probe = 0;
        zs.next_out = reinterpret_cast<Bytef*>(&probe);
        zs.avail_out = 1;
        zret = inflate(&zs, Z_FINISH);
    }

    const uint64_t total_out = static_cast<uint64_t>(zs.total_out);
    inflateEnd(&zs);

    if (zret != Z_STREAM_END) {
        return Result<std::vector<uint8_t>>::Err("ERR_ZIP_INFLATE_FAIL", "Deflate stream failed or exceeded expected size");
    }
    if (total_out != expected.uncompressed_size) {
        return Result<std::vector<uint8_t>>::Err("ERR_ZIP_SIZE_MISMATCH", "Inflated size does not match Central Directory");
    }

    const uint32_t actual_crc = ComputeCrc32(out.data(), out.size());
    if (actual_crc != expected.crc32) {
        return Result<std::vector<uint8_t>>::Err("ERR_ZIP_CRC_MISMATCH", "Inflated payload CRC-32 mismatch");
    }
    return Result<std::vector<uint8_t>>::Ok(std::move(out));
#endif
}

Result<void> WriteValidatedEntryToDir(
    const std::filesystem::path& output_dir,
    std::string_view entry_name,
    const std::vector<uint8_t>& payload) {
    if (!IsSafeArchiveRelativePath(entry_name)) {
        return Result<void>::Err("ERR_ZIP_UNSAFE_PATH", "Archive entry path failed safety validation");
    }

    std::error_code ec;
    std::filesystem::create_directories(output_dir, ec);
    if (ec) {
        return Result<void>::Err("ERR_ZIP_MKDIR", "Failed to create extraction root directory");
    }

    const std::filesystem::path root_canon = std::filesystem::weakly_canonical(output_dir, ec);
    if (ec) {
        return Result<void>::Err("ERR_ZIP_CANONICAL_ROOT", "Failed to resolve extraction root directory");
    }

    const std::filesystem::path target_raw = root_canon / std::filesystem::path(entry_name);
    const std::filesystem::path target_norm = std::filesystem::weakly_canonical(target_raw, ec);
    if (ec || !IsPathWithinRoot(root_canon, target_norm)) {
        return Result<void>::Err("ERR_ZIP_PATH_ESCAPE", "Archive entry resolves outside extraction root");
    }

    const auto parent = target_norm.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return Result<void>::Err("ERR_ZIP_PARENT_MKDIR", "Failed to create entry parent directory");
        }
    }

    std::filesystem::path tmp_path = target_norm;
    tmp_path += ".radium.tmp";
    {
        std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return Result<void>::Err("ERR_ZIP_WRITE_OPEN", "Failed to open temporary output file");
        }
        if (!payload.empty()) {
            out.write(reinterpret_cast<const char*>(payload.data()),
                      static_cast<std::streamsize>(payload.size()));
        }
        out.flush();
        if (!out.good()) {
            out.close();
            std::filesystem::remove(tmp_path, ec);
            return Result<void>::Err("ERR_ZIP_WRITE_FAIL", "Failed to write temporary output file");
        }
    }

    std::filesystem::rename(tmp_path, target_norm, ec);
    if (ec) {
        std::error_code rm_ec;
        std::filesystem::remove(tmp_path, rm_ec);
        return Result<void>::Err("ERR_ZIP_COMMIT_FAIL", "Failed to commit extracted file");
    }

    return Result<void>::Ok();
}

} // namespace radium::archive
