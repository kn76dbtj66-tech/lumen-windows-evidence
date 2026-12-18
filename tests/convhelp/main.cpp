#include "lumen/convhelp/convhelp.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int checks = 0;
int passed = 0;

#define CHECK(condition)                                                       \
    do {                                                                       \
        ++checks;                                                              \
        if (condition) {                                                       \
            ++passed;                                                          \
        } else {                                                               \
            std::cerr << "CHECK FAIL " << #condition << '\n';                  \
        }                                                                      \
    } while (false)

}  // namespace

int main() {
    using namespace lumen::convhelp;

    const KnowledgeIndex index = make_demo_index();
    CHECK(index.features.size() == 3U);
    CHECK(index.troubleshooting.size() == 1U);

    const auto cue_results = ranked_lookup(index, {"CUE"});
    CHECK(!cue_results.empty());
    CHECK(cue_results.front().feature.id == "cue-preview");
    CHECK(cue_results.front().score > 0.0);

    const auto patch_results = ranked_lookup(index, {"fixture, patch"});
    CHECK(!patch_results.empty());
    CHECK(patch_results.front().feature.id == "fixture-patch");

    CHECK(ranked_lookup(index, {"unmatched-tag"}).empty());
    CHECK(ranked_lookup(index, {}).empty());

    const auto& flow = index.troubleshooting.front();
    CHECK(flow.symptom == "A fixture is missing from the virtual preview");
    CHECK(flow.checks.size() == 3U);
    CHECK(flow.target.panel == "FixturePatch");

    const auto encoded = encode_index(index);
    CHECK(encoded == encode_index(index));

    std::string error;
    const auto decoded = decode_index(encoded, &error);
    CHECK(decoded.has_value());
    CHECK(decoded.has_value() && *decoded == index);
    CHECK(error.empty());

    CHECK(!decode_index("not-an-index\n").has_value());

    KnowledgeIndex invalid = index;
    invalid.features.push_back(invalid.features.front());
    bool duplicate_rejected = false;
    try {
        static_cast<void>(encode_index(invalid));
    } catch (const std::invalid_argument&) {
        duplicate_rejected = true;
    }
    CHECK(duplicate_rejected);

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << '/' << checks << '\n';
    return 1;
}
