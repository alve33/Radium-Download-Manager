// SPDX-License-Identifier: Apache-2.0
#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"
#include "core/download_controller.hpp"
#include "remote/remote_control.hpp"

#include <cctype>
#include <cstdint>
#include <filesystem>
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

std::string ExtractDigits(const std::string& s) {
    std::string out;
    for (char ch : s) {
        if (ch >= '0' && ch <= '9') out.push_back(ch);
    }
    return out;
}

std::string NormalizeHex(const std::string& s) {
    std::string out;
    for (char ch : s) {
        if (std::isxdigit(static_cast<unsigned char>(ch))) {
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
        }
    }
    return out;
}

std::vector<uint8_t> HexToBytes(const std::string& hex) {
    std::vector<uint8_t> out;
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        int hi = nibble(hex[i]);
        int lo = nibble(hex[i + 1]);
        if (hi < 0 || lo < 0) break;
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return out;
}

std::string HmacSha256Hex(const std::string& key, const std::string& message) {
    constexpr size_t kBlockSize = 64;
    std::vector<uint8_t> k(kBlockSize, 0);
    if (key.size() > kBlockSize) {
        auto kh = HexToBytes(radium::CryptoUtils::ComputeBufferSha256Hex(key));
        for (size_t i = 0; i < kh.size() && i < kBlockSize; ++i) k[i] = kh[i];
    } else {
        for (size_t i = 0; i < key.size(); ++i) k[i] = static_cast<uint8_t>(key[i]);
    }
    std::string inner;
    inner.reserve(kBlockSize + message.size());
    for (size_t i = 0; i < kBlockSize; ++i) inner.push_back(static_cast<char>(k[i] ^ 0x36u));
    inner.append(message);
    auto inner_hash = HexToBytes(radium::CryptoUtils::ComputeBufferSha256Hex(inner));

    std::string outer;
    outer.reserve(kBlockSize + inner_hash.size());
    for (size_t i = 0; i < kBlockSize; ++i) outer.push_back(static_cast<char>(k[i] ^ 0x5Cu));
    for (uint8_t b : inner_hash) outer.push_back(static_cast<char>(b));
    return radium::CryptoUtils::ComputeBufferSha256Hex(outer);
}

void AppendLenPrefixed(std::string& out, const std::string& s) {
    const uint64_t n = static_cast<uint64_t>(s.size());
    for (int i = 7; i >= 0; --i) {
        out.push_back(static_cast<char>((n >> (i * 8)) & 0xFFu));
    }
    out.append(s);
}

std::string ComputeProof(
    const std::string& code,
    const std::string& role,
    const std::string& sender_nonce,
    const std::string& receiver_nonce,
    const std::string& cert_fp) {
    std::string transcript;
    AppendLenPrefixed(transcript, "radium-pair-v1");
    AppendLenPrefixed(transcript, role);
    AppendLenPrefixed(transcript, sender_nonce);
    AppendLenPrefixed(transcript, receiver_nonce);
    AppendLenPrefixed(transcript, NormalizeHex(cert_fp));
    return HmacSha256Hex(ExtractDigits(code), transcript);
}

void TestChallengePairingAndLockout(radium::DownloadController& ctrl) {
    radium::remote::RemoteControlServer server(ctrl);
    const std::string code = server.GeneratePairingCode();
    Check(!code.empty(), "pairing code generated");

    const std::string fp = "AA:BB:CC:DD:11:22:33:44";
    const std::string sender_nonce = "sender_nonce_0123456789abcdef";
    auto ch = server.StartPairingChallenge(sender_nonce, fp);
    Check(ch.ok() && ch.value.has_value(), "challenge started");
    if (ch.ok() && ch.value.has_value()) {
        // MITM wrong fingerprint must fail proof verification
        std::string rx_proof;
        const std::string bad_proof = ComputeProof(
            code, "radium-pair sender", sender_nonce, ch.value->receiver_nonce, "00:11:22:33:44:55:66:77");
        auto mitm = server.CompletePairingChallenge(ch.value->challenge_id, bad_proof, "MITM", rx_proof);
        Check(!mitm.ok(), "MITM cert fingerprint mismatch rejected");

        // Correct proof succeeds and returns valid receiver proof
        auto ch2 = server.StartPairingChallenge(sender_nonce, fp);
        Check(ch2.ok() && ch2.value.has_value(), "second challenge started");
        if (ch2.ok() && ch2.value.has_value()) {
            const std::string good_proof = ComputeProof(
                code, "radium-pair sender", sender_nonce, ch2.value->receiver_nonce, fp);
            auto ok_pair = server.CompletePairingChallenge(ch2.value->challenge_id, good_proof, "Phone", rx_proof);
            Check(ok_pair.ok() && ok_pair.value.has_value(), "valid PAKE-style challenge completes");
            if (ok_pair.ok() && ok_pair.value.has_value()) {
                const std::string expected_rx = ComputeProof(
                    code, "radium-pair receiver", sender_nonce, ch2.value->receiver_nonce, fp);
                Check(rx_proof == expected_rx, "receiver proof binds transcript and cert fingerprint");
                Check(server.ValidateToken(ok_pair.value->token), "issued device token validates");
                Check(server.RevokeDevice(ok_pair.value->token), "issued device token revokes cleanly");
                Check(!server.ValidateToken(ok_pair.value->token), "revoked token rejected");
            }
        }
    }

    // Lockout after kMaxFailedPairAttempts wrong attempts
    (void)server.GeneratePairingCode();
    bool got_locked = false;
    for (int i = 0; i < radium::remote::RemoteControlServer::kMaxFailedPairAttempts + 2; ++i) {
        auto r = server.PairWithCode("000000", "Attacker");
        if (!r.ok() && r.error.has_value() && r.error->code == "ERR_REMOTE_PAIR_LOCKED") {
            got_locked = true;
            break;
        }
    }
    Check(got_locked, "pairing locks out after repeated failures");
}

void TestAria2MulticallAndStats(radium::DownloadController& ctrl) {
    radium::remote::Aria2RpcServer rpc(ctrl, "s3cr3t");

    // Wrong token rejected
    const std::string bad_auth = rpc.HandleJsonRpc(
        R"({"jsonrpc":"2.0","id":"1","method":"aria2.getGlobalStat","params":["token:wrong"]})");
    Check(bad_auth.find("error") != std::string::npos, "aria2 rejects wrong secret token");

    // Valid getGlobalStat
    const std::string stat = rpc.HandleJsonRpc(
        R"({"jsonrpc":"2.0","id":"2","method":"aria2.getGlobalStat","params":["token:s3cr3t"]})");
    Check(stat.find("downloadSpeed") != std::string::npos && stat.find("numActive") != std::string::npos,
          "aria2.getGlobalStat returns stats");

    // system.multicall with nested multicall rejection and valid sub-call
    const std::string mc = rpc.HandleJsonRpc(
        R"({"jsonrpc":"2.0","id":"3","method":"system.multicall","params":["token:s3cr3t",[)"
        R"({"methodName":"aria2.getVersion","params":[]},)"
        R"({"methodName":"system.multicall","params":[]})"
        R"(]]})");
    Check(mc.find("faultCode") != std::string::npos || mc.find("-32602") != std::string::npos,
          "system.multicall rejects nested multicall");
    Check(mc.find("version") != std::string::npos, "system.multicall returns sub-call version result");
}

} // namespace

int main() {
    const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_remote_sec_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = tmp_dir / "state.db";
    cfg.default_download_dir = tmp_dir;
    radium::DownloadController ctrl(cfg);

    TestChallengePairingAndLockout(ctrl);
    TestAria2MulticallAndStats(ctrl);

    std::filesystem::remove_all(tmp_dir, ec);

    if (g_failures != 0) {
        std::cerr << g_failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "All remote_security_tests passed.\n";
    return 0;
}
