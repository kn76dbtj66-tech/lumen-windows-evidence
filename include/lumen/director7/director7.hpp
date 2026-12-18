#pragma once
// Umbrella header + composed director7 pipeline (AI suggest/preview/
// apply-as-virtual-intent hook):
//   director6 preview (robust / motif / audit)
//   -> multi-operator consensus (vetoes + caps + disagreement)
//   -> per-situation teach calibration cap
//   -> show-budget gate (soft ramp, strobe hard-stop when spent)
//   -> budget debit of the granted virtual look.
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// and no output-enable path exists in this module. The final intent
// never exceeds director6's final intent in intensity, strobe,
// movement speed/amplitude or audience/house weight; Emergency and
// operator blackout pass through untouched, house is never dimmed.
#include "lumen/director7/budget.hpp"
#include "lumen/director7/calibration.hpp"
#include "lumen/director7/consensus.hpp"
#include "lumen/director7/scenario.hpp"

namespace lumen::director7 {

struct Director7Config {
    d6::Director6Config director6;
    ConsensusConfig consensus;
    BudgetConfig budget;
    CalibrationConfig calibration;
    bool enableConsensus = true;
    bool enableBudget = true;
    bool enableCalibration = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director7 extras. holdSec < 0 derives the budget dt from
// elapsed time since the previous tick (first tick: 0); an explicit
// holdSec is the planned hold of this look and is clamped by the
// budget's maxDtSec. Votes are evaluated at nowMs.
struct Input7 {
    std::vector<Vote> votes;
    double holdSec = -1.0;
};

struct Preview7 {
    d6::Preview6 base;              // director6 result, untouched
    Consensus consensus;            // operator verdict for this tick
    CalibrationCap calibration;     // teach cap for this situation
    BudgetState budget;             // show budget after this tick
    d2::Intent finalIntent;         // after director7 tightening
    std::vector<std::string> codes; // every director7 change, stable
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director7 {
public:
    explicit Director7(Director7Config cfg = {});
    const Director7Config& config() const { return cfg_; }
    d6::Director6& director6() { return dir6_; }
    const ShowBudget& budget() const { return budget_; }
    const TeachCalibration& calibration() const { return calibration_; }

    Preview7 preview(const d2::Situation& s, const d3::Signals3& sig,
                     const d2::TasteProfile& taste,
                     const d2::OperatorState& op, std::int64_t nowMs,
                     double songProgress = -1, double showProgress = -1,
                     const d5::SpatialInput& spatial = {},
                     const Input7& input = {});

    // Teach hook: record an operator verdict for a situation kind.
    // Affects future ticks only; never loosens anything.
    bool teach(d3::Situation19 kind, TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return calibration_.teach(kind, verdict, nowMs, magnitude);
    }

    void reset();  // show restart: director6 + budget + clock cleared;
                   // teach calibration survives (it is show-to-show
                   // taste, with its own decay) — see resetCalibration.
    void resetCalibration() { calibration_.reset(); }
private:
    Director7Config cfg_;
    d6::Director6 dir6_;
    ShowBudget budget_;
    TeachCalibration calibration_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director7 stage with key limits.
std::string coverageReport7();

} // namespace lumen::director7
