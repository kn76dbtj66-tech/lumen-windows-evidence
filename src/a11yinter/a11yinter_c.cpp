#include "lumen/a11yinter/a11yinter_c.h"
#include "lumen/a11yinter/a11yinter.hpp"
int lumen_a11yinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::a11yinter;
    Registry registry; int events = 0;
    registry.setAccessibilityHook([&](const AccessibilityEvent&){ ++events; });
    auto mk = [](const char* id, const char* label) {
        Interaction i; i.id=id; i.label=label; i.help="Help"; i.onboarding="Step";
        i.role="button"; i.accessibleName=label; i.accessibleHint="Activate"; i.locale="it";
        return i;
    };
    registry.add(mk("a","Warm wash")); registry.add(mk("b","Beam sweep")); registry.add(mk("c","Safety cap"));
    registry.select("a"); registry.select("b");
    Profile profile; profile.locale="it"; profile.screenReader=true;
    auto done = registry.batchCompleteOnboarding(profile);
    auto visible = registry.search(SearchFilter{"", "it", std::nullopt});
    auto encoded = encodeProfile(profile);
    auto decoded = decodeProfile(encoded);
    out[0] = 3.0;
    out[1] = static_cast<double>(registry.selected().size());
    out[2] = static_cast<double>(visible.size());
    out[3] = static_cast<double>(done);
    out[4] = static_cast<double>(events);
    out[5] = static_cast<double>(encoded.size());
    out[6] = decoded.has_value() && encodeProfile(*decoded) == encoded ? 1.0 : 0.0;
    return 7;
}
