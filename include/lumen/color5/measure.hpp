#pragma once
// LUMEN color5 — measurement-session depth: XYZ sample statistics, MAD
// outlier rejection, repeatability, drift regression, Monte-Carlo
// uncertainty propagation to deltaE, tolerance ellipsoids and session
// reports (text/CSV). Builds on lumen::color calibration primitives.
// Demo mode only: samples are supplied data, no instrument is driven.
#include "lumen/color/color.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::color5 {

using color::Xy;
using color::Xyz;

struct XyzSample {
    Xyz xyz{};
    double timeSec = 0;
    std::string label;
};

Xyz averageXyz(const std::vector<Xyz>& values);
Xyz weightedAverageXyz(const std::vector<Xyz>& values,
                       const std::vector<double>& weights);
Xyz medianXyz(const std::vector<Xyz>& values); // component-wise median

struct SampleStats {
    std::size_t count = 0;
    Xyz mean{}, median{}, stdDev{}; // population std-dev per component
    double meanY = 0, minY = 0, maxY = 0;
    double yCoefficientOfVariation = 0; // stdY / meanY (0 if meanY == 0)
};
SampleStats sampleStats(const std::vector<XyzSample>& samples);

// Reject samples whose CIEDE2000 distance from the median colour is a MAD
// outlier: keep dE <= median(dE) + max(threshold * 1.4826 * MAD, minKeep).
// Input order preserved; <= 2 samples are returned unchanged.
std::vector<XyzSample> rejectOutliers(const std::vector<XyzSample>& samples,
                                      double madThreshold = 3.5,
                                      double minKeepDeltaE = 0.5);

struct Repeatability {
    double meanDeltaE = 0; // vs the mean colour
    double maxDeltaE = 0;
    double stdYPercent = 0;
    bool empty = true;
};
Repeatability repeatability(const std::vector<XyzSample>& samples);

struct DriftReport {
    double hours = 0;
    double slopeYPerHour = 0;      // linear regression of Y vs time
    double slopeXyPerHour = 0;     // regression slope magnitude in xy
    double deltaEFirstLast = 0;    // CIEDE2000 first -> last sample
    double yChangePercent = 0;     // (lastY-firstY)/firstY * 100
    bool valid = false;            // needs >= 2 samples spanning time > 0
};
DriftReport driftReport(const std::vector<XyzSample>& samples);

// Monte-Carlo: perturb `target` by independent gaussian sigma per XYZ
// component (seeded, deterministic) and report the deltaE2000 spread.
struct UncertaintyReport {
    double meanDeltaE = 0, p95DeltaE = 0, maxDeltaE = 0;
    std::size_t trials = 0;
};
UncertaintyReport monteCarloDeltaE(const Xyz& target, const Xyz& sigma,
                                   std::size_t trials = 2000,
                                   std::uint64_t seed = 42);

// Axis-aligned tolerance ellipsoid in XYZ.
struct XyzTolerance {
    Xyz center{};
    Xyz radii{0.01, 0.01, 0.01};
};
double toleranceDistance(const Xyz& xyz, const XyzTolerance& tol); // <=1 pass
bool withinTolerance(const Xyz& xyz, const XyzTolerance& tol);

// Indices of samples sorted by deltaE2000 to a target (best first).
std::vector<std::size_t> rankByDeltaE(const std::vector<XyzSample>& samples,
                                      const Xyz& target);

struct MeasurementSession {
    std::string name;
    Xyz target{};
    double toleranceDeltaE = 1.0;
    std::vector<XyzSample> samples;
};
struct SessionReport {
    SampleStats stats;
    Repeatability repeat;
    DriftReport drift;
    double meanDeltaEToTarget = 0;
    double maxDeltaEToTarget = 0;
    double fractionWithinTolerance = 0;
    bool pass = false; // mean within tolerance and no sample beyond 2x it
};
SessionReport analyzeSession(const MeasurementSession& session);
std::string sessionToCsv(const MeasurementSession& session);
std::string sessionReportText(const MeasurementSession& session);

} // namespace lumen::color5
