// LUMEN stage16 tests — marquee, signage, parking (planning models).
#include "lumen/stage16/stage16.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using namespace lumen::stage16;
static int checks = 0, fails = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; \
  std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b) CHECK(std::abs((a) - (b)) < 1e-9)
static bool hasCodeM(const std::vector<MarqueeDiagnostic>& d, const char* c) {
  for (auto& x : d) { if (x.code == c) return true; }
  return false; }
static bool hasCodeS(const std::vector<SignDiagnostic>& d, const char* c) {
  for (auto& x : d) { if (x.code == c) return true; }
  return false; }
static bool hasCodeP(const std::vector<ParkingDiagnostic>& d, const char* c) {
  for (auto& x : d) { if (x.code == c) return true; }
  return false; }

int main() {
  // ---------- marquee ----------
  Marquee m; m.name = "Main Tent";
  CHECK(marqueeBayCount(m) == 4); NEAR(marqueeActualBayLengthM(m), 5);
  NEAR(marqueeFootprintM2(m), 200); NEAR(marqueePerimeterM(m), 60);
  NEAR(marqueeRoofSlopeLengthM(m), std::sqrt(25 + 2.25));
  NEAR(marqueeRoofAreaM2(m), 40 * std::sqrt(27.25));
  NEAR(marqueeGableAreaM2(m), 15); NEAR(marqueeSidewallAreaM2(m), 150);
  NEAR(marqueeCoverAreaM2(m), 40 * std::sqrt(27.25) + 165);
  CHECK(marqueeWallPanelCount(m) == 12); NEAR(marqueeDoorTotalWidthM(m), 4);
  NEAR(marqueeVolumeM3(m), 500 + 150); CHECK(marqueeAnchorCount(m) == 10);
  CHECK(!marqueeTotalBallastKg(m)); CHECK(!marqueeBallastShortfallKg(m));
  CHECK(!marqueeCapacityPersons(m)); CHECK(!marqueeOccupancyUtilisation(m));
  CHECK(!marqueeTotalMassKg(m));
  CHECK(marqueeSpanStatus(m) == MarqueeSpanStatus::Unknown);
  CHECK(marqueeEaveStatus(m) == MarqueeEaveStatus::Unknown);
  CHECK(marqueeBayStatus(m) == MarqueeBayStatus::Unknown);
  CHECK(marqueeBallastStatus(m) == MarqueeBallastStatus::Unknown);
  CHECK(marqueeOccupancyStatus(m) == MarqueeOccupancyStatus::Unknown);
  CHECK(explainMarquee(m).find(kMarqueeDisclaimer) != std::string::npos);
  CHECK(explainMarquee(m).find("unknown") != std::string::npos);

  Marquee odd = m; odd.lengthM = 22;  // ceil bays, actual pitch shrinks
  CHECK(marqueeBayCount(odd) == 5); NEAR(marqueeActualBayLengthM(odd), 4.4);
  CHECK(marqueeAnchorCount(odd) == 12);
  Marquee half = m; half.sidewallCoverage = 0.5;
  NEAR(marqueeSidewallAreaM2(half), 75); CHECK(marqueeWallPanelCount(half) == 6);
  Marquee open = m; open.sidewallCoverage = 0;
  NEAR(marqueeSidewallAreaM2(open), 0); CHECK(marqueeWallPanelCount(open) == 0);
  Marquee flat = m; flat.ridgeHeightM = flat.eaveHeightM;
  NEAR(marqueeRoofSlopeLengthM(flat), 5); NEAR(marqueeGableAreaM2(flat), 0);
  NEAR(marqueeVolumeM3(flat), 500);

  Marquee f = m; f.ballastKgPerAnchor = 100; f.requiredBallastKg = 1200;
  NEAR(*marqueeTotalBallastKg(f), 1000); NEAR(*marqueeBallastShortfallKg(f), 200);
  CHECK(marqueeBallastStatus(f) == MarqueeBallastStatus::BelowEnteredRequirement);
  f.ballastKgPerAnchor = 150;
  NEAR(*marqueeBallastShortfallKg(f), 0);
  CHECK(marqueeBallastStatus(f) == MarqueeBallastStatus::MeetsEnteredRequirement);
  f.areaPerPersonM2 = 2; CHECK(marqueeCapacityPersons(f) == 100);
  f.occupancyPersons = 80; NEAR(*marqueeOccupancyUtilisation(f), 0.8);
  CHECK(marqueeOccupancyStatus(f) == MarqueeOccupancyStatus::WithinEnteredCapacity);
  f.occupancyPersons = 101;
  CHECK(marqueeOccupancyStatus(f) == MarqueeOccupancyStatus::OverEnteredCapacity);
  f.frameMassKgPerBay = 200; CHECK(!marqueeTotalMassKg(f));  // both or unknown
  f.coverMassKgPerM2 = 1;
  NEAR(*marqueeTotalMassKg(f), 800 + marqueeCoverAreaM2(f));
  f.maxSpanM = 9; CHECK(marqueeSpanStatus(f) == MarqueeSpanStatus::OverEnteredMax);
  f.maxSpanM = 10; CHECK(marqueeSpanStatus(f) == MarqueeSpanStatus::WithinEnteredMax);
  f.minEaveHeightM = 3; CHECK(marqueeEaveStatus(f) == MarqueeEaveStatus::BelowEnteredMinimum);
  f.minEaveHeightM = 2.5; CHECK(marqueeEaveStatus(f) == MarqueeEaveStatus::MeetsEnteredMinimum);
  f.maxBayLengthM = 4; CHECK(marqueeBayStatus(f) == MarqueeBayStatus::OverEnteredMax);
  f.maxBayLengthM = 5; CHECK(marqueeBayStatus(f) == MarqueeBayStatus::WithinEnteredMax);

  CHECK(std::string(toString(MarqueeKind::Pagoda)) == "Pagoda");
  CHECK(std::string(marqueeKindNameIt(MarqueeKind::FrameTent)) == "Tendostruttura");
  CHECK(marqueeKindFromString("pagoda") == MarqueeKind::Pagoda);
  CHECK(marqueeKindFromString("Pensilina") == MarqueeKind::Canopy);
  CHECK(!marqueeKindFromString("igloo"));
  CHECK(suggestMarqueeKind("Pagoda catering") == MarqueeKind::Pagoda);
  CHECK(suggestMarqueeKind("tenda stretch lounge") == MarqueeKind::StretchTent);
  CHECK(suggestMarqueeKind("pensilina ingresso") == MarqueeKind::Canopy);
  CHECK(suggestMarqueeKind("pole tent") == MarqueeKind::PoleTent);
  CHECK(suggestMarqueeKind("tendostruttura palco") == MarqueeKind::FrameTent);
  CHECK(!suggestMarqueeKind("xyz"));

  Marquee bad = m; bad.ridgeHeightM = 2;
  CHECK(hasCodeM(validateMarquee({bad}), "ridge-below-eave"));
  bad = m; bad.sidewallCoverage = 1.5;
  CHECK(hasCodeM(validateMarquee({bad}), "coverage-out-of-range"));
  bad = m; bad.lengthM = 0;
  CHECK(hasCodeM(validateMarquee({bad}), "invalid-geometry"));
  bad = m; bad.doorCount = 40;
  CHECK(hasCodeM(validateMarquee({bad}), "doors-exceed-perimeter"));
  bad = m; bad.sidewallHeightM = 3;
  CHECK(hasCodeM(validateMarquee({bad}), "sidewall-above-eave"));
  bad = m; bad.occupancyPersons = 50;
  CHECK(hasCodeM(validateMarquee({bad}), "density-unknown"));
  bad = f;  // occupancy 101 over capacity 100
  CHECK(hasCodeM(validateMarquee({bad}), "occupancy-over-entered-capacity"));
  bad = m; bad.base.y = -1;
  CHECK(hasCodeM(validateMarquee({bad}), "base-below-ground"));
  bad = m; bad.lengthM = std::numeric_limits<double>::quiet_NaN();
  CHECK(hasCodeM(validateMarquee({bad}), "non-finite"));
  Marquee dup = m; dup.name = "main tent";
  CHECK(hasCodeM(validateMarquee({m, dup}), "duplicate-name"));
  Marquee near1 = m; near1.base = {30, 0, 24};  // shared edge x: 20 apart = (20+20)/2
  CHECK(!hasCodeM(validateMarquee({m, near1}), "footprint-overlap"));
  near1.base.x = 19;
  CHECK(hasCodeM(validateMarquee({m, near1}), "footprint-overlap"));
  CHECK(validateMarquee({m}).empty());

  MarqueeBook mb; CHECK(mb.add(m)); CHECK(!mb.add(dup));
  Marquee m2 = f; m2.name = "VIP, \"A\""; m2.base = {40, 0, 24}; m2.quantity = 2;
  CHECK(mb.add(m2));
  CHECK(mb.find("main tent") != nullptr); CHECK(mb.find("nope") == nullptr);
  CHECK(mb.search("pagoda").empty()); CHECK(mb.search("main tent").size() == 1);
  CHECK(mb.search("").size() == 2);
  CHECK(mb.byKind(MarqueeKind::FrameTent).size() == 2);
  CHECK(mb.totalQuantity() == 3); CHECK(mb.totalBays() == 12);
  NEAR(mb.totalFootprintM2(), 600);
  CHECK(!mb.totalMassKg());  // m unknown -> all-or-nothing
  CHECK(!mb.totalBallastKg()); CHECK(mb.unknownMassCount() == 1);
  CHECK(mb.overOccupancyCount() == 1);
  CHECK(mb.largestMarqueeName().has_value());
  std::string mj = mb.toJson();
  MarqueeBook mb2; std::string err;
  CHECK(mb2.fromJson(mj, &err)); CHECK(mb2.marquees().size() == 2);
  CHECK(mb2.find("VIP, \"A\"") != nullptr);
  NEAR(mb2.find("VIP, \"A\"")->ballastKgPerAnchor, 150);
  CHECK(!mb2.fromJson("{}", &err)); CHECK(!err.empty());
  CHECK(!mb2.fromJson(mj + "x", &err));
  CHECK(mb2.marquees().size() == 2);  // unchanged on failure
  std::string mcsv = mb.scheduleCsv();
  CHECK(mcsv.find(kMarqueeDisclaimer) != std::string::npos);
  CHECK(mcsv.find("\"VIP, \"\"A\"\"\"") != std::string::npos);
  CHECK(mcsv.find("unknown") != std::string::npos);
  CHECK(mb.remove("MAIN TENT")); CHECK(!mb.remove("MAIN TENT"));

  // ---------- signage ----------
  Sign s; s.name = "Gate A arrow";
  NEAR(signAreaM2(s), 0.48); NEAR(signTotalFaceAreaM2(s), 0.48);
  NEAR(signPerimeterM(s), 3.2); NEAR(signAspectRatio(s), 3);
  NEAR(signFrameLengthM(s), 3.2);
  NEAR(signBottomHeightM(s), 2.0); NEAR(signTopHeightM(s), 2.4);
  CHECK(!signReadableDistanceM(s)); CHECK(!signRequiredLetterHeightM(s));
  CHECK(signCharsPerLine(s) == 20); CHECK(signCharCapacity(s) == 40);
  CHECK(!signTextUtilisation(s)); CHECK(!signTotalMassKg(s));
  CHECK(signReadabilityStatus(s) == SignReadabilityStatus::Unknown);
  CHECK(signLetterStatus(s) == SignLetterStatus::Unknown);
  CHECK(signMountStatus(s) == SignMountStatus::Unknown);
  CHECK(signLuxStatus(s) == SignLuxStatus::NotApplicable);
  CHECK(signTextStatus(s) == SignTextStatus::Unknown);
  CHECK(explainSign(s).find(kSignageDisclaimer) != std::string::npos);

  Sign ds = s; ds.doubleSided = true;
  NEAR(signTotalFaceAreaM2(ds), 0.96); NEAR(signFrameLengthM(ds), 6.4);
  Sign g = s; g.viewingRatio = 200; g.viewingDistanceM = 15;
  NEAR(*signReadableDistanceM(g), 20); NEAR(*signRequiredLetterHeightM(g), 0.075);
  CHECK(signReadabilityStatus(g) == SignReadabilityStatus::MeetsEnteredDistance);
  g.viewingDistanceM = 25;
  CHECK(signReadabilityStatus(g) == SignReadabilityStatus::BelowEnteredDistance);
  g.minLetterHeightM = 0.12;
  CHECK(signLetterStatus(g) == SignLetterStatus::BelowEnteredMinimum);
  g.minLetterHeightM = 0.1;
  CHECK(signLetterStatus(g) == SignLetterStatus::MeetsEnteredMinimum);
  g.minMountHeightM = 1.5; g.maxMountHeightM = 3;
  CHECK(signMountStatus(g) == SignMountStatus::WithinEnteredRange);
  g.mountHeightM = 1.2;
  CHECK(signMountStatus(g) == SignMountStatus::BelowEnteredMinimum);
  g.mountHeightM = 3.5;
  CHECK(signMountStatus(g) == SignMountStatus::AboveEnteredMaximum);
  g.mountHeightM = 2.2; g.illuminationLux = 100;
  CHECK(signLuxStatus(g) == SignLuxStatus::Unknown);  // min unentered
  g.minIlluminationLux = 150;
  CHECK(signLuxStatus(g) == SignLuxStatus::BelowEnteredMinimum);
  g.illuminationLux = 200;
  CHECK(signLuxStatus(g) == SignLuxStatus::MeetsEnteredMinimum);
  g.textChars = 30; NEAR(*signTextUtilisation(g), 0.75);
  CHECK(signTextStatus(g) == SignTextStatus::FitsEnteredText);
  g.textChars = 41; CHECK(signTextStatus(g) == SignTextStatus::OverEnteredText);
  g.panelMassKgPerM2 = 5; CHECK(!signTotalMassKg(g));  // both or unknown
  g.frameMassKg = 2; NEAR(*signTotalMassKg(g), 0.48 * 5 + 2);

  CHECK(std::string(toString(SignKind::Wayfinding)) == "Wayfinding");
  CHECK(std::string(signKindNameIt(SignKind::Schedule)) == "Programma");
  CHECK(signKindFromString("orientamento") == SignKind::Wayfinding);
  CHECK(signKindFromString("AccessibleInfo") == SignKind::AccessibleInfo);
  CHECK(!signKindFromString("neon"));
  CHECK(suggestSignKind("cartello accessibile") == SignKind::AccessibleInfo);
  CHECK(suggestSignKind("sponsor wall") == SignKind::Sponsor);
  CHECK(suggestSignKind("orari palco") == SignKind::Schedule);
  CHECK(suggestSignKind("freccia uscita") == SignKind::Wayfinding);
  CHECK(suggestSignKind("ingresso principale") == SignKind::Identification);
  CHECK(suggestSignKind("info point") == SignKind::Information);
  CHECK(!suggestSignKind("xyz"));

  Sign sbad = s; sbad.letterHeightM = 0.5;
  CHECK(hasCodeS(validateSignage({sbad}), "letter-taller-than-panel"));
  CHECK(hasCodeS(validateSignage({sbad}), "lines-exceed-panel"));
  sbad = s; sbad.mountHeightM = 0.1;
  CHECK(hasCodeS(validateSignage({sbad}), "panel-below-ground"));
  sbad = s; sbad.viewingDistanceM = 10;
  CHECK(hasCodeS(validateSignage({sbad}), "ratio-unknown"));
  sbad = s; sbad.minMountHeightM = 3; sbad.maxMountHeightM = 2;
  CHECK(hasCodeS(validateSignage({sbad}), "mount-range-inverted"));
  sbad = g; sbad.viewingDistanceM = 25;
  CHECK(hasCodeS(validateSignage({sbad}), "below-entered-distance"));
  sbad = s; sbad.widthM = -1;
  CHECK(hasCodeS(validateSignage({sbad}), "invalid-geometry"));
  sbad = s; sbad.heightM = std::numeric_limits<double>::infinity();
  CHECK(hasCodeS(validateSignage({sbad}), "non-finite"));
  Sign sdup = s; sdup.name = "gate a arrow";
  CHECK(hasCodeS(validateSignage({s, sdup}), "duplicate-name"));
  Sign snear = s; snear.name = "Other"; snear.base.x = s.base.x + 1.2;  // shared edge
  CHECK(!hasCodeS(validateSignage({s, snear}), "footprint-overlap"));
  snear.base.x = s.base.x + 1.0;
  CHECK(hasCodeS(validateSignage({s, snear}), "footprint-overlap"));
  snear.mountHeightM = 5;  // same plan spot, different height: no overlap
  CHECK(!hasCodeS(validateSignage({s, snear}), "footprint-overlap"));
  CHECK(validateSignage({s}).empty());

  SignBook sb; CHECK(sb.add(s)); CHECK(!sb.add(sdup));
  Sign s2 = g; s2.name = "Programma, palco"; s2.base = {20, 0, 16}; s2.quantity = 3;
  s2.doubleSided = true;
  CHECK(sb.add(s2));
  CHECK(sb.find("GATE A ARROW") != nullptr); CHECK(sb.find("nope") == nullptr);
  CHECK(sb.search("arrow").size() == 1); CHECK(sb.search("").size() == 2);
  CHECK(sb.byKind(SignKind::Wayfinding).size() == 2);
  CHECK(sb.totalQuantity() == 4);
  NEAR(sb.totalFaceAreaM2(), 0.48 + 3 * 0.96);
  CHECK(!sb.totalMassKg()); CHECK(sb.unknownMassCount() == 1);
  CHECK(sb.unreadableCount() == 1);  // s2: 20 m modelled < 25 m entered
  CHECK(sb.largestSignName().has_value());
  std::string sj = sb.toJson();
  SignBook sb2; CHECK(sb2.fromJson(sj, &err)); CHECK(sb2.signs().size() == 2);
  CHECK(sb2.find("Programma, palco")->doubleSided);
  CHECK(sb2.find("Programma, palco")->textChars == 41);
  CHECK(!sb2.fromJson("{\"signs\":[{\"name\":\"x\",\"kind\":\"Neon\"}]}", &err));
  CHECK(sb2.signs().size() == 2);
  std::string scsv = sb.scheduleCsv();
  CHECK(scsv.find(kSignageDisclaimer) != std::string::npos);
  CHECK(scsv.find("\"Programma, palco\"") != std::string::npos);
  CHECK(scsv.find("unknown") != std::string::npos);
  CHECK(sb.remove("gate a arrow")); CHECK(!sb.remove("gate a arrow"));

  // ---------- parking ----------
  ParkingBlock p; p.name = "North cars";
  CHECK(parkingBayCount(p) == 40);
  NEAR(parkingBlockLengthM(p), 50); NEAR(parkingBlockDepthM(p), 16);
  NEAR(parkingFootprintM2(p), 800); NEAR(parkingBayAreaM2(p), 12.5);
  NEAR(parkingAreaPerBayM2(p), 20); NEAR(parkingMarkingLengthM(p), 500);
  CHECK(!parkingAccessibleRequired(p)); CHECK(!parkingAccessibleShortfall(p));
  CHECK(!parkingRequiredBays(p)); CHECK(!parkingBayShortfall(p));
  CHECK(!parkingUtilisation(p)); CHECK(!parkingCapacityPersons(p));
  CHECK(!parkingPaintLitres(p)); CHECK(!parkingTotalMassKg(p));
  CHECK(parkingCapacityStatus(p) == ParkingCapacityStatus::Unknown);
  CHECK(parkingAccessibleStatus(p) == ParkingAccessibleStatus::NotApplicable);
  CHECK(parkingBayWidthStatus(p) == ParkingBayWidthStatus::Unknown);
  CHECK(parkingAisleStatus(p) == ParkingAisleStatus::Unknown);
  CHECK(parkingWalkingStatus(p) == ParkingWalkingStatus::Unknown);
  CHECK(explainParking(p).find(kParkingDisclaimer) != std::string::npos);

  ParkingBlock one = p; one.rows = 1;
  NEAR(parkingBlockDepthM(one), 5);  // no aisle with a single row
  CHECK(parkingAisleStatus(one) == ParkingAisleStatus::NotApplicable);
  ParkingBlock three = p; three.rows = 3;
  NEAR(parkingBlockDepthM(three), 27); CHECK(parkingBayCount(three) == 60);

  ParkingBlock q = p; q.accessibleFraction = 0.05; q.accessibleBays = 1;
  CHECK(parkingAccessibleRequired(q) == 2);
  CHECK(parkingAccessibleShortfall(q) == 1);
  CHECK(parkingAccessibleStatus(q) == ParkingAccessibleStatus::BelowEnteredFraction);
  q.accessibleBays = 2;
  CHECK(parkingAccessibleShortfall(q) == 0);
  CHECK(parkingAccessibleStatus(q) == ParkingAccessibleStatus::MeetsEnteredFraction);
  q.expectedVehicles = 90; q.turnoverPerBay = 2;
  CHECK(parkingRequiredBays(q) == 45); CHECK(parkingBayShortfall(q) == 5);
  NEAR(*parkingUtilisation(q), 90.0 / 80);
  CHECK(parkingCapacityStatus(q) == ParkingCapacityStatus::BelowEnteredDemand);
  q.expectedVehicles = 80;
  CHECK(parkingRequiredBays(q) == 40); CHECK(parkingBayShortfall(q) == 0);
  CHECK(parkingCapacityStatus(q) == ParkingCapacityStatus::MeetsEnteredDemand);
  q.turnoverPerBay = 0;  // unentered turnover modelled as 1
  CHECK(parkingRequiredBays(q) == 80);
  q.turnoverPerBay = 2; q.personsPerVehicle = 3;
  NEAR(*parkingCapacityPersons(q), 240);
  q.minBayWidthM = 2.6;
  CHECK(parkingBayWidthStatus(q) == ParkingBayWidthStatus::BelowEnteredMinimum);
  q.minBayWidthM = 2.5;
  CHECK(parkingBayWidthStatus(q) == ParkingBayWidthStatus::MeetsEnteredMinimum);
  q.minAisleWidthM = 7;
  CHECK(parkingAisleStatus(q) == ParkingAisleStatus::BelowEnteredMinimum);
  q.minAisleWidthM = 6;
  CHECK(parkingAisleStatus(q) == ParkingAisleStatus::MeetsEnteredMinimum);
  q.walkingDistanceM = 400; q.maxWalkingDistanceM = 300;
  CHECK(parkingWalkingStatus(q) == ParkingWalkingStatus::OverEnteredMax);
  q.maxWalkingDistanceM = 500;
  CHECK(parkingWalkingStatus(q) == ParkingWalkingStatus::WithinEnteredMax);
  q.markingPaintLitresPerBay = 0.5; NEAR(*parkingPaintLitres(q), 20);
  q.wheelStopMassKgPerBay = 10; CHECK(!parkingTotalMassKg(q));  // both or unknown
  q.signageMassKg = 30; NEAR(*parkingTotalMassKg(q), 430);

  CHECK(std::string(toString(ParkingKind::Coach)) == "Coach");
  CHECK(std::string(parkingKindNameIt(ParkingKind::Bicycle)) == "Biciclette");
  CHECK(parkingKindFromString("pullman") == ParkingKind::Coach);
  CHECK(parkingKindFromString("Moto") == ParkingKind::Motorcycle);
  CHECK(!parkingKindFromString("helicopter"));
  CHECK(suggestParkingKind("posti accessibili") == ParkingKind::AccessibleBay);
  CHECK(suggestParkingKind("pullman artisti") == ParkingKind::Coach);
  CHECK(suggestParkingKind("camion produzione") == ParkingKind::Truck);
  CHECK(suggestParkingKind("rastrelliera bici") == ParkingKind::Bicycle);
  CHECK(suggestParkingKind("moto staff") == ParkingKind::Motorcycle);
  CHECK(suggestParkingKind("parcheggio auto") == ParkingKind::Car);
  CHECK(!suggestParkingKind("xyz"));

  ParkingBlock pbad = p; pbad.accessibleBays = 41;
  CHECK(hasCodeP(validateParking({pbad}), "accessible-exceeds-bays"));
  pbad = p; pbad.accessibleFraction = 1.5;
  CHECK(hasCodeP(validateParking({pbad}), "accessible-fraction-over-1"));
  pbad = p; pbad.aisleWidthM = 0;
  CHECK(hasCodeP(validateParking({pbad}), "aisle-missing"));
  pbad = p; pbad.expectedVehicles = 10;
  CHECK(hasCodeP(validateParking({pbad}), "turnover-unentered"));
  pbad = q; pbad.expectedVehicles = 200;
  CHECK(hasCodeP(validateParking({pbad}), "below-entered-demand"));
  pbad = p; pbad.rows = 0;
  CHECK(hasCodeP(validateParking({pbad}), "invalid-geometry"));
  pbad = p; pbad.bayWidthM = std::numeric_limits<double>::quiet_NaN();
  CHECK(hasCodeP(validateParking({pbad}), "non-finite"));
  pbad = p; pbad.base.y = -2;
  CHECK(hasCodeP(validateParking({pbad}), "base-below-ground"));
  ParkingBlock pdup = p; pdup.name = "NORTH CARS";
  CHECK(hasCodeP(validateParking({p, pdup}), "duplicate-name"));
  ParkingBlock pnear = p; pnear.name = "East"; pnear.base.x = p.base.x + 50;
  CHECK(!hasCodeP(validateParking({p, pnear}), "footprint-overlap"));  // shared edge
  pnear.base.x = p.base.x + 49;
  CHECK(hasCodeP(validateParking({p, pnear}), "footprint-overlap"));
  CHECK(validateParking({p}).empty());

  ParkingBook pb; CHECK(pb.add(p)); CHECK(!pb.add(pdup));
  ParkingBlock p2 = q; p2.name = "Crew, west"; p2.base = {60, 0, 30}; p2.quantity = 2;
  CHECK(pb.add(p2));
  CHECK(pb.find("north cars") != nullptr); CHECK(pb.find("nope") == nullptr);
  CHECK(pb.search("crew").size() == 1); CHECK(pb.search("").size() == 2);
  CHECK(pb.byKind(ParkingKind::Car).size() == 2);
  CHECK(pb.totalQuantity() == 3); CHECK(pb.totalBays() == 120);
  NEAR(pb.totalFootprintM2(), 2400);
  CHECK(!pb.totalMassKg()); CHECK(!pb.totalPaintLitres());  // all-or-nothing
  CHECK(pb.unknownMassCount() == 1); CHECK(pb.belowDemandCount() == 0);
  CHECK(pb.largestBlockName().has_value());
  std::string pj = pb.toJson();
  ParkingBook pb2; CHECK(pb2.fromJson(pj, &err)); CHECK(pb2.blocks().size() == 2);
  CHECK(pb2.find("Crew, west")->accessibleBays == 2);
  NEAR(pb2.find("Crew, west")->turnoverPerBay, 2);
  CHECK(!pb2.fromJson("[]", &err)); CHECK(pb2.blocks().size() == 2);
  std::string pcsv = pb.scheduleCsv();
  CHECK(pcsv.find(kParkingDisclaimer) != std::string::npos);
  CHECK(pcsv.find("\"Crew, west\"") != std::string::npos);
  CHECK(pcsv.find("unknown") != std::string::npos);
  CHECK(pb.remove("NORTH CARS")); CHECK(!pb.remove("NORTH CARS"));

  // ---------- perf smoke ----------
  std::vector<Marquee> manyM; std::vector<Sign> manyS; std::vector<ParkingBlock> manyP;
  for (int i = 0; i < 300; ++i) {
    Marquee x; x.name = "M" + std::to_string(i); x.base = {i * 30.0, 0, 24};
    x.occupancyPersons = 50; x.areaPerPersonM2 = 2; manyM.push_back(x);
    Sign y; y.name = "S" + std::to_string(i); y.base = {i * 3.0, 0, 16};
    y.viewingRatio = 200; y.viewingDistanceM = 10; manyS.push_back(y);
    ParkingBlock z; z.name = "P" + std::to_string(i); z.base = {i * 60.0, 0, 30};
    z.expectedVehicles = 30; manyP.push_back(z);
  }
  auto t0 = std::chrono::steady_clock::now();
  auto dm = validateMarquee(manyM); auto dsg = validateSignage(manyS);
  auto dp = validateParking(manyP);
  double secs = std::chrono::duration<double>(
      std::chrono::steady_clock::now() - t0).count();
  std::printf("perf: 300+300+300 validation %.3f s (diags %zu/%zu/%zu)\n",
              secs, dm.size(), dsg.size(), dp.size());
  CHECK(secs < 5.0);

  std::printf("stage16: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}
