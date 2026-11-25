#include "community_release_resolver.h"

#include <vector>

namespace wtu {
namespace {
bool Fail(std::wstring* error, const std::wstring& message) {
    if (error) *error = message;
    return false;
}

std::wstring EncodeDownloadSegment(const std::wstring& value) {
    static const wchar_t* hex = L"0123456789ABCDEF";
    std::wstring out;
    for (unsigned char ch : WideToUtf8(value)) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            out.push_back((wchar_t)ch);
        } else {
            out.push_back(L'%');
            out.push_back(hex[ch >> 4]);
            out.push_back(hex[ch & 15]);
        }
    }
    return out;
}
}

CommunityReleaseResolver::CommunityReleaseResolver(CommunityReleaseResolverConfig config)
    : config_(std::move(config)) {}

bool CommunityReleaseResolver::MatchAsset(const Release& release,
                                          const CommunityIndexVersion& version,
                                          Asset* asset,
                                          std::wstring* error) {
    if (release.tag_name != version.release_tag) {
        return Fail(error, L"Release Tag 与索引记录不一致。");
    }
    if (version.asset_name.empty()) return Fail(error, L"索引缺少 asset_name。");
    std::vector<const Asset*> matches;
    for (const Asset& candidate : release.assets) {
        if (candidate.name == version.asset_name) matches.push_back(&candidate);
    }
    if (matches.empty()) return Fail(error, L"Release 中找不到指定 Asset。");
    if (matches.size() != 1) return Fail(error, L"Release 中存在多个同名 Asset。");
    const Asset& found = *matches.front();
    if (!found.state.empty() && found.state != L"uploaded") {
        return Fail(error, L"指定的 Release Asset 尚未上传完成。");
    }
    if (found.size <= 0 || (uint64_t)found.size != version.asset_size) {
        return Fail(error, L"Asset 大小与索引记录不一致。");
    }
    const std::string digest = found.sha256();
    if (!digest.empty() && digest != version.asset_sha256) {
        return Fail(error, L"Asset digest 与索引 SHA256 不一致。");
    }
    if (asset) *asset = found;
    return true;
}

bool CommunityReleaseResolver::Resolve(const CommunityIndexVersion& version,
                                       CommunityResolvedAsset& out,
                                       std::wstring* error) {
    if (error) error->clear();
    if (version.status != L"published") return Fail(error, L"索引版本不是 published。");
    if (version.release_tag.empty() || version.asset_name.empty() ||
        version.asset_sha256.size() != 64 || version.asset_size == 0) {
        return Fail(error, L"索引版本缺少完整 Release/Asset 信息。");
    }
    try {
        GitHubClient client(config_.owner, config_.repo, config_.proxy_mode, config_.proxy,
                            config_.timeout_seconds, config_.connect_timeout_seconds,
                            config_.retry_count, config_.token);
        Release release = client.GetReleaseByTag(version.release_tag);
        Asset asset;
        if (!MatchAsset(release, version, &asset, error)) return false;
        out.release = std::move(release);
        out.asset = std::move(asset);
        out.expected = version;
        return true;
    } catch (const Error& error_value) {
        // Public GitHub API is rate-limited (60/hour without a token). The
        // signed index already supplies the exact tag, asset, size and digest,
        // so fall back to the immutable release download URL and still verify
        // the bytes locally. Never use latest/other assets.
        if (error_value.code == "API_RATE_LIMIT") {
            Release release;
            release.tag_name = version.release_tag;
            Asset asset;
            asset.name = version.asset_name;
            asset.size = (int64_t)version.asset_size;
            asset.digest = L"sha256:" + Utf8ToWide(version.asset_sha256);
            asset.state = L"uploaded";
            asset.download_url = L"https://github.com/" + config_.owner + L"/" +
                                 config_.repo + L"/releases/download/" +
                                 EncodeDownloadSegment(version.release_tag) + L"/" +
                                 EncodeDownloadSegment(version.asset_name);
            out.release = std::move(release);
            out.asset = std::move(asset);
            out.expected = version;
            return true;
        }
        if (error) *error = error_value.full_text();
        return false;
    } catch (const std::exception& error_value) {
        if (error) *error = Utf8ToWide(error_value.what());
        return false;
    }
}

}  // namespace wtu
