#include "community_index.h"
#include "community_page.h"

#include <iostream>
#include <string>

int wmain(int argc, wchar_t** argv) {
    if (argc < 4) {
        std::cerr << "usage: index sig pub\n";
        return 2;
    }
    std::string public_key;
    if (!wtu::ReadFileUtf8(argv[3], public_key)) return 2;
    while (!public_key.empty() &&
           (public_key.back() == '\r' || public_key.back() == '\n' || public_key.back() == ' ')) {
        public_key.pop_back();
    }
    wtu::CommunityPageModel model;
    std::wstring error;
    if (!model.LoadSignedIndex(argv[1], argv[2], public_key, &error)) {
        std::wcerr << L"FAIL load " << error << L"\n";
        return 1;
    }
    size_t expected = 0;
    const wtu::CommunityIndex parsed = wtu::CommunityIndex::LoadSigned(argv[1], argv[2], public_key);
    for (const auto& author : parsed.authors()) {
        for (const auto& project : author.projects) {
            for (const auto& version : project.versions) {
                if (version.status == L"published") ++expected;
            }
        }
    }
    if (model.projects().size() != expected) {
        std::cerr << "FAIL version count " << model.projects().size() << " != " << expected << "\n";
        return 1;
    }
    for (const auto& project : model.projects()) {
        if (project.mock || project.author_id.empty() || project.channel.empty() ||
            project.release_tag.empty() || project.asset_name.empty() ||
            project.asset_sha256.size() != 64 || project.asset_size == 0) {
            std::cerr << "FAIL incomplete project mapping\n";
            return 1;
        }
    }
    std::cout << "PASS published project mapping versions=" << expected << "\n";
    wtu::CommunityPageModel approved;
    approved.ApplyPublishedIndexFiltered(
        parsed, {L"packages/3d80e037-8c5a-4616-b686-cc7145549637/1/submission.zip",
                 L"packages/5ccd59f0-556f-46c2-bb60-b45b2f95c723/___/submission.zip",
                 L"packages/0130057b-d356-4409-a56b-6c0ff778e527/___/submission.zip",
                 L"packages/c41e13d8-d68a-40b5-ad5a-6a009ec987a2/___/submission.zip",
                 L"packages/e386f30e-21c9-43fa-9a9d-13be9985fa66/1/submission.zip",
                 L"packages/bf819d58-bb0d-41c2-bb93-3abe134c77ba/1/submission.zip"});
    if (approved.projects().size() != 5) {
        std::cerr << "FAIL approved package filter count=" << approved.projects().size() << "\n";
        return 1;
    }
    for (const auto& project : approved.projects()) {
        if (project.name.find(L'?') != std::wstring::npos ||
            project.version.find(L'?') != std::wstring::npos) {
            std::cerr << "FAIL corrupted project shown\n";
            return 1;
        }
    }
    std::cout << "PASS approved package filter count=5 (question-mark record hidden)\n";
    return 0;
}
