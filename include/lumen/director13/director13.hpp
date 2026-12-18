#pragma once
// Umbrella header + composed director13 pipeline (AI suggest /
// preview / apply-as-virtual-intent hook):
//   director12 preview (spill / crowd / sfx / glare)
//   -> egress route guard (exit clear fraction / blocked / aisle)
//   -> audience heat guard (heat index + humidity)
//   -> stage-floor guard (condition / friction / dance load)
//   -> boundary acoustic guard (SPL vs caller limit / bass share)
//   -> observe granted look (egress + heat + floor + acoustic
//      ledgers).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// no door is opened, no room cooled, no floor dried and no PA turned
// down, and no output-enable path exists in this module. The final
// intent never exceeds director12's final intent in intensity,
// strobe, movement speed/amplitude, any zone weight, saturation,
// contrast, beamSpread or transitionSec. Emergency and operator
// blackout pass through untouched, house is never dimmed.
#include "lumen/director13/acoustic.hpp"
#include "lumen/director13/egress.hpp"
#include "lumen/director13/floor.hpp"
#include "lumen/director13/heat.hpp"

namespace lumen::director13 {

struct Director13Config {
    d12::Director12Config director12;
    EgressConfig egress;
    HeatConfig heat;
    FloorConfig floor;
    AcousticConfig acoustic;
    bool enableEgress = true;
    bool enableHeat = true;
    bool enableFloor = true;
    bool enableAcoustic = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director13 extras. input12 carries spill/crowd/sfx/glare
// plus (through it) weather/capture/supply/changeover, minute-of-day
// / ambient / haze refill / holdSec; holdSec also drives the
// director13 ledgers (< 0 derives dt from elapsed time, first tick
// 0). egress/heat/floor/acoustic are caller-reported facts for this
// tick; their defaults are "unknown", which every stage labels and
// tightens nothing for.
struct Input13 {
    d12::Input12 input12;
    EgressInput egress;
    HeatInput heat;
    FloorInput floor;
    AcousticInput acoustic;
};

struct Preview13 {
    d12::Preview12 base;     // director12 result, untouched
    EgressState egress;      // after observing this tick
    HeatState heat;          // after observing this tick
    FloorState floor;        // after observing this tick
    AcousticState acoustic;  // after observing this tick
    d2::Intent finalIntent;  // after director13 tightening
    std::vector<std::string> codes;  // every director13 change
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director13 {
public:
    explicit Director13(Director13Config cfg = {});
    const Director13Config& config() const { return cfg_; }
    d12::Director12& director12() { return dir12_; }
    const EgressGuard& egress() const { return egress_; }
    const HeatGuard& heat() const { return heat_; }
    const FloorGuard& floor() const { return floor_; }
    const AcousticGuard& acoustic() const { return acoustic_; }

    // Running order / teach / venue / recovery / rig health / crew
    // phase, forwarded to director12 (and through it to earlier
    // waves).
    bool setPlan(std::vector<d8::PlanCue> cues,
                 std::vector<std::string>* errors = nullptr) {
        return dir12_.setPlan(std::move(cues), errors);
    }
    void clearPlan() { dir12_.clearPlan(); }
    bool teach(d3::Situation19 kind, d7::TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return dir12_.teach(kind, verdict, nowMs, magnitude);
    }
    void setVenue(d9::VenueKind9 v) { dir12_.setVenue(v); }
    bool clearRecovery(std::int64_t nowMs, bool operatorConfirmed) {
        return dir12_.clearRecovery(nowMs, operatorConfirmed);
    }
    bool setZoneHealth(std::vector<d10::ZoneHealth> zones,
                       std::vector<std::string>* errors = nullptr) {
        return dir12_.setZoneHealth(std::move(zones), errors);
    }
    void clearZoneHealth() { dir12_.clearZoneHealth(); }
    bool setChangeoverPhase(d11::ChangeoverPhase p) {
        return dir12_.setChangeoverPhase(p);
    }

    Preview13 preview(const d2::Situation& s, const d3::Signals3& sig,
                      const d2::TasteProfile& taste,
                      const d2::OperatorState& op, std::int64_t nowMs,
                      double songProgress = -1, double showProgress = -1,
                      const d5::SpatialInput& spatial = {},
                      const Input13& input = {});

    void reset();  // director12 + egress/heat/floor/acoustic ledgers
                   // + clock cleared; capture/curfew config, rig-
                   // health table, plan, teach calibration, crew
                   // phase handling and any severe recovery latch
                   // survive via director12 (rig facts, not
                   // per-show state)
private:
    Director13Config cfg_;
    d12::Director12 dir12_;
    EgressGuard egress_;
    HeatGuard heat_;
    FloorGuard floor_;
    AcousticGuard acoustic_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director13 stage with limits.
std::string coverageReport13();

} // namespace lumen::director13
