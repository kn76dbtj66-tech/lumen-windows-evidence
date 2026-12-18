#pragma once
// LUMEN hal15 -- touring spares / consumables stock planning.
//
// hal6 tracked the adapter fleet and its spares coverage; this module
// answers the quantitative question behind the spares case: given units
// in the rig, an MTBF estimate and tour hours, how many failures should
// be expected, what is the probability of stocking out with the spares
// carried, and how many spares a target service level actually needs
// (Poisson demand model) -- weighed against budget, case weight and
// resupply lead time.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// orders, ships or fits a part, opens a device/socket, transmits
// DMX/RF/network traffic, or enables output. MTBF figures are operator
// estimates and the Poisson model assumes independent constant-rate
// failures; results are labelled planning heuristics, not a reliability
// guarantee. An unknown MTBF never passes silently.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal15 {

// Expected failures over the tour: units * hours / mtbfH. Invalid -> 0.
[[nodiscard]] double expectedFailures(int units, double hours, double mtbfH);
// Poisson stockout probability P(failures > spares) for mean lambda.
// Invalid lambda (< 0 / non-finite) or spares < 0 -> 1 (assume the
// worst, never assume covered). lambda = 0 -> 0.
[[nodiscard]] double poissonStockoutProbability(double lambda, int spares);
// Smallest spares count whose Poisson CDF reaches the service level
// (e.g. 0.95). Invalid inputs -> -1. Capped search at 10000 spares.
[[nodiscard]] int requiredSpares(double lambda, double serviceLevel = 0.95);
// Steady-state availability mtbf / (mtbf + mttr), both hours.
// Invalid -> 0.
[[nodiscard]] double availability(double mtbfH, double mttrH);

struct SpareItem {
    std::string id;
    int unitsInRig = 0;        // fitted units that can fail
    double mtbfH = 0.0;        // 0 = unknown (never passes silently)
    int sparesCarried = 0;
    double unitCost = 0.0;     // currency units, 0 = unknown/free
    double unitWeightKg = 0.0;
    double leadTimeDays = 0.0; // resupply lead time, 0 = unknown
    bool critical = false;     // failure stops the show
    bool substitutable = false;  // another item can cover its role
};

struct SparesSpec {
    std::string id;
    double tourHours = 0.0;         // powered hours, 0 = unknown
    double targetServiceLevel = 0.95;
    double budget = 0.0;            // 0 = unknown / no cap stated
    double maxWeightKg = 0.0;       // spares-case limit, 0 = unknown
    double resupplyWindowDays = 0.0;  // days between resupply chances
};

enum class SparesVerdict { Ready, Tight, Short, Critical };
[[nodiscard]] const char* sparesVerdictName(SparesVerdict v);

struct SparesEvaluation {
    double totalExpectedFailures = 0.0;
    double worstStockoutProbability = 0.0;
    std::string worstItemId;
    int totalSparesRequired = 0;   // at target service level
    int totalSparesCarried = 0;
    double totalCost = 0.0;
    double totalWeightKg = 0.0;
    int itemsShort = 0;            // carried < required
    SparesVerdict verdict = SparesVerdict::Ready;
    std::vector<hal2::Issue> issues;
};

class SparesPlan {
public:
    void setSpec(const SparesSpec& spec) { spec_ = spec; }
    [[nodiscard]] const SparesSpec& spec() const { return spec_; }

    bool addItem(const SpareItem& item, std::string* error = nullptr);
    bool removeItem(const std::string& id);
    [[nodiscard]] const std::vector<SpareItem>& items() const { return items_; }
    [[nodiscard]] const SpareItem* findItem(const std::string& id) const;

    [[nodiscard]] SparesEvaluation evaluate() const;
    // Expected failures of one item under this plan, 0 = unknown MTBF.
    [[nodiscard]] double itemLambda(const SpareItem& item) const;

    // What-ifs (copies): carry the required spares everywhere, add one
    // spare of an item, or drop an item from the plan.
    [[nodiscard]] SparesPlan withRequiredSpares() const;
    [[nodiscard]] SparesPlan withExtraSpare(const std::string& id) const;
    [[nodiscard]] SparesPlan withoutItem(const std::string& id) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    SparesSpec spec_;
    std::vector<SpareItem> items_;
};

}  // namespace lumen::hal15
