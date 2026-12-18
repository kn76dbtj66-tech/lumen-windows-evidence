#pragma once
// LUMEN led26 -- excavation / trench planning (demo only): battered
// cross-section, bank/loose spoil volumes, depth vs a caller
// unsupported-depth limit (support or batter as the alternative),
// spoil-heap setback, edge surcharge and dewatering pump count for
// cable-duct trenches and footing pits. No soil-class or support
// database is bundled; every limit is caller supplied. Distinct
// from led19 foundation geotechnics (finished-footing bearing) and
// led18 flood/drainage (site hydrology). Planning estimates only --
// not an excavation design or certification. Unknown soil
// assessment, support state, depth or limit is an error, never a
// safe trench; a known-unassessed soil is never credited as assessed.
#include "lumen/led26/common.hpp"

namespace lumen::led26 {

// Trapezoid cut: top width = bottom + 2*slope*depth, slope = horizontal
// run per unit vertical (0 = vertical sides).
std::optional<double> trenchTopWidthM(double bottomWidthM, double depthM,
                                      double sideSlopeHPerV);
std::optional<double> trenchCrossSectionM2(double bottomWidthM, double depthM,
                                           double sideSlopeHPerV);
std::optional<double> excavationBankVolumeM3(double lengthM, double bottomWidthM,
                                             double depthM, double sideSlopeHPerV);
// Loose spoil after a caller bulking fraction (>= 0): bank*(1+fraction).
std::optional<double> spoilLooseVolumeM3(double bankVolumeM3, double bulkingFraction);
// Triangular-prism spoil heap height from loose volume, heap length
// and base width: h = 2V/(L*B).
std::optional<double> spoilHeapHeightM(double looseVolumeM3, double heapLengthM,
                                       double heapBaseWidthM);
// Horizontal run one battered side needs: slope*depth.
std::optional<double> batterRunM(double depthM, double sideSlopeHPerV);
// Depth as a fraction of a caller unsupported-depth limit (>1 = over).
std::optional<double> depthFractionOfLimit(double depthM, double limitM);
// Actual setback as a fraction of a caller minimum setback (<1 = short).
std::optional<double> setbackFractionOfMinimum(double setbackM, double minimumM);
// Edge surcharge pressure of a mass on a footprint, kPa.
std::optional<double> surchargePressureKPa(double massKg, double footprintM2);
// Whole pumps needed for a caller inflow at a caller per-pump rate
// (ceil; 0 inflow needs 0). Nullopt on invalid input.
std::optional<std::int64_t> dewateringPumpCount(double inflowM3H,
                                                double pumpRateM3H);
// Egress points so no point is farther than a caller spacing along
// the trench: max(1, ceil(length/spacing)).
std::optional<std::int64_t> trenchEgressCount(double lengthM, double maxSpacingM);

enum class TrenchVerdict {
    Indeterminate,            // missing/unknown -- never within limits
    ExceedsCallerLimitsPlanning,  // depth/setback wholly past a caller limit
    AssessmentIncompletePlanning, // soil known-unassessed
    ConditionalStraddle,      // uncertainty interval crosses a limit
    WithinCallerLimitsPlanning
};
const char* toString(TrenchVerdict v);
int trenchVerdictRank(TrenchVerdict v);  // Indeterminate worst (0)

struct TrenchInput {
    std::string id;
    std::optional<double> lengthM;
    std::optional<double> bottomWidthM;
    std::optional<double> depthM;
    std::optional<double> sideSlopeHPerV;   // 0 = vertical sides
    std::optional<double> spoilSetbackM;    // heap toe to trench edge
    std::optional<bool> supportInstalled;   // shoring/box, caller stated
    std::optional<bool> soilAssessed;       // caller stated
    // Caller-supplied limits, all required (no bundled defaults).
    std::optional<double> maxUnsupportedDepthM;
    std::optional<double> minBatterSlopeHPerV;  // alternative to support
    std::optional<double> minSpoilSetbackM;
    std::optional<double> uncertaintyFraction;  // [0,1), absent = 0
    // Context, reported only (never credited in the verdict).
    std::optional<double> bulkingFraction;
    std::optional<double> inflowM3H;
    std::optional<double> pumpRateM3H;
    std::optional<double> egressMaxSpacingM;
};
struct TrenchReport {
    std::string id;
    TrenchVerdict verdict = TrenchVerdict::Indeterminate;
    std::optional<double> topWidthM;
    std::optional<double> bankVolumeM3;
    std::optional<double> looseSpoilVolumeM3;  // if bulking given
    std::optional<double> depthFractionOfLimit;
    std::optional<double> setbackFractionOfMinimum;
    std::optional<std::int64_t> pumpCount;     // if inflow+rate given
    std::optional<std::int64_t> egressCount;   // if spacing given
    IssueList issues;
};
TrenchReport assessTrench(const TrenchInput& in);
std::vector<TrenchReport> assessTrenchBatch(const std::vector<TrenchInput>& ins);
std::optional<TrenchVerdict> worstTrenchVerdict(const std::vector<TrenchReport>& rs);
std::string trenchReportJson(const TrenchReport& r);
std::string trenchReportsCsv(const std::vector<TrenchReport>& rs);

}  // namespace lumen::led26
