#pragma once
// Umbrella header + composed director17 pipeline (AI suggest /
// preview / apply-as-virtual-intent hook):
//   director16 preview (phoneglow / signer / aerial / revolve)
//   -> surtitle guard (text prominence / reading share)
//   -> pit guard (pit occupancy / score-reading share)
//   -> wristband guard (lit-wristband share / sync share)
//   -> followspot guard (spot-carried share / solo share)
//   -> observe granted look (all four ledgers).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// no text is displayed, no musician lit, no wristband driven and no
// followspot aimed, and no output-enable path exists in this module.
// Camera optional throughout: every director17 fact is
// caller-reported or unknown, never sensed. The final intent never
// exceeds director16's final intent in intensity, strobe, movement
// speed/amplitude, any zone weight, saturation, contrast,
// beamSpread or transitionSec. Emergency and operator blackout pass
// through untouched, house is never dimmed.
#include "lumen/director17/followspot.hpp"
#include "lumen/director17/pit.hpp"
#include "lumen/director17/surtitle.hpp"
#include "lumen/director17/wristband.hpp"

namespace lumen::director17 {

struct Director17Config {
    d16::Director16Config director16;
    SurtitleConfig surtitle;
    PitConfig pit;
    WristbandConfig wristband;
    FollowspotConfig followspot;
    bool enableSurtitle = true;
    bool enablePit = true;
    bool enableWristband = true;
    bool enableFollowspot = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director17 extras. input16 carries phoneglow/signer/
// aerial/revolve plus (through it) vibration/humidity/screen/
// wardrobe, minors/reflectance/particulate/wildlife, egress/heat/
// floor/acoustic, spill/crowd/sfx/glare, weather/capture/supply/
// changeover, minute-of-day / ambient / haze refill / holdSec;
// holdSec also drives the director17 ledgers (< 0 derives dt from
// elapsed time, first tick 0).
// surtitle/pit/wristband/followspot are caller-reported facts for
// this tick; their defaults are "unknown", which every stage labels
// and tightens nothing for. No camera is required to report them.
struct Input17 {
    d16::Input16 input16;
    SurtitleInput surtitle;
    PitInput pit;
    WristbandInput wristband;
    FollowspotInput followspot;
};

struct Preview17 {
    d16::Preview16 base;  // director16 result, untouched
    SurtitleState surtitle;  // after observing this tick
    PitState pit;
    WristbandState wristband;
    FollowspotState followspot;
    d2::Intent finalIntent;  // after director17 tightening
    std::vector<std::string> codes;  // every director17 change
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director17 {
public:
    explicit Director17(Director17Config cfg = {});
    const Director17Config& config() const { return cfg_; }
    d16::Director16& director16() { return dir16_; }
    const SurtitleGuard& surtitle() const { return surtitle_; }
    const PitGuard& pit() const { return pit_; }
    const WristbandGuard& wristband() const { return wristband_; }
    const FollowspotGuard& followspot() const { return followspot_; }

    // Running order / teach / venue / recovery / rig health / crew
    // phase, forwarded to director16 (and through it to earlier
    // waves).
    bool setPlan(std::vector<d8::PlanCue> cues,
                 std::vector<std::string>* errors = nullptr) {
        return dir16_.setPlan(std::move(cues), errors);
    }
    void clearPlan() { dir16_.clearPlan(); }
    bool teach(d3::Situation19 kind, d7::TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return dir16_.teach(kind, verdict, nowMs, magnitude);
    }
    void setVenue(d9::VenueKind9 v) { dir16_.setVenue(v); }
    bool clearRecovery(std::int64_t nowMs, bool operatorConfirmed) {
        return dir16_.clearRecovery(nowMs, operatorConfirmed);
    }
    bool setZoneHealth(std::vector<d10::ZoneHealth> zones,
                       std::vector<std::string>* errors = nullptr) {
        return dir16_.setZoneHealth(std::move(zones), errors);
    }
    void clearZoneHealth() { dir16_.clearZoneHealth(); }
    bool setChangeoverPhase(d11::ChangeoverPhase p) {
        return dir16_.setChangeoverPhase(p);
    }

    Preview17 preview(const d2::Situation& s, const d3::Signals3& sig,
                      const d2::TasteProfile& taste,
                      const d2::OperatorState& op, std::int64_t nowMs,
                      double songProgress = -1, double showProgress = -1,
                      const d5::SpatialInput& spatial = {},
                      const Input17& input = {});

    void reset();  // director16 + surtitle/pit/wristband/followspot
                   // ledgers + clock cleared; capture/curfew
                   // config, rig-health table, plan, teach
                   // calibration, crew phase handling and any
                   // severe recovery latch survive via director16
                   // (rig facts, not per-show state)
private:
    Director17Config cfg_;
    d16::Director16 dir16_;
    SurtitleGuard surtitle_;
    PitGuard pit_;
    WristbandGuard wristband_;
    FollowspotGuard followspot_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director17 stage with limits.
std::string coverageReport17();

} // namespace lumen::director17
