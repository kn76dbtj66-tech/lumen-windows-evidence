#pragma once
// LUMEN color4 — rig-wide colour: spatial assignment across fixture
// positions (gradients, radial, mirror, zones/roles, seeded jitter) and
// cross-fixture colour matching (find one colour every fixture type can
// actually reach, with per-fixture virtual drives). Demo mode only:
// drives are virtual, nothing is transmitted.
#include "lumen/color/color.hpp"
#include "lumen/color/mixing.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::color4 {

using color::EmitterSet;
using color::Srgb;
using color::Xyz;

struct RigFixture {
    std::string id;
    double x = 0, y = 0, z = 0;   // metres, stage coordinates
    std::string group;
    std::string role;             // e.g. "key", "fill", "back", "beam", "wash"
    EmitterSet emitters;          // empty -> colour-only assignment
    bool hasEmitters = false;
    double maxIntensity = 1.0;
};

struct RigAssignment {
    std::string fixtureId;
    Srgb color{0, 0, 0};
    double intensity = 1.0;
    double t01 = 0;               // pattern parameter that produced the colour
};

enum class SpatialPattern {
    Solid,        // palette[0] everywhere
    LinearX, LinearY, LinearZ, // gradient along an axis (auto-ranged)
    LinearAngle,  // gradient along angleDeg in the XY plane
    Radial,       // centre -> edge
    Angular,      // around centre (hue-wheel style sweep of the palette)
    MirrorX,      // gradient mirrored about centre.x (symmetric rigs)
    Alternating,  // palette cycles by index
    CheckerXZ,    // two-colour checker in plan view
};
const char* spatialPatternName(SpatialPattern p);

struct RigAssignOptions {
    SpatialPattern pattern = SpatialPattern::LinearX;
    std::vector<Srgb> palette;    // empty -> white
    double centerX = 0, centerY = 0, centerZ = 0;
    bool autoCenter = true;       // centre = rig centroid (Radial/Angular/Mirror)
    double angleDeg = 0;          // LinearAngle
    double spread = 0;            // metres for full gradient; 0 = auto-range
    double phase = 0;             // 0..1 palette phase shift (wraps)
    bool reverse = false;
    double intensity = 1.0;
    // Deterministic per-fixture variation (same seed -> same rig look).
    double jitterHueDeg = 0, jitterLightness = 0; // lightness in Lab L* units
    std::uint64_t seed = 1;
};
std::vector<RigAssignment> assignRigColors(const std::vector<RigFixture>& fixtures,
                                           const RigAssignOptions& opts);
// Colour by role name; unknown roles get `fallback`.
std::vector<RigAssignment> assignByRole(const std::vector<RigFixture>& fixtures,
                                        const std::map<std::string, Srgb>& roleColors,
                                        const Srgb& fallback = {1, 1, 1},
                                        double intensity = 1.0);
// Two-zone split (e.g. warm front / cool back) by z threshold.
std::vector<RigAssignment> assignTwoZone(const std::vector<RigFixture>& fixtures,
                                         double zThreshold, const Srgb& front,
                                         const Srgb& back, double intensity = 1.0);
// Mean CIEDE2000 to the Lab centroid and a 0..1 uniformity score (1 = equal).
struct UniformityReport { double meanDeltaE = 0, maxDeltaE = 0, score = 1; };
UniformityReport rigUniformity(const std::vector<Srgb>& colors);

// ------------------------------------------------- cross-fixture matching
struct FixtureMatchInput {
    std::string id;
    EmitterSet emitters;
    double maxIntensity = 1.0;
};
struct FixtureMatchResult {
    std::string id;
    std::vector<double> drives;   // virtual drives 0..maxDrive
    Xyz achieved{};
    double deltaE = 0;            // vs common target
    double powerWatts = 0;
    bool rescaled = false;        // fixture could not reach target brightness
};
struct RigMatchReport {
    Srgb requested{1, 1, 1};
    Srgb common{1, 1, 1};         // colour actually aimed at (may be desaturated)
    Xyz target{};
    double intensity = 1.0;       // achieved common intensity scale
    double chromaScale = 1.0;     // 1 = requested colour untouched
    std::vector<FixtureMatchResult> fixtures;
    double meanDeltaE = 0, maxDeltaE = 0, totalPowerWatts = 0;
    double uniformityScore = 1;
    bool withinTolerance = false;
    std::string note;
};
// Find the most saturated/brightest version of `target` that every fixture
// can reproduce within toleranceDeltaE (search over chroma x intensity),
// then solve per-fixture drives. Empty input -> report with note, no fixtures.
RigMatchReport matchColorAcrossRig(const std::vector<FixtureMatchInput>& inputs,
                                   const Srgb& target, double intensity = 1.0,
                                   double toleranceDeltaE = 2.0);
// Same, for a white at kelvin (+ optional Duv offset).
RigMatchReport matchWhiteAcrossRig(const std::vector<FixtureMatchInput>& inputs,
                                   double kelvin, double duv = 0.0,
                                   double intensity = 1.0,
                                   double toleranceDeltaE = 2.0);
// Scales that pull every achieved luminance down to the dimmest fixture
// (equal-Y trim). Empty/all-black -> all ones.
std::vector<double> equalizeIntensityScales(const std::vector<Xyz>& achieved);

} // namespace lumen::color4
