#include "community_git_v2.h"
#include "community_package_v2.h"
#include "community_pipeline_v2.h"
#include "community_submission_v2.h"

#include <filesystem>
#include <iostream>
#include <string>

using namespace wtu::v2;

namespace {

std::string PathText(const wchar_t* value) {
    const std::filesystem::path path(value);
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

int Fail(const std::string& message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return Fail("commands: git-validate | package-build | package-verify | pipeline | path-validate");
    const std::wstring command = argv[1];
    SubmissionV2Error error;
    if (command == L"path-validate") {
        if (argc != 3) return Fail("usage: path-validate <path>");
        const bool ok = ValidatePathV2(PathText(argv[2]), &error);
        if (!ok) return Fail(error.code + " " + error.message);
        std::cout << "PASS path\n";
        return 0;
    }
    if (command == L"package-build") {
        std::string source;
        std::string output;
        if (argc != 6 || std::wstring(argv[2]) != L"--source" || std::wstring(argv[4]) != L"--out") {
            return Fail("usage: package-build --source <dir> --out <zip>");
        }
        source = PathText(argv[3]);
        output = PathText(argv[5]);
        PackageV2Result result;
        if (!BuildSubmissionPackageV2(source, output, &result, &error)) {
            return Fail(error.code + " " + error.message);
        }
        std::cout << "PASS " << result.zip_sha256 << " " << result.zip_size << "\n";
        return 0;
    }
    if (command == L"package-verify") {
        std::string path;
        std::string expected;
        if (argc < 4 || std::wstring(argv[2]) != L"--zip") return Fail("usage: package-verify --zip <zip> [--sha256 <hex>]");
        path = PathText(argv[3]);
        if (argc == 6 && std::wstring(argv[4]) == L"--sha256") expected = PathText(argv[5]);
        else if (argc != 4) return Fail("usage: package-verify --zip <zip> [--sha256 <hex>]");
        PackageV2VerifyResult result;
        if (!VerifySubmissionPackageV2(path, expected, &result, &error)) {
            return Fail(error.code + " " + error.message);
        }
        std::cout << "PASS " << result.submission_uid << " " << result.file_count << " "
                  << result.total_size << "\n";
        return 0;
    }
    if (command == L"git-validate") {
        std::string repo, base, head, author, branch;
        for (int i = 2; i < argc;) {
            const std::wstring key = argv[i];
            std::string value;
            if (i + 1 >= argc) return Fail("missing argument");
            value = PathText(argv[i + 1]);
            i += 2;
            if (key == L"--repo") repo = value;
            else if (key == L"--base") base = value;
            else if (key == L"--head") head = value;
            else if (key == L"--author") author = value;
            else if (key == L"--branch") branch = value;
            else return Fail("unknown argument");
        }
        GitV2ValidationResult result;
        if (!ValidateGitSubmissionV2(repo, base, head, author, branch, &result, &error)) {
            return Fail(error.code + " " + error.message);
        }
        std::cout << "PASS " << result.uid << " " << result.file_count << " " << result.total_size << "\n";
        return 0;
    }
    if (command == L"pipeline") {
        std::string repo, base, head, author, branch, output;
        for (int i = 2; i < argc;) {
            const std::wstring key = argv[i];
            if (i + 1 >= argc) return Fail("missing argument");
            const std::string value = PathText(argv[i + 1]);
            i += 2;
            if (key == L"--repo") repo = value;
            else if (key == L"--base") base = value;
            else if (key == L"--head") head = value;
            else if (key == L"--author") author = value;
            else if (key == L"--branch") branch = value;
            else if (key == L"--out") output = value;
            else return Fail("unknown argument");
        }
        PipelineV2Result result;
        if (!RunTrustedPipelineV2(repo, base, head, author, branch, output, &result, &error)) {
            return Fail(error.code + " " + error.message);
        }
        std::cout << "PASS " << result.uid << " " << result.file_count << " " << result.total_size
                  << " " << result.zip_sha256 << "\n";
        return 0;
    }
    return Fail("unknown command");
}
