#include "lumen/patchinter/patchinter_c.h"
#include "lumen/patchinter/patchinter.hpp"
#include <vector>
int lumen_patchinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::patchinter;
    std::vector<AccessibilityEvent> events;
    PatchInteractionRegistry registry([&events](const AccessibilityEvent& e) { events.push_back(e); });
    (void)registry.add({"fx1", "Wash 1", "wash16", 1, 1, 16, true});
    (void)registry.add({"fx2", "Wash 2", "wash16", 1, 17, 16, true});
    (void)registry.add({"fx3", "Beam 1", "beam14", 1, 33, 14, true});
    PatchFilter filter; filter.text = "wash";
    (void)registry.setFilter(filter);
    (void)registry.selectAllVisible();
    PatchEdit edit; edit.universe = 2;
    bool batch_ok = registry.applySelection(edit);
    auto profile = registry.exportProfile("demo");
    auto encoded = encodeProfile(profile);
    auto decoded = decodeProfile(encoded);
    out[0] = static_cast<double>(registry.entries().size());
    out[1] = static_cast<double>(registry.visibleCount());
    out[2] = static_cast<double>(registry.selectedIds().size());
    out[3] = batch_ok ? 1.0 : 0.0;
    out[4] = static_cast<double>(events.size());
    out[5] = static_cast<double>(encoded.size());
    out[6] = decoded.has_value() ? 1.0 : 0.0;
    return 7;
}
