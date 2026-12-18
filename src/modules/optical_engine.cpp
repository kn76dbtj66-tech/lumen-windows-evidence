#include "lumen/modules/optical_engine.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::modules {

const char* OpticalEngine::disclaimer() {
    return "Approximation for visualization only — not photometric data, "
           "not a substitute for manufacturer photometrics or on-site measurement.";
}

OpticalFixture OpticalEngine::preset(BeamClass c) {
    OpticalFixture f; f.beamClass = c;
    switch (c) {
        case BeamClass::Beam:    f.beamAngleDeg = 2.5; f.fieldAngleDeg = 4;  f.zoomMinDeg = 2;  f.zoomMaxDeg = 8;   f.ratedLumensApprox = 8000;  break;
        case BeamClass::Spot:    f.beamAngleDeg = 15;  f.fieldAngleDeg = 24; f.zoomMinDeg = 5;  f.zoomMaxDeg = 40;  f.ratedLumensApprox = 12000; break;
        case BeamClass::Wash:    f.beamAngleDeg = 25;  f.fieldAngleDeg = 45; f.zoomMinDeg = 10; f.zoomMaxDeg = 60;  f.ratedLumensApprox = 10000; break;
        case BeamClass::Profile: f.beamAngleDeg = 19;  f.fieldAngleDeg = 26; f.zoomMinDeg = 15; f.zoomMaxDeg = 30;  f.ratedLumensApprox = 9000;  break;
        case BeamClass::Fresnel: f.beamAngleDeg = 20;  f.fieldAngleDeg = 40; f.zoomMinDeg = 12; f.zoomMaxDeg = 55;  f.ratedLumensApprox = 7000;  break;
        case BeamClass::Blinder: f.beamAngleDeg = 40;  f.fieldAngleDeg = 70; f.zoomMinDeg = 40; f.zoomMaxDeg = 70;  f.ratedLumensApprox = 15000; f.colorTempK = 3200; break;
        case BeamClass::Strobe:  f.beamAngleDeg = 60;  f.fieldAngleDeg = 100;f.zoomMinDeg = 60; f.zoomMaxDeg = 100; f.ratedLumensApprox = 20000; break;
    }
    return f;
}

double OpticalEngine::distanceAttenuation(double distanceM) {
    double d = std::max(0.1, distanceM);
    return 1.0 / (d * d);
}

double OpticalEngine::applyDimmingCurve(DimmingCurve c, double level01) {
    double x = clamp01(level01);
    switch (c) {
        case DimmingCurve::Linear: return x;
        case DimmingCurve::Square: return x * x;
        case DimmingCurve::InverseSquare: return std::sqrt(x);
        case DimmingCurve::SCurve: return x * x * (3.0 - 2.0 * x);
        case DimmingCurve::Exponential: return (std::pow(10.0, x) - 1.0) / 9.0;
    }
    return x;
}

ColorRgb OpticalEngine::colorTempToRgb(double kelvin) {
    // Tanner Helland approximation, valid roughly 1000–40000 K; clamped here.
    double t = clampd(kelvin, 1000.0, 12000.0) / 100.0;
    double r, g, b;
    r = t <= 66 ? 255.0 : 329.698727446 * std::pow(t - 60, -0.1332047592);
    g = t <= 66 ? 99.4708025861 * std::log(t) - 161.1195681661
                : 288.1221695283 * std::pow(t - 60, -0.0755148492);
    if (t >= 66) b = 255.0;
    else if (t <= 19) b = 0.0;
    else b = 138.5177312231 * std::log(t - 10) - 305.0447927307;
    return ColorRgb{r / 255.0, g / 255.0, b / 255.0}.clamped();
}

ColorRgb OpticalEngine::mixColorTempAndRgb(double kelvin, const ColorRgb& rgb) {
    ColorRgb w = colorTempToRgb(kelvin);
    return ColorRgb{w.r * rgb.r, w.g * rgb.g, w.b * rgb.b}.clamped();
}

double OpticalEngine::strobeGate(double hz, double timeSec) {
    if (hz <= 0) return 1.0;
    double phase = std::fmod(std::max(0.0, timeSec) * hz, 1.0);
    return phase < 0.5 ? 1.0 : 0.0;
}

ConeResult OpticalEngine::evaluate(const OpticalFixture& f, const OpticalState& s, double throwM) {
    ConeResult out;
    double zoom = clamp01(s.zoom), iris = clamp01(s.iris), frost = clamp01(s.frost);
    double focusErr = std::abs(clamp01(s.focus) - 0.5) * 2.0; // 0 sharp, 1 extreme
    // Zoom interpolates the beam angle across the zoom range; field keeps ratio.
    double ratio = f.beamAngleDeg > 0 ? f.fieldAngleDeg / f.beamAngleDeg : 1.5;
    double beam = lerp(f.zoomMinDeg, f.zoomMaxDeg, zoom);
    // At mid zoom this should be near nominal; blend toward nominal so presets
    // read sensibly: beam = nominal scaled by zoom position relative to range.
    (void)beam;
    double zoomScale = (f.zoomMaxDeg > f.zoomMinDeg)
        ? lerp(f.zoomMinDeg, f.zoomMaxDeg, zoom) / std::max(0.1, f.beamAngleDeg) : 1.0;
    beam = f.beamAngleDeg * zoomScale;
    double beamZoomOnly = beam;               // concentration from zoom only:
    beam *= (1.0 + 0.15 * focusErr);          // defocus widens slightly
    beam *= (1.0 + 0.8 * frost);              // frost diffuses
    beam *= lerp(0.15, 1.0, iris);            // iris narrows cone (and blocks light)
    double field = beam * ratio * (1.0 + 0.5 * frost);
    out.beamAngleDeg = clampd(beam, 0.1, 170.0);
    out.fieldAngleDeg = clampd(std::max(field, out.beamAngleDeg), 0.1, 179.0);
    out.edgeSoftness = clamp01(0.15 + 0.55 * frost + 0.35 * focusErr +
                               (f.beamClass == BeamClass::Wash || f.beamClass == BeamClass::Fresnel ? 0.25 : 0.0));
    // Peak: narrower cone concentrates (relative), iris/frost/dimmer reduce.
    double concentration = std::pow(std::max(0.1, f.beamAngleDeg) /
                                    std::max(0.1, beamZoomOnly), 1.5);
    out.peakIntensityRel = clamp01(s.dimmer) * iris * (1.0 - 0.6 * frost) * concentration *
                           (f.ratedLumensApprox / 10000.0);
    double d = std::max(0.0, throwM);
    out.radiusAtDistanceM = d * std::tan(deg2rad(out.fieldAngleDeg * 0.5));
    out.beamRadiusAtDistanceM = d * std::tan(deg2rad(out.beamAngleDeg * 0.5));
    double kelvin = s.colorTempOverrideK > 0 ? s.colorTempOverrideK : f.colorTempK;
    out.color = mixColorTempAndRgb(kelvin, s.color);
    return out;
}

double OpticalEngine::intensityAt(const OpticalFixture& f, const OpticalState& s,
                                  double offAxisDeg, double distanceM) {
    ConeResult cone = evaluate(f, s, distanceM);
    double halfBeam = cone.beamAngleDeg * 0.5, halfField = cone.fieldAngleDeg * 0.5;
    double a = std::abs(offAxisDeg);
    double profile;
    if (a <= halfBeam) {
        // 1.0 on axis -> 0.5 at beam edge (cosine falloff)
        profile = 0.5 + 0.5 * std::cos(deg2rad(90.0 * a / std::max(0.01, halfBeam)));
    } else if (a <= halfField) {
        double t = (a - halfBeam) / std::max(0.01, halfField - halfBeam);
        profile = lerp(0.5, 0.1, t * t * (3 - 2 * t));
    } else {
        // faint spill tail, decays quickly
        double t = a - halfField;
        profile = 0.1 * std::exp(-t / 5.0);
    }
    return cone.peakIntensityRel * profile * distanceAttenuation(distanceM) * 100.0;
    // *100 normalizes so 10 m throw ≈ peak*profile (relative units).
}

OpticalEngine::GoboParams OpticalEngine::goboParams(int index, double rotation01, double focus01) {
    GoboParams g;
    g.index = std::max(0, index);
    g.rotationDeg = std::fmod(clamp01(rotation01) * 360.0, 360.0);
    g.shake = 0.0;
    g.softness = clamp01(std::abs(clamp01(focus01) - 0.5) * 2.0);
    return g;
}

OpticalEngine::PrismParams OpticalEngine::prismParams(int facets, double rotation01, double beamAngleDeg) {
    PrismParams p;
    p.facets = std::clamp(facets, 0, 32);
    p.rotationDeg = std::fmod(clamp01(rotation01) * 360.0, 360.0);
    p.spreadDeg = p.facets > 1 ? beamAngleDeg * 0.6 : 0.0;
    return p;
}

std::vector<Vec3> OpticalEngine::prismImageOffsets(const PrismParams& p) {
    std::vector<Vec3> out;
    if (p.facets <= 0) return out;
    if (p.facets == 1) { out.push_back({0, 0, 0}); return out; }
    for (int i = 0; i < p.facets; ++i) {
        double a = deg2rad(p.rotationDeg + 360.0 * i / p.facets);
        out.push_back({std::cos(a) * p.spreadDeg, std::sin(a) * p.spreadDeg, 0});
    }
    return out;
}

std::vector<OpticalEngine::Pixel> OpticalEngine::evaluatePixels(
    const std::vector<ColorRgb>& colors, double dimmer, DimmingCurve curve) {
    double d = applyDimmingCurve(curve, dimmer);
    std::vector<Pixel> out;
    out.reserve(colors.size());
    for (auto c : colors) out.push_back({(c * d).clamped(), d});
    return out;
}

OpticalEngine::QualitySettings OpticalEngine::quality(QualityProfile q) {
    switch (q) {
        case QualityProfile::Draft:    return {16, 0, 512, false, false};
        case QualityProfile::Balanced: return {32, 16, 1024, true, true};
        case QualityProfile::High:     return {48, 32, 2048, true, true};
        case QualityProfile::Ultra:    return {64, 64, 4096, true, true};
    }
    return {32, 16, 1024, true, true};
}

} // namespace lumen::modules
