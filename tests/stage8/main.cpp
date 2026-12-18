// stage8 tests: stage machinery, backstage spaces, cable runs/looms.
// Planning-model arithmetic only — machinery figures are not machinery
// certification, backstage figures are not egress compliance and cable
// figures are not electrical compliance (see headers).
#include "lumen/stage8/stage8.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using namespace lumen::stage8;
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
static Machine revolve(const std::string& name, double x, double z) {
  Machine m;
  m.name = name;
  m.kind = MachineKind::Revolve;
  m.centerXM = x;
  m.centerZM = z;
  m.diameterM = 8;
  m.maxRpm = 1.0;
  m.angularAccelDegS2 = 2.0;
  return m;
}
static Space room(const std::string& name, SpaceKind k, double x, double z,
                  double w, double d) {
  Space s;
  s.name = name;
  s.kind = k;
  s.centerXM = x;
  s.centerZM = z;
  s.widthM = w;
  s.depthM = d;
  return s;
}
static CableRun run(const std::string& name, CableKind k) {
  CableRun r;
  r.name = name;
  r.kind = k;
  r.fromLabel = "Dimmer rack";
  r.toLabel = "LX1 bar";
  r.waypoints = {{-6, 0, -1}, {-6, 6, -1}, {0, 6, -3}};
  return r;
}

int main() {
  const double kNaN = std::numeric_limits<double>::quiet_NaN();

  // ---------------------------------------------------------- move timing
  MoveProfile trap = planMove(180, 30, 10);
  CHECK(trap.valid && !trap.triangular, "trapezoid valid");
  NEAR(trap.accelS, 3.0, 1e-12, "trapezoid accel time");
  NEAR(trap.cruiseS, 3.0, 1e-12, "trapezoid cruise time");
  NEAR(trap.totalS, 9.0, 1e-12, "trapezoid total");
  NEAR(trap.peakSpeed, 30.0, 1e-12, "trapezoid peak");
  NEAR(moveMeanSpeed(trap), 20.0, 1e-12, "mean speed");
  MoveProfile tri = planMove(40, 30, 10);
  CHECK(tri.valid && tri.triangular, "triangular when short");
  NEAR(tri.peakSpeed, 20.0, 1e-12, "triangular peak sqrt(d*a)");
  NEAR(tri.totalS, 4.0, 1e-12, "triangular total");
  NEAR(tri.cruiseS, 0.0, 1e-12, "triangular no cruise");
  MoveProfile zero = planMove(0, 30, 10);
  CHECK(zero.valid && zero.totalS == 0, "zero move valid, zero time");
  CHECK(!planMove(10, 0, 10).valid, "zero speed invalid, never invented");
  CHECK(!planMove(10, 30, 0).valid, "zero accel invalid");
  CHECK(!planMove(kNaN, 30, 10).valid, "NaN invalid");
  NEAR(planMove(-180, 30, 10).totalS, 9.0, 1e-12, "distance is absolute");
  CHECK(moveMeanSpeed(MoveProfile{}) == 0, "mean speed invalid profile");

  // --------------------------------------------------------- machinery kinds
  CHECK(std::string(toString(MachineKind::Revolve)) == "Revolve", "kind");
  CHECK(contains(machineKindNameIt(MachineKind::Revolve), "girevole"),
        "kind IT");
  CHECK(machineKindFromString("botola") == MachineKind::Trap, "trap IT");
  CHECK(machineKindFromString("fossa orchestra") ==
            MachineKind::OrchestraPit,
        "pit IT");
  CHECK(machineKindFromString("Turntable") == MachineKind::Revolve,
        "turntable EN ci");
  CHECK(!machineKindFromString("banana"), "kind garbage rejected");
  CHECK(suggestMachineKind("Girevole principale") == MachineKind::Revolve,
        "suggest girevole");
  CHECK(suggestMachineKind("botola SL") == MachineKind::Trap,
        "suggest botola");
  CHECK(suggestMachineKind("piattaforma fossa") == MachineKind::PitLift,
        "suggest pit lift");
  CHECK(suggestMachineKind("fossa orchestra") == MachineKind::OrchestraPit,
        "suggest pit");
  CHECK(suggestMachineKind("elevatore scena") == MachineKind::StageLift,
        "suggest lift");
  CHECK(!suggestMachineKind("mystery box"), "suggest unknown is nullopt");

  // ------------------------------------------------------------ revolve math
  NEAR(revolveCircumferenceM(10), 31.4159, 1e-3, "circumference");
  CHECK(revolveCircumferenceM(0) == 0, "circumference invalid");
  NEAR(revolveRimSpeedMps(10, 1), 0.5236, 1e-3, "rim speed 1rpm d10");
  NEAR(revolveRpmForRimSpeed(10, revolveRimSpeedMps(10, 2)), 2.0, 1e-9,
       "rim speed inverse roundtrip");
  CHECK(revolveRpmForRimSpeed(0, 1) == 0, "rpm inverse invalid");
  NEAR(revolveRotationTimeS(180, 1), 30.0, 1e-12, "half turn at 1rpm");
  CHECK(revolveRotationTimeS(180, 0) == 0, "rotation unknown rpm");
  Machine rev = revolve("Revolve A", 0, -5);
  rev.maxRpm = 5;               // 30 deg/s
  rev.angularAccelDegS2 = 10;
  NEAR(planRevolveCue(rev, 180).totalS, 9.0, 1e-12, "revolve cue ramps");
  Machine revUnknown = revolve("Revolve B", 0, -5);
  revUnknown.maxRpm = 0;
  CHECK(!planRevolveCue(revUnknown, 180).valid,
        "cue invalid without entered rpm");
  rev.diameterM = 10;
  NEAR(revolveRimAccelMps2(rev), 0.8727, 1e-3, "rim accel deg->rad*r");
  NEAR(rev.footprintAreaM2(), 78.5398, 1e-3, "revolve footprint circle");
  NEAR(rev.radiusM(), 5.0, 1e-12, "revolve radius");
  CHECK(rev.bounds().valid, "revolve bounds valid");
  NEAR(rev.bounds().min.x, -5.0, 1e-12, "revolve bounds min x");

  // ---------------------------------------------------------------- lifts
  Machine lift;
  lift.name = "Trap SL";
  lift.kind = MachineKind::Trap;
  lift.centerXM = 3;
  lift.centerZM = -3;
  lift.widthM = 1;
  lift.depthM = 1;
  lift.travelM = 3;
  lift.maxSpeedMps = 0.3;
  lift.accelMps2 = 0.15;
  CHECK(lift.isLift(), "trap is a lift");
  NEAR(lift.footprintAreaM2(), 1.0, 1e-12, "trap footprint rect");
  CHECK(lift.radiusM() == 0, "rect machine radius 0");
  NEAR(planLiftMove(lift, 3).totalS, 12.0, 1e-9, "lift full travel time");
  NEAR(planLiftMove(lift, 99).totalS, 12.0, 1e-9,
       "lift distance clamped to travel");
  NEAR(liftCycleTimeS(lift), 24.0, 1e-9, "lift cycle up+return");
  Machine liftUnknown = lift;
  liftUnknown.maxSpeedMps = 0;
  CHECK(!planLiftMove(liftUnknown, 1).valid, "lift unknown speed invalid");
  CHECK(liftCycleTimeS(liftUnknown) == 0, "lift cycle unknown is 0");

  // ------------------------------------------------------------ orchestra pit
  CHECK(pitMusicianCapacity(12, 3) == 24, "pit capacity 36m2");
  CHECK(pitMusicianCapacity(2, 1) == 0, "pit too small after reserve");
  CHECK(pitMusicianCapacity(kNaN, 3) == 0, "pit NaN");
  NEAR(pitAreaNeededM2(24), 35.6, 1e-9, "pit area needed");
  CHECK(pitAreaNeededM2(0) == 0, "pit area zero musicians");
  CHECK(pitMusicianCapacity(12, 3, 2.0, 0) == 18, "pit entered figures");

  // -------------------------------------------------------------- utilization
  Machine m = revolve("Revolve C", 0, -5);
  m.loadMassKg = 500;
  CHECK(!machineUtilization(m), "unknown capacity has no utilization");
  CHECK(machineStatus(m) == MachineStatus::Unknown,
        "unknown capacity is Unknown, never Ok");
  CHECK(contains(explainMachineStatus(m), "Unknown"), "explain unknown");
  CHECK(contains(explainMachineStatus(m), "PLANNING ONLY"),
        "explain carries disclaimer");
  m.capacityKg = 1000;
  NEAR(*machineUtilization(m), 0.5, 1e-12, "utilization half");
  CHECK(machineStatus(m) == MachineStatus::WithinEntered, "within entered");
  m.loadMassKg = 900;
  CHECK(machineStatus(m) == MachineStatus::NearEntered, "near entered");
  m.loadMassKg = 1100;
  CHECK(machineStatus(m) == MachineStatus::OverEntered, "over entered");
  CHECK(std::string(toString(MachineStatus::OverEntered)) == "OverEntered",
        "status name");

  // ------------------------------------------------------- machinery validate
  StageBox box;  // 16 x 10
  Machine ok = revolve("Revolve OK", 0, -5);
  ok.capacityKg = 2000;
  ok.loadMassKg = 500;
  CHECK(validateMachine(ok, box).empty(), "clean revolve no diagnostics");
  Machine wide = revolve("Revolve Wide", 6, -5);
  wide.capacityKg = 2000;
  CHECK(hasCode(validateMachine(wide, box), "footprint-offstage"),
        "offstage width flagged");
  Machine down = revolve("Revolve Down", 0, -2);
  down.capacityKg = 2000;
  CHECK(hasCode(validateMachine(down, box), "footprint-downstage"),
        "crossing plaster line flagged");
  Machine pit;
  pit.name = "Pit";
  pit.kind = MachineKind::OrchestraPit;
  pit.centerZM = 2;  // downstage of plaster line: legitimate for a pit
  pit.widthM = 12;
  pit.depthM = 3;
  pit.capacityKg = 5000;
  CHECK(!hasCode(validateMachine(pit, box), "footprint-downstage"),
        "pit exempt from downstage check");
  Machine fast = revolve("Revolve Fast", 0, -5);
  fast.diameterM = 12;
  fast.maxRpm = 2;  // rim 1.26 m/s > 1.0 hint
  fast.capacityKg = 2000;
  CHECK(hasCode(validateMachine(fast, box), "rim-speed-high"),
        "rim speed hint");
  Machine noSpeed = revolve("Revolve Slow?", 0, -5);
  noSpeed.maxRpm = 0;
  noSpeed.angularAccelDegS2 = 0;
  CHECK(hasCode(validateMachine(noSpeed, box), "speed-unknown"),
        "speed unknown flagged");
  CHECK(hasCode(validateMachine(noSpeed, box), "capacity-unknown"),
        "capacity unknown flagged");
  Machine fastLift = lift;
  fastLift.maxSpeedMps = 0.9;
  fastLift.capacityKg = 1000;
  CHECK(hasCode(validateMachine(fastLift, box), "lift-speed-high"),
        "lift speed hint");
  Machine nanM = revolve("NaN", kNaN, -5);
  CHECK(hasCode(validateMachine(nanM, box), "non-finite"), "NaN flagged");

  // ------------------------------------------------------------- overlaps
  Machine r1 = revolve("R1", 0, -5), r2 = revolve("R2", 4, -5);
  auto ov = machineOverlaps({r1, r2});
  CHECK(ov.size() == 1, "two revolves overlap");
  CHECK(ov[0].overlapAreaM2 > 0 && ov[0].overlapAreaM2 < 50.27,
        "lens area sane");
  Machine r3 = revolve("R3", 0, -5);
  r3.diameterM = 2;  // fully inside r1
  auto ov2 = machineOverlaps({r1, r3});
  CHECK(ov2.size() == 1, "contained revolve overlaps");
  NEAR(ov2[0].overlapAreaM2, 3.1416, 1e-3, "contained area is small circle");
  Machine far = revolve("Far", 0, -5);
  far.centerXM = 20;
  CHECK(machineOverlaps({r1, far}).empty(), "separate revolves no overlap");
  Machine rectA = lift, rectB = lift;
  rectB.name = "Trap SR";
  rectB.centerXM = 3.5;  // 1m wide traps 0.5 apart: overlap 0.5 x 1
  auto ov3 = machineOverlaps({rectA, rectB});
  CHECK(ov3.size() == 1, "rect overlap found");
  NEAR(ov3[0].overlapAreaM2, 0.5, 1e-9, "rect overlap area exact");
  auto bookDiag = validateMachinery({r1, r2, r1}, box);
  CHECK(hasCode(bookDiag, "duplicate-name"), "duplicate names flagged");
  CHECK(hasCode(bookDiag, "footprint-overlap"), "overlap flagged book-wide");

  // ------------------------------------------------------------ machinery book
  MachineryBook mb;
  CHECK(mb.add(ok), "book add");
  CHECK(!mb.add(ok), "book duplicate rejected");
  Machine empty;
  CHECK(!mb.add(empty), "book empty name rejected");
  CHECK(mb.add(lift), "book add lift");
  CHECK(mb.find("revolve ok") != nullptr, "book find ci");
  CHECK(mb.byKind(MachineKind::Trap).size() == 1, "book by kind");
  CHECK(mb.search("girevole").size() == 1, "book search IT kind");
  CHECK(mb.totalFootprintM2() > 50, "book total footprint");
  const std::string mjson = mb.toJson();
  MachineryBook mb2;
  std::string err;
  CHECK(mb2.fromJson(mjson, &err), "machinery JSON roundtrip parses");
  CHECK(mb2.machines().size() == 2, "machinery JSON count");
  CHECK(mb2.find("Trap SL") && mb2.find("Trap SL")->travelM == 3,
        "machinery JSON fields survive");
  CHECK(!mb2.fromJson("{broken", &err), "machinery JSON garbage rejected");
  CHECK(mb2.machines().size() == 2, "failed parse leaves book intact");
  const std::string mcsv = mb.scheduleCsv();
  CHECK(mcsv.rfind(kMachineryDisclaimer, 0) == 0,
        "schedule CSV disclaimer first line");
  CHECK(contains(mcsv, "Revolve OK,Revolve"), "schedule CSV row");
  CHECK(mb.remove("trap sl"), "book remove ci");
  CHECK(!mb.remove("trap sl"), "book remove twice fails");

  // ----------------------------------------------------------- backstage kinds
  CHECK(std::string(spaceKindNameIt(SpaceKind::DressingRoom)) == "Camerino",
        "space kind IT");
  CHECK(spaceKindFromString("cambio rapido") == SpaceKind::QuickChange,
        "quick change IT");
  CHECK(spaceKindFromString("sartoria") == SpaceKind::CostumeStore,
        "sartoria IT");
  CHECK(!spaceKindFromString("banana"), "space kind garbage");
  CHECK(suggestSpaceKind("Camerino coro") == SpaceKind::DressingRoom,
        "suggest camerino");
  CHECK(suggestSpaceKind("cambio rapido SL") == SpaceKind::QuickChange,
        "suggest cambio rapido");
  CHECK(suggestSpaceKind("deposito attrezzeria") == SpaceKind::PropStore,
        "suggest attrezzeria");
  CHECK(suggestSpaceKind("quinta SL") == SpaceKind::Wing, "suggest quinta");
  CHECK(!suggestSpaceKind("mystery"), "suggest space unknown nullopt");
  NEAR(defaultAreaPerOccupantM2(SpaceKind::DressingRoom), 2.0, 1e-12,
       "default m2 dressing");
  CHECK(defaultAreaPerOccupantM2(SpaceKind::Corridor) == 0,
        "corridor not occupancy kind");

  // ------------------------------------------------------------ backstage math
  Space dress = room("Camerino 1", SpaceKind::DressingRoom, 11, -4, 4, 3);
  NEAR(dress.areaM2(), 12.0, 1e-12, "room area");
  NEAR(dress.clearWidthM(), 3.0, 1e-12, "clear width is short side");
  CHECK(!dress.areaPerOccupantM2(), "no occupants no per-person figure");
  dress.occupants = 6;
  NEAR(*dress.areaPerOccupantM2(), 2.0, 1e-12, "area per occupant");
  CHECK(suggestedOccupants(dress) == 6, "suggested occupants dressing");
  CHECK(suggestedOccupants(dress, 3.0) == 4, "suggested entered figure");
  Space makeup = room("Trucco", SpaceKind::Makeup, 11, -8, 5, 2);
  CHECK(suggestedOccupants(makeup) == 4, "suggested makeup 10/2.5");
  Space corridor = room("Corridoio", SpaceKind::Corridor, 10, -4, 8, 1.2);
  CHECK(suggestedOccupants(corridor) == 0, "corridor suggested 0");
  NEAR(railNeededM(100), 5.0, 1e-12, "rail needed default");
  NEAR(railNeededM(40, 0.1), 4.0, 1e-12, "rail needed entered");
  CHECK(railNeededM(0) == 0 && railNeededM(10, kNaN) == 0, "rail invalid");
  NEAR(corridorWidthHintM(100), 0.5, 1e-12, "corridor hint 5mm/person");
  CHECK(corridorWidthHintM(0) == 0, "corridor hint zero occupants");
  Space other = room("Camerino 2", SpaceKind::DressingRoom, 11, -1, 4, 3);
  NEAR(spaceDistanceM(dress, other), 3.0, 1e-12, "space distance");
  NEAR(distanceToEntranceM(dress, {8, 0, -4}), 3.0, 1e-12,
       "distance to entrance");
  const Space* near = nearestOfKind({dress, other}, SpaceKind::DressingRoom,
                                    {11, 0, 0});
  CHECK(near && near->name == "Camerino 2", "nearest of kind");
  CHECK(!nearestOfKind({dress}, SpaceKind::Wing, {0, 0, 0}),
        "nearest of absent kind nullptr");
  CHECK(contains(explainSpace(dress), "PLANNING ONLY"),
        "explain space disclaimer");

  // --------------------------------------------------------- company needs
  Space qc = room("Cambio SL", SpaceKind::QuickChange, 9, -2, 2, 2);
  qc.railLengthM = 2;
  dress.railLengthM = 3;
  Space props = room("Attrezzeria", SpaceKind::PropStore, -11, -6, 5, 4);
  std::vector<Space> spaces = {dress, makeup, qc, props};
  CompanyNeeds needs;
  needs.castCount = 20;         // capacity 6+4=10: shortfall
  needs.quickChangeBooths = 2;  // only 1: shortfall
  needs.railNeededM = 4;        // 3+2=5: ok
  needs.propStoreM2 = 30;       // 20 m2: shortfall
  auto nd = checkCompanyNeeds(spaces, needs);
  CHECK(hasCode(nd, "dressing-shortfall"), "dressing shortfall");
  CHECK(hasCode(nd, "quickchange-shortfall"), "quickchange shortfall");
  CHECK(hasCode(nd, "rail-ok"), "rail ok reported");
  CHECK(hasCode(nd, "propstore-shortfall"), "propstore shortfall");
  CompanyNeeds none;
  CHECK(checkCompanyNeeds(spaces, none).empty(),
        "unentered needs are not checked");
  CompanyNeeds met;
  met.castCount = 10;
  CHECK(hasCode(checkCompanyNeeds(spaces, met), "dressing-ok"),
        "met need reports info");

  // ------------------------------------------------------ backstage validate
  Space crowded = dress;
  crowded.occupants = 12;  // suggested 6
  CHECK(hasCode(validateBackstage({crowded}), "occupants-over-suggested"),
        "crowded flagged");
  Space narrow = corridor;
  narrow.occupants = 400;  // hint 2.0 m > clear 1.2 m
  CHECK(hasCode(validateBackstage({narrow}), "corridor-narrow"),
        "narrow corridor hint");
  Space qcNoRail = qc;
  qcNoRail.railLengthM = 0;
  CHECK(hasCode(validateBackstage({qcNoRail}), "quickchange-no-rail"),
        "quick change without rail info");
  auto sov = spaceOverlaps({dress, dress});
  CHECK(sov.size() == 1, "identical rooms overlap");
  NEAR(sov[0].overlapAreaM2, 12.0, 1e-9, "full overlap area");
  CHECK(hasCode(validateBackstage({dress, dress}), "duplicate-name"),
        "backstage duplicate flagged");
  Space nanS = room("NaN", SpaceKind::Office, kNaN, 0, 2, 2);
  CHECK(hasCode(validateBackstage({nanS}), "non-finite"), "space NaN");

  // ------------------------------------------------------------ backstage book
  BackstageBook bb;
  CHECK(bb.add(dress) && bb.add(makeup) && bb.add(qc) && bb.add(props),
        "backstage book adds");
  CHECK(!bb.add(dress), "backstage duplicate rejected");
  CHECK(bb.suggestedDressingCapacity() == 10, "dressing capacity total");
  NEAR(bb.totalRailM(), 5.0, 1e-12, "total rail");
  NEAR(bb.areaByKindM2(SpaceKind::PropStore), 20.0, 1e-12, "area by kind");
  CHECK(bb.totalOccupants() == 6, "total occupants");
  CHECK(bb.search("camerino").size() == 1, "backstage search IT");
  BackstageBook bb2;
  CHECK(bb2.fromJson(bb.toJson(), &err), "backstage JSON roundtrip");
  CHECK(bb2.spaces().size() == 4, "backstage JSON count");
  CHECK(bb2.find("Cambio SL") && bb2.find("Cambio SL")->railLengthM == 2,
        "backstage JSON fields");
  CHECK(!bb2.fromJson("[]", &err), "backstage JSON wrong shape rejected");
  const std::string bcsv = bb.scheduleCsv();
  CHECK(bcsv.rfind(kBackstageDisclaimer, 0) == 0,
        "backstage CSV disclaimer first");
  CHECK(contains(bcsv, "Camerino 1,DressingRoom"), "backstage CSV row");
  CHECK(bb.remove("Trucco"), "backstage remove");

  // -------------------------------------------------------------- cable kinds
  CHECK(std::string(cableKindNameIt(CableKind::Power)) == "Alimentazione",
        "cable kind IT");
  CHECK(cableKindFromString("fibra ottica") == CableKind::Fiber, "fiber IT");
  CHECK(cableKindFromString("SDI") == CableKind::Video, "sdi alias");
  CHECK(!cableKindFromString("banana"), "cable kind garbage");
  CHECK(suggestCableKind("DMX to LX1") == CableKind::Dmx, "suggest dmx");
  CHECK(suggestCableKind("alimentazione dimmer") == CableKind::Power,
        "suggest alimentazione");
  CHECK(suggestCableKind("fibra FOH") == CableKind::Fiber, "suggest fibra");
  CHECK(suggestCableKind("XLR microfono") == CableKind::Audio,
        "suggest xlr");
  CHECK(suggestCableKind("speakon L") == CableKind::Speaker,
        "suggest speakon");
  CHECK(!suggestCableKind("mystery"), "suggest cable unknown nullopt");
  NEAR(nominalMassKgPerM(CableKind::Power), 0.25, 1e-12, "nominal mass");

  // --------------------------------------------------------------- cable math
  CableRun pwr = run("PWR-01", CableKind::Power);
  // route: 6 up + sqrt(36+4)=6.3249 -> 12.3249
  NEAR(pwr.routeLengthM(), 12.3249, 1e-3, "route polyline length");
  NEAR(pwr.requiredLengthM(), 12.3249 * 1.1 + 2, 1e-3,
       "required = slack + loops");
  CableRun simple = run("SIMPLE", CableKind::Power);
  simple.waypoints = {{0, 0, 0}, {3, 0, 0}, {3, 4, 0}};
  NEAR(simple.routeLengthM(), 7.0, 1e-12, "simple route 3+4");
  NEAR(simple.requiredLengthM(), 9.7, 1e-9, "simple required 7*1.1+2");
  NEAR(simple.massKg(), 2.425, 1e-9, "simple nominal mass");
  simple.massKgPerM = 0.5;
  NEAR(simple.massKg(), 4.85, 1e-9, "entered mass overrides nominal");
  CableRun draft = run("DRAFT", CableKind::Dmx);
  draft.waypoints = {{0, 0, 0}};
  CHECK(draft.routeLengthM() == 0 && draft.requiredLengthM() == 0,
        "draft run zero lengths");
  CableRun negSlack = simple;
  negSlack.slackPct = -20;
  NEAR(negSlack.requiredLengthM(), 9.0, 1e-9,
       "negative slack treated as 0 in length");

  // ------------------------------------------------------------------- stock
  CHECK(chooseStockLength(9.7, {5, 10, 15}) == 10.0, "smallest fitting");
  CHECK(chooseStockLength(10, {5, 10, 15}) == 10.0, "exact fit chosen");
  CHECK(!chooseStockLength(60, {5, 10, 15}), "no stock fits is nullopt");
  CHECK(!chooseStockLength(kNaN, {10}), "NaN required no stock");
  CHECK(!builtinStockLengths(CableKind::Fiber).empty(), "builtin fiber");
  auto plan = planStock({simple});
  CHECK(plan.size() == 1 && plan[0].stockM == 10.0, "plan stock builtin");
  NEAR(plan[0].wasteM, 0.3, 1e-9, "stock waste");
  CableRun huge = run("HUGE", CableKind::Power);
  huge.waypoints = {{0, 0, 0}, {80, 0, 0}};
  auto planHuge = planStock({huge});
  CHECK(!planHuge[0].stockM, "huge run no stock, never undersized");
  auto counts = stockCounts({simple, simple, huge});
  CHECK(counts.size() == 2, "stock counts grouped");
  CHECK(counts[0].first == "Power 10m" && counts[0].second == 2,
        "stock count value");
  CHECK(contains(counts[1].first, "NO-STOCK"), "no-stock stays visible");

  // ------------------------------------------------------------------- looms
  CableRun dmx1 = run("DMX-01", CableKind::Dmx);
  CableRun dmx2 = run("DMX-02", CableKind::Dmx);
  dmx2.fromLabel = "dimmer rack";  // ci match
  CableRun otherRun = run("AUD-01", CableKind::Audio);
  otherRun.toLabel = "Stage box";
  auto looms = groupLooms({dmx1, dmx2, otherRun});
  CHECK(looms.size() == 2, "looms grouped by endpoints ci");
  CHECK(looms[0].runs.size() == 2, "loom members");
  NEAR(looms[0].longestRequiredM, dmx1.requiredLengthM(), 1e-9,
       "loom cut to longest");
  CHECK(looms[0].totalMassKg > 0, "loom mass");
  CHECK(groupLooms({}).empty(), "no runs no looms");

  // ------------------------------------------------------------ voltage drop
  CableRun feed = run("FEED", CableKind::Power);
  feed.waypoints = {{0, 0, 0}, {40, 0, 0}};
  feed.slackPct = 0;
  feed.serviceLoopPerEndM = 0;
  feed.currentA = 16;
  feed.conductorMm2 = 2.5;
  VoltageDrop vd = voltageDrop(feed);
  CHECK(vd.valid, "voltage drop valid");
  NEAR(vd.dropV, 8.96, 1e-9, "voltage drop 2*L*I*rho/A");
  NEAR(vd.dropPct, 3.8957, 1e-3, "voltage drop percent");
  CHECK(vd.overHint, "voltage drop over 3% hint");
  CHECK(!voltageDrop(feed, 5.0).overHint, "entered hint respected");
  CableRun noFigures = feed;
  noFigures.currentA = 0;
  CHECK(!voltageDrop(noFigures).valid,
        "voltage drop unknown without entered current");

  // ----------------------------------------------------------- cable validate
  CHECK(hasCode(validateCables({draft}), "route-missing"),
        "draft route flagged");
  CHECK(hasCode(validateCables({huge}), "no-stock-fits"),
        "no stock flagged error");
  CHECK(hasCode(validateCables({feed}), "voltage-drop-high"),
        "voltage drop flagged");
  CableRun noLabel = simple;
  noLabel.fromLabel.clear();
  CHECK(hasCode(validateCables({noLabel}), "endpoint-missing"),
        "endpoint missing flagged");
  CHECK(hasCode(validateCables({negSlack}), "slack-negative"),
        "negative slack flagged");
  CHECK(hasCode(validateCables({simple, simple}), "duplicate-name"),
        "cable duplicate flagged");
  CableRun clean = run("DMX-CLEAN", CableKind::Dmx);
  CHECK(validateCables({clean}).empty(), "clean run no diagnostics");
  CHECK(contains(explainCableRun(simple), "PLANNING ONLY"),
        "explain cable disclaimer");
  CHECK(contains(explainCableRun(huge), "NO stock"), "explain no stock");

  // --------------------------------------------------------------- cable book
  CableBook cb;
  CHECK(cb.add(pwr) && cb.add(dmx1) && cb.add(draft),
        "cable book adds incl draft");
  CHECK(!cb.add(pwr), "cable duplicate rejected");
  CHECK(cb.find("pwr-01") != nullptr, "cable find ci");
  CHECK(cb.byKind(CableKind::Dmx).size() == 2, "cable by kind");
  CHECK(cb.search("dimmer").size() == 3, "cable search endpoint");
  CHECK(cb.totalRequiredM() > 0 && cb.totalMassKg() > 0, "cable totals");
  CableBook cb2;
  CHECK(cb2.fromJson(cb.toJson(), &err), "cable JSON roundtrip");
  CHECK(cb2.runs().size() == 3, "cable JSON count");
  CHECK(cb2.find("PWR-01") && cb2.find("PWR-01")->waypoints.size() == 3,
        "cable JSON waypoints survive");
  NEAR(cb2.find("PWR-01")->routeLengthM(), pwr.routeLengthM(), 1e-9,
       "cable JSON route identical");
  CHECK(!cb2.fromJson("{\"runs\":[{\"name\":\"X\",\"kind\":\"banana\"}]}",
                       &err),
        "cable JSON bad kind rejected");
  const std::string ccsv = cb.pullSheetCsv();
  CHECK(ccsv.rfind(kCableDisclaimer, 0) == 0,
        "pull sheet disclaimer first");
  CHECK(contains(ccsv, "PWR-01,Power"), "pull sheet row");
  CHECK(cb.remove("DRAFT"), "cable remove");

  // -------------------------------------------------------------- perf smoke
  const auto t0 = std::chrono::steady_clock::now();
  std::vector<Machine> many;
  for (int i = 0; i < 1000; ++i)
    many.push_back(revolve("M" + std::to_string(i), (i % 50) * 7.0,
                           -5 - (i / 50) * 7.0));
  const auto manyOv = machineOverlaps(many);
  std::vector<CableRun> manyRuns;
  for (int i = 0; i < 2500; ++i)
    manyRuns.push_back(run("R" + std::to_string(i), CableKind::Dmx));
  const auto manyPlan = planStock(manyRuns);
  const auto manyLooms = groupLooms(manyRuns);
  const double secs = std::chrono::duration<double>(
                          std::chrono::steady_clock::now() - t0)
                          .count();
  CHECK(!manyOv.empty() && manyPlan.size() == 2500 &&
            manyLooms.size() == 1,
        "perf smoke results sane");
  CHECK(secs < 5.0, "perf smoke under 5s");
  std::printf("perf smoke: %.3fs (%zu overlaps)\n", secs, manyOv.size());

  std::printf("stage8: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}
