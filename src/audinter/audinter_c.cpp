#include "lumen/audinter/audinter_c.h"
#include "lumen/audinter/audinter.hpp"
int lumen_audinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::audinter;
    Registry registry;
    registry.addSimulatedInput({"in-1", "Line In", 2, 48000, true});
    registry.addSimulatedInput({"in-2", "Mic In", 1, 48000, true});
    registry.selectMany({"in-1", "in-2"}, true);
    registry.setCapturingMany({"in-1"}, true);
    InputFilter filter; filter.text = "line";
    auto matches = registry.search(filter);
    auto nodes = registry.accessibilitySnapshot();
    auto announcements = registry.takeAnnouncements();
    Profile profile; profile.name = "Live";
    auto encoded = encodeProfile(profile);
    Profile decoded;
    bool dec = decodeProfile(encoded, decoded);
    out[0] = static_cast<double>(registry.all().size());
    out[1] = static_cast<double>(registry.selectedIds().size());
    out[2] = static_cast<double>(matches.size());
    out[3] = static_cast<double>(nodes.size());
    out[4] = static_cast<double>(announcements.size());
    out[5] = static_cast<double>(encoded.size());
    out[6] = dec ? 1.0 : 0.0;
    return 7;
}
