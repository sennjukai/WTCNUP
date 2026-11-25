#include "community_review_artifact.h"

#include "common.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace wtu::publisher {
namespace {

bool Fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}
bool IsLowerHex(const std::string& value, size_t size) {
    if (value.size() != size) return false;
    for (char ch : value) {
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
    }
    return true;
}
std::string S(const Json& object, const char* key) {
    const Json* value = object.find(key);
    return value && value->is_string() ? value->as_string() : std::string();
}
int64_t I(const Json& object, const char* key) {
    const Json* value = object.find(key);
    return value && value->is_number() ? value->as_int() : 0;
}
bool ValidManifest(const PackageManifest& m) {
    return m.manifest_version == 1 && m.schema_version == 2 &&
           !m.submission_uid.empty() && m.pull_request_number > 0 &&
           IsLowerHex(m.pull_request_head_sha, 40) &&
           IsLowerHex(m.pull_request_base_sha, 40) &&
           (IsLowerHex(m.source_tree_identity, 40) || IsLowerHex(m.source_tree_identity, 64)) &&
           m.artifact_id > 0 && m.workflow_run_id > 0 && m.workflow_run_attempt > 0 &&
           m.package_name == "submission.zip" && IsLowerHex(m.package_sha256, 64) &&
           m.package_size > 0 && !m.builder_version.empty();
}
}  // namespace

bool ParsePackageManifest(const std::string& text, PackageManifest* manifest,
                          std::string* error) {
    if (!manifest) return Fail(error, "manifest output is null");
    std::string parse_error;
    Json root = Json::parse(text, &parse_error);
    if (!parse_error.empty() || !root.is_object()) return Fail(error, "invalid manifest JSON");
    PackageManifest m;
    m.manifest_version = (int)I(root, "manifest_version");
    m.submission_uid = S(root, "submission_uid");
    m.pull_request_number = (int)I(root, "pull_request_number");
    m.pull_request_head_sha = S(root, "pull_request_head_sha");
    m.pull_request_base_sha = S(root, "pull_request_base_sha");
    m.source_tree_identity = S(root, "source_tree_identity");
    m.artifact_id = (uint64_t)std::max<int64_t>(0, I(root, "artifact_id"));
    m.workflow_run_id = (uint64_t)std::max<int64_t>(0, I(root, "workflow_run_id"));
    m.workflow_run_attempt = (int)I(root, "workflow_run_attempt");
    m.package_name = S(root, "package_name");
    m.package_sha256 = S(root, "package_sha256");
    m.package_size = (uint64_t)std::max<int64_t>(0, I(root, "package_size"));
    m.builder_version = S(root, "builder_version");
    m.schema_version = (int)I(root, "schema_version");
    if (!ValidManifest(m)) return Fail(error, "invalid package manifest fields");
    *manifest = std::move(m);
    return true;
}

std::string BuildPackageManifestJson(const PackageManifest& manifest) {
    Json root = Json::MakeObject();
    root.set("manifest_version", Json(manifest.manifest_version));
    root.set("submission_uid", Json(manifest.submission_uid));
    root.set("pull_request_number", Json(manifest.pull_request_number));
    root.set("pull_request_head_sha", Json(manifest.pull_request_head_sha));
    root.set("pull_request_base_sha", Json(manifest.pull_request_base_sha));
    root.set("source_tree_identity", Json(manifest.source_tree_identity));
    root.set("artifact_id", Json((int64_t)manifest.artifact_id));
    root.set("workflow_run_id", Json((int64_t)manifest.workflow_run_id));
    root.set("workflow_run_attempt", Json(manifest.workflow_run_attempt));
    root.set("package_name", Json(manifest.package_name));
    root.set("package_sha256", Json(manifest.package_sha256));
    root.set("package_size", Json((int64_t)manifest.package_size));
    root.set("builder_version", Json(manifest.builder_version));
    root.set("schema_version", Json(manifest.schema_version));
    return root.dump(true);
}

ReviewArtifactStatus EvaluateReviewArtifactStatus(const ReviewArtifact& artifact,
                                                  const std::string& current_pr_head_sha) {
    return artifact.identity.pull_request_head_sha == current_pr_head_sha
        ? artifact.status
        : ReviewArtifactStatus::Stale;
}

bool ComputeManifestSha256(const std::string& manifest_raw, std::string* sha256) {
    if (!sha256) return false;
    *sha256 = Sha256Hex(manifest_raw.data(), manifest_raw.size());
    return sha256->size() == 64;
}

bool VerifyReviewArtifact(const ReviewArtifact& artifact,
                          const PackageManifest& manifest,
                          const std::string& current_pr_head_sha,
                          const std::string& package_path,
                          std::string* error) {
    if (EvaluateReviewArtifactStatus(artifact, current_pr_head_sha) != ReviewArtifactStatus::Valid) {
        return Fail(error, "review artifact is stale for the current PR head");
    }
    const auto& identity = artifact.identity;
    if (!ValidManifest(manifest)) return Fail(error, "invalid manifest");
    if (!IsLowerHex(identity.manifest_sha256, 64)) {
        return Fail(error, "artifact manifest SHA-256 is invalid");
    }
    if (identity.pull_request_number != manifest.pull_request_number ||
        identity.submission_uid != manifest.submission_uid ||
        identity.pull_request_head_sha != manifest.pull_request_head_sha ||
        identity.pull_request_base_sha != manifest.pull_request_base_sha ||
        identity.source_tree_identity != manifest.source_tree_identity ||
        identity.artifact_id != manifest.artifact_id ||
        identity.workflow_run_id != manifest.workflow_run_id ||
        identity.workflow_run_attempt != manifest.workflow_run_attempt ||
        identity.package_sha256 != manifest.package_sha256 ||
        identity.package_size != manifest.package_size ||
        identity.builder_version != manifest.builder_version ||
        identity.schema_version != manifest.schema_version) {
        return Fail(error, "artifact identity does not match manifest");
    }
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(Utf8ToWide(package_path), bytes)) return Fail(error, "cannot read package");
    if (bytes.size() != manifest.package_size) return Fail(error, "package size mismatch");
    if (Sha256Hex(bytes.data(), bytes.size()) != manifest.package_sha256) {
        return Fail(error, "package SHA-256 mismatch");
    }
    std::string manifest_sha;
    if (!ComputeManifestSha256(BuildPackageManifestJson(manifest), &manifest_sha) ||
        manifest_sha != identity.manifest_sha256) {
        return Fail(error, "manifest SHA-256 mismatch");
    }
    return true;
}

}  // namespace wtu::publisher
