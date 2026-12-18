#pragma once
// LUMEN director11 — depth wave over director10 (thermal soak /
// curfew / haze / rig health). Director10 asked what the rig and
// the room can sustain over a whole night; director11 asks what
// sits *outside* the look: the weather over an outdoor rig
// (weather), the cameras capturing it (capture), the quality and
// finiteness of its power supply (supply) and the crew working
// under it between acts (changeover).
//
// HONESTY / SAFETY: deterministic rule logic, NOT a trained model,
// NOT a meteorological, broadcast, electrical or crew-safety
// certification — every number below is a parametric house-policy
// estimate over caller-supplied inputs; no sensor, meter, camera
// or fixture is read. Demo / virtual only: intents are data for
// the visualizer and channel monitor — no DMX, network or hardware
// output, and no output-enable path exists here. Every director11
// stage only tightens what director10 granted (intensity / strobe
// / movement speed+amplitude / zone weights / saturation /
// contrast never rise; transitionSec never grows). Emergency
// passes through exactly; house is never dimmed (strobe rules
// still bind); a blackout is held; unmet demand (work light,
// supply headroom) is recorded, never invented as a raise.
#include "lumen/director10/director10.hpp"
#include <optional>

namespace lumen::director11 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;

// --- Outdoor weather -----------------------------------------------------
// Director9's recovery knows a generic Weather disturbance and
// director10's haze knows the air inside the beams; neither knows
// the sky. Wind makes flown/standing fixtures sway, so fast wide
// movement reads as instability and stresses the picture (movement
// caps ramp with wind). Rain scatters beams and soaks the audience
// wash (contrast/saturation caps, audience cap when heavy).
// Lightning reported near is the hard case: strobe is removed,
// audience weight and movement come down and intensity derates
// with a speech floor, so announcements stay legible. This is
// house policy over caller-reported numbers — it does not decide
// whether a show is safe to run, and unknown conditions are
// labelled and tighten nothing rather than invented.
struct WeatherConfig {
    double windSoftMs = 8.0;     // movement caps begin
    double windHardMs = 14.0;    // movement cap floor reached
    double windMovementCapHard = 0.20;
    double rainSoftMmH = 2.0;    // contrast/saturation caps begin
    double rainHardMmH = 10.0;   // audience cap joins
    double rainContrastCap = 0.45;
    double rainSaturationCap = 0.65;
    double rainAudienceCap = 0.15;
    double lightningNearKm = 10.0;  // at/below: near-storm policy
    double lightningFactor = 0.35;  // intensity factor when near
    double lightningSpeechFloor = 0.70;
    double lightningAudienceCap = 0.05;
    double lightningMovementCap = 0.25;
    double maxDtSec = 60.0;      // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported conditions; each field < 0 (or non-finite) means
// "not reported" for that channel only.
struct WeatherInput {
    double windMs = -1;
    double rainMmH = -1;
    double lightningKm = -1;
};

struct WeatherVerdict {
    bool known = false;        // at least one channel reported
    bool windy = false;        // wind >= windSoftMs
    bool stormWind = false;    // wind >= windHardMs
    bool raining = false;      // rain >= rainSoftMmH
    bool heavyRain = false;    // rain >= rainHardMmH
    bool lightningNear = false;
    double movementCap = 1.0;  // wind/lightning movement ceiling
    double factor = 1.0;       // lightning intensity factor
};

// Pure condition arithmetic for one report (no state).
WeatherVerdict weatherVerdict(const WeatherInput& in,
                              const WeatherConfig& cfg = {});

struct WeatherState {
    double observedSec = 0;
    double windySec = 0;
    double rainSec = 0;
    double lightningSec = 0;
    double peakWindMs = 0;
    std::vector<std::string> codes;
};

class WeatherGuard {
public:
    explicit WeatherGuard(WeatherConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : WeatherConfig{}) {}
    const WeatherConfig& config() const { return cfg_; }
    WeatherState state() const;
    struct Guarded {
        d2::Intent intent;
        WeatherVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one weather report (does not observe).
    // Emergency exact (verdict still honest); house never dimmed
    // (lightning strobe removal still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const WeatherInput& in) const;
    // Ledger over a granted look under the reported conditions.
    // Emergency time is not counted (egress is not show weather
    // exposure); dt clamped, negative/NaN dt ignored.
    WeatherState observe(d3::Situation19 kind, double dtSec,
                         const WeatherInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<WeatherGuard> parse(const std::string& text,
                                             WeatherConfig cfg = {},
                                             std::string* err = nullptr);
private:
    WeatherConfig cfg_;
    double observedSec_ = 0, windySec_ = 0, rainSec_ = 0;
    double lightningSec_ = 0, peakWindMs_ = 0;
    WeatherState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director11
