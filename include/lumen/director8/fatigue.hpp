#pragma once
// Visual-fatigue rest latching. Director7's budget integrates
// show-long totals; fatigue is about *consecutiveness* — four
// unbroken minutes at full tilt is a different room from the same
// minutes spread over a show with verses and applause between.
// VisualFatigue integrates a parametric load (intensity, movement,
// strobe) into a high-load streak; when the streak crosses its
// limit a rest latch engages and stays engaged — hysteresis, so one
// calm tick cannot clear it — until enough genuinely calm time has
// accumulated. While latched the gate derates, halves movement and
// removes strobe. House and speech/applause count as rest; emergency
// is exempt and earns no rest credit (it is not a break).
// Parametric planning aid only, not a medical/comfort certification.
#include "lumen/director8/access.hpp"
#include <optional>

namespace lumen::director8 {

struct FatigueConfig {
    double loadThreshold = 0.75;    // load at/above = high streak
    double restLoadCeiling = 0.45;  // load at/below = rest credit
    double streakLimitSec = 240.0;  // unbroken high load -> latch
    double restNeededSec = 60.0;    // calm time to clear the latch
    double softStartRatio = 0.8;    // derate ramp begins (of limit)
    double derateFactor = 0.6;      // intensity factor while latched
    double movementFactor = 0.5;    // movement factor while latched
    double speechFactorFloor = 0.7;
    double maxDtSec = 10.0;         // per-tick integration clamp
    bool valid(std::string* err = nullptr) const;
};

struct FatigueState {
    double load = 0;             // load of the last observed look
    double streakSec = 0;        // current unbroken high-load streak
    double restAccumulatedSec = 0;
    double totalHighSec = 0;
    double totalRestSec = 0;
    bool resting = false;        // latch engaged
    int latchCount = 0;          // times the latch has engaged
    std::vector<std::string> codes;
};

// Parametric load of one look, [0, ~1.3]: intensity weighted by
// movement, plus a strobe term. NaN-safe (non-finite fields read 0).
double visualLoad(const d2::Intent& intent);

class VisualFatigue {
public:
    explicit VisualFatigue(FatigueConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : FatigueConfig{}) {}
    const FatigueConfig& config() const { return cfg_; }
    FatigueState state() const;
    // Pure gate for the next look given the current streak/latch:
    // soft derate ramp from softStartRatio of the streak limit to
    // derateFactor at the limit, full derate + strobe removal while
    // latched. Emergency exact; house never dimmed (strobe removed
    // while latched); speech keeps its factor floor.
    struct Guarded {
        d2::Intent intent;
        std::vector<std::string> codes;
        double appliedFactor = 1.0;
    };
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind) const;
    // Observe a look actually granted to the virtual output.
    FatigueState observe(const d2::Intent& shown, d3::Situation19 kind,
                         double dtSec);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<VisualFatigue> parse(const std::string& text,
                                              FatigueConfig cfg = {},
                                              std::string* err = nullptr);
private:
    FatigueConfig cfg_;
    double streakSec_ = 0, restAccumSec_ = 0;
    double totalHighSec_ = 0, totalRestSec_ = 0, lastLoad_ = 0;
    bool resting_ = false;
    int latchCount_ = 0;
    FatigueState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director8
