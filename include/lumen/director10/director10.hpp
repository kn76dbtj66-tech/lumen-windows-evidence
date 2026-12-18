#pragma once
// Umbrella header + composed director10 pipeline (AI suggest/
// preview/apply-as-virtual-intent hook):
//   director9 preview (continuity / venue / energy / recovery)
//   -> fixture heat-soak derate (thermal)
//   -> neighbourhood curfew / spill clock (curfew)
//   -> atmosphere budget (haze)
//   -> degraded-rig guard (rig health, no compensation raises)
//   -> observe granted look (thermal integration + haze decay).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output
// anywhere, and no output-enable path exists in this module. The
// final intent never exceeds director9's final intent in
// intensity, strobe, movement speed/amplitude, any zone weight,
// saturation, contrast or transitionSec. Emergency and operator
// blackout pass through untouched, house is never dimmed.
#include "lumen/director10/curfew.hpp"
#include "lumen/director10/haze.hpp"
#include "lumen/director10/righealth.hpp"
#include "lumen/director10/thermal.hpp"

namespace lumen::director10 {

struct Director10Config {
    d9::Director9Config director9;
    ThermalConfig thermal;
    CurfewConfig curfew;
    HazeConfig haze;
    RigHealthConfig rigHealth;
    bool enableThermal = true;
    bool enableCurfew = true;
    bool enableHaze = true;
    bool enableRigHealth = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director10 extras. input9 carries venue/disturbance/
// holdSec through to director9 (holdSec also drives thermal/haze
// integration; < 0 derives dt from elapsed time, first tick 0).
// minuteOfDay is the caller-supplied local clock for the curfew
// stage (-1 = unknown, labelled, tightens nothing). ambientC
// overrides the thermal room temperature for this and later ticks
// when ambientOverride is set. hazeRefill is a caller-reported
// virtual hazer burst in [0,1] landing after this tick's decay.
struct Input10 {
    d9::Input9 input9;
    int minuteOfDay = -1;
    bool ambientOverride = false;
    double ambientC = 20.0;
    double hazeRefill = 0.0;
};

struct Preview10 {
    d9::Preview9 base;            // director9 result, untouched
    ThermalState thermal;         // after observing this tick
    CurfewVerdict curfew;
    HazeState haze;               // after observing this tick
    RigHealthReport rigHealth;
    d2::Intent finalIntent;       // after director10 tightening
    std::vector<std::string> codes;  // every director10 change
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director10 {
public:
    explicit Director10(Director10Config cfg = {});
    const Director10Config& config() const { return cfg_; }
    d9::Director9& director9() { return dir9_; }
    const ThermalGuard& thermal() const { return thermal_; }
    const HazeGuard& haze() const { return haze_; }
    const RigHealth& rigHealth() const { return rigHealth_; }

    // Running order / teach / venue / recovery, forwarded to
    // director9 (and through it to the earlier waves).
    bool setPlan(std::vector<d8::PlanCue> cues,
                 std::vector<std::string>* errors = nullptr) {
        return dir9_.setPlan(std::move(cues), errors);
    }
    void clearPlan() { dir9_.clearPlan(); }
    bool teach(d3::Situation19 kind, d7::TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return dir9_.teach(kind, verdict, nowMs, magnitude);
    }
    void setVenue(d9::VenueKind9 v) { dir9_.setVenue(v); }
    bool clearRecovery(std::int64_t nowMs, bool operatorConfirmed) {
        return dir9_.clearRecovery(nowMs, operatorConfirmed);
    }
    // Caller-reported rig health (validated as a whole; a
    // rejected table leaves the previous one in force).
    bool setZoneHealth(std::vector<ZoneHealth> zones,
                       std::vector<std::string>* errors = nullptr) {
        return rigHealth_.setZones(std::move(zones), errors);
    }
    void clearZoneHealth() { rigHealth_.clear(); }

    Preview10 preview(const d2::Situation& s, const d3::Signals3& sig,
                      const d2::TasteProfile& taste,
                      const d2::OperatorState& op, std::int64_t nowMs,
                      double songProgress = -1, double showProgress = -1,
                      const d5::SpatialInput& spatial = {},
                      const Input10& input = {});

    void reset();  // director9 + thermal + haze + clock cleared;
                   // curfew config, rig-health table, plan, teach
                   // calibration and any severe recovery latch
                   // survive (rig facts, not per-show state)
private:
    Director10Config cfg_;
    d9::Director9 dir9_;
    ThermalGuard thermal_;
    HazeGuard haze_;
    RigHealth rigHealth_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director10 stage with limits.
std::string coverageReport10();

} // namespace lumen::director10
