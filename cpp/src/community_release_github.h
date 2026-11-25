#pragma once

#include "net.h"

#include <cstdint>
#include <string>
#include <vector>

namespace wtu::publisher {

struct GitHubReleaseConfig {
    std::wstring api_base = L"https://api.github.com";
    std::wstring owner;
    std::wstring repo;
    std::wstring token;
    ProxyMode proxy_mode = ProxyMode::System;
    std::wstring proxy;
    int timeout_seconds = 60;
    int connect_timeout_seconds = 15;
};

struct GitHubReleaseAsset {
    int64_t id = 0;
    std::wstring name;
    uint64_t size = 0;
    std::wstring digest;  // optional "sha256:<hex>"
};

struct GitHubReleaseInfo {
    int64_t id = 0;
    std::wstring tag;
    std::wstring html_url;
    std::wstring upload_url;
    std::vector<GitHubReleaseAsset> assets;
};

// TP-D: exact, idempotent GitHub Release asset publication.
// The caller supplies the already-reviewed ZIP bytes; this class never
// recompresses or executes submission content.
class GitHubReleasePublisher {
public:
    explicit GitHubReleasePublisher(GitHubReleaseConfig config);

    bool EnsureRelease(const std::wstring& tag, const std::wstring& name,
                       const std::wstring& body, GitHubReleaseInfo* release,
                       std::string* error = nullptr);
    bool PublishAsset(const std::wstring& tag, const std::wstring& asset_name,
                      const std::string& package_bytes, const std::string& expected_sha256,
                      GitHubReleaseInfo* release, std::string* error = nullptr);

private:
    bool FindRelease(const std::wstring& tag, GitHubReleaseInfo* release,
                     bool* found, std::string* error);
    bool RefreshAssets(GitHubReleaseInfo* release, std::string* error);
    HttpResponse Request(const std::wstring& method, const std::wstring& url,
                         const std::string& body, const std::wstring& content_type,
                         std::string* error);
    std::wstring ApiUrl(const std::wstring& path) const;
    GitHubReleaseConfig config_;
    HttpClient http_;
};

}  // namespace wtu::publisher
