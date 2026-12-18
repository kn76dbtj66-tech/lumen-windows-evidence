// LUMEN workspace tests: onboarding, layouts/docking/multi-monitor, command
// palette, shortcuts, themes/density/motion, accessibility, persistence.
// Build: g++ -std=c++20 -Iinclude src/core/json.cpp src/workspace/*.cpp
//        tests/workspace/main.cpp -o /tmp/workspace_tests
#include "lumen/workspace/workspace.hpp"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace lumen::workspace;
namespace fs = std::filesystem;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static OnboardingFlow validFlow() {
    OnboardingFlow f;
    f.language = "it";
    f.experience = Experience::WorkingOperator;
    f.origin = OriginConsole::LiveConsole;
    f.importShortcutsFromOrigin = true;
    f.displayName = "Antonio";
    f.venue = VenueKind::Concert;
    f.projectName = "Club Night";
    f.demoAcknowledged = true;
    return f;
}

static void testOnboarding() {
    OnboardingFlow f;
    CHECK(f.step == FlowStep::Language);
    CHECK_NEAR(f.progress01(), 0.0, 1e-9);
    CHECK(f.canAdvance());
    CHECK(f.advance());
    CHECK(f.step == FlowStep::Experience);
    CHECK(f.back());
    CHECK(f.step == FlowStep::Language);
    CHECK(!f.back()); // at start
    // invalid language blocks
    f.language = "x1";
    std::string reason;
    CHECK(!f.canAdvance(&reason));
    CHECK(!reason.empty());
    CHECK(!f.advance());
    f.language = "en-GB";
    CHECK(f.canAdvance());
    f.followSystemLanguage = true;
    f.language = "!!";
    CHECK(f.canAdvance()); // system language overrides
    f.followSystemLanguage = false;
    f.language = "it";

    // walk the whole flow
    f = validFlow();
    for (int i = 0; i < 11; ++i) CHECK(f.advance());
    CHECK(f.step == FlowStep::Done);
    CHECK(f.completed);
    CHECK_NEAR(f.progress01(), 1.0, 1e-9);
    CHECK(!f.advance()); // done
    CHECK(f.validateAll().empty());

    // demo safety gate: cannot advance/skip without acknowledgement
    f = validFlow();
    f.demoAcknowledged = false;
    f.step = FlowStep::DemoSafety;
    CHECK(!f.canAdvance());
    CHECK(!f.skip()); // never skippable
    f.demoAcknowledged = true;
    f.physicalOutputEnabled = true;
    CHECK(!f.canAdvance()); // physical output attempt blocks
    auto fixes = f.sanitize();
    CHECK(!f.physicalOutputEnabled);
    CHECK(!fixes.empty());
    CHECK(f.canAdvance());

    // optional steps skippable, required not
    f.step = FlowStep::Audio;
    CHECK(f.skip());
    CHECK(f.step == FlowStep::Ai);
    CHECK(f.skippedOptional);
    f.step = FlowStep::FirstProject;
    CHECK(!f.skip());
    f.projectName = "   ";
    CHECK(!f.canAdvance());
    f.projectName = "Show";
    CHECK(f.canAdvance());

    // audio validation
    f.step = FlowStep::Audio;
    f.sampleRate = 12345;
    CHECK(!f.canAdvance());
    f.sampleRate = 48000;
    f.bufferFrames = 500;
    CHECK(!f.canAdvance());
    f.sanitize();
    CHECK(f.bufferFrames == 512);
    CHECK(f.canAdvance());
    f.audioAnalysisEnabled = false;
    f.sampleRate = 1;
    CHECK(f.canAdvance()); // disabled audio: settings inert
    f.audioAnalysisEnabled = true;
    f.sampleRate = 48000;

    // AI validation
    f.step = FlowStep::Ai;
    f.aiDirectorEnabled = false; f.aiCopilotEnabled = false;
    CHECK(!f.canAdvance());
    f.aiAutonomy = AiAutonomy::Off;
    CHECK(f.canAdvance());
    f.aiDirectorEnabled = true;
    f.aiAutonomy = AiAutonomy::AutoVirtualOnly;
    f.experience = Experience::FirstTime;
    CHECK(!f.canAdvance());
    f.experience = Experience::Hobbyist;
    CHECK(f.canAdvance());

    // fixture math
    f.step = FlowStep::FixtureSetup;
    f.plannedFixtures = 2000; f.plannedUniverses = 2;
    CHECK(!f.canAdvance()); // > 2*512 channels
    f.plannedUniverses = 8;
    CHECK(f.canAdvance());
    f.plannedFixtures = 0;
    CHECK(!f.canAdvance()); // demo rig with 0 fixtures
    f.fixtureSource = FixtureSource::Empty;
    CHECK(f.canAdvance());

    // origin validation
    f.step = FlowStep::OriginConsole;
    f.origin = OriginConsole::Other; f.originDetail.clear();
    CHECK(!f.canAdvance());
    f.originDetail = "old desk";
    CHECK(f.canAdvance());
    f.origin = OriginConsole::None; f.importShortcutsFromOrigin = true;
    CHECK(!f.canAdvance());

    // goTo: visited only
    f = validFlow();
    CHECK(!f.goTo(FlowStep::Review));
    CHECK(f.advance()); // -> Experience, visited Language
    CHECK(f.goTo(FlowStep::Language));
    CHECK(f.goTo(FlowStep::Experience)); // next step, valid
    f.reset();
    CHECK(f.step == FlowStep::Language && !f.completed && f.visited.empty());

    // JSON round-trip + hostile file (physical output true) sanitized
    f = validFlow();
    f.step = FlowStep::Ai;
    f.visited = {FlowStep::Language, FlowStep::Experience};
    auto back = OnboardingFlow::fromJson(f.toJson());
    CHECK(back.step == FlowStep::Ai);
    CHECK(back.displayName == "Antonio");
    CHECK(back.visited.size() == 2);
    CHECK(back.origin == OriginConsole::LiveConsole);
    auto hostile = OnboardingFlow::fromJson(
        R"({"step":"ai","physicalOutputEnabled":true,"targetFps":9999})");
    CHECK(!hostile.physicalOutputEnabled);
    CHECK(hostile.targetFps == 240);
    std::string err;
    OnboardingFlow::fromJson("not json", &err);
    CHECK(!err.empty());

    // recommendations
    auto rec = recommendWorkspace(validFlow());
    CHECK(rec.layoutPreset == "live");
    CHECK(rec.shortcutScheme == "live");
    CHECK(rec.confidence > 0.5 && rec.confidence <= 0.95);
    CHECK(!rec.rationale.empty());
    OnboardingFlow beginner;
    auto rec2 = recommendWorkspace(beginner);
    CHECK(rec2.layoutPreset == "minimal");
    CHECK(rec2.shortcutScheme == "lumen");
    OnboardingFlow club = validFlow();
    club.venue = VenueKind::Club;
    club.role = Role::Operator;
    CHECK(recommendWorkspace(club).layoutPreset == "audio-ai");
    OnboardingFlow theatre = validFlow();
    theatre.venue = VenueKind::Theatre;
    theatre.origin = OriginConsole::TheatreDesk;
    auto recT = recommendWorkspace(theatre);
    CHECK(recT.layoutPreset == "stage-design");
    CHECK(recT.shortcutScheme == "theatre");
    OnboardingFlow big = validFlow();
    big.plannedFixtures = 500;
    CHECK(recommendWorkspace(big).density == "compact");
}

static void testLayout() {
    Rect a{0, 0, 100, 100}, b{50, 50, 100, 100};
    CHECK_NEAR(a.intersection(b).area(), 2500, 1e-9);
    CHECK(a.contains(10, 10) && !a.contains(100, 10));
    Rect clamped = Rect{1900, 1000, 400, 300}.clampedWithin(Rect{0, 0, 1920, 1080});
    CHECK(clamped.x + clamped.w <= 1920 && clamped.y + clamped.h <= 1080);

    for (const auto& id : presetLayoutIds()) {
        Layout l = makePresetLayout(id);
        CHECK(l.validate().empty());
        CHECK(l.builtIn);
        CHECK(!l.panels.empty());
        CHECK(l.primaryMonitor() != nullptr);
        auto rt = Layout::fromJson(l.toJson());
        CHECK(rt.panels.size() == l.panels.size());
        CHECK(rt.validate().empty());
        CHECK(rt.activePanelId == l.activePanelId);
    }
    Layout dual = makePresetLayout("dual-monitor");
    CHECK(dual.monitors.size() == 2);
    CHECK(dual.windows.size() == 2);
    bool floatingOnSecond = false;
    for (const auto& p : dual.panels)
        if (p.area == DockArea::Floating && p.monitorId == "mon-1") floatingOnSecond = true;
    CHECK(floatingOnSecond);

    Layout l = makePresetLayout("programming");
    // singleton: adding Programmer again returns existing
    Panel prog; prog.kind = PanelKind::Programmer; prog.area = DockArea::Left;
    CHECK(l.addPanel(prog) == "programmer");
    // non-singleton duplicates get unique ids
    Panel stage; stage.kind = PanelKind::Stage3D; stage.area = DockArea::Floating;
    std::string s2 = l.addPanel(stage);
    CHECK(s2 == "stage-3d-2");
    CHECK(l.findPanel(s2)->monitorId == "mon-0");
    // float/dock/move
    CHECK(l.floatPanel("programmer", "mon-0", {5000, 5000, 400, 300}));
    CHECK(l.findPanel("programmer")->floatingRect.x <= 1920 - 400);
    CHECK(!l.floatPanel("programmer", "nope", {}));
    CHECK(l.dockPanel("programmer", DockArea::Right));
    CHECK(l.findPanel("programmer")->monitorId.empty());
    CHECK(!l.dockPanel("programmer", DockArea::Floating));
    // tabs: move into group, reorder, activate syncs
    CHECK(l.movePanel("programmer", DockArea::Left, "left-tabs"));
    CHECK(l.findTabGroup("left-tabs")->activePanelId == "programmer");
    CHECK(l.reorderTab("left-tabs", "programmer", 0));
    CHECK(l.findTabGroup("left-tabs")->panelIds.front() == "programmer");
    CHECK(l.activatePanel("groups"));
    CHECK(l.findTabGroup("left-tabs")->activePanelId == "groups");
    CHECK(l.activePanelId == "groups");
    // remove cleans tab refs; locked guard
    CHECK(l.removePanel("programmer"));
    for (const auto& pid : l.findTabGroup("left-tabs")->panelIds) CHECK(pid != "programmer");
    l.findPanel("groups")->locked = true;
    std::string err;
    CHECK(!l.removePanel("groups", &err));
    CHECK(!err.empty());
    CHECK(!l.movePanel("groups", DockArea::Right));
    l.findPanel("groups")->locked = false;
    // visibility + active fallback
    CHECK(l.activatePanel("fixture-grid"));
    CHECK(l.setPanelVisible("fixture-grid", false));
    CHECK(l.activePanelId != "fixture-grid");
    CHECK(l.activatePanel("fixture-grid")); // re-shows
    CHECK(l.findPanel("fixture-grid")->visible);
    // resize renormalizes area fractions
    Layout r = makePresetLayout("minimal");
    CHECK(r.resizePanel("stage-3d", 0.9));
    CHECK(!r.resizePanel("stage-3d", 0));
    CHECK(!r.resizePanel("stage-3d", 1.5));
    // window monitor assignment
    Layout d = makePresetLayout("dual-monitor");
    CHECK(d.assignWindowToMonitor("main", "mon-1"));
    CHECK(d.windows[0].rect.x >= 1920);
    CHECK(!d.assignWindowToMonitor("main", "ghost"));

    // repair: corrupt layout healed
    Layout bad;
    bad.id = "bad"; bad.name = "Bad";
    bad.panels.push_back(Panel{"x", PanelKind::Custom, "X", DockArea::Floating, "ghost-tabs",
                               "ghost-mon", {9999, 9999, 300, 200}, 5.0, 10, 10, true, false, false});
    bad.panels.push_back(Panel{"x", PanelKind::Custom, "X2", DockArea::Center, "", "",
                               {}, 0.5, 180, 120, true, false, false});
    bad.tabGroups.push_back(TabGroup{"g", DockArea::Left, {"missing-panel"}, "missing-panel"});
    bad.activePanelId = "nope";
    CHECK(!bad.validate().empty());
    auto fixes = bad.repair();
    CHECK(!fixes.empty());
    CHECK(bad.validate().empty());
    CHECK(bad.monitors.size() == 1 && bad.monitors[0].primary);
    CHECK(bad.panels[0].id != bad.panels[1].id);
}

static void testLayoutStore() {
    LayoutStore store;
    CHECK(store.layouts.size() == presetLayoutIds().size());
    CHECK(store.active() != nullptr && store.active()->id == "programming");
    CHECK(store.activate("live"));
    CHECK(!store.activate("ghost"));
    std::string err;
    CHECK(!store.remove("live", &err)); // built-in
    Layout custom = makePresetLayout("live");
    custom.id = "live"; // collision with built-in
    CHECK(!store.save(custom, &err));
    std::string copyId = store.duplicate("live", "My Live", &err);
    CHECK(!copyId.empty());
    CHECK(store.find(copyId) != nullptr && !store.find(copyId)->builtIn);
    CHECK(store.activate(copyId));
    CHECK(!store.remove(copyId, &err)); // active guard
    CHECK(store.activate("programming"));
    CHECK(store.rename(copyId, "Renamed Live"));
    CHECK(store.find(copyId)->name == "Renamed Live");
    CHECK(!store.rename("live", "Hacked")); // built-in
    // export/import with collision suffix
    std::string exported = store.exportJson(copyId);
    CHECK(!exported.empty());
    CHECK(store.importJson(exported, &err));
    CHECK(store.layouts.size() == presetLayoutIds().size() + 2);
    CHECK(!store.importJson("{broken", &err));
    CHECK(store.remove(copyId));
    // store JSON round-trip keeps custom + active, re-seeds presets
    auto rt = LayoutStore::fromJson(store.toJson());
    CHECK(rt.activeLayoutId == "programming");
    CHECK(rt.layouts.size() == store.layouts.size());
    LayoutStore partial = LayoutStore::fromJson(
        R"({"activeLayoutId":"ghost","layouts":[]})");
    CHECK(partial.activeLayoutId == "programming");
    CHECK(partial.layouts.size() == presetLayoutIds().size());
}

static void testPalette() {
    CommandPalette p = makeDefaultPalette();
    CHECK(p.commands.size() >= 25);
    std::string err;
    Command dup; dup.id = "playback.go"; dup.title = "Dup";
    CHECK(!p.registerCommand(dup, &err));
    Command empty;
    CHECK(!p.registerCommand(empty, &err));
    // fuzzy search ranking
    auto hits = p.search("go");
    CHECK(!hits.empty());
    CHECK(hits[0].command->id == "playback.go");
    hits = p.search("blkout"); // subsequence typo-ish
    CHECK(!hits.empty() && hits[0].command->id == "playback.blackout");
    hits = p.search("save layout");
    CHECK(!hits.empty() && hits[0].command->id == "layout.save");
    hits = p.search("zzzqqq");
    CHECK(hits.empty());
    // demo-blocked command hidden + not executable
    hits = p.search("physical output");
    for (const auto& h : hits) CHECK(h.command->id != "output.enable-physical");
    CHECK(!p.recordExecution("output.enable-physical"));
    hits = p.search("physical", "", 30, true);
    bool seen = false;
    for (const auto& h : hits) if (h.command->id == "output.enable-physical") seen = true;
    CHECK(seen); // settings UI can still show it as unavailable
    // category filter
    hits = p.search("", "Playback");
    CHECK(!hits.empty());
    for (const auto& h : hits) CHECK(h.command->category == "Playback");
    // favorites + history ordering on empty query
    CHECK(p.toggleFavorite("ai.copilot-ask"));
    CHECK(p.isFavorite("ai.copilot-ask"));
    CHECK(p.recordExecution("playback.go"));
    CHECK(p.recordExecution("playback.go"));
    CHECK(p.recordExecution("project.save"));
    hits = p.search("");
    CHECK(hits[0].command->id == "ai.copilot-ask"); // favorite first
    CHECK(p.history.front() == "project.save");
    CHECK(!p.recordExecution("ghost"));
    CHECK(p.setEnabled("playback.go", false));
    CHECK(!p.recordExecution("playback.go"));
    for (const auto& h : p.search("go")) CHECK(h.command->id != "playback.go");
    p.setEnabled("playback.go", true);
    // frecency boost: heavily used command wins a fuzzy tie-ish query
    for (int i = 0; i < 15; ++i) p.recordExecution("layout.restore");
    hits = p.search("layout");
    CHECK(hits[0].command->id == "layout.restore" || hits[0].command->id == "layout.save");
    // state persistence, unknown ids dropped
    CommandPalette p2 = makeDefaultPalette();
    p2.loadStateJson(p.toJson());
    CHECK(p2.isFavorite("ai.copilot-ask"));
    CHECK(p2.history.front() == "layout.restore");
    p2.loadStateJson(R"({"favorites":["ghost","playback.go"],"history":["ghost"]})");
    CHECK(p2.favorites.size() == 1);
    CHECK(p2.history.empty());
    p2.clearHistory();
    CHECK(p2.useCounts.empty());
    CHECK(p2.unregisterCommand("playback.go"));
    CHECK(!p2.isFavorite("playback.go"));
    CHECK(fuzzyScore("abc", "aXbXc") > 0);
    CHECK(fuzzyScore("abc", "acb") == 0);
    CHECK(fuzzyScore("", "anything") == 1.0);
}

static void testShortcuts() {
    auto c = KeyChord::parse("ctrl+shift+p");
    CHECK(c.has_value());
    CHECK(c->toString() == "Ctrl+Shift+P");
    CHECK(KeyChord::parse("Cmd+K")->meta);
    CHECK(KeyChord::parse("esc")->key == "Escape");
    CHECK(KeyChord::parse("F5")->key == "F5");
    CHECK(KeyChord::parse("Ctrl++")->key == "+");
    CHECK(KeyChord::parse("Ctrl+Comma")->key == ",");
    std::string err;
    CHECK(!KeyChord::parse("Hyper+P", &err));
    CHECK(!KeyChord::parse("F99"));
    CHECK(!KeyChord::parse(""));
    CHECK(KeyChord::parse("Alt+F4")->isReserved());
    CHECK(KeyChord::parse("Ctrl+Alt+Delete")->isReserved());
    CHECK(!KeyChord::parse("Ctrl+K")->isReserved());

    ShortcutRegistry r = makeDefaultShortcuts("lumen");
    CHECK(r.conflicts().empty());
    CHECK(r.resolve(*KeyChord::parse("Ctrl+K"), ShortcutContext::Global) ==
          std::optional<std::string>("palette.open"));
    CHECK(r.resolve(*KeyChord::parse("Space"), ShortcutContext::Live) ==
          std::optional<std::string>("playback.go"));
    // text input suppresses plain keys, allows modified
    CHECK(!r.resolve(*KeyChord::parse("Space"), ShortcutContext::TextInput).has_value());
    CHECK(r.resolve(*KeyChord::parse("Ctrl+K"), ShortcutContext::TextInput) ==
          std::optional<std::string>("palette.open"));
    // context-specific beats global
    CHECK(r.bind("custom.cmd", *KeyChord::parse("Ctrl+K"), ShortcutContext::Live));
    CHECK(r.resolve(*KeyChord::parse("Ctrl+K"), ShortcutContext::Live) ==
          std::optional<std::string>("custom.cmd"));
    CHECK(r.resolve(*KeyChord::parse("Ctrl+K"), ShortcutContext::Global) ==
          std::optional<std::string>("palette.open"));
    // conflict rejected, replace steals
    CHECK(!r.bind("other.cmd", *KeyChord::parse("Ctrl+K"), ShortcutContext::Global, false, &err));
    CHECK(!err.empty());
    CHECK(r.bind("other.cmd", *KeyChord::parse("Ctrl+K"), ShortcutContext::Global, true));
    CHECK(r.lookup(*KeyChord::parse("Ctrl+K"), ShortcutContext::Global) ==
          std::optional<std::string>("other.cmd"));
    // reserved rejected
    CHECK(!r.bind("x", *KeyChord::parse("Alt+F4"), ShortcutContext::Global, false, &err));
    // rebinding same command moves it
    CHECK(r.bind("other.cmd", *KeyChord::parse("Ctrl+Shift+K"), ShortcutContext::Global));
    CHECK(!r.lookup(*KeyChord::parse("Ctrl+K"), ShortcutContext::Global).has_value());
    CHECK(r.unbind("other.cmd"));
    CHECK(!r.unbind("other.cmd"));
    // scheme switch keeps user overrides
    CHECK(r.bind("my.cmd", *KeyChord::parse("Ctrl+M"), ShortcutContext::Global));
    r.applyScheme("live");
    CHECK(r.scheme == "live");
    CHECK(r.lookup(*KeyChord::parse("Ctrl+M"), ShortcutContext::Global) ==
          std::optional<std::string>("my.cmd"));
    CHECK(r.resolve(*KeyChord::parse("Enter"), ShortcutContext::Live) ==
          std::optional<std::string>("playback.go"));
    r.resetToScheme();
    CHECK(!r.lookup(*KeyChord::parse("Ctrl+M"), ShortcutContext::Global).has_value());
    for (const char* scheme : {"lumen", "theatre", "live", "pc"}) {
        auto reg = makeDefaultShortcuts(scheme);
        CHECK(reg.conflicts().empty());
        CHECK(!reg.bindings.empty());
    }
    // JSON round-trip; conflicting file surfaces conflicts, reserved dropped
    auto rt = ShortcutRegistry::fromJson(r.toJson());
    CHECK(rt.scheme == r.scheme);
    CHECK(rt.bindings.size() == r.bindings.size());
    auto bad = ShortcutRegistry::fromJson(R"({"scheme":"lumen","bindings":[
        {"commandId":"a","chord":"Ctrl+K","context":"global"},
        {"commandId":"b","chord":"Ctrl+K","context":"global"},
        {"commandId":"c","chord":"Alt+F4","context":"global"}]})");
    CHECK(bad.bindings.size() == 2);
    CHECK(bad.conflicts().size() == 1);
    CHECK(bad.conflicts()[0].commandIds.size() == 2);
}

static void testAppearance() {
    auto themes = builtInThemes();
    CHECK(themes.size() == 4);
    for (const auto& t : themes) CHECK(t.validate().empty());
    Theme photon;
    CHECK(photon.background == "#111318" && photon.accent == "#6366f1");
    CHECK_NEAR(contrastRatio("#000000", "#ffffff"), 21.0, 0.01);
    CHECK_NEAR(contrastRatio("#ffffff", "#ffffff"), 1.0, 1e-9);
    CHECK(contrastRatio("red", "#fff") == 0);
    CHECK(isHexColor("#22d3ee") && !isHexColor("#22d3e") && !isHexColor("22d3ee"));
    Theme bad = photon;
    bad.text = bad.background;
    CHECK(!bad.validate().empty());
    bad.text = "not-a-color";
    CHECK(!bad.validate().empty());

    CHECK(metricsFor(Density::Touch).minTouchTargetPx >= 44);
    CHECK(metricsFor(Density::Compact).rowHeightPx < metricsFor(Density::Comfortable).rowHeightPx);
    CHECK(motionProfileFor(Motion::None).transitionMs == 0);
    CHECK(motionProfileFor(Motion::Reduced).transitionMs <
          motionProfileFor(Motion::Full).transitionMs);
    CHECK(!motionProfileFor(Motion::Reduced).parallax);

    AppearanceSettings app;
    AccessibilitySettings a11y;
    CHECK(app.effectiveTheme(a11y).id == "photon-dark");
    a11y.highContrast = true;
    CHECK(app.effectiveTheme(a11y).id == "photon-contrast");
    a11y.highContrast = false;
    a11y.reduceMotion = true;
    CHECK(app.effectiveMotion(a11y).motion == Motion::Reduced);
    app.motion = Motion::None;
    CHECK(app.effectiveMotion(a11y).motion == Motion::None); // user none wins
    app.motion = Motion::Full;
    a11y.largeTargets = true;
    CHECK(app.effectiveMetrics(a11y).minTouchTargetPx >= 44);
    a11y.fontScale = 1.5;
    CHECK(app.effectiveMetrics(a11y).fontScale > 1.4);
    // sanitize unknown theme / bad custom colors / scale
    app.themeId = "nope";
    app.uiScale = 99;
    auto fixes = app.sanitize();
    CHECK(app.themeId == "photon-dark");
    CHECK(app.uiScale == 2.0);
    CHECK(!fixes.empty());
    app.themeId = "custom";
    app.customTheme.accent = "blue";
    app.sanitize();
    CHECK(isHexColor(app.customTheme.accent));
    auto rt = AppearanceSettings::fromJson(app.toJson());
    CHECK(rt.themeId == "custom");
    CHECK(rt.customTheme.accent == app.customTheme.accent);

    AccessibilitySettings a2;
    a2.fontScale = 5; a2.focusRingWidthPx = 0; a2.cursorScale = 9;
    a2.screenReaderVerbosity = 7;
    a2.sanitize();
    CHECK(a2.fontScale == 2.0 && a2.focusRingWidthPx == 1.0 && a2.cursorScale == 3.0);
    CHECK(a2.screenReaderVerbosity == 2);
    CHECK(a2.reduceFlashing); // default on
    auto aRt = AccessibilitySettings::fromJson(a2.toJson());
    CHECK(aRt.fontScale == 2.0);
}

static void testPersistence() {
    WorkspaceSettings s;
    s.onboarding = validFlow();
    s.onboarding.step = FlowStep::Done;
    s.onboarding.completed = true;
    s.appearance.themeId = "stage-red";
    s.appearance.density = Density::Compact;
    s.accessibility.fontScale = 1.25;
    s.layouts.activate("audio-ai");
    s.palette.toggleFavorite("playback.go");
    s.palette.recordExecution("playback.go");
    s.touchRecentProject("/shows/a.lumen");
    s.touchRecentProject("/shows/b.lumen");
    s.touchRecentProject("/shows/a.lumen"); // dedupe + move to front
    CHECK(s.recentProjects.size() == 2);
    CHECK(s.recentProjects.front() == "/shows/a.lumen");
    for (int i = 0; i < 20; ++i) s.touchRecentProject("/shows/" + std::to_string(i) + ".lumen");
    CHECK(s.recentProjects.size() == 12);

    std::string json = s.toJson();
    auto rt = WorkspaceSettings::fromJson(json);
    CHECK(rt.onboarding.completed);
    CHECK(rt.appearance.themeId == "stage-red");
    CHECK(rt.appearance.density == Density::Compact);
    CHECK_NEAR(rt.accessibility.fontScale, 1.25, 1e-9);
    CHECK(rt.layouts.activeLayoutId == "audio-ai");
    CHECK(rt.palette.isFavorite("playback.go"));
    CHECK(rt.palette.demoMode);
    CHECK(rt.recentProjects.size() == 12);

    // hostile hand-edited file: physical output + demo off must be forced safe
    std::string hostile = json;
    auto pos = hostile.find("\"demoMode\": true");
    if (pos != std::string::npos) hostile.replace(pos, 16, "\"demoMode\": false");
    auto safe = WorkspaceSettings::fromJson(hostile);
    CHECK(safe.palette.demoMode);
    CHECK(!safe.onboarding.physicalOutputEnabled);

    // v1 migration
    auto v1 = WorkspaceSettings::fromJson(
        R"({"version":1,"language":"en","theme":"photon-light","lastProjectPath":"/x.lumen"})");
    CHECK(v1.onboarding.language == "en");
    CHECK(v1.appearance.themeId == "photon-light");
    CHECK(v1.lastProjectPath == "/x.lumen");
    // future version: known fields still load, error noted
    std::string err;
    auto future = WorkspaceSettings::fromJson(R"({"version":99})", &err);
    CHECK(!err.empty());
    CHECK(future.layouts.active() != nullptr);
    // garbage -> defaults + error
    err.clear();
    auto garbage = WorkspaceSettings::fromJson("{{{", &err);
    CHECK(!err.empty());
    CHECK(garbage.layouts.activeLayoutId == "programming");

    // file save/load atomic round-trip
    fs::path dir = fs::temp_directory_path() / "lumen-workspace-tests";
    fs::create_directories(dir);
    fs::path file = dir / "workspace.json";
    CHECK(s.saveToFile(file.string(), &err));
    CHECK(!fs::exists(file.string() + ".tmp"));
    auto loaded = WorkspaceSettings::loadFromFile(file.string(), &err);
    CHECK(loaded.appearance.themeId == "stage-red");
    // overwrite existing
    s.appearance.themeId = "photon-light";
    CHECK(s.saveToFile(file.string()));
    CHECK(WorkspaceSettings::loadFromFile(file.string()).appearance.themeId == "photon-light");
    err.clear();
    auto missing = WorkspaceSettings::loadFromFile((dir / "nope.json").string(), &err);
    CHECK(!err.empty());
    CHECK(missing.layouts.active() != nullptr); // defaults on first run
    fs::remove_all(dir);

    // apply recommendation end-to-end
    WorkspaceSettings fresh;
    auto rec = recommendWorkspace(validFlow());
    auto applied = fresh.applyRecommendation(rec);
    CHECK(applied.size() >= 4);
    CHECK(fresh.layouts.activeLayoutId == "live");
    CHECK(fresh.shortcuts.scheme == "live");
}

static void testPerfSmoke() {
    // Palette search + layout repair should stay far below frame budget.
    CommandPalette p = makeDefaultPalette();
    for (int i = 0; i < 500; ++i) {
        Command c;
        c.id = "extra.cmd" + std::to_string(i);
        c.title = "Extra Command Number " + std::to_string(i);
        c.category = "Extra";
        p.registerCommand(c);
    }
    auto t0 = std::chrono::steady_clock::now();
    std::size_t total = 0;
    for (int i = 0; i < 200; ++i) total += p.search("extra command 42").size();
    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::cout << "palette search x200 over " << p.commands.size() << " commands: "
              << ms << " ms (hits " << total << ")\n";
    CHECK(ms < 2000); // generous CI bound; typical is far lower
    CHECK(total > 0);
}

static void testSettingsLoaderCap() {
    // F1: oversize sparse workspace settings rejected by stat cap,
    // named error, defaults returned.
    const fs::path dir = fs::temp_directory_path() / "lumen-workspace-caps";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const std::string big = (dir / "big.json").string();
    { std::ofstream f(big, std::ios::binary); }
    fs::resize_file(big, kMaxWorkspaceSettingsFileBytes + 1);
    std::string error;
    auto loaded = WorkspaceSettings::loadFromFile(big, &error);
    CHECK(error.find("file too large") != std::string::npos);
    CHECK(error.find("kMaxWorkspaceSettingsFileBytes") !=
          std::string::npos);
    CHECK(loaded.layouts.active() != nullptr); // defaults, not a crash
    fs::remove_all(dir, ec);
}

int main() {
    testOnboarding();
    testLayout();
    testLayoutStore();
    testPalette();
    testShortcuts();
    testAppearance();
    testPersistence();
    testSettingsLoaderCap();
    testPerfSmoke();
    std::cout << "workspace tests: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
