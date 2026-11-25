#pragma once

#include "community_index.h"
#include "net.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace wtu {

struct CommunityIndexSnapshot {
    CommunityIndex index;
    bool from_cache = false;
    bool cache_stale = false;
    std::wstring source_base;
    std::wstring fetched_at;
    std::string index_sha256;
};

// Testable HTTPS fetch boundary. Production uses the existing WinHTTP wrapper.
using CommunityIndexFetch = std::function<HttpResponse(const std::wstring& url)>;

// Downloads the versioned Community index through a fixed, trusted HTTPS base
// URL and validates it with the existing CommunityIndex parser. It never calls
// GitHub's latest-release API and never sends an authentication token.
class CommunityIndexService {
public:
    CommunityIndexService(std::wstring base_url, std::wstring cache_root,
                          std::vector<std::wstring> allowed_hosts,
                          CommunityIndexFetch fetch = {},
                          int cache_ttl_seconds = 900, int max_attempts = 2,
                          std::string public_key_hex = {});

    // Uses fresh cache first; fetches if needed; falls back to stale cache on
    // network/validation failure.
    bool Load(CommunityIndexSnapshot& out, std::wstring* error = nullptr);
    // Forces a network fetch; on failure uses a valid cache when available.
    bool Refresh(CommunityIndexSnapshot& out, std::wstring* error = nullptr);

    static bool IsTrustedUrl(const std::wstring& url,
                             const std::vector<std::wstring>& allowed_hosts);

private:
    bool LoadCache(CommunityIndexSnapshot& out, bool require_fresh, std::wstring* error);
    bool FetchInto(CommunityIndexSnapshot& out, std::wstring* error);
    HttpResponse Fetch(const std::wstring& relative_path, std::wstring* error);
    std::wstring UrlFor(const std::wstring& relative_path) const;

    std::wstring base_url_;
    std::wstring cache_root_;
    std::vector<std::wstring> allowed_hosts_;
    CommunityIndexFetch fetch_;
    int cache_ttl_seconds_ = 900;
    int max_attempts_ = 2;
    std::string public_key_hex_;
};

}  // namespace wtu
