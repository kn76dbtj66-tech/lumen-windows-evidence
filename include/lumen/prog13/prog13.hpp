#pragma once
// LUMEN prog13 — console programmer depth layer (depth 13).
//
// Five axes, deepened on top of prog12 (selection expressions /
// value shaping / timing distribution / statistics / fixture tags),
// prog11 (home values / operator value entry / snapshots+diff /
// clone-move-swap-shift / query), prog10 (channel functions /
// HTP-LTP merge / recents / timing palettes / operator profiles),
// prog9 (clipboard / filters / fixture sheet / preset links /
// locks), prog8 (chasers / dependencies / reference index / fade
// planner / generative tools), prog7 (timecode / macros /
// interlocks / recorder / merge), prog6 (cue sheet / remap /
// calibration / audit / looks), prog5 (worlds / transforms /
// knockout / morph / history), prog4 (preset pools / groups /
// selection grid), prog3 (encoder banks / presets / blind /
// fan-align) and prog2 (programmer desk / park / highlight):
//
//  1. Relative offset layer: signed per-fixture/attribute offsets
//     (-1..1) under a master scale, previewed over a value map,
//     captured as the difference of two maps, and baked into the
//     programmer through the normal guarded/shaped write path (so
//     park, locks, profiles, shaping and the prog7 interlocks all
//     still apply). It is not a transform (prog5 rewrites values in
//     place) and not a merge mode (prog10 arbitrates writers): it
//     is a stored delta the operator can nudge, invert and clear.
//  2. Cue parts: named parts with their own fade/delay, programmer
//     keys assigned to a part, part timing applied to the assigned
//     entries in one guarded undo step. (Timing palettes in prog10
//     are reusable timing values; a part is an assignment of keys
//     to a timing identity, like cue parts on a console.)
//  3. Fixture aliases: operator names for fixtures ("front-left"),
//     many aliases per fixture, each alias unique, resolved exactly
//     or by search, auto-numbered over a selection and typed as a
//     list to build a selection. Unlike prog12 tags (many-to-many
//     labels) an alias names exactly one fixture; unlike prog4
//     groups it is not a stored selection.
//  4. Programmer checks: user-defined, report-only assertions over
//     the programmer — value ceilings/floors, presence/absence,
//     all-equal, monotonic along an order, sum budgets — with
//     severities. Distinct from prog6 audit (fixed health checks),
//     prog12 shaping (maps values) and prog7 interlocks (clamp
//     resolution): a check only reports, it never edits.
//  5. Mirror pairs: persistent fixture pairings for symmetric
//     rigs, with per-attribute inversion rules (pan inverts by
//     default convention, opt-in per book), copy either way or
//     average, auto-pairing a selection outside-in or adjacently.
//     Distinct from prog5 mirror-along-selection (a one-shot value
//     permutation): pairs persist and know which attributes flip.
//
// Self-contained C++20, no AI, demo/virtual values only: nothing
// here transmits anywhere. Desk edits are blind-aware, park-aware,
// lock-aware, profile-aware and one undo step where they touch
// programmer values. Resolution delegates to prog12 unchanged (the
// prog7 safety interlocks still run last); the relative layer is
// preview/bake only and never bypasses resolution.
#include "lumen/prog12/prog12.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog13 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog12's report (shaping
// count included) plus keys this layer itself could not use.
struct EditReport13 {
    std::size_t applied = 0;
    std::size_t skippedParked = 0;
    std::size_t skippedLocked = 0;
    std::size_t skippedDenied = 0;  // active operator profile refused
    std::size_t skippedOther = 0;   // no entry / invalid input / ...
    std::size_t removed = 0;
    std::size_t shaped = 0;  // values moved by a prog12 shaping rule
    bool blind = false;
    [[nodiscard]] std::size_t skipped() const {
        return skippedParked + skippedLocked + skippedDenied + skippedOther;
    }
};

// ===================================================== relative layer
// One stored delta. Offset is signed, -1..1; the effective delta is
// offset * book masterScale. A zero offset is not stored (setting
// zero clears the key), so the book only ever holds real deltas.
struct RelativeOffset {
    FixtureId fixture = 0;
    std::string attribute;  // normalised
    double offset = 0.0;    // -1..1, non-zero when stored
    bool operator==(const RelativeOffset&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

struct RelativeReport {
    ValueMap values;
    std::size_t applied = 0;   // offsets that moved a value
    std::size_t clamped = 0;   // results the 0..1 clamp actually cut
    std::size_t created = 0;   // keys created (createMissing only)
    std::size_t missing = 0;   // offsets with no base key, skipped
};

class RelativeBook {
public:
    bool enabled = true;
    double masterScale = 1.0;  // 0..2, multiplies every offset

    // Set/replace one offset (clamped to -1..1; zero removes it).
    // False for an invalid fixture/attribute or a non-finite offset.
    bool set(FixtureId fixture, const std::string& attribute,
             double offset);
    // Add `delta` to the stored offset (starting from 0), clamped.
    bool nudge(FixtureId fixture, const std::string& attribute,
               double delta);
    bool remove(FixtureId fixture, const std::string& attribute);
    std::size_t clearFixture(FixtureId fixture);
    std::size_t clearAttribute(const std::string& attribute);
    void clear() { offsets_.clear(); }
    void invert();                     // every offset flips sign
    std::size_t scaleAll(double factor);  // clamped; zeros drop out
    bool setMasterScale(double scale);    // finite, clamped 0..2

    [[nodiscard]] double offsetFor(FixtureId fixture,
                                   const std::string& attribute) const;
    // Effective delta (offset * masterScale); 0 when disabled.
    [[nodiscard]] double deltaFor(FixtureId fixture,
                                  const std::string& attribute) const;
    [[nodiscard]] std::vector<RelativeOffset> list() const;
    [[nodiscard]] std::vector<RelativeOffset> search(
        const std::string& needle) const;
    [[nodiscard]] std::set<FixtureId> fixtures() const;
    [[nodiscard]] std::size_t size() const { return offsets_.size(); }
    [[nodiscard]] std::vector<std::string> validate() const;

    // Pure preview: base values plus effective deltas, clamped
    // 0..1. Keys with an offset but no base value are skipped
    // (counted missing) unless createMissing, when they start
    // from 0. A disabled book returns the base untouched.
    [[nodiscard]] RelativeReport applyTo(const ValueMap& base,
                                         bool createMissing = false) const;
    // Capture offsets as target - base for every key in target
    // (a key missing from base reads as 0). Deltas within epsilon
    // clear instead of storing. Returns offsets stored.
    std::size_t captureFrom(const ValueMap& base, const ValueMap& target,
                            double epsilon = 1e-9);

    [[nodiscard]] const std::map<std::pair<FixtureId, std::string>, double>&
    all() const {
        return offsets_;
    }
    void setAll(std::map<std::pair<FixtureId, std::string>, double> all);
private:
    std::map<std::pair<FixtureId, std::string>, double> offsets_;
};

// =========================================================== cue parts
struct CuePart {
    int id = 0;             // > 0
    std::string name;       // unique, case-insensitive
    double fade = 0.0;      // seconds, 0..3600
    double delay = 0.0;     // seconds, 0..3600
    bool locked = false;
    std::string notes;
    bool operator==(const CuePart&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

struct PartSummary {
    int partId = 0;
    std::size_t keys = 0;      // assigned fixture/attribute keys
    std::size_t fixtures = 0;  // distinct fixtures among them
    std::map<std::string, std::size_t> perAttribute;
};

class PartBook {
public:
    bool add(CuePart part, bool replace = false, bool force = false);
    // Removing a part drops its assignments, or moves them to
    // `reassignTo` when that part exists. Locked parts need force.
    bool remove(int id, bool force = false, int reassignTo = 0);
    bool rename(int id, std::string name);
    bool setLocked(int id, bool locked);
    bool setTiming(int id, double fade, double delay);
    bool duplicate(int id, int newId, std::string name);
    [[nodiscard]] const CuePart* find(int id) const;
    [[nodiscard]] const CuePart* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<CuePart> list() const;  // by id
    [[nodiscard]] std::vector<CuePart> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return parts_.size(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    // Key assignments. Assigning to an unknown part, or with an
    // invalid fixture/attribute, is refused; re-assigning a key
    // moves it (a key lives in at most one part).
    bool assign(FixtureId fixture, const std::string& attribute,
                int partId);
    bool unassign(FixtureId fixture, const std::string& attribute);
    std::size_t clearFixture(FixtureId fixture);
    std::size_t clearPart(int partId);  // assignments dropped
    void clearAssignments() { assignments_.clear(); }
    void clear() {
        parts_.clear();
        assignments_.clear();
    }
    [[nodiscard]] std::optional<int> partOf(
        FixtureId fixture, const std::string& attribute) const;
    [[nodiscard]] std::vector<std::pair<FixtureId, std::string>> keysOf(
        int partId) const;  // sorted by fixture then attribute
    [[nodiscard]] std::vector<FixtureId> fixturesOf(int partId) const;
    [[nodiscard]] PartSummary summary(int partId) const;
    [[nodiscard]] std::size_t assignmentCount() const {
        return assignments_.size();
    }
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, CuePart>& parts() const {
        return parts_;
    }
    [[nodiscard]] const std::map<std::pair<FixtureId, std::string>, int>&
    assignments() const {
        return assignments_;
    }
    void setAll(std::map<int, CuePart> parts,
                std::map<std::pair<FixtureId, std::string>, int> assignments);
private:
    std::map<int, CuePart> parts_;
    std::map<std::pair<FixtureId, std::string>, int> assignments_;
    CuePart* findMut(int id);
};

// ====================================================== fixture aliases
// Alias names normalise to lowercase, trimmed, inner whitespace
// runs collapsed to '-': " Front  Left " -> "front-left". Valid
// aliases use [a-z0-9-_], are not purely numeric (that would clash
// with typed fixture numbers) and are not selection-expression
// keywords (all/odd/even/thru/through/step).
std::string normalizeAlias(const std::string& alias);
bool validAlias(const std::string& alias);  // after normalisation

struct AliasSelection {
    std::vector<FixtureId> fixtures;  // in typed order, duplicate-free
    std::vector<std::string> unknown;  // normalised, in typed order
};

class AliasBook {
public:
    // Add an alias for a fixture. An alias already naming another
    // fixture is refused unless replace (it then moves). Adding
    // the same alias for the same fixture is a no-op success.
    bool add(const std::string& alias, FixtureId fixture,
             bool replace = false);
    bool remove(const std::string& alias);
    bool rename(const std::string& from, const std::string& to);
    std::size_t clearFixture(FixtureId fixture);
    void clear() { byAlias_.clear(); }
    [[nodiscard]] std::optional<FixtureId> resolve(
        const std::string& alias) const;
    [[nodiscard]] std::vector<std::string> aliasesOf(
        FixtureId fixture) const;  // sorted
    [[nodiscard]] std::set<FixtureId> aliasedFixtures() const;
    [[nodiscard]] std::size_t size() const { return byAlias_.size(); }
    // Aliases containing the needle (normalised), sorted; an empty
    // needle lists every alias.
    [[nodiscard]] std::vector<std::string> search(
        const std::string& needle) const;
    // Auto-number aliases over fixtures in order: "<prefix>-<n>"
    // starting at `start`, skipping names already taken (the
    // counter keeps rising). Returns aliases added.
    std::size_t autoName(const std::vector<FixtureId>& fixtures,
                         const std::string& prefix, int start = 1);
    // Parse a typed list ("front-left, back-right + wash-1"):
    // separators are commas, '+' and whitespace. Unknown names
    // are reported, never guessed; fixtures keep typed order.
    [[nodiscard]] AliasSelection parseList(const std::string& text) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<std::string, FixtureId>& all() const {
        return byAlias_;
    }
    void setAll(std::map<std::string, FixtureId> all);
private:
    std::map<std::string, FixtureId> byAlias_;
};

// ==================================================== programmer checks
enum class CheckKind {
    MaxValue,        // every scoped value <= threshold
    MinValue,        // every scoped value >= threshold
    Present,         // every scoped fixture holds the attribute
    Absent,          // no scoped fixture holds the attribute
    AllEqual,        // scoped values equal within threshold (epsilon)
    MonotonicUp,     // values non-decreasing along the order
    MonotonicDown,   // values non-increasing along the order
    SumMax           // sum of scoped values <= threshold
};
std::string checkKindName(CheckKind k);
std::optional<CheckKind> checkKindFromName(const std::string& name);

enum class CheckSeverity { Info, Warning, Error };
std::string checkSeverityName(CheckSeverity s);
std::optional<CheckSeverity> checkSeverityFromName(const std::string& name);

struct ProgrammerCheck {
    int id = 0;              // > 0
    std::string name;        // unique, case-insensitive
    CheckKind kind = CheckKind::MaxValue;
    std::string attribute;   // normalised, required
    double threshold = 1.0;  // limit / epsilon, per kind
    // Scope: empty = every fixture in the evaluated entries (or the
    // universe supplied at evaluation, for presence checks).
    std::vector<FixtureId> fixtures;
    bool activeOnly = true;  // inactive entries do not count
    bool enabled = true;
    CheckSeverity severity = CheckSeverity::Warning;
    std::string notes;
    bool operator==(const ProgrammerCheck&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

struct CheckViolation {
    int checkId = 0;
    FixtureId fixture = 0;  // 0 = aggregate (sum / all-equal spread)
    std::string attribute;
    double value = 0.0;     // offending value (or sum / spread)
    double limit = 0.0;     // threshold it broke
    CheckSeverity severity = CheckSeverity::Warning;
    std::string message;
    bool operator==(const CheckViolation&) const = default;
};

struct CheckReport {
    std::vector<CheckViolation> violations;  // check id, then fixture
    std::size_t checksRun = 0;               // enabled checks evaluated
    std::size_t checksPassed = 0;
    [[nodiscard]] std::size_t errors() const;
    [[nodiscard]] std::size_t warnings() const;
    [[nodiscard]] std::size_t infos() const;
    [[nodiscard]] bool ok() const { return violations.empty(); }
};

// Pure evaluation. `order` drives the monotonic kinds (fixtures
// outside the scope, or holding no counted value, are skipped in
// the walk; with no order the scope order is used). `universe`
// supplies the scope for checks with no fixture list when given —
// that is how Present can see fixtures holding nothing at all.
CheckReport evaluateChecks(const EntryMap& entries,
                           const std::vector<ProgrammerCheck>& checks,
                           const std::vector<FixtureId>& order = {},
                           const std::vector<FixtureId>& universe = {});
std::string formatCheckReport(const CheckReport& report);

class CheckBook {
public:
    bool add(ProgrammerCheck check, bool replace = false,
             bool force = false);
    bool remove(int id);
    bool rename(int id, std::string name);
    bool setEnabled(int id, bool enabled);
    bool duplicate(int id, int newId, std::string name);
    [[nodiscard]] const ProgrammerCheck* find(int id) const;
    [[nodiscard]] const ProgrammerCheck* findByName(
        const std::string& name) const;
    [[nodiscard]] std::vector<ProgrammerCheck> list() const;  // by id
    [[nodiscard]] std::vector<ProgrammerCheck> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return checks_.size(); }
    void clear() { checks_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, ProgrammerCheck>& checks() const {
        return checks_;
    }
    void setChecks(std::map<int, ProgrammerCheck> checks);
private:
    std::map<int, ProgrammerCheck> checks_;
    ProgrammerCheck* findMut(int id);
};

// ========================================================= mirror pairs
enum class MirrorDirection {
    LeftToRight,  // first fixture of each pair is the source
    RightToLeft,
    Average       // both fixtures get the mean (inversion-aware)
};
std::string mirrorDirectionName(MirrorDirection d);
std::optional<MirrorDirection> mirrorDirectionFromName(
    const std::string& name);

enum class AutoPairMode {
    OutsideIn,  // first with last, second with second-last, ...
    Adjacent    // (1,2), (3,4), ... in the given order
};

struct MirrorPair {
    FixtureId left = 0;
    FixtureId right = 0;
    bool operator==(const MirrorPair&) const = default;
};

class MirrorBook {
public:
    // Attributes whose value flips (1 - v) when mirrored. Seeded
    // empty; call useConventionInversions() for the pan default.
    std::set<std::string> invertedAttributes;

    // Pair two fixtures. A fixture lives in at most one pair;
    // pairing an already-paired fixture is refused unless replace
    // (its old pair is dissolved first). Self-pairs are refused.
    bool pair(FixtureId left, FixtureId right, bool replace = false);
    bool unpair(FixtureId fixture);  // dissolves its pair, if any
    void clear() { pairs_.clear(); }
    [[nodiscard]] std::optional<FixtureId> partnerOf(
        FixtureId fixture) const;
    [[nodiscard]] bool isPaired(FixtureId fixture) const {
        return partnerOf(fixture).has_value();
    }
    [[nodiscard]] std::vector<MirrorPair> pairs() const;  // by left
    [[nodiscard]] std::size_t size() const { return pairs_.size(); }
    // Pair up an ordered list; an odd middle fixture stays
    // unpaired. Already-paired fixtures are skipped (their would-be
    // partner too) unless replace. Returns pairs made.
    std::size_t autoPair(const std::vector<FixtureId>& order,
                         AutoPairMode mode = AutoPairMode::OutsideIn,
                         bool replace = false);
    void useConventionInversions();  // pan, pan-fine style names
    [[nodiscard]] bool inverts(const std::string& attribute) const;
    // Value as it should land on the partner fixture.
    [[nodiscard]] double mirroredValue(const std::string& attribute,
                                       double value) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<FixtureId, FixtureId>& all() const {
        return pairs_;  // left -> right
    }
    void setAll(std::map<FixtureId, FixtureId> pairs,
                std::set<std::string> inverted);
private:
    std::map<FixtureId, FixtureId> pairs_;  // left -> right only
};

// Pure mirror plan over a value map: the values to write, per
// direction. Source keys missing from the map are skipped; an
// attribute filter ("" = all) and feature filter scope the keys.
// Average writes both sides (inverted attributes average in
// mirrored space, so a symmetric pair stays symmetric).
ValueMap planMirror(const ValueMap& values, const MirrorBook& book,
                    MirrorDirection direction =
                        MirrorDirection::LeftToRight,
                    const std::string& attribute = "",
                    std::optional<FeatureGroup> feature = std::nullopt);

// ----------------------------------------------------------------- facade
// Owns the prog12 desk plus the relative layer, cue parts, aliases,
// checks and mirror pairs. Guarded edits honour park (output
// freeze), prog9 parameter locks and the prog10 operator profile,
// are blind-aware, journal into the prog5 journal and are one undo
// step. Value writes delegate to prog12, so shaping and recents
// behave exactly as there. Resolution delegates to prog12.
class Prog13Desk {
public:
    prog12::Prog12Desk prog12;
    RelativeBook relative;
    PartBook parts;
    AliasBook aliases;
    CheckBook checks;
    MirrorBook mirrors;

    Prog13Desk() = default;

    // Guarded edits, delegated to prog12 (shaping + recents there).
    EditReport13 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport13 applyValues(const ValueMap& values, bool merge = true);

    // Relative layer against the selection / programmer.
    std::size_t setRelativeSelection(const std::string& attribute,
                                     double offset);
    std::size_t nudgeRelativeSelection(const std::string& attribute,
                                       double delta);
    // Preview only: resolved output values with deltas applied.
    // This never reaches output; bakeRelative is the write path.
    [[nodiscard]] RelativeReport previewRelative(
        const ValueMap& base = {}, bool previewBlind = false) const;
    // Bake offsets into the programmer: each offset key writes
    // clamp(current + delta), where current is the existing entry
    // value, else the supplied base, else 0. With requireExisting,
    // keys holding neither entry nor base value count skippedOther
    // and are not created. clearAfter drops the offsets that
    // actually landed (guarded ones stay for a later retry).
    EditReport13 bakeRelative(const ValueMap& base = {},
                              bool requireExisting = true,
                              bool clearAfter = false);

    // Cue parts against the programmer. assignSelectionToPart with
    // an attribute assigns that key on every selected fixture
    // (entry or not); with "" it assigns every existing entry key
    // of the selected fixtures. applyPartTiming writes the part's
    // fade/delay into assigned entries that exist (missing entries
    // count skippedOther), guarded, one undo step.
    EditReport13 assignSelectionToPart(int partId,
                                       const std::string& attribute = "");
    EditReport13 applyPartTiming(int partId, bool selectedOnly = false);
    // Assigned keys whose entry does not currently exist.
    [[nodiscard]] std::vector<std::pair<FixtureId, std::string>>
    orphanPartKeys(int partId) const;

    // Aliases against the selection. selectAliases returns what the
    // typed list named (unknown names included in the result);
    // the recall mode is applied to the known fixtures only; a
    // list naming no known fixture leaves the selection untouched.
    AliasSelection selectAliases(
        const std::string& text,
        prog2::RecallMode mode = prog2::RecallMode::Replace);
    std::size_t autoNameSelection(const std::string& prefix,
                                  int start = 1);

    // Checks against the active programmer (selection order drives
    // monotonic kinds; universe defaults to prog12 known fixtures).
    [[nodiscard]] CheckReport runChecks(
        const std::vector<FixtureId>& universe = {}) const;

    // Mirror pairs against the programmer: plan from current entry
    // values, write through prog12 (guards + shaping). Selected
    // fixtures whose partner/source key is missing count
    // skippedOther when selectedOnly scopes the plan.
    EditReport13 applyMirror(MirrorDirection direction =
                                 MirrorDirection::LeftToRight,
                             const std::string& attribute = "",
                             std::optional<FeatureGroup> feature =
                                 std::nullopt,
                             bool selectedOnly = false);
    std::size_t autoPairSelection(
        AutoPairMode mode = AutoPairMode::OutsideIn, bool replace = false);
    // Partners of the selected fixtures, in selection order.
    [[nodiscard]] std::vector<FixtureId> selectionPartners() const;

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog12.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog12.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog12.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog12.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    bool guard(FixtureId fixture, const std::string& attribute,
               std::optional<double> value, EditReport13& report) const;
};

} // namespace lumen::prog13
