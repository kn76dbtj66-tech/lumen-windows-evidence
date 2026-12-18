#pragma once
// Umbrella header + composed director8 pipeline (AI suggest/preview/
// apply-as-virtual-intent hook):
//   director7 preview (consensus / calibration / budget)
//   -> audience accessibility caps (relaxed / strict / low-vision)
//   -> palette legibility (clash caps, monotony desaturation)
//   -> show-plan adherence (cue caps, deviation tightening)
//   -> visual-fatigue gate (streak derate, rest latch)
//   -> observe granted look (palette memory + fatigue streak).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// and no output-enable path exists in this module. The final intent
// never exceeds director7's final intent in intensity, strobe,
// movement speed/amplitude, audience/house weight, saturation or
// contrast; transitionSec may only grow (slower fade) and never for
// Emergency, house or blackout. Emergency and operator blackout pass
// through untouched, house is never dimmed.
#include "lumen/director8/access.hpp"
#include "lumen/director8/fatigue.hpp"
#include "lumen/director8/palette.hpp"
#include "lumen/director8/plan.hpp"

namespace lumen::director8 {

struct Director8Config {
    d7::Director7Config director7;
    AccessConfig access;
    AccessNeeds accessNeeds;      // house policy for this performance
    PaletteConfig palette;
    PlanConfig plan;
    FatigueConfig fatigue;
    bool enableAccess = true;
    bool enablePalette = true;
    bool enablePlan = true;
    bool enableFatigue = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director8 extras. input7 carries votes + holdSec through
// to director7 (holdSec also drives fatigue integration; < 0 derives
// dt from elapsed time, first tick 0). accessOverride replaces the
// configured needs for this tick only (a relaxed matinee after a
// standard evening needs no rebuild).
struct Input8 {
    d7::Input7 input7;
    AccessNeeds access;
    bool accessOverride = false;
};

struct Preview8 {
    d7::Preview7 base;            // director7 result, untouched
    GuardedAccess access;
    PaletteReport palette;
    MonotonyReport monotony;
    PlanVerdict plan;
    FatigueState fatigue;         // after observing this tick
    d2::Intent finalIntent;       // after director8 tightening
    std::vector<std::string> codes; // every director8 change, stable
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director8 {
public:
    explicit Director8(Director8Config cfg = {});
    const Director8Config& config() const { return cfg_; }
    d7::Director7& director7() { return dir7_; }
    const ShowPlan& plan() const { return plan_; }
    const VisualFatigue& fatigue() const { return fatigue_; }
    const PaletteMemory& paletteMemory() const { return palette_; }

    // Load/replace the running order (validated; old plan survives a
    // rejected load). The plan survives reset() — it is tonight's
    // running order, not per-show state — clearPlan() removes it.
    bool setPlan(std::vector<PlanCue> cues,
                 std::vector<std::string>* errors = nullptr) {
        return plan_.setCues(std::move(cues), errors);
    }
    void clearPlan() { plan_.clear(); }

    Preview8 preview(const d2::Situation& s, const d3::Signals3& sig,
                     const d2::TasteProfile& taste,
                     const d2::OperatorState& op, std::int64_t nowMs,
                     double songProgress = -1, double showProgress = -1,
                     const d5::SpatialInput& spatial = {},
                     const Input8& input = {});

    // Teach hook, forwarded to director7 calibration.
    bool teach(d3::Situation19 kind, d7::TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return dir7_.teach(kind, verdict, nowMs, magnitude);
    }

    void reset();  // director7 + palette + fatigue + clock cleared;
                   // plan and teach calibration survive (see above)
private:
    Director8Config cfg_;
    d7::Director7 dir7_;
    ShowPlan plan_;
    VisualFatigue fatigue_;
    PaletteMemory palette_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director8 stage with key limits.
std::string coverageReport8();

} // namespace lumen::director8
