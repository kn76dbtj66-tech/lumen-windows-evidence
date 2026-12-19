// LUMEN patch3 tests: constrained planner, array clone/permutation/group
// swap, fixture & rig exchange, optimal conflict solver.
// Standalone: g++ -std=c++20 -Iinclude src/core/fixture.cpp src/patch2/*.cpp
//             src/patch3/*.cpp tests/patch3/main.cpp -o /tmp/patch3_tests
#include "lumen/patch3/patch3.hpp"

#include <chrono>
#include <cmath>
#include <iostream>
#include <map>
#include <set>

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif

using namespace lumen::patch3;
namespace patch2 = lumen::patch2;
using lumen::core::FixtureInstance;
using lumen::core::PatchManager;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (std::abs(_a - _b) > (eps)) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << "\n"; } } while (0)

static PatchedFixture fx(int id, int universe, int address, int footprint,
                         std::string name = "", std::string profile = "generic-spot",
                         std::string mode = "standard") {
    return PatchedFixture{id, name.empty() ? "F" + std::to_string(id) : name, profile, mode,
                          universe, address, footprint};
}
static PatchManager makeManager() {
    PatchManager manager;
    manager.addProfile(lumen::core::makeDimmerProfile());     // 1 slot
    manager.addProfile(lumen::core::makeRgbwProfile());       // 5 / 4 slots
    manager.addProfile(lumen::core::makeMovingHeadProfile()); // 11 slots
    return manager;
}
static bool hasIssue(const std::vector<Issue>& issues, const std::string& code) {
    for (const auto& i : issues)
        if (i.code == code) return true;
    return false;
}
static bool placementsClean(const CandidatePlan& plan,
                            const std::vector<PatchedFixture>& existing) {
    auto all = existing;
    int id = 100000;
    for (const auto& p : plan.placements) all.push_back(p.toPatched(id++));
    return patch2::detectConflicts(all).clean();
}

// ------------------------------------------------------------------ planner
static void testPlannerConstraints() {
    // Pinned + allowed/forbidden + preferred.
    PlanItem3 pinned;
    pinned.name = "Key";
    pinned.footprint = 11;
    pinned.count = 3;
    pinned.pinnedUniverse = 2;
    pinned.pinnedAddress = 101;
    PlanItem3 restricted;
    restricted.name = "Side";
    restricted.footprint = 5;
    restricted.count = 4;
    restricted.allowedUniverses = {3};
    restricted.preferredUniverse = 3;
    PlanItem3 banned;
    banned.name = "Back";
    banned.footprint = 5;
    banned.count = 2;
    banned.forbiddenUniverses = {1, 2, 3};
    const auto result = planConstrained({pinned, restricted, banned}, {});
    CHECK(result.ok);
    CHECK(result.best.complete());
    CHECK(placementsClean(result.best, {}));
    int pinnedSeen = 0;
    for (const auto& p : result.best.placements) {
        if (p.itemIndex == 0) {
            ++pinnedSeen;
            CHECK(p.universe == 2);
            if (p.copyIndex == 0) CHECK(p.address == 101 && p.pinned);
        }
        if (p.itemIndex == 1) CHECK(p.universe == 3 && !p.preferredMiss);
        if (p.itemIndex == 2) CHECK(p.universe > 3);
    }
    CHECK(pinnedSeen == 3);
    CHECK(result.candidatesTried == 20);
    CHECK(!result.alternatives.empty());
    CHECK(result.alternatives[0].score.total == result.best.score.total);

    // Pinned onto an occupied slot: unplaced with a reason naming the pin.
    const auto blocked = planConstrained({pinned}, {fx(1, 2, 105, 11)});
    CHECK(!blocked.ok);
    CHECK(!blocked.best.unplaced.empty());
    CHECK(blocked.best.unplaced[0].reason.find("pinned") != std::string::npos);

    // Invalid item reported, never silently dropped.
    PlanItem3 bad;
    bad.name = "Bad";
    bad.footprint = 0;
    bad.count = 2;
    const auto invalid = planConstrained({bad}, {});
    CHECK(!invalid.ok);
    CHECK(hasIssue(invalid.issues, "invalid-item"));
    CHECK(invalid.best.unplaced.size() == 2);
}

static void testPlannerBudgetsAndGroups() {
    // Power budget: 3 x 400 W fixtures, universe capped at 1000 W -> spill.
    PlanItem3 wash;
    wash.name = "Wash";
    wash.footprint = 5;
    wash.count = 3;
    wash.watts = 400;
    UniverseConstraint u1;
    u1.universe = 1;
    u1.maxWatts = 1000;
    const auto power = planConstrained({wash}, {}, {u1});
    CHECK(power.ok);
    CHECK(hasIssue(power.issues, "watts-planned-only"));
    std::map<int, double> watts;
    for (const auto& p : power.best.placements) watts[p.universe] += p.watts;
    for (const auto& [u, w] : watts) {
        (void)u;
        CHECK(w <= 1000.0);
    }
    CHECK(watts.size() >= 2);

    // Fixture-count budget incl. existing fixtures.
    UniverseConstraint capped;
    capped.universe = 1;
    capped.maxFixtures = 2;
    PlanItem3 dimmer;
    dimmer.name = "Dim";
    dimmer.footprint = 1;
    dimmer.count = 3;
    const auto counted = planConstrained({dimmer}, {fx(9, 1, 1, 1)}, {capped});
    CHECK(counted.ok);
    int inU1 = 0;
    for (const auto& p : counted.best.placements)
        if (p.universe == 1) ++inU1;
    CHECK(inU1 <= 1); // one existing + at most one planned

    // Keep-together group must not split; soft group split is scored.
    PlanItem3 a;
    a.name = "A";
    a.footprint = 300;
    a.group = "truss";
    a.groupTogether = true;
    PlanItem3 b = a;
    b.name = "B";
    b.footprint = 300; // 300+300 > 512: together impossible
    const auto together = planConstrained({a, b}, {});
    CHECK(!together.ok);
    CHECK(together.best.score.groupSplits == 0);
    b.footprint = 200; // fits together
    const auto fits = planConstrained({a, b}, {});
    CHECK(fits.ok);
    CHECK(fits.best.placements[0].universe == fits.best.placements[1].universe);

    // Reserved ranges and disabled universes are honoured.
    UniverseConstraint reserved;
    reserved.universe = 1;
    reserved.reserved = {SlotRange{1, 1, 500}};
    UniverseConstraint disabled;
    disabled.universe = 2;
    disabled.enabled = false;
    PlanItem3 item;
    item.name = "X";
    item.footprint = 11;
    const auto honoured = planConstrained({item}, {}, {reserved, disabled});
    CHECK(honoured.ok);
    CHECK(honoured.best.placements[0].universe != 2);
    if (honoured.best.placements[0].universe == 1)
        CHECK(honoured.best.placements[0].address > 500);
}

static void testPlannerExactAndPareto() {
    // Greedy first-fit in input order strands B; exact search finds the fit.
    UniverseConstraint small1;
    small1.universe = 1;
    small1.capacity = 10;
    UniverseConstraint small2 = small1;
    small2.universe = 2;
    PlanItem3 a;
    a.name = "A";
    a.footprint = 10;
    a.allowedUniverses = {1, 2};
    PlanItem3 b;
    b.name = "B";
    b.footprint = 10;
    b.allowedUniverses = {1};
    PlannerOptions3 options;
    options.allowNewUniverses = false;
    options.exactSearch = true;
    const auto result = planConstrained({a, b}, {}, {small1, small2}, options);
    CHECK(result.ok);
    CHECK(result.best.complete());
    CHECK(result.best.exact);
    CHECK(!result.best.truncated);
    for (const auto& p : result.best.placements) {
        if (p.itemIndex == 0) CHECK(p.universe == 2);
        if (p.itemIndex == 1) CHECK(p.universe == 1);
    }
    // Without exact search some heuristic ordering still solves it, but the
    // input-order first-fit candidate must show the stranded copy.
    PlannerOptions3 greedy;
    greedy.allowNewUniverses = false;
    greedy.strategies = {Strategy3::FirstFit};
    greedy.orderings = {Ordering3::Input};
    const auto greedyResult = planConstrained({a, b}, {}, {small1, small2}, greedy);
    CHECK(!greedyResult.ok);
    CHECK(greedyResult.best.unplaced.size() == 1);

    // Exact search over the copy limit is skipped loudly.
    PlanItem3 many;
    many.name = "M";
    many.footprint = 1;
    many.count = 30;
    PlannerOptions3 exactOptions;
    exactOptions.exactSearch = true;
    const auto skipped = planConstrained({many}, {}, {}, exactOptions);
    CHECK(hasIssue(skipped.issues, "exact-skipped"));

    // Pareto: a dominated candidate is dropped, duplicates collapse.
    CandidatePlan good, bad, twin;
    good.label = "good";
    good.score.universesUsed = 1;
    good.score.fragmentation = 0.1;
    bad.label = "bad";
    bad.score.universesUsed = 2;
    bad.score.fragmentation = 0.5;
    twin = good;
    twin.label = "twin";
    const auto front = paretoFront({good, bad, twin});
    CHECK(front.size() == 1);
    CHECK(front[0].label == "good");

    // scorePlacements agrees with the planner's own scoring.
    const auto rescored = scorePlacements(result.best.placements, 0, {}, {small1, small2});
    CHECK_NEAR(rescored.total, result.best.score.total, 1e-9);
}

static void testPlannerApply() {
    auto manager = makeManager();
    CHECK(manager.patch(FixtureInstance{1, "Existing", "generic-spot", "standard", 1, 1}).ok);
    PlanItem3 spot;
    spot.name = "Spot";
    spot.profileId = "generic-spot";
    spot.modeName = "standard";
    spot.footprint = 11;
    spot.count = 4;
    const auto result = planConstrained({spot}, patch2::snapshot(manager));
    CHECK(result.ok);
    const auto applied = applyConstrainedPlan(manager, result.best);
    CHECK(applied.ok);
    CHECK(applied.undoSteps == 1);
    CHECK(manager.fixtureCount() == 5);
    CHECK(manager.validate().empty());
    // Re-applying the same plan now collides with itself: refused, no change.
    const auto again = applyConstrainedPlan(manager, result.best, 100);
    CHECK(!again.ok);
    CHECK(manager.fixtureCount() == 5);
    // Partial plans need explicit opt-in.
    CandidatePlan partial = result.best;
    partial.unplaced.push_back({0, 9, "Ghost", "test"});
    CHECK(!applyConstrainedPlan(manager, partial, 200).ok);
    CHECK(applyConstrainedPlan(manager, partial, 200, true).ok == false); // slots taken
}

// -------------------------------------------------------------- clone/swap
static void testArrayClone() {
    const std::vector<PatchedFixture> fixtures = {fx(1, 1, 1, 11, "Pixel")};
    ArrayCloneOptions options;
    options.rows = 2;
    options.cols = 3;
    options.sourceIsFirstCell = true;
    const auto plan = planArrayClone(fixtures, 1, options);
    CHECK(plan.ok);
    CHECK(plan.entries.size() == 5);
    CHECK(plan.entries[0].name == "Pixel R1C2");
    std::set<int> ids;
    for (const auto& e : plan.entries) CHECK(ids.insert(e.newId).second);
    auto all = fixtures;
    for (const auto& e : plan.entries) all.push_back(e.toPatched());
    CHECK(patch2::detectConflicts(all).clean());

    // Universe per row, column-major fill, explicit ids.
    ArrayCloneOptions perRow;
    perRow.rows = 3;
    perRow.cols = 2;
    perRow.fill = ArrayFill::ColumnMajor;
    perRow.addressing = ArrayAddressing::UniversePerRow;
    perRow.startUniverse = 5;
    perRow.startAddress = 101;
    perRow.firstNewId = 100;
    perRow.idStep = 10;
    const auto rowPlan = planArrayClone(fixtures, 1, perRow);
    CHECK(rowPlan.ok);
    CHECK(rowPlan.entries.size() == 6);
    CHECK(rowPlan.entries[0].row == 1 && rowPlan.entries[0].col == 1);
    CHECK(rowPlan.entries[1].row == 2 && rowPlan.entries[1].col == 1);
    for (const auto& e : rowPlan.entries) CHECK(e.universe == 4 + e.row);
    CHECK(rowPlan.entries[0].newId == 100);
    CHECK(rowPlan.entries[1].newId == 110);

    // No room in the capped universe: incomplete, explained.
    ArrayCloneOptions cramped;
    cramped.rows = 1;
    cramped.cols = 60; // 60 x 11 slots > 512, one universe only
    cramped.maxUniverse = 1;
    const auto crampedPlan = planArrayClone(fixtures, 1, cramped);
    CHECK(!crampedPlan.ok);
    CHECK(hasIssue(crampedPlan.issues, "no-room"));

    CHECK(!planArrayClone(fixtures, 99).ok);
    CHECK(hasIssue(planArrayClone(fixtures, 99).issues, "source-missing"));

    // Manager apply is one atomic batch.
    auto manager = makeManager();
    CHECK(manager.patch(FixtureInstance{1, "Pixel", "generic-spot", "standard", 1, 1}).ok);
    const auto applied = applyArrayClone(manager, plan);
    CHECK(applied.ok && applied.undoSteps == 1);
    CHECK(manager.fixtureCount() == 6);
    CHECK(manager.validate().empty());
    CHECK(!applyArrayClone(manager, plan).ok); // stale: ids/slots taken
}

static void testPermutationAndGroupSwap() {
    std::vector<PatchedFixture> fixtures = {fx(1, 1, 1, 11), fx(2, 1, 12, 11), fx(3, 1, 23, 11),
                                            fx(4, 2, 1, 11)};
    const auto rotate = planRotateAddresses(fixtures, {1, 2, 3});
    CHECK(rotate.ok);
    CHECK(rotate.moves.size() == 3);
    auto rotated = fixtures;
    CHECK(applyPermutation(rotated, rotate).ok);
    CHECK(rotated[0].address == 12); // 1 takes 2's address
    CHECK(rotated[1].address == 23);
    CHECK(rotated[2].address == 1);
    CHECK(patch2::detectConflicts(rotated).clean());
    // Stale plan refused.
    CHECK(!applyPermutation(rotated, rotate).ok);

    // Non-bijection and footprint collision are refused in preview.
    CHECK(!planPermuteAddresses(fixtures, {{1, 2}, {2, 2}}).ok);
    std::vector<PatchedFixture> tight = {fx(1, 1, 1, 20), fx(2, 1, 21, 5), fx(3, 1, 26, 5)};
    const auto collide = planRotateAddresses(tight, {1, 2}); // 20 slots at 21 hits fixture 3
    CHECK(!collide.ok);
    CHECK(!collide.issues.empty());

    // Manager permutation reports honest undo steps (scratch parking).
    auto manager = makeManager();
    for (int i = 1; i <= 3; ++i)
        CHECK(manager.patch(FixtureInstance{i, "S" + std::to_string(i), "generic-spot",
                                            "standard", 1, 1 + (i - 1) * 11})
                  .ok);
    const auto managerPlan = planRotateAddresses(patch2::snapshot(manager), {1, 2, 3});
    const auto applied = applyPermutation(manager, managerPlan);
    CHECK(applied.ok);
    CHECK(applied.undoSteps == 6); // 2 per moved fixture
    CHECK(manager.fixture(1)->address == 12);
    CHECK(manager.validate().empty());

    // Group swap by name pairing, partial allowed.
    std::vector<PatchedFixture> rig = {fx(1, 1, 1, 11, "Left A"), fx(2, 1, 12, 11, "Left B"),
                                       fx(3, 1, 101, 11, "Right A"), fx(4, 1, 112, 11, "Right B")};
    GroupSwapOptions swapOptions;
    swapOptions.pairing = GroupPairing::ByName;
    const auto swap = planGroupSwap(rig, {2, 1}, {4, 3}, swapOptions);
    CHECK(swap.ok);
    CHECK(swap.pairs.size() == 2);
    CHECK(swap.pairs[0] == std::make_pair(1, 3));
    auto swapped = rig;
    CHECK(applyGroupSwap(swapped, swap).ok);
    CHECK(swapped[0].address == 101 && swapped[2].address == 1);
    CHECK(patch2::detectConflicts(swapped).clean());

    CHECK(!planGroupSwap(rig, {1, 2}, {3}).ok); // size mismatch
    GroupSwapOptions partial;
    partial.allowPartial = true;
    const auto partialSwap = planGroupSwap(rig, {1, 2}, {3}, partial);
    CHECK(partialSwap.ok && partialSwap.pairs.size() == 1);
    CHECK(!planGroupSwap(rig, {1, 2}, {2, 3}).ok); // overlap
}

// ----------------------------------------------------------------- exchange
static void testFullExchange() {
    std::vector<PatchedFixture> fixtures = {
        fx(1, 1, 1, 11, "Spot A"), fx(2, 1, 101, 5, "Wash B", "generic-rgbw", "5ch")};
    const auto preview = previewExchangeFixtures(fixtures, 1, 2);
    CHECK(preview.ok);
    CHECK(preview.footprintChanged);
    CHECK(preview.afterA.id == 2 && preview.afterA.address == 1);
    CHECK(preview.afterB.id == 1 && preview.afterB.address == 101);
    auto exchanged = fixtures;
    CHECK(applyExchangeFixtures(exchanged, 1, 2).ok);
    CHECK(patch2::detectConflicts(exchanged).clean());
    const auto* atOne = [&]{ for (auto& f: exchanged) if (f.id==1) return &f; return (PatchedFixture*)nullptr; }();
    CHECK(atOne && atOne->address == 101 && atOne->profileId == "generic-spot");

    // Exchange that would collide is refused.
    std::vector<PatchedFixture> tight = {fx(1, 1, 1, 5, "A", "generic-rgbw", "5ch"),
                                         fx(2, 1, 6, 5, "B", "generic-rgbw", "5ch"),
                                         fx(3, 1, 101, 11, "C")};
    CHECK(!previewExchangeFixtures(tight, 1, 3).ok); // 11 slots at 1 hits fixture 2
    CHECK(!previewExchangeFixtures(fixtures, 1, 1).ok);
    CHECK(!previewExchangeFixtures(fixtures, 1, 99).ok);

    // Manager exchange preserves group membership by id.
    auto manager = makeManager();
    CHECK(manager.patch(FixtureInstance{1, "Spot A", "generic-spot", "standard", 1, 1}).ok);
    CHECK(manager.patch(FixtureInstance{2, "Wash B", "generic-rgbw", "5ch", 1, 101}).ok);
    CHECK(manager.createGroup(1, "Front", {1}).ok);
    const auto applied = applyExchangeFixtures(manager, 1, 2);
    CHECK(applied.ok);
    CHECK(applied.undoSteps >= 3);
    CHECK(manager.fixture(1)->address == 101);
    CHECK(manager.fixture(1)->profileId == "generic-spot");
    CHECK(manager.fixture(2)->address == 1);
    CHECK(manager.group(1)->fixtureIds == std::vector<int>{1});
    CHECK(manager.validate().empty());
}

static void testRigExchange() {
    const std::vector<PatchedFixture> current = {fx(1, 1, 1, 11, "Spot 1"),
                                                 fx(2, 1, 12, 11, "Spot 2"),
                                                 fx(3, 1, 101, 5, "Wash 1", "generic-rgbw", "5ch")};
    // Incoming: same ids, fixture 2 grew to 20 slots (collides with nothing
    // at 12..31? fixture 3 is at 101, so it fits), fixture 3 gone, 4 added.
    const std::vector<PatchedFixture> incoming = {fx(1, 7, 1, 11, "Spot 1"),
                                                  fx(2, 7, 50, 20, "Spot 2 XL"),
                                                  fx(4, 7, 101, 11, "Spot 4")};
    const auto plan = planRigExchange(current, incoming);
    CHECK(plan.ok);
    CHECK(plan.removedIds == std::vector<int>{3});
    CHECK(plan.entries[0].toUniverse == 1 && plan.entries[0].toAddress == 1);
    CHECK(plan.entries[1].footprintDelta == 9);
    CHECK(plan.entries[1].toAddress == 12 && !plan.entries[1].relocated);
    CHECK(plan.entries[2].matchedCurrentId == 0 && plan.entries[2].placed());
    CHECK(plan.remaining.clean());
    CHECK(hasIssue(plan.issues, "fixture-removed"));
    CHECK(hasIssue(plan.issues, "fixture-added"));

    // Growth that collides with the next slot relocates (or fails if banned).
    const std::vector<PatchedFixture> grown = {fx(1, 1, 1, 11), fx(2, 1, 12, 11)};
    const std::vector<PatchedFixture> bigger = {fx(1, 1, 1, 20), fx(2, 1, 12, 11)};
    const auto relocated = planRigExchange(grown, bigger);
    CHECK(relocated.ok);
    bool anyRelocated = false;
    for (const auto& e : relocated.entries) anyRelocated = anyRelocated || e.relocated;
    CHECK(anyRelocated);
    CHECK(relocated.remaining.clean());
    RigExchangeOptions noRelocate;
    noRelocate.allowRelocate = false;
    CHECK(!planRigExchange(grown, bigger, noRelocate).ok);

    // Match by name and by type; keep current names.
    const std::vector<PatchedFixture> renamed = {fx(10, 3, 1, 11, "Spot 2"),
                                                 fx(11, 3, 50, 11, "Spot 1")};
    RigExchangeOptions byName;
    byName.match = ExchangeMatch::ByName;
    const auto namePlan = planRigExchange(current, renamed, byName);
    CHECK(namePlan.entries[0].matchedCurrentId == 2);
    CHECK(namePlan.entries[0].toAddress == 12);
    CHECK(namePlan.entries[1].matchedCurrentId == 1);

    RigExchangeOptions byType;
    byType.match = ExchangeMatch::ByTypeThenOrder;
    byType.keepCurrentNames = true;
    const std::vector<PatchedFixture> typed = {fx(20, 1, 1, 5, "New Wash", "generic-rgbw", "5ch")};
    const auto typePlan = planRigExchange(current, typed, byType);
    CHECK(typePlan.entries[0].matchedCurrentId == 3);
    CHECK(typePlan.entries[0].name == "Wash 1");
    CHECK(typePlan.entries[0].toAddress == 101);

    // Manager apply: resulting patch lands, groups survive for kept ids.
    auto manager = makeManager();
    CHECK(manager.patch(FixtureInstance{1, "Spot 1", "generic-spot", "standard", 1, 1}).ok);
    CHECK(manager.patch(FixtureInstance{2, "Spot 2", "generic-spot", "standard", 1, 12}).ok);
    CHECK(manager.patch(FixtureInstance{3, "Wash 1", "generic-rgbw", "5ch", 1, 101}).ok);
    CHECK(manager.createGroup(1, "Spots", {1, 2, 3}).ok);
    const std::vector<PatchedFixture> swapIn = {fx(1, 1, 1, 11, "Spot 1"),
                                                fx(2, 1, 12, 11, "Spot 2")};
    const auto swapPlan = planRigExchange(patch2::snapshot(manager), swapIn);
    CHECK(swapPlan.ok);
    const auto applied = applyRigExchange(manager, swapPlan);
    CHECK(applied.ok);
    CHECK(manager.fixtureCount() == 2);
    CHECK(manager.fixture(3) == nullptr);
    CHECK(manager.validate().empty());
    const auto& members = manager.group(1)->fixtureIds;
    CHECK(std::find(members.begin(), members.end(), 1) != members.end());
    CHECK(std::find(members.begin(), members.end(), 3) == members.end());
}

// ------------------------------------------------------------------- solver
static void testSolverBasics() {
    // Clean patch: no moves, optimal, zero cost.
    const auto clean = solveConflicts({fx(1, 1, 1, 11), fx(2, 1, 12, 11)});
    CHECK(clean.ok && clean.optimal && clean.moves.empty());
    CHECK_NEAR(clean.totalCost, 0.0, 1e-9);

    // Simple overlap: cheapest repair moves one fixture by the overlap.
    const std::vector<PatchedFixture> overlap = {fx(1, 1, 1, 11), fx(2, 1, 6, 11)};
    const auto solved = solveConflicts(overlap);
    CHECK(solved.ok && solved.optimal);
    CHECK(solved.moves.size() == 1);
    CHECK(solved.remaining.clean());
    // Move fixture 2 to 12: cost 10 + 6; move fixture 1 anywhere costs more
    // (to 17 would collide; universe change 35). Optimum is 16.
    CHECK_NEAR(solved.totalCost, 16.0, 1e-9);
    CHECK(solved.moves[0].fixtureId == 2 && solved.moves[0].toAddress == 12);
    CHECK(solved.alternatives.size() >= 2);
    for (std::size_t i = 1; i < solved.alternatives.size(); ++i)
        CHECK(solved.alternatives[i].totalCost >= solved.alternatives[i - 1].totalCost);

    // Locked fixture never moves; the other one does.
    SolverOptions locked;
    locked.lockedIds = {2};
    const auto lockedSolved = solveConflicts(overlap, locked);
    CHECK(lockedSolved.ok);
    CHECK(lockedSolved.moves.size() == 1 && lockedSolved.moves[0].fixtureId == 1);

    // Both locked and overlapping: honestly infeasible.
    SolverOptions bothLocked;
    bothLocked.lockedIds = {1, 2};
    const auto infeasible = solveConflicts(overlap, bothLocked);
    CHECK(!infeasible.ok);
    CHECK(hasIssue(infeasible.issues, "no-solution"));
    CHECK(infeasible.remaining.errorCount > 0);

    // Out of bounds and invalid universe are repaired.
    const auto oob = solveConflicts({fx(1, 1, 510, 11), fx(2, 0, 1, 11)});
    CHECK(oob.ok);
    CHECK(oob.remaining.clean());

    // Universe change forbidden: repair stays in-universe.
    SolverOptions stay;
    stay.allowUniverseChange = false;
    const auto stayed = solveConflicts(overlap, stay);
    CHECK(stayed.ok);
    for (const auto& m : stayed.moves) CHECK(m.toUniverse == 1);

    // Alignment honoured for relocations.
    SolverOptions aligned;
    aligned.alignment = 16;
    const auto alignedSolved = solveConflicts(overlap, aligned);
    CHECK(alignedSolved.ok);
    for (const auto& m : alignedSolved.moves) CHECK((m.toAddress - 1) % 16 == 0);
}

static void testSolverDuplicatesAndUnknown() {
    // Duplicate ids renumbered to the smallest free id; overlap also fixed.
    const std::vector<PatchedFixture> dup = {fx(1, 1, 1, 11), fx(1, 1, 6, 11), fx(2, 1, 101, 11)};
    const auto solved = solveConflicts(dup);
    CHECK(solved.ok);
    CHECK(solved.renumberings.size() == 1);
    CHECK(solved.renumberings[0].oldId == 1 && solved.renumberings[0].newId == 3);
    CHECK(solved.remaining.clean());
    std::set<int> ids;
    for (const auto& f : solved.repaired) CHECK(ids.insert(f.id).second);

    SolverOptions noRenumber;
    noRenumber.renumberDuplicates = false;
    const auto refused = solveConflicts(dup, noRenumber);
    CHECK(!refused.ok);
    CHECK(refused.remaining.errorCount > 0);

    // Unknown footprint: reported, never guessed, plan not ok.
    const auto unknown = solveConflicts({fx(1, 1, 1, 0), fx(2, 1, 1, 11)});
    CHECK(!unknown.ok);
    CHECK(hasIssue(unknown.issues, "unknown-footprint"));
}

static void testSolverBeatsGreedyAndApplies() {
    // Three mutually overlapping fixtures: solver cost <= greedy repair cost.
    std::vector<PatchedFixture> messy;
    for (int i = 1; i <= 6; ++i) messy.push_back(fx(i, 1, 1 + (i - 1) * 5, 11));
    const auto solved = solveConflicts(messy);
    CHECK(solved.ok && solved.optimal);
    CHECK(solved.remaining.clean());
    const auto greedy = patch2::suggestResolutions(messy);
    double greedyCost = 0.0;
    for (const auto& r : greedy.resolutions)
        greedyCost += relocationCost(r.fromUniverse, r.fromAddress, r.toUniverse, r.toAddress);
    CHECK(solved.totalCost <= greedyCost + 1e-9);

    // Determinism.
    const auto again = solveConflicts(messy);
    CHECK_NEAR(again.totalCost, solved.totalCost, 1e-9);
    CHECK(again.moves.size() == solved.moves.size());

    // Manager apply (moves only; manager patches cannot hold duplicates).
    auto manager = makeManager();
    CHECK(manager.patch(FixtureInstance{1, "A", "generic-spot", "standard", 1, 1}).ok);
    CHECK(manager.patch(FixtureInstance{2, "B", "generic-spot", "standard", 1, 12}).ok);
    // Hand-build a solver plan that moves fixture 2 (as if repairing import).
    SolverPlan manual;
    manual.ok = true;
    manual.moves.push_back(SolverMove{2, 0, 1, 12, 1, 101, 0.0, "overlap"});
    const auto applied = applySolverPlan(manager, manual);
    CHECK(applied.ok);
    CHECK(applied.undoSteps == 2);
    CHECK(manager.fixture(2)->address == 101);
    SolverPlan notOk;
    CHECK(!applySolverPlan(manager, notOk).ok);
}

static void testPerfSmoke() {
    // 500-fixture planning + 200-fixture conflict solve timing (printed).
    PlanItem3 item;
    item.name = "Unit";
    item.footprint = 11;
    item.count = 500;
    const auto start = std::chrono::steady_clock::now();
    const auto result = planConstrained({item}, {});
    const auto mid = std::chrono::steady_clock::now();
    CHECK(result.ok);
    std::vector<PatchedFixture> messy;
    for (int i = 1; i <= 60; ++i) messy.push_back(fx(i, 1, 1 + (i % 10) * 5, 11));
    SolverOptions options;
    options.nodeBudget = 20000;
    const auto solved = solveConflicts(messy, options);
    const auto end = std::chrono::steady_clock::now();
    std::cout << "perf: plan500 "
              << std::chrono::duration_cast<std::chrono::milliseconds>(mid - start).count()
              << " ms, solve60 "
              << std::chrono::duration_cast<std::chrono::milliseconds>(end - mid).count()
              << " ms (ok=" << solved.ok << ", optimal=" << solved.optimal
              << ", nodes=" << solved.nodesExplored << ")\n";
}

int main() {
    testPlannerConstraints();
    testPlannerBudgetsAndGroups();
    testPlannerExactAndPareto();
    testPlannerApply();
    testArrayClone();
    testPermutationAndGroupSwap();
    testFullExchange();
    testRigExchange();
    testSolverBasics();
    testSolverDuplicatesAndUnknown();
    testSolverBeatsGreedyAndApplies();
    testPerfSmoke();
    std::cout << "patch3: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
