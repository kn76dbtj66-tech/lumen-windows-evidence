// LUMEN audio21 — Gaussian processes & kernel methods: composable kernel
// families (RBF / Matern / periodic / rational-quadratic / linear), exact
// GP regression (Cholesky posterior, log marginal likelihood, grid tuning),
// Laplace-approximation GP classification, kernel ridge regression, kernel
// PCA, and Bayesian optimisation (EI / PI / GP-UCB acquisitions).
// Complements audio19's RBF SVM (a margin classifier) and audio15's linear
// PCA: here the kernel defines a posterior over functions with calibrated
// variance, used for preview forecasting / "where to look next" queries.
// Synthetic/preview only: no capture, no output; the BO objective is a
// caller-supplied function evaluated in-process, never on a live rig.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include "lumen/audio21/gen21.hpp"  // Vec21 / Matrix21

namespace lumen::audio21 {

enum class Kernel21 { Rbf, Matern32, Matern52, Periodic, RationalQuadratic, Linear };

struct KernelSpec21 {
    Kernel21 kind = Kernel21::Rbf;
    double lengthScale = 1.0;
    double signalVar = 1.0;
    double period = 1.0;   // Periodic only
    double alpha = 1.0;    // RationalQuadratic only (scale mixture)
};

// k(a,b); NaN on dimension mismatch / invalid hyperparameters.
double kernel21(const Vec21& a, const Vec21& b, const KernelSpec21& spec);
Matrix21 kernelMatrix21(const Matrix21& x, const Matrix21& z,
                        const KernelSpec21& spec);

// ---- Exact GP regression ----------------------------------------------------
struct GpPredict21 {
    double mean = 0.0;
    double var = 0.0;  // latent posterior variance, >= 0
    bool valid = false;
};

struct GpRegression21 {
    Matrix21 x;            // training inputs
    double yMean = 0.0;    // constant mean function (training mean)
    Vec21 alpha;           // (K + noise I)^-1 (y - yMean)
    Matrix21 chol;         // lower Cholesky of K + noise I
    KernelSpec21 spec;
    double noiseVar = 0.0;
    double logMarginal = 0.0;
    bool valid = false;

    GpPredict21 predict(const Vec21& xStar) const;
    std::vector<GpPredict21> predictBatch(const Matrix21& xs) const;
};

GpRegression21 fitGp21(const Matrix21& x, const Vec21& y,
                       const KernelSpec21& spec = KernelSpec21{},
                       double noiseVar = 1e-4);

struct GpTuneResult21 {
    GpRegression21 best;
    int tried = 0;
    bool valid = false;
};
// Grid search over length scales x noise variances by log marginal
// likelihood (other spec fields taken from `base`).
GpTuneResult21 tuneGp21(const Matrix21& x, const Vec21& y,
                        const std::vector<double>& lengthScales,
                        const std::vector<double>& noiseVars,
                        const KernelSpec21& base = KernelSpec21{});
std::string gpJson21(const GpRegression21& gp);
std::string gpExplain21(const GpRegression21& gp);

// ---- GP classification (Laplace approximation) ------------------------------
struct GpClassifier21 {
    Matrix21 x;
    Vec21 fHat;        // posterior mode of latent values at training points
    Vec21 wDiag;       // -d2 loglik/df2 at the mode
    KernelSpec21 spec;
    bool valid = false;

    // Predictive P(y=1|x*) with the probit-style variance correction.
    double predictProb(const Vec21& xStar) const;  // NaN on bad input
};
GpClassifier21 fitGpClassifier21(const Matrix21& x,
                                 const std::vector<int>& y01,
                                 const KernelSpec21& spec = KernelSpec21{});
std::string gpClassifierJson21(const GpClassifier21& c);
std::string gpClassifierExplain21(const GpClassifier21& c);

// ---- Kernel ridge regression & kernel PCA -----------------------------------
struct KernelRidge21 {
    Matrix21 x;
    Vec21 dual;        // coefficients over training points
    double yMean = 0.0;
    KernelSpec21 spec;
    double lambda = 0.0;
    bool valid = false;
    double predict(const Vec21& xStar) const;  // NaN on bad input
};
KernelRidge21 fitKernelRidge21(const Matrix21& x, const Vec21& y,
                               const KernelSpec21& spec = KernelSpec21{},
                               double lambda = 1e-3);

struct KernelPca21 {
    Matrix21 x;                 // training inputs (centring reference)
    Matrix21 dualComponents;    // rows = components over training points
    Vec21 eigenvalues;          // descending, of the centred kernel matrix
    Vec21 rowMeans;             // kernel row means for centring new points
    double grandMean = 0.0;
    KernelSpec21 spec;
    bool valid = false;
    Vec21 transform(const Vec21& xStar, int components) const;
};
KernelPca21 fitKernelPca21(const Matrix21& x,
                           const KernelSpec21& spec = KernelSpec21{});
std::string kernelPcaJson21(const KernelPca21& k);
std::string kernelPcaExplain21(const KernelPca21& k);

// ---- Bayesian optimisation ----------------------------------------------------
// Acquisitions for maximisation. sigma<=0 degenerates to the deterministic
// improvement (EI) / step function (PI) / mean (UCB).
double expectedImprovement21(double mu, double sigma, double best,
                             double xi = 0.0);
double probImprovement21(double mu, double sigma, double best, double xi = 0.0);
double gpUcb21(double mu, double sigma, double beta = 2.0);

struct BoResult21 {
    Vec21 bestX;
    double bestY = 0.0;
    std::vector<double> bestHistory;  // incumbent after each evaluation
    Matrix21 evaluatedX;
    Vec21 evaluatedY;
    bool valid = false;
};

// Maximise a caller-supplied objective over a box: `initPoints` seeded
// evaluations, then GP + EI over `candidatesPerIter` random candidates per
// iteration. Deterministic for a given seed. Preview/simulation only — the
// objective must be a pure function; nothing here touches hardware.
BoResult21 bayesianOptimize21(
    const std::function<double(const Vec21&)>& objective,
    const std::vector<std::pair<double, double>>& bounds, int iterations = 20,
    int initPoints = 4, int candidatesPerIter = 512,
    std::uint64_t seed = 21);
std::string boJson21(const BoResult21& r);
std::string boExplain21(const BoResult21& r);

}  // namespace lumen::audio21
