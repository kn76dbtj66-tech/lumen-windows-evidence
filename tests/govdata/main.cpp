#include "lumen/govdata/govdata.hpp"

#include <iostream>
#include <string>

using namespace lumen::govdata;

int main() {
    int checks = 0;
    int passed = 0;
#define CHECK(condition)                                      \
    do {                                                      \
        ++checks;                                             \
        if (condition) {                                      \
            ++passed;                                         \
        } else {                                              \
            std::cerr << "CHECK FAIL line " << __LINE__       \
                      << ": " #condition << '\n';             \
        }                                                     \
    } while (false)

    CHECK(standard_microfunctionality_keys().size() == 28U);

    Profile profile = make_profile("S01.91");
    CHECK(profile.templates.size() == 3U);

    Feature data = make_feature("S01.91", "Governance depth model");
    CHECK(apply_template(profile, "data", data));
    CHECK(data.scope == "foundation/data");
    data.status = Status::Implemented;
    data.evidence = "src/govdata/govdata.cpp";
    CHECK(profile.registry.add(data));
    CHECK(!profile.registry.add(data));

    Feature docs = make_feature("S01.90", "Governance documentation");
    CHECK(apply_template(profile, "docs", docs));
    CHECK(profile.registry.add(docs));

    Query query;
    query.text = "GOVERNANCE";
    query.status = Status::Implemented;
    const auto filtered = search(profile, query);
    CHECK(filtered.size() == 1U);
    CHECK(filtered.front()->id == "S01.91");

    query.status.reset();
    query.sort_by = SortBy::Weight;
    CHECK(search(profile, query).size() == 2U);

    Feature verified = data;
    CHECK(!depth_complete(verified));
    for (auto& item : verified.microfunctionalities) item.complete = true;
    for (auto& hook : verified.ai_hooks) hook.implemented = true;
    CHECK(depth_complete(verified));
    verified.status = Status::Verified;
    verified.platform = "Linux";
    CHECK(validate(verified).empty());

    std::string error;
    const auto encoded = encode_profile(profile, &error);
    CHECK(encoded.has_value());
    if (encoded) {
        const auto decoded = decode_profile(*encoded, &error);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->registry.entries().size() == 2U);
            CHECK(encode_profile(*decoded) == encoded);
        }
    }
    CHECK(!decode_profile("LUMEN-GOVDATA\t1\nP\t%GG\n"));

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << '/' << checks << '\n';
    return 1;
}
