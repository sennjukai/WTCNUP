#include "community_state_flow.h"

namespace wtu {

bool CommunityStateFlow::Evaluate(const std::wstring& index_root, const std::wstring& state_path,
                                  const std::wstring& author_id, const std::wstring& project_id,
                                  const std::wstring& channel,
                                  const std::wstring& translation_version,
                                  CommunityStateDecision& out, std::wstring* error) {
    try {
        CommunityInstalledState state = CommunityInstalledState::Load(state_path);
        std::map<std::wstring, std::wstring> installed;
        for (const auto& [key, record] : state.records()) installed[key] = record.release;
        CommunityIndex index = CommunityIndex::Load(index_root);
        auto candidate = CommunityIndexAdapter::ResolveInstall(
            index, author_id, project_id, channel, translation_version, installed, error);
        if (candidate.version.release_tag.empty()) return false;
        out.found = true;
        out.needs_install = candidate.needs_install;
        out.installed_key = candidate.installed_key;
        out.local_version = candidate.installed_version;
        out.version = candidate.version;
        return true;
    } catch (const Error& e) {
        if (error) *error = e.message;
        return false;
    }
}

bool CommunityStateFlow::Commit(const std::wstring& state_path,
                                const CommunityInstallCandidate& candidate,
                                const std::wstring& installed_at, std::wstring* error) {
    try {
        CommunityInstalledState state = CommunityInstalledState::Load(state_path);
        state.Set(candidate.installed_key, {candidate.version.translation_version, installed_at});
        state.Save(state_path);
        return true;
    } catch (const Error& e) {
        if (error) *error = e.message;
        return false;
    }
}

}  // namespace wtu
