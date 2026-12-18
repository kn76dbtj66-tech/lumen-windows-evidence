// LUMEN stage21 tests — catering, environmental monitoring, hospitality.
#include "lumen/stage21/stage21.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using namespace lumen::stage21;
static int checks = 0, fails = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; \
  std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b) CHECK(std::abs((a) - (b)) < 1e-9)
template <typename D> static bool hasCode(const std::vector<D>& d, const char* c) {
  for (auto& x : d) { if (x.code == c) return true; }
  return false;
}

int main() {
  std::string err;
  // ---------- catering ----------
  CateringUnit c; c.name = "Crew Mess";
  NEAR(cateringFootprintM2(c), 200); NEAR(cateringPerimeterM(c), 60);
  NEAR(*cateringAreaPerSeatM2(c), 2.5);
  CHECK(!cateringSeatTurnovers(c)); CHECK(!cateringSeatCapacityMeals(c));
  CHECK(!cateringSeatUtilisation(c)); CHECK(!cateringMealShortfall(c));
  CHECK(!cateringSeatsRequired(c)); CHECK(!cateringSeatShortfall(c));
  CHECK(!cateringMeanOccupiedSeats(c)); CHECK(!cateringPeakSeatUtilisation(c));
  CHECK(!cateringServeryCapacityMeals(c)); CHECK(!cateringServeryUtilisation(c));
  CHECK(!cateringServingPointsRequired(c)); CHECK(!cateringServingPointShortfall(c));
  CHECK(!cateringEnergyKwh(c)); CHECK(!cateringTotalMassKg(c));
  CHECK(cateringSeatStatus(c) == CateringSeatStatus::Unknown);
  CHECK(cateringServeryStatus(c) == CateringServeryStatus::Unknown);
  CHECK(cateringAreaStatus(c) == CateringAreaStatus::Unknown);
  CHECK(explainCatering(c).find(kCateringDisclaimer) != std::string::npos);
  CHECK(validateCatering({c}).empty());

  CateringUnit f = c; f.expectedMeals = 640; f.dwellMinutes = 30;
  f.operatingHours = 5; f.secondsPerMeal = 45; f.peakDinersEntered = 64;
  // turnovers 300/30=10, seat capacity 800, util 0.8, mean occupied 64
  NEAR(*cateringSeatTurnovers(f), 10); NEAR(*cateringSeatCapacityMeals(f), 800);
  NEAR(*cateringSeatUtilisation(f), 0.8); NEAR(*cateringMealShortfall(f), 0);
  CHECK(cateringSeatsRequired(f) == 64); CHECK(cateringSeatShortfall(f) == 0);
  NEAR(*cateringMeanOccupiedSeats(f), 64);
  NEAR(*cateringPeakSeatUtilisation(f), 0.8);
  // servery: 4 * 18000 / 45 = 1600, util 0.4, required 2
  NEAR(*cateringServeryCapacityMeals(f), 1600);
  NEAR(*cateringServeryUtilisation(f), 0.4);
  CHECK(cateringServingPointsRequired(f) == 2);
  CHECK(cateringServingPointShortfall(f) == 0);
  f.expectedMeals = 800;  // exact seat capacity: 80 seats, no extra
  NEAR(*cateringSeatUtilisation(f), 1); CHECK(cateringSeatsRequired(f) == 80);
  CHECK(cateringSeatShortfall(f) == 0); NEAR(*cateringMealShortfall(f), 0);
  f.expectedMeals = 801;
  CHECK(cateringSeatsRequired(f) == 81); CHECK(cateringSeatShortfall(f) == 1);
  NEAR(*cateringMealShortfall(f), 1);
  CHECK(hasCode(validateCatering({f}), "meal-shortfall"));
  f.expectedMeals = 3200;  // servery exact: 8 points; seats 320
  CHECK(cateringServingPointsRequired(f) == 8);
  CHECK(cateringServingPointShortfall(f) == 4);
  CHECK(hasCode(validateCatering({f}), "serving-point-shortfall"));
  f.expectedMeals = 640; f.maxSeatUtilisation = 0.8;  // exactly at ceiling
  CHECK(cateringSeatStatus(f) == CateringSeatStatus::WithinEnteredMax);
  f.maxSeatUtilisation = 0.79;
  CHECK(cateringSeatStatus(f) == CateringSeatStatus::OverEnteredMax);
  CHECK(hasCode(validateCatering({f}), "seat-utilisation-over-entered-max"));
  f.maxSeatUtilisation = 0.9; f.maxServeryUtilisation = 0.4;
  CHECK(cateringServeryStatus(f) == CateringServeryStatus::WithinEnteredMax);
  f.maxServeryUtilisation = 0.39;
  CHECK(cateringServeryStatus(f) == CateringServeryStatus::OverEnteredMax);
  CHECK(hasCode(validateCatering({f}), "servery-utilisation-over-entered-max"));
  f.maxServeryUtilisation = 0.9; f.minAreaPerSeatM2 = 2.5;
  CHECK(cateringAreaStatus(f) == CateringAreaStatus::MeetsEnteredMinimum);
  f.minAreaPerSeatM2 = 2.6;
  CHECK(cateringAreaStatus(f) == CateringAreaStatus::BelowEnteredMinimum);
  CHECK(hasCode(validateCatering({f}), "area-below-entered-minimum"));
  f.minAreaPerSeatM2 = 2; f.powerKw = 12; NEAR(*cateringEnergyKwh(f), 60);
  f.unitMassKg = 2000; CHECK(!cateringTotalMassKg(f));  // both or unknown
  f.fitoutMassKg = 500; NEAR(*cateringTotalMassKg(f), 2500);
  f.peakDinersEntered = 81;
  CHECK(hasCode(validateCatering({f}), "peak-exceeds-seats"));
  f.peakDinersEntered = 64;

  CateringUnit bad = c; bad.name = ""; bad.widthM = 0; bad.base.y = -1;
  bad.servingPoints = 0;
  auto bd = validateCatering({bad});
  CHECK(hasCode(bd, "empty-name")); CHECK(hasCode(bd, "invalid-geometry"));
  CHECK(hasCode(bd, "base-below-ground"));
  CHECK(hasCode(bd, "invalid-serving-points"));
  CateringUnit nodwell = c; nodwell.expectedMeals = 10;
  auto nd = validateCatering({nodwell});
  CHECK(hasCode(nd, "meals-without-dwell"));
  CHECK(hasCode(nd, "meals-without-window"));
  CHECK(hasCode(nd, "meals-without-servery-rate"));
  CateringUnit slow = f; slow.dwellMinutes = 400;
  CHECK(hasCode(validateCatering({slow}), "dwell-exceeds-window"));
  CateringUnit ceil1 = f; ceil1.maxSeatUtilisation = 1.5;
  CHECK(hasCode(validateCatering({ceil1}), "utilisation-ceiling-over-one"));
  CateringUnit nan = c; nan.widthM = std::numeric_limits<double>::quiet_NaN();
  CHECK(!nan.finite()); CHECK(hasCode(validateCatering({nan}), "non-finite"));
  CateringUnit dup = f;  // same name + footprint
  auto dd = validateCatering({f, dup});
  CHECK(hasCode(dd, "duplicate-name")); CHECK(hasCode(dd, "footprint-overlap"));
  CateringUnit far = f; far.name = "Far Mess"; far.base.x = 100;
  CHECK(validateCatering({f, far}).empty());
  CateringUnit touch = f; touch.name = "Touching"; touch.base.x = f.base.x + 20;
  CHECK(!hasCode(validateCatering({f, touch}), "footprint-overlap"));

  CHECK(suggestCateringKind("mensa crew nord") == CateringKind::CrewDining);
  CHECK(suggestCateringKind("Mensa Artisti") == CateringKind::ArtistDining);
  CHECK(suggestCateringKind("linea di servizio B") == CateringKind::KitchenServery);
  CHECK(suggestCateringKind("espresso bar") == CateringKind::CoffeePoint);
  CHECK(suggestCateringKind("cestini per la crew") == CateringKind::PackedMealPoint);
  CHECK(suggestCateringKind("catering notturno") == CateringKind::NightCatering);
  CHECK(!suggestCateringKind("palco principale"));
  for (auto k : {CateringKind::CrewDining, CateringKind::ArtistDining,
                 CateringKind::KitchenServery, CateringKind::CoffeePoint,
                 CateringKind::PackedMealPoint, CateringKind::NightCatering}) {
    CHECK(cateringKindFromString(toString(k)) == k);
    CHECK(cateringKindFromString(cateringKindNameIt(k)) == k);
  }
  CHECK(!cateringKindFromString("banana"));

  CateringBook cb; CHECK(cb.add(f));
  CateringUnit c2 = f; c2.name = "Coffee East"; c2.kind = CateringKind::CoffeePoint;
  c2.base = {20, 0, 40}; c2.widthM = 5; c2.depthM = 4; c2.seats = 20;
  c2.servingPoints = 2; c2.quantity = 2; c2.expectedMeals = 160;
  c2.unitMassKg = 300; c2.fitoutMassKg = 100; c2.notes = "decaf, \"oat\"";
  CHECK(cb.add(c2)); CHECK(!cb.add(c2));
  CHECK(cb.find("coffee east") != nullptr); CHECK(cb.find("nope") == nullptr);
  CHECK(cb.search("caffe").size() == 1); CHECK(cb.search("").size() == 2);
  CHECK(cb.byKind(CateringKind::CrewDining).size() == 1);
  CHECK(cb.byKind(CateringKind::NightCatering).empty());
  CHECK(cb.totalQuantity() == 3); CHECK(cb.totalSeats() == 120);
  CHECK(cb.totalServingPoints() == 8); CHECK(cb.totalExpectedMeals() == 960);
  NEAR(cb.totalFootprintM2(), 240); NEAR(*cb.totalMassKg(), 3300);
  NEAR(*cb.totalSeatCapacityMeals(), 1200); NEAR(*cb.totalEnergyKwh(), 180);
  CHECK(cb.unknownMassCount() == 0); CHECK(cb.overUtilisedCount() == 0);
  CHECK(cb.largestUnitName() == "Crew Mess");
  CateringBook cb2; CHECK(cb2.fromJson(cb.toJson(), &err));
  CHECK(cb2.units().size() == 2);
  CHECK(cb2.find("Coffee East")->notes == "decaf, \"oat\"");
  NEAR(*cb2.totalSeatCapacityMeals(), 1200); NEAR(*cb2.totalEnergyKwh(), 180);
  CHECK(!cb2.fromJson("{bad", &err)); CHECK(!cb2.fromJson("{}", &err));
  CHECK(!cb2.fromJson("{\"catering\":[{\"name\":\"\"}]}", &err));
  std::string csvC = cb.scheduleCsv();
  CHECK(csvC.find(kCateringDisclaimer) != std::string::npos);
  CHECK(csvC.find("Crew Mess,Crew dining,1,80,4,200,800,0.8") != std::string::npos);
  CHECK(cb.remove("COFFEE EAST")); CHECK(!cb.remove("Coffee East"));
  CateringBook emptyCb;
  CHECK(!emptyCb.largestUnitName()); NEAR(*emptyCb.totalMassKg(), 0);
  CateringBook unknownCb; CHECK(unknownCb.add(c));
  CHECK(!unknownCb.totalMassKg()); CHECK(!unknownCb.totalSeatCapacityMeals());
  CHECK(!unknownCb.totalEnergyKwh()); CHECK(unknownCb.unknownMassCount() == 1);

  // ---------- monitoring ----------
  MonitoringUnit m; m.name = "Noise North";
  NEAR(monitoringFootprintM2(m), 4); NEAR(monitoringPerimeterM(m), 8);
  NEAR(*monitoringAreaPerSensorM2(m), 4.0 / 3.0);
  CHECK(!monitoringSamplesPerSensor(m)); CHECK(!monitoringTotalSamples(m));
  CHECK(!monitoringDataMb(m)); CHECK(!monitoringStorageUtilisation(m));
  CHECK(!monitoringStorageShortfallMb(m)); CHECK(!monitoringBatteryRuntimeHours(m));
  CHECK(!monitoringRuntimeShortfallHours(m)); CHECK(!monitoringBatteriesRequired(m));
  CHECK(!monitoringCoverageAreaM2(m)); CHECK(!monitoringCoverageFraction(m));
  CHECK(!monitoringPointsRequired(m)); CHECK(!monitoringPointShortfall(m));
  CHECK(!monitoringEnergyKwh(m)); CHECK(!monitoringTotalMassKg(m));
  CHECK(monitoringCoverageStatus(m) == MonitoringCoverageStatus::Unknown);
  CHECK(monitoringStorageStatus(m) == MonitoringStorageStatus::Unknown);
  CHECK(monitoringRuntimeStatus(m) == MonitoringRuntimeStatus::Unknown);
  CHECK(monitoringDistanceStatus(m) == MonitoringDistanceStatus::Unknown);
  CHECK(explainMonitoring(m).find(kMonitoringDisclaimer) != std::string::npos);
  CHECK(validateMonitoring({m}).empty());

  MonitoringUnit g = m; g.sampleIntervalSec = 60; g.operatingHours = 10;
  g.bytesPerSample = 1000; g.storageMbEntered = 2; g.batteryWh = 100;
  g.drawWatts = 10; g.coverageRadiusM = 10; g.siteAreaM2 = 628.3185307179587;
  // 600 samples/sensor, 1800 total, 1.8 MB, storage util 0.9
  NEAR(*monitoringSamplesPerSensor(g), 600); NEAR(*monitoringTotalSamples(g), 1800);
  NEAR(*monitoringDataMb(g), 1.8); NEAR(*monitoringStorageUtilisation(g), 0.9);
  NEAR(*monitoringStorageShortfallMb(g), 0);
  NEAR(*monitoringBatteryRuntimeHours(g), 10);  // exact window fit
  NEAR(*monitoringRuntimeShortfallHours(g), 0);
  CHECK(monitoringBatteriesRequired(g) == 1);
  CHECK(monitoringRuntimeStatus(g) == MonitoringRuntimeStatus::MeetsEnteredWindow);
  NEAR(*monitoringCoverageAreaM2(g), 314.1592653589793);
  NEAR(*monitoringCoverageFraction(g), 0.5);
  CHECK(monitoringPointsRequired(g) == 2); CHECK(monitoringPointShortfall(g) == 1);
  CHECK(hasCode(validateMonitoring({g}), "point-shortfall"));
  g.quantity = 2; CHECK(monitoringPointShortfall(g) == 0); g.quantity = 1;
  g.maxStorageUtilisation = 0.9;  // exactly at ceiling
  CHECK(monitoringStorageStatus(g) == MonitoringStorageStatus::WithinEnteredMax);
  g.maxStorageUtilisation = 0.89;
  CHECK(monitoringStorageStatus(g) == MonitoringStorageStatus::OverEnteredMax);
  CHECK(hasCode(validateMonitoring({g}), "storage-over-entered-max"));
  g.maxStorageUtilisation = 0.95; g.storageMbEntered = 1.8;  // exact fit
  NEAR(*monitoringStorageUtilisation(g), 1); NEAR(*monitoringStorageShortfallMb(g), 0);
  g.storageMbEntered = 0.9; NEAR(*monitoringStorageShortfallMb(g), 0.9);
  CHECK(hasCode(validateMonitoring({g}), "storage-shortfall"));
  g.storageMbEntered = 2; g.minCoverageFraction = 0.5;
  CHECK(monitoringCoverageStatus(g) == MonitoringCoverageStatus::MeetsEnteredMinimum);
  g.minCoverageFraction = 0.51;
  CHECK(monitoringCoverageStatus(g) == MonitoringCoverageStatus::BelowEnteredMinimum);
  CHECK(hasCode(validateMonitoring({g}), "coverage-below-entered-minimum"));
  g.minCoverageFraction = 0.4; g.batteryWh = 50;  // 5 h runtime, 2 batteries
  NEAR(*monitoringBatteryRuntimeHours(g), 5);
  NEAR(*monitoringRuntimeShortfallHours(g), 5);
  CHECK(monitoringBatteriesRequired(g) == 2);
  CHECK(monitoringRuntimeStatus(g) == MonitoringRuntimeStatus::BelowEnteredWindow);
  CHECK(hasCode(validateMonitoring({g}), "runtime-below-entered-window"));
  g.batteryWh = 100; g.maxDistanceM = 100;
  CHECK(monitoringDistanceStatus(g) == MonitoringDistanceStatus::Unknown);
  g.distanceEntered = true; g.distanceToSourceM = 0;  // entered true zero
  CHECK(monitoringDistanceStatus(g) == MonitoringDistanceStatus::WithinEnteredMax);
  g.distanceToSourceM = 150;
  CHECK(monitoringDistanceStatus(g) == MonitoringDistanceStatus::OverEnteredMax);
  CHECK(hasCode(validateMonitoring({g}), "distance-over-entered-max"));
  g.distanceToSourceM = 80; NEAR(*monitoringEnergyKwh(g), 0.1);
  g.unitMassKg = 40; CHECK(!monitoringTotalMassKg(g));
  g.fitoutMassKg = 10; NEAR(*monitoringTotalMassKg(g), 50);

  MonitoringUnit mbad = m; mbad.name = ""; mbad.sensors = 0; mbad.mountHeightM = -1;
  auto md = validateMonitoring({mbad});
  CHECK(hasCode(md, "empty-name")); CHECK(hasCode(md, "invalid-geometry"));
  CHECK(hasCode(md, "negative-mount-height"));
  MonitoringUnit noint = m; noint.operatingHours = 5;
  CHECK(hasCode(validateMonitoring({noint}), "window-without-interval"));
  MonitoringUnit sparse = g; sparse.sampleIntervalSec = 40000;
  CHECK(hasCode(validateMonitoring({sparse}), "interval-exceeds-window"));
  MonitoringUnit nodraw = m; nodraw.batteryWh = 100;
  CHECK(hasCode(validateMonitoring({nodraw}), "battery-without-draw"));
  MonitoringUnit big = g; big.siteAreaM2 = 100;  // circle > site area
  CHECK(*monitoringCoverageFraction(big) > 1);
  CHECK(hasCode(validateMonitoring({big}), "coverage-exceeds-site-area"));
  MonitoringUnit mceil = g; mceil.maxStorageUtilisation = 1.5;
  CHECK(hasCode(validateMonitoring({mceil}), "utilisation-ceiling-over-one"));
  MonitoringUnit minf = m; minf.drawWatts = std::numeric_limits<double>::infinity();
  CHECK(!minf.finite()); CHECK(hasCode(validateMonitoring({minf}), "non-finite"));
  MonitoringUnit mdup = g;
  auto mdd = validateMonitoring({g, mdup});
  CHECK(hasCode(mdd, "duplicate-name")); CHECK(hasCode(mdd, "footprint-overlap"));
  MonitoringUnit mfar = g; mfar.name = "Noise South"; mfar.base.x = 200;
  mfar.quantity = 2;  // satisfy points-required so the pair is clean
  MonitoringUnit g2 = g; g2.quantity = 2;
  CHECK(validateMonitoring({g2, mfar}).empty());

  CHECK(suggestMonitoringKind("fonometro nord") == MonitoringKind::NoisePoint);
  CHECK(suggestMonitoringKind("stazione meteo") == MonitoringKind::WeatherStation);
  CHECK(suggestMonitoringKind("polveri PM") == MonitoringKind::AirQualityPoint);
  CHECK(suggestMonitoringKind("inquinamento luminoso") == MonitoringKind::LightSpillPoint);
  CHECK(suggestMonitoringKind("vibrazioni palco") == MonitoringKind::VibrationPoint);
  CHECK(suggestMonitoringKind("livello acqua fiume") == MonitoringKind::WaterLevelPoint);
  CHECK(!suggestMonitoringKind("palco principale"));
  for (auto k : {MonitoringKind::NoisePoint, MonitoringKind::WeatherStation,
                 MonitoringKind::AirQualityPoint, MonitoringKind::LightSpillPoint,
                 MonitoringKind::VibrationPoint, MonitoringKind::WaterLevelPoint}) {
    CHECK(monitoringKindFromString(toString(k)) == k);
    CHECK(monitoringKindFromString(monitoringKindNameIt(k)) == k);
  }
  CHECK(!monitoringKindFromString("banana"));

  MonitoringBook mb; CHECK(mb.add(g));
  MonitoringUnit m2 = g; m2.name = "Weather Mast"; m2.kind = MonitoringKind::WeatherStation;
  m2.base = {80, 0, -20}; m2.sensors = 5; m2.quantity = 2;
  m2.unitMassKg = 60; m2.fitoutMassKg = 20; m2.notes = "wind, \"gust\"";
  CHECK(mb.add(m2)); CHECK(!mb.add(m2));
  CHECK(mb.find("weather mast") != nullptr); CHECK(mb.find("nope") == nullptr);
  CHECK(mb.search("meteo").size() == 1); CHECK(mb.search("").size() == 2);
  CHECK(mb.byKind(MonitoringKind::NoisePoint).size() == 1);
  CHECK(mb.byKind(MonitoringKind::VibrationPoint).empty());
  CHECK(mb.totalQuantity() == 3); CHECK(mb.totalSensors() == 13);
  NEAR(mb.totalFootprintM2(), 12); NEAR(*mb.totalMassKg(), 210);
  NEAR(*mb.totalDataMb(), 7.8); NEAR(*mb.totalEnergyKwh(), 0.3);
  CHECK(mb.unknownMassCount() == 0); CHECK(mb.overUtilisedCount() == 0);
  CHECK(mb.largestUnitName() == "Weather Mast");
  MonitoringBook mb2; CHECK(mb2.fromJson(mb.toJson(), &err));
  CHECK(mb2.units().size() == 2);
  CHECK(mb2.find("Weather Mast")->notes == "wind, \"gust\"");
  CHECK(mb2.find("Noise North")->distanceEntered);
  NEAR(*mb2.totalDataMb(), 7.8); NEAR(*mb2.totalEnergyKwh(), 0.3);
  CHECK(!mb2.fromJson("{bad", &err)); CHECK(!mb2.fromJson("{}", &err));
  CHECK(!mb2.fromJson("{\"monitoring\":[{\"name\":\"\"}]}", &err));
  std::string csvM = mb.scheduleCsv();
  CHECK(csvM.find(kMonitoringDisclaimer) != std::string::npos);
  CHECK(csvM.find("Noise North,Noise point,1,3,4,1800,1.8") != std::string::npos);
  CHECK(mb.remove("WEATHER MAST")); CHECK(!mb.remove("Weather Mast"));
  MonitoringBook emptyMb;
  CHECK(!emptyMb.largestUnitName()); NEAR(*emptyMb.totalMassKg(), 0);
  MonitoringBook unknownMb; CHECK(unknownMb.add(m));
  CHECK(!unknownMb.totalMassKg()); CHECK(!unknownMb.totalDataMb());
  CHECK(!unknownMb.totalEnergyKwh()); CHECK(unknownMb.unknownMassCount() == 1);

  // ---------- hospitality ----------
  HospitalityUnit h; h.name = "VIP Deck";
  NEAR(hospitalityFootprintM2(h), 216); NEAR(hospitalityPerimeterM(h), 60);
  NEAR(*hospitalityAreaPerSeatM2(h), 3.6); NEAR(*hospitalityAreaPerTableM2(h), 14.4);
  NEAR(*hospitalitySeatsPerTable(h), 4);
  CHECK(!hospitalityTurnovers(h)); CHECK(!hospitalityCapacityGuests(h));
  CHECK(!hospitalityUtilisation(h)); CHECK(!hospitalityGuestShortfall(h));
  CHECK(!hospitalitySeatsRequired(h)); CHECK(!hospitalitySeatShortfall(h));
  CHECK(!hospitalityMeanOccupied(h)); CHECK(!hospitalityPeakUtilisation(h));
  CHECK(!hospitalityStaffRequired(h)); CHECK(!hospitalityStaffShortfall(h));
  CHECK(!hospitalityGuestsPerStaffActual(h)); CHECK(!hospitalityEnergyKwh(h));
  CHECK(!hospitalityTotalMassKg(h));
  CHECK(hospitalityUtilisationStatus(h) == HospitalityUtilisationStatus::Unknown);
  CHECK(hospitalityPeakStatus(h) == HospitalityPeakStatus::Unknown);
  CHECK(hospitalityAreaStatus(h) == HospitalityAreaStatus::Unknown);
  CHECK(hospitalityStaffingStatus(h) == HospitalityStaffingStatus::Unknown);
  CHECK(explainHospitality(h).find(kHospitalityDisclaimer) != std::string::npos);
  CHECK(validateHospitality({h}).empty());

  HospitalityUnit v = h; v.expectedGuests = 192; v.dwellHours = 2;
  v.operatingHours = 8; v.peakGuestsEntered = 48; v.staffEntered = 4;
  v.guestsPerStaff = 12;
  // turnovers 4, capacity 240, util 0.8, mean occupied 48, peak util 0.8
  NEAR(*hospitalityTurnovers(v), 4); NEAR(*hospitalityCapacityGuests(v), 240);
  NEAR(*hospitalityUtilisation(v), 0.8); NEAR(*hospitalityGuestShortfall(v), 0);
  CHECK(hospitalitySeatsRequired(v) == 48); CHECK(hospitalitySeatShortfall(v) == 0);
  NEAR(*hospitalityMeanOccupied(v), 48); NEAR(*hospitalityPeakUtilisation(v), 0.8);
  CHECK(hospitalityStaffRequired(v) == 4);  // exact ratio fit
  CHECK(hospitalityStaffShortfall(v) == 0);
  NEAR(*hospitalityGuestsPerStaffActual(v), 12);
  CHECK(hospitalityStaffingStatus(v) == HospitalityStaffingStatus::MeetsEnteredNeed);
  v.staffEntered = 3; CHECK(hospitalityStaffShortfall(v) == 1);
  CHECK(hospitalityStaffingStatus(v) == HospitalityStaffingStatus::BelowEnteredNeed);
  CHECK(hasCode(validateHospitality({v}), "staff-shortfall"));
  v.staffEntered = 4; v.expectedGuests = 240;  // exact capacity
  NEAR(*hospitalityUtilisation(v), 1); CHECK(hospitalitySeatsRequired(v) == 60);
  CHECK(hospitalitySeatShortfall(v) == 0);
  v.expectedGuests = 241;
  CHECK(hospitalitySeatsRequired(v) == 61); CHECK(hospitalitySeatShortfall(v) == 1);
  NEAR(*hospitalityGuestShortfall(v), 1);
  CHECK(hasCode(validateHospitality({v}), "guest-shortfall"));
  v.expectedGuests = 192; v.maxUtilisation = 0.8;
  CHECK(hospitalityUtilisationStatus(v) == HospitalityUtilisationStatus::WithinEnteredMax);
  v.maxUtilisation = 0.79;
  CHECK(hospitalityUtilisationStatus(v) == HospitalityUtilisationStatus::OverEnteredMax);
  CHECK(hasCode(validateHospitality({v}), "utilisation-over-entered-max"));
  v.maxUtilisation = 0.9; v.maxPeakUtilisation = 0.8;
  CHECK(hospitalityPeakStatus(v) == HospitalityPeakStatus::WithinEnteredMax);
  v.maxPeakUtilisation = 0.79;
  CHECK(hospitalityPeakStatus(v) == HospitalityPeakStatus::OverEnteredMax);
  CHECK(hasCode(validateHospitality({v}), "peak-over-entered-max"));
  v.maxPeakUtilisation = 0.95; v.minAreaPerSeatM2 = 3.6;
  CHECK(hospitalityAreaStatus(v) == HospitalityAreaStatus::MeetsEnteredMinimum);
  v.minAreaPerSeatM2 = 3.7;
  CHECK(hospitalityAreaStatus(v) == HospitalityAreaStatus::BelowEnteredMinimum);
  CHECK(hasCode(validateHospitality({v}), "area-below-entered-minimum"));
  v.minAreaPerSeatM2 = 3; v.powerKw = 6; NEAR(*hospitalityEnergyKwh(v), 48);
  v.unitMassKg = 3000; CHECK(!hospitalityTotalMassKg(v));
  v.fitoutMassKg = 1000; NEAR(*hospitalityTotalMassKg(v), 4000);
  v.peakGuestsEntered = 61;
  CHECK(hasCode(validateHospitality({v}), "peak-exceeds-seats"));
  v.peakGuestsEntered = 48;

  HospitalityUnit hbad = h; hbad.name = ""; hbad.tables = 0; hbad.base.y = -2;
  auto hd = validateHospitality({hbad});
  CHECK(hasCode(hd, "empty-name")); CHECK(hasCode(hd, "invalid-tables"));
  CHECK(hasCode(hd, "base-below-ground"));
  HospitalityUnit nod = h; nod.expectedGuests = 10;
  auto hnd = validateHospitality({nod});
  CHECK(hasCode(hnd, "guests-without-dwell"));
  CHECK(hasCode(hnd, "guests-without-window"));
  HospitalityUnit noratio = h; noratio.peakGuestsEntered = 10;
  CHECK(hasCode(validateHospitality({noratio}), "peak-without-staff-ratio"));
  HospitalityUnit hslow = v; hslow.dwellHours = 9;
  CHECK(hasCode(validateHospitality({hslow}), "dwell-exceeds-window"));
  HospitalityUnit hceil = v; hceil.maxUtilisation = 1.5;
  CHECK(hasCode(validateHospitality({hceil}), "utilisation-ceiling-over-one"));
  HospitalityUnit hnan = h; hnan.depthM = std::numeric_limits<double>::quiet_NaN();
  CHECK(!hnan.finite()); CHECK(hasCode(validateHospitality({hnan}), "non-finite"));
  HospitalityUnit hdup = v;
  auto hdd = validateHospitality({v, hdup});
  CHECK(hasCode(hdd, "duplicate-name")); CHECK(hasCode(hdd, "footprint-overlap"));
  HospitalityUnit hfar = v; hfar.name = "Guest Deck"; hfar.base.x = 100;
  CHECK(validateHospitality({v, hfar}).empty());

  CHECK(suggestHospitalityKind("VIP nord") == HospitalityKind::VipLounge);
  CHECK(suggestHospitalityKind("lounge ospiti") == HospitalityKind::GuestLounge);
  CHECK(suggestHospitalityKind("sponsor deck") == HospitalityKind::SponsorLounge);
  CHECK(suggestHospitalityKind("lounge artisti") == HospitalityKind::ArtistLounge);
  CHECK(suggestHospitalityKind("skybox 3") == HospitalityKind::ViewingSuite);
  CHECK(suggestHospitalityKind("lounge famiglie") == HospitalityKind::FamilyLounge);
  CHECK(!suggestHospitalityKind("palco principale"));
  for (auto k : {HospitalityKind::VipLounge, HospitalityKind::GuestLounge,
                 HospitalityKind::SponsorLounge, HospitalityKind::ArtistLounge,
                 HospitalityKind::ViewingSuite, HospitalityKind::FamilyLounge}) {
    CHECK(hospitalityKindFromString(toString(k)) == k);
    CHECK(hospitalityKindFromString(hospitalityKindNameIt(k)) == k);
  }
  CHECK(!hospitalityKindFromString("banana"));

  HospitalityBook hb; CHECK(hb.add(v));
  HospitalityUnit h2 = v; h2.name = "Sponsor Lounge East";
  h2.kind = HospitalityKind::SponsorLounge; h2.base = {40, 0, 70};
  h2.widthM = 10; h2.depthM = 10; h2.seats = 30; h2.tables = 10;
  h2.quantity = 2; h2.expectedGuests = 96; h2.unitMassKg = 1000;
  h2.fitoutMassKg = 500; h2.notes = "bar, \"soft\"";
  CHECK(hb.add(h2)); CHECK(!hb.add(h2));
  CHECK(hb.find("sponsor lounge east") != nullptr); CHECK(hb.find("nope") == nullptr);
  CHECK(hb.search("sponsor").size() == 1); CHECK(hb.search("").size() == 2);
  CHECK(hb.byKind(HospitalityKind::VipLounge).size() == 1);
  CHECK(hb.byKind(HospitalityKind::FamilyLounge).empty());
  CHECK(hb.totalQuantity() == 3); CHECK(hb.totalSeats() == 120);
  CHECK(hb.totalTables() == 35); CHECK(hb.totalExpectedGuests() == 384);
  NEAR(hb.totalFootprintM2(), 416); NEAR(*hb.totalMassKg(), 7000);
  NEAR(*hb.totalCapacityGuests(), 480); NEAR(*hb.totalEnergyKwh(), 144);
  CHECK(hb.unknownMassCount() == 0); CHECK(hb.overUtilisedCount() == 0);
  CHECK(hb.largestUnitName() == "VIP Deck");
  HospitalityBook hb2; CHECK(hb2.fromJson(hb.toJson(), &err));
  CHECK(hb2.units().size() == 2);
  CHECK(hb2.find("Sponsor Lounge East")->notes == "bar, \"soft\"");
  NEAR(*hb2.totalCapacityGuests(), 480); NEAR(*hb2.totalEnergyKwh(), 144);
  CHECK(!hb2.fromJson("{bad", &err)); CHECK(!hb2.fromJson("{}", &err));
  CHECK(!hb2.fromJson("{\"hospitality\":[{\"name\":\"\"}]}", &err));
  std::string csvH = hb.scheduleCsv();
  CHECK(csvH.find(kHospitalityDisclaimer) != std::string::npos);
  CHECK(csvH.find("VIP Deck,VIP lounge,1,60,15,216,240,0.8") != std::string::npos);
  CHECK(hb.remove("SPONSOR LOUNGE EAST")); CHECK(!hb.remove("Sponsor Lounge East"));
  HospitalityBook emptyHb;
  CHECK(!emptyHb.largestUnitName()); NEAR(*emptyHb.totalMassKg(), 0);
  HospitalityBook unknownHb; CHECK(unknownHb.add(h));
  CHECK(!unknownHb.totalMassKg()); CHECK(!unknownHb.totalCapacityGuests());
  CHECK(!unknownHb.totalEnergyKwh()); CHECK(unknownHb.unknownMassCount() == 1);

  // Light perf smoke: explain+validate stay cheap at book scale.
  auto t0 = std::chrono::steady_clock::now();
  double sink = 0;
  for (int i = 0; i < 2000; ++i) {
    sink += static_cast<double>(explainCatering(f).size());
    sink += static_cast<double>(validateMonitoring({g}).size());
    sink += static_cast<double>(explainHospitality(v).size());
  }
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count();
  CHECK(sink > 0); CHECK(ms < 5000);
  std::printf("stage21: %d checks, %d fails (perf smoke %lld ms)\n", checks,
              fails, static_cast<long long>(ms));
  return fails ? 1 : 0;
}
