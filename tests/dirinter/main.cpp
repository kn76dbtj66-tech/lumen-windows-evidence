#include "lumen/dirinter/dirinter.hpp"

#include <iostream>
#include <string>

using namespace lumen::dirinter;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                      \
    do {                                                                       \
        ++checks;                                                              \
        if (!(expression)) {                                                   \
            ++failures;                                                        \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                      \
    } while (false)

Intent make_intent(std::string id, IntentKind kind, double value,
                   bool validated = true, double confidence = 0.9) {
    return {std::move(id), "Front Wash", kind, value, confidence, validated,
            "deterministic model intent"};
}

void test_registry_search_and_selection() {
    Registry registry;
    CHECK(registry.add(make_intent("wash", IntentKind::SetIntensity, 0.4)) ==
          Status::Ok);
    CHECK(registry.add(make_intent("rate", IntentKind::SetRate, 0.6)) ==
          Status::Ok);
    CHECK(registry.add(make_intent("wash", IntentKind::SetRate, 0.2)) ==
          Status::Duplicate);

    SearchFilter filter;
    filter.query = "FRONT";
    CHECK(registry.search(filter).size() == 2);
    filter.kind = IntentKind::SetRate;
    CHECK(registry.search(filter).size() == 1);
    filter.kind.reset();
    filter.min_confidence = 0.95;
    CHECK(registry.search(filter).empty());

    CHECK(registry.select("wash") == Status::Ok);
    filter.min_confidence.reset();
    filter.selected_only = true;
    CHECK(registry.search(filter).size() == 1);
    CHECK(registry.toggle_selection("wash") == Status::Ok);
    CHECK(registry.selected_ids().empty());
    CHECK(registry.remove("rate") == Status::Ok);
    CHECK(registry.remove("missing") == Status::NotFound);
}

void test_batch_preview_apply_and_undo() {
    Registry registry;
    CHECK(registry.add(make_intent("intensity", IntentKind::SetIntensity, 0.5)) ==
          Status::Ok);
    CHECK(registry.add(make_intent("rate", IntentKind::SetRate, 0.7)) ==
          Status::Ok);
    CHECK(registry.select("intensity") == Status::Ok);
    CHECK(registry.select("rate") == Status::Ok);

    const ApplyResult preview = registry.preview_selected();
    CHECK(preview.status == Status::Ok);
    CHECK(preview.after.intensity == 0.5);
    CHECK(preview.after.rate == 0.7);
    CHECK(registry.state().intensity == 0.0);

    const ApplyResult applied = registry.apply_selected();
    CHECK(applied.status == Status::Ok);
    CHECK(applied.applied.size() == 2);
    CHECK(registry.state().intensity == 0.5);
    CHECK(registry.state().rate == 0.7);
    CHECK(registry.undo() == Status::Ok);
    CHECK(registry.state().intensity == 0.0);
    CHECK(registry.state().rate == 0.0);
    CHECK(registry.redo() == Status::Ok);
    CHECK(registry.state().intensity == 0.5);
    CHECK(registry.state().rate == 0.7);
    CHECK(registry.redo() == Status::NothingToRedo);
}

void test_atomic_failure_and_tighten_only() {
    Registry registry;
    CHECK(registry.add(make_intent("cap", IntentKind::TightenIntensityLimit,
                                   0.2)) == Status::Ok);
    CHECK(registry.add(make_intent("too-bright", IntentKind::SetIntensity,
                                   0.5)) == Status::Ok);
    CHECK(registry.select("cap") == Status::Ok);
    CHECK(registry.select("too-bright") == Status::Ok);
    const ApplyResult failed = registry.apply_selected();
    CHECK(failed.status == Status::Unsafe);
    CHECK(failed.applied.empty());
    CHECK(registry.state().safety.max_intensity == 1.0);
    CHECK(registry.state().intensity == 0.0);

    registry.clear_selection();
    CHECK(registry.selected_ids().empty());
    CHECK(registry.tighten_safety({0.5, 0.7}) == Status::Ok);
    CHECK(registry.undo() == Status::Ok);
    CHECK(registry.state().safety.max_intensity == 0.5);
    CHECK(registry.state().safety.max_rate == 0.7);
    CHECK(registry.redo() == Status::Ok);
    CHECK(registry.state().safety.max_intensity == 0.5);
    CHECK(registry.tighten_safety({0.6, 0.7}) == Status::Unsafe);
}

void test_input_and_accessibility() {
    Registry registry;
    CHECK(registry.add(make_intent("keyboard", IntentKind::SetIntensity, 0.3)) ==
          Status::Ok);
    CHECK(registry.add(make_intent("touch", IntentKind::SetRate, 0.4)) ==
          Status::Ok);

    InputEvent key_event;
    key_event.modality = InputModality::Keyboard;
    key_event.action = Action::DeviceDefault;
    key_event.key = Key::Space;
    key_event.id = "keyboard";
    CHECK(registry.dispatch(key_event) == Status::Ok);
    CHECK(registry.is_selected("keyboard"));

    InputEvent touch_event;
    touch_event.modality = InputModality::Touch;
    touch_event.action = Action::DeviceDefault;
    touch_event.gesture = PointerGesture::Tap;
    touch_event.id = "touch";
    CHECK(registry.dispatch(touch_event) == Status::Ok);
    CHECK(registry.is_selected("touch"));

    InputEvent search_event;
    search_event.action = Action::Search;
    search_event.text = "touch";
    CHECK(registry.dispatch(search_event) == Status::Ok);
    CHECK(registry.visible().size() == 1);

    const AccessibilitySnapshot snapshot = registry.accessibility_snapshot();
    CHECK(snapshot.intents.size() == 2);
    CHECK(snapshot.actions.size() == 7);
    CHECK(snapshot.announcement == "2 intent(s) selected.");
    CHECK(snapshot.intents[0].enabled);
    CHECK(snapshot.intents[0].selected);
}

void test_profile_codec_and_validation() {
    Profile profile;
    profile.confidence_threshold = 0.55;
    profile.intents.push_back(
        {"id\n1", "Wash\tA", IntentKind::SetRate, 0.25, 0.8, true,
         "line one\nline two"});
    const std::string encoded = Registry::encode(profile);
    const auto decoded = Registry::decode(encoded);
    CHECK(decoded.has_value());
    CHECK(Registry::encode(*decoded) == encoded);
    CHECK(decoded->intents[0].id == "id\n1");
    CHECK(decoded->intents[0].target == "Wash\tA");
    CHECK(decoded->intents[0].explanation == "line one\nline two");
    CHECK(!Registry::decode("bad"));

    Registry registry;
    CHECK(registry.load_profile(*decoded) == Status::Ok);
    CHECK(registry.confidence_threshold() == 0.55);
    CHECK(registry.search().size() == 1);
    CHECK(registry.add(make_intent("id\n1", IntentKind::SetRate, 0.1)) ==
          Status::Duplicate);

    CHECK(registry.set_confidence_threshold(1.1) == Status::Invalid);
    CHECK(registry.set_confidence_threshold(0.9) == Status::Ok);
    CHECK(registry.select("id\n1") == Status::Ok);
    CHECK(registry.apply_selected().status == Status::LowConfidence);
}

} // namespace

int main() {
    test_registry_search_and_selection();
    test_batch_preview_apply_and_undo();
    test_atomic_failure_and_tighten_only();
    test_input_and_accessibility();
    test_profile_codec_and_validation();

    if (failures != 0) {
        std::cout << "CHECK FAIL " << failures << "/" << checks << "\n";
        return 1;
    }
    std::cout << "CHECK PASS " << checks << "/" << checks << "\n";
    return 0;
}
