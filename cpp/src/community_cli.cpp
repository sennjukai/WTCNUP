// Phase 0 独立测试入口：不启动现有更新器，不接触更新/安装代码。
#include "community.h"

#include <windows.h>

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

using namespace wtu;

namespace {

void Out(const std::wstring& text) {
    std::wstring line = text + L"\n";
    HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (handle && GetConsoleMode(handle, &mode)) {
        DWORD written = 0;
        WriteConsoleW(handle, line.c_str(), (DWORD)line.size(), &written, nullptr);
    } else {
        std::string utf8 = WideToUtf8(line);
        DWORD written = 0;
        if (handle) WriteFile(handle, utf8.data(), (DWORD)utf8.size(), &written, nullptr);
    }
}

struct Options {
    bool init = false;
    bool login = false;
    bool logout = false;
    bool whoami = false;
    bool scan = false;
    bool dry_run = false;
    bool submit = false;
    bool v2_submit = false;
    bool repair = false;
    bool self_test = false;
    bool show_help = false;
    bool open_browser = true;
    int pr_filter = 0;
    std::wstring dir;
    std::wstring author;
    std::wstring work;
    std::wstring game_version;
    std::wstring translation_version;
    std::wstring notes;
    std::wstring project_id;
    std::wstring channel = L"stable";
    std::wstring client_id;
    std::wstring repo;
};

std::string NowUtc() {
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
#if defined(_WIN32)
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    char buffer[32]{};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return buffer;
}

void PrintHelp() {
    Out(L"WTCNUP Community Phase 0 测试工具");
    Out(L"");
    Out(L"用法：");
    Out(L"  WTCNUP-CommunityTest --init [--client-id <ID>] [--repo <owner/repo>]");
    Out(L"  WTCNUP-CommunityTest --login [--no-browser]");
    Out(L"  WTCNUP-CommunityTest --logout");
    Out(L"  WTCNUP-CommunityTest --whoami");
    Out(L"  WTCNUP-CommunityTest --scan --dir <文件夹>");
    Out(L"  WTCNUP-CommunityTest --dry-run --dir <文件夹> [投稿字段]");
    Out(L"  WTCNUP-CommunityTest --submit --dir <文件夹> [投稿字段]");
    Out(L"  WTCNUP-CommunityTest --v2-submit --dir <文件夹> [投稿字段] [--project-id <id>] [--channel stable|beta]");
    Out(L"  WTCNUP-CommunityTest --repair [--pr <PR编号>]");
    Out(L"  WTCNUP-CommunityTest --self-test");
    Out(L"");
    Out(L"投稿字段：--author --work --game-version --translation-version --notes");
    Out(L"配置文件：%APPDATA%\\WTCNUP\\community.json（不保存 Token）");
}

bool Parse(int argc, wchar_t** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if (arg == L"--init") options.init = true;
        else if (arg == L"--login") options.login = true;
        else if (arg == L"--logout") options.logout = true;
        else if (arg == L"--whoami") options.whoami = true;
        else if (arg == L"--scan") options.scan = true;
        else if (arg == L"--dry-run") options.dry_run = true;
        else if (arg == L"--submit") options.submit = true;
        else if (arg == L"--v2-submit") options.v2_submit = true;
        else if (arg == L"--repair") options.repair = true;
        else if (arg == L"--pr") {
            if (++i >= argc) return false;
            try {
                options.pr_filter = std::stoi(argv[i]);
            } catch (...) {
                return false;
            }
            if (options.pr_filter <= 0) return false;
        }
        else if (arg == L"--self-test") options.self_test = true;
        else if (arg == L"--no-browser") options.open_browser = false;
        else if (arg == L"--help" || arg == L"-h") options.show_help = true;
        else if (arg == L"--dir") {
            if (++i >= argc) return false;
            options.dir = argv[i];
        } else if (arg == L"--author") {
            if (++i >= argc) return false;
            options.author = argv[i];
        } else if (arg == L"--work") {
            if (++i >= argc) return false;
            options.work = argv[i];
        } else if (arg == L"--game-version") {
            if (++i >= argc) return false;
            options.game_version = argv[i];
        } else if (arg == L"--translation-version") {
            if (++i >= argc) return false;
            options.translation_version = argv[i];
        } else if (arg == L"--notes") {
            if (++i >= argc) return false;
            options.notes = argv[i];
        } else if (arg == L"--project-id") {
            if (++i >= argc) return false;
            options.project_id = argv[i];
        } else if (arg == L"--channel") {
            if (++i >= argc) return false;
            options.channel = argv[i];
        } else if (arg == L"--client-id") {
            if (++i >= argc) return false;
            options.client_id = argv[i];
        } else if (arg == L"--repo") {
            if (++i >= argc) return false;
            options.repo = argv[i];
        } else {
            Out(L"无法识别的参数：" + arg);
            return false;
        }
    }
    return true;
}

SubmissionMetadata MetadataFrom(const CommunityConfig& config, const Options& options) {
    SubmissionMetadata metadata;
    metadata.author_name = options.author.empty() ? config.author_name : options.author;
    metadata.work_name = options.work.empty() ? config.work_name : options.work;
    metadata.game_version = options.game_version.empty() ? config.game_version : options.game_version;
    metadata.translation_version =
        options.translation_version.empty() ? config.translation_version : options.translation_version;
    metadata.notes = options.notes.empty() ? config.notes : options.notes;
    return metadata;
}

int RunSelfTest() {
    std::wstring root = TempRoot() + L"\\community-selftest-" + std::to_wstring(GetCurrentProcessId());
    Out(L"自测目录：" + root);
    RemoveTree(root);
    std::error_code dir_error;
    std::filesystem::create_directories(std::filesystem::path(root), dir_error);
    if (dir_error) {
        Out(L"创建自测目录失败：" + Utf8ToWide(dir_error.message()));
        return 1;
    }
    std::filesystem::create_directories(std::filesystem::path(JoinPath(root, L"lang")), dir_error);
    std::filesystem::create_directories(std::filesystem::path(JoinPath(root, L"data")), dir_error);

    const std::string csv = "key,value\nhello,你好\n";
    WriteFileBytesAtomic(JoinPath(root, L"lang\\chinese.csv"), csv.data(), csv.size());

    CommunityConfig config;
    config.EnsureDefaults();
    int failures = 0;
    auto check = [&](bool condition, const std::wstring& label) {
        Out(std::wstring(condition ? L"[PASS] " : L"[FAIL] ") + label);
        if (!condition) ++failures;
    };

    ScanResult scan = ScanSubmissionFolder(root, config);
    check(scan.files.size() == 1, L"只扫描 .csv 文件");
    check(scan.files[0].relative_path == L"lang/chinese.csv", L"多级 CSV 路径保留");
    check(scan.total_size > 0, L"总大小计算正确");
    SubmissionMetadata meta;
    meta.author_name = L"test";
    meta.work_name = L"test work";
    meta.game_version = L"2.61.0.12";
    meta.translation_version = L"2.61.0.12_1";
    Json preview = BuildSubmissionJson(config, meta, scan, L"test-user", L"SUB-PENDING");
    const Json* preview_count = preview.find("file_count");
    const Json* preview_user = preview.find("github_user");
    check(preview_count && preview_count->as_int() == 1, L"submission.json file_count");
    check(preview_user && preview_user->as_wstring() == L"test-user", L"submission.json github_user");

    std::wstring reason;
    check(IsSafeSubmissionPath(L"lang/chinese.csv", reason), L"合法 CSV 相对路径通过");
    check(!IsSafeSubmissionPath(L"lang/chinese.loc", reason), L"拒绝 .loc");
    check(!IsSafeSubmissionPath(L"lang/chinese.txt", reason), L"拒绝 .txt");
    check(!IsSafeSubmissionPath(L"lang/chinese.CSV", reason), L"拒绝大写 .CSV");
    check(!IsSafeSubmissionPath(L"lang/chinese.csv.exe", reason), L"拒绝双扩展名 exe");
    check(!IsSafeSubmissionPath(L"lang/chinese.csv.txt", reason), L"拒绝双扩展名 txt");
    check(!IsSafeSubmissionPath(L"../evil.txt", reason), L"拒绝 .. 路径");
    check(!IsSafeSubmissionPath(L"/abs.txt", reason), L"拒绝绝对路径");
    check(!IsSafeSubmissionPath(L"lang/../../x.txt", reason), L"拒绝混合路径穿越");
    check(!IsSafeSubmissionPath(L"CON", reason), L"拒绝 Windows 保留名");
    check(!IsSafeSubmissionPath(L"a:b.txt", reason), L"拒绝冒号");
    check(!IsSafeSubmissionPath(L"lang//x.txt", reason), L"拒绝空路径段");
    check(IsSafeSubmissionPath(L"lang/config.blk", reason), L"合法 BLK 相对路径通过");
    check(!IsSafeSubmissionPath(L"lang/config.BLK", reason), L"拒绝大写 .BLK");
    check(!IsSafeSubmissionPath(L"lang/config.blk.exe", reason), L"拒绝 BLK 双扩展名");

    // 游戏 CSV 也允许分号分隔；列数不固定但同一文件内必须一致。
    const std::string semicolon_csv = "key;value\nhello;你好\n";
    WriteFileBytesAtomic(JoinPath(root, L"lang\\semicolon.csv"),
                         semicolon_csv.data(), semicolon_csv.size());
    ScanResult semicolon_scan = ScanSubmissionFolder(root, config);
    check(semicolon_scan.files.size() == 2, L"接受分号分隔 CSV");
    DeleteFileW(JoinPath(root, L"lang\\semicolon.csv").c_str());

    // 单列文本不是可接受的 CSV。
    const std::string one_column = "only one column\n";
    WriteFileBytesAtomic(JoinPath(root, L"data\\one-column.csv"),
                         one_column.data(), one_column.size());
    bool one_column_rejected = false;
    try {
        ScanSubmissionFolder(root, config);
    } catch (const Error& error) {
        one_column_rejected = error.code == "COMMUNITY_CSV";
    }
    check(one_column_rejected, L"单列 CSV 被拒绝");
    DeleteFileW(JoinPath(root, L"data\\one-column.csv").c_str());

    // BLK 是 UTF-8 文本，不要求 CSV 表格。
    const std::string blk = "localization{\n  en:t=\"English\"\n}\n";
    WriteFileBytesAtomic(JoinPath(root, L"lang\\localization.blk"), blk.data(), blk.size());
    ScanResult blk_scan = ScanSubmissionFolder(root, config);
    check(blk_scan.files.size() == 2, L"接受 .blk 文本");
    DeleteFileW(JoinPath(root, L"lang\\localization.blk").c_str());

    const unsigned char bad_blk[] = {0x01, 0x02, 0x03};
    WriteFileBytesAtomic(JoinPath(root, L"data\\bad.blk"), bad_blk, sizeof(bad_blk));
    bool blk_rejected = false;
    try {
        ScanSubmissionFolder(root, config);
    } catch (const Error& error) {
        blk_rejected = error.code == "COMMUNITY_BLK";
    }
    check(blk_rejected, L"非法 BLK 内容被拒绝");
    DeleteFileW(JoinPath(root, L"data\\bad.blk").c_str());

    // 改名 ZIP：扩展名合法、内容为 PK，必须在读取内容时拒绝
    const unsigned char zip_magic[] = {0x50, 0x4B, 0x03, 0x04, 0x00};
    WriteFileBytesAtomic(JoinPath(root, L"data\\fake.csv"), zip_magic, sizeof(zip_magic));
    bool archive_rejected = false;
    try {
        ScanSubmissionFolder(root, config);
    } catch (const Error& error) {
        archive_rejected = error.code == "COMMUNITY_ARCHIVE";
    }
    check(archive_rejected, L"改名 ZIP 被文件魔数拒绝");
    DeleteFileW(JoinPath(root, L"data\\fake.csv").c_str());

    // 纯文本改名为 .csv 也必须被内容校验拒绝
    const std::string not_csv = "not csv\n";
    WriteFileBytesAtomic(JoinPath(root, L"data\\fake.csv"),
                         not_csv.data(), not_csv.size());
    bool csv_rejected = false;
    try {
        ScanSubmissionFolder(root, config);
    } catch (const Error& error) {
        csv_rejected = error.code == "COMMUNITY_CSV";
    }
    check(csv_rejected, L"非 CSV 内容被拒绝");

    RemoveTree(root);
    Out(failures == 0 ? L"自测通过" : L"自测失败项：" + std::to_wstring(failures));
    return failures == 0 ? 0 : 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Options options;
    if (!Parse(argc, argv, options)) {
        PrintHelp();
        return 2;
    }
    if (options.show_help || argc == 1) {
        PrintHelp();
        return 0;
    }
    if (options.self_test) {
        try {
            return RunSelfTest();
        } catch (const Error& error) {
            Out(L"自测异常：" + error.full_text());
            return 1;
        }
    }

    try {
        CommunityConfig config = LoadCommunityConfig(true);
        auto notes = config.Validate();
        for (const std::wstring& note : notes) Out(L"配置修正：" + note);

        if (options.init || !options.client_id.empty() || !options.repo.empty()) {
            if (!options.client_id.empty()) config.oauth_client_id = Trim(options.client_id);
            if (!options.repo.empty()) config.submissions_repo = Trim(options.repo);
            SaveCommunityConfig(config);
            Out(L"已写入配置：" + CommunityConfigPath());
            Out(L"请确认 oauth_client_id 与 submissions_repo 已填写。");
            if (!options.login && !options.whoami && !options.scan && !options.dry_run &&
                !options.submit && !options.v2_submit && !options.repair && !options.logout) {
                return 0;
            }
        }

        if (options.logout) {
            DeleteCommunityToken();
            Out(L"已删除本地 GitHub 凭据。");
            return 0;
        }

        if (options.login) {
            DeviceFlow flow = StartDeviceFlow(config);
            Out(L"请在浏览器打开：" + flow.verification_uri);
            Out(L"用户码：" + Utf8ToWide(flow.user_code));
            Out(L"设备码有效期：" + std::to_wstring(flow.expires_in) + L" 秒");
            if (options.open_browser) OpenBrowserUrl(flow.verification_uri);
            DeviceLoginResult result = WaitForDeviceLogin(
                config, flow, [](const std::wstring& status) { Out(status); }, [] { return false; });
            StoreCommunityToken(result.token);
            Out(L"登录成功：" + result.user.login +
                (result.user.name.empty() ? L"" : L"（" + result.user.name + L"）"));
            Out(L"Token 已保存到 Windows Credential Manager（未写入配置文件/日志）。");
            return 0;
        }

        std::wstring token = LoadCommunityToken();
        if (options.whoami) {
            GitHubUser user = FetchCurrentUser(config, token);
            Out(L"GitHub 用户：" + user.login);
            if (!user.name.empty()) Out(L"显示名：" + user.name);
            return 0;
        }

        if (options.repair) {
            if (token.empty()) {
                Out(L"尚未登录 GitHub，请先运行 --login。");
                return 3;
            }
            CommunityClient client(config, token);
            std::vector<RepairOutcome> outcomes = client.RepairPendingSubmissions(
                options.pr_filter,
                [](const std::wstring& phase, int done, int total, const std::wstring& detail) {
                    Out(L"[" + phase + L"] " + std::to_wstring(done) + L"/" + std::to_wstring(total) +
                        (detail.empty() ? L"" : L"  " + detail));
                },
                [](const std::wstring& text) { Out(text); }, [] { return false; });
            if (outcomes.empty()) {
                Out(L"没有待修复的投稿记录。");
                return 0;
            }
            bool all_repaired = true;
            for (const RepairOutcome& outcome : outcomes) {
                Out((outcome.repaired ? L"[已修复] " : L"[未修复] ") +
                    (outcome.pr_number > 0 ? L"PR #" + std::to_wstring(outcome.pr_number) : L"无 PR 编号") +
                    (outcome.pr_url.empty() ? L"" : L"  " + outcome.pr_url));
                Out(L"  " + outcome.message);
                if (!outcome.repaired) all_repaired = false;
            }
            return all_repaired ? 0 : 1;
        }

        if (options.v2_submit) {
            if (token.empty()) {
                Out(L"尚未登录 GitHub，请先运行 --login。");
                return 3;
            }
            if (Trim(options.dir).empty()) {
                Out(L"缺少 --dir 参数。");
                return 2;
            }
            GitHubUser user = FetchCurrentUser(config, token);
            v2::SubmissionMetadataV2 metadata;
            metadata.author_name = WideToUtf8(options.author.empty() ? config.author_name : options.author);
            metadata.github_user = WideToUtf8(user.login);
            metadata.project_name = WideToUtf8(options.work.empty() ? config.work_name : options.work);
            metadata.game_version =
                WideToUtf8(options.game_version.empty() ? config.game_version : options.game_version);
            metadata.translation_version = WideToUtf8(
                options.translation_version.empty() ? config.translation_version : options.translation_version);
            metadata.channel = WideToUtf8(options.channel);
            metadata.changelog = WideToUtf8(options.notes.empty() ? config.notes : options.notes);
            metadata.created_at = NowUtc();
            if (!Trim(options.project_id).empty()) metadata.project_id = WideToUtf8(options.project_id);
            try {
                metadata.submission_uid = v2::GenerateSubmissionUidV4();
            } catch (const std::exception& error) {
                throw MakeError(L"无法生成投稿 UUID。", "COMMUNITY_V2_UID", L"", error.what());
            }
            CommunityClient client(config, token);
            SubmissionV2SubmitResult result = client.SubmitFolderV2(
                options.dir, metadata,
                [](const std::wstring& phase, int done, int total, const std::wstring& detail) {
                    Out(L"[" + phase + L"] " + std::to_wstring(done) + L"/" + std::to_wstring(total) +
                        (detail.empty() ? L"" : L"  " + detail));
                },
                [](const std::wstring& text) { Out(text); }, [] { return false; });
            Out(L"Schema v2 UID：" + result.submission_uid);
            Out(L"Pull Request：#" + std::to_wstring(result.pr_number));
            Out(L"PR 地址：" + result.pr_url);
            return 0;
        }

        if (options.scan || options.dry_run || options.submit) {
            if (Trim(options.dir).empty()) {
                Out(L"缺少 --dir 参数。");
                return 2;
            }
            ScanResult scan = ScanSubmissionFolder(options.dir, config);
            Out(L"文件数：" + std::to_wstring(scan.files.size()));
            Out(L"总大小：" + HumanSize(scan.total_size));
            for (const SubmissionFile& file : scan.files) {
                Out(L"  " + file.relative_path + L"  " + HumanSize(file.size) + L"  " + Utf8ToWide(file.sha256));
            }
            for (const std::wstring& warning : scan.warnings) Out(L"警告：" + warning);
            if (options.scan) return 0;

            SubmissionMetadata metadata = MetadataFrom(config, options);
            Json json = BuildSubmissionJson(config, metadata, scan, L"PENDING");
            if (options.dry_run) {
                Out(L"--- submission.json（预览，不联网） ---");
                Out(Utf8ToWide(json.dump(true)));
                return 0;
            }

            if (token.empty()) {
                Out(L"尚未登录 GitHub，请先运行 --login。");
                return 3;
            }
            CommunityClient client(config, token);
            SubmissionResult result = client.SubmitFolder(
                options.dir, metadata,
                [](const std::wstring& phase, int done, int total, const std::wstring& detail) {
                    Out(L"[" + phase + L"] " + std::to_wstring(done) + L"/" + std::to_wstring(total) +
                        (detail.empty() ? L"" : L"  " + detail));
                },
                [](const std::wstring& status) { Out(status); }, [] { return false; });
            Out(L"投稿编号：" + result.submission_id);
            Out(L"Pull Request：#" + std::to_wstring(result.pr_number));
            Out(L"PR 地址：" + result.pr_url);
            if (result.id_update_skipped) Out(L"警告：PR 已存在，但编号回填尚未完成或结果无法确认，请检查 PR。");
            for (const std::wstring& warning : result.warnings) Out(L"警告：" + warning);
            return 0;
        }

        Out(L"没有指定操作，使用 --help 查看用法。");
        return 2;
    } catch (const Error& error) {
        Out(error.full_text());
        return error.code == "USER_CANCELLED" || error.code == "COMMUNITY_CANCELLED" ? 3 : 1;
    }
}
