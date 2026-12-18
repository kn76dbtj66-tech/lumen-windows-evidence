#include "lumen/adaptmap/adaptmap.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::adaptmap;

namespace {
int checks = 0;
int failures = 0;

void check(bool passed, const char* expression) {
    ++checks;
    if (!passed) {
        ++failures;
        std::cerr << "FAIL: " << expression << '\n';
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression)

Adapter make_adapter(std::string id, Kind kind, std::vector<std::string> ports,
                     std::vector<std::uint16_t> universes, bool connected) {
    Adapter adapter;
    adapter.id = std::move(id);
    adapter.kind = kind;
    adapter.ports = std::move(ports);
    adapter.universes_supported = std::move(universes);
    adapter.connected = connected;
    return adapter;
}
}  // namespace

int main() {
    Registry registry;
    auto demo = make_adapter("demo", Kind::virtual_demo, {"main"}, {1, 2}, false);
    demo.tags.emplace("zeta", "last");
    demo.tags.emplace("alpha", "first");
    demo.tags.emplace("literal", "%7C");
    CHECK(!demo.output_enabled);
    CHECK(registry.add_adapter(std::move(demo)));
    CHECK(registry.add_adapter(make_adapter(
        "demo-b", Kind::virtual_demo, {"main"}, {1, 2}, false)));
    CHECK(registry.add_adapter(make_adapter(
        "usb-z", Kind::enttec_open, {"A"}, {1, 2}, true)));

    const auto virtual_safety =
        registry.evaluate("demo", SafetyContext{0.0, true, false});
    CHECK(virtual_safety.allowed);
    CHECK(registry.set_output_enabled("usb-z", true));
    CHECK(registry.evaluate("usb-z").allowed);
    CHECK(!registry.evaluate("usb-z", SafetyContext{0.0, false, true}).allowed);
    CHECK(!registry.evaluate("usb-z", SafetyContext{1.0, true, true}).allowed);
    CHECK(!registry.evaluate("usb-z", SafetyContext{1.0, false, false}).allowed);

    CHECK(registry.set_connected("usb-z", false));
    CHECK(registry.fail_safe_blackout());
    CHECK(registry.adapters().at("usb-z").diagnostics.disconnects == 1);
    CHECK(registry.set_connected("usb-z", true));
    CHECK(!registry.evaluate("usb-z").allowed);
    registry.clear_fail_safe_blackout();
    CHECK(registry.evaluate("usb-z").allowed);
    CHECK(registry.record_frame("usb-z", false));
    CHECK(registry.adapters().at("usb-z").diagnostics.frames_dropped == 1);

    const Mapping physical{1, "usb-z", "A", 5, MergeMode::htp};
    const Mapping virtual_route{1, "demo", "main", 4, MergeMode::ltp};
    CHECK(registry.add_mapping(physical));
    CHECK(registry.add_mapping(virtual_route));
    CHECK(!registry.add_mapping(physical));
    CHECK(registry.mappings().size() == 2);

    const std::vector<MergeInput> htp{
        {"source-a", 5, MergeMode::htp, 1, {2, 9}},
        {"source-b", 5, MergeMode::htp, 2, {7, 3}},
        {"lower", 4, MergeMode::htp, 3, {255, 255}}};
    CHECK((merge_frames(htp) == std::vector<std::uint8_t>{7, 9}));
    const std::vector<MergeInput> ltp{
        {"source-a", 5, MergeMode::ltp, 1, {2, 3}},
        {"source-b", 5, MergeMode::ltp, 2, {7, 4}},
        {"lower", 4, MergeMode::ltp, 100, {255, 255}}};
    CHECK((merge_frames(ltp) == std::vector<std::uint8_t>{7, 4}));

    Preset preset;
    preset.id = "basic";
    preset.label = "Basic";
    preset.mappings.push_back({2, "demo", "main", 1, MergeMode::htp});
    CHECK(registry.add_preset(std::move(preset)));
    CHECK(registry.apply_preset("basic"));
    CHECK(registry.mappings().size() == 3);
    CHECK(!registry.apply_preset("basic"));

    AdapterTemplate good;
    good.id = "demo-template";
    good.kind = Kind::virtual_demo;
    good.required_tags.emplace("alpha", "first");
    CHECK(registry.add_template(std::move(good)));
    AdapterTemplate mismatch;
    mismatch.id = "mismatch";
    mismatch.required_tags.emplace("alpha", "different");
    CHECK(registry.add_template(std::move(mismatch)));
    AdapterTemplate absent;
    absent.id = "absent";
    absent.required_tags.emplace("not-there", "value");
    CHECK(registry.add_template(std::move(absent)));
    CHECK(registry.check_template("demo-template", "demo").passed);
    const auto failed = registry.check_template("mismatch", "demo");
    CHECK((failed.failed == std::vector<std::string>{"alpha"}));
    CHECK(failed.missing.empty());
    const auto missing = registry.check_template("absent", "demo");
    CHECK((missing.missing == std::vector<std::string>{"not-there"}));
    CHECK(missing.failed.empty());

    SearchOptions text_search;
    text_search.text = "FIRST";
    const auto tagged = registry.search(text_search);
    CHECK(tagged.size() == 1);
    CHECK(tagged.front().id == "demo");
    SearchOptions sorted;
    sorted.kind = Kind::virtual_demo;
    sorted.connected = false;
    sorted.sort_key = SortKey::connected;
    sorted.descending = true;
    const auto found = registry.search(sorted);
    CHECK(found.size() == 2);
    CHECK(found[0].id == "demo");
    CHECK(found[1].id == "demo-b");

    Registry fixture;
    auto fixture_adapter =
        make_adapter("fixture", Kind::virtual_demo, {"main"}, {1}, false);
    fixture_adapter.tags.emplace("zeta", "last");
    fixture_adapter.tags.emplace("alpha", "first");
    CHECK(fixture.add_adapter(std::move(fixture_adapter)));
    const std::string expected =
        "LUMEN-ADAPTMAP-1\n"
        "A|fixture|virtual_demo|0|0|0|0|0|0\n"
        "O|fixture|main\n"
        "S|0\n"
        "T|fixture|alpha|first\n"
        "T|fixture|zeta|last\n"
        "U|fixture|1\n";
    CHECK(fixture.encode() == expected);
    std::string error;
    auto decoded = decode(expected, &error);
    CHECK(decoded.has_value());
    CHECK(error.empty());
    CHECK(decoded->encode() == expected);
    CHECK(decoded->adapters().at("fixture").tags.begin()->first == "alpha");

    const std::string saved = registry.encode();
    auto restored = decode(saved);
    CHECK(restored.has_value());
    CHECK(restored->encode() == saved);
    CHECK(restored->adapters().at("demo").tags.at("literal") == "%7C");
    CHECK(!registry.import_text("invalid"));
    CHECK(registry.encode() == saved);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
