// LUMEN led17 tests: soiling/cleaning, carbon lifecycle, heat
// microclimate. Self-contained harness (no gtest), same style as
// tests/led16.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/led17/*.cpp
//        tests/led17/main.cpp -o /tmp/led17_tests
#include "lumen/led17/led17.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::led17;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ": " << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ": " << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

static bool hasCode(const IssueList& issues, const std::string& code) {
    for (const auto& i : issues)
        if (i.code == code) return true;
    return false;
}
static bool contains(const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
}
static const double kNaN = std::numeric_limits<double>::quiet_NaN();

// ----------------------------------------------------------------- soil
static void testSoilingMath() {
    CHECK_NEAR(depositionRateGPerM2Day(SoilingEnvironment::Urban), 0.05, 1e-12);
    CHECK(depositionRateGPerM2Day(SoilingEnvironment::DesertDust) >
          depositionRateGPerM2Day(SoilingEnvironment::Industrial));
    CHECK(depositionRateGPerM2Day(SoilingEnvironment::IndoorClean) <
          depositionRateGPerM2Day(SoilingEnvironment::IndoorPublic));
    CHECK(std::string(toString(SoilingEnvironment::CoastalSalt)) ==
          "coastal-salt");
    CHECK(parseSoilingEnvironment("desert-dust") ==
          SoilingEnvironment::DesertDust);
    CHECK(!parseSoilingEnvironment("moon"));
    CHECK_NEAR(depositedMassGPerM2(0.05, 30.0), 1.5, 1e-12);
    CHECK(depositedMassGPerM2(-1.0, 30.0) == 0.0);
    CHECK_NEAR(soilingLoss01(2.0), 0.221242, 1e-6);  // 63% of maxLoss
    CHECK(soilingLoss01(0.0) == 0.0);
    CHECK(soilingLoss01(1e6) <= 0.35);  // saturates at maxLoss
    CHECK(soilingLoss01(1.0, 0.0) == 0.0);   // invalid curve
    CHECK(soilingLoss01(1.0, 0.35, 0.0) == 0.0);
    CHECK_NEAR(soilingLossAfterDays01(0.05, 30.0), 0.184672, 1e-6);
    CHECK_NEAR(*daysToLoss01(0.05, 0.20), 33.8919, 1e-3);
    // Loss/days exact inverse round-trip.
    CHECK_NEAR(soilingLossAfterDays01(0.05, *daysToLoss01(0.05, 0.20)), 0.20,
               1e-12);
    CHECK(!daysToLoss01(0.05, 0.35));  // asymptote never reached
    CHECK(!daysToLoss01(0.0, 0.20));
    CHECK_NEAR(meanLoss01(0.05, 30.0), 0.103771, 1e-6);
    CHECK(meanLoss01(0.05, 30.0) < soilingLossAfterDays01(0.05, 30.0));
    CHECK(meanLoss01(0.0, 30.0) == 0.0);
    CHECK_NEAR(retainedLuminanceCdM2(1500.0, 0.2), 1200.0, 1e-9);
    CHECK_NEAR(*requiredCleanLuminanceCdM2(1200.0, 0.2), 1500.0, 1e-9);
    CHECK(!requiredCleanLuminanceCdM2(1200.0, 1.0));
    CHECK_NEAR(*compensationPowerFraction(0.2), 0.25, 1e-12);
    CHECK_NEAR(*compensationPowerFraction(0.5), 1.0, 1e-12);
    CHECK(!compensationPowerFraction(1.0));
    CHECK_NEAR(rainWashFraction01(8.0, 0.0), 0.189636, 1e-6);
    CHECK_NEAR(rainWashFraction01(8.0, 90.0), 0.632121, 1e-6);
    CHECK(rainWashFraction01(0.0, 45.0) == 0.0);
    CHECK(rainWashFraction01(8.0, 91.0) == 0.0);  // tilt out of range
    CHECK_NEAR(massAfterRainGPerM2(2.0, 8.0, 90.0), 2.0 * (1.0 - 0.632121),
               1e-6);
    CHECK_NEAR(cleaningWaterLitres(40.0, 2.0), 80.0, 1e-12);
    CHECK_NEAR(cleaningTimeHours(40.0, 10.0, 2), 2.0, 1e-12);
    CHECK(cleaningTimeHours(40.0, 10.0, 0) == 0.0);
    CHECK_NEAR(cleaningCost(250.0, 40.0, 6.0, 4.0, 50.0), 690.0, 1e-9);
    CHECK(cleaningCost(-1.0, 40.0, 6.0, 0.0, 0.0) == 0.0);
    CHECK_NEAR(earlyLossRatePerDay(0.05), 0.00875, 1e-12);
    CHECK_NEAR(*optimalIntervalDays(490.0, 400.0, 0.00875), 16.7332, 1e-3);
    CHECK(!optimalIntervalDays(490.0, 0.0, 0.00875));
    // Optimum beats neighbours under the same cost model.
    const double tStar = *optimalIntervalDays(490.0, 400.0, 0.00875);
    CHECK(annualCostAtInterval(490.0, 400.0, 0.00875, tStar) <
          annualCostAtInterval(490.0, 400.0, 0.00875, tStar / 2.0));
    CHECK(annualCostAtInterval(490.0, 400.0, 0.00875, tStar) <
          annualCostAtInterval(490.0, 400.0, 0.00875, tStar * 2.0));
    CHECK_NEAR(annualCostAtInterval(490.0, 400.0, 0.00875, tStar), 21376.66,
               1.0);
    CHECK_NEAR(cleansPerYear(36.5), 10.0, 1e-12);
    CHECK(cleansPerYear(0.0) == 0.0);
    CHECK_NEAR(coatingWear01(100, 0.001), 0.095208, 1e-6);
    CHECK(coatingWear01(0, 0.001) == 0.0);
    CHECK(*cleansToWearLimit(0.001, 0.10) == 106);
    CHECK(coatingWear01(106, 0.001) >= 0.10);
    CHECK(coatingWear01(105, 0.001) < 0.10);
    CHECK(!cleansToWearLimit(0.0, 0.10));
    CHECK(soilingLoss01(kNaN) == 0.0);
}

static void testSoilingPlan() {
    const SoilingPlan plan = planSoiling({SoilingZone{}});
    CHECK(plan.ok);
    CHECK(plan.zones.size() == 1);
    CHECK_NEAR(plan.zones[0].lossAtPlanned01, 0.184672, 1e-6);
    CHECK(plan.zones[0].retainedAtPlannedCdM2 > 1100.0);
    CHECK_NEAR(*plan.zones[0].daysToMinLuminance, 57.36, 0.1);
    CHECK_NEAR(plan.zones[0].recommendedIntervalDays, 16.7332, 1e-3);
    CHECK(plan.zones[0].annualCostRecommended <
          plan.zones[0].annualCostPlanned);
    CHECK(plan.worstZoneId == "WALL1");
    CHECK(plan.issues.empty());

    SoilingZone bad;
    bad.id = "DESERT";
    bad.environment = SoilingEnvironment::DesertDust;
    bad.plannedIntervalDays = 180.0;  // far below min luminance
    bad.wearPerClean01 = 0.01;        // coating eaten quickly
    const SoilingPlan bp = planSoiling({SoilingZone{}, bad});
    CHECK(!bp.ok);
    CHECK(bp.zones.size() == 2);
    CHECK(bp.worstZoneId == "DESERT");
    CHECK(hasCode(bp.issues, "soil.belowMin"));
    CHECK(hasCode(bp.issues, "soil.frequent"));
    CHECK(hasCode(bp.issues, "soil.wearHigh"));

    SoilingZone salt;
    salt.id = "PIER";
    salt.environment = SoilingEnvironment::CoastalSalt;
    CHECK(hasCode(planSoiling({salt}).issues, "soil.salt"));

    SoilingZone invalid;
    invalid.id = "INV";
    invalid.minLuminanceCdM2 = 2000.0;  // above clean
    const SoilingPlan mixed = planSoiling({SoilingZone{}, invalid});
    CHECK(!mixed.ok);
    CHECK(mixed.zones.size() == 1);
    CHECK(hasCode(mixed.issues, "soil.luminance"));
    CHECK(!planSoiling({}).ok);

    CHECK(contains(soilingCsv(plan), "zone,ok,rateGPerM2Day"));
    CHECK(contains(soilingJson(plan), "\"worstZoneId\":\"WALL1\""));
    CHECK(contains(soilingReportText(plan), "site-specific"));
    CHECK(contains(explainSoilingAI(plan), "site-specific"));
}

// --------------------------------------------------------------- carbon
static void testCarbonMath() {
    CHECK_NEAR(embodiedFactorKgPerKg(CarbonMaterial::AluminiumPrimary), 8.5,
               1e-12);
    CHECK(embodiedFactorKgPerKg(CarbonMaterial::AluminiumRecycled) <
          embodiedFactorKgPerKg(CarbonMaterial::AluminiumPrimary) / 10.0);
    CHECK(std::string(toString(CarbonMaterial::PcbFr4)) == "pcb-fr4");
    CHECK(parseCarbonMaterial("led-package") == CarbonMaterial::LedPackage);
    CHECK(!parseCarbonMaterial("unobtainium"));
    CHECK_NEAR(embodiedKg(100.0, CarbonMaterial::Steel), 180.0, 1e-9);
    CHECK_NEAR(embodiedKg(100.0, CarbonMaterial::Steel, 2.5), 250.0, 1e-9);
    CHECK(embodiedKg(-1.0, CarbonMaterial::Steel) == 0.0);
    CHECK(transportFactorKgPerTonneKm(TransportMode::AirFreight) >
          30.0 * transportFactorKgPerTonneKm(TransportMode::SeaFreight));
    CHECK(std::string(toString(TransportMode::SeaFreight)) == "sea-freight");
    CHECK(parseTransportMode("rail") == TransportMode::Rail);
    CHECK(!parseTransportMode("teleport"));
    CHECK_NEAR(transportKg(1500.0, 800.0, TransportMode::Truck), 108.0, 1e-9);
    CHECK_NEAR(*maxDistanceKm(1500.0, 108.0, TransportMode::Truck), 800.0,
               1e-9);
    CHECK(!maxDistanceKm(0.0, 108.0, TransportMode::Truck));
    CHECK_NEAR(annualEnergyKwh(6.0, 12.0), 26280.0, 1e-9);
    CHECK(annualEnergyKwh(6.0, 25.0) == 0.0);  // hours > 24
    CHECK_NEAR(operationalKg(26280.0, 0.25), 6570.0, 1e-9);
    CHECK_NEAR(lifetimeOperationalKg(26280.0, 0.25, 0.0, 10.0), 65700.0, 1e-9);
    CHECK_NEAR(lifetimeOperationalKg(26280.0, 0.25, 0.05, 10.0), 52725.97, 0.1);
    CHECK(lifetimeOperationalKg(26280.0, 0.25, 0.05, 10.0) <
          lifetimeOperationalKg(26280.0, 0.25, 0.0, 10.0));
    // Budget inverse: half the asymptote at 5%/yr decarbonisation.
    const double asymptote = 26280.0 * 0.25 / 0.05;
    CHECK_NEAR(*yearsToCarbonBudget(26280.0, 0.25, 0.05, asymptote / 2.0),
               13.5134, 1e-3);
    CHECK_NEAR(lifetimeOperationalKg(26280.0, 0.25, 0.05,
                                     *yearsToCarbonBudget(26280.0, 0.25, 0.05,
                                                          30000.0)),
               30000.0, 1e-6);
    CHECK(!yearsToCarbonBudget(26280.0, 0.25, 0.05, asymptote));  // unreachable
    CHECK_NEAR(*yearsToCarbonBudget(26280.0, 0.25, 0.0, 65700.0), 10.0, 1e-9);
    CHECK(eolFactorKgPerKg(EolFate::Reuse) < 0.0);       // credit
    CHECK(eolFactorKgPerKg(EolFate::Incinerate) > 0.0);  // charge
    CHECK(std::string(toString(EolFate::Recycle)) == "recycle");
    CHECK_NEAR(eolKg(100.0, EolFate::Landfill), 5.0, 1e-9);
    CHECK_NEAR(eolWeightedKg(1500.0, 0.1, 0.6, 0.1, 0.0), -750.0, 1e-9);
    CHECK(eolWeightedKg(1500.0, 0.6, 0.6, 0.0, 0.0) == 0.0);  // shares > 1
    CHECK_NEAR(intensityKgPerM2Year(59010.0, 40.0, 10.0), 147.525, 1e-9);
    CHECK(intensityKgPerM2Year(59010.0, 0.0, 10.0) == 0.0);
    CHECK_NEAR(intensityGramsPerViewerHour(59009.97, 200.0, 43800.0), 6.7363,
               1e-3);
    CHECK_NEAR(*carbonPaybackYears(6284.0, 3727.4), 1.6859, 1e-3);
    CHECK_NEAR(*carbonPaybackYears(-10.0, 100.0), 0.0, 1e-12);
    CHECK(!carbonPaybackYears(6284.0, 0.0));
    CHECK_NEAR(*requiredAnnualSavingKg(6284.0, 2.0), 3142.0, 1e-9);
    CHECK_NEAR(*carbonPaybackYears(6284.0,
                                   *requiredAnnualSavingKg(6284.0, 2.0)),
               2.0, 1e-12);
    CHECK_NEAR(*abatementCostPerTonne(5000.0, 10000.0), 500.0, 1e-9);
    CHECK(*abatementCostPerTonne(-5000.0, 10000.0) < 0.0);  // saves money
    CHECK(!abatementCostPerTonne(5000.0, 0.0));
    CHECK_NEAR(offsetCost(59010.0, 80.0), 4720.8, 1e-9);
    CHECK(offsetCost(kNaN, 80.0) == 0.0);
}

static void testCarbonPlan() {
    const CarbonPlan plan = planCarbon({CarbonAsset{}});
    CHECK(plan.ok);
    CHECK(plan.assets.size() == 1);
    CHECK_NEAR(plan.assets[0].totalMassKg, 1500.0, 1e-9);
    CHECK_NEAR(plan.assets[0].embodiedKgValue, 6926.0, 1e-9);
    CHECK_NEAR(plan.assets[0].transportKgValue, 108.0, 1e-9);
    CHECK_NEAR(plan.assets[0].operationalKgValue, 52725.97, 0.1);
    CHECK_NEAR(plan.assets[0].eolKgValue, -750.0, 1e-9);
    CHECK_NEAR(plan.assets[0].totalKg, 59009.97, 0.1);
    CHECK_NEAR(plan.assets[0].operationalShare01, 0.8935, 1e-3);
    CHECK_NEAR(plan.assets[0].intensityKgPerM2YearValue, 147.525, 1e-3);
    CHECK_NEAR(*plan.assets[0].paybackYears, 1.6859, 1e-3);
    CHECK(plan.worstAssetId == "WALL1");
    CHECK(plan.issues.empty());

    CarbonAsset bad;
    bad.id = "FLYER";
    bad.transportMode = TransportMode::AirFreight;
    bad.transportDistanceKm = 9000.0;
    bad.eolReuse01 = 0.0;
    bad.eolRecycle01 = 0.1;
    bad.eolIncinerate01 = 0.0;      // 90% landfill
    bad.carbonBudgetKgPerM2Year = 10.0;  // impossible budget
    bad.baselineAnnualKg = 1000.0;       // baseline far cleaner
    const CarbonPlan bp = planCarbon({CarbonAsset{}, bad});
    CHECK(!bp.ok);
    CHECK(bp.assets.size() == 2);
    CHECK(bp.worstAssetId == "FLYER");
    CHECK(hasCode(bp.issues, "carbon.airFreight"));
    CHECK(hasCode(bp.issues, "carbon.landfill"));
    CHECK(hasCode(bp.issues, "carbon.overBudget"));
    CHECK(hasCode(bp.issues, "carbon.worseThanBaseline"));

    CarbonAsset slow;
    slow.id = "SLOW";
    slow.baselineAnnualKg = 5600.0;  // tiny saving, payback > life
    CHECK(hasCode(planCarbon({slow}).issues, "carbon.noPayback"));

    CarbonAsset invalid;
    invalid.id = "INV";
    invalid.eolReuse01 = 0.8;
    invalid.eolRecycle01 = 0.8;  // shares sum > 1
    const CarbonPlan mixed = planCarbon({CarbonAsset{}, invalid});
    CHECK(!mixed.ok);
    CHECK(mixed.assets.size() == 1);
    CHECK(hasCode(mixed.issues, "carbon.eol"));
    CHECK(!planCarbon({}).ok);

    CHECK(contains(carbonCsv(plan), "asset,ok,massKg,embodiedKg"));
    CHECK(contains(carbonJson(plan), "\"worstAssetId\":\"WALL1\""));
    CHECK(contains(carbonReportText(plan), "not EPD/LCA"));
    CHECK(contains(explainCarbonAI(plan), "not EPD/LCA"));
}

// ----------------------------------------------------------------- heat
static void testHeatMath() {
    CHECK_NEAR(wasteHeatKw(8.0, 0.30), 5.6, 1e-12);
    CHECK(wasteHeatKw(8.0, 1.5) == 0.0);
    CHECK_NEAR(heatFluxWPerM2(3.36, 40.0), 84.0, 1e-9);
    CHECK_NEAR(*surfaceTempC(30.0, 339.0, 12.0), 58.25, 1e-9);
    CHECK(!surfaceTempC(30.0, 339.0, 0.0));
    CHECK_NEAR(absorbedSolarWPerM2(300.0, 0.15), 255.0, 1e-9);
    CHECK_NEAR(netRadiativeFluxWPerM2(0.9, 58.25, 10.0), 287.52, 0.1);
    CHECK(netRadiativeFluxWPerM2(0.9, 10.0, 10.0) == 0.0);
    CHECK(netRadiativeFluxWPerM2(0.9, 0.0, 20.0) < 0.0);  // gains from sky
    CHECK(netRadiativeFluxWPerM2(1.5, 50.0, 10.0) == 0.0);
    CHECK_NEAR(wallViewFactor(40.0, 10.0), 0.112944, 1e-6);
    CHECK_NEAR(wallViewFactor(40.0, 0.0), 1.0, 1e-12);
    CHECK(wallViewFactor(40.0, 20.0) < wallViewFactor(40.0, 10.0));
    CHECK_NEAR(*meanRadiantTempC(58.25, 32.0, 0.112944), 35.3153, 1e-3);
    CHECK_NEAR(*meanRadiantTempC(58.25, 32.0, 0.0), 32.0, 1e-9);
    CHECK_NEAR(*meanRadiantTempC(58.25, 32.0, 1.0), 58.25, 1e-9);
    CHECK(!meanRadiantTempC(58.25, 32.0, 1.5));
    CHECK_NEAR(*operativeTempC(30.0, 35.3153, 1.5), 31.6343, 1e-3);
    // More wind pulls operative temperature toward air temperature.
    CHECK(*operativeTempC(30.0, 40.0, 5.0) < *operativeTempC(30.0, 40.0, 0.5));
    CHECK_NEAR(*apparentTempC(30.0, 0.5, 1.5), 31.9552, 1e-3);
    CHECK(*apparentTempC(30.0, 0.9, 1.5) > *apparentTempC(30.0, 0.2, 1.5));
    CHECK(!apparentTempC(30.0, 1.5, 1.5));
    CHECK(classifyHeatRisk(26.9) == HeatRisk::Comfortable);
    CHECK(classifyHeatRisk(27.0) == HeatRisk::Warm);
    CHECK(classifyHeatRisk(32.0) == HeatRisk::Hot);
    CHECK(classifyHeatRisk(38.0) == HeatRisk::Dangerous);
    CHECK(std::string(toString(HeatRisk::Dangerous)) == "dangerous");
    CHECK_NEAR(stackVelocityMps(5.0, 10.0, 30.0), 1.79859, 1e-4);
    CHECK(stackVelocityMps(5.0, 0.0, 30.0) == 0.0);
    CHECK_NEAR(stackFlowM3s(2.0, 5.0, 10.0, 30.0), 2.33816, 1e-4);
    CHECK_NEAR(*requiredAirflowM3s(9.0, 5.0), 1.5, 1e-12);
    CHECK(!requiredAirflowM3s(9.0, 0.0));
    CHECK_NEAR(maxHeatKw(1.5, 5.0), 9.0, 1e-12);  // exact inverse
    CHECK_NEAR(maxHeatKw(*requiredAirflowM3s(7.0, 3.0), 3.0), 7.0, 1e-12);
    CHECK_NEAR(*heatIslandDeltaC(9.0, 2.0, 20.0, 15.0), 0.0125, 1e-12);
    CHECK(*heatIslandDeltaC(9.0, 0.5, 20.0, 15.0) >
          *heatIslandDeltaC(9.0, 2.0, 20.0, 15.0));
    CHECK(!heatIslandDeltaC(9.0, 0.0, 20.0, 15.0));
    CHECK_NEAR(mitigatedHeatKw(9.0, 0.3), 6.3, 1e-12);
    CHECK_NEAR(*requiredReduction01(9.0, 6.3), 0.3, 1e-12);
    CHECK_NEAR(*requiredReduction01(9.0, 12.0), 0.0, 1e-12);
    CHECK(!requiredReduction01(0.0, 1.0));
    CHECK(wasteHeatKw(kNaN, 0.3) == 0.0);
}

static void testHeatPlan() {
    const HeatPlan plan = planHeat({HeatWall{}});
    CHECK(plan.ok);
    CHECK(plan.walls.size() == 1);
    CHECK_NEAR(plan.walls[0].wasteHeatKwValue, 5.6, 1e-12);
    CHECK_NEAR(plan.walls[0].frontHeatKw, 3.36, 1e-12);
    CHECK_NEAR(plan.walls[0].rearHeatKw, 2.24, 1e-12);
    CHECK_NEAR(plan.walls[0].surfaceTempCValue, 58.25, 1e-9);
    CHECK_NEAR(plan.walls[0].hottestOperativeC, 31.6343, 1e-3);
    CHECK(plan.walls[0].receptors[0].risk == HeatRisk::Warm);
    CHECK(plan.worstWallId == "WALL1");
    CHECK(plan.issues.empty());

    HeatWall bad;
    bad.id = "OVEN";
    bad.electricalKw = 30.0;
    bad.solarIrradianceWPerM2 = 900.0;
    bad.receptors[0].id = "QUEUE";
    bad.receptors[0].distanceM = 2.0;
    bad.receptors[0].ambientC = 36.0;
    bad.receptors[0].backgroundRadiantC = 40.0;
    bad.receptors[0].windMps = 0.3;
    const HeatPlan bp = planHeat({HeatWall{}, bad});
    CHECK(!bp.ok);
    CHECK(bp.walls.size() == 2);
    CHECK(bp.worstWallId == "OVEN");
    CHECK(hasCode(bp.issues, "heat.surfaceHot"));
    CHECK(hasCode(bp.issues, "heat.comfortExceeded"));
    CHECK(hasCode(bp.issues, "heat.dangerous"));

    HeatWall invalid;
    invalid.id = "INV";
    invalid.receptors.clear();
    const HeatPlan mixed = planHeat({HeatWall{}, invalid});
    CHECK(!mixed.ok);
    CHECK(mixed.walls.size() == 1);
    CHECK(hasCode(mixed.issues, "heat.noReceptors"));
    CHECK(!planHeat({}).ok);

    CHECK(contains(heatCsv(plan), "wall,ok,wasteHeatKw"));
    CHECK(contains(heatJson(plan), "\"worstWallId\":\"WALL1\""));
    CHECK(contains(heatReportText(plan), "not a CFD study"));
    CHECK(contains(explainHeatAI(plan), "not a CFD study"));
}

int main() {
    testSoilingMath();
    testSoilingPlan();
    testCarbonMath();
    testCarbonPlan();
    testHeatMath();
    testHeatPlan();
    std::cout << "led17: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
