#include "lumen/track/evaluation.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::track {

double meanAbsoluteError(const std::vector<double>& predicted,
                         const std::vector<double>& truth) {
    std::size_t n = std::min(predicted.size(), truth.size());
    if (n == 0) return -1;
    double s = 0;
    for (std::size_t i = 0; i < n; ++i) s += std::abs(predicted[i] - truth[i]);
    return s / n;
}

EventScore eventF1(const std::vector<double>& predicted, const std::vector<double>& truth,
                   double toleranceSec) {
    EventScore sc;
    std::vector<bool> used(truth.size(), false);
    for (double p : predicted) {
        double bestDist = toleranceSec + 1; std::size_t best = truth.size();
        for (std::size_t i = 0; i < truth.size(); ++i) {
            if (used[i]) continue;
            double d = std::abs(p - truth[i]);
            if (d <= toleranceSec && d < bestDist) { bestDist = d; best = i; }
        }
        if (best < truth.size()) { used[best] = true; ++sc.matched; }
    }
    sc.precision = predicted.empty() ? 0 : double(sc.matched) / predicted.size();
    sc.recall = truth.empty() ? 0 : double(sc.matched) / truth.size();
    sc.f1 = (sc.precision + sc.recall) > 0
                ? 2 * sc.precision * sc.recall / (sc.precision + sc.recall) : 0;
    return sc;
}

double labelAccuracy(const std::vector<std::string>& predicted,
                     const std::vector<std::string>& truth) {
    std::size_t n = std::min(predicted.size(), truth.size());
    if (n == 0) return -1;
    std::size_t ok = 0;
    for (std::size_t i = 0; i < n; ++i) if (predicted[i] == truth[i]) ++ok;
    return double(ok) / n;
}

std::vector<MetricTarget> defaultTargets() {
    return {
        {"bpm_mae", 2.0, false, "synthetic tracks, known tempo; real audio will be worse"},
        {"beat_f1_70ms", 0.80, true, "beat grid vs ground truth, 70 ms tolerance"},
        {"section_boundary_f1_1s", 0.60, true, "bar-quantised boundaries, 1 s tolerance"},
        {"section_label_accuracy", 0.60, true, "per-second section label agreement"},
        {"fingerprint_recall", 0.90, true, "enrolled synthetic excerpts recognised"},
        {"fingerprint_false_accept", 0.05, false, "unenrolled tracks must be rejected"},
        {"sync_lock_latency_sec", 3.0, false, "simulated observations at 2 Hz"},
        {"sync_position_mae_sec", 0.15, false, "while Locked, simulated noise"},
        {"seek_reacquire_sec", 3.0, false, "known seek event to re-lock"},
    };
}

std::vector<MetricResult> evaluateAgainstTargets(
    const std::map<std::string, double>& metrics,
    const std::vector<MetricTarget>& targets) {
    std::vector<MetricResult> out;
    for (auto& t : targets) {
        MetricResult r;
        r.name = t.name; r.threshold = t.threshold;
        r.higherIsBetter = t.higherIsBetter; r.note = t.note;
        auto it = metrics.find(t.name);
        if (it == metrics.end()) {
            r.measured = false; r.passed = false;
        } else {
            r.measured = true; r.value = it->second;
            r.passed = t.higherIsBetter ? r.value >= t.threshold
                                        : r.value <= t.threshold;
        }
        out.push_back(r);
    }
    return out;
}

std::string evaluationReportText(const std::vector<MetricResult>& results,
                                 const std::string& scopeNote) {
    std::ostringstream o;
    o << "Track Intelligence evaluation\nScope: " << scopeNote << "\n";
    int passed = 0, measured = 0;
    for (auto& r : results) {
        o << "  " << r.name << ": ";
        if (!r.measured) o << "NOT MEASURED";
        else {
            ++measured;
            if (r.passed) ++passed;
            o << r.value << (r.higherIsBetter ? " >= " : " <= ") << r.threshold
              << " -> " << (r.passed ? "PASS" : "MISS");
        }
        o << "  (" << r.note << ")\n";
    }
    o << "Passed " << passed << "/" << measured << " measured, "
      << (results.size() - measured) << " not measured. "
      << "Synthetic/simulated results do not claim real-world performance.\n";
    return o.str();
}

}  // namespace lumen::track
