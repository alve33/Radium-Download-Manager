// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA URL Parser & Protected Link Decoder

#include "mega/mega_url_parser.h"

#include "mega/mega_crypto.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace radium::mega {

namespace {

std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string TrimWhitespace(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

bool IsValidBase64UrlToken(const std::string& s) {
    if (s.empty()) return false;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') ||
            (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '=') {
            continue;
        }
        return false;
    }
    return true;
}

bool ExtractHostAndRest(const std::string& url, std::string& out_host, std::string& out_path_and_hash) {
    std::string trimmed = TrimWhitespace(url);
    std::string lower = ToLowerAscii(trimmed);
    size_t pos = 0;
    if (lower.rfind("https://", 0) == 0) {
        pos = 8;
    } else if (lower.rfind("http://", 0) == 0) {
        pos = 7;
    } else {
        return false;
    }

    size_t slash_pos = trimmed.find('/', pos);
    size_t hash_pos = trimmed.find('#', pos);
    size_t host_end = std::min(slash_pos, hash_pos);
    if (host_end == std::string::npos) {
        out_host = ToLowerAscii(trimmed.substr(pos));
        out_path_and_hash.clear();
    } else {
        out_host = ToLowerAscii(trimmed.substr(pos, host_end - pos));
        out_path_and_hash = trimmed.substr(host_end);
    }

    // Strip optional port
    size_t colon = out_host.find(':');
    if (colon != std::string::npos) {
        out_host = out_host.substr(0, colon);
    }
    if (out_host.rfind("www.", 0) == 0) {
        out_host = out_host.substr(4);
    }
    return out_host == "mega.nz" || out_host == "mega.co.nz";
}

} // namespace

bool MegaUrlParser::IsMegaUrl(const std::string& url) {
    std::string host;
    std::string rest;
    if (!ExtractHostAndRest(url, host, rest)) {
        return false;
    }
    if (rest.empty()) return false;
    return rest.find("/file/") != std::string::npos ||
           rest.find("/folder/") != std::string::npos ||
           rest.find("#!") != std::string::npos ||
           rest.find("#F!") != std::string::npos ||
           rest.find("#P!") != std::string::npos;
}

MegaResult<MegaParsedUrl> MegaUrlParser::ParseUrl(const std::string& url) {
    std::string trimmed = TrimWhitespace(url);
    std::string host;
    std::string rest;
    if (!ExtractHostAndRest(trimmed, host, rest)) {
        return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "URL is not a MEGA link");
    }

    size_t hash_pos = rest.find('#');
    if (hash_pos == std::string::npos) {
        return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "MEGA link is missing fragment (#)");
    }

    std::string path = rest.substr(0, hash_pos);
    std::string fragment = rest.substr(hash_pos); // starts with '#'

    MegaParsedUrl out;
    out.raw_url = trimmed;

    // 1. Password-protected link: https://mega.nz/#P!<payload>
    if (fragment.rfind("#P!", 0) == 0) {
        std::string payload = fragment.substr(3);
        if (!IsValidBase64UrlToken(payload)) {
            return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "Invalid #P! protected link payload");
        }
        auto decoded = MegaCrypto::Base64UrlDecode(payload);
        if (!decoded.ok() || decoded.value->size() < 2) {
            return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "Malformed #P! protected link payload");
        }
        uint8_t kind = (*decoded.value)[1];
        out.type = (kind == 0) ? MegaLinkType::kProtectedFolder : MegaLinkType::kProtectedFile;
        out.protected_payload = payload;
        return MegaResult<MegaParsedUrl>::Ok(std::move(out));
    }

    // 2. Modern format: /file/<handle>#<key> or /folder/<handle>#<key>[/file/<child> | /folder/<child>]
    if (path.rfind("/file/", 0) == 0 || path.rfind("/folder/", 0) == 0) {
        bool is_folder = (path.rfind("/folder/", 0) == 0);
        std::string handle = path.substr(is_folder ? 8 : 6);
        while (!handle.empty() && handle.back() == '/') handle.pop_back();

        if (!IsValidBase64UrlToken(handle)) {
            return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "Invalid MEGA handle in URL");
        }

        std::string frag_body = fragment.substr(1); // after '#'
        std::string key_b64 = frag_body;
        std::string child_handle;

        size_t sub_file = frag_body.find("/file/");
        size_t sub_folder = frag_body.find("/folder/");
        if (sub_file != std::string::npos) {
            key_b64 = frag_body.substr(0, sub_file);
            child_handle = frag_body.substr(sub_file + 6);
        } else if (sub_folder != std::string::npos) {
            key_b64 = frag_body.substr(0, sub_folder);
            child_handle = frag_body.substr(sub_folder + 8);
        }

        while (!child_handle.empty() && child_handle.back() == '/') child_handle.pop_back();

        if (!IsValidBase64UrlToken(key_b64)) {
            return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "MEGA link is missing or has invalid decryption key");
        }
        if (!child_handle.empty() && !IsValidBase64UrlToken(child_handle)) {
            return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "Invalid child handle in MEGA folder URL");
        }

        out.type = is_folder ? MegaLinkType::kFolder : MegaLinkType::kFile;
        out.handle = std::move(handle);
        out.key_b64 = std::move(key_b64);
        out.child_handle = std::move(child_handle);
        return MegaResult<MegaParsedUrl>::Ok(std::move(out));
    }

    // 3. Legacy format: #!<handle>!<key> or #F!<handle>!<key>[!<child_handle>]
    if (fragment.rfind("#!", 0) == 0 || fragment.rfind("#F!", 0) == 0) {
        bool is_folder = (fragment.rfind("#F!", 0) == 0);
        std::string body = fragment.substr(is_folder ? 3 : 2);
        std::vector<std::string> parts;
        size_t pos = 0;
        while (pos <= body.size()) {
            size_t bang = body.find('!', pos);
            if (bang == std::string::npos) {
                parts.push_back(body.substr(pos));
                break;
            }
            parts.push_back(body.substr(pos, bang - pos));
            pos = bang + 1;
        }

        if (parts.size() < 2 || parts.size() > (is_folder ? 3u : 2u)) {
            return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "Invalid legacy MEGA link arguments");
        }
        if (!IsValidBase64UrlToken(parts[0]) || !IsValidBase64UrlToken(parts[1])) {
            return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "Invalid handle or key in legacy MEGA link");
        }
        if (parts.size() == 3 && !parts[2].empty() && !IsValidBase64UrlToken(parts[2])) {
            return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "Invalid child handle in legacy MEGA folder link");
        }

        out.type = is_folder ? MegaLinkType::kFolder : MegaLinkType::kFile;
        out.handle = std::move(parts[0]);
        out.key_b64 = std::move(parts[1]);
        if (parts.size() == 3) {
            out.child_handle = std::move(parts[2]);
        }
        return MegaResult<MegaParsedUrl>::Ok(std::move(out));
    }

    return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "Unrecognized MEGA link format");
}

MegaResult<MegaParsedUrl> MegaUrlParser::DecryptProtectedUrl(
    const MegaParsedUrl& protected_url,
    const std::string& password) {
    if (!protected_url.is_protected()) {
        return MegaResult<MegaParsedUrl>::Ok(protected_url);
    }
    if (password.empty()) {
        return MegaResult<MegaParsedUrl>::Err(
            "ERR_MEGA_PASSWORD_REQUIRED",
            "This MEGA link is password-protected; a password is required");
    }

    auto decoded_res = MegaCrypto::Base64UrlDecode(protected_url.protected_payload);
    if (!decoded_res.ok()) {
        return MegaResult<MegaParsedUrl>::Err(decoded_res.error->code, decoded_res.error->message);
    }
    const auto& decoded = *decoded_res.value;
    if (decoded.size() < 2) {
        return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "Protected MEGA link payload too short");
    }

    uint8_t algorithm = decoded[0];
    uint8_t kind = decoded[1];
    bool is_folder = false;
    size_t key_size = 0;
    if (kind == 0) {
        is_folder = true;
        key_size = 16;
    } else if (kind == 1) {
        is_folder = false;
        key_size = 32;
    } else {
        return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "Unknown protected MEGA link kind");
    }

    // Header (2) + handle (6) + salt (32) + key (16 or 32) + mac (32) = 72 + key_size
    if (decoded.size() < 72 + key_size) {
        return MegaResult<MegaParsedUrl>::Err("ERR_MEGA_INVALID_URL", "Protected MEGA link payload truncated");
    }

    const uint8_t* handle_bytes = decoded.data() + 2;
    const uint8_t* salt = decoded.data() + 8;
    const uint8_t* enc_key = decoded.data() + 40;
    const uint8_t* mac = decoded.data() + 40 + key_size;

    auto pbkdf_res = MegaCrypto::Pbkdf2HmacSha512(password, salt, 32, 100000, 64);
    if (!pbkdf_res.ok()) {
        return MegaResult<MegaParsedUrl>::Err(pbkdf_res.error->code, pbkdf_res.error->message);
    }
    const auto& dec_key = *pbkdf_res.value;

    std::array<uint8_t, 32> computed_mac{};
    if (algorithm == 1) {
        auto h = MegaCrypto::HmacSha256(decoded.data(), 40 + key_size, dec_key.data() + 32, 32);
        if (!h.ok()) return MegaResult<MegaParsedUrl>::Err(h.error->code, h.error->message);
        computed_mac = *h.value;
    } else if (algorithm == 2) {
        auto h = MegaCrypto::HmacSha256(dec_key.data() + 32, 32, decoded.data(), 40 + key_size);
        if (!h.ok()) return MegaResult<MegaParsedUrl>::Err(h.error->code, h.error->message);
        computed_mac = *h.value;
    } else {
        return MegaResult<MegaParsedUrl>::Err(
            "ERR_MEGA_UNSUPPORTED_ALG",
            "Unsupported protected MEGA link algorithm version " + std::to_string(algorithm));
    }

    if (!MegaCrypto::ConstantTimeEqual(computed_mac.data(), mac, 32)) {
        return MegaResult<MegaParsedUrl>::Err(
            "ERR_MEGA_WRONG_PASSWORD",
            "Incorrect password for protected MEGA link");
    }

    std::vector<uint8_t> derived_key(key_size);
    for (size_t i = 0; i < key_size; ++i) {
        derived_key[i] = enc_key[i] ^ dec_key[i];
    }

    MegaParsedUrl out;
    out.type = is_folder ? MegaLinkType::kFolder : MegaLinkType::kFile;
    out.handle = MegaCrypto::Base64UrlEncode(handle_bytes, 6);
    out.key_b64 = MegaCrypto::Base64UrlEncode(derived_key.data(), derived_key.size());
    out.raw_url = protected_url.raw_url;
    return MegaResult<MegaParsedUrl>::Ok(std::move(out));
}

} // namespace radium::mega
