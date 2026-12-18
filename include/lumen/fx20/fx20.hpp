#pragma once
// LUMEN fx20 — counterexample-guided synthesis (depth 20).
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx2-fx17 generate/process/synthesise material, fx18 asks how a show
// degrades, fx19 lets the operator STATE what must hold and proves or
// refutes it. fx20 closes the loop: given a parametric program SKETCH
// (layers with continuous "holes" and discrete waveform alternatives),
// example bakes to imitate, and fx19 properties that must hold, it
// SEARCHES for hole values (and waveform choices) that fit the examples
// and satisfy the properties — counterexample-guided (CEGIS): every
// violated property is diagnosed, its critical frames are up-weighted
// and the property penalty is raised, then the search re-runs warm.
// Success is never asserted by the optimiser: the returned bake is
// re-audited with fx19 and `success` requires every property True and
// (when examples exist) RMSE at or below the configured target. When
// the search cannot get there it says so and returns the best effort
// with the remaining violations named — a failed synthesis is a
// report, not a silent pass.
//
// Also here: sketch inference from an example bake (program induction:
// per-attribute candidate-shape regression + refinement, greedy
// residual layers), hole sensitivity / dead-hole detection, a local
// stationarity certificate, Pareto sweeps over the energy regulariser,
// semantics-preserving sketch simplification, text interchange and an
// offline intent -> sketch suggestion (EN + IT).
//
// Conventions: attribute values are normalised and rendered cells are
// clamped to [0,1]; NaN = "not driven" (a cell no layer drives and no
// base drives stays NaN, and example scoring ranges over driven target
// cells only — an undriven candidate cell against a driven target cell
// counts as a full 1.0 error). Waveforms return 0..1; a layer's value
// is offset + amp * wave(phase), phase = cycles * frame/frames +
// spatial * fixture + phase0 (all in cycles, wrapped). Everything is
// deterministic (internal splitmix64, no <random>): same inputs and
// seed give bit-identical results.
#include "lumen/fx19/fx19.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx20 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
namespace fx9 = lumen::fx9;
namespace fx13 = lumen::fx13;
namespace fx19 = lumen::fx19;
using fx13::Layout13;

inline constexpr double kPerfBudgetRenderMs = 50.0;    // 128 fx x 900 fr, 8 layers
inline constexpr double kPerfBudgetSynthMs = 1000.0;   // 32 fx x 300 fr, 4 layers, 2 props, 800 evals
inline constexpr double kPerfBudgetInferMs = 500.0;    // 32 fx x 300 fr, 4 attrs
inline constexpr int kMaxLayers20 = 64;
inline constexpr int kMaxFixtures20 = 8192;
inline constexpr int kMaxFrames20 = 36000;
inline constexpr int kParamsPerLayer20 = 6;  // amp offset cycles phase spatial width

// ------------------------------------------------------------------ sketch
enum class Wave20 { Const, Sine, Triangle, SawUp, SawDown, Square, Pulse, Chase, Noise };
[[nodiscard]] std::string_view waveName(Wave20 w) noexcept;
[[nodiscard]] bool waveFromName(std::string_view name, Wave20& out) noexcept;

enum class Select20 { All, Even, Odd, Mod, Range, FirstHalf, SecondHalf };
[[nodiscard]] std::string_view selectName(Select20 s) noexcept;
[[nodiscard]] bool selectFromName(std::string_view name, Select20& out) noexcept;

enum class Blend20 { Replace, Add, Max, Min, Multiply };
[[nodiscard]] std::string_view blendName(Blend20 b) noexcept;
[[nodiscard]] bool blendFromName(std::string_view name, Blend20& out) noexcept;

// One continuous hole: current value, search bounds, lock.
struct Hole20 {
    double value = 0.0;
    double lo = 0.0;
    double hi = 1.0;
    bool locked = false;
    bool operator==(const Hole20&) const = default;
};
[[nodiscard]] Hole20 hole(double value, double lo, double hi, bool locked = false);

struct Layer20 {
    AttributeId attr = attr::Dimmer;
    Wave20 wave = Wave20::Sine;
    std::vector<Wave20> waveAlternatives;  // discrete choices for synthesis
    Select20 select = Select20::All;
    int modK = 2;      // Select20::Mod: fixture % modK == modR
    int modR = 0;
    int rangeLo = 0;   // Select20::Range: [rangeLo, rangeHi]
    int rangeHi = -1;  // -1 = last fixture
    Blend20 blend = Blend20::Replace;
    Hole20 amp = hole(0.5, -1.5, 1.5);
    Hole20 offset = hole(0.25, -0.5, 1.0);
    Hole20 cycles = hole(1.0, 0.0, 32.0);   // cycles over the whole bake
    Hole20 phase = hole(0.0, 0.0, 1.0);     // cycles
    Hole20 spatial = hole(0.0, -1.0, 1.0);  // cycles per fixture index
    Hole20 width = hole(0.5, 0.02, 0.98);   // Pulse duty / Chase width
    std::uint64_t seed = 20;                // Noise only
    bool operator==(const Layer20&) const = default;
};

struct Sketch20 {
    std::string name = "Sketch";
    int fixtureCount = 8;
    std::vector<AttributeId> attributes{attr::Dimmer};
    int frames = 300;
    double fps = 30.0;
    bool driveBase = false;   // drive every cell with baseValue first
    double baseValue = 0.0;
    std::vector<Layer20> layers;
    bool operator==(const Sketch20&) const = default;
};

[[nodiscard]] std::vector<Issue> validateSketch(const Sketch20& s);
[[nodiscard]] bool layerSelects(const Layer20& l, int fixture, int fixtureCount) noexcept;
// Waveform value in [0,1]. `phaseCycles` is wrapped; Noise ignores phase
// and hashes (seed, frame, fixture) instead.
[[nodiscard]] double waveValue(Wave20 w, double phaseCycles, double width,
                               std::uint64_t seed, int frame, int fixture) noexcept;

// Flat parameter vector: kParamsPerLayer20 per layer, in layer order
// (amp, offset, cycles, phase, spatial, width).
[[nodiscard]] int holeCount(const Sketch20& s) noexcept;
[[nodiscard]] std::vector<double> sketchParams(const Sketch20& s);
[[nodiscard]] std::string paramName(const Sketch20& s, int index);
// Copy of the sketch with hole values replaced (clamped into bounds).
[[nodiscard]] Sketch20 withParams(Sketch20 s, const std::vector<double>& params);
[[nodiscard]] std::vector<double> clampParams(const Sketch20& s,
                                              std::vector<double> params);

struct BakeResult20 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;
};
[[nodiscard]] BakeResult20 renderSketch(const Sketch20& s);
[[nodiscard]] BakeResult20 renderSketch(const Sketch20& s,
                                        const std::vector<double>& params);

// ----------------------------------------------------------------- scoring
struct Example20 {
    fx9::BakedShow9 target;
    double weight = 1.0;
};
struct Score20 {
    bool ok = false;          // comparable shapes
    double rmse = 0.0;        // over driven target cells (frame-weighted)
    double mae = 0.0;
    double maxAbs = 0.0;
    long long cells = 0;      // driven target cells compared
    long long undrivenMisses = 0;  // candidate NaN vs driven target
    std::vector<std::pair<AttributeId, double>> perAttrRmse;  // sorted by attr
    std::vector<double> perFrameRmse;  // NaN where a frame has no driven cells
};
// Frame weights (empty = all 1) scale each frame's squared error; this is
// the channel CEGIS uses to focus the fit on counterexample frames.
[[nodiscard]] Score20 scoreAgainst(const fx9::BakedShow9& candidate,
                                   const fx9::BakedShow9& target,
                                   const std::vector<double>& frameWeights = {});

// --------------------------------------------------------------- synthesis
struct SynthConfig20 {
    int maxEvaluations = 6000;     // objective evaluations, whole synthesis
    int restarts = 3;              // pattern-search starts per round (incl. warm)
    std::uint64_t seed = 20;
    double propertyWeight = 2.0;   // penalty scale per violated property
    double energyWeight = 0.0;     // mean driven dimmer regulariser
    double slewWeight = 0.0;       // mean |frame delta| regulariser
    double sparsityWeight = 0.0;   // mean |amp| regulariser
    double targetRmse = 0.02;      // success threshold when examples exist
    int cegisIterations = 6;       // counterexample-guided rounds
    double counterexampleBoost = 8.0;  // frame-weight multiplier per round
    bool searchDiscrete = true;    // waveform alternatives
    int maxDiscreteCombos = 64;    // enumerate at/below, greedy above
};

struct Objective20 {
    bool ok = false;
    double total = 0.0;
    double exampleRmse = 0.0;      // weighted mean over examples (0 if none)
    double propertyPenalty = 0.0;
    double energy = 0.0;           // mean driven dimmer (0 if no dimmer column)
    double slew = 0.0;             // mean |delta| over driven adjacent cells
    double sparsity = 0.0;         // mean |amp|
    int violations = 0;            // properties False
    int unknowns = 0;              // properties Unknown
    double worstMargin = 0.0;      // min margin over decided properties
};
// The scalar the optimiser minimises. Exposed so callers (and tests) can
// audit exactly what was optimised; property penalty per False property
// is propertyWeight * (0.25 + min(2, -margin)) and per Unknown
// propertyWeight * 0.25, so Unknown is discouraged but never confused
// with a violation.
[[nodiscard]] Objective20 evaluateObjective(
    const Sketch20& s, const std::vector<double>& params,
    const std::vector<Example20>& examples,
    const fx19::PropertySet19& properties, const Layout13& layout,
    const SynthConfig20& cfg,
    const std::vector<double>& frameWeights = {});

struct CegisRound20 {
    int round = 0;
    double exampleRmse = 0.0;
    int violations = 0;
    int unknowns = 0;
    double worstMargin = 0.0;
    std::vector<int> counterexampleFrames;  // diagnosed this round
    int evaluations = 0;                    // cumulative
};
struct SynthResult20 {
    bool ok = false;       // input was valid and the search ran
    bool success = false;  // proven: all properties True, RMSE <= target
    std::vector<Issue> issues;
    Sketch20 sketch;                 // solved sketch (holes + wave choices)
    std::vector<double> params;
    fx9::BakedShow9 baked;           // render of the solved sketch
    Score20 score;                   // vs first example (empty if none)
    Objective20 objective;
    fx19::AuditReport19 audit;       // independent re-check of `baked`
    std::vector<CegisRound20> history;
    std::vector<int> counterexampleFrames;  // union over rounds, sorted
    int evaluations = 0;
    bool budgetExhausted = false;
    std::string message;
};
// Deterministic multi-start Nelder-Mead + coordinate polish over the
// holes (locked holes
// never move), discrete waveform search (enumerated when the combo
// count allows, greedy layer swaps otherwise), wrapped in the CEGIS
// loop described at the top. Examples must match the sketch shape.
[[nodiscard]] SynthResult20 synthesize(const Sketch20& sketch,
                                       const std::vector<Example20>& examples,
                                       const fx19::PropertySet19& properties,
                                       const Layout13& layout,
                                       const SynthConfig20& cfg = {});

// ------------------------------------------------------- sketch inference
struct InferConfig20 {
    int maxLayersPerAttr = 2;
    double stopRmse = 0.01;    // stop adding layers below this per-attr RMSE
    bool refine = true;        // refinement via synthesize() if RMSE > stopRmse
    int refineEvaluations = 1500;
    std::uint64_t seed = 20;
};
struct InferResult20 {
    bool ok = false;
    std::vector<Issue> issues;
    Sketch20 sketch;
    fx9::BakedShow9 baked;
    Score20 score;
    std::vector<std::pair<AttributeId, double>> perAttrRmse;
};
// Program induction from one example bake: per attribute, candidate
// shapes (waveform x cycles x phase x spatial x width grid) are fitted
// by exact linear regression value = offset + amp * wave over driven
// cells; the best becomes a layer, residuals get further Add layers
// while they help, then the whole sketch is refined against the
// example (Nelder-Mead via synthesize). Constant columns become Const layers; all-NaN columns get
// no layer (undriven stays undriven).
[[nodiscard]] InferResult20 inferSketch(const fx9::BakedShow9& target,
                                        const InferConfig20& cfg = {});

// ------------------------------------------------------------- diagnostics
struct HoleSensitivity20 {
    int index = 0;      // flat parameter index
    int layer = 0;
    std::string name;
    double gradient = 0.0;    // d(objective)/d(param), central difference
    double influence = 0.0;   // |gradient| * (hi - lo)
    bool locked = false;
    bool dead = false;        // influence ~ 0: the hole does nothing here
};
// Sorted by influence, descending.
[[nodiscard]] std::vector<HoleSensitivity20> analyzeHoles(
    const Sketch20& s, const std::vector<double>& params,
    const std::vector<Example20>& examples,
    const fx19::PropertySet19& properties, const Layout13& layout,
    const SynthConfig20& cfg = {});

struct Stationarity20 {
    bool ok = false;
    bool stationary = false;   // no single-hole step improves the objective
    double objective = 0.0;
    double bestImprovement = 0.0;  // largest single-step gain found (<=0 if none)
    int worstHole = -1;            // hole with that gain, -1 when stationary
};
// Local-optimality certificate: tries +/- epsFraction of each unlocked
// hole's range; stationary means pattern search at that resolution
// cannot improve. (A certificate of local, not global, optimality.)
[[nodiscard]] Stationarity20 verifyLocalOptimum(
    const Sketch20& s, const std::vector<double>& params,
    const std::vector<Example20>& examples,
    const fx19::PropertySet19& properties, const Layout13& layout,
    const SynthConfig20& cfg = {}, double epsFraction = 0.01);

// ------------------------------------------------------------------ Pareto
struct ParetoPoint20 {
    double lambda = 0.0;       // energyWeight used
    Sketch20 sketch;
    double exampleRmse = 0.0;
    double energy = 0.0;
    int violations = 0;
    bool dominated = false;    // another point is <= everywhere, < somewhere
    bool success = false;
};
// Sweep the energy regulariser (warm-started along the sweep) and mark
// the nondominated frontier over (RMSE, energy, violations).
[[nodiscard]] std::vector<ParetoPoint20> paretoSweep(
    const Sketch20& sketch, const std::vector<Example20>& examples,
    const fx19::PropertySet19& properties, const Layout13& layout,
    const SynthConfig20& cfg, const std::vector<double>& lambdas);

// ------------------------------------------------------------ simplification
struct SimplifyResult20 {
    Sketch20 sketch;
    int removedLayers = 0;   // identity layers pruned
    int mergedLayers = 0;    // duplicate Add layers folded together
    std::vector<std::string> notes;
};
// Semantics-preserving: prunes identity layers (Add of 0, Multiply by
// 1), merges Add layers with identical shape/selection, wraps phase
// and spatial into [0,1). Rendered output is unchanged (tested).
[[nodiscard]] SimplifyResult20 simplifySketch(const Sketch20& s);

// ---------------------------------------------------------------- text / AI
// Line interchange, atomic parse (output untouched on error), exact
// round trip. Example:
//   sketch20 name="Chase" fixtures=8 frames=300 fps=30 base=nan
//   attrs dimmer,pan
//   layer dimmer sine all replace amp=0.5[-1.5,1.5] offset=0.25[-0.5,1]
//         cycles=2[0,32] phase=0[0,1] spatial=0.125[-1,1] width=0.5[0.02,0.98]
//         seed=20 alts=triangle,pulse mod=2,0 range=0,-1
// A trailing '!' after a hole bracket marks it locked.
[[nodiscard]] std::string sketchToText(const Sketch20& s);
[[nodiscard]] bool sketchFromText(std::string_view text, Sketch20& out,
                                  std::vector<Issue>* issues = nullptr);

struct SketchSuggestion20 {
    Sketch20 sketch;         // candidate; preview before applying
    double confidence = 0.0; // 0..1, teach-biased
    std::string rationale;
};
// Offline deterministic intent mapping (EN + IT keywords). Candidate
// only — applying it stays a validated, undoable caller act.
[[nodiscard]] SketchSuggestion20 suggestSketch(
    std::string_view intent, int fixtureCount,
    const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explainSynthesis(const SynthResult20& r);
[[nodiscard]] std::string explainInference(const InferResult20& r);
[[nodiscard]] std::string explainPareto(const std::vector<ParetoPoint20>& pts);

}  // namespace lumen::fx20
