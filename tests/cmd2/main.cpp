// LUMEN cmd2 tests: parser, selection algebra, executor, undo, autocomplete,
// keyboard workflow, AI translation. Self-contained harness.
// Build: g++ -std=c++20 -Iinclude src/cmd2/*.cpp tests/cmd2/main.cpp
#include "lumen/cmd2/cmd2.hpp"
#include <cmath>
#include <iostream>
using namespace lumen::cmd2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_OK(expr) do { auto r_ = (expr); ++g_checks; if (!r_.ok) { \
    ++g_failures; std::cerr << "FAIL " << __LINE__ << "  " #expr " -> " \
    << r_.message << "\n"; } } while (0)

static Executor seeded() {
    Executor e;
    for (int id = 1; id <= 12; ++id) {
        e.model.ensureFixture(id);
        e.model.fixtures[id].type = id <= 6 ? "wash" : "spot";
        e.model.fixtures[id].name = (id <= 6 ? "Front " : "Back ") + std::to_string(id);
    }
    return e;
}

static void testParseBasics() {
    auto p = parse("sel 1..8 step 2 + group:front - 3");
    CHECK(p.ok()); CHECK(p.commands.size() == 1);
    CHECK(p.commands[0].verb == Verb::Select);
    CHECK(p.commands[0].selection.terms.size() == 3);
    CHECK(p.commands[0].selection.terms[0].step == 2);
    CHECK(p.commands[0].selection.terms[2].subtract);

    p = parse("set dimmer=75% pan+=5 color=#ff8800 fade 2s delay 0.5s");
    CHECK(p.ok()); CHECK(p.commands[0].assigns.size() == 3);
    CHECK(p.commands[0].assigns[0].valueKind == AttrAssign::Value::Percent);
    CHECK(p.commands[0].assigns[1].op == AttrAssign::Op::Add);
    CHECK(p.commands[0].assigns[2].text == "#ff8800");
    CHECK(p.commands[0].fade == 2); CHECK(p.commands[0].delay == 0.5);

    p = parse("1,3,5..9 odd");  // bare selection + filter
    CHECK(p.ok()); CHECK(p.commands[0].verb == Verb::Select);
    p = parse("1..8 dimmer=50");  // bare selection + assign = set
    CHECK(p.ok()); CHECK(p.commands[0].verb == Verb::Set);
    p = parse("set dimmer=0..100");  // spread
    CHECK(p.ok());
    CHECK(p.commands[0].assigns[0].valueKind == AttrAssign::Value::Spread);
    p = parse("set gobo=open pan=center");
    CHECK(p.ok());
    CHECK(p.commands[0].assigns[1].valueKind == AttrAssign::Value::Center);
    p = parse("store preset 3 \"Warm\"; store cue 1.5 fade 3; go cue 1.5");
    CHECK(p.ok()); CHECK(p.commands.size() == 3);
    CHECK(p.commands[0].target.name == "Warm");
    CHECK(p.commands[1].target.id == 1.5);
    p = parse("copy preset 3 -> preset 4");
    CHECK(p.ok()); CHECK(p.commands[0].source.id == 3);
    CHECK(p.commands[0].target.id == 4);
    p = parse("copy preset 3 at 4");  // kind inherited
    CHECK(p.ok()); CHECK(p.commands[0].target.kind == ObjectKind::Preset);
    p = parse("var $speed = 1.5 * 2 + 1");
    CHECK(p.ok()); CHECK(p.commands[0].variable == "speed");
    p = parse("store macro 1 \"Intro\" { sel all; set dimmer=100; wait 1 }");
    CHECK(p.ok()); CHECK(p.commands[0].body.size() == 3);
    p = parse("if $speed > 1 { set dimmer=80 } else { set dimmer=40 }");
    CHECK(p.ok()); CHECK(p.commands[0].elseBody.size() == 1);
    p = parse("# comment\nsel 1..4 # trailing\nset dimmer=10");
    CHECK(p.ok()); CHECK(p.commands.size() == 2);
    p = parse("SEL 1 THRU 4");  // case-insensitive, thru
    CHECK(p.ok()); CHECK(p.commands[0].selection.terms[0].to == 4);
    p = parse(""); CHECK(p.ok()); CHECK(p.commands.empty());
    p = parse(";;;"); CHECK(p.ok()); CHECK(p.commands.empty());
}

static void testDiagnostics() {
    auto p = parse("stroe preset 3");  // typo verb -> suggestion
    CHECK(!p.ok());
    CHECK(p.diagnostics[0].suggestion == "store");
    CHECK(p.diagnostics[0].pos == 0);
    CHECK(p.diagnostics[0].line == 1 && p.diagnostics[0].column == 1);
    p = parse("set dimmmer=50");
    CHECK(!p.ok()); CHECK(p.diagnostics[0].suggestion == "dimmer");
    CHECK(p.diagnostics[0].column == 5);
    p = parse("set dimmer=");
    CHECK(!p.ok()); CHECK(!p.diagnostics[0].expected.empty());
    p = parse("sel 8..2");
    CHECK(!p.ok());  // reversed range
    p = parse("set gobo=banana");
    CHECK(!p.ok()); CHECK(!p.diagnostics[0].expected.empty());
    p = parse("store banana 3");
    CHECK(!p.ok());
    p = parse("sel 1..4\nset dimmer=@");
    CHECK(!p.ok());
    bool line2 = false;
    for (auto& d : p.diagnostics) if (d.line == 2) line2 = true;
    CHECK(line2);
    p = parse("set dimmer=150");  // warning, not error
    CHECK(p.ok());
    CHECK(p.diagnostics.size() == 1);
    CHECK(p.diagnostics[0].severity == Diagnostic::Severity::Warning);
    p = parse("label preset 3 \"unterminated");
    CHECK(!p.ok());
    p = parse("copy preset 1 -> group 2");  // cross-kind
    CHECK(!p.ok());
}

static void testSelectionAlgebra() {
    Executor e = seeded();
    CHECK_OK(e.execute("sel 1..8 step 2"));
    CHECK(e.model.selection == std::vector<int>({1, 3, 5, 7}));
    CHECK_OK(e.execute("sel 1..6 - 2,4"));
    CHECK(e.model.selection == std::vector<int>({1, 3, 5, 6}));
    CHECK_OK(e.execute("sel 1..10 odd"));
    CHECK(e.model.selection == std::vector<int>({1, 3, 5, 7, 9}));
    CHECK_OK(e.execute("sel even"));
    CHECK(e.model.selection.size() == 6);
    CHECK_OK(e.execute("sel 1..3 invert"));
    CHECK(e.model.selection.size() == 9);
    CHECK_OK(e.execute("sel type:wash"));
    CHECK(e.model.selection.size() == 6);
    CHECK_OK(e.execute("sel name:back"));
    CHECK(e.model.selection.size() == 6);
    CHECK_OK(e.execute("sel 1..4; store group 1 \"Front\"; sel none; sel group:front"));
    CHECK(e.model.selection == std::vector<int>({1, 2, 3, 4}));
    CHECK_OK(e.execute("group front"));
    CHECK(e.model.selection.size() == 4);
    auto r = e.execute("sel group:nope");
    CHECK(!r.ok);  // unknown group is an error, selection unchanged
    CHECK(e.model.selection.size() == 4);
}

static void testSetAndSpread() {
    Executor e = seeded();
    CHECK_OK(e.execute("set 1..4 dimmer=0..100"));
    CHECK(e.model.fixtures[1].attrs["dimmer"] == 0);
    CHECK(std::abs(e.model.fixtures[2].attrs["dimmer"] - 33.333) < 0.01);
    CHECK(e.model.fixtures[4].attrs["dimmer"] == 100);
    CHECK_OK(e.execute("set dimmer+=10"));  // selection kept from set
    CHECK(e.model.fixtures[4].attrs["dimmer"] == 100);  // clamped
    CHECK(std::abs(e.model.fixtures[1].attrs["dimmer"] - 10) < 0.001);
    CHECK_OK(e.execute("set 1 color=#ff8800"));
    CHECK(e.model.fixtures[1].attrs["red"] == 100);
    CHECK(std::abs(e.model.fixtures[1].attrs["green"] - 53.33) < 0.1);
    CHECK(e.model.fixtures[1].attrs["blue"] == 0);
    CHECK_OK(e.execute("set 1 gobo=dots pan=center"));
    CHECK(e.model.fixtures[1].named["gobo"] == "dots");
    CHECK(e.model.fixtures[1].attrs["pan"] == 50);
    CHECK_OK(e.execute("full 2")); CHECK(e.model.fixtures[2].attrs["dimmer"] == 100);
    CHECK_OK(e.execute("off 2"));  CHECK(e.model.fixtures[2].attrs["dimmer"] == 0);
    Executor empty = seeded();
    CHECK(!empty.execute("set dimmer=50").ok);  // no selection
}

static void testObjectsCrud() {
    Executor e = seeded();
    CHECK_OK(e.execute("set 1..4 dimmer=80; store preset 3 \"Warm\""));
    CHECK_OK(e.execute("clear all"));
    CHECK(e.model.fixtures[1].attrs.empty());
    CHECK_OK(e.execute("preset warm"));  // recall by name
    CHECK(e.model.fixtures[1].attrs["dimmer"] == 80);
    CHECK_OK(e.execute("set 1..2 dimmer=20; update preset 3"));
    CHECK(e.model.presets[3].values.size() == 2);
    CHECK_OK(e.execute("copy preset 3 -> preset 4"));
    CHECK(e.model.presets.count(4));
    CHECK(!e.execute("copy preset 3 -> preset 4").ok);  // destination exists
    CHECK_OK(e.execute("move preset 4 -> preset 5"));
    CHECK(!e.model.presets.count(4) && e.model.presets.count(5));
    CHECK_OK(e.execute("label preset 5 \"Amber\""));
    CHECK(e.model.presets[5].name == "Amber");
    CHECK_OK(e.execute("delete preset amber"));
    CHECK(!e.model.presets.count(5));
    CHECK(!e.execute("delete preset 99").ok);
    CHECK_OK(e.execute("store preset \"Auto\""));  // auto id
    CHECK(e.model.presets.size() == 2);
    // cues + go next
    CHECK_OK(e.execute("set 1..4 dimmer=10; store cue 1 fade 2"));
    CHECK_OK(e.execute("set 1..4 dimmer=90; store cue 2"));
    CHECK_OK(e.execute("go cue 1"));
    CHECK(e.model.activeCue == 1);
    CHECK(e.model.fixtures[1].attrs["dimmer"] == 10);
    CHECK_OK(e.execute("go"));
    CHECK(e.model.activeCue == 2);
    CHECK(e.model.fixtures[1].attrs["dimmer"] == 90);
    CHECK(!e.execute("go").ok);  // no next cue, state rolled back
    CHECK(e.model.activeCue == 2);
    CHECK_OK(e.execute("release"));
    CHECK(e.model.activeCue == -1);
    CHECK(e.model.fixtures[1].attrs.empty());
}

static void testVariablesMacrosIf() {
    Executor e = seeded();
    CHECK_OK(e.execute("var $speed = 2; set 1 dimmer = $speed * 25"));
    CHECK(e.model.fixtures[1].attrs["dimmer"] == 50);
    CHECK(!e.execute("set 1 dimmer = $nope").ok);
    CHECK(e.model.fixtures[1].attrs["dimmer"] == 50);  // rollback
    CHECK_OK(e.execute("if $speed > 1 { set 1 dimmer=80 } else { set 1 dimmer=40 }"));
    CHECK(e.model.fixtures[1].attrs["dimmer"] == 80);
    CHECK_OK(e.execute("var $speed = 0; if $speed > 1 { set 1 dimmer=80 } "
                       "else { set 1 dimmer=40 }"));
    CHECK(e.model.fixtures[1].attrs["dimmer"] == 40);
    CHECK_OK(e.execute("store macro 1 \"Intro\" { sel 1..4; set dimmer=100; wait 0.5 }"));
    CHECK_OK(e.execute("clear all"));
    auto r = e.execute("run macro intro");
    CHECK(r.ok); CHECK(r.waitedSeconds == 0.5);
    CHECK(e.model.fixtures[3].attrs["dimmer"] == 100);
    // recursion guard
    CHECK_OK(e.execute("store macro 2 \"Loop\" { run macro 2 }"));
    CHECK(!e.execute("run macro 2").ok);
}

static void testUndoTransactions() {
    Executor e = seeded();
    CHECK_OK(e.execute("set 1..4 dimmer=80"));
    CHECK_OK(e.execute("store preset 1; delete preset 1; set 1 dimmer=5"));
    CHECK(e.undoDepth() == 2);  // multi-command = one transaction
    CHECK_OK(e.execute("undo"));
    CHECK(e.model.fixtures[1].attrs["dimmer"] == 80);
    CHECK_OK(e.execute("undo"));
    CHECK(e.model.fixtures[1].attrs.empty());
    CHECK(!e.execute("undo").ok);
    CHECK_OK(e.execute("redo"));
    CHECK(e.model.fixtures[1].attrs["dimmer"] == 80);
    CHECK_OK(e.execute("set 1 dimmer=1"));  // new branch clears redo
    CHECK(!e.canRedo());
    // failed transaction is atomic
    CHECK(!e.execute("set 1 dimmer=77; delete preset 99").ok);
    CHECK(e.model.fixtures[1].attrs["dimmer"] == 1);
    // blackout + preview does not mutate
    CHECK(e.preview("blackout on").find("BLACKOUT") != std::string::npos);
    CHECK(!e.model.blackout);
    CHECK_OK(e.execute("blackout"));
    CHECK(e.model.blackout);
    CHECK_OK(e.execute("undo"));
    CHECK(!e.model.blackout);
    CHECK(e.history().size() >= 5);
}

static void testAutocomplete() {
    Catalog cat; cat.groups["front"] = 1; cat.presets["warm"] = 3;
    cat.macros["intro"] = 1;
    auto c = complete("st", 2, cat);
    CHECK(!c.empty() && c[0].insert == "store");
    c = complete("", 0, cat);
    CHECK(c.size() > 5);
    c = complete("store ", 6, cat);
    CHECK(!c.empty() && c[0].insert == "preset");
    c = complete("set dim", 7, cat);
    CHECK(!c.empty() && c[0].insert == "dimmer=");
    c = complete("set gobo=", 9, cat);
    CHECK(!c.empty());  // named values
    bool hasOpen = false;
    for (auto& x : c) if (x.insert == "open") hasOpen = true;
    CHECK(hasOpen);
    c = complete("preset wa", 9, cat);
    CHECK(!c.empty() && c[0].insert == "warm");
    c = complete("sel gr", 6, cat);
    bool hasGroup = false;
    for (auto& x : c) if (x.insert == "group:front") hasGroup = true;
    CHECK(hasGroup);
    c = complete("set dimmer=$sp", 14, cat, {"speed"});
    CHECK(!c.empty() && c[0].insert == "$speed");
    c = complete("set color=", 10, cat);
    CHECK(!c.empty() && c[0].insert[0] == '#');
    c = complete("xyzqq", 5, cat);
    CHECK(c.empty());
}

static void testKeyboard() {
    Catalog cat; cat.groups["front"] = 1;
    KeyboardWorkflow kb;
    for (char ch : std::string("st"))
        kb.handle({Key::Char, char32_t(ch), false}, cat);
    CHECK(kb.buffer == "st" && kb.cursor == 2);
    CHECK(kb.handle({Key::Tab, 0, false}, cat) == KeyAction::AcceptCompletion);
    CHECK(kb.buffer == "store");
    kb.handle({Key::Tab, 0, false}, cat);  // cycle
    CHECK(kb.buffer != "store");
    kb.handle({Key::Escape, 0, false}, cat);  // closes completion first
    CHECK(!kb.completionOpen && !kb.buffer.empty());
    kb.handle({Key::Escape, 0, false}, cat);  // then clears
    CHECK(kb.buffer.empty());
    kb.pushHistory("sel 1..4"); kb.pushHistory("set dimmer=50");
    kb.buffer = "draft"; kb.cursor = 5;
    CHECK(kb.handle({Key::Up, 0, false}, cat) == KeyAction::HistoryPrev);
    CHECK(kb.buffer == "set dimmer=50");
    kb.handle({Key::Up, 0, false}, cat);
    CHECK(kb.buffer == "sel 1..4");
    kb.handle({Key::Down, 0, false}, cat);
    kb.handle({Key::Down, 0, false}, cat);
    CHECK(kb.buffer == "draft");  // draft restored
    CHECK(kb.handle({Key::CtrlZ, 0, false}, cat) == KeyAction::Undo);
    CHECK(kb.handle({Key::CtrlY, 0, false}, cat) == KeyAction::Redo);
    CHECK(kb.handle({Key::Enter, 0, false}, cat) == KeyAction::Execute);
    kb.buffer = "abc"; kb.cursor = 3;
    kb.handle({Key::CtrlU, 0, false}, cat);
    CHECK(kb.buffer.empty());
    CHECK(KeyboardWorkflow::bindings().size() >= 10);
}

static void testAiTranslate() {
    Catalog cat; cat.groups["front"] = 1;
    auto t = translateNatural("turn fixtures 1 to 8 to 50 percent", cat);
    CHECK(t.ok); CHECK(t.command == "set 1..8 dimmer=50");
    CHECK(t.confidence > 0.8);
    t = translateNatural("accendi i fari 1-8 al 50%", cat);
    CHECK(t.ok); CHECK(t.command.find("dimmer=50") != std::string::npos);
    t = translateNatural("make the front group red", cat);
    CHECK(t.ok); CHECK(t.command.find("group:front") != std::string::npos);
    CHECK(t.command.find("color=#ff0000") != std::string::npos);
    t = translateNatural("rendi blu tutti i fari", cat);
    CHECK(t.ok); CHECK(t.command.find("color=#0000ff") != std::string::npos);
    t = translateNatural("blackout", cat);
    CHECK(t.ok && t.command == "blackout on");
    t = translateNatural("salva come preset 3", cat);
    CHECK(t.ok && t.command == "store preset 3");
    t = translateNatural("spegni tutto", cat);
    CHECK(t.ok); CHECK(t.command.find("dimmer=0") != std::string::npos);
    t = translateNatural("fade fixtures 1 to 4 to 100% in 3 seconds", cat);
    CHECK(t.ok); CHECK(t.command.find("fade 3s") != std::string::npos);
    t = translateNatural("annulla", cat);
    CHECK(t.ok && t.command == "undo");
    t = translateNatural("please do something artistic", cat);
    CHECK(!t.ok); CHECK(t.command.empty());
    // every accepted translation really parses + executes on a seeded rig
    Executor e = seeded();
    CHECK_OK(e.execute("sel 1..4; store group 1 \"Front\""));
    t = translateNatural("make the front group red at 80%", cat);
    CHECK(t.ok);
    CHECK_OK(e.execute(t.command));
    CHECK(e.model.fixtures[1].attrs["red"] == 100);
    CHECK(e.model.fixtures[1].attrs["dimmer"] == 80);
    CHECK_OK(e.execute("undo"));  // AI-applied change is undoable
}

int main() {
    testParseBasics(); testDiagnostics(); testSelectionAlgebra();
    testSetAndSpread(); testObjectsCrud(); testVariablesMacrosIf();
    testUndoTransactions(); testAutocomplete(); testKeyboard();
    testAiTranslate();
    std::cout << "cmd2 tests: " << g_checks << " checks, "
              << g_failures << " failures\n";
    return g_failures ? 1 : 0;
}
