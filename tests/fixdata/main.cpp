#include "lumen/fixdata/fixdata.hpp"

#include <iostream>
#include <string>

using namespace lumen::fixdata;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL " << #expression << '\n';                     \
        }                                                                     \
    } while (false)

Profile make_profile() {
    return Profile{
        "standard",
        "2-channel",
        {{1, "Dimmer", "Intensity"}, {2, "Color", "Color wheel"}}};
}

Fixture make_fixture(std::string id, std::string manufacturer,
                     std::string model, std::vector<std::string> tags) {
    return Fixture{std::move(id), std::move(manufacturer), std::move(model),
                   std::move(tags), {make_profile()}};
}

} // namespace

int main() {
    Catalog catalog;
    const auto aurora =
        make_fixture("aurora", "Aster Labs", "Beam 200", {"wash", "led"});
    const auto zen = make_fixture("zen", "Zeta Works", "Spot 50", {"spot"});

    CHECK(catalog.add_fixture(aurora));
    CHECK(!catalog.add_fixture(aurora));
    CHECK(catalog.add_fixture(zen));
    CHECK(catalog.fixture_count() == 2);
    CHECK(catalog.find_fixture("aurora") != nullptr);

    Filter query;
    query.query = "BEAM";
    const auto beam_results = catalog.search(query);
    CHECK(beam_results.size() == 1);
    CHECK(beam_results.front()->id == "aurora");

    Filter combined;
    combined.manufacturer = "aster labs";
    combined.tag = "WASH";
    const auto combined_results = catalog.search(combined);
    CHECK(combined_results.size() == 1);
    CHECK(combined_results.front()->id == "aurora");

    const auto sorted =
        catalog.search({}, SortField::Manufacturer, true);
    CHECK(sorted.size() == 2);
    CHECK(sorted.front()->id == "aurora");
    const auto reverse =
        catalog.search({}, SortField::Manufacturer, false);
    CHECK(reverse.front()->id == "zen");

    Preset preset{"spots", "Spot fixtures", Filter{"spot", "", ""}};
    CHECK(catalog.add_preset(preset));
    CHECK(catalog.search_preset("spots").size() == 1);
    CHECK(catalog.search_preset("spots").front()->id == "zen");
    CHECK(catalog.find_preset("spots") != nullptr);

    FixtureTemplate value{"starter", "Starter", "Nova", "Wash 10",
                          {"wash"}, make_profile()};
    CHECK(catalog.add_template(value));
    const auto instance = catalog.instantiate("starter", "custom-wash");
    CHECK(instance.has_value());
    CHECK(instance->id == "custom-wash");
    CHECK(instance->profiles.front().id == "standard");
    CHECK(!catalog.instantiate("missing", "custom").has_value());

    const auto profile = make_profile();
    const auto encoded_profile = encode_profile(profile);
    const auto decoded_profile = decode_profile(encoded_profile);
    CHECK(decoded_profile.has_value());
    CHECK(decoded_profile.value() == profile);
    CHECK(!decode_profile("invalid").has_value());

    const auto exported = catalog.export_data();
    Catalog restored;
    std::string error;
    CHECK(restored.import_data(exported, &error));
    CHECK(error.empty());
    CHECK(restored.export_data() == exported);
    CHECK(restored.fixture_count() == 2);
    CHECK(restored.template_count() == 1);
    CHECK(restored.preset_count() == 1);

    const auto before_bad_import = restored.export_data();
    CHECK(!restored.import_data("LFC1broken", &error));
    CHECK(!error.empty());
    CHECK(restored.export_data() == before_bad_import);

    if (failures != 0) {
        std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks
                  << '\n';
        return 1;
    }
    std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
    return 0;
}
