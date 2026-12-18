#include "lumen/fixinter/fixinter.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::fixinter;

namespace {

Fixture make_fixture(
    std::string id,
    std::string name,
    std::string manufacturer,
    std::string model,
    std::string mode,
    std::vector<std::string> channels,
    std::uint32_t universe = 1,
    std::uint16_t address = 1,
    bool enabled = true) {
    Fixture fixture;
    fixture.id = std::move(id);
    fixture.name = std::move(name);
    fixture.profile.id = "profile-" + fixture.id;
    fixture.profile.manufacturer = std::move(manufacturer);
    fixture.profile.model = std::move(model);
    fixture.profile.mode = std::move(mode);
    fixture.profile.channels = std::move(channels);
    fixture.universe = universe;
    fixture.address = address;
    fixture.enabled = enabled;
    return fixture;
}

} // namespace

int main() {
    int passed = 0;
    int total = 0;

#define CHECK(expression)                                                    \
    do {                                                                      \
        ++total;                                                              \
        if (expression) {                                                     \
            ++passed;                                                        \
        } else {                                                              \
            std::cerr << "FAIL " << __LINE__ << ": " #expression << '\n';    \
        }                                                                     \
    } while (false)

    const FixtureProfile original{
        "p-1",
        "Maker\nInc",
        "Model: 2",
        "Mode A",
        {"Red", "Green", "Blue"}
    };
    const std::string encoded = encode_profile(original);
    const auto decoded = decode_profile(encoded);
    CHECK(decoded.has_value());
    CHECK(decoded && *decoded == original);
    CHECK(!decode_profile(encoded.substr(0, encoded.size() - 1U)).has_value());
    CHECK(!decode_profile("unknown").has_value());

    Registry registry;
    CHECK(registry.add(make_fixture(
        "z2", "Beta", "Aurora", "Beam", "Standard",
        {"Red", "Green", "Blue", "White"})));
    CHECK(registry.add(make_fixture(
        "a1", "Alpha", "Nova", "Wash", "Wide",
        {"Red", "Green", "Blue"}, 2, 25, false)));
    CHECK(registry.add(make_fixture(
        "m3", "Gamma", "Nova", "Spot", "Standard",
        {"Red", "Blue"}, 2, 100, true)));
    CHECK(!registry.add(make_fixture(
        "a1", "Duplicate", "Nova", "Wash", "Wide", {"Red"})));
    CHECK(!registry.add(Fixture{}));

    BrowserFilter filter;
    filter.query = "nov";
    filter.manufacturer = "nOvA";
    filter.mode = "wide";
    filter.enabled = false;
    filter.universe = 2;
    const auto filtered = registry.browse(filter);
    CHECK(filtered.size() == 1U);
    CHECK(filtered.size() == 1U && filtered.front().name == "Alpha");

    const auto by_id = registry.browse({}, SortKey::Id);
    CHECK(by_id.size() == 3U);
    CHECK(by_id.size() == 3U && by_id[0].id == "a1" && by_id[2].id == "z2");

    CHECK(registry.select("z2", true));
    CHECK(registry.select("a1", true));
    CHECK(!registry.select("missing", true));
    CHECK(registry.selected_ids().size() == 2U);
    CHECK(registry.selected_ids().front() == "a1");

    const auto items = registry.accessibility_items();
    CHECK(items.size() == 3U);
    CHECK(items.front().fixture_id == "a1");
    CHECK(items.front().selected);
    const auto focus = registry.accessibility_action(
        AccessibilityAction::FocusNext);
    CHECK(focus.handled && focus.focused_id == "a1");
    const auto toggle = registry.accessibility_action(
        AccessibilityAction::ToggleFocused);
    CHECK(toggle.handled && !registry.is_selected("a1"));
    CHECK(registry.select("a1", true));

    const BatchResult moved = registry.move_selected_to_universe(8);
    CHECK(moved.ok && moved.changed == 2U);
    CHECK(registry.find("a1")->universe == 8U);
    CHECK(registry.find("z2")->universe == 8U);

    const BatchResult assigned = registry.assign_selected_addresses(1, 4);
    CHECK(assigned.ok && assigned.changed == 2U);
    CHECK(registry.find("a1")->address == 1U);
    CHECK(registry.find("z2")->address == 5U);

    const BatchResult rejected = registry.assign_selected_addresses(511, 1);
    CHECK(!rejected.ok);
    CHECK(registry.find("a1")->address == 1U);
    CHECK(registry.find("z2")->address == 5U);

    const BatchResult disabled = registry.set_selected_enabled(false);
    CHECK(disabled.ok && disabled.changed == 1U);
    CHECK(!registry.find("z2")->enabled);
    CHECK(!registry.find("a1")->enabled);

    const BatchResult renamed = registry.rename_selected("[", "]");
    CHECK(renamed.ok && renamed.changed == 2U);
    CHECK(registry.find("a1")->name == "[Alpha]");
    CHECK(registry.find("z2")->name == "[Beta]");

    const BatchResult removed = registry.remove_selected();
    CHECK(removed.ok && removed.changed == 2U);
    CHECK(registry.find("a1") == nullptr);
    CHECK(registry.find("z2") == nullptr);
    CHECK(registry.selected_ids().empty());

    CHECK(registry.select_all_visible() == 1U);
    CHECK(registry.selected_ids().front() == "m3");
    CHECK(registry.remove_selected().changed == 1U);
    CHECK(registry.browse().empty());
    CHECK(!registry.accessibility_action(
        AccessibilityAction::FocusNext).handled);

#undef CHECK

    if (passed == total) {
        std::cout << "CHECK PASS " << passed << "/" << total << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << passed << "/" << total << '\n';
    return 1;
}
