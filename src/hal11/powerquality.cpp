// LUMEN hal11 -- mains power-quality planning. Arithmetic only: nothing
// here measures mains, switches a load or capacitor bank, transmits, or
// enables output (AGENTS.md S39 / SAFETY.md).
#include "lumen/hal11/powerquality.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal11 {
namespace {

bool finitePositive(double v) { return std::isfinite(v) && v > 0.0; }
bool validHarmonic(const Harmonic& h) {
    return h.order >= 2 && std::isfinite(h.fraction) && h.fraction >= 0.0;
}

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

double thdFraction(const std::vector<Harmonic>& harmonics) {
    double sumSq = 0.0;
    for (const auto& h : harmonics)
        if (validHarmonic(h)) sumSq += h.fraction * h.fraction;
    return std::sqrt(sumSq);
}

double thdPercent(const std::vector<Harmonic>& harmonics) {
    return thdFraction(harmonics) * 100.0;
}

double distortionPowerFactor(double thdFrac) {
    if (!std::isfinite(thdFrac) || thdFrac <= 0.0) return 1.0;
    return 1.0 / std::sqrt(1.0 + thdFrac * thdFrac);
}

double truePowerFactor(double displacementPf, double thdFrac) {
    if (!std::isfinite(displacementPf)) return 0.0;
    return std::clamp(displacementPf, 0.0, 1.0) * distortionPowerFactor(thdFrac);
}

double rmsCurrentA(double fundamentalA, const std::vector<Harmonic>& harmonics) {
    if (!finitePositive(fundamentalA)) return 0.0;
    const double thd = thdFraction(harmonics);
    return fundamentalA * std::sqrt(1.0 + thd * thd);
}

double triplenFraction(const std::vector<Harmonic>& harmonics) {
    double sumSq = 0.0;
    for (const auto& h : harmonics)
        if (validHarmonic(h) && h.order % 3 == 0 && h.order % 2 == 1)
            sumSq += h.fraction * h.fraction;
    return std::sqrt(sumSq);
}

double neutralCurrentA(double fundamentalA, const std::vector<Harmonic>& harmonics,
                       int phases, double imbalanceFraction) {
    if (!finitePositive(fundamentalA)) return 0.0;
    if (phases != 3) return rmsCurrentA(fundamentalA, harmonics);
    const double triplen = 3.0 * fundamentalA * triplenFraction(harmonics);
    const double imbalance =
        fundamentalA * (std::isfinite(imbalanceFraction)
                            ? std::clamp(imbalanceFraction, 0.0, 1.0)
                            : 0.0);
    return std::sqrt(triplen * triplen + imbalance * imbalance);
}

double crestFactor(double peakA, double rmsA) {
    if (!finitePositive(peakA) || !finitePositive(rmsA)) return 0.0;
    return peakA / rmsA;
}

double inrushPeakA(double supplyRmsV, double loopOhms) {
    if (!finitePositive(supplyRmsV) || !finitePositive(loopOhms)) return 0.0;
    return supplyRmsV * std::sqrt(2.0) / loopOhms;
}

double sagRetainedPercent(double nominalRmsV, double sagRmsV) {
    if (!finitePositive(nominalRmsV) || !std::isfinite(sagRmsV) || sagRmsV < 0.0)
        return 0.0;
    return sagRmsV / nominalRmsV * 100.0;
}

double correctionKvar(double activeKw, double fromPf, double toPf) {
    if (!finitePositive(activeKw) || !finitePositive(fromPf) || !finitePositive(toPf))
        return 0.0;
    const double from = std::clamp(fromPf, 0.01, 1.0);
    const double to = std::clamp(toPf, 0.01, 1.0);
    if (to <= from) return 0.0;
    return activeKw * (std::tan(std::acos(from)) - std::tan(std::acos(to)));
}

double apparentKva(double activeKw, double powerFactor) {
    if (!finitePositive(activeKw) || !finitePositive(powerFactor)) return 0.0;
    return activeKw / std::clamp(powerFactor, 0.01, 1.0);
}

double currentPenaltyFraction(double powerFactor) {
    if (!finitePositive(powerFactor)) return 0.0;
    return 1.0 / std::clamp(powerFactor, 0.01, 1.0) - 1.0;
}

const char* pqVerdictName(PqVerdict v) {
    switch (v) {
        case PqVerdict::Clean: return "clean";
        case PqVerdict::Acceptable: return "acceptable";
        case PqVerdict::Dirty: return "dirty";
        case PqVerdict::Hostile: return "hostile";
    }
    return "unknown";
}

PqEvaluation evaluateLoad(const PqLoad& load, const PqTargets& targets) {
    PqEvaluation ev;
    const double thd = thdFraction(load.harmonics);
    ev.thdPercent = thd * 100.0;
    ev.distortionPf = distortionPowerFactor(thd);
    ev.truePf = truePowerFactor(load.displacementPf, thd);
    ev.rmsA = rmsCurrentA(load.fundamentalA, load.harmonics);
    ev.neutralA = neutralCurrentA(load.fundamentalA, load.harmonics, load.phases,
                                  load.imbalanceFraction);
    ev.neutralRatio = ev.rmsA > 0.0 ? ev.neutralA / ev.rmsA : 0.0;
    const double peak = finitePositive(load.peakCurrentA)
                            ? load.peakCurrentA
                            : ev.rmsA * std::sqrt(2.0);
    ev.crest = crestFactor(peak, ev.rmsA);
    ev.inrushPeakA = finitePositive(load.fundamentalA) && finitePositive(load.inrushMultiple)
                         ? load.fundamentalA * std::sqrt(2.0) * load.inrushMultiple
                         : 0.0;

    if (!finitePositive(load.fundamentalA))
        ev.issues.push_back(issue(hal2::Severity::Error, "pq.bad-fundamental",
                                  "fundamental current must be positive", load.id));
    if (load.phases != 1 && load.phases != 3)
        ev.issues.push_back(issue(hal2::Severity::Error, "pq.bad-phases",
                                  "phases must be 1 or 3", load.id));
    if (ev.thdPercent > targets.maxThdPercent)
        ev.issues.push_back(issue(hal2::Severity::Warning, "pq.thd-high",
                                  "THD " + fmt("%.1f%%", ev.thdPercent) + " over the " +
                                      fmt("%.1f%%", targets.maxThdPercent) +
                                      " planning target",
                                  load.id));
    if (ev.truePf < targets.minTruePf && ev.rmsA > 0.0)
        ev.issues.push_back(issue(hal2::Severity::Warning, "pq.pf-low",
                                  "true power factor " + fmt("%.2f", ev.truePf) +
                                      " below target; current penalty " +
                                      fmt("%.0f%%", currentPenaltyFraction(ev.truePf) * 100.0),
                                  load.id));
    if (load.phases == 3 && ev.neutralRatio > targets.maxNeutralRatio)
        ev.issues.push_back(issue(hal2::Severity::Error, "pq.neutral-overload",
                                  "neutral carries " + fmt("%.1f A", ev.neutralA) +
                                      " (" + fmt("%.2fx", ev.neutralRatio) +
                                      " phase current) from triplen stacking; "
                                      "oversize the neutral or filter",
                                  load.id));
    if (ev.crest > targets.maxCrestFactor)
        ev.issues.push_back(issue(hal2::Severity::Warning, "pq.crest-high",
                                  "crest factor " + fmt("%.2f", ev.crest) +
                                      " stresses breakers/UPS peak capacity",
                                  load.id));
    if (load.inrushMultiple > 10.0)
        ev.issues.push_back(issue(hal2::Severity::Warning, "pq.inrush-high",
                                  "inrush " + fmt("%.0fx", load.inrushMultiple) +
                                      " fundamental peak; stagger switch-on",
                                  load.id));

    const bool hostile = ev.thdPercent > 2.0 * targets.maxThdPercent ||
                         ev.neutralRatio > 1.5 * targets.maxNeutralRatio ||
                         ev.truePf < 0.7;
    const bool dirty = ev.thdPercent > targets.maxThdPercent ||
                       ev.truePf < targets.minTruePf ||
                       (load.phases == 3 && ev.neutralRatio > targets.maxNeutralRatio);
    if (hostile && ev.rmsA > 0.0) ev.verdict = PqVerdict::Hostile;
    else if (dirty) ev.verdict = PqVerdict::Dirty;
    else if (ev.thdPercent > 0.5 * targets.maxThdPercent || ev.crest > 1.6)
        ev.verdict = PqVerdict::Acceptable;
    else ev.verdict = PqVerdict::Clean;
    return ev;
}

bool PowerQualityPlan::addLoad(const PqLoad& load, std::string* error) {
    if (!hal2::isValidId(load.id)) {
        if (error) *error = "invalid load id: " + load.id;
        return false;
    }
    if (findLoad(load.id) != nullptr) {
        if (error) *error = "duplicate load id: " + load.id;
        return false;
    }
    loads_.push_back(load);
    return true;
}

bool PowerQualityPlan::removeLoad(const std::string& id) {
    const auto it = std::find_if(loads_.begin(), loads_.end(),
                                 [&](const PqLoad& l) { return l.id == id; });
    if (it == loads_.end()) return false;
    loads_.erase(it);
    return true;
}

const PqLoad* PowerQualityPlan::findLoad(const std::string& id) const {
    for (const auto& l : loads_)
        if (l.id == id) return &l;
    return nullptr;
}

std::vector<PqEvaluation> PowerQualityPlan::evaluateAll(const PqTargets& targets) const {
    std::vector<PqEvaluation> out;
    out.reserve(loads_.size());
    for (const auto& l : loads_) out.push_back(evaluateLoad(l, targets));
    return out;
}

PqAggregate PowerQualityPlan::aggregate() const {
    PqAggregate agg;
    double harmonicSq = 0.0, neutralSq = 0.0, worstThd = -1.0;
    for (const auto& l : loads_) {
        if (!finitePositive(l.fundamentalA)) continue;
        agg.totalFundamentalA += l.fundamentalA;
        const double harmA = l.fundamentalA * thdFraction(l.harmonics);
        harmonicSq += harmA * harmA;
        const double n = neutralCurrentA(l.fundamentalA, l.harmonics, l.phases,
                                         l.imbalanceFraction);
        neutralSq += n * n;
        const auto ev = evaluateLoad(l);
        agg.worstTruePf = std::min(agg.worstTruePf, ev.truePf);
        if (ev.thdPercent > worstThd) {
            worstThd = ev.thdPercent;
            agg.dirtiestLoadId = l.id;
        }
    }
    if (agg.totalFundamentalA > 0.0)
        agg.aggregateThdPercent =
            std::sqrt(harmonicSq) / agg.totalFundamentalA * 100.0;
    agg.totalNeutralA = std::sqrt(neutralSq);
    return agg;
}

int PowerQualityPlan::countVerdict(PqVerdict v, const PqTargets& targets) const {
    int n = 0;
    for (const auto& e : evaluateAll(targets))
        if (e.verdict == v) ++n;
    return n;
}

double PowerQualityPlan::planCorrectionKvar(double activeKw, double targetPf) const {
    return correctionKvar(activeKw, aggregate().worstTruePf, targetPf);
}

PowerQualityPlan PowerQualityPlan::withFilters(double remainingFraction) const {
    PowerQualityPlan copy = *this;
    const double keep = std::isfinite(remainingFraction)
                            ? std::clamp(remainingFraction, 0.0, 1.0)
                            : 1.0;
    for (auto& l : copy.loads_)
        for (auto& h : l.harmonics) h.fraction *= keep;
    return copy;
}

std::vector<hal2::Issue> PowerQualityPlan::validate() const {
    std::vector<hal2::Issue> out;
    for (const auto& l : loads_) {
        if (!hal2::isValidId(l.id))
            out.push_back(issue(hal2::Severity::Error, "pq.bad-id",
                                "load id is not a valid identifier", l.id));
        if (!std::isfinite(l.displacementPf) || l.displacementPf <= 0.0 ||
            l.displacementPf > 1.0)
            out.push_back(issue(hal2::Severity::Error, "pq.bad-displacement-pf",
                                "displacement PF must be within (0,1]", l.id));
        for (const auto& h : l.harmonics)
            if (!validHarmonic(h))
                out.push_back(issue(hal2::Severity::Error, "pq.bad-harmonic",
                                    "harmonic order must be >=2 with a finite, "
                                    "non-negative fraction",
                                    l.id));
    }
    return out;
}

std::string PowerQualityPlan::summary(const PqTargets& targets) const {
    const auto agg = aggregate();
    std::string out = "Power-quality plan: " + std::to_string(loads_.size()) +
                      " load(s), aggregate THD " +
                      fmt("%.1f%%", agg.aggregateThdPercent) + ", neutral " +
                      fmt("%.1f A", agg.totalNeutralA);
    if (!agg.dirtiestLoadId.empty()) out += ", dirtiest " + agg.dirtiestLoadId;
    out += ", hostile " + std::to_string(countVerdict(PqVerdict::Hostile, targets)) + "\n";
    for (std::size_t i = 0; i < loads_.size(); ++i) {
        const auto ev = evaluateLoad(loads_[i], targets);
        out += "  " + loads_[i].id + ": " + pqVerdictName(ev.verdict) + ", THD " +
               fmt("%.1f%%", ev.thdPercent) + ", true PF " + fmt("%.2f", ev.truePf) +
               ", neutral " + fmt("%.1f A", ev.neutralA) + "\n";
    }
    return out;
}

std::string PowerQualityPlan::toCsv(const PqTargets& targets) const {
    std::string out = "id,phases,fundamental_a,thd_percent,true_pf,rms_a,neutral_a,"
                      "crest,verdict\n";
    char buf[256];
    for (const auto& l : loads_) {
        const auto ev = evaluateLoad(l, targets);
        std::snprintf(buf, sizeof(buf), "%s,%d,%.2f,%.2f,%.3f,%.2f,%.2f,%.2f,%s\n",
                      l.id.c_str(), l.phases, l.fundamentalA, ev.thdPercent, ev.truePf,
                      ev.rmsA, ev.neutralA, ev.crest, pqVerdictName(ev.verdict));
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal11
