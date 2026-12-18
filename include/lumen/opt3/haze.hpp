#pragma once
// LUMEN opt3 — haze / atmosphere model (depth 3).
// Extinction-based: sigma [1/m], Beer-Lambert transmittance, Koschmieder
// visibility, Henyey-Greenstein phase, single-scattering view-ray integral
// through photometric beams. Documented approximation for visualization and
// show planning (how much haze, will beams read, how fast the room clears)
// — not a safety/visibility certification. Demo mode only.
#include "lumen/opt3/photometry.hpp"
#include <cstddef>
#include <string>
#include <vector>

namespace lumen::opt3 {

enum class AtmosphereKind { Haze, Fog, LowFogCO2, DryIce, Dust };
const char* toString(AtmosphereKind k);

struct Atmosphere {
    AtmosphereKind kind = AtmosphereKind::Haze;
    double density01 = 0.4;        // operator level 0..1
    double sigmaAtFull = 0.22;     // extinction /m at density 1 (haze ~0.15-0.3,
                                   // fog up to ~1.0; presets set this)
    double albedo = 0.92;          // scattering / extinction (rest absorbed)
    double anisotropyG = 0.45;     // HG g: haze forward-scatters (0.3-0.6)
    double layerHeightM = 0.0;     // >0: density falls off above this height
                                   // (low fog / CO2 / dry ice blanket)
    double layerFalloffM = 0.35;   // e-folding height above the layer
    ColorRgb tint{0.82, 0.86, 0.95};
    static Atmosphere preset(AtmosphereKind k, double density01);
};

double sigma(const Atmosphere& a);                       // extinction /m at floor level
double scatteringSigma(const Atmosphere& a);             // sigma * albedo
double transmittance(const Atmosphere& a, double distanceM); // exp(-sigma d), uniform
double opticalDepth(const Atmosphere& a, double distanceM);
double meanFreePathM(const Atmosphere& a);               // 1/sigma
double visibilityM(const Atmosphere& a);                 // Koschmieder 3.912/sigma
// Density multiplier at height y (1 inside layer / no layer, exp falloff above).
double layerFactor(const Atmosphere& a, double yM);
double sigmaAt(const Atmosphere& a, Vec3 point);         // uniform + layer (no puffs)

// Phase functions (per steradian, integrate to 1 over the sphere for HG/Rayleigh).
double phaseHG(double cosTheta, double g);
double phaseRayleigh(double cosTheta);
// Forward/back scatter ratio at +/-30 deg — why beams read better from the side.
double forwardBackRatio(const Atmosphere& a);

// ------------------------------------------------------------- puff sources
struct HazeEmitter {
    Vec3 position{};
    double rate = 1.0;          // relative output 0..~2
    double radiusM = 1.2;       // initial plume radius
    double riseMPerSec = 0.15;  // buoyant rise (negative = sinks, CO2/dry ice)
    double ageSec = 0.0;        // plume age; radius grows ~sqrt(age)
    double diffusion = 0.08;    // m^2/s-ish spreading coefficient
};
double emitterRadiusAt(const HazeEmitter& e);
Vec3 emitterCenterAt(const HazeEmitter& e);
// Extra density01 contribution of all emitters at a point (Gaussian plumes).
double emitterDensityAt(const std::vector<HazeEmitter>& emitters, Vec3 point);
// Full sigma field: base atmosphere (with layer) + emitters.
double sigmaFieldAt(const Atmosphere& a, const std::vector<HazeEmitter>& emitters, Vec3 point);
// Transmittance along a segment through the field (numeric, midpoint steps).
double segmentTransmittance(const Atmosphere& a, const std::vector<HazeEmitter>& emitters,
                            Vec3 from, Vec3 to, int steps = 24);

// ------------------------------------------------------- beam inscattering
struct HazeBeam {
    Vec3 apex{};
    Vec3 direction{0, -1, 0};
    FixturePhotometry photometry;  // peak candela drives inscatter brightness
    double lengthM = 14.0;
};
struct InscatterResult {
    ColorRgb inscatter{};          // additive, relative luminance units
    double transmittance = 1.0;    // surviving background along the ray
    double opticalDepth = 0.0;
    int stepsUsed = 0;
    bool earlyTerminated = false;
};
// Single-scattering march of a view ray: at each step, sum over beams of
// sigma_scat * I_beam(theta) / d^2 * phaseHG(scatter angle), attenuated by
// transmittance camera->step and light->step (uniform haze for the light leg,
// field for the camera leg when emitters are given).
InscatterResult marchViewRay(Vec3 cameraPos, Vec3 rayDir, double maxDistM,
                             const std::vector<HazeBeam>& beams, const Atmosphere& a,
                             const std::vector<HazeEmitter>& emitters = {},
                             int maxSteps = 96);
// Beam "readability": inscatter luminance of a ray crossing the beam at
// `crossDistanceM` from the fixture, vs the same ray with no beam.
// >1 means the beam stands out over the ambient veil.
// backgroundLuminance: fixed stage/audience veil floor in the same relative
// units as inscatter; without it contrast would be density-independent at
// low density (beam and ambient both scale with sigma).
double beamContrast(const HazeBeam& beam, const Atmosphere& a, Vec3 cameraPos,
                    double crossDistanceM = 6.0, double backgroundLuminance = 1.0);
// Solve density01 for a target beam contrast (bisection; -1 if unreachable).
double densityForContrast(const HazeBeam& beam, Atmosphere a, Vec3 cameraPos,
                          double targetContrast, double crossDistanceM = 6.0);

// ------------------------------------------------------------ room dynamics
struct RoomHaze {
    double volumeM3 = 4000.0;      // venue air volume
    double airChangesPerHour = 2.0;// ventilation
    double machineOutput = 1.0;    // relative haze output at full DMX
    double fillRatePerMin = 0.06;  // density01/min at full output, reference volume
    double referenceVolumeM3 = 4000.0;
};
// Steady-state density for a machine level; time to reach a target from 0;
// decay half-life with machine off; DMX level needed to hold a target.
double steadyStateDensity(const RoomHaze& r, double machine01);
double minutesToReach(const RoomHaze& r, double machine01, double target01);
double decayHalfLifeMin(const RoomHaze& r);
double machineLevelToHold(const RoomHaze& r, double target01); // >1 = undersized
// Density after dt minutes from current, machine at machine01 (analytic ODE:
// dD/dt = fill*(1-D) - vent*D).
double densityAfter(const RoomHaze& r, double current01, double machine01, double dtMin);

// ------------------------------------------------------------ diagnostics/AI
std::vector<Diagnostic> diagnoseAtmosphere(const Atmosphere& a, double throwM = 12.0);
std::string explainAtmosphere(const Atmosphere& a, double throwM = 12.0);

} // namespace lumen::opt3
