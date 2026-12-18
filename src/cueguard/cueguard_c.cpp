#include "lumen/cueguard/cueguard_c.h"
#include "lumen/cueguard/cueguard.hpp"
extern "C" int lumen_cueguard_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    using namespace lumen::cueguard;
    CueList safe; safe.id = "safe"; safe.name = "Safe list"; safe.tags = {"teatro"};
    Cue a; a.id = "q1"; a.name = "Apertura"; a.fade_in_s = 3; a.intensity_peak = 0.8;
    Cue b; b.id = "q2"; b.name = "Finale"; b.fade_in_s = 2; b.intensity_peak = 1.0;
    safe.cues = {a, b};
    CueList risky; risky.id = "risky"; risky.name = "Strobo";
    Cue st; st.id = "q9"; st.name = "Strobo veloce"; st.strobe_hz = 12; st.intensity_peak = 1.0;
    risky.cues = {st};
    Registry reg; reg.upsert(safe); reg.upsert(risky);
    const auto ev_safe = evaluate(safe);
    const auto ev_risky = evaluate(risky);
    const auto enc = encode(safe);
    const auto dec = decode(enc);
    out[0] = static_cast<double>(safe.cues.size());
    out[1] = ev_safe.blocked ? 1.0 : 0.0;
    out[2] = ev_risky.blocked ? 1.0 : 0.0;
    out[3] = static_cast<double>(ev_risky.findings.size());
    out[4] = static_cast<double>(reg.search().size());
    out[5] = physical_output_enabled ? 1.0 : 0.0;
    out[6] = (dec && encode(*dec) == enc) ? 1.0 : 0.0;
    return 7;
}
