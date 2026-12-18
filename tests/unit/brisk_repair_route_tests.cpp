// SPDX-License-Identifier: Apache-2.0
#include "brisk_engine/network_route_policy.hpp"
#include "brisk_engine/range_repair.hpp"

#include <cstdlib>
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

void TestBuildRepairSegments() {
    using namespace radium::brisk;

    Check(!BuildRepairSegments(0, {{0, 10}}).has_value(), "zero-size file returns nullopt");
    Check(!BuildRepairSegments(1000, {}).has_value(), "empty bad ranges returns nullopt");
    Check(!BuildRepairSegments(1000, {{500, 500}, {1200, 1500}}).has_value(), "empty/oob ranges return nullopt");

    auto single = BuildRepairSegments(1000, {{200, 300}}, 64);
    Check(single.has_value() && single->size() == 3, "single middle range yields 3 segments");
    if (single.has_value() && single->size() == 3) {
        Check((*single)[0].start == 0 && (*single)[0].cursor == 136 && (*single)[0].end == 136, "prefix intact up to overlap");
        Check((*single)[1].start == 136 && (*single)[1].cursor == 200 && (*single)[1].end == 300, "damaged segment carries 64B overlap");
        Check((*single)[2].start == 300 && (*single)[2].cursor == 1000 && (*single)[2].end == 1000, "suffix intact");
    }

    auto merged = BuildRepairSegments(1000, {{100, 200}, {180, 250}, {250, 260}}, 16);
    Check(merged.has_value() && merged->size() == 3, "overlapping/adjacent ranges merge");
    if (merged.has_value() && merged->size() == 3) {
        Check((*merged)[1].start == 84 && (*merged)[1].cursor == 100 && (*merged)[1].end == 260, "merged bounds correct");
    }

    auto clamped_overlap = BuildRepairSegments(500, {{10, 20}, {30, 50}}, 64);
    Check(clamped_overlap.has_value() && clamped_overlap->size() == 3, "overlap clamps against previous segment");
    if (clamped_overlap.has_value() && clamped_overlap->size() == 3) {
        Check((*clamped_overlap)[0].start == 0 && (*clamped_overlap)[0].cursor == 10 && (*clamped_overlap)[0].end == 20, "first starts at 0");
        Check((*clamped_overlap)[1].start == 20 && (*clamped_overlap)[1].cursor == 30 && (*clamped_overlap)[1].end == 50, "second overlap clamped to 20");
        Check((*clamped_overlap)[2].start == 50 && (*clamped_overlap)[2].cursor == 500 && (*clamped_overlap)[2].end == 500, "trailing suffix intact");
    }

    auto full = BuildRepairSegments(256, {{0, 999}}, 64);
    Check(full.has_value() && full->size() == 1, "full-file damage yields 1 segment");
    if (full.has_value() && full->size() == 1) {
        Check((*full)[0].start == 0 && (*full)[0].cursor == 0 && (*full)[0].end == 256, "full-file clamped to total_size");
    }
}

void TestPrepareAndCommitRepair() {
    using namespace radium::brisk;

    const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_repair_route_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);

    const auto final_path = tmp_dir / "archive.zip";
    const auto part_path = tmp_dir / "archive.zip.part";
    const auto state_path = tmp_dir / "archive.zip.state.json";

    {
        std::ofstream f(final_path, std::ios::binary);
        f << std::string(512, 'A');
    }

    auto bad_size = PrepareDamagedFileRepair(final_path, part_path, state_path, 999, 0, {{100, 150}});
    Check(!bad_size.ok(), "size mismatch rejected");

    auto ok_plan = PrepareDamagedFileRepair(final_path, part_path, state_path, 512, 0, {{100, 150}}, 32);
    Check(ok_plan.ok() && ok_plan.value.has_value(), "valid repair plan prepared");
    if (ok_plan.ok() && ok_plan.value.has_value()) {
        Check(ok_plan.value->bytes_to_refetch == 50, "bytes_to_refetch equals bad range length");
        auto committed = CommitRepairStateBeforeRename(*ok_plan.value, "{\"repair\":true}");
        Check(committed.ok(), "state written before rename succeeds");
        Check(std::filesystem::exists(state_path), "state file exists");
        Check(std::filesystem::exists(part_path), "part file exists");
        Check(!std::filesystem::exists(final_path), "final file renamed away");
    }

    // Recreate final file while part exists -> must refuse
    {
        std::ofstream f(final_path, std::ios::binary);
        f << std::string(512, 'B');
    }
    auto part_exists = PrepareDamagedFileRepair(final_path, part_path, state_path, 512, 0, {{100, 150}});
    Check(!part_exists.ok(), "existing part file rejected");

    std::filesystem::remove_all(tmp_dir, ec);
}

void TestNetworkRoutePolicy() {
    using namespace radium::brisk;

    auto any = NetworkRoutePolicy::Any();
    Check(any.IsAny(), "Any isAny");
    Check(any.AllowsDestinationIp("93.184.216.34"), "Any allows IPv4");
    Check(any.AllowsDestinationIp("2606:2800:220:1:248:1893:25c8:1946"), "Any allows IPv6");
    Check(!any.LocalBindAddressFor("93.184.216.34").has_value(), "Any does not bind");

    auto down = NetworkRoutePolicy::Down("wg0");
    Check(down.IsDown(), "Down isDown");
    Check(!down.AllowsDestinationIp("93.184.216.34"), "Down rejects IPv4");
    Check(!down.AllowsDestinationIp("127.0.0.1"), "Down rejects loopback (fail-closed)");

    NetworkAdapterBinding v4_only;
    v4_only.label = "ProtonVPN";
    v4_only.ipv4 = "10.2.0.2";
    auto bound_v4 = NetworkRoutePolicy::Bound(v4_only);
    Check(bound_v4.AllowsDestinationIp("1.1.1.1"), "v4-only allows IPv4");
    Check(!bound_v4.AllowsDestinationIp("2606:4700:4700::1111"), "v4-only rejects IPv6");
    Check(bound_v4.LocalBindAddressFor("1.1.1.1") == std::optional<std::string>("10.2.0.2"), "v4 bind addr returned");
    Check(bound_v4.AllowsDestinationIp("127.0.0.1"), "loopback exempted by default");
    Check(!bound_v4.LocalBindAddressFor("127.0.0.1").has_value(), "loopback not bound by default");

    NetworkAdapterBinding v6_only;
    v6_only.label = "IPv6Only";
    v6_only.ipv6 = "fd00::2";
    auto bound_v6 = NetworkRoutePolicy::Bound(v6_only);
    Check(bound_v6.AllowsDestinationIp("2606:4700:4700::1111"), "v6-only allows IPv6");
    Check(!bound_v6.AllowsDestinationIp("1.1.1.1"), "v6-only rejects IPv4");
    Check(bound_v6.LocalBindAddressFor("[2606:4700:4700::1111]") == std::optional<std::string>("fd00::2"), "bracketed v6 bind addr returned");
}

} // namespace

int main() {
    TestBuildRepairSegments();
    TestPrepareAndCommitRepair();
    TestNetworkRoutePolicy();

    if (g_failures != 0) {
        std::cerr << g_failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "All brisk_repair_route_tests passed.\n";
    return 0;
}
