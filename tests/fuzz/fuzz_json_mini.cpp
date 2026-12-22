// SPDX-License-Identifier: GPL-3.0-or-later
#include "common/json_mini.hpp"
#include <cstdint>
#include <cstddef>
#include <stdexcept>
#include <string>

static void RunJsonMiniRegressionChecks() {
    auto expect_throw = [](const std::string& input, const char* label) {
        bool threw = false;
        try {
            (void)radium::json::Parse(input);
        } catch (const std::exception&) {
            threw = true;
        }
        if (!threw) {
            throw std::runtime_error(std::string("json_mini regression failed: expected throw for ") + label);
        }
    };

    // Valid UTF-16 surrogate pair -> 4-byte UTF-8 U+1F600 (F0 9F 98 80)
    auto emoji = radium::json::Parse(R"("\uD83D\uDE00")");
    if (emoji.as_string() != "\xF0\x9F\x98\x80") {
        throw std::runtime_error("json_mini failed to decode surrogate pair U+1F600");
    }

    // Lone surrogates must fail
    expect_throw(R"("\uD83D")", "lone high surrogate");
    expect_throw(R"("\uD83Dabc")", "high surrogate without low escape");
    expect_throw(R"("\uD83D\u0041")", "high surrogate with non-low surrogate");
    expect_throw(R"("\uDE00")", "lone low surrogate");

    // Malformed \u escapes
    expect_throw(R"("\u00zz")", "non-hex unicode escape");
    expect_throw(R"("\u123")", "truncated unicode escape");

    // Unescaped control chars (< 0x20)
    expect_throw(std::string("\"hello\x01world\""), "unescaped 0x01 control char");
    expect_throw(std::string("\"line1\nline2\""), "unescaped newline control char");

    // Malformed numbers
    expect_throw("1.2.3e+-5", "malformed float 1.2.3e+-5");
    expect_throw("01", "leading zero integer");
    expect_throw("1.", "trailing dot float");
    expect_throw("1e", "empty exponent");
    expect_throw("1e+", "sign-only exponent");
    expect_throw("-01", "negative leading zero");

    // Deep nesting must throw instead of overflowing stack
    std::string deep_open(100, '[');
    std::string deep_close(100, ']');
    expect_throw(deep_open + deep_close, "excessive nesting depth");

    // uint64_t preservation above INT64_MAX
    constexpr uint64_t kBigU64 = 18446744073709551615ULL;
    radium::json::Value big_v(kBigU64);
    if (!big_v.is_uint64() || big_v.as_uint64() != kBigU64) {
        throw std::runtime_error("json_mini failed to preserve uint64_t value");
    }
    auto parsed_u64 = radium::json::Parse("18446744073709551615");
    if (!parsed_u64.is_uint64() || parsed_u64.as_uint64() != kBigU64) {
        throw std::runtime_error("json_mini failed to parse uint64_t literal");
    }
}

extern "C" int FuzzJsonMiniOneInput(const uint8_t* data, size_t size) {
    static const bool kChecksRan = []() {
        RunJsonMiniRegressionChecks();
        return true;
    }();
    (void)kChecksRan;
    if (!data || size > 1024 * 1024) return 0;
    std::string s(reinterpret_cast<const char*>(data), size);
    try {
        auto v = radium::json::Parse(s);
        (void)v.dump();
    } catch (const std::exception&) {
    }
    return 0;
}

#ifndef RADIUM_FUZZ_NO_MAIN
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    return FuzzJsonMiniOneInput(data, size);
}
#endif
