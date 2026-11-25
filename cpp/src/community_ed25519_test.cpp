#include "community_ed25519.h"

#include <iostream>
#include <string>

namespace {
int Fail(const std::string& message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}
}  // namespace

int main() {
    using namespace wtu::crypto;
    const std::string seed_hex = "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60";
    const std::string public_hex = "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a";
    const std::string signature_hex =
        "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
        "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b";
    std::string seed, expected_public, expected_signature;
    if (!Ed25519FromHex(seed_hex, &seed) || !Ed25519FromHex(public_hex, &expected_public) ||
        !Ed25519FromHex(signature_hex, &expected_signature)) {
        return Fail("hex decode");
    }
    Ed25519KeyPair keys;
    if (!Ed25519KeyPairFromSeed(seed, &keys)) return Fail("keypair");
    if (Ed25519Hex(keys.public_key) != public_hex) return Fail("public key vector");
    std::string signature;
    if (!Ed25519Sign("", keys.secret_key, &signature)) return Fail("sign");
    if (Ed25519Hex(signature) != signature_hex) return Fail("signature vector");
    if (!Ed25519Verify("", signature, keys.public_key)) return Fail("verify");
    std::string tampered = signature;
    tampered[0] ^= 1;
    if (Ed25519Verify("", tampered, keys.public_key)) return Fail("tampered signature accepted");
    if (!Ed25519Sign("hello", keys.secret_key, &signature)) return Fail("sign message");
    if (!Ed25519Verify("hello", signature, keys.public_key)) return Fail("verify message");
    if (Ed25519Verify("hello!", signature, keys.public_key)) return Fail("wrong message accepted");
    std::cout << "PASS ed25519 RFC8032 vector\n";
    std::cout << "PASS ed25519 signature/verify/tamper\n";
    return 0;
}
