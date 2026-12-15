// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Independent TeraBox Module Unit Tests

#include "terabox/terabox_api.h"
#include "terabox/terabox_auth.h"
#include "terabox/terabox_downloader.h"
#include "terabox/terabox_engine.h"
#include "terabox/terabox_node.h"
#include "terabox/terabox_resume.h"
#include "terabox/terabox_share.h"
#include "terabox/terabox_transfer.h"
#include "terabox/terabox_types.h"
#include "terabox/terabox_url_parser.h"
#include "core/download_controller.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

using namespace radium::terabox;

namespace {

class MockTeraBoxTransport final : public ITeraBoxHttpTransport {
public:
    struct RecordedReq {
        std::string method;
        std::string url;
        std::string body;
        std::map<std::string, std::string> headers;
    };

    using RequestHandler = std::function<TeraBoxResult<TeraBoxHttpResponse>(const RecordedReq&)>;
    using RangeHandler = std::function<TeraBoxResult<TeraBoxHttpResponse>(
        const std::string& url,
        uint64_t start_byte,
        std::optional<uint64_t> end_byte,
        const std::map<std::string, std::string>& headers,
        const std::function<bool(const uint8_t*, size_t)>& on_chunk)>;

    RequestHandler on_request;
    RangeHandler on_range;
    std::mutex mutex;
    std::vector<RecordedReq> requests;

    TeraBoxResult<TeraBoxHttpResponse> Request(
        const std::string& method,
        const std::string& url,
        const std::string& body,
        const std::map<std::string, std::string>& headers,
        bool /*follow_redirects*/,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<bool>* pause_flag) override {
        if (cancel_flag.load()) return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_CANCELED", "Canceled");
        if (pause_flag && pause_flag->load()) return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_PAUSED", "Paused");
        RecordedReq rec{method, url, body, headers};
        {
            std::lock_guard<std::mutex> lk(mutex);
            requests.push_back(rec);
        }
        if (on_request) return on_request(rec);
        return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_MOCK", "No on_request handler");
    }

    TeraBoxResult<TeraBoxHttpResponse> DownloadRange(
        const std::string& url,
        uint64_t start_byte,
        std::optional<uint64_t> end_byte_inclusive,
        const std::map<std::string, std::string>& headers,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<bool>& pause_flag,
        const std::function<bool(const uint8_t*, size_t)>& on_chunk) override {
        if (cancel_flag.load()) return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_CANCELED", "Canceled");
        if (pause_flag.load()) return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_PAUSED", "Paused");
        if (on_range) return on_range(url, start_byte, end_byte_inclusive, headers, on_chunk);
        return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_MOCK", "No on_range handler");
    }
};

std::filesystem::path MakeTempDir(const std::string& suffix) {
    auto dir = std::filesystem::temp_directory_path() / ("radium_terabox_test_" + suffix);
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    return dir;
}

void TestUrlParsing() {
    assert(TeraBoxDownloadEngine::IsTeraBoxUrl("https://www.terabox.com/s/1AbCdEfGhIjK"));
    assert(TeraBoxDownloadEngine::IsTeraBoxUrl("https://1024tera.com/s/1XyZ_987-654"));
    assert(TeraBoxDownloadEngine::IsTeraBoxUrl("https://nephobox.com/sharing/link?surl=AbCd1234"));
    assert(TeraBoxDownloadEngine::IsTeraBoxUrl("https://teraboxapp.com/wap/share/link?surl=1TestSurl&pwd=abcd"));
    assert(!TeraBoxDownloadEngine::IsTeraBoxUrl("https://mega.nz/file/abc#def"));
    assert(!TeraBoxDownloadEngine::IsTeraBoxUrl("https://example.com/s/1AbCdEfGhIjK"));
    assert(!TeraBoxDownloadEngine::IsTeraBoxUrl("https://www.terabox.com/main"));

    auto p1 = TeraBoxUrlParser::ParseUrl("https://www.terabox.com/s/1AbCdEfGhIjK?pwd=1234&fs_id=987654321");
    assert(p1.ok());
    assert(p1.value->host == "www.terabox.com");
    assert(p1.value->surl == "AbCdEfGhIjK");
    assert(p1.value->shorturl_param == "1AbCdEfGhIjK");
    assert(p1.value->password == "1234");
    assert(p1.value->target_fs_id == 987654321ULL);
    assert(p1.value->type == TeraBoxLinkType::kShareFileInFolder);

    auto p2 = TeraBoxUrlParser::ParseUrl("https://1024tera.com/sharing/link?surl=MySurl99");
    assert(p2.ok());
    assert(p2.value->surl == "MySurl99");
    assert(p2.value->shorturl_param == "1MySurl99");
    assert(p2.value->type == TeraBoxLinkType::kShareLink);
}

void TestAuthAndSign() {
    TeraBoxAuthSession auth("www.terabox.com");
    auth.SetNdusOrCookieHeader("my_ndus_token");
    assert(auth.BuildCookieHeader().find("ndus=my_ndus_token") != std::string::npos);

    auth.MergeSetCookies({"BDCLND=secret123; Path=/; HttpOnly", "csrf=xyz; Path=/"});
    std::string ch = auth.BuildCookieHeader();
    assert(ch.find("BDCLND=secret123") != std::string::npos);
    assert(ch.find("csrf=xyz") != std::string::npos);

    std::string html = "<script>var a=decodeURIComponent('function%20fn%28a%29%7Bwindow.jsToken%20%3D%20a%7D%3Bfn%28%22TEST_JS_TOKEN_123%22%29')</script>";
    assert(auth.ExtractTokensFromHtml(html));
    assert(auth.GetJsToken() == "TEST_JS_TOKEN_123");

    std::string sig = TeraBoxAuthSession::ComputeDownloadSign("key123", "hello");
    assert(!sig.empty());
}

void TestSingleFileShareDownloadAndResume() {
    auto tmp = MakeTempDir("single");
    auto transport = std::make_shared<MockTeraBoxTransport>();

    std::vector<uint8_t> payload(1536 * 1024); // 1.5 MB (> 512 KB segment)
    for (size_t i = 0; i < payload.size(); ++i) {
        payload[i] = static_cast<uint8_t>((i * 31 + 7) & 0xFF);
    }

    transport->on_request = [&](const MockTeraBoxTransport::RecordedReq& req) -> TeraBoxResult<TeraBoxHttpResponse> {
        TeraBoxHttpResponse resp;
        resp.status_code = 200;
        std::string body;
        if (req.url.find("/main") != std::string::npos) {
            body = "function%20fn%28a%29%7Bwindow.jsToken%20%3D%20a%7D%3Bfn%28%22TOK1%22%29";
        } else if (req.url.find("/api/shorturlinfo") != std::string::npos) {
            body = R"({"errno":0,"title":"sample.bin","shareid":100,"uk":200,"pwd":0})";
        } else if (req.url.find("/share/list") != std::string::npos) {
            body = R"({"errno":0,"list":[{"fs_id":555123,"server_filename":"sample_real.bin","path":"/sample_real.bin","isdir":0,"size":1572864,"dlink":"https://d.terabox.com/file/555123"}]})";
        } else {
            body = R"({"errno":0})";
        }
        resp.body.assign(body.begin(), body.end());
        return TeraBoxResult<TeraBoxHttpResponse>::Ok(std::move(resp));
    };

    std::atomic<int> range_calls{0};
    std::atomic<bool> pause_flag{false};
    std::atomic<bool> cancel_flag{false};

    transport->on_range = [&](const std::string& /*url*/,
                              uint64_t start_byte,
                              std::optional<uint64_t> end_byte,
                              const std::map<std::string, std::string>& /*headers*/,
                              const std::function<bool(const uint8_t*, size_t)>& on_chunk) -> TeraBoxResult<TeraBoxHttpResponse> {
        int call_num = ++range_calls;
        uint64_t end = end_byte.value_or(payload.size() - 1);
        TeraBoxHttpResponse resp;
        resp.status_code = 206;
        if (call_num == 2) {
            // Simulate pause during second segment
            pause_flag.store(true);
            return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_PAUSED", "Paused");
        }
        if (!on_chunk(payload.data() + start_byte, static_cast<size_t>(end - start_byte + 1))) {
            return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_PAUSED", "Paused");
        }
        return TeraBoxResult<TeraBoxHttpResponse>::Ok(std::move(resp));
    };

    TeraBoxDownloadEngine engine(transport);
    TeraBoxTransferOptions opts;
    opts.segment_size = 512ULL * 1024ULL;
    opts.max_connections = 2;

    std::filesystem::path part_path = tmp / "sample.part";
    uint64_t last_speed = 0;
    auto res1 = engine.Download(
        "https://www.terabox.com/s/1AbCdEf",
        tmp,
        "",
        part_path,
        opts,
        pause_flag,
        cancel_flag,
        nullptr,
        [&](const TeraBoxProgress& p) {
            last_speed = p.speed_bps;
        });
    assert(!res1.ok());
    assert(res1.error->code == "ERR_TERABOX_PAUSED");
    assert(std::filesystem::exists(TeraBoxResumeState::SidecarPath(part_path)));

    // Resume!
    pause_flag.store(false);
    auto res2 = engine.Download(
        "https://www.terabox.com/s/1AbCdEf",
        tmp,
        "",
        part_path,
        opts,
        pause_flag,
        cancel_flag,
        nullptr,
        nullptr);
    assert(res2.ok());
    assert(res2.value->final_name == "sample_real.bin");
    assert(res2.value->total_downloaded_bytes == payload.size());
    assert(!std::filesystem::exists(TeraBoxResumeState::SidecarPath(part_path)));

    // Verify exact file bytes
    std::ifstream ifs(part_path, std::ios::binary);
    std::vector<uint8_t> actual((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    assert(actual == payload);

    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
}

void TestPasswordFolderAndSingleFileSelection() {
    auto tmp = MakeTempDir("folder");
    auto transport = std::make_shared<MockTeraBoxTransport>();
    std::atomic<bool> unlocked{false};

    transport->on_request = [&](const MockTeraBoxTransport::RecordedReq& req) -> TeraBoxResult<TeraBoxHttpResponse> {
        TeraBoxHttpResponse resp;
        resp.status_code = 200;
        std::string body;
        if (req.url.find("/main") != std::string::npos) {
            body = "function%20fn%28a%29%7Bwindow.jsToken%20%3D%20a%7D%3Bfn%28%22TOK2%22%29";
        } else if (req.url.find("/api/shorturlinfo") != std::string::npos) {
            body = R"({"errno":0,"title":"MyFolder","shareid":1,"uk":2,"pwd":1})";
        } else if (req.url.find("/share/verify") != std::string::npos) {
            if (req.body.find("pwd=secret") != std::string::npos) {
                unlocked.store(true);
                body = R"({"errno":0,"randsk":"cookie_randsk"})";
            } else {
                body = R"({"errno":-105,"errmsg":"wrong password"})";
            }
        } else if (req.url.find("/share/list") != std::string::npos) {
            if (!unlocked.load()) {
                body = R"({"errno":-9})";
            } else if (req.url.find("root=1") != std::string::npos) {
                body = R"({"errno":0,"list":[{"fs_id":10,"server_filename":"RootFolder","path":"/RootFolder","isdir":1,"size":0}]})";
            } else {
                body = R"({"errno":0,"list":[
                    {"fs_id":101,"server_filename":"a.txt","path":"/RootFolder/a.txt","isdir":0,"size":5,"dlink":"https://d.terabox.com/101"},
                    {"fs_id":102,"server_filename":"b.txt","path":"/RootFolder/b.txt","isdir":0,"size":6,"dlink":"https://d.terabox.com/102"}
                ]})";
            }
        }
        resp.body.assign(body.begin(), body.end());
        return TeraBoxResult<TeraBoxHttpResponse>::Ok(std::move(resp));
    };

    transport->on_range = [&](const std::string& url,
                              uint64_t /*start_byte*/,
                              std::optional<uint64_t> /*end_byte*/,
                              const std::map<std::string, std::string>& /*headers*/,
                              const std::function<bool(const uint8_t*, size_t)>& on_chunk) -> TeraBoxResult<TeraBoxHttpResponse> {
        TeraBoxHttpResponse resp;
        resp.status_code = 200;
        std::string data = (url.find("101") != std::string::npos) ? "hello" : "world!";
        on_chunk(reinterpret_cast<const uint8_t*>(data.data()), data.size());
        return TeraBoxResult<TeraBoxHttpResponse>::Ok(std::move(resp));
    };

    TeraBoxDownloadEngine engine(transport);
    std::atomic<bool> pause_flag{false};
    std::atomic<bool> cancel_flag{false};

    // 1. Wrong password fails cleanly
    TeraBoxTransferOptions wrong_opts;
    wrong_opts.password = "bad";
    auto bad_probe = engine.Probe("https://www.terabox.com/s/1FolderX", wrong_opts, &cancel_flag);
    assert(!bad_probe.ok());
    assert(bad_probe.error->code == "ERR_TERABOX_WRONG_PASSWORD");

    // 2. Single file selection inside folder downloads ONLY fs_id 102
    unlocked.store(false);
    TeraBoxTransferOptions single_opts;
    single_opts.password = "secret";
    single_opts.target_fs_id = 102;
    auto part_single = tmp / "single.part";
    auto single_res = engine.Download(
        "https://www.terabox.com/s/1FolderX", tmp, "", part_single, single_opts, pause_flag, cancel_flag, nullptr, nullptr);
    assert(single_res.ok());
    assert(single_res.value->final_name == "b.txt");
    assert(single_res.value->total_downloaded_bytes == 6);

    // 3. Full folder download preserves both files
    unlocked.store(false);
    TeraBoxTransferOptions folder_opts;
    folder_opts.password = "secret";
    auto folder_res = engine.Download(
        "https://www.terabox.com/s/1FolderX", tmp, "", tmp / "folder.part", folder_opts, pause_flag, cancel_flag, nullptr, nullptr);
    assert(folder_res.ok());
    assert(folder_res.value->saved_files.size() == 2);
    assert(folder_res.value->total_downloaded_bytes == 11);

    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
}

void TestRegionRedirectAndJsTokenBoundedRefresh() {
    auto transport = std::make_shared<MockTeraBoxTransport>();
    int list_calls = 0;
    transport->on_request = [&](const MockTeraBoxTransport::RecordedReq& req) -> TeraBoxResult<TeraBoxHttpResponse> {
        TeraBoxHttpResponse resp;
        resp.status_code = 200;
        std::string body;
        if (req.url.find("/main") != std::string::npos) {
            body = "window.jsToken=\"FRESH_TOK\"";
        } else if (req.url.find("/api/shorturlinfo") != std::string::npos) {
            body = R"({"errno":0,"title":"t.zip"})";
        } else if (req.url.find("/share/list") != std::string::npos) {
            ++list_calls;
            if (list_calls == 1) {
                resp.headers["url-domain-prefix"] = "jp";
                body = R"({"errno":-6})";
            } else {
                assert(req.url.find("https://jp.terabox.com/") == 0);
                body = R"({"errno":0,"list":[{"fs_id":1,"server_filename":"t.zip","path":"/t.zip","isdir":0,"size":10,"dlink":"https://d.terabox.com/1"}]})";
            }
        }
        resp.body.assign(body.begin(), body.end());
        return TeraBoxResult<TeraBoxHttpResponse>::Ok(std::move(resp));
    };

    TeraBoxDownloadEngine engine(transport);
    auto probe = engine.Probe("https://www.terabox.com/s/1RegionTest");
    assert(probe.ok());
    assert(probe.value->root_name == "t.zip");
    assert(list_calls == 2);
}

void TestControllerRoutingSeparation() {
    auto tmp = MakeTempDir("routing");
    radium::ControllerConfig cfg;
    cfg.state_db_path = tmp / "state.db";
    cfg.default_download_dir = tmp / "downloads";
    cfg.temp_root_dir = tmp / "tmp";
    std::error_code ec;
    std::filesystem::create_directories(cfg.default_download_dir, ec);
    std::filesystem::create_directories(cfg.temp_root_dir, ec);

    radium::DownloadController ctrl(cfg);

    radium::TaskModel tb_task;
    tb_task.url = "https://www.terabox.com/s/1AbCdEfGhIjK";
    tb_task.save_dir = cfg.default_download_dir.string();
    auto tb_res = ctrl.AddTask(tb_task, /*start_immediately=*/false);
    assert(tb_res.ok());
    assert(tb_res.value->task_type == radium::TaskType::kTeraBox);

    radium::TaskModel http_task;
    http_task.url = "https://example.com/archive.zip";
    http_task.save_dir = cfg.default_download_dir.string();
    auto http_res = ctrl.AddTask(http_task, /*start_immediately=*/false);
    assert(http_res.ok());
    assert(http_res.value->task_type == radium::TaskType::kHttpFile);

    radium::TaskModel mega_task;
    mega_task.url = "https://mega.nz/file/abc12345#key1234567890123456789012345678901234567890";
    mega_task.save_dir = cfg.default_download_dir.string();
    auto mega_res = ctrl.AddTask(mega_task, /*start_immediately=*/false);
    assert(mega_res.ok());
    assert(mega_res.value->task_type == radium::TaskType::kMega);

    std::filesystem::remove_all(tmp, ec);
}

} // namespace

int main(int argc, char** argv) {
    TestUrlParsing();
    TestAuthAndSign();
    TestSingleFileShareDownloadAndResume();
    TestPasswordFolderAndSingleFileSelection();
    TestRegionRedirectAndJsTokenBoundedRefresh();
    TestControllerRoutingSeparation();
    std::cout << "[PASS] All TeraBox unit tests passed." << std::endl;

    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--live-smoke") {
            std::atomic<bool> cancel{false};
            TeraBoxApiClient live_api;
            auto jt_res = live_api.RefreshJsToken(cancel);
            std::cout << "[LIVE] RefreshJsToken ok=" << jt_res.ok()
                      << " host=" << live_api.Auth().GetBaseHost()
                      << " jsToken_len=" << live_api.Auth().GetJsToken().size() << std::endl;
            auto info_res = live_api.GetShortUrlInfo("1invalidtest", cancel);
            std::cout << "[LIVE] GetShortUrlInfo(1invalidtest) ok=" << info_res.ok()
                      << " code=" << (info_res.ok() ? "OK" : info_res.error->code)
                      << " errno=" << (info_res.ok() ? 0 : info_res.error->api_errno) << std::endl;
        }
    }
    return 0;
}
