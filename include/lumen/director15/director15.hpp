#pragma once
// Umbrella header + composed director15 pipeline (AI suggest /
// preview / apply-as-virtual-intent hook):
//   director14 preview (minors / reflectance / particulate /
//   wildlife)
//   -> stage vibration guard (vibration / loose share)
//   -> humidity guard (relative humidity / condensation share)
//   -> screen guard (lit-screen share / screen brightness)
//   -> wardrobe guard (reflective share / UV-reactive share)
//   -> observe granted look (all four ledgers).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// no deck is braced, no air dried, no screen driven and no costume
// changed, and no output-enable path exists in this module. The
// final intent never exceeds director14's final intent in
// intensity, strobe, movement speed/amplitude, any zone weight,
// saturation, contrast, beamSpread or transitionSec. Emergency and
// operator blackout pass through untouched, house is never dimmed.
#include "lumen/director15/humidity.hpp"
#include "lumen/director15/screen.hpp"
#include "lumen/director15/vibration.hpp"
#include "lumen/director15/wardrobe.hpp"

namespace lumen::director15 {

struct Director15Config {
    d14::Director14Config director14;
    VibrationConfig vibration;
    HumidityConfig humidity;
    ScreenConfig screen;
    WardrobeConfig wardrobe;
    bool enableVibration = true;
    bool enableHumidity = true;
    bool enableScreen = true;
    bool enableWardrobe = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director15 extras. input14 carries minors/reflectance/
// particulate/wildlife plus (through it) egress/heat/floor/
// acoustic, spill/crowd/sfx/glare, weather/capture/supply/
// changeover, minute-of-day / ambient / haze refill / holdSec;
// holdSec also drives the director15 ledgers (< 0 derives dt from
// elapsed time, first tick 0). vibration/humidity/screen/wardrobe
// are caller-reported facts for this tick; their defaults are
// "unknown", which every stage labels and tightens nothing for.
struct Input15 {
    d14::Input14 input14;
    VibrationInput vibration;
    HumidityInput humidity;
    ScreenInput screen;
    WardrobeInput wardrobe;
};

struct Preview15 {
    d14::Preview14 base;  // director14 result, untouched
    VibrationState vibration;  // after observing this tick
    HumidityState humidity;
    ScreenState screen;
    WardrobeState wardrobe;
    d2::Intent finalIntent;  // after director15 tightening
    std::vector<std::string> codes;  // every director15 change
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director15 {
public:
    explicit Director15(Director15Config cfg = {});
    const Director15Config& config() const { return cfg_; }
    d14::Director14& director14() { return dir14_; }
    const VibrationGuard& vibration() const { return vibration_; }
    const HumidityGuard& humidity() const { return humidity_; }
    const ScreenGuard& screen() const { return screen_; }
    const WardrobeGuard& wardrobe() const { return wardrobe_; }

    // Running order / teach / venue / recovery / rig health / crew
    // phase, forwarded to director14 (and through it to earlier
    // waves).
    bool setPlan(std::vector<d8::PlanCue> cues,
                 std::vector<std::string>* errors = nullptr) {
        return dir14_.setPlan(std::move(cues), errors);
    }
    void clearPlan() { dir14_.clearPlan(); }
    bool teach(d3::Situation19 kind, d7::TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return dir14_.teach(kind, verdict, nowMs, magnitude);
    }
    void setVenue(d9::VenueKind9 v) { dir14_.setVenue(v); }
    bool clearRecovery(std::int64_t nowMs, bool operatorConfirmed) {
        return dir14_.clearRecovery(nowMs, operatorConfirmed);
    }
    bool setZoneHealth(std::vector<d10::ZoneHealth> zones,
                       std::vector<std::string>* errors = nullptr) {
        return dir14_.setZoneHealth(std::move(zones), errors);
    }
    void clearZoneHealth() { dir14_.clearZoneHealth(); }
    bool setChangeoverPhase(d11::ChangeoverPhase p) {
        return dir14_.setChangeoverPhase(p);
    }

    Preview15 preview(const d2::Situation& s, const d3::Signals3& sig,
                      const d2::TasteProfile& taste,
                      const d2::OperatorState& op, std::int64_t nowMs,
                      double songProgress = -1, double showProgress = -1,
                      const d5::SpatialInput& spatial = {},
                      const Input15& input = {});

    void reset();  // director14 + vibration/humidity/screen/
                   // wardrobe ledgers + clock cleared; capture/
                   // curfew config, rig-health table, plan, teach
                   // calibration, crew phase handling and any
                   // severe recovery latch survive via director14
                   // (rig facts, not per-show state)
private:
    Director15Config cfg_;
    d14::Director14 dir14_;
    VibrationGuard vibration_;
    HumidityGuard humidity_;
    ScreenGuard screen_;
    WardrobeGuard wardrobe_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director15 stage with limits.
std::string coverageReport15();

} // namespace lumen::director15
