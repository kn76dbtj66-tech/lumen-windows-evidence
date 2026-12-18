#pragma once
// Umbrella header + composed director12 pipeline (AI suggest /
// preview / apply-as-virtual-intent hook):
//   director11 preview (weather / capture / supply / changeover)
//   -> neighbour spill guard (receptor distance / sky glow)
//   -> crowd density guard (occupancy / density)
//   -> stage-effect window guard (pyro / flame / cryo / confetti)
//   -> performer glare guard (front-throw eye-line angle)
//   -> observe granted look (spill + crowd + sfx + glare ledgers).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// no effect is fired or controlled, and no output-enable path exists
// in this module. The final intent never exceeds director11's final
// intent in intensity, strobe, movement speed/amplitude, any zone
// weight, saturation, contrast, beamSpread or transitionSec.
// Emergency and operator blackout pass through untouched, house is
// never dimmed.
#include "lumen/director12/crowd.hpp"
#include "lumen/director12/glare.hpp"
#include "lumen/director12/sfx.hpp"
#include "lumen/director12/spill.hpp"

namespace lumen::director12 {

struct Director12Config {
    d11::Director11Config director11;
    SpillConfig spill;
    CrowdConfig crowd;
    SfxConfig sfx;
    GlareConfig glare;
    bool enableSpill = true;
    bool enableCrowd = true;
    bool enableSfx = true;
    bool enableGlare = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director12 extras. input11 carries weather/capture/
// supply/changeover plus (through it) minute-of-day / ambient /
// haze refill / holdSec; holdSec also drives the director12
// ledgers (< 0 derives dt from elapsed time, first tick 0).
// spill/crowd/sfx/glare are caller-reported facts for this tick;
// their defaults are "unknown", which every stage labels and
// tightens nothing for.
struct Input12 {
    d11::Input11 input11;
    SpillInput spill;
    CrowdInput crowd;
    SfxInput sfx;
    GlareInput glare;
};

struct Preview12 {
    d11::Preview11 base;     // director11 result, untouched
    SpillState spill;        // after observing this tick
    CrowdState crowd;        // after observing this tick
    SfxState sfx;            // after observing this tick
    GlareState glare;        // after observing this tick
    d2::Intent finalIntent;  // after director12 tightening
    std::vector<std::string> codes;  // every director12 change
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director12 {
public:
    explicit Director12(Director12Config cfg = {});
    const Director12Config& config() const { return cfg_; }
    d11::Director11& director11() { return dir11_; }
    const SpillGuard& spill() const { return spill_; }
    const CrowdGuard& crowd() const { return crowd_; }
    const SfxGuard& sfx() const { return sfx_; }
    const GlareGuard& glare() const { return glare_; }

    // Running order / teach / venue / recovery / rig health / crew
    // phase, forwarded to director11 (and through it to earlier
    // waves).
    bool setPlan(std::vector<d8::PlanCue> cues,
                 std::vector<std::string>* errors = nullptr) {
        return dir11_.setPlan(std::move(cues), errors);
    }
    void clearPlan() { dir11_.clearPlan(); }
    bool teach(d3::Situation19 kind, d7::TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return dir11_.teach(kind, verdict, nowMs, magnitude);
    }
    void setVenue(d9::VenueKind9 v) { dir11_.setVenue(v); }
    bool clearRecovery(std::int64_t nowMs, bool operatorConfirmed) {
        return dir11_.clearRecovery(nowMs, operatorConfirmed);
    }
    bool setZoneHealth(std::vector<d10::ZoneHealth> zones,
                       std::vector<std::string>* errors = nullptr) {
        return dir11_.setZoneHealth(std::move(zones), errors);
    }
    void clearZoneHealth() { dir11_.clearZoneHealth(); }
    bool setChangeoverPhase(d11::ChangeoverPhase p) {
        return dir11_.setChangeoverPhase(p);
    }

    Preview12 preview(const d2::Situation& s, const d3::Signals3& sig,
                      const d2::TasteProfile& taste,
                      const d2::OperatorState& op, std::int64_t nowMs,
                      double songProgress = -1, double showProgress = -1,
                      const d5::SpatialInput& spatial = {},
                      const Input12& input = {});

    void reset();  // director11 + spill/crowd/sfx/glare ledgers +
                   // clock cleared; capture/curfew config, rig-
                   // health table, plan, teach calibration, crew
                   // phase handling and any severe recovery latch
                   // survive via director11 (rig facts, not
                   // per-show state)
private:
    Director12Config cfg_;
    d11::Director11 dir11_;
    SpillGuard spill_;
    CrowdGuard crowd_;
    SfxGuard sfx_;
    GlareGuard glare_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director12 stage with limits.
std::string coverageReport12();

} // namespace lumen::director12
