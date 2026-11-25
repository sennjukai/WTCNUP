#include "community_submission_v2.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <vector>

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

std::string Utf8Path(const std::filesystem::path& path) {
    const auto value = path.u8string();
    return std::string(value.begin(), value.end());
}

class TempDir {
public:
    TempDir() {
        const auto stamp = std::to_string(
            static_cast<unsigned long long>(std::filesystem::file_time_type::clock::now().time_since_epoch().count()));
        root_ = std::filesystem::temp_directory_path() / ("wtcnup-v2-" + stamp);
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

std::filesystem::path PathFromUtf8(const std::string& value) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(value.data()), value.size()));
#else
    return std::filesystem::u8path(value);
#endif
}

std::string WriteFile(const std::filesystem::path& root, const std::string& relative,
                      const std::string& content) {
    const std::filesystem::path target = root / PathFromUtf8(relative);
    std::filesystem::create_directories(target.parent_path());
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.close();
    return Utf8Path(target);
}

SubmissionMetadataV2 Metadata() {
    SubmissionMetadataV2 metadata;
    metadata.author_name = "Alice";
    metadata.github_user = "alice";
    metadata.project_name = "Alpha";
    metadata.game_version = "2.61.0.12";
    metadata.translation_version = "2.61.0.12_1";
    metadata.channel = "stable";
    metadata.changelog = std::string();
    metadata.created_at = "2026-11-23T00:00:00Z";
    metadata.submission_uid = "550e8400-e29b-41d4-a716-446655440000";
    return metadata;
}

SubmissionFileV2 MakeFile(const TempDir& temp, const std::string& path, const std::string& content) {
    SubmissionFileV2 file;
    file.path = path;
    file.full_path = WriteFile(temp.path(), path, content);
    file.size = content.size();
    file.sha256 = Sha256HexV2(content.data(), content.size());
    return file;
}

SubmissionScanV2 Scan(const TempDir& temp, bool include_blk = true) {
    SubmissionScanV2 scan;
    SubmissionFileV2 csv;
    csv.path = "lang/chinese.csv";
    const std::string csv_content = "key,value\nhello,world\n";
    csv.full_path = WriteFile(temp.path(), csv.path, csv_content);
    csv.size = csv_content.size();
    csv.sha256 = Sha256HexV2(csv_content.data(), csv_content.size());
    scan.files.push_back(csv);

    if (include_blk) {
        SubmissionFileV2 blk;
        blk.path = "lang/config.blk";
        const std::string blk_content = "line1\nline2\n";
        blk.full_path = WriteFile(temp.path(), blk.path, blk_content);
        blk.size = blk_content.size();
        blk.sha256 = Sha256HexV2(blk_content.data(), blk_content.size());
        scan.files.push_back(blk);
    }
    scan.file_count = scan.files.size();
    for (const auto& file : scan.files) scan.total_size += file.size;
    return scan;
}

bool Has(const std::string& text, const std::string& needle) {
    return text.find(needle) != std::string::npos;
}

void TestNormalJson() {
    TempDir temp;
    SubmissionMetadataV2 metadata = Metadata();
    metadata.project_id = "alpha";
    SubmissionScanV2 scan = Scan(temp);
    SubmissionV2Error error;
    const std::string json = BuildSubmissionJsonV2(metadata, scan, ProjectIdOutput::Omit, &error);
    Check(!json.empty(), "normal json builds");
    Check(error.code.empty(), "normal json no error");
    Check(Has(json, "\"schema_version\": 2"), "schema version 2");
    Check(Has(json, "\"submission_uid\": \"550e8400-e29b-41d4-a716-446655440000\""), "uid emitted");
    Check(Has(json, "\"project_id\": \"alpha\""), "project id emitted");
    Check(Has(json, "\"channel\": \"stable\""), "stable channel");
    Check(Has(json, "\"changelog\": \"\""), "empty changelog present");
    Check(Has(json, "\"file_count\": 2"), "file count from scan");
    Check(Has(json, "\"total_size\": 34"), "total size from scan");
    Check(Has(json, "lang/chinese.csv"), "csv path emitted");
    Check(Has(json, "lang/config.blk"), "blk path emitted");
    Check(!Has(json, "\"work_name\""), "legacy field absent");
    Check(!Has(json, "\"id\""), "legacy id absent");
}

void TestUuid() {
    std::set<std::string> seen;
    bool format_ok = true;
    for (int i = 0; i < 64; ++i) {
        const std::string uuid = GenerateSubmissionUidV4();
        if (uuid.size() != 36 || uuid[8] != '-' || uuid[13] != '-' || uuid[18] != '-' ||
            uuid[23] != '-' || uuid[14] != '4' ||
            !(uuid[19] == '8' || uuid[19] == '9' || uuid[19] == 'a' || uuid[19] == 'b')) {
            format_ok = false;
        }
        for (char ch : uuid) {
            if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || ch == '-')) format_ok = false;
        }
        seen.insert(uuid);
    }
    Check(format_ok, "uuid v4 format/version/variant");
    Check(seen.size() > 60, "uuid uniqueness sanity");
}

void TestOptionalFields() {
    TempDir temp;
    SubmissionScanV2 scan = Scan(temp);
    SubmissionMetadataV2 metadata = Metadata();
    const std::string omitted = BuildSubmissionJsonV2(metadata, scan);
    Check(!omitted.empty(), "project id omitted builds");
    Check(!Has(omitted, "\"project_id\""), "project id omitted");

    const std::string null_json =
        BuildSubmissionJsonV2(metadata, scan, ProjectIdOutput::Null);
    Check(!null_json.empty(), "project id null builds");
    Check(Has(null_json, "\"project_id\": null"), "project id null emitted");

    metadata.changelog = std::string();
    Check(!BuildSubmissionJsonV2(metadata, scan).empty(), "empty changelog accepted");

    metadata.changelog.reset();
    SubmissionV2Error error;
    Check(BuildSubmissionJsonV2(metadata, scan, ProjectIdOutput::Omit, &error).empty(),
          "missing changelog rejected");
    Check(error.code == "COMMUNITY_V2_CHANGELOG", "missing changelog code");
}

void TestChannelsAndSchema() {
    TempDir temp;
    SubmissionScanV2 scan = Scan(temp);
    SubmissionMetadataV2 metadata = Metadata();
    metadata.channel = "beta";
    Check(!BuildSubmissionJsonV2(metadata, scan).empty(), "beta accepted");
    metadata.channel = "nightly";
    SubmissionV2Error error;
    Check(BuildSubmissionJsonV2(metadata, scan, ProjectIdOutput::Omit, &error).empty(),
          "invalid channel rejected");
    Check(error.code == "COMMUNITY_V2_CHANNEL", "invalid channel code");

    metadata = Metadata();
    metadata.schema_version = 1;
    Check(BuildSubmissionJsonV2(metadata, scan, ProjectIdOutput::Omit, &error).empty(),
          "wrong schema_version rejected");
    Check(error.code == "COMMUNITY_V2_SCHEMA", "wrong schema code");
}

void TestFieldBoundaries() {
    TempDir temp;
    SubmissionScanV2 scan = Scan(temp);
    SubmissionMetadataV2 metadata = Metadata();
    metadata.author_name = std::string(101, 'a');
    SubmissionV2Error error;
    Check(!ValidateSubmissionV2Local(metadata, scan, &error), "author too long rejected");
    Check(error.code == "COMMUNITY_V2_AUTHOR", "author error code");

    metadata = Metadata();
    metadata.project_name = std::string(201, 'p');
    Check(!ValidateSubmissionV2Local(metadata, scan, &error), "project name too long rejected");
    Check(error.code == "COMMUNITY_V2_PROJECT_NAME", "project name error code");

    metadata = Metadata();
    metadata.created_at = "2026-99-99T00:00:00Z";
    Check(!ValidateSubmissionV2Local(metadata, scan, &error), "invalid created_at rejected");
    Check(error.code == "COMMUNITY_V2_CREATED_AT", "created_at error code");

    metadata = Metadata();
    metadata.created_at = "2026-11-23T00:00:00.123456Z";
    Check(ValidateSubmissionV2Local(metadata, scan, &error), "fractional created_at accepted");
}

void TestFileMetadata() {
    TempDir temp;
    SubmissionScanV2 scan = Scan(temp);
    SubmissionMetadataV2 metadata = Metadata();
    SubmissionV2Error error;
    Check(ValidateSubmissionV2Local(metadata, scan, &error), "valid files accepted");

    SubmissionScanV2 bad_count = scan;
    bad_count.file_count = 3;
    Check(!ValidateSubmissionV2Local(metadata, bad_count, &error), "file_count mismatch rejected");
    Check(error.code == "COMMUNITY_V2_FILE_COUNT", "file_count error code");

    SubmissionScanV2 bad_total = scan;
    bad_total.total_size += 1;
    Check(!ValidateSubmissionV2Local(metadata, bad_total, &error), "total_size mismatch rejected");
    Check(error.code == "COMMUNITY_V2_TOTAL_SIZE", "total_size error code");

    SubmissionScanV2 bad_sha = scan;
    bad_sha.files[0].sha256 = std::string(64, '0');
    Check(!ValidateSubmissionV2Local(metadata, bad_sha, &error), "sha mismatch rejected");
    Check(error.code == "COMMUNITY_V2_HASH", "sha error code");

    SubmissionScanV2 bad_size = scan;
    bad_size.files[0].size += 1;
    bad_size.total_size += 1;
    Check(!ValidateSubmissionV2Local(metadata, bad_size, &error), "size mismatch rejected");
    Check(error.code == "COMMUNITY_V2_SIZE", "size error code");
}

void TestPaths() {
    TempDir temp;
    SubmissionScanV2 scan = Scan(temp);
    SubmissionMetadataV2 metadata = Metadata();
    SubmissionV2Error error;

    SubmissionScanV2 traversal = scan;
    traversal.files[0].path = "../evil.csv";
    Check(!ValidateSubmissionV2Local(metadata, traversal, &error), "path traversal rejected");
    Check(error.code == "COMMUNITY_V2_PATH", "path traversal code");

    SubmissionScanV2 uppercase = scan;
    uppercase.files[0].path = "lang/chinese.CSV";
    Check(!ValidateSubmissionV2Local(metadata, uppercase, &error), "uppercase extension rejected");

    SubmissionScanV2 double_ext = scan;
    double_ext.files[0].path = "lang/chinese.csv.exe";
    Check(!ValidateSubmissionV2Local(metadata, double_ext, &error), "double extension rejected");

    SubmissionScanV2 duplicate = scan;
    duplicate.files[1].path = "lang/CHINESE.csv";
    Check(!ValidateSubmissionV2Local(metadata, duplicate, &error), "case-insensitive duplicate rejected");
}

void TestContentAndUnicode() {
    SubmissionV2Error error;
    const std::string comma = "a,b\n1,2\n";
    const std::string semicolon = "a;b\n1;2\n";
    const std::string empty_field = "a,b\n,2\n";
    const std::string one_column = "a\n1\n";
    const std::string bad_nul = std::string("a,b\n1,\0x", 7);
    const std::string too_many_columns =
        std::string("a") + std::string(4096, ',') + "b\n";
    const std::string blk = "line1\nline2\n";
    Check(ValidatePayloadV2("lang/a.csv", comma.data(), comma.size(), &error), "comma csv accepted");
    Check(ValidatePayloadV2("lang/a.csv", semicolon.data(), semicolon.size(), &error), "semicolon csv accepted");
    Check(ValidatePayloadV2("lang/a.csv", empty_field.data(), empty_field.size(), &error), "empty csv field accepted");
    Check(!ValidatePayloadV2("lang/a.csv", one_column.data(), one_column.size(), &error),
          "one column csv rejected");
    Check(error.code == "COMMUNITY_V2_CSV", "one column csv code");
    Check(!ValidatePayloadV2("lang/a.csv", too_many_columns.data(), too_many_columns.size(), &error),
          "too many csv columns rejected");
    Check(!ValidatePayloadV2("lang/a.csv", bad_nul.data(), bad_nul.size(), &error),
          "csv NUL rejected");
    Check(!ValidatePayloadV2("lang/a.blk", blk.data(), 0, &error), "empty blk rejected");
    Check(ValidatePayloadV2("lang/a.blk", blk.data(), blk.size(), &error), "blk accepted");
    const std::string invalid_utf8 = "\xff\xfe";
    Check(!ValidatePayloadV2("lang/a.blk", invalid_utf8.data(), invalid_utf8.size(), &error),
          "invalid utf8 blk rejected");
    const std::string zip_magic = "PK\x03\x04";
    Check(!ValidatePayloadV2("lang/a.csv", zip_magic.data(), zip_magic.size(), &error),
          "zip magic rejected");
    Check(error.code == "COMMUNITY_V2_PAYLOAD", "zip magic code");
    (void)bad_nul;

    TempDir temp;
    SubmissionMetadataV2 metadata = Metadata();
    SubmissionScanV2 nfd;
    nfd.files.push_back(MakeFile(temp, "lang/cafe\xCC\x81.csv", comma));
    nfd.file_count = 1;
    nfd.total_size = nfd.files[0].size;
    Check(!ValidateSubmissionV2Local(metadata, nfd, &error), "non-NFC path rejected");
    Check(error.code == "COMMUNITY_V2_PATH", "non-NFC path code");

    SubmissionScanV2 collision;
    collision.files.push_back(MakeFile(temp, "lang/A.csv", comma));
    collision.files.push_back(MakeFile(temp, "lang/\xEF\xBC\xA1.csv", comma));
    collision.file_count = 2;
    collision.total_size = collision.files[0].size + collision.files[1].size;
    Check(!ValidateSubmissionV2Local(metadata, collision, &error), "NFKC/casefold collision rejected");
    Check(error.code == "COMMUNITY_V2_PATH", "NFKC collision code");

    SubmissionScanV2 prefix;
    SubmissionFileV2 prefix_a;
    prefix_a.path = "lang/A.csv";
    prefix_a.size = 1;
    prefix_a.sha256 = std::string(64, 'a');
    prefix.files.push_back(prefix_a);
    SubmissionFileV2 prefix_b;
    prefix_b.path = "lang/a.csv/other.csv";
    prefix_b.size = 1;
    prefix_b.sha256 = std::string(64, 'b');
    prefix.files.push_back(prefix_b);
    prefix.file_count = 2;
    prefix.total_size = 2;
    Check(!ValidateSubmissionMetadataV2(metadata, prefix, &error), "path prefix collision rejected");
    Check(error.code == "COMMUNITY_V2_PATH", "path prefix collision code");
}

void TestShaVectors() {
    const std::string empty;
    const std::string abc = "abc";
    Check(Sha256HexV2(empty.data(), empty.size()) ==
              "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
          "sha256 empty vector");
    Check(Sha256HexV2(abc.data(), abc.size()) ==
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "sha256 abc vector");

    TempDir temp;
    const std::string content = "key,value\nhello,world\n";
    const std::string path = WriteFile(temp.path(), "x.csv", content);
    bool ok = false;
    const std::string file_sha = Sha256FileHexV2(path, &ok);
    Check(ok && file_sha == Sha256HexV2(content.data(), content.size()), "sha256 file matches memory");
}

}  // namespace

int main() {
    std::cout.setf(std::ios::unitbuf);
    std::cerr.setf(std::ios::unitbuf);
    TestNormalJson();
    TestUuid();
    TestOptionalFields();
    TestChannelsAndSchema();
    TestFieldBoundaries();
    TestFileMetadata();
    TestPaths();
    TestContentAndUnicode();
    TestShaVectors();

    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "PASS community submission v2 core\n";
    return 0;
}
