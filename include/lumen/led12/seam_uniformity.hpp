#pragma once
// LUMEN led12 -- cabinet seam uniformity planning (demo only).
// Models: seam gap/offset angular subtense vs 1 arcmin (20/20) acuity,
// luminance step vs a 1% Weber just-noticeable difference, tolerance
// stack-up (worst-case sum and root-sum-square, each tolerance taken
// as a +/-3 sigma bound for the within-limit probability), equal shim
// distribution under a per-seam cap, per-column gradient smoothing,
// and a least-squares flatness plane through measured points.
// Planning/preview only: nothing is measured or adjusted on hardware.
#include "lumen/led12/common.hpp"

namespace lumen::led12 {

inline constexpr double kAcuityArcmin = 1.0;   // 20/20 reference
inline constexpr double kWeberJnd01 = 0.01;    // 1% luminance JND

struct SeamSpec {
    std::string id = "S1";
    double gapMm = 0.5;        // physical gap between cabinets
    double pitchMm = 2.6;      // pixel pitch
    double offsetMm = 0.2;     // vertical misalignment across the seam
    double leftNits = 800.0;   // luminance left of seam
    double rightNits = 820.0;  // luminance right of seam
};

IssueList validateSeam(const SeamSpec& seam);
double gapPitchRatio(double gapMm, double pitchMm);          // 0 if invalid
double angularArcmin(double sizeMm, double distanceM);       // 0 if invalid
// Exact inverses of angularArcmin; nullopt on invalid input.
std::optional<double> maxSizeMmForArcmin(double arcmin, double distanceM);
std::optional<double> minDistanceMForArcmin(double sizeMm, double arcmin);
double luminanceStep01(double leftNits, double rightNits);   // |a-b|/mean

struct SeamReport {
    bool ok = false;
    std::string id;
    double gapRatio = 0.0;        // gap / pitch
    double gapArcmin = 0.0;
    double offsetArcmin = 0.0;
    double step01 = 0.0;          // luminance step, fraction of mean
    double jndMultiple = 0.0;     // step01 / kWeberJnd01
    bool gapVisible = false;      // gapArcmin > acuity
    bool offsetVisible = false;
    bool stepVisible = false;     // jndMultiple > 1
    IssueList issues;
};
SeamReport analyzeSeam(const SeamSpec& seam, double viewingDistanceM);

struct SeamWallReport {
    bool ok = false;
    std::vector<SeamReport> seams;  // input order preserved
    std::size_t visibleCount = 0;   // seams with any visible defect
    double worstGapArcmin = 0.0;
    double worstJndMultiple = 0.0;
    std::string worstSeamId;        // largest gapArcmin, "" if none
    IssueList issues;
};
SeamWallReport analyzeSeams(const std::vector<SeamSpec>& seams,
                            double viewingDistanceM);

// Tolerance stack-up along one axis.
struct Tolerance {
    std::string id;
    double plusMinusMm = 0.1;  // symmetric bound, taken as 3 sigma
};
struct StackUp {
    bool ok = false;
    double worstCaseMm = 0.0;  // sum of bounds
    double rssMm = 0.0;        // sqrt(sum of squares)
    double sigmaMm = 0.0;      // rss / 3
    double probWithin01 = 0.0; // P(|total| <= limit), normal model
    IssueList issues;
};
StackUp stackUp(const std::vector<Tolerance>& tolerances, double limitMm);

// Split a total correction equally over seams; nullopt when the equal
// share would exceed the per-seam cap (reported, not approximated by
// over-shimming some seams) or on invalid input.
std::optional<std::vector<double>> distributeShims(double totalMm,
                                                   int seamCount,
                                                   double maxPerSeamMm);

struct RampPlan {
    bool ok = false;
    int columns = 0;          // smoothing width in pixel columns
    double perColumnStep01 = 0.0;
    double widthMm = 0.0;     // columns * pitch
    IssueList issues;
};
// Columns needed so each column-to-column step <= maxStep01 (<= JND to
// hide the seam); a zero step needs zero columns.
RampPlan planSmoothingRamp(double step01, double maxStep01, double pitchMm);

// Least-squares plane z = a*x + b*y + c (x,y in metres, z in mm).
struct FlatnessPoint { double xM = 0.0; double yM = 0.0; double zMm = 0.0; };
struct FlatnessReport {
    bool ok = false;
    double aMmPerM = 0.0, bMmPerM = 0.0, cMm = 0.0;
    double tiltDeg = 0.0;       // atan(|gradient| / 1000)
    double maxResidualMm = 0.0;
    double rmsResidualMm = 0.0;
    IssueList issues;
};
FlatnessReport fitFlatnessPlane(const std::vector<FlatnessPoint>& points,
                                double residualLimitMm = 1.0);

std::string seamCsv(const std::vector<SeamSpec>& seams,
                    const SeamWallReport& wall);
std::string seamJson(const SeamWallReport& wall, const StackUp& stack);
std::string seamReportText(const SeamWallReport& wall, const StackUp& stack,
                           const FlatnessReport& flatness);
std::string explainSeamAI(const SeamWallReport& wall);

}  // namespace lumen::led12
