// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA Module & Integration Unit Tests

#include "mega/mega_api.h"
#include "mega/mega_crypto.h"
#include "mega/mega_downloader.h"
#include "mega/mega_engine.h"
#include "mega/mega_node.h"
#include "mega/mega_resume.h"
#include "mega/mega_transfer.h"
#include "mega/mega_types.h"
#include "mega/mega_url_parser.h"

#include "common/json_mini.hpp"
#include "core/download_controller.hpp"

#include <atomic>
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace radium::mega;

namespace {

// Helper to encrypt plaintext with MEGA AES-128-CTR + compute Meta-MAC + build 32-byte merged key
struct SyntheticMegaFile {
    std::string handle;
    std::string name;
    std::vector<uint8_t> plaintext;
    std::vector<uint8_t> ciphertext;
    std::vector<uint8_t> raw_key_32;
    std::string key_b64;
    std::string attrs_b64;
};

std::vector<uint8_t> Aes128CbcEncryptZeroIv(const std::array<uint8_t, 16>& key, const std::vector<uint8_t>& padded) {
    // Simple CBC using ECB helper: C_i = E_k(P_i ^ C_{i-1})
    std::vector<uint8_t> out(padded.size());
    std::array<uint8_t, 16> prev{};
    for (size_t i = 0; i < padded.size(); i += 16) {
        std::array<uint8_t, 16> blk{};
        for (size_t j = 0; j < 16; ++j) {
            blk[j] = padded[i + j] ^ prev[j];
        }
        auto enc = MegaCrypto::Aes128EcbEncrypt(key, blk.data(), 16);
        assert(enc.ok());
        std::memcpy(out.data() + i, enc.value->data(), 16);
        std::memcpy(prev.data(), enc.value->data(), 16);
    }
    return out;
}

std::string EncryptMegaAttrs(const std::array<uint8_t, 16>& aes_key, const std::string& name) {
    std::string raw = "MEGA{\"n\":\"" + name + "\"}";
    size_t padded_len = ((raw.size() + 15) / 16) * 16;
    if (padded_len == 0) padded_len = 16;
    std::vector<uint8_t> buf(padded_len, 0);
    std::memcpy(buf.data(), raw.data(), raw.size());
    auto enc = Aes128CbcEncryptZeroIv(aes_key, buf);
    return MegaCrypto::Base64UrlEncode(enc.data(), enc.size());
}

SyntheticMegaFile CreateSyntheticFile(
    const std::string& handle,
    const std::string& name,
    size_t size,
    uint8_t seed_byte) {
    SyntheticMegaFile f;
    f.handle = handle;
    f.name = name;
    f.plaintext.resize(size);
    for (size_t i = 0; i < size; ++i) {
        f.plaintext[i] = static_cast<uint8_t>((i * 31 + seed_byte) & 0xFF);
    }

    std::array<uint8_t, 16> aes_key{};
    std::array<uint8_t, 8> nonce{};
    for (size_t i = 0; i < 16; ++i) aes_key[i] = static_cast<uint8_t>(0x10 + i + seed_byte);
    for (size_t i = 0; i < 8; ++i) nonce[i] = static_cast<uint8_t>(0xA0 + i + seed_byte);

    MegaMetaMac mac(aes_key, nonce);
    assert(mac.Update(f.plaintext.data(), f.plaintext.size()).ok());
    auto mac_res = mac.Finalize();
    assert(mac_res.ok());
    auto meta_mac = *mac_res.value;

    // Merge key: [aes_key ^ (nonce||meta_mac), nonce, meta_mac]
    f.raw_key_32.resize(32);
    for (size_t i = 0; i < 8; ++i) {
        f.raw_key_32[16 + i] = nonce[i];
        f.raw_key_32[24 + i] = meta_mac[i];
    }
    for (size_t i = 0; i < 16; ++i) {
        f.raw_key_32[i] = aes_key[i] ^ f.raw_key_32[16 + i];
    }
    f.key_b64 = MegaCrypto::Base64UrlEncode(f.raw_key_32.data(), 32);
    f.attrs_b64 = EncryptMegaAttrs(aes_key, name);

    f.ciphertext = f.plaintext;
    assert(MegaCrypto::Aes128CtrCrypt(aes_key, nonce, 0, f.ciphertext.data(), f.ciphertext.size()).ok());
    return f;
}

class MockMegaTransport final : public IMegaHttpTransport {
public:
    std::mutex mu;
    std::map<std::string, SyntheticMegaFile> files;
    std::string folder_handle;
    std::string folder_name;
    std::array<uint8_t, 16> folder_key{};
    int eagain_remaining{0};
    bool require_hashcash{false};
    bool return_509{false};
    bool return_enoent{false};
    int pause_after_chunks{-1};
    std::atomic<bool>* pause_trigger_flag{nullptr};
    std::atomic<int> chunk_requests{0};
    std::atomic<int> api_requests{0};

    MegaResult<MegaHttpResponse> PostJson(
        const std::string& url,
        const std::string& json_body,
        const std::map<std::string, std::string>& extra_headers,
        const std::atomic<bool>& cancel_flag) override {
        (void)url;
        if (cancel_flag.load()) {
            return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_CANCELED", "Canceled");
        }
        ++api_requests;

        std::lock_guard<std::mutex> lock(mu);
        if (require_hashcash && extra_headers.find("X-Hashcash") == extra_headers.end()) {
            MegaHttpResponse resp;
            resp.status_code = 200;
            // Easy hashcash: easiness = 255 -> base=127, shifts=(3*7+3)=24 -> threshold=127<<24 (almost instant)
            std::vector<uint8_t> tok(48, 0x42);
            resp.headers["x-hashcash"] = "1:255::" + MegaCrypto::Base64UrlEncode(tok.data(), tok.size());
            return MegaResult<MegaHttpResponse>::Ok(std::move(resp));
        }

        if (eagain_remaining > 0) {
            --eagain_remaining;
            MegaHttpResponse resp;
            resp.status_code = 200;
            std::string s = "[-3]";
            resp.body.assign(s.begin(), s.end());
            return MegaResult<MegaHttpResponse>::Ok(std::move(resp));
        }

        if (return_enoent) {
            MegaHttpResponse resp;
            resp.status_code = 200;
            std::string s = "[-9]";
            resp.body.assign(s.begin(), s.end());
            return MegaResult<MegaHttpResponse>::Ok(std::move(resp));
        }

        auto parsed = radium::json::Parse(json_body);
        const auto& cmd = parsed.as_array()[0];
        std::string action = cmd["a"].as_string();

        MegaHttpResponse resp;
        resp.status_code = 200;

        if (action == "g") {
            std::string h = cmd.contains("p") ? cmd["p"].as_string() : cmd["n"].as_string();
            auto it = files.find(h);
            if (it == files.end()) {
                std::string s = "[-9]";
                resp.body.assign(s.begin(), s.end());
                return MegaResult<MegaHttpResponse>::Ok(std::move(resp));
            }
            radium::json::Value obj(radium::json::Object{});
            obj["g"] = "https://mock.dl.mega.co.nz/dl/" + h;
            obj["s"] = static_cast<int64_t>(it->second.plaintext.size());
            obj["at"] = it->second.attrs_b64;

            radium::json::Value arr(radium::json::Array{});
            arr.mutable_array().push_back(obj);
            std::string s = arr.dump();
            resp.body.assign(s.begin(), s.end());
            return MegaResult<MegaHttpResponse>::Ok(std::move(resp));
        }

        if (action == "f") {
            radium::json::Value nodes(radium::json::Array{});

            // Root folder node
            radium::json::Value root(radium::json::Object{});
            root["h"] = folder_handle;
            root["t"] = 1;
            root["a"] = EncryptMegaAttrs(folder_key, folder_name);
            root["k"] = folder_handle + ":" + MegaCrypto::Base64UrlEncode(folder_key.data(), 16);
            nodes.mutable_array().push_back(root);

            // Subfolder node
            std::string sub_handle = "SUB001";
            radium::json::Value sub(radium::json::Object{});
            sub["h"] = sub_handle;
            sub["p"] = folder_handle;
            sub["t"] = 1;
            sub["a"] = EncryptMegaAttrs(folder_key, "SubFolder");
            sub["k"] = ""; // empty k -> uses folder_key
            nodes.mutable_array().push_back(sub);

            // File nodes
            for (const auto& [fh, f] : files) {
                radium::json::Value fn(radium::json::Object{});
                fn["h"] = fh;
                fn["p"] = (fh == "FILE_IN_SUB") ? sub_handle : folder_handle;
                fn["t"] = 0;
                fn["s"] = static_cast<int64_t>(f.plaintext.size());
                fn["a"] = f.attrs_b64;
                auto enc_k = MegaCrypto::Aes128EcbEncrypt(folder_key, f.raw_key_32.data(), 32);
                assert(enc_k.ok());
                fn["k"] = folder_handle + ":" + MegaCrypto::Base64UrlEncode(enc_k.value->data(), 32);
                nodes.mutable_array().push_back(fn);
            }

            radium::json::Value outer(radium::json::Object{});
            outer["f"] = nodes;
            radium::json::Value arr(radium::json::Array{});
            arr.mutable_array().push_back(outer);
            std::string s = arr.dump();
            resp.body.assign(s.begin(), s.end());
            return MegaResult<MegaHttpResponse>::Ok(std::move(resp));
        }

        return MegaResult<MegaHttpResponse>::Err("ERR_MOCK", "Unsupported mock action");
    }

    MegaResult<MegaHttpResponse> GetBytes(
        const std::string& url,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<bool>& pause_flag) override {
        if (cancel_flag.load()) {
            return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_CANCELED", "Canceled");
        }
        if (pause_flag.load()) {
            return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_PAUSED", "Paused");
        }

        int req_num = ++chunk_requests;
        if (pause_after_chunks > 0 && req_num > pause_after_chunks && pause_trigger_flag) {
            pause_trigger_flag->store(true);
            return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_PAUSED", "Paused");
        }

        std::lock_guard<std::mutex> lock(mu);
        if (return_509) {
            MegaHttpResponse resp;
            resp.status_code = 509;
            resp.headers["x-mega-time-left"] = "3600";
            return MegaResult<MegaHttpResponse>::Ok(std::move(resp));
        }

        // Parse "https://mock.dl.mega.co.nz/dl/<handle>/<start>-<end>"
        size_t last_slash = url.rfind('/');
        std::string range_str = url.substr(last_slash + 1);
        std::string rest = url.substr(0, last_slash);
        size_t prev_slash = rest.rfind('/');
        std::string handle = rest.substr(prev_slash + 1);

        size_t dash = range_str.find('-');
        uint64_t start = std::stoull(range_str.substr(0, dash));
        uint64_t end = std::stoull(range_str.substr(dash + 1));

        auto it = files.find(handle);
        assert(it != files.end());
        const auto& ct = it->second.ciphertext;
        assert(end < ct.size());

        MegaHttpResponse resp;
        resp.status_code = 200;
        resp.body.assign(ct.begin() + static_cast<ptrdiff_t>(start), ct.begin() + static_cast<ptrdiff_t>(end) + 1);
        return MegaResult<MegaHttpResponse>::Ok(std::move(resp));
    }
};

void TestUrlParsingAndRecognition() {
    std::cout << "[1/10] Testing MEGA URL recognition and parsing...\n";
    assert(!MegaUrlParser::IsMegaUrl("https://example.com/file.zip"));
    assert(!MegaUrlParser::IsMegaUrl("https://mega.nz/about"));
    assert(MegaUrlParser::IsMegaUrl("https://mega.nz/file/ABC123#key_here"));
    assert(MegaUrlParser::IsMegaUrl("https://mega.nz/folder/XYZ789#fkey"));
    assert(MegaUrlParser::IsMegaUrl("https://mega.nz/#!ABC123!key_here"));
    assert(MegaUrlParser::IsMegaUrl("https://mega.nz/#F!XYZ789!fkey!child1"));

    auto r1 = MegaUrlParser::ParseUrl("https://mega.nz/file/ABC123#key_here");
    assert(r1.ok() && r1.value->type == MegaLinkType::kFile);
    assert(r1.value->handle == "ABC123" && r1.value->key_b64 == "key_here");

    auto r2 = MegaUrlParser::ParseUrl("https://mega.nz/folder/XYZ789#fkey/file/CHILD1");
    assert(r2.ok() && r2.value->type == MegaLinkType::kFolder);
    assert(r2.value->handle == "XYZ789" && r2.value->key_b64 == "fkey" && r2.value->child_handle == "CHILD1");

    auto r3 = MegaUrlParser::ParseUrl("https://mega.co.nz/#!LEG123!legkey");
    assert(r3.ok() && r3.value->type == MegaLinkType::kFile && r3.value->handle == "LEG123");

    auto r4 = MegaUrlParser::ParseUrl("https://mega.nz/#F!FLD123!fkey!CHILD2");
    assert(r4.ok() && r4.value->type == MegaLinkType::kFolder && r4.value->child_handle == "CHILD2");

    auto r_bad = MegaUrlParser::ParseUrl("https://example.com/file/123#abc");
    assert(!r_bad.ok());
}

void TestProtectedUrlDecryption() {
    std::cout << "[2/10] Testing #P! password-protected MEGA link decryption...\n";
    std::string password = "radium-secret-password";
    std::vector<uint8_t> raw_handle = {1, 2, 3, 4, 5, 6};
    std::vector<uint8_t> salt(32, 0x55);
    std::vector<uint8_t> plain_key(32, 0x77);

    auto pbkdf = MegaCrypto::Pbkdf2HmacSha512(password, salt.data(), 32, 100000, 64);
    assert(pbkdf.ok());

    std::vector<uint8_t> payload;
    payload.push_back(2); // algorithm 2
    payload.push_back(1); // kind 1 = file
    payload.insert(payload.end(), raw_handle.begin(), raw_handle.end());
    payload.insert(payload.end(), salt.begin(), salt.end());
    for (size_t i = 0; i < 32; ++i) {
        payload.push_back(plain_key[i] ^ (*pbkdf.value)[i]);
    }
    auto hmac = MegaCrypto::HmacSha256(pbkdf.value->data() + 32, 32, payload.data(), payload.size());
    assert(hmac.ok());
    payload.insert(payload.end(), hmac.value->begin(), hmac.value->end());

    std::string url = "https://mega.nz/#P!" + MegaCrypto::Base64UrlEncode(payload.data(), payload.size());
    assert(MegaUrlParser::IsMegaUrl(url));
    auto parsed = MegaUrlParser::ParseUrl(url);
    assert(parsed.ok() && parsed.value->is_protected() && !parsed.value->is_folder());

    auto wrong_pw = MegaUrlParser::DecryptProtectedUrl(*parsed.value, "wrong");
    assert(!wrong_pw.ok() && wrong_pw.error->code == "ERR_MEGA_WRONG_PASSWORD");

    auto right_pw = MegaUrlParser::DecryptProtectedUrl(*parsed.value, password);
    assert(right_pw.ok() && right_pw.value->type == MegaLinkType::kFile);
    assert(right_pw.value->handle == MegaCrypto::Base64UrlEncode(raw_handle.data(), 6));
    assert(right_pw.value->key_b64 == MegaCrypto::Base64UrlEncode(plain_key.data(), 32));
}

void TestCryptoAndMac() {
    std::cout << "[3/10] Testing MEGA AES-CTR, Meta-MAC, and Hashcash...\n";
    auto sf = CreateSyntheticFile("TEST01", "hello.bin", 300000, 0x11);
    std::array<uint8_t, 16> aes_key{};
    std::array<uint8_t, 8> nonce{};
    std::array<uint8_t, 8> expected_mac{};
    assert(MegaCrypto::UnmergeFileKey(sf.raw_key_32, aes_key, nonce, expected_mac).ok());

    // Decrypt at unaligned offset
    std::vector<uint8_t> slice(sf.ciphertext.begin() + 12345, sf.ciphertext.begin() + 20000);
    assert(MegaCrypto::Aes128CtrCrypt(aes_key, nonce, 12345, slice.data(), slice.size()).ok());
    assert(std::memcmp(slice.data(), sf.plaintext.data() + 12345, slice.size()) == 0);

    // Hashcash easy challenge
    std::vector<uint8_t> tok(48, 0x19);
    std::string challenge = "1:255::" + MegaCrypto::Base64UrlEncode(tok.data(), tok.size());
    auto hc = MegaCrypto::GenerateHashcashToken(challenge);
    assert(hc.ok() && hc.value->rfind("1:", 0) == 0);
}

void TestSingleFileDownloadAndIntegrity(const std::filesystem::path& tmp_dir) {
    std::cout << "[4/10] Testing single-file MEGA download, progress, and Meta-MAC verification...\n";
    auto transport = std::make_shared<MockMegaTransport>();
    auto sf = CreateSyntheticFile("FILE01", "archive.tar.gz", 400000, 0x22);
    transport->files[sf.handle] = sf;

    MegaDownloadEngine engine(transport);
    std::string url = "https://mega.nz/file/" + sf.handle + "#" + sf.key_b64;

    auto probe = engine.Probe(url);
    assert(probe.ok() && probe.value->root_name == "archive.tar.gz" && probe.value->total_size == 400000);

    std::atomic<bool> pause_flag{false};
    std::atomic<bool> cancel_flag{false};
    std::filesystem::path part_path = tmp_dir / "archive.tar.gz.part";

    uint64_t last_dl = 0;
    MegaTransferOptions opts;
    opts.max_connections = 4;
    opts.initial_chunk_size = 65536;
    opts.chunk_size_increment = 65536;
    opts.max_chunk_size = 131072;

    auto dl = engine.Download(
        url, tmp_dir, "", part_path, opts, pause_flag, cancel_flag, nullptr,
        [&](const MegaProgress& p) {
            assert(p.downloaded_bytes >= last_dl);
            last_dl = p.downloaded_bytes;
        });
    assert(dl.ok());
    assert(dl.value->total_downloaded_bytes == 400000);
    assert(last_dl == 400000);

    std::ifstream ifs(part_path, std::ios::binary);
    std::vector<uint8_t> actual((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    assert(actual == sf.plaintext);
}

void TestFolderDownloadAndSanitization(const std::filesystem::path& tmp_dir) {
    std::cout << "[5/10] Testing public MEGA folder download and directory structure...\n";
    auto transport = std::make_shared<MockMegaTransport>();
    transport->folder_handle = "FLD01";
    transport->folder_name = "MySharedFolder";
    for (size_t i = 0; i < 16; ++i) transport->folder_key[i] = static_cast<uint8_t>(0x30 + i);

    auto f1 = CreateSyntheticFile("FILE_ROOT", "readme.txt", 5000, 0x33);
    auto f2 = CreateSyntheticFile("FILE_IN_SUB", "../../evil:name.bin", 180000, 0x44);
    transport->files[f1.handle] = f1;
    transport->files[f2.handle] = f2;

    MegaDownloadEngine engine(transport);
    std::string url = "https://mega.nz/folder/" + transport->folder_handle + "#" +
                      MegaCrypto::Base64UrlEncode(transport->folder_key.data(), 16);

    std::atomic<bool> pause_flag{false};
    std::atomic<bool> cancel_flag{false};
    MegaTransferOptions opts;
    opts.max_connections = 2;

    auto dl = engine.Download(
        url, tmp_dir, "", tmp_dir / "folder.part", opts, pause_flag, cancel_flag, nullptr, nullptr);
    assert(dl.ok());
    assert(dl.value->saved_files.size() == 2);
    assert(std::filesystem::exists(tmp_dir / "MySharedFolder" / "readme.txt"));
    // Path traversal sanitized
    assert(std::filesystem::exists(tmp_dir / "MySharedFolder" / "SubFolder" / ".._.._evil_name.bin"));
}

void TestPauseResumeAndCancel(const std::filesystem::path& tmp_dir) {
    std::cout << "[6/10] Testing MEGA pause, resume persistence, and cancellation...\n";
    auto transport = std::make_shared<MockMegaTransport>();
    auto sf = CreateSyntheticFile("FILE_PR", "resume_test.bin", 500000, 0x55);
    transport->files[sf.handle] = sf;

    std::atomic<bool> pause_flag{false};
    std::atomic<bool> cancel_flag{false};
    transport->pause_after_chunks = 2;
    transport->pause_trigger_flag = &pause_flag;

    MegaDownloadEngine engine(transport);
    std::string url = "https://mega.nz/file/" + sf.handle + "#" + sf.key_b64;
    std::filesystem::path part_path = tmp_dir / "resume_test.bin.part";
    MegaTransferOptions opts;
    opts.max_connections = 1;
    opts.initial_chunk_size = 65536;
    opts.chunk_size_increment = 0;

    auto paused_res = engine.Download(
        url, tmp_dir, "", part_path, opts, pause_flag, cancel_flag, nullptr, nullptr);
    assert(!paused_res.ok() && paused_res.error->code == "ERR_MEGA_PAUSED");
    assert(std::filesystem::exists(MegaResumeStore::GetResumeSidecarPath(part_path)));

    // Resume and complete
    pause_flag.store(false);
    transport->pause_after_chunks = -1;
    auto resumed_res = engine.Download(
        url, tmp_dir, "", part_path, opts, pause_flag, cancel_flag, nullptr, nullptr);
    assert(resumed_res.ok());
    assert(!std::filesystem::exists(MegaResumeStore::GetResumeSidecarPath(part_path)));

    std::ifstream ifs(part_path, std::ios::binary);
    std::vector<uint8_t> actual((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    assert(actual == sf.plaintext);

    // Cancel immediately
    cancel_flag.store(true);
    auto canceled_res = engine.Download(
        url, tmp_dir, "", tmp_dir / "cancel.part", opts, pause_flag, cancel_flag, nullptr, nullptr);
    assert(!canceled_res.ok() && canceled_res.error->code == "ERR_MEGA_CANCELED");
}

void TestErrorsRetriesAndHashcash(const std::filesystem::path& tmp_dir) {
    std::cout << "[7/10] Testing MEGA API retries (-3), X-Hashcash, -9 ENOENT, and HTTP 509...\n";
    auto transport = std::make_shared<MockMegaTransport>();
    auto sf = CreateSyntheticFile("FILE_ERR", "retry.bin", 32768, 0x66);
    transport->files[sf.handle] = sf;
    transport->eagain_remaining = 2;
    transport->require_hashcash = true;

    MegaDownloadEngine engine(transport);
    std::string url = "https://mega.nz/file/" + sf.handle + "#" + sf.key_b64;
    MegaTransferOptions opts;
    opts.retry_base_delay_ms = 10;
    std::atomic<bool> pause_flag{false};
    std::atomic<bool> cancel_flag{false};

    auto ok_res = engine.Download(
        url, tmp_dir, "", tmp_dir / "retry.bin.part", opts, pause_flag, cancel_flag, nullptr, nullptr);
    assert(ok_res.ok());

    transport->return_enoent = true;
    auto enoent_res = engine.Probe(url);
    assert(!enoent_res.ok() && enoent_res.error->code == "ERR_MEGA_ENOENT");
    transport->return_enoent = false;

    transport->return_509 = true;
    auto bw_res = engine.Download(
        url, tmp_dir, "", tmp_dir / "bw.part", opts, pause_flag, cancel_flag, nullptr, nullptr);
    assert(!bw_res.ok() && bw_res.error->code == "ERR_MEGA_BANDWIDTH_LIMIT");
}

void TestCorruptedCiphertextRejected(const std::filesystem::path& tmp_dir) {
    std::cout << "[8/10] Testing Meta-MAC failure rejects corrupted MEGA file...\n";
    auto transport = std::make_shared<MockMegaTransport>();
    auto sf = CreateSyntheticFile("FILE_BAD", "corrupt.bin", 65536, 0x77);
    sf.ciphertext[100] ^= 0xFF; // corrupt 1 byte
    transport->files[sf.handle] = sf;

    MegaDownloadEngine engine(transport);
    std::string url = "https://mega.nz/file/" + sf.handle + "#" + sf.key_b64;
    std::atomic<bool> pause_flag{false};
    std::atomic<bool> cancel_flag{false};

    auto res = engine.Download(
        url, tmp_dir, "", tmp_dir / "corrupt.part", MegaTransferOptions{}, pause_flag, cancel_flag, nullptr, nullptr);
    assert(!res.ok() && res.error->code == "ERR_MEGA_MAC_MISMATCH");
}

void TestConcurrentMegaTasks(const std::filesystem::path& tmp_dir) {
    std::cout << "[9/10] Testing concurrent MEGA downloads...\n";
    auto transport = std::make_shared<MockMegaTransport>();
    auto sf1 = CreateSyntheticFile("CONC1", "c1.bin", 150000, 0x81);
    auto sf2 = CreateSyntheticFile("CONC2", "c2.bin", 150000, 0x82);
    transport->files[sf1.handle] = sf1;
    transport->files[sf2.handle] = sf2;

    MegaDownloadEngine engine(transport);
    std::atomic<bool> p1{false}, c1{false}, p2{false}, c2{false};
    MegaResult<MegaDownloadOutcome> r1, r2;

    std::thread t1([&]() {
        r1 = engine.Download("https://mega.nz/file/" + sf1.handle + "#" + sf1.key_b64,
                             tmp_dir, "", tmp_dir / "c1.part", MegaTransferOptions{}, p1, c1, nullptr, nullptr);
    });
    std::thread t2([&]() {
        r2 = engine.Download("https://mega.nz/file/" + sf2.handle + "#" + sf2.key_b64,
                             tmp_dir, "", tmp_dir / "c2.part", MegaTransferOptions{}, p2, c2, nullptr, nullptr);
    });
    t1.join();
    t2.join();
    assert(r1.ok() && r2.ok());
}

void TestRdmControllerRoutingIsolation(const std::filesystem::path& tmp_dir) {
    std::cout << "[10/10] Testing RDM DownloadController routing isolation...\n";
    radium::ControllerConfig cfg;
    cfg.state_db_path = tmp_dir / "test_mega_routing.db";
    cfg.default_download_dir = tmp_dir / "downloads";
    cfg.temp_root_dir = tmp_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir);
    std::filesystem::create_directories(cfg.temp_root_dir);

    radium::DownloadController ctrl(cfg);
    assert(ctrl.Initialize().ok());

    // Ordinary HTTP URL must route to kHttpFile, never kMega
    radium::TaskModel http_task;
    http_task.url = "https://example.com/releases/app.zip";
    auto http_res = ctrl.AddTask(http_task, false, false);
    assert(http_res.ok());
    assert(http_res.value->task_type == radium::TaskType::kHttpFile);

    // MEGA URL must route to kMega
    radium::TaskModel mega_task;
    mega_task.url = "https://mega.nz/file/ABC123#0123456789abcdef0123456789abcdef0123456789a";
    auto mega_res = ctrl.AddTask(mega_task, false, false);
    assert(mega_res.ok());
    assert(mega_res.value->task_type == radium::TaskType::kMega);

    // Duplicate detection works for MEGA tasks too
    auto dup_res = ctrl.AddTask(mega_task, false, false);
    assert(dup_res.ok() && dup_res.value->task_id == mega_res.value->task_id);

    ctrl.Shutdown();
}

} // namespace

int main() {
    std::filesystem::path tmp_dir = std::filesystem::temp_directory_path() / "radium_mega_unit_tests";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);

    TestUrlParsingAndRecognition();
    TestProtectedUrlDecryption();
    TestCryptoAndMac();
    TestSingleFileDownloadAndIntegrity(tmp_dir);
    TestFolderDownloadAndSanitization(tmp_dir);
    TestPauseResumeAndCancel(tmp_dir);
    TestErrorsRetriesAndHashcash(tmp_dir);
    TestCorruptedCiphertextRejected(tmp_dir);
    TestConcurrentMegaTasks(tmp_dir);
    TestRdmControllerRoutingIsolation(tmp_dir);

    std::filesystem::remove_all(tmp_dir, ec);
    std::cout << "All 10 MEGA unit & integration test suites PASSED.\n";
    return 0;
}
