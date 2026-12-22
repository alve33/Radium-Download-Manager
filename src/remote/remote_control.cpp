// SPDX-License-Identifier: Apache-2.0
#include "remote/aria2_notify.hpp"
#include "remote/lan_send_to.hpp"
#include "remote/remote_control.hpp"
#include "engine_torrent/torrent_engine.hpp"
#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"
#include "common/logger.hpp"
#include "common/path_sanitizer.hpp"
#include "common/version.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstring>
#include <random>
#include <sstream>
#include <unordered_map>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
#include <dbghelp.h>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "bcrypt.lib")
#endif

namespace radium::remote {

namespace {

static int64_t NowEpochS() {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

static std::string ToLowerStr(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string ExtractCodeDigits(std::string_view code) {
    std::string digits;
    digits.reserve(code.size());
    for (char c : code) {
        if (c >= '0' && c <= '9') digits.push_back(c);
    }
    return digits;
}

static std::string NormalizeFingerprintHex(std::string_view fp) {
    std::string out;
    out.reserve(fp.size());
    for (char c : fp) {
        if (c == ':' || c == ' ' || c == '\t') continue;
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

static int HexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static std::vector<uint8_t> HexToBytes(std::string_view hex) {
    std::vector<uint8_t> out;
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        int hi = HexNibble(hex[i]);
        int lo = HexNibble(hex[i + 1]);
        if (hi < 0 || lo < 0) return {};
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return out;
}

// RFC 2104 HMAC-SHA256 built over CryptoUtils::ComputeBufferSha256Hex.
static std::string HmacSha256Hex(std::string_view key, std::string_view msg) {
    constexpr size_t kBlockSize = 64;
    std::vector<uint8_t> k(kBlockSize, 0);
    if (key.size() > kBlockSize) {
        auto hashed = HexToBytes(CryptoUtils::ComputeBufferSha256Hex(key));
        if (hashed.size() != 32) return {};
        std::copy(hashed.begin(), hashed.end(), k.begin());
    } else {
        std::copy(key.begin(), key.end(), k.begin());
    }

    std::string inner;
    inner.reserve(kBlockSize + msg.size());
    for (size_t i = 0; i < kBlockSize; ++i) {
        inner.push_back(static_cast<char>(k[i] ^ 0x36u));
    }
    inner.append(msg.data(), msg.size());
    auto inner_hash = HexToBytes(CryptoUtils::ComputeBufferSha256Hex(inner));
    if (inner_hash.size() != 32) return {};

    std::string outer;
    outer.reserve(kBlockSize + inner_hash.size());
    for (size_t i = 0; i < kBlockSize; ++i) {
        outer.push_back(static_cast<char>(k[i] ^ 0x5cu));
    }
    outer.append(reinterpret_cast<const char*>(inner_hash.data()), inner_hash.size());
    return ToLowerStr(CryptoUtils::ComputeBufferSha256Hex(outer));
}

static void AppendLengthPrefixed(std::string& out, std::string_view part) {
    const uint64_t n = static_cast<uint64_t>(part.size());
    for (int i = 7; i >= 0; --i) {
        out.push_back(static_cast<char>((n >> (i * 8)) & 0xFFu));
    }
    out.append(part.data(), part.size());
}

static std::string ComputePairingProofHex(
    std::string_view code,
    std::string_view role,
    std::string_view sender_nonce,
    std::string_view receiver_nonce,
    std::string_view cert_fingerprint_hex) {
    static constexpr std::string_view kVersion = "radium-pair-v1";
    const std::string key = ExtractCodeDigits(code);
    std::string transcript;
    transcript.reserve(
        kVersion.size() + role.size() + sender_nonce.size() +
        receiver_nonce.size() + cert_fingerprint_hex.size() + 40);
    AppendLengthPrefixed(transcript, kVersion);
    AppendLengthPrefixed(transcript, role);
    AppendLengthPrefixed(transcript, sender_nonce);
    AppendLengthPrefixed(transcript, receiver_nonce);
    AppendLengthPrefixed(transcript, cert_fingerprint_hex);
    return HmacSha256Hex(key, transcript);
}

static bool ConstantTimeEquals(std::string_view a, std::string_view b) {
    return radium::CryptoUtils::ConstantTimeEquals(a, b);
}

static bool FillCsprngBytes(uint8_t* buf, size_t len) {
#ifdef _WIN32
    return BCryptGenRandom(nullptr, buf, static_cast<ULONG>(len), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#else
    (void)buf;
    (void)len;
    return false;
#endif
}

static std::string RandomHexToken(size_t bytes) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::vector<uint8_t> raw(bytes, 0);
    if (!FillCsprngBytes(raw.data(), raw.size())) {
        return {};
    }
    std::string out;
    out.reserve(bytes * 2);
    for (uint8_t b : raw) {
        out.push_back(kHex[(b >> 4) & 0x0F]);
        out.push_back(kHex[b & 0x0F]);
    }
    return out;
}

static json::Value TaskToJson(const TaskModel& t) {
    json::Object obj;
    obj["id"] = t.task_id;
    obj["url"] = t.url;
    obj["file_name"] = t.file_name;
    obj["save_dir"] = t.save_dir;
    obj["category"] = t.category;
    obj["queue_id"] = t.queue_id;
    obj["state"] = TaskStateToString(t.state);
    obj["downloaded_bytes"] = static_cast<int64_t>(t.downloaded_bytes);
    obj["total_bytes"] = static_cast<int64_t>(t.total_bytes);
    obj["speed_bps"] = static_cast<int64_t>(t.speed_bps);
    return json::Value(std::move(obj));
}

static std::string MakeRpcError(const json::Value& id, int code, const std::string& msg) {
    json::Object err;
    err["code"] = static_cast<int64_t>(code);
    err["message"] = msg;
    json::Object resp;
    resp["jsonrpc"] = "2.0";
    resp["id"] = id;
    resp["error"] = json::Value(std::move(err));
    return json::Value(std::move(resp)).dump();
}

static std::string MakeRpcResult(const json::Value& id, json::Value result) {
    json::Object resp;
    resp["jsonrpc"] = "2.0";
    resp["id"] = id;
    resp["result"] = std::move(result);
    return json::Value(std::move(resp)).dump();
}

} // namespace

// ============================================================================
// 1. McpStdioServer
// ============================================================================

McpStdioServer::McpStdioServer(DownloadController& controller) : m_controller(controller) {}

std::string McpStdioServer::HandleMessage(const std::string& json_line) {
    auto req = json::Parse(json_line);
    if (!req.is_object()) {
        return MakeRpcError(json::Value(nullptr), -32700, "Parse error");
    }
    const json::Value id = req["id"];
    std::string method = req["method"].as_string();
    if (method.rfind("notifications/", 0) == 0 || id.is_null()) {
        return "";
    }

    if (method == "initialize") {
        json::Object caps;
        caps["tools"] = json::Value(json::Object{});
        json::Object info;
        info["name"] = "radium-download-manager";
        info["version"] = RADIUM_VERSION_STRING;
        json::Object res;
        res["protocolVersion"] = "2024-11-05";
        res["capabilities"] = json::Value(std::move(caps));
        res["serverInfo"] = json::Value(std::move(info));
        return MakeRpcResult(id, json::Value(std::move(res)));
    }

    if (method == "tools/list") {
        json::Array tools;
        auto add_tool = [&](const char* name, const char* desc) {
            json::Object schema;
            schema["type"] = "object";
            json::Object t;
            t["name"] = name;
            t["description"] = desc;
            t["inputSchema"] = json::Value(std::move(schema));
            tools.push_back(json::Value(std::move(t)));
        };
        add_tool("list_downloads", "List Radium downloads with optional status, category, queue, or search filters.");
        add_tool("add_download", "Add a download URL/magnet with optional folder, file_name, category, headers, or later flag.");
        add_tool("pause_downloads", "Pause downloads by ids array.");
        add_tool("resume_downloads", "Resume downloads by ids array.");
        add_tool("remove_downloads", "Remove downloads by ids array with optional delete_files flag.");
        add_tool("queue", "Start or stop a download queue (action: start|stop, queue: name).");
        json::Object res;
        res["tools"] = json::Value(std::move(tools));
        return MakeRpcResult(id, json::Value(std::move(res)));
    }

    if (method == "tools/call") {
        const auto& params = req["params"];
        std::string tool_name = params["name"].as_string();
        const auto& args = params["arguments"];

        auto wrap_text = [&](const json::Value& payload, bool is_err = false) {
            json::Array content;
            json::Object item;
            item["type"] = "text";
            item["text"] = payload.dump();
            content.push_back(json::Value(std::move(item)));
            json::Object res;
            res["content"] = json::Value(std::move(content));
            if (is_err) res["isError"] = true;
            return MakeRpcResult(id, json::Value(std::move(res)));
        };

        if (tool_name == "list_downloads" || tool_name == "list") {
            std::string filter_id = args["id"].as_string();
            std::string filter_status = ToLowerStr(args["status"].as_string());
            std::string filter_search = ToLowerStr(args["search"].as_string());
            std::string filter_cat = ToLowerStr(args["category"].as_string());
            size_t limit = static_cast<size_t>(std::max<int64_t>(1, args["limit"].as_int64(100)));

            json::Array arr;
            for (const auto& t : m_controller.ListTasks()) {
                if (!filter_id.empty() && t.task_id != filter_id) continue;
                if (!filter_status.empty() && ToLowerStr(TaskStateToString(t.state)) != filter_status) continue;
                if (!filter_cat.empty() && ToLowerStr(t.category) != filter_cat) continue;
                if (!filter_search.empty()) {
                    if (ToLowerStr(t.file_name).find(filter_search) == std::string::npos &&
                        ToLowerStr(t.url).find(filter_search) == std::string::npos) continue;
                }
                arr.push_back(TaskToJson(t));
                if (arr.size() >= limit) break;
            }
            json::Object out;
            out["downloads"] = json::Value(std::move(arr));
            return wrap_text(json::Value(std::move(out)));
        }

        if (tool_name == "add_download" || tool_name == "add") {
            std::string url = args["url"].as_string();
            if (url.empty()) return MakeRpcError(id, -32602, "Missing url parameter");
            TaskModel t;
            t.url = url;
            if (args["folder"].is_string() && !args["folder"].as_string().empty()) t.save_dir = args["folder"].as_string();
            if (args["file_name"].is_string() && !args["file_name"].as_string().empty()) t.file_name = args["file_name"].as_string();
            if (args["category"].is_string() && !args["category"].as_string().empty()) t.category = args["category"].as_string();
            if (args["queue"].is_string() && !args["queue"].as_string().empty()) t.queue_id = args["queue"].as_string();
            if (args["referer"].is_string() && !args["referer"].as_string().empty()) t.headers["Referer"] = args["referer"].as_string();
            if (args["user_agent"].is_string() && !args["user_agent"].as_string().empty()) t.headers["User-Agent"] = args["user_agent"].as_string();
            if (args["cookie"].is_string() && !args["cookie"].as_string().empty()) t.auth_headers["Cookie"] = args["cookie"].as_string();
            bool start_now = !args["later"].as_bool(false);
            auto r = m_controller.AddTask(std::move(t), start_now);
            if (!r.ok()) {
                json::Object err;
                err["error"] = r.error ? r.error->message : "AddTask failed";
                return wrap_text(json::Value(std::move(err)), true);
            }
            return wrap_text(TaskToJson(*r.value));
        }

        if (tool_name == "pause_downloads" || tool_name == "pause") {
            json::Array ok_ids;
            if (args["ids"].is_array()) {
                for (const auto& v : args["ids"].as_array()) {
                    std::string tid = v.as_string();
                    if (!tid.empty() && m_controller.PauseTask(tid).ok()) ok_ids.push_back(json::Value(tid));
                }
            }
            json::Object out;
            out["paused"] = json::Value(std::move(ok_ids));
            return wrap_text(json::Value(std::move(out)));
        }

        if (tool_name == "resume_downloads" || tool_name == "resume") {
            json::Array ok_ids;
            if (args["ids"].is_array()) {
                for (const auto& v : args["ids"].as_array()) {
                    std::string tid = v.as_string();
                    if (!tid.empty() && m_controller.ResumeTask(tid).ok()) ok_ids.push_back(json::Value(tid));
                }
            }
            json::Object out;
            out["resumed"] = json::Value(std::move(ok_ids));
            return wrap_text(json::Value(std::move(out)));
        }

        if (tool_name == "remove_downloads" || tool_name == "remove") {
            bool del_files = args["delete_files"].as_bool(false);
            json::Array ok_ids;
            if (args["ids"].is_array()) {
                for (const auto& v : args["ids"].as_array()) {
                    std::string tid = v.as_string();
                    if (!tid.empty() && m_controller.RemoveTask(tid, del_files).ok()) ok_ids.push_back(json::Value(tid));
                }
            }
            json::Object out;
            out["removed"] = json::Value(std::move(ok_ids));
            return wrap_text(json::Value(std::move(out)));
        }

        if (tool_name == "queue") {
            std::string action = ToLowerStr(args["action"].as_string("start"));
            std::string qid = args["queue"].as_string("main");
            if (action == "stop" || action == "pause") {
                m_controller.PauseAllTasks();
            } else {
                m_controller.StartAllTasks();
            }
            json::Object out;
            out["queue"] = qid;
            out["action"] = action;
            return wrap_text(json::Value(std::move(out)));
        }

        return MakeRpcError(id, -32601, "Unknown tool: " + tool_name);
    }

    return MakeRpcError(id, -32601, "Method not found: " + method);
}

void McpStdioServer::Run(std::istream& in, std::ostream& out, std::atomic<bool>& stop_flag) {
    std::string line;
    while (!stop_flag.load() && std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::string resp = HandleMessage(line);
        if (!resp.empty()) {
            out << resp << "\n" << std::flush;
        }
    }
}

// ============================================================================
// 2. RemoteControlServer (port 8463, paired devices)
// ============================================================================

RemoteControlServer::RemoteControlServer(DownloadController& controller)
    : m_controller(controller) {}

RemoteControlServer::~RemoteControlServer() {
    Stop();
}

std::string RemoteControlServer::GeneratePairingCode() {
    uint32_t rnd = 0;
    if (!FillCsprngBytes(reinterpret_cast<uint8_t*>(&rnd), sizeof(rnd))) {
        return {};
    }
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%06u", static_cast<unsigned>(rnd % 1000000u));
    std::lock_guard<std::mutex> lk(m_auth_mu);
    m_active_code = buf;
    m_code_expires_at_s = NowEpochS() + 300;
    m_failed_pair_attempts = 0;
    return m_active_code;
}

Result<PairedDevice> RemoteControlServer::PairWithCode(const std::string& code, const std::string& device_name) {
    std::lock_guard<std::mutex> lk(m_auth_mu);
    const int64_t now = NowEpochS();
    if (now < m_pair_lockout_until_s) {
        return Result<PairedDevice>::Err("ERR_REMOTE_PAIR_LOCKED", "Too many failed pairing attempts; try again later");
    }
    if (m_active_code.empty() || now > m_code_expires_at_s || !ConstantTimeEquals(code, m_active_code)) {
        if (++m_failed_pair_attempts >= kMaxFailedPairAttempts) {
            m_active_code.clear();
            m_pending_challenges.clear();
            m_pair_lockout_until_s = now + kPairLockoutSeconds;
        }
        return Result<PairedDevice>::Err("ERR_REMOTE_PAIR_CODE", "Invalid or expired pairing code");
    }
    std::string tok = RandomHexToken(24);
    if (tok.empty()) {
        return Result<PairedDevice>::Err("ERR_REMOTE_RNG", "CSPRNG failed generating pairing token");
    }
    m_active_code.clear();
    m_pending_challenges.clear();
    m_failed_pair_attempts = 0;
    PairedDevice dev;
    dev.token = std::move(tok);
    dev.name = device_name.empty() ? "Paired Device" : device_name;
    dev.paired_at_epoch_s = now;
    m_devices.push_back(dev);
    (void)m_controller.PersistPairedDevice(dev.name, dev.token, dev.paired_at_epoch_s);
    return Result<PairedDevice>::Ok(dev);
}

Result<PairingChallenge> RemoteControlServer::StartPairingChallenge(
    const std::string& sender_nonce,
    const std::string& cert_fingerprint_hex) {
    if (sender_nonce.empty()) {
        return Result<PairingChallenge>::Err("ERR_REMOTE_PAIR_NONCE", "Missing sender nonce");
    }
    const std::string norm_fp = NormalizeFingerprintHex(cert_fingerprint_hex);
    if (norm_fp.empty()) {
        return Result<PairingChallenge>::Err("ERR_REMOTE_PAIR_CERT", "Missing TLS certificate fingerprint");
    }
    std::lock_guard<std::mutex> lk(m_auth_mu);
    const int64_t now = NowEpochS();
    if (now < m_pair_lockout_until_s) {
        return Result<PairingChallenge>::Err("ERR_REMOTE_PAIR_LOCKED", "Too many failed pairing attempts; try again later");
    }
    if (m_active_code.empty() || now > m_code_expires_at_s) {
        return Result<PairingChallenge>::Err("ERR_REMOTE_PAIR_CODE", "No active pairing code");
    }
    for (auto it = m_pending_challenges.begin(); it != m_pending_challenges.end(); ) {
        if (now > it->second.expires_at_s) {
            it = m_pending_challenges.erase(it);
        } else {
            ++it;
        }
    }
    std::string challenge_id = RandomHexToken(16);
    std::string receiver_nonce = RandomHexToken(16);
    if (challenge_id.empty() || receiver_nonce.empty()) {
        return Result<PairingChallenge>::Err("ERR_REMOTE_RNG", "CSPRNG failed generating pairing challenge");
    }
    PairingChallenge ch;
    ch.challenge_id = challenge_id;
    ch.sender_nonce = sender_nonce;
    ch.receiver_nonce = std::move(receiver_nonce);
    ch.cert_fingerprint_hex = norm_fp;
    ch.expires_at_s = std::min<int64_t>(now + kChallengeTtlSeconds, m_code_expires_at_s);
    m_pending_challenges[challenge_id] = ch;
    return Result<PairingChallenge>::Ok(ch);
}

Result<PairedDevice> RemoteControlServer::CompletePairingChallenge(
    const std::string& challenge_id,
    const std::string& client_proof_hex,
    const std::string& device_name,
    std::string& out_receiver_proof_hex) {
    out_receiver_proof_hex.clear();
    std::lock_guard<std::mutex> lk(m_auth_mu);
    const int64_t now = NowEpochS();
    if (now < m_pair_lockout_until_s) {
        return Result<PairedDevice>::Err("ERR_REMOTE_PAIR_LOCKED", "Too many failed pairing attempts; try again later");
    }
    auto it = m_pending_challenges.find(challenge_id);
    if (it == m_pending_challenges.end()) {
        return Result<PairedDevice>::Err("ERR_REMOTE_PAIR_CHALLENGE", "Invalid or expired pairing challenge");
    }
    PairingChallenge ch = std::move(it->second);
    m_pending_challenges.erase(it);

    if (m_active_code.empty() || now > m_code_expires_at_s || now > ch.expires_at_s) {
        return Result<PairedDevice>::Err("ERR_REMOTE_PAIR_CODE", "Invalid or expired pairing code");
    }
    const std::string expected_client_proof = ComputePairingProofHex(
        m_active_code, "radium-pair sender", ch.sender_nonce, ch.receiver_nonce, ch.cert_fingerprint_hex);
    const std::string given_client_proof = ToLowerStr(client_proof_hex);
    if (expected_client_proof.empty() || !ConstantTimeEquals(given_client_proof, expected_client_proof)) {
        if (++m_failed_pair_attempts >= kMaxFailedPairAttempts) {
            m_active_code.clear();
            m_pending_challenges.clear();
            m_pair_lockout_until_s = now + kPairLockoutSeconds;
        }
        return Result<PairedDevice>::Err("ERR_REMOTE_PAIR_PROOF", "Invalid pairing proof");
    }
    std::string tok = RandomHexToken(24);
    if (tok.empty()) {
        return Result<PairedDevice>::Err("ERR_REMOTE_RNG", "CSPRNG failed generating pairing token");
    }
    out_receiver_proof_hex = ComputePairingProofHex(
        m_active_code, "radium-pair receiver", ch.sender_nonce, ch.receiver_nonce, ch.cert_fingerprint_hex);
    m_active_code.clear();
    m_pending_challenges.clear();
    m_failed_pair_attempts = 0;
    PairedDevice dev;
    dev.token = std::move(tok);
    dev.name = device_name.empty() ? "Paired Device" : device_name;
    dev.paired_at_epoch_s = now;
    m_devices.push_back(dev);
    (void)m_controller.PersistPairedDevice(dev.name, dev.token, dev.paired_at_epoch_s);
    return Result<PairedDevice>::Ok(dev);
}

void RemoteControlServer::SetStaticToken(std::string token) {
    std::lock_guard<std::mutex> lk(m_auth_mu);
    m_static_token = std::move(token);
}

bool RemoteControlServer::ValidateToken(const std::string& token) const {
    if (token.empty()) return false;
    std::lock_guard<std::mutex> lk(m_auth_mu);
    if (!m_static_token.empty() && ConstantTimeEquals(token, m_static_token)) {
        return true;
    }
    return std::any_of(m_devices.begin(), m_devices.end(),
                       [&](const PairedDevice& d) { return ConstantTimeEquals(d.token, token); });
}

std::vector<PairedDevice> RemoteControlServer::ListPairedDevices() const {
    std::lock_guard<std::mutex> lk(m_auth_mu);
    return m_devices;
}

bool RemoteControlServer::RevokeDevice(const std::string& token) {
    std::lock_guard<std::mutex> lk(m_auth_mu);
    auto old_sz = m_devices.size();
    m_devices.erase(std::remove_if(m_devices.begin(), m_devices.end(),
                                   [&](const PairedDevice& d) { return ConstantTimeEquals(d.token, token); }),
                    m_devices.end());
    return m_devices.size() != old_sz;
}

std::string RemoteControlServer::HandleHttpRequest(
    const std::string& method,
    const std::string& path,
    const std::string& auth_header,
    const std::string& body,
    int& out_status,
    std::string& out_content_type) {
    out_content_type = "application/json";
    if (method == "GET" && path == "/") {
        out_status = 200;
        out_content_type = "text/html; charset=utf-8";
        return R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Radium Remote WebUI</title>
<style>
:root{color-scheme:dark;--bg:#0b0f17;--card:#131a26;--line:#232f44;--txt:#e6edf7;--mut:#8fa0b8;--acc:#4f8cff;--ok:#2ecc71;--warn:#f5a623;--err:#ff5c77}
*{box-sizing:border-box}body{margin:0;font:14px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--txt)}
header{display:flex;align-items:center;justify-content:space-between;padding:14px 20px;border-bottom:1px solid var(--line);background:#0f1520;position:sticky;top:0;z-index:10}
h1{font-size:17px;margin:0;display:flex;align-items:center;gap:8px}.pill{font-size:11px;padding:2px 8px;border-radius:999px;background:#1b2840;color:var(--acc)}
main{max-width:1080px;margin:20px auto;padding:0 16px}.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:16px;margin-bottom:14px}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(160px,1fr));gap:10px;margin-bottom:14px}
.stat{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:12px 14px}.stat b{display:block;font-size:20px;margin-top:2px}.mut{color:var(--mut);font-size:12px}
input,button{border-radius:8px;border:1px solid var(--line);background:#0e141f;color:var(--txt);padding:8px 12px;font:inherit}
input{flex:1;min-width:180px}button{cursor:pointer;background:#1a2740}button.pri{background:var(--acc);border-color:var(--acc);color:#fff;font-weight:600}
button.dng{background:#381a24;border-color:#5a2436;color:#ff9bae}button:hover{filter:brightness(1.12)}
.task{border-top:1px solid var(--line);padding:12px 0}.task:first-child{border-top:none;padding-top:0}
.bar{height:6px;background:#1b2434;border-radius:999px;overflow:hidden;margin:8px 0}.bar>i{display:block;height:100%;background:var(--acc)}
.tag{font-size:11px;padding:2px 7px;border-radius:6px;background:#1d2a40;color:var(--mut)}.hidden{display:none}
pre{background:#0b1018;border:1px solid var(--line);border-radius:8px;padding:10px;overflow:auto;max-height:240px;font-size:12px}
</style></head><body>
<header><h1>Radium <span class="pill">WebUI</span></h1><div class="row"><span id="ipf" class="mut"></span><button id="logoutBtn" class="hidden">Sign out</button></div></header>
<main>
<section id="loginCard" class="card" style="max-width:420px;margin:60px auto">
<h2 style="margin:0 0 8px;font-size:16px">Pair this browser</h2>
<p class="mut" style="margin:0 0 12px">Authenticate via <code>POST /api/pair</code> with your 6-digit pairing code.</p>
<div class="row"><input id="codeInput" placeholder="6-digit pairing code" maxlength="12" inputmode="numeric"><button id="pairBtn" class="pri">Pair</button></div>
<p id="loginErr" class="mut" style="color:var(--err);margin-top:10px"></p>
</section>
<section id="appView" class="hidden">
<div class="grid">
<div class="stat"><span class="mut">Active Tasks</span><b id="sActive">0</b></div>
<div class="stat"><span class="mut">Completed</span><b id="sDone">0</b></div>
<div class="stat"><span class="mut">Download Speed</span><b id="sSpeed">0 B/s</b></div>
<div class="stat"><span class="mut">Total Tasks</span><b id="sTotal">0</b></div>
</div>
<div class="card"><div class="row"><input id="urlInput" placeholder="Paste HTTP(S) URL, magnet:? link, or .torrent URL"><button id="addBtn" class="pri">Add Download</button><button id="refreshBtn">Refresh</button></div></div>
<div class="card"><div id="tasksList" class="mut">Loading tasks…</div></div>
<div id="swarmCard" class="card hidden"><div class="row" style="justify-content:space-between"><b>Swarm Details</b><button id="closeSwarm">Close</button></div><pre id="swarmOut"></pre></div>
</section></main>
<script>
(()=>{
let tok=sessionStorage.getItem('rad_tok')||'',timer=null;
const $=id=>document.getElementById(id);
const fmtB=n=>{n=+n||0;const u=['B','KB','MB','GB','TB'];let i=0;while(n>=1024&&i<u.length-1){n/=1024;i++}return (i?n.toFixed(1):n)+' '+u[i]};
const api=async(p,o={})=>{const r=await fetch(p,{...o,headers:{'Content-Type':'application/json',...(tok?{Authorization:'Bearer '+tok}:{}),...(o.headers||{})}});if(r.status===401){logout();throw new Error('Unauthorized')}return r.json()};
const show=ok=>{$('loginCard').classList.toggle('hidden',ok);$('appView').classList.toggle('hidden',!ok);$('logoutBtn').classList.toggle('hidden',!ok)};
const logout=()=>{tok='';sessionStorage.removeItem('rad_tok');if(timer)clearInterval(timer);timer=null;show(false)};
const mkBtn=(lbl,cls,fn)=>{const b=document.createElement('button');b.textContent=lbl;if(cls)b.className=cls;b.onclick=fn;return b};
async function load(){
 if(!tok)return;
 try{
  const d=await api('/api/tasks');const tasks=d.tasks||[];
  let act=0,done=0,spd=0;
  const list=$('tasksList');list.textContent='';
  if(!tasks.length){list.textContent='No downloads yet. Paste a URL or magnet link above.';list.className='mut'}
  else{list.className=''}
  for(const t of tasks){
   const st=String(t.state||'');if(/download|active|queue/i.test(st))act++;if(/complete|done|seed/i.test(st))done++;spd+=(+t.speed_bps||0);
   const tot=+t.total_bytes||0,dl=+t.downloaded_bytes||0,pct=tot>0?Math.min(100,dl*100/tot):0;
   const row=document.createElement('div');row.className='task';
   const top=document.createElement('div');top.className='row';top.style.justifyContent='space-between';
   const title=document.createElement('b');title.textContent=t.file_name||t.url||t.id;
   const badge=document.createElement('span');badge.className='tag';badge.textContent=st;
   top.append(title,badge);row.append(top);
   const bar=document.createElement('div');bar.className='bar';const fill=document.createElement('i');fill.style.width=pct.toFixed(1)+'%';bar.append(fill);row.append(bar);
   const meta=document.createElement('div');meta.className='row';meta.style.justifyContent='space-between';
   const info=document.createElement('span');info.className='mut';info.textContent=`${fmtB(dl)} / ${tot?fmtB(tot):'?'} (${pct.toFixed(1)}%) · ${fmtB(t.speed_bps||0)}/s`;
   const acts=document.createElement('div');acts.className='row';
   acts.append(mkBtn('Pause','',async()=>{await api('/api/pause',{method:'POST',body:JSON.stringify({id:t.id})});load()}));
   acts.append(mkBtn('Resume','',async()=>{await api('/api/resume',{method:'POST',body:JSON.stringify({id:t.id})});load()}));
   if(/magnet:|torrent/i.test(String(t.url||''))){
    acts.append(mkBtn('Swarm','',async()=>{const s=await api('/api/torrents/swarm',{method:'POST',body:JSON.stringify({id:t.id})});$('swarmOut').textContent=JSON.stringify(s,null,2);$('swarmCard').classList.remove('hidden')}));
    acts.append(mkBtn('Seq','',async()=>{await api('/api/torrents/sequential',{method:'POST',body:JSON.stringify({id:t.id,enable:true})});load()}));
   }
   acts.append(mkBtn('Remove','dng',async()=>{await api('/api/remove',{method:'POST',body:JSON.stringify({id:t.id,delete_files:false})});load()}));
   meta.append(info,acts);row.append(meta);list.append(row);
  }
  $('sActive').textContent=act;$('sDone').textContent=done;$('sSpeed').textContent=fmtB(spd)+'/s';$('sTotal').textContent=tasks.length;
  const ip=await api('/api/torrents/ipfilter/status',{method:'POST',body:'{}'}).catch(()=>null);
  if(ip&&typeof ip.ranges==='number')$('ipf').textContent=`IPFilter: ${ip.ranges} ranges`;
 }catch(e){}
}
$('pairBtn').onclick=async()=>{$('loginErr').textContent='';try{const r=await fetch('/api/pair',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({code:$('codeInput').value.trim(),device_name:'WebUI'})});const j=await r.json();if(!r.ok)throw new Error(j.error||'Pairing failed');tok=j.token;sessionStorage.setItem('rad_tok',tok);show(true);load();timer=setInterval(load,2500)}catch(e){$('loginErr').textContent=e.message}};
$('addBtn').onclick=async()=>{const u=$('urlInput').value.trim();if(!u)return;await api('/api/add',{method:'POST',body:JSON.stringify({url:u})});$('urlInput').value='';load()};
$('refreshBtn').onclick=load;$('logoutBtn').onclick=logout;$('closeSwarm').onclick=()=>$('swarmCard').classList.add('hidden');
if(tok){show(true);load();timer=setInterval(load,2500)}else{show(false)}
})();
</script></body></html>)HTML";
    }
    if (method == "POST" && path == "/api/pair") {
        auto j = json::Parse(body);
        auto pr = PairWithCode(j["code"].as_string(), j["device_name"].as_string());
        if (!pr.ok()) {
            const bool locked = pr.error && pr.error->code == "ERR_REMOTE_PAIR_LOCKED";
            out_status = locked ? 429 : 403;
            return locked
                ? R"({"error":"Too many failed pairing attempts; try again later"})"
                : R"({"error":"Invalid or expired pairing code"})";
        }
        out_status = 200;
        json::Object res;
        res["token"] = pr.value->token;
        res["name"] = pr.value->name;
        return json::Value(std::move(res)).dump();
    }
    if (method == "POST" && path == "/api/pair/challenge") {
        auto j = json::Parse(body);
        auto cr = StartPairingChallenge(j["sender_nonce"].as_string(), j["cert_fingerprint"].as_string());
        if (!cr.ok()) {
            const bool locked = cr.error && cr.error->code == "ERR_REMOTE_PAIR_LOCKED";
            out_status = locked ? 429 : 400;
            json::Object err;
            err["error"] = cr.error ? cr.error->message : "Challenge failed";
            return json::Value(std::move(err)).dump();
        }
        out_status = 200;
        json::Object res;
        res["challenge_id"] = cr.value->challenge_id;
        res["receiver_nonce"] = cr.value->receiver_nonce;
        res["cert_fingerprint"] = cr.value->cert_fingerprint_hex;
        res["expires_at_s"] = cr.value->expires_at_s;
        return json::Value(std::move(res)).dump();
    }
    if (method == "POST" && path == "/api/pair/complete") {
        auto j = json::Parse(body);
        std::string receiver_proof_hex;
        auto pr = CompletePairingChallenge(
            j["challenge_id"].as_string(),
            j["proof"].as_string(),
            j["device_name"].as_string(),
            receiver_proof_hex);
        if (!pr.ok()) {
            const bool locked = pr.error && pr.error->code == "ERR_REMOTE_PAIR_LOCKED";
            out_status = locked ? 429 : 403;
            json::Object err;
            err["error"] = pr.error ? pr.error->message : "Pairing verification failed";
            return json::Value(std::move(err)).dump();
        }
        out_status = 200;
        json::Object res;
        res["token"] = pr.value->token;
        res["name"] = pr.value->name;
        res["receiver_proof"] = receiver_proof_hex;
        return json::Value(std::move(res)).dump();
    }

    std::string tok;
    if (auth_header.rfind("Bearer ", 0) == 0) tok = auth_header.substr(7);
    bool authed = ValidateToken(tok);
    if (!authed && auth_header.rfind("Radium-Sig ", 0) == 0) {
        // Keyed challenge-response: "Radium-Sig <nonce>:<sha256(token|nonce|METHOD path)>"
        const std::string payload = auth_header.substr(11);
        const size_t colon = payload.find(':');
        if (colon != std::string::npos) {
            const std::string nonce = payload.substr(0, colon);
            const std::string sig = payload.substr(colon + 1);
            std::lock_guard<std::mutex> lk(m_auth_mu);
            if (!m_static_token.empty() &&
                CryptoUtils::ConstantTimeEquals(
                    sig, CryptoUtils::ComputeBufferSha256Hex(m_static_token + "|" + nonce + "|" + method + " " + path))) {
                authed = true;
            }
            for (const auto& d : m_devices) {
                if (CryptoUtils::ConstantTimeEquals(
                        sig, CryptoUtils::ComputeBufferSha256Hex(d.token + "|" + nonce + "|" + method + " " + path))) {
                    authed = true;
                    break;
                }
            }
        }
    }
    if (!authed) {
        out_status = 401;
        return R"({"error":"Unauthorized"})";
    }

    if (method == "GET" && path == "/api/tasks") {
        json::Array arr;
        for (const auto& t : m_controller.ListTasks()) arr.push_back(TaskToJson(t));
        out_status = 200;
        json::Object res;
        res["tasks"] = json::Value(std::move(arr));
        return json::Value(std::move(res)).dump();
    }
    if (method == "POST" && path == "/api/v1/handoff") {
        // Request has already passed Bearer / Radium-Sig constant-time auth above.
        // If body.token is supplied, verify it also matches the authenticated token.
        std::string expected_tok = tok;
        if (expected_tok.empty()) {
            std::lock_guard<std::mutex> lk(m_auth_mu);
            expected_tok = m_static_token;
        }
        const json::Value body_json = json::Parse(body);
        const std::string body_tok = body_json.is_object() ? body_json["token"].as_string() : "";
        if (!body_tok.empty() && !expected_tok.empty() && !lan::ConstantTimeEquals(body_tok, expected_tok)) {
            out_status = 401;
            return R"({"error":"Handoff token mismatch"})";
        }
        auto hp = lan::ParseAndVerifyHandoffRequest(body, body_tok.empty() ? std::string_view{} : std::string_view{expected_tok});
        if (!hp.has_value()) {
            out_status = 400;
            return R"({"error":"Invalid handoff payload or disallowed URL scheme"})";
        }
        TaskModel t;
        t.url = hp->url;
        if (!hp->file_name.empty()) t.file_name = hp->file_name;
        if (!hp->referrer.empty()) t.headers["Referer"] = hp->referrer;
        auto r = m_controller.AddTask(std::move(t), true);
        out_status = r.ok() ? 200 : 400;
        return r.ok() ? TaskToJson(*r.value).dump() : R"({"error":"AddTask failed"})";
    }
    if (method == "POST" && path == "/api/add") {
        auto j = json::Parse(body);
        std::string url = j["url"].as_string();
        if (url.empty()) {
            out_status = 400;
            return R"({"error":"Missing url"})";
        }
        TaskModel t;
        t.url = url;
        auto r = m_controller.AddTask(std::move(t), true);
        out_status = r.ok() ? 200 : 400;
        return r.ok() ? TaskToJson(*r.value).dump() : R"({"error":"AddTask failed"})";
    }
    if (method == "POST" && (path == "/api/pause" || path == "/api/resume" || path == "/api/remove")) {
        auto j = json::Parse(body);
        std::string tid = j["id"].as_string();
        Result<void> r = Result<void>::Err("ERR_INVALID", "Invalid action");
        if (path == "/api/pause") r = m_controller.PauseTask(tid);
        else if (path == "/api/resume") r = m_controller.ResumeTask(tid);
        else if (path == "/api/remove") r = m_controller.RemoveTask(tid, j["delete_files"].as_bool(false));
        out_status = r.ok() ? 200 : 404;
        return r.ok() ? R"({"ok":true})" : R"({"error":"Task action failed"})";
    }
    if (method == "POST" && path == "/api/preview") {
        auto j = json::Parse(body);
        const std::string tid = j["id"].as_string();
        const std::string url = tid.empty() ? std::string{} : m_controller.GetPreviewUrl(tid);
        if (url.empty()) {
            out_status = 404;
            return R"({"error":"Preview unavailable for task"})";
        }
        json::Object res;
        res["preview_url"] = url;
        out_status = 200;
        return json::Value(std::move(res)).dump();
    }
    if (method == "POST" && path == "/api/grabber/classify") {
        auto j = json::Parse(body);
        const std::string text = j["text"].as_string();
        auto links = m_controller.ClassifyUrlsForGrabber(text);
        json::Array arr;
        for (const auto& l : links) {
            json::Object o;
            o["raw_url"] = l.raw_url;
            o["normalized_url"] = l.normalized_url;
            o["host"] = l.host;
            o["cloud_provider"] = l.cloud_provider;
            o["category"] = std::string(brisk::grabber::CategoryName(l.category));
            arr.push_back(json::Value(std::move(o)));
        }
        json::Object res;
        res["links"] = json::Value(std::move(arr));
        out_status = 200;
        return json::Value(std::move(res)).dump();
    }
    if (method == "POST" && path == "/api/host-policy/clear") {
        auto r = m_controller.ClearLearnedHostPolicies();
        out_status = r.ok() ? 200 : 500;
        return r.ok() ? R"({"ok":true})" : R"({"error":"Failed to clear host policies"})";
    }
    if (method == "GET" && path == "/api/devices") {
        auto devs = ListPairedDevices();
        json::Array arr;
        for (const auto& d : devs) {
            json::Object o;
            o["device_id"] = CryptoUtils::ComputeBufferSha256Hex(d.token);
            o["name"] = d.name;
            o["paired_at_epoch_s"] = d.paired_at_epoch_s;
            arr.push_back(json::Value(std::move(o)));
        }
        json::Object res;
        res["devices"] = json::Value(std::move(arr));
        out_status = 200;
        return json::Value(std::move(res)).dump();
    }
    if (method == "POST" && path == "/api/devices/revoke") {
        auto j = json::Parse(body);
        const std::string dev_id = j["device_id"].as_string();
        const std::string raw_tok = j["token"].as_string();
        bool revoked = false;
        if (!dev_id.empty()) {
            revoked = RevokeDeviceById(dev_id);
        } else if (!raw_tok.empty()) {
            revoked = RevokeDevice(raw_tok);
        }
        out_status = revoked ? 200 : 404;
        return revoked ? R"({"ok":true})" : R"({"error":"Device not found"})";
    }
    if (method == "POST" && path == "/api/torrents/swarm") {
        auto j = json::Parse(body);
        const std::string tid = j["id"].as_string();
        if (tid.empty()) {
            out_status = 400;
            return R"({"error":"Missing task id"})";
        }
        auto sr = torrent::TorrentEngine::GetSwarmDetails(tid);
        if (!sr.ok() || !sr.value.has_value()) {
            out_status = 404;
            return R"({"error":"Swarm details unavailable"})";
        }
        const auto& s = *sr.value;
        json::Object res;
        res["task_id"] = s.task_id;
        res["active_peer_count"] = static_cast<int64_t>(s.active_peer_count);
        res["total_seeds"] = static_cast<int64_t>(s.total_seeds);
        res["total_leechers"] = static_cast<int64_t>(s.total_leechers);
        res["sequential_mode"] = s.sequential_mode;
        json::Array trackers;
        for (const auto& tr : s.trackers) {
            json::Object o;
            o["url"] = tr.url;
            o["tier"] = static_cast<int64_t>(tr.tier);
            o["status"] = tr.status;
            o["seeders"] = static_cast<int64_t>(tr.seeders);
            o["leechers"] = static_cast<int64_t>(tr.leechers);
            if (!tr.last_error.empty()) o["last_error"] = tr.last_error;
            trackers.push_back(json::Value(std::move(o)));
        }
        res["trackers"] = json::Value(std::move(trackers));
        json::Array peers;
        for (const auto& p : s.peers) {
            json::Object o;
            o["endpoint"] = p.endpoint;
            o["client"] = p.client_name;
            o["download_bps"] = static_cast<int64_t>(p.download_bps);
            o["upload_bps"] = static_cast<int64_t>(p.upload_bps);
            o["progress"] = p.progress;
            o["is_choked"] = p.is_choked;
            o["is_snubbed"] = p.is_snubbed;
            peers.push_back(json::Value(std::move(o)));
        }
        res["peers"] = json::Value(std::move(peers));
        out_status = 200;
        return json::Value(std::move(res)).dump();
    }
    if (method == "POST" && path == "/api/torrents/sequential") {
        auto j = json::Parse(body);
        const std::string tid = j["id"].as_string();
        const bool enable = j["enable"].as_bool(true);
        auto r = torrent::TorrentEngine::SetSequentialMode(tid, enable);
        out_status = r.ok() ? 200 : 404;
        return r.ok() ? R"({"ok":true})" : R"({"error":"Sequential mode update failed"})";
    }
    if (method == "POST" && path == "/api/torrents/ipfilter/status") {
        json::Object res;
        res["ranges"] = static_cast<int64_t>(torrent::TorrentIpBlocklist::Global().RangeCount());
        out_status = 200;
        return json::Value(std::move(res)).dump();
    }
    if (method == "POST" && path == "/api/torrents/rss/filter") {
        auto j = json::Parse(body);
        const std::string xml = j["xml"].as_string();
        std::string include_alt;
        if (j["include"].is_array()) {
            for (const auto& v : j["include"].as_array()) {
                const std::string term = v.as_string();
                if (!term.empty()) {
                    if (!include_alt.empty()) include_alt.push_back('|');
                    include_alt += term;
                }
            }
        }
        std::string exclude_words;
        if (j["exclude"].is_array()) {
            for (const auto& v : j["exclude"].as_array()) {
                const std::string term = v.as_string();
                if (!term.empty()) {
                    if (!exclude_words.empty()) exclude_words.push_back(' ');
                    exclude_words += term;
                }
            }
        }
        const std::string episode_filter = j["episode"].as_string();
        auto items = torrent::RssTorrentFeedParser::ParseFeedXml(xml);
        json::Array arr;
        for (const auto& it : items) {
            if (!torrent::RssTorrentFeedParser::MatchesFilter(it.title, include_alt, exclude_words, episode_filter)) continue;
            json::Object o;
            o["guid"] = it.id;
            o["title"] = it.title;
            o["url"] = it.torrent_url;
            arr.push_back(json::Value(std::move(o)));
        }
        json::Object res;
        res["items"] = json::Value(std::move(arr));
        out_status = 200;
        return json::Value(std::move(res)).dump();
    }
    out_status = 404;
    return R"({"error":"Not found"})";
}

void RemoteControlServer::ImportPairedDevices(const std::vector<PairedDevice>& devices) {
    std::lock_guard<std::mutex> lk(m_auth_mu);
    m_devices = devices;
}

bool RemoteControlServer::RevokeDeviceById(const std::string& device_id, bool persist) {
    if (device_id.empty()) return false;
    bool removed = false;
    {
        std::lock_guard<std::mutex> lk(m_auth_mu);
        auto it = std::remove_if(m_devices.begin(), m_devices.end(), [&](const PairedDevice& d) {
            return CryptoUtils::ConstantTimeEquals(CryptoUtils::ComputeBufferSha256Hex(d.token), device_id);
        });
        if (it != m_devices.end()) {
            m_devices.erase(it, m_devices.end());
            removed = true;
        }
    }
    if (removed && persist) {
        (void)m_controller.DeletePairedDeviceById(device_id);
    }
    return removed;
}

bool RemoteControlServer::Start(uint16_t port, bool allow_lan) {
#ifdef _WIN32
    if (m_running.load()) return true;
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(allow_lan ? INADDR_ANY : INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(ls, 16) != 0) {
        closesocket(ls);
        return false;
    }
    m_listen_sock = static_cast<uintptr_t>(ls);
    m_running.store(true);
    m_thread = std::thread([this, ls]() {
        while (m_running.load()) {
            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(ls, &fds);
            timeval tv{0, 100000};
            if (select(0, &fds, nullptr, nullptr, &tv) <= 0) continue;
            SOCKET c = accept(ls, nullptr, nullptr);
            if (c == INVALID_SOCKET) continue;
            const DWORD rcv_timeout_ms = 5000;
            setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&rcv_timeout_ms), sizeof(rcv_timeout_ms));
            std::string raw;
            char buf[8192];
            size_t hdr_end = std::string::npos;
            while (raw.size() < 65536) {
                int n = recv(c, buf, sizeof(buf), 0);
                if (n <= 0) break;
                raw.append(buf, static_cast<size_t>(n));
                hdr_end = raw.find("\r\n\r\n");
                if (hdr_end != std::string::npos) break;
            }
            if (hdr_end != std::string::npos) {
                std::string hdrs = raw.substr(0, hdr_end);
                size_t content_len = 0;
                {
                    std::istringstream clss(hdrs);
                    std::string line;
                    while (std::getline(clss, line)) {
                        if (ToLowerStr(line).rfind("content-length:", 0) == 0) {
                            try {
                                content_len = static_cast<size_t>(std::stoull(line.substr(15)));
                            } catch (const std::exception& ex) {
                                RADIUM_LOG_WARN("RemoteControl", std::string("Invalid Content-Length header value: ") + ex.what());
                                content_len = 0;
                            }
                        }
                    }
                }
                if (content_len > 1048576) {
                    const std::string err = "HTTP/1.1 413 Payload Too Large\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                    send(c, err.data(), static_cast<int>(err.size()), 0);
                    closesocket(c);
                    continue;
                }
                while (raw.size() < hdr_end + 4 + content_len) {
                    int n = recv(c, buf, sizeof(buf), 0);
                    if (n <= 0) break;
                    raw.append(buf, static_cast<size_t>(n));
                }
                std::string body = (raw.size() >= hdr_end + 4)
                    ? raw.substr(hdr_end + 4, content_len)
                    : "";
                std::istringstream hss(hdrs);
                std::string method, path, auth;
                hss >> method >> path;
                std::string line;
                while (std::getline(hss, line)) {
                    if (ToLowerStr(line).rfind("authorization:", 0) == 0) {
                        auto col = line.find(':');
                        if (col != std::string::npos) {
                            auth = line.substr(col + 1);
                            while (!auth.empty() && (auth.front() == ' ' || auth.back() == '\r')) {
                                if (auth.front() == ' ') auth.erase(0, 1);
                                else auth.pop_back();
                            }
                        }
                    }
                }
                int status = 200;
                std::string ct;
                std::string resp_body = HandleHttpRequest(method, path, auth, body, status, ct);
                std::ostringstream oss;
                oss << "HTTP/1.1 " << status << " OK\r\nContent-Type: " << ct
                    << "\r\nContent-Length: " << resp_body.size() << "\r\nConnection: close\r\n\r\n" << resp_body;
                std::string resp = oss.str();
                send(c, resp.data(), static_cast<int>(resp.size()), 0);
            }
            closesocket(c);
        }
    });
    return true;
#else
    (void)port;
    return false;
#endif
}

void RemoteControlServer::Stop() {
#ifdef _WIN32
    m_running.store(false);
    if (m_listen_sock != static_cast<uintptr_t>(-1)) {
        closesocket(static_cast<SOCKET>(m_listen_sock));
        m_listen_sock = static_cast<uintptr_t>(-1);
    }
    if (m_thread.joinable()) m_thread.join();
#endif
}

// ============================================================================
// 3. Aria2RpcServer (JSON-RPC 2.0, port 6800)
// ============================================================================

Aria2RpcServer::Aria2RpcServer(DownloadController& controller, std::string secret_token)
    : m_controller(controller), m_secret(std::move(secret_token)) {}

Aria2RpcServer::~Aria2RpcServer() {
    Stop();
}

bool Aria2RpcServer::CheckSecret(const std::string& token_param) const {
    if (m_secret.empty()) return false;
    return ConstantTimeEquals(token_param, "token:" + m_secret);
}

namespace {

struct Aria2RpcContext {
    Aria2RpcServer& server;
    DownloadController& controller;
    const std::string& secret;
    std::string_view method;
    const json::Value& id;
    const json::Value& params;
    size_t param_idx{1};

    json::Value get_param(size_t offset) const {
        if (!params.is_array() || param_idx + offset >= params.as_array().size()) return json::Value(nullptr);
        return params.as_array()[param_idx + offset];
    }
};

using Aria2HandlerFn = std::string(*)(const Aria2RpcContext&);

std::string HandleAria2AddUri(const Aria2RpcContext& ctx) {
    auto uris = ctx.get_param(0);
    if (!uris.is_array() || uris.as_array().empty()) {
        return MakeRpcError(ctx.id, -32602, "Missing URIs");
    }
    TaskModel t;
    t.url = uris.as_array()[0].as_string();
    auto opts = ctx.get_param(1);
    if (opts.is_object()) {
        if (opts["dir"].is_string() && !opts["dir"].as_string().empty()) {
            std::error_code ec_dir;
            const std::string default_dir_str = ctx.controller.GetSettings().default_download_dir;
            std::filesystem::path base = std::filesystem::weakly_canonical(
                PathSanitizer::Utf8ToPath(default_dir_str), ec_dir);
            std::filesystem::path req_dir = std::filesystem::weakly_canonical(
                PathSanitizer::Utf8ToPath(opts["dir"].as_string()), ec_dir);
            auto base_str = base.native();
            auto req_str = req_dir.native();
            bool contained = !base_str.empty() && req_str.size() >= base_str.size() &&
                std::equal(base_str.begin(), base_str.end(), req_str.begin(),
                           [](wchar_t a, wchar_t b) { return towlower(a) == towlower(b); }) &&
                (req_str.size() == base_str.size() ||
                 req_str[base_str.size()] == L'\\' || req_str[base_str.size()] == L'/');
            if (!contained) {
                return MakeRpcError(ctx.id, -32602, "Invalid save directory: outside default download root");
            }
            t.save_dir = PathSanitizer::PathToUtf8(req_dir);
        }
        if (opts["out"].is_string() && !opts["out"].as_string().empty()) {
            t.file_name = PathSanitizer::SanitizeFileName(opts["out"].as_string());
        }
        if (opts["referer"].is_string() && !opts["referer"].as_string().empty()) t.headers["Referer"] = opts["referer"].as_string();
        if (opts["user-agent"].is_string() && !opts["user-agent"].as_string().empty()) t.headers["User-Agent"] = opts["user-agent"].as_string();
    }
    auto r = ctx.controller.AddTask(std::move(t), true);
    if (!r.ok()) return MakeRpcError(ctx.id, 1, r.error ? r.error->message : "addUri failed");
    return MakeRpcResult(ctx.id, json::Value(r.value->task_id));
}

std::string HandleAria2TellList(const Aria2RpcContext& ctx) {
    json::Array arr;
    for (const auto& t : ctx.controller.ListTasks()) {
        bool match = (ctx.method == "aria2.tellActive" && (t.state == TaskState::kDownloading || t.state == TaskState::kProbing)) ||
                     (ctx.method == "aria2.tellWaiting" && (t.state == TaskState::kQueued || t.state == TaskState::kPaused)) ||
                     (ctx.method == "aria2.tellStopped" && (t.state == TaskState::kCompleted || t.state == TaskState::kFailed || t.state == TaskState::kCanceled));
        if (match) {
            json::Object item;
            item["gid"] = t.task_id;
            item["status"] = TaskStateToString(t.state);
            item["totalLength"] = std::to_string(t.total_bytes);
            item["completedLength"] = std::to_string(t.downloaded_bytes);
            item["downloadSpeed"] = std::to_string(t.speed_bps);
            arr.push_back(json::Value(std::move(item)));
        }
    }
    return MakeRpcResult(ctx.id, json::Value(std::move(arr)));
}

std::string HandleAria2ChangeOption(const Aria2RpcContext& ctx) {
    const json::Value opts = (ctx.method == "aria2.changeOption") ? ctx.get_param(1) : ctx.get_param(0);
    if (!opts.is_object()) {
        return MakeRpcError(ctx.id, -32602, "Options parameter must be an object");
    }
    auto s = ctx.controller.GetSettings();
    bool changed = false;
    if (opts["dir"].is_string() && !opts["dir"].as_string().empty()) {
        s.default_download_dir = opts["dir"].as_string();
        changed = true;
    }
    if (opts["max-concurrent-downloads"].is_string()) {
        try {
            s.max_concurrent_tasks = static_cast<uint32_t>(std::clamp(std::stoi(opts["max-concurrent-downloads"].as_string()), 1, 32));
            changed = true;
        } catch (const std::exception&) {}
    }
    if (opts["max-overall-download-limit"].is_string()) {
        try {
            s.speed_limit_bps = static_cast<uint64_t>(std::max<int64_t>(0, std::stoll(opts["max-overall-download-limit"].as_string())));
            changed = true;
        } catch (const std::exception&) {}
    }
    if (opts["split"].is_string()) {
        try {
            s.default_connections_per_task = static_cast<uint32_t>(std::clamp(std::stoi(opts["split"].as_string()), 1, 128));
            changed = true;
        } catch (const std::exception&) {}
    }
    if (changed) {
        auto ur = ctx.controller.UpdateSettings(s);
        if (!ur.ok()) return MakeRpcError(ctx.id, 1, ur.error ? ur.error->message : "Failed to apply options");
    }
    return MakeRpcResult(ctx.id, json::Value("OK"));
}

std::string HandleAria2GetNotifications(const Aria2RpcContext& ctx) {
    static std::mutex s_notify_mu;
    static Aria2SeenState s_seen;
    Aria2Snapshot snap;
    for (const auto& t : ctx.controller.ListTasks()) {
        Aria2RowState row;
        row.gid = t.task_id;
        switch (t.state) {
            case TaskState::kDownloading:
            case TaskState::kProbing:
            case TaskState::kMuxing:
            case TaskState::kVerifying:
            case TaskState::kFinalizing:
                row.status = "active";
                break;
            case TaskState::kPaused:
                row.status = "paused";
                break;
            case TaskState::kCompleted:
                row.status = "complete";
                break;
            case TaskState::kFailed:
            case TaskState::kCanceled:
                row.status = "error";
                break;
            default:
                row.status = "waiting";
                break;
        }
        snap.rows.push_back(std::move(row));
    }
    std::vector<Aria2Notification> notes;
    {
        std::lock_guard<std::mutex> lk(s_notify_mu);
        notes = DiffAria2Notifications(s_seen, snap);
        s_seen = Aria2SeenState::FromSnapshot(snap);
    }
    json::Array arr;
    for (const auto& n : notes) {
        arr.push_back(json::Value(FormatAria2NotificationJson(n)));
    }
    return MakeRpcResult(ctx.id, json::Value(std::move(arr)));
}

std::string HandleAria2Multicall(const Aria2RpcContext& ctx) {
    auto calls = ctx.get_param(0);
    if (!calls.is_array()) return MakeRpcError(ctx.id, -32602, "Invalid multicall params");
    json::Array out;
    for (const auto& c : calls.as_array()) {
        if (!c.is_object()) continue;
        std::string sub_method = c["methodName"].is_string()
            ? c["methodName"].as_string()
            : c["method"].as_string();
        if (sub_method == "system.multicall") {
            json::Object fault;
            fault["code"] = static_cast<int64_t>(-32602);
            fault["message"] = "Nested system.multicall is not allowed";
            out.push_back(json::Value(std::move(fault)));
            continue;
        }
        json::Object sub;
        sub["jsonrpc"] = "2.0";
        sub["id"] = ctx.id;
        sub["method"] = sub_method;
        json::Array sub_params;
        bool has_token = false;
        if (c["params"].is_array() && !c["params"].as_array().empty()) {
            const auto& first = c["params"].as_array()[0];
            if (first.is_string() && first.as_string().rfind("token:", 0) == 0) {
                has_token = true;
            }
        }
        if (!has_token) {
            sub_params.push_back(json::Value("token:" + ctx.secret));
        }
        if (c["params"].is_array()) {
            for (const auto& p : c["params"].as_array()) {
                sub_params.push_back(p);
            }
        }
        sub["params"] = json::Value(std::move(sub_params));
        auto sub_resp = json::Parse(ctx.server.HandleJsonRpc(json::Value(std::move(sub)).dump()));
        if (sub_resp.is_object() && sub_resp["error"].is_null()) {
            json::Array wrap;
            wrap.push_back(sub_resp["result"]);
            out.push_back(json::Value(std::move(wrap)));
        } else if (sub_resp.is_object() && !sub_resp["error"].is_null()) {
            out.push_back(sub_resp["error"]);
        } else {
            json::Object fault;
            fault["code"] = static_cast<int64_t>(-32603);
            fault["message"] = "Internal error";
            out.push_back(json::Value(std::move(fault)));
        }
    }
    return MakeRpcResult(ctx.id, json::Value(std::move(out)));
}

const std::unordered_map<std::string_view, Aria2HandlerFn>& GetAria2RpcHandlers() {
    static const std::unordered_map<std::string_view, Aria2HandlerFn> kHandlers = {
        {"aria2.getVersion", [](const Aria2RpcContext& ctx) {
            json::Object res;
            res["version"] = "1.37.0";
            return MakeRpcResult(ctx.id, json::Value(std::move(res)));
        }},
        {"aria2.addUri", &HandleAria2AddUri},
        {"aria2.tellActive", &HandleAria2TellList},
        {"aria2.tellWaiting", &HandleAria2TellList},
        {"aria2.tellStopped", &HandleAria2TellList},
        {"aria2.pause", [](const Aria2RpcContext& ctx) {
            std::string gid = ctx.get_param(0).as_string();
            auto r = ctx.controller.PauseTask(gid);
            return r.ok() ? MakeRpcResult(ctx.id, json::Value(gid)) : MakeRpcError(ctx.id, 1, "Task not found");
        }},
        {"aria2.forcePause", [](const Aria2RpcContext& ctx) {
            std::string gid = ctx.get_param(0).as_string();
            auto r = ctx.controller.PauseTask(gid);
            return r.ok() ? MakeRpcResult(ctx.id, json::Value(gid)) : MakeRpcError(ctx.id, 1, "Task not found");
        }},
        {"aria2.unpause", [](const Aria2RpcContext& ctx) {
            std::string gid = ctx.get_param(0).as_string();
            auto r = ctx.controller.ResumeTask(gid);
            return r.ok() ? MakeRpcResult(ctx.id, json::Value(gid)) : MakeRpcError(ctx.id, 1, "Task not found");
        }},
        {"aria2.remove", [](const Aria2RpcContext& ctx) {
            std::string gid = ctx.get_param(0).as_string();
            auto r = ctx.controller.RemoveTask(gid, false);
            return r.ok() ? MakeRpcResult(ctx.id, json::Value(gid)) : MakeRpcError(ctx.id, 1, "Task not found");
        }},
        {"aria2.forceRemove", [](const Aria2RpcContext& ctx) {
            std::string gid = ctx.get_param(0).as_string();
            auto r = ctx.controller.RemoveTask(gid, false);
            return r.ok() ? MakeRpcResult(ctx.id, json::Value(gid)) : MakeRpcError(ctx.id, 1, "Task not found");
        }},
        {"aria2.tellStatus", [](const Aria2RpcContext& ctx) {
            std::string gid = ctx.get_param(0).as_string();
            auto t_opt = ctx.controller.GetTask(gid);
            if (!t_opt.has_value()) return MakeRpcError(ctx.id, 1, "Task not found");
            const auto& t = *t_opt;
            json::Object item;
            item["gid"] = t.task_id;
            item["status"] = TaskStateToString(t.state);
            item["totalLength"] = std::to_string(t.total_bytes);
            item["completedLength"] = std::to_string(t.downloaded_bytes);
            item["downloadSpeed"] = std::to_string(t.speed_bps);
            item["dir"] = t.save_dir;
            item["connections"] = std::to_string(std::max<uint32_t>(1u, t.max_connections));
            return MakeRpcResult(ctx.id, json::Value(std::move(item)));
        }},
        {"aria2.getFiles", [](const Aria2RpcContext& ctx) {
            std::string gid = ctx.get_param(0).as_string();
            auto t_opt = ctx.controller.GetTask(gid);
            if (!t_opt.has_value()) return MakeRpcError(ctx.id, 1, "Task not found");
            json::Array files;
            json::Object f;
            f["index"] = "1";
            f["path"] = (std::filesystem::path(t_opt->save_dir) / t_opt->file_name).string();
            f["length"] = std::to_string(t_opt->total_bytes);
            f["completedLength"] = std::to_string(t_opt->downloaded_bytes);
            f["selected"] = "true";
            files.push_back(json::Value(std::move(f)));
            return MakeRpcResult(ctx.id, json::Value(std::move(files)));
        }},
        {"aria2.getUris", [](const Aria2RpcContext& ctx) {
            std::string gid = ctx.get_param(0).as_string();
            auto t_opt = ctx.controller.GetTask(gid);
            if (!t_opt.has_value()) return MakeRpcError(ctx.id, 1, "Task not found");
            json::Array uris;
            json::Object u;
            u["uri"] = t_opt->url;
            u["status"] = (t_opt->state == TaskState::kDownloading) ? "used" : "waiting";
            uris.push_back(json::Value(std::move(u)));
            return MakeRpcResult(ctx.id, json::Value(std::move(uris)));
        }},
        {"aria2.getPeers", [](const Aria2RpcContext& ctx) { return MakeRpcResult(ctx.id, json::Value(json::Array{})); }},
        {"aria2.getServers", [](const Aria2RpcContext& ctx) { return MakeRpcResult(ctx.id, json::Value(json::Array{})); }},
        {"aria2.pauseAll", [](const Aria2RpcContext& ctx) { ctx.controller.PauseAllTasks(); return MakeRpcResult(ctx.id, json::Value("OK")); }},
        {"aria2.forcePauseAll", [](const Aria2RpcContext& ctx) { ctx.controller.PauseAllTasks(); return MakeRpcResult(ctx.id, json::Value("OK")); }},
        {"aria2.unpauseAll", [](const Aria2RpcContext& ctx) { ctx.controller.StartAllTasks(); return MakeRpcResult(ctx.id, json::Value("OK")); }},
        {"aria2.purgeDownloadResult", [](const Aria2RpcContext& ctx) {
            for (const auto& t : ctx.controller.ListTasks()) {
                if (t.state == TaskState::kCompleted || t.state == TaskState::kFailed || t.state == TaskState::kCanceled) {
                    (void)ctx.controller.RemoveTask(t.task_id, false);
                }
            }
            return MakeRpcResult(ctx.id, json::Value("OK"));
        }},
        {"aria2.removeDownloadResult", [](const Aria2RpcContext& ctx) {
            (void)ctx.controller.RemoveTask(ctx.get_param(0).as_string(), false);
            return MakeRpcResult(ctx.id, json::Value("OK"));
        }},
        {"aria2.getGlobalStat", [](const Aria2RpcContext& ctx) {
            uint64_t total_speed = 0;
            int num_active = 0, num_waiting = 0, num_stopped = 0;
            for (const auto& t : ctx.controller.ListTasks()) {
                if (t.state == TaskState::kDownloading || t.state == TaskState::kProbing) {
                    ++num_active;
                    total_speed += t.speed_bps;
                } else if (t.state == TaskState::kQueued || t.state == TaskState::kPaused) {
                    ++num_waiting;
                } else {
                    ++num_stopped;
                }
            }
            json::Object stat;
            stat["downloadSpeed"] = std::to_string(total_speed);
            stat["uploadSpeed"] = "0";
            stat["numActive"] = std::to_string(num_active);
            stat["numWaiting"] = std::to_string(num_waiting);
            stat["numStopped"] = std::to_string(num_stopped);
            stat["numStoppedTotal"] = std::to_string(num_stopped);
            return MakeRpcResult(ctx.id, json::Value(std::move(stat)));
        }},
        {"aria2.getGlobalOption", [](const Aria2RpcContext& ctx) {
            const auto s = ctx.controller.GetSettings();
            json::Object opts;
            opts["dir"] = s.default_download_dir;
            opts["max-concurrent-downloads"] = std::to_string(s.max_concurrent_tasks);
            opts["max-overall-download-limit"] = std::to_string(s.speed_limit_bps);
            opts["split"] = std::to_string(s.default_connections_per_task);
            return MakeRpcResult(ctx.id, json::Value(std::move(opts)));
        }},
        {"aria2.getOption", [](const Aria2RpcContext& ctx) {
            const auto s = ctx.controller.GetSettings();
            json::Object opts;
            opts["dir"] = s.default_download_dir;
            opts["max-concurrent-downloads"] = std::to_string(s.max_concurrent_tasks);
            opts["max-overall-download-limit"] = std::to_string(s.speed_limit_bps);
            opts["split"] = std::to_string(s.default_connections_per_task);
            return MakeRpcResult(ctx.id, json::Value(std::move(opts)));
        }},
        {"aria2.changeGlobalOption", &HandleAria2ChangeOption},
        {"aria2.changeOption", &HandleAria2ChangeOption},
        {"aria2.getSessionInfo", [](const Aria2RpcContext& ctx) {
            json::Object info;
            info["sessionId"] = "radium-aria2-session";
            return MakeRpcResult(ctx.id, json::Value(std::move(info)));
        }},
        {"aria2.saveSession", [](const Aria2RpcContext& ctx) { return MakeRpcResult(ctx.id, json::Value("OK")); }},
        {"system.listMethods", [](const Aria2RpcContext& ctx) {
            json::Array methods;
            for (const char* m : {
                     "aria2.addUri", "aria2.remove", "aria2.forceRemove", "aria2.pause",
                     "aria2.pauseAll", "aria2.forcePause", "aria2.forcePauseAll",
                     "aria2.unpause", "aria2.unpauseAll", "aria2.tellStatus",
                     "aria2.getUris", "aria2.getFiles", "aria2.getPeers", "aria2.getServers",
                     "aria2.tellActive", "aria2.tellWaiting", "aria2.tellStopped",
                     "aria2.changeOption", "aria2.getOption", "aria2.getGlobalOption",
                     "aria2.changeGlobalOption", "aria2.getGlobalStat",
                     "aria2.purgeDownloadResult", "aria2.removeDownloadResult",
                     "aria2.getVersion", "aria2.getSessionInfo", "aria2.saveSession",
                     "aria2.getNotifications",
                     "system.multicall", "system.listMethods", "system.listNotifications"}) {
                methods.push_back(json::Value(std::string(m)));
            }
            return MakeRpcResult(ctx.id, json::Value(std::move(methods)));
        }},
        {"aria2.getNotifications", &HandleAria2GetNotifications},
        {"system.listNotifications", [](const Aria2RpcContext& ctx) {
            json::Array notes;
            for (const char* n : {
                     "aria2.onDownloadStart", "aria2.onDownloadPause",
                     "aria2.onDownloadStop", "aria2.onDownloadComplete",
                     "aria2.onDownloadError", "aria2.onBtDownloadComplete"}) {
                notes.push_back(json::Value(std::string(n)));
            }
            return MakeRpcResult(ctx.id, json::Value(std::move(notes)));
        }},
        {"system.multicall", &HandleAria2Multicall},
    };
    return kHandlers;
}

} // namespace

std::string Aria2RpcServer::HandleJsonRpc(const std::string& json_body) {
    json::Value req;
    try {
        req = json::Parse(json_body);
    } catch (const std::exception&) {
        return MakeRpcError(json::Value(nullptr), -32700, "Parse error");
    }
    if (!req.is_object()) {
        return MakeRpcError(json::Value(nullptr), -32700, "Parse error");
    }
    const json::Value id = req["id"];
    std::string method = req["method"].as_string();
    const auto& params = req["params"];

    // Centralized constant-time secret verification middleware.
    if (m_secret.empty() || !params.is_array() || params.as_array().empty() ||
        !CheckSecret(params.as_array()[0].as_string())) {
        return MakeRpcError(id, 1, "Unauthorized");
    }

    const auto& handlers = GetAria2RpcHandlers();
    auto it = handlers.find(method);
    if (it == handlers.end()) {
        return MakeRpcError(id, -32601, "Method not found: " + method);
    }
    Aria2RpcContext ctx{*this, m_controller, m_secret, method, id, params, 1};
    return it->second(ctx);
}

bool Aria2RpcServer::Start(uint16_t port) {
#ifdef _WIN32
    if (m_running.load()) return true;
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(ls, 16) != 0) {
        closesocket(ls);
        return false;
    }
    m_listen_sock = static_cast<uintptr_t>(ls);
    m_running.store(true);
    m_thread = std::thread([this, ls]() {
        while (m_running.load()) {
            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(ls, &fds);
            timeval tv{0, 100000};
            if (select(0, &fds, nullptr, nullptr, &tv) <= 0) continue;
            SOCKET c = accept(ls, nullptr, nullptr);
            if (c == INVALID_SOCKET) continue;
            const DWORD rcv_timeout_ms = 5000;
            setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&rcv_timeout_ms), sizeof(rcv_timeout_ms));
            std::string raw;
            char buf[8192];
            size_t hdr_end = std::string::npos;
            while (raw.size() < 65536) {
                int n = recv(c, buf, sizeof(buf), 0);
                if (n <= 0) break;
                raw.append(buf, static_cast<size_t>(n));
                hdr_end = raw.find("\r\n\r\n");
                if (hdr_end != std::string::npos) break;
            }
            if (hdr_end != std::string::npos) {
                std::string hdrs = raw.substr(0, hdr_end);
                size_t content_len = 0;
                std::istringstream clss(hdrs);
                std::string line;
                while (std::getline(clss, line)) {
                    if (ToLowerStr(line).rfind("content-length:", 0) == 0) {
                        try {
                            content_len = static_cast<size_t>(std::stoull(line.substr(15)));
                        } catch (const std::exception& ex) {
                            RADIUM_LOG_WARN("RemoteControl", std::string("Invalid Content-Length header value: ") + ex.what());
                            content_len = 0;
                        }
                    }
                }
                if (content_len <= 1048576) {
                    while (raw.size() < hdr_end + 4 + content_len) {
                        int n = recv(c, buf, sizeof(buf), 0);
                        if (n <= 0) break;
                        raw.append(buf, static_cast<size_t>(n));
                    }
                    std::string body = (raw.size() >= hdr_end + 4)
                        ? raw.substr(hdr_end + 4, content_len)
                        : "";
                    std::string resp_body = HandleJsonRpc(body);
                    std::ostringstream oss;
                    oss << "HTTP/1.1 200 OK\r\nContent-Type: application/json"
                        << "\r\nContent-Length: " << resp_body.size() << "\r\nConnection: close\r\n\r\n" << resp_body;
                    std::string resp = oss.str();
                    send(c, resp.data(), static_cast<int>(resp.size()), 0);
                }
            }
            closesocket(c);
        }
    });
    return true;
#else
    (void)port;
    return false;
#endif
}

void Aria2RpcServer::Stop() {
#ifdef _WIN32
    m_running.store(false);
    if (m_listen_sock != static_cast<uintptr_t>(-1)) {
        closesocket(static_cast<SOCKET>(m_listen_sock));
        m_listen_sock = static_cast<uintptr_t>(-1);
    }
    if (m_thread.joinable()) m_thread.join();
#endif
}

// ============================================================================
// 4. CrashWatchdog (Out-of-process crash & UI-freeze minidump monitor)
// ============================================================================

std::optional<CrashMonitorArgs> CrashMonitorArgs::Parse(int argc, const char* const* argv) {
    CrashMonitorArgs out;
    bool found = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == CrashWatchdog::kMonitorArg && i + 1 < argc) {
            out.pipe_name = argv[++i];
            found = true;
        } else if (a == "--data" && i + 1 < argc) {
            out.data_dir = argv[++i];
        } else if (a == "--parent" && i + 1 < argc) {
            try { out.parent_pid = static_cast<uint32_t>(std::stoul(argv[++i])); } catch (const std::exception&) {}
        }
    }
    if (!found || out.pipe_name.empty() || out.parent_pid == 0) return std::nullopt;
    return out;
}

Result<std::filesystem::path> CrashWatchdog::WriteParentMinidump(
    uint32_t parent_pid,
    const std::filesystem::path& dump_dir,
    const std::string& reason) {
#ifdef _WIN32
    std::error_code ec;
    std::filesystem::create_directories(dump_dir, ec);

    // Rotate old .dmp / .json pairs (keep newest 5)
    {
        std::vector<std::filesystem::directory_entry> dmps;
        for (const auto& entry : std::filesystem::directory_iterator(dump_dir, ec)) {
            if (entry.is_regular_file() && entry.path().extension() == ".dmp") {
                dmps.push_back(entry);
            }
        }
        if (dmps.size() >= 5) {
            std::sort(dmps.begin(), dmps.end(), [](const auto& a, const auto& b) {
                std::error_code e1, e2;
                return a.last_write_time(e1) < b.last_write_time(e2);
            });
            const size_t to_remove = dmps.size() - 4;
            for (size_t i = 0; i < to_remove; ++i) {
                auto jp = dmps[i].path();
                jp.replace_extension(".json");
                std::filesystem::remove(dmps[i].path(), ec);
                std::filesystem::remove(jp, ec);
            }
        }
    }

    const int64_t ts = NowEpochS();
    auto stem = "radium_" + std::to_string(parent_pid) + "_" + std::to_string(ts);
    auto dump_path = dump_dir / (stem + ".dmp");
    auto meta_path = dump_dir / (stem + ".json");

    HMODULE hDbgHelp = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!hDbgHelp) {
        return Result<std::filesystem::path>::Err("ERR_DBGHELP", "Failed to load dbghelp.dll");
    }
    using MiniDumpWriteDumpFn = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
                                              PMINIDUMP_EXCEPTION_INFORMATION,
                                              PMINIDUMP_USER_STREAM_INFORMATION,
                                              PMINIDUMP_CALLBACK_INFORMATION);
    auto fn = reinterpret_cast<MiniDumpWriteDumpFn>(GetProcAddress(hDbgHelp, "MiniDumpWriteDump"));
    if (!fn) {
        FreeLibrary(hDbgHelp);
        return Result<std::filesystem::path>::Err("ERR_DBGHELP", "MiniDumpWriteDump not found");
    }

    HANDLE hProc = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, parent_pid);
    if (!hProc) {
        FreeLibrary(hDbgHelp);
        return Result<std::filesystem::path>::Err("ERR_OPEN_PROCESS", "Failed to open parent process for minidump");
    }
    HANDLE hFile = CreateFileW(dump_path.wstring().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        CloseHandle(hProc);
        FreeLibrary(hDbgHelp);
        return Result<std::filesystem::path>::Err("ERR_DUMP_FILE", "Failed to create minidump file");
    }

    BOOL ok = fn(hProc, parent_pid, hFile, MiniDumpWithThreadInfo, nullptr, nullptr, nullptr);
    CloseHandle(hFile);
    CloseHandle(hProc);
    FreeLibrary(hDbgHelp);
    if (!ok) {
        return Result<std::filesystem::path>::Err("ERR_MINIDUMP", "MiniDumpWriteDump failed");
    }
    json::Object meta;
    meta["version"] = json::Value(std::string(RADIUM_VERSION_STRING));
    meta["parentPid"] = json::Value(static_cast<int64_t>(parent_pid));
    meta["reason"] = json::Value(reason.empty() ? std::string("watchdog_dump") : reason);
    meta["timestampEpochS"] = json::Value(ts);
    (void)PathSanitizer::AtomicWriteFile(meta_path, json::Value(std::move(meta)).dump());
    return Result<std::filesystem::path>::Ok(dump_path);
#else
    (void)parent_pid;
    (void)dump_dir;
    (void)reason;
    return Result<std::filesystem::path>::Err("ERR_UNSUPPORTED", "Windows minidump only");
#endif
}

bool CrashWatchdog::StartMonitorProcess(
    const std::filesystem::path& exe_path,
    const std::filesystem::path& data_dir) {
#ifdef _WIN32
    DWORD pid = GetCurrentProcessId();
    std::wstring pipe_name = L"\\\\.\\pipe\\RadiumCrash_" + std::to_wstring(pid);
    std::wstring cmd = L"\"" + exe_path.wstring() + L"\" --crash-monitor \"" + pipe_name +
                       L"\" --data \"" + data_dir.wstring() + L"\" --parent " + std::to_wstring(pid);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_FORCEOFFFEEDBACK | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    (void)exe_path;
    (void)data_dir;
    return false;
#endif
}

int CrashWatchdog::RunMonitorLoop(const CrashMonitorArgs& args) {
#ifdef _WIN32
    // Clear any Windows app-starting cursor feedback immediately for this headless monitor process.
    MSG init_msg{};
    PeekMessageW(&init_msg, nullptr, 0, 0, PM_NOREMOVE);
    HANDLE hParent = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_INFORMATION, FALSE, args.parent_pid);
    if (!hParent) return 1;
    std::wstring wpipe(args.pipe_name.begin(), args.pipe_name.end());
    HANDLE hPipe = CreateNamedPipeW(
        wpipe.c_str(), PIPE_ACCESS_INBOUND,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, 4096, 4096, 0, nullptr);

    bool dumped_on_request = false;
    while (WaitForSingleObject(hParent, 200) == WAIT_TIMEOUT) {
        if (hPipe != INVALID_HANDLE_VALUE) {
            ConnectNamedPipe(hPipe, nullptr);
            char buf[256]{};
            DWORD got = 0;
            if (ReadFile(hPipe, buf, sizeof(buf) - 1, &got, nullptr) && got > 0) {
                std::string msg(buf, got);
                if (msg.find("DUMP") != std::string::npos) {
                    if (WriteParentMinidump(args.parent_pid, args.data_dir / "crashes", msg).ok()) {
                        dumped_on_request = true;
                    }
                }
                DisconnectNamedPipe(hPipe);
            }
        }
    }
    DWORD exit_code = 0;
    GetExitCodeProcess(hParent, &exit_code);
    if (exit_code != 0 && !dumped_on_request) {
        WriteParentMinidump(args.parent_pid, args.data_dir / "crashes", "abnormal_exit");
    }
    if (hPipe != INVALID_HANDLE_VALUE) CloseHandle(hPipe);
    CloseHandle(hParent);
    return 0;
#else
    (void)args;
    return 1;
#endif
}

} // namespace radium::remote
