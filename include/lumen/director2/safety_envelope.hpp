#pragma once
// Safety envelope: the last gate every intent passes, whoever produced it
// (Director, Copilot, operator macro). It clamps what can be clamped and
// records a stable violation code for every change — nothing is silently
// altered. Stateful on purpose: slew limits, a strobe flash budget and a
// stale-input watchdog are properties of time, not of a single intent.
//
// Defaults are conservative placeholders aligned with SAFETY.md and
// safety2 (<=3 flashes/s general-flash guidance), NOT a medical guarantee;
// venue warnings and operator judgement remain required.
#include "lumen/director2/intent.hpp"
#include <deque>

namespace lumen::director2 {

struct EnvelopeConfig {
    double maxStrobeHz = 3.0;            // hard rate cap
    int maxFlashesPerMinute = 90;        // sustained-exposure budget
    double maxIntensity = 0.95;          // master ceiling
    double maxIntensityRisePerSec = 2.0; // slew up (falls are unlimited:
                                         // dimming is always safe)
    double minTransitionSec = 0.05;      // no true zero-time snaps
    double minConfidence = 0.35;         // below: dim + no strobe
    double lowConfidenceCap = 0.3;
    bool allowRedStrobe = false;         // saturated-red strobe denied
    double redDominance = 0.8;           // redRatio >= this counts as red
    bool photosensitiveMode = false;     // venue-declared: strobe off,
                                         // slower rises, lower ceiling
    double audienceMaxIntensity = 0.6;   // audience/house zone weight cap
    std::int64_t staleAfterMs = 3000;    // no fresh situation -> fail-safe
    double staleCap = 0.25;              // intensity cap while stale
    bool valid(std::string* err = nullptr) const;
    // Effective limits after photosensitive tightening.
    double effectiveMaxStrobeHz() const;
    double effectiveMaxIntensity() const;
    double effectiveRisePerSec() const;
};

struct OperatorState {
    bool blackout = false;        // wins over everything except emergency
    bool manualOverride = false;  // human intent replaces director intent
    Intent manualIntent;          // still passes the envelope
    double grandMaster = 1.0;     // [0,1] scales granted intensity
    bool valid(std::string* err = nullptr) const;
};

struct GuardedIntent {
    Intent intent;                        // granted intent (render this)
    std::vector<std::string> violations;  // stable codes, one per change
    bool clamped() const { return !violations.empty(); }
    bool blackedOut() const;
};

class SafetyEnvelope {
public:
    explicit SafetyEnvelope(EnvelopeConfig cfg = {}) : cfg_(cfg) {}
    const EnvelopeConfig& config() const { return cfg_; }
    void setConfig(EnvelopeConfig cfg) { cfg_ = cfg; }

    // Apply the envelope. `nowMs` is monotonic; `situationAtMs` is when
    // the situation behind this intent was sampled (staleness check).
    // Precedence: Emergency (house full, effects off) > Blackout >
    // manual override > requested intent; caps apply to all of them.
    GuardedIntent apply(const Intent& requested, const OperatorState& op,
                        std::int64_t nowMs, std::int64_t situationAtMs) const;

    // Book granted strobe flashes against the per-minute budget. apply()
    // is const/pure w.r.t. intent; call noteGranted() once per rendered
    // flash (or per second of continuous strobe, rateHz times).
    void noteFlashes(int count, std::int64_t nowMs);
    int flashesInLastMinute(std::int64_t nowMs) const;
    bool strobeBudgetExhausted(std::int64_t nowMs) const;
    void reset();  // clears slew memory + flash budget (show restart)

private:
    EnvelopeConfig cfg_;
    mutable double lastIntensity_ = 0;
    mutable std::int64_t lastApplyMs_ = -1;
    std::deque<std::int64_t> flashTimesMs_;
};

// The fail-safe look: dim, static, desaturated, no strobe, house raised.
// Used for stale input and as the emergency base.
Intent failSafeIntent(bool emergency);

std::string explainGuarded(const GuardedIntent& g);

} // namespace lumen::director2
