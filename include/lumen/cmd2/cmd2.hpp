// LUMEN command line / programmer language ("Photon script").
//
// Original grammar designed for LUMEN (no copied console syntax):
//
//   sel 1..8 step 2 + group:front - 3          selection algebra
//   1,3,5..9 odd                               bare selection selects
//   set dimmer=75% pan+=5 color=#ff8800 fade 2s delay 0.5s
//   set 1..8 dimmer=0..100                     spread (fan) across selection
//   store preset 3 "Warm"   store group "Front"   store cue 1.5
//   update preset 3   copy preset 3 -> preset 4   move cue 2 -> cue 5
//   delete preset 3   label preset 3 "Amber"   preset 3   (recall)
//   go cue 2   release   clear   clear all   blackout   full   off
//   var $speed = 1.5   set dimmer = $speed * 50
//   store macro 1 "Intro" { sel all; set dimmer=100; wait 1; go cue 1 }
//   run macro 1   if $speed > 1 { set dimmer=80 } else { set dimmer=40 }
//   undo / redo   ;  separates commands, # starts a comment
//
// Everything is validated before it mutates: parse -> diagnostics with
// positions -> executor applies as one undoable transaction. The AI
// translator only ever emits text that re-parses cleanly.
#pragma once
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::cmd2 {

// ---------------------------------------------------------------- diagnostics
struct Diagnostic {
    enum class Severity { Error, Warning, Hint } severity = Severity::Error;
    std::size_t pos = 0;      // byte offset in source
    std::size_t length = 1;   // span length
    std::string message;
    std::string expected;     // what the parser wanted here
    std::string suggestion;   // closest known word, when applicable
    int line = 1, column = 1; // 1-based, filled by parser
};

// ------------------------------------------------------------------- catalog
// What the language knows about the show: used by validation, autocomplete
// and the AI translator. The host app fills this from the real show file.
struct Catalog {
    std::vector<std::string> attributes = {
        "dimmer","pan","tilt","color","red","green","blue","white","amber",
        "cyan","magenta","yellow","strobe","zoom","focus","iris","frost",
        "gobo","prism","shutter","speed","effect","rotation","cto","uv"};
    std::map<std::string, std::vector<std::string>> namedValues = {
        {"gobo", {"open","dots","lines","stars","breakup"}},
        {"shutter", {"open","closed","strobe","pulse","random"}},
        {"prism", {"off","3facet","5facet","linear"}}};
    std::map<std::string, int> groups;    // name -> id
    std::map<std::string, int> presets;
    std::map<std::string, int> macros;
    int fixtureCount = 512;
    bool hasAttribute(const std::string& a) const;
};

// ----------------------------------------------------------------------- AST
enum class Verb { Select, Set, Store, Update, Copy, Move, Delete, Label,
                  Recall, Go, Release, Clear, Blackout, Full, Off, Var,
                  RunMacro, Wait, Undo, Redo, If, Help, Unknown };
enum class ObjectKind { None, Preset, Group, Cue, Macro, Fixture, Executor };

struct ObjectRef {
    ObjectKind kind = ObjectKind::None;
    double id = -1;          // cue ids may be fractional (1.5)
    std::string name;        // quoted or bare name
    bool byName = false;
};

struct SelTerm {
    enum class Kind { Range, Single, Group, All, None, Odd, Even, Invert,
                      TypeFilter, NameFilter } kind = Kind::Single;
    bool subtract = false;
    int from = 0, to = 0, step = 1;
    ObjectRef group;
    std::string text;        // filter value
};
struct Selection { std::vector<SelTerm> terms; bool empty() const { return terms.empty(); } };

struct Expr {  // tiny arithmetic over literals and $variables
    enum class Kind { Number, Variable, Add, Sub, Mul, Div, Neg } kind = Kind::Number;
    double number = 0;
    std::string variable;
    std::vector<Expr> kids;
};

struct AttrAssign {
    std::string attribute;
    enum class Op { Assign, Add, Sub } op = Op::Assign;
    enum class Value { Percent, Number, Color, Named, Spread, Center, Expr }
        valueKind = Value::Number;
    double v = 0, v2 = 0;    // Spread: v..v2
    std::string text;        // Color hex / Named value
    Expr expr;
    std::size_t pos = 0;
};

struct Command {
    Verb verb = Verb::Unknown;
    Selection selection;
    std::vector<AttrAssign> assigns;
    ObjectRef target, source;         // copy/move: source -> target
    std::string name;                 // label / store name
    std::string variable;             // var $x = expr
    Expr expr; bool hasExpr = false;
    double fade = -1, delay = -1;     // seconds
    bool clearAll = false;
    std::vector<Command> body, elseBody;   // macro body / if branches
    std::string conditionVar; std::string conditionOp; double conditionValue = 0;
    std::size_t pos = 0;
    std::string sourceText;           // original slice, for history/undo labels
};

struct ParseResult {
    std::vector<Command> commands;
    std::vector<Diagnostic> diagnostics;
    bool ok() const {
        for (auto& d : diagnostics) if (d.severity == Diagnostic::Severity::Error) return false;
        return true;
    }
};

ParseResult parse(const std::string& source, const Catalog& catalog = {});
std::string verbName(Verb v);
std::string objectKindName(ObjectKind k);
std::string describe(const Command& c);   // human summary for preview/history

// --------------------------------------------------------------------- model
struct FixtureState {
    int id = 0; std::string name, type;
    std::map<std::string, double> attrs;        // programmer values 0..100
    std::map<std::string, std::string> named;   // gobo=open ...
};
struct Preset { int id = 0; std::string name;
    std::map<int, std::map<std::string, double>> values; };
struct Group  { int id = 0; std::string name; std::vector<int> fixtures; };
struct Cue    { double id = 0; std::string name; double fade = 0;
    std::map<int, std::map<std::string, double>> values; };
struct Macro  { int id = 0; std::string name; std::vector<std::string> lines; };

struct ShowModel {
    std::map<int, FixtureState> fixtures;
    std::map<int, Preset> presets;
    std::map<int, Group> groups;
    std::map<double, Cue> cues;
    std::map<int, Macro> macros;
    std::map<std::string, double> variables;
    std::vector<int> selection;
    bool blackout = false;
    double activeCue = -1;
    void ensureFixture(int id);
    Catalog catalog() const;
};

struct ExecResult {
    bool ok = false;
    std::string message;
    std::vector<Diagnostic> diagnostics;
    std::vector<int> selection;      // selection after execution
    double waitedSeconds = 0;        // accumulated `wait` (host schedules it)
};

// Executor: one execute() call = one undo transaction (snapshot based, so
// every verb — including macro runs and AI-applied commands — is undoable).
class Executor {
public:
    ShowModel model;
    ExecResult execute(const std::string& source);
    ExecResult execute(const ParseResult& parsed);
    bool undo(); bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    std::size_t undoDepth() const { return undo_.size(); }
    const std::vector<std::string>& history() const { return history_; }
    std::vector<int> resolveSelection(const Selection& sel,
                                      std::vector<Diagnostic>* diag = nullptr) const;
    // Dry-run for AI preview: what would change, without mutating.
    std::string preview(const std::string& source) const;
private:
    struct Snapshot { ShowModel model; std::string label; };
    std::vector<Snapshot> undo_, redo_;
    std::vector<std::string> history_;
    int macroDepth_ = 0;
    ExecResult runCommands(const std::vector<Command>& cmds, bool topLevel);
    bool runOne(const Command& c, ExecResult& out);
    double eval(const Expr& e, bool& ok) const;
};

// --------------------------------------------------------------- autocomplete
struct Completion {
    std::string insert;       // text to insert (replaces current word)
    std::string display;
    std::string detail;       // kind/explanation shown next to it
    int score = 0;
};
// Context-aware: verbs at line start, attributes after `set`, object kinds
// after store/copy/..., names/ids from the catalog, named values after
// `gobo=`, $variables, colors. Fuzzy (subsequence) ranked.
std::vector<Completion> complete(const std::string& input, std::size_t cursor,
                                 const Catalog& catalog,
                                 const std::vector<std::string>& variables = {},
                                 std::size_t limit = 12);

// ------------------------------------------------------------ keyboard model
enum class Key { Char, Enter, Escape, Tab, Backspace, Delete, Left, Right,
                 Home, End, Up, Down, CtrlZ, CtrlY, CtrlA, CtrlU, CtrlK,
                 F1, Unknown };
struct KeyEvent { Key key = Key::Unknown; char32_t ch = 0; bool shift = false; };
enum class KeyAction { None, Edited, Execute, Undo, Redo, ClearLine,
                       AcceptCompletion, ShowHelp, HistoryPrev, HistoryNext };
// Pure state machine for the command-line widget: buffer, cursor, history
// browsing, completion cycling. The UI renders it; tests drive it.
class KeyboardWorkflow {
public:
    std::string buffer; std::size_t cursor = 0;
    std::vector<std::string> history; std::size_t historyIndex = 0;
    std::vector<Completion> completions; std::size_t completionIndex = 0;
    bool completionOpen = false;
    KeyAction handle(const KeyEvent& ev, const Catalog& catalog,
                     const std::vector<std::string>& variables = {});
    void pushHistory(const std::string& line);
    static std::vector<std::pair<std::string, std::string>> bindings();
private:
    std::string draft_;  // in-progress line saved while browsing history
};

// ------------------------------------------------- AI natural-language -> cmd
struct AiTranslation {
    bool ok = false;
    std::string command;       // Photon script, re-parsed and validated
    std::string explanation;   // why, in the operator's language
    double confidence = 0;     // 0..1
    std::vector<Diagnostic> diagnostics;
};
// Rule-based, offline, EN+IT. Never returns an unvalidated command: the
// candidate is parsed against the catalog and rejected if it has errors.
AiTranslation translateNatural(const std::string& utterance, const Catalog& catalog);

}  // namespace lumen::cmd2
