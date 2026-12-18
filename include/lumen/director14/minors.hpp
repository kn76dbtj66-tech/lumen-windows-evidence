#pragma once
// LUMEN director14 -- Family-audience (minors share) policy.
// Director13 asked what else shares the room; director14 asks who
// and what else is in frame. MinorsGuard is parametric house policy
// over a caller-reported minors share of the audience (no ticket
// scan, camera or age check is read and this is NOT a child-safety
// or age-rating assessment): as the reported share climbs, the
// audience wash, movement and saturation cap on a ramp, flashing
// is capped when the room is properly family-heavy, and master
// intensity derates mildly with a speech floor. A reported very
// young youngest attendee adds severity only when a non-zero share
// is also reported. Unknown share is labelled, tightens nothing;
// a youngest age alone is not a measurement.
// Demo / virtual only: intents are data for the visualizer and
// channel monitor -- no DMX, network or hardware output, and no
// output-enable path exists here. Every director14 stage only
// tightens what director13 granted. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held.
#include "lumen/director13/director13.hpp"
#include <optional>

namespace lumen::director14 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d13 = lumen::director13;

struct MinorsConfig {
    double shareSoft = 0.20;  // minors share: caps begin
    double shareHard = 0.60;  // at/above: hard caps
    double factorHard = 0.85;  // intensity factor when hard
    double speechFactorFloor = 0.95;
    double audienceCapHard = 0.20;
    double movementCapHard = 0.40;  // speed and amplitude
    double saturationCapHard = 0.55;
    double strobeCapHardHz = 1.0;  // flashing cap when hard
    double youngBoost = 0.25;  // severity added for very young
    double youngAgeMax = 5.0;  // youngest age counting as very young
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only.
struct MinorsInput {
    double minorsShare = -1;  // [0,1] share reported as minors
    double youngestAgeYears = -1;  // [0,17] when reported
};

struct MinorsVerdict {
    bool known = false;
    bool familyHeavy = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool youngChild = false;  // youngest within youngAgeMax
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double audienceCap = 1.0;
    double movementCap = 1.0;
    double saturationCap = 1.0;
    double strobeCapHz = -1;  // -1 = no minors strobe cap
};

// Pure minors arithmetic for one report (no state).
MinorsVerdict minorsVerdict(const MinorsInput& in, const MinorsConfig& cfg = {});

struct MinorsState {
    double observedSec = 0;
    double familySec = 0;
    double severeSec = 0;
    double peakShare = -1 /* -1 = never reported */;
    std::vector<std::string> codes;
};

class MinorsGuard {
public:
    explicit MinorsGuard(MinorsConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : MinorsConfig{}) {}
    const MinorsConfig& config() const { return cfg_; }
    MinorsState state() const;
    struct Guarded {
        d2::Intent intent;
        MinorsVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const MinorsInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    MinorsState observe(d3::Situation19 kind, double dtSec,
                     const MinorsInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<MinorsGuard> parse(const std::string& text,
                                         MinorsConfig cfg = {},
                                         std::string* err = nullptr);
private:
    MinorsConfig cfg_;
    double observedSec_ = 0;
    double familySec_ = 0, severeSec_ = 0, peakShare_ = -1 /* -1 = never reported */;
    MinorsState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director14
