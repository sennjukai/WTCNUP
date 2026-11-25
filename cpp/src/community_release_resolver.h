#pragma once

#include "community_index.h"
#include "net.h"

#include <string>

namespace wtu {

struct CommunityReleaseResolverConfig {
    std::wstring owner;
    std::wstring repo;
    ProxyMode proxy_mode = ProxyMode::System;
    std::wstring proxy;
    int timeout_seconds = 30;
    int connect_timeout_seconds = 10;
    int retry_count = 2;
    std::wstring token;  // optional; never copied into browser download URLs
};

struct CommunityResolvedAsset {
    Release release;
    Asset asset;
    CommunityIndexVersion expected;
};

class CommunityReleaseResolver {
public:
    explicit CommunityReleaseResolver(CommunityReleaseResolverConfig config);

    // Exact release_tag lookup, exact asset_name, size and optional digest.
    bool Resolve(const CommunityIndexVersion& version, CommunityResolvedAsset& out,
                 std::wstring* error = nullptr);

    // Pure matching helper, shared by tests and Resolve.
    static bool MatchAsset(const Release& release, const CommunityIndexVersion& version,
                           Asset* asset, std::wstring* error = nullptr);

private:
    CommunityReleaseResolverConfig config_;
};

}  // namespace wtu
