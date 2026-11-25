#include "community_index_document.h"

#include <iostream>
#include <string>

namespace {
int Fail(const std::string& message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}
wtu::publisher::PublishedVersionInput Record() {
    wtu::publisher::PublishedVersionInput input;
    input.author_id = "alice";
    input.github_user_id = 42;
    input.github_login = "alice";
    input.display_name = "Alice";
    input.project_id = "example";
    input.project_name = "Example";
    input.version.translation_version = "1.0.0";
    input.version.channel = "stable";
    input.version.game_version = "2.61.0.15";
    input.version.release_tag = "community-example-1.0.0-stable";
    input.version.asset_name = "example-1.0.0-stable.zip";
    input.version.asset_sha256 = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    input.version.asset_size = 1234;
    input.version.reviewed_head_sha = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    input.version.published_at = "2026-11-24T00:00:00Z";
    input.version.submission_uid = "550e8400-e29b-41d4-a716-446655440000";
    return input;
}
}  // namespace

int main() {
    using namespace wtu::publisher;
    const std::string empty =
        "{\"schema_version\":1,\"index_version\":0,\"generated_at\":\"2026-11-24T00:00:00Z\",\"authors\":[]}";
    CommunityIndexDocument document;
    std::string error;
    if (!ParseCommunityIndexDocument(empty, &document, &error)) return Fail(error);
    if (document.authors.size() != 0 || document.index_version != 0) return Fail("empty index");

    PublishedVersionInput input = Record();
    if (!MergePublishedVersion(&document, input, "2026-11-24T00:01:00Z", &error)) return Fail(error);
    if (document.index_version != 1 || document.authors.size() != 1 ||
        document.authors[0].projects.size() != 1 ||
        document.authors[0].projects[0].versions.size() != 1) {
        return Fail("first merge shape");
    }
    const std::string serialized = SerializeCommunityIndexDocument(document);
    CommunityIndexDocument roundtrip;
    if (!ParseCommunityIndexDocument(serialized, &roundtrip, &error)) return Fail(error);
    if (roundtrip.index_version != 1 || roundtrip.authors[0].github_login != "alice") {
        return Fail("roundtrip");
    }

    if (!MergePublishedVersion(&document, input, "2026-11-24T00:02:00Z", &error)) {
        return Fail("idempotent retry");
    }
    if (document.index_version != 1) return Fail("idempotent changed version");

    PublishedVersionInput other = input;
    other.author_id = "bob";
    other.github_user_id = 43;
    other.github_login = "bob";
    other.display_name = "Bob";
    other.project_id = "other";
    other.project_name = "Other";
    other.version.translation_version = "2.0.0";
    other.version.release_tag = "community-other-2.0.0-stable";
    other.version.asset_name = "other-2.0.0-stable.zip";
    other.version.submission_uid = "650e8400-e29b-41d4-a716-446655440001";
    if (!MergePublishedVersion(&document, other, "2026-11-24T00:03:00Z", &error)) return Fail(error);
    if (document.index_version != 2 || document.authors.size() != 2) return Fail("second merge");

    PublishedVersionInput conflict = other;
    conflict.version.asset_sha256 = "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc";
    if (MergePublishedVersion(&document, conflict, "2026-11-24T00:04:00Z", &error)) {
        return Fail("version conflict accepted");
    }
    std::cout << "PASS index empty/parse/merge/preserve/idempotent/conflict\n";
    return 0;
}
