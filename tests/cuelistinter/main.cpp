#include "lumen/cuelistinter/cuelistinter.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                        \
    do {                                                                         \
        ++checks;                                                                \
        if (!(expression)) {                                                     \
            ++failures;                                                          \
            std::cerr << "CHECK FAIL line " << __LINE__ << ": " #expression     \
                      << '\n';                                                   \
        }                                                                        \
    } while (false)

lumen::cuelistinter::CueList sampleList() {
    using namespace lumen::cuelistinter;
    return {"main",
            "Main",
            {{"c1", "Warm Intro", 1000, 250, true},
             {"c2", "Blue Wash", 2000, 500, true},
             {"c3", "Warm Outro", 3000, 750, true}}};
}

} // namespace

int main() {
    using namespace lumen::cuelistinter;

    InteractionModel model;
    CHECK(model.registerList(sampleList()));
    CHECK(!model.registerList(sampleList()));
    CHECK(model.activeListId().has_value());
    CHECK(*model.activeListId() == "main");

    std::vector<AccessibilityEvent> events;
    model.setAccessibilityHook(
        [&events](const AccessibilityEvent& event) { events.push_back(event); });

    CHECK(!model.registerList({"bad", "Bad", {{"", "invalid", 0, 0, true}}}));
    CHECK(model.setSelection("main", {"c3", "c1", "c1", "missing"}));
    const auto* current = model.state("main");
    CHECK(current != nullptr);
    CHECK(current->selected_cue_ids.size() == 2);
    CHECK(current->selected_cue_ids[0] == "c1");
    CHECK(current->selected_cue_ids[1] == "c3");

    CuePatch patch;
    patch.enabled = false;
    patch.wait_ms = 900;
    CHECK(model.applyToSelection("main", patch));
    const auto* list = model.findList("main");
    CHECK(list != nullptr);
    CHECK(list->cues[0].wait_ms == 900);
    CHECK(!list->cues[0].enabled);
    CHECK(list->cues[1].enabled);
    CHECK(list->cues[2].wait_ms == 900);

    CHECK(model.setEnabledOnly("main", true));
    CHECK(model.setSearch("main", "BLUE"));
    auto visible = model.visibleCueIds("main");
    CHECK(visible.size() == 1);
    CHECK(visible[0] == "c2");
    CHECK(model.handleKey("main", "a", true));
    current = model.state("main");
    CHECK(current->selected_cue_ids.size() == 1);
    CHECK(current->selected_cue_ids[0] == "c2");

    CHECK(model.setSearch("main", ""));
    CHECK(model.setEnabledOnly("main", false));
    CHECK(model.handlePointer("main", "c1", true));
    current = model.state("main");
    CHECK(current->selected_cue_ids.size() == 2);
    CHECK(model.handleKey("main", "ArrowDown"));
    current = model.state("main");
    CHECK(current->focused_cue_id.has_value());
    CHECK(*current->focused_cue_id == "c2");
    CHECK(model.handleKey("main", "ArrowDown", false, true));
    current = model.state("main");
    CHECK(current->focused_cue_id.has_value());
    CHECK(*current->focused_cue_id == "c3");
    CHECK(current->selected_cue_ids.size() == 2);
    CHECK(current->selected_cue_ids[0] == "c2");
    CHECK(current->selected_cue_ids[1] == "c3");

    const auto list_info = model.accessibilityListInfo("main");
    CHECK(list_info.has_value());
    CHECK(list_info->role == "list");
    CHECK(list_info->name == "Main");
    CHECK(list_info->item_count == 3);
    const auto cue_info = model.accessibilityCueInfo("main", "c2");
    CHECK(cue_info.has_value());
    CHECK(cue_info->position == 2);
    CHECK(cue_info->set_size == 3);
    CHECK(cue_info->selected);
    CHECK(!events.empty());
    CHECK(events.back().source == InputSource::keyboard);

    CHECK(model.performAccessibleAction(
        "main", InteractionAction::clear_selection));
    CHECK(!model.state("main")->selected_cue_ids.size());
    CHECK(model.setSelection("main", {"c1"}));
    CHECK(model.performAccessibleAction(
        "main", InteractionAction::delete_selected));
    list = model.findList("main");
    CHECK(list->cues.size() == 2);
    CHECK(list->cues[0].id == "c2");

    CHECK(model.setSelection("main", {"c3"}, "c3"));
    CHECK(model.setSearch("main", std::string("warm\t\n")));
    const auto encoded = encodeProfile(model.profile());
    const auto decoded = decodeProfile(encoded);
    CHECK(decoded.profile.has_value());
    CHECK(decoded.error.empty());
    CHECK(encodeProfile(*decoded.profile) == encoded);
    CHECK(!decodeProfile("bad").profile.has_value());

    InteractionModel restored;
    CHECK(restored.registerList(sampleList()));
    CHECK(restored.restoreProfile(*decoded.profile));
    CHECK(restored.activeListId().has_value());
    CHECK(*restored.activeListId() == "main");
    CHECK(restored.state("main")->search_query == std::string("warm\t\n"));
    CHECK(restored.state("main")->selected_cue_ids.size() == 1);
    CHECK(restored.state("main")->selected_cue_ids[0] == "c3");
    CHECK(restored.state("main")->focused_cue_id.has_value());
    CHECK(*restored.state("main")->focused_cue_id == "c3");

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}
