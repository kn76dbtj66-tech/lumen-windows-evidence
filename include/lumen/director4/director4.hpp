#pragma once
// Umbrella header + composed director4 pipeline (AI suggest/preview/
// apply-as-virtual-intent hook):
//   teach-adapted taste -> director3 preview19 (classify -> decide ->
//   director2 envelope -> safety19) -> degradation ladder -> show arc
//   -> cumulative exposure -> phrase-quantised timing -> autonomy gate
//   -> decision journal (+ arc/exposure bookkeeping when granted).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// and no output-enable path exists in this module.
#include "lumen/director4/arc.hpp"
#include "lumen/director4/autonomy.hpp"
#include "lumen/director4/exposure.hpp"
#include "lumen/director4/phrase.hpp"

namespace lumen::director4 {

struct Director4Config {
    d3::Safety19Config safety;
    ArcConfig arc;
    ExposureConfig exposure;
    AutonomyConfig autonomy;
    PhraseConfig phrase;
    Quantize quantize = Quantize::NextBar;
    AutonomyLevel initialLevel = AutonomyLevel::Advisory;
    bool valid(std::string* err = nullptr) const;
};

struct Preview4 {
    d3::Preview19 base;                 // director3 result, untouched
    d2::Intent finalIntent;             // after director4 tightening
    std::vector<std::string> codes;     // every director4 change, stable
    QuantizedTransition timing;         // when the change should fire
    Decision decision;                  // journaled autonomy decision
    Degradation degradation = Degradation::Full;
    double arcFactor = 1.0;
    double novelty = 1.0;
    double exposureHeadroom = 1.0;
    double calibratedConfidence = 0;
    std::string explanation;
    bool grantedVirtual() const { return decision.granted(); }
};

// Stateful composed Director. Owns the director2 envelope, director3
// tracker, show arc, exposure ledger, tempo tracker, recovery ramp and
// operator session so a caller (QML binding, test, rehearsal tool) has
// exactly one object to drive per show.
class Director4 {
public:
    explicit Director4(Director4Config cfg = {});
    const Director4Config& config() const { return cfg_; }

    // One Director tick. `songProgress`/`showProgress` are [0,1] or -1
    // unknown. The musical clock is derived from the situation's
    // bpm/beat/bar phase (tempo tracker fills a missing bpm).
    // Invariants: finalIntent never exceeds base.guarded in intensity,
    // strobe, movement speed or audience weight (Emergency: equal,
    // house-full); operator blackout is held; the decision is always
    // journaled; arc/exposure history only records granted looks, and
    // exposure integrates the previous granted look over the elapsed
    // time since the last tick.
    Preview4 preview(const d2::Situation& s, const d3::Signals3& sig,
                     const d2::TasteProfile& taste,
                     const d2::OperatorState& op, std::int64_t nowMs,
                     double songProgress = -1, double showProgress = -1);

    // Anticipation for a predicted next section, using the last seen
    // musical clock. Advisory only — pre-arming prepares a look, it
    // grants nothing.
    AnticipationPlan anticipate(const Prediction& pred, double fadeSec,
                                std::int64_t nowMs) const;

    ShowArc& arc() { return arc_; }
    ExposureLedger& exposure() { return exposure_; }
    DirectorSession& session() { return session_; }
    TempoTracker& tempo() { return tempo_; }
    const MusicalClock& lastClock() const { return lastClock_; }
    void reset();  // show restart: all state cleared, level kept
private:
    Director4Config cfg_;
    d2::SafetyEnvelope envelope_;
    d3::SituationTracker19 tracker_;
    ShowArc arc_;
    ExposureLedger exposure_;
    DirectorSession session_;
    TempoTracker tempo_;
    RecoveryRamp recovery_;
    MusicalClock lastClock_;
    std::optional<d2::Intent> lastGranted_;
    d3::Situation19 lastGrantedKind_ = d3::Situation19::Unknown;
    std::int64_t lastTickMs_ = -1;
    bool wasDegraded_ = false;
};

// Coverage self-report: one line per director4 stage with its key
// limits — diagnostics prove the stages are wired, not stubbed.
std::string coverageReport4();

} // namespace lumen::director4
