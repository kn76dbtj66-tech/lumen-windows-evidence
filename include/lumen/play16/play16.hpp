#pragma once
// LUMEN play16: playback depth, sixteenth layer.
//
// Above playback2 (runtime) and play2..play15 (editing; pages/follow;
// mark/timecode/guard; timeline/blind/limiter; audit/trajectory;
// chase/surgery/search/energy; renumber/morph/cluster; merge3/trigger-
// graph/quantize/load/preset-mining; remap/dedup/workload/thinning/
// recovery; operator-error/flash/rehearsal/compression/reorder/CPM;
// jump-matrix/block/Monte-Carlo/PCA/paging/Merkle/motifs; sections/
// information/MST/alignment/layout/curves/choreography/intervals;
// periodicity/Markov/thermal/clock/Kalman/HMM/Fiedler/prep; wavelet/
// changepoints/cross-correlation/centrality/knapsack/assignment/
// survival/AR). play16 adds the monotone-fit / soft-regime / irregular-
// sampling / flow / covering / Bayesian-reliability / servo / linear-
// programming depth those layers leave out, without duplicating their
// models and without any DMX/physical output (demo-mode safe).
// Everything is a pure function of its inputs -- plans and reports for
// the caller / AI read+preview hooks, never a direct mutation of a
// live engine:
//
//   * Isotonic regression: exact weighted pool-adjacent-violators
//     monotone fit of the settled intensity trace (is this build
//     really a build? where does it dip, and by how much?).
//   * Gaussian mixture: EM soft regimes of the intensity trace with
//     BIC component-count selection -- probabilistic dark/verse/
//     chorus membership, unlike play14's HMM (no dynamics) and
//     play8's hard look clustering (whole looks, hard assignment).
//   * Lomb-Scargle: periodicity from irregularly timed samples
//     (timecode-stamped cues are not on a uniform grid, so play14's
//     DFT/autocorrelation over cue index does not apply).
//   * Min-cost flow: cheapest redundant control/playback routing
//     under link capacities, with the residual min-cut certificate.
//   * Exact set cover: branch-and-bound minimum-cost preset/executor
//     cover of required parameters, greedy compared, optimality
//     proven or the node-limit gap stated honestly.
//   * Beta posterior: Bayesian cue/executor success reliability from
//     observed GO outcomes -- credible interval, P(p > threshold),
//     beta-binomial predictive for the next shows.
//   * PID servo: motorised-fader / follow-spot style closed-loop
//     simulation with saturation and conditional-integration anti-
//     windup, rise/overshoot/settling metrics measured, not assumed.
//   * Linear program: two-phase revised simplex (Bland's rule) for
//     resource allocation (power/headroom/time budgets) with mixed
//     constraint senses, shadow prices, infeasible/unbounded verdicts.
#include <cstddef>
#include <string>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play16 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::ValueMap;

// ------------------------------------------------------- isotonic regression
struct IsotonicOptions {
    bool decreasing = false;          // fit a non-increasing trace
    std::vector<double> weights;      // empty = all 1; else per cue, > 0
};

struct IsotonicBlock {
    int startIndex = 0, endIndex = 0;  // inclusive, stack order
    double startCue = 0.0, endCue = 0.0;
    double value = 0.0;                // fitted (weighted mean) level
    double weight = 0.0;
};

struct IsotonicReport {
    bool valid = false;
    std::string error;
    std::vector<double> trace;    // settled mean intensity per cue
    std::vector<double> fitted;   // monotone fit, same length
    std::vector<IsotonicBlock> blocks;
    double weightedSse = 0.0;
    double weightedSst = 0.0;     // about the weighted mean
    double rSquared = 0.0;        // 1 - SSE/SST (1 when both are 0)
    double maxAbsDeviation = 0.0;
    int violationPairs = 0;       // adjacent pairs breaking monotonicity
    double totalViolation = 0.0;  // summed wrong-way adjacent steps
    bool monotoneAlready = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Exact weighted L2 isotonic regression by the pool-adjacent-violators
// algorithm (PAVA): the fitted trace is the closest monotone trace to
// the settled intensity trace, blockwise constant at weighted means.
IsotonicReport fitIsotonicIntensity(const Sequence& seq,
                                    const IsotonicOptions& opts = {});

// ---------------------------------------------------------- Gaussian mixture
struct GmmOptions {
    int components = 2;        // fixed k when selectByBic is false, 1..8
    bool selectByBic = false;  // fit k = 1..maxComponents, keep BIC-best
    int maxComponents = 4;     // 1..8, only when selectByBic
    double minVariance = 1e-6;
    double tolerance = 1e-10;  // relative log-likelihood convergence
    int maxIterations = 500;
};

struct GmmComponent {
    double weight = 0.0, mean = 0.0, variance = 0.0, stdDev = 0.0;
};

struct GmmCandidate {
    int components = 0;
    double logLikelihood = 0.0, aic = 0.0, bic = 0.0;
};

struct GmmReport {
    bool valid = false;
    std::string error;
    std::vector<double> trace;
    std::vector<GmmComponent> components;  // sorted by mean
    // responsibilities[i][k]: posterior membership of cue i in regime k.
    std::vector<std::vector<double>> responsibilities;
    std::vector<int> assignments;          // argmax regime per cue
    double logLikelihood = 0.0, aic = 0.0, bic = 0.0;
    std::vector<GmmCandidate> candidates;  // filled when selectByBic
    int iterations = 0;
    bool converged = false;
    double meanAssignmentEntropy = 0.0;    // nats; 0 = perfectly crisp
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// 1-D Gaussian mixture by EM in the log domain, deterministic quantile
// initialisation (duplicate quantiles perturbed), variance floored at
// minVariance so a collapsed component is reported, not hidden.
GmmReport fitIntensityMixture(const Sequence& seq,
                              const GmmOptions& opts = {});

// ------------------------------------------------------------- Lomb-Scargle
struct TimedSample {
    double time = 0.0;   // seconds (or any consistent unit)
    double value = 0.0;
};

struct LombScargleOptions {
    double minPeriod = 0.0;   // <=0 = 2 * median sample spacing
    double maxPeriod = 0.0;   // <=0 = total time span
    int gridSize = 1024;      // log-spaced periods, 16..20000
};

struct LombScargleReport {
    bool valid = false;
    std::string error;
    std::vector<double> periods;  // ascending, log-spaced
    std::vector<double> powers;   // classic normalised LS power
    double bestPeriod = 0.0, bestFrequency = 0.0, bestPower = 0.0;
    // Least-squares sinusoid at the best period:
    // value ~= fittedMean + amplitude * cos(2*pi*t/bestPeriod - phase).
    double fittedMean = 0.0, amplitude = 0.0, phase = 0.0;
    double fitRSquared = 0.0;
    // 1 - (1 - exp(-bestPower))^gridSize: the usual independent-
    // frequencies approximation, optimistic on correlated grids.
    double falseAlarmApprox = 1.0;
    int sampleCount = 0;
    double timeSpan = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Classic Lomb-Scargle periodogram for irregularly sampled data
// (floating-mean tau offset). A constant series reports zero power
// everywhere with a warning instead of an invented period.
LombScargleReport analyzeLombScargle(const std::vector<TimedSample>& samples,
                                     const LombScargleOptions& opts = {});

// ------------------------------------------------------------- min-cost flow
struct FlowEdgeInput {
    int from = 0, to = 0;
    long long capacity = 0;  // > 0, integer units
    double costPerUnit = 0.0;
    std::string label;
};

struct FlowProblem {
    int nodeCount = 0;
    int source = 0, sink = 0;
    long long desiredFlow = -1;  // <0 = maximum flow
    std::vector<FlowEdgeInput> edges;
};

struct FlowReport {
    bool valid = false;
    bool feasible = false;  // desired flow reached (or max computed)
    std::string error;
    long long flowValue = 0;
    double totalCost = 0.0;
    std::vector<long long> edgeFlows;  // aligned with problem.edges
    // Residual-reachable set from the source after the solve; when
    // isMinCut, its outgoing original capacity equals flowValue
    // (max-flow/min-cut certificate).
    std::vector<char> residualReachable;
    bool isMinCut = false;
    long long minCutCapacity = 0;  // meaningful only when isMinCut
    int augmentations = 0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Successive shortest augmenting paths (Bellman-Ford each round, so
// negative edge costs are allowed; a reachable negative cycle is
// rejected). Each augmentation saturates at least one edge.
FlowReport solveMinCostFlow(const FlowProblem& problem);

// -------------------------------------------------------------- exact set cover
struct CoverSet {
    std::string label;
    double cost = 1.0;              // > 0
    std::vector<int> covers;        // element ids in [0, universeSize)
};

struct SetCoverOptions {
    long long nodeLimit = 200000;   // branch-and-bound nodes, > 0
};

struct SetCoverReport {
    bool valid = false;
    bool feasible = false;          // every element coverable
    std::string error;
    std::vector<int> selectedIndices;   // input order
    double totalCost = 0.0;
    std::vector<int> greedyIndices;     // cost-per-new-element greedy
    double greedyCost = 0.0;
    double lowerBound = 0.0;  // proven bound (== totalCost if optimal)
    bool optimalProven = false;
    long long nodesExplored = 0;
    std::vector<int> uncoverableElements;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Exact minimum-cost set cover by branch and bound (branch on the
// uncovered element with fewest covering sets; lower bound from a
// maximal element packing plus a counting bound). If the node limit
// is hit the best cover found is returned with optimalProven=false
// and the root lower bound -- never silently labelled optimal.
SetCoverReport solveExactSetCover(int universeSize,
                                  const std::vector<CoverSet>& sets,
                                  const SetCoverOptions& opts = {});

// ------------------------------------------------------------ beta posterior
struct BetaOptions {
    double priorAlpha = 1.0, priorBeta = 1.0;  // > 0
    double credibleLevel = 0.95;               // in (0,1)
    double threshold = 0.9;                    // for P(p > threshold)
    int futureTrials = 0;                      // beta-binomial horizon
    int futureAtLeast = 0;                     // P(X >= this) if trials > 0
};

struct BetaReport {
    bool valid = false;
    std::string error;
    double posteriorAlpha = 0.0, posteriorBeta = 0.0;
    double mean = 0.0, variance = 0.0, stdDev = 0.0;
    double mode = -1.0;          // -1 = bimodal boundary (both <= 1)
    bool modeAtBoundary = false;
    double median = 0.0;
    double ciLow = 0.0, ciHigh = 0.0;  // equal-tailed credible interval
    double probAboveThreshold = 0.0;
    double predictiveNextSuccess = 0.0;  // = posterior mean
    double predictiveAtLeast = -1.0;     // -1 when futureTrials == 0
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Beta(alpha+successes, beta+failures) posterior for a per-GO success
// probability. Quantiles invert the regularised incomplete beta
// (continued fraction) by bisection; the predictive tail sums the
// exact beta-binomial pmf.
BetaReport analyzeBetaReliability(long long successes, long long trials,
                                  const BetaOptions& opts = {});

// ------------------------------------------------------------------ PID servo
struct PidOptions {
    double kp = 1.0, ki = 0.0, kd = 0.0;  // >= 0
    double dt = 0.01;                     // seconds, > 0
    int steps = 1000;                     // 1..100000
    double setpoint = 1.0;
    double initial = 0.0;
    double setpointStepAt = 0.0;  // s; before this, setpoint = initial
    double outputMin = 0.0, outputMax = 1.0;  // actuator saturation
    double plantGain = 1.0;                   // > 0, steady-state gain
    double plantTau = 0.2;   // first-order lag seconds; 0 = instant
    bool derivativeOnMeasurement = true;  // avoids setpoint kick
    bool antiWindup = true;  // conditional integration while saturated
};

struct PidReport {
    bool valid = false;
    std::string error;
    std::vector<double> times, outputs, controls, errors;  // steps+1
    double riseTime = -1.0;       // 10%->90% of the step, -1 if never
    double overshootFraction = 0.0;  // beyond setpoint / |step|
    double settlingTime = -1.0;   // last exit from +-2% band, -1 if not
    double steadyStateError = 0.0;
    double iae = 0.0, ise = 0.0;  // integral |e| dt, integral e^2 dt
    double maxControl = 0.0, minControl = 0.0;
    double saturationFraction = 0.0;  // steps pinned at a limit
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Discrete PID driving a first-order plant, exact exponential plant
// step under a zero-order-held control. Metrics are measured from the
// simulated trace; unsettled/never-risen cases report -1, not a guess.
PidReport simulatePidServo(const PidOptions& opts = {});

// ------------------------------------------------------------ linear program
enum class LpSense { LessEqual, GreaterEqual, Equal };
enum class LpStatus { Invalid, Optimal, Infeasible, Unbounded };

struct LpConstraint {
    std::vector<double> coefficients;  // one per variable
    LpSense sense = LpSense::LessEqual;
    double rhs = 0.0;
    std::string name;
};

struct LpProblem {
    std::vector<double> objective;  // maximise c^T x, x >= 0
    std::vector<LpConstraint> constraints;
    std::vector<std::string> variableNames;  // optional
};

struct LpReport {
    bool valid = false;  // problem well-formed (status may still vary)
    LpStatus status = LpStatus::Invalid;
    std::string error;
    std::vector<double> x;            // optimal vertex, when Optimal
    double objectiveValue = 0.0;
    // Per constraint: rhs - Ax (<=), Ax - rhs (>=), Ax - rhs (=, ~0).
    std::vector<double> slacks;
    // Shadow prices: d(objective)/d(rhs) at the optimum, sign
    // convention follows the constraint as written.
    std::vector<double> duals;
    int iterations = 0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Maximise c^T x subject to mixed-sense constraints and x >= 0 by a
// two-phase revised simplex with Bland's rule (no cycling). Capped
// at 200 variables / 200 constraints; larger problems are rejected.
LpReport solveLinearProgram(const LpProblem& problem);

}  // namespace lumen::play16
