#pragma once
// Per-situation teach calibration. director4 adapted one global
// taste profile; operators actually teach per moment ("choruses too
// bright", "speech movement distracting", "drop strobe too much").
// TeachCalibration keeps decayed verdict weights for each of the 19
// situations and derives tighten-only caps from them: a Beta-style
// posterior over accept vs complaint, a minimum-evidence gate (two
// complaints must not reprogram the show), exponential forgetting
// (last month's taste is not tonight's), and honest handling of
// "too dim" — recorded as unmet demand, never applied as a raise,
// because every director7 stage is tighten-only. Statistical rules,
// not a trained model; no verdict can loosen a safety cap.
#include "lumen/director7/consensus.hpp"
#include <array>
#include <optional>

namespace lumen::director7 {

enum class TeachVerdict {
    Accept, TooBright, TooDim, TooMuchMovement, TooMuchStrobe
};
const char* toString(TeachVerdict v);

struct CalibrationConfig {
    double priorWeight = 2.0;       // Beta prior pseudo-count each side
    double minEffectiveSamples = 3.0;  // evidence gate for any cap
    double maxTighten = 0.4;        // intensity factor floor 1-this
    double maxMovementTighten = 0.6;
    std::int64_t halfLifeMs = 7LL * 24 * 3600 * 1000;  // 7 days
    double speechFactorFloor = 0.7;
    bool valid(std::string* err = nullptr) const;
};

struct CalibrationCap {
    double intensityFactor = 1.0;   // (0,1], tighten-only
    double movementFactor = 1.0;
    double strobeFactor = 1.0;      // 0 = complaints killed strobe here
    double effectiveSamples = 0;    // decayed verdict weight
    double acceptRate = 0.5;        // posterior mean, prior 0.5
    double confidence = 0;          // samples/(samples+4), [0,1)
    double unmetDimDemand = 0;      // decayed TooDim weight (not applied)
    bool active = false;            // evidence gate passed + cap < 1
    std::vector<std::string> codes;
};

class TeachCalibration {
public:
    explicit TeachCalibration(CalibrationConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : CalibrationConfig{}) {}
    const CalibrationConfig& config() const { return cfg_; }
    // Record one verdict. magnitude in (0,4] (clamped); non-monotonic
    // timestamps never rewind decay. Returns false on invalid input.
    bool teach(d3::Situation19 kind, TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0);
    CalibrationCap capFor(d3::Situation19 kind, std::int64_t nowMs) const;
    int totalVerdicts() const { return total_; }
    void reset();
    std::string summary(std::int64_t nowMs) const;
    std::string serialize() const;
    static std::optional<TeachCalibration> parse(
        const std::string& text, CalibrationConfig cfg = {},
        std::string* err = nullptr);
private:
    struct PerKind {
        double accept = 0, bright = 0, dim = 0, movement = 0, strobe = 0;
        std::int64_t lastMs = -1;
        int raw = 0;
    };
    CalibrationConfig cfg_;
    std::array<PerKind, d3::kSituationCount> kinds_{};
    int total_ = 0;
    double decayFactor(const PerKind& p, std::int64_t nowMs) const;
};

struct GuardedCalibration {
    d2::Intent intent;
    std::vector<std::string> codes;
};

// Apply a cap: emergency exact passthrough; house never dimmed
// (strobe still scaled/removed); speech intensity floor applies
// because a taste cap is a preference, not a safety veto.
GuardedCalibration applyCalibration(const d2::Intent& granted,
                                    d3::Situation19 kind,
                                    const CalibrationCap& cap,
                                    const CalibrationConfig& cfg = {});

} // namespace lumen::director7
