#include "community_pipeline_v2.h"

#include <filesystem>
#include <iostream>
#include <string>

using namespace wtu::v2;

namespace {
std::string Utf8Path(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}
int Fail(const std::string& text) {
    std::cerr << "FAIL " << text << "\n";
    return 1;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    std::string repo;
    std::string base;
    std::string head;
    std::string author;
    std::string branch;
    std::string output;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::wstring key = argv[i];
        const std::string value = Utf8Path(std::filesystem::path(argv[i + 1]));
        if (key == L"--repo") repo = value;
        else if (key == L"--base") base = value;
        else if (key == L"--head") head = value;
        else if (key == L"--author") author = value;
        else if (key == L"--branch") branch = value;
        else if (key == L"--out") output = value;
        else return Fail("unknown argument");
    }
    if (repo.empty() || base.empty() || head.empty() || author.empty() ||
        branch.empty() || output.empty()) {
        return Fail("usage: --repo --base --head --author --branch --out");
    }
    SubmissionV2Error error;
    PipelineV2Result result;
    if (!RunTrustedPipelineV2(repo, base, head, author, branch, output, &result, &error)) {
        std::cerr << "FAIL " << error.code << " " << error.field << " " << error.message << "\n";
        return 1;
    }
    std::cout << "PASS " << result.uid << " " << result.file_count << " " << result.total_size
              << " " << result.zip_sha256 << "\n";
    return 0;
}
