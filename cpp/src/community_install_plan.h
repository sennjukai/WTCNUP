#pragma once

#include "community_index_adapter.h"
#include "zip.h"

#include <string>

namespace wtu {

struct CommunityInstallPlan {
    CommunityInstallCandidate candidate;
    std::string expected_sha256;
    uint64_t expected_size = 0;
};

// Builds an install plan from a resolved candidate; does not install.
class CommunityInstallPlanner {
public:
    static bool Build(const CommunityInstallCandidate& candidate,
                      CommunityInstallPlan& plan, std::wstring* error = nullptr);

    // Uses the existing VerifyZip gate with expected size + SHA-256.
    static bool VerifyPackage(const CommunityInstallPlan& plan, const std::wstring& zip_path,
                              std::wstring* error = nullptr);
};

}  // namespace wtu
