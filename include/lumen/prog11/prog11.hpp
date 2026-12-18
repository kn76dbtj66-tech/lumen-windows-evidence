#pragma once
// LUMEN prog11 — console programmer depth layer (depth 11).
//
// Five axes, deepened on top of prog10 (channel functions / HTP-LTP
// merge / recents / timing palettes / operator profiles), prog9
// (clipboard / filters / fixture sheet / preset links / locks), prog8
// (chasers / dependencies / reference index / fade planner /
// generative tools), prog7 (timecode / macros / interlocks / recorder
// / merge), prog6 (cue sheet / remap / calibration / audit / looks),
// prog5 (worlds / transforms / knockout / morph / history), prog4
// (preset pools / groups / selection grid), prog3 (encoder banks /
// presets / blind / fan-align) and prog2 (programmer desk / park /
// highlight):
//
//  1. Home / default values: per-fixture, per-attribute and
//     per-feature home values with a documented convention fallback
//     (dimmer 0, pan/tilt centre), capture-from-programmer, go-home
//     edits and a diff-from-home report. Home is an edit target, not
//     an output layer: it never changes resolution by itself.
//  2. Operator value entry: parse and format values the way an
//     operator types them — percent ("75%"), DMX 8-bit ("191"),
//     DMX 16-bit, hex ("0xBF"), decimal fraction ("0.75") — with
//     relative entry ("+10%", "-5"), value ranges and coarse/fine
//     encoder stepping in the chosen unit.
//  3. Programmer snapshots + diff: named snapshots of entries +
//     selection, structural diff (added / removed / changed /
//     timing-only, with deltas and summary stats) and selective,
//     guarded restore (merge or replace, filtered by fixture /
//     attribute / feature, optional selection restore).
//  4. Clone / move / swap / shift: clone one fixture's programmer
//     entries onto others (attribute/feature filter + rename, merge
//     or overwrite), move (clone + clear source), swap two fixtures
//     atomically, and rotate an attribute's entries along the
//     selection order (holes move too). Swap and shift are
//     all-or-nothing under park/lock/profile guards: a partial
//     rotation would corrupt the picture, so it is refused whole.
//  5. Programmer query: AND-combined conditions over entries
//     (comparison, between, present/absent, active/inactive) with a
//     fixture scope, evaluated purely, then select / replace /
//     remove / deactivate the matching keys through the guards.
//
// Self-contained C++20, no AI, demo/virtual values only: nothing here
// transmits anywhere. Desk edits are blind-aware, park-aware,
// lock-aware, profile-aware and one undo step where they touch
// programmer values. Resolution delegates to prog10 unchanged (the
// prog7 safety interlocks still run last).
#include "lumen/prog10/prog10.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog11 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;
using EditReport11 = prog10::EditReport10;

// ============================================================ home values
struct HomeValue {
    FixtureId fixture = 0;  // 0 = every fixture
    std::string attribute;  // normalised
    double value = 0.0;     // 0..1
    std::string notes;
    bool operator==(const HomeValue&) const = default;
};

// Convention fallback (only when a book opts in, or asked directly):
// dimmer/intensity home to 0, pan/tilt to centre. Everything else
// has no convention — a shutter or gobo home is fixture-specific
// knowledge the operator must state, not something to guess.
std::optional<double> conventionHome(const std::string& attribute);

class HomeBook {
public:
    bool useConvention = false;

    // fixture 0 = global for the attribute. Re-setting a key
    // overwrites it. Invalid fixture (<0) / attribute / non-finite
    // value is refused; the value is clamped 0..1.
    bool set(const std::string& attribute, double value,
             FixtureId fixture = 0, std::string notes = "");
    bool setFeatureHome(FeatureGroup feature, double value);
    bool remove(const std::string& attribute, FixtureId fixture = 0);
    bool removeFeatureHome(FeatureGroup feature);
    void clear() {
        values_.clear();
        featureHomes_.clear();
    }
    // Precedence: fixture+attribute > global attribute > feature
    // home > convention (only when useConvention). nullopt = no home
    // defined: go-home leaves the key alone and counts it.
    [[nodiscard]] std::optional<double> homeFor(
        FixtureId fixture, const std::string& attribute) const;
    [[nodiscard]] bool hasHome(FixtureId fixture,
                               const std::string& attribute) const {
        return homeFor(fixture, attribute).has_value();
    }
    [[nodiscard]] std::vector<HomeValue> list() const;  // fixture, attr
    [[nodiscard]] std::vector<HomeValue> search(
        const std::string& needle) const;
    [[nodiscard]] std::set<std::string> attributes() const;
    [[nodiscard]] std::size_t size() const { return values_.size(); }
    [[nodiscard]] const std::map<FeatureGroup, double>& featureHomes()
        const {
        return featureHomes_;
    }
    // Capture homes from entries (active only unless asked). With
    // perFixture=false the mean across fixtures becomes the global
    // home; with true each fixture keeps its own. `fixtures` empty
    // = every fixture present. Returns homes written.
    std::size_t capture(const EntryMap& entries, bool perFixture = false,
                        const std::set<FixtureId>& fixtures = {},
                        bool activeOnly = true);
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<std::pair<FixtureId, std::string>,
                                 HomeValue>&
    all() const {
        return values_;
    }
    void setAll(std::map<std::pair<FixtureId, std::string>, HomeValue> all,
                std::map<FeatureGroup, double> featureHomes);
private:
    std::map<std::pair<FixtureId, std::string>, HomeValue> values_;
    std::map<FeatureGroup, double> featureHomes_;
};

struct HomeDiff {
    FixtureId fixture = 0;
    std::string attribute;
    double value = 0.0;
    double home = 0.0;
    double delta = 0.0;  // value - home
    bool operator==(const HomeDiff&) const = default;
};
// Keys in `values` whose home is defined and differs by more than
// epsilon, sorted by fixture then attribute. Keys with no home are
// not diffs (they are simply not governed by the book).
std::vector<HomeDiff> diffFromHome(const ValueMap& values,
                                   const HomeBook& book,
                                   double epsilon = 1e-9);
// Count of keys at home (within epsilon) / with a defined home.
std::pair<std::size_t, std::size_t> atHomeCount(const ValueMap& values,
                                                const HomeBook& book,
                                                double epsilon = 1e-9);

// ====================================================== operator value entry
enum class ValueFormat { Percent, Dmx8, Dmx16, Hex, Decimal };
std::string valueFormatName(ValueFormat f);
// Accepts the canonical names plus "%", "dmx" (=dmx8) and "fraction"
// (=decimal). Case-insensitive.
std::optional<ValueFormat> valueFormatFromName(const std::string& name);

// Format a 0..1 value in operator units: "75%" / "75.0%" (precision
// = percent decimals), "191" (dmx8), "49151" (dmx16), "0xBF" (hex,
// 8-bit), "0.75" (decimal, precision decimals, trailing zeros kept
// only when precision > 0 is asked for explicitly via precision).
std::string formatValue(double value, ValueFormat format,
                        int precision = -1);

// Parse operator text. With an explicit format the number is read in
// that unit ("75" as percent = 0.75, as dmx8 = 75/255). Without one
// (nullopt) the unit is auto-detected:
//   "75%" / "75.5%"  percent        "0xBF" / "#BF"  hex (8-bit)
//   "0.75"           decimal <= 1, percent above 1 ("75.5" = 75.5%)
//   "191"            integer 2..255 = DMX8; "0"/"1" = decimal 0/1
// A "%" suffix or 0x/# prefix wins even over an explicit format
// (the operator said the unit out loud). Results clamp to 0..1;
// empty, non-numeric, trailing-junk and non-finite text is refused.
std::optional<double> parseValue(const std::string& text,
                                 std::optional<ValueFormat> format =
                                     std::nullopt);
// Relative entry: a leading '+'/'-' applies the amount (in the same
// units as parseValue, "%" suffix honoured) to `current`, clamped.
// Without a sign this is exactly parseValue.
std::optional<double> parseRelativeValue(
    const std::string& text, double current,
    std::optional<ValueFormat> format = std::nullopt);
// "10..90%", "10-90" (percent when bare integers > 1, else decimal),
// "0.1..0.9": both ends parsed with parseValue, returned sorted.
std::optional<std::pair<double, double>> parseValueRange(
    const std::string& text,
    std::optional<ValueFormat> format = std::nullopt);
// Encoder step in operator units: fine = 1% / 1 DMX step / 0.01,
// coarse = 10% / 10 DMX steps (16 for hex) / 0.1. `steps` may be
// negative; the result clamps to 0..1.
double stepValue(double current, int steps, ValueFormat format,
                 bool coarse = false);

// ==================================================== snapshots and diff
struct Snapshot {
    int id = 0;
    std::string name;  // unique, case-insensitive
    bool locked = false;
    EntryMap entries;
    std::vector<FixtureId> selection;  // ordered, duplicate-free
    std::string notes;
    bool operator==(const Snapshot&) const = default;
    [[nodiscard]] std::size_t keyCount() const;
    [[nodiscard]] std::set<FixtureId> fixtures() const;
    [[nodiscard]] std::vector<std::string> validate() const;
};

class SnapshotBook {
public:
    bool add(Snapshot snapshot, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);  // locked guard
    bool rename(int id, std::string name);
    bool setLocked(int id, bool locked);
    bool duplicate(int id, int newId, std::string name);
    // Capture entries+selection under id/name (add semantics).
    bool capture(int id, std::string name, const EntryMap& entries,
                 std::vector<FixtureId> selection = {},
                 bool replace = false);
    [[nodiscard]] const Snapshot* find(int id) const;
    [[nodiscard]] const Snapshot* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<Snapshot> list() const;  // by id
    [[nodiscard]] std::vector<Snapshot> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return snapshots_.size(); }
    void clear() { snapshots_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, Snapshot>& snapshots() const {
        return snapshots_;
    }
    void setSnapshots(std::map<int, Snapshot> s);
private:
    std::map<int, Snapshot> snapshots_;
    Snapshot* findMut(int id);
};

enum class DiffKind { Added, Removed, Changed, TimingChanged };
std::string diffKindName(DiffKind k);

struct DiffEntry {
    FixtureId fixture = 0;
    std::string attribute;
    DiffKind kind = DiffKind::Changed;
    std::optional<prog2::AttrEntry> before;
    std::optional<prog2::AttrEntry> after;
    double delta = 0.0;  // after.value - before.value (0 if one-sided)
    bool operator==(const DiffEntry&) const = default;
};
struct DiffStats {
    std::size_t added = 0, removed = 0, changed = 0, timingChanged = 0;
    std::size_t fixturesTouched = 0;
    double maxAbsDelta = 0.0;
    [[nodiscard]] std::size_t total() const {
        return added + removed + changed + timingChanged;
    }
    [[nodiscard]] bool identical() const { return total() == 0; }
};
// Structural diff before -> after, sorted by fixture then attribute.
// A value move beyond epsilon (or an active-flag flip) is Changed; a
// fade/delay-only move is TimingChanged (suppressed when
// includeTiming=false). Identical maps diff to nothing.
std::vector<DiffEntry> diffEntries(const EntryMap& before,
                                   const EntryMap& after,
                                   double epsilon = 1e-9,
                                   bool includeTiming = true);
DiffStats diffStats(const std::vector<DiffEntry>& diff);

struct RestoreOptions {
    bool merge = true;  // false: in-scope keys absent from the
                        // snapshot are removed (guarded keys survive)
    std::set<FixtureId> fixtures;       // empty = all
    std::set<std::string> attributes;   // empty = all (normalised)
    std::set<FeatureGroup> features;    // empty = all
    bool activeOnly = false;            // restore active entries only
    bool restoreSelection = false;
};
// Pure scope test shared by restore planning and the facade.
bool restoreInScope(const RestoreOptions& options, FixtureId fixture,
                    const std::string& attribute);

// ================================================ clone / move / swap / shift
enum class CloneMode {
    Merge,            // cloned keys overlay the target's entries
    OverwriteFixture  // target entries are replaced by the clone
};
std::string cloneModeName(CloneMode m);
std::optional<CloneMode> cloneModeFromName(const std::string& name);

struct CloneOptions {
    std::set<std::string> attributes;  // empty = all (normalised)
    std::set<FeatureGroup> features;   // empty = all
    // Attribute rename applied to cloned keys (normalised both
    // sides); on a rename collision the later source attribute in
    // map order wins, deterministically.
    std::map<std::string, std::string> rename;
    bool activeOnly = false;
};
// Pure clone plan: entries to write per target fixture. The source
// itself is never a target; invalid/duplicate targets are dropped.
EntryMap planClone(const EntryMap& entries, FixtureId source,
                   const std::vector<FixtureId>& targets,
                   const CloneOptions& options = {});
// Pure swap of two fixtures' entries (either may be absent).
// False for invalid ids or a == b; otherwise always succeeds —
// guard policy lives in the facade.
bool swapEntries(EntryMap& entries, FixtureId a, FixtureId b);
// Pure rotation of entries along an ordered fixture list: with
// steps=+1 every fixture receives the previous fixture's entry (the
// picture moves one step forward; the last wraps to the first).
// attribute "" rotates every attribute present on any listed
// fixture. Absent entries are holes and move like values. Returns
// how many keys changed. Duplicate/invalid ids are dropped; a list
// of <2 rotates nothing.
std::size_t shiftEntries(EntryMap& entries,
                         const std::vector<FixtureId>& order,
                         const std::string& attribute = "", int steps = 1);

// ======================================================= programmer query
enum class QueryOp {
    Equal, NotEqual, Less, LessEqual, Greater, GreaterEqual,
    Between, Present, Absent, Active, Inactive
};
std::string queryOpName(QueryOp op);
std::optional<QueryOp> queryOpFromName(const std::string& name);

struct QueryCondition {
    std::string attribute;  // normalised on evaluation
    QueryOp op = QueryOp::Present;
    double value = 0.0;     // comparison value / between low
    double value2 = 0.0;    // between high (order-insensitive)
    double epsilon = 0.001; // equality tolerance
    bool operator==(const QueryCondition&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

struct ProgrammerQuery {
    std::vector<QueryCondition> conditions;  // AND-combined
    // Fixture scope / universe. Empty = fixtures present in the
    // entries. Absent conditions can only match fixtures in the
    // universe, so ask about absent fixtures by scoping them in.
    std::set<FixtureId> fixtures;
    bool operator==(const ProgrammerQuery&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Value comparisons match an entry whether active or not — add an
// Active condition to narrow. An empty condition list matches every
// fixture in the universe. Result is fixture-id ascending.
std::vector<FixtureId> evaluateQuery(const EntryMap& entries,
                                     const ProgrammerQuery& query);
// Present keys of the condition attributes on matching fixtures —
// the keys a batch replace/remove would touch.
std::set<std::pair<FixtureId, std::string>> matchingKeys(
    const EntryMap& entries, const ProgrammerQuery& query);

// ----------------------------------------------------------------- facade
// Owns the prog10 desk plus home values and snapshots. Guarded edits
// honour park (output freeze), prog9 parameter locks and the prog10
// operator profile, are blind-aware, journal into the prog5 journal
// and are one undo step. Resolution delegates to prog10.
class Prog11Desk {
public:
    prog10::Prog10Desk prog10;
    HomeBook homes;
    SnapshotBook snapshots;

    Prog11Desk() = default;

    // Guarded edits, delegated to prog10 (recents recorded there).
    EditReport11 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0) {
        return prog10.setAttribute(attribute, value, fade, delay);
    }
    EditReport11 applyValues(const ValueMap& values, bool merge = true) {
        return prog10.applyValues(values, merge);
    }

    // Home values against the desk. goHome with an attribute writes
    // that attribute on the selection (creating entries); with ""
    // it homes every existing entry of the selected fixtures (or of
    // every touched fixture when selectedOnly=false). Timing of
    // existing entries is preserved. Keys with no defined home are
    // counted skippedOther and left alone.
    EditReport11 goHome(const std::string& attribute = "",
                        bool selectedOnly = true);
    std::size_t captureHomes(bool perFixture = false,
                             bool selectedOnly = true);
    [[nodiscard]] std::vector<HomeDiff> homeDiff(
        bool selectedOnly = true) const;

    // Operator value entry against the selection. applyText parses
    // once (absolute) or per fixture (relative, against the current
    // entry or resolved value); unparseable text applies nothing.
    // stepSelectionValue encoder-steps each selected fixture from
    // its current entry/resolved value, creating entries as needed.
    EditReport11 applyText(const std::string& attribute,
                           const std::string& text,
                           std::optional<ValueFormat> format = std::nullopt,
                           bool relative = false);
    EditReport11 stepSelectionValue(const std::string& attribute, int steps,
                                    ValueFormat format = ValueFormat::Percent,
                                    bool coarse = false);

    // Snapshots against the active programmer (blind-aware capture).
    bool captureSnapshot(int id, std::string name, bool replace = false);
    EditReport11 restoreSnapshot(int id,
                                 const RestoreOptions& options = {});
    // Diff snapshot -> current programmer; empty when unknown id
    // (check snapshots.find first to tell unknown from identical).
    [[nodiscard]] std::vector<DiffEntry> compareSnapshot(int id) const;
    [[nodiscard]] std::vector<DiffEntry> compareSnapshots(int a,
                                                          int b) const;

    // Clone / move / swap / shift. Clone and move are per-key
    // guarded; move additionally removes the source keys it cloned
    // (source keys that were filtered out stay). Swap and shift are
    // all-or-nothing: if any affected key is parked/locked/denied
    // nothing moves and the skips say why.
    EditReport11 cloneFixture(FixtureId source,
                              const std::vector<FixtureId>& targets,
                              const CloneOptions& options = {},
                              CloneMode mode = CloneMode::Merge);
    EditReport11 moveFixture(FixtureId source, FixtureId target,
                             const CloneOptions& options = {},
                             CloneMode mode = CloneMode::Merge);
    EditReport11 swapFixtures(FixtureId a, FixtureId b);
    EditReport11 shiftSelection(const std::string& attribute = "",
                                int steps = 1);

    // Query against the active programmer entries.
    [[nodiscard]] std::vector<FixtureId> queryFixtures(
        const ProgrammerQuery& query) const;
    std::vector<FixtureId> selectQuery(
        const ProgrammerQuery& query,
        prog2::RecallMode mode = prog2::RecallMode::Replace);
    // Replace the value of matching keys (attribute "" = every
    // condition attribute present on a matching fixture), or remove
    // / deactivate them. Guarded, one undo step.
    EditReport11 replaceQuery(const ProgrammerQuery& query, double value,
                              const std::string& attribute = "");
    EditReport11 removeQuery(const ProgrammerQuery& query,
                             bool deactivate = false);

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog10.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog10.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog10.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog10.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    bool guard(FixtureId fixture, const std::string& attribute,
               std::optional<double> value, EditReport11& report) const;
};

} // namespace lumen::prog11
