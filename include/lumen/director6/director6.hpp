#pragma once
// Umbrella header + composed director6 pipeline (AI suggest/preview/
// apply-as-virtual-intent hook):
//   director5 preview (candidates / spatial / transition path)
//   -> signal robustness (distrust tightens, never loosens)
//   -> motif memory (theme recall / anti-photocopy variation)
//   -> audit append (hash-chained record of the decision).
// Horizon forecast planning is exposed separately (planForecast) and
// is advisory: it grants nothing. Dry run only: a "granted" decision
// is granted to the *virtual* output (visualizer / channel monitor).
// Nothing is output anywhere, and no output-enable path exists in this
// module. The final intent never exceeds director5's final intent in
// intensity, strobe, movement speed/amplitude or audience/house
// weight; Emergency and operator blackout pass through untouched.
#include "lumen/director6/audit.hpp"
#include "lumen/director6/forecast.hpp"
#include "lumen/director6/motif.hpp"
#include "lumen/director6/robust.hpp"

namespace lumen::director6 {

struct Director6Config {
    d5::Director5Config director5;
    RobustConfig robust;
    MotifConfig motif;
    ForecastConfig forecast;
    std::size_t auditCapacity = 4096;  // [1, 1'000'000]
    bool enableMotif = true;
    bool valid(std::string* err = nullptr) const;
};

struct Preview6 {
    d5::Preview5 base;          // director5 result, untouched
    SignalHealth health;        // input-trust verdict for this tick
    GuardedMotif motif;         // motif stage result
    d2::Intent finalIntent;     // after director6 tightening
    std::vector<std::string> codes;  // every director6 change, stable
    std::int64_t auditSeq = 0;  // seq of this tick's audit record
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director6 {
public:
    explicit Director6(Director6Config cfg = {});
    const Director6Config& config() const { return cfg_; }
    d5::Director5& director5() { return dir5_; }
    const MotifMemory& motifMemory() const { return motif_; }
    const AuditLog& auditLog() const { return audit_; }

    // One Director tick. Motif memory only records looks actually
    // granted to the virtual output (proposals the operator never saw
    // do not become "themes"); the audit log records every tick,
    // granted or not. Invariants: see header comment.
    Preview6 preview(const d2::Situation& s, const d3::Signals3& sig,
                     const d2::TasteProfile& taste,
                     const d2::OperatorState& op, std::int64_t nowMs,
                     double songProgress = -1, double showProgress = -1,
                     const d5::SpatialInput& spatial = {});

    // Advisory horizon plan over predicted steps, priced from the
    // last granted virtual look when there is one. Grants nothing.
    HorizonPlan planForecast(const std::vector<ForecastStep>& steps,
                             const d2::TasteProfile& taste = {}) const;

    void reset();  // show restart: all state cleared incl. audit chain
private:
    Director6Config cfg_;
    d5::Director5 dir5_;
    SignalMonitor monitor_;
    MotifMemory motif_;
    AuditLog audit_;
    std::optional<d2::Intent> lastGranted_;
};

// Coverage self-report: one line per director6 stage with key limits.
std::string coverageReport6();

} // namespace lumen::director6
