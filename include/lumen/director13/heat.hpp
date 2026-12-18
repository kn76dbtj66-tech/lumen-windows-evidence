#pragma once
// Audience heat policy: director10's thermal soak protects the rig
// and director12's crowd guard counts the packing; neither knows how
// hot the room feels. HeatGuard is parametric house policy over a
// caller-reported heat index (no thermometer is read and this is NOT
// a heat-health assessment): as the effective heat index climbs
// (reported humidity adds to it), master intensity derates to a
// floor with a speech floor, audience wash and movement cap on a
// ramp, and flashing is capped when it is properly hot — visual
// energy is one of the few show variables that can come down without
// touching the music. Unknown heat is labelled, tightens nothing;
// humidity alone, without a heat index, is not a measurement.
#include "lumen/director13/egress.hpp"
#include <optional>

namespace lumen::director13 {

struct HeatConfig {
    double softHeatC = 30.0;  // effective heat index: caps begin
    double hardHeatC = 38.0;  // at/above: hard caps + strobe cap
    double factorHard = 0.65;       // intensity factor when hard-hot
    double speechFactorFloor = 0.85;
    double audienceCapHard = 0.25;
    double movementCapHard = 0.35;  // speed and amplitude
    double strobeCapHardHz = 1.0;   // flashing cap when hard-hot
    double humidityAbove = 0.60;    // humidity starts adding heat
    double humidityHeatPerUnit = 10.0;  // degC per unit above threshold
    double maxDtSec = 60.0;         // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported room climate; heatIndexC outside [-20, 60] (or
// non-finite) means "not reported" — the default sentinel is -999
// because -1 C is a legitimate report. humidityFraction < 0 means
// not reported and only ever modifies a reported heat index.
struct HeatInput {
    double heatIndexC = -999;     // [-20, 60] when reported
    double humidityFraction = -1; // [0,1] when reported
};

struct HeatVerdict {
    bool known = false;        // heat index reported
    bool hot = false;          // effective heat > softHeatC
    bool severeHeat = false;   // effective heat >= hardHeatC
    double effectiveHeatC = 0; // heat index + humidity addition
    double severity = 0;       // 0 at soft .. 1 at/above hard
    double factor = 1.0;       // intensity factor from severity
    double audienceCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;   // -1 = no heat strobe cap
};

// Pure heat arithmetic for one report (no state).
HeatVerdict heatVerdict(const HeatInput& in,
                        const HeatConfig& cfg = {});

struct HeatState {
    double observedSec = 0;
    double hotSec = 0;
    double severeSec = 0;
    double peakEffectiveHeatC = -100;  // -100 = never reported
    std::vector<std::string> codes;
};

class HeatGuard {
public:
    explicit HeatGuard(HeatConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : HeatConfig{}) {}
    const HeatConfig& config() const { return cfg_; }
    HeatState state() const;
    struct Guarded {
        d2::Intent intent;
        HeatVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one climate report (does not observe).
    // Emergency exact (verdict still honest); house never dimmed
    // (hot strobe cap still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const HeatInput& in) const;
    // Ledger over a granted look under the reported climate.
    // Emergency time is not counted; dt clamped, invalid ignored.
    HeatState observe(d3::Situation19 kind, double dtSec,
                      const HeatInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<HeatGuard> parse(const std::string& text,
                                          HeatConfig cfg = {},
                                          std::string* err = nullptr);
private:
    HeatConfig cfg_;
    double observedSec_ = 0, hotSec_ = 0, severeSec_ = 0;
    double peakEffectiveHeatC_ = -100;
    HeatState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director13
