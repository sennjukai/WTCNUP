#include "community_install_plan.h"

#include <iostream>
#include <map>

using namespace wtu;

namespace {
int Fail(const char* message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return Fail("usage: fixture_index sample.zip");
    try {
        const CommunityIndex index = CommunityIndex::Load(argv[1]);
        std::wstring error;
        auto candidate = CommunityIndexAdapter::ResolveInstall(
            index, L"alice", L"alpha", L"stable", L"1.0", {}, &error);
        if (candidate.version.release_tag.empty()) return Fail("resolve candidate");
        candidate.version.asset_sha256 = "a0261f204267fd2e588dc6b3942374187749f3fd31870607bea04e8e910e4f59";
        candidate.version.asset_size = 942;

        CommunityInstallPlan plan;
        if (!CommunityInstallPlanner::Build(candidate, plan, &error)) return Fail("build plan");
        if (!CommunityInstallPlanner::VerifyPackage(plan, argv[2], &error)) return Fail("verify package");

        auto bad = candidate;
        bad.version.asset_sha256 = std::string(64, '0');
        CommunityInstallPlan bad_plan;
        if (!CommunityInstallPlanner::Build(bad, bad_plan, &error)) return Fail("build bad plan");
        if (CommunityInstallPlanner::VerifyPackage(bad_plan, argv[2], &error)) return Fail("bad sha accepted");

        auto draft = candidate;
        draft.version.status = L"draft";
        CommunityInstallPlan draft_plan;
        if (CommunityInstallPlanner::Build(draft, draft_plan, &error)) return Fail("draft accepted");
    } catch (const Error& e) {
        return Fail((std::string("ERROR=") + e.code + " " + WideToUtf8(e.message)).c_str());
    }
    std::cout << "PASS community install plan\n";
    return 0;
}
