// stage7 tests: fly line sets, audience seating, decks/tiers/stairs.
// Planning-model arithmetic only — fly figures are not rigging
// certification, seating is not egress compliance and deck figures
// are not structural ratings (see headers).
#include "lumen/stage7/stage7.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using namespace lumen::stage7;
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
static LineSet lx(const std::string& name, double pos) {
  LineSet s;
  s.name = name;
  s.loadKind = FlyLoadKind::Lighting;
  s.loadLabel = "LX bar";
  s.positionFromPlasterM = pos;
  s.battenLengthM = 12;
  s.battenMassKg = 40;
  s.loadMassKg = 260;
  s.lowTrimM = 1.0;
  s.highTrimM = 8.0;
  s.currentTrimM = 1.0;
  return s;
}

int main() {
  const double kNaN = std::numeric_limits<double>::quiet_NaN();

  // ------------------------------------------------------------- fly kinds
  CHECK(std::string(toString(LineSetKind::Counterweight)) == "Counterweight",
        "kind name");
  CHECK(std::string(lineSetKindNameIt(LineSetKind::Motorized)) ==
            "Motorizzato", "kind name IT");
  CHECK(lineSetKindFromString("contrappesi") == LineSetKind::Counterweight,
        "kind from IT");
  CHECK(lineSetKindFromString("argano") == LineSetKind::Motorized,
        "winch IT");
  CHECK(lineSetKindFromString("canapa") == LineSetKind::Hemp, "hemp IT");
  CHECK(lineSetKindFromString("dead hang") == LineSetKind::DeadHang, "dead");
  CHECK(!lineSetKindFromString("banana"), "kind garbage rejected");
  CHECK(suggestFlyLoadKind("LX bar") == FlyLoadKind::Lighting, "suggest LX");
  CHECK(suggestFlyLoadKind("fondale dipinto") == FlyLoadKind::SoftGood,
        "suggest fondale");
  CHECK(suggestFlyLoadKind("line array L") == FlyLoadKind::Speaker,
        "suggest array");
  CHECK(suggestFlyLoadKind("LED wall") == FlyLoadKind::Video, "suggest LED");
  CHECK(suggestFlyLoadKind("insegna") == FlyLoadKind::Scenery, "suggest sign");
  CHECK(suggestFlyLoadKind("mystery") == FlyLoadKind::Empty,
        "suggest unknown is Empty, never guessed");
  CHECK(std::string(flyLoadKindNameIt(FlyLoadKind::Lighting)) == "Luci",
        "load kind IT");

  // ---------------------------------------------------------- fly geometry
  LineSet a = lx("LX 1", 2.0);
  NEAR(a.zM(), -2.0, 1e-12, "z from plaster position");
  NEAR(a.travelM(), 7.0, 1e-12, "travel");
  NEAR(a.totalMassKg(), 300.0, 1e-12, "total mass");
  CHECK(suggestedLiftLines(12) == 5, "lift lines 12m");
  CHECK(suggestedLiftLines(18) == 7, "lift lines 18m");
  CHECK(suggestedLiftLines(0.5) == 2, "lift lines minimum 2");
  CHECK(suggestedLiftLines(0) == 0 && suggestedLiftLines(kNaN) == 0,
        "lift lines invalid");
  NEAR(liftLineSpacingM(12, 5), 3.0, 1e-12, "lift spacing");
  CHECK(liftLineSpacingM(12, 1) == 0, "spacing needs 2 lines");
  CHECK(effectiveLiftLines(a) == 5, "effective auto lines");
  a.liftLines = 7;
  CHECK(effectiveLiftLines(a) == 7, "effective entered lines");
  a.liftLines = 0;

  // --------------------------------------------------------------- arbor
  auto arbor = planArbor(a); // 300 kg, 12.5 kg bricks
  CHECK(arbor.valid && arbor.bricks == 24, "arbor exact bricks");
  NEAR(arbor.imbalanceKg, 0, 1e-9, "arbor balanced");
  LineSet heavy = a;
  heavy.loadMassKg = 270; // 310 total
  auto arbor2 = planArbor(heavy);
  CHECK(arbor2.bricks == 25, "arbor rounds up");
  NEAR(arbor2.arborLoadKg, 312.5, 1e-9, "arbor load");
  NEAR(arbor2.imbalanceKg, 2.5, 1e-9, "imbalance reported");
  LineSet dead = a;
  dead.kind = LineSetKind::DeadHang;
  CHECK(!planArbor(dead).valid, "dead hang has no arbor");
  CHECK(!planArbor(a, 0).valid, "brick mass must be positive");
  LineSet nanSet = a;
  nanSet.loadMassKg = kNaN;
  CHECK(!planArbor(nanSet).valid, "NaN arbor invalid");

  // ---------------------------------------------------------- utilization
  CHECK(!flyUtilization(a), "unknown capacity has no utilization");
  CHECK(flyStatus(a) == FlyStatus::Unknown, "unknown is never Ok");
  CHECK(contains(explainFlyStatus(a), "Unknown"), "explain unknown");
  LineSet rated = a;
  rated.capacityKg = 400;
  NEAR(*flyUtilization(rated), 0.75, 1e-12, "utilization 75%");
  CHECK(flyStatus(rated) == FlyStatus::WithinEntered, "within entered");
  rated.loadMassKg = 320; // 360/400 = 90%
  CHECK(flyStatus(rated) == FlyStatus::NearEntered, "near entered");
  rated.loadMassKg = 400; // 440/400
  CHECK(flyStatus(rated) == FlyStatus::OverEntered, "over entered");
  CHECK(contains(explainFlyStatus(rated), "110%"), "explain percent");

  // ----------------------------------------------------------- validation
  FlyHouse house;
  house.stageWidthM = 16;
  house.stageDepthM = 10;
  house.gridHeightM = 12;
  auto okDiag = validateLineSet(rated, house);
  CHECK(hasCode(okDiag, "over-entered-capacity"), "diag over capacity");
  LineSet bad = lx("Bad", 11.0); // beyond 10 m depth
  bad.battenLengthM = 20;
  bad.lowTrimM = 9;
  bad.highTrimM = 13; // above grid, travel still positive
  auto badDiag = validateLineSet(bad, house);
  CHECK(hasCode(badDiag, "position-beyond-depth"), "diag beyond depth");
  CHECK(hasCode(badDiag, "batten-wider-than-stage"), "diag wider");
  CHECK(hasCode(badDiag, "high-trim-above-grid"), "diag above grid");
  CHECK(hasCode(badDiag, "capacity-unknown"), "diag capacity unknown info");
  LineSet inverted = lx("Inv", 3);
  inverted.lowTrimM = 8;
  inverted.highTrimM = 2;
  CHECK(hasCode(validateLineSet(inverted, house), "trims-inverted"),
        "diag inverted trims");
  NEAR(inverted.travelM(), 0, 1e-12, "inverted travel clamps to 0");
  LineSet emptyMass = lx("Empty", 4);
  emptyMass.loadKind = FlyLoadKind::Empty;
  CHECK(hasCode(validateLineSet(emptyMass, house), "empty-with-mass"),
        "diag empty with mass");
  LineSet sparse = lx("Sparse", 5);
  sparse.liftLines = 2; // 12 m spacing
  CHECK(hasCode(validateLineSet(sparse, house), "lift-line-spacing"),
        "diag lift spacing");
  CHECK(hasCode(validateLineSet(nanSet, house), "non-finite"),
        "diag non-finite");

  std::vector<LineSet> sched{lx("LX 2", 4.0), lx("LX 1", 2.0),
                             lx("Border", 2.1)};
  auto schedDiag = validateFlySchedule(sched, house);
  CHECK(hasCode(schedDiag, "batten-too-close"), "diag battens too close");
  std::vector<LineSet> spaced{lx("A", 2.0), lx("B", 2.3)};
  CHECK(!hasCode(validateFlySchedule(spaced, house), "batten-too-close"),
        "0.3 m apart is fine at 0.2 minimum");
  std::vector<LineSet> dup{lx("LX 1", 2), lx("lx 1", 5)};
  dup[0].number = 3;
  dup[1].number = 3;
  auto dupDiag = validateFlySchedule(dup, house);
  CHECK(hasCode(dupDiag, "duplicate-name"), "diag dup name ci");
  CHECK(hasCode(dupDiag, "duplicate-number"), "diag dup number");

  auto sorted = sortedFlySchedule(sched);
  CHECK(sorted[0].name == "LX 1" && sorted[2].name == "LX 2",
        "schedule sorted by position");
  std::vector<LineSet> renum{lx("C", 6), lx("A", 2), lx("B", 4)};
  CHECK(renumberByPosition(renum, 10, 5) == 3, "renumber count");
  CHECK(renum[1].number == 10 && renum[2].number == 15 &&
            renum[0].number == 20,
        "renumber in position order");
  CHECK(renumberByPosition(renum, 1, 0) == 0 && renum[1].number == 10,
        "renumber rejects zero step untouched");

  // ---------------------------------------------------------- trim presets
  std::vector<LineSet> trimSets{lx("LX 1", 2), lx("Cyc", 9)};
  trimSets[0].currentTrimM = 7.5;
  trimSets[1].currentTrimM = 1.2;
  TrimPreset preset = captureTrims(trimSets, "Act 1");
  CHECK(preset.entries.size() == 2, "capture trims");
  trimSets[0].currentTrimM = 1;
  trimSets[1].currentTrimM = 8;
  auto recall = recallTrims(trimSets, preset);
  CHECK(recall.applied == 2 && recall.missing == 0, "recall applied");
  NEAR(trimSets[0].currentTrimM, 7.5, 1e-12, "recall value");
  TrimPreset wild{"Wild", {{"LX 1", 99.0}, {"Ghost", 3.0}, {"cyc", kNaN}}};
  auto wildRecall = recallTrims(trimSets, wild);
  CHECK(wildRecall.applied == 1 && wildRecall.clamped == 1 &&
            wildRecall.missing == 1,
        "recall clamps, reports missing, skips NaN");
  NEAR(trimSets[0].currentTrimM, 8.0, 1e-12, "clamped to high trim");
  TrimPreset other{"Other", {{"LX 1", 5.0}, {"Cyc", 1.2}}};
  NEAR(*maxTrimDiffM(preset, other), 2.5, 1e-12, "max trim diff");
  TrimPreset alien{"Alien", {{"Nope", 1.0}}};
  CHECK(!maxTrimDiffM(preset, alien), "no shared names, no diff");

  // -------------------------------------------------------------- fly cues
  std::vector<FlyMove> moves{{"LX 1", 1, 7, 0.3},   // 20 s
                             {"Border", 8, 2, 0.5}}; // 12 s
  auto cuePar = planFlyCue(moves, true);
  CHECK(cuePar.valid, "cue valid");
  NEAR(cuePar.totalS, 20, 1e-9, "parallel cue is slowest move");
  CHECK(cuePar.criticalLineSet == "LX 1", "critical move");
  NEAR(planFlyCue(moves, false).totalS, 32, 1e-9, "sequential cue sums");
  CHECK(!planFlyCue({}).valid, "empty cue invalid");
  CHECK(!planFlyCue({{"X", 0, 5, 0}}).valid, "zero speed invalid");

  // --------------------------------------------------------------- fly book
  FlyBook book;
  LineSet b1 = lx("LX 1", 2);
  b1.number = 1;
  LineSet b2 = lx("Cyc", 9);
  b2.number = 2;
  b2.loadKind = FlyLoadKind::SoftGood;
  b2.loadLabel = "Cyclorama";
  CHECK(book.add(b1) && book.add(b2), "book add");
  CHECK(!book.add(lx("lx 1", 3)), "book rejects dup name ci");
  LineSet dupNum = lx("Other", 3);
  dupNum.number = 1;
  CHECK(!book.add(dupNum), "book rejects dup number");
  CHECK(!book.add(lx("", 3)), "book rejects empty name");
  CHECK(!book.add(nanSet), "book rejects NaN");
  CHECK(book.find("cyc") != nullptr, "find ci");
  CHECK(book.findByNumber(2)->name == "Cyc", "find by number");
  CHECK(book.findByNumber(0) == nullptr, "number 0 unassigned");
  CHECK(book.search("cyclorama").size() == 1, "search label");
  CHECK(book.search("luci").size() == 1, "search IT load kind");
  CHECK(book.byLoadKind(FlyLoadKind::Lighting).size() == 1, "by load kind");
  NEAR(book.totalLoadKg(), 600, 1e-9, "book total load");
  std::string flyJson = book.toJson();
  FlyBook book2;
  std::string err;
  CHECK(book2.fromJson(flyJson, &err), "fly JSON roundtrip");
  CHECK(book2.sets().size() == 2 && book2.find("LX 1")->number == 1,
        "fly JSON fields");
  CHECK(!book2.fromJson("{garbage", &err) && book2.sets().size() == 2,
        "fly JSON garbage rejected atomically");
  std::string schedCsv = book.scheduleCsv(house);
  CHECK(schedCsv.rfind("# PLANNING ONLY", 0) == 0, "schedule disclaimer");
  CHECK(schedCsv.find("LX 1") < schedCsv.find("Cyc"),
        "schedule CSV in position order");
  std::string arborCsv = book.arborCsv();
  CHECK(contains(arborCsv, ",24,"), "arbor CSV bricks");
  CHECK(book.remove("LX 1") && book.sets().size() == 1, "book remove");
  CHECK(!book.remove("LX 1"), "remove missing fails");

  // ------------------------------------------------------------ row labels
  CHECK(rowLabelFor(0) == "A" && rowLabelFor(25) == "Z", "row labels A-Z");
  CHECK(rowLabelFor(26) == "AA" && rowLabelFor(27) == "AB", "row labels AA");
  CHECK(rowLabelFor(7, true) == "H" && rowLabelFor(8, true) == "J",
        "skip I");
  CHECK(rowLabelFor(12, true) == "N" && rowLabelFor(13, true) == "P",
        "skip O");
  CHECK(rowLabelFor(23, true) == "Z" && rowLabelFor(24, true) == "AA",
        "skip IO wraps at 24");
  CHECK(rowLabelFor(-3) == "A", "negative row label clamps");

  // --------------------------------------------------------------- seating
  SeatingParams sp;
  sp.rows = 3;
  sp.sections = {{"Left", 6}, {"Centre", 10}, {"Right", 6}};
  sp.firstRowZM = 4.0;
  sp.rowDepthM = 0.9;
  sp.seatWidthM = 0.5;
  sp.aisleWidthM = 1.0;
  sp.numbering = NumberingScheme::Continuous;
  auto plan = buildSeating(sp);
  CHECK(plan.has_value(), "seating builds");
  CHECK(plan->capacity() == 66, "capacity 3x22");
  CHECK(plan->countSection("centre") == 30, "section count ci");
  const Seat& first = plan->seats.front();
  NEAR(first.position.x, -6.25, 1e-9, "first seat x");
  NEAR(first.position.z, 4.0, 1e-12, "first row z");
  CHECK(first.number == 1 && first.rowLabel == "A", "first seat label");
  CHECK(plan->seats[21].number == 22, "continuous numbering");
  NEAR(plan->seats[21].position.x, 6.25, 1e-9, "last seat x symmetric");
  NEAR(plan->seats[22].position.z, 4.9, 1e-9, "row B z");
  CHECK(plan->find("b", 7) != nullptr, "find seat ci");

  SeatingParams oe;
  oe.rows = 1;
  oe.sections = {{"Centre", 16}};
  oe.numbering = NumberingScheme::OddEvenContinental;
  auto oePlan = buildSeating(oe);
  const int expect16[16] = {15, 13, 11, 9, 7, 5, 3, 1,
                            2, 4, 6, 8, 10, 12, 14, 16};
  bool oeOk = oePlan->capacity() == 16;
  for (int i = 0; i < 16; ++i)
    oeOk = oeOk && oePlan->seats[static_cast<std::size_t>(i)].number ==
                       expect16[i];
  CHECK(oeOk, "odd/even continental 16");
  oe.sections = {{"Centre", 15}};
  auto oe15 = buildSeating(oe);
  CHECK(oe15->seats[7].number == 1, "odd count centre seat is 1");
  NEAR(oe15->seats[7].position.x, 0, 1e-9, "centre seat on axis");
  CHECK(oe15->seats[8].number == 2 && oe15->seats[6].number == 3,
        "odd left, even right of centre");
  CHECK(oe15->find("A", 1)->position.x == 0, "find centre seat");

  SeatingParams curved;
  curved.rows = 1;
  curved.sections = {{"Centre", 11}};
  curved.seatWidthM = 0.5;
  curved.firstRowZM = 10.0;
  curved.curvedRows = true;
  curved.focalZM = 0.0;
  auto curvedPlan = buildSeating(curved);
  NEAR(curvedPlan->seats[5].position.z, 10.0, 1e-9, "arc centre z");
  NEAR(curvedPlan->seats[5].position.x, 0, 1e-9, "arc centre x");
  const Seat& edge = curvedPlan->seats[10];
  NEAR(std::hypot(edge.position.x, edge.position.z), 10.0, 1e-9,
       "arc seats on focal radius");
  CHECK(edge.position.z < 10.0, "arc edges wrap toward stage");

  SeatingParams stag = sp;
  stag.staggerRows = true;
  stag.rakePerRowM = 0.15;
  auto stagPlan = buildSeating(stag);
  NEAR(stagPlan->seats[22].position.x - stagPlan->seats[0].position.x, 0.25,
       1e-9, "stagger half seat on row B");
  NEAR(stagPlan->seats[44].position.y, 0.30, 1e-9, "rake rises per row");

  SeatingParams wc = sp;
  wc.wheelchairFirstRow = 2;
  auto wcPlan = buildSeating(wc);
  CHECK(wcPlan->countKind(SeatKind::WheelchairSpace) == 2, "wheelchair 2");
  CHECK(wcPlan->countKind(SeatKind::Companion) == 2, "companions 2");
  bool wcInCentre = true;
  for (const auto& s : wcPlan->seats)
    if (s.kind == SeatKind::WheelchairSpace)
      wcInCentre = wcInCentre && s.section == "Centre" && s.rowIndex == 0;
  CHECK(wcInCentre, "wheelchair spaces at centre aisles, first row");
  SeatingParams wcSingle;
  wcSingle.rows = 2;
  wcSingle.sections = {{"Centre", 10}};
  wcSingle.wheelchairLastRow = 2;
  auto wcSinglePlan = buildSeating(wcSingle);
  CHECK(wcSinglePlan->countKind(SeatKind::WheelchairSpace) == 2 &&
            wcSinglePlan->countKind(SeatKind::Companion) == 2,
        "single section wheelchair at row ends");
  SeatingParams wcShort;
  wcShort.rows = 1;
  wcShort.sections = {{"Centre", 2}};
  wcShort.wheelchairFirstRow = 5;
  auto wcShortPlan = buildSeating(wcShort);
  CHECK(wcShortPlan->countKind(SeatKind::WheelchairSpace) == 2,
        "wheelchair shortfall places what fits");
  CHECK(hasCode(wcShortPlan->diagnostics, "wheelchair-shortfall"),
        "wheelchair shortfall diagnostic");

  SeatingParams tight = sp;
  tight.rowDepthM = 0.7;
  tight.seatWidthM = 0.4;
  tight.aisleWidthM = 0.8;
  tight.venueWidthM = 8.0;
  auto tightPlan = buildSeating(tight);
  CHECK(hasCode(tightPlan->diagnostics, "row-depth-tight"), "diag tight row");
  CHECK(hasCode(tightPlan->diagnostics, "seat-width-narrow"), "diag narrow");
  CHECK(hasCode(tightPlan->diagnostics, "aisle-narrow"), "diag aisle");
  CHECK(hasCode(tightPlan->diagnostics, "seats-beyond-venue"), "diag venue");
  SeatingParams nanP = sp;
  nanP.rowDepthM = kNaN;
  CHECK(!buildSeating(nanP), "NaN seating params rejected");
  SeatingParams zeroRows = sp;
  zeroRows.rows = 0;
  CHECK(buildSeating(zeroRows)->params.rows == 1, "rows clamped to 1");
  SeatingParams noSections = sp;
  noSections.sections.clear();
  auto noSecPlan = buildSeating(noSections);
  CHECK(noSecPlan->capacity() == 48, "default section assumed");
  CHECK(hasCode(noSecPlan->diagnostics, "sections-defaulted"),
        "diag sections defaulted");

  // -------------------------------------------------------- viewing metrics
  Seat centreSeat;
  centreSeat.rowLabel = "A";
  centreSeat.number = 1;
  centreSeat.position = {0, 0, 10};
  NEAR(seatOffAxisDeg(centreSeat), 0, 1e-12, "centre seat on axis");
  NEAR(seatStageAngleDeg(centreSeat, 12), 61.93, 0.01, "stage angle");
  Seat sideSeat = centreSeat;
  sideSeat.position = {10, 0, 10};
  NEAR(seatOffAxisDeg(sideSeat), 45, 1e-9, "off axis 45");
  Seat nearSeat = centreSeat;
  nearSeat.position = {0, 0, 4};
  NEAR(seatDistanceM(nearSeat, {0, 1.6, -3}), 7.014, 0.001, "seat distance");
  CHECK(contains(explainSeat(centreSeat), "A-1"), "explain seat label");
  auto extremes = houseExtremes(*plan);
  CHECK(extremes.valid && extremes.nearestM < extremes.farthestM,
        "house extremes ordered");
  CHECK(extremes.maxOffAxisDeg > 40, "house max off axis");

  auto zoneCounts = assignZones(
      *plan, {{"Premium", 8.0}, {"Standard", 15.0}, {"Rear", 1e9}});
  int zoneTotal = 0;
  for (auto& [name, count] : zoneCounts) zoneTotal += count;
  CHECK(zoneTotal == plan->capacity(), "zones cover the house");
  CHECK(plan->countZone("premium") > 0, "premium seats exist");
  auto partialZones = assignZones(*plan, {{"Premium", 1.0}});
  CHECK(partialZones[0].second == 0 && plan->countZone("") == 66,
        "seats beyond every band stay unzoned");

  std::string seatJson = wcPlan->toJson();
  SeatingPlan seatBack;
  CHECK(seatBack.fromJson(seatJson, &err), "seating JSON roundtrip");
  CHECK(seatBack.capacity() == wcPlan->capacity() &&
            seatBack.countKind(SeatKind::WheelchairSpace) == 2,
        "seating JSON fields");
  CHECK(!seatBack.fromJson("[]", &err) &&
            seatBack.capacity() == wcPlan->capacity(),
        "seating JSON garbage atomic");
  std::string seatsCsv = wcPlan->seatsCsv();
  CHECK(seatsCsv.rfind("# PLANNING ONLY", 0) == 0, "seats CSV disclaimer");
  CHECK(std::count(seatsCsv.begin(), seatsCsv.end(), '\n') == 68,
        "seats CSV line count");
  std::string seatMap = wcPlan->seatMapText();
  CHECK(contains(seatMap, "W") && contains(seatMap, "[stage]"), "seat map");
  CHECK(seatMap.find("C ") < seatMap.find("A "),
        "seat map prints back row first");

  // ----------------------------------------------------------------- decks
  auto stock = builtinStockDecks();
  CHECK(stock.size() == 5 && stock[0].name == "2x1", "builtin stock");
  NEAR(stock[0].areaM2(), 2.0, 1e-12, "stock area");
  auto tile43 = tilePlatform(4, 3, stock);
  CHECK(tile43.valid && tile43.placements.size() == 6, "tile 4x3 six decks");
  NEAR(tile43.coveredAreaM2, 12, 1e-9, "tile 4x3 covered");
  NEAR(tile43.uncoveredAreaM2, 0, 1e-9, "tile 4x3 no waste");
  CHECK(tile43.countsByStock().size() == 1 &&
            tile43.countsByStock()[0].second == 6,
        "tile 4x3 all 2x1");
  CHECK(tile43.legCorners() == 12, "leg corners shared grid");
  NEAR(tile43.totalMassKg, 192, 1e-9, "nominal mass sum");
  auto tile32 = tilePlatform(3, 2, stock);
  CHECK(tile32.placements.size() == 4, "tile 3x2 four decks");
  NEAR(tile32.coveredAreaM2, 6, 1e-9, "tile 3x2 covered");
  auto tileSliver = tilePlatform(2.2, 1, stock);
  NEAR(tileSliver.uncoveredAreaM2, 0.2, 1e-9, "sliver uncovered reported");
  CHECK(hasCode(tileSliver.diagnostics, "uncovered-area"), "diag uncovered");
  auto tileRot = tilePlatform(1, 2, stock);
  CHECK(tileRot.placements.size() == 1 && tileRot.placements[0].rotated,
        "deck rotated to fit");
  CHECK(!tilePlatform(0, 2, stock).valid, "zero platform invalid");
  CHECK(!tilePlatform(2, 2, {}).valid, "empty stock invalid");
  CHECK(!tilePlatform(kNaN, 2, stock).valid, "NaN platform invalid");
  auto tileOrigin = tilePlatform(2, 1, stock, 0.4, -3, -5);
  NEAR(tileOrigin.placements[0].centerXM, -2.0, 1e-9, "origin offset x");
  NEAR(tileOrigin.placements[0].centerZM, -4.5, 1e-9, "origin offset z");
  std::vector<StockDeck> mysteryStock{{"2x1", 2, 1, 0}};
  auto tileMystery = tilePlatform(2, 1, mysteryStock);
  CHECK(tileMystery.unknownMassDecks == 1 && tileMystery.totalMassKg == 0,
        "unknown mass tracked");
  CHECK(contains(explainDeckPlan(tile43), "6 decks"), "explain deck plan");

  auto tiers = generateTiers(3, 8, 1.0, 0.2, 0.2, 0);
  CHECK(tiers.size() == 3, "three tiers");
  NEAR(tiers[0].heightM, 0.2, 1e-12, "tier 1 height");
  NEAR(tiers[2].heightM, 0.6, 1e-9, "tier 3 height");
  NEAR(tiers[0].centerZM, -0.5, 1e-12, "tier 1 centre z");
  NEAR(tiers[2].centerZM, -2.5, 1e-12, "tiers step upstage");
  NEAR(tiersFootprintDepthM(tiers), 3.0, 1e-9, "tier footprint");
  NEAR(tiersTopHeightM(tiers), 0.6, 1e-9, "tier top height");
  CHECK(generateTiers(99, 8, 1, 0.2, 0.2).size() == 20, "tiers clamped");
  CHECK(generateTiers(3, kNaN, 1, 0.2, 0.2).empty(), "NaN tiers empty");
  CHECK(tiersFootprintDepthM({}) == 0 && tiersTopHeightM({}) == 0,
        "empty tiers zero");

  auto stairs = planStairs(0.8);
  CHECK(stairs.valid && stairs.risers == 5, "stairs risers");
  NEAR(stairs.riserM, 0.16, 1e-12, "actual riser under target");
  CHECK(stairs.treads == 4, "top tread is the platform");
  NEAR(stairs.goingM, 1.12, 1e-9, "stair going");
  NEAR(stairs.blondelM, 0.60, 1e-9, "Blondel figure");
  CHECK(stairs.blondelOk, "Blondel in band");
  NEAR(stairs.stringerM, 1.612, 0.001, "stringer length");
  NEAR(stairs.angleDeg, 29.74, 0.01, "stair angle");
  auto oneStep = planStairs(0.17);
  CHECK(oneStep.risers == 1 && oneStep.treads == 0 && oneStep.goingM == 0,
        "single step");
  CHECK(planStairs(1.0).risers == 6, "1 m rise six risers");
  CHECK(!planStairs(0).valid && !planStairs(kNaN).valid, "stairs invalid");
  auto steep = planStairs(1.0, 0.25);
  CHECK(steep.risers == 4 && !steep.blondelOk, "steep stairs flagged");
  CHECK(!steep.warnings.empty(), "steep stairs warn");

  auto ramp = planRamp(0.6, 12);
  CHECK(ramp.valid, "ramp valid");
  NEAR(ramp.runM, 7.2, 1e-9, "ramp run 1:12");
  NEAR(ramp.lengthM, 7.225, 0.001, "ramp length");
  NEAR(ramp.angleDeg, 4.764, 0.001, "ramp angle");
  CHECK(!planRamp(0.6, 6).warnings.empty(), "steep ramp warns");
  CHECK(planRamp(0, 12).valid && planRamp(0, 12).runM == 0, "flat ramp");
  CHECK(!planRamp(-1, 12).valid, "negative rise invalid");
  NEAR(rampGradientForRun(0.6, 7.2), 12, 1e-9, "gradient inverse");
  CHECK(rampGradientForRun(0, 5) == 0, "gradient invalid input");
  CHECK(guardrailHint(0.6) && !guardrailHint(0.59), "guardrail hint");
  CHECK(!guardrailHint(kNaN), "guardrail NaN safe");

  // ------------------------------------------------------------- deck book
  CHECK(std::string(platformKindNameIt(PlatformKind::Platform)) == "Pedana",
        "platform IT");
  CHECK(platformKindFromString("scala") == PlatformKind::Stairs, "scala IT");
  CHECK(platformKindFromString("gradone") == PlatformKind::Tier, "gradone");
  CHECK(!platformKindFromString("banana"), "platform kind garbage");
  DeckBook decks;
  Platform drum;
  drum.name = "Drum riser";
  drum.centerXM = 0; drum.centerZM = -6;
  drum.widthM = 4; drum.depthM = 2; drum.heightM = 0.4;
  Platform choir = drum;
  choir.name = "Choir tier";
  choir.kind = PlatformKind::Tier;
  choir.centerZM = -8.5;
  choir.heightM = 0.8;
  Platform stairUnit = drum;
  stairUnit.name = "Stairs SL";
  stairUnit.kind = PlatformKind::Stairs;
  stairUnit.centerXM = 3; stairUnit.centerZM = -6;
  stairUnit.widthM = 1; stairUnit.depthM = 1.4;
  CHECK(decks.add(drum) && decks.add(choir) && decks.add(stairUnit),
        "deck book add");
  CHECK(!decks.add(drum), "deck book dup rejected");
  Platform invalid = drum;
  invalid.name = "Bad";
  invalid.widthM = 0;
  CHECK(!decks.add(invalid), "deck book invalid footprint");
  CHECK(decks.search("pedana").size() == 1, "search IT kind");
  NEAR(decks.totalAreaM2(), 8 + 8 + 1.4, 1e-9, "total platform area");
  CHECK(decks.overlaps().empty(),
        "different heights / clear footprints do not overlap");
  Platform clash = drum;
  clash.name = "Clash";
  clash.centerXM = 2; // overlaps drum riser by 2 x 2 at same height
  CHECK(decks.add(clash), "add clashing platform");
  auto overlaps = decks.overlaps();
  // Clash overlaps both the drum riser (2x2) and the stair unit.
  CHECK(overlaps.size() == 2, "same-height overlaps found");
  NEAR(overlaps[0].overlapAreaM2, 4.0, 1e-9, "largest overlap first");
  CHECK(decks.remove("Clash"), "remove clash");
  std::string deckJson = decks.toJson();
  DeckBook decks2;
  CHECK(decks2.fromJson(deckJson, &err), "deck JSON roundtrip");
  CHECK(decks2.platforms().size() == 3 &&
            decks2.find("Choir tier")->kind == PlatformKind::Tier,
        "deck JSON fields");
  CHECK(!decks2.fromJson("{nope", &err) && decks2.platforms().size() == 3,
        "deck JSON garbage atomic");
  std::string bom = decks.bomCsv();
  CHECK(bom.rfind("# PLANNING ONLY", 0) == 0, "BOM disclaimer");
  CHECK(contains(bom, "deck 2x1,8,pcs"), "BOM aggregates decks");
  CHECK(contains(bom, "stair units (not tiled),1,pcs"), "BOM stairs listed");
  CHECK(contains(bom, "leg corners"), "BOM leg estimate");

  // ------------------------------------------------------------ perf smoke
  auto t0 = std::chrono::steady_clock::now();
  SeatingParams big;
  big.rows = 200;
  big.sections = {{"Centre", 200}};
  auto bigPlan = buildSeating(big);
  auto bigTile = tilePlatform(40, 20, stock);
  auto t1 = std::chrono::steady_clock::now();
  double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  CHECK(bigPlan->capacity() == 20000, "seat cap at 20000");
  CHECK(hasCode(bigPlan->diagnostics, "seat-cap"), "seat cap diagnostic");
  CHECK(bigTile.placements.size() == 400, "big platform tiles");
  std::printf("perf smoke: 20000 seats + 40x20 deck tile in %.1f ms\n", ms);
  CHECK(ms < 5000, "perf smoke under 5 s");

  std::printf("stage7 tests: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}
