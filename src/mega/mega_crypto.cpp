// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA Cryptography (Windows CNG / BCrypt)

#include "mega/mega_crypto.h"

#include "common/json_mini.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <cstring>

namespace radium::mega {

namespace {

struct UniqueAlgHandle {
    BCRYPT_ALG_HANDLE h{nullptr};
    ~UniqueAlgHandle() {
        if (h) BCryptCloseAlgorithmProvider(h, 0);
    }
    UniqueAlgHandle() = default;
    UniqueAlgHandle(const UniqueAlgHandle&) = delete;
    UniqueAlgHandle& operator=(const UniqueAlgHandle&) = delete;
};

struct UniqueKeyHandle {
    BCRYPT_KEY_HANDLE h{nullptr};
    ~UniqueKeyHandle() {
        if (h) BCryptDestroyKey(h);
    }
    UniqueKeyHandle() = default;
    UniqueKeyHandle(const UniqueKeyHandle&) = delete;
    UniqueKeyHandle& operator=(const UniqueKeyHandle&) = delete;
};

struct UniqueHashHandle {
    BCRYPT_HASH_HANDLE h{nullptr};
    ~UniqueHashHandle() {
        if (h) BCryptDestroyHash(h);
    }
    UniqueHashHandle() = default;
    UniqueHashHandle(const UniqueHashHandle&) = delete;
    UniqueHashHandle& operator=(const UniqueHashHandle&) = delete;
};

MegaResult<void> OpenAesKey(
    const wchar_t* chaining_mode,
    const std::array<uint8_t, 16>& key,
    UniqueAlgHandle& out_alg,
    UniqueKeyHandle& out_key) {
    NTSTATUS st = BCryptOpenAlgorithmProvider(&out_alg.h, BCRYPT_AES_ALGORITHM, nullptr, 0);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<void>::Err("ERR_MEGA_CRYPTO", "BCryptOpenAlgorithmProvider(AES) failed");
    }
    ULONG mode_bytes = static_cast<ULONG>((wcslen(chaining_mode) + 1) * sizeof(wchar_t));
    st = BCryptSetProperty(
        out_alg.h,
        BCRYPT_CHAINING_MODE,
        reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(chaining_mode)),
        mode_bytes,
        0);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<void>::Err("ERR_MEGA_CRYPTO", "BCryptSetProperty(CHAINING_MODE) failed");
    }
    st = BCryptGenerateSymmetricKey(
        out_alg.h,
        &out_key.h,
        nullptr,
        0,
        const_cast<PUCHAR>(key.data()),
        static_cast<ULONG>(key.size()),
        0);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<void>::Err("ERR_MEGA_CRYPTO", "BCryptGenerateSymmetricKey(AES-128) failed");
    }
    return MegaResult<void>::Ok();
}

} // namespace

std::string MegaCrypto::Base64UrlEncode(const uint8_t* data, size_t len) {
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        uint32_t b0 = data[i];
        uint32_t b1 = (i + 1 < len) ? data[i + 1] : 0;
        uint32_t b2 = (i + 2 < len) ? data[i + 2] : 0;
        uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kAlphabet[(triple >> 18) & 0x3F]);
        out.push_back(kAlphabet[(triple >> 12) & 0x3F]);
        if (i + 1 < len) out.push_back(kAlphabet[(triple >> 6) & 0x3F]);
        if (i + 2 < len) out.push_back(kAlphabet[triple & 0x3F]);
    }
    return out;
}

MegaResult<std::vector<uint8_t>> MegaCrypto::Base64UrlDecode(const std::string& input) {
    auto decode_char = [](unsigned char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '-' || c == '+') return 62;
        if (c == '_' || c == '/') return 63;
        return -1;
    };

    std::string clean;
    clean.reserve(input.size());
    for (unsigned char c : input) {
        if (c == '=') break;
        if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
        if (decode_char(c) < 0) {
            return MegaResult<std::vector<uint8_t>>::Err(
                "ERR_MEGA_BASE64", "Invalid character in MEGA base64url input");
        }
        clean.push_back(static_cast<char>(c));
    }

    if (clean.size() % 4 == 1) {
        return MegaResult<std::vector<uint8_t>>::Err(
            "ERR_MEGA_BASE64", "Invalid base64url length");
    }

    std::vector<uint8_t> out;
    out.reserve((clean.size() * 3) / 4);
    for (size_t i = 0; i < clean.size(); i += 4) {
        int v0 = decode_char(static_cast<unsigned char>(clean[i]));
        int v1 = decode_char(static_cast<unsigned char>(clean[i + 1]));
        int v2 = (i + 2 < clean.size()) ? decode_char(static_cast<unsigned char>(clean[i + 2])) : -1;
        int v3 = (i + 3 < clean.size()) ? decode_char(static_cast<unsigned char>(clean[i + 3])) : -1;

        out.push_back(static_cast<uint8_t>((v0 << 2) | (v1 >> 4)));
        if (v2 >= 0) {
            out.push_back(static_cast<uint8_t>(((v1 & 0x0F) << 4) | (v2 >> 2)));
        }
        if (v3 >= 0) {
            out.push_back(static_cast<uint8_t>(((v2 & 0x03) << 6) | v3));
        }
    }
    return MegaResult<std::vector<uint8_t>>::Ok(std::move(out));
}

MegaResult<void> MegaCrypto::UnmergeFileKey(
    const std::vector<uint8_t>& raw_key,
    std::array<uint8_t, 16>& out_aes_key,
    std::array<uint8_t, 8>& out_nonce,
    std::array<uint8_t, 8>& out_meta_mac) {
    if (raw_key.size() < 32) {
        return MegaResult<void>::Err(
            "ERR_MEGA_INVALID_KEY",
            "Expected 32-byte MEGA file key, got " + std::to_string(raw_key.size()) + " bytes");
    }
    for (size_t i = 0; i < 16; ++i) {
        out_aes_key[i] = raw_key[i] ^ raw_key[i + 16];
    }
    std::memcpy(out_nonce.data(), raw_key.data() + 16, 8);
    std::memcpy(out_meta_mac.data(), raw_key.data() + 24, 8);
    return MegaResult<void>::Ok();
}

MegaResult<std::vector<uint8_t>> MegaCrypto::Aes128EcbEncrypt(
    const std::array<uint8_t, 16>& key,
    const uint8_t* data,
    size_t len) {
    if (len == 0) return MegaResult<std::vector<uint8_t>>::Ok({});
    if (len % 16 != 0) {
        return MegaResult<std::vector<uint8_t>>::Err("ERR_MEGA_CRYPTO", "AES-ECB length must be multiple of 16");
    }
    UniqueAlgHandle alg;
    UniqueKeyHandle hkey;
    auto open_res = OpenAesKey(BCRYPT_CHAIN_MODE_ECB, key, alg, hkey);
    if (!open_res.ok()) return MegaResult<std::vector<uint8_t>>::Err(open_res.error->code, open_res.error->message);

    std::vector<uint8_t> out(len);
    ULONG out_len = 0;
    NTSTATUS st = BCryptEncrypt(
        hkey.h,
        const_cast<PUCHAR>(data),
        static_cast<ULONG>(len),
        nullptr,
        nullptr,
        0,
        out.data(),
        static_cast<ULONG>(out.size()),
        &out_len,
        0);
    if (!BCRYPT_SUCCESS(st) || out_len != len) {
        return MegaResult<std::vector<uint8_t>>::Err("ERR_MEGA_CRYPTO", "BCryptEncrypt(ECB) failed");
    }
    return MegaResult<std::vector<uint8_t>>::Ok(std::move(out));
}

MegaResult<std::vector<uint8_t>> MegaCrypto::Aes128EcbDecrypt(
    const std::array<uint8_t, 16>& key,
    const uint8_t* data,
    size_t len) {
    if (len == 0) return MegaResult<std::vector<uint8_t>>::Ok({});
    if (len % 16 != 0) {
        return MegaResult<std::vector<uint8_t>>::Err("ERR_MEGA_CRYPTO", "AES-ECB length must be multiple of 16");
    }
    UniqueAlgHandle alg;
    UniqueKeyHandle hkey;
    auto open_res = OpenAesKey(BCRYPT_CHAIN_MODE_ECB, key, alg, hkey);
    if (!open_res.ok()) return MegaResult<std::vector<uint8_t>>::Err(open_res.error->code, open_res.error->message);

    std::vector<uint8_t> out(len);
    ULONG out_len = 0;
    NTSTATUS st = BCryptDecrypt(
        hkey.h,
        const_cast<PUCHAR>(data),
        static_cast<ULONG>(len),
        nullptr,
        nullptr,
        0,
        out.data(),
        static_cast<ULONG>(out.size()),
        &out_len,
        0);
    if (!BCRYPT_SUCCESS(st) || out_len != len) {
        return MegaResult<std::vector<uint8_t>>::Err("ERR_MEGA_CRYPTO", "BCryptDecrypt(ECB) failed");
    }
    return MegaResult<std::vector<uint8_t>>::Ok(std::move(out));
}

MegaResult<std::vector<uint8_t>> MegaCrypto::Aes128CbcDecryptZeroIv(
    const std::array<uint8_t, 16>& key,
    const uint8_t* data,
    size_t len) {
    if (len == 0) return MegaResult<std::vector<uint8_t>>::Ok({});
    if (len % 16 != 0) {
        return MegaResult<std::vector<uint8_t>>::Err("ERR_MEGA_CRYPTO", "AES-CBC length must be multiple of 16");
    }
    UniqueAlgHandle alg;
    UniqueKeyHandle hkey;
    auto open_res = OpenAesKey(BCRYPT_CHAIN_MODE_CBC, key, alg, hkey);
    if (!open_res.ok()) return MegaResult<std::vector<uint8_t>>::Err(open_res.error->code, open_res.error->message);

    std::array<uint8_t, 16> iv{};
    std::vector<uint8_t> out(len);
    ULONG out_len = 0;
    NTSTATUS st = BCryptDecrypt(
        hkey.h,
        const_cast<PUCHAR>(data),
        static_cast<ULONG>(len),
        nullptr,
        iv.data(),
        static_cast<ULONG>(iv.size()),
        out.data(),
        static_cast<ULONG>(out.size()),
        &out_len,
        0);
    if (!BCRYPT_SUCCESS(st) || out_len != len) {
        return MegaResult<std::vector<uint8_t>>::Err("ERR_MEGA_CRYPTO", "BCryptDecrypt(CBC) failed");
    }
    return MegaResult<std::vector<uint8_t>>::Ok(std::move(out));
}

MegaResult<void> MegaCrypto::Aes128CtrCrypt(
    const std::array<uint8_t, 16>& key,
    const std::array<uint8_t, 8>& nonce,
    uint64_t byte_offset,
    uint8_t* data,
    size_t len) {
    if (len == 0) return MegaResult<void>::Ok();

    UniqueAlgHandle alg;
    UniqueKeyHandle hkey;
    auto open_res = OpenAesKey(BCRYPT_CHAIN_MODE_ECB, key, alg, hkey);
    if (!open_res.ok()) return open_res;

    uint64_t block_index = byte_offset / 16;
    size_t in_block_offset = static_cast<size_t>(byte_offset % 16);

    std::array<uint8_t, 16> counter_block{};
    std::array<uint8_t, 16> keystream_block{};
    std::memcpy(counter_block.data(), nonce.data(), 8);

    size_t pos = 0;
    while (pos < len) {
        // MEGA CTR stores 64-bit big-endian block counter in bytes 8..15
        for (int i = 0; i < 8; ++i) {
            counter_block[15 - i] = static_cast<uint8_t>((block_index >> (i * 8)) & 0xFFu);
        }

        ULONG out_len = 0;
        NTSTATUS st = BCryptEncrypt(
            hkey.h,
            counter_block.data(),
            16,
            nullptr,
            nullptr,
            0,
            keystream_block.data(),
            16,
            &out_len,
            0);
        if (!BCRYPT_SUCCESS(st) || out_len != 16) {
            return MegaResult<void>::Err("ERR_MEGA_CRYPTO", "BCryptEncrypt(CTR) failed");
        }

        size_t take = std::min(len - pos, 16 - in_block_offset);
        for (size_t i = 0; i < take; ++i) {
            data[pos + i] ^= keystream_block[in_block_offset + i];
        }

        pos += take;
        in_block_offset = 0;
        ++block_index;
    }

    return MegaResult<void>::Ok();
}

MegaResult<std::string> MegaCrypto::DecryptNodeName(
    const std::vector<uint8_t>& node_key,
    const std::string& attrs_b64) {
    auto enc_res = Base64UrlDecode(attrs_b64);
    if (!enc_res.ok()) {
        return MegaResult<std::string>::Err(enc_res.error->code, enc_res.error->message);
    }
    const auto& enc = *enc_res.value;
    if (enc.empty() || enc.size() % 16 != 0) {
        return MegaResult<std::string>::Err("ERR_MEGA_ATTRS", "Encrypted attributes have invalid length");
    }

    std::array<uint8_t, 16> aes_key{};
    if (node_key.size() >= 32) {
        for (size_t i = 0; i < 16; ++i) {
            aes_key[i] = node_key[i] ^ node_key[i + 16];
        }
    } else if (node_key.size() >= 16) {
        std::memcpy(aes_key.data(), node_key.data(), 16);
    } else {
        return MegaResult<std::string>::Err("ERR_MEGA_INVALID_KEY", "Node key too short to decrypt attributes");
    }

    auto dec_res = Aes128CbcDecryptZeroIv(aes_key, enc.data(), enc.size());
    if (!dec_res.ok()) {
        return MegaResult<std::string>::Err(dec_res.error->code, dec_res.error->message);
    }

    const auto& dec = *dec_res.value;
    size_t text_end = 0;
    while (text_end < dec.size() && dec[text_end] != 0) {
        ++text_end;
    }
    std::string text(reinterpret_cast<const char*>(dec.data()), text_end);
    if (text.rfind("MEGA{", 0) != 0) {
        return MegaResult<std::string>::Err("ERR_MEGA_BAD_KEY", "Attributes could not be decrypted with provided key");
    }

    std::string json_str = text.substr(4);
    json::Value parsed;
    try {
        parsed = json::Parse(json_str);
    } catch (const std::exception&) {
        return MegaResult<std::string>::Err("ERR_MEGA_ATTRS", "Failed to parse decrypted attributes JSON");
    }
    if (!parsed.is_object() || !parsed.contains("n")) {
        return MegaResult<std::string>::Err("ERR_MEGA_ATTRS", "Decrypted attributes missing filename ('n')");
    }
    std::string name = parsed["n"].as_string();
    if (name.empty()) {
        return MegaResult<std::string>::Err("ERR_MEGA_ATTRS", "Decrypted filename is empty");
    }
    return MegaResult<std::string>::Ok(std::move(name));
}

MegaResult<std::vector<uint8_t>> MegaCrypto::Pbkdf2HmacSha512(
    const std::string& password,
    const uint8_t* salt,
    size_t salt_len,
    uint32_t iterations,
    size_t out_len) {
    UniqueAlgHandle alg;
    NTSTATUS st = BCryptOpenAlgorithmProvider(
        &alg.h, BCRYPT_SHA512_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<std::vector<uint8_t>>::Err("ERR_MEGA_CRYPTO", "BCryptOpenAlgorithmProvider(SHA512 HMAC) failed");
    }

    std::vector<uint8_t> out(out_len);
    st = BCryptDeriveKeyPBKDF2(
        alg.h,
        reinterpret_cast<PUCHAR>(const_cast<char*>(password.data())),
        static_cast<ULONG>(password.size()),
        const_cast<PUCHAR>(salt),
        static_cast<ULONG>(salt_len),
        static_cast<ULONGLONG>(iterations),
        out.data(),
        static_cast<ULONG>(out.size()),
        0);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<std::vector<uint8_t>>::Err("ERR_MEGA_CRYPTO", "BCryptDeriveKeyPBKDF2 failed");
    }
    return MegaResult<std::vector<uint8_t>>::Ok(std::move(out));
}

MegaResult<std::array<uint8_t, 32>> MegaCrypto::HmacSha256(
    const uint8_t* key,
    size_t key_len,
    const uint8_t* data,
    size_t data_len) {
    UniqueAlgHandle alg;
    NTSTATUS st = BCryptOpenAlgorithmProvider(
        &alg.h, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<std::array<uint8_t, 32>>::Err("ERR_MEGA_CRYPTO", "BCryptOpenAlgorithmProvider(SHA256 HMAC) failed");
    }

    UniqueHashHandle hash;
    st = BCryptCreateHash(
        alg.h,
        &hash.h,
        nullptr,
        0,
        const_cast<PUCHAR>(key),
        static_cast<ULONG>(key_len),
        0);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<std::array<uint8_t, 32>>::Err("ERR_MEGA_CRYPTO", "BCryptCreateHash(HMAC-SHA256) failed");
    }

    st = BCryptHashData(hash.h, const_cast<PUCHAR>(data), static_cast<ULONG>(data_len), 0);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<std::array<uint8_t, 32>>::Err("ERR_MEGA_CRYPTO", "BCryptHashData(HMAC-SHA256) failed");
    }

    std::array<uint8_t, 32> out{};
    st = BCryptFinishHash(hash.h, out.data(), static_cast<ULONG>(out.size()), 0);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<std::array<uint8_t, 32>>::Err("ERR_MEGA_CRYPTO", "BCryptFinishHash(HMAC-SHA256) failed");
    }
    return MegaResult<std::array<uint8_t, 32>>::Ok(out);
}

MegaResult<std::array<uint8_t, 32>> MegaCrypto::Sha256(const uint8_t* data, size_t len) {
    UniqueAlgHandle alg;
    NTSTATUS st = BCryptOpenAlgorithmProvider(&alg.h, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<std::array<uint8_t, 32>>::Err("ERR_MEGA_CRYPTO", "BCryptOpenAlgorithmProvider(SHA256) failed");
    }

    UniqueHashHandle hash;
    st = BCryptCreateHash(alg.h, &hash.h, nullptr, 0, nullptr, 0, 0);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<std::array<uint8_t, 32>>::Err("ERR_MEGA_CRYPTO", "BCryptCreateHash(SHA256) failed");
    }

    st = BCryptHashData(hash.h, const_cast<PUCHAR>(data), static_cast<ULONG>(len), 0);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<std::array<uint8_t, 32>>::Err("ERR_MEGA_CRYPTO", "BCryptHashData(SHA256) failed");
    }

    std::array<uint8_t, 32> out{};
    st = BCryptFinishHash(hash.h, out.data(), static_cast<ULONG>(out.size()), 0);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<std::array<uint8_t, 32>>::Err("ERR_MEGA_CRYPTO", "BCryptFinishHash(SHA256) failed");
    }
    return MegaResult<std::array<uint8_t, 32>>::Ok(out);
}

MegaResult<std::string> MegaCrypto::GenerateHashcashToken(const std::string& challenge) {
    // Format: "<version>:<easiness>::<token_b64>"
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= challenge.size()) {
        size_t pos = challenge.find(':', start);
        if (pos == std::string::npos) {
            parts.push_back(challenge.substr(start));
            break;
        }
        parts.push_back(challenge.substr(start, pos - start));
        start = pos + 1;
    }
    if (parts.size() < 4 || parts[0] != "1") {
        return MegaResult<std::string>::Err("ERR_MEGA_HASHCASH", "Unsupported MEGA X-Hashcash challenge format");
    }

    uint32_t easiness = static_cast<uint32_t>(std::stoul(parts[1]));
    uint32_t base = ((easiness & 63u) << 1) + 1u;
    uint32_t shifts = (easiness >> 6) * 7u + 3u;
    if (shifts >= 32) {
        return MegaResult<std::string>::Err("ERR_MEGA_HASHCASH", "Invalid X-Hashcash easiness shift");
    }
    uint32_t threshold = base << shifts;

    auto token_res = Base64UrlDecode(parts[3]);
    if (!token_res.ok() || token_res.value->size() != 48) {
        return MegaResult<std::string>::Err("ERR_MEGA_HASHCASH", "Invalid X-Hashcash token payload");
    }

    constexpr size_t kRepeatCount = 262144;
    std::vector<uint8_t> buffer(4 + kRepeatCount * 48);
    for (size_t i = 0; i < kRepeatCount; ++i) {
        std::memcpy(buffer.data() + 4 + i * 48, token_res.value->data(), 48);
    }

    UniqueAlgHandle alg;
    NTSTATUS st = BCryptOpenAlgorithmProvider(&alg.h, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (!BCRYPT_SUCCESS(st)) {
        return MegaResult<std::string>::Err("ERR_MEGA_CRYPTO", "BCryptOpenAlgorithmProvider(SHA256) failed");
    }

    std::array<uint8_t, 32> digest{};
    while (true) {
        UniqueHashHandle hash;
        st = BCryptCreateHash(alg.h, &hash.h, nullptr, 0, nullptr, 0, 0);
        if (!BCRYPT_SUCCESS(st)) {
            return MegaResult<std::string>::Err("ERR_MEGA_CRYPTO", "BCryptCreateHash(SHA256) failed");
        }
        st = BCryptHashData(hash.h, buffer.data(), static_cast<ULONG>(buffer.size()), 0);
        if (!BCRYPT_SUCCESS(st)) {
            return MegaResult<std::string>::Err("ERR_MEGA_CRYPTO", "BCryptHashData(SHA256) failed");
        }
        st = BCryptFinishHash(hash.h, digest.data(), static_cast<ULONG>(digest.size()), 0);
        if (!BCRYPT_SUCCESS(st)) {
            return MegaResult<std::string>::Err("ERR_MEGA_CRYPTO", "BCryptFinishHash(SHA256) failed");
        }

        uint32_t prefix = (static_cast<uint32_t>(digest[0]) << 24) |
                          (static_cast<uint32_t>(digest[1]) << 16) |
                          (static_cast<uint32_t>(digest[2]) << 8) |
                          static_cast<uint32_t>(digest[3]);
        if (prefix <= threshold) {
            return MegaResult<std::string>::Ok("1:" + parts[3] + ":" + Base64UrlEncode(buffer.data(), 4));
        }

        for (size_t j = 0; j < 4; ++j) {
            if (++buffer[j] != 0) break;
        }
    }
}

bool MegaCrypto::ConstantTimeEqual(const uint8_t* a, const uint8_t* b, size_t len) {
    uint8_t diff = 0;
    for (size_t i = 0; i < len; ++i) {
        diff |= (a[i] ^ b[i]);
    }
    return diff == 0;
}

MegaMetaMac::MegaMetaMac(const std::array<uint8_t, 16>& key, const std::array<uint8_t, 8>& nonce)
    : m_key(key), m_nonce(nonce) {
    std::memcpy(m_current_mac.data(), m_nonce.data(), 8);
    std::memcpy(m_current_mac.data() + 8, m_nonce.data(), 8);
}

MegaResult<void> MegaMetaMac::processBlock(const uint8_t block[16]) {
    for (size_t j = 0; j < 16; ++j) {
        m_current_mac[j] ^= block[j];
    }
    auto enc = MegaCrypto::Aes128EcbEncrypt(m_key, m_current_mac.data(), 16);
    if (!enc.ok()) {
        return MegaResult<void>::Err(enc.error->code, enc.error->message);
    }
    std::memcpy(m_current_mac.data(), enc.value->data(), 16);

    m_pos += 16;
    if (m_pos >= m_pos_next) {
        m_chunk_macs.push_back(m_current_mac);
        std::memcpy(m_current_mac.data(), m_nonce.data(), 8);
        std::memcpy(m_current_mac.data() + 8, m_nonce.data(), 8);
        if (m_increment < 1048576ULL) {
            m_increment += 131072ULL;
        }
        m_pos_next += m_increment;
    }
    return MegaResult<void>::Ok();
}

MegaResult<void> MegaMetaMac::Update(const uint8_t* plaintext, size_t len) {
    if (len == 0) return MegaResult<void>::Ok();

    size_t offset = 0;
    if (m_partial_len > 0) {
        size_t need = std::min(16 - m_partial_len, len);
        std::memcpy(m_partial_block.data() + m_partial_len, plaintext, need);
        m_partial_len += need;
        offset += need;
        if (m_partial_len == 16) {
            auto r = processBlock(m_partial_block.data());
            if (!r.ok()) return r;
            m_partial_len = 0;
        }
    }

    // Batch full 16-byte blocks with a single BCrypt key handle for high throughput
    if (len - offset >= 16) {
        UniqueAlgHandle alg;
        UniqueKeyHandle hkey;
        auto open_res = OpenAesKey(BCRYPT_CHAIN_MODE_ECB, m_key, alg, hkey);
        if (!open_res.ok()) return open_res;

        while (len - offset >= 16) {
            for (size_t j = 0; j < 16; ++j) {
                m_current_mac[j] ^= plaintext[offset + j];
            }
            ULONG out_len = 0;
            std::array<uint8_t, 16> tmp{};
            NTSTATUS st = BCryptEncrypt(
                hkey.h,
                m_current_mac.data(),
                16,
                nullptr,
                nullptr,
                0,
                tmp.data(),
                16,
                &out_len,
                0);
            if (!BCRYPT_SUCCESS(st) || out_len != 16) {
                return MegaResult<void>::Err("ERR_MEGA_CRYPTO", "BCryptEncrypt(MAC) failed");
            }
            m_current_mac = tmp;
            m_pos += 16;
            if (m_pos >= m_pos_next) {
                m_chunk_macs.push_back(m_current_mac);
                std::memcpy(m_current_mac.data(), m_nonce.data(), 8);
                std::memcpy(m_current_mac.data() + 8, m_nonce.data(), 8);
                if (m_increment < 1048576ULL) {
                    m_increment += 131072ULL;
                }
                m_pos_next += m_increment;
            }
            offset += 16;
        }
    }

    if (offset < len) {
        m_partial_len = len - offset;
        std::memcpy(m_partial_block.data(), plaintext + offset, m_partial_len);
    }

    return MegaResult<void>::Ok();
}

MegaResult<std::array<uint8_t, 8>> MegaMetaMac::Finalize() {
    if (m_partial_len > 0) {
        std::memset(m_partial_block.data() + m_partial_len, 0, 16 - m_partial_len);
        auto r = processBlock(m_partial_block.data());
        if (!r.ok()) return MegaResult<std::array<uint8_t, 8>>::Err(r.error->code, r.error->message);
        m_partial_len = 0;
    }

    m_chunk_macs.push_back(m_current_mac);

    std::array<uint8_t, 16> final_mac{};
    UniqueAlgHandle alg;
    UniqueKeyHandle hkey;
    auto open_res = OpenAesKey(BCRYPT_CHAIN_MODE_ECB, m_key, alg, hkey);
    if (!open_res.ok()) {
        return MegaResult<std::array<uint8_t, 8>>::Err(open_res.error->code, open_res.error->message);
    }

    for (const auto& item : m_chunk_macs) {
        for (size_t j = 0; j < 16; ++j) {
            final_mac[j] ^= item[j];
        }
        ULONG out_len = 0;
        std::array<uint8_t, 16> tmp{};
        NTSTATUS st = BCryptEncrypt(
            hkey.h,
            final_mac.data(),
            16,
            nullptr,
            nullptr,
            0,
            tmp.data(),
            16,
            &out_len,
            0);
        if (!BCRYPT_SUCCESS(st) || out_len != 16) {
            return MegaResult<std::array<uint8_t, 8>>::Err("ERR_MEGA_CRYPTO", "BCryptEncrypt(MAC finalize) failed");
        }
        final_mac = tmp;
    }

    std::array<uint8_t, 8> out_mac{};
    for (size_t i = 0; i < 4; ++i) {
        out_mac[i] = final_mac[i] ^ final_mac[i + 4];
        out_mac[i + 4] = final_mac[i + 8] ^ final_mac[i + 12];
    }
    return MegaResult<std::array<uint8_t, 8>>::Ok(out_mac);
}

} // namespace radium::mega
