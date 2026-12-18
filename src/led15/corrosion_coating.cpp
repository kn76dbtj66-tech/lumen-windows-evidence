// LUMEN led15 corrosion/coating implementation. Demo/planning only.
#include "lumen/led15/corrosion_coating.hpp"

#include <cctype>
#include <cmath>
#include <sstream>

namespace lumen::led15 {
namespace {
int catIndex(Corrosivity c) { return static_cast<int>(c); }
int metalIndex(Metal m) { return static_cast<int>(m); }
int riskRank(GalvanicRisk r) { return static_cast<int>(r); }
}  // namespace

const char* toString(Corrosivity c) {
    switch (c) {
        case Corrosivity::C1: return "C1";
        case Corrosivity::C2: return "C2";
        case Corrosivity::C3: return "C3";
        case Corrosivity::C4: return "C4";
        case Corrosivity::C5: return "C5";
        case Corrosivity::CX: return "CX";
    }
    return "C3";
}
std::optional<Corrosivity> parseCorrosivity(const std::string& s) {
    std::string t;
    for (char ch : s)
        if (!std::isspace(static_cast<unsigned char>(ch)))
            t += static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    if (t == "C1") return Corrosivity::C1;
    if (t == "C2") return Corrosivity::C2;
    if (t == "C3") return Corrosivity::C3;
    if (t == "C4") return Corrosivity::C4;
    if (t == "C5") return Corrosivity::C5;
    if (t == "CX") return Corrosivity::CX;
    return std::nullopt;
}
const char* toString(Metal m) {
    switch (m) {
        case Metal::CarbonSteel: return "carbon-steel";
        case Metal::Zinc: return "zinc";
        case Metal::Aluminium: return "aluminium";
        case Metal::Stainless304: return "stainless-304";
        case Metal::Copper: return "copper";
    }
    return "carbon-steel";
}
double firstYearRateUmPerYear(Corrosivity c, Metal m) {
    // Planning midpoints (um/yr), ISO 9223-shaped categories.
    // Rows: C1 C2 C3 C4 C5 CX. Cols: steel, zinc, aluminium,
    // stainless-304, copper.
    static constexpr double kRates[6][5] = {
        {0.5, 0.05, 0.02, 0.01, 0.05},
        {8.0, 0.5, 0.2, 0.05, 0.3},
        {35.0, 1.5, 0.8, 0.1, 0.8},
        {80.0, 3.0, 1.5, 0.2, 1.5},
        {200.0, 6.0, 3.0, 0.4, 3.0},
        {500.0, 15.0, 8.0, 1.0, 8.0},
    };
    return kRates[catIndex(c)][metalIndex(m)];
}
double corrosionExponentB(Metal m) {
    switch (m) {
        case Metal::CarbonSteel: return 0.65;
        case Metal::Zinc: return 0.80;
        case Metal::Aluminium: return 0.70;
        case Metal::Stainless304: return 0.50;
        case Metal::Copper: return 0.60;
    }
    return 0.65;
}
double metalLossUm(double rate, double years, double b) {
    if (!nonNegativeFinite(rate) || !nonNegativeFinite(years) ||
        !positiveFinite(b))
        return 0.0;
    return rate * std::pow(years, b);
}
std::optional<double> allowanceLifeYears(double allowanceUm, double rate,
                                         double b) {
    if (!nonNegativeFinite(allowanceUm) || !positiveFinite(rate) ||
        !positiveFinite(b))
        return std::nullopt;
    return std::pow(allowanceUm / rate, 1.0 / b);
}
double remainingThicknessMm(double thicknessMm, double lossUm) {
    if (!nonNegativeFinite(thicknessMm) || !nonNegativeFinite(lossUm))
        return 0.0;
    return std::max(0.0, thicknessMm - lossUm / 1000.0);
}
double sectionLoss01(double thicknessMm, double lossUm) {
    if (!positiveFinite(thicknessMm) || !nonNegativeFinite(lossUm)) return 0.0;
    return clamp01(lossUm / (thicknessMm * 1000.0));
}
double temperatureAcceleration(double tempC, double refC) {
    if (!std::isfinite(tempC) || !std::isfinite(refC)) return 0.0;
    return std::pow(2.0, (tempC - refC) / 10.0);
}
double coatingLifeYears(double dftUm, double erosion) {
    if (!nonNegativeFinite(dftUm) || !positiveFinite(erosion)) return 0.0;
    return dftUm / erosion;
}
double requiredDryFilmUm(double years, double erosion) {
    if (!nonNegativeFinite(years) || !positiveFinite(erosion)) return 0.0;
    return years * erosion;
}
int recoatsInHorizon(double life, double horizon) {
    if (!positiveFinite(life) || !nonNegativeFinite(horizon)) return -1;
    if (horizon <= 0.0) return 0;
    return std::max(0, static_cast<int>(std::ceil(horizon / life - 1e-12)) - 1);
}
double galvanicPotentialV(Metal m) {
    switch (m) {
        case Metal::Zinc: return -1.03;
        case Metal::Aluminium: return -0.85;
        case Metal::CarbonSteel: return -0.61;
        case Metal::Copper: return -0.36;
        case Metal::Stainless304: return -0.10;
    }
    return -0.61;
}
double galvanicDeltaV(Metal a, Metal b) {
    return std::abs(galvanicPotentialV(a) - galvanicPotentialV(b));
}
const char* toString(GalvanicRisk r) {
    switch (r) {
        case GalvanicRisk::Negligible: return "negligible";
        case GalvanicRisk::Low: return "low";
        case GalvanicRisk::Moderate: return "moderate";
        case GalvanicRisk::High: return "high";
        case GalvanicRisk::Severe: return "severe";
    }
    return "negligible";
}
GalvanicRisk galvanicRisk(Metal a, Metal b, double electrolyte01) {
    const double s = clamp01(electrolyte01);
    const double eff = galvanicDeltaV(a, b) * (0.25 + 0.75 * s);
    if (eff < 0.05) return GalvanicRisk::Negligible;
    if (eff < 0.15) return GalvanicRisk::Low;
    if (eff < 0.30) return GalvanicRisk::Moderate;
    if (eff < 0.50) return GalvanicRisk::High;
    return GalvanicRisk::Severe;
}
double cpCurrentDemandA(double areaM2, double densityMaM2) {
    if (!nonNegativeFinite(areaM2) || !nonNegativeFinite(densityMaM2))
        return 0.0;
    return areaM2 * densityMaM2 / 1000.0;
}
const char* toString(AnodeMaterial m) {
    switch (m) {
        case AnodeMaterial::Zinc: return "zinc";
        case AnodeMaterial::Magnesium: return "magnesium";
        case AnodeMaterial::AluminiumAlloy: return "aluminium-alloy";
    }
    return "zinc";
}
double anodeCapacityAhPerKg(AnodeMaterial m) {
    switch (m) {
        case AnodeMaterial::Zinc: return 780.0;
        case AnodeMaterial::Magnesium: return 1100.0;
        case AnodeMaterial::AluminiumAlloy: return 2500.0;
    }
    return 780.0;
}
double requiredAnodeMassKg(double currentA, double years, AnodeMaterial m,
                           double util) {
    if (!nonNegativeFinite(currentA) || !nonNegativeFinite(years) ||
        !finiteIn(util, 0.0, 1.0) || util == 0.0)
        return 0.0;
    return currentA * 8760.0 * years / (anodeCapacityAhPerKg(m) * util);
}
std::optional<double> anodeLifeYears(double massKg, double currentA,
                                     AnodeMaterial m, double util) {
    if (!nonNegativeFinite(massKg) || !positiveFinite(currentA) ||
        !finiteIn(util, 0.0, 1.0) || util == 0.0)
        return std::nullopt;
    return massKg * anodeCapacityAhPerKg(m) * util / (currentA * 8760.0);
}
int requiredAnodes(double requiredMassKg, double massPerAnodeKg) {
    if (!nonNegativeFinite(requiredMassKg) || !positiveFinite(massPerAnodeKg))
        return -1;
    if (requiredMassKg == 0.0) return 0;
    return std::max(
        1, static_cast<int>(std::ceil(requiredMassKg / massPerAnodeKg - 1e-12)));
}

IssueList validateCorrosionMember(const CorrosionMember& m) {
    IssueList issues;
    auto err = [&](const char* code, const char* msg) {
        addIssue(issues, Severity::Error, code, msg, m.id);
    };
    if (m.id.empty()) err("corr.id", "member id must not be empty");
    if (!positiveFinite(m.thicknessMm))
        err("corr.thickness", "thicknessMm must be > 0");
    if (!nonNegativeFinite(m.allowanceMm))
        err("corr.allowance", "allowanceMm must be >= 0");
    if (m.allowanceMm > m.thicknessMm)
        err("corr.allowanceGt", "allowanceMm exceeds thicknessMm");
    if (!nonNegativeFinite(m.coatingDftUm))
        err("corr.dft", "coatingDftUm must be >= 0");
    if (m.coatingDftUm > 0.0 && !positiveFinite(m.coatingErosionUmPerYear))
        err("corr.erosion", "coatingErosionUmPerYear must be > 0 when coated");
    if (!positiveFinite(m.targetYears))
        err("corr.target", "targetYears must be > 0");
    if (!finiteIn(m.tempC, -60.0, 120.0))
        err("corr.temp", "tempC must be in [-60,120]");
    if (!finiteIn(m.electrolyte01, 0.0, 1.0))
        err("corr.electrolyte", "electrolyte01 must be in [0,1]");
    return issues;
}

CorrosionPlan planCorrosion(const std::vector<CorrosionMember>& members) {
    CorrosionPlan plan;
    plan.ok = true;
    if (members.empty()) {
        addIssue(plan.issues, Severity::Error, "corr.empty",
                 "no corrosion members supplied");
        plan.ok = false;
        return plan;
    }
    for (const auto& m : members) {
        IssueList v = validateCorrosionMember(m);
        if (hasErrors(v)) {
            plan.ok = false;
            plan.issues.insert(plan.issues.end(), v.begin(), v.end());
            continue;
        }
        CorrosionMemberPlan mp;
        mp.id = m.id;
        mp.ok = true;
        const double accel = temperatureAcceleration(m.tempC);
        mp.firstYearRateUm =
            firstYearRateUmPerYear(m.category, m.metal) * accel;
        const double b = corrosionExponentB(m.metal);
        // Coating protects until it erodes through; bare-metal loss
        // then accrues for the remaining years (documented simplif.).
        mp.coatingLifeYearsValue =
            m.coatingDftUm > 0.0
                ? coatingLifeYears(m.coatingDftUm, m.coatingErosionUmPerYear)
                : 0.0;
        const double bareYears =
            std::max(0.0, m.targetYears - mp.coatingLifeYearsValue);
        mp.lossAtTargetUm = metalLossUm(mp.firstYearRateUm, bareYears, b);
        mp.allowanceLifeYearsValue = allowanceLifeYears(
            m.allowanceMm * 1000.0, mp.firstYearRateUm, b);
        if (mp.allowanceLifeYearsValue)
            *mp.allowanceLifeYearsValue += mp.coatingLifeYearsValue;
        mp.remainingMm = remainingThicknessMm(m.thicknessMm, mp.lossAtTargetUm);
        mp.sectionLoss01Value = sectionLoss01(m.thicknessMm, mp.lossAtTargetUm);
        mp.recoats = mp.coatingLifeYearsValue > 0.0
                         ? recoatsInHorizon(mp.coatingLifeYearsValue,
                                            m.targetYears)
                         : 0;
        mp.requiredDftUm =
            requiredDryFilmUm(m.targetYears, m.coatingErosionUmPerYear);
        if (m.hasGalvanicMate) {
            mp.galvanicDeltaVValue = galvanicDeltaV(m.metal, m.galvanicMate);
            mp.galvanic = m.electricallyIsolated
                              ? GalvanicRisk::Negligible
                              : galvanicRisk(m.metal, m.galvanicMate,
                                             m.electrolyte01);
        }
        if (mp.lossAtTargetUm > m.allowanceMm * 1000.0)
            addIssue(mp.issues, Severity::Error, "corr.allowanceExhausted",
                     "corrosion allowance exhausted before target life",
                     m.id);
        else if (mp.allowanceLifeYearsValue &&
                 *mp.allowanceLifeYearsValue < m.targetYears * 1.25)
            addIssue(mp.issues, Severity::Warning, "corr.thinLifeMargin",
                     "allowance life less than 1.25x target life", m.id);
        if (m.coatingDftUm == 0.0 &&
            (m.category == Corrosivity::C4 || m.category == Corrosivity::C5 ||
             m.category == Corrosivity::CX))
            addIssue(mp.issues, Severity::Warning, "corr.uncoatedHarsh",
                     "uncoated member in C4+ environment", m.id);
        if (mp.recoats > 0)
            addIssue(mp.issues, Severity::Info, "corr.recoat",
                     "coating needs recoat(s) within target life", m.id);
        if (riskRank(mp.galvanic) >= riskRank(GalvanicRisk::High))
            addIssue(mp.issues, Severity::Warning, "corr.galvanic",
                     "high galvanic risk: isolate the pair or change "
                     "fastener/mate material",
                     m.id);
        if (m.metal == Metal::Stainless304 &&
            (m.category == Corrosivity::C5 || m.category == Corrosivity::CX))
            addIssue(mp.issues, Severity::Warning, "corr.crevice",
                     "stainless-304 uniform rate hides pitting/crevice "
                     "risk in marine categories: consider 316/duplex",
                     m.id);
        if (mp.allowanceLifeYearsValue &&
            (plan.shortestLifeMemberId.empty() ||
             *mp.allowanceLifeYearsValue <
                 plan.shortestAllowanceLifeYears)) {
            plan.shortestAllowanceLifeYears = *mp.allowanceLifeYearsValue;
            plan.shortestLifeMemberId = m.id;
        }
        plan.totalRecoats += mp.recoats;
        if (riskRank(mp.galvanic) > riskRank(plan.worstGalvanic))
            plan.worstGalvanic = mp.galvanic;
        plan.issues.insert(plan.issues.end(), mp.issues.begin(),
                           mp.issues.end());
        plan.members.push_back(std::move(mp));
    }
    if (plan.members.empty()) plan.ok = false;
    if (hasErrors(plan.issues)) plan.ok = false;
    return plan;
}

std::string corrosionCsv(const CorrosionPlan& plan) {
    std::ostringstream o;
    o << "member,ok,firstYearRateUm,lossAtTargetUm,allowanceLifeYears,"
         "remainingMm,sectionLoss01,coatingLifeYears,recoats,"
         "requiredDftUm,galvanic,galvanicDeltaV\n";
    for (const auto& m : plan.members)
        o << csvField(m.id) << ',' << (m.ok ? 1 : 0) << ','
          << num(m.firstYearRateUm) << ',' << num(m.lossAtTargetUm) << ','
          << (m.allowanceLifeYearsValue ? num(*m.allowanceLifeYearsValue)
                                        : std::string())
          << ',' << num(m.remainingMm) << ',' << num(m.sectionLoss01Value)
          << ',' << num(m.coatingLifeYearsValue) << ',' << m.recoats << ','
          << num(m.requiredDftUm) << ',' << toString(m.galvanic) << ','
          << num(m.galvanicDeltaVValue) << '\n';
    return o.str();
}
std::string corrosionJson(const CorrosionPlan& plan) {
    std::ostringstream o;
    o << "{\"ok\":" << (plan.ok ? "true" : "false")
      << ",\"shortestAllowanceLifeYears\":"
      << num(plan.shortestAllowanceLifeYears)
      << ",\"shortestLifeMemberId\":\""
      << jsonEscape(plan.shortestLifeMemberId)
      << "\",\"totalRecoats\":" << plan.totalRecoats
      << ",\"worstGalvanic\":\"" << toString(plan.worstGalvanic)
      << "\",\"members\":[";
    bool first = true;
    for (const auto& m : plan.members) {
        if (!first) o << ',';
        first = false;
        o << "{\"id\":\"" << jsonEscape(m.id)
          << "\",\"lossAtTargetUm\":" << num(m.lossAtTargetUm)
          << ",\"remainingMm\":" << num(m.remainingMm)
          << ",\"recoats\":" << m.recoats << ",\"galvanic\":\""
          << toString(m.galvanic) << "\"}";
    }
    o << "]}";
    return o.str();
}
std::string corrosionReportText(const CorrosionPlan& plan) {
    std::ostringstream o;
    o << "LUMEN LED corrosion/coating plan (demo, planning only)\n";
    for (const auto& m : plan.members)
        o << "- " << m.id << ": loss at target " << num(m.lossAtTargetUm)
          << " um, remaining " << num(m.remainingMm)
          << " mm, coating life " << num(m.coatingLifeYearsValue)
          << " yr, recoats " << m.recoats << ", galvanic "
          << toString(m.galvanic) << "\n";
    for (const auto& i : plan.issues)
        o << "[" << toString(i.severity) << "] " << i.code << " "
          << i.subjectId << ": " << i.message << "\n";
    o << "Planning midpoints only, not a corrosion certification; site "
         "exposure data + corrosion engineer govern.\n";
    return o.str();
}
std::string explainCorrosionAI(const CorrosionPlan& plan) {
    std::ostringstream o;
    o << "Corrosion: shortest allowance life "
      << num(plan.shortestAllowanceLifeYears) << " years ("
      << (plan.shortestLifeMemberId.empty() ? "-"
                                            : plan.shortestLifeMemberId)
      << "), " << plan.totalRecoats
      << " recoat(s) in horizon, worst galvanic risk "
      << toString(plan.worstGalvanic)
      << ". Suggestion (preview only): raise DFT or galvanise the "
         "shortest-life member first. Planning midpoints only, not a "
         "corrosion certification; site data and a corrosion engineer "
         "govern. No output is enabled in demo mode.";
    return o.str();
}

}  // namespace lumen::led15
