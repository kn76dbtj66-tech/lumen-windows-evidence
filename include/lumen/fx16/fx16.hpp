#pragma once
// LUMEN fx16 — perception, optics & photometric truth (depth 16).
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx13 synthesises from space, fx14 knows mounts/volumes/limits, fx15
// knows time and life. fx16 knows what light DOES once it leaves the
// fixture and what a human / camera actually perceives:
//   * Colour science — sRGB<->linear<->XYZ<->Lab/LCh (D65), CIEDE2000,
//     Kelvin<->RGB, McCamy CCT, Bradford chromatic adaptation, colour-
//     vision-deficiency simulation + palette distinguishability audit,
//     and NNLS emitter mixing (RGB/RGBW/RGBWAUV -> target XYZ, bounded
//     drives, optional power penalty, residual in deltaE).
//   * Photometrics — beam profiles (top-hat/Gaussian/cosine-power),
//     candela->lux inverse-square + cosine incidence, illuminance grids
//     with uniformity/coverage statistics, and an NNLS wash solver that
//     picks source dimmers to hit a target lux field (never >1).
//   * Optics — throw/image size, required zoom, gobo focus blur and
//     depth of field, iris area, frost diffusion (flux-conserving peak
//     loss), barn-door shutter clipping of the beam footprint polygon,
//     rotating-prism facet directions.
//   * Atmosphere — Beer-Lambert extinction, Koschmieder visibility,
//     Henyey-Greenstein phase, single-scattering volumetric beam
//     brightness by Simpson ray marching, haze bake from a viewpoint.
//   * Perception — luminance adaptation state, Weber/Michelson contrast,
//     Stevens brightness, Ferry-Porter critical flicker fusion, visual
//     angle, UGR-style glare, perceptually uniform (CIE L*) dimmer
//     levels, retinal-persistence bake transform.
//   * Camera — exposure value / shutter / aperture, PWM flicker percent
//     and a simplified flicker-risk model (NOT a compliance claim),
//     frame-rate alias frequency, rolling-shutter band count and the
//     analytic exposure-window banding severity.
//   * Energy/thermal — bake energy/peak/average power, cost and CO2,
//     thermal derating curve and exact first-order junction heating.
// Everything is deterministic. NaN means "not driven" and is preserved
// where a function consumes a bake. Positions are metres, right-handed
// (fx13/fx14). Angles in degrees unless a name says Rad. All photometric
// figures are model estimates from caller-supplied candela, not
// measurements of a real fixture.
#include "lumen/fx15/fx15.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx16 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
namespace fx9 = lumen::fx9;
namespace fx13 = lumen::fx13;
namespace fx14 = lumen::fx14;
namespace fx15 = lumen::fx15;
using fx13::Layout13;
using fx13::Palette13;
using fx13::Vec3;

inline constexpr double kPerfBudgetGridMs = 200.0;     // 128x128 grid x 64 src
inline constexpr double kPerfBudgetWashMs = 50.0;     // 64 src x 256 points
inline constexpr double kPerfBudgetPaletteMs = 10.0;   // 64-stop audit
inline constexpr double kPerfBudgetPersistMs = 500.0; // 256 fx x 1800 fr
inline constexpr double kPerfBudgetVolumeMs = 2.0;    // 4096-sample march
inline constexpr int kMaxFrames16 = 36000;            // 20 min @ 30 fps
inline constexpr int kMaxGridSide16 = 512;
inline constexpr int kMaxSources16 = 512;
inline constexpr int kMaxEmitters16 = 16;
inline constexpr int kMaxPaletteStops16 = 256;

struct BakeResult16 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;
};

// ------------------------------------------------------------------ colour
struct Srgb16 { double r = 0, g = 0, b = 0;  // gamma-encoded, 0..1 nominal
    bool operator==(const Srgb16&) const = default; };
struct LinearRgb16 { double r = 0, g = 0, b = 0;
    bool operator==(const LinearRgb16&) const = default; };
struct Xyz16 { double x = 0, y = 0, z = 0;  // Y=1 for reference white
    bool operator==(const Xyz16&) const = default; };
struct Lab16 { double l = 0, a = 0, b = 0;
    bool operator==(const Lab16&) const = default; };
struct Lch16 { double l = 0, c = 0, hDeg = 0;
    bool operator==(const Lch16&) const = default; };

inline constexpr Xyz16 kWhiteD65{0.95047, 1.0, 1.08883};
inline constexpr Xyz16 kWhiteD50{0.96422, 1.0, 0.82521};
inline constexpr Xyz16 kWhiteA{1.09850, 1.0, 0.35585};

[[nodiscard]] double srgbToLinear(double c) noexcept;
[[nodiscard]] double linearToSrgb(double c) noexcept;
[[nodiscard]] LinearRgb16 toLinear(Srgb16 c) noexcept;
[[nodiscard]] Srgb16 toSrgb(LinearRgb16 c) noexcept;  // unclamped
[[nodiscard]] Xyz16 linearToXyz(LinearRgb16 c) noexcept;   // sRGB D65
[[nodiscard]] LinearRgb16 xyzToLinear(Xyz16 c) noexcept;
[[nodiscard]] Xyz16 srgbToXyz(Srgb16 c) noexcept;
[[nodiscard]] Srgb16 xyzToSrgb(Xyz16 c) noexcept;          // unclamped
[[nodiscard]] Lab16 xyzToLab(Xyz16 c, Xyz16 white = kWhiteD65) noexcept;
[[nodiscard]] Xyz16 labToXyz(Lab16 c, Xyz16 white = kWhiteD65) noexcept;
[[nodiscard]] Lab16 srgbToLab(Srgb16 c) noexcept;
[[nodiscard]] Lch16 labToLch(Lab16 c) noexcept;
[[nodiscard]] Lab16 lchToLab(Lch16 c) noexcept;
// CIEDE2000 (kL=kC=kH=1). Identical colours -> 0.
[[nodiscard]] double deltaE2000(Lab16 a, Lab16 b) noexcept;
[[nodiscard]] double deltaE76(Lab16 a, Lab16 b) noexcept;
// True when the XYZ colour lands inside the sRGB cube (eps tolerance).
[[nodiscard]] bool inSrgbGamut(Xyz16 c, double eps = 1e-9) noexcept;
// Clamp an out-of-gamut colour by desaturating toward its own L* grey
// (binary search on chroma scale) instead of per-channel clipping.
[[nodiscard]] Srgb16 gamutMapSrgb(Xyz16 c) noexcept;
// Approximate black-body colour (Tanner Helland fit), 1000..40000 K.
[[nodiscard]] Srgb16 kelvinToSrgb(double kelvin) noexcept;
// McCamy correlated colour temperature from chromaticity; NaN if invalid.
[[nodiscard]] double cctFromXyz(Xyz16 c) noexcept;
[[nodiscard]] std::pair<double, double> chromaticityXy(Xyz16 c) noexcept;
// Bradford chromatic adaptation between reference whites.
[[nodiscard]] Xyz16 adaptBradford(Xyz16 c, Xyz16 srcWhite,
                                  Xyz16 dstWhite) noexcept;

enum class CvdKind16 { None, Protanopia, Deuteranopia, Tritanopia };
[[nodiscard]] std::string_view cvdKindName(CvdKind16 k) noexcept;
[[nodiscard]] bool cvdKindFromName(std::string_view name, CvdKind16& out) noexcept;
// Machado-style simulation matrix, severity 0..1 (0 = identity).
[[nodiscard]] Srgb16 simulateCvd(Srgb16 c, CvdKind16 kind,
                                 double severity = 1.0) noexcept;
struct PaletteAudit16 {
    bool ok = false;
    double minDeltaE = 0;        // worst pair, normal vision
    double minDeltaECvd = 0;     // worst pair over the three CVD kinds
    int worstA = -1, worstB = -1;
    CvdKind16 worstKind = CvdKind16::None;
    int confusablePairs = 0;     // pairs below threshold under any CVD
};
// Pairwise distinguishability of palette stops (RGB taken as sRGB).
[[nodiscard]] PaletteAudit16 auditPalette(const Palette13& palette,
                                          double thresholdDeltaE = 5.0);

// ------------------------------------------------------------ emitter mix
struct Emitter16 {
    std::string name;
    Xyz16 xyzPerUnit;      // XYZ at drive 1 (Y ~ luminance share)
    double maxDrive = 1.0;
    double watts = 10.0;   // electrical watts at drive 1
    bool operator==(const Emitter16&) const = default;
};
[[nodiscard]] std::vector<Issue> validateEmitters(
    std::span<const Emitter16> emitters);
// xyY chromaticity -> XYZ (y<=0 -> black).
[[nodiscard]] Xyz16 xyYToXyz(double x, double y, double Y) noexcept;
// Factory emitter sets: "rgb", "rgbw", "rgbwauv" (approximate primaries).
[[nodiscard]] std::vector<Emitter16> emitterPreset(std::string_view name);
struct MixResult16 {
    bool ok = false;
    std::vector<double> drives;  // per emitter, 0..maxDrive
    Xyz16 achieved;
    double residualDeltaE = 0;   // vs target, Lab D65
    double powerW = 0;
    bool inGamut = false;        // residualDeltaE < 1
};
// Bounded NNLS (Lawson-Hanson + clamp-and-resolve). powerPenalty >= 0
// trades colour accuracy for watts (augmented rows, watts/100 scaled).
[[nodiscard]] MixResult16 mixEmitters(std::span<const Emitter16> emitters,
                                      Xyz16 target,
                                      double powerPenalty = 0.0);

// ------------------------------------------------------------- photometry
enum class BeamProfile16 { TopHat, Gaussian, CosinePower };
[[nodiscard]] std::string_view beamProfileName(BeamProfile16 p) noexcept;
[[nodiscard]] bool beamProfileFromName(std::string_view name,
                                       BeamProfile16& out) noexcept;
// Intensity (cd) at angleDeg off axis. beamAngleDeg is the FULL angle at
// half peak for Gaussian/CosinePower, the full cut-off for TopHat. The
// Gaussian is the von Mises-Fisher form exp(-ln2*(1-cos a)/(1-cos half)):
// exactly half at the half-angle, indistinguishable from a true angular
// Gaussian for narrow beams, and acos-free in grid inner loops.
[[nodiscard]] double beamIntensityCd(double peakCd, double angleDeg,
                                     double beamAngleDeg,
                                     BeamProfile16 profile) noexcept;
// Solid angle (sr) of a cone of full angle beamAngleDeg.
[[nodiscard]] double coneSolidAngleSr(double beamAngleDeg) noexcept;
// Total flux (lm) of a beam: peakCd * integral of profile over sphere
// (analytic for Gaussian/CosinePower via numeric Gauss-Legendre-free
// Simpson on cos theta; exact for TopHat).
[[nodiscard]] double beamFluxLm(double peakCd, double beamAngleDeg,
                                BeamProfile16 profile) noexcept;
// E = I * cos(incidence) / d^2. Non-positive distance -> 0.
[[nodiscard]] double illuminanceLux(double intensityCd, double distanceM,
                                    double incidenceCos) noexcept;

struct Source16 {
    Vec3 pos;
    Vec3 target;                 // aim point (axis = target - pos)
    double peakCd = 10000;
    double beamAngleDeg = 25;
    BeamProfile16 profile = BeamProfile16::Gaussian;
    double dimmer = 1.0;         // 0..1
    bool operator==(const Source16&) const = default;
};
[[nodiscard]] std::vector<Issue> validateSource(const Source16& s);
// Lux at `point` on a surface with unit `normal`, summed over sources.
// Beer-Lambert air/haze extinction applied when extinctionPerM > 0.
[[nodiscard]] double illuminanceAt(std::span<const Source16> sources,
                                   Vec3 point, Vec3 normal,
                                   double extinctionPerM = 0.0) noexcept;

struct Grid16 {
    Vec3 origin;                 // corner sample point
    Vec3 stepU{0.5, 0, 0};       // per-column step vector (metres)
    Vec3 stepV{0, 0, 0.5};       // per-row step vector
    Vec3 normal{0, 1, 0};
    int nx = 16, ny = 16;
    bool operator==(const Grid16&) const = default;
};
struct GridResult16 {
    bool ok = false;
    std::vector<Issue> issues;
    std::vector<double> lux;     // ny rows x nx cols
    double minLux = 0, maxLux = 0, avgLux = 0;
    double uniformityU0 = 0;     // min / avg
    double uniformityU1 = 0;     // min / max
    double coverage01 = 0;       // fraction >= thresholdLux
};
[[nodiscard]] GridResult16 illuminanceGrid(std::span<const Source16> sources,
                                           const Grid16& grid,
                                           double thresholdLux = 100.0,
                                           double extinctionPerM = 0.0);

struct WashSolve16 {
    bool ok = false;
    std::vector<Issue> issues;
    std::vector<double> dimmers;   // per source, 0..1
    std::vector<double> achievedLux;
    double rmsErrorLux = 0;
    double uniformityU0 = 0;
};
// NNLS: choose dimmers so sample points hit targetLux (uniform target or
// per-point when targets span matches points). Sources' own dimmer field
// is ignored (treated as the unknown).
[[nodiscard]] WashSolve16 solveWashDimmers(
    std::span<const Source16> sources, std::span<const Vec3> points,
    Vec3 normal, double targetLux,
    std::span<const double> perPointTargets = {});

// Moving virtual beam sampled on the rig: dimmer = lux at the fixture
// (normal facing the beam) / refLux, colour from palette, pan/tilt aim
// at the beam's floor target sweeping in x. Deterministic.
struct BeamSweepConfig16 {
    Vec3 beamPos{0, 8, -4};
    Vec3 floorCentre{0, 0, 2};
    double sweepAmpM = 5, sweepHz = 0.1;
    double peakCd = 60000, beamAngleDeg = 18;
    BeamProfile16 profile = BeamProfile16::Gaussian;
    double refLux = 800, fps = 30;
    Palette13 palette;
    bool operator==(const BeamSweepConfig16&) const = default;
};
[[nodiscard]] std::vector<Issue> validateBeamSweep(
    const BeamSweepConfig16& cfg);
[[nodiscard]] BakeResult16 renderBeamSweepBake(const Layout13& layout,
                                               int frames,
                                               const BeamSweepConfig16& cfg);

// ------------------------------------------------------------------ optics
// Projected image / pool diameter at throw distance for a zoom angle.
[[nodiscard]] double throwImageSizeM(double throwM,
                                     double zoomAngleDeg) noexcept;
[[nodiscard]] double requiredZoomDeg(double imageSizeM,
                                     double throwM) noexcept;
// Gobo focus blur diameter (similar-triangles model): apertureM is the
// effective lens aperture; blur = aperture * |d - focus| / focus.
[[nodiscard]] double focusBlurM(double apertureM, double focusDistM,
                                double objectDistM) noexcept;
struct Dof16 { double nearM = 0, farM = 0; };
// Distances whose blur stays <= acceptableBlurM (farM = +inf when the
// acceptable blur covers the whole cone).
[[nodiscard]] Dof16 depthOfField(double apertureM, double focusDistM,
                                 double acceptableBlurM) noexcept;
// Iris: area fraction -> diameter fraction and candela scale.
[[nodiscard]] double irisDiameter01(double area01) noexcept;
[[nodiscard]] double irisCdScale(double area01) noexcept;
// Frost diffusion: sigma grows with frost01; effective beam angle adds
// in quadrature, peak falls flux-conservingly.
struct Frost16 { double sigmaDeg = 0, effectiveBeamDeg = 0, peakScale = 1; };
[[nodiscard]] Frost16 frostOptics(double beamAngleDeg,
                                  double frost01) noexcept;

struct BarnDoor16 {
    // Shutter edge positions in beam-radius units, -1..1. top/bottom cut
    // y, left/right cut x. Default +/-1 = fully open.
    double top = 1, bottom = -1, left = -1, right = 1;
    bool operator==(const BarnDoor16&) const = default;
};
struct BarnDoorResult16 {
    double areaRatio01 = 1;      // surviving footprint area / full disc
    double centroidX = 0, centroidY = 0;  // in beam-radius units
    std::vector<std::pair<double, double>> polygon;  // clipped footprint
};
// Clip a 96-gon unit-disc footprint by the four shutter half-planes
// (Sutherland-Hodgman); exact polygon area/centroid of the result.
[[nodiscard]] BarnDoorResult16 barnDoorClip(const BarnDoor16& doors);

// Rotating prism: `facets` beam directions on a cone of deviationDeg
// around `axis`, azimuths offset by rotationDeg. Axis need not be unit;
// zero axis -> empty. Facets clamped 1..16.
[[nodiscard]] std::vector<Vec3> prismDirections(Vec3 axis, int facets,
                                                double deviationDeg,
                                                double rotationDeg = 0.0);

// -------------------------------------------------------------- atmosphere
[[nodiscard]] double transmittance(double extinctionPerM,
                                   double distanceM) noexcept;
// Koschmieder: visibility = 3.912 / extinction (2% contrast threshold).
[[nodiscard]] double extinctionFromVisibility(double visibilityM) noexcept;
[[nodiscard]] double visibilityFromExtinction(
    double extinctionPerM) noexcept;
// Henyey-Greenstein phase function (per steradian, integrates to 1).
// g in (-1,1): >0 forward scattering (haze), 0 isotropic.
[[nodiscard]] double henyeyGreenstein(double g, double cosTheta) noexcept;

struct VolumeBeam16 {
    Vec3 apex;                   // fixture position
    Vec3 direction{0, -1, 0};    // beam axis (need not be unit)
    double lengthM = 12;
    Vec3 viewer{0, 1.7, 14};
    double peakCd = 60000;
    double extinctionPerM = 0.05;
    double albedo = 0.9;         // scattering / extinction
    double asymmetryG = 0.6;
    int samples = 512;           // Simpson intervals (made even)
    bool operator==(const VolumeBeam16&) const = default;
};
[[nodiscard]] std::vector<Issue> validateVolumeBeam(const VolumeBeam16& v);
// Single-scattering brightness of the beam axis as seen by the viewer
// (relative units). Zero haze -> 0; very dense haze -> chokes itself.
[[nodiscard]] double volumetricBeamBrightness(const VolumeBeam16& v);

struct HazeConfig16 {
    Vec3 target{0, 0, 2};        // every fixture aims here
    Vec3 viewer{0, 1.7, 14};
    double peakCd = 60000, beamLengthM = 14;
    double extinctionMin = 0.005, extinctionMax = 0.12;
    double cycleHz = 0.05, fps = 30;
    bool normalizePeak = true;   // scale brightest cell to dimmer 1
    Palette13 palette;
    bool operator==(const HazeConfig16&) const = default;
};
[[nodiscard]] std::vector<Issue> validateHazeConfig(const HazeConfig16& cfg);
// Dimmer = volumetric beam brightness from the viewer while haze density
// breathes sinusoidally between min/max extinction.
[[nodiscard]] BakeResult16 renderHazeBake(const Layout13& layout, int frames,
                                          const HazeConfig16& cfg);

// -------------------------------------------------------------- perception
// Luminance adaptation: first-order state toward the adapting luminance.
class Adaptation16 {
public:
    explicit Adaptation16(double tauSec = 20.0, double initialCdM2 = 10.0)
        : tau_(tauSec > 0 ? tauSec : 20.0), level_(initialCdM2) {}
    void update(double dtSec, double luminanceCdM2) noexcept;
    [[nodiscard]] double level() const noexcept { return level_; }
    [[nodiscard]] double tau() const noexcept { return tau_; }
    // Perceived brightness of a luminance against the adapted level
    // (Stevens power law on the ratio, 1.0 at the adaptation level).
    [[nodiscard]] double perceived(double luminanceCdM2) const noexcept;
private:
    double tau_, level_;
};
[[nodiscard]] double weberContrast(double luminance, double background) noexcept;
[[nodiscard]] double michelsonContrast(double lMax, double lMin) noexcept;
[[nodiscard]] double stevensBrightness(double luminanceCdM2,
                                       double exponent = 0.33) noexcept;
// Ferry-Porter critical flicker fusion frequency (Hz), model
// CFF = a*log10(L) + b with L in cd/m2 (clamped 0.01..10000).
[[nodiscard]] double criticalFlickerHz(double luminanceCdM2,
                                       double a = 12.5,
                                       double b = 37.0) noexcept;
// Residual perceived flicker amplitude factor 0..1 at frequency f.
[[nodiscard]] double flickerVisibility01(double freqHz,
                                         double luminanceCdM2) noexcept;
[[nodiscard]] double visualAngleDeg(double sizeM, double distanceM) noexcept;
struct GlareSource16 {
    double luminanceCdM2 = 1000;  // source luminance
    double solidAngleSr = 0.001;  // subtended at the eye
    double positionIndex = 1.0;   // Guth index, 1 = on axis
};
// UGR-style glare rating: 8*log10(0.25/Lb * sum(L^2 * omega / p^2)).
[[nodiscard]] double glareRatingUgr(std::span<const GlareSource16> sources,
                                    double backgroundCdM2) noexcept;
// n dimmer drives equally spaced in CIE L* (perceptually uniform),
// including 0 and 1. n<2 -> {0,1} for n==... n<=1 -> {1}.
[[nodiscard]] std::vector<double> perceptualDimmerLevels(int n);
// Retinal persistence: per-cell exponential integration of a bake.
// attackTau applies when the value rises, decayTau when it falls.
// NaN cells stay NaN and do not move the state.
[[nodiscard]] fx9::BakedShow9 applyPersistence(const fx9::BakedShow9& baked,
                                               double attackTauSec,
                                               double decayTauSec);

// ------------------------------------------------------------------ camera
// Exposure value at ISO 100 from illuminance: EV = log2(lux / 2.5).
[[nodiscard]] double exposureValue100(double lux) noexcept;
// Shutter seconds for aperture fNumber, ISO and scene EV100.
[[nodiscard]] double shutterSecForExposure(double ev100, double fNumber,
                                           double iso) noexcept;
[[nodiscard]] double apertureForExposure(double ev100, double shutterSec,
                                         double iso) noexcept;
// Percent flicker of a periodic light between min/max output.
[[nodiscard]] double flickerPercent(double minOut, double maxOut) noexcept;
enum class FlickerRisk16 { NoEffect, LowRisk, Visible };
[[nodiscard]] std::string_view flickerRiskName(FlickerRisk16 r) noexcept;
// Simplified internal model (NOT an IEEE 1789 compliance claim):
// no-effect limit 0.0333*f %, low-risk limit 0.08*f %, f>=3000 exempt.
[[nodiscard]] FlickerRisk16 flickerRisk(double freqHz,
                                        double percentFlicker) noexcept;
// Beat/alias frequency of a flickering source sampled at fps.
[[nodiscard]] double aliasFrequencyHz(double sourceHz, double fps) noexcept;
// Rolling-shutter dark bands across one frame readout.
[[nodiscard]] double rollingShutterBands(double pwmHz,
                                         double readoutSec) noexcept;
// Banding severity 0..1: flicker depth scaled by the analytic
// exposure-window average |sinc(pi f T)| (zero when T = k/f).
[[nodiscard]] double bandingSeverity01(double pwmHz, double exposureSec,
                                       double flickerDepth01) noexcept;
// PWM dimming: average output and flicker percent at a duty cycle.
[[nodiscard]] double pwmAverage01(double duty01) noexcept;
[[nodiscard]] double pwmFlickerPercent(double duty01) noexcept;

// ------------------------------------------------------------ energy/heat
struct FixturePower16 {
    double idleW = 15, maxW = 350, exponent = 1.0;
    bool operator==(const FixturePower16&) const = default;
};
// Instantaneous watts at a dimmer value (clamped 0..1; NaN -> idle).
[[nodiscard]] double fixtureWatts(const FixturePower16& p,
                                  double dimmer01) noexcept;
struct EnergyReport16 {
    bool ok = false;
    std::vector<Issue> issues;
    double energyKwh = 0, avgW = 0, peakW = 0, durationSec = 0;
    double cost = 0, co2Kg = 0;
    int nanCells = 0;            // not-driven dimmer cells (idle power)
};
// Integrate a bake's dimmer column over per-fixture power curves
// (single entry broadcasts to all fixtures).
[[nodiscard]] EnergyReport16 bakeEnergy(
    const fx9::BakedShow9& baked, std::span<const FixturePower16> power,
    double pricePerKwh = 0.30, double co2KgPerKwh = 0.35);
// Thermal derating: full output to startC, linear to floor01 at fullC.
[[nodiscard]] double thermalDerate01(double tempC, double startC = 55,
                                     double fullC = 85,
                                     double floor01 = 0.4) noexcept;
// Exact first-order junction temperature step toward ambient + P*Rth.
[[nodiscard]] double junctionTempStep(double tempC, double ambientC,
                                      double powerW, double rthCW,
                                      double tauSec, double dtSec) noexcept;
// Scale a bake's dimmer column by a derate factor (NaN preserved).
[[nodiscard]] fx9::BakedShow9 applyDimmerScale(const fx9::BakedShow9& baked,
                                               double scale01);

// ------------------------------------------------------- presets/text/AI
struct OpticsScene16 {
    std::string name;
    double kelvin = 5600;
    double targetLux = 500;
    double beamAngleDeg = 25;
    double extinctionPerM = 0.02;
    double pwmHz = 20000;
    double cameraFps = 25;
    BeamProfile16 profile = BeamProfile16::Gaussian;
    bool operator==(const OpticsScene16&) const = default;
};
[[nodiscard]] std::vector<OpticsScene16> opticsPresets();
[[nodiscard]] bool opticsPresetByName(std::string_view name,
                                      OpticsScene16& out);
[[nodiscard]] std::vector<Issue> validateOpticsScene(
    const OpticsScene16& s);

// Atomic line-based interchange (output untouched on parse error).
[[nodiscard]] std::string opticsSceneToText(const OpticsScene16& s);
[[nodiscard]] bool opticsSceneFromText(std::string_view text,
                                       OpticsScene16& out,
                                       std::vector<Issue>* issues = nullptr);
[[nodiscard]] std::string emittersToText(
    std::span<const Emitter16> emitters);
[[nodiscard]] bool emittersFromText(std::string_view text,
                                    std::vector<Emitter16>& out,
                                    std::vector<Issue>* issues = nullptr);

enum class OpticsKind16 { Wash, HazeBeam, Broadcast, ColourAccurate,
                          LongThrow, Perceptual };
[[nodiscard]] std::string_view opticsKindName(OpticsKind16 k) noexcept;
struct OpticsSuggestion16 {
    OpticsKind16 kind = OpticsKind16::Wash;
    std::string presetName;
    double confidence = 0;  // 0..1, teach-biased
    std::string rationale;
};
[[nodiscard]] OpticsSuggestion16 suggestOptics(
    std::string_view intent, double energy,
    const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explainColour(Xyz16 c);
[[nodiscard]] std::string explainGrid(const GridResult16& g);
[[nodiscard]] std::string explainWash(const WashSolve16& w, double targetLux);
[[nodiscard]] std::string explainScene(const OpticsScene16& s);
[[nodiscard]] std::string explainEnergy(const EnergyReport16& e);

} // namespace lumen::fx16
