#pragma once
// LUMEN director15 -- Room humidity / condensation risk policy.
// Director14 asked who and what else is in frame; director15 asks
// what the room and the picture are doing back: vibration,
// humidity, screen and wardrobe. HumidityGuard is parametric house
// policy over caller-reported facts (no sensor, meter, camera,
// survey or fixture is read): as reported humidity climbs, floor/overhead wash, beam spread and movement cap on a ramp, flashing is capped when the room is properly damp, and master intensity derates mildly with a speech floor. A reported condensing-surface share adds severity only alongside a non-zero humidity report. Unknown humidity is labelled, tightens nothing; condensation alone is not a measurement. This is NOT an HVAC, electrical-safety or air-quality certification and nothing here dehumidifies, ventilates or dries anything.
// Demo / virtual only: intents are data for the visualizer and
// channel monitor -- no DMX, network or hardware output, and no
// output-enable path exists here. Every director15 stage only
// tightens what director14 granted. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held.
#include "lumen/director14/director14.hpp"
#include <optional>

namespace lumen::director15 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d14 = lumen::director14;

struct HumidityConfig {
    double soft = 65;  // primary report: caps begin
    double hard = 90;  // at/above: hard caps
    double factorHard = 0.9;  // intensity factor when hard
    double speechFactorFloor = 0.96;
    double floorCapHard = 0.2;
    double overheadCapHard = 0.35;
    double beamSpreadCapHard = 0.5;
    double movementCapHard = 0.55;
    double strobeCapHardHz = 2.0;  // flashing cap when hard
    double modifierBoost = 0.2;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only.
struct HumidityInput {
    double rhPct = -1;  // [0,100] caller-reported relative humidity, percent
    double condensationShare = -1;  // [0,1] share of surfaces reported condensing
};

struct HumidityVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double floorCap = 1.0;
    double overheadCap = 1.0;
    double beamSpreadCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no humidity strobe cap
};

// Pure humidity arithmetic for one report (no state).
HumidityVerdict humidityVerdict(const HumidityInput& in, const HumidityConfig& cfg = {});

struct HumidityState {
    double observedSec = 0;
    double dampSec = 0;
    double severeSec = 0;
    double peakRhPct = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class HumidityGuard {
public:
    explicit HumidityGuard(HumidityConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : HumidityConfig{}) {}
    const HumidityConfig& config() const { return cfg_; }
    HumidityState state() const;
    struct Guarded {
        d2::Intent intent;
        HumidityVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const HumidityInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    HumidityState observe(d3::Situation19 kind, double dtSec,
                     const HumidityInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<HumidityGuard> parse(const std::string& text,
                                         HumidityConfig cfg = {},
                                         std::string* err = nullptr);
private:
    HumidityConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    HumidityState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director15
