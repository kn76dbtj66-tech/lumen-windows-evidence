// LUMEN led15 snow/ice implementation. Demo/planning only.
#include "lumen/led15/snow_ice.hpp"

#include <cmath>
#include <sstream>

namespace lumen::led15 {
namespace {
constexpr double kG = 9.80665;
bool badId(const std::string& id) { return id.empty(); }
}  // namespace

const char* toString(IceKind k) {
    switch (k) {
        case IceKind::Glaze: return "glaze";
        case IceKind::Rime: return "rime";
        case IceKind::WetSnow: return "wet-snow";
    }
    return "glaze";
}
double iceDensityKgM3(IceKind k) {
    switch (k) {
        case IceKind::Glaze: return 917.0;
        case IceKind::Rime: return 600.0;
        case IceKind::WetSnow: return 400.0;
    }
    return 917.0;
}
double snowShapeFactorMu(double slopeDeg) {
    if (!finiteIn(slopeDeg, 0.0, 90.0)) return 0.0;
    if (slopeDeg <= 30.0) return 0.8;
    if (slopeDeg >= 60.0) return 0.0;
    return 0.8 * (60.0 - slopeDeg) / 30.0;
}
double roofSnowLoadKpa(double sg, double mu, double ce, double ct) {
    if (!nonNegativeFinite(sg) || !nonNegativeFinite(mu) ||
        !positiveFinite(ce) || !positiveFinite(ct))
        return 0.0;
    return mu * ce * ct * sg;
}
double driftSnowLoadKpa(double roof, double factor) {
    if (!nonNegativeFinite(roof) || !positiveFinite(factor)) return 0.0;
    return roof * factor;
}
std::optional<double> maxGroundSnowKpa(double rated, double mu, double ce,
                                       double ct) {
    if (!positiveFinite(rated) || !nonNegativeFinite(mu) ||
        !positiveFinite(ce) || !positiveFinite(ct))
        return std::nullopt;
    const double k = mu * ce * ct;
    if (k <= 0.0) return std::nullopt;  // unbounded: ambiguous
    return rated / k;
}
double icePressurePa(double thicknessMm, IceKind kind) {
    if (!nonNegativeFinite(thicknessMm)) return 0.0;
    return iceDensityKgM3(kind) * kG * thicknessMm / 1000.0;
}
std::optional<double> iceThicknessMmForPressure(double pa, IceKind kind) {
    if (!nonNegativeFinite(pa)) return std::nullopt;
    return pa * 1000.0 / (iceDensityKgM3(kind) * kG);
}
double iceMassKg(double areaM2, double thicknessMm, IceKind kind) {
    if (!nonNegativeFinite(areaM2) || !nonNegativeFinite(thicknessMm))
        return 0.0;
    return areaM2 * thicknessMm / 1000.0 * iceDensityKgM3(kind);
}
double snowMassKg(double loadKpa, double areaM2) {
    if (!nonNegativeFinite(loadKpa) || !nonNegativeFinite(areaM2)) return 0.0;
    return loadKpa * 1000.0 * areaM2 / kG;
}
double meltEnergyKwh(double massKg, double belowZeroC) {
    if (!nonNegativeFinite(massKg) || !nonNegativeFinite(belowZeroC))
        return 0.0;
    const double joules = massKg * (2100.0 * belowZeroC + 334000.0);
    return joules / 3.6e6;
}
double deicingPowerW(double massKg, double hours, double eff,
                     double belowZeroC) {
    if (!positiveFinite(hours) || !finiteIn(eff, 0.0, 1.0) || eff == 0.0)
        return 0.0;
    const double kwh = meltEnergyKwh(massKg, belowZeroC);
    if (kwh <= 0.0 && massKg > 0.0) return 0.0;
    return kwh * 1000.0 / (hours * eff);
}
std::optional<double> meltTimeHours(double massKg, double heaterW, double eff,
                                    double belowZeroC) {
    if (!nonNegativeFinite(massKg) || !positiveFinite(heaterW) ||
        !finiteIn(eff, 0.0, 1.0) || eff == 0.0 ||
        !nonNegativeFinite(belowZeroC))
        return std::nullopt;
    return meltEnergyKwh(massKg, belowZeroC) * 1000.0 / (heaterW * eff);
}
double slidingSnowForceN(double massKg, double slopeDeg, double muF) {
    if (!nonNegativeFinite(massKg) || !finiteIn(slopeDeg, 0.0, 90.0) ||
        !nonNegativeFinite(muF))
        return 0.0;
    const double r = degToRad(slopeDeg);
    return std::max(0.0, massKg * kG * (std::sin(r) - muF * std::cos(r)));
}
double snowGuardLineLoadNPerM(double massKg, double slopeDeg, double muF,
                              double widthM, double safety) {
    if (!positiveFinite(widthM) || !positiveFinite(safety)) return 0.0;
    return slidingSnowForceN(massKg, slopeDeg, muF) * safety / widthM;
}
std::optional<double> criticalSlidingSlopeDeg(double muF) {
    if (!nonNegativeFinite(muF)) return std::nullopt;
    return radToDeg(std::atan(muF));
}

IssueList validateSnowZone(const SnowZone& z) {
    IssueList issues;
    auto err = [&](const char* code, const char* msg) {
        addIssue(issues, Severity::Error, code, msg, z.id);
    };
    if (badId(z.id)) err("snow.id", "zone id must not be empty");
    if (!positiveFinite(z.areaM2)) err("snow.area", "areaM2 must be > 0");
    if (!positiveFinite(z.widthM)) err("snow.width", "widthM must be > 0");
    if (!finiteIn(z.slopeDeg, 0.0, 90.0))
        err("snow.slope", "slopeDeg must be in [0,90]");
    if (!nonNegativeFinite(z.groundSnowKpa))
        err("snow.ground", "groundSnowKpa must be >= 0");
    if (!positiveFinite(z.exposureCe)) err("snow.ce", "exposureCe must be > 0");
    if (!positiveFinite(z.thermalCt)) err("snow.ct", "thermalCt must be > 0");
    if (!positiveFinite(z.driftFactor))
        err("snow.drift", "driftFactor must be > 0");
    if (!nonNegativeFinite(z.iceThicknessMm))
        err("snow.ice", "iceThicknessMm must be >= 0");
    if (!positiveFinite(z.ratedLoadKpa))
        err("snow.rated", "ratedLoadKpa must be > 0");
    if (!nonNegativeFinite(z.frictionMu))
        err("snow.friction", "frictionMu must be >= 0");
    if (!nonNegativeFinite(z.installedHeaterW))
        err("snow.heater", "installedHeaterW must be >= 0");
    if (!positiveFinite(z.targetMeltHours))
        err("snow.meltHours", "targetMeltHours must be > 0");
    if (!finiteIn(z.heaterEfficiency01, 0.0, 1.0) ||
        z.heaterEfficiency01 == 0.0)
        err("snow.efficiency", "heaterEfficiency01 must be in (0,1]");
    if (!nonNegativeFinite(z.startBelowZeroC))
        err("snow.belowZero", "startBelowZeroC must be >= 0");
    return issues;
}

SnowPlan planSnow(const std::vector<SnowZone>& zones) {
    SnowPlan plan;
    plan.ok = true;
    if (zones.empty()) {
        addIssue(plan.issues, Severity::Error, "snow.empty",
                 "no snow zones supplied");
        plan.ok = false;
        return plan;
    }
    for (const auto& z : zones) {
        IssueList v = validateSnowZone(z);
        if (hasErrors(v)) {
            plan.ok = false;
            plan.issues.insert(plan.issues.end(), v.begin(), v.end());
            continue;  // invalid zone excluded, never half-planned
        }
        SnowZonePlan zp;
        zp.id = z.id;
        zp.ok = true;
        zp.shapeMu = snowShapeFactorMu(z.slopeDeg);
        zp.roofLoadKpa =
            roofSnowLoadKpa(z.groundSnowKpa, zp.shapeMu, z.exposureCe,
                            z.thermalCt);
        zp.driftLoadKpa = driftSnowLoadKpa(zp.roofLoadKpa, z.driftFactor);
        zp.iceLoadKpa = icePressurePa(z.iceThicknessMm, z.iceKind) / 1000.0;
        zp.totalLoadKpa = zp.driftLoadKpa + zp.iceLoadKpa;
        zp.utilisation01 = zp.totalLoadKpa / z.ratedLoadKpa;
        zp.snowMassKgValue = snowMassKg(zp.driftLoadKpa, z.areaM2);
        zp.iceMassKgValue = iceMassKg(z.areaM2, z.iceThicknessMm, z.iceKind);
        zp.meltEnergyKwhValue =
            meltEnergyKwh(zp.iceMassKgValue, z.startBelowZeroC);
        zp.requiredHeaterW = deicingPowerW(zp.iceMassKgValue,
                                           z.targetMeltHours,
                                           z.heaterEfficiency01,
                                           z.startBelowZeroC);
        zp.meltTimeHoursValue = meltTimeHours(zp.iceMassKgValue,
                                              z.installedHeaterW,
                                              z.heaterEfficiency01,
                                              z.startBelowZeroC);
        const double slideMass = zp.snowMassKgValue + zp.iceMassKgValue;
        zp.slidingForceN =
            slidingSnowForceN(slideMass, z.slopeDeg, z.frictionMu);
        zp.guardLineLoadNPerM = snowGuardLineLoadNPerM(
            slideMass, z.slopeDeg, z.frictionMu, z.widthM);
        if (zp.utilisation01 > 1.0)
            addIssue(zp.issues, Severity::Error, "snow.overRated",
                     "snow+ice load exceeds rated load", z.id);
        else if (zp.utilisation01 > 0.85)
            addIssue(zp.issues, Severity::Warning, "snow.nearRated",
                     "snow+ice load above 85% of rating", z.id);
        if (z.driftFactor > 1.0 && zp.driftLoadKpa > zp.roofLoadKpa)
            addIssue(zp.issues, Severity::Info, "snow.drift",
                     "drift surcharge governs over uniform roof load", z.id);
        if (zp.requiredHeaterW > z.installedHeaterW)
            addIssue(zp.issues, Severity::Warning, "snow.heaterUndersized",
                     "installed de-icing heater below required power", z.id);
        if (zp.slidingForceN > 0.0)
            addIssue(zp.issues, Severity::Warning, "snow.sliding",
                     "snow/ice can slide: fit guards rated for the line "
                     "load and keep the fall zone clear",
                     z.id);
        if (z.slopeDeg >= 60.0 && z.iceThicknessMm > 0.0)
            addIssue(zp.issues, Severity::Info, "snow.steepIce",
                     "steep face sheds snow (mu=0) but ice adhesion load "
                     "still applies",
                     z.id);
        if (zp.utilisation01 > plan.worstUtilisation01) {
            plan.worstUtilisation01 = zp.utilisation01;
            plan.worstZoneId = z.id;
        }
        plan.totalSnowMassKg += zp.snowMassKgValue;
        plan.totalIceMassKg += zp.iceMassKgValue;
        plan.totalRequiredHeaterW += zp.requiredHeaterW;
        plan.totalInstalledHeaterW += z.installedHeaterW;
        plan.issues.insert(plan.issues.end(), zp.issues.begin(),
                           zp.issues.end());
        plan.zones.push_back(std::move(zp));
    }
    if (plan.zones.empty()) plan.ok = false;
    if (hasErrors(plan.issues)) plan.ok = false;
    return plan;
}

std::string snowCsv(const SnowPlan& plan) {
    std::ostringstream o;
    o << "zone,ok,shapeMu,roofKpa,driftKpa,iceKpa,totalKpa,utilisation,"
         "snowMassKg,iceMassKg,meltKwh,requiredHeaterW,meltHours,"
         "slidingN,guardNPerM\n";
    for (const auto& z : plan.zones) {
        o << csvField(z.id) << ',' << (z.ok ? 1 : 0) << ',' << num(z.shapeMu)
          << ',' << num(z.roofLoadKpa) << ',' << num(z.driftLoadKpa) << ','
          << num(z.iceLoadKpa) << ',' << num(z.totalLoadKpa) << ','
          << num(z.utilisation01) << ',' << num(z.snowMassKgValue) << ','
          << num(z.iceMassKgValue) << ',' << num(z.meltEnergyKwhValue)
          << ',' << num(z.requiredHeaterW) << ','
          << (z.meltTimeHoursValue ? num(*z.meltTimeHoursValue)
                                   : std::string())
          << ',' << num(z.slidingForceN) << ',' << num(z.guardLineLoadNPerM)
          << '\n';
    }
    return o.str();
}
std::string snowJson(const SnowPlan& plan) {
    std::ostringstream o;
    o << "{\"ok\":" << (plan.ok ? "true" : "false")
      << ",\"worstUtilisation01\":" << num(plan.worstUtilisation01)
      << ",\"worstZoneId\":\"" << jsonEscape(plan.worstZoneId)
      << "\",\"totalSnowMassKg\":" << num(plan.totalSnowMassKg)
      << ",\"totalIceMassKg\":" << num(plan.totalIceMassKg)
      << ",\"totalRequiredHeaterW\":" << num(plan.totalRequiredHeaterW)
      << ",\"totalInstalledHeaterW\":" << num(plan.totalInstalledHeaterW)
      << ",\"zones\":[";
    bool first = true;
    for (const auto& z : plan.zones) {
        if (!first) o << ',';
        first = false;
        o << "{\"id\":\"" << jsonEscape(z.id)
          << "\",\"totalLoadKpa\":" << num(z.totalLoadKpa)
          << ",\"utilisation01\":" << num(z.utilisation01)
          << ",\"requiredHeaterW\":" << num(z.requiredHeaterW)
          << ",\"guardLineLoadNPerM\":" << num(z.guardLineLoadNPerM) << '}';
    }
    o << "],\"issues\":[";
    first = true;
    for (const auto& i : plan.issues) {
        if (!first) o << ',';
        first = false;
        o << "{\"severity\":\"" << toString(i.severity) << "\",\"code\":\""
          << jsonEscape(i.code) << "\",\"subjectId\":\""
          << jsonEscape(i.subjectId) << "\"}";
    }
    o << "]}";
    return o.str();
}
std::string snowReportText(const SnowPlan& plan) {
    std::ostringstream o;
    o << "LUMEN LED snow/ice plan (demo, planning only)\n";
    o << "ok=" << (plan.ok ? "yes" : "no")
      << " worst utilisation=" << num(plan.worstUtilisation01) << " ("
      << plan.worstZoneId << ")\n";
    for (const auto& z : plan.zones)
        o << "- " << z.id << ": total " << num(z.totalLoadKpa)
          << " kPa, utilisation " << num(z.utilisation01) << ", ice "
          << num(z.iceMassKgValue) << " kg, heater "
          << num(z.requiredHeaterW) << " W required, guard "
          << num(z.guardLineLoadNPerM) << " N/m\n";
    for (const auto& i : plan.issues)
        o << "[" << toString(i.severity) << "] " << i.code << " "
          << i.subjectId << ": " << i.message << "\n";
    o << "Not a structural certification; qualified engineer + local "
         "snow code required.\n";
    return o.str();
}
std::string explainSnowAI(const SnowPlan& plan) {
    std::ostringstream o;
    o << "Snow/ice: worst zone " << (plan.worstZoneId.empty() ? "-" : plan.worstZoneId)
      << " at " << num(plan.worstUtilisation01 * 100.0)
      << "% of its rated load; total ice " << num(plan.totalIceMassKg)
      << " kg needs " << num(plan.totalRequiredHeaterW)
      << " W of de-icing heat vs " << num(plan.totalInstalledHeaterW)
      << " W installed. ";
    if (plan.worstUtilisation01 > 1.0)
        o << "Suggestion (preview only): raise the rating, reduce drift "
             "accumulation, or clear snow before the design event. ";
    o << "Planning estimate only, not a structural certification; a "
         "qualified engineer and the local snow code govern. No output "
         "is enabled in demo mode.";
    return o.str();
}

}  // namespace lumen::led15
