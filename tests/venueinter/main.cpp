#include "lumen/venueinter/venueinter.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(...)                                                       \
    do {                                                                 \
        ++checks;                                                        \
        if (!(__VA_ARGS__)) {                                            \
            ++failures;                                                  \
            std::cerr << "FAIL line " << __LINE__ << ": " #__VA_ARGS__  \
                      << '\n';                                           \
        }                                                                \
    } while (false)

lumen::venueinter::VenueObject make_object(
    std::string id, std::string label, lumen::venueinter::ObjectKind kind,
    lumen::venueinter::Vec3 position, std::vector<std::string> tags,
    bool visible = true, bool locked = false) {
    return {
        std::move(id), std::move(label), kind, position, std::move(tags),
        visible, locked
    };
}

} // namespace

int main() {
    using namespace lumen::venueinter;

    InteractionRegistry registry;
    CHECK(registry.upsert(make_object(
        "fx-1", "Wash Left", ObjectKind::fixture, {0.0, 0.0, 0.0},
        {"stage", "wash"})));
    CHECK(registry.upsert(make_object(
        "grp-1", "Stage Group", ObjectKind::group, {1.0, 0.0, 0.0},
        {"stage"}, true, true)));
    CHECK(registry.upsert(make_object(
        "cam-1", "Camera", ObjectKind::camera, {0.0, 1.0, 0.0},
        {"video"})));
    CHECK(!registry.upsert(make_object(
        "", "No ID", ObjectKind::prop, {}, {})));
    CHECK(registry.size() == 3);

    CHECK(registry.select("fx-1", SelectionMode::add));
    CHECK(registry.select("grp-1", SelectionMode::add));
    CHECK(registry.selected_ids() ==
          std::vector<std::string>{"fx-1", "grp-1"});
    CHECK(registry.select("fx-1", SelectionMode::toggle));
    CHECK(registry.selected_ids() == std::vector<std::string>{"grp-1"});
    CHECK(!registry.select("missing", SelectionMode::add));

    Filter text_filter;
    text_filter.text = "WASH";
    CHECK(registry.search(text_filter) == std::vector<std::string>{"fx-1"});

    Filter tag_filter;
    tag_filter.tags_all = {"stage", "wash"};
    CHECK(registry.search(tag_filter) == std::vector<std::string>{"fx-1"});
    CHECK(registry.select_matching(tag_filter) == 1);
    CHECK(registry.selected_ids() == std::vector<std::string>{"fx-1"});
    CHECK(registry.set_filter(text_filter));
    CHECK(registry.search() == std::vector<std::string>{"fx-1"});

    CHECK(registry.select("grp-1", SelectionMode::add));
    const auto visibility = registry.batch_selected_set_visible(false);
    CHECK(visibility.changed == 1);
    CHECK(visibility.skipped == 1);
    CHECK(registry.find("fx-1") != nullptr);
    CHECK(!registry.find("fx-1")->visible);
    CHECK(registry.find("grp-1")->visible);

    const auto moved = registry.batch_selected_translate({2.0, 0.0, -1.0});
    CHECK(moved.changed == 1);
    CHECK(moved.skipped == 1);
    CHECK(registry.find("fx-1")->position.x == 2.0);
    CHECK(registry.find("fx-1")->position.z == -1.0);

    const auto unlocked = registry.batch_selected_set_locked(false);
    CHECK(unlocked.changed == 1);
    CHECK(unlocked.skipped == 0);
    CHECK(!registry.find("grp-1")->locked);

    const auto batch = registry.batch_set_visible(
        {"cam-1", "cam-1", "missing"}, false);
    CHECK(batch.changed == 1);
    CHECK(batch.skipped == 1);
    CHECK(!registry.find("cam-1")->visible);

    const auto accessible = registry.accessible_info("fx-1");
    CHECK(accessible.has_value());
    CHECK(accessible->role == "fixture");
    CHECK(accessible->actions.size() == 3);
    CHECK(registry.perform_accessible_action("fx-1", "toggle_visibility"));
    CHECK(registry.find("fx-1")->visible);
    CHECK(registry.perform_accessible_action("fx-1", "select"));
    CHECK(!registry.selected_ids().empty());
    CHECK(!registry.perform_accessible_action("fx-1", "unknown"));
    CHECK(!registry.accessible_info("missing").has_value());

    const auto snapshot = registry.profile("View\nA");
    const auto encoded = encode_profile(snapshot);
    CHECK(encoded.has_value());
    CHECK(encode_profile(snapshot) == encoded);
    const auto decoded = decode_profile(*encoded);
    CHECK(decoded.has_value());
    CHECK(decoded->name == snapshot.name);
    CHECK(decoded->filter.text == snapshot.filter.text);
    CHECK(decoded->selected_ids == snapshot.selected_ids);
    CHECK(decoded->filter.tags_all == snapshot.filter.tags_all);
    CHECK(!decode_profile("LVI1\nname=0\n").has_value());

    registry.clear_selection();
    CHECK(registry.set_filter(Filter{}));
    CHECK(registry.apply_profile(*decoded));
    CHECK(registry.selected_ids() == snapshot.selected_ids);
    CHECK(registry.active_filter().text == snapshot.filter.text);

    InteractionProfile invalid = snapshot;
    invalid.selected_ids.push_back("missing");
    CHECK(!registry.apply_profile(invalid));
    CHECK(registry.erase("fx-1"));
    CHECK(!registry.erase("fx-1"));
    const auto remaining = registry.selected_ids();
    CHECK(remaining.end() == std::find(remaining.begin(), remaining.end(), "fx-1"));

    std::cout << (failures == 0 ? "CHECK PASS " : "CHECK FAIL ")
              << (checks - failures) << "/" << checks << '\n';
    return failures == 0 ? 0 : 1;
}
