// LUMEN patch2 tests: universe planning, address conflicts, clone, swap.
// Self-contained harness (no gtest), same style as tests/finder2.
// Build: g++ -std=c++20 -Iinclude src/core/fixture.cpp src/patch2/*.cpp
//        tests/patch2/main.cpp -o /tmp/patch2_tests
#include "lumen/patch2/patch2.hpp"

#include <chrono>
#include <cmath>
#include <iostream>
#include <set>

// PlanItem aggregates rely on member defaults for trailing fields.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif

using namespace lumen::patch2;
using lumen::core::FixtureInstance;
using lumen::core::PatchManager;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (std::abs(_a - _b) > (eps)) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

static PatchedFixture fx(int id, int universe, int address, int footprint,
                         std::string name = "") {
    return PatchedFixture{id, name.empty() ? "F" + std::to_string(id) : name,
                          "generic-spot", "standard", universe, address, footprint};
}

static PatchManager makeManager() {
    PatchManager manager;
    manager.addProfile(lumen::core::makeDimmerProfile());
    manager.addProfile(lumen::core::makeRgbwProfile());
    manager.addProfile(lumen::core::makeMovingHeadProfile()); // 11 slots
    return manager;
}

static bool placementsConflictFree(const PlanResult& plan,
                                   const std::vector<PatchedFixture>& existing) {
    auto all = existing;
    int id = 100000;
    for (const auto& p : plan.placements)
        all.push_back(PatchedFixture{id++, p.name, p.profileId, p.modeName, p.universe,
                                     p.address, p.footprint});
    return detectConflicts(all).clean();
}

// ------------------------------------------------------------------- common
static void testCommon() {
    SlotRange range{2, 101, 116};
    CHECK(range.size() == 16);
    CHECK(range.toString() == "U2.101-116");
    CHECK(SlotRange({1, 5, 5}).toString() == "U1.5");
    CHECK(range.overlaps(SlotRange{2, 116, 120}));
    CHECK(!range.overlaps(SlotRange{3, 101, 116}));
    auto shared = range.intersection(SlotRange{2, 110, 200});
    CHECK(shared && shared->start == 110 && shared->end == 116);
    CHECK(!range.intersection(SlotRange{2, 117, 120}));

    std::vector<PatchedFixture> fixtures{fx(1, 1, 1, 10), fx(2, 1, 21, 10), fx(3, 2, 1, 512)};
    auto freeBlocks = freeRanges(fixtures, 1);
    CHECK(freeBlocks.size() == 2);
    CHECK(freeBlocks[0].start == 11 && freeBlocks[0].end == 20);
    CHECK(freeBlocks[1].start == 31 && freeBlocks[1].end == 512);
    CHECK(freeRanges(fixtures, 2).empty());
    CHECK(findFreeAddress(fixtures, 1, 10) == 11);
    CHECK(findFreeAddress(fixtures, 1, 11) == 31);
    CHECK(findFreeAddress(fixtures, 1, 10, 16) == 33); // aligned: 1,17,33...
    CHECK(findFreeAddress(fixtures, 1, 513) == -1);
    CHECK(findFreeAddress(fixtures, 1, 10, 1, 512, {}, 1) == 1); // ignore self
    CHECK(rangeIsFree(fixtures, SlotRange{1, 11, 20}));
    CHECK(!rangeIsFree(fixtures, SlotRange{1, 20, 25}));
    CHECK(rangeIsFree(fixtures, SlotRange{1, 1, 10}, 1));

    auto stats = universeStats(fixtures, 1);
    CHECK(stats.fixtureCount == 2);
    CHECK(stats.usedSlots == 20);
    CHECK(stats.freeSlots == 492);
    CHECK(stats.largestFreeBlock == 482);
    CHECK_NEAR(stats.utilization, 20.0 / 512.0, 1e-9);
    CHECK_NEAR(stats.fragmentation, 1.0 - 482.0 / 492.0, 1e-9);
    auto reserved = universeStats(fixtures, 1, 512, {SlotRange{1, 11, 20}});
    CHECK(reserved.reservedSlots == 10);
    CHECK(reserved.freeSlots == 482);
    CHECK(reserved.fragmentation == 0.0);

    auto report = loadReport(fixtures);
    CHECK(report.size() == 2 && report[0].universe == 1 && report[1].universe == 2);
    CHECK(report[1].utilization == 1.0 && report[1].fragmentation == 0.0);
}

// ----------------------------------------------------------------- planning
static void testPlanningBasic() {
    std::vector<PlanItem> items{
        {"Spot", "generic-spot", "standard", 11, 4},
        {"Wash", "generic-rgbw", "5ch", 5, 2},
    };
    PlanResult plan = planUniverses(items, {});
    CHECK(plan.ok);
    CHECK(plan.placements.size() == 6);
    CHECK(plan.placements[0].name == "Spot 1");
    CHECK(plan.placements[0].universe == 1 && plan.placements[0].address == 1);
    CHECK(plan.placements[1].address == 12);
    CHECK(plan.placements[3].address == 34);
    CHECK(plan.placements[4].name == "Wash 1" && plan.placements[4].address == 45);
    CHECK(plan.placements[5].address == 50);
    CHECK(plan.stats.size() == 1 && plan.stats[0].usedSlots == 54);
    CHECK(placementsConflictFree(plan, {}));
    CHECK(plan.explain().find("6 placed") != std::string::npos);

    // Existing occupancy + reserved ranges are respected.
    std::vector<PatchedFixture> existing{fx(1, 1, 1, 100)};
    std::vector<UniverseSpec> specs{UniverseSpec{1, "FOH", 512, {SlotRange{1, 201, 300}}, true}};
    PlanResult plan2 = planUniverses({{"Spot", "", "", 11, 3}}, existing, specs);
    CHECK(plan2.ok);
    CHECK(plan2.placements[0].address == 101);
    CHECK(plan2.stats[0].label == "FOH");
    CHECK(plan2.stats[0].reservedSlots == 100);
    CHECK(placementsConflictFree(plan2, existing));

    // Alignment and gap.
    PlanItem aligned{"Pixel", "", "", 3, 3, 0, 16, 2, ""};
    PlanResult plan3 = planUniverses({aligned}, {});
    CHECK(plan3.ok);
    CHECK(plan3.placements[0].address == 1);
    CHECK(plan3.placements[1].address == 17);
    CHECK(plan3.placements[2].address == 33);
}

static void testPlanningStrategies() {
    // U1 has a tight 20-slot hole, U2 is empty: best-fit takes the hole,
    // first-fit also finds U1 first, balanced-load prefers empty U2.
    std::vector<PatchedFixture> existing{fx(1, 1, 1, 100), fx(2, 1, 121, 392), fx(3, 2, 500, 13)};
    PlanItem item{"Spot", "", "", 16, 1};

    PlanOptions best; best.strategy = PlanStrategy::BestFit;
    PlanResult bestPlan = planUniverses({item}, existing, {}, best);
    CHECK(bestPlan.ok && bestPlan.placements[0].universe == 1);
    CHECK(bestPlan.placements[0].address == 101);

    PlanOptions balanced; balanced.strategy = PlanStrategy::BalancedLoad;
    PlanResult balancedPlan = planUniverses({item}, existing, {}, balanced);
    CHECK(balancedPlan.ok && balancedPlan.placements[0].universe == 2);
    CHECK(balancedPlan.placements[0].address == 1);

    // Preferred universe beats strategy; strict preferred refuses to spill.
    PlanItem preferred{"Spot", "", "", 16, 1, 2};
    PlanResult prefPlan = planUniverses({preferred}, existing, {}, best);
    CHECK(prefPlan.ok && prefPlan.placements[0].universe == 2);
    PlanItem tooBigForU1{"Wall", "", "", 100, 1, 1};
    PlanOptions strict; strict.strictPreferred = true;
    PlanResult strictPlan = planUniverses({tooBigForU1}, existing, {}, strict);
    CHECK(!strictPlan.ok && strictPlan.unplaced.size() == 1);
    PlanResult spillPlan = planUniverses({tooBigForU1}, existing, {}, PlanOptions{});
    CHECK(spillPlan.ok && spillPlan.placements[0].universe == 2);
}

static void testPlanningOverflowAndGroups() {
    // Spill into new universes; cap stops the planner honestly.
    PlanResult spill = planUniverses({{"Wall", "", "", 300, 3}}, {});
    CHECK(spill.ok && spill.placements.size() == 3);
    CHECK(spill.placements[0].universe == 1 && spill.placements[1].universe == 2);
    CHECK(spill.placements[2].universe == 3);
    PlanOptions capped; capped.maxUniverses = 2;
    PlanResult cappedPlan = planUniverses({{"Wall", "", "", 300, 3}}, {}, {}, capped);
    CHECK(!cappedPlan.ok && cappedPlan.unplaced.size() == 1);
    PlanOptions noNew; noNew.allowNewUniverses = false;
    PlanResult noNewPlan = planUniverses({{"Wall", "", "", 300, 2}},
                                         {fx(1, 1, 1, 10)}, {}, noNew);
    CHECK(!noNewPlan.ok && noNewPlan.placements.size() == 1);

    // Invalid items are reported, never silently dropped.
    PlanResult invalid = planUniverses({{"Bad", "", "", 0, 2}, {"Huge", "", "", 600, 1}}, {});
    CHECK(!invalid.ok && invalid.unplaced.size() == 3);
    CHECK(!invalid.issues.empty());

    // Group affinity: second group member follows the first; strict groups
    // refuse to split when the home universe fills up.
    std::vector<PatchedFixture> existing{fx(1, 1, 1, 480)}; // 32 free in U1
    std::vector<PlanItem> grouped{{"A", "", "", 16, 1, 0, 1, 0, "truss"},
                                  {"B", "", "", 16, 1, 0, 1, 0, "truss"},
                                  {"C", "", "", 16, 1, 0, 1, 0, "truss"}};
    PlanResult groupPlan = planUniverses(grouped, existing);
    CHECK(groupPlan.ok);
    CHECK(groupPlan.placements[0].universe == 1 && groupPlan.placements[1].universe == 1);
    CHECK(groupPlan.placements[2].universe == 2); // spilled, with a warning
    bool spillWarned = false;
    for (const auto& issue : groupPlan.issues) spillWarned |= issue.code == "group-spill";
    CHECK(spillWarned);
    PlanOptions strictGroups; strictGroups.strictGroups = true;
    PlanResult strictPlan = planUniverses(grouped, existing, {}, strictGroups);
    CHECK(!strictPlan.ok && strictPlan.unplaced.size() == 1);

    // Disabled universe specs are skipped.
    std::vector<UniverseSpec> specs{UniverseSpec{1, "off", 512, {}, false},
                                    UniverseSpec{2, "on", 512, {}, true}};
    PlanOptions noNew2; noNew2.allowNewUniverses = false;
    PlanResult specPlan = planUniverses({{"Spot", "", "", 11, 1}}, {}, specs, noNew2);
    CHECK(specPlan.ok && specPlan.placements[0].universe == 2);

    // Partial-capacity universe.
    std::vector<UniverseSpec> partial{UniverseSpec{1, "half", 100, {}, true}};
    PlanResult partialPlan = planUniverses({{"Wall", "", "", 60, 2}}, {}, partial, noNew2);
    CHECK(!partialPlan.ok && partialPlan.placements.size() == 1);
}

static void testEstimateAndDefrag() {
    auto estimate = estimateUniverses({{"A", "", "", 300, 3}});
    CHECK(estimate.totalSlots == 900);
    CHECK(estimate.lowerBound == 2);          // ceil(900/512)
    CHECK(estimate.firstFitDecreasing == 3);  // no two 300s share a universe
    CHECK(estimateUniverses({}).lowerBound == 0);

    std::vector<PatchedFixture> fixtures{fx(1, 1, 50, 10), fx(2, 1, 100, 10), fx(3, 1, 200, 10),
                                         fx(4, 2, 1, 10)};
    DefragPlan defrag = defragUniverse(fixtures, 1);
    CHECK(defrag.ok && defrag.moves.size() == 3);
    CHECK(defrag.moves[0].toAddress == 1 && defrag.moves[1].toAddress == 11);
    CHECK(defrag.moves[2].toAddress == 21);
    CHECK(defrag.fragmentationAfter == 0.0);
    CHECK(defrag.fragmentationBefore > 0.0);
    CHECK(defrag.explain().find("3 move(s)") != std::string::npos);

    // Already packed: no moves. Unknown footprint: error, no moves trusted.
    CHECK(defragUniverse({fx(1, 1, 1, 10), fx(2, 1, 11, 10)}, 1).moves.empty());
    DefragPlan unknown = defragUniverse({fx(1, 1, 1, 0)}, 1);
    CHECK(!unknown.ok && !unknown.issues.empty());
}

static void testApplyPlan() {
    PatchManager manager = makeManager();
    CHECK(manager.patch(FixtureInstance{10, "Existing", "generic-spot", "standard", 1, 1}).ok);
    PlanResult plan = planUniverses({{"Spot", "generic-spot", "standard", 11, 2},
                                     {"Wash", "generic-rgbw", "5ch", 5, 1}},
                                    snapshot(manager));
    CHECK(plan.ok);
    OpResult applied = applyPlan(manager, plan);
    CHECK(applied.ok && applied.undoSteps == 1);
    CHECK(manager.fixtureCount() == 4);
    CHECK(manager.fixture(11) && manager.fixture(11)->address == 12);
    CHECK(manager.fixture(13) && manager.fixture(13)->name == "Wash");
    CHECK(manager.validate().empty());
    CHECK(manager.undo()); // one step removes the whole plan
    CHECK(manager.fixtureCount() == 1);
    CHECK(manager.redo());
    CHECK(manager.fixtureCount() == 4);

    // Footprint mismatch / unknown profile fail before patching anything.
    PlanResult bad;
    bad.placements.push_back(Placement{0, 0, "Ghost", "no-such", "mode", 1, 200, 11});
    OpResult failed = applyPlan(manager, bad);
    CHECK(!failed.ok && manager.fixtureCount() == 4);
    PlanResult mismatched;
    mismatched.placements.push_back(Placement{0, 0, "Spot X", "generic-spot", "standard", 1, 200, 99});
    CHECK(!applyPlan(manager, mismatched).ok && manager.fixtureCount() == 4);
}

// ---------------------------------------------------------------- conflicts
static void testConflicts() {
    std::vector<PatchedFixture> fixtures{
        fx(1, 1, 1, 16, "Spot A"), fx(2, 1, 10, 16, "Spot B"),   // overlap 10-16
        fx(3, 1, 100, 8, "Spot A"),                              // duplicate name
        fx(3, 2, 1, 8, "Other"),                                 // duplicate id
        fx(4, 1, 510, 8),                                        // out of bounds
        fx(5, 0, 1, 8),                                         // invalid universe
        fx(6, 1, 200, 0),                                       // unknown footprint
        fx(7, 1, 300, 8), fx(8, 1, 300, 8),                     // same start address
    };
    ConflictReport report = detectConflicts(fixtures);
    CHECK(!report.clean());
    CHECK(report.ofKind(ConflictKind::Overlap).size() == 2);
    CHECK(report.ofKind(ConflictKind::DuplicateId).size() == 1);
    CHECK(report.ofKind(ConflictKind::DuplicateName).size() == 1);
    CHECK(report.ofKind(ConflictKind::OutOfBounds).size() == 1);
    CHECK(report.ofKind(ConflictKind::InvalidUniverse).size() == 1);
    CHECK(report.ofKind(ConflictKind::UnknownFootprint).size() == 1);
    CHECK(report.warningCount == 1);
    CHECK(report.errorCount == 6);
    // Errors first.
    CHECK(report.conflicts.front().severity == Severity::Error);
    CHECK(report.conflicts.back().severity == Severity::Warning);
    const Conflict overlap = report.ofKind(ConflictKind::Overlap).front();
    CHECK(overlap.range && overlap.range->start == 10 && overlap.range->end == 16);
    CHECK(overlap.fixtureIds == std::vector<int>({1, 2}));
    bool sameStart = false;
    for (const auto& c : report.ofKind(ConflictKind::Overlap))
        sameStart |= c.message.find("same start address") != std::string::npos;
    CHECK(sameStart);
    CHECK(report.explain().find("6 error(s)") != std::string::npos);

    CHECK(detectConflicts({fx(1, 1, 1, 16), fx(2, 1, 17, 16), fx(3, 2, 1, 16)}).clean());
    CHECK(detectConflicts({}).clean());
    CHECK(detectConflicts({}).explain().find("No address conflicts") != std::string::npos);
}

static void testResolutions() {
    // Overlap: lower id stays, higher id moves to nearest free (17).
    std::vector<PatchedFixture> fixtures{fx(1, 1, 1, 16), fx(2, 1, 10, 16)};
    ResolutionPlan plan = suggestResolutions(fixtures);
    CHECK(plan.ok && plan.resolutions.size() == 1);
    CHECK(plan.resolutions[0].fixtureId == 2);
    CHECK(plan.resolutions[0].toUniverse == 1 && plan.resolutions[0].toAddress == 17);
    CHECK(plan.resolutions[0].distance == 7);
    CHECK(detectConflicts(plan.repaired).clean());
    CHECK(plan.explain().find("conflict-free") != std::string::npos);

    // Out of bounds pulls back inside; invalid universe lands in U1.
    ResolutionPlan oob = suggestResolutions({fx(1, 1, 510, 8), fx(2, 0, 1, 8)});
    CHECK(oob.ok && oob.resolutions.size() == 2);
    CHECK(detectConflicts(oob.repaired).clean());

    // Full universe: spill to the next universe when allowed, fail honestly
    // when not.
    std::vector<PatchedFixture> full{fx(1, 1, 1, 512), fx(2, 1, 1, 16)};
    ResolutionPlan spill = suggestResolutions(full);
    CHECK(spill.ok && spill.resolutions[0].toUniverse == 2);
    CHECK(spill.resolutions[0].distance == -1);
    ResolutionOptions noSpill; noSpill.allowUniverseChange = false;
    ResolutionPlan stuck = suggestResolutions(full, noSpill);
    CHECK(!stuck.ok && !stuck.remaining.clean());

    // Duplicate ids / unknown footprints cannot be auto-repaired.
    ResolutionPlan dup = suggestResolutions({fx(1, 1, 1, 8), fx(1, 1, 100, 8), fx(2, 1, 200, 0)});
    CHECK(!dup.ok);
    CHECK(dup.remaining.ofKind(ConflictKind::DuplicateId).size() == 1);
    CHECK(dup.remaining.ofKind(ConflictKind::UnknownFootprint).size() == 1);

    // Alignment is honored for relocated fixtures.
    ResolutionOptions aligned; aligned.alignment = 16;
    ResolutionPlan alignedPlan = suggestResolutions({fx(1, 1, 1, 16), fx(2, 1, 10, 16)}, aligned);
    CHECK(alignedPlan.ok && alignedPlan.resolutions[0].toAddress == 17);

    // Apply resolutions to a live manager whose patch was forced via setState.
    PatchManager manager = makeManager();
    manager.setState({FixtureInstance{1, "A", "generic-spot", "standard", 1, 1},
                      FixtureInstance{2, "B", "generic-spot", "standard", 1, 5}},
                     {});
    ResolutionPlan repair = suggestResolutions(snapshot(manager));
    CHECK(repair.ok);
    OpResult applied = applyResolutions(manager, repair.resolutions);
    CHECK(applied.ok);
    CHECK(manager.fixture(2)->address == 12);
    CHECK(manager.validate().empty());
}

// -------------------------------------------------------------------- clone
static void testClone() {
    PatchManager manager = makeManager();
    CHECK(manager.patch(FixtureInstance{1, "Spot", "generic-spot", "standard", 1, 1}).ok);
    CHECK(manager.patch(FixtureInstance{2, "Wash", "generic-rgbw", "5ch", 1, 100}).ok);
    CHECK(manager.createGroup(1, "Front", {1}).ok);

    CloneOptions options; options.copiesPerSource = 3;
    ClonePlan plan = planClone(manager, {1}, options);
    CHECK(plan.ok && plan.entries.size() == 3);
    CHECK(plan.entries[0].newId == 3 && plan.entries[0].address == 12);
    CHECK(plan.entries[0].name == "Spot copy 1");
    CHECK(plan.entries[1].address == 23 && plan.entries[2].address == 34);
    CHECK(plan.entries[0].groupIds == std::vector<int>({1}));
    CHECK(plan.explain().find("3 clone(s)") != std::string::npos);

    OpResult applied = applyClone(manager, plan);
    CHECK(applied.ok && applied.undoSteps == 4); // 1 patchBatch + 3 group adds
    CHECK(manager.fixtureCount() == 5);
    CHECK(manager.group(1)->fixtureIds.size() == 4);
    CHECK(manager.validate().empty());

    // Stale plan (ids now taken) is refused without side effects.
    CHECK(!applyClone(manager, plan).ok);
    CHECK(manager.fixtureCount() == 5);

    // Name pattern tokens + uniquification.
    CloneOptions named; named.namePattern = "{name} #{id} (from {source})";
    ClonePlan namedPlan = planClone(manager, {2}, named);
    CHECK(namedPlan.ok && namedPlan.entries[0].name == "Wash #6 (from 2)");
    CloneOptions colliding; colliding.namePattern = "Spot";
    ClonePlan collidingPlan = planClone(manager, {2}, colliding);
    CHECK(collidingPlan.ok && collidingPlan.entries[0].name == "Spot (2)");
    CloneOptions strictNames = colliding; strictNames.failOnNameCollision = true;
    ClonePlan strictPlan = planClone(manager, {2}, strictNames);
    CHECK(!strictPlan.ok && strictPlan.entries.empty());

    // Explicit ids skip taken ones by step.
    CloneOptions ids; ids.firstNewId = 1; ids.idStep = 10; ids.copiesPerSource = 2;
    ClonePlan idPlan = planClone(manager, {2}, ids);
    CHECK(idPlan.ok && idPlan.entries[0].newId == 11 && idPlan.entries[1].newId == 21);

    // Missing source / unknown footprint are issues, other sources still plan.
    ClonePlan mixed = planClone(manager, {99, 2}, CloneOptions{});
    CHECK(!mixed.ok && mixed.entries.size() == 1 && !mixed.issues.empty());
}

static void testCloneAddressing() {
    std::vector<PatchedFixture> fixtures{fx(1, 1, 500, 11), fx(2, 2, 1, 11)};
    // Sequential after source spills into the next universe.
    CloneOptions sequential; sequential.copiesPerSource = 2;
    ClonePlan spill = planClone(fixtures, {1}, sequential);
    CHECK(spill.ok);
    CHECK(spill.entries[0].universe == 2 && spill.entries[0].address == 12);
    CHECK(spill.entries[1].universe == 2 && spill.entries[1].address == 23);

    // Same-universe-only fails honestly when the universe is full.
    std::vector<PatchedFixture> full{fx(1, 1, 1, 512)};
    CloneOptions sameUniverse; sameUniverse.addressing = CloneAddressing::SameUniverseFirstFree;
    ClonePlan stuck = planClone(full, {1}, sameUniverse);
    CHECK(!stuck.ok && stuck.entries.empty());
    CloneOptions firstFree; firstFree.addressing = CloneAddressing::FirstFree;
    ClonePlan escaped = planClone(full, {1}, firstFree);
    CHECK(escaped.ok && escaped.entries.size() == 1 && escaped.entries[0].universe == 2);

    // Explicit start packs from the cursor with gap + alignment.
    CloneOptions explicitStart;
    explicitStart.addressing = CloneAddressing::ExplicitStart;
    explicitStart.startUniverse = 3; explicitStart.startAddress = 100;
    explicitStart.copiesPerSource = 2; explicitStart.gap = 5; explicitStart.alignment = 16;
    ClonePlan explicitPlan = planClone(fixtures, {2}, explicitStart);
    CHECK(explicitPlan.ok);
    CHECK(explicitPlan.entries[0].universe == 3 && explicitPlan.entries[0].address == 113);
    CHECK(explicitPlan.entries[1].address == 129); // 113+11+5 gap, already 16-aligned
}

// --------------------------------------------------------------------- swap
static void testSwapAddresses() {
    std::vector<PatchedFixture> fixtures{fx(1, 1, 1, 16), fx(2, 1, 100, 8), fx(3, 1, 200, 8)};
    SwapPreview preview = previewSwapAddresses(fixtures, 1, 2);
    CHECK(preview.ok);
    CHECK(preview.afterA.address == 100 && preview.afterB.address == 1);
    CHECK(preview.explain().find("possible") != std::string::npos);
    CHECK(applySwapAddresses(fixtures, 1, 2).ok);
    CHECK(fixtures[0].address == 100 && fixtures[1].address == 1);
    CHECK(detectConflicts(fixtures).clean());

    // Different footprints: swapping the 16-slot fixture next to a neighbour
    // it would now hit is refused, list untouched.
    std::vector<PatchedFixture> tight{fx(1, 1, 1, 16), fx(2, 1, 100, 8), fx(3, 1, 108, 8)};
    SwapPreview blocked = previewSwapAddresses(tight, 1, 2);
    CHECK(!blocked.ok && !blocked.issues.empty());
    CHECK(!applySwapAddresses(tight, 1, 2).ok);
    CHECK(tight[0].address == 1 && tight[1].address == 100);

    // Cross-universe swap, same-fixture and missing-fixture errors.
    std::vector<PatchedFixture> cross{fx(1, 1, 1, 16), fx(2, 2, 50, 16)};
    CHECK(previewSwapAddresses(cross, 1, 2).ok);
    CHECK(applySwapAddresses(cross, 1, 2).ok);
    CHECK(cross[0].universe == 2 && cross[0].address == 50);
    CHECK(cross[1].universe == 1 && cross[1].address == 1);
    CHECK(!previewSwapAddresses(cross, 1, 1).ok);
    CHECK(!previewSwapAddresses(cross, 1, 99).ok);

    // Pre-existing unrelated conflicts don't block a clean swap.
    std::vector<PatchedFixture> messy{fx(1, 1, 1, 8), fx(2, 1, 100, 8),
                                      fx(3, 1, 200, 16), fx(4, 1, 205, 16)};
    SwapPreview messyPreview = previewSwapAddresses(messy, 1, 2);
    CHECK(messyPreview.ok && messyPreview.preExistingErrors == 1);

    // Live manager swap (intermediate state would collide; scratch parking).
    PatchManager manager = makeManager();
    CHECK(manager.patch(FixtureInstance{1, "A", "generic-spot", "standard", 1, 1}).ok);
    CHECK(manager.patch(FixtureInstance{2, "B", "generic-rgbw", "5ch", 1, 12}).ok);
    CHECK(manager.createGroup(1, "G", {1, 2}).ok);
    OpResult swapped = applySwapAddresses(manager, 1, 2);
    CHECK(swapped.ok && swapped.undoSteps == 4);
    CHECK(manager.fixture(1)->address == 12 && manager.fixture(2)->address == 1);
    CHECK(manager.group(1)->fixtureIds.size() == 2); // groups preserved
    CHECK(manager.validate().empty());
}

static void testSwapIdentitiesAndReplace() {
    std::vector<PatchedFixture> fixtures{fx(1, 1, 1, 11, "Left"), fx(2, 1, 100, 11, "Right")};
    IdentitySwapResult swapped = swapIdentities(fixtures, 1, 2);
    CHECK(swapped.ok);
    CHECK(swapped.fixtures[0].id == 2 && swapped.fixtures[0].name == "Right");
    CHECK(swapped.fixtures[0].address == 1); // address stays with the slot
    CHECK(fixtures[0].id == 1);              // input untouched
    CHECK(!swapIdentities(fixtures, 1, 99).ok);
    CHECK(!swapIdentities(fixtures, 1, 1).ok);

    PatchManager manager = makeManager();
    CHECK(manager.patch(FixtureInstance{1, "Spot", "generic-spot", "standard", 1, 1}).ok);
    CHECK(manager.patch(FixtureInstance{2, "Wash", "generic-rgbw", "5ch", 1, 12}).ok);
    CHECK(manager.createGroup(1, "Front", {1}).ok);

    // Spot (11) -> RGBW 5ch (5): fits in place, attribute diff reported.
    ReplaceTypePreview shrink = previewReplaceType(manager, 1, "generic-rgbw", "5ch");
    CHECK(shrink.ok && shrink.fitsAtCurrentAddress && !shrink.relocated);
    CHECK(shrink.after.footprint == 5);
    CHECK(std::set<std::string>(shrink.keptAttributes.begin(), shrink.keptAttributes.end()) ==
          std::set<std::string>({"DIMMER", "RED", "GREEN", "BLUE"}));
    CHECK(std::set<std::string>(shrink.lostAttributes.begin(), shrink.lostAttributes.end()) ==
          std::set<std::string>({"PAN", "TILT", "SHUTTER", "ZOOM", "FOCUS"}));
    CHECK(shrink.gainedAttributes == std::vector<std::string>({"WHITE"}));

    // Wash (5) -> Spot (11) at 12 would hit nothing? 12+11-1=22, free. Move
    // a neighbour in the way to force relocation.
    CHECK(manager.patch(FixtureInstance{3, "Dim", "generic-dimmer", "1ch", 1, 17}).ok);
    ReplaceTypePreview grow = previewReplaceType(manager, 2, "generic-spot", "standard");
    CHECK(grow.ok && grow.relocated && !grow.fitsAtCurrentAddress);
    CHECK(grow.after.address == 18);
    ReplaceTypeOptions noRelocate; noRelocate.allowRelocate = false;
    CHECK(!previewReplaceType(manager, 2, "generic-spot", "standard", noRelocate).ok);
    CHECK(!previewReplaceType(manager, 2, "nope", "mode").ok);
    CHECK(!previewReplaceType(manager, 99, "generic-spot", "standard").ok);

    OpResult replaced = applyReplaceType(manager, 1, "generic-rgbw", "5ch");
    CHECK(replaced.ok && replaced.undoSteps == 3); // unpatch + patch + group
    CHECK(manager.fixture(1)->profileId == "generic-rgbw");
    CHECK(manager.fixture(1)->address == 1 && manager.fixture(1)->name == "Spot");
    CHECK(manager.group(1)->fixtureIds == std::vector<int>({1}));
    CHECK(manager.validate().empty());
    CHECK(!applyReplaceType(manager, 2, "nope", "mode").ok);
    CHECK(manager.fixture(2)->profileId == "generic-rgbw"); // untouched
}

static void testApplyMovesValidation() {
    PatchManager manager = makeManager();
    CHECK(manager.patch(FixtureInstance{1, "A", "generic-spot", "standard", 1, 1}).ok);
    CHECK(manager.patch(FixtureInstance{2, "B", "generic-spot", "standard", 1, 100}).ok);
    // Final-state collision refused before anything moves.
    OpResult bad = applyMoves(manager, {Move{1, 1, 1, 1, 100}});
    CHECK(!bad.ok && manager.fixture(1)->address == 1);
    CHECK(!applyMoves(manager, {Move{99, 1, 1, 1, 200}}).ok);
    CHECK(!applyMoves(manager, {Move{1, 1, 1, 1, 505}}).ok); // 505+11 > 512
    CHECK(!applyMoves(manager, {Move{1, 1, 1, 0, 1}}).ok);
    // No-op move: success, no undo steps.
    OpResult noop = applyMoves(manager, {Move{1, 1, 1, 1, 1}});
    CHECK(noop.ok && noop.undoSteps == 0);
    // Defrag through applyMoves.
    CHECK(manager.move(2, 1, 300).ok);
    DefragPlan defrag = defragUniverse(snapshot(manager), 1);
    CHECK(defrag.ok && defrag.moves.size() == 1);
    CHECK(applyMoves(manager, defrag.moves).ok);
    CHECK(manager.fixture(2)->address == 12);
    CHECK(manager.validate().empty());
}

// ------------------------------------------------- spreadsheet + multi-break
static void testSpreadsheet() {
    PatchManager manager = makeManager();
    CHECK(manager.patch({1, "Spot 1", "generic-spot", "standard", 1, 1}).ok);
    CHECK(manager.patch({2, "Spot 2", "generic-spot", "standard", 1, 21}).ok);
    CHECK(manager.patch({3, "Dimmer, front", "generic-dimmer", "1ch", 1, 50}).ok);
    CHECK(manager.createGroup(1, "Front", {1, 3}).ok);
    PatchSpreadsheet sheet(manager);
    CHECK(sheet.rows().size() == 3);
    CHECK(sheet.row(1) && !sheet.row(1)->multiBreak());
    CHECK(sheet.row(1)->group == "Front");
    CHECK(sheet.occupancy(1)[0] == 1 && sheet.occupancy(1)[20] == 2);
    CHECK(sheet.conflicts().clean());

    // Cell edit: live validation, conflict refusal is atomic, undo/redo.
    CHECK(!sheet.validateCell({2, 1, SheetColumn::Address, "5"}).empty());
    CHECK(sheet.validateCell({2, 1, SheetColumn::Address, "33"}).empty());
    CHECK(!sheet.editCell({2, 1, SheetColumn::Address, "5"}).ok);
    CHECK(manager.fixture(2)->address == 21 && !sheet.canUndo());
    CHECK(!sheet.editCell({2, 1, SheetColumn::Address, "12x"}).ok); // strict parse
    CHECK(!sheet.editCell({2, 1, SheetColumn::Universe, "0"}).ok);
    CHECK(sheet.editCell({2, 1, SheetColumn::Address, "33"}).ok);
    CHECK(manager.fixture(2)->address == 33);
    CHECK(sheet.undo() && manager.fixture(2)->address == 21);
    CHECK(sheet.redo() && manager.fixture(2)->address == 33);
    CHECK(sheet.editCell({2, 1, SheetColumn::Name, "Spot Two"}).ok);
    CHECK(manager.fixture(2)->name == "Spot Two");
    CHECK(sheet.undo());
    // Profile cell: dimmer (1ch) -> spot (11ch) at same address, validated.
    CHECK(sheet.editCell({3, 1, SheetColumn::Profile, "generic-spot"}).ok);
    CHECK(manager.footprintOf(*manager.fixture(3)) == 11);
    CHECK(sheet.row(3)->group == "Front"); // group membership restored
    CHECK(sheet.undo() && manager.footprintOf(*manager.fixture(3)) == 1);
    CHECK(!sheet.editCell({3, 1, SheetColumn::Profile, "no-such"}).ok);

    // Multi-break split: PAN+TILT (4ch) on U1.101, rest (7ch) on U2.201.
    CHECK(!sheet.splitBreaks(1, {3, 8}, {{1, 101}, {2, 201}}).ok); // splits TILT 16-bit
    CHECK(!sheet.splitBreaks(1, {4, 6}, {{1, 101}, {2, 201}}).ok); // sum != footprint
    CHECK(!sheet.splitBreaks(1, {4, 7}, {{1, 101}, {1, 33}}).ok);  // break2 hits fixture 2
    CHECK(manager.fixtureCount() == 3);                             // refusals atomic
    auto split = sheet.splitBreaks(1, {4, 7}, {{1, 101}, {2, 201}});
    CHECK(split.ok);
    const SheetRow* row1 = sheet.row(1);
    CHECK(row1 && row1->multiBreak() && row1->totalFootprint() == 11);
    CHECK(row1->breaks[1].managerId >= kCompanionIdBase);
    CHECK(manager.fixtureCount() == 4);
    CHECK(sheet.rows().size() == 3); // companion folded into the row
    CHECK(sheet.occupancy(2)[200] == 1 && sheet.occupancy(2)[206] == 1);
    CHECK(sheet.occupancy(2)[207] == 0);
    CHECK(sheet.conflicts().clean());
    CHECK(sheet.row(1)->group == "Front");
    // Rows re-derive from the manager alone (reload keeps breaks).
    PatchSpreadsheet reloaded(manager);
    CHECK(reloaded.row(1) && reloaded.row(1)->multiBreak());
    CHECK(reloaded.row(1)->breaks[1].universe == 2);

    // Attribute -> DMX slot through breaks, end-to-end into DmxEngine.
    auto pan = sheet.attributeAddress(1, "PAN");
    auto dim = sheet.attributeAddress(1, "DIMMER");
    CHECK(pan && pan->universe == 1 && pan->channel == 101 && pan->bits == 16 && pan->part == 1);
    CHECK(dim && dim->universe == 2 && dim->channel == 201 && dim->part == 2);
    CHECK(!sheet.attributeAddress(1, "NOPE"));
    lumen::core::DmxEngine dmx;
    CHECK(dmx.addLayer("sheet"));
    CHECK(sheet.writeAttribute(dmx, "sheet", 1, "DIMMER", 1.0));
    CHECK(sheet.writeAttribute(dmx, "sheet", 1, "PAN", 0.5));
    CHECK(dmx.requestedValue(2, 201) == 255);
    CHECK(dmx.requestedValue(2, 200) == 0 && dmx.requestedValue(2, 208) == 0);
    CHECK(dmx.requestedValue(1, 101) >= 127 && dmx.requestedValue(1, 101) <= 128);

    // Per-break cell edits + profile edit refused while split.
    CHECK(sheet.editCell({1, 2, SheetColumn::Address, "220"}).ok);
    CHECK(sheet.occupancy(2)[219] == 1);
    CHECK(sheet.editCell({1, 2, SheetColumn::Universe, "1"}).ok); // U1.220 is free
    CHECK(sheet.occupancy(1)[219] == 1);
    CHECK(sheet.undo() && sheet.occupancy(2)[219] == 1);
    CHECK(!sheet.editCell({1, 1, SheetColumn::Profile, "generic-dimmer"}).ok);
    CHECK(!sheet.fillAddresses({1}, 3, 1).ok); // breaks span universes: refused by name

    // Batch fill addresses + names (single-break rows), undoable.
    CHECK(sheet.fillAddresses({2, 3}, 3, 1, 0, false).ok);
    CHECK(manager.fixture(2)->universe == 3 && manager.fixture(2)->address == 1);
    CHECK(manager.fixture(3)->universe == 3 && manager.fixture(3)->address == 12);
    CHECK(sheet.undo() && manager.fixture(2)->address == 33);
    CHECK(!sheet.fillAddresses({2, 3}, 3, 505, 0, false).ok); // past 512, no wrap
    CHECK(sheet.fillAddresses({2, 3}, 3, 505, 0, true).ok);   // wraps to U4
    CHECK(manager.fixture(2)->universe == 4 && manager.fixture(2)->address == 1);
    CHECK(sheet.undo());
    CHECK(sheet.fillNames({1, 2}, "Spot {n}").ok);
    CHECK(manager.fixture(1)->name == "Spot 1");
    const int companion = sheet.row(1)->breaks[1].managerId;
    CHECK(manager.fixture(companion)->name == "Spot 1 [break 2]");
    CHECK(sheet.undo());

    // CSV round-trip incl. multi-break + quoted comma name + group.
    const std::string csv = sheet.exportCsv();
    CHECK(csv.find("1,Spot 1,generic-spot,standard,Front,2,2,") != std::string::npos);
    CHECK(csv.find("\"Dimmer, front\"") != std::string::npos);
    PatchManager manager2 = makeManager();
    PatchSpreadsheet sheet2(manager2);
    CHECK(sheet2.importCsv(csv).ok);
    CHECK(sheet2.rows().size() == 3);
    CHECK(sheet2.row(1)->multiBreak() && sheet2.row(1)->group == "Front");
    CHECK(sheet2.row(3)->name == "Dimmer, front");
    CHECK(sheet2.exportCsv() == csv); // exact round-trip
    CHECK(sheet2.conflicts().clean());
    // Overlapping import refused atomically; bad header refused.
    std::string bad = csv;
    bad.replace(bad.find(",33,"), 4, ",101,"); // fixture 2 onto break 1 of fixture 1
    CHECK(!sheet2.importCsv(bad).ok);
    CHECK(sheet2.exportCsv() == csv);
    CHECK(!sheet2.importCsv("a,b,c\n1,2,3\n").ok);

    // Merge breaks back, undo restores the split, redo merges again.
    CHECK(sheet.mergeBreaks(1, 4, 1).ok);
    CHECK(!sheet.row(1)->multiBreak() && manager.fixtureCount() == 3);
    CHECK(manager.fixture(1)->profileId == "generic-spot");
    CHECK(sheet.undo() && sheet.row(1)->multiBreak());
    CHECK(sheet.redo() && !sheet.row(1)->multiBreak());

    // Remove cascades to companions; external edit blocks sheet undo.
    CHECK(sheet.splitBreaks(1, {4, 7}, {{1, 101}, {2, 201}}).ok);
    CHECK(sheet.removeFixture(1).ok);
    CHECK(manager.fixtureCount() == 2 && !sheet.row(1));
    CHECK(sheet.undo() && sheet.row(1) && sheet.row(1)->multiBreak());
    CHECK(sheet.editCell({2, 1, SheetColumn::Address, "38"}).ok);
    CHECK(manager.move(3, 1, 60).ok); // behind the sheet's back
    CHECK(!sheet.undo() && !sheet.lastUndoError().empty());
    sheet.refresh();
    CHECK(!sheet.canUndo());

    // Perf: 1000-fixture sheet occupancy/conflicts/validate.
    PatchManager big = makeManager();
    std::vector<FixtureInstance> batch;
    for (int i = 1; i <= 1000; ++i)
        batch.push_back({i, "D" + std::to_string(i), "generic-dimmer", "1ch",
                         1 + (i - 1) / 512, 1 + (i - 1) % 512});
    CHECK(big.patchBatch(batch).ok);
    PatchSpreadsheet bigSheet(big);
    const auto start = std::chrono::steady_clock::now();
    CHECK(bigSheet.occupancy(1)[511] == 512);
    CHECK(bigSheet.conflicts().clean());
    CHECK(!bigSheet.validateCell({1, 1, SheetColumn::Address, "2"}).empty());
    const double ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - start)
                          .count();
    std::cout << "patch2 perf: spreadsheet 1000 fixtures occupancy+conflicts+validate "
              << ms << " ms (budget 16 ms)\n";
    CHECK(ms < 1000.0);
}

// ---------------------------------------------------------------------- perf
static void testPerfSmoke() {
    // Planning 2000 fixtures and conflict-checking them must stay snappy;
    // printed for the record, asserted with a generous bound only.
    const auto start = std::chrono::steady_clock::now();
    PlanResult plan = planUniverses({{"Spot", "generic-spot", "standard", 11, 2000}}, {});
    const auto planned = std::chrono::steady_clock::now();
    CHECK(plan.ok && plan.placements.size() == 2000);
    CHECK(placementsConflictFree(plan, {}));
    const auto checked = std::chrono::steady_clock::now();
    const double planMs = std::chrono::duration<double, std::milli>(planned - start).count();
    const double checkMs = std::chrono::duration<double, std::milli>(checked - planned).count();
    std::cout << "patch2 perf: plan 2000 fixtures " << planMs << " ms, conflict check "
              << checkMs << " ms\n";
    CHECK(planMs < 5000.0);
}

int main() {
    testCommon();
    testPlanningBasic();
    testPlanningStrategies();
    testPlanningOverflowAndGroups();
    testEstimateAndDefrag();
    testApplyPlan();
    testConflicts();
    testResolutions();
    testClone();
    testCloneAddressing();
    testSwapAddresses();
    testSwapIdentitiesAndReplace();
    testApplyMovesValidation();
    testSpreadsheet();
    testPerfSmoke();
    std::cout << "patch2 tests: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
