#pragma once
// Umbrella header + composed preview pipeline (AI suggest/preview hook):
// classify19 -> decideIntent19 -> director2 SafetyEnvelope -> safety19.
// Dry run only: nothing is output anywhere (demo/virtual), applying the
// granted intent remains the caller's virtual-output decision.
#include "lumen/director3/intent19.hpp"
#include "lumen/director3/safety19.hpp"
#include "lumen/director3/situation19.hpp"

namespace lumen::director3 {

struct Preview19 {
    Situation19 kind = Situation19::Unknown;
    double confidence = 0;
    d2::Intent requested;              // what the Director asked for
    d2::GuardedIntent envelope;        // after director2 envelope
    Guarded19 guarded;                 // after per-situation safety19
    TransitionPlan transition;         // from previous kind (or same)
    std::string explanation;
};

// `tracker` supplies dwell hysteresis; pass nullptr for stateless
// classify19. `previous` (when tracker is null) sizes the transition.
Preview19 preview19(const d2::Situation& s, const Signals3& sig,
                    const d2::TasteProfile& taste, const d2::OperatorState& op,
                    d2::SafetyEnvelope& envelope, const Safety19Config& cfg,
                    std::int64_t nowMs, SituationTracker19* tracker = nullptr,
                    Situation19 previous = Situation19::Unknown);

// Coverage self-report: one line per situation (id, category, caps,
// strobe allowed?) — diagnostics prove all 19 are wired, not stubbed.
std::string coverageReport19();

} // namespace lumen::director3
