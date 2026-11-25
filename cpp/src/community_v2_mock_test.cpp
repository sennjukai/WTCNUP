// Loopback-only GitHub API mock for the v2 submission path.
// No credentials or external network; token is a dummy value.
#include "community.h"

#include <iostream>
#include <string>

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 2;
    const std::wstring port = argv[1];
    if (port.empty() || port.find_first_not_of(L"0123456789") != std::wstring::npos) return 2;
    wtu::CommunityConfig config;
    config.oauth_client_id = L"mock-v2-client";
    config.submissions_repo = L"upstream/repo";
    config.api_base = L"http://127.0.0.1:" + port;
    config.oauth_base = L"http://127.0.0.1:" + port;
    config.proxy = L"none";
    config.request_delay_ms = 0;
    config.retry_count = 0;
    config.EnsureDefaults();

    wtu::v2::SubmissionMetadataV2 metadata;
    metadata.author_name = "Mock Author";
    metadata.github_user = "mockuser";
    metadata.project_name = "Mock Project";
    metadata.game_version = "2.61.0.12";
    metadata.translation_version = "1.0.0";
    metadata.channel = "stable";
    metadata.changelog = "";
    metadata.created_at = "2026-11-23T00:00:00Z";
    metadata.submission_uid = "550e8400-e29b-41d4-a716-446655440000";
    try {
        wtu::CommunityClient client(config, L"mock-v2-token-never-real");
        wtu::SubmissionV2SubmitResult result =
            client.SubmitFolderV2(argv[2], metadata, {}, {}, [] { return false; });
        std::cout << "PR=" << result.pr_number << " UID=" << wtu::WideToUtf8(result.submission_uid)
                  << " FILES=" << result.uploaded_files << " BYTES=" << result.uploaded_bytes << "\n";
        return 0;
    } catch (const wtu::Error& error) {
        std::cout << "ERROR=" << error.code << " " << wtu::WideToUtf8(error.message) << "\n";
        return 1;
    }
}
