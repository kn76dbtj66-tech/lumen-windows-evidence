#pragma once
// LUMEN director19 -- Blacklight/UV fluorescence policy.
// Director18 asked what in the set itself is carrying or scattering
// the light; director19 asks what is shaping the beam itself: gobo
// texture, blacklight fluorescence, audience blinders and
// searchlight beams. BlacklightGuard is parametric house policy
// over caller-reported facts (no sensor, meter, camera, survey or
// fixture is read, and no camera is required -- the report may come
// from the show caller or stay unknown): as the reported share of
// the look carried by blacklight/UV fluorescence climbs, front
// wash, saturation, contrast and movement cap on a ramp so visible
// wash does not drown the fluorescent glow, flashing is capped when
// fluorescence dominates, and master intensity derates mildly with
// a speech floor. A reported fluorescent-material share adds
// severity only alongside a non-zero blacklight share. (Wardrobe /
// reflectance in director15/14 model costume material response, not
// UV-source reliance.) Unknown primary report is labelled,
// tightens nothing; the modifier alone is not a measurement.
// Tighten-only means this stage never raises any UV source -- that
// demand stays with the operator upstream. This is NOT a UV-safety,
// exposure or materials certification and nothing here emits UV.
// Demo / virtual only: intents are data for the visualizer and
// channel monitor -- no DMX, network or hardware output, and no
// output-enable path exists here. Every director19 stage only
// tightens what director18 granted. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held.
#include "lumen/director18/director18.hpp"
#include <optional>

namespace lumen::director19 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d18 = lumen::director18;

struct BlacklightConfig {
    double soft = 0.1;  // primary report: caps begin
    double hard = 0.6;  // at/above: hard caps
    double factorHard = 0.92;  // intensity factor when hard
    double speechFactorFloor = 0.97;
    double frontCapHard = 0.3;
    double saturationCapHard = 0.5;
    double contrastCapHard = 0.5;
    double movementCapHard = 0.45;
    double strobeCapHardHz = 1.0;  // flashing cap when hard
    double modifierBoost = 0.25;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct BlacklightInput {
    double blacklightShare = -1;  // [0,1] reported share of the look carried by blacklight/UV fluorescence
    double fluorescentShare = -1;  // [0,1] share of performers/set reported in fluorescent material this moment
};

struct BlacklightVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double frontCap = 1.0;
    double saturationCap = 1.0;
    double contrastCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no blacklight strobe cap
};

// Pure blacklight arithmetic for one report (no state).
BlacklightVerdict blacklightVerdict(const BlacklightInput& in, const BlacklightConfig& cfg = {});

struct BlacklightState {
    double observedSec = 0;
    double blacklightSec = 0;
    double severeSec = 0;
    double peakBlacklightShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class BlacklightGuard {
public:
    explicit BlacklightGuard(BlacklightConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : BlacklightConfig{}) {}
    const BlacklightConfig& config() const { return cfg_; }
    BlacklightState state() const;
    struct Guarded {
        d2::Intent intent;
        BlacklightVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const BlacklightInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    BlacklightState observe(d3::Situation19 kind, double dtSec,
                     const BlacklightInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<BlacklightGuard> parse(const std::string& text,
                                         BlacklightConfig cfg = {},
                                         std::string* err = nullptr);
private:
    BlacklightConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    BlacklightState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director19
