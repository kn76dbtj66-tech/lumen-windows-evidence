#pragma once
// LUMEN fixture depth-10: spares & reliability planning (lumen::fix10).
//
// How many spare units make "at least N working through the show" likely
// enough, from caller-entered MTBF (or a directly entered per-show failure
// probability) under an explicit independent-failures binomial model.
// The model is labelled wherever shown: real failures correlate (power,
// heat, transport damage, same-batch defects) and MTBF figures are only as
// good as whoever entered them — a probability here is a planning dial,
// not a promise. Demo mode only: data, nothing polls hardware or outputs.
//
// Unknown stays unknown: no MTBF and no entered probability means the
// reliability is unknown (nullopt, named), never assumed perfect or zero.
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix10 {

struct FleetItem {
    std::string id;
    std::string label;
    int deployed = 0;                       // units that must work
    std::optional<double> mtbfHours;        // absent = unknown
    std::optional<double> failureProbPerShow; // overrides MTBF when set [0,1]
    std::optional<double> unitCost;         // currency-agnostic, per spare
    std::optional<double> unitWeightKg;
};

struct SparesIssue {
    std::string code;
    std::string detail;
};
[[nodiscard]] std::vector<SparesIssue> validateSpares(const std::vector<FleetItem>& items,
                                                      double showHours);

// Per-unit failure probability over the show: entered value, else
// 1-exp(-showHours/MTBF). nullopt when unknown or inputs invalid.
[[nodiscard]] std::optional<double> failureProbability(const FleetItem& item, double showHours);

// Binomial helpers (independent units, same p). Probabilities in [0,1];
// nullopt on invalid n/k/p. Numerically stable recurrence, no factorials.
[[nodiscard]] std::optional<double> probAtLeastKWorking(int units, int needWorking, double pFail);
[[nodiscard]] std::optional<double> probExactlyKFailures(int units, int failures, double pFail);
[[nodiscard]] std::optional<double> expectedFailures(int units, double pFail);

struct SparesPlan {
    std::string itemId;
    bool known = false;                 // false: reliability unknown, named
    std::optional<double> pFail;
    std::optional<double> probNoSpare;  // P(all deployed survive)
    // Smallest spare count reaching targetConfidence, searching 0..cap.
    // Absent when unknown, or when even `cap` spares cannot reach it
    // (then probAtCap says how close the cap gets).
    std::optional<int> sparesNeeded;
    std::optional<double> probWithSpares; // at sparesNeeded, when found
    std::optional<double> probAtCap;
    std::optional<double> sparesCost;     // only when unit cost known
    std::optional<double> sparesWeightKg; // only when unit weight known
    std::string modelNote =
        "independent-failure binomial from entered MTBF/probability; "
        "correlated failures not modelled";
};

[[nodiscard]] SparesPlan planSpares(const FleetItem& item, double showHours,
                                    double targetConfidence = 0.99, int spareCap = 50);

struct SparesReport {
    std::vector<SparesPlan> plans;
    std::vector<SparesIssue> issues;
    int unknownItems = 0;
    // Totals only over items whose spares/cost/weight are all known;
    // absent (not zero) when any planned item lacks the figure.
    std::optional<int> totalSpares;
    std::optional<double> totalCost;
    std::optional<double> totalWeightKg;
};
[[nodiscard]] SparesReport planAllSpares(const std::vector<FleetItem>& items, double showHours,
                                         double targetConfidence = 0.99, int spareCap = 50);

// ------------------------------------------------------- system reliability
// Series: every component must work. Parallel: at least one must work.
// Empty list is invalid (nullopt), not silently 1 or 0.
[[nodiscard]] std::optional<double> seriesReliability(const std::vector<double>& reliabilities);
[[nodiscard]] std::optional<double> parallelReliability(const std::vector<double>& reliabilities);
// k-out-of-n redundancy is probAtLeastKWorking with pFail = 1-reliability.

} // namespace lumen::fix10
