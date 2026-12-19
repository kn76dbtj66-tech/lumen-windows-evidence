#pragma once
// LUMEN play19: playback depth, nineteenth layer.
//
// Above playback2 (runtime) and play2..play18 (editing; pages/follow;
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
// Reed-Solomon). play19 adds the distribution-free-interval /
// exploration / fair-attribution / robust-fit / volatility /
// probabilistic-membership / streaming-sample / stable-matching depth
// those layers leave out, without duplicating their models and without
// any DMX/physical output (demo-mode safe). Everything is a pure
// function of its inputs (the Bloom filter is copyable value state) --
// plans and reports for the caller / AI read+preview hooks, never a
// direct mutation of a live engine:
//
//   * Split conformal prediction: distribution-free prediction
//     intervals with a finite-sample coverage guarantee from held-out
//     calibration residuals -- no Gaussian assumption, unlike the
//     Kalman (play14) / GP (play17) / particle (play18) intervals.
//     Includes a cue wrapper: persistence forecasts of the settled
//     mean-intensity trace, calibrated on the first part of the stack.
//   * UCB1 bandit: which executor variant / preset / page layout to
//     try next when every trial costs rehearsal time -- empirical mean
//     plus an exploration bonus, unpulled arms first. play17's MDP
//     assumes a known transition model; this is model-free exploration.
//   * Exact Shapley values: fair attribution of a look's score to its
//     parameters/fixtures from the full coalition-value table, with
//     the efficiency residual as certificate. play13's parameter
//     information is pairwise; Shapley prices every interaction.
//   * Huber robust regression: IRLS line fit that down-weights
//     outlier GOs / mis-typed timecodes instead of chasing them, with
//     the OLS fit reported alongside. Distinct from play14's
//     Theil-Sen clock fit (median slope) and play18's lasso (sparsity).
//   * GARCH(1,1) volatility: conditional-variance recursion for
//     intensity-change / GO-latency series -- clustering of turbulent
//     passages, persistence, half-life and a variance term structure.
//     play15's AR forecast models the mean; this models the spread.
//   * Bloom filter: bounded-memory probabilistic membership for cue /
//     preset name sets (no false negatives, tunable false-positive
//     rate, mergeable). play18's KLL sketches quantiles, play12's
//     Merkle tree proves integrity; neither answers "seen this name?".
//   * Reservoir sampling: uniform (Algorithm R) and weighted (A-Res)
//     bounded-memory samples of an event stream whose length is not
//     known in advance, seeded and reproducible.
//   * Gale-Shapley stable matching: assign operators to executors (or
//     sequences to slots) from both sides' preference lists so no
//     unmatched pair would rather defect -- verified by an explicit
//     blocking-pair scan. play15's exact assignment minimises total
//     cost; a cheapest assignment can still be unstable.
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play19 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::ValueMap;

// ------------------------------------------------------- conformal prediction
struct ConformalOptions {
    double alpha = 0.1;  // miscoverage target, in (0,1); 0.1 -> 90% intervals
};

struct ConformalReport {
    bool valid = false;
    std::string error;
    int calibrationCount = 0;
    // Rank k = ceil((n+1)(1-alpha)) into the sorted absolute residuals;
    // k > n means the data cannot support the requested coverage and
    // the interval half-width is +infinity (flagged, never hidden).
    int quantileRank = 0;
    double halfWidth = 0.0;      // conformal quantile q (may be +inf)
    bool unbounded = false;
    std::vector<double> lower;   // per query prediction: pred - q
    std::vector<double> upper;   // per query prediction: pred + q
    // Coverage diagnostics, only when query actuals were supplied
    // (coverage = -1 otherwise).
    double coverage = -1.0;
    double meanWidth = -1.0;     // -1 when unbounded or no queries
    std::vector<int> missIndices;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Split conformal: scores s_i = |actual_i - predicted_i| on a held-out
// calibration set; q is the ceil((n+1)(1-alpha))-th smallest score, so
// [pred-q, pred+q] covers a future exchangeable actual with
// probability >= 1-alpha, distribution-free. queryActuals may be empty
// (no coverage diagnostics) or match queries in size. Caps: 1e6
// calibration points / queries.
ConformalReport analyzeConformal(const std::vector<double>& calibrationPredicted,
                                 const std::vector<double>& calibrationActual,
                                 const std::vector<double>& queries,
                                 const std::vector<double>& queryActuals = {},
                                 const ConformalOptions& opts = {});

struct CueConformalOptions {
    double alpha = 0.1;
    // Fraction of the one-step persistence residuals used for
    // calibration (the rest are the evaluated queries), in (0,1).
    double calibrationFraction = 0.5;
};

struct CueConformalReport {
    bool valid = false;
    std::string error;
    std::vector<double> trace;  // settled mean intensity
    int calibrationCount = 0;
    int queryCount = 0;
    double halfWidth = 0.0;
    bool unbounded = false;
    // Intervals for the query cues, clipped to [0,1] (intensity range).
    std::vector<double> queryCueNumbers;
    std::vector<double> lower, upper;
    double coverage = -1.0;
    std::vector<double> missCueNumbers;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// "How far can the next look's brightness stray from this one?" --
// persistence forecast pred_i = trace[i-1], split conformal over the
// residuals in cue order (exchangeability is an assumption, warned:
// a show that builds to a finale violates it). Settled values use
// tracking/block, absent intensity = 0, all-parameter fallback warned.
CueConformalReport analyzeCueConformal(const Sequence& seq,
                                       const CueConformalOptions& opts = {});

// ---------------------------------------------------------------- UCB bandit
struct BanditArm {
    std::string label;
    long long pulls = 0;       // trials so far, >= 0
    double totalReward = 0.0;  // summed reward (0 when pulls == 0)
};

struct BanditOptions {
    // Exploration coefficient: bonus = c * sqrt(ln(totalPulls)/pulls).
    // sqrt(2) is classic UCB1 for rewards in [0,1].
    double exploration = 1.4142135623730951;
};

struct BanditEntry {
    int index = 0;
    std::string label;
    long long pulls = 0;
    double mean = 0.0;        // empirical mean reward (0 if unpulled)
    double bonus = 0.0;       // exploration bonus (+inf if unpulled)
    double ucb = 0.0;         // mean + bonus (+inf if unpulled)
    double lcb = 0.0;         // mean - bonus (-inf if unpulled)
    double pullShare = 0.0;   // pulls / totalPulls
    // pulls * (best empirical mean - this mean): regret already paid
    // against the best-looking arm (an estimate, not the true regret).
    double empiricalRegret = 0.0;
};

struct BanditReport {
    bool valid = false;
    std::string error;
    std::vector<BanditEntry> entries;  // input order
    long long totalPulls = 0;
    int recommendedIndex = -1;  // highest UCB; first unpulled arm wins
    int bestMeanIndex = -1;     // highest empirical mean among pulled
    double totalEmpiricalRegret = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// UCB1 recommendation for the next trial. Rewards outside [0,1] are
// accepted but warned (the sqrt(2) bonus is calibrated for that range;
// rescale exploration). Capped at 10000 arms.
BanditReport analyzeBandit(const std::vector<BanditArm>& arms,
                           const BanditOptions& opts = {});

// ------------------------------------------------------------------- Shapley
struct ShapleyReport {
    bool valid = false;
    std::string error;
    int playerCount = 0;
    std::vector<double> values;   // Shapley value per player
    // values[i] / (v(N) - v(empty)); 0 when the denominator is 0.
    std::vector<double> shares;
    std::vector<int> ranking;     // player indices, value descending
    double grandValue = 0.0;      // v(N)
    double emptyValue = 0.0;      // v(empty)
    // sum(values) - (v(N) - v(empty)): ~0 by the efficiency axiom;
    // reported as the numerical certificate.
    double efficiencyResidual = 0.0;
    // Per player: smallest / largest marginal contribution over all
    // coalitions. A dummy player has both exactly 0.
    std::vector<double> minMarginal, maxMarginal;
    std::vector<int> dummyIndices;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Exact Shapley values from the full coalition table: coalitionValues
// has 2^n entries, index = bitmask of players present. n in 1..20
// (the enumeration is n * 2^n); names optional, one per player.
ShapleyReport analyzeShapley(const std::vector<double>& coalitionValues,
                             const std::vector<std::string>& names = {});

// ------------------------------------------------------------- Huber regression
struct HuberOptions {
    double delta = 1.345;    // Huber tuning constant in scale units, > 0
    int maxIterations = 100;
    double tolerance = 1e-12;  // coefficient-change convergence, > 0
    bool fitIntercept = true;
};

struct HuberReport {
    bool valid = false;
    std::string error;
    double slope = 0.0, intercept = 0.0;
    double olsSlope = 0.0, olsIntercept = 0.0;  // for comparison
    double scale = 0.0;  // 1.4826 * MAD of OLS residuals (noise-floored)
    std::vector<double> residuals;  // y - (intercept + slope x)
    std::vector<double> weights;    // IRLS weights in (0,1]
    std::vector<int> downweightedIndices;  // weight < 1
    double rmse = 0.0, mae = 0.0;
    double rSquared = 0.0;  // unweighted, vs mean(y); can be negative
    int iterations = 0;
    bool converged = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Huber M-estimation by iteratively reweighted least squares with a
// fixed MAD scale from the OLS start (fixed scale keeps IRLS a
// contraction; re-estimating it can oscillate). Needs >= 3 points
// (>= 2 without intercept) and non-constant x when fitting an
// intercept. Capped at 1e6 points.
HuberReport fitHuber(const std::vector<double>& x,
                     const std::vector<double>& y,
                     const HuberOptions& opts = {});

// --------------------------------------------------------------------- GARCH
struct GarchOptions {
    double omega = 0.01;  // variance intercept, > 0
    double alpha = 0.1;   // shock weight, >= 0
    double beta = 0.8;    // variance persistence weight, >= 0
    double mean = 0.0;    // series mean subtracted before squaring
    // Variance of the first observation; <= 0 = unconditional variance
    // when stationary, else the sample variance (warned).
    double initialVariance = -1.0;
    int forecastHorizon = 10;  // variance forecasts, 0..1000
};

struct GarchReport {
    bool valid = false;
    std::string error;
    std::vector<double> variances;   // conditional variance per point
    std::vector<double> stdDevs;
    std::vector<double> standardized;  // (r - mean) / stdDev
    double logLikelihood = 0.0;        // Gaussian, exact recursion
    double persistence = 0.0;          // alpha + beta
    bool stationary = false;           // persistence < 1
    double unconditionalVariance = -1.0;  // omega/(1-a-b); -1 if not
    // Steps for a variance shock to halve: ln(1/2)/ln(persistence);
    // 0 when persistence == 0, -1 when >= 1.
    double halfLife = -1.0;
    // E[variance] for the next forecastHorizon steps given the data.
    std::vector<double> forecastVariances;
    double maxStdDev = 0.0;
    int maxStdDevIndex = -1;
    double standardizedKurtosis = 0.0;  // excess kurtosis of z; ~0 if fit
    int extremeCount = 0;               // |z| > 4
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// GARCH(1,1) evaluated (not fitted) on a series: parameters are the
// caller's, the report says how well they describe the volatility
// clustering actually present. Capped at 1e6 points.
GarchReport analyzeGarch(const std::vector<double>& series,
                         const GarchOptions& opts = {});

// --------------------------------------------------------------- Bloom filter
struct BloomOptions {
    long long expectedItems = 1000;  // sizing input, >= 1
    double targetFpr = 0.01;         // in (0,1)
    std::size_t bits = 0;            // > 0 overrides the sizing formula
    int hashCount = 0;               // > 0 overrides the optimal k
};

// Probabilistic set membership: no false negatives, false positives at
// about targetFpr when expectedItems distinct keys are inserted.
// Double hashing (FNV-1a + splitmix64) -- deterministic across runs.
// Copyable value state; merging needs identical bits/hashCount.
class BloomFilter {
public:
    explicit BloomFilter(const BloomOptions& opts = {});

    [[nodiscard]] bool valid() const { return bits_ > 0 && hashCount_ > 0; }
    [[nodiscard]] std::size_t bits() const { return bits_; }
    [[nodiscard]] int hashCount() const { return hashCount_; }
    [[nodiscard]] long long insertCalls() const { return insertCalls_; }
    [[nodiscard]] std::size_t setBits() const;
    [[nodiscard]] double fillRatio() const;
    // (1 - exp(-k * insertCalls / m))^k. Duplicate inserts inflate
    // insertCalls, so this is an upper-bound estimate, warned in docs.
    [[nodiscard]] double estimatedFpr() const;
    // Distinct-item estimate from the fill: -(m/k) ln(1 - fill).
    [[nodiscard]] double estimatedItems() const;

    // False (no state change) when the filter is invalid.
    bool insert(const std::string& key);
    // True = "probably present"; false = "definitely absent".
    [[nodiscard]] bool contains(const std::string& key) const;
    // Bitwise OR; false unless bits and hashCount match exactly.
    bool merge(const BloomFilter& other);
    [[nodiscard]] std::string describe() const;

private:
    std::size_t bits_ = 0;
    int hashCount_ = 0;
    long long insertCalls_ = 0;
    std::vector<std::uint64_t> words_;
};

// --------------------------------------------------------- reservoir sampling
struct ReservoirReport {
    bool valid = false;
    std::string error;
    std::vector<long long> indices;         // reservoir order
    std::vector<long long> sortedIndices;   // ascending
    long long streamSize = 0;
    int capacity = 0;
    // k/n for the uniform sampler; -1 for the weighted sampler
    // (inclusion there is proportional to weight, not a constant).
    double inclusionProbability = -1.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Algorithm R: uniform sample of `capacity` indices from a stream of
// `streamSize` items, one pass, seeded splitmix64 (exactly
// reproducible). capacity >= streamSize returns every index (warned).
// streamSize <= 1e8, capacity 1..1e6.
ReservoirReport reservoirSampleIndices(long long streamSize, int capacity,
                                       std::uint64_t seed = 1);

// A-Res weighted reservoir: key_i = u_i^(1/w_i), keep the capacity
// largest keys -- inclusion probability proportional to weight.
// Weights must be > 0 and finite; at most 1e6 of them.
ReservoirReport weightedReservoirIndices(const std::vector<double>& weights,
                                         int capacity,
                                         std::uint64_t seed = 1);

// ------------------------------------------------------------- stable matching
struct MatchingReport {
    bool valid = false;
    std::string error;
    // proposerMatch[p] = receiver index or -1; receiverMatch inverse.
    std::vector<int> proposerMatch;
    std::vector<int> receiverMatch;
    int matchedPairs = 0;
    long long proposals = 0;  // total proposals made
    std::vector<int> unmatchedProposers;
    std::vector<int> unmatchedReceivers;
    // Pairs (p, r), not matched together, who both prefer each other
    // to their current match (unmatched counts as worst). Gale-Shapley
    // guarantees this is empty; it is computed anyway as the proof.
    std::vector<std::pair<int, int>> blockingPairs;
    bool stable = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Gale-Shapley, proposer-optimal stable matching. proposerPrefs[p] is
// p's receivers best-first (may be incomplete: unlisted = unacceptable,
// p would rather stay unmatched); receiverPrefs likewise. Sizes may
// differ. Each side capped at 2000.
MatchingReport stableMatching(
    const std::vector<std::vector<int>>& proposerPrefs,
    const std::vector<std::vector<int>>& receiverPrefs);

}  // namespace lumen::play19
