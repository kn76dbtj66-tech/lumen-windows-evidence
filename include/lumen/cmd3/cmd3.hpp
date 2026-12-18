#pragma once
// LUMEN cmd3 — command depth layer (depth 3) on top of cmd2 "Photon script".
//
// Four operator-facing systems, all offline / zero-cost / demo-only (virtual
// model, nothing transmits):
//
//  1. Macros with depth: typed parameters with defaults and ranges, nested
//     calls with arguments (`run macro intro level=80`), cycle detection,
//     expansion preview with a timed step plan, safety audit (destructive /
//     blackout / full), tags+categories+favorites, ranked search, version
//     history with rollback, atomic text import/export, sync with the cmd2
//     show model, execution as ONE undoable cmd2 transaction.
//  2. Syntax help IT/EN: a topic catalog (every verb + concepts), alias and
//     fuzzy search in both languages, contextual help for the cursor,
//     rendered topic pages and a Markdown cheat sheet. Every example in the
//     catalog is machine-checked to parse cleanly against cmd2.
//  3. Autocomplete depth: context analysis, macro names with signatures,
//     macro argument names, help topics, history lines, snippets with tab
//     stops, frequency/recency/favorite ranking, diacritic-folded fuzzy
//     matching, ghost text and a completion session state machine.
//  4. Error recovery IT/EN: diagnostics classified and explained in plain
//     Italian or English with a caret render, ranked automatic fixes that
//     are *verified by re-parsing* before being offered, iterative repair
//     to a corrected script, salvage of the valid commands from a broken
//     script, Italian-word and decimal-comma repairs, and an interactive
//     repair session with undo.
//
// Original LUMEN grammar only; no copied console syntax. AI hooks: help and
// recovery explanations are plain localized strings a copilot can quote,
// macro expansion/preview is the validated-intent path (preview -> apply as
// one undoable transaction), completion ranking exposes its reasons.
#include "lumen/cmd2/cmd2.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::cmd3 {

using cmd2::Catalog;
using cmd2::Diagnostic;

// ------------------------------------------------------------------ language
enum class Lang { En, It };
// Accepts "it", "it-IT", "italiano", "en", "en-GB", "english"; default En.
Lang parseLang(const std::string& tag);
std::string langTag(Lang l);  // "en" / "it"

struct Localized {
    std::string en, it;
    const std::string& get(Lang l) const { return l == Lang::It ? it : en; }
};

// Lowercase + fold Latin diacritics (à->a, è->e, ...) for search/matching.
std::string fold(const std::string& s);
// Fuzzy subsequence score on folded text; -1 = no match. Prefix ranks best,
// word-boundary hits get a bonus. Exposed for ranking transparency/tests.
int fuzzyScore(const std::string& query, const std::string& candidate);
// Levenshtein distance on folded text.
int editDistance(const std::string& a, const std::string& b);

// -------------------------------------------------------------------- macros
enum class ParamType { Number, Percent, Text, Selection, Color, Bool };
std::string paramTypeName(ParamType t, Lang lang = Lang::En);
std::optional<ParamType> paramTypeFromName(const std::string& name);

struct MacroParam {
    std::string name;                       // referenced as $name in the body
    ParamType type = ParamType::Number;
    std::string defaultValue;               // empty + required => must pass
    bool required = false;
    double minValue = 0, maxValue = 100;    // Number/Percent range check
    bool hasRange = false;
    Localized description;
    bool hasDefault() const { return !defaultValue.empty(); }
};

struct MacroRevision {
    int version = 1;
    std::vector<std::string> lines;
    std::string note;
};

struct MacroDef {
    int id = 0;
    std::string name;
    std::vector<std::string> lines;         // Photon script, $param placeholders
    std::vector<MacroParam> params;
    std::vector<std::string> tags;
    std::string category;
    Localized description;
    bool favorite = false;
    int version = 1;
    std::vector<MacroRevision> history;     // previous bodies, oldest first
    std::int64_t runCount = 0;
    std::int64_t lastRunTick = -1;          // host logical clock, -1 = never
    const MacroParam* param(const std::string& name) const;
    std::string signature() const;          // intro(level=80, name)
};

struct Issue {
    enum class Severity { Error, Warning } severity = Severity::Error;
    std::string code;                       // stable machine code
    Localized message;
    int line = -1;                          // body line index, -1 = whole macro
    bool isError() const { return severity == Severity::Error; }
};
bool hasErrors(const std::vector<Issue>& issues);

// Names of macros a body calls (`run macro X ...` / `macro X`), in order.
std::vector<std::string> macroCallsIn(const std::vector<std::string>& lines);
// $names referenced by a body (placeholders), excluding `var $x = ...` locals.
std::vector<std::string> placeholdersIn(const std::vector<std::string>& lines);

// Static validation: identity, params (dupes, defaults in range/type),
// body parses after substituting defaults/samples, unknown placeholders,
// self-call, destructive/blackout/full warnings, total wait.
std::vector<Issue> validateMacro(const MacroDef& def,
                                 const Catalog& catalog = {});

struct MacroSafety {
    bool destructive = false;   // delete / clear all
    bool blackout = false;
    bool full = false;          // full / dimmer=100
    bool storesObjects = false;
    double totalWaitSeconds = 0;
    int nestedCalls = 0;
    Localized summary() const;  // one-line human audit, IT/EN
};
MacroSafety auditMacro(const MacroDef& def);

struct ExpansionStep {
    int depth = 0;              // 0 = top macro body
    std::string macroName;
    int sourceLine = -1;        // line index inside that macro
    std::string text;           // fully expanded command text
    double atSeconds = 0;       // cumulative wait offset when it runs
    bool isWait = false;
};
struct Expansion {
    bool ok = false;
    std::string script;                     // expanded, re-parsed clean
    std::vector<ExpansionStep> steps;
    std::vector<Issue> issues;
    double totalWaitSeconds = 0;
    std::string preview(Lang lang = Lang::En) const;  // timed plan, human text
};

enum class ImportPolicy { Fail, Skip, Replace, Rename };
struct ImportReport {
    bool ok = false;
    int imported = 0, skipped = 0, renamed = 0;
    std::vector<Issue> issues;              // line = source line (1-based)
};

class MacroLibrary {
public:
    // Validates before storing; on error nothing changes. `replace` allows
    // overwriting the same id (version/history are preserved+extended).
    std::vector<Issue> add(MacroDef def, bool replace = false,
                           const Catalog& catalog = {});
    bool remove(int id);
    bool removeByName(const std::string& name);
    const MacroDef* find(int id) const;
    const MacroDef* findByName(const std::string& name) const;  // folded match
    const std::vector<MacroDef>& all() const { return macros_; }
    std::size_t size() const { return macros_.size(); }
    int nextFreeId() const;

    std::vector<Issue> rename(int id, const std::string& newName);
    // Duplicate under a fresh id/name; returns new id or -1 (+issues).
    int duplicate(int id, const std::string& newName,
                  std::vector<Issue>* issues = nullptr);
    // Replace body: bumps version, archives the old body as a revision.
    std::vector<Issue> updateBody(int id, std::vector<std::string> lines,
                                  const std::string& note = "",
                                  const Catalog& catalog = {});
    bool rollback(int id, int version);     // restore an archived body
    bool setFavorite(int id, bool fav);

    // Ranked search over name/tags/category/descriptions (folded, IT/EN).
    std::vector<const MacroDef*> search(const std::string& query,
                                        const std::string& tag = "",
                                        const std::string& category = "",
                                        bool favoritesOnly = false,
                                        std::size_t limit = 50) const;
    std::vector<std::string> categories() const;
    std::vector<std::string> tags() const;

    // Call graph: macro id -> ids it calls (resolved; unresolved omitted).
    std::map<int, std::vector<int>> callGraph() const;
    std::vector<int> dependencies(int id) const;   // transitive, sorted
    std::vector<int> dependents(int id) const;     // who (transitively) calls it
    // Each cycle as a path of ids, e.g. {1,2,1}. Empty = acyclic.
    std::vector<std::vector<int>> findCycles() const;
    std::vector<Issue> validateAll(const Catalog& catalog = {}) const;

    // Expand params + nested calls into one validated script.
    Expansion expand(int id, const std::map<std::string, std::string>& args = {},
                     const Catalog& catalog = {}) const;
    Expansion expandByName(const std::string& name,
                           const std::map<std::string, std::string>& args = {},
                           const Catalog& catalog = {}) const;
    // Preview (no mutation) / run as ONE undoable cmd2 transaction.
    std::string preview(cmd2::Executor& exec, int id,
                        const std::map<std::string, std::string>& args = {},
                        Lang lang = Lang::En);
    cmd2::ExecResult run(cmd2::Executor& exec, int id,
                         const std::map<std::string, std::string>& args = {},
                         std::int64_t tick = -1);

    // Text interchange (own format, documented in src/cmd3/README.md).
    std::string exportText() const;
    ImportReport importText(const std::string& text,
                            ImportPolicy policy = ImportPolicy::Fail,
                            const Catalog& catalog = {});

    // Bridge to the cmd2 show model (params/tags are library-side metadata;
    // the model stores plain lines, so syncing back keeps metadata by id).
    int importFromModel(const cmd2::ShowModel& model);
    void syncToModel(cmd2::ShowModel& model) const;

private:
    std::vector<MacroDef> macros_;
    MacroDef* findMut(int id);
    Expansion expandRec(const MacroDef& def,
                        const std::map<std::string, std::string>& args,
                        const Catalog& catalog, int depth,
                        std::vector<int>& stack, Expansion& out) const;
};

// ---------------------------------------------------------------------- help
struct HelpTopic {
    std::string id;                         // "set", "selection", "macro-params"
    std::vector<std::string> aliases;       // EN + IT trigger words
    std::string category;                   // select/program/objects/system/...
    std::string syntax;                     // grammar line
    Localized title, summary, details;
    std::vector<std::string> examples;      // must parse cleanly (checked)
    std::vector<std::string> seeAlso;       // topic ids
};
const std::vector<HelpTopic>& helpTopics();
const HelpTopic* findHelp(const std::string& query);  // exact alias, else fuzzy
struct HelpHit { const HelpTopic* topic; int score; };
std::vector<HelpHit> searchHelp(const std::string& query,
                                std::size_t limit = 8);
std::string renderHelp(const HelpTopic& topic, Lang lang = Lang::En);
std::string cheatSheet(Lang lang = Lang::En);         // Markdown, all topics
// Help for what the operator is typing right now (verb/context at cursor).
const HelpTopic* contextualHelp(const std::string& input, std::size_t cursor);
// Returns "topic: example" strings that fail to parse; empty = catalog sound.
std::vector<std::string> validateHelpExamples(const Catalog& catalog = {});

// -------------------------------------------------------------- autocomplete
enum class CompletionKind { Verb, ObjectKind, Attribute, AttrValue, Macro,
                            MacroArg, HelpTopic, Variable, Selection,
                            History, Snippet, ObjectName };
std::string completionKindName(CompletionKind k, Lang lang = Lang::En);

struct CompletionItem {
    std::string insert;         // replaces the current word
    std::string display;
    std::string detail;         // localized explanation
    CompletionKind kind = CompletionKind::Verb;
    int score = 0;
    std::string reason;         // localized ranking reason (explainability)
    std::vector<std::size_t> tabStops;  // offsets inside insert (snippets)
    bool isSnippet() const { return !tabStops.empty(); }
};

struct CompletionContext {
    CompletionKind kind = CompletionKind::Verb;
    std::string word;           // partial word at cursor
    std::size_t wordStart = 0;
    std::string segment;        // current command segment before the word
    std::string macroName;      // when completing macro args
    std::string attribute;      // when completing an attribute value
};
CompletionContext analyzeContext(const std::string& input, std::size_t cursor);

struct Snippet {
    std::string trigger;        // typed word that offers it
    std::string body;           // with ${1:placeholder} tab stops
    Localized detail;
};
const std::vector<Snippet>& snippets();
// Expand ${n:text} markers: returns plain text + tab-stop offsets.
std::pair<std::string, std::vector<std::size_t>> expandSnippet(
    const std::string& body);

class CompletionEngine {
public:
    Catalog catalog;
    std::vector<MacroDef> macros;           // for names/signatures/args
    std::vector<std::string> variables;
    std::vector<std::string> history;       // most recent last

    void recordHistory(const std::string& line);
    void recordAccepted(const std::string& insert);  // frequency learning
    int frequency(const std::string& insert) const;

    std::vector<CompletionItem> complete(const std::string& input,
                                         std::size_t cursor,
                                         Lang lang = Lang::En,
                                         std::size_t limit = 12) const;
    // Inline ghost suffix for the best prefix completion ("" if none).
    std::string ghostText(const std::string& input, std::size_t cursor,
                          Lang lang = Lang::En) const;
private:
    std::map<std::string, int> freq_;
};

struct AppliedCompletion { std::string text; std::size_t cursor = 0; };
// Replace the word at cursor with the item; cursor lands on first tab stop
// (snippets) or after the inserted text (+ trailing space when sensible).
AppliedCompletion applyCompletion(const std::string& input, std::size_t cursor,
                                  const CompletionItem& item);

// Pure state machine for the completion popup: open/cycle/accept/cancel.
class CompletionSession {
public:
    bool open = false;
    std::vector<CompletionItem> items;
    std::size_t index = 0;
    void show(std::vector<CompletionItem> list);
    void close();
    const CompletionItem* current() const;
    const CompletionItem* next();       // wraps
    const CompletionItem* previous();   // wraps
    // Accept current into buffer; closes. Returns false when nothing open.
    bool accept(std::string& buffer, std::size_t& cursor);
};

// ------------------------------------------------------------ error recovery
enum class ErrorKind { UnknownVerb, UnknownAttribute, UnknownValue,
                       UnknownObjectKind, MissingValue, MissingToken,
                       UnexpectedToken, UnterminatedString, ReversedRange,
                       CrossKind, OutOfRange, UnknownCharacter, Generic };
std::string errorKindName(ErrorKind k, Lang lang = Lang::En);
ErrorKind classify(const Diagnostic& diag, const std::string& source);

struct TextEdit { std::size_t pos = 0, length = 0; std::string replacement; };
struct Fix {
    Localized title;
    TextEdit edit;
    double confidence = 0;      // 0..1, after re-parse verification
    bool verified = false;      // applying it strictly reduces error count
};
struct RecoveredError {
    Diagnostic diag;
    ErrorKind kind = ErrorKind::Generic;
    Localized explanation;      // plain-language, IT/EN
    std::vector<Fix> fixes;     // ranked, best first
};
struct RecoveryReport {
    bool ok = false;                    // original parses (warnings allowed)
    std::vector<RecoveredError> errors;
    std::string correctedScript;        // best-effort repair (may == input)
    bool correctedParses = false;
    double confidence = 0;              // confidence in correctedScript
    std::vector<std::string> validCommands;    // salvage: segments that parse
    std::vector<std::string> brokenCommands;   // salvage: segments that don't
    std::string summary(Lang lang = Lang::En) const;
};

// Full recovery analysis. Fixes are generated from diagnostics + IT/EN typo
// knowledge, each verified by re-parsing; the corrected script is built by
// iteratively applying the best verified fix (bounded rounds).
RecoveryReport recover(const std::string& source, const Catalog& catalog = {});
// Localized one-line message for a cmd2 diagnostic (known templates).
std::string localizeDiagnostic(const Diagnostic& diag, Lang lang = Lang::En);
// Source line + caret span under the offending text.
std::string renderCaret(const std::string& source, const Diagnostic& diag);
// Split a script into top-level commands (; / newline, quote+brace aware).
std::vector<std::string> splitCommands(const std::string& source);
// Italian operator word -> Photon verb/attribute, if known ("" otherwise).
std::string italianToPhoton(const std::string& word);

// Interactive repair: accept/reject fixes one at a time, with undo.
class RepairSession {
public:
    explicit RepairSession(std::string source, Catalog catalog = {});
    const std::string& current() const { return current_; }
    const RecoveryReport& report() const { return report_; }
    bool isClean() const { return report_.ok; }
    bool acceptFix(std::size_t errorIndex, std::size_t fixIndex);
    bool acceptBest();                  // best fix of the first error
    bool acceptAll();                   // jump to correctedScript
    bool undo();
    bool canUndo() const { return !past_.empty(); }
    int stepsApplied() const { return steps_; }
private:
    Catalog catalog_;
    std::string current_;
    RecoveryReport report_;
    std::vector<std::string> past_;
    int steps_ = 0;
    void refresh();
};

}  // namespace lumen::cmd3
