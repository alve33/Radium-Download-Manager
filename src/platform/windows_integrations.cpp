// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Windows OS & Workflow Integrations
#include "platform/windows_integrations.hpp"
#include "common/win32_raii.hpp"

#include <algorithm>
#include <cctype>
#include <vector>

#ifdef _WIN32
#include <netlistmgr.h>
#include <ole2.h>
#include <roapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winstring.h>
#include <windows.data.xml.dom.h>
#include <windows.ui.notifications.h>
#endif

namespace radium::platform {

namespace {

std::string UrlDecodeStr(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') {
            out.push_back(' ');
        } else if (s[i] == '%' && i + 2 < s.size() &&
                   std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
                   std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out.push_back(static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16)));
            i += 2;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

#ifdef _WIN32
std::wstring ToWide(const std::string& s) {
    if (s.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring w(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), needed);
    return w;
}

std::string ToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string s(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), needed, nullptr, nullptr);
    return s;
}

std::optional<uint32_t> ReadRegDword(HKEY root, const wchar_t* subkey, const wchar_t* value_name) {
    DWORD val = 0;
    DWORD sz = sizeof(val);
    DWORD type = 0;
    LSTATUS st = RegGetValueW(root, subkey, value_name, RRF_RT_REG_DWORD, &type, &val, &sz);
    if (st == ERROR_SUCCESS) return static_cast<uint32_t>(val);
    return std::nullopt;
}

bool WriteRegString(HKEY root, const std::wstring& subkey, const wchar_t* value_name, const std::wstring& value) {
    HKEY hkey = nullptr;
    if (RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hkey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    DWORD bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    LSTATUS st = RegSetValueExW(hkey, value_name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), bytes);
    RegCloseKey(hkey);
    return st == ERROR_SUCCESS;
}

std::wstring GetCurrentExePathW() {
    wchar_t buf[MAX_PATH]{};
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return (n > 0) ? std::wstring(buf, n) : L"";
}

class RadiumDropTarget final : public IDropTarget {
public:
    RadiumDropTarget(std::function<void(const std::string&)> on_drop,
                     std::function<void(bool)> on_drag_state)
        : m_ref_count(1), m_on_drop(std::move(on_drop)), m_on_drag_state(std::move(on_drag_state)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDropTarget) {
            *ppv = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_ref_count));
    }

    ULONG STDMETHODCALLTYPE Release() override {
        LONG next = InterlockedDecrement(&m_ref_count);
        if (next == 0) delete this;
        return static_cast<ULONG>(next);
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* pDataObj, DWORD, POINTL, DWORD* pdwEffect) override {
        m_can_accept = CanAccept(pDataObj);
        if (pdwEffect) *pdwEffect = m_can_accept ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        if (m_on_drag_state) m_on_drag_state(m_can_accept);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD* pdwEffect) override {
        if (pdwEffect) *pdwEffect = m_can_accept ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragLeave() override {
        m_can_accept = false;
        if (m_on_drag_state) m_on_drag_state(false);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Drop(IDataObject* pDataObj, DWORD, POINTL, DWORD* pdwEffect) override {
        m_can_accept = false;
        if (m_on_drag_state) m_on_drag_state(false);
        if (!pDataObj) {
            if (pdwEffect) *pdwEffect = DROPEFFECT_NONE;
            return E_INVALIDARG;
        }
        std::string dropped = ExtractDroppedItem(pDataObj);
        if (!dropped.empty() && m_on_drop) {
            m_on_drop(dropped);
            if (pdwEffect) *pdwEffect = DROPEFFECT_COPY;
            return S_OK;
        }
        if (pdwEffect) *pdwEffect = DROPEFFECT_NONE;
        return S_OK;
    }

private:
    static bool CanAccept(IDataObject* pDataObj) {
        if (!pDataObj) return false;
        static const CLIPFORMAT cf_url_w = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"UniformResourceLocatorW"));
        CLIPFORMAT formats[] = { cf_url_w, CF_UNICODETEXT, CF_HDROP };
        for (CLIPFORMAT cf : formats) {
            FORMATETC fmt{ cf, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
            if (pDataObj->QueryGetData(&fmt) == S_OK) return true;
        }
        return false;
    }

    static std::string ExtractDroppedItem(IDataObject* pDataObj) {
        static const CLIPFORMAT cf_url_w = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"UniformResourceLocatorW"));
        const CLIPFORMAT text_formats[] = { cf_url_w, static_cast<CLIPFORMAT>(CF_UNICODETEXT) };
        for (CLIPFORMAT cf : text_formats) {
            FORMATETC fmt{ cf, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
            STGMEDIUM stg{};
            if (pDataObj->GetData(&fmt, &stg) == S_OK) {
                std::string out;
                if (stg.hGlobal) {
                    const wchar_t* ptr = static_cast<const wchar_t*>(GlobalLock(stg.hGlobal));
                    if (ptr) {
                        out = ToUtf8(std::wstring(ptr));
                        GlobalUnlock(stg.hGlobal);
                    }
                }
                ReleaseStgMedium(&stg);
                while (!out.empty() && (out.back() == '\r' || out.back() == '\n' || out.back() == ' ')) out.pop_back();
                if (!out.empty()) return out;
            }
        }
        FORMATETC hdrop_fmt{ CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM hdrop_stg{};
        if (pDataObj->GetData(&hdrop_fmt, &hdrop_stg) == S_OK) {
            std::string out;
            if (hdrop_stg.hGlobal) {
                HDROP hd = static_cast<HDROP>(GlobalLock(hdrop_stg.hGlobal));
                if (hd) {
                    wchar_t path[MAX_PATH]{};
                    if (DragQueryFileW(hd, 0, path, MAX_PATH) > 0) {
                        out = ToUtf8(std::wstring(path));
                    }
                    GlobalUnlock(hdrop_stg.hGlobal);
                }
            }
            ReleaseStgMedium(&hdrop_stg);
            return out;
        }
        return {};
    }

    LONG m_ref_count{1};
    bool m_can_accept{false};
    std::function<void(const std::string&)> m_on_drop;
    std::function<void(bool)> m_on_drag_state;
};
#endif

} // namespace

bool WindowsIntegrations::KeepsZoneInformation(
    std::optional<uint32_t> machine_policy,
    std::optional<uint32_t> user_policy) {
    if (machine_policy.has_value()) return *machine_policy != 1;
    if (user_policy.has_value()) return *user_policy != 1;
    return true;
}

bool WindowsIntegrations::WriteZoneIdentifier(
    const std::filesystem::path& file_path,
    const std::string& url,
    const std::string& referrer,
    bool user_option_enabled) {
    if (!user_option_enabled || file_path.empty()) return false;
#ifdef _WIN32
    // Guard: never create an empty placeholder file by opening :Zone.Identifier on a missing path,
    // directory, or reparse point.
    const DWORD attrs = GetFileAttributesW(file_path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES ||
        (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
        (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return false;
    }

    constexpr const wchar_t* kAttachPolicy = L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Attachments";
    auto mach = ReadRegDword(HKEY_LOCAL_MACHINE, kAttachPolicy, L"SaveZoneInformation");
    auto user = ReadRegDword(HKEY_CURRENT_USER, kAttachPolicy, L"SaveZoneInformation");
    if (!KeepsZoneInformation(mach, user)) return false;

    std::wstring ads_path = file_path.wstring() + L":Zone.Identifier";
    radium::win32::UniqueHandle hFile(CreateFileW(
        ads_path.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr));
    if (!hFile.valid()) return false;

    std::string content = "[ZoneTransfer]\r\nZoneId=3\r\n";
    if (!referrer.empty() && referrer.find('\r') == std::string::npos && referrer.find('\n') == std::string::npos) {
        content += "ReferrerUrl=" + referrer + "\r\n";
    }
    if (!url.empty() && url.find('\r') == std::string::npos && url.find('\n') == std::string::npos) {
        content += "HostUrl=" + url + "\r\n";
    }
    DWORD written = 0;
    BOOL ok = WriteFile(hFile.get(), content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
    return ok != FALSE && written == content.size();
#else
    (void)url;
    (void)referrer;
    return false;
#endif
}

std::optional<std::string> WindowsIntegrations::ReadZoneIdentifier(const std::filesystem::path& file_path) {
    if (file_path.empty()) return std::nullopt;
#ifdef _WIN32
    const DWORD attrs = GetFileAttributesW(file_path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES ||
        (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
        (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return std::nullopt;
    }

    std::wstring ads_path = file_path.wstring() + L":Zone.Identifier";
    radium::win32::UniqueHandle hFile(CreateFileW(
        ads_path.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr));
    if (!hFile.valid()) return std::nullopt;

    constexpr size_t kMaxReadBytes = 16384;
    std::string buf(kMaxReadBytes, '\0');
    DWORD total_read = 0;
    while (total_read < kMaxReadBytes) {
        DWORD chunk = 0;
        if (!ReadFile(hFile.get(), buf.data() + total_read,
                      static_cast<DWORD>(kMaxReadBytes - total_read), &chunk, nullptr)) {
            return std::nullopt;
        }
        if (chunk == 0) break;
        total_read += chunk;
    }
    buf.resize(total_read);
    return buf;
#else
    return std::nullopt;
#endif
}

void WindowsIntegrations::SetDownloadKeepAlive(bool active) {
#ifdef _WIN32
    if (active) {
        SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
    } else {
        SetThreadExecutionState(ES_CONTINUOUS);
    }
#else
    (void)active;
#endif
}

bool WindowsIntegrations::IsMeteredNetwork() {
#ifdef _WIN32
    HRESULT hr_com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool owns_com = (hr_com == S_OK || hr_com == S_FALSE);
    bool metered = false;
    INetworkListManager* nlm = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL,
                                   IID_INetworkListManager, reinterpret_cast<void**>(&nlm))) && nlm) {
        INetworkCostManager* ncm = nullptr;
        if (SUCCEEDED(nlm->QueryInterface(IID_INetworkCostManager, reinterpret_cast<void**>(&ncm))) && ncm) {
            DWORD cost = 0;
            if (SUCCEEDED(ncm->GetCost(&cost, nullptr))) {
                constexpr DWORD kMeteredMask = NLM_CONNECTION_COST_FIXED |
                                               NLM_CONNECTION_COST_VARIABLE |
                                               NLM_CONNECTION_COST_ROAMING |
                                               NLM_CONNECTION_COST_OVERDATALIMIT;
                metered = (cost & kMeteredMask) != 0;
            }
            ncm->Release();
        }
        nlm->Release();
    }
    if (owns_com) CoUninitialize();
    return metered;
#else
    return false;
#endif
}

bool WindowsIntegrations::SetRunAtLogin(bool enable) {
#ifdef _WIN32
    constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    constexpr const wchar_t* kValName = L"RadiumDownloadManager";
    if (!enable) {
        HKEY hkey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &hkey) != ERROR_SUCCESS) {
            return true;
        }
        RegDeleteValueW(hkey, kValName);
        RegCloseKey(hkey);
        return true;
    }
    std::wstring exe = GetCurrentExePathW();
    if (exe.empty()) return false;
    return WriteRegString(HKEY_CURRENT_USER, kRunKey, kValName, L"\"" + exe + L"\" --minimized");
#else
    (void)enable;
    return false;
#endif
}

bool WindowsIntegrations::IsRunAtLoginEnabled() {
#ifdef _WIN32
    constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    DWORD type = 0;
    DWORD sz = 0;
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, L"RadiumDownloadManager", RRF_RT_REG_SZ, &type, nullptr, &sz) == ERROR_SUCCESS;
#else
    return false;
#endif
}

bool WindowsIntegrations::RegisterUrlScheme(const std::string& scheme) {
#ifdef _WIN32
    std::wstring exe = GetCurrentExePathW();
    if (exe.empty() || scheme.empty()) return false;
    std::wstring wscheme = ToWide(scheme);
    std::wstring root = L"Software\\Classes\\" + wscheme;
    if (!WriteRegString(HKEY_CURRENT_USER, root, nullptr, L"URL:Radium Download Manager Protocol")) return false;
    if (!WriteRegString(HKEY_CURRENT_USER, root, L"URL Protocol", L"")) return false;
    return WriteRegString(HKEY_CURRENT_USER, root + L"\\shell\\open\\command", nullptr, L"\"" + exe + L"\" \"%1\"");
#else
    (void)scheme;
    return false;
#endif
}

bool WindowsIntegrations::UnregisterUrlScheme(const std::string& scheme) {
#ifdef _WIN32
    std::wstring root = L"Software\\Classes\\" + ToWide(scheme);
    RegDeleteTreeW(HKEY_CURRENT_USER, root.c_str());
    return true;
#else
    (void)scheme;
    return false;
#endif
}

bool WindowsIntegrations::RegisterTorrentAssociation() {
#ifdef _WIN32
    std::wstring exe = GetCurrentExePathW();
    if (exe.empty()) return false;
    const std::wstring prog_id = L"Radium.torrent";
    const std::wstring expected_cmd = L"\"" + exe + L"\" \"%1\"";

    auto read_default = [](const std::wstring& subkey) -> std::wstring {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
            return {};
        }
        wchar_t buf[1024]{};
        DWORD sz = sizeof(buf);
        DWORD type = 0;
        LONG rc = RegQueryValueExW(hKey, nullptr, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz);
        RegCloseKey(hKey);
        if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) return {};
        return std::wstring(buf);
    };

    if (read_default(L"Software\\Classes\\.torrent") == prog_id &&
        read_default(L"Software\\Classes\\" + prog_id + L"\\shell\\open\\command") == expected_cmd) {
        return true;
    }

    WriteRegString(HKEY_CURRENT_USER, L"Software\\Classes\\" + prog_id, nullptr, L"BitTorrent Metainfo File");
    WriteRegString(HKEY_CURRENT_USER, L"Software\\Classes\\" + prog_id + L"\\DefaultIcon", nullptr, L"\"" + exe + L"\",0");
    WriteRegString(HKEY_CURRENT_USER, L"Software\\Classes\\" + prog_id + L"\\shell\\open\\command", nullptr, expected_cmd);
    WriteRegString(HKEY_CURRENT_USER, L"Software\\Classes\\.torrent", nullptr, prog_id);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, nullptr, nullptr);
    return true;
#else
    return false;
#endif
}

WindowsIntegrations::LaunchUri WindowsIntegrations::ParseLaunchUri(const std::string& raw) {
    LaunchUri out;
    if (raw.rfind("radium://", 0) != 0) return out;
    out.valid = true;
    std::string rest = raw.substr(9);
    while (!rest.empty() && rest.back() == '/') rest.pop_back();
    if (rest == "wake") {
        out.wake_only = true;
        return out;
    }
    size_t q = rest.find('?');
    std::string query = (q == std::string::npos) ? "" : rest.substr(q + 1);
    size_t pos = 0;
    while (pos <= query.size()) {
        size_t amp = query.find('&', pos);
        std::string kv = (amp == std::string::npos) ? query.substr(pos) : query.substr(pos, amp - pos);
        size_t eq = kv.find('=');
        if (eq != std::string::npos && kv.substr(0, eq) == "url") {
            out.url = UrlDecodeStr(kv.substr(eq + 1));
            break;
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return out;
}

namespace {
bool StartsWithAsciiCI(std::string_view str, std::string_view prefix) {
    if (str.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        char a = str[i];
        char b = prefix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

bool EndsWithAsciiCI(std::string_view str, std::string_view suffix) {
    if (str.size() < suffix.size()) return false;
    const size_t offset = str.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        char a = str[offset + i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}
} // namespace

bool WindowsIntegrations::IsTorrentFilePath(std::string_view path) {
    if (path.size() <= 8) return false;
    return EndsWithAsciiCI(path, ".torrent");
}

bool WindowsIntegrations::IsMagnetUri(std::string_view uri) {
    return StartsWithAsciiCI(uri, "magnet:?");
}

std::vector<std::string> WindowsIntegrations::ExtractGuiLaunchTargets(int argc, const char* const* argv) {
    std::vector<std::string> targets;
    if (!argv || argc <= 1) return targets;
    for (int i = 1; i < argc; ++i) {
        if (!argv[i]) continue;
        std::string_view arg(argv[i]);
        if (arg.empty()) continue;
        if (arg == "--db" || arg == "--out" || arg == "--connections" || arg == "--download" ||
            arg == "--stream" || arg == "--probe-stream" || arg == "--timeout" || arg == "--select" ||
            arg == "--ipc-socket" || arg == "--worker-binary" || arg == "--ffmpeg-binary") {
            ++i; // skip flag value
            continue;
        }
        if (arg[0] == '-') continue;
        if (StartsWithAsciiCI(arg, "radium://")) {
            auto parsed = ParseLaunchUri(std::string(arg));
            if (parsed.valid && !parsed.wake_only && !parsed.url.empty()) {
                targets.push_back(std::move(parsed.url));
            }
        } else if (IsTorrentFilePath(arg) || IsMagnetUri(arg)) {
            targets.emplace_back(arg);
        }
    }
    return targets;
}

void WindowsIntegrations::ExecutePostCompletionAction(
    PostCompletionAction action,
    const std::filesystem::path& target_path) {
#ifdef _WIN32
    if (action == PostCompletionAction::kOpenFile && !target_path.empty()) {
        ShellExecuteW(nullptr, L"open", target_path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (action == PostCompletionAction::kOpenFolder && !target_path.empty()) {
        std::wstring args = L"/select,\"" + target_path.wstring() + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    } else if (action == PostCompletionAction::kRestartSystem) {
        HANDLE hToken = nullptr;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
            TOKEN_PRIVILEGES tkp{};
            if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &tkp.Privileges[0].Luid)) {
                tkp.PrivilegeCount = 1;
                tkp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
                AdjustTokenPrivileges(hToken, FALSE, &tkp, 0, nullptr, nullptr);
            }
            CloseHandle(hToken);
        }
        ExitWindowsEx(EWX_REBOOT | EWX_FORCEIFHUNG, SHTDN_REASON_MAJOR_APPLICATION);
    }
#else
    (void)action;
    (void)target_path;
#endif
}

#ifdef _WIN32

std::optional<std::wstring> WindowsIntegrations::ReadRegistryStringWow64(
    HKEY root,
    const std::wstring& subkey,
    const std::wstring& value_name,
    int wow64_bits) {
    DWORD flags = RRF_RT_REG_SZ;
    if (wow64_bits == 32) {
        flags |= RRF_SUBKEY_WOW6432KEY;
    } else if (wow64_bits == 64) {
        flags |= RRF_SUBKEY_WOW6464KEY;
    }
    DWORD size_bytes = 0;
    LSTATUS st = RegGetValueW(
        root,
        subkey.c_str(),
        value_name.empty() ? nullptr : value_name.c_str(),
        flags,
        nullptr,
        nullptr,
        &size_bytes);
    if (st != ERROR_SUCCESS || size_bytes < sizeof(wchar_t)) {
        return std::nullopt;
    }
    std::wstring buf(size_bytes / sizeof(wchar_t), L'\0');
    st = RegGetValueW(
        root,
        subkey.c_str(),
        value_name.empty() ? nullptr : value_name.c_str(),
        flags,
        nullptr,
        buf.data(),
        &size_bytes);
    if (st != ERROR_SUCCESS) {
        return std::nullopt;
    }
    while (!buf.empty() && buf.back() == L'\0') {
        buf.pop_back();
    }
    return buf;
}

bool WindowsIntegrations::ShowToastNotification(
    const std::wstring& title,
    const std::wstring& body,
    const std::wstring& app_id) {
    if (title.empty() && body.empty()) return false;
    HMODULE combase = LoadLibraryExW(L"combase.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!combase) return false;

    using FnRoInitialize = HRESULT(WINAPI*)(RO_INIT_TYPE);
    using FnRoUninitialize = void(WINAPI*)();
    using FnRoGetActivationFactory = HRESULT(WINAPI*)(HSTRING, REFIID, void**);
    using FnWindowsCreateStringReference = HRESULT(WINAPI*)(PCWSTR, UINT32, HSTRING_HEADER*, HSTRING*);

    auto pRoInitialize = reinterpret_cast<FnRoInitialize>(GetProcAddress(combase, "RoInitialize"));
    auto pRoUninitialize = reinterpret_cast<FnRoUninitialize>(GetProcAddress(combase, "RoUninitialize"));
    auto pRoGetActivationFactory = reinterpret_cast<FnRoGetActivationFactory>(GetProcAddress(combase, "RoGetActivationFactory"));
    auto pWindowsCreateStringReference = reinterpret_cast<FnWindowsCreateStringReference>(GetProcAddress(combase, "WindowsCreateStringReference"));
    if (!pRoInitialize || !pRoUninitialize || !pRoGetActivationFactory || !pWindowsCreateStringReference) {
        FreeLibrary(combase);
        return false;
    }

    const HRESULT init_hr = pRoInitialize(RO_INIT_MULTITHREADED);
    const bool did_init = (init_hr == S_OK || init_hr == S_FALSE);
    if (FAILED(init_hr) && init_hr != RPC_E_CHANGED_MODE) {
        FreeLibrary(combase);
        return false;
    }

    bool shown = false;
    auto make_hstring_ref = [&](const std::wstring& s, HSTRING_HEADER* hdr, HSTRING* out) -> bool {
        return SUCCEEDED(pWindowsCreateStringReference(s.c_str(), static_cast<UINT32>(s.size()), hdr, out));
    };

    ABI::Windows::UI::Notifications::IToastNotificationManagerStatics* mgr = nullptr;
    HSTRING_HEADER mgr_hdr{};
    HSTRING mgr_str = nullptr;
    const std::wstring mgr_class = L"Windows.UI.Notifications.ToastNotificationManager";
    if (make_hstring_ref(mgr_class, &mgr_hdr, &mgr_str) &&
        SUCCEEDED(pRoGetActivationFactory(
            mgr_str,
            __uuidof(ABI::Windows::UI::Notifications::IToastNotificationManagerStatics),
            reinterpret_cast<void**>(&mgr))) &&
        mgr) {
        ABI::Windows::Data::Xml::Dom::IXmlDocument* xml_doc = nullptr;
        if (SUCCEEDED(mgr->GetTemplateContent(
                ABI::Windows::UI::Notifications::ToastTemplateType_ToastText02, &xml_doc)) &&
            xml_doc) {
            ABI::Windows::Data::Xml::Dom::IXmlNodeList* text_nodes = nullptr;
            HSTRING_HEADER tag_hdr{};
            HSTRING tag_str = nullptr;
            const std::wstring tag_name = L"text";
            if (make_hstring_ref(tag_name, &tag_hdr, &tag_str) &&
                SUCCEEDED(xml_doc->GetElementsByTagName(tag_str, &text_nodes)) &&
                text_nodes) {
                auto set_node_text = [&](UINT32 idx, const std::wstring& val) {
                    ABI::Windows::Data::Xml::Dom::IXmlNode* node = nullptr;
                    if (SUCCEEDED(text_nodes->Item(idx, &node)) && node) {
                        ABI::Windows::Data::Xml::Dom::IXmlText* text_node = nullptr;
                        HSTRING_HEADER val_hdr{};
                        HSTRING val_str = nullptr;
                        if (make_hstring_ref(val, &val_hdr, &val_str) &&
                            SUCCEEDED(xml_doc->CreateTextNode(val_str, &text_node)) &&
                            text_node) {
                            ABI::Windows::Data::Xml::Dom::IXmlNode* text_as_node = nullptr;
                            if (SUCCEEDED(text_node->QueryInterface(
                                    __uuidof(ABI::Windows::Data::Xml::Dom::IXmlNode),
                                    reinterpret_cast<void**>(&text_as_node))) &&
                                text_as_node) {
                                ABI::Windows::Data::Xml::Dom::IXmlNode* appended = nullptr;
                                if (SUCCEEDED(node->AppendChild(text_as_node, &appended)) && appended) {
                                    appended->Release();
                                }
                                text_as_node->Release();
                            }
                            text_node->Release();
                        }
                        node->Release();
                    }
                };
                set_node_text(0, title);
                set_node_text(1, body);
                text_nodes->Release();
            }

            ABI::Windows::UI::Notifications::IToastNotificationFactory* toast_factory = nullptr;
            HSTRING_HEADER tf_hdr{};
            HSTRING tf_str = nullptr;
            const std::wstring tf_class = L"Windows.UI.Notifications.ToastNotification";
            if (make_hstring_ref(tf_class, &tf_hdr, &tf_str) &&
                SUCCEEDED(pRoGetActivationFactory(
                    tf_str,
                    __uuidof(ABI::Windows::UI::Notifications::IToastNotificationFactory),
                    reinterpret_cast<void**>(&toast_factory))) &&
                toast_factory) {
                ABI::Windows::UI::Notifications::IToastNotification* toast = nullptr;
                if (SUCCEEDED(toast_factory->CreateToastNotification(xml_doc, &toast)) && toast) {
                    ABI::Windows::UI::Notifications::IToastNotifier* notifier = nullptr;
                    HSTRING_HEADER app_hdr{};
                    HSTRING app_str = nullptr;
                    if (make_hstring_ref(app_id, &app_hdr, &app_str) &&
                        SUCCEEDED(mgr->CreateToastNotifierWithId(app_str, &notifier)) &&
                        notifier) {
                        shown = SUCCEEDED(notifier->Show(toast));
                        notifier->Release();
                    }
                    toast->Release();
                }
                toast_factory->Release();
            }
            xml_doc->Release();
        }
        mgr->Release();
    }

    if (did_init) {
        pRoUninitialize();
    }
    FreeLibrary(combase);
    return shown;
}

bool WindowsIntegrations::RegisterWindowDropTarget(
    HWND hwnd,
    std::function<void(const std::string&)> on_drop,
    std::function<void(bool)> on_drag_state) {
    if (!hwnd) return false;
    auto* target = new RadiumDropTarget(std::move(on_drop), std::move(on_drag_state));
    HRESULT hr = RegisterDragDrop(hwnd, target);
    target->Release(); // RegisterDragDrop holds its own AddRef on success
    return SUCCEEDED(hr);
}

bool WindowsIntegrations::IsProcessElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) || !token) {
        return false;
    }
    TOKEN_ELEVATION elev{};
    DWORD ret_len = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elev, sizeof(elev), &ret_len);
    CloseHandle(token);
    return ok && elev.TokenIsElevated != 0;
}

void WindowsIntegrations::RevokeWindowDropTarget(HWND hwnd) {
    if (hwnd) {
        RevokeDragDrop(hwnd);
    }
}
#endif

} // namespace radium::platform
