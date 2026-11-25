#include "community_config_bridge.h"

namespace wtu {

void CommunityConfigBridge::ToState(const Config& config, CommunityInstalledState& state) {
    for (const auto& [key, record] : config.installed_versions) {
        state.Set(key, {record.release, record.installed_at});
    }
}

bool CommunityConfigBridge::FindCommunity(const Config& config, const std::wstring& author_id,
                                          const std::wstring& project_id,
                                          const std::wstring& channel,
                                          InstalledVersionRecord& out) {
    auto it = config.installed_versions.find(CommunityKey(author_id, project_id, channel));
    if (it == config.installed_versions.end()) return false;
    out = it->second;
    return true;
}

void CommunityConfigBridge::CommitCommunity(Config& config,
                                            const CommunityInstallCandidate& candidate,
                                            const std::wstring& installed_at) {
    config.installed_versions[candidate.installed_key] = {
        candidate.version.translation_version, installed_at};
}

std::wstring CommunityConfigBridge::CommunityKey(const std::wstring& author_id,
                                                 const std::wstring& project_id,
                                                 const std::wstring& channel) {
    return L"community:" + author_id + L":" + project_id + L":" + channel;
}

}  // namespace wtu
