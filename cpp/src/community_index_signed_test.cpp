#include "community_index_signed.h"

#include "community_ed25519.h"
#include "community_index.h"
#include "community_index_signer.h"

#include <fstream>
#include <iostream>
#include <string>

int main() {
    using namespace wtu;
    using namespace wtu::publisher;
    std::string seed, other_seed;
    if (!crypto::Ed25519FromHex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", &seed) ||
        !crypto::Ed25519FromHex("4d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", &other_seed)) {
        return 1;
    }
    crypto::Ed25519KeyPair keys, other;
    if (!crypto::Ed25519KeyPairFromSeed(seed, &keys) ||
        !crypto::Ed25519KeyPairFromSeed(other_seed, &other)) return 1;
    const std::string index = "{\"schema_version\":1,\"index_version\":1,\"generated_at\":\"2026-11-24T00:00:00Z\",\"authors\":[]}";
    IndexSignature signature;
    std::string error;
    if (!SignCommunityIndex(index, keys.secret_key, "test-key", &signature, &error)) return 1;
    const std::string sig_text = SerializeIndexSignature(signature);
    CommunityIndexDocument parsed;
    if (!VerifyAndParseSignedIndex(index, sig_text, crypto::Ed25519Hex(keys.public_key), &parsed, &error)) {
        std::cerr << "FAIL verify " << error << "\n";
        return 1;
    }
    if (parsed.index_version != 1) return 1;
    if (VerifyAndParseSignedIndex(index + " ", sig_text, crypto::Ed25519Hex(keys.public_key), &parsed, &error)) {
        std::cerr << "FAIL tampered index accepted\n";
        return 1;
    }
    if (VerifyAndParseSignedIndex(index, sig_text, crypto::Ed25519Hex(other.public_key), &parsed, &error)) {
        std::cerr << "FAIL wrong key accepted\n";
        return 1;
    }
    const std::string index_path = "signed-index-test.json";
    const std::string sig_path = "signed-index-test.sig";
    std::ofstream(index_path, std::ios::binary).write(index.data(), (std::streamsize)index.size());
    std::ofstream(sig_path, std::ios::binary).write(sig_text.data(), (std::streamsize)sig_text.size());
    if (!VerifyAndParseSignedIndexFiles(index_path, sig_path, crypto::Ed25519Hex(keys.public_key),
                                        &parsed, &error)) {
        std::cerr << "FAIL file verify " << error << "\n";
        return 1;
    }
    const CommunityIndex loaded = CommunityIndex::LoadSigned(
        std::wstring(index_path.begin(), index_path.end()),
        std::wstring(sig_path.begin(), sig_path.end()), crypto::Ed25519Hex(keys.public_key));
    if (!loaded.authors().empty()) return 1;
    std::remove(index_path.c_str());
    std::remove(sig_path.c_str());
    std::cout << "PASS client signed-index verify/tamper/wrong-key/files/load\n";
    return 0;
}
