#pragma once
// LUMEN director15 -- Projection / LED screen share of backdrop policy.
// Director14 asked who and what else is in frame; director15 asks
// what the room and the picture are doing back: vibration,
// humidity, screen and wardrobe. ScreenGuard is parametric house
// policy over caller-reported facts (no sensor, meter, camera,
// survey or fixture is read): as the reported lit-screen share climbs, back/center wash, contrast and saturation cap on a ramp so the look stops fighting the picture, flashing is capped when the screen dominates, and master intensity derates with a speech floor. Reported screen brightness adds severity only alongside a non-zero screen share. Unknown share is labelled, tightens nothing; brightness alone is not a measurement. This is NOT a display-calibration or content assessment and nothing here dims, drives or reads any screen.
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

struct ScreenConfig {
    double soft = 0.3;  // primary report: caps begin
    double hard = 0.8;  // at/above: hard caps
    double factorHard = 0.87;  // intensity factor when hard
    double speechFactorFloor = 0.95;
    double backCapHard = 0.15;
    double centerCapHard = 0.4;
    double contrastCapHard = 0.45;
    double saturationCapHard = 0.6;
    double strobeCapHardHz = 1.0;  // flashing cap when hard
    double modifierBoost = 0.2;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only.
struct ScreenInput {
    double screenShare = -1;  // [0,1] share of backdrop reported as lit screen
    double screenBrightness = -1;  // [0,1] reported screen brightness, relative
};

struct ScreenVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double backCap = 1.0;
    double centerCap = 1.0;
    double contrastCap = 1.0;
    double saturationCap = 1.0;
    double strobeCapHz = -1;  // -1 = no screen strobe cap
};

// Pure screen arithmetic for one report (no state).
ScreenVerdict screenVerdict(const ScreenInput& in, const ScreenConfig& cfg = {});

struct ScreenState {
    double observedSec = 0;
    double screenSec = 0;
    double severeSec = 0;
    double peakScreenShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class ScreenGuard {
public:
    explicit ScreenGuard(ScreenConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : ScreenConfig{}) {}
    const ScreenConfig& config() const { return cfg_; }
    ScreenState state() const;
    struct Guarded {
        d2::Intent intent;
        ScreenVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const ScreenInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    ScreenState observe(d3::Situation19 kind, double dtSec,
                     const ScreenInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<ScreenGuard> parse(const std::string& text,
                                         ScreenConfig cfg = {},
                                         std::string* err = nullptr);
private:
    ScreenConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    ScreenState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director15
