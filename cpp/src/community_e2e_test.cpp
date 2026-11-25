#include "community_install_plan.h"
#include "update.h"
#include "zip.h"

#include <winsock2.h>

#include <iostream>
#include <thread>
#include <vector>

using namespace wtu;

namespace {
class LoopbackServer {
public:
    explicit LoopbackServer(std::vector<uint8_t> payload) : payload_(std::move(payload)) {
        WSAStartup(MAKEWORD(2, 2), &wsa_);
        listen_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listen_ == INVALID_SOCKET) throw MakeError(L"socket failed", "TEST");
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        int len = sizeof(addr);
        if (bind(listen_, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR ||
            listen(listen_, 1) == SOCKET_ERROR ||
            getsockname(listen_, (sockaddr*)&addr, &len) == SOCKET_ERROR) {
            closesocket(listen_);
            throw MakeError(L"bind failed", "TEST");
        }
        port_ = ntohs(addr.sin_port);
        thread_ = std::thread([this] { Serve(); });
    }
    ~LoopbackServer() {
        if (thread_.joinable()) thread_.join();
        closesocket(listen_);
        WSACleanup();
    }
    int port() const { return port_; }
private:
    void Serve() {
        SOCKET client = accept(listen_, nullptr, nullptr);
        if (client == INVALID_SOCKET) return;
        char buffer[2048];
        recv(client, buffer, sizeof(buffer), 0);
        std::string head = "HTTP/1.1 200 OK\r\nContent-Type: application/zip\r\nContent-Length: " +
                           std::to_string(payload_.size()) + "\r\nConnection: close\r\n\r\n";
        SendAll(client, head.data(), head.size());
        SendAll(client, (const char*)payload_.data(), payload_.size());
        closesocket(client);
    }
    static void SendAll(SOCKET s, const char* data, size_t size) {
        size_t sent = 0;
        while (sent < size) {
            int n = send(s, data + sent, (int)(size - sent), 0);
            if (n <= 0) return;
            sent += (size_t)n;
        }
    }
    std::vector<uint8_t> payload_;
    WSADATA wsa_{};
    SOCKET listen_ = INVALID_SOCKET;
    int port_ = 0;
    std::thread thread_;
};

int Fail(const char* message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return Fail("usage: index_dir sample.zip");
    std::vector<uint8_t> payload;
    if (!ReadFileBytes(argv[2], payload)) return Fail("read sample");
    const std::string sha = Sha256Hex(payload.data(), payload.size());
    const std::wstring root = JoinPath(TempRoot(), L"community-e2e-" +
                                                           std::to_wstring(GetCurrentProcessId()));
    RemoveTree(root);
    EnsureDir(root);
    try {
        const CommunityIndex index = CommunityIndex::Load(argv[1]);
        std::wstring error;
        auto candidate = CommunityIndexAdapter::ResolveInstall(
            index, L"alice", L"alpha", L"stable", L"1.0", {}, &error);
        if (candidate.version.release_tag.empty()) return Fail("resolve candidate");
        candidate.version.asset_sha256 = sha;
        candidate.version.asset_size = payload.size();
        CommunityInstallPlan plan;
        if (!CommunityInstallPlanner::Build(candidate, plan, &error)) return Fail("plan");

        LoopbackServer server(payload);
        Asset asset;
        asset.name = L"install_sample.zip";
        asset.size = (int64_t)payload.size();
        asset.download_url = L"http://127.0.0.1:" + std::to_wstring(server.port()) + L"/asset.zip";
        asset.digest = L"sha256:" + Utf8ToWide(sha);
        GitHubProvider provider(ProxyMode::Direct, L"", 30, 10, 30, 0, L"", L"", L"");
        const std::wstring zip = JoinPath(root, L"asset.zip");
        DownloadResult downloaded = provider.Download(asset, zip, {}, {}, [] { return false; });
        if (downloaded.sha256 != sha) return Fail("download hash");
        if (!CommunityInstallPlanner::VerifyPackage(plan, zip, &error)) return Fail("plan verify");

        ExtractReport extracted = ExtractZip(zip, JoinPath(root, L"extract"),
                                             L"p2.16-test", L"install_sample.zip");
        const std::wstring source = JoinPath(extracted.root, L"files");
        const std::wstring game = JoinPath(root, L"game");
        EnsureDir(game);
        ProtectedPathPolicy policy({});
        InstallReport installed = InstallFiles(game, source, L"p2.16-test", L"alice",
                                               L"Alice", policy, false, nullptr);
        if (!installed.ok()) return Fail("install");
        std::vector<uint8_t> installed_bytes;
        if (!ReadFileBytes(JoinPath(game, L"example.csv"), installed_bytes) ||
            installed_bytes.size() != 26) return Fail("installed file");
    } catch (const Error& e) {
        std::cerr << "ERROR=" << e.code << " " << WideToUtf8(e.message) << "\n";
        RemoveTree(root);
        return 1;
    }
    RemoveTree(root);
    std::cout << "PASS community e2e\n";
    return 0;
}
