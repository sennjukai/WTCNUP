// 本地 Mock 专用：不读取配置或 Windows Credential Manager，绝不连接非回环地址。
#include "community.h"
#include <iostream>

int wmain(int argc, wchar_t** argv) {
    if (argc == 2 && std::wstring(argv[1]) == L"--validate-origins") {
        for (const std::wstring& input : {L"https://api.github.com.evil.test", L"https://api.github.com@evil.test",
                                         L"http://localhost.evil.test", L"http://127.0.0.1.evil.test",
                                         L"http://localhost:1234@evil.test", L"http://localhost:65536"}) {
            wtu::CommunityConfig config;
            config.api_base = input;
            config.Validate();
            if (config.api_base != L"https://api.github.com") return 1;
        }
        for (const std::wstring& input : {L"https://api.github.com", L"http://localhost:1234", L"http://127.0.0.1:8080"}) {
            wtu::CommunityConfig config;
            config.api_base = input;
            config.Validate();
            if (config.api_base != input) return 1;
        }
        wtu::CommunityConfig oauth;
        oauth.oauth_base = L"https://github.com.evil.test";
        oauth.Validate();
        if (oauth.oauth_base != L"https://github.com") return 1;
        std::cout << "PASS origin allowlist\n";
        return 0;
    }
    if (argc != 3) return 2;
    std::wstring port = argv[1];
    if (port.empty() || port.find_first_not_of(L"0123456789") != std::wstring::npos) return 2;
    wtu::CommunityConfig config;
    config.oauth_client_id = L"mock-client";
    config.submissions_repo = L"upstream/repo";
    config.api_base = L"http://127.0.0.1:" + port;
    config.oauth_base = L"http://127.0.0.1:" + port;
    config.proxy = L"none";
    config.request_delay_ms = 0;
    config.retry_count = 0;
    config.EnsureDefaults();
    wtu::SubmissionMetadata meta;
    meta.author_name = L"mock-author";
    meta.work_name = L"mock-work";
    meta.game_version = L"1";
    meta.translation_version = L"1";
    try {
        wtu::CommunityClient client(config, L"mock-token-never-real");
        wtu::SubmissionResult result = client.SubmitFolder(argv[2], meta, {}, {}, [] { return false; });
        std::cout << "PR=" << result.pr_number << " ID_SKIPPED=" << result.id_update_skipped << "\n";
        for (const auto& warning : result.warnings) std::cout << "WARNING=" << wtu::WideToUtf8(warning) << "\n";
        return 0;
    } catch (const wtu::Error& error) {
        std::cout << "ERROR=" << error.code << "\n";
        return 1;
    }
}
