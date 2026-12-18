// converse7: confidence calibration, evidence fusion, simulation.
#include "lumen/converse7/converse7.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace lumen::converse7 {

CalibrationReport calibrate(const std::vector<CalSample>& samples,
                            int binCount) {
    CalibrationReport rep;
    binCount = std::clamp(binCount, 1, 50);
    rep.bins.resize(static_cast<std::size_t>(binCount));
    for (int i = 0; i < binCount; ++i) {
        rep.bins[static_cast<std::size_t>(i)].lo =
            static_cast<double>(i) / binCount;
        rep.bins[static_cast<std::size_t>(i)].hi =
            static_cast<double>(i + 1) / binCount;
    }
    rep.n = static_cast<int>(samples.size());
    if (samples.empty()) return rep;
    std::vector<double> predSum(static_cast<std::size_t>(binCount), 0.0);
    std::vector<int> posCount(static_cast<std::size_t>(binCount), 0);
    double brier = 0.0;
    int correct = 0;
    for (const auto& s : samples) {
        double p = clamp01(s.predicted);
        double y = s.outcome ? 1.0 : 0.0;
        brier += (p - y) * (p - y);
        if ((p >= 0.5) == s.outcome) ++correct;
        int b = std::min(static_cast<int>(p * binCount), binCount - 1);
        auto bi = static_cast<std::size_t>(b);
        rep.bins[bi].count++;
        predSum[bi] += p;
        if (s.outcome) posCount[bi]++;
    }
    rep.brier = brier / samples.size();
    rep.accuracyAtHalf = static_cast<double>(correct) / samples.size();
    double ece = 0.0;
    for (int i = 0; i < binCount; ++i) {
        auto bi = static_cast<std::size_t>(i);
        auto& bin = rep.bins[bi];
        if (bin.count == 0) continue;
        bin.meanPredicted = predSum[bi] / bin.count;
        bin.observedRate = static_cast<double>(posCount[bi]) / bin.count;
        ece += (static_cast<double>(bin.count) / samples.size()) *
               std::fabs(bin.meanPredicted - bin.observedRate);
    }
    rep.ece = ece;
    return rep;
}

std::optional<ThresholdChoice> thresholdForPrecision(
    const std::vector<CalSample>& samples, double targetPrecision) {
    double target = clamp01(targetPrecision);
    int positives = 0;
    for (const auto& s : samples)
        if (s.outcome) ++positives;
    if (positives == 0 || samples.empty()) return std::nullopt;
    std::set<double> thresholds;
    for (const auto& s : samples) thresholds.insert(clamp01(s.predicted));
    std::optional<ThresholdChoice> best;
    // Ascending: the first threshold reaching the target has the
    // highest recall among those that reach it.
    for (double t : thresholds) {
        int tp = 0, fp = 0;
        for (const auto& s : samples) {
            if (clamp01(s.predicted) < t) continue;
            if (s.outcome) ++tp;
            else ++fp;
        }
        if (tp + fp == 0) continue;
        double precision = static_cast<double>(tp) / (tp + fp);
        if (precision >= target) {
            ThresholdChoice c;
            c.threshold = t;
            c.precision = precision;
            c.recall = static_cast<double>(tp) / positives;
            c.support = tp + fp;
            best = c;
            break;
        }
    }
    return best;
}

namespace {
double logit(double p) {
    p = std::clamp(p, 1e-6, 1.0 - 1e-6);
    return std::log(p / (1.0 - p));
}
double sigmoid(double x) { return 1.0 / (1.0 + std::exp(-x)); }
}  // namespace

double fuseEvidence(double prior,
                    const std::vector<std::pair<double, double>>& obs) {
    double logOdds = logit(clamp01(prior));
    for (const auto& [prob, reliability] : obs)
        logOdds += clamp01(reliability) * logit(clamp01(prob));
    return sigmoid(logOdds);
}

double decayEvidence(double prob, double age, double halfLife) {
    double p = clamp01(prob);
    if (!(halfLife > 0.0) || !(age > 0.0)) return p;
    double factor = std::pow(0.5, age / halfLife);
    return 0.5 + (p - 0.5) * factor;
}

// ------------------------------------------------------------- simulation
SimResult scoreTranscript(const std::vector<SimStep>& steps,
                          const std::vector<std::string>& replies) {
    SimResult out;
    out.total = static_cast<int>(steps.size());
    for (std::size_t i = 0; i < steps.size(); ++i) {
        bool ok = true;
        std::string step = "step " + std::to_string(i + 1) + ": ";
        if (!steps[i].expectedAct.empty()) {
            ++out.actChecked;
            std::string actual =
                speechActName(classifyAct(steps[i].userText).act);
            if (actual == steps[i].expectedAct) {
                ++out.actCorrect;
            } else {
                ok = false;
                out.failures.push_back(step + "act expected " +
                                       steps[i].expectedAct + " got " +
                                       actual);
            }
        }
        if (!steps[i].expectedContains.empty()) {
            if (i >= replies.size()) {
                ok = false;
                out.failures.push_back(step + "missing reply");
            } else if (foldText(replies[i]).find(
                           foldText(steps[i].expectedContains)) ==
                       std::string::npos) {
                ok = false;
                out.failures.push_back(step + "reply missing '" +
                                       steps[i].expectedContains + "'");
            }
        }
        if (ok) ++out.passed;
    }
    return out;
}

CoverageReport coverageReport(const std::vector<std::string>& expected,
                              const std::vector<std::string>& observed) {
    CoverageReport out;
    std::set<std::string> exp(expected.begin(), expected.end());
    std::set<std::string> obs(observed.begin(), observed.end());
    for (const auto& e : exp)
        (obs.count(e) ? out.covered : out.missing).push_back(e);
    out.ratio = exp.empty() ? 1.0
                            : static_cast<double>(out.covered.size()) /
                                  static_cast<double>(exp.size());
    return out;
}

std::vector<std::pair<std::pair<std::string, std::string>, int>>
confusionPairs(const std::vector<std::string>& expected,
               const std::vector<std::string>& actual) {
    std::map<std::pair<std::string, std::string>, int> counts;
    std::size_t n = std::min(expected.size(), actual.size());
    for (std::size_t i = 0; i < n; ++i)
        if (expected[i] != actual[i])
            counts[{expected[i], actual[i]}]++;
    std::vector<std::pair<std::pair<std::string, std::string>, int>> out(
        counts.begin(), counts.end());
    std::stable_sort(out.begin(), out.end(),
                     [](const auto& a, const auto& b) {
                         if (a.second != b.second) return a.second > b.second;
                         return a.first < b.first;
                     });
    return out;
}

}  // namespace lumen::converse7
