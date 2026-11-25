// 更新流程：临时工作区、下载源、版本检查、覆盖安装。
#pragma once

#include "common.h"
#include "net.h"
#include "system.h"
#include "zip.h"

#include <functional>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace wtu {

// ===========================================================================
// 临时工作区
// ===========================================================================
struct Workspace {
    std::wstring root;
    std::wstring zip_path;
    std::wstring extract_dir;

    void Create();
    void Cleanup();
    void CleanupZip();
    void ResetExtracted();
};

Workspace NewWorkspace(const std::wstring& release_tag, const std::wstring& asset_name);
int PurgeStaleWorkspaces(int max_age_seconds = 3 * 24 * 3600);

// ===========================================================================
// 下载
// ===========================================================================
using DownloadProgress = std::function<void(int64_t done, int64_t total, double speed)>;
using StatusCallback = std::function<void(const std::wstring&)>;
using CancelCallback = std::function<bool()>;

struct DownloadResult {
    std::wstring path;
    int64_t size = 0;
    std::string sha256;
    std::wstring provider;
    double elapsed_seconds = 0.0;
    std::string expected_sha256;

    std::wstring speed_display() const;
};

class DownloadProvider {
public:
    virtual ~DownloadProvider() = default;
    virtual std::wstring name() const = 0;
    virtual std::wstring display_name() const = 0;
    virtual bool IsAvailable(std::wstring& message) = 0;
    virtual DownloadResult Download(const Asset& asset, const std::wstring& destination,
                                    const DownloadProgress& progress, const StatusCallback& status,
                                    const CancelCallback& cancelled) = 0;
};

class GitHubProvider : public DownloadProvider {
public:
    GitHubProvider(ProxyMode proxy_mode, std::wstring proxy, int timeout_seconds, int connect_timeout_seconds,
                   int download_timeout_seconds, int retry_count, std::wstring token,
                   std::wstring preferred_url = std::wstring(), std::wstring preferred_label = std::wstring());

    std::wstring name() const override { return L"github"; }
    std::wstring display_name() const override { return L"GitHub 官方源"; }
    bool IsAvailable(std::wstring& message) override;
    DownloadResult Download(const Asset& asset, const std::wstring& destination, const DownloadProgress& progress,
                            const StatusCallback& status, const CancelCallback& cancelled) override;

private:
    std::wstring RouteLabelFor(const std::wstring& url) const;
    DownloadResult DownloadOnce(const std::wstring& url, const std::wstring& target, const Asset& asset,
                                const DownloadProgress& progress, const StatusCallback& status,
                                const CancelCallback& cancelled);

    ProxyMode proxy_mode_;
    std::wstring proxy_;
    int timeout_seconds_;
    int connect_timeout_seconds_;
    int download_timeout_seconds_;
    int retry_count_;
    std::wstring token_;
    std::wstring preferred_url_;
    std::wstring preferred_label_;
};

class MirrorProvider : public DownloadProvider {
public:
    std::wstring name() const override { return L"mirror"; }
    std::wstring display_name() const override { return L"镜像源（未启用）"; }
    bool IsAvailable(std::wstring& message) override;
    DownloadResult Download(const Asset& asset, const std::wstring& destination, const DownloadProgress& progress,
                            const StatusCallback& status, const CancelCallback& cancelled) override;
};

std::unique_ptr<DownloadProvider> CreateProvider(const Config& config, const Release& release, const Asset& asset);
DownloadResult DownloadReleaseAsset(const Workspace& workspace, const Release& release, const Asset& asset,
                                    DownloadProvider& provider, const DownloadProgress& progress,
                                    const StatusCallback& status, const CancelCallback& cancelled);

// 把下载源模板展开为实际 URL（{owner} {repo} {tag} {name} {browser_url} {api_url}）
std::wstring ExpandDownloadTemplate(const Config& config, const Release& release, const Asset& asset,
                                    const DownloadSource& source);
// 测试下载源连通性（官方源会探测当前作者的 GitHub 仓库）
std::pair<bool, std::wstring> TestDownloadSource(const Config& config, const DownloadSource* source);

// ===========================================================================
// 版本检查
// ===========================================================================
struct CheckResult {
    bool needs_update = false;
    std::wstring local_version;
    std::wstring remote_version;
    std::wstring local_source;
    std::wstring reason;
    std::wstring local_installed_time;

    std::wstring local_display() const;
    std::wstring remote_display() const;
    std::wstring describe() const;
};

std::tuple<std::wstring, std::wstring, std::wstring> ResolveLocalVersion(const Config& config,
                                                                        const std::wstring& game_path);
CheckResult CheckForUpdate(const Config& config, const Release& release, const std::wstring& game_path, bool force);
void RecordInstalledVersion(Config& config, const std::wstring& release_tag, const std::wstring& author_id);

// ===========================================================================
// 安装
// ===========================================================================
class ProtectedPathPolicy {
public:
    explicit ProtectedPathPolicy(const std::vector<std::wstring>& protected_paths);

    bool IsProtected(const std::vector<std::wstring>& parts) const;
    bool IsProtectedFile(const std::vector<std::wstring>& parts) const;
    bool IsInsideProtectedDir(const std::vector<std::wstring>& parts) const;
    size_t count() const { return entries_.size(); }
    std::wstring describe() const;

private:
    std::vector<std::vector<std::wstring>> entries_;
};

struct InstallReport {
    int added = 0;
    int updated = 0;
    int unchanged = 0;
    int skipped_protected = 0;
    std::vector<std::pair<std::wstring, std::wstring>> failed;
    std::vector<std::wstring> protected_skipped_paths;
    std::vector<std::wstring> installed_files;
    std::wstring release_tag;

    bool ok() const { return failed.empty(); }
    std::wstring summary() const;
};

void PreflightCheck(const std::wstring& game_path, const std::wstring& source_root,
                    const ProtectedPathPolicy& policy, uint64_t required_bytes);
InstallReport InstallFiles(const std::wstring& game_path, const std::wstring& source_root,
                           const std::wstring& release_tag, const std::wstring& author_id,
                           const std::wstring& author_name, const ProtectedPathPolicy& policy, bool remove_stale,
                           const std::function<void(size_t, size_t, const std::wstring&)>& progress);

std::wstring ReadMarkerRelease(const std::wstring& game_path);
bool ReadMarkerInfo(const std::wstring& game_path, Json& out);

// 解压到工作区（校验 + 解压），返回解压内容根目录
std::pair<VerifyReport, ExtractReport> ExtractIntoWorkspace(const Workspace& workspace,
                                                            const std::wstring& release_tag,
                                                            const std::wstring& asset_name);

}  // namespace wtu
