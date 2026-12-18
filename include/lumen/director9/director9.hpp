#pragma once
// Umbrella header + composed director9 pipeline (AI suggest/preview/
// apply-as-virtual-intent hook):
//   director8 preview (access / palette / plan / fatigue)
//   -> venue profile caps (theatre / broadcast / outdoor / ...)
//   -> look-to-look continuity (rise caps vs last granted look)
//   -> parametric energy gate (rig-capacity derate)
//   -> disturbance recovery hold (calm holding look, severe latch)
//   -> observe granted look (continuity reference + energy ledger).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// and no output-enable path exists in this module. The final intent
// never exceeds director8's final intent in intensity, strobe,
// movement speed/amplitude, audience/house weight, saturation or
// contrast; transitionSec may only grow (slower fade) and never for
// Emergency, house or blackout. Emergency and operator blackout pass
// through untouched, house is never dimmed.
#include "lumen/director9/continuity.hpp"
#include "lumen/director9/energy.hpp"
#include "lumen/director9/recovery.hpp"
#include "lumen/director9/venue.hpp"

namespace lumen::director9 {

struct Director9Config {
    d8::Director8Config director8;
    ContinuityConfig continuity;
    VenueConfig venue;
    EnergyConfig energy;
    RecoveryConfig recovery;
    bool enableContinuity = true;
    bool enableVenue = true;
    bool enableEnergy = true;
    bool enableRecovery = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director9 extras. input8 carries votes/access/holdSec
// through to director8 (holdSec also drives energy integration;
// < 0 derives dt from elapsed time, first tick 0). venueOverride
// replaces the configured venue for this tick only. disturbance
// reports an incident this tick; clearRecovery asks for an operator
// clear (operatorConfirmed is required to clear a severe latch).
struct Input9 {
    d8::Input8 input8;
    VenueKind9 venue = VenueKind9::Generic;
    bool venueOverride = false;
    Disturbance disturbance = Disturbance::None;
    bool clearRecovery = false;
    bool operatorConfirmed = false;
};

struct Preview9 {
    d8::Preview8 base;            // director8 result, untouched
    GuardedVenue venue;
    JumpReport jump;
    EnergyState energy;           // after observing this tick
    RecoveryState recovery;
    d2::Intent finalIntent;       // after director9 tightening
    std::vector<std::string> codes; // every director9 change, stable
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director9 {
public:
    explicit Director9(Director9Config cfg = {});
    const Director9Config& config() const { return cfg_; }
    d8::Director8& director8() { return dir8_; }
    const ContinuityGuard& continuity() const { return continuity_; }
    const EnergyLedger& energy() const { return energy_; }
    const RecoveryGuard& recovery() const { return recovery_; }
    VenueKind9 venue() const { return cfg_.venue.venue; }
    void setVenue(VenueKind9 v) { cfg_.venue.venue = v; }

    // Running order + teach hooks, forwarded to director8.
    bool setPlan(std::vector<d8::PlanCue> cues,
                 std::vector<std::string>* errors = nullptr) {
        return dir8_.setPlan(std::move(cues), errors);
    }
    void clearPlan() { dir8_.clearPlan(); }
    bool teach(d3::Situation19 kind, d7::TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return dir8_.teach(kind, verdict, nowMs, magnitude);
    }
    // Explicit operator clear of a recovery hold (severe needs
    // operatorConfirmed). The only way a severe latch releases.
    bool clearRecovery(std::int64_t nowMs, bool operatorConfirmed) {
        return recovery_.clear(nowMs, operatorConfirmed);
    }

    Preview9 preview(const d2::Situation& s, const d3::Signals3& sig,
                     const d2::TasteProfile& taste,
                     const d2::OperatorState& op, std::int64_t nowMs,
                     double songProgress = -1, double showProgress = -1,
                     const d5::SpatialInput& spatial = {},
                     const Input9& input = {});

    void reset();  // director8 + continuity + energy + clock cleared;
                   // venue, plan, teach calibration and any severe
                   // recovery latch survive (see recovery.hpp)
private:
    Director9Config cfg_;
    d8::Director8 dir8_;
    ContinuityGuard continuity_;
    EnergyLedger energy_;
    RecoveryGuard recovery_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director9 stage with key limits.
std::string coverageReport9();

} // namespace lumen::director9
