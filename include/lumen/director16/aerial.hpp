#pragma once
// LUMEN director16 -- Aerial performer share policy.
// Director15 asked what the room and the picture are doing back;
// director16 asks who and what else is moving in the frame: phone
// glow, the sign-language interpreter, aerial performers and the
// revolving stage. AerialGuard is parametric house policy over
// caller-reported facts (no sensor, meter, camera, survey or fixture
// is read, and no camera is required -- the report may come from the
// show caller or stay unknown): as the reported airborne share of the
// cast climbs, overhead wash, movement, beam spread and saturation cap
// on a ramp so beams stop chasing people in the air, flashing is
// capped when the act is properly airborne, and master intensity
// derates mildly with a speech floor. A reported normalised height
// share adds severity only alongside a non-zero airborne report.
// Unknown share is labelled, tightens nothing; height alone is not a
// measurement. This is NOT a rigging, working-at-height or
// performer-safety certification and nothing here flies, lowers,
// secures or stops anyone.
// Demo / virtual only: intents are data for the visualizer and
// channel monitor -- no DMX, network or hardware output, and no
// output-enable path exists here. Every director16 stage only
// tightens what director15 granted. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held.
#include "lumen/director15/director15.hpp"
#include <optional>

namespace lumen::director16 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d15 = lumen::director15;

struct AerialConfig {
    double soft = 0.1;  // primary report: caps begin
    double hard = 0.6;  // at/above: hard caps
    double factorHard = 0.9;  // intensity factor when hard
    double speechFactorFloor = 0.96;
    double overheadCapHard = 0.25;
    double movementCapHard = 0.3;
    double beamSpreadCapHard = 0.45;
    double saturationCapHard = 0.65;
    double strobeCapHardHz = 1.0;  // flashing cap when hard
    double modifierBoost = 0.3;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct AerialInput {
    double aerialShare = -1;  // [0,1] share of cast reported airborne
    double heightShare = -1;  // [0,1] reported height, caller-normalised against the rig
};

struct AerialVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double overheadCap = 1.0;
    double movementCap = 1.0;
    double beamSpreadCap = 1.0;
    double saturationCap = 1.0;
    double strobeCapHz = -1;  // -1 = no aerial strobe cap
};

// Pure aerial arithmetic for one report (no state).
AerialVerdict aerialVerdict(const AerialInput& in, const AerialConfig& cfg = {});

struct AerialState {
    double observedSec = 0;
    double aerialSec = 0;
    double severeSec = 0;
    double peakAerialShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class AerialGuard {
public:
    explicit AerialGuard(AerialConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : AerialConfig{}) {}
    const AerialConfig& config() const { return cfg_; }
    AerialState state() const;
    struct Guarded {
        d2::Intent intent;
        AerialVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const AerialInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    AerialState observe(d3::Situation19 kind, double dtSec,
                     const AerialInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<AerialGuard> parse(const std::string& text,
                                         AerialConfig cfg = {},
                                         std::string* err = nullptr);
private:
    AerialConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    AerialState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director16
