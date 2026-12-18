#pragma once
// Cumulative exposure + signal-loss degradation. director2's envelope
// budgets flashes per minute and director3 caps per situation; neither
// remembers that the room has already had twenty minutes of near-full
// intensity and strobe. ExposureLedger integrates granted (virtual)
// looks over a rolling window and tightens as budgets run down — it
// only ever tightens, records a stable code per change, and Emergency
// egress light is never counted as dose and never tightened.
//
// Defaults are conservative placeholders aligned with SAFETY.md
// (<=3 flashes/s general-flash guidance), NOT a medical guarantee;
// venue warnings and operator judgement remain required.
#include "lumen/director4/arc.hpp"

namespace lumen::director4 {

struct ExposureConfig {
    std::int64_t windowMs = 600000;          // rolling 10-minute window
    double strobeBudgetSec = 20.0;           // strobe-seconds per window
    double highIntensityBudgetSec = 360.0;   // sec above 0.8 per window
    double audienceBudgetSec = 240.0;        // audience-weighted sec/window
    double doseBudget = 420.0;               // weighted dose per window
    double nearBudgetFraction = 0.8;         // start tightening at 80%
    bool valid(std::string* err = nullptr) const;
};

struct ExposureTotals {
    double strobeSec = 0;            // integral of (strobeHz>0) dt
    double highIntensitySec = 0;     // integral of (intensity>0.8) dt
    double audienceWeightedSec = 0;  // integral of audience weight*intensity dt
    double dose = 0;                 // integral intensity^2*(1+strobeHz/3) dt
    double heldSec = 0;              // total integrated look time
};

struct GuardedExposure {
    d2::Intent intent;
    std::vector<std::string> codes;
    double headroom = 1.0;  // [0,1] tightest remaining budget fraction
};

class ExposureLedger {
public:
    explicit ExposureLedger(ExposureConfig cfg = {}) : cfg_(cfg) {}
    const ExposureConfig& config() const { return cfg_; }

    // Integrate a granted look held for durationSec ending at nowMs.
    // Emergency and blackout contribute no dose. Non-finite or negative
    // durations are ignored (never trusted to rewind the ledger).
    void noteGranted(const d2::Intent& granted, d3::Situation19 kind,
                     double durationSec, std::int64_t nowMs);

    ExposureTotals windowTotals(std::int64_t nowMs) const;  // rolling
    ExposureTotals showTotals() const { return show_; }     // whole show
    // Tightest remaining budget fraction in the window, [0,1].
    double headroom(std::int64_t nowMs) const;
    bool restRecommended(std::int64_t nowMs) const;  // headroom < 0.2
    // Suggested dark/low rest to recover headroom, seconds (0 = none).
    double suggestedRestSec(std::int64_t nowMs) const;

    // Tighten a granted intent against remaining budgets: strobe is
    // scaled down near its budget and cut at exhaustion, intensity is
    // capped when the high-intensity/dose budget is spent, the audience
    // zone is capped when its budget is spent. Emergency passes through
    // untouched; blackout is held exactly.
    GuardedExposure applyExposure(const d2::Intent& granted,
                                  d3::Situation19 kind,
                                  std::int64_t nowMs) const;
    void reset();
private:
    struct Sample { std::int64_t atMs; ExposureTotals delta; };
    ExposureConfig cfg_;
    std::deque<Sample> samples_;
    ExposureTotals show_;
};

// --- Signal-loss degradation ladder -------------------------------------
// What the Director may do as its inputs go stale / unconfident. The
// ladder only ever tightens stage output; the single raise allowed is
// the house-zone floor at HouseHold (egress/comfort light while the
// Director is effectively blind), and even that never overrides an
// operator blackout. Emergency outranks the whole ladder.
enum class Degradation { Full, Degraded, Conservative, HouseHold, Emergency };
const char* toString(Degradation d);

Degradation degradationFor(std::int64_t stalenessMs, double confidence,
                           bool emergency = false, bool silence = false);
double degradationCeilingFactor(Degradation d);  // stage intensity factor

struct GuardedDegradation {
    d2::Intent intent;
    Degradation level = Degradation::Full;
    std::vector<std::string> codes;
};
GuardedDegradation applyDegradation(const d2::Intent& granted,
                                    Degradation level, bool blackout = false);

// Recovery is a ramp, not a step: after signal returns, the ceiling
// factor climbs back to 1 over rampSec so the rig does not jump from
// house-hold to full drop in one frame.
class RecoveryRamp {
public:
    explicit RecoveryRamp(double rampSec = 4.0) : rampSec_(rampSec) {}
    void noteLoss(std::int64_t nowMs);
    void noteSignal(std::int64_t nowMs);  // first fresh sample after loss
    double factor(std::int64_t nowMs) const;  // [0.35,1]
    bool recovering(std::int64_t nowMs) const;
    void reset();
private:
    double rampSec_;
    bool lost_ = false;
    std::int64_t signalBackMs_ = -1;
};

} // namespace lumen::director4
