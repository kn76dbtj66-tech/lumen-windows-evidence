#pragma once
// LUMEN led3 panel calibration: measured primaries/white -> per-panel RGB
// gains that hit a common target white + luminance, uniformity flattening,
// seam risk between neighbours, aging/temperature derating, gamma LUTs,
// calibration sessions with CSV import and JSON/CSV/report export.
//
// Model: each primary is xyY (chromaticity + luminance at full drive). The
// 3x3 matrix of primary XYZ columns times the gain vector gives the white
// XYZ, so gains are an exact linear solve -- no iteration, no hidden state.
// If the solve needs a gain > 1 the panel simply cannot reach the target
// luminance at that white point: gains are scaled down proportionally
// (white point preserved) and the achievable luminance is reported. A
// negative gain means the target white is outside the panel gamut.
#include "lumen/led3/common.hpp"

namespace lumen::led3 {

// ------------------------------------------------------------ colour basics
struct Xy { double x = 0, y = 0; bool operator==(const Xy&) const = default; };
struct Xyz { double x = 0, y = 0, z = 0; bool operator==(const Xyz&) const = default; };
struct Lab { double l = 0, a = 0, b = 0; };

[[nodiscard]] Xyz xyYToXyz(Xy xy, double luminanceY) noexcept; // y<=0 -> zero
[[nodiscard]] Xy xyzToXy(Xyz v) noexcept;                      // sum<=0 -> {0,0}
[[nodiscard]] Lab xyzToLab(Xyz v, Xyz referenceWhite) noexcept;
[[nodiscard]] double deltaE76(Lab a, Lab b) noexcept;
[[nodiscard]] double deltaXy(Xy a, Xy b) noexcept; // euclidean in xy

enum class WhitePreset { D65, D63, D50, Tungsten3200, Cool9300 };
[[nodiscard]] Xy whitePresetXy(WhitePreset p) noexcept;
[[nodiscard]] const char* toString(WhitePreset p) noexcept;
// Planckian-locus approximation (Kim et al.), valid ~1667..25000 K.
// Returns nullopt outside that range instead of extrapolating silently.
[[nodiscard]] std::optional<Xy> kelvinToXy(double kelvin) noexcept;

enum class GamutPreset { SrgbRec709, DciP3, Rec2020 };
struct Primaries { Xy r, g, b; };
[[nodiscard]] Primaries gamutPrimaries(GamutPreset p) noexcept;
[[nodiscard]] double gamutAreaXy(Primaries p) noexcept; // xy triangle area
// Area ratio of measured vs reference gamut (1.0 = same area). This is an
// area comparison, NOT a coverage intersection; named accordingly.
[[nodiscard]] double gamutAreaRatio(Primaries measured, GamutPreset ref) noexcept;
[[nodiscard]] bool xyInsideGamut(Xy point, Primaries p) noexcept; // barycentric

// ------------------------------------------------------------- measurements
struct PanelMeasurement {
    std::string id;
    std::string serial;
    std::string batch;          // production batch (mixing batches = seam risk)
    Primaries primaries{};      // measured chromaticities at full drive
    double lumR = 0, lumG = 0, lumB = 0; // nits, each channel alone at 100%
    Xy measuredWhite{};         // white at 100/100/100 (as-found)
    double measuredWhiteNits = 0;
    double measuredGamma = 2.2;
    double temperatureC = 25.0; // panel temperature during measurement
    double ageHours = 0;        // powered hours at measurement time
    // Uniformity grid of white luminance samples (row-major, uniCols x uniRows).
    std::vector<double> uniformity;
    int uniCols = 0, uniRows = 0;
    std::int64_t deadPixels = 0;
    std::int64_t totalPixels = 0;
};
[[nodiscard]] IssueList validateMeasurement(const PanelMeasurement& m);

struct CalTarget {
    Xy white = whitePresetXy(WhitePreset::D65);
    double luminanceNits = 800.0;
    double gamma = 2.2;
    double maxDeltaE = 3.0;            // white-point tolerance after correction
    double maxUniformityDevPct = 5.0;  // allowed +/- deviation from grid mean
    double maxDeadPixelPpm = 50.0;
};

struct PanelCorrection {
    std::string panelId;
    double gainR = 1, gainG = 1, gainB = 1; // 0..1 drive multipliers
    double achievableNits = 0;  // max white luminance at the target white point
    double predictedNits = 0;   // luminance after applying these gains
    Xy predictedWhite{};
    double deltaEWhite = 0;     // predicted vs target white (Lab, target ref)
    bool reachable = false;     // target luminance reached with gains <= 1
    bool inGamut = false;       // target white inside measured gamut
    IssueList issues;
    [[nodiscard]] bool ok() const { return !hasErrors(issues); }
};
// Exact gain solve for one panel. Never returns gains outside [0,1].
[[nodiscard]] PanelCorrection computeCorrection(const PanelMeasurement& m,
                                                const CalTarget& target);
// Max white luminance this panel can produce at `white` (inf if degenerate
// input is reported as 0). Used to pick a common wall target.
[[nodiscard]] double maxLuminanceAtWhite(const PanelMeasurement& m, Xy white);

// --------------------------------------------------------------- uniformity
struct UniformityStats {
    bool valid = false;
    double min = 0, max = 0, mean = 0, stdDev = 0;
    double maxDevPct = 0;       // worst |sample-mean|/mean, percent
    std::size_t worstIndex = 0; // index of the worst-deviating sample
    double minMaxRatio = 0;     // min/max, 1.0 = perfectly flat
};
[[nodiscard]] UniformityStats analyzeUniformity(const PanelMeasurement& m);
enum class FlattenMode { ToMin, ToMeanCapped };
// Per-cell gain map flattening the grid. ToMin: every cell scaled to the
// dimmest cell (exact flat, costs luminance). ToMeanCapped: scaled toward
// the mean but never boosted above 1.0 (bright cells pulled down, dim cells
// left as-is). Gains are clamped to [minGain, 1].
[[nodiscard]] std::vector<double> uniformityGainMap(const PanelMeasurement& m,
                                                    FlattenMode mode,
                                                    double minGain = 0.5);

// ------------------------------------------------------------ wall / seams
struct PanelPosition { std::string panelId; int row = 0, col = 0; };
enum class SeamRisk { Low, Medium, High };
[[nodiscard]] const char* toString(SeamRisk r) noexcept;
struct SeamFinding {
    std::string panelA, panelB; // neighbours (right or below)
    double luminanceDiffPct = 0; // |a-b| / mean, measured white nits
    double deltaEWhite = 0;      // as-found whites, Lab vs D65 reference
    bool batchMismatch = false;
    SeamRisk risk = SeamRisk::Low;
};
// Neighbour pairs from grid positions; unknown/duplicate ids are issues.
[[nodiscard]] std::vector<SeamFinding> seamReport(
    const std::vector<PanelMeasurement>& panels,
    const std::vector<PanelPosition>& positions, IssueList* issues = nullptr);

struct WallCalOptions {
    // Reject luminance outliers (median/MAD) when choosing the common target
    // so one tired panel does not dim the whole wall; rejected panels are
    // still corrected (they will just run dimmer) and flagged.
    bool rejectOutliers = false;
    double outlierMadFactor = 3.5; // modified z-score threshold
    double headroomPct = 0;        // run common target this % below the max
};
struct WallCalibration {
    CalTarget targetUsed{};
    double commonAchievableNits = 0; // before headroom
    std::vector<PanelCorrection> corrections; // input order
    std::vector<std::string> outlierIds;
    double meanDeltaE = 0, maxDeltaE = 0;
    IssueList issues;
    [[nodiscard]] bool ok() const { return !hasErrors(issues); }
    [[nodiscard]] const PanelCorrection* find(const std::string& panelId) const;
};
// Common target = min achievable luminance across (non-outlier) panels,
// capped by target.luminanceNits; every panel corrected to that luminance.
[[nodiscard]] WallCalibration calibrateWall(const std::vector<PanelMeasurement>& panels,
                                            const CalTarget& target,
                                            const WallCalOptions& opt = {});

// ------------------------------------------------------- aging / temperature
// Exponential luminance decay: L(h) = L0 * 0.5^(h / halfLifeHours).
[[nodiscard]] double predictLuminance(double nitsNow, double extraHours,
                                      double halfLifeHours) noexcept;
// Hours until luminance falls to `fraction` of now (e.g. 0.7 = L70).
// Returns -1 for invalid input.
[[nodiscard]] double hoursToFraction(double fraction, double halfLifeHours) noexcept;
// Linear temperature derate above `referenceC` (default -0.3%/degC, typical
// LED wall planning figure; configurable, advisory only).
[[nodiscard]] double temperatureDerateFactor(double temperatureC, double referenceC = 25.0,
                                             double pctPerDegC = 0.3) noexcept;
[[nodiscard]] double effectiveLuminance(const PanelMeasurement& m, double atTemperatureC,
                                        double extraHours = 0,
                                        double halfLifeHours = 50000.0) noexcept;

// ---------------------------------------------------------------- gamma LUT
// Pre-correction LUT so a panel with `measuredGamma` displays `targetGamma`:
// out = clamp(blackLevel + (1-blackLevel) * in^(target/measured)).
// size must be >= 2 (256 / 1024 typical); invalid input -> empty vector.
[[nodiscard]] std::vector<double> makeGammaLut(std::size_t size, double measuredGamma,
                                               double targetGamma, double blackLevel = 0.0);
[[nodiscard]] bool lutIsMonotonic(const std::vector<double>& lut) noexcept;
// Apply LUT + channel gain to an 8-bit value (nearest LUT entry, rounded).
[[nodiscard]] std::uint8_t applyLut8(const std::vector<double>& lut, double gain,
                                     std::uint8_t value) noexcept;

// ----------------------------------------------------------------- sessions
struct CalSession {
    std::string id;
    std::int64_t createdUnix = 0;
    std::string instrument;   // e.g. colorimeter model (free text)
    std::string operatorName;
    CalTarget target{};
    std::vector<PanelMeasurement> panels;
};
// Recalibration is due when the session is older than maxAgeDays, or any
// panel has aged more than maxPanelHours since measurement (caller supplies
// current powered hours per panel id via `currentAgeHours`, same order).
[[nodiscard]] bool recalibrationDue(const CalSession& s, std::int64_t nowUnix,
                                    double maxAgeDays,
                                    const std::vector<double>& currentAgeHours = {},
                                    double maxPanelHours = 2000.0);
// CSV import: header row required, columns:
// id,serial,batch,r_x,r_y,g_x,g_y,b_x,b_y,lum_r,lum_g,lum_b,white_x,white_y,
// white_nits,gamma,temp_c,age_hours,dead_pixels,total_pixels
// Bad rows are skipped and reported; good rows keep file order.
[[nodiscard]] std::vector<PanelMeasurement> parseMeasurementsCsv(const std::string& text,
                                                                 IssueList& issues);
[[nodiscard]] std::string measurementsToCsv(const std::vector<PanelMeasurement>& panels);
[[nodiscard]] std::string wallCalibrationToCsv(const WallCalibration& w);
[[nodiscard]] std::string wallCalibrationToJson(const WallCalibration& w);
[[nodiscard]] std::string wallCalibrationReport(const WallCalibration& w);

// ----------------------------------------------------------------- AI hooks
// Read/suggest/explain only; applying a suggestion is an explicit operator
// action elsewhere (AGENTS.md AI-native rule).
struct TargetSuggestion {
    CalTarget target{};
    double confidence = 0; // 0..1
    std::string rationale;
};
[[nodiscard]] TargetSuggestion suggestTarget(const std::vector<PanelMeasurement>& panels,
                                             WhitePreset white = WhitePreset::D65);
[[nodiscard]] std::vector<std::string> explainWallCalibration(const WallCalibration& w);

} // namespace lumen::led3
