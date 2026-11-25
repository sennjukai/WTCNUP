#include "community_release_resolver.h"

#include <iostream>
#include <string>

namespace {
int Check(bool ok, const char* message) {
    if (!ok) {
        std::cerr << "FAIL " << message << "\n";
        return 1;
    }
    std::cout << "PASS " << message << "\n";
    return 0;
}
}  // namespace

int main() {
    using namespace wtu;
    CommunityIndexVersion version;
    version.release_tag = L"community-test";
    version.asset_name = L"submission.zip";
    version.asset_size = 4;
    version.asset_sha256 = "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08";
    version.status = L"published";
    Asset asset;
    asset.name = L"submission.zip";
    asset.size = 4;
    asset.digest = L"sha256:" + Utf8ToWide(version.asset_sha256);
    Release release;
    release.tag_name = L"community-test";
    release.assets.push_back(asset);
    Asset matched;
    std::wstring error;
    if (!CommunityReleaseResolver::MatchAsset(release, version, &matched, &error)) {
        std::cerr << "FAIL positive match " << WideToUtf8(error) << "\n";
        return 1;
    }
    std::cout << "PASS exact asset match\n";
    Release duplicate = release;
    duplicate.assets.push_back(asset);
    if (CommunityReleaseResolver::MatchAsset(duplicate, version, &matched, &error)) {
        std::cerr << "FAIL duplicate accepted\n";
        return 1;
    }
    std::cout << "PASS duplicate rejected\n";
    Release missing = release;
    missing.assets.clear();
    if (CommunityReleaseResolver::MatchAsset(missing, version, &matched, &error)) return 1;
    std::cout << "PASS missing rejected\n";
    Release wrong_size = release;
    wrong_size.assets[0].size = 5;
    if (CommunityReleaseResolver::MatchAsset(wrong_size, version, &matched, &error)) return 1;
    std::cout << "PASS size mismatch rejected\n";
    Release wrong_digest = release;
    wrong_digest.assets[0].digest = L"sha256:" L"0000000000000000000000000000000000000000000000000000000000000000";
    if (CommunityReleaseResolver::MatchAsset(wrong_digest, version, &matched, &error)) return 1;
    std::cout << "PASS digest mismatch rejected\n";
    Release wrong_tag = release;
    wrong_tag.tag_name = L"other";
    if (CommunityReleaseResolver::MatchAsset(wrong_tag, version, &matched, &error)) return 1;
    std::cout << "PASS tag mismatch rejected\n";
    CommunityReleaseResolver resolver(CommunityReleaseResolverConfig{});
    CommunityIndexVersion unpublished = version;
    unpublished.status = L"draft";
    CommunityResolvedAsset resolved;
    if (resolver.Resolve(unpublished, resolved, &error)) {
        std::cerr << "FAIL unpublished accepted\n";
        return 1;
    }
    std::cout << "PASS unpublished rejected\n";
    CommunityIndexVersion incomplete = version;
    incomplete.asset_sha256.clear();
    if (resolver.Resolve(incomplete, resolved, &error)) {
        std::cerr << "FAIL incomplete accepted\n";
        return 1;
    }
    std::cout << "PASS incomplete rejected\n";
    return 0;
}
