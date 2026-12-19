#pragma once
// S02.06 command palette / global search across show (Vega).
// Standalone C++20 stdlib-only model: fuzzy index over fixtures, groups,
// presets, cues, executors, pages and actions; ranking
// exact > prefix > word-prefix > substring > typo/subsequence, plus a
// bounded recency bonus; keyboard-navigation model; validated action
// dispatch *intents* (demo only). IT/EN aliases throughout.
//
// Safety: core dispatch never executes anything. It produces a validated
// intent record; the bridge executor applies it on the virtual console
// only (select/recall/GO/blackout/master), snapshot-undoable, and
// retracts the intent via retract_last() if execution fails. Physical-output verbs
// (DMX TX, Art-Net/sACN send, RDM, laser) are BLOCKED unconditionally in
// demo mode. No network, no hardware, no file I/O.
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::palette {

enum class Kind { Fixture, Group, Preset, Cue, Executor, Page, Action };
const char* kind_name(Kind k);        // "fixture" ...
const char* kind_name_it(Kind k);     // "faro" ...
std::optional<Kind> kind_from_word(const std::string& word);  // IT/EN, prefixes

enum class Tier {
    Recent,        // empty query: recency order
    Exact,         // title or number exact
    AliasExact,
    Prefix,
    WordPrefix,
    Substring,
    Typo,          // edit distance 1..2 on a token
    Fuzzy,         // subsequence
    None
};
const char* tier_name(Tier t);

struct Entry {
    std::string id;                    // stable, [a-z0-9._-]
    Kind kind = Kind::Action;
    std::string title;                 // display (EN canonical in demo)
    std::string subtitle;              // e.g. "Universe 1 · addr 101 (SIM)"
    std::vector<std::string> aliases;  // IT/EN synonyms, abbreviations
    int number = -1;                   // fixture/cue/executor number, -1 none
    bool enabled = true;
    bool requires_confirmation = false;
    std::string default_verb;          // empty -> per-kind default
    std::uint64_t last_used_tick = 0;  // 0 = never
    Entry() = default;
    Entry(std::string id_, Kind kind_, std::string title_, std::string sub,
          std::vector<std::string> aliases_, int number_ = -1,
          bool enabled_ = true, bool confirm = false)
        : id(std::move(id_)), kind(kind_), title(std::move(title_)),
          subtitle(std::move(sub)), aliases(std::move(aliases_)),
          number(number_), enabled(enabled_), requires_confirmation(confirm) {}
};

enum class AddError { Ok, EmptyId, BadIdChars, EmptyTitle, DuplicateId, BadNumber };
const char* add_error_name(AddError e);

struct Query {
    std::string text;
    std::optional<Kind> kind_filter;   // explicit filter wins over "cue:" prefix
    std::size_t limit = 20;
    bool include_disabled = false;
    std::uint64_t now_tick = 0;        // for recency decay
};

struct Result {
    std::string id;
    Kind kind = Kind::Action;
    std::string title;
    std::string subtitle;
    int score_milli = 0;               // 0..~1100, deterministic
    Tier tier = Tier::None;
    std::string matched;               // field/alias that matched (explain)
    bool enabled = true;
};

struct ParsedQuery {
    std::optional<Kind> kind_filter;
    std::string text;                  // remainder after "cue:"/"scena:" prefix
};
ParsedQuery parse_query(const std::string& raw);

// Lowercase, fold Latin accents (à->a, è->e, ...), punctuation -> space,
// collapse whitespace. Exposed for tests / reuse.
std::string normalize(const std::string& s);
int edit_distance(const std::string& a, const std::string& b);  // Levenshtein

class Index {
public:
    AddError add(Entry e);
    bool remove(const std::string& id);
    void clear();
    std::size_t size() const { return entries_.size(); }
    std::size_t count(Kind k) const;
    const Entry* find(const std::string& id) const;
    bool record_use(const std::string& id, std::uint64_t tick);
    bool set_last_used(const std::string& id, std::uint64_t tick);
    std::vector<Result> search(const Query& q) const;
    std::string export_json() const;   // index dump (escaped), SIM-labelled
private:
    std::vector<Entry> entries_;
};

// ---- keyboard navigation model -------------------------------------------
enum class Key { Up, Down, PageUp, PageDown, Home, End, Enter, Escape,
                 Tab, CtrlN, CtrlP, CtrlK, Other };
enum class NavEvent { None, SelectionChanged, Accept, Cancel, Complete, Open };
class Navigator {
public:
    void set_count(std::size_t n);     // keeps selection clamped; 0 -> none
    std::size_t count() const { return count_; }
    int selected() const { return selected_; }   // -1 = none
    bool select(int i);
    NavEvent handle(Key k);            // wrap on Up/Down, page step = 10
private:
    std::size_t count_ = 0;
    int selected_ = -1;
};

// ---- validated dispatch intents (demo only) ------------------------------
enum class DispatchError {
    Ok, UnknownEntry, Disabled, UnknownVerb, BlockedPhysical, NeedsConfirmation
};
const char* dispatch_error_name(DispatchError e);
bool is_physical_verb(const std::string& verb);       // TX/RDM/laser: blocked
std::vector<std::string> allowed_verbs(Kind k);       // demo-safe verbs
std::string default_verb_for(const Entry& e);

struct Intent {
    std::uint64_t seq = 0;
    std::string entry_id;
    Kind kind = Kind::Action;
    std::string verb;
    bool demo_only = true;             // always true in this module
    bool undoable = true;
    std::uint64_t tick = 0;
    std::string explain;               // human-readable, SIM-labelled
};

class Dispatcher {
public:
    // Validates and records an intent; records recency on the index.
    // confirmed=true required for requires_confirmation entries.
    DispatchError dispatch(Index& index, const std::string& entry_id,
                           const std::string& verb, std::uint64_t tick,
                           bool confirmed, Intent* out);
    const std::vector<Intent>& log() const { return log_; }
    std::size_t blocked_count() const { return blocked_; }
    // Undo/redo support: retract the newest intent / restore a retracted one
    // verbatim (same seq). Neither executes anything; TX stays OFF.
    bool pop_last(Intent* out);
    void push_restored(const Intent& in);
private:
    std::vector<Intent> log_;
    std::uint64_t seq_ = 0;
    std::size_t blocked_ = 0;
};

// ---- live session: stateful UI-core integration (Nova) -------------------
// One session owns the index (fed with real show entries by the bridge,
// e.g. the cueedit cue list, or the labelled demo seed), the last search,
// keyboard selection, validated dispatch intents with a confirmation gate,
// and chronological undo/redo of dispatched intents. Core dispatch
// never executes: an intent is a validated, undoable record (the bridge
// executes it virtually and reverts its snapshot on undo); undo retracts it
// and restores the entry recency it changed. Physical verbs stay BLOCKED.
class Session {
public:
    AddError add_entry(Entry e);
    bool remove_entry(const std::string& id);
    void clear_entries();
    void seed_demo();  // demo index + IT search + 1 intent + 1 blocked TX
    std::size_t entry_count() const { return index_.size(); }
    std::size_t kind_count(Kind k) const { return index_.count(k); }
    const Index& index() const { return index_; }
    bool seeded() const { return seeded_; }

    // Query capped at 128 chars, limit clamped 1..50. Updates results+nav.
    const std::vector<Result>& search(const std::string& text,
                                      std::size_t limit = 20);
    const std::vector<Result>& results() const { return last_; }
    const std::string& query() const { return query_; }
    int selected() const { return nav_.selected(); }
    bool select(int i) { return nav_.select(i); }
    NavEvent nav(Key k) { return nav_.handle(k); }
    const Result* selected_result() const;

    // Validated intents. NeedsConfirmation parks a pending intent that
    // confirm_pending()/cancel_pending() resolves; nothing runs meanwhile.
    DispatchError dispatch(const std::string& entry_id,
                           const std::string& verb, bool confirmed);
    DispatchError dispatch_selected(const std::string& verb, bool confirmed);
    bool has_pending() const { return pending_.has_value(); }
    std::string pending_text() const;
    DispatchError confirm_pending();
    bool cancel_pending();

    bool undo();
    bool redo();
    // Retract newest intent without leaving a redo (execution rollback).
    bool retract_last();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    std::string undo_label() const;
    std::string redo_label() const;
    const std::vector<Intent>& intents() const { return dispatcher_.log(); }
    std::size_t blocked_count() const { return dispatcher_.blocked_count(); }
    const std::string& last_error() const { return last_error_; }

private:
    struct Hist { Intent intent; std::uint64_t prev_last_used = 0; };
    DispatchError do_dispatch(const std::string& id, const std::string& verb,
                              bool confirmed);
    Index index_;
    Dispatcher dispatcher_;
    Navigator nav_;
    std::vector<Result> last_;
    std::string query_;
    std::string last_error_;
    std::uint64_t tick_ = 100000;
    bool seeded_ = false;
    std::optional<std::pair<std::string, std::string>> pending_;  // id, verb
    std::vector<Hist> undo_, redo_;
};

// Synthetic demo show index (labelled SIM everywhere; no real show data).
Index make_demo_index();

}  // namespace lumen::palette
