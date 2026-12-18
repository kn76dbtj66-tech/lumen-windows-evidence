#pragma once
// LUMEN led23 -- measurement-uncertainty planning (demo only):
// Type A / Type B standard uncertainties, combined uncertainty
// with sensitivity coefficients and correlations, expanded
// uncertainty, Welch-Satterthwaite effective degrees of freedom
// and guard-banded conformity decisions for LED/PA measurement
// work. Distinct from led3 colour calibration (fitting panel
// primaries): this is the uncertainty budget around any result.
// Planning estimates only -- not a metrology assessment or
// certification. Unknown components, measured values or limits
// are errors and are never treated as conforming.
#include "lumen/led23/common.hpp"

namespace lumen::led23 {

enum class Distribution { Normal, Rectangular, Triangular, UShape };
const char* toString(Distribution d);
std::optional<Distribution> parseDistribution(const std::string& s);
// Divisor converting a half-width to a standard uncertainty:
// normal k (caller), rectangular sqrt(3), triangular sqrt(6),
// U-shaped sqrt(2).
std::optional<double> distributionDivisor(Distribution d,
                                          double coverageK = 2.0);
std::optional<double> standardUncertainty(double halfWidth, Distribution d,
                                          double coverageK = 2.0);
// Digital resolution: u = resolution / sqrt(12).
std::optional<double> resolutionUncertainty(double resolution);
// Drift over an interval as a rectangular half-width.
std::optional<double> driftUncertainty(double driftPerDay, double days);

// Type A from repeated readings. Any non-finite reading poisons
// the result (an unknown reading is never silently dropped).
std::optional<double> sampleMean(const std::vector<double>& readings);
std::optional<double> sampleStdDev(const std::vector<double>& readings);
std::optional<double> typeAUncertainty(const std::vector<double>& readings);

struct UncertaintyComponent {
    std::string id;
    std::optional<double> standardUncertainty;  // unknown = error
    double sensitivity = 1.0;                   // c_i, may be negative
    std::optional<double> degreesOfFreedom;     // absent = infinite
};
struct Correlation {
    std::size_t first = 0, second = 0;
    double coefficient = 0.0;  // in [-1,1]
};
// Combined standard uncertainty u_c (root-sum-square plus
// correlation cross terms). nullopt on any unknown/invalid
// component, bad correlation, or a negative variance sum.
std::optional<double> combinedUncertainty(
    const std::vector<UncertaintyComponent>& components,
    const std::vector<Correlation>& correlations = {});
// Variance share (%) of each component, uncorrelated view;
// nullopt on invalid input or zero total variance.
std::optional<std::vector<double>> contributionSharesPercent(
    const std::vector<UncertaintyComponent>& components);
// Welch-Satterthwaite effective dof; +infinity when every
// component has infinite dof, nullopt on invalid input.
std::optional<double> effectiveDegreesOfFreedom(
    const std::vector<UncertaintyComponent>& components);
std::optional<double> expandedUncertainty(double combinedU, double k);
// Standard-normal quantile (Acklam approximation), p in (0,1);
// coverage factor for a two-sided confidence in (0,1).
std::optional<double> normalQuantile(double p);
std::optional<double> coverageFactorForConfidence(double confidence01);
std::optional<double> relativeUncertaintyPercent(double u, double value);
// Amplitude dB <-> percent, for level measurements.
std::optional<double> dbToPercentAmplitude(double db);
std::optional<double> percentToDbAmplitude(double percent);

// Guard-banded acceptance limits: shrink the specification by
// guardFactor * U (factor caller-supplied, typically 1).
std::optional<double> guardedUpperLimit(double specUpper, double expandedU,
                                        double guardFactor = 1.0);
std::optional<double> guardedLowerLimit(double specLower, double expandedU,
                                        double guardFactor = 1.0);

enum class ConformityVerdict {
    Indeterminate,           // missing/unknown -- never conforming
    GuardedAcceptPlanning,   // whole interval inside the spec
    ConditionalStraddle,     // interval crosses a limit: undecided
    GuardedRejectPlanning    // whole interval outside the spec
};
const char* toString(ConformityVerdict v);
int conformityVerdictRank(ConformityVerdict v);  // Indeterminate worst

struct UncertaintyInput {
    std::string id;
    std::vector<UncertaintyComponent> components;
    std::vector<Correlation> correlations;
    std::optional<double> coverageK;        // absent = 2 (planning)
    std::optional<double> measuredValue;
    std::optional<double> specLower;        // at least one limit
    std::optional<double> specUpper;
};
struct UncertaintyReport {
    std::string id;
    ConformityVerdict verdict = ConformityVerdict::Indeterminate;
    std::optional<double> combinedU;
    std::optional<double> expandedU;
    std::optional<double> effectiveDof;
    std::optional<double> dominantSharePercent;
    std::string dominantComponentId;
    IssueList issues;
};
UncertaintyReport assessUncertainty(const UncertaintyInput& in);
std::vector<UncertaintyReport> assessUncertaintyBatch(
    const std::vector<UncertaintyInput>& ins);
std::optional<ConformityVerdict> worstConformityVerdict(
    const std::vector<UncertaintyReport>& rs);
std::string uncertaintyReportJson(const UncertaintyReport& r);
std::string uncertaintyReportsCsv(const std::vector<UncertaintyReport>& rs);

}  // namespace lumen::led23
