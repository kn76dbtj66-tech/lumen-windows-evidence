// stage4 tests: fixture placement, rigging loads model, focus points,
// plot annotations. No deps. Rigging checks verify the planning model's
// arithmetic only - it is NOT a structural certification (see rigging.hpp).
#include "lumen/stage4/stage4.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::stage4;
static int checks = 0, fails = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++fails; \
  std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
#define NEAR(a, b, tol, msg) CHECK(std::abs((a) - (b)) <= (tol), msg)
static bool contains(const std::string& s, const std::string& w) {
  return s.find(w) != std::string::npos;
}
static PlacedFixture tmplFixture() {
  PlacedFixture f;
  f.model = "Generic Spot";
  f.massKg = 15; f.powerW = 300; f.footprint = 16;
  f.hangDropM = 0.5;
  return f;
}

int main() {
  // ---------------------------------------------------------- placement
  CHECK(hangKindFromString("americana") == HangKind::Truss, "IT hang kind alias");
  CHECK(mountKindFromString("morsetto") == MountKind::Clamp, "IT mount alias");
  NEAR(aimYawDeg({0, 0, 0}, {0, 0, 5}), 0, 1e-9, "yaw facing audience = 0");
  NEAR(aimYawDeg({0, 0, 0}, {5, 0, 0}), 90, 1e-9, "yaw facing +X = 90");
  NEAR(aimYawDeg({0, 0, 5}, {0, 0, 0}), 180, 1e-9, "yaw facing upstage = 180");
  NEAR(wrapDeg180(270), -90, 1e-9, "wrap 270");
  NEAR(wrapDeg180(-180), 180, 1e-9, "wrap -180 -> 180");

  PlacementBook book;
  HangPosition lx1;
  lx1.name = "LX1"; lx1.kind = HangKind::Truss;
  lx1.start = {-6, 7, -2}; lx1.end = {6, 7, -2};
  CHECK(book.addHang(lx1), "add hang");
  CHECK(!book.addHang(lx1), "duplicate hang name rejected");
  HangPosition bad; bad.name = "X"; bad.start = bad.end = {0, 0, 0};
  CHECK(!book.addHang(bad), "degenerate truss hang rejected");
  const HangPosition* h = book.hangByName("lx1");
  CHECK(h != nullptr, "hang lookup ci");
  NEAR(h->lengthM(), 12, 1e-9, "hang length");
  NEAR(h->pointAt(0.5).x, 0, 1e-9, "hang midpoint");
  NEAR(h->pointAt(2).x, 6, 1e-9, "hang t clamped");
  double dist = 0;
  NEAR(h->closestT({0, 5, -2}, &dist), 0.5, 1e-9, "closest t");
  NEAR(dist, 2, 1e-9, "closest distance");

  auto row = book.hangRow(h->id, tmplFixture(), 6, 1.0);
  CHECK(row.size() == 6, "hangRow count");
  NEAR(book.fixture(row.front())->position.x, -5, 1e-9, "hangRow first inset");
  NEAR(book.fixture(row.back())->position.x, 5, 1e-9, "hangRow last inset");
  NEAR(book.fixture(row[1])->position.x, -3, 1e-9, "hangRow spacing 2 m");
  CHECK(book.fixture(row[0])->label == "LX1-01", "auto label from hang name");
  CHECK(book.fixture(row[5])->unitNumber == 6, "auto unit numbers");
  NEAR(book.fixture(row[0])->lensPosition().y, 6.5, 1e-9, "lens below hang line");

  auto spaced = book.hangSpaced(h->id, tmplFixture(), 10, 2.0, 0.5);
  CHECK(spaced.size() == 6, "hangSpaced stops at truss end");
  for (auto id : spaced) book.removeFixture(id);

  // Slide + distribute + snap along hang.
  CHECK(book.slideAlongHang(row[0], 0.5), "slide along hang");
  NEAR(book.fixture(row[0])->position.x, 0, 1e-9, "slide position sync");
  CHECK(book.distributeOnHang(h->id, 1.0) == 6, "distribute count");
  // Distribution keeps current order along the truss (row[0] slid to centre,
  // so it stays central); the position set is evenly spaced again.
  NEAR(book.onHang(h->id).front()->position.x, -5, 1e-9, "distribute first position");
  NEAR(book.onHang(h->id).back()->position.x, 5, 1e-9, "distribute last position");
  book.slideAlongHang(row[0], 0.13); // 1.56 m from start
  CHECK(book.snap({row[0]}, 0.5) == 1, "snap hung fixture");
  NEAR(book.fixture(row[0])->hangT * 12, 1.5, 1e-9, "snap to 0.5 m grid along truss");
  book.distributeOnHang(h->id, 1.0);

  // Locked fixtures are skipped by batch tools.
  book.fixture(row[0])->locked = true;
  CHECK(book.nudge(row, {0.5, 0, 0}) == 5, "nudge skips locked");
  NEAR(book.fixture(row[0])->position.x, -3, 1e-9, "locked fixture unmoved");
  CHECK(book.nudge({row[0]}, {0.5, 0, 0}, true) == 1, "nudge includeLocked");
  book.fixture(row[0])->locked = false;
  book.distributeOnHang(h->id, 1.0);

  // Perpendicular nudge detaches; duplicate clears patch by default.
  book.fixture(row[0])->universe = 1; book.fixture(row[0])->address = 1;
  auto copies = book.duplicate({row[0]}, {0, 0, 3});
  CHECK(copies.size() == 1, "duplicate count");
  CHECK(book.fixture(copies[0])->hangPositionId == 0, "perp duplicate detaches");
  CHECK(!book.fixture(copies[0])->patched(), "duplicate clears patch");
  NEAR(book.fixture(copies[0])->position.z, 1, 1e-9, "duplicate offset applied");
  auto copies2 = book.duplicate({row[0]}, {1, 0, 0}, true);
  CHECK(book.fixture(copies2[0])->hangPositionId == h->id, "along-truss duplicate stays hung");
  CHECK(book.fixture(copies2[0])->patched(), "duplicate keepPatch");
  book.removeFixture(copies[0]); book.removeFixture(copies2[0]);

  // Mirror, aim, rotate, align, arrays.
  std::uint64_t leftId = book.onHang(h->id).front()->id;
  book.fixture(leftId)->yawDeg = 30;
  CHECK(book.mirrorX({leftId}) == 1, "mirror count");
  NEAR(book.fixture(leftId)->position.x, 5, 1e-9, "mirror x");
  NEAR(book.fixture(leftId)->yawDeg, -30, 1e-9, "mirror yaw");
  // Mirrored point lands on the same hang line, so it stays hung at t=11/12.
  CHECK(book.fixture(leftId)->hangPositionId == h->id, "mirror on hang line stays hung");
  NEAR(book.fixture(leftId)->hangT, 11.0 / 12, 1e-9, "mirror hangT reprojected");
  book.moveFixtureTo(row[0], {-5, 7, -2});
  CHECK(book.aimAt({row[0]}, {0, 1.6, 0}) == 1, "aim count");
  CHECK(book.fixture(row[0])->tiltDeg < 0, "aim tilt down");
  CHECK(book.rotateYaw({row[0]}, 15) == 1, "rotate count");

  PlacementBook free;
  auto lin = free.arrayLinear(tmplFixture(), {0, 3, 0}, {1, 0, 0}, 4);
  CHECK(lin.size() == 4, "arrayLinear count");
  NEAR(free.fixture(lin[3])->position.x, 3, 1e-9, "arrayLinear step");
  auto arc = free.arrayArc(tmplFixture(), {0, 3, 0}, 5, -90, 90, 3, true);
  CHECK(arc.size() == 3, "arrayArc count");
  NEAR(free.fixture(arc[1])->position.z, 5, 1e-9, "arrayArc centre point");
  NEAR(free.fixture(arc[1])->yawDeg, 180, 1e-9, "arrayArc faces centre");
  auto grid = free.arrayGrid(tmplFixture(), {10, 0, 10}, 3, 2, 1, 2);
  CHECK(grid.size() == 6, "arrayGrid count");
  free.fixture(lin[1])->position.y = 5;
  CHECK(free.align(lin, 1, PlacementBook::AlignMode::Max) == 4, "align count");
  NEAR(free.fixture(lin[0])->position.y, 5, 1e-9, "align to max y");
  CHECK(free.nearest({3.1, 5, 0}, 1.0) == free.fixture(lin[3]), "nearest fixture");
  CHECK(free.nearest({100, 0, 0}, 1.0) == nullptr, "nearest beyond range");

  // Renumber + auto-patch with universe roll.
  CHECK(book.renumber(row, 101, PlacementBook::NumberOrder::HangOrder, "LX1") == 6,
        "renumber count");
  CHECK(book.fixture(row[0])->unitNumber == 101, "renumber start");
  CHECK(book.fixture(row[5])->label == "LX1-106", "renumber label");
  CHECK(book.autoPatch(row, 1, 497) == 6, "autoPatch count");
  CHECK(book.fixture(row[0])->address == 497, "autoPatch first address");
  CHECK(book.fixture(row[1])->universe == 2 && book.fixture(row[1])->address == 1,
        "autoPatch rolls universe when footprint overflows");
  CHECK(book.fixture(row[2])->address == 17, "autoPatch steps by footprint");

  // Validation diagnostics.
  {
    PlacementBook vb;
    HangPosition hh; hh.name = "LX"; hh.start = {-3, 6, 0}; hh.end = {3, 6, 0};
    vb.addHang(hh);
    auto ids = vb.hangRow(vb.hangByName("LX")->id, tmplFixture(), 2, 2.9);
    vb.fixture(ids[0])->unitNumber = 7;
    vb.fixture(ids[1])->unitNumber = 7;               // duplicate unit
    vb.fixture(ids[0])->universe = 1; vb.fixture(ids[0])->address = 1;
    vb.fixture(ids[1])->universe = 1; vb.fixture(ids[1])->address = 8; // overlap (fp 16)
    vb.fixture(ids[1])->massKg = 0;                   // unknown mass
    auto rep = vb.validate();
    CHECK(rep.hasErrors(), "validation finds errors");
    bool dupUnit = false, overlap = false, unknownMass = false;
    for (auto& d : rep.diagnostics) {
      if (d.code == "duplicate-unit") dupUnit = true;
      if (d.code == "dmx-overlap") overlap = true;
      if (d.code == "unknown-mass") unknownMass = true;
    }
    CHECK(dupUnit && overlap && unknownMass, "validation diagnostic codes");
    CHECK(rep.patchedCount == 2 && rep.unpatchedCount == 0, "validation patch counts");
    Aabb venue; venue.expand(Vec3{-10, 0, -10}); venue.expand(Vec3{10, 4, 10});
    auto rep2 = vb.validate(&venue);
    bool outside = false;
    for (auto& d : rep2.diagnostics) if (d.code == "outside-venue") outside = true;
    CHECK(outside, "outside-venue diagnostic");
    // Collision: two fixtures at the same spot.
    PlacedFixture a = tmplFixture(); a.position = {0, 3, 0};
    PlacedFixture b = tmplFixture(); b.position = {0.05, 3, 0};
    vb.addFixture(a); vb.addFixture(b);
    bool collision = false;
    for (auto& d : vb.validate().diagnostics)
      if (d.code == "collision") collision = true;
    CHECK(collision, "collision diagnostic");
  }
  // Filter + totals + CSV/JSON round-trip.
  CHECK(book.filter({.text = "lx1"}).size() == 6, "filter by label text");
  CHECK(book.filter(PlacementFilter{.text = "", .onlyUnpatched = true}).empty(), "filter unpatched after patch");
  NEAR(book.totalMassKg(), 90, 1e-9, "total mass");
  NEAR(book.totalPowerW(), 1800, 1e-9, "total power");
  CHECK(contains(book.toCsv(), "hang_position,label"), "placement CSV header");
  CHECK(contains(book.toCsv(), "LX1-101"), "placement CSV row");
  {
    std::string json = book.toJson();
    PlacementBook back;
    std::string err;
    CHECK(back.fromJson(json, &err), "placement JSON load");
    CHECK(back.fixtures().size() == 6 && back.hangs().size() == 1, "JSON round-trip counts");
    CHECK(back.fixture(row[0])->label == "LX1-101", "JSON round-trip label");
    NEAR(back.fixture(row[0])->position.x, -5, 1e-9, "JSON round-trip position");
    CHECK(!back.fromJson("{\"schema\":\"nope\"}", &err), "JSON bad schema rejected");
    CHECK(back.fixtures().size() == 6, "failed load leaves book intact");
    CHECK(!back.fromJson("{broken", &err), "JSON garbage rejected");
  }
  // Removing a hang detaches fixtures (keeps positions).
  {
    PlacementBook b2;
    HangPosition hh; hh.name = "P"; hh.kind = HangKind::Pipe;
    hh.start = {0, 5, 0}; hh.end = {4, 5, 0};
    b2.addHang(hh);
    auto ids = b2.hangRow(b2.hangByName("P")->id, tmplFixture(), 2, 0.5);
    CHECK(b2.removeHang(b2.hangs()[0].id), "remove hang");
    CHECK(b2.fixture(ids[0])->hangPositionId == 0, "fixtures detached on hang removal");
    NEAR(b2.fixture(ids[0])->position.x, 0.5, 1e-9, "detached position kept");
  }

  // ------------------------------------------------------------ rigging
  {
    RigSpan span;
    span.name = "LX1 10m"; span.start = {-5, 7, 0}; span.end = {5, 7, 0};
    span.supports = {{"Motor A", 0, 500, 80}, {"Motor B", 10, 500, 80}};
    span.pointLoads = {{1, "centre", 0, 5, 100, 1.0}};
    auto rep = analyzeSpan(span);
    NEAR(rep.totalSuspendedKg, 100, 1e-9, "rig total point load");
    NEAR(rep.reactions[0].reactionKg, 50, 1e-9, "rig reaction A centre load");
    NEAR(rep.reactions[1].reactionKg, 50, 1e-9, "rig reaction B centre load");
    NEAR(rep.reactions[0].totalAtPointKg, 130, 1e-9, "rig total at point incl motor");
    NEAR(rep.maxMomentKgM, 250, 1e-6, "rig max moment PL/4");
    NEAR(rep.maxMomentAtM, 5, 1e-6, "rig max moment at centre");
    NEAR(rep.centerOfGravityM, 5, 1e-9, "rig CG centre");
    CHECK(rep.staticallyDeterminate, "two supports = determinate");
    CHECK(rep.status == LoadStatus::Unknown, "no UDL/point rating -> Unknown, never Ok");
    CHECK(contains(rep.disclaimer, "NOT a structural"), "report carries disclaimer");

    span.ratedUdlKgPerM = 50; span.ratedPointKg = 150;
    rep = analyzeSpan(span);
    CHECK(rep.status == LoadStatus::WithinRatings, "all ratings entered + low load");
    NEAR(rep.udlUtilization01, 0.2, 1e-9, "UDL utilization equiv");
    NEAR(rep.pointUtilization01, 100.0 / 150, 1e-9, "point utilization");
    rep = analyzeSpan(span, 2.0); // design factor doubles everything
    NEAR(rep.totalSuspendedKg, 200, 1e-9, "design factor scales loads");
    CHECK(rep.status == LoadStatus::OverRatings, "design factor can push over ratings");
  }
  {
    // UDL self-weight: w=10 kg/m, L=10 -> R=50, Mmax=wL^2/8=125.
    RigSpan span;
    span.name = "UDL"; span.lengthM = 10; span.selfMassPerMKg = 10;
    span.supports = {{"A", 0, 1000, 0}, {"B", 10, 1000, 0}};
    auto rep = analyzeSpan(span);
    NEAR(rep.trussSelfKg, 100, 1e-9, "truss self mass");
    NEAR(rep.reactions[0].reactionKg, 50, 1e-9, "UDL reaction");
    NEAR(rep.maxMomentKgM, 125, 1e-6, "UDL max moment wL2/8");
    NEAR(momentAtKgM(span, 5), 125, 1e-9, "momentAt centre");
    NEAR(shearAtKg(span, 0.001), 49.99, 0.01, "shear near support");
    NEAR(shearAtKg(span, 5), 0, 1e-9, "shear zero at centre");
    auto diagram = loadDiagram(span, 11);
    CHECK(diagram.size() == 11, "diagram samples");
    NEAR(diagram[5].momentKgM, 125, 1e-9, "diagram centre moment");
    NEAR(diagram[0].momentKgM, 0, 1e-9, "diagram end moment zero");
  }
  {
    // Asymmetric + overhang uplift.
    RigSpan span;
    span.name = "Asym"; span.lengthM = 10;
    span.supports = {{"A", 0, 0, 0}, {"B", 10, 0, 0}};
    span.pointLoads = {{1, "p", 0, 2.5, 60, 1.0}};
    auto rep = analyzeSpan(span);
    NEAR(rep.reactions[1].reactionKg, 15, 1e-9, "asym reaction B");
    NEAR(rep.reactions[0].reactionKg, 45, 1e-9, "asym reaction A");
    span.supports = {{"A", 2, 500, 0}, {"B", 8, 500, 0}};
    span.pointLoads = {{1, "tip", 0, 10, 100, 1.0}};
    span.ratedUdlKgPerM = 100; span.ratedPointKg = 200;
    rep = analyzeSpan(span);
    NEAR(rep.reactions[1].reactionKg, 400.0 / 3, 1e-9, "overhang reaction B");
    CHECK(rep.reactions[0].uplift, "overhang uplift flagged");
    CHECK(rep.status == LoadStatus::OverRatings, "uplift is OverRatings status");
  }
  {
    // >2 supports: tributary estimate, flagged indeterminate.
    RigSpan span;
    span.name = "Three motors"; span.lengthM = 12; span.selfMassPerMKg = 5;
    span.supports = {{"A", 0, 500, 0}, {"B", 6, 500, 0}, {"C", 12, 500, 0}};
    auto rep = analyzeSpan(span);
    CHECK(!rep.staticallyDeterminate, "3 supports indeterminate");
    NEAR(rep.reactions[0].reactionKg, 15, 1e-9, "tributary end reaction");
    NEAR(rep.reactions[1].reactionKg, 30, 1e-9, "tributary middle reaction");
    double sum = 0; for (auto& r : rep.reactions) sum += r.reactionKg;
    NEAR(sum, rep.totalSuspendedKg, 1e-9, "reactions sum to total");
    bool warned = false;
    for (auto& w : rep.warnings) if (contains(w, "indeterminate")) warned = true;
    CHECK(warned, "indeterminate warning present");
    // No supports / unknown mass warnings.
    RigSpan bare; bare.name = "Bare"; bare.lengthM = 6;
    bare.pointLoads = {{1, "mystery", 0, 3, 0, 1.0}};
    auto rep2 = analyzeSpan(bare);
    CHECK(rep2.status == LoadStatus::Unknown, "no supports -> Unknown");
    bool unknownMass = false;
    for (auto& w : rep2.warnings) if (contains(w, "unknown mass")) unknownMass = true;
    CHECK(unknownMass, "unknown mass warning");
  }
  {
    // Bridle geometry.
    auto sym = analyzeSymmetricBridle(100, std::sqrt(2.0), 2.0); // 45 deg legs
    CHECK(sym.valid, "symmetric bridle valid");
    NEAR(sym.legAKg, 70.710678, 1e-6, "bridle leg tension 45deg");
    NEAR(sym.angleADeg, 45, 1e-9, "bridle angle 45");
    auto shallow = analyzeSymmetricBridle(100, 5.0, 9.8);
    CHECK(shallow.valid && shallow.legAKg > 100, "shallow bridle tension > load");
    bool warned = false;
    for (auto& w : shallow.warnings) if (contains(w, "angle")) warned = true;
    CHECK(warned, "shallow bridle warns");
    auto outside = analyzeBridle(100, 4, 5, 2); // apex beyond pick B
    CHECK(!outside.valid, "apex outside picks invalid");
    auto shortLegs = analyzeSymmetricBridle(100, 1.0, 4.0);
    CHECK(!shortLegs.valid, "legs too short invalid");
    auto asym = analyzeBridle(100, 4, 1, 2);
    CHECK(asym.valid, "asymmetric bridle valid");
    CHECK(asym.legAKg > asym.legBKg, "nearer leg carries more");
  }
  {
    // Rig book + placements bridge + JSON/CSV.
    RigBook rig;
    RigSpan span;
    span.name = "LX1 truss"; span.hangPositionId = book.hangByName("LX1")->id;
    span.start = {-6, 7, -2}; span.end = {6, 7, -2};
    span.selfMassPerMKg = 6.5;
    span.supports = {{"Motor A", 0.5, 1000, 80}, {"Motor B", 11.5, 1000, 80}};
    span.ratedUdlKgPerM = 80; span.ratedPointKg = 100;
    CHECK(rig.addSpan(span), "add span");
    std::vector<std::uint64_t> unknown;
    auto loads = pointLoadsFromPlacements(*rig.span(rig.spans()[0].id), book, &unknown);
    CHECK(loads.size() == 5, "point loads from placements (one detached)");
    CHECK(unknown.empty(), "all masses known");
    NEAR(loads[0].positionM, 5.0, 1e-9, "first hung fixture 5 m along span");
    NEAR(loads[0].massKg, 15, 1e-9, "fixture mass carried over");
    rig.span(rig.spans()[0].id)->pointLoads = loads;
    auto rep = rig.analyzeAll()[0];
    NEAR(rep.pointLoadKg, 75, 1e-9, "rig point total from placements");
    NEAR(rep.trussSelfKg, 78, 1e-9, "rig truss self 6.5x12");
    CHECK(rig.worstStatus() == rep.status, "worst status aggregation");
    std::string csv = rig.reportCsv();
    CHECK(contains(csv, "PLANNING ESTIMATE ONLY"), "CSV disclaimer first");
    CHECK(contains(csv, "Motor A"), "CSV support row");
    RigBook back;
    std::string err;
    CHECK(back.fromJson(rig.toJson(), &err), "rig JSON load");
    CHECK(back.spans().size() == 1 && back.spans()[0].pointLoads.size() == 5,
          "rig JSON round-trip");
    CHECK(contains(rig.toJson(), "disclaimer"), "rig JSON carries disclaimer");
  }

  // -------------------------------------------------------------- focus
  CHECK(focusKindFromString("musicista") == FocusKind::Musician, "IT focus kind");
  FocusBook focus;
  auto markIds = focus.addStageMarks(12, 8, 0);
  CHECK(markIds.size() == 9 && focus.points().size() == 9, "stage marks created");
  CHECK(focus.pointByName("DSR") != nullptr, "DSR mark exists");
  CHECK(focus.pointByName("CS") != nullptr, "CS mark exists");
  CHECK(focus.pointByName("USL") != nullptr, "USL mark exists");
  NEAR(focus.pointByName("USL")->position.x, 6, 1e-9, "stage left is +X");
  NEAR(focus.pointByName("USL")->position.z, -8, 1e-9, "upstage z");
  NEAR(focus.pointByName("DSR")->position.x, -6, 1e-9, "stage right is -X");
  CHECK(!focus.addPoint(*focus.pointByName("CS")), "duplicate focus name rejected");

  {
    PlacedFixture f = tmplFixture();
    f.id = 42; f.position = {0, 6.5, 5}; f.hangDropM = 0.5; f.yawDeg = 180;
    FocusPoint p; p.id = 7; p.name = "Lead"; p.position = {0, 0, 0};
    p.targetHeightM = 1.6; p.radiusM = 0.75;
    HeadLimits limits; limits.beamAngleDeg = 20;
    auto sol = solveFocus(f, p, limits);
    CHECK(sol.valid, "focus solution valid");
    NEAR(sol.throwM, std::hypot(4.4, 5.0), 1e-9, "throw distance");
    NEAR(sol.panDeg, 180, 1e-9, "absolute pan upstage");
    NEAR(sol.panRelativeDeg, 0, 1e-9, "relative pan vs base yaw");
    NEAR(sol.tiltDeg, -41.349, 0.01, "tilt down angle");
    NEAR(sol.beamDiameterM, 2 * sol.throwM * std::tan(10 * 3.14159265 / 180), 1e-6,
         "beam diameter");
    CHECK(sol.poolDiameterM > sol.poolMinorM, "pool elongates at angle");
    CHECK(sol.panReachable && sol.tiltReachable, "reachable within limits");
    CHECK(sol.coversRadius, "pool covers radius");
    NEAR(sol.relativeIlluminance, 100 / (sol.throwM * sol.throwM), 1e-9,
         "relative illuminance");
    HeadLimits tight; tight.tiltMinDeg = -30; tight.tiltMaxDeg = 30;
    auto sol2 = solveFocus(f, p, tight);
    CHECK(!sol2.tiltReachable && !sol2.warnings.empty(), "tilt limit flagged");
    HeadLimits noBeam; noBeam.beamAngleDeg = 0;
    CHECK(solveFocus(f, p, noBeam).beamDiameterM == 0, "unknown beam -> no pool");
  }
  {
    // Assignments, coverage, suggestion, poses, chart, JSON.
    FocusPoint lead; lead.name = "Lead vox"; lead.position = {0, 0, 0};
    focus.addPoint(lead);
    auto leadId = focus.pointByName("Lead vox")->id;
    FocusAssignment a;
    a.fixtureId = row[2]; a.focusId = leadId; a.gelOrColor = "NC";
    CHECK(focus.assign(a), "assign fixture to focus");
    CHECK(focus.forFocus(leadId).size() == 1, "assignments for focus");
    auto cov = focus.coverage(leadId, book);
    CHECK(cov.assigned == 1 && cov.reachable == 1, "coverage counts");
    CHECK(cov.covered, "focus covered");
    auto uncovered = focus.coverage(focus.pointByName("USL")->id, book);
    CHECK(!uncovered.covered && !uncovered.warnings.empty(), "uncovered focus warns");
    auto suggestions = focus.suggestAssignments(book);
    CHECK(!suggestions.empty(), "suggestions for uncovered marks");
    bool suggestsAssigned = false;
    for (auto& s : suggestions) if (s.fixtureId == row[2]) suggestsAssigned = true;
    CHECK(!suggestsAssigned, "suggestion skips already-assigned fixture");
    CHECK(focus.applyPoses(book) == 1, "apply poses count");
    CHECK(book.fixture(row[2])->tiltDeg < 0, "pose tilt applied");
    auto sols = focus.solveAll(book);
    CHECK(sols.size() == 1 && sols[0].valid, "solveAll");
    std::string chart = focus.chartCsv(book);
    CHECK(contains(chart, "fixture_label"), "focus chart header");
    CHECK(contains(chart, "Lead vox"), "focus chart row");
    FocusBook back;
    std::string err;
    CHECK(back.fromJson(focus.toJson(), &err), "focus JSON load");
    CHECK(back.points().size() == focus.points().size(), "focus JSON round-trip points");
    CHECK(back.assignments().size() == 1, "focus JSON round-trip assignments");
    CHECK(back.removePoint(leadId), "remove focus point");
    CHECK(back.assignments().empty(), "removing focus drops assignments");
    // Pool overlaps: two close foci with big pools.
    FocusBook fb2;
    FocusPoint p1; p1.name = "A"; p1.position = {0, 0, 0}; fb2.addPoint(p1);
    FocusPoint p2; p2.name = "B"; p2.position = {1, 0, 0}; fb2.addPoint(p2);
    PlacementBook pb2;
    PlacedFixture f1 = tmplFixture(); f1.position = {0, 8, 4};
    PlacedFixture f2 = tmplFixture(); f2.position = {1, 8, 4};
    pb2.addFixture(f1); pb2.addFixture(f2);
    FocusAssignment a1; a1.fixtureId = pb2.fixtures()[0].id;
    a1.focusId = fb2.pointByName("A")->id; a1.limits.beamAngleDeg = 40;
    FocusAssignment a2; a2.fixtureId = pb2.fixtures()[1].id;
    a2.focusId = fb2.pointByName("B")->id; a2.limits.beamAngleDeg = 40;
    fb2.assign(a1); fb2.assign(a2);
    auto overlaps = fb2.poolOverlaps(pb2);
    CHECK(overlaps.size() == 1 && overlaps[0].overlap01 > 0.3, "pool overlap detected");
  }

  // --------------------------------------------------------- annotations
  CHECK(annotationKindFromString("freccia") == AnnotationKind::Arrow, "IT annotation kind");
  CHECK(viewMaskFromString("top,front") == (ViewTop | ViewFront), "view mask parse");
  CHECK(viewMaskFromString("pianta") == ViewTop, "IT view mask");
  CHECK(!viewMaskFromString("sideways"), "bad view mask rejected");
  CHECK(viewMaskName(ViewAll) == "all", "view mask name all");
  CHECK(xmlEscape("a<b>&\"c\"") == "a&lt;b&gt;&amp;&quot;c&quot;", "xml escape");

  AnnotationBook notes;
  auto t1 = notes.addText({2, 0, 4.5}, "FOH position", "note");
  auto c1 = notes.addCallout({-5, 7, -2}, {-8, 8, -2}, "LX1 motor A <check>", 99);
  auto ar1 = notes.addArrow({0, 0, 5}, {0, 0, 0}, "sightline");
  auto fl1 = notes.addFlag({1, 0, 1});
  auto fl2 = notes.addFlag({2, 0, 1});
  auto hr = notes.addHighlightRect({-3, 0, -3}, {3, 0, 3}, "dance area");
  auto hc = notes.addHighlightCircle({5, 0, 5}, 1.5, "pit");
  CHECK(t1 && c1 && ar1 && fl1 && fl2 && hr && hc, "annotation constructors");
  CHECK(notes.get(fl1)->text == "1" && notes.get(fl2)->text == "2", "flags auto-number");
  CHECK(notes.addText({0, 0, 0}, "") == 0, "empty text rejected");
  CHECK(notes.addHighlightCircle({0, 0, 0}, -1) == 0, "negative radius rejected");

  // Attachment refresh: callout anchor follows, label stays.
  notes.get(c1)->attachOffset = {0, 0.5, 0};
  int refreshed = notes.refreshAttachments({{99, {-5, 7, -2}}});
  CHECK(refreshed == 1, "attachment refresh count");
  NEAR(notes.get(c1)->anchor.y, 7.5, 1e-9, "callout anchor follows object+offset");
  NEAR(notes.get(c1)->labelPos.x, -8, 1e-9, "callout label stays put");
  CHECK(notes.dangling({{1, {0, 0, 0}}}).size() == 1, "dangling attachment detected");
  CHECK(notes.dangling({{99, {0, 0, 0}}}).empty(), "no dangling when object present");

  // Filter / draw order / categories / resolved.
  notes.get(t1)->category = "safety";
  notes.get(t1)->author = "Antonio";
  notes.get(c1)->category = "rigging";
  AnnotationFilter flt; flt.text = "motor";
  CHECK(notes.filter(flt).size() == 1, "filter by text");
  flt = {}; flt.category = "safety";
  CHECK(notes.filter(flt).size() == 1, "filter by category");
  flt = {}; flt.kind = AnnotationKind::Flag;
  CHECK(notes.filter(flt).size() == 2, "filter by kind");
  notes.setResolved({t1}, true);
  flt = {}; flt.onlyUnresolved = true;
  CHECK(notes.filter(flt).size() == notes.all().size() - 1, "filter unresolved");
  auto cats = notes.categories();
  CHECK(cats.size() == 2, "categories unique sorted");
  notes.get(fl2)->zOrder = -1;
  CHECK(notes.drawOrder().front()->id == fl2, "draw order zOrder first");
  notes.get(fl2)->views = ViewFront;
  bool inTop = false;
  for (auto* a : notes.drawOrder(OrthoView::Top)) if (a->id == fl2) inTop = true;
  CHECK(!inTop, "per-view visibility");
  notes.get(fl2)->views = ViewAll;

  // Hit testing (top view) + move + renumber flags.
  CHECK(notes.hitTest({2, 0, 4.5}, OrthoView::Top) == t1, "hit text label");
  CHECK(notes.hitTest({5, 0, 5}, OrthoView::Top) == hc, "hit highlight circle");
  CHECK(notes.hitTest({100, 0, 100}, OrthoView::Top) == 0, "hit nothing far away");
  CHECK(notes.move({t1}, {1, 0, 0}) == 1, "move annotation");
  NEAR(notes.get(t1)->anchor.x, 3, 1e-9, "moved anchor");
  notes.get(fl1)->text = "9";
  CHECK(notes.renumberFlags() == 2, "renumber flags count");
  CHECK(notes.get(fl1)->text == "2" || notes.get(fl1)->text == "1",
        "flags renumbered in draw order");
  CHECK(notes.bounds().valid, "annotation bounds valid");
  CHECK(notes.get(t1)->labelSizeM(0.02).x > 0.5, "label size estimate at 1:50");
  CHECK(notes.get(t1)->labelSizeM(0.01).x > notes.get(t1)->labelSizeM(0.02).x,
        "smaller scale -> bigger plot-metre label");

  // SVG fragment + CSV + JSON round-trip.
  lumen::stage2::ViewFit fit;
  fit.view = OrthoView::Top; fit.scalePxPerM = 40; fit.offsetPx = {400, 300};
  std::string svg = notes.toSvgFragment(OrthoView::Top, fit);
  CHECK(contains(svg, "<text"), "SVG text element");
  CHECK(contains(svg, "&lt;check&gt;"), "SVG text escaped");
  CHECK(contains(svg, "<circle"), "SVG circle element");
  CHECK(contains(svg, "<polyline"), "SVG arrow polyline");
  CHECK(contains(svg, "data-annotation-id"), "SVG data ids");
  CHECK(contains(notes.toCsv(), "id,kind,text"), "annotation CSV header");
  {
    AnnotationBook back;
    std::string err;
    CHECK(back.fromJson(notes.toJson(), &err), "annotation JSON load");
    CHECK(back.all().size() == notes.all().size(), "annotation JSON round-trip count");
    CHECK(back.get(c1)->attachedObjectId == 99, "annotation JSON attachment");
    CHECK(back.get(c1)->text == "LX1 motor A <check>", "annotation JSON text");
    CHECK(!back.fromJson("{\"schema\":\"x\"}", &err), "annotation bad schema rejected");
  }

  // ------------------------------------------------------------ perf smoke
  {
    auto t0 = std::chrono::steady_clock::now();
    PlacementBook big;
    HangPosition hh; hh.name = "BIG"; hh.start = {-30, 9, 0}; hh.end = {30, 9, 0};
    big.addHang(hh);
    big.hangRow(big.hangByName("BIG")->id, tmplFixture(), 500, 0.5);
    auto rep = big.validate();
    RigSpan span; span.name = "BIG span"; span.lengthM = 60; span.selfMassPerMKg = 8;
    span.supports = {{"A", 2, 2000, 100}, {"B", 58, 2000, 100}};
    for (int i = 0; i < 500; ++i)
      span.pointLoads.push_back({std::uint64_t(i + 1), "f", 0, 0.5 + i * 0.118, 15, 1});
    auto rigRep = analyzeSpan(span);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::printf("stage4 perf: 500-fixture validate + 500-load span in %lld ms "
                "(diagnostics=%zu total=%.0f kg)\n",
                (long long)ms, rep.diagnostics.size(), rigRep.totalSuspendedKg);
    CHECK(ms < 5000, "perf smoke under 5 s");
  }

  std::printf("stage4: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}
