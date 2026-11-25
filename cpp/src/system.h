// 系统集成层：配置、开机自启、config.blk、游戏目录检测、进程处理。
#pragma once

#include "common.h"
#include "net.h"

#include <optional>
#include <string>
#include <vector>

namespace wtu {

// ===========================================================================
// 配置
// ===========================================================================
struct DownloadSource {
    std::wstring id;
    std::wstring name;
    // 支持 {owner} {repo} {tag} {name} {browser_url} {api_url} 占位符；空字符串表示 GitHub 官方源
    std::wstring url_template;
};

struct TranslationAuthor {
    std::wstring id;
    std::wstring name;
    std::wstring description;
    std::wstring repo_owner;
    std::wstring repo_name;
};

struct InstalledVersionRecord {
    std::wstring release;
    std::wstring installed_at;
};

struct Config {
    int config_version = 1;

    std::wstring game_path;
    std::wstring last_installed_release;
    std::wstring last_installed_time;

    bool autostart_enabled = true;
    bool first_run_done = false;

    std::vector<std::wstring> protected_paths = {L"用户自定义文本", L"自定义文本",
                                                 L"lang\\cnmod\\cnmod_extra.csv"};
    bool remove_stale_mod_files = false;

    bool auto_enable_test_localization = false;
    bool warn_missing_test_localization = true;

    std::wstring repo_owner = kRepoOwner;
    std::wstring repo_name = kRepoName;
    std::wstring download_provider = L"github";
    std::wstring github_token;

    std::wstring proxy;
    int request_timeout = 30;
    int connect_timeout = 10;
    int download_timeout = 20;
    int retry_count = 3;
    bool use_cached_release_fallback = true;

    int game_close_timeout = 60;
    bool auto_close_game_before_update = false;

    bool allow_prerelease = false;
    std::wstring log_level = L"INFO";
    int log_keep_days = 30;
    int auto_exit_delay_seconds = 3;

    // ---- 多下载源 / 多汉化作者 ----
    std::vector<DownloadSource> download_sources;
    std::wstring selected_source;  // 空 = 内置 GitHub 官方源
    std::vector<TranslationAuthor> translation_authors;
    std::wstring selected_author;  // 空 = "official"
    std::map<std::wstring, InstalledVersionRecord> installed_versions;

    // 解析与默认值
    const DownloadSource* FindDownloadSource(const std::wstring& id) const;
    const DownloadSource* ActiveDownloadSource() const;  // nullptr = 官方源
    const TranslationAuthor* FindAuthor(const std::wstring& id) const;
    const TranslationAuthor* ActiveAuthor() const;
    std::wstring ActiveAuthorId() const;
    std::wstring ActiveAuthorName() const;
    std::wstring ActiveSourceName() const;

    void EnsureDefaults();

    std::vector<std::wstring> Validate();  // 就地修正，返回说明
    Json ToJson() const;
    static Config FromJson(const Json& value);
};

class ConfigStore {
public:
    explicit ConfigStore(std::wstring path = std::wstring());

    Config Load();
    void Save(const Config& config);

    const std::wstring& path() const { return path_; }
    const std::vector<std::wstring>& notes() const { return notes_; }
    bool created_new() const { return created_new_; }
    bool recovered_from_corruption() const { return recovered_; }
    const std::wstring& corrupt_backup_path() const { return backup_path_; }

private:
    bool ReadRaw(Json& out);
    void BackupCorrupt();

    std::wstring path_;
    std::vector<std::wstring> notes_;
    bool created_new_ = false;
    bool recovered_ = false;
    std::wstring backup_path_;
};

// ===========================================================================
// 开机自启
// ===========================================================================
struct AutostartState {
    bool enabled = false;
    std::wstring command;
    std::wstring target_path;
    bool matches_current = false;
    std::wstring message;
};

bool AutostartSupported();
std::wstring BuildAutostartCommand();
// 把旧版 %APPDATA%\WarThunderChineseModUpdater\config.json 复制到 WTCNUP 目录（返回旧配置路径，未迁移返回空）
std::wstring MigrateLegacyConfigIfNeeded();
// 删除旧版注册表自启值 WarThunderChineseModUpdater（返回是否删除）
bool RemoveLegacyAutostartEntry();
AutostartState ReadAutostartState();
AutostartState EnableAutostart();
AutostartState DisableAutostart();
AutostartState SetAutostart(bool enabled);
std::pair<AutostartState, bool> SyncAutostart(bool enabled);  // (状态, 是否修改)
std::wstring ExtractExecutableFromCommand(const std::wstring& command);
std::wstring AutostartStatusText(const AutostartState& state);

// ===========================================================================
// config.blk（testLocalization）
// ===========================================================================
struct BlkEditResult {
    std::wstring action;  // unchanged / added / updated / removed / restored
    std::wstring path;
    std::wstring backup_path;
    std::wstring detail;
    bool changed() const { return action != L"unchanged"; }
};

std::wstring ConfigBlkPath(const std::wstring& game_path);
std::optional<bool> ReadTestLocalization(const std::wstring& game_path);
BlkEditResult EnsureTestLocalization(const std::wstring& game_path, bool enable, bool dry_run = false,
                                     bool backup = true);
BlkEditResult RestoreConfigBlkFromBackup(const std::wstring& game_path);
std::wstring ExplainTestLocalizationEffect();

// ===========================================================================
// 游戏目录检测
// ===========================================================================
struct GameDirCandidate {
    std::wstring path;
    int score = 0;
    std::vector<std::wstring> sources;
    std::vector<std::wstring> features;

    bool valid() const { return score >= 3; }
    std::wstring describe() const;
};

struct DetectionResult {
    std::vector<GameDirCandidate> candidates;
    std::vector<std::wstring> searched_roots;
    double elapsed_seconds = 0.0;
    std::vector<std::wstring> notes;

    std::vector<GameDirCandidate> valid_candidates() const;
    const GameDirCandidate* best() const;
    std::wstring summary() const;
};

std::pair<int, std::vector<std::wstring>> ScoreGameDirectory(const std::wstring& path);
struct GameDirValidation {
    bool ok = false;
    std::wstring message;
    int score = 0;
    std::vector<std::wstring> features;
};
GameDirValidation ValidateGameDir(const std::wstring& path);
std::wstring AssertValidGameDir(const std::wstring& path);

DetectionResult DetectInstallations(bool deep = false, double time_budget = 5.0,
                                    const std::vector<std::wstring>& extra_paths = {});
std::pair<std::wstring, DetectionResult> FindGameDir(bool deep = false, double time_budget = 5.0);
std::wstring ExplainNotFound(const DetectionResult& result);

// ===========================================================================
// 进程
// ===========================================================================
struct ProcessInfo {
    uint32_t pid = 0;
    std::wstring name;
    std::wstring exe_path;

    std::wstring display_name() const;
};

std::vector<ProcessInfo> ListProcesses();
std::vector<ProcessInfo> FindGameProcesses(bool core_only = false, bool with_paths = false);
bool IsGameRunning(bool core_only = false);
std::wstring DescribeRunning(const std::vector<ProcessInfo>& processes);
std::pair<int, std::wstring> RequestClose(const std::vector<ProcessInfo>& processes);
bool WaitForExit(double timeout_seconds, bool core_only, const std::function<void(double)>& progress,
                 const std::function<bool()>& cancelled, std::wstring& message);
bool CloseGameAndWait(double timeout_seconds, const std::function<void(double)>& progress,
                      const std::function<bool()>& cancelled, std::wstring& message);

// ===========================================================================
// 其它
// ===========================================================================
std::wstring UnsafeLocationWarning();
bool IsConfigDirWritable();
std::wstring FormatWindowsVersion();
std::wstring ExpandHomePath(const std::wstring& path);

// 单实例锁（命名互斥体）
class InstanceLock {
public:
    bool Acquire(double wait_seconds);
    void Release();
    bool acquired() const { return acquired_; }

private:
    HANDLE mutex_ = nullptr;
    bool acquired_ = false;
};

}  // namespace wtu
