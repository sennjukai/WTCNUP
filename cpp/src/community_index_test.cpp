#include "community_index.h"

#include <iostream>
#include <string>

using namespace wtu;

namespace {

void Put(const std::wstring& path, const char* text) {
    WriteFileUtf8Atomic(path, std::string(text));
}

int Fail(const char* message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}

}  // namespace

int wmain() {
    const std::wstring root = JoinPath(TempRoot(), L"community-index-test-" +
                                                           std::to_wstring(GetCurrentProcessId()));
    RemoveTree(root);
    EnsureDir(root);
    Put(JoinPath(root, L"authors.json"),
        R"({"schema_version":1,"index_generation":1,"issued_at":"2026-11-22T00:00:00Z","authors":[
            {"author_id":"alice","github_user_id":1,"github_login":"alice","display_name":"Alice"},
            {"author_id":"bob","github_user_id":2,"github_login":"bob","display_name":"Bob"}]})");
    Put(JoinPath(root, L"authors/alice/projects.json"),
        R"({"schema_version":1,"author_id":"alice","projects":[
            {"project_id":"alpha","project_name":"Alpha","status":"active"}]})");
    Put(JoinPath(root, L"authors/alice/alpha/versions.json"),
        R"({"schema_version":1,"author_id":"alice","project_id":"alpha","versions":[
            {"translation_version":"1.0","channel":"stable","game_version":"2.61","release_tag":"a-s","asset_name":"a-s.zip","asset_sha256":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","asset_size":4,"reviewed_head_sha":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","published_at":"2026-11-22T00:00:00Z","status":"published"},
            {"translation_version":"1.0","channel":"beta","game_version":"2.61","release_tag":"a-b","asset_name":"a-b.zip","asset_sha256":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","asset_size":4,"reviewed_head_sha":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","published_at":"2026-11-22T00:00:00Z","status":"published"}]})");
    Put(JoinPath(root, L"authors/bob/projects.json"),
        R"({"schema_version":1,"author_id":"bob","projects":[
            {"project_id":"alpha","project_name":"Alpha too","status":"active"}]})");
    Put(JoinPath(root, L"authors/bob/alpha/versions.json"),
        R"({"schema_version":1,"author_id":"bob","project_id":"alpha","versions":[
            {"translation_version":"1.0","channel":"stable","game_version":"2.61","release_tag":"b-s","asset_name":"b-s.zip","asset_sha256":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","asset_size":4,"reviewed_head_sha":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","published_at":"2026-11-22T00:00:00Z","status":"published"}]})");

    try {
        const CommunityIndex index = CommunityIndex::Load(root);
        if (index.authors().size() != 2) return Fail("author count");
        std::wstring error;
        auto stable = index.Resolve(L"alice", L"alpha", L"stable", L"1.0", &error);
        if (!stable || stable->release_tag != L"a-s") return Fail("stable exact");
        auto beta = index.Resolve(L"alice", L"alpha", L"beta", L"1.0", &error);
        if (!beta || beta->release_tag != L"a-b") return Fail("beta exact");
        auto other = index.Resolve(L"bob", L"alpha", L"stable", L"1.0", &error);
        if (!other || other->release_tag != L"b-s") return Fail("author isolation");
        if (index.Resolve(L"alice", L"alpha", L"stable", L"2.0", &error)) return Fail("missing version");
        if (index.Resolve(L"alice", L"missing", L"stable", L"1.0", &error)) return Fail("missing project");
        if (index.Resolve(L"nobody", L"alpha", L"stable", L"1.0", &error)) return Fail("missing author");
    } catch (const Error& e) {
        std::cerr << "ERROR=" << e.code << " " << WideToUtf8(e.message) << "\n";
        RemoveTree(root);
        return 1;
    }
    RemoveTree(root);
    std::cout << "PASS community index\n";
    return 0;
}
