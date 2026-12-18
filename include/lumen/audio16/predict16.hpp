// LUMEN audio16 — state estimation and change detection for feature
// streams (frame energy, tempo, brightness): scalar Kalman filter,
// Rauch-Tung-Striebel smoother, constant-velocity Kalman tracker,
// Holt linear-trend exponential smoothing (with grid search) and
// two-sided CUSUM change-point detection. Analysis only, no output.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio16 {

struct Kalman1dResult {
    bool valid = false;
    std::vector<double> filtered;     // posterior mean per step
    std::vector<double> predicted;    // one-step prior mean per step
    std::vector<double> variances;    // posterior variance per step
    std::vector<double> gains;        // Kalman gain per step
    std::vector<double> innovations;  // y - predicted
    double logLikelihood = 0.0;       // Gaussian innovation likelihood
    double innovationRms = 0.0;
    std::string diagnosticsJson;
};

// Random-walk state x_t = x_{t-1} + w (var processVar), observed
// y_t = x_t + v (var measVar). Initial prior N(x0, p0).
Kalman1dResult kalman1d(std::span<const double> y, double processVar,
                        double measVar, double x0 = 0.0, double p0 = 1.0);

struct RtsResult {
    bool valid = false;
    std::vector<double> smoothed;   // E[x_t | all y]
    std::vector<double> variances;  // Var[x_t | all y]
    std::vector<double> filtered;   // forward pass, for comparison
    std::string diagnosticsJson;
};

// Rauch-Tung-Striebel fixed-interval smoother for the same model;
// smoothed variance <= filtered variance at every step.
RtsResult rtsSmoother(std::span<const double> y, double processVar,
                      double measVar, double x0 = 0.0, double p0 = 1.0);

struct KalmanCvResult {
    bool valid = false;
    std::vector<double> position;
    std::vector<double> velocity;  // units of y per second
    std::vector<double> posVariance;
    std::vector<double> innovations;
    double logLikelihood = 0.0;
    std::string diagnosticsJson;
};

// Constant-velocity tracker: state [pos, vel], continuous white-noise
// acceleration model with spectral density accelVar, step dt seconds,
// position observations with variance measVar.
KalmanCvResult kalmanConstantVelocity(std::span<const double> y, double dt,
                                      double accelVar, double measVar);

struct HoltResult {
    bool valid = false;
    double alpha = 0.0;  // level smoothing
    double beta = 0.0;   // trend smoothing
    double level = 0.0;  // final level
    double trend = 0.0;  // final trend per step
    std::vector<double> fitted;    // one-step-ahead fitted values
    std::vector<double> forecast;  // horizon steps ahead
    double sse = 0.0;              // one-step-ahead squared error
    std::string diagnosticsJson;
};

// Holt's linear-trend exponential smoothing.
HoltResult holtLinear(std::span<const double> y, double alpha, double beta,
                      std::size_t horizon = 0);
// Grid search alpha,beta in (0.05..0.95) minimising one-step SSE.
HoltResult holtOptimize(std::span<const double> y, std::size_t horizon = 0);

struct CusumResult {
    bool valid = false;
    std::vector<std::size_t> changepoints;  // indices where alarm fired
    std::vector<double> cusumPos;           // upper statistic path
    std::vector<double> cusumNeg;           // lower statistic path (<= 0)
    double reference = 0.0;  // robust centre (median)
    double sigma = 0.0;      // robust scale (1.4826*MAD, std fallback)
    double maxStatistic = 0.0;
    std::string diagnosticsJson;
};

// Mean-shift CUSUM by binary segmentation: for each segment the
// statistic is max_t |sum_{i<=t} (y_i - mean)| / (sigma * sqrt(n))
// (Brownian-bridge scaling; sigma from the MAD of successive
// differences, robust to the shifts themselves). Segments whose
// statistic exceeds `threshold` (99% null critical value ~1.63) split
// at the argmax and recurse, down to minDistance samples per side.
// cusumPos/cusumNeg hold the whole-series normalised cumulative-sum
// path split by sign; maxStatistic is the whole-series statistic.
CusumResult cusumDetect(std::span<const double> y, double threshold = 2.0,
                        std::size_t minDistance = 8);

std::string explainKalman(const Kalman1dResult& r);
std::string explainCusum(const CusumResult& r);

}  // namespace lumen::audio16
