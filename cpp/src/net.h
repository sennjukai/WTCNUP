// 网络层：WinHTTP 封装 + GitHub REST 客户端 + Release/Asset 选择规则。
#pragma once

#include "common.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace wtu {

// ---------------------------------------------------------------------------
// HTTP
// ---------------------------------------------------------------------------
enum class ProxyMode { System, Direct, Explicit };

struct HttpResponse {
    int status = 0;
    std::map<std::wstring, std::wstring> headers;  // 键均为小写
    std::vector<uint8_t> body;

    std::wstring header(const std::wstring& name) const;
};

// 数据回调：返回 false 表示中止接收（用于取消）
using HttpDataSink = std::function<bool(const uint8_t* data, size_t size)>;

class HttpClient {
public:
    HttpClient(ProxyMode proxy_mode, std::wstring proxy, int timeout_seconds, int connect_timeout_seconds,
               bool follow_redirects = true);
    bool follow_redirects() const { return follow_redirects_; }

    HttpResponse Get(const std::wstring& url,
                     const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                     int timeout_seconds) const;
    HttpResponse Head(const std::wstring& url,
                      const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                      int timeout_seconds) const;

    // 写请求（社区投稿模块使用；原有 GET 接口保持不变）
    HttpResponse Post(const std::wstring& url,
                      const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                      const std::string& body, const std::wstring& content_type,
                      int timeout_seconds) const;
    HttpResponse Patch(const std::wstring& url,
                       const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                       const std::string& body, const std::wstring& content_type,
                       int timeout_seconds) const;

    // 流式读取：每收到一块数据调用 sink；返回状态码与响应头（body 为空）
    HttpResponse GetStream(const std::wstring& url,
                           const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                           int timeout_seconds, const HttpDataSink& sink) const;

    void* OpenSession() const;

private:
    ProxyMode proxy_mode_;
    std::wstring proxy_;
    int timeout_seconds_;
    int connect_timeout_seconds_;
    bool follow_redirects_;
};

Error MapWinHttpError(DWORD code, const std::wstring& phase);

// ---------------------------------------------------------------------------
// GitHub 数据模型
// ---------------------------------------------------------------------------
struct Asset {
    int64_t id = 0;
    std::wstring name;
    int64_t size = 0;
    std::wstring content_type;
    std::wstring download_url;
    std::wstring state = L"uploaded";
    std::wstring created_at;
    std::wstring updated_at;
    std::wstring digest;
    int64_t download_count = 0;
    std::wstring api_url;

    std::wstring extension() const;  // 小写，含点
    std::wstring stem() const;
    std::string sha256() const;  // 从 digest 解析
    std::vector<std::wstring> download_candidates() const;
    Json to_json() const;
    static Asset from_json(const Json& value);
};

struct Release {
    int64_t id = 0;
    std::wstring tag_name;
    std::wstring name;
    std::wstring published_at;
    std::wstring created_at;
    std::wstring body;
    bool prerelease = false;
    bool draft = false;
    std::wstring html_url;
    std::vector<Asset> assets;

    std::wstring version_label() const;
    std::wstring published_display() const;
    std::wstring sort_key() const;
    Json to_json() const;
    static Release from_json(const Json& value);
};

// ---------------------------------------------------------------------------
// GitHub 客户端
// ---------------------------------------------------------------------------
class GitHubClient {
public:
    GitHubClient(std::wstring owner, std::wstring repo, ProxyMode proxy_mode, std::wstring proxy,
                 int timeout_seconds, int connect_timeout_seconds, int retry_count, std::wstring token);

    std::vector<Release> ListReleases(int per_page = 30);
    Release GetLatestRelease();
    // Exact tag lookup; never falls back to latest/list ordering.
    Release GetReleaseByTag(const std::wstring& tag);
    std::pair<bool, std::wstring> Probe();

    std::wstring rate_limit_remaining() const { return rate_limit_remaining_; }
    std::wstring rate_limit_reset() const { return rate_limit_reset_; }

private:
    Json RequestJson(const std::wstring& url, const std::wstring& description);
    void CaptureRateLimit(const HttpResponse& response);
    void SleepBackoff(int attempt, const std::wstring& reason);

    std::wstring owner_;
    std::wstring repo_;
    ProxyMode proxy_mode_;
    std::wstring proxy_;
    int timeout_seconds_;
    int connect_timeout_seconds_;
    int retry_count_;
    std::wstring token_;
    std::wstring rate_limit_remaining_;
    std::wstring rate_limit_reset_;
};

std::wstring MaskProxy(const std::wstring& proxy);

// ---------------------------------------------------------------------------
// Release / Asset 选择
// ---------------------------------------------------------------------------
std::wstring NormalizeVersion(const std::wstring& value);
bool IsSameVersion(const std::wstring& local, const std::wstring& remote);

Release SelectLatestRelease(const std::vector<Release>& releases, bool allow_prerelease);

struct SelectionResult {
    Asset asset;
    std::wstring reason;
    std::vector<Asset> candidates;
    std::vector<std::pair<std::wstring, std::wstring>> rejected;
    std::wstring summary() const;
};

SelectionResult SelectModAssetDetailed(const Release& release);

// ---------------------------------------------------------------------------
// 缓存（检查阶段 -> 下载阶段 / 离线兜底）
// ---------------------------------------------------------------------------
std::wstring ReleaseCachePath(const std::wstring& owner, const std::wstring& repo);
void SaveCachedRelease(const Release& release, const std::wstring& owner, const std::wstring& repo);
bool LoadCachedRelease(const std::wstring& owner, const std::wstring& repo, Release& out);

}  // namespace wtu
