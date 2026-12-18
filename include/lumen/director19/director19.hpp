#pragma once
// Umbrella header + composed director19 pipeline (AI suggest /
// preview / apply-as-virtual-intent hook):
//   director18 preview (scrim / practical / mirrorball / footlight)
//   -> gobo guard (gobo share / animated share)
//   -> blacklight guard (blacklight share / fluorescent share)
//   -> blinder guard (blinder share / sustained share)
//   -> searchlight guard (searchlight share / sweep share)
//   -> observe granted look (all four ledgers).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// no gobo inserted or rotated, no UV emitted, no blinder fired and
// no searchlight lit or swept, and no output-enable path exists in
// this module. Camera optional throughout: every director19 fact is
// caller-reported or unknown, never sensed. The final intent never
// exceeds director18's final intent in intensity, strobe, movement
// speed/amplitude, any zone weight, saturation, contrast,
// beamSpread or transitionSec. Emergency and operator blackout pass
// through untouched, house is never dimmed.
#include "lumen/director19/blacklight.hpp"
#include "lumen/director19/blinder.hpp"
#include "lumen/director19/gobo.hpp"
#include "lumen/director19/searchlight.hpp"

namespace lumen::director19 {

struct Director19Config {
    d18::Director18Config director18;
    GoboConfig gobo;
    BlacklightConfig blacklight;
    BlinderConfig blinder;
    SearchlightConfig searchlight;
    bool enableGobo = true;
    bool enableBlacklight = true;
    bool enableBlinder = true;
    bool enableSearchlight = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director19 extras. input18 carries scrim/practical/
// mirrorball/footlight plus (through it) surtitle/pit/wristband/
// followspot, phoneglow/signer/aerial/
// revolve, vibration/humidity/screen/wardrobe, minors/reflectance/
// particulate/wildlife, egress/heat/floor/acoustic, spill/crowd/
// sfx/glare, weather/capture/supply/changeover, minute-of-day /
// ambient / haze refill / holdSec; holdSec also drives the
// director19 ledgers (< 0 derives dt from elapsed time, first
// tick 0). gobo/blacklight/blinder/searchlight are caller-reported
// facts for this tick; their defaults are "unknown", which every
// stage labels and tightens nothing for. No camera is required.
struct Input19 {
    d18::Input18 input18;
    GoboInput gobo;
    BlacklightInput blacklight;
    BlinderInput blinder;
    SearchlightInput searchlight;
};

struct Preview19 {
    d18::Preview18 base;  // director18 result, untouched
    GoboState gobo;  // after observing this tick
    BlacklightState blacklight;
    BlinderState blinder;
    SearchlightState searchlight;
    d2::Intent finalIntent;  // after director19 tightening
    std::vector<std::string> codes;  // every director19 change
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director19 {
public:
    explicit Director19(Director19Config cfg = {});
    const Director19Config& config() const { return cfg_; }
    d18::Director18& director18() { return dir18_; }
    const GoboGuard& gobo() const { return gobo_; }
    const BlacklightGuard& blacklight() const { return blacklight_; }
    const BlinderGuard& blinder() const { return blinder_; }
    const SearchlightGuard& searchlight() const { return searchlight_; }

    // Running order / teach / venue / recovery / rig health / crew
    // phase, forwarded to director18 (and through it to earlier
    // waves).
    bool setPlan(std::vector<d8::PlanCue> cues,
                 std::vector<std::string>* errors = nullptr) {
        return dir18_.setPlan(std::move(cues), errors);
    }
    void clearPlan() { dir18_.clearPlan(); }
    bool teach(d3::Situation19 kind, d7::TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return dir18_.teach(kind, verdict, nowMs, magnitude);
    }
    void setVenue(d9::VenueKind9 v) { dir18_.setVenue(v); }
    bool clearRecovery(std::int64_t nowMs, bool operatorConfirmed) {
        return dir18_.clearRecovery(nowMs, operatorConfirmed);
    }
    bool setZoneHealth(std::vector<d10::ZoneHealth> zones,
                       std::vector<std::string>* errors = nullptr) {
        return dir18_.setZoneHealth(std::move(zones), errors);
    }
    void clearZoneHealth() { dir18_.clearZoneHealth(); }
    bool setChangeoverPhase(d11::ChangeoverPhase p) {
        return dir18_.setChangeoverPhase(p);
    }

    Preview19 preview(const d2::Situation& s, const d3::Signals3& sig,
                      const d2::TasteProfile& taste,
                      const d2::OperatorState& op, std::int64_t nowMs,
                      double songProgress = -1, double showProgress = -1,
                      const d5::SpatialInput& spatial = {},
                      const Input19& input = {});

    void reset();  // director18 + gobo/blacklight/blinder/
                   // searchlight ledgers + clock cleared; capture/
                   // curfew config, rig-health table, plan, teach
                   // calibration, crew phase handling and any
                   // severe recovery latch survive via director18
                   // (rig facts, not per-show state)
private:
    Director19Config cfg_;
    d18::Director18 dir18_;
    GoboGuard gobo_;
    BlacklightGuard blacklight_;
    BlinderGuard blinder_;
    SearchlightGuard searchlight_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director19 stage with limits.
std::string coverageReport19();

} // namespace lumen::director19
