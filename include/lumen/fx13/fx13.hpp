#pragma once
// LUMEN fx13 — spatial synthesis & procedural choreography (depth 13).
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx2..fx7 GENERATE per-fixture values, fx8 PERFORMS, fx9 PROVES,
// fx10 MOVES/FIXES, fx11 COMPOSES/UNDERSTANDS, fx12 PROCESSES a bake as
// a signal. fx13 SYNTHESISES new material from space, rhythm and physics:
//   * Geometry — fixture layouts (line/grid/arc/circle), pan/tilt aiming
//     at a 3D target, inverse-square dimmer compensation, beam radius,
//     layout bounds/centroid/nearest/sort orders.
//   * Spatial fields — gradient, travelling wave, radial ripple, spiral,
//     rings, checker, plasma and seeded value-noise/fBm fields sampled
//     at fixture positions over time, optionally colourised through a
//     multi-stop palette, rendered straight to a bake.
//   * Rhythm — Euclidean (Bjorklund) patterns, pattern algebra
//     (rotate/invert/reverse/and/or/xor, polyrhythm by LCM), metrics,
//     and a step sequencer rendering per-fixture pattern offsets with
//     gate length and accents.
//   * Movement — Lissajous / circle / figure-8 / sweep / smooth random
//     walk pan-tilt paths with per-fixture phase spread.
//   * Physics — allocation-free spring-damper bank (live), spring and
//     pendulum bake simulation, and a seeded particle system splatted
//     onto fixtures as a brightness field.
//   * Transforms — fixture-order mirror/rotate/kaleidoscope remaps,
//     spatial reordering, and wavefront propagation delay (a look that
//     sweeps across the rig at a finite speed in m/s).
//   * Markov look generator — seeded state chains over palette stops.
// Everything is deterministic (splitmix64 / integer lattice hashing, no
// <random>) and NaN-aware where it consumes bakes: NaN means "not
// driven" and is preserved unless a function says otherwise. Positions
// are metres in a right-handed space: x stage-right, y up, z toward
// the audience. Angles in degrees unless a name says Rad.
//
// Performance contract: SpringBank13::step() performs ZERO heap
// allocations. Budgets: 1000 springs < 0.5 ms/step
// (kPerfBudgetSpringMs1000); field render 256 fixtures x 1800 frames
// < 250 ms (kPerfBudgetFieldMs). Both benchmarked in tests/fx13.
#include "lumen/fx12/fx12.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx13 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
namespace fx9 = lumen::fx9;
namespace fx10 = lumen::fx10;
namespace fx12 = lumen::fx12;

inline constexpr double kPerfBudgetSpringMs1000 = 0.5;  // 1000 springs/step
inline constexpr double kPerfBudgetFieldMs = 250.0;     // 256 fx x 1800 fr
inline constexpr int kMaxFieldFrames = 36000;           // 20 min @ 30 fps
inline constexpr int kMaxPatternSteps = 1024;
inline constexpr int kMaxParticles = 4096;

// ---------------------------------------------------------------- geometry
struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3 operator+(const Vec3& o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double s) const noexcept { return {x * s, y * s, z * s}; }
    bool operator==(const Vec3&) const = default;
};
[[nodiscard]] double length13(Vec3 v) noexcept;
[[nodiscard]] double distance13(Vec3 a, Vec3 b) noexcept;
[[nodiscard]] Vec3 normalize13(Vec3 v) noexcept;  // zero vector -> {0,0,0}

struct FixturePos13 {
    Vec3 pos;                       // metres
    double panRangeDeg = 540.0;     // total pan travel, centred at 0.5
    double tiltRangeDeg = 270.0;    // total tilt travel, centred at 0.5
    double panHomeDeg = 0.0;        // heading when pan == 0.5 (0 = +z)
    bool operator==(const FixturePos13&) const = default;
};
using Layout13 = std::vector<FixturePos13>;

// Layout generators. Counts <= 0 yield an empty layout.
[[nodiscard]] Layout13 makeLineLayout(int count, Vec3 start, Vec3 end);
[[nodiscard]] Layout13 makeGridLayout(int cols, int rows, Vec3 origin,
                                      double spacingX, double spacingY);
[[nodiscard]] Layout13 makeArcLayout(int count, Vec3 centre, double radius,
                                     double startDeg, double endDeg);
[[nodiscard]] Layout13 makeCircleLayout(int count, Vec3 centre, double radius);
// Two facing lines (front truss + back truss), interleaved F,B,F,B...
[[nodiscard]] Layout13 makeTwinTrussLayout(int perTruss, double width,
                                           double height, double depthGap);

struct LayoutStats13 {
    int count = 0;
    Vec3 min, max, centroid;
    double diagonal = 0;      // bounding-box diagonal, metres
    double meanSpacing = 0;   // mean nearest-neighbour distance (0 if <2)
};
[[nodiscard]] LayoutStats13 layoutStats(const Layout13& layout);
// Index of the fixture nearest `point` (-1 when empty; ties -> lowest).
[[nodiscard]] int nearestFixture(const Layout13& layout, Vec3 point) noexcept;

enum class SortOrder13 { AsIs, X, Y, Z, AngleAroundCentre, DistanceFromCentre };
[[nodiscard]] std::string_view sortOrderName(SortOrder13 o) noexcept;
[[nodiscard]] bool sortOrderFromName(std::string_view name, SortOrder13& out) noexcept;
// Permutation of fixture indices in the requested order (stable ties).
[[nodiscard]] std::vector<int> layoutOrder(const Layout13& layout,
                                           SortOrder13 order);

// Pan/tilt (normalised 0..1) aiming `fixture` at `target`. Pan 0.5 faces
// panHomeDeg; heading grows toward +x. Tilt 0.5 is horizontal, >0.5 aims
// up. `clamped` (when given) reports the ideal aim exceeded travel; the
// returned values are always inside [0,1]. Target == position -> centre.
struct Aim13 { double pan = 0.5, tilt = 0.5, distance = 0; bool clamped = false; };
[[nodiscard]] Aim13 aimAt(const FixturePos13& fixture, Vec3 target) noexcept;
// Inverse-square dimmer compensation: gain so illuminance at `distance`
// matches `referenceDistance`, clamped to [0, maxGain]. distance<=0 -> maxGain.
[[nodiscard]] double inverseSquareGain(double distance,
                                       double referenceDistance,
                                       double maxGain = 4.0) noexcept;
// Beam radius (metres) at `distance` for a normalised zoom mapped onto
// [minBeamDeg, maxBeamDeg] full angle. Negative distance -> 0.
[[nodiscard]] double beamRadius(double distance, double zoom01,
                                double minBeamDeg = 5.0,
                                double maxBeamDeg = 50.0) noexcept;
// Render a moving target: pan/tilt(/dimmer with inverse-square gain) for
// every fixture, target travelling start->end over the bake (smoothstep
// when `ease`). Attributes: Dimmer, Pan, Tilt.
[[nodiscard]] fx9::BakedShow9 renderAimBake(const Layout13& layout, int frames,
                                            double fps, Vec3 start, Vec3 end,
                                            bool ease = true,
                                            double referenceDistance = 8.0);

// ------------------------------------------------------------------ palette
struct PaletteStop13 { double at = 0; double r = 0, g = 0, b = 0;  // at: 0..1
    bool operator==(const PaletteStop13&) const = default; };
using Palette13 = std::vector<PaletteStop13>;
// Sample a palette (stops sorted internally by `at`; linear RGB blend,
// clamped ends). Empty palette -> black; one stop -> that colour.
[[nodiscard]] std::array<double, 3> samplePalette(const Palette13& palette,
                                                  double t) noexcept;
[[nodiscard]] std::vector<std::pair<std::string, Palette13>> factoryPalettes();
[[nodiscard]] bool paletteByName(std::string_view name, Palette13& out);

// ------------------------------------------------------------- noise / field
// Deterministic value noise in [0,1]: integer lattice hash + smoothstep
// interpolation. Same seed/point -> same value on every platform.
[[nodiscard]] double valueNoise13(double x, double y, double z,
                                  std::uint64_t seed) noexcept;
// Fractal sum of octaves (lacunarity 2, gain 0.5), normalised to [0,1].
[[nodiscard]] double fbm13(double x, double y, double z, int octaves,
                           std::uint64_t seed) noexcept;

enum class FieldKind13 { Gradient, TravelingWave, RadialRipple, Spiral,
                         Rings, Checker, Plasma, Noise };
[[nodiscard]] std::string_view fieldKindName(FieldKind13 k) noexcept;
[[nodiscard]] bool fieldKindFromName(std::string_view name, FieldKind13& out) noexcept;

struct FieldConfig13 {
    FieldKind13 kind = FieldKind13::TravelingWave;
    AttributeId attribute = attr::Dimmer;
    double scale = 0.25;        // spatial frequency, cycles per metre
    double speed = 0.5;         // temporal frequency, cycles per second
    double phase = 0.0;         // cycles
    double directionDeg = 0.0;  // Gradient/Wave heading in the x-z plane
    Vec3 centre{};              // Radial/Spiral/Rings centre
    double amplitude = 1.0;     // output = clamp01(offset + amplitude*raw)
    double offset = 0.0;
    double sharpness = 1.0;     // >1 narrows bright bands (pow curve)
    int octaves = 4;            // Noise only, 1..8
    std::uint64_t seed = 1;     // Noise only
    bool colorize = false;      // also write Red/Green/Blue from palette
    Palette13 palette;          // empty + colorize -> factory "Sunset"
    bool operator==(const FieldConfig13&) const = default;
};
[[nodiscard]] std::vector<Issue> validateFieldConfig(const FieldConfig13& cfg);
// Raw field value in [0,1] at a point/time, before amplitude/offset.
[[nodiscard]] double sampleFieldRaw(const FieldConfig13& cfg, Vec3 pos,
                                   double timeSec) noexcept;
// Full sample: clamp01(offset + amplitude * pow(raw, sharpness)).
[[nodiscard]] double sampleField(const FieldConfig13& cfg, Vec3 pos,
                                 double timeSec) noexcept;
struct FieldResult13 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;
};
// Render a field over a layout. Attributes: cfg.attribute, plus RGB when
// colorize (deduplicated). Refused over kMaxFieldFrames / empty layout.
[[nodiscard]] FieldResult13 renderFieldBake(const Layout13& layout, int frames,
                                            double fps,
                                            const FieldConfig13& cfg);
[[nodiscard]] std::vector<std::pair<std::string, FieldConfig13>>
factoryFieldPresets();
[[nodiscard]] bool fieldPresetByName(std::string_view name, FieldConfig13& out);

// ------------------------------------------------------------------- rhythm
// Euclidean rhythm: `pulses` hits spread as evenly as possible over
// `steps` (Bjorklund), rotated so the first hit lands at `rotation`.
// pulses<=0 -> all rests; pulses>=steps -> all hits; steps<=0 -> empty.
[[nodiscard]] std::vector<char> euclideanPattern(int pulses, int steps,
                                                 int rotation = 0);
[[nodiscard]] std::vector<char> rotatePattern(std::span<const char> p, int by);
[[nodiscard]] std::vector<char> invertPattern(std::span<const char> p);
[[nodiscard]] std::vector<char> reversePattern(std::span<const char> p);
enum class PatternOp13 { And, Or, Xor };
// Combine two patterns over their LCM length (capped at kMaxPatternSteps;
// over the cap the result is empty).
[[nodiscard]] std::vector<char> combinePatterns(std::span<const char> a,
                                                std::span<const char> b,
                                                PatternOp13 op);
struct PatternMetrics13 {
    int steps = 0, hits = 0;
    double density = 0;       // hits/steps
    double offbeat = 0;       // fraction of hits on odd steps
    int longestRest = 0;      // longest run of rests (wrapping)
    int longestRun = 0;       // longest run of hits (wrapping)
};
[[nodiscard]] PatternMetrics13 patternMetrics(std::span<const char> p) noexcept;

enum class SeqSpread13 { Same, RotatePerFixture, InvertOdd, MirrorHalf };
[[nodiscard]] std::string_view seqSpreadName(SeqSpread13 s) noexcept;
[[nodiscard]] bool seqSpreadFromName(std::string_view name, SeqSpread13& out) noexcept;
struct SequenceConfig13 {
    std::vector<char> pattern = euclideanPattern(3, 8);
    double bpm = 120.0;
    double stepsPerBeat = 2.0;   // 2 = eighth notes
    double gate = 0.8;           // fraction of a step a hit stays on, (0,1]
    double level = 1.0;          // hit level
    double accentLevel = 1.0;    // level on step 0 of each cycle
    double restLevel = 0.0;
    double attackSec = 0.005;    // linear ramps inside the gate
    double releaseSec = 0.05;
    SeqSpread13 spread = SeqSpread13::RotatePerFixture;
    AttributeId attribute = attr::Dimmer;
    bool operator==(const SequenceConfig13&) const = default;
};
[[nodiscard]] std::vector<Issue> validateSequenceConfig(const SequenceConfig13& cfg);
// Pattern as fixture `fixture` of `fixtureCount` plays it under `spread`.
[[nodiscard]] std::vector<char> spreadPattern(const SequenceConfig13& cfg,
                                              int fixture, int fixtureCount);
struct SequenceResult13 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;
};
// Render the sequencer for `fixtureCount` fixtures. Step timing is exact
// (frame time -> step position), ramps are linear and never exceed gate.
[[nodiscard]] SequenceResult13 renderSequenceBake(int fixtureCount, int frames,
                                                  double fps,
                                                  const SequenceConfig13& cfg);
[[nodiscard]] std::vector<std::pair<std::string, SequenceConfig13>>
factorySequencePresets();
[[nodiscard]] bool sequencePresetByName(std::string_view name,
                                        SequenceConfig13& out);

// ----------------------------------------------------------------- movement
enum class MovementKind13 { Lissajous, Circle, FigureEight, Sweep, RandomWalk };
[[nodiscard]] std::string_view movementKindName(MovementKind13 k) noexcept;
[[nodiscard]] bool movementKindFromName(std::string_view name,
                                        MovementKind13& out) noexcept;
struct MovementConfig13 {
    MovementKind13 kind = MovementKind13::Lissajous;
    double freqX = 0.25;        // cycles/sec (pan axis)
    double freqY = 0.375;       // cycles/sec (tilt axis)
    double ampX = 0.35;         // pan amplitude around centre, 0..0.5
    double ampY = 0.25;         // tilt amplitude around centre, 0..0.5
    double centreX = 0.5, centreY = 0.5;
    double phaseSpread = 1.0;   // cycles of phase across the rig (0 = unison)
    double phase = 0.0;         // global phase, cycles
    std::uint64_t seed = 1;     // RandomWalk only
    bool operator==(const MovementConfig13&) const = default;
};
[[nodiscard]] std::vector<Issue> validateMovementConfig(const MovementConfig13& cfg);
// Pan/tilt at a time for one fixture. Always inside [0,1].
[[nodiscard]] std::pair<double, double> movementAt(const MovementConfig13& cfg,
                                                   int fixture,
                                                   int fixtureCount,
                                                   double timeSec) noexcept;
// Peak pan/tilt speed (normalised units/sec) over one minute, sampled —
// a motor-safety estimate to compare against fixture limits.
[[nodiscard]] std::pair<double, double> movementPeakSpeed(
    const MovementConfig13& cfg) noexcept;
[[nodiscard]] fx9::BakedShow9 renderMovementBake(int fixtureCount, int frames,
                                                 double fps,
                                                 const MovementConfig13& cfg);
[[nodiscard]] std::vector<std::pair<std::string, MovementConfig13>>
factoryMovementPresets();
[[nodiscard]] bool movementPresetByName(std::string_view name,
                                        MovementConfig13& out);

// ------------------------------------------------------------------ physics
struct SpringConfig13 {
    double stiffness = 40.0;    // k, 1/s^2 (accel per unit error)
    double dampingRatio = 0.7;  // zeta: <1 under, =1 critical, >1 over
    double maxVelocity = 0.0;   // units/sec cap; 0 = uncapped
    bool operator==(const SpringConfig13&) const = default;
};
[[nodiscard]] std::vector<Issue> validateSpringConfig(const SpringConfig13& cfg);
// Damping coefficient c = 2*zeta*sqrt(k) for unit mass.
[[nodiscard]] double springDampingCoeff(const SpringConfig13& cfg) noexcept;
// Natural frequency of the spring, Hz.
[[nodiscard]] double springNaturalHz(const SpringConfig13& cfg) noexcept;

// Allocation-free bank of independent springs (semi-implicit Euler,
// sub-stepped internally so stiff springs stay stable at frame dt).
struct SpringResult13;
class SpringBank13 {
public:
    SpringBank13() = default;
    [[nodiscard]] bool valid() const noexcept { return !pos_.empty(); }
    [[nodiscard]] int size() const noexcept { return int(pos_.size()); }
    [[nodiscard]] const SpringConfig13& config() const noexcept { return cfg_; }
    [[nodiscard]] std::span<const double> positions() const noexcept { return pos_; }
    [[nodiscard]] std::span<const double> velocities() const noexcept { return vel_; }
    void reset(double value = 0.0) noexcept;   // all springs at rest there
    void setState(int i, double pos, double vel) noexcept;
    // Advance toward per-spring targets; writes positions to `out`
    // (may alias targets). NaN target = hold position, velocity decays.
    void step(std::span<const double> targets, double dtSec,
              std::span<double> out) noexcept;
private:
    friend struct SpringResult13;
    friend SpringResult13 cookSprings(int count, const SpringConfig13& cfg,
                                      double initial);
    SpringConfig13 cfg_;
    std::vector<double> pos_, vel_;
};
struct SpringResult13 {
    bool ok = false;
    std::vector<Issue> issues;
    SpringBank13 bank;
};
[[nodiscard]] SpringResult13 cookSprings(int count, const SpringConfig13& cfg,
                                         double initial = 0.0);
// Run every cell of `attribute` through a spring chasing the bake:
// overshoot/ringing included, NaN cells stay NaN (spring holds).
[[nodiscard]] fx9::BakedShow9 springBake(const fx9::BakedShow9& baked,
                                         AttributeId attribute,
                                         const SpringConfig13& cfg);

struct PendulumConfig13 {
    double lengthM = 2.0;       // pendulum length, metres
    double dampingRatio = 0.05;
    double startAngleDeg = 30.0;
    bool operator==(const PendulumConfig13&) const = default;
};
// Small-angle period 2*pi*sqrt(L/g), g = 9.80665.
[[nodiscard]] double pendulumPeriodSec(double lengthM) noexcept;
// Normalised swing series in [0,1] (0.5 = rest) integrated with the true
// nonlinear equation theta'' = -(g/L) sin(theta) - 2*zeta*w0*theta'.
[[nodiscard]] std::vector<double> pendulumSeries(const PendulumConfig13& cfg,
                                                 int frames, double fps);

struct ParticleConfig13 {
    int count = 128;
    std::uint64_t seed = 1;
    Vec3 emitter{0, 4, 0};
    double spreadM = 2.0;       // initial position box half-extent (x/z)
    double initialSpeed = 1.0;  // m/s, random direction biased up
    Vec3 gravity{0, -9.80665, 0};
    double drag = 0.1;          // 1/s velocity damping
    double lifeSec = 4.0;       // respawn at emitter after this
    double floorY = 0.0;        // bounce plane (restitution below)
    double restitution = 0.45;  // 0..1
    double splatRadiusM = 1.5;  // brightness falloff radius on fixtures
    bool operator==(const ParticleConfig13&) const = default;
};
[[nodiscard]] std::vector<Issue> validateParticleConfig(const ParticleConfig13& cfg);
// Particle positions per frame (frames x count), deterministic by seed.
[[nodiscard]] std::vector<Vec3> simulateParticles(const ParticleConfig13& cfg,
                                                  int frames, double fps);
// Dimmer bake: each fixture sums gaussian splats of nearby particles,
// soft-clamped to [0,1] via 1-exp(-sum).
[[nodiscard]] fx9::BakedShow9 renderParticleBake(const Layout13& layout,
                                                 int frames, double fps,
                                                 const ParticleConfig13& cfg);

// --------------------------------------------------------------- transforms
// Remap fixture order: output fixture i = input fixture order[i].
// Invalid permutation -> empty bake.
[[nodiscard]] fx9::BakedShow9 remapFixtures(const fx9::BakedShow9& baked,
                                            std::span<const int> order);
[[nodiscard]] fx9::BakedShow9 mirrorFixtures(const fx9::BakedShow9& baked);
[[nodiscard]] fx9::BakedShow9 rotateFixtureOrder(const fx9::BakedShow9& baked,
                                                 int by);
// Kaleidoscope fold: fixture i shows source fold(i) mirrored every
// `segment` fixtures (segment<=0 -> half the rig).
[[nodiscard]] fx9::BakedShow9 kaleidoscopeFixtures(const fx9::BakedShow9& baked,
                                                   int segment = 0);
// Reorder a bake into a spatial sort order of its layout.
[[nodiscard]] fx9::BakedShow9 sortBakeByLayout(const fx9::BakedShow9& baked,
                                               const Layout13& layout,
                                               SortOrder13 order);
// Wavefront propagation: each fixture's timeline is delayed by
// distance(origin, fixture)/speedMps (linear interpolation, discrete
// attributes hold, head holds first frame). speed<=0 -> unchanged copy.
[[nodiscard]] fx9::BakedShow9 propagationDelay(const fx9::BakedShow9& baked,
                                               const Layout13& layout,
                                               Vec3 origin, double speedMps);

// ------------------------------------------------------------------- markov
struct MarkovConfig13 {
    // Row-major transition matrix, states x states, rows sum to ~1.
    std::vector<double> transitions;
    int states = 0;
    int startState = 0;
    std::uint64_t seed = 1;
    bool operator==(const MarkovConfig13&) const = default;
};
[[nodiscard]] std::vector<Issue> validateMarkovConfig(const MarkovConfig13& cfg);
// Stationary distribution by power iteration (empty when invalid).
[[nodiscard]] std::vector<double> markovStationary(const MarkovConfig13& cfg);
// Seeded state sequence (length `steps`), first entry = startState.
[[nodiscard]] std::vector<int> markovSequence(const MarkovConfig13& cfg, int steps);
// Dimmer+RGB bake: each fixture runs its own chain (seed offset by
// fixture), stepping every `stepSec`, colour/level from palette stops
// (state i -> palette at i/(states-1), level = luminance-ish max rgb).
[[nodiscard]] fx9::BakedShow9 renderMarkovBake(int fixtureCount, int frames,
                                               double fps,
                                               const MarkovConfig13& cfg,
                                               const Palette13& palette,
                                               double stepSec = 0.5);

// -------------------------------------------------------------- text / AI
// Stable line-based interchange; parsers are atomic (output untouched on
// error) and report the first problem in `error` when given.
[[nodiscard]] std::string fieldConfigToText(const FieldConfig13& cfg);
[[nodiscard]] bool fieldConfigFromText(std::string_view text, FieldConfig13& out,
                                       std::string* error = nullptr);
[[nodiscard]] std::string movementConfigToText(const MovementConfig13& cfg);
[[nodiscard]] bool movementConfigFromText(std::string_view text,
                                          MovementConfig13& out,
                                          std::string* error = nullptr);
[[nodiscard]] std::string sequenceConfigToText(const SequenceConfig13& cfg);
[[nodiscard]] bool sequenceConfigFromText(std::string_view text,
                                          SequenceConfig13& out,
                                          std::string* error = nullptr);

// Deterministic, offline AI hooks. Suggestions are candidates; applying
// one is the caller's validated, undoable edit.
struct FieldSuggestion13 {
    FieldConfig13 config;
    std::string presetName;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] FieldSuggestion13 suggestField(std::string_view intent, double bpm,
                                             double energy,
                                             const fx2::TeachLog* teach = nullptr);
struct MovementSuggestion13 {
    MovementConfig13 config;
    std::string presetName;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] MovementSuggestion13 suggestMovement(
    std::string_view intent, double bpm, double energy,
    const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explainField(const FieldConfig13& cfg);
[[nodiscard]] std::string explainMovement(const MovementConfig13& cfg);
[[nodiscard]] std::string explainSequence(const SequenceConfig13& cfg);
[[nodiscard]] std::string explainLayout(const Layout13& layout);

} // namespace lumen::fx13
