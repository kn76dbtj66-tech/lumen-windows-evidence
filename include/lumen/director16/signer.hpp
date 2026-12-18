#pragma once
// LUMEN director16 -- Sign-language interpreter prominence policy.
// Director15 asked what the room and the picture are doing back;
// director16 asks who and what else is moving in the frame: phone
// glow, the sign-language interpreter, aerial performers and the
// revolving stage. SignerGuard is parametric house policy over
// caller-reported facts (no sensor, meter, camera, survey or fixture
// is read, and no camera is required -- the report may come from the
// show caller or stay unknown): as the reported prominence of the
// interpreter in this moment climbs, back wash, contrast, saturation
// and movement cap on a ramp so nothing strobes, sweeps or saturates
// behind signing hands, flashing is capped when the interpreter is
// central, and master intensity derates only mildly with a high speech
// floor. A reported audience-reliance share adds severity only
// alongside a non-zero prominence report. Unknown prominence is
// labelled, tightens nothing; reliance alone is not a measurement.
// Tighten-only means this stage never raises light on the interpreter
// -- that demand stays with the operator upstream, exactly like
// director8's low-vision note. This is NOT an accessibility, medical
// or interpreting-quality certification and nothing here lights,
// positions or assesses any interpreter.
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

struct SignerConfig {
    double soft = 0.15;  // primary report: caps begin
    double hard = 0.65;  // at/above: hard caps
    double factorHard = 0.94;  // intensity factor when hard
    double speechFactorFloor = 0.98;
    double backCapHard = 0.2;
    double contrastCapHard = 0.55;
    double saturationCapHard = 0.6;
    double movementCapHard = 0.35;
    double strobeCapHardHz = 1.0;  // flashing cap when hard
    double modifierBoost = 0.25;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct SignerInput {
    double signerProminence = -1;  // [0,1] reported prominence of the interpreter in this moment
    double relianceShare = -1;  // [0,1] share of audience reported relying on the interpreter
};

struct SignerVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double backCap = 1.0;
    double contrastCap = 1.0;
    double saturationCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no signer strobe cap
};

// Pure signer arithmetic for one report (no state).
SignerVerdict signerVerdict(const SignerInput& in, const SignerConfig& cfg = {});

struct SignerState {
    double observedSec = 0;
    double signerSec = 0;
    double severeSec = 0;
    double peakSignerProminence = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class SignerGuard {
public:
    explicit SignerGuard(SignerConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : SignerConfig{}) {}
    const SignerConfig& config() const { return cfg_; }
    SignerState state() const;
    struct Guarded {
        d2::Intent intent;
        SignerVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const SignerInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    SignerState observe(d3::Situation19 kind, double dtSec,
                     const SignerInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<SignerGuard> parse(const std::string& text,
                                         SignerConfig cfg = {},
                                         std::string* err = nullptr);
private:
    SignerConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    SignerState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director16
