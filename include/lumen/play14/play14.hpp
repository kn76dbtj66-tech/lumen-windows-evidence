#pragma once
// LUMEN play14: playback depth, fourteenth layer.
//
// Above playback2 (runtime) and play2..play13 (editing, pages/follow,
// mark/timecode/guard, timeline/blind/limiter, audit/trajectory/
// provenance, chase/surgery/search/energy, renumber/morph/recall/
// impact/cluster/drift/grid-snap, merge3/param-split/trigger-graph/
// quantize/circuit-load/preset-mining/auto-naming, remap/library-
// dedup/GO-workload/utilization/thinning/fade-synthesis/recovery,
// operator-error/flash-audit/rehearsal/compression/reorder/CPM/
// contention, jump-matrix/block-placement/Monte-Carlo/PCA/paging/
// Merkle/loop-bridge/motifs, section-segmentation/parameter-
// information/look-MST/stack-alignment/executor-layout/curve-
// dynamics/two-hand-choreography/interval-bounds). play14 adds the
// signal / stochastic / estimation / spectral / scheduling depth
// those layers leave out, without duplicating their models and
// without any DMX/physical output (demo-mode safe). Everything is a
// pure function of its inputs -- plans and reports for the caller /
// AI read+preview hooks, never a direct mutation of a live engine:
//
//   * Periodicity: autocorrelation + DFT of the settled mean-
//     intensity trace -- the stack's repeating period in cues
//     (verse/chorus look cycle, chase-like recurrence) and how
//     concentrated its spectrum is.
//   * Markov look model: quantized settled looks as states, the
//     empirical transition matrix, its stationary distribution,
//     entropy rate, and the predicted next-look distribution.
//   * Thermal duty: per-intensity-parameter first-order heating /
//     cooling simulation over cue durations -- peak temperature,
//     time over a threshold, which fixtures cook during the stack.
//   * Timecode clock fit: weighted least-squares (plus Theil-Sen
//     robust slope) of timecode vs wall clock -- offset, drift in
//     ppm, residuals, and inverse prediction for resync planning.
//   * Kalman fader estimation: constant-velocity Kalman filter +
//     Rauch-Tung-Striebel smoother over a noisy fader trace --
//     denoised position/velocity, innovation audit, truth RMSE.
//   * HMM intent inference: log-domain Viterbi + forward-backward
//     over a Gaussian-emission hidden Markov model of observed
//     intensity -- most likely operator/show state path, posterior
//     confidence, state dwell runs.
//   * Fiedler partition: spectral bisection of the settled-look
//     similarity graph (graph Laplacian, Jacobi eigensolver) --
//     algebraic connectivity, eigengap, conductance of the split.
//   * Prep-task scheduling: resource-constrained project scheduling
//     (serial schedule-generation scheme over several deterministic
//     priority rules) for cue-prep / rigging tasks with precedence
//     and crew/equipment capacities, against lower bounds.
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play14 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::ValueMap;

// ---------------------------------------------------------- periodicity
struct PeriodicityOptions {
    int maxLag = 0;          // 0 = min(n-1, 64); lags 1..this reported
    double strongAutocorr = 0.5;  // best-lag |r| at/above = "strong"
};

struct PeriodicityReport {
    bool valid = false;
    std::string error;
    std::vector<double> trace;        // settled mean intensity per cue
    double mean = 0.0, variance = 0.0;  // population variance
    bool constant = false;
    std::vector<double> autocorr;     // index lag-1, normalised r(lag)
    int bestLag = 0;                  // lag >= 2 with max r; 0 = none
    double bestAutocorr = 0.0;
    double dominantPeriodCues = 0.0;  // n / argmax DFT bin; 0 = constant
    double dominantPowerFraction = 0.0;  // bin power / total AC power
    double spectralEntropyBits = 0.0;    // entropy of normalised power
    bool strongPeriod = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Trace value is the mean settled intensity (absent intensity
// parameter = 0 over the intensity union; if the stack has no
// intensity parameters the mean over all parameters is used and a
// warning says so). Autocorrelation uses the biased (divide-by-n)
// estimator, so r(lag) is comparable across lags. The DFT is the
// naive O(n^2) transform over bins 1..n/2 -- exact, and honest
// about leakage on short stacks (see README limits).
PeriodicityReport analyzePeriodicity(const Sequence& seq,
                                     const PeriodicityOptions& opts = {});

// ------------------------------------------------------- Markov look model
struct MarkovOptions {
    int bins = 2;       // quantization bins per parameter over [0,1]
    int topNext = 5;    // predicted next states to list
};

struct MarkovState {
    int id = 0;
    double firstCue = 0.0;
    int visits = 0;
    double meanIntensity = 0.0;
    bool singleton = false;  // visited once: a one-off look
};

struct NextStatePrediction {
    int stateId = 0;
    double firstCue = 0.0;
    double probability = 0.0;
};

struct MarkovReport {
    bool valid = false;
    std::string error;
    std::vector<MarkovState> states;               // first-appearance order
    std::vector<std::vector<double>> transition;   // row-stochastic
    std::vector<double> stationary;                // lazy-chain power iter.
    std::vector<int> stateOfCue;                   // per cue, stack order
    double entropyRateBits = 0.0;   // sum_i pi_i H(row i), bits per cue
    double selfTransitionProb = 0.0;  // observed fraction staying put
    int singletonStates = 0;
    std::vector<NextStatePrediction> predictedNext;  // from the last cue
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// A state is the full quantized settled look (every parameter in
// the union, absent = 0), so two cues share a state only when the
// whole look repeats at the chosen bin resolution. Rows with no
// observed outgoing transition (a state seen only as the final cue)
// become self-loops, flagged in warnings. The stationary
// distribution is computed on the lazy chain (I+P)/2, which has
// the same stationary distribution as P but always converges.
MarkovReport analyzeMarkovLooks(const Sequence& seq,
                                const MarkovOptions& opts = {});

// ------------------------------------------------------------- thermal duty
struct ThermalOptions {
    double ambientC = 25.0;
    double maxRiseC = 60.0;        // temperature rise at drive = 1
    double tauHeatSec = 120.0;     // heating time constant, > 0
    double tauCoolSec = 300.0;     // cooling time constant, > 0
    double threshold = 0.8;        // normalised theta in (0,1)
    double defaultDwellSec = 5.0;  // manual cue dwell when deriving
    // Explicit per-cue durations (seconds, >= 0); empty = derive as
    // delayIn + fadeIn + dwell (followTime for follow cues, else
    // defaultDwellSec). Size must match the cue count when given.
    std::vector<double> cueDurationsSec;
};

struct ParamThermal {
    ParamId param = 0;
    double peakTheta = 0.0;        // normalised 0..1
    double peakTempC = 0.0;
    double peakCue = -1.0;         // cue at whose end the peak occurs
    double finalTheta = 0.0;
    double meanDrive = 0.0;        // time-weighted mean of value^2
    double secondsOverThreshold = 0.0;
    bool overThreshold = false;
};

struct ThermalReport {
    bool valid = false;
    std::string error;
    std::vector<ParamThermal> params;  // peakTheta descending
    double totalDurationSec = 0.0;
    double hottestTempC = 0.0;
    ParamId hottestParam = 0;
    int paramsOverThreshold = 0;
    double paramSecondsOver = 0.0;  // sum over params of time over
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// First-order model per intensity parameter: normalised temperature
// theta obeys d(theta)/dt = (drive - theta)/tau with drive =
// settled value^2 (resistive heating), tau = tauHeatSec while
// heating and tauCoolSec while cooling, theta(0) = 0. Within a cue
// the settled value is held constant, so each segment is integrated
// analytically (exponential approach) and threshold crossings are
// solved in closed form -- no sampling error. Planning estimate
// only: real fixtures differ (see README limits).
ThermalReport simulateThermalDuty(const Sequence& seq,
                                  const ThermalOptions& opts = {});

// -------------------------------------------------------- timecode clock fit
struct ClockSample {
    double wallSec = 0.0;      // local monotonic clock
    double timecodeSec = 0.0;  // received timecode at that instant
    double weight = 1.0;       // > 0
};

struct ClockFitOptions {
    double driftWarnPpm = 50.0;     // |drift| above this warns
    double residualWarnSec = 0.04;  // max |residual| above this warns
};

struct ClockFitReport {
    bool valid = false;
    std::string error;
    double offsetSec = 0.0;    // timecode = offset + slope * wall
    double slope = 1.0;
    double driftPpm = 0.0;     // (slope - 1) * 1e6
    double theilSenSlope = 1.0;
    double theilSenDriftPpm = 0.0;
    double rmseSec = 0.0;
    double maxAbsResidualSec = 0.0;
    int worstSample = -1;      // index of max |residual|
    double rSquared = 0.0;
    int samples = 0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
    [[nodiscard]] double predictTimecode(double wallSec) const {
        return offsetSec + slope * wallSec;
    }
    // Wall time at which the fitted clock reads `tc`; NaN if slope ~ 0.
    [[nodiscard]] double wallForTimecode(double tc) const;
};

// Weighted least squares of timecode on wall time. The Theil-Sen
// slope (median pairwise slope) is reported alongside: a large gap
// between the two means outliers (dropped / re-stamped frames) are
// dragging the least-squares fit. Pairwise slopes are capped by
// deterministic striding beyond 512 samples.
ClockFitReport fitTimecodeClock(const std::vector<ClockSample>& samples,
                                const ClockFitOptions& opts = {});

// ---------------------------------------------------- Kalman fader estimate
struct FaderSample {
    double timeSec = 0.0;   // strictly increasing
    double position = 0.0;  // measured fader position, nominally 0..1
};

struct KalmanOptions {
    double processNoise = 1.0;      // accel spectral density q, >= 0
    double measurementNoise = 0.001;  // variance R, > 0
    double initialVelocity = 0.0;   // units per second
    std::vector<double> truth;      // optional ground truth, same size
};

struct KalmanReport {
    bool valid = false;
    std::string error;
    std::vector<double> filtered;         // causal estimate per sample
    std::vector<double> filteredVelocity;
    std::vector<double> smoothed;         // RTS smoother (uses future)
    std::vector<double> smoothedVelocity;
    double meanAbsInnovation = 0.0;       // |measurement - prediction|
    double maxAbsInnovation = 0.0;
    double meanAbsCorrection = 0.0;       // |smoothed - raw|
    double rawRmse = -1.0;       // vs truth; -1 when no truth given
    double filteredRmse = -1.0;
    double smoothedRmse = -1.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Constant-velocity state [position, velocity]; process noise is
// continuous white-noise acceleration with spectral density q, so
// Q(dt) = q * [[dt^3/3, dt^2/2], [dt^2/2, dt]]. The filter is
// initialised at the first measurement with a diffuse velocity
// variance. Estimates are NOT clamped to [0,1] -- an estimate
// outside the rail is diagnostic information, not an error.
KalmanReport estimateFaderKalman(const std::vector<FaderSample>& samples,
                                 const KalmanOptions& opts = {});

// --------------------------------------------------------- HMM intent (Viterbi)
struct HmmState {
    std::string name;
    double mean = 0.0;    // Gaussian emission mean (observed intensity)
    double sigma = 0.1;   // emission std-dev, > 0
};

struct HmmOptions {
    std::vector<double> initial;                 // size = states, sums to 1
    std::vector<std::vector<double>> transition; // row-stochastic
};

struct HmmRun {
    int state = 0;
    std::string name;
    int startIndex = 0, endIndex = 0;  // inclusive, observation indices
    int length = 0;
};

struct HmmReport {
    bool valid = false;
    std::string error;
    std::vector<int> path;                 // Viterbi state per observation
    std::vector<std::string> pathNames;
    std::vector<std::vector<double>> posterior;  // [t][state], rows sum 1
    double logLikelihood = 0.0;   // forward algorithm, all paths
    double pathLogProb = 0.0;     // joint log prob of the Viterbi path
    double meanConfidence = 0.0;  // mean posterior of the Viterbi state
    int transitionCount = 0;      // state changes along the path
    std::vector<HmmRun> runs;     // dwell runs of the Viterbi path
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Log-domain Viterbi decoding plus scaled forward-backward
// posteriors. Zero probabilities in initial/transition are honoured
// as hard forbiddens (-inf in log space); a model under which the
// observations are impossible is reported invalid, not smoothed
// over. Ties break toward the lower state index, deterministically.
HmmReport inferHmmIntent(const std::vector<double>& observations,
                         const std::vector<HmmState>& states,
                         const HmmOptions& opts);

// ---------------------------------------------------------- Fiedler partition
struct FiedlerOptions {
    double sigma = 0.25;   // similarity exp(-(dev/sigma)^2), > 0
    int maxCues = 160;     // dense Jacobi eigensolver cap
};

struct FiedlerReport {
    bool valid = false;
    std::string error;
    double algebraicConnectivity = 0.0;  // lambda2 of the Laplacian
    double eigengap = 0.0;               // lambda3 - lambda2 (0 if n < 3)
    std::vector<double> sideA;           // cue numbers, stack order
    std::vector<double> sideB;
    std::vector<double> fiedlerVector;   // per cue, stack order
    double cutWeight = 0.0;              // similarity weight across sides
    double conductance = 0.0;            // cut / min(volA, volB)
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Complete similarity graph over settled looks (weight from mean
// deviation), unnormalised Laplacian L = D - W, full symmetric
// eigendecomposition by cyclic Jacobi rotations. The partition is
// the sign split of the Fiedler vector (median split if a sign
// side would be empty). Two look families with weak cross-
// similarity give a small lambda2 and a clean, low-conductance cut.
FiedlerReport fiedlerPartition(const Sequence& seq,
                               const FiedlerOptions& opts = {});

// ------------------------------------------------------ prep-task scheduling
struct PrepTask {
    int id = 0;                       // unique, > 0
    std::string name;
    double durationSec = 0.0;         // >= 0 (0 = milestone)
    std::vector<int> predecessors;    // task ids that must finish first
    std::vector<int> resourceDemand;  // per resource; empty = all zero
};

struct PrepScheduleOptions {
    std::vector<int> capacities;  // per resource, each > 0
};

struct ScheduledTask {
    int id = 0;
    std::string name;
    double startSec = 0.0, finishSec = 0.0;
};

struct PrepScheduleReport {
    bool valid = false;
    std::string error;
    std::vector<ScheduledTask> schedule;  // start time, then id
    double makespanSec = 0.0;
    double criticalPathSec = 0.0;    // precedence-only lower bound
    double resourceBoundSec = 0.0;   // max_r work_r / capacity_r
    double lowerBoundSec = 0.0;      // max of the two bounds
    double gapFraction = 0.0;        // makespan/lowerBound - 1 (0 if LB 0)
    std::string ruleUsed;            // priority rule that won
    std::vector<double> resourceUtilization;  // work/(capacity*makespan)
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Resource-constrained project scheduling by the serial schedule-
// generation scheme: repeatedly take the highest-priority eligible
// task (all predecessors scheduled) and place it at the earliest
// precedence- and capacity-feasible start. Four deterministic
// priority rules are tried (input order, longest duration, most
// transitive successors, critical-path rank) and the shortest
// makespan wins, ties to the earlier rule. Feasible by
// construction; optimal only when the gap to the lower bound is 0.
PrepScheduleReport schedulePrepTasks(const std::vector<PrepTask>& tasks,
                                     const PrepScheduleOptions& opts = {});

}  // namespace lumen::play14
