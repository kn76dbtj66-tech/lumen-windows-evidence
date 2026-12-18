#pragma once
// LUMEN prog6 — console programmer depth layer (depth 6).
//
// Five axes, deepened on top of prog5 (worlds / transforms / knockout /
// morph / branching history), prog4 (preset pools / groups / grid),
// prog3 (encoders / presets / blind / fan-align) and prog2 (programmer
// desk / layers / park / highlight):
//
//  1. Cue sheet with tracking: decimal-numbered cues stored from the
//     programmer as tracking deltas, cue-only or block cues, explicit
//     releases, tracked-state folding, per-cue diff, delete-impact
//     analysis, renumber/insert/copy, follow timing, a GO schedule and
//     a fade sample over time. This is the programmer -> playback
//     bridge; it is a model only, nothing plays to hardware.
//  2. Show-wide fixture/attribute remap: one plan (fixture id map +
//     attribute rename map) validated, dry-run counted per container
//     and applied atomically across the whole prog5 desk (live
//     programmer, park, groups, layers, presets, encoders, blind
//     snapshots, ext groups + catalogue, grid, worlds, stored
//     selections, history) plus this layer's cues / calibration /
//     looks. Collisions refuse unless merging is explicit. Refused
//     while blind (the blind buffer has no public mutable state).
//  3. Per-fixture calibration + home: output range / invert / gamma /
//     deadband per fixture+attribute applied as a resolution overlay
//     (parked parameters stay raw: park always wins, uncalibrated),
//     home values with sensible defaults, go-home desk edits.
//  4. Programmer audit: health checks over the whole desk (parked-
//     shadowed edits, inactive leftovers, touched/selected mismatch,
//     partial attribute coverage, blind divergence, world conflicts,
//     cue/calibration problems, ...) with severities, a health score
//     and explicit, opt-in safe fixes.
//  5. Look library: named full-programmer snapshots (selection +
//     entries incl. timing/inactive) with tags, capture/apply,
//     blending, similarity search and duplicate detection. Distinct
//     from presets (per-pool attribute subsets) and worlds (filtered
//     ownership): a look is the whole desk picture.
//
// Self-contained C++20, no AI, demo/virtual values only: nothing here
// transmits anywhere. Desk edits are blind-aware, park-aware and one
// undo step where they touch programmer values. The show-wide remap
// is deliberately NOT undoable (it rewrites every container at once;
// stale undo states would mix old and new ids).
#include "lumen/prog5/prog5.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog6 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::Selection;
using prog2::RecallMode;
using prog2::EditReport;
using prog4::BatchReport;

// ============================================================ cue sheet
// Cue numbers are decimal (1, 1.5, 2, ...), quantised to 0.001 so map
// keys are stable. A cue stores a DELTA (values + explicit releases)
// against the tracked state of the cues before it:
//   tracking : delta folds forward into every later cue;
//   cueOnly  : delta applies to this cue only; the next cue first
//              reverts the keys this cue touched to their prior
//              tracked values (or absence);
//   block    : the cue asserts a full state: tracked state is cleared
//              before its values apply (stops tracking through it).
enum class CueStoreMode { Tracking, CueOnly, Block };
std::string cueStoreModeName(CueStoreMode m);
std::optional<CueStoreMode> cueStoreModeFromName(const std::string& name);
// Quantise/validate a cue number: round to 0.001, valid 0.001..9999.999.
std::optional<double> sanitiseCueNumber(double number);

struct Cue {
    double number = 0.0;
    std::string label, notes, tag;
    ValueMap values;  // stored delta (full state for a block cue)
    // Keys explicitly released (removed from the tracked state) by
    // this cue. A key in both values and releases: the value wins.
    std::set<std::pair<FixtureId, std::string>> releases;
    double fade = 0.0, delay = 0.0;      // cue timing, seconds
    std::optional<double> follow;        // auto-GO next after N sec
    bool cueOnly = false;
    bool block = false;
    bool locked = false;                 // refuses remove/overwrite
    bool operator==(const Cue&) const = default;
    [[nodiscard]] std::size_t valueCount() const;
};

struct CueStoreOptions {
    CueStoreMode mode = CueStoreMode::Tracking;
    bool overwrite = false;      // replace an existing cue at number
    bool selectedOnly = false;   // capture only selected fixtures
    // Tracking/cue-only: store only what differs from the previous
    // tracked state (so editing an earlier cue propagates). Block
    // cues always store the full captured state.
    bool deltaOnly = true;
    std::string label, tag;
    double fade = 0.0, delay = 0.0;
    std::optional<double> follow;
};

struct CueScheduleEvent {
    double number = 0.0;
    double start = 0.0;      // GO time on the simulated clock
    double fadeEnd = 0.0;    // start + delay + fade
    bool automatic = false;  // started by previous cue's follow
};

class CueSheet {
public:
    // Add/replace a cue (sanitised). Locked cues refuse overwrite
    // unless force. Invalid number rejected.
    bool addCue(Cue cue, bool replace = false, bool force = false);
    bool removeCue(double number, bool force = false);
    bool renameCue(double number, std::string label);
    bool setLocked(double number, bool locked);
    bool setTiming(double number, double fade, double delay,
                   std::optional<double> follow);
    bool setMode(double number, CueStoreMode mode);
    [[nodiscard]] const Cue* find(double number) const;
    [[nodiscard]] const Cue* findByLabel(const std::string& label) const;
    [[nodiscard]] std::vector<Cue> list() const;  // number order
    [[nodiscard]] std::vector<Cue> search(const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return cues_.size(); }
    void clear() { cues_.clear(); }
    [[nodiscard]] std::optional<double> firstNumber() const;
    [[nodiscard]] std::optional<double> lastNumber() const;
    [[nodiscard]] std::optional<double> nextNumber(double after) const;
    [[nodiscard]] std::optional<double> previousNumber(double before) const;
    // Smallest free whole number >= from (1, 2, 3, ...).
    [[nodiscard]] double nextFreeNumber(double from = 1.0) const;
    // Midpoint between two existing adjacent cues, when the gap can
    // hold another 0.001 step; nullopt otherwise / unknown cue.
    [[nodiscard]] std::optional<double> insertNumberBetween(double a,
                                                            double b) const;
    // Move/copy a cue to a free number (locked source may copy, not
    // move; destination must be free unless overwrite+unlocked).
    bool moveCue(double from, double to, bool overwrite = false);
    bool copyCue(double from, double to, bool overwrite = false);
    // Renumber densely: first cue gets `start`, then +step each.
    // Returns old -> new (keys are the quantised numbers). Refuses
    // (empty map, no mutation) on invalid start/step or locked cues.
    std::map<double, double> renumberAll(double start = 1.0,
                                         double step = 1.0);
    // Merge values into an existing cue's delta (update), or remove
    // keys from its delta. Locked cues refuse.
    BatchReport updateCueValues(double number, const ValueMap& values);
    BatchReport removeCueValues(double number,
                                const std::set<std::pair<FixtureId,
                                                         std::string>>& keys);

    // Store the desk's active programmer (blind buffer while blind)
    // as a cue. Parked parameters are captured as programmed (park is
    // an output overlay, not part of the cue). An empty capture
    // (no values, or deltaOnly with nothing new) stores nothing.
    BatchReport storeFromDesk(const prog2::ProgrammerDesk& desk,
                              double number,
                              const CueStoreOptions& options = {});
    // Tracked state AT a cue (inclusive). Unknown number -> empty.
    [[nodiscard]] ValueMap trackedStateAt(double number) const;
    // Tracked state just BEFORE a cue (what it transitions from).
    [[nodiscard]] ValueMap trackedStateBefore(double number) const;
    // What this cue changes vs the previous tracked state.
    [[nodiscard]] prog5::StateDiff diffAt(double number) const;
    // Cue numbers whose tracked state would change if `number` were
    // deleted (including itself). Empty when unknown.
    [[nodiscard]] std::vector<double> deleteImpact(double number) const;
    // Write the tracked state into the desk's active programmer
    // (blind-aware, park-aware, one undo step). Replace clears the
    // programmer first; Merge overlays. selectFixtures also replaces
    // the selection with the tracked fixtures (ascending).
    EditReport applyToDesk(prog2::ProgrammerDesk& desk, double number,
                           bool merge = false,
                           bool selectFixtures = true) const;
    // GO schedule: first cue at t=0; each next cue starts at the
    // previous start + follow (automatic) or + manualGap (operator).
    [[nodiscard]] std::vector<CueScheduleEvent> schedule(
        double manualGap = 5.0) const;
    // Simulated output at time t under schedule(manualGap): the
    // latest started cue fades from the previous tracked state with
    // its delay/fade. Keys added by the cue fade in from 0, keys it
    // removes fade to 0 and vanish once complete; untouched keys
    // hold. Overlapping fades: only the latest transition is
    // modelled (documented simplification). Before the first GO: {}.
    [[nodiscard]] ValueMap sampleAt(double time,
                                    double manualGap = 5.0) const;
    // Structural problems: empty cues, empty block, cue-only last
    // cue (nothing to revert to), follow shorter than fade (overlap),
    // duplicate labels, releases shadowed by values. Empty = healthy
    // (an empty cue is reported, not an error to store).
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<double, Cue>& cues() const { return cues_; }
    void setCues(std::map<double, Cue> cues) { cues_ = std::move(cues); }
private:
    std::map<double, Cue> cues_;
    Cue* findMut(double number);
    // Fold cues with number < limit (inclusive when `inclusive`).
    [[nodiscard]] ValueMap fold(double limit, bool inclusive) const;
};

// ================================================= calibration + home
struct AttrCalibration {
    double minOut = 0.0, maxOut = 1.0;  // output range for input 0..1
    bool invert = false;
    double gamma = 1.0;                 // > 0, applied before range
    double deadband = 0.0;              // inputs <= deadband read 0,
                                        // >= 1-deadband read 1
    bool hasHome = false;
    double home = 0.0;                  // programmer-space home value
    bool operator==(const AttrCalibration&) const = default;
};
// Pure calibration maths. NaN input reads 0; result clamped 0..1.
double applyCalibrationValue(double value, const AttrCalibration& cal);
// Sensible home defaults: pan/tilt-family 0.5, dimmer/colour/beam 0.
// nullopt for attributes with no sensible default (control/other).
std::optional<double> defaultHomeValue(const std::string& attribute);

struct FixtureProfile {
    FixtureId id = 0;
    std::string name;  // e.g. fixture type label
    std::map<std::string, AttrCalibration> attributes;
    bool operator==(const FixtureProfile&) const = default;
};

class CalibrationBook {
public:
    // Add/replace a profile (sanitised: attributes normalised,
    // ranges clamped, gamma > 0). Invalid fixture id rejected.
    bool add(FixtureProfile profile, bool replace = false);
    bool remove(FixtureId id);
    bool setCalibration(FixtureId id, const std::string& attr,
                        AttrCalibration cal);
    bool removeCalibration(FixtureId id, const std::string& attr);
    bool setHome(FixtureId id, const std::string& attr, double home);
    [[nodiscard]] const FixtureProfile* find(FixtureId id) const;
    [[nodiscard]] const AttrCalibration* calibration(FixtureId id,
                                                     const std::string& attr) const;
    [[nodiscard]] std::vector<FixtureProfile> list() const;  // by id
    [[nodiscard]] std::size_t size() const { return profiles_.size(); }
    void clear() { profiles_.clear(); }
    // Home value: profile home, else defaultHomeValue, else nullopt.
    [[nodiscard]] std::optional<double> homeValue(FixtureId id,
                                                  const std::string& attr) const;
    // Home values for fixtures: every attribute with a profile home,
    // plus (when attributes given) those attributes via defaults.
    [[nodiscard]] ValueMap homeValues(
        const std::vector<FixtureId>& fixtures,
        const std::set<std::string>& attributes = {}) const;
    // Pure overlays. Parked keys (present in `park`) are left raw.
    [[nodiscard]] ValueMap applyToValues(const ValueMap& values,
                                         const ValueMap& park = {}) const;
    void applyToResolved(ResolvedMap& resolved,
                         const ValueMap& park = {}) const;
    // Problems: stuck range (min==max), inverted range, home whose
    // calibrated output sits at a range end, deadband >= 0.5.
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] const std::map<FixtureId, FixtureProfile>& profiles() const {
        return profiles_;
    }
    void setProfiles(std::map<FixtureId, FixtureProfile> p) {
        profiles_ = std::move(p);
    }
private:
    std::map<FixtureId, FixtureProfile> profiles_;
};

// Go home: write home values into the active programmer for the
// given fixtures (empty = selection) and attributes (empty = every
// attribute with a profile home, plus defaults for attributes the
// fixture already holds). Blind-aware, park-aware, one undo step.
EditReport goHome(prog2::ProgrammerDesk& desk,
                  const CalibrationBook& book,
                  const std::vector<FixtureId>& fixtures = {},
                  const std::set<std::string>& attributes = {});

// ======================================================== look library
struct Look {
    int id = 0;
    std::string name;                 // unique, case-insensitive
    std::set<std::string> tags;       // normalised lower-case
    std::string color, notes;
    bool locked = false;
    prog2::ProgrammerState state;     // selection + entries (full)
    std::uint64_t revision = 0;
    bool operator==(const Look&) const = default;
    [[nodiscard]] std::size_t activeValueCount() const;
};

class LookBook {
public:
    bool add(Look look, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);  // locked guard
    bool rename(int id, std::string name);
    bool setLocked(int id, bool locked);
    bool addTag(int id, std::string tag);
    bool removeTag(int id, std::string tag);
    [[nodiscard]] const Look* find(int id) const;
    [[nodiscard]] const Look* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<Look> list() const;  // by id
    [[nodiscard]] std::vector<Look> search(const std::string& needle) const;
    [[nodiscard]] std::vector<Look> withAllTags(
        const std::set<std::string>& tags) const;
    [[nodiscard]] std::vector<Look> withAnyTag(
        const std::set<std::string>& tags) const;
    [[nodiscard]] std::set<std::string> allTags() const;
    [[nodiscard]] std::size_t size() const { return looks_.size(); }
    void clear() { looks_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    // Snapshot the desk's active programmer (blind-aware capture).
    BatchReport captureFrom(const prog2::ProgrammerDesk& desk, int id,
                            std::string name, bool replace = false);
    // Apply a look (blind-aware, park-aware, one undo step). Replace
    // swaps selection+entries; Merge overlays entries and unions the
    // selection. Parked parameters keep their programmer entries.
    BatchReport applyTo(prog2::ProgrammerDesk& desk, int id,
                        bool merge = false) const;
    // Blend two looks at t (0 = a, 1 = b) into a new look: entries
    // union, a key on one side only fades toward 0 and drops at the
    // far end; timing lerps; selection is the ordered union.
    BatchReport blend(int a, int b, double t, int newId, std::string name);
    [[nodiscard]] std::optional<prog5::StateDiff> diffLooks(int a, int b) const;
    // Similarity 0..1 over active values: 1 - mean |a-b| over the
    // union of keys (missing reads 0). Two empty looks score 1.
    [[nodiscard]] std::optional<double> similarity(int a, int b) const;
    // Nearest other looks, most similar first (ties by id).
    [[nodiscard]] std::vector<std::pair<int, double>> nearest(
        int id, std::size_t limit = 5) const;
    // Pairs with similarity >= 1-epsilon (near-duplicates).
    [[nodiscard]] std::vector<std::pair<int, int>> duplicates(
        double epsilon = 1e-9) const;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] const std::map<int, Look>& looks() const { return looks_; }
    void setLooks(std::map<int, Look> l) { looks_ = std::move(l); }
private:
    std::map<int, Look> looks_;
    Look* findMut(int id);
};
// Similarity of two value maps (see LookBook::similarity).
double valueSimilarity(const ValueMap& a, const ValueMap& b);

// ==================================================== show-wide remap
struct RemapPlan {
    std::map<FixtureId, FixtureId> fixtures;   // old id -> new id
    std::map<std::string, std::string> attributes;  // old -> new name
    // Collisions: a target that already holds data and is not itself
    // remapped away. Refused by default; with allowMerge the existing
    // unremapped target value wins and the remapped one is skipped
    // (counted), instead of silently overwriting.
    bool allowMerge = false;
    static RemapPlan swapFixtures(FixtureId a, FixtureId b);
    static RemapPlan shiftFixtures(const std::vector<FixtureId>& ids,
                                   int delta);
    static RemapPlan renameAttribute(std::string from, std::string to);
    [[nodiscard]] bool empty() const {
        return fixtures.empty() && attributes.empty();
    }
};

struct RemapReport {
    bool ok = false;
    std::string message;
    std::map<std::string, std::size_t> touched;  // container -> entries
    std::size_t collisions = 0;
    std::vector<std::string> problems;   // fatal: plan refused
    std::vector<std::string> warnings;   // non-fatal, left as-is
    [[nodiscard]] std::size_t totalTouched() const;
};

// Optional prog6 containers a remap should also rewrite.
struct RemapTargets {
    CueSheet* cues = nullptr;
    CalibrationBook* calibration = nullptr;
    LookBook* looks = nullptr;
};
// Validate + dry-run count without mutating. Problems include
// invalid ids/names, identity-only plans, collisions (unless
// allowMerge), smart groups whose id-range rules cannot be rewritten
// (warning recorded, group left as-is), and a blind desk.
RemapReport planRemap(const prog5::Prog5Desk& desk, const RemapPlan& plan,
                      const RemapTargets& targets = {});
// Apply atomically: everything is rewritten on copies and committed
// only when the plan validates. NOT undoable (see header note).
RemapReport applyRemap(prog5::Prog5Desk& desk, const RemapPlan& plan,
                       RemapTargets targets = {});

// ============================================================== audit
enum class AuditSeverity { Info, Warning, Error };
std::string auditSeverityName(AuditSeverity s);

struct AuditIssue {
    AuditSeverity severity = AuditSeverity::Info;
    std::string code;       // stable machine code, e.g. "parked-shadowed"
    std::string message;
    FixtureId fixture = 0;  // 0 = not fixture-specific
    std::string attribute;
};

struct AuditOptions {
    std::vector<FixtureId> universe;  // empty = derive from desk data
    double longTimingSeconds = 60.0;  // fade/delay above = warning
    bool checkCues = true;
    bool checkCalibration = true;
    bool checkLooks = true;
};

struct AuditReport {
    std::vector<AuditIssue> issues;
    std::map<std::string, std::size_t> countsByCode;
    std::size_t selected = 0, touched = 0;
    std::size_t activeValues = 0, inactiveValues = 0;
    std::size_t parkedShadowed = 0, blindDivergent = 0;
    double healthScore = 100.0;  // 100 - 10E - 3W - 0.5I, clamped
    [[nodiscard]] std::size_t errors() const;
    [[nodiscard]] std::size_t warnings() const;
    [[nodiscard]] bool hasCode(const std::string& code) const;
};

// Audit the whole desk (+ prog6 containers when supplied).
AuditReport auditDesk(const prog5::Prog5Desk& desk,
                      const CueSheet* cues = nullptr,
                      const CalibrationBook* calibration = nullptr,
                      const LookBook* looks = nullptr,
                      const AuditOptions& options = {});
// Opt-in safe fixes by issue code. Supported: "inactive-entries"
// (drop inactive programmer entries), "touched-not-selected" (add
// touched fixtures to the selection), "parked-shadowed" (drop the
// shadowed programmer entries so park is the only truth),
// "long-timing" (clamp fade/delay to the threshold). Unknown codes
// are counted as skipped. One undo step for programmer changes.
BatchReport applyAuditFixes(prog5::Prog5Desk& desk,
                            const std::set<std::string>& codes,
                            double longTimingSeconds = 60.0);

// ---------------------------------------------------------------- facade
// Owns the prog5 desk plus cue sheet, calibration and looks.
// Resolution: prog5 (prog4 -> group masters -> park) then calibration
// overlay skipping parked keys, so park always wins raw.
class Prog6Desk {
public:
    prog5::Prog5Desk prog5;
    CueSheet cues;
    CalibrationBook calibration;
    LookBook looks;

    Prog6Desk() = default;

    BatchReport storeCue(double number, const CueStoreOptions& options = {});
    EditReport applyCue(double number, bool merge = false);
    BatchReport captureLook(int id, std::string name, bool replace = false);
    BatchReport applyLook(int id, bool merge = false);
    EditReport goHome(const std::vector<FixtureId>& fixtures = {},
                      const std::set<std::string>& attributes = {});
    RemapReport remap(const RemapPlan& plan);
    [[nodiscard]] AuditReport audit(const AuditOptions& options = {}) const;
    BatchReport fixAudit(const std::set<std::string>& codes);

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const;
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog2::flatten(resolve(base, previewBlind));
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
};

} // namespace lumen::prog6
