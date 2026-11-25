#pragma once

#include "community_index_adapter.h"
#include "community_installed_state.h"
#include "system.h"

namespace wtu {

// P2.19 in-memory Config <-> Community installed key bridge.
// Does not change Config JSON/UI/updater behavior.
class CommunityConfigBridge {
public:
    static void ToState(const Config& config, CommunityInstalledState& state);
    static bool FindCommunity(const Config& config, const std::wstring& author_id,
                              const std::wstring& project_id, const std::wstring& channel,
                              InstalledVersionRecord& out);
    static void CommitCommunity(Config& config, const CommunityInstallCandidate& candidate,
                                const std::wstring& installed_at);
    static std::wstring CommunityKey(const std::wstring& author_id,
                                     const std::wstring& project_id,
                                     const std::wstring& channel);
};

}  // namespace wtu
