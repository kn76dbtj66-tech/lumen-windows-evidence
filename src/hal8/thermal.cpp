// LUMEN hal8 thermal implementation. Arithmetic only: no sensor read, no
// fan driven, no device opened, nothing transmitted (AGENTS.md S39).
#include "lumen/hal8/thermal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace lumen::hal8 {
namespace {

hal2::Issue issue(hal2::Severity sev, const char* code, std::string msg, std::string ctx) {
    return {sev, code, std::move(msg), std::move(ctx)};
}
std::string fmt(const char* pattern, double a) {
    char buf[160];
    std::snprintf(buf, sizeof buf, pattern, a);
    return buf;
}
// Sea-level constant: CFM = 1.76 * W / deltaT(degC) for well-mixed air.
constexpr double kCfmPerWattPerC = 1.76;

}  // namespace

double wattsToBtuPerHour(double watts) { return watts * 3.412142; }

double airDensityFactor(double altitudeM) {
    // Barometric approximation relative to sea level; clamp to sane range.
    const double h = std::clamp(altitudeM, -500.0, 6000.0);
    return std::pow(1.0 - 2.25577e-5 * h, 4.25588);
}
double requiredAirflowCfm(double watts, double deltaTC, double altitudeM) {
    if (deltaTC <= 0.0) return std::numeric_limits<double>::infinity();
    if (watts <= 0.0) return 0.0;
    return kCfmPerWattPerC * watts / deltaTC / airDensityFactor(altitudeM);
}
double temperatureRiseC(double watts, double cfm, double altitudeM) {
    if (cfm <= 0.0)
        return watts > 0.0 ? std::numeric_limits<double>::infinity() : 0.0;
    return kCfmPerWattPerC * watts / (cfm * airDensityFactor(altitudeM));
}

double deratedCapacity(const HeatSource& s, double ambientC) {
    if (ambientC <= s.derateStartC) return 1.0;
    return std::clamp(1.0 - s.deratePerC * (ambientC - s.derateStartC), 0.0, 1.0);
}

const char* thermalVerdictName(ThermalVerdict v) {
    switch (v) {
        case ThermalVerdict::Cool: return "cool";
        case ThermalVerdict::Warm: return "warm";
        case ThermalVerdict::Hot: return "hot";
        case ThermalVerdict::Overheated: return "overheated";
    }
    return "?";
}

bool ThermalPlan::addSource(const HeatSource& s, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (!hal2::isValidId(s.id)) return fail("invalid source id");
    for (const auto& x : sources_) if (x.id == s.id) return fail("duplicate source id");
    sources_.push_back(s);
    return true;
}
bool ThermalPlan::removeSource(const std::string& id) {
    const auto it = std::remove_if(sources_.begin(), sources_.end(),
                                   [&](const HeatSource& s) { return s.id == id; });
    if (it == sources_.end()) return false;
    sources_.erase(it, sources_.end());
    return true;
}
double ThermalPlan::totalHeatW() const {
    double total = 0.0;
    for (const auto& s : sources_) total += s.effectiveWatts();
    return total;
}
double ThermalPlan::peakHeatW() const {
    double total = 0.0;
    for (const auto& s : sources_) total += s.watts;
    return total;
}

ThermalReport ThermalPlan::evaluate() const {
    return evaluateWithFans(enclosure_.fanCount);
}

ThermalReport ThermalPlan::evaluateWithFans(int fansRunning) const {
    ThermalReport out;
    out.totalHeatW = totalHeatW();
    out.totalBtuPerHour = wattsToBtuPerHour(out.totalHeatW);
    out.airflowCfm = std::max(0, fansRunning) * std::max(0.0, enclosure_.fanCfmEach);
    const double rise = temperatureRiseC(out.totalHeatW, out.airflowCfm,
                                         enclosure_.altitudeM);
    out.internalC = enclosure_.ambientC + rise;
    out.requiredCfmForTarget = requiredAirflowCfm(
        out.totalHeatW, enclosure_.targetInternalC - enclosure_.ambientC,
        enclosure_.altitudeM);

    double worstMargin = std::numeric_limits<double>::infinity();
    for (const auto& s : sources_) {
        SourceThermal st;
        st.id = s.id;
        st.effectiveWatts = s.effectiveWatts();
        st.marginC = s.maxAmbientC - out.internalC;
        st.capacity = deratedCapacity(s, out.internalC);
        worstMargin = std::min(worstMargin, st.marginC);
        out.sources.push_back(st);
        if (st.marginC < 0.0)
            out.issues.push_back(issue(hal2::Severity::Error, "thermal.over-ambient-rating",
                "internal " + fmt("%.1f", out.internalC) + "C exceeds rated ambient " +
                fmt("%.1f", s.maxAmbientC) + "C by " + fmt("%.1f", -st.marginC) + "C", s.id));
        else if (st.capacity < 0.9)
            out.issues.push_back(issue(hal2::Severity::Warning, "thermal.derating",
                "capacity derated to " + fmt("%.0f", st.capacity * 100.0) +
                "% at internal " + fmt("%.1f", out.internalC) + "C", s.id));
        else if (st.marginC < 5.0)
            out.issues.push_back(issue(hal2::Severity::Warning, "thermal.low-margin",
                "only " + fmt("%.1f", st.marginC) +
                "C below rated ambient; a hot venue erases this", s.id));
    }
    std::sort(out.sources.begin(), out.sources.end(),
              [](const SourceThermal& a, const SourceThermal& b) {
                  return a.marginC != b.marginC ? a.marginC < b.marginC : a.id < b.id;
              });

    if (sources_.empty() || worstMargin >= 15.0) out.verdict = ThermalVerdict::Cool;
    else if (worstMargin >= 5.0) out.verdict = ThermalVerdict::Warm;
    else if (worstMargin >= 0.0) out.verdict = ThermalVerdict::Hot;
    else out.verdict = ThermalVerdict::Overheated;

    if (out.totalHeatW > 0.0 && out.airflowCfm <= 0.0)
        out.issues.push_back(issue(hal2::Severity::Error, "thermal.no-airflow",
            "heat load with zero airflow; internal temperature unbounded in this model", ""));
    if (std::isfinite(out.requiredCfmForTarget) &&
        out.airflowCfm < out.requiredCfmForTarget)
        out.issues.push_back(issue(hal2::Severity::Warning, "thermal.airflow-below-target",
            "airflow " + fmt("%.0f", out.airflowCfm) + " CFM below the " +
            fmt("%.0f", out.requiredCfmForTarget) + " CFM needed for target internal " +
            fmt("%.1f", enclosure_.targetInternalC) + "C", ""));
    if (enclosure_.targetInternalC <= enclosure_.ambientC)
        out.issues.push_back(issue(hal2::Severity::Error, "thermal.target-below-ambient",
            "target internal temperature at/below venue ambient; unreachable by airflow alone",
            ""));
    return out;
}

std::vector<hal2::Issue> ThermalPlan::validate() const {
    std::vector<hal2::Issue> out;
    if (sources_.empty())
        out.push_back(issue(hal2::Severity::Warning, "thermal.empty-plan",
                            "no heat sources planned", ""));
    for (const auto& s : sources_) {
        if (s.watts < 0.0)
            out.push_back(issue(hal2::Severity::Error, "thermal.bad-watts",
                                "watts must be >= 0", s.id));
        if (s.dutyCycle < 0.0 || s.dutyCycle > 1.0)
            out.push_back(issue(hal2::Severity::Error, "thermal.bad-duty-cycle",
                                "dutyCycle outside 0..1", s.id));
        if (s.derateStartC > s.maxAmbientC)
            out.push_back(issue(hal2::Severity::Warning, "thermal.derate-knee-above-rating",
                "derating starts above the rated ambient; check datasheet values", s.id));
        if (s.deratePerC < 0.0)
            out.push_back(issue(hal2::Severity::Error, "thermal.bad-derate-rate",
                                "deratePerC must be >= 0", s.id));
    }
    if (enclosure_.fanCount < 0 || enclosure_.fanCfmEach < 0.0)
        out.push_back(issue(hal2::Severity::Error, "thermal.bad-fans",
                            "fan count / CFM must be >= 0", ""));
    auto full = evaluate();
    out.insert(out.end(), full.issues.begin(), full.issues.end());
    // Fan redundancy: losing one fan must not overheat the rack.
    if (enclosure_.fanCount >= 1 && !sources_.empty()) {
        auto nMinusOne = evaluateWithFans(enclosure_.fanCount - 1);
        if (nMinusOne.verdict == ThermalVerdict::Overheated &&
            full.verdict != ThermalVerdict::Overheated)
            out.push_back(issue(hal2::Severity::Warning, "thermal.no-fan-redundancy",
                "losing one fan overheats the rack (internal " +
                fmt("%.1f", nMinusOne.internalC) +
                "C); add a fan or reduce heat load", ""));
        if (enclosure_.fanCount == 1)
            out.push_back(issue(hal2::Severity::Warning, "thermal.single-fan",
                "single fan is a single point of failure for cooling", ""));
    }
    // Peak (all duty cycles at 100%) sanity vs average plan.
    if (peakHeatW() > totalHeatW() * 1.5 && totalHeatW() > 0.0)
        out.push_back(issue(hal2::Severity::Info, "thermal.peak-far-above-average",
            "peak heat " + fmt("%.0f", peakHeatW()) + "W is >1.5x the duty-cycle average " +
            fmt("%.0f", totalHeatW()) + "W; size airflow for show peaks, not averages", ""));
    return out;
}

std::string ThermalPlan::summary() const {
    const auto r = evaluate();
    std::string s = "Thermal plan: " + std::to_string(sources_.size()) + " source(s), " +
                    fmt("%.1f", r.totalHeatW) + "W (" + fmt("%.0f", r.totalBtuPerHour) +
                    " BTU/h), internal " + fmt("%.1f", r.internalC) + "C, " +
                    thermalVerdictName(r.verdict) + "\n";
    for (const auto& st : r.sources)
        s += "  " + st.id + " " + fmt("%.1f", st.effectiveWatts) + "W margin " +
             fmt("%.1f", st.marginC) + "C capacity " + fmt("%.0f", st.capacity * 100.0) +
             "%\n";
    return s;
}
std::string ThermalPlan::toCsv() const {
    const auto r = evaluate();
    std::string s = "id,effective_watts,margin_c,capacity_fraction,internal_c,verdict\n";
    char buf[256];
    for (const auto& st : r.sources) {
        std::snprintf(buf, sizeof buf, "%s,%.1f,%.1f,%.3f,%.1f,%s\n", st.id.c_str(),
                      st.effectiveWatts, st.marginC, st.capacity, r.internalC,
                      thermalVerdictName(r.verdict));
        s += buf;
    }
    return s;
}

}  // namespace lumen::hal8
