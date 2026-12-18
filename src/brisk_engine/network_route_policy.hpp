// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Fail-Closed Network Adapter Route Policy
// Inspired by MDM's crates/engine/src/net.rs (bind sockets to adapter or fail closed).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace radium::brisk {

enum class RouteMode {
    kAny,
    kBound,
    kDown
};

struct NetworkAdapterBinding {
    std::string label;
    std::string system_name;
    uint32_t interface_index{0};
    std::optional<std::string> ipv4;
    std::optional<std::string> ipv6;
    bool bind_loopback_for_tests{false};
};

class NetworkRoutePolicy {
public:
    static NetworkRoutePolicy Any();
    static NetworkRoutePolicy Bound(NetworkAdapterBinding binding);
    static NetworkRoutePolicy Down(std::string label);

    RouteMode Mode() const noexcept { return m_mode; }
    bool IsAny() const noexcept { return m_mode == RouteMode::kAny; }
    bool IsDown() const noexcept { return m_mode == RouteMode::kDown; }

    // Checks whether connecting to the given IP literal or hostname is permitted.
    // Fails closed when mode is kDown or when the bound adapter lacks the address family.
    bool AllowsDestinationIp(std::string_view ip_literal) const noexcept;

    // Returns the local source address to bind for `ip_literal`, or std::nullopt
    // when unconstrained (kAny), exempted loopback, or disallowed.
    std::optional<std::string> LocalBindAddressFor(std::string_view ip_literal) const;

    std::string Describe() const;

private:
    RouteMode m_mode{RouteMode::kAny};
    NetworkAdapterBinding m_binding{};
    std::string m_down_label;
};

} // namespace radium::brisk
