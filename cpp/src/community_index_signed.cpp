#include "community_index_signed.h"

#include "common.h"
#include "community_ed25519.h"
#include "community_index_signer.h"

namespace wtu::publisher {
namespace {
bool Fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}
}  // namespace

bool VerifyAndParseSignedIndex(const std::string& index_bytes,
                               const std::string& signature_json,
                               const std::string& public_key_hex,
                               CommunityIndexDocument* document,
                               std::string* error) {
    if (!document) return Fail(error, "index output is null");
    std::string public_key;
    if (!crypto::Ed25519FromHex(public_key_hex, &public_key) || public_key.size() != 32) {
        return Fail(error, "trusted public key is invalid");
    }
    IndexSignature signature;
    if (!ParseIndexSignature(signature_json, &signature, error)) return false;
    if (!VerifyCommunityIndexSignature(index_bytes, signature, public_key, error)) return false;
    if (!ParseCommunityIndexDocument(index_bytes, document, error)) return false;
    return true;
}

bool VerifyAndParseSignedIndexFiles(const std::string& index_path,
                                    const std::string& signature_path,
                                    const std::string& public_key_hex,
                                    CommunityIndexDocument* document,
                                    std::string* error) {
    std::string index;
    std::string signature;
    if (!ReadFileUtf8(Utf8ToWide(index_path), index)) return Fail(error, "cannot read index");
    if (!ReadFileUtf8(Utf8ToWide(signature_path), signature)) {
        return Fail(error, "cannot read index signature");
    }
    return VerifyAndParseSignedIndex(index, signature, public_key_hex, document, error);
}

}  // namespace wtu::publisher
