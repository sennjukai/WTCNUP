#include "community.h"

#include <windows.h>
#include <wincred.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <ctime>
#include <iomanip>
#include <random>
#include <set>
#include <sstream>
#include <thread>

namespace wtu {

namespace {

const wchar_t* kTokenTarget = L"WTCNUP/GitHubOAuth";
const wchar_t* kUserAgent = L"WTCNUP-Community/0.1";

std::wstring RepoPath(const std::wstring& rest) { return L"/repos/" + rest; }

const std::vector<std::wstring>& DefaultAllowedExtensions() {
    static const std::vector<std::wstring> extensions = {L".csv", L".blk"};
    return extensions;
}

std::wstring JsonWStringLocal(const Json& value, const char* key, const std::wstring& def = L"") {
    const Json* item = value.find(key);
    return item ? item->as_wstring(def) : def;
}

int JsonIntLocal(const Json& value, const char* key, int def = 0) {
    const Json* item = value.find(key);
    return item ? item->as_int32(def) : def;
}

int64_t JsonInt64Local(const Json& value, const char* key, int64_t def = 0) {
    const Json* item = value.find(key);
    return item ? item->as_int(def) : def;
}

std::wstring TrimSlash(std::wstring text) {
    while (!text.empty() && (text.back() == L'/' || text.back() == L'\\')) text.pop_back();
    return text;
}

std::wstring ExtensionOf(const std::wstring& path) {
    size_t slash = path.find_last_of(L"/\\");
    size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return L"";
    return ToLower(path.substr(dot));
}

std::wstring BaseNameOf(const std::wstring& path) {
    size_t slash = path.find_last_of(L"/\\");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::string Base64Encode(const std::vector<uint8_t>& data) {
    static const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    size_t i = 0;
    while (i + 3 <= data.size()) {
        uint32_t value = ((uint32_t)data[i] << 16) | ((uint32_t)data[i + 1] << 8) | data[i + 2];
        out.push_back(table[(value >> 18) & 63]);
        out.push_back(table[(value >> 12) & 63]);
        out.push_back(table[(value >> 6) & 63]);
        out.push_back(table[value & 63]);
        i += 3;
    }
    if (i + 1 == data.size()) {
        uint32_t value = (uint32_t)data[i] << 16;
        out.push_back(table[(value >> 18) & 63]);
        out.push_back(table[(value >> 12) & 63]);
        out += "==";
    } else if (i + 2 == data.size()) {
        uint32_t value = ((uint32_t)data[i] << 16) | ((uint32_t)data[i + 1] << 8);
        out.push_back(table[(value >> 18) & 63]);
        out.push_back(table[(value >> 12) & 63]);
        out.push_back(table[(value >> 6) & 63]);
        out.push_back('=');
    }
    return out;
}

bool Base64Decode(const std::string& text, std::vector<uint8_t>& out) {
    std::string input;
    for (unsigned char ch : text) {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') continue;
        input.push_back(static_cast<char>(ch));
    }
    if (input.size() % 4 != 0) return false;
    auto value = [](char ch) -> int {
        if (ch >= 'A' && ch <= 'Z') return ch - 'A';
        if (ch >= 'a' && ch <= 'z') return ch - 'a' + 26;
        if (ch >= '0' && ch <= '9') return ch - '0' + 52;
        if (ch == '+') return 62;
        if (ch == '/') return 63;
        return -1;
    };
    out.clear();
    for (size_t i = 0; i < input.size(); i += 4) {
        int a = value(input[i]), b = value(input[i + 1]);
        bool pad2 = input[i + 2] == '=', pad3 = input[i + 3] == '=';
        int c = pad2 ? 0 : value(input[i + 2]);
        int d = pad3 ? 0 : value(input[i + 3]);
        if (a < 0 || b < 0 || c < 0 || d < 0 || (pad2 && !pad3) ||
            ((pad2 || pad3) && i + 4 != input.size()) ||
            (pad2 && (b & 15)) || (pad3 && !pad2 && (c & 3))) return false;
        uint32_t bits = (static_cast<uint32_t>(a) << 18) | (static_cast<uint32_t>(b) << 12) |
                        (static_cast<uint32_t>(c) << 6) | static_cast<uint32_t>(d);
        out.push_back(static_cast<uint8_t>(bits >> 16));
        if (!pad2) out.push_back(static_cast<uint8_t>(bits >> 8));
        if (!pad3) out.push_back(static_cast<uint8_t>(bits));
    }
    return true;
}

std::string UrlEncode(const std::string& text) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char ch : text) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
            ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            out.push_back((char)ch);
        } else {
            out.push_back('%');
            out.push_back(hex[ch >> 4]);
            out.push_back(hex[ch & 15]);
        }
    }
    return out;
}

std::string FormEncode(const std::vector<std::pair<std::string, std::string>>& fields) {
    std::string out;
    for (const auto& [key, value] : fields) {
        if (!out.empty()) out.push_back('&');
        out += UrlEncode(key);
        out.push_back('=');
        out += UrlEncode(value);
    }
    return out;
}

std::wstring NowIsoUtc() {
    std::time_t now = std::time(nullptr);
    std::tm tm{};
    gmtime_s(&tm, &now);
    char buffer[64]{};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return Utf8ToWide(buffer);
}

std::wstring NowCompactUtc() {
    std::time_t now = std::time(nullptr);
    std::tm tm{};
    gmtime_s(&tm, &now);
    char buffer[32]{};
    std::strftime(buffer, sizeof(buffer), "%Y%m%d-%H%M%S", &tm);
    return Utf8ToWide(buffer);
}

std::wstring RandomHex(size_t bytes) {
    std::random_device device;
    std::mt19937_64 rng(((uint64_t)device() << 32) ^ device() ^ (uint64_t)GetTickCount64());
    static const wchar_t* hex = L"0123456789abcdef";
    std::wstring out;
    out.reserve(bytes * 2);
    for (size_t i = 0; i < bytes; ++i) {
        uint32_t value = (uint32_t)(rng() & 0xFF);
        out.push_back(hex[(value >> 4) & 15]);
        out.push_back(hex[value & 15]);
    }
    return out;
}

ProxyMode ProxyModeFor(const std::wstring& proxy) {
    std::wstring text = Trim(proxy);
    if (text.empty()) return ProxyMode::System;
    if (IEquals(text, L"none") || IEquals(text, L"direct")) return ProxyMode::Direct;
    return ProxyMode::Explicit;
}

std::vector<std::pair<std::wstring, std::wstring>> GitHubHeaders(const std::wstring& token) {
    std::vector<std::pair<std::wstring, std::wstring>> headers = {
        {L"Accept", L"application/vnd.github+json"},
        {L"X-GitHub-Api-Version", L"2022-11-28"},
        {L"User-Agent", kUserAgent},
    };
    if (!token.empty()) headers.push_back({L"Authorization", L"Bearer " + token});
    return headers;
}

std::string ReadPrefix(const std::wstring& path, size_t max_bytes = 512) {
    HANDLE handle = CreateFileW(LongPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return {};
    std::vector<char> buffer(max_bytes);
    DWORD read = 0;
    ReadFile(handle, buffer.data(), (DWORD)buffer.size(), &read, nullptr);
    CloseHandle(handle);
    return std::string(buffer.data(), read);
}

bool StartsWithBytes(const std::string& data, const std::vector<uint8_t>& prefix) {
    if (data.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        if ((uint8_t)data[i] != prefix[i]) return false;
    }
    return true;
}

std::wstring ApiErrorAdvice(int status) {
    if (status == 401) return L"GitHub 登录已失效，请重新登录。";
    if (status == 403) return L"GitHub 拒绝了请求：可能是权限不足、授权范围不含 public_repo，或触发限流。";
    if (status == 404) return L"目标仓库或分支不存在，或者当前 Token 无权访问。";
    if (status == 422) return L"GitHub 拒绝了提交内容，请检查分支、仓库名和文件路径。";
    if (status == 429) return L"GitHub 请求过于频繁，请等待后重试。";
    return L"请检查网络、OAuth 授权范围和仓库配置后重试。";
}

std::wstring ApiBodyMessage(const Json& json) {
    if (!json.is_object()) return L"";
    std::wstring message = JsonWStringLocal(json, "message");
    const Json* errors = json.find("errors");
    if (errors && errors->is_array() && !errors->items().empty()) {
        if (!message.empty()) message += L"；";
        message += L"详情：" + JsonWStringLocal(errors->items().front(), "message");
    }
    return message;
}

}  // namespace

// ===========================================================================
// 配置
// ===========================================================================
std::wstring CommunityConfigPath() { return JoinPath(AppDataDir(), L"community.json"); }

bool CommunityConfig::IsConfigured() const {
    return !Trim(oauth_client_id).empty() && RepoOwner().size() && RepoName().size();
}

std::wstring CommunityConfig::RepoOwner() const {
    std::wstring repo = Trim(submissions_repo);
    size_t slash = repo.find(L'/');
    if (slash == std::wstring::npos) return L"";
    return Trim(repo.substr(0, slash));
}

std::wstring CommunityConfig::RepoName() const {
    std::wstring repo = Trim(submissions_repo);
    size_t slash = repo.find(L'/');
    if (slash == std::wstring::npos) return L"";
    return Trim(repo.substr(slash + 1));
}

std::wstring CommunityConfig::ForkFullName(const std::wstring& login) const {
    return login + L"/" + RepoName();
}

void CommunityConfig::EnsureDefaults() {
    oauth_client_id = Trim(oauth_client_id);
    submissions_repo = Trim(submissions_repo);
    base_branch = Trim(base_branch);
    if (base_branch.empty()) base_branch = L"main";
    api_base = TrimSlash(Trim(api_base));
    if (api_base.empty()) api_base = L"https://api.github.com";
    oauth_base = TrimSlash(Trim(oauth_base));
    if (oauth_base.empty()) oauth_base = L"https://github.com";
    request_timeout = std::clamp(request_timeout, 5, 300);
    connect_timeout = std::clamp(connect_timeout, 3, 120);
    retry_count = std::clamp(retry_count, 0, 10);
    request_delay_ms = std::clamp(request_delay_ms, 0, 10000);
    max_files = std::clamp(max_files, 1, 3000);
    max_total_bytes = std::clamp<uint64_t>(max_total_bytes, 1024, 500ull * 1024 * 1024);
    max_file_bytes = std::clamp<uint64_t>(max_file_bytes, 1024, 100ull * 1024 * 1024);
    // Owner decision: exact lowercase .csv only; ignore any legacy config list.
    allowed_extensions = DefaultAllowedExtensions();
}

std::vector<std::wstring> CommunityConfig::Validate() {
    std::vector<std::wstring> notes;
    EnsureDefaults();
    if (!submissions_repo.empty() && (RepoOwner().empty() || RepoName().empty() ||
                                      RepoName().find(L'/') != std::wstring::npos)) {
        notes.push_back(L"submissions_repo 必须是 owner/repo 格式");
    }
    auto loopback = [](const std::wstring& url) {
        const std::wstring lower = ToLower(url);
        for (const std::wstring& origin : {std::wstring(L"http://127.0.0.1"), std::wstring(L"http://localhost")}) {
            if (lower == origin) return true;
            if (lower.size() > origin.size() + 1 && lower.compare(0, origin.size(), origin) == 0 &&
                lower[origin.size()] == L':') {
                std::wstring port = lower.substr(origin.size() + 1);
                if (port.size() <= 5 && port.find_first_not_of(L"0123456789") == std::wstring::npos) {
                    unsigned long value = std::stoul(port);
                    if (value > 0 && value <= 65535) return true;
                }
            }
        }
        return false;
    };
    // 匹配完整 origin，而不是前缀：例如 api.github.com.evil 不是 GitHub。
    if (!IEquals(api_base, L"https://api.github.com") && !loopback(api_base)) {
        api_base = L"https://api.github.com";
        notes.push_back(L"api_base 只允许 GitHub API 或本机测试端点，已重置");
    }
    if (!IEquals(oauth_base, L"https://github.com") && !loopback(oauth_base)) {
        oauth_base = L"https://github.com";
        notes.push_back(L"oauth_base 只允许 GitHub 或本机测试端点，已重置");
    }
    return notes;
}

CommunityConfig LoadCommunityConfig(bool create_if_missing) {
    CommunityConfig config;
    std::wstring path = CommunityConfigPath();
    std::string text;
    if (!ReadFileUtf8(path, text)) {
        config.EnsureDefaults();
        if (create_if_missing) SaveCommunityConfig(config);
        return config;
    }
    std::string error;
    Json json = Json::parse(text, &error);
    if (!error.empty() || !json.is_object()) {
        throw MakeError(L"社区投稿配置文件损坏。", "COMMUNITY_CONFIG",
                        L"请修复或删除 " + path + L" 后重新生成。", error);
    }
    config.oauth_client_id = JsonWStringLocal(json, "oauth_client_id");
    config.submissions_repo = JsonWStringLocal(json, "submissions_repo");
    config.base_branch = JsonWStringLocal(json, "base_branch", L"main");
    config.api_base = JsonWStringLocal(json, "api_base", L"https://api.github.com");
    config.oauth_base = JsonWStringLocal(json, "oauth_base", L"https://github.com");
    config.proxy = JsonWStringLocal(json, "proxy");
    config.request_timeout = JsonIntLocal(json, "request_timeout", 30);
    config.connect_timeout = JsonIntLocal(json, "connect_timeout", 10);
    config.retry_count = JsonIntLocal(json, "retry_count", 3);
    config.request_delay_ms = JsonIntLocal(json, "request_delay_ms", 1000);
    config.author_name = JsonWStringLocal(json, "author_name");
    config.work_name = JsonWStringLocal(json, "work_name");
    config.game_version = JsonWStringLocal(json, "game_version");
    config.translation_version = JsonWStringLocal(json, "translation_version");
    config.notes = JsonWStringLocal(json, "notes");
    config.last_folder = JsonWStringLocal(json, "last_folder");
    config.max_files = JsonIntLocal(json, "max_files", 300);
    config.max_total_bytes = (uint64_t)JsonInt64Local(json, "max_total_bytes", 50ll * 1024 * 1024);
    config.max_file_bytes = (uint64_t)JsonInt64Local(json, "max_file_bytes", 10ll * 1024 * 1024);
    const Json* extensions = json.find("allowed_extensions");
    if (extensions && extensions->is_array()) {
        for (const Json& item : extensions->items()) {
            if (item.is_string()) config.allowed_extensions.push_back(item.as_wstring());
        }
    }
    config.EnsureDefaults();
    return config;
}

void SaveCommunityConfig(const CommunityConfig& value) {
    CommunityConfig config = value;
    config.EnsureDefaults();
    Json json = Json::MakeObject();
    json.set("oauth_client_id", Json(WideToUtf8(config.oauth_client_id)));
    json.set("submissions_repo", Json(WideToUtf8(config.submissions_repo)));
    json.set("base_branch", Json(WideToUtf8(config.base_branch)));
    json.set("api_base", Json(WideToUtf8(config.api_base)));
    json.set("oauth_base", Json(WideToUtf8(config.oauth_base)));
    json.set("proxy", Json(WideToUtf8(config.proxy)));
    json.set("request_timeout", Json(config.request_timeout));
    json.set("connect_timeout", Json(config.connect_timeout));
    json.set("retry_count", Json(config.retry_count));
    json.set("request_delay_ms", Json(config.request_delay_ms));
    json.set("author_name", Json(WideToUtf8(config.author_name)));
    json.set("work_name", Json(WideToUtf8(config.work_name)));
    json.set("game_version", Json(WideToUtf8(config.game_version)));
    json.set("translation_version", Json(WideToUtf8(config.translation_version)));
    json.set("notes", Json(WideToUtf8(config.notes)));
    json.set("last_folder", Json(WideToUtf8(config.last_folder)));
    json.set("max_files", Json(config.max_files));
    json.set("max_total_bytes", Json((int64_t)config.max_total_bytes));
    json.set("max_file_bytes", Json((int64_t)config.max_file_bytes));
    Json extensions = Json::MakeArray();
    for (const std::wstring& extension : config.allowed_extensions) {
        extensions.push(Json(WideToUtf8(extension)));
    }
    json.set("allowed_extensions", std::move(extensions));
    EnsureDir(AppDataDir());
    WriteFileUtf8Atomic(CommunityConfigPath(), json.dump(true));
}

// ===========================================================================
// Token
// ===========================================================================
bool HasStoredCommunityToken() { return !LoadCommunityToken().empty(); }

std::wstring LoadCommunityToken() {
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(kTokenTarget, CRED_TYPE_GENERIC, 0, &credential)) return L"";
    std::wstring token;
    if (credential->CredentialBlob && credential->CredentialBlobSize > 0) {
        std::string bytes((const char*)credential->CredentialBlob, credential->CredentialBlobSize);
        token = Utf8ToWide(bytes);
    }
    if (credential->CredentialBlob) SecureZeroMemory(credential->CredentialBlob, credential->CredentialBlobSize);
    CredFree(credential);
    return token;
}

void StoreCommunityToken(const std::wstring& token) {
    if (Trim(token).empty()) {
        DeleteCommunityToken();
        return;
    }
    std::string bytes = WideToUtf8(Trim(token));
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<LPWSTR>(kTokenTarget);
    credential.Comment = const_cast<LPWSTR>(L"WTCNUP GitHub OAuth token");
    credential.CredentialBlobSize = (DWORD)bytes.size();
    credential.CredentialBlob = (LPBYTE)bytes.data();
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    if (!CredWriteW(&credential, 0)) {
        throw MakeError(L"无法保存 GitHub 登录凭据。", "COMMUNITY_TOKEN",
                        L"请检查 Windows 凭据管理器是否可用。");
    }
    SecureZeroMemory(bytes.data(), bytes.size());
}

void DeleteCommunityToken() { CredDeleteW(kTokenTarget, CRED_TYPE_GENERIC, 0); }

// ===========================================================================
// OAuth
// ===========================================================================
GitHubUser FetchCurrentUser(const CommunityConfig& config, const std::wstring& token) {
    if (Trim(token).empty()) {
        throw MakeError(L"尚未登录 GitHub。", "COMMUNITY_AUTH", L"请先完成 GitHub Device Flow 登录。");
    }
    CommunityConfig cfg = config;
    cfg.Validate();
    HttpClient http(ProxyModeFor(cfg.proxy), cfg.proxy, cfg.request_timeout, cfg.connect_timeout, false);
    HttpResponse response = http.Get(TrimSlash(cfg.api_base) + L"/user", GitHubHeaders(token),
                                     cfg.request_timeout);
    std::string error;
    Json json = Json::parse(std::string(response.body.begin(), response.body.end()), &error);
    if (response.status != 200 || !error.empty() || !json.is_object()) {
        throw MakeError(L"无法获取 GitHub 用户信息。", "COMMUNITY_AUTH",
                        ApiErrorAdvice(response.status), "http=" + std::to_string(response.status));
    }
    GitHubUser user;
    user.id = JsonInt64Local(json, "id");
    user.login = JsonWStringLocal(json, "login");
    user.name = JsonWStringLocal(json, "name");
    user.html_url = JsonWStringLocal(json, "html_url");
    if (user.login.empty()) {
        throw MakeError(L"GitHub 返回的用户信息不完整。", "COMMUNITY_AUTH", L"请重新登录后重试。");
    }
    return user;
}

DeviceFlow StartDeviceFlow(const CommunityConfig& config) {
    CommunityConfig cfg = config;
    cfg.Validate();
    if (Trim(cfg.oauth_client_id).empty()) {
        throw MakeError(L"还没有配置 GitHub OAuth Client ID。", "COMMUNITY_SETUP",
                        L"请编辑 " + CommunityConfigPath() +
                            L"，填写 oauth_client_id（OAuth App 的 Client ID，不是 Client Secret）。");
    }
    HttpClient http(ProxyModeFor(cfg.proxy), cfg.proxy, cfg.request_timeout, cfg.connect_timeout, false);
    std::string body = FormEncode({
        {"client_id", WideToUtf8(cfg.oauth_client_id)},
        {"scope", "workflow public_repo"},
    });
    HttpResponse response = http.Post(TrimSlash(cfg.oauth_base) + L"/login/device/code",
                                      {{L"Accept", L"application/json"}, {L"User-Agent", kUserAgent}},
                                      body, L"application/x-www-form-urlencoded", cfg.request_timeout);
    std::string error;
    Json json = Json::parse(std::string(response.body.begin(), response.body.end()), &error);
    if (response.status != 200 || !error.empty() || !json.is_object()) {
        std::wstring message = ApiBodyMessage(json);
        throw MakeError(L"无法启动 GitHub Device Flow。", "COMMUNITY_OAUTH",
                        L"请确认 OAuth App 已启用 Device Flow，并检查 Client ID。",
                        "http=" + std::to_string(response.status) + " " + WideToUtf8(message));
    }
    DeviceFlow flow;
    flow.device_code = JsonWStringLocal(json, "device_code").empty()
                           ? ""
                           : WideToUtf8(JsonWStringLocal(json, "device_code"));
    flow.user_code = WideToUtf8(JsonWStringLocal(json, "user_code"));
    flow.verification_uri = JsonWStringLocal(json, "verification_uri", L"https://github.com/login/device");
    flow.expires_in = JsonIntLocal(json, "expires_in", 900);
    flow.interval = std::max(1, JsonIntLocal(json, "interval", 5));
    if (flow.device_code.empty() || flow.user_code.empty()) {
        throw MakeError(L"GitHub 返回的 Device Flow 数据不完整。", "COMMUNITY_OAUTH",
                        L"请确认 OAuth App 配置正确后重试。");
    }
    return flow;
}

bool OpenBrowserUrl(const std::wstring& url) {
    auto launch = [&](const std::wstring& executable, const std::wstring& flag) {
        if (executable.empty() || GetFileAttributesW(executable.c_str()) == INVALID_FILE_ATTRIBUTES) {
            return false;
        }
        std::wstring command = L"\"" + executable + L"\" " + flag + L" \"" + url + L"\"";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        std::vector<wchar_t> writable(command.begin(), command.end());
        writable.push_back(L'\0');
        if (!CreateProcessW(executable.c_str(), writable.data(), nullptr, nullptr, FALSE, 0,
                            nullptr, nullptr, &startup, &process)) {
            return false;
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return true;
    };

    // Force a visible new window instead of a tab hidden behind an existing browser window.
    std::wstring default_browser;
    wchar_t prog_id[128]{};
    DWORD prog_size = sizeof(prog_id);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\https\\UserChoice",
                     L"ProgId", RRF_RT_REG_SZ, nullptr, prog_id, &prog_size) == ERROR_SUCCESS) {
        default_browser = ToLower(prog_id);
    }
    const std::wstring pf = GetEnv(L"ProgramFiles");
    const std::wstring pf86 = GetEnv(L"ProgramFiles(x86)");
    const std::wstring local = GetEnv(L"LOCALAPPDATA");
    std::vector<std::pair<std::wstring, std::wstring>> browsers;
    auto add_browser = [&](const std::wstring& path, bool is_firefox) {
        browsers.emplace_back(path, is_firefox ? L"-new-window" : L"--new-window");
    };
    auto add_chromium = [&](bool first) {
        std::vector<std::wstring> paths = {
            pf + L"\\Google\\Chrome\\Application\\chrome.exe",
            pf86 + L"\\Google\\Chrome\\Application\\chrome.exe",
            local + L"\\Google\\Chrome\\Application\\chrome.exe",
            pf + L"\\Microsoft\\Edge\\Application\\msedge.exe",
            pf86 + L"\\Microsoft\\Edge\\Application\\msedge.exe",
            pf + L"\\BraveSoftware\\Brave-Browser\\Application\\brave.exe",
            pf86 + L"\\BraveSoftware\\Brave-Browser\\Application\\brave.exe",
        };
        (void)first;
        for (const auto& path : paths) add_browser(path, false);
        add_browser(pf + L"\\Mozilla Firefox\\firefox.exe", true);
        add_browser(pf86 + L"\\Mozilla Firefox\\firefox.exe", true);
    };
    if (default_browser.find(L"firefox") != std::wstring::npos) {
        add_browser(pf + L"\\Mozilla Firefox\\firefox.exe", true);
        add_browser(pf86 + L"\\Mozilla Firefox\\firefox.exe", true);
        add_chromium(false);
    } else {
        add_chromium(true);
    }
    for (const auto& browser : browsers) {
        if (launch(browser.first, browser.second)) return true;
    }

    // Explorer is the shell broker and can open the URL in the interactive
    // user session even when this process is elevated or has no URL association.
    auto launch_raw = [&](const std::wstring& executable, const std::wstring& arguments) {
        if (executable.empty() || GetFileAttributesW(executable.c_str()) == INVALID_FILE_ATTRIBUTES) {
            return false;
        }
        std::wstring command = L"\"" + executable + L"\" " + arguments;
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        std::vector<wchar_t> writable(command.begin(), command.end());
        writable.push_back(L'\0');
        if (!CreateProcessW(executable.c_str(), writable.data(), nullptr, nullptr, FALSE, 0,
                            nullptr, nullptr, &startup, &process)) {
            return false;
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return true;
    };
    const std::wstring windir = GetEnv(L"WINDIR");
    if (launch_raw(windir + L"\\explorer.exe", L"\"" + url + L"\"")) return true;
    if (launch_raw(windir + L"\\System32\\cmd.exe",
                   L"/c start \"\" \"" + url + L"\"")) return true;

    HINSTANCE result = ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if ((INT_PTR)result > 32) return true;

    // Last-resort protocol handler for systems with no URL association.
    std::wstring command = L"rundll32.exe url.dll,FileProtocolHandler \"" + url + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    std::vector<wchar_t> writable(command.begin(), command.end());
    writable.push_back(L'\0');
    if (!CreateProcessW(nullptr, writable.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &startup, &process)) {
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

DeviceLoginResult WaitForDeviceLogin(const CommunityConfig& config, const DeviceFlow& flow,
                                     const std::function<void(const std::wstring&)>& status,
                                     const std::function<bool()>& cancelled) {
    CommunityConfig cfg = config;
    cfg.Validate();
    HttpClient http(ProxyModeFor(cfg.proxy), cfg.proxy, cfg.request_timeout, cfg.connect_timeout, false);
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(std::max(1, flow.expires_in));
    int interval = std::max(1, flow.interval);
    for (;;) {
        if (cancelled && cancelled()) throw MakeError(L"登录已取消。", "USER_CANCELLED");
        if (std::chrono::steady_clock::now() >= deadline) {
            throw MakeError(L"GitHub 设备码已过期。", "COMMUNITY_OAUTH", L"请重新点击登录，获取新的用户码。");
        }
        std::string body = FormEncode({
            {"client_id", WideToUtf8(cfg.oauth_client_id)},
            {"device_code", flow.device_code},
            {"grant_type", "urn:ietf:params:oauth:grant-type:device_code"},
        });
        HttpResponse response = http.Post(TrimSlash(cfg.oauth_base) + L"/login/oauth/access_token",
                                          {{L"Accept", L"application/json"}, {L"User-Agent", kUserAgent}},
                                          body, L"application/x-www-form-urlencoded", cfg.request_timeout);
        std::string error;
        Json json = Json::parse(std::string(response.body.begin(), response.body.end()), &error);
        if (response.status != 200) {
            throw MakeError(L"GitHub 授权请求失败。", "COMMUNITY_OAUTH",
                            L"HTTP " + std::to_wstring(response.status) + L" " + ApiBodyMessage(json),
                            "http=" + std::to_string(response.status));
        }
        if (response.status == 200 && error.empty() && json.is_object()) {
            std::wstring token = JsonWStringLocal(json, "access_token");
            if (!token.empty()) {
                DeviceLoginResult result;
                result.token = token;
                result.user = FetchCurrentUser(cfg, token);
                return result;
            }
            std::wstring oauth_error = JsonWStringLocal(json, "error");
            if (IEquals(oauth_error, L"authorization_pending")) {
                // 正常等待
            } else if (IEquals(oauth_error, L"slow_down")) {
                interval += 5;
            } else if (IEquals(oauth_error, L"expired_token")) {
                throw MakeError(L"GitHub 设备码已过期。", "COMMUNITY_OAUTH",
                                L"请重新点击登录，获取新的用户码。");
            } else if (IEquals(oauth_error, L"access_denied")) {
                throw MakeError(L"用户取消了 GitHub 授权。", "COMMUNITY_CANCELLED");
            } else if (!oauth_error.empty()) {
                throw MakeError(L"GitHub 授权失败。", "COMMUNITY_OAUTH",
                                L"错误：" + oauth_error + L" " + JsonWStringLocal(json, "error_description"));
            }
        }
        if (status) {
            status(L"等待浏览器授权…（用户码 " + Utf8ToWide(flow.user_code) + L"）");
        }
        int remaining_ms = interval * 1000;
        while (remaining_ms > 0) {
            if (cancelled && cancelled()) throw MakeError(L"登录已取消。", "USER_CANCELLED");
            int step = std::min(remaining_ms, 250);
            std::this_thread::sleep_for(std::chrono::milliseconds(step));
            remaining_ms -= step;
        }
    }
}

// ===========================================================================
// 路径与文件扫描
// ===========================================================================
std::wstring NormalizeSubmissionRelativePath(const std::wstring& path) {
    std::wstring text = Trim(path);
    std::replace(text.begin(), text.end(), L'\\', L'/');
    while (text.rfind(L"./", 0) == 0) text = text.substr(2);
    return text;
}

bool IsSafeSubmissionPath(const std::wstring& relative_path, std::wstring& reason) {
    std::wstring path = NormalizeSubmissionRelativePath(relative_path);
    if (path.empty()) {
        reason = L"路径为空";
        return false;
    }
    if (path.size() > 240) {
        reason = L"路径超过 240 字符";
        return false;
    }
    if (path.front() == L'/' || path.front() == L'\\') {
        reason = L"不允许绝对路径";
        return false;
    }
    if (path.find(L':') != std::wstring::npos) {
        reason = L"不允许盘符或冒号";
        return false;
    }
    if (path.find(L"//") != std::wstring::npos) {
        reason = L"不允许空路径段";
        return false;
    }
    size_t segment_count = 1;
    for (wchar_t ch : path) if (ch == L'/') ++segment_count;
    if (segment_count > 10) {
        reason = L"路径深度超过 10 段";
        return false;
    }
    static const std::wstring invalid = L"<>:\"|?*";
    static const std::set<std::wstring> reserved = {
        L"con", L"prn", L"aux", L"nul", L"conin$", L"conout$",
        L"com1", L"com2", L"com3", L"com4", L"com5", L"com6",
        L"com7", L"com8", L"com9", L"lpt1", L"lpt2", L"lpt3", L"lpt4", L"lpt5", L"lpt6",
        L"lpt7", L"lpt8", L"lpt9",
    };
    size_t start = 0;
    while (start <= path.size()) {
        size_t slash = path.find(L'/', start);
        std::wstring part = path.substr(start, slash == std::wstring::npos ? std::wstring::npos : slash - start);
        if (part.empty() || part == L"." || part == L"..") {
            reason = L"路径包含空段、. 或 ..";
            return false;
        }
        if (part.size() > 120) {
            reason = L"单个路径段超过 120 字符";
            return false;
        }
        if (part.back() == L' ' || part.back() == L'.') {
            reason = L"路径段不能以空格或点结尾";
            return false;
        }
        for (wchar_t ch : part) {
            if (ch < 0x20 || invalid.find(ch) != std::wstring::npos) {
                reason = L"路径包含 Windows 非法字符";
                return false;
            }
        }
        std::wstring base = part.substr(0, part.find(L'.'));
        if (reserved.count(ToLower(base))) {
            reason = L"路径使用了 Windows 保留设备名";
            return false;
        }
        if (slash == std::wstring::npos) break;
        start = slash + 1;
    }
    std::wstring name = BaseNameOf(path);
    size_t dot = name.find_last_of(L'.');
    const std::wstring ext = dot == std::wstring::npos ? L"" : name.substr(dot);
    if (dot == std::wstring::npos || dot == 0 || name.find(L'.') != dot ||
        (ext != L".csv" && ext != L".blk")) {
        reason = L"只允许精确小写 .csv/.blk，且禁止双扩展名";
        return false;
    }
    return true;
}

bool HasArchiveOrExecutableSignature(const std::wstring& path, std::wstring& kind) {
    std::string prefix = ReadPrefix(path);
    if (prefix.empty()) return false;
    const std::vector<std::vector<uint8_t>> archives = {
        {0x50, 0x4B, 0x03, 0x04}, {0x50, 0x4B, 0x05, 0x06}, {0x50, 0x4B, 0x07, 0x08},
        {0x52, 0x61, 0x72, 0x21, 0x1A, 0x07}, {0x37, 0x7A, 0xBC, 0xAF, 0x27, 0x1C},
        {0x1F, 0x8B},
    };
    for (const auto& signature : archives) {
        if (StartsWithBytes(prefix, signature)) {
            kind = L"压缩包";
            return true;
        }
    }
    if (prefix.size() >= 2 && (uint8_t)prefix[0] == 0x4D && (uint8_t)prefix[1] == 0x5A) {
        kind = L"可执行文件（PE/MZ）";
        return true;
    }
    return false;
}

static bool ValidateBlkContent(const std::wstring& path, uint64_t max_bytes,
                               std::wstring& reason) {
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        reason = L"无法读取 BLK 内容";
        return false;
    }
    if (bytes.empty() || bytes.size() > max_bytes) {
        reason = L"BLK 为空或超过大小限制";
        return false;
    }
    size_t begin = 0;
    if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) begin = 3;
    if (begin == bytes.size()) {
        reason = L"BLK 为空";
        return false;
    }
    const int byte_count = (int)(bytes.size() - begin);
    int wide_count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                         (LPCCH)(bytes.data() + begin), byte_count, nullptr, 0);
    if (wide_count <= 0) {
        reason = L"BLK 必须是有效 UTF-8";
        return false;
    }
    std::wstring text((size_t)wide_count, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (LPCCH)(bytes.data() + begin),
                        byte_count, text.data(), wide_count);
    bool non_space = false;
    for (wchar_t ch : text) {
        if (ch == 0 || (ch < 0x20 && ch != L'\t' && ch != L'\r' && ch != L'\n') || ch == 0x7F) {
            reason = L"BLK 包含控制字符";
            return false;
        }
        if (!iswspace(ch)) non_space = true;
    }
    if (!non_space) {
        reason = L"BLK 为空";
        return false;
    }
    return true;
}

static bool ValidateCsvContent(const std::wstring& path, uint64_t max_bytes,
                               std::wstring& reason) {
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        reason = L"无法读取 CSV 内容";
        return false;
    }
    if (bytes.empty() || bytes.size() > max_bytes) {
        reason = L"CSV 为空或超过大小限制";
        return false;
    }
    size_t begin = 0;
    if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) begin = 3;
    if (begin == bytes.size()) {
        reason = L"CSV 为空";
        return false;
    }
    const int byte_count = (int)(bytes.size() - begin);
    int wide_count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                         (LPCCH)(bytes.data() + begin), byte_count, nullptr, 0);
    if (wide_count <= 0) {
        reason = L"CSV 必须是有效 UTF-8";
        return false;
    }
    std::wstring text((size_t)wide_count, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (LPCCH)(bytes.data() + begin),
                        byte_count, text.data(), wide_count);

    auto parse = [&](wchar_t delimiter) -> bool {
        int rows = 0;
        int columns = 1;
        int first_width = -1;
        bool in_quotes = false;
        bool field_start = true;
        bool row_has_data = false;
        bool file_has_data = false;
        auto end_row = [&]() -> bool {
            if (columns < 2) {
                reason = L"CSV 每行至少需要两列";
                return false;
            }
            if (columns > 4096) {
                reason = L"CSV 列数超过 4096";
                return false;
            }
            if (first_width < 0) first_width = columns;
            else if (columns != first_width) {
                reason = L"CSV 各行列数不一致";
                return false;
            }
            if (row_has_data) file_has_data = true;
            ++rows;
            columns = 1;
            field_start = true;
            row_has_data = false;
            return true;
        };
        for (size_t i = 0; i < text.size(); ++i) {
            wchar_t ch = text[i];
            if (ch == 0 || (ch < 0x20 && ch != L'\t' && ch != L'\r' && ch != L'\n') || ch == 0x7F) {
                reason = L"CSV 包含控制字符";
                return false;
            }
            if (in_quotes) {
                if (ch == L'"') {
                    if (i + 1 < text.size() && text[i + 1] == L'"') ++i;
                    else in_quotes = false;
                }
                row_has_data = true;
                continue;
            }
            if (ch == L'"') {
                if (field_start) {
                    in_quotes = true;
                    field_start = false;
                } else {
                    // Python's csv reader tolerates quotes inside an unquoted
                    // field; treat them as literal for cross-language parity.
                    row_has_data = true;
                }
            } else if (ch == delimiter) {
                ++columns;
                field_start = true;
            } else if (ch == L'\r' || ch == L'\n') {
                if (ch == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n') ++i;
                if (!end_row()) return false;
            } else {
                field_start = false;
                row_has_data = true;
            }
        }
        if (in_quotes) {
            reason = L"CSV 引号未闭合";
            return false;
        }
        if (columns > 1 || row_has_data) {
            if (!end_row()) return false;
        }
        if (rows == 0 || !file_has_data) {
            reason = L"CSV 没有数据行";
            return false;
        }
        return true;
    };

    std::wstring first_error;
    for (wchar_t delimiter : {L',', L';'}) {
        if (parse(delimiter)) return true;
        if (first_error.empty()) first_error = reason;
    }
    reason = L"CSV 必须是逗号或分号分隔、至少两列且列数一致：" + first_error;
    return false;
}

namespace {

struct ScanState {
    std::wstring root;
    const CommunityConfig* config = nullptr;
    ScanResult result;
    std::set<std::wstring> seen_lower;
};

void WalkDirectory(ScanState& state, const std::wstring& dir, const std::wstring& relative, int depth) {
    if (depth > 10) {
        throw MakeError(L"目录层级过深。", "COMMUNITY_PATH", L"请减少嵌套目录后重试。");
    }
    std::wstring pattern = JoinPath(dir, L"*");
    WIN32_FIND_DATAW data{};
    HANDLE handle = FindFirstFileW(LongPath(pattern).c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND) return;
        throw MakeError(L"无法读取投稿文件夹。", "COMMUNITY_READ",
                        L"请检查目录访问权限：" + dir);
    }
    struct Finder {
        HANDLE handle;
        ~Finder() { if (handle != INVALID_HANDLE_VALUE) FindClose(handle); }
    } finder{handle};

    do {
        std::wstring name = data.cFileName;
        if (name == L"." || name == L"..") continue;
        if (IEquals(name, L".git") || IEquals(name, L".github")) {
            state.result.warnings.push_back(L"已跳过版本控制目录：" + name);
            continue;
        }
        if (IEquals(name, L"Thumbs.db") || IEquals(name, L"desktop.ini")) continue;
        std::wstring child_relative = relative.empty() ? name : relative + L"/" + name;
        std::wstring child_full = JoinPath(dir, name);
        if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            throw MakeError(L"投稿目录包含符号链接或重解析点。", "COMMUNITY_PATH",
                            L"请移除链接后重试：" + child_relative);
        }
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            WalkDirectory(state, child_full, child_relative, depth + 1);
            continue;
        }

        std::wstring reason;
        if (!IsSafeSubmissionPath(child_relative, reason)) {
            throw MakeError(L"投稿文件路径不安全：" + child_relative, "COMMUNITY_PATH", reason);
        }
        if (IEquals(BaseNameOf(child_relative), L"submission.json") && relative.empty()) {
            throw MakeError(L"投稿根目录不能包含 submission.json。", "COMMUNITY_PATH",
                            L"这个文件由客户端自动生成，请改名后重试。");
        }
        std::wstring extension = ExtensionOf(child_relative);
        bool allowed = false;
        for (const std::wstring& item : state.config->allowed_extensions) {
            if (IEquals(item, extension)) {
                allowed = true;
                break;
            }
        }
        if (!allowed) {
            throw MakeError(L"不允许上传该类型文件：" + child_relative, "COMMUNITY_EXTENSION",
                            L"当前允许的扩展名：" + Join(state.config->allowed_extensions, L"、"));
        }
        std::wstring kind;
        if (HasArchiveOrExecutableSignature(child_full, kind)) {
            throw MakeError(std::wstring(L"文件内容看起来是") + kind + L"，已拒绝：" + child_relative,
                            "COMMUNITY_ARCHIVE",
                            L"不能通过修改扩展名绕过压缩包/可执行文件限制。");
        }
        uint64_t size = ((uint64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow;
        if (size > state.config->max_file_bytes) {
            throw MakeError(L"文件超过单文件大小限制：" + child_relative, "COMMUNITY_SIZE");
        }
        std::wstring content_reason;
        if (extension == L".csv") {
            if (!ValidateCsvContent(child_full, state.config->max_file_bytes, content_reason)) {
                throw MakeError(L"CSV 内容无效：" + child_relative, "COMMUNITY_CSV", content_reason);
            }
        } else if (extension == L".blk") {
            if (!ValidateBlkContent(child_full, state.config->max_file_bytes, content_reason)) {
                throw MakeError(L"BLK 内容无效：" + child_relative, "COMMUNITY_BLK", content_reason);
            }
        }
        std::wstring lower = ToLower(child_relative);
        if (!state.seen_lower.insert(lower).second) {
            throw MakeError(L"文件名大小写冲突：" + child_relative, "COMMUNITY_PATH",
                            L"Windows 大小写不敏感，Git 会把它当成两个文件。");
        }
        SubmissionFile file;
        file.relative_path = NormalizeSubmissionRelativePath(child_relative);
        file.full_path = child_full;
        file.size = size;
        file.sha256 = Sha256File(child_full);
        state.result.total_size += size;
        state.result.files.push_back(std::move(file));
        if ((int)state.result.files.size() > state.config->max_files) {
            throw MakeError(L"投稿文件数量超过限制。", "COMMUNITY_LIMIT",
                            L"最多 " + std::to_wstring(state.config->max_files) + L" 个文件。");
        }
        if (state.result.total_size > state.config->max_total_bytes) {
            throw MakeError(L"投稿总大小超过限制。", "COMMUNITY_LIMIT",
                            L"总大小上限：" + HumanSize(state.config->max_total_bytes));
        }
    } while (FindNextFileW(handle, &data));
    DWORD last = GetLastError();
    if (last != ERROR_NO_MORE_FILES) {
        throw MakeError(L"读取投稿文件夹时出错。", "COMMUNITY_READ", L"请检查目录权限后重试。");
    }
}

}  // namespace

ScanResult ScanSubmissionFolder(const std::wstring& root, const CommunityConfig& config) {
    if (!IsDirectory(root)) {
        throw MakeError(L"投稿目录不存在或不是文件夹。", "COMMUNITY_PATH",
                        L"请重新选择包含汉化文件的文件夹。");
    }
    DWORD root_attributes = GetFileAttributesW(LongPath(root).c_str());
    if (root_attributes != INVALID_FILE_ATTRIBUTES &&
        (root_attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        throw MakeError(L"不能把符号链接/重解析点作为投稿根目录。", "COMMUNITY_PATH",
                        L"请选择真实文件夹。");
    }
    CommunityConfig cfg = config;
    cfg.EnsureDefaults();
    ScanState state;
    state.root = root;
    state.config = &cfg;
    WalkDirectory(state, root, L"", 0);
    if (state.result.files.empty()) {
        throw MakeError(L"投稿文件夹里没有可上传的文件。", "COMMUNITY_EMPTY",
                        L"请选择包含汉化文件的文件夹，或检查扩展名白名单。");
    }
    std::sort(state.result.files.begin(), state.result.files.end(),
              [](const SubmissionFile& a, const SubmissionFile& b) { return a.relative_path < b.relative_path; });
    return state.result;
}

// ===========================================================================
// submission.json
// ===========================================================================
Json BuildSubmissionJson(const CommunityConfig&, const SubmissionMetadata& metadata, const ScanResult& scan,
                         const std::wstring& github_user, const std::wstring& submission_id) {
    Json json = Json::MakeObject();
    json.set("schema_version", Json(1));
    json.set("id", Json(WideToUtf8(submission_id.empty() ? L"SUB-PENDING" : submission_id)));
    json.set("github_user", Json(WideToUtf8(github_user)));
    json.set("author_name", Json(WideToUtf8(metadata.author_name)));
    json.set("work_name", Json(WideToUtf8(metadata.work_name)));
    json.set("game_version", Json(WideToUtf8(metadata.game_version)));
    json.set("translation_version", Json(WideToUtf8(metadata.translation_version)));
    json.set("notes", Json(WideToUtf8(metadata.notes)));
    json.set("file_count", Json((int)scan.files.size()));
    json.set("total_size", Json((int64_t)scan.total_size));
    json.set("submitted_at", Json(WideToUtf8(NowIsoUtc())));
    json.set("status", Json("pending"));
    json.set("pr_number", Json());
    Json files = Json::MakeArray();
    for (const SubmissionFile& file : scan.files) {
        Json item = Json::MakeObject();
        item.set("path", Json(WideToUtf8(file.relative_path)));
        item.set("size", Json((int64_t)file.size));
        item.set("sha256", Json(file.sha256));
        files.push(std::move(item));
    }
    json.set("files", std::move(files));
    return json;
}

std::wstring ZeroPadNumber(int value) {
    std::wostringstream stream;
    stream << std::setw(6) << std::setfill(L'0') << value;
    return stream.str();
}

static std::string SubmissionFingerprint(const SubmissionMetadata& metadata, const ScanResult& scan) {
    std::string canonical;
    canonical += WideToUtf8(metadata.author_name) + "\n";
    canonical += WideToUtf8(metadata.work_name) + "\n";
    canonical += WideToUtf8(metadata.game_version) + "\n";
    canonical += WideToUtf8(metadata.translation_version) + "\n";
    canonical += WideToUtf8(metadata.notes) + "\n";
    for (const SubmissionFile& file : scan.files) {
        canonical += WideToUtf8(file.relative_path) + "\n";
        canonical += std::to_string(file.size) + "\n";
        canonical += file.sha256 + "\n";
    }
    return Sha256Hex(canonical.data(), canonical.size());
}

// 本地恢复记录只存投稿身份和远程对象 SHA，绝不保存 OAuth 凭据。
// 持锁覆盖整个投稿，避免 GUI/CLI 并发操作同一状态文件。
class RecoveryLock {
public:
    RecoveryLock() {
        handle_ = CreateMutexW(nullptr, FALSE, L"Local\\WTCNUP.CommunityRecovery");
        if (!handle_) throw MakeError(L"无法创建投稿恢复锁。", "COMMUNITY_RECOVERY");
        DWORD result = WaitForSingleObject(handle_, 0);
        if (result != WAIT_OBJECT_0 && result != WAIT_ABANDONED) {
            CloseHandle(handle_); handle_ = nullptr;
            throw MakeError(L"已有投稿操作正在进行。", "COMMUNITY_RECOVERY", L"请等待当前操作结束后再试。");
        }
    }
    ~RecoveryLock() { if (handle_) { ReleaseMutex(handle_); CloseHandle(handle_); } }
    RecoveryLock(const RecoveryLock&) = delete;
    RecoveryLock& operator=(const RecoveryLock&) = delete;
private:
    HANDLE handle_ = nullptr;
};

static Json ReadRecoveryRecords() {
    std::wstring path = JoinPath(AppDataDir(), L"community_recovery.json");
    DWORD attrs = GetFileAttributesW(LongPath(path).c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return Json::MakeObject();
        throw MakeError(L"无法检查投稿恢复记录。", "COMMUNITY_RECOVERY", L"请检查记录文件权限，不要反复投稿。");
    }
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
        throw MakeError(L"投稿恢复记录路径不安全。", "COMMUNITY_RECOVERY", L"请保留现场并人工检查。");
    std::string text;
    if (!ReadFileUtf8(path, text))
        throw MakeError(L"无法读取投稿恢复记录。", "COMMUNITY_RECOVERY", L"请检查记录文件权限，不要反复投稿。");
    std::string error;
    Json data = Json::parse(text, &error);
    const Json* records = data.find("records");
    const Json* version = data.find("schema_version");
    if (!error.empty() || !data.is_object() || !version || !version->is_number() ||
        version->as_int() != 1 || !records || !records->is_object())
        throw MakeError(L"投稿恢复记录损坏或版本不支持。", "COMMUNITY_RECOVERY",
                        L"请保留文件并人工检查，不要删除记录后重复投稿。");
    return *records;
}

static void SaveRecoveryRecords(const Json& records) {
    Json data = Json::MakeObject();
    data.set("schema_version", Json(1));
    data.set("records", records);
    WriteFileUtf8Atomic(JoinPath(AppDataDir(), L"community_recovery.json"), data.dump(true));
}

// ===========================================================================
// CommunityClient
// ===========================================================================
CommunityClient::CommunityClient(CommunityConfig config, std::wstring token)
    : config_(std::move(config)),
      token_(Trim(token)),
      proxy_(config_.proxy),
      http_(ProxyModeFor(config_.proxy), config_.proxy, config_.request_timeout, config_.connect_timeout, false) {
    config_.Validate();
}

CommunityClient::ApiResult CommunityClient::Call(const std::wstring& method, const std::wstring& path,
                                                 const Json* body) {
    std::wstring url = TrimSlash(config_.api_base) + (path.empty() || path.front() == L'/' ? path : L"/" + path);
    std::string payload;
    if (body) payload = body->dump(false);
    HttpResponse response;
    if (IEquals(method, L"GET")) {
        response = http_.Get(url, GitHubHeaders(token_), config_.request_timeout);
    } else if (IEquals(method, L"POST")) {
        response = http_.Post(url, GitHubHeaders(token_), payload, L"application/json", config_.request_timeout);
    } else if (IEquals(method, L"PATCH")) {
        response = http_.Patch(url, GitHubHeaders(token_), payload, L"application/json", config_.request_timeout);
    } else {
        throw MakeError(L"不支持的 HTTP 方法。", "COMMUNITY_HTTP");
    }
    ApiResult result;
    result.status = response.status;
    if (!response.body.empty()) {
        std::string error;
        result.json = Json::parse(std::string(response.body.begin(), response.body.end()), &error);
        if (!error.empty()) result.json = Json();
    }
    LogFormat(LogLevel::Info, L"GitHub API %ls %ls -> HTTP %d", method.c_str(), path.c_str(), response.status);
    if (response.status == 404) return result;
    if (response.status < 200 || response.status >= 300) {
        std::wstring message = ApiBodyMessage(result.json);
        if (message.empty()) message = L"GitHub API 返回 HTTP " + std::to_wstring(response.status);
        throw MakeError(L"GitHub 请求失败：" + message, "COMMUNITY_HTTP", ApiErrorAdvice(response.status),
                        "http=" + std::to_string(response.status) + " path=" + WideToUtf8(path));
    }
    return result;
}

CommunityClient::ApiResult CommunityClient::CallWithRetry(const std::wstring& method, const std::wstring& path,
                                                          const Json* body) {
    int attempts = std::max(1, config_.retry_count + 1);
    Error last(L"GitHub 请求失败。", "COMMUNITY_HTTP");
    for (int attempt = 0; attempt < attempts; ++attempt) {
        try {
            return Call(method, path, body);
        } catch (const Error& error) {
            last = error;
            if (error.code == "USER_CANCELLED" || error.code == "COMMUNITY_AUTH" ||
                error.code == "COMMUNITY_SETUP") {
                throw;
            }
            if (attempt + 1 < attempts) {
                LogFormat(LogLevel::Warning, L"GitHub 请求失败（%ls），准备重试", error.message.c_str());
                std::this_thread::sleep_for(std::chrono::milliseconds(500 * (attempt + 1)));
            }
        }
    }
    throw last;
}

GitHubUser CommunityClient::GetUser() { return FetchCurrentUser(config_, token_); }

std::vector<RepairOutcome> CommunityClient::RepairPendingSubmissions(
    int pr_filter, const CommunityProgress& progress, const CommunityStatus& status,
    const CommunityCancel& cancelled) {
    RecoveryLock recovery_lock;
    Json records = ReadRecoveryRecords();
    const GitHubUser user = GetUser();
    const std::wstring upstream = config_.submissions_repo;
    const std::wstring fork = config_.ForkFullName(user.login);
    const std::wstring base_branch = config_.base_branch;

    std::vector<std::string> keys;
    for (const auto& [key, record] : records.fields()) {
        if (!record.is_object()) continue;
        const int number = JsonIntLocal(record, "pr_number");
        if (pr_filter > 0 && number != pr_filter) continue;
        if (JsonWStringLocal(record, "phase") == L"verified") continue;
        if (!IEquals(JsonWStringLocal(record, "repo"), upstream) ||
            !IEquals(JsonWStringLocal(record, "fork"), fork) ||
            JsonWStringLocal(record, "base_branch") != base_branch) continue;
        keys.push_back(key);
    }

    std::vector<RepairOutcome> outcomes;
    for (const std::string& key : keys) {
        if (cancelled && cancelled()) break;
        Json record = *records.find(key);
        const int number = JsonIntLocal(record, "pr_number");
        const std::wstring branch = JsonWStringLocal(record, "branch");
        const std::wstring path = JsonWStringLocal(record, "submission_path");
        const std::wstring old_head = JsonWStringLocal(record, "head_sha_before");
        std::wstring expected_id = JsonWStringLocal(record, "expected_id");
        if (expected_id.empty() && number > 0) expected_id = L"SUB-" + ZeroPadNumber(number);

        RepairOutcome outcome;
        outcome.pr_number = number;
        outcome.submission_id = expected_id;
        auto finish = [&](bool repaired, const std::wstring& message,
                          const std::wstring& url = L"") {
            outcome.repaired = repaired;
            outcome.message = message;
            if (!url.empty()) outcome.pr_url = url;
            outcomes.push_back(outcome);
            if (status) status(message);
            return;
        };

        if (branch.empty() || path.empty() || old_head.empty()) {
            finish(false, L"恢复记录缺少 branch/path/head，需人工检查。");
            continue;
        }
        if (number <= 0) {
            finish(false, L"恢复记录没有 PR 编号，需人工检查分支 " + branch + L"。");
            continue;
        }
        if (progress) progress(L"修复编号", 0, 0, L"PR #" + std::to_wstring(number));

        ApiResult pr = Call(L"GET", RepoPath(upstream + L"/pulls/" + std::to_wstring(number)), nullptr);
        const Json* head = pr.json.find("head");
        const Json* base = pr.json.find("base");
        const Json* head_repo = head ? head->find("repo") : nullptr;
        const Json* base_repo = base ? base->find("repo") : nullptr;
        const std::wstring current_head = head ? JsonWStringLocal(*head, "sha") : L"";
        const std::wstring url = JsonWStringLocal(pr.json, "html_url");
        if (pr.status != 200 || JsonWStringLocal(pr.json, "state") != L"open" || number <= 0 ||
            url.empty() || !head || !base || !head_repo || !base_repo ||
            !IEquals(JsonWStringLocal(*head_repo, "full_name"), fork) ||
            JsonWStringLocal(*head, "ref") != branch ||
            !IEquals(JsonWStringLocal(*base_repo, "full_name"), upstream) ||
            JsonWStringLocal(*base, "ref") != base_branch) {
            finish(false, L"PR 不存在、已关闭或身份不匹配，未修改。", url);
            continue;
        }

        auto read_json_at = [&](const std::wstring& ref) {
            const size_t slash = fork.find(L'/');
            if (slash == std::wstring::npos) throw MakeError(L"Fork 名称无效。", "COMMUNITY_ID_CONTENT");
            const std::wstring owner = fork.substr(0, slash);
            const std::wstring repo_name = fork.substr(slash + 1);
            Json variables = Json::MakeObject();
            variables.set("owner", Json(WideToUtf8(owner)));
            variables.set("name", Json(WideToUtf8(repo_name)));
            variables.set("expr", Json(WideToUtf8(ref + L":" + path)));
            Json query = Json::MakeObject();
            query.set("query", Json("query($owner:String!,$name:String!,$expr:String!){ repository(owner:$owner,name:$name){ object(expression:$expr){ ... on Blob { text } } } }"));
            query.set("variables", std::move(variables));
            ApiResult content = Call(L"POST", L"/graphql", &query);
            const Json* errors = content.json.find("errors");
            const Json* data = content.json.find("data");
            const Json* repository = data ? data->find("repository") : nullptr;
            const Json* object = repository ? repository->find("object") : nullptr;
            const Json* text = object ? object->find("text") : nullptr;
            if (content.status != 200 || (errors && (!errors->is_array() || !errors->items().empty())) ||
                !text || !text->is_string())
                throw MakeError(L"无法读取投稿 JSON。", "COMMUNITY_ID_CONTENT");
            std::string parse_error;
            Json parsed = Json::parse(text->as_string(), &parse_error);
            if (!parse_error.empty() || !parsed.is_object())
                throw MakeError(L"投稿 JSON 无效。", "COMMUNITY_ID_CONTENT");
            return parsed;
        };
        auto verify_repaired = [&](const std::wstring& head_sha) {
            ApiResult details = Call(L"GET", RepoPath(fork + L"/commits/" + head_sha), nullptr);
            const Json* parents = details.json.find("parents");
            const Json* files = details.json.find("files");
            if (details.status != 200 || JsonWStringLocal(details.json, "sha") != head_sha ||
                !parents || !parents->is_array() || parents->size() != 1 ||
                JsonWStringLocal(parents->items()[0], "sha") != old_head ||
                !files || !files->is_array() || files->size() != 1 ||
                JsonWStringLocal(files->items()[0], "filename") != path ||
                JsonWStringLocal(files->items()[0], "status") != L"modified")
                return false;
            Json before = read_json_at(old_head);
            Json after = read_json_at(head_sha);
            const Json* prior_number = before.find("pr_number");
            if (JsonWStringLocal(before, "id") != L"SUB-PENDING" ||
                (prior_number && !prior_number->is_null() &&
                 (!prior_number->is_number() || prior_number->as_int() != 0)))
                return false;
            before.set("id", Json(WideToUtf8(expected_id)));
            before.set("pr_number", Json(number));
            if (before.dump(false) != after.dump(false)) return false;
            ApiResult ref = Call(L"GET", RepoPath(fork + L"/git/ref/heads/" + branch), nullptr);
            const Json* object = ref.json.find("object");
            return ref.status == 200 && object && JsonWStringLocal(*object, "sha") == head_sha;
        };
        auto mark_verified = [&](const std::wstring& head_sha, const std::wstring& message) {
            record.set("phase", Json("verified"));
            record.set("pr_number", Json(number));
            record.set("pr_url", Json(WideToUtf8(url)));
            record.set("expected_id", Json(WideToUtf8(expected_id)));
            record.set("updated_head_sha", Json(WideToUtf8(head_sha)));
            record.set("updated_at", Json(WideToUtf8(NowIsoUtc())));
            records.set(key, record);
            SaveRecoveryRecords(records);
            finish(true, message, url);
        };

        try {
            // 响应丢失但修复提交已经存在：只读核验后直接标记完成。
            if (current_head != old_head) {
                if (verify_repaired(current_head)) {
                    mark_verified(current_head, L"已核验上次响应丢失的编号提交，无需再次修改。");
                } else {
                    finish(false, L"分支 head 已变化，拒绝覆盖作者后续修改。", url);
                }
                continue;
            }

            Json before = read_json_at(old_head);
            const Json* prior_number = before.find("pr_number");
            if (JsonWStringLocal(before, "id") != L"SUB-PENDING" ||
                (prior_number && !prior_number->is_null() &&
                 (!prior_number->is_number() || prior_number->as_int() != 0))) {
                finish(false, L"投稿 JSON 的编号状态不是 SUB-PENDING，拒绝修改。", url);
                continue;
            }
            before.set("id", Json(WideToUtf8(expected_id)));
            before.set("pr_number", Json(number));
            const std::string updated_text = before.dump(true);
            const std::vector<uint8_t> updated_bytes(updated_text.begin(), updated_text.end());

            record.set("phase", Json("id_updating"));
            record.set("pr_number", Json(number));
            record.set("pr_url", Json(WideToUtf8(url)));
            record.set("expected_id", Json(WideToUtf8(expected_id)));
            record.set("updated_at", Json(WideToUtf8(NowIsoUtc())));
            records.set(key, record);
            SaveRecoveryRecords(records);

            Json addition = Json::MakeObject();
            addition.set("path", Json(WideToUtf8(path)));
            addition.set("contents", Json(Base64Encode(updated_bytes)));
            Json additions = Json::MakeArray();
            additions.push(std::move(addition));
            Json changes = Json::MakeObject();
            changes.set("additions", std::move(additions));
            Json gql_branch = Json::MakeObject();
            gql_branch.set("repositoryNameWithOwner", Json(WideToUtf8(fork)));
            gql_branch.set("branchName", Json(WideToUtf8(branch)));
            Json message = Json::MakeObject();
            message.set("headline", Json(WideToUtf8(L"Set submission id " + expected_id)));
            Json input = Json::MakeObject();
            input.set("branch", std::move(gql_branch));
            input.set("expectedHeadOid", Json(WideToUtf8(old_head)));
            input.set("message", std::move(message));
            input.set("fileChanges", std::move(changes));
            Json variables = Json::MakeObject();
            variables.set("input", std::move(input));
            Json gql = Json::MakeObject();
            gql.set("query", Json("mutation($input: CreateCommitOnBranchInput!) { createCommitOnBranch(input: $input) { commit { oid } } }"));
            gql.set("variables", std::move(variables));

            std::wstring updated_sha;
            bool applied = false;
            try {
                ApiResult response = Call(L"POST", L"/graphql", &gql);
                const Json* errors = response.json.find("errors");
                const Json* data = response.json.find("data");
                const Json* mutation = data ? data->find("createCommitOnBranch") : nullptr;
                const Json* commit = mutation ? mutation->find("commit") : nullptr;
                updated_sha = commit ? JsonWStringLocal(*commit, "oid") : L"";
                applied = response.status == 200 &&
                          (!errors || (errors->is_array() && errors->items().empty())) &&
                          !updated_sha.empty();
            } catch (const Error&) {
                applied = false;
            }

            // 响应丢失：查询当前 head，只有能证明是我们的单文件编号提交才认领。
            if (!applied) {
                ApiResult ref = Call(L"GET", RepoPath(fork + L"/git/ref/heads/" + branch), nullptr);
                const Json* object = ref.json.find("object");
                const std::wstring observed = object ? JsonWStringLocal(*object, "sha") : L"";
                if (ref.status == 200 && !observed.empty() && observed != old_head &&
                    verify_repaired(observed)) {
                    mark_verified(observed, L"编号提交响应丢失，但已核验提交结果。");
                } else {
                    finish(false, L"编号回填结果不确定，保留记录；请检查 PR 后重试。", url);
                }
                continue;
            }

            if (!verify_repaired(updated_sha)) {
                finish(false, L"编号提交已返回，但无法核验最终文件/分支，保留记录。", url);
            } else {
                mark_verified(updated_sha, L"编号回填完成并已核验。");
            }
        } catch (const Error& error) {
            finish(false, L"修复失败：" + error.message + L"；记录已保留。", url);
        }
    }
    return outcomes;
}

std::wstring CommunityClient::CreateBlob(const std::wstring& fork, const std::vector<uint8_t>& content,
                                         const CommunityCancel& cancelled) {
    std::string encoded = Base64Encode(content);
    int attempts = std::max(1, config_.retry_count + 1);
    Error last(L"上传文件失败。", "COMMUNITY_UPLOAD");
    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (cancelled && cancelled()) throw MakeError(L"上传已取消。", "USER_CANCELLED");
        try {
            Json body = Json::MakeObject();
            body.set("content", Json(encoded));
            body.set("encoding", Json("base64"));
            ApiResult result = Call(L"POST", RepoPath(fork + L"/git/blobs"), &body);
            std::wstring sha = JsonWStringLocal(result.json, "sha");
            if (sha.empty()) {
                throw MakeError(L"GitHub 没有返回 Blob SHA。", "COMMUNITY_UPLOAD");
            }
            return sha;
        } catch (const Error& error) {
            last = error;
            if (error.code == "USER_CANCELLED" || error.code == "COMMUNITY_AUTH") throw;
            if (attempt + 1 < attempts) {
                LogFormat(LogLevel::Warning, L"Blob 上传失败（%ls），重试 %d/%d", error.message.c_str(),
                          attempt + 1, attempts);
                SleepWithCancel(1000 * (attempt + 1), cancelled);
            }
        }
    }
    throw last;
}

std::wstring CommunityClient::CreateBlobText(const std::wstring& fork, const std::string& text,
                                             const CommunityCancel& cancelled) {
    std::vector<uint8_t> bytes(text.begin(), text.end());
    return CreateBlob(fork, bytes, cancelled);
}

void CommunityClient::SleepWithCancel(int milliseconds, const CommunityCancel& cancelled) {
    int remaining = milliseconds;
    while (remaining > 0) {
        if (cancelled && cancelled()) throw MakeError(L"操作已取消。", "USER_CANCELLED");
        int step = std::min(remaining, 100);
        std::this_thread::sleep_for(std::chrono::milliseconds(step));
        remaining -= step;
    }
}

SubmissionResult CommunityClient::SubmitFolder(const std::wstring& folder, const SubmissionMetadata& metadata,
                                               const CommunityProgress& progress, const CommunityStatus& status,
                                               const CommunityCancel& cancelled) {
    auto report = [&](const std::wstring& phase, int done, int total, const std::wstring& detail) {
        if (progress) progress(phase, done, total, detail);
        if (status) status(phase + (detail.empty() ? L"" : L"：" + detail));
    };
    if (cancelled && cancelled()) throw MakeError(L"投稿已取消。", "USER_CANCELLED");
    if (Trim(metadata.author_name).empty() || Trim(metadata.work_name).empty() ||
        Trim(metadata.game_version).empty() || Trim(metadata.translation_version).empty()) {
        throw MakeError(L"投稿信息不完整。", "COMMUNITY_FORM",
                        L"作者、作品、游戏版本、汉化版本都必须填写。");
    }
    if (metadata.author_name.size() > 100 || metadata.work_name.size() > 200 ||
        metadata.game_version.size() > 100 || metadata.translation_version.size() > 100 ||
        metadata.notes.size() > 10000) {
        throw MakeError(L"投稿文字字段过长。", "COMMUNITY_FORM",
                        L"限制：作者 100、作品 200、版本 100、更新说明 10000 字符。");
    }
    if (!config_.IsConfigured()) {
        throw MakeError(L"社区投稿尚未配置。", "COMMUNITY_SETUP",
                        L"请编辑 " + CommunityConfigPath() +
                            L"，填写 oauth_client_id 与 submissions_repo（测试仓库）。");
    }

    report(L"扫描文件", 0, 0, L"正在读取本地文件夹");
    ScanResult scan = ScanSubmissionFolder(folder, config_);
    report(L"扫描文件", (int)scan.files.size(), (int)scan.files.size(),
           L"共 " + std::to_wstring(scan.files.size()) + L" 个文件，" + HumanSize(scan.total_size));

    report(L"获取用户", 0, 0, L"正在验证 GitHub 登录");
    GitHubUser user = GetUser();
    report(L"获取用户", 1, 1, user.login);

    const std::wstring upstream = config_.submissions_repo;
    const std::wstring upstream_owner = config_.RepoOwner();
    if (IEquals(user.login, upstream_owner)) {
        throw MakeError(L"测试仓库和当前登录账号属于同一个所有者。", "COMMUNITY_SETUP",
                        L"GitHub 不允许 Fork 自己的仓库。请把测试仓库放到组织/另一个账号，"
                        L"或改用另一个 GitHub 账号提交；不要把测试仓库直接当作用户 Fork。");
    }
    const std::wstring owner = config_.RepoOwner();
    const std::wstring repo = config_.RepoName();
    if (owner.empty() || repo.empty()) {
        throw MakeError(L"测试仓库配置不正确。", "COMMUNITY_SETUP",
                        L"submissions_repo 必须是 owner/repo 格式。");
    }

    report(L"检查仓库", 0, 0, upstream);
    ApiResult upstream_info = CallWithRetry(L"GET", RepoPath(upstream), nullptr);
    if (upstream_info.status == 404) {
        throw MakeError(L"找不到测试投稿仓库：" + upstream, "COMMUNITY_REPO",
                        L"请确认 community.json 中的 submissions_repo 指向真实、公开、允许 Fork 的测试仓库。");
    }
    const Json* allow_forking = upstream_info.json.find("allow_forking");
    if (allow_forking && allow_forking->is_bool() && !allow_forking->as_bool()) {
        throw MakeError(L"测试仓库禁止 Fork。", "COMMUNITY_REPO",
                        L"请在仓库 Settings 中允许 Fork 后重试。");
    }
    std::wstring base_branch = config_.base_branch;
    if (base_branch.empty()) base_branch = JsonWStringLocal(upstream_info.json, "default_branch", L"main");

    const std::wstring fork = config_.ForkFullName(user.login);
    const std::string fingerprint = SubmissionFingerprint(metadata, scan);
    const std::wstring uid = Utf8ToWide(fingerprint.substr(0, 16));
    const std::wstring branch = L"wtcnup/submission-" + uid;
    const std::wstring submission_dir = L"submissions/" + uid;
    const std::wstring submission_json_path = submission_dir + L"/submission.json";
    const std::wstring pending_id = L"SUB-PENDING";
    const std::string identity = WideToUtf8(ToLower(upstream) + L"\n" + ToLower(user.login) + L"\n" + branch);
    const std::string recovery_key = Sha256Hex(identity.data(), identity.size());
    RecoveryLock recovery_lock;
    Json recovery_records = ReadRecoveryRecords();
    const Json* previous = recovery_records.find(recovery_key);
    if (previous && (!previous->is_object() || JsonWStringLocal(*previous, "phase") != L"verified")) {
        // 仅在有足够证据时自动确认响应丢失后已完成的编号提交；不执行远程写入。
        Json record = *previous;
        const std::wstring phase = JsonWStringLocal(record, "phase");
        const std::wstring stored_head = JsonWStringLocal(record, "head_sha_before");
        if ((phase == L"pr_posting" || phase == L"ref_prepared") && !stored_head.empty() &&
            IEquals(JsonWStringLocal(record, "repo"), upstream) && IEquals(JsonWStringLocal(record, "fork"), fork) &&
            JsonWStringLocal(record, "branch") == branch && JsonWStringLocal(record, "base_branch") == base_branch &&
            JsonWStringLocal(record, "submission_path") == submission_json_path &&
            JsonWStringLocal(record, "fingerprint") == Utf8ToWide(fingerprint)) {
            try {
                const std::wstring query = L"/pulls?state=all&head=" +
                    Utf8ToWide(UrlEncode(WideToUtf8(user.login + L":" + branch))) + L"&per_page=100&page=";
                Json found;
                int matches = 0;
                bool complete = false;
                for (int page = 1; page <= 10; ++page) {
                    ApiResult response = Call(L"GET", RepoPath(upstream + query + std::to_wstring(page)), nullptr);
                    if (response.status != 200 || !response.json.is_array())
                        throw MakeError(L"恢复查询失败。", "COMMUNITY_RECOVERY");
                    for (const Json& item : response.json.items()) {
                        const Json* head = item.find("head");
                        const Json* base = item.find("base");
                        const Json* head_repo = head ? head->find("repo") : nullptr;
                        const Json* base_repo = base ? base->find("repo") : nullptr;
                        if (!head || !base || !head_repo || !base_repo ||
                            !IEquals(JsonWStringLocal(*head_repo, "full_name"), fork) ||
                            JsonWStringLocal(*head, "ref") != branch || JsonWStringLocal(*head, "sha") != stored_head ||
                            !IEquals(JsonWStringLocal(*base_repo, "full_name"), upstream) ||
                            JsonWStringLocal(*base, "ref") != base_branch ||
                            JsonWStringLocal(item, "state") != L"open" || JsonIntLocal(item, "number") <= 0 ||
                            JsonWStringLocal(item, "html_url").empty())
                            throw MakeError(L"恢复查询的投稿身份不匹配。", "COMMUNITY_RECOVERY");
                        found = item;
                        ++matches;
                    }
                    if (response.json.size() < 100) { complete = true; break; }
                }
                if (complete && matches == 1) {
                    const int number = JsonIntLocal(found, "number");
                    const std::wstring url = JsonWStringLocal(found, "html_url");
                    const std::wstring id = L"SUB-" + ZeroPadNumber(number);
                    record.set("phase", Json("id_updating"));
                    record.set("pr_number", Json(number));
                    record.set("pr_url", Json(WideToUtf8(url)));
                    record.set("expected_id", Json(WideToUtf8(id)));
                    record.set("updated_at", Json(WideToUtf8(NowIsoUtc())));
                    recovery_records.set(recovery_key, record);
                    SaveRecoveryRecords(recovery_records);
                    SubmissionResult recovered;
                    recovered.pr_number = number;
                    recovered.pr_url = url;
                    recovered.branch = branch;
                    recovered.fork_full_name = fork;
                    recovered.submission_id = id;
                    recovered.id_update_skipped = true;
                    recovered.warnings.push_back(L"已找回先前创建的 PR；编号回填仍待处理，未再次提交。");
                    return recovered;
                }
            } catch (const Error&) {
                // 查询不完整、记录无法保存或身份不匹配时继续保持不确定。
            }
        }
        const int number = JsonIntLocal(record, "pr_number");
        const std::wstring old_head = JsonWStringLocal(record, "head_sha_before");
        const std::wstring expected_id = L"SUB-" + ZeroPadNumber(number);
        if (JsonWStringLocal(record, "phase") == L"id_updating" && number > 0 && !old_head.empty() &&
            IEquals(JsonWStringLocal(record, "repo"), upstream) && IEquals(JsonWStringLocal(record, "fork"), fork) &&
            JsonWStringLocal(record, "branch") == branch && JsonWStringLocal(record, "base_branch") == base_branch &&
            JsonWStringLocal(record, "submission_path") == submission_json_path &&
            JsonWStringLocal(record, "expected_id") == expected_id) {
            try {
                ApiResult pr = Call(L"GET", RepoPath(upstream + L"/pulls/" + std::to_wstring(number)), nullptr);
                const Json* head = pr.json.find("head");
                const Json* base = pr.json.find("base");
                const Json* head_repo = head ? head->find("repo") : nullptr;
                const Json* base_repo = base ? base->find("repo") : nullptr;
                const std::wstring current_head = head ? JsonWStringLocal(*head, "sha") : L"";
                const std::wstring url = JsonWStringLocal(pr.json, "html_url");
                if (pr.status != 200 || JsonWStringLocal(pr.json, "state") != L"open" ||
                    JsonIntLocal(pr.json, "number") != number || url.empty() || !head || !base ||
                    !head_repo || !base_repo || !IEquals(JsonWStringLocal(*head_repo, "full_name"), fork) ||
                    JsonWStringLocal(*head, "ref") != branch || current_head.empty() || current_head == old_head ||
                    !IEquals(JsonWStringLocal(*base_repo, "full_name"), upstream) ||
                    JsonWStringLocal(*base, "ref") != base_branch) throw MakeError(L"恢复信息不匹配。", "COMMUNITY_RECOVERY");
                ApiResult details = Call(L"GET", RepoPath(fork + L"/commits/" + current_head), nullptr);
                const Json* parents = details.json.find("parents");
                const Json* files = details.json.find("files");
                if (details.status != 200 || JsonWStringLocal(details.json, "sha") != current_head ||
                    !parents || !parents->is_array() || parents->size() != 1 ||
                    JsonWStringLocal(parents->items()[0], "sha") != old_head || !files || !files->is_array() ||
                    files->size() != 1 || JsonWStringLocal(files->items()[0], "filename") != submission_json_path ||
                    JsonWStringLocal(files->items()[0], "status") != L"modified")
                    throw MakeError(L"恢复提交不是预期的单文件修改。", "COMMUNITY_RECOVERY");
                auto read_json_at = [&](const std::wstring& sha) {
                    ApiResult content = Call(L"GET", RepoPath(fork + L"/contents/" + submission_json_path + L"?ref=" + sha), nullptr);
                    const Json* encoded = content.json.find("content");
                    std::vector<uint8_t> bytes;
                    if (content.status != 200 || JsonWStringLocal(content.json, "encoding") != L"base64" ||
                        !encoded || !encoded->is_string() || !Base64Decode(encoded->as_string(), bytes))
                        throw MakeError(L"无法核验恢复文件。", "COMMUNITY_RECOVERY");
                    std::string error;
                    Json parsed = Json::parse(std::string(bytes.begin(), bytes.end()), &error);
                    if (!error.empty() || !parsed.is_object()) throw MakeError(L"恢复文件无效。", "COMMUNITY_RECOVERY");
                    return parsed;
                };
                Json before = read_json_at(old_head);
                Json after = read_json_at(current_head);
                const Json* prior_number = before.find("pr_number");
                if (JsonWStringLocal(before, "id") != L"SUB-PENDING" ||
                    (prior_number && !prior_number->is_null() && (!prior_number->is_number() || prior_number->as_int() != 0)))
                    throw MakeError(L"原始编号状态异常。", "COMMUNITY_RECOVERY");
                before.set("id", Json(WideToUtf8(expected_id)));
                before.set("pr_number", Json(number));
                if (before.dump(false) != after.dump(false))
                    throw MakeError(L"恢复文件包含其他修改。", "COMMUNITY_RECOVERY");
                ApiResult ref_check = Call(L"GET", RepoPath(fork + L"/git/ref/heads/" + branch), nullptr);
                const Json* ref_value = ref_check.json.find("object");
                if (ref_check.status != 200 || !ref_value || JsonWStringLocal(*ref_value, "sha") != current_head)
                    throw MakeError(L"恢复期间分支发生变化。", "COMMUNITY_RECOVERY");
                record.set("phase", Json("verified"));
                record.set("updated_head_sha", Json(WideToUtf8(current_head)));
                record.set("updated_at", Json(WideToUtf8(NowIsoUtc())));
                recovery_records.set(recovery_key, record);
                SaveRecoveryRecords(recovery_records);
                SubmissionResult recovered;
                recovered.pr_number = number;
                recovered.pr_url = url;
                recovered.branch = branch;
                recovered.fork_full_name = fork;
                recovered.submission_id = expected_id;
                recovered.warnings.push_back(L"已核验并恢复上次响应丢失的投稿，未重复创建或修改 PR。");
                return recovered;
            } catch (const Error&) {
                // 无法完整验证则保持原状态，不再创建 PR 或执行回填。
            }
        }
        throw MakeError(L"该投稿存在未完成或结果不确定的操作。", "COMMUNITY_RECOVERY_PENDING",
                        L"请先检查 GitHub 的分支 " + branch + L" 和本地恢复记录，暂不要再次投稿。");
    }
    report(L"检查 Fork", 0, 0, fork);
    ApiResult fork_info = CallWithRetry(L"GET", RepoPath(fork), nullptr);
    if (fork_info.status == 404) {
        report(L"创建 Fork", 0, 0, L"正在创建 " + fork);
        Json fork_body = Json::MakeObject();
        fork_body.set("default_branch_only", Json(true));
        CallWithRetry(L"POST", RepoPath(upstream + L"/forks"), &fork_body);
        bool ready = false;
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);
        while (std::chrono::steady_clock::now() < deadline) {
            SleepWithCancel(2000, cancelled);
            ApiResult check = CallWithRetry(L"GET", RepoPath(fork), nullptr);
            if (check.status == 200) {
                ready = true;
                break;
            }
            report(L"创建 Fork", 0, 0, L"等待 GitHub 创建 Fork…");
        }
        if (!ready) {
            throw MakeError(L"创建 Fork 超时。", "COMMUNITY_FORK",
                            L"请稍后在 GitHub 上确认 Fork 是否已创建，然后重试。");
        }
    }

    // 尽量同步上游，避免 fork 落后导致 base commit 不在 fork 中。
    try {
        Json merge_body = Json::MakeObject();
        merge_body.set("branch", Json(WideToUtf8(base_branch)));
        CallWithRetry(L"POST", RepoPath(fork + L"/merge-upstream"), &merge_body);
    } catch (const Error& error) {
        LogFormat(LogLevel::Warning, L"同步 Fork 失败（可继续尝试）：%ls", error.message.c_str());
    }

    report(L"读取分支", 0, 0, base_branch);
    ApiResult ref;
    for (int attempt = 0; attempt < 30; ++attempt) {
        ref = CallWithRetry(L"GET", RepoPath(fork + L"/git/ref/heads/" + base_branch), nullptr);
        if (ref.status == 200) break;
        // GitHub 的 Fork 是异步的：仓库先出现，Git 对象可能稍后才可读。
        report(L"读取分支", 0, 0, L"等待 Fork 分支可用…");
        SleepWithCancel(2000, cancelled);
    }
    if (ref.status != 200) {
        throw MakeError(L"Fork 中找不到分支：" + base_branch, "COMMUNITY_FORK",
                        L"请确认测试仓库默认分支与 community.json 的 base_branch 一致。");
    }
    const Json* ref_object = ref.json.find("object");
    std::wstring base_commit = ref_object ? JsonWStringLocal(*ref_object, "sha") : L"";
    if (base_commit.empty()) {
        throw MakeError(L"无法读取 Fork 的 base commit。", "COMMUNITY_FORK");
    }
    ApiResult commit_info = CallWithRetry(L"GET", RepoPath(fork + L"/git/commits/" + base_commit), nullptr);
    const Json* tree_node = commit_info.json.find("tree");
    std::wstring base_tree = tree_node ? JsonWStringLocal(*tree_node, "sha") : L"";
    if (base_tree.empty()) {
        throw MakeError(L"无法读取 Fork 的 base tree。", "COMMUNITY_FORK");
    }

    // 内容指纹：同一作者/作品/版本/说明 + 文件路径/大小/SHA 相同，视为同一投稿。
    // 分支和目录使用确定性名称，重复提交时先查已有 PR，避免重复 PR。
    {
        const std::wstring query = L"/pulls?state=all&head=" +
            Utf8ToWide(UrlEncode(WideToUtf8(user.login + L":" + branch))) + L"&per_page=100&page=";
        Json existing_pr;
        int count = 0;
        bool complete = false;
        for (int page = 1; page <= 10; ++page) {
            ApiResult existing = Call(L"GET", RepoPath(upstream + query + std::to_wstring(page)), nullptr);
            if (existing.status != 200 || !existing.json.is_array())
                throw MakeError(L"无法完整查询已有投稿。", "COMMUNITY_PR_UNCERTAIN", L"请检查 GitHub 后再重试。");
            for (const Json& item : existing.json.items()) {
                const Json* head = item.find("head");
                const Json* base = item.find("base");
                const Json* head_repo = head ? head->find("repo") : nullptr;
                const Json* base_repo = base ? base->find("repo") : nullptr;
                if (!head || !base || !head_repo || !base_repo ||
                    !IEquals(JsonWStringLocal(*head_repo, "full_name"), fork) ||
                    JsonWStringLocal(*head, "ref") != branch || JsonWStringLocal(*head, "sha").empty() ||
                    !IEquals(JsonWStringLocal(*base_repo, "full_name"), upstream) ||
                    JsonWStringLocal(*base, "ref") != base_branch ||
                    JsonIntLocal(item, "number") <= 0 || JsonWStringLocal(item, "html_url").empty())
                    throw MakeError(L"已有投稿的身份无法核验。", "COMMUNITY_PR_UNCERTAIN", L"请先人工检查 GitHub。");
                existing_pr = item;
                ++count;
            }
            if (existing.json.size() < 100) { complete = true; break; }
        }
        if (!complete || count > 1)
            throw MakeError(L"已有投稿查询不完整或存在多个结果。", "COMMUNITY_PR_UNCERTAIN", L"请先人工检查 GitHub。");
        if (count == 1) {
            const int number = JsonIntLocal(existing_pr, "number");
            const std::wstring url = JsonWStringLocal(existing_pr, "html_url");
            if (JsonWStringLocal(existing_pr, "state") != L"open")
                throw MakeError(L"该投稿对应的 PR 已关闭。", "COMMUNITY_PR_CLOSED", L"请先检查已有 PR：" + url);
            SubmissionResult result;
            result.pr_number = number;
            result.pr_url = url;
            result.branch = branch;
            result.fork_full_name = fork;
            result.submission_id = L"SUB-" + ZeroPadNumber(number);
            result.warnings.push_back(L"相同内容的投稿 PR 已存在，本次未重复上传；请检查编号及审核状态。");
            report(L"完成", 0, 0, L"已存在相同内容 PR：" + url);
            return result;
        }
    }

    Json submission = BuildSubmissionJson(config_, metadata, scan, user.login, pending_id);
    report(L"准备提交", 0, 0, L"正在创建 submission.json");
    std::wstring json_blob = CreateBlobText(fork, submission.dump(true), cancelled);

    Json tree_entries = Json::MakeArray();
    Json json_entry = Json::MakeObject();
    json_entry.set("path", Json(WideToUtf8(submission_json_path)));
    json_entry.set("mode", Json("100644"));
    json_entry.set("type", Json("blob"));
    json_entry.set("sha", Json(WideToUtf8(json_blob)));
    tree_entries.push(std::move(json_entry));

    int done = 0;
    const int total = (int)scan.files.size();
    report(L"上传文件", 0, total, L"0 / " + std::to_wstring(total));
    for (const SubmissionFile& file : scan.files) {
        if (cancelled && cancelled()) throw MakeError(L"上传已取消。", "USER_CANCELLED");
        std::vector<uint8_t> bytes;
        if (!ReadFileBytes(file.full_path, bytes)) {
            throw MakeError(L"读取文件失败：" + file.relative_path, "COMMUNITY_READ",
                            L"请检查文件是否被占用或权限是否足够。");
        }
        if (bytes.size() != file.size || Sha256Hex(bytes.data(), bytes.size()) != file.sha256) {
            throw MakeError(L"文件在扫描后发生了变化：" + file.relative_path, "COMMUNITY_CHANGED",
                            L"请重新扫描并上传，避免 submission.json 与实际内容不一致。");
        }
        std::wstring blob = CreateBlob(fork, bytes, cancelled);
        Json entry = Json::MakeObject();
        entry.set("path", Json(WideToUtf8(submission_dir + L"/files/" + file.relative_path)));
        entry.set("mode", Json("100644"));
        entry.set("type", Json("blob"));
        entry.set("sha", Json(WideToUtf8(blob)));
        tree_entries.push(std::move(entry));
        ++done;
        report(L"上传文件", done, total, std::to_wstring(done) + L" / " + std::to_wstring(total) + L" " +
                                                        file.relative_path);
        if (done < total) SleepWithCancel(config_.request_delay_ms, cancelled);
    }

    report(L"创建 Tree", done, total, L"正在生成提交树");
    Json tree_body = Json::MakeObject();
    tree_body.set("base_tree", Json(WideToUtf8(base_tree)));
    tree_body.set("tree", std::move(tree_entries));
    ApiResult tree_result = CallWithRetry(L"POST", RepoPath(fork + L"/git/trees"), &tree_body);
    std::wstring tree_sha = JsonWStringLocal(tree_result.json, "sha");
    if (tree_sha.empty()) throw MakeError(L"GitHub 没有返回 Tree SHA。", "COMMUNITY_COMMIT");

    report(L"创建 Commit", done, total, L"正在创建提交");
    Json commit_body = Json::MakeObject();
    commit_body.set("message", Json(WideToUtf8(L"Add community submission " + uid + L" by " + user.login)));
    commit_body.set("tree", Json(WideToUtf8(tree_sha)));
    Json parents = Json::MakeArray();
    parents.push(Json(WideToUtf8(base_commit)));
    commit_body.set("parents", std::move(parents));
    ApiResult commit_result = CallWithRetry(L"POST", RepoPath(fork + L"/git/commits"), &commit_body);
    std::wstring commit_sha = JsonWStringLocal(commit_result.json, "sha");
    if (commit_sha.empty()) throw MakeError(L"GitHub 没有返回 Commit SHA。", "COMMUNITY_COMMIT");

    Json recovery = Json::MakeObject();
    recovery.set("repo", Json(WideToUtf8(upstream)));
    recovery.set("fork", Json(WideToUtf8(fork)));
    recovery.set("base_branch", Json(WideToUtf8(base_branch)));
    recovery.set("branch", Json(WideToUtf8(branch)));
    recovery.set("fingerprint", Json(fingerprint));
    recovery.set("head_sha_before", Json(WideToUtf8(commit_sha)));
    recovery.set("submission_path", Json(WideToUtf8(submission_json_path)));
    recovery.set("phase", Json("ref_prepared"));
    recovery.set("updated_at", Json(WideToUtf8(NowIsoUtc())));
    recovery_records.set(recovery_key, recovery);
    SaveRecoveryRecords(recovery_records);  // 必须在创建分支和 PR 等有副作用操作前落盘

    report(L"创建分支", done, total, branch);
    Json ref_body = Json::MakeObject();
    ref_body.set("ref", Json(WideToUtf8(L"refs/heads/" + branch)));
    ref_body.set("sha", Json(WideToUtf8(commit_sha)));
    CallWithRetry(L"POST", RepoPath(fork + L"/git/refs"), &ref_body);

    recovery.set("phase", Json("pr_posting"));
    recovery.set("updated_at", Json(WideToUtf8(NowIsoUtc())));
    recovery_records.set(recovery_key, recovery);
    SaveRecoveryRecords(recovery_records);
    report(L"创建 PR", done, total, L"正在创建 Pull Request");
    Json pr_body = Json::MakeObject();
    pr_body.set("title", Json(WideToUtf8(L"[SUB] " + metadata.work_name + L" " + metadata.translation_version)));
    pr_body.set("head", Json(WideToUtf8(user.login + L":" + branch)));
    pr_body.set("base", Json(WideToUtf8(base_branch)));
    std::wstring body = L"社区投稿（Phase 0）\n\n"
                        L"- 作者：" + metadata.author_name + L"\n"
                        L"- 作品：" + metadata.work_name + L"\n"
                        L"- 游戏版本：" + metadata.game_version + L"\n"
                        L"- 汉化版本：" + metadata.translation_version + L"\n"
                        L"- 文件数：" + std::to_wstring(scan.files.size()) + L"\n"
                        L"- 总大小：" + HumanSize(scan.total_size) + L"\n\n"
                        L"投稿目录：`" + submission_dir + L"`\n\n"
                        L"本 PR 由 WTCNUP 客户端自动创建；请管理员审核，不要自动发布。";
    pr_body.set("body", Json(WideToUtf8(body)));
    // 创建 PR 是有副作用的操作。响应丢失时 GitHub 可能已经创建了 PR，
    // 不能使用通用重试器再次 POST；完整的持久化恢复将在后续补齐。
    ApiResult pr_result;
    bool pr_needs_lookup = false;
    try {
        pr_result = Call(L"POST", RepoPath(upstream + L"/pulls"), &pr_body);
        pr_needs_lookup = pr_result.status < 200 || pr_result.status >= 300 ||
            JsonInt64Local(pr_result.json, "number") <= 0 || JsonWStringLocal(pr_result.json, "html_url").empty();
    } catch (const Error&) {
        pr_needs_lookup = true;
    }
    bool pr_recovered = false;
    if (pr_needs_lookup) {
        // 完整读取分页，只有唯一的 open PR 且仓库、分支、基底和 head SHA
        // 全部匹配时才自动恢复；任何查询错误都保持不确定，不再次 POST。
        const std::wstring query = L"/pulls?state=all&head=" +
            Utf8ToWide(UrlEncode(WideToUtf8(user.login + L":" + branch))) + L"&per_page=100&page=";
        for (int attempt = 0; attempt < 3 && !pr_recovered; ++attempt) {
            bool complete = false;
            bool invalid = false;
            int matches = 0;
            Json candidate;
            try {
                for (int page = 1; page <= 10; ++page) {
                    ApiResult found = Call(L"GET", RepoPath(upstream + query + std::to_wstring(page)), nullptr);
                    if (found.status != 200 || !found.json.is_array()) { invalid = true; break; }
                    const auto& items = found.json.items();
                    for (const Json& item : items) {
                        const Json* head = item.find("head");
                        const Json* base = item.find("base");
                        const Json* head_repo = head ? head->find("repo") : nullptr;
                        const Json* base_repo = base ? base->find("repo") : nullptr;
                        if (!head || !base || !head_repo || !base_repo ||
                            !IEquals(JsonWStringLocal(*head_repo, "full_name"), fork) ||
                            JsonWStringLocal(*head, "ref") != branch ||
                            JsonWStringLocal(*head, "sha") != commit_sha ||
                            !IEquals(JsonWStringLocal(*base_repo, "full_name"), upstream) ||
                            JsonWStringLocal(*base, "ref") != base_branch ||
                            JsonWStringLocal(item, "state") != L"open" ||
                            JsonInt64Local(item, "number") <= 0 || JsonWStringLocal(item, "html_url").empty()) {
                            invalid = true;
                            break;
                        }
                        ++matches;
                        candidate = item;
                    }
                    if (invalid) break;
                    if (items.size() < 100) { complete = true; break; }
                }
            } catch (const Error&) { invalid = true; }
            if (invalid || !complete || matches > 1) break;
            if (matches == 1) {
                pr_result.status = 200;
                pr_result.json = std::move(candidate);
                pr_recovered = true;
                break;
            }
            if (attempt < 2) SleepWithCancel(1000 * (attempt + 1), cancelled);
        }
        if (!pr_recovered) {
            throw MakeError(L"无法确认 Pull Request 是否已创建。", "COMMUNITY_PR_UNCERTAIN",
                            L"请先到投稿仓库检查分支 " + branch +
                                L" 是否已有 PR，再决定如何处理；不要反复提交。");
        }
    }
    int pr_number = (int)JsonInt64Local(pr_result.json, "number");
    std::wstring pr_url = JsonWStringLocal(pr_result.json, "html_url");

    SubmissionResult result;
    result.pr_number = pr_number;
    result.pr_url = pr_url;
    result.branch = branch;
    result.fork_full_name = fork;
    result.uploaded_files = total;
    result.uploaded_bytes = scan.total_size;
    if (pr_recovered) result.warnings.push_back(L"创建 PR 的响应异常，已查询并恢复已有 PR，未重复创建。");
    std::wstring final_id = L"SUB-" + ZeroPadNumber(pr_number);
    result.submission_id = final_id;

    // 只有将 PR 信息持久化后才尝试修改编号。
    try {
        recovery.set("phase", Json("id_updating"));
        recovery.set("pr_number", Json(pr_number));
        recovery.set("pr_url", Json(WideToUtf8(pr_url)));
        recovery.set("expected_id", Json(WideToUtf8(final_id)));
        recovery.set("updated_at", Json(WideToUtf8(NowIsoUtc())));
        recovery_records.set(recovery_key, recovery);
        SaveRecoveryRecords(recovery_records);
        if (cancelled && cancelled()) throw MakeError(L"用户取消了编号回填。", "USER_CANCELLED");
        ApiResult pr_check = Call(L"GET", RepoPath(upstream + L"/pulls/" + std::to_wstring(pr_number)), nullptr);
        const Json* head = pr_check.json.find("head");
        const Json* base = pr_check.json.find("base");
        const Json* head_repo = head ? head->find("repo") : nullptr;
        const Json* base_repo = base ? base->find("repo") : nullptr;
        if (pr_check.status != 200 || JsonWStringLocal(pr_check.json, "state") != L"open" ||
            !head || !base || !head_repo || !base_repo ||
            !IEquals(JsonWStringLocal(*head_repo, "full_name"), fork) ||
            JsonWStringLocal(*head, "ref") != branch || JsonWStringLocal(*head, "sha") != commit_sha ||
            !IEquals(JsonWStringLocal(*base_repo, "full_name"), upstream) ||
            JsonWStringLocal(*base, "ref") != base_branch) {
            throw MakeError(L"PR 状态或分支已变化，未自动修改编号。", "COMMUNITY_ID_CONFLICT");
        }
        // json_blob 是初始 commit 中该路径的 blob；从 GitHub 读取原内容，避免用本地扫描重建。
        ApiResult blob = Call(L"GET", RepoPath(fork + L"/git/blobs/" + json_blob), nullptr);
        const Json* encoded = blob.json.find("content");
        std::vector<uint8_t> decoded;
        if (blob.status != 200 || JsonWStringLocal(blob.json, "encoding") != L"base64" ||
            !encoded || !encoded->is_string() || !Base64Decode(encoded->as_string(), decoded)) {
            throw MakeError(L"无法读取投稿 JSON，未修改编号。", "COMMUNITY_ID_CONTENT");
        }
        std::string parse_error;
        Json updated = Json::parse(std::string(decoded.begin(), decoded.end()), &parse_error);
        const Json* old_number = updated.find("pr_number");
        if (!parse_error.empty() || !updated.is_object() || JsonWStringLocal(updated, "id") != L"SUB-PENDING" ||
            (old_number && !old_number->is_null() && (!old_number->is_number() || old_number->as_int() != 0))) {
            throw MakeError(L"投稿 JSON 的编号状态异常，未自动修改。", "COMMUNITY_ID_CONTENT");
        }
        updated.set("id", Json(WideToUtf8(final_id)));
        updated.set("pr_number", Json(pr_number));
        std::string updated_text = updated.dump(true);
        std::vector<uint8_t> updated_bytes(updated_text.begin(), updated_text.end());
        Json addition = Json::MakeObject();
        addition.set("path", Json(WideToUtf8(submission_json_path)));
        addition.set("contents", Json(Base64Encode(updated_bytes)));
        Json additions = Json::MakeArray();
        additions.push(std::move(addition));
        Json changes = Json::MakeObject();
        changes.set("additions", std::move(additions));
        Json gql_branch = Json::MakeObject();
        gql_branch.set("repositoryNameWithOwner", Json(WideToUtf8(fork)));
        gql_branch.set("branchName", Json(WideToUtf8(branch)));
        Json message = Json::MakeObject();
        message.set("headline", Json(WideToUtf8(L"Set submission id " + final_id)));
        Json input = Json::MakeObject();
        input.set("branch", std::move(gql_branch));
        input.set("expectedHeadOid", Json(WideToUtf8(commit_sha)));
        input.set("message", std::move(message));
        input.set("fileChanges", std::move(changes));
        Json variables = Json::MakeObject();
        variables.set("input", std::move(input));
        Json gql = Json::MakeObject();
        gql.set("query", Json("mutation($input: CreateCommitOnBranchInput!) { createCommitOnBranch(input: $input) { commit { oid } } }"));
        gql.set("variables", std::move(variables));
        ApiResult response = Call(L"POST", L"/graphql", &gql);  // 不自动重试有副作用的 mutation
        const Json* errors = response.json.find("errors");
        const Json* data = response.json.find("data");
        const Json* mutation = data ? data->find("createCommitOnBranch") : nullptr;
        const Json* commit = mutation ? mutation->find("commit") : nullptr;
        std::wstring updated_sha = commit ? JsonWStringLocal(*commit, "oid") : L"";
        if (response.status != 200 || (errors && (!errors->is_array() || !errors->items().empty())) || updated_sha.empty()) {
            throw MakeError(L"编号回填结果无法确认，请在 GitHub 检查。", "COMMUNITY_ID_UNCERTAIN");
        }
        ApiResult verify = Call(L"GET", RepoPath(fork + L"/git/ref/heads/" + branch), nullptr);
        const Json* object = verify.json.find("object");
        if (verify.status != 200 || !object || JsonWStringLocal(*object, "sha") != updated_sha) {
            throw MakeError(L"编号回填后分支状态无法确认，请在 GitHub 检查。", "COMMUNITY_ID_UNCERTAIN");
        }
        ApiResult verified_content = Call(L"GET", RepoPath(fork + L"/contents/" + submission_json_path +
                                          L"?ref=" + updated_sha), nullptr);
        const Json* verified_encoded = verified_content.json.find("content");
        std::vector<uint8_t> verified_bytes;
        if (verified_content.status != 200 || JsonWStringLocal(verified_content.json, "encoding") != L"base64" ||
            !verified_encoded || !verified_encoded->is_string() ||
            !Base64Decode(verified_encoded->as_string(), verified_bytes) || verified_bytes != updated_bytes) {
            throw MakeError(L"编号回填内容无法确认，请在 GitHub 检查。", "COMMUNITY_ID_UNCERTAIN");
        }
        recovery.set("phase", Json("verified"));
        recovery.set("updated_head_sha", Json(WideToUtf8(updated_sha)));
        recovery.set("updated_at", Json(WideToUtf8(NowIsoUtc())));
        recovery_records.set(recovery_key, recovery);
        SaveRecoveryRecords(recovery_records);
    } catch (const Error& error) {
        result.id_update_skipped = true;
        result.warnings.push_back(L"PR 已创建，但 SUB 编号回填未完成或结果无法确认，请检查 PR：" + error.message);
        LogFormat(LogLevel::Warning, L"回填投稿编号未完成或无法确认：%ls", error.message.c_str());
    }
    report(L"完成", total, total, pr_url);
    return result;
}

SubmissionV2SubmitResult CommunityClient::SubmitFolderV2(
    const std::wstring& folder, const v2::SubmissionMetadataV2& metadata,
    const CommunityProgress& progress, const CommunityStatus& status,
    const CommunityCancel& cancelled) {
    auto report = [&](const std::wstring& phase, int done, int total, const std::wstring& detail) {
        if (progress) progress(phase, done, total, detail);
        if (status) status(phase + (detail.empty() ? L"" : L"：" + detail));
    };
    if (cancelled && cancelled()) throw MakeError(L"投稿已取消。", "USER_CANCELLED");
    if (!config_.IsConfigured()) {
        throw MakeError(L"社区投稿尚未配置。", "COMMUNITY_SETUP",
                        L"请编辑 " + CommunityConfigPath() + L"，填写 oauth_client_id 与 submissions_repo。");
    }
    report(L"扫描文件", 0, 0, L"正在读取本地文件夹");
    ScanResult scan = ScanSubmissionFolder(folder, config_);
    v2::SubmissionScanV2 v2scan;
    for (const SubmissionFile& file : scan.files) {
        v2::SubmissionFileV2 item;
        item.path = WideToUtf8(file.relative_path);
        item.full_path = WideToUtf8(file.full_path);
        item.size = file.size;
        item.sha256 = file.sha256;
        v2scan.files.push_back(std::move(item));
    }
    v2scan.file_count = v2scan.files.size();
    v2scan.total_size = scan.total_size;
    v2::SubmissionV2Error verify_error;
    if (!v2::ValidateSubmissionV2Local(metadata, v2scan, &verify_error)) {
        throw MakeError(Utf8ToWide(verify_error.message), verify_error.code,
                        L"请修正 Schema v2 字段或文件后重试。",
                        "field=" + verify_error.field);
    }
    const std::string submission_json = v2::BuildSubmissionJsonV2(metadata, v2scan);
    if (submission_json.empty()) {
        throw MakeError(L"无法生成 Schema v2 submission.json。", "COMMUNITY_V2_SCHEMA");
    }
    report(L"扫描文件", (int)v2scan.files.size(), (int)v2scan.files.size(),
           L"共 " + std::to_wstring(v2scan.files.size()) + L" 个文件，" + HumanSize(v2scan.total_size));

    report(L"获取用户", 0, 0, L"正在验证 GitHub 登录");
    GitHubUser user = GetUser();
    if (!IEquals(user.login, Utf8ToWide(metadata.github_user))) {
        throw MakeError(L"github_user 与当前 GitHub 登录不一致。", "COMMUNITY_FORM",
                        L"请重新获取 GitHub 身份后再投稿。");
    }
    const std::wstring upstream = config_.submissions_repo;
    const bool owner_direct = IEquals(user.login, config_.RepoOwner());
    ApiResult upstream_info = CallWithRetry(L"GET", RepoPath(upstream), nullptr);
    if (upstream_info.status == 404) {
        throw MakeError(L"找不到投稿仓库：" + upstream, "COMMUNITY_REPO");
    }
    const Json* allow_forking = upstream_info.json.find("allow_forking");
    if (allow_forking && allow_forking->is_bool() && !allow_forking->as_bool()) {
        throw MakeError(L"投稿仓库禁止 Fork。", "COMMUNITY_REPO");
    }
    std::wstring base_branch = config_.base_branch;
    if (base_branch.empty()) base_branch = JsonWStringLocal(upstream_info.json, "default_branch", L"main");
    // The upstream owner cannot fork their own repository; use a protected
    // branch in the upstream repository instead. This still requires a PR and
    // never writes directly to main.
    const std::wstring fork = owner_direct ? upstream : config_.ForkFullName(user.login);
    ApiResult upstream_ref = CallWithRetry(L"GET", RepoPath(upstream + L"/git/ref/heads/" + base_branch), nullptr);
    if (upstream_ref.status != 200) {
        throw MakeError(L"无法读取上游基础分支：" + base_branch, "COMMUNITY_REPO",
                        L"请确认投稿仓库的默认分支存在且可读。");
    }
    const Json* upstream_ref_object = upstream_ref.json.find("object");
    const std::wstring upstream_base_commit = upstream_ref_object
        ? JsonWStringLocal(*upstream_ref_object, "sha") : L"";
    if (upstream_base_commit.empty()) throw MakeError(L"无法读取上游基础提交。", "COMMUNITY_REPO");
    const std::wstring uid = Utf8ToWide(metadata.submission_uid);
    const std::wstring branch = L"wtcnup/submission-" + uid;
    const std::wstring submission_dir = L"submissions/" + uid;
    const std::wstring submission_json_path = submission_dir + L"/submission.json";

    const std::wstring query = L"/pulls?state=all&head=" +
        Utf8ToWide(UrlEncode(WideToUtf8(user.login + L":" + branch))) + L"&per_page=100&page=";
    Json existing_pr;
    int existing_count = 0;
    for (int page = 1; page <= 10; ++page) {
        ApiResult response = Call(L"GET", RepoPath(upstream + query + std::to_wstring(page)), nullptr);
        if (response.status != 200 || !response.json.is_array()) {
            throw MakeError(L"无法查询已有 v2 PR。", "COMMUNITY_PR_UNCERTAIN");
        }
        for (const Json& item : response.json.items()) {
            const Json* head = item.find("head");
            const Json* head_repo = head ? head->find("repo") : nullptr;
            if (!head || !head_repo || !IEquals(JsonWStringLocal(*head_repo, "full_name"), fork) ||
                JsonWStringLocal(*head, "ref") != branch) {
                throw MakeError(L"已有 PR 身份无法核验。", "COMMUNITY_PR_UNCERTAIN");
            }
            existing_pr = item;
            ++existing_count;
        }
        if (response.json.size() < 100) break;
    }
    if (existing_count > 1) {
        throw MakeError(L"存在多个相同 v2 分支的 PR。", "COMMUNITY_PR_UNCERTAIN");
    }
    if (existing_count == 1 && JsonWStringLocal(existing_pr, "state") != L"open") {
        throw MakeError(L"相同 v2 分支已有非 open PR。", "COMMUNITY_PR_CLOSED",
                        L"请检查 PR 状态，不要反复提交。");
    }
    if (existing_count == 1) {
        SubmissionV2SubmitResult result;
        result.submission_uid = uid;
        result.branch = branch;
        result.fork_full_name = fork;
        result.pr_number = (int)JsonInt64Local(existing_pr, "number");
        result.pr_url = JsonWStringLocal(existing_pr, "html_url");
        result.uploaded_files = (int)v2scan.files.size();
        result.uploaded_bytes = v2scan.total_size;
        report(L"完成", 0, 0, L"已存在相同 v2 分支 PR：" + result.pr_url);
        return result;
    }

    report(L"检查 Fork", 0, 0, fork);
    ApiResult fork_info = CallWithRetry(L"GET", RepoPath(fork), nullptr);
    if (fork_info.status == 404) {
        report(L"创建 Fork", 0, 0, L"正在创建 " + fork);
        Json fork_body = Json::MakeObject();
        fork_body.set("default_branch_only", Json(true));
        CallWithRetry(L"POST", RepoPath(upstream + L"/forks"), &fork_body);
        bool ready = false;
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);
        while (std::chrono::steady_clock::now() < deadline) {
            SleepWithCancel(2000, cancelled);
            if (CallWithRetry(L"GET", RepoPath(fork), nullptr).status == 200) {
                ready = true;
                break;
            }
        }
        if (!ready) throw MakeError(L"创建 Fork 超时。", "COMMUNITY_FORK");
    }
    try {
        Json merge_body = Json::MakeObject();
        merge_body.set("branch", Json(WideToUtf8(base_branch)));
        CallWithRetry(L"POST", RepoPath(fork + L"/merge-upstream"), &merge_body);
    } catch (const Error& error) {
        LogFormat(LogLevel::Warning, L"同步 Fork 失败：%ls", error.message.c_str());
    }
    ApiResult fork_ref = CallWithRetry(L"GET", RepoPath(fork + L"/git/ref/heads/" + base_branch), nullptr);
    if (fork_ref.status == 200) {
        const Json* fork_object = fork_ref.json.find("object");
        const std::wstring fork_commit = fork_object ? JsonWStringLocal(*fork_object, "sha") : L"";
        if (!fork_commit.empty() && fork_commit != upstream_base_commit) {
            throw MakeError(L"Fork 仍落后于上游，无法安全创建 PR。", "COMMUNITY_FORK_SCOPE",
                            L"当前 GitHub 授权需要包含 workflow 权限。请退出登录并重新授权，"
                            L"然后重试；不要使用落后 Fork 创建 PR。");
        }
    }
    // Never build the PR branch on a stale fork main. The commit's parent and
    // base_tree come from the exact upstream base commit; GitHub's fork network
    // shares those objects even when the fork ref itself is behind.
    ApiResult upstream_commit = CallWithRetry(
        L"GET", RepoPath(upstream + L"/git/commits/" + upstream_base_commit), nullptr);
    if (upstream_commit.status != 200) {
        throw MakeError(L"无法读取上游基础提交内容。", "COMMUNITY_REPO");
    }
    const Json* upstream_tree = upstream_commit.json.find("tree");
    const std::wstring base_tree = upstream_tree ? JsonWStringLocal(*upstream_tree, "sha") : L"";
    if (base_tree.empty()) throw MakeError(L"无法读取上游基础 tree。", "COMMUNITY_REPO");
    const std::wstring base_commit = upstream_base_commit;

    std::wstring json_blob = CreateBlobText(fork, submission_json, cancelled);
    Json entries = Json::MakeArray();
    Json metadata_entry = Json::MakeObject();
    metadata_entry.set("path", Json(WideToUtf8(submission_json_path)));
    metadata_entry.set("mode", Json("100644"));
    metadata_entry.set("type", Json("blob"));
    metadata_entry.set("sha", Json(WideToUtf8(json_blob)));
    entries.push(std::move(metadata_entry));

    int done = 0;
    const int total = (int)v2scan.files.size();
    for (const v2::SubmissionFileV2& file : v2scan.files) {
        if (cancelled && cancelled()) throw MakeError(L"上传已取消。", "USER_CANCELLED");
        std::vector<uint8_t> bytes;
        if (!ReadFileBytes(Utf8ToWide(file.full_path), bytes) || bytes.size() != file.size ||
            Sha256Hex(bytes.data(), bytes.size()) != file.sha256) {
            throw MakeError(L"文件在扫描后发生变化：" + Utf8ToWide(file.path), "COMMUNITY_CHANGED");
        }
        const std::wstring blob = CreateBlob(fork, bytes, cancelled);
        Json entry = Json::MakeObject();
        entry.set("path", Json(WideToUtf8(submission_dir + L"/files/" + Utf8ToWide(file.path))));
        entry.set("mode", Json("100644"));
        entry.set("type", Json("blob"));
        entry.set("sha", Json(WideToUtf8(blob)));
        entries.push(std::move(entry));
        ++done;
        report(L"上传文件", done, total, std::to_wstring(done) + L" / " + std::to_wstring(total));
        if (done < total) SleepWithCancel(config_.request_delay_ms, cancelled);
    }

    Json tree_body = Json::MakeObject();
    tree_body.set("base_tree", Json(WideToUtf8(base_tree)));
    tree_body.set("tree", std::move(entries));
    ApiResult tree_result = CallWithRetry(L"POST", RepoPath(fork + L"/git/trees"), &tree_body);
    const std::wstring tree_sha = JsonWStringLocal(tree_result.json, "sha");
    if (tree_sha.empty()) throw MakeError(L"GitHub 没有返回 Tree SHA。", "COMMUNITY_COMMIT");

    Json commit_body = Json::MakeObject();
    commit_body.set("message", Json(WideToUtf8(L"Add v2 community submission " + uid + L" by " + user.login)));
    commit_body.set("tree", Json(WideToUtf8(tree_sha)));
    Json parents = Json::MakeArray();
    parents.push(Json(WideToUtf8(base_commit)));
    commit_body.set("parents", std::move(parents));
    ApiResult commit_result = CallWithRetry(L"POST", RepoPath(fork + L"/git/commits"), &commit_body);
    const std::wstring commit_sha = JsonWStringLocal(commit_result.json, "sha");
    if (commit_sha.empty()) throw MakeError(L"GitHub 没有返回 Commit SHA。", "COMMUNITY_COMMIT");

    ApiResult existing_ref = Call(L"GET", RepoPath(fork + L"/git/ref/heads/" + branch), nullptr);
    if (existing_ref.status == 404) {
        Json ref_body = Json::MakeObject();
        ref_body.set("ref", Json(WideToUtf8(L"refs/heads/" + branch)));
        ref_body.set("sha", Json(WideToUtf8(commit_sha)));
        CallWithRetry(L"POST", RepoPath(fork + L"/git/refs"), &ref_body);
    } else if (existing_ref.status != 200) {
        throw MakeError(L"无法检查 v2 投稿分支。", "COMMUNITY_COMMIT");
    } else {
        const Json* object = existing_ref.json.find("object");
        if (!object || JsonWStringLocal(*object, "sha") != commit_sha) {
            throw MakeError(L"v2 投稿分支已存在且内容不同。", "COMMUNITY_COMMIT");
        }
    }

    Json pr_body = Json::MakeObject();
    pr_body.set("title", Json(WideToUtf8(L"[SUB v2] " + Utf8ToWide(metadata.project_name) + L" " +
                                        Utf8ToWide(metadata.translation_version))));
    pr_body.set("head", Json(WideToUtf8(user.login + L":" + branch)));
    pr_body.set("base", Json(WideToUtf8(base_branch)));
    const std::wstring body = L"社区 v2 投稿\n\n"
        L"- UID：" + uid + L"\n"
        L"- 作者：" + Utf8ToWide(metadata.author_name) + L"\n"
        L"- 项目：" + Utf8ToWide(metadata.project_name) + L"\n"
        L"- 游戏版本：" + Utf8ToWide(metadata.game_version) + L"\n"
        L"- 汉化版本：" + Utf8ToWide(metadata.translation_version) + L"\n"
        L"- 频道：" + Utf8ToWide(metadata.channel) + L"\n"
        L"- 文件数：" + std::to_wstring(v2scan.files.size()) + L"\n"
        L"- 总大小：" + HumanSize(v2scan.total_size) + L"\n\n"
        L"本 PR 由 WTCNUP C++ v2 客户端创建；请审核。";
    pr_body.set("body", Json(WideToUtf8(body)));
    ApiResult pr_result = Call(L"POST", RepoPath(upstream + L"/pulls"), &pr_body);
    if (pr_result.status < 200 || pr_result.status >= 300 ||
        JsonInt64Local(pr_result.json, "number") <= 0 ||
        JsonWStringLocal(pr_result.json, "html_url").empty()) {
        throw MakeError(L"无法确认 Pull Request 是否已创建。", "COMMUNITY_PR_UNCERTAIN",
                        L"请检查分支 " + branch + L" 是否已有 PR，不要反复提交。");
    }
    SubmissionV2SubmitResult result;
    result.submission_uid = uid;
    result.branch = branch;
    result.fork_full_name = fork;
    result.pr_number = (int)JsonInt64Local(pr_result.json, "number");
    result.pr_url = JsonWStringLocal(pr_result.json, "html_url");
    result.uploaded_files = total;
    result.uploaded_bytes = v2scan.total_size;
    report(L"完成", total, total, result.pr_url);
    return result;
}

}  // namespace wtu
