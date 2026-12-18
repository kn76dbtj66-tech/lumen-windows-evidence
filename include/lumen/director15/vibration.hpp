#pragma once
// LUMEN director15 -- Stage vibration (shaking deck / loose rig) policy.
// Director14 asked who and what else is in frame; director15 asks
// what the room and the picture are doing back: vibration,
// humidity, screen and wardrobe. VibrationGuard is parametric house
// policy over caller-reported facts (no sensor, meter, camera,
// survey or fixture is read): as reported vibration climbs, overhead/back wash, movement and beam spread cap on a ramp, flashing is capped when the deck is properly shaking, and master intensity derates mildly with a speech floor. A reported loose-rig share adds severity only alongside a non-zero vibration report. Unknown vibration is labelled, tightens nothing; a loose share alone is not a measurement. This is NOT a structural, rigging or vibration certification and nothing here secures, braces or stops anything.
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

struct VibrationConfig {
    double soft = 2;  // primary report: caps begin
    double hard = 10;  // at/above: hard caps
    double factorHard = 0.88;  // intensity factor when hard
    double speechFactorFloor = 0.96;
    double overheadCapHard = 0.25;
    double backCapHard = 0.35;
    double movementCapHard = 0.3;
    double beamSpreadCapHard = 0.45;
    double strobeCapHardHz = 1.5;  // flashing cap when hard
    double modifierBoost = 0.25;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only.
struct VibrationInput {
    double vibrationMmS = -1;  // [0,50] caller-reported deck vibration, mm/s RMS
    double looseShare = -1;  // [0,1] share of rig reported loose/unsecured
};

struct VibrationVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double overheadCap = 1.0;
    double backCap = 1.0;
    double movementCap = 1.0;
    double beamSpreadCap = 1.0;
    double strobeCapHz = -1;  // -1 = no vibration strobe cap
};

// Pure vibration arithmetic for one report (no state).
VibrationVerdict vibrationVerdict(const VibrationInput& in, const VibrationConfig& cfg = {});

struct VibrationState {
    double observedSec = 0;
    double shakingSec = 0;
    double severeSec = 0;
    double peakVibrationMmS = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class VibrationGuard {
public:
    explicit VibrationGuard(VibrationConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : VibrationConfig{}) {}
    const VibrationConfig& config() const { return cfg_; }
    VibrationState state() const;
    struct Guarded {
        d2::Intent intent;
        VibrationVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const VibrationInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    VibrationState observe(d3::Situation19 kind, double dtSec,
                     const VibrationInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<VibrationGuard> parse(const std::string& text,
                                         VibrationConfig cfg = {},
                                         std::string* err = nullptr);
private:
    VibrationConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    VibrationState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director15
