#include "lumen/fxinter/fxinter.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace lumen::fxinter;

namespace {

std::size_t passed = 0;
std::size_t failed = 0;

void check(bool condition, const char* expression) {
    if (condition) {
        ++passed;
    } else {
        ++failed;
        std::cout << "CHECK FAIL " << expression << '\n';
    }
}

#define CHECK(expression) check((expression), #expression)

Effect make_effect(
    std::string id,
    std::string name,
    std::string category,
    std::vector<std::string> tags,
    bool enabled,
    double intensity) {
    return {
        std::move(id),
        std::move(name),
        std::move(category),
        std::move(tags),
        enabled,
        intensity
    };
}

} // namespace

int main() {
    EffectRegistry registry;
    CHECK(registry.add(make_effect(
        "wash", "Soft Wash", "Color", {"blue", "front"}, true, 1.0)));
    CHECK(registry.add(make_effect(
        "strobe", "Strobe", "Beam", {"fast"}, false, 0.5)));
    CHECK(registry.add(make_effect(
        "color", "Blue Breakup", "Gobo", {"blue"}, true, 0.2)));
    CHECK(!registry.add(make_effect(
        "wash", "Duplicate", "Color", {}, false, 0.0)));
    CHECK(!registry.add(make_effect(
        "bad", "Bad Intensity", "Test", {}, false, 1.5)));
    CHECK(registry.size() == 3U);

    const std::vector<Effect> snapshot = registry.snapshot();
    CHECK(snapshot.size() == 3U);
    CHECK(snapshot[0].id == "color");
    CHECK(snapshot[1].id == "strobe");
    CHECK(snapshot[2].id == "wash");

    SearchFilter text_filter;
    text_filter.text = "BLUE";
    const std::vector<Effect> text_results = registry.search(text_filter);
    CHECK(text_results.size() == 2U);
    CHECK(text_results[0].id == "color");
    CHECK(text_results[1].id == "wash");

    SearchFilter category_filter;
    category_filter.category = "beam";
    const std::vector<Effect> category_results = registry.search(category_filter);
    CHECK(category_results.size() == 1U);
    CHECK(category_results[0].id == "strobe");

    SearchFilter tag_filter;
    tag_filter.tag = "FRONT";
    const std::vector<Effect> tag_results = registry.search(tag_filter);
    CHECK(tag_results.size() == 1U);
    CHECK(tag_results[0].id == "wash");

    SearchFilter enabled_filter;
    enabled_filter.enabled = false;
    const std::vector<Effect> disabled_results = registry.search(enabled_filter);
    CHECK(disabled_results.size() == 1U);
    CHECK(disabled_results[0].id == "strobe");

    const std::vector<std::string_view> batch_ids{
        "strobe", "wash", "wash", "missing"
    };
    EffectPatch patch;
    patch.enabled = true;
    patch.intensity = 0.25;
    const BatchResult batch = registry.apply_batch(batch_ids, patch);
    CHECK(batch.ok());
    CHECK((batch.changed == std::vector<std::string>{"strobe", "wash"}));
    CHECK((batch.missing == std::vector<std::string>{"missing"}));

    const EffectPatch invalid_patch{std::nullopt, 1.5};
    const BatchResult invalid_batch =
        registry.apply_batch(std::vector<std::string_view>{"wash"}, invalid_patch);
    CHECK(!invalid_batch.ok());
    CHECK(registry.find("wash")->intensity == 0.25);

    const std::vector<AccessibilityNode> nodes = registry.accessibility_nodes();
    CHECK(nodes.size() == 3U);
    CHECK(nodes[0].id == "color");
    CHECK(nodes[1].id == "strobe");
    CHECK(nodes[1].role == "effect");
    CHECK(nodes[1].checked);
    CHECK(nodes[1].value == 0.25);
    CHECK(nodes[1].value_text == "0.25");
    CHECK(nodes[1].actions.size() == 4U);

    CHECK(registry.perform_accessible_action(
        "strobe", AccessibleAction::Disable) == ActionResult::Applied);
    CHECK(registry.perform_accessible_action(
        "strobe", AccessibleAction::Disable) == ActionResult::NoChange);
    CHECK(registry.perform_accessible_action(
        "strobe", AccessibleAction::SetIntensity, 0.75) == ActionResult::Applied);
    CHECK(registry.perform_accessible_action(
        "strobe", AccessibleAction::SetIntensity, 2.0) == ActionResult::InvalidValue);
    CHECK(registry.perform_accessible_action(
        "absent", AccessibleAction::Enable) == ActionResult::NotFound);

    Profile altered = registry.capture_profile("stage");
    for (EffectState& state : altered.effects) {
        if (state.id == "strobe") {
            state.enabled = true;
            state.intensity = 0.9;
        }
    }
    altered.effects.push_back({"missing", true, 0.8});
    const BatchResult applied_profile = registry.apply_profile(altered);
    CHECK(applied_profile.ok());
    CHECK((applied_profile.changed == std::vector<std::string>{"strobe"}));
    CHECK((applied_profile.missing == std::vector<std::string>{"missing"}));
    CHECK(registry.find("strobe")->enabled);
    CHECK(registry.find("strobe")->intensity == 0.9);

    EffectRegistry profile_registry;
    CHECK(profile_registry.add(make_effect(
        "fx\tA", "Odd Effect", "Odd\tCategory", {}, true, 0.3)));
    const Profile profile = profile_registry.capture_profile("A\tProfile%\nName");
    const auto encoded = encode_profile(profile);
    CHECK(encoded.has_value());
    CHECK(encode_profile(profile) == encoded);

    const auto decoded = decode_profile(*encoded);
    CHECK(decoded.has_value());
    CHECK(decoded->name == profile.name);
    CHECK(decoded->effects.size() == 1U);
    CHECK(decoded->effects[0].id == "fx\tA");
    CHECK(decoded->effects[0].enabled);
    CHECK(decoded->effects[0].intensity == 0.3);
    CHECK(encode_profile(*decoded) == encoded);

    CHECK(!decode_profile("LFXP\t1\nN\tbad%Q0\n").has_value());
    CHECK(!decode_profile(
        "LFXP\t1\nN\tx\nE\ta\t0\t0\nE\ta\t1\t1\n").has_value());

    Profile invalid_profile;
    invalid_profile.effects.push_back({"x", false, -0.1});
    CHECK(!encode_profile(invalid_profile).has_value());
    CHECK(!registry.remove("not-present"));
    CHECK(registry.remove("color"));
    CHECK(registry.find("color") == nullptr);

    if (failed == 0U) {
        std::cout << "CHECK PASS " << passed << '/' << passed << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << failed << '/' << passed + failed << '\n';
    return 1;
}
