// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Fail-Closed Network Adapter Route Policy
#include "brisk_engine/network_route_policy.hpp"

#include <cctype>

namespace radium::brisk {

namespace {

bool EqualsIgnoreCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

std::string_view StripBrackets(std::string_view s) noexcept {
    if (s.size() >= 2 && s.front() == '[' && s.back() == ']') {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

bool IsIpv4Literal(std::string_view ip) noexcept {
    int octets = 0;
    size_t i = 0;
    while (i < ip.size()) {
        if (octets >= 4) return false;
        if (!std::isdigit(static_cast<unsigned char>(ip[i]))) return false;
        int val = 0;
        int digits = 0;
        while (i < ip.size() && std::isdigit(static_cast<unsigned char>(ip[i]))) {
            val = val * 10 + (ip[i] - '0');
            if (++digits > 3 || val > 255) return false;
            ++i;
        }
        ++octets;
        if (i < ip.size()) {
            if (ip[i] != '.') return false;
            ++i;
            if (i == ip.size()) return false;
        }
    }
    return octets == 4;
}

bool IsIpv6Literal(std::string_view ip) noexcept {
    if (ip.empty()) return false;
    return ip.find(':') != std::string_view::npos;
}

bool IsLoopbackLiteral(std::string_view raw) noexcept {
    const std::string_view ip = StripBrackets(raw);
    if (ip.empty()) return false;
    if (EqualsIgnoreCase(ip, "localhost")) return true;
    if (ip == "::1" || ip == "0:0:0:0:0:0:0:1") return true;
    if (ip.size() >= 4 && ip.substr(0, 4) == "127." && IsIpv4Literal(ip)) {
        return true;
    }
    return false;
}

} // namespace

NetworkRoutePolicy NetworkRoutePolicy::Any() {
    NetworkRoutePolicy p;
    p.m_mode = RouteMode::kAny;
    return p;
}

NetworkRoutePolicy NetworkRoutePolicy::Bound(NetworkAdapterBinding binding) {
    NetworkRoutePolicy p;
    p.m_mode = RouteMode::kBound;
    p.m_binding = std::move(binding);
    return p;
}

NetworkRoutePolicy NetworkRoutePolicy::Down(std::string label) {
    NetworkRoutePolicy p;
    p.m_mode = RouteMode::kDown;
    p.m_down_label = std::move(label);
    return p;
}

bool NetworkRoutePolicy::AllowsDestinationIp(std::string_view ip_literal) const noexcept {
    if (m_mode == RouteMode::kAny) return true;
    if (m_mode == RouteMode::kDown) return false;

    const std::string_view ip = StripBrackets(ip_literal);
    if (ip.empty()) return false;

    if (!m_binding.bind_loopback_for_tests && IsLoopbackLiteral(ip)) {
        return true;
    }

    if (IsIpv4Literal(ip)) {
        return m_binding.ipv4.has_value() && !m_binding.ipv4->empty();
    }
    if (IsIpv6Literal(ip)) {
        return m_binding.ipv6.has_value() && !m_binding.ipv6->empty();
    }
    // Non-literal hostnames cannot be family-checked before DNS resolution.
    // Permit only if at least one family is bound on the adapter.
    return (m_binding.ipv4.has_value() && !m_binding.ipv4->empty()) ||
           (m_binding.ipv6.has_value() && !m_binding.ipv6->empty());
}

std::optional<std::string> NetworkRoutePolicy::LocalBindAddressFor(std::string_view ip_literal) const {
    if (m_mode != RouteMode::kBound) return std::nullopt;

    const std::string_view ip = StripBrackets(ip_literal);
    if (ip.empty()) return std::nullopt;

    if (!m_binding.bind_loopback_for_tests && IsLoopbackLiteral(ip)) {
        return std::nullopt;
    }

    if (IsIpv4Literal(ip)) {
        if (m_binding.ipv4.has_value() && !m_binding.ipv4->empty()) {
            return m_binding.ipv4;
        }
        return std::nullopt;
    }
    if (IsIpv6Literal(ip)) {
        if (m_binding.ipv6.has_value() && !m_binding.ipv6->empty()) {
            return m_binding.ipv6;
        }
        return std::nullopt;
    }
    return std::nullopt;
}

std::string NetworkRoutePolicy::Describe() const {
    switch (m_mode) {
        case RouteMode::kAny:
            return "Any (system default)";
        case RouteMode::kDown:
            return "Down (kill switch active: " + (m_down_label.empty() ? "unknown" : m_down_label) + ")";
        case RouteMode::kBound: {
            std::string desc = "Bound to " + (m_binding.label.empty() ? m_binding.system_name : m_binding.label);
            if (m_binding.ipv4.has_value()) desc += " v4=" + *m_binding.ipv4;
            if (m_binding.ipv6.has_value()) desc += " v6=" + *m_binding.ipv6;
            return desc;
        }
    }
    return "Unknown";
}

} // namespace radium::brisk
