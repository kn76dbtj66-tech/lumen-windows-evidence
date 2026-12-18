#pragma once
// Photometric aging & lifetime (demo-mode planning arithmetic): exponential
// lumen depreciation anchored on an L70 rating, Arrhenius temperature
// acceleration, junction-temperature derating, uneven-aging compensation
// gains, colour-shift growth and a replacement forecast. Complements led6
// (Weibull failure / wear-levelling rotation): this layer is about how
// bright and how colour-true the wall stays, not when units fail outright.
// Lifetimes and activation energies are caller-supplied planning values.
#include "lumen/led10/common.hpp"

namespace lumen::led10 {

// ------------------------------------------------- lumen depreciation
// L(t) = exp(-alpha*t) with alpha fixed by the L70 rating, so
// maintenanceAt(l70, l70) == 0.70 exactly. Invalid input -> 0 / nullopt.
double alphaFromL70(double l70Hours);
double maintenanceAt(double hours, double l70Hours);  // 0..1 fraction
// Hours until maintenance falls to `fraction` (0 < fraction <= 1).
std::optional<double> hoursToMaintenance(double fraction, double l70Hours);

// ------------------------------------------------------------ Arrhenius
// Acceleration factor of stressC relative to useC:
// AF = exp(Ea/k * (1/Tuse - 1/Tstress)), T in kelvin, Ea in eV,
// k = 8.617333262e-5 eV/K. AF > 1 when stress is hotter than use.
double arrheniusFactor(double activationEnergyEv, double useC, double stressC);
// Hours at stressC expressed as equivalent hours at referenceC.
double equivalentHours(double hoursAtStress, double activationEnergyEv,
                       double referenceC, double stressC);

// ------------------------------------------- junction temp / derating
struct ThermalSpec {
    double ambientC = 25.0;
    double electricalWatts = 800.0;       // per cabinet at full drive
    double opticalEfficiency01 = 0.20;    // fraction leaving as light
    double thermalResistanceCperW = 0.05; // junction-to-ambient, cabinet
    double junctionLimitC = 105.0;
};
IssueList validateThermal(const ThermalSpec& spec);
// Tj = ambient + electrical*(1-efficiency)*Rth. Invalid spec -> 0.
double junctionTempC(const ThermalSpec& spec);
// Largest electrical power keeping Tj at the limit; nullopt if ambient
// alone is already at/above the limit (no drive level can fix that).
std::optional<double> maxElectricalWatts(const ThermalSpec& spec);
struct DerateReport {
    bool ok = false;
    double junctionAtFullC = 0.0;
    double headroomC = 0.0;        // limit - Tj at full drive (neg = over)
    double allowedWatts = 0.0;     // min(full, maxElectricalWatts)
    double driveFraction = 0.0;    // allowed/full, capped at 1
    bool derated = false;          // driveFraction < 1
    IssueList issues;
};
// Drive power is modelled proportional to drive level (documented
// simplification); derating below 0.5 raises a warning issue.
DerateReport deratingFor(const ThermalSpec& spec);

// ------------------------------------------ uneven-aging compensation
struct CabinetAge {
    std::string id;
    double usageHours = 0.0;
    double l70Hours = 0.0;  // <= 0 = use the plan-wide default
};
struct CompensationEntry {
    std::string id;
    double maintenance = 0.0;  // uncompensated fraction of new
    double gain = 0.0;         // multiplier to apply (may exceed 1 = boost)
    double achieved = 0.0;     // maintenance * gain
};
struct CompensationPlan {
    bool ok = false;
    std::vector<CompensationEntry> entries;  // input order
    double targetMaintenance = 0.0;  // common level everyone is matched to
    double headroomLoss = 0.0;       // 1 - target (brightness given up)
    double residualSpread = 0.0;     // max-min achieved after gains
    std::size_t boosted = 0;         // cabinets driven above nominal
    IssueList issues;
};
// Matches every cabinet to target = minMaintenance * maxBoost (maxBoost
// >= 1; 1 = dim-only, the safe default). Boosting the oldest cabinet
// recovers headroom but accelerates its aging -- flagged as an issue.
// Duplicate ids and invalid rows are excluded and reported; gains below
// minGainWarn flag a cabinet so new it must be dimmed hard to match.
CompensationPlan planCompensation(const std::vector<CabinetAge>& cabinets,
                                  double defaultL70Hours,
                                  double maxBoost = 1.0,
                                  double minGainWarn = 0.85);

// --------------------------------------------------------- colour shift
enum class ShiftModel { Sqrt, Linear };
const char* toString(ShiftModel m);
// delta-u'v' growth: ratePer1000h * sqrt(hours/1000) (diffusion-like,
// default) or ratePer1000h * hours/1000. Invalid input -> 0.
double colourShiftAt(double hours, double ratePer1000h,
                     ShiftModel model = ShiftModel::Sqrt);
// Hours until delta-u'v' reaches threshold; nullopt on invalid input.
std::optional<double> hoursToColourShift(double threshold,
                                         double ratePer1000h,
                                         ShiftModel model = ShiftModel::Sqrt);

// -------------------------------------------------- replacement forecast
struct LifetimeUnit {
    std::string id;
    double installDay = 0.0;     // epoch days (timezone-free, led5/led9 style)
    double hoursPerDay = 12.0;
    double alreadyHours = 0.0;   // accumulated equivalent hours so far
    double l70Hours = 50000.0;
    double equivFactor = 1.0;    // Arrhenius/stress multiplier on new hours
};
struct ReplacementEntry {
    std::string id;
    double replacementDay = 0.0;  // epoch day maintenance hits the target
    double daysFromNow = 0.0;     // negative = already past target
    bool overdue = false;
    bool dueWithinHorizon = false;
};
struct ReplacementForecast {
    bool ok = false;
    std::vector<ReplacementEntry> entries;  // soonest first, ties by id
    std::size_t overdue = 0, dueWithinHorizon = 0;
    IssueList issues;
};
// Remaining equivalent hours = hoursToMaintenance(target) - alreadyHours;
// calendar days = remaining / (hoursPerDay * equivFactor). Invalid units
// are excluded and reported, never silently forecast.
ReplacementForecast forecastReplacements(
    const std::vector<LifetimeUnit>& units, double targetMaintenance,
    double nowDay, double horizonDays);

std::string compensationCsv(const CompensationPlan& plan);
std::string agingJson(const CompensationPlan& plan,
                      const ReplacementForecast& forecast,
                      const DerateReport& derate);
std::string agingReport(const CompensationPlan& plan,
                        const ReplacementForecast& forecast,
                        const DerateReport& derate);
std::string explainAgingAI(const CompensationPlan& plan,
                           const ReplacementForecast& forecast,
                           const DerateReport& derate);

}  // namespace lumen::led10
