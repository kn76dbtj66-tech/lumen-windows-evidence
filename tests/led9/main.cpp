// LUMEN led9 tests: receiving-card topology, XR/anamorphic geometry,
// service operations. Self-contained harness (no gtest), same style as
// tests/led8.
// Build: g++ -std=c++20 -Wall -Wextra -Iinclude src/led9/*.cpp
//        tests/led9/main.cpp -o /tmp/led9_tests
#include "lumen/led9/led9.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::led9;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ": " << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ": " << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

static bool hasCode(const IssueList& issues, const std::string& code) {
    for (const auto& i : issues)
        if (i.code == code) return true;
    return false;
}
static bool contains(const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
}

// ------------------------------------------------------------- topology
static CabinetUnit cab(const std::string& id, int col, int row,
                       int w = 100, int h = 100) {
    CabinetUnit c;
    c.id = id; c.col = col; c.row = row; c.widthPx = w; c.heightPx = h;
    c.modulesX = 4; c.modulesY = 4; c.widthM = 0.5; c.heightM = 0.5;
    return c;
}
static std::vector<CabinetUnit> wall4x2() {
    std::vector<CabinetUnit> v;
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 4; ++c)
            v.push_back(cab("c" + std::to_string(c) + "-" +
                            std::to_string(r), c, r));
    return v;
}

static void testCardLoad() {
    ReceivingCardSpec spec;
    spec.maxPixels = 100000; spec.hubPorts = 16; spec.modulesPerHubPort = 2;
    const auto load = evaluateCardLoad(cab("a", 0, 0, 256, 256), spec);
    CHECK(load.fits);
    CHECK(load.cabinetPixels == 65536);
    CHECK(load.pixelsPerCard == 65536);
    CHECK(load.modulesPerCard == 16);
    CHECK(load.hubPortsNeeded == 8);
    CHECK_NEAR(load.pixelUtilisation, 0.65536, 1e-9);
    CHECK_NEAR(load.hubUtilisation, 0.5, 1e-12);

    // 512x512 = 262144 px: 2 strips still over 100k, 3 strips fit.
    CabinetUnit big = cab("big", 0, 0, 512, 512);
    big.modulesX = 8; big.modulesY = 8;
    CHECK(!evaluateCardLoad(big, spec, 2).fits);
    const auto three = evaluateCardLoad(big, spec, 3);
    CHECK(three.fits);
    CHECK(three.stripWidthPx == 171);          // ceil(512/3)
    CHECK(three.pixelsPerCard == 171 * 512);
    CHECK(three.modulesPerCard == 22);         // ceil(64/3)
    CHECK(three.hubPortsNeeded == 11);
    CHECK(minCardsPerCabinet(big, spec) == std::optional<int>(3));
    CHECK(minCardsPerCabinet(cab("a", 0, 0, 256, 256), spec) ==
          std::optional<int>(1));

    // Height cap cannot be fixed by vertical strips.
    ReceivingCardSpec shortSpec = spec;
    shortSpec.maxHeightPx = 128;
    const auto tall = evaluateCardLoad(cab("t", 0, 0, 64, 256), shortSpec);
    CHECK(!tall.fits);
    CHECK(hasCode(tall.issues, "topology.card_extent"));
    CHECK(!minCardsPerCabinet(cab("t", 0, 0, 64, 256), shortSpec));

    // Hub-port cap.
    ReceivingCardSpec fewHubs = spec;
    fewHubs.hubPorts = 4;
    const auto hub = evaluateCardLoad(cab("a", 0, 0, 256, 256), fewHubs);
    CHECK(!hub.fits);
    CHECK(hasCode(hub.issues, "topology.hub_ports"));

    // Invalid inputs report, never NaN.
    CHECK(!evaluateCardLoad(cab("", 0, 0), spec).fits);
    CHECK(!evaluateCardLoad(cab("a", 0, 0, 0, 100), spec).fits);
    CHECK(!evaluateCardLoad(cab("a", 0, 0), spec, 0).fits);
    ReceivingCardSpec bad = spec; bad.maxPixels = 0;
    CHECK(hasCode(evaluateCardLoad(cab("a", 0, 0), bad).issues,
                  "topology.card_spec"));
}

static void testModuleMap() {
    ReceivingCardSpec spec;  // 16 hub ports, 2 modules/port
    CabinetUnit c = cab("a", 0, 0, 256, 128);
    c.modulesX = 4; c.modulesY = 2;
    const auto serp = mapModules(c, spec, ModuleOrder::Serpentine);
    CHECK(serp.modules.size() == 8);
    CHECK(serp.modules[0].moduleCol == 0 && serp.modules[0].moduleRow == 0);
    CHECK(serp.modules[4].moduleCol == 3 && serp.modules[4].moduleRow == 1);
    CHECK(serp.modules[7].moduleCol == 0 && serp.modules[7].moduleRow == 1);
    CHECK(serp.modules[7].hubPort == 3 && serp.modules[7].slotOnPort == 1);
    const auto rowMajor = mapModules(c, spec, ModuleOrder::RowMajor);
    CHECK(rowMajor.modules[4].moduleCol == 0);
    const auto colMajor = mapModules(c, spec, ModuleOrder::ColumnMajor);
    CHECK(colMajor.modules[1].moduleCol == 0 &&
          colMajor.modules[1].moduleRow == 1);
    CHECK(colMajor.modules[2].moduleCol == 1 &&
          colMajor.modules[2].moduleRow == 0);

    const auto at = moduleAtPixel(c, spec, ModuleOrder::Serpentine, 0, 64);
    CHECK(at.has_value());
    CHECK(at->moduleCol == 0 && at->moduleRow == 1 && at->sequence == 7);
    CHECK(at->pixelX0 == 0 && at->pixelX1 == 64);
    CHECK(at->pixelY0 == 64 && at->pixelY1 == 128);
    CHECK(!moduleAtPixel(c, spec, ModuleOrder::Serpentine, 256, 0));
    CHECK(!moduleAtPixel(c, spec, ModuleOrder::Serpentine, -1, 0));
    // Every pixel belongs to exactly one module.
    int covered = 0;
    for (const auto& m : serp.modules)
        covered += (m.pixelX1 - m.pixelX0) * (m.pixelY1 - m.pixelY0);
    CHECK(covered == 256 * 128);
}

static void testGridAndChains() {
    const auto wall = wall4x2();
    const auto grid = analyseGrid(wall);
    CHECK(grid.cols == 4 && grid.rows == 2);
    CHECK(grid.cabinets == 8);
    CHECK(grid.missingCells == 0);
    CHECK_NEAR(grid.coverageFraction, 1.0, 1e-12);
    CHECK(grid.totalPixels == 80000);
    CHECK_NEAR(grid.wallWidthM, 2.0, 1e-12);
    CHECK_NEAR(grid.wallHeightM, 1.0, 1e-12);

    auto holed = wall;
    holed.erase(holed.begin() + 5);
    const auto g2 = analyseGrid(holed, 4, 2);
    CHECK(g2.missingCells == 1);
    CHECK_NEAR(g2.coverageFraction, 7.0 / 8.0, 1e-12);
    CHECK(hasCode(g2.issues, "topology.grid_gap"));
    auto dup = wall;
    dup.push_back(cab("extra", 0, 0));
    const auto g3 = analyseGrid(dup);
    CHECK(g3.duplicateCells == 1);
    CHECK(hasCode(g3.issues, "topology.duplicate_cell"));

    ReceivingCardSpec card;
    ChainSpec chain;
    chain.senderPortMaxPixels = 35000;  // 3 cabinets of 10k per chain
    chain.cableSlackFraction = 0.0;
    chain.senderToFirstM = 5.0;
    const auto plan = planChains(wall, card, chain);
    CHECK(plan.chains.size() == 3);
    CHECK(plan.chains[0].cabinetIds.size() == 3);
    CHECK(plan.chains[2].cabinetIds.size() == 2);
    CHECK(plan.senderPortsNeeded == 3);
    CHECK(plan.minChainsByPixels == 3);  // ceil(80000/35000)
    CHECK(plan.placedCabinets == 8 && plan.unplacedIds.empty());
    CHECK(plan.placedPixels == 80000);
    // Serpentine: row 0 left->right, row 1 right->left.
    CHECK(plan.chains[0].cabinetIds[0] == "c0-0");
    CHECK(plan.chains[0].cabinetIds[2] == "c2-0");
    CHECK(plan.chains[1].cabinetIds[0] == "c3-0");
    CHECK(plan.chains[1].cabinetIds[1] == "c3-1");
    CHECK(plan.chains[1].cabinetIds[2] == "c2-1");
    CHECK_NEAR(plan.chains[0].utilisation, 30000.0 / 35000.0, 1e-12);
    // Cable: 5 m home run + 0.5 + 0.5 m hops, no slack.
    CHECK_NEAR(plan.chains[0].cableM, 6.0, 1e-12);

    // Redundant loop adds the return leg (last centre 1.25,0.25 -> 1.5 m).
    ChainSpec loop = chain;
    loop.redundantLoop = true;
    const auto loopPlan = planChains(wall, card, loop);
    CHECK_NEAR(loopPlan.chains[0].cableM, 7.5, 1e-12);
    CHECK(loopPlan.totalCableM > plan.totalCableM);

    // Card-count cap binds before pixels.
    ChainSpec fewCards = chain;
    fewCards.senderPortMaxPixels = 1000000;
    fewCards.maxCardsPerChain = 2;
    const auto capped = planChains(wall, card, fewCards);
    CHECK(capped.chains.size() == 4);
    CHECK(capped.minChainsByPixels == 1);
    CHECK(contains(explainTopologyAI(capped, false), "lower bound"));

    // Unplaced: duplicate id, cabinet over port cap, unfit card.
    auto messy = wall;
    messy.push_back(cab("c0-0", 9, 9));
    messy.push_back(cab("huge", 9, 0, 1000, 1000));
    const auto messyPlan = planChains(messy, card, chain);
    CHECK(messyPlan.unplacedIds.size() == 2);
    CHECK(messyPlan.placedCabinets == 8);
    CHECK(hasCode(messyPlan.issues, "topology.duplicate_id"));

    ChainSpec badChain = chain;
    badChain.senderPortMaxPixels = 0;
    const auto badPlan = planChains(wall, card, badChain);
    CHECK(badPlan.chains.empty());
    CHECK(badPlan.unplacedIds.size() == 8);
    CHECK(hasCode(badPlan.issues, "topology.chain_spec"));
}

static void testFailureImpact() {
    const auto wall = wall4x2();
    ReceivingCardSpec card;
    ChainSpec chain;
    chain.senderPortMaxPixels = 35000;
    const auto plan = planChains(wall, card, chain);

    const auto mid = failureImpact(plan, wall, 0, 1, false);
    CHECK(mid.valid);
    CHECK(mid.darkCabinetIds.size() == 2);       // itself + downstream
    CHECK(mid.darkPixels == 20000);
    CHECK_NEAR(mid.darkFraction, 0.25, 1e-12);
    CHECK_NEAR(mid.darkAreaM2, 0.5, 1e-12);      // 2 x 0.25 m2
    const auto midLoop = failureImpact(plan, wall, 0, 1, true);
    CHECK(midLoop.darkCabinetIds.size() == 1);
    CHECK_NEAR(midLoop.darkFraction, 0.125, 1e-12);

    const auto worst = worstSingleCardFailure(plan, wall, false);
    CHECK_NEAR(worst.darkFraction, 0.375, 1e-12);  // head of a 3-chain
    const auto worstLoop = worstSingleCardFailure(plan, wall, true);
    CHECK_NEAR(worstLoop.darkFraction, 0.125, 1e-12);

    const auto chainLoss = chainFailureImpact(plan, wall, 2);
    CHECK(chainLoss.darkCabinetIds.size() == 2);
    CHECK(!failureImpact(plan, wall, 9, 0, false).valid);
    CHECK(!failureImpact(plan, wall, 0, 9, false).valid);
    CHECK(!chainFailureImpact(plan, wall, -1).valid);

    CHECK(contains(chainPlanCsv(plan), "chain,cabinets,pixels"));
    CHECK(contains(chainPlanJson(plan), "\"sender_ports\":3"));
    CHECK(contains(chainPlanReport(plan), "sender ports: 3"));
    CHECK(contains(explainTopologyAI(plan, true), "Redundant loops"));
}

// ------------------------------------------------------------------- XR
static void testFrustum() {
    CHECK_NEAR(fovDeg(36.0, 18.0), 90.0, 1e-9);
    CHECK(fovDeg(0.0, 18.0) == 0.0);
    CHECK(fovDeg(36.0, -1.0) == 0.0);

    CameraSpec cam;
    cam.sensorWidthMm = 36; cam.sensorHeightMm = 24; cam.focalMm = 18;
    cam.distanceToWallM = 3.0;
    WallSpec wall;
    wall.widthM = 8; wall.heightM = 4; wall.pitchMm = 3.0;
    const auto r = evaluateInnerFrustum(cam, wall, 0.1);
    CHECK(r.valid);
    CHECK_NEAR(r.hFovDeg, 90.0, 1e-9);
    CHECK_NEAR(r.footprintWidthM, 6.0, 1e-9);    // 2*3*tan(45)
    CHECK_NEAR(r.footprintHeightM, 4.0, 1e-9);   // 2*3*(12/18)
    CHECK_NEAR(r.coveredPxX, 2000.0, 1e-6);
    CHECK_NEAR(r.coveredPxY, 4000.0 / 3.0, 1e-6);
    CHECK(r.fitsWall);
    CHECK_NEAR(r.wallFraction, 24.0 / 32.0, 1e-9);
    CHECK_NEAR(r.renderWidthPx, 2200.0, 1e-6);
    CHECK_NEAR(r.pixelsPerDegree, 2000.0 / 90.0, 1e-6);
    CHECK_NEAR(r.angularPitchArcmin, 2.7, 1e-6);
    CHECK(hasCode(r.issues, "xr.low_ppd"));       // 22.2 < 30

    CameraSpec yawed = cam;
    yawed.yawDeg = 45.0;
    const auto y = evaluateInnerFrustum(yawed, wall);
    CHECK_NEAR(y.centreXM, 3.0, 1e-9);
    CHECK(!y.fitsWall);                            // 3 + 3 > 4
    CHECK(hasCode(y.issues, "xr.frustum_spill"));

    CameraSpec bad = cam; bad.focalMm = 0;
    CHECK(!evaluateInnerFrustum(bad, wall).valid);
    CHECK(contains(innerFrustumJson(r), "\"fits_wall\":true"));
}

static void testMotionToPhoton() {
    const std::vector<LatencyStage> stages{
        {"tracking", 5}, {"render", 10}, {"processor", 2}};
    const auto r = evaluateMotionToPhoton(stages, 30.0, 60.0, 20.0);
    CHECK_NEAR(r.totalMs, 17.0, 1e-12);
    CHECK(r.dominantStage == "render");
    CHECK_NEAR(r.angularLagDeg, 0.51, 1e-12);
    CHECK_NEAR(r.swimPixels, 30.6, 1e-9);
    CHECK(r.withinBudget);
    CHECK(hasCode(r.issues, "xr.swim"));
    const auto over = evaluateMotionToPhoton(stages, 0.0, 60.0, 10.0);
    CHECK(!over.withinBudget);
    CHECK(hasCode(over.issues, "xr.latency_budget"));
    const auto empty = evaluateMotionToPhoton({}, 0.0, 60.0, 10.0);
    CHECK(hasCode(empty.issues, "xr.latency_empty"));
    const auto badStage = evaluateMotionToPhoton(
        {{"x", -1}, {"y", 4}}, 0.0, 60.0, 10.0);
    CHECK_NEAR(badStage.totalMs, 4.0, 1e-12);  // bad stage excluded
}

static void testAnamorphic() {
    CornerSpec flat;
    flat.leftWidthM = 6; flat.rightWidthM = 6; flat.heightM = 4;
    flat.interiorAngleDeg = 180; flat.sweetDistanceM = 20; flat.pitchMm = 6;
    const auto f = evaluateAnamorphic(flat);
    CHECK(f.valid);
    CHECK_NEAR(f.foreshortening, 1.0, 1e-12);
    CHECK_NEAR(f.apparentWidthM, 12.0, 1e-12);
    CHECK_NEAR(f.virtualCanvasWidthM, 12.0, 1e-9);
    CHECK_NEAR(f.virtualCanvasHeightM, 4.0, 1e-9);
    CHECK_NEAR(f.leftStretch, 1.0, 1e-9);
    CHECK_NEAR(f.canvasPxX, 2000.0, 1e-6);

    CornerSpec corner = flat;
    corner.interiorAngleDeg = 90;
    const auto c = evaluateAnamorphic(corner);
    CHECK_NEAR(c.foreshortening, std::sqrt(0.5), 1e-12);
    CHECK_NEAR(c.apparentWidthM, 12.0 * std::sqrt(0.5), 1e-9);
    // Exact projective edge: |x| = 20*6*sin45/(20+6*cos45) = 3.500146...
    const double edge = 20.0 * 6.0 * std::sin(degToRad(45.0)) /
                        (20.0 + 6.0 * std::cos(degToRad(45.0)));
    CHECK_NEAR(c.virtualCanvasWidthM, 2.0 * edge, 1e-9);
    CHECK_NEAR(c.leftStretch, 6.0 / edge, 1e-9);
    CHECK_NEAR(c.rightStretch, 6.0 / edge, 1e-9);

    // Asymmetric corner: the wider side reaches further back, so
    // perspective compresses it more and its stretch is larger.
    CornerSpec asym = corner;
    asym.leftWidthM = 3; asym.rightWidthM = 9;
    const auto a = evaluateAnamorphic(asym);
    CHECK(a.rightStretch > a.leftStretch);

    // Sweet-spot shear: zero at the sweet spot, grows with offset, and
    // the seam itself (on the canvas plane) never moves laterally.
    CHECK_NEAR(sweetSpotError(corner, 0, 0).maxMisalignPx, 0.0, 1e-9);
    const auto e1 = sweetSpotError(corner, 1.0, 0.0);
    const auto e2 = sweetSpotError(corner, 2.0, 0.0);
    CHECK(e1.maxMisalignPx > 0.0);
    CHECK(e2.maxMisalignPx > e1.maxMisalignPx);
    CHECK_NEAR(e1.seamMisalignPx, 0.0, 1e-9);
    CHECK(sweetSpotError(corner, 0.0, -5.0).maxMisalignPx > 0.0);

    const auto maxOff = maxLateralOffsetM(corner, 10.0);
    CHECK(maxOff.has_value() && *maxOff > 0.0);
    CHECK(sweetSpotError(corner, *maxOff, 0).maxMisalignPx <= 10.0 + 1e-6);
    CHECK(sweetSpotError(corner, *maxOff * 1.5, 0).maxMisalignPx > 10.0);
    CHECK(!maxLateralOffsetM(corner, 0.0));
    CornerSpec badAngle = corner; badAngle.interiorAngleDeg = 10;
    CHECK(!evaluateAnamorphic(badAngle).valid);
    CHECK(hasCode(evaluateAnamorphic(badAngle).issues, "xr.corner_angle"));

    CHECK(contains(anamorphicCsv(corner, c), "foreshortening"));
    CameraSpec cam; WallSpec wall;
    const auto frustum = evaluateInnerFrustum(cam, wall);
    const auto mtp = evaluateMotionToPhoton({{"render", 8}}, 10, 40, 20);
    CHECK(contains(xrReport(frustum, mtp, c), "motion-to-photon"));
    CHECK(contains(explainXrAI(frustum, mtp, c), "render"));
}

static void testVolumeGamut() {
    CHECK_NEAR(rectangleSolidAngleSr(2, 2, 1), 2.0943951, 1e-6);
    CHECK(rectangleSolidAngleSr(0, 2, 1) == 0.0);
    // Bigger / closer wall subtends more.
    CHECK(rectangleSolidAngleSr(8, 4, 3) > rectangleSolidAngleSr(8, 4, 6));

    WallSpec wall; wall.widthM = 8; wall.heightM = 4;
    const auto v = evaluateVolume(wall, 4.0, 0.0, 4.0);
    CHECK(v.wallSr > 0 && v.ceilingSr > 0 && v.floorSr == 0.0);
    CHECK_NEAR(v.totalSr, v.wallSr + v.ceilingSr, 1e-12);
    CHECK(v.hemisphereFraction > 0.0 && v.hemisphereFraction <= 1.0);
    CHECK(hasCode(evaluateVolume(wall, -1, 0, 4).issues, "xr.volume_spec"));

    // Gamut coverage: identical = 1, quarter-area inside = 0.25,
    // wall swallowing the reference = 1 (clipping, not area ratio).
    CHECK_NEAR(gamutCoverage({0, 0}, {1, 0}, {0, 1},
                             {0, 0}, {1, 0}, {0, 1}), 1.0, 1e-12);
    CHECK_NEAR(gamutCoverage({0, 0}, {0.5, 0}, {0, 0.5},
                             {0, 0}, {1, 0}, {0, 1}), 0.25, 1e-12);
    CHECK_NEAR(gamutCoverage({0, 0}, {2, 0}, {0, 1},
                             {0, 0}, {1, 0}, {0, 1}), 1.0, 1e-12);
    CHECK(gamutCoverage({0, 0}, {0, 0}, {0, 1},
                        {0, 0}, {1, 0}, {0, 1}) == 0.0);
    // Winding order must not matter.
    CHECK_NEAR(gamutCoverage({0, 1}, {1, 0}, {0, 0},
                             {0, 1}, {0, 0}, {1, 0}), 1.0, 1e-12);

    CHECK_NEAR(whitePointDeltaUv({0.3127, 0.3290}, {0.3127, 0.3290}),
               0.0, 1e-12);
    CHECK(whitePointDeltaUv({0.3127, 0.3290}, {0.3457, 0.3585}) > 0.005);
    CHECK(whitePointDeltaUv({1.5, 0.0}, {0.3127, 0.3290}) == -1.0);
}

// -------------------------------------------------------------- service
static RepairTicket ticket(const std::string& id, int sev, double reported,
                           double slaH) {
    RepairTicket t;
    t.id = id; t.assetId = "wall-1"; t.severity = sev;
    t.reportedDay = reported; t.slaHours = slaH; t.estRepairHours = 8;
    return t;
}

static void testPrioritise() {
    auto t1 = ticket("t1", 5, 99.0, 24.0);
    t1.darkFraction = 0.5; t1.showCritical = true;
    auto t2 = ticket("t2", 1, 100.0, 48.0);
    auto t3 = ticket("t3", 3, 90.0, 24.0);  // long breached
    const auto r = prioritiseTickets({t2, t3, t1}, 100.0);
    CHECK(r.tickets.size() == 3);
    CHECK(r.tickets[0].ticket.id == "t1");
    CHECK(r.tickets[1].ticket.id == "t3");
    CHECK(r.tickets[2].ticket.id == "t2");
    // t1: 100 + 40*1 + 12.5 + 15 = 167.5, deadline exactly now.
    CHECK_NEAR(r.tickets[0].score, 167.5, 1e-12);
    CHECK_NEAR(r.tickets[0].hoursRemaining, 0.0, 1e-12);
    CHECK(!r.tickets[0].breached);
    CHECK(r.tickets[0].riskBand == "critical");
    // t3: 60 + 40 + 30 breached = 130.
    CHECK_NEAR(r.tickets[1].score, 130.0, 1e-12);
    CHECK(r.tickets[1].breached);
    CHECK(r.tickets[1].riskBand == "breached");
    CHECK_NEAR(r.tickets[1].hoursRemaining, -216.0, 1e-9);
    CHECK(r.tickets[2].riskBand == "ok");
    CHECK(hasCode(r.issues, "service.sla_breached"));

    auto bad = ticket("bad", 9, 100.0, 24.0);
    const auto r2 = prioritiseTickets({t1, t1, bad}, 100.0);
    CHECK(r2.tickets.size() == 1);
    CHECK(hasCode(r2.issues, "service.duplicate_id"));
    CHECK(hasCode(r2.issues, "service.severity"));
    CHECK(contains(priorityCsv(r), "ticket,asset,severity"));
}

static void testSchedule() {
    auto high = ticket("high", 5, 100.0, 72.0);
    high.requiredSkill = "led"; high.estRepairHours = 8;
    auto low = ticket("low", 1, 100.0, 72.0);
    low.estRepairHours = 8;
    Technician ana; ana.id = "ana"; ana.skills = {"led"};
    ana.hoursPerDay = 8; ana.availableFromDay = 100;
    Technician bob; bob.id = "bob"; bob.skills = {"audio"};
    bob.hoursPerDay = 8; bob.availableFromDay = 100;
    const auto s = scheduleRepairs({low, high}, {ana, bob}, 100.0);
    CHECK(s.assigned == 2 && s.unassigned == 0);
    CHECK(s.assignments[0].ticketId == "high");       // priority order
    CHECK(s.assignments[0].technicianId == "ana");    // only led skill
    CHECK_NEAR(s.assignments[0].finishDay, 101.0, 1e-12);
    CHECK(s.assignments[1].technicianId == "bob");    // ana busy till 101
    CHECK(s.assignments[0].slaMet && s.assignments[1].slaMet);
    CHECK(s.slaBreaches == 0);
    CHECK_NEAR(s.makespanDay, 101.0, 1e-12);
    CHECK(s.utilisation.size() == 2);

    // No eligible skill -> unassigned, reported.
    auto fiber = ticket("fiber", 4, 100.0, 24.0);
    fiber.requiredSkill = "fiber";
    const auto s2 = scheduleRepairs({fiber}, {ana, bob}, 100.0);
    CHECK(s2.unassigned == 1);
    CHECK(hasCode(s2.issues, "service.no_technician"));

    // Generalist (empty skills) takes anything; tight SLA breaches.
    Technician gen; gen.id = "gen"; gen.hoursPerDay = 4;
    gen.availableFromDay = 100;
    auto slow = ticket("slow", 5, 100.0, 12.0);
    slow.requiredSkill = "fiber"; slow.estRepairHours = 8;  // 2 days
    const auto s3 = scheduleRepairs({slow}, {gen}, 100.0);
    CHECK(s3.assigned == 1);
    CHECK_NEAR(s3.assignments[0].finishDay, 102.0, 1e-12);
    CHECK(!s3.assignments[0].slaMet);
    CHECK(s3.slaBreaches == 1);

    const auto prio = prioritiseTickets({high, low}, 100.0);
    CHECK(contains(scheduleJson(s), "\"assigned\":2"));
    CHECK(contains(serviceReport(prio, s), "2 ticket(s)"));
    CHECK(contains(explainServiceAI(prio, s), "high"));
    CHECK(contains(explainServiceAI(prio, s2), "skill coverage"));
}

static void testWarrantyStatsDowntime() {
    const auto w = evaluateWarranty(0, 12, 300, 1000, 0, false, false);
    CHECK(w.eligible);
    CHECK_NEAR(w.expiryDay, 365.25, 1e-9);
    CHECK_NEAR(w.daysRemaining, 65.25, 1e-9);
    CHECK(!evaluateWarranty(0, 12, 400, 0, 0, false, false).eligible);
    const auto hours = evaluateWarranty(0, 12, 100, 9000, 8000, false, false);
    CHECK(hours.hoursExceeded && !hours.eligible);
    CHECK(!evaluateWarranty(0, 12, 100, 0, 0, true, false).eligible);
    CHECK(evaluateWarranty(0, 12, 100, 0, 0, true, true).eligible);
    CHECK(hasCode(evaluateWarranty(0, 12, 350, 0, 0, false, false).issues,
                  "service.warranty_expiring"));

    const auto stats = repairStats({1, 2, 3, 4},
                                   {true, true, true, false}, 97.5);
    CHECK(stats.samples == 4);
    CHECK_NEAR(stats.meanHours, 2.5, 1e-12);
    CHECK_NEAR(stats.medianHours, 2.5, 1e-12);
    CHECK_NEAR(stats.p90Hours, 3.7, 1e-12);
    CHECK_NEAR(stats.maxHours, 4.0, 1e-12);
    CHECK_NEAR(stats.firstTimeFixRate, 0.75, 1e-12);
    CHECK_NEAR(stats.availability, 0.975, 1e-12);
    const auto dirty = repairStats(
        {2, std::numeric_limits<double>::quiet_NaN(), -1}, {}, 0);
    CHECK(dirty.samples == 1);
    CHECK(hasCode(dirty.issues, "service.repair_sample"));

    const auto d = downtimeCost(0.2, 1000, 50);
    CHECK_NEAR(d.grossRevenue, 50000.0, 1e-9);
    CHECK_NEAR(d.lossFraction, 0.3, 1e-12);
    CHECK_NEAR(d.expectedLoss, 15000.0, 1e-9);
    CHECK(!d.showMustCancel);
    const auto cancel = downtimeCost(0.6, 1000, 50);
    CHECK(cancel.showMustCancel);
    CHECK_NEAR(cancel.expectedLoss, 50000.0, 1e-9);
    CHECK(hasCode(downtimeCost(2, 1000, 50).issues,
                  "service.downtime_spec"));
}

static void testMaintenanceRma() {
    const std::vector<MaintenanceTask> tasks{
        {"a", 30, 30, false}, {"b", 30, 29, false}, {"c", 60, 50, false}};
    const auto plan = planMaintenance(tasks, 60);
    CHECK(plan.feasible);
    CHECK(plan.selectedIds.size() == 2);       // a+b beats c
    CHECK_NEAR(plan.totalBenefit, 59.0, 1e-12);
    CHECK(plan.totalDurationMin == 60);

    const std::vector<MaintenanceTask> withMandatory{
        {"must", 10, 5, true}, {"a", 30, 30, false},
        {"b", 30, 29, false}, {"c", 60, 50, false}};
    const auto plan2 = planMaintenance(withMandatory, 70);
    CHECK(plan2.selectedIds.size() == 3);      // must + a + b
    CHECK_NEAR(plan2.totalBenefit, 64.0, 1e-12);
    CHECK(plan2.totalDurationMin == 70);

    const auto infeasible = planMaintenance(withMandatory, 5);
    CHECK(!infeasible.feasible);
    CHECK(hasCode(infeasible.issues, "service.maintenance_infeasible"));
    CHECK(infeasible.selectedIds.size() == 1);  // mandatory shown anyway

    const auto guard = planMaintenance(tasks, 200001);
    CHECK(hasCode(guard.issues, "service.maintenance_guard"));
    CHECK(guard.selectedIds.empty());

    const auto rma = analyseRmaPipeline(
        {{"intake", 20, 10}, {"repair", 30, 5}, {"ship", 5, 10}});
    CHECK_NEAR(rma.totalLeadDays, 8.5, 1e-12);  // 2 + 6 + 0.5 (Little)
    CHECK(rma.bottleneckStage == "repair");
    CHECK_NEAR(rma.bottleneckPerDay, 5.0, 1e-12);
    CHECK_NEAR(rma.totalWip, 55.0, 1e-12);
    const auto badRma = analyseRmaPipeline({{"x", 1, 0}});
    CHECK(hasCode(badRma.issues, "service.rma_stage"));
    CHECK(hasCode(analyseRmaPipeline({}).issues, "service.rma_empty"));
}

int main() {
    testCardLoad();
    testModuleMap();
    testGridAndChains();
    testFailureImpact();
    testFrustum();
    testMotionToPhoton();
    testAnamorphic();
    testVolumeGamut();
    testPrioritise();
    testSchedule();
    testWarrantyStatsDowntime();
    testMaintenanceRma();
    std::cout << "led9: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}
