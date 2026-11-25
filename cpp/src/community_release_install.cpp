#include "community_release_install.h"

#include "community_index_adapter.h"
#include "community_install_rollback.h"

namespace wtu {

bool CommunityReleaseDownloader::DownloadAndExtract(
    const CommunityIndexVersion& version, const CommunityDownloadOptions& options,
    const DownloadProgress& progress, const StatusCallback& status,
    const CancelCallback& cancelled, CommunityDownloadResult& out,
    std::wstring* error) {
    if (error) error->clear();
    out = CommunityDownloadResult{};
    try {
        CommunityReleaseResolverConfig resolver_config;
        resolver_config.owner = options.owner;
        resolver_config.repo = options.repo;
        resolver_config.proxy_mode = options.proxy_mode;
        resolver_config.proxy = options.proxy;
        resolver_config.timeout_seconds = options.timeout_seconds;
        resolver_config.connect_timeout_seconds = options.connect_timeout_seconds;
        resolver_config.retry_count = options.retry_count;
        CommunityResolvedAsset resolved;
        if (!CommunityReleaseResolver(resolver_config).Resolve(version, resolved, error)) {
            return false;
        }
        Workspace workspace = NewWorkspace(version.release_tag, version.asset_name);
        workspace.Create();
        out.workspace = workspace;
        out.resolved = resolved;
        GitHubProvider provider(options.proxy_mode, options.proxy, options.timeout_seconds,
                                options.connect_timeout_seconds, options.download_timeout_seconds,
                                options.retry_count, L"");
        DownloadResult download = DownloadReleaseAsset(workspace, resolved.release, resolved.asset,
                                                       provider, progress, status, cancelled);
        if (download.size != (int64_t)version.asset_size ||
            (!download.expected_sha256.empty() && download.expected_sha256 != version.asset_sha256)) {
            throw MakeError(L"下载结果与索引记录不一致。", "COMMUNITY_DOWNLOAD_MISMATCH");
        }
        if (!CommunityIndexAdapter::VerifyAsset(workspace.zip_path, version, error)) {
            throw MakeError(L"下载 ZIP 的 SHA256/大小校验失败。", "COMMUNITY_PACKAGE_HASH");
        }
        VerifyReport verified = VerifyZip(workspace.zip_path, (int64_t)version.asset_size,
                                         version.asset_sha256);
        if (!verified.ok || !verified.size_checked || !verified.hash_checked) {
            throw MakeError(L"ZIP 安全校验失败。", "COMMUNITY_ZIP_VERIFY");
        }
        auto [verify_again, extracted] = ExtractIntoWorkspace(workspace, version.release_tag,
                                                              version.asset_name);
        if (!verify_again.ok || extracted.file_count == 0) {
            throw MakeError(L"ZIP 解压失败。", "COMMUNITY_ZIP_EXTRACT");
        }
        out.extracted = extracted;
        return true;
    } catch (const Error& error_value) {
        out.workspace.Cleanup();
        out = CommunityDownloadResult{};
        if (error) *error = error_value.full_text();
        return false;
    } catch (const std::exception& error_value) {
        out.workspace.Cleanup();
        out = CommunityDownloadResult{};
        if (error) *error = Utf8ToWide(error_value.what());
        return false;
    }
}

bool InstallCommunityPackage(const CommunityDownloadResult& package,
                             const std::wstring& game_path,
                             const std::wstring& author_id,
                             const std::wstring& author_name,
                             const ProtectedPathPolicy& policy,
                             const std::function<void(size_t, size_t, const std::wstring&)>& progress,
                             InstallReport* report,
                             std::wstring* error,
                             std::wstring* rollback_root) {
    if (game_path.empty() || package.extracted.root.empty()) {
        if (error) *error = L"游戏目录或已解压内容为空。";
        return false;
    }
    const std::wstring files_root = JoinPath(package.extracted.root, L"files");
    const std::wstring source_root = IsDirectory(files_root) ? files_root : package.extracted.root;
    const std::wstring installed_label = package.resolved.expected.translation_version.empty()
                                             ? package.resolved.release.tag_name
                                             : package.resolved.expected.translation_version;
    CommunityInstallSnapshot snapshot;
    try {
        PreflightCheck(game_path, source_root, policy, 0);
        if (!CreateCommunityInstallSnapshot(game_path, source_root, snapshot, error)) return false;
        InstallReport result = InstallFiles(game_path, source_root,
                                            installed_label, author_id,
                                            author_name, policy, false, progress);
        if (!result.ok()) {
            std::wstring rollback_error;
            if (!RollbackCommunityInstall(snapshot.root, &rollback_error)) {
                if (error) *error = result.summary() + L"；自动回滚失败：" + rollback_error;
            } else if (error) {
                *error = result.summary() + L"；已自动回滚。";
            }
            if (report) *report = result;
            return false;
        }
        if (rollback_root) *rollback_root = snapshot.root;
        if (report) *report = result;
        return true;
    } catch (const Error& error_value) {
        std::wstring rollback_error;
        if (snapshot.valid && !RollbackCommunityInstall(snapshot.root, &rollback_error)) {
            if (error) *error = error_value.full_text() + L"；自动回滚失败：" + rollback_error;
        } else if (error) {
            *error = error_value.full_text();
        }
        return false;
    }
}

}  // namespace wtu
