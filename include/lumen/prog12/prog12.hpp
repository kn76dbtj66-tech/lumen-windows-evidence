#pragma once
// LUMEN prog12 — console programmer depth layer (depth 12).
//
// Five axes, deepened on top of prog11 (home values / operator value
// entry / snapshots+diff / clone-move-swap-shift / query), prog10
// (channel functions / HTP-LTP merge / recents / timing palettes /
// operator profiles), prog9 (clipboard / filters / fixture sheet /
// preset links / locks), prog8 (chasers / dependencies / reference
// index / fade planner / generative tools), prog7 (timecode / macros
// / interlocks / recorder / merge), prog6 (cue sheet / remap /
// calibration / audit / looks), prog5 (worlds / transforms /
// knockout / morph / history), prog4 (preset pools / groups /
// selection grid), prog3 (encoder banks / presets / blind /
// fan-align) and prog2 (programmer desk / park / highlight):
//
//  1. Fixture selection expressions: the text an operator types to
//     build a selection — "1 thru 10 step 2 + 15 - 3", "10 thru 1
//     odd", "all - 4" — parsed purely, formatted back canonically
//     (runs compressed), stored as named expressions and applied to
//     the selection with the usual recall modes. Order is the
//     expression's order; duplicates keep their first occurrence.
//  2. Value shaping: per-fixture / per-attribute / per-feature
//     limits (min/max) plus quantize grids (step + offset,
//     nearest/floor/ceil). Shaping clamps, quantizes, then clamps
//     again so a limit always wins over the grid. It is neither a
//     profile denial (prog10, refuses) nor a channel function
//     (prog10, labels ranges): it silently-but-countedly maps a
//     written value into the allowed set, and reports violations
//     already sitting in the programmer.
//  3. Timing distribution: write a delay pattern into the timing
//     layer of existing entries along the selection order —
//     forward, reverse, centre-out, edges-in, odd/even blocks or a
//     seeded shuffle — by total span or per-step increment, as an
//     absolute delay or added to the existing one. (prog8's fade
//     planner simulates a stagger; this persists one.)
//  4. Programmer statistics: per-attribute count/min/max/mean/
//     median/stddev, active ratio, timing extremes, groups of
//     fixtures holding identical pictures, z-score outliers and
//     coverage against a fixture universe, as data and as text.
//  5. Fixture tags: multi-label fixture tagging (a fixture carries
//     many tags, a tag names many fixtures — unlike prog4 groups,
//     which are single ordered stored selections), with rename/
//     merge, all/any/none selection queries and tag-the-selection.
//
// Self-contained C++20, no AI, demo/virtual values only: nothing here
// transmits anywhere. Desk edits are blind-aware, park-aware,
// lock-aware, profile-aware and one undo step where they touch
// programmer values. Resolution delegates to prog11 unchanged (the
// prog7 safety interlocks still run last).
#include "lumen/prog11/prog11.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog12 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog11's report plus how many
// written values shaping actually moved.
struct EditReport12 {
    std::size_t applied = 0;
    std::size_t skippedParked = 0;
    std::size_t skippedLocked = 0;
    std::size_t skippedDenied = 0;  // active operator profile refused
    std::size_t skippedOther = 0;   // no entry / invalid input / ...
    std::size_t removed = 0;
    std::size_t shaped = 0;  // values moved by a shaping rule
    bool blind = false;
    [[nodiscard]] std::size_t skipped() const {
        return skippedParked + skippedLocked + skippedDenied + skippedOther;
    }
};

// ================================================ selection expressions
struct SelectionExpression {
    std::string text;                      // as typed (trimmed)
    std::vector<FixtureId> fixtures;       // ordered, duplicate-free
    bool usesUniverse = false;             // all / odd / even term seen
    bool operator==(const SelectionExpression&) const = default;
};

// Grammar (case-insensitive keywords, whitespace optional around
// symbols):
//   expr := term (('+' | '-' | ',') term)*
//   term := 'all' [filter] | 'odd' | 'even'
//         | n ['thru'|'through'|'..' m] [filter]
//   filter := ('step' k | 'odd' | 'even') in any order, each once
// A range walks from n towards m (descending ranges keep descending
// order). 'step k' keeps every k-th fixture of the walk starting at
// the first; a following 'odd'/'even' then keeps the 1st,3rd,...
// (or 2nd,4th,...) of what step left — positional, like a console.
// Bare 'odd'/'even'/'all' read the supplied universe (odd/even by
// fixture-id parity there); with no universe they are valid but
// match nothing yet (usesUniverse says so). '+' adds fixtures not
// already present, '-' removes, ',' is '+'. An empty result is a
// valid expression ("1 - 1"); empty text, fixture 0, step 0,
// trailing junk and walks/results over 100000 fixtures are refused.
std::optional<SelectionExpression> parseSelectionExpression(
    const std::string& text, const std::vector<FixtureId>& universe = {});
// Canonical text for a fixture list: maximal consecutive runs of
// length >= 3 (either direction) compress to "a thru b", the rest
// join with " + ". Empty list formats to "".
std::string formatSelectionExpression(
    const std::vector<FixtureId>& fixtures);

struct NamedExpression {
    int id = 0;
    std::string name;  // unique, case-insensitive
    std::string text;  // selection expression, validated on add
    bool locked = false;
    std::string notes;
    bool operator==(const NamedExpression&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

class ExpressionBook {
public:
    bool add(NamedExpression expression, bool replace = false,
             bool force = false);
    bool remove(int id, bool force = false);  // locked guard
    bool rename(int id, std::string name);
    bool setLocked(int id, bool locked);
    bool duplicate(int id, int newId, std::string name);
    [[nodiscard]] const NamedExpression* find(int id) const;
    [[nodiscard]] const NamedExpression* findByName(
        const std::string& name) const;
    [[nodiscard]] std::vector<NamedExpression> list() const;  // by id
    [[nodiscard]] std::vector<NamedExpression> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return expressions_.size(); }
    void clear() { expressions_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    // Evaluate a stored expression against a universe; nullopt for
    // an unknown id (a stored expression always parses).
    [[nodiscard]] std::optional<std::vector<FixtureId>> evaluate(
        int id, const std::vector<FixtureId>& universe = {}) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, NamedExpression>& expressions()
        const {
        return expressions_;
    }
    void setExpressions(std::map<int, NamedExpression> e);
private:
    std::map<int, NamedExpression> expressions_;
    NamedExpression* findMut(int id);
};

// ======================================================== value shaping
enum class QuantizeMode { Nearest, Floor, Ceil };
std::string quantizeModeName(QuantizeMode m);
std::optional<QuantizeMode> quantizeModeFromName(const std::string& name);

struct ShapingRule {
    FixtureId fixture = 0;     // 0 = every fixture (attribute rule)
    std::string attribute;     // normalised; "" only for feature rules
    std::optional<double> minValue;  // 0..1, min <= max when both set
    std::optional<double> maxValue;
    double quantizeStep = 0.0;    // 0 = no grid; else (0, 1]
    double quantizeOffset = 0.0;  // grid origin, any finite value
    QuantizeMode quantizeMode = QuantizeMode::Nearest;
    bool enabled = true;
    std::string notes;
    bool operator==(const ShapingRule&) const = default;
    [[nodiscard]] bool constrains() const {
        return minValue.has_value() || maxValue.has_value() ||
               quantizeStep > 0.0;
    }
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Shape one value by one rule: clamp to [min,max], snap to the
// offset grid, clamp again (limits win over the grid). A disabled
// rule and a non-finite value pass through clamp01 unchanged in
// spirit: NaN reads as 0, as everywhere in prog2.
double shapeValue(double value, const ShapingRule& rule);

class ShapingBook {
public:
    // Attribute rule (fixture 0 = global). Re-setting the same
    // fixture+attribute replaces it. A rule that constrains nothing,
    // is invalid, or names no attribute is refused.
    bool set(ShapingRule rule);
    bool setFeatureRule(FeatureGroup feature, ShapingRule rule);
    bool remove(const std::string& attribute, FixtureId fixture = 0);
    bool removeFeatureRule(FeatureGroup feature);
    void clear() {
        rules_.clear();
        featureRules_.clear();
    }
    // Precedence: fixture+attribute > global attribute > feature.
    // A disabled rule still wins its slot (it is how an operator
    // switches shaping off for one fixture) but shapes nothing.
    [[nodiscard]] std::optional<ShapingRule> ruleFor(
        FixtureId fixture, const std::string& attribute) const;
    [[nodiscard]] double shape(FixtureId fixture,
                               const std::string& attribute,
                               double value) const;
    [[nodiscard]] std::vector<ShapingRule> list() const;
    [[nodiscard]] std::vector<ShapingRule> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const {
        return rules_.size() + featureRules_.size();
    }
    [[nodiscard]] const std::map<FeatureGroup, ShapingRule>&
    featureRules() const {
        return featureRules_;
    }
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<std::pair<FixtureId, std::string>,
                                 ShapingRule>&
    all() const {
        return rules_;
    }
    void setAll(std::map<std::pair<FixtureId, std::string>, ShapingRule> all,
                std::map<FeatureGroup, ShapingRule> featureRules);
private:
    std::map<std::pair<FixtureId, std::string>, ShapingRule> rules_;
    std::map<FeatureGroup, ShapingRule> featureRules_;
};

struct ShapingReport {
    ValueMap values;
    std::size_t shaped = 0;     // values a rule moved
    std::size_t unchanged = 0;  // values already inside their rule
    std::size_t unruled = 0;    // values with no applicable rule
};
// Pure: shape every value in the map.
ShapingReport shapeValues(const ValueMap& values,
                          const ShapingBook& book);
struct ShapingViolation {
    FixtureId fixture = 0;
    std::string attribute;
    double value = 0.0;
    double shaped = 0.0;  // what the rule would write instead
    bool operator==(const ShapingViolation&) const = default;
};
// Keys whose current value a rule would move by more than epsilon,
// sorted by fixture then attribute.
std::vector<ShapingViolation> shapingViolations(
    const ValueMap& values, const ShapingBook& book,
    double epsilon = 1e-9);

// ================================================== timing distribution
enum class DistributionPattern {
    Forward,       // selection order
    Reverse,       // last fixture first
    CentreOut,     // centre fixture first, then outwards
    EdgesIn,       // both edges first, centre last
    OddEven,       // positions 1,3,5... then 2,4,6...
    EvenOdd,       // positions 2,4,6... then 1,3,5...
    SeededShuffle  // deterministic shuffle of the ranks
};
std::string distributionPatternName(DistributionPattern p);
std::optional<DistributionPattern> distributionPatternFromName(
    const std::string& name);

struct DistributionOptions {
    DistributionPattern pattern = DistributionPattern::Forward;
    bool useSpan = true;      // true: spread `span` over the ranks;
                              // false: `perStep` between ranks
    double span = 0.0;        // seconds, first rank 0 .. last `span`
    double perStep = 0.0;     // seconds between successive ranks
    double baseDelay = 0.0;   // added to every rank's offset
    bool addToExisting = false;  // facade: add instead of replace
    std::uint64_t seed = 1;      // SeededShuffle only
    bool operator==(const DistributionOptions&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Rank (0 = first) each position of `order` receives under a
// pattern. Duplicate/invalid ids are dropped first; the result is
// parallel to the cleaned order.
std::vector<std::size_t> distributionRanks(
    const std::vector<FixtureId>& order, DistributionPattern pattern,
    std::uint64_t seed = 1);
// Pure plan: fixture -> delay offset (baseDelay + rank * step).
// With useSpan and n > 1 the last rank lands exactly on
// baseDelay + span; a single fixture gets baseDelay.
std::map<FixtureId, double> planDistribution(
    const std::vector<FixtureId>& order,
    const DistributionOptions& options = {});

// ======================================================== statistics
struct AttributeStats {
    std::string attribute;
    std::size_t count = 0;
    std::size_t activeCount = 0;
    std::size_t fixtureCount = 0;
    double min = 0.0, max = 0.0, mean = 0.0, median = 0.0, stddev = 0.0;
    bool operator==(const AttributeStats&) const = default;
};
struct ValueOutlier {
    FixtureId fixture = 0;
    std::string attribute;
    double value = 0.0;
    double zScore = 0.0;  // signed, in attribute stddevs from mean
    bool operator==(const ValueOutlier&) const = default;
};
struct ProgrammerStats {
    std::size_t fixtureCount = 0;     // fixtures holding >= 1 key
    std::size_t keyCount = 0;
    std::size_t activeKeyCount = 0;
    std::size_t attributeCount = 0;
    double meanValue = 0.0;           // over counted keys
    double maxFade = 0.0, maxDelay = 0.0;
    double meanFade = 0.0, meanDelay = 0.0;
    // Universe coverage (0 when no universe was supplied).
    std::size_t universeCount = 0;
    std::size_t coveredCount = 0;  // universe fixtures holding a key
    std::vector<AttributeStats> perAttribute;  // by attribute name
    // Groups (>= 2) of fixtures whose counted picture is identical
    // (same attributes, values within 1e-9); each group ascending,
    // groups ordered by first fixture.
    std::vector<std::vector<FixtureId>> identicalGroups;
    std::vector<ValueOutlier> outliers;  // |z| descending
    [[nodiscard]] double activeRatio() const {
        return keyCount == 0
                   ? 0.0
                   : static_cast<double>(activeKeyCount) /
                         static_cast<double>(keyCount);
    }
    [[nodiscard]] double coverage() const {
        return universeCount == 0
                   ? 0.0
                   : static_cast<double>(coveredCount) /
                         static_cast<double>(universeCount);
    }
};
// Statistics over entries (active only when asked; timing extremes
// always over the counted keys). Outliers need >= 4 values of an
// attribute and a non-zero stddev; threshold is |z| >= outlierZ
// (non-positive/non-finite threshold disables outlier reporting).
ProgrammerStats computeStats(const EntryMap& entries,
                             const std::vector<FixtureId>& universe = {},
                             double outlierZ = 2.0,
                             bool activeOnly = false);
// Human-readable multi-line summary (percent values, one attribute
// per line). Deterministic for identical input.
std::string formatStats(const ProgrammerStats& stats);

// ============================================================ fixture tags
// Tag names normalise to lowercase, trimmed, inner whitespace runs
// collapsed to '-': " Front  Wash " -> "front-wash". Empty after
// normalisation is invalid.
std::string normalizeTag(const std::string& tag);
enum class TagMatch { All, Any, None };
std::string tagMatchName(TagMatch m);
std::optional<TagMatch> tagMatchFromName(const std::string& name);

class TagBook {
public:
    bool add(FixtureId fixture, const std::string& tag);
    std::size_t addMany(const std::vector<FixtureId>& fixtures,
                        const std::string& tag);
    bool remove(FixtureId fixture, const std::string& tag);
    std::size_t clearFixture(FixtureId fixture);  // tags removed
    std::size_t clearTag(const std::string& tag);  // fixtures untagged
    // Rename a tag everywhere; renaming onto an existing tag merges
    // the two. False for an unknown/invalid tag or a no-op rename.
    bool renameTag(const std::string& from, const std::string& to);
    [[nodiscard]] std::set<std::string> tagsOf(FixtureId fixture) const;
    [[nodiscard]] std::vector<FixtureId> fixturesWith(
        const std::string& tag) const;  // ascending
    [[nodiscard]] std::map<std::string, std::size_t> tagCounts() const;
    [[nodiscard]] std::set<FixtureId> taggedFixtures() const;
    [[nodiscard]] std::size_t size() const { return byFixture_.size(); }
    void clear() { byFixture_.clear(); }
    // Fixtures matching the tag set: All = carries every tag, Any =
    // at least one, None = none of them (read against `universe`,
    // or every tagged fixture when no universe is given). An empty
    // tag set matches nothing for All/Any and the whole universe
    // for None. Ascending order.
    [[nodiscard]] std::vector<FixtureId> select(
        const std::set<std::string>& tags, TagMatch match = TagMatch::All,
        const std::vector<FixtureId>& universe = {}) const;
    [[nodiscard]] std::vector<std::string> search(
        const std::string& needle) const;  // tag names containing it
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<FixtureId, std::set<std::string>>&
    all() const {
        return byFixture_;
    }
    void setAll(std::map<FixtureId, std::set<std::string>> all);
private:
    std::map<FixtureId, std::set<std::string>> byFixture_;
};

// ----------------------------------------------------------------- facade
// Owns the prog11 desk plus named expressions, shaping rules and
// fixture tags. Guarded edits honour park (output freeze), prog9
// parameter locks and the prog10 operator profile, are blind-aware,
// journal into the prog5 journal and are one undo step. Resolution
// delegates to prog11.
class Prog12Desk {
public:
    prog11::Prog11Desk prog11;
    ExpressionBook expressions;
    ShapingBook shaping;
    TagBook tags;

    Prog12Desk() = default;

    // Guarded edits with shaping applied per fixture first (a
    // fixture-specific rule can move one fixture's value and not
    // another's). Successful writes record recents (prog10) with
    // the shaped value actually written. applyValues merge=false
    // replaces the programmer, keeping parked/locked/denied
    // entries, exactly as prog10 does.
    EditReport12 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport12 applyValues(const ValueMap& values, bool merge = true);
    // Rewrite existing entries through their shaping rules (values
    // already inside their rule are left untouched and uncounted).
    EditReport12 applyShaping(bool selectedOnly = true);
    [[nodiscard]] std::vector<ShapingViolation> shapingViolations(
        bool selectedOnly = true) const;

    // Selection expressions against the active programmer. With no
    // universe supplied, all/odd/even read the fixtures the desk
    // knows: selection + touched + tagged, ascending. Returns the
    // fixtures the expression named (before the recall mode is
    // applied), or nullopt when the text/id does not parse/exist —
    // in which case the selection is untouched.
    std::optional<std::vector<FixtureId>> selectExpression(
        const std::string& text,
        prog2::RecallMode mode = prog2::RecallMode::Replace,
        const std::vector<FixtureId>& universe = {});
    std::optional<std::vector<FixtureId>> recallExpression(
        int id, prog2::RecallMode mode = prog2::RecallMode::Replace,
        const std::vector<FixtureId>& universe = {});
    [[nodiscard]] std::vector<FixtureId> knownFixtures() const;

    // Timing distribution into existing entries of the selection
    // (attribute "" = every attribute present, feature filter when
    // set). Selected fixtures with no matching entry count as
    // skippedOther; values and active flags are untouched.
    EditReport12 distributeTiming(
        const DistributionOptions& options,
        const std::string& attribute = "",
        std::optional<FeatureGroup> feature = std::nullopt);

    // Statistics over the active programmer (selected fixtures only
    // when asked; universe defaults to knownFixtures()).
    [[nodiscard]] ProgrammerStats stats(
        bool selectedOnly = false,
        const std::vector<FixtureId>& universe = {},
        double outlierZ = 2.0) const;

    // Tags against the selection. selectByTag returns the fixtures
    // the query named (before the recall mode); an empty query
    // still applies the mode (Replace clears the selection).
    std::size_t tagSelection(const std::string& tag);
    std::size_t untagSelection(const std::string& tag);
    std::vector<FixtureId> selectByTag(
        const std::set<std::string>& tagSet,
        TagMatch match = TagMatch::All,
        prog2::RecallMode mode = prog2::RecallMode::Replace,
        const std::vector<FixtureId>& universe = {});

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog11.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog11.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog11.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog11.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    bool guard(FixtureId fixture, const std::string& attribute,
               std::optional<double> value, EditReport12& report) const;
};

} // namespace lumen::prog12
