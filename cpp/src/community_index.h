#pragma once

#include "common.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace wtu {

// P2.10 read-only Community index prototype.
// This module does not download, install, publish, or alter the updater.
struct CommunityIndexVersion {
    std::wstring translation_version;
    std::wstring channel;
    std::wstring game_version;
    std::wstring description;
    std::wstring changelog;
    std::wstring release_tag;
    std::wstring asset_name;
    std::string asset_sha256;
    uint64_t asset_size = 0;
    std::wstring reviewed_head_sha;
    std::wstring published_at;
    std::wstring status;
};

struct CommunityIndexProject {
    std::wstring project_id;
    std::wstring project_name;
    std::wstring status;
    std::vector<CommunityIndexVersion> versions;
};

struct CommunityIndexAuthor {
    std::wstring author_id;
    int64_t github_user_id = 0;
    std::wstring github_login;
    std::wstring display_name;
    std::vector<CommunityIndexProject> projects;
};

class CommunityIndex {
public:
    // Throws Error on malformed index.
    static CommunityIndex Load(const std::wstring& root);

    // Client entry point for the signed single-file index. Verifies the exact
    // CommunityIndex.json bytes against the detached Ed25519 signature before
    // parsing; throws Error on any verification/parse failure.
    static CommunityIndex LoadSigned(const std::wstring& index_path,
                                     const std::wstring& signature_path,
                                     const std::string& public_key_hex);

    uint64_t index_version() const { return index_version_; }
    const std::vector<CommunityIndexAuthor>& authors() const { return authors_; }

    // Exact match only; no latest/channel/author fallback.
    std::optional<CommunityIndexVersion> Resolve(const std::wstring& author_id,
                                                 const std::wstring& project_id,
                                                 const std::wstring& channel,
                                                 const std::wstring& translation_version,
                                                 std::wstring* error = nullptr) const;

private:
    uint64_t index_version_ = 0;
    std::vector<CommunityIndexAuthor> authors_;
};

}  // namespace wtu
