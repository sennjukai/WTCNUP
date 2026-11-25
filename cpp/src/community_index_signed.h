#pragma once

#include "community_index_document.h"

#include <string>

namespace wtu::publisher {

// Client boundary: verifies the exact CommunityIndex.json bytes against the
// detached Ed25519 signature and trusted public key before parsing.
bool VerifyAndParseSignedIndex(const std::string& index_bytes,
                               const std::string& signature_json,
                               const std::string& public_key_hex,
                               CommunityIndexDocument* document,
                               std::string* error = nullptr);

bool VerifyAndParseSignedIndexFiles(const std::string& index_path,
                                    const std::string& signature_path,
                                    const std::string& public_key_hex,
                                    CommunityIndexDocument* document,
                                    std::string* error = nullptr);

}  // namespace wtu::publisher
