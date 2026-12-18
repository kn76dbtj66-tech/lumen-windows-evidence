#pragma once
// LUMEN play17: playback depth, seventeenth layer.
//
// Above playback2 (runtime) and play2..play16 (editing; pages/follow;
// mark/timecode/guard; timeline/blind/limiter; audit/trajectory;
// chase/surgery/search/energy; renumber/morph/cluster; merge3/trigger-
// graph/quantize/load/preset-mining; remap/dedup/workload/thinning;
// operator-error/flash/rehearsal/compression/reorder/CPM; jump-matrix/
// block/Monte-Carlo/PCA/paging/Merkle/motifs; sections/information/
// MST/alignment/layout/curves/choreography/intervals; periodicity/
// Markov/thermal/clock/Kalman/HMM/Fiedler/prep; wavelet/changepoints/
// cross-correlation/centrality/knapsack/assignment/survival/AR;
// isotonic/GMM/Lomb-Scargle/min-cost-flow/set-cover/beta/PID/LP).
// play17 adds the warping / non-negative-mixing / Gaussian-process /
// sequential-decision / queueing / optimal-transport / ordinal-
// complexity / drift-alarm depth those layers leave out, without
// duplicating their models and without any DMX/physical output
// (demo-mode safe). Everything is a pure function of its inputs --
// plans and reports for the caller / AI read+preview hooks, never a
// direct mutation of a live engine:
//
//   * Banded DTW: elastic alignment of two stacks' settled intensity
//     traces (same build at a different tempo?) with a Sakoe-Chiba
//     band, warping path and compression statistics. Unlike play13's
//     Needleman-Wunsch over whole looks, this warps a continuous
//     trace and never inserts/deletes cues.
//   * NNLS: Lawson-Hanson non-negative least squares -- mix preset /
//     executor contributions (weights >= 0) to hit a target look as
//     closely as physics allows, with the KKT gradient certificate.
//     Unlike play16's LP, this is a least-squares projection onto a
//     cone, not a linear objective over a polytope.
//   * Gaussian-process regression: RBF-kernel posterior over timed
//     intensity samples with predictive uncertainty and the log
//     marginal likelihood -- where is the trace known, where is the
//     model merely guessing? (play15's AR forecast extrapolates;
//     this interpolates with calibrated variance.)
//   * MDP value iteration: discounted optimal operator policy
//     (GO / wait / blackout / ...) over a caller-supplied stochastic
//     model, Bellman residual reported and the extracted policy
//     re-evaluated exactly by linear solve. play14's Markov model
//     describes; this prescribes.
//   * Erlang-C queue: M/M/c waiting analysis for GO demand against
//     c operators/executors -- probability of waiting, mean queue,
//     service level, and how many servers a target service level
//     needs. Analytic steady state, complementing play11's
//     deterministic contention forecast.
//   * Wasserstein distance: exact 1-D optimal transport (W1 and W2)
//     between two empirical distributions (e.g. intensity or dwell
//     samples of two stacks), split into mean-shift vs shape change,
//     with a quantile-shift table.
//   * Permutation entropy: Bandt-Pompe ordinal-pattern entropy of
//     the settled intensity trace (plus the variance-weighted
//     variant) -- temporal complexity that is invariant to monotone
//     rescaling, unlike play13's value entropy.
//   * CUSUM: two-sided cumulative-sum drift alarm on a residual
//     stream (GO timing error, intensity deviation) with optional
//     baseline estimation, alarm list and the Siegmund ARL0
//     approximation labelled as such. Sequential detection, unlike
//     play15's offline changepoints.
#include <cstddef>
#include <string>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play17 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::ValueMap;

// ---------------------------------------------------------------- banded DTW
struct DtwOptions {
    int bandRadius = -1;      // <0 = unrestricted; else |i-j| <= radius
    bool squaredCost = false; // local cost |a-b|^2 instead of |a-b|
};

struct DtwStep {
    int i = 0, j = 0;  // indices into trace A / trace B
};

struct DtwReport {
    bool valid = false;     // inputs well-formed
    bool feasible = false;  // a warping path exists inside the band
    std::string error;
    std::vector<double> traceA, traceB;  // settled mean intensity
    double distance = 0.0;               // summed local cost on the path
    double distancePerStep = 0.0;        // distance / path length
    double distancePerCue = 0.0;         // distance / (n + m)
    std::vector<DtwStep> path;           // start (0,0) .. (n-1,m-1)
    double diagonalFraction = 0.0;       // share of diagonal steps
    int maxDeviation = 0;                // max |i-j| on the path
    double meanDeviation = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Classic DTW dynamic program over the settled mean-intensity traces
// (tracking/block applied, absent intensity = 0, all-parameter
// fallback warned). Steps (1,0), (0,1), (1,1); backtrack ties prefer
// diagonal, then (1,0), then (0,1), so the path is deterministic.
// Each trace is capped at 2000 cues.
DtwReport alignTracesDtw(const Sequence& a, const Sequence& b,
                         const DtwOptions& opts = {});

// ---------------------------------------------------------------------- NNLS
struct NnlsProblem {
    // Minimise ||A x - b||^2 subject to x >= 0. A is row-major:
    // matrix[row][col], one row per parameter, one column per preset.
    std::vector<std::vector<double>> matrix;
    std::vector<double> target;
    std::vector<std::string> columnNames;  // optional, one per column
};

struct NnlsReport {
    bool valid = false;
    std::string error;
    std::vector<double> x;         // >= 0 weights, one per column
    std::vector<double> residual;  // target - A x, one per row
    double residualNorm = 0.0;
    double objective = 0.0;  // 0.5 * residualNorm^2
    std::vector<int> activeIndices;  // columns with x > 1e-12
    // Gradient of 0.5||Ax-b||^2 is -gradient below, where
    // gradient = A^T (b - A x): at the optimum gradient_j ~= 0 for
    // active j and gradient_j <= 0 for inactive j (KKT).
    std::vector<double> gradient;
    double kktViolation = 0.0;  // max KKT residual, ~0 at the optimum
    int iterations = 0;         // outer active-set iterations
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Lawson-Hanson active-set NNLS; passive-set least squares are solved
// by Householder QR (no normal equations, so collinear presets do not
// square the condition number). Capped at 200 rows / 200 columns.
NnlsReport solveNnls(const NnlsProblem& problem);

// ---------------------------------------------------------- Gaussian process
struct GpSample {
    double x = 0.0;  // cue index, seconds, ... any consistent unit
    double y = 0.0;
};

struct GpOptions {
    double lengthScale = 1.0;     // RBF length scale, > 0 (x units)
    double signalVariance = 1.0;  // > 0
    double noiseVariance = 1e-6;  // >= 0
    double priorMean = 0.0;       // used unless estimateMean
    bool estimateMean = false;    // prior mean = sample mean of y
    std::vector<double> predictX; // up to 1000 query points
};

struct GpReport {
    bool valid = false;
    std::string error;
    double priorMeanUsed = 0.0;
    double logMarginalLikelihood = 0.0;
    double jitterUsed = 0.0;  // extra diagonal added for Cholesky
    std::vector<double> predictiveMean;      // aligned with predictX
    std::vector<double> predictiveVariance;  // latent f variance, >= 0
    std::vector<double> predictiveStdDev;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Exact GP regression, RBF kernel k(x,x') = signalVariance *
// exp(-(x-x')^2 / (2 lengthScale^2)), Cholesky solve with escalating
// jitter (reported, never silent). Training set capped at 300 samples
// (the exact solve is O(n^3)).
GpReport fitGaussianProcess(const std::vector<GpSample>& samples,
                            const GpOptions& opts = {});

// ----------------------------------------------------------------------- MDP
struct MdpTransition {
    int from = 0;
    int action = 0;  // caller-defined action id, >= 0
    int to = 0;
    double probability = 0.0;  // rows (from,action) must sum to 1
    double reward = 0.0;       // immediate reward of this transition
};

struct MdpProblem {
    int stateCount = 0;                     // 1..500
    std::vector<MdpTransition> transitions; // every state needs an action
    double discount = 0.95;                 // in [0, 1)
    double tolerance = 1e-10;               // Bellman residual target, > 0
    int maxIterations = 100000;             // value-iteration sweeps
};

struct MdpActionValue {
    int action = 0;
    double qValue = 0.0;
};

struct MdpReport {
    bool valid = false;
    std::string error;
    std::vector<double> values;  // optimal value per state
    std::vector<int> policy;     // optimal action per state (ties: lowest)
    // Q values per state, sorted by action id.
    std::vector<std::vector<MdpActionValue>> actionValues;
    // Exact value of the extracted policy by linear solve; equals
    // `values` up to the Bellman residual when converged.
    std::vector<double> policyValues;
    double bellmanResidual = 0.0;  // max |T V - V| after the last sweep
    int iterations = 0;
    bool converged = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Discounted value iteration (in-place Gauss-Seidel sweeps in state
// order, deterministic). Probability rows that miss 1 by more than
// 1e-6 are rejected; smaller misses are renormalised with a warning.
MdpReport solveMdp(const MdpProblem& problem);

// ------------------------------------------------------------- Erlang-C queue
struct QueueOptions {
    double waitThreshold = 0.0;  // seconds; service level measured here
    // If > 0, also find the smallest server count whose
    // P(wait > waitThreshold) <= this target (search capped, warned).
    double targetProbWaitExceeds = 0.0;
};

struct QueueReport {
    bool valid = false;   // inputs well-formed
    bool stable = false;  // utilisation < 1 (else no steady state)
    std::string error;
    double offeredLoad = 0.0;   // Erlangs, lambda / mu
    double utilization = 0.0;   // lambda / (c mu); >= 1 when unstable
    double probWait = -1.0;     // Erlang C: P(an arrival must queue)
    double meanWaitQueue = -1.0;    // Wq, seconds in queue
    double meanQueueLength = -1.0;  // Lq = lambda Wq
    double meanSojourn = -1.0;      // W = Wq + 1/mu
    double meanInSystem = -1.0;     // L = lambda W
    // P(wait > waitThreshold) and its complement, the service level.
    double probWaitExceeds = -1.0;
    double serviceLevel = -1.0;
    int recommendedServers = -1;  // -1 = not requested / not found
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// M/M/c steady state: Poisson arrivals at arrivalRate, exponential
// service at serviceRate per server, c servers, FCFS, infinite queue.
// Erlang B by the stable recursion, Erlang C from it. An unstable
// queue reports stable=false and -1 metrics instead of infinities.
QueueReport analyzeOperatorQueue(double arrivalRate, double serviceRate,
                                 int servers, const QueueOptions& opts = {});

// --------------------------------------------------------------- Wasserstein
struct QuantileShift {
    double probability = 0.0;  // in (0, 1)
    double quantileA = 0.0, quantileB = 0.0;  // empirical quantiles
    double shift = 0.0;                        // quantileB - quantileA
};

struct WassersteinReport {
    bool valid = false;
    std::string error;
    double w1 = 0.0;  // exact W1 between the empirical distributions
    double w2 = 0.0;  // exact W2 (sqrt of the integrated squared gap)
    double meanA = 0.0, meanB = 0.0, meanShift = 0.0;  // meanB - meanA
    double stdDevA = 0.0, stdDevB = 0.0;               // population sd
    // W1 after removing the mean shift: pure shape change. w1 is at
    // least |meanShift|, with equality for a pure translation.
    double centeredW1 = 0.0;
    std::vector<QuantileShift> quantileShifts;  // deciles 0.1 .. 0.9
    int sampleCountA = 0, sampleCountB = 0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Exact 1-D optimal transport between two empirical samples: W1 by
// integrating |F_A - F_B|, W2 by integrating the squared quantile
// gap over the merged breakpoint grid. No binning, no approximation.
WassersteinReport analyzeWasserstein(const std::vector<double>& samplesA,
                                     const std::vector<double>& samplesB);

// -------------------------------------------------------- permutation entropy
struct PermEntropyOptions {
    int order = 3;  // embedding dimension m, 2..7
    int delay = 1;  // embedding delay in cues, >= 1
};

struct OrdinalPattern {
    std::vector<int> permutation;  // ranks of the window, e.g. {0,2,1}
    long long count = 0;
    double probability = 0.0;
};

struct PermEntropyReport {
    bool valid = false;
    std::string error;
    std::vector<double> trace;  // settled mean intensity
    int windowCount = 0;
    int possiblePatterns = 0;   // order!
    int observedPatterns = 0;
    int missingPatterns = 0;    // forbidden / unobserved patterns
    double entropy = 0.0;           // nats
    double normalizedEntropy = 0.0; // entropy / ln(order!), in [0,1]
    // Variance-weighted permutation entropy (windows weighted by
    // their population variance), same normalisation.
    double weightedEntropy = 0.0;
    double weightedNormalizedEntropy = 0.0;
    double tieFraction = 0.0;  // windows containing an exact tie
    std::vector<OrdinalPattern> patterns;  // by count desc, then lex
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Bandt-Pompe permutation entropy of the settled intensity trace.
// Ties inside a window are broken by position (earlier = smaller
// rank) and the tie fraction is reported, so a flat trace reads as
// one pattern with tieFraction 1 rather than fake complexity.
PermEntropyReport analyzePermutationEntropy(
    const Sequence& seq, const PermEntropyOptions& opts = {});

// --------------------------------------------------------------------- CUSUM
struct CusumOptions {
    double targetMean = 0.0;  // in-control mean (unless baselineCount)
    double sigma = 1.0;       // in-control sd, > 0 (unless baseline)
    // If >= 2, estimate mean/sigma from the first baselineCount
    // samples (sample sd) and start monitoring after them.
    int baselineCount = 0;
    double slack = 0.5;      // reference value k, in sigma units, >= 0
    double threshold = 5.0;  // decision interval h, in sigma units, > 0
    bool resetAfterAlarm = true;  // zero both sums after an alarm
};

struct CusumAlarm {
    int index = 0;        // sample index that crossed the threshold
    int direction = 0;    // +1 upward drift, -1 downward
    double statistic = 0.0;  // signed CUSUM value at the alarm
};

struct CusumReport {
    bool valid = false;
    std::string error;
    double meanUsed = 0.0, sigmaUsed = 0.0;
    int monitoredFrom = 0;  // first monitored sample index
    // CUSUM paths aligned with the input; 0 during the baseline.
    // upper >= 0, lower <= 0.
    std::vector<double> upper, lower;
    std::vector<CusumAlarm> alarms;
    int firstAlarmIndex = -1;  // -1 = no alarm
    double maxUpper = 0.0, maxLowerMagnitude = 0.0;
    // Siegmund approximation of the in-control average run length
    // (two-sided), labelled approximate: it assumes iid normal data.
    double approxArl0 = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Two-sided tabular CUSUM on standardised residuals z:
// S+ = max(0, S+ + z - k), S- = min(0, S- + z + k); alarm when
// S+ > h or S- < -h. Tuned (k = delta/2) it is the optimal detector
// for a sustained mean shift of delta sigma.
CusumReport analyzeCusum(const std::vector<double>& samples,
                         const CusumOptions& opts = {});

}  // namespace lumen::play17
