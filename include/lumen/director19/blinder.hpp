#pragma once
// LUMEN director19 -- Audience blinder policy.
// Director18 asked what in the set itself is carrying or scattering
// the light; director19 asks what is shaping the beam itself: gobo
// texture, blacklight fluorescence, audience blinders and
// searchlight beams. BlinderGuard is parametric house policy over
// caller-reported facts (no sensor, meter, camera, survey or
// fixture is read, and no camera is required -- the report may come
// from the show caller or stay unknown): as the reported share of
// the look carried by audience blinders climbs, audience and front
// wash, contrast and movement cap on a ramp so the rig does not
// stack more audience-facing light on top of the blinders, flashing
// is capped hard when blinders dominate, and master intensity
// derates with a speech floor. A reported sustained (held, not
// momentary-hit) share adds severity only alongside a non-zero
// blinder share. (Glare in director12 is unwanted spill; this is
// the intentional audience-facing blinder share.) Unknown primary
// report is labelled, tightens nothing; the modifier alone is not a
// measurement. Tighten-only means this stage never fires or raises
// any blinder -- that demand stays with the operator upstream. This
// is NOT an audience-exposure or photosensitivity certification and
// nothing here lights any blinder.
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

struct BlinderConfig {
    double soft = 0.1;  // primary report: caps begin
    double hard = 0.55;  // at/above: hard caps
    double factorHard = 0.88;  // intensity factor when hard
    double speechFactorFloor = 0.95;
    double audienceCapHard = 0.2;
    double frontCapHard = 0.35;
    double contrastCapHard = 0.45;
    double movementCapHard = 0.4;
    double strobeCapHardHz = 0.5;  // flashing cap when hard
    double modifierBoost = 0.3;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct BlinderInput {
    double blinderShare = -1;  // [0,1] reported share of the look carried by audience blinders
    double sustainedShare = -1;  // [0,1] share of the blinder look reported sustained (held, not a momentary hit) this moment
};

struct BlinderVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double audienceCap = 1.0;
    double frontCap = 1.0;
    double contrastCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no blinder strobe cap
};

// Pure blinder arithmetic for one report (no state).
BlinderVerdict blinderVerdict(const BlinderInput& in, const BlinderConfig& cfg = {});

struct BlinderState {
    double observedSec = 0;
    double blinderSec = 0;
    double severeSec = 0;
    double peakBlinderShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class BlinderGuard {
public:
    explicit BlinderGuard(BlinderConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : BlinderConfig{}) {}
    const BlinderConfig& config() const { return cfg_; }
    BlinderState state() const;
    struct Guarded {
        d2::Intent intent;
        BlinderVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const BlinderInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    BlinderState observe(d3::Situation19 kind, double dtSec,
                     const BlinderInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<BlinderGuard> parse(const std::string& text,
                                         BlinderConfig cfg = {},
                                         std::string* err = nullptr);
private:
    BlinderConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    BlinderState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director19
