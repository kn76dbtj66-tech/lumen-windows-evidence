#pragma once
// LUMEN fx7 — generative spatial effects (depth 7).
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx2..fx6 evaluate authored steps/waveforms, bitmaps, forms, recipes and
// a node graph. fx7 is the layer those cannot express: effects that EMERGE
// from space, physics and generative rules over the real 3D fixture rig:
//   * Field      — analytic 3D scalar fields (plane/spherical/cylindrical
//                  waves, multi-source interference, vortex, gravity wells,
//                  gradient, 3D checker, fBm value noise, shockwave rings)
//                  sampled at each fixture's stage position.
//   * Particles  — deterministic particle emitter (gravity, drag, cone
//                  spread, bounce box, life fade) splatted onto fixtures
//                  through a distance kernel; velocity drives pan/tilt.
//   * Cellular   — Life-family + Brian's Brain + Wolfram 1D automata on a
//                  grid mapped from fixture row/col (or stage XY / index).
//   * Reaction   — Gray-Scott reaction-diffusion (feed/kill regimes:
//                  spots, stripes, mitosis...) sampled per fixture.
//   * Flock      — boids (cohesion/alignment/separation, attractor, bounds)
//                  splatted like particles; heading drives pan/tilt.
//   * Pendulum   — pendulum-wave oscillator bank (per-fixture frequency
//                  spread, damping, shaped output, pan/tilt swing).
//   * Euclidean  — Euclidean-rhythm gates (Bjorklund) with per-fixture
//                  rotation offsets, accents and decay envelopes.
//   * Markov     — per-fixture Markov chains over value/colour states with
//                  temperature-sharpened transition matrix and glide.
//   * Spectrum   — audio-band mapping (caller-fed 16 bands) by stage X or
//                  index, with smoothing, peak-hold decay and mirroring.
// Generators stack in a Scene7 (opacity, fx3 blend modes, solo, masks,
// output mapping to dimmer/colour/pan/tilt), cook once against the rig
// geometry, then evaluate allocation-free. Deterministic: same seed +
// same input sequence = same frames, on every platform (own RNG/noise).
//
// Performance contract: CookedScene7::evaluate() performs ZERO heap
// allocations. Budget: 1000 fixtures x 8 attributes x 4 generators
// (field + 128 particles + cellular + euclidean) < 5 ms/frame
// (kPerfBudgetMs1000, benchmarked in tests/fx7).
#include "lumen/fx2/phaser.hpp"
#include "lumen/fx3/fx3.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx7 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
using fx3::BlendMode;
using fx3::Rgba;

inline constexpr double kPerfBudgetMs1000 = 5.0; // 1000 fx x 8 attrs x 4 gens
inline constexpr std::size_t kBandCount = 16;
inline constexpr int kMaxParticles = 4096;
inline constexpr int kMaxGridCells = 65536;

// ------------------------------------------------------------------ geometry
struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3 operator+(Vec3 o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double s) const noexcept { return {x * s, y * s, z * s}; }
    bool operator==(const Vec3&) const = default;
};
[[nodiscard]] double dot(Vec3 a, Vec3 b) noexcept;
[[nodiscard]] Vec3 cross(Vec3 a, Vec3 b) noexcept;
[[nodiscard]] double length(Vec3 a) noexcept;
[[nodiscard]] double distance(Vec3 a, Vec3 b) noexcept;
[[nodiscard]] Vec3 normalize(Vec3 a) noexcept; // zero -> {1,0,0}

// One fixture of the rig, in stage metres (x right, y upstage, z height).
struct FixtureGeom {
    int id = 0;
    Vec3 pos{};
    int row = 0, col = 0; // pixel-grid address when known (else 0)
    int group = 0;
    bool operator==(const FixtureGeom&) const = default;
};
struct RigBounds {
    Vec3 min{}, max{}, centre{}, size{};
    double diagonal = 0;
    static RigBounds compute(std::span<const FixtureGeom> rig) noexcept;
};

// ------------------------------------------------------------- pure helpers
// Deterministic RNG (xorshift64*) — same sequence on every platform.
struct Rng {
    std::uint64_t state = 0x9E3779B97F4A7C15ull;
    explicit Rng(std::uint64_t seed = 1) noexcept { reseed(seed); }
    void reseed(std::uint64_t seed) noexcept;
    [[nodiscard]] std::uint64_t next() noexcept;
    [[nodiscard]] double uniform() noexcept;              // [0,1)
    [[nodiscard]] double range(double lo, double hi) noexcept;
    [[nodiscard]] int below(int n) noexcept;              // [0,n), n<=0 -> 0
};
// Smooth value noise in 3D (hash lattice, trilinear, smoothstep) + fBm.
[[nodiscard]] double valueNoise3(Vec3 p, std::uint64_t seed = 1) noexcept; // 0..1
[[nodiscard]] double fbm3(Vec3 p, int octaves, double lacunarity = 2.0,
                          double gain = 0.5, std::uint64_t seed = 1) noexcept; // 0..1
// Distance kernel for particle/boid splatting: 1 at 0, 0 at/after radius.
enum class Kernel { Linear, Smooth, Gaussian, InverseSquare };
[[nodiscard]] double kernelValue(Kernel k, double dist, double radius) noexcept;
// Bjorklund Euclidean rhythm: `pulses` hits spread over `steps`, rotated.
[[nodiscard]] std::vector<bool> euclideanPattern(int steps, int pulses, int rotation = 0);
// One Wolfram elementary-CA step (rule 0..255), wrap or dead edges.
[[nodiscard]] std::vector<std::uint8_t> wolframStep(std::span<const std::uint8_t> row,
                                                    int rule, bool wrap = true);
// Life-family rules as birth/survival neighbour-count masks (bit n = count n).
enum class LifeRule { Life, HighLife, DayNight, Seeds, Maze, Coral, BrianBrain };
[[nodiscard]] std::pair<unsigned, unsigned> lifeMasks(LifeRule r) noexcept; // {birth,survival}
// One Life-family step on a w*h grid (BrianBrain uses states 0/1/2).
void lifeStep(std::span<const std::uint8_t> in, std::span<std::uint8_t> out,
              int w, int h, LifeRule rule, bool wrap = true) noexcept;
// Gray-Scott reaction-diffusion step (u,v in [0,1] grids, 9-point laplacian).
void grayScottStep(std::span<const double> uIn, std::span<const double> vIn,
                   std::span<double> uOut, std::span<double> vOut, int w, int h,
                   double feed, double kill, double dU = 0.16, double dV = 0.08,
                   double dt = 1.0) noexcept;
// Named Gray-Scott regimes (feed,kill): spots/stripes/mitosis/coral/waves.
[[nodiscard]] bool grayScottPreset(std::string_view name, double& feed, double& kill) noexcept;
// Markov row: normalise + temperature sharpen (T<1 sharper, T>1 flatter).
[[nodiscard]] std::vector<double> markovRow(std::span<const double> weights, double temperature);
// Colour ramp (palette-by-value mapping).
struct RampStop { double pos = 0; Rgba color{}; bool operator==(const RampStop&) const = default; };
[[nodiscard]] Rgba sampleRamp(std::span<const RampStop> stops, double t) noexcept;
[[nodiscard]] std::vector<RampStop> rampPreset(std::string_view name); // ember/ice/aurora/mono/rainbow

// ---------------------------------------------------------------- generators
enum class GenKind { Field, Particles, Cellular, Reaction, Flock, Pendulum,
                     Euclidean, Markov, Spectrum };
[[nodiscard]] std::string_view genKindName(GenKind k) noexcept;
[[nodiscard]] bool genKindFromName(std::string_view name, GenKind& out) noexcept;

enum class FieldKind { PlaneWave, Spherical, Cylindrical, Interference, Vortex,
                       GravityWell, Gradient, Checker3D, Noise, Shockwave };
[[nodiscard]] std::string_view fieldKindName(FieldKind k) noexcept;
[[nodiscard]] bool fieldKindFromName(std::string_view name, FieldKind& out) noexcept;

enum class ColorMode { None, Fixed, Ramp, HueCycle, StateColor };
enum class PanTiltMode { None, Swing, Velocity, Orbit, FieldGradient };
enum class MaskMode { All, Odd, Even, EveryN, Range, Group, ExplicitIds };
enum class GridMap { RowCol, StageXY, Index };

struct ParamSpec {
    std::string name;
    double def = 0, min = 0, max = 1;
    std::string description;
};
// Parameter registry per kind (defaults/ranges drive validation, UI, AI,
// morphing, variation). Common params exist on every kind: rate (cycles or
// steps per second), phase, size (output swing), sharpness.
[[nodiscard]] std::span<const ParamSpec> paramSpecs(GenKind k) noexcept;
[[nodiscard]] const ParamSpec* findParamSpec(GenKind k, std::string_view name) noexcept;

struct OutputMap {
    AttributeId dimmerAttr = attr::Dimmer;
    bool driveDimmer = true;
    ColorMode color = ColorMode::Ramp;
    bool colorScaleByValue = true;   // colour channels *= value
    bool driveWhite = false;         // white = min(r,g,b) extraction
    PanTiltMode panTilt = PanTiltMode::None;
    double panCentre = 0.5, tiltCentre = 0.5, panSize = 0.25, tiltSize = 0.25;
    double low = 0.0, high = 1.0;    // value range mapping
    double gamma = 1.0, threshold = 0.0;
    bool invert = false;
    bool operator==(const OutputMap&) const = default;
};

struct Generator {
    std::string name;
    GenKind kind = GenKind::Field;
    FieldKind field = FieldKind::PlaneWave; // Field only
    LifeRule life = LifeRule::Life;         // Cellular only
    GridMap gridMap = GridMap::RowCol;      // Cellular/Reaction mapping
    Kernel kernel = Kernel::Smooth;         // Particles/Flock splat
    bool enabled = true, solo = false, locked = false;
    double opacity = 1.0;
    BlendMode blend = BlendMode::Replace;
    std::uint64_t seed = 1;
    bool beatSync = false;                  // rate from BPM / beatsPerCycle
    double beatsPerCycle = 4.0;
    std::map<std::string, double> params;   // see paramSpecs(kind)
    Vec3 centre{0, 0, 3};                   // field centre / emitter / attractor
    Vec3 direction{1, 0, 0};                // plane-wave dir / emitter dir / axis
    Rgba colorA{1, 0.4, 0.1, 1}, colorB{0.1, 0.3, 1, 1};
    std::vector<RampStop> ramp;             // empty -> colorA..colorB gradient
    std::vector<Vec3> sources;              // Interference/GravityWell emitters
    MaskMode mask = MaskMode::All;
    int maskEveryN = 2, maskOffset = 0, maskBegin = 0, maskEnd = -1, maskGroup = 0;
    std::vector<int> explicitIds;
    // Markov payload: states x states row-major weights, per-state values/colours.
    std::vector<double> matrix;
    std::vector<double> stateValues;
    std::vector<Rgba> stateColors;
    OutputMap map;

    [[nodiscard]] double param(std::string_view name, double fallback = 0.0) const noexcept;
    void setParam(std::string name, double v);
    void applyDefaults();                   // fill missing params from registry
    [[nodiscard]] std::vector<Issue> validate() const;
    bool operator==(const Generator& o) const;
};
// Generator with registry defaults and kind-sensible payload (ramp, sources,
// markov matrix, euclidean steps...).
[[nodiscard]] Generator makeGenerator(GenKind kind, std::string name = "");

// Analytic field value at a stage point. `phase` in cycles. Pure: the same
// function the cooked Field generator samples per fixture (editor probes).
[[nodiscard]] double fieldValue(const Generator& g, Vec3 p, double phase) noexcept;

// --------------------------------------------------------------------- scene
class Scene7 {
public:
    std::string name = "Scene";
    std::string category;
    std::vector<std::string> tags;
    double masterOpacity = 1.0;
    bool blackout = false;

    int add(Generator g);                   // returns index
    bool remove(std::size_t i);
    int duplicate(std::size_t i);           // -1 if absent/locked source ok
    bool move(std::size_t from, std::size_t to);
    [[nodiscard]] std::span<const Generator> generators() const noexcept { return gens_; }
    [[nodiscard]] Generator* at(std::size_t i) noexcept;
    [[nodiscard]] const Generator* at(std::size_t i) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return gens_.size(); }
    [[nodiscard]] bool empty() const noexcept { return gens_.empty(); }
    [[nodiscard]] std::vector<std::size_t> search(std::string_view query) const;
    std::size_t setEnabledForKind(GenKind kind, bool on); // batch, skips locked
    void clearSolo();
    [[nodiscard]] std::vector<Issue> validate() const;
    bool operator==(const Scene7& o) const;
private:
    std::vector<Generator> gens_;
    friend bool sceneFromText(std::string_view, Scene7&, std::string*);
    friend Scene7 morphScenes(const Scene7& a, const Scene7& b, double t);
    friend Scene7 varyScene(const Scene7& s, std::uint64_t seed, double amount);
};

class SceneHistory7 {
public:
    void push(Scene7 state);
    [[nodiscard]] bool undo(Scene7& current);
    [[nodiscard]] bool redo(Scene7& current);
    [[nodiscard]] bool canUndo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !redo_.empty(); }
    void clear() { undo_.clear(); redo_.clear(); }
    std::size_t capacity = 64;
private:
    std::vector<Scene7> undo_, redo_;
};

// Text interchange (stable, line-based; fromText leaves `out` untouched on
// error). All generator payloads travel in the text.
[[nodiscard]] std::string sceneToText(const Scene7& s);
[[nodiscard]] bool sceneFromText(std::string_view text, Scene7& out, std::string* error = nullptr);

struct SceneDiff7 {
    std::vector<std::size_t> added, removed, changed; // by index+name match
    bool masterChanged = false;
};
[[nodiscard]] SceneDiff7 diffScenes(const Scene7& a, const Scene7& b);
// Interpolate shared generators' params/opacity/colours a->b at t
// (structure from `a`). Snapshot morphing for A/B scenes.
[[nodiscard]] Scene7 morphScenes(const Scene7& a, const Scene7& b, double t);
// Seeded variation: jitter numeric params within registry ranges by
// `amount` (0..1 of range), reseed sims; locked generators untouched.
[[nodiscard]] Scene7 varyScene(const Scene7& s, std::uint64_t seed, double amount = 0.25);

// ---------------------------------------------------------------- cook/eval
struct EvalInput7 {
    double dtSec = 1.0 / 60.0;
    double bpm = 120.0;
    double beatPosition = 0.0;              // beats since transport start
    double energy = 0.5, onset = 0.0;       // 0..1 audio features (caller-fed)
    std::array<double, kBandCount> bands{}; // spectrum bands 0..1 (low..high)
    bool trigger = false;                   // one-shot: shockwave / burst / seed
};

struct CookContext7 {
    std::vector<FixtureGeom> rig;           // rows
    std::vector<AttributeId> attributes;    // columns
    bool strict = false;                    // any error fails the whole cook
};

struct CookResult7;
class CookedScene7 {
public:
    CookedScene7() = default;
    [[nodiscard]] bool valid() const noexcept { return !rig_.empty() || gens_.empty(); }
    [[nodiscard]] std::span<const FixtureGeom> rig() const noexcept { return rig_; }
    [[nodiscard]] std::span<const AttributeId> attributes() const noexcept { return attrs_; }
    [[nodiscard]] std::size_t generatorCount() const noexcept { return gens_.size(); }
    [[nodiscard]] double elapsed() const noexcept { return elapsed_; }
    // Last computed scalar value of generator gi at fixture row fi (probe).
    [[nodiscard]] double valueAt(std::size_t gi, std::size_t fi) const noexcept;
    [[nodiscard]] std::size_t aliveParticles(std::size_t gi) const noexcept;

    void reset() noexcept;                  // sims/phases/envelopes to initial
    // Stateful playback. base/out row-major [rig x attributes].
    // Zero allocations. `out` may alias `base`.
    void evaluate(std::span<const double> base, std::span<double> out,
                  const EvalInput7& in) noexcept;
    // Deterministic preview at a cycle phase: state is snapshotted and
    // restored; sims are re-run from reset in fixed steps up to the phase.
    void evaluateAtPhase(std::span<const double> base, std::span<double> out,
                         double phase, const EvalInput7& in = {}) noexcept;
    // Scrub: reset + fixed-step simulation to `seconds` (editor seek).
    void seek(double seconds, const EvalInput7& in = {}) noexcept;

private:
    friend CookResult7 cook(const Scene7& s, const CookContext7& ctx);
    struct Agent { Vec3 pos{}, vel{}; double life = 0, maxLife = 1, hue = 0; };
    struct CookedGen {
        Generator gen;
        std::vector<char> mask;             // per fixture row
        std::vector<double> value;          // per fixture scalar 0..~1
        std::vector<double> auxPan, auxTilt, auxHue; // per fixture helpers
        std::vector<int> cellOf;            // fixture -> grid cell (or -1)
        double clock = 0;                   // cycles (field/pendulum/euclid)
        double stepAcc = 0;                 // sim step accumulator
        long long lastStep = -1;            // euclidean/markov step index
        Rng rng{1};
        std::vector<Agent> agents;          // particles / boids
        std::vector<std::uint8_t> grid, gridNext;   // cellular
        std::vector<double> rdU, rdV, rdU2, rdV2;   // reaction
        int gridW = 0, gridH = 0;
        std::vector<int> markovState;       // per fixture
        std::vector<double> smoothVal;      // markov glide / spectrum peak
        std::vector<double> envelope;       // euclidean decay per fixture
        bool shockArmed = true;
        double shockT = 1e9;                // seconds since shockwave trigger
    };
    std::vector<FixtureGeom> rig_;
    std::vector<AttributeId> attrs_;
    std::vector<double> normX_, normY_, normZ_; // per fixture 0..1 in bounds
    RigBounds bounds_{};
    std::vector<CookedGen> gens_;
    std::vector<double> scratch_;           // alias-safe base copy
    // Snapshot storage for evaluateAtPhase (preallocated at cook).
    std::vector<CookedGen> snapshot_;
    double snapshotElapsed_ = 0;
    double elapsed_ = 0;
    double master_ = 1.0, lastEnergy_ = 0.5;
    bool blackout_ = false, anySolo_ = false;
    int colOf(AttributeId a) const noexcept;
    void stepGen(CookedGen& cg, const EvalInput7& in) noexcept;
    void render(std::span<double> out) noexcept;
    void resetGen(CookedGen& cg) noexcept;
    static void copyState(CookedGen& dst, const CookedGen& src) noexcept;
};
struct CookResult7 {
    bool ok = false;
    std::vector<Issue> issues;
    CookedScene7 cooked;
};
// Non-strict: invalid generators are skipped with an error issue, the rest
// still cooks. Empty rig is an error either way.
[[nodiscard]] CookResult7 cook(const Scene7& s, const CookContext7& ctx);

// Baking / preview (allocating, editor-side).
[[nodiscard]] std::vector<double> bakeFrames(CookedScene7& cooked,
                                             std::span<const double> base, int samples,
                                             const EvalInput7& in = {});
struct PreviewStats7 { double min = 0, max = 0, mean = 0; };
bool preview(CookedScene7& cooked, std::span<const double> base, int samples,
             std::vector<PreviewStats7>& perAttr, const EvalInput7& in = {});

// ------------------------------------------------------------------ analysis
struct SceneAnalysis7 {
    int generators = 0, enabled = 0;
    std::map<GenKind, int> byKind;
    std::vector<AttributeId> drivenAttributes; // sorted, unique
    double costUnits = 0;                   // relative per-frame cost estimate
    std::vector<std::string> warnings;      // e.g. grid/rig mismatch hints
};
[[nodiscard]] SceneAnalysis7 analyze(const Scene7& s, std::size_t fixtureCount = 0);

// ------------------------------------------------------------------- library
struct SceneEntry7 {
    int id = 0;
    Scene7 scene;
    std::string category;
    std::vector<std::string> tags;
    bool favorite = false;
    double rating = 0.0;                    // 0..5
    int useCount = 0;
};
enum class SceneSort7 { Name, Category, MostUsed, Rating, FavoritesFirst };
class SceneLibrary7 {
public:
    int store(SceneEntry7 entry, bool overwriteSameName = true);
    [[nodiscard]] const SceneEntry7* recall(int id) const noexcept;
    [[nodiscard]] const SceneEntry7* recallByName(std::string_view name) const noexcept;
    bool remove(int id);
    int duplicate(int id);
    bool rename(int id, std::string name);
    bool setFavorite(int id, bool fav);
    bool setRating(int id, double rating);
    void noteUse(int id);
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }
    [[nodiscard]] std::span<const SceneEntry7> all() const noexcept { return entries_; }
    [[nodiscard]] std::vector<const SceneEntry7*> search(std::string_view query) const;
    [[nodiscard]] std::vector<const SceneEntry7*> filter(std::string_view category,
                                                         bool favoritesOnly = false) const;
    [[nodiscard]] std::vector<const SceneEntry7*> sorted(SceneSort7 by) const;
    std::size_t merge(const SceneLibrary7& other, bool overwrite = false);
    [[nodiscard]] std::vector<Issue> validateAll() const;
    [[nodiscard]] std::string exportText() const;
    int importText(std::string_view text, std::string* error = nullptr); // atomic
    static SceneLibrary7 factory();         // original starter scenes
private:
    std::vector<SceneEntry7> entries_;
    int nextId_ = 1;
};

// ------------------------------------------------------------------ AI hooks
// Deterministic, offline. Suggestions are candidates; applying one is the
// caller's validated, undoable edit (SceneHistory7).
struct AiContext7 {
    std::string intent;                     // e.g. "organic particle rain, bass heavy"
    double bpm = 128.0;
    double energy = 0.6;
    std::size_t fixtureCount = 64;
    bool hasPixelGrid = false;
    bool hasAudio = false;
};
struct SceneSuggestion7 {
    Scene7 scene;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] SceneSuggestion7 suggestScene(const AiContext7& ctx,
                                            const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explain(const Scene7& s);
[[nodiscard]] std::string explainGenerator(const Generator& g);

} // namespace lumen::fx7
