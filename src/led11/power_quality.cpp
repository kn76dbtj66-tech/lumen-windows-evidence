#include "lumen/led11/power_quality.hpp"

#include <set>

namespace lumen::led11 {

HarmonicReport analyzeHarmonics(const std::vector<Harmonic>& harmonics) {
    HarmonicReport r;
    std::set<int> seen;
    double sumSq = 0.0, harmSq = 0.0, triplenSq = 0.0;
    std::size_t dropped = 0;
    for (const auto& h : harmonics) {
        if (h.order < 1 || h.order > 50 || !nonNegativeFinite(h.amps) ||
            seen.count(h.order)) {
            ++dropped;
            continue;
        }
        seen.insert(h.order);
        sumSq += h.amps * h.amps;
        if (h.order == 1) r.fundamentalA = h.amps;
        else harmSq += h.amps * h.amps;
        if (h.order % 3 == 0) triplenSq += h.amps * h.amps;
    }
    if (dropped)
        addIssue(r.issues, Severity::Warning, "power.harmonics_dropped",
                 num(static_cast<double>(dropped)) +
                     " duplicate/invalid harmonic(s) excluded");
    if (r.fundamentalA <= 0.0) {
        addIssue(r.issues, Severity::Error, "power.no_fundamental",
                 "a positive fundamental (order 1) current is required");
        return r;
    }
    r.ok = true;
    r.rmsA = std::sqrt(sumSq);
    r.thd01 = std::sqrt(harmSq) / r.fundamentalA;
    r.distortionPf01 = 1.0 / std::sqrt(1.0 + r.thd01 * r.thd01);
    r.triplenRmsA = std::sqrt(triplenSq);
    r.neutralA = 3.0 * r.triplenRmsA;
    if (r.thd01 > 0.15)
        addIssue(r.issues, Severity::Warning, "power.thd_high",
                 "current THD above 15%: check neutral and transformer sizing");
    if (r.neutralA > r.rmsA)
        addIssue(r.issues, Severity::Warning, "power.neutral_overload",
                 "neutral current exceeds per-phase RMS current");
    return r;
}

double truePowerFactor(double displacementPf01, double thd01) {
    if (!std::isfinite(displacementPf01) || !nonNegativeFinite(thd01)) return 0.0;
    return clamp01(displacementPf01) / std::sqrt(1.0 + thd01 * thd01);
}
double threePhaseKva(double voltsLineLine, double ampsPerPhase) {
    if (!positiveFinite(voltsLineLine) || !nonNegativeFinite(ampsPerPhase))
        return 0.0;
    return std::sqrt(3.0) * voltsLineLine * ampsPerPhase / 1000.0;
}
double threePhaseKw(double voltsLineLine, double ampsPerPhase, double pf01) {
    if (!std::isfinite(pf01)) return 0.0;
    return threePhaseKva(voltsLineLine, ampsPerPhase) * clamp01(pf01);
}
double threePhaseAmps(double kw, double voltsLineLine, double pf01) {
    if (!nonNegativeFinite(kw) || !positiveFinite(voltsLineLine) ||
        !positiveFinite(pf01) || pf01 > 1.0)
        return 0.0;
    return kw * 1000.0 / (std::sqrt(3.0) * voltsLineLine * pf01);
}

InrushPlan planInrush(const InrushSpec& spec) {
    InrushPlan p;
    if (!positiveFinite(spec.peakAmpsPerCabinet))
        addIssue(p.issues, Severity::Error, "power.inrush_peak",
                 "peak inrush per cabinet must be positive");
    if (!positiveFinite(spec.decayTauMs))
        addIssue(p.issues, Severity::Error, "power.inrush_tau",
                 "decay time constant must be positive");
    if (!positiveFinite(spec.limitAmps))
        addIssue(p.issues, Severity::Error, "power.inrush_limit",
                 "inrush limit must be positive");
    if (spec.cabinets < 1)
        addIssue(p.issues, Severity::Error, "power.cabinets",
                 "cabinet count must be positive");
    if (hasErrors(p.issues)) return p;
    p.ok = true;
    p.i2tPerCabinet = spec.peakAmpsPerCabinet * spec.peakAmpsPerCabinet *
                      (spec.decayTauMs / 1000.0) / 2.0;
    p.maxSimultaneous =
        static_cast<int>(std::floor(spec.limitAmps / spec.peakAmpsPerCabinet));
    p.singleCabinetExceeds = p.maxSimultaneous < 1;
    if (p.singleCabinetExceeds) {
        p.staggerGroups = 0;
        p.groupPeakAmps = spec.peakAmpsPerCabinet;
        addIssue(p.issues, Severity::Error, "power.inrush_single_exceeds",
                 "one cabinet's inrush alone exceeds the limit");
        return p;
    }
    p.staggerGroups = (spec.cabinets + p.maxSimultaneous - 1) / p.maxSimultaneous;
    const int largestGroup = std::min(spec.cabinets, p.maxSimultaneous);
    p.groupPeakAmps = largestGroup * spec.peakAmpsPerCabinet;
    if (p.staggerGroups > 1)
        addIssue(p.issues, Severity::Warning, "power.inrush_stagger",
                 "stagger cabinet power-up into " +
                     num(p.staggerGroups) + " groups");
    return p;
}

double staggerDelayMs(double decayTauMs, double residual01) {
    if (!positiveFinite(decayTauMs) || !finiteIn(residual01, 0.0, 1.0) ||
        residual01 <= 0.0 || residual01 >= 1.0)
        return 0.0;
    return decayTauMs * std::log(1.0 / residual01);
}

IssueList validateUps(const UpsSpec& ups) {
    IssueList issues;
    if (!positiveFinite(ups.batteryWh))
        addIssue(issues, Severity::Error, "power.ups_battery",
                 "battery energy must be positive");
    if (!finiteIn(ups.depthOfDischarge01, 0.0, 1.0) ||
        ups.depthOfDischarge01 <= 0.0)
        addIssue(issues, Severity::Error, "power.ups_dod",
                 "depth of discharge must be in (0,1]");
    if (!finiteIn(ups.inverterEfficiency01, 0.0, 1.0) ||
        ups.inverterEfficiency01 <= 0.0)
        addIssue(issues, Severity::Error, "power.ups_efficiency",
                 "inverter efficiency must be in (0,1]");
    if (!positiveFinite(ups.loadW))
        addIssue(issues, Severity::Error, "power.ups_load",
                 "load must be positive");
    return issues;
}
double upsUsableWh(const UpsSpec& ups) {
    if (hasErrors(validateUps(ups))) return 0.0;
    return ups.batteryWh * ups.depthOfDischarge01 * ups.inverterEfficiency01;
}
double upsRuntimeHours(const UpsSpec& ups) {
    const double usable = upsUsableWh(ups);
    return usable > 0.0 ? usable / ups.loadW : 0.0;
}
std::optional<double> upsBatteryWhForRuntime(const UpsSpec& ups,
                                             double targetHours) {
    if (hasErrors(validateUps(ups)) || !positiveFinite(targetHours))
        return std::nullopt;
    return ups.loadW * targetHours /
           (ups.depthOfDischarge01 * ups.inverterEfficiency01);
}
std::optional<int> batteryBlocksInSeries(double busVolts, double blockVolts) {
    if (!positiveFinite(busVolts) || !positiveFinite(blockVolts))
        return std::nullopt;
    return static_cast<int>(std::ceil(busVolts / blockVolts - 1e-12));
}

GeneratorPlan planGenerator(const GeneratorSpec& spec) {
    GeneratorPlan p;
    if (!nonNegativeFinite(spec.loadKw))
        addIssue(p.issues, Severity::Error, "power.gen_load",
                 "load must be non-negative");
    if (!finiteIn(spec.loadPf01, 0.0, 1.0) || spec.loadPf01 <= 0.0)
        addIssue(p.issues, Severity::Error, "power.gen_pf",
                 "load power factor must be in (0,1]");
    if (!finiteIn(spec.maxLoading01, 0.0, 1.0) || spec.maxLoading01 <= 0.0)
        addIssue(p.issues, Severity::Error, "power.gen_loading",
                 "max loading must be in (0,1]");
    if (!finiteIn(spec.altitudeDerate01, 0.0, 1.0) ||
        spec.altitudeDerate01 <= 0.0 ||
        !finiteIn(spec.temperatureDerate01, 0.0, 1.0) ||
        spec.temperatureDerate01 <= 0.0)
        addIssue(p.issues, Severity::Error, "power.gen_derate",
                 "derating multipliers must be in (0,1]");
    if (!nonNegativeFinite(spec.fuelLitresPerKwh) ||
        !nonNegativeFinite(spec.tankLitres))
        addIssue(p.issues, Severity::Error, "power.gen_fuel",
                 "fuel figures must be non-negative");
    if (hasErrors(p.issues)) return p;
    p.ok = true;
    p.loadKva = spec.loadKw / spec.loadPf01;
    p.requiredNameplateKva = p.loadKva / (spec.maxLoading01 *
                                          spec.altitudeDerate01 *
                                          spec.temperatureDerate01);
    p.fuelLitresPerHour = spec.loadKw * spec.fuelLitresPerKwh;
    p.runtimeHours = p.fuelLitresPerHour > 0.0
        ? spec.tankLitres / p.fuelLitresPerHour : 0.0;
    if (spec.maxLoading01 > 0.9)
        addIssue(p.issues, Severity::Warning, "power.gen_loading_high",
                 "sizing above 90% loading leaves no transient headroom");
    return p;
}

double fuelForShowLitres(const GeneratorSpec& spec, double showHours,
                         double reserve01) {
    const auto plan = planGenerator(spec);
    if (!plan.ok || !nonNegativeFinite(showHours) ||
        !nonNegativeFinite(reserve01))
        return 0.0;
    return plan.fuelLitresPerHour * showHours * (1.0 + reserve01);
}

std::string harmonicsCsv(const std::vector<Harmonic>& harmonics) {
    std::string out = "order,amps\n";
    for (const auto& h : harmonics)
        out += num(h.order) + ',' + num(h.amps) + '\n';
    return out;
}
std::string powerJson(const HarmonicReport& h, const InrushPlan& inrush,
                      const UpsSpec& ups, const GeneratorPlan& gen) {
    return "{\"thd\":" + num(h.thd01) +
           ",\"rmsA\":" + num(h.rmsA) +
           ",\"neutralA\":" + num(h.neutralA) +
           ",\"staggerGroups\":" + num(inrush.staggerGroups) +
           ",\"upsRuntimeHours\":" + num(upsRuntimeHours(ups)) +
           ",\"generatorKva\":" + num(gen.requiredNameplateKva) +
           ",\"generatorRuntimeHours\":" + num(gen.runtimeHours) + "}";
}
std::string powerReport(const HarmonicReport& h, const InrushPlan& inrush,
                        const UpsSpec& ups, const GeneratorPlan& gen) {
    std::string out = "Power quality plan (demo, planning only)\n";
    out += "THD " + num(h.thd01 * 100.0) + "%, RMS " + num(h.rmsA) +
           " A/phase, neutral " + num(h.neutralA) + " A\n";
    out += "Inrush: max " + num(inrush.maxSimultaneous) +
           " cabinets at once, " + num(inrush.staggerGroups) + " group(s)\n";
    out += "UPS runtime " + num(upsRuntimeHours(ups)) + " h at " +
           num(ups.loadW) + " W\n";
    out += "Generator: " + num(gen.requiredNameplateKva) +
           " kVA nameplate, " + num(gen.runtimeHours) + " h per tank\n";
    for (const auto& i : h.issues)
        out += std::string("[") + toString(i.severity) + "] " + i.code +
               ": " + i.message + "\n";
    for (const auto& i : inrush.issues)
        out += std::string("[") + toString(i.severity) + "] " + i.code +
               ": " + i.message + "\n";
    for (const auto& i : gen.issues)
        out += std::string("[") + toString(i.severity) + "] " + i.code +
               ": " + i.message + "\n";
    return out;
}
std::string explainPowerAI(const HarmonicReport& h, const InrushPlan& inrush,
                           const GeneratorPlan& gen) {
    if (!h.ok) return "Harmonic data is invalid; fix the reported issues first.";
    std::string out = "Current THD is " + num(h.thd01 * 100.0) +
        "% with " + num(h.neutralA) + " A in the neutral; power up in " +
        num(inrush.staggerGroups) + " staggered group(s)";
    if (gen.ok)
        out += " and size the generator at " + num(gen.requiredNameplateKva) +
               " kVA nameplate";
    out += ". Suggestion only; applying it is an explicit operator action.";
    return out;
}

}  // namespace lumen::led11
