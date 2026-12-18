// stage11 tests: scenic flats, kabuki drops, followspot positions.
// Planning-model arithmetic only — flat figures are not structural/stability
// assessment, drop figures are not rigging certification and followspot
// figures are not electrical/eye-safety assessment (see headers).
#include "lumen/stage11/stage11.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using namespace lumen::stage11;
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
static FlatUnit flat(const std::string& name, FlatKind k) {
  FlatUnit f; f.name = name; f.kind = k; return f;  // 2.4x3 at (0,-5)
}
static DropUnit drop(const std::string& name, DropKind k) {
  DropUnit d; d.name = name; d.kind = k; return d;  // 10 wide, trim 7, drop 6
}
static SpotPosition spot(const std::string& name, SpotKind k) {
  SpotPosition s; s.name = name; s.kind = k; return s;  // (0,8,18)->(0,1.7,-5)
}

int main() {
  const double kNaN = std::numeric_limits<double>::quiet_NaN();

  // -------------------------------------------------------------- flat kinds
  CHECK(std::string(toString(FlatKind::HardFlat)) == "HardFlat", "flat kind");
  CHECK(contains(flatKindNameIt(FlatKind::DoorFlat), "porta"), "flat kind IT");
  CHECK(flatKindFromString("Quinta con finestra") == FlatKind::WindowFlat, "window IT ci");
  CHECK(flatKindFromString("sagoma") == FlatKind::ProfileFlat, "profile IT");
  CHECK(!flatKindFromString("banana"), "flat kind garbage rejected");
  CHECK(suggestFlatKind("quinta con porta SL") == FlatKind::DoorFlat, "suggest door");
  CHECK(suggestFlatKind("sagoma albero") == FlatKind::ProfileFlat, "suggest profile");
  CHECK(suggestFlatKind("parete compensato") == FlatKind::HardFlat, "suggest hard");
  CHECK(suggestFlatKind("quinta a libro") == FlatKind::BookFlat, "suggest book");
  CHECK(suggestFlatKind("tela dipinta") == FlatKind::SoftFlat, "suggest soft");
  CHECK(!suggestFlatKind("mystery"), "suggest flat unknown nullopt");
  CHECK(hasOpening(FlatKind::DoorFlat) && !hasOpening(FlatKind::SoftFlat), "hasOpening");

  // ------------------------------------------------------------- flat timber
  FlatUnit wall = flat("Wall SL", FlatKind::SoftFlat);
  NEAR(wall.grossAreaM2(), 7.2, 1e-12, "gross area");
  NEAR(wall.facingAreaM2(), 7.2, 1e-12, "facing area no opening");
  NEAR(innerWidthM(wall), 2.26, 1e-12, "inner width");
  NEAR(innerHeightM(wall), 2.86, 1e-12, "inner height");
  CHECK(*toggleCount(wall) == 4, "3m / 0.6 spacing = 4 toggles");
  auto cuts = cutList(wall);
  CHECK(cuts.size() == 3, "cut list pieces");
  CHECK(cuts[0].piece == "stile" && cuts[0].count == 2, "stiles");
  NEAR(cuts[0].lengthM, 3.0, 1e-12, "stile length");
  CHECK(cuts[1].piece == "rail", "rails");
  NEAR(cuts[1].lengthM, 2.26, 1e-12, "rail length between stiles");
  CHECK(cuts[2].piece == "toggle" && cuts[2].count == 4, "toggles");
  NEAR(*timberLengthM(wall), 19.56, 1e-9, "timber total 6+4.52+9.04");
  FlatUnit diag = wall; diag.diagonalBrace = true;
  CHECK(cutList(diag).size() == 4, "diagonal in cut list");
  NEAR(cutList(diag)[3].lengthM, std::hypot(2.26, 2.86), 1e-12, "diagonal length");
  NEAR(*timberLengthM(diag), 19.56 + std::hypot(2.26, 2.86), 1e-9, "timber with diagonal");
  FlatUnit exact = wall; exact.heightM = 1.8;  // 3 bays exactly
  CHECK(*toggleCount(exact) == 2, "exact spacing multiple toggles");
  FlatUnit noSpacing = wall; noSpacing.toggleSpacingM = 0;
  CHECK(!toggleCount(noSpacing), "toggle count unknown unentered");
  CHECK(!timberLengthM(noSpacing), "timber unknown without spacing");
  CHECK(cutList(noSpacing).size() == 2, "cut list visibly lacks toggles");

  // ------------------------------------------------------------- flat facing
  NEAR(facingMaterialAreaM2(wall), 7.92, 1e-9, "facing material incl 10% waste");
  CHECK(!facingSheetsNeeded(wall), "sheets unknown unentered");
  FlatUnit sheeted = wall; sheeted.sheetWidthM = 1.22; sheeted.sheetHeightM = 2.44;
  CHECK(*facingSheetsNeeded(sheeted) == 3, "7.92 / 2.9768 rounds up to 3 sheets");
  CHECK(!canvasLinearM(wall), "canvas unknown unentered");
  FlatUnit canvas = wall; canvas.canvasRollWidthM = 1.5;
  NEAR(*canvasLinearM(canvas), 6.6, 1e-9, "2 strips x 3m + waste");
  FlatUnit door = flat("Door", FlatKind::DoorFlat);
  door.openingWidthM = 0.9; door.openingHeightM = 2.1;
  NEAR(door.openingAreaM2(), 1.89, 1e-12, "door opening area");
  NEAR(door.facingAreaM2(), 5.31, 1e-9, "facing minus opening");
  FlatUnit profile = flat("Tree", FlatKind::ProfileFlat);
  profile.profileFillPercent = 50;
  NEAR(profile.facingAreaM2(), 3.6, 1e-12, "profile fill halves facing");
  FlatUnit overOpen = door; overOpen.openingWidthM = 9; overOpen.openingHeightM = 9;
  NEAR(overOpen.facingAreaM2(), 0.0, 1e-12, "oversized opening clamps facing at 0");
  CHECK(!flatMassKg(wall), "mass unknown without entered figures");
  FlatUnit weighed = wall; weighed.timberMassKgPerM = 0.5; weighed.facingMassKgPerM2 = 0.3;
  NEAR(*flatMassKg(weighed), 11.94, 1e-9, "mass timber+facing entered");
  FlatUnit halfWeighed = wall; halfWeighed.timberMassKgPerM = 0.5;
  CHECK(!flatMassKg(halfWeighed), "partial mass figures stay unknown");

  // -------------------------------------------------------------- flat brace
  NEAR(braceLengthM(wall), std::hypot(2.0, 1.2), 1e-12, "brace length");
  NEAR(braceAngleDeg(wall), 59.036, 1e-3, "brace angle");
  Vec3 foot = braceFoot(wall);
  NEAR(foot.x, 0, 1e-12, "brace foot x"); NEAR(foot.z, -6.2, 1e-12, "brace foot behind");
  NEAR(foot.y, 0, 1e-12, "brace foot on floor");
  CHECK(!requiredBraceFootDistanceM(wall), "required foot unknown without max angle");
  FlatUnit capped = wall; capped.maxBraceAngleDeg = 45;
  NEAR(*requiredBraceFootDistanceM(capped), 2.0, 1e-12, "45deg needs foot = attach");
  FlatUnit turned = wall; turned.yawDeg = 90;
  auto ends = turned.planEndpoints();
  NEAR(ends.first.z, -3.8, 1e-9, "yaw90 stage-right end downstage");
  NEAR(ends.second.z, -6.2, 1e-9, "yaw90 stage-left end upstage");
  Vec3 tfoot = braceFoot(turned);
  NEAR(tfoot.x, -1.2, 1e-9, "yaw90 brace foot behind face (-x)");
  NEAR(tfoot.z, -5.0, 1e-9, "yaw90 brace foot z");
  auto b = wall.bounds();
  CHECK(b.valid, "flat bounds valid");
  NEAR(b.min.x, -1.2, 1e-12, "bounds x min"); NEAR(b.max.y, 3.0, 1e-12, "bounds top");
  NEAR(b.max.z, -4.975, 1e-12, "bounds frame depth");
  FlatUnit stack = wall; stack.quantity = 4;
  NEAR(stackDepthM(stack), 0.26, 1e-12, "stack depth with gaps");
  NEAR(storageAreaM2(stack), 0.624, 1e-12, "storage footprint");
  CHECK(contains(explainFlat(wall), "mass unknown"), "explain flat unknown mass");
  CHECK(contains(explainFlat(weighed), kFlatDisclaimer), "explain flat disclaimer");

  // --------------------------------------------------------- flat validation
  CHECK(validateFlats({weighed}).empty(), "clean flat no diagnostics");
  FlatUnit bad = wall; bad.widthM = -1;
  CHECK(hasCode(validateFlats({bad}), "bad-size"), "bad size flagged");
  FlatUnit nanFlat = wall; nanFlat.yawDeg = kNaN;
  CHECK(hasCode(validateFlats({nanFlat}), "non-finite"), "nan flagged");
  FlatUnit fatTimber = wall; fatTimber.timberWidthM = 1.3;
  CHECK(hasCode(validateFlats({fatTimber}), "timber-too-wide"), "timber too wide");
  CHECK(hasCode(validateFlats({noSpacing}), "toggle-spacing-unknown"), "spacing unknown");
  FlatUnit bareDoor = flat("Bare door", FlatKind::DoorFlat);
  CHECK(hasCode(validateFlats({bareDoor}), "opening-missing"), "opening missing");
  FlatUnit oddOpen = wall; oddOpen.openingWidthM = 1; oddOpen.openingHeightM = 2;
  CHECK(hasCode(validateFlats({oddOpen}), "opening-unexpected"), "opening unexpected");
  CHECK(hasCode(validateFlats({overOpen}), "opening-oversized"), "opening oversized");
  FlatUnit steep = wall; steep.maxBraceAngleDeg = 45;
  CHECK(hasCode(validateFlats({steep}), "brace-too-steep"), "brace too steep");
  FlatUnit high = wall; high.braceAttachHeightM = 3.5;
  CHECK(hasCode(validateFlats({high}), "brace-attach-above-flat"), "attach above flat");
  FlatUnit offset = wall; offset.braceLateralOffsetM = 2;
  CHECK(hasCode(validateFlats({offset}), "brace-offset-off-flat"), "brace offset off flat");
  FlatUnit down = wall; down.centerZM = 0.5;
  CHECK(hasCode(validateFlats({down}), "crosses-plaster-line"), "plaster crossing");
  FlatUnit dupA = wall, dupB = wall; dupB.centerXM = 5;
  CHECK(hasCode(validateFlats({dupA, dupB}), "duplicate-name"), "duplicate ci");
  // Joined end-to-end and T-joins are legitimate; crossing/collinear overlap not.
  FlatUnit joined = wall; joined.name = "Joined"; joined.centerXM = 2.4;
  CHECK(!hasCode(validateFlats({wall, joined}), "flat-overlap"), "end-to-end join ok");
  FlatUnit tee = wall; tee.name = "Tee"; tee.centerXM = 1.2; tee.yawDeg = 90;
  CHECK(!hasCode(validateFlats({wall, tee}), "flat-overlap"), "T join ok");
  FlatUnit crossFlat = wall; crossFlat.name = "Cross"; crossFlat.yawDeg = 90;
  CHECK(hasCode(validateFlats({wall, crossFlat}), "flat-overlap"), "crossing overlaps");
  FlatUnit collinear = wall; collinear.name = "Collinear"; collinear.centerXM = 1.2;
  CHECK(hasCode(validateFlats({wall, collinear}), "flat-overlap"), "collinear overlaps");

  // --------------------------------------------------------------- flat book
  FlatBook book;
  CHECK(book.add(weighed), "book add");
  FlatUnit doorQ = door; doorQ.quantity = 2;
  CHECK(book.add(doorQ), "book add door x2");
  CHECK(!book.add(weighed), "book rejects duplicate");
  FlatUnit nameless; nameless.name = "";
  CHECK(!book.add(nameless), "book rejects empty name");
  CHECK(book.find("wall sl") != nullptr, "book find ci");
  CHECK(book.search("porta").size() == 1, "book search IT kind");
  CHECK(book.byKind(FlatKind::DoorFlat).size() == 1, "book by kind");
  CHECK(book.totalQuantity() == 3, "book quantity");
  NEAR(book.totalFacingAreaM2(), 7.2 + 2 * 5.31, 1e-9, "book facing weighted");
  NEAR(book.knownMassKg(), 11.94, 1e-9, "book known mass");
  CHECK(book.unknownMassCount() == 1, "book unknown mass count");
  CHECK(book.unknownTimberCount() == 0, "book timber all known");
  std::string json = book.toJson();
  FlatBook book2; std::string err;
  CHECK(book2.fromJson(json, &err), "flat json roundtrip");
  CHECK(book2.flats().size() == 2, "flat json count");
  NEAR(book2.find("Door")->openingWidthM, 0.9, 1e-12, "flat json opening kept");
  CHECK(book2.find("Door")->quantity == 2, "flat json quantity kept");
  FlatBook book3;
  CHECK(!book3.fromJson("{\"flats\":[{\"name\":\"X\",\"kind\":\"Nope\",\"widthM\":1,\"heightM\":1}]}", &err),
        "flat json bad kind rejected");
  CHECK(!book3.fromJson("not json", &err), "flat json garbage rejected");
  std::string csv = book.scheduleCsv();
  CHECK(csv.rfind(kFlatDisclaimer, 0) == 0, "flat csv disclaimer first");
  CHECK(contains(csv, "unknown"), "flat csv unknown mass printed");
  CHECK(book.remove("DOOR"), "book remove ci");
  CHECK(!book.remove("Door"), "book remove missing");

  // ------------------------------------------------------------- kabuki kinds
  CHECK(std::string(toString(DropKind::ConfettiDrop)) == "ConfettiDrop", "drop kind");
  CHECK(contains(dropKindNameIt(DropKind::FabricDrop), "kabuki"), "drop kind IT");
  CHECK(dropKindFromString("Coriandoli") == DropKind::ConfettiDrop, "confetti IT ci");
  CHECK(!dropKindFromString("banana"), "drop kind garbage");
  CHECK(suggestDropKind("kabuki finale") == DropKind::FabricDrop, "suggest kabuki");
  CHECK(suggestDropKind("coriandoli oro") == DropKind::ConfettiDrop, "suggest confetti");
  CHECK(suggestDropKind("caduta palloncini") == DropKind::BalloonDrop, "suggest balloons");
  CHECK(suggestDropKind("rivelazione telo") == DropKind::FabricReveal, "suggest reveal");
  CHECK(!suggestDropKind("mystery"), "suggest drop unknown");
  CHECK(isFabricKind(DropKind::NetDrop) && !isFabricKind(DropKind::ConfettiDrop), "fabric kinds");
  CHECK(hasFreeFallEstimate(DropKind::FabricDrop) &&
        !hasFreeFallEstimate(DropKind::StreamerDrop), "free-fall kinds");

  // -------------------------------------------------------------- kabuki pins
  DropUnit kab = drop("Kabuki finale", DropKind::FabricDrop);
  NEAR(kab.fabricAreaM2(), 60.0, 1e-12, "fabric area");
  NEAR(kab.clearanceBelowM(), 1.0, 1e-12, "clearance below fabric");
  NEAR(kab.barLengthM(), 10.5, 1e-12, "bar length with allowance");
  CHECK(*pinCount(kab) == 21, "10m / 0.5 spacing = 21 pins");
  NEAR(*actualPinSpacingM(kab), 0.5, 1e-12, "actual pin spacing exact");
  auto pins = pinPositions(kab);
  CHECK(pins.size() == 21, "pin positions count");
  NEAR(pins.front().x, -5.0, 1e-12, "first pin stage-right");
  NEAR(pins.back().x, 5.0, 1e-12, "last pin stage-left");
  NEAR(pins.front().y, 7.0, 1e-12, "pins at trim");
  DropUnit wide = kab; wide.widthM = 10.2;
  CHECK(*pinCount(wide) == 22, "spacing rounds pin count up");
  NEAR(*actualPinSpacingM(wide), 10.2 / 21, 1e-12, "actual spacing tightens");
  DropUnit noPins = kab; noPins.pinSpacingM = 0;
  CHECK(!pinCount(noPins), "pin count unknown unentered");
  CHECK(pinPositions(noPins).empty(), "no pin positions unknown");
  DropUnit turnedDrop = kab; turnedDrop.yawDeg = 90;
  auto tpins = pinPositions(turnedDrop);
  NEAR(tpins.front().z, 1.0, 1e-9, "yaw90 first pin downstage end");
  NEAR(tpins.back().z, -9.0, 1e-9, "yaw90 last pin upstage");
  NEAR(tpins.front().x, 0.0, 1e-9, "yaw90 pins on centre line");

  // -------------------------------------------------------------- kabuki mass
  CHECK(!suspendedMassKg(kab), "suspended mass unknown unentered");
  DropUnit weighedDrop = kab; weighedDrop.fabricMassKgPerM2 = 0.2;
  NEAR(*suspendedMassKg(weighedDrop), 12.0, 1e-9, "fabric mass entered");
  NEAR(*perPinLoadKg(weighedDrop), 12.0 / 21, 1e-12, "per-pin even share");
  CHECK(pinLoadStatus(weighedDrop) == PinLoadStatus::Unknown,
        "pin status unknown without capacity");
  DropUnit cappedDrop = weighedDrop; cappedDrop.pinCapacityKg = 0.6;
  CHECK(pinLoadStatus(cappedDrop) == PinLoadStatus::WithinEnteredCapacity,
        "pin within entered capacity");
  cappedDrop.pinCapacityKg = 0.5;
  CHECK(pinLoadStatus(cappedDrop) == PinLoadStatus::OverEnteredCapacity,
        "pin over entered capacity");
  DropUnit full = kab; full.fullnessFactor = 1.5;
  NEAR(full.fabricAreaM2(), 90.0, 1e-12, "fullness scales fabric area");
  DropUnit confetti = drop("Coriandoli", DropKind::ConfettiDrop);
  NEAR(confetti.fabricAreaM2(), 0.0, 1e-12, "payload kind has no fabric area");
  CHECK(!suspendedMassKg(confetti), "payload mass unknown unentered");
  confetti.payloadMassKg = 20;
  NEAR(*suspendedMassKg(confetti), 20.0, 1e-12, "payload mass entered");

  // ------------------------------------------------------------ kabuki timing
  NEAR(*fallTimeS(kab), std::sqrt(12.0 / kGravityMps2), 1e-12, "free-fall bound");
  NEAR(*impactSpeedMps(kab), std::sqrt(2 * kGravityMps2 * 6), 1e-12, "impact speed bound");
  CHECK(!fallTimeS(confetti), "confetti fall time not invented");
  CHECK(!impactSpeedMps(confetti), "confetti impact speed not invented");
  NEAR(*releaseSpreadMs(kab), 0.0, 1e-12, "simultaneous release spread 0");
  DropUnit staggered = kab; staggered.staggerMsPerPin = 10;
  NEAR(*releaseSpreadMs(staggered), 200.0, 1e-12, "stagger spread 20 gaps x 10ms");
  NEAR(*totalRevealTimeS(staggered), 0.2 + std::sqrt(12.0 / kGravityMps2), 1e-12,
       "total reveal spread+fall");
  CHECK(!totalRevealTimeS(confetti), "payload total reveal unknown");
  CHECK(!releaseSpreadMs(noPins), "spread unknown without pins");

  // ----------------------------------------------------------- kabuki landing
  CHECK(!landingAreaM2(confetti), "landing area unknown unentered");
  confetti.spreadDepthM = 4;
  NEAR(*landingAreaM2(confetti), 40.0, 1e-12, "landing area");
  NEAR(*landingDensityKgPerM2(confetti), 0.5, 1e-12, "landing density");
  CHECK(contains(explainDrop(kab), "suspended mass unknown"), "explain drop unknown");
  CHECK(contains(explainDrop(weighedDrop), kKabukiDisclaimer), "explain drop disclaimer");

  // ------------------------------------------------------- kabuki validation
  CHECK(validateDrops({cappedDrop}).size() == 1, "over-capacity only diagnostic");
  cappedDrop.pinCapacityKg = 0.6;
  CHECK(validateDrops({cappedDrop}).empty(), "clean drop no diagnostics");
  DropUnit pooling = kab; pooling.trimHeightM = 5;
  CHECK(hasCode(validateDrops({pooling}), "fabric-pools"), "pooling flagged");
  CHECK(hasCode(validateDrops({noPins}), "pin-spacing-unknown"), "pin spacing unknown");
  CHECK(hasCode(validateDrops({kab}), "fabric-mass-unknown"), "fabric mass unknown info");
  CHECK(hasCode(validateDrops({kab}), "pin-capacity-unknown"), "capacity unknown info");
  DropUnit overCap = weighedDrop; overCap.pinCapacityKg = 0.5;
  CHECK(hasCode(validateDrops({overCap}), "pin-over-capacity"), "over capacity error");
  DropUnit wideSpread = staggered; wideSpread.maxReleaseSpreadMs = 100;
  CHECK(hasCode(validateDrops({wideSpread}), "release-spread-too-wide"), "spread too wide");
  DropUnit negStagger = kab; negStagger.staggerMsPerPin = -5;
  CHECK(hasCode(validateDrops({negStagger}), "stagger-negative"), "negative stagger");
  DropUnit lowFull = kab; lowFull.fullnessFactor = 0.8;
  CHECK(hasCode(validateDrops({lowFull}), "fullness-below-one"), "fullness below one");
  DropUnit overHouse = confetti; overHouse.centerZM = -1;  // spread 4 reaches z=+1
  CHECK(hasCode(validateDrops({overHouse}), "payload-over-plaster-line"),
        "payload over plaster line");
  DropUnit nanDrop = kab; nanDrop.widthM = kNaN;
  CHECK(hasCode(validateDrops({nanDrop}), "non-finite"), "drop nan flagged");
  DropUnit zoneA = confetti; zoneA.name = "Zone A";
  DropUnit zoneB = confetti; zoneB.name = "Zone B"; zoneB.centerXM = 5;
  CHECK(hasCode(validateDrops({zoneA, zoneB}), "landing-zone-overlap"), "zones overlap");
  zoneB.centerXM = 10;  // shared edge only
  CHECK(!hasCode(validateDrops({zoneA, zoneB}), "landing-zone-overlap"),
        "shared zone edge ok");

  // ------------------------------------------------------------- kabuki book
  DropBook dbook;
  CHECK(dbook.add(cappedDrop), "drop book add");
  CHECK(dbook.add(confetti), "drop book add confetti");
  CHECK(!dbook.add(cappedDrop), "drop book rejects duplicate");
  CHECK(dbook.find("coriandoli") != nullptr, "drop book find ci");
  CHECK(dbook.search("kabuki").size() >= 1, "drop book search");
  CHECK(dbook.byKind(DropKind::ConfettiDrop).size() == 1, "drop book by kind");
  NEAR(dbook.totalFabricAreaM2(), 60.0, 1e-12, "drop book fabric total");
  NEAR(dbook.knownSuspendedMassKg(), 32.0, 1e-9, "drop book known mass");
  CHECK(dbook.unknownMassCount() == 0, "drop book mass all known");
  CHECK(dbook.knownPinCount() == 42, "drop book pins");
  std::string djson = dbook.toJson();
  DropBook dbook2;
  CHECK(dbook2.fromJson(djson, &err), "drop json roundtrip");
  NEAR(dbook2.find("Coriandoli")->payloadMassKg, 20.0, 1e-12, "drop json payload kept");
  CHECK(!dbook2.fromJson("{\"drops\":[{\"name\":\"X\",\"kind\":\"Nope\",\"widthM\":1,\"dropHeightM\":1,\"trimHeightM\":2}]}", &err),
        "drop json bad kind rejected");
  std::string dcsv = dbook.scheduleCsv();
  CHECK(dcsv.rfind(kKabukiDisclaimer, 0) == 0, "drop csv disclaimer first");
  CHECK(contains(dcsv, "WithinEnteredCapacity"), "drop csv pin status");
  CHECK(contains(dcsv, "unknown"), "drop csv confetti fall unknown");
  CHECK(dbook.remove("KABUKI FINALE"), "drop book remove ci");

  // ---------------------------------------------------------- followspot kinds
  CHECK(std::string(toString(SpotKind::BalconyRail)) == "BalconyRail", "spot kind");
  CHECK(contains(spotKindNameIt(SpotKind::FohBooth), "Cabina"), "spot kind IT");
  CHECK(spotKindFromString("Balconata") == SpotKind::BalconyRail, "balcony IT ci");
  CHECK(!spotKindFromString("banana"), "spot kind garbage");
  CHECK(suggestSpotKind("cabina regia") == SpotKind::FohBooth, "suggest booth");
  CHECK(suggestSpotKind("occhio di bue balconata") == SpotKind::BalconyRail,
        "suggest balcony wins over generic");
  CHECK(suggestSpotKind("seguipersona in truss") == SpotKind::TrussSpot, "suggest truss");
  CHECK(suggestSpotKind("palco laterale SL") == SpotKind::SideBox, "suggest side box");
  CHECK(!suggestSpotKind("mystery"), "suggest spot unknown");
  CHECK(isHouseKind(SpotKind::RearHouse) && !isHouseKind(SpotKind::StageWing),
        "house kinds");

  // ------------------------------------------------------------ followspot aim
  SpotPosition foh = spot("FOH spot 1", SpotKind::FohBooth);
  NEAR(throwDistanceM(foh), std::hypot(6.3, 23.0), 1e-12, "default throw");
  NEAR(panDeg(foh), 0.0, 1e-12, "centred pan 0");
  NEAR(tiltDeg(foh), -15.32, 0.01, "tilt down negative");
  NEAR(beamDiameterM(foh), 2 * throwDistanceM(foh) * std::tan(lumen::modules::deg2rad(5.0)),
       1e-12, "beam diameter at target");
  SpotPosition simple = spot("Simple", SpotKind::FohBooth);
  simple.position = {0, 10, 10}; simple.target = {0, 0, -10};
  NEAR(throwDistanceM(simple), std::sqrt(500.0), 1e-12, "simple throw");
  NEAR(tiltDeg(simple), -26.565, 1e-3, "simple tilt");
  SpotPosition side = spot("Side", SpotKind::SideBox);
  side.position = {0, 5, 10}; side.target = {10, 5, -10};
  NEAR(panDeg(side), 26.565, 1e-3, "pan toward stage-left positive");
  NEAR(tiltDeg(side), 0.0, 1e-12, "level tilt 0");
  CHECK(!floorPool(side), "level beam has no floor pool");
  auto pool = floorPool(simple);
  CHECK(pool.has_value(), "floor pool exists");
  NEAR(pool->center.z, -10.0, 1e-9, "pool centre at target floor point");
  NEAR(pool->center.y, 0.0, 1e-12, "pool on floor");
  NEAR(pool->distanceM, std::sqrt(500.0), 1e-9, "pool distance");
  NEAR(pool->minorM, beamDiameterM(simple), 1e-9, "pool minor = beam diameter");
  NEAR(pool->majorM, pool->minorM / std::sin(lumen::modules::deg2rad(26.565)), 0.01,
       "pool major stretched by depression");
  CHECK(pool->majorM > pool->minorM, "pool ellipse elongated");
  SpotPosition rising = simple; rising.target = {0, 12, -10};
  CHECK(!floorPool(rising), "rising beam has no floor pool");
  SpotPosition badAngle = simple; badAngle.beamAngleDeg = 0;
  NEAR(beamDiameterM(badAngle), 0.0, 1e-12, "unusable beam angle diameter 0");
  CHECK(!floorPool(badAngle), "unusable angle no pool");

  // ----------------------------------------------------------- followspot iris
  SpotPosition iris = spot("Iris", SpotKind::FohBooth);
  iris.position = {0, 0, 0}; iris.target = {0, 0, -10};
  CHECK(!requiredBeamAngleDeg(iris), "required angle unknown without desired pool");
  CHECK(irisStatus(iris) == IrisStatus::Unknown, "iris unknown unentered");
  iris.desiredPoolDiameterM = 2;
  NEAR(*requiredBeamAngleDeg(iris), 11.421, 1e-3, "required beam angle");
  CHECK(irisStatus(iris) == IrisStatus::Unknown, "iris unknown without limits");
  iris.minBeamAngleDeg = 5; iris.maxBeamAngleDeg = 15;
  CHECK(irisStatus(iris) == IrisStatus::WithinRange, "iris within range");
  iris.maxBeamAngleDeg = 10;
  CHECK(irisStatus(iris) == IrisStatus::AboveMax, "iris above max");
  iris.maxBeamAngleDeg = 20; iris.minBeamAngleDeg = 12;
  CHECK(irisStatus(iris) == IrisStatus::BelowMin, "iris below min");

  // ---------------------------------------------------------- followspot light
  CHECK(!illuminanceLux(iris), "lux unknown without candela");
  iris.enteredCandela = 10000;
  NEAR(*illuminanceLux(iris), 100.0, 1e-9, "lux = candela / throw^2");
  CHECK(!illuminanceRatio(iris), "ratio unknown without reference");
  iris.referenceLux = 50;
  NEAR(*illuminanceRatio(iris), 2.0, 1e-12, "lux ratio vs reference");

  // ---------------------------------------------------------- followspot reach
  SpotPosition reach = spot("Reach", SpotKind::FohBooth);
  reach.position = {0, 5, 10}; reach.target = {0, 5, -10};
  CHECK(reachStatus(reach, reach.target) == ReachStatus::Unknown,
        "reach unknown without limits");
  reach.panLimitDeg = 30;
  CHECK(reachStatus(reach, {10, 5, -10}) == ReachStatus::Unknown,
        "reach unknown with only pan limit entered");
  CHECK(reachStatus(reach, {30, 5, -10}) == ReachStatus::OutOfPan, "out of pan");
  reach.tiltMinDeg = -30; reach.tiltMaxDeg = 0;
  CHECK(reachStatus(reach, {10, 5, -10}) == ReachStatus::Reachable, "reachable target");
  CHECK(reachStatus(reach, {0, 15, -10}) == ReachStatus::OutOfTilt, "out of tilt");
  NEAR(panSweepDeg(reach, {-10, 5, -10}, {10, 5, -10}), 53.13, 0.01, "pan sweep");
  NEAR(*requiredPanRateDegPerS(reach, {-10, 5, -10}, {10, 5, -10}, 2.0), 26.565,
       0.01, "pan rate");
  CHECK(!requiredPanRateDegPerS(reach, {-10, 5, -10}, {10, 5, -10}, 0),
        "pan rate unknown zero duration");
  SpotPosition crossA = spot("Cross A", SpotKind::SideBox);
  crossA.position = {-10, 5, 10};
  SpotPosition crossB = spot("Cross B", SpotKind::SideBox);
  crossB.position = {10, 5, 10};
  NEAR(beamCrossAngleDeg(crossA, crossB, {0, 5, -10}), 53.13, 0.01, "cross angle");
  SpotPosition mir = mirrored(crossB);
  NEAR(mir.position.x, -10.0, 1e-12, "mirrored position");
  NEAR(panDeg(mir, {0, 5, -10}), -panDeg(crossB, {0, 5, -10}), 1e-9,
       "mirrored pan negates");
  CHECK(contains(explainSpot(foh), "lux unknown"), "explain spot unknown lux");
  CHECK(contains(explainSpot(iris), kFollowspotDisclaimer), "explain spot disclaimer");

  // ----------------------------------------------------- followspot validation
  SpotPosition clean = spot("Clean", SpotKind::FohBooth);
  clean.enteredCandela = 5000;
  CHECK(validateSpots({clean}).empty(), "clean spot no diagnostics");
  SpotPosition nanSpot = clean; nanSpot.position.x = kNaN;
  CHECK(hasCode(validateSpots({nanSpot}), "non-finite"), "spot nan flagged");
  CHECK(hasCode(validateSpots({badAngle}), "beam-angle-unusable"), "beam angle flagged");
  SpotPosition inverted = clean;
  inverted.minBeamAngleDeg = 20; inverted.maxBeamAngleDeg = 10;
  CHECK(hasCode(validateSpots({inverted}), "iris-range-inverted"), "iris inverted");
  SpotPosition widePool = iris;  // desired 2m, min 12 -> below min
  CHECK(hasCode(validateSpots({widePool}), "iris-below-min"), "iris below min diag");
  SpotPosition longThrow = clean; longThrow.maxThrowM = 10;
  CHECK(hasCode(validateSpots({longThrow}), "throw-too-long"), "throw too long");
  SpotPosition shortThrow = clean; shortThrow.minThrowM = 40;
  CHECK(hasCode(validateSpots({shortThrow}), "throw-too-short"), "throw too short");
  SpotPosition behind = clean; behind.target = {0, 2, 30};
  CHECK(hasCode(validateSpots({behind}), "target-behind-lens"), "target behind lens");
  SpotPosition onStage = clean; onStage.position = {0, 6, -2};
  CHECK(hasCode(validateSpots({onStage}), "house-spot-on-stage"), "house spot on stage");
  SpotPosition wing = spot("Wing", SpotKind::StageWing);
  wing.position = {8, 3, -2}; wing.enteredCandela = 1000;
  CHECK(!hasCode(validateSpots({wing}), "house-spot-on-stage"), "wing spot exempt");
  SpotPosition cramped = clean;
  cramped.platformWidthM = 1; cramped.platformDepthM = 1; cramped.operators = 2;
  cramped.minPlatformAreaPerOperatorM2 = 1;
  CHECK(hasCode(validateSpots({cramped}), "platform-too-small"), "platform too small");
  SpotPosition noPlatform = clean; noPlatform.minPlatformAreaPerOperatorM2 = 1;
  CHECK(hasCode(validateSpots({noPlatform}), "platform-unknown"), "platform unknown");
  CHECK(hasCode(validateSpots({foh}), "candela-unknown"), "candela unknown info");
  SpotPosition closeA = clean; closeA.name = "Close A";
  SpotPosition closeB = clean; closeB.name = "Close B"; closeB.position.x = 0.5;
  CHECK(hasCode(validateSpots({closeA, closeB}, 1.0), "spots-too-close"),
        "separation check");
  CHECK(!hasCode(validateSpots({closeA, closeB}), "spots-too-close"),
        "separation check disabled at 0");
  SpotPosition dupSpot = clean;
  CHECK(hasCode(validateSpots({clean, dupSpot}), "duplicate-name"), "spot duplicate ci");

  // ----------------------------------------------------------- followspot book
  SpotBook sbook;
  CHECK(sbook.add(clean), "spot book add");
  SpotPosition balcony = spot("Balconata", SpotKind::BalconyRail);
  balcony.operators = 2;
  CHECK(sbook.add(balcony), "spot book add balcony");
  CHECK(!sbook.add(clean), "spot book rejects duplicate");
  SpotPosition noOps = spot("No ops", SpotKind::FohBooth); noOps.operators = 0;
  CHECK(!sbook.add(noOps), "spot book rejects zero operators");
  CHECK(sbook.find("balconata") != nullptr, "spot book find ci");
  CHECK(sbook.search("balconata").size() == 1, "spot book search IT");
  CHECK(sbook.byKind(SpotKind::FohBooth).size() == 1, "spot book by kind");
  CHECK(sbook.totalOperators() == 3, "spot book operators");
  NEAR(sbook.meanThrowM(), throwDistanceM(clean), 1e-9, "spot book mean throw");
  CHECK(sbook.unknownLuxCount() == 1, "spot book unknown lux count");
  std::string sjson = sbook.toJson();
  SpotBook sbook2;
  CHECK(sbook2.fromJson(sjson, &err), "spot json roundtrip");
  NEAR(sbook2.find("Clean")->position.z, 18.0, 1e-12, "spot json position kept");
  CHECK(sbook2.find("Balconata")->operators == 2, "spot json operators kept");
  CHECK(!sbook2.fromJson("{\"spots\":[{\"name\":\"X\",\"kind\":\"Nope\"}]}", &err),
        "spot json bad kind rejected");
  std::string scsv = sbook.scheduleCsv();
  CHECK(scsv.rfind(kFollowspotDisclaimer, 0) == 0, "spot csv disclaimer first");
  CHECK(contains(scsv, "unknown"), "spot csv unknown lux printed");
  CHECK(sbook.remove("CLEAN"), "spot book remove ci");
  SpotBook emptyBook;
  NEAR(emptyBook.meanThrowM(), 0.0, 1e-12, "empty book mean throw 0");

  // ------------------------------------------------------------- perf smoke
  const auto t0 = std::chrono::steady_clock::now();
  std::vector<FlatUnit> manyFlats;
  for (int i = 0; i < 500; ++i) {
    FlatUnit f = flat("Flat " + std::to_string(i), FlatKind::SoftFlat);
    f.centerXM = (i % 25) * 3.0 - 36;
    f.centerZM = -2 - (i / 25) * 1.0;
    manyFlats.push_back(f);
  }
  auto flatDiags = validateFlats(manyFlats);
  std::vector<DropUnit> manyDrops;
  for (int i = 0; i < 200; ++i) {
    DropUnit d = drop("Drop " + std::to_string(i), DropKind::FabricDrop);
    d.centerZM = -2 - i * 0.1;
    d.spreadDepthM = 2;
    manyDrops.push_back(d);
  }
  auto dropDiags = validateDrops(manyDrops);
  std::vector<SpotPosition> manySpots;
  for (int i = 0; i < 200; ++i) {
    SpotPosition s = spot("Spot " + std::to_string(i), SpotKind::FohBooth);
    s.position.x = i * 0.5 - 50;
    manySpots.push_back(s);
  }
  auto spotDiags = validateSpots(manySpots, 1.0);
  const double secs = std::chrono::duration<double>(
                          std::chrono::steady_clock::now() - t0)
                          .count();
  std::printf("perf: 500 flats (%zu diags) + 200 drops (%zu) + 200 spots (%zu) "
              "in %.3f s\n",
              flatDiags.size(), dropDiags.size(), spotDiags.size(), secs);
  CHECK(secs < 5.0, "perf smoke under 5s");

  std::printf("stage11: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}
