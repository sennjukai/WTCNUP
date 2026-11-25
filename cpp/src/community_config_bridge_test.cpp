#include "community_config_bridge.h"

#include <iostream>

using namespace wtu;

namespace {
int Fail(const char* message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}
}  // namespace

int wmain() {
    Config config;
    config.installed_versions[L"alice"] = {L"legacy-release", L"2026-11-21T00:00:00Z"};
    config.installed_versions[L"official"] = {L"official-release", L"2026-11-20T00:00:00Z"};

    CommunityInstalledState state;
    CommunityConfigBridge::ToState(config, state);
    CommunityInstalledRecord record;
    if (!state.Get(L"alice", record) || record.release != L"legacy-release")
        return Fail("to state legacy");
    if (!state.Get(L"official", record) || record.release != L"official-release")
        return Fail("to state official");

    CommunityInstallCandidate candidate;
    candidate.version.translation_version = L"1.0";
    candidate.installed_key = CommunityConfigBridge::CommunityKey(L"alice", L"alpha", L"stable");
    CommunityConfigBridge::CommitCommunity(config, candidate, L"2026-11-22T00:00:00Z");

    InstalledVersionRecord found;
    if (!CommunityConfigBridge::FindCommunity(config, L"alice", L"alpha", L"stable", found) ||
        found.release != L"1.0")
        return Fail("find community");
    if (config.installed_versions[L"alice"].release != L"legacy-release")
        return Fail("legacy changed");
    if (config.installed_versions[L"official"].release != L"official-release")
        return Fail("official changed");

    CommunityInstalledState after;
    CommunityConfigBridge::ToState(config, after);
    if (!after.Get(L"community:alice:alpha:stable", record) || record.release != L"1.0")
        return Fail("composite state");

    std::cout << "PASS community config bridge\n";
    return 0;
}
