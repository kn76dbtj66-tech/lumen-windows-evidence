// LUMEN hal11 -- EMC / cable-segregation planning. Arithmetic only:
// nothing here energises a cable, injects interference, measures
// emissions, transmits, or enables output (AGENTS.md S39 / SAFETY.md).
#include "lumen/hal11/emcplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal11 {
namespace {

bool finitePositive(double v) { return std::isfinite(v) && v > 0.0; }

hal2::Issue issue(hal2::Severity sev, const char* code, std::string msg,
                  const std::string& ctx) {
    return {sev, code, std::move(msg), ctx};
}

std::string fmt(const char* pattern, double a) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), pattern, a);
    return buf;
}

}  // namespace

double separationAttenuationDb(double distanceM, double referenceM) {
    if (!finitePositive(distanceM) || !finitePositive(referenceM)) return 0.0;
    return 20.0 * std::log10(distanceM / referenceM);
}

double requiredSeparationM(double targetDb, double referenceM) {
    if (!std::isfinite(targetDb) || !finitePositive(referenceM)) return 0.0;
    return referenceM * std::pow(10.0, targetDb / 20.0);
}

double shieldEffectivenessDb(double coverageFraction) {
    if (!std::isfinite(coverageFraction) || coverageFraction <= 0.0) return 0.0;
    const double c = std::min(coverageFraction, 0.999999);
    return std::min(120.0, -20.0 * std::log10(1.0 - c));
}

double ferriteInsertionLossDb(double ferriteOhms, double sourceOhms, double loadOhms) {
    if (!finitePositive(ferriteOhms) || !finitePositive(sourceOhms) ||
        !finitePositive(loadOhms))
        return 0.0;
    return 20.0 * std::log10((sourceOhms + loadOhms + ferriteOhms) /
                             (sourceOhms + loadOhms));
}

double commonModeVoltageV(double differentialV, double imbalanceFraction) {
    if (!std::isfinite(differentialV) || !std::isfinite(imbalanceFraction)) return 0.0;
    return differentialV * std::clamp(imbalanceFraction, 0.0, 1.0);
}

double parallelRunPenaltyDb(double parallelLengthM) {
    if (!finitePositive(parallelLengthM) || parallelLengthM <= 10.0) return 0.0;
    return 10.0 * std::log10(parallelLengthM / 10.0);
}

const char* cableRoleName(CableRole r) {
    switch (r) {
        case CableRole::Power: return "power";
        case CableRole::Dmx: return "dmx";
        case CableRole::Network: return "network";
        case CableRole::Audio: return "audio";
        case CableRole::Control: return "control";
    }
    return "unknown";
}

double recommendedSeparationM(CableRole aggressor, CableRole victim) {
    if (aggressor == victim) return 0.05;
    const bool aggPower = aggressor == CableRole::Power;
    const bool vicSensitive = victim == CableRole::Audio || victim == CableRole::Dmx;
    if (aggPower && vicSensitive) return 0.30;
    if (aggPower) return 0.20;
    if (victim == CableRole::Audio) return 0.15;
    return 0.10;
}

const char* emcVerdictName(EmcVerdict v) {
    switch (v) {
        case EmcVerdict::Quiet: return "quiet";
        case EmcVerdict::Acceptable: return "acceptable";
        case EmcVerdict::Noisy: return "noisy";
        case EmcVerdict::Hostile: return "hostile";
    }
    return "unknown";
}

EmcEvaluation evaluateRun(const EmcRun& run, const EmcTargets& targets) {
    EmcEvaluation ev;
    ev.separationDb = separationAttenuationDb(run.separationM);
    ev.shieldDb = shieldEffectivenessDb(run.shieldCoverage);
    if (ev.shieldDb > 0.0 && !run.shieldBondedBothEnds) {
        ev.shieldDb *= 0.5;  // one-end bond: LF shield, poor RF shield
        ev.issues.push_back(issue(hal2::Severity::Warning, "emc.shield-one-end",
                                  "shield bonded at one end only; RF effectiveness "
                                  "halved in this model",
                                  run.id));
    }
    ev.twistDb = run.twistedPair ? 20.0 : 0.0;
    ev.ferriteDb = ferriteInsertionLossDb(run.ferriteOhms);
    ev.parallelPenaltyDb = parallelRunPenaltyDb(run.parallelLengthM);
    ev.totalAttenuationDb = ev.separationDb + ev.shieldDb + ev.twistDb + ev.ferriteDb -
                            ev.parallelPenaltyDb;
    ev.aggressorLevelDb =
        finitePositive(run.aggressorCurrentA) ? 20.0 * std::log10(run.aggressorCurrentA) : 0.0;
    ev.marginDb = ev.totalAttenuationDb - ev.aggressorLevelDb - targets.requiredMarginDb;

    const double rec = recommendedSeparationM(run.aggressor, run.victim);
    if (!finitePositive(run.separationM)) {
        ev.issues.push_back(issue(hal2::Severity::Error, "emc.bad-separation",
                                  "separation must be a positive distance", run.id));
    } else if (run.separationM < rec) {
        ev.issues.push_back(issue(
            run.critical ? hal2::Severity::Error : hal2::Severity::Warning,
            "emc.separation-low",
            std::string(cableRoleName(run.aggressor)) + " aggressor " +
                fmt("%.2f m", run.separationM) + " from " + cableRoleName(run.victim) +
                " victim; heuristic minimum " + fmt("%.2f m", rec),
            run.id));
    }
    if (run.shieldCoverage <= 0.0 && run.aggressor == CableRole::Power &&
        run.parallelLengthM > 20.0)
        ev.issues.push_back(issue(hal2::Severity::Warning, "emc.unshielded-long-parallel",
                                  "unshielded victim runs parallel to power for over "
                                  "20 m",
                                  run.id));
    if (!run.twistedPair && run.victim != CableRole::Power)
        ev.issues.push_back(issue(hal2::Severity::Warning, "emc.untwisted-pair",
                                  "signal pair is not twisted; no pair rejection "
                                  "credited",
                                  run.id));
    if (run.critical && run.ferriteOhms <= 0.0 && ev.marginDb < 0.0)
        ev.issues.push_back(issue(hal2::Severity::Warning, "emc.no-ferrite-critical",
                                  "critical victim below margin with no common-mode "
                                  "ferrite fitted",
                                  run.id));

    if (ev.marginDb >= 10.0) ev.verdict = EmcVerdict::Quiet;
    else if (ev.marginDb >= 0.0) ev.verdict = EmcVerdict::Acceptable;
    else if (ev.marginDb >= -15.0) ev.verdict = EmcVerdict::Noisy;
    else ev.verdict = EmcVerdict::Hostile;
    if (ev.verdict == EmcVerdict::Hostile)
        ev.issues.push_back(issue(hal2::Severity::Error, "emc.hostile-margin",
                                  "interference margin " + fmt("%.1f dB", ev.marginDb) +
                                      "; reroute, shield or separate before the show",
                                  run.id));
    return ev;
}

bool EmcPlan::addRun(const EmcRun& run, std::string* error) {
    if (!hal2::isValidId(run.id)) {
        if (error) *error = "invalid run id: " + run.id;
        return false;
    }
    if (findRun(run.id) != nullptr) {
        if (error) *error = "duplicate run id: " + run.id;
        return false;
    }
    runs_.push_back(run);
    return true;
}

bool EmcPlan::removeRun(const std::string& id) {
    const auto it = std::find_if(runs_.begin(), runs_.end(),
                                 [&](const EmcRun& r) { return r.id == id; });
    if (it == runs_.end()) return false;
    runs_.erase(it);
    return true;
}

const EmcRun* EmcPlan::findRun(const std::string& id) const {
    for (const auto& r : runs_)
        if (r.id == id) return &r;
    return nullptr;
}

std::vector<EmcEvaluation> EmcPlan::evaluateAll(const EmcTargets& targets) const {
    std::vector<EmcEvaluation> out;
    out.reserve(runs_.size());
    for (const auto& r : runs_) out.push_back(evaluateRun(r, targets));
    return out;
}

std::string EmcPlan::worstRunId(const EmcTargets& targets) const {
    std::string worst;
    double worstMargin = 0.0;
    for (const auto& r : runs_) {
        const double m = evaluateRun(r, targets).marginDb;
        if (worst.empty() || m < worstMargin) { worst = r.id; worstMargin = m; }
    }
    return worst;
}

int EmcPlan::countVerdict(EmcVerdict v, const EmcTargets& targets) const {
    int n = 0;
    for (const auto& e : evaluateAll(targets))
        if (e.verdict == v) ++n;
    return n;
}

EmcPlan EmcPlan::withMinSeparation(double separationM) const {
    EmcPlan copy = *this;
    if (finitePositive(separationM))
        for (auto& r : copy.runs_) r.separationM = std::max(r.separationM, separationM);
    return copy;
}

EmcPlan EmcPlan::withShielding(double coverage) const {
    EmcPlan copy = *this;
    for (auto& r : copy.runs_) {
        r.shieldCoverage = std::max(r.shieldCoverage, std::clamp(coverage, 0.0, 1.0));
        r.shieldBondedBothEnds = true;
    }
    return copy;
}

std::vector<hal2::Issue> EmcPlan::validate() const {
    std::vector<hal2::Issue> out;
    for (const auto& r : runs_) {
        if (!hal2::isValidId(r.id))
            out.push_back(issue(hal2::Severity::Error, "emc.bad-id",
                                "run id is not a valid identifier", r.id));
        if (!finitePositive(r.parallelLengthM))
            out.push_back(issue(hal2::Severity::Error, "emc.bad-parallel-length",
                                "parallel length must be positive", r.id));
        if (!std::isfinite(r.shieldCoverage) || r.shieldCoverage < 0.0 ||
            r.shieldCoverage > 1.0)
            out.push_back(issue(hal2::Severity::Error, "emc.bad-shield-coverage",
                                "shield coverage must be within 0..1", r.id));
        if (!finitePositive(r.aggressorCurrentA))
            out.push_back(issue(hal2::Severity::Warning, "emc.bad-aggressor-current",
                                "aggressor current not modelled (level taken as 0 dB)",
                                r.id));
    }
    return out;
}

std::string EmcPlan::summary(const EmcTargets& targets) const {
    std::string out = "EMC plan: " + std::to_string(runs_.size()) + " run(s)";
    if (!runs_.empty()) out += ", worst " + worstRunId(targets);
    out += ", hostile " + std::to_string(countVerdict(EmcVerdict::Hostile, targets)) +
           ", noisy " + std::to_string(countVerdict(EmcVerdict::Noisy, targets)) + "\n";
    for (std::size_t i = 0; i < runs_.size(); ++i) {
        const auto ev = evaluateRun(runs_[i], targets);
        out += "  " + runs_[i].id + ": " + emcVerdictName(ev.verdict) + ", margin " +
               fmt("%.1f dB", ev.marginDb) + ", attenuation " +
               fmt("%.1f dB", ev.totalAttenuationDb) + "\n";
    }
    return out;
}

std::string EmcPlan::toCsv(const EmcTargets& targets) const {
    std::string out =
        "id,victim,aggressor,separation_m,parallel_m,attenuation_db,margin_db,verdict\n";
    char buf[256];
    for (const auto& r : runs_) {
        const auto ev = evaluateRun(r, targets);
        std::snprintf(buf, sizeof(buf), "%s,%s,%s,%.3f,%.1f,%.2f,%.2f,%s\n", r.id.c_str(),
                      cableRoleName(r.victim), cableRoleName(r.aggressor), r.separationM,
                      r.parallelLengthM, ev.totalAttenuationDb, ev.marginDb,
                      emcVerdictName(ev.verdict));
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal11
