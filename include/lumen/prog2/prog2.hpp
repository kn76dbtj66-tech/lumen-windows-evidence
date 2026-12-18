#pragma once
// LUMEN prog2 — programmer depth layer.
//
// Selection groups, attribute layers (value/fade/delay per entry plus a
// prioritised layer stack), store modes, blind editing, highlight and park,
// on top of the foundation programmer in lumen/core. Self-contained, no AI,
// demo/virtual values only: nothing here transmits anywhere.
//
// Output resolution pipeline (lowest to highest priority):
//   base (playback) -> extra layers -> live programmer (active values)
//   -> blind preview (only when explicitly previewed) -> highlight -> park.
// Park always wins; blind edits never reach live output until committed.
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lumen::prog2 {

using FixtureId = int;
using ValueMap = std::map<FixtureId, std::map<std::string, double>>;

// ------------------------------------------------------------ attributes
enum class FeatureGroup { Dimmer, Position, Color, Beam, Focus, Control, Other };
FeatureGroup featureOf(const std::string& attribute);
std::string featureName(FeatureGroup f);
// Lowercase, trimmed; "" stays "". Values are normalised 0..1.
std::string normalizeAttr(const std::string& attribute);
bool validFixture(FixtureId id);                 // id > 0
double clamp01(double v);                        // NaN -> 0
double clampTime(double seconds);                // 0..3600, NaN -> 0

// One programmer entry: the attribute layers of a single parameter.
struct AttrEntry {
    double value = 0.0;    // value layer, 0..1
    double fade = 0.0;     // fade-time layer, seconds
    double delay = 0.0;    // delay-time layer, seconds
    bool active = true;    // inactive entries are kept but not output/stored
    bool operator==(const AttrEntry&) const = default;
};
using EntryMap = std::map<FixtureId, std::map<std::string, AttrEntry>>;

// ------------------------------------------------------------- selection
// Ordered, duplicate-free fixture selection. Order matters (spread, align,
// highlight stepping and group recall all follow it).
class Selection {
public:
    void set(std::vector<FixtureId> ids);        // invalid ids dropped
    void add(const std::vector<FixtureId>& ids);
    void remove(const std::vector<FixtureId>& ids);
    void toggle(const std::vector<FixtureId>& ids);
    void intersectWith(const std::vector<FixtureId>& ids);
    void invert(const std::vector<FixtureId>& universe);
    void clear() { ids_.clear(); }
    void reverse();
    void sortAscending();
    void sortDescending();
    void rotate(int steps);                      // +1: first becomes last
    // Position filters are 1-based over the current order.
    void keepOddPositions();
    void keepEvenPositions();
    void keepEvery(std::size_t n, std::size_t offset = 0);  // n>=1
    [[nodiscard]] const std::vector<FixtureId>& ids() const { return ids_; }
    [[nodiscard]] std::size_t size() const { return ids_.size(); }
    [[nodiscard]] bool empty() const { return ids_.empty(); }
    [[nodiscard]] bool contains(FixtureId id) const;
    [[nodiscard]] std::optional<std::size_t> indexOf(FixtureId id) const;
    bool operator==(const Selection&) const = default;
private:
    std::vector<FixtureId> ids_;
};
// Ordered set algebra (result order follows `a`, then new items from `b`).
std::vector<FixtureId> unionOrdered(const std::vector<FixtureId>& a,
                                    const std::vector<FixtureId>& b);
std::vector<FixtureId> intersectOrdered(const std::vector<FixtureId>& a,
                                        const std::vector<FixtureId>& b);
std::vector<FixtureId> differenceOrdered(const std::vector<FixtureId>& a,
                                         const std::vector<FixtureId>& b);

// ---------------------------------------------------------------- groups
enum class RecallMode { Replace, Add, Remove, Intersect };
enum class StoreMode { Overwrite, Merge, Subtract, CreateOnly };
std::string storeModeName(StoreMode m);
std::string recallModeName(RecallMode m);

struct StoreReport {
    bool ok = false;
    std::string message;
    std::size_t added = 0, updated = 0, removed = 0, skipped = 0;
};

struct Group {
    int id = 0;
    std::string name;
    std::vector<FixtureId> fixtures;   // ordered, duplicate-free
    std::string tag;                   // free-form colour/category label
    bool frozen = false;               // frozen groups refuse store/remove
};
enum class GroupOp { Union, Intersect, Difference };

class GroupStore {
public:
    // Overwrite replaces the group, Merge unions fixtures into it,
    // Subtract removes the given fixtures, CreateOnly fails if id exists.
    StoreReport store(Group group, StoreMode mode = StoreMode::Overwrite);
    bool remove(int id);                          // false if missing/frozen
    bool rename(int id, std::string name);
    bool setFrozen(int id, bool frozen);
    [[nodiscard]] const Group* find(int id) const;
    [[nodiscard]] const Group* findByName(const std::string& name) const;  // case-insensitive
    [[nodiscard]] std::vector<Group> list() const;        // by id
    [[nodiscard]] std::vector<Group> search(const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return groups_.size(); }
    void clear() { groups_.clear(); }
    // Derive a new group from two existing ones (a op b), stored Overwrite.
    StoreReport derive(int newId, std::string name, int a, int b, GroupOp op);
    bool recall(int id, Selection& selection, RecallMode mode) const;
    [[nodiscard]] const std::map<int, Group>& groups() const { return groups_; }
    void setGroups(std::map<int, Group> g) { groups_ = std::move(g); }
private:
    std::map<int, Group> groups_;
};

// ------------------------------------------------------------ programmer
enum class SpreadMode { Linear, Mirror, CenterOut };
enum class AlignMode { First, Last, Average, Min, Max };

struct ProgrammerState {
    Selection selection;
    EntryMap entries;
    bool operator==(const ProgrammerState&) const = default;
};

class Programmer {
public:
    // Selection (each mutator is one undo step).
    void select(std::vector<FixtureId> ids, RecallMode mode = RecallMode::Replace);
    void clearSelection();
    void reverseSelection();
    void sortSelection(bool ascending = true);
    void rotateSelection(int steps);
    void keepOddPositions();
    void keepEvenPositions();
    [[nodiscard]] const Selection& selection() const { return state_.selection; }

    // Values. setAttribute applies to the whole selection; returns how many
    // fixtures were written (0 when the selection is empty / attr invalid).
    std::size_t setAttribute(const std::string& attr, double value,
                             double fade = 0.0, double delay = 0.0);
    bool setAttribute(FixtureId id, const std::string& attr, double value,
                      double fade = 0.0, double delay = 0.0);
    std::size_t adjustAttribute(const std::string& attr, double delta);  // relative, clamped
    // Fan a value range across the selection order.
    std::size_t spread(const std::string& attr, double from, double to,
                       SpreadMode mode = SpreadMode::Linear);
    // Set every selected fixture to one reference value of the selection.
    std::size_t align(const std::string& attr, AlignMode mode);
    // Timing layers without touching the value layer.
    std::size_t setFade(const std::string& attr, double seconds);
    std::size_t setDelay(const std::string& attr, double seconds);

    // Active/inactive handling and clearing.
    std::size_t deactivate(const std::string& attr);       // selection-wide
    std::size_t deactivateFeature(FeatureGroup feature);
    std::size_t activate(const std::string& attr);
    bool releaseFixture(FixtureId id);                     // drop its entries
    void clearValues();
    void clearAll();                                       // values + selection

    [[nodiscard]] std::optional<AttrEntry> entry(FixtureId id, const std::string& attr) const;
    [[nodiscard]] std::optional<double> value(FixtureId id, const std::string& attr) const;
    [[nodiscard]] const EntryMap& entries() const { return state_.entries; }
    [[nodiscard]] ValueMap activeValues() const;   // active entries only
    [[nodiscard]] ValueMap allValues() const;
    [[nodiscard]] std::vector<FixtureId> touchedFixtures() const;
    [[nodiscard]] std::set<std::string> touchedAttributes() const;
    [[nodiscard]] bool empty() const { return state_.entries.empty(); }

    // Undo/redo over selection+entries, bounded.
    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    [[nodiscard]] std::size_t undoDepth() const { return undo_.size(); }
    void setHistoryLimit(std::size_t n) { historyLimit_ = n; }
    [[nodiscard]] ProgrammerState state() const { return state_; }
    void restore(ProgrammerState s);               // records an undo step
private:
    void record();                                 // push prior state if changed next
    ProgrammerState state_;
    std::vector<ProgrammerState> undo_, redo_;
    std::size_t historyLimit_ = 100;
    ProgrammerState pending_; bool hasPending_ = false;
    void beginChange();
    void endChange();
};

// ------------------------------------------------------------ layer stack
enum class ValueLayer { Base, Extra, Programmer, Blind, Highlight, Park };
std::string valueLayerName(ValueLayer l);

struct Layer {
    std::string name;
    int priority = 0;        // higher wins; ties: later added wins
    bool enabled = true;
    bool blind = false;      // blind layers only resolve in preview
    ValueMap values;
};
struct ResolvedValue {
    double value = 0.0;
    ValueLayer source = ValueLayer::Base;
    std::string layerName;
};
using ResolvedMap = std::map<FixtureId, std::map<std::string, ResolvedValue>>;
ValueMap flatten(const ResolvedMap& resolved);
void overlay(ResolvedMap& dst, const ValueMap& src, ValueLayer source,
             const std::string& layerName = "");

class LayerStack {
public:
    bool add(Layer layer);                 // replaces same name
    bool remove(const std::string& name);
    bool setEnabled(const std::string& name, bool enabled);
    [[nodiscard]] const Layer* find(const std::string& name) const;
    [[nodiscard]] std::vector<Layer> list() const;   // priority order
    void clear() { layers_.clear(); }
    void resolveInto(ResolvedMap& dst, bool includeBlind) const;
private:
    std::vector<Layer> layers_;
};

// ------------------------------------------------------------- store modes
struct StoreOptions {
    StoreMode mode = StoreMode::Merge;
    bool selectedOnly = false;             // keep only `selection` fixtures
    Selection selection;
    std::set<FeatureGroup> features;       // empty = all features
    std::set<std::string> attributes;      // empty = all attributes
};
ValueMap filterValues(const ValueMap& in, const StoreOptions& options);
// Apply a store of `incoming` into `target` under the options. CreateOnly
// fails (no mutation) when target is non-empty; Overwrite replaces target
// with the filtered incoming; Merge overlays; Subtract erases those keys.
StoreReport applyStore(ValueMap& target, const ValueMap& incoming,
                       const StoreOptions& options = {});
StoreReport storeFromProgrammer(ValueMap& target, const Programmer& programmer,
                                const StoreOptions& options = {},
                                bool activeOnly = true);

// ------------------------------------------------------------------- park
// Parked parameters are frozen at fixed values and override every other
// layer, including highlight. Desk edits skip parked parameters.
class ParkRegistry {
public:
    bool parkAttribute(FixtureId id, const std::string& attr, double value);
    std::size_t parkFixture(FixtureId id, const std::map<std::string, double>& values);
    bool unparkAttribute(FixtureId id, const std::string& attr);
    bool unparkFixture(FixtureId id);
    void clear() { parked_.clear(); }
    [[nodiscard]] bool isParked(FixtureId id) const;
    [[nodiscard]] bool isParked(FixtureId id, const std::string& attr) const;
    [[nodiscard]] std::vector<FixtureId> parkedFixtures() const;
    [[nodiscard]] std::size_t parkedCount() const;   // parameter count
    [[nodiscard]] const ValueMap& values() const { return parked_; }
    void setValues(ValueMap v) { parked_ = std::move(v); }
private:
    ValueMap parked_;
};

// -------------------------------------------------------------- highlight
struct HighlightConfig {
    // Values forced onto the highlighted fixture.
    std::map<std::string, double> values{{"dimmer", 1.0}, {"red", 1.0},
                                         {"green", 1.0}, {"blue", 1.0}};
    bool solo = true;          // suppress dimmer of other selected fixtures
    double lowlight = 0.0;     // dimmer level for suppressed fixtures
    bool wrap = true;          // stepping wraps around the selection
};
class Highlight {
public:
    HighlightConfig config;
    void enable(const Selection& selection);   // current = first selected
    void disable() { enabled_ = false; current_.reset(); }
    [[nodiscard]] bool enabled() const { return enabled_; }
    [[nodiscard]] std::optional<FixtureId> current() const { return current_; }
    bool setCurrent(FixtureId id);
    // Step through the selection order; returns the new current (if any).
    std::optional<FixtureId> next(const Selection& selection);
    std::optional<FixtureId> previous(const Selection& selection);
    // Apply on top of an already-resolved map (park is applied after this).
    void applyTo(ResolvedMap& dst, const Selection& selection) const;
private:
    bool enabled_ = false;
    std::optional<FixtureId> current_;
};

// ------------------------------------------------------------------- desk
struct EditReport {
    std::size_t applied = 0;
    std::size_t skippedParked = 0;
    bool blind = false;        // edit went to the blind buffer
};
struct BlindReport {
    bool ok = false;
    std::string message;
    std::size_t applied = 0;
    std::size_t conflicts = 0; // keys whose live value changed while blind
};

// Facade tying it together: live programmer, blind buffer, groups, extra
// layers, highlight and park. Edits route to the blind buffer while blind.
class ProgrammerDesk {
public:
    Programmer live;
    GroupStore groups;
    LayerStack layers;
    ParkRegistry park;
    Highlight highlight;

    [[nodiscard]] bool blind() const { return blindActive_; }
    [[nodiscard]] Programmer& activeProgrammer() { return blindActive_ ? blindProg_ : live; }
    [[nodiscard]] const Programmer& activeProgrammer() const {
        return blindActive_ ? blindProg_ : live;
    }
    [[nodiscard]] const Programmer& blindProgrammer() const { return blindProg_; }

    // Blind editing: snapshot live, edit invisibly, then commit or discard.
    // Entering copies live selection+values into the blind buffer.
    bool enterBlind();
    BlindReport commitBlind(StoreMode mode = StoreMode::Merge);
    bool discardBlind();

    // Guarded edits (park-aware, blind-aware).
    EditReport setAttribute(const std::string& attr, double value,
                            double fade = 0.0, double delay = 0.0);
    EditReport adjustAttribute(const std::string& attr, double delta);
    EditReport spread(const std::string& attr, double from, double to,
                      SpreadMode mode = SpreadMode::Linear);
    // Park the active selection at its current resolved values.
    std::size_t parkSelection(const ValueMap& base = {});
    std::size_t unparkSelection();

    // Groups against the active selection.
    StoreReport storeGroupFromSelection(int id, std::string name,
                                        StoreMode mode = StoreMode::Overwrite);
    bool recallGroup(int id, RecallMode mode = RecallMode::Replace);

    // Full output resolution with provenance. Blind values are excluded
    // unless previewBlind is true. Park is always applied last.
    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const;
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return flatten(resolve(base, previewBlind));
    }

    [[nodiscard]] std::uint64_t revision() const { return revision_; }

    // Persistence (own JSON shape; malformed input mutates nothing).
    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    Programmer blindProg_;
    ValueMap liveAtBlindStart_;
    bool blindActive_ = false;
    std::uint64_t revision_ = 0;
    void touch() { ++revision_; }
};

} // namespace lumen::prog2
