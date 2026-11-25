#include "net.h"

#include <winhttp.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <regex>
#include <thread>

namespace wtu {

// ===========================================================================
// HTTP 基础
// ===========================================================================
namespace {

struct InternetHandle {
    HINTERNET handle = nullptr;
    InternetHandle() = default;
    explicit InternetHandle(HINTERNET value) : handle(value) {}
    ~InternetHandle() {
        if (handle) WinHttpCloseHandle(handle);
    }
    InternetHandle(const InternetHandle&) = delete;
    InternetHandle& operator=(const InternetHandle&) = delete;
    InternetHandle(InternetHandle&& other) noexcept : handle(other.handle) { other.handle = nullptr; }
    InternetHandle& operator=(InternetHandle&& other) noexcept {
        if (this != &other) {
            if (handle) WinHttpCloseHandle(handle);
            handle = other.handle;
            other.handle = nullptr;
        }
        return *this;
    }
    operator HINTERNET() const { return handle; }
    bool valid() const { return handle != nullptr; }
};

std::wstring StripProxyScheme(std::wstring proxy);

std::wstring IeProxyServer() {
    WINHTTP_CURRENT_USER_IE_PROXY_CONFIG config{};
    std::wstring result;
    if (WinHttpGetIEProxyConfigForCurrentUser(&config)) {
        if (config.lpszProxy && *config.lpszProxy) {
            std::wstring raw = Trim(config.lpszProxy);
            // IE often stores "http=host:port;https=host:port".
            if (raw.find(L'=') != std::wstring::npos) {
                size_t pos = 0;
                while (pos < raw.size()) {
                    size_t end = raw.find(L';', pos);
                    const std::wstring item =
                        Trim(raw.substr(pos, end == std::wstring::npos ? std::wstring::npos : end - pos));
                    const size_t equals = item.find(L'=');
                    if (equals != std::wstring::npos) {
                        const std::wstring scheme = ToLower(Trim(item.substr(0, equals)));
                        if (scheme == L"https" || (result.empty() && scheme == L"http")) {
                            result = Trim(item.substr(equals + 1));
                            if (scheme == L"https") break;
                        }
                    }
                    if (end == std::wstring::npos) break;
                    pos = end + 1;
                }
            } else {
                result = raw;
            }
        }
        if (config.lpszProxy) GlobalFree(config.lpszProxy);
        if (config.lpszAutoConfigUrl) GlobalFree(config.lpszAutoConfigUrl);
        if (config.lpszProxyBypass) GlobalFree(config.lpszProxyBypass);
    }
    return StripProxyScheme(result);
}

std::wstring StripProxyScheme(std::wstring proxy) {
    proxy = Trim(proxy);
    if (StartsWithI(proxy, L"http://")) proxy = proxy.substr(7);
    else if (StartsWithI(proxy, L"https://")) proxy = proxy.substr(8);
    while (!proxy.empty() && proxy.back() == L'/') proxy.pop_back();
    return proxy;
}

std::map<std::wstring, std::wstring> ParseRawHeaders(const std::wstring& raw) {
    std::map<std::wstring, std::wstring> out;
    size_t pos = 0;
    bool first = true;
    while (pos < raw.size()) {
        size_t end = raw.find(L"\r\n", pos);
        if (end == std::wstring::npos) end = raw.size();
        std::wstring line = raw.substr(pos, end - pos);
        pos = end + 2;
        if (first) {
            first = false;
            continue;  // 状态行
        }
        if (line.empty()) continue;
        size_t colon = line.find(L':');
        if (colon == std::wstring::npos) continue;
        std::wstring key = ToLower(Trim(line.substr(0, colon)));
        std::wstring value = Trim(line.substr(colon + 1));
        out[key] = value;
    }
    return out;
}

}  // namespace

std::wstring HttpResponse::header(const std::wstring& name) const {
    auto it = headers.find(ToLower(name));
    return it == headers.end() ? std::wstring() : it->second;
}

Error MapWinHttpError(DWORD code, const std::wstring& phase) {
    std::string detail = "winhttp=" + std::to_string(code) + " phase=" + WideToUtf8(phase);
    switch (code) {
        case ERROR_WINHTTP_TIMEOUT:
            return MakeError(L"连接 GitHub 超时。", "NET_TIMEOUT",
                             L"中国大陆访问 GitHub 可能不稳定，可在设置中配置代理后重试。", detail);
        case ERROR_WINHTTP_NAME_NOT_RESOLVED:
            return MakeError(L"无法解析 GitHub 域名。", "NET_DNS", L"请检查 DNS 设置，或改用其它网络后重试。",
                             detail);
        case ERROR_WINHTTP_CANNOT_CONNECT:
        case ERROR_WINHTTP_CONNECTION_ERROR:
            return MakeError(L"与 GitHub 的连接被中断。", "NET_RESET",
                             L"连接被中断，该网络环境可能需要代理。配置代理后重试。", detail);
        case ERROR_WINHTTP_SECURE_FAILURE:
            return MakeError(L"HTTPS 安全连接失败，可能是网络被中间设备干扰。", "NETWORK",
                             L"请检查系统时间与代理设置后重试。", detail);
        case ERROR_WINHTTP_INVALID_URL:
            return MakeError(L"下载地址无效。", "NETWORK", L"请稍后重试或向 Mod 作者反馈。", detail);
        case ERROR_WINHTTP_AUTODETECTION_FAILED:
        case ERROR_WINHTTP_UNABLE_TO_DOWNLOAD_SCRIPT:
            return MakeError(L"无法读取系统代理设置。", "NETWORK",
                             L"可在配置文件中把 proxy 设为 none 强制直连，或填写显式代理地址。", detail);
        default:
            return MakeError(L"网络请求失败。", "NETWORK", L"请检查网络连接后重试。", detail);
    }
}

HttpClient::HttpClient(ProxyMode proxy_mode, std::wstring proxy, int timeout_seconds, int connect_timeout_seconds,
                       bool follow_redirects)
    : proxy_mode_(proxy_mode),
      proxy_(std::move(proxy)),
      timeout_seconds_(std::max(3, timeout_seconds)),
      connect_timeout_seconds_(std::max(3, connect_timeout_seconds)),
      follow_redirects_(follow_redirects) {}

void* HttpClient::OpenSession() const {
    std::wstring agent = L"WarThunderChineseModUpdater/" + Utf8ToWide(kVersion) + L" (+https://github.com/1095368180)";
    HINTERNET session = nullptr;
    if (proxy_mode_ == ProxyMode::Direct) {
        session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
    } else if (proxy_mode_ == ProxyMode::Explicit) {
        std::wstring server = StripProxyScheme(proxy_);
        session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_NAMED_PROXY, server.c_str(), WINHTTP_NO_PROXY_BYPASS,
                              0);
    } else {
        // Browsers use WinINET/IE proxy settings; WinHTTP's "system" proxy is
        // a separate store and is commonly direct even when the browser uses
        // a local proxy. Follow the browser setting for System mode.
        const std::wstring ie_proxy = IeProxyServer();
        if (!ie_proxy.empty()) {
            session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_NAMED_PROXY, ie_proxy.c_str(),
                                  WINHTTP_NO_PROXY_BYPASS, 0);
        }
#ifdef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
        if (!session) {
            session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
        }
#endif
        if (!session) {
            session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
        }
    }
    if (!session) throw MapWinHttpError(GetLastError(), L"WinHttpOpen");
    WinHttpSetTimeouts(session, connect_timeout_seconds_ * 1000, connect_timeout_seconds_ * 1000,
                       timeout_seconds_ * 1000, timeout_seconds_ * 1000);
    return session;
}

namespace {

struct CrackedUrl {
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = 0;
    bool secure = false;
};

CrackedUrl Crack(const std::wstring& url) {
    URL_COMPONENTS components{};
    components.dwStructSize = sizeof(components);
    components.dwHostNameLength = (DWORD)-1;
    components.dwUrlPathLength = (DWORD)-1;
    components.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &components)) {
        throw MapWinHttpError(GetLastError(), L"WinHttpCrackUrl");
    }
    CrackedUrl out;
    if (components.lpszHostName) out.host.assign(components.lpszHostName, components.dwHostNameLength);
    if (components.lpszUrlPath) out.path.assign(components.lpszUrlPath, components.dwUrlPathLength);
    if (components.lpszExtraInfo) out.path.append(components.lpszExtraInfo, components.dwExtraInfoLength);
    if (out.path.empty()) out.path = L"/";
    out.port = components.nPort;
    out.secure = components.nScheme == INTERNET_SCHEME_HTTPS;
    return out;
}

}  // namespace

static HttpResponse RequestInternal(const HttpClient& client, const std::wstring& method, const std::wstring& url,
                                    const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                                    const std::string& body, const std::wstring& content_type,
                                    int timeout_seconds, const HttpDataSink* sink) {
    CrackedUrl cracked = Crack(url);
    InternetHandle session(client.OpenSession());
    InternetHandle connection(WinHttpConnect(session, cracked.host.c_str(), cracked.port, 0));
    if (!connection.valid()) throw MapWinHttpError(GetLastError(), L"WinHttpConnect");

    DWORD flags = cracked.secure ? WINHTTP_FLAG_SECURE : 0;
    InternetHandle request(WinHttpOpenRequest(connection, method.c_str(), cracked.path.c_str(), nullptr,
                                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request.valid()) throw MapWinHttpError(GetLastError(), L"WinHttpOpenRequest");

    DWORD redirect_policy = client.follow_redirects() ? WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS :
                                                      WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy))) {
        throw MapWinHttpError(GetLastError(), L"WinHttpSetOption redirect policy");
    }
    WinHttpSetTimeouts(request, 10 * 1000, 10 * 1000, timeout_seconds * 1000, timeout_seconds * 1000);

    std::wstring header_text;
    for (const auto& [name, value] : headers) {
        header_text += name + L": " + value + L"\r\n";
    }
    if (!content_type.empty()) {
        header_text += L"Content-Type: " + content_type + L"\r\n";
    }
    if (!header_text.empty() &&
        !WinHttpAddRequestHeaders(request, header_text.c_str(), (DWORD)-1,
                                  WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)) {
        throw MapWinHttpError(GetLastError(), L"WinHttpAddRequestHeaders");
    }

    LPVOID body_ptr = body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data();
    DWORD body_size = (DWORD)body.size();
    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, body_ptr, body_size, body_size, 0)) {
        throw MapWinHttpError(GetLastError(), L"WinHttpSendRequest");
    }
    if (!WinHttpReceiveResponse(request, nullptr)) {
        throw MapWinHttpError(GetLastError(), L"WinHttpReceiveResponse");
    }

    HttpResponse response;
    DWORD status = 0;
    DWORD size = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &size, WINHTTP_NO_HEADER_INDEX);
    response.status = (int)status;

    DWORD raw_size = 0;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &raw_size,
                        WINHTTP_NO_HEADER_INDEX);
    if (raw_size > 0) {
        std::wstring raw(raw_size / sizeof(wchar_t), L'\0');
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, raw.data(),
                                &raw_size, WINHTTP_NO_HEADER_INDEX)) {
            raw.resize(raw_size / sizeof(wchar_t));
            while (!raw.empty() && raw.back() == L'\0') raw.pop_back();
            response.headers = ParseRawHeaders(raw);
        }
    }

    std::vector<uint8_t> buffer(64 * 1024);
    for (;;) {
        DWORD read = 0;
        if (!WinHttpReadData(request, buffer.data(), (DWORD)buffer.size(), &read)) {
            throw MapWinHttpError(GetLastError(), L"WinHttpReadData");
        }
        if (read == 0) break;
        if (sink) {
            if (!(*sink)(buffer.data(), read)) break;  // 取消：保留已写入的部分由调用方清理
        } else {
            response.body.insert(response.body.end(), buffer.begin(), buffer.begin() + read);
        }
    }
    return response;
}

HttpResponse HttpClient::Get(const std::wstring& url,
                             const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                             int timeout_seconds) const {
    return RequestInternal(*this, L"GET", url, headers, std::string(), std::wstring(), timeout_seconds, nullptr);
}

HttpResponse HttpClient::Head(const std::wstring& url,
                              const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                              int timeout_seconds) const {
    return RequestInternal(*this, L"HEAD", url, headers, std::string(), std::wstring(),
                           timeout_seconds, nullptr);
}

HttpResponse HttpClient::Post(const std::wstring& url,
                              const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                              const std::string& body, const std::wstring& content_type,
                              int timeout_seconds) const {
    return RequestInternal(*this, L"POST", url, headers, body, content_type, timeout_seconds, nullptr);
}

HttpResponse HttpClient::Patch(const std::wstring& url,
                               const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                               const std::string& body, const std::wstring& content_type,
                               int timeout_seconds) const {
    return RequestInternal(*this, L"PATCH", url, headers, body, content_type, timeout_seconds, nullptr);
}

HttpResponse HttpClient::GetStream(const std::wstring& url,
                                   const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                                   int timeout_seconds, const HttpDataSink& sink) const {
    return RequestInternal(*this, L"GET", url, headers, std::string(), std::wstring(), timeout_seconds, &sink);
}

// ===========================================================================
// 数据模型
// ===========================================================================
static std::wstring JsonString(const Json& value, const char* key, const std::wstring& def = L"") {
    const Json* item = value.find(key);
    return item ? item->as_wstring(def) : def;
}

static int64_t JsonInt(const Json& value, const char* key, int64_t def = 0) {
    const Json* item = value.find(key);
    return item ? item->as_int(def) : def;
}

static bool JsonBool(const Json& value, const char* key, bool def = false) {
    const Json* item = value.find(key);
    return item ? item->as_bool(def) : def;
}

std::wstring Asset::extension() const {
    std::wstring lowered = ToLower(name);
    if (EndsWithI(lowered, L".tar.gz")) return L".tar.gz";
    size_t dot = lowered.find_last_of(L'.');
    if (dot == std::wstring::npos) return std::wstring();
    return lowered.substr(dot);
}

std::wstring Asset::stem() const {
    std::wstring ext = extension();
    if (!ext.empty() && EndsWithI(name, ext)) {
        return name.substr(0, name.size() - ext.size());
    }
    return name;
}

std::string Asset::sha256() const {
    std::string text = ToLower(Trim(WideToUtf8(digest)));
    size_t colon = text.find(':');
    if (colon == std::string::npos) return std::string();
    if (text.substr(0, colon) != "sha256") return std::string();
    std::string value = Trim(text.substr(colon + 1));
    if (value.size() != 64) return std::string();
    for (char ch : value) {
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return std::string();
    }
    return value;
}

std::vector<std::wstring> Asset::download_candidates() const {
    std::vector<std::wstring> out;
    for (const std::wstring& candidate : {api_url, download_url}) {
        std::wstring value = Trim(candidate);
        if (value.empty()) continue;
        if (std::find(out.begin(), out.end(), value) == out.end()) out.push_back(value);
    }
    return out;
}

Json Asset::to_json() const {
    Json value = Json::MakeObject();
    value.set("id", Json(id));
    value.set("name", Json(WideToUtf8(name)));
    value.set("size", Json(size));
    value.set("content_type", Json(WideToUtf8(content_type)));
    value.set("download_url", Json(WideToUtf8(download_url)));
    value.set("state", Json(WideToUtf8(state)));
    value.set("created_at", Json(WideToUtf8(created_at)));
    value.set("updated_at", Json(WideToUtf8(updated_at)));
    value.set("digest", Json(WideToUtf8(digest)));
    value.set("download_count", Json(download_count));
    value.set("api_url", Json(WideToUtf8(api_url)));
    return value;
}

Asset Asset::from_json(const Json& value) {
    Asset asset;
    asset.id = JsonInt(value, "id");
    asset.name = JsonString(value, "name");
    asset.size = JsonInt(value, "size");
    asset.content_type = JsonString(value, "content_type");
    // GitHub API 用 browser_download_url / url；本项目缓存用 download_url / api_url。
    // 两种键都接受，否则从 API 直接解析时下载地址会为空。
    asset.download_url = JsonString(value, "browser_download_url");
    if (asset.download_url.empty()) asset.download_url = JsonString(value, "download_url");
    asset.state = JsonString(value, "state", L"uploaded");
    if (asset.state.empty()) asset.state = L"uploaded";
    asset.created_at = JsonString(value, "created_at");
    asset.updated_at = JsonString(value, "updated_at");
    asset.digest = JsonString(value, "digest");
    asset.download_count = JsonInt(value, "download_count");
    asset.api_url = JsonString(value, "url");
    if (asset.api_url.empty()) asset.api_url = JsonString(value, "api_url");
    return asset;
}

std::wstring Release::version_label() const { return tag_name.empty() ? name : tag_name; }

std::wstring Release::published_display() const {
    std::wstring text = Trim(published_at.empty() ? created_at : published_at);
    if (text.empty()) return std::wstring();
    return FormatIsoLocalShort(WideToUtf8(text));
}

std::wstring Release::sort_key() const {
    if (!published_at.empty()) return published_at;
    return created_at;
}

Json Release::to_json() const {
    Json value = Json::MakeObject();
    value.set("id", Json(id));
    value.set("tag_name", Json(WideToUtf8(tag_name)));
    value.set("name", Json(WideToUtf8(name)));
    value.set("published_at", Json(WideToUtf8(published_at)));
    value.set("created_at", Json(WideToUtf8(created_at)));
    value.set("body", Json(WideToUtf8(body)));
    value.set("prerelease", Json(prerelease));
    value.set("draft", Json(draft));
    value.set("html_url", Json(WideToUtf8(html_url)));
    Json assets_json = Json::MakeArray();
    for (const Asset& asset : assets) assets_json.push(asset.to_json());
    value.set("assets", std::move(assets_json));
    return value;
}

Release Release::from_json(const Json& value) {
    Release release;
    release.id = JsonInt(value, "id");
    release.tag_name = Trim(JsonString(value, "tag_name"));
    release.name = Trim(JsonString(value, "name"));
    if (release.name.empty()) release.name = release.tag_name;
    release.published_at = JsonString(value, "published_at");
    release.created_at = JsonString(value, "created_at");
    release.body = JsonString(value, "body");
    release.prerelease = JsonBool(value, "prerelease");
    release.draft = JsonBool(value, "draft");
    release.html_url = JsonString(value, "html_url");
    const Json* assets = value.find("assets");
    if (assets && assets->is_array()) {
        for (const Json& item : assets->items()) {
            if (item.is_object()) release.assets.push_back(Asset::from_json(item));
        }
    }
    return release;
}

// ===========================================================================
// GitHub 客户端
// ===========================================================================
static const int kRetryableStatus[] = {408, 425, 429, 500, 502, 503, 504, 522, 524};

std::wstring MaskProxy(const std::wstring& proxy) {
    std::wstring text = Trim(proxy);
    if (text.empty()) return L"（跟随系统）";
    if (IEquals(text, L"none") || IEquals(text, L"direct")) return text;
    size_t at = text.find(L'@');
    if (at != std::wstring::npos) {
        size_t scheme = text.find(L"://");
        std::wstring prefix = scheme == std::wstring::npos ? L"" : text.substr(0, scheme + 3);
        std::wstring tail = text.substr(at);
        return prefix + L"***" + tail;
    }
    return text;
}

GitHubClient::GitHubClient(std::wstring owner, std::wstring repo, ProxyMode proxy_mode, std::wstring proxy,
                           int timeout_seconds, int connect_timeout_seconds, int retry_count, std::wstring token)
    : owner_(std::move(owner)),
      repo_(std::move(repo)),
      proxy_mode_(proxy_mode),
      proxy_(std::move(proxy)),
      timeout_seconds_(std::max(3, timeout_seconds)),
      connect_timeout_seconds_(std::max(3, connect_timeout_seconds)),
      retry_count_(std::max(0, retry_count)),
      token_(Trim(token)) {}

void GitHubClient::SleepBackoff(int attempt, const std::wstring& reason) {
    double delay = std::min(8.0, std::pow(2.0, attempt - 1));
    std::random_device rd;
    std::uniform_real_distribution<double> jitter(0.0, 0.4);
    delay += jitter(rd);
    LogFormat(LogLevel::Info, L"网络请求失败（%ls），%.1f 秒后重试（第 %d 次重试）", reason.c_str(), delay, attempt);
    std::this_thread::sleep_for(std::chrono::milliseconds((int)(delay * 1000)));
}

void GitHubClient::CaptureRateLimit(const HttpResponse& response) {
    std::wstring remaining = response.header(L"x-ratelimit-remaining");
    std::wstring reset = response.header(L"x-ratelimit-reset");
    if (!remaining.empty()) {
        rate_limit_remaining_ = remaining;
        rate_limit_reset_ = reset;
        LogFormat(LogLevel::Debug, L"GitHub API 剩余配额：%ls", remaining.c_str());
    }
}

Json GitHubClient::RequestJson(const std::wstring& url, const std::wstring& description) {
    std::vector<std::pair<std::wstring, std::wstring>> headers = {
        {L"User-Agent", L"WarThunderChineseModUpdater/" + Utf8ToWide(kVersion) + L" (+https://github.com/1095368180)"},
        {L"Accept", L"application/vnd.github+json"},
        {L"X-GitHub-Api-Version", L"2022-11-28"},
        {L"Accept-Encoding", L"identity"},
    };
    if (!token_.empty()) headers.push_back({L"Authorization", L"Bearer " + token_});

    HttpClient client(proxy_mode_, proxy_, timeout_seconds_, connect_timeout_seconds_);
    int attempts = retry_count_ + 1;
    Error last_error(L"网络请求失败。", "NETWORK");

    for (int attempt = 1; attempt <= attempts; ++attempt) {
        try {
            auto started = std::chrono::steady_clock::now();
            HttpResponse response = client.Get(url, headers, timeout_seconds_);
            CaptureRateLimit(response);
            double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            LogFormat(LogLevel::Debug, L"GET %ls -> HTTP %d，%.2fs，%zu 字节（%ls）", url.c_str(), response.status,
                      elapsed, response.body.size(), description.c_str());

            if (response.status == 200) {
                std::string text(response.body.begin(), response.body.end());
                std::string parse_error;
                Json payload = Json::parse(text, &parse_error);
                if (!parse_error.empty()) {
                    throw MakeError(L"GitHub 返回的内容无法解析，可能是网络被拦截。", "API_RESPONSE",
                                    L"请稍后重试。",
                                    "json parse failed: " + parse_error + "; head=" + text.substr(0, 120));
                }
                return payload;
            }

            bool retryable = std::find(std::begin(kRetryableStatus), std::end(kRetryableStatus), response.status) !=
                             std::end(kRetryableStatus);
            if (retryable && attempt < attempts) {
                last_error = MakeError(L"GitHub 服务器暂时不可用。", "NETWORK", L"",
                                       "HTTP " + std::to_string(response.status));
                SleepBackoff(attempt, L"HTTP " + std::to_wstring(response.status));
                continue;
            }
            if (response.status == 404) {
                throw MakeError(L"找不到 GitHub 仓库 " + owner_ + L"/" + repo_ + L"。", "REPO_NOT_FOUND",
                                L"请确认仓库地址正确且仓库为公开状态。",
                                "HTTP 404 " + WideToUtf8(url));
            }
            if (response.status == 403) {
                std::wstring remaining = response.header(L"x-ratelimit-remaining");
                if (Trim(remaining) == L"0") {
                    throw MakeError(L"GitHub 接口调用次数已达到上限。", "API_RATE_LIMIT",
                                    L"GitHub 接口调用次数已用完，请稍后重试。", "HTTP 403 rate limit");
                }
                throw MakeError(L"GitHub 拒绝了本次请求（403），可能是访问过于频繁或网络被限制。", "NETWORK",
                                L"请稍后重试。", "HTTP 403");
            }
            if (response.status == 429) {
                throw MakeError(L"请求过于频繁，已被 GitHub 限流。", "API_RATE_LIMIT", L"请稍后重试。", "HTTP 429");
            }
            if (response.status >= 500) {
                throw MakeError(L"GitHub 服务器暂时不可用（HTTP " + std::to_wstring(response.status) + L"）。",
                                "NETWORK", L"请稍后重试。", "HTTP " + std::to_string(response.status));
            }
            throw MakeError(L"GitHub 返回了错误状态（HTTP " + std::to_wstring(response.status) + L"）。", "NETWORK",
                            L"请稍后重试。", "HTTP " + std::to_string(response.status));
        } catch (const Error& error) {
            last_error = error;
            bool retryable = error.code == "NETWORK" || error.code == "NET_TIMEOUT" || error.code == "NET_DNS" ||
                             error.code == "NET_RESET";
            if (retryable && attempt < attempts) {
                SleepBackoff(attempt, Utf8ToWide(error.code));
                continue;
            }
            throw;
        }
    }
    throw last_error;
}

std::vector<Release> GitHubClient::ListReleases(int per_page) {
    per_page = std::max(1, std::min(100, per_page));
    std::wstring url = L"https://api.github.com/repos/" + owner_ + L"/" + repo_ +
                       L"/releases?per_page=" + std::to_wstring(per_page);
    Json payload = RequestJson(url, owner_ + L"/" + repo_ + L" release 列表");
    if (!payload.is_array()) {
        throw MakeError(L"GitHub 返回的数据格式不正确。", "API_RESPONSE", L"请稍后重试。",
                        "expected array, got " + std::to_string((int)payload.type()));
    }
    std::vector<Release> releases;
    for (const Json& item : payload.items()) {
        if (item.is_object()) releases.push_back(Release::from_json(item));
    }
    return releases;
}

Release GitHubClient::GetLatestRelease() {
    std::wstring url = L"https://api.github.com/repos/" + owner_ + L"/" + repo_ + L"/releases/latest";
    Json payload = RequestJson(url, L"latest release");
    if (!payload.is_object()) {
        throw MakeError(L"GitHub 返回的数据格式不正确。", "API_RESPONSE", L"请稍后重试。", "expected object");
    }
    return Release::from_json(payload);
}

Release GitHubClient::GetReleaseByTag(const std::wstring& tag) {
    if (Trim(tag).empty()) {
        throw MakeError(L"Release Tag 不能为空。", "API_INPUT");
    }
    const std::wstring encoded = [&] {
        static const wchar_t* hex = L"0123456789ABCDEF";
        std::wstring out;
        for (unsigned char ch : WideToUtf8(tag)) {
            if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
                out.push_back((wchar_t)ch);
            } else {
                out.push_back(L'%');
                out.push_back(hex[ch >> 4]);
                out.push_back(hex[ch & 15]);
            }
        }
        return out;
    }();
    const std::wstring url = L"https://api.github.com/repos/" + owner_ + L"/" + repo_ +
                             L"/releases/tags/" + encoded;
    Json payload = RequestJson(url, L"release by tag " + tag);
    if (!payload.is_object()) {
        throw MakeError(L"GitHub 返回的 Release 格式不正确。", "API_RESPONSE",
                        L"请检查 Release Tag。", "expected object");
    }
    Release release = Release::from_json(payload);
    if (release.tag_name != tag) {
        throw MakeError(L"GitHub 返回的 Release Tag 与请求不一致。", "API_RELEASE_TAG");
    }
    return release;
}

std::pair<bool, std::wstring> GitHubClient::Probe() {
    auto started = std::chrono::steady_clock::now();
    try {
        std::vector<Release> releases = ListReleases(1);
        double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        wchar_t buffer[256];
        swprintf(buffer, 256, L"连接正常（%.1f 秒，取到 %zu 条 Release 记录）", elapsed, releases.size());
        return {true, buffer};
    } catch (const Error& error) {
        std::wstring text = error.message;
        if (!error.advice.empty()) text += L"（" + error.advice + L"）";
        return {false, text};
    }
}

// ===========================================================================
// Release / Asset 选择
// ===========================================================================
std::wstring NormalizeVersion(const std::wstring& value) {
    std::wstring text = Trim(value);
    auto strip_quotes = [](std::wstring& input) {
        while (!input.empty() && (input.front() == L'"' || input.front() == L'\'')) input.erase(input.begin());
        while (!input.empty() && (input.back() == L'"' || input.back() == L'\'')) input.pop_back();
    };
    strip_quotes(text);
    return ToLower(Trim(text));
}

bool IsSameVersion(const std::wstring& local, const std::wstring& remote) {
    std::wstring left = NormalizeVersion(local);
    std::wstring right = NormalizeVersion(remote);
    if (left.empty() || right.empty()) return false;
    return left == right;
}

Release SelectLatestRelease(const std::vector<Release>& releases, bool allow_prerelease) {
    if (releases.empty()) {
        throw MakeError(L"仓库中没有任何 Release。", "NO_RELEASE",
                        L"请稍后重试，或到项目主页确认是否已发布正式版本。", "releases list empty");
    }
    std::vector<Release> stable;
    for (const Release& release : releases) {
        if (!release.draft && !release.prerelease) stable.push_back(release);
    }
    std::vector<Release> pool = stable;
    if (pool.empty() && allow_prerelease) {
        for (const Release& release : releases) {
            if (!release.draft) pool.push_back(release);
        }
        if (!pool.empty()) LogMessage(LogLevel::Warning, L"没有正式版本，按配置改用测试版（prerelease）");
    }
    if (pool.empty()) {
        int drafts = 0;
        int prerel = 0;
        for (const Release& release : releases) {
            if (release.draft) ++drafts;
            if (release.prerelease) ++prerel;
        }
        throw MakeError(L"仓库中目前没有可用的正式版本。", "NO_RELEASE",
                        L"请稍后重试；若长期如此请向 Mod 作者反馈。",
                        "total=" + std::to_string(releases.size()) + " draft=" + std::to_string(drafts) +
                            " prerelease=" + std::to_string(prerel));
    }

    Release latest = pool.front();
    for (const Release& release : pool) {
        if (release.sort_key() > latest.sort_key()) latest = release;
    }
    LogFormat(LogLevel::Info, L"筛选结果：共 %zu 个 Release，其中正式版 %zu 个，选定 %ls（发布于 %ls）",
              releases.size(), stable.size(), latest.version_label().c_str(),
              (latest.published_display().empty() ? L"未知时间" : latest.published_display().c_str()));
    return latest;
}

namespace {

bool IsSpaceW(wchar_t ch) {
    return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' || ch == L'\f' || ch == L'\v';
}

std::wstring StripSeparators(const std::wstring& value) {
    std::wstring out;
    for (wchar_t ch : ToLower(value)) {
        if (ch == L'.' || ch == L'_' || ch == L'-' || IsSpaceW(ch)) continue;
        out.push_back(ch);
    }
    return out;
}

bool IsUsable(const Asset& asset) {
    if (Trim(asset.name).empty()) return false;
    if (!IEquals(Trim(asset.state), L"uploaded")) return false;
    if (asset.size <= 0) return false;
    if (Trim(asset.download_url).empty()) return false;
    return true;
}

Json ValueOrNull(const Json& value, const char* key) {
    const Json* item = value.find(key);
    return item ? *item : Json();
}

}  // namespace

std::wstring SelectionResult::summary() const {
    std::wstring text = L"已选定安装包：" + asset.name + L"（" + std::to_wstring(asset.size) + L" 字节）；选择依据：" +
                        reason;
    if (candidates.size() > 1) {
        text += L"；其它候选：";
        bool first = true;
        for (const Asset& candidate : candidates) {
            if (IEquals(candidate.name, asset.name)) continue;
            if (!first) text += L"、";
            first = false;
            text += candidate.name + L"(" + std::to_wstring(candidate.size) + L")";
        }
    }
    if (!rejected.empty()) {
        text += L"；已排除：";
        for (size_t i = 0; i < rejected.size(); ++i) {
            if (i) text += L"；";
            text += rejected[i].first + L"（" + rejected[i].second + L"）";
        }
    }
    return text;
}

SelectionResult SelectModAssetDetailed(const Release& release) {
    std::wstring label = release.version_label().empty() ? L"（无 tag）" : release.version_label();
    if (release.assets.empty()) {
        throw MakeError(L"版本 " + label + L" 中没有任何可下载的文件。", "ASSET_SELECTION",
                        L"这通常是 Mod 作者上传失败，请稍后重试或向作者反馈。", "assets empty");
    }

    static const std::vector<std::wstring> kSourceNames = {
        L"source code", L"sourcecode", L"source code zip", L"source code tar gz",
        L"source",      L"src",        L"sources",
    };
    static const std::vector<std::wstring> kExcludedExtensions = {
        L".tar", L".gz", L".tgz", L".tar.gz", L".bz2", L".tbz2", L".xz", L".txz", L".7z", L".rar", L".exe", L".msi",
    };
    static const std::vector<std::wstring> kNonZipTypes = {
        L"application/x-tar", L"application/gzip", L"application/x-gzip", L"application/x-bzip2",
        L"application/x-7z-compressed", L"application/x-rar-compressed", L"application/x-msdownload",
    };
    static const std::vector<std::wstring> kZipTypes = {
        L"application/zip", L"application/x-zip", L"application/x-zip-compressed",
        L"application/zip-compressed", L"multipart/x-zip", L"application/octet-stream", L"",
    };
    static const std::vector<std::wstring> kSourceMarkers = {L"/archive/", L"/zipball", L"/tarball",
                                                             L"/archive/refs/"};

    std::vector<std::pair<std::wstring, std::wstring>> rejected;
    std::vector<Asset> candidates;

    for (const Asset& asset : release.assets) {
        if (!IsUsable(asset)) {
            rejected.push_back({asset.name.empty() ? L"（无名文件）" : asset.name,
                                L"附件不可用（未上传完成或大小为 0）"});
            continue;
        }

        bool is_source = false;
        std::wstring source_reason;
        std::wstring lower_name = ToLower(Trim(asset.name));
        std::wstring stem = ToLower(Trim(asset.stem()));
        std::wstring collapsed;
        {
            bool prev_space = false;
            for (wchar_t ch : stem) {
                if (IsSpaceW(ch)) {
                    if (!prev_space) collapsed.push_back(L' ');
                    prev_space = true;
                } else {
                    collapsed.push_back(ch);
                    prev_space = false;
                }
            }
            collapsed = Trim(collapsed);
        }
        for (const std::wstring& name : kSourceNames) {
            if (collapsed == name) {
                is_source = true;
                source_reason = L"文件名 '" + asset.name + L"' 是 GitHub 自动生成的源码包";
                break;
            }
        }
        if (!is_source) {
            std::wstring stripped_stem = StripSeparators(stem);
            for (const std::wstring& name : kSourceNames) {
                if (stripped_stem == StripSeparators(name)) {
                    is_source = true;
                    source_reason = L"文件名 '" + asset.name + L"' 变体形式属于源码包";
                    break;
                }
            }
        }
        if (!is_source) {
            std::string regex_text = WideToUtf8(stem);
            if (std::regex_search(regex_text, std::regex("^(source|src)[-_ ]?code\\b", std::regex::icase))) {
                is_source = true;
                source_reason = L"文件名 '" + asset.name + L"' 匹配源码包命名规则";
            }
        }
        std::wstring content_type = ToLower(Trim(asset.content_type));
        if (!is_source) {
            for (const std::wstring& type : kNonZipTypes) {
                if (content_type == type) {
                    is_source = true;
                    source_reason = L"content_type '" + asset.content_type + L"' 不是 ZIP";
                    break;
                }
            }
        }
        std::wstring extension = asset.extension();
        if (!is_source) {
            for (const std::wstring& blocked : kExcludedExtensions) {
                if (extension == blocked) {
                    is_source = true;
                    source_reason = L"扩展名 '" + extension + L"' 不是 ZIP";
                    break;
                }
            }
        }
        if (!is_source) {
            std::wstring url = ToLower(asset.download_url);
            for (const std::wstring& marker : kSourceMarkers) {
                if (url.find(marker) != std::wstring::npos) {
                    is_source = true;
                    source_reason = L"下载地址包含 " + marker + L"，属于自动生成归档";
                    break;
                }
            }
        }
        if (!is_source && (lower_name == L"source code (zip)" || lower_name == L"source code (tar.gz)")) {
            is_source = true;
            source_reason = L"文件名 '" + asset.name + L"' 是 GitHub 界面上的源码包条目";
        }
        if (is_source) {
            rejected.push_back({asset.name, source_reason});
            continue;
        }

        bool is_zip = extension == L".zip";
        std::wstring zip_reason;
        if (!is_zip) {
            zip_reason = L"扩展名 '" + (extension.empty() ? L"（无）" : extension) + L"' 不是 .zip";
        } else if (!content_type.empty()) {
            bool allowed = false;
            for (const std::wstring& type : kZipTypes) {
                if (!type.empty() && content_type == type) {
                    allowed = true;
                    break;
                }
            }
            if (!allowed) {
                is_zip = false;
                zip_reason = L"content_type '" + asset.content_type + L"' 不被视为 ZIP";
            }
        }
        if (!is_zip) {
            rejected.push_back({asset.name, zip_reason});
            continue;
        }
        candidates.push_back(asset);
    }

    if (candidates.empty()) {
        std::wstring visible;
        for (const Asset& asset : release.assets) {
            if (!visible.empty()) visible += L"、";
            visible += asset.name.empty() ? L"（无名文件）" : asset.name;
        }
        throw MakeError(L"版本 " + label + L" 中找不到 Mod 安装包（ZIP 文件）。", "ASSET_NOT_FOUND",
                        L"可能是作者更改了打包方式，请稍后重试或向作者反馈。",
                        "release=" + WideToUtf8(label) + " assets=" + WideToUtf8(visible));
    }

    std::wstring tag = Trim(release.tag_name);
    std::wstring tag_key = StripSeparators(tag);
    SelectionResult result;
    result.candidates = candidates;

    bool chosen = false;
    if (!tag.empty()) {
        for (const Asset& asset : candidates) {
            if (IEquals(Trim(asset.stem()), tag)) {
                result.asset = asset;
                result.reason = L"文件名与 Release 版本号一致（" + tag + L"）";
                chosen = true;
                break;
            }
        }
    }
    if (!chosen && !tag_key.empty()) {
        for (const Asset& asset : candidates) {
            if (StripSeparators(asset.stem()) == tag_key) {
                result.asset = asset;
                result.reason = L"文件名与版本号在忽略 . _ - 后一致（" + tag + L" ↔ " + asset.name + L"）";
                chosen = true;
                break;
            }
        }
    }
    if (!chosen && !tag.empty()) {
        std::wstring tag_lower = ToLower(tag);
        for (const Asset& asset : candidates) {
            std::wstring stem_lower = ToLower(Trim(asset.stem()));
            if (StartsWithI(stem_lower, tag_lower) || StartsWithI(tag_lower, stem_lower)) {
                result.asset = asset;
                result.reason = L"文件名与版本号互为前缀（" + tag + L" ↔ " + asset.name + L"）";
                chosen = true;
                break;
            }
        }
    }
    if (!chosen) {
        Asset largest = candidates.front();
        for (const Asset& asset : candidates) {
            if (asset.size > largest.size) largest = asset;
        }
        result.asset = largest;
        result.reason = L"无法与版本号匹配，按体积兜底选择最大的 ZIP（" + largest.name + L"，" +
                        std::to_wstring(largest.size) + L" 字节）";
        LogFormat(LogLevel::Warning, L"未能按版本号匹配安装包，已按体积选择 %ls", largest.name.c_str());
    }
    result.rejected = std::move(rejected);
    LogFormat(LogLevel::Info, L"Mod 安装包选择完成：%ls", result.asset.name.c_str());
    LogFormat(LogLevel::Debug, L"选择详情：%ls", result.summary().c_str());
    return result;
}

// ===========================================================================
// 缓存
// ===========================================================================
std::wstring ReleaseCachePath(const std::wstring& owner, const std::wstring& repo) {
    std::wstring dir = JoinPath(TempRoot(), L"cache");
    return JoinPath(dir, L"release-" + owner + L"-" + repo + L".json");
}

void SaveCachedRelease(const Release& release, const std::wstring& owner, const std::wstring& repo) {
    try {
        std::wstring path = ReleaseCachePath(owner, repo);
        EnsureDir(JoinPath(TempRoot(), L"cache"));
        WriteFileUtf8Atomic(path, release.to_json().dump(true));
    } catch (...) {
        // 缓存失败不影响主流程
    }
}

bool LoadCachedRelease(const std::wstring& owner, const std::wstring& repo, Release& out) {
    std::wstring path = ReleaseCachePath(owner, repo);
    if (!IsFile(path)) return false;
    std::string text;
    if (!ReadFileUtf8(path, text)) return false;
    std::string error;
    Json value = Json::parse(text, &error);
    if (!error.empty() || !value.is_object()) return false;
    out = Release::from_json(value);
    return true;
}

}  // namespace wtu
