#include "community_release_github.h"

#include "common.h"

#include <iostream>
#include <string>

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    const std::wstring port = argv[1];
    if (port.empty() || port.find_first_not_of(L"0123456789") != std::wstring::npos) return 2;
    wtu::publisher::GitHubReleaseConfig config;
    config.api_base = L"http://127.0.0.1:" + port;
    config.owner = L"mockowner";
    config.repo = L"mockrepo";
    config.token = L"mock-token-never-real";
    config.proxy_mode = wtu::ProxyMode::Direct;
    config.timeout_seconds = 10;
    config.connect_timeout_seconds = 5;
    wtu::publisher::GitHubReleasePublisher publisher(config);
    std::string error;
    wtu::publisher::GitHubReleaseInfo release;
    if (!publisher.EnsureRelease(L"community-test-1", L"Community test", L"body", &release, &error)) {
        std::cerr << "FAIL ensure " << error << "\n";
        return 1;
    }
    const std::string bytes = "PK\x03\x04review-release-bytes";
    const std::string sha = wtu::Sha256Hex(bytes.data(), bytes.size());
    if (!publisher.PublishAsset(L"community-test-1", L"submission.zip", bytes, sha, &release, &error)) {
        std::cerr << "FAIL publish " << error << "\n";
        return 1;
    }
    if (!publisher.PublishAsset(L"community-test-1", L"submission.zip", bytes, sha, &release, &error)) {
        std::cerr << "FAIL idempotent " << error << "\n";
        return 1;
    }
    std::cout << "PASS release/idempotent " << release.id << " " << sha << "\n";
    return 0;
}
