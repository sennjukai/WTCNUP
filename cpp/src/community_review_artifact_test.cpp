#include "community_review_artifact.h"

#include "common.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
int Fail(const std::string& message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}
}  // namespace

int main() {
    using namespace wtu::publisher;
    const std::string package = "PK\x03\x04review-artifact-bytes";
    const std::string package_path = "review-artifact-test.zip";
    std::ofstream out(package_path, std::ios::binary | std::ios::trunc);
    out.write(package.data(), (std::streamsize)package.size());
    out.close();

    PackageManifest manifest;
    manifest.submission_uid = "550e8400-e29b-41d4-a716-446655440000";
    manifest.pull_request_number = 11;
    manifest.pull_request_head_sha = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    manifest.pull_request_base_sha = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    manifest.source_tree_identity = "cccccccccccccccccccccccccccccccccccccccc";
    manifest.artifact_id = 123456;
    manifest.workflow_run_id = 987654;
    manifest.workflow_run_attempt = 1;
    manifest.package_name = "submission.zip";
    manifest.package_size = package.size();
    manifest.package_sha256 = wtu::Sha256Hex(package.data(), package.size());
    manifest.builder_version = "test-1";
    const std::string manifest_text = BuildPackageManifestJson(manifest);
    PackageManifest parsed;
    std::string error;
    if (!ParsePackageManifest(manifest_text, &parsed, &error)) return Fail(error);
    if (parsed.package_sha256 != manifest.package_sha256) return Fail("manifest parse");

    ReviewArtifact artifact;
    artifact.identity.repository_id = 999;
    artifact.identity.pull_request_number = manifest.pull_request_number;
    artifact.identity.submission_uid = manifest.submission_uid;
    artifact.identity.pull_request_head_sha = manifest.pull_request_head_sha;
    artifact.identity.pull_request_base_sha = manifest.pull_request_base_sha;
    artifact.identity.source_tree_identity = manifest.source_tree_identity;
    artifact.identity.artifact_id = manifest.artifact_id;
    artifact.identity.workflow_run_id = manifest.workflow_run_id;
    artifact.identity.workflow_run_attempt = manifest.workflow_run_attempt;
    artifact.identity.package_sha256 = manifest.package_sha256;
    artifact.identity.package_size = manifest.package_size;
    artifact.identity.builder_version = manifest.builder_version;
    artifact.identity.schema_version = manifest.schema_version;
    if (!ComputeManifestSha256(manifest_text, &artifact.identity.manifest_sha256)) return Fail("manifest sha");

    if (!VerifyReviewArtifact(artifact, parsed, manifest.pull_request_head_sha, package_path, &error)) {
        return Fail(error);
    }
    ReviewArtifact stale = artifact;
    if (EvaluateReviewArtifactStatus(stale, "dddddddddddddddddddddddddddddddddddddddd") !=
        ReviewArtifactStatus::Stale) {
        return Fail("stale status");
    }
    stale.status = ReviewArtifactStatus::Stale;
    if (VerifyReviewArtifact(stale, parsed, manifest.pull_request_head_sha, package_path, &error)) {
        return Fail("stale artifact accepted");
    }
    PackageManifest wrong = parsed;
    wrong.package_sha256 = "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee";
    if (VerifyReviewArtifact(artifact, wrong, manifest.pull_request_head_sha, package_path, &error)) {
        return Fail("wrong package hash accepted");
    }
    ReviewArtifact wrong_manifest = artifact;
    wrong_manifest.identity.manifest_sha256 = "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff";
    if (VerifyReviewArtifact(wrong_manifest, parsed, manifest.pull_request_head_sha, package_path, &error)) {
        return Fail("wrong manifest hash accepted");
    }
    std::filesystem::remove(package_path);
    std::cout << "PASS review artifact identity/manifest/package-binding/stale\n";
    return 0;
}
