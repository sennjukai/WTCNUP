// 社区投稿（Phase 0）。
//
// 这是一个独立模块：不依赖更新器的版本检查、下载与安装逻辑。
// 只复用 common 的 JSON/文件/哈希能力，以及 net 的 WinHTTP 传输层。
#pragma once

#include "common.h"
#include "community_submission_v2.h"
#include "net.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace wtu {

// ===========================================================================
// 投稿配置（community.json；Token 不在这里）
// ===========================================================================
struct CommunityConfig {
    std::wstring oauth_client_id;                 // GitHub OAuth App Client ID，可公开
    std::wstring submissions_repo;                // 例如 your-name/WTCNUP-Submissions
    std::wstring base_branch = L"main";
    std::wstring api_base = L"https://api.github.com";
    std::wstring oauth_base = L"https://github.com";
    std::wstring proxy;                           // 空 = 系统代理；none = 直连
    int request_timeout = 30;
    int connect_timeout = 10;
    int retry_count = 3;
    int request_delay_ms = 1000;                  // 串行写请求之间的间隔

    std::wstring author_name;
    std::wstring work_name;
    std::wstring game_version;
    std::wstring translation_version;
    std::wstring notes;
    std::wstring last_folder;

    int max_files = 300;
    uint64_t max_total_bytes = 50ull * 1024 * 1024;
    uint64_t max_file_bytes = 10ull * 1024 * 1024;
    std::vector<std::wstring> allowed_extensions;

    bool IsConfigured() const;
    std::wstring RepoOwner() const;
    std::wstring RepoName() const;
    std::wstring ForkFullName(const std::wstring& login) const;
    void EnsureDefaults();
    std::vector<std::wstring> Validate();  // 就地修正，返回说明
};

// %APPDATA%\WTCNUP\community.json
std::wstring CommunityConfigPath();
CommunityConfig LoadCommunityConfig(bool create_if_missing = true);
void SaveCommunityConfig(const CommunityConfig& config);

// ===========================================================================
// Token（Windows Credential Manager，绝不明文写配置文件/日志）
// ===========================================================================
bool HasStoredCommunityToken();
std::wstring LoadCommunityToken();
void StoreCommunityToken(const std::wstring& token);
void DeleteCommunityToken();

// ===========================================================================
// OAuth Device Flow
// ===========================================================================
struct DeviceFlow {
    std::string device_code;
    std::string user_code;
    std::wstring verification_uri;
    int expires_in = 900;
    int interval = 5;
};

struct GitHubUser {
    int64_t id = 0;
    std::wstring login;
    std::wstring name;
    std::wstring html_url;
};

struct DeviceLoginResult {
    GitHubUser user;
    std::wstring token;
};

DeviceFlow StartDeviceFlow(const CommunityConfig& config);
// 用户完成浏览器授权后返回；取消时抛 USER_CANCELLED
DeviceLoginResult WaitForDeviceLogin(const CommunityConfig& config, const DeviceFlow& flow,
                                     const std::function<void(const std::wstring&)>& status,
                                     const std::function<bool()>& cancelled);
GitHubUser FetchCurrentUser(const CommunityConfig& config, const std::wstring& token);
bool OpenBrowserUrl(const std::wstring& url);

// ===========================================================================
// 文件扫描
// ===========================================================================
struct SubmissionFile {
    std::wstring relative_path;  // 始终使用 '/'，例如 lang/chinese.csv
    std::wstring full_path;
    uint64_t size = 0;
    std::string sha256;
};

struct ScanResult {
    std::vector<SubmissionFile> files;
    uint64_t total_size = 0;
    std::vector<std::wstring> warnings;
};

// 抛 Error（COMMUNITY_*）；只读扫描，不执行任何文件
ScanResult ScanSubmissionFolder(const std::wstring& root, const CommunityConfig& config);
bool IsSafeSubmissionPath(const std::wstring& relative_path, std::wstring& reason);
bool HasArchiveOrExecutableSignature(const std::wstring& path, std::wstring& kind);
std::wstring NormalizeSubmissionRelativePath(const std::wstring& path);

// ===========================================================================
// 上传 / PR
// ===========================================================================
struct SubmissionMetadata {
    std::wstring author_name;
    std::wstring work_name;
    std::wstring game_version;
    std::wstring translation_version;
    std::wstring notes;
};

std::wstring ZeroPadNumber(int value);  // 123 -> "000123"

struct SubmissionResult {
    std::wstring submission_id;
    int pr_number = 0;
    std::wstring pr_url;
    std::wstring branch;
    std::wstring fork_full_name;
    int uploaded_files = 0;
    uint64_t uploaded_bytes = 0;
    bool id_update_skipped = false;
    std::vector<std::wstring> warnings;
};

struct SubmissionV2SubmitResult {
    std::wstring submission_uid;
    std::wstring branch;
    std::wstring fork_full_name;
    std::wstring pr_url;
    int pr_number = 0;
    int uploaded_files = 0;
    uint64_t uploaded_bytes = 0;
};

struct RepairOutcome {
    int pr_number = 0;
    std::wstring pr_url;
    std::wstring submission_id;
    bool repaired = false;
    std::wstring message;
};

using CommunityProgress = std::function<void(const std::wstring& phase, int done, int total,
                                             const std::wstring& detail)>;
using CommunityStatus = std::function<void(const std::wstring&)>;
using CommunityCancel = std::function<bool()>;

class CommunityClient {
public:
    CommunityClient(CommunityConfig config, std::wstring token);

    GitHubUser GetUser();
    // 扫描 + Fork + Blob/Tree/Commit + PR；失败抛 Error
    SubmissionResult SubmitFolder(const std::wstring& folder, const SubmissionMetadata& metadata,
                                  const CommunityProgress& progress, const CommunityStatus& status,
                                  const CommunityCancel& cancelled);

    // Independent Schema v2 submission path. Reuses the existing OAuth token,
    // fork/ref/blob/tree/commit/PR transport but never calls the legacy v1
    // BuildSubmissionJson. Does not update a SUB- display id after PR creation.
    SubmissionV2SubmitResult SubmitFolderV2(
        const std::wstring& folder, const v2::SubmissionMetadataV2& metadata,
        const CommunityProgress& progress, const CommunityStatus& status,
        const CommunityCancel& cancelled);
    // 修复已创建 PR 但 SUB 编号回填未完成/结果不确定的投稿。
    // pr_filter=0 表示处理当前账号/仓库下所有可安全修复的记录。
    std::vector<RepairOutcome> RepairPendingSubmissions(
        int pr_filter, const CommunityProgress& progress, const CommunityStatus& status,
        const CommunityCancel& cancelled);

private:
    struct ApiResult {
        int status = 0;
        Json json;
    };

    ApiResult Call(const std::wstring& method, const std::wstring& path, const Json* body);
    ApiResult CallWithRetry(const std::wstring& method, const std::wstring& path, const Json* body);
    std::wstring CreateBlob(const std::wstring& fork, const std::vector<uint8_t>& content,
                            const CommunityCancel& cancelled);
    std::wstring CreateBlobText(const std::wstring& fork, const std::string& text,
                                const CommunityCancel& cancelled);
    void SleepWithCancel(int milliseconds, const CommunityCancel& cancelled);

    CommunityConfig config_;
    std::wstring token_;
    std::wstring proxy_;
    HttpClient http_;
};

// 供 UI/CLI 共用：生成待上传的 submission.json（不会联网）
Json BuildSubmissionJson(const CommunityConfig& config, const SubmissionMetadata& metadata,
                         const ScanResult& scan, const std::wstring& github_user,
                         const std::wstring& submission_id = L"SUB-PENDING");

}  // namespace wtu
