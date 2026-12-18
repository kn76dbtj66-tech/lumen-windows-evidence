#pragma once
// LUMEN fx15 — temporal intelligence & living systems (depth 15).
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx13 synthesises from space/rhythm/physics, fx14 knows mounts, volumes,
// rig topology and motor limits. fx15 knows TIME and LIFE:
//   * Tempo — tempo maps (linear BPM ramps between points, exact analytic
//     beat<->seconds both ways), swing/groove quantisation, robust tap
//     tempo, and a phase-locked beat tracker fed by onsets.
//   * Cellular automata — elementary rules (30/90/110...), Game of Life
//     and Brian's Brain, allocation-free stepping, ghost-fade glow.
//   * Reaction-diffusion — Gray-Scott (coral/mitosis/maze/spots) with a
//     stability-checked explicit solver, sampled onto a layout.
//   * Boids — 3D flocking (separation/alignment/cohesion + attractor,
//     orbit and flow), order-parameter diagnostics, aim-at-nearest bake.
//   * Tracking — constant-velocity Kalman tracker (dropout-tolerant),
//     latency-compensating predictive follow bake, offline RTS smoother.
//   * Sequencing — exact Viterbi/DP look sequencing against a target
//     energy arc (switch penalty, feature smoothness, max-repeat runs),
//     plus applying a plan to a bake with crossfaded intensity.
//   * Evolution — deterministic seeded genetic optimiser for any bounded
//     parameter vector (tune an effect against a scored objective).
//   * Occlusion — sphere/box occluders shadowing beams (soft sphere
//     coverage, exact box slab test), applied to a bake; beam floor-pool
//     footprint ellipse for an oriented fixture.
// Everything is deterministic (splitmix64, no <random>). NaN means "not
// driven" and is preserved where a function consumes a bake. Positions
// are metres, right-handed (fx13/fx14). Angles in degrees unless Rad.
#include "lumen/fx14/fx14.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx15 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
namespace fx9 = lumen::fx9;
namespace fx13 = lumen::fx13;
namespace fx14 = lumen::fx14;
using fx13::Layout13;
using fx13::Palette13;
using fx13::Vec3;

inline constexpr double kPerfBudgetGrayScottMs = 2.0;  // 128x128 step
inline constexpr double kPerfBudgetBoidsMs = 4.0;      // 512 boids step
inline constexpr double kPerfBudgetCaMs = 250.0;       // 256 fx x 1800 fr
inline constexpr double kPerfBudgetViterbiMs = 5.0;    // 64 bars x 32 looks
inline constexpr double kPerfBudgetKalmanMs = 0.5;     // 1000 predict+update
inline constexpr int kMaxFrames15 = 36000;             // 20 min @ 30 fps
inline constexpr int kMaxGridSide15 = 256;
inline constexpr int kMaxBoids15 = 2048;
inline constexpr int kMaxCaWidth15 = 4096;
inline constexpr int kMaxLooks15 = 128;
inline constexpr int kMaxBars15 = 4096;

struct BakeResult15 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;
};

// ------------------------------------------------------------------- tempo
// One tempo-map point. Between points BPM ramps LINEARLY IN BEAT; before
// the first / after the last point BPM is held. Beats may start anywhere
// (usually 0); points must be strictly increasing in beat.
struct TempoPoint15 {
    double beat = 0;
    double bpm = 120;
    bool operator==(const TempoPoint15&) const = default;
};
using TempoMap15 = std::vector<TempoPoint15>;
[[nodiscard]] std::vector<Issue> validateTempoMap(std::span<const TempoPoint15> map);
// dt = integral of 60/bpm(beat) dbeat (analytic log form on ramps,
// inverted to machine precision for secondsToBeat).
// Empty/invalid map -> NaN. beatToSeconds is anchored so the first point's
// beat is at t=0 only if it is beat 0; generally t(first.beat)=0 offset by
// the held-tempo extrapolation back to beat 0, i.e. t(0)=0 always.
[[nodiscard]] double bpmAtBeat(std::span<const TempoPoint15> map, double beat) noexcept;
[[nodiscard]] double beatToSeconds(std::span<const TempoPoint15> map, double beat) noexcept;
[[nodiscard]] double secondsToBeat(std::span<const TempoPoint15> map, double seconds) noexcept;
// Swing: quantise a beat position to a subdivision grid (e.g. 2 = 8ths),
// delaying odd grid slots by swing01 * (slot/2)... swing01 in [0,1]:
// 0 = straight, 1 = full triplet feel (odd slot at 2/3). Returns the
// swung beat of the nearest grid slot. Invalid subdivision -> input.
[[nodiscard]] double swingQuantize(double beat, int subdivision, double swing01) noexcept;
// Groove offset (in beats) applied to a grid slot index under swing.
[[nodiscard]] double swingOffsetBeats(long long slot, int subdivision,
                                      double swing01) noexcept;

struct TapTempo15 {
    bool ok = false;
    double bpm = 0;
    double confidence = 0;  // 0..1, from interval consistency
    int usedTaps = 0;       // intervals surviving outlier rejection
};
// Robust tap tempo: median interval, then reject intervals deviating
// >25% from the median and average the rest. Needs >=3 taps, increasing.
[[nodiscard]] TapTempo15 tapTempo(std::span<const double> tapSeconds);

struct BeatTrackerConfig15 {
    double initialBpm = 120;
    double phaseGain = 0.35;    // 0..1 anchor correction per onset
    double periodGain = 0.12;   // 0..1 period correction per onset
    double minBpm = 30, maxBpm = 300;
    bool operator==(const BeatTrackerConfig15&) const = default;
};
struct BeatUpdate15 {
    bool accepted = false;      // false = outlier onset, state untouched
    double bpm = 0;
    double phaseErrorBeats = 0; // signed, in (-0.5, 0.5]
    double confidence = 0;      // 0..1 EMA of onset agreement
    bool locked = false;        // confidence > 0.75 and >= 8 onsets
};
// Phase-locked loop over onset times (seconds, increasing). The first
// onset anchors beat 0. Onsets landing >0.35 beat off the predicted grid
// are rejected as outliers (syncopation/double-triggers) without moving
// the grid; genuine tempo drift is tracked through the period gain.
class BeatTracker15 {
public:
    explicit BeatTracker15(const BeatTrackerConfig15& cfg = {});
    BeatUpdate15 update(double onsetSec);
    [[nodiscard]] double bpm() const noexcept { return 60.0 / period_; }
    [[nodiscard]] double confidence() const noexcept { return confidence_; }
    [[nodiscard]] int onsets() const noexcept { return onsets_; }
    [[nodiscard]] int outliers() const noexcept { return outliers_; }
    // Beat phase (fractional beats since anchor) at a time; NaN pre-anchor.
    [[nodiscard]] double beatAt(double sec) const noexcept;
    // Time of the next whole beat strictly after `sec`; NaN pre-anchor.
    [[nodiscard]] double nextBeatSec(double sec) const noexcept;
    void reset() noexcept;
private:
    BeatTrackerConfig15 cfg_;
    double period_ = 0.5, anchor_ = 0;
    double confidence_ = 0;
    int onsets_ = 0, outliers_ = 0;
    long long lastBeatIndex_ = 0;
    bool anchored_ = false;
};

struct BeatPulseConfig15 {
    TempoMap15 tempo{{0, 120}};
    double decayBeats = 0.45;   // pulse decay time constant, in beats
    double spreadBeats = 0.0;   // per-fixture beat offset across the rig
    int subdivision = 1;        // pulses per beat (1,2,4...)
    double swing01 = 0.0;
    AttributeId attribute = attr::Dimmer;
    bool colorize = false;
    Palette13 palette;          // empty + colorize -> fx13 "Sunset"
    bool operator==(const BeatPulseConfig15&) const = default;
};
[[nodiscard]] std::vector<Issue> validateBeatPulseConfig(const BeatPulseConfig15& cfg);
// Dimmer pulses on the (swung) tempo grid, decaying exponentially,
// phase-spread across fixture order. Beat 0 lands at t=0.
[[nodiscard]] BakeResult15 renderBeatPulseBake(int fixtureCount, int frames,
                                               double fps,
                                               const BeatPulseConfig15& cfg);
[[nodiscard]] std::vector<std::pair<std::string, BeatPulseConfig15>>
factoryBeatPulsePresets();
[[nodiscard]] bool beatPulsePresetByName(std::string_view name,
                                         BeatPulseConfig15& out);

// -------------------------------------------------------- cellular automata
enum class CaKind15 { Elementary, Life, BriansBrain };
[[nodiscard]] std::string_view caKindName(CaKind15 k) noexcept;
[[nodiscard]] bool caKindFromName(std::string_view name, CaKind15& out) noexcept;
enum class CaSeed15 { Random, Single, Glider, Symmetric };
[[nodiscard]] std::string_view caSeedName(CaSeed15 s) noexcept;
[[nodiscard]] bool caSeedFromName(std::string_view name, CaSeed15& out) noexcept;

struct CaConfig15 {
    CaKind15 kind = CaKind15::Life;
    int width = 64;             // cells across (elementary: row length)
    int height = 36;            // 2D kinds only
    int rule = 30;              // elementary only, 0..255
    double density = 0.22;      // Random seed fill probability
    std::uint64_t seed = 1;
    CaSeed15 seedMode = CaSeed15::Random;
    bool wrap = true;           // toroidal edges (else dead border)
    double ghostDecay = 0.82;   // glow retained per step after death
    int stepsPerFrame = 1;
    AttributeId attribute = attr::Dimmer;
    bool colorize = false;
    Palette13 palette;          // empty + colorize -> fx13 "Neon"
    bool operator==(const CaConfig15&) const = default;
};
[[nodiscard]] std::vector<Issue> validateCaConfig(const CaConfig15& cfg);

struct CaResult15;
class Cellular15 {
public:
    Cellular15() = default;
    [[nodiscard]] bool valid() const noexcept { return w_ > 0; }
    [[nodiscard]] int width() const noexcept { return w_; }
    [[nodiscard]] int height() const noexcept { return h_; }
    [[nodiscard]] long long generation() const noexcept { return gen_; }
    [[nodiscard]] int population() const noexcept;  // state-1 cells
    // Cell state: 0 dead, 1 alive/firing, 2 refractory (Brian's Brain).
    [[nodiscard]] int cell(int x, int y) const noexcept;
    [[nodiscard]] double glow(int x, int y) const noexcept;  // 0..1 w/ ghost
    void setCell(int x, int y, int state) noexcept;
    void clear() noexcept;
    void reseed(const CaConfig15& cfg);  // same geometry assumed
    void step() noexcept;                // allocation-free
private:
    friend struct CaResult15;
    friend CaResult15 cookCa(const CaConfig15&);
    CaConfig15 cfg_{};
    int w_ = 0, h_ = 0;
    long long gen_ = 0;
    std::vector<std::uint8_t> cur_, nxt_;
    std::vector<float> glow_;
};
struct CaResult15 {
    bool ok = false;
    std::vector<Issue> issues;
    Cellular15 ca;
};
[[nodiscard]] CaResult15 cookCa(const CaConfig15& cfg);
// Elementary: fixture i samples cell i % width. 2D kinds: fixture x/y in
// the layout bounds map onto the grid (y up). Value = glow.
[[nodiscard]] BakeResult15 renderCaBake(const Layout13& layout, int frames,
                                        double fps, const CaConfig15& cfg);
[[nodiscard]] std::vector<std::pair<std::string, CaConfig15>> factoryCaPresets();
[[nodiscard]] bool caPresetByName(std::string_view name, CaConfig15& out);

// ------------------------------------------------------- reaction-diffusion
struct GrayScottConfig15 {
    int width = 96, height = 96;
    double feed = 0.0545, kill = 0.062;   // coral defaults
    double du = 0.16, dv = 0.08, dt = 1.0;
    int spots = 12;                       // seeded B blobs
    double spotRadius = 3.0;              // cells
    std::uint64_t seed = 1;
    bool wrap = true;
    int stepsPerFrame = 8;
    double gain = 2.2;                    // dimmer = clamp01(B * gain)
    AttributeId attribute = attr::Dimmer;
    bool colorize = true;
    Palette13 palette;          // empty + colorize -> fx13 "Ultraviolet"
    bool operator==(const GrayScottConfig15&) const = default;
};
// Stability: explicit 5-point Laplacian needs dt*max(du,dv) <= 0.25.
[[nodiscard]] std::vector<Issue> validateGrayScottConfig(const GrayScottConfig15& cfg);

struct GrayScottResult15;
class GrayScott15 {
public:
    GrayScott15() = default;
    [[nodiscard]] bool valid() const noexcept { return w_ > 0; }
    [[nodiscard]] int width() const noexcept { return w_; }
    [[nodiscard]] int height() const noexcept { return h_; }
    [[nodiscard]] long long steps() const noexcept { return steps_; }
    [[nodiscard]] double meanB() const noexcept;
    [[nodiscard]] double maxB() const noexcept;
    // Bilinear B concentration at u,v in [0,1] (clamped).
    [[nodiscard]] double sampleB(double u, double v) const noexcept;
    void step() noexcept;  // allocation-free
    void stepN(int n) noexcept;
private:
    friend struct GrayScottResult15;
    friend GrayScottResult15 cookGrayScott(const GrayScottConfig15&);
    GrayScottConfig15 cfg_{};
    int w_ = 0, h_ = 0;
    long long steps_ = 0;
    std::vector<float> u_, v_, un_, vn_;
};
struct GrayScottResult15 {
    bool ok = false;
    std::vector<Issue> issues;
    GrayScott15 sim;
};
[[nodiscard]] GrayScottResult15 cookGrayScott(const GrayScottConfig15& cfg);
// Layout x/y bounds map to u/v. Warm-up steps run before frame 0 so the
// pattern exists from the first frame (stepsPerFrame * 4 warm-up).
[[nodiscard]] BakeResult15 renderGrayScottBake(const Layout13& layout,
                                               int frames, double fps,
                                               const GrayScottConfig15& cfg);
[[nodiscard]] std::vector<std::pair<std::string, GrayScottConfig15>>
factoryGrayScottPresets();
[[nodiscard]] bool grayScottPresetByName(std::string_view name,
                                         GrayScottConfig15& out);

// ------------------------------------------------------------------- boids
struct BoidsConfig15 {
    int count = 96;
    std::uint64_t seed = 1;
    Vec3 boundsMin{-7, 0.5, -3}, boundsMax{7, 7, 3};
    double separationRadius = 0.9, neighbourRadius = 2.6;
    double wSeparation = 1.6, wAlignment = 0.9, wCohesion = 0.55;
    double maxSpeed = 3.2, minSpeed = 1.1;      // m/s
    double maxForce = 6.0;                      // m/s^2 clamp
    Vec3 attractor{0, 3.5, 0};
    double wAttractor = 0.35;
    double orbitRadius = 0.0;                   // attractor orbits centre
    double orbitHz = 0.05;                      // ...in the x-z plane
    Vec3 flow{0, 0, 0};                         // constant wind/current m/s
    double wFlow = 0.0;
    double boundsWeight = 3.0;                  // soft wall steering
    bool operator==(const BoidsConfig15&) const = default;
};
[[nodiscard]] std::vector<Issue> validateBoidsConfig(const BoidsConfig15& cfg);

struct BoidsResult15;
class Boids15 {
public:
    Boids15() = default;
    [[nodiscard]] bool valid() const noexcept { return !pos_.empty(); }
    [[nodiscard]] int count() const noexcept { return int(pos_.size()); }
    [[nodiscard]] std::span<const Vec3> positions() const noexcept { return pos_; }
    [[nodiscard]] std::span<const Vec3> velocities() const noexcept { return vel_; }
    [[nodiscard]] Vec3 centroid() const noexcept;
    [[nodiscard]] double meanSpeed() const noexcept;
    // Polarisation order parameter: 1 = all flying the same way, 0 = chaos.
    [[nodiscard]] double polarization() const noexcept;
    [[nodiscard]] double time() const noexcept { return t_; }
    void step(double dt) noexcept;  // allocation-free, O(n^2)
private:
    friend struct BoidsResult15;
    friend BoidsResult15 cookBoids(const BoidsConfig15&);
    BoidsConfig15 cfg_{};
    std::vector<Vec3> pos_, vel_, acc_;
    double t_ = 0;
};
struct BoidsResult15 {
    bool ok = false;
    std::vector<Issue> issues;
    Boids15 flock;
};
[[nodiscard]] BoidsResult15 cookBoids(const BoidsConfig15& cfg);
// Every fixture aims (fx13 convention) at its nearest boid; dimmer falls
// off with distance (full within falloffNearM, dark at falloffFarM).
struct BoidAimConfig15 {
    BoidsConfig15 flock;
    double falloffNearM = 3.0, falloffFarM = 16.0;
    bool operator==(const BoidAimConfig15&) const = default;
};
[[nodiscard]] BakeResult15 renderBoidAimBake(const Layout13& layout, int frames,
                                             double fps,
                                             const BoidAimConfig15& cfg);
[[nodiscard]] std::vector<std::pair<std::string, BoidsConfig15>>
factoryBoidsPresets();
[[nodiscard]] bool boidsPresetByName(std::string_view name, BoidsConfig15& out);

// ------------------------------------------------------------------ kalman
struct KalmanConfig15 {
    double processNoise = 1.2;      // accel spectral density (m/s^2)^2-ish
    double measurementNoise = 0.04; // per-axis variance, m^2 (0.2 m sigma)
    double initialVariance = 4.0;   // per-axis position variance at init
    bool operator==(const KalmanConfig15&) const = default;
};
[[nodiscard]] std::vector<Issue> validateKalmanConfig(const KalmanConfig15& cfg);
// Constant-velocity Kalman tracker, independent 2-state filter per axis
// (isotropic noise). predict() then update(); a NaN measurement axis is
// a dropout for that axis only. Allocation-free after construction.
class KalmanTracker15 {
public:
    explicit KalmanTracker15(const KalmanConfig15& cfg = {});
    void init(Vec3 pos, Vec3 vel = {}) noexcept;
    [[nodiscard]] bool initialized() const noexcept { return init_; }
    void predict(double dt) noexcept;
    // Returns innovation norm (m) over measured axes; NaN if uninitialised
    // or every axis dropped out.
    double update(Vec3 measurement) noexcept;
    [[nodiscard]] Vec3 position() const noexcept;
    [[nodiscard]] Vec3 velocity() const noexcept;
    [[nodiscard]] double positionVariance() const noexcept;  // mean per axis
    // Extrapolated position `aheadSec` into the future (latency lead).
    [[nodiscard]] Vec3 predictAhead(double aheadSec) const noexcept;
private:
    struct Axis { double x = 0, v = 0, p00 = 1, p01 = 0, p11 = 1; };
    KalmanConfig15 cfg_;
    std::array<Axis, 3> a_{};
    bool init_ = false;
};
// Offline Rauch-Tung-Striebel smoothing of a recorded track: observations
// at uniform dt, NaN = dropout. Output is the smoothed position per step
// (empty on invalid input). Smoothed error <= filtered error on average.
[[nodiscard]] std::vector<Vec3> smoothTrack(std::span<const Vec3> observations,
                                            double dt,
                                            const KalmanConfig15& cfg = {});

struct FollowConfig15 {
    KalmanConfig15 kalman;
    double leadSec = 0.12;          // aim this far into the future
    double referenceDistance = 8.0; // inverse-square dimmer reference
    bool operator==(const FollowConfig15&) const = default;
};
struct FollowResult15 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;          // Dimmer/Pan/Tilt per fixture
    std::vector<Vec3> track;        // filtered position per frame
    std::vector<double> innovations;// per frame (NaN on dropout frames)
    int dropouts = 0;
};
// Predictive follow-spot bake: observations are frame-major target
// positions (size == frames; NaN component = dropout). Fixtures aim at
// the Kalman prediction leadSec ahead, dimmer inverse-square compensated.
[[nodiscard]] FollowResult15 renderFollowBake(const Layout13& layout, int frames,
                                              double fps,
                                              std::span<const Vec3> observations,
                                              const FollowConfig15& cfg = {});

// --------------------------------------------------------------- sequencing
struct LookState15 {
    std::string name;
    double energy = 0.5;     // 0..1 perceived energy of the look
    double intensity = 1.0;  // 0..1 dimmer scale when applied
    double movement = 0.5;   // 0..1 feature for transition smoothness
    double colour = 0.5;     // 0..1 feature (warm..cool, arbitrary axis)
    bool operator==(const LookState15&) const = default;
};
struct SequenceConfig15 {
    double energyWeight = 4.0;    // cost per (energy error)^2 per bar
    double switchPenalty = 0.35;  // flat cost of changing look
    double featureWeight = 0.8;   // cost per unit feature distance on switch
    int maxRepeats = 0;           // max consecutive bars of one look; 0 = inf
    bool operator==(const SequenceConfig15&) const = default;
};
struct SequenceResult15 {
    bool ok = false;
    std::vector<Issue> issues;
    std::vector<int> sequence;    // look index per bar
    double totalCost = 0;
    double meanEnergyError = 0;   // mean |look.energy - target|
    int switches = 0;
};
// Exact minimum-cost look sequence (Viterbi DP over look x run-length).
// Proven optimal against brute force in tests.
[[nodiscard]] SequenceResult15 planSequence(std::span<const LookState15> looks,
                                            std::span<const double> targetEnergy,
                                            const SequenceConfig15& cfg = {});
enum class ArcKind15 { Build, PeakDrop, Wave, Plateau, Finale };
[[nodiscard]] std::string_view arcKindName(ArcKind15 k) noexcept;
[[nodiscard]] bool arcKindFromName(std::string_view name, ArcKind15& out) noexcept;
// Target energy arc over `bars`, values in [floor01, peak01].
[[nodiscard]] std::vector<double> makeEnergyArc(ArcKind15 kind, int bars,
                                                double floor01 = 0.15,
                                                double peak01 = 1.0);
// Scale a bake's Dimmer by the planned look intensity per bar, crossfading
// over crossfadeFrames at bar boundaries. NaN preserved; other attrs kept.
[[nodiscard]] fx9::BakedShow9 applySequenceIntensity(
    const fx9::BakedShow9& baked, std::span<const LookState15> looks,
    std::span<const int> sequence, int framesPerBar, int crossfadeFrames = 15);

// ---------------------------------------------------------------- evolution
struct GaConfig15 {
    int population = 48;
    int generations = 60;
    std::uint64_t seed = 1;
    double mutationRate = 0.18;    // per gene
    double mutationScale = 0.12;   // fraction of gene range (gaussian-ish)
    double crossoverRate = 0.85;
    int eliteCount = 2;
    int tournamentSize = 3;
    bool operator==(const GaConfig15&) const = default;
};
struct GaResult15 {
    bool ok = false;
    std::vector<Issue> issues;
    std::vector<double> bestGenes;
    double bestFitness = 0;
    std::vector<double> history;   // best fitness per generation (monotone)
    long long evaluations = 0;
};
// Maximise `objective` over genes bounded by [lo,hi] pairs. Deterministic
// for a given seed; elitism makes history non-decreasing. Caps:
// population <= 512, generations <= 1000, dimensions <= 64.
[[nodiscard]] GaResult15 evolveGa(
    const GaConfig15& cfg,
    std::span<const std::pair<double, double>> bounds,
    const std::function<double(std::span<const double>)>& objective);

// ---------------------------------------------------------------- occlusion
enum class OccluderKind15 { Sphere, Box };
struct Occluder15 {
    OccluderKind15 kind = OccluderKind15::Sphere;
    Vec3 centre{0, 3, 0};
    Vec3 velocity{};               // m/s; centre(t) = centre + velocity*t
    double radius = 1.0;           // sphere
    Vec3 halfExtents{1, 1, 1};     // box (axis-aligned)
    double opacity = 1.0;          // 0 = clear, 1 = fully blocking
    bool operator==(const Occluder15&) const = default;
};
[[nodiscard]] std::vector<Issue> validateOccluders(std::span<const Occluder15> occ);
// Transmittance 0..1 of the segment origin->target at time t: product
// over occluders of (1 - opacity*coverage). Sphere coverage is soft
// (sqrt profile across the disc); box coverage is exact (slab test).
// An occluder containing the origin or beyond the target does not block.
[[nodiscard]] double segmentTransmittance(Vec3 origin, Vec3 target,
                                          std::span<const Occluder15> occ,
                                          double timeSec = 0) noexcept;
// Multiply a bake's Dimmer by per-fixture transmittance toward a fixed
// target point (moving occluders evaluated at frame time). NaN preserved.
[[nodiscard]] fx9::BakedShow9 applyOcclusion(
    const fx9::BakedShow9& baked, const Layout13& layout, Vec3 target,
    std::span<const Occluder15> occ);

struct Footprint15 {
    bool ok = false;          // beam actually hits the floor plane
    Vec3 centre{};            // pool centre on the plane
    double radiusMinor = 0;   // across-beam radius, m
    double radiusMajor = 0;   // along-beam radius, m (>= minor)
    double angleDeg = 0;      // major-axis heading in x-z plane, deg from +z
    double distance = 0;      // slant distance fixture->pool centre, m
};
// Beam floor-pool ellipse for an oriented fixture (fx14 mount) at given
// normalised pan/tilt and zoom (fx13 zoom mapping), floor at floorY.
[[nodiscard]] Footprint15 beamFootprint(const fx14::OrientedFixture14& fixture,
                                        double pan01, double tilt01,
                                        double zoom01,
                                        double floorY = 0.0) noexcept;

// ---------------------------------------------------------------- text / AI
// Stable line-based interchange; parsers are atomic (output untouched on
// error) and report the first problem in `error` when given.
[[nodiscard]] std::string tempoMapToText(std::span<const TempoPoint15> map);
[[nodiscard]] bool tempoMapFromText(std::string_view text, TempoMap15& out,
                                    std::string* error = nullptr);
[[nodiscard]] std::string caConfigToText(const CaConfig15& cfg);
[[nodiscard]] bool caConfigFromText(std::string_view text, CaConfig15& out,
                                    std::string* error = nullptr);
[[nodiscard]] std::string grayScottConfigToText(const GrayScottConfig15& cfg);
[[nodiscard]] bool grayScottConfigFromText(std::string_view text,
                                           GrayScottConfig15& out,
                                           std::string* error = nullptr);

// Deterministic, offline AI hooks. Suggestions are candidates; applying
// one is the caller's validated, undoable edit.
enum class LivingKind15 { BeatPulse, Cellular, GrayScott, Boids };
[[nodiscard]] std::string_view livingKindName(LivingKind15 k) noexcept;
struct LivingSuggestion15 {
    LivingKind15 kind = LivingKind15::BeatPulse;
    std::string presetName;
    double confidence = 0;    // 0..1, teach-biased
    std::string rationale;
};
[[nodiscard]] LivingSuggestion15 suggestLiving(std::string_view intent,
                                               double energy,
                                               const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explainTempo(std::span<const TempoPoint15> map);
[[nodiscard]] std::string explainCa(const CaConfig15& cfg);
[[nodiscard]] std::string explainGrayScott(const GrayScottConfig15& cfg);
[[nodiscard]] std::string explainBoids(const BoidsConfig15& cfg);
[[nodiscard]] std::string explainSequence(const SequenceResult15& r,
                                          std::span<const LookState15> looks);
[[nodiscard]] std::string explainOcclusion(std::span<const Occluder15> occ);

} // namespace lumen::fx15
