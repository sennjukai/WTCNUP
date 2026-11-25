#include "community_current_state.h"

#include "common.h"
#include "update.h"

namespace wtu {

std::wstring CommunityCurrentStatePath() {
    return JoinPath(AppDataDir(), L"community-current.json");
}

bool LoadCommunityCurrentState(CommunityCurrentState& out) {
    std::string text;
    if (!ReadFileUtf8(CommunityCurrentStatePath(), text)) return false;
    std::string parse_error;
    Json value = Json::parse(text, &parse_error);
    if (!parse_error.empty() || !value.is_object()) return false;
    CommunityCurrentState state;
    state.author_id = value.at("author_id").as_wstring();
    state.author_name = value.at("author_name").as_wstring();
    state.project_id = value.at("project_id").as_wstring();
    state.project_name = value.at("project_name").as_wstring();
    state.channel = value.at("channel").as_wstring();
    state.translation_version = value.at("translation_version").as_wstring();
    state.release_tag = value.at("release_tag").as_wstring();
    state.asset_name = value.at("asset_name").as_wstring();
    state.asset_sha256 = value.at("asset_sha256").as_string();
    state.asset_size = (uint64_t)value.at("asset_size").as_int();
    if (state.author_id.empty() || state.project_id.empty() || state.translation_version.empty() ||
        state.release_tag.empty() || state.asset_name.empty() || state.asset_sha256.size() != 64 ||
        state.asset_size == 0) {
        return false;
    }
    out = std::move(state);
    return true;
}

bool SaveCommunityCurrentState(const CommunityCurrentState& state) {
    EnsureDir(AppDataDir());
    Json value = Json::MakeObject();
    value.set("author_id", Json(WideToUtf8(state.author_id)));
    value.set("author_name", Json(WideToUtf8(state.author_name)));
    value.set("project_id", Json(WideToUtf8(state.project_id)));
    value.set("project_name", Json(WideToUtf8(state.project_name)));
    value.set("channel", Json(WideToUtf8(state.channel)));
    value.set("translation_version", Json(WideToUtf8(state.translation_version)));
    value.set("release_tag", Json(WideToUtf8(state.release_tag)));
    value.set("asset_name", Json(WideToUtf8(state.asset_name)));
    value.set("asset_sha256", Json(state.asset_sha256));
    value.set("asset_size", Json((int64_t)state.asset_size));
    try {
        WriteFileUtf8Atomic(CommunityCurrentStatePath(), value.dump(true));
        return true;
    } catch (...) {
        return false;
    }
}

bool IsCommunityCurrentState(const std::wstring& game_path, CommunityCurrentState* out) {
    CommunityCurrentState state;
    if (!LoadCommunityCurrentState(state)) return false;
    if (game_path.empty()) return false;
    Json marker;
    if (!ReadMarkerInfo(game_path, marker)) return false;
    const std::wstring marker_author = Trim(marker.at("author").as_wstring());
    const std::wstring marker_release = Trim(marker.at("release").as_wstring());
    if (marker_author.empty() || IEquals(marker_author, L"official")) return false;
    if (!IEquals(marker_author, state.author_id)) return false;
    if (marker_release != state.translation_version && marker_release != state.release_tag) {
        return false;
    }
    if (out) *out = std::move(state);
    return true;
}

}  // namespace wtu
