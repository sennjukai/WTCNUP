#include "update.h"
#include "zip.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <atomic>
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
        if (bind(listen_, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR ||
            listen(listen_, 1) == SOCKET_ERROR ||
            getsockname(listen_, (sockaddr*)&addr, &addr_len_) == SOCKET_ERROR) {
            closesocket(listen_);
            throw MakeError(L"bind/listen failed", "TEST");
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
    int addr_len_ = sizeof(sockaddr_in);
    std::thread thread_;
};

int Fail(const char* message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return Fail("usage: sample.zip");
    std::vector<uint8_t> payload;
    if (!ReadFileBytes(argv[1], payload)) return Fail("read sample");
    const std::string sha = Sha256Hex(payload.data(), payload.size());
    const std::wstring root = JoinPath(TempRoot(), L"community-download-test-" +
                                                           std::to_wstring(GetCurrentProcessId()));
    RemoveTree(root);
    EnsureDir(root);
    try {
        LoopbackServer server(payload);
        Asset asset;
        asset.name = L"install_sample.zip";
        asset.size = (int64_t)payload.size();
        asset.download_url = L"http://127.0.0.1:" + std::to_wstring(server.port()) + L"/asset.zip";
        asset.digest = L"sha256:" + Utf8ToWide(sha);
        GitHubProvider provider(ProxyMode::Direct, L"", 30, 10, 30, 0, L"", L"", L"");
        const std::wstring target = JoinPath(root, L"asset.zip");
        DownloadResult result = provider.Download(asset, target, {}, {}, [] { return false; });
        if (result.sha256 != sha || result.size != (int64_t)payload.size())
            return Fail("download digest/size");
        VerifyReport verified = VerifyZip(target, (int64_t)payload.size(), sha);
        if (!verified.ok || !verified.size_checked || !verified.hash_checked)
            return Fail("downloaded zip verify");

        LoopbackServer bad_server(payload);
        Asset bad = asset;
        bad.download_url = L"http://127.0.0.1:" + std::to_wstring(bad_server.port()) + L"/bad.zip";
        bad.digest = L"sha256:" + std::wstring(64, L'0');
        const std::wstring bad_target = JoinPath(root, L"bad.zip");
        bool rejected = false;
        try {
            provider.Download(bad, bad_target, {}, {}, [] { return false; });
        } catch (const Error&) {
            rejected = true;
        }
        if (!rejected) return Fail("bad digest accepted");
    } catch (const Error& e) {
        std::cerr << "ERROR=" << e.code << " " << WideToUtf8(e.message) << "\n";
        RemoveTree(root);
        return 1;
    }
    RemoveTree(root);
    std::cout << "PASS community download regression\n";
    return 0;
}
