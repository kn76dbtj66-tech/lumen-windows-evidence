#include "lumen/showinter/showinter.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (!(expression)) {                                                \
            ++failures;                                                     \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n"; \
        }                                                                   \
    } while (false)

using lumen::showinter::AccessibilityEvent;
using lumen::showinter::BrowserProfile;
using lumen::showinter::Show;
using lumen::showinter::ShowFilter;
using lumen::showinter::ShowInteractionRegistry;
using lumen::showinter::SortField;

Show make_show(std::string id,
               std::string title,
               std::string description,
               std::vector<std::string> tags,
               bool favorite = false) {
    return Show{std::move(id), std::move(title), std::move(description),
                std::move(tags), favorite};
}

void test_registry_and_filtering() {
    ShowInteractionRegistry browser;
    CHECK(browser.add_or_update_show(
        make_show("show-1", "Amber Night", "live set", {"music", "warm"})));
    CHECK(browser.add_or_update_show(
        make_show("show-2", "Blue Hour", "ambient", {"music", "slow"}, true)));
    CHECK(browser.add_or_update_show(
        make_show("show-3", "Amber Study", "sketch", {"visual"})));
    CHECK(browser.shows().size() == 3);

    browser.set_search("AMBER");
    CHECK(browser.visible_shows().size() == 2);
    browser.set_search("");
    browser.set_tag_filter("music");
    CHECK(browser.visible_shows().size() == 2);
    browser.set_favorites_only(true);
    CHECK(browser.visible_shows().size() == 1);
    CHECK(browser.visible_shows().front().id == "show-2");

    browser.set_favorites_only(false);
    browser.set_tag_filter(std::nullopt);
    browser.set_sort(SortField::Id, true);
    const auto sorted = browser.visible_shows();
    CHECK(sorted.size() == 3);
    CHECK(sorted.front().id == "show-3");

    CHECK(!browser.add_or_update_show(Show{}));
    CHECK(!browser.remove_show("missing"));
}

void test_selection_batch_and_accessibility() {
    ShowInteractionRegistry browser;
    std::vector<AccessibilityEvent> events;
    browser.set_accessibility_hook(
        [&events](const AccessibilityEvent& event) { events.push_back(event); });

    CHECK(browser.add_or_update_show(
        make_show("show-1", "Amber Night", "live set", {"music"})));
    CHECK(browser.add_or_update_show(
        make_show("show-2", "Blue Hour", "ambient", {"music"}, true)));
    CHECK(browser.add_or_update_show(
        make_show("show-3", "Amber Study", "sketch", {"visual"})));

    CHECK(browser.select_all_visible());
    CHECK(browser.selected_count() == 3);
    CHECK(browser.set_favorite_for_selected(true) == 2);
    CHECK(browser.add_tag_to_selected("reviewed") == 3);
    CHECK(browser.add_tag_to_selected("REVIEWED") == 0);
    CHECK(browser.remove_tag_from_selected("reviewed") == 3);
    CHECK(browser.set_favorite_for_selected(false) == 3);

    CHECK(browser.focus_show("show-1"));
    CHECK(browser.accessible_label("show-1").has_value());
    CHECK(*browser.accessible_label("show-1") == "Amber Night, selected");
    CHECK(browser.focus_next());
    CHECK(browser.focused_show_id().has_value());
    CHECK(*browser.focused_show_id() == "show-3");  // Title sort: Amber Night, Amber Study, Blue Hour
    CHECK(browser.focus_previous());
    CHECK(*browser.focused_show_id() == "show-1");

    browser.set_search("Blue");
    CHECK(browser.visible_shows().size() == 1);
    CHECK(!browser.select_show("show-1"));
    CHECK(browser.select_visible(false));
    CHECK(browser.selected_count() == 2);
    CHECK(browser.remove_selected_shows() == 2);
    CHECK(browser.shows().size() == 1);
    CHECK(browser.selected_count() == 0);
    CHECK(!events.empty());
    CHECK(events.back().kind ==
          lumen::showinter::AccessibilityEventKind::SelectionChanged);
}

void test_profiles() {
    BrowserProfile profile;
    profile.filter.search_text = "line one\nquery=%";
    profile.filter.tag = "special tag/with:punctuation";
    profile.filter.favorites_only = true;
    profile.filter.sort = SortField::Id;
    profile.filter.descending = true;
    profile.selected_show_ids = {"show 1", "show/2"};
    profile.focused_show_id = "show/2";

    const std::string encoded = lumen::showinter::encode_profile(profile);
    const auto decoded = lumen::showinter::decode_profile(encoded);
    CHECK(decoded.has_value());
    CHECK(decoded->filter.search_text == profile.filter.search_text);
    CHECK(decoded->filter.tag == profile.filter.tag);
    CHECK(decoded->filter.favorites_only);
    CHECK(decoded->filter.sort == profile.filter.sort);
    CHECK(decoded->filter.descending);
    CHECK(decoded->selected_show_ids == profile.selected_show_ids);
    CHECK(decoded->focused_show_id == profile.focused_show_id);
    CHECK(!lumen::showinter::decode_profile("invalid"));

    BrowserProfile applied;
    applied.filter.search_text = "";
    applied.filter.sort = SortField::Title;
    applied.selected_show_ids = {"show-2", "show-1"};
    applied.focused_show_id = "show-2";

    ShowInteractionRegistry browser;
    CHECK(browser.add_or_update_show(
        make_show("show-1", "Amber Night", "live set", {"music"})));
    CHECK(browser.add_or_update_show(
        make_show("show-2", "Blue Hour", "ambient", {"music"})));
    CHECK(browser.apply_profile(applied));
    CHECK(browser.selected_show_ids() == applied.selected_show_ids);
    CHECK(browser.focused_show_id() == applied.focused_show_id);
    CHECK(browser.profile().filter.sort == SortField::Title);

    applied.selected_show_ids = {"show-1", "show-1"};
    CHECK(!browser.apply_profile(applied));
}

}  // namespace

int main() {
    test_registry_and_filtering();
    test_selection_batch_and_accessibility();
    test_profiles();

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
