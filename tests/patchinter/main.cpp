#include "lumen/patchinter/patchinter.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                                        \
    do {                                                                         \
        ++checks;                                                                \
        if (expression) {                                                        \
            ++passed;                                                            \
        } else {                                                                 \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "             \
                      << #expression << '\n';                                    \
        }                                                                        \
    } while (false)

using namespace lumen::patchinter;

PatchEntry makeEntry(
    std::string id,
    std::string label,
    std::uint32_t universe,
    std::uint16_t address,
    std::uint16_t channels,
    std::string fixtureProfile = "Generic") {
    return PatchEntry{
        std::move(id),
        std::move(label),
        std::move(fixtureProfile),
        universe,
        address,
        channels,
        true};
}

} // namespace

int main() {
    std::vector<AccessibilityEvent> events;
    PatchInteractionRegistry registry(
        [&events](const AccessibilityEvent& event) { events.push_back(event); });

    CHECK(registry.add(makeEntry("a", "Wash Left", 1, 1, 3)));
    CHECK(registry.add(makeEntry("b", "Spot", 1, 10, 2)));
    CHECK(registry.add(makeEntry("c", "Wash Right", 2, 1, 3)));
    CHECK(!registry.add(makeEntry("overlap", "Overlap", 1, 2, 2)));
    CHECK(registry.entries().size() == 3);

    PatchFilter textFilter;
    textFilter.text = "WASH";
    CHECK(registry.setFilter(textFilter));
    CHECK(registry.visibleCount() == 2);
    CHECK(registry.selectAllVisible());
    CHECK(registry.selectedIds().size() == 2);

    PatchFilter universeFilter;
    universeFilter.universe = 1;
    CHECK(registry.setFilter(universeFilter));
    CHECK(registry.visibleCount() == 2);
    CHECK(registry.selectedIds().size() == 2);

    PatchEdit disable;
    disable.enabled = false;
    CHECK(registry.applySelection(disable));
    CHECK(registry.entry("a")->enabled == false);
    CHECK(registry.entry("c")->enabled == false);

    PatchEdit moveA;
    moveA.address = 10;
    PatchEdit moveB;
    moveB.address = 11;
    CHECK(!registry.applyBatch({PatchChange{"a", moveA}, PatchChange{"b", moveB}}));
    CHECK(registry.entry("a")->address == 1);
    CHECK(registry.entry("b")->address == 10);

    CHECK(registry.focusNext());
    CHECK(registry.focusedEntryId() == std::optional<std::string>{"a"});
    CHECK(registry.focusNext());
    CHECK(registry.focusedEntryId() == std::optional<std::string>{"b"});
    CHECK(registry.focusNext());
    CHECK(registry.focusedEntryId() == std::optional<std::string>{"a"});
    CHECK(registry.focusPrevious());
    CHECK(registry.focusedEntryId() == std::optional<std::string>{"b"});

    PatchFilter allFilter;
    CHECK(registry.setFilter(allFilter));
    CHECK(registry.removeSelection());
    CHECK(registry.entries().size() == 1);
    CHECK(registry.selectedIds().empty());
    CHECK(!events.empty());

    const PatchEntry escapedEntry =
        makeEntry("id\t%", "Wash\nRight", 1, 1, 3, "Fixture/Generic");
    const PatchProfile profile{"Demo\tProfile", {escapedEntry}};
    std::string error;
    const std::string encoded = encodeProfile(profile, &error);
    CHECK(!encoded.empty());
    CHECK(encodeProfile(profile) == encoded);

    const auto decoded = decodeProfile(encoded, &error);
    CHECK(decoded.has_value());
    CHECK(*decoded == profile);
    CHECK(!decodeProfile("LUMEN_PATCH_PROFILE\t1\nP\tBad%2\n", &error));

    const PatchProfile invalidProfile{
        "Overlap",
        {makeEntry("x", "X", 1, 1, 4), makeEntry("y", "Y", 1, 4, 2)}};
    CHECK(!validatePatchProfile(invalidProfile, &error));

    PatchInteractionRegistry loaded;
    CHECK(loaded.loadProfile(profile, &error));
    CHECK(loaded.exportProfile("Demo\tProfile") == profile);
    const AccessibilitySnapshot snapshot = loaded.accessibility();
    CHECK(snapshot.visibleCount == 1);
    CHECK(snapshot.selectedCount == 0);
    CHECK(std::find(
              snapshot.availableActions.begin(),
              snapshot.availableActions.end(),
              AccessibilityAction::FocusNext) != snapshot.availableActions.end());

    if (checks == passed) {
        std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << '/' << checks << '\n';
    return 1;
}
