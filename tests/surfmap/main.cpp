#include "lumen/surfmap/surfmap.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <string_view>

using namespace lumen::surfmap;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL " << __LINE__ << ": " #expression << '\n';     \
        }                                                                     \
    } while (false)

Surface alpha()
{
    Control fader;
    fader.id = "f1";
    fader.name = "Fader 1";
    fader.type = ControlType::MotorizedFader;
    fader.minimum = 0.0;
    fader.maximum = 100.0;
    fader.value = 50.0;
    fader.mapping = {Function::GrandMaster, "master"};
    fader.feedback = {"#22d3ee", "Level | display", 50.0};

    Surface surface;
    surface.id = "s1";
    surface.name = "Alpha";
    surface.manufacturer = "Acme";
    surface.model = "M1";
    surface.connection = Connection::UsbHid;
    surface.protocol_min = 1;
    surface.protocol_max = 3;
    surface.tags = {"demo", "alpha"};
    surface.pages = {Page{"main", "Main", {fader}}};
    return surface;
}

Surface beta()
{
    Control button;
    button.id = "go";
    button.name = "Go";
    button.type = ControlType::Button;
    button.mapping = {Function::CueGo, "cue-1"};

    Surface surface;
    surface.id = "s2";
    surface.name = "Show";
    surface.manufacturer = "Acme";
    surface.model = "M2";
    surface.connection = Connection::Ethernet;
    surface.protocol_min = 2;
    surface.protocol_max = 4;
    surface.tags = {"demo"};
    surface.pages = {Page{"page", "Page", {button}}};
    return surface;
}

Surface duplicate(std::string id)
{
    Surface surface;
    surface.id = std::move(id);
    surface.name = "Duplicate";
    surface.manufacturer = "Acme";
    surface.connection = Connection::UsbHid;
    surface.tags = {"demo"};
    return surface;
}

bool contains(const std::vector<std::string>& values, std::string_view value)
{
    return std::find(values.begin(), values.end(), value) != values.end();
}

} // namespace

int main()
{
    const Surface first = alpha();
    CHECK(valid(first));
    CHECK(control_count(first) == 1);

    const std::string expected =
        "LUMEN-SURFMAP/1\n"
        "S|s1|Alpha|Acme|M1|usb-hid|1|3\n"
        "T|alpha\n"
        "T|demo\n"
        "P|main|Main\n"
        "C|main|f1|Fader%201|motorized-fader|0|100|50|grand-master|master|"
        "%2322d3ee|Level%20%7C%20display|50\n";
    CHECK(encode(first) == expected);

    const auto decoded = decode(expected);
    CHECK(decoded.has_value());
    CHECK(decoded->tags == std::vector<std::string>({"alpha", "demo"}));
    CHECK(decoded->pages.front().controls.front().feedback.display_text ==
          "Level | display");
    CHECK(encode(*decoded) == expected);
    CHECK(!decode(expected + "X|bad\n").has_value());
    CHECK(!decode("LUMEN-SURFMAP/1\nS|bad%2G\n").has_value());

    const auto negotiated = negotiate(first, Connection::UsbHid, 2, 4);
    CHECK(negotiated.has_value());
    CHECK(negotiated->version == 3);
    CHECK(negotiated->connection == Connection::UsbHid);
    CHECK(!negotiate(first, Connection::Ethernet, 1, 2).has_value());
    CHECK(!negotiate(first, Connection::UsbHid, 4, 5).has_value());

    Preset preset;
    preset.id = "gm";
    preset.name = "Grand master";
    preset.type = ControlType::MotorizedFader;
    preset.mapping = {Function::GrandMaster, "master"};
    preset.feedback = {"#22d3ee", "Master", 99.0};
    const Control generated = make_control(preset, "new", "New", 0.0, 10.0);
    CHECK(generated.value == 0.0);
    CHECK(generated.feedback.motor_position == 10.0);
    CHECK(generated.mapping.function == Function::GrandMaster);

    Registry registry;
    CHECK(registry.add(first));
    CHECK(registry.add(beta()));
    CHECK(registry.add(duplicate("dup-b")));
    CHECK(registry.add(duplicate("dup-a")));
    CHECK(!registry.add(first));

    Surface changed = first;
    changed.name = "Renamed";
    changed.tags.push_back("lighting");
    changed.pages.front().controls.front().feedback.display_text = "Updated";
    CHECK(registry.merge(changed));
    CHECK(registry.find("s1")->name == "Renamed");
    CHECK(registry.find("s1")->manufacturer == "Acme");
    CHECK(registry.find("s1")->model == "M1");
    CHECK(contains(registry.find("s1")->tags, "lighting"));
    CHECK(registry.find("s1")->pages.front().controls.front()
              .feedback.display_text == "Updated");
    CHECK(registry.find("s1")->pages.front().controls.front()
              .mapping.target == "master");

    const auto tag_search = registry.search(SearchFilter{.text = "alpha"});
    CHECK(tag_search.size() == 1);
    CHECK(tag_search.front().id == "s1");
    const auto descending_filter =
        registry.search(SearchFilter{"demo", Connection::UsbHid}, SortKey::Name,
                        false);
    CHECK(descending_filter.size() == 3);
    CHECK(descending_filter.front().id == "s1");
    const auto duplicates =
        registry.search(SearchFilter{"Duplicate"}, SortKey::Name, false);
    CHECK(duplicates.size() == 2);
    CHECK(duplicates[0].id == "dup-a");
    CHECK(duplicates[1].id == "dup-b");
    const auto faders = registry.search(
        SearchFilter{"", std::nullopt, ControlType::MotorizedFader});
    CHECK(faders.size() == 1);
    CHECK(faders.front().id == "s1");

    SurfaceTemplate surface_template;
    surface_template.criteria.emplace("manufacturer", "Other");
    surface_template.criteria.emplace("model", "M2");
    surface_template.criteria.emplace("control_count", "1");
    surface_template.criteria.emplace("unknown", "value");
    const TemplateResult template_result = evaluate(surface_template, first);
    CHECK(contains(template_result.failed, "manufacturer"));
    CHECK(contains(template_result.failed, "model"));
    CHECK(contains(template_result.missing, "unknown"));
    CHECK(!contains(template_result.missing, "manufacturer"));
    CHECK(!template_result.passed());

    const std::string exported = registry.export_text();
    Registry restored;
    CHECK(restored.import_text(exported));
    CHECK(restored.surfaces().size() == 4);
    CHECK(restored.find("s1")->name == "Renamed");
    CHECK(restored.find("s1")->pages.front().controls.front()
              .feedback.display_text == "Updated");
    CHECK(!restored.import_text("not a registry"));
    CHECK(restored.surfaces().size() == 4);
    CHECK(restored.erase(std::string_view("dup-b")));
    CHECK(restored.find("dup-b") == nullptr);

    if (failures == 0)
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
    else
        std::cout << "CHECK FAIL " << checks - failures << '/' << checks << '\n';
    return failures == 0 ? 0 : 1;
}
