#pragma once
// Feedback quality: duplicates, contradictions, annotator agreement,
// trust weighting and dataset sanitising. Bad feedback teaches bad
// taste, so nothing reaches training without passing this audit —
// flagged examples are down-weighted or dropped with a named reason,
// never silently.
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "lumen/teach2/common.hpp"

namespace lumen::teach2 {

struct QualityConfig {
    double nearDuplicateDist = 0.06;   // scene distance = "same look"
    double contradictionDist = 0.10;   // opposite labels this close = clash
    std::size_t spamIdentical = 8;     // identical labels from one operator
    std::size_t minForReliability = 5;
};

struct Contradiction {
    std::string idA, idB;
    double distance = 0.0;
    std::string reason;
};

struct OperatorQuality {
    std::string pseudonym;
    std::size_t examples = 0;
    std::size_t agreements = 0;     // matched consensus on shared looks
    std::size_t disagreements = 0;
    double reliability = 0.5;       // Laplace-smoothed agreement rate
    bool spamSuspected = false;
    double trustWeight = 1.0;       // in [0.1, 1]
};

struct QualityReport {
    std::size_t total = 0;
    std::size_t invalid = 0;
    std::vector<std::pair<std::string, std::string>> duplicatePairs;
    std::vector<Contradiction> contradictions;
    std::size_t transitivityCycles = 0;  // A>B>C>A in pairwise choices
    std::map<std::string, OperatorQuality> operators;
    double cleanFraction = 1.0;  // examples in no duplicate/contradiction
    std::vector<std::string> issues;
    std::string toJson() const;
};

QualityReport auditFeedback(const std::vector<PreferenceExample>& examples,
                            const QualityConfig& config = {});

// Cohen's kappa for two label vectors (same length, values 0/1).
// Returns 0 when undefined (no variance / empty).
double cohensKappa(const std::vector<int>& a, const std::vector<int>& b);
// Kappa between two operators over looks both labelled (quantized key).
// nullopt-equivalent: returns {kappa, sharedLooks}; sharedLooks < 3
// means the kappa is not meaningful.
std::pair<double, std::size_t> operatorKappa(
    const std::vector<PreferenceExample>& examples, const std::string& opA,
    const std::string& opB);

// Exponential recency weight: 1 at `now`, 0.5 one half-life ago.
double recencyWeight(std::int64_t timestamp, std::int64_t now,
                     double halfLifeSeconds);

struct SanitizeOptions {
    bool dropDuplicates = true;       // keep first of each duplicate pair
    bool dropContradictions = false;  // else down-weight both sides
    double contradictionWeight = 0.25;
    bool applyTrust = true;           // multiply by operator trust
    double recencyHalfLifeSeconds = 0.0;  // 0 = no recency decay
    std::int64_t now = 0;
};
struct SanitizedSet {
    std::vector<PreferenceExample> examples;  // weights adjusted
    std::vector<std::string> droppedIds;
    std::map<std::string, std::string> dropReasons;
};
SanitizedSet sanitizeFeedback(const std::vector<PreferenceExample>& examples,
                              const QualityReport& report,
                              const SanitizeOptions& options = {});

}  // namespace lumen::teach2
