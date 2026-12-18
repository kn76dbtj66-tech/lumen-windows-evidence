#include "lumen/fixinter/fixinter_c.h"
#include "lumen/fixinter/fixinter.hpp"
int lumen_fixinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::fixinter;
    Registry registry;
    FixtureProfile wash{"wash16", "LumenGeneric", "Wash 19x15", "16ch", {"dim", "pan", "tilt", "r", "g", "b"}};
    (void)registry.add({"fx1", "Wash 1", wash, 1, 1, true});
    (void)registry.add({"fx2", "Wash 2", wash, 1, 17, true});
    (void)registry.add({"fx3", "Beam 1", {"beam14", "LumenGeneric", "Beam 230", "14ch", {"dim", "pan", "tilt"}}, 1, 33, true});
    BrowserFilter filter; filter.query = "wash";
    std::size_t selected = registry.select_all_visible(filter);
    auto batch = registry.move_selected_to_universe(2);
    auto items = registry.accessibility_items();
    auto encoded = encode_profile(wash);
    auto decoded = decode_profile(encoded);
    out[0] = static_cast<double>(registry.browse().size());
    out[1] = static_cast<double>(registry.browse(filter).size());
    out[2] = static_cast<double>(selected);
    out[3] = static_cast<double>(batch.changed);
    out[4] = static_cast<double>(items.size());
    out[5] = static_cast<double>(encoded.size());
    out[6] = decoded.has_value() && *decoded == wash ? 1.0 : 0.0;
    return 7;
}
