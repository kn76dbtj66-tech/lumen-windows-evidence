// stage9 tests: acoustic shell, props/presets, spike marks.
// Planning-model arithmetic only — shell figures are not acoustic
// simulation, prop figures are not handling/safety assessment and mark
// figures are not egress/floor-safety assessment (see headers).
#include "lumen/stage9/stage9.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using namespace lumen::stage9;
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
static Panel panel(const std::string& name, PanelKind k, Vec3 c) {
  Panel p; p.name = name; p.kind = k; p.center = c; return p;
}
static Prop prop(const std::string& name, PropKind k) {
  Prop p; p.name = name; p.kind = k; p.homeZone = "Quinta SL"; return p;
}
static Mark mark(const std::string& name, double x, double z) {
  Mark m; m.name = name; m.xM = x; m.zM = z;
  m.target = name; m.color = "pink"; m.scene = "Act 1"; return m;
}

int main() {
  const double kNaN = std::numeric_limits<double>::quiet_NaN();

  // ------------------------------------------------------------ shell kinds
  CHECK(std::string(toString(PanelKind::Ceiling)) == "Ceiling", "kind");
  CHECK(contains(panelKindNameIt(PanelKind::Tower), "Torre"), "kind IT");
  CHECK(panelKindFromString("riflettore soffitto") == PanelKind::Ceiling,
        "ceiling IT");
  CHECK(panelKindFromString("Parete di Fondo") == PanelKind::RearWall,
        "rear IT ci");
  CHECK(!panelKindFromString("banana"), "kind garbage rejected");
  CHECK(suggestPanelKind("Torre SL 1") == PanelKind::Tower, "suggest torre");
  CHECK(suggestPanelKind("riflettore 2") == PanelKind::Ceiling, "suggest riflettore");
  CHECK(suggestPanelKind("baldacchino centrale") == PanelKind::Canopy,
        "suggest canopy");
  CHECK(suggestPanelKind("diffusore fondo") == PanelKind::Diffuser,
        "suggest diffuser beats rear");
  CHECK(!suggestPanelKind("mystery"), "suggest unknown nullopt");
  CHECK(typicalTiltBandDeg(PanelKind::Ceiling).first == 5.0, "ceiling band");
  CHECK(typicalTiltBandDeg(PanelKind::Tower).second == 15.0, "tower band");

  // ---------------------------------------------------------- shell geometry
  Panel rear = panel("Rear", PanelKind::RearWall, {0, 3, -8});
  rear.widthM = 10; rear.heightM = 6;
  NEAR(rear.areaM2(), 60.0, 1e-12, "area");
  Vec3 n = rear.normal();
  NEAR(n.x, 0, 1e-12, "normal x"); NEAR(n.y, 0, 1e-12, "normal y");
  NEAR(n.z, 1, 1e-12, "normal faces audience");
  Panel yawed = rear; yawed.yawDeg = 90;
  NEAR(yawed.normal().x, 1, 1e-12, "yaw90 normal toward SL");
  NEAR(yawed.normal().z, 0, 1e-12, "yaw90 normal z");
  Panel tilted = rear; tilted.tiltDeg = 30;
  NEAR(tilted.normal().y, -0.5, 1e-12, "tilt aims normal down");
  NEAR(tilted.normal().length(), 1, 1e-12, "normal unit");
  auto b = rear.bounds();
  CHECK(b.valid, "bounds valid");
  NEAR(b.min.x, -5, 1e-12, "bounds min x"); NEAR(b.max.y, 6, 1e-12, "bounds top");
  Panel flat = panel("Flat", PanelKind::Ceiling, {0, 8, -4});
  flat.widthM = 4; flat.heightM = 2; flat.tiltDeg = 90;
  NEAR(flat.bounds().size().z, 2.0, 1e-9, "tilt90 height lies along z");
  NEAR(flat.bounds().size().y, 0.08, 1e-9, "tilt90 thickness in y");
  CHECK(!rear.massPerAreaKgM2(), "mass/area unknown without mass");
  rear.massKg = 300;
  NEAR(*rear.massPerAreaKgM2(), 5.0, 1e-12, "mass per area");

  Vec3 src{0, 3, -4}, lis{0, 3, 10};
  auto r = reflectedDirection(rear, src);
  CHECK(r.has_value(), "reflection exists");
  NEAR(r->z, 1, 1e-12, "rear wall reflects to audience");
  NEAR(*reflectionMissDeg(rear, src, lis), 0, 1e-9, "listener on ray");
  CHECK(*reflectionMissDeg(rear, src, {5, 3, 10}) > 10, "off-axis miss");
  CHECK(!reflectedDirection(rear, {0, 3, -10}), "source behind face: none");
  CHECK(!reflectedDirection(rear, rear.center), "source at centre: none");
  CHECK(!reflectionMissDeg(rear, src, rear.center), "listener at centre: none");
  NEAR(reflectionPathM(rear, src, lis), 22.0, 1e-12, "broken path");
  NEAR(reflectionDelayMs(rear, src, lis), 8.0 / 343.0 * 1000, 1e-9, "delay ms");
  CHECK(reflectionDelayMs(rear, src, lis, 0) == 0, "no speed, no delay invented");
  CHECK(reflectionDelayMs(rear, src, lis, kNaN) == 0, "NaN speed");
  CHECK(std::string(delayClass(23)) == "early", "early class");
  CHECK(std::string(delayClass(120)) == "late", "late class");
  CHECK(std::string(delayClass(-1)) == "invalid", "negative invalid");
  CHECK(std::string(delayClass(kNaN)) == "invalid", "NaN invalid");

  // Aim solving: apply the solution, miss must vanish.
  Panel ceil = panel("Ceiling 1", PanelKind::Ceiling, {1, 8, -5});
  auto aim = aimPanelAt(ceil, {0, 1.5, -4}, {2, 1.5, 12});
  CHECK(aim.has_value(), "aim solvable");
  ceil.yawDeg = aim->yawDeg; ceil.tiltDeg = aim->tiltDeg;
  NEAR(*reflectionMissDeg(ceil, {0, 1.5, -4}, {2, 1.5, 12}), 0, 1e-6,
       "aimed panel hits listener");
  CHECK(aim->tiltDeg > 0, "ceiling aim tilts down");
  CHECK(!aimPanelAt(ceil, ceil.center, lis), "aim source at centre");
  Panel straight = panel("Straight", PanelKind::Ceiling, {0, 8, -5});
  CHECK(!aimPanelAt(straight, {0, 8, -9}, {0, 8, -1}),
        "straight-through aim degenerate");

  std::vector<Panel> shell{rear};
  NEAR(listenerCoverage(shell, src, {lis, {0, 3, 20}}), 1.0, 1e-12,
       "coverage on ray");
  NEAR(listenerCoverage(shell, src, {lis, {9, 3, 10}}, 5), 0.5, 1e-12,
       "coverage half");
  CHECK(listenerCoverage(shell, src, {}) == 0, "coverage no listeners");
  CHECK(bestPanelFor(shell, src, lis) == &shell[0], "best panel");
  CHECK(bestPanelFor(shell, {0, 3, -10}, lis) == nullptr,
        "no panel faces source");
  CHECK(contains(explainPanel(rear), "PLANNING ONLY"), "explain disclaimer");

  StoragePlan sp = storagePlan({rear, ceil}, 0.02);
  CHECK(sp.panelCount == 2, "storage count");
  NEAR(sp.footprintM2, 60.0, 1e-12, "storage footprint largest face");
  NEAR(sp.stackHeightM, 0.08 + 0.08 + 0.02, 1e-12, "stack height with gap");
  NEAR(sp.volumeM3, 60 * 0.18, 1e-9, "storage volume");
  CHECK(storagePlan({}).panelCount == 0, "storage empty");

  double util = -1;
  CHECK(shellLoadStatus(500, 1000, &util) == LoadStatus::Ok, "load ok");
  NEAR(util, 0.5, 1e-12, "utilization");
  CHECK(shellLoadStatus(1500, 1000) == LoadStatus::Over, "load over");
  CHECK(shellLoadStatus(0, 1000) == LoadStatus::Unknown, "unknown mass never Ok");
  CHECK(shellLoadStatus(500, 0) == LoadStatus::Unknown, "unknown capacity");

  Panel tower = panel("Tower SL", PanelKind::Tower, {6, 2, -5});
  tower.heightM = 4;  // base at floor
  Panel floating = panel("Tower SR", PanelKind::Tower, {-6, 4, -5});
  Panel lowCeil = panel("Ceiling low", PanelKind::Ceiling, {0, 1, -4});
  lowCeil.tiltDeg = 20;
  Panel down = panel("Downstage", PanelKind::Diffuser, {0, 3, 1});
  auto sd = validateShell({tower, floating, lowCeil, down, tower});
  CHECK(hasCode(sd, "tower-floating"), "floating tower flagged");
  CHECK(hasCode(sd, "ceiling-too-low"), "low ceiling flagged");
  CHECK(hasCode(sd, "downstage-of-plaster"), "downstage flagged");
  CHECK(hasCode(sd, "duplicate-name"), "duplicate flagged");
  CHECK(hasCode(sd, "mass-unknown"), "unknown mass info");
  CHECK(hasCode(sd, "panel-overlap"), "identical towers overlap");
  Panel badTilt = panel("Tilted tower", PanelKind::Tower, {3, 2, -6});
  badTilt.tiltDeg = 40;
  CHECK(hasCode(validateShell({badTilt}), "tilt-outside-band"), "tilt band");
  Panel nanP = tower; nanP.center.x = kNaN;
  CHECK(hasCode(validateShell({nanP}), "non-finite"), "non-finite flagged");

  ShellBook sb;
  CHECK(sb.add(rear), "shell add");
  CHECK(!sb.add(rear), "shell duplicate rejected");
  Panel noName = rear; noName.name = "";
  CHECK(!sb.add(noName), "shell empty name rejected");
  CHECK(sb.add(ceil), "shell add ceiling");
  CHECK(sb.find("REAR") != nullptr, "shell find ci");
  CHECK(sb.byKind(PanelKind::Ceiling).size() == 1, "shell by kind");
  CHECK(sb.search("soffitto").size() == 1, "shell search IT kind");
  NEAR(sb.knownMassKg(), 300, 1e-12, "known mass only");
  CHECK(sb.unknownMassCount() == 1, "unknown mass counted");
  std::string sjson = sb.toJson();
  ShellBook sb2; std::string err;
  CHECK(sb2.fromJson(sjson, &err), "shell json roundtrip");
  CHECK(sb2.panels().size() == 2, "shell json count");
  NEAR(sb2.find("Rear")->massKg, 300, 1e-12, "shell json mass");
  CHECK(!sb2.fromJson("{bad", &err) && sb2.panels().size() == 2,
        "shell bad json atomic");
  CHECK(!sb2.fromJson("{\"panels\":[{\"name\":\"X\",\"panelKind\":\"Nope\"}]}"),
        "shell unknown kind rejected");
  std::string scsv = sb.scheduleCsv();
  CHECK(scsv.rfind(kShellDisclaimer, 0) == 0, "shell csv disclaimer first");
  CHECK(contains(scsv, "unknown"), "shell csv unknown mass visible");
  CHECK(sb.remove("rear") && !sb.remove("rear"), "shell remove ci");

  // ------------------------------------------------------------- props kinds
  CHECK(std::string(toString(PropKind::Furniture)) == "Furniture", "prop kind");
  CHECK(contains(propKindNameIt(PropKind::HandProp), "Oggetto"), "prop kind IT");
  CHECK(propKindFromString("arredo") == PropKind::Furniture, "arredo IT");
  CHECK(propKindFromString("Materiale di Consumo") == PropKind::Consumable,
        "consumo IT ci");
  CHECK(!propKindFromString("banana"), "prop kind garbage");
  CHECK(suggestPropKind("Tavolo ovale") == PropKind::Furniture, "suggest tavolo");
  CHECK(suggestPropKind("lettera sigillata") == PropKind::Document,
        "suggest lettera");
  CHECK(suggestPropKind("calice vino") == PropKind::FoodDrink, "suggest calice");
  CHECK(suggestPropKind("bottiglia a rottura") == PropKind::Breakaway,
        "suggest rottura");
  CHECK(!suggestPropKind("mystery"), "suggest prop unknown");
  CHECK(isConsumableKind(PropKind::Breakaway), "breakaway consumable");
  CHECK(!isConsumableKind(PropKind::Furniture), "furniture not consumable");

  Prop table = prop("Tavolo", PropKind::Furniture);
  table.widthM = 2; table.depthM = 1; table.heightM = 0.75;
  table.massKgEach = 45;
  table.presets = {{"Act 1", 0, -3, 350, "Centro"}, {"Act 2", 3, -7, 10, "SL"}};
  NEAR(table.footprintM2(), 2.0, 1e-12, "footprint");
  NEAR(*table.totalMassKg(), 45, 1e-12, "total mass");
  CHECK(table.presetFor("act 2") != nullptr, "preset ci");
  CHECK(table.presetFor("Act 3") == nullptr, "preset missing");
  auto tb = table.boundsAt(table.presets[0]);
  CHECK(tb.valid && tb.max.y == 0.75, "bounds height");
  Prop spun = table; spun.presets = {{"A", 0, 0, 90, ""}};
  NEAR(spun.boundsAt(spun.presets[0]).size().x, 1.0, 1e-9,
       "yaw90 swaps footprint x");
  NEAR(spun.boundsAt(spun.presets[0]).size().z, 2.0, 1e-9,
       "yaw90 swaps footprint z");
  CHECK(*crewForCarry(table) == 3, "crew ceil 45/20");
  Prop light = prop("Sedia", PropKind::Furniture); light.massKgEach = 5;
  CHECK(*crewForCarry(light) == 1, "crew min 1");
  Prop unknown = prop("Armadio", PropKind::Furniture);
  CHECK(!crewForCarry(unknown), "unknown mass: crew unknown, never 1");
  CHECK(!crewForCarry(table, 0), "bad kg/person");
  NEAR(storageAreaM2(table, 1.3), 2.6, 1e-12, "storage with clearance");
  NEAR(storageAreaM2(table, 0.5), 2.0, 1e-12, "clearance never compresses");
  Prop candles = prop("Candele", PropKind::Consumable);
  candles.stockUnits = 23; candles.unitsPerShow = 4;
  CHECK(*showsOfStock(candles) == 5, "shows floor 23/4");
  CHECK(!needsReorder(candles), "stock healthy");
  candles.stockUnits = 8;
  CHECK(needsReorder(candles), "reorder at 2 shows");
  Prop noStock = prop("Vino", PropKind::FoodDrink);
  CHECK(!showsOfStock(noStock), "stock unknown without figures");
  CHECK(!needsReorder(noStock), "unknown stock is not reorder check");
  CHECK(contains(explainProp(table), "PLANNING ONLY"), "prop explain disclaimer");
  CHECK(contains(explainProp(unknown), "mass unknown"), "prop explain unknown");

  // Scene change: table moves 3-4-5, chair appears, letter disappears,
  // rug stays, offstage prop omitted.
  Prop chair = prop("Sedia2", PropKind::Furniture);
  chair.massKgEach = 5; chair.presets = {{"Act 2", 1, -3, 0, ""}};
  Prop letter = prop("Lettera", PropKind::Document);
  letter.massKgEach = 0.1; letter.presets = {{"Act 1", 0, -3, 0, ""}};
  Prop rug = prop("Tappeto", PropKind::SetDressing);
  rug.massKgEach = 10;
  rug.presets = {{"Act 1", -2, -4, 0, ""}, {"Act 2", -2, -4, 0, ""}};
  Prop off = prop("Baule", PropKind::Furniture);
  auto moves = sceneChange({table, chair, letter, rug, off}, "Act 1", "Act 2");
  CHECK(moves.size() == 4, "offstage prop omitted");
  auto totals = sceneChangeTotals(moves);
  CHECK(totals.moves == 1 && totals.appears == 1 && totals.disappears == 1 &&
        totals.stays == 1, "move kind counts");
  NEAR(totals.travelM, 5.0, 1e-12, "travel 3-4-5");
  const SceneMove* tm = nullptr;
  for (auto& m : moves) if (m.prop == "Tavolo") tm = &m;
  CHECK(tm && tm->kind == MoveKind::Moves, "table moves");
  NEAR(tm->yawChangeDeg, 20.0, 1e-12, "yaw delta wraps 350->10");
  NEAR(*tm->crewMinutes, 3 * (5 / 0.8 + 20) / 60.0, 1e-12, "crew minutes");
  CHECK(totals.unknownCrewMoves == 0, "all crew known");
  Prop heavyUnknown = unknown;
  heavyUnknown.presets = {{"Act 1", 0, -5, 0, ""}, {"Act 2", 2, -5, 0, ""}};
  auto m2 = sceneChange({heavyUnknown}, "Act 1", "Act 2");
  CHECK(m2.size() == 1 && !m2[0].crewMinutes, "unknown mass crew-minutes absent");
  CHECK(sceneChangeTotals(m2).unknownCrewMoves == 1, "unknown crew counted");

  Prop overlapA = prop("Divano", PropKind::Furniture);
  overlapA.widthM = 2; overlapA.depthM = 1; overlapA.massKgEach = 40;
  overlapA.presets = {{"Act 1", 0, -3, 0, ""}};
  Prop overlapB = prop("Panca", PropKind::Furniture);
  overlapB.widthM = 2; overlapB.depthM = 1; overlapB.massKgEach = 20;
  overlapB.presets = {{"Act 1", 0.5, -3, 0, ""}};
  auto pd = validateProps({overlapA, overlapB, noStock, off});
  CHECK(hasCode(pd, "preset-overlap"), "preset overlap flagged");
  CHECK(hasCode(pd, "stock-figures-missing"), "stock missing flagged");
  CHECK(hasCode(pd, "no-presets"), "no presets info");
  Prop dupScene = table;
  dupScene.presets.push_back({"act 1", 1, -1, 0, ""});
  CHECK(hasCode(validateProps({dupScene}), "duplicate-preset-scene"),
        "duplicate preset scene");
  CHECK(hasCode(validateProps({unknown}), "mass-unknown"),
        "furniture unknown mass warning");

  PropsBook pb;
  CHECK(pb.add(table), "props add");
  CHECK(!pb.add(table), "props duplicate rejected");
  CHECK(!pb.add(dupScene), "props dup scene rejected");
  CHECK(pb.add(candles), "props add candles");
  CHECK(pb.scenes().size() == 2, "scenes distinct");
  CHECK(pb.inScene("act 1").size() == 1, "in scene ci");
  CHECK(pb.search("arredo").size() == 1, "props search IT");
  NEAR(pb.knownMassKg(), 45, 1e-12, "props known mass");
  CHECK(pb.unknownMassCount() == 1, "props unknown counted");
  std::string pjson = pb.toJson();
  PropsBook pb2; CHECK(pb2.fromJson(pjson, &err), "props json roundtrip");
  CHECK(pb2.find("Tavolo")->presets.size() == 2, "props json presets");
  CHECK(pb2.find("Candele")->stockUnits == 8, "props json stock");
  CHECK(!pb2.fromJson("{\"props\":[{\"name\":\"X\",\"propKind\":\"Nope\"}]}"),
        "props unknown kind rejected");
  CHECK(pb.scheduleCsv().rfind(kPropsDisclaimer, 0) == 0,
        "props csv disclaimer first");
  std::string preset = pb.presetCsv("Act 2");
  CHECK(contains(preset, "Tavolo") && !contains(preset, "Candele"),
        "preset sheet only scene props");
  CHECK(pb.remove("TAVOLO") && !pb.remove("Tavolo"), "props remove ci");

  // ------------------------------------------------------------- marks kinds
  CHECK(std::string(toString(MarkShape::Cross)) == "Cross", "mark shape");
  CHECK(contains(markShapeNameIt(MarkShape::Corner), "Angolo"), "mark IT");
  CHECK(markShapeFromString("croce") == MarkShape::Cross, "croce IT");
  CHECK(markShapeFromString("Segno a T") == MarkShape::TMark, "T IT ci");
  CHECK(!markShapeFromString("banana"), "mark garbage");
  CHECK(suggestMarkShape("croce Amleto") == MarkShape::Cross, "suggest croce");
  CHECK(suggestMarkShape("angolo tavolo") == MarkShape::Corner, "suggest angolo");
  CHECK(suggestMarkShape("linea centrale") == MarkShape::Line, "suggest linea");
  CHECK(suggestMarkShape("freccia uscita") == MarkShape::Arrow, "suggest freccia");
  CHECK(!suggestMarkShape("mystery"), "suggest mark unknown");

  Mark cross = mark("Amleto", 2.5, -3);
  cross.sizeM = 0.15;
  NEAR(cross.tapeLengthM(), 0.30, 1e-12, "cross tape 2 arms");
  Mark dot = mark("Punto", 0, -2); dot.shape = MarkShape::Dot; dot.sizeM = 0.1;
  NEAR(dot.tapeLengthM(), 3.14159265 * 0.1, 1e-8, "dot circumference");
  Mark line = mark("Centrale", 0, -5); line.shape = MarkShape::Line;
  line.lengthM = 8; line.sizeM = 0.15;
  NEAR(line.tapeLengthM(), 8.0, 1e-12, "line tape length");
  line.lengthM = 0;
  NEAR(line.tapeLengthM(), 0.15, 1e-12, "line falls back to size");
  Mark bad = mark("Bad", 0, -1); bad.sizeM = 0;
  CHECK(bad.tapeLengthM() == 0, "bad size no tape");
  CHECK(tapeRollsNeeded(30, 25) == 2, "rolls ceil with waste");
  CHECK(tapeRollsNeeded(0, 25) == 0, "rolls none");
  CHECK(tapeRollsNeeded(10, 0) == 0, "rolls bad roll length");
  Mark blue = mark("Ofelia", -2, -3); blue.color = "blue";
  Mark pink2 = mark("Laerte", 3, -4); pink2.color = "PINK";
  auto byColor = tapeByColor({cross, blue, pink2});
  CHECK(byColor.size() == 2, "tape colours ci-grouped");
  NEAR(byColor["pink"], 0.60, 1e-12, "pink tape total");

  CHECK(gridRef(0, -3) == "G4", "grid centre");
  CHECK(gridRef(-6, 0) == "A1", "grid SR plaster corner");
  CHECK(gridRef(5.9, -0.5) == "L1", "grid SL downstage");
  CHECK(gridRef(20, -3) == "AA4", "grid past Z");
  CHECK(gridRef(0, 0.5) == "G0", "grid downstage row 0, not clamped");
  CHECK(gridRef(0, -3, 0) == "", "grid bad spacing empty");
  CHECK(contains(describePosition(2.5, -3), "SL of centre"), "describe SL");
  CHECK(contains(describePosition(-2.5, -3), "SR of centre"), "describe SR");
  CHECK(contains(describePosition(0, 0), "centre line"), "describe centre");
  CHECK(contains(describePosition(0, 1), "downstage"), "describe downstage");
  CHECK(contains(describePosition(2.5, -3, true), "sinistra palco"),
        "describe IT");
  CHECK(describePosition(kNaN, 0).empty(), "describe NaN empty");
  CHECK(contains(explainMark(cross), "PLANNING ONLY"), "mark explain disclaimer");

  Mark mir = mirrored(cross);
  NEAR(mir.xM, -2.5, 1e-12, "mirror x");
  Mark yawedMark = cross; yawedMark.yawDeg = 30;
  NEAR(mirrored(yawedMark).yawDeg, -30, 1e-12, "mirror yaw");
  NEAR(offset(cross, 1, -1).zM, -4, 1e-12, "offset z");
  Mark rot = rotatedAbout(mark("R", 1, 0), 0, 0, 90);
  NEAR(rot.xM, 0, 1e-12, "rotate x"); NEAR(rot.zM, -1, 1e-12, "rotate to upstage");
  NEAR(rot.yawDeg, 90, 1e-12, "rotate yaw");
  NEAR(markDistanceM(mark("A", 0, 0), mark("B", 3, -4)), 5, 1e-12, "distance");

  Mark close1 = mark("M1", 0, -3); close1.target = "Actor A";
  Mark close2 = mark("M2", 0.05, -3); close2.target = "Actor B";
  close2.color = "blue";
  Mark sameTarget = mark("M3", 2, -3); sameTarget.target = "Actor A";
  sameTarget.color = "green";
  Mark offstage = mark("M4", 9, -3);
  Mark noTarget = mark("M5", -3, -3); noTarget.target = ""; noTarget.color = "";
  auto md = validateMarks({close1, close2, sameTarget, offstage, noTarget});
  CHECK(hasCode(md, "marks-too-close"), "too close flagged");
  CHECK(hasCode(md, "duplicate-target-scene"), "dup target flagged");
  CHECK(hasCode(md, "offstage"), "offstage flagged");
  CHECK(hasCode(md, "no-target"), "no target info");
  CHECK(hasCode(md, "no-colour"), "no colour info");
  Mark otherScene = close2; otherScene.scene = "Act 2"; otherScene.name = "M2b";
  CHECK(!hasCode(validateMarks({close1, otherScene}), "marks-too-close"),
        "different scenes may coincide");
  Mark allScenes = close2; allScenes.scene = ""; allScenes.name = "M2c";
  CHECK(hasCode(validateMarks({close1, allScenes}), "marks-too-close"),
        "all-scene mark conflicts everywhere");

  MarksBook mb;
  CHECK(mb.add(cross), "marks add");
  CHECK(!mb.add(cross), "marks duplicate name+scene rejected");
  Mark cross2 = cross; cross2.scene = "Act 2";
  CHECK(mb.add(cross2), "same name other scene ok");
  blue.glow = true;
  CHECK(mb.add(blue), "marks add blue");
  CHECK(mb.find("amleto", "act 2") != nullptr, "marks find scene ci");
  CHECK(mb.inScene("Act 1").size() == 2, "inScene excludes Act 2");
  CHECK(mb.byColor("PINK").size() == 2, "by colour ci");
  CHECK(mb.glowCount() == 1, "glow count");
  NEAR(mb.totalTapeM(), 0.90, 1e-12, "total tape");
  std::string mjson = mb.toJson();
  MarksBook mb2; CHECK(mb2.fromJson(mjson, &err), "marks json roundtrip");
  CHECK(mb2.marks().size() == 3, "marks json count");
  CHECK(mb2.find("Ofelia")->glow, "marks json glow");
  CHECK(!mb2.fromJson("{\"marks\":[{\"name\":\"X\",\"shape\":\"Nope\"}]}"),
        "marks unknown shape rejected");
  std::string plot = mb.spikePlotCsv();
  CHECK(plot.rfind(kMarksDisclaimer, 0) == 0, "spike plot disclaimer first");
  CHECK(contains(plot, "G4") || contains(plot, "I4"), "spike plot grid ref");
  CHECK(mb.remove("AMLETO") && mb.marks().size() == 1,
        "remove takes every scene");

  // ------------------------------------------------------------ perf smoke
  auto t0 = std::chrono::steady_clock::now();
  std::vector<Panel> manyPanels;
  for (int i = 0; i < 100; ++i)
    manyPanels.push_back(panel("P" + std::to_string(i), PanelKind::Tower,
                               {double(i % 20) - 10, 3.0, -5.0 - (i / 20)}));
  std::vector<Vec3> listeners;
  for (int i = 0; i < 250; ++i) listeners.push_back({double(i % 25) - 12, 1.5, 10});
  double cov = listenerCoverage(manyPanels, src, listeners, 5);
  CHECK(cov >= 0 && cov <= 1, "coverage perf result sane");
  std::vector<Mark> manyMarks;
  for (int i = 0; i < 600; ++i)
    manyMarks.push_back(mark("K" + std::to_string(i), (i % 40) * 0.3 - 6,
                             -(i / 40) * 0.3));
  auto manyDiag = validateMarks(manyMarks);
  (void)manyDiag;
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count();
  std::printf("perf smoke: %lld ms (100 panels x 250 listeners, "
              "600-mark validation)\n", (long long)ms);
  CHECK(ms < 5000, "perf smoke under 5 s");

  std::printf("stage9: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}
