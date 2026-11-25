#include "community_index.h"
#include "community_install_rollback.h"
#include "community_release_install.h"

#include <iostream>
#include <string>

int wmain(int argc, wchar_t** argv) {
    std::wstring index_path;
    std::wstring signature_path;
    std::wstring public_key_path;
    std::wstring tag;
    std::wstring install_dir;
    bool rollback = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--index" && i + 1 < argc) index_path = argv[++i];
        else if (arg == L"--sig" && i + 1 < argc) signature_path = argv[++i];
        else if (arg == L"--pub" && i + 1 < argc) public_key_path = argv[++i];
        else if (arg == L"--tag" && i + 1 < argc) tag = argv[++i];
        else if (arg == L"--install-dir" && i + 1 < argc) install_dir = argv[++i];
        else if (arg == L"--rollback") rollback = true;
    }
    if (index_path.empty() || signature_path.empty() || public_key_path.empty() || tag.empty()) {
        std::wcerr << L"usage: --index file --sig file --pub file --tag tag\n";
        return 2;
    }
    try {
        std::string public_key;
        if (!wtu::ReadFileUtf8(public_key_path, public_key)) {
            std::wcerr << L"cannot read public key\n";
            return 2;
        }
        while (!public_key.empty() &&
               (public_key.back() == '\r' || public_key.back() == '\n' || public_key.back() == ' ')) {
            public_key.pop_back();
        }
        wtu::CommunityIndex index = wtu::CommunityIndex::LoadSigned(index_path, signature_path, public_key);
        wtu::CommunityIndexVersion version;
        bool found = false;
        for (const auto& author : index.authors()) {
            for (const auto& project : author.projects) {
                for (const auto& candidate : project.versions) {
                    if (candidate.release_tag == tag) {
                        version = candidate;
                        found = true;
                    }
                }
            }
        }
        if (!found) {
            std::wcerr << L"tag not found in signed index\n";
            return 1;
        }
        wtu::CommunityDownloadOptions options;
        wtu::CommunityDownloadResult result;
        std::wstring error;
        wtu::CommunityReleaseDownloader downloader;
        if (!downloader.DownloadAndExtract(
                version, options,
                [](int64_t done, int64_t total, double) {
                    if (total > 0) std::wcout << L"\r" << (done * 100 / total) << L"%";
                },
                [](const std::wstring& text) { std::wcout << L"\n" << text; },
                [] { return false; }, result, &error)) {
            std::wcerr << L"\nFAIL " << error << L"\n";
            return 1;
        }
        std::cout << "\nPASS tag=" << wtu::WideToUtf8(tag)
                  << " files=" << result.extracted.file_count
                  << " size=" << version.asset_size
                  << " sha=" << version.asset_sha256 << "\n";
        if (!install_dir.empty()) {
            wtu::InstallReport report;
            const wtu::ProtectedPathPolicy policy({});
            std::wstring rollback_root;
            if (!wtu::InstallCommunityPackage(result, install_dir, L"sennjukai", L"sennjukai",
                                              policy, {}, &report, &error, &rollback_root)) {
                std::cerr << "FAIL install " << wtu::WideToUtf8(error) << "\n";
                result.workspace.Cleanup();
                return 1;
            }
            std::cout << "PASS install " << wtu::WideToUtf8(report.summary())
                      << " rollback=" << wtu::WideToUtf8(rollback_root) << "\n";
            if (rollback) {
                if (!wtu::RollbackCommunityInstall(rollback_root, &error)) {
                    std::cerr << "FAIL rollback " << wtu::WideToUtf8(error) << "\n";
                    result.workspace.Cleanup();
                    return 1;
                }
                std::cout << "PASS rollback\n";
            }
        }
        std::cout.flush();
        result.workspace.Cleanup();
        return 0;
    } catch (const wtu::Error& error) {
        std::wcerr << L"FAIL " << error.full_text() << L"\n";
        return 1;
    }
}
