// LUMEN audio16 — convex / constrained optimisation for preview
// allocation problems (intensity budgets across fixtures/sections,
// sparse feature weights, monotone envelopes): simplex/box projection,
// FISTA lasso, Lawson-Hanson NNLS, isotonic regression (PAVA),
// capped water-filling allocation, Nelder-Mead and golden-section
// search. All results are suggestions; nothing drives output.
#pragma once
#include "lumen/audio16/graph16.hpp"  // Matrix16
#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio16 {

// Euclidean projection onto {x >= 0, sum x = sum} (sum >= 0).
std::vector<double> projectSimplex(std::span<const double> v, double sum = 1.0);
// Euclidean projection onto the box [lo, hi]^n.
std::vector<double> projectBox(std::span<const double> v, double lo, double hi);

struct LassoResult16 {
    bool valid = false;
    std::vector<double> coefficients;
    double objective = 0.0;  // 0.5||Ax-b||^2 + lambda||x||_1
    double residualNorm = 0.0;
    int iterations = 0;
    std::string diagnosticsJson;
};

// Lasso by FISTA with step 1/L, L = largest eigenvalue of A^T A
// (power iteration). Deterministic, zero initialisation.
LassoResult16 lassoFista(const Matrix16& a, std::span<const double> b,
                         double lambda, int iterations = 1000);

struct NnlsResult16 {
    bool valid = false;
    std::vector<double> coefficients;  // >= 0
    double residualNorm = 0.0;
    int activeCount = 0;  // coefficients > 0
    std::string diagnosticsJson;
};

// Non-negative least squares min ||Ax-b||, x >= 0 (Lawson-Hanson
// active set; subproblems via normal equations + Gaussian elimination).
NnlsResult16 nnls(const Matrix16& a, std::span<const double> b);

struct IsotonicResult16 {
    bool valid = false;
    std::vector<double> fitted;  // monotone (non-decreasing if increasing)
    int blocks = 0;              // constant segments in the fit
    double sse = 0.0;
    std::string diagnosticsJson;
};

// Weighted isotonic regression by the pool-adjacent-violators algorithm.
IsotonicResult16 isotonicRegression(std::span<const double> y,
                                    std::span<const double> weights = {},
                                    bool increasing = true);

struct WaterFillingResult16 {
    bool valid = false;
    std::vector<double> allocation;  // 0 <= x_i <= cap_i, sum <= budget
    double used = 0.0;
    double waterLevel = 0.0;  // mu: x_i = clamp(mu - 1/gain_i, 0, cap_i)
    double objective = 0.0;   // sum log(1 + gain_i x_i)
    std::string diagnosticsJson;
};

// Maximise sum_i log(1 + gain_i x_i) subject to sum x <= budget and
// 0 <= x_i <= cap_i (caps empty = uncapped). Exact KKT solution by
// bisection on the water level. Gains <= 0 receive nothing.
WaterFillingResult16 waterFilling(std::span<const double> gains, double budget,
                                  std::span<const double> caps = {});

struct NelderMeadResult16 {
    bool valid = false;
    std::vector<double> x;
    double value = 0.0;
    int evaluations = 0;
    bool converged = false;
    std::string diagnosticsJson;
};

// Nelder-Mead simplex minimisation (derivative-free). step is the
// initial simplex edge per coordinate (scalar, applied to all).
NelderMeadResult16 nelderMead(const std::function<double(const std::vector<double>&)>& f,
                              std::span<const double> x0, double step = 0.5,
                              int maxEvaluations = 2000, double tol = 1e-10);

struct GoldenResult16 {
    bool valid = false;
    double x = 0.0;
    double value = 0.0;
    int evaluations = 0;
    std::string diagnosticsJson;
};

// Golden-section minimisation of a unimodal scalar function on [a,b].
GoldenResult16 goldenSectionMin(const std::function<double(double)>& f,
                                double a, double b, double tol = 1e-10);

std::string explainWaterFilling(const WaterFillingResult16& r);

}  // namespace lumen::audio16
