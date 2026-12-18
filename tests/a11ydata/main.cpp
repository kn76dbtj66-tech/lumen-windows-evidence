#include "lumen/a11ydata/a11ydata.hpp"

#include <iostream>
#include <string>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";  \
        }                                                                     \
    } while (false)

} // namespace

int main() {
    using namespace lumen::a11ydata;

    auto basic = make_template("basic", "Basic", "it");
    CHECK(basic.ok);
    CHECK(basic.value.locale == "it");
    CHECK(basic.value.keyboard_navigation);
    CHECK(basic.value.captions);

    const HelpText* italian =
        resolve_help(basic.value, "keyboard.navigation", "it");
    CHECK(italian != nullptr);
    CHECK(italian != nullptr &&
          italian->title == "Navigazione da tastiera");

    auto french = make_template("french", "French", "fr");
    CHECK(french.ok);
    const HelpText* fallback =
        resolve_help(french.value, "keyboard.navigation", "fr");
    CHECK(fallback != nullptr && fallback->title == "Keyboard navigation");
    CHECK(resolve_help(french.value, "missing.topic", "fr") == nullptr);

    auto contrast = make_preset("high-contrast", "contrast");
    CHECK(contrast.ok);
    CHECK(contrast.value.high_contrast);
    CHECK(contrast.value.text_scale == 115);

    auto motion = make_preset("reduced-motion", "motion");
    CHECK(motion.ok);
    CHECK(motion.value.reduced_motion);
    CHECK(!make_preset("unknown-preset", "unknown").ok);

    Registry registry;
    CHECK(registry.add(basic.value).ok);
    CHECK(!registry.add(basic.value).ok);
    CHECK(registry.find("basic") != nullptr);
    CHECK(registry.add(contrast.value).ok);
    CHECK(registry.add(motion.value).ok);
    CHECK(registry.size() == 3);

    SearchFilter locale_filter;
    locale_filter.locale = "it";
    CHECK(registry.search(locale_filter).size() == 1);

    SearchFilter query_filter;
    query_filter.query = "CONTRAST";
    query_filter.search_help = false;
    CHECK(registry.search(query_filter).size() == 1);
    CHECK(registry.search(query_filter).front().id == "contrast");

    SearchFilter contrast_filter;
    contrast_filter.high_contrast = true;
    CHECK(registry.search(contrast_filter).size() == 1);

    Profile renamed = basic.value;
    renamed.name = "Zulu";
    CHECK(registry.upsert(renamed).ok);
    CHECK(registry.find("basic") != nullptr &&
          registry.find("basic")->name == "Zulu");

    SearchFilter sort_filter;
    sort_filter.sort_by = SortKey::name;
    sort_filter.descending = true;
    const auto sorted = registry.search(sort_filter);
    CHECK(sorted.size() == 3);
    CHECK(sorted.front().id == "basic");

    CHECK(!registry.erase("missing").ok);
    CHECK(registry.erase("motion").ok);
    CHECK(registry.find("motion") == nullptr);

    Profile fixture;
    fixture.id = "zeta";
    fixture.name = "Cafe";
    fixture.locale = "en";
    const std::string expected_profile =
        "LUMEN-A11Y/1\n"
        "id=zeta\n"
        "name=Cafe\n"
        "locale=en\n"
        "text_scale=100\n"
        "high_contrast=0\n"
        "reduced_motion=0\n"
        "keyboard_navigation=1\n"
        "screen_reader=0\n"
        "captions=1\n";
    const std::string encoded = encode_profile(fixture);
    CHECK(encoded == expected_profile);

    auto decoded = decode_profile(encoded);
    CHECK(decoded.ok);
    CHECK(decoded.value.id == fixture.id);
    CHECK(decoded.value.name == fixture.name);
    CHECK(decoded.value.keyboard_navigation);

    Profile special = fixture;
    special.name = "Cafe | 100%";
    const std::string special_encoding = encode_profile(special);
    CHECK(special_encoding.find("name=Cafe%20%7C%20100%25") !=
          std::string::npos);
    auto special_decoded = decode_profile(special_encoding);
    CHECK(special_decoded.ok);
    CHECK(special_decoded.value.name == special.name);
    CHECK(!decode_profile("LUMEN-A11Y/1\nid=x\n").ok);

    Registry ordered;
    Profile alpha;
    alpha.id = "alpha";
    alpha.name = "Alpha";
    alpha.locale = "en";
    CHECK(ordered.add(fixture).ok);
    CHECK(ordered.add(alpha).ok);

    std::string expected_registry = "LUMEN-A11Y-REGISTRY/1\n";
    expected_registry += encode_profile(alpha);
    expected_registry += "%%\n";
    expected_registry += encode_profile(fixture);
    const std::string exported = export_profiles(ordered);
    CHECK(exported == expected_registry);

    auto imported = import_profiles(exported);
    CHECK(imported.ok);
    CHECK(imported.value.size() == 2);
    CHECK(imported.value.find("alpha") != nullptr);
    CHECK(imported.value.find("zeta") != nullptr);
    CHECK(!import_profiles("bad-header\n").ok);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks
              << '\n';
    return 1;
}
