#pragma once
// OpticalEngine — DOCUMENTED APPROXIMATIONS for visualization only.
// NOT photometric claims: no measured candela/lux data, no IES files.
// Model: ideal cone, inverse-square falloff, cosine edge falloff between
// beam angle (50% intensity) and field angle (10%), simple color-temperature
// approximation (Tanner Helland polynomial), parametric gobo/prism hints.
#include "lumen/modules/common.hpp"
#include <string>
#include <vector>

namespace lumen::modules {

enum class BeamClass { Beam, Spot, Wash, Profile, Fresnel, Blinder, Strobe };
enum class DimmingCurve { Linear, Square, InverseSquare, SCurve, Exponential };
enum class QualityProfile { Draft, Balanced, High, Ultra };

struct OpticalFixture {
    BeamClass beamClass = BeamClass::Spot;
    double beamAngleDeg = 15.0;   // 50% intensity cone
    double fieldAngleDeg = 24.0;  // 10% intensity cone (>= beam)
    double zoomMinDeg = 5.0, zoomMaxDeg = 40.0;
    double ratedLumensApprox = 10000.0; // nominal, for relative brightness only
    double colorTempK = 6500.0;
};

struct OpticalState { // normalized 0..1 unless noted
    double dimmer = 1.0;
    double zoom = 0.5;    // 0=narrowest, 1=widest within zoom range
    double focus = 0.5;   // 0.5 = sharpest edge; extremes soften/widen slightly
    double iris = 1.0;    // 1=open, 0=closed
    double frost = 0.0;   // widens cone, softens edge, dims peak
    double strobeHz = 0.0;
    ColorRgb color{1, 1, 1};
    double colorTempOverrideK = 0.0; // 0 = use fixture temp
};

struct ConeResult {
    double beamAngleDeg = 0, fieldAngleDeg = 0;
    double edgeSoftness = 0;        // 0 hard .. 1 very soft
    double peakIntensityRel = 0;    // relative, 1.0 = nominal at 1 m full open
    double radiusAtDistanceM = 0;   // field radius at throw distance
    double beamRadiusAtDistanceM = 0;
    ColorRgb color{};
};

class OpticalEngine {
public:
    static OpticalFixture preset(BeamClass c);
    // Effective cone after zoom/focus/iris/frost.
    static ConeResult evaluate(const OpticalFixture& f, const OpticalState& s, double throwM);
    // Relative intensity at off-axis angle (deg) and distance (m).
    static double intensityAt(const OpticalFixture& f, const OpticalState& s,
                              double offAxisDeg, double distanceM);
    static double distanceAttenuation(double distanceM); // 1/d^2, clamped d>=0.1
    static double applyDimmingCurve(DimmingCurve c, double level01);
    static ColorRgb colorTempToRgb(double kelvin); // approx, 1000..12000 K
    static ColorRgb mixColorTempAndRgb(double kelvin, const ColorRgb& rgb);
    // Strobe gate at time t (square wave, 50% duty); hz<=0 => always on.
    static double strobeGate(double hz, double timeSec);

    struct GoboParams { int index = 0; double rotationDeg = 0; double shake = 0; double softness = 0; };
    struct PrismParams { int facets = 0; double rotationDeg = 0; double spreadDeg = 0; };
    // Approximation parameters a renderer can consume (no texture rendering here).
    static GoboParams goboParams(int index, double rotation01, double focus01);
    static PrismParams prismParams(int facets, double rotation01, double beamAngleDeg);
    // Virtual image positions for prism facets around beam axis (deg offsets).
    static std::vector<Vec3> prismImageOffsets(const PrismParams& p);

    struct Pixel { ColorRgb color; double intensity = 0; };
    // Multipixel: map per-pixel colors through dimmer/curve; count preserved.
    static std::vector<Pixel> evaluatePixels(const std::vector<ColorRgb>& colors,
                                             double dimmer, DimmingCurve curve);
    struct QualitySettings { int coneSegments; int volumetricSteps; int shadowMapSize; bool gobos; bool volumetrics; };
    static QualitySettings quality(QualityProfile q);
    static const char* disclaimer();
};

} // namespace lumen::modules
