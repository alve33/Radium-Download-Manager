// SPDX-License-Identifier: Apache-2.0
// Lightweight, RFC 8259 compliant JSON parser & builder for Radium IPC & meta.json
#pragma once

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <locale>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace radium::json {

struct Value;
using Object = std::map<std::string, Value>;
using Array = std::vector<Value>;

struct Value {
    using Variant = std::variant<std::nullptr_t, bool, double, int64_t, uint64_t, std::string, Array, Object>;
    Variant data{nullptr};

    Value() : data(nullptr) {}
    Value(std::nullptr_t) : data(nullptr) {}
    Value(bool b) : data(b) {}
    Value(int i) : data(static_cast<int64_t>(i)) {}
    Value(int64_t i) : data(i) {}
    Value(uint64_t i) : data(i) {}
    Value(uint32_t i) : data(static_cast<int64_t>(i)) {}
    Value(double d) : data(d) {}
    Value(const char* s) : data(std::string(s ? s : "")) {}
    Value(std::string s) : data(std::move(s)) {}
    Value(Array a) : data(std::move(a)) {}
    Value(Object o) : data(std::move(o)) {}

    bool is_null() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool is_bool() const { return std::holds_alternative<bool>(data); }
    bool is_number() const {
        return std::holds_alternative<int64_t>(data) ||
               std::holds_alternative<uint64_t>(data) ||
               std::holds_alternative<double>(data);
    }
    bool is_uint64() const { return std::holds_alternative<uint64_t>(data); }
    bool is_string() const { return std::holds_alternative<std::string>(data); }
    bool is_array() const { return std::holds_alternative<Array>(data); }
    bool is_object() const { return std::holds_alternative<Object>(data); }

    bool as_bool(bool def = false) const {
        if (auto* p = std::get_if<bool>(&data)) return *p;
        return def;
    }
    int64_t as_int64(int64_t def = 0) const {
        if (auto* p = std::get_if<int64_t>(&data)) return *p;
        if (auto* p = std::get_if<uint64_t>(&data)) {
            if (*p <= static_cast<uint64_t>((std::numeric_limits<int64_t>::max)())) {
                return static_cast<int64_t>(*p);
            }
            return def;
        }
        if (auto* p = std::get_if<double>(&data)) return static_cast<int64_t>(*p);
        return def;
    }
    uint64_t as_uint64(uint64_t def = 0) const {
        if (auto* p = std::get_if<uint64_t>(&data)) return *p;
        if (auto* p = std::get_if<int64_t>(&data)) {
            return *p >= 0 ? static_cast<uint64_t>(*p) : def;
        }
        if (auto* p = std::get_if<double>(&data)) {
            return (*p >= 0.0 && std::isfinite(*p)) ? static_cast<uint64_t>(*p) : def;
        }
        return def;
    }
    double as_double(double def = 0.0) const {
        if (auto* p = std::get_if<double>(&data)) return *p;
        if (auto* p = std::get_if<int64_t>(&data)) return static_cast<double>(*p);
        if (auto* p = std::get_if<uint64_t>(&data)) return static_cast<double>(*p);
        return def;
    }
    std::string as_string(const std::string& def = "") const {
        if (auto* p = std::get_if<std::string>(&data)) return *p;
        return def;
    }
    const Array& as_array() const {
        static const Array kEmpty;
        if (auto* p = std::get_if<Array>(&data)) return *p;
        return kEmpty;
    }
    const Object& as_object() const {
        static const Object kEmpty;
        if (auto* p = std::get_if<Object>(&data)) return *p;
        return kEmpty;
    }
    Object& mutable_object() {
        if (!is_object()) data = Object{};
        return std::get<Object>(data);
    }
    Array& mutable_array() {
        if (!is_array()) data = Array{};
        return std::get<Array>(data);
    }

    const Value& operator[](const std::string& key) const {
        static const Value kNull;
        if (auto* o = std::get_if<Object>(&data)) {
            auto it = o->find(key);
            if (it != o->end()) return it->second;
        }
        return kNull;
    }
    Value& operator[](const std::string& key) {
        return mutable_object()[key];
    }
    bool contains(const std::string& key) const {
        if (auto* o = std::get_if<Object>(&data)) {
            return o->find(key) != o->end();
        }
        return false;
    }

    static std::string EscapeString(const std::string& s) {
        std::ostringstream oss;
        oss << '"';
        for (unsigned char c : s) {
            switch (c) {
                case '"': oss << "\\\""; break;
                case '\\': oss << "\\\\"; break;
                case '\b': oss << "\\b"; break;
                case '\f': oss << "\\f"; break;
                case '\n': oss << "\\n"; break;
                case '\r': oss << "\\r"; break;
                case '\t': oss << "\\t"; break;
                default:
                    if (c < 0x20) {
                        char buf[8];
                        snprintf(buf, sizeof(buf), "\\u%04x", c);
                        oss << buf;
                    } else {
                        oss << static_cast<char>(c);
                    }
            }
        }
        oss << '"';
        return oss.str();
    }

    std::string dump() const {
        if (is_null()) return "null";
        if (auto* b = std::get_if<bool>(&data)) return *b ? "true" : "false";
        if (auto* i = std::get_if<int64_t>(&data)) return std::to_string(*i);
        if (auto* u = std::get_if<uint64_t>(&data)) return std::to_string(*u);
        if (auto* d = std::get_if<double>(&data)) {
            if (std::isnan(*d) || std::isinf(*d)) return "0";
            std::ostringstream oss;
            oss.imbue(std::locale::classic());
            oss << *d;
            return oss.str();
        }
        if (auto* s = std::get_if<std::string>(&data)) return EscapeString(*s);
        if (auto* a = std::get_if<Array>(&data)) {
            std::ostringstream oss;
            oss << '[';
            for (size_t idx = 0; idx < a->size(); ++idx) {
                if (idx > 0) oss << ',';
                oss << (*a)[idx].dump();
            }
            oss << ']';
            return oss.str();
        }
        if (auto* o = std::get_if<Object>(&data)) {
            std::ostringstream oss;
            oss << '{';
            bool first = true;
            for (const auto& [k, v] : *o) {
                if (!first) oss << ',';
                first = false;
                oss << EscapeString(k) << ':' << v.dump();
            }
            oss << '}';
            return oss.str();
        }
        return "null";
    }
};

class Parser {
public:
    explicit Parser(std::string_view src) : m_src(src) {}

    Value Parse() {
        SkipWs();
        Value v = ParseValue();
        SkipWs();
        if (m_pos != m_src.size()) {
            throw std::runtime_error("Trailing characters in JSON");
        }
        return v;
    }

private:
    static constexpr size_t kMaxDepth = 64;
    static constexpr size_t kMaxValues = 100000;
    std::string_view m_src;
    size_t m_pos{0};
    size_t m_depth{0};
    size_t m_value_count{0};

    void SkipWs() {
        while (m_pos < m_src.size()) {
            char c = m_src[m_pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++m_pos;
            } else {
                break;
            }
        }
    }

    char Peek() const {
        if (m_pos >= m_src.size()) throw std::runtime_error("Unexpected end of JSON");
        return m_src[m_pos];
    }

    char Get() {
        char c = Peek();
        ++m_pos;
        return c;
    }

    Value ParseValue() {
        if (++m_value_count > kMaxValues) throw std::runtime_error("JSON value count exceeded");
        SkipWs();
        char c = Peek();
        if (c == '{') return ParseObject();
        if (c == '[') return ParseArray();
        if (c == '"') return Value(ParseString());
        if (c == 't' || c == 'f') return ParseBool();
        if (c == 'n') return ParseNull();
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return ParseNumber();
        throw std::runtime_error("Invalid JSON value token");
    }

    Value ParseObject() {
        if (++m_depth > kMaxDepth) throw std::runtime_error("JSON nesting depth exceeded");
        struct DepthGuard { size_t& d; ~DepthGuard() { --d; } } dg{m_depth};
        Get(); // '{'
        SkipWs();
        Object obj;
        if (Peek() == '}') {
            Get();
            return Value(std::move(obj));
        }
        while (true) {
            SkipWs();
            if (Peek() != '"') throw std::runtime_error("Expected string key in JSON object");
            std::string key = ParseString();
            SkipWs();
            if (Get() != ':') throw std::runtime_error("Expected ':' in JSON object");
            SkipWs();
            obj[std::move(key)] = ParseValue();
            SkipWs();
            char sep = Get();
            if (sep == '}') break;
            if (sep != ',') throw std::runtime_error("Expected ',' or '}' in JSON object");
        }
        return Value(std::move(obj));
    }

    Value ParseArray() {
        if (++m_depth > kMaxDepth) throw std::runtime_error("JSON nesting depth exceeded");
        struct DepthGuard { size_t& d; ~DepthGuard() { --d; } } dg{m_depth};
        Get(); // '['
        SkipWs();
        Array arr;
        if (Peek() == ']') {
            Get();
            return Value(std::move(arr));
        }
        while (true) {
            SkipWs();
            arr.push_back(ParseValue());
            SkipWs();
            char sep = Get();
            if (sep == ']') break;
            if (sep != ',') throw std::runtime_error("Expected ',' or ']' in JSON array");
        }
        return Value(std::move(arr));
    }

    static uint32_t HexDigitValue(char c) {
        if (c >= '0' && c <= '9') return static_cast<uint32_t>(c - '0');
        if (c >= 'a' && c <= 'f') return static_cast<uint32_t>(10 + (c - 'a'));
        if (c >= 'A' && c <= 'F') return static_cast<uint32_t>(10 + (c - 'A'));
        throw std::runtime_error("Invalid hex digit in \\u escape");
    }

    uint32_t ParseHex4() {
        if (m_pos + 4 > m_src.size()) throw std::runtime_error("Truncated \\u escape");
        uint32_t val = 0;
        for (int i = 0; i < 4; ++i) {
            val = (val << 4) | HexDigitValue(m_src[m_pos + i]);
        }
        m_pos += 4;
        return val;
    }

    static void AppendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            throw std::runtime_error("Unicode code point out of range");
        }
    }

    std::string ParseString() {
        if (Get() != '"') throw std::runtime_error("Expected '\"'");
        std::string out;
        while (true) {
            char c = Get();
            if (c == '"') break;
            if (static_cast<unsigned char>(c) < 0x20) {
                throw std::runtime_error("Unescaped control character in JSON string");
            }
            if (c == '\\') {
                char esc = Get();
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = ParseHex4();
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (m_pos + 2 > m_src.size() || m_src[m_pos] != '\\' || m_src[m_pos + 1] != 'u') {
                                throw std::runtime_error("Unpaired high surrogate in JSON string");
                            }
                            m_pos += 2;
                            uint32_t low = ParseHex4();
                            if (low < 0xDC00 || low > 0xDFFF) {
                                throw std::runtime_error("Invalid low surrogate in JSON string");
                            }
                            cp = 0x10000u + ((cp - 0xD800u) << 10) + (low - 0xDC00u);
                        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                            throw std::runtime_error("Unpaired low surrogate in JSON string");
                        }
                        AppendUtf8(out, cp);
                        break;
                    }
                    default:
                        throw std::runtime_error("Invalid escape sequence in JSON string");
                }
            } else {
                out.push_back(c);
            }
        }
        return out;
    }

    Value ParseBool() {
        if (m_src.substr(m_pos, 4) == "true") {
            m_pos += 4;
            return Value(true);
        }
        if (m_src.substr(m_pos, 5) == "false") {
            m_pos += 5;
            return Value(false);
        }
        throw std::runtime_error("Invalid boolean literal");
    }

    Value ParseNull() {
        if (m_src.substr(m_pos, 4) == "null") {
            m_pos += 4;
            return Value(nullptr);
        }
        throw std::runtime_error("Invalid null literal");
    }

    static bool IsAsciiDigit(char c) {
        return c >= '0' && c <= '9';
    }

    static double ParseDoubleClassic(std::string_view token) {
        const char* begin = token.data();
        const char* end = begin + token.size();
#if defined(_MSC_VER) || (defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L)
        double d = 0.0;
        auto [ptr, ec] = std::from_chars(begin, end, d);
        if (ec != std::errc{} || ptr != end || !std::isfinite(d)) {
            throw std::runtime_error("Invalid or out-of-range JSON number");
        }
        return d;
#else
        std::string s(token);
        std::istringstream iss(s);
        iss.imbue(std::locale::classic());
        double d = 0.0;
        if (!(iss >> d) || iss.peek() != std::char_traits<char>::eof() || !std::isfinite(d)) {
            throw std::runtime_error("Invalid or out-of-range JSON number");
        }
        return d;
#endif
    }

    Value ParseNumber() {
        size_t start = m_pos;
        bool is_negative = false;
        if (m_src[m_pos] == '-') {
            is_negative = true;
            ++m_pos;
        }
        if (m_pos >= m_src.size()) throw std::runtime_error("Invalid JSON number");
        if (m_src[m_pos] == '0') {
            ++m_pos;
        } else if (m_src[m_pos] >= '1' && m_src[m_pos] <= '9') {
            while (m_pos < m_src.size() && IsAsciiDigit(m_src[m_pos])) ++m_pos;
        } else {
            throw std::runtime_error("Invalid JSON number");
        }

        bool is_float = false;
        if (m_pos < m_src.size() && m_src[m_pos] == '.') {
            is_float = true;
            ++m_pos;
            if (m_pos >= m_src.size() || !IsAsciiDigit(m_src[m_pos])) {
                throw std::runtime_error("Expected digit after decimal point in JSON number");
            }
            while (m_pos < m_src.size() && IsAsciiDigit(m_src[m_pos])) ++m_pos;
        }
        if (m_pos < m_src.size() && (m_src[m_pos] == 'e' || m_src[m_pos] == 'E')) {
            is_float = true;
            ++m_pos;
            if (m_pos < m_src.size() && (m_src[m_pos] == '+' || m_src[m_pos] == '-')) {
                ++m_pos;
            }
            if (m_pos >= m_src.size() || !IsAsciiDigit(m_src[m_pos])) {
                throw std::runtime_error("Expected digit in JSON number exponent");
            }
            while (m_pos < m_src.size() && IsAsciiDigit(m_src[m_pos])) ++m_pos;
        }

        std::string_view token = m_src.substr(start, m_pos - start);
        if (is_float) {
            return Value(ParseDoubleClassic(token));
        }
        const char* begin = token.data();
        const char* end = begin + token.size();
        int64_t s_val = 0;
        auto [sp, sec] = std::from_chars(begin, end, s_val);
        if (sec == std::errc{} && sp == end) {
            return Value(s_val);
        }
        if (!is_negative) {
            uint64_t u_val = 0;
            auto [up, uec] = std::from_chars(begin, end, u_val);
            if (uec == std::errc{} && up == end) {
                return Value(u_val);
            }
        }
        return Value(ParseDoubleClassic(token));
    }
};

inline Value Parse(std::string_view src) {
    return Parser(src).Parse();
}

} // namespace radium::json
