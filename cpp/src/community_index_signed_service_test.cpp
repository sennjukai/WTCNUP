#include "community_index_service.h"

#include "community_ed25519.h"
#include "community_index_signer.h"

#include <filesystem>
#include <iostream>
#include <map>
#include <string>

int main() {
    using namespace wtu;
    std::string seed;
    if (!crypto::Ed25519FromHex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", &seed)) return 1;
    crypto::Ed25519KeyPair keys;
    if (!crypto::Ed25519KeyPairFromSeed(seed, &keys)) return 1;
    const std::string index =
        "{\"schema_version\":1,\"index_version\":1,\"generated_at\":\"2026-11-24T00:00:00Z\",\"authors\":[]}";
    publisher::IndexSignature signature;
    std::string sign_error;
    if (!publisher::SignCommunityIndex(index, keys.secret_key, "test-key", &signature, &sign_error)) return 1;
    std::map<std::wstring, std::string> content = {
        {L"https://raw.githubusercontent.com/test/CommunityIndex.json", index},
        {L"https://raw.githubusercontent.com/test/CommunityIndex.sig",
         publisher::SerializeIndexSignature(signature)}};
    auto fetch = [&](const std::wstring& url) {
        HttpResponse response;
        response.status = 200;
        const auto it = content.find(url);
        if (it == content.end()) { response.status = 404; return response; }
        response.body.assign(it->second.begin(), it->second.end());
        return response;
    };
    const std::wstring cache = L"community-signed-service-test";
    std::error_code ec;
    std::filesystem::remove_all(cache, ec);
    CommunityIndexService service(L"https://raw.githubusercontent.com/test/", cache,
                                  {L"raw.githubusercontent.com"}, fetch, 900, 1,
                                  crypto::Ed25519Hex(keys.public_key));
    CommunityIndexSnapshot snapshot;
    std::wstring error;
    if (!service.Load(snapshot, &error)) {
        std::cerr << "FAIL signed service " << WideToUtf8(error) << "\n";
        return 1;
    }
    if (!snapshot.index.authors().empty()) return 1;
    if (snapshot.index.index_version() != 1) return 1;
    const std::string index0 =
        "{\"schema_version\":1,\"index_version\":0,\"generated_at\":\"2026-11-24T00:00:01Z\",\"authors\":[]}";
    publisher::IndexSignature signature0;
    if (!publisher::SignCommunityIndex(index0, keys.secret_key, "test-key", &signature0, &sign_error)) return 1;
    content[L"https://raw.githubusercontent.com/test/CommunityIndex.json"] = index0;
    content[L"https://raw.githubusercontent.com/test/CommunityIndex.sig"] =
        publisher::SerializeIndexSignature(signature0);
    if (!service.Refresh(snapshot, &error) || snapshot.index.index_version() != 1) {
        std::cerr << "FAIL rollback was not rejected\n";
        return 1;
    }
    const std::string index1b =
        "{\"schema_version\":1,\"index_version\":1,\"generated_at\":\"2026-11-24T00:00:02Z\",\"authors\":[]}";
    publisher::IndexSignature signature1b;
    if (!publisher::SignCommunityIndex(index1b, keys.secret_key, "test-key", &signature1b, &sign_error)) return 1;
    content[L"https://raw.githubusercontent.com/test/CommunityIndex.json"] = index1b;
    content[L"https://raw.githubusercontent.com/test/CommunityIndex.sig"] =
        publisher::SerializeIndexSignature(signature1b);
    if (!service.Refresh(snapshot, &error) || snapshot.index.index_version() != 1) {
        std::cerr << "FAIL equivocation was not rejected\n";
        return 1;
    }
    std::filesystem::remove_all(cache, ec);
    std::cout << "PASS signed index service load/rollback/equivocation\n";
    return 0;
}
