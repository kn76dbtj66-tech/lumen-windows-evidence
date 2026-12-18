#include "lumen/director3/director3.hpp"
#include <cstdio>

namespace lumen::director3 {

Preview19 preview19(const d2::Situation& s, const Signals3& sig,
                    const d2::TasteProfile& taste, const d2::OperatorState& op,
                    d2::SafetyEnvelope& envelope, const Safety19Config& cfg,
                    std::int64_t nowMs, SituationTracker19* tracker,
                    Situation19 previous) {
    Preview19 out;
    const Situation19 before = tracker ? tracker->current() : previous;
    out.kind = tracker ? tracker->update(s, sig) : classify19(s, sig);
    out.confidence = confidence19(s, sig, out.kind);
    out.transition = planTransition(before, out.kind);
    out.requested = decideIntent19(s, out.kind, sig, taste);
    // Envelope (time + operator precedence) first, per-situation caps
    // last; safety19 only tightens, so this order cannot undo blackout,
    // manual override limits, slew or flash-budget decisions.
    out.envelope = envelope.apply(out.requested, op, nowMs, s.atMs);
    Safety19Config effective = cfg;
    if (!sig.audiencePresent) effective.audiencePresent = false;
    out.guarded = guardIntent19(out.envelope.intent, out.kind, effective,
                                op.blackout);
    out.explanation = explainIntent19(out.kind, out.guarded.intent) + " " +
                      d2::explainGuarded(out.envelope) + " " +
                      explainGuarded19(out.guarded);
    return out;
}

std::string coverageReport19() {
    std::string out = "director3 situations: 19\n";
    char buf[256];
    for (Situation19 k : allSituations()) {
        const Profile19& p = profileFor(k);
        const EffectiveCaps caps = effectiveCaps(k);
        std::snprintf(buf, sizeof buf,
                      "%-13s cat=%d base=%.2f cap=%.2f strobe_cap=%.1fHz "
                      "house=%.2f face=%.2f audience_cap=%.2f dwell=%lldms%s\n",
                      toString(k), static_cast<int>(categoryOf(k)),
                      p.baseIntensity, caps.intensityCap, caps.strobeCapHz,
                      p.houseLevel, p.faceLevel, caps.audienceCap,
                      static_cast<long long>(p.dwellMs),
                      p.instantSwitch ? " instant" : "");
        out += buf;
    }
    return out;
}

} // namespace lumen::director3
