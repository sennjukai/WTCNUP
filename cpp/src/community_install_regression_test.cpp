#include "update.h"
#include "zip.h"

#include <iostream>

using namespace wtu;

namespace {
int Fail(const char* message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return Fail("usage: sample.zip");
    const std::wstring root = JoinPath(TempRoot(), L"community-install-regression-" +
                                                           std::to_wstring(GetCurrentProcessId()));
    RemoveTree(root);
    EnsureDir(root);
    try {
        const std::wstring zip = argv[1];
        const std::wstring expected_sha = L"a0261f204267fd2e588dc6b3942374187749f3fd31870607bea04e8e910e4f59";
        VerifyReport verified = VerifyZip(zip, 942, WideToUtf8(expected_sha));
        if (!verified.ok || !verified.size_checked || !verified.hash_checked) return Fail("verify sample");

        ExtractReport extracted = ExtractZip(zip, JoinPath(root, L"extract"),
                                             L"p2.14-test", L"install_sample.zip");
        const std::wstring source = JoinPath(extracted.root, L"files");
        if (!IsDirectory(source)) return Fail("install root missing");

        const std::wstring game = JoinPath(root, L"game");
        EnsureDir(game);
        ProtectedPathPolicy policy({});
        InstallReport installed = InstallFiles(game, source, L"p2.14-test", L"alice",
                                               L"Alice", policy, false, nullptr);
        if (!installed.ok()) return Fail("install failed");
        if (!IsFile(JoinPath(game, L"example.csv"))) return Fail("installed file missing");

        std::vector<uint8_t> bytes;
        if (!ReadFileBytes(JoinPath(game, L"example.csv"), bytes) ||
            bytes.size() != 26) return Fail("installed content size");
    } catch (const Error& e) {
        std::cerr << "ERROR=" << e.code << " " << WideToUtf8(e.message) << "\n";
        RemoveTree(root);
        return 1;
    }
    RemoveTree(root);
    std::cout << "PASS community install regression\n";
    return 0;
}
