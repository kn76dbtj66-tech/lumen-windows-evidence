// stage15 tests: entry gates, welfare, ground protection.
// Planning arithmetic only — not crowd/sanitary/ground-bearing assessment.
#include "lumen/stage15/stage15.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using namespace lumen::stage15;
static int checks = 0, fails = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++fails; \
  std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
#define NEAR(a, b, tol, msg) CHECK(std::abs((a) - (b)) <= (tol), msg)
static bool contains(const std::string& s, const std::string& w) {
  return s.find(w) != std::string::npos;
}
template <typename D>
static bool hasCode(const std::vector<D>& d, const char* c) {
  for (auto& x : d) if (x.code == c) return true;
  return false;
}
static EntryGate gate(const std::string& n, GateKind k) {
  EntryGate g; g.name = n; g.kind = k; return g;
}
static WelfareUnit welfare(const std::string& n, WelfareKind k) {
  WelfareUnit w; w.name = n; w.kind = k; return w;
}
static GroundRun ground(const std::string& n, GroundKind k) {
  GroundRun g; g.name = n; g.kind = k; return g;
}

int main() {
  const double kNaN = std::numeric_limits<double>::quiet_NaN();

  // ------------------------------------------------------------ entry kinds
  CHECK(std::string(toString(GateKind::Turnstile)) == "Turnstile", "gate kind");
  CHECK(contains(gateKindNameIt(GateKind::BoxOffice), "Biglietteria"), "gate IT");
  CHECK(gateKindFromString("tornelli") == GateKind::Turnstile, "tornelli");
  CHECK(gateKindFromString("Rientro") == GateKind::ReEntry, "rientro ci");
  CHECK(gateKindFromString("corsia accessibile") == GateKind::AccessibleLane, "accessibile");
  CHECK(!gateKindFromString("banana"), "gate garbage rejected");
  CHECK(suggestGateKind("varco accessibile disabili") == GateKind::AccessibleLane, "suggest accessible first");
  CHECK(suggestGateKind("rientro pubblico") == GateKind::ReEntry, "suggest reentry");
  CHECK(suggestGateKind("biglietteria est") == GateKind::BoxOffice, "suggest box office");
  CHECK(suggestGateKind("tornelli nord") == GateKind::Turnstile, "suggest turnstile");
  CHECK(suggestGateKind("cancello largo mezzi") == GateKind::WideGate, "suggest wide");
  CHECK(suggestGateKind("ingresso scanner") == GateKind::ScannerLane, "suggest scanner");
  CHECK(!suggestGateKind("mystery"), "suggest gate unknown");

  // --------------------------------------------------------- entry geometry
  EntryGate g = gate("Main entry", GateKind::ScannerLane);  // 6 lanes .9, 6 s
  NEAR(footprintWidthM(g), 6.4, 1e-12, "gate width incl dividers");
  NEAR(footprintDepthM(g), 10, 1e-12, "gate depth lane+queue");
  NEAR(footprintAreaM2(g), 64, 1e-12, "gate footprint");
  NEAR(queueAreaM2(g), 38.4, 1e-12, "queue area");
  NEAR(totalClearWidthM(g), 5.4, 1e-12, "clear width");
  NEAR(perLanePerHour(g), 600, 1e-12, "per lane per hour");
  NEAR(totalPerHour(g), 3600, 1e-12, "total per hour");
  NEAR(serviceRatePerMinute(g), 60, 1e-12, "per minute");
  CHECK(!requiredLanes(g), "required unknown unentered");
  CHECK(!clearanceMinutes(g), "clearance unknown unentered");
  CHECK(!endQueuePersons(g), "queue unknown unentered");
  CHECK(!gateTotalMassKg(g), "mass unknown unentered");
  CHECK(gateWindowStatus(g) == GateWindowStatus::Unknown, "window unknown");
  CHECK(gateWidthStatus(g) == GateWidthStatus::Unknown, "width unknown never compliant");
  CHECK(gateThroughputStatus(g) == GateThroughputStatus::Unknown, "throughput unknown");
  CHECK(gateQueueStatus(g) == GateQueueStatus::Unknown, "queue status unknown");

  g.attendance = 5400; g.windowMinutes = 90;
  CHECK(requiredLanes(g) == 6, "required lanes exact");
  CHECK(laneShortfall(g) == 0, "no shortfall exact");
  NEAR(*clearanceMinutes(g), 90, 1e-12, "clearance exact");
  NEAR(*windowUtilisationPercent(g), 100, 1e-12, "utilisation 100");
  CHECK(gateWindowStatus(g) == GateWindowStatus::ClearsInWindow, "100% clears");
  g.attendance = 7200;
  CHECK(requiredLanes(g) == 8, "required lanes over");
  CHECK(laneShortfall(g) == 2, "shortfall 2");
  NEAR(*clearanceMinutes(g), 120, 1e-12, "clearance over");
  CHECK(gateWindowStatus(g) == GateWindowStatus::OverrunsWindow, "overruns");
  g.attendance = 5401;
  CHECK(requiredLanes(g) == 7, "required lanes ceil just over");
  g.arrivalRatePerMinute = 80; g.windowMinutes = 30;
  NEAR(*endQueuePersons(g), 600, 1e-12, "queue growth arrivals>service");
  NEAR(*meanInService(g), 8, 1e-12, "Little law in service");
  g.areaPerQueuedPersonM2 = 0.5;
  NEAR(*queueAreaNeededM2(g), 300, 1e-12, "queue area needed");
  g.maxQueueAreaM2 = 200;
  CHECK(gateQueueStatus(g) == GateQueueStatus::OverEnteredArea, "queue over area");
  g.maxQueueAreaM2 = 300;
  CHECK(gateQueueStatus(g) == GateQueueStatus::WithinEnteredArea, "queue within area exact");
  g.arrivalRatePerMinute = 50;
  NEAR(*endQueuePersons(g), 0, 1e-12, "no queue arrivals<service");
  g.staffPerLane = 0.5; NEAR(*totalStaff(g), 3, 1e-12, "staff");
  g.unitMassKgPerLane = 40;
  CHECK(!gateTotalMassKg(g), "mass partial unknown");
  g.frameMassKg = 100; NEAR(*gateTotalMassKg(g), 340, 1e-12, "mass both entered");
  g.targetPerHour = 3600;
  CHECK(gateThroughputStatus(g) == GateThroughputStatus::MeetsEnteredTarget, "target exact");
  g.targetPerHour = 3601;
  CHECK(gateThroughputStatus(g) == GateThroughputStatus::BelowEnteredTarget, "target below");
  g.minLaneWidthM = 0.9;
  CHECK(gateWidthStatus(g) == GateWidthStatus::MeetsEnteredMinimum, "width exact");
  g.minLaneWidthM = 1.0;
  CHECK(gateWidthStatus(g) == GateWidthStatus::BelowEnteredMinimum, "width below");
  CHECK(contains(explainEntryGate(g), "PLANNING ONLY"), "explain disclaimer");
  CHECK(contains(explainEntryGate(g), "3600 people/h"), "explain throughput");

  EntryGate bad = gate("Bad", GateKind::Turnstile); bad.laneCount = 0;
  NEAR(totalPerHour(bad), 0, 1e-12, "invalid lanes zero throughput");
  bad = gate("Bad2", GateKind::Turnstile); bad.serviceSecondsPerPerson = kNaN;
  CHECK(!bad.finite(), "nan not finite");
  CHECK(validateEntryGates({bad}).size() == 1, "non-finite single diag");
  CHECK(hasCode(validateEntryGates({bad}), "non-finite"), "non-finite code");

  // ---------------------------------------------------------- entry validate
  EntryGate a = gate("Entry A", GateKind::ScannerLane);
  EntryGate b = gate("entry a", GateKind::Turnstile);
  auto d1 = validateEntryGates({a, b});
  CHECK(hasCode(d1, "duplicate-name"), "dup gate ci");
  CHECK(hasCode(d1, "footprint-overlap"), "overlap same base");
  CHECK(hasCode(d1, "width-limit-unknown"), "width unknown info");
  b.name = "Entry B"; b.base.x = 6.4;  // shared edge exempt
  CHECK(!hasCode(validateEntryGates({a, b}), "footprint-overlap"), "shared edge exempt");
  b.base.x = 6.3;
  CHECK(hasCode(validateEntryGates({a, b}), "footprint-overlap"), "overlap x");
  EntryGate slow = gate("Slow", GateKind::BoxOffice);
  slow.serviceSecondsPerPerson = 180; slow.attendance = 100;
  slow.arrivalRatePerMinute = 10;  // service 2/min
  auto d2 = validateEntryGates({slow});
  CHECK(hasCode(d2, "service-time-very-long"), "slow service warn");
  CHECK(hasCode(d2, "window-unentered"), "window unentered info");
  CHECK(hasCode(d2, "arrivals-exceed-service"), "arrivals exceed warn");
  EntryGate over = gate("Over", GateKind::ScannerLane);
  over.attendance = 7200; over.windowMinutes = 90; over.minLaneWidthM = 2;
  over.targetPerHour = 9999;
  auto d3 = validateEntryGates({over});
  CHECK(hasCode(d3, "window-overrun"), "window overrun diag");
  CHECK(hasCode(d3, "width-below-entered-min"), "width diag");
  CHECK(hasCode(d3, "throughput-below-entered-target"), "throughput diag");

  // -------------------------------------------------------------- entry book
  EntryBook book;
  CHECK(book.add(a), "book add");
  CHECK(!book.add(a), "book dup rejected");
  EntryGate c = gate("Entry C", GateKind::AccessibleLane);
  c.quantity = 2; c.unitMassKgPerLane = 40; c.frameMassKg = 100;
  c.attendance = 7200; c.windowMinutes = 90;
  CHECK(book.add(c), "book add c");
  CHECK(book.totalQuantity() == 3, "book quantity");
  CHECK(book.totalLanes() == 18, "book lanes qty-weighted");
  NEAR(book.totalPerHourAll(), 10800, 1e-9, "book per hour");
  NEAR(book.totalFootprintAreaM2(), 192, 1e-9, "book footprint");
  CHECK(!book.totalMassKg(), "book mass all-or-nothing");
  CHECK(book.unknownMassCount() == 1, "unknown mass count");
  CHECK(book.overrunningCount() == 1, "overrunning count");
  CHECK(book.busiestGateName() == "Entry C", "busiest");
  CHECK(book.find("entry c") != nullptr, "find ci");
  CHECK(book.search("accessibile").size() == 1, "search IT");
  CHECK(book.search("").size() == 2, "search empty all");
  CHECK(book.byKind(GateKind::ScannerLane).size() == 1, "by kind");
  std::string json = book.toJson();
  CHECK(contains(json, "lumen-stage15-entry"), "json kind");
  EntryBook book2; std::string err;
  CHECK(book2.fromJson(json, &err), "json roundtrip");
  CHECK(book2.gates().size() == 2, "json count");
  CHECK(book2.find("Entry C")->quantity == 2, "json quantity");
  NEAR(book2.find("Entry C")->attendance, 7200, 1e-12, "json attendance");
  CHECK(!book2.fromJson("{bad", &err) && !err.empty(), "json garbage rejected");
  CHECK(!book2.fromJson("{\"gates\":[{\"name\":\"X\",\"kind\":\"Nope\"}]}", &err), "json bad kind");
  CHECK(book2.gates().size() == 2, "failed json keeps book");
  std::string csv = book.scheduleCsv();
  CHECK(contains(csv, "PLANNING ONLY"), "csv disclaimer");
  CHECK(contains(csv, "unknown"), "csv unknown not zero");
  CHECK(csv.find("Entry A") < csv.find("Entry C"), "csv sorted");
  CHECK(book.remove("ENTRY A"), "remove ci");
  CHECK(!book.remove("Entry A"), "remove twice false");
  CHECK(book.totalMassKg().has_value(), "mass known after removing unknown");
  NEAR(*book.totalMassKg(), 680, 1e-9, "mass qty-weighted");

  // ---------------------------------------------------------- welfare kinds
  CHECK(std::string(toString(WelfareKind::WaterPoint)) == "WaterPoint", "welfare kind");
  CHECK(contains(welfareKindNameIt(WelfareKind::FirstAidPoint), "soccorso"), "welfare IT");
  CHECK(welfareKindFromString("bagni chimici") == WelfareKind::ToiletBlock, "bagni");
  CHECK(welfareKindFromString("Punto acqua") == WelfareKind::WaterPoint, "acqua ci");
  CHECK(!welfareKindFromString("banana"), "welfare garbage");
  CHECK(suggestWelfareKind("primo soccorso nord") == WelfareKind::FirstAidPoint, "suggest aid");
  CHECK(suggestWelfareKind("bagno accessibile") == WelfareKind::AccessibleToilet, "suggest accessible wc");
  CHECK(suggestWelfareKind("orinatoi est") == WelfareKind::UrinalBlock, "suggest urinal");
  CHECK(suggestWelfareKind("docce crew") == WelfareKind::ShowerBlock, "suggest shower");
  CHECK(suggestWelfareKind("punto acqua gratuita") == WelfareKind::WaterPoint, "suggest water");
  CHECK(suggestWelfareKind("bagni chimici") == WelfareKind::ToiletBlock, "suggest toilet");
  CHECK(!suggestWelfareKind("mystery"), "suggest welfare unknown");

  // ------------------------------------------------------- welfare geometry
  WelfareUnit w = welfare("WC nord", WelfareKind::ToiletBlock);  // 10 units
  CHECK(unitsPerRow(w) == 10, "units per row single");
  NEAR(footprintWidthM(w), 12.9, 1e-12, "welfare width");
  NEAR(footprintDepthM(w), 3.2, 1e-12, "welfare depth incl access");
  NEAR(footprintAreaM2(w), 41.28, 1e-9, "welfare footprint");
  NEAR(frontageM(w), 12.9, 1e-12, "frontage");
  w.rows = 2;
  CHECK(unitsPerRow(w) == 5, "units per row 2 rows");
  NEAR(footprintWidthM(w), 6.4, 1e-12, "welfare width 2 rows");
  NEAR(footprintDepthM(w), 4.5, 1e-12, "welfare depth 2 rows");
  NEAR(footprintAreaM2(w), 28.8, 1e-12, "welfare area 2 rows");
  w.rows = 1; w.unitCount = 11; w.rows = 2;
  CHECK(unitsPerRow(w) == 6, "units per row ceil");
  w.unitCount = 10; w.rows = 1;
  CHECK(!requiredUnits(w), "required unknown unentered");
  CHECK(welfareRatioStatus(w) == WelfareRatioStatus::Unknown, "ratio unknown never sufficient");
  CHECK(!utilisationPercent(w), "utilisation unknown");
  CHECK(!totalWaterLitres(w), "water unknown");
  CHECK(welfareAccessStatus(w) == WelfareAccessStatus::Unknown, "access unknown");

  w.attendance = 5000; w.personsPerUnit = 250;
  CHECK(requiredUnits(w) == 20, "required units ratio");
  CHECK(unitShortfall(w) == 10, "unit shortfall");
  CHECK(welfareRatioStatus(w) == WelfareRatioStatus::BelowEnteredRatio, "below ratio");
  w.personsPerUnit = 500;
  CHECK(requiredUnits(w) == 10, "required exact");
  CHECK(welfareRatioStatus(w) == WelfareRatioStatus::MeetsEnteredRatio, "meets ratio exact");
  w.usesPerPersonPerHour = 0.1; w.serviceMinutesPerUse = 2;
  NEAR(*demandPerHour(w), 500, 1e-12, "demand per hour");
  NEAR(*capacityPerHour(w), 300, 1e-12, "capacity per hour");
  NEAR(*utilisationPercent(w), 500.0 / 3, 1e-9, "utilisation over");
  CHECK(!meanQueuePerUnit(w), "queue unbounded over capacity");
  w.usesPerPersonPerHour = 0.03;
  NEAR(*demandPerHour(w), 150, 1e-12, "demand half");
  NEAR(*utilisationPercent(w), 50, 1e-12, "utilisation 50");
  NEAR(*meanQueuePerUnit(w), 0.5, 1e-12, "mean queue rho .5");
  w.maxUtilisationPercent = 80;
  CHECK(welfareUtilisationStatus(w) == WelfareUtilisationStatus::WithinEnteredMax, "util within");
  w.maxUtilisationPercent = 40;
  CHECK(welfareUtilisationStatus(w) == WelfareUtilisationStatus::OverEnteredMax, "util over");
  w.litresPerUse = 2; w.durationHours = 8;
  NEAR(*waterLitresPerHour(w), 300, 1e-12, "water per hour");
  NEAR(*totalWaterLitres(w), 2400, 1e-12, "total water");
  CHECK(!totalWasteLitres(w), "waste unknown fraction unentered");
  w.wasteFraction = 0.8;
  NEAR(*totalWasteLitres(w), 1920, 1e-12, "total waste");
  w.tankCapacityLitres = 1000;
  NEAR(*tankAutonomyHours(w), 10.0 / 3, 1e-12, "tank autonomy");
  CHECK(refillsNeeded(w) == 2, "refills beyond first fill");
  w.tankCapacityLitres = 2400;
  CHECK(refillsNeeded(w) == 0, "refills none exact tank");
  w.serviceIntervalHours = 3;
  CHECK(servicesNeeded(w) == 2, "services floor duration/interval");
  w.unitMassKg = 80;
  CHECK(!welfareTotalMassKg(w), "welfare mass partial unknown");
  w.consumablesMassKg = 50;
  NEAR(*welfareTotalMassKg(w), 850, 1e-12, "welfare mass both");
  w.minAccessDepthM = 2;
  CHECK(welfareAccessStatus(w) == WelfareAccessStatus::MeetsEnteredMinimum, "access exact");
  w.minAccessDepthM = 3;
  CHECK(welfareAccessStatus(w) == WelfareAccessStatus::BelowEnteredMinimum, "access below");
  CHECK(contains(explainWelfare(w), "PLANNING ONLY"), "welfare explain disclaimer");

  WelfareUnit wbad = welfare("Bad", WelfareKind::ToiletBlock); wbad.rows = 99;
  CHECK(unitsPerRow(wbad) == 0, "rows>units invalid");
  wbad = welfare("Bad2", WelfareKind::ToiletBlock); wbad.unitWidthM = kNaN;
  CHECK(hasCode(validateWelfare({wbad}), "non-finite"), "welfare non-finite");

  // -------------------------------------------------------- welfare validate
  WelfareUnit wa = welfare("WC A", WelfareKind::ToiletBlock);
  WelfareUnit wb = welfare("wc a", WelfareKind::UrinalBlock);
  auto wd = validateWelfare({wa, wb});
  CHECK(hasCode(wd, "duplicate-name"), "welfare dup ci");
  CHECK(hasCode(wd, "footprint-overlap"), "welfare overlap");
  CHECK(hasCode(wd, "access-limit-unknown"), "welfare access unknown info");
  wb.name = "WC B"; wb.base.x = wa.base.x + 12.9;
  CHECK(!hasCode(validateWelfare({wa, wb}), "footprint-overlap"), "welfare shared edge exempt");
  WelfareUnit wover = welfare("WC over", WelfareKind::ToiletBlock);
  wover.attendance = 5000; wover.personsPerUnit = 250;
  wover.usesPerPersonPerHour = 0.1; wover.serviceMinutesPerUse = 2;
  wover.wasteFraction = 1.5; wover.minAccessDepthM = 5;
  auto wd2 = validateWelfare({wover});
  CHECK(hasCode(wd2, "below-entered-ratio"), "below ratio diag");
  CHECK(hasCode(wd2, "demand-meets-or-exceeds-capacity"), "demand diag");
  CHECK(hasCode(wd2, "waste-fraction-over-1"), "waste fraction diag");
  CHECK(hasCode(wd2, "access-below-entered-min"), "access diag");
  WelfareUnit wratio = welfare("WC ratio", WelfareKind::ToiletBlock);
  wratio.attendance = 100;
  CHECK(hasCode(validateWelfare({wratio}), "ratio-unentered"), "ratio unentered info");

  // ------------------------------------------------------------ welfare book
  WelfareBook wbook;
  CHECK(wbook.add(wa), "wbook add");
  CHECK(!wbook.add(wa), "wbook dup");
  WelfareUnit wc = welfare("Acqua", WelfareKind::WaterPoint);
  wc.quantity = 2; wc.unitMassKg = 80; wc.consumablesMassKg = 50;
  wc.attendance = 5000; wc.usesPerPersonPerHour = 0.03;
  wc.serviceMinutesPerUse = 2; wc.litresPerUse = 2; wc.durationHours = 8;
  wc.personsPerUnit = 250;
  CHECK(wbook.add(wc), "wbook add water");
  CHECK(wbook.totalQuantity() == 3, "wbook quantity");
  CHECK(wbook.totalUnits() == 30, "wbook units qty");
  CHECK(!wbook.totalMassKg(), "wbook mass all-or-nothing");
  CHECK(!wbook.totalWaterLitresAll(), "wbook water all-or-nothing");
  CHECK(wbook.unknownMassCount() == 1, "wbook unknown mass");
  CHECK(wbook.belowRatioCount() == 1, "wbook below ratio");
  CHECK(wbook.mostUtilisedName() == "Acqua", "most utilised");
  CHECK(wbook.search("acqua").size() == 1, "wbook search IT");
  CHECK(wbook.byKind(WelfareKind::ToiletBlock).size() == 1, "wbook by kind");
  std::string wjson = wbook.toJson();
  CHECK(contains(wjson, "lumen-stage15-welfare"), "wjson kind");
  WelfareBook wbook2;
  CHECK(wbook2.fromJson(wjson, &err), "wjson roundtrip");
  CHECK(wbook2.units().size() == 2, "wjson count");
  NEAR(wbook2.find("Acqua")->litresPerUse, 2, 1e-12, "wjson litres");
  CHECK(!wbook2.fromJson("{\"units\":[{\"name\":\"X\",\"kind\":\"Nope\"}]}", &err), "wjson bad kind");
  std::string wcsv = wbook.scheduleCsv();
  CHECK(contains(wcsv, "PLANNING ONLY"), "wcsv disclaimer");
  CHECK(contains(wcsv, "unknown"), "wcsv unknown");
  CHECK(wbook.remove("wc a"), "wbook remove ci");
  NEAR(*wbook.totalMassKg(), 1700, 1e-9, "wbook mass qty");
  NEAR(*wbook.totalWaterLitresAll(), 4800, 1e-9, "wbook water qty");

  // ----------------------------------------------------------- ground kinds
  CHECK(std::string(toString(GroundKind::Trackway)) == "Trackway", "ground kind");
  CHECK(contains(groundKindNameIt(GroundKind::TurfProtection), "prato"), "ground IT");
  CHECK(groundKindFromString("pista carrabile") == GroundKind::Trackway, "pista");
  CHECK(groundKindFromString("Piastra stradale") == GroundKind::RoadPlate, "piastra ci");
  CHECK(!groundKindFromString("banana"), "ground garbage");
  CHECK(suggestGroundKind("protezione prato palco") == GroundKind::TurfProtection, "suggest turf");
  CHECK(suggestGroundKind("piastra acciaio scavo") == GroundKind::RoadPlate, "suggest plate");
  CHECK(suggestGroundKind("tappeto pedonale ingresso") == GroundKind::PedestrianMat, "suggest pedestrian");
  CHECK(suggestGroundKind("pannello deck backstage") == GroundKind::DeckPanel, "suggest deck");
  CHECK(suggestGroundKind("trackway carrabile") == GroundKind::Trackway, "suggest trackway");
  CHECK(!suggestGroundKind("mystery"), "suggest ground unknown");

  // -------------------------------------------------------- ground geometry
  GroundRun gr = ground("Trackway FOH", GroundKind::Trackway);  // 20x3, 3x1
  CHECK(panelsAlong(gr) == 7, "panels along ceil");
  CHECK(panelsAcross(gr) == 3, "panels across exact");
  CHECK(panelCount(gr) == 21, "panel count");
  NEAR(coveredLengthM(gr), 21, 1e-12, "covered length");
  NEAR(coveredWidthM(gr), 3, 1e-12, "covered width");
  NEAR(runAreaM2(gr), 60, 1e-12, "run area");
  NEAR(coveredAreaM2(gr), 63, 1e-12, "covered area");
  NEAR(overshootAreaM2(gr), 3, 1e-12, "overshoot area");
  NEAR(overshootPercent(gr), 5, 1e-12, "overshoot percent");
  CHECK(totalFixings(gr) == 84, "fixings");
  NEAR(panelVolumeM3(gr), 1.26, 1e-12, "panel volume");
  CHECK(!groundTotalMassKg(gr), "ground mass unknown");
  CHECK(!meanPressureKpa(gr), "pressure unknown load unentered");
  CHECK(groundPressureStatus(gr) == GroundPressureStatus::Unknown, "pressure status unknown");
  CHECK(groundGradientStatus(gr) == GroundGradientStatus::NotApplicable, "gradient n/a flat");
  GroundRun exact = ground("Exact", GroundKind::DeckPanel); exact.lengthM = 18;
  CHECK(panelCount(exact) == 18, "exact panels");
  NEAR(overshootPercent(exact), 0, 1e-12, "exact no overshoot");

  gr.panelMassKg = 30;
  CHECK(!groundTotalMassKg(gr), "ground mass partial unknown");
  gr.fixingsMassKgPerPanel = 2;
  NEAR(*groundTotalMassKg(gr), 672, 1e-12, "ground mass both");
  gr.loadKg = 6300;
  NEAR(*meanPressureKpa(gr), 0.980665, 1e-9, "mean pressure kPa");
  CHECK(!patchPressureKpa(gr), "patch unknown unentered");
  gr.contactPatchM2 = 0.5;
  NEAR(*patchPressureKpa(gr), 123.56379, 1e-6, "patch pressure");
  CHECK(!spreadPressureKpa(gr), "spread unknown factor unentered");
  gr.spreadFactor = 10;
  NEAR(*effectiveSpreadAreaM2(gr), 5, 1e-12, "spread area");
  NEAR(*spreadPressureKpa(gr), 12.356379, 1e-6, "spread pressure");
  gr.spreadFactor = 1000;
  NEAR(*effectiveSpreadAreaM2(gr), 63, 1e-12, "spread capped at covered");
  NEAR(*spreadPressureKpa(gr), *meanPressureKpa(gr), 1e-12, "capped spread = mean");
  gr.spreadFactor = 10; gr.maxPressureKpa = 20;
  CHECK(groundPressureStatus(gr) == GroundPressureStatus::WithinEnteredMax, "pressure within");
  gr.maxPressureKpa = 10;
  CHECK(groundPressureStatus(gr) == GroundPressureStatus::OverEnteredMax, "pressure over");
  gr.maxOvershootPercent = 5;
  CHECK(groundOvershootStatus(gr) == GroundOvershootStatus::WithinEnteredMax, "overshoot exact within");
  gr.maxOvershootPercent = 4;
  CHECK(groundOvershootStatus(gr) == GroundOvershootStatus::OverEnteredMax, "overshoot over");
  gr.minWidthM = 3;
  CHECK(groundWidthStatus(gr) == GroundWidthStatus::MeetsEnteredMinimum, "ground width exact");
  gr.minWidthM = 4;
  CHECK(groundWidthStatus(gr) == GroundWidthStatus::BelowEnteredMinimum, "ground width below");
  gr.gradientPercent = 8;
  CHECK(groundGradientStatus(gr) == GroundGradientStatus::Unknown, "gradient limit unknown");
  gr.maxGradientPercent = 10;
  CHECK(groundGradientStatus(gr) == GroundGradientStatus::WithinEnteredMax, "gradient within");
  gr.maxGradientPercent = 5;
  CHECK(groundGradientStatus(gr) == GroundGradientStatus::OverEnteredMax, "gradient over");
  CHECK(!stackCount(gr), "stacks unknown limit unentered");
  gr.maxStackPanels = 10;
  CHECK(stackCount(gr) == 3, "stack count ceil");
  NEAR(*stackFootprintM2(gr), 9, 1e-12, "stack footprint");
  CHECK(contains(explainGround(gr), "PLANNING ONLY"), "ground explain disclaimer");
  CHECK(contains(explainGround(gr), "21 panels"), "ground explain panels");

  GroundRun gbad = ground("Bad", GroundKind::Trackway); gbad.panelLengthM = 0;
  CHECK(panelCount(gbad) == 0, "invalid panel zero count");
  gbad = ground("Bad2", GroundKind::Trackway); gbad.widthM = kNaN;
  CHECK(hasCode(validateGround({gbad}), "non-finite"), "ground non-finite");

  // --------------------------------------------------------- ground validate
  GroundRun ga = ground("Run A", GroundKind::Trackway);
  GroundRun gb = ground("run a", GroundKind::PedestrianMat);
  auto gd = validateGround({ga, gb});
  CHECK(hasCode(gd, "duplicate-name"), "ground dup ci");
  CHECK(hasCode(gd, "footprint-overlap"), "ground overlap");
  gb.name = "Run B"; gb.base.x = ga.base.x + 21;
  CHECK(!hasCode(validateGround({ga, gb}), "footprint-overlap"), "ground shared edge exempt");
  GroundRun gover = ground("Run over", GroundKind::RoadPlate);
  gover.loadKg = 6300; gover.contactPatchM2 = 0.5; gover.spreadFactor = 0.5;
  gover.maxPressureKpa = 10; gover.maxOvershootPercent = 1; gover.minWidthM = 9;
  gover.gradientPercent = 20; gover.maxGradientPercent = 5;
  gover.panelLengthM = 30;
  auto gd2 = validateGround({gover});
  CHECK(hasCode(gd2, "pressure-over-entered-max"), "pressure diag");
  CHECK(hasCode(gd2, "overshoot-over-entered-max"), "overshoot diag");
  CHECK(hasCode(gd2, "width-below-entered-min"), "ground width diag");
  CHECK(hasCode(gd2, "gradient-over-entered-max"), "gradient diag");
  CHECK(hasCode(gd2, "spread-factor-below-1"), "spread below 1 diag");
  CHECK(hasCode(gd2, "panel-larger-than-run"), "panel larger diag");
  GroundRun glim = ground("Run limit", GroundKind::Trackway); glim.loadKg = 100;
  CHECK(hasCode(validateGround({glim}), "pressure-limit-unknown"), "pressure limit info");

  // ------------------------------------------------------------- ground book
  GroundBook gbook;
  CHECK(gbook.add(ga), "gbook add");
  CHECK(!gbook.add(ga), "gbook dup");
  GroundRun gc = ground("Prato", GroundKind::TurfProtection);
  gc.quantity = 2; gc.panelMassKg = 30; gc.fixingsMassKgPerPanel = 2;
  gc.loadKg = 6300; gc.contactPatchM2 = 0.5; gc.spreadFactor = 10;
  gc.maxPressureKpa = 10;
  CHECK(gbook.add(gc), "gbook add turf");
  CHECK(gbook.totalQuantity() == 3, "gbook quantity");
  CHECK(gbook.totalPanels() == 63, "gbook panels qty");
  NEAR(gbook.totalCoveredAreaM2(), 189, 1e-9, "gbook covered qty");
  CHECK(!gbook.totalMassKg(), "gbook mass all-or-nothing");
  CHECK(gbook.unknownMassCount() == 1, "gbook unknown mass");
  CHECK(gbook.overPressureCount() == 1, "gbook over pressure");
  CHECK(gbook.largestRunName().has_value(), "largest present");
  CHECK(gbook.search("prato").size() == 1, "gbook search IT");
  CHECK(gbook.byKind(GroundKind::Trackway).size() == 1, "gbook by kind");
  std::string gjson = gbook.toJson();
  CHECK(contains(gjson, "lumen-stage15-ground"), "gjson kind");
  GroundBook gbook2;
  CHECK(gbook2.fromJson(gjson, &err), "gjson roundtrip");
  CHECK(gbook2.runs().size() == 2, "gjson count");
  NEAR(gbook2.find("Prato")->spreadFactor, 10, 1e-12, "gjson spread");
  CHECK(!gbook2.fromJson("{\"runs\":[{\"name\":\"X\",\"kind\":\"Nope\"}]}", &err), "gjson bad kind");
  std::string gcsv = gbook.scheduleCsv();
  CHECK(contains(gcsv, "PLANNING ONLY"), "gcsv disclaimer");
  CHECK(contains(gcsv, "unknown"), "gcsv unknown");
  CHECK(gbook.remove("run a"), "gbook remove ci");
  NEAR(*gbook.totalMassKg(), 1344, 1e-9, "gbook mass qty");

  // ------------------------------------------------------------------- perf
  {
    std::vector<EntryGate> gates; std::vector<WelfareUnit> units;
    std::vector<GroundRun> runs;
    for (int i = 0; i < 300; ++i) {
      auto x = gate("G" + std::to_string(i), GateKind::ScannerLane);
      x.base.x = i * 20.0; x.attendance = 5000; x.windowMinutes = 60;
      gates.push_back(x);
      auto y = welfare("W" + std::to_string(i), WelfareKind::ToiletBlock);
      y.base.x = i * 20.0; y.attendance = 5000; y.personsPerUnit = 250;
      units.push_back(y);
      auto z = ground("R" + std::to_string(i), GroundKind::Trackway);
      z.base.x = i * 30.0; z.loadKg = 6000;
      runs.push_back(z);
    }
    const auto t0 = std::chrono::steady_clock::now();
    auto v1 = validateEntryGates(gates);
    auto v2 = validateWelfare(units);
    auto v3 = validateGround(runs);
    const double secs = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - t0).count();
    std::printf("perf smoke: 300+300+300 validation %.3f s (diags %zu/%zu/%zu)\n",
                secs, v1.size(), v2.size(), v3.size());
    CHECK(secs < 2.0, "perf smoke under 2 s");
  }

  std::printf("stage15: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}
