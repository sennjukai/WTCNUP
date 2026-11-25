#include "community_index_service.h"

#include "common.h"

#include <filesystem>
#include <iostream>
#include <map>

using namespace wtu;

namespace {

int failures = 0;

void Check(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "FAIL " << name << "\n";
        ++failures;
    } else {
        std::cout << "PASS " << name << "\n";
    }
}

struct Fixture {
    std::string authors;
    std::string projects;
    std::string versions;
};

Fixture ValidFixture() {
    Fixture fixture;
    fixture.authors = R"JX({
      "schema_version": 1,
      "authors": [
        {"author_id": "alice", "github_user_id": 1, "github_login": "alice", "display_name": "Alice"}
      ]
    })JX";
    fixture.projects = R"JX({
      "schema_version": 1,
      "author_id": "alice",
      "projects": [
        {"project_id": "alpha", "project_name": "Alpha", "status": "active"}
      ]
    })JX";
    fixture.versions = R"JX({
      "schema_version": 1,
      "author_id": "alice",
      "project_id": "alpha",
      "versions": [
        {"translation_version": "1.0", "channel": "stable", "game_version": "2.0",
         "release_tag": "community-1", "asset_name": "asset.zip",
         "asset_sha256": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
         "asset_size": 123, "reviewed_head_sha": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
         "published_at": "2026-11-22T00:00:00Z", "status": "published"}
      ]
    })JX";
    return fixture;
}

std::wstring BaseUrl() {
    return L"https://raw.githubusercontent.com/example/community/main/index/";
}

std::wstring CachePath(const wchar_t* name) {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
                                 (std::wstring(L"wtcnup-index-service-") + name);
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    return path.wstring();
}

HttpResponse Response(int status, const std::string& body) {
    HttpResponse response;
    response.status = status;
    response.body.assign(body.begin(), body.end());
    return response;
}

std::map<std::wstring, HttpResponse> ValidMap(const Fixture& fixture) {
    const std::wstring base = BaseUrl();
    return {
        {base + L"authors.json", Response(200, fixture.authors)},
        {base + L"authors/alice/projects.json", Response(200, fixture.projects)},
        {base + L"authors/alice/alpha/versions.json", Response(200, fixture.versions)},
    };
}

CommunityIndexFetch FetchFrom(const std::map<std::wstring, HttpResponse>& map) {
    return [map](const std::wstring& url) {
        auto it = map.find(url);
        if (it != map.end()) return it->second;
        return Response(404, "{}");
    };
}

void TestTrustedUrl() {
    const std::vector<std::wstring> hosts = {L"raw.githubusercontent.com"};
    Check(CommunityIndexService::IsTrustedUrl(BaseUrl(), hosts), "https trusted host");
    Check(!CommunityIndexService::IsTrustedUrl(L"http://raw.githubusercontent.com/x", hosts), "http rejected");
    Check(!CommunityIndexService::IsTrustedUrl(L"https://evil.example/x", hosts), "untrusted host rejected");
    Check(!CommunityIndexService::IsTrustedUrl(L"https://raw.githubusercontent.com.evil/x", hosts),
          "lookalike host rejected");
}

void TestValidAndCache() {
    const Fixture fixture = ValidFixture();
    const auto fetch = FetchFrom(ValidMap(fixture));
    const std::wstring cache = CachePath(L"valid");
    CommunityIndexService service(BaseUrl(), cache, {L"raw.githubusercontent.com"}, fetch, 900, 2);
    CommunityIndexSnapshot snapshot;
    std::wstring error;
    Check(service.Refresh(snapshot, &error), "valid index refresh");
    Check(!snapshot.from_cache, "valid index is online");    Check(snapshot.index.authors().size() == 1, "valid index author");
    Check(snapshot.index.authors()[0].projects.size() == 1, "valid index project");
    Check(snapshot.index.authors()[0].projects[0].versions.size() == 1, "valid index version");
    Check(snapshot.index.authors()[0].projects[0].versions[0].asset_size == 123, "valid asset size");

    CommunityIndexService offline(BaseUrl(), cache, {L"raw.githubusercontent.com"},
                                  FetchFrom({}), 900, 1);
    CommunityIndexSnapshot cached;
    std::wstring cache_error;
    Check(offline.Load(cached, &cache_error), "valid cache load");
    Check(cached.from_cache, "cache source marked");
    Check(!cached.cache_stale, "fresh cache not stale");
    Check(cached.index.authors().size() == 1, "cached author");
    std::filesystem::remove_all(cache);
}

void TestEmpty() {
    Fixture fixture = ValidFixture();
    fixture.authors = R"JX({"schema_version": 1, "authors": []})JX";
    const std::wstring cache = CachePath(L"empty");
    CommunityIndexService service(BaseUrl(), cache, {L"raw.githubusercontent.com"},
                                  FetchFrom({{BaseUrl() + L"authors.json", Response(200, fixture.authors)}}),
                                  900, 1);
    CommunityIndexSnapshot snapshot;
    std::wstring error;
    Check(service.Refresh(snapshot, &error), "empty index accepted");
    Check(snapshot.index.authors().empty(), "empty index authors");
    std::filesystem::remove_all(cache);
}

void TestInvalidInputs() {
    const Fixture valid = ValidFixture();
    const std::wstring base = BaseUrl();
    const std::wstring cache = CachePath(L"invalid");

    auto case_runner = [&](const std::string& authors, const std::string& versions, const char* label) {
        auto map = ValidMap(valid);
        map[base + L"authors.json"] = Response(200, authors);
        map[base + L"authors/alice/alpha/versions.json"] = Response(200, versions);
        CommunityIndexService service(base, cache, {L"raw.githubusercontent.com"}, FetchFrom(map), 900, 1);
        CommunityIndexSnapshot snapshot;
        std::wstring error;
        Check(!service.Refresh(snapshot, &error), label);
        std::filesystem::remove_all(cache);
    };

    case_runner("{", valid.versions, "malformed json rejected");
    case_runner(R"JX({"schema_version": 1, "authors": [{"author_id": "alice", "github_user_id": 1, "display_name": "Alice"}]})JX",
        valid.versions, "missing login rejected");
    case_runner(valid.authors,
        R"JX({"schema_version": 1, "author_id": "alice", "project_id": "alpha", "versions": [
          {"translation_version": "1.0", "channel": "stable", "game_version": "2.0",
           "release_tag": "r", "asset_name": "a.zip", "asset_sha256": "",
           "asset_size": 1, "reviewed_head_sha": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
           "published_at": "2026-11-22T00:00:00Z", "status": "published"}]})JX",
        "empty sha rejected");
    case_runner(valid.authors,
        R"JX({"schema_version": 1, "author_id": "alice", "project_id": "alpha", "versions": [
          {"translation_version": "1.0", "channel": "stable", "game_version": "2.0",
           "release_tag": "r", "asset_name": "a.zip",
           "asset_sha256": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
           "asset_size": 0, "reviewed_head_sha": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
           "published_at": "2026-11-22T00:00:00Z", "status": "published"}]})JX",
        "invalid asset size rejected");
}

void TestNetworkAndPolicy() {
    const Fixture fixture = ValidFixture();
    const std::wstring cache = CachePath(L"network");

    auto case_runner = [&](const std::wstring& base, int status, const char* label) {
        auto map = ValidMap(fixture);
        map[base + L"authors.json"] = Response(status, "{}");
        CommunityIndexService service(base, cache, {L"raw.githubusercontent.com"}, FetchFrom(map), 900, 1);
        CommunityIndexSnapshot snapshot;
        std::wstring error;
        Check(!service.Refresh(snapshot, &error), label);
        std::filesystem::remove_all(cache);
    };

    case_runner(L"https://evil.example/index/", 200, "untrusted host rejected");
    case_runner(L"http://raw.githubusercontent.com/index/", 200, "non-https rejected");
    case_runner(BaseUrl(), 0, "timeout rejected");
    case_runner(BaseUrl(), 404, "http 404 rejected");
    case_runner(BaseUrl(), 500, "http 500 rejected");
}

void TestStaleCache() {
    const Fixture fixture = ValidFixture();
    const std::wstring cache = CachePath(L"stale");
    CommunityIndexService online(BaseUrl(), cache, {L"raw.githubusercontent.com"},
                                 FetchFrom(ValidMap(fixture)), 900, 1);
    CommunityIndexSnapshot snapshot;
    std::wstring error;
    Check(online.Refresh(snapshot, &error), "stale setup refresh");

    CommunityIndexService offline(BaseUrl(), cache, {L"raw.githubusercontent.com"},
                                  FetchFrom({}), -1, 1);
    CommunityIndexSnapshot cached;
    Check(offline.Load(cached, &error), "stale cache fallback");
    Check(cached.from_cache, "stale source cache");
    Check(cached.cache_stale, "stale flag");
    std::filesystem::remove_all(cache);
}

void TestNoCache() {
    const std::wstring cache = CachePath(L"nocache");
    CommunityIndexService service(BaseUrl(), cache, {L"raw.githubusercontent.com"},
                                  FetchFrom({}), 900, 1);
    CommunityIndexSnapshot snapshot;
    std::wstring error;
    Check(!service.Load(snapshot, &error), "no online and no cache rejected");
    std::filesystem::remove_all(cache);
}

}  // namespace

int main() {
    TestTrustedUrl();
    TestValidAndCache();
    TestEmpty();
    TestInvalidInputs();
    TestNetworkAndPolicy();
    TestStaleCache();
    TestNoCache();

    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "PASS community index service\n";
    return 0;
}









