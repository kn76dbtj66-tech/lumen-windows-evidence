#pragma once
// LUMEN opt3 — beam photometry model (depth 3).
// Real units: candela (cd), lumen (lm), lux (lx), metres, degrees.
// HONESTY: this is an analytic model driven by *rated* fixture data
// (peak candela and/or total lumens from a datasheet). It is not measured
// photometry and does not replace an IES/LDT file or a lux meter. When both
// peak and lumens are supplied they are cross-checked and mismatches are
// reported via diagnose() instead of being silently averaged away.
// Demo mode only: pure computation, no output paths.
#include "lumen/modules/common.hpp"
#include <cstddef>
#include <string>
#include <vector>

namespace lumen::opt3 {
using modules::ColorRgb;
using modules::Vec3;

// Angular intensity distribution shape I(theta)/I(0), theta = off-axis angle.
//  TwoPoint   : exp(-a*theta^p) solved to hit BOTH the beam angle (50%)
//               and the field angle (10%) exactly. Default; best datasheet fit.
//  Gaussian   : p=2, hits beam angle; field angle is then implied
//               (field = beam * sqrt(ln10/ln2) ~= 1.823*beam).
//  CosPower   : cos(theta)^n, hits beam angle; hard zero at 90 deg.
//  FlatTop    : super-Gaussian p=6, hits beam angle; profile/wash-like top.
//  Batwing    : two-point core + raised shoulder (wash fixtures with a
//               deliberate off-axis hump); hits beam angle approximately.
enum class Profile { TwoPoint, Gaussian, CosPower, FlatTop, Batwing };
const char* toString(Profile p);

struct FixturePhotometry {
    double beamAngleDeg = 15.0;    // full angle, 50% of peak
    double fieldAngleDeg = 24.0;   // full angle, 10% of peak (>= beam)
    double cutoffAngleDeg = 0.0;   // full angle, ~0%; 0 = derive (field*1.6, cap 170)
    Profile profile = Profile::TwoPoint;
    double peakCandela = 0.0;      // rated peak intensity; 0 = derive from lumens
    double totalLumens = 0.0;      // rated total flux;    0 = derive from peak
    double powerW = 0.0;           // electrical input, for efficacy checks
    double lensDiameterM = 0.15;
    ColorRgb color{1, 1, 1};       // linear-ish tint applied to lux colour
    std::string name;
};

// --- distribution -----------------------------------------------------------
// Normalized shape 0..1 at off-axis angle (deg). 1 on axis, 0.5 at beam/2,
// 0.1 at field/2 (TwoPoint), 0 at/after cutoff/2.
double profileShape(const FixturePhotometry& f, double offAxisDeg);
// Off-axis angle (deg, half-angle) where shape crosses `fraction` (bisection).
double angleAtFraction(const FixturePhotometry& f, double fraction);
// Implied full beam/field angles of the chosen profile (may differ from the
// rated ones for Gaussian/CosPower/FlatTop/Batwing).
double impliedBeamAngleDeg(const FixturePhotometry& f);
double impliedFieldAngleDeg(const FixturePhotometry& f);
// Solid-angle integral of the normalized shape: flux = peakCd * this (steradians-ish).
double shapeFluxFactor(const FixturePhotometry& f);
// Fraction of total flux inside a full cone angle (e.g. inside beam/field).
double fluxFractionWithin(const FixturePhotometry& f, double fullAngleDeg);

// --- resolved quantities (peak <-> lumens reconciled) -----------------------
// If both rated values exist, peak wins for candela/lux and lumens is kept
// for the consistency check; see diagnose().
double resolvedPeakCandela(const FixturePhotometry& f);
double resolvedLumens(const FixturePhotometry& f);
double efficacyLmPerW(const FixturePhotometry& f); // 0 if power unknown
double candelaAt(const FixturePhotometry& f, double offAxisDeg);
// Illuminance on a surface: E = I(theta) * cos(incidence) / d^2.
// incidenceDeg = angle between incoming light and surface normal (0 = facing).
double luxAt(const FixturePhotometry& f, double distanceM, double offAxisDeg = 0.0,
             double incidenceDeg = 0.0);
// Point version: fixture at `pos` aimed along `aim` (need not be normalized),
// surface point + normal. Behind-fixture / back-facing points get 0.
double luxAtPoint(const FixturePhotometry& f, Vec3 pos, Vec3 aim, Vec3 point, Vec3 normal);
ColorRgb luxColorAtPoint(const FixturePhotometry& f, Vec3 pos, Vec3 aim, Vec3 point, Vec3 normal);

// --- throw geometry ---------------------------------------------------------
double beamDiameterAt(const FixturePhotometry& f, double throwM);  // 50% disc
double fieldDiameterAt(const FixturePhotometry& f, double throwM); // 10% disc
double cutoffDiameterAt(const FixturePhotometry& f, double throwM);
// Mean lux over the beam disc (flux inside beam cone / disc area, flat plane
// perpendicular to axis) and edge/centre uniformity across that disc.
double averageLuxInBeam(const FixturePhotometry& f, double throwM);
double beamUniformity(const FixturePhotometry& f); // min/max on beam disc ~= 0.5 by construction

struct ThrowRow {
    double throwM = 0, beamDiameterM = 0, fieldDiameterM = 0;
    double centerLux = 0, beamEdgeLux = 0, fieldEdgeLux = 0, averageBeamLux = 0;
};
std::vector<ThrowRow> throwTable(const FixturePhotometry& f,
                                 const std::vector<double>& distancesM);

// --- inverse problems -------------------------------------------------------
// Distance at which on-axis lux equals target (0 if unreachable/invalid).
double throwForLux(const FixturePhotometry& f, double targetLux);
// Peak candela / total lumens required for target lux at throw (on axis,
// perpendicular plane), keeping this fixture's beam/field/profile.
double requiredPeakCandela(double targetLux, double throwM);
double requiredLumens(const FixturePhotometry& shape, double targetLux, double throwM);
// Beam angle needed so the 50% disc has `diameterM` at `throwM`.
double beamAngleForDiameter(double diameterM, double throwM);

// --- zoom -------------------------------------------------------------------
// Zoom between two rated endpoints. Flux is interpolated in log space
// (real zooms lose/gain some flux); peak follows from flux + shape, so a
// wider zoom correctly drops peak candela much faster than lumens.
// zoom01: 0 = narrow endpoint, 1 = wide endpoint.
FixturePhotometry zoomed(const FixturePhotometry& narrow, const FixturePhotometry& wide,
                         double zoom01);
// Same, from a single rating assuming flux conservation (times efficiency).
FixturePhotometry zoomedFluxConserving(const FixturePhotometry& f, double newBeamAngleDeg,
                                       double newFieldAngleDeg, double efficiency = 0.97);

// --- dimming / colour transmission ------------------------------------------
enum class DimmerCurve { Linear, Square, SCurve, Exponential };
double dimmerLevel(DimmerCurve c, double dmx01);
// Apply multiplicative transmission (dimmer, gel, iris, frost loss, ...):
// scales peak and lumens, keeps shape. tint multiplies colour.
FixturePhotometry attenuated(const FixturePhotometry& f, double transmission,
                             ColorRgb tint = {1, 1, 1});

// --- candela table (IES-style, generated or measured) -----------------------
struct CandelaTable {
    std::vector<double> thetaDeg;   // ascending half-angles, 0..<=180
    std::vector<double> candela;    // same length, rotationally symmetric
    double candelaAt(double offAxisDeg) const;      // linear interp, clamped ends
    double totalLumens() const;                     // 2*pi*int I sin(theta) dtheta
    double peakCandela() const;
    double beamAngleDeg() const;                    // full angle at 50% of peak
    double fieldAngleDeg() const;                   // full angle at 10% of peak
    std::string toCsv() const;
    // Parse "theta,candela" lines ('#' comments / header tolerated).
    static CandelaTable fromCsv(const std::string& text, bool* ok = nullptr);
};
CandelaTable candelaTable(const FixturePhotometry& f, double stepDeg = 2.5);

// --- fast path: shape LUT ---------------------------------------------------
// Precomputed normalized shape, 0..90 deg at 0.25 deg steps. For grids /
// volumetric marching where profileShape()'s pow/exp per sample is the cost.
class ShapeLut {
public:
    explicit ShapeLut(const FixturePhotometry& f);
    double shape(double offAxisDeg) const;          // interpolated
    double candela(double offAxisDeg) const { return shape(offAxisDeg) * peak_; }
    double peakCandela() const { return peak_; }
    std::size_t size() const { return table_.size(); }
private:
    std::vector<float> table_;
    double peak_ = 0, stepDeg_ = 0.25;
};

// --- diagnostics / AI hooks (read / explain / suggest) ----------------------
struct Diagnostic { std::string code; std::string message; int severity = 0; }; // 0 info 1 warn 2 error
std::vector<Diagnostic> diagnose(const FixturePhotometry& f);
// Human-readable one-paragraph explanation of what this fixture does at a throw.
std::string explain(const FixturePhotometry& f, double throwM);
// Suggest a beam angle + required lumens for a target disc size and lux.
struct ThrowSuggestion { double beamAngleDeg = 0, requiredLumens = 0, requiredPeakCd = 0; std::string note; };
ThrowSuggestion suggestForThrow(double throwM, double discDiameterM, double targetCenterLux,
                                Profile profile = Profile::TwoPoint);

} // namespace lumen::opt3
