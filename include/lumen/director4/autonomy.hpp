#pragma once
// Operator autonomy, decision journal, undo and Teach feedback.
// The Director proposes; how much it may grant (virtually) without the
// operator is explicit state, never implied: Off / Advisory (propose
// only) / Assisted (small changes grant, big or strobing changes ask) /
// Auto (grant above a confidence floor). Operator takeover drops the
// effective level to Advisory until handback; veto reverts to the
// previous granted look; every decision is journaled with stable codes
// so "why did it do that / why not" is answerable. Teach feedback
// adapts taste within hard bounds and can never widen safety caps.
// Emergency grants at every level, including Off and during takeover.
#include "lumen/director4/arc.hpp"

namespace lumen::director4 {

enum class AutonomyLevel { Off, Advisory, Assisted, Auto };
const char* toString(AutonomyLevel l);
std::optional<AutonomyLevel> parseAutonomyLevel(const std::string& id);

enum class DecisionOutcome {
    Proposed,         // advisory: shown, not granted
    NeedsConfirm,     // assisted/auto: waiting for the operator
    GrantedVirtual,   // granted to the virtual output
    Vetoed,           // operator vetoed (reverted if it had granted)
    BlockedOff,       // autonomy Off (non-emergency)
    EmergencyGranted, // emergency: grants regardless of level/takeover
    HeldBlackout      // operator blackout: nothing grants over it
};
const char* toString(DecisionOutcome o);

struct AutonomyConfig {
    double assistedConfirmDistance = 0.35;  // intent distance needing confirm
    double autoMinConfidence = 0.55;        // auto grants at/above this
    std::int64_t vetoWindowMs = 5000;       // veto/confirm window
    bool valid(std::string* err = nullptr) const;
};

struct Decision {
    std::int64_t id = 0;
    d3::Situation19 kind = d3::Situation19::Unknown;
    d2::Intent intent;
    double confidence = 0;
    std::int64_t atMs = 0;
    DecisionOutcome outcome = DecisionOutcome::Proposed;
    std::vector<std::string> codes;
    bool granted() const {
        return outcome == DecisionOutcome::GrantedVirtual ||
               outcome == DecisionOutcome::EmergencyGranted;
    }
};

// Bounded Teach adaptation. Scales stay inside hard clamps no matter how
// much feedback arrives; strobe affinity can only ever *remove* strobe
// permission from taste, never grant it back over a safety cap.
struct TeachAdaptation {
    double intensityScale = 1.0;    // [0.5, 1.25]
    double movementScale = 1.0;     // [0.25, 1.5]
    double saturationScale = 1.0;   // [0.5, 1.25]
    double strobeAffinity = 0.0;    // [-1,1]; <= -0.6 disables taste strobe
    int feedbackCount = 0;
};

class DirectorSession {
public:
    explicit DirectorSession(AutonomyConfig cfg = {}) : cfg_(cfg) {}
    const AutonomyConfig& config() const { return cfg_; }

    void setLevel(AutonomyLevel l) { level_ = l; }
    AutonomyLevel level() const { return level_; }
    // Operator takeover: effective level drops to Advisory (proposals
    // still shown) until handback. Emergency still grants.
    void takeover() { takeover_ = true; }
    void handback() { takeover_ = false; }
    bool takenOver() const { return takeover_; }
    AutonomyLevel effectiveLevel() const {
        return takeover_ ? AutonomyLevel::Advisory : level_;
    }

    // Submit a director3/4-tightened intent for an autonomy decision.
    // The decision is journaled whatever the outcome. `blackout` holds
    // everything except Emergency.
    Decision propose(const d2::Intent& intent, d3::Situation19 kind,
                     double confidence, std::int64_t nowMs,
                     bool blackout = false);

    // Confirm a NeedsConfirm decision (within the veto window) -> grants
    // it virtually. Veto a proposed/needs-confirm decision, or veto a
    // granted one within the window -> reverts current look to the
    // previous granted intent. Returns false for unknown/expired ids.
    bool confirm(std::int64_t id, std::int64_t nowMs);
    bool veto(std::int64_t id, std::int64_t nowMs);

    // Undo/redo over granted virtual looks. Undo returns the look to
    // render now (previous granted), or nullopt when nothing to undo.
    std::optional<d2::Intent> undo();
    std::optional<d2::Intent> redo();
    bool canUndo() const { return undoStack_.size() > 1; }
    bool canRedo() const { return !redoStack_.empty(); }
    std::optional<d2::Intent> currentLook() const;

    // Teach: +1 liked this kind of look, -1 disliked. Step size decays
    // with feedback count so early feedback teaches, late feedback
    // fine-tunes; scales are hard-clamped (see TeachAdaptation).
    void teach(int feedback, d3::Situation19 kind, const d2::Intent& look);
    TeachAdaptation adaptation() const { return adapt_; }
    // Apply adaptation on top of a base taste profile, re-clamped to
    // TasteProfile's own safe ranges.
    d2::TasteProfile adaptedTaste(const d2::TasteProfile& base) const;

    // Confidence calibration from operator behaviour: confirmations and
    // vetoes of needs-confirm decisions form a Beta-smoothed acceptance
    // rate; calibrated confidence pulls raw confidence toward it.
    double acceptanceRate() const;  // [0,1], 0.5 = no evidence yet
    double calibratedConfidence(double raw) const;
    int confirms() const { return confirms_; }
    int vetoes() const { return vetoes_; }

    const std::deque<Decision>& journal() const { return journal_; }
    std::optional<Decision> decision(std::int64_t id) const;
    std::string explainDecision(std::int64_t id) const;
    // Why would this intent not grant right now? Empty = it would.
    std::vector<std::string> whyNot(const d2::Intent& intent,
                                    d3::Situation19 kind, double confidence,
                                    bool blackout = false) const;
    void reset();
private:
    AutonomyConfig cfg_;
    AutonomyLevel level_ = AutonomyLevel::Advisory;
    bool takeover_ = false;
    std::deque<Decision> journal_;
    std::vector<d2::Intent> undoStack_;  // granted looks, back = current
    std::vector<d2::Intent> redoStack_;
    TeachAdaptation adapt_;
    int confirms_ = 0, vetoes_ = 0;
    std::int64_t nextId_ = 1;
    static constexpr std::size_t kMaxJournal = 512;
    Decision* findMutable(std::int64_t id);
    void grantLook(const d2::Intent& intent);
};

} // namespace lumen::director4
