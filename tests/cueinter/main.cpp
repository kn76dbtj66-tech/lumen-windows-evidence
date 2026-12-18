#include "lumen/cueinter/cueinter.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::cueinter;

int main() {
    int checks = 0;
    int failures = 0;
#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL: " << #expression << '\n';                     \
        }                                                                     \
    } while (false)

    CueInteractionRegistry registry;
    std::vector<AccessibilityEvent> events;
    registry.set_accessibility_hook(
        [&events](const AccessibilityEvent& event) { events.push_back(event); });

    const Cue cue_a{"a", "Fade In", true, {"lighting"}};
    const Cue cue_b{"b", "Fade Out", false, {"lighting"}};
    const Cue cue_c{"c", "Color Loop", true, {"color"}};

    CHECK(registry.add(cue_a));
    CHECK(registry.add(cue_b));
    CHECK(registry.add(cue_c));
    CHECK(registry.add(cue_a).error == Error::duplicate_id);
    CHECK(registry.cues().size() == 3U);

    CueFilter fade_filter;
    fade_filter.query = "FADE";
    const std::vector<std::string> fade_ids{"a", "b"};
    CHECK(registry.search(fade_filter) == fade_ids);

    CueFilter lighting_filter;
    lighting_filter.tag = "lighting";
    lighting_filter.enabled = true;
    const std::vector<std::string> lighting_ids{"a"};
    CHECK(registry.search(lighting_filter) == lighting_ids);

    registry.set_filter(lighting_filter);
    const auto accessible = registry.accessibility_items(registry.filter());
    CHECK(accessible.size() == 1U);
    CHECK(accessible.front().role == "listitem");
    CHECK(accessible.front().position == 1U);
    CHECK(accessible.front().set_size == 1U);

    CHECK(registry.select_range("a", "c"));
    const std::vector<std::string> all_ids{"a", "b", "c"};
    CHECK(registry.selected_ids() == all_ids);

    CuePatch patch;
    patch.label = "Batch";
    patch.enabled = false;
    CHECK(registry.batch_update({"a", "b"}, patch).changed == 2U);
    CHECK(registry.cues()[0].label == "Batch");
    CHECK(!registry.cues()[0].enabled);
    CHECK(registry.cues()[1].label == "Batch");

    CHECK(registry.perform_accessible_action(
        "a", AccessibilityAction::enable));
    CHECK(registry.cues()[0].enabled);
    CHECK(registry.move("c", 0U));
    CHECK(registry.cues()[0].id == "c");
    CHECK((registry.selected_ids() == std::vector<std::string>{"c", "a", "b"}));

    InteractionProfile saved;
    saved.filter.query = "loop";
    saved.filter.tag = "color";
    saved.filter.enabled = true;
    saved.selected_ids = {"c"};
    const auto encoded = encode_profile(saved);
    const auto decoded = decode_profile(encoded);
    CHECK(decoded.has_value());
    CHECK(*decoded == saved);
    CHECK(!decode_profile("LUMEN-CUEINTER/1\nquery=%GG\n").has_value());

    CHECK(registry.apply_profile(saved));
    CHECK(registry.profile() == saved);
    const auto visible = registry.visible_ids();
    CHECK(visible == std::vector<std::string>{"c"});

    InteractionProfile invalid = saved;
    invalid.selected_ids = {"missing"};
    CHECK(registry.apply_profile(invalid).error == Error::not_found);
    CHECK(registry.profile() == saved);

    registry.set_filter(CueFilter{});
    CHECK(registry.batch_erase({"a", "missing"}).error == Error::not_found);
    CHECK(registry.cues().size() == 3U);
    CHECK(registry.select_all_visible());
    CHECK(registry.erase_selected());
    CHECK(registry.cues().empty());
    CHECK(registry.selected_ids().empty());
    CHECK(!events.empty());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}
