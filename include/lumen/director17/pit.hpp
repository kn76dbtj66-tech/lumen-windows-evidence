#pragma once
// LUMEN director17 -- Orchestra-pit occupancy policy.
// Director16 asked who and what else is moving in the frame;
// director17 asks who else is carrying the show's light, text and
// music: surtitle text, the orchestra pit, audience wristbands and
// the followspot. PitGuard is parametric house policy over
// caller-reported facts (no sensor, meter, camera, survey or fixture
// is read, and no camera is required -- the report may come from the
// show caller or stay unknown):
// as the reported occupied share of the orchestra pit climbs, front
// and floor wash, contrast and movement cap on a ramp so beams stop
// raking across music stands and score pages, flashing is capped when
// the pit is full, and master intensity derates only mildly with a
// high speech floor. A reported score-reading share adds severity only
// alongside a non-zero occupancy report. Unknown occupancy is
// labelled, tightens nothing; score-reading alone is not a
// measurement. Tighten-only means this stage never raises pit or stand
// light -- that demand stays with the operator upstream. This is NOT a
// musician-welfare, sight-reading or pit-engineering certification and
// nothing here seats, lights or cues any musician.
// Demo / virtual only: intents are data for the visualizer and
// channel monitor -- no DMX, network or hardware output, and no
// output-enable path exists here. Every director17 stage only
// tightens what director16 granted. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held.
#include "lumen/director16/director16.hpp"
#include <optional>

namespace lumen::director17 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d16 = lumen::director16;

struct PitConfig {
    double soft = 0.2;  // primary report: caps begin
    double hard = 0.7;  // at/above: hard caps
    double factorHard = 0.95;  // intensity factor when hard
    double speechFactorFloor = 0.98;
    double frontCapHard = 0.35;
    double floorCapHard = 0.3;
    double contrastCapHard = 0.6;
    double movementCapHard = 0.45;
    double strobeCapHardHz = 1.5;  // flashing cap when hard
    double modifierBoost = 0.2;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct PitInput {
    double pitShare = -1;  // [0,1] share of the orchestra pit reported occupied by musicians
    double scoreShare = -1;  // [0,1] share of pit musicians reported reading scores this moment
};

struct PitVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double frontCap = 1.0;
    double floorCap = 1.0;
    double contrastCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no pit strobe cap
};

// Pure pit arithmetic for one report (no state).
PitVerdict pitVerdict(const PitInput& in, const PitConfig& cfg = {});

struct PitState {
    double observedSec = 0;
    double pitSec = 0;
    double severeSec = 0;
    double peakPitShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class PitGuard {
public:
    explicit PitGuard(PitConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : PitConfig{}) {}
    const PitConfig& config() const { return cfg_; }
    PitState state() const;
    struct Guarded {
        d2::Intent intent;
        PitVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const PitInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    PitState observe(d3::Situation19 kind, double dtSec,
                     const PitInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<PitGuard> parse(const std::string& text,
                                         PitConfig cfg = {},
                                         std::string* err = nullptr);
private:
    PitConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    PitState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director17
