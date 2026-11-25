#include "community_release_github.h"

#include "common.h"

#include <algorithm>

namespace wtu::publisher {
namespace {

bool Fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}

std::wstring W(const Json& object, const char* key) {
    const Json* value = object.find(key);
    return value && value->is_string() ? value->as_wstring() : std::wstring();
}

int64_t I(const Json& object, const char* key) {
    const Json* value = object.find(key);
    return value && value->is_number() ? value->as_int() : 0;
}

std::string LowerAscii(std::string value) {
    for (char& ch : value) {
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
    }
    return value;
}

bool ParseRelease(const Json& json, GitHubReleaseInfo* release, std::string* error) {
    if (!json.is_object()) return Fail(error, "GitHub Release is not an object");
    release->id = I(json, "id");
    release->tag = W(json, "tag_name");
    release->html_url = W(json, "html_url");
    release->upload_url = W(json, "upload_url");
    if (release->id <= 0 || release->tag.empty() || release->upload_url.empty()) {
        return Fail(error, "GitHub Release fields missing");
    }
    release->assets.clear();
    const Json* assets = json.find("assets");
    if (assets && assets->is_array()) {
        for (const Json& asset_json : assets->items()) {
            GitHubReleaseAsset asset;
            asset.id = I(asset_json, "id");
            asset.name = W(asset_json, "name");
            asset.size = (uint64_t)std::max<int64_t>(0, I(asset_json, "size"));
            asset.digest = W(asset_json, "digest");
            release->assets.push_back(std::move(asset));
        }
    }
    return true;
}

std::string DigestOf(const std::string& sha256) { return "sha256:" + sha256; }

std::string PercentEncode(const std::string& value) {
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

}  // namespace

GitHubReleasePublisher::GitHubReleasePublisher(GitHubReleaseConfig config)
    : config_(std::move(config)),
      http_(config_.proxy_mode, config_.proxy, config_.timeout_seconds,
            config_.connect_timeout_seconds, false) {}

std::wstring GitHubReleasePublisher::ApiUrl(const std::wstring& path) const {
    std::wstring base = config_.api_base;
    while (!base.empty() && base.back() == L'/') base.pop_back();
    return base + (path.empty() || path.front() == L'/' ? path : L"/" + path);
}

HttpResponse GitHubReleasePublisher::Request(const std::wstring& method,
                                             const std::wstring& url,
                                             const std::string& body,
                                             const std::wstring& content_type,
                                             std::string* error) {
    std::vector<std::pair<std::wstring, std::wstring>> headers = {
        {L"Authorization", L"Bearer " + config_.token},
        {L"Accept", L"application/vnd.github+json"},
        {L"X-GitHub-Api-Version", L"2022-11-28"},
        {L"User-Agent", L"WTCNUP-Trusted-Publisher"}};
    HttpResponse response;
    if (method == L"GET") {
        response = http_.Get(url, headers, config_.timeout_seconds);
    } else if (method == L"POST") {
        response = http_.Post(url, headers, body, content_type, config_.timeout_seconds);
    } else if (method == L"PATCH") {
        response = http_.Patch(url, headers, body, content_type, config_.timeout_seconds);
    } else {
        Fail(error, "unsupported HTTP method");
        return {};
    }
    if (response.status == 0) {
        Fail(error, "GitHub request failed without HTTP status");
    }
    return response;
}

bool GitHubReleasePublisher::FindRelease(const std::wstring& tag,
                                         GitHubReleaseInfo* release,
                                         bool* found, std::string* error) {
    if (found) *found = false;
    const std::wstring url = ApiUrl(L"/repos/" + config_.owner + L"/" + config_.repo +
                                    L"/releases/tags/" + Utf8ToWide(PercentEncode(WideToUtf8(tag))));
    HttpResponse response = Request(L"GET", url, "", L"", error);
    if (response.status == 404) return true;
    if (response.status != 200) {
        return Fail(error, std::string("GitHub release lookup HTTP ") + std::to_string(response.status));
    }
    std::string parse_error;
    Json json = Json::parse(std::string(response.body.begin(), response.body.end()), &parse_error);
    if (!parse_error.empty()) return Fail(error, "GitHub release JSON invalid");
    if (!ParseRelease(json, release, error)) return false;
    if (found) *found = true;
    return true;
}

bool GitHubReleasePublisher::RefreshAssets(GitHubReleaseInfo* release, std::string* error) {
    if (!release || release->id <= 0) return Fail(error, "release id missing");
    const std::wstring url = ApiUrl(L"/repos/" + config_.owner + L"/" + config_.repo +
                                    L"/releases/" + std::to_wstring(release->id) +
                                    L"/assets?per_page=100");
    HttpResponse response = Request(L"GET", url, "", L"", error);
    if (response.status != 200) return Fail(error, std::string("GitHub assets HTTP ") + std::to_string(response.status));
    std::string parse_error;
    Json json = Json::parse(std::string(response.body.begin(), response.body.end()), &parse_error);
    if (!parse_error.empty() || !json.is_array()) return Fail(error, "GitHub assets JSON invalid");
    release->assets.clear();
    for (const Json& item : json.items()) {
        GitHubReleaseAsset asset;
        asset.id = I(item, "id");
        asset.name = W(item, "name");
        asset.size = (uint64_t)std::max<int64_t>(0, I(item, "size"));
        asset.digest = W(item, "digest");
        release->assets.push_back(std::move(asset));
    }
    return true;
}

bool GitHubReleasePublisher::EnsureRelease(const std::wstring& tag,
                                           const std::wstring& name,
                                           const std::wstring& body,
                                           GitHubReleaseInfo* release,
                                           std::string* error) {
    bool found = false;
    if (!FindRelease(tag, release, &found, error)) return false;
    if (found) return true;
    Json request = Json::MakeObject();
    request.set("tag_name", Json(WideToUtf8(tag)));
    request.set("name", Json(WideToUtf8(name.empty() ? tag : name)));
    request.set("body", Json(WideToUtf8(body)));
    request.set("draft", Json(false));
    request.set("prerelease", Json(false));
    HttpResponse response = Request(L"POST",
                                    ApiUrl(L"/repos/" + config_.owner + L"/" + config_.repo + L"/releases"),
                                    request.dump(true), L"application/json", error);
    if (response.status != 201) return Fail(error, std::string("GitHub create release HTTP ") + std::to_string(response.status));
    std::string parse_error;
    Json json = Json::parse(std::string(response.body.begin(), response.body.end()), &parse_error);
    if (!parse_error.empty()) return Fail(error, "GitHub create release JSON invalid");
    return ParseRelease(json, release, error);
}

bool GitHubReleasePublisher::PublishAsset(const std::wstring& tag,
                                          const std::wstring& asset_name,
                                          const std::string& package_bytes,
                                          const std::string& expected_sha256,
                                          GitHubReleaseInfo* release,
                                          std::string* error) {
    if (asset_name.empty() || package_bytes.empty()) return Fail(error, "empty asset");
    const std::string actual_sha = Sha256Hex(package_bytes.data(), package_bytes.size());
    if (LowerAscii(expected_sha256) != actual_sha) {
        return Fail(error, "package SHA-256 does not match expected reviewed artifact");
    }
    bool found = false;
    if (!FindRelease(tag, release, &found, error)) return false;
    if (!found) return Fail(error, "release does not exist; call EnsureRelease first");
    if (!RefreshAssets(release, error)) return false;
    for (const GitHubReleaseAsset& asset : release->assets) {
        if (asset.name != asset_name) continue;
        if (asset.size != package_bytes.size()) return Fail(error, "existing asset size conflict");
        if (asset.digest.empty()) {
            return Fail(error, "existing asset has no digest; refusing unsafe idempotent reuse");
        }
        const std::string expected = DigestOf(actual_sha);
        if (LowerAscii(WideToUtf8(asset.digest)) != expected) {
            return Fail(error, "existing asset digest conflict");
        }
        return true;  // exact existing bytes, idempotent reuse
    }

    std::wstring upload = release->upload_url;
    const size_t marker = upload.find(L"{?");
    if (marker != std::wstring::npos) upload.resize(marker);
    upload += L"?name=" + Utf8ToWide(PercentEncode(WideToUtf8(asset_name)));
    HttpResponse response = Request(L"POST", upload, package_bytes, L"application/zip", error);
    if (response.status != 201 && response.status != 200) {
        return Fail(error, std::string("GitHub upload asset HTTP ") + std::to_string(response.status));
    }
    if (!RefreshAssets(release, error)) return false;
    for (const GitHubReleaseAsset& asset : release->assets) {
        if (asset.name != asset_name) continue;
        if (asset.size != package_bytes.size()) return Fail(error, "remote asset size mismatch");
        if (asset.digest.empty()) return Fail(error, "remote asset digest unavailable");
        if (LowerAscii(WideToUtf8(asset.digest)) != DigestOf(actual_sha)) {
            return Fail(error, "remote asset digest mismatch");
        }
        return true;
    }
    return Fail(error, "uploaded asset not found in release");
}

}  // namespace wtu::publisher
