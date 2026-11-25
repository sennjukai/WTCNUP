#pragma once

#include "community_index.h"

#include <cstdint>
#include <string>

namespace wtu {

// Persisted current Community installation. Used by manual and automatic
// update paths so they follow the active localization instead of hard-coding
// the official repository.
struct CommunityCurrentState {
    std::wstring author_id;
    std::wstring author_name;
    std::wstring project_id;
    std::wstring project_name;
    std::wstring channel;
    std::wstring translation_version;
    std::wstring release_tag;
    std::wstring asset_name;
    std::string asset_sha256;
    uint64_t asset_size = 0;
};

std::wstring CommunityCurrentStatePath();
bool LoadCommunityCurrentState(CommunityCurrentState& out);
bool SaveCommunityCurrentState(const CommunityCurrentState& state);
// True only when the persisted state exists and the installed marker matches
// its author/version; an arbitrary marker must not switch update routing.
bool IsCommunityCurrentState(const std::wstring& game_path, CommunityCurrentState* out = nullptr);

}  // namespace wtu
