#pragma once
// Umbrella header + composed director14 pipeline (AI suggest /
// preview / apply-as-virtual-intent hook):
//   director13 preview (egress / heat / floor / acoustic)
//   -> family-audience guard (minors share / youngest age)
//   -> set reflectance guard (reflectance / glossy share)
//   -> airborne particulate guard (PM2.5 / airborne confetti)
//   -> wildlife sensitivity guard (sensitivity / distance)
//   -> observe granted look (all four ledgers).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// no age is checked, no set repainted, no air filtered and no
// habitat disturbed, and no output-enable path exists in this
// module. The final intent never exceeds director13's final intent
// in intensity, strobe, movement speed/amplitude, any zone weight,
// saturation, contrast, beamSpread or transitionSec. Emergency and
// operator blackout pass through untouched, house is never dimmed.
#include "lumen/director14/minors.hpp"
#include "lumen/director14/particulate.hpp"
#include "lumen/director14/reflectance.hpp"
#include "lumen/director14/wildlife.hpp"

namespace lumen::director14 {

struct Director14Config {
    d13::Director13Config director13;
    MinorsConfig minors;
    ReflectanceConfig reflectance;
    ParticulateConfig particulate;
    WildlifeConfig wildlife;
    bool enableMinors = true;
    bool enableReflectance = true;
    bool enableParticulate = true;
    bool enableWildlife = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director14 extras. input13 carries egress/heat/floor/
// acoustic plus (through it) spill/crowd/sfx/glare, weather/capture/
// supply/changeover, minute-of-day / ambient / haze refill /
// holdSec; holdSec also drives the director14 ledgers (< 0 derives
// dt from elapsed time, first tick 0). minors/reflectance/
// particulate/wildlife are caller-reported facts for this tick;
// their defaults are "unknown", which every stage labels and
// tightens nothing for.
struct Input14 {
    d13::Input13 input13;
    MinorsInput minors;
    ReflectanceInput reflectance;
    ParticulateInput particulate;
    WildlifeInput wildlife;
};

struct Preview14 {
    d13::Preview13 base;     // director13 result, untouched
    MinorsState minors;      // after observing this tick
    ReflectanceState reflectance;
    ParticulateState particulate;
    WildlifeState wildlife;
    d2::Intent finalIntent;  // after director14 tightening
    std::vector<std::string> codes;  // every director14 change
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director14 {
public:
    explicit Director14(Director14Config cfg = {});
    const Director14Config& config() const { return cfg_; }
    d13::Director13& director13() { return dir13_; }
    const MinorsGuard& minors() const { return minors_; }
    const ReflectanceGuard& reflectance() const { return reflectance_; }
    const ParticulateGuard& particulate() const { return particulate_; }
    const WildlifeGuard& wildlife() const { return wildlife_; }

    // Running order / teach / venue / recovery / rig health / crew
    // phase, forwarded to director13 (and through it to earlier
    // waves).
    bool setPlan(std::vector<d8::PlanCue> cues,
                 std::vector<std::string>* errors = nullptr) {
        return dir13_.setPlan(std::move(cues), errors);
    }
    void clearPlan() { dir13_.clearPlan(); }
    bool teach(d3::Situation19 kind, d7::TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return dir13_.teach(kind, verdict, nowMs, magnitude);
    }
    void setVenue(d9::VenueKind9 v) { dir13_.setVenue(v); }
    bool clearRecovery(std::int64_t nowMs, bool operatorConfirmed) {
        return dir13_.clearRecovery(nowMs, operatorConfirmed);
    }
    bool setZoneHealth(std::vector<d10::ZoneHealth> zones,
                       std::vector<std::string>* errors = nullptr) {
        return dir13_.setZoneHealth(std::move(zones), errors);
    }
    void clearZoneHealth() { dir13_.clearZoneHealth(); }
    bool setChangeoverPhase(d11::ChangeoverPhase p) {
        return dir13_.setChangeoverPhase(p);
    }

    Preview14 preview(const d2::Situation& s, const d3::Signals3& sig,
                      const d2::TasteProfile& taste,
                      const d2::OperatorState& op, std::int64_t nowMs,
                      double songProgress = -1, double showProgress = -1,
                      const d5::SpatialInput& spatial = {},
                      const Input14& input = {});

    void reset();  // director13 + minors/reflectance/particulate/
                   // wildlife ledgers + clock cleared; capture/
                   // curfew config, rig-health table, plan, teach
                   // calibration, crew phase handling and any
                   // severe recovery latch survive via director13
                   // (rig facts, not per-show state)
private:
    Director14Config cfg_;
    d13::Director13 dir13_;
    MinorsGuard minors_;
    ReflectanceGuard reflectance_;
    ParticulateGuard particulate_;
    WildlifeGuard wildlife_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director14 stage with limits.
std::string coverageReport14();

} // namespace lumen::director14
