// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Cross-Device LAN "Send to Device" Handover Protocol (Windows-only C++20)
#pragma once

#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

#include "common/json_mini.hpp"

namespace radium::remote::lan {

inline constexpr uint16_t kDefaultDiscoveryPort = 49876;
inline constexpr std::string_view kBeaconMagic = "RDM1";

struct DiscoveredDevice {
    std::string device_name;
    std::string ip_address;
    uint16_t http_port{0};
    std::string version;
    bool pairing_required{true};
};

struct HandoffPayload {
    std::string url;
    std::string file_name;
    std::string referrer;
    std::string pairing_token;
};

inline bool IsAllowedHandoffUrl(std::string_view url) {
    return url.rfind("https://", 0) == 0 ||
           url.rfind("http://", 0) == 0 ||
           url.rfind("magnet:?", 0) == 0;
}

inline bool ConstantTimeEquals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

// Encodes compact UDP beacon: "RDM1|<port>|<version>|<pairing:0|1>|<device_name>"
inline std::string EncodeDiscoveryBeacon(uint16_t http_port,
                                         std::string_view version,
                                         std::string_view device_name,
                                         bool pairing_required = true) {
    std::string clean_name(device_name);
    for (char& c : clean_name) {
        if (c == '|' || c == '\n' || c == '\r') c = '_';
    }
    if (clean_name.size() > 64) clean_name.resize(64);
    std::ostringstream oss;
    oss << kBeaconMagic << '|' << http_port << '|' << version << '|'
        << (pairing_required ? '1' : '0') << '|' << clean_name;
    return oss.str();
}

inline std::optional<DiscoveredDevice> DecodeDiscoveryBeacon(std::string_view packet,
                                                             std::string_view sender_ip) {
    if (packet.size() < 10 || packet.substr(0, 5) != "RDM1|") return std::nullopt;
    const auto p1 = packet.find('|', 5);
    if (p1 == std::string_view::npos) return std::nullopt;
    const auto p2 = packet.find('|', p1 + 1);
    if (p2 == std::string_view::npos) return std::nullopt;
    const auto p3 = packet.find('|', p2 + 1);
    if (p3 == std::string_view::npos) return std::nullopt;

    uint32_t port = 0;
    for (char c : packet.substr(5, p1 - 5)) {
        if (c < '0' || c > '9') return std::nullopt;
        port = port * 10 + static_cast<uint32_t>(c - '0');
        if (port > 65535) return std::nullopt;
    }
    if (port == 0) return std::nullopt;

    DiscoveredDevice dev;
    dev.http_port = static_cast<uint16_t>(port);
    dev.version = std::string(packet.substr(p1 + 1, p2 - p1 - 1));
    dev.pairing_required = (packet.substr(p2 + 1, p3 - p2 - 1) == "1");
    dev.device_name = std::string(packet.substr(p3 + 1));
    dev.ip_address = std::string(sender_ip);
    if (dev.device_name.empty()) return std::nullopt;
    return dev;
}

inline std::string SerializeHandoffRequest(const HandoffPayload& p) {
    json::Object o;
    o["url"] = p.url;
    o["fileName"] = p.file_name;
    o["referrer"] = p.referrer;
    o["token"] = p.pairing_token;
    return json::Value(std::move(o)).dump();
}

inline std::optional<HandoffPayload> ParseAndVerifyHandoffRequest(
    const std::string& json_body,
    std::string_view expected_token) {
    json::Value root = json::Parse(json_body);
    if (!root.is_object()) return std::nullopt;
    const std::string tok = root["token"].as_string();
    if (!expected_token.empty() && !ConstantTimeEquals(tok, expected_token)) {
        return std::nullopt;
    }
    const std::string url = root["url"].as_string();
    if (!IsAllowedHandoffUrl(url)) return std::nullopt;
    HandoffPayload out;
    out.url = url;
    out.file_name = root["fileName"].as_string();
    out.referrer = root["referrer"].as_string();
    out.pairing_token = tok;
    return out;
}

} // namespace radium::remote::lan
