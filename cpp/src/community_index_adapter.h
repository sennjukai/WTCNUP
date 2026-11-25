#pragma once

#include "community_index.h"

#include <map>
#include <string>

namespace wtu {

struct CommunityInstallCandidate {
    CommunityIndexVersion version;
    std::wstring installed_key;
    std::wstring legacy_key;
    std::wstring installed_version;
    bool needs_install = false;
};

// Exact install decision for the C++ side; no latest/channel/author fallback.
class CommunityIndexAdapter {
public:
    static CommunityInstallCandidate ResolveInstall(
        const CommunityIndex& index, const std::wstring& author_id,
        const std::wstring& project_id, const std::wstring& channel,
        const std::wstring& translation_version,
        const std::map<std::wstring, std::wstring>& installed_versions,
        std::wstring* error = nullptr);

    static std::wstring InstalledKey(const std::wstring& author_id,
                                     const std::wstring& project_id,
                                     const std::wstring& channel);

    // Verify local asset bytes against index size/SHA-256.
    static bool VerifyAsset(const std::wstring& path, const CommunityIndexVersion& version,
                            std::wstring* error = nullptr);
};

}  // namespace wtu
