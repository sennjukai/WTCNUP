#include "community_install_rollback.h"

#include "common.h"
#include "update.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <set>
#include <vector>

namespace wtu {
namespace {

std::wstring NormalizeRelative(const std::filesystem::path& path) {
    std::wstring text = path.wstring();
    std::replace(text.begin(), text.end(), L'\\', L'/');
    return text;
}

std::wstring TargetPath(const std::wstring& game_path, const std::wstring& relative) {
    std::filesystem::path result(game_path);
    for (const auto& part : std::filesystem::path(relative)) result /= part;
    return result.wstring();
}

bool SnapshotFile(const std::wstring& source, const std::wstring& destination) {
    std::error_code ec;
    EnsureDir(std::filesystem::path(destination).parent_path().wstring());
    std::filesystem::copy_file(std::filesystem::path(source), std::filesystem::path(destination),
                               std::filesystem::copy_options::overwrite_existing, ec);
    return !ec;
}

std::wstring LastPathFile() {
    return JoinPath(AppDataDir(), L"last-community-rollback.txt");
}

bool AddOverwrite(const std::wstring& game_path, const std::wstring& relative,
                  const std::wstring& backup_files, std::set<std::wstring>& overwritten,
                  std::wstring* error) {
    if (!overwritten.insert(relative).second) return true;
    const std::wstring target = TargetPath(game_path, relative);
    if (!IsFile(target)) return true;
    const std::wstring backup = TargetPath(backup_files, relative);
    if (!SnapshotFile(target, backup)) {
        if (error) *error = L"无法备份文件：" + relative;
        return false;
    }
    return true;
}

}  // namespace

std::wstring LastCommunityInstallSnapshotPath() {
    std::string text;
    if (!ReadFileUtf8(LastPathFile(), text)) return std::wstring();
    return Utf8ToWide(Trim(text));
}

bool CreateCommunityInstallSnapshot(const std::wstring& game_path,
                                    const std::wstring& source_root,
                                    CommunityInstallSnapshot& out,
                                    std::wstring* error) {
    if (error) error->clear();
    out = CommunityInstallSnapshot{};
    if (!IsDirectory(game_path) || !IsDirectory(source_root)) {
        if (error) *error = L"游戏目录或待安装目录不存在。";
        return false;
    }
    const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                           .count();
    const std::wstring root = JoinPath(AppDataDir(), L"community-rollback\\" + std::to_wstring(stamp));
    const std::wstring backup_files = JoinPath(root, L"files");
    const std::wstring backup_meta = JoinPath(root, L"meta");
    EnsureDir(root);
    EnsureDir(backup_files);
    EnsureDir(backup_meta);

    std::vector<std::wstring> added;
    std::set<std::wstring> overwritten;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(
             std::filesystem::path(source_root),
             std::filesystem::directory_options::skip_permission_denied, ec), end;
         it != end && !ec; it.increment(ec)) {
        if (!it->is_regular_file(ec) || ec) continue;
        const auto relative = std::filesystem::relative(it->path(), std::filesystem::path(source_root), ec);
        if (ec) {
            if (error) *error = L"无法计算待安装文件路径。";
            return false;
        }
        const std::wstring rel = NormalizeRelative(relative);
        if (rel.empty() || rel.find(L"..") != std::wstring::npos) {
            if (error) *error = L"待安装文件路径不安全。";
            return false;
        }
        const std::wstring target = TargetPath(game_path, rel);
        if (PathExists(target)) {
            if (!AddOverwrite(game_path, rel, backup_files, overwritten, error)) return false;
        } else {
            added.push_back(rel);
        }
    }
    if (ec) {
        if (error) *error = L"无法枚举待安装目录。";
        return false;
    }

    const std::wstring manifest_path =
        JoinPath(JoinPath(JoinPath(game_path, L"lang"), L"cnmod"), L".cnmod_manifest.json");
    const std::wstring marker_path =
        JoinPath(JoinPath(JoinPath(game_path, L"lang"), L"cnmod"), L".cnmod_installed.json");
    std::string manifest_text;
    Json old_manifest;
    bool manifest_exists = ReadFileUtf8(manifest_path, manifest_text);
    if (manifest_exists) {
        std::string parse_error;
        old_manifest = Json::parse(manifest_text, &parse_error);
        const Json* files = old_manifest.find("files");
        if (!parse_error.empty() || !files || !files->is_array()) {
            if (error) *error = L"旧安装清单损坏，拒绝安装。";
            return false;
        }
        for (const Json& item : files->items()) {
            if (!item.is_string()) continue;
            const std::wstring rel = item.as_wstring();
            if (rel.empty() || rel.find(L"..") != std::wstring::npos) continue;
            if (!AddOverwrite(game_path, rel, backup_files, overwritten, error)) return false;
        }
    }
    const bool marker_exists = IsFile(marker_path);
    if (manifest_exists && !SnapshotFile(manifest_path, JoinPath(backup_meta, L".cnmod_manifest.json"))) {
        if (error) *error = L"无法备份旧安装清单。";
        return false;
    }
    if (marker_exists && !SnapshotFile(marker_path, JoinPath(backup_meta, L".cnmod_installed.json"))) {
        if (error) *error = L"无法备份旧安装标记。";
        return false;
    }

    Json journal = Json::MakeObject();
    journal.set("game_path", Json(WideToUtf8(game_path)));
    Json overwritten_json = Json::MakeArray();
    for (const auto& item : overwritten) overwritten_json.push(Json(WideToUtf8(item)));
    Json added_json = Json::MakeArray();
    for (const auto& item : added) added_json.push(Json(WideToUtf8(item)));
    journal.set("overwritten", std::move(overwritten_json));
    journal.set("added", std::move(added_json));
    journal.set("manifest_existed", Json(manifest_exists));
    journal.set("marker_existed", Json(marker_exists));
    const std::wstring journal_path = JoinPath(root, L"journal.json");
    WriteFileUtf8Atomic(journal_path, journal.dump(true));
    EnsureDir(AppDataDir());
    WriteFileUtf8Atomic(LastPathFile(), WideToUtf8(root));

    out.root = root;
    out.game_path = game_path;
    out.journal_path = journal_path;
    out.valid = true;
    return true;
}

bool RollbackCommunityInstall(const std::wstring& snapshot_root, std::wstring* error) {
    if (error) error->clear();
    if (snapshot_root.empty()) {
        if (error) *error = L"没有可回滚的安装快照。";
        return false;
    }
    std::string journal_text;
    if (!ReadFileUtf8(JoinPath(snapshot_root, L"journal.json"), journal_text)) {
        if (error) *error = L"回滚记录不存在。";
        return false;
    }
    std::string parse_error;
    Json journal = Json::parse(journal_text, &parse_error);
    if (!parse_error.empty() || !journal.is_object()) {
        if (error) *error = L"回滚记录损坏。";
        return false;
    }
    const std::wstring game_path = journal.at("game_path").as_wstring();
    if (!IsDirectory(game_path)) {
        if (error) *error = L"回滚目标游戏目录不存在。";
        return false;
    }
    const std::wstring backup_files = JoinPath(snapshot_root, L"files");
    const std::wstring backup_meta = JoinPath(snapshot_root, L"meta");
    const Json* overwritten = journal.find("overwritten");
    const Json* added = journal.find("added");
    if (!overwritten || !overwritten->is_array() || !added || !added->is_array()) {
        if (error) *error = L"回滚记录缺少文件列表。";
        return false;
    }
    try {
        for (const Json& item : overwritten->items()) {
            const std::wstring rel = item.as_wstring();
            const std::wstring source = TargetPath(backup_files, rel);
            if (!IsFile(source)) {
                if (error) *error = L"回滚备份缺失：" + rel;
                return false;
            }
            CopyFileAtomic(source, TargetPath(game_path, rel));
        }
        for (const Json& item : added->items()) {
            const std::wstring rel = item.as_wstring();
            RemoveFile(TargetPath(game_path, rel));
        }
        const std::wstring manifest_path =
            JoinPath(JoinPath(JoinPath(game_path, L"lang"), L"cnmod"), L".cnmod_manifest.json");
        const std::wstring marker_path =
            JoinPath(JoinPath(JoinPath(game_path, L"lang"), L"cnmod"), L".cnmod_installed.json");
        const Json* manifest_existed = journal.find("manifest_existed");
        const Json* marker_existed = journal.find("marker_existed");
        if (manifest_existed && manifest_existed->as_bool()) {
            CopyFileAtomic(JoinPath(backup_meta, L".cnmod_manifest.json"), manifest_path);
        } else {
            RemoveFile(manifest_path);
        }
        if (marker_existed && marker_existed->as_bool()) {
            CopyFileAtomic(JoinPath(backup_meta, L".cnmod_installed.json"), marker_path);
        } else {
            RemoveFile(marker_path);
        }
        RemoveTree(snapshot_root);
        if (IEquals(LastCommunityInstallSnapshotPath(), snapshot_root)) RemoveFile(LastPathFile());
        return true;
    } catch (const Error& error_value) {
        if (error) *error = error_value.full_text();
        return false;
    }
}

}  // namespace wtu
