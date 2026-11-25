// 应用编排与命令行入口。
#pragma once

#include "common.h"
#include "net.h"
#include "system.h"
#include "update.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace wtu {

struct CommunityCurrentState;

enum class Outcome { UpToDate, Updated, CheckOnly, Cancelled, Failed, NeedsSetup };

int ExitCodeFor(Outcome outcome);

struct RunOptions {
    bool check_only = false;
    bool auto_mode = false;
    bool silent = false;
    bool force_update = false;
    // Explicit "install official localization" action: bypass community routing
    // and clear the previously installed community mod before installing.
    bool install_official = false;
    bool ignore_lock = false;
    int allow_auto_close_game = -1;  // -1 = 跟随配置
    std::function<std::vector<ProcessInfo>()> game_process_probe;
};

struct RunResult {
    Outcome outcome = Outcome::Failed;
    std::wstring local_version;
    std::wstring remote_version;
    std::wstring release_tag;
    std::wstring release_notes;
    std::wstring release_published;
    std::wstring release_url;
    std::wstring asset_name;
    std::wstring game_path;
    std::wstring message;
    std::wstring error_message;
    std::wstring error_advice;
    std::wstring install_summary;
    int protected_skipped = 0;
    bool needs_manual_game_dir = false;
    double elapsed_seconds = 0.0;
};

class Reporter {
public:
    virtual ~Reporter() = default;
    virtual void Status(const std::wstring& message) = 0;
    virtual void Detail(const std::wstring& message) = 0;
    virtual void Progress(double fraction, const std::wstring& text) = 0;
    virtual void ReportError(const Error& error) = 0;
    virtual bool AskCloseGame(bool before_update, const std::wstring& message) = 0;
    virtual std::wstring AskChooseGameDir(const std::vector<std::wstring>& candidates, const std::wstring& message) = 0;
    virtual bool Cancelled() = 0;
};

class NullReporter : public Reporter {
public:
    std::vector<std::wstring> lines;

    void Status(const std::wstring& message) override;
    void Detail(const std::wstring& message) override;
    void Progress(double, const std::wstring&) override {}
    void ReportError(const Error& error) override;
    bool AskCloseGame(bool, const std::wstring&) override { return false; }
    std::wstring AskChooseGameDir(const std::vector<std::wstring>& candidates, const std::wstring&) override {
        return candidates.empty() ? std::wstring() : candidates.front();
    }
    bool Cancelled() override { return false; }
};

class UpdaterApp {
public:
    UpdaterApp(Config& config, ConfigStore& store, RunOptions options, Reporter& reporter);

    RunResult Run();

    const Release* release() const { return has_release_ ? &release_ : nullptr; }

private:
    RunResult RunPipeline();
    RunResult RunCommunityPipeline(const CommunityCurrentState& current);
    void ClearCommunityInstallForOfficial(const std::wstring& game_path,
                                          const ProtectedPathPolicy& policy);
    std::wstring EnsureGameDir();
    void HandleTestLocalization(const std::wstring& game_path);
    void WarnUnsafeLocation();
    void EnsureAutostartEntry();
    Release FetchLatestRelease();
    void HandleGameRunning(bool before_update);
    bool AutoCloseAllowed() const;
    void SaveConfig();
    void LogConfigSummary();
    void DownloadProgress(int64_t done, int64_t total, double speed);
    void InstallProgress(size_t done, size_t total, const std::wstring& current);

    Config& config_;
    ConfigStore& store_;
    RunOptions options_;
    Reporter& reporter_;
    Release release_;
    bool has_release_ = false;
    std::chrono::steady_clock::time_point started_;
};

// 命令行入口（main 调用）
int AppMain(const std::vector<std::wstring>& args);

// 输出到控制台（无控制台时静默）
void ConsoleWrite(const std::wstring& text, bool error_stream = false);
bool AttachParentConsole();

}  // namespace wtu
