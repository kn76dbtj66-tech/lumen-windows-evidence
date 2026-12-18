#pragma once
// Atmosphere (haze) budget: beams are only visible in the air
// they travel through. With too little haze a narrow-beam look is
// mostly invisible hardware motion; with too much, contrast and
// egress legibility wash out. HazeGuard tracks a parametric
// density state (exponential decay over granted time, plus
// caller-reported virtual hazer bursts — no hazer is driven and
// no density is sensed) and tightens accordingly: thin air caps
// movement amplitude and contrast on narrow-beam looks and
// records the shortfall as unmet atmosphere demand (never raised
// back as intensity); thick air caps contrast/saturation/audience
// weight and removes strobe. House policy, not an air-quality or
// visibility certification.
#include "lumen/director10/thermal.hpp"
#include <optional>

namespace lumen::director10 {

struct HazeConfig {
    double initialDensity = 0.45;  // [0,1] at construction/reset
    double decayTauSec = 180.0;    // exponential decay time constant
    double thinBelow = 0.25;       // beams starve below this
    double thickAbove = 0.85;      // washout above this
    double narrowBeamBelow = 0.35; // beamSpread counted as narrow
    double thinMovementCap = 0.35; // amplitude cap, thin + narrow
    double thinContrastCap = 0.55;
    double thickContrastCap = 0.40;
    double thickSaturationCap = 0.60;
    double thickAudienceCap = 0.15;
    double maxDtSec = 30.0;        // per-tick integration clamp
    bool valid(std::string* err = nullptr) const;
};

struct HazeState {
    double density = 0;
    double peakDensity = 0;
    double observedSec = 0;
    double thinSec = 0;
    double thickSec = 0;
    int burstCount = 0;
    std::vector<std::string> codes;
};

class HazeGuard {
public:
    explicit HazeGuard(HazeConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : HazeConfig{}),
          density_(cfg_.initialDensity),
          peakDensity_(cfg_.initialDensity) {}
    const HazeConfig& config() const { return cfg_; }
    HazeState state() const;
    struct Guarded {
        d2::Intent intent;
        double density = 0;
        bool unmetAtmosphere = false;  // thin air, narrow beams
        std::vector<std::string> codes;
    };
    // Pure gate against the current density (does not observe).
    // Emergency exact; house never dimmed (thick-air strobe
    // removal still binds); blackout held exactly.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind) const;
    // Advance the air over a granted look: decay over dt, then a
    // caller-reported burst (refill in [0,1], clamped; non-finite
    // ignored) lands. Emergency time still decays the air — the
    // room does not pause for egress — but is not counted thin/
    // thick. dt clamped; negative/NaN dt ignored (burst still
    // lands, it is an operator fact, not an integration).
    HazeState observe(const d2::Intent& shown, d3::Situation19 kind,
                      double dtSec, double refill = 0);
    void reset();  // density back to initialDensity, counters cleared
    std::string summary() const;
    std::string serialize() const;
    static std::optional<HazeGuard> parse(const std::string& text,
                                          HazeConfig cfg = {},
                                          std::string* err = nullptr);
private:
    HazeConfig cfg_;
    double density_, peakDensity_;
    double observedSec_ = 0, thinSec_ = 0, thickSec_ = 0;
    int bursts_ = 0;
    HazeState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director10
