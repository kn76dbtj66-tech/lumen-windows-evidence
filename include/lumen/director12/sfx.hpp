#pragma once
// Stage-effect window policy: pyro, flame, cryo and confetti share
// the air with the beams, and a look that fights the effect (strobe
// over a flame hit, fast sweeps through a cryo plume, saturated
// colour against white confetti) reads as noise. SfxGuard is
// parametric house policy over a caller-reported effect window —
// it NEVER fires, arms, inhibits or controls any effect, reads no
// effect controller, and is NOT a pyrotechnic safety system; the
// effect itself is entirely the caller's fact. Hot effects
// (pyro/flame) remove strobe and cap movement/intensity/saturation,
// cryo caps contrast/movement/audience (plume drift), confetti caps
// movement speed and strobe. An imminent cue (within the lead
// window) tightens like an active one so the look is already settled
// when the effect lands. Unknown effect state is labelled and
// tightens nothing; a reported "none" is known and untouched.
#include "lumen/director12/spill.hpp"
#include <optional>

namespace lumen::director12 {

enum class SfxKind { Unknown, None, Pyro, Flame, Cryo, Confetti };
const char* toString(SfxKind k);  // stable snake_case id
std::optional<SfxKind> parseSfxKind(const std::string& id);
bool isHotSfx(SfxKind k);  // Pyro / Flame

struct SfxConfig {
    double leadWindowSec = 2.0;     // imminent cue tightens like active
    double hotMovementCap = 0.25;   // speed and amplitude, hot effects
    double hotFactor = 0.70;        // intensity factor, hot effects
    double hotSaturationCap = 0.60;
    double cryoContrastCap = 0.45;
    double cryoMovementCap = 0.40;
    double cryoAudienceCap = 0.20;
    double confettiMovementSpeedCap = 0.40;
    double confettiStrobeCapHz = 2.0;
    double maxDtSec = 60.0;         // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported effect window. active=true means the effect is
// running now; secondsToCue >= 0 (and not active) means a cue is
// scheduled that far ahead; secondsToCue < 0 / non-finite means no
// cue time was reported (kind alone then tightens nothing unless
// active). kind=None is an explicit "no effect" report.
struct SfxInput {
    SfxKind kind = SfxKind::Unknown;
    bool active = false;
    double secondsToCue = -1;
};

struct SfxVerdict {
    bool known = false;     // kind reported (None counts as known)
    bool engaged = false;   // active, or cue inside the lead window
    bool imminent = false;  // engaged via lead window, not active
    bool hot = false;
};

SfxVerdict sfxVerdict(const SfxInput& in, const SfxConfig& cfg = {});

struct SfxState {
    double observedSec = 0;
    double hotSec = 0;
    double cryoSec = 0;
    double confettiSec = 0;
    int windowsEntered = 0;  // engaged rising edges observed
    std::vector<std::string> codes;
};

class SfxGuard {
public:
    explicit SfxGuard(SfxConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : SfxConfig{}) {}
    const SfxConfig& config() const { return cfg_; }
    SfxState state() const;
    struct Guarded {
        d2::Intent intent;
        SfxVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one effect report (does not observe).
    // Emergency exact (verdict still honest); house never dimmed
    // (hot strobe removal / confetti strobe cap still bind);
    // blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const SfxInput& in) const;
    // Ledger over a granted look under the reported effect window.
    // Only engaged time counts toward an effect bucket; emergency
    // time is not counted; dt clamped, invalid ignored.
    SfxState observe(d3::Situation19 kind, double dtSec,
                     const SfxInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<SfxGuard> parse(const std::string& text,
                                         SfxConfig cfg = {},
                                         std::string* err = nullptr);
private:
    SfxConfig cfg_;
    double observedSec_ = 0, hotSec_ = 0, cryoSec_ = 0;
    double confettiSec_ = 0;
    int windowsEntered_ = 0;
    bool wasEngaged_ = false;
    SfxState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director12
