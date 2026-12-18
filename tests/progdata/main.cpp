#include "lumen/progdata/progdata.hpp"

#include <iostream>
#include <string>

using namespace lumen::progdata;

int main() {
    int passed = 0;
    int failed = 0;
    int total = 0;

#define CHECK(expression) \
    do { \
        ++total; \
        if (expression) { \
            ++passed; \
        } else { \
            ++failed; \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n"; \
        } \
    } while (false)

    Profile profile;
    CHECK(profile.name == "Default");

    CHECK(profile.registry.register_group(Group{"g1", "Blue\troom", {5, 2, 5}}).ok);
    CHECK(profile.registry.register_group(Group{"g2", "Alpha", {2}}).ok);
    CHECK(profile.registry.register_group(Group{"g3", "Beta", {5, 9, 7}}).ok);
    CHECK(!profile.registry.register_group(Group{"g1", "Duplicate", {1}}).ok);
    CHECK(profile.registry.find_group("g1") != nullptr);
    CHECK(profile.registry.find_group("missing") == nullptr);
    CHECK(profile.registry.find_group("g1")->fixtures.size() == 2);

    auto text_matches = profile.registry.search_groups(SearchFilter{"BLUE"});
    CHECK(text_matches.size() == 1);
    CHECK(text_matches.front().id == "g1");

    auto fixture_matches = profile.registry.search_groups(
        SearchFilter{"", FixtureId{5}, std::size_t{2}, std::size_t{2}},
        SortField::fixture_count);
    CHECK(fixture_matches.size() == 1);
    CHECK(fixture_matches.front().id == "g1");

    auto sorted = profile.registry.search_groups(
        {}, SortField::fixture_count, SortDirection::descending);
    CHECK(sorted.size() == 3);
    CHECK(sorted[0].id == "g3");
    CHECK(sorted[1].id == "g1");
    CHECK(sorted[2].id == "g2");

    CHECK(profile.registry.register_selection(Selection{"s1", "Front", {8, 3, 8}}).ok);
    CHECK(profile.registry.find_selection("s1")->fixtures.size() == 2);
    CHECK(profile.registry.search_selections(
        SearchFilter{"front", FixtureId{3}}).size() == 1);
    CHECK(profile.registry.erase_selection("s1"));
    CHECK(!profile.registry.erase_selection("s1"));
    CHECK(profile.registry.erase_group("g2"));
    CHECK(profile.registry.register_group(Group{"g2", "Alpha", {2}}).ok);

    profile.name = "Studio\tNight";
    Preset preset{"warm", "Warm look", {{"dimmer", 70}, {"red", 12}}};
    CHECK(register_template(profile, preset).ok);
    CHECK(!register_preset(profile, preset).ok);
    CHECK(find_template(profile, "warm") != nullptr);
    CHECK(find_preset(profile, "missing") == nullptr);
    CHECK(apply_template(profile, "warm", {9, 2, 9}).ok);
    CHECK(profile.programmer.size() == 4);
    CHECK(profile.programmer.at(std::make_pair(FixtureId{2}, std::string("dimmer"))) == 70);
    CHECK(set_programmer_value(profile, 2, "dimmer", 88).ok);
    CHECK(profile.programmer.at(std::make_pair(FixtureId{2}, std::string("dimmer"))) == 88);
    CHECK(!set_programmer_value(profile, 2, "", 1).ok);
    CHECK(!apply_preset(profile, "missing", {2}).ok);

    const auto encoded = export_profile(profile);
    CHECK(encoded.ok);
    CHECK(!encoded.data.empty());
    CHECK(encode_profile(profile).data == encoded.data);

    const auto decoded = import_profile(encoded.data);
    CHECK(decoded.ok);
    CHECK(decoded.profile.name == profile.name);
    CHECK(decoded.profile.registry.search_groups().size() == 3);
    CHECK(decoded.profile.registry.find_group("g1")->fixtures ==
          profile.registry.find_group("g1")->fixtures);
    CHECK(decoded.profile.programmer == profile.programmer);
    CHECK(decoded.profile.templates.at("warm").values ==
          profile.templates.at("warm").values);
    CHECK(encode_profile(decoded.profile).data == encoded.data);

    CHECK(!decode_profile("").ok);
    auto truncated = encoded.data;
    truncated.pop_back();
    CHECK(!decode_profile(truncated).ok);
    CHECK(!decode_profile("NOT-A-PROFILE\n").ok);
    CHECK(!decode_profile(encoded.data + "X\n").ok);
    CHECK(!decode_profile(
        "LUMEN-PROGDATA\t1\nP\t64\nV\t1\t\t2\n").ok);
    CHECK(!decode_profile(
        "LUMEN-PROGDATA\t1\nP\t64\nG\t67\t41\t\nG\t67\t41\t\n").ok);
    CHECK(!decode_profile(
        "LUMEN-PROGDATA\t1\nP\t64\nA\t78\t61\t1\n").ok);

    clear_programmer(profile);
    CHECK(profile.programmer.empty());
    CHECK(erase_template(profile, "warm"));
    CHECK(find_template(profile, "warm") == nullptr);

#undef CHECK

    if (failed == 0) {
        std::cout << "CHECK PASS " << passed << '/' << total << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << '/' << total << '\n';
    return 1;
}
