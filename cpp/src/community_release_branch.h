#pragma once

#include "net.h"

#include <cstdint>
#include <string>
#include <vector>

namespace wtu::publisher {

struct ReleaseBranchConfig {
    std::wstring api_base = L"https://api.github.com";
    std::wstring owner;
    std::wstring repo;
    std::wstring branch = L"approved-packages";
    std::wstring token;
    ProxyMode proxy_mode = ProxyMode::System;
    std::wstring proxy;
    int timeout_seconds = 60;
    int connect_timeout_seconds = 15;
};

struct ReleaseBranchFile {
    std::string path;
    std::string bytes;
};

// TP-G: fast-forward-only update of approved-packages. The caller supplies the
// exact expected head; any concurrent change is a conflict, never a force-push.
class ReleaseBranchUpdater {
public:
    explicit ReleaseBranchUpdater(ReleaseBranchConfig config);

    bool UpdateFiles(const std::vector<ReleaseBranchFile>& files,
                     const std::string& expected_head_sha,
                     const std::string& commit_message,
                     std::string* new_head_sha,
                     std::string* error = nullptr);

    bool GetHead(std::string* head_sha, std::string* error = nullptr);

private:
    std::wstring ApiUrl(const std::wstring& path) const;
    HttpResponse Request(const std::wstring& method, const std::wstring& url,
                         const std::string& body, const std::wstring& content_type,
                         std::string* error);
    ReleaseBranchConfig config_;
    HttpClient http_;
};

}  // namespace wtu::publisher
