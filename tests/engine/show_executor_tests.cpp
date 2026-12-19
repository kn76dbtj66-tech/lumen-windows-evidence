#include "lumen/engine/c_api.h"
#include "lumen/engine/show_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace lumen;
using namespace lumen::engine;

namespace {

int g_checks = 0;
int g_failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(expr)) {                                                         \
            ++g_failures;                                                      \
            std::cerr << "show_executor check failed at " << __FILE__ << ':'   \
                      << __LINE__ << ": " #expr "\n";                         \
        }                                                                      \
    } while (false)

bool closeByte(std::uint8_t actual, double normalized, int tolerance = 2) {
    const int expected =
        static_cast<int>(std::lround(std::clamp(normalized, 0.0, 1.0) * 255.0));
    return std::abs(static_cast<int>(actual) - expected) <= tolerance;
}

using Attr = ExecutorOutput::AttrValue;

std::vector<Attr> values(std::initializer_list<Attr> attrs) {
    return std::vector<Attr>(attrs);
}

void storeCue(ShowEngine& e, int sequenceId, double cueNumber,
              std::vector<Attr> attrs, double fadeIn = 0.0) {
    (void)e.storeExecutorCue(sequenceId, cueNumber, "Executor cue",
                             std::move(attrs), fadeIn);
}

void assign(ShowEngine& e, int page, int slot, int sequenceId,
            const std::string& name = "Executor", int priority = 15) {
    (void)e.assignExecutor(page, slot, sequenceId, name, priority);
}

void render(ShowEngine& e) {
    e.tick(kFramePeriodSeconds);
}

core::Project baseProject() {
    core::Project p;
    p.patch.addProfile(core::makeDimmerProfile());
    p.patch.addProfile(core::makeRgbwProfile());
    p.patch.addProfile(core::makeMovingHeadProfile());

    (void)p.patch.patch(
        {1, "Front", "generic-dimmer", "1ch", 1, 1});
    (void)p.patch.patch(
        {11, "Wash", "generic-rgbw", "5ch", 1, 101});
    (void)p.patch.patch(
        {21, "Spot A", "generic-spot", "standard", 2, 1});
    (void)p.patch.patch(
        {22, "Spot B", "generic-spot", "standard", 2, 12});
    (void)p.patch.createGroup(7, "All fixtures", {1, 11, 21, 22});
    return p;
}

ShowEngine cueLayerEngine() {
    core::Project p = baseProject();
    core::Sequence& sequence = p.console.sequence(1);
    sequence.name = "Cue layer";
    core::Cue cue;
    cue.number = 1;
    cue.name = "Cue layer values";
    cue.values[1]["DIMMER"] = 0.8;
    cue.values[11]["RED"] = 0.9;
    sequence.addCue(std::move(cue));
    p.console.activeSequenceId = 1;

    ShowEngine e;
    e.loadProject(std::move(p));
    return e;
}

ShowEngine importedSequenceEngine(bool includeUnknownAttribute = false) {
    core::Project p = baseProject();
    core::Sequence& sequence = p.console.sequence(77);
    sequence.name = "Imported sequence";

    core::Cue first;
    first.number = 1;
    first.name = "Fade and follow";
    first.fadeIn = 0.2;
    first.follow = true;
    first.followTime = 0.1;
    if (includeUnknownAttribute) {
        first.values[1]["NOT_AN_ATTRIBUTE"] = 0.5;
    } else {
        first.values[1]["DIMMER"] = 0.2;
    }
    sequence.addCue(std::move(first));

    core::Cue second;
    second.number = 2;
    second.name = "Follow target";
    second.values[1]["DIMMER"] = 0.8;
    sequence.addCue(std::move(second));

    ShowEngine e;
    e.loadProject(std::move(p));
    return e;
}

} // namespace

int runShowExecutorTests() {
    const int failuresBefore = g_failures;

    // Same-priority intensity uses HTP; colour uses the most recent assertion.
    {
        ShowEngine e = ShowEngine::createDemoShow();
        storeCue(e, 101, 1, values({{1, "DIMMER", 0.4},
                                    {11, "RED", 0.2}}));
        storeCue(e, 102, 1, values({{1, "DIMMER", 0.8},
                                    {11, "RED", 0.8}}));
        assign(e, 1, 1, 101, "HTP low");
        assign(e, 1, 2, 102, "HTP high");
        (void)e.executorSetFader(1, 1, 1.0);
        (void)e.executorSetFader(1, 2, 1.0);
        (void)e.executorGo(1, 1);
        (void)e.executorGo(1, 2);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));
        CHECK(closeByte(e.requestedChannel(1, 102), 0.8));
        CHECK(e.executorCount() == 2);

        (void)e.executorAssertCue(1, 1);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 102), 0.2));
    }

    // A higher priority tier wins outright, including a zero intensity value.
    {
        ShowEngine e = ShowEngine::createDemoShow();
        storeCue(e, 111, 1, values({{1, "DIMMER", 0.9}}));
        storeCue(e, 112, 1, values({{1, "DIMMER", 0.0}}));
        assign(e, 1, 1, 111, "Lower tier", 10);
        assign(e, 1, 2, 112, "Higher tier", 20);
        (void)e.executorSetFader(1, 1, 1.0);
        (void)e.executorSetFader(1, 2, 1.0);
        (void)e.executorGo(1, 1);
        (void)e.executorGo(1, 2);
        render(e);
        CHECK(e.requestedChannel(1, 1) == 0);
        CHECK(e.activeExecutorCount() == 2);
    }

    // Executor values arbitrate above the cue layer.
    {
        ShowEngine e = cueLayerEngine();
        CHECK(e.go());
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));

        storeCue(e, 121, 1, values({{1, "DIMMER", 0.2},
                                    {11, "RED", 0.2}}));
        assign(e, 1, 1, 121, "Above cue");
        (void)e.executorSetFader(1, 1, 1.0);
        (void)e.executorGo(1, 1);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));
        CHECK(closeByte(e.requestedChannel(1, 102), 0.2));
    }

    // Programmer values win over executor values, even when dimming down.
    {
        ShowEngine e = ShowEngine::createDemoShow();
        storeCue(e, 131, 1, values({{1, "DIMMER", 0.8},
                                    {11, "RED", 0.7}}));
        assign(e, 1, 1, 131, "Programmer override");
        (void)e.executorSetFader(1, 1, 1.0);
        (void)e.executorGo(1, 1);
        render(e);
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.1));
        CHECK(e.setProgrammerAttribute(11, "RED", 0.3));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.1));
        CHECK(closeByte(e.requestedChannel(1, 102), 0.3));
        CHECK(e.releaseProgrammerAttribute(1, "DIMMER"));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));
    }

    // The rule-based director layer takes precedence over executor movement
    // and raises intensity above the low executor value.
    {
        ShowEngine e;
        e.loadProject(baseProject());
        storeCue(e, 141, 1, values({{21, "DIMMER", 0.05},
                                    {21, "PAN", 0.0}}));
        assign(e, 1, 1, 141, "Director comparison");
        (void)e.executorSetFader(1, 1, 1.0);
        (void)e.executorGo(1, 1);
        render(e);
        CHECK(e.requestedChannel(2, 1) == 0);

        AudioState drop;
        drop.section = audio::Section::Drop;
        drop.energy = 0.8;
        CHECK(e.directorSimulate(drop, false));
        render(e);
        CHECK(e.directorState().enabled);
        CHECK(e.requestedChannel(2, 5) > 0);
        CHECK(e.requestedChannel(2, 1) != 0);
    }

    // The executor fader scales intensity only; flash restores full intensity.
    {
        ShowEngine e = ShowEngine::createDemoShow();
        storeCue(e, 151, 1, values({{11, "DIMMER", 1.0},
                                    {11, "RED", 0.7}}));
        assign(e, 1, 1, 151, "Fader and flash");
        (void)e.executorSetFader(1, 1, 1.0);
        (void)e.executorGo(1, 1);
        (void)e.executorSetFader(1, 1, 0.5);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 101), 0.5));
        CHECK(closeByte(e.requestedChannel(1, 102), 0.7));

        (void)e.executorSetFader(1, 1, 0.2);
        (void)e.executorSetFlash(1, 1, true);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 101), 1.0));
        CHECK(closeByte(e.requestedChannel(1, 102), 0.7));
    }

    // Release fades over virtual time; instant release removes output now.
    {
        ShowEngine e = ShowEngine::createDemoShow();
        storeCue(e, 161, 1, values({{1, "DIMMER", 1.0}}));
        assign(e, 1, 1, 161, "Release fade");
        (void)e.executorSetFader(1, 1, 1.0);
        (void)e.executorGo(1, 1);
        render(e);
        (void)e.executorRelease(1, 1);
        e.advance(0.5);
        const std::uint8_t halfway = e.requestedChannel(1, 1);
        CHECK(halfway > 0);
        CHECK(halfway < 255);
        e.advance(0.6);
        CHECK(e.requestedChannel(1, 1) == 0);

        storeCue(e, 162, 1, values({{1, "DIMMER", 1.0}}));
        assign(e, 1, 2, 162, "Instant release");
        (void)e.executorSetFader(1, 2, 1.0);
        (void)e.executorGo(1, 2);
        render(e);
        (void)e.executorRelease(1, 2, playback2::ReleaseMode::Instant);
        render(e);
        CHECK(e.requestedChannel(1, 1) == 0);
    }

    // GO, GO BACK and GOTO select the expected cue values.
    {
        ShowEngine e = ShowEngine::createDemoShow();
        storeCue(e, 171, 1, values({{1, "DIMMER", 0.2}}));
        storeCue(e, 171, 2, values({{1, "DIMMER", 0.8}}));
        storeCue(e, 171, 3, values({{1, "DIMMER", 0.6}}));
        assign(e, 1, 1, 171, "Cue navigation");
        (void)e.executorGo(1, 1);
        (void)e.executorSetFader(1, 1, 1.0);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.2));
        (void)e.executorGo(1, 1);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));
        (void)e.executorGoBack(1, 1);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.2));
        (void)e.executorGotoCue(1, 1, 3);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.6));
    }

    // Imported core sequence timing carries fade and follow behavior.
    {
        ShowEngine e = importedSequenceEngine();
        (void)e.importProjectSequence(77, 1, 1, 15);
        (void)e.executorGo(1, 1);
        (void)e.executorSetFader(1, 1, 1.0);
        e.advance(0.1);
        const std::uint8_t fading = e.requestedChannel(1, 1);
        CHECK(fading > 0);
        CHECK(fading < 80);
        e.advance(0.3);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));
        CHECK(e.executorView(1, 1).has_value());
    }

    // Page changes can keep active output or release non-fixed executors.
    {
        ShowEngine e = ShowEngine::createDemoShow();
        storeCue(e, 181, 1, values({{1, "DIMMER", 0.6}}));
        assign(e, 1, 1, 181, "Page keep");
        (void)e.executorSetFader(1, 1, 1.0);
        (void)e.executorGo(1, 1);
        render(e);
        CHECK(e.addExecutorPage({2, "Page 2"}).ok);
        CHECK(e.setExecutorPage(2, playback2::PageChangeMode::KeepActive).ok);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.6));
        CHECK(e.currentExecutorPage() == 2);

        ShowEngine releaseEngine = ShowEngine::createDemoShow();
        storeCue(releaseEngine, 182, 1, values({{1, "DIMMER", 0.6}}));
        assign(releaseEngine, 1, 1, 182, "Page release");
        (void)releaseEngine.executorSetFader(1, 1, 1.0);
        (void)releaseEngine.executorGo(1, 1);
        render(releaseEngine);
        CHECK(releaseEngine.addExecutorPage({2, "Page 2"}).ok);
        CHECK(releaseEngine.setExecutorPage(
            2, playback2::PageChangeMode::ReleaseNonFixed).ok);
        releaseEngine.advance(1.2);
        CHECK(releaseEngine.requestedChannel(1, 1) == 0);
    }

    // Manual chase stepping advances through stored cues.
    {
        ShowEngine e = ShowEngine::createDemoShow();
        storeCue(e, 191, 1, values({{1, "DIMMER", 0.2}}));
        storeCue(e, 191, 2, values({{1, "DIMMER", 0.8}}));
        assign(e, 1, 1, 191, "Manual chase");
        (void)e.executorGo(1, 1);
        (void)e.executorSetFader(1, 1, 1.0);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.2));
        (void)e.executorSetChaseRunning(1, 1, true);
        (void)e.executorChaseStep(1, 1);
        e.advance(0.3);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));
        CHECK(e.activeExecutorCount() == 1);
    }

    // Grand master and blackout are applied once to effective output.
    {
        ShowEngine e = ShowEngine::createDemoShow();
        storeCue(e, 201, 1, values({{1, "DIMMER", 1.0}}));
        assign(e, 1, 1, 201, "Master output");
        (void)e.executorSetFader(1, 1, 1.0);
        (void)e.executorGo(1, 1);
        render(e);
        e.setGrandMaster(0.5);
        render(e);
        CHECK(e.requestedChannel(1, 1) == 255);
        CHECK(closeByte(e.dmxChannel(1, 1), 0.5));
        e.setBlackout(true);
        render(e);
        CHECK(e.requestedChannel(1, 1) == 255);
        CHECK(e.dmxChannel(1, 1) == 0);
        CHECK(e.blackout());
        e.setBlackout(false);
        render(e);
        CHECK(closeByte(e.dmxChannel(1, 1), 0.5));
    }

    // Group intensity master scales the executor output.
    {
        ShowEngine e = cueLayerEngine();
        storeCue(e, 211, 1, values({{1, "DIMMER", 1.0}}));
        assign(e, 1, 1, 211, "Group master");
        (void)e.executorSetFader(1, 1, 1.0);
        (void)e.executorGo(1, 1);
        (void)e.setGroupMaster(7, 0.5);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.5));
        CHECK(std::abs(e.groupMaster(7) - 0.5) < 1e-9);
    }

    // Unknown project attributes fail atomically during sequence import.
    {
        ShowEngine e = importedSequenceEngine(true);
        const std::size_t before = e.executorCount();
        (void)e.importProjectSequence(77, 1, 1, 15);
        CHECK(e.executorCount() == before);
        CHECK(e.executorViews().empty());
    }

    // Project executor import carries fader and flash state into playback.
    {
        core::Project p = baseProject();
        core::Sequence& sequence = p.console.sequence(1);
        sequence.name = "Imported executor sequence";
        core::Cue cue;
        cue.number = 1;
        cue.values[1]["DIMMER"] = 1.0;
        sequence.addCue(std::move(cue));

        core::Executor projectExecutor;
        projectExecutor.id = 1;
        projectExecutor.page = 1;
        projectExecutor.name = "Imported flash executor";
        projectExecutor.sequenceId = 1;
        projectExecutor.fader = 0.25;
        projectExecutor.flash = true;
        (void)p.console.executors.assign(projectExecutor);

        ShowEngine e;
        e.loadProject(std::move(p));
        (void)e.importProjectExecutors();
        (void)e.executorGo(1, 1);
        render(e);
        CHECK(e.executorCount() == 1);
        CHECK(closeByte(e.requestedChannel(1, 1), 1.0));
        (void)e.executorSetFlash(1, 1, false);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.25));
    }

    // Patch rebuilds remap stored executor values by fixture and attribute.
    {
        ShowEngine e;
        e.loadProject(baseProject());
        const auto storeStatus = e.storeExecutorCue(
            221, 1, "Patch remap",
            values({{21, "DIMMER", 0.4}, {22, "DIMMER", 0.7}}), 0.0);
        CHECK(storeStatus.ok);
        const auto assignStatus =
            e.assignExecutor(1, 1, 221, "Patch remap", 15);
        CHECK(assignStatus.ok);
        const auto goStatus = e.executorGo(1, 1);
        CHECK(goStatus.ok);
        const auto faderStatus = e.executorSetFader(1, 1, 1.0);
        CHECK(faderStatus.ok);
        render(e);
        CHECK(closeByte(e.requestedChannel(2, 5), 0.4));
        CHECK(closeByte(e.requestedChannel(2, 16), 0.7));

        (void)e.patchFixture({10, "Inserted fixture", "generic-dimmer",
                              "1ch", 3, 1});
        render(e);
        CHECK(e.fixtureCount() == 5);
        CHECK(closeByte(e.requestedChannel(2, 5), 0.4));

        (void)e.unpatchFixture(21);
        render(e);
        CHECK(e.fixtureCount() == 4);
        CHECK(closeByte(e.requestedChannel(2, 16), 0.7));
    }

    // Loading resets executor playback; copying preserves it and its frame.
    {
        ShowEngine e = ShowEngine::createDemoShow();
        storeCue(e, 231, 1, values({{1, "DIMMER", 0.65}}));
        assign(e, 1, 1, 231, "Copy state");
        (void)e.executorSetFader(1, 1, 1.0);
        (void)e.executorGo(1, 1);
        render(e);
        CHECK(e.executorCount() == 1);

        ShowEngine copy = e;
        CHECK(copy.executorCount() == 1);
        CHECK(copy.requestedChannel(1, 1) == e.requestedChannel(1, 1));
        copy.advance(0.1);
        e.advance(0.1);
        CHECK(copy.requestedChannel(1, 1) == e.requestedChannel(1, 1));

        const core::Project saved = e.project();
        e.loadProject(saved);
        CHECK(e.executorCount() == 0);
    }

    // Identical virtual playback calls produce identical output.
    {
        ShowEngine a = ShowEngine::createDemoShow();
        ShowEngine b = ShowEngine::createDemoShow();
        for (ShowEngine* e : {&a, &b}) {
            storeCue(*e, 241, 1,
                     values({{1, "DIMMER", 0.55}, {11, "RED", 0.35}}));
            assign(*e, 1, 1, 241, "Deterministic");
            (void)e->executorSetFader(1, 1, 1.0);
            (void)e->executorGo(1, 1);
            e->advance(0.1);
        }
        CHECK(a.requestedChannel(1, 1) == b.requestedChannel(1, 1));
        CHECK(a.requestedChannel(1, 102) == b.requestedChannel(1, 102));
    }

    // Diagnostics, live state, playback versions and the DMX mirror include
    // executor-driven state.
    {
        ShowEngine e = ShowEngine::createDemoShow();
        storeCue(e, 251, 1, values({{1, "DIMMER", 0.75}}));
        assign(e, 1, 1, 251, "Visible executor");
        (void)e.executorSetFader(1, 1, 1.0);
        const std::uint64_t playbackBefore = e.versions().playback;
        (void)e.executorGo(1, 1);
        render(e);

        CHECK(e.versions().playback > playbackBefore);
        CHECK(e.diagnostics().executorCount == 1);
        CHECK(e.diagnostics().activeExecutorCount == 1);
        CHECK(e.diagnosticsJson().find("executors") != std::string::npos);
        const std::string live = e.liveStateJson();
        CHECK(live.find("Visible executor") != std::string::npos);
        CHECK(live.find("state") != std::string::npos);

        const core::DmxEngine& mirror = e.syncToDmxEngine();
        CHECK(mirror.requestedValue(1, 1) == e.requestedChannel(1, 1));
    }

    // Executor persistence: pages/faders/current cue/group+grand masters
    // round-trip by fixture identity; blackout is never restored.
    {
        ShowEngine e = ShowEngine::createDemoShow();
        CHECK(e.importProjectExecutors().ok);
        CHECK(e.addExecutorPage({2, "Extra"}).ok);
        storeCue(e, 90, 1, values({{11, "DIMMER", 0.9}, {11, "RED", 1.0}}));
        storeCue(e, 90, 2, values({{11, "DIMMER", 0.5}}));
        assign(e, 2, 1, 90, "Persisted", 20);
        CHECK(e.executorGo(2, 1).ok);  // cue 1 (fader raise would autostart)
        CHECK(e.executorSetFader(2, 1, 0.7).ok);
        CHECK(e.setGroupMaster(2, 0.6).ok);
        CHECK(e.setGroupPositionMaster(3, 0.4).ok);
        e.executorSetGlobalRate(1.5);
        e.setGrandMaster(0.85);
        e.setBlackout(true);
        CHECK(e.setExecutorPage(2).ok);
        render(e);

        const std::string state = e.executorStateSerialize();
        CHECK(state.find("LUMEN-SHOWEXEC 1") == 0);
        CHECK(state.find("ivalue 90 1 11 DIMMER") != std::string::npos);
        CHECK(state.find("blackout") == std::string::npos);

        ShowEngine restored = ShowEngine::createDemoShow();
        restored.setBlackout(true);
        CHECK(restored.executorStateDeserialize(state).ok);
        CHECK(restored.executorStateLastDropped() == 0);
        CHECK(restored.currentExecutorPage() == 2);
        CHECK(restored.executorCount() == e.executorCount());
        const auto view = restored.executorView(2, 1);
        CHECK(view.has_value());
        CHECK(view && std::abs(view->fader - 0.7) < 1e-9);
        CHECK(view && view->currentCue == 1.0);
        CHECK(view && view->config.name == "Persisted");
        CHECK(view && view->config.priority == 20);
        CHECK(std::abs(restored.groupMaster(2) - 0.6) < 1e-9);
        CHECK(std::abs(restored.groupPositionMaster(3) - 0.4) < 1e-9);
        CHECK(std::abs(restored.grandMaster() - 0.85) < 1e-9);
        CHECK(!restored.blackout());
        CHECK(std::abs(restored.executorGlobalRate() - 1.5) < 1e-9);
        render(restored);
        // Wash 1 DIMMER: cue .9 x fader .7 x group .6 (requested, pre-GM).
        CHECK(closeByte(restored.requestedChannel(1, 101), 0.9 * 0.7 * 0.6));

        // Atomic on corrupt input: nothing changes.
        const std::size_t countBefore = restored.executorCount();
        CHECK(!restored.executorStateDeserialize("garbage\n").ok);
        CHECK(!restored.executorStateDeserialize(
                   state.substr(0, state.size() / 2))
                   .ok);
        CHECK(restored.executorCount() == countBefore);
        CHECK(std::abs(restored.grandMaster() - 0.85) < 1e-9);

        // Unknown fixture values are dropped + counted, rest restores.
        std::string withUnknown = state;
        const std::size_t endPos = withUnknown.rfind("\nend\n");
        CHECK(endPos != std::string::npos);
        withUnknown.insert(endPos,
                           "\nivalue 90 1 999 DIMMER 0 0.5"
                           "\ngroupmaster 999 0.5");
        ShowEngine droppedEngine = ShowEngine::createDemoShow();
        CHECK(droppedEngine.executorStateDeserialize(withUnknown).ok);
        CHECK(droppedEngine.executorStateLastDropped() == 2);

        // Identity, not slot index: same state into a patch whose
        // fixture order is reversed must still hit fixture 11.
        core::Project demo = core::Project::demoShow();
        core::Project reordered;
        reordered.name = demo.name;
        for (const auto& profile : demo.patch.profiles())
            CHECK(reordered.patch.addProfile(profile).ok);
        auto fixtures = demo.patch.fixtures();
        std::reverse(fixtures.begin(), fixtures.end());
        CHECK(reordered.patch.patchBatch(fixtures).ok);
        for (const auto& group : demo.patch.groups())
            CHECK(reordered.patch
                      .createGroup(group.id, group.name, group.fixtureIds)
                      .ok);
        reordered.console = demo.console;
        ShowEngine reorderedEngine;
        reorderedEngine.loadProject(std::move(reordered));
        CHECK(reorderedEngine.executorStateDeserialize(state).ok);
        render(reorderedEngine);
        CHECK(closeByte(reorderedEngine.requestedChannel(1, 101),
                        0.9 * 0.7 * 0.6));

        // Whole show file: save captures executor state, load restores.
        const auto showPath =
            std::filesystem::temp_directory_path() / "lumen-exec-persist.lumen";
        CHECK(e.saveShowFile(showPath.string()).ok);
        {
            std::ifstream in(showPath);
            std::stringstream buffer;
            buffer << in.rdbuf();
            CHECK(buffer.str().find("executorState") != std::string::npos);
        }
        ShowEngine loaded;
        CHECK(loaded.loadShowFile(showPath.string()).ok);
        CHECK(loaded.executorRestoreError().empty());
        CHECK(loaded.currentExecutorPage() == 2);
        CHECK(std::abs(loaded.groupMaster(2) - 0.6) < 1e-9);
        CHECK(!loaded.blackout());
        render(loaded);
        CHECK(closeByte(loaded.requestedChannel(1, 101), 0.9 * 0.7 * 0.6));

        // Corrupted show file is rejected, engine untouched.
        {
            std::ifstream in(showPath);
            std::stringstream buffer;
            buffer << in.rdbuf();
            std::string text = buffer.str();
            const std::size_t pos = text.find("Persisted");
            CHECK(pos != std::string::npos);
            text[pos] = 'X';  // breaks the envelope checksum
            std::ofstream out(showPath, std::ios::trunc);
            out << text;
        }
        const std::size_t loadedCount = loaded.executorCount();
        CHECK(!loaded.loadShowFile(showPath.string()).ok);
        CHECK(loaded.executorCount() == loadedCount);
        std::filesystem::remove(showPath);

        // Old show files (no executorState) load unchanged, no restore.
        core::Project legacy = core::Project::demoShow();
        core::Project legacyRoundTrip;
        CHECK(legacyRoundTrip.deserialize(legacy.serialize()).ok);
        CHECK(legacyRoundTrip.executorState.empty());
        ShowEngine legacyEngine;
        legacyEngine.loadProject(std::move(legacyRoundTrip));
        CHECK(legacyEngine.executorRestoreError().empty());
        CHECK(legacyEngine.executorCount() == 0);
    }


    // ---- CP385: park overlay adopted by the output frame (pri 50) ----
    {
        ShowEngine e = cueLayerEngine();  // cue1: 1.DIMMER 0.8, 11.RED 0.9
        CHECK(e.go());
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.95));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.95));
        // Park wins downwards against HTP cue + programmer.
        const auto parkVersion = e.versions().park;
        CHECK(e.parkAttribute(1, "DIMMER", 0.25));
        CHECK(e.versions().park > parkVersion);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.25));
        CHECK(closeByte(e.dmxChannel(1, 1), 0.25));
        // Programmer/cue underneath are untouched by park.
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.95);
        // Park wins upwards too, and over executor HTP.
        storeCue(e, 201, 1, values({{11, "RED", 0.1}}));
        assign(e, 1, 1, 201, "Park vs executor");
        (void)e.executorSetFader(1, 1, 1.0);
        (void)e.executorGo(1, 1);
        CHECK(e.parkAttribute(11, "RED", 0.6, "current"));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 102), 0.6));
        // Grand master + blackout sit above park; requested preserved.
        e.setGrandMaster(0.5);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.25));
        CHECK(closeByte(e.dmxChannel(1, 1), 0.125));
        e.setBlackout(true);
        render(e);
        CHECK(e.dmxChannel(1, 1) == 0);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.25));
        e.setBlackout(false);
        e.setGrandMaster(1.0);
        // Slot/diagnostics/state JSON expose park honestly.
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(1, "DIMMER", sv));
        CHECK(sv.parkedPresent && std::abs(sv.parkedValue - 0.25) < 1e-9);
        CHECK(e.diagnostics().parkCount == 2);
        CHECK(e.diagnostics().parkActiveCount == 2);
        CHECK(e.parkStateJson().find("\"priority\":50") != std::string::npos);
        CHECK(e.liveStateJson().find("\"parked\":true") != std::string::npos);
        // DmxEngine mirror carries the park layer on top.
        const core::DmxEngine& mirror = e.syncToDmxEngine();
        CHECK(mirror.layerNames().size() == 10);  // + sneak pri 38
        CHECK(closeByte(mirror.requestedValue(1, 1), 0.25));
        // Unpark reveals the layers below unchanged.
        CHECK(e.unparkAttribute(1, "DIMMER"));
        CHECK(!e.unparkAttribute(1, "DIMMER"));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.95));
        CHECK(e.unparkFixture(11) == 1);
        CHECK(e.parkCount() == 0);
        // Refusals: unknown fixture/attribute, non-finite, bad source.
        CHECK(!e.parkAttribute(999, "DIMMER", 0.5));
        CHECK(!e.parkAttribute(1, "NOPE", 0.5));
        CHECK(!e.parkAttribute(1, "DIMMER",
                               std::numeric_limits<double>::quiet_NaN()));
        CHECK(!e.parkAttribute(1, "DIMMER",
                               std::numeric_limits<double>::infinity()));
        CHECK(!e.parkAttribute(1, "DIMMER", 0.5, "bogus"));
        CHECK(e.parkCount() == 0);
        // Clamp like programmer.
        CHECK(e.parkAttribute(1, "dimmer", 1.7, "import"));
        CHECK(e.parkValue(1, "DIMMER").value_or(-1) == 1.0);
        e.clearPark();
        CHECK(e.parkCount() == 0);
    }
    {
        // Identity storage: move/rebuild survives, unpatch inactivates,
        // re-patch reactivates; copies carry park.
        ShowEngine e;
        e.loadProject(baseProject());
        CHECK(e.parkAttribute(1, "DIMMER", 0.33));
        CHECK(e.moveFixture(1, 1, 10).ok);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 10), 0.33));
        ShowEngine copy = e;
        render(copy);
        CHECK(copy.parkCount() == 1);
        CHECK(closeByte(copy.requestedChannel(1, 10), 0.33));
        CHECK(e.unpatchFixture(1).ok);
        CHECK(e.parkCount() == 1);
        CHECK(e.parkActiveCount() == 0);
        CHECK(e.parkStateJson().find("\"inactive\":1") != std::string::npos);
        render(e);
        CHECK(e.requestedChannel(1, 10) == 0);
        CHECK(e.patchFixture({1, "Front", "generic-dimmer", "1ch", 1, 10}).ok);
        CHECK(e.parkActiveCount() == 1);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 10), 0.33));
    }
    {
        // Persistence: park rides the SHOWEXEC codec; old codec without
        // park lines loads with empty park; malformed park is atomic;
        // absent fixture/attribute dropped + counted.
        ShowEngine e;
        e.loadProject(baseProject());
        CHECK(e.parkAttribute(1, "DIMMER", 0.33, "manual"));
        CHECK(e.parkAttribute(11, "RED", 0.44, "current"));
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("park 1 DIMMER") != std::string::npos);
        ShowEngine loaded;
        loaded.loadProject(baseProject());
        CHECK(loaded.executorStateDeserialize(codec).ok);
        CHECK(loaded.parkCount() == 2);
        CHECK(loaded.executorStateLastDropped() == 0);
        render(loaded);
        CHECK(closeByte(loaded.requestedChannel(1, 1), 0.33));
        CHECK(closeByte(loaded.requestedChannel(1, 102), 0.44));
        // Old codec: strip park lines -> loads, park empty.
        std::string legacy;
        {
            std::istringstream in(codec);
            std::string line;
            while (std::getline(in, line))
                if (line.rfind("park ", 0) != 0) legacy += line + "\n";
        }
        ShowEngine legacyEngine;
        legacyEngine.loadProject(baseProject());
        CHECK(legacyEngine.parkAttribute(1, "DIMMER", 0.9));
        CHECK(legacyEngine.executorStateDeserialize(legacy).ok);
        CHECK(legacyEngine.parkCount() == 0);
        // Malformed park line: atomic, previous park + GM untouched.
        legacyEngine.setGrandMaster(0.7);
        CHECK(legacyEngine.parkAttribute(1, "DIMMER", 0.9));
        const std::string bad = codec + "park 1 DIMMER notanumber manual\n";
        CHECK(!legacyEngine.executorStateDeserialize(bad).ok);
        CHECK(legacyEngine.parkCount() == 1);
        CHECK(std::abs(legacyEngine.grandMaster() - 0.7) < 1e-9);
        const std::string dup = codec + "park 1 DIMMER 0.5 manual\n";
        CHECK(!legacyEngine.executorStateDeserialize(dup).ok);
        CHECK(legacyEngine.parkCount() == 1);
        // Absent fixture/attribute: dropped and counted, rest applied.
        const std::string withAbsent = codec +
            "park 999 DIMMER 0.5 manual\npark 1 NOPE 0.5 import\n";
        ShowEngine droppedEngine;
        droppedEngine.loadProject(baseProject());
        CHECK(droppedEngine.executorStateDeserialize(withAbsent).ok);
        CHECK(droppedEngine.parkCount() == 2);
        CHECK(droppedEngine.executorStateLastDropped() == 2);
        CHECK(!droppedEngine.blackout());
        // Whole show file roundtrip carries park.
        const auto showPath = std::filesystem::temp_directory_path() /
                              "lumen-park-persist.lumen";
        CHECK(e.saveShowFile(showPath.string()).ok);
        ShowEngine fromFile;
        CHECK(fromFile.loadShowFile(showPath.string()).ok);
        CHECK(fromFile.parkCount() == 2);
        render(fromFile);
        CHECK(closeByte(fromFile.requestedChannel(1, 1), 0.33));
        std::filesystem::remove(showPath);
    }
    {
        // C API park surface.
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        double out = -1;
        CHECK(lumen_engine_park_count(h) == 0);
        CHECK(lumen_engine_park_value(h, 1, "DIMMER", &out) == 0);
        CHECK(lumen_engine_park(h, 1, "DIMMER", 0.25, "manual") == 1);
        CHECK(lumen_engine_park(h, 999, "DIMMER", 0.25, nullptr) == 0);
        CHECK(lumen_engine_park_count(h) == 1);
        CHECK(lumen_engine_park_value(h, 1, "DIMMER", &out) == 1 && out == 0.25);
        CHECK(lumen_engine_park_value(h, 1, "NOPE", &out) == -1);
        char buf[4096];
        CHECK(lumen_engine_park_state_json(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"parked\":1") != std::string::npos);
        lumen_engine_tick(h, kFramePeriodSeconds);
        CHECK(closeByte(static_cast<std::uint8_t>(
                            lumen_engine_requested_channel(h, 1, 1)), 0.25));
        LumenSlotValue row{};
        CHECK(lumen_engine_fixture_attribute_value(h, 1, "DIMMER", &row) == 1);
        CHECK(row.parked_present == 1 && row.parked_value == 0.25);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.park > 0);
        CHECK(lumen_engine_unpark(h, 1, "DIMMER") == 1);
        CHECK(lumen_engine_park_count(h) == 0);
        CHECK(lumen_engine_park(h, 1, "DIMMER", 0.5, nullptr) == 1);
        CHECK(lumen_engine_unpark_fixture(h, 1) == 1);
        CHECK(lumen_engine_park(h, 1, "DIMMER", 0.5, nullptr) == 1);
        CHECK(lumen_engine_clear_park(h) == 1);
        CHECK(lumen_engine_park_count(h) == 0);
        CHECK(lumen_engine_park(nullptr, 1, "DIMMER", 0.5, nullptr) == 0);
        lumen_engine_destroy(h);
    }

    // ---- Highlight/Solo overlay adopted by the output frame (pri 45) ----
    {
        ShowEngine e = cueLayerEngine();  // cue1: 1.DIMMER 0.8, 11.RED 0.9
        CHECK(e.go());
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.8));
        CHECK(e.setProgrammerAttribute(21, "DIMMER", 0.6));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));
        // Highlight: focus 11 at level, ALL other patched DIMMER x0.1
        // (1 cue 0.8->0.08, 21 programmer 0.6->0.06, 22 default 0);
        // non-DIMMER untouched (11.RED cue 0.9, spot21 DIMMER is U2 ch5).
        const auto hlVersion = e.versions().highlight;
        CHECK(e.setHighlight("highlight", {11, 21}, 0, 1.0, 0.1));
        CHECK(e.versions().highlight > hlVersion);
        CHECK(e.highlightActive());
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 101), 1.0));   // 11 focus
        CHECK(closeByte(e.requestedChannel(1, 1), 0.08));    // 1 dimmed
        CHECK(closeByte(e.requestedChannel(2, 5), 0.06));    // 21 dimmed
        CHECK(closeByte(e.requestedChannel(1, 102), 0.9));    // RED untouched
        // Dynamic: below-layer change re-scales without highlight mutation.
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.5));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.05));
        CHECK(e.releaseProgrammerAttribute(1, "DIMMER"));
        // Identical state is a no-op success (no version bump).
        const auto hlVersion2 = e.versions().highlight;
        CHECK(e.setHighlight("highlight", {11, 21}, 0, 1.0, 0.1));
        CHECK(e.versions().highlight == hlVersion2);
        // Step to 21: roles swap. Whole selection: both at level.
        CHECK(e.setHighlight("highlight", {11, 21}, 1, 0.9, 0.1));
        render(e);
        CHECK(closeByte(e.requestedChannel(2, 5), 0.9));
        CHECK(closeByte(e.requestedChannel(1, 101), 0.08));  // 11 prog 0.8x0.1
        CHECK(e.setHighlight("highlight", {11, 21}, -1, 0.9, 0.1));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 101), 0.9));
        CHECK(closeByte(e.requestedChannel(2, 5), 0.9));
        // Solo: others zero, focus at level; programmer underneath intact.
        CHECK(e.setHighlight("solo", {11}, -1, 0.7, 0.1));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 101), 0.7));
        CHECK(e.requestedChannel(1, 1) == 0);
        CHECK(e.requestedChannel(2, 5) == 0);
        CHECK(e.programmerValue(21, "DIMMER").value_or(-1) == 0.6);
        // Park pri 50 sits above highlight (both directions); GM/blackout
        // above park; requested preserved under blackout.
        CHECK(e.parkAttribute(11, "DIMMER", 0.25));
        CHECK(e.parkAttribute(1, "DIMMER", 0.4));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 101), 0.25));
        CHECK(closeByte(e.requestedChannel(1, 1), 0.4));  // park beats solo-off
        e.setGrandMaster(0.5);
        render(e);
        CHECK(closeByte(e.dmxChannel(1, 101), 0.125));
        e.setBlackout(true);
        render(e);
        CHECK(e.dmxChannel(1, 101) == 0);
        CHECK(closeByte(e.requestedChannel(1, 101), 0.25));
        e.setBlackout(false);
        e.setGrandMaster(1.0);
        CHECK(e.unparkFixture(11) == 1);
        CHECK(e.unparkFixture(1) == 1);
        // Slot/diagnostics/state JSON expose highlight honestly.
        render(e);
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(11, "DIMMER", sv));
        CHECK(sv.highlightPresent && sv.highlightRole == 1);
        CHECK(std::abs(sv.highlightValue - 0.7) < 1e-9);
        CHECK(e.fixtureAttributeValue(1, "DIMMER", sv));
        CHECK(sv.highlightPresent && sv.highlightRole == 3);  // solo-off
        CHECK(e.fixtureAttributeValue(11, "RED", sv));
        CHECK(!sv.highlightPresent && sv.highlightRole == 0);
        CHECK(e.diagnostics().highlightActive);
        CHECK(e.diagnostics().highlightSelection == 1);
        CHECK(e.diagnostics().highlightFocusActive == 1);
        CHECK(e.diagnostics().highlightDimmedActive == 3);  // 1, 21, 22
        CHECK(e.diagnostics().highlightInactive == 0);
        CHECK(e.highlightStateJson().find("\"priority\":45") !=
              std::string::npos);
        CHECK(e.highlightStateJson().find("\"persisted\":false") !=
              std::string::npos);
        CHECK(e.liveStateJson().find("\"highlightRole\":3") !=
              std::string::npos);
        // DmxEngine mirror carries the highlight layer under park.
        const core::DmxEngine& mirror = e.syncToDmxEngine();
        CHECK(mirror.layerNames().size() == 10);  // + sneak pri 38
        CHECK(closeByte(mirror.requestedValue(1, 101), 0.7));
        CHECK(mirror.requestedValue(1, 1) == 0);
        // Off reveals layers below unchanged.
        CHECK(e.setHighlight("off", {11}, -1, 0.7, 0.1));
        CHECK(!e.highlightActive());
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 101), 0.8));  // programmer
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));    // cue
        CHECK(closeByte(e.requestedChannel(2, 5), 0.6));
        // Atomic refusals: state + version unchanged.
        CHECK(e.setHighlight("highlight", {11}, -1, 1.0, 0.1));
        const auto hlVersion3 = e.versions().highlight;
        CHECK(!e.setHighlight("bogus", {11}, -1, 1.0, 0.1));
        CHECK(!e.setHighlight("highlight", {}, -1, 1.0, 0.1));
        CHECK(!e.setHighlight("highlight", {11, 11}, -1, 1.0, 0.1));
        CHECK(!e.setHighlight("highlight", {0}, -1, 1.0, 0.1));
        CHECK(!e.setHighlight("highlight", {-3}, -1, 1.0, 0.1));
        CHECK(!e.setHighlight("highlight", {11}, 1, 1.0, 0.1));
        CHECK(!e.setHighlight("highlight", {11}, -2, 1.0, 0.1));
        CHECK(!e.setHighlight("highlight", {11}, -1, 1.5, 0.1));
        CHECK(!e.setHighlight("highlight", {11}, -1, 1.0, -0.1));
        CHECK(!e.setHighlight("highlight", {11}, -1,
                              std::numeric_limits<double>::quiet_NaN(), 0.1));
        CHECK(!e.setHighlight("highlight", {11}, -1, 1.0,
                              std::numeric_limits<double>::infinity()));
        CHECK(e.versions().highlight == hlVersion3);
        CHECK(e.highlightState().mode == "highlight");
        CHECK(e.highlightState().selection == std::vector<int>{11});
        e.clearHighlight();
        CHECK(!e.highlightActive());
        CHECK(e.highlightState().selection.empty());
    }
    {
        // Identity storage: move/rebuild survives, unpatched selection
        // entry inactive + counted, re-patch reactivates; copies carry
        // highlight; loadProject clears it; codec never carries it.
        ShowEngine e;
        e.loadProject(baseProject());
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.8));
        CHECK(e.setHighlight("highlight", {1, 99}, 0, 1.0, 0.1));
        CHECK(e.highlightState().focusActive == 1);
        CHECK(e.highlightState().inactive == 1);  // 99 not patched
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 1.0));
        CHECK(e.moveFixture(1, 1, 10).ok);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 10), 1.0));
        ShowEngine copy = e;
        render(copy);
        CHECK(copy.highlightActive());
        CHECK(closeByte(copy.requestedChannel(1, 10), 1.0));
        CHECK(e.unpatchFixture(1).ok);
        CHECK(e.highlightState().focusActive == 0);
        CHECK(e.highlightState().inactive == 2);
        render(e);
        CHECK(e.requestedChannel(1, 10) == 0);
        CHECK(e.patchFixture({1, "Front", "generic-dimmer", "1ch", 1, 10}).ok);
        CHECK(e.highlightState().focusActive == 1);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 10), 1.0));
        // Not persisted: SHOWEXEC codec has no highlight, show-file
        // roundtrip and loadProject both start un-highlighted.
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("highlight") == std::string::npos);
        const auto showPath = std::filesystem::temp_directory_path() /
                              "lumen-highlight-transient.lumen";
        CHECK(e.saveShowFile(showPath.string()).ok);
        ShowEngine fromFile;
        CHECK(fromFile.loadShowFile(showPath.string()).ok);
        CHECK(!fromFile.highlightActive());
        CHECK(fromFile.highlightState().selection.empty());
        std::filesystem::remove(showPath);
        e.loadProject(baseProject());
        CHECK(!e.highlightActive());
        CHECK(e.highlightState().selection.empty());
    }
    {
        // C API highlight surface.
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        CHECK(lumen_engine_highlight_active(h) == 0);
        CHECK(lumen_engine_set_highlight(h, "highlight", "2,3,99", 0,
                                         1.0, 0.1) == 1);
        CHECK(lumen_engine_highlight_active(h) == 1);
        CHECK(lumen_engine_highlight_selection_count(h) == 3);
        char buf[4096];
        CHECK(lumen_engine_highlight_state_json(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"focusActive\":1") !=
              std::string::npos);
        CHECK(std::string(buf).find("\"inactive\":1") != std::string::npos);
        lumen_engine_tick(h, kFramePeriodSeconds);
        // Demo cue 1 not started: focus 2 at level, others default 0.
        CHECK(closeByte(static_cast<std::uint8_t>(
                            lumen_engine_requested_channel(h, 1, 2)), 1.0));
        LumenSlotValue row{};
        CHECK(lumen_engine_fixture_attribute_value(h, 2, "DIMMER", &row) == 1);
        CHECK(row.highlight_present == 1 && row.highlight_role == 1);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.highlight > 0);
        // Refusals leave state unchanged.
        CHECK(lumen_engine_set_highlight(h, "highlight", "2,,3", -1,
                                         1.0, 0.1) == 0);
        CHECK(lumen_engine_set_highlight(h, "highlight", "2,", -1,
                                         1.0, 0.1) == 0);
        CHECK(lumen_engine_set_highlight(h, "highlight", "x", -1,
                                         1.0, 0.1) == 0);
        CHECK(lumen_engine_set_highlight(h, "bogus", "2", -1, 1.0, 0.1) == 0);
        CHECK(lumen_engine_highlight_selection_count(h) == 3);
        CHECK(lumen_engine_set_highlight(h, "solo", "2", -1, 0.5, 0.1) == 1);
        CHECK(lumen_engine_clear_highlight(h) == 1);
        CHECK(lumen_engine_highlight_active(h) == 0);
        CHECK(lumen_engine_set_highlight(nullptr, "solo", "2", -1,
                                         0.5, 0.1) == 0);
        CHECK(lumen_engine_highlight_state_json(nullptr, buf,
                                                sizeof buf) == -1);
        lumen_engine_destroy(h);
    }

    // ---- Fx snapshot layer adopted by the output frame (pri 35) ----
    {
        ShowEngine e = cueLayerEngine();  // cue1: 1.DIMMER 0.8, 11.RED 0.9
        CHECK(e.go());
        // Executor layer (pri 15) + core effect (pri 30) below snapshot.
        storeCue(e, 5, 1, values({{1, "DIMMER", 0.95}, {11, "RED", 0.2}}));
        assign(e, 1, 1, 5);
        CHECK(e.executorGo(1, 1).ok);
        core::EffectInstance fx;
        fx.id = 9; fx.name = "Frozen dimmer"; fx.attribute = "DIMMER";
        fx.fixtureIds = {1};
        fx.phaser.amplitude = 0.0; fx.phaser.offset = 0.3;
        CHECK(e.addEffect(fx));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.66));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.3));  // core effect
        const auto fxVersion = e.versions().fxSnapshot;
        CHECK(e.adoptFxSnapshot({{1, "DIMMER", 0.25, false},
                                 {11, "RED", 0.4, false},
                                 {21, "PAN", 0.75, false}},
                                "fx2", 0.42));
        CHECK(e.versions().fxSnapshot > fxVersion);
        CHECK(e.fxSnapshotActive() && e.fxSnapshotCount() == 3);
        CHECK(e.fxSnapshotActiveCount() == 3);
        render(e);
        // LTP downwards over cue/executor/core-effect; track attrs only:
        // 11.DIMMER (non-track) keeps its programmer value, never zeroed.
        CHECK(closeByte(e.requestedChannel(1, 1), 0.25));
        CHECK(closeByte(e.requestedChannel(1, 102), 0.4));   // 11 RED
        CHECK(closeByte(e.requestedChannel(1, 101), 0.66));  // untouched
        CHECK(closeByte(e.requestedChannel(2, 1), 0.75));    // 21 PAN coarse
        // Programmer (40) tweaks over the snapshot; release reveals it.
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.55));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.55));
        CHECK(e.releaseProgrammerAttribute(1, "DIMMER"));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.25));
        // Highlight (45) and park (50) sit above; GM/blackout above park.
        CHECK(e.setHighlight("solo", {11}, -1, 0.7, 0.1));
        render(e);
        CHECK(e.requestedChannel(1, 1) == 0);  // solo-off over snapshot
        CHECK(e.parkAttribute(1, "DIMMER", 0.33));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.33));
        e.setGrandMaster(0.5);
        render(e);
        CHECK(closeByte(e.dmxChannel(1, 1), 0.165));
        e.setBlackout(true);
        render(e);
        CHECK(e.dmxChannel(1, 1) == 0);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.33));
        e.setBlackout(false);
        e.setGrandMaster(1.0);
        CHECK(e.unparkFixture(1) == 1);
        e.clearHighlight();
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.25));
        // Identical adopt = no-op; explicit update recaptures (new phase).
        const auto fxVersion2 = e.versions().fxSnapshot;
        CHECK(e.adoptFxSnapshot({{21, "PAN", 0.75, false},
                                 {1, "DIMMER", 0.25, false},
                                 {11, "RED", 0.4, false}},
                                "fx2", 0.42));
        CHECK(e.versions().fxSnapshot == fxVersion2);
        CHECK(e.adoptFxSnapshot({{1, "DIMMER", 0.6, false}}, "fx2", 0.5));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.6));
        CHECK(closeByte(e.requestedChannel(1, 102), 0.2));  // executor revealed
        // Atomic refusals: previous snapshot + version retained.
        const auto fxVersion3 = e.versions().fxSnapshot;
        CHECK(!e.adoptFxSnapshot({}, "fx2", 0.5));
        CHECK(!e.adoptFxSnapshot({{1, "DIMMER", 0.1, false},
                                  {1, "dimmer", 0.2, false}}, "fx2", 0.5));
        CHECK(!e.adoptFxSnapshot({{999, "DIMMER", 0.1, false}}, "fx2", 0.5));
        CHECK(!e.adoptFxSnapshot({{1, "NOPE", 0.1, false}}, "fx2", 0.5));
        CHECK(!e.adoptFxSnapshot({{1, "DIMMER", 1.5, false}}, "fx2", 0.5));
        CHECK(!e.adoptFxSnapshot(
            {{1, "DIMMER",
              std::numeric_limits<double>::quiet_NaN(), false}},
            "fx2", 0.5));
        CHECK(!e.adoptFxSnapshot({{1, "DIMMER", 0.1, false}}, "bogus", 0.5));
        CHECK(!e.adoptFxSnapshot(
            {{1, "DIMMER", 0.1, false}}, "fx2",
            std::numeric_limits<double>::infinity()));
        CHECK(e.versions().fxSnapshot == fxVersion3);
        CHECK(e.fxSnapshotCount() == 1);
        CHECK(e.fxSnapshotValue(1, "DIMMER").value_or(-1) == 0.6);
        // Slot/diagnostics/state/live JSON expose the layer honestly.
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(1, "DIMMER", sv));
        CHECK(sv.fxSnapshotPresent && sv.fxSnapshotValue == 0.6);
        CHECK(e.fixtureAttributeValue(11, "RED", sv));
        CHECK(!sv.fxSnapshotPresent);
        CHECK(e.diagnostics().fxSnapshotCount == 1);
        CHECK(e.diagnostics().fxSnapshotActiveCount == 1);
        CHECK(e.diagnostics().fxSnapshotInactive == 0);
        CHECK(e.fxSnapshotStateJson().find("\"priority\":35") !=
              std::string::npos);
        CHECK(e.fxSnapshotStateJson().find("\"phase\":0.5") !=
              std::string::npos);
        CHECK(e.liveStateJson().find("\"fxSnapshot\":true") !=
              std::string::npos);
        CHECK(e.diagnosticsJson().find("\"fxSnapshot\":{") !=
              std::string::npos);
        const core::DmxEngine& mirror = e.syncToDmxEngine();
        CHECK(mirror.layerNames().size() == 10);  // + sneak pri 38
        CHECK(closeByte(mirror.requestedValue(1, 1), 0.6));
        // Clear reveals layers below unchanged (core effect 0.3).
        e.clearFxSnapshot();
        CHECK(!e.fxSnapshotActive());
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.3));
    }
    {
        // Identity storage + SHOWEXEC persistence: move/unpatch/repatch,
        // copies carry it, codec roundtrip restores it, old codec (no
        // fxsnapshot lines) clears it, malformed lines are atomic,
        // absent entries dropped+counted, blackout never saved.
        ShowEngine e;
        e.loadProject(baseProject());
        CHECK(e.adoptFxSnapshot({{1, "DIMMER", 0.25, false},
                                 {11, "RED", 0.4, false}},
                                "fx2", 0.42));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.25));
        CHECK(e.moveFixture(1, 1, 10).ok);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 10), 0.25));
        ShowEngine copy = e;
        render(copy);
        CHECK(copy.fxSnapshotCount() == 2);
        CHECK(closeByte(copy.requestedChannel(1, 10), 0.25));
        CHECK(e.unpatchFixture(1).ok);
        CHECK(e.fxSnapshotState().activeCount == 1);
        CHECK(e.fxSnapshotState().inactive == 1);
        render(e);
        CHECK(e.requestedChannel(1, 10) == 0);
        CHECK(e.patchFixture({1, "Front", "generic-dimmer", "1ch", 1, 10}).ok);
        CHECK(e.fxSnapshotState().activeCount == 2);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 10), 0.25));
        e.setBlackout(true);
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("fxsnapshot 1 DIMMER 0.25") != std::string::npos);
        CHECK(codec.find("blackout") == std::string::npos);
        ShowEngine restored;
        restored.loadProject(baseProject());
        CHECK(restored.executorStateDeserialize(codec).ok);
        CHECK(restored.fxSnapshotCount() == 2);
        CHECK(!restored.blackout());
        render(restored);
        CHECK(closeByte(restored.requestedChannel(1, 1), 0.25));
        // Old codec: strip fxsnapshot lines -> snapshot cleared on import.
        std::string legacy;
        {
            std::istringstream in(codec);
            std::string line;
            while (std::getline(in, line))
                if (line.rfind("fxsnapshot ", 0) != 0) legacy += line + "\n";
        }
        CHECK(restored.executorStateDeserialize(legacy).ok);
        CHECK(restored.fxSnapshotCount() == 0);
        // Malformed/duplicate/inconsistent: atomic, previous retained.
        CHECK(restored.adoptFxSnapshot({{1, "DIMMER", 0.9, false}},
                                       "manual", 0.1));
        CHECK(!restored.executorStateDeserialize(
                   legacy + "fxsnapshot 1 DIMMER nope fx2 0.4\n").ok);
        CHECK(restored.fxSnapshotCount() == 1);
        CHECK(!restored.executorStateDeserialize(
                   legacy + "fxsnapshot 1 DIMMER 0.5 fx2 0.4\n"
                            "fxsnapshot 1 DIMMER 0.6 fx2 0.4\n").ok);
        CHECK(!restored.executorStateDeserialize(
                   legacy + "fxsnapshot 1 DIMMER 0.5 fx2 0.4\n"
                            "fxsnapshot 11 RED 0.6 fx2 0.9\n").ok);
        CHECK(restored.fxSnapshotValue(1, "DIMMER").value_or(-1) == 0.9);
        // Absent fixture/attribute dropped + counted, rest applied.
        ShowEngine droppedEngine;
        droppedEngine.loadProject(baseProject());
        CHECK(droppedEngine.executorStateDeserialize(
                  legacy + "fxsnapshot 999 DIMMER 0.5 fx2 0.4\n"
                           "fxsnapshot 1 NOPE 0.5 fx2 0.4\n"
                           "fxsnapshot 11 RED 0.4 fx2 0.4\n").ok);
        CHECK(droppedEngine.fxSnapshotCount() == 1);
        CHECK(droppedEngine.executorStateLastDropped() == 2);
        // Whole show file roundtrip carries the snapshot, not blackout.
        const auto showPath = std::filesystem::temp_directory_path() /
                              "lumen-fxsnapshot-persist.lumen";
        CHECK(e.saveShowFile(showPath.string()).ok);  // blackout still on
        ShowEngine fromFile;
        CHECK(fromFile.loadShowFile(showPath.string()).ok);
        CHECK(fromFile.fxSnapshotCount() == 2);
        CHECK(!fromFile.blackout());
        std::filesystem::remove(showPath);
        // loadProject without executor state clears the snapshot.
        e.loadProject(baseProject());
        CHECK(e.fxSnapshotCount() == 0);
    }
    {
        // C API fx-snapshot surface.
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        double out = -1;
        CHECK(lumen_engine_fx_snapshot_active(h) == 0);
        CHECK(lumen_engine_fx_snapshot_value(h, 1, "DIMMER", &out) == 0);
        CHECK(lumen_engine_adopt_fx_snapshot(
                  h, "1:DIMMER=0.25;11:RED=0.4", "fx2", 0.42) == 1);
        CHECK(lumen_engine_fx_snapshot_active(h) == 1);
        CHECK(lumen_engine_fx_snapshot_count(h) == 2);
        CHECK(lumen_engine_fx_snapshot_value(h, 1, "DIMMER", &out) == 1 &&
              out == 0.25);
        CHECK(lumen_engine_fx_snapshot_value(h, 1, "NOPE", &out) == -1);
        char buf[8192];
        CHECK(lumen_engine_fx_snapshot_state_json(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"priority\":35") != std::string::npos);
        lumen_engine_tick(h, kFramePeriodSeconds);
        CHECK(closeByte(static_cast<std::uint8_t>(
                            lumen_engine_requested_channel(h, 1, 1)), 0.25));
        CHECK(closeByte(static_cast<std::uint8_t>(
                            lumen_engine_requested_channel(h, 1, 102)), 0.4));
        LumenSlotValue row{};
        CHECK(lumen_engine_fixture_attribute_value(h, 1, "DIMMER", &row) == 1);
        CHECK(row.fx_snapshot_present == 1 && row.fx_snapshot_value == 0.25);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.fx_snapshot > 0);
        // Refusals retain the previous snapshot.
        CHECK(lumen_engine_adopt_fx_snapshot(h, "1:DIMMER", "fx2", 0.5) == 0);
        CHECK(lumen_engine_adopt_fx_snapshot(h, "1:DIMMER=0.5;", "fx2",
                                             0.5) == 0);
        CHECK(lumen_engine_adopt_fx_snapshot(h, "999:DIMMER=0.5", "fx2",
                                             0.5) == 0);
        CHECK(lumen_engine_adopt_fx_snapshot(h, "", "fx2", 0.5) == 0);
        CHECK(lumen_engine_fx_snapshot_count(h) == 2);
        CHECK(lumen_engine_clear_fx_snapshot(h) == 1);
        CHECK(lumen_engine_fx_snapshot_active(h) == 0);
        CHECK(lumen_engine_adopt_fx_snapshot(nullptr, "1:DIMMER=0.5",
                                             "fx2", 0.5) == 0);
        CHECK(lumen_engine_fx_snapshot_state_json(nullptr, buf,
                                                  sizeof buf) == -1);
        lumen_engine_destroy(h);
    }


    {
        // Sneak/release adopted by ShowEngine (pri 38): base captured
        // from the underlying merge (cue), not a programmer snapshot;
        // captured programmer released at start, timed fade on the
        // virtual clock with stagger, cancel freezes into programmer,
        // undo/redo, auto-complete reveals live underlying.
        ShowEngine e = cueLayerEngine();  // cue: 1 DIMMER .8, 11 RED .9
        CHECK(e.go());
        render(e);
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.2));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.5));
        CHECK(e.setProgrammerAttribute(11, "RED", 0.3));
        auto preview = e.previewSneak({1, 11}, "all", "linear", 2.0, 1.0);
        CHECK(preview.has_value());
        CHECK(preview->phase == "preview");
        CHECK(preview->entries.size() == 3);
        CHECK(preview->changedCount == 3 && preview->alreadyCount == 0);
        CHECK(preview->total == 3.0);
        CHECK(preview->entries[0].fixtureId == 1 &&
              preview->entries[0].from == 0.2 &&
              preview->entries[0].base == 0.8 &&
              preview->entries[0].delay == 0.0);
        CHECK(preview->entries[2].fixtureId == 11 &&
              preview->entries[2].attribute == "RED" &&
              preview->entries[2].base == 0.9 &&
              preview->entries[2].delay == 1.0);
        CHECK(!e.sneakRunning());  // preview mutates no show state
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.2);
        const auto sneakVersion = e.versions().sneak;
        CHECK(e.startSneak({1, 11}, "all", "linear", 2.0, 1.0));
        CHECK(e.versions().sneak > sneakVersion);
        CHECK(e.sneakRunning());
        CHECK(!e.programmerValue(1, "DIMMER").has_value());
        CHECK(!e.programmerValue(11, "RED").has_value());
        render(e);  // t=0: layer holds the captured from values
        CHECK(closeByte(e.requestedChannel(1, 1), 0.2));
        CHECK(closeByte(e.requestedChannel(1, 101), 0.5));
        CHECK(closeByte(e.requestedChannel(1, 102), 0.3));
        e.tick(1.0);  // deterministic virtual clock
        CHECK(closeByte(e.requestedChannel(1, 1), 0.5));   // halfway
        CHECK(closeByte(e.requestedChannel(1, 101), 0.5));  // stagger hold
        CHECK(std::abs(e.sneakState().elapsed - 1.025) < 1e-9);  // +1 render tick
        CHECK(std::abs(e.sneakState().progress - 1.025 / 3.0) < 1e-9);
        e.tick(1.0);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));    // at base
        CHECK(closeByte(e.requestedChannel(1, 101), 0.25));
        CHECK(closeByte(e.requestedChannel(1, 102), 0.6));
        // Fresh programmer tweak (pri 40) wins over the sneak layer.
        CHECK(e.setProgrammerAttribute(11, "RED", 0.95));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 102), 0.95));
        // Cancel freezes the sample into programmer, keeps the tweak.
        CHECK(e.cancelSneak());
        CHECK(e.sneakState().phase == "cancelled");
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.8);
        CHECK(std::abs(e.programmerValue(11, "DIMMER").value_or(-1) - 0.2375) < 1e-9);
        CHECK(e.programmerValue(11, "RED").value_or(-1) == 0.95);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 101), 0.2375));
        CHECK(!e.cancelSneak());  // not running anymore
        // Undo cancel: running again at the frozen elapsed, tweak kept.
        CHECK(e.sneakUndo());
        CHECK(e.sneakRunning());
        CHECK(std::abs(e.sneakState().elapsed - 2.05) < 1e-9);
        CHECK(!e.programmerValue(1, "DIMMER").has_value());
        CHECK(e.programmerValue(11, "RED").value_or(-1) == 0.95);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 101), 0.2375));
        CHECK(e.sneakRedo());  // cancelled again, frozen values back
        CHECK(e.sneakState().phase == "cancelled");
        CHECK(std::abs(e.programmerValue(11, "DIMMER").value_or(-1) - 0.2375) < 1e-9);
        CHECK(e.sneakUndo());
        e.tick(1.0);  // auto-complete at total=3 on the virtual clock
        CHECK(e.sneakState().phase == "completed");
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));
        CHECK(e.requestedChannel(1, 101) == 0);  // underlying revealed
        CHECK(closeByte(e.requestedChannel(1, 102), 0.95));  // tweak stays
        // Undo after auto-complete undoes the start; redo reapplies it.
        CHECK(e.sneakUndo());
        CHECK(!e.sneakRunning());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.2);
        CHECK(e.sneakRedo());
        CHECK(e.sneakState().phase == "completed");
        CHECK(!e.programmerValue(1, "DIMMER").has_value());
        // Slot/diagnostics/state/live JSON + mirror expose pri 38.
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.1));
        CHECK(e.startSneak({1}, "dimmer", "smooth", 2.0, 0.0));
        e.tick(1.0);
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(1, "DIMMER", sv));
        CHECK(sv.sneakPresent && sv.sneakFrom == 0.1 && sv.sneakBase == 0.8);
        CHECK(std::abs(sv.sneakValue - 0.45) < 1e-9);  // smooth midpoint
        CHECK(e.diagnostics().sneakRunning);
        CHECK(e.diagnostics().sneakCount == 1);
        CHECK(e.diagnostics().sneakChangedCount == 1);
        CHECK(e.sneakStateJson().find("\"priority\":38") != std::string::npos);
        CHECK(e.sneakStateJson().find("\"persisted\":false") !=
              std::string::npos);
        CHECK(e.liveStateJson().find("\"sneak\":true") != std::string::npos);
        CHECK(e.diagnosticsJson().find("\"sneak\":{") != std::string::npos);
        const core::DmxEngine& mirror = e.syncToDmxEngine();
        CHECK(mirror.layerNames().size() == 10);
        CHECK(closeByte(mirror.requestedValue(1, 1), 0.45));
        CHECK(e.completeSneak());
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));
    }
    {
        // Priority stack: base includes fx-snapshot (35); sneak (38)
        // below programmer (40), highlight (45), park (50), GM/blackout.
        // Underlying moving during the fade is revealed at completion.
        ShowEngine e;
        e.loadProject(baseProject());
        CHECK(e.adoptFxSnapshot({{1, "DIMMER", 0.25, false}}, "fx2", 0.1));
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.85));
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.9));
        auto preview = e.previewSneak({1, 21}, "dimmer", "smooth", 2.0, 0.0);
        CHECK(preview.has_value() && preview->entries.size() == 1);
        CHECK(preview->entries[0].base == 0.25);  // fx layer is the base
        CHECK(e.startSneak({1, 21}, "dimmer", "smooth", 2.0, 0.0));
        CHECK(e.programmerValue(21, "PAN").value_or(-1) == 0.9);  // scope
        e.tick(1.0);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.55));  // smooth mid
        CHECK(e.setHighlight("solo", {11}, -1, 0.7, 0.1));
        render(e);
        CHECK(e.requestedChannel(1, 1) == 0);  // highlight above sneak
        CHECK(e.parkAttribute(1, "DIMMER", 0.33));
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.33));  // park above
        e.setGrandMaster(0.5);
        render(e);
        CHECK(closeByte(e.dmxChannel(1, 1), 0.165));
        e.setBlackout(true);
        render(e);
        CHECK(e.dmxChannel(1, 1) == 0);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.33));
        e.setBlackout(false);
        e.setGrandMaster(1.0);
        CHECK(e.unparkFixture(1) == 1);
        e.clearHighlight();
        // Underlying moves mid-fade: completion reveals the live base.
        CHECK(e.adoptFxSnapshot({{1, "DIMMER", 0.6, false}}, "fx2", 0.2));
        CHECK(e.completeSneak());
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.6));
    }
    {
        // Atomic refusals + already/duration-0 + identity survival.
        ShowEngine e = cueLayerEngine();
        CHECK(e.go());
        render(e);
        CHECK(!e.cancelSneak() && !e.completeSneak());
        CHECK(!e.sneakUndo() && !e.sneakRedo());
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.8));  // == cue base
        const auto v0 = e.versions().sneak;
        CHECK(!e.startSneak({}, "all", "linear", 1.0, 0.0));
        CHECK(!e.startSneak({1, 1}, "all", "linear", 1.0, 0.0));
        CHECK(!e.startSneak({999}, "all", "linear", 1.0, 0.0));
        CHECK(!e.startSneak({0}, "all", "linear", 1.0, 0.0));
        CHECK(!e.startSneak({1}, "bogus", "linear", 1.0, 0.0));
        CHECK(!e.startSneak({1}, "all", "bounce", 1.0, 0.0));
        CHECK(!e.startSneak({1}, "all", "linear", -1.0, 0.0));
        CHECK(!e.startSneak({1}, "all", "linear", 61.0, 0.0));
        CHECK(!e.startSneak({1}, "all", "linear",
                            std::numeric_limits<double>::quiet_NaN(), 0.0));
        CHECK(!e.startSneak({1}, "all", "linear", 1.0, 5.5));
        CHECK(!e.startSneak({11}, "all", "linear", 1.0, 0.0));  // no prog
        CHECK(!e.previewSneak({999}, "all", "linear", 1.0, 0.0).has_value());
        CHECK(e.versions().sneak == v0);
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.8);
        // Already-equal entry still releases, duration 0 completes now.
        CHECK(e.startSneak({1}, "all", "linear", 0.0, 0.0));
        CHECK(e.sneakState().phase == "completed");
        CHECK(e.sneakState().alreadyCount == 1);
        CHECK(e.sneakState().changedCount == 0);
        CHECK(!e.programmerValue(1, "DIMMER").has_value());
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.8));
        // Identity: move/unpatch/repatch/copy while running.
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.2));
        CHECK(e.startSneak({1}, "all", "linear", 10.0, 0.0));
        CHECK(!e.startSneak({1}, "all", "linear", 1.0, 0.0));  // running
        CHECK(e.moveFixture(1, 1, 10).ok);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 10), 0.2));
        ShowEngine copy = e;
        CHECK(copy.sneakRunning());
        render(copy);
        CHECK(closeByte(copy.requestedChannel(1, 10), 0.2));
        CHECK(e.unpatchFixture(1).ok);
        CHECK(e.sneakState().inactive == 1);
        CHECK(e.sneakState().activeCount == 0);
        CHECK(e.patchFixture({1, "Front", "generic-dimmer", "1ch", 1, 10}).ok);
        CHECK(e.sneakState().activeCount == 1);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 10), 0.2));
        // Cancel while unpatched freezes by identity, not lost.
        CHECK(e.unpatchFixture(1).ok);
        CHECK(e.cancelSneak());
        CHECK(std::abs(e.programmerValue(1, "DIMMER").value_or(-1) - 0.203) < 1e-9);  // 2 render ticks
        CHECK(e.patchFixture({1, "Front", "generic-dimmer", "1ch", 1, 10}).ok);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 10), 0.2));
        CHECK(e.startSneak({1}, "all", "linear", 10.0, 0.0));
        // Persistence: never saved; save refused while running, codec
        // carries no sneak lines, import/load clear transition+history.
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("sneak") == std::string::npos);
        const auto showPath = std::filesystem::temp_directory_path() /
                              "lumen-sneak-persist.lumen";
        CHECK(!e.saveShowFile(showPath.string()).ok);
        CHECK(e.completeSneak());
        CHECK(e.saveShowFile(showPath.string()).ok);
        ShowEngine fromFile;
        CHECK(fromFile.loadShowFile(showPath.string()).ok);
        CHECK(fromFile.sneakState().phase == "idle");
        std::filesystem::remove(showPath);
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.2));
        CHECK(e.startSneak({1}, "all", "linear", 10.0, 0.0));
        CHECK(e.executorStateDeserialize(codec).ok);
        CHECK(e.sneakState().phase == "idle");
        CHECK(!e.sneakUndo());
        e.loadProject(baseProject());
        CHECK(e.sneakState().phase == "idle");
    }
    {
        // Determinism: identical call sequences, byte-identical frames.
        auto runOnce = [] {
            ShowEngine e = cueLayerEngine();
            (void)e.go();
            e.tick(kFramePeriodSeconds);
            (void)e.setProgrammerAttribute(1, "DIMMER", 0.2);
            (void)e.setProgrammerAttribute(11, "RED", 0.3);
            (void)e.startSneak({1, 11}, "all", "ease-in", 2.0, 0.5);
            e.runFrames(37);
            return e.copyFrame();
        };
        const OwnedFrame a = runOnce();
        const OwnedFrame b = runOnce();
        CHECK(a.universes.size() == b.universes.size());
        bool identical = a.universes.size() == b.universes.size();
        for (std::size_t i = 0; identical && i < a.universes.size(); ++i)
            identical = a.universes[i].requested ==
                            b.universes[i].requested &&
                        a.universes[i].effective ==
                            b.universes[i].effective;
        CHECK(identical);
    }
    {
        // C API sneak surface (append-only structs carry sneak tail).
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[16384];
        double out = -1;
        CHECK(lumen_engine_sneak_running(h) == 0);
        CHECK(lumen_engine_sneak_preview_json(h, "1", "all", "linear", 2.0,
                                              0.0, buf, sizeof buf) == -1);
        CHECK(lumen_engine_go(h) == 1);  // cue 1: front DIMMER 0.8
        lumen_engine_advance(h, 3.5);
        CHECK(lumen_engine_set_programmer(h, 1, "DIMMER", 0.2) == 1);
        CHECK(lumen_engine_sneak_preview_json(h, "1", "all", "linear", 2.0,
                                              0.0, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"phase\":\"preview\"") !=
              std::string::npos);
        CHECK(std::string(buf).find("\"base\":0.8") != std::string::npos);
        CHECK(lumen_engine_sneak_start(h, "1,,2", "all", "linear", 2.0,
                                       0.0) == 0);
        CHECK(lumen_engine_sneak_start(h, "999", "all", "linear", 2.0,
                                       0.0) == 0);
        CHECK(lumen_engine_sneak_start(h, "1", "all", "linear", 2.0, 0.0) == 1);
        CHECK(lumen_engine_sneak_running(h) == 1);
        CHECK(lumen_engine_sneak_count(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 1, "DIMMER", &out) == 0);
        lumen_engine_tick(h, 1.0);
        CHECK(closeByte(static_cast<std::uint8_t>(
                            lumen_engine_requested_channel(h, 1, 1)), 0.5));
        CHECK(lumen_engine_sneak_value(h, 1, "DIMMER", &out) == 1 &&
              std::abs(out - 0.5) < 1e-9);
        CHECK(lumen_engine_sneak_value(h, 2, "DIMMER", &out) == 0);
        CHECK(lumen_engine_sneak_value(h, 1, "NOPE", &out) == -1);
        LumenSlotValue row{};
        CHECK(lumen_engine_fixture_attribute_value(h, 1, "DIMMER", &row) == 1);
        CHECK(row.sneak_present == 1 && row.sneak_from == 0.2 &&
              row.sneak_base == 0.8);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.sneak > 0);
        CHECK(lumen_engine_sneak_state_json(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"priority\":38") != std::string::npos);
        CHECK(lumen_engine_sneak_cancel(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 1, "DIMMER", &out) == 1 &&
              std::abs(out - 0.5) < 1e-9);
        CHECK(lumen_engine_sneak_undo(h) == 1);
        CHECK(lumen_engine_sneak_running(h) == 1);
        CHECK(lumen_engine_sneak_redo(h) == 1);
        CHECK(lumen_engine_sneak_running(h) == 0);
        CHECK(lumen_engine_sneak_undo(h) == 1);
        CHECK(lumen_engine_sneak_complete(h) == 1);
        lumen_engine_tick(h, kFramePeriodSeconds);
        CHECK(closeByte(static_cast<std::uint8_t>(
                            lumen_engine_requested_channel(h, 1, 1)), 0.8));
        CHECK(lumen_engine_sneak_start(nullptr, "1", "all", "linear", 1.0,
                                       0.0) == 0);
        CHECK(lumen_engine_sneak_state_json(nullptr, buf, sizeof buf) == -1);
        lumen_engine_destroy(h);
    }

    {
        // Blind programmer adopted by ShowEngine (no layer; apply ->
        // programmer pri 40): capture identity+presence from the
        // programmer (merge recorded as context only), blind edits
        // never touch live output, three-way merge vs the CURRENT
        // programmer (blind-only auto-blind, live-only auto-live,
        // both-moved = explicit conflict blocking atomic apply),
        // keep-live/keep-blind/per-attribute, undo/redo snapshots
        // (apply-undo guarded), unpatched inactive counted.
        ShowEngine e = cueLayerEngine();  // cue: 1 DIMMER .8, 11 RED .9
        CHECK(e.go());
        render(e);
        CHECK(!e.blindCaptured());
        CHECK(!e.blindSet(1, "DIMMER", 0.5));   // no session yet
        CHECK(!e.blindApply());
        CHECK(e.blindResolveAll("blind") == -1);
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.2));
        CHECK(e.setProgrammerAttribute(11, "RED", 0.3));
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.7));
        const auto blindVersion0 = e.versions().blind;
        CHECK(e.blindCapture());
        CHECK(e.blindCaptured());
        CHECK(e.versions().blind > blindVersion0);
        BlindState st = e.blindState();
        CHECK(st.captured && st.entries.size() == 3);
        CHECK(st.diffCount == 0 && st.conflictCount == 0 && st.canApply);
        CHECK(st.liveCount == 3 && st.blindCount == 3);
        CHECK(st.activeCount == 3 && st.inactive == 0);
        CHECK(st.entries[0].fixtureId == 1 && st.entries[0].baseValue == 0.2);
        CHECK(st.entries[0].baseMerge == 0.2);  // programmer wins merge
        // Blind edits: change, add (new patched identity), remove.
        CHECK(e.blindSet(1, "DIMMER", 0.6));
        CHECK(e.blindSet(11, "GREEN", 0.4));
        CHECK(e.blindRemove(11, "RED"));
        CHECK(!e.blindSet(1, "DIMMER", 1.5));    // strict range
        CHECK(!e.blindSet(1, "DIMMER", -0.1));
        CHECK(!e.blindSet(999, "DIMMER", 0.5));  // invented identity
        CHECK(!e.blindSet(1, "NOPE", 0.5));
        CHECK(!e.blindRemove(1, "GREEN"));       // not in session
        st = e.blindState();
        CHECK(st.entries.size() == 4 && st.diffCount == 3);
        CHECK(st.conflictCount == 0 && st.canApply);  // blind-only auto
        // Live output + programmer untouched by blind edits.
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.2));
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.2);
        CHECK(!e.programmerValue(11, "GREEN").has_value());
        CHECK(e.programmerValue(11, "RED").value_or(-1) == 0.3);
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(1, "DIMMER", sv));
        CHECK(sv.blindPresent && sv.blindValuePresent && sv.blindValue == 0.6);
        CHECK(sv.blindBasePresent && sv.blindBaseValue == 0.2);
        CHECK(!sv.blindConflict && sv.blindMergedPresent &&
              sv.blindMergedValue == 0.6);
        CHECK(e.fixtureAttributeValue(11, "RED", sv));
        CHECK(sv.blindPresent && !sv.blindValuePresent &&
              !sv.blindMergedPresent);  // removal preview
        // Live tweak during blind editing on an untouched identity:
        // live-only move auto-resolves live, never overwritten.
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.9));
        st = e.blindState();
        CHECK(st.diffCount == 4 && st.conflictCount == 0);
        // Live tweak on a blind-edited identity: true conflict.
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.5));
        st = e.blindState();
        CHECK(st.conflictCount == 1 && !st.canApply);
        CHECK(e.fixtureAttributeValue(1, "DIMMER", sv) && sv.blindConflict);
        CHECK(!e.blindApply());  // atomic refusal, nothing written
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.5);
        CHECK(!e.programmerValue(11, "GREEN").has_value());
        CHECK(e.programmerValue(11, "RED").value_or(-1) == 0.3);
        // Presence conflict: live releases what blind changed.
        CHECK(e.blindResolve(1, "DIMMER", "blind"));
        CHECK(e.blindState().conflictCount == 0);
        CHECK(!e.blindResolve(21, "PAN", "sideways"));
        // Outside-session programmer identity added after capture:
        // apply must not touch it (no clear+rewrite).
        CHECK(e.setProgrammerAttribute(22, "TILT", 0.33));
        CHECK(e.blindApply());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.6);
        CHECK(e.programmerValue(11, "GREEN").value_or(-1) == 0.4);
        CHECK(!e.programmerValue(11, "RED").has_value());
        CHECK(e.programmerValue(21, "PAN").value_or(-1) == 0.9);
        CHECK(e.programmerValue(22, "TILT").value_or(-1) == 0.33);
        st = e.blindState();  // rebased clean
        CHECK(st.diffCount == 0 && st.conflictCount == 0 && st.canApply);
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.6));
        // Undo apply: programmer + pre-apply session restored.
        CHECK(e.blindUndo());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.5);
        CHECK(!e.programmerValue(11, "GREEN").has_value());
        CHECK(e.programmerValue(11, "RED").value_or(-1) == 0.3);
        CHECK(e.programmerValue(22, "TILT").value_or(-1) == 0.33);
        CHECK(e.blindState().diffCount == 4);
        CHECK(e.blindRedo());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.6);
        CHECK(e.blindState().diffCount == 0);
        // Guarded apply-undo: newer live edit blocks the undo.
        CHECK(e.blindSet(1, "DIMMER", 0.1));
        CHECK(e.blindApply());
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.44));
        CHECK(!e.blindUndo());  // would clobber 0.44: refused
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.44);
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.1));
        CHECK(e.blindUndo());   // back at applied state: undo allowed
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.6);
        CHECK(e.blindRedo());
        // Strategies override the three-way auto resolution.
        CHECK(e.blindSet(1, "DIMMER", 0.2));
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.8));
        CHECK(e.blindState().conflictCount == 1);
        CHECK(e.blindSetStrategy("keep-live"));
        CHECK(e.blindState().conflictCount == 0);
        CHECK(e.blindApply());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.8);
        CHECK(e.blindSetStrategy("keep-blind"));
        CHECK(e.blindSet(1, "DIMMER", 0.25));
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.75));
        CHECK(e.blindApply());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.25);
        CHECK(!e.blindSetStrategy("whatever"));
        CHECK(e.blindSetStrategy("per-attribute"));
        // Resolve-all + reset + edit undo/redo.
        CHECK(e.blindSet(1, "DIMMER", 0.3));
        CHECK(e.blindSet(11, "GREEN", 0.9));
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.7));
        CHECK(e.setProgrammerAttribute(11, "GREEN", 0.1));
        CHECK(e.blindState().conflictCount == 2);
        CHECK(e.blindResolveAll("live") == 2);
        CHECK(e.blindState().conflictCount == 0);
        CHECK(e.blindUndo());  // resolve-all undone as one snapshot
        CHECK(e.blindState().conflictCount == 2);
        CHECK(e.blindRedo());
        CHECK(e.blindReset());  // blind back to base, resolutions gone
        st = e.blindState();
        CHECK(st.conflictCount == 0);  // live-only moves auto-live
        CHECK(e.blindApply());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.7);
        CHECK(e.programmerValue(11, "GREEN").value_or(-1) == 0.1);
        // Diagnostics / JSON / live state carry the session.
        CHECK(e.blindSet(1, "DIMMER", 0.55));
        const EngineDiagnostics diag = e.diagnostics();
        CHECK(diag.blindCaptured && diag.blindCount == 4);
        CHECK(diag.blindDiffCount == 1 && diag.blindConflictCount == 0);
        CHECK(diag.blindCanApply && diag.blindInactive == 0);
        CHECK(e.blindStateJson().find("\"priority\":40") !=
              std::string::npos);
        CHECK(e.blindStateJson().find("\"persisted\":false") !=
              std::string::npos);
        CHECK(e.blindStateJson().find("\"kind\":\"changed\"") !=
              std::string::npos);
        CHECK(e.diagnosticsJson().find("\"blind\":{") != std::string::npos);
        CHECK(e.liveStateJson().find("\"blind\":{") != std::string::npos);
        CHECK(e.liveStateJson().find("\"blindConflict\":false") !=
              std::string::npos);
        CHECK(e.blindValue(1, "DIMMER").value_or(-1) == 0.55);
        CHECK(!e.blindValue(1, "GREEN").has_value());
        // Persistence: dirty session blocks show save; codec has no
        // blind lines; import clears the session.
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("blind") == std::string::npos);
        const std::string showPath =
            (std::filesystem::temp_directory_path() /
             "lumen-blind-test.lumen").string();
        CHECK(!e.saveShowFile(showPath));
        CHECK(e.blindApply());  // clean session may save
        CHECK(e.saveShowFile(showPath));
        CHECK(e.blindSet(1, "DIMMER", 0.15));
        CHECK(e.executorStateDeserialize(codec));
        CHECK(!e.blindCaptured());  // import clears, never resumes
        CHECK(e.blindState().entries.empty());
        // Discard + undo restores the session; load clears it.
        CHECK(e.blindCapture());
        CHECK(e.blindSet(1, "DIMMER", 0.66));
        CHECK(e.blindDiscard());
        CHECK(!e.blindCaptured());
        CHECK(e.blindUndo());
        CHECK(e.blindCaptured() && e.blindState().diffCount == 1);
        ShowEngine copy = e;  // copies carry the session
        CHECK(copy.blindCaptured() && copy.blindState().diffCount == 1);
        e.loadProject(baseProject());
        CHECK(!e.blindCaptured());
        std::error_code ec;
        std::filesystem::remove(showPath, ec);
    }
    {
        // Blind unpatch: entry inactive + counted, still editable,
        // apply writes the identity, re-patch reactivates it.
        ShowEngine e = cueLayerEngine();
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.7));
        CHECK(e.blindCapture());
        CHECK(e.blindSet(21, "PAN", 0.2));
        CHECK(e.unpatchFixture(21).ok);
        BlindState st = e.blindState();
        CHECK(st.entries.size() == 1 && st.inactive == 1 &&
              st.activeCount == 0);
        CHECK(st.diffCount == 1 && st.canApply);
        CHECK(e.blindSet(21, "PAN", 0.25));  // inactive edit allowed
        CHECK(e.blindApply());
        CHECK(e.programmerValue(21, "PAN").value_or(-1) == 0.25);
        CHECK(e.patchFixture({21, "Spot A", "generic-spot", "standard",
                              2, 1}).ok);
        render(e);
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(21, "PAN", sv));
        CHECK(sv.programmerPresent && sv.programmerValue == 0.25);
        CHECK(sv.blindPresent && !sv.blindConflict);
        CHECK(e.blindState().inactive == 0);
        // Highlight (45) and park (50) still win over applied blind
        // programmer values (pri 40).
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.3));
        CHECK(e.blindCapture());
        CHECK(e.blindSet(1, "DIMMER", 0.9));
        CHECK(e.setHighlight("highlight", {1}, -1, 0.5, 0.15));
        CHECK(e.parkAttribute(11, "RED", 0.11, "manual"));
        CHECK(e.blindApply());
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.5));   // highlight
        CHECK(closeByte(e.requestedChannel(1, 102), 0.11));  // park
        e.clearHighlight();
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.9));   // programmer
    }
    {
        // C API blind surface (append-only structs carry blind tail).
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[32768];
        double out = -1;
        CHECK(lumen_engine_blind_captured(h) == 0);
        CHECK(lumen_engine_blind_set(h, 1, "DIMMER", 0.5) == 0);
        CHECK(lumen_engine_go(h) == 1);
        lumen_engine_advance(h, 3.5);
        CHECK(lumen_engine_set_programmer(h, 1, "DIMMER", 0.2) == 1);
        CHECK(lumen_engine_blind_capture(h) == 1);
        CHECK(lumen_engine_blind_captured(h) == 1);
        CHECK(lumen_engine_blind_count(h) == 1);
        CHECK(lumen_engine_blind_set(h, 1, "DIMMER", 0.6) == 1);
        CHECK(lumen_engine_blind_set(h, 1, "DIMMER", 1.5) == 0);
        CHECK(lumen_engine_blind_value(h, 1, "DIMMER", &out) == 1 &&
              std::abs(out - 0.6) < 1e-9);
        CHECK(lumen_engine_blind_value(h, 2, "DIMMER", &out) == 0);
        CHECK(lumen_engine_blind_value(h, 1, "NOPE", &out) == -1);
        lumen_engine_tick(h, kFramePeriodSeconds);
        CHECK(closeByte(static_cast<std::uint8_t>(
                            lumen_engine_requested_channel(h, 1, 1)), 0.2));
        CHECK(lumen_engine_set_programmer(h, 1, "DIMMER", 0.5) == 1);
        CHECK(lumen_engine_blind_conflict_count(h) == 1);
        CHECK(lumen_engine_blind_apply(h) == 0);  // conflict blocks
        CHECK(lumen_engine_blind_resolve(h, 1, "DIMMER", "blind") == 1);
        CHECK(lumen_engine_blind_state_json(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"priority\":40") !=
              std::string::npos);
        CHECK(std::string(buf).find("\"conflicts\":0") !=
              std::string::npos);
        LumenSlotValue row{};
        CHECK(lumen_engine_fixture_attribute_value(h, 1, "DIMMER", &row) ==
              1);
        CHECK(row.blind_present == 1 && row.blind_value == 0.6 &&
              row.blind_base_value == 0.2 && row.blind_conflict == 0 &&
              row.blind_merged_value == 0.6);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.blind > 0);
        CHECK(lumen_engine_blind_apply(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 1, "DIMMER", &out) == 1 &&
              std::abs(out - 0.6) < 1e-9);
        CHECK(lumen_engine_blind_undo(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 1, "DIMMER", &out) == 1 &&
              std::abs(out - 0.5) < 1e-9);
        CHECK(lumen_engine_blind_redo(h) == 1);
        CHECK(lumen_engine_blind_set_strategy(h, "keep-live") == 1);
        CHECK(lumen_engine_blind_set_strategy(h, "nope") == 0);
        CHECK(lumen_engine_blind_resolve_all(h, "nope") == -1);
        CHECK(lumen_engine_blind_discard(h) == 1);
        CHECK(lumen_engine_blind_captured(h) == 0);
        CHECK(lumen_engine_blind_capture(nullptr) == 0);
        CHECK(lumen_engine_blind_state_json(nullptr, buf, sizeof buf) ==
              -1);
        lumen_engine_destroy(h);
    }


    {
        // Align/fan/phase session adopted by ShowEngine: ordered
        // identity + grid capture, progtools preview core from the
        // live programmer, atomic pri-40 apply of changed rows only,
        // stale guard, undo/redo snapshots, phase never applied.
        ShowEngine e = cueLayerEngine();
        CHECK(!e.alignFanCaptured());
        CHECK(!e.alignFanOp("fan", 0.5, 0.4, 1));
        CHECK(!e.alignFanApply());
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.2));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.4));
        CHECK(e.setProgrammerAttribute(21, "DIMMER", 0.9));
        CHECK(e.setProgrammerAttribute(11, "RED", 0.33));  // outside row
        // Atomic capture refusals leave no session.
        CHECK(!e.alignFanCapture("DIMMER", {}));
        CHECK(!e.alignFanCapture("DIMMER", {{1}, {1}}));
        CHECK(!e.alignFanCapture("DIMMER", {{0}}));
        CHECK(!e.alignFanCapture("DIMMER", {{999}}));
        CHECK(!e.alignFanCapture("NOPE", {{1}}));
        CHECK(!e.alignFanCapture("DIMMER", {{1, true, 1.5, 0.0}}));
        CHECK(!e.alignFanCapture("bad attr!", {{1}}));
        CHECK(!e.alignFanCaptured());
        const auto afVersion0 = e.versions().alignFan;
        CHECK(e.alignFanCapture("DIMMER",
                                {{1, true, 0.0, 0.0},
                                 {11, true, 0.5, 0.5},
                                 {21, true, 1.0, 1.0},
                                 {22, true, 1.0, 0.0}}));
        CHECK(e.alignFanCaptured());
        CHECK(e.versions().alignFan > afVersion0);
        AlignFanState st = e.alignFanState();
        CHECK(st.entries.size() == 4 && st.activeCount == 4 &&
              st.inactive == 0 && st.missingCount == 1 &&
              st.gridCount == 4 && !st.hasPreview && !st.canApply);
        CHECK(st.entries[0].index == 0 && st.entries[3].index == 3);
        CHECK(st.entries[0].basePresent &&
              st.entries[0].baseValue == 0.2);
        CHECK(!st.entries[3].basePresent);  // missing never invented
        // Ops reading current refuse with a missing row, atomically.
        CHECK(!e.alignFanOp("align-mean", 0, 0, 1));
        CHECK(!e.alignFanOp("mirror", 0, 0, 1));
        CHECK(!e.alignFanOp("bogus", 0, 0, 1));
        CHECK(!e.alignFanOp("fan", 1.5, 0.4, 1));
        CHECK(!e.alignFanState().hasPreview);
        // Fan sets the missing row, clamp flagged, preview is not
        // output and does not touch the programmer.
        render(e);
        const auto beforeByte = e.requestedChannel(1, 1);
        CHECK(e.alignFanOp("fan", 0.8, 0.8, 1));
        st = e.alignFanState();
        CHECK(st.hasPreview && !st.hasPhase && st.canApply);
        CHECK(std::abs(st.entries[0].previewValue - 0.4) < 1e-9);
        CHECK(st.entries[3].previewValue == 1.0 &&
              st.entries[3].clamped && st.clampedCount == 1);
        CHECK(st.changedCount == 4 && st.staleCount == 0);
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.2);
        CHECK(!e.programmerValue(22, "DIMMER").has_value());
        render(e);
        CHECK(e.requestedChannel(1, 1) == beforeByte);
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(1, "DIMMER", sv));
        CHECK(sv.alignFanPresent && sv.alignFanIndex == 0 &&
              sv.alignFanBasePresent && sv.alignFanBaseValue == 0.2 &&
              sv.alignFanPreviewPresent &&
              std::abs(sv.alignFanPreviewValue - 0.4) < 1e-9 &&
              sv.alignFanChanged && !sv.alignFanStale &&
              !sv.alignFanPhasePresent);
        CHECK(e.diagnostics().alignFanCaptured &&
              e.diagnostics().alignFanChangedCount == 4 &&
              e.diagnostics().alignFanCanApply);
        CHECK(e.diagnosticsJson().find("\"alignFan\"") !=
              std::string::npos);
        CHECK(e.liveStateJson().find("\"alignFan\"") !=
              std::string::npos);
        CHECK(e.alignFanStateJson().find("\"priority\":40") !=
              std::string::npos);
        CHECK(e.alignFanStateJson().find("\"persisted\":false") !=
              std::string::npos);
        // Save refused with an unapplied changed preview.
        const auto afPath = std::filesystem::temp_directory_path() /
            "lumen_alignfan_show.lumen";
        CHECK(!e.saveShowFile(afPath.string()).ok);
        // Stale: live tweak after preview blocks apply atomically.
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.45));
        st = e.alignFanState();
        CHECK(st.staleCount == 1 && !st.canApply);
        CHECK(e.fixtureAttributeValue(11, "DIMMER", sv) &&
              sv.alignFanStale);
        CHECK(!e.alignFanApply());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.2);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.45);
        CHECK(!e.programmerValue(22, "DIMMER").has_value());
        // Re-op recomputes from live (base refreshed), then apply.
        CHECK(e.alignFanOp("fan", 0.8, 0.8, 1));
        CHECK(e.alignFanState().staleCount == 0);
        CHECK(e.alignFanApply());
        CHECK(std::abs(e.programmerValue(1, "DIMMER").value_or(-1) -
                       0.4) < 1e-9);
        CHECK(e.programmerValue(22, "DIMMER").value_or(-1) == 1.0);
        CHECK(e.programmerValue(11, "RED").value_or(-1) == 0.33);
        st = e.alignFanState();
        CHECK(st.changedCount == 0 && st.staleCount == 0 &&
              !st.canApply);
        CHECK(e.alignFanApply());  // clean no-op
        CHECK(e.saveShowFile(afPath.string()).ok);
        std::error_code afEc;
        std::filesystem::remove(afPath, afEc);
        // Undo apply restores programmer + preview; redo reapplies.
        CHECK(e.alignFanUndo());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.2);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.45);
        CHECK(!e.programmerValue(22, "DIMMER").has_value());
        CHECK(e.alignFanState().changedCount == 4);
        CHECK(e.alignFanRedo());
        CHECK(std::abs(e.programmerValue(1, "DIMMER").value_or(-1) -
                       0.4) < 1e-9);
        // Guarded apply-undo: tweak after apply, undo refuses and
        // history survives; restoring the tweak unblocks it.
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.7));
        CHECK(!e.alignFanUndo());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.7);
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.4));
        CHECK(e.alignFanUndo());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.2);
        CHECK(e.alignFanRedo());
        // Clear preview keeps capture; undo/redo around it.
        CHECK(e.alignFanClearPreview());
        CHECK(e.alignFanCaptured() && !e.alignFanState().hasPreview);
        CHECK(!e.alignFanClearPreview());
        CHECK(e.alignFanUndo());
        CHECK(e.alignFanState().hasPreview);
        CHECK(e.alignFanRedo());
        CHECK(!e.alignFanState().hasPreview);
        // Discard closes; undo restores; copy carries; load clears.
        CHECK(e.alignFanDiscard());
        CHECK(!e.alignFanCaptured());
        CHECK(e.alignFanUndo());
        CHECK(e.alignFanCaptured());
        ShowEngine copy = e;
        CHECK(copy.alignFanCaptured() &&
              copy.alignFanState().entries.size() == 4);
        const std::string exported = e.executorStateSerialize();
        CHECK(e.executorStateDeserialize(exported).ok);
        CHECK(!e.alignFanCaptured());  // import clears session
        CHECK(!e.alignFanState().canUndo);
    }
    {
        // Full op set on live values + grid fan/phase.
        ShowEngine e = cueLayerEngine();
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.2));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.4));
        CHECK(e.setProgrammerAttribute(21, "DIMMER", 0.9));
        CHECK(e.setProgrammerAttribute(22, "DIMMER", 0.5));
        CHECK(e.alignFanCapture("DIMMER",
                                {{1, true, 0.0, 0.0},
                                 {11, true, 0.5, 0.5},
                                 {21, true, 1.0, 1.0},
                                 {22, true, 0.0, 1.0}}));
        auto preview0 = [&]() {
            return e.alignFanState().entries[0].previewValue;
        };
        CHECK(e.alignFanOp("align-first", 0, 0, 1) && preview0() == 0.2);
        CHECK(e.alignFanState().changedCount == 3);
        // Stale on a no-op row (preview == live) also blocks apply.
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.25));
        CHECK(e.alignFanState().staleCount == 1);
        CHECK(!e.alignFanApply());
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.2));
        CHECK(e.alignFanOp("align-last", 0, 0, 1) && preview0() == 0.5);
        CHECK(e.alignFanOp("align-mean", 0, 0, 1) &&
              std::abs(preview0() - 0.5) < 1e-9);
        CHECK(e.alignFanOp("align-min", 0, 0, 1) && preview0() == 0.2);
        CHECK(e.alignFanOp("align-max", 0, 0, 1) && preview0() == 0.9);
        CHECK(e.alignFanOp("mirror", 0, 0, 1) && preview0() == 0.5 &&
              e.alignFanState().entries[1].previewValue == 0.9);
        CHECK(e.alignFanOp("invert", 0, 0, 1) &&
              std::abs(preview0() - 0.8) < 1e-9);
        CHECK(e.alignFanOp("step", 0.05, 0, 1) &&
              std::abs(preview0() - 0.25) < 1e-9 &&
              std::abs(e.alignFanState().entries[2].previewValue - 0.95) < 1e-9);
        CHECK(e.alignFanOp("step", 0.5, 0, 1) &&
              e.alignFanState().entries[2].clamped);
        CHECK(e.alignFanOp("gradient", 0.1, 0.7, 1) &&
              std::abs(e.alignFanState().entries[3].previewValue - 0.7) <
                  1e-9);
        CHECK(e.alignFanOp("shuffle", 0, 0, 42));
        std::vector<double> shuffled;
        for (const auto& row : e.alignFanState().entries)
            shuffled.push_back(row.previewValue);
        std::vector<double> sorted = shuffled;
        std::sort(sorted.begin(), sorted.end());
        CHECK((sorted == std::vector<double>{0.2, 0.4, 0.5, 0.9}));
        CHECK(e.alignFanState().opSeed == 42);
        CHECK(e.alignFanOp("shuffle", 0, 0, 42));
        CHECK(e.alignFanState().entries[0].previewValue == shuffled[0]);
        // Fan-x: mirrored wings (x 0 rows) share the value.
        CHECK(e.alignFanOp("fan-x", 0.65, 0.8, 1));
        AlignFanState st = e.alignFanState();
        CHECK(std::abs(st.entries[0].previewValue - 0.25) < 1e-9 &&
              st.entries[0].previewValue ==
                  st.entries[3].previewValue &&
              st.entries[2].previewValue == 1.0);
        CHECK(e.alignFanOp("fan-y", 0.5, 0.6, 1) &&
              std::abs(preview0() - 0.2) < 1e-9);
        // Phase-x/y: wrapped degrees, preview only, apply refused,
        // save refused, programmer untouched.
        CHECK(e.alignFanOp("phase-x", 0.25, 1.0, 1));
        st = e.alignFanState();
        CHECK(st.hasPhase && !st.hasPreview && !st.canApply);
        CHECK(st.entries[0].phaseDeg == 270 &&
              st.entries[1].phaseDeg == 90 &&
              st.entries[2].phaseDeg == 270);
        CHECK(!e.alignFanApply());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.2);
        const auto afPath = std::filesystem::temp_directory_path() /
            "lumen_alignfan_phase.lumen";
        CHECK(!e.saveShowFile(afPath.string()).ok);
        CHECK(e.alignFanOp("phase-y", 0.0, 1.0, 1) &&
              e.alignFanState().entries[2].phaseDeg == 180);
        CHECK(e.alignFanClearPreview());
        CHECK(e.saveShowFile(afPath.string()).ok);
        std::error_code afEc;
        std::filesystem::remove(afPath, afEc);
        // Grid ops refuse without coordinates (plain capture).
        CHECK(e.alignFanCapture("DIMMER", {{1}, {11}}));
        CHECK(e.alignFanState().gridCount == 0);
        CHECK(!e.alignFanOp("fan-x", 0.5, 0.5, 1));
        CHECK(!e.alignFanOp("phase-y", 0.5, 0.5, 1));
        CHECK(e.alignFanOp("fan", 0.5, 0.4, 1));
        e.loadProject(baseProject());
        CHECK(!e.alignFanCaptured());
    }
    {
        // Unpatch: row inactive + counted, apply writes identity,
        // re-patch reactivates. Highlight/park win over applied.
        ShowEngine e = cueLayerEngine();
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.7));
        CHECK(e.setProgrammerAttribute(22, "PAN", 0.3));
        CHECK(e.alignFanCapture("PAN", {{21}, {22}}));
        CHECK(e.alignFanOp("align-first", 0, 0, 1));
        CHECK(e.unpatchFixture(22).ok);
        AlignFanState st = e.alignFanState();
        CHECK(st.inactive == 1 && st.activeCount == 1 && st.canApply);
        CHECK(e.alignFanApply());
        CHECK(e.programmerValue(22, "PAN").value_or(-1) == 0.7);
        CHECK(e.patchFixture({22, "Spot B", "generic-spot", "standard",
                              2, 12}).ok);
        render(e);
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(22, "PAN", sv));
        CHECK(sv.programmerPresent && sv.programmerValue == 0.7);
        CHECK(sv.alignFanPresent && sv.alignFanIndex == 1);
        CHECK(e.alignFanState().inactive == 0);
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.3));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.3));
        CHECK(e.alignFanCapture("DIMMER", {{1}, {11}}));
        CHECK(e.alignFanOp("fan", 0.9, 0.0, 1));
        CHECK(e.setHighlight("highlight", {1}, -1, 0.5, 0.15));
        CHECK(e.parkAttribute(11, "DIMMER", 0.11, "manual"));
        CHECK(e.alignFanApply());
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.5));    // highlight
        CHECK(closeByte(e.requestedChannel(1, 101), 0.11));  // park
        e.clearHighlight();
        e.clearPark();
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.9));  // programmer
    }
    {
        // C API align/fan surface (append-only tails).
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[32768];
        double out = -1;
        CHECK(lumen_engine_align_fan_captured(h) == 0);
        CHECK(lumen_engine_align_fan_op(h, "fan", 0.5, 0.4, 1) == 0);
        CHECK(lumen_engine_set_programmer(h, 1, "DIMMER", 0.2) == 1);
        CHECK(lumen_engine_set_programmer(h, 2, "DIMMER", 0.4) == 1);
        CHECK(lumen_engine_set_programmer(h, 3, "DIMMER", 0.9) == 1);
        CHECK(lumen_engine_align_fan_capture(h, "DIMMER", "1,1", "") == 0);
        CHECK(lumen_engine_align_fan_capture(h, "DIMMER", "1,2,3",
                                             "0:0,0.5:0.5") == 0);
        CHECK(lumen_engine_align_fan_capture(h, "DIMMER", "1,2,3,",
                                             "") == 0);
        CHECK(lumen_engine_align_fan_captured(h) == 0);
        CHECK(lumen_engine_align_fan_capture(
                  h, "DIMMER", "1,2,3", "0:0,0.5:0.5,1:1") == 1);
        CHECK(lumen_engine_align_fan_captured(h) == 1);
        CHECK(lumen_engine_align_fan_count(h) == 3);
        CHECK(lumen_engine_align_fan_preview_value(h, 1, &out) == 0);
        CHECK(lumen_engine_align_fan_preview_value(h, 99, &out) == -1);
        CHECK(lumen_engine_align_fan_op(h, "fan-x", 0.65, 0.8, 1) == 1);
        CHECK(lumen_engine_align_fan_changed_count(h) == 3);
        CHECK(lumen_engine_align_fan_stale_count(h) == 0);
        CHECK(lumen_engine_align_fan_preview_value(h, 1, &out) == 1 &&
              std::abs(out - 0.25) < 1e-9);
        CHECK(lumen_engine_align_fan_state_json(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"op\":\"fan-x\"") !=
              std::string::npos);
        LumenSlotValue row{};
        CHECK(lumen_engine_fixture_attribute_value(h, 1, "DIMMER", &row) ==
              1);
        CHECK(row.align_fan_present == 1 && row.align_fan_index == 0 &&
              std::abs(row.align_fan_preview_value - 0.25) < 1e-9 &&
              row.align_fan_changed == 1 && row.align_fan_stale == 0);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.align_fan > 0);
        // Stale via C API programmer tweak blocks apply.
        CHECK(lumen_engine_set_programmer(h, 2, "DIMMER", 0.45) == 1);
        CHECK(lumen_engine_align_fan_stale_count(h) == 1);
        CHECK(lumen_engine_align_fan_apply(h) == 0);
        CHECK(lumen_engine_align_fan_op(h, "fan-x", 0.65, 0.8, 1) == 1);
        CHECK(lumen_engine_align_fan_apply(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 1, "DIMMER", &out) == 1 &&
              std::abs(out - 0.25) < 1e-9);
        CHECK(lumen_engine_align_fan_undo(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 1, "DIMMER", &out) == 1 &&
              std::abs(out - 0.2) < 1e-9);
        CHECK(lumen_engine_align_fan_redo(h) == 1);
        CHECK(lumen_engine_align_fan_op(h, "phase-x", 0.25, 1.0, 1) == 1);
        CHECK(lumen_engine_align_fan_apply(h) == 0);  // phase refused
        CHECK(lumen_engine_align_fan_clear_preview(h) == 1);
        CHECK(lumen_engine_align_fan_discard(h) == 1);
        CHECK(lumen_engine_align_fan_captured(h) == 0);
        CHECK(lumen_engine_align_fan_capture(nullptr, "DIMMER", "1",
                                             "") == 0);
        CHECK(lumen_engine_align_fan_state_json(nullptr, buf,
                                                sizeof buf) == -1);
        lumen_engine_destroy(h);
    }

    {
        // Home/default session adopted by ShowEngine: editable
        // registry, identity selection/scope preview over real slots
        // from the live programmer, atomic pri-40 apply of changed
        // rows only, stale guard, undo/redo, defaults persisted.
        ShowEngine e = cueLayerEngine();
        CHECK(e.homeDefaults().size() == 20);
        CHECK(e.homeDefaultValue("PAN").value_or(-1) == 0.5);
        CHECK(!e.homeCaptured());
        CHECK(!e.homeApply());
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.8));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.0));
        CHECK(e.setProgrammerAttribute(11, "RED", 0.9));
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.5));
        CHECK(e.setProgrammerAttribute(21, "TILT", 0.72));
        CHECK(e.setProgrammerAttribute(22, "DIMMER", 0.33));  // outside
        // Atomic capture refusals leave no session.
        CHECK(!e.homeCapture({}, "all"));
        CHECK(!e.homeCapture({1, 1}, "all"));
        CHECK(!e.homeCapture({0}, "all"));
        CHECK(!e.homeCapture({999}, "all"));
        CHECK(!e.homeCapture({1}, "bogus"));
        CHECK(!e.homeCapture({1}, "position"));  // no real rows
        CHECK(!e.homeCaptured());
        render(e);
        const auto beforeByte = e.requestedChannel(1, 1);
        const auto homeVersion0 = e.versions().home;
        CHECK(e.homeCapture({1, 11, 21}, "all"));
        CHECK(e.homeCaptured() && e.versions().home > homeVersion0);
        HomeState hs = e.homeState();
        CHECK(hs.entries.size() == 15 && hs.activeCount == 15 &&
              hs.inactive == 0 && hs.hasPreview && hs.canApply);
        CHECK(hs.changedCount == 13 && hs.alreadyCount == 2 &&
              hs.missingCount == 10 && hs.noHomeCount == 0 &&
              hs.staleCount == 0);
        CHECK(hs.entries[0].index == 0 &&
              hs.entries[0].role == "home" && hs.entries[0].changed);
        render(e);
        CHECK(e.requestedChannel(1, 1) == beforeByte);  // preview != output
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.8);
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(1, "DIMMER", sv));
        CHECK(sv.homePresent && sv.homeIndex == 0 && sv.homeBasePresent &&
              sv.homeBaseValue == 0.8 && sv.homePreviewPresent &&
              sv.homePreviewValue == 0.0 && sv.homeChanged &&
              !sv.homeStale && sv.homeRole == 1);
        CHECK(e.diagnostics().homeCaptured &&
              e.diagnostics().homeChangedCount == 13 &&
              e.diagnostics().homeDefaultsCount == 20 &&
              e.diagnostics().homeCanApply);
        CHECK(e.diagnosticsJson().find("\"home\"") != std::string::npos);
        CHECK(e.liveStateJson().find("\"home\"") != std::string::npos);
        CHECK(e.homeStateJson().find("\"priority\":40") !=
              std::string::npos);
        CHECK(e.homeStateJson().find("\"defaultsPersisted\":true") !=
              std::string::npos);
        CHECK(e.homePreviewValue(21, "SHUTTER").value_or(-1) == 1.0);
        CHECK(!e.homePreviewValue(21, "NOPE").has_value());
        // Save refused with an unapplied changed preview.
        const auto homePath = std::filesystem::temp_directory_path() /
            "lumen_home_show.lumen";
        CHECK(!e.saveShowFile(homePath.string()).ok);
        // Stale on an already-home (no-op) row blocks apply atomically.
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.51));
        hs = e.homeState();
        CHECK(hs.staleCount == 1 && !hs.canApply);
        CHECK(e.fixtureAttributeValue(21, "PAN", sv) && sv.homeStale);
        CHECK(!e.homeApply());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.8);
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.5));
        CHECK(e.homeState().staleCount == 0);
        // Registry edit invalidates preview; undo restores it, redo
        // re-invalidates; recompute previews the new default.
        CHECK(!e.homeSetDefault("DIMMER", 1.5));
        CHECK(!e.homeSetDefault("bad attr!", 0.5));
        CHECK(e.homeSetDefault("DIMMER", 0.1));
        CHECK(!e.homeState().hasPreview &&
              e.homeState().changedCount == 0 && !e.homeApply());
        CHECK(e.homeUndo());
        CHECK(e.homeState().hasPreview &&
              e.homeDefaultValue("DIMMER").value_or(-1) == 0.0);
        CHECK(e.homeRedo());
        CHECK(!e.homeState().hasPreview);
        CHECK(e.homePreview("all"));
        CHECK(e.homePreviewValue(1, "DIMMER").value_or(-1) == 0.1);
        CHECK(e.homeResetDefaults());
        CHECK(!e.homeState().hasPreview);
        CHECK(e.homePreview("all"));
        // Apply: changed rows only, missing-live created, outside kept.
        CHECK(e.homeApply());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.0);
        CHECK(e.programmerValue(11, "RED").value_or(-1) == 0.0);
        CHECK(e.programmerValue(11, "GREEN").value_or(-1) == 0.0);
        CHECK(e.programmerValue(21, "SHUTTER").value_or(-1) == 1.0);
        CHECK(e.programmerValue(21, "TILT").value_or(-1) == 0.5);
        CHECK(e.programmerValue(22, "DIMMER").value_or(-1) == 0.33);
        hs = e.homeState();
        CHECK(hs.changedCount == 0 && hs.staleCount == 0 && !hs.canApply);
        CHECK(e.homeApply());  // clean no-op
        CHECK(e.saveShowFile(homePath.string()).ok);
        std::error_code homeEc;
        std::filesystem::remove(homePath, homeEc);
        // Undo apply restores presence exactly; redo reapplies.
        CHECK(e.homeUndo());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.8);
        CHECK(!e.programmerValue(11, "GREEN").has_value());
        CHECK(!e.programmerValue(21, "SHUTTER").has_value());
        CHECK(e.homeState().changedCount == 13);
        CHECK(e.homeRedo());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.0);
        // Guarded apply-undo: tweak after apply refuses, history kept.
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.7));
        CHECK(!e.homeUndo());
        CHECK(e.programmerValue(1, "DIMMER").value_or(-1) == 0.7);
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.0));
        CHECK(e.homeUndo());
        CHECK(e.homeRedo());
        // Scope recompute narrows rows to real slots in scope.
        CHECK(e.homePreview("position"));
        CHECK(e.homeState().entries.size() == 2);
        CHECK(e.homePreview("color"));
        CHECK(e.homeState().entries.size() == 7);
        // No-home rows named, never written.
        CHECK(e.homeRemoveDefault("RED"));
        CHECK(!e.homeRemoveDefault("RED"));
        CHECK(e.homePreview("color"));
        hs = e.homeState();
        CHECK(hs.noHomeCount == 2);
        CHECK(e.setProgrammerAttribute(11, "RED", 0.44));
        CHECK(e.homePreview("color"));  // refresh base after tweak
        CHECK(e.homeApply());
        CHECK(e.programmerValue(11, "RED").value_or(-1) == 0.44);
        CHECK(e.homeResetDefaults());
        // Clear/discard/undo, copy carries, load clears + resets.
        CHECK(e.homePreview("all"));
        CHECK(e.homeClearPreview());
        CHECK(e.homeCaptured() && !e.homeState().hasPreview);
        CHECK(!e.homeClearPreview());
        CHECK(e.homeDiscard());
        CHECK(!e.homeCaptured());
        CHECK(e.homeUndo());
        CHECK(e.homeCaptured());
        ShowEngine copy = e;
        CHECK(copy.homeCaptured() &&
              copy.homeDefaults().size() == 20);
        CHECK(e.homeSetDefault("DIMMER", 0.2));
        e.loadProject(baseProject());
        CHECK(!e.homeCaptured() && !e.homeState().canUndo);
        CHECK(e.homeDefaultValue("DIMMER").value_or(-1) == 0.0);
    }
    {
        // Home defaults persistence: SHOWEXEC marker + lines, old
        // codec resets to desk, malformed atomic, empty registry.
        ShowEngine e = cueLayerEngine();
        CHECK(e.homeSetDefault("DIMMER", 0.25));
        CHECK(e.homeRemoveDefault("PAN"));
        CHECK(e.homeCapture({1}, "all"));
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("homedefaults 1\n") != std::string::npos);
        CHECK(codec.find("homedefault DIMMER 0.25\n") !=
              std::string::npos);
        CHECK(e.homeResetDefaults());
        CHECK(e.executorStateDeserialize(codec).ok);
        CHECK(!e.homeCaptured());  // session never persisted
        CHECK(e.homeDefaultValue("DIMMER").value_or(-1) == 0.25);
        CHECK(!e.homeDefaultValue("PAN").has_value());
        CHECK(e.homeDefaults().size() == 19);
        // Old codec: strip homedefault lines -> desk defaults.
        std::string legacy;
        std::istringstream lines(codec);
        std::string line;
        while (std::getline(lines, line))
            if (line.rfind("homedefault", 0) != 0) legacy += line + "\n";
        CHECK(e.executorStateDeserialize(legacy).ok);
        CHECK(e.homeDefaults().size() == 20);
        CHECK(e.homeDefaultValue("PAN").value_or(-1) == 0.5);
        // Malformed/duplicated/no-marker: atomic refusal, registry kept.
        CHECK(!e.executorStateDeserialize(
                  legacy + "homedefaults 1\nhomedefault DIMMER 0.5\n"
                           "homedefault DIMMER 0.6\n").ok);
        CHECK(!e.executorStateDeserialize(
                  legacy + "homedefaults 1\nhomedefault DIMMER 1.5\n").ok);
        CHECK(!e.executorStateDeserialize(
                  legacy + "homedefault DIMMER 0.5\n").ok);
        CHECK(!e.executorStateDeserialize(
                  legacy + "homedefaults 2\n").ok);
        CHECK(e.homeDefaults().size() == 20);
        CHECK(e.homeDefaultValue("DIMMER").value_or(-1) == 0.0);
        // Empty registry round-trips via the marker alone.
        std::vector<std::string> attrs;
        for (const auto& [attr, v] : e.homeDefaults()) attrs.push_back(attr);
        for (const std::string& attr : attrs)
            CHECK(e.homeRemoveDefault(attr));
        CHECK(e.homeDefaults().empty());
        const std::string emptyCodec = e.executorStateSerialize();
        CHECK(emptyCodec.find("homedefaults 1\n") != std::string::npos);
        CHECK(emptyCodec.find("homedefault ") == std::string::npos);
        CHECK(e.homeResetDefaults());
        CHECK(e.executorStateDeserialize(emptyCodec).ok);
        CHECK(e.homeDefaults().empty());
    }
    {
        // Home unpatch inactive + identity apply; highlight/park win.
        ShowEngine e = cueLayerEngine();
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.7));
        CHECK(e.setProgrammerAttribute(22, "PAN", 0.3));
        CHECK(e.setProgrammerAttribute(21, "TILT", 0.5));
        CHECK(e.setProgrammerAttribute(22, "TILT", 0.5));
        CHECK(e.homeCapture({21, 22}, "position"));
        CHECK(e.unpatchFixture(22).ok);
        HomeState hs = e.homeState();
        CHECK(hs.inactive == 2 && hs.activeCount == 2 && hs.canApply);
        CHECK(e.homeApply());
        CHECK(e.programmerValue(22, "PAN").value_or(-1) == 0.5);
        CHECK(e.patchFixture({22, "Spot B", "generic-spot", "standard",
                              2, 12}).ok);
        render(e);
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(22, "PAN", sv));
        CHECK(sv.programmerPresent && sv.programmerValue == 0.5);
        CHECK(sv.homePresent && sv.homeIndex == 1);
        CHECK(e.homeState().inactive == 0);
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.3));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.3));
        CHECK(e.homeCapture({1, 11}, "dimmer"));
        CHECK(e.homeState().entries.size() == 2);
        CHECK(e.setHighlight("highlight", {1}, -1, 0.5, 0.15));
        CHECK(e.parkAttribute(11, "DIMMER", 0.11, "manual"));
        CHECK(e.homeApply());
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.5));    // highlight
        CHECK(closeByte(e.requestedChannel(1, 101), 0.11));  // park
        e.clearHighlight();
        e.clearPark();
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.0));  // programmer
    }
    {
        // Clone session adopted by ShowEngine: source + ordered
        // targets, copy/mirror preview from live, target+source
        // stale guard, atomic pri-40 apply, undo/redo, not persisted.
        ShowEngine e = cueLayerEngine();
        CHECK(!e.cloneCaptured());
        CHECK(!e.cloneApply());
        CHECK(e.setProgrammerAttribute(21, "DIMMER", 0.8));
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.3));
        CHECK(e.setProgrammerAttribute(21, "TILT", 0.62));
        CHECK(e.setProgrammerAttribute(21, "RED", 0.9));
        CHECK(e.setProgrammerAttribute(21, "ZOOM", 0.35));
        CHECK(e.setProgrammerAttribute(22, "DIMMER", 0.8));
        CHECK(e.setProgrammerAttribute(22, "PAN", 0.5));
        CHECK(e.setProgrammerAttribute(22, "TILT", 0.62));
        CHECK(e.setProgrammerAttribute(22, "RED", 0.1));
        CHECK(e.setProgrammerAttribute(22, "BLUE", 0.75));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.2));
        CHECK(e.setProgrammerAttribute(11, "RED", 0.9));
        CHECK(e.setProgrammerAttribute(11, "GREEN", 0.4));
        CHECK(!e.cloneCapture(0, {22}, "all", "copy"));
        CHECK(!e.cloneCapture(21, {}, "all", "copy"));
        CHECK(!e.cloneCapture(21, {22, 22}, "all", "copy"));
        CHECK(!e.cloneCapture(21, {999}, "all", "copy"));
        CHECK(!e.cloneCapture(999, {22}, "all", "copy"));
        CHECK(!e.cloneCapture(21, {22}, "bogus", "copy"));
        CHECK(!e.cloneCapture(21, {22}, "all", "bogus"));
        CHECK(!e.cloneCapture(21, {1}, "position", "copy"));  // no rows
        CHECK(!e.cloneCaptured());
        const auto cloneVersion0 = e.versions().clone;
        CHECK(e.cloneCapture(21, {21, 22, 11}, "all", "mirror"));
        CHECK(e.cloneCaptured() && e.versions().clone > cloneVersion0);
        CloneState cs = e.cloneState();
        CHECK(cs.entries.size() == 23 && cs.activeCount == 23 &&
              cs.inactive == 0 && cs.hasPreview && cs.canApply);
        CHECK(cs.changedCount == 5 && cs.alreadyCount == 2 &&
              cs.missingCount == 1 && cs.noSourceCount == 7 &&
              cs.selfCount == 9 && cs.staleCount == 0);
        CHECK(e.clonePreviewValue(22, "PAN").value_or(-1) == 0.7);
        CHECK(std::abs(e.clonePreviewValue(22, "TILT").value_or(-1) -
                       0.38) < 1e-9);
        CHECK(e.clonePreviewValue(22, "DIMMER").value_or(-1) == 0.8);
        CHECK(!e.clonePreviewValue(22, "BLUE").has_value());
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(22, "PAN", sv));
        CHECK(sv.clonePresent && sv.cloneIndex == 1 &&
              sv.cloneBasePresent && sv.cloneBaseValue == 0.5 &&
              sv.cloneSourceBasePresent &&
              sv.cloneSourceBaseValue == 0.3 &&
              sv.clonePreviewPresent && sv.clonePreviewValue == 0.7 &&
              sv.cloneChanged && !sv.cloneStale && sv.cloneRole == 1);
        CHECK(e.diagnostics().cloneCaptured &&
              e.diagnostics().cloneChangedCount == 5 &&
              e.diagnostics().cloneCanApply);
        CHECK(e.diagnosticsJson().find("\"clone\"") != std::string::npos);
        CHECK(e.liveStateJson().find("\"clone\"") != std::string::npos);
        CHECK(e.cloneStateJson().find("\"priority\":40") !=
              std::string::npos);
        CHECK(e.cloneStateJson().find("\"persisted\":false") !=
              std::string::npos);
        const auto clonePath = std::filesystem::temp_directory_path() /
            "lumen_clone_show.lumen";
        CHECK(!e.saveShowFile(clonePath.string()).ok);
        // Source tweak stales every PAN row (self included; the
        // wash target has no PAN slot, so 2 rows).
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.31));
        cs = e.cloneState();
        CHECK(cs.staleCount == 2 && !cs.canApply);
        CHECK(!e.cloneApply());
        CHECK(e.programmerValue(22, "PAN").value_or(-1) == 0.5);
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.3));
        CHECK(e.cloneState().staleCount == 0);
        // No-source attribute gaining a source value also stales.
        CHECK(e.setProgrammerAttribute(21, "BLUE", 0.2));
        CHECK(e.cloneState().staleCount == 3);
        CHECK(!e.cloneApply());
        CHECK(e.releaseProgrammerAttribute(21, "BLUE"));
        CHECK(e.cloneState().staleCount == 0);
        // Target tweak on an already row stales too.
        CHECK(e.setProgrammerAttribute(22, "DIMMER", 0.81));
        CHECK(e.cloneState().staleCount == 1);
        CHECK(e.fixtureAttributeValue(22, "DIMMER", sv) && sv.cloneStale);
        CHECK(e.setProgrammerAttribute(22, "DIMMER", 0.8));
        // Copy vs mirror preview; scope narrows to real rows.
        CHECK(e.clonePreview("all", "copy"));
        CHECK(e.clonePreviewValue(22, "PAN").value_or(-1) == 0.3);
        CHECK(e.clonePreview("position", "mirror"));
        CHECK(e.cloneState().entries.size() == 4);
        CHECK(e.clonePreview("all", "mirror"));
        // Apply changed only; self/no-source/outside untouched.
        CHECK(e.cloneApply());
        CHECK(e.programmerValue(22, "PAN").value_or(-1) == 0.7);
        CHECK(std::abs(e.programmerValue(22, "TILT").value_or(-1) -
                       0.38) < 1e-9);
        CHECK(e.programmerValue(22, "RED").value_or(-1) == 0.9);
        CHECK(e.programmerValue(22, "ZOOM").value_or(-1) == 0.35);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.8);
        CHECK(e.programmerValue(21, "PAN").value_or(-1) == 0.3);
        CHECK(e.programmerValue(22, "BLUE").value_or(-1) == 0.75);
        CHECK(e.programmerValue(11, "GREEN").value_or(-1) == 0.4);
        cs = e.cloneState();
        CHECK(cs.changedCount == 0 && cs.staleCount == 0 && !cs.canApply);
        CHECK(e.cloneApply());
        CHECK(e.saveShowFile(clonePath.string()).ok);
        std::error_code cloneEc;
        std::filesystem::remove(clonePath, cloneEc);
        CHECK(e.cloneUndo());
        CHECK(e.programmerValue(22, "PAN").value_or(-1) == 0.5);
        CHECK(!e.programmerValue(22, "ZOOM").has_value());
        CHECK(e.cloneState().changedCount == 5);
        CHECK(e.cloneRedo());
        CHECK(e.programmerValue(22, "PAN").value_or(-1) == 0.7);
        CHECK(e.setProgrammerAttribute(22, "PAN", 0.71));
        CHECK(!e.cloneUndo());
        CHECK(e.setProgrammerAttribute(22, "PAN", 0.7));
        CHECK(e.cloneUndo());
        CHECK(e.cloneRedo());
        CHECK(e.cloneClearPreview());
        CHECK(e.cloneCaptured() && !e.cloneState().hasPreview);
        CHECK(e.cloneDiscard());
        CHECK(!e.cloneCaptured());
        CHECK(e.cloneUndo());
        CHECK(e.cloneCaptured());
        ShowEngine copy = e;
        CHECK(copy.cloneCaptured() &&
              copy.cloneState().entries.size() == 23);
        const std::string exported = e.executorStateSerialize();
        CHECK(exported.find("clone") == std::string::npos);
        CHECK(e.executorStateDeserialize(exported).ok);
        CHECK(!e.cloneCaptured() && !e.cloneState().canUndo);
        e.loadProject(baseProject());
        CHECK(!e.cloneCaptured());
    }
    {
        // Clone unpatch inactive + identity apply, re-patch revives.
        ShowEngine e = cueLayerEngine();
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.3));
        CHECK(e.setProgrammerAttribute(22, "PAN", 0.5));
        CHECK(e.cloneCapture(21, {22}, "position", "mirror"));
        CHECK(e.unpatchFixture(22).ok);
        CloneState cs = e.cloneState();
        CHECK(cs.inactive == 2 && cs.activeCount == 0 && cs.canApply);
        CHECK(e.cloneApply());
        CHECK(e.programmerValue(22, "PAN").value_or(-1) == 0.7);
        CHECK(e.patchFixture({22, "Spot B", "generic-spot", "standard",
                              2, 12}).ok);
        render(e);
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(22, "PAN", sv));
        CHECK(sv.programmerPresent && sv.programmerValue == 0.7);
        CHECK(sv.clonePresent && sv.cloneIndex == 0);
        CHECK(e.cloneState().inactive == 0);
    }
    {
        // C API home/clone surface (append-only tails).
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[65536];
        double out = -1;
        CHECK(lumen_engine_home_captured(h) == 0);
        CHECK(lumen_engine_home_default_value(h, "PAN", &out) == 1 &&
              out == 0.5);
        CHECK(lumen_engine_home_default_value(h, "NOPE", &out) == 0);
        CHECK(lumen_engine_set_programmer(h, 1, "DIMMER", 0.8) == 1);
        CHECK(lumen_engine_set_programmer(h, 11, "DIMMER", 0.6) == 1);
        CHECK(lumen_engine_home_capture(h, "1,1", "dimmer") == 0);
        CHECK(lumen_engine_home_capture(h, "1,11,", "dimmer") == 0);
        CHECK(lumen_engine_home_capture(h, "1,11", "dimmer") == 1);
        CHECK(lumen_engine_home_captured(h) == 1);
        CHECK(lumen_engine_home_count(h) == 2);
        CHECK(lumen_engine_home_changed_count(h) == 2);
        CHECK(lumen_engine_home_stale_count(h) == 0);
        CHECK(lumen_engine_home_preview_value(h, 1, "DIMMER", &out) == 1 &&
              out == 0.0);
        CHECK(lumen_engine_home_preview_value(h, 99, "DIMMER", &out) == -1);
        CHECK(lumen_engine_home_state_json(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"scope\":\"dimmer\"") !=
              std::string::npos);
        LumenSlotValue row{};
        CHECK(lumen_engine_fixture_attribute_value(h, 1, "DIMMER", &row) ==
              1);
        CHECK(row.home_present == 1 && row.home_index == 0 &&
              row.home_changed == 1 && row.home_stale == 0 &&
              row.home_role == 1);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.home > 0);
        CHECK(lumen_engine_set_programmer(h, 11, "DIMMER", 0.61) == 1);
        CHECK(lumen_engine_home_stale_count(h) == 1);
        CHECK(lumen_engine_home_apply(h) == 0);
        CHECK(lumen_engine_home_preview(h, "dimmer") == 1);
        CHECK(lumen_engine_home_apply(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 1, "DIMMER", &out) == 1 &&
              out == 0.0);
        CHECK(lumen_engine_home_undo(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 1, "DIMMER", &out) == 1 &&
              out == 0.8);
        CHECK(lumen_engine_home_redo(h) == 1);
        CHECK(lumen_engine_home_set_default(h, "DIMMER", 0.2) == 1);
        CHECK(lumen_engine_home_changed_count(h) == 0);  // invalidated
        CHECK(lumen_engine_home_preview(h, "dimmer") == 1);
        CHECK(lumen_engine_home_apply(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 1, "DIMMER", &out) == 1 &&
              std::abs(out - 0.2) < 1e-9);
        CHECK(lumen_engine_home_remove_default(h, "DIMMER") == 1);
        CHECK(lumen_engine_home_default_value(h, "DIMMER", &out) == 0);
        CHECK(lumen_engine_home_reset_defaults(h) == 1);
        CHECK(lumen_engine_home_default_value(h, "DIMMER", &out) == 1 &&
              out == 0.0);
        CHECK(lumen_engine_home_clear_preview(h) == 0);  // already invalid
        CHECK(lumen_engine_home_preview(h, "dimmer") == 1);
        CHECK(lumen_engine_home_clear_preview(h) == 1);
        CHECK(lumen_engine_home_discard(h) == 1);
        CHECK(lumen_engine_home_captured(h) == 0);
        CHECK(lumen_engine_home_capture(nullptr, "1", "all") == 0);
        CHECK(lumen_engine_home_state_json(nullptr, buf, sizeof buf) == -1);

        CHECK(lumen_engine_clone_captured(h) == 0);
        CHECK(lumen_engine_set_programmer(h, 21, "PAN", 0.3) == 1);
        CHECK(lumen_engine_set_programmer(h, 21, "DIMMER", 0.8) == 1);
        CHECK(lumen_engine_set_programmer(h, 22, "PAN", 0.5) == 1);
        CHECK(lumen_engine_clone_capture(h, 21, "22,22", "position",
                                         "mirror") == 0);
        CHECK(lumen_engine_clone_capture(h, 21, "21,22", "position",
                                         "mirror") == 1);
        CHECK(lumen_engine_clone_captured(h) == 1);
        CHECK(lumen_engine_clone_count(h) == 4);
        CHECK(lumen_engine_clone_changed_count(h) == 1);
        CHECK(lumen_engine_clone_preview_value(h, 22, "PAN", &out) == 1 &&
              out == 0.7);
        CHECK(lumen_engine_clone_preview_value(h, 22, "TILT", &out) == 0);
        CHECK(lumen_engine_clone_preview_value(h, 99, "PAN", &out) == -1);
        CHECK(lumen_engine_clone_state_json(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"mode\":\"mirror\"") !=
              std::string::npos);
        CHECK(lumen_engine_fixture_attribute_value(h, 22, "PAN", &row) ==
              1);
        CHECK(row.clone_present == 1 && row.clone_index == 1 &&
              row.clone_source_base_value == 0.3 &&
              row.clone_preview_value == 0.7 && row.clone_changed == 1 &&
              row.clone_stale == 0 && row.clone_role == 1);
        CHECK(lumen_engine_versions(h, &v) == 1 && v.clone > 0);
        CHECK(lumen_engine_set_programmer(h, 21, "PAN", 0.31) == 1);
        CHECK(lumen_engine_clone_stale_count(h) == 2);
        CHECK(lumen_engine_clone_apply(h) == 0);
        CHECK(lumen_engine_clone_preview(h, "position", "mirror") == 1);
        CHECK(lumen_engine_clone_apply(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 22, "PAN", &out) == 1 &&
              std::abs(out - 0.69) < 1e-9);
        CHECK(lumen_engine_clone_undo(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 22, "PAN", &out) == 1 &&
              out == 0.5);
        CHECK(lumen_engine_clone_redo(h) == 1);
        CHECK(lumen_engine_clone_clear_preview(h) == 1);
        CHECK(lumen_engine_clone_discard(h) == 1);
        CHECK(lumen_engine_clone_captured(h) == 0);
        CHECK(lumen_engine_clone_capture(nullptr, 21, "22", "all",
                                         "copy") == 0);
        CHECK(lumen_engine_clone_state_json(nullptr, buf, sizeof buf) ==
              -1);
        lumen_engine_destroy(h);
    }

    {
        // Progdata profile adopted by ShowEngine: engine-owned
        // registry/templates/stored values, template apply edits
        // STORED only, separate stored->live session pri 40.
        ShowEngine e = cueLayerEngine();
        CHECK(e.progdataProfile().name == "Default");
        CHECK(e.progdataProfile().registry.groups().empty());
        CHECK(!e.progdataCaptured());
        CHECK(!e.progdataCaptureStored());  // empty stored refused
        CHECK(!e.progdataApply());
        // Registry validation: ids, dedup/sort, caps, atomicity.
        CHECK(e.progdataAddGroup("wash", "Wash", {11, 11}));
        CHECK(!e.progdataAddGroup("wash", "Dup", {11}));
        CHECK(!e.progdataAddGroup("bad id!", "Bad", {11}));
        CHECK(!e.progdataAddGroup("zero", "Zero", {0}));
        CHECK(!e.progdataAddGroup("neg", "Neg", {-3}));
        CHECK(e.progdataAddGroup("spots", "Spots", {22, 21, 22}));
        CHECK(e.progdataProfile().registry.find_group("spots")
                  ->fixtures.size() == 2);
        CHECK(e.progdataAddSelection("odd", "Odd", {11, 21}));
        CHECK(e.progdataReplaceGroup("wash", "Wash+", {11, 1}));
        CHECK(!e.progdataReplaceGroup("missing", "X", {1}));
        CHECK(!e.progdataReplaceGroup("wash", "", {1}));
        CHECK(e.progdataProfile().registry.find_group("wash")->name ==
              "Wash+");
        // Template values: strict 0..255, uppercase normalization,
        // collision with different values refused atomically.
        CHECK(e.progdataAddTemplate(
            "warm", "Warm", {{"dimmer", 80}, {"red", 200}}));
        CHECK(!e.progdataAddTemplate("warm", "Dup", {{"dimmer", 1}}));
        CHECK(!e.progdataAddTemplate("hot", "Hot", {{"dimmer", 256}}));
        CHECK(!e.progdataAddTemplate("neg", "Neg", {{"dimmer", -1}}));
        CHECK(!e.progdataAddTemplate(
            "collide", "Collide", {{"dimmer", 1}, {"DIMMER", 2}}));
        CHECK(e.progdataAddTemplate(
            "merge", "Merge", {{"dimmer", 7}, {"DIMMER", 7}}));
        CHECK(e.progdataRemoveTemplate("merge"));
        const auto* warm = progdata::find_template(e.progdataProfile(),
                                                   "warm");
        CHECK(warm && warm->values.count("DIMMER") &&
              warm->values.at("DIMMER") == 80);
        // Template apply -> stored only, live programmer untouched.
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.25));
        CHECK(e.setProgrammerAttribute(11, "RED", 200.0 / 255.0));
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.5));
        CHECK(!e.progdataApplyTemplateToStored("missing", {11}));
        CHECK(!e.progdataApplyTemplateToStored("warm", {}));
        CHECK(!e.progdataApplyTemplateGroupToStored("warm", "missing"));
        CHECK(e.progdataApplyTemplateGroupToStored("warm", "wash"));
        CHECK(e.progdataProfile().programmer.size() == 4);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.25);
        CHECK(!e.programmerValue(1, "RED").has_value());
        CHECK(e.progdataSetStoredValue(21, "pan", 128));
        CHECK(e.progdataSetStoredValue(999, "DIMMER", 10));
        CHECK(e.progdataSetStoredValue(11, "GOBO", 180));
        CHECK(!e.progdataSetStoredValue(11, "DIMMER", 300));
        CHECK(!e.progdataSetStoredValue(0, "DIMMER", 1));
        CHECK(!e.progdataSetStoredValue(11, "bad attr!", 1));
        // Capture stored->live: roles apply/already/missing-live/
        // missing-slot (dimmer RED, wash GOBO, unpatched 999), inert.
        render(e);
        const auto beforeByte = e.requestedChannel(1, 101);
        const auto progdataVersion0 = e.versions().progdata;
        CHECK(e.progdataCaptureStored());
        CHECK(e.progdataCaptured() &&
              e.versions().progdata > progdataVersion0);
        ProgdataState ps = e.progdataState();
        CHECK(ps.entries.size() == 7 && ps.hasPreview && ps.canApply);
        CHECK(ps.changedCount == 3 && ps.alreadyCount == 1 &&
              ps.missingLiveCount == 1 && ps.missingSlotCount == 3 &&
              ps.staleCount == 0 && ps.inactive == 3);
        render(e);
        CHECK(e.requestedChannel(1, 101) == beforeByte);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.25);
        CHECK(std::abs(e.progdataPreviewValue(11, "DIMMER").value_or(-1) -
                       80.0 / 255.0) < 1e-12);
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(11, "DIMMER", sv));
        CHECK(sv.progdataPresent && sv.progdataStoredValue == 80 &&
              sv.progdataBasePresent && sv.progdataBaseValue == 0.25 &&
              sv.progdataChanged && !sv.progdataStale &&
              sv.progdataRole == 1);
        CHECK(e.diagnostics().progdataCaptured &&
              e.diagnostics().progdataChangedCount == 3 &&
              e.diagnostics().progdataStoredCount == 7 &&
              e.diagnostics().progdataCanApply);
        CHECK(e.diagnosticsJson().find("\"progdata\"") !=
              std::string::npos);
        CHECK(e.liveStateJson().find("\"progdata\"") !=
              std::string::npos);
        CHECK(e.progdataStateJson().find("\"priority\":40") !=
              std::string::npos);
        CHECK(e.progdataStateJson().find("\"missingSlot\":3") !=
              std::string::npos);
        // Save refused with unapplied writable preview.
        const auto progdataPath = std::filesystem::temp_directory_path() /
            "lumen_progdata_show.lumen";
        CHECK(!e.saveShowFile(progdataPath.string()).ok);
        // Stale on an already row blocks apply atomically.
        CHECK(e.setProgrammerAttribute(11, "RED", 0.5));
        ps = e.progdataState();
        CHECK(ps.staleCount == 1 && !ps.canApply);
        CHECK(!e.progdataApply());
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.25);
        CHECK(e.setProgrammerAttribute(11, "RED", 200.0 / 255.0));
        CHECK(e.progdataState().staleCount == 0);
        // Profile edit invalidates preview; profile undo restores
        // the profile (preview stays invalid), redo re-edits.
        CHECK(e.progdataSetStoredValue(11, "DIMMER", 90));
        CHECK(!e.progdataState().hasPreview && !e.progdataApply());
        CHECK(e.progdataUndo());
        CHECK(e.progdataProfile().programmer.at({11, "DIMMER"}) == 80);
        CHECK(!e.progdataState().hasPreview);
        CHECK(e.progdataRedo());
        CHECK(e.progdataProfile().programmer.at({11, "DIMMER"}) == 90);
        CHECK(e.progdataPreview());
        CHECK(std::abs(e.progdataPreviewValue(11, "DIMMER").value_or(-1) -
                       90.0 / 255.0) < 1e-12);
        // Apply: changed writable only, missing-slot never written,
        // stored profile untouched by the live transfer.
        CHECK(e.progdataApply());
        CHECK(std::abs(e.programmerValue(11, "DIMMER").value_or(-1) -
                       90.0 / 255.0) < 1e-12);
        CHECK(std::abs(e.programmerValue(1, "DIMMER").value_or(-1) -
                       80.0 / 255.0) < 1e-12);
        CHECK(std::abs(e.programmerValue(21, "PAN").value_or(-1) -
                       128.0 / 255.0) < 1e-12);
        CHECK(!e.programmerValue(11, "GOBO").has_value());
        CHECK(!e.programmerValue(999, "DIMMER").has_value());
        CHECK(e.progdataProfile().programmer.at({11, "DIMMER"}) == 90);
        ps = e.progdataState();
        CHECK(ps.changedCount == 0 && ps.staleCount == 0 &&
              !ps.canApply);
        CHECK(e.progdataApply());  // clean no-op
        // Already/missing-slot rows never block saving.
        CHECK(e.saveShowFile(progdataPath.string()).ok);
        std::error_code progdataEc;
        std::filesystem::remove(progdataPath, progdataEc);
        // Session undo restores presence exactly; redo reapplies.
        CHECK(e.progdataSessionUndo());
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.25);
        CHECK(!e.programmerValue(1, "RED").has_value());
        CHECK(e.progdataState().changedCount == 3);
        CHECK(e.progdataSessionRedo());
        CHECK(std::abs(e.programmerValue(11, "DIMMER").value_or(-1) -
                       90.0 / 255.0) < 1e-12);
        // Guarded session undo: tweak after apply refuses.
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.7));
        CHECK(!e.progdataSessionUndo());
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.7);
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 90.0 / 255.0));
        CHECK(e.progdataSessionUndo());
        CHECK(e.progdataSessionRedo());
        // Search view (core semantics) over engine registry.
        CHECK(e.progdataSearchGroups("wash", -1, -1, -1, 1, false));
        CHECK(e.progdataStateJson().find("\"shownGroups\":1") !=
              std::string::npos);
        CHECK(e.progdataSearchGroups("", 21, -1, -1, 0, false));
        CHECK(e.progdataStateJson().find("\"shownGroups\":1") !=
              std::string::npos);
        CHECK(!e.progdataSearchGroups("", -1, 5, 2, 1, false));
        CHECK(e.progdataSearchGroups("", -1, -1, -1, 1, false));
        // Export/import round-trip; bad import atomic; out-of-range
        // and normalization collision in codec refused.
        const std::string exported = e.progdataExportProfile();
        CHECK(exported.rfind("LUMEN-PROGDATA", 0) == 0);
        CHECK(e.progdataSetProfileName("Serata"));
        CHECK(e.progdataImportProfile(exported));
        CHECK(e.progdataProfile().name == "Default");
        CHECK(!e.progdataImportProfile("garbage"));
        CHECK(e.progdataProfile().registry.groups().size() == 2);
        progdata::Profile badProfile;
        badProfile.name = "Bad";
        progdata::register_template(
            badProfile, progdata::Preset{"t", "T", {{"dimmer", 300}}});
        CHECK(!e.progdataImportProfile(
            progdata::encode_profile(badProfile).data));
        progdata::Profile collideProfile;
        collideProfile.name = "Collide";
        progdata::register_template(
            collideProfile,
            progdata::Preset{"t", "T", {{"dimmer", 1}, {"DIMMER", 2}}});
        CHECK(!e.progdataImportProfile(
            progdata::encode_profile(collideProfile).data));
        CHECK(e.progdataProfile().registry.groups().size() == 2);
        // Clear/discard/copy/load semantics.
        CHECK(e.progdataPreview());
        CHECK(e.progdataClearPreview());
        CHECK(e.progdataCaptured() && !e.progdataState().hasPreview);
        CHECK(!e.progdataClearPreview());
        CHECK(e.progdataDiscard());
        CHECK(!e.progdataCaptured());
        CHECK(e.progdataSessionUndo());
        CHECK(e.progdataCaptured());
        ShowEngine copy = e;
        CHECK(copy.progdataCaptured() &&
              copy.progdataProfile().registry.groups().size() == 2);
        e.loadProject(baseProject());
        CHECK(!e.progdataCaptured() && !e.progdataState().canUndo);
        CHECK(e.progdataProfile().registry.groups().empty());
        CHECK(e.progdataProfile().name == "Default");
    }
    {
        // Progdata persistence: SHOWEXEC marker + hex codec, old
        // codec -> empty default, malformed atomic, empty profile.
        ShowEngine e = cueLayerEngine();
        CHECK(e.progdataAddGroup("wash", "Wash \xc3\xa8", {11}));
        CHECK(e.progdataAddTemplate("warm", "Warm", {{"dimmer", 80}}));
        CHECK(e.progdataApplyTemplateToStored("warm", {11}));
        CHECK(e.progdataCaptureStored());
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("progdata 1\n") != std::string::npos);
        CHECK(codec.find("progdata-profile ") != std::string::npos);
        CHECK(e.progdataClearStoredValues());
        CHECK(e.progdataRemoveGroup("wash"));
        CHECK(e.executorStateDeserialize(codec).ok);
        CHECK(!e.progdataCaptured());  // session never persisted
        CHECK(e.progdataProfile().registry.groups().size() == 1);
        CHECK(e.progdataProfile().programmer.at({11, "DIMMER"}) == 80);
        // Old codec: strip progdata lines -> empty default profile.
        std::string legacy;
        std::istringstream lines(codec);
        std::string line;
        while (std::getline(lines, line))
            if (line.rfind("progdata", 0) != 0) legacy += line + "\n";
        CHECK(e.executorStateDeserialize(legacy).ok);
        CHECK(e.progdataProfile().registry.groups().empty());
        CHECK(e.progdataProfile().name == "Default");
        // Malformed marker/hex/no-profile: atomic, profile kept.
        CHECK(e.progdataAddGroup("keep", "Keep", {11}));
        CHECK(!e.executorStateDeserialize(legacy + "progdata 2\n").ok);
        CHECK(!e.executorStateDeserialize(
                  legacy + "progdata 1\nprogdata-profile zz\n").ok);
        CHECK(!e.executorStateDeserialize(legacy + "progdata 1\n").ok);
        CHECK(!e.executorStateDeserialize(
                  legacy + "progdata-profile 00\n").ok);
        CHECK(e.progdataProfile().registry.groups().size() == 1);
        // Empty profile round-trips via marker + codec line.
        ShowEngine empty = cueLayerEngine();
        const std::string emptyCodec = empty.executorStateSerialize();
        CHECK(e.executorStateDeserialize(emptyCodec).ok);
        CHECK(e.progdataProfile().registry.groups().empty());
    }
    {
        // Progdata unpatch: slot loss stales preview; re-preview
        // rows become missing-slot and are never written identity.
        // Highlight/park still win above the pri-40 apply.
        ShowEngine e = cueLayerEngine();
        CHECK(e.progdataSetStoredValue(21, "PAN", 64));
        CHECK(e.progdataSetStoredValue(22, "PAN", 192));
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.5));
        CHECK(e.setProgrammerAttribute(22, "PAN", 0.5));
        CHECK(e.progdataCaptureStored());
        CHECK(e.progdataState().changedCount == 2);
        CHECK(e.unpatchFixture(22).ok);
        ProgdataState ps = e.progdataState();
        CHECK(ps.staleCount == 1 && !ps.canApply);
        CHECK(!e.progdataApply());
        CHECK(e.programmerValue(21, "PAN").value_or(-1) == 0.5);
        CHECK(e.progdataPreview());
        ps = e.progdataState();
        CHECK(ps.missingSlotCount == 1 && ps.changedCount == 1 &&
              ps.canApply);
        CHECK(e.progdataApply());
        CHECK(std::abs(e.programmerValue(21, "PAN").value_or(-1) -
                       64.0 / 255.0) < 1e-12);
        CHECK(e.programmerValue(22, "PAN").value_or(-1) == 0.5);
        CHECK(e.patchFixture({22, "Spot B", "generic-spot", "standard",
                              2, 12}).ok);
        CHECK(e.progdataState().staleCount == 1);  // slot back = stale
        CHECK(e.progdataPreview());
        CHECK(e.progdataApply());
        CHECK(std::abs(e.programmerValue(22, "PAN").value_or(-1) -
                       192.0 / 255.0) < 1e-12);
        CHECK(e.progdataSetStoredValue(1, "DIMMER", 0));
        CHECK(e.progdataSetStoredValue(11, "DIMMER", 0));
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.3));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.3));
        CHECK(e.progdataCaptureStored());
        CHECK(e.setHighlight("highlight", {1}, -1, 0.5, 0.15));
        CHECK(e.parkAttribute(11, "DIMMER", 0.11, "manual"));
        CHECK(e.progdataApply());
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.5));    // highlight
        CHECK(closeByte(e.requestedChannel(1, 101), 0.11));  // park
        e.clearHighlight();
        e.clearPark();
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.0));  // programmer
    }
    {
        // Progdata C API: registry/template/stored/session/undo.
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[262144];
        double out = 0.0;
        CHECK(lumen_engine_progdata_captured(h) == 0);
        CHECK(lumen_engine_progdata_capture_stored(h) == 0);
        CHECK(lumen_engine_progdata_add_group(h, "wash", "Wash",
                                              "11,12,13,14") == 1);
        CHECK(lumen_engine_progdata_add_group(h, "wash", "Dup", "11") ==
              0);
        CHECK(lumen_engine_progdata_add_group(h, "bad", "Bad", "11,x") ==
              0);
        CHECK(lumen_engine_progdata_add_selection(h, "odd", "Odd",
                                                  "11,13") == 1);
        CHECK(lumen_engine_progdata_add_template(
                  h, "warm", "Warm", "dimmer=80, red=200") == 1);
        CHECK(lumen_engine_progdata_add_template(
                  h, "hot", "Hot", "dimmer=256") == 0);
        CHECK(lumen_engine_progdata_add_template(
                  h, "collide", "C", "dimmer=1,DIMMER=2") == 0);
        CHECK(lumen_engine_progdata_apply_template_group_stored(
                  h, "warm", "wash") == 1);
        CHECK(lumen_engine_programmer_value(h, 11, "DIMMER", &out) == 0);
        CHECK(lumen_engine_set_programmer(h, 11, "DIMMER", 0.25) == 1);
        CHECK(lumen_engine_progdata_capture_stored(h) == 1);
        CHECK(lumen_engine_progdata_captured(h) == 1);
        CHECK(lumen_engine_progdata_count(h) == 8);
        CHECK(lumen_engine_progdata_changed_count(h) == 8);
        CHECK(lumen_engine_progdata_preview_value(h, 11, "DIMMER",
                                                  &out) == 1 &&
              std::abs(out - 80.0 / 255.0) < 1e-12);
        CHECK(lumen_engine_progdata_preview_value(h, 99, "DIMMER",
                                                  &out) == -1);
        CHECK(lumen_engine_progdata_state_json(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"engine\":true") !=
              std::string::npos);
        LumenSlotValue row{};
        CHECK(lumen_engine_fixture_attribute_value(h, 11, "DIMMER",
                                                   &row) == 1);
        CHECK(row.progdata_present == 1 &&
              row.progdata_stored_value == 80 &&
              row.progdata_changed == 1 && row.progdata_stale == 0 &&
              row.progdata_role == 1);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.progdata > 0);
        // Stale via C API programmer tweak blocks apply.
        CHECK(lumen_engine_set_programmer(h, 11, "DIMMER", 0.5) == 1);
        CHECK(lumen_engine_progdata_stale_count(h) == 1);
        CHECK(lumen_engine_progdata_apply(h) == 0);
        CHECK(lumen_engine_progdata_preview(h) == 1);
        CHECK(lumen_engine_progdata_apply(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 11, "DIMMER", &out) == 1 &&
              std::abs(out - 80.0 / 255.0) < 1e-12);
        CHECK(lumen_engine_progdata_session_undo(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 11, "DIMMER", &out) == 1 &&
              out == 0.5);
        CHECK(lumen_engine_progdata_session_redo(h) == 1);
        // Profile undo domain is separate from the session.
        CHECK(lumen_engine_progdata_set_stored_value(h, 11, "DIMMER",
                                                     90) == 1);
        CHECK(lumen_engine_progdata_changed_count(h) == 0);
        CHECK(lumen_engine_progdata_undo(h) == 1);
        CHECK(lumen_engine_progdata_redo(h) == 1);
        CHECK(lumen_engine_progdata_export_profile(h, buf,
                                                   sizeof buf) > 0);
        CHECK(std::string(buf).rfind("LUMEN-PROGDATA", 0) == 0);
        CHECK(lumen_engine_progdata_import_profile(h, "garbage") == 0);
        CHECK(lumen_engine_progdata_search_groups(h, "wash", -1, -1, -1,
                                                  1, 0) == 1);
        CHECK(lumen_engine_progdata_clear_preview(h) == 0);
        CHECK(lumen_engine_progdata_preview(h) == 1);
        CHECK(lumen_engine_progdata_clear_preview(h) == 1);
        CHECK(lumen_engine_progdata_discard(h) == 1);
        CHECK(lumen_engine_progdata_captured(h) == 0);
        CHECK(lumen_engine_progdata_add_group(nullptr, "x", "X", "1") ==
              0);
        CHECK(lumen_engine_progdata_state_json(nullptr, buf,
                                               sizeof buf) == -1);
        lumen_engine_destroy(h);
    }

    {
        // Attrdata profile adopted by ShowEngine: engine-owned
        // registries, preset/template/color apply edits STORED
        // only, separate stored->live session pri 40 with the
        // declared writable mapping (unsupported never written).
        ShowEngine e = cueLayerEngine();
        CHECK(e.attrdataProfile().name == "Default");
        CHECK(e.attrdataProfile().registry.size() == 0);
        CHECK(!e.attrdataCaptured());
        CHECK(!e.attrdataCapture({11}));  // empty registry refused
        CHECK(!e.attrdataApply());
        using namespace lumen::attrdata;
        CHECK(e.attrdataSetAttribute(
            Attribute{"dimmer", "Dimmer", "%", 75.0}));
        CHECK(e.attrdataSetAttribute(Attribute{
            "color", "Colore mix", "", Color{255, 96, 0, 0}}));
        CHECK(e.attrdataSetAttribute(Attribute{
            "beam", "Beam", "%",
            Beam{20.0, -10.0, 35.0, 50.0, 80.0, 100.0}}));
        CHECK(e.attrdataSetAttribute(Attribute{
            "depth", "Depth range", "mm", Depth{2000.0, 12000.0, 6000.0}}));
        CHECK(e.attrdataSetAttribute(
            Attribute{"strobe", "Strobe", "Hz", 0.0}));
        CHECK(e.attrdataSetAttribute(
            Attribute{"gobo", "Gobo", "idx", 3.0}));
        CHECK(!e.attrdataSetAttribute(
            Attribute{"bad id!", "Bad", "%", 1.0}));
        CHECK(!e.attrdataSetAttribute(
            Attribute{"badunit", "Bad", "a b", 1.0}));
        CHECK(!e.attrdataSetAttribute(Attribute{
            "baddepth", "Bad", "mm", Depth{100.0, 50.0, 75.0}}));
        CHECK(e.attrdataProfile().registry.size() == 6);
        // Named colors: add/dup/replace/apply-to-stored.
        CHECK(e.attrdataAddColor("Amber", Color{255, 96, 0, 0}));
        CHECK(!e.attrdataAddColor("Amber", Color{1, 2, 3, 0}));
        CHECK(e.attrdataAddColor("Blue", Color{0, 32, 255, 0}));
        CHECK(e.attrdataReplaceColor("Blue", Color{0, 32, 254, 0}));
        CHECK(!e.attrdataReplaceColor("Missing", Color{}));
        CHECK(!e.attrdataApplyColorToStored("Missing", "color"));
        CHECK(e.attrdataApplyColorToStored("Amber", "color"));
        CHECK(e.attrdataProfile().registry.find("color")->label ==
              "Colore mix");
        // Preset/template save-from-registry; apply edits stored.
        CHECK(e.attrdataSavePreset("stage", "Stage look",
                                   {"dimmer", "color"}));
        CHECK(!e.attrdataSavePreset("stage", "Dup", {"dimmer"}));
        CHECK(!e.attrdataSavePreset("bad", "Bad", {"dimmer", "missing"}));
        CHECK(!e.attrdataSavePreset("bad2", "Bad", {"dimmer", "dimmer"}));
        CHECK(e.attrdataSaveTemplate("quiet", "Quiet", {"dimmer"}));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.25));
        CHECK(e.setProgrammerAttribute(11, "RED", 1.0));
        CHECK(e.setProgrammerAttribute(21, "PAN", 0.5));
        CHECK(e.attrdataSetAttribute(
            Attribute{"dimmer", "Dimmer", "%", 90.0}));
        CHECK(!e.attrdataApplyPresetToStored("missing"));
        CHECK(e.attrdataApplyPresetToStored("stage"));
        CHECK(std::get<double>(
                  e.attrdataProfile().registry.find("dimmer")->value) ==
              75.0);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.25);
        // Capture stored->live over ordered selection {11,21}:
        // 14 rows/fixture (beam6 color4 depth dimmer gobo strobe).
        render(e);
        const auto beforeByte = e.requestedChannel(1, 101);
        const auto attrdataVersion0 = e.versions().attrdata;
        CHECK(!e.attrdataCapture({11, 11}));   // duplicate refused
        CHECK(!e.attrdataCapture({999}));      // unpatched refused
        CHECK(e.attrdataCapture({11, 21}));
        CHECK(e.attrdataCaptured() &&
              e.versions().attrdata > attrdataVersion0);
        AttrdataState as = e.attrdataState();
        CHECK(as.entries.size() == 28 && as.hasPreview && as.canApply);
        CHECK(as.changedCount == 13 && as.alreadyCount == 1 &&
              as.missingLiveCount == 11 && as.missingSlotCount == 8 &&
              as.unsupportedCount == 6 && as.staleCount == 0);
        render(e);
        CHECK(e.requestedChannel(1, 101) == beforeByte);  // inert
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.25);
        CHECK(std::abs(e.attrdataPreviewValue(11, "DIMMER").value_or(-1) -
                       0.75) < 1e-12);
        CHECK(std::abs(e.attrdataPreviewValue(21, "PAN").value_or(-1) -
                       0.6) < 1e-12);
        CHECK(std::abs(e.attrdataPreviewValue(21, "IRIS").value_or(-1) -
                       0.8) < 1e-12);  // writable, missing slot
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(11, "DIMMER", sv));
        CHECK(sv.attrdataPresent && sv.attrdataIndex == 0 &&
              sv.attrdataBasePresent && sv.attrdataBaseValue == 0.25 &&
              sv.attrdataPreviewPresent && sv.attrdataChanged &&
              !sv.attrdataStale && sv.attrdataRole == 1);
        CHECK(e.diagnostics().attrdataCaptured &&
              e.diagnostics().attrdataChangedCount == 13 &&
              e.diagnostics().attrdataUnsupportedCount == 6 &&
              e.diagnostics().attrdataCanApply);
        CHECK(e.diagnosticsJson().find("\"attrdata\"") !=
              std::string::npos);
        CHECK(e.liveStateJson().find("\"attrdata\"") !=
              std::string::npos);
        CHECK(e.attrdataStateJson().find("\"priority\":40") !=
              std::string::npos);
        CHECK(e.attrdataStateJson().find("\"unsupported\":6") !=
              std::string::npos);
        // Save refused with unapplied writable preview.
        const auto attrdataPath = std::filesystem::temp_directory_path() /
            "lumen_attrdata_show.lumen";
        CHECK(!e.saveShowFile(attrdataPath.string()).ok);
        // Stale on an already row blocks apply atomically.
        CHECK(e.setProgrammerAttribute(11, "RED", 0.5));
        as = e.attrdataState();
        CHECK(as.staleCount == 1 && !as.canApply);
        CHECK(!e.attrdataApply());
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.25);
        CHECK(e.setProgrammerAttribute(11, "RED", 1.0));
        CHECK(e.attrdataState().staleCount == 0);
        // Profile edit invalidates preview; profile undo restores
        // the profile (preview stays invalid), redo re-edits.
        CHECK(e.attrdataSetAttribute(
            Attribute{"dimmer", "Dimmer", "%", 80.0}));
        CHECK(!e.attrdataState().hasPreview && !e.attrdataApply());
        CHECK(e.attrdataUndo());
        CHECK(std::get<double>(
                  e.attrdataProfile().registry.find("dimmer")->value) ==
              75.0);
        CHECK(!e.attrdataState().hasPreview);
        CHECK(e.attrdataRedo());
        CHECK(e.attrdataPreview());
        CHECK(std::abs(e.attrdataPreviewValue(11, "DIMMER").value_or(-1) -
                       0.8) < 1e-12);
        // Apply: changed writable only; missing-slot/unsupported
        // never written identity; stored profile untouched.
        CHECK(e.attrdataApply());
        CHECK(std::abs(e.programmerValue(11, "DIMMER").value_or(-1) -
                       0.8) < 1e-12);
        CHECK(std::abs(e.programmerValue(21, "DIMMER").value_or(-1) -
                       0.8) < 1e-12);
        CHECK(std::abs(e.programmerValue(11, "GREEN").value_or(-1) -
                       96.0 / 255.0) < 1e-12);
        CHECK(e.programmerValue(11, "WHITE").value_or(-1) == 0.0);
        CHECK(std::abs(e.programmerValue(21, "PAN").value_or(-1) - 0.6) <
              1e-12);
        CHECK(std::abs(e.programmerValue(21, "TILT").value_or(-1) -
                       0.45) < 1e-12);
        CHECK(e.programmerValue(21, "SHUTTER").value_or(-1) == 1.0);
        CHECK(!e.programmerValue(11, "PAN").has_value());
        CHECK(!e.programmerValue(21, "WHITE").has_value());
        CHECK(!e.programmerValue(21, "IRIS").has_value());
        CHECK(!e.programmerValue(11, "STROBE").has_value());
        CHECK(std::get<double>(
                  e.attrdataProfile().registry.find("dimmer")->value) ==
              80.0);
        as = e.attrdataState();
        CHECK(as.changedCount == 0 && as.staleCount == 0 &&
              !as.canApply);
        CHECK(e.attrdataApply());  // clean no-op
        // Already/missing/unsupported rows never block saving.
        CHECK(e.saveShowFile(attrdataPath.string()).ok);
        std::error_code attrdataEc;
        std::filesystem::remove(attrdataPath, attrdataEc);
        // Session undo restores presence exactly; redo reapplies.
        CHECK(e.attrdataSessionUndo());
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.25);
        CHECK(!e.programmerValue(11, "GREEN").has_value());
        CHECK(e.attrdataState().changedCount == 13);
        CHECK(e.attrdataSessionRedo());
        CHECK(std::abs(e.programmerValue(11, "DIMMER").value_or(-1) -
                       0.8) < 1e-12);
        // Guarded session undo: tweak after apply refuses.
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.7));
        CHECK(!e.attrdataSessionUndo());
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.7);
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.8));
        CHECK(e.attrdataSessionUndo());
        CHECK(e.attrdataSessionRedo());
        // Search views (core semantics).
        CHECK(e.attrdataSearchAttributes("", 1, 1, false));
        CHECK(e.attrdataStateJson().find("\"shownAttributes\":1") !=
              std::string::npos);
        CHECK(e.attrdataSearchAttributes("", -1, 1, false));
        CHECK(e.attrdataSearchColors("amb", false));
        CHECK(e.attrdataStateJson().find("\"shownColors\":1") !=
              std::string::npos);
        CHECK(e.attrdataSearchColors("", false));
        CHECK(e.attrdataSearchPresets("stage", false));
        CHECK(e.attrdataStateJson().find("\"presetCount\":1") !=
              std::string::npos);
        CHECK(e.attrdataSearchPresets("", false));
        CHECK(!e.attrdataSearchAttributes("", 9, 1, false));
        // Export/import: core codec = name+registry only, colors
        // and catalogs kept; bad import atomic; engine-strict id
        // in codec refused.
        const std::string exported = e.attrdataExportProfile();
        CHECK(exported.rfind("LUMEN-ATTRDATA", 0) == 0);
        CHECK(e.attrdataSetProfileName("Serata"));
        CHECK(e.attrdataImportProfile(exported));
        CHECK(e.attrdataProfile().name == "Default");
        CHECK(e.attrdataProfile().colors.search().size() == 2);
        CHECK(e.attrdataProfile().presets.all().size() == 1);
        CHECK(!e.attrdataImportProfile("garbage"));
        CHECK(e.attrdataProfile().registry.size() == 6);
        std::string badEncoded;
        CHECK(encode_profile(
            Profile{"Bad", {Attribute{"bad id", "Bad", "%", 1.0}}},
            badEncoded));
        CHECK(!e.attrdataImportProfile(badEncoded));
        CHECK(e.attrdataProfile().registry.size() == 6);
        // Duplicate programmer identity (scalar red + color RED)
        // refuses capture atomically.
        CHECK(e.attrdataSetAttribute(
            Attribute{"red", "Red", "%", 50.0}));
        CHECK(!e.attrdataCapture({11}));
        CHECK(e.attrdataRemoveAttribute("red"));
        // Clear/discard/copy/load semantics.
        CHECK(e.attrdataPreview());
        CHECK(e.attrdataClearPreview());
        CHECK(e.attrdataCaptured() && !e.attrdataState().hasPreview);
        CHECK(!e.attrdataClearPreview());
        CHECK(e.attrdataDiscard());
        CHECK(!e.attrdataCaptured());
        CHECK(e.attrdataSessionUndo());
        CHECK(e.attrdataCaptured());
        ShowEngine copy = e;
        CHECK(copy.attrdataCaptured() &&
              copy.attrdataProfile().registry.size() == 6);
        e.loadProject(baseProject());
        CHECK(!e.attrdataCaptured() && !e.attrdataState().canUndo);
        CHECK(e.attrdataProfile().registry.size() == 0);
        CHECK(e.attrdataProfile().name == "Default");
    }
    {
        // Attrdata persistence: SHOWEXEC marker + hex snapshot,
        // old codec -> empty default, malformed atomic, empty
        // profile round-trips.
        ShowEngine e = cueLayerEngine();
        using namespace lumen::attrdata;
        CHECK(e.attrdataSetAttribute(
            Attribute{"dimmer", "Dimmer \xc3\xa8", "%", 80.0}));
        CHECK(e.attrdataAddColor("Amber", Color{255, 96, 0, 0}));
        CHECK(e.attrdataSavePreset("stage", "Stage", {"dimmer"}));
        CHECK(e.attrdataCapture({11}));
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("attrdata 1\n") != std::string::npos);
        CHECK(codec.find("attrdata-profile ") != std::string::npos);
        CHECK(e.attrdataClearAttributes());
        CHECK(e.attrdataRemoveColor("Amber"));
        CHECK(e.executorStateDeserialize(codec).ok);
        CHECK(!e.attrdataCaptured());  // session never persisted
        CHECK(e.attrdataProfile().registry.size() == 1);
        CHECK(e.attrdataProfile().colors.search().size() == 1);
        CHECK(e.attrdataProfile().presets.all().size() == 1);
        // Old codec: strip attrdata lines -> empty default.
        std::string legacy;
        std::istringstream lines(codec);
        std::string line;
        while (std::getline(lines, line))
            if (line.rfind("attrdata", 0) != 0) legacy += line + "\n";
        CHECK(e.executorStateDeserialize(legacy).ok);
        CHECK(e.attrdataProfile().registry.size() == 0);
        CHECK(e.attrdataProfile().name == "Default");
        // Malformed marker/hex/no-profile: atomic, profile kept.
        CHECK(e.attrdataSetAttribute(
            Attribute{"keep", "Keep", "%", 10.0}));
        CHECK(!e.executorStateDeserialize(legacy + "attrdata 2\n").ok);
        CHECK(!e.executorStateDeserialize(
                  legacy + "attrdata 1\nattrdata-profile zz\n").ok);
        CHECK(!e.executorStateDeserialize(legacy + "attrdata 1\n").ok);
        CHECK(!e.executorStateDeserialize(
                  legacy + "attrdata-profile 00\n").ok);
        CHECK(e.attrdataProfile().registry.size() == 1);
        // Empty profile round-trips via marker + snapshot line.
        ShowEngine empty = cueLayerEngine();
        const std::string emptyCodec = empty.executorStateSerialize();
        CHECK(e.executorStateDeserialize(emptyCodec).ok);
        CHECK(e.attrdataProfile().registry.size() == 0);
    }
    {
        // Attrdata unpatch: slot loss stales preview; re-preview
        // rows become missing-slot and are never written identity.
        // Highlight/park still win above the pri-40 apply.
        ShowEngine e = cueLayerEngine();
        using namespace lumen::attrdata;
        CHECK(e.attrdataSetAttribute(
            Attribute{"dimmer", "Dimmer", "%", 80.0}));
        CHECK(e.attrdataSetAttribute(Attribute{
            "color", "Color", "", Color{255, 0, 0, 0}}));
        CHECK(e.setProgrammerAttribute(21, "DIMMER", 0.5));
        CHECK(e.setProgrammerAttribute(22, "DIMMER", 0.5));
        CHECK(e.attrdataCapture({21, 22}));
        CHECK(e.unpatchFixture(22).ok);
        AttrdataState as = e.attrdataState();
        CHECK(as.staleCount == 4 && !as.canApply);
        CHECK(!e.attrdataApply());
        CHECK(e.programmerValue(21, "DIMMER").value_or(-1) == 0.5);
        CHECK(e.attrdataPreview());
        as = e.attrdataState();
        CHECK(as.missingSlotCount == 6 && as.canApply);
        CHECK(e.attrdataApply());
        CHECK(std::abs(e.programmerValue(21, "DIMMER").value_or(-1) -
                       0.8) < 1e-12);
        CHECK(e.programmerValue(22, "DIMMER").value_or(-1) == 0.5);
        CHECK(!e.programmerValue(22, "RED").has_value());
        CHECK(e.patchFixture({22, "Spot B", "generic-spot", "standard",
                              2, 12}).ok);
        CHECK(e.attrdataState().staleCount == 4);  // slots back
        CHECK(e.attrdataPreview());
        CHECK(e.attrdataApply());
        CHECK(std::abs(e.programmerValue(22, "DIMMER").value_or(-1) -
                       0.8) < 1e-12);
        CHECK(e.attrdataSetAttribute(
            Attribute{"dimmer", "Dimmer", "%", 0.0}));
        CHECK(e.setProgrammerAttribute(1, "DIMMER", 0.3));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.3));
        CHECK(e.attrdataCapture({1, 11}));
        CHECK(e.setHighlight("highlight", {1}, -1, 0.5, 0.15));
        CHECK(e.parkAttribute(11, "DIMMER", 0.11, "manual"));
        CHECK(e.attrdataApply());
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.5));    // highlight
        CHECK(closeByte(e.requestedChannel(1, 101), 0.11));  // park
        e.clearHighlight();
        e.clearPark();
        render(e);
        CHECK(closeByte(e.requestedChannel(1, 1), 0.0));  // programmer
    }
    {
        // Attrdata C API: registry/colors/preset/session/undo.
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[262144];
        double out = 0.0;
        CHECK(lumen_engine_attrdata_captured(h) == 0);
        CHECK(lumen_engine_attrdata_capture(h, "11") == 0);
        CHECK(lumen_engine_attrdata_set_attribute(
                  h, "dimmer", "Dimmer", "%", "scalar", "80") == 1);
        CHECK(lumen_engine_attrdata_set_attribute(
                  h, "color", "Color", "", "color", "255,96,0,0") == 1);
        CHECK(lumen_engine_attrdata_set_attribute(
                  h, "bad", "Bad", "", "color", "256,0,0,0") == 0);
        CHECK(lumen_engine_attrdata_set_attribute(
                  h, "bad", "Bad", "", "weird", "1") == 0);
        CHECK(lumen_engine_attrdata_add_color(h, "Amber", 255, 96, 0,
                                              0) == 1);
        CHECK(lumen_engine_attrdata_add_color(h, "Amber", 1, 2, 3,
                                              0) == 0);
        CHECK(lumen_engine_attrdata_save_preset(
                  h, "stage", "Stage", "dimmer,color") == 1);
        CHECK(lumen_engine_attrdata_set_attribute(
                  h, "dimmer", "Dimmer", "%", "scalar", "90") == 1);
        CHECK(lumen_engine_attrdata_apply_preset_stored(h, "stage") ==
              1);
        CHECK(lumen_engine_programmer_value(h, 11, "DIMMER", &out) == 0);
        CHECK(lumen_engine_set_programmer(h, 11, "DIMMER", 0.25) == 1);
        CHECK(lumen_engine_attrdata_capture(h, "11,21") == 1);
        CHECK(lumen_engine_attrdata_captured(h) == 1);
        CHECK(lumen_engine_attrdata_count(h) == 10);
        CHECK(lumen_engine_attrdata_changed_count(h) == 9);
        CHECK(lumen_engine_attrdata_preview_value(h, 11, "DIMMER",
                                                  &out) == 1 &&
              std::abs(out - 0.8) < 1e-12);
        CHECK(lumen_engine_attrdata_preview_value(h, 99, "DIMMER",
                                                  &out) == -1);
        CHECK(lumen_engine_attrdata_state_json(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"engine\":true") !=
              std::string::npos);
        LumenSlotValue row{};
        CHECK(lumen_engine_fixture_attribute_value(h, 11, "DIMMER",
                                                   &row) == 1);
        CHECK(row.attrdata_present == 1 && row.attrdata_index == 0 &&
              row.attrdata_changed == 1 && row.attrdata_stale == 0 &&
              row.attrdata_role == 1);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.attrdata > 0);
        // Stale via C API programmer tweak blocks apply.
        CHECK(lumen_engine_set_programmer(h, 11, "DIMMER", 0.5) == 1);
        CHECK(lumen_engine_attrdata_stale_count(h) == 1);
        CHECK(lumen_engine_attrdata_apply(h) == 0);
        CHECK(lumen_engine_attrdata_preview(h) == 1);
        CHECK(lumen_engine_attrdata_apply(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 11, "DIMMER", &out) == 1 &&
              std::abs(out - 0.8) < 1e-12);
        CHECK(lumen_engine_attrdata_session_undo(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 11, "DIMMER", &out) == 1 &&
              out == 0.5);
        CHECK(lumen_engine_attrdata_session_redo(h) == 1);
        // Profile undo domain is separate from the session.
        CHECK(lumen_engine_attrdata_set_attribute(
                  h, "dimmer", "Dimmer", "%", "scalar", "70") == 1);
        CHECK(lumen_engine_attrdata_changed_count(h) == 0);
        CHECK(lumen_engine_attrdata_undo(h) == 1);
        CHECK(lumen_engine_attrdata_redo(h) == 1);
        CHECK(lumen_engine_attrdata_export_profile(h, buf,
                                                   sizeof buf) > 0);
        CHECK(std::string(buf).rfind("LUMEN-ATTRDATA", 0) == 0);
        CHECK(lumen_engine_attrdata_import_profile(h, "garbage") == 0);
        CHECK(lumen_engine_attrdata_search_attributes(h, "dim", -1, 1,
                                                      0) == 1);
        CHECK(lumen_engine_attrdata_clear_preview(h) == 0);
        CHECK(lumen_engine_attrdata_preview(h) == 1);
        CHECK(lumen_engine_attrdata_clear_preview(h) == 1);
        CHECK(lumen_engine_attrdata_discard(h) == 1);
        CHECK(lumen_engine_attrdata_captured(h) == 0);
        CHECK(lumen_engine_attrdata_set_attribute(
                  nullptr, "x", "X", "%", "scalar", "1") == 0);
        CHECK(lumen_engine_attrdata_state_json(nullptr, buf,
                                               sizeof buf) == -1);
        lumen_engine_destroy(h);
    }

    {
        // Paldata profile adopted by ShowEngine: engine-owned
        // CP402 registry/templates/teach/saved searches, explicit
        // palette->live session pri 40 (declared sampling).
        ShowEngine e = cueLayerEngine();
        CHECK(e.paldataProfile().name == "Default");
        CHECK(e.paldataProfile().registry.size() == 0);
        CHECK(!e.paldataCaptured());
        CHECK(!e.paldataCapture({11}, "sunset", 0.0, 1.0, false));
        CHECK(!e.paldataApply());
        using namespace lumen::paldata;
        Palette sunset{"sunset", "Sunset", {"warm"},
                       {{0, 0xFF0000FFu}, {5000, 0x00FF00FFu},
                        {10000, 0x0000FFFFu}},
                       {Interpolation::Linear, ColorSpace::SRgb, false}};
        CHECK(e.paldataAddPalette(sunset));
        CHECK(!e.paldataAddPalette(sunset));  // duplicate id
        Palette bad = sunset;
        bad.id = "bad";
        bad.stops = {{0, 0xFF0000FFu}, {9000, 0x0000FFFFu}};
        CHECK(!e.paldataAddPalette(bad));  // stops must end at 10000
        CHECK(e.paldataInstantiatePreset("ocean", "ocean-blue"));
        CHECK(!e.paldataInstantiatePreset("ocean", "ocean-blue"));
        CHECK(!e.paldataInstantiatePreset("missing", "x"));
        CHECK(e.paldataSetFavorite("sunset", true));
        CHECK(e.paldataSetNote("sunset", "serale"));
        CHECK(e.paldataSetLocked("ocean-blue", true));
        Palette oceanEdit = *e.paldataProfile().registry.get("ocean-blue");
        oceanEdit.name = "Ocean edit";
        CHECK(!e.paldataReplacePalette(oceanEdit));  // locked
        CHECK(!e.paldataRemovePalette("ocean-blue"));  // locked
        CHECK(!e.paldataMovePalette("ocean-blue", 0));  // locked
        CHECK(!e.paldataRenamePalette("ocean-blue", "ocean2"));
        CHECK(e.paldataDuplicatePalette("ocean-blue", "ocean-copy"));
        CHECK(!e.paldataProfile().registry.get("ocean-copy")->locked);
        CHECK(e.paldataRenamePalette("ocean-copy", "ocean-2"));
        CHECK(e.paldataMovePalette("ocean-2", 0));
        CHECK(e.paldataProfile().registry.registry_order().front() ==
              "ocean-2");
        // Batch: locked counted, explicit unlock reaches locked.
        CHECK(e.paldataBatch({"sunset", "ocean-blue", "missing"},
                             "add-tag", "live", 0));
        PaldataState ps = e.paldataState();
        CHECK(ps.batch.valid && ps.batch.changed == 1 &&
              ps.batch.locked == 1 && ps.batch.missing == 1);
        CHECK(!e.paldataBatch({"sunset"}, "bogus-op", "", 0));
        CHECK(!e.paldataState().batch.valid);
        CHECK(e.paldataBatch({"ocean-blue"}, "lock", "", 0));
        CHECK(!e.paldataProfile().registry.get("ocean-blue")->locked);
        // Templates: prototype copied, name distinct from palette.
        CHECK(e.paldataAddTemplate("Base tramonto", "sunset"));
        CHECK(!e.paldataAddTemplate("Base tramonto", "sunset"));
        CHECK(e.paldataInstantiateTemplate("Base tramonto", "sunset-2"));
        CHECK(e.paldataRenameTemplate("Base tramonto", "Base sera"));
        CHECK(e.paldataRemoveTemplate("Base sera"));
        CHECK(!e.paldataRemoveTemplate("Base sera"));
        // Search view + saved searches (profile-persisted).
        CHECK(e.paldataSearch("sun", {}, 1, false, false, false));
        CHECK(e.paldataStateJson().find("\"shownPalettes\":2") !=
              std::string::npos);
        CHECK(e.paldataSaveSearch("calde"));
        CHECK(e.paldataSearch("", {}, 1, false, false, false));
        CHECK(e.paldataApplySavedSearch("calde"));
        CHECK(!e.paldataApplySavedSearch("missing"));
        CHECK(e.paldataDeleteSavedSearch("calde"));
        // AI propose/preview/apply/teach (stored profile only).
        CHECK(e.paldataPropose("warm", {"warm"}, 5, false, 0));
        CHECK(e.paldataState().proposal.valid);
        CHECK(e.paldataPreviewProposal("ai-warm"));
        CHECK(e.paldataApplyProposal("ai-warm"));
        CHECK(e.paldataProfile().registry.get("ai-warm").has_value());
        CHECK(e.paldataTeach(0));
        CHECK(e.paldataTeach(1));
        CHECK(e.paldataTeach(2));
        CHECK(!e.paldataTeach(3));
        CHECK(e.paldataState().profile.teach.accepted == 1 &&
              e.paldataState().profile.teach.rejected == 1 &&
              e.paldataState().profile.teach.edited == 1);
        CHECK(e.paldataReport(1));
        CHECK(e.paldataState().reportText.find("sunset") !=
              std::string::npos);
        CHECK(!e.paldataReport(9));
        // Export/import registry codec with policies.
        const std::string exported = e.paldataExportData();
        CHECK(exported.rfind("LUMEN-PALDATA/2", 0) == 0);
        CHECK(!e.paldataImportData(exported, 0));  // reject existing
        CHECK(e.paldataImportData(exported, 1));   // skip existing
        CHECK(e.paldataState().importResult.skipped >= 3);
        CHECK(!e.paldataImportData("garbage", 1));
        CHECK(!e.paldataImportData(exported, 9));
        // Session: ordered {11,21,1}, t = 0 / 0.5 / 1.
        CHECK(e.setProgrammerAttribute(11, "RED", 1.0));
        render(e);
        const auto beforeByte = e.requestedChannel(1, 102);
        const auto paldataVersion0 = e.versions().paldata;
        CHECK(!e.paldataCapture({11, 11}, "sunset", 0.0, 1.0, false));
        CHECK(!e.paldataCapture({999}, "sunset", 0.0, 1.0, false));
        CHECK(!e.paldataCapture({11}, "missing", 0.0, 1.0, false));
        CHECK(!e.paldataCapture({11}, "sunset", 0.6, 0.6, false));
        CHECK(!e.paldataCapture({11}, "sunset", -0.1, 1.0, false));
        CHECK(e.paldataCapture({11, 21, 1}, "sunset", 0.0, 1.0, false));
        CHECK(e.paldataCaptured() &&
              e.versions().paldata > paldataVersion0);
        ps = e.paldataState();
        CHECK(ps.entries.size() == 9 && ps.hasPreview && ps.canApply);
        CHECK(ps.changedCount == 5 && ps.alreadyCount == 1 &&
              ps.missingLiveCount == 5 && ps.missingSlotCount == 3 &&
              ps.staleCount == 0 && ps.activeCount == 6 &&
              ps.inactive == 3);
        render(e);
        CHECK(e.requestedChannel(1, 102) == beforeByte);  // inert
        CHECK(std::abs(e.paldataPreviewValue(21, "GREEN").value_or(-1) -
                       1.0) < 1e-12);
        CHECK(std::abs(e.paldataPreviewValue(1, "BLUE").value_or(-1) -
                       1.0) < 1e-12);  // missing-slot row preview
        SlotValue sv;
        CHECK(e.fixtureAttributeValue(21, "GREEN", sv));
        CHECK(sv.paldataPresent && sv.paldataIndex == 1 &&
              std::abs(sv.paldataPosition - 0.5) < 1e-12 &&
              sv.paldataChanged && !sv.paldataStale &&
              sv.paldataRole == 3);
        CHECK(e.diagnostics().paldataPaletteCount >= 3 &&
              e.diagnostics().paldataChangedCount == 5);
        CHECK(e.liveStateJson().find("\"paldata\":") !=
              std::string::npos);
        // Profile edit invalidates preview; re-preview recomputes.
        CHECK(e.paldataSetNote("sunset", "serale 2"));
        CHECK(!e.paldataState().hasPreview);
        CHECK(!e.paldataApply());
        CHECK(e.paldataPreview());
        CHECK(e.paldataApply());
        CHECK(e.programmerValue(11, "GREEN").value_or(-1) == 0.0);
        CHECK(e.programmerValue(21, "GREEN").value_or(-1) == 1.0);
        CHECK(!e.programmerValue(1, "BLUE").has_value());  // never
        CHECK(e.paldataState().changedCount == 0);
        CHECK(e.paldataApply());  // clean no-op
        // Stale guard: live tweak blocks apply atomically.
        CHECK(e.setProgrammerAttribute(21, "GREEN", 0.5));
        CHECK(e.paldataState().staleCount == 1);
        CHECK(!e.paldataApply());
        CHECK(e.programmerValue(21, "GREEN").value_or(-1) == 0.5);
        CHECK(e.paldataPreview());
        CHECK(e.paldataApply());
        CHECK(e.programmerValue(21, "GREEN").value_or(-1) == 1.0);
        // Session undo/redo guarded by programmer state.
        CHECK(e.paldataSessionUndo());
        CHECK(e.programmerValue(21, "GREEN").value_or(-1) == 0.5);
        CHECK(e.paldataSessionRedo());
        CHECK(e.programmerValue(21, "GREEN").value_or(-1) == 1.0);
        CHECK(e.setProgrammerAttribute(21, "GREEN", 0.25));
        CHECK(!e.paldataSessionUndo());  // guard: no clobber
        CHECK(e.programmerValue(21, "GREEN").value_or(-1) == 0.25);
        CHECK(e.setProgrammerAttribute(21, "GREEN", 1.0));
        // Profile undo domain is separate from the session.
        CHECK(e.paldataSetProfileName("Show palette"));
        CHECK(e.paldataUndo());
        CHECK(e.paldataProfile().name == "Default");
        CHECK(e.paldataRedo());
        CHECK(e.paldataProfile().name == "Show palette");
        CHECK(!e.paldataState().hasPreview);  // profile edit invalidated
        CHECK(e.paldataPreview());
        CHECK(e.paldataClearPreview());
        CHECK(e.paldataDiscard());
        CHECK(!e.paldataCaptured());
        CHECK(e.paldataSessionUndo());
        CHECK(e.paldataCaptured());
        ShowEngine copy = e;
        CHECK(copy.paldataCaptured() &&
              copy.paldataProfile().registry.size() ==
                  e.paldataProfile().registry.size());
        e.loadProject(baseProject());
        CHECK(!e.paldataCaptured() && !e.paldataState().canUndo);
        CHECK(e.paldataProfile().registry.size() == 0);
        CHECK(e.paldataProfile().name == "Default");
    }
    {
        // Paldata sampling declarations: step boundary, linear
        // light midpoint, cyclic wrap, alpha premultiply,
        // offset/spread/reverse, single fixture.
        ShowEngine e = cueLayerEngine();
        using namespace lumen::paldata;
        CHECK(e.paldataAddPalette(Palette{
            "step", "Step", {},
            {{0, 0xFF0000FFu}, {5000, 0x00FF00FFu},
             {10000, 0x0000FFFFu}},
            {Interpolation::Step, ColorSpace::SRgb, false}}));
        CHECK(e.paldataCapture({11, 21}, "step", 0.5, 0.0, false));
        CHECK(e.paldataPreviewValue(11, "GREEN").value_or(-1) == 1.0);
        CHECK(e.paldataCapture({11}, "step", 0.49, 0.0, false));
        CHECK(e.paldataPreviewValue(11, "RED").value_or(-1) == 1.0);
        CHECK(e.paldataAddPalette(Palette{
            "grey", "Grey", {},
            {{0, 0x000000FFu}, {10000, 0xFFFFFFFFu}},
            {Interpolation::Linear, ColorSpace::Linear, false}}));
        CHECK(e.paldataCapture({11}, "grey", 0.5, 0.0, false));
        // Linear-light midpoint encodes to ~188/255, not 128/255.
        CHECK(std::abs(e.paldataPreviewValue(11, "RED").value_or(-1) -
                       188.0 / 255.0) < 2.0 / 255.0);
        CHECK(e.paldataAddPalette(Palette{
            "cycle", "Cycle", {},
            {{0, 0xFF0000FFu}, {10000, 0x0000FFFFu}},
            {Interpolation::Linear, ColorSpace::SRgb, true}}));
        CHECK(e.paldataCapture({11, 21}, "cycle", 0.0, 1.0, false));
        CHECK(e.paldataPreviewValue(21, "RED").value_or(-1) == 1.0);
        CHECK(e.paldataPreviewValue(21, "BLUE").value_or(-1) == 0.0);
        CHECK(e.paldataAddPalette(Palette{
            "alpha", "Alpha", {},
            {{0, 0xFF000080u}, {10000, 0xFF000080u}},
            {Interpolation::Linear, ColorSpace::SRgb, false}}));
        CHECK(e.paldataCapture({11}, "alpha", 0.0, 1.0, false));
        CHECK(std::abs(e.paldataPreviewValue(11, "RED").value_or(-1) -
                       128.0 / 255.0) < 1e-12);
        CHECK(e.paldataCapture({11, 21}, "step", 0.0, 1.0, true));
        CHECK(e.paldataPreviewValue(11, "BLUE").value_or(-1) == 1.0);
        CHECK(e.paldataPreviewValue(21, "RED").value_or(-1) == 1.0);
        CHECK(e.paldataCapture({11, 21}, "step", 0.25, 0.5, false));
        CHECK(std::abs(e.paldataState().entries[0].position - 0.25) <
              1e-12);
        CHECK(std::abs(e.paldataState().entries[3].position - 0.75) <
              1e-12);
    }
    {
        // Paldata persistence: SHOWEXEC marker + hex snapshot,
        // old codec -> empty default, malformed atomic, empty
        // profile round-trips, save guard on changed preview.
        ShowEngine e = cueLayerEngine();
        using namespace lumen::paldata;
        CHECK(e.paldataSetProfileName("Palette \xc3\xa8"));
        CHECK(e.paldataAddPalette(Palette{
            "sunset", "Sunset", {"warm"},
            {{0, 0xFF0000FFu}, {10000, 0x0000FFFFu}},
            {Interpolation::Linear, ColorSpace::SRgb, false}}));
        CHECK(e.paldataAddTemplate("Base sera", "sunset"));
        CHECK(e.paldataSearch("sun", {"warm"}, 1, false, false, false));
        CHECK(e.paldataSaveSearch("calde"));
        CHECK(e.paldataTeach(0));
        CHECK(e.paldataCapture({11}, "sunset", 0.0, 1.0, false));
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("paldata 1\n") != std::string::npos);
        CHECK(codec.find("paldata-profile ") != std::string::npos);
        const auto showPath =
            std::filesystem::temp_directory_path() / "lumen-paldata.show";
        CHECK(!e.saveShowFile(showPath.string()).ok);  // changed
        CHECK(e.paldataApply());
        CHECK(e.saveShowFile(showPath.string()).ok);
        CHECK(e.paldataRemovePalette("sunset"));
        CHECK(e.executorStateDeserialize(codec).ok);
        CHECK(!e.paldataCaptured());  // session never persisted
        CHECK(e.paldataProfile().registry.size() == 1);
        CHECK(e.paldataProfile().templates.size() == 1);
        CHECK(e.paldataProfile().templates.templates()[0].name ==
              "Base sera");
        CHECK(e.paldataProfile().savedSearches.size() == 1);
        CHECK(e.paldataProfile().teach.accepted == 1);
        std::string legacy;
        std::istringstream lines(codec);
        std::string line;
        while (std::getline(lines, line))
            if (line.rfind("paldata", 0) != 0) legacy += line + "\n";
        CHECK(e.executorStateDeserialize(legacy).ok);
        CHECK(e.paldataProfile().registry.size() == 0);
        CHECK(e.paldataProfile().name == "Default");
        CHECK(e.paldataAddPalette(Palette{
            "keep", "Keep", {},
            {{0, 0xFF0000FFu}, {10000, 0x0000FFFFu}},
            {Interpolation::Linear, ColorSpace::SRgb, false}}));
        CHECK(!e.executorStateDeserialize(legacy + "paldata 2\n").ok);
        CHECK(!e.executorStateDeserialize(
                  legacy + "paldata 1\npaldata-profile zz\n").ok);
        CHECK(!e.executorStateDeserialize(legacy + "paldata 1\n").ok);
        CHECK(!e.executorStateDeserialize(
                  legacy + "paldata-profile 00\n").ok);
        CHECK(e.paldataProfile().registry.size() == 1);
        ShowEngine empty = cueLayerEngine();
        CHECK(e.executorStateDeserialize(
                  empty.executorStateSerialize()).ok);
        CHECK(e.paldataProfile().registry.size() == 0);
        std::filesystem::remove(showPath);
    }
    {
        // Paldata unpatch: slot loss stales preview; re-preview
        // rows become missing-slot, identity never written.
        // Park still wins above the pri-40 apply.
        ShowEngine e = cueLayerEngine();
        using namespace lumen::paldata;
        CHECK(e.paldataAddPalette(Palette{
            "sunset", "Sunset", {},
            {{0, 0xFF0000FFu}, {10000, 0x0000FFFFu}},
            {Interpolation::Linear, ColorSpace::SRgb, false}}));
        CHECK(e.paldataCapture({21, 22}, "sunset", 0.0, 1.0, false));
        CHECK(e.unpatchFixture(22).ok);
        PaldataState ps = e.paldataState();
        CHECK(ps.staleCount == 3 && !ps.canApply);
        CHECK(!e.paldataApply());
        CHECK(e.paldataPreview());
        ps = e.paldataState();
        CHECK(ps.missingSlotCount == 3 && ps.canApply);
        CHECK(e.paldataApply());
        CHECK(e.programmerValue(21, "BLUE").value_or(-1) == 0.0);
        CHECK(!e.programmerValue(22, "RED").has_value());
        CHECK(e.patchFixture({22, "Spot B", "generic-spot", "standard",
                              2, 12}).ok);
        CHECK(e.paldataState().staleCount == 3);  // slots back
        CHECK(e.paldataPreview());
        CHECK(e.parkAttribute(22, "BLUE", 0.11, "manual"));
        CHECK(e.paldataApply());
        render(e);
        // Spot B BLUE is universe 2 channel 12+8=20 (park wins).
        CHECK(closeByte(e.requestedChannel(2, 20), 0.11));
        e.clearPark();
        render(e);
        CHECK(closeByte(e.requestedChannel(2, 20), 1.0));
    }
    {
        // Paldata C API: registry/template/session/undo.
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[262144];
        double out = 0.0;
        CHECK(lumen_engine_paldata_captured(h) == 0);
        CHECK(lumen_engine_paldata_capture(h, "11", "sunset", 0.0, 1.0,
                                           0) == 0);
        CHECK(lumen_engine_paldata_add_palette(
                  h, "sunset", "Sunset", "warm",
                  "0:#FF0000,5000:#00FF00,10000:#0000FF", 0, 0, 0) ==
              1);
        CHECK(lumen_engine_paldata_add_palette(
                  h, "sunset", "Dup", "", "0:#FF0000,10000:#0000FF",
                  0, 0, 0) == 0);
        CHECK(lumen_engine_paldata_add_palette(
                  h, "bad", "Bad", "", "0:red,10000:#0000FF", 0, 0,
                  0) == 0);
        CHECK(lumen_engine_paldata_instantiate_preset(h, "ocean",
                                                      "ocean-blue") ==
              1);
        CHECK(lumen_engine_paldata_set_locked(h, "ocean-blue", 1) == 1);
        CHECK(lumen_engine_paldata_remove_palette(h, "ocean-blue") == 0);
        CHECK(lumen_engine_paldata_batch(h, "lock", "ocean-blue", "",
                                         0) == 1);
        CHECK(lumen_engine_paldata_add_template(h, "Base sera",
                                                "sunset") == 1);
        CHECK(lumen_engine_paldata_instantiate_template(
                  h, "Base sera", "sunset-2") == 1);
        CHECK(lumen_engine_set_programmer(h, 11, "RED", 1.0) == 1);
        CHECK(lumen_engine_paldata_capture(h, "11,21", "sunset", 0.0,
                                           1.0, 0) == 1);
        CHECK(lumen_engine_paldata_captured(h) == 1);
        CHECK(lumen_engine_paldata_count(h) == 6);
        CHECK(lumen_engine_paldata_changed_count(h) == 5);
        CHECK(lumen_engine_paldata_preview_value(h, 21, "BLUE", &out) ==
                  1 &&
              std::abs(out - 1.0) < 1e-12);
        CHECK(lumen_engine_paldata_preview_value(h, 99, "BLUE", &out) ==
              -1);
        CHECK(lumen_engine_paldata_state_json(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"engineOwned\":true") !=
              std::string::npos);
        LumenSlotValue row{};
        CHECK(lumen_engine_fixture_attribute_value(h, 21, "BLUE",
                                                   &row) == 1);
        CHECK(row.paldata_present == 1 && row.paldata_index == 1 &&
              row.paldata_changed == 1 && row.paldata_stale == 0 &&
              row.paldata_role == 3);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.paldata > 0);
        CHECK(lumen_engine_set_programmer(h, 21, "BLUE", 0.5) == 1);
        CHECK(lumen_engine_paldata_stale_count(h) == 1);
        CHECK(lumen_engine_paldata_apply(h) == 0);
        CHECK(lumen_engine_paldata_preview(h) == 1);
        CHECK(lumen_engine_paldata_apply(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 21, "BLUE", &out) == 1 &&
              std::abs(out - 1.0) < 1e-12);
        CHECK(lumen_engine_paldata_session_undo(h) == 1);
        CHECK(lumen_engine_programmer_value(h, 21, "BLUE", &out) == 1 &&
              out == 0.5);
        CHECK(lumen_engine_paldata_session_redo(h) == 1);
        CHECK(lumen_engine_paldata_set_profile_name(h, "Show") == 1);
        CHECK(lumen_engine_paldata_undo(h) == 1);
        CHECK(lumen_engine_paldata_redo(h) == 1);
        CHECK(lumen_engine_paldata_export_data(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).rfind("LUMEN-PALDATA", 0) == 0);
        CHECK(lumen_engine_paldata_import_data(h, "garbage", 1) == 0);
        CHECK(lumen_engine_paldata_search(h, "sun", "warm", 1, 0, 0,
                                          0) == 1);
        CHECK(lumen_engine_paldata_propose(h, "warm", "warm", 5, 0,
                                           0) == 1);
        CHECK(lumen_engine_paldata_preview_proposal(h, "ai-warm") == 1);
        CHECK(lumen_engine_paldata_apply_proposal(h, "ai-warm") == 1);
        CHECK(lumen_engine_paldata_teach(h, 0) == 1);
        CHECK(lumen_engine_paldata_report(h, 0) == 1);
        CHECK(lumen_engine_paldata_clear_preview(h) == 0);
        CHECK(lumen_engine_paldata_preview(h) == 1);
        CHECK(lumen_engine_paldata_clear_preview(h) == 1);
        CHECK(lumen_engine_paldata_discard(h) == 1);
        CHECK(lumen_engine_paldata_captured(h) == 0);
        CHECK(lumen_engine_paldata_add_palette(
                  nullptr, "x", "X", "", "0:#FF0000,10000:#0000FF",
                  0, 0, 0) == 0);
        CHECK(lumen_engine_paldata_state_json(nullptr, buf,
                                              sizeof buf) == -1);
        lumen_engine_destroy(h);
    }

    {
        // Macrodata profile adopted by ShowEngine: engine-owned
        // CP404 registry/templates/presets/teach/saved searches,
        // explicit profile->live session into the declared inert
        // macro-library layer. Macros are never executed and the
        // programmer/output are untouched by capture/apply.
        ShowEngine e = cueLayerEngine();
        CHECK(e.macrodataProfile().name == "Default");
        CHECK(e.macrodataProfile().registry.size() == 0);
        CHECK(e.macrodataLive().empty());
        CHECK(!e.macrodataCaptured());
        CHECK(!e.macrodataApply());
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.37));
        using namespace lumen::macrodata;
        Macro blackout;
        blackout.id = "blackout";
        blackout.name = "Blackout";
        blackout.description = "Demo safety macro (data only)";
        blackout.tags = {"safety"};
        blackout.enabled = true;
        blackout.favorite = true;
        blackout.triggers = {{"t1", "button", "go", true},
                             {"t2", "midi", "note36", true}};
        CHECK(e.macrodataAddMacro(blackout));
        CHECK(!e.macrodataAddMacro(blackout));  // duplicate id
        Macro bad = blackout;
        bad.id = "bad";
        bad.triggers = {{"t1", "button", "x", true},
                        {"t1", "key", "y", true}};
        CHECK(!e.macrodataAddMacro(bad));  // duplicate trigger id
        Macro house;
        house.id = "house-half";
        house.name = "House Half";
        house.tags = {"house"};
        house.enabled = false;
        house.triggers = {{"t1", "key", "h", true}};
        CHECK(e.macrodataAddMacro(house));
        CHECK(e.macrodataSetNote("house-half", "sala"));
        CHECK(e.macrodataSetLocked("house-half", true));
        Macro houseEdit = *e.macrodataProfile().registry.find("house-half");
        houseEdit.name = "House edit";
        CHECK(!e.macrodataReplaceMacro(houseEdit));  // locked
        CHECK(!e.macrodataRemoveMacro("house-half"));  // locked
        CHECK(!e.macrodataMoveMacro("house-half", 0));  // locked
        CHECK(!e.macrodataRenameMacro("house-half", "house2"));
        CHECK(!e.macrodataSetEnabled("house-half", true));  // locked
        CHECK(e.macrodataDuplicateMacro("house-half", "house-copy"));
        CHECK(!e.macrodataProfile().registry.find("house-copy")->locked);
        CHECK(e.macrodataRenameMacro("house-copy", "house-2"));
        CHECK(e.macrodataMoveMacro("house-2", 0));
        CHECK(e.macrodataProfile().registry.registry_order().front() ==
              "house-2");
        // Batch: locked counted, explicit lock op reaches locked.
        CHECK(e.macrodataBatch({"blackout", "house-half", "missing"},
                               "add-tag", "live", 0));
        MacrodataState ms = e.macrodataState();
        CHECK(ms.batch.valid && ms.batch.changed == 1 &&
              ms.batch.locked == 1 && ms.batch.missing == 1);
        CHECK(!e.macrodataBatch({"blackout"}, "bogus-op", "", 0));
        CHECK(!e.macrodataState().batch.valid);
        CHECK(e.macrodataBatch({"house-half"}, "lock", "", 0));
        CHECK(!e.macrodataProfile().registry.find("house-half")->locked);
        CHECK(e.macrodataSetLocked("house-half", true));
        // Templates + preset (profile data only).
        CHECK(e.macrodataAddTemplate("flash-template", "Flash",
                                     "blackout"));
        CHECK(!e.macrodataAddTemplate("flash-template", "Flash",
                                      "blackout"));
        CHECK(e.macrodataInstantiateTemplate("flash-template",
                                             "flash-copy"));
        CHECK(e.macrodataRenameTemplate("flash-template", "Flash base"));
        CHECK(e.macrodataRemoveTemplate("flash-template"));
        CHECK(!e.macrodataRemoveTemplate("flash-template"));
        CHECK(!e.macrodataApplyPreset("missing-preset", false));
        // Search view + saved searches (profile-persisted).
        CHECK(e.macrodataSearch("house-half", "", -1, 1, false, false,
                                false));
        CHECK(e.macrodataStateJson().find("\"shownMacros\":1") !=
              std::string::npos);
        CHECK(e.macrodataSaveSearch("sicurezza"));
        CHECK(e.macrodataSearch("", "", -1, 3, false, false, false));
        CHECK(e.macrodataApplySavedSearch("sicurezza"));
        CHECK(!e.macrodataApplySavedSearch("missing"));
        CHECK(e.macrodataDeleteSavedSearch("sicurezza"));
        CHECK(e.macrodataSearch("", "", -1, 3, false, false, false));
        // AI propose/preview/apply/teach (stored profile only).
        CHECK(e.macrodataPropose("flash", {"fx"}, 2, true));
        CHECK(e.macrodataState().proposal.valid);
        CHECK(e.macrodataPreviewProposal("ai-flash"));
        CHECK(e.macrodataState().previewText.find("never executed") !=
              std::string::npos);
        CHECK(e.macrodataApplyProposal("ai-flash"));
        CHECK(e.macrodataProfile().registry.find("ai-flash") != nullptr);
        CHECK(e.macrodataLive().empty());  // proposal never applied live
        CHECK(e.macrodataTeach(0));
        CHECK(e.macrodataReport(0));
        CHECK(e.macrodataState().reportText.find("blackout") !=
              std::string::npos);
        CHECK(!e.macrodataReport(9));
        // Import/export: core profile codec, policies.
        const std::string exported = e.macrodataExportData();
        CHECK(exported.rfind("LUMEN-MACRO-PROFILE", 0) == 0);
        CHECK(!e.macrodataImportData("garbage", 1));
        CHECK(!e.macrodataState().importResult.valid);
        CHECK(e.macrodataImportData(exported, 1));  // skip existing
        CHECK(e.macrodataState().importResult.skipped >= 1);
        // Session: capture diff profile vs empty live layer.
        const std::size_t profileCount =
            e.macrodataProfile().registry.size();
        CHECK(e.macrodataCapture());
        ms = e.macrodataState();
        CHECK(ms.captured && ms.hasPreview);
        CHECK(ms.entries.size() == profileCount);
        CHECK(ms.addCount == profileCount && ms.changedCount ==
              profileCount);
        CHECK(ms.alreadyCount == 0 && ms.staleCount == 0);
        CHECK(ms.lockedCount == 0 && ms.canApply);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.37);
        // Identical profile edit is a no-op: preview stays valid.
        CHECK(e.macrodataSetFavorite("blackout", true));
        CHECK(e.macrodataState().hasPreview);
        CHECK(e.macrodataState().canApply);
        // Real profile edit invalidates preview; apply refused.
        CHECK(e.macrodataSetNote("blackout", "nota"));
        CHECK(!e.macrodataState().hasPreview);
        CHECK(!e.macrodataApply());
        CHECK(e.macrodataLive().empty());
        CHECK(e.macrodataPreview());
        CHECK(e.macrodataState().canApply);
        // Apply copies identity rows only; programmer untouched.
        CHECK(e.macrodataApply());
        CHECK(e.macrodataLive().size() == profileCount);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.37);
        ms = e.macrodataState();
        CHECK(ms.changedCount == 0 && ms.alreadyCount == profileCount);
        CHECK(!ms.canApply && !e.macrodataApply());
        // Session undo/redo guarded by live state (no-clobber).
        CHECK(e.macrodataSessionUndo());
        CHECK(e.macrodataLive().empty());
        CHECK(e.macrodataSessionRedo());
        CHECK(e.macrodataLive().size() == profileCount);
        // Profile edit after apply: update row, stale on live move.
        CHECK(e.macrodataSetNote("blackout", "nota 2"));
        CHECK(!e.macrodataState().hasPreview);
        CHECK(e.macrodataPreview());
        ms = e.macrodataState();
        CHECK(ms.updateCount == 1 && ms.changedCount == 1);
        CHECK(ms.canApply);
        // Removing a profile macro previews a remove row; a locked
        // live macro blocks apply atomically.
        CHECK(e.macrodataRemoveMacro("ai-flash"));
        CHECK(e.macrodataPreview());
        ms = e.macrodataState();
        CHECK(ms.removeCount == 1 && ms.updateCount == 1);
        CHECK(e.macrodataApply());
        CHECK(e.macrodataLive().size() == profileCount - 1);
        // Lock house-half in profile, apply it locked to live, then
        // try to change it: locked-live blocks the whole apply.
        CHECK(e.macrodataPreview());
        CHECK(e.macrodataState().changedCount == 0);
        CHECK(e.macrodataSetLocked("house-half", false));
        CHECK(e.macrodataSetNote("house-half", "cambiata"));
        CHECK(e.macrodataSetLocked("house-half", true));
        CHECK(e.macrodataPreview());
        ms = e.macrodataState();
        CHECK(ms.lockedCount == 1 && !ms.canApply);
        CHECK(!e.macrodataApply());
        const Macro* liveHouse = nullptr;
        for (const Macro& m : e.macrodataLive())
            if (m.id == "house-half") liveHouse = &m;
        CHECK(liveHouse != nullptr && liveHouse->note != "cambiata");
        // Unlocking in profile does not unlock live: still blocked
        // until live record itself is unlocked via a session that
        // only flips locked (declared: locked-live blocks any
        // change incl. unlock, so restore profile note instead).
        CHECK(e.macrodataSetLocked("house-half", false));
        CHECK(e.macrodataSetNote("house-half", "sala"));
        CHECK(e.macrodataSetLocked("house-half", true));
        CHECK(e.macrodataPreview());
        CHECK(e.macrodataState().changedCount == 0);
        // Stale guard: profile moves after preview (new identity).
        Macro extra;
        extra.id = "extra";
        extra.name = "Extra";
        extra.triggers = {{"t1", "button", "x", true}};
        CHECK(e.macrodataAddMacro(extra));
        CHECK(!e.macrodataState().hasPreview);  // invalidated
        CHECK(e.macrodataPreview());
        CHECK(e.macrodataState().addCount == 1);
        CHECK(e.macrodataState().canApply);
        // Clear/discard + profile undo domain separate.
        CHECK(e.macrodataClearPreview());
        CHECK(!e.macrodataClearPreview());
        CHECK(e.macrodataPreview());
        CHECK(e.macrodataDiscard());
        CHECK(!e.macrodataCaptured());
        CHECK(e.macrodataUndo());  // removes extra from profile
        CHECK(e.macrodataProfile().registry.find("extra") == nullptr);
        CHECK(e.macrodataRedo());
        CHECK(e.macrodataProfile().registry.find("extra") != nullptr);
        CHECK(e.macrodataRemoveMacro("extra"));
        // Diagnostics + liveStateJson carry the domain.
        const EngineDiagnostics diag = e.diagnostics();
        CHECK(diag.macrodataMacroCount ==
              e.macrodataProfile().registry.size());
        CHECK(diag.macrodataLiveCount == e.macrodataLive().size());
        CHECK(diag.macrodataTriggerCount >= 3);
        CHECK(e.liveStateJson().find("\"macrodata\"") !=
              std::string::npos);
        CHECK(e.macrodataStateJson().find(
                  "\"macrosExecuted\":false") != std::string::npos);
        CHECK(e.macrodataStateJson().find(
                  "\"layer\":\"macro-library-inert\"") !=
              std::string::npos);
    }
    {
        // Macrodata persistence: profile + live layer in SHOWEXEC,
        // session never persisted, legacy/malformed atomic.
        ShowEngine e = cueLayerEngine();
        using namespace lumen::macrodata;
        Macro m;
        m.id = "blackout";
        m.name = "Blackout";
        m.tags = {"safety"};
        m.favorite = true;
        m.triggers = {{"t1", "button", "go", true}};
        CHECK(e.macrodataAddMacro(m));
        CHECK(e.macrodataAddTemplate("tpl", "Template", "blackout"));
        CHECK(e.macrodataSearch("black", "", -1, 1, false, false,
                                false));
        CHECK(e.macrodataSaveSearch("sicurezza"));
        CHECK(e.macrodataPropose("house", {"house"}, 1, true));
        CHECK(e.macrodataTeach(0));
        CHECK(e.macrodataCapture());
        CHECK(e.macrodataApply());
        CHECK(e.macrodataLive().size() == 1);
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("macrodata 1\n") != std::string::npos);
        CHECK(codec.find("macrodata-profile ") != std::string::npos);
        ShowEngine restored = cueLayerEngine();
        CHECK(restored.executorStateDeserialize(codec).ok);
        CHECK(!restored.macrodataCaptured());  // session not persisted
        CHECK(restored.macrodataProfile().registry.size() == 1);
        CHECK(restored.macrodataLive().size() == 1);
        CHECK(restored.macrodataLive()[0].id == "blackout");
        CHECK(restored.macrodataProfile().registry.templates().size() ==
              1);
        CHECK(restored.macrodataProfile().savedSearches.size() == 1);
        CHECK(restored.macrodataProfile().teach.accepted == 1);
        // Legacy codec without macrodata lines loads empty default.
        std::string legacy;
        std::istringstream in(codec);
        std::string line;
        while (std::getline(in, line))
            if (line.rfind("macrodata", 0) != 0) legacy += line + "\n";
        CHECK(restored.executorStateDeserialize(legacy).ok);
        CHECK(restored.macrodataProfile().registry.size() == 0);
        CHECK(restored.macrodataLive().empty());
        CHECK(restored.macrodataProfile().name == "Default");
        CHECK(restored.macrodataAddMacro(m));
        CHECK(!restored.executorStateDeserialize(
                  legacy + "macrodata 2\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "macrodata 1\nmacrodata-profile zz\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "macrodata 1\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "macrodata-profile 00\n").ok);
        CHECK(restored.macrodataProfile().registry.size() == 1);
        // Empty profile+live round-trips via marker + snapshot.
        ShowEngine empty = cueLayerEngine();
        const std::string emptyCodec = empty.executorStateSerialize();
        CHECK(restored.executorStateDeserialize(emptyCodec).ok);
        CHECK(restored.macrodataProfile().registry.size() == 0);
        CHECK(restored.macrodataLive().empty());
        // Save guard: unapplied changed preview refuses saveShowFile.
        ShowEngine guard = cueLayerEngine();
        CHECK(guard.macrodataAddMacro(m));
        CHECK(guard.macrodataCapture());
        const auto path =
            std::filesystem::temp_directory_path() / "lumen-macrodata.show";
        CHECK(!guard.saveShowFile(path.string()).ok);
        CHECK(guard.macrodataApply());
        CHECK(guard.saveShowFile(path.string()).ok);
        ShowEngine loaded = cueLayerEngine();
        CHECK(loaded.loadShowFile(path.string()).ok);
        CHECK(loaded.macrodataLive().size() == 1);
        CHECK(!loaded.macrodataCaptured());
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    {
        // Macrodata C API: registry/template/session/undo, inert.
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[262144];
        double out = 0.0;
        CHECK(lumen_engine_macrodata_captured(h) == 0);
        CHECK(lumen_engine_macrodata_apply(h) == 0);
        CHECK(lumen_engine_macrodata_add_macro(
                  h, "blackout", "Blackout", "data only", "safety", 1,
                  "button", "go") == 1);
        CHECK(lumen_engine_macrodata_add_macro(
                  h, "blackout", "Dup", "", "", 1, "", "") == 0);
        CHECK(lumen_engine_macrodata_add_macro(
                  h, "house-half", "House Half", "", "house", 0,
                  "key", "h") == 1);
        CHECK(lumen_engine_macrodata_set_locked(h, "house-half", 1) ==
              1);
        CHECK(lumen_engine_macrodata_remove_macro(h, "house-half") == 0);
        CHECK(lumen_engine_macrodata_batch(h, "lock", "house-half", "",
                                           0) == 1);
        CHECK(lumen_engine_macrodata_add_template(
                  h, "tpl", "Template", "blackout") == 1);
        CHECK(lumen_engine_macrodata_instantiate_template(
                  h, "tpl", "flash-copy") == 1);
        CHECK(lumen_engine_set_programmer(h, 11, "DIMMER", 0.37) == 1);
        CHECK(lumen_engine_macrodata_capture(h) == 1);
        CHECK(lumen_engine_macrodata_captured(h) == 1);
        CHECK(lumen_engine_macrodata_count(h) == 3);
        CHECK(lumen_engine_macrodata_changed_count(h) == 3);
        CHECK(lumen_engine_macrodata_stale_count(h) == 0);
        CHECK(lumen_engine_macrodata_live_count(h) == 0);
        CHECK(lumen_engine_macrodata_state_json(h, buf, sizeof buf) > 0);
        CHECK(std::string(buf).find("\"macrosExecuted\":false") !=
              std::string::npos);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.macrodata > 0);
        CHECK(LUMEN_CHANGE_MACRODATA == 524288);
        // Profile edit invalidates preview via C API too.
        CHECK(lumen_engine_macrodata_set_note(h, "blackout", "nota") ==
              1);
        CHECK(lumen_engine_macrodata_changed_count(h) == 0);
        CHECK(lumen_engine_macrodata_apply(h) == 0);
        CHECK(lumen_engine_macrodata_preview(h) == 1);
        CHECK(lumen_engine_macrodata_apply(h) == 1);
        CHECK(lumen_engine_macrodata_live_count(h) == 3);
        CHECK(lumen_engine_programmer_value(h, 11, "DIMMER", &out) == 1 &&
              out == 0.37);  // programmer untouched, macro not run
        CHECK(lumen_engine_macrodata_session_undo(h) == 1);
        CHECK(lumen_engine_macrodata_live_count(h) == 0);
        CHECK(lumen_engine_macrodata_session_redo(h) == 1);
        CHECK(lumen_engine_macrodata_live_count(h) == 3);
        CHECK(lumen_engine_macrodata_set_profile_name(h, "Show") == 1);
        CHECK(lumen_engine_macrodata_undo(h) == 1);
        CHECK(lumen_engine_macrodata_redo(h) == 1);
        CHECK(lumen_engine_macrodata_export_data(h, buf, sizeof buf) >
              0);
        CHECK(std::string(buf).rfind("LUMEN-MACRO-PROFILE", 0) == 0);
        CHECK(lumen_engine_macrodata_import_data(h, "garbage", 1) == 0);
        CHECK(lumen_engine_macrodata_search(h, "black", "", -1, 1, 0,
                                            0, 0) == 1);
        CHECK(lumen_engine_macrodata_propose(h, "flash", "fx", 2, 1) ==
              1);
        CHECK(lumen_engine_macrodata_preview_proposal(h, "ai-flash") ==
              1);
        CHECK(lumen_engine_macrodata_apply_proposal(h, "ai-flash") == 1);
        CHECK(lumen_engine_macrodata_teach(h, 0) == 1);
        CHECK(lumen_engine_macrodata_report(h, 0) == 1);
        CHECK(lumen_engine_macrodata_clear_preview(h) == 0);
        CHECK(lumen_engine_macrodata_preview(h) == 1);
        CHECK(lumen_engine_macrodata_clear_preview(h) == 1);
        CHECK(lumen_engine_macrodata_discard(h) == 1);
        CHECK(lumen_engine_macrodata_captured(h) == 0);
        CHECK(lumen_engine_macrodata_add_macro(
                  nullptr, "x", "X", "", "", 1, "", "") == 0);
        CHECK(lumen_engine_macrodata_state_json(nullptr, buf,
                                                sizeof buf) == -1);
        lumen_engine_destroy(h);
    }


    {
        // Teachdata profile adopted by ShowEngine: engine-owned
        // CP393 registry/factory templates/Teach counters/saved
        // searches, explicit profile->live session into the
        // declared inert teach-library layer. No inference or
        // intent is executed and programmer/output are untouched.
        ShowEngine e = cueLayerEngine();
        CHECK(e.teachdataProfile().name == "Default");
        CHECK(e.teachdataProfile().registry.size() == 0);
        CHECK(e.teachdataLive().empty());
        CHECK(!e.teachdataCaptured());
        CHECK(!e.teachdataApply());
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.37));
        using namespace lumen::teachdata;
        CHECK(e.teachdataLoadTemplates());
        CHECK(!e.teachdataLoadTemplates());  // already present
        CHECK(e.teachdataProfile().registry.size() == 6);
        Example chorus;
        chorus.id = "teach-chorus-01";
        chorus.name = "Chorus Teach";
        chorus.session = "Session A";
        chorus.description = "Synthetic teach example";
        chorus.situation = Situation::Chorus;
        chorus.styleTags = {"pop", "chorus"};
        chorus.palette = {"#22d3ee", "#f472b6"};
        chorus.energy = 0.85;
        chorus.intensity = 0.9;
        chorus.movement = 0.65;
        chorus.confidence = 0.9;
        chorus.tempoBpm = 122;
        chorus.rating = 5;
        chorus.feedback = Feedback::Accepted;
        chorus.feedbackNote = "Approved";
        chorus.source = Source::UserTeach;
        chorus.favorite = true;
        CHECK(e.teachdataSetExample(chorus));
        Example bad = chorus;
        bad.id = "bad";
        bad.palette = {"not-a-color"};
        CHECK(!e.teachdataSetExample(bad));  // core taxonomy
        Example sourceChange = chorus;
        sourceChange.source = Source::Imported;
        CHECK(!e.teachdataSetExample(sourceChange));
        // Builtin provenance: editing a factory template (even
        // favorite) is refused, it must stay exact.
        CHECK(!e.teachdataSetFavorite("tpl-chorus-pop", false));
        Example builtinEdit =
            *e.teachdataProfile().registry.find("tpl-verse-pop");
        builtinEdit.name = "Forged";
        CHECK(!e.teachdataSetExample(builtinEdit));
        CHECK(e.teachdataInstantiateTemplate(
            "tpl-drop-edm", "teach-drop-01", "Drop Teach", 10));
        CHECK(!e.teachdataInstantiateTemplate(
            "teach-chorus-01", "x-01", "Nope", 10));
        Example locked;
        locked.id = "locked-verse-01";
        locked.name = "Locked Verse";
        locked.session = "Session B";
        locked.situation = Situation::Verse;
        locked.styleTags = {"pop", "verse"};
        locked.palette = {"#6366f1"};
        locked.energy = 0.3;
        locked.intensity = 0.4;
        locked.movement = 0.2;
        locked.confidence = 0.6;
        locked.tempoBpm = 100;
        locked.rating = 2;
        locked.feedback = Feedback::Rejected;
        locked.feedbackNote = "Too dark";
        locked.source = Source::UserTeach;
        CHECK(e.teachdataSetExample(locked));
        CHECK(e.teachdataSetLocked("locked-verse-01", true));
        CHECK(!e.teachdataRemoveExample("locked-verse-01"));
        CHECK(!e.teachdataMoveExample("locked-verse-01", 0));
        CHECK(!e.teachdataSetFavorite("locked-verse-01", true));
        CHECK(!e.teachdataRecordUse("locked-verse-01", 11));
        CHECK(e.teachdataDuplicateExample("locked-verse-01",
                                          "verse-copy"));
        CHECK(!e.teachdataProfile().registry.find("verse-copy")->locked);
        CHECK(e.teachdataMoveExample("verse-copy", 0));
        CHECK(e.teachdataProfile().registry.examples().front().id ==
              "verse-copy");
        CHECK(e.teachdataRemoveExample("verse-copy"));
        // Batch: locked/missing counted, bogus op refused.
        CHECK(e.teachdataBatch(
            {"teach-chorus-01", "locked-verse-01", "missing"},
            "add-tag", "live", 0));
        TeachdataState ts = e.teachdataState();
        CHECK(ts.batch.changed == 1 && ts.batch.skippedLocked == 1 &&
              ts.batch.missing == 1);
        CHECK(!e.teachdataBatch({"teach-chorus-01"}, "bogus-op", "",
                                0));
        // Search view + saved searches (profile-persisted).
        CHECK(e.teachdataSearch("teach-chorus", "", "", "", "",
                                false, false, false, 0, 0.0, 1.0, 0,
                                false));
        CHECK(e.teachdataStateJson().find("\"shownExamples\":1") !=
              std::string::npos);
        CHECK(e.teachdataSaveSearch("ritornelli"));
        CHECK(e.teachdataSearch("", "", "", "", "", false, false,
                                false, 0, 0.0, 1.0, 0, false));
        CHECK(e.teachdataApplySavedSearch("ritornelli"));
        CHECK(!e.teachdataApplySavedSearch("missing"));
        CHECK(e.teachdataDeleteSavedSearch("ritornelli"));
        CHECK(e.teachdataSearch("", "", "", "", "", false, false,
                                false, 0, 0.0, 1.0, 0, false));
        CHECK(!e.teachdataSearch("", "", "", "bogus", "", false,
                                 false, false, 0, 0.0, 1.0, 0, false));
        // AI preview/apply/teach: usage + counters only.
        CHECK(e.teachdataPreviewSituation("chorus", 0));
        ts = e.teachdataState();
        CHECK(ts.previewSet && ts.preview.valid);
        CHECK(ts.preview.exampleId == "teach-chorus-01");
        CHECK(ts.preview.physicalOutputBlocked);
        CHECK(e.teachdataPreviewExample("locked-verse-01"));
        CHECK(!e.teachdataState().preview.valid);  // rejected
        const int usageBefore =
            e.teachdataProfile().registry.find("locked-verse-01")
                ->usageCount;
        CHECK(!e.teachdataApplyIntent("locked-verse-01", 12));
        CHECK(e.teachdataProfile().registry.find("locked-verse-01")
                  ->usageCount == usageBefore);
        CHECK(e.teachdataRecordUse("teach-chorus-01", 11));
        CHECK(e.teachdataApplyIntent("teach-chorus-01", 12));
        CHECK(e.teachdataProfile().registry.find("teach-chorus-01")
                  ->usageCount == 2);
        CHECK(e.teachdataLive().empty());  // intent never applied live
        CHECK(e.teachdataTeachFeedback("teach-chorus-01", 0));
        CHECK(e.teachdataProfile().teach.accepted == 1);
        CHECK(e.teachdataUndo());  // counters revert with profile
        CHECK(e.teachdataProfile().teach.accepted == 0);
        CHECK(e.teachdataRedo());
        CHECK(e.teachdataProfile().teach.accepted == 1);
        CHECK(!e.teachdataTeachFeedback("locked-verse-01", 0));
        CHECK(e.teachdataReport(0));
        CHECK(e.teachdataState().reportText.find("teach-chorus-01") !=
              std::string::npos);
        CHECK(e.teachdataReport(1));
        CHECK(e.teachdataReport(2));
        CHECK(!e.teachdataReport(9));
        // Import/export: core codec, policies, builtin guard.
        const std::string exported = e.teachdataExportData();
        CHECK(exported.rfind("LUMEN-TEACHDATA/1", 0) == 0);
        CHECK(!e.teachdataImportData("garbage", 0));
        CHECK(e.teachdataState().importResult.invalid == 1);
        CHECK(e.teachdataImportData(exported, 0));  // skip existing
        CHECK(e.teachdataState().importResult.skipped >= 1);
        {
            // Core add accepts a forged builtin; engine import
            // must refuse it atomically (provenance guard).
            Registry holder;
            Example altered = builtinTemplates()[0];
            altered.id = "tpl-forged-01";
            altered.name = "Forged builtin";
            CHECK(altered.builtin);
            CHECK(holder.add(altered));
            CHECK(!e.teachdataImportData(holder.exportText(), 0));
            CHECK(e.teachdataState().importResult.invalid == 1);
            CHECK(e.teachdataProfile().registry.find(
                      "tpl-forged-01") == nullptr);
        }
        // Session: capture diff profile vs empty live layer.
        const std::size_t profileCount =
            e.teachdataProfile().registry.size();
        CHECK(profileCount == 9);
        CHECK(e.teachdataCapture());
        ts = e.teachdataState();
        CHECK(ts.captured && ts.hasPreview);
        CHECK(ts.entries.size() == profileCount);
        CHECK(ts.addCount == profileCount &&
              ts.changedCount == profileCount);
        CHECK(ts.alreadyCount == 0 && ts.staleCount == 0);
        CHECK(ts.lockedCount == 0 && ts.canApply);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.37);
        // Identical profile edit is a no-op: preview stays valid.
        CHECK(e.teachdataSetFavorite("teach-chorus-01", true));
        CHECK(e.teachdataState().hasPreview);
        CHECK(e.teachdataState().canApply);
        // Real profile edit invalidates preview; apply refused.
        Example chorusEdit =
            *e.teachdataProfile().registry.find("teach-chorus-01");
        chorusEdit.description = "Edited description";
        CHECK(e.teachdataSetExample(chorusEdit));
        CHECK(!e.teachdataState().hasPreview);
        CHECK(!e.teachdataApply());
        CHECK(e.teachdataLive().empty());
        CHECK(e.teachdataPreview());
        CHECK(e.teachdataState().canApply);
        CHECK(e.teachdataApply());
        CHECK(e.teachdataLive().size() == profileCount);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.37);
        ts = e.teachdataState();
        CHECK(ts.changedCount == 0 &&
              ts.alreadyCount == profileCount);
        CHECK(!ts.canApply && !e.teachdataApply());
        CHECK(e.teachdataSessionUndo());
        CHECK(e.teachdataLive().empty());
        CHECK(e.teachdataSessionRedo());
        CHECK(e.teachdataLive().size() == profileCount);
        // Update row + stale guard via session snapshot restore:
        // preview before the edit, edit, preview the update,
        // then undo both preview snapshots: the restored
        // preview rows no longer match the moved profile.
        CHECK(e.teachdataPreview());
        chorusEdit.description = "Edited again";
        CHECK(e.teachdataSetExample(chorusEdit));
        CHECK(e.teachdataPreview());
        ts = e.teachdataState();
        CHECK(ts.updateCount == 1 && ts.changedCount == 1);
        CHECK(ts.canApply && ts.staleCount == 0);
        CHECK(e.teachdataSessionUndo());
        CHECK(e.teachdataSessionUndo());
        ts = e.teachdataState();
        CHECK(ts.hasPreview && ts.staleCount >= 1);
        CHECK(!ts.canApply && !e.teachdataApply());
        CHECK(e.teachdataPreview());  // recompute clears stale
        ts = e.teachdataState();
        CHECK(ts.staleCount == 0 && ts.canApply);
        CHECK(e.teachdataApply());
        // Remove row.
        CHECK(e.teachdataRemoveExample("teach-drop-01"));
        CHECK(e.teachdataPreview());
        ts = e.teachdataState();
        CHECK(ts.removeCount == 1 && ts.changedCount == 1);
        CHECK(e.teachdataApply());
        CHECK(e.teachdataLive().size() == profileCount - 1);
        // Locked-live blocks apply atomically: change the locked
        // example in profile (unlock/edit/relock), live locked
        // record must not move.
        CHECK(e.teachdataSetLocked("locked-verse-01", false));
        Example lockedEdit =
            *e.teachdataProfile().registry.find("locked-verse-01");
        lockedEdit.description = "Changed while live locked";
        CHECK(e.teachdataSetExample(lockedEdit));
        CHECK(e.teachdataSetLocked("locked-verse-01", true));
        CHECK(e.teachdataPreview());
        ts = e.teachdataState();
        CHECK(ts.lockedCount == 1 && !ts.canApply);
        CHECK(!e.teachdataApply());
        const Example* liveLocked = nullptr;
        for (const Example& ex : e.teachdataLive())
            if (ex.id == "locked-verse-01") liveLocked = &ex;
        CHECK(liveLocked != nullptr &&
              liveLocked->description != "Changed while live locked");
        // Restore profile record: rows already again.
        CHECK(e.teachdataSetLocked("locked-verse-01", false));
        lockedEdit.description = "";
        // Original live description was empty (seed default).
        CHECK(e.teachdataSetExample(lockedEdit));
        CHECK(e.teachdataSetLocked("locked-verse-01", true));
        CHECK(e.teachdataPreview());
        CHECK(e.teachdataState().changedCount == 0);
        // Clear/discard + profile undo domain separate.
        Example extra = chorus;
        extra.id = "extra-01";
        extra.name = "Extra";
        CHECK(e.teachdataSetExample(extra));
        CHECK(e.teachdataPreview());
        CHECK(e.teachdataState().addCount == 1);
        CHECK(e.teachdataClearPreview());
        CHECK(!e.teachdataClearPreview());
        CHECK(e.teachdataPreview());
        CHECK(e.teachdataDiscard());
        CHECK(!e.teachdataCaptured());
        CHECK(e.teachdataUndo());
        CHECK(e.teachdataProfile().registry.find("extra-01") ==
              nullptr);
        CHECK(e.teachdataRedo());
        CHECK(e.teachdataProfile().registry.find("extra-01") !=
              nullptr);
        CHECK(e.teachdataRemoveExample("extra-01"));
        // Diagnostics + liveStateJson carry the domain.
        const EngineDiagnostics diag = e.diagnostics();
        CHECK(diag.teachdataExampleCount ==
              e.teachdataProfile().registry.size());
        CHECK(diag.teachdataLiveCount == e.teachdataLive().size());
        CHECK(diag.teachdataTemplateCount == 6);
        CHECK(diag.teachdataBuiltinCount == 6);
        CHECK(e.liveStateJson().find("\"teachdata\"") !=
              std::string::npos);
        CHECK(e.teachdataStateJson().find(
                  "\"intentExecuted\":false") != std::string::npos);
        CHECK(e.teachdataStateJson().find(
                  "\"layer\":\"teach-library-inert\"") !=
              std::string::npos);
        CHECK(e.teachdataStateJson().find("\"rendered\":false") !=
              std::string::npos);
    }
    {
        // Teachdata persistence: profile + live in SHOWEXEC,
        // session never persisted, legacy/malformed atomic.
        ShowEngine e = cueLayerEngine();
        using namespace lumen::teachdata;
        CHECK(e.teachdataLoadTemplates());
        Example chorus;
        chorus.id = "teach-chorus-01";
        chorus.name = "Chorus Teach";
        chorus.session = "Session A";
        chorus.situation = Situation::Chorus;
        chorus.styleTags = {"pop", "chorus"};
        chorus.palette = {"#22d3ee", "#f472b6"};
        chorus.energy = 0.85;
        chorus.intensity = 0.9;
        chorus.movement = 0.65;
        chorus.confidence = 0.9;
        chorus.rating = 5;
        chorus.feedback = Feedback::Accepted;
        chorus.source = Source::UserTeach;
        CHECK(e.teachdataSetExample(chorus));
        CHECK(e.teachdataSearch("chorus", "", "", "", "", false,
                                false, false, 0, 0.0, 1.0, 0, false));
        CHECK(e.teachdataSaveSearch("ritornelli"));
        CHECK(e.teachdataTeachFeedback("teach-chorus-01", 0));
        CHECK(e.teachdataCapture());
        CHECK(e.teachdataApply());
        CHECK(e.teachdataLive().size() == 7);
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("teachdata 1\n") != std::string::npos);
        CHECK(codec.find("teachdata-profile ") != std::string::npos);
        ShowEngine restored = cueLayerEngine();
        CHECK(restored.executorStateDeserialize(codec).ok);
        CHECK(!restored.teachdataCaptured());
        CHECK(restored.teachdataProfile().registry.size() == 7);
        CHECK(restored.teachdataLive().size() == 7);
        CHECK(restored.teachdataProfile().savedSearches.size() == 1);
        CHECK(restored.teachdataProfile().teach.accepted == 1);
        // Legacy codec without teachdata lines loads empty default.
        std::string legacy;
        std::istringstream in(codec);
        std::string line;
        while (std::getline(in, line))
            if (line.rfind("teachdata", 0) != 0)
                legacy += line + "\n";
        CHECK(restored.executorStateDeserialize(legacy).ok);
        CHECK(restored.teachdataProfile().registry.size() == 0);
        CHECK(restored.teachdataLive().empty());
        CHECK(restored.teachdataProfile().name == "Default");
        CHECK(restored.teachdataLoadTemplates());
        CHECK(!restored.executorStateDeserialize(
                  legacy + "teachdata 2\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "teachdata 1\nteachdata-profile zz\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "teachdata 1\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "teachdata-profile 00\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "teachdata 1\nteachdata 1\n").ok);
        CHECK(restored.teachdataProfile().registry.size() == 6);
        // Empty profile+live round-trips via marker + snapshot.
        ShowEngine empty = cueLayerEngine();
        const std::string emptyCodec = empty.executorStateSerialize();
        CHECK(restored.executorStateDeserialize(emptyCodec).ok);
        CHECK(restored.teachdataProfile().registry.size() == 0);
        CHECK(restored.teachdataLive().empty());
        // Save guard: unapplied changed preview refuses save.
        ShowEngine guard = cueLayerEngine();
        CHECK(guard.teachdataLoadTemplates());
        CHECK(guard.teachdataCapture());
        const auto path = std::filesystem::temp_directory_path() /
                          "lumen-teachdata.show";
        CHECK(!guard.saveShowFile(path.string()).ok);
        CHECK(guard.teachdataApply());
        CHECK(guard.saveShowFile(path.string()).ok);
        ShowEngine loaded = cueLayerEngine();
        CHECK(loaded.loadShowFile(path.string()).ok);
        CHECK(loaded.teachdataLive().size() == 6);
        CHECK(!loaded.teachdataCaptured());
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    {
        // Teachdata C API: registry/session/undo, inert layer.
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[262144];
        double out = 0.0;
        CHECK(lumen_engine_teachdata_captured(h) == 0);
        CHECK(lumen_engine_teachdata_apply(h) == 0);
        CHECK(lumen_engine_teachdata_load_templates(h) == 1);
        CHECK(lumen_engine_teachdata_set_example(
                  h, "teach-chorus-01", "Chorus Teach", "Session A",
                  "demo", "chorus", "pop,chorus", "#22d3ee,#f472b6",
                  0.85, 0.9, 0.65, 0.9, 122, 5, "accepted",
                  "Approved", "user-teach", 1, 0) == 1);
        CHECK(lumen_engine_teachdata_set_example(
                  h, "bad", "Bad", "S", "", "chorus", "pop",
                  "not-a-color", 0.5, 0.5, 0.5, 0.5, 0, 0, "none",
                  "", "synthetic", 0, 0) == 0);
        CHECK(lumen_engine_teachdata_set_example(
                  h, "bad2", "Bad", "S", "", "chorus", "pop",
                  "#22d3ee", 0.5, 0.5, 0.5, 0.5, 0, 0, "none", "",
                  "external-dataset", 0, 0) == 0);
        CHECK(lumen_engine_teachdata_preview_situation(
                  h, "chorus", 0) == 1);
        CHECK(lumen_engine_teachdata_apply_intent(
                  h, "teach-chorus-01", 12) == 1);
        CHECK(lumen_engine_teachdata_teach(h, "teach-chorus-01",
                                           0) == 1);
        CHECK(lumen_engine_teachdata_batch(
                  h, "add-tag", "teach-chorus-01,missing", "live",
                  0) == 1);
        CHECK(lumen_engine_set_programmer(h, 11, "DIMMER", 0.37) ==
              1);
        CHECK(lumen_engine_teachdata_capture(h) == 1);
        CHECK(lumen_engine_teachdata_captured(h) == 1);
        CHECK(lumen_engine_teachdata_count(h) == 7);
        CHECK(lumen_engine_teachdata_changed_count(h) == 7);
        CHECK(lumen_engine_teachdata_stale_count(h) == 0);
        CHECK(lumen_engine_teachdata_live_count(h) == 0);
        CHECK(lumen_engine_teachdata_state_json(h, buf,
                                                sizeof buf) > 0);
        CHECK(std::string(buf).find("\"intentExecuted\":false") !=
              std::string::npos);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.teachdata > 0);
        CHECK(LUMEN_CHANGE_TEACHDATA == 1048576);
        // Profile edit invalidates preview via C API too.
        CHECK(lumen_engine_teachdata_record_use(
                  h, "teach-chorus-01", 13) == 1);
        CHECK(lumen_engine_teachdata_changed_count(h) == 0);
        CHECK(lumen_engine_teachdata_apply(h) == 0);
        CHECK(lumen_engine_teachdata_preview(h) == 1);
        CHECK(lumen_engine_teachdata_apply(h) == 1);
        CHECK(lumen_engine_teachdata_live_count(h) == 7);
        CHECK(lumen_engine_programmer_value(h, 11, "DIMMER", &out) ==
                  1 &&
              out == 0.37);
        CHECK(lumen_engine_teachdata_session_undo(h) == 1);
        CHECK(lumen_engine_teachdata_live_count(h) == 0);
        CHECK(lumen_engine_teachdata_session_redo(h) == 1);
        CHECK(lumen_engine_teachdata_live_count(h) == 7);
        CHECK(lumen_engine_teachdata_set_profile_name(h, "Show") ==
              1);
        CHECK(lumen_engine_teachdata_undo(h) == 1);
        CHECK(lumen_engine_teachdata_redo(h) == 1);
        CHECK(lumen_engine_teachdata_export_data(h, buf,
                                                 sizeof buf) > 0);
        CHECK(std::string(buf).rfind("LUMEN-TEACHDATA/1", 0) == 0);
        CHECK(lumen_engine_teachdata_import_data(h, "garbage", 0) ==
              0);
        CHECK(lumen_engine_teachdata_search(
                  h, "chorus", "", "", "", "", 0, 0, 0, 0, 0.0, 1.0,
                  0, 0) == 1);
        CHECK(lumen_engine_teachdata_save_search(h, "ritornelli") ==
              1);
        CHECK(lumen_engine_teachdata_apply_saved_search(
                  h, "ritornelli") == 1);
        CHECK(lumen_engine_teachdata_delete_saved_search(
                  h, "ritornelli") == 1);
        CHECK(lumen_engine_teachdata_report(h, 0) == 1);
        CHECK(lumen_engine_teachdata_clear_preview(h) == 0);
        CHECK(lumen_engine_teachdata_preview(h) == 1);
        CHECK(lumen_engine_teachdata_clear_preview(h) == 1);
        CHECK(lumen_engine_teachdata_discard(h) == 1);
        CHECK(lumen_engine_teachdata_captured(h) == 0);
        CHECK(lumen_engine_teachdata_load_templates(nullptr) == 0);
        CHECK(lumen_engine_teachdata_state_json(nullptr, buf,
                                                sizeof buf) == -1);
        lumen_engine_destroy(h);
    }

    {
        // Userdata profile adopted by ShowEngine: engine-owned
        // S27.91 Store/Teach/saved searches, explicit profile->live
        // session into the declared inert user-library layer. No
        // login/auth, no credential, current operator/locale/theme
        // never set and programmer/output untouched.
        ShowEngine e = cueLayerEngine();
        CHECK(e.userdataProfile().name == "Default");
        CHECK(e.userdataProfile().store.profile_count() == 0);
        CHECK(e.userdataLive().profile_count() == 0);
        CHECK(!e.userdataCaptured());
        CHECK(!e.userdataApply());
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.37));
        using namespace lumen::userdata;
        Profile op;
        op.id = "op-uno";
        op.display_name = "Operatore Uno";
        op.locale = "it";
        op.theme = "photon-dark";
        op.tags = {"operator", "show"};
        op.preferences = {{"accent", "cyan"}, {"density", "compact"}};
        CHECK(e.userdataSetProfile(op));
        Profile guest;
        guest.id = "op-due";
        guest.display_name = "Operatore Due";
        guest.locale = "en";
        guest.theme = "dark";
        guest.tags = {"guest"};
        guest.preferences = {{"accent", "indigo"}};
        CHECK(e.userdataSetProfile(guest));
        Profile bad = op;
        bad.id = "bad";
        bad.preferences = {{"password", "x"}};
        CHECK(!e.userdataSetProfile(bad));  // credential-like key
        CHECK(e.userdataProfile().store.find_profile("bad") ==
              std::nullopt);
        ProfileTemplate tpl;
        tpl.id = "t-operatore-it";
        tpl.name = "Operatore IT";
        tpl.locale = "it";
        tpl.theme = "photon-dark";
        tpl.tags = {"operator", "show"};
        tpl.preferences = {{"accent", "cyan"}};
        CHECK(e.userdataSetTemplate(tpl));
        CHECK(e.userdataSetSession(
            {"s-1", "op-uno", "2026-12-18T09:00:00Z",
             "2026-12-18T09:05:00Z"}));
        CHECK(!e.userdataSetSession(
            {"s-bad", "missing", "2026-12-18T09:00:00Z",
             "2026-12-18T09:05:00Z"}));
        CHECK(!e.userdataRemoveProfile("op-uno"));  // referenced
        CHECK(e.userdataSetFavorite("op-uno", true));
        CHECK(e.userdataSetNote("op-uno", "seed"));
        CHECK(e.userdataPreviewProfileCodec("op-uno"));
        CHECK(e.userdataStateJson().find("\"decodedOk\":true") !=
              std::string::npos);
        CHECK(!e.userdataPreviewProfileCodec("missing"));
        // Template apply edits stored profile only.
        CHECK(e.userdataApplyTemplate("op-due", "t-operatore-it"));
        CHECK(e.userdataProfile().store.find_profile("op-due")
                  ->locale == "it");
        CHECK(e.userdataAddTemplateFromProfile(
            "t-da-op", "Da operatore", "op-uno"));
        CHECK(e.userdataRenameTemplate("t-da-op", "Template op"));
        CHECK(e.userdataInstantiateTemplate("t-da-op", "op-tre",
                                            "Operatore Tre"));
        CHECK(e.userdataDuplicateProfile("op-tre", "op-quattro"));
        CHECK(e.userdataRenameProfile("op-quattro", "op-cinque"));
        CHECK(e.userdataMoveProfile("op-cinque", 0));
        CHECK(e.userdataProfile().store.registry_order().front() ==
              "op-cinque");
        CHECK(e.userdataRemoveProfile("op-cinque"));
        CHECK(e.userdataRemoveTemplate("t-da-op"));
        // Locked profile refuses edit/remove/move/batch.
        CHECK(e.userdataSetLocked("op-tre", true));
        CHECK(!e.userdataRemoveProfile("op-tre"));
        CHECK(!e.userdataMoveProfile("op-tre", 0));
        CHECK(!e.userdataSetFavorite("op-tre", true));
        Profile lockedEdit =
            *e.userdataProfile().store.find_profile("op-tre");
        lockedEdit.display_name = "Nope";
        CHECK(!e.userdataSetProfile(lockedEdit));
        CHECK(e.userdataBatch({"op-uno", "op-tre", "missing"},
                              "add-tag", "live", 0));
        UserdataState us = e.userdataState();
        CHECK(us.batch.changed == 1 && us.batch.locked == 1 &&
              us.batch.missing == 1);
        CHECK(!e.userdataBatch({"op-uno"}, "bogus-op", "", 0));
        // Search view + saved searches (profile-persisted).
        CHECK(e.userdataSearch("operatore uno", "", "", 3, false,
                               false, false, false));
        CHECK(e.userdataStateJson().find("\"shownProfiles\":1") !=
              std::string::npos);
        CHECK(e.userdataSaveSearch("operatori"));
        CHECK(e.userdataSearch("", "", "", 3, false, false, false,
                               false));
        CHECK(e.userdataApplySavedSearch("operatori"));
        CHECK(!e.userdataApplySavedSearch("missing"));
        CHECK(e.userdataDeleteSavedSearch("operatori"));
        CHECK(e.userdataSearch("", "", "", 3, false, false, false,
                               false));
        CHECK(!e.userdataSearch("", "", "", 9, false, false, false,
                                false));
        // AI propose/preview/apply/teach: profile domain only,
        // never live automatically, no session record created.
        const std::size_t sessionsBefore =
            e.userdataProfile().store.session_count();
        CHECK(e.userdataPropose("operator", {"operator"}, true,
                                "it"));
        us = e.userdataState();
        CHECK(us.proposal.valid);
        CHECK(e.userdataPreviewProposal(""));
        CHECK(!e.userdataState().previewText.empty());
        const std::string proposalId = us.proposal.profile.id;
        CHECK(e.userdataApplyProposal(""));
        CHECK(e.userdataProfile().store.find_profile(proposalId) !=
              std::nullopt);
        CHECK(e.userdataLive().profile_count() == 0);
        CHECK(e.userdataProfile().store.session_count() ==
              sessionsBefore);
        CHECK(e.userdataTeachFeedback(0));
        CHECK(e.userdataProfile().teach.accepted == 1);
        CHECK(e.userdataUndo());  // counters revert with profile
        CHECK(e.userdataProfile().teach.accepted == 0);
        CHECK(e.userdataRedo());
        CHECK(e.userdataProfile().teach.accepted == 1);
        CHECK(e.userdataPropose("guest", {"guest"}, false, "en"));
        CHECK(e.userdataTeachFeedback(1));  // reject + signature
        CHECK(e.userdataProfile().teach.rejected == 1);
        CHECK(e.userdataProfile().teach.rejected_signatures
                  .size() == 1);
        CHECK(!e.userdataTeachFeedback(9));
        CHECK(e.userdataReport(0));
        CHECK(e.userdataState().reportText.find("op-uno") !=
              std::string::npos);
        CHECK(e.userdataReport(1));
        CHECK(e.userdataReport(2));
        CHECK(!e.userdataReport(9));
        // Import/export: core codec + merge policies, atomic.
        const std::string exported = e.userdataExportData();
        CHECK(exported.rfind("LUMEN-USERDATA-", 0) == 0);
        CHECK(!e.userdataImportData("garbage"));
        CHECK(!e.userdataImportPolicy("garbage", 1));
        CHECK(!e.userdataImportPolicy(exported, 9));
        CHECK(e.userdataImportPolicy(exported, 1));  // skip
        CHECK(e.userdataState().importResult.skipped >= 1);
        // Session: capture diff profile vs empty live layer.
        const std::size_t recordCount =
            e.userdataProfile().store.profile_count() +
            e.userdataProfile().store.template_count() +
            e.userdataProfile().store.session_count();
        CHECK(e.userdataCapture());
        us = e.userdataState();
        CHECK(us.captured && us.hasPreview);
        CHECK(us.entries.size() == recordCount);
        CHECK(us.addCount == recordCount &&
              us.changedCount == recordCount);
        CHECK(us.alreadyCount == 0 && us.staleCount == 0);
        CHECK(us.lockedCount == 0 && us.canApply);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.37);
        // Identical profile edit is a no-op: preview stays valid.
        CHECK(e.userdataSetFavorite("op-uno", true));
        CHECK(e.userdataState().hasPreview);
        CHECK(e.userdataState().canApply);
        // Real profile edit invalidates preview; apply refused.
        CHECK(e.userdataSetNote("op-uno", "edited"));
        CHECK(!e.userdataState().hasPreview);
        CHECK(!e.userdataApply());
        CHECK(e.userdataLive().profile_count() == 0);
        CHECK(e.userdataPreview());
        CHECK(e.userdataState().canApply);
        CHECK(e.userdataApply());
        CHECK(e.userdataLive().profile_count() ==
              e.userdataProfile().store.profile_count());
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.37);
        us = e.userdataState();
        CHECK(us.changedCount == 0 &&
              us.alreadyCount == recordCount);
        CHECK(!us.canApply && !e.userdataApply());
        CHECK(e.userdataSessionUndo());
        CHECK(e.userdataLive().profile_count() == 0);
        CHECK(e.userdataSessionRedo());
        CHECK(e.userdataLive().profile_count() ==
              e.userdataProfile().store.profile_count());
        // Update row + stale guard via session snapshot restore.
        CHECK(e.userdataPreview());
        CHECK(e.userdataSetNote("op-uno", "edited again"));
        CHECK(e.userdataPreview());
        us = e.userdataState();
        CHECK(us.updateCount == 1 && us.changedCount == 1);
        CHECK(us.canApply && us.staleCount == 0);
        CHECK(e.userdataSessionUndo());
        CHECK(e.userdataSessionUndo());
        us = e.userdataState();
        CHECK(us.hasPreview && us.staleCount >= 1);
        CHECK(!us.canApply && !e.userdataApply());
        CHECK(e.userdataPreview());  // recompute clears stale
        us = e.userdataState();
        CHECK(us.staleCount == 0 && us.canApply);
        CHECK(e.userdataApply());
        // Remove row (saved session record).
        CHECK(e.userdataRemoveSession("s-1"));
        CHECK(e.userdataPreview());
        us = e.userdataState();
        CHECK(us.removeCount == 1 && us.changedCount == 1);
        CHECK(e.userdataApply());
        CHECK(e.userdataLive().session_count() == 0);
        // Locked-live blocks apply atomically: op-tre is locked
        // in live; unlock/edit/relock in profile must not move it.
        CHECK(e.userdataSetLocked("op-tre", false));
        Profile treEdit =
            *e.userdataProfile().store.find_profile("op-tre");
        treEdit.display_name = "Changed while live locked";
        CHECK(e.userdataSetProfile(treEdit));
        CHECK(e.userdataSetLocked("op-tre", true));
        CHECK(e.userdataPreview());
        us = e.userdataState();
        CHECK(us.lockedCount == 1 && !us.canApply);
        CHECK(!e.userdataApply());
        CHECK(e.userdataLive().find_profile("op-tre")
                  ->display_name != "Changed while live locked");
        // Restore profile record: rows already again.
        CHECK(e.userdataSetLocked("op-tre", false));
        treEdit.display_name = "Operatore Tre";
        CHECK(e.userdataSetProfile(treEdit));
        CHECK(e.userdataSetLocked("op-tre", true));
        CHECK(e.userdataPreview());
        CHECK(e.userdataState().changedCount == 0);
        // Clear/discard + profile undo domain separate.
        Profile extra = guest;
        extra.id = "extra";
        extra.display_name = "Extra";
        CHECK(e.userdataSetProfile(extra));
        CHECK(e.userdataPreview());
        CHECK(e.userdataState().addCount == 1);
        CHECK(e.userdataClearPreview());
        CHECK(!e.userdataClearPreview());
        CHECK(e.userdataPreview());
        CHECK(e.userdataDiscard());
        CHECK(!e.userdataCaptured());
        CHECK(e.userdataUndo());
        CHECK(e.userdataProfile().store.find_profile("extra") ==
              std::nullopt);
        CHECK(e.userdataRedo());
        CHECK(e.userdataProfile().store.find_profile("extra") !=
              std::nullopt);
        CHECK(e.userdataRemoveProfile("extra"));
        // Diagnostics + liveStateJson carry the domain.
        const EngineDiagnostics diag = e.diagnostics();
        CHECK(diag.userdataProfileCount ==
              e.userdataProfile().store.profile_count());
        CHECK(diag.userdataTemplateCount ==
              e.userdataProfile().store.template_count());
        CHECK(diag.userdataSessionCount ==
              e.userdataProfile().store.session_count());
        CHECK(e.liveStateJson().find("\"userdata\"") !=
              std::string::npos);
        CHECK(e.userdataStateJson().find(
                  "\"loginPerformed\":false") != std::string::npos);
        CHECK(e.userdataStateJson().find(
                  "\"credentialsStored\":false") !=
              std::string::npos);
        CHECK(e.userdataStateJson().find(
                  "\"layer\":\"user-library-inert\"") !=
              std::string::npos);
        CHECK(e.userdataStateJson().find("\"rendered\":false") !=
              std::string::npos);
    }
    {
        // Userdata persistence: profile + live in SHOWEXEC,
        // session never persisted, legacy/malformed atomic.
        ShowEngine e = cueLayerEngine();
        using namespace lumen::userdata;
        Profile op;
        op.id = "op-uno";
        op.display_name = "Operatore Uno";
        op.locale = "it";
        op.theme = "photon-dark";
        op.tags = {"operator"};
        op.preferences = {{"accent", "cyan"}};
        CHECK(e.userdataSetProfile(op));
        CHECK(e.userdataSetSession(
            {"s-1", "op-uno", "2026-12-18T09:00:00Z",
             "2026-12-18T09:05:00Z"}));
        CHECK(e.userdataSearch("operatore", "", "", 3, false,
                               false, false, false));
        CHECK(e.userdataSaveSearch("operatori"));
        CHECK(e.userdataTeachFeedback(0));
        CHECK(e.userdataCapture());
        CHECK(e.userdataApply());
        CHECK(e.userdataLive().profile_count() == 1);
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("userdata 1\n") != std::string::npos);
        CHECK(codec.find("userdata-profile ") != std::string::npos);
        ShowEngine restored = cueLayerEngine();
        CHECK(restored.executorStateDeserialize(codec).ok);
        CHECK(!restored.userdataCaptured());
        CHECK(restored.userdataProfile().store.profile_count() == 1);
        CHECK(restored.userdataLive().profile_count() == 1);
        CHECK(restored.userdataLive().session_count() == 1);
        CHECK(restored.userdataProfile().savedSearches.size() == 1);
        CHECK(restored.userdataProfile().teach.accepted == 1);
        // Legacy codec without userdata lines loads empty default.
        std::string legacy;
        std::istringstream in(codec);
        std::string line;
        while (std::getline(in, line))
            if (line.rfind("userdata", 0) != 0)
                legacy += line + "\n";
        CHECK(restored.executorStateDeserialize(legacy).ok);
        CHECK(restored.userdataProfile().store.profile_count() == 0);
        CHECK(restored.userdataLive().profile_count() == 0);
        CHECK(restored.userdataProfile().name == "Default");
        CHECK(restored.userdataSetProfile(op));
        CHECK(!restored.executorStateDeserialize(
                  legacy + "userdata 2\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "userdata 1\nuserdata-profile zz\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "userdata 1\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "userdata-profile 00\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "userdata 1\nuserdata 1\n").ok);
        CHECK(restored.userdataProfile().store.profile_count() == 1);
        // Empty profile+live round-trips via marker + snapshot.
        ShowEngine empty = cueLayerEngine();
        const std::string emptyCodec = empty.executorStateSerialize();
        CHECK(restored.executorStateDeserialize(emptyCodec).ok);
        CHECK(restored.userdataProfile().store.profile_count() == 0);
        CHECK(restored.userdataLive().profile_count() == 0);
        // Save guard: unapplied changed preview refuses save.
        ShowEngine guard = cueLayerEngine();
        CHECK(guard.userdataSetProfile(op));
        CHECK(guard.userdataCapture());
        const auto path = std::filesystem::temp_directory_path() /
                          "lumen-userdata.show";
        CHECK(!guard.saveShowFile(path.string()).ok);
        CHECK(guard.userdataApply());
        CHECK(guard.saveShowFile(path.string()).ok);
        ShowEngine loaded = cueLayerEngine();
        CHECK(loaded.loadShowFile(path.string()).ok);
        CHECK(loaded.userdataLive().profile_count() == 1);
        CHECK(!loaded.userdataCaptured());
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    {
        // Userdata C API: registry/session/undo, inert layer.
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[262144];
        double out = 0.0;
        CHECK(lumen_engine_userdata_captured(h) == 0);
        CHECK(lumen_engine_userdata_apply(h) == 0);
        CHECK(lumen_engine_userdata_set_profile(
                  h, "op-uno", "Operatore Uno", "it", "photon-dark",
                  "operator,show", "accent=cyan;density=compact") ==
              1);
        CHECK(lumen_engine_userdata_set_profile(
                  h, "bad", "Bad", "it", "dark", "x",
                  "password=x") == 0);
        CHECK(lumen_engine_userdata_set_profile(
                  h, "bad2", "Bad", "it", "dark", "x",
                  "accent=cyan;accent=indigo") == 0);
        CHECK(lumen_engine_userdata_set_template(
                  h, "t-it", "Operatore IT", "it", "photon-dark",
                  "operator", "accent=cyan") == 1);
        CHECK(lumen_engine_userdata_set_session(
                  h, "s-1", "op-uno", "2026-12-18T09:00:00Z",
                  "2026-12-18T09:05:00Z") == 1);
        CHECK(lumen_engine_userdata_remove_profile(h, "op-uno") ==
              0);  // referenced by saved session record
        CHECK(lumen_engine_userdata_preview_profile_codec(
                  h, "op-uno") == 1);
        CHECK(lumen_engine_userdata_propose(h, "operator",
                                            "operator", 1, "it") ==
              1);
        CHECK(lumen_engine_userdata_preview_proposal(h, "") == 1);
        CHECK(lumen_engine_userdata_apply_proposal(h, "") == 1);
        CHECK(lumen_engine_userdata_teach(h, 0) == 1);
        CHECK(lumen_engine_userdata_batch(
                  h, "add-tag", "op-uno,missing", "live", 0) == 1);
        CHECK(lumen_engine_set_programmer(h, 11, "DIMMER", 0.37) ==
              1);
        CHECK(lumen_engine_userdata_capture(h) == 1);
        CHECK(lumen_engine_userdata_captured(h) == 1);
        CHECK(lumen_engine_userdata_count(h) >= 4);
        CHECK(lumen_engine_userdata_changed_count(h) ==
              lumen_engine_userdata_count(h));
        CHECK(lumen_engine_userdata_stale_count(h) == 0);
        CHECK(lumen_engine_userdata_live_count(h) == 0);
        CHECK(lumen_engine_userdata_state_json(h, buf,
                                               sizeof buf) > 0);
        CHECK(std::string(buf).find("\"loginPerformed\":false") !=
              std::string::npos);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.userdata > 0);
        CHECK(LUMEN_CHANGE_USERDATA == 2097152);
        // Profile edit invalidates preview via C API too.
        CHECK(lumen_engine_userdata_set_note(h, "op-uno",
                                             "edited") == 1);
        CHECK(lumen_engine_userdata_changed_count(h) == 0);
        CHECK(lumen_engine_userdata_apply(h) == 0);
        CHECK(lumen_engine_userdata_preview(h) == 1);
        CHECK(lumen_engine_userdata_apply(h) == 1);
        CHECK(lumen_engine_userdata_live_count(h) >= 4);
        CHECK(lumen_engine_programmer_value(h, 11, "DIMMER", &out) ==
                  1 &&
              out == 0.37);
        CHECK(lumen_engine_userdata_session_undo(h) == 1);
        CHECK(lumen_engine_userdata_live_count(h) == 0);
        CHECK(lumen_engine_userdata_session_redo(h) == 1);
        CHECK(lumen_engine_userdata_live_count(h) >= 4);
        CHECK(lumen_engine_userdata_set_profile_name(h, "Show") ==
              1);
        CHECK(lumen_engine_userdata_undo(h) == 1);
        CHECK(lumen_engine_userdata_redo(h) == 1);
        CHECK(lumen_engine_userdata_export_data(h, buf,
                                                sizeof buf) > 0);
        CHECK(std::string(buf).rfind("LUMEN-USERDATA-", 0) == 0);
        CHECK(lumen_engine_userdata_import_data(h, "garbage") == 0);
        CHECK(lumen_engine_userdata_import_policy(h, "garbage", 1) ==
              0);
        CHECK(lumen_engine_userdata_search(h, "operatore", "", "",
                                           3, 0, 0, 0, 0) == 1);
        CHECK(lumen_engine_userdata_save_search(h, "operatori") ==
              1);
        CHECK(lumen_engine_userdata_apply_saved_search(
                  h, "operatori") == 1);
        CHECK(lumen_engine_userdata_delete_saved_search(
                  h, "operatori") == 1);
        CHECK(lumen_engine_userdata_report(h, 0) == 1);
        CHECK(lumen_engine_userdata_clear_preview(h) == 0);
        CHECK(lumen_engine_userdata_preview(h) == 1);
        CHECK(lumen_engine_userdata_clear_preview(h) == 1);
        CHECK(lumen_engine_userdata_discard(h) == 1);
        CHECK(lumen_engine_userdata_captured(h) == 0);
        CHECK(lumen_engine_userdata_capture(nullptr) == 0);
        CHECK(lumen_engine_userdata_state_json(nullptr, buf,
                                               sizeof buf) == -1);
        lumen_engine_destroy(h);
    }

    {
        // Tcdata profile adopted by ShowEngine: engine-owned
        // S23.91 CueRegistry/Teach/saved searches, explicit
        // profile->live session into the declared inert
        // timecode-library catalog. No device/source/clock read,
        // no cue fired, enabled is a catalog flag and
        // programmer/playback/output untouched.
        ShowEngine e = cueLayerEngine();
        CHECK(e.tcdataProfile().name == "Default");
        CHECK(e.tcdataProfile().registry.size() == 0);
        CHECK(e.tcdataProfile().registry.templates().size() == 0);
        CHECK(e.tcdataLive().size() == 0);
        CHECK(e.tcdataProfile().registry.profile().fps_num == 30);
        CHECK(!e.tcdataCaptured());
        CHECK(!e.tcdataApply());
        CHECK(!e.tcdataRequestOutput(true));
        CHECK(e.tcdataRequestOutput(false));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.37));
        using namespace lumen::tcdata;
        CHECK(e.tcdataSetEncodeProfilePreset("ntsc2997-drop"));
        CHECK(!e.tcdataSetEncodeProfilePreset("bogus"));
        CHECK(e.tcdataSetEncodeProfile(30000, 1001, true));
        Cue open;
        open.id = "open";
        open.label = "Opening";
        open.timecode = {0, 0, 0, 0};
        open.enabled = true;
        open.tags = {"opening", "show"};
        CHECK(e.tcdataSetCue(open));
        Cue house;
        house.id = "house";
        house.label = "House half";
        house.timecode = {0, 0, 30, 15};
        house.enabled = false;
        house.tags = {"house"};
        CHECK(e.tcdataSetCue(house));
        Cue finale;
        finale.id = "finale";
        finale.label = "Finale";
        finale.timecode = {1, 0, 0, 0};
        finale.enabled = true;
        finale.tags = {"finale"};
        CHECK(e.tcdataSetCue(finale));
        Cue bad = open;
        bad.id = "bad";
        bad.timecode = {0, 1, 0, 0};  // dropped frame number
        CHECK(!e.tcdataSetCue(bad));
        CHECK(e.tcdataProfile().registry.find("bad") == nullptr);
        // Preset + user templates edit the stored profile only.
        CHECK(e.tcdataApplyTemplate("intermission", "intermission"));
        CHECK(!e.tcdataApplyTemplate("missing", "x"));
        CueTemplate tpl;
        tpl.id = "t-opening";
        tpl.name = "Opening template";
        tpl.label = "Opening";
        tpl.timecode = {0, 0, 0, 0};
        tpl.enabled = true;
        tpl.tags = {"opening"};
        CHECK(e.tcdataSetTemplate(tpl));
        CHECK(e.tcdataAddTemplateFromCue("t-finale",
                                         "Finale template",
                                         "finale"));
        CHECK(e.tcdataRenameTemplate("t-finale", "Finale tpl"));
        CHECK(e.tcdataRemoveTemplate("t-finale"));
        CHECK(e.tcdataApplyTemplate("t-opening", "open-copy"));
        CHECK(e.tcdataSetFavorite("open", true));
        CHECK(e.tcdataSetNote("open", "seed"));
        CHECK(e.tcdataSetTags("open", {"opening", "show"}));
        CHECK(!e.tcdataSetTags("open", {""}));
        CHECK(e.tcdataDuplicateCue("finale", "finale-copy"));
        CHECK(e.tcdataRenameCue("finale-copy", "encore"));
        CHECK(e.tcdataMoveCue("encore", 0));
        CHECK(e.tcdataProfile().registry.registry_order().front() ==
              "encore");
        CHECK(e.tcdataRemoveCue("encore"));
        // Locked cue refuses edit/remove/move/batch and blocks
        // encode-profile change; explicit unlock reaches it.
        CHECK(e.tcdataSetLocked("house", true));
        CHECK(!e.tcdataRemoveCue("house"));
        CHECK(!e.tcdataMoveCue("house", 0));
        CHECK(!e.tcdataSetFavorite("house", true));
        CHECK(!e.tcdataSetNote("house", "nope"));
        Cue houseEdit = house;
        houseEdit.label = "Nope";
        CHECK(!e.tcdataSetCue(houseEdit));
        CHECK(e.tcdataBatch({"open", "house", "missing"},
                            "add-tag", "live", 0));
        TcdataState ts = e.tcdataState();
        CHECK(ts.batch.changed == 1 && ts.batch.locked == 1 &&
              ts.batch.missing == 1);
        CHECK(!e.tcdataBatch({"open"}, "bogus-op", "", 0));
        CHECK(!e.tcdataSetEncodeProfilePreset("pal25"));
        CHECK(e.tcdataSetLocked("house", false));
        CHECK(e.tcdataSetNote("house", "house note"));
        // Search view + saved searches (profile-persisted).
        CHECK(e.tcdataSearch("finale", -1, "", "", {}, 2, false,
                             false, false));
        CHECK(e.tcdataStateJson().find("\"shownCues\":1") !=
              std::string::npos);
        CHECK(e.tcdataSearch("", 0, "", "", {}, 2, false, false,
                             false));
        CHECK(e.tcdataStateJson().find("\"shownCues\":1") !=
              std::string::npos);
        CHECK(e.tcdataSearch("", -1, "00:00:00;00",
                             "00:01:00;02", {}, 2, false, false,
                             false));
        CHECK(e.tcdataStateJson().find("\"shownCues\":3") !=
              std::string::npos);
        CHECK(e.tcdataSearch("", -1, "", "", {"live"}, 2, false,
                             false, false));
        CHECK(e.tcdataStateJson().find("\"shownCues\":1") !=
              std::string::npos);
        CHECK(!e.tcdataSearch("", -1, "", "", {}, 9, false,
                              false, false));
        CHECK(!e.tcdataSearch("", -1, "00:01:00;00", "", {}, 2,
                              false, false, false));
        CHECK(e.tcdataSearch("finale", -1, "", "", {}, 2, false,
                             false, false));
        CHECK(e.tcdataSaveSearch("finali"));
        CHECK(e.tcdataSearch("", -1, "", "", {}, 2, false, false,
                             false));
        CHECK(e.tcdataApplySavedSearch("finali"));
        CHECK(e.tcdataStateJson().find("\"shownCues\":1") !=
              std::string::npos);
        CHECK(e.tcdataDeleteSavedSearch("finali"));
        CHECK(!e.tcdataApplySavedSearch("missing"));
        CHECK(e.tcdataSearch("", -1, "", "", {}, 2, false, false,
                             false));
        // AI propose/preview/apply/teach: profile domain only,
        // never live automatically, no cue fired.
        CHECK(e.tcdataPropose("opening", {"opening"}, true));
        ts = e.tcdataState();
        CHECK(ts.proposal.valid);
        CHECK(e.tcdataPreviewProposal(""));
        CHECK(!e.tcdataState().previewText.empty());
        const std::string proposalId = ts.proposal.cue.id;
        CHECK(e.tcdataApplyProposal(""));
        CHECK(e.tcdataProfile().registry.find(proposalId) !=
              nullptr);
        CHECK(e.tcdataLive().size() == 0);
        CHECK(e.tcdataTeachFeedback(0));
        CHECK(e.tcdataProfile().teach.accepted == 1);
        CHECK(e.tcdataUndo());  // counters revert with profile
        CHECK(e.tcdataProfile().teach.accepted == 0);
        CHECK(e.tcdataRedo());
        CHECK(e.tcdataProfile().teach.accepted == 1);
        CHECK(e.tcdataPropose("finale", {"finale"}, false));
        CHECK(e.tcdataTeachFeedback(1));  // reject + signature
        CHECK(e.tcdataProfile().teach.rejected == 1);
        CHECK(e.tcdataProfile().teach.rejected_signatures.size() ==
              1);
        CHECK(!e.tcdataTeachFeedback(9));
        CHECK(e.tcdataReport(0));
        CHECK(e.tcdataState().reportText.find("open") !=
              std::string::npos);
        CHECK(e.tcdataReport(1));
        CHECK(e.tcdataReport(2));
        CHECK(!e.tcdataReport(9));
        // Import/export: core codec + merge policies, atomic.
        const std::string exported = e.tcdataExportData();
        CHECK(exported.rfind("LUMEN-TCDATA", 0) == 0);
        CHECK(!e.tcdataImportData("garbage"));
        CHECK(!e.tcdataImportPolicy("garbage", 1));
        CHECK(!e.tcdataImportPolicy(exported, 9));
        CHECK(e.tcdataImportPolicy(exported, 1));  // skip
        CHECK(e.tcdataState().importResult.skipped >= 1);
        // Session: capture diff profile vs empty live catalog;
        // the encode profile is the singleton profile:default
        // update row, cues/templates are add rows.
        const std::size_t recordCount =
            1 + e.tcdataProfile().registry.size() +
            e.tcdataProfile().registry.templates().size();
        CHECK(e.tcdataCapture());
        ts = e.tcdataState();
        CHECK(ts.captured && ts.hasPreview);
        CHECK(ts.entries.size() == recordCount);
        CHECK(ts.changedCount == recordCount);
        CHECK(ts.addCount == recordCount - 1 &&
              ts.updateCount == 1);
        CHECK(ts.alreadyCount == 0 && ts.staleCount == 0);
        CHECK(ts.lockedCount == 0 && ts.canApply);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.37);
        // Identical profile edit is a no-op: preview stays valid.
        CHECK(e.tcdataSetFavorite("open", true));
        CHECK(e.tcdataState().hasPreview);
        CHECK(e.tcdataState().canApply);
        // Real profile edit invalidates preview; apply refused.
        CHECK(e.tcdataSetNote("open", "edited"));
        CHECK(!e.tcdataState().hasPreview);
        CHECK(!e.tcdataApply());
        CHECK(e.tcdataLive().size() == 0);
        CHECK(e.tcdataPreview());
        CHECK(e.tcdataState().canApply);
        CHECK(e.tcdataApply());
        CHECK(e.tcdataLive().size() ==
              e.tcdataProfile().registry.size());
        CHECK(e.tcdataLive().templates().size() ==
              e.tcdataProfile().registry.templates().size());
        CHECK(e.tcdataLive().profile().drop_frame);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.37);
        ts = e.tcdataState();
        CHECK(ts.changedCount == 0 &&
              ts.alreadyCount == recordCount);
        CHECK(!ts.canApply && !e.tcdataApply());
        CHECK(e.tcdataSessionUndo());
        CHECK(e.tcdataLive().size() == 0);
        CHECK(e.tcdataLive().profile().fps_num == 30);
        CHECK(e.tcdataSessionRedo());
        CHECK(e.tcdataLive().size() ==
              e.tcdataProfile().registry.size());
        // Update row + stale guard via session snapshot restore.
        CHECK(e.tcdataPreview());
        CHECK(e.tcdataSetNote("open", "edited again"));
        CHECK(e.tcdataPreview());
        ts = e.tcdataState();
        CHECK(ts.updateCount == 1 && ts.changedCount == 1);
        CHECK(ts.canApply && ts.staleCount == 0);
        CHECK(e.tcdataSessionUndo());
        CHECK(e.tcdataSessionUndo());
        ts = e.tcdataState();
        CHECK(ts.hasPreview && ts.staleCount >= 1);
        CHECK(!ts.canApply && !e.tcdataApply());
        CHECK(e.tcdataPreview());  // recompute clears stale
        ts = e.tcdataState();
        CHECK(ts.staleCount == 0 && ts.canApply);
        CHECK(e.tcdataApply());
        // Remove row (last cue in registry order, so no order
        // shift updates on the remaining rows).
        CHECK(e.tcdataRemoveCue(proposalId));
        CHECK(e.tcdataPreview());
        ts = e.tcdataState();
        CHECK(ts.removeCount == 1 && ts.changedCount == 1);
        CHECK(e.tcdataApply());
        CHECK(e.tcdataLive().find(proposalId) == nullptr);
        // Locked-live blocks apply atomically: house locked in
        // live; unlock/edit/relock in profile must not move it.
        CHECK(e.tcdataSetLocked("house", true));
        CHECK(e.tcdataPreview());
        CHECK(e.tcdataApply());
        CHECK(e.tcdataLive().find("house")->locked);
        CHECK(e.tcdataSetLocked("house", false));
        Cue houseChanged = house;
        houseChanged.label = "Changed while live locked";
        CHECK(e.tcdataSetCue(houseChanged));
        CHECK(e.tcdataSetLocked("house", true));
        CHECK(e.tcdataPreview());
        ts = e.tcdataState();
        CHECK(ts.lockedCount == 1 && !ts.canApply);
        CHECK(!e.tcdataApply());
        CHECK(e.tcdataLive().find("house")->label !=
              "Changed while live locked");
        // Restore profile record: rows already again.
        CHECK(e.tcdataSetLocked("house", false));
        CHECK(e.tcdataSetCue(house));
        CHECK(e.tcdataSetLocked("house", true));
        CHECK(e.tcdataPreview());
        CHECK(e.tcdataState().changedCount == 0);
        // Clear/discard + profile undo domain separate.
        Cue extra = finale;
        extra.id = "extra";
        extra.label = "Extra";
        CHECK(e.tcdataSetCue(extra));
        CHECK(e.tcdataPreview());
        CHECK(e.tcdataState().addCount == 1);
        CHECK(e.tcdataClearPreview());
        CHECK(!e.tcdataClearPreview());
        CHECK(e.tcdataPreview());
        CHECK(e.tcdataDiscard());
        CHECK(!e.tcdataCaptured());
        CHECK(e.tcdataUndo());
        CHECK(e.tcdataProfile().registry.find("extra") == nullptr);
        CHECK(e.tcdataRedo());
        CHECK(e.tcdataProfile().registry.find("extra") != nullptr);
        CHECK(e.tcdataRemoveCue("extra"));
        // Diagnostics + liveStateJson carry the domain.
        const EngineDiagnostics diag = e.diagnostics();
        CHECK(diag.tcdataCueCount ==
              e.tcdataProfile().registry.size());
        CHECK(diag.tcdataTemplateCount ==
              e.tcdataProfile().registry.templates().size());
        CHECK(diag.tcdataLiveCount ==
              1 + e.tcdataLive().size() +
                  e.tcdataLive().templates().size());
        CHECK(diag.tcdataEnabledCount ==
              e.tcdataProfile().registry.stats().enabled);
        CHECK(e.liveStateJson().find("\"tcdata\"") !=
              std::string::npos);
        CHECK(e.tcdataStateJson().find("\"clockRead\":false") !=
              std::string::npos);
        CHECK(e.tcdataStateJson().find("\"cueFired\":false") !=
              std::string::npos);
        CHECK(e.tcdataStateJson().find("\"deviceRead\":false") !=
              std::string::npos);
        CHECK(e.tcdataStateJson().find(
                  "\"layer\":\"timecode-library-inert\"") !=
              std::string::npos);
        CHECK(e.tcdataStateJson().find("\"catalogOrder\":40") !=
              std::string::npos);
        CHECK(e.tcdataStateJson().find("\"rendered\":false") !=
              std::string::npos);
    }
    {
        // Tcdata persistence: profile + live catalog in SHOWEXEC,
        // session never persisted, legacy/malformed atomic.
        ShowEngine e = cueLayerEngine();
        using namespace lumen::tcdata;
        CHECK(e.tcdataSetEncodeProfilePreset("ntsc2997-drop"));
        Cue open;
        open.id = "open";
        open.label = "Opening";
        open.timecode = {0, 0, 0, 0};
        open.enabled = true;
        open.tags = {"opening"};
        CHECK(e.tcdataSetCue(open));
        CueTemplate tpl;
        tpl.id = "t-opening";
        tpl.name = "Opening template";
        tpl.label = "Opening";
        tpl.timecode = {0, 0, 0, 0};
        tpl.enabled = true;
        tpl.tags = {"opening"};
        CHECK(e.tcdataSetTemplate(tpl));
        CHECK(e.tcdataSearch("opening", -1, "", "", {}, 2, false,
                             false, false));
        CHECK(e.tcdataSaveSearch("aperture"));
        CHECK(e.tcdataTeachFeedback(0));
        CHECK(e.tcdataCapture());
        CHECK(e.tcdataApply());
        CHECK(e.tcdataLive().size() == 1);
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("tcdata 1\n") != std::string::npos);
        CHECK(codec.find("tcdata-profile ") != std::string::npos);
        ShowEngine restored = cueLayerEngine();
        CHECK(restored.executorStateDeserialize(codec).ok);
        CHECK(!restored.tcdataCaptured());
        CHECK(restored.tcdataProfile().registry.size() == 1);
        CHECK(restored.tcdataProfile().registry.templates()
                  .size() == 1);
        CHECK(restored.tcdataLive().size() == 1);
        CHECK(restored.tcdataLive().templates().size() == 1);
        CHECK(restored.tcdataProfile().registry.profile()
                  .drop_frame);
        CHECK(restored.tcdataProfile().savedSearches.size() == 1);
        CHECK(restored.tcdataProfile().teach.accepted == 1);
        // Legacy codec without tcdata lines loads empty default.
        std::string legacy;
        std::istringstream in(codec);
        std::string line;
        while (std::getline(in, line))
            if (line.rfind("tcdata", 0) != 0)
                legacy += line + "\n";
        CHECK(restored.executorStateDeserialize(legacy).ok);
        CHECK(restored.tcdataProfile().registry.size() == 0);
        CHECK(restored.tcdataProfile().registry.templates()
                  .size() == 0);
        CHECK(restored.tcdataLive().size() == 0);
        CHECK(restored.tcdataProfile().name == "Default");
        CHECK(restored.tcdataProfile().registry.profile()
                  .fps_num == 30);
        CHECK(restored.tcdataSetCue(open));
        CHECK(!restored.executorStateDeserialize(
                  legacy + "tcdata 2\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "tcdata 1\ntcdata-profile zz\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "tcdata 1\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "tcdata-profile 00\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "tcdata 1\ntcdata 1\n").ok);
        CHECK(restored.tcdataProfile().registry.size() == 1);
        // Empty profile+live round-trips via marker + snapshot.
        ShowEngine empty = cueLayerEngine();
        const std::string emptyCodec = empty.executorStateSerialize();
        CHECK(restored.executorStateDeserialize(emptyCodec).ok);
        CHECK(restored.tcdataProfile().registry.size() == 0);
        CHECK(restored.tcdataLive().size() == 0);
        // Save guard: unapplied changed preview refuses save.
        ShowEngine guard = cueLayerEngine();
        CHECK(guard.tcdataSetCue(open));
        CHECK(guard.tcdataCapture());
        const auto path = std::filesystem::temp_directory_path() /
                          "lumen-tcdata.show";
        CHECK(!guard.saveShowFile(path.string()).ok);
        CHECK(guard.tcdataApply());
        CHECK(guard.saveShowFile(path.string()).ok);
        ShowEngine loaded = cueLayerEngine();
        CHECK(loaded.loadShowFile(path.string()).ok);
        CHECK(loaded.tcdataLive().size() == 1);
        CHECK(!loaded.tcdataCaptured());
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    {
        // Tcdata C API: registry/session/undo, inert catalog.
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[262144];
        double out = 0.0;
        CHECK(lumen_engine_tcdata_captured(h) == 0);
        CHECK(lumen_engine_tcdata_apply(h) == 0);
        CHECK(lumen_engine_tcdata_set_encode_profile_preset(
                  h, "ntsc2997-drop") == 1);
        CHECK(lumen_engine_tcdata_set_cue(
                  h, "open", "Opening", "00:00:00;00", 1,
                  "opening,demo") == 1);
        CHECK(lumen_engine_tcdata_set_cue(
                  h, "bad", "Bad", "00:01:00;00", 1, "x") == 0);
        CHECK(lumen_engine_tcdata_set_template(
                  h, "t-opening", "Opening template", "Opening",
                  "00:00:00;00", 1, "opening") == 1);
        CHECK(lumen_engine_tcdata_apply_template(
                  h, "intermission", "intermission") == 1);
        CHECK(lumen_engine_tcdata_propose(h, "opening",
                                          "opening", 1) == 1);
        CHECK(lumen_engine_tcdata_preview_proposal(h, "") == 1);
        CHECK(lumen_engine_tcdata_apply_proposal(h, "") == 1);
        CHECK(lumen_engine_tcdata_teach(h, 0) == 1);
        CHECK(lumen_engine_tcdata_batch(
                  h, "add-tag", "open,missing", "live", 0) == 1);
        CHECK(lumen_engine_set_programmer(h, 11, "DIMMER", 0.37) ==
              1);
        CHECK(lumen_engine_tcdata_capture(h) == 1);
        CHECK(lumen_engine_tcdata_captured(h) == 1);
        CHECK(lumen_engine_tcdata_count(h) == 5);
        CHECK(lumen_engine_tcdata_changed_count(h) == 5);
        CHECK(lumen_engine_tcdata_stale_count(h) == 0);
        CHECK(lumen_engine_tcdata_live_count(h) == 1);
        CHECK(lumen_engine_tcdata_state_json(h, buf,
                                             sizeof buf) > 0);
        CHECK(std::string(buf).find("\"clockRead\":false") !=
              std::string::npos);
        CHECK(std::string(buf).find(
                  "\"layer\":\"timecode-library-inert\"") !=
              std::string::npos);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.tcdata > 0);
        CHECK(LUMEN_CHANGE_TCDATA == 4194304);
        // Profile edit invalidates preview via C API too.
        CHECK(lumen_engine_tcdata_set_note(h, "open", "edited") ==
              1);
        CHECK(lumen_engine_tcdata_changed_count(h) == 0);
        CHECK(lumen_engine_tcdata_apply(h) == 0);
        CHECK(lumen_engine_tcdata_preview(h) == 1);
        CHECK(lumen_engine_tcdata_apply(h) == 1);
        CHECK(lumen_engine_tcdata_live_count(h) == 5);
        CHECK(lumen_engine_programmer_value(h, 11, "DIMMER", &out) ==
                  1 &&
              out == 0.37);
        CHECK(lumen_engine_tcdata_session_undo(h) == 1);
        CHECK(lumen_engine_tcdata_live_count(h) == 1);
        CHECK(lumen_engine_tcdata_session_redo(h) == 1);
        CHECK(lumen_engine_tcdata_live_count(h) == 5);
        CHECK(lumen_engine_tcdata_set_profile_name(h, "Show") == 1);
        CHECK(lumen_engine_tcdata_undo(h) == 1);
        CHECK(lumen_engine_tcdata_redo(h) == 1);
        CHECK(lumen_engine_tcdata_export_data(h, buf,
                                              sizeof buf) > 0);
        CHECK(std::string(buf).rfind("LUMEN-TCDATA", 0) == 0);
        CHECK(lumen_engine_tcdata_import_data(h, "garbage") == 0);
        CHECK(lumen_engine_tcdata_import_policy(h, "garbage", 1) ==
              0);
        CHECK(lumen_engine_tcdata_search(h, "opening", -1, "", "",
                                         "", 2, 0, 0, 0) == 1);
        CHECK(lumen_engine_tcdata_save_search(h, "aperture") == 1);
        CHECK(lumen_engine_tcdata_apply_saved_search(
                  h, "aperture") == 1);
        CHECK(lumen_engine_tcdata_delete_saved_search(
                  h, "aperture") == 1);
        CHECK(lumen_engine_tcdata_report(h, 0) == 1);
        CHECK(lumen_engine_tcdata_request_output(h, 1) == 0);
        CHECK(lumen_engine_tcdata_request_output(h, 0) == 1);
        CHECK(lumen_engine_tcdata_clear_preview(h) == 0);
        CHECK(lumen_engine_tcdata_preview(h) == 1);
        CHECK(lumen_engine_tcdata_clear_preview(h) == 1);
        CHECK(lumen_engine_tcdata_discard(h) == 1);
        CHECK(lumen_engine_tcdata_captured(h) == 0);
        CHECK(lumen_engine_tcdata_capture(nullptr) == 0);
        CHECK(lumen_engine_tcdata_state_json(nullptr, buf,
                                             sizeof buf) == -1);
        lumen_engine_destroy(h);
    }

    {
        // Beatdata profile adopted by ShowEngine: engine-owned
        // S22.91 Catalog/Teach/saved searches, explicit
        // profile->live session into the declared inert
        // beat-library catalog. No audio device/file read or
        // analysed, no playback, programmer/playback/output
        // untouched.
        ShowEngine e = cueLayerEngine();
        CHECK(e.beatdataProfile().name == "Default");
        CHECK(e.beatdataProfile().catalog.profile_count() == 0);
        CHECK(e.beatdataProfile().catalog.presets().size() == 0);
        CHECK(e.beatdataLive().profile_count() == 0);
        CHECK(!e.beatdataCaptured());
        CHECK(!e.beatdataApply());
        CHECK(!e.beatdataRequestOutput(true));
        CHECK(e.beatdataRequestOutput(false));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.37));
        using namespace lumen::beatdata;
        CHECK(e.beatdataSetProfile("track-night", "Night Beat",
                                   "Ada Demo", 180000,
                                   {"house", "late"}, "seed"));
        CHECK(e.beatdataSetProfile("track-pulse", "Slow Pulse",
                                   "Bo Demo", 240000,
                                   {"downtempo", "late"}, "seed"));
        CHECK(e.beatdataSetProfile("track-peak", "Peak Hour",
                                   "Cy Demo", 200000, {"peak"},
                                   "seed"));
        CHECK(!e.beatdataSetProfile("bad", "Bad", "X", -1, {},
                                    ""));
        CHECK(e.beatdataProfile().catalog.find_profile("bad") ==
              nullptr);
        BeatGrid gridA;
        gridA.id = "grid-a";
        gridA.bpm = 127.5;
        gridA.beats_per_bar = 4;
        gridA.offset_ms = -10;
        gridA.confidence = 0.8;
        gridA.beat_markers_ms = {20, 493, 966};
        CHECK(e.beatdataSetGrid("track-night", gridA));
        BeatGrid gridB = gridA;
        gridB.id = "grid-b";
        gridB.bpm = 128.0;
        gridB.offset_ms = 0;
        gridB.confidence = 0.9;
        gridB.beat_markers_ms = {0, 469, 938};
        CHECK(e.beatdataSetGrid("track-night", gridB));
        BeatGrid badGrid = gridA;
        badGrid.id = "grid-bad";
        badGrid.bpm = 0;
        CHECK(!e.beatdataSetGrid("track-night", badGrid));
        CHECK(!e.beatdataSetGrid("missing", gridA));
        CHECK(e.beatdataRemoveGrid("track-night", "grid-b"));
        CHECK(!e.beatdataRemoveGrid("track-night", "grid-b"));
        // Presets edit the stored profile only.
        BeatGridPreset four;
        four.id = "four";
        four.name = "Four count";
        four.bpm = 120.0;
        four.beats_per_bar = 4;
        four.offset_ms = 0;
        four.confidence = 0.75;
        four.tags = {"steady"};
        CHECK(e.beatdataSetPreset(four));
        BeatGridPreset house128 = four;
        house128.id = "house128";
        house128.name = "House 128";
        house128.bpm = 128.0;
        house128.confidence = 0.9;
        house128.tags = {"house", "steady"};
        CHECK(e.beatdataSetPreset(house128));
        CHECK(e.beatdataApplyPreset("track-pulse", "four",
                                    "grid-main"));
        CHECK(!e.beatdataApplyPreset("track-pulse", "missing",
                                     "grid-x"));
        CHECK(e.beatdataAddPresetFromGrid("from-night", "Night",
                                          "track-night", "grid-a"));
        CHECK(e.beatdataRenamePreset("from-night", "Night tpl"));
        CHECK(e.beatdataRemovePreset("from-night"));
        CHECK(e.beatdataSetFavorite("track-night", true));
        CHECK(e.beatdataSetNote("track-night", "seed note"));
        CHECK(e.beatdataSetTags("track-night", {"house", "late"}));
        CHECK(!e.beatdataSetTags("track-night", {""}));
        CHECK(e.beatdataDuplicateProfile("track-peak",
                                         "track-peak-copy"));
        CHECK(e.beatdataRenameProfile("track-peak-copy",
                                      "track-encore"));
        CHECK(e.beatdataMoveProfile("track-encore", 0));
        CHECK(e.beatdataProfile().catalog.registry_order()
                  .front() == "track-encore");
        CHECK(e.beatdataRemoveProfile("track-encore"));
        CHECK(e.beatdataSetPresetFavorite("four", true));
        CHECK(e.beatdataSetPresetNote("four", "steady note"));
        CHECK(e.beatdataDuplicatePreset("house128", "house-copy"));
        CHECK(e.beatdataRenamePreset("house-copy", "House copy"));
        CHECK(e.beatdataMovePreset("house-copy", 0));
        CHECK(e.beatdataProfile().catalog.preset_order().front() ==
              "house-copy");
        CHECK(e.beatdataRemovePreset("house-copy"));
        // Locked profile refuses edit/remove/move/batch;
        // explicit unlock reaches it.
        CHECK(e.beatdataSetLocked("track-pulse", true));
        CHECK(!e.beatdataRemoveProfile("track-pulse"));
        CHECK(!e.beatdataMoveProfile("track-pulse", 0));
        CHECK(!e.beatdataSetFavorite("track-pulse", true));
        CHECK(!e.beatdataSetNote("track-pulse", "nope"));
        CHECK(!e.beatdataSetProfile("track-pulse", "Nope", "Bo",
                                    240000, {"downtempo"}, "x"));
        CHECK(e.beatdataBatch(
            {"track-night", "track-pulse", "missing"}, "add-tag",
            "live", 0));
        BeatdataState bs = e.beatdataState();
        CHECK(bs.batch.changed == 1 && bs.batch.locked == 1 &&
              bs.batch.missing == 1);
        CHECK(!e.beatdataBatch({"track-night"}, "bogus-op", "", 0));
        CHECK(e.beatdataSetLocked("track-pulse", false));
        CHECK(e.beatdataSetNote("track-pulse", "pulse note"));
        // Search view + saved searches (profile-persisted).
        CHECK(e.beatdataSearch("night", "", -1, -1, -1, -1, 1,
                               false, {}, false, false));
        CHECK(e.beatdataStateJson().find("\"shownProfiles\":1") !=
              std::string::npos);
        CHECK(e.beatdataSearch("", "late", -1, -1, -1, -1, 1,
                               false, {}, false, false));
        CHECK(e.beatdataStateJson().find("\"shownProfiles\":2") !=
              std::string::npos);
        CHECK(e.beatdataSearch("", "", 190000, -1, -1, -1, 1,
                               false, {}, false, false));
        CHECK(e.beatdataStateJson().find("\"shownProfiles\":2") !=
              std::string::npos);
        CHECK(e.beatdataSearch("", "", -1, -1, 121, -1, 1, false,
                               {}, false, false));
        CHECK(e.beatdataStateJson().find("\"shownProfiles\":1") !=
              std::string::npos);
        CHECK(e.beatdataSearch("", "", -1, -1, -1, -1, 1, false,
                               {"live"}, false, false));
        CHECK(e.beatdataStateJson().find("\"shownProfiles\":1") !=
              std::string::npos);
        CHECK(!e.beatdataSearch("", "", -1, -1, -1, -1, 9, false,
                                {}, false, false));
        CHECK(!e.beatdataSearch("", "", -2, -1, -1, -1, 1, false,
                                {}, false, false));
        CHECK(e.beatdataSearch("night", "", -1, -1, -1, -1, 1,
                               false, {}, false, false));
        CHECK(e.beatdataSaveSearch("notti"));
        CHECK(e.beatdataSearch("", "", -1, -1, -1, -1, 1, false,
                               {}, false, false));
        CHECK(e.beatdataApplySavedSearch("notti"));
        CHECK(e.beatdataStateJson().find("\"shownProfiles\":1") !=
              std::string::npos);
        CHECK(e.beatdataDeleteSavedSearch("notti"));
        CHECK(!e.beatdataApplySavedSearch("missing"));
        CHECK(e.beatdataSearch("", "", -1, -1, -1, -1, 1, false,
                               {}, false, false));
        // AI propose/preview/apply/teach: profile domain only,
        // never live automatically, no audio analysed/played.
        CHECK(e.beatdataPropose("peak", {"peak"}, true));
        bs = e.beatdataState();
        CHECK(bs.proposal.valid);
        CHECK(e.beatdataPreviewProposal(""));
        CHECK(!e.beatdataState().previewText.empty());
        const std::string proposalId = bs.proposal.profile.id;
        CHECK(e.beatdataApplyProposal(""));
        CHECK(e.beatdataProfile().catalog.find_profile(
                  proposalId) != nullptr);
        CHECK(e.beatdataLive().profile_count() == 0);
        CHECK(e.beatdataTeachFeedback(0));
        CHECK(e.beatdataProfile().teach.accepted == 1);
        CHECK(e.beatdataUndo());  // counters revert with profile
        CHECK(e.beatdataProfile().teach.accepted == 0);
        CHECK(e.beatdataRedo());
        CHECK(e.beatdataProfile().teach.accepted == 1);
        CHECK(e.beatdataPropose("finale", {"peak"}, false));
        CHECK(e.beatdataTeachFeedback(1));  // reject + signature
        CHECK(e.beatdataProfile().teach.rejected == 1);
        CHECK(e.beatdataProfile().teach.rejected_signatures
                  .size() == 1);
        CHECK(!e.beatdataTeachFeedback(9));
        CHECK(e.beatdataReport(0));
        CHECK(e.beatdataState().reportText.find("track-night") !=
              std::string::npos);
        CHECK(e.beatdataReport(1));
        CHECK(e.beatdataReport(2));
        CHECK(!e.beatdataReport(9));
        // Import/export: core codec + merge policies, atomic.
        const std::string exported = e.beatdataExportData();
        CHECK(exported.rfind("LUMEN_BEATDATA/2", 0) == 0);
        CHECK(!e.beatdataImportData("garbage"));
        CHECK(!e.beatdataImportProfile("garbage"));
        CHECK(!e.beatdataImportPolicy("garbage", 1));
        CHECK(!e.beatdataImportPolicy(exported, 9));
        CHECK(e.beatdataImportPolicy(exported, 1));  // skip
        CHECK(e.beatdataState().importResult.skipped >= 1);
        // Session: capture diff profile vs empty live catalog;
        // profiles/presets are add rows.
        const std::size_t recordCount =
            e.beatdataProfile().catalog.profile_count() +
            e.beatdataProfile().catalog.presets().size();
        CHECK(e.beatdataCapture());
        bs = e.beatdataState();
        CHECK(bs.captured && bs.hasPreview);
        CHECK(bs.entries.size() == recordCount);
        CHECK(bs.changedCount == recordCount);
        CHECK(bs.addCount == recordCount && bs.updateCount == 0);
        CHECK(bs.alreadyCount == 0 && bs.staleCount == 0);
        CHECK(bs.lockedCount == 0 && bs.canApply);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) ==
              0.37);
        // Identical profile edit is a no-op: preview stays valid.
        CHECK(e.beatdataSetFavorite("track-night", true));
        CHECK(e.beatdataState().hasPreview);
        CHECK(e.beatdataState().canApply);
        // Real profile edit invalidates preview; apply refused.
        CHECK(e.beatdataSetNote("track-night", "edited"));
        CHECK(!e.beatdataState().hasPreview);
        CHECK(!e.beatdataApply());
        CHECK(e.beatdataLive().profile_count() == 0);
        CHECK(e.beatdataPreview());
        CHECK(e.beatdataState().canApply);
        CHECK(e.beatdataApply());
        CHECK(e.beatdataLive().profile_count() ==
              e.beatdataProfile().catalog.profile_count());
        CHECK(e.beatdataLive().presets().size() ==
              e.beatdataProfile().catalog.presets().size());
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) ==
              0.37);
        bs = e.beatdataState();
        CHECK(bs.changedCount == 0 &&
              bs.alreadyCount == recordCount);
        CHECK(!bs.canApply && !e.beatdataApply());
        CHECK(e.beatdataSessionUndo());
        CHECK(e.beatdataLive().profile_count() == 0);
        CHECK(e.beatdataSessionRedo());
        CHECK(e.beatdataLive().profile_count() ==
              e.beatdataProfile().catalog.profile_count());
        // Update row + stale guard via session snapshot restore.
        CHECK(e.beatdataPreview());
        CHECK(e.beatdataSetNote("track-night", "edited again"));
        CHECK(e.beatdataPreview());
        bs = e.beatdataState();
        CHECK(bs.updateCount == 1 && bs.changedCount == 1);
        CHECK(bs.canApply && bs.staleCount == 0);
        CHECK(e.beatdataSessionUndo());
        CHECK(e.beatdataSessionUndo());
        bs = e.beatdataState();
        CHECK(bs.hasPreview && bs.staleCount >= 1);
        CHECK(!bs.canApply && !e.beatdataApply());
        CHECK(e.beatdataPreview());  // recompute clears stale
        bs = e.beatdataState();
        CHECK(bs.staleCount == 0 && bs.canApply);
        CHECK(e.beatdataApply());
        // Remove row (proposal profile is last in registry
        // order, so no order shift updates on remaining rows).
        CHECK(e.beatdataRemoveProfile(proposalId));
        CHECK(e.beatdataPreview());
        bs = e.beatdataState();
        CHECK(bs.removeCount == 1 && bs.changedCount == 1);
        CHECK(e.beatdataApply());
        CHECK(e.beatdataLive().find_profile(proposalId) ==
              nullptr);
        // Locked-live blocks apply atomically: track-pulse
        // locked in live; unlock/edit/relock in profile must
        // not move it.
        CHECK(e.beatdataSetLocked("track-pulse", true));
        CHECK(e.beatdataPreview());
        CHECK(e.beatdataApply());
        CHECK(e.beatdataLive().find_profile("track-pulse")
                  ->locked);
        CHECK(e.beatdataSetLocked("track-pulse", false));
        CHECK(e.beatdataSetProfile(
            "track-pulse", "Changed while live locked", "Bo Demo",
            240000, {"downtempo", "late", "steady"}, "x"));
        CHECK(e.beatdataSetLocked("track-pulse", true));
        CHECK(e.beatdataPreview());
        bs = e.beatdataState();
        CHECK(bs.lockedCount == 1 && !bs.canApply);
        CHECK(!e.beatdataApply());
        CHECK(e.beatdataLive().find_profile("track-pulse")
                  ->title != "Changed while live locked");
        // Restore profile record: rows already again.
        CHECK(e.beatdataSetLocked("track-pulse", false));
        CHECK(e.beatdataSetProfile(
            "track-pulse", "Slow Pulse", "Bo Demo", 240000,
            {"downtempo", "late", "steady"}, "pulse note"));
        CHECK(e.beatdataSetLocked("track-pulse", true));
        CHECK(e.beatdataPreview());
        CHECK(e.beatdataState().changedCount == 0);
        // Clear/discard + profile undo domain separate.
        CHECK(e.beatdataSetProfile("track-extra", "Extra",
                                   "Dee Demo", 100000, {"extra"},
                                   ""));
        CHECK(e.beatdataPreview());
        CHECK(e.beatdataState().addCount == 1);
        CHECK(e.beatdataClearPreview());
        CHECK(!e.beatdataClearPreview());
        CHECK(e.beatdataPreview());
        CHECK(e.beatdataDiscard());
        CHECK(!e.beatdataCaptured());
        CHECK(e.beatdataUndo());
        CHECK(e.beatdataProfile().catalog.find_profile(
                  "track-extra") == nullptr);
        CHECK(e.beatdataRedo());
        CHECK(e.beatdataProfile().catalog.find_profile(
                  "track-extra") != nullptr);
        CHECK(e.beatdataRemoveProfile("track-extra"));
        // Diagnostics + liveStateJson carry the domain.
        const EngineDiagnostics diag = e.diagnostics();
        CHECK(diag.beatdataProfileCount ==
              e.beatdataProfile().catalog.profile_count());
        CHECK(diag.beatdataPresetCount ==
              e.beatdataProfile().catalog.presets().size());
        CHECK(diag.beatdataLiveCount ==
              e.beatdataLive().profile_count() +
                  e.beatdataLive().presets().size());
        CHECK(diag.beatdataGridCount ==
              e.beatdataProfile().catalog.stats().grids);
        CHECK(e.liveStateJson().find("\"beatdata\"") !=
              std::string::npos);
        CHECK(e.beatdataStateJson().find(
                  "\"audioDeviceRead\":false") !=
              std::string::npos);
        CHECK(e.beatdataStateJson().find(
                  "\"analysisRun\":false") != std::string::npos);
        CHECK(e.beatdataStateJson().find(
                  "\"playbackPresent\":false") !=
              std::string::npos);
        CHECK(e.beatdataStateJson().find(
                  "\"layer\":\"beat-library-inert\"") !=
              std::string::npos);
        CHECK(e.beatdataStateJson().find("\"catalogOrder\":40") !=
              std::string::npos);
        CHECK(e.beatdataStateJson().find("\"rendered\":false") !=
              std::string::npos);
    }
    {
        // Beatdata persistence: profile + live catalog in
        // SHOWEXEC, session never persisted, legacy/malformed
        // atomic.
        ShowEngine e = cueLayerEngine();
        using namespace lumen::beatdata;
        CHECK(e.beatdataSetProfile("track-night", "Night Beat",
                                   "Ada Demo", 180000, {"house"},
                                   "seed"));
        BeatGrid gridA;
        gridA.id = "grid-a";
        gridA.bpm = 127.5;
        gridA.beats_per_bar = 4;
        gridA.offset_ms = -10;
        gridA.confidence = 0.8;
        gridA.beat_markers_ms = {20, 493, 966};
        CHECK(e.beatdataSetGrid("track-night", gridA));
        BeatGridPreset four;
        four.id = "four";
        four.name = "Four count";
        four.bpm = 120.0;
        four.beats_per_bar = 4;
        four.confidence = 0.75;
        four.tags = {"steady"};
        CHECK(e.beatdataSetPreset(four));
        CHECK(e.beatdataSearch("night", "", -1, -1, -1, -1, 1,
                               false, {}, false, false));
        CHECK(e.beatdataSaveSearch("notti"));
        CHECK(e.beatdataTeachFeedback(0));
        CHECK(e.beatdataCapture());
        CHECK(e.beatdataApply());
        CHECK(e.beatdataLive().profile_count() == 1);
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("beatdata 1\n") != std::string::npos);
        CHECK(codec.find("beatdata-profile ") !=
              std::string::npos);
        ShowEngine restored = cueLayerEngine();
        CHECK(restored.executorStateDeserialize(codec).ok);
        CHECK(!restored.beatdataCaptured());
        CHECK(restored.beatdataProfile().catalog.profile_count() ==
              1);
        CHECK(restored.beatdataProfile().catalog.presets()
                  .size() == 1);
        CHECK(restored.beatdataLive().profile_count() == 1);
        CHECK(restored.beatdataLive().presets().size() == 1);
        CHECK(restored.beatdataProfile().savedSearches.size() ==
              1);
        CHECK(restored.beatdataProfile().teach.accepted == 1);
        // Legacy codec without beatdata lines loads empty
        // default.
        std::string legacy;
        std::istringstream in(codec);
        std::string line;
        while (std::getline(in, line))
            if (line.rfind("beatdata", 0) != 0)
                legacy += line + "\n";
        CHECK(restored.executorStateDeserialize(legacy).ok);
        CHECK(restored.beatdataProfile().catalog.profile_count() ==
              0);
        CHECK(restored.beatdataProfile().catalog.presets()
                  .size() == 0);
        CHECK(restored.beatdataLive().profile_count() == 0);
        CHECK(restored.beatdataProfile().name == "Default");
        CHECK(restored.beatdataSetProfile(
            "track-night", "Night Beat", "Ada Demo", 180000,
            {"house"}, "seed"));
        CHECK(!restored.executorStateDeserialize(
                  legacy + "beatdata 2\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "beatdata 1\nbeatdata-profile zz\n")
                  .ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "beatdata 1\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "beatdata-profile 00\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "beatdata 1\nbeatdata 1\n").ok);
        CHECK(restored.beatdataProfile().catalog.profile_count() ==
              1);
        // Empty profile+live round-trips via marker + snapshot.
        ShowEngine empty = cueLayerEngine();
        const std::string emptyCodec =
            empty.executorStateSerialize();
        CHECK(restored.executorStateDeserialize(emptyCodec).ok);
        CHECK(restored.beatdataProfile().catalog.profile_count() ==
              0);
        CHECK(restored.beatdataLive().profile_count() == 0);
        // Save guard: unapplied changed preview refuses save.
        ShowEngine guard = cueLayerEngine();
        CHECK(guard.beatdataSetProfile(
            "track-night", "Night Beat", "Ada Demo", 180000,
            {"house"}, "seed"));
        CHECK(guard.beatdataCapture());
        const auto path = std::filesystem::temp_directory_path() /
                          "lumen-beatdata.show";
        CHECK(!guard.saveShowFile(path.string()).ok);
        CHECK(guard.beatdataApply());
        CHECK(guard.saveShowFile(path.string()).ok);
        ShowEngine loaded = cueLayerEngine();
        CHECK(loaded.loadShowFile(path.string()).ok);
        CHECK(loaded.beatdataLive().profile_count() == 1);
        CHECK(!loaded.beatdataCaptured());
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    {
        // Beatdata C API: catalog/session/undo, inert catalog.
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[262144];
        double out = 0.0;
        CHECK(lumen_engine_beatdata_captured(h) == 0);
        CHECK(lumen_engine_beatdata_apply(h) == 0);
        CHECK(lumen_engine_beatdata_set_profile(
                  h, "track-night", "Night Beat", "Ada Demo",
                  180000, "house,late", "seed") == 1);
        CHECK(lumen_engine_beatdata_set_grid(
                  h, "track-night", "grid-a", 127.5, 4, -10, 0.8,
                  "20,493,966") == 1);
        CHECK(lumen_engine_beatdata_set_grid(
                  h, "track-night", "grid-bad", 0, 4, 0, 0.8,
                  "") == 0);
        CHECK(lumen_engine_beatdata_set_preset(
                  h, "four", "Four count", 120.0, 4, 0, 0.75,
                  "steady") == 1);
        CHECK(lumen_engine_beatdata_apply_preset(
                  h, "track-night", "four", "grid-preset") == 1);
        CHECK(lumen_engine_beatdata_propose(h, "peak", "peak",
                                            1) == 1);
        CHECK(lumen_engine_beatdata_preview_proposal(h, "") == 1);
        CHECK(lumen_engine_beatdata_apply_proposal(h, "") == 1);
        CHECK(lumen_engine_beatdata_teach(h, 0) == 1);
        CHECK(lumen_engine_beatdata_batch(
                  h, "add-tag", "track-night,missing", "live",
                  0) == 1);
        CHECK(lumen_engine_set_programmer(h, 11, "DIMMER", 0.37) ==
              1);
        CHECK(lumen_engine_beatdata_capture(h) == 1);
        CHECK(lumen_engine_beatdata_captured(h) == 1);
        CHECK(lumen_engine_beatdata_count(h) == 3);
        CHECK(lumen_engine_beatdata_changed_count(h) == 3);
        CHECK(lumen_engine_beatdata_stale_count(h) == 0);
        CHECK(lumen_engine_beatdata_live_count(h) == 0);
        CHECK(lumen_engine_beatdata_state_json(h, buf,
                                               sizeof buf) > 0);
        CHECK(std::string(buf).find(
                  "\"audioDeviceRead\":false") !=
              std::string::npos);
        CHECK(std::string(buf).find(
                  "\"layer\":\"beat-library-inert\"") !=
              std::string::npos);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.beatdata > 0);
        CHECK(LUMEN_CHANGE_BEATDATA == 8388608);
        // Profile edit invalidates preview via C API too.
        CHECK(lumen_engine_beatdata_set_note(h, "track-night",
                                             "edited") == 1);
        CHECK(lumen_engine_beatdata_changed_count(h) == 0);
        CHECK(lumen_engine_beatdata_apply(h) == 0);
        CHECK(lumen_engine_beatdata_preview(h) == 1);
        CHECK(lumen_engine_beatdata_apply(h) == 1);
        CHECK(lumen_engine_beatdata_live_count(h) == 3);
        CHECK(lumen_engine_programmer_value(h, 11, "DIMMER",
                                            &out) == 1 &&
              out == 0.37);
        CHECK(lumen_engine_beatdata_session_undo(h) == 1);
        CHECK(lumen_engine_beatdata_live_count(h) == 0);
        CHECK(lumen_engine_beatdata_session_redo(h) == 1);
        CHECK(lumen_engine_beatdata_live_count(h) == 3);
        CHECK(lumen_engine_beatdata_set_profile_name(h, "Show") ==
              1);
        CHECK(lumen_engine_beatdata_undo(h) == 1);
        CHECK(lumen_engine_beatdata_redo(h) == 1);
        CHECK(lumen_engine_beatdata_export_data(h, buf,
                                                sizeof buf) > 0);
        CHECK(std::string(buf).rfind("LUMEN_BEATDATA/2", 0) == 0);
        CHECK(lumen_engine_beatdata_import_data(h, "garbage") ==
              0);
        CHECK(lumen_engine_beatdata_import_profile(h, "garbage") ==
              0);
        CHECK(lumen_engine_beatdata_import_policy(h, "garbage",
                                                  1) == 0);
        CHECK(lumen_engine_beatdata_search(h, "night", "", -1, -1,
                                           -1, -1, 1, 0, "", 0,
                                           0) == 1);
        CHECK(lumen_engine_beatdata_save_search(h, "notti") == 1);
        CHECK(lumen_engine_beatdata_apply_saved_search(
                  h, "notti") == 1);
        CHECK(lumen_engine_beatdata_delete_saved_search(
                  h, "notti") == 1);
        CHECK(lumen_engine_beatdata_report(h, 0) == 1);
        CHECK(lumen_engine_beatdata_request_output(h, 1) == 0);
        CHECK(lumen_engine_beatdata_request_output(h, 0) == 1);
        CHECK(lumen_engine_beatdata_clear_preview(h) == 0);
        CHECK(lumen_engine_beatdata_preview(h) == 1);
        CHECK(lumen_engine_beatdata_clear_preview(h) == 1);
        CHECK(lumen_engine_beatdata_discard(h) == 1);
        CHECK(lumen_engine_beatdata_captured(h) == 0);
        CHECK(lumen_engine_beatdata_capture(nullptr) == 0);
        CHECK(lumen_engine_beatdata_state_json(nullptr, buf,
                                               sizeof buf) == -1);
        lumen_engine_destroy(h);
    }

    {
        // Cmddata profile adopted by ShowEngine: engine-owned
        // S10.91 text library/Teach/saved searches, explicit
        // profile->live session into the declared inert
        // command-library. No line executed, no credential
        // stored, programmer/playback/output untouched.
        ShowEngine e = cueLayerEngine();
        CHECK(e.cmddataProfile().name == "Default");
        CHECK(e.cmddataProfile().library.name == "Default");
        CHECK(e.cmddataProfile().library.commands.empty());
        CHECK(e.cmddataLive().commands.empty());
        CHECK(!e.cmddataCaptured());
        CHECK(!e.cmddataApply());
        CHECK(!e.cmddataRequestOutput(true));
        CHECK(e.cmddataRequestOutput(false));
        CHECK(e.setProgrammerAttribute(11, "DIMMER", 0.37));
        CHECK(e.cmddataSetProfileName("SeedDemoCmd"));
        CHECK(!e.cmddataSetProfileName("bad name"));
        CHECK(e.cmddataSetCommand("echo", "Mostra testo (demo)"));
        CHECK(e.cmddataSetCommand("note", "Nota operatore"));
        CHECK(e.cmddataSetCommand("set", "Imposta attributo"));
        CHECK(e.cmddataSetCommand("wait", "Attesa secondi"));
        CHECK(!e.cmddataSetCommand("bad name", "x"));
        CHECK(!e.cmddataSetCommand("secretcmd", "password=hunter2"));
        CHECK(e.cmddataProfile().library.commands.size() == 4);
        CHECK(e.cmddataSetMacro("inner", "Un passo", {"set $1"}));
        CHECK(e.cmddataSetMacro(
            "warmup", "Riscaldamento",
            {"inner dimmer", "echo warm", "wait 2"}));
        CHECK(!e.cmddataSetMacro("empty", "x", {}));
        CHECK(!e.cmddataSetMacro("leak", "x", {"echo token=abc"}));
        CHECK(!e.cmddataSetMacro("echo", "shared name", {"note x"}));
        CHECK(e.cmddataSetPreset("starter", "Avvio",
                                 {"warmup", "note pronto"}));
        CHECK(e.cmddataSetPreset("quiet", "Quieto",
                                 {"set dimmer", "echo quiet"}));
        CHECK(e.cmddataSetTemplate("greeting", "Saluto",
                                   "echo ${who}"));
        CHECK(e.cmddataSetTemplate("setattr", "Imposta",
                                   "set ${attr} ${value}"));
        CHECK(!e.cmddataSetTemplate("blank", "x", "  "));
        // Referenced command/macro removal refused.
        CHECK(!e.cmddataRemoveCommand("echo"));
        CHECK(!e.cmddataRemoveMacro("warmup"));
        CHECK(!e.cmddataRemoveCommand("missing"));
        // Expand/render preview only.
        CHECK(e.cmddataExpandPreset("starter"));
        CHECK(e.cmddataState().expansion.size() == 4);
        CHECK(e.cmddataState().expansionSource == "preset starter");
        CHECK(e.cmddataExpandScript("warmup"));
        CHECK(e.cmddataState().expansion.size() == 3);
        CHECK(!e.cmddataExpandScript("echo token=abc"));
        CHECK(!e.cmddataExpandScript("nosuchmacro x"));
        CHECK(e.cmddataRenderTemplate("greeting", "who=Ada"));
        CHECK(e.cmddataState().renderText == "echo Ada");
        CHECK(!e.cmddataRenderTemplate("greeting", "who"));
        CHECK(!e.cmddataRenderTemplate("missing", "who=Ada"));
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.37);
        // Depth meta: favorite/note/tags/move/rename/duplicate.
        CHECK(e.cmddataSetFavorite(0, "echo", true));
        CHECK(e.cmddataSetTags(0, "echo", {"demo", "look"}));
        CHECK(e.cmddataSetNote(1, "warmup", "seed note"));
        CHECK(!e.cmddataSetNote(1, "warmup", "api_key=xyz"));
        CHECK(!e.cmddataSetLocked(9, "echo", true));
        CHECK(e.cmddataDuplicateEntry(3, "greeting",
                                      "greeting-copy"));
        CHECK(e.cmddataRenameEntry(3, "greeting-copy",
                                   "greeting2"));
        CHECK(e.cmddataMoveEntry(3, "greeting2", 0));
        CHECK(cmddata::registry_order(e.cmddataProfile().library)
                  .front() == "template:greeting2");
        CHECK(e.cmddataRemoveTemplate("greeting2"));
        CHECK(e.cmddataAddPresetFromMacro("from-warmup", "warmup"));
        CHECK(e.cmddataRemovePreset("from-warmup"));
        CHECK(e.cmddataAddTemplateFromPreset("from-starter",
                                             "starter"));
        CHECK(e.cmddataRemoveTemplate("from-starter"));
        // Rename command rewrites invoking macro lines.
        CHECK(e.cmddataRenameEntry(0, "wait", "pause"));
        bool rewritten = false;
        for (const auto& m : e.cmddataProfile().library.macros)
            if (m.name == "warmup")
                rewritten = m.lines.size() == 3 &&
                            m.lines[2] == "pause 2";
        CHECK(rewritten);
        CHECK(e.cmddataRenameEntry(0, "pause", "wait"));
        // Locked entry refuses edit/remove/move/batch;
        // explicit unlock reaches it.
        CHECK(e.cmddataSetLocked(2, "quiet", true));
        CHECK(!e.cmddataRemovePreset("quiet"));
        CHECK(!e.cmddataSetPreset("quiet", "Nope", {"note x"}));
        // Favorite is metadata-only in core semantics and
        // stays allowed on a locked entry; edit/remove/
        // move/batch above refuse.
        CHECK(e.cmddataSetFavorite(2, "quiet", true));
        CHECK(e.cmddataSetFavorite(2, "quiet", false));
        CHECK(e.cmddataBatch(
            {"command:echo", "preset:quiet", "macro:missing"},
            "add-tag", "live", 0));
        CmddataState cs = e.cmddataState();
        CHECK(cs.batch.changed == 1 && cs.batch.locked == 1 &&
              cs.batch.missing == 1);
        CHECK(!e.cmddataBatch({"command:echo"}, "bogus-op", "", 0));
        CHECK(e.cmddataSetLocked(2, "quiet", false));
        // Search view + saved searches (profile-persisted).
        CHECK(e.cmddataSearch("warm", -1, 3, {}, false, false));
        CHECK(e.cmddataStateJson().find("\"shownEntries\":1") !=
              std::string::npos);
        CHECK(e.cmddataSearch("", 0, 3, {}, false, false));
        CHECK(e.cmddataStateJson().find("\"shownEntries\":4") !=
              std::string::npos);
        CHECK(e.cmddataSearch("", -1, 3, {"live"}, false, false));
        CHECK(e.cmddataStateJson().find("\"shownEntries\":1") !=
              std::string::npos);
        CHECK(!e.cmddataSearch("", 9, 3, {}, false, false));
        CHECK(!e.cmddataSearch("", -1, 9, {}, false, false));
        CHECK(e.cmddataSearch("warm", -1, 3, {}, false, false));
        CHECK(e.cmddataSaveSearch("caldi"));
        CHECK(e.cmddataSearch("", -1, 3, {}, false, false));
        CHECK(e.cmddataApplySavedSearch("caldi"));
        CHECK(e.cmddataStateJson().find("\"shownEntries\":1") !=
              std::string::npos);
        CHECK(e.cmddataDeleteSavedSearch("caldi"));
        CHECK(!e.cmddataApplySavedSearch("missing"));
        CHECK(e.cmddataSearch("", -1, 3, {}, false, false));
        // AI propose/preview/apply/teach: profile domain only,
        // never live automatically, lines never executed.
        CHECK(e.cmddataPropose("warmup", {"demo"}, true));
        cs = e.cmddataState();
        CHECK(cs.proposal.valid);
        const std::string proposalName = cs.proposal.macro.name;
        CHECK(e.cmddataPreviewProposal(proposalName));
        CHECK(!e.cmddataPreviewProposal("wrong-name"));
        CHECK(e.cmddataApplyProposal(proposalName));
        CHECK(!e.cmddataApplyProposal(proposalName));
        CHECK(e.cmddataLive().macros.empty());
        CHECK(e.cmddataTeachFeedback(0));
        CHECK(e.cmddataProfile().teach.accepted == 1);
        CHECK(e.cmddataUndo());
        CHECK(e.cmddataProfile().teach.accepted == 0);
        CHECK(e.cmddataRedo());
        CHECK(e.cmddataProfile().teach.accepted == 1);
        CHECK(e.cmddataPropose("finale", {"demo"}, false));
        CHECK(e.cmddataTeachFeedback(1));
        CHECK(e.cmddataProfile().teach.rejected == 1);
        CHECK(e.cmddataProfile().teach.rejected_signatures
                  .size() == 1);
        CHECK(!e.cmddataTeachFeedback(9));
        CHECK(e.cmddataReport(0));
        CHECK(e.cmddataState().reportText.find("warmup") !=
              std::string::npos);
        CHECK(e.cmddataReport(1));
        CHECK(e.cmddataReport(2));
        CHECK(!e.cmddataReport(9));
        // Import/export: core codec + merge policies, atomic.
        const std::string exported = e.cmddataExportData();
        CHECK(exported.rfind("LUMEN-CMD-PROFILE\t2", 0) == 0);
        CHECK(!e.cmddataImportData("garbage"));
        CHECK(!e.cmddataImportProfile("garbage"));
        CHECK(!e.cmddataImportPolicy("garbage", 1));
        CHECK(!e.cmddataImportPolicy(exported, 9));
        CHECK(e.cmddataImportPolicy(exported, 1));  // skip
        CHECK(e.cmddataState().importResult.skipped >= 1);
        // Core snapshot records (x-teach/x-search) import
        // atomically with the catalog.
        const std::string withRecords =
            exported +
            "x-teach\t5\t2\t1\t1\tsig-one\n"
            "x-search\tcaldi\twarm\t-1\t3\t\t0\t0\n";
        CHECK(e.cmddataImportData(withRecords));
        CHECK(e.cmddataProfile().teach.accepted == 5);
        CHECK(e.cmddataProfile().savedSearches.size() == 1);
        CHECK(!e.cmddataImportData(exported +
                                   "x-search\tbad\n"));
        CHECK(e.cmddataProfile().teach.accepted == 5);
        // Session: capture diff profile vs empty live library;
        // profile:default singleton (name+order) is an update
        // row, entries are add rows.
        const std::size_t entryCount =
            e.cmddataProfile().library.commands.size() +
            e.cmddataProfile().library.macros.size() +
            e.cmddataProfile().library.presets.size() +
            e.cmddataProfile().library.templates.size();
        CHECK(e.cmddataCapture());
        cs = e.cmddataState();
        CHECK(cs.captured && cs.hasPreview);
        CHECK(cs.entries.size() == entryCount + 1);
        CHECK(cs.changedCount == entryCount + 1);
        CHECK(cs.addCount == entryCount && cs.updateCount == 1);
        CHECK(cs.alreadyCount == 0 && cs.staleCount == 0);
        CHECK(cs.lockedCount == 0 && cs.canApply);
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.37);
        // Identical profile edit is a no-op: preview stays.
        CHECK(e.cmddataSetFavorite(0, "echo", true));
        CHECK(e.cmddataState().hasPreview);
        CHECK(e.cmddataState().canApply);
        // Real profile edit invalidates preview; apply refused.
        CHECK(e.cmddataSetNote(1, "warmup", "edited"));
        CHECK(!e.cmddataState().hasPreview);
        CHECK(!e.cmddataApply());
        CHECK(e.cmddataLive().macros.empty());
        CHECK(e.cmddataPreview());
        CHECK(e.cmddataState().canApply);
        CHECK(e.cmddataApply());
        CHECK(e.cmddataLive().commands.size() ==
              e.cmddataProfile().library.commands.size());
        CHECK(e.cmddataLive().name == "SeedDemoCmd");
        CHECK(e.programmerValue(11, "DIMMER").value_or(-1) == 0.37);
        cs = e.cmddataState();
        CHECK(cs.changedCount == 0 &&
              cs.alreadyCount == entryCount + 1);
        CHECK(!cs.canApply && !e.cmddataApply());
        CHECK(e.cmddataSessionUndo());
        CHECK(e.cmddataLive().commands.empty());
        CHECK(e.cmddataSessionRedo());
        CHECK(e.cmddataLive().commands.size() ==
              e.cmddataProfile().library.commands.size());
        // Update row + stale guard via session snapshot restore.
        CHECK(e.cmddataPreview());
        CHECK(e.cmddataSetNote(1, "warmup", "edited again"));
        CHECK(e.cmddataPreview());
        cs = e.cmddataState();
        CHECK(cs.updateCount == 1 && cs.changedCount == 1);
        CHECK(cs.canApply && cs.staleCount == 0);
        CHECK(e.cmddataSessionUndo());
        CHECK(e.cmddataSessionUndo());
        cs = e.cmddataState();
        CHECK(cs.hasPreview && cs.staleCount >= 1);
        CHECK(!cs.canApply && !e.cmddataApply());
        CHECK(e.cmddataPreview());
        cs = e.cmddataState();
        CHECK(cs.staleCount == 0 && cs.canApply);
        CHECK(e.cmddataApply());
        // Remove row + profile:default order update row.
        CHECK(e.cmddataSetTemplate("extra", "Extra", "note extra"));
        CHECK(e.cmddataPreview());
        CHECK(e.cmddataApply());
        CHECK(e.cmddataRemoveTemplate("extra"));
        CHECK(e.cmddataPreview());
        cs = e.cmddataState();
        CHECK(cs.removeCount == 1 && cs.updateCount == 1);
        CHECK(cs.changedCount == 2);
        CHECK(e.cmddataApply());
        CHECK(e.cmddataLive().templates.size() ==
              e.cmddataProfile().library.templates.size());
        // Locked-live blocks apply atomically.
        CHECK(e.cmddataSetLocked(2, "quiet", true));
        CHECK(e.cmddataPreview());
        CHECK(e.cmddataApply());
        CHECK(e.cmddataSetLocked(2, "quiet", false));
        CHECK(e.cmddataSetPreset("quiet", "Changed live locked",
                                 {"note quiet"}));
        CHECK(e.cmddataSetLocked(2, "quiet", true));
        CHECK(e.cmddataPreview());
        cs = e.cmddataState();
        CHECK(cs.lockedCount == 1 && !cs.canApply);
        CHECK(!e.cmddataApply());
        bool liveQuietKept = false;
        for (const auto& p : e.cmddataLive().presets)
            if (p.name == "quiet")
                liveQuietKept = p.description == "Quieto";
        CHECK(liveQuietKept);
        // Restore profile record: rows already again.
        CHECK(e.cmddataSetLocked(2, "quiet", false));
        CHECK(e.cmddataSetPreset("quiet", "Quieto",
                                 {"set dimmer", "echo quiet"}));
        CHECK(e.cmddataSetLocked(2, "quiet", true));
        CHECK(e.cmddataPreview());
        CHECK(e.cmddataState().changedCount == 0);
        // Clear/discard + profile undo domain separate.
        CHECK(e.cmddataSetCommand("extra", "Extra command"));
        CHECK(e.cmddataPreview());
        CHECK(e.cmddataState().addCount == 1);
        CHECK(e.cmddataClearPreview());
        CHECK(!e.cmddataClearPreview());
        CHECK(e.cmddataPreview());
        CHECK(e.cmddataDiscard());
        CHECK(!e.cmddataCaptured());
        CHECK(e.cmddataUndo());
        CHECK(e.cmddataProfile().library.commands.size() ==
              entryCount - e.cmddataProfile().library.macros.size() -
                  e.cmddataProfile().library.presets.size() -
                  e.cmddataProfile().library.templates.size());
        CHECK(e.cmddataRedo());
        CHECK(e.cmddataRemoveCommand("extra"));
        // Diagnostics + liveStateJson carry the domain.
        const EngineDiagnostics diag = e.diagnostics();
        CHECK(diag.cmddataCommandCount ==
              e.cmddataProfile().library.commands.size());
        CHECK(diag.cmddataMacroCount ==
              e.cmddataProfile().library.macros.size());
        CHECK(diag.cmddataLiveCount ==
              e.cmddataLive().commands.size() +
                  e.cmddataLive().macros.size() +
                  e.cmddataLive().presets.size() +
                  e.cmddataLive().templates.size());
        CHECK(e.liveStateJson().find("\"cmddata\"") !=
              std::string::npos);
        CHECK(e.cmddataStateJson().find("\"executed\":false") !=
              std::string::npos);
        CHECK(e.cmddataStateJson().find(
                  "\"credentialsStored\":false") !=
              std::string::npos);
        CHECK(e.cmddataStateJson().find(
                  "\"layer\":\"command-library-inert\"") !=
              std::string::npos);
        CHECK(e.cmddataStateJson().find("\"catalogOrder\":40") !=
              std::string::npos);
        CHECK(e.cmddataStateJson().find("\"rendered\":false") !=
              std::string::npos);
    }
    {
        // Undo caps: profile and session domains cap 32.
        ShowEngine e = cueLayerEngine();
        CHECK(e.cmddataSetCommand("echo", "demo"));
        for (int i = 0; i < 40; ++i)
            CHECK(e.cmddataSetNote(0, "echo",
                                   "note " + std::to_string(i)));
        int undos = 0;
        while (e.cmddataUndo()) ++undos;
        CHECK(undos == 32);
        ShowEngine s = cueLayerEngine();
        for (int i = 0; i < 40; ++i) CHECK(s.cmddataCapture());
        int sessionUndos = 0;
        while (s.cmddataSessionUndo()) ++sessionUndos;
        CHECK(sessionUndos == 32);
    }
    {
        // Cmddata persistence: profile + live library in
        // SHOWEXEC, session never persisted, legacy/malformed
        // atomic, save guard on unapplied preview.
        ShowEngine e = cueLayerEngine();
        CHECK(e.cmddataSetCommand("echo", "demo"));
        CHECK(e.cmddataSetMacro("warmup", "demo", {"echo warm"}));
        CHECK(e.cmddataSearch("warm", -1, 3, {}, false, false));
        CHECK(e.cmddataSaveSearch("caldi"));
        CHECK(e.cmddataPropose("warmup", {}, false));
        CHECK(e.cmddataTeachFeedback(0));
        CHECK(e.cmddataCapture());
        CHECK(e.cmddataApply());
        CHECK(e.cmddataLive().commands.size() == 1);
        const std::string codec = e.executorStateSerialize();
        CHECK(codec.find("cmddata 1\n") != std::string::npos);
        CHECK(codec.find("cmddata-profile ") != std::string::npos);
        ShowEngine restored = cueLayerEngine();
        CHECK(restored.executorStateDeserialize(codec).ok);
        CHECK(!restored.cmddataCaptured());
        CHECK(restored.cmddataProfile().library.commands.size() ==
              1);
        CHECK(restored.cmddataLive().commands.size() == 1);
        CHECK(restored.cmddataProfile().savedSearches.size() == 1);
        CHECK(restored.cmddataProfile().teach.accepted == 1);
        std::string legacy;
        std::istringstream in(codec);
        std::string line;
        while (std::getline(in, line))
            if (line.rfind("cmddata", 0) != 0)
                legacy += line + "\n";
        CHECK(restored.executorStateDeserialize(legacy).ok);
        CHECK(restored.cmddataProfile().library.commands.empty());
        CHECK(restored.cmddataLive().commands.empty());
        CHECK(restored.cmddataProfile().name == "Default");
        CHECK(restored.cmddataSetCommand("echo", "demo"));
        CHECK(!restored.executorStateDeserialize(
                  legacy + "cmddata 2\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "cmddata 1\ncmddata-profile zz\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "cmddata 1\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "cmddata-profile 00\n").ok);
        CHECK(!restored.executorStateDeserialize(
                  legacy + "cmddata 1\ncmddata 1\n").ok);
        CHECK(restored.cmddataProfile().library.commands.size() ==
              1);
        ShowEngine empty = cueLayerEngine();
        CHECK(restored.executorStateDeserialize(
                  empty.executorStateSerialize()).ok);
        CHECK(restored.cmddataProfile().library.commands.empty());
        ShowEngine guard = cueLayerEngine();
        CHECK(guard.cmddataSetCommand("echo", "demo"));
        CHECK(guard.cmddataCapture());
        const auto path = std::filesystem::temp_directory_path() /
                          "lumen-cmddata.show";
        CHECK(!guard.saveShowFile(path.string()).ok);
        CHECK(guard.cmddataApply());
        CHECK(guard.saveShowFile(path.string()).ok);
        ShowEngine loaded = cueLayerEngine();
        CHECK(loaded.loadShowFile(path.string()).ok);
        CHECK(loaded.cmddataLive().commands.size() == 1);
        CHECK(!loaded.cmddataCaptured());
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    {
        // Cmddata C API: library/session/undo, inert layer.
        LumenEngine* h = lumen_engine_create_demo();
        CHECK(h != nullptr);
        char buf[262144];
        double out = 0.0;
        CHECK(lumen_engine_cmddata_captured(h) == 0);
        CHECK(lumen_engine_cmddata_apply(h) == 0);
        CHECK(lumen_engine_cmddata_set_profile_name(
                  h, "SeedDemoCmd") == 1);
        CHECK(lumen_engine_cmddata_set_command(
                  h, "echo", "demo") == 1);
        CHECK(lumen_engine_cmddata_set_command(
                  h, "set", "demo") == 1);
        CHECK(lumen_engine_cmddata_set_macro(
                  h, "warmup", "demo", "set dimmer\necho warm") ==
              1);
        CHECK(lumen_engine_cmddata_set_macro(
                  h, "leak", "x", "echo token=abc") == 0);
        CHECK(lumen_engine_cmddata_set_preset(
                  h, "starter", "demo", "warmup") == 1);
        CHECK(lumen_engine_cmddata_expand_preset(h, "starter") ==
              1);
        CHECK(lumen_engine_cmddata_set_template(
                  h, "greeting", "demo", "echo ${who}") == 1);
        CHECK(lumen_engine_cmddata_render_template(
                  h, "greeting", "who=Ada") == 1);
        CHECK(lumen_engine_cmddata_propose(h, "warmup", "demo",
                                           1) == 1);
        CHECK(lumen_engine_cmddata_preview_proposal(h, "") == 1);
        CHECK(lumen_engine_cmddata_apply_proposal(h, "") == 1);
        CHECK(lumen_engine_cmddata_teach(h, 0) == 1);
        CHECK(lumen_engine_cmddata_batch(
                  h, "add-tag", "command:echo,macro:missing",
                  "live", 0) == 1);
        CHECK(lumen_engine_set_programmer(h, 11, "DIMMER", 0.37) ==
              1);
        CHECK(lumen_engine_cmddata_capture(h) == 1);
        CHECK(lumen_engine_cmddata_captured(h) == 1);
        CHECK(lumen_engine_cmddata_count(h) == 7);
        CHECK(lumen_engine_cmddata_changed_count(h) == 7);
        CHECK(lumen_engine_cmddata_stale_count(h) == 0);
        CHECK(lumen_engine_cmddata_live_count(h) == 0);
        CHECK(lumen_engine_cmddata_state_json(h, buf,
                                              sizeof buf) > 0);
        CHECK(std::string(buf).find("\"executed\":false") !=
              std::string::npos);
        CHECK(std::string(buf).find(
                  "\"layer\":\"command-library-inert\"") !=
              std::string::npos);
        LumenVersions v{};
        CHECK(lumen_engine_versions(h, &v) == 1 && v.cmddata > 0);
        CHECK(LUMEN_CHANGE_CMDDATA == 16777216);
        CHECK(lumen_engine_cmddata_set_note(h, 1, "warmup",
                                            "edited") == 1);
        CHECK(lumen_engine_cmddata_changed_count(h) == 0);
        CHECK(lumen_engine_cmddata_apply(h) == 0);
        CHECK(lumen_engine_cmddata_preview(h) == 1);
        CHECK(lumen_engine_cmddata_apply(h) == 1);
        CHECK(lumen_engine_cmddata_live_count(h) == 6);
        CHECK(lumen_engine_programmer_value(h, 11, "DIMMER",
                                            &out) == 1 &&
              out == 0.37);
        CHECK(lumen_engine_cmddata_session_undo(h) == 1);
        CHECK(lumen_engine_cmddata_live_count(h) == 0);
        CHECK(lumen_engine_cmddata_session_redo(h) == 1);
        CHECK(lumen_engine_cmddata_live_count(h) == 6);
        CHECK(lumen_engine_cmddata_undo(h) == 1);
        CHECK(lumen_engine_cmddata_redo(h) == 1);
        CHECK(lumen_engine_cmddata_export_data(h, buf,
                                               sizeof buf) > 0);
        CHECK(std::string(buf).rfind("LUMEN-CMD-PROFILE\t2", 0) ==
              0);
        CHECK(lumen_engine_cmddata_import_data(h, "garbage") == 0);
        CHECK(lumen_engine_cmddata_import_profile(h, "garbage") ==
              0);
        CHECK(lumen_engine_cmddata_import_policy(h, "garbage", 1) ==
              0);
        CHECK(lumen_engine_cmddata_search(h, "warm", -1, 3, "", 0,
                                          0) == 1);
        CHECK(lumen_engine_cmddata_save_search(h, "caldi") == 1);
        CHECK(lumen_engine_cmddata_apply_saved_search(h, "caldi") ==
              1);
        CHECK(lumen_engine_cmddata_delete_saved_search(h, "caldi") ==
              1);
        CHECK(lumen_engine_cmddata_report(h, 0) == 1);
        CHECK(lumen_engine_cmddata_request_output(h, 1) == 0);
        CHECK(lumen_engine_cmddata_request_output(h, 0) == 1);
        CHECK(lumen_engine_cmddata_clear_preview(h) == 0);
        CHECK(lumen_engine_cmddata_preview(h) == 1);
        CHECK(lumen_engine_cmddata_clear_preview(h) == 1);
        CHECK(lumen_engine_cmddata_discard(h) == 1);
        CHECK(lumen_engine_cmddata_captured(h) == 0);
        CHECK(lumen_engine_cmddata_capture(nullptr) == 0);
        CHECK(lumen_engine_cmddata_state_json(nullptr, buf,
                                              sizeof buf) == -1);
        lumen_engine_destroy(h);
    }

    std::cout << "show_executor tests: " << g_checks << " checks, "
              << (g_failures - failuresBefore) << " failures\n";
    return g_failures - failuresBefore;
}

#ifdef SHOW_EXECUTOR_STANDALONE
int main() {
    return runShowExecutorTests();
}
#endif
