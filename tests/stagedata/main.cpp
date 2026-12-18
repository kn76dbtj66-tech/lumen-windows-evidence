#include "lumen/stagedata/stagedata.hpp"

#include <iostream>
#include <string>

using namespace lumen::stagedata;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "          \
                      << #expression << '\n';                                 \
        }                                                                     \
    } while (false)

Fixture make_fixture(std::string id, std::string name, double x,
                     std::uint16_t address) {
    Fixture fixture;
    fixture.id = std::move(id);
    fixture.name = std::move(name);
    fixture.template_id = "wash-template";
    fixture.type = "LED";
    fixture.universe = 1;
    fixture.address = address;
    fixture.x_mm = x;
    fixture.y_mm = 250.0;
    fixture.rotation_deg = 0.0;
    return fixture;
}

}  // namespace

int main() {
    Fixture first = make_fixture("f1", "Wash\tLeft", 10.0, 1);
    first.notes = "near % mark\nfront";
    Fixture second = make_fixture("f2", "Spot Right", 20.0, 20);

    StagePlot plot;
    plot.id = "main-stage";
    plot.name = "Main Stage";
    plot.width_mm = 12000.0;
    plot.height_mm = 8000.0;
    plot.fixtures = {first, second};

    const auto exported = export_plot(plot);
    CHECK(exported);
    const auto imported = import_plot(*exported.value);
    CHECK(imported);
    CHECK(*imported.value == plot);

    const auto malformed = import_plot(
        "LUMEN_STAGEPLOT\t1\nP\tbad%Q0\tName\t12000\t8000\n");
    CHECK(!malformed);

    StagePlot duplicate_plot = plot;
    duplicate_plot.fixtures.push_back(first);
    CHECK(!export_plot(duplicate_plot));

    FixtureFilter filter;
    filter.text = "wash";
    const auto matches = search(plot, filter);
    CHECK(matches.size() == 1);
    CHECK(matches.front().id == "f1");

    filter = {};
    filter.type = "led";
    filter.sort = SortField::X;
    filter.descending = true;
    const auto sorted = search(plot, filter);
    CHECK(sorted.size() == 2);
    CHECK(sorted.front().id == "f2");
    CHECK(sorted.back().id == "f1");

    FixtureTemplate fixture_template;
    fixture_template.id = "wash-template";
    fixture_template.name = "Wash";
    fixture_template.type = "LED";
    fixture_template.channels = 8;
    fixture_template.width_mm = 300.0;
    fixture_template.height_mm = 300.0;

    Preset preset;
    preset.id = "pair";
    preset.name = "Pair";
    preset.fixtures = {first, second};

    StagePlotRegistry registry;
    CHECK(registry.set_template(fixture_template));
    CHECK(registry.set_preset(preset));
    CHECK(registry.set_plot(plot));
    CHECK(registry.find_plot("main-stage") != nullptr);
    CHECK(registry.apply_preset("main-stage", "pair"));
    CHECK(registry.find_plot("main-stage")->fixtures == preset.fixtures);

    const auto profile_data = encode_profile(registry.profile());
    CHECK(profile_data);
    const auto decoded_profile = decode_profile(*profile_data.value);
    CHECK(decoded_profile);
    CHECK(*decoded_profile.value == registry.profile());

    CHECK(!registry.erase_plot("missing"));
    CHECK(registry.erase_plot("main-stage"));
    CHECK(registry.find_plot("main-stage") == nullptr);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << checks - failures << "/" << checks << '\n';
    return 1;
}
