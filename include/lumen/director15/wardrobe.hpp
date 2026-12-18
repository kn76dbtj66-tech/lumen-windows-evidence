#pragma once
// LUMEN director15 -- Reflective / UV-reactive wardrobe policy.
// Director14 asked who and what else is in frame; director15 asks
// what the room and the picture are doing back: vibration,
// humidity, screen and wardrobe. WardrobeGuard is parametric house
// policy over caller-reported facts (no sensor, meter, camera,
// survey or fixture is read): as the reported reflective-wardrobe share climbs, front/center wash, saturation and movement cap on a ramp so costumes stop blowing out, flashing is capped when the wardrobe is properly reflective, and master intensity derates mildly with a speech floor. A reported UV-reactive share adds severity only alongside a non-zero reflective share. Unknown share is labelled, tightens nothing; UV share alone is not a measurement. This is NOT a costume, performer-safety or photometric assessment and nothing here changes, checks or reads any costume.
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

struct WardrobeConfig {
    double soft = 0.25;  // primary report: caps begin
    double hard = 0.75;  // at/above: hard caps
    double factorHard = 0.92;  // intensity factor when hard
    double speechFactorFloor = 0.97;
    double frontCapHard = 0.3;
    double centerCapHard = 0.45;
    double saturationCapHard = 0.5;
    double movementCapHard = 0.6;
    double strobeCapHardHz = 2.0;  // flashing cap when hard
    double modifierBoost = 0.2;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only.
struct WardrobeInput {
    double reflectiveShare = -1;  // [0,1] share of wardrobe reported reflective/white
    double uvReactiveShare = -1;  // [0,1] share reported UV-reactive/fluorescent
};

struct WardrobeVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double frontCap = 1.0;
    double centerCap = 1.0;
    double saturationCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no wardrobe strobe cap
};

// Pure wardrobe arithmetic for one report (no state).
WardrobeVerdict wardrobeVerdict(const WardrobeInput& in, const WardrobeConfig& cfg = {});

struct WardrobeState {
    double observedSec = 0;
    double reflectiveSec = 0;
    double severeSec = 0;
    double peakReflectiveShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class WardrobeGuard {
public:
    explicit WardrobeGuard(WardrobeConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : WardrobeConfig{}) {}
    const WardrobeConfig& config() const { return cfg_; }
    WardrobeState state() const;
    struct Guarded {
        d2::Intent intent;
        WardrobeVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const WardrobeInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    WardrobeState observe(d3::Situation19 kind, double dtSec,
                     const WardrobeInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<WardrobeGuard> parse(const std::string& text,
                                         WardrobeConfig cfg = {},
                                         std::string* err = nullptr);
private:
    WardrobeConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    WardrobeState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director15
