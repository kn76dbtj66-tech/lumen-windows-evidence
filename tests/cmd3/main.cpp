// LUMEN cmd3 tests: macros, syntax help, autocomplete, error recovery IT/EN.
// Build: g++ -std=c++20 -Iinclude src/cmd2/*.cpp src/cmd3/*.cpp tests/cmd3/main.cpp
#include "lumen/cmd3/cmd3.hpp"
#include "lumen/cmd3/macro_debug.hpp"
#include "lumen/cmd3/macro_c_api.h"
#include <algorithm>
#include <cmath>
#include <iostream>
using namespace lumen::cmd3;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_CONTAINS(hay, needle) do { ++g_checks; \
    if ((hay).find(needle) == std::string::npos) { ++g_failures; \
        std::cerr << "FAIL " << __LINE__ << "  missing '" << needle \
                  << "' in: " << hay << "\n"; } } while (0)

static lumen::cmd2::Executor seeded() {
    lumen::cmd2::Executor e;
    for (int id = 1; id <= 12; ++id) {
        e.model.ensureFixture(id);
        e.model.fixtures[id].type = id <= 6 ? "wash" : "spot";
        e.model.fixtures[id].name =
            (id <= 6 ? "Front " : "Back ") + std::to_string(id);
    }
    return e;
}
static MacroDef introMacro() {
    MacroDef m;
    m.id = 1; m.name = "intro";
    m.category = "show"; m.tags = {"opening", "apertura"};
    m.description = {"Opening look", "Look di apertura"};
    m.favorite = true;
    MacroParam level; level.name = "level"; level.type = ParamType::Percent;
    level.defaultValue = "80"; level.hasRange = true;
    level.minValue = 0; level.maxValue = 100;
    level.description = {"Dimmer level", "Livello dimmer"};
    MacroParam target; target.name = "target"; target.type = ParamType::Selection;
    target.defaultValue = "1..4";
    m.params = {level, target};
    m.lines = {"sel $target", "set dimmer=$level", "wait 1",
               "run macro warm color=blu"};
    return m;
}
static MacroDef warmMacro() {
    MacroDef m;
    m.id = 2; m.name = "warm"; m.category = "color";
    MacroParam color; color.name = "color"; color.type = ParamType::Color;
    color.defaultValue = "rosso";
    m.params = {color};
    m.lines = {"sel 1..2", "set color=$color dimmer=60"};
    return m;
}

static void testTextBasics() {
    CHECK(parseLang("it-IT") == Lang::It);
    CHECK(parseLang("italiano") == Lang::It);
    CHECK(parseLang("en-GB") == Lang::En);
    CHECK(fold("Intensità Città") == "intensita citta");
    CHECK(fuzzyScore("sel", "select") > fuzzyScore("sel", "store"));
    CHECK(fuzzyScore("xyz", "select") == -1);
    CHECK(fuzzyScore("intensita", "intensità") >= 0);
    CHECK(editDistance("store", "stroe") == 2);
    CHECK(paramTypeFromName("selezione") == ParamType::Selection);
    CHECK(paramTypeName(ParamType::Color, Lang::It) == "colore");
}

static void testMacroValidation() {
    MacroLibrary lib;
    CHECK(!hasErrors(lib.add(warmMacro())));
    auto issues = lib.add(introMacro());
    CHECK(!hasErrors(issues));
    CHECK(lib.size() == 2);
    CHECK(lib.findByName("INTRO") != nullptr);
    CHECK(lib.find(1)->signature() == "intro(level=80, target=1..4)");

    // Duplicate id / name rejected, nothing stored.
    CHECK(hasErrors(lib.add(introMacro())));
    MacroDef clash = warmMacro(); clash.id = 9; clash.name = "Intro";
    CHECK(hasErrors(lib.add(clash)));
    CHECK(lib.size() == 2);

    // Broken body, bad default, duplicate param, self-call.
    MacroDef bad; bad.id = 3; bad.name = "bad";
    bad.lines = {"set dimmmer=50"};
    CHECK(hasErrors(validateMacro(bad)));
    MacroDef badDefault = introMacro(); badDefault.id = 4;
    badDefault.params[0].defaultValue = "150";
    CHECK(hasErrors(validateMacro(badDefault)));
    MacroDef dupParam = introMacro(); dupParam.id = 5;
    dupParam.params.push_back(dupParam.params[0]);
    CHECK(hasErrors(validateMacro(dupParam)));
    MacroDef self; self.id = 6; self.name = "loop";
    self.lines = {"run macro loop"};
    CHECK(hasErrors(validateMacro(self)));
    MacroDef empty; empty.id = 7; empty.name = "empty";
    CHECK(hasErrors(validateMacro(empty)));

    // Unknown placeholder warns (show variable), unused param warns.
    MacroDef warnM; warnM.id = 8; warnM.name = "warnm";
    MacroParam unused; unused.name = "unused";
    warnM.params = {unused};
    warnM.lines = {"set dimmer=$showlevel"};
    auto w = validateMacro(warnM);
    CHECK(!hasErrors(w));
    CHECK(w.size() >= 2);

    // Safety audit.
    MacroDef danger; danger.id = 9; danger.name = "danger";
    danger.lines = {"blackout on", "delete preset 3", "full", "wait 2",
                    "store cue 9"};
    auto safety = auditMacro(danger);
    CHECK(safety.blackout && safety.destructive && safety.full);
    CHECK(safety.storesObjects && safety.totalWaitSeconds == 2);
    CHECK_CONTAINS(safety.summary().it, "elimina");
    CHECK_CONTAINS(safety.summary().en, "blackout");
    auto dangerIssues = validateMacro(danger);
    CHECK(!hasErrors(dangerIssues));  // warnings only
    CHECK(dangerIssues.size() >= 2);
}

static void testMacroExpansion() {
    MacroLibrary lib;
    lib.add(warmMacro());
    lib.add(introMacro());

    auto ex = lib.expand(1);
    CHECK(ex.ok);
    CHECK_CONTAINS(ex.script, "sel 1..4");
    CHECK_CONTAINS(ex.script, "set dimmer=80");
    CHECK_CONTAINS(ex.script, "#0000ff");  // blu coerced, nested call inlined
    CHECK(ex.totalWaitSeconds == 1);
    CHECK(ex.steps.size() == 5);
    CHECK(ex.steps.back().depth == 1);
    CHECK(ex.steps.back().atSeconds == 1);
    CHECK_CONTAINS(ex.preview(Lang::It), "Piano macro");

    ex = lib.expandByName("intro", {{"level", "50,5"}, {"target", "5..8"}});
    CHECK(ex.ok);  // decimal comma accepted in arguments
    CHECK_CONTAINS(ex.script, "dimmer=50.5");
    CHECK_CONTAINS(ex.script, "sel 5..8");

    // Argument errors: unknown, out of range, bad color, injection attempt.
    CHECK(!lib.expand(1, {{"bogus", "1"}}).ok);
    CHECK(!lib.expand(1, {{"level", "150"}}).ok);
    CHECK(!lib.expand(2, {{"color", "banana"}}).ok);
    CHECK(!lib.expand(1, {{"target", "1; blackout"}}).ok);
    CHECK(!lib.expand(99).ok);
    auto badArg = lib.expand(1, {{"level", "loud"}});
    CHECK(!badArg.ok);
    CHECK_CONTAINS(badArg.issues[0].message.it, "parametro");

    // Required parameter + bool + text quoting/escaping.
    MacroDef label; label.id = 3; label.name = "labeller";
    MacroParam name; name.name = "name"; name.type = ParamType::Text;
    name.required = true;
    MacroParam on; on.name = "on"; on.type = ParamType::Bool;
    on.defaultValue = "on";
    label.params = {name, on};
    label.lines = {"label preset 3 \"$name\"",
                   "if $on > 0 { full } else { off }"};
    CHECK(!hasErrors(lib.add(label)));
    CHECK(!lib.expand(3).ok);  // missing required
    ex = lib.expand(3, {{"name", "Warm \"Light\""}, {"on", "off"}});
    CHECK(ex.ok);
    CHECK_CONTAINS(ex.script, "Warm 'Light'");
    CHECK_CONTAINS(ex.script, "off");  // static if resolved at expansion

    // Dependencies / dependents / cycles.
    CHECK(lib.dependencies(1) == std::vector<int>({2}));
    CHECK(lib.dependents(2) == std::vector<int>({1}));
    CHECK(lib.findCycles().empty());
    MacroDef a; a.id = 10; a.name = "aa"; a.lines = {"run macro bb"};
    MacroDef b; b.id = 11; b.name = "bb"; b.lines = {"run macro aa"};
    lib.add(a); lib.add(b);
    CHECK(!lib.findCycles().empty());
    CHECK(!lib.expand(10).ok);
    CHECK(hasErrors(lib.validateAll()));
}

static void testMacroLibraryOps() {
    MacroLibrary lib;
    lib.add(warmMacro());
    lib.add(introMacro());

    // Search: name, Italian tag/description, filters.
    auto hits = lib.search("apertura");
    CHECK(!hits.empty() && hits[0]->id == 1);
    CHECK(lib.search("", "", "color").size() == 1);
    CHECK(lib.search("", "", "", true).size() == 1);
    CHECK(lib.categories().size() == 2);

    // Rename / duplicate.
    CHECK(!hasErrors(lib.rename(2, "warmlook")));
    CHECK(lib.findByName("warmlook") != nullptr);
    CHECK(hasErrors(lib.rename(2, "intro")));
    int copyId = lib.duplicate(1, "intro2");
    CHECK(copyId > 0 && lib.find(copyId)->version == 1);
    CHECK(lib.duplicate(99, "nope") == -1);

    // Versioning: update archives, rollback restores.
    auto upd = lib.updateBody(2, {"sel 1..3", "set dimmer=70"}, "brighter");
    CHECK(!hasErrors(upd));
    CHECK(lib.find(2)->version == 2);
    CHECK(lib.find(2)->history.size() == 1);
    CHECK(lib.rollback(2, 1));
    CHECK(lib.find(2)->lines[0] == "sel 1..2");
    CHECK(lib.find(2)->version == 3);
    CHECK(!lib.rollback(2, 99));
    // Invalid update rejected, body untouched.
    CHECK(hasErrors(lib.updateBody(2, {"bogusverb 1"})));
    CHECK(lib.find(2)->lines[0] == "sel 1..2");

    CHECK(!hasErrors(lib.rename(2, "warm")));
    // Export/import round trip preserves params, tags, descriptions.
    std::string text = lib.exportText();
    CHECK_CONTAINS(text, "param level percent");
    MacroLibrary lib2;
    auto report = lib2.importText(text);
    CHECK(report.ok && report.imported == int(lib.size()));
    const MacroDef* imported = lib2.find(1);
    CHECK(imported != nullptr);
    CHECK(imported->params.size() == 2);
    CHECK(imported->params[0].hasRange);
    CHECK(imported->description.it == "Look di apertura");
    CHECK(imported->favorite);
    CHECK(lib2.expand(1).ok);

    // Conflict policies.
    CHECK(!lib2.importText(text, ImportPolicy::Fail).ok);
    auto skipped = lib2.importText(text, ImportPolicy::Skip);
    CHECK(skipped.ok && skipped.skipped == int(lib.size()));
    auto renamed = lib2.importText(text, ImportPolicy::Rename);
    CHECK(renamed.ok && renamed.renamed == int(lib.size()));
    CHECK(lib2.findByName("intro (2)") != nullptr);
    // Atomic: garbage import changes nothing.
    std::size_t before = lib2.size();
    CHECK(!lib2.importText("macro 1 \"x\"\n| sel all\n").ok);  // no end
    CHECK(lib2.size() == before);
    CHECK(!lib2.importText("nonsense line\n").ok);
    CHECK(lib2.size() == before);

    // Model bridge.
    auto exec = seeded();
    lib.syncToModel(exec.model);
    CHECK(exec.model.macros.count(1) == 1);
    MacroLibrary lib3;
    CHECK(lib3.importFromModel(exec.model) >= 2);
    CHECK(lib3.findByName("intro") != nullptr);
}

static void testMacroRun() {
    MacroLibrary lib;
    lib.add(warmMacro());
    lib.add(introMacro());
    auto exec = seeded();

    std::string preview = lib.preview(exec, 1, {}, Lang::It);
    CHECK_CONTAINS(preview, "Piano macro");
    CHECK(exec.model.fixtures[1].attrs.count("dimmer") == 0);  // no mutation

    auto result = lib.run(exec, 1, {{"level", "90"}}, 42);
    CHECK(result.ok);
    CHECK(result.waitedSeconds == 1);
    CHECK(exec.model.fixtures[3].attrs["dimmer"] == 90);
    CHECK(exec.model.fixtures[1].attrs["dimmer"] == 60);  // nested warm last
    CHECK(lib.find(1)->runCount == 1);
    CHECK(lib.find(1)->lastRunTick == 42);

    // Whole macro = one undo step.
    CHECK(exec.undo());
    CHECK(exec.model.fixtures[1].attrs.count("dimmer") == 0);
    CHECK(exec.redo());
    CHECK(exec.model.fixtures[3].attrs["dimmer"] == 90);

    // Failed expansion runs nothing.
    auto failed = lib.run(exec, 1, {{"level", "999"}});
    CHECK(!failed.ok);
    CHECK(exec.model.fixtures[3].attrs["dimmer"] == 90);
}

static void testHelp() {
    CHECK(helpTopics().size() >= 25);
    auto failures = validateHelpExamples();
    for (auto& f : failures) std::cerr << "help example fails: " << f << "\n";
    CHECK(failures.empty());

    CHECK(findHelp("sel") != nullptr && findHelp("sel")->id == "sel");
    CHECK(findHelp("dissolvenza") != nullptr &&
          findHelp("dissolvenza")->id == "fade");
    CHECK(findHelp("annulla") != nullptr && findHelp("annulla")->id == "undo");
    CHECK(findHelp("seleziona") != nullptr &&
          findHelp("seleziona")->id == "sel");
    auto hits = searchHelp("parametri macro");
    CHECK(!hits.empty() && hits[0].topic->id == "macro-params");
    hits = searchHelp("blackout");
    CHECK(!hits.empty() && hits[0].topic->id == "blackout");

    std::string page = renderHelp(*findHelp("set"), Lang::It);
    CHECK_CONTAINS(page, "Sintassi:");
    CHECK_CONTAINS(page, "Esempi:");
    CHECK_CONTAINS(page, "help attributes");
    std::string sheet = cheatSheet(Lang::It);
    CHECK_CONTAINS(sheet, "# Photon script");
    CHECK_CONTAINS(sheet, "help macro-params");

    // Contextual help follows the cursor.
    CHECK(contextualHelp("", 0)->id == "overview");
    CHECK(contextualHelp("set dimmer=", 11)->id == "attributes");
    CHECK(contextualHelp("sel 1..", 7)->id == "selection");
    CHECK(contextualHelp("run macro intro level=", 22)->id == "macro-params");
    CHECK(contextualHelp("store macro 1", 13)->id == "macro");
    CHECK(contextualHelp("help fade", 9)->id == "fade");
    CHECK(contextualHelp("seleziona 1", 11)->id == "sel");
}

static bool hasInsert(const std::vector<CompletionItem>& items,
                      const std::string& insert) {
    return std::any_of(items.begin(), items.end(),
                       [&](const CompletionItem& i) { return i.insert == insert; });
}

static void testComplete() {
    CompletionEngine engine;
    engine.catalog.groups["front"] = 1;
    engine.catalog.presets["warm"] = 3;
    engine.macros = {introMacro(), warmMacro()};
    engine.variables = {"speed", "level"};

    CHECK(analyzeContext("set dimmer=", 11).kind == CompletionKind::AttrValue);
    CHECK(analyzeContext("run macro intro le", 18).kind ==
          CompletionKind::MacroArg);
    CHECK(analyzeContext("help di", 7).kind == CompletionKind::HelpTopic);
    CHECK(analyzeContext("sel gr", 6).kind == CompletionKind::Selection);

    auto items = engine.complete("selez", 5, Lang::It);
    CHECK(hasInsert(items, "sel"));
    items = engine.complete("set inten", 9, Lang::It);
    CHECK(hasInsert(items, "dimmer="));
    items = engine.complete("help diss", 9, Lang::It);
    CHECK(hasInsert(items, "fade"));
    items = engine.complete("run macro in", 12, Lang::En);
    CHECK(hasInsert(items, "intro"));
    bool signature = std::any_of(items.begin(), items.end(),
        [](const CompletionItem& i) {
            return i.display.find("level=80") != std::string::npos;
        });
    CHECK(signature);
    items = engine.complete("run macro intro le", 18, Lang::It);
    CHECK(hasInsert(items, "level="));
    items = engine.complete("run macro intro level=80 ta", 27, Lang::En);
    CHECK(hasInsert(items, "target="));
    CHECK(!hasInsert(items, "level="));  // already given
    items = engine.complete("run macro intro level=", 22, Lang::En);
    CHECK(hasInsert(items, "100"));
    items = engine.complete("set gobo=op", 11, Lang::En);
    CHECK(hasInsert(items, "open"));
    items = engine.complete("set color=ro", 12, Lang::It);
    CHECK(hasInsert(items, "#ff0000"));
    items = engine.complete("set dimmer=$sp", 14, Lang::En);
    CHECK(hasInsert(items, "$speed"));

    // Snippets with tab stops.
    items = engine.complete("macr", 4, Lang::En);
    const CompletionItem* snippet = nullptr;
    for (auto& i : items) if (i.kind == CompletionKind::Snippet) snippet = &i;
    CHECK(snippet != nullptr);
    if (snippet) {
        auto applied = applyCompletion("macr", 4, *snippet);
        CHECK(applied.text.rfind("store macro 1", 0) == 0);
        CHECK(applied.cursor == std::string("store macro ").size());
    }
    auto [body, stops] = expandSnippet("a ${2:two} b ${1:one}");
    CHECK(body == "a two b one");
    CHECK(stops.size() == 2 && stops[0] > stops[1]);  // ordered by index

    // History ghost + frequency learning.
    engine.recordHistory("sel 1..8 step 2");
    CHECK(engine.ghostText("sel 1..8 st", 11, Lang::En) == "ep 2");
    CHECK(engine.ghostText("selez", 5, Lang::It) == "");  // insert is "sel"
    CHECK(engine.ghostText("sto", 3, Lang::En) == "re");
    for (int i = 0; i < 5; ++i) engine.recordAccepted("store");
    items = engine.complete("st", 2, Lang::En);
    bool frequent = std::any_of(items.begin(), items.end(),
        [](const CompletionItem& i) {
            return i.insert == "store" && i.reason == "frequently used";
        });
    CHECK(frequent);

    // Session state machine: cycle wraps, accept applies.
    CompletionSession session;
    session.show(engine.complete("st", 2, Lang::En));
    CHECK(session.open && session.current() != nullptr);
    std::size_t count = session.items.size();
    for (std::size_t i = 0; i < count; ++i) session.next();
    CHECK(session.index == 0);
    session.previous();
    CHECK(session.index == count - 1);
    session.next();
    std::string buffer = "st";
    std::size_t cursor = 2;
    CHECK(session.accept(buffer, cursor));
    CHECK(!session.open);
    CHECK(buffer.size() > 2 && cursor >= 2);
}

static void testRecovery() {
    auto report = recover("stroe preset 3");
    CHECK(!report.ok);
    CHECK(report.correctedParses);
    CHECK(report.correctedScript == "store preset 3");
    CHECK(report.errors[0].kind == ErrorKind::UnknownVerb);
    CHECK_CONTAINS(report.errors[0].explanation.it, "Intendevi");
    CHECK(!report.errors[0].fixes.empty() &&
          report.errors[0].fixes[0].verified);

    CHECK(recover("seleziona 1..4").correctedScript == "sel 1..4");
    CHECK(recover("set colore=#ff0000").correctedScript == "set color=#ff0000");
    CHECK(recover("set dimmer 50").correctedScript == "set dimmer=50");
    CHECK(recover("set dimmer:50").correctedScript == "set dimmer=50");
    CHECK(recover("set dimmer=50,5").correctedScript == "set dimmer=50.5");
    CHECK(recover("sel 8..2").correctedScript == "sel 2..8");
    CHECK(recover("set dimmer==50").correctedScript == "set dimmer=50");
    report = recover("label preset 3 \"Warm");
    CHECK(report.correctedParses);
    CHECK_CONTAINS(report.correctedScript, "\"Warm\"");
    report = recover("set dimmer=");
    CHECK(report.correctedParses);
    CHECK_CONTAINS(report.correctedScript, "100");
    report = recover("store macro 1 \"I\" { sel all");
    CHECK(report.correctedParses);
    report = recover("copy preset 1 group 2");
    CHECK(report.correctedParses);
    report = recover("wait");
    CHECK(report.correctedParses);

    // Warning-only script: ok, but clamp fix offered and applied in repair.
    report = recover("set dimmer=150");
    CHECK(report.ok);
    CHECK(report.correctedScript == "set dimmer=100");
    CHECK(report.errors[0].kind == ErrorKind::OutOfRange);

    // Valid script: no errors, confidence 1.
    report = recover("sel 1..4; set dimmer=80");
    CHECK(report.ok && report.errors.empty() && report.confidence == 1.0);
    CHECK_CONTAINS(report.summary(Lang::It), "Nessun errore");

    // Salvage.
    report = recover("sel 1..4; bogusverb thing; set dimmer=50");
    CHECK(report.validCommands.size() == 2);
    CHECK(report.brokenCommands.size() == 1);
    CHECK(splitCommands("store macro 1 \"I\" { sel all; full }; go").size() == 2);
    CHECK(splitCommands("set color=#ff0000; full # comment; nope").size() == 2);

    // Localization + caret + summary.
    auto parsed = lumen::cmd2::parse("stroe preset 3");
    CHECK_CONTAINS(localizeDiagnostic(parsed.diagnostics[0], Lang::It),
                   "comando sconosciuto");
    std::string caret = renderCaret("set dimmmer=50",
                                    lumen::cmd2::parse("set dimmmer=50")
                                        .diagnostics[0]);
    CHECK_CONTAINS(caret, "^^^^^^^");
    CHECK_CONTAINS(recover("stroe preset 3").summary(Lang::It),
                   "Correzione automatica");
    CHECK(italianToPhoton("intensità") == "dimmer");
    CHECK(italianToPhoton("banana").empty());
    CHECK(errorKindName(ErrorKind::ReversedRange, Lang::It) ==
          "intervallo invertito");

    // Interactive repair session with undo.
    RepairSession session("seleziona 1..4; set colore=#ff0000");
    CHECK(!session.isClean());
    int guard = 0;
    while (!session.isClean() && guard++ < 6) CHECK(session.acceptBest());
    CHECK(session.isClean());
    CHECK(session.current() == "sel 1..4; set color=#ff0000");
    CHECK(session.stepsApplied() >= 2);
    CHECK(session.undo());
    CHECK(!session.isClean());
    CHECK(session.acceptAll());
    CHECK(session.isClean());
}


static void testMacroDebugger() {
    MacroEditorDebugger d;  // demo: intro(1) nested warm(2), cycle pair 3/4
    CHECK(d.selectedId() == 1);
    auto ex = d.preview();  // timed preview, no mutation
    CHECK(ex.ok && ex.steps.size() == 5 && ex.totalWaitSeconds == 1);
    CHECK(ex.steps[2].isWait && ex.steps[4].atSeconds == 1);
    CHECK(d.dmxFrame()[0] == 0);
    // Typed args validated before any run.
    CHECK(d.setArg("level", "90"));
    CHECK(!d.setArg("level", "150"));       // percent range
    CHECK(!d.setArg("target", "1; blackout"));  // injection rejected
    CHECK(!d.setArg("bogus", "1"));
    CHECK(d.preview().steps[1].text.find("dimmer=90") != std::string::npos);
    // Breakpoint + step + continue over nested-expanded steps.
    CHECK(d.toggleBreakpoint(4));           // nested warm set color step
    CHECK(!d.toggleBreakpoint(99));
    CHECK(d.start() && d.state() == DebugState::Paused && d.pc() == 0);
    CHECK(d.step());                        // sel 1..4
    CHECK(d.exec.model.selection.size() == 4);
    CHECK(d.step());                        // set dimmer=90
    CHECK(d.exec.model.fixtures[1].attrs["dimmer"] == 90);
    CHECK(d.dmxFrame()[0] >= 229);  // 90% -> virtual DMX ch1
    CHECK(!d.setLine(0, "sel 1"));          // edit blocked mid-session
    CHECK(d.continueRun());                 // wait, nested sel, stop at bp4
    CHECK(d.pc() == 4 && d.breakpointHits() == 1);
    CHECK(d.exec.model.fixtures[1].attrs.count("blue") == 0);
    CHECK(d.step());                        // nested set color=blu dimmer=60
    CHECK(d.state() == DebugState::Done);
    CHECK(d.exec.model.fixtures[1].attrs["blue"] == 100);
    CHECK(d.exec.model.fixtures[1].attrs["dimmer"] == 60);
    CHECK(d.virtualTime() == 1);
    CHECK(d.undoSession());                 // whole session undone
    CHECK(d.exec.model.fixtures[1].attrs.empty());
    CHECK(d.dmxFrame()[0] == 0);
    // Apply from idle = one transaction, undo restores.
    CHECK(d.apply() && d.state() == DebugState::Done);
    CHECK(d.exec.model.fixtures[2].attrs["blue"] == 100);
    CHECK(d.undoSession() && d.exec.model.fixtures[2].attrs.empty());
    // Cycle macro: preview/start fail honestly, no hang, no mutation.
    CHECK(d.select(3));
    CHECK(!d.preview().ok);
    CHECK(hasErrors(d.validateSelected()));
    CHECK(!d.start() && d.state() == DebugState::Error);
    CHECK(!d.apply());
    // Editor CRUD with validation.
    CHECK(d.select(1));
    CHECK(d.newMacro("editor1"));
    CHECK(d.addLine("wait 2"));
    CHECK(d.moveLine(2, -1));
    CHECK(d.selected()->lines[1] == "wait 2");
    CHECK(!d.setLine(0, "bogusverb 1"));    // invalid body rejected
    CHECK(d.selected()->lines[0] == "sel 1..4");
    CHECK(d.removeLine(1));
    CHECK(d.addParam("lvl", "percent", "50", false, 0, 100, true));
    CHECK(!d.addParam("lvl", "percent", "50", false, 0, 100, true));  // dup
    CHECK(!d.addParam("bad", "percent", "500", false, 0, 100, true)); // range
    CHECK(d.setLine(1, "set dimmer=$lvl"));
    CHECK(d.setArg("lvl", "33") && d.apply());
    CHECK(d.exec.model.fixtures[1].attrs["dimmer"] == 33);
    CHECK(d.undoSession());
    CHECK(d.renameSelected("editor2"));
    CHECK(d.duplicateSelected());
    CHECK(d.deleteSelected());
    // Depth cap: chain of 12 nested macros must fail expansion, not recurse.
    MacroLibrary deep;
    for (int i = 1; i <= 12; ++i) {
        MacroDef m; m.id = i; m.name = "d" + std::to_string(i);
        m.lines = {i < 12 ? "run macro d" + std::to_string(i + 1)
                          : "sel 1"};
        deep.add(m);
    }
    MacroEditorDebugger dd(deep);
    CHECK(!dd.preview().ok);
    CHECK(!dd.start());
    // C ABI smoke: state JSON carries debugger + DMX readback.
    LumenMacros* c = lumen_macros_create_demo();
    CHECK(c != nullptr);
    CHECK(lumen_macros_toggle_breakpoint(c, 1));
    CHECK(lumen_macros_debug_start(c) && lumen_macros_debug_step(c));
    char buf[32768];
    int n = lumen_macros_state_json(c, buf, sizeof buf);
    CHECK(n > 0);
    std::string json(buf, n);
    CHECK_CONTAINS(json, "\"state\":\"paused\"");
    CHECK_CONTAINS(json, "\"breakpoint\":true");
    CHECK_CONTAINS(json, "\"dmxSum\":");
    CHECK(lumen_macros_debug_continue(c));  // stops before bp step1? pc=1=bp
    lumen_macros_destroy(c);
}

int main() {
    testTextBasics();
    testMacroValidation();
    testMacroExpansion();
    testMacroLibraryOps();
    testMacroRun();
    testHelp();
    testComplete();
    testRecovery();
    testMacroDebugger();
    std::cout << "cmd3: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures ? 1 : 0;
}
