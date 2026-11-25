#include "community_index_adapter.h"

#include <iostream>
#include <map>

using namespace wtu;

namespace {
std::wstring W(const Json& obj, const char* key) {
    const Json* value = obj.find(key);
    return value && value->is_string() ? value->as_wstring() : std::wstring();
}
bool B(const Json& obj, const char* key) {
    const Json* value = obj.find(key);
    return value && value->is_bool() && value->as_bool();
}
int Fail(const std::string& message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return Fail("usage: fixture index vectors.json");
    std::string text;
    if (!ReadFileUtf8(argv[2], text)) return Fail("read vectors");
    std::string parse_error;
    Json vectors = Json::parse(text, &parse_error);
    if (!parse_error.empty() || !vectors.is_object()) return Fail("parse vectors");
    const Json* cases = vectors.find("cases");
    if (!cases || !cases->is_array()) return Fail("cases array");

    try {
        const CommunityIndex index = CommunityIndex::Load(argv[1]);
        for (const Json& c : cases->items()) {
            std::map<std::wstring, std::wstring> installed;
            const std::wstring installed_key = W(c, "installed_key");
            if (!installed_key.empty()) installed[installed_key] = W(c, "installed_version");
            std::wstring error;
            auto got = CommunityIndexAdapter::ResolveInstall(
                index, W(c, "author"), W(c, "project"), W(c, "channel"),
                W(c, "version"), installed, &error);
            const bool found = !got.version.release_tag.empty();
            if (found != B(c, "expect_found")) return Fail("found mismatch: " + WideToUtf8(W(c, "name")));
            if (!found) continue;
            if (got.version.release_tag != W(c, "expect_release")) return Fail("release mismatch");
            if (got.installed_key != W(c, "expect_key")) return Fail("key mismatch");
            if (got.needs_install != B(c, "expect_needs")) return Fail("needs mismatch");
        }
    } catch (const Error& e) {
        return Fail("ERROR=" + e.code + " " + WideToUtf8(e.message));
    }
    std::cout << "PASS shared index vectors\n";
    return 0;
}
