#include "community_index_signer.h"

#include "community_ed25519.h"

#include <iostream>
#include <string>

int main() {
    using namespace wtu;
    using namespace wtu::publisher;
    std::string seed, public_key;
    if (!crypto::Ed25519FromHex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", &seed)) {
        return 1;
    }
    crypto::Ed25519KeyPair keys;
    if (!crypto::Ed25519KeyPairFromSeed(seed, &keys)) return 1;
    public_key = keys.public_key;
    const std::string index = "{\"schema_version\":1,\"index_version\":1,\"authors\":[]}";
    IndexSignature signature;
    std::string error;
    if (!SignCommunityIndex(index, keys.secret_key, "test-key-1", &signature, &error)) {
        std::cerr << "FAIL sign " << error << "\n";
        return 1;
    }
    if (!VerifyCommunityIndexSignature(index, signature, public_key, &error)) {
        std::cerr << "FAIL verify " << error << "\n";
        return 1;
    }
    IndexSignature parsed;
    if (!ParseIndexSignature(SerializeIndexSignature(signature), &parsed, &error) ||
        parsed.signature_hex != signature.signature_hex) {
        return 1;
    }
    if (VerifyCommunityIndexSignature(index + " ", signature, public_key, &error)) {
        std::cerr << "FAIL tampered index accepted\n";
        return 1;
    }
    std::cout << "PASS index sign/verify/parse/tamper\n";
    return 0;
}
