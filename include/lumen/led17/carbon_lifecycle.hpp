#pragma once
// LUMEN led17 -- LED-wall whole-life carbon planning (demo).
// Models: embodied carbon of a material bill of materials, transport
// by mode (t*km factors), operational carbon with a geometrically
// decarbonising grid, end-of-life fate credits/charges, phase shares,
// intensity per m2-year and per viewer-hour, carbon payback vs a
// baseline, abatement cost and offset cost. Distinct from led7's
// per-show energy/carbon advisory: this is cradle-to-grave over the
// asset life. Built-in factors are ILLUSTRATIVE planning defaults,
// not EPD/LCA database values -- override with supplier EPDs for any
// real reporting. Not an LCA, EPD or regulatory disclosure.
#include "lumen/led17/common.hpp"

namespace lumen::led17 {

enum class CarbonMaterial {
    AluminiumPrimary, AluminiumRecycled, Steel, Copper,
    PcbFr4, PlasticAbs, Glass, LedPackage
};
const char* toString(CarbonMaterial m);
std::optional<CarbonMaterial> parseCarbonMaterial(const std::string& s);
// Illustrative embodied factor (kgCO2e per kg material).
double embodiedFactorKgPerKg(CarbonMaterial m);
// Embodied carbon (kgCO2e); factorOverride >= 0 replaces the default.
double embodiedKg(double massKg, CarbonMaterial m,
                  double factorOverrideKgPerKg = -1.0);

enum class TransportMode { Van, Truck, Rail, SeaFreight, AirFreight };
const char* toString(TransportMode m);
std::optional<TransportMode> parseTransportMode(const std::string& s);
// Illustrative factor (kgCO2e per tonne-km).
double transportFactorKgPerTonneKm(TransportMode m);
double transportKg(double massKg, double distanceKm, TransportMode mode,
                   double factorOverride = -1.0);
// Exact inverse: distance (km) that spends a carbon budget.
std::optional<double> maxDistanceKm(double massKg, double budgetKg,
                                    TransportMode mode);

// Operational energy/carbon.
double annualEnergyKwh(double avgPowerKw, double hoursPerDay,
                       double daysPerYear = 365.0);
double operationalKg(double energyKwh, double gridKgPerKwh);
// Lifetime operational carbon with grid intensity falling by
// decarbonisation01 per year (geometric series, closed form).
double lifetimeOperationalKg(double annualKwh, double gridKgPerKwhYear0,
                             double decarbonisation01PerYear, double years);
// Exact inverse: years until cumulative operational carbon reaches a
// budget under the same decarbonising grid. nullopt when the budget
// exceeds the infinite-horizon total or input invalid.
std::optional<double> yearsToCarbonBudget(double annualKwh,
                                          double gridKgPerKwhYear0,
                                          double decarbonisation01PerYear,
                                          double budgetKg);

enum class EolFate { Reuse, Recycle, Incinerate, Landfill };
const char* toString(EolFate f);
// Illustrative end-of-life factor (kgCO2e per kg; negative = credit
// for avoided production, a modelling choice to disclose).
double eolFactorKgPerKg(EolFate f);
double eolKg(double massKg, EolFate fate);
// Weighted fate mix; shares must each be in [0,1] and sum <= 1
// (remainder treated as landfill). 0 on invalid input.
double eolWeightedKg(double massKg, double reuse01, double recycle01,
                     double incinerate01, double landfill01);

// Intensities and payback. 0 / nullopt on invalid input.
double intensityKgPerM2Year(double totalKg, double areaM2, double years);
double intensityGramsPerViewerHour(double totalKg, double viewersPerHour,
                                   double operatingHoursTotal);
// Years for annual savings (vs baseline) to repay upfront carbon.
std::optional<double> carbonPaybackYears(double upfrontKg,
                                         double annualSavingKg);
// Annual saving needed to pay back within a target period (inverse).
std::optional<double> requiredAnnualSavingKg(double upfrontKg,
                                             double targetYears);
// Abatement cost (currency per tonne CO2e saved); negative when the
// measure saves money. nullopt when nothing is saved.
std::optional<double> abatementCostPerTonne(double extraCost,
                                            double savedKg);
// Offset purchase cost for a quantity at a per-tonne price.
double offsetCost(double kg, double pricePerTonne);

struct CarbonAsset {
    std::string id = "WALL1";
    double areaM2 = 40.0;
    double lifeYears = 10.0;
    // Bill of materials (kg).
    double aluminiumKg = 600.0;
    double aluminiumRecycledShare01 = 0.5;
    double steelKg = 400.0;
    double copperKg = 60.0;
    double pcbKg = 120.0;
    double plasticKg = 200.0;
    double glassKg = 80.0;
    double ledPackageKg = 40.0;
    // Transport of the whole asset.
    TransportMode transportMode = TransportMode::Truck;
    double transportDistanceKm = 800.0;
    // Operation.
    double avgPowerKw = 6.0;
    double hoursPerDay = 12.0;
    double gridKgPerKwh = 0.25;
    double gridDecarbonisation01PerYear = 0.05;
    // End of life shares (remainder = landfill).
    double eolReuse01 = 0.1;
    double eolRecycle01 = 0.6;
    double eolIncinerate01 = 0.1;
    // Baseline comparison (e.g. previous wall / alternative tech).
    double baselineAnnualKg = 9000.0;
    double viewersPerHour = 200.0;
    double carbonBudgetKgPerM2Year = 160.0;
};
IssueList validateCarbonAsset(const CarbonAsset& a);

struct CarbonAssetPlan {
    std::string id;
    bool ok = false;
    double totalMassKg = 0.0;
    double embodiedKgValue = 0.0;
    double transportKgValue = 0.0;
    double operationalKgValue = 0.0;  // whole life
    double eolKgValue = 0.0;
    double totalKg = 0.0;
    double operationalShare01 = 0.0;
    double intensityKgPerM2YearValue = 0.0;
    double gramsPerViewerHour = 0.0;
    std::optional<double> paybackYears;  // vs baseline annual saving
};
struct CarbonPlan {
    bool ok = false;
    std::vector<CarbonAssetPlan> assets;  // valid assets, input order
    std::string worstAssetId;             // highest intensity
    double totalKg = 0.0;
    IssueList issues;
};
CarbonPlan planCarbon(const std::vector<CarbonAsset>& assets);
std::string carbonCsv(const CarbonPlan& plan);
std::string carbonJson(const CarbonPlan& plan);
std::string carbonReportText(const CarbonPlan& plan);
std::string explainCarbonAI(const CarbonPlan& plan);

}  // namespace lumen::led17
