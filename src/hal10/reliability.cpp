// LUMEN hal10 reliability implementation. Arithmetic only: no device
// polled, nothing failed over, nothing transmitted (AGENTS.md S39).
#include "lumen/hal10/reliability.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal10 {
namespace {

hal2::Issue issue(hal2::Severity sev, const char* code, std::string msg, std::string ctx) {
    return {sev, code, std::move(msg), std::move(ctx)};
}
bool finitePos(double v) { return std::isfinite(v) && v > 0.0; }
double clampP(double p) { return std::clamp(std::isfinite(p) ? p : 0.0, 0.0, 1.0); }
std::string fmt(const char* pattern, double a) {
    char buf[224];
    std::snprintf(buf, sizeof buf, pattern, a);
    return buf;
}

}  // namespace

const char* reliabilityVerdictName(ReliabilityVerdict v) {
    switch (v) {
        case ReliabilityVerdict::Robust: return "robust";
        case ReliabilityVerdict::Adequate: return "adequate";
        case ReliabilityVerdict::Fragile: return "fragile";
        case ReliabilityVerdict::Unacceptable: return "unacceptable";
    }
    return "?";
}

double availability(double mtbfHours, double mttrHours) {
    if (!finitePos(mtbfHours)) return 0.0;
    if (!finitePos(mttrHours)) return 1.0;
    return mtbfHours / (mtbfHours + mttrHours);
}

double failureRatePerHour(double mtbfHours) {
    return finitePos(mtbfHours) ? 1.0 / mtbfHours : 0.0;
}

double missionReliability(double mtbfHours, double missionHours) {
    if (!finitePos(mtbfHours)) return 0.0;
    if (!finitePos(missionHours)) return 1.0;
    return std::exp(-missionHours / mtbfHours);
}

double expectedFailures(int units, double missionHours, double mtbfHours) {
    if (units <= 0 || !finitePos(missionHours) || !finitePos(mtbfHours)) return 0.0;
    return static_cast<double>(units) * missionHours / mtbfHours;
}

double downtimeHoursPerYear(double availabilityFraction) {
    return (1.0 - clampP(availabilityFraction)) * 8760.0;
}

double seriesReliability(const std::vector<double>& probabilities) {
    double r = 1.0;
    for (double p : probabilities) r *= clampP(p);
    return r;
}

double parallelReliability(const std::vector<double>& probabilities) {
    if (probabilities.empty()) return 0.0;
    double allFail = 1.0;
    for (double p : probabilities) allFail *= 1.0 - clampP(p);
    return 1.0 - allFail;
}

double kOutOfNReliability(int k, const std::vector<double>& probabilities) {
    if (k <= 0) return 1.0;
    if (static_cast<std::size_t>(k) > probabilities.size()) return 0.0;
    // dp[j] = probability exactly j of the units seen so far work.
    std::vector<double> dp(probabilities.size() + 1, 0.0);
    dp[0] = 1.0;
    std::size_t seen = 0;
    for (double raw : probabilities) {
        const double p = clampP(raw);
        ++seen;
        for (std::size_t j = seen; j >= 1; --j)
            dp[j] = dp[j] * (1.0 - p) + dp[j - 1] * p;
        dp[0] *= 1.0 - p;
    }
    double total = 0.0;
    for (std::size_t j = static_cast<std::size_t>(k); j < dp.size(); ++j) total += dp[j];
    return clampP(total);
}

double redundantPairReliability(double pPrimary, double pBackup,
                                double failoverCoverage) {
    const double p1 = clampP(pPrimary);
    return clampP(p1 + (1.0 - p1) * clampP(failoverCoverage) * clampP(pBackup));
}

double poissonCdf(int k, double lambda) {
    if (k < 0) return 0.0;
    if (!finitePos(lambda)) return 1.0;  // no failures expected
    // Term recurrence from P(X=0); stable for planning-scale lambda.
    double term = std::exp(-lambda);
    double total = term;
    for (int i = 1; i <= k; ++i) {
        term *= lambda / static_cast<double>(i);
        total += term;
        if (term < 1e-18 && i > lambda) break;
    }
    return clampP(total);
}

double stockoutProbability(double meanFailures, int spares) {
    if (spares < 0) spares = 0;
    return 1.0 - poissonCdf(spares, meanFailures);
}

int requiredSpares(double meanFailures, double serviceLevel) {
    if (!finitePos(meanFailures)) return 0;
    const double target = std::clamp(std::isfinite(serviceLevel) ? serviceLevel : 0.95,
                                     0.0, 0.999999);
    // Cap far beyond any sane shelf: mean + 12 sigma + slack.
    const int cap = static_cast<int>(meanFailures + 12.0 * std::sqrt(meanFailures) + 100.0);
    for (int s = 0; s <= cap; ++s)
        if (poissonCdf(s, meanFailures) >= target) return s;
    return cap;
}

bool ReliabilityPlan::addComponent(const ReliabilityComponent& component,
                                   std::string* error) {
    if (!hal2::isValidId(component.id)) {
        if (error) *error = "invalid component id";
        return false;
    }
    if (findComponent(component.id) != nullptr) {
        if (error) *error = "duplicate component id: " + component.id;
        return false;
    }
    components_.push_back(component);
    return true;
}

bool ReliabilityPlan::removeComponent(const std::string& id) {
    const auto it = std::find_if(components_.begin(), components_.end(),
                                 [&](const ReliabilityComponent& c) { return c.id == id; });
    if (it == components_.end()) return false;
    components_.erase(it);
    return true;
}

const ReliabilityComponent* ReliabilityPlan::findComponent(const std::string& id) const {
    for (const auto& c : components_)
        if (c.id == id) return &c;
    return nullptr;
}

double ReliabilityPlan::effectiveMttrHours(const ReliabilityComponent& c) {
    double mttr = finitePos(c.mttrHours) ? c.mttrHours : 0.0;
    if (c.spares <= 0 && finitePos(c.restockHours)) mttr += c.restockHours;
    return mttr;
}

double ReliabilityPlan::componentMissionReliability(const ReliabilityComponent& c,
                                                    double missionHours) {
    if (c.quantity <= 0) return 0.0;
    return std::pow(missionReliability(c.mtbfHours, missionHours), c.quantity);
}

ReliabilityEvaluation ReliabilityPlan::evaluate(double missionHours,
                                                double targetAvailability) const {
    ReliabilityEvaluation ev;
    std::vector<double> availabilities;
    std::vector<double> missions;
    double weakestR = 2.0;
    for (const auto& c : components_) {
        if (!c.critical) continue;
        const double a =
            std::pow(availability(c.mtbfHours, effectiveMttrHours(c)),
                     std::max(0, c.quantity));
        const double r = componentMissionReliability(c, missionHours);
        availabilities.push_back(a);
        missions.push_back(r);
        ev.expectedFailures += expectedFailures(c.quantity, missionHours, c.mtbfHours);
        if (r < weakestR) {
            weakestR = r;
            ev.weakestComponentId = c.id;
        }
    }
    ev.availability = seriesReliability(availabilities);
    ev.missionReliability = seriesReliability(missions);
    ev.downtimeHoursPerYear = downtimeHoursPerYear(ev.availability);

    auto add = [&](hal2::Severity sev, const char* code, std::string msg, std::string ctx) {
        ev.issues.push_back(issue(sev, code, std::move(msg), std::move(ctx)));
    };
    for (const auto& i : validate()) ev.issues.push_back(i);
    if (components_.empty())
        add(hal2::Severity::Warning, "reliability.empty-plan",
            "no components modelled; reliability figures are vacuous", "");
    if (!availabilities.empty() && ev.availability < targetAvailability)
        add(hal2::Severity::Warning, "reliability.availability-below-target",
            fmt("series availability %.5f is below the target (restock waits count "
                "when no spare is held)",
                ev.availability),
            "");
    if (ev.missionReliability < 0.90 && !missions.empty())
        add(hal2::Severity::Error, "reliability.mission-risk",
            fmt("probability of a failure-free mission is only %.1f%%",
                ev.missionReliability * 100.0),
            ev.weakestComponentId.value_or(""));

    if (ev.missionReliability >= 0.99) {
        ev.verdict = ReliabilityVerdict::Robust;
    } else if (ev.missionReliability >= 0.95) {
        ev.verdict = ReliabilityVerdict::Adequate;
    } else if (ev.missionReliability >= 0.90) {
        ev.verdict = ReliabilityVerdict::Fragile;
    } else {
        ev.verdict = ReliabilityVerdict::Unacceptable;
    }
    return ev;
}

std::vector<SpareRecommendation> ReliabilityPlan::recommendSpares(
    double windowHours, double serviceLevel) const {
    std::vector<SpareRecommendation> out;
    for (const auto& c : components_) {
        SpareRecommendation rec;
        rec.componentId = c.id;
        rec.meanFailures = expectedFailures(c.quantity, windowHours, c.mtbfHours);
        rec.currentSpares = std::max(0, c.spares);
        rec.recommendedSpares = requiredSpares(rec.meanFailures, serviceLevel);
        rec.stockoutNow = stockoutProbability(rec.meanFailures, rec.currentSpares);
        rec.stockoutRecommended =
            stockoutProbability(rec.meanFailures, rec.recommendedSpares);
        out.push_back(rec);
    }
    return out;
}

int ReliabilityPlan::applySpareRecommendations(
    const std::vector<SpareRecommendation>& recommendations) {
    int changed = 0;
    for (const auto& rec : recommendations)
        for (auto& c : components_)
            if (c.id == rec.componentId && c.spares < rec.recommendedSpares) {
                c.spares = rec.recommendedSpares;
                ++changed;
            }
    return changed;
}

ReliabilityPlan ReliabilityPlan::withMtbfScale(double factor) const {
    ReliabilityPlan copy = *this;
    if (finitePos(factor))
        for (auto& c : copy.components_) c.mtbfHours *= factor;
    return copy;
}

std::vector<hal2::Issue> ReliabilityPlan::validate() const {
    std::vector<hal2::Issue> issues;
    auto add = [&](hal2::Severity sev, const char* code, std::string msg, std::string ctx) {
        issues.push_back(issue(sev, code, std::move(msg), std::move(ctx)));
    };
    for (const auto& c : components_) {
        if (!finitePos(c.mtbfHours))
            add(hal2::Severity::Error, "reliability.bad-mtbf",
                "MTBF must be positive (caller-supplied planning figure)", c.id);
        if (!std::isfinite(c.mttrHours) || c.mttrHours < 0.0)
            add(hal2::Severity::Error, "reliability.bad-mttr", "MTTR must be >= 0", c.id);
        if (c.quantity <= 0)
            add(hal2::Severity::Error, "reliability.bad-quantity",
                "quantity must be positive", c.id);
        if (c.spares < 0)
            add(hal2::Severity::Error, "reliability.bad-spares", "spares must be >= 0",
                c.id);
        if (c.critical && c.spares <= 0)
            add(hal2::Severity::Warning, "reliability.no-spare",
                "critical component holds no spare; restock wait counts in MTTR", c.id);
        if (finitePos(c.mtbfHours) && c.mtbfHours < 1000.0)
            add(hal2::Severity::Warning, "reliability.low-mtbf",
                fmt("MTBF %.0f h is low for show hardware; verify the figure",
                    c.mtbfHours),
                c.id);
    }
    return issues;
}

std::string ReliabilityPlan::summary(double missionHours) const {
    const auto ev = evaluate(missionHours);
    char buf[352];
    std::snprintf(buf, sizeof buf,
                  "reliability plan: %zu components, mission %.1f h reliability %.4f, "
                  "availability %.5f, downtime %.1f h/yr, verdict %s, weakest %s",
                  components_.size(), missionHours, ev.missionReliability, ev.availability,
                  ev.downtimeHoursPerYear, reliabilityVerdictName(ev.verdict),
                  ev.weakestComponentId ? ev.weakestComponentId->c_str() : "-");
    return buf;
}

std::string ReliabilityPlan::toCsv() const {
    std::string out = "id,mtbf_hours,mttr_hours,quantity,spares,critical,availability\n";
    char buf[256];
    for (const auto& c : components_) {
        std::snprintf(buf, sizeof buf, "%s,%.0f,%.1f,%d,%d,%d,%.6f\n", c.id.c_str(),
                      c.mtbfHours, effectiveMttrHours(c), c.quantity, c.spares,
                      c.critical ? 1 : 0,
                      availability(c.mtbfHours, effectiveMttrHours(c)));
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal10
