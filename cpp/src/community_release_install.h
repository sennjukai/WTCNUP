#pragma once

#include "community_index.h"
#include "community_release_resolver.h"
#include "update.h"

#include <string>

namespace wtu {

struct CommunityDownloadOptions {
    std::wstring owner = L"sennjukai";
    std::wstring repo = L"WTCNUP-Submissions-Test";
    ProxyMode proxy_mode = ProxyMode::System;
    std::wstring proxy;
    int timeout_seconds = 30;
    int connect_timeout_seconds = 10;
    int download_timeout_seconds = 300;
    int retry_count = 2;
};

struct CommunityDownloadResult {
    Workspace workspace;
    CommunityResolvedAsset resolved;
    ExtractReport extracted;
};

// Phase 3.3.6 download bridge. Exact tag/asset resolution, local size+SHA
// verification, then the existing safe ZIP extractor. No install side effect.
class CommunityReleaseDownloader {
public:
    bool DownloadAndExtract(const CommunityIndexVersion& version,
                            const CommunityDownloadOptions& options,
                            const DownloadProgress& progress,
                            const StatusCallback& status,
                            const CancelCallback& cancelled,
                            CommunityDownloadResult& out,
                            std::wstring* error = nullptr);
};

// Optional final step: hand the verified extracted tree to the existing
// installer. Callers must supply the game path and protected-path policy.
bool InstallCommunityPackage(const CommunityDownloadResult& package,
                             const std::wstring& game_path,
                             const std::wstring& author_id,
                             const std::wstring& author_name,
                             const ProtectedPathPolicy& policy,
                             const std::function<void(size_t, size_t, const std::wstring&)>& progress,
                             InstallReport* report,
                             std::wstring* error = nullptr,
                             std::wstring* rollback_root = nullptr);

}  // namespace wtu
