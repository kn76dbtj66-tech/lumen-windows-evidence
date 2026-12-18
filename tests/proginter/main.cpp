#include "lumen/proginter/proginter.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::proginter;

int main() {
    int checks = 0;
    int failures = 0;
#define CHECK(condition)                                                     \
    do {                                                                     \
        ++checks;                                                            \
        if (!(condition)) {                                                  \
            ++failures;                                                      \
            std::cerr << "CHECK FAILED at line " << __LINE__ << '\n';        \
        }                                                                    \
    } while (false)

    Registry registry;
    int accessibility_events = 0;
    registry.set_accessibility_hook(
        [&accessibility_events](const AccessibilityEvent&) {
            ++accessibility_events;
        });

    CHECK(registry.add({"pan", "Pan", "0", "position", true, true}));
    CHECK(registry.add({"tilt", "Tilt", "0", "position", true, true}));
    CHECK(registry.add(
        {"locked", "Intensity\tFine", "12", "intensity", true, false}));
    CHECK(registry.add({"offline", "Offline", "0", "position", false, true}));
    CHECK(!registry.add({"pan", "Duplicate", "0", "position", true, true}));
    CHECK(registry.entries().size() == 4U);

    CHECK(registry.set_selection({"tilt", "pan", "pan"}));
    CHECK(registry.selection().size() == 2U);
    CHECK(registry.selection()[0] == "pan");
    CHECK(registry.selection()[1] == "tilt");

    CHECK(registry.apply_selected({BatchKind::SetValue, "50"}));
    CHECK(registry.find("pan") != nullptr &&
          registry.find("pan")->value == "50");
    CHECK(registry.find("tilt") != nullptr &&
          registry.find("tilt")->value == "50");
    CHECK(registry.undo());
    CHECK(registry.find("pan")->value == "0");
    CHECK(registry.redo());
    CHECK(registry.find("tilt")->value == "50");

    CHECK(!registry.apply_batch(
        {"pan", "locked"}, {BatchKind::SetValue, "99"}));
    CHECK(registry.find("pan")->value == "50");
    CHECK(registry.apply_batch({"pan"}, {BatchKind::ClearValue, {}}));
    CHECK(registry.find("pan")->value.empty());
    CHECK(!registry.apply_batch(
        {"offline"}, {BatchKind::SetValue, "1"}));
    CHECK(registry.find("offline")->value == "0");

    SearchFilter filter;
    filter.query = "pan";  // P would match category position for both
    filter.category = "position";
    filter.selected_only = true;
    std::vector<Entry> matches = registry.search(filter);
    CHECK(matches.size() == 1U);
    CHECK(matches[0].id == "pan");

    filter.query.clear();
    filter.category.clear();
    filter.selected_only = false;
    filter.include_disabled = false;
    matches = registry.search(filter);
    CHECK(matches.size() == 3U);

    CHECK(registry.accessible_name("locked") == "Intensity\tFine");
    CHECK(registry.add({"blank", "", "%\t\n", "custom\tgroup", true, true}));
    CHECK(registry.accessible_name("blank") == "blank");

    CHECK(registry.set_selection({"blank", "pan"}));
    const std::string encoded = registry.encode_profile();
    DecodeResult decoded = Registry::decode_profile(encoded);
    CHECK(decoded.status);
    CHECK(decoded.profile.entries == registry.entries());
    CHECK(decoded.profile.selected_ids == registry.selection());

    CHECK(Registry::decode_profile(
              encoded.substr(0, encoded.size() - 1U))
              .status.error == Error::MalformedProfile);
    CHECK(Registry::decode_profile("LUMEN-PROGINTER\t2\n")
              .status.error == Error::UnsupportedVersion);

    Registry restored;
    CHECK(restored.load_profile(decoded.profile));
    CHECK(restored.entries() == registry.entries());
    CHECK(restored.selection() == registry.selection());
    CHECK(restored.encode_profile() == encoded);

    const std::vector<std::string> old_selection = registry.selection();
    CHECK(!registry.set_selection({"missing"}));
    CHECK(registry.selection() == old_selection);

    registry.set_accessibility_hook(
        [](const AccessibilityEvent&) { throw 1; });
    CHECK(registry.select("pan", false));
    CHECK(registry.remove("blank"));
    CHECK(!registry.undo());
    registry.clear_selection();
    CHECK(registry.selection().empty());
    CHECK(!registry.apply_selected({BatchKind::SetValue, "3"}));
    CHECK(accessibility_events >= 8);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
    } else {
        std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks
                  << '\n';
    }
    return failures == 0 ? 0 : 1;
}
