#include "community_index_adapter.h"

#include <iostream>
#include <map>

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
    const std::wstring root = JoinPath(TempRoot(), L"community-index-adapter-test-" +
                                                           std::to_wstring(GetCurrentProcessId()));
    RemoveTree(root);
    EnsureDir(root);
    Put(JoinPath(root, L"authors.json"),
        R"({"schema_version":1,"index_generation":1,"issued_at":"2026-11-22T00:00:00Z","authors":[
            {"author_id":"alice","github_user_id":1,"github_login":"alice","display_name":"Alice"}]})");
    Put(JoinPath(root, L"authors/alice/projects.json"),
        R"({"schema_version":1,"author_id":"alice","projects":[
            {"project_id":"alpha","project_name":"Alpha","status":"active"}]})");
    Put(JoinPath(root, L"authors/alice/alpha/versions.json"),
        R"({"schema_version":1,"author_id":"alice","project_id":"alpha","versions":[
            {"translation_version":"1.0","channel":"stable","game_version":"2.61","release_tag":"a-s","asset_name":"a-s.zip","asset_sha256":"9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08","asset_size":4,"reviewed_head_sha":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","published_at":"2026-11-22T00:00:00Z","status":"published"},
            {"translation_version":"1.0","channel":"beta","game_version":"2.61","release_tag":"a-b","asset_name":"a-b.zip","asset_sha256":"9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08","asset_size":4,"reviewed_head_sha":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","published_at":"2026-11-22T00:00:00Z","status":"published"}]})");

    try {
        const CommunityIndex index = CommunityIndex::Load(root);
        std::wstring error;
        auto empty = CommunityIndexAdapter::ResolveInstall(index, L"alice", L"alpha", L"stable",
                                                           L"1.0", {}, &error);
        if (!empty.needs_install || empty.installed_key != L"community:alice:alpha:stable" ||
            empty.legacy_key != L"alice") return Fail("empty installed");

        std::map<std::wstring, std::wstring> same;
        same[empty.installed_key] = L"1.0";
        auto current = CommunityIndexAdapter::ResolveInstall(index, L"alice", L"alpha", L"stable",
                                                             L"1.0", same, &error);
        if (current.needs_install) return Fail("same version");

        std::map<std::wstring, std::wstring> old;
        old[empty.installed_key] = L"0.9";
        auto upgrade = CommunityIndexAdapter::ResolveInstall(index, L"alice", L"alpha", L"stable",
                                                             L"1.0", old, &error);
        if (!upgrade.needs_install) return Fail("changed version");

        auto beta = CommunityIndexAdapter::ResolveInstall(index, L"alice", L"alpha", L"beta",
                                                          L"1.0", same, &error);
        if (!beta.needs_install || beta.installed_key == empty.installed_key) return Fail("channel key");

        auto missing = CommunityIndexAdapter::ResolveInstall(index, L"alice", L"alpha", L"stable",
                                                             L"2.0", {}, &error);
        if (missing.needs_install || error.empty()) return Fail("missing version");

        const std::wstring asset = JoinPath(root, L"asset.zip");
        WriteFileBytesAtomic(asset, "test", 4);
        auto version = empty.version;
        if (!CommunityIndexAdapter::VerifyAsset(asset, version, &error)) return Fail("asset valid");
        auto bad = version;
        bad.asset_size = 5;
        if (CommunityIndexAdapter::VerifyAsset(asset, bad, &error)) return Fail("asset size");
    } catch (const Error& e) {
        std::cerr << "ERROR=" << e.code << " " << WideToUtf8(e.message) << "\n";
        RemoveTree(root);
        return 1;
    }
    RemoveTree(root);
    std::cout << "PASS community index adapter\n";
    return 0;
}
