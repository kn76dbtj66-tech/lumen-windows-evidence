#pragma once
// LUMEN director14 -- Airborne particulate (dust/confetti in air) policy.
// Director10 budgeted the haze we add on purpose; nothing watched
// what the room itself puts in the air. ParticulateGuard is
// parametric house policy over a caller-reported PM2.5 level (no
// air sensor is read, nothing here ventilates or filters, and
// this is NOT an air-quality or health assessment): as the
// effective level climbs (a reported airborne-confetti share adds
// to it), overhead/back washes that light the dust cloud, movement
// and beam spread cap on a ramp, flashing is capped when the air
// is properly loaded, and master intensity derates mildly with a
// speech floor. Unknown level is labelled, tightens nothing;
// confetti alone, without a level, is not a measurement.
// Demo / virtual only: intents are data for the visualizer and
// channel monitor -- no DMX, network or hardware output, and no
// output-enable path exists here. Every director14 stage only
// tightens what director13 granted. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held.
#include "lumen/director13/director13.hpp"
#include <optional>

namespace lumen::director14 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d13 = lumen::director13;

struct ParticulateConfig {
    double pmSoftUgM3 = 35.0;  // effective PM2.5: caps begin
    double pmHardUgM3 = 150.0;  // at/above: hard caps + strobe cap
    double confettiBoostUgM3 = 50.0;  // added at confetti share 1
    double factorHard = 0.80;  // intensity factor when hard
    double speechFactorFloor = 0.92;
    double overheadCapHard = 0.25;
    double backCapHard = 0.30;
    double movementCapHard = 0.45;  // speed and amplitude
    double beamSpreadCapHard = 0.45;
    double strobeCapHardHz = 1.0;  // flashing cap when hard
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only.
struct ParticulateInput {
    double pm25UgM3 = -1;  // [0,1000] caller-reported PM2.5
    double confettiAirborneShare = -1;  // [0,1] confetti still airborne
};

struct ParticulateVerdict {
    bool known = false;
    bool dusty = false;  // severity > 0
    bool severe = false;  // effective >= pmHardUgM3
    double effectivePmUgM3 = 0;  // PM2.5 + confetti addition
    double severity = 0;  // 0 .. 1
    double factor = 1.0;
    double overheadCap = 1.0;
    double backCap = 1.0;
    double movementCap = 1.0;
    double beamSpreadCap = 1.0;
    double strobeCapHz = -1;  // -1 = no particulate strobe cap
};

// Pure particulate arithmetic for one report (no state).
ParticulateVerdict particulateVerdict(const ParticulateInput& in, const ParticulateConfig& cfg = {});

struct ParticulateState {
    double observedSec = 0;
    double dustySec = 0;
    double severeSec = 0;
    double peakEffectivePmUgM3 = -1 /* -1 = never reported */;
    std::vector<std::string> codes;
};

class ParticulateGuard {
public:
    explicit ParticulateGuard(ParticulateConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : ParticulateConfig{}) {}
    const ParticulateConfig& config() const { return cfg_; }
    ParticulateState state() const;
    struct Guarded {
        d2::Intent intent;
        ParticulateVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const ParticulateInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    ParticulateState observe(d3::Situation19 kind, double dtSec,
                     const ParticulateInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<ParticulateGuard> parse(const std::string& text,
                                         ParticulateConfig cfg = {},
                                         std::string* err = nullptr);
private:
    ParticulateConfig cfg_;
    double observedSec_ = 0;
    double dustySec_ = 0, severeSec_ = 0, peakEffectivePmUgM3_ = -1 /* -1 = never reported */;
    ParticulateState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director14
