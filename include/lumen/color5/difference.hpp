#pragma once
// LUMEN color5 — colour-difference depth: CMC(l:c), weighted CIEDE2000
// (kL/kC/kH), CIE94 textile weights, OKLab difference, tolerance verdicts,
// batch statistics and palette distinguishability. Core CIE76/94/2000 live
// in lumen::color; this layer adds the metrics consoles/QC actually dial in.
// Demo mode only.
#include "lumen/color/color.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::color5 {

using color::Lab;
using color::Srgb;

enum class DeltaEMetric {
    Cie76,
    Cie94GraphicArts,
    Cie94Textiles,
    Cmc21,          // CMC(2:1) — acceptability, common QC default
    Cmc11,          // CMC(1:1) — perceptibility
    Ciede2000,
    Ciede2000Textiles, // CIEDE2000 with kL = 2
    OkLab,          // euclidean OKLab * 100
};
const char* deltaEMetricName(DeltaEMetric m);
std::optional<DeltaEMetric> deltaEMetricFromName(const std::string& name);

// CMC(l:c). Asymmetric by design: `reference` is the standard, `sample`
// the batch/production colour (SL/SC/SH are computed from the reference).
double deltaECmc(const Lab& reference, const Lab& sample, double l = 2.0,
                 double c = 1.0);
// CIEDE2000 with parametric weights (1,1,1 == lumen::color::deltaE2000).
double deltaE2000Weighted(const Lab& a, const Lab& b, double kL = 1.0,
                          double kC = 1.0, double kH = 1.0);
// Lightness/chroma/hue weighted difference in LCh(ab) terms.
double deltaEWeightedLch(const Lab& a, const Lab& b, double wL = 1.0,
                         double wC = 1.0, double wH = 1.0);

double deltaE(const Lab& a, const Lab& b, DeltaEMetric metric);
double deltaE(const Srgb& a, const Srgb& b, DeltaEMetric metric);

// ------------------------------------------------------------ tolerances
struct Tolerance {
    double pass = 1.0; // deltaE <= pass  -> Pass
    double warn = 2.0; // deltaE <= warn  -> Warn, else Fail
};
enum class ToleranceVerdict { Pass, Warn, Fail };
const char* toleranceVerdictName(ToleranceVerdict v);
ToleranceVerdict toleranceVerdict(double deltaEValue, const Tolerance& tol);
// Letter grade A (<=0.5) .. F (>6) for report cards; thresholds documented
// in the implementation and intended for console QC, not certification.
char deltaEGrade(double deltaEValue);
// Rough just-noticeable-difference count (1 JND ~= 2.3 deltaE76 units).
double jndCount(double deltaE76Value);
enum class Perceptibility { Imperceptible, Close, Noticeable, Obvious, Different };
const char* perceptibilityName(Perceptibility p);
Perceptibility perceptibility(double deltaEValue);

// ---------------------------------------------------------------- batches
struct DeltaEStats {
    std::size_t count = 0;
    double mean = 0, median = 0, p95 = 0, min = 0, max = 0;
    double fractionWithin = 0; // share <= the tolerance used
};
DeltaEStats deltaEStats(std::vector<double> values, double tolerance = 1.0);
// Index-wise palette comparison (min length wins; empty -> empty stats).
DeltaEStats comparePalettes(const std::vector<Srgb>& a,
                            const std::vector<Srgb>& b,
                            DeltaEMetric metric = DeltaEMetric::Ciede2000,
                            double tolerance = 1.0);

struct NearestResult {
    std::size_t index = 0;
    double deltaE = 0;
};
std::optional<NearestResult> nearestByMetric(
    const Srgb& target, const std::vector<Srgb>& candidates,
    DeltaEMetric metric = DeltaEMetric::Ciede2000);

// Full pairwise matrix (symmetric metrics; CMC uses row as reference).
std::vector<std::vector<double>> pairwiseDeltaE(
    const std::vector<Srgb>& colors,
    DeltaEMetric metric = DeltaEMetric::Ciede2000);
// Smallest pairwise difference; +inf for fewer than 2 colours.
double minPairwiseDeltaE(const std::vector<Srgb>& colors,
                         DeltaEMetric metric = DeltaEMetric::Ciede2000);
// Greedy count of colours mutually at least `threshold` apart (input order).
std::size_t countDistinguishable(const std::vector<Srgb>& colors,
                                 double threshold,
                                 DeltaEMetric metric = DeltaEMetric::Ciede2000);

} // namespace lumen::color5
