#pragma once
// LUMEN play15: playback depth, fifteenth layer.
//
// Above playback2 (runtime) and play2..play14 (editing, pages/follow,
// mark/timecode/guard, timeline/blind/limiter, audit/trajectory/
// provenance, chase/surgery/search/energy, renumber/morph/recall/
// impact/cluster/drift/grid-snap, merge3/param-split/trigger-graph/
// quantize/circuit-load/preset-mining/auto-naming, remap/library-
// dedup/GO-workload/utilization/thinning/fade-synthesis/recovery,
// operator-error/flash-audit/rehearsal/compression/reorder/CPM/
// contention, jump-matrix/block-placement/Monte-Carlo/PCA/paging/
// Merkle/loop-bridge/motifs, section-segmentation/parameter-
// information/look-MST/stack-alignment/executor-layout/curve-
// dynamics/two-hand-choreography/interval-bounds, periodicity/
// Markov/thermal/clock-fit/Kalman/HMM/Fiedler/prep-scheduling).
// play15 adds the multiscale / regime-change / lead-lag / centrality /
// exact-optimisation / reliability / forecasting depth those layers
// leave out, without duplicating their models and without any
// DMX/physical output (demo-mode safe). Everything is a pure function
// of its inputs -- plans and reports for the caller / AI read+preview
// hooks, never a direct mutation of a live engine:
//
//   * Haar wavelet: orthonormal multiscale decomposition of the
//     settled mean-intensity trace -- energy per scale, MAD/universal
//     threshold denoising, and top-k coefficient compression with an
//     exact inverse (reconstruction error is measured, not assumed).
//   * Changepoints: exact penalised dynamic-programming segmentation
//     of the multivariate settled looks (mean-shift SSE), as opposed
//     to play13's fixed-k section partition -- the penalty decides
//     how many regimes the stack actually has.
//   * Cross-correlation: lead/lag between two stacks' intensity
//     traces (main rig vs followspot / video / second desk), with a
//     stated sign convention and a rough significance threshold.
//   * Cue centrality: PageRank + Brandes betweenness on the directed
//     k-nearest-look graph -- hub looks everything resembles and
//     bridge looks that connect look families (cf. play13 MST,
//     play14 Fiedler: different questions, different answers).
//   * Knapsack: exact 0/1 selection of cues under an integer budget
//     (rehearsal minutes, encore slots, stored-value budget) with the
//     fractional-relaxation upper bound and density-greedy comparison.
//   * Exact assignment: Hungarian O(n^3) optimum for a rectangular
//     cost matrix with forbidden cells -- the proven optimum play7's
//     greedy page/slot planner explicitly does not claim -- plus a
//     alternating-cycle uniqueness margin.
//   * Survival: Kaplan-Meier with Greenwood intervals and a censored
//     Weibull MLE (shape/scale/B10 life) for fixture/executor failure
//     times -- service planning from observed lifetimes.
//   * AR forecast: autoregressive model of the intensity trace with
//     order selection (AIC/BIC on a common sample), Durand-Kerner
//     stationarity check, and h-step forecasts with psi-weight
//     prediction intervals.
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play15 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::ValueMap;

// ------------------------------------------------------------ Haar wavelet
struct WaveletOptions {
    int levels = 0;          // 0 = all log2(paddedLength) levels
    double threshold = -1.0; // <0 = universal sigma*sqrt(2 ln N)
    bool softThreshold = true;
    int keepTopK = -1;       // <0 = no top-k compression report
};

struct WaveletReport {
    bool valid = false;
    std::string error;
    std::vector<double> trace;      // settled mean intensity per cue
    int paddedLength = 0;           // power of two >= trace length
    int levelsUsed = 0;
    std::vector<double> approx;     // coarsest approximation coeffs
    // details[0] = finest scale, details.back() = coarsest scale.
    std::vector<std::vector<double>> details;
    std::vector<double> detailEnergy;  // per level, finest first
    double approxEnergy = 0.0;
    double totalEnergy = 0.0;          // sum of trace^2 (padded)
    double detailEnergyFraction = 0.0;
    double sigmaEstimate = 0.0;        // MAD of finest detail / 0.6745
    double thresholdUsed = 0.0;
    std::vector<double> denoised;      // thresholded inverse, trace length
    double reconstructionMaxError = 0.0;  // untouched inverse vs padded
    int topKKept = -1;
    std::vector<double> topKReconstruction;  // trace length, if requested
    double topKMaxError = 0.0;
    double topKEnergyFraction = 0.0;   // kept coeff energy / total
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Orthonormal Haar (a=(x+y)/sqrt2, d=(x-y)/sqrt2), so coefficient
// energy equals signal energy exactly (Parseval). A trace whose
// length is not a power of two is padded by repeating the last value
// (warned); denoised/top-k outputs are trimmed back to trace length.
// The approximation coefficients are never thresholded.
WaveletReport analyzeWavelet(const Sequence& seq,
                             const WaveletOptions& opts = {});

// ------------------------------------------------------------- changepoints
struct ChangepointOptions {
    double penaltyPerSegment = -1.0;  // <0 = d*ln(n)*sigma2 (diff-based)
    int minSegmentLength = 2;
    int maxSegments = 0;              // 0 = unlimited
};

struct ChangepointSegment {
    int startIndex = 0, endIndex = 0;  // inclusive, stack order
    double startCue = 0.0, endCue = 0.0;
    double meanIntensity = 0.0;
    double sse = 0.0;  // multivariate within-segment SSE
};

struct ChangepointReport {
    bool valid = false;
    std::string error;
    std::vector<ChangepointSegment> segments;
    std::vector<double> changepointCues;  // first cue of segments 2..
    double totalSse = 0.0;
    double singleSegmentSse = 0.0;
    double sseReductionFraction = 0.0;
    double objective = 0.0;  // totalSse + penalty * segments
    double penaltyUsed = 0.0;
    double sigma2Estimate = 0.0;  // robust first-difference scale
    int dimensions = 0;           // parameters in the settled union
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Exact optimal partitioning (dynamic programming over prefix-sum
// segment costs) minimising multivariate mean-shift SSE plus a
// per-segment penalty. Absent parameter = 0. Capped at 1000 cues
// (the DP is O(n^2 * d)); larger stacks are rejected, not sampled.
ChangepointReport detectChangepoints(const Sequence& seq,
                                     const ChangepointOptions& opts = {});

// --------------------------------------------------------- cross-correlation
struct CrossCorrOptions {
    int maxLag = 0;  // 0 = min(n,m)-1, capped at 64
};

struct CrossCorrReport {
    bool valid = false;
    std::string error;
    std::vector<double> traceA, traceB;
    std::vector<int> lags;             // -maxLag..+maxLag
    std::vector<double> correlations;  // Pearson per overlap
    int bestLag = 0;                   // max correlation, ties -> |lag| min
    double bestCorrelation = 0.0;
    double zeroLagCorrelation = 0.0;
    int overlapAtBest = 0;
    double significanceThreshold = 0.0;  // 2/sqrt(overlapAtBest)
    bool significant = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// r(lag) = Pearson(A[t], B[t+lag]) over the overlap, with per-overlap
// means. Positive bestLag therefore means B is delayed relative to A
// (A leads, B follows by bestLag cues); negative means B leads.
// Overlaps where either side is constant have undefined correlation
// and are reported as 0 (warned if that hits every lag).
CrossCorrReport analyzeCrossCorrelation(const Sequence& a, const Sequence& b,
                                        const CrossCorrOptions& opts = {});

// ------------------------------------------------------------ cue centrality
struct CentralityOptions {
    int kNeighbors = 3;        // directed edges per cue, 1..n-1
    double damping = 0.85;     // PageRank damping in (0,1)
    double tolerance = 1e-12;  // PageRank L1 convergence
    int maxIterations = 1000;
};

struct CueCentrality {
    double cue = 0.0;
    double pageRank = 0.0;
    double betweenness = 0.0;  // normalised by (n-1)(n-2), directed
    int inDegree = 0, outDegree = 0;
    double meanNeighborDeviation = 0.0;
};

struct CentralityReport {
    bool valid = false;
    std::string error;
    std::vector<CueCentrality> cues;  // stack order
    double topPageRankCue = 0.0;
    double topBetweennessCue = 0.0;
    int edgeCount = 0;
    double meanEdgeDeviation = 0.0;
    int iterations = 0;
    bool converged = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Edge i->j when look j is among cue i's k nearest settled looks
// (mean absolute deviation over the parameter union, ties to the
// earlier cue). PageRank by power iteration; betweenness by Brandes'
// algorithm on the directed unweighted graph. Capped at 500 cues.
CentralityReport analyzeCueCentrality(const Sequence& seq,
                                      const CentralityOptions& opts = {});

// ----------------------------------------------------------------- knapsack
struct KnapsackItem {
    double cue = 0.0;       // cue number the item stands for
    std::string label;
    long long cost = 0;     // integer budget units (caller scales), > 0
    double value = 0.0;     // >= 0
};

struct KnapsackOptions {
    long long budget = 0;  // >= 0
};

struct KnapsackReport {
    bool valid = false;
    std::string error;
    std::vector<int> selectedIndices;  // input order
    std::vector<double> selectedCues;
    long long totalCost = 0;
    double totalValue = 0.0;
    long long unusedBudget = 0;
    double fractionalUpperBound = 0.0;  // LP relaxation optimum
    double boundGapFraction = 0.0;      // (bound-value)/bound, 0 if bound 0
    double greedyValue = 0.0;           // value-density greedy
    long long greedyCost = 0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Exact 0/1 knapsack by DP over integer cost. Ties prefer the cheaper
// selection, then earlier items. Rejected (not approximated) when
// budget > 2,000,000 or items*(budget+1) > 50,000,000 cells.
KnapsackReport planKnapsack(const std::vector<KnapsackItem>& items,
                            const KnapsackOptions& opts);

// ----------------------------------------------------------- exact assignment
struct AssignmentProblem {
    std::vector<std::vector<double>> cost;      // rows x cols, finite
    std::vector<std::vector<char>> forbidden;   // same shape, or empty
    std::vector<std::string> rowNames;          // optional
    std::vector<std::string> colNames;          // optional
};

struct AssignmentPair {
    int row = 0, col = 0;
    double cost = 0.0;
};

struct AssignmentReport {
    bool valid = false;      // problem well-formed
    bool feasible = false;   // a forbidden-free assignment exists
    std::string error;
    std::vector<AssignmentPair> pairs;  // row order
    std::vector<int> unassignedRows, unassignedCols;
    double totalCost = 0.0;
    double greedyTotalCost = -1.0;  // row-order greedy, -1 if it fails
    double improvementVsGreedy = 0.0;
    // Extra cost of the best alternative assignment (minimum
    // alternating-cycle delta over dual reduced costs): 0 (within
    // eps) means an alternative optimum exists; -1 when no
    // alternative assignment exists at all (1x1).
    double uniquenessMargin = 0.0;
    bool uniqueOptimal = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Hungarian algorithm on the square padding of the rectangular
// problem (dummy cells cost 0, forbidden cells a big-M that provably
// exceeds any feasible total). Every row is assigned when rows<=cols,
// every column when cols<rows. Negative costs are shifted internally.
// Dimension capped at 300 per side.
AssignmentReport solveExactAssignment(const AssignmentProblem& problem);

// ------------------------------------------------------------------ survival
struct SurvivalEvent {
    double time = 0.0;    // hours/shows until failure or censoring, > 0
    bool failed = true;   // false = right-censored (still running)
    std::string label;
};

struct SurvivalOptions {
    double horizon = -1.0;  // restricted-mean horizon; <0 = max time
};

struct SurvivalStep {
    double time = 0.0;
    int atRisk = 0, failures = 0, censored = 0;  // censored at this time
    double survival = 1.0;    // Kaplan-Meier S(t) just after t
    double stdError = 0.0;    // Greenwood
    double ciLow = 1.0, ciHigh = 1.0;  // plain 95%, clamped to [0,1]
};

struct SurvivalReport {
    bool valid = false;
    std::string error;
    std::vector<SurvivalStep> steps;  // one per distinct failure time
    int subjects = 0, failures = 0, censored = 0;
    bool medianReached = false;
    double medianSurvival = -1.0;     // first t with S<=0.5, -1 if none
    double restrictedMean = 0.0;      // integral of S to horizon
    double horizonUsed = 0.0;
    double survivalAtHorizon = 1.0;
    // Censored Weibull MLE; zero when there are no failures.
    double weibullShape = 0.0;        // k: <1 infant, ~1 random, >1 wear
    double weibullScale = 0.0;        // lambda: S(lambda)=e^-1
    double weibullMean = 0.0;
    double b10Life = 0.0;             // t with F(t)=0.10
    double weibullLogLik = 0.0;
    double weibullAic = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Kaplan-Meier with the usual convention that censorings at time t
// are still at risk for failures at t. Weibull shape solves the
// profile score equation by bisection on time-normalised data, so
// censoring is handled exactly, not dropped.
SurvivalReport analyzeSurvival(const std::vector<SurvivalEvent>& events,
                               const SurvivalOptions& opts = {});

// --------------------------------------------------------------- AR forecast
enum class ArCriterion { Bic, Aic };

struct ArOptions {
    int maxOrder = 5;          // 0..12
    int fixedOrder = -1;       // >=0 overrides selection
    int horizon = 8;           // forecast steps, 1..256
    ArCriterion criterion = ArCriterion::Bic;
    double ridge = 1e-10;      // relative diagonal ridge for OLS
};

struct ArOrderScore {
    int order = 0;
    double rss = 0.0, aic = 0.0, bic = 0.0;
};

struct ArReport {
    bool valid = false;
    std::string error;
    std::vector<double> trace;
    double mean = 0.0, variance = 0.0;
    int selectedOrder = 0;
    std::vector<double> coefficients;  // phi_1..phi_p
    double intercept = 0.0;            // fitted OLS intercept
    double residualVariance = 0.0;
    std::vector<ArOrderScore> orderScores;  // common-sample selection
    double maxRootModulus = 0.0;  // companion roots, Durand-Kerner
    bool stationary = false;
    std::vector<double> forecast;          // raw, may leave [0,1]
    std::vector<double> forecastClamped;   // clamped to [0,1]
    std::vector<double> forecastStdError;  // psi-weight intervals
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// AR(p) with intercept by OLS. Order selection fits every candidate on the
// same sample (t >= maxOrder) so AIC/BIC are comparable; the chosen
// order is then refit on its full sample. A constant trace forecasts
// the constant with zero variance, honestly flagged.
ArReport forecastIntensityAr(const Sequence& seq, const ArOptions& opts = {});

}  // namespace lumen::play15
