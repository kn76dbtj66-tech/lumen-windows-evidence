#pragma once
// Musical-phrase timing: a look change that lands mid-bar reads as a
// mistake; the same change on the phrase boundary reads as intent.
// PhrasePlanner quantises director transitions to beat / bar / phrase
// (4 bars) / double-phrase boundaries, plans anticipation (pre-arm so a
// predicted Drop lands exactly on the boundary), and tracks tempo with
// outlier rejection. Safety beats musicality: Emergency, house phases
// and Speech always fire immediately, and an unknown tempo falls back
// to immediate with a recorded code — never to a guessed wait.
#include "lumen/director4/arc.hpp"

namespace lumen::director4 {

enum class Quantize { Immediate, NextBeat, NextBar, NextPhrase, NextDoublePhrase };
const char* toString(Quantize q);
std::optional<Quantize> parseQuantize(const std::string& id);

struct MusicalClock {
    double bpm = 0;            // 0 = unknown tempo
    double beatPhase = 0;      // [0,1) within the beat
    double barPhase = 0;       // [0,1) within the bar
    int beatsPerBar = 4;       // [1,12]
    int barInPhrase = 0;       // [0,barsPerPhrase)
    int barsPerPhrase = 4;     // [1,16]
    bool valid(std::string* err = nullptr) const;
    bool hasTempo() const;     // bpm finite and within [30,300]
    double secPerBeat() const; // 0 when no tempo
    double secPerBar() const;
    double secPerPhrase() const;
    // Seconds until the next boundary of each kind; exactly on a
    // boundary = 0 (fire now). -1 when there is no tempo to count with.
    double secToNextBeat() const;
    double secToNextBar() const;
    double secToNextPhrase() const;
    double secToNextDoublePhrase() const;
    double secTo(Quantize q) const;  // Immediate = 0, no tempo = -1
};

struct PhraseConfig {
    double maxWaitSec = 8.0;    // quantisation may never delay beyond this
    double preArmLeadSec = 2.0; // anticipation: arm this long before fade
    double minPredictionConfidence = 0.5;
    bool valid(std::string* err = nullptr) const;
};

struct QuantizedTransition {
    Quantize requested = Quantize::Immediate;
    Quantize effective = Quantize::Immediate;  // after safety/max-wait rules
    std::int64_t fireAtMs = 0;      // when the transition should start
    double waitSec = 0;
    bool onBoundary = true;         // wait is (near) zero / lands on grid
    std::vector<std::string> codes; // e.g. "phrase:quantized_next_bar"
};

// Plan when a transition into `to` should fire. Emergency/house/Speech
// and unknown tempo fire now; a wait beyond maxWaitSec downgrades the
// quantisation step by step (double-phrase -> phrase -> bar -> beat ->
// immediate) rather than holding a stale look.
QuantizedTransition planQuantized(const MusicalClock& clock, Quantize q,
                                  d3::Situation19 to, std::int64_t nowMs,
                                  const PhraseConfig& cfg = {});

// Beats/bars remaining until fireAtMs at the clock's tempo (for a
// countdown readout). -1 fields when tempo is unknown.
struct Countdown { double beats = -1, bars = -1, sec = 0; };
Countdown countdownTo(const MusicalClock& clock, std::int64_t nowMs,
                      std::int64_t fireAtMs);

// --- Anticipation -------------------------------------------------------
struct Prediction {
    d3::Situation19 next = d3::Situation19::Unknown;
    double etaSec = -1;        // seconds until the predicted change, -1 ?
    double confidence = 0;     // [0,1]
    bool valid(std::string* err = nullptr) const;
};

struct AnticipationPlan {
    bool preArm = false;             // worth preparing the next look now
    std::int64_t preArmAtMs = 0;     // start preparing (load palette etc.)
    std::int64_t transitionAtMs = 0; // fade start, lands on a boundary
    Quantize quantize = Quantize::Immediate;
    std::vector<std::string> codes;
};

// Given a predicted section change, align the *landing* to the first
// bar/phrase boundary at or after the ETA (phrase for Drop/Encore,
// bar otherwise), start the fade fadeSec before it, and pre-arm
// preArmLeadSec before that. Low confidence, unknown ETA/tempo or an
// emergency prediction never pre-arms (emergency is never predicted —
// it is operator-declared; a prediction claiming it is refused).
AnticipationPlan planAnticipation(const MusicalClock& clock,
                                  const Prediction& pred, double fadeSec,
                                  std::int64_t nowMs,
                                  const PhraseConfig& cfg = {});

// --- Tempo tracking -----------------------------------------------------
// EMA tempo estimate with outlier rejection: a single wild reading
// (half/double-time errors are the classic beat-tracker failure) is
// rejected; the same jump repeated is accepted as a real tempo change.
// Stability [0,1] reports how consistent recent accepted readings are.
class TempoTracker {
public:
    // Returns true when the reading was accepted into the estimate.
    bool update(double bpm, std::int64_t nowMs);
    double bpm() const { return bpm_; }        // 0 = no estimate yet
    bool hasTempo() const { return bpm_ > 0; }
    double stability() const;                  // [0,1], 0 = no data
    int accepted() const { return accepted_; }
    int rejected() const { return rejected_; }
    bool stale(std::int64_t nowMs, std::int64_t staleAfterMs = 5000) const;
    void reset();
private:
    double bpm_ = 0;
    double pendingJump_ = 0;   // candidate new tempo awaiting confirmation
    int pendingCount_ = 0;
    double jitterEma_ = 0;     // EMA of |reading-estimate|/estimate
    int accepted_ = 0, rejected_ = 0;
    std::int64_t lastMs_ = -1;
};

} // namespace lumen::director4
