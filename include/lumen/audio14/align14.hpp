// LUMEN audio14 — sequence alignment & tracking: DTW, discrete HMM
// (forward/Viterbi/Baum-Welch), label smoothing, Kalman tracking.
// Dependency-free C++20. Offline analysis/suggestions only; alignments
// and smoothed labels feed the Director's validated path, no output.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace lumen::audio14 {

// ---- Dynamic time warping ----------------------------------------------

struct DtwResult {
    bool valid = false;
    double totalCost = 0.0;
    double normalizedCost = 0.0;  // totalCost / path length
    // (i in a, j in b), monotone non-decreasing, starts (0,0) for dtw()
    // and ends (a-1, b-1); subsequenceDtw may start/end inside b.
    std::vector<std::pair<std::size_t, std::size_t>> path;
};

// DTW over feature frames (Euclidean local distance; frames may differ
// in length only via the shared prefix). `bandRadius` >= 0 applies a
// Sakoe-Chiba band |i-j| <= bandRadius; unreachable => valid=false.
DtwResult dtw(const std::vector<std::vector<double>>& a,
              const std::vector<std::vector<double>>& b,
              int bandRadius = -1);
// 1-D convenience overload (e.g. pitch/energy contours).
DtwResult dtw1d(std::span<const double> a, std::span<const double> b,
                int bandRadius = -1);

// Find query `a` inside longer reference `b` (open begin/end in b).
DtwResult subsequenceDtw(const std::vector<std::vector<double>>& a,
                         const std::vector<std::vector<double>>& b);

// ---- Discrete HMM --------------------------------------------------------

struct HmmModel {
    std::vector<double> pi;                    // [state]
    std::vector<std::vector<double>> A;        // [from][to]
    std::vector<std::vector<double>> B;        // [state][symbol]
    int states() const { return static_cast<int>(pi.size()); }
    int symbols() const { return B.empty() ? 0 : static_cast<int>(B[0].size()); }
};

// Row-normalise pi/A/B with a probability floor; false if shapes are
// inconsistent or any entry is negative/NaN.
bool hmmNormalize(HmmModel& m, double floorProb = 1e-9);

// Forward log-likelihood of an observation sequence (log-space).
// Returns -inf for empty/invalid input or out-of-range symbols.
double hmmLogLikelihood(const HmmModel& m, const std::vector<int>& obs);

// Most likely state path (Viterbi, log-space). Empty on invalid input.
std::vector<int> hmmViterbi(const HmmModel& m, const std::vector<int>& obs);

struct BaumWelchResult {
    bool valid = false;
    HmmModel model;
    std::vector<double> logLikelihood;  // per iteration, non-decreasing
};

// EM re-estimation (scaled forward-backward). The returned history is
// the likelihood of the model *before* each update plus the final one.
BaumWelchResult baumWelch(const HmmModel& init, const std::vector<int>& obs,
                          int iterations = 20);

// Viterbi smoothing of per-frame label scores: emissionScores[frame]
// [label] (higher = better, e.g. log-probs) plus `stayBonus` added for
// keeping the previous label. For chord/key/section label sequences.
std::vector<int> smoothLabels(
    const std::vector<std::vector<double>>& emissionScores,
    double stayBonus = 1.0);

// ---- Kalman tracking (constant-velocity 1-D) -----------------------------

class Kalman1D {
public:
    Kalman1D(double initialPos = 0.0, double initialVel = 0.0,
             double posVariance = 1.0, double velVariance = 1.0)
        : pos_(initialPos), vel_(initialVel) {
        p_[0][0] = posVariance; p_[1][1] = velVariance;
    }
    // Advance dt (seconds/steps) with white-noise-acceleration density q.
    void predict(double dt, double processNoise = 0.01);
    // Fuse a position measurement; returns false (state untouched) when
    // the innovation exceeds `gateSigma` standard deviations (outlier).
    bool update(double z, double measurementNoise = 0.1,
                double gateSigma = 4.0);
    double position() const { return pos_; }
    double velocity() const { return vel_; }
    double positionVariance() const { return p_[0][0]; }

private:
    double pos_, vel_;
    double p_[2][2] = {{1, 0}, {0, 1}};
};

// Rauch-Tung-Striebel smoothed positions for equally spaced observations.
std::vector<double> kalmanSmooth(std::span<const double> observations,
                                 double dt = 1.0,
                                 double processNoise = 0.01,
                                 double measurementNoise = 0.1);

std::string dtwToJson(const DtwResult& r);
std::string hmmToJson(const HmmModel& m, double logLikelihood);
std::string explainAlign(const DtwResult& d, const std::vector<int>& path);

}  // namespace lumen::audio14
