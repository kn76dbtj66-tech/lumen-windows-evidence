#pragma once
// Umbrella header + composed director11 pipeline (AI suggest/
// preview/apply-as-virtual-intent hook):
//   director10 preview (thermal / curfew / haze / rig health)
//   -> outdoor weather guard (wind / rain / lightning)
//   -> camera capture guard (fps alias / mains / SDR / LED wall)
//   -> power-supply guard (brownout / generator / finite reserve)
//   -> changeover crew guard (work light / overrun)
//   -> observe granted look (weather + supply + changeover ledgers).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output
// anywhere, and no output-enable path exists in this module. The
// final intent never exceeds director10's final intent in
// intensity, strobe, movement speed/amplitude, any zone weight,
// saturation, contrast or transitionSec. Emergency and operator
// blackout pass through untouched, house is never dimmed.
#include "lumen/director11/capture.hpp"
#include "lumen/director11/changeover.hpp"
#include "lumen/director11/supply.hpp"
#include "lumen/director11/weather.hpp"

namespace lumen::director11 {

struct Director11Config {
    d10::Director10Config director10;
    WeatherConfig weather;
    CaptureConfig capture;
    SupplyConfig supply;
    ChangeoverConfig changeover;
    bool enableWeather = true;
    bool enableCapture = true;
    bool enableSupply = true;
    bool enableChangeover = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director11 extras. input10 carries minute-of-day /
// ambient / haze refill / holdSec through to director10 (holdSec
// also drives the director11 ledgers; < 0 derives dt from elapsed
// time, first tick 0). weather/capture/supply/changeover are
// caller-reported facts for this tick; their defaults are
// "unknown", which every stage labels and tightens nothing for.
struct Input11 {
    d10::Input10 input10;
    WeatherInput weather;
    CaptureInput capture;
    SupplyInput supply;
    ChangeoverInput changeover;
};

struct Preview11 {
    d10::Preview10 base;          // director10 result, untouched
    WeatherState weather;         // after observing this tick
    CaptureVerdict capture;
    SupplyState supply;           // after observing this tick
    ChangeoverState changeover;   // after observing this tick
    d2::Intent finalIntent;       // after director11 tightening
    std::vector<std::string> codes;  // every director11 change
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director11 {
public:
    explicit Director11(Director11Config cfg = {});
    const Director11Config& config() const { return cfg_; }
    d10::Director10& director10() { return dir10_; }
    const WeatherGuard& weather() const { return weather_; }
    const SupplyGuard& supply() const { return supply_; }
    const ChangeoverGuard& changeover() const { return changeover_; }

    // Running order / teach / venue / recovery / rig health,
    // forwarded to director10 (and through it to earlier waves).
    bool setPlan(std::vector<d8::PlanCue> cues,
                 std::vector<std::string>* errors = nullptr) {
        return dir10_.setPlan(std::move(cues), errors);
    }
    void clearPlan() { dir10_.clearPlan(); }
    bool teach(d3::Situation19 kind, d7::TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return dir10_.teach(kind, verdict, nowMs, magnitude);
    }
    void setVenue(d9::VenueKind9 v) { dir10_.setVenue(v); }
    bool clearRecovery(std::int64_t nowMs, bool operatorConfirmed) {
        return dir10_.clearRecovery(nowMs, operatorConfirmed);
    }
    bool setZoneHealth(std::vector<d10::ZoneHealth> zones,
                       std::vector<std::string>* errors = nullptr) {
        return dir10_.setZoneHealth(std::move(zones), errors);
    }
    void clearZoneHealth() { dir10_.clearZoneHealth(); }
    // Crew phase, forwarded to the changeover guard (a per-tick
    // ChangeoverInput phase also updates it; Unknown never does).
    bool setChangeoverPhase(ChangeoverPhase p) {
        return changeover_.setPhase(p);
    }

    Preview11 preview(const d2::Situation& s, const d3::Signals3& sig,
                      const d2::TasteProfile& taste,
                      const d2::OperatorState& op, std::int64_t nowMs,
                      double songProgress = -1, double showProgress = -1,
                      const d5::SpatialInput& spatial = {},
                      const Input11& input = {});

    void reset();  // director10 + weather/supply/changeover ledgers
                   // + clock cleared; capture config, curfew
                   // config, rig-health table, plan, teach
                   // calibration and any severe recovery latch
                   // survive (rig facts, not per-show state)
private:
    Director11Config cfg_;
    d10::Director10 dir10_;
    WeatherGuard weather_;
    SupplyGuard supply_;
    ChangeoverGuard changeover_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director11 stage with limits.
std::string coverageReport11();

} // namespace lumen::director11
