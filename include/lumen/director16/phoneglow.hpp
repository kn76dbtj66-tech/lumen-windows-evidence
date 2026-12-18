#pragma once
// LUMEN director16 -- Audience phone-glow policy.
// Director15 asked what the room and the picture are doing back;
// director16 asks who and what else is moving in the frame: phone
// glow, the sign-language interpreter, aerial performers and the
// revolving stage. PhoneglowGuard is parametric house policy over
// caller-reported facts (no sensor, meter, camera, survey or fixture
// is read, and no camera is required -- the report may come from an
// operator's eyes or stay unknown): as the reported lit-phone share of
// the audience climbs, audience wash, contrast, saturation and
// movement cap on a ramp so the look stops fighting a sea of small
// screens with escalation, flashing is capped when the glow dominates,
// and master intensity derates mildly with a speech floor. A reported
// raised-phone share adds severity only alongside a non-zero glow
// report. Unknown share is labelled, tightens nothing; raised phones
// alone are not a measurement. This is NOT an audience-behaviour,
// recording-rights or photometric assessment and nothing here detects,
// counts or confiscates any phone.
// Demo / virtual only: intents are data for the visualizer and
// channel monitor -- no DMX, network or hardware output, and no
// output-enable path exists here. Every director16 stage only
// tightens what director15 granted. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held.
#include "lumen/director15/director15.hpp"
#include <optional>

namespace lumen::director16 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d15 = lumen::director15;

struct PhoneglowConfig {
    double soft = 0.2;  // primary report: caps begin
    double hard = 0.7;  // at/above: hard caps
    double factorHard = 0.9;  // intensity factor when hard
    double speechFactorFloor = 0.96;
    double audienceCapHard = 0.2;
    double contrastCapHard = 0.5;
    double saturationCapHard = 0.65;
    double movementCapHard = 0.55;
    double strobeCapHardHz = 1.5;  // flashing cap when hard
    double modifierBoost = 0.2;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct PhoneglowInput {
    double phoneGlowShare = -1;  // [0,1] share of audience reported with lit phone screens
    double raisedShare = -1;  // [0,1] share of lit phones reported held up recording
};

struct PhoneglowVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double audienceCap = 1.0;
    double contrastCap = 1.0;
    double saturationCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no phoneglow strobe cap
};

// Pure phoneglow arithmetic for one report (no state).
PhoneglowVerdict phoneglowVerdict(const PhoneglowInput& in, const PhoneglowConfig& cfg = {});

struct PhoneglowState {
    double observedSec = 0;
    double glowSec = 0;
    double severeSec = 0;
    double peakPhoneGlowShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class PhoneglowGuard {
public:
    explicit PhoneglowGuard(PhoneglowConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : PhoneglowConfig{}) {}
    const PhoneglowConfig& config() const { return cfg_; }
    PhoneglowState state() const;
    struct Guarded {
        d2::Intent intent;
        PhoneglowVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const PhoneglowInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    PhoneglowState observe(d3::Situation19 kind, double dtSec,
                     const PhoneglowInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<PhoneglowGuard> parse(const std::string& text,
                                         PhoneglowConfig cfg = {},
                                         std::string* err = nullptr);
private:
    PhoneglowConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    PhoneglowState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director16
