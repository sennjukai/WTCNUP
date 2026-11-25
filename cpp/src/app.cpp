#include "app.h"

#include "ui.h"
#include "zip.h"
#include "community_current_state.h"
#include "community_index.h"
#include "community_index_service.h"
#include "community_release_install.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <shellapi.h>

namespace wtu {

int ExitCodeFor(Outcome outcome) {
    switch (outcome) {
        case Outcome::Updated:
        case Outcome::UpToDate:
        case Outcome::CheckOnly: return 0;
        case Outcome::NeedsSetup: return 2;
        case Outcome::Cancelled: return 3;
        case Outcome::Failed: return 1;
    }
    return 1;
}

static LogLevel ParseLogLevel(const std::wstring& value) {
    std::wstring text = ToLower(Trim(value));
    if (text == L"debug") return LogLevel::Debug;
    if (text == L"warning") return LogLevel::Warning;
    if (text == L"error") return LogLevel::Error;
    return LogLevel::Info;
}

static const wchar_t* OutcomeName(Outcome outcome) {
    switch (outcome) {
        case Outcome::UpToDate: return L"up_to_date";
        case Outcome::Updated: return L"updated";
        case Outcome::CheckOnly: return L"check_only";
        case Outcome::Cancelled: return L"cancelled";
        case Outcome::Failed: return L"failed";
        case Outcome::NeedsSetup: return L"needs_setup";
    }
    return L"unknown";
}

static void LogErrorDetail(const Error& error) {
    LogFormat(LogLevel::Error, L"[%ls] %ls", Utf8ToWide(error.code).c_str(), error.message.c_str());
    if (!error.advice.empty()) LogFormat(LogLevel::Info, L"处理建议：%ls", error.advice.c_str());
    if (!error.debug.empty()) LogFormat(LogLevel::Debug, L"技术细节：[%ls] %ls", Utf8ToWide(error.code).c_str(),
                                        Utf8ToWide(error.debug).c_str());
}

// ===========================================================================
// Reporter 默认实现
// ===========================================================================
void NullReporter::Status(const std::wstring& message) {
    lines.push_back(message);
    LogMessage(LogLevel::Info, message);
}

void NullReporter::Detail(const std::wstring& message) { lines.push_back(message); }

void NullReporter::ReportError(const Error& error) {
    lines.push_back(error.full_text());
    LogErrorDetail(error);
}

// ===========================================================================
// UpdaterApp
// ===========================================================================
UpdaterApp::UpdaterApp(Config& config, ConfigStore& store, RunOptions options, Reporter& reporter)
    : config_(config), store_(store), options_(std::move(options)), reporter_(reporter) {
    started_ = std::chrono::steady_clock::now();
}

RunResult UpdaterApp::Run() {
    RunResult result;
    result.outcome = Outcome::Failed;
    try {
        result = RunPipeline();
    } catch (const Error& error) {
        if (error.code == "USER_CANCELLED") {
            result = RunResult();
            result.outcome = Outcome::Cancelled;
            result.message = error.message;
            reporter_.Status(error.message);
            LogMessage(LogLevel::Info, L"用户取消：" + error.message);
        } else {
            result = RunResult();
            result.outcome = Outcome::Failed;
            result.message = error.message;
            result.error_message = error.message;
            result.error_advice = error.advice;
            LogErrorDetail(error);
            reporter_.ReportError(error);
        }
    } catch (const std::exception& error) {
        Error wrapped = MakeError(L"发生了未预期的错误。", "UNEXPECTED", L"请重试；若反复出现请把日志发给作者。",
                                  error.what());
        result = RunResult();
        result.outcome = Outcome::Failed;
        result.message = wrapped.message;
        result.error_message = wrapped.message;
        LogErrorDetail(wrapped);
        reporter_.ReportError(wrapped);
    }

    result.elapsed_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
    LogFormat(LogLevel::Info, L"本次运行结束：%ls（用时 %.1f 秒）", OutcomeName(result.outcome),
              result.elapsed_seconds);
    return result;
}

void UpdaterApp::ClearCommunityInstallForOfficial(const std::wstring& game_path,
                                                   const ProtectedPathPolicy& policy) {
    // The explicit official-install action is destructive by design. Remove
    // only files recorded by the previous community manifest, never arbitrary
    // game files or protected user content.
    const std::wstring cnmod = JoinPath(JoinPath(game_path, L"lang"), L"cnmod");
    const std::wstring manifest_path = JoinPath(cnmod, L".cnmod_manifest.json");
    const std::wstring marker_path = JoinPath(cnmod, L".cnmod_installed.json");
    std::string text;
    size_t removed = 0;
    if (ReadFileUtf8(manifest_path, text)) {
        std::string parse_error;
        Json manifest = Json::parse(text, &parse_error);
        const Json* files = manifest.find("files");
        if (parse_error.empty() && manifest.is_object() && files && files->is_array()) {
            for (const Json& item : files->items()) {
                if (!item.is_string()) continue;
                std::wstring relative = Utf8ToWide(item.as_string());
                std::replace(relative.begin(), relative.end(), L'/', L'\\');
                if (relative.empty() || relative.find(L"..") != std::wstring::npos) continue;
                std::vector<std::wstring> parts;
                size_t start = 0;
                while (start <= relative.size()) {
                    const size_t end = relative.find(L'\\', start);
                    const std::wstring part =
                        relative.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
                    if (!part.empty()) parts.push_back(part);
                    if (end == std::wstring::npos) break;
                    start = end + 1;
                }
                if (parts.empty() || policy.IsProtected(parts)) continue;
                std::wstring target = game_path;
                for (const std::wstring& part : parts) target = JoinPath(target, part);
                if (RemoveFile(target)) ++removed;
            }
        } else {
            LogMessage(LogLevel::Warning, L"旧社区安装清单损坏，未删除清单中的文件");
        }
    }
    RemoveFile(manifest_path);
    RemoveFile(marker_path);
    RemoveFile(CommunityCurrentStatePath());
    LogFormat(LogLevel::Info, L"安装官方汉化前已清除社区安装：删除 %zu 个文件", removed);
}

RunResult UpdaterApp::RunPipeline() {
    CommunityCurrentState community_current;
    if (!options_.install_official && IsCommunityCurrentState(config_.game_path, &community_current)) {
        return RunCommunityPipeline(community_current);
    }
    PurgeStaleWorkspaces();
    LogConfigSummary();
    WarnUnsafeLocation();
    EnsureAutostartEntry();

    // ---- 1. 游戏目录 ----
    std::wstring game_path = EnsureGameDir();
    if (game_path.empty()) {
        if (options_.check_only) {
            Release release = FetchLatestRelease();
            RunResult result;
            result.outcome = Outcome::CheckOnly;
            result.remote_version = release.version_label();
            result.release_tag = release.version_label();
            result.release_notes = release.body;
            result.release_published = release.published_display();
            result.release_url = release.html_url;
            result.message = L"最新版本为 " + release.version_label() +
                             L"。尚未设置 War Thunder 游戏目录，因此未做安装检查。请先运行本程序完成目录设置。";
            result.needs_manual_game_dir = true;
            reporter_.Status(result.message);
            return result;
        }
        RunResult result;
        result.outcome = Outcome::NeedsSetup;
        result.message = L"还没有设置 War Thunder 游戏目录，请先选择游戏根目录。";
        result.needs_manual_game_dir = true;
        return result;
    }

    // ---- 2. 取最新 Release ----
    Release release = FetchLatestRelease();
    release_ = release;
    has_release_ = true;

    // ---- 3. 版本判断 ----
    CheckResult check = CheckForUpdate(config_, release, game_path, options_.force_update);

    RunResult base;
    base.outcome = Outcome::UpToDate;
    base.local_version = check.local_version;
    base.remote_version = check.remote_version;
    base.release_tag = release.version_label();
    base.release_notes = release.body;
    base.release_published = release.published_display();
    base.release_url = release.html_url;
    base.game_path = game_path;

    reporter_.Detail(L"当前版本：" + check.local_display());
    reporter_.Detail(L"最新版本：" + check.remote_display());

    // ---- 3.5 自定义本地化开关 ----
    HandleTestLocalization(game_path);

    if (options_.check_only) {
        base.outcome = Outcome::CheckOnly;
        base.message = check.describe();
        reporter_.Status(check.needs_update ? L"发现新版本：" + check.remote_display() : L"当前已经是最新版本。");
        LogMessage(LogLevel::Info, L"（只检查模式，不下载也不安装）");
        return base;
    }

    if (!check.needs_update) {
        base.message = L"当前已经是最新版本（" + check.remote_display() + L"）。";
        reporter_.Status(base.message);
        return base;
    }

    // ---- 4. 选择安装包 ----
    SelectionResult selection = SelectModAssetDetailed(release);
    const Asset& asset = selection.asset;
    base.asset_name = asset.name;
    reporter_.Detail(L"安装包：" + asset.name + L"（" + HumanSize((uint64_t)asset.size) + L"）");

    // ---- 5. 更新前：游戏是否在运行 ----
    HandleGameRunning(true);

    // ---- 6. 下载 ----
    reporter_.Status(L"正在下载更新包…");
    Workspace workspace = NewWorkspace(release.version_label(), asset.name);
    try {
        std::unique_ptr<DownloadProvider> provider = CreateProvider(config_, release, asset);
        DownloadResult download = DownloadReleaseAsset(
            workspace, release, asset, *provider,
            [this](int64_t done, int64_t total, double speed) { DownloadProgress(done, total, speed); },
            [this](const std::wstring& text) { reporter_.Status(text); },
            [this]() { return reporter_.Cancelled(); });
        LogFormat(LogLevel::Info, L"下载文件：%ls（%ls）", download.path.c_str(),
                  HumanSize((uint64_t)download.size).c_str());

        // ---- 7. 校验 + 解压 ----
        reporter_.Status(L"正在校验下载的安装包…");
        reporter_.Progress(-1.0, L"");
        VerifyReport verify_report = VerifyZip(workspace.zip_path, (int64_t)asset.size, asset.sha256());
        reporter_.Status(L"安装包校验通过，正在解压…");
        Workspace copy = workspace;
        copy.ResetExtracted();
        ExtractReport extract_report =
            ExtractZip(workspace.zip_path, copy.extract_dir, release.version_label(), asset.name);

        // ---- 8. 覆盖安装 ----
        reporter_.Status(L"正在安装…");
        reporter_.Progress(0.0, L"准备安装");
        ProtectedPathPolicy policy(config_.protected_paths);
        PreflightCheck(game_path, extract_report.root, policy, extract_report.total_bytes);
        if (options_.install_official) {
            ClearCommunityInstallForOfficial(game_path, policy);
            reporter_.Detail(L"已清除之前的社区汉化记录和可清理文件。");
        }
        const std::wstring author_id = config_.ActiveAuthorId();
        const std::wstring author_name = config_.ActiveAuthorName();
        InstallReport install_report = InstallFiles(
            game_path, extract_report.root, release.version_label(), author_id, author_name, policy,
            config_.remove_stale_mod_files,
            [this](size_t done, size_t total, const std::wstring& current) { InstallProgress(done, total, current); });
        base.install_summary = install_report.summary();
        base.protected_skipped = install_report.skipped_protected;
        (void)verify_report;

        // ---- 9. 记录版本 ----
        RecordInstalledVersion(config_, release.version_label(), author_id);
        SaveConfig();
        LogFormat(LogLevel::Info, L"当前版本更新为：%ls", release.version_label().c_str());

        base.outcome = Outcome::Updated;
        base.local_version = release.version_label();
        base.message = L"更新完成！已更新至：" + release.version_label();
        reporter_.Status(L"更新完成！");
        reporter_.Detail(L"已更新至：" + release.version_label());
        reporter_.Detail(base.install_summary);
        if (install_report.skipped_protected) {
            reporter_.Detail(L"已跳过 " + std::to_wstring(install_report.skipped_protected) +
                             L" 项受保护的用户自定义文件");
        }

        // ---- 10. 更新后：游戏是否仍在运行 ----
        HandleGameRunning(false);
        return base;
    } catch (...) {
        workspace.Cleanup();
        LogFormat(LogLevel::Debug, L"已清理临时工作目录：%ls", workspace.root.c_str());
        throw;
    }
    workspace.Cleanup();
    return base;
}

RunResult UpdaterApp::RunCommunityPipeline(const CommunityCurrentState& current) {
    constexpr wchar_t kIndexBase[] =
        L"https://raw.githubusercontent.com/sennjukai/WTCNUP-Submissions-Test/approved-packages/";
    constexpr char kIndexPublicKey[] =
        "1bf62ba098dad278b1bdd25a74cdc2656d94e2f1e5b1d85383bcb6630e92931a";

    RunResult base;
    base.game_path = config_.game_path;
    base.local_version = current.translation_version;
    reporter_.Status(L"正在通过社区汉化仓库检查更新…");

    CommunityIndexService service(
        kIndexBase, JoinPath(AppDataDir(), L"community-index-cache"),
        {L"raw.githubusercontent.com"}, {}, 900, 2, kIndexPublicKey);
    CommunityIndexSnapshot snapshot;
    std::wstring error;
    if (!service.Refresh(snapshot, &error)) {
        throw MakeError(L"无法读取已签名的社区汉化索引。", "COMMUNITY_INDEX", error);
    }

    const CommunityIndexVersion* latest = nullptr;
    for (const auto& author : snapshot.index.authors()) {
        if (!IEquals(author.author_id, current.author_id)) continue;
        for (const auto& project : author.projects) {
            if (project.project_id != current.project_id) continue;
            for (const auto& version : project.versions) {
                if (version.status != L"published") continue;
                if (!current.channel.empty() && version.channel != current.channel) continue;
                latest = &version;
            }
        }
    }
    if (!latest) {
        throw MakeError(L"社区索引中找不到当前汉化项目的发布版本。", "COMMUNITY_INDEX_PROJECT");
    }

    base.remote_version = latest->translation_version;
    base.release_tag = latest->release_tag;
    base.asset_name = latest->asset_name;
    base.release_published = latest->published_at;
    const bool needs_update = options_.force_update ||
                              latest->translation_version != current.translation_version;
    if (options_.check_only) {
        base.outcome = Outcome::CheckOnly;
        base.message = needs_update
            ? L"发现社区汉化新版本：" + latest->translation_version
            : L"当前已是最新社区汉化版本（" + current.translation_version + L"）。";
        reporter_.Status(base.message);
        return base;
    }
    if (!needs_update) {
        base.outcome = Outcome::UpToDate;
        base.message = L"当前已是最新社区汉化版本（" + latest->translation_version + L"）。";
        reporter_.Status(base.message);
        return base;
    }

    HandleGameRunning(true);
    CommunityDownloadOptions download_options;
    download_options.proxy = config_.proxy;
    CommunityDownloadResult package;
    const bool downloaded = CommunityReleaseDownloader().DownloadAndExtract(
        *latest, download_options,
        [this](int64_t done, int64_t total, double speed) { DownloadProgress(done, total, speed); },
        [this](const std::wstring& text) { reporter_.Status(text); },
        [this] { return reporter_.Cancelled(); }, package, &error);
    if (!downloaded) {
        throw MakeError(L"社区汉化下载失败。", "COMMUNITY_DOWNLOAD", error);
    }

    InstallReport install_report;
    const ProtectedPathPolicy policy(config_.protected_paths);
    if (!InstallCommunityPackage(package, config_.game_path, current.author_id,
                                 current.author_name, policy,
                                 [this](size_t done, size_t total, const std::wstring& text) {
                                     InstallProgress(done, total, text);
                                 },
                                 &install_report, &error)) {
        package.workspace.Cleanup();
        throw MakeError(L"社区汉化安装失败。", "COMMUNITY_INSTALL", error);
    }
    package.workspace.Cleanup();
    CommunityCurrentState next = current;
    next.translation_version = latest->translation_version;
    next.release_tag = latest->release_tag;
    next.asset_name = latest->asset_name;
    next.asset_sha256 = latest->asset_sha256;
    next.asset_size = latest->asset_size;
    next.channel = latest->channel;
    SaveCommunityCurrentState(next);

    base.outcome = Outcome::Updated;
    base.local_version = latest->translation_version;
    base.remote_version = latest->translation_version;
    base.install_summary = install_report.summary();
    base.message = L"社区汉化更新完成：" + latest->translation_version;
    reporter_.Status(base.message);
    reporter_.Detail(base.install_summary);
    HandleGameRunning(false);
    return base;
}

std::wstring UpdaterApp::EnsureGameDir() {
    reporter_.Status(L"正在检查 War Thunder 安装目录…");
    std::wstring configured = Trim(config_.game_path);
    if (!configured.empty()) {
        GameDirValidation validation = ValidateGameDir(configured);
        if (validation.ok) {
            LogFormat(LogLevel::Info, L"使用配置中的游戏目录：%ls", configured.c_str());
            return configured;
        }
        LogFormat(LogLevel::Warning, L"配置中的游戏目录无效（评分 %d）", validation.score);
        reporter_.Detail(L"配置的游戏目录无效：" + validation.message);
    }

    if (options_.check_only || (options_.auto_mode && options_.silent)) {
        LogMessage(LogLevel::Info, L"尚未配置游戏目录，跳过磁盘扫描（只检查/静默模式）");
        return std::wstring();
    }

    DetectionResult detection = DetectInstallations(false, 5.0);
    std::vector<GameDirCandidate> valid = detection.valid_candidates();
    std::wstring chosen;
    if (valid.size() == 1) {
        chosen = valid[0].path;
        reporter_.Status(L"检测到 War Thunder：" + chosen);
        LogFormat(LogLevel::Info, L"自动检测到唯一有效目录并直接采用：%ls（评分 %d）", chosen.c_str(), valid[0].score);
        reporter_.Detail(L"如不是这份游戏，请点「更改目录」重新指定：" + chosen);
    } else if (valid.size() > 1) {
        std::vector<std::wstring> paths;
        for (const GameDirCandidate& candidate : valid) paths.push_back(candidate.path);
        reporter_.Status(L"检测到多个可能的 War Thunder 安装目录，请选择要更新的那个。");
        chosen = reporter_.AskChooseGameDir(paths, L"检测到多个 War Thunder 安装目录：");
        if (chosen.empty()) throw MakeError(L"用户取消了目录选择，本次未做任何修改。", "USER_CANCELLED");
        LogFormat(LogLevel::Info, L"用户在多个候选中选择了：%ls", chosen.c_str());
    } else {
        reporter_.Status(L"没有自动找到 War Thunder，请手动选择游戏目录。");
        chosen = reporter_.AskChooseGameDir({}, ExplainNotFound(detection));
        if (chosen.empty()) return std::wstring();
        LogFormat(LogLevel::Info, L"用户手动选择了游戏目录：%ls", chosen.c_str());
    }

    GameDirValidation validation = ValidateGameDir(chosen);
    if (!validation.ok) {
        throw MakeError(L"选择的目录不是有效的 War Thunder 游戏目录。", "GAME_DIR_INVALID", validation.message,
                        "score=" + std::to_string(validation.score));
    }
    config_.game_path = AbsolutePath(chosen);
    SaveConfig();
    return config_.game_path;
}

void UpdaterApp::HandleTestLocalization(const std::wstring& game_path) {
    std::optional<bool> state;
    try {
        state = ReadTestLocalization(game_path);
    } catch (const std::exception& error) {
        LogFormat(LogLevel::Debug, L"读取 config.blk 失败：%ls", Utf8ToWide(error.what()).c_str());
        return;
    }
    if (state && *state) {
        LogMessage(LogLevel::Info, L"自定义本地化开关：config.blk 中 testLocalization 已开启");
        return;
    }

    std::wstring message;
    if (!state) {
        message = L"未在 config.blk 中找到 testLocalization 开关；汉化文本可能不会显示"
                  L"（可在游戏内「设置 → 自定义文本」查看说明）。";
    } else {
        message = L"config.blk 中 testLocalization 未开启；汉化文本可能不会显示"
                  L"（可在游戏内「设置 → 自定义文本」查看说明）。";
    }

    if (config_.auto_enable_test_localization && !options_.check_only) {
        try {
            BlkEditResult result = EnsureTestLocalization(game_path, true);
            if (result.changed()) {
                reporter_.Detail(L"已开启游戏的自定义本地化开关（" + result.detail + L"），重启游戏后生效。");
            }
            if (!result.backup_path.empty()) reporter_.Detail(L"原文件已备份：" + result.backup_path);
            return;
        } catch (const Error& error) {
            LogErrorDetail(error);
            reporter_.Detail(L"未能开启自定义本地化开关：" + error.message);
            return;
        }
    }

    if (config_.warn_missing_test_localization) {
        LogFormat(LogLevel::Warning, L"自定义本地化开关未开启：%ls", message.c_str());
        reporter_.Detail(message + L" 可用「开启自定义本地化」按钮一键写入（会先备份 config.blk）。");
    }
}

void UpdaterApp::WarnUnsafeLocation() {
    std::wstring warning = UnsafeLocationWarning();
    if (warning.empty()) return;
    LogFormat(LogLevel::Warning, L"程序位置提醒：%ls", warning.c_str());
    reporter_.Detail(L"位置提醒：" + warning);
}

void UpdaterApp::EnsureAutostartEntry() {
    if (options_.ignore_lock) return;
    if (!config_.autostart_enabled) return;
    if (config_.game_path.empty()) {
        LogMessage(LogLevel::Debug, L"尚未完成游戏目录设置，暂不写入开机自启");
        return;
    }
    try {
        auto [state, changed] = SyncAutostart(true);
        if (changed && state.enabled) reporter_.Detail(L"已开启开机自启：" + state.command);
    } catch (const Error& error) {
        LogErrorDetail(error);
    }
}

Release UpdaterApp::FetchLatestRelease() {
    const TranslationAuthor* author = config_.ActiveAuthor();
    std::wstring owner = author ? author->repo_owner : config_.repo_owner;
    std::wstring repo = author ? author->repo_name : config_.repo_name;
    reporter_.Status(L"正在检查「" + config_.ActiveAuthorName() + L"」的最新版本…");
    GitHubClient client(owner, repo, [&] {
        std::wstring proxy = Trim(config_.proxy);
        if (proxy.empty()) return ProxyMode::System;
        if (IEquals(proxy, L"none") || IEquals(proxy, L"direct")) return ProxyMode::Direct;
        return ProxyMode::Explicit;
    }(), config_.proxy, config_.request_timeout, config_.connect_timeout, config_.retry_count,
                            config_.github_token);

    Error fetch_error(L"无法获取最新版本信息。", "RELEASE_FETCH", L"请检查网络后重试。");
    bool has_error = false;
    try {
        std::vector<Release> releases = client.ListReleases(30);
        Release release = SelectLatestRelease(releases, config_.allow_prerelease);
        SaveCachedRelease(release, owner, repo);
        return release;
    } catch (const Error& error) {
        fetch_error = error;
        has_error = true;
        LogErrorDetail(error);
    }

    if (config_.use_cached_release_fallback) {
        Release cached;
        if (LoadCachedRelease(owner, repo, cached)) {
            LogFormat(LogLevel::Warning, L"网络检查失败，改用上次缓存的版本信息（%ls）",
                      cached.version_label().c_str());
            reporter_.Detail(L"网络不可用，使用上次缓存的版本信息：" + cached.version_label());
            return cached;
        }
    }
    if (has_error) throw fetch_error;
    throw MakeError(L"无法获取最新版本信息。", "RELEASE_FETCH", L"请检查网络后重试。");
}

void UpdaterApp::HandleGameRunning(bool before_update) {
    std::vector<ProcessInfo> processes;
    if (options_.game_process_probe) processes = options_.game_process_probe();
    else processes = FindGameProcesses();
    if (processes.empty()) {
        LogMessage(LogLevel::Debug, L"未检测到 War Thunder 进程");
        return;
    }

    std::wstring running_text = DescribeRunning(processes);
    LogFormat(LogLevel::Info, L"War Thunder 正在运行：%ls", running_text.c_str());

    if (before_update) {
        if (options_.auto_mode && !AutoCloseAllowed()) {
            throw MakeError(L"检测到 War Thunder 正在运行，本次跳过自动更新（未做任何修改）。"
                            L"关闭游戏后可在界面点「立即更新」，或等待下次开机自动更新。",
                            "USER_CANCELLED",
                            L"如果需要自动关闭游戏，可在配置中开启 auto_close_game_before_update。");
        }
        std::wstring message = L"检测到 War Thunder 正在运行。\n为了确保更新正常完成，请先关闭游戏。";
        if (!reporter_.AskCloseGame(true, message)) {
            throw MakeError(L"用户取消了更新（游戏仍在运行），未做任何修改。", "USER_CANCELLED");
        }
        reporter_.Status(L"正在请求游戏退出…");
        std::wstring wait_message;
        bool ok = CloseGameAndWait(
            (double)config_.game_close_timeout,
            [this](double waited) {
                wchar_t buffer[128];
                swprintf(buffer, 128, L"正在等待游戏退出…（已等待 %.0f 秒）", waited);
                reporter_.Status(buffer);
            },
            [this]() { return reporter_.Cancelled(); }, wait_message);
        if (!ok) {
            throw MakeError(L"未能关闭 War Thunder：" + wait_message, "GAME_NOT_CLOSED",
                            L"请手动关闭游戏后重试。程序未修改任何游戏文件。");
        }
        reporter_.Status(L"游戏已退出，继续更新。");
        return;
    }

    if (options_.auto_mode) {
        reporter_.Detail(L"检测到 War Thunder 仍在运行，新版本需要重启游戏后才会生效。");
        LogMessage(LogLevel::Info, L"更新后游戏仍在运行，未自动关闭");
        return;
    }

    std::wstring message = L"汉化 Mod 已更新完成。\n检测到 War Thunder 仍在运行。\n"
                           L"为了使新的 Mod 生效，需要关闭游戏。\n\n是否关闭 War Thunder？";
    if (!reporter_.AskCloseGame(false, message)) {
        reporter_.Detail(L"已选择暂不关闭游戏，请稍后自行重启游戏以使 Mod 生效。");
        return;
    }
    reporter_.Status(L"正在请求游戏退出…");
    std::wstring wait_message;
    bool ok = CloseGameAndWait(
        (double)config_.game_close_timeout,
        [this](double waited) {
            wchar_t buffer[128];
            swprintf(buffer, 128, L"正在等待游戏退出…（已等待 %.0f 秒）", waited);
            reporter_.Status(buffer);
        },
        [this]() { return reporter_.Cancelled(); }, wait_message);
    if (ok) reporter_.Detail(L"游戏已退出，请自行重新启动游戏。");
    else reporter_.Detail(wait_message);
}

bool UpdaterApp::AutoCloseAllowed() const {
    if (options_.allow_auto_close_game >= 0) return options_.allow_auto_close_game != 0;
    return config_.auto_close_game_before_update;
}

void UpdaterApp::SaveConfig() {
    try {
        store_.Save(config_);
    } catch (const Error& error) {
        LogErrorDetail(error);
        reporter_.Detail(L"配置保存失败：" + error.message);
    }
}

void UpdaterApp::DownloadProgress(int64_t done, int64_t total, double speed) {
    if (total > 0) {
        double fraction = std::min(1.0, (double)done / (double)total);
        std::wstring text = L"正在下载… " + HumanSize((uint64_t)done) + L" / " + HumanSize((uint64_t)total) + L"（" +
                            HumanSize((uint64_t)speed) + L"/s）";
        reporter_.Progress(fraction, text);
    } else {
        reporter_.Progress(-1.0, L"正在下载… " + HumanSize((uint64_t)done));
    }
}

void UpdaterApp::InstallProgress(size_t done, size_t total, const std::wstring&) {
    if (total == 0) {
        reporter_.Progress(-1.0, L"正在安装…");
        return;
    }
    reporter_.Progress((double)done / (double)total,
                       L"正在安装…（" + std::to_wstring(done) + L"/" + std::to_wstring(total) + L"）");
}

void UpdaterApp::LogConfigSummary() {
    LogFormat(LogLevel::Info, L"配置文件：%ls", store_.path().c_str());
    const TranslationAuthor* author = config_.ActiveAuthor();
    LogFormat(LogLevel::Info, L"汉化作者：%ls（%ls/%ls），下载源：%ls", config_.ActiveAuthorName().c_str(),
              author ? author->repo_owner.c_str() : config_.repo_owner.c_str(),
              author ? author->repo_name.c_str() : config_.repo_name.c_str(),
              config_.ActiveSourceName().c_str());
    LogFormat(LogLevel::Info, L"代理：%ls，超时：%ds，重试：%d 次", MaskProxy(config_.proxy).c_str(),
              config_.request_timeout, config_.retry_count);
    std::wstring protected_text;
    for (const std::wstring& item : config_.protected_paths) {
        if (!protected_text.empty()) protected_text += L"、";
        protected_text += item;
    }
    LogFormat(LogLevel::Info, L"受保护路径（更新时不覆盖、不删除）：%ls",
              protected_text.empty() ? L"（无）" : protected_text.c_str());
    if (config_.game_path.empty()) LogMessage(LogLevel::Info, L"游戏目录：尚未设置");
}

// ===========================================================================
// 控制台
// ===========================================================================
static HANDLE ConsoleHandle(bool error_stream) {
    return GetStdHandle(error_stream ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
}

void ConsoleWrite(const std::wstring& text, bool error_stream) {
    HANDLE handle = ConsoleHandle(error_stream);
    if (!handle || handle == INVALID_HANDLE_VALUE) return;
    std::wstring line = text + L"\n";
    DWORD mode = 0;
    if (GetConsoleMode(handle, &mode)) {
        DWORD written = 0;
        WriteConsoleW(handle, line.c_str(), (DWORD)line.size(), &written, nullptr);
    } else {
        std::string utf8;
        for (char ch : WideToUtf8(line)) {
            if (ch == '\n') utf8 += "\r\n";
            else utf8.push_back(ch);
        }
        DWORD written = 0;
        WriteFile(handle, utf8.data(), (DWORD)utf8.size(), &written, nullptr);
    }
}

bool AttachParentConsole() {
    // 若标准输出已被重定向到管道/文件，则保持原样，避免把输出抢到控制台上
    HANDLE existing = GetStdHandle(STD_OUTPUT_HANDLE);
    if (existing && existing != INVALID_HANDLE_VALUE) {
        DWORD type = GetFileType(existing);
        if (type == FILE_TYPE_PIPE || type == FILE_TYPE_DISK) return false;
    }
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return false;
    HANDLE output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                OPEN_EXISTING, 0, nullptr);
    if (output != INVALID_HANDLE_VALUE) {
        SetStdHandle(STD_OUTPUT_HANDLE, output);
        SetStdHandle(STD_ERROR_HANDLE, output);
    }
    return true;
}

// ===========================================================================
// 命令行
// ===========================================================================
struct CliOptions {
    bool auto_mode = false;
    bool silent = false;
    bool check_only = false;
    bool force_update = false;
    bool no_gui = false;
    bool enable_autostart = false;
    bool disable_autostart = false;
    bool detect_game = false;
    bool diagnose = false;
    bool enable_test_localization = false;
    bool disable_test_localization = false;
    bool restore_config_blk = false;
    bool show_version = false;
    bool show_help = false;
    std::wstring game_path;
    std::wstring log_level;
    std::wstring ui_shot;  // 自检用：渲染一帧后保存 PNG
};

static const wchar_t* kHelpText =
    L"War Thunder 汉化 Mod 更新器\n"
    L"\n"
    L"用法：WTCNUP.exe [选项]\n"
    L"\n"
    L"  （无参数）                 手动模式（完整窗口）\n"
    L"  --auto                     开机自动模式（轻量窗口）\n"
    L"  --auto --silent            后台静默更新\n"
    L"  --check                    只检查版本，不下载不安装\n"
    L"  --update                   立即更新到最新版本\n"
    L"  --silent                   不显示窗口，只写日志\n"
    L"  --no-gui                   强制无界面运行\n"
    L"  --enable-autostart         开启开机自启后退出\n"
    L"  --disable-autostart        关闭开机自启后退出\n"
    L"  --detect-game              只检测 War Thunder 安装目录\n"
    L"  --diagnose                 输出环境与配置诊断信息\n"
    L"  --enable-test-localization 在 config.blk 的 debug 块写入 testLocalization:b=yes\n"
    L"  --disable-test-localization 从 config.blk 移除 testLocalization\n"
    L"  --restore-config-blk       用 config.blk.wtu-backup 还原配置文件\n"
    L"  --game-path <PATH>         直接指定 War Thunder 游戏根目录\n"
    L"  --log-level <LEVEL>        DEBUG / INFO / WARNING / ERROR\n"
    L"  --version                  显示版本号\n"
    L"  --help                     显示本帮助\n";

static bool ParseCli(const std::vector<std::wstring>& args, CliOptions& options, std::wstring& error) {
    for (size_t i = 0; i < args.size(); ++i) {
        const std::wstring& arg = args[i];
        if (arg == L"--auto") options.auto_mode = true;
        else if (arg == L"--silent") options.silent = true;
        else if (arg == L"--check") options.check_only = true;
        else if (arg == L"--update") options.force_update = true;
        else if (arg == L"--no-gui") options.no_gui = true;
        else if (arg == L"--enable-autostart") options.enable_autostart = true;
        else if (arg == L"--disable-autostart") options.disable_autostart = true;
        else if (arg == L"--detect-game") options.detect_game = true;
        else if (arg == L"--diagnose") options.diagnose = true;
        else if (arg == L"--enable-test-localization") options.enable_test_localization = true;
        else if (arg == L"--disable-test-localization") options.disable_test_localization = true;
        else if (arg == L"--restore-config-blk") options.restore_config_blk = true;
        else if (arg == L"--version") options.show_version = true;
        else if (arg == L"--help" || arg == L"-h") options.show_help = true;
        else if (arg == L"--game-path") {
            if (i + 1 >= args.size()) {
                error = L"--game-path 需要一个路径参数。";
                return false;
            }
            options.game_path = args[++i];
        } else if (arg == L"--log-level") {
            if (i + 1 >= args.size()) {
                error = L"--log-level 需要一个级别参数。";
                return false;
            }
            options.log_level = args[++i];
        } else if (arg == L"--ui-shot") {
            if (i + 1 >= args.size()) {
                error = L"--ui-shot 需要一个文件路径。";
                return false;
            }
            options.ui_shot = args[++i];
        } else {
            error = L"无法识别的参数：" + arg;
            return false;
        }
    }
    return true;
}

static void Emit(const std::wstring& text) {
    ConsoleWrite(text);
    LogFormat(LogLevel::Info, L"输出：%ls", text.c_str());
}

static int RunDetectGame(Config& config) {
    DetectionResult detection = DetectInstallations(true, 20.0);
    std::vector<GameDirCandidate> valid = detection.valid_candidates();
    if (!config.game_path.empty()) {
        GameDirValidation validation = ValidateGameDir(config.game_path);
        Emit(L"当前配置的游戏目录：" + config.game_path);
        Emit(L"  校验：" + std::wstring(validation.ok ? L"通过" : L"未通过") + L"（评分 " +
             std::to_wstring(validation.score) + L"）");
        if (!validation.features.empty()) {
            Emit(L"  特征：" + Join(validation.features, L"、"));
        }
        if (!validation.ok) Emit(L"  说明：" + validation.message);
    }
    if (valid.empty()) {
        Emit(L"未检测到有效的 War Thunder 安装目录。");
        Emit(ExplainNotFound(detection));
        return 2;
    }
    Emit(L"检测到 " + std::to_wstring(valid.size()) + L" 个候选目录：");
    for (const GameDirCandidate& candidate : valid) {
        Emit(L"  · " + candidate.path);
        Emit(L"      评分 " + std::to_wstring(candidate.score) + L"，来源：" + Join(candidate.sources, L"、"));
        if (!candidate.features.empty()) Emit(L"      特征：" + Join(candidate.features, L"、"));
    }
    return 0;
}

static std::wstring WritableText(const std::wstring& path) {
    std::wstring probe = JoinPath(path, L".wtu-write-test-" + std::to_wstring(GetCurrentProcessId()));
    HANDLE handle = CreateFileW(LongPath(probe).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return L"不可写";
    DWORD written = 0;
    WriteFile(handle, "wtu", 3, &written, nullptr);
    CloseHandle(handle);
    RemoveFile(probe);
    return L"可以写入";
}

static int RunDiagnose(Config& config, ConfigStore& store) {
    std::vector<std::wstring> lines;
    lines.push_back(std::wstring(kAppName) + L" v" + Utf8ToWide(kVersion));
    lines.push_back(L"运行方式：C++ 单文件 EXE（静态运行库）");
    lines.push_back(L"可执行文件：" + ExePath());
    lines.push_back(L"操作系统：" + FormatWindowsVersion());
    {
        wchar_t user[256]{};
        DWORD length = 256;
        if (GetUserNameW(user, &length)) lines.push_back(L"当前用户：" + std::wstring(user));
        HKEY key = nullptr;
        LONG result = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0,
                                    KEY_SET_VALUE, &key);
        lines.push_back(L"Run 键可写：" + std::wstring(result == ERROR_SUCCESS ? L"是" : L"否") +
                        (result == ERROR_SUCCESS ? L"" : L"（错误码 " + std::to_wstring(result) + L"）"));
        if (key) RegCloseKey(key);
    }
    lines.push_back(L"");
    lines.push_back(L"== 路径 ==");
    lines.push_back(L"配置文件：" + store.path() + L"（存在：" + (IsFile(store.path()) ? L"是" : L"否") + L"）");
    lines.push_back(L"日志目录：" + LogsDir());
    lines.push_back(L"临时目录：" + TempRoot());
    lines.push_back(L"配置目录可写：" + std::wstring(IsConfigDirWritable() ? L"是" : L"否（请把 EXE 复制到 C: 或 D: 后运行）"));
    lines.push_back(L"");
    lines.push_back(L"== 配置 ==");
    lines.push_back(L"游戏目录：" + (config.game_path.empty() ? L"（未设置）" : config.game_path));
    {
        auto [local, local_source, local_time] = ResolveLocalVersion(config, config.game_path);
        lines.push_back(L"本地版本：" + (local.empty() ? L"（未记录）" : local) + L"（来源：" +
                        local_source + L"）");
    }
    const TranslationAuthor* active_author = config.ActiveAuthor();
    lines.push_back(L"汉化作者：" + config.ActiveAuthorName() +
                    (active_author ? (L"（" + active_author->repo_owner + L"/" + active_author->repo_name + L"）")
                                   : L""));
    lines.push_back(L"下载源：" + config.ActiveSourceName());
    lines.push_back(L"代理：" + MaskProxy(config.proxy));
    lines.push_back(L"超时：" + std::to_wstring(config.request_timeout) + L"s，重试：" +
                    std::to_wstring(config.retry_count) + L" 次");
    std::wstring protected_text;
    for (const std::wstring& item : config.protected_paths) {
        if (!protected_text.empty()) protected_text += L"、";
        protected_text += item;
    }
    lines.push_back(L"受保护路径：" + (protected_text.empty() ? L"（无）" : protected_text));
    lines.push_back(L"开机自启配置：" + std::wstring(config.autostart_enabled ? L"true" : L"false"));
    if (!config.game_path.empty()) {
        GameDirValidation validation = ValidateGameDir(config.game_path);
        lines.push_back(L"游戏目录校验：" + std::wstring(validation.ok ? L"通过" : L"未通过") + L"，评分 " +
                        std::to_wstring(validation.score) + L"，特征 " +
                        (validation.features.empty() ? L"无" : Join(validation.features, L"、")));
        lines.push_back(L"可写：" + WritableText(config.game_path));
    } else {
        lines.push_back(L"游戏目录校验：未设置");
    }
    lines.push_back(L"");
    lines.push_back(L"== 开机自启 ==");
    AutostartState state = ReadAutostartState();
    lines.push_back(L"支持：" + std::wstring(AutostartSupported() ? L"true" : L"false"));
    lines.push_back(L"已开启：" + std::wstring(state.enabled ? L"true" : L"false"));
    lines.push_back(L"注册表命令：" + (state.command.empty() ? L"（无）" : state.command));
    lines.push_back(L"当前应写入：" + BuildAutostartCommand());
    lines.push_back(L"");
    lines.push_back(L"== 网络 ==");
    {
        std::wstring proxy = Trim(config.proxy);
        ProxyMode mode = proxy.empty() ? ProxyMode::System
                                       : (IEquals(proxy, L"none") || IEquals(proxy, L"direct") ? ProxyMode::Direct
                                                                                               : ProxyMode::Explicit);
        const TranslationAuthor* probe_author = config.ActiveAuthor();
        GitHubClient client(probe_author ? probe_author->repo_owner : config.repo_owner,
                            probe_author ? probe_author->repo_name : config.repo_name, mode, config.proxy,
                            config.request_timeout, config.connect_timeout, 0, config.github_token);
        auto [ok, message] = client.Probe();
        lines.push_back(L"GitHub API 连通性：" + std::wstring(ok ? L"正常" : L"失败") + L" - " + message);
        if (!client.rate_limit_remaining().empty()) lines.push_back(L"API 剩余配额：" + client.rate_limit_remaining());
    }
    lines.push_back(L"");
    lines.push_back(L"== 进程 ==");
    lines.push_back(DescribeRunning(FindGameProcesses()));
    lines.push_back(L"");
    lines.push_back(L"== 磁盘 ==");
    lines.push_back(L"临时目录剩余空间：" + HumanSize(FreeSpace(TempRoot())) + L"（" + TempRoot() + L"）");
    lines.push_back(L"游戏目录剩余空间：" +
                    HumanSize(FreeSpace(config.game_path.empty() ? AppDataDir() : config.game_path)));

    for (const std::wstring& line : lines) Emit(line);
    return 0;
}

static int RunAutostartToggle(Config& config, ConfigStore& store, bool enable) {
    try {
        AutostartState state = SetAutostart(enable);
        config.autostart_enabled = state.enabled;
        try {
            store.Save(config);
        } catch (const Error& error) {
            LogErrorDetail(error);
        }
        if (state.enabled) {
            Emit(L"已开启开机自启：");
            Emit(L"  " + state.command);
        } else {
            Emit(L"已关闭开机自启。");
        }
        return 0;
    } catch (const Error& error) {
        LogErrorDetail(error);
        ConsoleWrite(error.full_text(), true);
        return 1;
    }
}

static int RunConfigBlkCommand(Config& config, ConfigStore& store, const CliOptions& options) {
    std::wstring game_path = Trim(config.game_path);
    if (game_path.empty()) {
        ConsoleWrite(L"还没有设置 War Thunder 游戏目录，无法修改 config.blk。\n"
                     L"请先运行一次程序完成目录设置，或用 --game-path 指定游戏根目录。",
                     true);
        return 2;
    }
    std::wstring path = ConfigBlkPath(game_path);
    if (!IsFile(path)) {
        ConsoleWrite(L"在 " + game_path + L" 中找不到 config.blk。", true);
        return 2;
    }
    if (options.restore_config_blk) {
        try {
            BlkEditResult result = RestoreConfigBlkFromBackup(game_path);
            Emit(L"已还原 config.blk（备份：" + result.backup_path + L"）");
            return 0;
        } catch (const Error& error) {
            LogErrorDetail(error);
            ConsoleWrite(error.full_text(), true);
            return 1;
        }
    }
    bool enable = options.enable_test_localization;
    try {
        BlkEditResult result = EnsureTestLocalization(game_path, enable);
        if (enable) {
            if (result.changed()) {
                Emit(L"已开启自定义本地化开关：" + result.detail);
                if (!result.backup_path.empty()) Emit(L"原文件已备份为：" + result.backup_path);
                Emit(L"需要重启游戏才会生效。若汉化仍未显示，请在游戏内「设置 → 自定义文本」查看说明。");
            } else {
                Emit(L"无需修改：" + result.detail);
            }
        } else {
            Emit(result.changed() ? L"已关闭自定义本地化开关：" + result.detail : L"无需修改：" + result.detail);
        }
    } catch (const Error& error) {
        LogErrorDetail(error);
        ConsoleWrite(error.full_text(), true);
        return 1;
    }
    config.auto_enable_test_localization = enable;
    try {
        store.Save(config);
    } catch (...) {
    }
    return 0;
}

static void PrintResult(const RunResult& result) {
    Emit(result.message.empty() ? L"（无结果）" : result.message);
    if (!result.local_version.empty() || !result.remote_version.empty()) {
        Emit(L"当前版本：" + (result.local_version.empty() ? L"未知" : result.local_version));
        Emit(L"最新版本：" + (result.remote_version.empty() ? L"未知" : result.remote_version));
    }
    if (!result.install_summary.empty()) Emit(L"安装结果：" + result.install_summary);
    if (!result.error_advice.empty()) Emit(L"建议：" + result.error_advice);
}

int AppMain(const std::vector<std::wstring>& args) {
    CliOptions options;
    std::wstring parse_error;
    if (!ParseCli(args, options, parse_error)) {
        ConsoleWrite(parse_error, true);
        return 2;
    }
    if (options.show_help) {
        ConsoleWrite(kHelpText);
        return 0;
    }
    if (options.check_only && options.force_update) {
        ConsoleWrite(L"参数冲突：--check 与 --update 不能同时使用。\n"
                     L"--check 是只检查不安装，--update 是立即安装，请只用其中一个。",
                     true);
        return 2;
    }
    if (options.show_version) {
        ConsoleWrite(std::wstring(kAppName) + L" v" + Utf8ToWide(kVersion));
        return 0;
    }

    std::wstring migrated_config = MigrateLegacyConfigIfNeeded();
    ConfigStore store;
    Config config = store.Load();
    if (!options.log_level.empty()) config.log_level = ToLower(Trim(options.log_level));

    bool to_console = !(options.silent || (options.auto_mode && options.no_gui) || options.check_only);
    InitLogging(ParseLogLevel(config.log_level), LogsDir(), to_console);

    LogFormat(LogLevel::Info, L"%ls v%ls 启动", kAppName, Utf8ToWide(kVersion).c_str());
    std::wstring arg_text;
    for (const std::wstring& arg : args) {
        if (!arg_text.empty()) arg_text += L" ";
        arg_text += arg;
    }
    LogFormat(LogLevel::Info, L"程序参数：%ls", arg_text.empty() ? L"（无）" : arg_text.c_str());
    LogFormat(LogLevel::Info, L"配置文件：%ls", store.path().c_str());
    LogFormat(LogLevel::Info, L"运行方式：C++ 单文件 EXE（%ls）", ExePath().c_str());
    if (!migrated_config.empty()) {
        LogFormat(LogLevel::Info, L"已从旧配置目录迁移：%ls", migrated_config.c_str());
    }
    if (RemoveLegacyAutostartEntry()) {
        LogMessage(LogLevel::Info, L"已移除旧版（WarThunderChineseModUpdater）的开机自启项");
    }
    if (!IsConfigDirWritable()) {
        LogMessage(LogLevel::Warning,
                   L"无法写入用户配置目录（%APPDATA%\\WTCNUP）。"
                   L"如果程序位于受限磁盘（例如网络盘/工作区盘），请把 EXE 复制到 C: 或 D: 后运行。");
        if (!options.silent) {
            ConsoleWrite(L"警告：无法写入用户配置目录。如果程序位于受限磁盘（例如网络盘/工作区盘），"
                         L"请把 EXE 复制到 C: 或 D: 后运行。",
                         true);
        }
    }
    for (const std::wstring& note : store.notes()) LogFormat(LogLevel::Warning, L"配置字段已修正：%ls", note.c_str());
    if (store.created_new()) LogMessage(LogLevel::Info, L"未找到配置文件，已创建默认配置");
    if (store.recovered_from_corruption()) {
        LogFormat(LogLevel::Warning, L"配置文件损坏，已备份为 %ls 并重建默认配置",
                  store.corrupt_backup_path().empty() ? L"（备份失败）" : store.corrupt_backup_path().c_str());
    }

    // ---- 游戏路径覆盖（必须放在所有早退命令之前）----
    if (!options.game_path.empty()) {
        try {
            std::wstring validated = AssertValidGameDir(options.game_path);
            if (!SamePath(validated, config.game_path)) {
                LogFormat(LogLevel::Info, L"使用命令行指定的游戏目录：%ls（配置文件里记录的是 %ls）",
                          validated.c_str(), config.game_path.empty() ? L"（空）" : config.game_path.c_str());
            }
            config.game_path = validated;
            try {
                store.Save(config);
            } catch (const Error& error) {
                LogErrorDetail(error);
            }
        } catch (const Error& error) {
            LogErrorDetail(error);
            ConsoleWrite(error.full_text(), true);
            return 1;
        }
    }

    // ---- 早退命令 ----
    if (options.diagnose) return RunDiagnose(config, store);
    if (options.detect_game) return RunDetectGame(config);
    if (options.enable_autostart || options.disable_autostart) {
        return RunAutostartToggle(config, store, options.enable_autostart);
    }
    if (options.enable_test_localization || options.disable_test_localization || options.restore_config_blk) {
        return RunConfigBlkCommand(config, store, options);
    }

    bool use_gui = !(options.silent || options.check_only || options.no_gui);
    if (GetEnv(L"WTU_NO_GUI") == L"1") use_gui = false;
    if (!options.ui_shot.empty()) {
        SetUiShotPath(options.ui_shot);
        use_gui = true;
    }

    InstanceLock lock;
    if (!lock.Acquire(use_gui ? 0.0 : 30.0)) {
        if (!use_gui) {
            LogMessage(LogLevel::Info, L"已有另一个更新器实例正在运行，本次退出");
            return 0;
        }
        LogMessage(LogLevel::Info, L"检测到另一个更新器实例正在运行");
        MessageBoxW(nullptr, L"已经有一个更新器窗口在运行了。", L"War Thunder 汉化 Mod 更新器",
                    MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    int code = 0;
    if (use_gui) {
        code = options.auto_mode ? RunAutoWindow(config, store, args) : RunMainWindow(config, store, args);
    } else {
        NullReporter reporter;
        RunOptions run_options;
        run_options.check_only = options.check_only;
        run_options.auto_mode = options.auto_mode;
        run_options.silent = true;
        run_options.force_update = options.force_update;
        UpdaterApp app(config, store, run_options, reporter);
        RunResult result = app.Run();
        PrintResult(result);
        code = ExitCodeFor(result.outcome);
    }
    lock.Release();
    return code;
}

}  // namespace wtu

