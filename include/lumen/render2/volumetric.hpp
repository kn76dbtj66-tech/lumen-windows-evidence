#pragma once
// LUMEN render2 — CPU beam volumetrics approximation. Visualization only,
// demo mode: no physical output, no photometric claims. Builds on the
// stage2 optical model (haze phase function, occluder transmittance).
#include "lumen/modules/common.hpp"
#include "lumen/stage2/optical.hpp"
#include <cstdint>
#include <vector>

namespace lumen::render2 {
using modules::ColorRgb;
using modules::Vec3;

// A finite light cone. Half-angles: beam = bright core, field = outer edge
// where density reaches zero (smoothstep between the two radii).
struct BeamCone {
    Vec3 apex{};                       // lens position, metres
    Vec3 direction{0, -1, 0};          // aim, normalized internally
    double beamHalfAngleDeg = 7.5;
    double fieldHalfAngleDeg = 12.0;
    double lengthM = 12.0;             // truncation (floor hit / throw)
    double intensity = 1.0;            // relative, on axis at apex
    ColorRgb color{1, 1, 1};
    double startRadiusM = 0.05;        // lens radius, avoids apex singularity
    double axialFalloff = 1.0;         // exponent on (1 - t/length) taper
    double noiseAmount = 0.0;          // 0..1 haze breakup amount
    double noiseScale = 0.35;          // noise features per metre
    std::uint32_t seed = 1;
};

double beamRadiusAt(const BeamCone& b, double axialDistM);       // field radius
double beamCoreRadiusAt(const BeamCone& b, double axialDistM);   // beam radius
// Normalized shape 0..1 (before intensity) and full density (= shape*intensity).
double beamShapeAt(const BeamCone& b, Vec3 point, double timeSec = 0.0);
double beamDensityAt(const BeamCone& b, Vec3 point, double timeSec = 0.0);
// Deterministic 3D value noise in 0..1 (trilinear hashed lattice).
double valueNoise3(Vec3 p, std::uint32_t seed = 1);

struct RayConeHit {
    bool hit = false;
    double tEnter = 0, tExit = 0;      // along normalized ray direction
    bool startsInside = false;
};
// Analytic ray vs finite cone (field angle). dir need not be normalized;
// t is measured in units of |dir| steps scaled to metres when |dir|==1.
RayConeHit rayConeIntersect(Vec3 origin, Vec3 dir, const BeamCone& b);

struct VolumetricParams {
    int maxSteps = 64;                 // marching budget per ray
    double sigma = 0.10;               // extinction per metre at shape==1
    double hazeDensity01 = 0.4;        // ambient haze (stage2 HazeParams)
    double anisotropyG = 0.35;         // Henyey-Greenstein g
    bool useJitter = true;             // deterministic per-ray step offset
    std::uint32_t jitterSeed = 7;
    double earlyTransmittance = 0.01;  // stop marching below this
    bool shadowed = false;             // per-step occluder transmittance
    double timeSec = 0.0;
};
struct VolumetricResult {
    ColorRgb inscatter{};              // additive HDR-ish contribution
    double transmittance = 1.0;        // surviving background fraction
    double opticalDepth = 0.0;
    int stepsUsed = 0;
    int beamsHit = 0;
    bool earlyTerminated = false;
};
// March one view ray through all beams: Beer-Lambert extinction, HG phase,
// optional shadowing. Only the union span of cone hits is marched.
VolumetricResult integrateBeams(Vec3 origin, Vec3 dir, double maxDistM,
                                const std::vector<BeamCone>& beams,
                                const VolumetricParams& p = {},
                                const std::vector<stage2::Occluder>& occluders = {});

// Importance for beam culling under a budget: intensity * angular size,
// distance-attenuated. Indices sorted most-important first, capped.
double beamImportance(const BeamCone& b, Vec3 cameraPos);
std::vector<size_t> selectTopBeams(const std::vector<BeamCone>& beams,
                                   Vec3 cameraPos, size_t maxCount);

// Additive cone-surface mesh (GPU fallback / cheap tier): rings apex->end,
// per-vertex alpha with axial taper and view-dependent silhouette fade.
struct BeamVertex { Vec3 position; double alpha = 0; double u = 0, v = 0; };
struct BeamMesh {
    std::vector<BeamVertex> vertices;
    std::vector<std::uint32_t> indices;
    int rings = 0, segments = 0;
    [[nodiscard]] size_t triangleCount() const { return indices.size() / 3; }
};
BeamMesh buildBeamMesh(const BeamCone& b, int segments = 24, int rings = 6,
                       Vec3 cameraPos = {0, 1.6, 12});
// 0..1 fade for a cone-surface point seen from cameraPos (edges brighter,
// head-on through the cone dimmer — the classic additive-cone correction).
double viewFadeFactor(const BeamCone& b, Vec3 surfacePoint, Vec3 cameraPos);

// Mean on-axis density per axial slice (cheap light-shaft preview / meter).
std::vector<double> axialProfile(const BeamCone& b, int slices = 16,
                                 double timeSec = 0.0);
// Convert a stage2 BeamSource (full beam/field angles) to a BeamCone.
BeamCone beamConeFromSource(const stage2::BeamSource& s, double lengthM = 12.0);

} // namespace lumen::render2
