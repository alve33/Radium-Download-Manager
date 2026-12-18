// SPDX-License-Identifier: Apache-2.0
#include "archive/zip_selective_extract.hpp"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

void AppendLe16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void AppendLe32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

std::vector<uint8_t> BuildLocalZipRecord(
    const std::string& name,
    const std::string& payload,
    uint16_t method,
    uint16_t flags,
    uint32_t crc) {
    std::vector<uint8_t> buf;
    buf.push_back('P'); buf.push_back('K'); buf.push_back(0x03); buf.push_back(0x04);
    AppendLe16(buf, 20); // version needed
    AppendLe16(buf, flags);
    AppendLe16(buf, method);
    AppendLe16(buf, 0); AppendLe16(buf, 0); // mod time/date
    AppendLe32(buf, crc);
    AppendLe32(buf, static_cast<uint32_t>(payload.size()));
    AppendLe32(buf, static_cast<uint32_t>(payload.size()));
    AppendLe16(buf, static_cast<uint16_t>(name.size()));
    AppendLe16(buf, 0); // extra len
    buf.insert(buf.end(), name.begin(), name.end());
    buf.insert(buf.end(), payload.begin(), payload.end());
    return buf;
}

void TestCrc32() {
    const char* vec = "123456789";
    const uint32_t crc = radium::archive::ComputeCrc32(reinterpret_cast<const uint8_t*>(vec), 9);
    Check(crc == 0xCBF43926u, "IEEE CRC-32 matches standard vector 0xCBF43926");
}

void TestSafePaths() {
    using radium::archive::IsSafeArchiveRelativePath;
    Check(IsSafeArchiveRelativePath("docs/readme.txt"), "normal relative path allowed");
    Check(IsSafeArchiveRelativePath("a/b/c.bin"), "nested relative path allowed");
    Check(!IsSafeArchiveRelativePath(""), "empty rejected");
    Check(!IsSafeArchiveRelativePath("../secret.txt"), "parent traversal rejected");
    Check(!IsSafeArchiveRelativePath("a/../b.txt"), "nested traversal rejected");
    Check(!IsSafeArchiveRelativePath("/etc/passwd"), "leading slash rejected");
    Check(!IsSafeArchiveRelativePath("\\windows\\win.ini"), "leading backslash rejected");
    Check(!IsSafeArchiveRelativePath("C:\\Windows\\System32"), "drive letter rejected");
    Check(!IsSafeArchiveRelativePath("file.txt:stream"), "NTFS ADS rejected");
    Check(!IsSafeArchiveRelativePath(std::string_view("bad\x01name", 8)), "control char rejected");
}

void TestNonOverlapping() {
    using namespace radium::archive;

    ZipEntryInfo a;
    a.file_path = "a.txt";
    a.local_header_offset = 0;
    a.compressed_size = 20;

    ZipEntryInfo b;
    b.file_path = "b.txt";
    b.local_header_offset = 100;
    b.compressed_size = 20;

    Check(ValidateNonOverlappingEntries({a, b}, 200).ok(), "disjoint entries accepted");
    Check(!ValidateNonOverlappingEntries({a, b}, 130).ok(), "entry crossing central_dir_offset rejected");

    ZipEntryInfo overlap = b;
    overlap.local_header_offset = 40; // overlaps a: 0 + 30 + 5 + 20 = 55
    Check(!ValidateNonOverlappingEntries({a, overlap}, 200).ok(), "overlapping entries rejected");
}

void TestExtractStoredPayload() {
    using namespace radium::archive;

    const std::string payload = "Hello, Radium remote ZIP!";
    const uint32_t crc = ComputeCrc32(reinterpret_cast<const uint8_t*>(payload.data()), payload.size());

    ZipEntryInfo info;
    info.file_path = "hello.txt";
    info.compression_method = 0;
    info.uncompressed_size = payload.size();
    info.compressed_size = payload.size();
    info.crc32 = crc;

    auto rec = BuildLocalZipRecord("hello.txt", payload, 0, 0, crc);
    auto ok_res = ExtractStoredEntryPayload(rec.data(), rec.size(), info);
    Check(ok_res.ok() && ok_res.value.has_value(), "valid Stored entry extracted");
    if (ok_res.ok() && ok_res.value.has_value()) {
        std::string extracted(ok_res.value->begin(), ok_res.value->end());
        Check(extracted == payload, "extracted payload matches byte-for-byte");
    }

    auto bad_crc_rec = rec;
    bad_crc_rec.back() ^= 0xFFu;
    Check(!ExtractStoredEntryPayload(bad_crc_rec.data(), bad_crc_rec.size(), info).ok(), "corrupted payload fails CRC-32");

    auto deflate_rec = BuildLocalZipRecord("hello.txt", payload, 8, 0, crc);
    ZipEntryInfo deflate_info = info;
    deflate_info.compression_method = 8;
    auto def_res = ExtractStoredEntryPayload(deflate_rec.data(), deflate_rec.size(), deflate_info);
    Check(!def_res.ok() && def_res.error.has_value() && def_res.error->code == "ERR_UNSUPPORTED_METHOD", "Deflate returns ERR_UNSUPPORTED_METHOD");

    auto enc_rec = BuildLocalZipRecord("hello.txt", payload, 0, 1, crc);
    Check(!ExtractStoredEntryPayload(enc_rec.data(), enc_rec.size(), info).ok(), "encrypted entry rejected");
}

void TestWriteValidatedEntry() {
    using namespace radium::archive;

    const auto root = std::filesystem::temp_directory_path() / "radium_zip_extract_test";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);

    const std::string data = "safe payload";
    const std::vector<uint8_t> bytes(data.begin(), data.end());

    Check(WriteValidatedEntryToDir(root, "sub/file.txt", bytes).ok(), "valid entry written atomically");
    Check(std::filesystem::exists(root / "sub" / "file.txt"), "written file exists");
    Check(!WriteValidatedEntryToDir(root, "../escape.txt", bytes).ok(), "traversal write refused");

    std::filesystem::remove_all(root, ec);
}

} // namespace

int main() {
    TestCrc32();
    TestSafePaths();
    TestNonOverlapping();
    TestExtractStoredPayload();
    TestWriteValidatedEntry();

    if (g_failures != 0) {
        std::cerr << g_failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "All zip_selective_extract_tests passed.\n";
    return 0;
}
