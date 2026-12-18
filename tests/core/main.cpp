// LUMEN core tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -Iinclude src/core/*.cpp tests/core/main.cpp -o /tmp/core_tests
#include "lumen/core/console.hpp"
#include "lumen/core/dmx_engine.hpp"
#include "lumen/core/effects.hpp"
#include "lumen/core/fixture.hpp"
#include "lumen/core/json.hpp"
#include "lumen/core/project.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

using namespace lumen::core;
namespace fs = std::filesystem;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static void testEncodeDecode() {
    CHECK(DmxEngine::encode(0xAB, 8) == std::vector<std::uint8_t>({0xAB}));
    CHECK(DmxEngine::encode(0x1234, 16) == std::vector<std::uint8_t>({0x12, 0x34}));
    CHECK(DmxEngine::encode(0xABCDEF, 24) == std::vector<std::uint8_t>({0xAB, 0xCD, 0xEF}));
    CHECK(DmxEngine::encode(0xDEADBEEF, 32) == std::vector<std::uint8_t>({0xDE, 0xAD, 0xBE, 0xEF}));
    for (int bits : {8, 16, 24, 32}) {
        const auto max = DmxEngine::maxValueForBits(bits);
        auto bytes = DmxEngine::encode(max / 3, bits);
        CHECK(DmxEngine::decode(bytes.data(), bits) == max / 3);
        auto nb = DmxEngine::encodeNormalized(0.5, bits);
        CHECK_NEAR(DmxEngine::decodeNormalized(nb.data(), bits), 0.5, 1.0 / 255.0);
    }
    CHECK(DmxEngine::encodeNormalized(2.0, 8)[0] == 255);   // clamped
    CHECK(DmxEngine::encodeNormalized(-1.0, 8)[0] == 0);
    bool threw = false;
    try { DmxEngine::encode(1, 12); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);
}

static void testEngineMerge() {
    DmxEngine e;
    CHECK(e.addUniverse(1));
    CHECK(!e.addUniverse(1));
    CHECK(e.addLayer("base", 0));
    CHECK(e.addLayer("fx", 10));
    CHECK(!e.addLayer("base", 5));
    // HTP: highest wins regardless of priority
    e.setChannel("base", 1, 1, 200, MergeMode::Htp);
    e.setChannel("fx", 1, 1, 100, MergeMode::Htp);
    CHECK(e.requestedValue(1, 1) == 200);
    e.setChannel("fx", 1, 1, 255, MergeMode::Htp);
    CHECK(e.requestedValue(1, 1) == 255);
    // LTP: higher priority layer wins even with lower value
    e.setChannel("base", 1, 2, 200, MergeMode::Ltp);
    e.setChannel("fx", 1, 2, 50, MergeMode::Ltp);
    CHECK(e.requestedValue(1, 2) == 50);
    // release falls back
    e.releaseChannel("fx", 1, 2);
    CHECK(e.requestedValue(1, 2) == 200);
    // disabled layer ignored
    e.setLayerEnabled("base", false);
    CHECK(e.requestedValue(1, 1) == 255);
    CHECK(e.requestedValue(1, 2) == 0);
    e.setLayerEnabled("base", true);
    // grand master + blackout: requested vs effective
    e.setGrandMaster(0.5);
    CHECK(e.requestedValue(1, 1) == 255);
    CHECK(e.effectiveValue(1, 1) == 128);
    e.setBlackout(true);
    CHECK(e.effectiveValue(1, 1) == 0);
    CHECK(e.requestedValue(1, 1) == 255);
    e.setBlackout(false);
    e.setGrandMaster(1.0);
    // multi-universe + attribute write/read
    CHECK(e.setAttributeNormalized("fx", 2, 10, 16, 0.5));
    CHECK(e.hasUniverse(2));
    CHECK_NEAR(e.attributeNormalized(2, 10, 16).value_or(-1), 0.5, 0.001);
    CHECK(!e.setAttribute("fx", 2, 512, 16, 1));      // crosses boundary
    CHECK(e.setAttribute("fx", 2, 511, 16, 0xFFFF));
    CHECK(e.attributeValue(2, 511, 16).value_or(0) == 0xFFFF);
    CHECK(!e.setChannel("nope", 1, 1, 1));
    CHECK(!e.setChannel("fx", 1, 0, 1));
    CHECK(!e.setChannel("fx", 1, 513, 1));
    // snapshot immutability + virtual clock
    e.advanceTime(1.5);
    auto snap = e.snapshot();
    CHECK(snap.value(1, 1) == 255);
    CHECK_NEAR(snap.timeSeconds, 1.5, 1e-9);
    e.setChannel("fx", 1, 1, 0, MergeMode::Ltp);
    CHECK(snap.value(1, 1) == 255);                    // snapshot unchanged
    auto snap2 = e.snapshot();
    CHECK(snap2.frame == snap.frame + 1);
    // monitor + diagnostics
    auto mon = e.universeMonitor(1);
    CHECK(mon.size() == 512);
    CHECK(mon[0].channel == 1);
    auto diag = e.diagnostics();
    CHECK(diag.universeCount == 2);
    CHECK(diag.layerCount == 2);
    CHECK(diag.touchedChannels >= 2);
    e.clearAllLayers();
    CHECK(e.requestedValue(1, 2) == 0);
}

static void testPatch() {
    PatchManager pm;
    CHECK(pm.addProfile(makeDimmerProfile()).ok);
    CHECK(pm.addProfile(makeRgbwProfile()).ok);
    CHECK(pm.addProfile(makeMovingHeadProfile()).ok);
    FixtureProfile bad; bad.id = "bad"; bad.modes = {{"m", {{"X", 12, 0}}}};
    CHECK(!pm.addProfile(bad).ok);
    CHECK(pm.patch({1, "F1", "generic-dimmer", "1ch", 1, 1}).ok);
    CHECK(!pm.patch({1, "dup", "generic-dimmer", "1ch", 1, 5}).ok);      // id taken
    CHECK(!pm.patch({2, "col", "generic-rgbw", "5ch", 1, 1}).ok);        // collision
    CHECK(pm.patch({2, "W1", "generic-rgbw", "5ch", 1, 2}).ok);
    CHECK(!pm.patch({3, "oob", "generic-rgbw", "5ch", 1, 510}).ok);      // 510+5 > 512
    CHECK(!pm.patch({3, "unk", "nope", "5ch", 1, 100}).ok);
    // atomic batch: one bad entry -> none applied
    auto batch = pm.patchBatch({{3, "A", "generic-dimmer", "1ch", 1, 10},
                                {4, "B", "generic-dimmer", "1ch", 1, 2}}); // 4 collides with wash
    CHECK(!batch.ok);
    CHECK(pm.fixture(3) == nullptr);
    CHECK(pm.patchBatch({{3, "A", "generic-dimmer", "1ch", 1, 10},
                         {4, "B", "generic-dimmer", "1ch", 1, 11}}).ok);
    // occupancy / free address
    auto occ = pm.occupancy(1);
    CHECK(occ[0] == 1 && occ[1] == 2 && occ[5] == 2 && occ[6] == 0);
    CHECK(pm.findFreeAddress(1, 1) == 7);
    CHECK(!pm.isFree(1, 2, 5));
    CHECK(pm.isFree(1, 20, 5));
    // move / duplicate
    CHECK(pm.move(4, 2, 1).ok);
    CHECK(!pm.move(4, 1, 1).ok);                                        // collision
    CHECK(pm.duplicate(2, 5, 1, 20).ok);
    CHECK(pm.fixture(5)->modeName == "5ch");
    // groups
    CHECK(pm.createGroup(1, "All", {1, 2, 3}).ok);
    CHECK(!pm.createGroup(1, "again").ok);
    CHECK(!pm.createGroup(2, "bad", {99}).ok);
    CHECK(pm.addToGroup(1, 4).ok);
    CHECK(pm.group(1)->fixtureIds.size() == 4);
    CHECK(pm.removeFromGroup(1, 4).ok);
    // undo/redo
    CHECK(pm.canUndo());
    CHECK(pm.undo());                                                    // undo removeFromGroup
    CHECK(pm.group(1)->fixtureIds.size() == 4);
    CHECK(pm.redo());
    CHECK(pm.group(1)->fixtureIds.size() == 3);
    CHECK(pm.unpatch(5).ok);
    CHECK(pm.fixture(5) == nullptr);
    CHECK(pm.undo());
    CHECK(pm.fixture(5) != nullptr);
    CHECK(pm.validate().empty());
}

// Regression for the linear-time validate/findFree/batch rewrite: error
// precedence, smallest-id collider, out-of-range occupants, atomicity.
static void testPatchValidateSemantics() {
    PatchManager pm;
    CHECK(pm.addProfile(makeDimmerProfile()).ok);
    CHECK(pm.addProfile(makeRgbwProfile()).ok);
    // Forced invalid state via setState (project-load path).
    pm.setState({{5, "A", "generic-rgbw", "5ch", 1, 10},
                 {3, "B", "generic-rgbw", "5ch", 1, 12},   // overlaps 5 and 9
                 {9, "C", "generic-dimmer", "1ch", 1, 13},
                 {7, "D", "nope", "5ch", 1, 10},           // unknown: never collides
                 {8, "E", "generic-rgbw", "5ch", 1, -2},   // starts before 1, covers 1..3
                 {2, "F", "generic-dimmer", "1ch", 1, 2},  // collides with 8 only
                 {4, "G", "generic-dimmer", "1ch", 0, 1},  // bad universe
                 {6, "H", "generic-rgbw", "5ch", 1, 510}}, // past 512
                {{1, "Grp", {5, 99}}});
    const auto problems = pm.validate();
    CHECK(problems.size() == 9);
    if (problems.size() == 9) {
        CHECK(problems[0] == "fixture 2: collision with fixture 8 in universe 1");
        CHECK(problems[1] == "fixture 3: collision with fixture 5 in universe 1");
        CHECK(problems[2] == "fixture 4: universe must be >= 1");
        CHECK(problems[3] == "fixture 5: collision with fixture 3 in universe 1");
        CHECK(problems[4] == "fixture 6: address 510 + footprint 5 exceeds universe");
        CHECK(problems[5] == "fixture 7: unknown profile/mode: nope/5ch");
        CHECK(problems[6] == "fixture 8: address -2 + footprint 5 exceeds universe");
        CHECK(problems[7] == "fixture 9: collision with fixture 3 in universe 1");
        CHECK(problems[8] == "group 1 references missing fixture 99");
    }
    // findFreeAddress: first gap, exact fit at end, full universe, bad input.
    PatchManager pm2;
    CHECK(pm2.addProfile(makeDimmerProfile()).ok);
    std::vector<FixtureInstance> full;
    for (int i = 1; i <= 512; ++i)
        full.push_back({i, "D", "generic-dimmer", "1ch", 1, i});
    CHECK(pm2.patchBatch(full).ok);
    CHECK(pm2.findFreeAddress(1, 1) == -1);
    CHECK(pm2.findFreeAddress(2, 512) == 1);
    CHECK(pm2.findFreeAddress(1, 0) == -1);
    CHECK(pm2.findFreeAddress(1, 513) == -1);
    CHECK(pm2.unpatch(512).ok);
    CHECK(pm2.findFreeAddress(1, 1) == 512);
    CHECK(pm2.isFree(1, 512, 1));
    CHECK(!pm2.isFree(1, 511, 1));
    CHECK(pm2.isFree(1, 511, 1, 511)); // ignore self
    // Batch: intra-batch collision + duplicate id stay atomic, undo intact.
    const auto before = pm2.fixtureCount();
    CHECK(!pm2.patchBatch({{600, "X", "generic-dimmer", "1ch", 3, 1},
                           {601, "Y", "generic-dimmer", "1ch", 3, 1}}).ok);
    CHECK(!pm2.patchBatch({{600, "X", "generic-dimmer", "1ch", 3, 1},
                           {600, "Y", "generic-dimmer", "1ch", 3, 2}}).ok);
    CHECK(pm2.fixtureCount() == before);
    CHECK(pm2.fixture(600) == nullptr);
    CHECK(pm2.patchBatch({{600, "X", "generic-dimmer", "1ch", 3, 1}}).ok);
    CHECK(pm2.move(600, 3, 1).ok);  // move onto itself
    CHECK(!pm2.move(600, 1, 1).ok); // collision
    CHECK(pm2.undo());              // undo move-onto-itself
    CHECK(pm2.undo());              // undo batch
    CHECK(pm2.fixture(600) == nullptr);
    CHECK(pm2.redo());
    CHECK(pm2.fixture(600) != nullptr);
    CHECK(pm2.validate().empty());
}

static void testJson() {
    auto r = json::parse(R"({"a":1,"b":[true,null,"x\n\"y"],"c":{"d":2.5e2}})");
    CHECK(r.ok);
    CHECK(r.value.find("a")->asInt() == 1);
    CHECK(r.value.find("b")->asArray().size() == 3);
    CHECK(r.value.find("b")->asArray()[2].asString() == "x\n\"y");
    CHECK_NEAR(r.value.find("c")->find("d")->asNumber(), 250.0, 1e-9);
    auto round = json::parse(r.value.dump(true));
    CHECK(round.ok);
    CHECK(round.value == r.value);
    CHECK(!json::parse("{bad").ok);
    CHECK(!json::parse("[1,]").ok);
    CHECK(!json::parse("1 2").ok);
    CHECK(json::parse("\"\\u00e9\"").value.asString() == "\xc3\xa9"); // é in UTF-8
    json::Value v(json::Value::Object{});
    v.set("k", json::Value(3));
    v.set("k", json::Value(4));                                        // replace
    CHECK(v.find("k")->asInt() == 4);
    CHECK(v.dump() == "{\"k\":4}");
}

static void testConsole() {
    Console console;
    console.programmer.select({3, 1, 2});
    CHECK(console.programmer.selection() == std::vector<int>({3, 1, 2})); // order kept
    console.programmer.setAttribute("DIMMER", 0.5);
    CHECK_NEAR(console.programmer.value(1, "dimmer").value_or(0), 0.5, 1e-9);
    console.programmer.setAttribute(1, "PAN", 2.0);                     // clamped
    CHECK_NEAR(console.programmer.value(1, "PAN").value_or(0), 1.0, 1e-9);

    // presets + scopes
    Preset p; p.id = 1; p.pool = "COLOR"; p.scope = PresetScope::Selective;
    p.values[1] = {{"RED", 1.0}}; p.values[9] = {{"RED", 0.5}};
    CHECK(console.presets.store(p));
    console.programmer.clearValues();
    console.programmer.select({1});
    CHECK(console.presets.recall(*console.presets.find("color", 1), console.programmer) == 1);
    CHECK(!console.programmer.value(9, "RED").has_value());             // selective
    Preset g = p; g.id = 2; g.scope = PresetScope::Global;
    console.presets.store(g);
    CHECK(console.presets.recall(*console.presets.findAnyPool(2), console.programmer) == 2);
    CHECK(console.presets.poolNames() == std::vector<std::string>({"COLOR"}));

    // tracking vs cue-only + fade interpolation
    Sequence seq; seq.id = 1; seq.tracking = true;
    Cue c1; c1.number = 1; c1.values[1] = {{"DIMMER", 1.0}, {"RED", 1.0}};
    Cue c2; c2.number = 2; c2.fadeIn = 2.0; c2.values[1] = {{"DIMMER", 0.0}};
    seq.addCue(c1); seq.addCue(c2);
    CHECK(seq.go(0.0));
    CHECK_NEAR(seq.valuesAt(0.0)[1]["DIMMER"], 1.0, 1e-9);
    CHECK(seq.go(10.0));
    CHECK_NEAR(seq.valuesAt(11.0)[1]["DIMMER"], 0.5, 1e-9);             // mid-fade
    CHECK_NEAR(seq.settledValues()[1]["RED"], 1.0, 1e-9);               // tracked
    CHECK_NEAR(seq.valuesAt(12.0)[1]["DIMMER"], 0.0, 1e-9);
    CHECK(seq.back(20.0));
    CHECK(seq.currentCue()->number == 1);
    seq.tracking = false;
    CHECK(seq.gotoCue(2, 30.0));
    CHECK(seq.settledValues()[1].count("RED") == 0);                    // cue-only
    // follow
    Sequence f; f.id = 2;
    Cue f1; f1.number = 1; f1.follow = true; f1.followTime = 5.0; f1.values[1] = {{"DIMMER", 1}};
    Cue f2; f2.number = 2; f2.values[1] = {{"DIMMER", 0}};
    f.addCue(f1); f.addCue(f2);
    f.go(0.0); f.tick(4.0);
    CHECK(f.currentCue()->number == 1);
    f.tick(5.0);
    CHECK(f.currentCue()->number == 2);
    // delay
    Sequence d; Cue dc; dc.number = 1; dc.delay = 2; dc.fadeIn = 0; dc.values[1] = {{"DIMMER", 1}};
    d.addCue(dc); d.go(0.0);
    CHECK(d.valuesAt(1.0).empty() || d.valuesAt(1.0)[1].count("DIMMER") == 0);
    CHECK_NEAR(d.valuesAt(2.0)[1]["DIMMER"], 1.0, 1e-9);

    // executors / pages / flash
    ExecutorManager em;
    CHECK(em.assign(Executor{1, 1, "Main", 1, 0.5, false}));
    CHECK(em.assign(Executor{1, 2, "Page2", 1, 0.25, false}));
    CHECK(em.setFlash(1, 1, true));
    CHECK_NEAR(em.find(1, 1)->effectiveLevel(), 1.0, 1e-9);
    CHECK(em.setFader(1, 1, 2.0));
    CHECK_NEAR(em.find(1, 1)->fader, 1.0, 1e-9);
    CHECK(em.pageExecutors(2).size() == 1);
}

static void testCommandLine() {
    Project demo = Project::demoShow();
    DmxEngine engine; engine.addLayer("prog", 0);
    CommandLine cli;
    auto run = [&](const std::string& s) {
        return cli.execute(s, demo.console, &demo.patch, &engine, 0.0);
    };
    CHECK(run("FIX 1..6 AT 50").ok);
    CHECK(demo.console.programmer.selection().size() == 6);
    CHECK_NEAR(demo.console.programmer.value(3, "DIMMER").value_or(0), 0.5, 1e-9);
    CHECK(run("fix 1 + 3 - 1").ok);
    CHECK(demo.console.programmer.selection() == std::vector<int>({3}));
    CHECK(run("PAN AT 25").ok);
    CHECK_NEAR(demo.console.programmer.value(3, "PAN").value_or(0), 0.25, 1e-9);
    CHECK(run("GROUP 2 AT 100").ok);
    CHECK(demo.console.programmer.selection().size() == 4);
    CHECK(run("STORE CUE 9 SEQ 1 FADE 2").ok);
    CHECK(demo.console.sequences[1].cue(9) != nullptr);
    CHECK_NEAR(demo.console.sequences[1].cue(9)->fadeIn, 2.0, 1e-9);
    CHECK(run("STORE PRESET 7 POOL COLOR").ok);
    CHECK(run("CLEAR").ok);
    CHECK(demo.console.programmer.selection().empty());
    CHECK(run("PRESET 7").ok);
    CHECK(run("GO EXEC 1").ok);
    CHECK(demo.console.sequences[1].currentCue() != nullptr);
    CHECK(run("BACK").ok);
    CHECK(run("GOTO CUE 3").ok);
    CHECK(demo.console.sequences[1].currentCue()->number == 3);
    CHECK(run("FADER EXEC 1 80").ok);
    CHECK(run("FLASH EXEC 1 ON").ok);
    CHECK(run("BLACKOUT ON").ok && engine.blackout());
    CHECK(run("BLACKOUT OFF").ok && !engine.blackout());
    CHECK(run("GM 50").ok);
    CHECK_NEAR(engine.grandMaster(), 0.5, 1e-9);
    CHECK(run("PATCH FIX 31 PROFILE generic-dimmer UNIVERSE 3 ADDRESS 1").ok);
    CHECK(demo.patch.fixture(31) != nullptr);
    CHECK(run("UNPATCH FIX 31").ok);
    // diagnostics on bad input
    CHECK(!run("FIX AT 50").ok);
    CHECK(!run("FIX 1 AT 150").ok);
    CHECK(!run("WIBBLE 3").ok);
    CHECK(!run("GO EXEC 99").ok);
    CHECK(!run("").ok);
    CHECK(!run("STORE CUE").ok);
    auto bad = run("WIBBLE");
    CHECK(!bad.diagnostics.empty());
}

static void testEffects() {
    CHECK_NEAR(waveformValue(Waveform::Sine, 0.25), 1.0, 1e-9);
    CHECK_NEAR(waveformValue(Waveform::Sine, 0.0), 0.0, 1e-9);
    CHECK_NEAR(waveformValue(Waveform::Triangle, 0.5), 1.0, 1e-9);
    CHECK_NEAR(waveformValue(Waveform::Saw, 0.0), -1.0, 1e-9);
    CHECK(waveformValue(Waveform::Square, 0.1) == 1.0);
    CHECK(waveformValue(Waveform::Square, 0.6) == -1.0);
    CHECK(waveformValue(Waveform::Pulse, 0.1, 1, 0.25) == 1.0);
    CHECK(waveformValue(Waveform::Pulse, 0.5, 1, 0.25) == -1.0);
    // deterministic noise
    CHECK(waveformValue(Waveform::Noise, 0.37, 42) == waveformValue(Waveform::Noise, 0.37, 42));
    CHECK(waveformValue(Waveform::Noise, 0.37, 42) != waveformValue(Waveform::Noise, 0.37, 43));
    // phase distribution + frame-rate independence
    Phaser ph; ph.waveform = Waveform::Sine; ph.speedHz = 1.0;
    ph.amplitude = 0.5; ph.offset = 0.5; ph.phaseSpread = 1.0;
    auto at0 = ph.evaluateAll(4, 0.0);
    CHECK_NEAR(at0[0], 0.5, 1e-9);
    CHECK_NEAR(at0[1], 1.0, 1e-9);      // quarter phase ahead
    CHECK_NEAR(at0[2], 0.5, 1e-9);
    CHECK_NEAR(at0[3], 0.0, 1e-9);
    // same absolute time reached via different frame steps -> same value
    CHECK(ph.evaluate(0, 4, 0.3) == ph.evaluate(0, 4, 0.1 + 0.2));
    CHECK_NEAR(ph.evaluate(0, 4, 1.0), ph.evaluate(0, 4, 0.0), 1e-9); // 1 Hz period
    Phaser clampPh; clampPh.amplitude = 5.0; clampPh.offset = 0.5;
    for (double v : clampPh.evaluateAll(8, 0.13)) CHECK(v >= 0.0 && v <= 1.0);
    // engine
    EffectEngine fx;
    EffectInstance e; e.id = 1; e.attribute = "DIMMER"; e.fixtureIds = {1, 2, 3, 4}; e.phaser = ph;
    CHECK(fx.addEffect(e));
    CHECK(!fx.addEffect(e));
    auto vals = fx.valuesAt(0.0);
    CHECK(vals.size() == 4);
    CHECK_NEAR(vals[2]["DIMMER"], 1.0, 1e-9);
    fx.setRunning(1, false);
    CHECK(fx.valuesAt(0.0).empty());
}

static void testProject() {
    Project demo = Project::demoShow();
    CHECK(demo.patch.fixtureCount() == 14);
    CHECK(demo.patch.validate().empty());
    CHECK(demo.console.sequences[1].cues().size() == 3);
    const std::string text = demo.serialize();
    Project loaded;
    CHECK(loaded.deserialize(text).ok);
    CHECK(loaded.name == demo.name);
    CHECK(loaded.patch.fixtureCount() == 14);
    CHECK(loaded.patch.group(2) != nullptr);
    CHECK(loaded.console.presets.find("COLOR", 1) != nullptr);
    CHECK(loaded.console.sequences[1].cues().size() == 3);
    CHECK(loaded.console.executors.find(1, 1) != nullptr);
    CHECK(loaded.serialize() == text);                       // stable round-trip
    // checksum tamper detection
    std::string tampered = text;
    auto pos = tampered.find("LUMEN Demo Show");
    CHECK(pos != std::string::npos);
    tampered[pos] = 'X';
    Project p2;
    CHECK(!p2.deserialize(tampered).ok);
    CHECK(!p2.deserialize("not json").ok);
    CHECK(!p2.deserialize(R"({"format":"other","version":1,"payload":{}})").ok);
    // migration stub: v0 without executors loads fine
    auto env = demo.toJson();
    env.set("version", json::Value(0));
    Project p3;
    CHECK(p3.fromJson(env).ok);
    env.set("version", json::Value(99));
    CHECK(!p3.fromJson(env).ok);

    // atomic save / load / autosave / recovery on disk
    const fs::path dir = fs::temp_directory_path() / "lumen_core_tests";
    fs::create_directories(dir);
    const std::string path = (dir / "show.lumen").string();
    CHECK(demo.save(path).ok);
    CHECK(!fs::exists(path + ".tmp"));                       // tmp renamed away
    Project fromDisk;
    CHECK(fromDisk.load(path).ok);
    CHECK(fromDisk.patch.fixtureCount() == 14);
    CHECK(!Project::hasRecovery(path));
    demo.name = "Recovered Name";
    CHECK(demo.autosave(path).ok);
    CHECK(Project::hasRecovery(path));
    Project recovered;
    CHECK(recovered.recover(path).ok);
    CHECK(recovered.name == "Recovered Name");
    Project::clearAutosave(path);
    CHECK(!Project::hasRecovery(path));
    Project missing;
    CHECK(!missing.load((dir / "nope.lumen").string()).ok);
    // F1: oversize sparse file rejected by stat cap before reading (no OOM),
    // named error, in-memory project untouched.
    const std::string big = (dir / "big.lumen").string();
    { std::ofstream f(big, std::ios::binary); }
    fs::resize_file(big, kMaxProjectFileBytes + 1);
    Project guarded;
    guarded.name = "Keep Me";
    const auto tooBig = guarded.load(big);
    CHECK(!tooBig.ok);
    CHECK(tooBig.error.find("file too large") != std::string::npos);
    CHECK(tooBig.error.find("kMaxProjectFileBytes") != std::string::npos);
    CHECK(guarded.name == "Keep Me");
    fs::remove_all(dir);
}

int main() {
    testEncodeDecode();
    testEngineMerge();
    testPatch();
    testPatchValidateSemantics();
    testJson();
    testConsole();
    testCommandLine();
    testEffects();
    testProject();
    std::cout << "core tests: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
