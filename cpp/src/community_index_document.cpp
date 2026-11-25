#include "community_index_document.h"

#include "common.h"

#include <algorithm>
#include <set>
#include <string>

namespace wtu::publisher {
namespace {

bool Fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}

bool IsLowerHex(const std::string& value, size_t size) {
    if (value.size() != size) return false;
    for (char ch : value) {
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
    }
    return true;
}

bool IsId(const std::string& value) {
    if (value.empty() || value.size() > 64) return false;
    for (char ch : value) {
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-')) return false;
    }
    return value.front() != '-' && value.back() != '-';
}

std::string StringValue(const Json& object, const char* key, const char* fallback = "") {
    const Json* value = object.find(key);
    return value && value->is_string() ? value->as_string() : std::string(fallback);
}

int64_t IntValue(const Json& object, const char* key) {
    const Json* value = object.find(key);
    return value && value->is_number() ? value->as_int() : 0;
}

bool ParseVersion(const Json& json, PublishedIndexVersion* version, std::string* error) {
    if (!json.is_object()) return Fail(error, "version is not an object");
    version->translation_version = StringValue(json, "translation_version");
    version->channel = StringValue(json, "channel");
    version->game_version = StringValue(json, "game_version");
    version->description = StringValue(json, "description");
    version->changelog = StringValue(json, "changelog");
    version->release_tag = StringValue(json, "release_tag");
    version->asset_name = StringValue(json, "asset_name");
    version->asset_sha256 = StringValue(json, "asset_sha256");
    version->asset_size = (uint64_t)std::max<int64_t>(0, IntValue(json, "asset_size"));
    version->reviewed_head_sha = StringValue(json, "reviewed_head_sha");
    version->published_at = StringValue(json, "published_at");
    version->status = StringValue(json, "status");
    version->submission_uid = StringValue(json, "submission_uid");
    if (version->translation_version.empty() || version->game_version.empty() ||
        version->release_tag.empty() || version->asset_name.empty() ||
        !IsLowerHex(version->asset_sha256, 64) ||
        !IsLowerHex(version->reviewed_head_sha, 40) || version->asset_size == 0 ||
        (version->channel != "stable" && version->channel != "beta") ||
        (version->status != "published" && version->status != "withdrawn")) {
        return Fail(error, "invalid version record");
    }
    return true;
}

Json VersionJson(const PublishedIndexVersion& version) {
    Json json = Json::MakeObject();
    json.set("translation_version", Json(version.translation_version));
    json.set("channel", Json(version.channel));
    json.set("game_version", Json(version.game_version));
    if (!version.description.empty()) json.set("description", Json(version.description));
    if (!version.changelog.empty()) json.set("changelog", Json(version.changelog));
    json.set("release_tag", Json(version.release_tag));
    json.set("asset_name", Json(version.asset_name));
    json.set("asset_sha256", Json(version.asset_sha256));
    json.set("asset_size", Json((int64_t)version.asset_size));
    json.set("reviewed_head_sha", Json(version.reviewed_head_sha));
    json.set("published_at", Json(version.published_at));
    json.set("status", Json(version.status));
    if (!version.submission_uid.empty()) json.set("submission_uid", Json(version.submission_uid));
    return json;
}

bool SameVersion(const PublishedIndexVersion& a, const PublishedIndexVersion& b) {
    return a.translation_version == b.translation_version && a.channel == b.channel &&
           a.game_version == b.game_version && a.description == b.description &&
           a.changelog == b.changelog && a.release_tag == b.release_tag &&
           a.asset_name == b.asset_name && a.asset_sha256 == b.asset_sha256 &&
           a.asset_size == b.asset_size && a.reviewed_head_sha == b.reviewed_head_sha &&
           a.status == b.status && a.submission_uid == b.submission_uid;
}

}  // namespace

bool ParseCommunityIndexDocument(const std::string& text,
                                 CommunityIndexDocument* document,
                                 std::string* error) {
    if (!document) return Fail(error, "index document is null");
    std::string parse_error;
    Json root = Json::parse(text, &parse_error);
    if (!parse_error.empty() || !root.is_object()) return Fail(error, "invalid index JSON");
    document->schema_version = (int)IntValue(root, "schema_version");
    document->index_version = (uint64_t)std::max<int64_t>(0, IntValue(root, "index_version"));
    document->generated_at = StringValue(root, "generated_at");
    if (document->schema_version != 1) return Fail(error, "unsupported index schema_version");
    const Json* authors = root.find("authors");
    if (!authors || !authors->is_array()) return Fail(error, "authors must be an array");
    document->authors.clear();
    for (const Json& author_json : authors->items()) {
        IndexDocumentAuthor author;
        author.author_id = StringValue(author_json, "author_id");
        author.github_user_id = IntValue(author_json, "github_user_id");
        author.github_login = StringValue(author_json, "github_login");
        author.display_name = StringValue(author_json, "display_name");
        if (!IsId(author.author_id) || author.github_user_id <= 0 || author.github_login.empty() ||
            author.display_name.empty()) {
            return Fail(error, "invalid author record");
        }
        const Json* projects = author_json.find("projects");
        if (!projects || !projects->is_array()) return Fail(error, "projects must be an array");
        for (const Json& project_json : projects->items()) {
            IndexDocumentProject project;
            project.project_id = StringValue(project_json, "project_id");
            project.project_name = StringValue(project_json, "project_name");
            project.status = StringValue(project_json, "status");
            if (!IsId(project.project_id) || project.project_name.empty() ||
                (project.status != "active" && project.status != "withdrawn")) {
                return Fail(error, "invalid project record");
            }
            const Json* versions = project_json.find("versions");
            if (!versions || !versions->is_array()) return Fail(error, "versions must be an array");
            for (const Json& version_json : versions->items()) {
                PublishedIndexVersion version;
                if (!ParseVersion(version_json, &version, error)) return false;
                for (const auto& existing : project.versions) {
                    if (existing.channel == version.channel &&
                        existing.translation_version == version.translation_version) {
                        return Fail(error, "duplicate version identity");
                    }
                }
                project.versions.push_back(std::move(version));
            }
            for (const auto& existing : author.projects) {
                if (existing.project_id == project.project_id) return Fail(error, "duplicate project_id");
            }
            author.projects.push_back(std::move(project));
        }
        for (const auto& existing : document->authors) {
            if (existing.author_id == author.author_id) return Fail(error, "duplicate author_id");
        }
        document->authors.push_back(std::move(author));
    }
    return true;
}

std::string SerializeCommunityIndexDocument(const CommunityIndexDocument& document) {
    Json root = Json::MakeObject();
    root.set("schema_version", Json(document.schema_version));
    root.set("index_version", Json((int64_t)document.index_version));
    root.set("generated_at", Json(document.generated_at));
    Json authors = Json::MakeArray();
    for (const auto& author : document.authors) {
        Json author_json = Json::MakeObject();
        author_json.set("author_id", Json(author.author_id));
        author_json.set("github_user_id", Json(author.github_user_id));
        author_json.set("github_login", Json(author.github_login));
        author_json.set("display_name", Json(author.display_name));
        Json projects = Json::MakeArray();
        for (const auto& project : author.projects) {
            Json project_json = Json::MakeObject();
            project_json.set("project_id", Json(project.project_id));
            project_json.set("project_name", Json(project.project_name));
            project_json.set("status", Json(project.status));
            Json versions = Json::MakeArray();
            for (const auto& version : project.versions) versions.push(VersionJson(version));
            project_json.set("versions", std::move(versions));
            projects.push(std::move(project_json));
        }
        author_json.set("projects", std::move(projects));
        authors.push(std::move(author_json));
    }
    root.set("authors", std::move(authors));
    return root.dump(true);
}

bool MergePublishedVersion(CommunityIndexDocument* document,
                           const PublishedVersionInput& input,
                           const std::string& generated_at,
                           std::string* error) {
    if (!document) return Fail(error, "index document is null");
    if (!IsId(input.author_id) || input.github_user_id <= 0 || input.github_login.empty() ||
        input.display_name.empty() || !IsId(input.project_id) || input.project_name.empty()) {
        return Fail(error, "invalid published author/project");
    }
    const auto& version = input.version;
    if (version.translation_version.empty() || version.game_version.empty() ||
        version.release_tag.empty() || version.asset_name.empty() ||
        !IsLowerHex(version.asset_sha256, 64) ||
        !IsLowerHex(version.reviewed_head_sha, 40) || version.asset_size == 0 ||
        (version.channel != "stable" && version.channel != "beta") ||
        (version.status != "published" && version.status != "withdrawn") ||
        version.submission_uid.empty()) {
        return Fail(error, "invalid published version");
    }
    for (const auto& author : document->authors) {
        for (const auto& project : author.projects) {
            for (const auto& existing : project.versions) {
                if (!existing.submission_uid.empty() &&
                    existing.submission_uid == version.submission_uid &&
                    !(author.author_id == input.author_id && project.project_id == input.project_id &&
                      existing.channel == version.channel &&
                      existing.translation_version == version.translation_version)) {
                    return Fail(error, "submission_uid already published under another identity");
                }
            }
        }
    }

    IndexDocumentAuthor* author = nullptr;
    for (auto& item : document->authors) {
        if (item.author_id == input.author_id) { author = &item; break; }
    }
    if (!author) {
        document->authors.push_back(IndexDocumentAuthor{});
        author = &document->authors.back();
        author->author_id = input.author_id;
        author->github_user_id = input.github_user_id;
        author->github_login = input.github_login;
        author->display_name = input.display_name;
    } else if (author->github_user_id != input.github_user_id ||
               author->github_login != input.github_login ||
               author->display_name != input.display_name) {
        return Fail(error, "author identity conflict");
    }

    IndexDocumentProject* project = nullptr;
    for (auto& item : author->projects) {
        if (item.project_id == input.project_id) { project = &item; break; }
    }
    if (!project) {
        author->projects.push_back(IndexDocumentProject{});
        project = &author->projects.back();
        project->project_id = input.project_id;
        project->project_name = input.project_name;
        project->status = "active";
    } else if (project->project_name != input.project_name) {
        return Fail(error, "project identity conflict");
    }

    for (auto& existing : project->versions) {
        if (existing.channel == version.channel &&
            existing.translation_version == version.translation_version) {
            if (SameVersion(existing, version)) return true;  // idempotent retry
            return Fail(error, "version identity conflict");
        }
    }
    project->versions.push_back(version);
    ++document->index_version;
    document->generated_at = generated_at;
    return true;
}

}  // namespace wtu::publisher
