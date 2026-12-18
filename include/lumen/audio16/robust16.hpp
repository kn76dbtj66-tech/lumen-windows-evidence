// LUMEN audio16 — robust statistics and resampling inference for
// feature data with outliers (live levels, onset strengths): quantiles,
// MAD, trimmed/Winsorised means, Theil-Sen / Huber / RANSAC line fits,
// Pearson/Spearman/Kendall correlation, bootstrap confidence intervals
// and permutation tests. Deterministic (seeded) throughout.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio16 {

// Type-7 quantile (linear interpolation, R/NumPy default); p in [0,1].
// Returns 0 on empty input.
double quantile16(std::span<const double> y, double p);
double median16(std::span<const double> y);
// Median absolute deviation (unscaled).
double mad16(std::span<const double> y);
// Mean after dropping `proportion` from each tail (0 <= p < 0.5).
double trimmedMean16(std::span<const double> y, double proportion);
// Mean after clamping to the p / 1-p quantiles.
double winsorizedMean16(std::span<const double> y, double proportion);

struct RobustLine16 {
    bool valid = false;
    double slope = 0.0;
    double intercept = 0.0;
    double residualMad = 0.0;  // MAD of residuals (robust scale)
    double r2 = 0.0;           // ordinary R^2 of the fitted line
    std::size_t inliers = 0;   // RANSAC only; = n for Theil-Sen/Huber
    std::string method;
    std::string diagnosticsJson;
};

// Theil-Sen: median of pairwise slopes (breakdown 29%). O(n^2) pairs;
// exact for the feature-series sizes used here.
RobustLine16 theilSen(std::span<const double> x, std::span<const double> y);
// Huber M-estimation by IRLS; delta in robust-sigma units (1.345 classic).
RobustLine16 huberRegression(std::span<const double> x,
                             std::span<const double> y, double delta = 1.345,
                             int iterations = 50);
// RANSAC line fit: deterministic seeded sampling, inlier threshold in
// y units, final least-squares refit on the inlier set.
RobustLine16 ransacLine(std::span<const double> x, std::span<const double> y,
                        double threshold, int iterations = 500,
                        std::uint32_t seed = 12345);

double pearson16(std::span<const double> x, std::span<const double> y);
// Spearman rank correlation (average ranks for ties).
double spearman16(std::span<const double> x, std::span<const double> y);
// Kendall tau-b (tie-corrected).
double kendallTauB16(std::span<const double> x, std::span<const double> y);

struct BootstrapResult16 {
    bool valid = false;
    double mean = 0.0;
    double standardError = 0.0;
    double ciLow = 0.0;   // percentile interval at level 1-alpha
    double ciHigh = 0.0;
    int resamples = 0;
    std::string diagnosticsJson;
};

// Percentile bootstrap CI for the mean, seeded/deterministic.
BootstrapResult16 bootstrapMeanCi(std::span<const double> y,
                                  int resamples = 2000,
                                  std::uint32_t seed = 987654321,
                                  double alpha = 0.05);

struct PermutationResult16 {
    bool valid = false;
    double observedDiff = 0.0;  // mean(a) - mean(b)
    double pValue = 1.0;        // two-sided, (k+1)/(n+1) corrected
    int permutations = 0;
    std::string diagnosticsJson;
};

// Two-sample permutation test on the difference of means.
PermutationResult16 permutationTest(std::span<const double> a,
                                    std::span<const double> b,
                                    int permutations = 2000,
                                    std::uint32_t seed = 2463534242u);

std::string explainRobustLine(const RobustLine16& r);

}  // namespace lumen::audio16
