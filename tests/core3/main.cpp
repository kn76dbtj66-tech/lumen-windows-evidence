// LUMEN core3 tests: DMX merge perf engine, attribute engine, fixture values.
// Build from project root:
//   g++ -std=c++20 -Wall -Wextra -Iinclude src/core/json.cpp src/core/dmx_engine.cpp
//       src/core2/*.cpp src/core3/*.cpp tests/core3/main.cpp -o /tmp/core3_tests
//   /tmp/core3_tests
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "lumen/core/dmx_engine.hpp"
#include "lumen/core2/attribute_registry.hpp"
#include "lumen/core2/fixture_library.hpp"
#include "lumen/core3/attribute_engine.hpp"
#include "lumen/core3/fixture_values.hpp"
#include "lumen/core3/merge_engine.hpp"

using namespace lumen::core3;
namespace core = lumen::core;
namespace core2 = lumen::core2;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                                            \
    do {                                                                                       \
        ++g_checks;                                                                            \
        if (!(cond)) {                                                                         \
            ++g_failures;                                                                      \
            std::cerr << "FAIL " << __LINE__ << ": " #cond "\n";                               \
        }                                                                                      \
    } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

// ------------------------------------------------------------ merge: basics
static void testMergeBasics() {
    FastMergeEngine e;
    CHECK(e.addUniverse(1));
    CHECK(!e.addUniverse(1));
    CHECK(!e.addUniverse(0));
    CHECK(e.addUniverse(3));
    const int prog = e.addLayer("programmer", 10);
    const int play = e.addLayer("playback", 0);
    CHECK(prog > 0 && play > 0 && prog != play);
    CHECK(e.addLayer("programmer") == -1);
    CHECK(e.layerId("playback") == play);
    CHECK(e.layerId("nope") == -1);

    // HTP: highest wins regardless of priority.
    CHECK(e.set(play, 1, 1, 100, MergeMode::Htp));
    CHECK(e.set(prog, 1, 1, 60, MergeMode::Htp));
    auto r = e.merge();
    CHECK(r.anyChanged && r.universesChanged == 1); // universe 3 untouched
    CHECK(e.requestedValue(1, 1) == 100);
    CHECK(e.sourceLayer(1, 1) == play);
    CHECK(e.changedChannels(1).size() == 1 && e.changedChannels(1)[0] == 1);
    CHECK(e.universeChanged(1) && !e.universeChanged(3));

    // Clean frame: everything skipped, nothing changes.
    r = e.merge();
    CHECK(!r.anyChanged && r.universesSkipped == 2 && r.channelsMerged == 0);

    // Redundant rewrite: no dirty, no merge work.
    CHECK(e.set(play, 1, 1, 100, MergeMode::Htp));
    CHECK(e.dirtyChannelCount(1) == 0);
    CHECK(e.stats().redundantWrites == 1);
    r = e.merge();
    CHECK(r.channelsMerged == 0);

    // LTP higher priority overwrites HTP below it; later HTP above the LTP
    // in merge order can still raise.
    CHECK(e.set(prog, 1, 2, 30, MergeMode::Ltp));  // prio 10
    CHECK(e.set(play, 1, 2, 200, MergeMode::Htp)); // prio 0, before LTP: hidden
    e.merge();
    CHECK(e.requestedValue(1, 2) == 30);
    CHECK(e.sourceLayer(1, 2) == prog);
    const int top = e.addLayer("top", 20);
    CHECK(e.set(top, 1, 2, 90, MergeMode::Htp));
    e.merge();
    CHECK(e.requestedValue(1, 2) == 90); // HTP after LTP raises
    CHECK(e.set(top, 1, 2, 10, MergeMode::Htp));
    e.merge();
    CHECK(e.requestedValue(1, 2) == 30); // below LTP value: LTP stands

    // Release reveals what is underneath.
    CHECK(e.release(prog, 1, 2));
    e.merge();
    CHECK(e.requestedValue(1, 2) == 200); // playback HTP back on top
    CHECK(!e.set(999, 1, 1, 5));
    CHECK(!e.set(play, 99, 1, 5));
    CHECK(!e.set(play, 1, 0, 5));
    CHECK(!e.set(play, 1, 513, 5));
    CHECK(e.requestedFrame(99).empty());
    CHECK(e.requestedValue(99, 1) == 0);

    // Bulk writes + boundary rules (no partial write on overflow).
    std::array<std::uint8_t, 4> vals{10, 20, 30, 40};
    CHECK(e.setRange(play, 3, 509, vals, MergeMode::Ltp));
    CHECK(!e.setRange(play, 3, 510, vals, MergeMode::Ltp));
    CHECK(e.fillRange(play, 3, 1, 8, 77, MergeMode::Htp));
    CHECK(!e.fillRange(play, 3, 508, 8, 77));
    e.merge();
    CHECK(e.requestedValue(3, 512) == 40);
    CHECK(e.requestedValue(3, 8) == 77 && e.requestedValue(3, 9) == 0);

    // 16-bit attribute coarse-first; crossing boundary rejected whole.
    CHECK(e.setAttributeNormalized(prog, 1, 10, 16, 0.5, MergeMode::Ltp));
    e.merge();
    CHECK(e.requestedValue(1, 10) == 128); // 0x8000
    CHECK(e.requestedValue(1, 11) == 0);
    CHECK(!e.setAttribute(prog, 1, 512, 16, 0xFFFF));
    CHECK(!e.setAttribute(prog, 1, 10, 12, 5));

    // Grand master / blackout: LUT re-apply, no layer re-merge.
    const auto mergedBefore = e.stats().channelsMerged;
    e.setGrandMaster(0.5);
    r = e.merge();
    CHECK(r.channelsMerged == 0); // master-only path
    CHECK(e.stats().channelsMerged == mergedBefore);
    CHECK(e.requestedValue(1, 1) == 100);
    CHECK(e.effectiveValue(1, 1) == 50);
    e.setBlackout(true);
    e.merge();
    CHECK(e.effectiveValue(1, 1) == 0 && e.requestedValue(1, 1) == 100);
    e.setBlackout(false);
    e.setGrandMaster(1.0);
    e.merge();
    CHECK(e.effectiveValue(1, 1) == 100); // look restored exactly
    e.setGrandMaster(std::nan(""));
    CHECK(e.grandMaster() == 0.0);
    e.setGrandMaster(1.0);
    e.merge();

    // Layer disable / priority change re-merges only touched channels.
    CHECK(e.setLayerEnabled(play, false));
    CHECK(e.dirtyChannelCount(1) > 0);
    e.merge();
    CHECK(e.requestedValue(1, 1) == 60); // programmer HTP now visible
    CHECK(e.setLayerEnabled(play, true));
    e.merge();
    CHECK(e.requestedValue(1, 1) == 100);

    // Structural change preserves data; layer ids stay stable.
    CHECK(e.addUniverse(2));
    CHECK(e.universeIds() == std::vector<int>({1, 2, 3}));
    e.merge();
    CHECK(e.requestedValue(1, 1) == 100);
    CHECK(e.removeLayer(top));
    CHECK(e.layerId("top") == -1);
    e.merge();
    CHECK(e.requestedValue(1, 2) == 200);
    CHECK(e.removeUniverse(2));
    CHECK(!e.hasUniverse(2));
    e.merge();
    CHECK(e.requestedValue(3, 512) == 40);

    // clearLayer.
    e.clearLayer(play);
    e.merge();
    CHECK(e.requestedValue(1, 1) == 60);
    CHECK(e.requestedValue(3, 512) == 0);
    const auto layers = e.layers();
    CHECK(layers.size() == 2);
    CHECK(e.stats().memoryBytes > 0);
}

// ------------------------------------------- merge: equivalence with core
// The core3 engine must reproduce core::DmxEngine semantics bit-for-bit on
// randomized workloads (priorities, HTP/LTP mix, releases, enable toggles,
// grand master, blackout), in both incremental and forced-full modes.
static void testMergeEquivalence() {
    for (const int threshold : {128, 0, 512}) {
        FastMergeEngine fast;
        core::DmxEngine ref;
        const int universes[] = {1, 2, 5};
        for (const int u : universes) {
            fast.addUniverse(u);
            ref.addUniverse(u);
        }
        struct L { const char* name; int prio; int id; };
        std::vector<L> layers;
        for (auto [name, prio] : {std::pair{"a", 0}, {"b", 0}, {"c", 5}, {"d", -3}}) {
            layers.push_back(L{name, prio, fast.addLayer(name, prio)});
            ref.addLayer(name, prio);
        }
        fast.setFullMergeThreshold(threshold);
        std::uint64_t rng = 0xC0FFEE + static_cast<std::uint64_t>(threshold);
        auto next = [&]() {
            rng ^= rng >> 12; rng ^= rng << 25; rng ^= rng >> 27;
            return rng * 0x2545F4914F6CDD1Dull;
        };
        for (int frame = 0; frame < 60; ++frame) {
            for (int w = 0; w < 80; ++w) {
                const std::uint64_t r = next();
                const L& layer = layers[r % layers.size()];
                const int universe = universes[(r >> 8) % 3];
                const int channel = 1 + static_cast<int>((r >> 16) % 512);
                const auto value = static_cast<std::uint8_t>(r >> 32);
                const bool ltp = (r & 0x100) != 0;
                if ((r & 0x200) && w % 17 == 0) {
                    fast.release(layer.id, universe, channel);
                    ref.releaseChannel(layer.name, universe, channel);
                } else {
                    fast.set(layer.id, universe, channel, value,
                             ltp ? MergeMode::Ltp : MergeMode::Htp);
                    ref.setChannel(layer.name, universe, channel, value,
                                   ltp ? core::MergeMode::Ltp : core::MergeMode::Htp);
                }
            }
            if (frame == 20) { // mid-show structural/master changes
                fast.setLayerEnabled(layers[1].id, false);
                ref.setLayerEnabled(layers[1].name, false);
                fast.setGrandMaster(0.7);
                ref.setGrandMaster(0.7);
            }
            if (frame == 35) {
                fast.setBlackout(true);
                ref.setBlackout(true);
            }
            if (frame == 40) {
                fast.setBlackout(false);
                ref.setBlackout(false);
                fast.setLayerPriority(layers[0].id, 9);
                ref.setLayerPriority(layers[0].name, 9);
                fast.setLayerEnabled(layers[1].id, true);
                ref.setLayerEnabled(layers[1].name, true);
            }
            fast.merge();
            const auto snap = ref.snapshot();
            for (const int u : universes) {
                const auto eff = fast.effectiveFrame(u);
                const auto req = fast.requestedFrame(u);
                CHECK(eff.size() == 512 && req.size() == 512);
                for (int ch = 0; ch < 512; ++ch) {
                    if (eff[static_cast<std::size_t>(ch)] !=
                            snap.universes.at(u)[static_cast<std::size_t>(ch)] ||
                        req[static_cast<std::size_t>(ch)] !=
                            snap.requested.at(u)[static_cast<std::size_t>(ch)]) {
                        ++g_checks;
                        ++g_failures;
                        std::cerr << "FAIL equivalence threshold=" << threshold
                                  << " frame=" << frame << " u=" << u << " ch=" << ch + 1
                                  << " fast=" << int(eff[static_cast<std::size_t>(ch)])
                                  << " ref="
                                  << int(snap.universes.at(u)[static_cast<std::size_t>(ch)])
                                  << "\n";
                        ch = 512; // one report per universe-frame is enough
                    }
                }
            }
        }
    }
}

// ------------------------------------------------------------ merge: perf
static void testMergePerf() {
    // Sparse frame in a big rig: only dirty channels merge.
    FastMergeEngine e;
    for (int u = 1; u <= 64; ++u) e.addUniverse(u);
    std::vector<int> layers;
    for (int l = 0; l < 16; ++l) layers.push_back(e.addLayer("L" + std::to_string(l), l));
    std::array<std::uint8_t, 512> dense{};
    dense.fill(128);
    for (const int id : layers)
        for (int u = 1; u <= 64; ++u) e.setUniverse(id, u, dense, MergeMode::Htp);
    auto r = e.merge();
    CHECK(r.channelsMerged == 64u * 512u); // first frame is a full merge
    e.resetStats();
    // One fader moves in one universe.
    CHECK(e.set(layers[3], 7, 100, 200, MergeMode::Htp));
    r = e.merge();
    CHECK(r.channelsMerged == 1);
    CHECK(r.universesSkipped == 63);
    CHECK(e.effectiveValue(7, 100) == 200);
    // Rewriting the whole static show: only the one moved fader cell
    // differs (200 -> 128); a second identical rewrite merges nothing.
    for (const int id : layers)
        for (int u = 1; u <= 64; ++u) e.setUniverse(id, u, dense, MergeMode::Htp);
    r = e.merge();
    CHECK(r.channelsMerged == 1);
    for (const int id : layers)
        for (int u = 1; u <= 64; ++u) e.setUniverse(id, u, dense, MergeMode::Htp);
    r = e.merge();
    CHECK(r.channelsMerged == 0);
    CHECK(e.stats().redundantWrites >= 64u * 16u * 512u - 1);

    MergeBenchmarkConfig cfg;
    cfg.universes = 32;
    cfg.layers = 12;
    cfg.frames = 120;
    cfg.writesPerFrame = 200;
    const auto bench = runMergeBenchmark(cfg);
    std::cout << "merge bench: incremental " << bench.incrementalNsPerFrame / 1000.0
              << " us/frame (" << bench.incrementalChannelsMerged << " ch merged), full "
              << bench.fullNsPerFrame / 1000.0 << " us/frame (" << bench.fullChannelsMerged
              << " ch), speedup x" << bench.speedup << ", memory "
              << bench.memoryBytes / 1024 << " KiB\n";
    CHECK(bench.checksumsMatch); // incremental == full, bit for bit
    CHECK(bench.incrementalChannelsMerged < bench.fullChannelsMerged / 4);
    CHECK(bench.fullChannelsMerged ==
          static_cast<std::uint64_t>(cfg.frames) * cfg.universes * 512u);
}

// ---------------------------------------------------------- fixture values
static core2::ModeSpec moverMode() {
    core2::ModeSpec mode;
    mode.name = "Standard";
    auto ch = [](const char* attr, int bits, double def) {
        core2::ChannelSpec c;
        c.attribute = attr;
        c.bits = bits;
        c.defaultNormalized = def;
        return c;
    };
    mode.channels = {ch("Dimmer", 8, 0.0), ch("Shutter", 8, 1.0), ch("Pan", 16, 0.5),
                     ch("Tilt", 16, 0.5), ch("ColorAdd_R", 8, 0.0),
                     ch("ColorAdd_G", 8, 0.0), ch("ColorAdd_B", 8, 0.0),
                     ch("Strobe", 8, 0.0)};
    return mode;
}
static core2::ModeSpec ledParMode() {
    core2::ModeSpec mode;
    mode.name = "RGBW";
    for (const char* attr : {"ColorAdd_R", "ColorAdd_G", "ColorAdd_B", "ColorAdd_W"}) {
        core2::ChannelSpec c;
        c.attribute = attr;
        mode.channels.push_back(c);
    }
    return mode;
}

static void testFixtureValues() {
    const auto registry = core2::makeDefaultRegistry();
    auto bound = makeBinding(12, "Spot 12", 1, 100, moverMode(), registry);
    CHECK(bound.ok);
    CHECK(bound.binding.footprint() == 10);
    CHECK(bound.binding.lastAddress() == 109);
    CHECK(bound.binding.hasAttribute("pan")); // spelling-insensitive
    CHECK(bound.binding.defaultFor("Pan").value_or(-1) == 0.5);
    CHECK(!makeBinding(0, "x", 1, 1, moverMode(), registry).ok);
    CHECK(!makeBinding(1, "x", 1, 510, moverMode(), registry).ok); // crosses 512
    core2::ModeSpec bad;
    bad.name = "Bad";
    core2::ChannelSpec bc;
    bc.attribute = "FluxCapacitor";
    bad.channels = {bc};
    CHECK(!makeBinding(1, "x", 1, 1, bad, registry).ok);

    auto other = makeBinding(13, "Spot 13", 1, 105, moverMode(), registry);
    CHECK(other.ok);
    const auto problems = validateBindings({bound.binding, other.binding});
    CHECK(problems.size() == 1); // overlap 105..109
    auto clean = makeBinding(13, "Spot 13", 1, 110, moverMode(), registry);
    CHECK(validateBindings({bound.binding, clean.binding}).empty());
    CHECK(validateBindings({bound.binding, bound.binding}).size() >= 1); // dup id

    // Value set identity is spelling-insensitive; values clamp.
    FixtureValueSet values;
    CHECK(values.set(12, "red", 0.8));
    CHECK(values.set(12, "ColorAdd_R", 0.6)); // same entry
    CHECK(values.size() == 1);
    CHECK_NEAR(values.get(12, "COLORADD_R").value_or(-1), 0.6, 1e-12);
    CHECK(values.set(12, "Dimmer", 1.7));
    CHECK(values.get(12, "Dimmer").value_or(-1) == 1.0);
    CHECK(!values.set(0, "Dimmer", 0.5));
    CHECK(values.set(13, "Dimmer", 0.25));
    CHECK(values.fixtures() == std::vector<int>({12, 13}));

    // Merge honours registry HTP/LTP per attribute.
    FixtureValueSet incoming;
    incoming.set(12, "Dimmer", 0.4); // HTP: 1.0 stands
    incoming.set(12, "Pan", 0.25);
    values.set(12, "Pan", 0.75); // LTP: incoming wins
    values.mergeFrom(incoming, registry);
    CHECK(values.get(12, "Dimmer").value_or(-1) == 1.0);
    CHECK(values.get(12, "Pan").value_or(-1) == 0.25);

    // Subsets / transforms / remap / swap.
    CHECK(values.subsetFixtures({13}).size() == 1);
    CHECK(values.subsetFamily(core2::AttributeFamily::Position, registry).size() == 1);
    FixtureValueSet scaled = values;
    scaled.scaleFamily(0.5, core2::AttributeFamily::Intensity, registry);
    CHECK_NEAR(scaled.get(12, "Dimmer").value_or(-1), 0.5, 1e-12);
    CHECK_NEAR(scaled.get(12, "Pan").value_or(-1), 0.25, 1e-12); // untouched
    const auto remapped = values.remapped({{12, 21}});
    CHECK(remapped.fixtures() == std::vector<int>({21})); // 13 dropped
    FixtureValueSet swap;
    swap.set(1, "Dimmer", 0.1);
    swap.set(2, "Dimmer", 0.9);
    swap.swapFixtureValues(1, 2);
    CHECK_NEAR(swap.get(1, "Dimmer").value_or(-1), 0.9, 1e-12);
    CHECK(swap.copyFixtureValues(1, 3) == 1);
    CHECK_NEAR(swap.get(3, "Dimmer").value_or(-1), 0.9, 1e-12);

    // Diff + interpolate policies.
    FixtureValueSet a, b;
    a.set(1, "Dimmer", 0.0);
    a.set(1, "Pan", 0.5);
    b.set(1, "Dimmer", 1.0);
    b.set(1, "Tilt", 0.5);
    const auto diff = diffValueSets(a, b);
    CHECK(diff.size() == 3);
    const auto mid = interpolateValueSets(a, b, 0.5, MissingPolicy::Zero);
    CHECK_NEAR(mid.get(1, "Dimmer").value_or(-1), 0.5, 1e-12);
    CHECK_NEAR(mid.get(1, "Pan").value_or(-1), 0.25, 1e-12);
    CHECK_NEAR(mid.get(1, "Tilt").value_or(-1), 0.25, 1e-12);
    const auto hold = interpolateValueSets(a, b, 0.5, MissingPolicy::HoldStart);
    CHECK_NEAR(hold.get(1, "Pan").value_or(-1), 0.5, 1e-12);
    CHECK(!hold.has(1, "Tilt"));
    CHECK(interpolateValueSets(a, b, 0.0).equals(a, 1e-12) ||
          interpolateValueSets(a, b, 0.0, MissingPolicy::Drop).size() == 1);

    // JSON round-trip + strict atomic import.
    const std::string json = values.toJson(true);
    FixtureValueSet restored;
    std::string error;
    CHECK(FixtureValueSet::fromJson(json, restored, error));
    CHECK(restored.equals(values, 1e-12));
    FixtureValueSet guard;
    guard.set(99, "Dimmer", 0.5);
    CHECK(!FixtureValueSet::fromJson(
        R"({"format":"lumen-core3-values/1","values":[{"fixture":1,"attribute":"Dimmer","value":2}]})",
        guard, error));
    CHECK(guard.get(99, "Dimmer").value_or(-1) == 0.5); // untouched on failure
    CHECK(!FixtureValueSet::fromJson(R"({"format":"other","values":[]})", guard, error));
    CHECK(!FixtureValueSet::fromJson("not json", guard, error));

    // Home / locate derived from binding + registry.
    const auto home = homeValues(bound.binding);
    CHECK(home.get(12, "Shutter").value_or(-1) == 1.0);
    CHECK(home.get(12, "Pan").value_or(-1) == 0.5);
    FixtureValueSet dirty = home;
    dirty.set(12, "Dimmer", 0.0);
    const auto locate = locateValues(bound.binding, registry);
    CHECK(locate.get(12, "Dimmer").value_or(-1) == 1.0);
    CHECK(locate.get(12, "Strobe").value_or(-1) == 0.0);
    CHECK(locate.get(12, "Tilt").value_or(-1) == 0.5);

    // Validation against the patch names the problem.
    FixtureValueSet stray;
    stray.set(77, "Dimmer", 1.0);
    stray.set(12, "Zoom", 0.5); // mover has no Zoom
    CHECK(validateValueSet(stray, {bound.binding}).size() == 2);
    CHECK(validateValueSet(home, {bound.binding}).empty());

    // Frame writing: 16-bit Pan coarse-first at the right slots.
    FixtureValueSet look;
    look.set(12, "Dimmer", 1.0);
    look.set(12, "Pan", 0.5);
    look.set(55, "Dimmer", 1.0); // unpatched: skipped, reported
    std::map<int, std::array<std::uint8_t, 512>> frames;
    const auto report = writeValueSetToFrames(look, {bound.binding}, frames);
    CHECK(report.fixturesWritten == 1 && report.entriesSkipped == 1);
    CHECK(frames[1][99] == 255);  // Dimmer at address 100
    CHECK(frames[1][100] == 255); // Shutter default open
    CHECK(frames[1][101] == 128 && frames[1][102] == 0); // Pan 0x8000
}

// ------------------------------------------------------------- cue tracking
static void testCueTracking() {
    std::vector<CueValues> cues(4);
    cues[0].name = "Q1";
    cues[0].values.set(1, "Dimmer", 1.0);
    cues[0].values.set(1, "ColorAdd_R", 1.0);
    cues[1].name = "Q2";
    cues[1].values.set(1, "Dimmer", 0.5); // colour tracks through
    cues[2].name = "Q3 block";
    cues[2].block = true;
    cues[2].values.set(2, "Dimmer", 0.8); // fixture 1 back to default
    cues[3].name = "Q4";
    cues[3].values.set(2, "Dimmer", 0.0);

    const auto q2 = resolveTracked(cues, 1);
    CHECK_NEAR(q2.get(1, "Dimmer").value_or(-1), 0.5, 1e-12);
    CHECK_NEAR(q2.get(1, "ColorAdd_R").value_or(-1), 1.0, 1e-12); // tracked
    const auto q3 = resolveTracked(cues, 2);
    CHECK(!q3.has(1, "Dimmer")); // block cue reset the slate
    CHECK_NEAR(q3.get(2, "Dimmer").value_or(-1), 0.8, 1e-12);
    CHECK(resolveTracked(cues, 99).empty());

    CHECK(valueOriginCue(cues, 1, 1, "ColorAdd_R") == 0); // set in Q1, tracked
    CHECK(valueOriginCue(cues, 1, 1, "Dimmer") == 1);
    CHECK(valueOriginCue(cues, 3, 1, "Dimmer") == -1); // blocked away
    CHECK(valueOriginCue(cues, 3, 2, "Dimmer") == 3);

    const auto changesQ2 = trackedChanges(cues, 1);
    CHECK(changesQ2.size() == 1 && changesQ2[0].attribute == "Dimmer");
    const auto changesQ3 = trackedChanges(cues, 2);
    CHECK(changesQ3.size() == 3); // 1 Dimmer out, 1 Red out, 2 Dimmer in
}

// ---------------------------------------------------------- attribute engine
static AttributeEngine makeEngine() {
    const auto registry = core2::makeDefaultRegistry();
    AttributeEngine engine(registry);
    engine.addFixture(makeBinding(12, "Spot 12", 1, 100, moverMode(), registry).binding);
    engine.addFixture(makeBinding(13, "Spot 13", 1, 110, moverMode(), registry).binding);
    engine.addFixture(makeBinding(20, "Par 20", 1, 200, ledParMode(), registry).binding);
    return engine;
}

static void testAttributeEngine() {
    AttributeEngine engine = makeEngine();
    CHECK(engine.fixtureCount() == 3);
    const auto registry = core2::makeDefaultRegistry();
    CHECK(!engine.addFixture(
        makeBinding(12, "dup", 1, 300, moverMode(), registry).binding));
    CHECK(!engine.addFixture( // overlaps Spot 12
        makeBinding(14, "overlap", 1, 105, moverMode(), registry).binding));
    CHECK(engine.addFixture(makeBinding(14, "overlap ok", 1, 105, moverMode(), registry)
                                .binding,
                            true));
    CHECK(engine.removeFixture(14));

    const int programmer = engine.addSource("programmer", 100);
    const int playback = engine.addSource("playback", 0);
    CHECK(programmer > 0 && playback > 0);
    CHECK(engine.addSource("programmer") == -1);

    // Defaults show through untouched.
    CHECK_NEAR(engine.value(12, "Pan").value_or(-1), 0.5, 1e-12);
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 0.0, 1e-12);
    CHECK(!engine.value(12, "Zoom").has_value());
    CHECK(!engine.value(99, "Dimmer").has_value());
    CHECK(!engine.isTouched(12, "Dimmer"));

    // HTP dimmer stacks across sources; LTP pan follows priority.
    CHECK(engine.set(playback, 12, "Dimmer", 0.8));
    CHECK(engine.set(programmer, 12, "Dimmer", 0.3));
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 0.8, 1e-12);
    CHECK(engine.set(playback, 12, "Pan", 0.25));
    CHECK(engine.set(programmer, 12, "pan", 0.75)); // spelling forgiven
    CHECK_NEAR(engine.value(12, "Pan").value_or(-1), 0.75, 1e-12);
    CHECK(!engine.set(programmer, 12, "Zoom", 0.5)); // fixture lacks it
    CHECK(!engine.set(999, 12, "Dimmer", 0.5));
    const auto explain = engine.explain(12, "Pan");
    CHECK(explain.known && explain.winnerSource == "programmer");
    CHECK(explain.contributions.size() == 2);
    CHECK(explain.text.find("programmer") != std::string::npos);

    // Release reveals the layer underneath.
    CHECK(engine.release(programmer, 12, "Pan"));
    CHECK_NEAR(engine.value(12, "Pan").value_or(-1), 0.25, 1e-12);
    CHECK(engine.release(playback, 12, "Pan"));
    CHECK_NEAR(engine.value(12, "Pan").value_or(-1), 0.5, 1e-12); // default

    // Atomic setMany / recall: one bad fixture changes nothing.
    CHECK(!engine.setMany(programmer, std::vector<int>{12, 99}, "Dimmer", 1.0));
    CHECK_NEAR(engine.value(13, "Dimmer").value_or(-1), 0.0, 1e-12);
    CHECK(engine.setMany(programmer, std::vector<int>{12, 13}, "Dimmer", 0.6));
    CHECK_NEAR(engine.value(13, "Dimmer").value_or(-1), 0.6, 1e-12);
    FixtureValueSet preset;
    preset.set(12, "ColorAdd_R", 1.0);
    preset.set(20, "ColorAdd_B", 0.5);
    CHECK(engine.recall(playback, preset));
    CHECK_NEAR(engine.value(20, "ColorAdd_B").value_or(-1), 0.5, 1e-12);
    FixtureValueSet badPreset;
    badPreset.set(20, "Dimmer", 1.0); // par has no dimmer
    CHECK(!engine.recall(playback, badPreset));

    // Encoder adjust from merged value; wrap attribute wraps.
    const auto adjusted = engine.adjust(programmer, 13, "Dimmer", 0.1);
    CHECK_NEAR(adjusted.value_or(-1), 0.7, 1e-9);
    CHECK(engine.encoder(programmer, 13, "Dimmer", 255).has_value());
    CHECK_NEAR(engine.value(13, "Dimmer").value_or(-1), 1.0, 1e-9); // clamped

    // Fades on the virtual clock, with delay and changed reporting.
    engine.clearAll();
    engine.tick(0.0); // flush change report
    FadeSpec fade;
    fade.seconds = 2.0;
    CHECK(engine.set(playback, 12, "Dimmer", 1.0, fade));
    CHECK(engine.anyFading());
    auto changed = engine.tick(1.0);
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 0.5, 1e-9);
    CHECK(changed.size() == 1 && changed[0].attribute == "Dimmer");
    CHECK_NEAR(changed[0].previous, 0.0, 1e-9);
    engine.tick(1.0);
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 1.0, 1e-12);
    CHECK(!engine.anyFading());
    changed = engine.tick(1.0); // static: nothing reported
    CHECK(changed.empty());

    FadeSpec delayed;
    delayed.seconds = 1.0;
    delayed.delaySeconds = 1.0;
    CHECK(engine.set(playback, 12, "Dimmer", 0.0, delayed));
    engine.tick(0.5);
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 1.0, 1e-12); // holding
    engine.tick(1.0); // 0.5 delay left + 0.5 fade
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 0.5, 1e-9);
    engine.tick(0.5);
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 0.0, 1e-12);

    // Fading release lands on the underlying source without a jump.
    CHECK(engine.set(playback, 12, "Dimmer", 0.4));
    CHECK(engine.set(programmer, 12, "Dimmer", 0.9));
    FadeSpec relFade;
    relFade.seconds = 1.0;
    CHECK(engine.release(programmer, 12, "Dimmer", relFade));
    engine.tick(0.5);
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 0.65, 1e-9);
    engine.tick(0.5);
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 0.4, 1e-12);
    CHECK(!engine.isTouched(12, "Dimmer") || engine.stats().contributions >= 1);

    // Master section: GM/blackout hit Dimmer, and colour-add on the par
    // (no dimmer), but never Pan. Requested values are untouched.
    CHECK(engine.set(programmer, 12, "Pan", 0.25));
    CHECK(engine.set(playback, 20, "ColorAdd_R", 0.8));
    engine.setGrandMaster(0.5);
    CHECK_NEAR(engine.outputValue(12, "Dimmer").value_or(-1), 0.2, 1e-12);
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 0.4, 1e-12);
    CHECK_NEAR(engine.outputValue(20, "ColorAdd_R").value_or(-1), 0.4, 1e-12);
    CHECK_NEAR(engine.outputValue(12, "Pan").value_or(-1), 0.25, 1e-12);
    engine.setBlackout(true);
    CHECK_NEAR(engine.outputValue(12, "Dimmer").value_or(-1), 0.0, 1e-12);
    CHECK_NEAR(engine.outputValue(12, "Pan").value_or(-1), 0.25, 1e-12);
    engine.setBlackout(false);
    engine.setGrandMaster(1.0);
    CHECK_NEAR(engine.outputValue(12, "Dimmer").value_or(-1), 0.4, 1e-12);

    // Highlight + park (output only).
    engine.setHighlight(12);
    CHECK_NEAR(engine.outputValue(12, "Dimmer").value_or(-1), 1.0, 1e-12);
    CHECK_NEAR(engine.outputValue(13, "Dimmer").value_or(-1), 0.0, 1e-12);
    engine.setHighlight(std::nullopt);
    CHECK(engine.park(12));
    CHECK(engine.isParked(12));
    CHECK(engine.set(playback, 12, "Dimmer", 1.0));
    CHECK_NEAR(engine.outputValue(12, "Dimmer").value_or(-1), 0.4, 1e-12); // frozen
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 1.0, 1e-12);
    CHECK(engine.unpark(12));
    CHECK_NEAR(engine.outputValue(12, "Dimmer").value_or(-1), 1.0, 1e-12);

    // Capture / home / locate / copy / swap.
    const auto captured = engine.capture(true);
    CHECK(captured.has(12, "Dimmer"));
    CHECK(engine.home(programmer, std::vector<int>{12}));
    CHECK_NEAR(engine.value(12, "Pan").value_or(-1), 0.5, 1e-12);
    CHECK(engine.locate(programmer, std::vector<int>{13}));
    CHECK_NEAR(engine.value(13, "Dimmer").value_or(-1), 1.0, 1e-12);
    CHECK(engine.copyValues(programmer, 13, 12));
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 1.0, 1e-12);
    CHECK(engine.set(programmer, 13, "Dimmer", 0.2));
    CHECK(engine.release(playback, 12, "Dimmer")); // else HTP playback holds 12 at full
    CHECK(engine.swapValues(programmer, 12, 13));
    CHECK_NEAR(engine.value(12, "Dimmer").value_or(-1), 0.2, 1e-12);
    CHECK_NEAR(engine.value(13, "Dimmer").value_or(-1), 1.0, 1e-12);

    // Disabled source drops out of the merge but keeps its values.
    CHECK(engine.setSourceEnabled(programmer, false));
    CHECK_NEAR(engine.value(13, "Dimmer").value_or(-1), 0.0, 1e-12);
    CHECK(engine.setSourceEnabled(programmer, true));
    CHECK_NEAR(engine.value(13, "Dimmer").value_or(-1), 1.0, 1e-12);

    // Frame output lands at patched addresses with defaults filled.
    std::map<int, std::array<std::uint8_t, 512>> frames;
    const auto report = engine.writeAllFrames(frames);
    CHECK(report.fixturesWritten == 3);
    CHECK(frames[1][99] == 51);   // fixture 12 Dimmer 0.2 -> 51
    CHECK(frames[1][100] == 255); // Shutter default
    CHECK(frames[1][199] == 204); // par red 0.8 -> 204 at address 200

    // Removing a fixture/source cleans up contributions.
    CHECK(engine.removeSource(playback));
    CHECK(engine.sourceId("playback") == -1);
    CHECK(engine.removeFixture(20));
    CHECK(!engine.value(20, "ColorAdd_R").has_value());
    const auto stats = engine.stats();
    CHECK(stats.fixtures == 2 && stats.sources == 1);
    CHECK(stats.sets > 0 && stats.ticks > 0);
}

// Attribute engine at scale: many fixtures, tick stays cheap and correct.
static void testAttributeScale() {
    const auto registry = core2::makeDefaultRegistry();
    AttributeEngine engine(registry);
    int address = 1, universe = 1;
    for (int id = 1; id <= 400; ++id) {
        auto bound = makeBinding(id, "M" + std::to_string(id), universe, address,
                                 moverMode(), registry);
        CHECK(bound.ok);
        CHECK(engine.addFixture(bound.binding));
        address += 10;
        if (address > 500) { address = 1; ++universe; }
    }
    const int playback = engine.addSource("playback", 0);
    std::vector<int> all;
    for (int id = 1; id <= 400; ++id) all.push_back(id);
    FadeSpec fade;
    fade.seconds = 4.0;
    CHECK(engine.setMany(playback, all, "Dimmer", 1.0, fade));
    CHECK(engine.setMany(playback, all, "Pan", 0.75, fade));
    for (int i = 0; i < 40; ++i) {
        const auto changed = engine.tick(0.1);
        if (i == 0) CHECK(changed.size() == 800);
    }
    CHECK_NEAR(engine.value(400, "Dimmer").value_or(-1), 1.0, 1e-9);
    CHECK_NEAR(engine.value(1, "Pan").value_or(-1), 0.75, 1e-9);
    CHECK(!engine.anyFading());
    std::map<int, std::array<std::uint8_t, 512>> frames;
    const auto report = engine.writeAllFrames(frames);
    CHECK(report.fixturesWritten == 400);
    CHECK(report.channelsWritten == 4000);
}

int main() {
    testMergeBasics();
    testMergeEquivalence();
    testMergePerf();
    testFixtureValues();
    testCueTracking();
    testAttributeEngine();
    testAttributeScale();
    std::cout << "core3 tests: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
