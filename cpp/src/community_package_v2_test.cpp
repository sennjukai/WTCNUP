#include "community_package_v2.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace wtu::v2;

namespace {

int failures = 0;

void Check(bool condition, const std::string& name) {
    if (condition) {
        std::cout << "PASS " << name << "\n";
    } else {
        std::cerr << "FAIL " << name << "\n";
        ++failures;
    }
}

std::filesystem::path PathFromUtf8(const std::string& value) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(value.data()), value.size()));
#else
    return std::filesystem::u8path(value);
#endif
}

std::string PathToUtf8(const std::filesystem::path& value) {
    const auto text = value.u8string();
    return std::string(text.begin(), text.end());
}

void WriteText(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

class TempDir {
public:
    TempDir() {
        root_ = std::filesystem::temp_directory_path() /
                ("wtcnup-pkg-" + std::to_string(
                     static_cast<unsigned long long>(std::filesystem::file_time_type::clock::now()
                                                         .time_since_epoch().count())));
        std::filesystem::remove_all(root_);
        std::filesystem::create_directories(root_);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(root_, ec);
    }
    const std::filesystem::path& path() const { return root_; }

private:
    std::filesystem::path root_;
};

std::string Quote(const std::string& value) {
    std::string out = "\"";
    for (char ch : value) {
        if (ch == '"' || ch == '\\') out += '\\';
        out += ch;
    }
    out += "\"";
    return out;
}

std::string MakeSubmissionJson(const std::string& csv, const std::string& blk) {
    const std::string csv_sha = Sha256HexV2(csv.data(), csv.size());
    const std::string blk_sha = Sha256HexV2(blk.data(), blk.size());
    std::ostringstream out;
    out << "{\n"
        << "  \"schema_version\": 2,\n"
        << "  \"submission_uid\": \"550e8400-e29b-41d4-a716-446655440000\",\n"
        << "  \"author_name\": \"Alice\",\n"
        << "  \"github_user\": \"alice\",\n"
        << "  \"project_name\": \"Alpha\",\n"
        << "  \"game_version\": \"2.61.0.12\",\n"
        << "  \"translation_version\": \"2.61.0.12_1\",\n"
        << "  \"channel\": \"stable\",\n"
        << "  \"changelog\": \"\",\n"
        << "  \"created_at\": \"2026-11-23T00:00:00Z\",\n"
        << "  \"file_count\": 2,\n"
        << "  \"total_size\": " << (csv.size() + blk.size()) << ",\n"
        << "  \"files\": [\n"
        << "    {\"path\": \"lang/chinese.csv\", \"size\": " << csv.size()
        << ", \"sha256\": " << Quote(csv_sha) << "},\n"
        << "    {\"path\": \"lang/config.blk\", \"size\": " << blk.size()
        << ", \"sha256\": " << Quote(blk_sha) << "}\n"
        << "  ]\n"
        << "}\n";
    return out.str();
}

bool MakeSource(const TempDir& temp, std::string* source_dir) {
    const std::string csv = "key,value\nhello,world\n";
    const std::string blk = "line1\nline2\n";
    const std::filesystem::path source = temp.path() / "source";
    std::filesystem::create_directories(source / "files" / "lang");
    WriteText(source / "submission.json", MakeSubmissionJson(csv, blk));
    WriteText(source / "files" / "lang" / "chinese.csv", csv);
    WriteText(source / "files" / "lang" / "config.blk", blk);
    *source_dir = PathToUtf8(source);
    return true;
}

void TestBuildAndVerify() {
    TempDir temp;
    std::string source;
    MakeSource(temp, &source);
    const std::string zip = PathToUtf8(temp.path() / "submission.zip");
    PackageV2Result built;
    SubmissionV2Error error;
    Check(BuildSubmissionPackageV2(source, zip, &built, &error), "package build");
    if (!error.code.empty()) std::cerr << "BUILD_ERROR " << error.code << " / " << error.field << " / " << error.message << "\n";
    Check(error.code.empty(), "package build no error");
    Check(built.file_count == 2, "package file count");
    Check(built.total_size == 34, "package total size");
    Check(built.zip_size > 0 && built.zip_sha256.size() == 64, "package zip metadata");

    PackageV2VerifyResult verified;
    Check(VerifySubmissionPackageV2(zip, built.zip_sha256, &verified, &error), "package verify");
    Check(error.code.empty(), "package verify no error");
    Check(verified.file_count == 2, "verify file count");
    Check(verified.total_size == 34, "verify total size");
    Check(verified.submission_uid == "550e8400-e29b-41d4-a716-446655440000", "verify uid");

    PackageV2VerifyResult wrong;
    Check(!VerifySubmissionPackageV2(zip, std::string(64, '0'), &wrong, &error),
          "wrong expected zip sha rejected");
    Check(error.code == "COMMUNITY_V2_PACKAGE", "wrong zip sha code");
}

void TestMissingSourceFile() {
    TempDir temp;
    std::string source;
    MakeSource(temp, &source);
    std::filesystem::remove(PathFromUtf8(source) / "files" / "lang" / "config.blk");
    const std::string zip = PathToUtf8(temp.path() / "submission.zip");
    PackageV2Result result;
    SubmissionV2Error error;
    Check(!BuildSubmissionPackageV2(source, zip, &result, &error), "missing source payload rejected");
    Check(error.code == "COMMUNITY_V2_FILE_COUNT" || error.code == "COMMUNITY_V2_SIZE",
          "missing source payload code");
}

void TestStrictJsonDuplicate() {
    TempDir temp;
    std::string source;
    MakeSource(temp, &source);
    const std::filesystem::path submission = PathFromUtf8(source) / "submission.json";
    std::ifstream input(submission, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const std::string needle = "\"schema_version\": 2,";
    const size_t at = text.find(needle);
    if (at != std::string::npos) text.insert(at + needle.size(), " \"schema_version\": 2,");
    WriteText(submission, text);
    const std::string zip = PathToUtf8(temp.path() / "duplicate.zip");
    PackageV2Result result;
    SubmissionV2Error error;
    Check(!BuildSubmissionPackageV2(source, zip, &result, &error), "duplicate JSON key rejected");
    Check(error.code == "COMMUNITY_V2_JSON", "duplicate JSON key code");
}

void TestUnsafeSourcePath() {
    TempDir temp;
    std::string source;
    MakeSource(temp, &source);
    const std::filesystem::path duplicate = PathFromUtf8(source) / "files" / "lang" / "CHINESE.csv";
    WriteText(duplicate, "a,b\nc,d\n");
    const std::string zip = PathToUtf8(temp.path() / "submission.zip");
    PackageV2Result result;
    SubmissionV2Error error;
    Check(!BuildSubmissionPackageV2(source, zip, &result, &error), "extra source file rejected");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc >= 2 && std::wstring(argv[1]) == L"--build" && argc == 4) {
        PackageV2Result result;
        SubmissionV2Error error;
        const std::string source = PathToUtf8(std::filesystem::path(argv[2]));
        const std::string output = PathToUtf8(std::filesystem::path(argv[3]));
        if (!BuildSubmissionPackageV2(source, output, &result, &error)) {
            std::cerr << "FAIL " << error.code << " " << error.field << " " << error.message << "\n";
            return 1;
        }
        std::cout << "PASS " << result.zip_sha256 << " " << result.zip_size << "\n";
        return 0;
    }
    if (argc >= 2 && std::wstring(argv[1]) == L"--verify" && (argc == 3 || argc == 4)) {
        PackageV2VerifyResult result;
        SubmissionV2Error error;
        const std::string path = PathToUtf8(std::filesystem::path(argv[2]));
        const std::string expected = argc == 4 ? PathToUtf8(std::filesystem::path(argv[3])) : std::string();
        if (!VerifySubmissionPackageV2(path, expected, &result, &error)) {
            std::cerr << "FAIL " << error.code << " " << error.field << " " << error.message << "\n";
            return 1;
        }
        std::cout << "PASS " << result.submission_uid << " " << result.file_count << " "
                  << result.total_size << "\n";
        return 0;
    }

    TestBuildAndVerify();
    TestMissingSourceFile();
    TestStrictJsonDuplicate();
    TestUnsafeSourcePath();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "PASS community package v2 core\n";
    return 0;
}
