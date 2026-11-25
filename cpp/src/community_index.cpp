#include "community_index.h"

#include "community_index_signed.h"

#include <algorithm>
#include <utility>

namespace wtu {
namespace {

bool IsLowerHex(const std::wstring& value, size_t size) {
    if (value.size() != size) return false;
    for (wchar_t ch : value) {
        if (!((ch >= L'0' && ch <= L'9') || (ch >= L'a' && ch <= L'f'))) return false;
    }
    return true;
}

bool IsIndexId(const std::wstring& value) {
    if (value.empty() || value.size() > 64) return false;
    for (wchar_t ch : value) {
        if (!((ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9') || ch == L'-')) return false;
    }
    return value.front() != L'-' && value.back() != L'-';
}

std::wstring W(const Json& obj, const char* key) {
    const Json* value = obj.find(key);
    return value && value->is_string() ? value->as_wstring() : std::wstring();
}

int64_t I(const Json& obj, const char* key) {
    const Json* value = obj.find(key);
    return value && value->is_number() ? value->as_int() : 0;
}

void Require(bool ok, const wchar_t* message) {
    if (!ok) throw MakeError(message, "COMMUNITY_INDEX");
}

Json ReadJson(const std::wstring& path) {
    std::string text;
    Require(ReadFileUtf8(path, text), L"无法读取 Community 索引文件。");
    std::string error;
    Json value = Json::parse(text, &error);
    Require(error.empty() && value.is_object(), L"Community 索引不是合法 JSON 对象。");
    return value;
}

}  // namespace

CommunityIndex CommunityIndex::Load(const std::wstring& root) {
    CommunityIndex result;
    Json authors = ReadJson(JoinPath(root, L"authors.json"));
    Require(I(authors, "schema_version") == 1, L"不支持的 authors schema_version。");
    const Json* author_list = authors.find("authors");
    Require(author_list && author_list->is_array(), L"authors 必须是数组。");

    for (const Json& author_json : author_list->items()) {
        CommunityIndexAuthor author;
        author.author_id = W(author_json, "author_id");
        author.github_user_id = I(author_json, "github_user_id");
        author.github_login = W(author_json, "github_login");
        author.display_name = W(author_json, "display_name");
        Require(IsIndexId(author.author_id) && author.github_user_id > 0 &&
                    !author.github_login.empty() && !author.display_name.empty(),
                L"Community 作者条目无效。");
        for (const CommunityIndexAuthor& existing : result.authors_) {
            Require(existing.author_id != author.author_id, L"Community author_id 重复。");
        }

        const std::wstring author_dir = JoinPath(JoinPath(root, L"authors"), author.author_id);
        Json projects = ReadJson(JoinPath(author_dir, L"projects.json"));
        Require(I(projects, "schema_version") == 1 &&
                    W(projects, "author_id") == author.author_id,
                L"Community projects 身份不匹配。");
        const Json* project_list = projects.find("projects");
        Require(project_list && project_list->is_array(), L"projects 必须是数组。");
        for (const Json& project_json : project_list->items()) {
            CommunityIndexProject project;
            project.project_id = W(project_json, "project_id");
            project.project_name = W(project_json, "project_name");
            project.status = W(project_json, "status");
            Require(IsIndexId(project.project_id) && !project.project_name.empty() &&
                        (project.status == L"active" || project.status == L"withdrawn"),
                    L"Community 项目条目无效。");
            for (const CommunityIndexProject& existing : author.projects) {
                Require(existing.project_id != project.project_id, L"Community project_id 重复。");
            }

            Json versions = ReadJson(JoinPath(JoinPath(author_dir, project.project_id),
                                              L"versions.json"));
            Require(I(versions, "schema_version") == 1 &&
                        W(versions, "author_id") == author.author_id &&
                        W(versions, "project_id") == project.project_id,
                    L"Community versions 身份不匹配。");
            const Json* version_list = versions.find("versions");
            Require(version_list && version_list->is_array(), L"versions 必须是数组。");
            for (const Json& version_json : version_list->items()) {
                CommunityIndexVersion version;
                version.translation_version = W(version_json, "translation_version");
                version.channel = W(version_json, "channel");
                version.game_version = W(version_json, "game_version");
                version.description = W(version_json, "description");
                version.changelog = W(version_json, "changelog");
                version.release_tag = W(version_json, "release_tag");
                version.asset_name = W(version_json, "asset_name");
                version.asset_sha256 = WideToUtf8(W(version_json, "asset_sha256"));
                version.asset_size = (uint64_t)std::max<int64_t>(0, I(version_json, "asset_size"));
                version.reviewed_head_sha = W(version_json, "reviewed_head_sha");
                version.published_at = W(version_json, "published_at");
                version.status = W(version_json, "status");
                Require(!version.translation_version.empty() &&
                            (version.channel == L"stable" || version.channel == L"beta") &&
                            !version.game_version.empty() && !version.release_tag.empty() &&
                            !version.asset_name.empty() &&
                            IsLowerHex(W(version_json, "asset_sha256"), 64) &&
                            version.asset_size > 0 &&
                            IsLowerHex(W(version_json, "reviewed_head_sha"), 40) &&
                            (version.status == L"published" || version.status == L"withdrawn"),
                        L"Community 版本条目无效。");
                for (const CommunityIndexVersion& existing : project.versions) {
                    Require(!(existing.channel == version.channel &&
                              existing.translation_version == version.translation_version),
                            L"Community 版本 identity 重复。");
                }
                project.versions.push_back(std::move(version));
            }
            author.projects.push_back(std::move(project));
        }
        result.authors_.push_back(std::move(author));
    }
    return result;
}

CommunityIndex CommunityIndex::LoadSigned(const std::wstring& index_path,
                                          const std::wstring& signature_path,
                                          const std::string& public_key_hex) {
    publisher::CommunityIndexDocument document;
    std::string error;
    if (!publisher::VerifyAndParseSignedIndexFiles(WideToUtf8(index_path), WideToUtf8(signature_path),
                                                    public_key_hex, &document, &error)) {
        throw MakeError(L"Community 索引签名验证失败。", "COMMUNITY_INDEX_SIGNATURE",
                        L"客户端拒绝未通过 Ed25519 验证的索引。", error);
    }
    CommunityIndex result;
    result.index_version_ = document.index_version;
    for (const auto& source_author : document.authors) {
        CommunityIndexAuthor author;
        author.author_id = Utf8ToWide(source_author.author_id);
        author.github_user_id = source_author.github_user_id;
        author.github_login = Utf8ToWide(source_author.github_login);
        author.display_name = Utf8ToWide(source_author.display_name);
        for (const auto& source_project : source_author.projects) {
            CommunityIndexProject project;
            project.project_id = Utf8ToWide(source_project.project_id);
            project.project_name = Utf8ToWide(source_project.project_name);
            project.status = Utf8ToWide(source_project.status);
            for (const auto& source_version : source_project.versions) {
                CommunityIndexVersion version;
                version.translation_version = Utf8ToWide(source_version.translation_version);
                version.channel = Utf8ToWide(source_version.channel);
                version.game_version = Utf8ToWide(source_version.game_version);
                version.description = Utf8ToWide(source_version.description);
                version.changelog = Utf8ToWide(source_version.changelog);
                version.release_tag = Utf8ToWide(source_version.release_tag);
                version.asset_name = Utf8ToWide(source_version.asset_name);
                version.asset_sha256 = source_version.asset_sha256;
                version.asset_size = source_version.asset_size;
                version.reviewed_head_sha = Utf8ToWide(source_version.reviewed_head_sha);
                version.published_at = Utf8ToWide(source_version.published_at);
                version.status = Utf8ToWide(source_version.status);
                project.versions.push_back(std::move(version));
            }
            author.projects.push_back(std::move(project));
        }
        result.authors_.push_back(std::move(author));
    }
    return result;
}

std::optional<CommunityIndexVersion> CommunityIndex::Resolve(
    const std::wstring& author_id, const std::wstring& project_id,
    const std::wstring& channel, const std::wstring& translation_version,
    std::wstring* error) const {
    const CommunityIndexAuthor* author = nullptr;
    for (const CommunityIndexAuthor& item : authors_) {
        if (item.author_id == author_id) { author = &item; break; }
    }
    if (!author) {
        if (error) *error = L"unknown author_id";
        return std::nullopt;
    }
    const CommunityIndexProject* project = nullptr;
    for (const CommunityIndexProject& item : author->projects) {
        if (item.project_id == project_id) { project = &item; break; }
    }
    if (!project) {
        if (error) *error = L"unknown project_id";
        return std::nullopt;
    }
    const CommunityIndexVersion* found = nullptr;
    for (const CommunityIndexVersion& item : project->versions) {
        if (item.channel == channel && item.translation_version == translation_version) {
            if (found) {
                if (error) *error = L"ambiguous version identity";
                return std::nullopt;
            }
            found = &item;
        }
    }
    if (!found) {
        if (error) *error = L"version identity not found";
        return std::nullopt;
    }
    return *found;
}

}  // namespace wtu
