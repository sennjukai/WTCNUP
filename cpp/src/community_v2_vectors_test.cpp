#include "community_submission_v2.h"

#include "common.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

using namespace wtu;
using namespace wtu::v2;

namespace {

int Fail(const std::string& message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return Fail("usage: vectors.json");
    std::ifstream file(std::filesystem::path(argv[1]), std::ios::binary);
    if (!file) return Fail("cannot read vectors");
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::string parse_error;
    Json root = Json::parse(text, &parse_error);
    if (!parse_error.empty() || !root.is_object()) return Fail("invalid vectors JSON");
    const Json* vectors = root.find("vectors");
    if (!vectors || !vectors->is_array()) return Fail("missing vectors array");

    int checks = 0;
    for (const Json& item : vectors->items()) {
        const Json* name = item.find("name");
        const Json* a = item.find("a");
        const Json* b = item.find("b");
        const Json* a_safe = item.find("a_safe");
        const Json* b_safe = item.find("b_safe");
        const Json* collision = item.find("collision");
        if (!name || !a || !a_safe || !b_safe) return Fail("invalid vector entry");
        const std::string label = name->as_string();
        SubmissionV2Error error;
        const bool got_a = ValidatePathV2(a->as_string(), &error);
        if (got_a != a_safe->as_bool()) return Fail("a safety mismatch: " + label);
        ++checks;
        if (b && !b->is_null()) {
            const bool got_b = ValidatePathV2(b->as_string(), &error);
            if (got_b != b_safe->as_bool()) return Fail("b safety mismatch: " + label);
            ++checks;
        }
        if (collision && !collision->is_null() && a_safe->as_bool() && b_safe->as_bool() &&
            b && !b->is_null()) {
            const bool got = PathCollisionKeyV2(a->as_string()) == PathCollisionKeyV2(b->as_string());
            if (got != collision->as_bool()) return Fail("collision mismatch: " + label);
            ++checks;
        }
    }
    std::cout << "PASS shared v2 path vectors checks=" << checks << "\n";
    return 0;
}
