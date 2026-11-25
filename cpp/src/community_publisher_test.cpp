#include "community_publisher.h"

#include "common.h"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <string>

namespace {
int Fail(const std::string& message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    std::string repo;
    std::string base;
    std::string head;
    std::string uid = "550e8400-e29b-41d4-a716-446655440000";
    std::string author = "alice";
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::wstring key = argv[i];
        const std::string value = wtu::WideToUtf8(argv[i + 1]);
        if (key == L"--repo") repo = value;
        else if (key == L"--base") base = value;
        else if (key == L"--head") head = value;
        else if (key == L"--uid") uid = value;
        else if (key == L"--author") author = value;
        else return Fail("unknown argument");
    }
    if (repo.empty() || base.empty() || head.empty()) {
        return Fail("usage: --repo <path> --base <sha> --head <sha> [--uid] [--author]");
    }

    wtu::publisher::PublicationState state{};
    for (const char* name : {"RECEIVED", "VALIDATED", "PUBLISHED", "VALIDATION_FAILED"}) {
        if (!wtu::publisher::ParsePublicationState(name, &state)) return Fail("parse state");
        if (std::string(wtu::publisher::PublicationStateName(state)) != name) return Fail("state roundtrip");
    }

    wtu::publisher::PublisherConfig config;
    config.repository_path = repo;
    wtu::publisher::TrustedPublisher publisher(config);
    wtu::publisher::MergedSubmissionInput input;
    input.repository_path = repo;
    input.base_sha = base;
    input.merge_sha = head;
    input.submission_uid = uid;
    input.pr_author = author;
    input.pr_number = 12;

    wtu::v2::SubmissionV2Error error;
    wtu::publisher::PublisherResult result = publisher.ValidateMerged(input, &error);
    if (result.state != wtu::publisher::PublicationState::Validated) {
        std::cerr << "FAIL merged validation: " << result.code << " " << result.message << "\n";
        return 1;
    }
    std::cout << "PASS merged " << result.validation.submission_uid << " "
              << result.validation.file_count << " " << result.validation.total_size << "\n";

    const std::string zip = "publisher-test-submission.zip";
    result = publisher.BuildPackage(input, zip, &error);
    if (result.state != wtu::publisher::PublicationState::PackageReady) {
        std::cerr << "FAIL package: " << result.code << " " << result.message << "\n";
        return 1;
    }
    if (result.package.zip_sha256.size() != 64 || result.package.zip_size == 0 ||
        !std::filesystem::exists(zip)) {
        return Fail("package result invalid");
    }
    std::cout << "PASS package " << result.package.zip_sha256 << " " << result.package.zip_size << "\n";
    std::filesystem::remove(zip);

    wtu::publisher::MergedSubmissionInput bad = input;
    bad.submission_uid = "650e8400-e29b-41d4-a716-446655440001";
    result = publisher.ValidateMerged(bad, &error);
    if (result.state == wtu::publisher::PublicationState::Validated) {
        return Fail("wrong UID accepted");
    }
    std::cout << "PASS wrong UID rejected " << result.code << "\n";

    bad = input;
    bad.base_sha = head;
    result = publisher.ValidateMerged(bad, &error);
    if (result.state == wtu::publisher::PublicationState::Validated) {
        return Fail("wrong base accepted");
    }
    std::cout << "PASS wrong base rejected " << result.code << "\n";
    return 0;
}
