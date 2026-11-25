#include "community_state_flow.h"

#include "common.h"

#include <iostream>

using namespace wtu;

namespace {
int Fail(const char* message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return Fail("usage: index_dir");
    const std::wstring root = JoinPath(TempRoot(), L"community-state-flow-test-" +
                                                           std::to_wstring(GetCurrentProcessId()));
    RemoveTree(root);
    EnsureDir(root);
    const std::wstring state_path = JoinPath(root, L"installed.json");
    try {
        std::wstring error;
        CommunityInstalledState legacy;
        legacy.Set(L"alice", {L"legacy-release", L"2026-11-21T00:00:00Z"});
        legacy.Save(state_path);

        CommunityStateDecision first;
        if (!CommunityStateFlow::Evaluate(argv[1], state_path, L"alice", L"alpha",
                                          L"stable", L"1.0", first, &error))
            return Fail("first evaluate");
        if (!first.needs_install || first.installed_key != L"community:alice:alpha:stable")
            return Fail("first state");

        CommunityIndex index = CommunityIndex::Load(argv[1]);
        auto candidate = CommunityIndexAdapter::ResolveInstall(
            index, L"alice", L"alpha", L"stable", L"1.0", {}, &error);
        if (candidate.version.release_tag.empty()) return Fail("candidate");
        if (!CommunityStateFlow::Commit(state_path, candidate, L"2026-11-22T00:00:00Z", &error))
            return Fail("commit");

        CommunityStateDecision second;
        if (!CommunityStateFlow::Evaluate(argv[1], state_path, L"alice", L"alpha",
                                          L"stable", L"1.0", second, &error))
            return Fail("second evaluate");
        if (second.needs_install || second.local_version != L"1.0")
            return Fail("second state");

        CommunityStateDecision beta;
        if (!CommunityStateFlow::Evaluate(argv[1], state_path, L"alice", L"alpha",
                                          L"beta", L"1.0", beta, &error))
            return Fail("beta evaluate");
        if (!beta.needs_install) return Fail("beta should install");

        CommunityInstalledState loaded = CommunityInstalledState::Load(state_path);
        CommunityInstalledRecord legacy_record;
        if (!loaded.Get(L"alice", legacy_record) || legacy_record.release != L"legacy-release")
            return Fail("legacy preserved");

        CommunityStateDecision missing;
        if (CommunityStateFlow::Evaluate(argv[1], state_path, L"alice", L"alpha",
                                         L"stable", L"2.0", missing, &error))
            return Fail("missing version accepted");
    } catch (const Error& e) {
        std::cerr << "ERROR=" << e.code << " " << WideToUtf8(e.message) << "\n";
        RemoveTree(root);
        return 1;
    }
    RemoveTree(root);
    std::cout << "PASS community state flow\n";
    return 0;
}
