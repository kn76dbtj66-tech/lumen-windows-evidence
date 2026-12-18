#pragma once
// LUMEN hal10 -- quantitative reliability / availability / spares planning.
//
// hal4 reacted to failures and hal6 tracked fleet lifecycle; this module
// prices failure before the show: steady-state availability from
// MTBF/MTTR, exponential mission reliability over a show duration,
// series / parallel / k-out-of-n composition, redundant-pair reliability
// with imperfect failover coverage, and Poisson spares sizing (stockout
// probability and the smallest spare count meeting a service level).
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here opens
// a device, polls health, fails anything over, transmits, or enables
// output. MTBF figures are caller-supplied planning inputs; the
// exponential (constant hazard) assumption is stated, not hidden.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal10 {

// MTBF / (MTBF + MTTR); degenerate MTBF -> 0, zero MTTR -> 1.
[[nodiscard]] double availability(double mtbfHours, double mttrHours);
// 1/MTBF failures per hour; degenerate MTBF -> 0.
[[nodiscard]] double failureRatePerHour(double mtbfHours);
// exp(-missionHours / MTBF); degenerate MTBF -> 0, zero mission -> 1.
[[nodiscard]] double missionReliability(double mtbfHours, double missionHours);
// units * missionHours / MTBF (Poisson mean of failures in the window).
[[nodiscard]] double expectedFailures(int units, double missionHours, double mtbfHours);
// (1 - availability) * 8760.
[[nodiscard]] double downtimeHoursPerYear(double availabilityFraction);

// Probabilities are clamped to [0,1]; empty series -> 1 (vacuous),
// empty parallel -> 0 (nothing to carry the load).
[[nodiscard]] double seriesReliability(const std::vector<double>& probabilities);
[[nodiscard]] double parallelReliability(const std::vector<double>& probabilities);
// P(at least k of the units work), heterogeneous probabilities, exact DP.
// k <= 0 -> 1, k > n -> 0.
[[nodiscard]] double kOutOfNReliability(int k, const std::vector<double>& probabilities);
// Primary, else backup if failover itself works: p1 + (1-p1)*coverage*p2.
[[nodiscard]] double redundantPairReliability(double pPrimary, double pBackup,
                                              double failoverCoverage);

// Poisson CDF P(X <= k) for mean lambda; stable term recurrence.
[[nodiscard]] double poissonCdf(int k, double lambda);
// P(failures in window > spares on the shelf).
[[nodiscard]] double stockoutProbability(double meanFailures, int spares);
// Smallest spare count whose CDF reaches `serviceLevel` (clamped (0,1));
// search capped so a pathological lambda cannot loop forever.
[[nodiscard]] int requiredSpares(double meanFailures, double serviceLevel = 0.95);

struct ReliabilityComponent {
    std::string id;
    double mtbfHours = 50000.0;
    double mttrHours = 4.0;      // swap/repair with a spare on site
    double restockHours = 72.0;  // added to MTTR when spares == 0
    int quantity = 1;            // series units (any one failing hurts)
    int spares = 0;
    bool critical = true;        // included in system composition
};

enum class ReliabilityVerdict { Robust, Adequate, Fragile, Unacceptable };
[[nodiscard]] const char* reliabilityVerdictName(ReliabilityVerdict v);

struct ReliabilityEvaluation {
    double availability = 1.0;         // series over critical components
    double missionReliability = 1.0;   // no critical failure during mission
    double expectedFailures = 0.0;     // critical components, mission window
    double downtimeHoursPerYear = 0.0;
    std::optional<std::string> weakestComponentId;  // lowest mission R
    ReliabilityVerdict verdict = ReliabilityVerdict::Robust;
    std::vector<hal2::Issue> issues;
};

struct SpareRecommendation {
    std::string componentId;
    double meanFailures = 0.0;  // over the planning window
    int currentSpares = 0;
    int recommendedSpares = 0;
    double stockoutNow = 0.0;
    double stockoutRecommended = 0.0;
};

class ReliabilityPlan {
public:
    bool addComponent(const ReliabilityComponent& component, std::string* error = nullptr);
    bool removeComponent(const std::string& id);
    [[nodiscard]] const std::vector<ReliabilityComponent>& components() const {
        return components_;
    }
    [[nodiscard]] const ReliabilityComponent* findComponent(const std::string& id) const;

    // Effective MTTR including restock wait when no spare is held.
    [[nodiscard]] static double effectiveMttrHours(const ReliabilityComponent& c);
    // Mission reliability of one component line (quantity in series).
    [[nodiscard]] static double componentMissionReliability(const ReliabilityComponent& c,
                                                            double missionHours);

    // Verdict on mission reliability: >=0.99 Robust, >=0.95 Adequate,
    // >=0.90 Fragile, else Unacceptable. Availability vs target is an
    // issue, not silently folded into the verdict.
    [[nodiscard]] ReliabilityEvaluation evaluate(double missionHours,
                                                 double targetAvailability = 0.999) const;
    // Spares for a replenishment window (e.g. tour leg), per component.
    [[nodiscard]] std::vector<SpareRecommendation> recommendSpares(
        double windowHours, double serviceLevel = 0.95) const;
    // Raise spares to recommendations; returns components changed.
    int applySpareRecommendations(const std::vector<SpareRecommendation>& recommendations);
    // What-if copy with every MTBF scaled (plan itself unchanged).
    [[nodiscard]] ReliabilityPlan withMtbfScale(double factor) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary(double missionHours = 4.0) const;
    [[nodiscard]] std::string toCsv() const;

private:
    std::vector<ReliabilityComponent> components_;
};

}  // namespace lumen::hal10
