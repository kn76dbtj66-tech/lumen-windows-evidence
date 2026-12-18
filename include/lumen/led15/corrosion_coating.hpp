#pragma once
// LUMEN led15 -- LED-wall corrosion & coating planning (demo only).
// Models: ISO 9223-shaped corrosivity categories C1..CX with
// first-year planning rates per metal, power-law corrosion loss
// D = r*t^b and allowance life, coating dry-film life from an
// erosion rate, galvanic-pair potential-difference risk, Q10
// temperature acceleration, and sacrificial-anode cathodic
// protection (current demand, Faraday-style anode mass/life).
// Planning estimate only: NOT a corrosion certification and NOT a
// substitute for site exposure measurement, coating-manufacturer
// data or a corrosion engineer's sign-off. Rates below are
// documented planning midpoints, not measured values.
#include "lumen/led15/common.hpp"

namespace lumen::led15 {

enum class Corrosivity { C1, C2, C3, C4, C5, CX };
const char* toString(Corrosivity c);
std::optional<Corrosivity> parseCorrosivity(const std::string& s);

enum class Metal { CarbonSteel, Zinc, Aluminium, Stainless304, Copper };
const char* toString(Metal m);
// First-year corrosion rate planning midpoint (um/yr) by category.
// Stainless/copper use small planning values (pitting/crevice risk
// is NOT captured -- see galvanic/crevice issues in the plan).
double firstYearRateUmPerYear(Corrosivity c, Metal m);
// Power-law exponent b in D = r*t^b (planning values per metal).
double corrosionExponentB(Metal m);
// Metal loss (um) after years: r*t^b. 0 on invalid input.
double metalLossUm(double firstYearRateUm, double years, double exponentB);
// Inverse: years for loss to reach an allowance (um).
// nullopt on invalid input / zero rate (never consumed).
std::optional<double> allowanceLifeYears(double allowanceUm,
                                         double firstYearRateUm,
                                         double exponentB);
// Remaining thickness (mm) after loss, floored at 0.
double remainingThicknessMm(double thicknessMm, double lossUm);
// Section loss fraction (0..1) of a plate from one-sided loss.
double sectionLoss01(double thicknessMm, double lossUm);
// Q10 acceleration factor: 2^((T-Tref)/10). 0 on invalid input.
double temperatureAcceleration(double tempC, double refTempC = 20.0);

// Coating life (years): DFT(um) / erosion(um/yr). 0 on invalid.
double coatingLifeYears(double dryFilmUm, double erosionUmPerYear);
// Inverse: DFT (um) needed for a target life. 0 on invalid.
double requiredDryFilmUm(double targetYears, double erosionUmPerYear);
// Recoats needed within a horizon (first coat at t=0):
// ceil(horizon/life)-1, floored at 0. -1 on invalid input.
int recoatsInHorizon(double coatingLifeYearsValue, double horizonYears);

// Galvanic potential (V vs SCE, seawater planning values):
// Zn -1.03, Al -0.85, steel -0.61, Cu -0.36, SS304 passive -0.10.
double galvanicPotentialV(Metal m);
double galvanicDeltaV(Metal a, Metal b);  // |Ea-Eb|
enum class GalvanicRisk { Negligible, Low, Moderate, High, Severe };
const char* toString(GalvanicRisk r);
// Risk from delta-V, scaled by electrolyte severity 0..1
// (0=dry indoor, 1=marine splash): effective = delta*(0.25+0.75*s);
// thresholds 0.05/0.15/0.30/0.50 V.
GalvanicRisk galvanicRisk(Metal a, Metal b, double electrolyte01);

// Cathodic-protection current demand (A): area * density(mA/m2)/1000.
double cpCurrentDemandA(double areaM2, double currentDensityMaM2);
enum class AnodeMaterial { Zinc, Magnesium, AluminiumAlloy };
const char* toString(AnodeMaterial m);
// Electrochemical capacity planning values (Ah/kg):
// Zn 780, Mg 1100, Al alloy 2500.
double anodeCapacityAhPerKg(AnodeMaterial m);
// Anode mass (kg) for current over years at utilisation (0,1]:
// I*8760*years/(capacity*util). 0 on invalid input.
double requiredAnodeMassKg(double currentA, double years,
                           AnodeMaterial m, double utilisation01 = 0.85);
// Inverse: anode life (years) from installed mass.
// nullopt on invalid / zero current.
std::optional<double> anodeLifeYears(double massKg, double currentA,
                                     AnodeMaterial m,
                                     double utilisation01 = 0.85);
// Anodes needed: ceil(requiredMass / massPerAnode). -1 invalid.
int requiredAnodes(double requiredMassKg, double massPerAnodeKg);

struct CorrosionMember {
    std::string id = "FRAME1";
    Metal metal = Metal::CarbonSteel;
    Corrosivity category = Corrosivity::C3;
    double thicknessMm = 5.0;
    double allowanceMm = 1.0;       // sacrificial corrosion allowance
    double coatingDftUm = 240.0;    // 0 = uncoated
    double coatingErosionUmPerYear = 8.0;
    double targetYears = 25.0;
    double tempC = 20.0;            // mean surface temperature
    bool hasGalvanicMate = false;
    Metal galvanicMate = Metal::Aluminium;
    double electrolyte01 = 0.5;
    bool electricallyIsolated = false;  // isolation kit fitted
};
IssueList validateCorrosionMember(const CorrosionMember& m);

struct CorrosionMemberPlan {
    std::string id;
    bool ok = false;
    double firstYearRateUm = 0.0;   // incl. temperature acceleration
    double lossAtTargetUm = 0.0;
    std::optional<double> allowanceLifeYearsValue;
    double remainingMm = 0.0;
    double sectionLoss01Value = 0.0;
    double coatingLifeYearsValue = 0.0;  // 0 when uncoated
    int recoats = 0;
    double requiredDftUm = 0.0;     // for target life, no recoat
    GalvanicRisk galvanic = GalvanicRisk::Negligible;
    double galvanicDeltaVValue = 0.0;
    IssueList issues;
};

struct CorrosionPlan {
    bool ok = false;
    std::vector<CorrosionMemberPlan> members;  // input order
    double shortestAllowanceLifeYears = 0.0;   // min finite, 0 = none
    std::string shortestLifeMemberId;
    int totalRecoats = 0;
    GalvanicRisk worstGalvanic = GalvanicRisk::Negligible;
    IssueList issues;
};
CorrosionPlan planCorrosion(const std::vector<CorrosionMember>& members);

std::string corrosionCsv(const CorrosionPlan& plan);
std::string corrosionJson(const CorrosionPlan& plan);
std::string corrosionReportText(const CorrosionPlan& plan);
std::string explainCorrosionAI(const CorrosionPlan& plan);

}  // namespace lumen::led15
