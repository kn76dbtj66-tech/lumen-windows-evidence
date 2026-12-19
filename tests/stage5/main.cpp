// stage5 tests: venue templates, truss layouts, focus sessions/presets.
// Planning-model arithmetic only - venue egress/capacity and truss mass
// figures are NOT compliance or rigging certifications (see headers).
#include "lumen/stage5/stage5.hpp"
#include "lumen/stage5/canvas.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
using namespace lumen::stage5;
namespace s4 = lumen::stage4;
static int checks = 0, fails = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++fails; \
  std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
#define NEAR(a, b, tol, msg) CHECK(std::abs((a) - (b)) <= (tol), msg)
static bool contains(const std::string& s, const std::string& w) {
  return s.find(w) != std::string::npos;
}
static bool hasCode(const std::vector<VenueDiagnostic>& d, const char* code) {
  for (auto& x : d) if (x.code == code) return true;
  return false;
}
static bool hasCode(const std::vector<TrussDiagnostic>& d, const char* code) {
  for (auto& x : d) if (x.code == code) return true;
  return false;
}

int main() {
  // ------------------------------------------------------------ venue catalog
  auto catalog = venueCatalog();
  CHECK(catalog.size() == 8, "8 venue templates");
  CHECK(findVenueTemplate("teatro")->kind == VenueKind::Proscenium, "IT teatro");
  CHECK(findVenueTemplate("festival")->kind == VenueKind::FestivalOutdoor, "festival");
  CHECK(findVenueTemplate("discoteca")->kind == VenueKind::Club, "IT discoteca");
  CHECK(findVenueTemplate("congressi")->kind == VenueKind::Ballroom, "IT congressi");
  CHECK(findVenueTemplate("360")->kind == VenueKind::InTheRound, "360 in the round");
  CHECK(findVenueTemplate("passerella")->kind == VenueKind::Thrust, "IT passerella");
  CHECK(findVenueTemplate("palasport")->kind == VenueKind::ArenaEndStage, "IT palasport");
  CHECK(findVenueTemplate("scatola nera")->kind == VenueKind::BlackBox, "IT scatola nera");
  CHECK(!findVenueTemplate(""), "empty query no template");
  CHECK(!findVenueTemplate("zzzz-nope"), "unknown query no template");
  CHECK(venueKindFromString("sala congressi") == VenueKind::Ballroom, "kind from IT");
  CHECK(!venueKindFromString("???"), "kind unknown rejected");

  // ------------------------------------------------------- proscenium build
  auto pros = buildVenue(*findVenueTemplate("proscenium"));
  CHECK(pros.has_value(), "proscenium builds");
  CHECK(pros->zone("Stage") != nullptr, "stage zone");
  CHECK(pros->zone("apron") != nullptr, "apron zone ci");
  CHECK(pros->zone("Wing SL")->bounds.min.x > 0, "wing SL is +X (stage-left)");
  CHECK(pros->zone("Wing SR")->bounds.max.x < 0, "wing SR is -X");
  CHECK(pros->zonesOfKind(ZoneKind::Exit).size() == 4, "4 exit zones");
  CHECK(pros->zonesOfKind(ZoneKind::Proscenium).size() == 2, "proscenium walls");
  CHECK(pros->zone("Orchestra pit") != nullptr, "pit zone");
  // Audience 24 x 14 m at 0.65 m2/person.
  CHECK(pros->capacityEstimate == 516, "capacity from area allowance");
  NEAR(pros->audienceAreaM2, 336, 1e-9, "audience area");
  NEAR(pros->totalExitWidthM, 6.4, 1e-9, "total exit width");
  NEAR(pros->requiredExitWidthM, 516 * 0.005, 1e-9, "egress allowance");
  CHECK(pros->egressWithinAllowance, "egress within planning allowance");
  CHECK(contains(pros->disclaimer, "NOT a building"), "venue disclaimer present");
  NEAR(pros->fohPosition.z, 16, 1e-9, "FOH z");
  CHECK(pros->fohThrowM > 18 && pros->fohThrowM < 22, "FOH throw plausible");
  NEAR(pros->bounds.max.y, 9, 1e-9, "bounds top = ceiling");
  CHECK(pros->zoneAt({0, 0.5, -4})->name == "Stage", "zoneAt stage");
  CHECK(pros->zoneAt({7.5, 0.5, -4})->kind == ZoneKind::Wing, "zoneAt wing");
  CHECK(pros->zoneAt({0, 0.5, 100}) == nullptr, "zoneAt outside null");
  CHECK(pros->containsXZ({0, 0, -4}), "containsXZ inside");
  CHECK(!pros->containsXZ({100, 0, 0}), "containsXZ outside");
  CHECK(pros->params.roomDepthM > 0, "room depth derived when 0");

  // ------------------------------------------------------------- other kinds
  auto thrust = buildVenue(*findVenueTemplate("thrust"));
  CHECK(thrust->zone("Thrust") != nullptr, "thrust tongue zone");
  CHECK(thrust->zonesOfKind(ZoneKind::Audience).size() == 3, "thrust audience 3 sides");
  CHECK(thrust->capacityEstimate > 300, "thrust capacity");
  auto round = buildVenue(*findVenueTemplate("in-the-round"));
  CHECK(round->zonesOfKind(ZoneKind::Audience).size() == 4, "in-round audience 4 sides");
  NEAR(round->stageCenter.z, 0, 1e-9, "in-round stage centred");
  auto arena = buildVenue(*findVenueTemplate("arena"));
  CHECK(arena->zonesOfKind(ZoneKind::Audience).size() == 3, "arena bowl sides");
  CHECK(arena->capacityEstimate > 3000, "arena capacity large");
  auto fest = buildVenue(*findVenueTemplate("festival"));
  CHECK(fest->capacityEstimate == 12000, "festival standing capacity 80x60/0.4");
  CHECK(!fest->egressWithinAllowance, "festival exits below allowance flagged");
  CHECK(hasCode(fest->diagnostics, "egress-allowance"), "egress diagnostic code");
  auto club = buildVenue(*findVenueTemplate("club"));
  CHECK(club->params.ceilingHeightM < 5, "club low ceiling");
  CHECK(club->capacityEstimate > 0, "club capacity");

  // ------------------------------------------------- validation / sanitizing
  VenueParams bad;
  bad.gridHeightM = 99; bad.exitCount = 0; bad.roomDepthM = 5;
  bad.roomWidthM = 8;
  auto diags = validateVenueParams(VenueKind::Proscenium, bad);
  CHECK(hasCode(diags, "grid-above-ceiling"), "validate grid>ceiling");
  CHECK(hasCode(diags, "no-exits"), "validate no exits");
  CHECK(hasCode(diags, "room-shallow"), "validate shallow room");
  CHECK(hasCode(diags, "room-narrow"), "validate narrow room");
  auto sanitized = buildVenue(VenueKind::Proscenium, bad, "Bad room");
  CHECK(sanitized.has_value(), "build sanitizes instead of failing");
  NEAR(sanitized->params.gridHeightM, sanitized->params.ceilingHeightM, 1e-9,
       "grid clamped to ceiling");
  CHECK(hasCode(sanitized->diagnostics, "sanitized"), "sanitize diagnostic");
  VenueParams nan = bad;
  nan.stageWidthM = std::numeric_limits<double>::quiet_NaN();
  CHECK(!buildVenue(VenueKind::Club, nan), "NaN params rejected");
  CHECK(hasCode(validateVenueParams(VenueKind::Club, nan), "non-finite"),
        "validate non-finite");

  // Scale + JSON + CSV
  auto scaled = scaledVenueParams(pros->params, 2.0);
  NEAR(scaled.stageWidthM, 24, 1e-9, "scaled stage width x2");
  CHECK(scaled.exitCount == pros->params.exitCount, "scale keeps exit count");
  auto big = buildVenue(VenueKind::Proscenium, scaled);
  CHECK(big->capacityEstimate > pros->capacityEstimate * 3, "scaled capacity ~x4");
  NEAR(scaledVenueParams(pros->params, -1).stageWidthM,
       pros->params.stageWidthM, 1e-9, "negative scale is a no-op");
  std::string err;
  auto roundTrip = venueFromJson(pros->toJson(), &err);
  CHECK(roundTrip.has_value(), "venue JSON roundtrip");
  CHECK(roundTrip->name == pros->name && roundTrip->kind == pros->kind,
        "venue JSON identity");
  CHECK(roundTrip->capacityEstimate == pros->capacityEstimate,
        "venue JSON capacity preserved");
  CHECK(roundTrip->zones.size() == pros->zones.size(), "venue JSON zones rebuilt");
  CHECK(!venueFromJson("{oops", &err) && !err.empty(), "venue JSON error reported");
  CHECK(!venueFromJson("{\"kind\":\"moon\"}", &err), "venue JSON unknown kind");
  std::string csv = pros->zonesCsv();
  CHECK(contains(csv, "PLANNING ESTIMATE ONLY"), "zones CSV disclaimer");
  CHECK(contains(csv, "zone,kind,"), "zones CSV header");
  CHECK(contains(csv, "Wing SL,wing"), "zones CSV wing row");

  // Sightlines
  NEAR(sightlineClearanceM({0, 2, 10}, {0, 1.3, 9}, {0, 1, 0}), 0.6, 1e-9,
       "sightline clearance geometry");
  double reqEye = requiredEyeHeightM(0, 10, {0, 1.3, 9}, {0, 1, 0}, 0.06);
  NEAR(reqEye, 1.4, 1e-9, "required eye height");
  NEAR(sightlineClearanceM({0, reqEye, 10}, {0, 1.3, 9}, {0, 1, 0}), 0.06,
       1e-9, "required eye achieves clearance");
  auto rake = checkAudienceRake(*pros, 12);
  CHECK(rake.requiredRakeM > 0, "rake check computes required rake");
  CHECK(!rake.note.empty(), "rake check note");
  VenueParams flatP = findVenueTemplate("ballroom")->defaults;
  auto flat = buildVenue(VenueKind::Ballroom, flatP);
  auto flatRake = checkAudienceRake(*flat, 10);
  CHECK(!flatRake.clears, "flat floor sightline does not clear");
  CHECK(flatRake.requiredRakeM > 0.5, "flat floor needs real rake");
  // Applying the solved rake (both floors rise) achieves the clearance.
  {
    VenueParams rp = flatP; rp.audienceRakeM = flatRake.requiredRakeM;
    auto raked = buildVenue(VenueKind::Ballroom, rp);
    auto rr = checkAudienceRake(*raked, 10);
    NEAR(rr.clearanceM, 0.06, 0.01, "solved rake achieves 60mm clearance");
    CHECK(contains(flatRake.note, "rake alone"), "impractical rake noted");
  }

  // Venue book
  VenueBook vbook;
  CHECK(vbook.addBuiltins() == 8, "book seeds builtins");
  CHECK(vbook.addBuiltins() == 0, "book seed idempotent");
  CHECK(vbook.search("teatro").size() >= 1, "book search IT");
  CHECK(vbook.search("").size() == 8, "book search empty = all");
  CHECK(vbook.instantiate("Club", "My club")->name == "My club", "book instantiate");
  CHECK(!vbook.instantiate("nope"), "book instantiate unknown null");
  VenueTemplate custom = *findVenueTemplate("club");
  custom.name = "Warehouse rave";
  CHECK(vbook.addTemplate(custom), "book add custom");
  CHECK(!vbook.addTemplate(custom), "book dup name rejected");
  VenueBook vbook2;
  CHECK(vbook2.fromJson(vbook.toJson(), &err), "venue book JSON roundtrip");
  CHECK(vbook2.templates().size() == 9, "venue book JSON count");
  CHECK(vbook2.find("warehouse rave") != nullptr, "venue book JSON custom kept");
  CHECK(!vbook2.fromJson("[]", &err), "venue book bad JSON rejected");
  CHECK(vbook2.templates().size() == 9, "venue book unchanged after bad JSON");
  CHECK(vbook.removeTemplate("Warehouse rave"), "book remove");
  CHECK(!vbook.removeTemplate("Warehouse rave"), "book remove twice false");

  // -------------------------------------------------------------- truss box
  TrussLayoutParams boxP;
  boxP.kind = TrussLayoutKind::Box; boxP.widthM = 12; boxP.depthM = 8;
  boxP.trimHeightM = 7; boxP.center = {0, 0, -4};
  auto box = buildTrussLayout(boxP, "LX box");
  CHECK(box.has_value(), "box layout builds");
  CHECK(box->runs.size() == 4, "box 4 runs");
  NEAR(box->totalRunLengthM, 40, 1e-9, "box total length");
  CHECK(box->cornerCount == 4, "box 4 corners");
  CHECK(box->motorCount == 4, "box 4 shared corner motors");
  CHECK(box->pieceCount == 14, "box stock pieces 4+4+3+3");
  NEAR(box->trussMassKg, 260, 1e-9, "box truss mass 40m x 6.5");
  NEAR(box->totalMassKg, 472, 1e-9, "box total nominal mass");
  CHECK(box->run("front") != nullptr, "run lookup ci");
  CHECK(box->run("nope") == nullptr, "run lookup missing");
  auto bom = box->billOfMaterials();
  double bomMass = 0; int bomQty = 0;
  for (auto& line : bom) { bomMass += line.totalMassKg; bomQty += line.quantity; }
  NEAR(bomMass, box->totalMassKg, 1e-6, "BOM mass sums to total");
  CHECK(bomQty == 14 + 4 + 4, "BOM quantities pieces+corners+motors");
  CHECK(contains(box->bomCsv(), "NOT a structural"), "BOM CSV rigging disclaimer");
  CHECK(contains(box->runsCsv(), "Front,front"), "runs CSV front row");
  NEAR(box->bounds.max.y, 7.15, 1e-9, "bounds include section envelope");
  auto hangPts = hangPointsAlong(*box->run("Front"), 5, 1.0);
  CHECK(hangPts.size() == 5, "hang points count");
  NEAR(hangPts.front().x, -5, 1e-9, "hang points first inset");
  NEAR(hangPts.back().x, 5, 1e-9, "hang points last inset");
  NEAR(hangPointsAlong(*box->run("Front"), 1).front().x, 0, 1e-9,
       "single hang point centred");
  CHECK(hangPointsAlong(*box->run("Front"), 0).empty(), "zero hang points");

  // Export to stage4
  auto hangs = exportHangPositions(*box);
  CHECK(hangs.size() == 4, "box exports 4 hang positions");
  CHECK(hangs[0].name == "LX box Front", "hang position naming");
  auto spans = exportRigSpans(*box);
  CHECK(spans.size() == 4, "box exports 4 rig spans");
  for (auto& s : spans) CHECK(s.supports.size() >= 2, "every span has supports");
  auto report = s4::analyzeSpan(spans[0]);
  CHECK(report.status == s4::LoadStatus::Unknown,
        "unknown ratings report Unknown, never Ok");
  CHECK(contains(report.disclaimer, "NOT a structural"), "span disclaimer travels");
  RigRatings ratings; ratings.supportKg = 1000; ratings.udlKgPerM = 100;
  ratings.pointKg = 500;
  auto rated = exportRigSpans(*box, ratings);
  CHECK(s4::analyzeSpan(rated[0]).status == s4::LoadStatus::WithinRatings,
        "generous entered ratings within (planning model)");

  // Other layout kinds
  TrussLayoutParams gp; gp.kind = TrussLayoutKind::Goalpost;
  gp.widthM = 12; gp.trimHeightM = 7; gp.center = {0, 0, -2};
  auto goal = buildTrussLayout(gp, "Goalpost");
  CHECK(goal->runs.size() == 3, "goalpost front + 2 legs");
  CHECK(goal->motorCount == 0, "goalpost no motors");
  CHECK(goal->cornerCount == 2, "goalpost top corners");
  NEAR(goal->totalRunLengthM, 26, 1e-9, "goalpost length");
  CHECK(exportHangPositions(*goal).size() == 1, "goalpost one hang line");
  auto goalSpans = exportRigSpans(*goal);
  CHECK(goalSpans.size() == 1 && goalSpans[0].supports.size() == 2,
        "goalpost span supported at legs");
  int bases = 0;
  for (auto& s : goal->supports)
    if (s.kind == TrussNodeKind::BasePlate) ++bases;
  CHECK(bases == 2, "goalpost base plates");

  TrussLayoutParams up; up.kind = TrussLayoutKind::UShape;
  up.widthM = 12; up.depthM = 8; up.center = {0, 0, -4};
  auto u = buildTrussLayout(up, "U");
  CHECK(u->runs.size() == 3 && u->cornerCount == 2, "U runs/corners");
  CHECK(u->motorCount == 4, "U motors front pair + side backs");
  TrussLayoutParams tp; tp.kind = TrussLayoutKind::TShape;
  tp.widthM = 12; tp.depthM = 8; tp.center = {0, 0, -4};
  auto t = buildTrussLayout(tp, "T");
  CHECK(t->runs.size() == 2 && t->cornerCount == 1, "T spine tee joint");
  TrussLayoutParams ap; ap.kind = TrussLayoutKind::Arc;
  ap.widthM = 12; ap.depthM = 2; ap.arcSegments = 7; ap.center = {0, 0, -2};
  auto arc = buildTrussLayout(ap, "Arc");
  CHECK(arc->runs.size() == 7, "arc chord count");
  NEAR(arc->runs.front().start.z, -2, 1e-6, "arc endpoint z");
  double arcMidZ = arc->runs[3].pointAt(arc->runs[3].lengthM / 2).z;
  CHECK(arcMidZ > -0.2 && arcMidZ < 0.1, "arc bulges toward audience");
  CHECK(arc->totalRunLengthM > 12 && arc->totalRunLengthM < 13.5,
        "arc length exceeds chord");
  CHECK(arc->motorCount == 3, "arc auto motors from span hint");
  auto arcSpans = exportRigSpans(*arc);
  CHECK(arcSpans.size() == 1, "arc exports one merged span");
  NEAR(arcSpans[0].lengthM, arc->totalRunLengthM, 1e-9, "arc span length");
  CHECK(arcSpans[0].supports.size() == 3, "arc span supports");
  TrussLayoutParams lp; lp.kind = TrussLayoutKind::Ladder;
  lp.widthM = 10; lp.depthM = 1; lp.rungSpacingM = 2; lp.center = {0, 0, -3};
  auto ladder = buildTrussLayout(lp, "Ladder");
  CHECK(ladder->runs.size() == 8, "ladder 2 rails + 6 rungs");
  CHECK(ladder->cornerCount == 12, "ladder rung tee joints counted");
  CHECK(exportHangPositions(*ladder).size() == 2, "ladder rails are hang lines");

  // Stock remainder, long span motors, sanitize, validation
  TrussLayoutParams sp; sp.kind = TrussLayoutKind::Straight; sp.widthM = 10.1;
  auto straight = buildTrussLayout(sp, "Straight");
  NEAR(straight->runs[0].remainderM, 0.1, 1e-9, "stock remainder reported");
  CHECK(hasCode(validateTrussLayout(*straight), "stock-remainder"),
        "validate remainder");
  sp.widthM = 30;
  auto longRun = buildTrussLayout(sp, "Long");
  CHECK(longRun->motorCount == 4, "30 m run auto motors for 12 m hint");
  sp.widthM = -5;
  auto clamped = buildTrussLayout(sp, "Clamped");
  NEAR(clamped->params.widthM, 0.5, 1e-9, "width sanitized");
  CHECK(!clamped->warnings.empty(), "sanitize warning recorded");
  sp.widthM = std::numeric_limits<double>::quiet_NaN();
  CHECK(!buildTrussLayout(sp), "NaN truss params rejected");
  sp.widthM = 10; sp.stockM = {};
  auto noStock = buildTrussLayout(sp, "No stock");
  CHECK(!noStock->params.stockM.empty(), "empty stock falls back to defaults");
  CHECK(trussLayoutKindFromString("portale") == TrussLayoutKind::Goalpost,
        "IT portale");
  CHECK(trussLayoutKindFromString("americana") == TrussLayoutKind::Straight,
        "IT americana");
  CHECK(trussLayoutKindFromString("curva") == TrussLayoutKind::Arc, "IT curva");
  CHECK(trussLayoutKindFromString("scala") == TrussLayoutKind::Ladder, "IT scala");

  TrussLayoutParams highP = boxP; highP.trimHeightM = 8.95;
  auto high = buildTrussLayout(highP, "High box");
  CHECK(hasCode(validateTrussLayout(*high, &pros->bounds, 9.0),
                "trim-above-ceiling"), "validate trim vs ceiling");
  CHECK(validateTrussLayout(*box, &pros->bounds, 9.0).empty(),
        "box inside proscenium venue validates clean");
  lumen::modules::Aabb tiny; tiny.expand(Vec3{-2, 0, -6}); tiny.expand(Vec3{2, 9, 0});
  CHECK(hasCode(validateTrussLayout(*box, &tiny, 9.0), "outside-venue"),
        "validate outside venue");
  lumen::modules::Aabb stageBox; stageBox.expand(Vec3{-4, 0, -8});
  stageBox.expand(Vec3{4, 1, 0});
  CHECK(hasCode(validateTrussLayout(*goal, nullptr, 0, &stageBox),
                "leg-off-stage"), "validate legs off stage");

  // Truss JSON + book
  auto boxRt = trussLayoutFromJson(box->toJson(), &err);
  CHECK(boxRt && boxRt->name == "LX box", "truss JSON roundtrip");
  NEAR(boxRt->totalMassKg, box->totalMassKg, 1e-9, "truss JSON mass preserved");
  CHECK(!trussLayoutFromJson("{}", &err), "truss JSON missing params rejected");
  TrussBook tbook;
  CHECK(tbook.addLayout(*box), "truss book add");
  CHECK(tbook.addLayout(*arc), "truss book add arc");
  CHECK(!tbook.addLayout(*box), "truss book dup rejected");
  CHECK(tbook.search("arc").size() == 1, "truss book search kind");
  CHECK(tbook.totalMassKg() > box->totalMassKg, "truss book total mass");
  TrussBook tbook2;
  CHECK(tbook2.fromJson(tbook.toJson(), &err), "truss book JSON roundtrip");
  CHECK(tbook2.layouts().size() == 2, "truss book JSON count");
  CHECK(tbook.removeLayout("Arc"), "truss book remove");

  // ------------------------------------------------------- focus setup
  s4::PlacementBook book;
  s4::HangPosition lx1; lx1.name = "LX1"; lx1.kind = s4::HangKind::Truss;
  lx1.start = {-6, 7, 2}; lx1.end = {6, 7, 2};
  CHECK(book.addHang(lx1), "focus setup hang");
  s4::PlacedFixture tmpl; tmpl.model = "Generic Spot"; tmpl.massKg = 15;
  tmpl.footprint = 16; tmpl.hangDropM = 0.5;
  auto row = book.hangRow(book.hangByName("LX1")->id, tmpl, 4, 1.0);
  CHECK(row.size() == 4, "focus setup fixtures");
  s4::FocusBook focus;
  s4::FocusPoint dsc; dsc.name = "DSC"; dsc.position = {0, 0, -2};
  dsc.radiusM = 1.0;
  s4::FocusPoint usl; usl.name = "USL"; usl.position = {4, 0, -6};
  usl.radiusM = 1.0;
  CHECK(focus.addPoint(dsc) && focus.addPoint(usl), "focus points added");
  auto dscId = focus.pointByName("DSC")->id;
  auto uslId = focus.pointByName("USL")->id;
  s4::HeadLimits limits; limits.beamAngleDeg = 25;
  for (int i = 0; i < 4; ++i) {
    s4::FocusAssignment a;
    a.fixtureId = row[i]; a.focusId = i < 2 ? dscId : uslId;
    a.limits = limits; a.gelOrColor = i < 2 ? "L201" : "L119";
    CHECK(focus.assign(a), "focus assignment");
  }

  // Presets
  auto preset = captureFocusPreset("Act 1", focus, book);
  CHECK(preset.entries.size() == 4, "preset captures all assignments");
  CHECK(preset.entries[0].reachable, "preset entry reachable");
  CHECK(preset.entries[0].fixtureLabel == "LX1-01", "preset label snapshot");
  CHECK(preset.entries[0].gelOrColor == "L201", "preset gel snapshot");
  CHECK(preset.entryFor(row[3]) != nullptr, "preset entryFor");
  book.fixture(row[0])->panDeg = 999;
  auto recall = recallFocusPreset(preset, book);
  CHECK(recall.applied == 4 && recall.missingFixture == 0, "preset recall");
  NEAR(book.fixture(row[0])->panDeg, preset.entries[0].panDeg, 1e-9,
       "recall restores pan");
  book.fixture(row[1])->locked = true;
  book.fixture(row[1])->panDeg = 42;
  recall = recallFocusPreset(preset, book);
  CHECK(recall.skippedLocked == 1 && recall.applied == 3, "recall skips locked");
  NEAR(book.fixture(row[1])->panDeg, 42, 1e-9, "locked fixture untouched");
  recall = recallFocusPreset(preset, book, true);
  CHECK(recall.applied == 4, "recall includeLocked");
  book.fixture(row[1])->locked = false;

  FocusPreset wrapA, wrapB;
  wrapA.name = "A"; wrapB.name = "B";
  FocusPresetEntry ea; ea.fixtureId = 1; ea.panDeg = 170; ea.tiltDeg = -30;
  ea.reachable = true;
  FocusPresetEntry eb = ea; eb.panDeg = -170; eb.tiltDeg = -10;
  FocusPresetEntry onlyB; onlyB.fixtureId = 2; onlyB.panDeg = 10;
  wrapA.entries = {ea}; wrapB.entries = {eb, onlyB};
  auto mid = interpolateFocusPresets(wrapA, wrapB, 0.5);
  CHECK(mid.entries.size() == 2, "interpolate keeps only-B fixture");
  NEAR(std::abs(mid.entries[0].panDeg), 180, 1e-9, "pan interpolates shortest wrap");
  NEAR(mid.entries[0].tiltDeg, -20, 1e-9, "tilt interpolates");
  NEAR(interpolateFocusPresets(wrapA, wrapB, 0).entries[0].panDeg, 170, 1e-9,
       "interpolate t=0 is A");
  NEAR(interpolateFocusPresets(wrapA, wrapB, 5).entries[0].panDeg, -170, 1e-9,
       "interpolate t clamped to B");
  auto diff = diffFocusPresets(wrapA, wrapB);
  CHECK(diff.common == 1 && diff.onlyB == 1 && diff.onlyA == 0, "diff counts");
  NEAR(diff.maxPanDeltaDeg, 20, 1e-9, "diff pan uses wrap distance");
  CHECK(diff.changed == 1, "diff changed above threshold");
  CHECK(diffFocusPresets(wrapA, wrapA).changed == 0, "diff self unchanged");

  // Unreachable capture filtering
  s4::FocusBook tightFocus;
  s4::FocusPoint tfp; tfp.name = "DSC"; tfp.position = {0, 0, -2};
  tightFocus.addPoint(tfp);
  s4::FocusAssignment ta; ta.fixtureId = row[0];
  ta.focusId = tightFocus.pointByName("DSC")->id;
  ta.limits = limits; ta.limits.tiltMinDeg = 0; // cannot tilt down
  tightFocus.assign(ta);
  CHECK(captureFocusPreset("Tight", tightFocus, book).entries.size() == 1,
        "unreachable kept by default");
  CHECK(!captureFocusPreset("Tight", tightFocus, book).entries[0].reachable,
        "unreachable flagged");
  CHECK(captureFocusPreset("Tight", tightFocus, book, false).entries.empty(),
        "unreachable excluded on request");

  // Preset book
  FocusPresetBook pbook;
  CHECK(pbook.addPreset(preset), "preset book add");
  CHECK(!pbook.addPreset(preset), "preset book dup name rejected");
  auto presetId = pbook.presetByName("act 1")->id;
  auto copyId = pbook.duplicatePreset(presetId, "Act 1 copy");
  CHECK(copyId.has_value(), "preset duplicate");
  CHECK(pbook.renamePreset(*copyId, "Ballad"), "preset rename");
  CHECK(!pbook.renamePreset(*copyId, "Act 1"), "preset rename clash rejected");
  CHECK(pbook.search("DSC").size() == 2, "preset search by focus name");
  CHECK(contains(pbook.chartCsv(presetId), "LX1-01"), "preset chart CSV rows");
  CHECK(contains(pbook.chartCsv(presetId), "L201"), "preset chart CSV gel");
  FocusPresetBook pbook2;
  CHECK(pbook2.fromJson(pbook.toJson(), &err), "preset book JSON roundtrip");
  CHECK(pbook2.presets().size() == 2, "preset book JSON count");
  NEAR(pbook2.presetByName("Act 1")->entries[0].panDeg,
       preset.entries[0].panDeg, 1e-9, "preset JSON pan preserved");
  CHECK(!pbook2.fromJson("{bad", &err), "preset book bad JSON rejected");
  CHECK(pbook2.presets().size() == 2, "preset book unchanged after bad JSON");
  CHECK(pbook.removePreset(*copyId), "preset remove");

  // Session checklist
  auto session = FocusSession::build("Focus call", focus, book);
  CHECK(session.steps().size() == 4, "session steps");
  CHECK(session.steps()[0].fixtureLabel == "LX1-01", "session walks unit order");
  CHECK(session.steps()[0].hangName == "LX1", "session hang name");
  CHECK(session.nextPending() == std::optional<std::size_t>(0), "session next");
  CHECK(session.mark(0, FocusStepState::Done, "shutter cut ok") == 1, "session mark");
  CHECK(session.mark(99, FocusStepState::Done) == 0, "session mark bad index");
  NEAR(session.progress01(), 0.25, 1e-9, "session progress");
  CHECK(session.markFixture(row[1], FocusStepState::NeedsAdjust, "ritoccare"),
        "session mark fixture");
  CHECK(!session.complete(), "session not complete with needs-adjust");
  session.mark(2, FocusStepState::Done);
  session.mark(3, FocusStepState::Skipped);
  CHECK(session.nextPending() == std::optional<std::size_t>(1),
        "needs-adjust resurfaces as next");
  session.mark(1, FocusStepState::Done);
  CHECK(session.complete(), "session complete");
  NEAR(session.progress01(), 1.0, 1e-9, "session full progress");
  CHECK(session.count(FocusStepState::Done) == 3, "session done count");
  FocusSession session2;
  CHECK(session2.fromJson(session.toJson(), &err), "session JSON roundtrip");
  CHECK(session2.steps().size() == 4 && session2.complete(),
        "session JSON state preserved");
  CHECK(session2.steps()[0].note == "shutter cut ok", "session JSON note");
  CHECK(contains(session.checklistCsv(), "LX1-01"), "session CSV rows");
  CHECK(contains(session.checklistCsv(), "done"), "session CSV state");
  session.reset();
  CHECK(session.progress01() == 0 && !session.complete(), "session reset");
  CHECK(focusStepStateFromString("fatto") == FocusStepState::Done, "IT fatto");
  CHECK(focusStepStateFromString("saltato") == FocusStepState::Skipped, "IT saltato");
  CHECK(focusStepStateFromString("da ritoccare") == FocusStepState::NeedsAdjust,
        "IT ritoccare");
  CHECK(!focusStepStateFromString("???"), "state unknown rejected");

  // Coverage grid
  auto grid = coverageGrid(focus, book, -6, 6, -8, 0, 1.0, 0.25);
  CHECK(grid.cols == 13 && grid.rows == 9, "coverage grid dimensions");
  CHECK(grid.values.size() == 117, "coverage grid values");
  CHECK(grid.maxValue > 0.25, "coverage lit somewhere");
  CHECK(grid.litFraction01 > 0 && grid.litFraction01 < 1, "coverage partial");
  CHECK(grid.uniformity01 >= 0 && grid.uniformity01 <= 1, "uniformity range");
  CHECK(!grid.darkCells.empty(), "dark cells reported");
  CHECK(grid.valueAt(6, 6) > 0, "cell near DSC lit"); // x=0,z=-2
  NEAR(grid.valueAt(-1, 0), 0, 1e-12, "valueAt outside is 0");
  auto capped = coverageGrid(focus, book, -6, 6, -8, 0, 0.01, 0.25);
  CHECK(capped.cols == 200 && capped.rows == 200, "coverage grid capped");
  auto tinySpacing = coverageGrid(focus, book, -6, 6, -8, 0, 1e-9, 0.25);
  CHECK(tinySpacing.cols == 200 && tinySpacing.rows == 200,
        "tiny spacing capped without overflow");
  CHECK(coverageGrid(focus, book, -6, 6, -8, 0, 0, 0.25).values.empty(),
        "zero spacing grid empty");
  s4::FocusBook emptyFocus;
  auto dark = coverageGrid(emptyFocus, book, -6, 6, -8, 0, 1.0, 0.25);
  NEAR(dark.maxValue, 0, 1e-12, "no assignments = dark grid");
  NEAR(dark.litFraction01, 0, 1e-12, "dark grid lit fraction");
  CHECK(coverageGrid(focus, book, 6, -6, -8, 0).values.empty(),
        "inverted coverage rect empty");

  // Tracking
  auto track = trackTarget({0, 7, 6}, {{-4, 1.6, -2}, {4, 1.6, -2}}, 2.0, 10);
  NEAR(track.pathLengthM, 8, 1e-9, "track path length");
  NEAR(track.durationS, 4, 1e-9, "track duration");
  CHECK(track.samples.size() == 41, "track sample count");
  CHECK(track.samples.front().panDeg < 0 && track.samples.back().panDeg > 0,
        "track pan sweeps across");
  NEAR(track.samples.front().panDeg, -track.samples.back().panDeg, 1e-6,
       "track pan symmetric");
  CHECK(track.maxPanRateDegS > 5 && track.maxPanRateDegS < 60,
        "track pan rate plausible");
  CHECK(!track.exceedsHeadSpeed, "track within default head speed");
  CHECK(trackTarget({0, 7, 6}, {{-4, 1.6, -2}, {4, 1.6, -2}}, 2.0, 10, 5)
            .exceedsHeadSpeed, "track exceeds slow head");
  auto emptyTrack = trackTarget({0, 7, 6}, {}, 2.0);
  CHECK(emptyTrack.samples.empty() && !emptyTrack.warnings.empty(),
        "empty track warns");
  CHECK(trackTarget({0, 7, 6}, {{0, 1, 0}}, 0).samples.empty(),
        "zero speed track rejected");
  auto still = trackTarget({0, 7, 6}, {{0, 1.6, -2}}, 2.0);
  CHECK(still.samples.size() == 1, "static target one sample");
  auto bent = trackTarget({0, 7, 6}, {{-4, 1.6, -2}, {0, 1.6, -6}, {4, 1.6, -2}},
                          1.0, 5);
  CHECK(bent.pathLengthM > 11 && bent.samples.size() > 10, "bent track path");

  // Beam / zoom / balance
  NEAR(requiredBeamAngleDeg(10, 1), 11.421, 0.01, "required beam angle");
  NEAR(requiredBeamAngleDeg(0, 1), 180, 1e-9, "zero throw beam angle");
  CHECK(zoomCanCover(10, 1, 5, 25), "zoom range covers");
  CHECK(!zoomCanCover(10, 1, 5, 10), "zoom too narrow at widest");
  CHECK(zoomCanCover(10, 0.2, 15, 25), "wider-than-needed beam still covers");
  CHECK(!zoomCanCover(10, 1, 25, 5), "inverted zoom range rejected");
  auto balance = balanceFocusPoints(focus, book);
  CHECK(balance.size() == 2, "balance rows per focus");
  double minScale = 1, maxScale = 0;
  for (auto& r : balance) {
    minScale = std::min(minScale, r.suggestedScale01);
    maxScale = std::max(maxScale, r.suggestedScale01);
    CHECK(r.reachableFixtures == 2, "balance reachable fixtures");
  }
  NEAR(maxScale, 1.0, 1e-9, "dimmest focus keeps full scale");
  CHECK(minScale < 1.0, "brighter focus scaled down");

  // ------------------------------------------ end-to-end: venue+truss+focus
  s4::PlacementBook rig;
  for (auto& h : exportHangPositions(*box)) CHECK(rig.addHang(h), "rig hang added");
  auto frontIds = rig.hangRow(rig.hangByName("LX box Front")->id, tmpl, 6, 1.0);
  CHECK(frontIds.size() == 6, "fixtures hung on exported truss run");
  s4::FocusBook rigFocus;
  s4::FocusPoint cs; cs.name = "CS"; cs.position = {0, 1.0, -4};
  rigFocus.addPoint(cs);
  for (auto id : frontIds) {
    s4::FocusAssignment a; a.fixtureId = id;
    a.focusId = rigFocus.pointByName("CS")->id; a.limits = limits;
    rigFocus.assign(a);
  }
  auto rigPreset = captureFocusPreset("Box focus", rigFocus, rig);
  CHECK(rigPreset.entries.size() == 6, "end-to-end preset");
  auto rigSession = FocusSession::build("Box call", rigFocus, rig);
  CHECK(rigSession.steps().size() == 6, "end-to-end session");
  CHECK(validateTrussLayout(*box, &pros->bounds, pros->params.ceilingHeightM)
            .empty(), "end-to-end truss fits venue");


  // Regression: deep arc (sagitta > half-chord) bulges toward +z, not back.
  {
    TrussLayoutParams ap; ap.kind = TrussLayoutKind::Arc;
    ap.widthM = 6; ap.depthM = 5; ap.center = {0, 0, -4}; ap.arcSegments = 8;
    auto deep = buildTrussLayout(ap, "Deep arc");
    CHECK(deep.has_value(), "deep arc builds");
    double maxZ = -1e9;
    for (auto& r : deep->runs) maxZ = std::max({maxZ, r.start.z, r.end.z});
    NEAR(maxZ, 1.0, 0.05, "deep arc apex at centre+sagitta");
    NEAR(deep->runs.front().start.z, -4.0, 1e-6, "deep arc endpoint z");
    NEAR(deep->runs.back().end.z, -4.0, 1e-6, "deep arc far endpoint z");
    CHECK(deep->bounds.max.z > 0.8, "deep arc bounds toward audience");
  }
  // Regression: non-finite inputs never poison poses / grids / tracking.
  {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    FocusPreset bad; bad.name = "Bad";
    FocusPresetEntry be; be.fixtureId = frontIds[0];
    be.panDeg = nan; be.tiltDeg = -30; be.reachable = true;
    bad.entries.push_back(be);
    double panBefore = rig.fixture(frontIds[0])->panDeg;
    auto rep = recallFocusPreset(bad, rig, true);
    CHECK(rep.applied == 0 && rep.unreachable == 1, "NaN preset not recalled");
    CHECK(rig.fixture(frontIds[0])->panDeg == panBefore, "pose unpoisoned");
    auto blended = interpolateFocusPresets(wrapA, wrapA, nan);
    CHECK(std::isfinite(blended.entries[0].panDeg), "NaN blend t -> a pose");
    auto nanGrid = coverageGrid(rigFocus, rig, -5, 5, -8, 0, 0.5, nan);
    CHECK(nanGrid.cols == 0 && nanGrid.values.empty(), "NaN threshold grid empty");
    auto nanTrack = trackTarget({0, 7, 0}, {{0, 0, -4}, {nan, 0, -4}}, 1.0);
    CHECK(nanTrack.samples.empty() && !nanTrack.warnings.empty(),
          "NaN track path rejected");
    auto nanHz = trackTarget({0, 7, 0}, {{-2, 0, -4}, {2, 0, -4}}, 1.0, nan, nan);
    CHECK(!nanHz.samples.empty() && std::isfinite(nanHz.maxPanRateDegS),
          "NaN sampleHz/headSpeed defaulted");
    CHECK(!zoomCanCover(10, 2, nan, 30), "NaN zoom min rejected");
    auto pts = hangPointsAlong(box->runs[0], 3, nan);
    CHECK(pts.size() == 3 && std::isfinite(pts[1].x), "NaN hang margin -> 0");
  }

  // ------------------------------------------ canvas M7.01/M7.02/S16.02
  {
    StageCanvas cv;
    CHECK(cv.venue().zone("Stage") && cv.venue().zone("FOH"),
          "canvas default venue has stage+FOH zones");
    CHECK(cv.truss().run("Front") && cv.truss().run("Back"),
          "canvas default box truss runs");
    std::vector<CanvasFixture> patch;
    for (int i = 1; i <= 8; ++i)
      patch.push_back({i, "Beam " + std::to_string(i), "moving-head", "std",
                       1, 1 + (i - 1) * 16, 16});
    auto sync = cv.syncPatch(patch);
    CHECK(sync.added == 8 && sync.total == 8, "syncPatch adds patched fixtures");
    CHECK(cv.placement(1)->hangRun == "Front", "auto-place hangs on Front");
    NEAR(cv.placement(1)->position.y, cv.truss().params.trimHeightM, 1e-9,
         "auto-place y = trim height");
    // move with 0.25 m grid snap, away from truss -> floor/stage height
    cv.setGrid(0.25, true, 15);
    CHECK(cv.moveFixture(1, 1.13, -3.87), "move fixture");
    NEAR(cv.placement(1)->position.x, 1.25, 1e-9, "move snaps x to grid");
    NEAR(cv.placement(1)->position.z, -3.75, 1e-9, "move snaps z to grid");
    // move onto the Front run line -> hang-attach
    double frontZ = cv.truss().run("Front")->start.z;
    CHECK(cv.moveFixture(2, 0.1, frontZ + 0.2), "move near front truss");
    CHECK(cv.placement(2)->hangRun == "Front", "move hang-attaches to run");
    NEAR(cv.placement(2)->position.y, cv.truss().params.trimHeightM, 1e-9,
         "hang-attach y = trim");
    // rotate snap 15 deg + wrap
    CHECK(cv.rotateFixture(1, 22), "rotate fixture");
    NEAR(cv.placement(1)->yawDeg, 15, 1e-9, "rotate snaps to 15 deg");
    CHECK(cv.rotateFixture(1, 190), "rotate wrap");
    NEAR(cv.placement(1)->yawDeg, -165, 1e-9, "yaw normalized (-180,180]");
    CHECK(!cv.moveFixture(999, 0, 0), "move unknown fixture rejected");
    CHECK(!cv.rotateFixture(1, std::numeric_limits<double>::quiet_NaN()), "rotate NaN rejected");
    // clamp to venue bounds
    CHECK(cv.moveFixture(3, 999, 999), "move far outside");
    CHECK(cv.venue().containsXZ(cv.placement(3)->position),
          "move clamped inside venue");
    // grid lines cover bounds, capped
    CHECK(cv.gridLinesX().size() > 10 && cv.gridLinesX().size() <= 400,
          "grid lines X generated+capped");
    CHECK(!cv.gridLinesZ().empty(), "grid lines Z generated");
    // hang + distribute on Back run
    CHECK(cv.hangFixture(4, "Back", 2.0), "hang on Back at 2 m");
    CHECK(cv.placement(4)->hangRun == "Back", "hang run recorded");
    CHECK(cv.distributeOnRun("Front") == 8, "distribute all on Front");
    CHECK(cv.placement(8)->position.x > cv.placement(1)->position.x,
          "distribute spreads along run");
    // re-sync: fixture 8 unpatched, 9 patched; positions of kept survive
    double keptX = cv.placement(1)->position.x;
    patch.pop_back();
    patch.push_back({9, "Wash 9", "rgbw", "std", 2, 1, 4});
    sync = cv.syncPatch(patch);
    CHECK(sync.removed == 1 && sync.added == 1 && sync.kept == 7,
          "re-sync add/remove/keep");
    CHECK(cv.placement(8) == nullptr && cv.placement(9) != nullptr,
          "unpatched dropped, new placed");
    NEAR(cv.placement(1)->position.x, keptX, 1e-9, "kept position survives sync");
    // venue/room builder: club, bigger stage, FOH moves
    double fohBefore = cv.venue().fohPosition.z;
    CHECK(cv.setVenue("discoteca", 14, 9, 26, 32, 8, 20), "setVenue club IT");
    CHECK(cv.venue().kind == VenueKind::Club, "venue kind applied");
    NEAR(cv.venue().params.stageWidthM, 14, 1e-9, "room builder stage width");
    CHECK(cv.venue().fohPosition.z != fohBefore, "FOH repositioned by builder");
    CHECK(cv.venue().zone("Stage") && cv.venue().zonesOfKind(ZoneKind::Exit).size() >= 1,
          "walls/stage/exits rebuilt");
    CHECK(!cv.setVenue("nope"), "unknown venue rejected");
    // truss geometry: goalpost (Front+legs), Back hang refs cleared
    CHECK(cv.hangFixture(5, "Back", 1.0), "hang Back before truss change");
    CHECK(cv.setTruss("goalpost", 12, 0, 6.5), "setTruss goalpost");
    CHECK(cv.truss().run("Front") && !cv.truss().run("Back"),
          "goalpost geometry rebuilt");
    CHECK(cv.placement(5)->hangRun.empty(), "vanished run hang cleared");
    NEAR(cv.truss().params.trimHeightM, 6.5, 1e-9, "trim height applied");
    CHECK(!cv.setTruss("nope"), "unknown truss rejected");
    // stage graph: positions feed nodes, hang/patch edges present
    cv.distributeOnRun("Front");
    auto graph = cv.stageGraph();
    const GraphNode* n1 = graph.node("fixture:1");
    CHECK(n1 && std::abs(n1->position.x - cv.placement(1)->position.x) < 1e-9,
          "graph fixture node carries canvas position");
    CHECK(graph.node("venue") && graph.node("foh") &&
          graph.node("truss:Front") && graph.node("universe:2"),
          "graph venue/foh/truss/universe nodes");
    bool hangEdge = false, patchEdge = false;
    for (auto& e : graph.edges) {
      if (e.kind == "hangsOn" && e.to == "truss:Front") hangEdge = true;
      if (e.kind == "patched" && e.to == "universe:2") patchEdge = true;
    }
    CHECK(hangEdge && patchEdge, "graph hangsOn+patched edges");
    CHECK(contains(graph.toJson(), "\"fixture:1\""), "graph JSON export");
    // project save/load round-trip (string + atomic file)
    cv.moveFixture(1, -2.3, -4.1);
    cv.rotateFixture(1, 45);
    std::string proj = cv.toJson();
    StageCanvas cv2;
    std::string err;
    CHECK(cv2.fromJson(proj, &err), "project JSON loads");
    CHECK(cv2.venue().kind == VenueKind::Club &&
          cv2.truss().kind == TrussLayoutKind::Goalpost,
          "project venue+truss restored");
    NEAR(cv2.placement(1)->position.x, cv.placement(1)->position.x, 1e-9,
         "project placement restored");
    NEAR(cv2.placement(1)->yawDeg, 45, 1e-9, "project yaw restored");
    CHECK(cv2.fixtures().at(9).universe == 2, "project patch meta restored");
    CHECK(cv.saveToFile("/tmp/lumen_stage_canvas_test.json", &err),
          "project atomic file save");
    StageCanvas cv3;
    CHECK(cv3.loadFromFile("/tmp/lumen_stage_canvas_test.json", &err),
          "project file load");
    CHECK(cv3.placements().size() == cv.placements().size(),
          "file round-trip fixture count");
    CHECK(!cv3.fromJson("{\"kind\":\"other\"}", &err),
          "wrong-kind project rejected");
    CHECK(cv3.placements().size() == cv.placements().size(),
          "failed load leaves canvas untouched");
    // state JSON for QML consumption
    std::string st = cv.stateJson();
    CHECK(contains(st, "\"zones\"") && contains(st, "\"runs\"") &&
          contains(st, "\"linesX\"") && contains(st, "\"graph\"") &&
          contains(st, "\"hangRun\"") && contains(st, "PLANNING"),
          "state JSON zones/runs/grid/graph/disclaimer");
  }


  // ----------------------- batch multi-select + undo/redo (Stage Designer)
  {
    StageCanvas cv;
    std::vector<CanvasFixture> patch;
    for (int i = 1; i <= 4; ++i) {
      CanvasFixture f; f.id = i; f.name = "F" + std::to_string(i);
      f.universe = 1; f.address = 1 + (i - 1) * 16; f.footprint = 16;
      patch.push_back(f);
    }
    cv.syncPatch(patch);
    cv.setGrid(0.25, false, 15);  // exact math, no snap quantization
    cv.moveFixture(1, 0, -4); cv.moveFixture(2, 1, -2);
    cv.moveFixture(3, 3, -6); cv.moveFixture(4, 6, -4);
    auto X = [&](int id) { return cv.placement(id)->position.x; };
    auto Z = [&](int id) { return cv.placement(id)->position.z; };
    // Atomic rejection: bad/duplicate/empty/too-few/non-finite move nothing.
    CHECK(cv.batchTransform({1, 99}, BatchOp::AlignLeft) == 0 &&
          X(1) == 0 && contains(cv.lastError(), "nothing moved"),
          "batch unknown id rejected atomically");
    CHECK(cv.batchTransform({1, 1}, BatchOp::AlignLeft) == 0, "batch dup rejected");
    CHECK(cv.batchTransform({}, BatchOp::Nudge, 1, 0) == 0, "batch empty rejected");
    CHECK(cv.batchTransform({1, 2}, BatchOp::DistributeX) == 0,
          "distribute needs >=3");
    CHECK(cv.batchTransform({1}, BatchOp::AlignLeft) == 0, "align needs >=2");
    CHECK(cv.batchTransform({1, 2}, BatchOp::Nudge,
                            std::numeric_limits<double>::quiet_NaN(), 0) == 0 &&
          X(1) == 0, "batch non-finite rejected");
    BatchOp parsed;
    CHECK(batchOpFromString("distribute-x", &parsed) &&
          parsed == BatchOp::DistributeX, "batch op parse");
    CHECK(!batchOpFromString("explode", &parsed), "batch op unknown rejected");
    // Distribute X: 0,1,3,6 -> 0,2,4,6 (order preserved by current x).
    CHECK(cv.batchTransform({4, 2, 1, 3}, BatchOp::DistributeX) == 4,
          "distribute-x moves 4");
    NEAR(X(1), 0, 1e-9, "distribute keeps min"); NEAR(X(2), 2, 1e-9, "distribute 2");
    NEAR(X(3), 4, 1e-9, "distribute 3"); NEAR(X(4), 6, 1e-9, "distribute keeps max");
    CHECK(cv.undo() && X(2) == 1 && X(3) == 3, "undo distribute restores");
    CHECK(cv.canRedo() && cv.redo() && X(2) == 2, "redo distribute reapplies");
    // Align front (max z = -2) + undo label/depth in state JSON.
    CHECK(cv.batchTransform({1, 2, 3}, BatchOp::AlignFront) == 3 &&
          Z(1) == -2 && Z(3) == -2 && Z(4) == -4, "align-front selection only");
    CHECK(contains(cv.stateJson(), "\"history\"") &&
          contains(cv.stateJson(), "align-front"), "state JSON history+label");
    CHECK(cv.undo() && Z(1) == -4, "undo align-front");
    // Mirror X about centroid (x 0,2,4,6 -> cx 3): 1<->6, 2<->4; yaw flips.
    cv.rotateFixture(1, 30);
    CHECK(cv.batchTransform({1, 2, 3, 4}, BatchOp::MirrorX) == 4 &&
          X(1) == 6 && X(4) == 0 && X(2) == 4 && X(3) == 2,
          "mirror-x about centroid");
    NEAR(cv.placement(1)->yawDeg, -30, 1e-9, "mirror-x flips yaw");
    CHECK(cv.undo() && X(1) == 0, "undo mirror");
    // Rotate group +90 deg about centroid (3,-4): (0,-4)->(3,-7) for #1.
    CHECK(cv.batchTransform({1, 2, 3, 4}, BatchOp::RotateGroup, 90) == 4,
          "rotate-group 90");
    NEAR(X(1), 3, 1e-9, "rotate-group x"); NEAR(Z(1), -7, 1e-9, "rotate-group z");
    CHECK(cv.undo(), "undo rotate-group");
    // Nudge single + new edit clears redo branch.
    CHECK(cv.batchTransform({2}, BatchOp::Nudge, 0.5, -0.5) == 1 &&
          X(2) == 2.5 && Z(2) == -2.5, "nudge single fixture");
    CHECK(!cv.canRedo(), "fresh edit clears redo");
    // Single move is undoable too; venue rebuild clears history.
    CHECK(cv.moveFixture(2, -3, -3) && cv.undo() && X(2) == 2.5,
          "undo single move");
    CHECK(cv.canUndo(), "history present before venue change");
    CHECK(cv.setVenue("club", 0, 0, 0, 0, 0, 0) && !cv.canUndo() &&
          !cv.undo(), "venue rebuild clears history");
  }


  // Spatial selection: rubber-band rect + freeform lasso (pure query,
  // feeds batchTransform; no placement/history mutation).
  {
    StageCanvas cv;
    std::vector<CanvasFixture> patch;
    for (int i = 1; i <= 5; ++i) {
      CanvasFixture f; f.id = i; f.name = "S" + std::to_string(i);
      f.universe = 1; f.address = 1 + (i - 1) * 16; f.footprint = 16;
      patch.push_back(f);
    }
    cv.syncPatch(patch);
    cv.setGrid(0.25, false, 15);
    cv.moveFixture(1, -4, -4); cv.moveFixture(2, -2, -4);
    cv.moveFixture(3, 0, -4);  cv.moveFixture(4, 2, -4);
    cv.moveFixture(5, 0, -1);
    const size_t histBefore = cv.undoDepth();
    CHECK(cv.selectInRect(-5, -5, -1, -3) ==
              std::vector<int>({1, 2}), "rect select left pair");
    CHECK(cv.selectInRect(-1, -3, -5, -5) ==
              std::vector<int>({1, 2}), "rect any drag direction");
    CHECK(cv.selectInRect(-4, -4, 2, -4) ==
              std::vector<int>({1, 2, 3, 4}), "rect edges inclusive");
    CHECK(cv.selectInRect(10, 10, 12, 12).empty() &&
          cv.lastError().empty(), "rect no hits is valid empty");
    CHECK(cv.selectInRect(0, 0, std::numeric_limits<double>::quiet_NaN(), 1)
                  .empty() && contains(cv.lastError(), "non-finite"),
          "rect non-finite refused");
    // Triangle lasso around #3/#5, excluding the rest of the row.
    CHECK(cv.selectInPolygon({{-1, -5}, {1, -5}, {0, 0}}) ==
              std::vector<int>({3, 5}), "lasso triangle select");
    // Boundary counts: #2 exactly on the left edge x=-2.
    CHECK(cv.selectInPolygon({{-2, -5}, {1, -5}, {1, -3}, {-2, -3}}) ==
              std::vector<int>({2, 3}), "lasso boundary inclusive");
    CHECK(cv.selectInPolygon({{0, 0}, {1, 1}}).empty() &&
          contains(cv.lastError(), ">= 3"), "lasso <3 points refused");
    CHECK(cv.selectInPolygon({{0, 0}, {1, 0},
              {std::numeric_limits<double>::infinity(), 1}}).empty() &&
          contains(cv.lastError(), "non-finite"), "lasso non-finite refused");
    std::vector<std::pair<double, double>> huge(4097, {0, 0});
    CHECK(cv.selectInPolygon(huge).empty() &&
          contains(cv.lastError(), "cap 4096"), "lasso point cap refused");
    CHECK(cv.undoDepth() == histBefore, "selection does not touch history");
    // Selection feeds the atomic batch directly.
    auto picked = cv.selectInRect(-5, -5, 1, -3);
    CHECK(cv.batchTransform(picked, BatchOp::AlignFront) == 3,
          "rect selection feeds batch");
  }

  // Perf smoke: capped coverage grid + big session build stay snappy.
  auto t0 = std::chrono::steady_clock::now();
  auto perfGrid = coverageGrid(rigFocus, rig, -10, 10, -12, 4, 0.1, 0.25);
  auto t1 = std::chrono::steady_clock::now();
  double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  std::printf("stage5 perf: coverage %dx%d in %.1f ms\n",
              perfGrid.cols, perfGrid.rows, ms);
  CHECK(ms < 5000, "coverage perf smoke");

  // F1: oversize sparse canvas rejected by stat cap, named error.
  {
    namespace fs = std::filesystem;
    const std::string big = "/tmp/lumen_stage_canvas_big.json";
    { std::ofstream f(big, std::ios::binary); }
    fs::resize_file(big, kMaxCanvasFileBytes + 1);
    StageCanvas cvBig; std::string err;
    CHECK(!cvBig.loadFromFile(big, &err), "oversize canvas rejected");
    CHECK(contains(err, "file too large") &&
          contains(err, "kMaxCanvasFileBytes"), "canvas cap error named");
    fs::remove(big);
  }
  std::printf("stage5: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}
