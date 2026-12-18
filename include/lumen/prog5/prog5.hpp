#pragma once
// LUMEN prog5 — console programmer depth layer (depth 5).
//
// Five axes, deepened on top of prog4 (preset pools / fixture groups /
// selection grid), prog3 (encoder banks / presets / blind / fan-align)
// and prog2 (programmer desk / layers / park / highlight):
//
//  1. Programmer worlds: several named programmers ("worlds") with an
//     owner, a fixture/attribute ownership filter, priority and lock.
//     Capture/apply against the desk, clone, merge by priority,
//     conflict detection, steal/release a fixture between worlds.
//  2. Value transforms: offset / scale-around-pivot / invert /
//     quantise / gamma / threshold / seeded randomise per attribute or
//     attribute group, hue rotation + saturation/value scaling,
//     pan/tilt rotate-scale-translate, attribute copy/swap, fixture
//     clone/swap, mirror/rotate/sort/shuffle values along the
//     selection, and fade/delay timing transforms.
//  3. Knockout / extract / delta / update: knock values out of the
//     programmer (deactivate or remove), release values that match a
//     reference, extract reference (playback/base) values into the
//     programmer, compute/store only the delta against a reference,
//     and find + apply preset "update" candidates from live edits.
//  4. Selection queries + stored selections: select fixtures by value
//     criteria (attribute range, touched, parked), step through
//     touched fixtures, and keep named stored selections with
//     recall modes and set algebra.
//  5. Preset morph timeline + branching history: keyframed preset
//     crossfades with easing and loop/ping-pong sampling applied to
//     the desk, a branching undo-history tree over programmer states
//     (checkout an old node and edit = new branch), and an edit
//     journal recording what the facade did.
//
// Self-contained C++20, no AI, demo/virtual values only: nothing here
// transmits anywhere. Desk edits route through prog4/prog3/prog2, so
// they stay blind-aware, park-aware and one undo step where they
// touch values. Park always wins in resolution (prog4 order kept).
#include "lumen/prog4/prog4.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog5 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::Selection;
using prog2::StoreMode;
using prog2::RecallMode;
using prog2::EditReport;
using prog3::Preset;
using prog3::PresetScope;
using prog4::BatchReport;

// ------------------------------------------------------------ state diff
// Value-level diff between two programmer states / value maps.
// `a` is the old/reference side, `b` the new side. Only ACTIVE
// entries of a state participate (inactive entries are not output).
struct StateDiffEntry {
    FixtureId fixture = 0;
    std::string attribute;
    std::optional<double> a, b;
    enum class Kind { Added, Removed, Changed } kind = Kind::Changed;
    bool operator==(const StateDiffEntry&) const = default;
};
struct StateDiff {
    std::vector<StateDiffEntry> entries;
    std::vector<FixtureId> selectionAdded;    // in b, not in a (b order)
    std::vector<FixtureId> selectionRemoved;  // in a, not in b (a order)
    [[nodiscard]] std::size_t added() const;
    [[nodiscard]] std::size_t removed() const;
    [[nodiscard]] std::size_t changed() const;
    [[nodiscard]] bool identical() const {
        return entries.empty() && selectionAdded.empty() &&
               selectionRemoved.empty();
    }
};
// Values within `epsilon` count as equal (no Changed entry).
StateDiff diffValueMaps(const ValueMap& a, const ValueMap& b,
                        double epsilon = 1e-9);
StateDiff diffStates(const prog2::ProgrammerState& a,
                     const prog2::ProgrammerState& b,
                     double epsilon = 1e-9);

// ====================================================== programmer worlds
// Ownership filter of a world: empty fixture set = every fixture,
// empty attribute set = every attribute. Attributes are normalised.
struct WorldFilter {
    std::set<FixtureId> fixtures;
    std::set<std::string> attributes;
    [[nodiscard]] bool allowsFixture(FixtureId id) const {
        return fixtures.empty() || fixtures.count(id) > 0;
    }
    [[nodiscard]] bool allowsAttribute(const std::string& attr) const;
    [[nodiscard]] bool allows(FixtureId id, const std::string& attr) const {
        return allowsFixture(id) && allowsAttribute(attr);
    }
    bool operator==(const WorldFilter&) const = default;
};

// One named programmer. `state` is its private selection + entries;
// it only reaches the desk when applied / switched to.
struct ProgrammerWorld {
    int id = 0;
    std::string name;                 // unique, case-insensitive
    std::string owner;                // operator / surface label
    std::string color, notes;
    bool locked = false;              // refuses capture/remove/overwrite
    bool hidden = false;
    int priority = 0;                 // merge: higher priority wins
    WorldFilter filter;
    prog2::ProgrammerState state;
    std::uint64_t revision = 0;       // bumped on every capture/edit
    bool operator==(const ProgrammerWorld&) const = default;
};

// Same fixture+attribute held with different values by several worlds.
struct WorldConflict {
    FixtureId fixture = 0;
    std::string attribute;
    std::vector<std::pair<int, double>> holders;  // (world id, value)
};

enum class WorldApplyMode {
    Replace,  // desk active programmer becomes the world (filtered)
    Merge     // world values overlay the desk; selections union
};

class WorldBook {
public:
    // Add or (replace=true) overwrite. Locked worlds refuse overwrite
    // unless force. Invalid id / empty or duplicate name rejected.
    // Filter/state are sanitised (invalid fixtures/attributes dropped,
    // values clamped, attributes normalised).
    bool add(ProgrammerWorld world, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);   // locked guard
    bool rename(int id, std::string name);
    bool setLocked(int id, bool locked);
    bool setHidden(int id, bool hidden);
    bool setPriority(int id, int priority);
    bool setOwner(int id, std::string owner);
    bool setFilter(int id, WorldFilter filter);
    [[nodiscard]] const ProgrammerWorld* find(int id) const;
    [[nodiscard]] const ProgrammerWorld* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<ProgrammerWorld> list(bool includeHidden = true) const;
    [[nodiscard]] std::vector<ProgrammerWorld> search(const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return worlds_.size(); }
    void clear() { worlds_.clear(); active_.reset(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    [[nodiscard]] std::optional<int> activeId() const { return active_; }
    [[nodiscard]] const ProgrammerWorld* active() const;
    bool setActive(std::optional<int> id);  // nullopt clears; unknown fails

    // Capture the desk's active programmer (blind buffer while blind)
    // into a world, keeping only what its filter allows. Locked
    // worlds refuse. Report: affected = values kept, skipped =
    // values filtered out.
    BatchReport captureFrom(const prog2::ProgrammerDesk& desk, int id);
    // Apply a world to the desk's active programmer (blind-aware,
    // park-aware, one undo step). Parked parameters are skipped and
    // counted. Replace also replaces the selection; Merge unions it.
    BatchReport applyTo(prog2::ProgrammerDesk& desk, int id,
                        WorldApplyMode mode = WorldApplyMode::Replace) const;
    // Switch: capture the desk into the currently active world (when
    // one is set and unlocked), then apply the target (Replace) and
    // make it active. Switching to the active world is a no-op ok.
    BatchReport switchTo(prog2::ProgrammerDesk& desk, int id);

    BatchReport cloneWorld(int fromId, int newId, std::string name);
    // Merge worlds into a new one: values overlay in ascending
    // (priority, list order) so the highest priority wins; the merged
    // filter is the union (empty = all wins), selection is the
    // ordered union, priority is the max.
    BatchReport mergeWorlds(const std::vector<int>& ids, int newId,
                            std::string name);
    // Conflicts among the given worlds (empty list = all worlds):
    // fixture+attribute active in >= 2 worlds with differing values.
    [[nodiscard]] std::vector<WorldConflict> conflicts(
        const std::vector<int>& ids = {}, double epsilon = 1e-9) const;
    // Move every entry of one fixture from one world to another
    // (destination filter must allow it; locked worlds refuse).
    BatchReport stealFixture(int fromId, int toId, FixtureId fixture);
    // Drop a fixture's entries (and selection membership) from a world.
    BatchReport releaseFixture(int id, FixtureId fixture);
    [[nodiscard]] std::optional<StateDiff> diffWorlds(int a, int b) const;
    // Structural problems: duplicate names, filter/state fixtures or
    // attributes outside the filter, empty worlds. Empty = healthy
    // (an empty world is reported, not an error to store).
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, ProgrammerWorld>& worlds() const {
        return worlds_;
    }
    void setWorlds(std::map<int, ProgrammerWorld> w,
                   std::optional<int> active = std::nullopt) {
        worlds_ = std::move(w);
        active_ = active;
    }
private:
    std::map<int, ProgrammerWorld> worlds_;
    std::optional<int> active_;
    ProgrammerWorld* findMut(int id);
};

// ======================================================== value transforms
enum class TransformKind {
    Offset,           // v + amount (wrap or clamp)
    ScaleAroundPivot, // pivot + (v - pivot) * factor
    Invert,           // 1 - v
    Quantize,         // snap to `steps` levels (steps >= 2)
    Gamma,            // v ^ factor (factor > 0)
    Threshold,        // v >= amount ? 1 : 0
    Randomize         // seeded scatter: clamp01(v + (rand-0.5)*amount)
};
std::string transformKindName(TransformKind k);
std::optional<TransformKind> transformKindFromName(const std::string& name);

struct ValueTransform {
    TransformKind kind = TransformKind::Offset;
    double amount = 0.0;    // Offset delta / Threshold level / Randomize width
    double pivot = 0.5;     // ScaleAroundPivot centre
    double factor = 1.0;    // ScaleAroundPivot / Gamma exponent
    int steps = 4;          // Quantize levels
    bool wrap = false;      // Offset wraps in 0..1 instead of clamping
    bool createMissing = true;  // create entries for selected fixtures
                                // that have none (missing reads as 0)
    std::uint32_t seed = 1;     // Randomize determinism (per fixture)
    static ValueTransform offset(double delta, bool wrap = false);
    static ValueTransform scale(double factor, double pivot = 0.5);
    static ValueTransform invert();
    static ValueTransform quantize(int steps);
    static ValueTransform gamma(double exponent);
    static ValueTransform threshold(double level);
    static ValueTransform randomize(double width, std::uint32_t seed = 1);
    bool operator==(const ValueTransform&) const = default;
};
// Pure single-value maths. NaN input reads as 0; result is 0..1.
// `salt` differentiates Randomize per fixture (fixture id is used).
double applyTransformValue(double value, const ValueTransform& t,
                           std::uint32_t salt = 0);

// Desk edits: selection-scoped, blind-aware, park-aware, one undo
// step. Inactive entries are re-activated when written. With
// createMissing=false only fixtures already holding the attribute
// are touched.
EditReport transformAttribute(prog2::ProgrammerDesk& desk,
                              const std::string& attr,
                              const ValueTransform& t);
// Every attribute of a group (attributes the selection does not hold
// are only created when the transform says so; applied counts values).
EditReport transformGroup(prog2::ProgrammerDesk& desk,
                          const prog3::AttributeGroupRegistry& reg,
                          const std::string& group,
                          const ValueTransform& t);
// Colour: rotate hue (degrees, any sign) and/or scale saturation and
// value of the red/green/blue triplet. Fixtures missing a channel
// read it as 0; all three channels are written back.
EditReport adjustColor(prog2::ProgrammerDesk& desk, double hueDegrees,
                       double saturationFactor = 1.0,
                       double valueFactor = 1.0);
// Position: rotate/scale the pan/tilt point around a centre, then
// translate. Missing pan/tilt read as the centre.
EditReport transformPosition(prog2::ProgrammerDesk& desk, double centrePan,
                             double centreTilt, double rotateDegrees,
                             double scale = 1.0, double dPan = 0.0,
                             double dTilt = 0.0);
// Copy one attribute onto another across the selection (source
// missing = skipped unless createMissing-style default given).
EditReport copyAttribute(prog2::ProgrammerDesk& desk,
                         const std::string& from, const std::string& to,
                         bool clearSource = false);
EditReport swapAttributes(prog2::ProgrammerDesk& desk,
                          const std::string& a, const std::string& b);
// Clone a fixture's active values onto target fixtures (attribute
// filter empty = all). Targets need not be selected. Park-aware.
EditReport cloneFixture(prog2::ProgrammerDesk& desk, FixtureId source,
                        const std::vector<FixtureId>& targets,
                        const std::set<std::string>& attributes = {});
// Exchange two fixtures' whole entry sets (parked params stay put:
// a parked parameter keeps its own value on both sides).
EditReport swapFixtures(prog2::ProgrammerDesk& desk, FixtureId a, FixtureId b);
// Reassign existing values along the selection order. `attr` empty =
// every attribute present on any selected fixture, independently.
// Mirror reverses the assignment, Rotate shifts it, Sort assigns the
// existing values ascending/descending, Shuffle is seeded.
EditReport mirrorSelectionValues(prog2::ProgrammerDesk& desk,
                                 const std::string& attr = "");
EditReport rotateSelectionValues(prog2::ProgrammerDesk& desk,
                                 const std::string& attr, int steps);
EditReport sortSelectionValues(prog2::ProgrammerDesk& desk,
                               const std::string& attr, bool ascending = true);
EditReport shuffleSelectionValues(prog2::ProgrammerDesk& desk,
                                  const std::string& attr,
                                  std::uint32_t seed = 1);
// Timing layers: fade' = clampTime(fade*fadeFactor + fadeOffset),
// likewise delay. `attr` empty = every entry of selected fixtures.
EditReport transformTiming(prog2::ProgrammerDesk& desk,
                           const std::string& attr, double fadeFactor,
                           double delayFactor, double fadeOffset = 0.0,
                           double delayOffset = 0.0);

// ============================================ knockout / extract / update
enum class KnockoutMode {
    Deactivate,  // keep entries, mark inactive (recallable via activate)
    Remove       // delete entries outright
};

// Knock values out of the active programmer. Selection-scoped unless
// noted; park does not protect against knockout (park is an output
// overlay, knockout edits the programmer underneath). One undo step.
// applied = entries knocked out.
EditReport knockoutAttribute(prog2::ProgrammerDesk& desk,
                             const std::string& attr,
                             KnockoutMode mode = KnockoutMode::Deactivate,
                             bool selectedOnly = true);
EditReport knockoutGroup(prog2::ProgrammerDesk& desk,
                         const prog3::AttributeGroupRegistry& reg,
                         const std::string& group,
                         KnockoutMode mode = KnockoutMode::Deactivate,
                         bool selectedOnly = true);
EditReport knockoutFixture(prog2::ProgrammerDesk& desk, FixtureId fixture,
                           KnockoutMode mode = KnockoutMode::Deactivate);
EditReport knockoutSelection(prog2::ProgrammerDesk& desk,
                             KnockoutMode mode = KnockoutMode::Deactivate);
// Release (knock out) every active value that already equals the
// reference (e.g. playback base) within epsilon: the programmer then
// only holds true deltas. Returns entries released.
EditReport releaseUnchanged(prog2::ProgrammerDesk& desk,
                            const ValueMap& reference, double epsilon = 1e-9,
                            KnockoutMode mode = KnockoutMode::Remove);
// Extract reference values into the programmer ("take" playback into
// the programmer so it can be edited/stored). Fixtures empty =
// selection; attributes empty = all present in the reference.
// Existing programmer values are kept unless overwrite=true.
EditReport extractValues(prog2::ProgrammerDesk& desk,
                         const ValueMap& reference,
                         const std::vector<FixtureId>& fixtures = {},
                         const std::set<std::string>& attributes = {},
                         bool overwrite = false);
// Values in `active` that differ from `reference` (new or changed
// beyond epsilon). Removed keys are not representable in a ValueMap
// and are reported by diffValueMaps instead.
ValueMap deltaValues(const ValueMap& active, const ValueMap& reference,
                     double epsilon = 1e-9);

// Store only the delta of the active programmer against a reference
// as a selective preset (filtered to the pool's group like prog3).
// An empty delta stores nothing and reports ok=false.
BatchReport storeDeltaPreset(prog3::PresetPools& pools,
                             const prog2::ProgrammerDesk& desk,
                             const prog3::AttributeGroupRegistry& reg,
                             const std::string& pool, int slot,
                             const ValueMap& reference,
                             const std::string& name = "",
                             const std::string& tag = "",
                             double epsilon = 1e-9,
                             bool overwrite = true);

// A preset the current programmer edits could update: it shares
// fixture+attribute keys (selective) or attributes on selected
// fixtures (global) with active values.
struct UpdateCandidate {
    std::string pool;
    int slot = 0;
    std::string name;
    PresetScope scope = PresetScope::Selective;
    bool locked = false;
    std::size_t overlap = 0;  // shared keys
    std::size_t changed = 0;  // shared keys whose value differs
};
// Candidates across all pools (or one pool when `pool` non-empty),
// most-changed first, then pool/slot. Zero-overlap presets excluded.
std::vector<UpdateCandidate> updateCandidates(
    const prog3::PresetPools& pools, const prog2::ProgrammerDesk& desk,
    const std::string& pool = "", double epsilon = 1e-9);
// Apply an update: merge the overlapping active values into the
// preset, preserving its other values, name, tag, timing and scope.
// Global presets take the first selected fixture's value per
// attribute (selection order). Locked presets refuse.
BatchReport applyPresetUpdate(prog3::PresetPools& pools,
                              const prog2::ProgrammerDesk& desk,
                              const std::string& pool, int slot);

// ========================================= selection query / stored picks
enum class ParkedFilter { Any, OnlyParked, ExcludeParked };
struct SelectionQuery {
    std::string attribute;      // empty = any attribute
    double minValue = 0.0;      // inclusive range for `attribute`
    double maxValue = 1.0;
    bool touchedOnly = false;   // fixture holds any active value
    bool untouchedOnly = false; // fixture holds no active value
    ParkedFilter parked = ParkedFilter::Any;
    // Attribute must be present (active) when non-empty; with
    // attribute empty, min/max apply to "any attribute in range"
    // only when anyAttributeInRange is set.
    bool anyAttributeInRange = false;
};
// Fixtures of `universe` (order preserved, duplicates dropped)
// matching the query against a value map (+ optional park registry).
std::vector<FixtureId> queryFixtures(const ValueMap& values,
                                     const std::vector<FixtureId>& universe,
                                     const SelectionQuery& query,
                                     const prog2::ParkRegistry* park = nullptr);
// Same against the desk's active programmer (blind-aware) + park.
std::vector<FixtureId> queryDesk(const prog2::ProgrammerDesk& desk,
                                 const std::vector<FixtureId>& universe,
                                 const SelectionQuery& query);
// Apply a query as the desk selection (one undo step); returns hits.
std::vector<FixtureId> selectByQuery(prog2::ProgrammerDesk& desk,
                                     const std::vector<FixtureId>& universe,
                                     const SelectionQuery& query,
                                     RecallMode mode = RecallMode::Replace);
// Step through touched fixtures (selection order first, then the
// remaining touched fixtures ascending). `from` need not be touched.
// nullopt when nothing is touched / no wrap and past the end.
std::optional<FixtureId> nextTouched(const prog2::ProgrammerDesk& desk,
                                     std::optional<FixtureId> from,
                                     bool forward = true, bool wrap = true);

// Named stored selections (ordered fixture lists), independent of
// fixture groups: a snapshot of a selection, recallable with modes.
struct StoredSelection {
    int id = 0;
    std::string name;                 // unique, case-insensitive
    std::vector<FixtureId> fixtures;  // ordered, duplicate-free
    std::string tag, color, notes;
    bool locked = false;
    bool operator==(const StoredSelection&) const = default;
};
class StoredSelections {
public:
    bool add(StoredSelection entry, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);
    bool rename(int id, std::string name);
    bool setLocked(int id, bool locked);
    [[nodiscard]] const StoredSelection* find(int id) const;
    [[nodiscard]] const StoredSelection* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<StoredSelection> list() const;  // by id
    [[nodiscard]] std::vector<StoredSelection> search(const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return entries_.size(); }
    void clear() { entries_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    // Snapshot the desk's active selection under an id/name.
    BatchReport captureFrom(const prog2::ProgrammerDesk& desk, int id,
                            std::string name, bool replace = false);
    // Recall into the desk's active selection (blind-aware, one undo).
    bool recallTo(prog2::ProgrammerDesk& desk, int id,
                  RecallMode mode = RecallMode::Replace) const;
    // Set algebra into a new stored selection (prog2 GroupOp order:
    // result follows a, then new items from b).
    BatchReport derive(int newId, std::string name, int a, int b,
                       prog2::GroupOp op);
    // Which stored selections contain a fixture (ids ascending).
    [[nodiscard]] std::vector<int> containing(FixtureId fixture) const;
    // Problems: duplicate names, empty selections, fixtures outside
    // `universe` (when given). Empty list = healthy.
    [[nodiscard]] std::vector<std::string> validate(
        const std::vector<FixtureId>& universe = {}) const;
    [[nodiscard]] const std::map<int, StoredSelection>& entries() const {
        return entries_;
    }
    void setEntries(std::map<int, StoredSelection> e) {
        entries_ = std::move(e);
    }
private:
    std::map<int, StoredSelection> entries_;
    StoredSelection* findMut(int id);
};

// ==================================================== preset morph timeline
enum class Easing { Linear, SmoothStep, EaseIn, EaseOut, EaseInOut, Sine, Step };
std::string easingName(Easing e);
std::optional<Easing> easingFromName(const std::string& name);
double easeValue(Easing e, double t);  // t clamped 0..1

enum class MorphLoop { Once, Loop, PingPong };
std::string morphLoopName(MorphLoop m);
std::optional<MorphLoop> morphLoopFromName(const std::string& name);

struct MorphKeyframe {
    double time = 0.0;        // seconds on the timeline, >= 0
    std::string pool;
    int slot = 0;
    Easing easingToNext = Easing::Linear;  // shapes the segment after it
    std::string label;
    bool operator==(const MorphKeyframe&) const = default;
};
struct MorphSample {
    ValueMap values;
    double fade = 0.0, delay = 0.0;  // interpolated preset timing
    std::size_t fromIndex = 0, toIndex = 0;  // keyframe indices
    double localT = 0.0;             // eased position in the segment
    double time = 0.0;               // timeline time actually sampled
    bool ok = false;
};

// Keyframed preset crossfade. Sampling blends the two surrounding
// presets: selective values as stored, global values expanded onto
// the given selection. A key present on only one side holds its
// value across the segment (it does not fade to nothing).
class MorphTimeline {
public:
    // Insert sorted by time; a keyframe at (nearly) the same time
    // replaces the existing one when replaceSameTime, else fails.
    bool addKeyframe(MorphKeyframe keyframe, bool replaceSameTime = true);
    bool removeKeyframe(std::size_t index);
    std::size_t removePreset(const std::string& pool, int slot);
    void clear() { keyframes_.clear(); }
    [[nodiscard]] const std::vector<MorphKeyframe>& keyframes() const {
        return keyframes_;
    }
    void setKeyframes(std::vector<MorphKeyframe> k);
    [[nodiscard]] std::size_t size() const { return keyframes_.size(); }
    [[nodiscard]] double duration() const;  // last keyframe time, 0 if <2
    // Missing presets / empty timeline problems. Empty = healthy.
    [[nodiscard]] std::vector<std::string> validate(
        const prog3::PresetPools& pools) const;
    // Map a wall-clock time onto the timeline per loop mode.
    [[nodiscard]] double mapTime(double time, MorphLoop loop) const;
    [[nodiscard]] MorphSample sample(const prog3::PresetPools& pools,
                                     const std::vector<FixtureId>& selection,
                                     double time,
                                     MorphLoop loop = MorphLoop::Once) const;
    // Sample and write into the desk's active programmer (blind- and
    // park-aware, one undo step; sampled fade/delay become the
    // entries' timing). Global expansion uses the desk selection.
    EditReport applyToDesk(prog2::ProgrammerDesk& desk,
                           const prog3::PresetPools& pools, double time,
                           MorphLoop loop = MorphLoop::Once) const;
    // Timeline editing: shift all times (clamped >= 0, order kept),
    // scale times around 0, mirror the timeline (reverse order).
    void shiftTimes(double delta);
    void scaleTimes(double factor);
    void reverse();
private:
    std::vector<MorphKeyframe> keyframes_;  // sorted by time
};

// ================================================= branching history + log
// Branching history over programmer states: pushing after a checkout
// of an older node creates a branch instead of discarding the future
// (unlike linear undo). Node ids are stable and never reused.
class HistoryTree {
public:
    struct Node {
        int id = 0;
        int parent = 0;               // 0 = root
        std::string label;
        prog2::ProgrammerState state;
        std::uint64_t tick = 0;
        bool operator==(const Node&) const = default;
    };
    // Push a state as a child of the current node (root when empty);
    // it becomes current. Returns the new node id.
    int push(prog2::ProgrammerState state, std::string label = "");
    [[nodiscard]] std::optional<int> currentId() const { return current_; }
    [[nodiscard]] const Node* find(int id) const;
    [[nodiscard]] const Node* current() const;
    // Make a node current and return its state (nullopt = unknown).
    std::optional<prog2::ProgrammerState> checkout(int id);
    bool renameNode(int id, std::string label);
    [[nodiscard]] std::vector<int> children(int id) const;  // ascending
    [[nodiscard]] std::vector<int> leaves() const;
    [[nodiscard]] std::vector<int> path(int id) const;  // root..id
    [[nodiscard]] int depth(int id) const;              // root = 0, -1 unknown
    [[nodiscard]] std::optional<StateDiff> diffNodes(int a, int b) const;
    [[nodiscard]] std::size_t size() const { return nodes_.size(); }
    void clear() { nodes_.clear(); current_.reset(); }
    // Prune oldest leaf nodes (never the current node or its
    // ancestors) until at most maxNodes remain. Returns removed.
    std::size_t prune(std::size_t maxNodes);
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] const std::map<int, Node>& nodes() const { return nodes_; }
    [[nodiscard]] int nextId() const { return nextId_; }
    void setNodes(std::map<int, Node> nodes, std::optional<int> current,
                  int nextId);
private:
    std::map<int, Node> nodes_;
    std::optional<int> current_;
    int nextId_ = 1;
    std::uint64_t tick_ = 0;
};

// Append-only journal of facade operations (audit / explainability).
struct JournalEntry {
    std::uint64_t tick = 0;
    std::string kind;    // e.g. "transform", "world", "morph"
    std::string label;
    std::string detail;
    std::size_t applied = 0, skipped = 0;
    bool ok = true;
    bool operator==(const JournalEntry&) const = default;
};
class EditJournal {
public:
    void record(std::string kind, std::string label, std::string detail = "",
                std::size_t applied = 0, std::size_t skipped = 0,
                bool ok = true);
    [[nodiscard]] const std::vector<JournalEntry>& entries() const {
        return entries_;
    }
    [[nodiscard]] std::vector<JournalEntry> filter(
        const std::string& kind, const std::string& needle = "") const;
    [[nodiscard]] std::vector<JournalEntry> last(std::size_t n) const;
    [[nodiscard]] std::size_t size() const { return entries_.size(); }
    void clear() { entries_.clear(); }
    void setLimit(std::size_t n);  // 0 = unlimited; oldest dropped
    [[nodiscard]] std::uint64_t tick() const { return tick_; }
    void setEntries(std::vector<JournalEntry> e, std::uint64_t tick) {
        entries_ = std::move(e);
        tick_ = tick;
    }
private:
    std::vector<JournalEntry> entries_;
    std::uint64_t tick_ = 0;
    std::size_t limit_ = 1000;
};

// ------------------------------------------------------------------ facade
// Owns the prog4 desk plus all prog5 state. Resolution is prog4's
// (prog3 -> group masters -> park re-applied; park always wins).
// Facade operations journal themselves. Persistence is one JSON
// document (prog4 nested via its own shape); malformed input
// mutates nothing.
class Prog5Desk {
public:
    prog4::Prog4Desk prog4;
    WorldBook worlds;
    StoredSelections selections;
    MorphTimeline morph;
    HistoryTree history;
    EditJournal journal;

    Prog5Desk() = default;

    // Worlds against the desk's active programmer.
    BatchReport createWorldFromDesk(int id, std::string name,
                                    std::string owner = "");
    BatchReport switchWorld(int id);
    BatchReport captureWorld(int id);
    BatchReport applyWorld(int id,
                           WorldApplyMode mode = WorldApplyMode::Replace);

    // Transforms / knockout / extract with journaling.
    EditReport transform(const std::string& attr, const ValueTransform& t);
    EditReport knockout(const std::string& attr,
                        KnockoutMode mode = KnockoutMode::Deactivate);
    EditReport extract(const ValueMap& reference, bool overwrite = false);
    EditReport applyMorph(double time, MorphLoop loop = MorphLoop::Once);

    // History helpers over the active programmer state.
    int pushHistory(std::string label = "");
    bool checkoutHistory(int nodeId);  // restores state, one undo step

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog4.resolve(base, previewBlind);
    }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog4.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
};

} // namespace lumen::prog5
