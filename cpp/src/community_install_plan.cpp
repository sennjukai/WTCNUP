#include "community_install_plan.h"

namespace wtu {

bool CommunityInstallPlanner::Build(const CommunityInstallCandidate& candidate,
                                    CommunityInstallPlan& plan, std::wstring* error) {
    if (candidate.version.release_tag.empty() || candidate.installed_key.empty()) {
        if (error) *error = L"candidate is incomplete";
        return false;
    }
    if (candidate.version.status != L"published") {
        if (error) *error = L"version is not published";
        return false;
    }
    if (candidate.version.channel != L"stable" && candidate.version.channel != L"beta") {
        if (error) *error = L"unsupported channel";
        return false;
    }
    if (candidate.version.asset_sha256.size() != 64 || candidate.version.asset_size == 0) {
        if (error) *error = L"invalid asset digest/size";
        return false;
    }
    plan.candidate = candidate;
    plan.expected_sha256 = candidate.version.asset_sha256;
    plan.expected_size = candidate.version.asset_size;
    return true;
}

bool CommunityInstallPlanner::VerifyPackage(const CommunityInstallPlan& plan,
                                            const std::wstring& zip_path,
                                            std::wstring* error) {
    try {
        VerifyReport report = VerifyZip(zip_path, (int64_t)plan.expected_size,
                                        plan.expected_sha256);
        if (!report.ok || !report.size_checked || !report.hash_checked) {
            if (error) *error = L"ZIP verification failed";
            return false;
        }
        return true;
    } catch (const Error& e) {
        if (error) *error = e.message;
        return false;
    }
}

}  // namespace wtu
