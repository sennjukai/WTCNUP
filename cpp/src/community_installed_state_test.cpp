#include "community_installed_state.h"

#include "common.h"

#include <iostream>

using namespace wtu;

namespace {
int Fail(const char* message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}
}  // namespace

int wmain() {
    const std::wstring root = JoinPath(TempRoot(), L"community-installed-state-test-" +
                                                           std::to_wstring(GetCurrentProcessId()));
    RemoveTree(root);
    EnsureDir(root);
    const std::wstring path = JoinPath(root, L"installed.json");
    try {
        CommunityInstalledState state = CommunityInstalledState::Load(path);
        if (!state.records().empty()) return Fail("missing file not empty");

        state.Set(L"community:alice:alpha:stable", {L"1.0", L"2026-11-22T00:00:00Z"});
        state.Set(L"alice", {L"legacy-release", L"2026-11-21T00:00:00Z"});
        state.Save(path);

        CommunityInstalledState loaded = CommunityInstalledState::Load(path);
        CommunityInstalledRecord record;
        if (!loaded.Get(L"community:alice:alpha:stable", record) || record.release != L"1.0")
            return Fail("composite record");
        if (!loaded.Get(L"alice", record) || record.release != L"legacy-release")
            return Fail("legacy record");

        loaded.Set(L"community:alice:alpha:stable", {L"1.1", L"2026-11-23T00:00:00Z"});
        loaded.Save(path);
        CommunityInstalledState again = CommunityInstalledState::Load(path);
        if (!again.Get(L"community:alice:alpha:stable", record) || record.release != L"1.1")
            return Fail("overwrite");
        if (!again.Get(L"alice", record) || record.release != L"legacy-release")
            return Fail("legacy overwritten");

        const std::wstring bad = JoinPath(root, L"bad.json");
        WriteFileUtf8Atomic(bad, std::string("{bad"));
        try {
            CommunityInstalledState::Load(bad);
            return Fail("bad JSON accepted");
        } catch (const Error&) {
        }
    } catch (const Error& e) {
        std::cerr << "ERROR=" << e.code << " " << WideToUtf8(e.message) << "\n";
        RemoveTree(root);
        return 1;
    }
    RemoveTree(root);
    std::cout << "PASS community installed state\n";
    return 0;
}
