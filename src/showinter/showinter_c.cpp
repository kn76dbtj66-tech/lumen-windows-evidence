#include "lumen/showinter/showinter_c.h"
#include "lumen/showinter/showinter.hpp"
#include <vector>
int lumen_showinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::showinter;
    ShowInteractionRegistry browser;
    std::vector<AccessibilityEvent> events;
    browser.set_accessibility_hook([&events](const AccessibilityEvent& e) { events.push_back(e); });
    (void)browser.add_or_update_show({"show-1", "Amber Night", "live", {"music"}, false});
    (void)browser.add_or_update_show({"show-2", "Blue Hour", "ambient", {"music"}, true});
    (void)browser.add_or_update_show({"show-3", "Amber Study", "sketch", {"visual"}, false});
    (void)browser.select_all_visible();
    std::size_t favs = browser.set_favorite_for_selected(true);
    auto profile = browser.profile();
    auto encoded = encode_profile(profile);
    auto decoded = decode_profile(encoded);
    browser.set_search("Amber");
    out[0] = static_cast<double>(browser.shows().size());
    out[1] = static_cast<double>(browser.visible_shows().size());
    out[2] = static_cast<double>(browser.selected_count());
    out[3] = static_cast<double>(favs);
    out[4] = static_cast<double>(events.size());
    out[5] = static_cast<double>(encoded.size());
    out[6] = decoded.has_value() ? 1.0 : 0.0;
    return 7;
}
