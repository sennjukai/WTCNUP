#include "update.h"

#include "zip.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <set>
#include <thread>

namespace wtu {

// ===========================================================================
// 工作区
// ===========================================================================
static std::wstring SafeComponent(const std::wstring& value) {
    std::wstring cleaned;
    for (wchar_t ch : Trim(value)) {
        if ((ch >= L'0' && ch <= L'9') || (ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z') ||
            ch == L'.' || ch == L'_' || ch == L'-') {
            cleaned.push_back(ch);
        } else {
            cleaned.push_back(L'_');
        }
        if (cleaned.size() >= 64) break;
    }
    return cleaned.empty() ? L"release" : cleaned;
}

static std::wstring SafeFileName(const std::wstring& value) {
    std::wstring name = value;
    size_t pos = name.find_last_of(L"\\/");
    if (pos != std::wstring::npos) name = name.substr(pos + 1);
    std::wstring cleaned;
    for (wchar_t ch : name) {
        if ((ch >= L'0' && ch <= L'9') || (ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z') ||
            ch == L'.' || ch == L'_' || ch == L'-' || ch == L' ') {
            cleaned.push_back(ch);
        } else {
            cleaned.push_back(L'_');
        }
    }
    cleaned = Trim(cleaned);
    return cleaned.empty() ? L"package.zip" : cleaned;
}

void Workspace::Create() { EnsureDir(root); }

void Workspace::Cleanup() { RemoveTree(root); }

void Workspace::CleanupZip() { RemoveFile(zip_path); }

void Workspace::ResetExtracted() {
    RemoveTree(extract_dir);
    EnsureDir(extract_dir);
}

Workspace NewWorkspace(const std::wstring& release_tag, const std::wstring& asset_name) {
    Workspace workspace;
    std::wstring safe_tag = SafeComponent(release_tag.empty() ? L"release" : release_tag);
    std::wstring root = JoinPath(TempRoot(), safe_tag + L"-" + Utf8ToWide(RandomHex8()));
    workspace.root = root;
    workspace.zip_path = JoinPath(root, SafeFileName(asset_name.empty() ? L"package.zip" : asset_name));
    workspace.extract_dir = JoinPath(root, L"extracted");
    workspace.Create();
    return workspace;
}

int PurgeStaleWorkspaces(int max_age_seconds) {
    std::wstring base = TempRoot();
    if (!IsDirectory(base)) return 0;
    WIN32_FIND_DATAW data{};
    HANDLE handle = FindFirstFileW(LongPath(JoinPath(base, L"*")).c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE) return 0;
    int removed = 0;
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER now_value{};
    now_value.LowPart = now.dwLowDateTime;
    now_value.HighPart = now.dwHighDateTime;
    do {
        std::wstring name = data.cFileName;
        if (name == L"." || name == L".." || name == L"cache") continue;
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        ULARGE_INTEGER write_value{};
        write_value.LowPart = data.ftLastWriteTime.dwLowDateTime;
        write_value.HighPart = data.ftLastWriteTime.dwHighDateTime;
        uint64_t age_100ns = now_value.QuadPart > write_value.QuadPart ? now_value.QuadPart - write_value.QuadPart : 0;
        uint64_t age_seconds = age_100ns / 10000000ull;
        if (age_seconds < (uint64_t)max_age_seconds) continue;
        RemoveTree(JoinPath(base, name));
        ++removed;
    } while (FindNextFileW(handle, &data));
    FindClose(handle);
    if (removed) LogFormat(LogLevel::Info, L"已清理 %d 个过期的临时工作目录", removed);
    return removed;
}

// ===========================================================================
// 下载
// ===========================================================================
static ProxyMode ParseProxyMode(const std::wstring& proxy) {
    std::wstring text = Trim(proxy);
    if (text.empty()) return ProxyMode::System;
    if (IEquals(text, L"none") || IEquals(text, L"direct")) return ProxyMode::Direct;
    return ProxyMode::Explicit;
}

std::wstring DownloadResult::speed_display() const {
    if (elapsed_seconds <= 0) return L"未知";
    double speed = (double)size / elapsed_seconds;
    return HumanSize((uint64_t)speed) + L"/s";
}

GitHubProvider::GitHubProvider(ProxyMode proxy_mode, std::wstring proxy, int timeout_seconds,
                               int connect_timeout_seconds, int download_timeout_seconds, int retry_count,
                               std::wstring token, std::wstring preferred_url, std::wstring preferred_label)
    : proxy_mode_(proxy_mode),
      proxy_(std::move(proxy)),
      timeout_seconds_(std::max(3, timeout_seconds)),
      connect_timeout_seconds_(std::max(3, connect_timeout_seconds)),
      download_timeout_seconds_(std::max(3, download_timeout_seconds)),
      retry_count_(std::max(0, retry_count)),
      token_(Trim(token)),
      preferred_url_(Trim(preferred_url)),
      preferred_label_(Trim(preferred_label)) {}

bool GitHubProvider::IsAvailable(std::wstring& message) {
    message = L"可访问 github.com";
    return true;
}

static std::wstring PartPath(const std::wstring& target) { return target + L".part"; }

static bool IsApiAssetUrl(const std::wstring& url) {
    std::wstring lowered = ToLower(url);
    return lowered.find(L"api.github.com") != std::wstring::npos &&
           lowered.find(L"/releases/assets/") != std::wstring::npos;
}

static std::wstring RouteLabel(const std::wstring& url) {
    return IsApiAssetUrl(url) ? L"GitHub API 资产接口" : L"GitHub 下载页";
}

std::wstring GitHubProvider::RouteLabelFor(const std::wstring& url) const {
    if (!preferred_url_.empty() && url == preferred_url_) {
        return preferred_label_.empty() ? L"自定义下载源" : preferred_label_;
    }
    return RouteLabel(url);
}

DownloadResult GitHubProvider::DownloadOnce(const std::wstring& url, const std::wstring& target,
                                            const Asset& asset, const DownloadProgress& progress,
                                            const StatusCallback& status, const CancelCallback& cancelled) {
    std::wstring part = PartPath(target);
    RemoveFile(part);

    bool api_route = IsApiAssetUrl(url);
    int route_timeout = api_route ? timeout_seconds_ : download_timeout_seconds_;
    HttpClient client(proxy_mode_, proxy_, timeout_seconds_, connect_timeout_seconds_);

    std::vector<std::pair<std::wstring, std::wstring>> headers = {
        {L"User-Agent", L"WarThunderChineseModUpdater/" + Utf8ToWide(kVersion)},
        {L"Accept", L"application/octet-stream"},
        {L"Accept-Encoding", L"identity"},
    };
    if (api_route) headers.push_back({L"X-GitHub-Api-Version", L"2022-11-28"});
    if (!token_.empty()) headers.push_back({L"Authorization", L"Bearer " + token_});

    auto started = std::chrono::steady_clock::now();
    auto last_report = started;
    int64_t downloaded = 0;
    std::vector<uint8_t> first_bytes;
    HANDLE file = INVALID_HANDLE_VALUE;
    bool write_failed = false;
    std::string write_error;

    auto sink = [&](const uint8_t* data, size_t size) -> bool {
        if (cancelled && cancelled()) return false;
        if (file == INVALID_HANDLE_VALUE) {
            file = CreateFileW(LongPath(part).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE) {
                write_failed = true;
                write_error = "CreateFile failed: " + std::to_string(GetLastError());
                return false;
            }
        }
        DWORD written = 0;
        if (!WriteFile(file, data, (DWORD)size, &written, nullptr) || written != size) {
            write_failed = true;
            write_error = "WriteFile failed: " + std::to_string(GetLastError());
            return false;
        }
        if (first_bytes.size() < 16) {
            size_t take = std::min<size_t>(16 - first_bytes.size(), size);
            first_bytes.insert(first_bytes.end(), data, data + take);
        }
        downloaded += (int64_t)size;
        if (progress) {
            auto now = std::chrono::steady_clock::now();
            double elapsed = std::chrono::duration<double>(now - last_report).count();
            if (elapsed >= 0.1) {
                last_report = now;
                double total_elapsed = std::chrono::duration<double>(now - started).count();
                progress(downloaded, asset.size, downloaded / std::max(0.000001, total_elapsed));
            }
        }
        return true;
    };

    HttpResponse response;
    try {
        response = client.GetStream(url, headers, route_timeout, sink);
    } catch (...) {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        RemoveFile(part);
        throw;
    }
    if (file != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(file);
        CloseHandle(file);
        file = INVALID_HANDLE_VALUE;
    }

    if (cancelled && cancelled()) {
        RemoveFile(part);
        throw MakeError(L"更新已被取消。", "USER_CANCELLED");
    }
    if (write_failed) {
        RemoveFile(part);
        throw MakeError(L"下载文件写入失败。", "INSTALL", L"请检查磁盘空间与临时目录权限后重试。", write_error);
    }
    if (response.status != 200) {
        RemoveFile(part);
        throw MakeError(L"下载失败（HTTP " + std::to_wstring(response.status) + L"）。", "DOWNLOAD",
                        L"请稍后重试；若持续失败请更换网络或配置代理。", "url=" + WideToUtf8(url));
    }

    std::wstring content_type = response.header(L"content-type");
    LogFormat(LogLevel::Debug, L"下载响应 Content-Type：%ls", content_type.c_str());
    // 内容嗅探：捕获"下载到 HTML 错误页"的常见网络故障
    std::string head(first_bytes.begin(), first_bytes.end());
    std::string head_lower = ToLower(head);
    if (head_lower.rfind("<!doctype", 0) == 0 || head_lower.rfind("<html", 0) == 0) {
        RemoveFile(part);
        throw MakeError(L"下载到的内容不是安装包，而是网页内容。", "DOWNLOAD",
                        L"网络可能被运营商或路由器劫持，请更换网络或配置代理后重试。",
                        "content-type=" + WideToUtf8(content_type));
    }

    uint64_t actual_size = FileSize(part);
    if (asset.size > 0 && actual_size != (uint64_t)asset.size) {
        RemoveFile(part);
        throw MakeError(L"下载的文件不完整。", "DOWNLOAD_INCOMPLETE", L"请重试；若反复出现请更换网络环境。",
                        "expected=" + std::to_string(asset.size) + " actual=" + std::to_string(actual_size));
    }

    std::string actual_sha256 = Sha256File(part);
    std::string expected_sha256 = asset.sha256();
    if (!expected_sha256.empty() && ToLower(actual_sha256) != ToLower(expected_sha256)) {
        RemoveFile(part);
        throw MakeError(L"下载文件的校验值与官方记录不一致。", "ZIP_HASH_MISMATCH",
                        L"请重试；若反复出现请更换网络环境或配置代理。",
                        "expected=" + expected_sha256 + " actual=" + actual_sha256);
    }
    if (EndsWithI(target, L".zip")) {
        bool magic = first_bytes.size() >= 4 && first_bytes[0] == 'P' && first_bytes[1] == 'K' &&
                     ((first_bytes[2] == 3 && first_bytes[3] == 4) || (first_bytes[2] == 5 && first_bytes[3] == 6) ||
                      (first_bytes[2] == 7 && first_bytes[3] == 8));
        if (!magic) {
            RemoveFile(part);
            throw MakeError(L"下载到的文件不是有效的 ZIP 压缩包。", "ZIP_NOT_ZIP",
                            L"请重试；若反复出现请向 Mod 作者反馈该版本的打包问题。", "bad zip magic");
        }
    }

    if (!MoveFileExW(LongPath(part).c_str(), LongPath(target).c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        RemoveFile(part);
        throw MakeError(L"无法保存下载文件。", "INSTALL", L"请关闭占用该文件的程序后重试。",
                        "MoveFileEx failed: " + std::to_string(GetLastError()));
    }

    double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    if (progress) progress((int64_t)actual_size, (int64_t)actual_size, (double)actual_size / std::max(0.000001, elapsed));
    if (status) status(L"下载完成（" + HumanSize(actual_size) + L"）");
    LogFormat(LogLevel::Info, L"下载完成：%ls，%ls，用时 %.1f 秒", target.c_str(), HumanSize(actual_size).c_str(),
              elapsed);

    DownloadResult result;
    result.path = target;
    result.size = (int64_t)actual_size;
    result.sha256 = actual_sha256;
    result.provider = L"github";
    result.elapsed_seconds = elapsed;
    result.expected_sha256 = expected_sha256;
    return result;
}

DownloadResult GitHubProvider::Download(const Asset& asset, const std::wstring& destination,
                                        const DownloadProgress& progress, const StatusCallback& status,
                                        const CancelCallback& cancelled) {
    std::wstring target = destination;
    EnsureDir(target.substr(0, target.find_last_of(L'\\')));

    int64_t expected_size = asset.size;
    std::string expected_sha256 = asset.sha256();

    if (IsFile(target) && expected_size > 0 && (int64_t)FileSize(target) == expected_size) {
        if (status) status(L"发现已下载的安装包，正在校验…");
        std::string actual = Sha256File(target);
        if (expected_sha256.empty() || ToLower(actual) == ToLower(expected_sha256)) {
            LogFormat(LogLevel::Info, L"复用已下载的安装包：%ls", target.c_str());
            DownloadResult result;
            result.path = target;
            result.size = expected_size;
            result.sha256 = actual;
            result.provider = L"github";
            result.elapsed_seconds = 0;
            result.expected_sha256 = expected_sha256;
            return result;
        }
        LogMessage(LogLevel::Warning, L"已存在的下载文件校验不一致，将重新下载");
        RemoveFile(target);
    }

    if (expected_size > 0) {
        uint64_t free = FreeSpace(target);
        const uint64_t headroom = 32ull * 1024 * 1024;
        if (free && free < (uint64_t)expected_size + headroom) {
            throw MakeError(L"临时目录所在磁盘空间不足，无法下载更新包。", "NO_SPACE",
                            L"需要约 " + HumanSize((uint64_t)expected_size + headroom) + L"，当前可用 " +
                                HumanSize(free) + L"。请清理磁盘后重试。",
                            "free=" + std::to_string(free));
        }
    }

    std::vector<std::wstring> candidates;
    if (!preferred_url_.empty()) candidates.push_back(preferred_url_);
    for (const std::wstring& candidate : asset.download_candidates()) {
        if (std::find(candidates.begin(), candidates.end(), candidate) == candidates.end()) {
            candidates.push_back(candidate);
        }
    }
    if (candidates.empty()) {
        throw MakeError(L"该文件没有可用的下载地址。", "DOWNLOAD", L"请稍后重试或向 Mod 作者反馈。",
                        "both urls empty");
    }
    if (candidates.size() > 1) {
        LogFormat(LogLevel::Debug, L"该安装包有 %zu 条下载路径，失败时会自动改用下一条", candidates.size());
    }

    int attempts = retry_count_ + 1;
    Error last_error(L"下载失败。", "DOWNLOAD");
    for (int attempt = 1; attempt <= attempts; ++attempt) {
        if (cancelled && cancelled()) throw MakeError(L"更新已被取消。", "USER_CANCELLED");
        bool advanced = false;
        for (size_t index = 0; index < candidates.size(); ++index) {
            const std::wstring& url = candidates[index];
            try {
                return DownloadOnce(url, target, asset, progress, status, cancelled);
            } catch (const Error& error) {
                last_error = error;
                bool retryable = error.code == "NETWORK" || error.code == "NET_TIMEOUT" ||
                                 error.code == "NET_DNS" || error.code == "NET_RESET" ||
                                 error.code == "DOWNLOAD" || error.code == "DOWNLOAD_INCOMPLETE" ||
                                 error.code == "ZIP_HASH_MISMATCH" || error.code == "ZIP_NOT_ZIP" ||
                                 error.code == "ZIP_CORRUPT";
                bool has_next = index + 1 < candidates.size();
                RemoveFile(PartPath(target));
                if (retryable && has_next) {
                    LogFormat(LogLevel::Warning, L"通过 %ls 下载失败（%ls），改用备用下载路径…",
                              RouteLabelFor(url).c_str(), error.message.c_str());
                    if (status) status(L"当前下载线路不通，正在改用备用线路…");
                    continue;
                }
                if (retryable && attempt < attempts) {
                    double delay = std::min(8.0, std::pow(2.0, attempt - 1));
                    if (status)
                        status(L"下载失败，" + std::to_wstring((int)delay) + L" 秒后重试（第 " +
                               std::to_wstring(attempt) + L" 次重试）…");
                    LogFormat(LogLevel::Warning, L"下载失败（%ls），%.0f 秒后重试（第 %d 次重试）",
                              error.message.c_str(), delay, attempt);
                    std::this_thread::sleep_for(std::chrono::milliseconds((int)(delay * 1000)));
                    advanced = true;
                    break;
                }
                throw;
            }
        }
        if (advanced) continue;
        break;
    }
    throw last_error;
}

bool MirrorProvider::IsAvailable(std::wstring& message) {
    message = L"镜像下载源尚未启用（第一版只使用 GitHub 官方源）";
    return false;
}

DownloadResult MirrorProvider::Download(const Asset&, const std::wstring&, const DownloadProgress&,
                                        const StatusCallback&, const CancelCallback&) {
    throw MakeError(L"当前版本未启用镜像下载源。", "MIRROR_DISABLED",
                    L"程序默认使用 GitHub 官方源；如需镜像源请等待后续版本。");
}

static void ReplaceAll(std::wstring& text, const std::wstring& from, const std::wstring& to) {
    if (from.empty()) return;
    size_t position = 0;
    while ((position = text.find(from, position)) != std::wstring::npos) {
        text.replace(position, from.size(), to);
        position += to.size();
    }
}

static std::wstring UrlEncodeSegment(const std::wstring& value) {
    static const wchar_t* kHex = L"0123456789ABCDEF";
    std::string utf8 = WideToUtf8(value);
    std::wstring out;
    for (unsigned char ch : utf8) {
        if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
            ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            out.push_back((wchar_t)ch);
        } else {
            out.push_back(L'%');
            out.push_back(kHex[ch >> 4]);
            out.push_back(kHex[ch & 0x0F]);
        }
    }
    return out;
}

std::wstring ExpandDownloadTemplate(const Config& config, const Release& release, const Asset& asset,
                                    const DownloadSource& source) {
    const TranslationAuthor* author = config.ActiveAuthor();
    std::wstring owner = author ? author->repo_owner : config.repo_owner;
    std::wstring repo = author ? author->repo_name : config.repo_name;
    std::wstring result = Trim(source.url_template);
    ReplaceAll(result, L"{browser_url}", asset.download_url);
    ReplaceAll(result, L"{api_url}", asset.api_url);
    ReplaceAll(result, L"{owner}", owner);
    ReplaceAll(result, L"{repo}", repo);
    ReplaceAll(result, L"{tag}", UrlEncodeSegment(release.version_label()));
    ReplaceAll(result, L"{name}", UrlEncodeSegment(asset.name));
    return Trim(result);
}

std::pair<bool, std::wstring> TestDownloadSource(const Config& config, const DownloadSource* source) {
    ProxyMode mode = ParseProxyMode(config.proxy);
    if (source && (source->url_template.find(L"{browser_url}") != std::wstring::npos ||
                   source->url_template.find(L"{api_url}") != std::wstring::npos)) {
        return TestDownloadSource(config, nullptr);
    }
    if (!source) {
        const TranslationAuthor* author = config.ActiveAuthor();
        std::wstring owner = author ? author->repo_owner : config.repo_owner;
        std::wstring repo = author ? author->repo_name : config.repo_name;
        try {
            GitHubClient client(owner, repo, mode, config.proxy, std::min(15, config.request_timeout),
                                config.connect_timeout, 0, config.github_token);
            auto [ok, message] = client.Probe();
            return {ok, message};
        } catch (const Error& error) {
            return {false, error.message};
        }
    }

    std::wstring url = Trim(source->url_template);
    // 测试时把未知占位符替换为 x，避免直接解析带花括号的 URL
    std::wstring test_url;
    for (size_t i = 0; i < url.size(); ++i) {
        if (url[i] == L'{') {
            size_t end = url.find(L'}', i);
            if (end != std::wstring::npos) {
                test_url += L"x";
                i = end;
                continue;
            }
        }
        test_url.push_back(url[i]);
    }
    size_t scheme = test_url.find(L"://");
    if (scheme == std::wstring::npos) return {false, L"URL 格式不正确"};
    std::wstring rest = test_url.substr(scheme + 3);
    size_t host_end = rest.find_first_of(L"/?#");
    std::wstring origin = test_url.substr(0, scheme + 3) + rest.substr(0, host_end);
    if (origin.empty()) return {false, L"URL 缺少主机名"};

    try {
        HttpClient client(mode, config.proxy, 8, 5);
        std::vector<std::pair<std::wstring, std::wstring>> headers = {
            {L"User-Agent", L"WTCNUP/" + Utf8ToWide(kVersion)},
            {L"Accept", L"*/*"},
            {L"Accept-Encoding", L"identity"},
        };
        HttpResponse response =
            client.GetStream(origin, headers, 8, [](const uint8_t*, size_t) { return false; });
        if (response.status > 0) {
            return {true, L"连接正常（HTTP " + std::to_wstring(response.status) + L"）"};
        }
        return {false, L"没有收到 HTTP 响应"};
    } catch (const Error& error) {
        return {false, error.message};
    }
}

std::unique_ptr<DownloadProvider> CreateProvider(const Config& config, const Release& release, const Asset& asset) {
    std::wstring name = ToLower(Trim(config.download_provider));
    if (name == L"mirror") return std::make_unique<MirrorProvider>();
    std::wstring preferred;
    std::wstring label;
    if (const DownloadSource* source = config.ActiveDownloadSource()) {
        preferred = ExpandDownloadTemplate(config, release, asset, *source);
        label = source->name;
        if (preferred.empty()) {
            LogFormat(LogLevel::Warning, L"下载源「%ls」的 URL 模板为空，回退到 GitHub 官方源",
                      source->name.c_str());
        } else {
            LogFormat(LogLevel::Info, L"使用下载源「%ls」：%ls", source->name.c_str(), preferred.c_str());
        }
    }
    return std::make_unique<GitHubProvider>(ParseProxyMode(config.proxy), config.proxy, config.request_timeout,
                                            config.connect_timeout, config.download_timeout, config.retry_count,
                                            config.github_token, preferred, label);
}

DownloadResult DownloadReleaseAsset(const Workspace& workspace, const Release&, const Asset& asset,
                                    DownloadProvider& provider, const DownloadProgress& progress,
                                    const StatusCallback& status, const CancelCallback& cancelled) {
    uint64_t free = FreeSpace(workspace.root);
    const uint64_t headroom = 32ull * 1024 * 1024;
    if (asset.size > 0 && free && free < (uint64_t)asset.size + headroom) {
        throw MakeError(L"临时目录所在磁盘空间不足。", "NO_SPACE",
                        L"请至少留出 " + HumanSize((uint64_t)asset.size + headroom) + L" 可用空间。",
                        "free=" + std::to_string(free));
    }
    LogFormat(LogLevel::Info, L"开始下载：%ls（%ls）", asset.name.c_str(), HumanSize((uint64_t)asset.size).c_str());
    auto started = std::chrono::steady_clock::now();
    try {
        DownloadResult result = provider.Download(asset, workspace.zip_path, progress, status, cancelled);
        double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        LogFormat(LogLevel::Debug, L"下载编排完成：%ls，用时 %.1f 秒", HumanSize((uint64_t)result.size).c_str(),
                  elapsed);
        return result;
    } catch (const Error& error) {
        LogFormat(LogLevel::Error, L"下载失败：%ls", error.message.c_str());
        RemoveFile(workspace.zip_path);
        throw;
    }
}

std::pair<VerifyReport, ExtractReport> ExtractIntoWorkspace(const Workspace& workspace,
                                                            const std::wstring& release_tag,
                                                            const std::wstring& asset_name) {
    LogMessage(LogLevel::Info, L"正在校验安装包…");
    VerifyReport report = VerifyZip(workspace.zip_path, 0, "");
    LogMessage(LogLevel::Info, L"ZIP 校验成功");
    LogMessage(LogLevel::Info, L"开始解压…");
    Workspace copy = workspace;
    copy.ResetExtracted();
    ExtractReport extract = ExtractZip(workspace.zip_path, copy.extract_dir, release_tag, asset_name);
    LogFormat(LogLevel::Info, L"解压完成：%zu 个文件，约 %ls%ls", extract.file_count,
              HumanSize(extract.total_bytes).c_str(),
              extract.stripped_wrapper.empty() ? L"" : (L"（已忽略包装目录 " + extract.stripped_wrapper + L"）").c_str());
    return {report, extract};
}

// ===========================================================================
// 版本检查
// ===========================================================================
std::wstring CheckResult::local_display() const { return local_version.empty() ? L"未知" : local_version; }

std::wstring CheckResult::remote_display() const { return remote_version.empty() ? L"未知" : remote_version; }

std::wstring CheckResult::describe() const {
    if (needs_update) {
        if (local_version.empty()) return L"本地版本未知，将安装最新版本 " + remote_display();
        return L"发现新版本：" + local_display() + L" → " + remote_display();
    }
    return L"当前已是最新版本（" + remote_display() + L"）";
}

std::wstring ReadMarkerRelease(const std::wstring& game_path) {
    Json info;
    if (!ReadMarkerInfo(game_path, info)) return std::wstring();
    return Trim(info.at("release").as_wstring());
}

bool ReadMarkerInfo(const std::wstring& game_path, Json& out) {
    std::wstring marker = JoinPath(JoinPath(JoinPath(game_path, L"lang"), L"cnmod"), L".cnmod_installed.json");
    if (!IsFile(marker)) return false;
    std::string text;
    if (!ReadFileUtf8(marker, text)) return false;
    std::string error;
    Json value = Json::parse(text, &error);
    if (!error.empty() || !value.is_object()) return false;
    out = std::move(value);
    return true;
}

std::tuple<std::wstring, std::wstring, std::wstring> ResolveLocalVersion(const Config& config,
                                                                        const std::wstring& game_path) {
    const std::wstring author_id = config.ActiveAuthorId();
    std::wstring configured;
    std::wstring configured_time;
    auto installed = config.installed_versions.find(author_id);
    if (installed != config.installed_versions.end()) {
        configured = Trim(installed->second.release);
        configured_time = Trim(installed->second.installed_at);
    }
    if (configured.empty() && IEquals(author_id, L"official")) {
        configured = Trim(config.last_installed_release);
        configured_time = Trim(config.last_installed_time);
    }

    std::wstring marker_version;
    std::wstring marker_time;
    std::wstring marker_author;
    std::wstring candidate_game = game_path.empty() ? config.game_path : game_path;
    if (!candidate_game.empty()) {
        Json info;
        if (ReadMarkerInfo(candidate_game, info)) {
            marker_version = Trim(info.at("release").as_wstring());
            marker_time = Trim(info.at("installed_at").as_wstring());
            marker_author = Trim(info.at("author").as_wstring());
        }
        if (marker_version.empty()) marker_version = ReadMarkerRelease(candidate_game);
    }

    bool marker_belongs = !marker_version.empty() &&
                          (marker_author.empty() ? IEquals(author_id, L"official")
                                                 : IEquals(marker_author, author_id));
    if (!marker_version.empty() && !marker_belongs) {
        LogFormat(LogLevel::Debug, L"游戏目录安装标记属于作者「%ls」，与当前作者「%ls」不同，已忽略",
                  marker_author.empty() ? L"未记录" : marker_author.c_str(), author_id.c_str());
        marker_version.clear();
        marker_time.clear();
    }

    if (!configured.empty() && !marker_version.empty()) {
        if (NormalizeVersion(configured) == NormalizeVersion(marker_version)) {
            return {configured, L"配置记录与游戏目录标记一致",
                    configured_time.empty() ? marker_time : configured_time};
        }
        LogFormat(LogLevel::Warning, L"配置记录的版本（%ls）与游戏目录标记（%ls）不一致，以游戏目录标记为准",
                  configured.c_str(), marker_version.c_str());
        return {marker_version, L"游戏目录安装标记（与配置记录不一致，以标记为准）", marker_time};
    }
    if (!configured.empty()) return {configured, L"配置文件记录（作者：" + config.ActiveAuthorName() + L"）",
                                     configured_time};
    if (!marker_version.empty()) return {marker_version, L"游戏目录安装标记", marker_time};
    return {L"", L"未找到任何本地版本记录", L""};
}

CheckResult CheckForUpdate(const Config& config, const Release& release, const std::wstring& game_path,
                           bool force) {
    auto [local_version, source, installed_time] = ResolveLocalVersion(config, game_path);
    CheckResult result;
    result.local_version = local_version;
    result.remote_version = release.version_label();
    result.local_source = source;
    result.local_installed_time = installed_time;

    LogFormat(LogLevel::Info, L"当前本地版本：%ls（来源：%ls）", (local_version.empty() ? L"未知" : local_version.c_str()),
              source.c_str());
    LogFormat(LogLevel::Info, L"远端最新版本：%ls",
              (result.remote_version.empty() ? L"未知" : result.remote_version.c_str()));

    if (force) {
        result.needs_update = true;
        result.reason = L"用户选择了「立即更新」，将强制重新安装最新版本";
        LogMessage(LogLevel::Info, result.reason);
        return result;
    }
    if (result.remote_version.empty()) {
        throw MakeError(L"无法确定远端版本号。", "RELEASE_NO_TAG", L"请稍后重试；若持续出现请向 Mod 作者反馈。",
                        "release id=" + std::to_string(release.id));
    }
    if (local_version.empty()) {
        result.needs_update = true;
        result.reason = L"本地没有版本记录，将安装最新版本";
        LogMessage(LogLevel::Info, result.reason);
        return result;
    }
    if (IsSameVersion(local_version, result.remote_version)) {
        result.needs_update = false;
        result.reason = L"本地版本与最新版本一致（" + result.remote_version + L"）";
        LogMessage(LogLevel::Info, L"当前已经是最新版本");
        return result;
    }
    result.needs_update = true;
    result.reason = L"本地版本 " + local_version + L" 与最新版本 " + result.remote_version + L" 不同";
    LogFormat(LogLevel::Info, L"发现新版本：%ls -> %ls", local_version.c_str(), result.remote_version.c_str());
    return result;
}

void RecordInstalledVersion(Config& config, const std::wstring& release_tag, const std::wstring& author_id) {
    std::wstring id = author_id.empty() ? config.ActiveAuthorId() : author_id;
    InstalledVersionRecord record;
    record.release = Trim(release_tag);
    record.installed_at = Utf8ToWide(NowIsoLocal());
    config.installed_versions[id] = record;
    if (IEquals(id, L"official")) {
        config.last_installed_release = record.release;
        config.last_installed_time = record.installed_at;
    }
}

// ===========================================================================
// 安装
// ===========================================================================
static std::vector<std::wstring> SplitRelative(const std::wstring& relative) {
    std::wstring text = relative;
    std::replace(text.begin(), text.end(), L'/', L'\\');
    std::vector<std::wstring> parts;
    std::wstring current;
    for (wchar_t ch : text) {
        if (ch == L'\\') {
            if (!current.empty()) parts.push_back(current);
            current.clear();
        } else {
            current.push_back(ch);
        }
    }
    if (!current.empty()) parts.push_back(current);
    return parts;
}

ProtectedPathPolicy::ProtectedPathPolicy(const std::vector<std::wstring>& protected_paths) {
    for (const std::wstring& item : protected_paths) {
        std::wstring text = Trim(item);
        if (text.empty()) continue;
        std::vector<std::wstring> parts = SplitRelative(text);
        if (!parts.empty()) entries_.push_back(std::move(parts));
    }
}

bool ProtectedPathPolicy::IsProtected(const std::vector<std::wstring>& parts) const {
    if (parts.empty()) return false;
    std::vector<std::wstring> folded;
    for (const std::wstring& part : parts) folded.push_back(ToLower(part));
    for (const auto& entry : entries_) {
        std::vector<std::wstring> target;
        for (const std::wstring& part : entry) target.push_back(ToLower(part));
        if (folded.size() < target.size()) continue;
        bool match = true;
        for (size_t i = 0; i < target.size(); ++i) {
            if (folded[i] != target[i]) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

bool ProtectedPathPolicy::IsProtectedFile(const std::vector<std::wstring>& parts) const {
    if (parts.empty()) return false;
    std::vector<std::wstring> folded;
    for (const std::wstring& part : parts) folded.push_back(ToLower(part));
    for (const auto& entry : entries_) {
        if (entry.size() != folded.size()) continue;
        bool match = true;
        for (size_t i = 0; i < entry.size(); ++i) {
            if (ToLower(entry[i]) != folded[i]) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

bool ProtectedPathPolicy::IsInsideProtectedDir(const std::vector<std::wstring>& parts) const {
    if (parts.empty()) return false;
    std::vector<std::wstring> folded;
    for (const std::wstring& part : parts) folded.push_back(ToLower(part));
    for (const auto& entry : entries_) {
        if (entry.size() >= folded.size()) continue;
        bool match = true;
        for (size_t i = 0; i < entry.size(); ++i) {
            if (ToLower(entry[i]) != folded[i]) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

std::wstring ProtectedPathPolicy::describe() const {
    std::wstring text;
    for (const auto& entry : entries_) {
        if (!text.empty()) text += L"、";
        text += Join(entry, L"\\");
    }
    return text.empty() ? L"（无）" : text;
}

std::wstring InstallReport::summary() const {
    std::wstring text = L"新增 " + std::to_wstring(added) + L" 个文件，更新 " + std::to_wstring(updated) + L" 个文件";
    if (unchanged) text += L"，内容相同 " + std::to_wstring(unchanged) + L" 个";
    if (skipped_protected) text += L"，跳过受保护 " + std::to_wstring(skipped_protected) + L" 项";
    if (!failed.empty()) text += L"，失败 " + std::to_wstring(failed.size()) + L" 个";
    return text;
}

void PreflightCheck(const std::wstring& game_path, const std::wstring& source_root,
                    const ProtectedPathPolicy& policy, uint64_t required_bytes) {
    if (Trim(game_path).empty()) {
        throw MakeError(L"还没有设置 War Thunder 游戏目录。", "GAME_DIR_INVALID",
                        L"请先在界面中选择游戏根目录（包含 aces.exe 或 lang 文件夹的那个目录）。");
    }
    if (!PathExists(game_path)) {
        throw MakeError(L"设置的 War Thunder 游戏目录不存在。", "GAME_DIR_INVALID",
                        L"请重新选择游戏根目录：" + game_path, "not exists");
    }
    if (!IsDirectory(game_path)) {
        throw MakeError(L"设置的路径不是文件夹。", "GAME_DIR_INVALID",
                        L"请选择 War Thunder 的游戏根目录，而不是某个文件。");
    }
    if (!IsDirectory(source_root)) {
        throw MakeError(L"临时解压目录不存在，无法继续安装。", "INSTALL", L"请重新执行一次更新。",
                        "source not dir: " + WideToUtf8(source_root));
    }
    if (IsSubPath(source_root, game_path)) {
        throw MakeError(L"临时目录位于游戏目录内部，已中止安装以免出错。", "INSTALL", L"请重新执行一次更新。",
                        "source inside game");
    }

    std::wstring probe = JoinPath(game_path, L".wtu-write-test-" + std::to_wstring(GetCurrentProcessId()));
    HANDLE handle = CreateFileW(LongPath(probe).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        DWORD code = GetLastError();
        std::string mapping = (code == 5) ? "PERMISSION_DENIED" : "NOT_WRITABLE";
        std::wstring advice = (code == 5)
                                  ? L"可尝试以管理员身份运行本程序，或把游戏安装到有写入权限的目录。"
                                    L"如果本程序位于受限磁盘（例如某些工作区/虚拟盘），请先把 EXE 复制到 C: 或 D: 再运行。"
                                  : L"请检查目录权限后重试。";
        throw MakeError(L"没有权限写入 War Thunder 游戏目录。", mapping, advice,
                        "probe write failed: " + std::to_string(code));
    }
    DWORD written = 0;
    WriteFile(handle, "wtu", 3, &written, nullptr);
    CloseHandle(handle);
    RemoveFile(probe);

    if (required_bytes > 0) {
        uint64_t free = FreeSpace(game_path);
        uint64_t needed = required_bytes * 2 + 64ull * 1024 * 1024;
        if (free && free < needed) {
            throw MakeError(L"游戏所在磁盘空间不足，无法完成更新。", "NO_SPACE",
                            L"需要约 " + HumanSize(needed) + L"，当前可用 " + HumanSize(free) + L"。",
                            "free=" + std::to_string(free));
        }
    }
    LogFormat(LogLevel::Debug, L"安装前置检查通过：目标=%ls，受保护项=%zu（%ls）", game_path.c_str(), policy.count(),
              policy.describe().c_str());
}

static bool SameContent(const std::wstring& left, const std::wstring& right) {
    uint64_t left_size = FileSize(left);
    uint64_t right_size = FileSize(right);
    if (left_size != right_size) return false;
    HANDLE a = CreateFileW(LongPath(left).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (a == INVALID_HANDLE_VALUE) return false;
    HANDLE b = CreateFileW(LongPath(right).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (b == INVALID_HANDLE_VALUE) {
        CloseHandle(a);
        return false;
    }
    std::vector<uint8_t> buf_a(1 << 20);
    std::vector<uint8_t> buf_b(1 << 20);
    bool same = true;
    for (;;) {
        DWORD read_a = 0;
        DWORD read_b = 0;
        if (!ReadFile(a, buf_a.data(), (DWORD)buf_a.size(), &read_a, nullptr)) {
            same = false;
            break;
        }
        if (!ReadFile(b, buf_b.data(), (DWORD)buf_b.size(), &read_b, nullptr)) {
            same = false;
            break;
        }
        if (read_a != read_b) {
            same = false;
            break;
        }
        if (read_a == 0) break;
        if (memcmp(buf_a.data(), buf_b.data(), read_a) != 0) {
            same = false;
            break;
        }
    }
    CloseHandle(a);
    CloseHandle(b);
    return same;
}

static std::wstring JoinRelative(const std::vector<std::wstring>& parts, const std::wstring& sep = L"\\") {
    return Join(parts, sep);
}

static void WriteMarker(const std::wstring& game_path, const std::wstring& release_tag,
                        const std::wstring& author_id, const std::wstring& author_name,
                        const InstallReport& report) {
    std::wstring dir = JoinPath(JoinPath(game_path, L"lang"), L"cnmod");
    EnsureDir(dir);

    Json marker = Json::MakeObject();
    marker.set("release", Json(WideToUtf8(release_tag)));
    marker.set("author", Json(WideToUtf8(author_id)));
    marker.set("author_name", Json(WideToUtf8(author_name)));
    marker.set("installed_at", Json(NowIsoLocal()));
    marker.set("added", Json(report.added));
    marker.set("updated", Json(report.updated));
    marker.set("skipped_protected", Json(report.skipped_protected));
    Json files = Json::MakeArray();
    std::vector<std::wstring> sorted = report.installed_files;
    std::sort(sorted.begin(), sorted.end());
    for (const std::wstring& file : sorted) files.push(Json(WideToUtf8(file)));
    marker.set("files", std::move(files));
    WriteFileUtf8Atomic(JoinPath(dir, L".cnmod_installed.json"), marker.dump(true));

    Json manifest = Json::MakeObject();
    manifest.set("release", Json(WideToUtf8(release_tag)));
    manifest.set("author", Json(WideToUtf8(author_id)));
    Json manifest_files = Json::MakeArray();
    for (const std::wstring& file : sorted) manifest_files.push(Json(WideToUtf8(file)));
    manifest.set("files", std::move(manifest_files));
    WriteFileUtf8Atomic(JoinPath(dir, L".cnmod_manifest.json"), manifest.dump(true));
}

static int RemoveStale(const std::wstring& game_path, const std::vector<std::wstring>& installed,
                       const ProtectedPathPolicy& policy) {
    std::wstring manifest_path =
        JoinPath(JoinPath(JoinPath(game_path, L"lang"), L"cnmod"), L".cnmod_manifest.json");
    if (!IsFile(manifest_path)) return 0;
    std::string text;
    if (!ReadFileUtf8(manifest_path, text)) return 0;
    std::string error;
    Json manifest = Json::parse(text, &error);
    if (!error.empty() || !manifest.is_object()) return 0;
    const Json* previous = manifest.find("files");
    if (!previous || !previous->is_array()) return 0;

    std::set<std::wstring> current;
    for (const std::wstring& item : installed) current.insert(ToLower(item));
    int removed = 0;
    for (const Json& item : previous->items()) {
        if (!item.is_string()) continue;
        std::wstring relative = Utf8ToWide(item.as_string());
        if (current.count(ToLower(relative))) continue;
        std::vector<std::wstring> parts = SplitRelative(relative);
        if (policy.IsProtected(parts)) continue;
        std::wstring candidate = game_path;
        for (const std::wstring& part : parts) candidate = JoinPath(candidate, part);
        if (IsFile(candidate) && RemoveFile(candidate)) ++removed;
    }
    return removed;
}

InstallReport InstallFiles(const std::wstring& game_path, const std::wstring& source_root,
                           const std::wstring& release_tag, const std::wstring& author_id,
                           const std::wstring& author_name, const ProtectedPathPolicy& policy, bool remove_stale,
                           const std::function<void(size_t, size_t, const std::wstring&)>& progress) {
    InstallReport report;
    report.release_tag = release_tag;

    bool author_switched = false;
    {
        Json previous_marker;
        if (ReadMarkerInfo(game_path, previous_marker)) {
            std::wstring previous_author = Trim(previous_marker.at("author").as_wstring());
            if (!previous_author.empty() && !IEquals(previous_author, author_id)) {
                author_switched = true;
                LogFormat(LogLevel::Info, L"检测到汉化作者切换（%ls -> %ls），将清理旧作者遗留文件",
                          previous_author.c_str(), author_id.c_str());
            }
        }
    }

    std::vector<FileEntry> files = CollectFiles(source_root);
    size_t total = files.size();
    if (total == 0) {
        throw MakeError(L"临时目录中没有可安装的文件。", "INSTALL", L"请重新执行一次更新。", "source empty");
    }
    LogFormat(LogLevel::Info, L"开始安装：共 %zu 个文件 -> %ls（受保护路径 %zu 项：%ls）", total, game_path.c_str(),
              policy.count(), policy.describe().c_str());

    size_t processed = 0;
    for (const FileEntry& file : files) {
        ++processed;
        std::wstring relative_text = JoinRelative(file.parts);
        if (progress) progress(processed, total, relative_text);

        if (policy.IsProtected(file.parts)) {
            ++report.skipped_protected;
            if (report.protected_skipped_paths.size() < 50) report.protected_skipped_paths.push_back(relative_text);
            LogFormat(LogLevel::Debug, L"跳过受保护路径：%ls", relative_text.c_str());
            continue;
        }

        std::wstring target = game_path;
        for (const std::wstring& part : file.parts) target = JoinPath(target, part);
        try {
            bool existed = PathExists(target);
            if (existed && SameContent(file.full_path, target)) {
                ++report.unchanged;
                report.installed_files.push_back(relative_text);
                continue;
            }
            CopyFileAtomic(file.full_path, target);
            report.installed_files.push_back(relative_text);
            if (existed) ++report.updated;
            else ++report.added;
        } catch (const Error& error) {
            report.failed.push_back({relative_text, error.message});
            LogFormat(LogLevel::Warning, L"写入失败：%ls -> %ls", relative_text.c_str(), error.message.c_str());
        }
    }

    if (remove_stale || author_switched) {
        int removed = RemoveStale(game_path, report.installed_files, policy);
        if (removed) LogFormat(LogLevel::Info, L"已清理 %d 个本版本已不再提供的旧文件", removed);
    }

    try {
        WriteMarker(game_path, release_tag, author_id, author_name, report);
    } catch (const Error& error) {
        LogFormat(LogLevel::Warning, L"写入安装标记失败（不影响更新结果）：%ls", error.message.c_str());
    }

    LogFormat(LogLevel::Info, L"安装结果：%ls", report.summary().c_str());
    if (report.skipped_protected) {
        LogFormat(LogLevel::Info, L"受保护路径已跳过 %d 项（清单：%ls）", report.skipped_protected,
                  policy.describe().c_str());
    }

    if (!report.failed.empty()) {
        bool locked = false;
        for (const auto& [name, why] : report.failed) {
            if (why.find(L"占用") != std::wstring::npos) {
                locked = true;
                break;
            }
        }
        std::wstring message = L"有 " + std::to_wstring(report.failed.size()) + L" 个文件未能更新，本次更新未完成。";
        std::wstring advice = locked ? L"请关闭 War Thunder、杀毒软件或其它可能占用游戏文件的程序后重试。"
                                     : L"请稍后重试。";
        advice += L"程序未记录新版本号，下次启动会自动重试。";
        throw MakeError(message, locked ? "FILE_LOCKED" : "PARTIAL_INSTALL", advice,
                        "first=" + WideToUtf8(report.failed.front().first));
    }
    return report;
}

}  // namespace wtu
