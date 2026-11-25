#pragma once

#include "community_submission_v2.h"

#include <cstdint>
#include <string>
#include <vector>

namespace wtu::publisher {

// TP-E: canonical single-file CommunityIndex.json model.
// The file is the release authority; unknown/partial records must not be
// silently dropped when a new publication is merged.

struct PublishedIndexVersion {
    std::string translation_version;
    std::string channel;
    std::string game_version;
    std::string description;
    std::string changelog;
    std::string release_tag;
    std::string asset_name;
    std::string asset_sha256;
    uint64_t asset_size = 0;
    std::string reviewed_head_sha;
    std::string published_at;
    std::string status = "published";
    std::string submission_uid;
};

struct IndexDocumentProject {
    std::string project_id;
    std::string project_name;
    std::string status = "active";
    std::vector<PublishedIndexVersion> versions;
};

struct IndexDocumentAuthor {
    std::string author_id;
    int64_t github_user_id = 0;
    std::string github_login;
    std::string display_name;
    std::vector<IndexDocumentProject> projects;
};

struct CommunityIndexDocument {
    int schema_version = 1;
    uint64_t index_version = 0;
    std::string generated_at;
    std::vector<IndexDocumentAuthor> authors;
};

struct PublishedVersionInput {
    std::string author_id;
    int64_t github_user_id = 0;
    std::string github_login;
    std::string display_name;
    std::string project_id;
    std::string project_name;
    PublishedIndexVersion version;
};

bool ParseCommunityIndexDocument(const std::string& text,
                                 CommunityIndexDocument* document,
                                 std::string* error = nullptr);
std::string SerializeCommunityIndexDocument(const CommunityIndexDocument& document);
bool MergePublishedVersion(CommunityIndexDocument* document,
                           const PublishedVersionInput& input,
                           const std::string& generated_at,
                           std::string* error = nullptr);

}  // namespace wtu::publisher
