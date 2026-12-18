#pragma once
// LUMEN director18 -- Practical policy.
// Director17 asked who else is carrying the show's light, text and
// music; director18 asks what in the set itself is carrying or
// scattering it: the scrim reveal, on-set practicals, mirrorball
// scatter and the footlight row. PracticalGuard is parametric house
// policy over caller-reported facts (no sensor, meter, camera,
// survey or fixture is read, and no camera is required -- the
// report may come from the show caller or stay unknown):
// as the reported share of the look carried by on-set practicals (set
// lamps, signs and other dressed sources) climbs, center wash,
// saturation, contrast and movement cap on a ramp so the rig does not
// drown the sources the set itself is carrying, flashing is capped
// when practicals dominate, and master intensity derates mildly with a
// speech floor. A reported flickering-practical share adds severity
// only alongside a non-zero practical share. (FixtureKind::Practical
// in director2 is an asset kind, not this guard).
// Unknown primary report is labelled, tightens nothing; the
// modifier alone is not a measurement. Tighten-only means this
// stage never raises any practical source -- that demand stays with the operator upstream. This is NOT an electrical, scenic or practical-wiring certification and nothing here switches, dims or flickers any practical.
// Demo / virtual only: intents are data for the visualizer and
// channel monitor -- no DMX, network or hardware output, and no
// output-enable path exists here. Every director18 stage only
// tightens what director17 granted. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held.
#include "lumen/director17/director17.hpp"
#include <optional>

namespace lumen::director18 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d17 = lumen::director17;

struct PracticalConfig {
    double soft = 0.2;  // primary report: caps begin
    double hard = 0.7;  // at/above: hard caps
    double factorHard = 0.94;  // intensity factor when hard
    double speechFactorFloor = 0.97;
    double centerCapHard = 0.35;
    double saturationCapHard = 0.55;
    double contrastCapHard = 0.5;
    double movementCapHard = 0.45;
    double strobeCapHardHz = 1.5;  // flashing cap when hard
    double modifierBoost = 0.2;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct PracticalInput {
    double practicalShare = -1;  // [0,1] reported share of the look carried by on-set practical sources
    double flickerShare = -1;  // [0,1] share of the practicals reported flickering or animated this moment
};

struct PracticalVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double centerCap = 1.0;
    double saturationCap = 1.0;
    double contrastCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no practical strobe cap
};

// Pure practical arithmetic for one report (no state).
PracticalVerdict practicalVerdict(const PracticalInput& in, const PracticalConfig& cfg = {});

struct PracticalState {
    double observedSec = 0;
    double practicalSec = 0;
    double severeSec = 0;
    double peakPracticalShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class PracticalGuard {
public:
    explicit PracticalGuard(PracticalConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : PracticalConfig{}) {}
    const PracticalConfig& config() const { return cfg_; }
    PracticalState state() const;
    struct Guarded {
        d2::Intent intent;
        PracticalVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const PracticalInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    PracticalState observe(d3::Situation19 kind, double dtSec,
                     const PracticalInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<PracticalGuard> parse(const std::string& text,
                                         PracticalConfig cfg = {},
                                         std::string* err = nullptr);
private:
    PracticalConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    PracticalState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director18
