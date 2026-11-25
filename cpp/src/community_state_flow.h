#pragma once

#include "community_index_adapter.h"
#include "community_installed_state.h"

#include <string>

namespace wtu {

struct CommunityStateDecision {
    bool found = false;
    bool needs_install = false;
    std::wstring installed_key;
    std::wstring local_version;
    CommunityIndexVersion version;
};

// P2.18 local index + installed-state decision flow; no Config/UI/network.
class CommunityStateFlow {
public:
    static bool Evaluate(const std::wstring& index_root, const std::wstring& state_path,
                         const std::wstring& author_id, const std::wstring& project_id,
                         const std::wstring& channel, const std::wstring& translation_version,
                         CommunityStateDecision& out, std::wstring* error = nullptr);

    static bool Commit(const std::wstring& state_path,
                       const CommunityInstallCandidate& candidate,
                       const std::wstring& installed_at,
                       std::wstring* error = nullptr);
};

}  // namespace wtu
