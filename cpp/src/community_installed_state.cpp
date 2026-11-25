#include "community_installed_state.h"

#include "common.h"

namespace wtu {

CommunityInstalledState CommunityInstalledState::Load(const std::wstring& path) {
    CommunityInstalledState state;
    if (!PathExists(path)) return state;
    std::string text;
    if (!ReadFileUtf8(path, text)) throw MakeError(L"无法读取已安装状态。", "COMMUNITY_STATE");
    std::string error;
    Json root = Json::parse(text, &error);
    if (!error.empty() || !root.is_object()) throw MakeError(L"已安装状态不是合法 JSON。", "COMMUNITY_STATE");
    const Json* version = root.find("schema_version");
    const Json* records = root.find("records");
    if (!version || !version->is_number() || version->as_int() != 1 ||
        !records || !records->is_object())
        throw MakeError(L"已安装状态版本/结构不支持。", "COMMUNITY_STATE");
    for (const auto& [key, value] : records->fields()) {
        if (!value.is_object()) throw MakeError(L"已安装状态记录无效。", "COMMUNITY_STATE");
        const Json* release = value.find("release");
        const Json* installed = value.find("installed_at");
        if (!release || !release->is_string()) throw MakeError(L"已安装状态缺 release。", "COMMUNITY_STATE");
        CommunityInstalledRecord record;
        record.release = release->as_wstring();
        record.installed_at = installed && installed->is_string() ? installed->as_wstring() : std::wstring();
        state.records_[Utf8ToWide(key)] = std::move(record);
    }
    return state;
}

bool CommunityInstalledState::Get(const std::wstring& key, CommunityInstalledRecord& out) const {
    auto it = records_.find(key);
    if (it == records_.end()) return false;
    out = it->second;
    return true;
}

void CommunityInstalledState::Set(const std::wstring& key, CommunityInstalledRecord record) {
    records_[key] = std::move(record);
}

void CommunityInstalledState::Save(const std::wstring& path) const {
    Json root = Json::MakeObject();
    root.set("schema_version", Json(1));
    Json records = Json::MakeObject();
    for (const auto& [key, value] : records_) {
        Json item = Json::MakeObject();
        item.set("release", Json(WideToUtf8(value.release)));
        item.set("installed_at", Json(WideToUtf8(value.installed_at)));
        records.set(WideToUtf8(key), std::move(item));
    }
    root.set("records", std::move(records));
    WriteFileUtf8Atomic(path, root.dump(true));
}

}  // namespace wtu
