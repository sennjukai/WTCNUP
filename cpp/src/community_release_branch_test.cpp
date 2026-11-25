#include "community_release_branch.h"

#include <iostream>
#include <string>

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    const std::wstring port = argv[1];
    if (port.empty() || port.find_first_not_of(L"0123456789") != std::wstring::npos) return 2;
    wtu::publisher::ReleaseBranchConfig config;
    config.api_base = L"http://127.0.0.1:" + port;
    config.owner = L"mockowner";
    config.repo = L"mockrepo";
    config.branch = L"approved-packages";
    config.token = L"mock-token";
    config.proxy_mode = wtu::ProxyMode::Direct;
    wtu::publisher::ReleaseBranchUpdater updater(config);
    std::string head;
    std::string error;
    if (!updater.GetHead(&head, &error)) {
        std::cerr << "FAIL head " << error << "\n";
        return 1;
    }
    std::vector<wtu::publisher::ReleaseBranchFile> files = {
        {"CommunityIndex.json", "{\"schema_version\":1,\"index_version\":1,\"authors\":[]}"},
        {"CommunityIndex.sig", "{\"algorithm\":\"ed25519\"}"}};
    std::string new_head;
    if (!updater.UpdateFiles(files, head, "Publish index", &new_head, &error)) {
        std::cerr << "FAIL update " << error << "\n";
        return 1;
    }
    if (new_head == head) {
        std::cerr << "FAIL update did not advance\n";
        return 1;
    }
    // Second call against the old expected head must fail closed.
    if (updater.UpdateFiles(files, head, "Replay", &new_head, &error)) {
        std::cerr << "FAIL stale expected head accepted\n";
        return 1;
    }
    std::cout << "PASS branch update/atomic-conflict " << new_head << "\n";
    return 0;
}
