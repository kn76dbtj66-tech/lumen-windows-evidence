// LUMEN audio10 — objective quality metrics + listening-test statistics.
// Metrics compare a test signal against a reference (codec preview, repair
// preview, echo canceller output...). The MOS-like proxy is a documented
// heuristic mapping, NOT PESQ/POLQA and not a substitute for listening.
#pragma once
#include <span>
#include <string>
#include <vector>

namespace lumen::audio10 {

struct QualityReport {
    bool valid = false;
    int lagSamples = 0;          // test delayed by this vs reference
    double lagMs = 0.0;
    double correlation01 = 0.0;  // after alignment, -1..1
    double snrDb = 0.0;          // gain-sensitive
    double siSdrDb = 0.0;        // scale-invariant SDR
    double segmentalSnrDb = 0.0; // 20 ms frames, clipped [-10, 35]
    double logSpectralDistanceDb = 0.0;
    double spectralConvergence01 = 0.0;  // 0 identical .. 1 unrelated
    double gainErrorDb = 0.0;    // test RMS - ref RMS after alignment
    double peakDbFs = -120.0, clippingFraction01 = 0.0;
    double mosProxy = 1.0;       // heuristic 1..5 (see README limits)
    std::string verdict;         // excellent/good/fair/poor/bad/silent-ref
};
// align=true searches lag in +/-maxLagMs via FFT cross-correlation, then
// all metrics use the overlap region.
QualityReport compareSignals(std::span<const float> reference,
                             std::span<const float> test, int sampleRate,
                             bool align = true, double maxLagMs = 50.0);
std::string qualityJson(const QualityReport& r);
std::string explainQuality(const QualityReport& r);

// ---- MUSHRA-style listening test ------------------------------------------
struct MushraRating {
    std::string condition;   // e.g. "hidden-ref", "anchor-3.5k", "codec-a"
    std::string listener;
    double score = 0.0;      // 0..100
};
struct MushraCondition {
    std::string condition;
    int n = 0;
    double mean = 0.0, stdDev = 0.0, ci95HalfWidth = 0.0;
};
struct MushraReport {
    bool valid = false;
    std::vector<MushraCondition> conditions;  // ranked by mean desc
    std::vector<std::string> unreliableListeners;  // hidden-ref < threshold
    int listeners = 0, ratingsUsed = 0;
};
// Listeners who score the hidden reference below refThreshold are flagged
// and excluded from condition means (standard MUSHRA screening).
MushraReport analyzeMushra(const std::vector<MushraRating>& ratings,
                           const std::string& hiddenRefCondition = "hidden-ref",
                           double refThreshold = 90.0);
std::string mushraJson(const MushraReport& r);

// ---- ABX ------------------------------------------------------------------
struct AbxReport {
    bool valid = false;
    int trials = 0, correct = 0;
    double pValue = 1.0;       // exact one-sided binomial P(X >= correct)
    bool significant05 = false;
    std::string verdict;       // audible-difference / inconclusive / chance
};
AbxReport analyzeAbx(int trials, int correct);
double binomialTailP(int trials, int atLeast);  // p = 0.5

} // namespace lumen::audio10
