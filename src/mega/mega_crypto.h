// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA Cryptography (CNG / BCrypt)
#pragma once

#include "mega/mega_types.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace radium::mega {

class MegaCrypto {
public:
    // Base64url encode/decode (handles unpadded or padded '-'/'_' and '+'/'/')
    static std::string Base64UrlEncode(const uint8_t* data, size_t len);
    static MegaResult<std::vector<uint8_t>> Base64UrlDecode(const std::string& input);

    // Derive 16-byte AES key, 8-byte CTR nonce, and 8-byte Meta-MAC from 32-byte file key
    static MegaResult<void> UnmergeFileKey(
        const std::vector<uint8_t>& raw_key,
        std::array<uint8_t, 16>& out_aes_key,
        std::array<uint8_t, 8>& out_nonce,
        std::array<uint8_t, 8>& out_meta_mac);

    // AES-128-ECB (in-place or buffer-to-buffer, length must be multiple of 16)
    static MegaResult<std::vector<uint8_t>> Aes128EcbEncrypt(
        const std::array<uint8_t, 16>& key,
        const uint8_t* data,
        size_t len);

    static MegaResult<std::vector<uint8_t>> Aes128EcbDecrypt(
        const std::array<uint8_t, 16>& key,
        const uint8_t* data,
        size_t len);

    // AES-128-CBC with zero IV (no padding, length must be multiple of 16)
    static MegaResult<std::vector<uint8_t>> Aes128CbcDecryptZeroIv(
        const std::array<uint8_t, 16>& key,
        const uint8_t* data,
        size_t len);

    // MEGA AES-128-CTR (encrypts/decrypts in-place starting at arbitrary byte_offset)
    static MegaResult<void> Aes128CtrCrypt(
        const std::array<uint8_t, 16>& key,
        const std::array<uint8_t, 8>& nonce,
        uint64_t byte_offset,
        uint8_t* data,
        size_t len);

    // Decrypt MEGA node/file attributes ("MEGA{...}") and extract "n" (name)
    static MegaResult<std::string> DecryptNodeName(
        const std::vector<uint8_t>& node_key,
        const std::string& attrs_b64);

    // PBKDF2-HMAC-SHA512 (for #P! password-protected links)
    static MegaResult<std::vector<uint8_t>> Pbkdf2HmacSha512(
        const std::string& password,
        const uint8_t* salt,
        size_t salt_len,
        uint32_t iterations,
        size_t out_len);

    // HMAC-SHA256 (for #P! password-protected link verification)
    static MegaResult<std::array<uint8_t, 32>> HmacSha256(
        const uint8_t* key,
        size_t key_len,
        const uint8_t* data,
        size_t data_len);

    // SHA-256 hash
    static MegaResult<std::array<uint8_t, 32>> Sha256(const uint8_t* data, size_t len);

    // Solve MEGA X-Hashcash proof-of-work challenge ("1:easiness::token")
    static MegaResult<std::string> GenerateHashcashToken(const std::string& challenge);

    static bool ConstantTimeEqual(const uint8_t* a, const uint8_t* b, size_t len);
};

// Streaming MEGA Meta-MAC calculator (chunked CBC-MAC matching megajs/sdk)
class MegaMetaMac {
public:
    MegaMetaMac(const std::array<uint8_t, 16>& key, const std::array<uint8_t, 8>& nonce);

    MegaResult<void> Update(const uint8_t* plaintext, size_t len);
    MegaResult<std::array<uint8_t, 8>> Finalize();

private:
    MegaResult<void> processBlock(const uint8_t block[16]);

    std::array<uint8_t, 16> m_key{};
    std::array<uint8_t, 8> m_nonce{};
    std::array<uint8_t, 16> m_current_mac{};
    std::vector<std::array<uint8_t, 16>> m_chunk_macs;
    std::array<uint8_t, 16> m_partial_block{};
    size_t m_partial_len{0};
    uint64_t m_pos{0};
    uint64_t m_pos_next{131072};   // 128 KB
    uint64_t m_increment{131072};  // grows by 128 KB up to 1 MB (1048576)
};

} // namespace radium::mega
