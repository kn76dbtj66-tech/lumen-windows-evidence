#include "lumen/studiodata/studiodata.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::studiodata;

namespace {

int checks = 0;
int passed = 0;

void check(bool result, const char* expression) {
    ++checks;
    if (result) {
        ++passed;
    } else {
        std::cerr << "CHECK FAIL: " << expression << '\n';
    }
}

#define CHECK(expression) check((expression), #expression)

FixtureDefinition sample_definition() {
    return FixtureDefinition{
        "rgbw.standard",
        "Lumen|Labs",
        "Photon 4",
        "Standard",
        {{"Red", 1}, {"Green", 2}, {"Blue", 3}, {"White", 4}}};
}

}  // namespace

int main() {
    StudioData data;
    std::string error;

    CHECK(data.add_definition(sample_definition(), &error));
    CHECK(data.find_definition("rgbw.standard") != nullptr);
    CHECK(!data.add_definition(sample_definition(), &error));
    CHECK(!error.empty());

    Fixture first{"fixture-b", "rgbw.standard", "Wash Beta", 1, 10,
                  {10, 20, 30, 40}};
    Fixture second{"fixture-a", "rgbw.standard", "Wash Alpha", 2, 10,
                   {50, 60, 70, 80}};
    CHECK(data.add_fixture(first, &error));
    CHECK(data.add_fixture(second, &error));
    CHECK(data.find_fixture("fixture-b")->values[2] == 30);

    Fixture overlap{"fixture-overlap", "rgbw.standard", "Overlap", 1, 13,
                    {0, 0, 0, 0}};
    CHECK(!data.add_fixture(overlap, &error));
    CHECK(data.find_fixture("fixture-overlap") == nullptr);

    ValueSet preset{"preset-blue", "Blue look", "rgbw.standard",
                    {0, 0, 255, 20}};
    ValueSet fixture_template{"template-stage", "Stage wash",
                              "rgbw.standard", {1, 2, 3, 4}};
    CHECK(data.add_preset(preset, &error));
    CHECK(data.add_template(fixture_template, &error));
    CHECK(data.instantiate_template("template-stage", "fixture-c",
                                    "Wash Gamma", 1, 30, &error));
    CHECK(data.find_fixture("fixture-c")->values[3] == 4);
    CHECK(data.apply_preset("fixture-a", "preset-blue", &error));
    CHECK(data.find_fixture("fixture-a")->values[2] == 255);
    CHECK(!data.apply_preset("fixture-c", "missing", &error));

    FixtureFilter filter;
    filter.query = "PHOTON";
    filter.sort = SortField::Name;
    const auto search = data.search_fixtures(filter);
    CHECK(search.size() == 3);
    CHECK(search.front().name == "Wash Alpha");
    filter.query.clear();
    filter.manufacturer = "lumen|labs";
    filter.universe = 1;
    filter.sort = SortField::Address;
    CHECK(data.search_fixtures(filter).size() == 2);

    const auto fixture_text = export_fixtures(data);
    StudioData imported;
    CHECK(imported.add_definition(sample_definition(), &error));
    CHECK(import_fixtures(fixture_text, imported, &error));
    CHECK(imported.fixtures().size() == 3);
    CHECK(export_fixtures(imported) == fixture_text);

    const auto old_count = imported.fixtures().size();
    CHECK(!import_fixtures("LSF|1\nF|broken\n", imported, &error));
    CHECK(imported.fixtures().size() == old_count);

    const auto profile = encode_profile(data);
    StudioData restored;
    CHECK(decode_profile(profile, restored, &error));
    CHECK(encode_profile(restored) == profile);
    CHECK(restored.definitions().size() == 1);
    CHECK(restored.presets().size() == 1);
    CHECK(restored.templates().size() == 1);
    CHECK(restored.fixtures().size() == 3);

    const auto before_bad_decode = encode_profile(restored);
    CHECK(!decode_profile("LSP|9\n", restored, &error));
    CHECK(encode_profile(restored) == before_bad_decode);
    CHECK(!decode_profile("LSP|1\nX|unknown\n", restored, &error));

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << "/" << checks << '\n';
    return 1;
}
