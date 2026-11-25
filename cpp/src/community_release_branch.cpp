#include "community_release_branch.h"

#include "common.h"

#include <algorithm>
#include <map>
#include <utility>

namespace wtu::publisher {
namespace {
bool Fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}
std::string S(const Json& object, const char* key) {
    const Json* value = object.find(key);
    return value && value->is_string() ? value->as_string() : std::string();
}
int64_t I(const Json& object, const char* key) {
    const Json* value = object.find(key);
    return value && value->is_number() ? value->as_int() : 0;
}
std::string Base64(const std::string& data) {
    static const char* alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    while (i + 2 < data.size()) {
        unsigned v = ((unsigned char)data[i] << 16) | ((unsigned char)data[i + 1] << 8) |
                     (unsigned char)data[i + 2];
        out.push_back(alphabet[(v >> 18) & 63]);
        out.push_back(alphabet[(v >> 12) & 63]);
        out.push_back(alphabet[(v >> 6) & 63]);
        out.push_back(alphabet[v & 63]);
        i += 3;
    }
    if (i < data.size()) {
        unsigned v = (unsigned char)data[i] << 16;
        if (i + 1 < data.size()) v |= (unsigned char)data[i + 1] << 8;
        out.push_back(alphabet[(v >> 18) & 63]);
        out.push_back(alphabet[(v >> 12) & 63]);
        out.push_back(i + 1 < data.size() ? alphabet[(v >> 6) & 63] : '=');
        out.push_back('=');
    }
    return out;
}
std::string Percent(const std::string& value) {
    static const char* digits = "0123456789ABCDEF";
    std::string out;
    for (unsigned char ch : value) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            out.push_back((char)ch);
        } else {
            out.push_back('%');
            out.push_back(digits[ch >> 4]);
            out.push_back(digits[ch & 15]);
        }
    }
    return out;
}
bool SafePath(const std::string& path) {
    if (path.empty() || path.size() > 512 || path.front() == '/' ||
        path.find('\\') != std::string::npos || path.find("..") != std::string::npos) {
        return false;
    }
    return true;
}
}  // namespace

ReleaseBranchUpdater::ReleaseBranchUpdater(ReleaseBranchConfig config)
    : config_(std::move(config)),
      http_(config_.proxy_mode, config_.proxy, config_.timeout_seconds,
            config_.connect_timeout_seconds, false) {}

std::wstring ReleaseBranchUpdater::ApiUrl(const std::wstring& path) const {
    std::wstring base = config_.api_base;
    while (!base.empty() && base.back() == L'/') base.pop_back();
    return base + (path.empty() || path.front() == L'/' ? path : L"/" + path);
}

HttpResponse ReleaseBranchUpdater::Request(const std::wstring& method,
                                           const std::wstring& url,
                                           const std::string& body,
                                           const std::wstring& content_type,
                                           std::string* error) {
    std::vector<std::pair<std::wstring, std::wstring>> headers = {
        {L"Authorization", L"Bearer " + config_.token},
        {L"Accept", L"application/vnd.github+json"},
        {L"X-GitHub-Api-Version", L"2022-11-28"},
        {L"User-Agent", L"WTCNUP-Trusted-Publisher"}};
    if (method == L"GET") return http_.Get(url, headers, config_.timeout_seconds);
    if (method == L"POST") {
        return http_.Post(url, headers, body, content_type, config_.timeout_seconds);
    }
    if (method == L"PATCH") {
        return http_.Patch(url, headers, body, content_type, config_.timeout_seconds);
    }
    Fail(error, "unsupported HTTP method");
    return {};
}

bool ReleaseBranchUpdater::GetHead(std::string* head_sha, std::string* error) {
    if (!head_sha) return Fail(error, "head output is null");
    const std::wstring url = ApiUrl(L"/repos/" + config_.owner + L"/" + config_.repo +
                                    L"/git/ref/heads/" + Utf8ToWide(Percent(WideToUtf8(config_.branch))));
    HttpResponse response = Request(L"GET", url, "", L"", error);
    if (response.status != 200) return Fail(error, "cannot read release branch head");
    std::string parse_error;
    Json json = Json::parse(std::string(response.body.begin(), response.body.end()), &parse_error);
    if (!parse_error.empty() || !json.is_object()) return Fail(error, "invalid ref JSON");
    const Json* object = json.find("object");
    if (!object) return Fail(error, "ref object missing");
    *head_sha = S(*object, "sha");
    if (head_sha->size() != 40) return Fail(error, "invalid branch head SHA");
    return true;
}

bool ReleaseBranchUpdater::UpdateFiles(const std::vector<ReleaseBranchFile>& files,
                                       const std::string& expected_head_sha,
                                       const std::string& commit_message,
                                       std::string* new_head_sha,
                                       std::string* error) {
    if (expected_head_sha.size() != 40 || files.empty() || commit_message.empty()) {
        return Fail(error, "invalid release branch update input");
    }
    for (const auto& file : files) {
        if (!SafePath(file.path)) return Fail(error, "unsafe release branch path");
    }
    std::string head;
    if (!GetHead(&head, error)) return false;
    if (head != expected_head_sha) {
        return Fail(error, "release branch head changed; index update conflict");
    }
    const std::wstring base = L"/repos/" + config_.owner + L"/" + config_.repo;
    HttpResponse commit_response = Request(L"GET", ApiUrl(base + L"/git/commits/" + Utf8ToWide(head)),
                                           "", L"", error);
    if (commit_response.status != 200) return Fail(error, "cannot read release head commit");
    std::string parse_error;
    Json commit_json = Json::parse(std::string(commit_response.body.begin(), commit_response.body.end()),
                                   &parse_error);
    if (!parse_error.empty()) return Fail(error, "invalid release commit JSON");
    const Json* tree = commit_json.find("tree");
    if (!tree) return Fail(error, "release tree missing");
    const std::string base_tree = S(*tree, "sha");
    if (base_tree.size() != 40) return Fail(error, "invalid release tree SHA");

    HttpResponse tree_response = Request(L"GET", ApiUrl(base + L"/git/trees/" + Utf8ToWide(head) +
                                                       L"?recursive=1"),
                                         "", L"", error);
    if (tree_response.status != 200) return Fail(error, "cannot read release tree");
    Json tree_json = Json::parse(std::string(tree_response.body.begin(), tree_response.body.end()),
                                 &parse_error);
    if (!parse_error.empty() || !tree_json.is_object()) return Fail(error, "invalid release tree JSON");
    std::map<std::string, std::string> existing;
    const Json* entries = tree_json.find("tree");
    if (entries && entries->is_array()) {
        for (const Json& entry : entries->items()) {
            existing[S(entry, "path")] = S(entry, "sha");
        }
    }

    Json new_entries = Json::MakeArray();
    bool changed = false;
    for (const auto& file : files) {
        Json blob_body = Json::MakeObject();
        blob_body.set("content", Json(Base64(file.bytes)));
        blob_body.set("encoding", Json("base64"));
        HttpResponse blob = Request(L"POST", ApiUrl(base + L"/git/blobs"),
                                    blob_body.dump(true), L"application/json", error);
        if (blob.status != 201) return Fail(error, "cannot create release blob");
        Json blob_json = Json::parse(std::string(blob.body.begin(), blob.body.end()), &parse_error);
        if (!parse_error.empty()) return Fail(error, "invalid blob JSON");
        const std::string sha = S(blob_json, "sha");
        if (sha.size() != 40) return Fail(error, "invalid blob SHA");
        if (existing[file.path] != sha) changed = true;
        Json entry = Json::MakeObject();
        entry.set("path", Json(file.path));
        entry.set("mode", Json("100644"));
        entry.set("type", Json("blob"));
        entry.set("sha", Json(sha));
        new_entries.push(std::move(entry));
    }
    if (!changed) {
        if (new_head_sha) *new_head_sha = head;
        return true;
    }

    Json tree_body = Json::MakeObject();
    tree_body.set("base_tree", Json(base_tree));
    tree_body.set("tree", std::move(new_entries));
    HttpResponse created_tree = Request(L"POST", ApiUrl(base + L"/git/trees"),
                                        tree_body.dump(true), L"application/json", error);
    if (created_tree.status != 201) return Fail(error, "cannot create release tree");
    Json tree_result = Json::parse(std::string(created_tree.body.begin(), created_tree.body.end()),
                                   &parse_error);
    if (!parse_error.empty()) return Fail(error, "invalid created tree JSON");
    const std::string tree_sha = S(tree_result, "sha");
    if (tree_sha.size() != 40) return Fail(error, "invalid created tree SHA");

    Json commit_body = Json::MakeObject();
    commit_body.set("message", Json(commit_message));
    commit_body.set("tree", Json(tree_sha));
    Json parents = Json::MakeArray();
    parents.push(Json(head));
    commit_body.set("parents", std::move(parents));
    HttpResponse created_commit = Request(L"POST", ApiUrl(base + L"/git/commits"),
                                          commit_body.dump(true), L"application/json", error);
    if (created_commit.status != 201) return Fail(error, "cannot create release commit");
    Json commit_result = Json::parse(std::string(created_commit.body.begin(), created_commit.body.end()),
                                     &parse_error);
    if (!parse_error.empty()) return Fail(error, "invalid created commit JSON");
    const std::string commit_sha = S(commit_result, "sha");
    if (commit_sha.size() != 40) return Fail(error, "invalid created commit SHA");

    Json ref_body = Json::MakeObject();
    ref_body.set("sha", Json(commit_sha));
    ref_body.set("force", Json(false));
    HttpResponse update = Request(L"PATCH", ApiUrl(base + L"/git/refs/heads/" +
                                                  Utf8ToWide(Percent(WideToUtf8(config_.branch)))),
                                  ref_body.dump(true), L"application/json", error);
    if (update.status != 200) return Fail(error, "release branch update conflict");
    std::string verify;
    if (!GetHead(&verify, error)) return false;
    if (verify != commit_sha) return Fail(error, "release branch head verification failed");
    if (new_head_sha) *new_head_sha = commit_sha;
    return true;
}

}  // namespace wtu::publisher
