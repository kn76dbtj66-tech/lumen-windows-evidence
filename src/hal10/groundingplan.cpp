// LUMEN hal10 grounding implementation. Arithmetic only: no earth tested,
// no current injected, nothing transmitted (AGENTS.md S39).
#include "lumen/hal10/groundingplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal10 {
namespace {

hal2::Issue issue(hal2::Severity sev, const char* code, std::string msg, std::string ctx) {
    return {sev, code, std::move(msg), std::move(ctx)};
}
bool finitePos(double v) { return std::isfinite(v) && v > 0.0; }
constexpr double kCopperRho = 0.0175;  // ohm*mm2/m
std::string fmt(const char* pattern, double a) {
    char buf[224];
    std::snprintf(buf, sizeof buf, pattern, a);
    return buf;
}

}  // namespace

const char* loopRiskName(LoopRisk r) {
    switch (r) {
        case LoopRisk::Negligible: return "negligible";
        case LoopRisk::Low: return "low";
        case LoopRisk::High: return "high";
        case LoopRisk::Severe: return "severe";
    }
    return "?";
}
const char* groundVerdictName(GroundVerdict v) {
    switch (v) {
        case GroundVerdict::Sound: return "sound";
        case GroundVerdict::Marginal: return "marginal";
        case GroundVerdict::Poor: return "poor";
        case GroundVerdict::Unsafe: return "unsafe";
    }
    return "?";
}

double parallelResistanceOhms(const std::vector<double>& resistances) {
    double conductance = 0.0;
    for (double r : resistances)
        if (finitePos(r)) conductance += 1.0 / r;
    return conductance > 0.0 ? 1.0 / conductance : 0.0;
}

double rodResistanceOhms(double soilResistivityOhmM, double rodLengthM,
                         double rodDiameterMm) {
    if (!finitePos(soilResistivityOhmM) || !finitePos(rodLengthM) ||
        !finitePos(rodDiameterMm))
        return 0.0;
    const double diameterM = rodDiameterMm / 1000.0;
    const double term = std::log(8.0 * rodLengthM / diameterM) - 1.0;
    if (term <= 0.0) return 0.0;
    constexpr double kPi = 3.141592653589793;
    return soilResistivityOhmM / (2.0 * kPi * rodLengthM) * term;
}

double conductorResistanceOhms(double lengthM, double sectionMm2) {
    if (!finitePos(lengthM) || !finitePos(sectionMm2)) return 0.0;
    return kCopperRho * lengthM / sectionMm2;
}

double adiabaticSectionMm2(double faultCurrentA, double durationS, double kFactor) {
    if (!finitePos(faultCurrentA) || !finitePos(durationS) || !finitePos(kFactor))
        return 0.0;
    return faultCurrentA * std::sqrt(durationS) / kFactor;
}

double prospectiveTouchVoltageV(double faultCurrentA, double earthOhms,
                                double bondingEffectiveness) {
    if (!finitePos(faultCurrentA) || !finitePos(earthOhms)) return 0.0;
    const double eff =
        std::clamp(std::isfinite(bondingEffectiveness) ? bondingEffectiveness : 0.0, 0.0, 1.0);
    return faultCurrentA * earthOhms * (1.0 - eff);
}

double loopCurrentA(double potentialDifferenceV, double loopOhms) {
    if (!finitePos(loopOhms) || !std::isfinite(potentialDifferenceV)) return 0.0;
    return std::fabs(potentialDifferenceV) / loopOhms;
}

LoopRisk loopRisk(double potentialDifferenceV) {
    const double v = std::fabs(std::isfinite(potentialDifferenceV) ? potentialDifferenceV : 0.0);
    if (v < 0.01) return LoopRisk::Negligible;
    if (v < 0.1) return LoopRisk::Low;
    if (v < 1.0) return LoopRisk::High;
    return LoopRisk::Severe;
}

double pairPotentialDifferenceV(const EarthNode& a, const EarthNode& b,
                                double strayCurrentA) {
    if (a.isolatedInterface || b.isolatedInterface) return 0.0;
    if (!finitePos(strayCurrentA) || !finitePos(a.resistanceOhms) ||
        !finitePos(b.resistanceOhms))
        return 0.0;
    double v = strayCurrentA * std::fabs(a.resistanceOhms - b.resistanceOhms);
    if (a.bondedToMain && b.bondedToMain) v *= 0.1;
    return v;
}

bool GroundPlan::addNode(const EarthNode& node, std::string* error) {
    if (!hal2::isValidId(node.id)) {
        if (error) *error = "invalid node id";
        return false;
    }
    if (findNode(node.id) != nullptr) {
        if (error) *error = "duplicate node id: " + node.id;
        return false;
    }
    nodes_.push_back(node);
    return true;
}

bool GroundPlan::removeNode(const std::string& id) {
    const auto it = std::find_if(nodes_.begin(), nodes_.end(),
                                 [&](const EarthNode& n) { return n.id == id; });
    if (it == nodes_.end()) return false;
    nodes_.erase(it);
    return true;
}

const EarthNode* GroundPlan::findNode(const std::string& id) const {
    for (const auto& n : nodes_)
        if (n.id == id) return &n;
    return nullptr;
}

double GroundPlan::equivalentResistanceOhms() const {
    std::vector<double> rs;
    for (const auto& n : nodes_) rs.push_back(n.resistanceOhms);
    return parallelResistanceOhms(rs);
}

double GroundPlan::maxBondResistanceOhms() const {
    double worst = 0.0;
    for (const auto& n : nodes_)
        if (n.bondedToMain)
            worst = std::max(worst, conductorResistanceOhms(n.bondLengthM, n.bondMm2));
    return worst;
}

std::optional<std::string> GroundPlan::worstNodeId() const {
    std::optional<std::string> worst;
    double worstR = -1.0;
    for (const auto& n : nodes_)
        if (finitePos(n.resistanceOhms) && n.resistanceOhms > worstR) {
            worst = n.id;
            worstR = n.resistanceOhms;
        }
    return worst;
}

GroundPlan GroundPlan::withAllBonded() const {
    GroundPlan copy = *this;
    for (auto& n : copy.nodes_) n.bondedToMain = true;
    return copy;
}

GroundEvaluation GroundPlan::evaluate(const GroundingTargets& t) const {
    GroundEvaluation ev;
    std::vector<double> all;
    std::vector<double> bonded;
    for (const auto& n : nodes_) {
        all.push_back(n.resistanceOhms);
        if (n.bondedToMain) bonded.push_back(n.resistanceOhms);
        if (n.critical && !n.bondedToMain) ++ev.unbondedCritical;
    }
    ev.equivalentOhms = parallelResistanceOhms(all);
    ev.bondedOhms = parallelResistanceOhms(bonded);
    ev.touchVoltageV =
        prospectiveTouchVoltageV(t.faultCurrentA, ev.equivalentOhms, t.bondingEffectiveness);
    ev.requiredBondMm2 = adiabaticSectionMm2(t.bondFaultCurrentA, t.faultDurationS);
    for (std::size_t i = 0; i < nodes_.size(); ++i)
        for (std::size_t j = i + 1; j < nodes_.size(); ++j)
            ev.maxLoopVoltageV = std::max(
                ev.maxLoopVoltageV, pairPotentialDifferenceV(nodes_[i], nodes_[j],
                                                             t.strayCurrentA));

    auto add = [&](hal2::Severity sev, const char* code, std::string msg, std::string ctx) {
        ev.issues.push_back(issue(sev, code, std::move(msg), std::move(ctx)));
    };
    if (nodes_.empty()) {
        add(hal2::Severity::Error, "ground.empty-plan", "no earth nodes modelled", "");
    }
    for (const auto& n : nodes_) {
        if (!finitePos(n.resistanceOhms))
            add(hal2::Severity::Error, "ground.bad-resistance",
                "earth resistance must be positive (0 means unmodelled, not perfect)",
                n.id);
        if (n.critical && !n.bondedToMain)
            add(hal2::Severity::Error, "ground.unbonded-critical",
                "critical position is not bonded to the main earthing terminal", n.id);
        else if (!n.bondedToMain)
            add(hal2::Severity::Warning, "ground.unbonded",
                "node is not bonded to the main earthing terminal", n.id);
        if (n.bondedToMain && ev.requiredBondMm2 > 0.0 && n.bondMm2 < ev.requiredBondMm2)
            add(hal2::Severity::Error, "ground.bond-undersized",
                fmt("bond section below adiabatic minimum %.1f mm2 for the stated "
                    "fault (planning estimate; verify to local code)",
                    ev.requiredBondMm2),
                n.id);
        if (!finitePos(n.bondLengthM) || !finitePos(n.bondMm2))
            add(hal2::Severity::Error, "ground.bad-bond",
                "bond length/section must be positive", n.id);
    }
    if (!nodes_.empty() && ev.equivalentOhms > 2.0 * t.maxEarthOhms) {
        add(hal2::Severity::Error, "ground.earth-high",
            fmt("equivalent earth %.1f ohm is over twice the planning target",
                ev.equivalentOhms),
            "");
    } else if (!nodes_.empty() && ev.equivalentOhms > t.maxEarthOhms) {
        add(hal2::Severity::Warning, "ground.earth-above-target",
            fmt("equivalent earth %.1f ohm is above the planning target",
                ev.equivalentOhms),
            "");
    }
    if (ev.touchVoltageV > t.maxTouchVoltageV)
        add(hal2::Severity::Error, "ground.touch-voltage",
            fmt("prospective touch voltage %.0f V exceeds the planning ceiling under "
                "the stated fault assumption (estimate, not certification)",
                ev.touchVoltageV),
            "");
    if (ev.maxLoopVoltageV > t.maxLoopVoltageV)
        add(hal2::Severity::Warning, "ground.loop-voltage",
            fmt("worst inter-node potential difference %.2f V: bond the nodes or use "
                "galvanically isolated interfaces",
                ev.maxLoopVoltageV),
            "");

    if (ev.touchVoltageV > t.maxTouchVoltageV) {
        ev.verdict = GroundVerdict::Unsafe;
    } else if (nodes_.empty() || ev.unbondedCritical > 0 ||
               ev.equivalentOhms > 2.0 * t.maxEarthOhms) {
        ev.verdict = GroundVerdict::Poor;
    } else if (!ev.issues.empty()) {
        ev.verdict = GroundVerdict::Marginal;
    } else {
        ev.verdict = GroundVerdict::Sound;
    }
    return ev;
}

std::vector<hal2::Issue> GroundPlan::validate(const GroundingTargets& targets) const {
    return evaluate(targets).issues;
}

std::string GroundPlan::summary(const GroundingTargets& targets) const {
    const auto ev = evaluate(targets);
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "ground plan: %zu nodes, equivalent %.2f ohm, touch %.0f V "
                  "(stated fault), worst loop %.2f V, verdict %s",
                  nodes_.size(), ev.equivalentOhms, ev.touchVoltageV, ev.maxLoopVoltageV,
                  groundVerdictName(ev.verdict));
    return buf;
}

std::string GroundPlan::toCsv() const {
    std::string out =
        "id,resistance_ohms,bonded,bond_length_m,bond_mm2,isolated,critical\n";
    char buf[256];
    for (const auto& n : nodes_) {
        std::snprintf(buf, sizeof buf, "%s,%.2f,%d,%.1f,%.1f,%d,%d\n", n.id.c_str(),
                      n.resistanceOhms, n.bondedToMain ? 1 : 0, n.bondLengthM, n.bondMm2,
                      n.isolatedInterface ? 1 : 0, n.critical ? 1 : 0);
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal10
