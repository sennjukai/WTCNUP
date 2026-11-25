#include "community_index_service.h"

#include "common.h"

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <filesystem>
#include <thread>

namespace wtu {
namespace {

constexpr size_t kMaxIndexFileBytes = 8u * 1024u * 1024u;

std::wstring Lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t ch) { return (wchar_t)std::towlower(ch); });
    return value;
}

bool SafeSegment(const std::wstring& value) {
    if (value.empty() || value.size() > 64) return false;
    for (wchar_t ch : value) {
        if (!((ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9') || ch == L'-')) return false;
    }
    return value.front() != L'-' && value.back() != L'-';
}

std::string BodyText(const HttpResponse& response) {
    return std::string(response.body.begin(), response.body.end());
}

Json ParseObject(const HttpResponse& response, const wchar_t* label) {
    const std::string text = BodyText(response);
    std::string error;
    Json value = Json::parse(text, &error);
    if (!error.empty() || !value.is_object()) {
        throw MakeError(std::wstring(L"Community 索引 ") + label + L" 不是合法 JSON 对象。",
                        "COMMUNITY_INDEX_JSON");
    }
    return value;
}

void Require(bool ok, const wchar_t* message, const char* code = "COMMUNITY_INDEX") {
    if (!ok) throw MakeError(message, code);
}

}  // namespace

CommunityIndexService::CommunityIndexService(std::wstring base_url, std::wstring cache_root,
                                             std::vector<std::wstring> allowed_hosts,
                                             CommunityIndexFetch fetch, int cache_ttl_seconds,
                                             int max_attempts, std::string public_key_hex)
    : base_url_(std::move(base_url)),
      cache_root_(std::move(cache_root)),
      allowed_hosts_(std::move(allowed_hosts)),
      fetch_(std::move(fetch)),
      cache_ttl_seconds_(cache_ttl_seconds),
      max_attempts_(std::max(1, max_attempts)),
      public_key_hex_(std::move(public_key_hex)) {
    if (!base_url_.empty() && base_url_.back() != L'/') base_url_.push_back(L'/');
    for (std::wstring& host : allowed_hosts_) host = Lower(std::move(host));
}

bool CommunityIndexService::IsTrustedUrl(const std::wstring& url,
                                         const std::vector<std::wstring>& allowed_hosts) {
    const std::wstring lower = Lower(url);
    if (lower.rfind(L"https://", 0) != 0) return false;
    if (lower.find(L'@') != std::wstring::npos) return false;
    if (lower.find(L'?') != std::wstring::npos || lower.find(L'#') != std::wstring::npos) return false;

    const std::wstring rest = lower.substr(8);
    const size_t host_end = rest.find_first_of(L"/:");
    const std::wstring host = rest.substr(0, host_end);
    if (host.empty()) return false;
    if (host_end != std::wstring::npos && rest[host_end] == L':') {
        const size_t port_end = rest.find(L'/', host_end + 1);
        const std::wstring port = rest.substr(host_end + 1, port_end == std::wstring::npos
                                                             ? std::wstring::npos
                                                             : port_end - host_end - 1);
        if (!port.empty() && port != L"443") return false;
    }
    for (const std::wstring& allowed : allowed_hosts) {
        if (Lower(allowed) == host) return true;
    }
    return false;
}

std::wstring CommunityIndexService::UrlFor(const std::wstring& relative_path) const {
    if (relative_path.empty() || relative_path.front() == L'/' ||
        relative_path.find(L"..") != std::wstring::npos) {
        return std::wstring();
    }
    return base_url_ + relative_path;
}

HttpResponse CommunityIndexService::Fetch(const std::wstring& relative_path, std::wstring* error) {
    const std::wstring url = UrlFor(relative_path);
    if (!IsTrustedUrl(url, allowed_hosts_)) {
        if (error) *error = L"Community 索引 URL 不是受信任的 HTTPS 地址。";
        throw MakeError(L"Community 索引 URL 不受信任。", "COMMUNITY_INDEX_URL");
    }

    std::wstring last_error;
    for (int attempt = 1; attempt <= max_attempts_; ++attempt) {
        HttpResponse response;
        try {
            if (fetch_) {
                response = fetch_(url);
            } else {
                HttpClient client(ProxyMode::System, L"", 30, 10, false);
                response = client.Get(url, {}, 30);
            }
        } catch (const Error& error_value) {
            last_error = error_value.full_text();
        } catch (const std::exception& error_value) {
            last_error = Utf8ToWide(error_value.what());
        }

        const bool retryable = response.status == 0 || (response.status >= 500 && response.status <= 599);
        if (response.status == 200) {
            if (response.body.size() > kMaxIndexFileBytes) {
                throw MakeError(L"Community 索引文件超过大小限制。", "COMMUNITY_INDEX_SIZE");
            }
            return response;
        }
        if (!last_error.empty()) {
            // Keep the transport message for the final error.
        } else {
            last_error = L"HTTP " + std::to_wstring(response.status);
        }
        if (!retryable || attempt == max_attempts_) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (error) *error = last_error.empty() ? L"Community 索引网络请求失败。" : last_error;
    throw MakeError(L"Community 索引网络请求失败。", "COMMUNITY_INDEX_HTTP");
}

bool CommunityIndexService::LoadCache(CommunityIndexSnapshot& out, bool require_fresh,
                                      std::wstring* error) {
    if (!IsDirectory(cache_root_)) return false;
    std::string meta_text;
    if (!ReadFileUtf8(JoinPath(cache_root_, L".index-meta.json"), meta_text)) return false;
    std::string parse_error;
    Json meta = Json::parse(meta_text, &parse_error);
    if (!parse_error.empty() || !meta.is_object()) return false;
    const Json* base = meta.find("source_base");
    const Json* fetched = meta.find("fetched_at_epoch");
    if (!base || !base->is_string() || !fetched || !fetched->is_number()) return false;
    if (base->as_wstring() != base_url_) return false;
    const Json* stored_sha = meta.find("index_sha256");
    const std::string expected_sha = stored_sha && stored_sha->is_string()
                                         ? stored_sha->as_string()
                                         : std::string();

    CommunityIndex index;
    try {
        if (public_key_hex_.empty()) {
            index = CommunityIndex::Load(cache_root_);
        } else {
            index = CommunityIndex::LoadSigned(JoinPath(cache_root_, L"CommunityIndex.json"),
                                               JoinPath(cache_root_, L"CommunityIndex.sig"),
                                               public_key_hex_);
        }
    } catch (const Error& error_value) {
        if (error) *error = error_value.full_text();
        return false;
    }

    if (!public_key_hex_.empty() && !expected_sha.empty()) {
        std::vector<uint8_t> bytes;
        if (!ReadFileBytes(JoinPath(cache_root_, L"CommunityIndex.json"), bytes) ||
            Sha256Hex(bytes.data(), bytes.size()) != expected_sha) {
            if (error) *error = L"Community 索引缓存完整性校验失败。";
            return false;
        }
    }

    const int64_t now = (int64_t)std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    const int64_t fetched_epoch = fetched->as_int();
    const bool fresh = cache_ttl_seconds_ >= 0 && now - fetched_epoch <= cache_ttl_seconds_;
    if (require_fresh && !fresh) return false;
    out.index = std::move(index);
    out.from_cache = true;
    out.cache_stale = !fresh;
    out.source_base = base_url_;
    out.fetched_at = std::to_wstring(fetched_epoch);
    out.index_sha256 = expected_sha;
    return true;
}

bool CommunityIndexService::FetchInto(CommunityIndexSnapshot& out, std::wstring* error) {
    const std::wstring temp_root = cache_root_ + L".tmp";
    std::error_code ec;
    std::filesystem::remove_all(std::filesystem::path(temp_root), ec);
    EnsureDir(temp_root);
    try {
        if (!public_key_hex_.empty()) {
            HttpResponse index_response = Fetch(L"CommunityIndex.json", error);
            HttpResponse signature_response = Fetch(L"CommunityIndex.sig", error);
            const std::wstring index_path = JoinPath(temp_root, L"CommunityIndex.json");
            const std::wstring signature_path = JoinPath(temp_root, L"CommunityIndex.sig");
            WriteFileUtf8Atomic(index_path, BodyText(index_response));
            WriteFileUtf8Atomic(signature_path, BodyText(signature_response));
            CommunityIndex parsed = CommunityIndex::LoadSigned(index_path, signature_path, public_key_hex_);
            const std::string new_sha = Sha256Hex(index_response.body.data(), index_response.body.size());
            CommunityIndexSnapshot cached;
            if (LoadCache(cached, false, nullptr)) {
                if (parsed.index_version() < cached.index.index_version()) {
                    throw MakeError(L"检测到 Community 索引回滚，已拒绝旧索引。",
                                    "COMMUNITY_INDEX_ROLLBACK");
                }
                if (parsed.index_version() == cached.index.index_version() &&
                    !cached.index_sha256.empty() && cached.index_sha256 != new_sha) {
                    throw MakeError(L"相同索引版本出现不同内容，已拒绝。",
                                    "COMMUNITY_INDEX_EQUIVOCATION");
                }
            }
            const int64_t now = (int64_t)std::chrono::duration_cast<std::chrono::seconds>(
                                    std::chrono::system_clock::now().time_since_epoch())
                                    .count();
            Json meta = Json::MakeObject();
            meta.set("source_base", Json(WideToUtf8(base_url_)));
            meta.set("fetched_at_epoch", Json(now));
            meta.set("index_sha256", Json(new_sha));
            WriteFileUtf8Atomic(JoinPath(temp_root, L".index-meta.json"), meta.dump(true));
            std::filesystem::remove_all(std::filesystem::path(cache_root_), ec);
            std::filesystem::rename(std::filesystem::path(temp_root), std::filesystem::path(cache_root_), ec);
            if (ec) {
                std::filesystem::remove_all(std::filesystem::path(temp_root), ec);
                if (error) *error = L"无法写入 Community 索引缓存。";
                throw MakeError(L"无法写入 Community 索引缓存。", "COMMUNITY_INDEX_CACHE");
            }
            out.index = std::move(parsed);
            out.from_cache = false;
            out.cache_stale = false;
            out.source_base = base_url_;
            out.fetched_at = std::to_wstring(now);
            out.index_sha256 = new_sha;
            return true;
        }
        HttpResponse root_response = Fetch(L"authors.json", error);
        Json root = ParseObject(root_response, L"authors.json");
        Require(root.find("schema_version") && root.find("schema_version")->as_int() == 1,
                L"不支持的 Community authors schema_version。");
        const Json* author_list = root.find("authors");
        Require(author_list && author_list->is_array(), L"Community authors 必须是数组。");
        WriteFileUtf8Atomic(JoinPath(temp_root, L"authors.json"), BodyText(root_response));

        for (const Json& author_json : author_list->items()) {
            const Json* author_id_value = author_json.find("author_id");
            Require(author_id_value && author_id_value->is_string(), L"Community 作者缺少 author_id。");
            const std::wstring author_id = author_id_value->as_wstring();
            Require(SafeSegment(author_id), L"Community author_id 非法。");

            const std::wstring projects_path = L"authors/" + author_id + L"/projects.json";
            HttpResponse projects_response = Fetch(projects_path, error);
            Json projects = ParseObject(projects_response, L"projects.json");
            const Json* project_list = projects.find("projects");
            Require(project_list && project_list->is_array(), L"Community projects 必须是数组。");
            EnsureDir(JoinPath(JoinPath(temp_root, L"authors"), author_id));
            WriteFileUtf8Atomic(JoinPath(JoinPath(temp_root, L"authors"), author_id) + L"\\projects.json",
                                BodyText(projects_response));

            for (const Json& project_json : project_list->items()) {
                const Json* project_id_value = project_json.find("project_id");
                Require(project_id_value && project_id_value->is_string(),
                        L"Community 项目缺少 project_id。");
                const std::wstring project_id = project_id_value->as_wstring();
                Require(SafeSegment(project_id), L"Community project_id 非法。");
                const std::wstring versions_path =
                    L"authors/" + author_id + L"/" + project_id + L"/versions.json";
                HttpResponse versions_response = Fetch(versions_path, error);
                (void)ParseObject(versions_response, L"versions.json");
                const std::wstring project_dir = JoinPath(
                    JoinPath(JoinPath(temp_root, L"authors"), author_id), project_id);
                EnsureDir(project_dir);
                WriteFileUtf8Atomic(JoinPath(project_dir, L"versions.json"), BodyText(versions_response));
            }
        }

        CommunityIndex parsed = CommunityIndex::Load(temp_root);
        const int64_t now = (int64_t)std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::system_clock::now().time_since_epoch())
                                .count();
        Json meta = Json::MakeObject();
        meta.set("source_base", Json(WideToUtf8(base_url_)));
        meta.set("fetched_at_epoch", Json(now));
        WriteFileUtf8Atomic(JoinPath(temp_root, L".index-meta.json"), meta.dump(true));

        std::filesystem::remove_all(std::filesystem::path(cache_root_), ec);
        std::filesystem::rename(std::filesystem::path(temp_root), std::filesystem::path(cache_root_), ec);
        if (ec) {
            std::filesystem::remove_all(std::filesystem::path(temp_root), ec);
            if (error) *error = L"无法写入 Community 索引缓存。";
            throw MakeError(L"无法写入 Community 索引缓存。", "COMMUNITY_INDEX_CACHE");
        }

        out.index = std::move(parsed);
        out.from_cache = false;
        out.cache_stale = false;
        out.source_base = base_url_;
        out.fetched_at = std::to_wstring(now);
        return true;
    } catch (const Error& error_value) {
        std::filesystem::remove_all(std::filesystem::path(temp_root), ec);
        if (error) *error = error_value.full_text();
        return false;
    } catch (const std::exception& error_value) {
        std::filesystem::remove_all(std::filesystem::path(temp_root), ec);
        if (error) *error = Utf8ToWide(error_value.what());
        return false;
    }
}

bool CommunityIndexService::Load(CommunityIndexSnapshot& out, std::wstring* error) {
    CommunityIndexSnapshot cached;
    const bool cache_ok = LoadCache(cached, false, nullptr);
    if (cache_ok && !cached.cache_stale) {
        out = std::move(cached);
        return true;
    }
    if (FetchInto(out, error)) return true;
    if (cache_ok) {
        out = std::move(cached);
        out.cache_stale = true;
        if (error) *error = L"在线索引获取失败，已使用本地缓存。";
        return true;
    }
    if (error && error->empty()) *error = L"Community 索引获取失败，且没有可用缓存。";
    return false;
}

bool CommunityIndexService::Refresh(CommunityIndexSnapshot& out, std::wstring* error) {
    if (FetchInto(out, error)) return true;
    CommunityIndexSnapshot cached;
    if (LoadCache(cached, false, nullptr)) {
        out = std::move(cached);
        out.cache_stale = true;
        if (error) *error = L"在线索引获取失败，已使用本地缓存。";
        return true;
    }
    if (error && error->empty()) *error = L"Community 索引获取失败，且没有可用缓存。";
    return false;
}

}  // namespace wtu
