// LUMEN hal15 spares planning -- see sparesplan.hpp. Arithmetic only:
// nothing is ordered, shipped or fitted here.
#include "lumen/hal15/sparesplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal15 {
namespace {

bool finite(double v) { return std::isfinite(v); }
bool positive(double v) { return finite(v) && v > 0.0; }

void addIssue(std::vector<hal2::Issue>& issues, hal2::Severity sev,
              const char* code, const std::string& message,
              const std::string& context = {}) {
    issues.push_back(hal2::Issue{sev, code, message, context});
}

std::string num(double v, const char* unit) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.1f %s", v, unit);
    return buf;
}

// Poisson CDF P(X <= k) by term recurrence; stable for the lambdas a
// spares case sees (terms underflow to 0 harmlessly for huge lambda,
// where the CDF is ~0 for any realistic k anyway).
double poissonCdf(double lambda, int k) {
    if (lambda <= 0.0) return 1.0;
    double term = std::exp(-lambda);
    double sum = term;
    for (int i = 1; i <= k; ++i) {
        term *= lambda / i;
        sum += term;
        if (term < 1e-15 && i > lambda) break;
    }
    return std::min(1.0, sum);
}

}  // namespace

double expectedFailures(int units, double hours, double mtbfH) {
    if (units <= 0 || !positive(hours) || !positive(mtbfH)) return 0.0;
    return units * hours / mtbfH;
}

double poissonStockoutProbability(double lambda, int spares) {
    if (!finite(lambda) || lambda < 0.0 || spares < 0) return 1.0;
    if (lambda == 0.0) return 0.0;
    return std::clamp(1.0 - poissonCdf(lambda, spares), 0.0, 1.0);
}

int requiredSpares(double lambda, double serviceLevel) {
    if (!finite(lambda) || lambda < 0.0 || !finite(serviceLevel) ||
        serviceLevel <= 0.0 || serviceLevel >= 1.0)
        return -1;
    for (int s = 0; s <= 10000; ++s)
        if (poissonCdf(lambda, s) >= serviceLevel) return s;
    return 10000;
}

double availability(double mtbfH, double mttrH) {
    if (!positive(mtbfH) || !finite(mttrH) || mttrH < 0.0) return 0.0;
    return mtbfH / (mtbfH + mttrH);
}

const char* sparesVerdictName(SparesVerdict v) {
    switch (v) {
        case SparesVerdict::Ready: return "ready";
        case SparesVerdict::Tight: return "tight";
        case SparesVerdict::Short: return "short";
        case SparesVerdict::Critical: return "critical";
    }
    return "unknown";
}

bool SparesPlan::addItem(const SpareItem& item, std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (!hal2::isValidId(item.id)) return fail("invalid item id");
    if (findItem(item.id)) return fail("duplicate item id");
    if (item.unitsInRig < 0 || item.sparesCarried < 0) return fail("invalid count");
    if (!finite(item.mtbfH) || item.mtbfH < 0.0 || !finite(item.unitCost) ||
        item.unitCost < 0.0 || !finite(item.unitWeightKg) ||
        item.unitWeightKg < 0.0 || !finite(item.leadTimeDays) ||
        item.leadTimeDays < 0.0)
        return fail("invalid item figures");
    items_.push_back(item);
    return true;
}

bool SparesPlan::removeItem(const std::string& id) {
    const auto it = std::remove_if(items_.begin(), items_.end(),
                                   [&](const SpareItem& i) { return i.id == id; });
    if (it == items_.end()) return false;
    items_.erase(it, items_.end());
    return true;
}

const SpareItem* SparesPlan::findItem(const std::string& id) const {
    for (const auto& i : items_)
        if (i.id == id) return &i;
    return nullptr;
}

double SparesPlan::itemLambda(const SpareItem& item) const {
    return expectedFailures(item.unitsInRig, spec_.tourHours, item.mtbfH);
}

SparesEvaluation SparesPlan::evaluate() const {
    SparesEvaluation ev;
    const bool tourKnown = positive(spec_.tourHours);
    const double service = finite(spec_.targetServiceLevel) &&
                                   spec_.targetServiceLevel > 0.0 &&
                                   spec_.targetServiceLevel < 1.0
                               ? spec_.targetServiceLevel
                               : 0.95;

    for (const auto& item : items_) {
        ev.totalSparesCarried += item.sparesCarried;
        ev.totalCost += item.sparesCarried * item.unitCost;
        ev.totalWeightKg += item.sparesCarried * item.unitWeightKg;
        if (item.unitsInRig <= 0) continue;

        if (item.critical && item.sparesCarried == 0 && !item.substitutable)
            addIssue(ev.issues, hal2::Severity::Error, "spares.no-spare-critical",
                     "show-stopping item with no spare carried and no "
                     "substitute",
                     item.id);
        if (!positive(item.mtbfH)) {
            addIssue(ev.issues,
                     item.critical ? hal2::Severity::Error
                                   : hal2::Severity::Warning,
                     "spares.mtbf-unknown",
                     "MTBF unknown; failure expectation unverified", item.id);
            continue;
        }
        if (!tourKnown) continue;

        const double lambda = itemLambda(item);
        ev.totalExpectedFailures += lambda;
        const double stockout =
            poissonStockoutProbability(lambda, item.sparesCarried);
        if (stockout > ev.worstStockoutProbability) {
            ev.worstStockoutProbability = stockout;
            ev.worstItemId = item.id;
        }
        const int required = requiredSpares(lambda, service);
        ev.totalSparesRequired += std::max(0, required);
        if (item.sparesCarried < required) {
            ++ev.itemsShort;
            addIssue(ev.issues,
                     item.critical && !item.substitutable
                         ? hal2::Severity::Error
                         : hal2::Severity::Warning,
                     "spares.spares-short",
                     std::to_string(item.sparesCarried) + " spare(s), " +
                         std::to_string(required) + " needed for " +
                         num(100.0 * service, "%") + " service (expected " +
                         num(lambda, "failures") + ")",
                     item.id);
        }
        if (stockout > 1.0 - service)
            addIssue(ev.issues,
                     item.critical && !item.substitutable
                         ? hal2::Severity::Error
                         : hal2::Severity::Warning,
                     "spares.stockout-risk",
                     "stockout probability " + num(100.0 * stockout, "%") +
                         " above the " + num(100.0 * (1.0 - service), "%") +
                         " target",
                     item.id);
        if (positive(spec_.resupplyWindowDays) && positive(item.leadTimeDays) &&
            item.leadTimeDays > spec_.resupplyWindowDays &&
            item.sparesCarried < required)
            addIssue(ev.issues, hal2::Severity::Warning, "spares.lead-time-long",
                     "resupply lead time " + num(item.leadTimeDays, "d") +
                         " exceeds the " + num(spec_.resupplyWindowDays, "d") +
                         " resupply window while spares are short",
                     item.id);
    }

    if (items_.empty())
        addIssue(ev.issues, hal2::Severity::Warning, "spares.empty",
                 "no items in the spares plan");
    if (!tourKnown && !items_.empty())
        addIssue(ev.issues, hal2::Severity::Error, "spares.tour-unknown",
                 "tour hours unknown; failure expectations unverified");
    if (positive(spec_.budget) && ev.totalCost > spec_.budget)
        addIssue(ev.issues, hal2::Severity::Error, "spares.budget-exceeded",
                 "spares cost " + num(ev.totalCost, "") + " exceeds budget " +
                     num(spec_.budget, ""));
    else if (!positive(spec_.budget) && ev.totalCost > 0.0)
        addIssue(ev.issues, hal2::Severity::Warning, "spares.budget-unknown",
                 "no budget stated; spares cost " + num(ev.totalCost, "") +
                     " is unchecked");
    if (positive(spec_.maxWeightKg) && ev.totalWeightKg > spec_.maxWeightKg)
        addIssue(ev.issues, hal2::Severity::Error, "spares.weight-exceeded",
                 "spares case " + num(ev.totalWeightKg, "kg") +
                     " exceeds limit " + num(spec_.maxWeightKg, "kg"));
    else if (positive(spec_.maxWeightKg) &&
             ev.totalWeightKg > 0.90 * spec_.maxWeightKg)
        addIssue(ev.issues, hal2::Severity::Warning, "spares.weight-tight",
                 "spares case above 90% of its weight limit");

    bool critical = false, short_ = false, tight = false;
    for (const auto& i : ev.issues) {
        if (i.code == "spares.no-spare-critical" ||
            (i.severity == hal2::Severity::Error &&
             (i.code == "spares.spares-short" ||
              i.code == "spares.stockout-risk" ||
              i.code == "spares.mtbf-unknown")))
            critical = true;
        else if (i.severity == hal2::Severity::Error)
            short_ = true;
        else if (i.severity == hal2::Severity::Warning)
            tight = true;
    }
    ev.verdict = critical ? SparesVerdict::Critical
                 : short_ ? SparesVerdict::Short
                 : tight ? SparesVerdict::Tight
                         : SparesVerdict::Ready;
    return ev;
}

SparesPlan SparesPlan::withRequiredSpares() const {
    SparesPlan copy = *this;
    const double service = finite(spec_.targetServiceLevel) &&
                                   spec_.targetServiceLevel > 0.0 &&
                                   spec_.targetServiceLevel < 1.0
                               ? spec_.targetServiceLevel
                               : 0.95;
    for (auto& item : copy.items_) {
        const int required = requiredSpares(itemLambda(item), service);
        if (required > item.sparesCarried) item.sparesCarried = required;
    }
    return copy;
}

SparesPlan SparesPlan::withExtraSpare(const std::string& id) const {
    SparesPlan copy = *this;
    for (auto& item : copy.items_)
        if (item.id == id) item.sparesCarried += 1;
    return copy;
}

SparesPlan SparesPlan::withoutItem(const std::string& id) const {
    SparesPlan copy = *this;
    copy.removeItem(id);
    return copy;
}

std::vector<hal2::Issue> SparesPlan::validate() const {
    return evaluate().issues;
}

std::string SparesPlan::summary() const {
    const SparesEvaluation ev = evaluate();
    char buf[512];
    std::snprintf(buf, sizeof(buf),
                  "spares %s: %s, expected failures %.2f, spares %d/%d, "
                  "worst stockout %.1f%% (%s), cost %.0f, %.1f kg",
                  spec_.id.empty() ? "(unnamed)" : spec_.id.c_str(),
                  sparesVerdictName(ev.verdict), ev.totalExpectedFailures,
                  ev.totalSparesCarried, ev.totalSparesRequired,
                  100.0 * ev.worstStockoutProbability,
                  ev.worstItemId.empty() ? "-" : ev.worstItemId.c_str(),
                  ev.totalCost, ev.totalWeightKg);
    return buf;
}

std::string SparesPlan::toCsv() const {
    std::string out =
        "item,units,mtbf_h,expected_failures,spares_carried,"
        "spares_required,stockout_pct,critical\n";
    const double service = finite(spec_.targetServiceLevel) &&
                                   spec_.targetServiceLevel > 0.0 &&
                                   spec_.targetServiceLevel < 1.0
                               ? spec_.targetServiceLevel
                               : 0.95;
    for (const auto& item : items_) {
        const double lambda = itemLambda(item);
        char buf[320];
        std::snprintf(buf, sizeof(buf), "%s,%d,%.0f,%.3f,%d,%d,%.2f,%d\n",
                      item.id.c_str(), item.unitsInRig, item.mtbfH, lambda,
                      item.sparesCarried, requiredSpares(lambda, service),
                      100.0 * poissonStockoutProbability(lambda,
                                                         item.sparesCarried),
                      item.critical ? 1 : 0);
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal15
