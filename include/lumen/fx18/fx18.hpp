#pragma once
// LUMEN fx18 — robustness, failure & adaptive compensation (depth 18).
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx13 synthesises from space, fx14 knows mounts/limits, fx15 knows time
// and life, fx16 knows what light does after it leaves the fixture, fx17
// knows pattern as mathematics. fx18 knows that REAL RIGS FAIL: fixtures
// drop out, stick, dim, flicker, shift colour, lag and hiss — and a
// professional console must degrade gracefully instead of going dark or
// popping. It provides the fault-injection model, degradation metrics,
// neighbour compensation that conserves flux and centroid under headroom
// caps, Monte-Carlo robustness audits, leave-one-out fixture criticality,
// Morris/Sobol sensitivity screening, k-coverage redundancy audits with
// greedy spare placement, reliability arithmetic, robust (risk-averse)
// candidate choice, a flux feedback controller, and a hysteresis
// degradation governor that cannot flap.
//
// Everything is deterministic (splitmix64, no <random>): same seed gives
// bit-identical results. NaN means "not driven" and is preserved by every
// bake transform here — a fault never drives a cell the show did not.
// Positions are metres (fx13 layout). All figures are model estimates
// from the bake, not measurements of physical fixtures.
#include "lumen/fx17/fx17.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx18 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
namespace fx9 = lumen::fx9;
namespace fx13 = lumen::fx13;
using fx13::Layout13;
using fx13::Vec3;

inline constexpr double kPerfBudgetMonteCarloMs = 500.0;  // 64 tr x 128 fx x 300 fr
inline constexpr double kPerfBudgetCriticalityMs = 250.0; // 128 fixtures, compensated
inline constexpr double kPerfBudgetCompensateMs = 500.0;  // 256 fx x 1800 fr, 8 dead
inline constexpr double kPerfBudgetSensitivityMs = 100.0; // Morris+Sobol, cheap objective
inline constexpr int kMaxTrials18 = 512;
inline constexpr int kMaxFixtures18 = 8192;
inline constexpr int kMaxFrames18 = 36000;
inline constexpr long long kMaxMonteCarloCells = 64000000LL;

struct BakeResult18 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;
};

// ------------------------------------------------------------ randomness
// splitmix64 stream. Deterministic across platforms; NOT cryptographic.
class Rng18 {
public:
    explicit Rng18(std::uint64_t seed = 18) noexcept : state_(seed) {}
    [[nodiscard]] std::uint64_t nextU64() noexcept;
    [[nodiscard]] double uniform01() noexcept;              // [0,1)
    [[nodiscard]] double uniform(double lo, double hi) noexcept;
    [[nodiscard]] int uniformInt(int lo, int hi) noexcept;  // inclusive
    [[nodiscard]] bool bernoulli(double p) noexcept;
    [[nodiscard]] double gaussian(double mean = 0.0, double sigma = 1.0) noexcept;
    [[nodiscard]] double exponential(double rate) noexcept; // mean 1/rate
    [[nodiscard]] int poisson(double lambda) noexcept;      // Knuth, lambda<=64
    [[nodiscard]] int binomial(int n, double p) noexcept;
    // k distinct indices from [0,n), in draw order. k clamped to [0,n].
    [[nodiscard]] std::vector<int> sampleDistinct(int n, int k);
    // Index chosen with probability proportional to weights (negatives
    // treated as 0; all-zero -> -1).
    [[nodiscard]] int weightedChoice(std::span<const double> weights) noexcept;
    void shuffle(std::span<int> v) noexcept;
private:
    std::uint64_t state_;
    double spare_ = 0.0;
    bool hasSpare_ = false;
};

// ------------------------------------------------------------ statistics
struct Stats18 {
    int n = 0;
    double mean = 0, var = 0, std = 0;   // population variance
    double min = 0, max = 0;
    double p05 = 0, median = 0, p95 = 0;
};
// Non-finite values are skipped. Empty -> n=0, all zeros.
[[nodiscard]] Stats18 summarise18(std::span<const double> values);
// Linear-interpolation quantile (type 7). q clamped to [0,1].
[[nodiscard]] double quantile18(std::span<const double> values, double q);
[[nodiscard]] double trimmedMean18(std::span<const double> values,
                                   double trimFraction01);
[[nodiscard]] double mad18(std::span<const double> values);  // median abs dev
// Pearson correlation over finite pairs; 0 if degenerate.
[[nodiscard]] double correlation18(std::span<const double> a,
                                   std::span<const double> b) noexcept;
// Spearman rank correlation (average ranks on ties).
[[nodiscard]] double spearman18(std::span<const double> a,
                                std::span<const double> b);
// Mean of the worst ceil(alpha*n) values. higherIsBetter=true means the
// worst are the SMALLEST (scores); false means worst are the LARGEST
// (errors). alpha clamped to (0,1].
[[nodiscard]] double cvar18(std::span<const double> values, double alpha01,
                            bool higherIsBetter = true);
// Risk-averse score: mean - lambda*std (population). lambda>=0.
[[nodiscard]] double robustScore18(std::span<const double> values,
                                   double lambda) noexcept;

struct RobustChoice18 {
    int robustIndex = -1;  // best mean-lambda*std
    int meanIndex = -1;    // best plain mean
    int worstIndex = -1;   // best worst-case (maximin)
    double robustScore = 0;
};
// candidates[i] = scores of candidate i across scenarios (higher=better).
[[nodiscard]] RobustChoice18 chooseRobust(
    const std::vector<std::vector<double>>& candidates, double lambda);

// ------------------------------------------------------------ fault model
enum class FaultKind18 {
    Dropout,      // dimmer/RGB forced to 0 (dead fixture)
    Stuck,        // all attributes frozen at the pre-fault frame
    Dimmed,       // dimmer/RGB scaled by (1-severity)
    Flicker,      // seeded per-frame gate: dark with prob. severity
    ColourShift,  // RGB rotated toward channel permutation by severity
    Lag,          // fixture delayed by lagFrames
    Noise         // gaussian noise sigma=0.25*severity on dimmer/RGB
};
[[nodiscard]] std::string_view faultKindName(FaultKind18 k) noexcept;
[[nodiscard]] bool faultKindFromName(std::string_view name,
                                     FaultKind18& out) noexcept;

struct Fault18 {
    int fixture = 0;
    FaultKind18 kind = FaultKind18::Dropout;
    int startFrame = 0;
    int durationFrames = -1;    // -1 = until end of bake
    double severity01 = 1.0;
    int lagFrames = 0;          // Lag only
    std::uint64_t seed = 0;     // Flicker/Noise stream seed
    bool operator==(const Fault18&) const = default;
};
struct FaultPlan18 {
    std::string name = "Fault plan";
    std::vector<Fault18> faults;
    bool operator==(const FaultPlan18&) const = default;
};
// fixtureCount/frameCount <0 skips the range check for that dimension.
[[nodiscard]] std::vector<Issue> validateFaultPlan(const FaultPlan18& plan,
                                                   int fixtureCount = -1,
                                                   int frameCount = -1);
[[nodiscard]] bool faultActiveAt(const Fault18& f, int frame) noexcept;
// Apply a fault plan to a copy of the bake. NaN cells stay NaN. Pan/tilt
// are only touched by Stuck/Lag (a dead fixture still points somewhere).
// Invalid plan or empty bake -> ok=false, baked empty.
[[nodiscard]] BakeResult18 applyFaults(const fx9::BakedShow9& baked,
                                       const FaultPlan18& plan);
// Seeded random plan: Poisson(expectedFaults) faults on distinct
// fixtures, random kind (dropoutShare01 of them dropouts), random start
// in the first half, lasting to the end, severity in [sevMin,sevMax].
[[nodiscard]] FaultPlan18 randomFaultPlan(int fixtureCount, int frameCount,
                                          double expectedFaults,
                                          std::uint64_t seed,
                                          double dropoutShare01 = 0.6,
                                          double severityMin = 0.5,
                                          double severityMax = 1.0);

// ------------------------------------------------------ degradation metrics
struct BakeDistance18 {
    bool comparable = false;   // same shape/attributes
    double rms = 0, meanAbs = 0, maxAbs = 0;
    double fluxRatio = 1.0;    // dimmer sum b / dimmer sum a (1 if a dark)
    long long comparedCells = 0;  // cells finite in both
    std::vector<std::pair<AttributeId, double>> perAttrRms;  // sorted by attr
};
[[nodiscard]] BakeDistance18 bakeDistance(const fx9::BakedShow9& a,
                                          const fx9::BakedShow9& b);
// Monotonic 0..1 quality-loss score from RMS: rms/(rms+0.1).
[[nodiscard]] double degradationScore01(double rms) noexcept;
// Dimmer-weighted centroid of one frame. False if no dimmer column, no
// layout match, or total flux ~0.
[[nodiscard]] bool fluxCentroid(const fx9::BakedShow9& baked,
                                const Layout13& layout, int frame,
                                Vec3& out) noexcept;
struct CentroidShift18 {
    int framesCompared = 0;
    double meanShiftM = 0, maxShiftM = 0;
};
[[nodiscard]] CentroidShift18 centroidShift(const fx9::BakedShow9& a,
                                            const fx9::BakedShow9& b,
                                            const Layout13& layout);

// ------------------------------------------------------------ compensation
struct CompensationConfig18 {
    int neighbours = 4;          // k nearest alive fixtures per dead one
    double distancePower = 2.0;  // weight = 1/(d+0.05)^power
    double maxBoost01 = 1.0;     // cap on added dimmer per neighbour/frame
    bool preserveColour = true;  // also redistribute dead RGB
    int rampFrames = 0;          // degraded render: compensation fade-in
    bool operator==(const CompensationConfig18&) const = default;
};
[[nodiscard]] std::vector<Issue> validateCompensation(
    const CompensationConfig18& c);

struct CompensationReport18 {
    bool ok = false;
    int deadCount = 0;
    double lostFlux = 0;         // sum of dead dimmer over frames
    double recoveredFlux = 0;    // sum actually added to neighbours
    double recoveredFraction = 1.0;  // 1 when nothing was lost
    double maxBoostApplied = 0;
    double centroidShiftBeforeM = -1;  // vs original, -1 = not measurable
    double centroidShiftAfterM = -1;
};
// Zero the dead fixtures and redistribute their dimmer (and RGB) to the
// k nearest alive neighbours by inverse-distance weights, water-filling
// around the dimmer<=1 headroom and maxBoost01 caps. Total flux is
// conserved exactly when headroom allows. Invalid input -> copy unchanged
// with report.ok=false. No dead fixtures -> identity, recovered=1.
[[nodiscard]] fx9::BakedShow9 compensateDropout(
    const fx9::BakedShow9& baked, const Layout13& layout,
    std::span<const int> dead, const CompensationConfig18& cfg,
    CompensationReport18* report = nullptr);

enum class RampCurve18 { Linear, Smooth, Exponential };
[[nodiscard]] std::string_view rampCurveName(RampCurve18 c) noexcept;
[[nodiscard]] bool rampCurveFromName(std::string_view name,
                                     RampCurve18& out) noexcept;
// 0 at framesSince<=0, 1 at framesSince>=rampFrames (rampFrames<=0 -> 1).
[[nodiscard]] double recoveryRamp01(int framesSince, int rampFrames,
                                   RampCurve18 curve = RampCurve18::Smooth) noexcept;

struct DegradedResult18 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;
    CompensationReport18 compensation;
};
// Full degraded render: apply every fault, then compensate the fixtures
// that are dropout-dead in each frame, fading compensation in over
// cfg.rampFrames after each dropout starts (no visible pop).
[[nodiscard]] DegradedResult18 renderDegradedBake(
    const fx9::BakedShow9& baked, const Layout13& layout,
    const FaultPlan18& plan, const CompensationConfig18& cfg);

// ------------------------------------------------------------ Monte Carlo
struct MonteCarloConfig18 {
    int trials = 64;
    std::uint64_t seed = 18;
    double faultProbPerFixture = 0.05;  // Bernoulli per fixture per trial
    double dropoutShare01 = 0.6;
    double severityMin = 0.5, severityMax = 1.0;
    bool compensate = true;
    CompensationConfig18 compensation;
    double qualityRmsThreshold = 0.05;  // pass = trial RMS <= threshold
    bool operator==(const MonteCarloConfig18&) const = default;
};
[[nodiscard]] std::vector<Issue> validateMonteCarlo(
    const MonteCarloConfig18& c);
struct MonteCarloReport18 {
    bool ok = false;
    int trials = 0;
    Stats18 rms;               // cell RMS vs original per trial (see the
                               // rmsComp note: compensation trades cell
                               // deviation for flux/centroid recovery)
    Stats18 fluxRatio;
    Stats18 recoveredFraction; // 1 in trials with no dropout loss
    double passFraction = 0;
    double meanFaultyFixtures = 0;
    int worstTrial = -1;
    double worstRms = 0;
};
// Seeded Monte-Carlo audit. Deterministic for a given seed. Caps are
// validated (trials, total cells), never silently clamped.
[[nodiscard]] MonteCarloReport18 runMonteCarlo(const fx9::BakedShow9& baked,
                                               const Layout13& layout,
                                               const MonteCarloConfig18& cfg);

// ------------------------------------------------------------- criticality
struct Criticality18 {
    int fixture = 0;
    double rmsNoComp = 0;       // degradation if this fixture dies alone
    // ...with neighbour compensation. NOTE: cell-wise RMS can never
    // improve by boosting neighbours (the dead cells still differ), so
    // rmsComp >= rmsNoComp always; compensation's win is flux/centroid
    // preservation, measured by recoveredFraction and centroid shift.
    double rmsComp = 0;
    double fluxShare01 = 0;     // share of total dimmer flux
    double recoveredFraction = 1.0;
};
// Leave-one-out criticality for every fixture, sorted by rmsNoComp
// descending (ties: lower fixture index first). Exact: rmsNoComp is
// computed from per-fixture energy, rmsComp from the same allocation
// core compensateDropout uses — both proven against brute force in tests.
[[nodiscard]] std::vector<Criticality18> fixtureCriticality(
    const fx9::BakedShow9& baked, const Layout13& layout,
    const CompensationConfig18& cfg);

// -------------------------------------------------------------- sensitivity
using Objective18 = std::function<double(std::span<const double>)>;
struct ParamRange18 {
    double lo = 0, hi = 1;
    bool operator==(const ParamRange18&) const = default;
};
struct MorrisResult18 {
    double mu = 0;      // mean elementary effect (per unit-cube step)
    double muStar = 0;  // mean |effect| — overall influence
    double sigma = 0;   // std of effects — nonlinearity / interaction
};
// Morris elementary-effects screening on the unit cube (4 levels,
// delta=2/3), parameters mapped through ranges. Empty on invalid input.
[[nodiscard]] std::vector<MorrisResult18> morrisScreening(
    const Objective18& objective, std::span<const ParamRange18> ranges,
    int trajectories, std::uint64_t seed);
// Saltelli/Jansen first-order Sobol indices S_i (variance share).
// samples = base sample size N (cost N*(d+2) evaluations).
[[nodiscard]] std::vector<double> sobolFirstOrder(
    const Objective18& objective, std::span<const ParamRange18> ranges,
    int samples, std::uint64_t seed);

// ------------------------------------------------- redundancy & reliability
struct CoverageReport18 {
    int targets = 0;
    double meanCoverage = 0;   // alive fixtures within radius, per target
    int minCoverage = 0;
    double fracAtLeast1 = 0, fracAtLeast2 = 0, fracAtLeast3 = 0;
    int worstTarget = -1;
};
[[nodiscard]] CoverageReport18 coverageAudit(const Layout13& layout,
                                             std::span<const Vec3> targets,
                                             double radiusM,
                                             std::span<const int> dead = {});
struct SparePlan18 {
    std::vector<int> chosen;               // candidate indices, pick order
    std::vector<double> coveredAfterEach;  // covered-target fraction
};
// Greedy maximum coverage: repeatedly pick the candidate position that
// covers the most still-uncovered targets (ties: lowest index). Existing
// layout fixtures (minus dead) count as already covering.
[[nodiscard]] SparePlan18 greedySparePlacement(
    const Layout13& layout, std::span<const Vec3> candidates,
    std::span<const Vec3> targets, double radiusM, int maxSpares,
    std::span<const int> dead = {});

[[nodiscard]] double seriesReliability(std::span<const double> p) noexcept;
[[nodiscard]] double parallelReliability(std::span<const double> p) noexcept;
[[nodiscard]] double binomialPmf18(int n, int k, double p) noexcept;
// P(at least k of n identical units work), each with probability p.
[[nodiscard]] double kOutOfNReliability(int n, int k, double p) noexcept;
[[nodiscard]] double availability18(double mtbfHours, double mttrHours) noexcept;
// 1 - exp(-rate*hours): P(at least one failure) for a Poisson process.
[[nodiscard]] double failureProb18(double ratePerHour, double hours) noexcept;

// ------------------------------------------------------- adaptive control
// Flux feedback controller: output master scale around feedforward 1,
// PID on (target-measured), clamped output, conditional-integration
// anti-windup. The caller multiplies dimmers by the returned scale.
class FluxController18 {
public:
    double kp = 0.8, ki = 0.5, kd = 0.0;
    double outMin = 0.0, outMax = 2.0;
    double integralLimit = 2.0;
    [[nodiscard]] double step(double target, double measured,
                              double dtSec) noexcept;
    void reset() noexcept;
    [[nodiscard]] double integral() const noexcept { return integral_; }
private:
    double integral_ = 0, prevError_ = 0;
    bool hasPrev_ = false;
};

// ---------------------------------------------------- degradation governor
enum class DegradationLevel18 {
    Full,          // no meaningful degradation
    Compensated,   // faults present, compensation holding quality
    Reduced,       // visible loss: simplify effects
    Minimal,       // survival look only
    SafeBlackout   // quality collapsed: go dark rather than ugly/unsafe
};
[[nodiscard]] std::string_view degradationLevelName(DegradationLevel18 l) noexcept;
[[nodiscard]] bool degradationLevelFromName(std::string_view name,
                                            DegradationLevel18& out) noexcept;
struct DegradationPolicy18 {
    double rmsCompensated = 0.02;
    double rmsReduced = 0.06;
    double rmsMinimal = 0.15;
    double rmsBlackout = 0.35;
    double deadFracReduced = 0.15;
    double deadFracMinimal = 0.40;
    double deadFracBlackout = 0.75;
    bool operator==(const DegradationPolicy18&) const = default;
};
[[nodiscard]] std::vector<Issue> validatePolicy(const DegradationPolicy18& p);
// Instantaneous level from metrics (worse of the RMS and dead-fraction
// criteria wins).
[[nodiscard]] DegradationLevel18 assessDegradation(
    double rms, double deadFraction01, const DegradationPolicy18& policy) noexcept;
// Hysteresis governor: downgrades apply immediately, upgrades require
// holdFrames consecutive better assessments and climb one level at a
// time — a flickering fault cannot make the show mode flap.
class DegradationGovernor18 {
public:
    DegradationPolicy18 policy;
    int holdFrames = 30;
    [[nodiscard]] DegradationLevel18 update(double rms,
                                            double deadFraction01) noexcept;
    [[nodiscard]] DegradationLevel18 level() const noexcept { return level_; }
    [[nodiscard]] int transitions() const noexcept { return transitions_; }
    void reset() noexcept;
private:
    DegradationLevel18 level_ = DegradationLevel18::Full;
    int betterStreak_ = 0;
    int transitions_ = 0;
};

// ------------------------------------------------------- presets/text/AI
struct RobustnessConfig18 {
    std::string name = "Robustness";
    MonteCarloConfig18 monteCarlo;
    DegradationPolicy18 policy;
    bool operator==(const RobustnessConfig18&) const = default;
};
[[nodiscard]] std::vector<RobustnessConfig18> robustnessPresets();
[[nodiscard]] bool robustnessPresetByName(std::string_view name,
                                          RobustnessConfig18& out);
// Atomic line-based interchange (output untouched on parse error).
[[nodiscard]] std::string robustnessToText(const RobustnessConfig18& c);
[[nodiscard]] bool robustnessFromText(std::string_view text,
                                      RobustnessConfig18& out,
                                      std::vector<Issue>* issues = nullptr);
[[nodiscard]] std::string faultPlanToText(const FaultPlan18& plan);
[[nodiscard]] bool faultPlanFromText(std::string_view text, FaultPlan18& out,
                                     std::vector<Issue>* issues = nullptr);

struct RobustnessSuggestion18 {
    std::string presetName;
    RobustnessConfig18 config;  // candidate; preview before applying
    double confidence = 0;      // 0..1, teach-biased
    std::string rationale;
};
// Offline deterministic intent mapping (EN + IT keywords). Returns a
// candidate only — applying it stays a validated, undoable caller act.
[[nodiscard]] RobustnessSuggestion18 suggestRobustness(
    std::string_view intent, int fixtureCount,
    const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explainMonteCarlo(const MonteCarloReport18& r);
[[nodiscard]] std::string explainCriticality(
    std::span<const Criticality18> ranked, int topN = 5);
[[nodiscard]] std::string explainCoverage(const CoverageReport18& r);
[[nodiscard]] std::string explainDegradation(DegradationLevel18 level,
                                             double rms,
                                             double deadFraction01);

} // namespace lumen::fx18
