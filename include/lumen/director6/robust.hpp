#pragma once
// LUMEN director6 — depth wave over director5. director5 chose between
// legal looks and shaped the path between them; director6 asks whether
// the *inputs* deserve trust (robust), whether the show is repeating
// itself (motif), what the next several looks should be as a sequence
// (forecast), and proves afterwards what was decided (audit).
//
// HONESTY / SAFETY: deterministic rule-based logic, NOT a trained model
// (provenance says so). Demo / virtual only: intents are data for the
// visualizer and channel monitor — no DMX, network or hardware output,
// and no output-enable path exists here. Every director6 stage only
// tightens or rebalances what director5 granted: intensity, strobe,
// movement speed/amplitude and audience/house weights NEVER rise.
// Emergency and operator blackout pass through untouched; house looks
// are never dimmed by input distrust (egress light is not a guess).
#include "lumen/director5/director5.hpp"
#include <deque>

namespace lumen::director6 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d4 = lumen::director4;
namespace d5 = lumen::director5;

// --- Signal robustness ---------------------------------------------------
// director2 had a stale-input watchdog and director4 a degradation
// ladder; neither looked at whether the signals *agree with each
// other*. A Drop section at energy 0.95 with silence=true, applause
// roaring over a chorus, a solo flag at 10% confidence, section labels
// flip-flopping three times in five seconds: each is evidence the
// analysis chain is struggling, and the honest response is a calmer
// look and (when bad enough) holding instead of hunting.
struct RobustConfig {
    std::int64_t staleMs = 3000;     // situation age that starts costing
    double minFactor = 0.35;         // tighten floor at health 0, (0,1]
    double healthyAbove = 0.85;      // health >= this: no tightening
    double strobeKillBelow = 0.6;    // health < this: strobe removed
    double holdBelow = 0.35;         // health < this: recommend holding
    double speechFactorFloor = 0.7;  // faces stay lit even when unsure
    bool valid(std::string* err = nullptr) const;
};

struct SignalHealth {
    double score = 1;          // [0,1] trust in the current inputs
    double tightenFactor = 1;  // multiply granted intensity/movement
    bool holdRecommended = false;
    bool strobeAllowed = true;
    std::vector<std::string> codes;  // stable reason per penalty
};

// Pure, stateless assessment of one sample: validity, staleness /
// future timestamps, low section confidence, and cross-signal
// conflicts. Emergency always scores 1 (operator-declared fact, never
// second-guessed); house phases floor at healthyAbove.
SignalHealth assessSignals(const d2::Situation& s, const d3::Signals3& sig,
                           std::int64_t nowMs,
                           const RobustConfig& cfg = {});

// Stateful monitor: adds what one sample cannot show — energy jumps,
// section flip-flop, frozen timestamps, non-monotonic clocks.
class SignalMonitor {
public:
    explicit SignalMonitor(RobustConfig cfg = {}) : cfg_(cfg) {}
    SignalHealth observe(const d2::Situation& s, const d3::Signals3& sig,
                         std::int64_t nowMs);
    void reset();
    int observations() const { return observations_; }
private:
    RobustConfig cfg_;
    bool started_ = false;
    std::int64_t lastNowMs_ = 0, lastAtMs_ = 0;
    double lastEnergy_ = 0;
    bool lastSilence_ = true;
    d2::Section lastSection_ = d2::Section::Unknown;
    std::deque<std::int64_t> flipTimesMs_;
    int frozenCount_ = 0;
    int observations_ = 0;
};

struct GuardedRobust {
    d2::Intent intent;
    std::vector<std::string> codes;
    double appliedFactor = 1;
};

// Tighten a director5-granted intent by the health verdict. Emergency,
// blackout and house kinds pass through (house: strobe still removed —
// a house look never strobes). Speech keeps its factor floor so faces
// stay lit. Confidence is scaled by health: the look must not claim
// more certainty than its inputs earned.
GuardedRobust applyRobustness(const d2::Intent& granted, d3::Situation19 kind,
                              const SignalHealth& health,
                              const RobustConfig& cfg = {});

} // namespace lumen::director6
