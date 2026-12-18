#pragma once
// Umbrella header + composed director5 pipeline (AI suggest/preview/
// apply-as-virtual-intent hook):
//   director4 preview (arc/phrase/exposure/autonomy/journal)
//   -> candidate generation (legal tighten/rebalance variants)
//   -> multi-objective scoring + Pareto selection
//   -> spatial choreography
//   -> transition-path plan from the last granted virtual look.
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// and no output-enable path exists in this module. The final intent
// never exceeds director4's final intent in intensity, strobe,
// movement speed/amplitude or audience/house weight; Emergency and
// operator blackout pass through director5 untouched.
#include "lumen/director5/candidates.hpp"
#include "lumen/director5/rehearsal.hpp"
#include "lumen/director5/spatial.hpp"
#include "lumen/director5/transition5.hpp"

namespace lumen::director5 {

struct Director5Config {
    d4::Director4Config director4;
    CandidateConfig candidates;
    ScoreWeights weights;
    SpatialConfig spatial;
    Transition5Config transition;
    bool autoPattern = true;  // use suggestedPattern when input is None
    bool valid(std::string* err = nullptr) const;
};

struct Preview5 {
    d4::Preview4 base;                  // director4 result, untouched
    std::vector<Candidate> candidates;  // scored, Pareto-marked
    int chosen = -1;                    // index into candidates
    VariantKind chosenKind = VariantKind::AsGranted;
    GuardedSpatial spatial;
    TransitionPlan5 transition;
    d2::Intent finalIntent;             // after director5 tightening
    std::vector<std::string> codes;     // every director5 change, stable
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director5 {
public:
    explicit Director5(Director5Config cfg = {});
    const Director5Config& config() const { return cfg_; }
    d4::Director4& director4() { return dir4_; }

    // One Director tick. `spatial` pattern None + autoPattern uses the
    // situation's suggested pattern. Invariants: see header comment;
    // the transition path is planned from the last *granted* virtual
    // look (or from the final intent itself on the first tick).
    Preview5 preview(const d2::Situation& s, const d3::Signals3& sig,
                     const d2::TasteProfile& taste,
                     const d2::OperatorState& op, std::int64_t nowMs,
                     double songProgress = -1, double showProgress = -1,
                     const SpatialInput& spatial = {});

    void reset();  // show restart: director4 reset + path memory cleared
private:
    Director5Config cfg_;
    d4::Director4 dir4_;
    std::optional<d2::Intent> lastGranted_;
};

// Replay a scripted timeline through a fresh Director5 (rehearsal.hpp
// types). Cue timestamps accumulate from holdSec; invalid cues are
// reported in issues and skipped, never silently repaired.
RehearsalReport runRehearsal(const std::vector<RehearsalCue>& cues,
                             const Director5Config& cfg = {},
                             const d2::TasteProfile& taste = {},
                             const d2::OperatorState& op = {});

// Coverage self-report: one line per director5 stage with key limits.
std::string coverageReport5();

} // namespace lumen::director5
