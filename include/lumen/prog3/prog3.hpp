#pragma once
// LUMEN prog3 — console programmer depth layer (depth 3).
//
// Encoder banks, attribute groups, preset pools, blind-edit workspace,
// highlight/solo and fan/align, built on the prog2 programmer desk.
// Self-contained C++20, no AI, demo/virtual values only: nothing here
// transmits anywhere. Every desk edit is park-aware, routes to the blind
// buffer while blind is active, and lands as ONE undo step on the target
// programmer (state snapshot -> mutate -> restore).
//
// Resolution order when using Prog3Desk::resolve():
//   prog2 desk (base -> layers -> live -> blind preview -> desk highlight
//   -> park) -> solo suppression -> highlight session -> park re-applied.
// Park therefore always wins; blind edits never reach live output until
// committed; highlight/solo are overlays and never mutate the programmer.
#include "lumen/prog2/prog2.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lumen::prog3 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::Selection;
using prog2::StoreMode;
using prog2::StoreReport;
using prog2::EditReport;
using prog2::ResolvedMap;

// ---------------------------------------------------------- attribute groups
// A named, ordered bundle of attributes: the unit encoder banks are paged
// by, preset pools are typed by, and store/recall filters select by.
struct AttributeGroup {
    std::string name;                        // unique, case-insensitive
    std::vector<std::string> attributes;     // normalised, deduped, ordered
    prog2::FeatureGroup feature = prog2::FeatureGroup::Other;
    std::string tag;                         // free-form colour/category
    int order = 0;                           // encoder-page order
    bool builtin = false;                    // protected from removal
    bool operator==(const AttributeGroup&) const = default;
};

class AttributeGroupRegistry {
public:
    AttributeGroupRegistry() = default;
    static AttributeGroupRegistry makeDefault();  // Dimmer/Position/Color/...

    // Add or (replace=true) overwrite a group. Names/attributes are
    // normalised; empty name or empty attribute list is rejected.
    bool add(AttributeGroup group, bool replace = false);
    bool remove(const std::string& name, bool force = false);  // builtin guard
    bool rename(const std::string& name, std::string newName);
    // Append/remove one attribute in a group (deduped, normalised).
    bool addAttribute(const std::string& group, const std::string& attr);
    bool removeAttribute(const std::string& group, const std::string& attr);
    [[nodiscard]] const AttributeGroup* find(const std::string& name) const;
    [[nodiscard]] std::vector<AttributeGroup> list() const;   // by order,name
    [[nodiscard]] std::vector<AttributeGroup> search(const std::string& needle) const;
    [[nodiscard]] std::vector<std::string> groupsForAttribute(const std::string& attr) const;
    [[nodiscard]] std::set<std::string> attributesOf(const std::string& group) const;
    [[nodiscard]] std::size_t size() const { return groups_.size(); }
    void clearUserGroups();
    void clear() { groups_.clear(); }
    [[nodiscard]] const std::vector<AttributeGroup>& groups() const { return groups_; }
    void setGroups(std::vector<AttributeGroup> g);
private:
    std::vector<AttributeGroup> groups_;
};

// Which attribute groups are currently "active" for store/recall/encoder
// filtering. Empty set + allActive=false means nothing passes.
struct GroupActivation {
    std::set<std::string> active;   // group names, case-insensitive match
    bool allActive = true;
    void activateOnly(const std::string& group);
    void toggle(const std::string& group);
    void setAll(bool on) { allActive = on; if (on) active.clear(); }
    [[nodiscard]] bool isActive(const std::string& group) const;
    bool operator==(const GroupActivation&) const = default;
};
// Keep only values whose attribute belongs to an active group. Attributes
// in no group pass only when allActive (they are unclassified, not hidden).
ValueMap filterByGroups(const ValueMap& in, const AttributeGroupRegistry& reg,
                        const GroupActivation& activation);
std::set<std::string> activeAttributes(const AttributeGroupRegistry& reg,
                                       const GroupActivation& activation);

// ------------------------------------------------------------- encoder banks
enum class EncoderPush { None, ResetDefault, ToggleMinMax, ToggleHalf };
std::string encoderPushName(EncoderPush p);
std::optional<EncoderPush> encoderPushFromName(const std::string& name);
enum class EncoderSensitivity { Fine, Normal, Coarse };
double sensitivityMultiplier(EncoderSensitivity s);   // 0.1 / 1 / 4

struct EncoderSlot {
    std::string attribute;          // normalised; "" = unassigned slot
    std::string label;              // display label; defaults to attribute
    std::string group;              // owning attribute group (may be "")
    double step = 0.01;             // value change per detent (normal sens.)
    double fineDivisor = 10.0;      // fine turns divide the step by this
    double acceleration = 0.15;     // extra gain per extra detent in a turn
    double minValue = 0.0, maxValue = 1.0;  // slot range (within 0..1)
    double defaultValue = 0.0;      // push-reset target (pan/tilt: 0.5)
    bool bipolar = false;           // centre is neutral (readout pivots 0.5)
    bool wrap = false;              // rotating: wraps in range, never clamps
    bool invert = false;            // turn direction flipped for this slot
    EncoderPush push = EncoderPush::ResetDefault;
    bool operator==(const EncoderSlot&) const = default;
    [[nodiscard]] bool assigned() const { return !attribute.empty(); }
    [[nodiscard]] std::string displayLabel() const {
        return label.empty() ? attribute : label;
    }
};
// Sensible slot defaults for a known attribute (pan/tilt bipolar+0.5, ...).
EncoderSlot makeSlotFor(const std::string& attribute, const std::string& group = "");
// Pure turn maths: signed delta for `detents` clicks. Acceleration grows
// with |detents| so fast spins travel further; fine divides by fineDivisor.
double encoderDelta(const EncoderSlot& slot, int detents, bool fine,
                    EncoderSensitivity sensitivity = EncoderSensitivity::Normal);
// Apply a delta to one value honouring slot range/wrap/invert. NaN -> default.
double applySlotDelta(const EncoderSlot& slot, double current, double delta);
std::string formatSlotValue(const EncoderSlot& slot, double value);  // "75%" / "+25%"

struct EncoderBank {
    int id = 0;
    std::string name;
    std::string group;                       // attribute group it pages
    std::vector<EncoderSlot> slots;
    bool operator==(const EncoderBank&) const = default;
};

class EncoderBanks {
public:
    explicit EncoderBanks(std::size_t encodersPerPage = 4);
    void setEncodersPerPage(std::size_t n);  // >=1; page re-clamped
    [[nodiscard]] std::size_t encodersPerPage() const { return perPage_; }

    bool addBank(EncoderBank bank, bool replace = false);
    bool removeBank(int id);
    [[nodiscard]] const EncoderBank* findBank(int id) const;
    [[nodiscard]] const EncoderBank* findBankByName(const std::string& name) const;
    [[nodiscard]] std::vector<EncoderBank> list() const;      // by id
    [[nodiscard]] std::size_t bankCount() const { return banks_.size(); }
    void clear();

    // One bank per attribute group, chunked to encodersPerPage slots
    // ("Color", "Color 2", ...). Replaces all existing banks.
    void buildFromGroups(const AttributeGroupRegistry& reg);

    // Active bank / page navigation (wrap-around for bank stepping).
    [[nodiscard]] std::optional<int> activeBankId() const;
    [[nodiscard]] const EncoderBank* activeBank() const;
    bool selectBank(int id);
    bool selectBankByName(const std::string& name);
    bool selectGroup(const std::string& group);   // first bank of a group
    bool nextBank(bool wrap = true);
    bool previousBank(bool wrap = true);
    [[nodiscard]] std::size_t page() const { return page_; }
    [[nodiscard]] std::size_t pageCount() const;  // pages in active bank
    bool setPage(std::size_t page);
    bool nextPage(bool wrap = true);
    bool previousPage(bool wrap = true);
    // Slots visible on the active page (pointers into the bank; may be
    // fewer than encodersPerPage on the last page).
    [[nodiscard]] std::vector<const EncoderSlot*> pageSlots() const;
    [[nodiscard]] const EncoderSlot* slotAt(std::size_t indexOnPage) const;
    [[nodiscard]] const EncoderSlot* slotAbsolute(int bankId, std::size_t slot) const;

    // Assignment editing. Assigning an attribute already present in the
    // same bank fails unless swapWithExisting (the two slots trade places).
    bool assign(int bankId, std::size_t slot, EncoderSlot assignment,
                bool swapWithExisting = false);
    bool clearSlot(int bankId, std::size_t slot);
    bool swapSlots(int bankId, std::size_t a, std::size_t b);
    bool appendSlot(int bankId, EncoderSlot slot);
    [[nodiscard]] std::vector<std::string> validate() const;  // problems, ""=ok list

    [[nodiscard]] const std::vector<EncoderBank>& banks() const { return banks_; }
    void setBanks(std::vector<EncoderBank> banks);
private:
    std::vector<EncoderBank> banks_;
    std::size_t perPage_ = 4;
    std::optional<int> activeId_;
    std::size_t page_ = 0;
    EncoderBank* findBankMut(int id);
    void clampPage();
};

// Readout for an encoder ring/label over the current selection.
struct EncoderReadout {
    bool assigned = false;
    std::size_t fixtures = 0;      // selected fixtures considered
    std::size_t parked = 0;        // of those, parked for this attribute
    double min = 0.0, max = 0.0, mean = 0.0;
    bool uniform = true;           // all selected share one value
    std::string label, text;       // e.g. "pan", "+25%" or "10..90%"
};
EncoderReadout encoderReadout(const prog2::ProgrammerDesk& desk,
                              const EncoderSlot& slot);

// Turn/push an encoder against the desk's active programmer (blind-aware,
// park-aware, offsets between fixtures preserved, one undo step).
EditReport turnEncoder(prog2::ProgrammerDesk& desk, const EncoderSlot& slot,
                       int detents, bool fine = false,
                       EncoderSensitivity sensitivity = EncoderSensitivity::Normal);
EditReport pushEncoder(prog2::ProgrammerDesk& desk, const EncoderSlot& slot);

// -------------------------------------------------------------- preset pools
enum class PresetScope {
    Selective,  // values stored per fixture; recall hits stored fixtures
    Global      // one value set; recall applies to the whole selection
};
std::string presetScopeName(PresetScope s);
std::optional<PresetScope> presetScopeFromName(const std::string& name);

struct Preset {
    int id = 0;                       // slot number inside its pool
    std::string name;
    std::string group;                // attribute group / pool type
    PresetScope scope = PresetScope::Selective;
    ValueMap values;                  // selective: per fixture; global: key 0
    double fade = 0.0, delay = 0.0;   // timing stored with the preset
    std::string tag;
    bool locked = false;              // locked presets refuse store/remove
    [[nodiscard]] std::size_t valueCount() const;
    [[nodiscard]] std::vector<FixtureId> fixtures() const;  // selective only
    bool operator==(const Preset&) const = default;
};

struct PresetStoreOptions {
    StoreMode mode = StoreMode::Overwrite;
    PresetScope scope = PresetScope::Selective;
    bool selectedOnly = true;         // store only selected fixtures
    bool activeOnly = true;           // store only active programmer values
    bool averageForGlobal = false;    // global collapse: average vs first
    std::string name;                 // empty keeps existing / auto-names
    std::string tag;
    bool storeTiming = true;          // take fade/delay from first entry
};
struct PresetRecallOptions {
    bool selectionOnly = true;        // selective: intersect with selection
    bool replaceGroup = false;        // deactivate other group attrs first
    bool usePresetTiming = true;
    std::optional<double> fadeOverride, delayOverride;
};
struct PresetRecallReport {
    bool ok = false;
    std::string message;
    std::size_t applied = 0;
    std::size_t skippedParked = 0;
    std::size_t skippedNotSelected = 0;
    std::size_t fixturesTouched = 0;
    bool blind = false;
};

// One pool per attribute group ("Color" pool holds colour presets, ...).
// The "All" pool accepts every attribute.
class PresetPools {
public:
    explicit PresetPools(std::size_t capacityPerPool = 1000);
    [[nodiscard]] std::size_t capacity() const { return capacity_; }

    // Store from the desk's active programmer (blind buffer while blind,
    // so a blind look can be stored without committing it). Values are
    // filtered to the pool's group unless the pool is "All".
    StoreReport store(const std::string& pool, int id,
                      const prog2::ProgrammerDesk& desk,
                      const AttributeGroupRegistry& reg,
                      const PresetStoreOptions& options = {});
    // Store raw values (import/AI intent path); same filtering/locking.
    StoreReport storeValues(const std::string& pool, Preset preset,
                            const AttributeGroupRegistry& reg,
                            StoreMode mode = StoreMode::Overwrite);
    // Recall into the desk's active programmer (blind-aware, park-aware,
    // one undo step). Global presets need a non-empty selection.
    PresetRecallReport recall(const std::string& pool, int id,
                              prog2::ProgrammerDesk& desk,
                              const AttributeGroupRegistry& reg,
                              const PresetRecallOptions& options = {}) const;
    // Preview values of a recall blended t=0..1 from current programmer
    // values (fade preview; mutates nothing).
    [[nodiscard]] ValueMap previewRecall(const std::string& pool, int id,
                                         const prog2::ProgrammerDesk& desk,
                                         double t) const;

    [[nodiscard]] const Preset* find(const std::string& pool, int id) const;
    [[nodiscard]] const Preset* findByName(const std::string& pool,
                                           const std::string& name) const;
    [[nodiscard]] std::vector<Preset> list(const std::string& pool) const;
    [[nodiscard]] std::vector<std::string> poolNames() const;
    [[nodiscard]] std::vector<Preset> search(const std::string& needle) const;
    [[nodiscard]] std::size_t size(const std::string& pool) const;
    [[nodiscard]] std::size_t totalSize() const;
    [[nodiscard]] std::optional<int> nextFreeSlot(const std::string& pool,
                                                  int from = 1) const;
    bool remove(const std::string& pool, int id);       // locked refuses
    bool rename(const std::string& pool, int id, std::string name);
    bool setLocked(const std::string& pool, int id, bool locked);
    // Move/copy within or across pools; destination must be free (or
    // overwrite=true and unlocked). Copy keeps values, new id/pool.
    bool movePreset(const std::string& fromPool, int fromId,
                    const std::string& toPool, int toId, bool overwrite = false);
    bool copyPreset(const std::string& fromPool, int fromId,
                    const std::string& toPool, int toId, bool overwrite = false);
    void clearPool(const std::string& pool);            // locked survive
    void clear();
    [[nodiscard]] const std::map<std::string, std::map<int, Preset>>& pools() const {
        return pools_;
    }
    void setPools(std::map<std::string, std::map<int, Preset>> p) { pools_ = std::move(p); }
private:
    std::map<std::string, std::map<int, Preset>> pools_;  // pool name -> id
    std::size_t capacity_ = 1000;
    static std::string poolKey(const std::string& pool);  // normalised key
};

// Blend two value maps (b over a by t; keys only in a fade toward a).
ValueMap blendValues(const ValueMap& a, const ValueMap& b, double t);

// ------------------------------------------------------------- blind workspace
struct BlindDiffEntry {
    FixtureId fixture = 0;
    std::string attribute;
    std::optional<double> live;    // nullopt = absent on that side
    std::optional<double> blind;
    enum class Kind { Added, Changed, Removed } kind = Kind::Changed;
};
struct BlindDiff {
    std::vector<BlindDiffEntry> entries;
    [[nodiscard]] std::size_t added() const;
    [[nodiscard]] std::size_t changed() const;
    [[nodiscard]] std::size_t removed() const;
    [[nodiscard]] bool empty() const { return entries.empty(); }
};
// Diff live active values vs blind active values (empty when not blind).
BlindDiff blindDiff(const prog2::ProgrammerDesk& desk);

struct BlindCommitFilter {
    std::set<std::string> groups;        // empty = all groups
    std::set<FixtureId> fixtures;        // empty = all fixtures
    bool changedOnly = true;             // skip values equal to live
    bool keepBlind = false;              // stay blind with the remainder
};
struct BlindCommitReport {
    bool ok = false;
    std::string message;
    std::size_t applied = 0;
    std::size_t skipped = 0;             // filtered out / unchanged
    bool stillBlind = false;
};
// Selective commit: apply only the filtered blind entries to live (one
// undo step). With keepBlind, committed entries leave the blind buffer
// and editing continues; otherwise blind mode ends (remainder discarded).
BlindCommitReport commitBlindSelective(prog2::ProgrammerDesk& desk,
                                       const AttributeGroupRegistry& reg,
                                       const BlindCommitFilter& filter = {});

// Named blind snapshots: park several candidate looks, compare, restore
// any of them into the blind buffer without touching live output.
class BlindWorkspace {
public:
    struct Snapshot {
        std::string name;
        prog2::ProgrammerState state;
        std::uint64_t revision = 0;      // capture order counter
    };
    // Capture the blind buffer (or live, when not blind) under a name.
    bool capture(const prog2::ProgrammerDesk& desk, std::string name,
                 bool replace = false);
    // Enter blind (if needed) and load the snapshot into the blind buffer.
    bool restoreToBlind(prog2::ProgrammerDesk& desk, const std::string& name) const;
    bool remove(const std::string& name);
    [[nodiscard]] const Snapshot* find(const std::string& name) const;
    [[nodiscard]] std::vector<std::string> names() const;
    [[nodiscard]] std::size_t size() const { return snapshots_.size(); }
    void clear() { snapshots_.clear(); }
    // Diff two snapshots' active values (a = "live" side, b = "blind").
    [[nodiscard]] BlindDiff diffSnapshots(const std::string& a,
                                          const std::string& b) const;
    [[nodiscard]] const std::map<std::string, Snapshot>& snapshots() const {
        return snapshots_;
    }
    void setSnapshots(std::map<std::string, Snapshot> s) {
        snapshots_ = std::move(s);
        counter_ = snapshots_.size();
    }
private:
    std::map<std::string, Snapshot> snapshots_;
    std::uint64_t counter_ = 0;
};

// ------------------------------------------------------------ highlight/solo
enum class HighlightMode { Highlight, Solo, Lowlight };
std::string highlightModeName(HighlightMode m);

struct HighlightSessionConfig {
    HighlightMode mode = HighlightMode::Highlight;
    // Values forced onto the highlighted fixture (open white, centred).
    std::map<std::string, double> values{{"dimmer", 1.0}, {"red", 1.0},
                                         {"green", 1.0}, {"blue", 1.0},
                                         {"pan", 0.5}, {"tilt", 0.5}};
    double lowlight = 0.0;      // dimmer for suppressed fixtures
    bool wrap = true;
    bool pingPong = false;      // auto-advance bounces at the ends
    double autoInterval = 0.0;  // seconds; 0 = manual stepping only
};

// Stepping highlight over the selection order. Pure overlay: applyTo()
// never mutates the programmer, so leaving highlight restores output.
class HighlightSession {
public:
    HighlightSessionConfig config;
    void enable(const Selection& selection);
    void disable() { enabled_ = false; current_.reset(); elapsed_ = 0.0; }
    [[nodiscard]] bool enabled() const { return enabled_; }
    [[nodiscard]] std::optional<FixtureId> current() const { return current_; }
    bool setCurrent(FixtureId id);
    std::optional<FixtureId> next(const Selection& selection, int steps = 1);
    std::optional<FixtureId> previous(const Selection& selection, int steps = 1);
    std::optional<FixtureId> first(const Selection& selection);
    std::optional<FixtureId> last(const Selection& selection);
    // Reconcile after the selection changed: keep current if still
    // selected, else move to the fixture now at the old index (clamped).
    void syncSelection(const Selection& selection);
    // Auto-advance clock: returns true when the current fixture changed.
    bool tick(const Selection& selection, double dtSeconds);
    // Overlay on a resolved map. Solo suppresses every non-current
    // fixture present in the map; Highlight/Lowlight only the selection.
    void applyTo(ResolvedMap& dst, const Selection& selection) const;
private:
    bool enabled_ = false;
    std::optional<FixtureId> current_;
    std::size_t lastIndex_ = 0;
    int direction_ = 1;
    double elapsed_ = 0.0;
    std::optional<FixtureId> step(const Selection& selection, int steps);
};

// Independent solo set: soloed fixtures keep their output, every other
// fixture in the resolved map is forced to the lowlight dimmer level.
class SoloState {
public:
    double lowlight = 0.0;
    void set(std::vector<FixtureId> ids);
    void add(const std::vector<FixtureId>& ids);
    void toggle(FixtureId id);
    void remove(const std::vector<FixtureId>& ids);
    void clear() { ids_.clear(); }
    [[nodiscard]] bool active() const { return !ids_.empty(); }
    [[nodiscard]] bool contains(FixtureId id) const { return ids_.count(id) > 0; }
    [[nodiscard]] std::vector<FixtureId> ids() const;
    void applyTo(ResolvedMap& dst) const;
    bool operator==(const SoloState&) const = default;
private:
    std::set<FixtureId> ids_;
};

// ----------------------------------------------------------------- fan/align
enum class FanMode {
    Linear,        // from -> to across the selection
    Mirror,        // from at ends, to at centre
    CenterOut,     // from at centre, to at ends
    Sine,          // smooth ease in/out along the run
    Exponential,   // curve exponent shapes the ramp
    Steps,         // quantised into `steps` discrete levels
    Blocks,        // groups of `blockSize` share one value
    Wings,         // symmetric pairs from both ends share values
    Random         // deterministic seeded scatter between from..to
};
std::string fanModeName(FanMode m);
std::optional<FanMode> fanModeFromName(const std::string& name);

struct FanSpec {
    double from = 0.0, to = 1.0;
    FanMode mode = FanMode::Linear;
    double exponent = 2.0;        // Exponential shaping (>0)
    std::size_t steps = 4;        // Steps levels (>=2)
    std::size_t blockSize = 2;    // Blocks group size (>=1)
    bool reverse = false;
    std::uint32_t seed = 1;       // Random determinism
};
// Pure fan maths for n fixtures in selection order. n==0 -> {}, n==1 -> {from}
// (Mirror/CenterOut single fixture gets `to`, the centre value).
std::vector<double> fanValues(std::size_t n, const FanSpec& spec);
// Fan around a centre value with a total width: centre-width/2 .. +width/2.
FanSpec fanAround(double centre, double width, FanMode mode = FanMode::Linear);

enum class AlignMode3 { First, Last, Average, Median, Min, Max, MostCommon };
std::string alignModeName(AlignMode3 m);
// Pure align target for a value list; nullopt when empty.
std::optional<double> alignTarget(const std::vector<double>& values, AlignMode3 mode);

// Desk edits (blind-aware, park-aware, one undo step each).
EditReport fanAttribute(prog2::ProgrammerDesk& desk, const std::string& attr,
                        const FanSpec& spec);
EditReport fanTiming(prog2::ProgrammerDesk& desk, const std::string& attr,
                     const FanSpec& fadeSpec, const FanSpec& delaySpec);
// Pan/tilt arc across the selection (angles in degrees, radius in 0..1
// value space around the centre; result clamped to 0..1).
EditReport fanArc(prog2::ProgrammerDesk& desk, double centrePan, double centreTilt,
                  double radius, double startDeg, double endDeg);
EditReport alignAttribute(prog2::ProgrammerDesk& desk, const std::string& attr,
                          AlignMode3 mode);
// Align to an explicit reference fixture's value / literal value.
EditReport alignToFixture(prog2::ProgrammerDesk& desk, const std::string& attr,
                          FixtureId reference);
EditReport alignToValue(prog2::ProgrammerDesk& desk, const std::string& attr,
                        double value);
// Align every attribute of a group (each to its own align target).
EditReport alignGroup(prog2::ProgrammerDesk& desk, const AttributeGroupRegistry& reg,
                      const std::string& group, AlignMode3 mode);
// Redistribute the selection's existing values for an attribute.
enum class Redistribute { Ascending, Descending, Reverse, RotateLeft, RotateRight, Mirror };
EditReport redistribute(prog2::ProgrammerDesk& desk, const std::string& attr,
                        Redistribute mode);

// -------------------------------------------------------------------- facade
// Owns the prog2 desk plus all prog3 state. Persistence is one JSON
// document (desk state nested via prog2's own shape); malformed input
// mutates nothing.
class Prog3Desk {
public:
    prog2::ProgrammerDesk desk;
    AttributeGroupRegistry groups = AttributeGroupRegistry::makeDefault();
    GroupActivation activation;
    EncoderBanks encoders;
    PresetPools presets;
    BlindWorkspace blindWorkspace;
    HighlightSession highlight;
    SoloState solo;
    EncoderSensitivity sensitivity = EncoderSensitivity::Normal;

    Prog3Desk();   // builds encoder banks from the default groups

    // Encoders on the active page.
    EditReport turnEncoderAt(std::size_t indexOnPage, int detents, bool fine = false);
    EditReport pushEncoderAt(std::size_t indexOnPage);
    [[nodiscard]] std::vector<EncoderReadout> pageReadouts() const;
    // Rebuild banks after group edits (keeps active group when possible).
    void rebuildEncoders();

    // Presets (pool defaults to the group name; "All" for everything).
    StoreReport storePreset(const std::string& pool, int id,
                            const PresetStoreOptions& options = {});
    PresetRecallReport recallPreset(const std::string& pool, int id,
                                    const PresetRecallOptions& options = {});

    // Fan/align shortcuts.
    EditReport fan(const std::string& attr, const FanSpec& spec) {
        return fanAttribute(desk, attr, spec);
    }
    EditReport align(const std::string& attr, AlignMode3 mode) {
        return alignAttribute(desk, attr, mode);
    }

    // Full output: desk resolution + solo + highlight, park re-applied last.
    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const;
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog2::flatten(resolve(base, previewBlind));
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
};

} // namespace lumen::prog3
