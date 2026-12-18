// stage10 tests: floor covering, orchestra layout, load-in route/cases.
// Planning-model arithmetic only — floor figures are not slip/fire/structural
// assessment, ensemble figures are not acoustic/egress assessment and
// load-in figures are not manual-handling assessment (see headers).
#include "lumen/stage10/stage10.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using namespace lumen::stage10;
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
static FloorZone zone(const std::string& name, CoveringKind k) {
  FloorZone z; z.name = name; z.kind = k; return z; // 12x10 at (0,-5)
}
static Section section(const std::string& name, SectionKind k) {
  Section s; s.name = name; s.kind = k; return s; // 12 players, 6/row
}
static RouteSegment seg(const std::string& name, SegmentKind k) {
  RouteSegment s; s.name = name; s.kind = k; return s;
}
static CaseItem kase(const std::string& name) {
  CaseItem c; c.name = name; return c; // 1.2x0.8x0.9
}

int main() {
  const double kNaN = std::numeric_limits<double>::quiet_NaN();
  const Vec3 conductor{0, 0, 0};

  // ------------------------------------------------------------- floor kinds
  CHECK(std::string(toString(CoveringKind::Marley)) == "Marley", "kind");
  CHECK(contains(coveringKindNameIt(CoveringKind::Carpet), "Moquette"), "kind IT");
  CHECK(coveringKindFromString("Moquette") == CoveringKind::Carpet, "carpet IT ci");
  CHECK(coveringKindFromString("pedana elastica") == CoveringKind::SprungTiles,
        "sprung IT");
  CHECK(!coveringKindFromString("banana"), "kind garbage rejected");
  CHECK(suggestCoveringKind("marley nero 12x10") == CoveringKind::Marley, "suggest marley");
  CHECK(suggestCoveringKind("moquette foyer") == CoveringKind::Carpet, "suggest moquette");
  CHECK(suggestCoveringKind("erba sintetica giardino") == CoveringKind::Turf, "suggest turf");
  CHECK(!suggestCoveringKind("mystery"), "suggest unknown nullopt");
  CHECK(isRollGoods(CoveringKind::Marley) && isRollGoods(CoveringKind::Turf), "roll goods");
  CHECK(!isRollGoods(CoveringKind::Plywood) && !isRollGoods(CoveringKind::PaintedDeck),
        "non-roll kinds");
  CHECK(stripDirectionFromString("profondita") == StripDirection::AlongDepth, "strip dir IT");
  CHECK(!stripDirectionFromString("diagonal"), "strip dir garbage");

  // ----------------------------------------------------------- floor strips
  FloorZone marley = zone("Marley main", CoveringKind::Marley);
  NEAR(marley.areaM2(), 120.0, 1e-12, "area");
  NEAR(marley.perimeterM(), 44.0, 1e-12, "perimeter/trim");
  auto b = marley.bounds();
  CHECK(b.valid, "bounds valid");
  NEAR(b.min.x, -6, 1e-12, "bounds SL/SR"); NEAR(b.max.z, 0, 1e-12, "bounds plaster");
  NEAR(b.min.z, -10, 1e-12, "bounds upstage");
  CHECK(marley.contains(6, 0) && marley.contains(-6, -10), "contains corners inclusive");
  CHECK(!marley.contains(6.01, -5) && !marley.contains(0, 0.01), "contains outside");
  NEAR(*effectiveStripWidthM(marley), 2.0, 1e-12, "effective width no overlap");
  CHECK(*stripCount(marley) == 5, "10m depth / 2m rolls = 5 strips");
  NEAR(stripLengthM(marley), 12.0, 1e-12, "strip runs along width");
  auto seams = seamOffsetsM(marley);
  CHECK(seams.size() == 4, "4 seams");
  NEAR(seams[0], 2.0, 1e-12, "seam 1 offset"); NEAR(seams[3], 8.0, 1e-12, "seam 4 offset");
  NEAR(*seamLengthM(marley), 48.0, 1e-12, "seam length 4x12");
  NEAR(*materialAreaM2(marley), 132.0, 1e-9, "material incl 10% waste");
  CHECK(*rollsNeeded(marley) == 3, "60m of strip / 20m rolls");
  NEAR(*lastRollOffcutM(marley), 0.0, 1e-12, "exact rolls, no offcut");

  FloorZone overlap = marley; overlap.seamOverlapM = 0.1;
  NEAR(*effectiveStripWidthM(overlap), 1.9, 1e-12, "effective width with overlap");
  CHECK(*stripCount(overlap) == 6, "overlap costs an extra strip");
  NEAR(seamOffsetsM(overlap)[0], 1.95, 1e-12, "seam centre in overlap");
  NEAR(seamOffsetsM(overlap)[1], 3.85, 1e-12, "second seam offset");

  FloorZone exact = marley; exact.depthM = 2.0;
  CHECK(*stripCount(exact) == 1, "one roll exactly covers");
  CHECK(seamOffsetsM(exact).empty(), "no seams single strip");
  NEAR(*seamLengthM(exact), 0.0, 1e-12, "zero seam length known");
  FloorZone two = marley; two.depthM = 4.0;
  CHECK(*stripCount(two) == 2, "exact multiple strips");

  FloorZone alongDepth = marley; alongDepth.strips = StripDirection::AlongDepth;
  CHECK(*stripCount(alongDepth) == 6, "along-depth strips across 12m width");
  NEAR(stripLengthM(alongDepth), 10.0, 1e-12, "strip runs along depth");
  NEAR(*seamLengthM(alongDepth), 50.0, 1e-12, "seam length along depth");

  FloorZone noRoll = marley; noRoll.rollWidthM = 0;
  CHECK(!effectiveStripWidthM(noRoll) && !stripCount(noRoll), "unknown roll width");
  CHECK(!seamLengthM(noRoll) && !materialAreaM2(noRoll) && !rollsNeeded(noRoll),
        "unknowns stay unknown");
  FloorZone badOverlap = marley; badOverlap.seamOverlapM = 2.0;
  CHECK(!stripCount(badOverlap), "overlap >= roll width unusable");
  FloorZone noRollLen = marley; noRollLen.rollLengthM = 0;
  CHECK(stripCount(noRollLen).has_value() && !rollsNeeded(noRollLen),
        "strips known, rolls unknown without roll length");
  FloorZone offcut = marley; offcut.rollLengthM = 25;
  CHECK(*rollsNeeded(offcut) == 3, "rolls ceil");
  NEAR(*lastRollOffcutM(offcut), 15.0, 1e-12, "offcut 75-60");
  FloorZone waste0 = marley; waste0.wastePercent = 0;
  NEAR(*materialAreaM2(waste0), 120.0, 1e-12, "zero waste material = strips area");
  FloorZone wasteBad = marley; wasteBad.wastePercent = -5;
  CHECK(!materialAreaM2(wasteBad), "negative waste rejected");

  // ------------------------------------------------------ floor tiles/paint
  FloorZone sprung = zone("Sprung", CoveringKind::SprungTiles);
  auto grid = tileGrid(sprung);
  CHECK(grid && grid->first == 24 && grid->second == 20, "tile grid 0.5m");
  CHECK(*tileCount(sprung) == 480, "tile count");
  sprung.widthM = 12.2;
  CHECK(*tileCount(sprung) == 25 * 20, "partial tiles counted whole");
  sprung.tileWidthM = 0;
  CHECK(!tileCount(sprung), "unknown tile size");
  CHECK(!stripCount(sprung), "tile kind has no strip maths");
  NEAR(stripLengthM(sprung), 0.0, 1e-12, "tile strip length 0");

  FloorZone painted = zone("Deck paint", CoveringKind::PaintedDeck);
  CHECK(!paintLitres(painted), "paint unknown without coverage");
  painted.paintCoverageM2PerL = 10; painted.paintCoats = 2;
  NEAR(*paintLitres(painted), 24.0, 1e-12, "120m2 / 10 m2-per-L x 2 coats");
  painted.paintCoats = 0;
  CHECK(!paintLitres(painted), "zero coats rejected");
  CHECK(contains(explainFloorZone(marley), "PLANNING ONLY"), "explain disclaimer");
  CHECK(contains(explainFloorZone(marley), "5 strips"), "explain strips");

  // ------------------------------------------------------- floor validation
  CHECK(validateFloor({marley}).empty(), "clean marley validates");
  CHECK(hasCode(validateFloor({alongDepth}), "seam-at-centre"),
        "along-depth seam on centre line flagged");
  CHECK(!hasCode(validateFloor({marley}), "seam-at-centre"),
        "along-width seams not centre-checked");
  FloorZone shifted = alongDepth; shifted.centerXM = 0.5;
  CHECK(!hasCode(validateFloor({shifted}), "seam-at-centre"), "shifted seams clear centre");
  CHECK(hasCode(validateFloor({noRoll}), "roll-width-unknown"), "roll width diag");
  CHECK(hasCode(validateFloor({badOverlap}), "seam-overlap-unusable"), "overlap diag");
  FloorZone apron = marley; apron.centerZM = -4; // extends to z=+1
  CHECK(hasCode(validateFloor({apron}), "crosses-plaster-line"), "apron info");
  CHECK(hasCode(validateFloor({marley}, 5, 0), "outside-stage-width"), "stage width box");
  CHECK(hasCode(validateFloor({marley}, 0, 8), "outside-stage-depth"), "stage depth box");
  CHECK(validateFloor({marley}, 6, 10).empty(), "exact stage box fits");
  FloorZone dup = marley; dup.name = "MARLEY MAIN"; dup.centerZM = -20;
  CHECK(hasCode(validateFloor({marley, dup}), "duplicate-name"), "dup name ci");
  FloorZone over = marley; over.name = "Other"; over.centerXM = 6;
  CHECK(hasCode(validateFloor({marley, over}), "zone-overlap"), "plan overlap");
  FloorZone touching = marley; touching.name = "Side"; touching.centerXM = 12;
  CHECK(!hasCode(validateFloor({marley, touching}), "zone-overlap"),
        "shared edge is not overlap");
  FloorZone nanZone = marley; nanZone.widthM = kNaN;
  CHECK(hasCode(validateFloor({nanZone}), "non-finite"), "NaN diag");
  CHECK(hasCode(validateFloor({zone("Paint", CoveringKind::PaintedDeck)}),
                "paint-coverage-unknown"), "paint coverage diag");

  // ------------------------------------------------------------- floor book
  FloorBook fb;
  CHECK(fb.add(marley), "book add");
  CHECK(!fb.add(dup), "book rejects dup ci");
  FloorZone bad = marley; bad.name = "Bad"; bad.widthM = 0;
  CHECK(!fb.add(bad), "book rejects bad size");
  CHECK(fb.add(painted), "book add painted");
  FloorZone unknownSeam = zone("Carpet pit", CoveringKind::Carpet);
  unknownSeam.rollWidthM = 0; unknownSeam.centerZM = -20;
  CHECK(fb.add(unknownSeam), "book add unknown-seam carpet");
  CHECK(fb.find("marley MAIN") != nullptr, "find ci");
  CHECK(fb.search("carpet").size() == 1, "search kind");
  CHECK(fb.byKind(CoveringKind::Marley).size() == 1, "byKind");
  NEAR(fb.totalAreaM2(), 360.0, 1e-12, "total area");
  NEAR(fb.knownSeamLengthM(), 48.0, 1e-12, "known seam total");
  CHECK(fb.unknownSeamCount() == 1, "unknown seam counted, not hidden");
  std::string fjson = fb.toJson();
  FloorBook fb2; std::string err;
  CHECK(fb2.fromJson(fjson, &err), "floor JSON roundtrip");
  CHECK(fb2.zones().size() == 3 && fb2.find("Marley main"), "roundtrip content");
  NEAR(*seamLengthM(*fb2.find("Marley main")), 48.0, 1e-12, "roundtrip maths");
  CHECK(!fb2.fromJson("{\"zones\":[{\"name\":\"X\",\"kind\":\"Banana\"}]}", &err),
        "JSON bad kind rejected");
  CHECK(!fb2.fromJson("not json", &err), "JSON garbage rejected");
  CHECK(fb2.zones().size() == 3, "failed load keeps old book");
  std::string fcsv = fb.cuttingCsv();
  CHECK(fcsv.rfind(kFloorDisclaimer, 0) == 0, "CSV disclaimer first line");
  CHECK(contains(fcsv, "unknown"), "CSV unknowns printed unknown");
  CHECK(contains(fcsv, "n/a"), "CSV non-roll n/a");
  CHECK(fb.remove("CARPET PIT") && !fb.remove("Carpet pit"), "remove ci once");

  // --------------------------------------------------------- orchestra kinds
  CHECK(std::string(toString(SectionKind::Woodwind)) == "Woodwind", "section kind");
  CHECK(contains(sectionKindNameIt(SectionKind::Brass), "Ottoni"), "section kind IT");
  CHECK(sectionKindFromString("archi") == SectionKind::Strings, "archi IT");
  CHECK(sectionKindFromString("Fiati") == SectionKind::Woodwind, "fiati IT ci");
  CHECK(!sectionKindFromString("banana"), "section garbage rejected");
  CHECK(suggestSectionKind("Violini I") == SectionKind::Strings, "suggest violini");
  CHECK(suggestSectionKind("ottoni fondo") == SectionKind::Brass, "suggest ottoni");
  CHECK(suggestSectionKind("coro misto") == SectionKind::Choir, "suggest coro");
  CHECK(suggestSectionKind("arpa solista") == SectionKind::Harp,
        "harp beats soloist keyword order");
  CHECK(!suggestSectionKind("mystery"), "suggest section unknown");
  CHECK(typicalChairsPerStand(SectionKind::Strings) == 2, "strings share stands");
  CHECK(typicalChairsPerStand(SectionKind::Brass) == 1, "brass own stands");

  // ------------------------------------------------------- orchestra layout
  Section violins = section("Violins I", SectionKind::Strings);
  CHECK(violins.rowCount() == 2, "12 players 6/row = 2 rows");
  CHECK(*violins.standCount() == 6, "12 players 2/stand = 6 stands");
  Section odd = violins; odd.players = 13;
  CHECK(odd.rowCount() == 3, "13 players = 3 rows");
  CHECK(*odd.standCount() == 7, "stands ceil");
  Section noStands = violins; noStands.chairsPerStand = 0;
  CHECK(!noStands.standCount(), "stands unknown unentered");

  auto seats = generateSeats(violins, conductor);
  CHECK(seats.size() == 12, "seat count");
  CHECK(seats[0].row == 0 && seats[6].row == 1, "row-major rows");
  NEAR(seats[0].distanceToConductorM, 3.0, 1e-12, "first row radius");
  NEAR(seats[6].distanceToConductorM, 4.1, 1e-12, "second row radius");
  for (const Seat& s : seats) {
    NEAR(std::hypot(s.position.x, s.position.z), s.distanceToConductorM, 1e-9,
         "seat on its arc");
    CHECK(s.position.z < 0, "seats upstage of conductor");
  }
  NEAR(seats[0].angleOffCentreDeg, -seats[5].angleOffCentreDeg, 1e-12,
       "row centred symmetric");
  NEAR(seats[0].angleOffCentreDeg, -2.5 * 0.3 * 180 / 3.141592653589793, 1e-9,
       "arc-length angular step");
  CHECK(seats[0].position.x < 0 && seats[5].position.x > 0,
        "negative angle stage-right, positive stage-left");
  // Stand sits between seat and conductor.
  NEAR(std::hypot(seats[0].standPosition.x, seats[0].standPosition.z), 2.55, 1e-9,
       "stand offset toward conductor");

  Section five = section("Soloists", SectionKind::Soloists);
  five.players = 5; five.seatsPerRow = 5; five.firstRowRadiusM = 4;
  auto fiveSeats = generateSeats(five, conductor);
  NEAR(fiveSeats[2].position.x, 0, 1e-12, "centre seat x=0");
  NEAR(fiveSeats[2].position.z, -4, 1e-12, "centre seat upstage");
  NEAR(fiveSeats[2].facingYawDeg, 0, 1e-12, "centre seat faces audience/conductor");
  NEAR(fiveSeats[2].standPosition.z, -3.55, 1e-12, "centre stand position");
  CHECK(fiveSeats[0].facingYawDeg > 0 && fiveSeats[4].facingYawDeg < 0,
        "edge seats turn inward");

  Section side = five; side.players = 1; side.centreAngleDeg = 90;
  auto sideSeat = generateSeats(side, conductor);
  NEAR(sideSeat[0].position.x, 4, 1e-9, "centreAngle 90 toward stage-left");
  NEAR(sideSeat[0].position.z, 0, 1e-9, "centreAngle 90 z");
  NEAR(sideSeat[0].facingYawDeg, -90, 1e-9, "facing back toward conductor");

  Section broken = violins; broken.seatSpacingM = 0;
  CHECK(generateSeats(broken, conductor).empty(), "unusable spacing no seats");
  Section nobody = violins; nobody.players = 0;
  CHECK(generateSeats(nobody, conductor).empty() && nobody.rowCount() == 0,
        "no players no seats");

  auto sb = seatBounds(seats);
  CHECK(sb.valid && sb.min.x < 0 && sb.max.x > 0 && sb.max.z < 0, "seat bounds");
  CHECK(!seatBounds({}).valid, "empty bounds invalid");
  auto minSp = minSeatSpacingM(seats);
  CHECK(minSp.has_value(), "min spacing exists");
  // Adjacent chord in row 0: 2*r*sin(step/2), step = 0.3 rad.
  NEAR(*minSp, 2 * 3.0 * std::sin(0.15), 1e-9, "min spacing is row-0 chord");
  CHECK(!minSeatSpacingM({seats[0]}), "min spacing needs 2 seats");
  NEAR(maxOffCentreDeg(seats), std::abs(seats[0].angleOffCentreDeg), 1e-12,
       "max off-centre");
  CHECK(maxOffCentreDeg({}) == 0, "max off-centre empty");
  NEAR(*requiredRadiusM(violins, 90), 5 * 0.9 / (3.141592653589793 / 2), 1e-12,
       "required radius for 90 deg span");
  CHECK(!requiredRadiusM(violins, 0), "required radius bad span");
  Section single = violins; single.players = 1;
  NEAR(*requiredRadiusM(single, 90), 0.0, 1e-12, "single seat needs no radius");

  Section area = violins; area.enteredAreaM2 = 60;
  NEAR(*area.areaPerPlayerM2(), 5.0, 1e-12, "area per player");
  double app = 0;
  CHECK(areaStatus(area, 4, &app) == AreaStatus::Ok, "area ok");
  NEAR(app, 5.0, 1e-12, "area out-param");
  CHECK(areaStatus(area, 6) == AreaStatus::Crowded, "area crowded");
  CHECK(areaStatus(violins, 4) == AreaStatus::Unknown, "area unknown unentered");
  CHECK(areaStatus(area, 0) == AreaStatus::Unknown, "area unknown no minimum");
  CHECK(contains(explainSection(violins, conductor), "PLANNING ONLY"),
        "explain section disclaimer");
  CHECK(contains(explainSection(noStands, conductor), "stands unknown"),
        "explain unknown stands");

  // ---------------------------------------------------- orchestra validation
  Section brass = section("Brass", SectionKind::Brass);
  brass.centreAngleDeg = -60; brass.firstRowRadiusM = 7; brass.players = 8;
  brass.chairsPerStand = 1;
  auto clean = validateOrchestra({violins, brass}, conductor);
  CHECK(!hasCode(clean, "section-overlap"), "separated sections no overlap");
  Section sameSpot = violins; sameSpot.name = "Violins II";
  CHECK(hasCode(validateOrchestra({violins, sameSpot}, conductor),
                "section-overlap"), "same arc overlaps");
  CHECK(hasCode(validateOrchestra({noStands}, conductor), "stands-unknown"),
        "stands diag");
  Section wide = violins; wide.seatsPerRow = 12; wide.players = 12;
  CHECK(hasCode(validateOrchestra({wide}, conductor, 60), "arc-too-wide"),
        "wide arc flagged vs entered span");
  CHECK(!hasCode(validateOrchestra({wide}, conductor, 200), "arc-too-wide"),
        "wide arc ok vs generous span");
  Section flipped = five; flipped.centreAngleDeg = 180;
  CHECK(hasCode(validateOrchestra({flipped}, conductor), "seat-downstage"),
        "downstage seats info");
  Section dupSec = violins; dupSec.name = "VIOLINS I"; dupSec.centreAngleDeg = 80;
  CHECK(hasCode(validateOrchestra({violins, dupSec}, conductor), "duplicate-name"),
        "dup section ci");
  Section nanSec = violins; nanSec.firstRowRadiusM = kNaN;
  CHECK(hasCode(validateOrchestra({nanSec}, conductor), "non-finite"), "NaN section");

  // ---------------------------------------------------------- orchestra book
  OrchestraBook ob;
  CHECK(ob.add(violins) && ob.add(brass), "orchestra book add");
  CHECK(!ob.add(dupSec), "orchestra book dup rejected");
  CHECK(!ob.add(broken), "orchestra book unusable rejected");
  Section noStandsBook = noStands; noStandsBook.name = "Cellos";
  CHECK(ob.add(noStandsBook), "unknown-stands section still addable");
  CHECK(ob.totalPlayers() == 12 + 8 + 12, "total players");
  CHECK(ob.knownStandCount() == 6 + 8, "known stands");
  CHECK(ob.unknownStandCount() == 1, "unknown stands counted");
  CHECK(ob.find("brass") != nullptr, "find section ci");
  CHECK(ob.byKind(SectionKind::Strings).size() == 2, "byKind strings");
  std::string ojson = ob.toJson();
  OrchestraBook ob2;
  CHECK(ob2.fromJson(ojson, &err), "orchestra JSON roundtrip");
  CHECK(ob2.sections().size() == 3 && ob2.totalPlayers() == 32, "roundtrip players");
  CHECK(!ob2.fromJson("{\"sections\":[]}", &err) == false, "empty sections loads");
  CHECK(ob2.sections().empty(), "empty load replaces");
  CHECK(!ob2.fromJson("garbage", &err), "orchestra JSON garbage");
  std::string ocsv = ob.seatPlotCsv(conductor);
  CHECK(ocsv.rfind(kOrchestraDisclaimer, 0) == 0, "seat CSV disclaimer first");
  CHECK(contains(ocsv, "Violins I,0,0,"), "seat CSV row");
  CHECK(ob.remove("Brass") && !ob.remove("Brass"), "remove section once");

  // ------------------------------------------------------------- loadin kinds
  CHECK(std::string(toString(SegmentKind::Lift)) == "Lift", "segment kind");
  CHECK(contains(segmentKindNameIt(SegmentKind::Dock), "Banchina"), "segment IT");
  CHECK(segmentKindFromString("montacarichi") == SegmentKind::Lift, "lift IT");
  CHECK(segmentKindFromString("Porta") == SegmentKind::Door, "door IT ci");
  CHECK(!segmentKindFromString("banana"), "segment garbage");
  CHECK(suggestSegmentKind("porta palco SL") == SegmentKind::Door, "suggest porta");
  CHECK(suggestSegmentKind("montacarichi B") == SegmentKind::Lift, "suggest lift");
  CHECK(suggestSegmentKind("rampa banchina") == SegmentKind::Ramp,
        "ramp beats dock keyword order");
  CHECK(!suggestSegmentKind("mystery"), "suggest segment unknown");

  // ------------------------------------------------------------ loadin route
  RouteSegment dock = seg("Dock", SegmentKind::Dock);
  dock.clearWidthM = 3; dock.clearHeightM = 3; dock.lengthM = 5;
  dock.capacityKg = 2000; dock.handlingSeconds = 60;
  RouteSegment door = seg("Stage door", SegmentKind::Door);
  door.clearWidthM = 1.8; door.clearHeightM = 2.2; door.lengthM = 0.5;
  door.handlingSeconds = 20;
  RouteSegment corridor = seg("Corridor", SegmentKind::Corridor);
  corridor.clearWidthM = 2.0; corridor.clearHeightM = 2.4; corridor.lengthM = 15;
  RouteSegment lift = seg("Lift B", SegmentKind::Lift);
  lift.clearWidthM = 1.6; lift.clearHeightM = 2.1; lift.lengthM = 3;
  lift.capacityKg = 500; lift.handlingSeconds = 90;
  std::vector<RouteSegment> route{dock, corridor, door, lift};

  CaseItem console_ = kase("Console case"); console_.massKg = 85;
  NEAR(console_.footprintM2(), 0.96, 1e-12, "case footprint");
  NEAR(console_.volumeM3(), 0.864, 1e-12, "case volume");
  NEAR(console_.minFootprintM2(), 0.72, 1e-12, "min footprint orientation");
  NEAR(console_.longestM(), 1.2, 1e-12, "longest dimension");
  CHECK(caseFitsSegment(console_, door), "console fits door");
  CHECK(caseFitsRoute(console_, route), "console fits route");
  CHECK(firstBlockingSegment(console_, route) == nullptr, "no blocker");

  CaseItem tall = kase("Tall rack"); tall.widthM = 0.9; tall.depthM = 0.9;
  tall.heightM = 2.5;
  CHECK(caseFitsSegment(tall, door), "tall case tips to fit");
  CaseItem cube = kase("Cube"); cube.widthM = cube.depthM = cube.heightM = 2.0;
  CHECK(!caseFitsSegment(cube, door), "2m cube vs 1.8m door");
  const RouteSegment* block = firstBlockingSegment(cube, route);
  CHECK(block && block->name == "Stage door", "first blocker named in route order");
  CHECK(!caseFitsRoute(cube, route), "cube blocked");
  RouteSegment unknownDoor = door; unknownDoor.clearWidthM = 0;
  CHECK(!caseFitsSegment(console_, unknownDoor), "unentered width fits nothing");
  RouteSegment openSky = door; openSky.clearWidthM = 1.0; openSky.clearHeightM = 0;
  CaseItem longCase = kase("Truss bundle");
  longCase.widthM = 3; longCase.depthM = 0.9; longCase.heightM = 0.9;
  CHECK(caseFitsSegment(longCase, openSky), "no entered height limit: width only");
  CHECK(caseFitsSegment(longCase, lift), "bundle points depthwise into lift (depth not modelled)");
  CaseItem bulky = kase("Bulky"); bulky.widthM = 3; bulky.depthM = 1.7; bulky.heightM = 1.7;
  CHECK(!caseFitsSegment(bulky, lift), "bulky case vs lift in any orientation");

  auto bw = routeBottleneckWidth(route);
  CHECK(bw && bw->first == 1.6 && bw->second == "Lift B", "width bottleneck");
  auto bh = routeBottleneckHeight(route);
  CHECK(bh && bh->first == 2.1 && bh->second == "Lift B", "height bottleneck");
  CHECK(!routeBottleneckWidth({unknownDoor}), "bottleneck unknown unentered");
  NEAR(routeLengthM(route), 23.5, 1e-12, "route length");
  NEAR(*routeTravelSeconds(route, 1.0), 23.5 + 170, 1e-9, "travel + handling");
  CHECK(!routeTravelSeconds(route, 0), "no invented pace");
  CHECK(!routeTravelSeconds(route, kNaN), "NaN pace rejected");

  RouteSegment ramp = seg("Dock ramp", SegmentKind::Ramp);
  ramp.clearWidthM = 2.5; ramp.clearHeightM = 0; ramp.lengthM = 10; ramp.riseM = 1;
  NEAR(*ramp.slopeDeg(), 5.739170477266787, 1e-9, "ramp slope asin(0.1)");
  NEAR(*ramp.gradientPercent(), 100.0 / std::sqrt(99.0), 1e-9, "gradient percent");
  CHECK(!door.slopeDeg(), "door has no slope");
  RouteSegment steep = ramp; steep.riseM = 10;
  CHECK(!steep.slopeDeg() && !steep.gradientPercent(), "rise>=length slope undefined");
  RouteSegment down = ramp; down.riseM = -1;
  NEAR(*down.slopeDeg(), -5.739170477266787, 1e-9, "downhill slope signed");
  CaseItem heavy = kase("Amp rack"); heavy.massKg = 100;
  NEAR(*rampPushForceN(heavy, ramp), 100 * kGravityMps2 * 0.1, 1e-9,
       "push force m*g*sin(slope)");
  NEAR(*rampPushForceN(heavy, down), -100 * kGravityMps2 * 0.1, 1e-9,
       "downhill force signed");
  CaseItem noMass = kase("Mystery case");
  CHECK(!rampPushForceN(noMass, ramp), "unknown mass: no invented force");
  CHECK(!rampPushForceN(heavy, door), "no slope: no force");

  double util = 0;
  CHECK(liftStatus(400, 500, &util) == LiftStatus::Ok, "lift ok");
  NEAR(util, 0.8, 1e-12, "lift utilization");
  CHECK(liftStatus(600, 500) == LiftStatus::Over, "lift over");
  CHECK(liftStatus(400, 0) == LiftStatus::Unknown, "lift unknown capacity");
  CHECK(liftStatus(0, 500) == LiftStatus::Unknown, "lift unknown load");
  CHECK(liftStatus(kNaN, 500) == LiftStatus::Unknown, "lift NaN unknown");

  // ------------------------------------------------------------- truck pack
  CaseItem a = kase("A"); a.quantity = 5; a.massKg = 10; // footprint 0.96
  CaseItem bb = kase("B"); bb.widthM = 1; bb.depthM = 1; bb.heightM = 1;
  bb.quantity = 2; bb.stackable = false; // mass unknown
  PackPlan pack = packPlan({a, bb}, 10, 2);
  NEAR(pack.floorAreaUsedM2, 3 * 0.96 + 2.0, 1e-12, "stacked floor area");
  NEAR(pack.floorUtilization, (3 * 0.96 + 2.0) / 10, 1e-12, "floor utilization");
  CHECK(pack.fitsFloor, "pack fits truck floor");
  NEAR(pack.knownMassKg, 50.0, 1e-12, "known mass only");
  CHECK(pack.unknownMassCases == 2, "unknown mass cases counted");
  CHECK(pack.totalCases == 7, "total cases");
  PackPlan tight = packPlan({a, bb}, 4, 2);
  CHECK(!tight.fitsFloor && tight.floorUtilization > 1, "pack over floor area");
  PackPlan unknownTruck = packPlan({a}, 0, 2);
  CHECK(!unknownTruck.fitsFloor && unknownTruck.floorUtilization == 0,
        "unknown truck area never fits-by-default");
  PackPlan oneLayer = packPlan({a}, 10, 1);
  NEAR(oneLayer.floorAreaUsedM2, 5 * 0.96, 1e-12, "single layer area");
  PackPlan zeroLayers = packPlan({a}, 10, 0);
  NEAR(zeroLayers.floorAreaUsedM2, 5 * 0.96, 1e-12, "layers clamped to >=1");
  CHECK(contains(explainCase(console_), "PLANNING ONLY"), "explain case disclaimer");
  CHECK(contains(explainCase(noMass), "mass unknown"), "explain unknown mass");

  // ------------------------------------------------------- loadin validation
  CHECK(validateRoute(route, {console_}).empty(), "clean route validates");
  CHECK(hasCode(validateRoute(route, {cube}), "case-blocked"), "blocked diag");
  CHECK(hasCode(validateRoute(route, {noMass}), "mass-unknown"), "mass diag");
  RouteSegment stairs = seg("Stairs", SegmentKind::Stairs);
  stairs.clearWidthM = 2; stairs.clearHeightM = 2.5; stairs.lengthM = 6;
  stairs.riseM = 3;
  std::vector<RouteSegment> stairRoute = route; stairRoute.push_back(stairs);
  CHECK(hasCode(validateRoute(stairRoute, {console_}), "wheeled-on-stairs"),
        "wheeled case on stairs flagged");
  CaseItem carried = console_; carried.wheeled = false;
  CHECK(!hasCode(validateRoute(stairRoute, {carried}), "wheeled-on-stairs"),
        "carried case not flagged");
  CHECK(hasCode(validateRoute({stairs}, {}), "slope-steep"),
        "30 deg stairs over 12 deg planning max");
  CHECK(!hasCode(validateRoute({ramp}, {}), "slope-steep"), "gentle ramp ok");
  CHECK(hasCode(validateRoute({steep}, {}), "rise-exceeds-length"), "rise diag");
  RouteSegment liftNoCap = lift; liftNoCap.capacityKg = 0;
  CHECK(hasCode(validateRoute({liftNoCap}, {}), "capacity-unknown"), "capacity diag");
  CaseItem overLift = kase("Piano"); overLift.massKg = 600;
  overLift.widthM = overLift.depthM = overLift.heightM = 1.0;
  CHECK(hasCode(validateRoute(route, {overLift}), "over-lift-capacity"),
        "single case over lift capacity");
  CHECK(hasCode(validateRoute({unknownDoor}, {}), "clear-width-unknown"),
        "clear width diag");
  RouteSegment dupSeg = door; dupSeg.name = "STAGE DOOR";
  CHECK(hasCode(validateRoute({door, dupSeg}, {}), "duplicate-segment"), "dup segment");
  CaseItem dupCase = console_; dupCase.name = "console CASE";
  CHECK(hasCode(validateRoute({}, {console_, dupCase}), "duplicate-case"), "dup case");
  CaseItem nanCase = console_; nanCase.widthM = kNaN;
  CHECK(hasCode(validateRoute({}, {nanCase}), "non-finite"), "NaN case");

  // ------------------------------------------------------------- loadin book
  LoadInBook lb;
  for (const RouteSegment& s : route) CHECK(lb.addSegment(s), "book add segment");
  CHECK(!lb.addSegment(dupSeg), "book dup segment rejected");
  CHECK(lb.addCase(console_) && lb.addCase(bb), "book add cases");
  CHECK(!lb.addCase(dupCase), "book dup case rejected");
  CaseItem badCase = kase("Bad"); badCase.quantity = 0;
  CHECK(!lb.addCase(badCase), "book bad quantity rejected");
  CHECK(lb.findSegment("lift b") != nullptr, "find segment ci");
  CHECK(lb.findCase("CONSOLE CASE") != nullptr, "find case ci");
  CHECK(lb.searchCases("console").size() == 1, "search cases");
  CHECK(lb.totalCases() == 3, "book total cases");
  NEAR(lb.knownMassKg(), 85.0, 1e-12, "book known mass");
  CHECK(lb.unknownMassCases() == 2, "book unknown mass cases");
  std::string ljson = lb.toJson();
  LoadInBook lb2;
  CHECK(lb2.fromJson(ljson, &err), "loadin JSON roundtrip");
  CHECK(lb2.route().size() == 4 && lb2.cases().size() == 2, "roundtrip sizes");
  CHECK(lb2.findCase("B") && !lb2.findCase("B")->stackable, "roundtrip flags");
  CHECK(!lb2.fromJson("{\"route\":[],\"cases\":[{\"name\":\"X\"}]}", &err),
        "JSON dimensionless case rejected");
  CHECK(lb2.cases().size() == 2, "failed load keeps old book");
  std::string lcsv = lb.routeCsv();
  CHECK(lcsv.rfind(kLoadInDisclaimer, 0) == 0, "route CSV disclaimer first");
  CHECK(contains(lcsv, "Lift B,Lift,1.600"), "route CSV segment row");
  CHECK(contains(lcsv, "unknown"), "route CSV unknown mass");
  CHECK(lb.removeCase("B") && !lb.removeCase("B"), "remove case once");
  CHECK(lb.removeSegment("Dock") && lb.route().size() == 3, "remove segment");

  // ------------------------------------------------------------ perf smoke
  {
    auto t0 = std::chrono::steady_clock::now();
    std::vector<Section> many;
    for (int i = 0; i < 100; ++i) {
      Section s = section("S" + std::to_string(i), SectionKind::Strings);
      s.centreAngleDeg = -80 + i * 0.8;
      many.push_back(s);
    }
    auto diags = validateOrchestra(many, conductor);
    std::vector<FloorZone> zones;
    for (int i = 0; i < 300; ++i) {
      FloorZone z = zone("Z" + std::to_string(i), CoveringKind::Marley);
      z.centerXM = i * 13.0;
      zones.push_back(z);
    }
    auto fdiags = validateFloor(zones);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::printf("perf: 100-section + 300-zone validation %lld ms "
                "(%zu + %zu diags)\n", (long long)ms, diags.size(), fdiags.size());
    CHECK(ms < 5000, "perf smoke under 5s");
  }

  std::printf("stage10: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}
