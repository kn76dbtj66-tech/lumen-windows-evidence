// LUMEN hal9 power implementation. Arithmetic only: no device opened, no
// relay switched, no meter read, nothing transmitted (AGENTS.md S39).
#include "lumen/hal9/powerplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

namespace lumen::hal9 {
namespace {

hal2::Issue issue(hal2::Severity sev, const char* code, std::string msg, std::string ctx) {
    return {sev, code, std::move(msg), std::move(ctx)};
}
std::string fmt2(const char* pattern, double a, double b) {
    char buf[192];
    std::snprintf(buf, sizeof buf, pattern, a, b);
    return buf;
}
bool finitePos(double v) { return std::isfinite(v) && v > 0.0; }
double clampPf(double pf) { return std::clamp(std::isfinite(pf) ? pf : 1.0, 0.05, 1.0); }
double clamp01(double v) { return std::clamp(std::isfinite(v) ? v : 0.0, 0.0, 1.0); }
constexpr double kCopperRho = 0.0175;  // ohm*mm2/m

}  // namespace

const char* loadKindName(LoadKind k) {
    switch (k) {
        case LoadKind::Fixture: return "fixture";
        case LoadKind::Console: return "console";
        case LoadKind::NetworkNode: return "network-node";
        case LoadKind::Switch: return "switch";
        case LoadKind::Audio: return "audio";
        case LoadKind::Other: return "other";
    }
    return "?";
}
const char* circuitVerdictName(CircuitVerdict v) {
    switch (v) {
        case CircuitVerdict::Comfortable: return "comfortable";
        case CircuitVerdict::Tight: return "tight";
        case CircuitVerdict::Overloaded: return "overloaded";
        case CircuitVerdict::TripRisk: return "trip-risk";
    }
    return "?";
}

double apparentPowerVA(double watts, double powerFactor) {
    if (!std::isfinite(watts) || watts <= 0.0) return 0.0;
    return watts / clampPf(powerFactor);
}
double currentA(double watts, double powerFactor, double voltageV) {
    if (!finitePos(voltageV)) return 0.0;
    return apparentPowerVA(watts, powerFactor) / voltageV;
}
double voltageDropV(double currentAmps, double lengthM, double areaMm2) {
    if (!finitePos(currentAmps) || !finitePos(lengthM) || !finitePos(areaMm2)) return 0.0;
    return 2.0 * lengthM * kCopperRho * currentAmps / areaMm2;
}
double requiredSectionMm2(double currentAmps, double lengthM, double voltageV,
                          double maxDropPercent) {
    static constexpr double kLadder[] = {0.75, 1.0, 1.5, 2.5, 4.0, 6.0, 10.0, 16.0, 25.0, 35.0};
    if (!finitePos(voltageV) || !finitePos(maxDropPercent)) return 0.0;
    const double maxDropV = voltageV * maxDropPercent / 100.0;
    for (double area : kLadder)
        if (voltageDropV(currentAmps, lengthM, area) <= maxDropV) return area;
    return 0.0;
}

CircuitEvaluation evaluateCircuit(const Circuit& c, const std::vector<PowerLoad>& loads) {
    CircuitEvaluation e;
    const int phases = (c.phases == 3) ? 3 : 1;
    double inrushVA = 0.0;
    for (const auto& l : loads) {
        const int qty = std::max(0, l.quantity);
        const double peak = std::max(0.0, std::isfinite(l.watts) ? l.watts : 0.0) * qty;
        e.peakWatts += peak;
        e.averageWatts += peak * clamp01(l.dutyCycle);
        e.apparentVA += apparentPowerVA(peak, l.powerFactor);
        inrushVA += apparentPowerVA(peak, l.powerFactor) *
                    std::max(1.0, std::isfinite(l.inrushMultiplier) ? l.inrushMultiplier : 1.0);
    }
    const double v = finitePos(c.voltageV) ? c.voltageV : 230.0;
    e.capacityVA = v * std::max(0.0, c.breakerAmps) * phases * clamp01(c.continuousDerate);
    e.currentAmps = e.apparentVA / (v * phases);
    e.inrushAmps = inrushVA / (v * phases);
    e.loadFraction = e.capacityVA > 0.0 ? e.apparentVA / e.capacityVA : 0.0;
    e.headroomVA = e.capacityVA - e.apparentVA;
    e.inrushFraction = c.breakerAmps > 0.0 ? e.inrushAmps / c.breakerAmps : 0.0;
    e.dropV = voltageDropV(e.currentAmps, c.cableLengthM, c.cableMm2);
    e.dropPercent = 100.0 * e.dropV / v;

    if (e.loadFraction > 1.0)
        e.issues.push_back(issue(hal2::Severity::Error, "power.circuit-overloaded",
            fmt2("load %.0f VA exceeds derated capacity %.0f VA", e.apparentVA, e.capacityVA), c.id));
    else if (e.loadFraction > 0.85)
        e.issues.push_back(issue(hal2::Severity::Warning, "power.circuit-tight",
            fmt2("load is %.0f%% of derated capacity (%.0f VA headroom)",
                 100.0 * e.loadFraction, e.headroomVA), c.id));
    if (e.inrushFraction > 3.0)
        e.issues.push_back(issue(hal2::Severity::Error, "power.inrush-trip-risk",
            fmt2("switch-on inrush %.1f A is %.1fx breaker rating; stagger switch-on",
                 e.inrushAmps, e.inrushFraction), c.id));
    else if (e.inrushFraction > 1.5)
        e.issues.push_back(issue(hal2::Severity::Warning, "power.inrush-high",
            fmt2("switch-on inrush %.1f A is %.1fx breaker rating",
                 e.inrushAmps, e.inrushFraction), c.id));
    if (e.dropPercent > 5.0)
        e.issues.push_back(issue(hal2::Severity::Error, "power.voltage-drop-high",
            fmt2("cable drop %.1f V (%.1f%%) over the run", e.dropV, e.dropPercent), c.id));
    else if (e.dropPercent > 3.0)
        e.issues.push_back(issue(hal2::Severity::Warning, "power.voltage-drop",
            fmt2("cable drop %.1f V (%.1f%%) over the run", e.dropV, e.dropPercent), c.id));
    if (c.phases != 1 && c.phases != 3)
        e.issues.push_back(issue(hal2::Severity::Error, "power.bad-phases",
                                 "phases must be 1 or 3", c.id));
    if (!finitePos(c.breakerAmps) || !finitePos(c.voltageV))
        e.issues.push_back(issue(hal2::Severity::Error, "power.bad-circuit",
                                 "breaker amps and voltage must be positive", c.id));

    if (e.inrushFraction > 3.0) e.verdict = CircuitVerdict::TripRisk;
    else if (e.loadFraction > 1.0) e.verdict = CircuitVerdict::Overloaded;
    else if (e.loadFraction > 0.85 || e.dropPercent > 3.0) e.verdict = CircuitVerdict::Tight;
    else e.verdict = CircuitVerdict::Comfortable;
    return e;
}

PhaseBalance balancePhases(const std::vector<PowerLoad>& loads) {
    PhaseBalance b;
    std::vector<std::size_t> order(loads.size());
    for (std::size_t i = 0; i < loads.size(); ++i) order[i] = i;
    auto wattsOf = [&](const PowerLoad& l) {
        return std::max(0.0, std::isfinite(l.watts) ? l.watts : 0.0) * std::max(0, l.quantity);
    };
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t c) {
        if (wattsOf(loads[a]) != wattsOf(loads[c])) return wattsOf(loads[a]) > wattsOf(loads[c]);
        return loads[a].id < loads[c].id;
    });
    b.assignments.resize(loads.size());
    for (std::size_t idx : order) {
        int best = 0;
        for (int p = 1; p < 3; ++p)
            if (b.phaseWatts[p] < b.phaseWatts[best]) best = p;
        const double w = wattsOf(loads[idx]);
        b.phaseWatts[best] += w;
        b.assignments[idx] = {loads[idx].id, best + 1, w};
    }
    const double total = b.phaseWatts[0] + b.phaseWatts[1] + b.phaseWatts[2];
    if (total > 0.0) {
        const double mean = total / 3.0;
        const double hi = std::max({b.phaseWatts[0], b.phaseWatts[1], b.phaseWatts[2]});
        const double lo = std::min({b.phaseWatts[0], b.phaseWatts[1], b.phaseWatts[2]});
        b.imbalancePercent = 100.0 * (hi - lo) / mean;
    }
    return b;
}

double requiredBatteryWh(double watts, double minutes, const UpsSpec& ups) {
    if (!finitePos(watts) || !finitePos(minutes)) return 0.0;
    const double denom = clamp01(ups.efficiency) * clamp01(ups.depthOfDischarge) *
                         clamp01(ups.agingFactor);
    if (denom <= 0.0) return 0.0;
    return watts * (minutes / 60.0) / denom;
}

UpsEvaluation evaluateUps(const UpsSpec& ups, const std::vector<PowerLoad>& loads) {
    UpsEvaluation e;
    for (const auto& l : loads) {
        if (!l.onUps) continue;
        const double peak = std::max(0.0, std::isfinite(l.watts) ? l.watts : 0.0) *
                            std::max(0, l.quantity);
        e.loadWatts += peak;
        e.loadVA += apparentPowerVA(peak, l.powerFactor);
        if (!l.critical)
            e.issues.push_back(issue(hal2::Severity::Warning, "power.noncritical-on-ups",
                "non-critical load '" + l.id + "' eats UPS runtime", l.id));
    }
    e.loadFraction = ups.ratingVA > 0.0 ? e.loadVA / ups.ratingVA : 0.0;
    e.usableWh = std::max(0.0, ups.batteryWh) * clamp01(ups.depthOfDischarge) *
                 clamp01(ups.agingFactor) * clamp01(ups.efficiency);
    e.runtimeMinutes = e.loadWatts > 0.0 ? std::min(1e9, 60.0 * e.usableWh / e.loadWatts) : 1e9;
    e.requiredBatteryWh = requiredBatteryWh(e.loadWatts, ups.targetMinutes, ups);
    e.meetsTarget = e.runtimeMinutes >= ups.targetMinutes;
    if (e.loadFraction > 1.0)
        e.issues.push_back(issue(hal2::Severity::Error, "power.ups-overloaded",
            fmt2("UPS load %.0f VA exceeds rating %.0f VA", e.loadVA, ups.ratingVA), "ups"));
    else if (e.loadFraction > 0.8)
        e.issues.push_back(issue(hal2::Severity::Warning, "power.ups-tight",
            fmt2("UPS load is %.0f%% of %.0f VA rating", 100.0 * e.loadFraction, ups.ratingVA),
            "ups"));
    if (!e.meetsTarget && e.loadWatts > 0.0)
        e.issues.push_back(issue(hal2::Severity::Error, "power.ups-runtime-short",
            fmt2("runtime %.1f min below target %.1f min", e.runtimeMinutes, ups.targetMinutes),
            "ups"));
    if (e.loadWatts > 0.0 && ups.batteryWh <= 0.0)
        e.issues.push_back(issue(hal2::Severity::Error, "power.ups-no-battery",
                                 "UPS has loads but no battery capacity", "ups"));
    return e;
}

bool PowerPlan::addCircuit(const Circuit& c, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (!hal2::isValidId(c.id)) return fail("invalid circuit id");
    if (findCircuit(c.id)) return fail("duplicate circuit id");
    circuits_.push_back(c);
    return true;
}
bool PowerPlan::addLoad(const PowerLoad& l, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (!hal2::isValidId(l.id)) return fail("invalid load id");
    for (const auto& x : loads_) if (x.id == l.id) return fail("duplicate load id");
    loads_.push_back(l);
    return true;
}
bool PowerPlan::removeCircuit(const std::string& id) {
    const auto before = circuits_.size();
    std::erase_if(circuits_, [&](const Circuit& c) { return c.id == id; });
    return circuits_.size() != before;
}
bool PowerPlan::removeLoad(const std::string& id) {
    const auto before = loads_.size();
    std::erase_if(loads_, [&](const PowerLoad& l) { return l.id == id; });
    return loads_.size() != before;
}
const Circuit* PowerPlan::findCircuit(const std::string& id) const {
    for (const auto& c : circuits_) if (c.id == id) return &c;
    return nullptr;
}
std::vector<PowerLoad> PowerPlan::loadsOn(const std::string& circuitId) const {
    std::vector<PowerLoad> out;
    for (const auto& l : loads_) if (l.circuitId == circuitId) out.push_back(l);
    return out;
}
double PowerPlan::totalPeakWatts() const {
    double t = 0.0;
    for (const auto& l : loads_)
        t += std::max(0.0, std::isfinite(l.watts) ? l.watts : 0.0) * std::max(0, l.quantity);
    return t;
}
double PowerPlan::totalAverageWatts() const {
    double t = 0.0;
    for (const auto& l : loads_)
        t += std::max(0.0, std::isfinite(l.watts) ? l.watts : 0.0) *
             std::max(0, l.quantity) * clamp01(l.dutyCycle);
    return t;
}
double PowerPlan::criticalPeakWatts() const {
    double t = 0.0;
    for (const auto& l : loads_)
        if (l.critical)
            t += std::max(0.0, std::isfinite(l.watts) ? l.watts : 0.0) * std::max(0, l.quantity);
    return t;
}
std::optional<std::string> PowerPlan::worstCircuitId() const {
    std::optional<std::string> worst;
    double worstFraction = -1.0;
    for (const auto& c : circuits_) {
        const double f = evaluateCircuit(c, loadsOn(c.id)).loadFraction;
        if (f > worstFraction) { worstFraction = f; worst = c.id; }
    }
    return worst;
}

std::vector<hal2::Issue> PowerPlan::validate(const UpsSpec* ups) const {
    std::vector<hal2::Issue> out;
    std::set<std::string> criticalCircuits;
    bool anyCritical = false;
    for (const auto& l : loads_) {
        if (!findCircuit(l.circuitId))
            out.push_back(issue(hal2::Severity::Error, "power.unknown-circuit",
                                "load '" + l.id + "' references unknown circuit '" +
                                    l.circuitId + "'", l.id));
        if (l.quantity < 1)
            out.push_back(issue(hal2::Severity::Error, "power.bad-quantity",
                                "quantity must be >= 1", l.id));
        if (!std::isfinite(l.watts) || l.watts < 0.0)
            out.push_back(issue(hal2::Severity::Error, "power.bad-watts",
                                "watts must be finite and >= 0", l.id));
        if (!(l.powerFactor > 0.0 && l.powerFactor <= 1.0))
            out.push_back(issue(hal2::Severity::Error, "power.bad-power-factor",
                                "power factor must be in (0,1]", l.id));
        if (!(l.dutyCycle >= 0.0 && l.dutyCycle <= 1.0))
            out.push_back(issue(hal2::Severity::Error, "power.bad-duty",
                                "duty cycle must be in [0,1]", l.id));
        if (l.inrushMultiplier < 1.0)
            out.push_back(issue(hal2::Severity::Warning, "power.inrush-below-one",
                                "inrush multiplier below 1 is not physical; treated as 1", l.id));
        if (l.critical) { anyCritical = true; criticalCircuits.insert(l.circuitId); }
        if (l.critical && ups && !l.onUps)
            out.push_back(issue(hal2::Severity::Warning, "power.critical-not-on-ups",
                                "critical load '" + l.id + "' is not on the UPS", l.id));
    }
    for (const auto& c : circuits_) {
        auto ev = evaluateCircuit(c, loadsOn(c.id));
        out.insert(out.end(), ev.issues.begin(), ev.issues.end());
        if (loadsOn(c.id).empty())
            out.push_back(issue(hal2::Severity::Info, "power.empty-circuit",
                                "circuit carries no loads", c.id));
    }
    if (anyCritical && criticalCircuits.size() == 1 && circuits_.size() > 1)
        out.push_back(issue(hal2::Severity::Warning, "power.critical-single-circuit",
            "all critical loads share one circuit (single point of failure)",
            *criticalCircuits.begin()));
    if (ups) {
        auto ev = evaluateUps(*ups, loads_);
        out.insert(out.end(), ev.issues.begin(), ev.issues.end());
    }
    return out;
}

std::string PowerPlan::summary(const UpsSpec* ups) const {
    std::string s = "Power plan: " + std::to_string(circuits_.size()) + " circuits, " +
                    std::to_string(loads_.size()) + " load groups\n";
    char buf[256];
    for (const auto& c : circuits_) {
        const auto e = evaluateCircuit(c, loadsOn(c.id));
        std::snprintf(buf, sizeof buf,
                      "  %s: %.0f W peak / %.0f W avg, %.1f A, %.0f%% of derated capacity, "
                      "drop %.1f%%, %s\n",
                      c.id.c_str(), e.peakWatts, e.averageWatts, e.currentAmps,
                      100.0 * e.loadFraction, e.dropPercent, circuitVerdictName(e.verdict));
        s += buf;
    }
    std::snprintf(buf, sizeof buf, "  total %.0f W peak, %.0f W average, %.0f W critical\n",
                  totalPeakWatts(), totalAverageWatts(), criticalPeakWatts());
    s += buf;
    if (ups) {
        const auto e = evaluateUps(*ups, loads_);
        std::snprintf(buf, sizeof buf,
                      "  UPS: %.0f W / %.0f VA (%.0f%%), runtime %.1f min (target %.1f, %s)\n",
                      e.loadWatts, e.loadVA, 100.0 * e.loadFraction, e.runtimeMinutes,
                      ups->targetMinutes, e.meetsTarget ? "met" : "SHORT");
        s += buf;
    }
    return s;
}

std::string PowerPlan::toCsv() const {
    std::string s = "circuit,breaker_a,voltage_v,phases,peak_w,average_w,apparent_va,"
                    "current_a,load_fraction,inrush_fraction,drop_percent,verdict\n";
    char buf[320];
    for (const auto& c : circuits_) {
        const auto e = evaluateCircuit(c, loadsOn(c.id));
        std::snprintf(buf, sizeof buf, "%s,%.1f,%.0f,%d,%.0f,%.0f,%.0f,%.2f,%.3f,%.3f,%.2f,%s\n",
                      c.id.c_str(), c.breakerAmps, c.voltageV, c.phases, e.peakWatts,
                      e.averageWatts, e.apparentVA, e.currentAmps, e.loadFraction,
                      e.inrushFraction, e.dropPercent, circuitVerdictName(e.verdict));
        s += buf;
    }
    return s;
}

}  // namespace lumen::hal9
