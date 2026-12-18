#pragma once
// LUMEN prog10 — console programmer depth layer (depth 10).
//
// Five axes, deepened on top of prog9 (clipboard / content filters /
// fixture sheet / preset links / parameter locks), prog8 (chasers /
// dependencies / reference index / fade planner / generative tools),
// prog7 (timecode triggers / macros / safety interlocks / recorder /
// merge), prog6 (cue sheet / remap / calibration / audit / looks),
// prog5 (worlds / transforms / knockout / morph / branching history),
// prog4 (preset pools / groups / selection grid), prog3 (encoder
// banks / presets / blind / fan-align) and prog2 (programmer desk /
// park / highlight):
//
//  1. Channel functions: named value ranges per attribute ("shutter
//     closed 0-5%", "gobo 3", "strobe fast"), label lookup for a
//     value, snapping a value into its nearest function, stepping to
//     the next/previous function, gap/coverage analysis and overlap
//     validation. Ranges are [lo, hi); the topmost hi is inclusive,
//     so a shared edge belongs to the upper range.
//  2. HTP / LTP / lowest merge modes per attribute (with per-feature
//     and desk defaults; dimmer-feature attributes default to HTP,
//     everything else to LTP — the usual console convention). In
//     facade resolution the merge against the base/playback values
//     runs after prog9 preset links, never overwrites a parked key,
//     and the prog7 safety interlocks still run last (the prog7
//     exception, unchanged).
//  3. Recent values + favourites: a bounded per-attribute MRU of the
//     values the operator actually used (recorded by facade edits,
//     epsilon-deduped, usage-counted), pinned favourites with labels,
//     most-used ranking and one-call recall onto the selection.
//  4. Timing palettes: named fade/delay timing per feature group
//     with per-attribute overrides and a palette default, captured
//     from the current programmer (per-feature means), blended and
//     scaled, applied to existing entries without touching values.
//  5. Operator profiles + permissions: named profiles (admin /
//     operator / viewer / custom) with allowed feature groups, a
//     fixture scope and an optional value ceiling. The active
//     profile guards facade edits; refusals are counted separately
//     (skippedDenied) with a human-readable denial reason. A lock
//     (prog9) refuses one parameter, park freezes output, a profile
//     refuses a class of edits — three different tools. No active
//     profile = unrestricted (single-operator desk).
//
// Self-contained C++20, no AI, demo/virtual values only: nothing here
// transmits anywhere. Desk edits are blind-aware, park-aware,
// lock-aware, profile-aware and one undo step where they touch
// programmer values.
#include "lumen/prog9/prog9.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog10 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog9's PasteReport plus the
// profile-denial and miscellaneous skip counters.
struct EditReport10 {
    std::size_t applied = 0;
    std::size_t skippedParked = 0;
    std::size_t skippedLocked = 0;
    std::size_t skippedDenied = 0;  // active operator profile refused
    std::size_t skippedOther = 0;   // no entry / no function / no timing
    std::size_t removed = 0;
    bool blind = false;
    [[nodiscard]] std::size_t skipped() const {
        return skippedParked + skippedLocked + skippedDenied + skippedOther;
    }
};

// ======================================================== channel functions
struct ChannelFunction {
    std::string attribute;  // normalised
    std::string label;      // unique per attribute, case-insensitive
    double lo = 0.0;        // 0..1, lo <= hi
    double hi = 1.0;
    // Value written when snapping/stepping into this function.
    // nullopt = range centre.
    std::optional<double> snapValue;
    std::string notes;
    bool operator==(const ChannelFunction&) const = default;
    [[nodiscard]] double centre() const { return (lo + hi) / 2.0; }
    [[nodiscard]] double snapTarget() const {
        return snapValue ? prog2::clamp01(*snapValue) : centre();
    }
    [[nodiscard]] bool contains(double value, bool topInclusive) const;
};

enum class SnapMode {
    Centre,       // snap target (centre unless overridden)
    LowEdge,      // range lo
    HighEdge,     // range hi (nudged inside when hi < 1)
    NearestEdge,  // whichever edge is closer to the value
    KeepIfInside  // inside a range: unchanged; outside: centre
};
std::string snapModeName(SnapMode m);
std::optional<SnapMode> snapModeFromName(const std::string& name);

class FunctionBook {
public:
    // Refuses invalid ranges and overlaps with an existing function
    // of the same attribute, unless replace (overlapping functions
    // and a same-label function are then removed first).
    bool add(ChannelFunction function, bool replace = false);
    bool remove(const std::string& attribute, const std::string& label);
    void clear(const std::string& attribute = "");  // "" = everything
    // Example shutter/strobe/gobo/prism ranges; explicit opt-in only.
    std::size_t installDefaults();

    [[nodiscard]] std::vector<ChannelFunction> functions(
        const std::string& attribute) const;  // sorted by lo
    [[nodiscard]] std::set<std::string> attributes() const;
    [[nodiscard]] std::size_t size() const;
    [[nodiscard]] bool empty() const { return size() == 0; }
    // Function containing the value, if any.
    [[nodiscard]] std::optional<ChannelFunction> find(
        const std::string& attribute, double value) const;
    [[nodiscard]] std::optional<std::string> labelFor(
        const std::string& attribute, double value) const;
    // Nearest function by distance to its range (ties: lower range).
    [[nodiscard]] std::optional<ChannelFunction> nearest(
        const std::string& attribute, double value) const;
    // Snap a value into its nearest function. nullopt when the
    // attribute has no functions.
    [[nodiscard]] std::optional<double> snap(const std::string& attribute,
                                             double value,
                                             SnapMode mode = SnapMode::Centre) const;
    // Snap target of the next/previous function relative to the
    // value's current position (inside a range: the neighbouring
    // range; between ranges: the next range that way). Wraps when
    // asked; nullopt at the end otherwise / no functions.
    [[nodiscard]] std::optional<double> step(const std::string& attribute,
                                             double value, int direction,
                                             bool wrap = true) const;
    // Uncovered intervals of [0,1] and covered fraction for one
    // attribute (empty gaps + coverage 1 = fully labelled).
    [[nodiscard]] std::vector<std::pair<double, double>> gaps(
        const std::string& attribute) const;
    [[nodiscard]] double coverage(const std::string& attribute) const;
    [[nodiscard]] std::vector<ChannelFunction> search(
        const std::string& needle) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<std::string,
                                 std::vector<ChannelFunction>>&
    all() const {
        return byAttribute_;
    }
    void setAll(std::map<std::string, std::vector<ChannelFunction>> all);
private:
    std::map<std::string, std::vector<ChannelFunction>> byAttribute_;
};

struct SnapReport {
    ValueMap values;
    std::size_t snapped = 0;     // value changed
    std::size_t unchanged = 0;   // already at the snap target
    std::size_t noFunction = 0;  // attribute has no functions
};
// Pure: snap every value whose attribute is in `attributes`
// (empty = every attribute that has functions).
SnapReport snapValues(const ValueMap& values, const FunctionBook& book,
                      SnapMode mode = SnapMode::Centre,
                      const std::set<std::string>& attributes = {});
// Label per key present in `values` (only labelled keys appear).
std::map<std::pair<FixtureId, std::string>, std::string> describeValues(
    const ValueMap& values, const FunctionBook& book);

// ============================================================ merge modes
enum class MergeMode {
    Ltp,     // latest takes precedence: programmer wins over base
    Htp,     // highest takes precedence: max(programmer, base)
    Lowest   // lowest takes precedence: min(programmer, base)
};
std::string mergeModeName(MergeMode m);
std::optional<MergeMode> mergeModeFromName(const std::string& name);

class MergeModes {
public:
    bool setAttribute(const std::string& attribute, MergeMode mode);
    bool clearAttribute(const std::string& attribute);
    void setFeature(FeatureGroup feature, MergeMode mode);
    bool clearFeature(FeatureGroup feature);
    // Desk default for attributes with no override at all. When
    // unset, the convention default applies (Dimmer feature = HTP,
    // everything else LTP).
    void setDefault(std::optional<MergeMode> mode) { default_ = mode; }
    [[nodiscard]] std::optional<MergeMode> defaultMode() const {
        return default_;
    }
    void clear() {
        byAttribute_.clear();
        byFeature_.clear();
        default_.reset();
    }
    // Attribute override > feature override > desk default >
    // convention default.
    [[nodiscard]] MergeMode modeFor(const std::string& attribute) const;
    [[nodiscard]] std::map<std::string, MergeMode> attributeOverrides()
        const {
        return byAttribute_;
    }
    [[nodiscard]] std::map<FeatureGroup, MergeMode> featureOverrides()
        const {
        return byFeature_;
    }
    [[nodiscard]] std::vector<std::string> validate() const;
    void setOverrides(std::map<std::string, MergeMode> byAttribute,
                      std::map<FeatureGroup, MergeMode> byFeature,
                      std::optional<MergeMode> fallback);
private:
    std::map<std::string, MergeMode> byAttribute_;
    std::map<FeatureGroup, MergeMode> byFeature_;
    std::optional<MergeMode> default_;
};

// Pure merge of programmer over base under the modes. Parked keys
// always read as the parked value. Keys present on only one side
// pass through (HTP/Lowest with an absent side = the present side).
ValueMap mergeValues(const ValueMap& programmer, const ValueMap& base,
                     const MergeModes& modes, const ValueMap& parked = {});
// Merge base into an already-resolved map in place: HTP/Lowest keys
// where base wins are rewritten with provenance "base+htp" /
// "base+lowest"; parked keys are never touched. Returns how many
// keys changed. LTP keys are left exactly as resolved.
std::size_t applyMergeToResolved(ResolvedMap& resolved,
                                 const ValueMap& base,
                                 const MergeModes& modes,
                                 const ValueMap& parked = {});

// ==================================================== recent values / MRU
struct RecentEntry {
    std::string attribute;
    double value = 0.0;
    std::size_t count = 1;      // times recorded
    std::uint64_t seq = 0;      // last-recorded order (higher = newer)
    bool favourite = false;
    std::string label;          // favourite label (free-form)
    bool operator==(const RecentEntry&) const = default;
};

class RecentValues {
public:
    explicit RecentValues(std::size_t capacityPerAttribute = 12);
    void setCapacity(std::size_t capacity);  // 1..200, trims oldest
    [[nodiscard]] std::size_t capacity() const { return capacity_; }
    // Values within epsilon of an existing entry merge into it.
    void setEpsilon(double epsilon);  // clamped 0..0.1
    [[nodiscard]] double epsilon() const { return epsilon_; }

    // Record a used value: moves/creates the entry at the front of
    // its attribute list, bumps its count. Favourites are never
    // trimmed by capacity. False for an invalid attribute.
    bool record(const std::string& attribute, double value,
                std::string label = "");
    [[nodiscard]] std::vector<RecentEntry> list(
        const std::string& attribute) const;  // MRU first
    [[nodiscard]] std::set<std::string> attributes() const;
    [[nodiscard]] std::optional<double> lastValue(
        const std::string& attribute) const;
    [[nodiscard]] std::vector<RecentEntry> favourites(
        const std::string& attribute = "") const;
    // Pin/unpin a value (creating the entry when pinning a new one).
    bool setFavourite(const std::string& attribute, double value,
                      bool favourite, std::string label = "");
    bool remove(const std::string& attribute, double value);
    void clear(const std::string& attribute = "",
               bool keepFavourites = false);
    [[nodiscard]] std::vector<RecentEntry> mostUsed(
        const std::string& attribute, std::size_t limit = 5) const;
    [[nodiscard]] std::vector<RecentEntry> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const;          // entries
    [[nodiscard]] std::size_t totalRecords() const;  // sum of counts
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<std::string, std::vector<RecentEntry>>&
    all() const {
        return byAttribute_;
    }
    void setAll(std::map<std::string, std::vector<RecentEntry>> all,
                std::uint64_t nextSeq = 0);
    [[nodiscard]] std::uint64_t nextSeq() const { return nextSeq_; }
private:
    std::map<std::string, std::vector<RecentEntry>> byAttribute_;
    std::size_t capacity_ = 12;
    double epsilon_ = 0.001;
    std::uint64_t nextSeq_ = 1;
    void trimList(const std::string& attribute);
};

// ======================================================== timing palettes
struct Timing {
    double fade = 0.0;   // seconds, clamped 0..3600
    double delay = 0.0;
    bool operator==(const Timing&) const = default;
};

struct TimingPalette {
    int id = 0;
    std::string name;  // unique, case-insensitive
    bool locked = false;
    std::map<FeatureGroup, Timing> perFeature;
    std::map<std::string, Timing> perAttribute;  // normalised keys
    std::optional<Timing> fallback;              // palette default
    std::string notes;
    bool operator==(const TimingPalette&) const = default;
    // Attribute override > feature > fallback; nullopt = no timing
    // defined for this attribute (apply leaves the entry alone).
    [[nodiscard]] std::optional<Timing> timingFor(
        const std::string& attribute) const;
    [[nodiscard]] std::vector<std::string> validate() const;
};

// Blend two palettes (t clamped 0..1, NaN = 0): keys union; a key
// present on one side only blends against that side's fallback, or
// passes through when neither side defines a fallback for it.
TimingPalette blendPalettes(const TimingPalette& a, const TimingPalette& b,
                            double t);
// Scale every fade/delay (factor clamped >= 0, NaN = 1).
TimingPalette scalePalette(TimingPalette palette, double factor);
// Capture per-feature mean fade/delay from entries (active only
// unless asked); fallback = overall mean. Empty entries = palette
// with no timings (validate() says so).
TimingPalette capturePalette(const EntryMap& entries, int id,
                             std::string name, bool activeOnly = true);

struct TimingReport {
    std::size_t applied = 0;
    std::size_t skippedNoTiming = 0;
};
// Pure-ish: rewrite fade/delay of existing entries in place (values
// and active flags untouched). `fixtures` empty = all fixtures.
TimingReport applyTiming(EntryMap& entries, const TimingPalette& palette,
                         const std::set<FixtureId>& fixtures = {});

class TimingBook {
public:
    bool add(TimingPalette palette, bool replace = false,
             bool force = false);
    bool remove(int id, bool force = false);  // locked guard
    bool rename(int id, std::string name);
    bool setLocked(int id, bool locked);
    bool duplicate(int id, int newId, std::string name);
    [[nodiscard]] const TimingPalette* find(int id) const;
    [[nodiscard]] const TimingPalette* findByName(
        const std::string& name) const;
    [[nodiscard]] std::vector<TimingPalette> list() const;  // by id
    [[nodiscard]] std::vector<TimingPalette> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return palettes_.size(); }
    void clear() { palettes_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, TimingPalette>& palettes() const {
        return palettes_;
    }
    void setPalettes(std::map<int, TimingPalette> p) {
        palettes_ = std::move(p);
    }
private:
    std::map<int, TimingPalette> palettes_;
    TimingPalette* findMut(int id);
};

// ====================================================== operator profiles
enum class OperatorRole { Admin, Operator, Viewer, Custom };
std::string operatorRoleName(OperatorRole r);
std::optional<OperatorRole> operatorRoleFromName(const std::string& name);

struct OperatorProfile {
    int id = 0;
    std::string name;  // unique, case-insensitive
    OperatorRole role = OperatorRole::Operator;
    bool locked = false;
    bool canEdit = true;  // false = read-only (viewer)
    std::set<FeatureGroup> features;         // empty = all
    std::set<FeatureGroup> excludeFeatures;
    std::set<FixtureId> fixtures;            // empty = all (scope)
    std::set<FixtureId> excludeFixtures;
    // Edits writing a value above this ceiling are denied (not
    // clamped — the operator is told, not silently overridden).
    std::optional<double> maxValue;
    std::string notes;
    bool operator==(const OperatorProfile&) const = default;
    // Admin bypasses feature/fixture/ceiling restrictions (but not
    // canEdit=false). `value` nullopt skips the ceiling check
    // (timing-only edits).
    [[nodiscard]] bool allows(FixtureId fixture,
                              const std::string& attribute,
                              std::optional<double> value = std::nullopt)
        const;
    [[nodiscard]] std::optional<std::string> denialReason(
        FixtureId fixture, const std::string& attribute,
        std::optional<double> value = std::nullopt) const;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Role presets: Admin/Operator unrestricted editors, Viewer
// read-only, Custom an unrestricted editor ready to be narrowed.
OperatorProfile makeProfile(int id, std::string name, OperatorRole role);

class OperatorBook {
public:
    bool add(OperatorProfile profile, bool replace = false,
             bool force = false);
    bool remove(int id, bool force = false);  // locked + active guard
    bool rename(int id, std::string name);
    bool setLocked(int id, bool locked);
    bool duplicate(int id, int newId, std::string name);
    [[nodiscard]] const OperatorProfile* find(int id) const;
    [[nodiscard]] const OperatorProfile* findByName(
        const std::string& name) const;
    [[nodiscard]] std::vector<OperatorProfile> list() const;  // by id
    [[nodiscard]] std::vector<OperatorProfile> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return profiles_.size(); }
    void clear() {
        profiles_.clear();
        activeId_ = 0;
    }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    // Active profile: 0 = none = unrestricted single-operator desk.
    bool setActive(int id);  // 0 clears; unknown id refused
    [[nodiscard]] int activeId() const { return activeId_; }
    [[nodiscard]] const OperatorProfile* active() const;
    // Guard used by facade edits (true when no profile is active).
    [[nodiscard]] bool allows(FixtureId fixture,
                              const std::string& attribute,
                              std::optional<double> value = std::nullopt)
        const;
    [[nodiscard]] std::optional<std::string> denialReason(
        FixtureId fixture, const std::string& attribute,
        std::optional<double> value = std::nullopt) const;
    [[nodiscard]] std::size_t countDenied(const ValueMap& values) const;

    [[nodiscard]] const std::map<int, OperatorProfile>& profiles() const {
        return profiles_;
    }
    void setProfiles(std::map<int, OperatorProfile> p, int activeId = 0);
private:
    std::map<int, OperatorProfile> profiles_;
    int activeId_ = 0;
    OperatorProfile* findMut(int id);
};

// ----------------------------------------------------------------- facade
// Owns the prog9 desk plus channel functions, merge modes, recent
// values, timing palettes and operator profiles. Resolution:
// prog6 (calibration, park raw) -> prog8 dependencies (parked keys
// protected) -> prog9 preset links (parked keys protected) ->
// HTP/LTP merge against base (parked keys protected) -> prog7
// interlock clamp LAST (safety overrides park, the prog7 exception).
class Prog10Desk {
public:
    prog9::Prog9Desk prog9;
    FunctionBook functions;
    MergeModes mergeModes;
    RecentValues recents;
    TimingBook timings;
    OperatorBook operators;

    Prog10Desk() = default;

    // Guarded edits over the selection / value map (park-, lock- and
    // profile-aware, blind-aware, one undo step). Successful writes
    // are recorded into recents. applyValues merge=false replaces
    // the programmer, keeping parked/locked/denied entries.
    EditReport10 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport10 applyValues(const ValueMap& values, bool merge = true);

    // Channel functions against the selection: snap existing entries
    // of `attribute`, or step each selected fixture to the
    // next/previous function (creating the entry when absent, from
    // the resolved value). describeSelection labels the resolved
    // values of the selection (fixture -> label, labelled only).
    EditReport10 snapSelection(const std::string& attribute,
                               SnapMode mode = SnapMode::Centre);
    EditReport10 stepSelection(const std::string& attribute, int direction,
                               bool wrap = true);
    [[nodiscard]] std::map<FixtureId, std::string> describeSelection(
        const std::string& attribute) const;

    // Timing palettes against the desk.
    EditReport10 applyTimingPalette(int paletteId,
                                    bool selectedOnly = true);
    bool captureTimingPalette(int paletteId, std::string name,
                              bool selectedOnly = true);

    // Recent values: recall the index-th MRU entry / favourite of an
    // attribute onto the selection (through the guarded edit, so it
    // re-records and moves to the front). favouriteLast pins the
    // most recent value of an attribute.
    EditReport10 recallRecent(const std::string& attribute,
                              std::size_t index = 0);
    EditReport10 recallFavourite(const std::string& attribute,
                                 std::size_t index = 0);
    bool favouriteLast(const std::string& attribute,
                       std::string label = "");

    // Operator profiles.
    bool setActiveOperator(int id);  // 0 = unrestricted
    [[nodiscard]] std::optional<std::string> denialReason(
        FixtureId fixture, const std::string& attribute,
        std::optional<double> value = std::nullopt) const {
        return operators.denialReason(fixture, attribute, value);
    }

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const;
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false);
    void resetRateMemory() { lastOutput_.reset(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog2::flatten(resolve(base, previewBlind));
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    std::optional<ValueMap> lastOutput_;
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    // Shared guard for one key; bumps the right skip counter and
    // returns false when the edit must not happen.
    bool guard(FixtureId fixture, const std::string& attribute,
               std::optional<double> value, EditReport10& report) const;
};

} // namespace lumen::prog10
