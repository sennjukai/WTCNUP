#pragma once

#include <cstdint>
#include <string>

namespace wtu::publisher {

// Review Artifact Binding: a publication may only consume the exact ZIP that
// was produced for a specific PR head by the trusted review workflow.

enum class ReviewArtifactStatus { Valid, Stale };

struct ReviewArtifactIdentity {
    uint64_t repository_id = 0;
    int pull_request_number = 0;
    std::string submission_uid;
    std::string pull_request_head_sha;
    std::string pull_request_base_sha;
    std::string source_tree_identity;
    uint64_t artifact_id = 0;
    uint64_t workflow_run_id = 0;
    int workflow_run_attempt = 1;
    std::string package_sha256;
    uint64_t package_size = 0;
    std::string manifest_sha256;
    std::string builder_version;
    int schema_version = 2;
    std::string created_at;
};

struct PackageManifest {
    int manifest_version = 1;
    std::string submission_uid;
    int pull_request_number = 0;
    std::string pull_request_head_sha;
    std::string pull_request_base_sha;
    std::string source_tree_identity;
    uint64_t artifact_id = 0;
    uint64_t workflow_run_id = 0;
    int workflow_run_attempt = 1;
    std::string package_name;
    std::string package_sha256;
    uint64_t package_size = 0;
    std::string builder_version;
    int schema_version = 2;
};

struct ReviewArtifact {
    ReviewArtifactIdentity identity;
    ReviewArtifactStatus status = ReviewArtifactStatus::Valid;
};

bool ParsePackageManifest(const std::string& text, PackageManifest* manifest,
                          std::string* error = nullptr);
std::string BuildPackageManifestJson(const PackageManifest& manifest);

ReviewArtifactStatus EvaluateReviewArtifactStatus(const ReviewArtifact& artifact,
                                                  const std::string& current_pr_head_sha);

// Checks identity, current head, manifest hash, exact package bytes and size.
bool VerifyReviewArtifact(const ReviewArtifact& artifact,
                          const PackageManifest& manifest,
                          const std::string& current_pr_head_sha,
                          const std::string& package_path,
                          std::string* error = nullptr);

bool ComputeManifestSha256(const std::string& manifest_raw, std::string* sha256);

}  // namespace wtu::publisher
