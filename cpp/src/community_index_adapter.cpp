#include "community_index_adapter.h"

#include <vector>

namespace wtu {

std::wstring CommunityIndexAdapter::InstalledKey(const std::wstring& author_id,
                                                 const std::wstring& project_id,
                                                 const std::wstring& channel) {
    return L"community:" + author_id + L":" + project_id + L":" + channel;
}

CommunityInstallCandidate CommunityIndexAdapter::ResolveInstall(
    const CommunityIndex& index, const std::wstring& author_id,
    const std::wstring& project_id, const std::wstring& channel,
    const std::wstring& translation_version,
    const std::map<std::wstring, std::wstring>& installed_versions,
    std::wstring* error) {
    auto found = index.Resolve(author_id, project_id, channel, translation_version, error);
    if (!found) return CommunityInstallCandidate{};
    CommunityInstallCandidate result;
    result.version = *found;
    result.installed_key = InstalledKey(author_id, project_id, channel);
    result.legacy_key = author_id;
    auto installed = installed_versions.find(result.installed_key);
    if (installed != installed_versions.end()) result.installed_version = installed->second;
    result.needs_install = result.installed_version != result.version.translation_version;
    return result;
}

bool CommunityIndexAdapter::VerifyAsset(const std::wstring& path,
                                        const CommunityIndexVersion& version,
                                        std::wstring* error) {
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        if (error) *error = L"asset read failed";
        return false;
    }
    if ((uint64_t)bytes.size() != version.asset_size) {
        if (error) *error = L"asset size mismatch";
        return false;
    }
    if (Sha256Hex(bytes.data(), bytes.size()) != version.asset_sha256) {
        if (error) *error = L"asset SHA-256 mismatch";
        return false;
    }
    return true;
}

}  // namespace wtu
