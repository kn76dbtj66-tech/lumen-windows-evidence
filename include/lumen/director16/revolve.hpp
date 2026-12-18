#pragma once
// LUMEN director16 -- Revolving stage speed policy.
// Director15 asked what the room and the picture are doing back;
// director16 asks who and what else is moving in the frame: phone
// glow, the sign-language interpreter, aerial performers and the
// revolving stage. RevolveGuard is parametric house policy over
// caller-reported facts (no sensor, meter, camera, survey or fixture
// is read, and no camera is required -- the report may come from the
// stage manager or stay unknown): as the reported revolve speed
// climbs, movement, beam spread, front and center wash cap on a ramp
// so the look stops adding its own rotation on top of the deck's,
// flashing is capped when the stage is properly turning, and master
// intensity derates mildly with a speech floor. A reported share of
// performers riding the revolve adds severity only alongside a
// non-zero speed report. Unknown speed is labelled, tightens nothing;
// riders alone are not a measurement. This is NOT a machinery,
// stage-engineering or performer-safety certification and nothing here
// starts, stops or brakes any revolve.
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

struct RevolveConfig {
    double soft = 0.5;  // primary report: caps begin
    double hard = 3.0;  // at/above: hard caps
    double factorHard = 0.92;  // intensity factor when hard
    double speechFactorFloor = 0.97;
    double movementCapHard = 0.35;
    double beamSpreadCapHard = 0.5;
    double frontCapHard = 0.45;
    double centerCapHard = 0.5;
    double strobeCapHardHz = 1.5;  // flashing cap when hard
    double modifierBoost = 0.25;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct RevolveInput {
    double revolveRpm = -1;  // [0,6] caller-reported revolve speed, rpm
    double riderShare = -1;  // [0,1] share of cast reported riding the revolve
};

struct RevolveVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double movementCap = 1.0;
    double beamSpreadCap = 1.0;
    double frontCap = 1.0;
    double centerCap = 1.0;
    double strobeCapHz = -1;  // -1 = no revolve strobe cap
};

// Pure revolve arithmetic for one report (no state).
RevolveVerdict revolveVerdict(const RevolveInput& in, const RevolveConfig& cfg = {});

struct RevolveState {
    double observedSec = 0;
    double revolveSec = 0;
    double severeSec = 0;
    double peakRevolveRpm = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class RevolveGuard {
public:
    explicit RevolveGuard(RevolveConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : RevolveConfig{}) {}
    const RevolveConfig& config() const { return cfg_; }
    RevolveState state() const;
    struct Guarded {
        d2::Intent intent;
        RevolveVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const RevolveInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    RevolveState observe(d3::Situation19 kind, double dtSec,
                     const RevolveInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<RevolveGuard> parse(const std::string& text,
                                         RevolveConfig cfg = {},
                                         std::string* err = nullptr);
private:
    RevolveConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    RevolveState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director16
