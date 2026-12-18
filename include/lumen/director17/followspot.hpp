#pragma once
// LUMEN director17 -- Followspot-carried look policy.
// Director16 asked who and what else is moving in the frame;
// director17 asks who else is carrying the show's light, text and
// music: surtitle text, the orchestra pit, audience wristbands and
// the followspot. FollowspotGuard is parametric house policy over
// caller-reported facts (no sensor, meter, camera, survey or fixture
// is read, and no camera is required -- the report may come from the
// show caller or stay unknown):
// as the reported share of the look carried by followspots climbs,
// front and center wash, contrast and movement cap on a ramp so the
// general wash stops competing with the spot the audience is meant to
// follow, flashing is capped when the spot carries the moment, and
// master intensity derates with a speech floor. A reported
// solo-in-the-spot share adds severity only alongside a non-zero
// followspot report. Unknown share is labelled, tightens nothing; a
// solo alone is not a measurement. Tighten-only means this stage never
// raises or aims any followspot -- that stays with its operator. This
// is NOT a followspot-operation or performer-visibility certification
// and nothing here aims, irises or cues any spot.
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

struct FollowspotConfig {
    double soft = 0.2;  // primary report: caps begin
    double hard = 0.75;  // at/above: hard caps
    double factorHard = 0.88;  // intensity factor when hard
    double speechFactorFloor = 0.95;
    double frontCapHard = 0.3;
    double centerCapHard = 0.4;
    double contrastCapHard = 0.5;
    double movementCapHard = 0.4;
    double strobeCapHardHz = 1.5;  // flashing cap when hard
    double modifierBoost = 0.25;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct FollowspotInput {
    double followspotShare = -1;  // [0,1] reported share of the look carried by followspots
    double soloShare = -1;  // [0,1] share of this moment reported as a solo in the spot
};

struct FollowspotVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double frontCap = 1.0;
    double centerCap = 1.0;
    double contrastCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no followspot strobe cap
};

// Pure followspot arithmetic for one report (no state).
FollowspotVerdict followspotVerdict(const FollowspotInput& in, const FollowspotConfig& cfg = {});

struct FollowspotState {
    double observedSec = 0;
    double followspotSec = 0;
    double severeSec = 0;
    double peakFollowspotShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class FollowspotGuard {
public:
    explicit FollowspotGuard(FollowspotConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : FollowspotConfig{}) {}
    const FollowspotConfig& config() const { return cfg_; }
    FollowspotState state() const;
    struct Guarded {
        d2::Intent intent;
        FollowspotVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const FollowspotInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    FollowspotState observe(d3::Situation19 kind, double dtSec,
                     const FollowspotInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<FollowspotGuard> parse(const std::string& text,
                                         FollowspotConfig cfg = {},
                                         std::string* err = nullptr);
private:
    FollowspotConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    FollowspotState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director17
