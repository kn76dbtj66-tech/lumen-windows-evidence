// LUMEN engine end-to-end tests: patch -> programmer/cues/effects/director
// -> layer merge -> DMX frames, plus AI hooks, C API, allocation-free frame
// loop and frame-time benchmarks.
// Build (from repo root):
//   g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/engine/ + src/core/ sources
//       src/ai/neural_director.cpp src/audio/director.cpp
//       src/audio/audio_intelligence.cpp tests/engine/main.cpp -o engine_tests
// Run from repo root so ai/models/neural_director_v1.json is found.
#include "lumen/engine/c_api.h"
#include "lumen/engine/show_engine.hpp"

#include <chrono>
#include <cstddef>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <new>
#include <string>
#if defined(_WIN32)
#include <malloc.h>  // _aligned_malloc/_aligned_free (no posix_memalign)
#endif
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"  // malloc/free pair below
#endif

namespace {
// Every allocation goes through rawAlloc so operator delete can pair it
// correctly: _aligned_malloc memory must be freed with _aligned_free.
void* rawAlloc(std::size_t n, std::size_t align) {
    if (align < sizeof(void*)) align = sizeof(void*);
#if defined(_WIN32)
    return _aligned_malloc(n ? n : 1, align);
#else
    void* p = nullptr;
    return posix_memalign(&p, align, n ? n : 1) == 0 ? p : nullptr;
#endif
}
void rawFree(void* p) {
#if defined(_WIN32)
    _aligned_free(p);
#else
    std::free(p);
#endif
}
}  // namespace

// ---- allocation counter (proves the frame loop is allocation-free) ----
static bool g_countingAllocs = false;
static long long g_allocCount = 0;
void* operator new(std::size_t n) {
    if (g_countingAllocs) ++g_allocCount;
    void* p = rawAlloc(n, alignof(std::max_align_t));
    if (!p) throw std::bad_alloc();
    return p;
}
void* operator new[](std::size_t n) { return operator new(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
    try { return operator new(n); } catch (...) { return nullptr; }
}
void* operator new[](std::size_t n, const std::nothrow_t& t) noexcept {
    return operator new(n, t);
}
void* operator new(std::size_t n, std::align_val_t align) {
    if (g_countingAllocs) ++g_allocCount;
    void* p = rawAlloc(n, static_cast<std::size_t>(align));
    if (!p) throw std::bad_alloc();
    return p;
}
void* operator new[](std::size_t n, std::align_val_t align) {
    return operator new(n, align);
}
void operator delete(void* p) noexcept { rawFree(p); }
void operator delete[](void* p) noexcept { rawFree(p); }
void operator delete(void* p, std::size_t) noexcept { rawFree(p); }
void operator delete[](void* p, std::size_t) noexcept { rawFree(p); }
void operator delete(void* p, std::align_val_t) noexcept { rawFree(p); }
void operator delete[](void* p, std::align_val_t) noexcept { rawFree(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { rawFree(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { rawFree(p); }

using namespace lumen::engine;
namespace core = lumen::core;
namespace audio = lumen::audio;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

// Demo layout: front dimmers U1 ch1-6; wash 11 U1 @101 (DIM,R,G,B,W);
// spot 21 U2 @1 (PAN16,TILT16,DIM,SHUTTER,R,G,B,ZOOM,FOCUS) -> DIM=ch5.

static void testCueGoFadeTrackingFollow() {
    ShowEngine e = ShowEngine::createDemoShow();
    CHECK(e.fixtureCount() == 14);
    CHECK(e.currentCueNumber() == 0);
    CHECK(e.dmxChannel(1, 1) == 0);
    CHECK(e.go());                       // cue 1 House, fade 3s, front 0.8
    CHECK(e.currentCueNumber() == 1);
    e.advance(1.5);                      // mid-fade
    CHECK_NEAR(e.dmxChannel(1, 1), 102, 3);
    e.advance(1.6);                      // settled: 0.8*255 = 204
    CHECK(e.dmxChannel(1, 1) == 204);
    CHECK(e.dmxChannel(1, 6) == 204);

    CHECK(e.go());                       // cue 2 Opening, fade 2s, follow 4s
    e.advance(2.1);
    CHECK(e.dmxChannel(1, 101) == 255);  // wash dimmer
    CHECK(e.dmxChannel(1, 102) == 255);  // wash red
    CHECK(e.dmxChannel(1, 104) == 51);   // wash blue 0.2
    CHECK(e.dmxChannel(1, 1) == 204);    // front tracked from cue 1
    CHECK(e.dmxChannel(2, 5) == 255);    // spot dimmer
    CHECK(e.currentCueNumber() == 2);
    e.advance(2.0);                      // follow fires at start+4s
    CHECK(e.currentCueNumber() == 3);
    e.advance(1.1);                      // Finale fade 1s
    CHECK(e.dmxChannel(1, 1) == 255);
    CHECK(e.dmxChannel(1, 105) == 255);  // wash white
    CHECK(e.dmxChannel(1, 102) == 255);  // red tracked through cue 3
    CHECK(!e.go());                      // already at last cue

    CHECK(e.back());                     // back to Opening (fadeIn 2s)
    e.advance(2.1);
    CHECK(e.currentCueNumber() == 2);
    CHECK(e.dmxChannel(1, 1) == 204);
    CHECK(e.gotoCue(1));
    e.advance(3.1);
    CHECK(e.dmxChannel(1, 101) == 0);    // wash dimmer tracked state at cue 1: absent
    CHECK(!e.gotoCue(99));
}

static void testCueOnlyAndStore() {
    core::Project p;
    p.patch.addProfile(core::makeRgbwProfile());
    CHECK(p.patch.patch({11, "Wash", "generic-rgbw", "5ch", 1, 101}).ok);
    core::Sequence& seq = p.console.sequence(1);
    seq.tracking = false;                // cue-only
    core::Cue c1; c1.number = 1; c1.fadeIn = 0;
    c1.values[11] = {{"DIMMER", 1.0}, {"RED", 1.0}};
    core::Cue c2; c2.number = 2; c2.fadeIn = 0;
    c2.values[11] = {{"BLUE", 1.0}};
    seq.addCue(c1); seq.addCue(c2);
    ShowEngine e;
    e.loadProject(p);
    CHECK(e.go()); e.tick();
    CHECK(e.dmxChannel(1, 102) == 255);
    CHECK(e.go()); e.tick();
    CHECK(e.dmxChannel(1, 104) == 255);  // blue
    CHECK(e.dmxChannel(1, 102) == 0);    // red released (cue-only, no tracking)
    CHECK(e.dmxChannel(1, 101) == 0);    // dimmer released too

    // Store programmer as cue, clear, recall via goto.
    CHECK(e.setProgrammerAttribute(11, "GREEN", 0.5));
    CHECK(e.storeCueFromProgrammer(5, "Stored", 0.0));
    e.clearProgrammer();
    CHECK(e.gotoCue(5)); e.tick();
    CHECK_NEAR(e.dmxChannel(1, 103), 128, 1);
}

static void testProgrammerOverride() {
    ShowEngine e = ShowEngine::createDemoShow();
    e.go(); e.advance(3.1); e.go(); e.advance(2.1);  // Opening settled
    CHECK(e.dmxChannel(1, 102) == 255);
    CHECK(e.setProgrammerAttribute(11, "RED", 0.0)); // LTP override downwards
    e.tick();
    CHECK(e.dmxChannel(1, 102) == 0);
    CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.25));
    e.tick();
    CHECK_NEAR(e.dmxChannel(1, 101), 64, 1);         // programmer beats HTP
    CHECK(e.releaseProgrammerAttribute(11, "DIMMER"));
    e.tick();
    CHECK(e.dmxChannel(1, 101) == 255);              // falls back to cue
    e.clearProgrammer(); e.tick();
    CHECK(e.dmxChannel(1, 102) == 255);
    CHECK(!e.setProgrammerAttribute(999, "RED", 1.0));
    CHECK(!e.setProgrammerAttribute(11, "PAN", 1.0));  // wash has no pan
    // 16-bit attribute encoding, programmer over pan effect.
    CHECK(e.setProgrammerAttribute(21, "PAN", 1.0));
    e.tick();
    CHECK(e.dmxChannel(2, 1) == 255 && e.dmxChannel(2, 2) == 255);
    CHECK(e.setProgrammerAttribute(21, "PAN", 0.5));
    e.tick();
    CHECK(e.dmxChannel(2, 1) == 128 && e.dmxChannel(2, 2) == 0);
}

static void testEffects() {
    ShowEngine e = ShowEngine::createDemoShow();
    e.go(); e.advance(3.1); e.go(); e.advance(2.1);
    // Demo pan phaser: spots at different phases.
    const int pan21 = e.dmxChannel(2, 1), pan22 = e.dmxChannel(2, 12);
    CHECK(pan21 != pan22);
    // Add a dimmer chase on washes: modulates below cue level (LTP layer).
    core::EffectInstance fx;
    fx.id = 2; fx.name = "Wash chase"; fx.attribute = "DIMMER";
    fx.fixtureIds = {11, 12, 13, 14};
    fx.phaser.speedHz = 1.0; fx.phaser.amplitude = 0.5; fx.phaser.offset = 0.5;
    fx.phaser.phaseSpread = 1.0;
    CHECK(e.addEffect(fx));
    CHECK(!e.addEffect(fx));             // duplicate id
    e.tick(0);
    const int d11a = e.dmxChannel(1, 101), d12a = e.dmxChannel(1, 106);
    CHECK(d11a != d12a);                 // phase spread across fixtures
    e.advance(0.25);
    CHECK(e.dmxChannel(1, 101) != d11a); // modulates over time
    CHECK(e.setEffectRunning(2, false));
    e.tick();
    CHECK(e.dmxChannel(1, 101) == 255);  // back to cue level
    CHECK(e.removeEffect(2));
    CHECK(!e.removeEffect(2));
}

static void testDirectorRuleAndNeural() {
    ShowEngine e = ShowEngine::createDemoShow();
    e.go(); e.advance(3.1); e.go(); e.advance(2.1);  // washes red from cue
    AudioState intro; intro.section = audio::Section::Intro; intro.energy = 0.2;
    intro.bassRatio = 0.3; intro.bpm = 100;
    CHECK(e.directorSimulate(intro, false));
    e.tick();
    const int introRed = e.dmxChannel(1, 102), introBlue = e.dmxChannel(1, 104);
    CHECK(introBlue > introRed);         // intro palette is blue-dominant
    CHECK(e.dmxChannel(1, 101) == 255);  // HTP: director cannot dim below cue

    AudioState drop; drop.section = audio::Section::Drop; drop.energy = 0.95;
    drop.bassRatio = 0.5; drop.bpm = 140;
    CHECK(e.directorSimulate(drop, false));
    e.tick();
    CHECK(e.dmxChannel(1, 102) == 255);  // drop palette[0] is red
    CHECK(e.dmxChannel(1, 102) != introRed);
    CHECK(e.directorState().intent.intensity <= 0.9);   // safety cap
    CHECK(e.directorState().intent.strobeHz <= 3.0);    // photosafety cap
    CHECK(!e.directorState().safetyViolations.empty());
    CHECK(e.directorState().intent.provenance.find("rule-based") != std::string::npos);
    CHECK(!e.directorState().neuralUsed);

    // Neural path must fail honestly without a model.
    std::string error;
    CHECK(!e.directorSimulate(drop, true, &error));
    CHECK(!error.empty());

    const char* candidates[] = {"ai/models/neural_director_v1.json",
                                "../ai/models/neural_director_v1.json",
                                "../../ai/models/neural_director_v1.json"};
    bool loaded = false;
    for (const char* path : candidates)
        if (e.loadNeuralModel(path, &error)) { loaded = true; break; }
    CHECK(loaded);
    if (loaded) {
        CHECK(e.directorSimulate(drop, true, &error));
        e.tick();
        CHECK(e.directorState().neuralUsed);
        CHECK(e.directorState().intent.palette.size() >= 2);
        CHECK(e.directorState().intent.provenance.find("synthetic") != std::string::npos);
        CHECK(e.directorState().intent.intensity <= 0.9);
        CHECK(e.directorState().intent.strobeHz <= 3.0);
        // Different musical input -> different intent (not a constant).
        const auto dropPalette = e.directorState().intent.palette;
        CHECK(e.directorSimulate(intro, true));
        const auto& introPalette = e.directorState().intent.palette;
        bool paletteDiffers = introPalette.size() != dropPalette.size();
        for (std::size_t i = 0; !paletteDiffers && i < introPalette.size(); ++i)
            paletteDiffers = std::abs(introPalette[i].r - dropPalette[i].r) > 1e-9 ||
                             std::abs(introPalette[i].g - dropPalette[i].g) > 1e-9 ||
                             std::abs(introPalette[i].b - dropPalette[i].b) > 1e-9;
        CHECK(paletteDiffers);
    }
    e.setDirectorEnabled(false);
    e.tick();
    CHECK(e.dmxChannel(1, 102) == 255);  // cue look returns
}

static void testGrandMasterBlackoutSnapshotDeterminism() {
    ShowEngine e = ShowEngine::createDemoShow();
    e.go(); e.advance(3.1);
    CHECK(e.dmxChannel(1, 1) == 204);
    e.setGrandMaster(0.5); e.tick();
    CHECK(e.dmxChannel(1, 1) == 102);          // intensity halved
    CHECK(e.requestedChannel(1, 1) == 204);    // requested preserved
    e.setGrandMaster(1.0);
    e.setBlackout(true); e.tick();
    CHECK(e.currentFrame().activeChannels() == 0);
    CHECK(e.requestedChannel(1, 1) == 204);
    e.setBlackout(false); e.tick();
    CHECK(e.dmxChannel(1, 1) == 204);

    // Snapshot immutability within the rotating-buffer window.
    OwnedFrame owned = e.copyFrame();
    FrameView view = e.currentFrame();
    e.setProgrammerAttribute(1, "DIMMER", 0.0);
    e.tick();
    CHECK(e.dmxChannel(1, 1) == 0);
    CHECK(view.channel(1, 1) == 204);
    CHECK(owned.channel(1, 1) == 204);

    // Determinism: identical call sequences -> byte-identical frames.
    ShowEngine a = ShowEngine::createDemoShow(), b = ShowEngine::createDemoShow();
    for (ShowEngine* eng : {&a, &b}) {
        eng->go(); eng->advance(3.1); eng->go(); eng->advance(1.3);
        AudioState drop; drop.section = audio::Section::Drop; drop.energy = 0.9;
        eng->directorSimulate(drop, false);
        eng->setProgrammerAttribute(11, "GREEN", 0.33);
        eng->runFrames(37);
    }
    bool identical = a.currentFrame().universes.size() == b.currentFrame().universes.size();
    for (std::size_t i = 0; identical && i < a.currentFrame().universes.size(); ++i)
        identical = a.currentFrame().universes[i].effective ==
                    b.currentFrame().universes[i].effective;
    CHECK(identical);
    CHECK_NEAR(a.now(), b.now(), 1e-12);
}

static void testDmxEngineMirrorEquivalence() {
    ShowEngine e = ShowEngine::createDemoShow();
    e.go(); e.advance(3.1); e.go(); e.advance(2.1);
    AudioState drop; drop.section = audio::Section::Drop; drop.energy = 0.8;
    e.directorSimulate(drop, false);
    e.setProgrammerAttribute(12, "BLUE", 0.77);
    e.tick();
    const core::DmxEngine& mirror = e.syncToDmxEngine();
    CHECK(mirror.layerNames().size() == 10);  // + sneak pri 38  // + park 50, highlight 45
    bool match = true;
    for (int u : e.universeIds())
        for (int ch = 1; ch <= 512; ++ch)
            if (mirror.requestedValue(u, ch) != e.requestedChannel(u, ch)) match = false;
    CHECK(match);
}

static void testAiHooks() {
    ShowEngine e = ShowEngine::createDemoShow();
    e.go(); e.advance(3.1);
    auto& hooks = e.aiHooks();
    CHECK(hooks.subsystems().size() == 8);
    for (const auto& sub : hooks.subsystems()) {
        CHECK(!hooks.snapshot(sub).empty());
        CHECK(!hooks.description(sub).empty());
    }
    CHECK(hooks.snapshotAllJson().find("\"director\"") != std::string::npos);

    // Programmer: suggest previews without mutating, apply, rollback.
    AiIntent set;
    set.subsystem = kSubsystemProgrammer; set.action = "set";
    set.params = {{"fixture", 1}, {"value", 0.0}};
    set.text = {{"attribute", "DIMMER"}};
    set.explanation = "black out front 1 for the verse";
    AiProposal p = hooks.suggest(set);
    CHECK(p.valid);
    CHECK(p.preview.changedChannels >= 1);
    CHECK(p.explanation.find("verse") != std::string::npos);
    CHECK(e.dmxChannel(1, 1) == 204);            // suggest did not mutate
    std::string error;
    CHECK(hooks.apply(p.id, &error));
    e.tick();
    CHECK(e.dmxChannel(1, 1) == 0);
    CHECK(!hooks.apply(p.id, &error));            // double apply refused
    CHECK(hooks.rollback(p.id, &error));
    e.tick();
    CHECK(e.dmxChannel(1, 1) == 204);

    // Invalid intents: rejected at suggest, refused at apply.
    AiIntent bad = set; bad.params["fixture"] = 999;
    AiProposal badP = hooks.suggest(bad);
    CHECK(!badP.valid && !badP.errors.empty());
    CHECK(!hooks.apply(badP.id, &error));
    AiIntent badValue = set; badValue.params["value"] = 2.0;
    CHECK(!hooks.suggest(badValue).valid);
    AiIntent unknown; unknown.subsystem = "lasers"; unknown.action = "fire";
    CHECK(!hooks.suggest(unknown).valid);

    // Cues go + rollback.
    AiIntent go; go.subsystem = kSubsystemCues; go.action = "go";
    AiProposal goP = hooks.suggest(go);
    CHECK(goP.valid && goP.preview.changedChannels > 0);
    CHECK(hooks.apply(goP.id, &error));
    CHECK(e.currentCueNumber() == 2);
    CHECK(hooks.rollback(goP.id, &error));
    CHECK(e.currentCueNumber() == 1);

    // Effects add + rollback.
    const std::size_t fxBefore = e.effectCount();
    AiIntent fx; fx.subsystem = kSubsystemEffects; fx.action = "add";
    fx.params = {{"id", 9}, {"firstFixture", 11}, {"lastFixture", 14},
                 {"speed", 2.0}, {"amplitude", 0.4}, {"offset", 0.5}};
    fx.text = {{"attribute", "DIMMER"}, {"waveform", "SINE"}};
    AiProposal fxP = hooks.suggest(fx);
    CHECK(fxP.valid);
    CHECK(hooks.apply(fxP.id, &error));
    CHECK(e.effectCount() == fxBefore + 1);
    CHECK(hooks.rollback(fxP.id, &error));
    CHECK(e.effectCount() == fxBefore);

    // Effect stack: explicit non-contiguous selection + duty, update in
    // place with rollback, strict rejection (no silent fixture drop).
    AiIntent fx2; fx2.subsystem = kSubsystemEffects; fx2.action = "add";
    fx2.params = {{"id", 21}, {"speed", 1.5}, {"amplitude", 0.35},
                  {"offset", 0.5}, {"phaseSpread", 0.5},
                  {"pulseWidth", 0.25}, {"running", 1}};
    fx2.text = {{"attribute", "DIMMER"}, {"waveform", "SQUARE"},
                {"fixtures", "11,13"}, {"name", "Stack test"}};
    AiProposal fx2P = hooks.suggest(fx2);
    CHECK(fx2P.valid);
    CHECK(hooks.apply(fx2P.id, &error));
    CHECK(e.effectCount() == fxBefore + 1);
    const std::string fxSnap = hooks.snapshot(kSubsystemEffects);
    CHECK(fxSnap.find("\"fixtureIds\":[11,13]") != std::string::npos);
    CHECK(fxSnap.find("\"waveform\":\"SQUARE\"") != std::string::npos);
    CHECK(fxSnap.find("\"pulseWidth\":0.25") != std::string::npos);
    AiIntent fxBad = fx2; fxBad.params["id"] = 22;
    fxBad.text["fixtures"] = "11,999";
    CHECK(!hooks.suggest(fxBad).valid);  // unknown fixture rejects all
    AiIntent fxDup = fx2;
    CHECK(!hooks.suggest(fxDup).valid);  // add with taken id rejected
    AiIntent fxUpd = fx2; fxUpd.action = "update";
    fxUpd.params["speed"] = 2.5; fxUpd.params["pulseWidth"] = 0.75;
    fxUpd.text["fixtures"] = "13,11";  // order kept (phase order)
    AiProposal fxUpdP = hooks.suggest(fxUpd);
    CHECK(fxUpdP.valid);
    CHECK(hooks.apply(fxUpdP.id, &error));
    CHECK(e.effectCount() == fxBefore + 1);  // update, not a second effect
    const std::string fxSnap2 = hooks.snapshot(kSubsystemEffects);
    CHECK(fxSnap2.find("\"fixtureIds\":[13,11]") != std::string::npos);
    CHECK(fxSnap2.find("\"pulseWidth\":0.75") != std::string::npos);
    CHECK(hooks.rollback(fxUpdP.id, &error));
    CHECK(hooks.snapshot(kSubsystemEffects)
              .find("\"pulseWidth\":0.25") != std::string::npos);
    AiIntent fxUpdBad = fxUpd; fxUpdBad.params["id"] = 99;
    CHECK(!hooks.suggest(fxUpdBad).valid);  // update unknown id rejected
    CHECK(e.removeEffect(21));
    CHECK(!e.removeEffect(21));
    CHECK(e.effectCount() == fxBefore);

    // Patch: valid patch + rollback; colliding patch rejected.
    AiIntent patch; patch.subsystem = kSubsystemPatch; patch.action = "patch";
    patch.params = {{"fixture", 31}, {"universe", 3}, {"address", 1}};
    patch.text = {{"profile", "generic-dimmer"}, {"mode", "1ch"}, {"name", "AI dim"}};
    AiProposal patchP = hooks.suggest(patch);
    CHECK(patchP.valid);
    CHECK(hooks.apply(patchP.id, &error));
    CHECK(e.fixtureCount() == 15);
    CHECK(hooks.rollback(patchP.id, &error));
    CHECK(e.fixtureCount() == 14);
    AiIntent collide = patch;
    collide.params = {{"fixture", 32}, {"universe", 1}, {"address", 101}};
    collide.text = {{"profile", "generic-rgbw"}, {"mode", "5ch"}};
    CHECK(!hooks.suggest(collide).valid);

    // Stage / LED wall / audio / director round-trips.
    const auto posBefore = e.fixturePosition(11);
    AiIntent stage; stage.subsystem = kSubsystemStage; stage.action = "move";
    stage.params = {{"fixture", 11}, {"x", 2.5}, {"y", 6.0}};
    AiProposal stageP = hooks.suggest(stage);
    CHECK(stageP.valid);
    CHECK(hooks.apply(stageP.id, &error));
    CHECK_NEAR(e.fixturePosition(11)->x, 2.5, 1e-9);
    CHECK(hooks.rollback(stageP.id, &error));
    CHECK_NEAR(e.fixturePosition(11)->x, posBefore->x, 1e-9);

    AiIntent led; led.subsystem = kSubsystemLedWall; led.action = "configure";
    led.params = {{"width", 384}, {"height", 216}, {"brightness", 0.5}};
    led.text = {{"content", "logo"}};
    AiProposal ledP = hooks.suggest(led);
    CHECK(ledP.valid);
    CHECK(hooks.apply(ledP.id, &error));
    CHECK(e.ledWallState().widthPx == 384 && e.ledWallState().content == "logo");
    CHECK(hooks.rollback(ledP.id, &error));
    CHECK(e.ledWallState().widthPx == 192);

    AiIntent audioIn; audioIn.subsystem = kSubsystemAudio; audioIn.action = "set";
    audioIn.params = {{"bpm", 174}, {"energy", 0.9}, {"section", 2}};
    AiProposal audioP = hooks.suggest(audioIn);
    CHECK(audioP.valid);
    CHECK(hooks.apply(audioP.id, &error));
    CHECK_NEAR(e.audioState().bpm, 174, 1e-9);
    CHECK(hooks.rollback(audioP.id, &error));
    CHECK_NEAR(e.audioState().bpm, 128, 1e-9);

    AiIntent dir; dir.subsystem = kSubsystemDirector; dir.action = "simulate";
    dir.params = {{"bpm", 140}, {"energy", 0.9}, {"bass", 0.5}, {"section", 2}};
    dir.explanation = "drop incoming, lift the rig";
    AiProposal dirP = hooks.suggest(dir);
    CHECK(dirP.valid && dirP.preview.changedChannels > 0);
    CHECK(!e.directorState().enabled);           // preview did not enable
    CHECK(hooks.apply(dirP.id, &error));
    CHECK(e.directorState().enabled);
    CHECK(hooks.rollback(dirP.id, &error));
    CHECK(!e.directorState().enabled);

    // Teach feedback log.
    CHECK(hooks.teach(dirP.id, true, "good call"));
    CHECK(!hooks.teach(424242, false, "unknown"));
    CHECK(hooks.feedbackLog().size() == 1);
    CHECK(hooks.feedbackLog()[0].accepted);
}

static void testAllocationFreeFrameLoop() {
    ShowEngine e = ShowEngine::createDemoShow();
    e.go(); e.advance(3.1); e.go();
    AudioState drop; drop.section = audio::Section::Drop; drop.energy = 0.9;
    e.directorSimulate(drop, false);
    e.setProgrammerAttribute(11, "GREEN", 0.4);
    e.runFrames(20);                             // warm up
    g_allocCount = 0; g_countingAllocs = true;
    e.runFrames(200);                            // cue fade + follow + fx + director
    g_countingAllocs = false;
    CHECK(g_allocCount == 0);

    ShowEngine big = ShowEngine::createSyntheticShow(1000);
    big.go();
    big.directorSimulate(drop, false);
    big.runFrames(20);
    g_allocCount = 0; g_countingAllocs = true;
    big.runFrames(100);
    g_countingAllocs = false;
    CHECK(g_allocCount == 0);
}

static void testBenchmarks() {
    std::cout << "benchmark: fixtures  universes  slots  us/frame  fps-capacity  allocs/100f\n";
    for (int n : {24, 100, 250, 500, 1000}) {
        ShowEngine e = ShowEngine::createSyntheticShow(n);
        CHECK(static_cast<int>(e.fixtureCount()) == n);
        e.go();
        AudioState drop; drop.section = audio::Section::Drop; drop.energy = 0.9;
        e.directorSimulate(drop, false);
        e.setProgrammerAttribute(1, "GREEN", 0.5);
        e.runFrames(20);                         // warm up, settle into fade
        constexpr int kFrames = 400;
        g_allocCount = 0; g_countingAllocs = true;
        const auto t0 = std::chrono::steady_clock::now();
        e.runFrames(kFrames);
        const auto t1 = std::chrono::steady_clock::now();
        g_countingAllocs = false;
        const double usPerFrame =
            std::chrono::duration<double, std::micro>(t1 - t0).count() / kFrames;
        const auto diag = e.diagnostics();
        std::cout << "benchmark: " << n << "  " << diag.universeCount << "  "
                  << diag.attributeSlots << "  " << usPerFrame << "  "
                  << (usPerFrame > 0 ? 1e6 / usPerFrame : 0) << "  "
                  << g_allocCount << "\n";
        CHECK(usPerFrame < 25000.0);             // inside the 40 Hz budget
        CHECK(g_allocCount == 0);
        CHECK(diag.activeChannels > 0);
    }
    // Last fixture of the 1000 rig really is driven (U22, dimmer ch368).
    ShowEngine big = ShowEngine::createSyntheticShow(1000);
    big.go(); big.advance(1.1);
    CHECK(big.dmxChannel(22, 368) == 204);
}

static void testCApi() {
    LumenEngine* e = lumen_engine_create_demo();
    CHECK(e != nullptr);
    CHECK(lumen_engine_fixture_count(e) == 14);
    CHECK(lumen_engine_current_cue(e) == 0);
    CHECK(lumen_engine_go(e) == 1);
    CHECK(lumen_engine_current_cue(e) == 1);
    CHECK(lumen_engine_advance(e, 3.1) == 1);
    CHECK(lumen_engine_dmx_channel(e, 1, 1) == 204);
    CHECK(lumen_engine_set_programmer(e, 1, "DIMMER", 0.0) == 1);
    lumen_engine_tick(e, 0.025);
    CHECK(lumen_engine_dmx_channel(e, 1, 1) == 0);
    CHECK(lumen_engine_set_programmer(e, 999, "DIMMER", 1.0) == 0);
    char err[128];
    CHECK(lumen_engine_last_error(e, err, sizeof err) > 0);
    CHECK(lumen_engine_clear_programmer(e) == 1);
    lumen_engine_tick(e, 0.025);
    CHECK(lumen_engine_dmx_channel(e, 1, 1) == 204);

    CHECK(lumen_engine_director_simulate(e, 140, 0.9, 0.5, 2, 0) == 1);
    lumen_engine_tick(e, 0.025);
    CHECK(lumen_engine_dmx_channel(e, 1, 102) == 255);
    CHECK(lumen_engine_director_simulate(e, 140, 0.9, 0.5, 2, 1) == 0);  // no model

    uint8_t universe[512];
    CHECK(lumen_engine_universe_snapshot(e, 1, universe) == 512);
    CHECK(universe[0] == lumen_engine_dmx_channel(e, 1, 1));
    CHECK(lumen_engine_universe_snapshot(e, 99, universe) == 0);

    CHECK(lumen_engine_set_blackout(e, 1) == 1);
    lumen_engine_tick(e, 0.025);
    CHECK(lumen_engine_dmx_channel(e, 1, 1) == 0);
    // Requested preserved under blackout; director HTP lifted it above cue.
    const int requested = lumen_engine_requested_channel(e, 1, 1);
    CHECK(requested > 204);
    lumen_engine_set_blackout(e, 0);
    lumen_engine_set_grand_master(e, 0.5);
    lumen_engine_tick(e, 0.025);
    CHECK_NEAR(lumen_engine_dmx_channel(e, 1, 1), requested / 2, 1);
    lumen_engine_set_grand_master(e, 1.0);

    char buf[8192];
    int needed = lumen_engine_fixture_list_json(e, buf, sizeof buf);
    CHECK(needed > 0 && needed < static_cast<int>(sizeof buf));
    CHECK(std::strstr(buf, "Wash 1") != nullptr);
    CHECK(std::strstr(buf, "\"universe\":2") != nullptr);
    needed = lumen_engine_group_list_json(e, buf, sizeof buf);
    CHECK(needed > 0 && needed < static_cast<int>(sizeof buf));
    CHECK(std::strstr(buf, "\"name\":\"Washes\"") != nullptr);
    CHECK(std::strstr(buf, "\"fixtureIds\":[11,12,13,14]") != nullptr);
    needed = lumen_engine_preset_list_json(e, buf, sizeof buf);
    CHECK(needed > 0 && needed < static_cast<int>(sizeof buf));
    CHECK(std::strstr(buf, "\"name\":\"Warm\"") != nullptr);
    CHECK(std::strstr(buf, "\"pool\":\"COLOR\"") != nullptr);
    CHECK(std::strstr(buf, "\"name\":\"Centre\"") != nullptr);
    CHECK(lumen_engine_group_list_json(nullptr, buf, sizeof buf) == -1);
    CHECK(lumen_engine_preset_list_json(nullptr, buf, sizeof buf) == -1);
    needed = lumen_engine_cue_list_json(e, buf, sizeof buf);
    CHECK(std::strstr(buf, "House") != nullptr);
    CHECK(std::strstr(buf, "\"current\":true") != nullptr);
    needed = lumen_engine_diagnostics_json(e, buf, sizeof buf);
    CHECK(std::strstr(buf, "\"demoMode\":true") != nullptr);
    CHECK(std::strstr(buf, "\"physicalOutput\":false") != nullptr);
    CHECK(std::strstr(buf, "rule-based") != nullptr);
    CHECK(lumen_engine_ai_snapshot_json(e, "director", buf, sizeof buf) > 0);
    CHECK(std::strstr(buf, "\"enabled\":true") != nullptr);
    CHECK(lumen_engine_ai_snapshot_json(e, "nope", buf, sizeof buf) == -1);
    // snprintf semantics: size query + truncation.
    const int full = lumen_engine_diagnostics_json(e, nullptr, 0);
    char tiny[8];
    CHECK(lumen_engine_diagnostics_json(e, tiny, sizeof tiny) == full);
    CHECK(std::strlen(tiny) == 7);

    CHECK(lumen_engine_back(e) == 1);
    lumen_engine_advance(e, 3.1);
    CHECK(lumen_engine_current_cue(e) == 0);
    lumen_engine_destroy(e);

    LumenEngine* synth = lumen_engine_create_synthetic(100);
    CHECK(synth != nullptr && lumen_engine_fixture_count(synth) == 100);
    lumen_engine_destroy(synth);
    // NULL safety.
    CHECK(lumen_engine_go(nullptr) == 0);
    CHECK(lumen_engine_dmx_channel(nullptr, 1, 1) == 0);
    lumen_engine_destroy(nullptr);
}


// ---- S02.10 binding layer: patch -> programmer -> cue GO -> executor ->
// DMX snapshot, through the C bridge API only. Demo/virtual, no TX. ----
struct ChangeLog { int calls = 0; uint32_t masks = 0; uint64_t lastFrame = 0; };
static void onEngineChange(uint32_t mask, const LumenVersions* v, void* ud) {
    auto* log = static_cast<ChangeLog*>(ud);
    ++log->calls; log->masks |= mask; log->lastFrame = v->frame;
}
static void testBindingLayerE2E() {
    LumenEngine* e = lumen_engine_create_demo();
    CHECK(e != nullptr);
    ChangeLog log;
    CHECK(lumen_engine_set_change_callback(e, onEngineChange, &log) == 1);
    LumenVersions v0{}, v1{};
    CHECK(lumen_engine_versions(e, &v0) == 1);
    CHECK(v0.patch > 0 && v0.cue_list > 0);

    // Patch through the bridge; collision rejected with a reason.
    CHECK(lumen_engine_patch_fixture(e, 31, "Bridge Wash", "generic-rgbw",
                                     "5ch", 1, 201) == 1);
    CHECK(lumen_engine_fixture_count(e) == 15);
    CHECK(lumen_engine_patch_fixture(e, 32, "Clash", "generic-rgbw", "5ch",
                                     1, 201) == 0);
    char err[256];
    CHECK(lumen_engine_last_error(e, err, sizeof err) > 0);
    CHECK(lumen_engine_versions(e, &v1) == 1 && v1.patch > v0.patch);
    CHECK((log.masks & LUMEN_CHANGE_PATCH) != 0);

    // Programmer: version bumps only on actual change.
    const uint64_t progV = v1.programmer;
    CHECK(lumen_engine_set_programmer(e, 31, "DIMMER", 1.0) == 1);
    CHECK(lumen_engine_set_programmer(e, 31, "RED", 0.5) == 1);
    lumen_engine_versions(e, &v1);
    CHECK(v1.programmer == progV + 2);
    CHECK(lumen_engine_set_programmer(e, 31, "RED", 0.5) == 1);  // no-op
    lumen_engine_versions(e, &v1);
    CHECK(v1.programmer == progV + 2);
    double pv = 0;
    CHECK(lumen_engine_programmer_value(e, 31, "RED", &pv) == 1 && pv == 0.5);
    CHECK(lumen_engine_programmer_value(e, 31, "BLUE", &pv) == 0);
    CHECK(lumen_engine_programmer_value(e, 31, "PAN", &pv) == -1);
    lumen_engine_tick(e, 0.025);
    LumenSlotValue sv{};
    CHECK(lumen_engine_fixture_attribute_value(e, 31, "DIMMER", &sv) == 1);
    CHECK(sv.universe == 1 && sv.channel == 201 && sv.live_value == 1.0);
    CHECK(sv.programmer_present == 1);
    CHECK(std::strcmp(sv.attribute, "DIMMER") == 0);
    CHECK(lumen_engine_dmx_channel(e, 1, 201) == 255);
    CHECK_NEAR(lumen_engine_dmx_channel(e, 1, 202), 128, 1);

    // Store as cue 4, clear programmer, GO through the list (follow armed).
    CHECK(lumen_engine_store_cue(e, 4, "Bridge", 0.0) == 1);
    CHECK(lumen_engine_clear_programmer(e) == 1);
    char buf[65536];
    CHECK(lumen_engine_cue_list_json(e, buf, sizeof buf) > 0);
    CHECK(std::strstr(buf, "\"followTime\":4") != nullptr);  // CP26 gap closed
    CHECK(std::strstr(buf, "\"name\":\"Bridge\"") != nullptr);
    LumenPlaybackState pb{};
    CHECK(lumen_engine_go(e) == 1);                 // cue 1 House
    lumen_engine_advance(e, 3.1);
    CHECK(lumen_engine_go(e) == 1);                 // cue 2 Opening, follow 4s
    lumen_engine_tick(e, 0.025);
    CHECK(lumen_engine_playback_state(e, &pb) == 1);
    CHECK(pb.cue_number == 2 && pb.next_cue_number == 3 && pb.cue_count == 4);
    CHECK(pb.follow == 1 && pb.follow_time == 4.0 && pb.follow_remaining > 3.0);
    CHECK(pb.transition_active == 1 && pb.transition_progress < 1.0);
    lumen_engine_advance(e, 4.1);                   // follow fires -> cue 3
    CHECK(lumen_engine_current_cue(e) == 3);
    lumen_engine_advance(e, 1.1);
    CHECK(lumen_engine_go(e) == 1);                 // cue 4 Bridge
    lumen_engine_tick(e, 0.025);
    CHECK(lumen_engine_playback_state(e, &pb) == 1 && pb.cue_number == 4);
    CHECK(pb.follow == 0 && pb.follow_remaining < 0);

    // DMX monitor snapshot (requested + effective) via the bridge.
    uint8_t req[512], eff[512];
    CHECK(lumen_engine_universe_count(e) == 2);
    CHECK(lumen_engine_universe_id_at(e, 0) == 1);
    CHECK(lumen_engine_universe_snapshot2(e, 1, req, eff) == 512);
    CHECK(req[200] == 255 && eff[200] == 255);
    CHECK_NEAR(req[201], 128, 1);
    CHECK(lumen_engine_universe_snapshot2(e, 99, req, eff) == 0);
    CHECK(lumen_engine_active_channels(e) > 0);

    // Executor fader (cue level) scales cue dimmer; master/blackout split
    // requested vs effective, all readable through the bridge.
    lumen_engine_versions(e, &v0);
    CHECK(lumen_engine_set_cue_level(e, 0.5) == 1);
    CHECK(lumen_engine_cue_level(e) == 0.5);
    lumen_engine_tick(e, 0.025);
    CHECK_NEAR(lumen_engine_dmx_channel(e, 1, 201), 128, 1);
    CHECK(lumen_engine_set_cue_level(e, 1.0) == 1);
    CHECK(lumen_engine_set_grand_master(e, 0.5) == 1);
    CHECK(lumen_engine_grand_master(e) == 0.5);
    lumen_engine_tick(e, 0.025);
    lumen_engine_universe_snapshot2(e, 1, req, eff);
    CHECK(req[200] == 255 && eff[200] >= 127 && eff[200] <= 128);
    CHECK(lumen_engine_set_blackout(e, 1) == 1 && lumen_engine_blackout(e) == 1);
    lumen_engine_tick(e, 0.025);
    lumen_engine_universe_snapshot2(e, 1, req, eff);
    CHECK(req[200] == 255 && eff[200] == 0);
    CHECK(lumen_engine_set_blackout(e, 0) == 1);
    CHECK(lumen_engine_set_grand_master(e, 1.0) == 1);
    lumen_engine_versions(e, &v1);
    CHECK(v1.playback > v0.playback && v1.master > v0.master);
    CHECK((log.masks & (LUMEN_CHANGE_PLAYBACK | LUMEN_CHANGE_MASTER |
                        LUMEN_CHANGE_FRAME | LUMEN_CHANGE_PROGRAMMER)) ==
          (LUMEN_CHANGE_PLAYBACK | LUMEN_CHANGE_MASTER |
           LUMEN_CHANGE_FRAME | LUMEN_CHANGE_PROGRAMMER));

    // Every slot enumerable for a model; live-state JSON carries everything.
    const int slots = lumen_engine_slot_count(e);
    CHECK(slots > 0);
    bool allSlots = true;
    for (int i = 0; i < slots; ++i) {
        LumenSlotValue row{};
        if (!lumen_engine_slot_value(e, i, &row) || row.attribute[0] == '\0')
            allSlots = false;
    }
    CHECK(allSlots);
    CHECK(lumen_engine_set_programmer(e, 31, "GREEN", 0.25) == 1);
    lumen_engine_tick(e, 0.025);
    const int need = lumen_engine_live_state_json(e, buf, sizeof buf);
    CHECK(need > 0 && need < static_cast<int>(sizeof buf));
    CHECK(std::strstr(buf, "\"versions\"") != nullptr);
    CHECK(std::strstr(buf, "\"followTime\":4") != nullptr);
    CHECK(std::strstr(buf, "\"programmer\":[{\"fixture\":31") != nullptr);
    CHECK(std::strstr(buf, "\"slots\":[") != nullptr);
    CHECK(std::strstr(buf, "\"universes\":[{\"universe\":1") != nullptr);
    CHECK(std::strstr(buf, "\"physicalOutput\":false") != nullptr);
    CHECK(lumen_engine_release_programmer(e, 31, "GREEN") == 1);
    CHECK(lumen_engine_programmer_value(e, 31, "GREEN", &pv) == 0);
    CHECK(lumen_engine_release_cues(e) == 1);
    lumen_engine_advance(e, 0.1);
    CHECK(lumen_engine_current_cue(e) == 0);
    CHECK(lumen_engine_unpatch_fixture(e, 31) == 1);
    CHECK(lumen_engine_fixture_count(e) == 14);
    // NULL safety of the new surface.
    CHECK(lumen_engine_versions(nullptr, &v1) == 0);
    CHECK(lumen_engine_playback_state(e, nullptr) == 0);
    CHECK(lumen_engine_slot_value(e, -1, &sv) == 0);
    CHECK(lumen_engine_patch_fixture(e, 1, nullptr, "x", "y", 1, 1) == 0);
    lumen_engine_destroy(e);

    // Per-frame binding reads are allocation-free and inside the 60 fps
    // budget at 500 fixtures (tick + versions + playback + every slot row
    // + one universe snapshot, i.e. a full model refresh per frame).
    LumenEngine* big = lumen_engine_create_synthetic(500);
    CHECK(big != nullptr);
    lumen_engine_go(big);
    lumen_engine_run_frames(big, 10);
    const int bigSlots = lumen_engine_slot_count(big);
    uint8_t snap[512];
    g_allocCount = 0; g_countingAllocs = true;
    const auto t0 = std::chrono::steady_clock::now();
    double sink = 0;
    for (int f = 0; f < 400; ++f) {
        lumen_engine_tick(big, 0.025);
        LumenVersions vv{}; lumen_engine_versions(big, &vv);
        LumenPlaybackState pp{}; lumen_engine_playback_state(big, &pp);
        for (int i = 0; i < bigSlots; ++i) {
            LumenSlotValue row{};
            lumen_engine_slot_value(big, i, &row);
            sink += row.live_value;
        }
        lumen_engine_universe_snapshot2(big, 1, snap, nullptr);
    }
    const auto t1 = std::chrono::steady_clock::now();
    g_countingAllocs = false;
    const double usPerFrame =
        std::chrono::duration<double, std::micro>(t1 - t0).count() / 400.0;
    std::cout << "binding perf: 500 fixtures, " << bigSlots
              << " slots, full refresh " << usPerFrame << " us/frame, allocs "
              << g_allocCount << " (sink " << sink << ")\n";
    CHECK(g_allocCount == 0);
    CHECK(usPerFrame < 16700.0);  // S02.10 budget: frame <= 16.7 ms
    lumen_engine_destroy(big);
}

int runExecutorOutputTests();
int runShowExecutorTests();  // tests/engine/executor_output_tests.cpp
int runCApiExecutorTests();  // tests/engine/c_api_executor_tests.cpp

int main() {
    testCueGoFadeTrackingFollow();
    testCueOnlyAndStore();
    testProgrammerOverride();
    testEffects();
    testDirectorRuleAndNeural();
    testGrandMasterBlackoutSnapshotDeterminism();
    testDmxEngineMirrorEquivalence();
    testAiHooks();
    testAllocationFreeFrameLoop();
    testBenchmarks();
    testCApi();
    testBindingLayerE2E();
    g_failures += runExecutorOutputTests();
    g_failures += runShowExecutorTests();
    g_failures += runCApiExecutorTests();
    std::cout << "engine tests: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
