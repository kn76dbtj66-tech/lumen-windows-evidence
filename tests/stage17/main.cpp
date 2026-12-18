// LUMEN stage17 tests — stands, vendors, site power (planning models).
#include "lumen/stage17/stage17.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using namespace lumen::stage17;
static int checks = 0, fails = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; \
  std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b) CHECK(std::abs((a) - (b)) < 1e-9)
template <typename D> static bool hasCode(const std::vector<D>& d, const char* c) {
  for (auto& x : d) { if (x.code == c) return true; }
  return false;
}

int main() {
  // ---------- stands ----------
  Stand st; st.name = "Main Grandstand";
  NEAR(standDepthM(st), 8); NEAR(standFootprintM2(st), 160);
  NEAR(standPerimeterM(st), 56); NEAR(standTopRowHeightM(st), 4.0);
  NEAR(standSlopeDeg(st), 26.56505117707799);
  NEAR(standUsableWidthM(st), 17.6); NEAR(standAisleAreaM2(st), 19.2);
  CHECK(standSeatsPerRow(st) == 35); CHECK(standCapacityPersons(st) == 350);
  CHECK(!standCapacityShortfall(st)); CHECK(!standCapacityUtilisation(st));
  CHECK(!standTotalMassKg(st));
  CHECK(standHeightStatus(st) == StandHeightStatus::Unknown);
  CHECK(standRowDepthStatus(st) == StandRowDepthStatus::Unknown);
  CHECK(standRiseStatus(st) == StandRiseStatus::Unknown);
  CHECK(standSlopeStatus(st) == StandSlopeStatus::Unknown);
  CHECK(standCapacityStatus(st) == StandCapacityStatus::Unknown);
  CHECK(explainStand(st).find(kStandsDisclaimer) != std::string::npos);
  CHECK(validateStands({st}).empty());

  Stand one = st; one.rows = 1;
  NEAR(standTopRowHeightM(one), 0.4); NEAR(standSlopeDeg(one), 0);
  CHECK(standCapacityPersons(one) == 35);
  Stand noAisle = st; noAisle.aisleCount = 0;
  NEAR(standUsableWidthM(noAisle), 20); CHECK(standSeatsPerRow(noAisle) == 40);
  CHECK(standCapacityPersons(noAisle) == 400);
  Stand exact = st; exact.widthM = 10; exact.aisleCount = 0; exact.seatWidthM = 0.5;
  CHECK(standSeatsPerRow(exact) == 20);  // exact division not floored away

  Stand f = st; f.requiredCapacity = 400;
  CHECK(standCapacityShortfall(f) == 50); NEAR(*standCapacityUtilisation(f), 0.875);
  CHECK(standCapacityStatus(f) == StandCapacityStatus::BelowEnteredRequirement);
  f.requiredCapacity = 350;
  CHECK(standCapacityShortfall(f) == 0);
  CHECK(standCapacityStatus(f) == StandCapacityStatus::MeetsEnteredRequirement);
  f.structureMassKgPerM2 = 25; CHECK(!standTotalMassKg(f));  // both or unknown
  f.seatMassKg = 4; NEAR(*standTotalMassKg(f), 25 * 160 + 4 * 350);
  f.maxHeightM = 3.9; CHECK(standHeightStatus(f) == StandHeightStatus::OverEnteredMax);
  f.maxHeightM = 4; CHECK(standHeightStatus(f) == StandHeightStatus::WithinEnteredMax);
  f.minRowDepthM = 0.9;
  CHECK(standRowDepthStatus(f) == StandRowDepthStatus::BelowEnteredMinimum);
  f.minRowDepthM = 0.8;
  CHECK(standRowDepthStatus(f) == StandRowDepthStatus::MeetsEnteredMinimum);
  f.maxRowRiseM = 0.3; CHECK(standRiseStatus(f) == StandRiseStatus::OverEnteredMax);
  f.maxRowRiseM = 0.4; CHECK(standRiseStatus(f) == StandRiseStatus::WithinEnteredMax);
  f.maxSlopeDeg = 25; CHECK(standSlopeStatus(f) == StandSlopeStatus::OverEnteredMax);
  f.maxSlopeDeg = 30; CHECK(standSlopeStatus(f) == StandSlopeStatus::WithinEnteredMax);

  CHECK(std::string(toString(StandKind::Bleacher)) == "Bleacher");
  CHECK(std::string(standKindNameIt(StandKind::Grandstand)) == "Tribuna");
  CHECK(standKindFromString("gradinata") == StandKind::Bleacher);
  CHECK(standKindFromString("Accessible platform") == StandKind::AccessiblePlatform);
  CHECK(!standKindFromString("igloo"));
  CHECK(suggestStandKind("Tribuna VIP") == StandKind::Grandstand);
  CHECK(suggestStandKind("wheelchair platform") == StandKind::AccessiblePlatform);
  CHECK(suggestStandKind("piattaforma stampa") == StandKind::PressPlatform);
  CHECK(suggestStandKind("standing terrace north") == StandKind::StandingTerrace);
  CHECK(suggestStandKind("bleacher block B") == StandKind::Bleacher);
  CHECK(!suggestStandKind("xyz"));

  Stand bad = st; bad.rows = 0;
  CHECK(hasCode(validateStands({bad}), "invalid-geometry"));
  bad = st; bad.aisleCount = 20;
  CHECK(hasCode(validateStands({bad}), "aisles-exceed-width"));
  bad = st; bad.requiredCapacity = 999;
  CHECK(hasCode(validateStands({bad}), "capacity-below-entered-requirement"));
  bad = st; bad.maxHeightM = 2;
  CHECK(hasCode(validateStands({bad}), "height-over-entered-max"));
  bad = st; bad.base.y = -1;
  CHECK(hasCode(validateStands({bad}), "base-below-ground"));
  bad = st; bad.widthM = std::numeric_limits<double>::quiet_NaN();
  CHECK(hasCode(validateStands({bad}), "non-finite"));
  Stand dup = st; dup.name = "main grandstand";
  CHECK(hasCode(validateStands({st, dup}), "duplicate-name"));
  Stand near1 = st; near1.base.x = 20;  // shared edge exempt
  CHECK(!hasCode(validateStands({st, near1}), "footprint-overlap"));
  near1.base.x = 19;
  CHECK(hasCode(validateStands({st, near1}), "footprint-overlap"));
  near1.base = {0, 0, 38};  // shared depth edge (8 apart) exempt
  CHECK(!hasCode(validateStands({st, near1}), "footprint-overlap"));

  StandBook sb; CHECK(sb.add(st)); CHECK(!sb.add(dup));
  Stand st2 = f; st2.name = "VIP, \"A\""; st2.base = {40, 0, 30}; st2.quantity = 2;
  st2.requiredCapacity = 999;
  CHECK(sb.add(st2));
  CHECK(sb.find("main grandstand") != nullptr); CHECK(sb.find("nope") == nullptr);
  CHECK(sb.search("tribuna").size() == 2); CHECK(sb.search("").size() == 2);
  CHECK(sb.byKind(StandKind::Grandstand).size() == 2);
  CHECK(sb.byKind(StandKind::Bleacher).empty());
  CHECK(sb.totalQuantity() == 3); CHECK(sb.totalCapacityPersons() == 1050);
  NEAR(sb.totalFootprintM2(), 480);
  CHECK(!sb.totalMassKg());  // st unknown -> all-or-nothing
  CHECK(sb.unknownMassCount() == 1); CHECK(sb.belowCapacityCount() == 1);
  CHECK(sb.largestStandName().has_value());
  std::string sj = sb.toJson();
  StandBook sb2; std::string err;
  CHECK(sb2.fromJson(sj, &err)); CHECK(sb2.stands().size() == 2);
  CHECK(sb2.find("VIP, \"A\"") != nullptr);
  CHECK(sb2.find("VIP, \"A\"")->requiredCapacity == 999);
  CHECK(!sb2.fromJson("{}", &err)); CHECK(!err.empty());
  CHECK(!sb2.fromJson(sj + "x", &err));
  CHECK(sb2.stands().size() == 2);  // unchanged on failure
  std::string scsv = sb.scheduleCsv();
  CHECK(scsv.find(kStandsDisclaimer) != std::string::npos);
  CHECK(scsv.find("\"VIP, \"\"A\"\"\"") != std::string::npos);
  CHECK(scsv.find("unknown") != std::string::npos);
  CHECK(sb.remove("MAIN GRANDSTAND")); CHECK(!sb.remove("MAIN GRANDSTAND"));

  // ---------- vendors ----------
  Vendor v; v.name = "Burger Row";
  NEAR(vendorFootprintM2(v), 18); NEAR(vendorPerimeterM(v), 18);
  NEAR(vendorFrontagePerPointM(v), 1.5); NEAR(vendorThroughputPerHour(v), 240);
  CHECK(!vendorThroughputTotal(v)); CHECK(!vendorDemandUtilisation(v));
  NEAR(vendorQueueAreaM2(v), 24); CHECK(!vendorQueueCapacityPersons(v));
  CHECK(!vendorTotalPowerKw(v)); CHECK(!vendorTotalWaterLitres(v));
  CHECK(!vendorTotalMassKg(v));
  CHECK(vendorThroughputStatus(v) == VendorThroughputStatus::Unknown);
  CHECK(vendorPowerStatus(v) == VendorPowerStatus::Unknown);
  CHECK(vendorFrontageStatus(v) == VendorFrontageStatus::Unknown);
  CHECK(vendorQueueStatus(v) == VendorQueueStatus::Unknown);
  CHECK(explainVendor(v).find(kVendorsDisclaimer) != std::string::npos);
  CHECK(validateVendors({v}).empty());
  Vendor noQueue = v; noQueue.queueDepthM = 0;
  CHECK(vendorQueueStatus(noQueue) == VendorQueueStatus::NotApplicable);
  Vendor slow = v; slow.secondsPerCustomer = 120;
  NEAR(vendorThroughputPerHour(slow), 120);

  Vendor g = v; g.openHours = 10; g.expectedCustomers = 3000;
  NEAR(*vendorThroughputTotal(g), 2400); NEAR(*vendorDemandUtilisation(g), 1.25);
  CHECK(vendorThroughputStatus(g) == VendorThroughputStatus::BelowEnteredDemand);
  g.expectedCustomers = 2400;
  CHECK(vendorThroughputStatus(g) == VendorThroughputStatus::MeetsEnteredDemand);
  g.powerKw = 16; CHECK(vendorPowerStatus(g) == VendorPowerStatus::Unknown);
  g.maxPowerKw = 15; CHECK(vendorPowerStatus(g) == VendorPowerStatus::OverEnteredSupply);
  g.maxPowerKw = 16; CHECK(vendorPowerStatus(g) == VendorPowerStatus::WithinEnteredSupply);
  NEAR(*vendorTotalPowerKw(g), 16);
  g.waterLitresPerHour = 50; NEAR(*vendorTotalWaterLitres(g), 500);
  g.minFrontagePerPointM = 2;
  CHECK(vendorFrontageStatus(g) == VendorFrontageStatus::BelowEnteredMinimum);
  g.minFrontagePerPointM = 1.5;
  CHECK(vendorFrontageStatus(g) == VendorFrontageStatus::MeetsEnteredMinimum);
  g.queueAreaPerPersonM2 = 0.5; CHECK(vendorQueueCapacityPersons(g) == 48);
  g.maxQueuePersons = 40; CHECK(vendorQueueStatus(g) == VendorQueueStatus::OverEnteredMax);
  g.maxQueuePersons = 48; CHECK(vendorQueueStatus(g) == VendorQueueStatus::WithinEnteredMax);
  g.unitMassKg = 800; CHECK(!vendorTotalMassKg(g));  // both or unknown
  g.fitoutMassKgPerM2 = 20; NEAR(*vendorTotalMassKg(g), 800 + 360);

  CHECK(std::string(toString(VendorKind::Merchandise)) == "Merchandise");
  CHECK(std::string(vendorKindNameIt(VendorKind::Food)) == "Ristoro");
  CHECK(vendorKindFromString("bevande") == VendorKind::Beverage);
  CHECK(!vendorKindFromString("igloo"));
  CHECK(suggestVendorKind("Merch shop west") == VendorKind::Merchandise);
  CHECK(suggestVendorKind("Info point") == VendorKind::Information);
  CHECK(suggestVendorKind("birra bar") == VendorKind::Beverage);
  CHECK(suggestVendorKind("catering pizza") == VendorKind::Food);
  CHECK(suggestVendorKind("charging lockers") == VendorKind::Service);
  CHECK(suggestVendorKind("sponsor activation") == VendorKind::Sponsor);
  CHECK(!suggestVendorKind("xyz"));

  Vendor badv = v; badv.servicePoints = 0;
  CHECK(hasCode(validateVendors({badv}), "no-service-points"));
  badv = v; badv.secondsPerCustomer = 0;
  CHECK(hasCode(validateVendors({badv}), "invalid-service-time"));
  badv = v; badv.widthM = 0;
  CHECK(hasCode(validateVendors({badv}), "invalid-geometry"));
  badv = v; badv.expectedCustomers = 100;
  CHECK(hasCode(validateVendors({badv}), "demand-without-open-hours"));
  badv = g; badv.expectedCustomers = 9999;
  CHECK(hasCode(validateVendors({badv}), "throughput-below-entered-demand"));
  badv = v; badv.base.y = -1;
  CHECK(hasCode(validateVendors({badv}), "base-below-ground"));
  badv = v; badv.depthM = std::numeric_limits<double>::infinity();
  CHECK(hasCode(validateVendors({badv}), "non-finite"));
  Vendor dupv = v; dupv.name = "burger row";
  CHECK(hasCode(validateVendors({v, dupv}), "duplicate-name"));
  Vendor nearv = v; nearv.base.x = -8;  // 6 apart = shared edge, exempt
  CHECK(!hasCode(validateVendors({v, nearv}), "footprint-overlap"));
  nearv.base.x = -9;
  CHECK(hasCode(validateVendors({v, nearv}), "footprint-overlap"));

  VendorBook vb; CHECK(vb.add(v)); CHECK(!vb.add(dupv));
  Vendor v2 = g; v2.name = "Merch, \"B\""; v2.kind = VendorKind::Merchandise;
  v2.base = {14, 0, 20}; v2.quantity = 2; v2.expectedCustomers = 9999;
  CHECK(vb.add(v2));
  CHECK(vb.find("burger row") != nullptr); CHECK(vb.find("nope") == nullptr);
  CHECK(vb.search("ristoro").size() == 1); CHECK(vb.search("").size() == 2);
  CHECK(vb.byKind(VendorKind::Merchandise).size() == 1);
  CHECK(vb.totalQuantity() == 3); CHECK(vb.totalServicePoints() == 12);
  NEAR(vb.totalFootprintM2(), 54); NEAR(vb.totalThroughputPerHour(), 720);
  CHECK(!vb.totalPowerKw()); CHECK(!vb.totalMassKg());  // v unknown
  CHECK(vb.unknownPowerCount() == 1); CHECK(vb.unknownMassCount() == 1);
  CHECK(vb.belowDemandCount() == 1);
  CHECK(vb.busiestVendorName().has_value());
  std::string vj = vb.toJson();
  VendorBook vb2;
  CHECK(vb2.fromJson(vj, &err)); CHECK(vb2.vendors().size() == 2);
  CHECK(vb2.find("Merch, \"B\"") != nullptr);
  NEAR(vb2.find("Merch, \"B\"")->powerKw, 16);
  CHECK(!vb2.fromJson("{}", &err)); CHECK(!vb2.fromJson(vj + "x", &err));
  CHECK(vb2.vendors().size() == 2);
  std::string vcsv = vb.scheduleCsv();
  CHECK(vcsv.find(kVendorsDisclaimer) != std::string::npos);
  CHECK(vcsv.find("\"Merch, \"\"B\"\"\"") != std::string::npos);
  CHECK(vcsv.find("unknown") != std::string::npos);
  CHECK(vb.remove("BURGER ROW")); CHECK(!vb.remove("BURGER ROW"));

  // ---------- site power ----------
  PowerUnit u; u.name = "Genny 1";
  NEAR(powerFootprintM2(u), 4.5);
  CHECK(!powerUsableKva(u)); CHECK(!powerCapacityKw(u));  // derate/pf unentered
  CHECK(!powerLoadUtilisation(u)); CHECK(!powerHeadroomKw(u));
  CHECK(!powerRuntimeHours(u)); CHECK(!powerFuelNeededLitres(u));
  CHECK(!powerFuelShortfallLitres(u)); CHECK(!powerCurrentA(u));
  CHECK(!powerVoltageDropV(u)); CHECK(!powerVoltageDropFraction(u));
  CHECK(powerLoadStatus(u) == PowerLoadStatus::Unknown);
  CHECK(powerRuntimeStatus(u) == PowerRuntimeStatus::Unknown);
  CHECK(powerDropStatus(u) == PowerDropStatus::Unknown);
  CHECK(powerMassStatus(u) == PowerMassStatus::Unknown);
  CHECK(explainPowerUnit(u).find(kSitePowerDisclaimer) != std::string::npos);
  CHECK(explainPowerUnit(u).find("unknown") != std::string::npos);
  CHECK(hasCode(validateSitePower({u}), "derate-unentered"));
  PowerUnit mains = u; mains.kind = PowerKind::MainsFeed;
  CHECK(powerRuntimeStatus(mains) == PowerRuntimeStatus::NotApplicable);

  PowerUnit p = u; p.derateEntered = true; p.derateFraction = 0.1; p.powerFactor = 0.8;
  NEAR(*powerUsableKva(p), 90); NEAR(*powerCapacityKw(p), 72);
  CHECK(powerLoadStatus(p) == PowerLoadStatus::Unknown);  // load unentered
  p.loadKw = 54;
  NEAR(*powerLoadUtilisation(p), 0.75); NEAR(*powerHeadroomKw(p), 18);
  CHECK(powerLoadStatus(p) == PowerLoadStatus::WithinEnteredCapacity);
  p.loadKw = 80;
  CHECK(powerLoadStatus(p) == PowerLoadStatus::OverEnteredCapacity);
  NEAR(*powerHeadroomKw(p), -8);
  p.loadKw = 54;
  PowerUnit zeroDerate = u; zeroDerate.derateEntered = true; zeroDerate.derateFraction = 0;
  NEAR(*powerUsableKva(zeroDerate), 100);  // entered 0 is a real figure
  CHECK(!hasCode(validateSitePower({zeroDerate}), "derate-unentered"));

  p.fuelLitres = 200; p.fuelLitresPerHour = 20; p.requiredRuntimeHours = 12;
  NEAR(*powerRuntimeHours(p), 10); NEAR(*powerFuelNeededLitres(p), 240);
  NEAR(*powerFuelShortfallLitres(p), 40);
  CHECK(powerRuntimeStatus(p) == PowerRuntimeStatus::BelowEnteredRequirement);
  p.fuelLitres = 300; NEAR(*powerFuelShortfallLitres(p), 0);
  CHECK(powerRuntimeStatus(p) == PowerRuntimeStatus::MeetsEnteredRequirement);
  p.voltageV = 400; p.feederResistanceOhmPerM = 0.001;
  NEAR(*powerCurrentA(p), 168.75); NEAR(*powerVoltageDropV(p), 16.875);
  NEAR(*powerVoltageDropFraction(p), 0.0421875);
  CHECK(powerDropStatus(p) == PowerDropStatus::Unknown);  // limit unentered
  p.maxVoltageDropFraction = 0.04;
  CHECK(powerDropStatus(p) == PowerDropStatus::OverEnteredMax);
  p.maxVoltageDropFraction = 0.05;
  CHECK(powerDropStatus(p) == PowerDropStatus::WithinEnteredMax);
  p.unitMassKg = 2500; CHECK(powerMassStatus(p) == PowerMassStatus::Unknown);
  p.maxMassKg = 2000; CHECK(powerMassStatus(p) == PowerMassStatus::OverEnteredMax);
  p.maxMassKg = 3000; CHECK(powerMassStatus(p) == PowerMassStatus::WithinEnteredMax);

  CHECK(std::string(toString(PowerKind::DistroBoard)) == "Distro board");
  CHECK(std::string(powerKindNameIt(PowerKind::Generator)) == "Gruppo elettrogeno");
  CHECK(powerKindFromString("batteria") == PowerKind::BatteryUnit);
  CHECK(!powerKindFromString("igloo"));
  CHECK(suggestPowerKind("Quadro palco") == PowerKind::DistroBoard);
  CHECK(suggestPowerKind("feeder run FOH") == PowerKind::FeederRun);
  CHECK(suggestPowerKind("UPS batteria") == PowerKind::BatteryUnit);
  CHECK(suggestPowerKind("alimentazione di rete") == PowerKind::MainsFeed);
  CHECK(suggestPowerKind("gruppo elettrogeno 2") == PowerKind::Generator);
  CHECK(!suggestPowerKind("xyz"));

  PowerUnit badp = p; badp.powerFactor = 1.5;
  CHECK(hasCode(validateSitePower({badp}), "power-factor-out-of-range"));
  CHECK(!powerCapacityKw(badp));
  badp = p; badp.derateFraction = 1;
  CHECK(hasCode(validateSitePower({badp}), "derate-out-of-range"));
  CHECK(!powerUsableKva(badp));
  badp = u; badp.loadKw = 50;
  CHECK(hasCode(validateSitePower({badp}), "capacity-unknown"));
  badp = p; badp.loadKw = 999;
  CHECK(hasCode(validateSitePower({badp}), "load-over-entered-capacity"));
  badp = p; badp.fuelLitres = 10;
  CHECK(hasCode(validateSitePower({badp}), "runtime-below-entered-requirement"));
  badp = u; badp.ratedKva = 0;
  CHECK(hasCode(validateSitePower({badp}), "invalid-geometry"));
  badp = u; badp.base.y = -1;
  CHECK(hasCode(validateSitePower({badp}), "base-below-ground"));
  badp = u; badp.feederLengthM = std::numeric_limits<double>::quiet_NaN();
  CHECK(hasCode(validateSitePower({badp}), "non-finite"));
  PowerUnit dupp = u; dupp.name = "genny 1";
  CHECK(hasCode(validateSitePower({u, dupp}), "duplicate-name"));
  PowerUnit nearp = u; nearp.base.x = 19;  // 3 apart = shared edge, exempt
  CHECK(!hasCode(validateSitePower({u, nearp}), "footprint-overlap"));
  nearp.base.x = 18;
  CHECK(hasCode(validateSitePower({u, nearp}), "footprint-overlap"));

  PowerBook pb; CHECK(pb.add(u)); CHECK(!pb.add(dupp));
  PowerUnit p2 = p; p2.name = "Genny, \"2\""; p2.base = {24, 0, -14};
  p2.quantity = 2; p2.loadKw = 999;
  CHECK(pb.add(p2));
  CHECK(pb.find("genny 1") != nullptr); CHECK(pb.find("nope") == nullptr);
  CHECK(pb.search("elettrogeno").size() == 2); CHECK(pb.search("").size() == 2);
  CHECK(pb.byKind(PowerKind::Generator).size() == 2);
  CHECK(pb.totalQuantity() == 3); NEAR(pb.totalRatedKva(), 300);
  NEAR(pb.totalFootprintM2(), 13.5);
  CHECK(!pb.totalLoadKw()); CHECK(!pb.totalMassKg());  // u unknown
  CHECK(pb.unknownLoadCount() == 1); CHECK(pb.unknownMassCount() == 1);
  CHECK(pb.overLoadCount() == 1);
  CHECK(pb.largestUnitName().has_value());
  std::string pj = pb.toJson();
  PowerBook pb2;
  CHECK(pb2.fromJson(pj, &err)); CHECK(pb2.units().size() == 2);
  CHECK(pb2.find("Genny, \"2\"") != nullptr);
  CHECK(pb2.find("Genny, \"2\"")->derateEntered);
  NEAR(pb2.find("Genny, \"2\"")->derateFraction, 0.1);
  CHECK(!pb2.fromJson("{}", &err)); CHECK(!pb2.fromJson(pj + "x", &err));
  CHECK(pb2.units().size() == 2);
  std::string pcsv = pb.scheduleCsv();
  CHECK(pcsv.find(kSitePowerDisclaimer) != std::string::npos);
  CHECK(pcsv.find("\"Genny, \"\"2\"\"\"") != std::string::npos);
  CHECK(pcsv.find("unknown") != std::string::npos);
  CHECK(pb.remove("GENNY 1")); CHECK(!pb.remove("GENNY 1"));

  // ---------- perf smoke ----------
  auto t0 = std::chrono::steady_clock::now();
  std::vector<Stand> manyS; std::vector<Vendor> manyV; std::vector<PowerUnit> manyP;
  for (int i = 0; i < 300; ++i) {
    Stand a = f; a.name = "S" + std::to_string(i); a.base = {i * 25.0, 0, 30};
    manyS.push_back(a);
    Vendor b = g; b.name = "V" + std::to_string(i); b.base = {i * 10.0, 0, 20};
    manyV.push_back(b);
    PowerUnit c = p; c.name = "P" + std::to_string(i); c.base = {i * 6.0, 0, -14};
    manyP.push_back(c);
  }
  auto d1 = validateStands(manyS);
  auto d2 = validateVendors(manyV);
  auto d3 = validateSitePower(manyP);
  double secs = std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - t0).count();
  std::printf("perf: 300 stands + 300 vendors + 300 power units validation "
              "(%zu+%zu+%zu diagnostics) %.3f s\n",
              d1.size(), d2.size(), d3.size(), secs);
  CHECK(secs < 5.0);

  std::printf("stage17: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}
