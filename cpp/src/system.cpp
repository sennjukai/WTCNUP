#include "system.h"

#include <tlhelp32.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <regex>
#include <set>
#include <thread>

namespace wtu {

// ===========================================================================
// 配置
// ===========================================================================
static std::wstring JsonWString(const Json& value, const char* key, const std::wstring& def = L"") {
    const Json* item = value.find(key);
    if (!item) return def;
    if (item->is_string()) return item->as_wstring(def);
    if (item->is_number()) return std::to_wstring(item->as_int());
    if (item->is_bool()) return item->as_bool() ? L"true" : L"false";
    return def;
}

static bool JsonBoolFlexible(const Json& value, const char* key, bool def) {
    const Json* item = value.find(key);
    if (!item) return def;
    if (item->is_bool()) return item->as_bool();
    if (item->is_number()) return item->as_int() != 0;
    if (item->is_string()) {
        std::wstring text = ToLower(Trim(item->as_wstring()));
        if (text == L"true" || text == L"1" || text == L"yes") return true;
        if (text == L"false" || text == L"0" || text == L"no") return false;
    }
    return def;
}

static int JsonIntFlexible(const Json& value, const char* key, int def, int low, int high) {
    const Json* item = value.find(key);
    if (!item) return def;
    int parsed = def;
    if (item->is_number()) {
        parsed = (int)item->as_int(def);
    } else if (item->is_string()) {
        std::wstring text = Trim(item->as_wstring());
        try {
            parsed = std::stoi(text);
        } catch (...) {
            return def;
        }
    } else {
        return def;
    }
    if (parsed < low || parsed > high) return def;
    return parsed;
}

const DownloadSource* Config::FindDownloadSource(const std::wstring& id) const {
    for (const DownloadSource& source : download_sources) {
        if (IEquals(source.id, id)) return &source;
    }
    return nullptr;
}

const DownloadSource* Config::ActiveDownloadSource() const {
    if (selected_source.empty()) return nullptr;
    return FindDownloadSource(selected_source);
}

const TranslationAuthor* Config::FindAuthor(const std::wstring& id) const {
    for (const TranslationAuthor& author : translation_authors) {
        if (IEquals(author.id, id)) return &author;
    }
    return nullptr;
}

const TranslationAuthor* Config::ActiveAuthor() const {
    if (!selected_author.empty()) {
        if (const TranslationAuthor* author = FindAuthor(selected_author)) return author;
    }
    return translation_authors.empty() ? nullptr : &translation_authors.front();
}

std::wstring Config::ActiveAuthorId() const {
    const TranslationAuthor* author = ActiveAuthor();
    return author ? author->id : L"official";
}

std::wstring Config::ActiveAuthorName() const {
    const TranslationAuthor* author = ActiveAuthor();
    return author ? author->name : L"默认汉化作者";
}

std::wstring Config::ActiveSourceName() const {
    const DownloadSource* source = ActiveDownloadSource();
    return source ? source->name : L"软件官方汉化仓库";
}

void Config::EnsureDefaults() {
    if (translation_authors.empty()) {
        TranslationAuthor author;
        author.id = L"official";
        author.name = L"官方汉化作者";
        author.description = L"War Thunder Improved Chinese Localisation（默认仓库）";
        author.repo_owner = repo_owner.empty() ? kRepoOwner : repo_owner;
        author.repo_name = repo_name.empty() ? kRepoName : repo_name;
        translation_authors.push_back(std::move(author));
    }
    // Settings no longer exposes source/author selection. Keep the update
    // path on the built-in official author/source; community updates use the
    // persisted CommunityCurrentState instead.
    if (const TranslationAuthor* official = FindAuthor(L"official")) {
        selected_author = official->id;
    } else if (selected_author.empty() || !FindAuthor(selected_author)) {
        selected_author = translation_authors.front().id;
    }
    selected_source.clear();
    if (installed_versions.empty() && !last_installed_release.empty()) {
        installed_versions[L"official"] = {last_installed_release, last_installed_time};
    }
}

Json Config::ToJson() const {
    Json value = Json::MakeObject();
    value.set("config_version", Json(config_version));
    value.set("game_path", Json(WideToUtf8(game_path)));
    value.set("last_installed_release", Json(WideToUtf8(last_installed_release)));
    value.set("last_installed_time", Json(WideToUtf8(last_installed_time)));
    value.set("autostart_enabled", Json(autostart_enabled));
    value.set("first_run_done", Json(first_run_done));
    Json protected_json = Json::MakeArray();
    for (const std::wstring& item : protected_paths) protected_json.push(Json(WideToUtf8(item)));
    value.set("protected_paths", std::move(protected_json));
    value.set("remove_stale_mod_files", Json(remove_stale_mod_files));
    value.set("auto_enable_test_localization", Json(auto_enable_test_localization));
    value.set("warn_missing_test_localization", Json(warn_missing_test_localization));
    value.set("repo_owner", Json(WideToUtf8(repo_owner)));
    value.set("repo_name", Json(WideToUtf8(repo_name)));
    value.set("download_provider", Json(WideToUtf8(download_provider)));
    value.set("github_token", Json(WideToUtf8(github_token)));
    value.set("proxy", Json(WideToUtf8(proxy)));
    value.set("request_timeout", Json(request_timeout));
    value.set("connect_timeout", Json(connect_timeout));
    value.set("download_timeout", Json(download_timeout));
    value.set("retry_count", Json(retry_count));
    value.set("use_cached_release_fallback", Json(use_cached_release_fallback));
    value.set("game_close_timeout", Json(game_close_timeout));
    value.set("auto_close_game_before_update", Json(auto_close_game_before_update));
    value.set("allow_prerelease", Json(allow_prerelease));
    value.set("log_level", Json(WideToUtf8(log_level)));
    value.set("log_keep_days", Json(log_keep_days));
    value.set("auto_exit_delay_seconds", Json(auto_exit_delay_seconds));

    Json sources = Json::MakeArray();
    for (const DownloadSource& source : download_sources) {
        Json item = Json::MakeObject();
        item.set("id", Json(WideToUtf8(source.id)));
        item.set("name", Json(WideToUtf8(source.name)));
        item.set("url_template", Json(WideToUtf8(source.url_template)));
        sources.push(std::move(item));
    }
    value.set("download_sources", std::move(sources));
    value.set("selected_source", Json(WideToUtf8(selected_source)));

    Json authors = Json::MakeArray();
    for (const TranslationAuthor& author : translation_authors) {
        Json item = Json::MakeObject();
        item.set("id", Json(WideToUtf8(author.id)));
        item.set("name", Json(WideToUtf8(author.name)));
        item.set("description", Json(WideToUtf8(author.description)));
        item.set("repo_owner", Json(WideToUtf8(author.repo_owner)));
        item.set("repo_name", Json(WideToUtf8(author.repo_name)));
        authors.push(std::move(item));
    }
    value.set("translation_authors", std::move(authors));
    value.set("selected_author", Json(WideToUtf8(selected_author)));

    Json versions = Json::MakeObject();
    for (const auto& [id, record] : installed_versions) {
        Json item = Json::MakeObject();
        item.set("release", Json(WideToUtf8(record.release)));
        item.set("installed_at", Json(WideToUtf8(record.installed_at)));
        versions.set(WideToUtf8(id), std::move(item));
    }
    value.set("installed_versions", std::move(versions));
    return value;
}

Config Config::FromJson(const Json& value) {
    Config config;
    if (!value.is_object()) return config;

    config.game_path = JsonWString(value, "game_path");
    config.last_installed_release = JsonWString(value, "last_installed_release");
    config.last_installed_time = JsonWString(value, "last_installed_time");
    config.autostart_enabled = JsonBoolFlexible(value, "autostart_enabled", config.autostart_enabled);
    config.first_run_done = JsonBoolFlexible(value, "first_run_done", config.first_run_done);
    config.remove_stale_mod_files = JsonBoolFlexible(value, "remove_stale_mod_files", false);
    config.auto_enable_test_localization = JsonBoolFlexible(value, "auto_enable_test_localization", false);
    config.warn_missing_test_localization = JsonBoolFlexible(value, "warn_missing_test_localization", true);

    const Json* protected_items = value.find("protected_paths");
    if (protected_items && protected_items->is_array()) {
        std::vector<std::wstring> items;
        for (const Json& item : protected_items->items()) {
            if (item.is_string() && !Trim(item.as_wstring()).empty()) items.push_back(Trim(item.as_wstring()));
        }
        config.protected_paths = items;
    }

    config.repo_owner = JsonWString(value, "repo_owner", kRepoOwner);
    config.repo_name = JsonWString(value, "repo_name", kRepoName);
    config.download_provider = JsonWString(value, "download_provider", L"github");
    config.github_token = JsonWString(value, "github_token");
    config.proxy = JsonWString(value, "proxy");
    config.request_timeout = JsonIntFlexible(value, "request_timeout", 30, 5, 600);
    config.connect_timeout = JsonIntFlexible(value, "connect_timeout", 10, 3, 300);
    config.download_timeout = JsonIntFlexible(value, "download_timeout", 20, 5, 600);
    config.retry_count = JsonIntFlexible(value, "retry_count", 3, 0, 10);
    config.use_cached_release_fallback = JsonBoolFlexible(value, "use_cached_release_fallback", true);
    config.game_close_timeout = JsonIntFlexible(value, "game_close_timeout", 60, 5, 600);
    config.auto_close_game_before_update = JsonBoolFlexible(value, "auto_close_game_before_update", false);
    config.allow_prerelease = JsonBoolFlexible(value, "allow_prerelease", false);
    config.log_level = JsonWString(value, "log_level", L"INFO");
    config.log_keep_days = JsonIntFlexible(value, "log_keep_days", 30, 1, 3650);
    config.auto_exit_delay_seconds = JsonIntFlexible(value, "auto_exit_delay_seconds", 3, 0, 60);

    const Json* sources = value.find("download_sources");
    if (sources && sources->is_array()) {
        for (const Json& item : sources->items()) {
            if (!item.is_object()) continue;
            DownloadSource source;
            source.id = Trim(JsonWString(item, "id"));
            source.name = Trim(JsonWString(item, "name"));
            source.url_template = Trim(JsonWString(item, "url_template"));
            if (!source.id.empty() && !source.name.empty() && !source.url_template.empty()) {
                config.download_sources.push_back(std::move(source));
            }
        }
    }
    config.selected_source = Trim(JsonWString(value, "selected_source"));

    const Json* authors = value.find("translation_authors");
    if (authors && authors->is_array()) {
        for (const Json& item : authors->items()) {
            if (!item.is_object()) continue;
            TranslationAuthor author;
            author.id = Trim(JsonWString(item, "id"));
            author.name = Trim(JsonWString(item, "name"));
            author.description = Trim(JsonWString(item, "description"));
            author.repo_owner = Trim(JsonWString(item, "repo_owner"));
            author.repo_name = Trim(JsonWString(item, "repo_name"));
            if (!author.id.empty() && !author.name.empty() && !author.repo_owner.empty() &&
                !author.repo_name.empty()) {
                config.translation_authors.push_back(std::move(author));
            }
        }
    }
    config.selected_author = Trim(JsonWString(value, "selected_author"));

    const Json* versions = value.find("installed_versions");
    if (versions && versions->is_object()) {
        for (const auto& [id, item] : versions->fields()) {
            if (!item.is_object()) continue;
            InstalledVersionRecord record;
            record.release = Trim(JsonWString(item, "release"));
            record.installed_at = Trim(JsonWString(item, "installed_at"));
            if (!record.release.empty()) config.installed_versions[Utf8ToWide(id)] = std::move(record);
        }
    }

    config.EnsureDefaults();
    return config;
}

std::vector<std::wstring> Config::Validate() {
    std::vector<std::wstring> notes;
    auto fix = [&](const std::wstring& name, const std::wstring& reason) {
        notes.push_back(name + L": " + reason);
    };

    if (repo_owner.empty() || repo_owner.find(L'/') != std::wstring::npos) {
        repo_owner = kRepoOwner;
        fix(L"repo_owner", L"仓库所有者名不合法 -> 已重置");
    }
    if (repo_name.empty() || repo_name.find(L'/') != std::wstring::npos) {
        repo_name = kRepoName;
        fix(L"repo_name", L"仓库名不合法 -> 已重置");
    }

    download_provider = ToLower(Trim(download_provider));
    if (download_provider != L"github") {
        download_provider = L"github";
        fix(L"download_provider", L"未知的下载源 -> 已重置为 github");
    }

    proxy = Trim(proxy);
    if (proxy.empty()) {
        proxy.clear();
    } else if (IEquals(proxy, L"none") || IEquals(proxy, L"direct")) {
        proxy = L"none";
    } else if (proxy.find(L"://") == std::wstring::npos) {
        proxy.clear();
        fix(L"proxy", L"代理地址需要包含协议（如 http://127.0.0.1:7890） -> 已清空");
    }

    {
        std::wstring lowered = ToLower(Trim(log_level));
        if (lowered != L"debug" && lowered != L"info" && lowered != L"warning" && lowered != L"error") {
            log_level = L"INFO";
            fix(L"log_level", L"非法日志级别 -> 已重置为 INFO");
        } else {
            log_level = ToLower(lowered) == L"debug"   ? L"DEBUG"
                        : ToLower(lowered) == L"warning" ? L"WARNING"
                        : ToLower(lowered) == L"error"   ? L"ERROR"
                                                         : L"INFO";
        }
    }

    std::vector<std::wstring> cleaned;
    for (const std::wstring& item : protected_paths) {
        std::wstring text = Trim(item);
        if (!text.empty()) cleaned.push_back(text);
    }
    if (cleaned.size() != protected_paths.size()) {
        notes.push_back(L"protected_paths: 已忽略 " + std::to_wstring(protected_paths.size() - cleaned.size()) +
                        L" 个非法条目");
    }
    protected_paths = cleaned;

    if (!game_path.empty()) {
        std::wstring raw = Trim(game_path);
        if (raw.size() >= 2 && ((raw.front() == L'"' && raw.back() == L'"') ||
                                (raw.front() == L'\'' && raw.back() == L'\''))) {
            raw = raw.substr(1, raw.size() - 2);
        }
        raw = ExpandHomePath(raw);
        if (!raw.empty() && raw.size() >= 2 && raw[1] == L':') {
            game_path = raw;
        } else {
            notes.push_back(L"game_path: 不是绝对路径，已清空以便重新检测");
            game_path.clear();
        }
    }

    // ---- 下载源 ----
    EnsureDefaults();
    {
        std::vector<DownloadSource> valid_sources;
        std::set<std::wstring> ids;
        for (DownloadSource source : download_sources) {
            source.id = Trim(source.id);
            source.name = Trim(source.name);
            source.url_template = Trim(source.url_template);
            if (source.id.empty() || source.name.empty() || source.url_template.empty()) {
                notes.push_back(L"download_sources: 忽略缺少 id/名称/URL 的条目");
                continue;
            }
            if (source.url_template.find_first_of(L" \t\r\n") != std::wstring::npos) {
                notes.push_back(L"download_sources: URL 含空白字符，已忽略：" + source.name);
                continue;
            }
            std::wstring lowered = ToLower(source.url_template);
            size_t scheme = lowered.find(L"://");
            bool scheme_ok = lowered.rfind(L"http://", 0) == 0 || lowered.rfind(L"https://", 0) == 0;
            // 允许直接引用 GitHub 资产地址的模板：{browser_url} / {api_url}
            bool placeholder_scheme = lowered.rfind(L"{browser_url}", 0) == 0 ||
                                      lowered.rfind(L"{api_url}", 0) == 0;
            if ((!scheme_ok || scheme == std::wstring::npos) && !placeholder_scheme) {
                notes.push_back(L"download_sources: URL 只支持 http/https 或 {browser_url}/{api_url}，已忽略：" +
                                source.name);
                continue;
            }
            std::wstring rest = scheme == std::wstring::npos ? std::wstring()
                                                             : source.url_template.substr(scheme + 3);
            std::wstring host = rest.substr(0, rest.find_first_of(L"/?#"));
            if (!placeholder_scheme && host.empty()) {
                notes.push_back(L"download_sources: URL 缺少主机名，已忽略：" + source.name);
                continue;
            }
            if (ids.count(ToLower(source.id))) {
                notes.push_back(L"download_sources: id 重复，已忽略：" + source.id);
                continue;
            }
            ids.insert(ToLower(source.id));
            valid_sources.push_back(std::move(source));
        }
        download_sources = std::move(valid_sources);
        if (!selected_source.empty() && !FindDownloadSource(selected_source)) {
            notes.push_back(L"selected_source: 指向不存在的下载源，已回退到 GitHub 官方源");
            selected_source.clear();
        }
    }

    // ---- 汉化作者 ----
    {
        std::vector<TranslationAuthor> valid_authors;
        std::set<std::wstring> ids;
        for (TranslationAuthor author : translation_authors) {
            author.id = Trim(author.id);
            author.name = Trim(author.name);
            author.description = Trim(author.description);
            author.repo_owner = Trim(author.repo_owner);
            author.repo_name = Trim(author.repo_name);
            if (author.id.empty() || author.name.empty() || author.repo_owner.empty() ||
                author.repo_name.empty()) {
                notes.push_back(L"translation_authors: 忽略缺少 id/名称/仓库的条目");
                continue;
            }
            if (author.repo_owner.find(L'/') != std::wstring::npos ||
                author.repo_name.find(L'/') != std::wstring::npos ||
                author.repo_owner.find_first_of(L" \t\r\n") != std::wstring::npos ||
                author.repo_name.find_first_of(L" \t\r\n") != std::wstring::npos) {
                notes.push_back(L"translation_authors: 仓库名不合法，已忽略：" + author.name);
                continue;
            }
            if (ids.count(ToLower(author.id))) {
                notes.push_back(L"translation_authors: id 重复，已忽略：" + author.id);
                continue;
            }
            ids.insert(ToLower(author.id));
            valid_authors.push_back(std::move(author));
        }
        translation_authors = std::move(valid_authors);
        if (translation_authors.empty()) {
            EnsureDefaults();
        }
        if (selected_author.empty() || !FindAuthor(selected_author)) {
            selected_author = translation_authors.front().id;
        }

        std::map<std::wstring, InstalledVersionRecord> cleaned_versions;
        for (const auto& [id, record] : installed_versions) {
            const TranslationAuthor* author = FindAuthor(id);
            if (author && !record.release.empty()) {
                cleaned_versions[author->id] = record;
            }
        }
        installed_versions = std::move(cleaned_versions);

        const TranslationAuthor* active = ActiveAuthor();
        if (active) {
            repo_owner = active->repo_owner;
            repo_name = active->repo_name;
        }

        if (const TranslationAuthor* official = FindAuthor(L"official")) {
            auto it = installed_versions.find(official->id);
            if (it == installed_versions.end() && !last_installed_release.empty()) {
                installed_versions[official->id] = {last_installed_release, last_installed_time};
            } else if (it != installed_versions.end()) {
                last_installed_release = it->second.release;
                last_installed_time = it->second.installed_at;
            }
        }
    }

    config_version = 1;
    return notes;
}

ConfigStore::ConfigStore(std::wstring path) : path_(path.empty() ? ConfigPath() : std::move(path)) {}

bool ConfigStore::ReadRaw(Json& out) {
    std::string text;
    if (!ReadFileUtf8(path_, text)) return false;

    std::string error;
    Json value = Json::parse(text, &error);
    if (!error.empty()) {
        // 尽力修复常见的"手改 JSON 留了多余逗号"
        std::string repaired;
        repaired.reserve(text.size());
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == ',') {
                size_t j = i + 1;
                while (j < text.size() && (text[j] == ' ' || text[j] == '\t' || text[j] == '\r' || text[j] == '\n')) {
                    ++j;
                }
                if (j < text.size() && (text[j] == '}' || text[j] == ']')) continue;
            }
            repaired.push_back(text[i]);
        }
        error.clear();
        value = Json::parse(repaired, &error);
        if (!error.empty()) return false;
    }
    if (!value.is_object()) return false;
    out = std::move(value);
    return true;
}

void ConfigStore::BackupCorrupt() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t stamp[64];
    swprintf(stamp, 64, L".bad-%04d%02d%02d-%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
             st.wSecond);
    std::wstring backup = path_ + stamp;
    if (MoveFileExW(LongPath(path_).c_str(), LongPath(backup).c_str(), MOVEFILE_REPLACE_EXISTING)) {
        backup_path_ = backup;
    }
}

Config ConfigStore::Load() {
    notes_.clear();
    created_new_ = false;
    recovered_ = false;
    backup_path_.clear();

    Json raw;
    bool exists = IsFile(path_);
    bool parsed = false;
    if (exists) parsed = ReadRaw(raw);

    if (!exists) {
        created_new_ = true;
    } else if (!parsed) {
        recovered_ = true;
        BackupCorrupt();
    }

    Config config = parsed ? Config::FromJson(raw) : Config();
    notes_ = config.Validate();
    if (created_new_) {
        try {
            Save(config);
        } catch (...) {
        }
    }
    return config;
}

void ConfigStore::Save(const Config& config) {
    try {
        EnsureDir(path_.substr(0, path_.find_last_of(L'\\')));
        std::string text = config.ToJson().dump(true) + "\n";
        WriteFileUtf8Atomic(path_, text);
    } catch (const Error& error) {
        std::wstring advice = L"配置文件位置：" + path_;
        if (error.code == "PERMISSION_DENIED" || error.code == "FILE_LOCKED" ||
            error.code == "NOT_WRITABLE") {
            advice += L"\n如果本程序位于受限磁盘（例如某些工作区/虚拟盘），请先把 EXE 复制到 C: 或 D: "
                      L"的固定文件夹后重新运行。";
        }
        throw MakeError(L"无法保存配置文件：" + error.message, "CONFIG", advice, error.debug);
    } catch (const std::exception& error) {
        throw MakeError(L"无法保存配置文件。", "CONFIG", L"配置文件位置：" + path_, error.what());
    }
}

// ===========================================================================
// 开机自启
// ===========================================================================
static const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

static bool ReadRegistryString(HKEY root, const wchar_t* key_path, const wchar_t* value_name, std::wstring& out) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, key_path, 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    DWORD type = 0;
    DWORD size = 0;
    LONG result = RegQueryValueExW(key, value_name, nullptr, &type, nullptr, &size);
    if (result != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || size == 0) {
        RegCloseKey(key);
        return false;
    }
    std::wstring buffer(size / sizeof(wchar_t), L'\0');
    result = RegQueryValueExW(key, value_name, nullptr, &type, reinterpret_cast<LPBYTE>(buffer.data()), &size);
    RegCloseKey(key);
    if (result != ERROR_SUCCESS) return false;
    while (!buffer.empty() && buffer.back() == L'\0') buffer.pop_back();
    out = buffer;
    return true;
}

bool AutostartSupported() { return true; }

std::wstring BuildAutostartCommand() {
    return L"\"" + ExePath() + L"\" --auto";
}

std::wstring ExtractExecutableFromCommand(const std::wstring& command) {
    std::wstring text = Trim(command);
    if (text.empty()) return std::wstring();
    if (text.front() == L'"') {
        size_t end = text.find(L'"', 1);
        if (end != std::wstring::npos && end > 1) return text.substr(1, end - 1);
    }
    size_t space = text.find(L' ');
    return space == std::wstring::npos ? text : text.substr(0, space);
}

static std::wstring CommandArguments(const std::wstring& command) {
    std::wstring text = Trim(command);
    if (text.empty()) return std::wstring();
    if (text.front() == L'"') {
        size_t end = text.find(L'"', 1);
        if (end == std::wstring::npos) return std::wstring();
        return Trim(text.substr(end + 1));
    }
    size_t space = text.find(L' ');
    return space == std::wstring::npos ? std::wstring() : Trim(text.substr(space + 1));
}

static bool CommandsEqual(const std::wstring& left, const std::wstring& right) {
    std::wstring left_exe = NormalizePath(ExtractExecutableFromCommand(left));
    std::wstring right_exe = NormalizePath(ExtractExecutableFromCommand(right));
    if (left_exe.empty() || right_exe.empty() || left_exe != right_exe) return false;
    return CommandArguments(left) == CommandArguments(right);
}

AutostartState ReadAutostartState() {
    AutostartState state;
    std::wstring command;
    if (!ReadRegistryString(HKEY_CURRENT_USER, kRunKey, Utf8ToWide(kAutostartValueName).c_str(), command)) {
        state.enabled = false;
        state.message = L"开机自启未开启。";
        return state;
    }
    state.enabled = true;
    state.command = command;
    state.target_path = ExtractExecutableFromCommand(command);
    state.matches_current = CommandsEqual(command, BuildAutostartCommand());
    state.message = state.matches_current ? L"开机自启已开启。" : L"开机自启已开启（路径与当前程序不一致）。";
    return state;
}

AutostartState EnableAutostart() {
    std::wstring command = BuildAutostartCommand();
    HKEY key = nullptr;
    LONG result = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key);
    std::wstring step = L"打开 Run 键";
    if (result == ERROR_FILE_NOT_FOUND) {
        result = RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr);
        step = L"创建 Run 键";
    }
    if (result != ERROR_SUCCESS) {
        throw MakeError(L"无法开启开机自启（写入注册表失败）。", "AUTOSTART",
                        L"可尝试以管理员身份运行一次，或在「任务管理器 → 启动」中手动添加本程序。"
                        L"若本程序位于受限磁盘（例如某些工作区/虚拟盘），请先复制到 C: 或 D: 再运行。",
                        WideToUtf8(step) + " failed: " + std::to_string(result));
    }
    std::wstring value_name = Utf8ToWide(kAutostartValueName);
    result = RegSetValueExW(key, value_name.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()),
                            (DWORD)((command.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    if (result != ERROR_SUCCESS) {
        throw MakeError(L"无法开启开机自启（写入注册表失败）。", "AUTOSTART",
                        L"可尝试以管理员身份运行一次，或在「任务管理器 → 启动」中手动添加本程序。",
                        "RegSetValueEx failed: " + std::to_string(result));
    }
    LogFormat(LogLevel::Info, L"已开启开机自启：%ls", command.c_str());
    return ReadAutostartState();
}

AutostartState DisableAutostart() {
    HKEY key = nullptr;
    LONG result = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key);
    if (result == ERROR_SUCCESS) {
        std::wstring value_name = Utf8ToWide(kAutostartValueName);
        result = RegDeleteValueW(key, value_name.c_str());
        RegCloseKey(key);
        if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND) {
            throw MakeError(L"无法关闭开机自启（修改注册表失败）。", "AUTOSTART",
                            L"可在「任务管理器 → 启动」中手动禁用本程序。",
                            "RegDeleteValue failed: " + std::to_string(result));
        }
    } else if (result != ERROR_FILE_NOT_FOUND) {
        throw MakeError(L"无法关闭开机自启（修改注册表失败）。", "AUTOSTART",
                        L"可在「任务管理器 → 启动」中手动禁用本程序。",
                        "RegOpenKeyEx failed: " + std::to_string(result));
    }
    LogMessage(LogLevel::Info, L"已关闭开机自启");
    return ReadAutostartState();
}

AutostartState SetAutostart(bool enabled) { return enabled ? EnableAutostart() : DisableAutostart(); }

std::wstring MigrateLegacyConfigIfNeeded() {
    static const wchar_t* kLegacyAppId = L"WarThunderChineseModUpdater";
    std::wstring new_dir = AppDataDir();
    std::wstring new_config = JoinPath(new_dir, L"config.json");
    if (IsFile(new_config)) return std::wstring();

    size_t slash = new_dir.find_last_of(L'\\');
    std::wstring parent = slash == std::wstring::npos ? L"." : new_dir.substr(0, slash);
    std::wstring old_config = JoinPath(JoinPath(parent, kLegacyAppId), L"config.json");
    if (!IsFile(old_config)) return std::wstring();

    try {
        std::vector<uint8_t> bytes;
        if (!ReadFileBytes(old_config, bytes)) return std::wstring();
        EnsureDir(new_dir);
        WriteFileBytesAtomic(new_config, bytes.data(), bytes.size());
    } catch (...) {
        return std::wstring();
    }
    return old_config;
}

bool RemoveLegacyAutostartEntry() {
    static const wchar_t* kLegacyValue = L"WarThunderChineseModUpdater";
    std::wstring existing;
    if (!ReadRegistryString(HKEY_CURRENT_USER, kRunKey, kLegacyValue, existing)) return false;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return false;
    LONG result = RegDeleteValueW(key, kLegacyValue);
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

std::pair<AutostartState, bool> SyncAutostart(bool enabled) {
    AutostartState state = ReadAutostartState();
    bool changed = false;
    if (enabled) {
        if (!state.enabled || !state.matches_current) {
            state = EnableAutostart();
            changed = true;
        }
    } else if (state.enabled) {
        state = DisableAutostart();
        changed = true;
    }
    return {state, changed};
}

std::wstring AutostartStatusText(const AutostartState& state) {
    if (!state.enabled) return L"开机自启：已关闭";
    if (state.matches_current) return L"开机自启：已开启";
    return L"开机自启：已开启（指向其它位置，将在下次启动时自动修正）";
}

// ===========================================================================
// config.blk
// ===========================================================================
static std::wstring ReadTextAutoEncoding(const std::wstring& path) {
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        throw MakeError(L"无法读取文件。", "INSTALL", L"请关闭游戏后重试。", "read failed: " + WideToUtf8(path));
    }
    std::string raw(bytes.begin(), bytes.end());
    const UINT encodings[] = {CP_UTF8, 1251, CP_ACP, 28591};
    for (UINT encoding : encodings) {
        DWORD flags = encoding == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0;
        int n = MultiByteToWideChar(encoding, flags, raw.data(), (int)raw.size(), nullptr, 0);
        if (n <= 0) continue;
        std::wstring out((size_t)n, L'\0');
        MultiByteToWideChar(encoding, flags, raw.data(), (int)raw.size(), out.data(), n);
        if (!out.empty() && out.front() == 0xFEFF) out.erase(out.begin());  // 去掉 BOM
        return out;
    }
    return Utf8ToWide(raw);
}

std::wstring ConfigBlkPath(const std::wstring& game_path) { return JoinPath(game_path, L"config.blk"); }

static std::wstring StripComment(const std::wstring& line) {
    size_t marker = line.find(L"//");
    return marker == std::wstring::npos ? line : line.substr(0, marker);
}

static std::optional<std::pair<size_t, size_t>> FindBlock(const std::vector<std::wstring>& lines,
                                                          const std::wstring& block_name) {
    static const std::wregex open_re(LR"(^[ \t]*([A-Za-z_][A-Za-z0-9_]*)[ \t]*\{[ \t]*$)");
    size_t start = (size_t)-1;
    int depth = 0;
    for (size_t index = 0; index < lines.size(); ++index) {
        std::wstring line = StripComment(lines[index]);
        if (start == (size_t)-1) {
            std::wsmatch match;
            if (std::regex_match(line, match, open_re) && IEquals(match[1].str(), block_name)) {
                start = index;
                depth = 1;
            }
            continue;
        }
        for (wchar_t ch : line) {
            if (ch == L'{') ++depth;
            else if (ch == L'}') --depth;
        }
        if (depth <= 0) return std::make_pair(start, index);
    }
    if (start != (size_t)-1) return std::make_pair(start, lines.size());
    return std::nullopt;
}

struct KeyLocation {
    size_t line = 0;
    std::wstring indent;
    std::wstring value;
    wchar_t type_char = L'b';
};

static std::optional<KeyLocation> FindKey(const std::vector<std::wstring>& lines, const std::wstring& block_name,
                                         const std::wstring& key) {
    static const std::wregex key_re(
        LR"(^([ \t]*)([A-Za-z_][A-Za-z0-9_]*)[ \t]*:[ \t]*([a-zA-Z]+)[ \t]*=[ \t]*(.*?)[ \t]*$)");
    auto block = FindBlock(lines, block_name);
    if (!block) return std::nullopt;
    size_t start = block->first;
    size_t end = block->second;
    for (size_t index = start + 1; index <= end && index < lines.size(); ++index) {
        std::wstring line = StripComment(lines[index]);
        std::wsmatch match;
        if (!std::regex_match(line, match, key_re)) continue;
        if (IEquals(match[2].str(), key)) {
            KeyLocation location;
            location.line = index;
            location.indent = match[1].str();
            location.value = match[4].str();
            std::wstring type = ToLower(match[3].str());
            location.type_char = type.empty() ? L'b' : type.back();
            return location;
        }
    }
    return std::nullopt;
}

static std::wstring DetectIndent(const std::vector<std::wstring>& lines, size_t start, size_t end) {
    static const std::wregex key_re(
        LR"(^([ \t]*)([A-Za-z_][A-Za-z0-9_]*)[ \t]*:[ \t]*([a-zA-Z]+)[ \t]*=[ \t]*(.*?)[ \t]*$)");
    for (size_t index = start + 1; index <= end && index < lines.size(); ++index) {
        std::wstring line = StripComment(lines[index]);
        std::wsmatch match;
        if (std::regex_match(line, match, key_re)) return match[1].str();
    }
    return L"  ";
}

static bool IsTruthy(const std::wstring& value) {
    std::wstring text = ToLower(Trim(value));
    if (text.size() >= 2 && ((text.front() == L'"' && text.back() == L'"') ||
                             (text.front() == L'\'' && text.back() == L'\''))) {
        text = text.substr(1, text.size() - 2);
    }
    return text == L"yes" || text == L"true" || text == L"1" || text == L"on";
}

std::optional<bool> ReadTestLocalization(const std::wstring& game_path) {
    std::wstring path = ConfigBlkPath(game_path);
    if (!IsFile(path)) return std::nullopt;
    std::wstring text;
    try {
        text = ReadTextAutoEncoding(path);
    } catch (...) {
        return std::nullopt;
    }
    std::vector<std::wstring> lines = SplitLines(text);
    auto found = FindKey(lines, L"debug", L"testLocalization");
    if (!found) return std::nullopt;
    return IsTruthy(found->value);
}

BlkEditResult EnsureTestLocalization(const std::wstring& game_path, bool enable, bool dry_run, bool backup) {
    std::wstring path = ConfigBlkPath(game_path);
    if (!IsFile(path)) {
        throw MakeError(L"找不到游戏的配置文件 config.blk。", "CONFIG_BLK_MISSING",
                        L"请确认选择的目录是 War Thunder 游戏根目录（应包含 config.blk 与 aces.exe）。",
                        "missing: " + WideToUtf8(path));
    }
    std::wstring original;
    try {
        original = ReadTextAutoEncoding(path);
    } catch (const Error& error) {
        throw MakeError(L"无法读取 config.blk。", "INSTALL",
                        L"请关闭游戏后重试；若仍失败请检查文件是否被其它程序占用。", error.debug);
    }

    std::wstring newline = original.find(L"\r\n") != std::wstring::npos ? L"\r\n" : L"\n";
    std::vector<std::wstring> lines = SplitLines(original);
    auto found = FindKey(lines, L"debug", L"testLocalization");

    if (enable && found) {
        if (IsTruthy(found->value)) {
            LogMessage(LogLevel::Info, L"config.blk 中的 testLocalization 已经是 yes，无需修改");
            return BlkEditResult{L"unchanged", path, L"", L"testLocalization 已为 yes"};
        }
    }
    if (!enable && !found) {
        LogMessage(LogLevel::Info, L"config.blk 中没有 testLocalization，无需移除");
        return BlkEditResult{L"unchanged", path, L"", L"没有 testLocalization"};
    }

    auto block = FindBlock(lines, L"debug");
    if (!block) {
        throw MakeError(
            L"config.blk 中找不到 debug{ } 块，为避免改错位置已中止。", "CONFIG_BLK_NO_BLOCK",
            L"请先用游戏启动一次，让游戏生成完整的 config.blk；或手动在 debug{ } 块内加入 testLocalization:b=yes。",
            "file=" + WideToUtf8(path));
    }

    std::wstring action;
    std::wstring detail;
    if (found && !enable) {
        lines.erase(lines.begin() + (ptrdiff_t)found->line);
        action = L"removed";
        detail = L"已移除 testLocalization";
    } else if (found) {
        lines[found->line] = found->indent + L"testLocalization:b=yes";
        action = L"updated";
        detail = L"已把 testLocalization 修正为 yes";
    } else {
        std::wstring indent = DetectIndent(lines, block->first, block->second);
        size_t insert_at = std::min(block->second, lines.size());
        lines.insert(lines.begin() + (ptrdiff_t)insert_at, indent + L"testLocalization:b=yes");
        action = L"added";
        detail = L"已在 debug{ } 块内加入 testLocalization:b=yes";
    }

    std::wstring new_text = Join(lines, newline);
    bool had_trailing_newline = !original.empty() && (original.back() == L'\n' || original.back() == L'\r');
    if (had_trailing_newline && (new_text.empty() || (new_text.back() != L'\n' && new_text.back() != L'\r'))) {
        new_text += newline;
    }

    if (dry_run) {
        return BlkEditResult{action, path, L"", L"[试运行] " + detail};
    }

    std::wstring backup_path;
    if (backup) {
        std::wstring target = path + L".wtu-backup";
        if (!PathExists(target)) {
            try {
                std::vector<uint8_t> bytes;
                if (ReadFileBytes(path, bytes)) WriteFileBytesAtomic(target, bytes.data(), bytes.size());
                backup_path = target;
            } catch (...) {
            }
        } else {
            backup_path = target;
        }
    }

    try {
        WriteFileUtf8Atomic(path, WideToUtf8(new_text));
    } catch (const Error& error) {
        throw MakeError(L"无法写入 config.blk。", "INSTALL",
                        L"请关闭 War Thunder 后重试；若游戏装在 Program Files 可能需要管理员权限。", error.debug);
    }

    LogFormat(LogLevel::Info, L"config.blk：%ls", detail.c_str());
    return BlkEditResult{action, path, backup_path, detail};
}

BlkEditResult RestoreConfigBlkFromBackup(const std::wstring& game_path) {
    std::wstring path = ConfigBlkPath(game_path);
    std::wstring backup = path + L".wtu-backup";
    if (!IsFile(backup)) {
        throw MakeError(L"找不到备份文件，无法还原。", "INSTALL", L"预期位置：" + backup,
                        "missing backup: " + WideToUtf8(backup));
    }
    try {
        CopyFileAtomic(backup, path);
    } catch (const Error& error) {
        throw MakeError(L"还原失败。", "INSTALL", L"请关闭游戏后重试。", error.debug);
    }
    LogFormat(LogLevel::Info, L"已从备份还原 %ls", path.c_str());
    return BlkEditResult{L"restored", path, backup, L"已从备份还原"};
}

std::wstring ExplainTestLocalizationEffect() {
    return L"在 config.blk 的 debug{ } 块中写入 testLocalization:b=yes，让游戏加载 lang 文件夹里的自定义本地化文本"
           L"（汉化 Mod 需要它）。\n副作用（官方 Wiki 明确说明）：开启后游戏会重新生成 lang 文件夹里的全部本地化"
           L"文件与 localization.blk 列表，可能覆盖 Mod 自带的同名文件。\n修改需要重启游戏才生效。修改前会自动把"
           L"原文件备份为 config.blk.wtu-backup。";
}

// ===========================================================================
// 游戏目录检测
// ===========================================================================
static const wchar_t* kStrongExecutables[] = {L"aces.exe", L"launcher.exe", L"warthunder.exe", L"aces64.exe"};
static const wchar_t* kMediumFiles[] = {L"lang\\localization.blk", L"config.blk"};
static const wchar_t* kDirectoryNames[] = {L"War Thunder", L"WarThunder", L"warthunder", L"War_Thunder"};

std::pair<int, std::vector<std::wstring>> ScoreGameDirectory(const std::wstring& path) {
    int score = 0;
    std::vector<std::wstring> features;
    if (!IsDirectory(path)) return {0, {L"路径不是文件夹"}};

    for (const wchar_t* exe : kStrongExecutables) {
        if (IsFile(JoinPath(path, exe))) {
            score += 3;
            features.push_back(exe);
        }
    }
    for (const wchar_t* relative : kMediumFiles) {
        if (IsFile(JoinPath(path, relative))) {
            score += 2;
            features.push_back(relative);
        }
    }
    {
        std::wstring pattern = JoinPath(path, L"*.vromfs.bin");
        WIN32_FIND_DATAW data{};
        HANDLE handle = FindFirstFileW(LongPath(pattern).c_str(), &data);
        if (handle != INVALID_HANDLE_VALUE) {
            score += 2;
            features.push_back(L"*.vromfs.bin");
            FindClose(handle);
        }
    }
    if (IsDirectory(JoinPath(path, L"lang"))) {
        score += 1;
        features.push_back(L"lang/ 目录");
    }
    if (IsDirectory(JoinPath(path, L"content"))) {
        score += 1;
        features.push_back(L"content/ 目录");
    }
    {
        size_t slash = path.find_last_of(L"\\/");
        std::wstring name = slash == std::wstring::npos ? path : path.substr(slash + 1);
        for (const wchar_t* candidate : kDirectoryNames) {
            if (IEquals(Trim(name), candidate)) {
                score += 1;
                features.push_back(L"目录名匹配");
                break;
            }
        }
    }
    return {score, features};
}

GameDirValidation ValidateGameDir(const std::wstring& path) {
    GameDirValidation result;
    std::wstring raw = Trim(path);
    if (raw.size() >= 2 && ((raw.front() == L'"' && raw.back() == L'"') ||
                            (raw.front() == L'\'' && raw.back() == L'\''))) {
        raw = raw.substr(1, raw.size() - 2);
    }
    if (raw.empty()) {
        result.message = L"路径为空。";
        return result;
    }
    if (!PathExists(raw)) {
        result.message = L"目录不存在：" + raw;
        return result;
    }
    if (!IsDirectory(raw)) {
        result.message = L"这不是一个文件夹：" + raw;
        return result;
    }
    auto [score, features] = ScoreGameDirectory(raw);
    result.score = score;
    result.features = features;
    if (score >= 3) {
        result.ok = true;
        result.message = L"已确认是 War Thunder 目录（评分 " + std::to_wstring(score) + L"）。";
        return result;
    }
    std::wstring found;
    for (const std::wstring& feature : features) {
        if (!found.empty()) found += L"、";
        found += feature;
    }
    if (found.empty()) found = L"没有任何 War Thunder 特征文件";
    result.message = L"这个文件夹看起来不是 War Thunder 的游戏根目录（评分 " + std::to_wstring(score) +
                     L"，需要至少 3）。已找到：" + found + L"。\n请选择包含 aces.exe 或 lang 文件夹的那个目录。";
    return result;
}

std::wstring AssertValidGameDir(const std::wstring& path) {
    GameDirValidation result = ValidateGameDir(path);
    if (!result.ok) {
        throw MakeError(L"选择的目录不是有效的 War Thunder 游戏目录。", "GAME_DIR_INVALID", result.message,
                        "score=" + std::to_string(result.score));
    }
    std::wstring raw = Trim(path);
    if (raw.size() >= 2 && ((raw.front() == L'"' && raw.back() == L'"') ||
                            (raw.front() == L'\'' && raw.back() == L'\''))) {
        raw = raw.substr(1, raw.size() - 2);
    }
    return AbsolutePath(raw);
}

std::wstring GameDirCandidate::describe() const {
    std::wstring source_text;
    for (const std::wstring& source : sources) {
        if (!source_text.empty()) source_text += L"、";
        source_text += source;
    }
    if (source_text.empty()) source_text = L"未知来源";
    return path + L"（评分 " + std::to_wstring(score) + L"，来源：" + source_text + L"）";
}

std::vector<GameDirCandidate> DetectionResult::valid_candidates() const {
    std::vector<GameDirCandidate> out;
    for (const GameDirCandidate& candidate : candidates) {
        if (candidate.valid()) out.push_back(candidate);
    }
    return out;
}

const GameDirCandidate* DetectionResult::best() const {
    const GameDirCandidate* best = nullptr;
    for (const GameDirCandidate& candidate : candidates) {
        if (!candidate.valid()) continue;
        if (!best || candidate.score > best->score ||
            (candidate.score == best->score && candidate.features.size() > best->features.size())) {
            best = &candidate;
        }
    }
    return best;
}

std::wstring DetectionResult::summary() const {
    std::vector<GameDirCandidate> valid = valid_candidates();
    if (valid.empty()) return L"未找到 War Thunder 安装目录";
    if (valid.size() == 1) return L"检测到 War Thunder：" + valid[0].path;
    return L"检测到 " + std::to_wstring(valid.size()) + L" 个可能的 War Thunder 安装目录";
}

static std::vector<std::wstring> SteamInstallRoots() {
    std::vector<std::wstring> roots;
    std::wstring value;
    if (ReadRegistryString(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", value) && !value.empty()) {
        roots.push_back(value);
    }
    if (ReadRegistryString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath", value) &&
        !value.empty()) {
        roots.push_back(value);
    }
    if (ReadRegistryString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath", value) && !value.empty()) {
        roots.push_back(value);
    }
    return roots;
}

static std::vector<std::wstring> ParseVdfLibraryPaths(const std::wstring& text) {
    static const std::wregex kv_re(LR"vdf(^[ \t]*"([^"]*)"[ \t]*"[^"]*"[ \t]*$)vdf");
    (void)kv_re;
    std::vector<std::wstring> paths;
    std::set<std::wstring> seen;
    std::wregex line_re(LR"vdf(^[ \t]*"([^"]*)"[ \t]*"([^"]*)"[ \t]*$)vdf");
    std::wregex index_re(LR"(^[0-9]+$)");
    for (const std::wstring& line : SplitLines(text)) {
        std::wsmatch match;
        if (!std::regex_match(line, match, line_re)) continue;
        std::wstring key = Trim(match[1].str());
        std::wstring value = match[2].str();
        std::wstring unescaped;
        for (size_t i = 0; i < value.size(); ++i) {
            if (value[i] == L'\\' && i + 1 < value.size() && value[i + 1] == L'\\') {
                unescaped.push_back(L'\\');
                ++i;
            } else {
                unescaped.push_back(value[i]);
            }
        }
        value = Trim(unescaped);
        if (value.empty()) continue;
        bool take = false;
        if (IEquals(key, L"path")) take = true;
        else if (std::regex_match(key, index_re) && value.size() > 2 && value[1] == L':') take = true;
        if (!take) continue;
        std::wstring normalized = NormalizePath(value);
        if (normalized.empty() || seen.count(normalized)) continue;
        seen.insert(normalized);
        paths.push_back(AbsolutePath(value));
    }
    return paths;
}

static std::vector<std::wstring> ReadLibraryPaths(const std::wstring& vdf_path) {
    if (!IsFile(vdf_path)) return {};
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(vdf_path, bytes)) return {};
    std::string raw(bytes.begin(), bytes.end());
    std::wstring text = Utf8ToWide(raw);
    return ParseVdfLibraryPaths(text);
}

static std::wstring ReadManifestInstallDir(const std::wstring& manifest) {
    std::string text;
    if (!ReadFileUtf8(manifest, text)) return std::wstring();
    std::wstring wide = Utf8ToWide(text);
    for (const std::wstring& line : SplitLines(wide)) {
        std::wstring stripped = Trim(line);
        if (StartsWithI(stripped, L"\"installdir\"")) {
            std::vector<std::wstring> parts;
            size_t start = 0;
            while (start < stripped.size()) {
                size_t open = stripped.find(L'"', start);
                if (open == std::wstring::npos) break;
                size_t close = stripped.find(L'"', open + 1);
                if (close == std::wstring::npos) break;
                parts.push_back(stripped.substr(open + 1, close - open - 1));
                start = close + 1;
            }
            if (parts.size() >= 2) return Trim(parts[1]);
        }
    }
    return std::wstring();
}

static void EnumerateShallow(const std::wstring& root, int limit, int depth, double deadline,
                             std::vector<std::wstring>& out) {
    struct Item {
        std::wstring path;
        int level;
    };
    std::vector<Item> stack = {{root, 0}};
    int count = 0;
    while (!stack.empty() && count < limit) {
        if (deadline > 0) {
            auto now = std::chrono::steady_clock::now().time_since_epoch().count() / 1e9;
            if ((double)now > deadline) return;
        }
        Item item = stack.back();
        stack.pop_back();
        std::wstring pattern = JoinPath(item.path, L"*");
        WIN32_FIND_DATAW data{};
        HANDLE handle = FindFirstFileW(LongPath(pattern).c_str(), &data);
        if (handle == INVALID_HANDLE_VALUE) continue;
        do {
            std::wstring name = data.cFileName;
            if (name == L"." || name == L"..") continue;
            if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            std::wstring child = JoinPath(item.path, name);
            out.push_back(child);
            ++count;
            if (count >= limit) break;
            if (item.level + 1 < depth) stack.push_back({child, item.level + 1});
        } while (FindNextFileW(handle, &data));
        FindClose(handle);
    }
}

static std::vector<std::wstring> FixedDrives() {
    std::vector<std::wstring> drives;
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(mask & (1u << i))) continue;
        wchar_t letter[4] = {(wchar_t)(L'A' + i), L':', L'\\', L'\0'};
        if (GetDriveTypeW(letter) == DRIVE_FIXED) drives.emplace_back(letter);
    }
    return drives;
}

DetectionResult DetectInstallations(bool deep, double time_budget, const std::vector<std::wstring>& extra_paths) {
    auto started = std::chrono::steady_clock::now();
    double deadline = 0;
    if (time_budget > 0) {
        auto now = std::chrono::steady_clock::now().time_since_epoch().count() / 1e9;
        deadline = (double)now + std::max(1.0, time_budget);
    }
    DetectionResult result;
    std::vector<std::pair<std::wstring, std::wstring>> collected;

    LogFormat(LogLevel::Info, L"开始检测 War Thunder 安装目录%ls", deep ? L"（深度扫描）" : L"");

    std::vector<std::wstring> libraries;
    {
        std::set<std::wstring> seen_libraries;
        for (const std::wstring& install : SteamInstallRoots()) {
            std::vector<std::wstring> all = {install};
            for (const std::wstring& extra : ReadLibraryPaths(JoinPath(install, L"steamapps\\libraryfolders.vdf"))) {
                all.push_back(extra);
            }
            for (const std::wstring& library : all) {
                std::wstring key = NormalizePath(library);
                if (key.empty() || seen_libraries.count(key)) continue;
                seen_libraries.insert(key);
                libraries.push_back(library);
            }
        }
    }
    for (const std::wstring& library : libraries) {
        std::wstring game_dir = JoinPath(library, L"steamapps\\common\\War Thunder");
        std::wstring manifest =
            JoinPath(library, L"steamapps\\appmanifest_" + std::wstring(kSteamAppId) + L".acf");
        std::wstring source = L"Steam 库（" + library + L"）";
        if (IsFile(manifest)) source = L"Steam 库（" + library + L"，含 appmanifest）";
        if (IsDirectory(game_dir)) {
            collected.push_back({game_dir, source});
        } else if (IsFile(manifest)) {
            std::wstring install_dir = ReadManifestInstallDir(manifest);
            if (!install_dir.empty()) {
                std::wstring alt = JoinPath(library, L"steamapps\\common\\" + install_dir);
                if (IsDirectory(alt)) collected.push_back({alt, L"Steam 库（" + library + L"，来自 appmanifest）"});
            }
        }
    }

    std::vector<std::wstring> bases;
    std::wstring program_files = GetEnv(L"ProgramFiles");
    std::wstring program_files_x86 = GetEnv(L"ProgramFiles(x86)");
    std::wstring local_appdata = GetEnv(L"LOCALAPPDATA");
    if (!program_files.empty()) bases.push_back(program_files);
    if (!program_files_x86.empty()) bases.push_back(program_files_x86);
    if (!local_appdata.empty()) bases.push_back(local_appdata);
    for (const std::wstring& base : bases) {
        for (const wchar_t* name : kDirectoryNames) {
            std::wstring candidate = JoinPath(base, name);
            if (IsDirectory(candidate)) collected.push_back({candidate, L"常见安装位置"});
        }
    }
    {
        std::wstring appdata = GetEnv(L"APPDATA");
        if (!appdata.empty()) {
            std::wstring gaijin = JoinPath(appdata, L"Gaijin Entertainment");
            if (IsDirectory(gaijin)) {
                std::vector<std::wstring> entries;
                EnumerateShallow(gaijin, 20, 1, 0, entries);
                for (const std::wstring& entry : entries) {
                    std::wstring name = ToLower(entry);
                    if (name.find(L"war") != std::wstring::npos && name.find(L"thunder") != std::wstring::npos) {
                        collected.push_back({entry, L"Gaijin Launcher 配置目录"});
                    }
                }
            }
        }
    }

    std::vector<std::wstring> common_parents = {
        L"", L"Games", L"Program Files", L"Program Files (x86)",
        L"SteamLibrary\\steamapps\\common", L"Steam\\steamapps\\common",
        L"Program Files (x86)\\Steam\\steamapps\\common", L"Program Files\\Steam\\steamapps\\common",
        L"SteamLibrary2\\steamapps\\common", L"Game\\SteamLibrary\\steamapps\\common"};
    int probes = 0;
    for (const std::wstring& drive : FixedDrives()) {
        if (deadline > 0 && (double)(std::chrono::steady_clock::now().time_since_epoch().count() / 1e9) > deadline) break;
        for (const std::wstring& parent : common_parents) {
            std::wstring root = parent.empty() ? drive : JoinPath(drive, parent);
            for (const wchar_t* name : kDirectoryNames) {
                ++probes;
                if (probes > 120) break;
                std::wstring candidate = JoinPath(root, name);
                if (IsDirectory(candidate)) collected.push_back({candidate, L"盘符扫描（" + drive + L"）"});
            }
            if (probes > 120) break;
        }
        if (deep) {
            std::vector<std::wstring> entries;
            EnumerateShallow(drive, 200, 3, deadline, entries);
            for (const std::wstring& entry : entries) {
                size_t slash = entry.find_last_of(L"\\/");
                std::wstring name = slash == std::wstring::npos ? entry : entry.substr(slash + 1);
                for (const wchar_t* candidate : kDirectoryNames) {
                    if (IEquals(name, candidate)) {
                        collected.push_back({entry, L"深度扫描（" + drive + L"）"});
                        break;
                    }
                }
            }
        }
    }
    for (const std::wstring& extra : extra_paths) {
        if (!Trim(extra).empty()) collected.push_back({Trim(extra), L"用户指定的额外位置"});
    }

    std::map<std::wstring, GameDirCandidate> merged;
    for (const auto& [path, source] : collected) {
        std::wstring key = NormalizePath(path);
        if (key.empty()) continue;
        auto it = merged.find(key);
        if (it == merged.end()) {
            GameDirCandidate candidate;
            candidate.path = AbsolutePath(path);
            auto [score, features] = ScoreGameDirectory(path);
            candidate.score = score;
            candidate.features = features;
            candidate.sources.push_back(source);
            merged.emplace(key, std::move(candidate));
        } else {
            if (std::find(it->second.sources.begin(), it->second.sources.end(), source) == it->second.sources.end()) {
                it->second.sources.push_back(source);
            }
        }
    }

    for (auto& [key, candidate] : merged) result.candidates.push_back(candidate);
    std::sort(result.candidates.begin(), result.candidates.end(),
              [](const GameDirCandidate& a, const GameDirCandidate& b) {
                  if (a.score != b.score) return a.score > b.score;
                  return ToLower(a.path) < ToLower(b.path);
              });
    result.searched_roots = libraries;
    result.elapsed_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();

    size_t valid = 0;
    for (const GameDirCandidate& candidate : result.candidates) {
        if (candidate.valid()) ++valid;
    }
    LogFormat(LogLevel::Info, L"目录检测完成：候选 %zu 个，其中有效 %zu 个，用时 %.2f 秒",
              result.candidates.size(), valid, result.elapsed_seconds);
    for (size_t i = 0; i < result.candidates.size() && i < 10; ++i) {
        const GameDirCandidate& candidate = result.candidates[i];
        LogFormat(LogLevel::Info, L"  候选[%ls] %ls（评分 %d，来源：%ls）",
                  candidate.valid() ? L"通过" : L"未通过", candidate.path.c_str(), candidate.score,
                  Join(candidate.sources, L"、").c_str());
    }
    return result;
}

std::pair<std::wstring, DetectionResult> FindGameDir(bool deep, double time_budget) {
    DetectionResult result = DetectInstallations(deep, time_budget);
    const GameDirCandidate* best = result.best();
    return {best ? best->path : std::wstring(), result};
}

std::wstring ExplainNotFound(const DetectionResult& result) {
    std::wstring text = L"没有自动找到 War Thunder 的安装目录。";
    if (!result.candidates.empty()) {
        text += L"\n以下是找到但未通过校验的文件夹：";
        for (size_t i = 0; i < result.candidates.size() && i < 5; ++i) {
            text += L"\n  · " + result.candidates[i].path + L"（评分 " +
                    std::to_wstring(result.candidates[i].score) + L"）";
        }
    }
    text += L"\n请点击「更改目录」，手动选择 War Thunder 的游戏根目录。";
    text += L"\n提示：游戏根目录里通常能看到 aces.exe 或 lang 文件夹。";
    return text;
}

// ===========================================================================
// 进程
// ===========================================================================
std::wstring ProcessInfo::display_name() const {
    if (!name.empty()) return name;
    if (!exe_path.empty()) return exe_path;
    return L"PID " + std::to_wstring(pid);
}

std::vector<ProcessInfo> ListProcesses() {
    std::vector<ProcessInfo> result;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return result;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (entry.th32ProcessID == 0 || entry.th32ProcessID == 4) continue;
            ProcessInfo info;
            info.pid = entry.th32ProcessID;
            info.name = entry.szExeFile;
            result.push_back(std::move(info));
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return result;
}

static std::wstring ProcessExecutablePath(uint32_t pid) {
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!handle) return std::wstring();
    wchar_t buffer[1024];
    DWORD size = 1024;
    std::wstring path;
    if (QueryFullProcessImageNameW(handle, 0, buffer, &size)) path.assign(buffer, size);
    CloseHandle(handle);
    return path;
}

static bool NameMatches(const std::wstring& name, bool core_only) {
    std::wstring lowered = ToLower(Trim(name));
    auto strip_exe = [](std::wstring text) {
        if (text.size() > 4 && EndsWithI(text, L".exe")) text.resize(text.size() - 4);
        return text;
    };
    std::wstring stem = strip_exe(lowered);
    if (core_only) return stem == L"aces" || stem == L"aces64";
    return stem == L"aces" || stem == L"aces64" || stem == L"launcher" || stem == L"warthunder";
}

std::vector<ProcessInfo> FindGameProcesses(bool core_only, bool with_paths) {
    std::vector<ProcessInfo> found;
    for (const ProcessInfo& process : ListProcesses()) {
        if (!NameMatches(process.name, core_only)) continue;
        ProcessInfo info = process;
        if (with_paths) info.exe_path = ProcessExecutablePath(process.pid);
        found.push_back(std::move(info));
    }
    return found;
}

bool IsGameRunning(bool core_only) { return !FindGameProcesses(core_only).empty(); }

std::wstring DescribeRunning(const std::vector<ProcessInfo>& processes) {
    if (processes.empty()) return L"未检测到 War Thunder 进程";
    std::vector<std::wstring> names;
    for (const ProcessInfo& process : processes) names.push_back(process.display_name());
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    std::wstring text = L"检测到 " + std::to_wstring(processes.size()) + L" 个相关进程：";
    for (size_t i = 0; i < names.size(); ++i) {
        if (i) text += L"、";
        text += names[i];
    }
    return text;
}

namespace {
struct EnumWindowsContext {
    std::set<uint32_t> pids;
    std::vector<HWND> windows;
};

BOOL CALLBACK EnumWindowsProc(HWND window, LPARAM param) {
    auto* context = reinterpret_cast<EnumWindowsContext*>(param);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (context->pids.count(pid)) context->windows.push_back(window);
    return TRUE;
}
}  // namespace

std::pair<int, std::wstring> RequestClose(const std::vector<ProcessInfo>& processes) {
    if (processes.empty()) return {0, L"没有需要关闭的进程。"};
    EnumWindowsContext context;
    for (const ProcessInfo& process : processes) context.pids.insert(process.pid);
    EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(&context));
    if (context.windows.empty()) {
        LogFormat(LogLevel::Info, L"未找到可发送关闭请求的窗口，进程：%ls", DescribeRunning(processes).c_str());
        return {0,
                L"没有找到 War Thunder 的窗口（它可能正在启动或已最小化到后台），无法代为请求退出，请手动关闭游戏。"};
    }
    int sent = 0;
    for (HWND window : context.windows) {
        if (PostMessageW(window, WM_CLOSE, 0, 0)) ++sent;
    }
    LogFormat(LogLevel::Info, L"已发送 WM_CLOSE 关闭请求：窗口数 %d，进程 %ls", sent,
              DescribeRunning(processes).c_str());
    return {sent, L"已向 " + std::to_wstring(sent) + L" 个游戏窗口发送关闭请求，正在等待游戏退出…"};
}

bool WaitForExit(double timeout_seconds, bool core_only, const std::function<void(double)>& progress,
                 const std::function<bool()>& cancelled, std::wstring& message) {
    auto started = std::chrono::steady_clock::now();
    double last_report = -1.0;
    for (;;) {
        if (cancelled && cancelled()) {
            message = L"等待已取消。";
            return false;
        }
        if (FindGameProcesses(core_only).empty()) {
            double waited =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            wchar_t buffer[128];
            swprintf(buffer, 128, L"游戏已退出（等待 %.0f 秒）。", waited);
            message = buffer;
            LogMessage(LogLevel::Info, message);
            return true;
        }
        double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        if (waited >= timeout_seconds) {
            message = L"等待 " + std::to_wstring((int)timeout_seconds) +
                      L" 秒后游戏仍在运行，未做任何修改。请手动关闭游戏后重新运行本程序。";
            LogMessage(LogLevel::Warning, message);
            return false;
        }
        if (progress && waited - last_report >= 1.0) {
            last_report = waited;
            progress(waited);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
}

bool CloseGameAndWait(double timeout_seconds, const std::function<void(double)>& progress,
                      const std::function<bool()>& cancelled, std::wstring& message) {
    std::vector<ProcessInfo> processes = FindGameProcesses();
    if (processes.empty()) {
        message = L"未检测到 War Thunder 进程，无需关闭。";
        return true;
    }
    LogFormat(LogLevel::Info, L"准备关闭游戏：%ls", DescribeRunning(processes).c_str());
    auto [sent, request_message] = RequestClose(processes);
    if (sent == 0) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        if (FindGameProcesses().empty()) {
            message = L"游戏已退出。";
            return true;
        }
        message = request_message;
        return false;
    }
    return WaitForExit(timeout_seconds, false, progress, cancelled, message);
}

// ===========================================================================
// 其它
// ===========================================================================
std::wstring UnsafeLocationWarning() {
    std::wstring exe = ToLower(ExePath());
    std::replace(exe.begin(), exe.end(), L'/', L'\\');
    static const wchar_t* kUnsafeParts[] = {
        L"\\downloads\\", L"\\download\\", L"\\desktop\\", L"\\temp\\", L"\\tmp\\",
        L"\\appdata\\local\\temp\\", L"\\onedrive\\", L"\\迅雷下载\\", L"\\下载\\", L"\\桌面\\"};
    for (const wchar_t* part : kUnsafeParts) {
        if (exe.find(part) != std::wstring::npos) {
            std::wstring folder = ExeDir();
            return L"本程序当前位于「" + folder +
                   L"」，这个位置容易被系统或清理工具删除/移动。建议把它移动到一个固定的文件夹（例如 D:\\Tools\\），"
                   L"移动后手动运行一次，程序会自动把开机自启指向新位置。";
        }
    }
    return std::wstring();
}

struct OsVersionInfo {
    ULONG dwOSVersionInfoSize;
    ULONG dwMajorVersion;
    ULONG dwMinorVersion;
    ULONG dwBuildNumber;
    ULONG dwPlatformId;
    WCHAR szCSDVersion[128];
};

bool IsConfigDirWritable() {
    std::wstring dir = AppDataDir();
    EnsureDir(dir);
    std::wstring probe = JoinPath(dir, L".wtu-write-test-" + std::to_wstring(GetCurrentProcessId()));
    HANDLE handle = CreateFileW(LongPath(probe).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    CloseHandle(handle);
    DeleteFileW(LongPath(probe).c_str());
    return true;
}

std::wstring FormatWindowsVersion() {
    using RtlGetVersionPtr = LONG(WINAPI*)(OsVersionInfo*);
    std::wstring text = L"Windows";
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll) {
        auto get_version = reinterpret_cast<RtlGetVersionPtr>(GetProcAddress(ntdll, "RtlGetVersion"));
        if (get_version) {
            OsVersionInfo info{};
            info.dwOSVersionInfoSize = sizeof(info);
            if (get_version(&info) == 0) {
                wchar_t buffer[128];
                swprintf(buffer, 128, L"Windows %lu.%lu.%lu", info.dwMajorVersion, info.dwMinorVersion,
                         info.dwBuildNumber);
                text = buffer;
            }
        }
    }
    SYSTEM_INFO system_info{};
    GetNativeSystemInfo(&system_info);
    text += system_info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ? L" x64" : L"";
    return text;
}

std::wstring ExpandHomePath(const std::wstring& path) {
    std::wstring raw = path;
    if (raw.rfind(L"~", 0) == 0) {
        std::wstring profile = GetEnv(L"USERPROFILE");
        if (!profile.empty()) raw = profile + raw.substr(1);
    }
    DWORD needed = ExpandEnvironmentStringsW(raw.c_str(), nullptr, 0);
    if (needed > 1) {
        std::wstring expanded(needed, L'\0');
        DWORD written = ExpandEnvironmentStringsW(raw.c_str(), expanded.data(), needed);
        if (written > 0 && written <= needed) {
            expanded.resize(written - 1);
            return expanded;
        }
    }
    return raw;
}

bool InstanceLock::Acquire(double wait_seconds) {
    if (acquired_) return true;
    mutex_ = CreateMutexW(nullptr, TRUE, L"Local\\WTCNUP.SingleInstance");
    if (!mutex_) return false;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        DWORD wait = wait_seconds <= 0 ? 0 : (DWORD)(wait_seconds * 1000);
        DWORD result = WaitForSingleObject(mutex_, wait);
        if (result == WAIT_OBJECT_0) {
            acquired_ = true;
            return true;
        }
        CloseHandle(mutex_);
        mutex_ = nullptr;
        return false;
    }
    acquired_ = true;
    return true;
}

void InstanceLock::Release() {
    if (mutex_) {
        if (acquired_) ReleaseMutex(mutex_);
        CloseHandle(mutex_);
        mutex_ = nullptr;
    }
    acquired_ = false;
}

}  // namespace wtu
