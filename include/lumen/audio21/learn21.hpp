// LUMEN audio21 — data-efficient & private learning previews: semi-
// supervised label propagation on a kNN/RBF graph, active-learning query
// strategies (least-confidence / margin / entropy / BALD), federated
// averaging (FedAvg) simulation over caller-supplied client partitions,
// and differential-privacy mechanisms + accounting (Laplace / Gaussian,
// basic composition, RDP for the Gaussian mechanism, DP gradient clipping).
// None of these existed in audio2-20. Synthetic/preview only: no data
// leaves the process, no network/federation transport exists here, and DP
// numbers describe the mechanism maths on caller values — they are not a
// privacy certification for any real dataset. No capture, no output.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "lumen/audio21/gen21.hpp"  // Vec21 / Matrix21

namespace lumen::audio21 {

// ---- Semi-supervised label propagation ---------------------------------------
struct LabelProp21 {
    std::vector<int> labels;                    // completed labels
    std::vector<std::vector<double>> distributions;  // per-row class probs
    int iterations = 0;
    bool converged = false;
    bool valid = false;
};

// labels[i] = -1 for unlabelled. RBF affinity (sigma<=0 -> nearest-neighbour
// heuristic), row-normalised, F <- alpha * S F + (1-alpha) Y with labelled
// rows clamped through Y. Classes are 0..maxLabel.
LabelProp21 labelPropagation21(const Matrix21& x,
                               const std::vector<int>& labels,
                               double alpha = 0.8, double sigma = 0.0,
                               int maxIter = 500);
std::string labelPropJson21(const LabelProp21& r);
std::string labelPropExplain21(const LabelProp21& r);

// ---- Active learning ----------------------------------------------------------
enum class QueryStrategy21 { LeastConfidence, Margin, Entropy };

double entropy21(const Vec21& probs);          // nats; NaN on bad input
double margin21(const Vec21& probs);           // top1 - top2; NaN on bad input
double leastConfidence21(const Vec21& probs);  // 1 - top1; NaN on bad input

// Rank pool rows by informativeness (most informative first), skipping
// already-labelled rows (labelled[i] true). Returns at most k indices.
std::vector<int> queryActive21(const Matrix21& probs,
                               QueryStrategy21 strategy, int k,
                               const std::vector<bool>& labelled = {});

// BALD score per pool row: H(mean ensemble prob) - mean H(member prob).
// ensemble[member][row][class]. Empty on shape mismatch.
Vec21 baldScores21(const std::vector<Matrix21>& ensemble);
std::string activeJson21(const std::vector<int>& queried,
                         QueryStrategy21 strategy);
std::string activeExplain21(QueryStrategy21 strategy);

// ---- Federated averaging (simulation) -----------------------------------------
struct FederatedClient21 {
    Matrix21 x;
    std::vector<int> y01;
};

struct Federated21 {
    Vec21 weights;   // logistic-regression weights (binary)
    double bias = 0.0;
    std::vector<double> roundLoss;      // pooled train log-loss per round
    std::vector<double> roundAccuracy;  // pooled train accuracy per round
    double clientDrift = 0.0;  // mean ||client weights - global||, final round
    bool valid = false;
    double predictProb(const Vec21& x) const;  // NaN on bad input
};

// FedAvg: each round, every client runs localEpochs of full-batch gradient
// descent from the global model; the server averages weighted by client
// size. Pure in-process simulation of the algorithm — no transport, no
// secure aggregation, clients are caller partitions of synthetic data.
Federated21 federatedLogistic21(const std::vector<FederatedClient21>& clients,
                                int rounds = 10, int localEpochs = 5,
                                double lr = 0.1, double l2 = 1e-4);
std::string federatedJson21(const Federated21& f);
std::string federatedExplain21(const Federated21& f);

// ---- Differential privacy -------------------------------------------------------
// Laplace mechanism: value + Lap(sensitivity/epsilon). Deterministic seed.
double laplaceMechanism21(double value, double sensitivity, double epsilon,
                          std::uint64_t seed = 21);
// Gaussian sigma for (epsilon, delta)-DP at the given sensitivity
// (classic calibration, valid for epsilon in (0,1); still returned outside
// with the explain text flagging the regime).
double gaussianSigma21(double sensitivity, double epsilon, double delta);
double gaussianMechanism21(double value, double sensitivity, double epsilon,
                           double delta, std::uint64_t seed = 21);
// Basic composition: epsilons add.
double basicComposition21(const Vec21& epsilons);
// Renyi DP of the Gaussian mechanism at order alpha (>1), sensitivity-
// normalised: alpha / (2 sigma^2) for unit sensitivity scaled by sens^2.
double rdpGaussian21(double alpha, double sigma, double sensitivity = 1.0);
// Convert one RDP guarantee to (epsilon, delta)-DP.
double rdpToEpsilon21(double rdp, double alpha, double delta);
// DP-SGD primitives: clip a gradient to maxNorm, then add Gaussian noise.
Vec21 clipGradient21(const Vec21& grad, double maxNorm);
Vec21 addGaussianNoise21(const Vec21& v, double sigma, std::uint64_t seed = 21);
std::string dpJson21(double epsilon, double delta, double sensitivity);
std::string dpExplain21(double epsilon, double delta, double sensitivity);

}  // namespace lumen::audio21
