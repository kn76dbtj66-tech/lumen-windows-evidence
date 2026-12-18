// LUMEN audio8 — acoustic feedback (howling) early warning + ring-out plan.
// Narrowband peaks that persist AND grow are the classic pre-howl signature;
// a sustained musical note persists but does not grow. Preview/suggestion
// only: notch plans are for a human operator, never applied to any output.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio8 {

struct FeedbackOptions {
    int fftSize = 4096;
    int hop = 1024;
    double minHz = 80.0;
    double maxHz = 14000.0;
    double prominenceDb = 10.0;   // peak above local spectral median
    double minPersistence01 = 0.35;
    std::size_t maxCandidates = 12;
};

struct FeedbackCandidate {
    double hz = 0.0;
    double levelDb = -120.0;        // mean peak level, dBFS-ish (bin magnitude)
    double prominenceDb = 0.0;      // above local median
    double growthDbPerSec = 0.0;    // linear regression slope of peak level
    double persistence01 = 0.0;     // fraction of frames peak was present
    double qEstimate = 0.0;         // hz / -6 dB bandwidth (capped)
    double risk01 = 0.0;
    std::string reason;
};

struct FeedbackReport {
    bool valid = false;
    std::vector<FeedbackCandidate> candidates;  // sorted by risk, descending
    double risk01 = 0.0;                        // max candidate risk
    double gainMarginDb = 24.0;                 // heuristic headroom estimate
    std::string verdict = "no-data";            // safe|watch|warning|howling-risk
};

FeedbackReport analyzeFeedback(std::span<const float> mono, int sampleRate,
                               const FeedbackOptions& opts = {});

struct NotchSuggestion {
    double hz = 0.0;
    double q = 16.0;
    double depthDb = 6.0;   // cut, positive number, bounded [3, 12]
    int order = 0;          // ring-out order, riskiest first
    std::string reason;     // preview only — a human decides
};

// Ring-out plan: bounded narrow cuts for the riskiest candidates only.
std::vector<NotchSuggestion> ringOutPlan(const FeedbackReport& report,
                                         std::size_t maxNotches = 6,
                                         double minRisk01 = 0.35);

std::string explainFeedback(const FeedbackReport& report);
std::string feedbackJson(const FeedbackReport& report);

} // namespace lumen::audio8
