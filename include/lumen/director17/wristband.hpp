#pragma once
// LUMEN director17 -- Audience LED-wristband share policy.
// Director16 asked who and what else is moving in the frame;
// director17 asks who else is carrying the show's light, text and
// music: surtitle text, the orchestra pit, audience wristbands and
// the followspot. WristbandGuard is parametric house policy over
// caller-reported facts (no sensor, meter, camera, survey or fixture
// is read, and no camera is required -- the report may come from the
// show caller or stay unknown):
// as the reported lit-wristband share of the audience climbs, audience
// wash, saturation, contrast and movement cap on a ramp so the house
// look stops washing out a coordinated wearable layer with escalation,
// flashing is capped when the wristbands dominate the room picture,
// and master intensity derates mildly with a speech floor. A reported
// synchronised share adds severity only alongside a non-zero wristband
// report. Unknown share is labelled, tightens nothing; synchronisation
// alone is not a measurement. This is NOT a wearable-hardware, RF or
// audience-behaviour assessment and nothing here drives, syncs or
// counts any wristband.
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

struct WristbandConfig {
    double soft = 0.25;  // primary report: caps begin
    double hard = 0.8;  // at/above: hard caps
    double factorHard = 0.9;  // intensity factor when hard
    double speechFactorFloor = 0.96;
    double audienceCapHard = 0.15;
    double saturationCapHard = 0.55;
    double contrastCapHard = 0.45;
    double movementCapHard = 0.5;
    double strobeCapHardHz = 2.0;  // flashing cap when hard
    double modifierBoost = 0.2;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct WristbandInput {
    double wristbandShare = -1;  // [0,1] share of audience reported wearing lit LED wristbands
    double syncShare = -1;  // [0,1] share of wristbands reported synchronised to the show
};

struct WristbandVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double audienceCap = 1.0;
    double saturationCap = 1.0;
    double contrastCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no wristband strobe cap
};

// Pure wristband arithmetic for one report (no state).
WristbandVerdict wristbandVerdict(const WristbandInput& in, const WristbandConfig& cfg = {});

struct WristbandState {
    double observedSec = 0;
    double wristbandSec = 0;
    double severeSec = 0;
    double peakWristbandShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class WristbandGuard {
public:
    explicit WristbandGuard(WristbandConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : WristbandConfig{}) {}
    const WristbandConfig& config() const { return cfg_; }
    WristbandState state() const;
    struct Guarded {
        d2::Intent intent;
        WristbandVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const WristbandInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    WristbandState observe(d3::Situation19 kind, double dtSec,
                     const WristbandInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<WristbandGuard> parse(const std::string& text,
                                         WristbandConfig cfg = {},
                                         std::string* err = nullptr);
private:
    WristbandConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    WristbandState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director17
