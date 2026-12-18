#pragma once
// LUMEN fx19 — formal assurance: temporal properties & counterexamples
// (depth 19). Model layer only (demo-safe: pure computation, no output).
// fx9 audits a bake against a fixed checklist, fx18 asks how a show
// degrades when fixtures fail. fx19 lets the operator STATE what must
// hold — "strobe never exceeds 3 Hz", "a blackout command goes dark
// within 5 frames", "some light returns at least every 10 s" — as a
// bounded temporal-logic formula over the bake, then proves or refutes
// it with a quantitative robustness margin (signal-temporal-logic
// style), a diagnosed counterexample (critical frame + leaf values),
// a minimised counterexample (delta debugging over fixtures/columns),
// vacuity detection, invariant/implication mining from a reference
// bake, formula simplification proven equivalent by evaluation, a
// streaming prefix monitor, and breaking-point / perturbation analysis.
//
// Semantics that matter:
//  * Three-valued (Kleene) logic. NaN = "not driven": aggregates range
//    over driven cells only, and a proposition with no driven input
//    (missing column, all-NaN, missing layout) is Unknown, never a
//    silent pass. Assert coverage separately with DrivenFraction.
//  * Finite trace. hi = -1 means "to the end of the bake". A bounded
//    window reaching past the end is Unknown unless already decided
//    (a false inside an Always window decides it, etc.).
//  * Margin > 0 satisfied, < 0 violated, = 0 exactly on the boundary
//    (verdict then follows the comparison's strictness). Margins are
//    in the proposition's own units; And/Always take the min,
//    Or/Eventually the max, Not negates. A vacuous Response margin
//    is +infinity. Unknown verdicts carry a NaN margin.
//  * Until[lo,hi](phi,psi): some k in [lo,hi] with psi at k and phi
//    on every frame before k (relative to the evaluation frame).
//  * Watchdog(K,phi): every length-K window fully inside the trace
//    (from the evaluation frame) contains a phi frame.
//  * Response(K,trigger,response): every trigger frame is followed
//    by a response frame within [0,K] frames after it.
// Everything is deterministic (internal splitmix64, no <random>).
// Property presets are design guidance, NOT a safety certification.
#include "lumen/fx18/fx18.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::fx19 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
namespace fx9 = lumen::fx9;
namespace fx13 = lumen::fx13;
using fx13::Layout13;
using fx13::Vec3;

inline constexpr double kPerfBudgetCheckMs = 100.0;    // 256 fx x 1800 fr, ~12 nodes
inline constexpr double kPerfBudgetAuditMs = 250.0;    // preset set, same bake
inline constexpr double kPerfBudgetMiningMs = 100.0;   // invariants + implications
inline constexpr double kPerfBudgetMinimiseMs = 500.0; // 64 fx x 300 fr ddmin
inline constexpr double kPerfBudgetPerturbMs = 500.0;  // 32 trials, 128 fx x 900 fr
inline constexpr int kMaxFormulaNodes19 = 256;
inline constexpr int kMaxFormulaDepth19 = 32;
inline constexpr int kMaxFrames19 = 36000;
inline constexpr int kMaxFixtures19 = 8192;

// ------------------------------------------------------------- verdicts
enum class Truth19 { False, Unknown, True };
[[nodiscard]] std::string_view truthName(Truth19 t) noexcept;
[[nodiscard]] bool truthFromName(std::string_view name, Truth19& out) noexcept;

struct Verdict19 {
    Truth19 truth = Truth19::Unknown;
    double margin = 0.0;  // NaN when Unknown; +inf when vacuously true
    [[nodiscard]] bool isTrue() const noexcept { return truth == Truth19::True; }
    [[nodiscard]] bool isFalse() const noexcept { return truth == Truth19::False; }
    bool operator==(const Verdict19&) const = default;
};

// ---------------------------------------------------------- propositions
enum class Cmp19 { Lt, Le, Gt, Ge, Eq, Ne };
[[nodiscard]] std::string_view cmpName(Cmp19 c) noexcept;  // "<", "<=", ...
[[nodiscard]] bool cmpFromName(std::string_view name, Cmp19& out) noexcept;

enum class Aggregate19 { All, Any, Mean, Min, Max };
[[nodiscard]] std::string_view aggregateName(Aggregate19 a) noexcept;
[[nodiscard]] bool aggregateFromName(std::string_view name,
                                     Aggregate19& out) noexcept;

enum class PropKind19 {
    True,
    False,
    Attr,           // aggregate over fixtures of `attr`, cmp threshold
    FixtureAttr,    // one fixture's attr, cmp threshold
    FluxMean,       // mean driven dimmer, cmp threshold
    FluxTotal,      // sum of driven dimmer, cmp threshold
    LitFraction,    // fraction of driven dimmers > threshold2, cmp threshold
    DrivenFraction, // driven fixtures / all fixtures for attr, cmp threshold
    FrameStep,      // max |delta| of attr vs previous frame, cmp threshold
    CentroidAxis    // dimmer-weighted centroid coord `axis` (0/1/2), cmp thr
};
[[nodiscard]] std::string_view propKindName(PropKind19 k) noexcept;
[[nodiscard]] bool propKindFromName(std::string_view name,
                                    PropKind19& out) noexcept;

struct Prop19 {
    PropKind19 kind = PropKind19::True;
    AttributeId attr = attr::Dimmer;
    int fixture = 0;                       // FixtureAttr only
    Aggregate19 aggregate = Aggregate19::All;  // Attr only
    Cmp19 cmp = Cmp19::Le;
    double threshold = 0.0;
    double threshold2 = 0.05;              // LitFraction lit level
    double tolerance = 1e-6;               // Eq / Ne
    int axis = 0;                          // CentroidAxis: 0=x 1=y 2=z
    bool operator==(const Prop19&) const = default;
};
[[nodiscard]] std::vector<Issue> validateProp(const Prop19& p,
                                              int fixtureCount = -1);
// Evaluate one proposition on one frame. `valueOut` (optional) receives
// the aggregated quantity compared against the threshold (NaN if none).
[[nodiscard]] Verdict19 evalProp(const fx9::BakedShow9& baked,
                                 const Layout13& layout, const Prop19& p,
                                 int frame, double* valueOut = nullptr) noexcept;
[[nodiscard]] std::string describeProp(const Prop19& p);

// -------------------------------------------------------------- formulas
enum class FormulaKind19 {
    Prop,
    Not,
    And,
    Or,
    Implies,
    Always,      // window [lo,hi], hi=-1 to end of trace
    Eventually,  // window [lo,hi], hi=-1 to end of trace
    Until,       // window [lo,hi], children {phi, psi}
    Next,        // child at frame+1 (Unknown past the end)
    Response,    // children {trigger, response}, hi = deadline frames
    Watchdog,    // child, param = period frames
    Sustained    // window [lo,hi], param = consecutive frames required
};
[[nodiscard]] std::string_view formulaKindName(FormulaKind19 k) noexcept;
[[nodiscard]] bool formulaKindFromName(std::string_view name,
                                       FormulaKind19& out) noexcept;

struct Formula19 {
    FormulaKind19 kind = FormulaKind19::Prop;
    Prop19 prop;                          // Prop only
    std::vector<Formula19> children;
    int lo = 0;                           // window start (frames, >= 0)
    int hi = -1;                          // window end / Response deadline
    int param = 0;                        // Watchdog period / Sustained run
    bool operator==(const Formula19&) const = default;
};
[[nodiscard]] std::vector<Issue> validateFormula(const Formula19& f,
                                                 int fixtureCount = -1);

// Builders (readable construction; all return plain Formula19 values).
[[nodiscard]] Formula19 propF(Prop19 p);
[[nodiscard]] Formula19 trueF();
[[nodiscard]] Formula19 falseF();
[[nodiscard]] Formula19 notF(Formula19 a);
[[nodiscard]] Formula19 andF(std::vector<Formula19> cs);
[[nodiscard]] Formula19 orF(std::vector<Formula19> cs);
[[nodiscard]] Formula19 impliesF(Formula19 a, Formula19 b);
[[nodiscard]] Formula19 alwaysF(Formula19 a, int lo = 0, int hi = -1);
[[nodiscard]] Formula19 eventuallyF(Formula19 a, int lo = 0, int hi = -1);
[[nodiscard]] Formula19 untilF(Formula19 phi, Formula19 psi, int lo = 0,
                               int hi = -1);
[[nodiscard]] Formula19 nextF(Formula19 a);
[[nodiscard]] Formula19 responseF(Formula19 trigger, Formula19 response,
                                  int deadlineFrames);
[[nodiscard]] Formula19 watchdogF(Formula19 a, int periodFrames);
[[nodiscard]] Formula19 sustainedF(Formula19 a, int runFrames, int lo = 0,
                                   int hi = -1);
// Proposition builders.
[[nodiscard]] Prop19 attrProp(AttributeId a, Aggregate19 agg, Cmp19 cmp,
                              double threshold);
[[nodiscard]] Prop19 fixtureProp(int fixture, AttributeId a, Cmp19 cmp,
                                 double threshold);
[[nodiscard]] Prop19 fluxMeanProp(Cmp19 cmp, double threshold);
[[nodiscard]] Prop19 fluxTotalProp(Cmp19 cmp, double threshold);
[[nodiscard]] Prop19 litProp(double litLevel, Cmp19 cmp, double threshold);
[[nodiscard]] Prop19 drivenProp(AttributeId a, Cmp19 cmp, double threshold);
[[nodiscard]] Prop19 stepProp(AttributeId a, Cmp19 cmp, double threshold);
[[nodiscard]] Prop19 centroidProp(int axis, Cmp19 cmp, double threshold);

// ------------------------------------------------------------ evaluation
struct CheckResult19 {
    bool ok = false;
    std::vector<Issue> issues;
    Verdict19 verdict;
    int startFrame = 0;
};
// Verdict of the formula at every frame (empty on invalid input).
[[nodiscard]] std::vector<Verdict19> evaluateAll(const fx9::BakedShow9& baked,
                                                 const Layout13& layout,
                                                 const Formula19& f);
[[nodiscard]] CheckResult19 checkFormula(const fx9::BakedShow9& baked,
                                         const Layout13& layout,
                                         const Formula19& f,
                                         int startFrame = 0);
// Robustness margin at every frame (NaN where Unknown).
[[nodiscard]] std::vector<double> marginProfile(const fx9::BakedShow9& baked,
                                                const Layout13& layout,
                                                const Formula19& f);

struct Diagnosis19 {
    bool ok = false;
    Verdict19 verdict;
    int criticalFrame = -1;   // frame that decided the verdict
    std::vector<int> path;    // child indices from root to deciding leaf
    std::string leaf;         // description of the deciding proposition
    double leafValue = 0.0;   // its aggregated value at criticalFrame
    bool vacuous = false;     // decided by an antecedent that never fired
    std::string explanation;
};
// Follow the deciding branch (min margin for And/Always, witness for
// Eventually/Until, worst trigger for Response, worst gap for
// Watchdog) down to the leaf proposition and its actual value.
[[nodiscard]] Diagnosis19 diagnose(const fx9::BakedShow9& baked,
                                   const Layout13& layout, const Formula19& f,
                                   int startFrame = 0);

// ------------------------------------------------- classification / shape
enum class Classification19 { Propositional, Safety, Liveness, Mixed };
[[nodiscard]] std::string_view classificationName(Classification19 c) noexcept;
struct FormulaStats19 {
    int nodes = 0;
    int depth = 0;
    int temporalDepth = 0;
    int horizonFrames = 0;  // max lookahead; -1 = unbounded (to trace end)
    Classification19 classification = Classification19::Propositional;
};
[[nodiscard]] FormulaStats19 formulaStats(const Formula19& f);
// Equivalence-preserving simplification: double negation, De Morgan,
// And/Or flattening + True/False absorption, implication special
// cases, Not(Always)<->Eventually(Not) and dual, nested Always /
// Eventually window merging, Always over And / Eventually over Or
// distribution. Proven verdict+margin equivalent by evaluation in tests.
[[nodiscard]] Formula19 simplifyFormula(const Formula19& f);

// -------------------------------------------------------- vacuity check
struct VacuityReport19 {
    bool ok = false;
    int implications = 0;        // Implies + Response nodes
    int vacuousNodes = 0;       // antecedent/trigger never True
    double minCoverage = 1.0;    // min antecedent-true frame fraction
    bool vacuous = false;        // any vacuous node
};
[[nodiscard]] VacuityReport19 vacuityCheck(const fx9::BakedShow9& baked,
                                           const Layout13& layout,
                                           const Formula19& f);

// ------------------------------------------------------- property sets
enum class Severity19 { Info, Warning, Critical };
[[nodiscard]] std::string_view severityName(Severity19 s) noexcept;
[[nodiscard]] bool severityFromName(std::string_view name,
                                    Severity19& out) noexcept;

struct NamedProperty19 {
    std::string name;
    std::string description;
    Severity19 severity = Severity19::Warning;
    Formula19 formula;
    bool operator==(const NamedProperty19&) const = default;
};
struct PropertySet19 {
    std::string name = "Properties";
    std::vector<NamedProperty19> properties;
    bool operator==(const PropertySet19&) const = default;
};

// Professional templates.
[[nodiscard]] Formula19 neverExceeds(AttributeId a, double threshold);
[[nodiscard]] Formula19 alwaysAtLeast(AttributeId a, double threshold);
[[nodiscard]] Formula19 eventuallyReaches(AttributeId a, double threshold,
                                          int withinFrames = -1);
[[nodiscard]] Formula19 fluxCeiling(double meanThreshold);
[[nodiscard]] Formula19 litFloor(double fraction, double litLevel = 0.05);
[[nodiscard]] Formula19 slewLimit(AttributeId a, double maxStepPerFrame);
[[nodiscard]] Formula19 drivenAlways(AttributeId a, double minFraction = 1.0);
[[nodiscard]] Formula19 watchdogLit(int periodFrames, double minLitFraction,
                                    double litLevel = 0.05);
[[nodiscard]] Formula19 sustainedLit(int runFrames, double minLitFraction,
                                     double litLevel = 0.05);
// Trigger proposition -> mean flux <= darkThreshold within deadline.
[[nodiscard]] Formula19 darkWithin(Prop19 trigger, int deadlineFrames,
                                   double darkThreshold = 0.02);

[[nodiscard]] std::vector<PropertySet19> propertyPresets();
[[nodiscard]] bool propertyPresetByName(std::string_view name,
                                        PropertySet19& out);

struct PropertyResult19 {
    std::string name;
    Severity19 severity = Severity19::Warning;
    Verdict19 verdict;
    int criticalFrame = -1;
};
struct AuditReport19 {
    bool ok = false;
    std::vector<PropertyResult19> results;
    int passed = 0, failed = 0, unknown = 0;
    int criticalFailed = 0;
    double worstMargin = 0.0;  // min margin over decided properties
};
[[nodiscard]] AuditReport19 auditProperties(const fx9::BakedShow9& baked,
                                            const Layout13& layout,
                                            const PropertySet19& set);

// ------------------------------------------------------------- mining
struct MinedBound19 {
    AttributeId attr = attr::Dimmer;
    double lo = 0, hi = 0;        // observed driven min/max
    double maxStep = 0;           // observed max |frame delta|
    double drivenFraction = 0;    // driven cells / all cells
};
struct MiningReport19 {
    bool ok = false;
    std::vector<MinedBound19> bounds;
    double fluxMin = 0, fluxMax = 0;
    double litMin = 0, litMax = 0;      // lit fraction at level 0.05
    int longestDarkRun = 0;             // frames with mean flux < 0.02
    // Always-properties that hold on this bake by construction
    // (bounds widened by slack); re-checking them must pass.
    std::vector<NamedProperty19> properties;
};
[[nodiscard]] MiningReport19 mineInvariants(const fx9::BakedShow9& baked,
                                            double slack = 0.0);

struct Implication19 {
    std::string antecedent;
    std::string consequent;
    int support = 0;            // frames antecedent and consequent true
    int antecedentFrames = 0;
    double confidence = 0.0;    // support / antecedentFrames
    bool exact = false;         // confidence == 1
    Formula19 formula;          // Always(antecedent => consequent)
};
// Mine frame-level implications between candidate propositions
// (per-attribute mean quartile thresholds, lit/driven fractions).
// Trivial pairs (identical truth vectors, always-true consequent)
// are excluded; ranked by support, then confidence. Capped at 50.
[[nodiscard]] std::vector<Implication19> mineImplications(
    const fx9::BakedShow9& baked, int minSupport = 5,
    double minConfidence = 0.95);

// ---------------------------------------------- counterexample minimising
struct Counterexample19 {
    bool ok = false;              // input actually violated the formula
    fx9::BakedShow9 minimized;    // frameCount=minimizedFrames; removed
                                  // fixture/column cells are NaN
    int originalFrames = 0;
    int minimizedFrames = 0;      // frames kept from the original prefix
    std::vector<int> fixturesKept;
    std::vector<AttributeId> attrsKept;
    int evaluations = 0;
    bool budgetExhausted = false;
    bool stillViolates = false;
};
// Delta-debugging minimisation of a violating bake: shortest violating
// prefix (safety / finite-horizon formulas only — a liveness
// counterexample is the whole trace), then ddmin over fixtures and
// attribute columns (removed = NaN). On completion within budget the
// result is 1-minimal: removing any single kept fixture or column
// makes the verdict no longer False.
[[nodiscard]] Counterexample19 minimizeCounterexample(
    const fx9::BakedShow9& baked, const Layout13& layout,
    const Formula19& f, int maxEvaluations = 400);

// ------------------------------------------- breaking point & perturbation
struct BreakingScale19 {
    bool found = false;      // verdict flips True->False inside [lo,hi]
    double scaleLo = 0;      // still True at scaleLo
    double scaleHi = 0;      // False at scaleHi
    int evaluations = 0;
};
// Binary-search the uniform dimmer scale (unclamped) at which a
// currently-true property breaks. Assumes monotonicity; endpoints are
// verified, and `found=false` reports when they do not bracket a flip.
[[nodiscard]] BreakingScale19 breakingDimmerScale(
    const fx9::BakedShow9& baked, const Layout13& layout,
    const Formula19& f, double lo = 0.5, double hi = 2.0);

struct PerturbationReport19 {
    bool ok = false;
    int trials = 0;
    double passFraction = 0, failFraction = 0, unknownFraction = 0;
    double meanMargin = 0;  // over decided trials
};
// Seeded gaussian noise (sigma, clamped to [0,1], NaN preserved) on
// the dimmer column; fraction of trials still satisfying the formula.
[[nodiscard]] PerturbationReport19 perturbationRobustness(
    const fx9::BakedShow9& baked, const Layout13& layout,
    const Formula19& f, double sigma, int trials, std::uint64_t seed = 19);

// ------------------------------------------------------- streaming monitor
// Prefix monitor: push frames one at a time; the verdict is the
// formula evaluated at frame 0 over the prefix seen so far. A False
// verdict latches (violationFrame set) when it is definitive: safety
// formulas, or any formula once the prefix exceeds its finite
// horizon. History is capped (pushFrame returns Unknown past the cap
// and sets overflowed()). Re-evaluates per push: O(frames) per push.
class Monitor19 {
public:
    Monitor19(Formula19 formula, int fixtureCount,
              std::vector<AttributeId> attributes, double fps = 30.0,
              Layout13 layout = {}, int maxFrames = 4096);
    [[nodiscard]] Verdict19 pushFrame(std::span<const double> cells);
    [[nodiscard]] Verdict19 verdict() const noexcept { return verdict_; }
    [[nodiscard]] int framesSeen() const noexcept { return framesSeen_; }
    [[nodiscard]] int violationFrame() const noexcept { return violationFrame_; }
    [[nodiscard]] bool latched() const noexcept { return violationFrame_ >= 0; }
    [[nodiscard]] bool overflowed() const noexcept { return overflowed_; }
    [[nodiscard]] bool valid() const noexcept { return valid_; }
    void reset() noexcept;
private:
    Formula19 formula_;
    int fixtureCount_ = 0;
    std::vector<AttributeId> attributes_;
    double fps_ = 30.0;
    Layout13 layout_;
    int maxFrames_ = 4096;
    std::vector<double> cells_;
    int framesSeen_ = 0;
    int violationFrame_ = -1;
    bool overflowed_ = false;
    bool valid_ = false;
    Verdict19 verdict_;
    FormulaStats19 stats_;
};

// ------------------------------------------------------------ text / AI
// S-expression interchange, e.g.
//   (always 0 -1 (attr dimmer all <= 0.9))
//   (response 5 (attr strobe any > 0.5) (flux-mean <= 0.02))
// Atomic: output untouched on parse error. Exact round trip.
[[nodiscard]] std::string formulaToText(const Formula19& f);
[[nodiscard]] bool formulaFromText(std::string_view text, Formula19& out,
                                   std::vector<Issue>* issues = nullptr);
[[nodiscard]] std::string propertySetToText(const PropertySet19& set);
[[nodiscard]] bool propertySetFromText(std::string_view text,
                                       PropertySet19& out,
                                       std::vector<Issue>* issues = nullptr);

struct PropertySuggestion19 {
    std::string presetName;
    PropertySet19 set;      // candidate; preview before applying
    double confidence = 0;  // 0..1, teach-biased
    std::string rationale;
};
// Offline deterministic intent mapping (EN + IT keywords). Returns a
// candidate only — applying it stays a validated, undoable caller act.
[[nodiscard]] PropertySuggestion19 suggestProperties(
    std::string_view intent, int fixtureCount,
    const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explainCheck(const CheckResult19& r,
                                       const Diagnosis19& d);
[[nodiscard]] std::string explainAudit(const AuditReport19& r);
[[nodiscard]] std::string explainMining(const MiningReport19& r);
[[nodiscard]] std::string explainCounterexample(const Counterexample19& c);
[[nodiscard]] std::string explainVacuity(const VacuityReport19& r);

} // namespace lumen::fx19
