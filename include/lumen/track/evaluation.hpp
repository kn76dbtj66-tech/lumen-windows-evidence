#pragma once
// Evaluation harness metrics + honest target comparison. A metric that
// misses its target is reported as missed — never rounded into a pass.
#include <map>
#include <string>
#include <vector>

namespace lumen::track {

double meanAbsoluteError(const std::vector<double>& predicted, const std::vector<double>& truth);
// Event F1 with tolerance window (beats, section boundaries): greedy match.
struct EventScore { double precision = 0, recall = 0, f1 = 0; std::size_t matched = 0; };
EventScore eventF1(const std::vector<double>& predicted, const std::vector<double>& truth,
                   double toleranceSec);
double labelAccuracy(const std::vector<std::string>& predicted, const std::vector<std::string>& truth);

struct MetricTarget {
    std::string name;
    double threshold = 0;
    bool higherIsBetter = true;
    std::string note;  // why this target, and its limits
};
struct MetricResult {
    std::string name;
    double value = 0, threshold = 0;
    bool higherIsBetter = true;
    bool measured = false;  // false = not measured (reported, not hidden)
    bool passed = false;
    std::string note;
};
// Default targets for synthetic-track intelligence. Deliberately modest:
// synthetic success does NOT imply real-world concert performance.
std::vector<MetricTarget> defaultTargets();
std::vector<MetricResult> evaluateAgainstTargets(
    const std::map<std::string, double>& metrics,
    const std::vector<MetricTarget>& targets = defaultTargets());
std::string evaluationReportText(const std::vector<MetricResult>& results,
                                 const std::string& scopeNote);

}  // namespace lumen::track
