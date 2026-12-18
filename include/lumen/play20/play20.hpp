#pragma once
// LUMEN play20: playback depth, twentieth layer.
//
// Above playback2 (runtime) and play2..play19 (editing; pages/follow;
// mark/timecode/guard; timeline/blind/limiter; audit/trajectory;
// chase/surgery/search/energy; renumber/morph/cluster; merge3/trigger-
// graph/quantize/load/preset-mining; remap/dedup/workload/thinning;
// operator-error/flash/rehearsal/compression/reorder/CPM; jump-matrix/
// block/Monte-Carlo/PCA/paging/Merkle/motifs; sections/information/
// MST/alignment/layout/curves/choreography/intervals; periodicity/
// Markov/thermal/clock/Kalman/HMM/Fiedler/prep; wavelet/changepoints/
// cross-correlation/centrality/knapsack/assignment/survival/AR;
// isotonic/GMM/Lomb-Scargle/min-cost-flow/set-cover/beta/PID/LP;
// DTW/NNLS/GP/MDP/Erlang-C/Wasserstein/permutation-entropy/CUSUM;
// lasso/Pareto/particle-filter/Hawkes/Lempel-Ziv/recurrence/KLL/
// Reed-Solomon; conformal/UCB/Shapley/Huber/GARCH/Bloom/reservoir/
// stable-matching). play20 adds the trend+seasonal-forecast /
// binary-classifier / cardinality-sketch / frequency-sketch /
// dynamic-range-index / dependency-cycle / fuzzy-name /
// derivative-free-optimisation depth those layers leave out, without
// duplicating their models and without any DMX/physical output
// (demo-mode safe). Everything is a pure function of its inputs (the
// sketches and the Fenwick tree are copyable value state) -- plans and
// reports for the caller / AI read+preview hooks, never a direct
// mutation of a live engine:
//
//   * Holt-Winters exponential smoothing (additive trend + additive
//     seasonality, optional deterministic grid search): "the look
//     breathes with the song structure -- where is brightness heading?"
//     play15's AR forecast is a linear autoregression and play19's
//     conformal wrapper is persistence-only; neither carries an
//     explicit level/trend/seasonal decomposition. Includes a cue
//     wrapper over the settled mean-intensity trace.
//   * L2-regularised logistic regression (Newton/IRLS with step
//     halving): probability that a GO lands clean / a cue faults, from
//     operator and rig features. play16's GMM is unsupervised density,
//     play18's lasso is linear regression; neither is a calibrated
//     binary classifier with a confusion matrix.
//   * HyperLogLog: bounded-memory distinct-count estimate for cue /
//     preset / fixture name streams. play19's Bloom filter answers
//     membership, play18's KLL sketches quantiles; neither counts
//     distinct items.
//   * Count-Min sketch: bounded-memory frequency estimate (never an
//     underestimate for non-negative counts) with an explicit
//     epsilon*N error bound and heavy-hitter extraction over
//     candidates. Bloom cannot count; reservoir only samples.
//   * Fenwick tree: dynamic prefix/range sums and cumulative
//     order-statistics (find-by-cumulative) over the cue timeline --
//     "which cue crosses 60 s of accumulated fade?" -- plus a cue
//     wrapper indexing settled intensity and fade time. Earlier
//     layers recompute range aggregates from scratch.
//   * Strongly-connected components + condensation DAG (iterative
//     Kosaraju, deterministic topological order, longest dependency
//     chain): cycle audit for trigger/dependency graphs. play9's
//     trigger graph propagates; play11's CPM assumes a DAG. Neither
//     proves where the cycles are.
//   * Levenshtein edit distance with alignment traceback and fuzzy
//     cue/preset name search (UTF-8 codepoint aware). play17's DTW
//     aligns numeric traces, play12's motifs match exactly; neither
//     forgives a typo'd cue name.
//   * Nelder-Mead simplex minimisation (derivative-free, optional box
//     bounds via penalty): tune fade/master parameters against a
//     caller-supplied preview objective that has no gradient. play16's
//     LP needs linearity, play17's MDP needs a transition model.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play20 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::ValueMap;

// ------------------------------------------------------- Holt-Winters forecast
struct HoltWintersOptions {
    double alpha = 0.3;  // level smoothing, in (0,1)
    double beta = 0.1;   // trend smoothing, in [0,1]
    double gamma = 0.1;  // seasonal smoothing, in [0,1] (period >= 2)
    int period = 0;      // 0/1 = Holt linear trend, >= 2 = seasonal
    int horizon = 10;    // forecast steps, 0..1000
    // Deterministic grid search over alpha/beta/gamma in
    // {0.1,...,0.9} minimising one-step SSE (ties keep the first,
    // i.e. smallest, triple). Capped series length when enabled.
    bool gridSearch = false;
};

struct HoltWintersReport {
    bool valid = false;
    std::string error;
    int n = 0;
    int period = 0;
    double alpha = 0.0, beta = 0.0, gamma = 0.0;  // values actually used
    bool gridSearched = false;
    long long gridEvaluations = 0;
    double level = 0.0;  // final level
    double trend = 0.0;  // final trend per step
    std::vector<double> seasonal;  // final seasonal indices (period entries)
    // One-step fitted values / residuals for indices >= fittedStart
    // (the first period, or the first point, seeds the state and has
    // no honest one-step forecast).
    int fittedStart = 0;
    std::vector<double> fitted;
    std::vector<double> residuals;
    double sse = 0.0, rmse = 0.0, mae = 0.0;
    double residualStd = 0.0;
    std::vector<double> forecast;  // horizon entries
    // Crude Gaussian band forecast +/- 1.96*residualStd*sqrt(h):
    // a scale indicator, NOT a coverage guarantee (that is play19
    // conformal's job).
    std::vector<double> forecastLower, forecastUpper;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Additive Holt-Winters. Seasonal mode needs n >= 2*period (trend
// from the first two period means, level/seasonal indices from the
// deseasonalised trend line over the first period, seasonal indices
// normalised to sum zero); Holt mode needs n >= 3.
// Series capped at 1e6 points (50000 with grid search).
HoltWintersReport analyzeHoltWinters(const std::vector<double>& series,
                                     const HoltWintersOptions& opts = {});

struct CueForecastReport {
    bool valid = false;
    std::string error;
    std::vector<double> trace;      // settled mean intensity per cue
    std::vector<double> cueNumbers;
    HoltWintersReport model;
    // model.forecast clipped to the intensity range [0,1]; the raw
    // values stay in model.forecast (clipping is warned, not hidden).
    std::vector<double> forecastClipped;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Forecast the settled mean-intensity trace (tracking/block applied,
// absent intensity = 0, all-parameter fallback warned) past the end
// of the stack -- e.g. extrapolating a building finale for a preview.
CueForecastReport analyzeCueForecast(const Sequence& seq,
                                     const HoltWintersOptions& opts = {});

// -------------------------------------------------------- logistic regression
struct LogisticOptions {
    // L2 strength on slopes (not the intercept): objective is
    // mean NLL + lambda/(2n) * ||beta_slope||^2. >= 0; 0 is allowed
    // but separable data then has no finite optimum (warned).
    double lambda = 1.0;
    int maxIterations = 100;
    double tolerance = 1e-10;  // gradient-norm convergence, > 0
    double threshold = 0.5;    // classification threshold, in (0,1)
};

struct LogisticReport {
    bool valid = false;
    std::string error;
    int n = 0;
    int featureCount = 0;
    int positives = 0;
    // Raw-space model: p = sigmoid(intercept + sum coef_j * x_j).
    double intercept = 0.0;
    std::vector<double> coefficients;
    // Standardised-space model actually fitted, with the centring /
    // scaling used (zero-variance features get scale 1, coef 0).
    double standardizedIntercept = 0.0;
    std::vector<double> standardizedCoefficients;
    std::vector<double> means, scales;
    std::vector<double> probabilities;  // training-set fit
    std::vector<int> predicted;         // thresholded labels
    double logLoss = 0.0;               // mean NLL (unregularised)
    double brier = 0.0;                 // mean (p - y)^2
    double accuracy = 0.0;
    int truePositives = 0, falsePositives = 0;
    int trueNegatives = 0, falseNegatives = 0;
    double sensitivity = -1.0;  // TP/(TP+FN); -1 if undefined
    double specificity = -1.0;  // TN/(TN+FP); -1 if undefined
    double precision = -1.0;    // TP/(TP+FP); -1 if undefined
    int iterations = 0;
    bool converged = false;
    double gradientNorm = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Binary logistic regression by Newton/IRLS with step halving on the
// regularised objective. features is row-major (n rows x d columns),
// labels in {0,1}, both classes required. Caps: n <= 200000,
// d <= 64, n*d <= 4e6.
LogisticReport fitLogistic(const std::vector<std::vector<double>>& features,
                           const std::vector<int>& labels,
                           const LogisticOptions& opts = {});

// p(y=1) for one raw feature row under a fitted report; NaN when the
// report is invalid or the row width mismatches.
double predictLogisticProbability(const LogisticReport& model,
                                  const std::vector<double>& features);

// -------------------------------------------------------------- HyperLogLog
struct HyperLogLogOptions {
    int precision = 12;  // p in [4,18]; registers m = 2^p
};

// Distinct-count sketch: standard error ~1.04/sqrt(m), mergeable by
// register-wise max, deterministic hashing (FNV-1a + splitmix64
// finaliser). Copyable value state.
class HyperLogLog {
public:
    explicit HyperLogLog(const HyperLogLogOptions& opts = {});

    [[nodiscard]] bool valid() const { return precision_ >= 4; }
    [[nodiscard]] int precision() const { return precision_; }
    [[nodiscard]] std::size_t registers() const { return regs_.size(); }
    [[nodiscard]] long long insertCalls() const { return insertCalls_; }
    [[nodiscard]] std::size_t zeroRegisters() const;
    [[nodiscard]] double standardError() const;
    // Raw HLL estimate with linear-counting small-range correction.
    // (64-bit hashes need no large-range correction in practice.)
    [[nodiscard]] double estimate() const;

    // False (no state change) when invalid.
    bool add(const std::string& key);
    // Pre-hashed input (caller owns hash quality); same update rule.
    bool addHash(std::uint64_t hash);
    // Register-wise max; false unless precisions match exactly.
    bool merge(const HyperLogLog& other);
    [[nodiscard]] std::string describe() const;

private:
    int precision_ = 0;
    long long insertCalls_ = 0;
    std::vector<std::uint8_t> regs_;
};

// ------------------------------------------------------------ Count-Min sketch
struct CountMinOptions {
    double epsilon = 0.001;  // relative error target, in (0,1)
    double delta = 0.01;     // failure probability target, in (0,1)
    std::size_t width = 0;   // > 0 overrides ceil(e/epsilon)
    int depth = 0;           // > 0 overrides ceil(ln(1/delta))
};

// Frequency sketch for non-negative counts: estimate(key) >= true
// count always, and <= true + epsilon*total with probability
// >= 1-delta. Mergeable when dimensions match. Copyable value state.
class CountMinSketch {
public:
    explicit CountMinSketch(const CountMinOptions& opts = {});

    [[nodiscard]] bool valid() const { return width_ > 0 && depth_ > 0; }
    [[nodiscard]] std::size_t width() const { return width_; }
    [[nodiscard]] int depth() const { return depth_; }
    [[nodiscard]] long long totalCount() const { return total_; }
    // Effective epsilon of the actual width: e / width.
    [[nodiscard]] double effectiveEpsilon() const;
    // epsilon_effective * totalCount: the additive error bound.
    [[nodiscard]] double errorBound() const;

    // count must be > 0 (negative counts break the guarantee and are
    // rejected). False (no state change) when invalid/rejected.
    bool add(const std::string& key, long long count = 1);
    [[nodiscard]] long long estimate(const std::string& key) const;
    // Cell-wise addition; false unless width and depth match exactly.
    bool merge(const CountMinSketch& other);
    // Candidates whose estimate >= minEstimate, estimate descending,
    // ties by candidate order. (The sketch cannot enumerate its keys,
    // so heavy hitters are extracted over a caller-supplied list.)
    [[nodiscard]] std::vector<std::pair<std::string, long long>>
    heavyHitters(const std::vector<std::string>& candidates,
                 long long minEstimate) const;
    [[nodiscard]] std::string describe() const;

private:
    std::size_t width_ = 0;
    int depth_ = 0;
    long long total_ = 0;
    std::vector<long long> cells_;  // depth_ rows x width_
};

// ---------------------------------------------------------------- Fenwick tree
// Dynamic prefix sums over a fixed-size array: point update and
// prefix/range sum in O(log n), plus find-by-cumulative for
// non-negative values ("first index where the running total reaches
// X"). Copyable value state.
class FenwickTree {
public:
    FenwickTree() = default;
    explicit FenwickTree(std::size_t size);
    // Invalid (size 0) when any value is non-finite.
    static FenwickTree fromValues(const std::vector<double>& values);

    [[nodiscard]] std::size_t size() const { return values_.size(); }
    [[nodiscard]] bool valid() const { return !values_.empty(); }
    [[nodiscard]] double pointValue(std::size_t index) const;  // NaN if OOB
    [[nodiscard]] double total() const;
    // Sum of the first `count` values, count clamped to [0, size].
    [[nodiscard]] double prefixSum(std::size_t count) const;
    // Sum over [first, lastExclusive), clamped; 0 when empty/inverted.
    [[nodiscard]] double rangeSum(std::size_t first,
                                  std::size_t lastExclusive) const;

    bool add(std::size_t index, double delta);   // false if OOB/non-finite
    bool set(std::size_t index, double value);   // false if OOB/non-finite
    // Smallest index whose prefix sum (inclusive) >= target. Requires
    // all values >= 0 and 0 < target <= total; -1 otherwise.
    [[nodiscard]] long long findByCumulative(double target) const;
    [[nodiscard]] std::string describe() const;

private:
    std::vector<double> values_;
    std::vector<double> bit_;  // 1-based tree array, size n+1
};

struct CueRangeIndexReport {
    bool valid = false;
    std::string error;
    std::vector<double> cueNumbers;
    std::vector<double> meanIntensity;  // settled, per cue
    std::vector<double> fadeSeconds;    // delayIn + fadeIn, per cue
    FenwickTree intensityIndex;         // over meanIntensity
    FenwickTree fadeIndex;              // over fadeSeconds
    std::vector<std::string> warnings;
    // Mean settled intensity over cue indices [first, last] inclusive;
    // -1 when invalid / out of range.
    [[nodiscard]] double rangeMeanIntensity(std::size_t first,
                                            std::size_t last) const;
    // Accumulated fade seconds of cues [0, index); -1 when invalid.
    [[nodiscard]] double cumulativeFadeBefore(std::size_t index) const;
    [[nodiscard]] std::string describe() const;
};

// Index a sequence for O(log n) range questions (intensity mass,
// accumulated fade time, find-by-cumulative on either tree).
CueRangeIndexReport buildCueRangeIndex(const Sequence& seq);

// ------------------------------------------------- SCC / condensation / topo
struct DependencyReport {
    bool valid = false;
    std::string error;
    int nodeCount = 0;
    long long edgeCount = 0;        // input edges (with duplicates)
    long long uniqueEdgeCount = 0;  // after dedup, self-loops included
    // Components sorted by smallest member; members ascending.
    std::vector<std::vector<int>> components;
    std::vector<int> componentOf;  // per node
    int componentCount = 0;
    // Component indices that contain a cycle (size > 1 or self-loop).
    std::vector<int> cyclicComponents;
    std::vector<int> selfLoopNodes;
    bool isDag = false;  // no cyclic components
    // Deduped condensation edges (component ids), sorted.
    std::vector<std::pair<int, int>> condensationEdges;
    // Topological order of components (edge u->v: u before v),
    // smallest-available-id first for determinism.
    std::vector<int> topologicalOrder;
    // Longest path in the condensation DAG, in components, and one
    // witness chain (component ids in dependency order).
    int longestChainLength = 0;
    std::vector<int> longestChain;
    std::vector<int> sourceComponents;  // indegree 0
    std::vector<int> sinkComponents;    // outdegree 0
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Cycle audit for a directed dependency/trigger graph: iterative
// Kosaraju SCCs (no recursion-depth limit), condensation DAG,
// topological order and longest chain. Caps: 200000 nodes,
// 2000000 edges.
DependencyReport analyzeDependencies(
    int nodeCount, const std::vector<std::pair<int, int>>& edges);

// ------------------------------------------------------ Levenshtein / fuzzy
struct EditOptions {
    double insertCost = 1.0;      // > 0
    double deleteCost = 1.0;      // > 0
    double substituteCost = 1.0;  // > 0 (may exceed ins+del)
    bool caseSensitive = true;    // folding is ASCII-only when false
};

enum class EditOpKind { Keep, Substitute, Insert, Delete };
struct EditOp {
    EditOpKind kind = EditOpKind::Keep;
    std::string a;  // codepoint from the first string (empty on Insert)
    std::string b;  // codepoint from the second string (empty on Delete)
};

struct EditReport {
    bool valid = false;
    std::string error;
    double cost = 0.0;             // weighted edit distance
    int lengthA = 0, lengthB = 0;  // in UTF-8 codepoints
    // 1 - cost / max(lengthA, lengthB) clamped to [0,1] (exact for
    // unit costs; an approximation under weighted costs). 1 when
    // both strings are empty.
    double similarity = 0.0;
    std::vector<EditOp> alignment;  // traceback, in order
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Weighted Levenshtein distance over UTF-8 codepoints (invalid bytes
// count as single symbols). Caps: 10000 codepoints per side,
// 4e6 DP cells.
EditReport editDistance(const std::string& a, const std::string& b,
                        const EditOptions& opts = {});

struct FuzzyOptions {
    EditOptions edit;
    double maxCost = -1.0;  // < 0 = no cost ceiling
    int topK = 10;          // >= 1; matches kept after ranking
};

struct FuzzyMatch {
    int index = 0;  // into the candidate list
    std::string candidate;
    double cost = 0.0;
    double similarity = 0.0;
};

struct FuzzyReport {
    bool valid = false;
    std::string error;
    std::vector<FuzzyMatch> matches;  // cost ascending, ties by index
    int evaluated = 0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Rank candidate cue/preset names by edit distance to the query.
// Caps: 100000 candidates, 50e6 total DP cells.
FuzzyReport fuzzySearchNames(const std::string& query,
                             const std::vector<std::string>& candidates,
                             const FuzzyOptions& opts = {});

// -------------------------------------------------------------- Nelder-Mead
struct NelderMeadOptions {
    // Initial simplex: x0 plus step_i along each axis. steps empty =
    // initialStep on every axis; steps must be non-zero and finite.
    double initialStep = 0.5;
    std::vector<double> steps;
    int maxIterations = 1000;
    long long maxEvaluations = 10000;
    // Converged when the simplex value spread <= tolerance*(1+|best|)
    // and its diameter <= max(tolerance, 1e-12) scaled by (1+|best x|).
    double tolerance = 1e-10;
    // Optional box bounds (both empty, or both size == dimension,
    // lower <= upper). Enforced by a quadratic penalty during the
    // search; the reported best is projected into the box and
    // re-evaluated with the true objective.
    std::vector<double> lowerBounds, upperBounds;
    double boundPenalty = 1e6;  // > 0 when bounds are given
};

struct NelderMeadReport {
    bool valid = false;
    std::string error;
    std::vector<double> best;  // best point found (feasible if bounded)
    double bestValue = 0.0;    // true objective at best
    int iterations = 0;
    long long evaluations = 0;
    long long nonFiniteEvaluations = 0;  // treated as +infinity
    bool converged = false;
    bool feasible = true;  // best inside the box (true when unbounded)
    double simplexDiameter = 0.0;
    std::vector<double> bestHistory;  // best (penalised) value per iteration
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Derivative-free simplex minimisation (alpha=1, gamma=2, rho=0.5,
// sigma=0.5). The objective is a caller preview/scoring function --
// this layer never applies the result to a live engine. Dimension
// cap 64, iterations cap 100000, evaluations cap 1e6.
NelderMeadReport minimizeNelderMead(
    const std::function<double(const std::vector<double>&)>& objective,
    const std::vector<double>& x0, const NelderMeadOptions& opts = {});

}  // namespace lumen::play20
