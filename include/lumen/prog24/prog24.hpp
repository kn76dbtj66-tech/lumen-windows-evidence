#pragma once
// LUMEN prog24 — console programmer depth layer (depth 24).
//
// Five axes, deepened on top of prog23 (isotonic regression /
// connected components / bilateral filter / phyllotaxis /
// Gray-Scott diffusion), prog22 (Voronoi / cellular automaton /
// k-means / Haar / Halton), prog21 (Bezier / Euclidean rhythm /
// Hilbert / rank equalisation / morphology) and everything
// below (prog20 weights/gate/dither/anchors/harmonics, prog19
// gradients/patterns/power/combine/constraints, prog18
// capability/distribution/smoothing/noise/routing, prog17
// layers/XY/formula/aiming/falloff, prog16 bitmaps/masters/
// looks/watchdog/gangs, prog15 wheel/inhibits/phase/A-B/
// freeze, prog14 16-bit/tracking/cells/provenance, prog13
// offsets/cue parts/aliases/checks/mirrors, prog12 selection/
// shaping/statistics/tags, prog11 home/snapshots/clone/query,
// prog10 functions/merge/recents/timing/profiles, prog9
// clipboard/filters/sheet/links/locks, prog8 chasers/deps/
// fade/generative, prog7 timecode/macros/interlocks/recorder,
// prog6 cue sheet/remap/calibration/audit, prog5 worlds/
// transforms/knockout/morph/history, prog4 pools/groups/grid,
// prog3 encoders/presets/blind/fan, prog2 desk/park/highlight).
// Checked against the prog2..prog23 headers first: none of
// these five exist below (no DFT/spectral filter, distance
// transform, spanning tree, L-system or sandpile anywhere):
//
//  1. Spectral (DFT) filter: the present values in selection
//     order are a 1-D signal; an exact DFT, a low/high/band/
//     notch gain per bin (brick / Gaussian / raised-cosine),
//     and the inverse DFT reshape it by spatial frequency.
//     Prog22 Haar splits by scale in the time domain and
//     prog23 bilateral smooths on the grid; only the DFT can
//     remove exactly one ripple period and keep the rest.
//  2. Distance transform: every grid cell valued by its exact
//     distance to the nearest mask (or non-mask) cell —
//     Euclidean / Manhattan / Chebyshev — with linear /
//     exponential / inverse / step falloff, or a signed field
//     (+ inside the mask, - outside, 0.5 at the boundary).
//     Prog23 components label regions; this is the continuous
//     "how far from the lit block" field around them.
//  3. Minimum spanning tree (Prim): fixtures are nodes at
//     their grid positions, edge cost = spatial distance +
//     valueWeight * |value difference|; valued by tree depth,
//     parent edge cost, subtree size or preorder position, and
//     the selection can be reordered by the preorder walk —
//     the cheapest route that visits every fixture once.
//  4. L-system turtle: Koch / dragon / Sierpinski / plant /
//     Gosper string rewriting drawn by a turtle; fixtures are
//     sampled evenly by arc length along the drawn segments
//     and valued by height / width / heading / arc position.
//     Prog21 Bezier is one authored curve; this is recursive
//     self-similar geometry no step list contains.
//  5. Abelian sandpile: grains dropped at the centre or seeded
//     from the current look topple (4 grains -> one to each
//     neighbour) until stable, sink or wrap boundary; valued
//     by final grains / toppling count / changed cells. The
//     final configuration is order-independent (abelian) —
//     prog22's automaton and prog23's chemistry are not.
//
// Self-contained C++20, no AI, demo/virtual values only:
// nothing here transmits anywhere. Desk edits delegate to
// prog23/prog14, so they stay blind-aware, park-aware,
// lock-aware, profile-aware, shaped, provenance-recorded and
// one undo step where they touch programmer values.
// Resolution delegates to prog23 unchanged (the prog7 safety
// interlocks still run last).
#include "lumen/prog23/prog23.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog24 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog23's report unchanged.
struct EditReport24 {
    std::size_t applied = 0;
    std::size_t skippedParked = 0;
    std::size_t skippedLocked = 0;
    std::size_t skippedDenied = 0;
    std::size_t skippedOther = 0;
    std::size_t removed = 0;
    std::size_t shaped = 0;
    bool blind = false;
    [[nodiscard]] std::size_t skipped() const {
        return skippedParked + skippedLocked + skippedDenied + skippedOther;
    }
};

// ======================================================== spectral (DFT)
enum class SpectralMode { LowPass, HighPass, BandPass, Notch };
std::string spectralModeName(SpectralMode m);
std::optional<SpectralMode> spectralModeFromName(const std::string& name);
enum class SpectralShape { Brick, Gaussian, RaisedCosine };
std::string spectralShapeName(SpectralShape s);
std::optional<SpectralShape> spectralShapeFromName(const std::string& name);

struct SpectralSpec {
    SpectralMode mode = SpectralMode::LowPass;
    SpectralShape shape = SpectralShape::RaisedCosine;
    double cutoff = 0.125;     // cycles/sample, 0..0.5 (band centre)
    double bandwidth = 0.125;  // 0..0.5: band width / transition width
    bool keepDc = true;        // force bin-0 gain to 1 (mean preserved)
    double amount = 1.0;       // 0..1 blend from current to filtered
    bool operator==(const SpectralSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Gain at normalised frequency f (clamped 0..0.5), before the
// keepDc override. Brick: hard edge at cutoff (band: |f-c| <=
// bw/2). Gaussian: low exp(-f^2/(2c^2)) (c=0: DC only), band
// exp(-(f-c)^2/(2(bw/2)^2)) (bw=0: only f==c); high = 1-low,
// notch = 1-band. RaisedCosine: low is 1 below c-bw/2, 0 above
// c+bw/2, cosine between; band is 1 within bw/2 of c, cosine
// down to 0 at bw/2+bw; high/notch are the complements.
double spectralGain(double frequency, const SpectralSpec& spec);
// |X[k]| / n for k = 0..floor(n/2); empty input, empty output.
// Non-finite samples read as 0.
std::vector<double> dftMagnitudes(const std::vector<double>& values);

struct SpectralPlan {
    ValueMap values;  // present fixtures, selection order
    std::vector<FixtureId> missing;
    std::vector<double> magnitudesBefore;  // |X[k]|/n, k=0..n/2
    std::vector<double> magnitudesAfter;   // after gains, pre-blend
    double energyBefore = 0.0;  // mean square of the signal
    double energyAfter = 0.0;   // mean square after filtering
    std::size_t dominantBin = 0;  // largest non-DC bin before
    double dominantFrequency = 0.0;  // dominantBin / n
    std::size_t changed = 0;
    double maxDelta = 0.0;
};
// Exact DFT (O(n^2)), per-bin gain at f = min(k, n-k)/n, exact
// inverse, clamp 0..1, blend by amount. Missing fixtures are
// reported and do not break the sequence.
SpectralPlan planSpectral(const std::vector<FixtureId>& fixtures,
                          const std::string& attribute,
                          const ValueMap& current,
                          const SpectralSpec& spec = {});

// ===================================================== distance transform
enum class DistanceMetric { Euclidean, Manhattan, Chebyshev };
std::string distanceMetricName(DistanceMetric m);
std::optional<DistanceMetric> distanceMetricFromName(
    const std::string& name);
enum class DistanceSource { Mask, NonMask, Signed };
std::string distanceSourceName(DistanceSource s);
std::optional<DistanceSource> distanceSourceFromName(
    const std::string& name);
enum class DistanceFalloff { Linear, Exponential, Inverse, Step };
std::string distanceFalloffName(DistanceFalloff f);
std::optional<DistanceFalloff> distanceFalloffFromName(
    const std::string& name);

struct DistanceSpec {
    int columns = 4;           // selection grid width, >= 1
    double threshold = 0.5;    // mask: value >= threshold
    bool invertMask = false;   // mask: value < threshold instead
    DistanceMetric metric = DistanceMetric::Euclidean;
    DistanceSource source = DistanceSource::Mask;
    DistanceFalloff falloff = DistanceFalloff::Linear;
    double radius = 0.0;  // falloff scale in cells; 0 = auto (max dist)
    double lo = 0.0;
    double hi = 1.0;
    double amount = 1.0;  // 0..1 blend from current to field
    bool operator==(const DistanceSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct DistancePlan {
    ValueMap values;  // every present fixture
    std::vector<FixtureId> missing;
    // Raw distance per present fixture: Mask/NonMask >= 0 (0 on a
    // source cell); Signed is +(dist to non-mask - 0.5) inside the
    // mask and -(dist to mask - 0.5) outside, so the boundary
    // sits between -0.5 and +0.5. An empty source set saturates
    // at the grid diagonal hypot(rows, cols).
    std::map<FixtureId, double> distances;
    std::size_t maskCount = 0;
    double maxDistance = 0.0;   // largest |distance|
    double meanDistance = 0.0;  // mean of the raw distances
    double radiusUsed = 0.0;
};
// Fixture i sits at (i mod columns, i / columns); missing cells
// keep their position but are neither mask nor source. With
// t = d / radiusUsed the falloff g(t) is: Linear max(0,1-t),
// Exponential 10^-t, Inverse 1/(1+9t), Step 1 while d <= radius
// (explicit radius intended; auto radius makes every cell 1).
// Mask/NonMask u = g; Signed u = 0.5 + 0.5*sign(d)*(1-g(|d|/R))
// (Step signed: 1 inside, 0 outside). Value = lo+(hi-lo)*u,
// blended by amount.
DistancePlan planDistance(const std::vector<FixtureId>& fixtures,
                          const std::string& attribute,
                          const ValueMap& current,
                          const DistanceSpec& spec = {});

// ================================================= minimum spanning tree
enum class MstMode { Depth, EdgeCost, SubtreeSize, Preorder };
std::string mstModeName(MstMode m);
std::optional<MstMode> mstModeFromName(const std::string& name);

struct MstSpec {
    int columns = 4;          // selection grid width, >= 1
    double valueWeight = 2.0; // cost += weight*|dv|, 0..16
    int rootIndex = 0;        // root among present fixtures, clamped
    MstMode mode = MstMode::Depth;
    double lo = 0.0;
    double hi = 1.0;
    bool reverse = false;  // u -> 1-u
    bool operator==(const MstSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct MstEdge {
    FixtureId from = 0;  // parent
    FixtureId to = 0;    // child
    double cost = 0.0;
    bool operator==(const MstEdge&) const = default;
};
struct MstPlan {
    ValueMap values;  // every present fixture
    std::vector<FixtureId> missing;
    std::vector<MstEdge> edges;             // n-1, in Prim order
    std::map<FixtureId, FixtureId> parent;  // root absent
    std::map<FixtureId, int> depth;
    std::vector<FixtureId> order;  // preorder walk from the root
    double totalCost = 0.0;
    double maxEdgeCost = 0.0;
    int maxDepth = 0;
};
// Prim over the complete graph of present fixtures (grid
// position from selection index, missing cells keep theirs);
// ties break by (cost, parent index, child index), so the tree
// is deterministic. u by mode: Depth depth/maxDepth, EdgeCost
// parent-edge/maxEdge (root 0), SubtreeSize (subtree-1)/(n-1),
// Preorder position/(n-1); a zero denominator reads u = 0.
// Value = lo + (hi-lo)*u, reversed on request.
MstPlan planMst(const std::vector<FixtureId>& fixtures,
                const std::string& attribute, const ValueMap& current,
                const MstSpec& spec = {});
// The preorder walk alone (empty when nothing is present).
std::vector<FixtureId> mstOrder(const std::vector<FixtureId>& fixtures,
                                const std::string& attribute,
                                const ValueMap& current,
                                const MstSpec& spec = {});

// ======================================================== L-system turtle
enum class LSystemPreset { Koch, Dragon, Sierpinski, Plant, Gosper };
std::string lsystemPresetName(LSystemPreset p);
std::optional<LSystemPreset> lsystemPresetFromName(const std::string& name);
enum class LSystemMode { Height, Width, Heading, Arc };
std::string lsystemModeName(LSystemMode m);
std::optional<LSystemMode> lsystemModeFromName(const std::string& name);

// Rewritten string after `iterations` (clamped to the preset's
// maximum; see lsystemMaxIterations). F/G draw, f moves, +/-
// turn, [/] push/pop; other symbols are rewriting state.
std::string lsystemString(LSystemPreset preset, int iterations);
int lsystemMaxIterations(LSystemPreset preset);
double lsystemDefaultAngle(LSystemPreset preset);  // degrees

struct LSystemSpec {
    LSystemPreset preset = LSystemPreset::Koch;
    int iterations = 3;        // clamped to the preset maximum
    double angleDegrees = 0.0; // 0 = preset default; else (0,180]
    LSystemMode mode = LSystemMode::Height;
    double phaseTurns = 0.0;   // Arc mode only: u fract-shifted
    double lo = 0.0;
    double hi = 1.0;
    bool reverse = false;
    bool operator==(const LSystemSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] double angle() const;  // resolved turn angle
};
struct LSystemPoint {
    double x = 0.0;
    double y = 0.0;
    double headingDegrees = 0.0;  // segment heading at the sample
    bool operator==(const LSystemPoint&) const = default;
};
struct LSystemPlan {
    ValueMap values;  // every fixture, current values ignored
    std::vector<LSystemPoint> points;  // aligned with deduped fixtures
    std::size_t segments = 0;          // drawn unit segments
    std::size_t stringLength = 0;
    int iterationsRun = 0;
    double minX = 0.0, maxX = 0.0, minY = 0.0, maxY = 0.0;
    double totalLength = 0.0;  // == segments (unit steps)
};
// Fixtures sample the drawn segment list evenly by arc length
// (fixture i at u = i/(n-1), n==1 at u = 0.5; branch jumps in
// Plant sample across segments in draw order). u by mode:
// Height/Width normalised in the drawing bounds (flat axis
// reads 0.5), Heading fract(heading/360), Arc the sample u
// itself phase-shifted. Value = lo + (hi-lo)*u, reversed on
// request.
LSystemPlan planLSystem(const std::vector<FixtureId>& fixtures,
                        const std::string& attribute,
                        const LSystemSpec& spec = {});

// ====================================================== abelian sandpile
enum class SandpileSeed { Centre, FromCurrent, Corners };
std::string sandpileSeedName(SandpileSeed s);
std::optional<SandpileSeed> sandpileSeedFromName(const std::string& name);
enum class SandpileBoundary { Sink, Wrap };
std::string sandpileBoundaryName(SandpileBoundary b);
std::optional<SandpileBoundary> sandpileBoundaryFromName(
    const std::string& name);
enum class SandpileField { Grains, Topplings, Changed };
std::string sandpileFieldName(SandpileField f);
std::optional<SandpileField> sandpileFieldFromName(const std::string& name);

struct SandpileSpec {
    int columns = 8;  // selection grid width, >= 1
    SandpileSeed seed = SandpileSeed::Centre;
    int grains = 256;        // Centre/Corners drop, 0..100000
    double scale = 8.0;      // FromCurrent grains = round(v*scale), 0..64
    SandpileBoundary boundary = SandpileBoundary::Sink;
    SandpileField field = SandpileField::Grains;
    double lo = 0.0;
    double hi = 1.0;
    bool operator==(const SandpileSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct SandpilePlan {
    ValueMap values;  // every fixture
    std::vector<FixtureId> missing;  // FromCurrent with no value:
                                     // seeded 0, still valued
    std::map<FixtureId, int> grains;      // final, 0..3 when stable
    std::map<FixtureId, long long> topplings;
    long long totalTopplings = 0;
    long long grainsInitial = 0;
    long long grainsRemaining = 0;
    long long grainsLost = 0;  // left through a sink boundary
    int maxGrains = 0;
    bool stable = true;
};
// A cell with >= 4 grains topples in batches of floor(g/4):
// that many grains to each 4-neighbour. Sink loses grains off
// the grid edge; Wrap wraps (a neighbour wrapping onto the
// cell itself in a 1-wide/tall grid is lost, so it still
// stabilises). Cells past the short last row are inert sinks
// (never output). Centre drops `grains` on the centre cell,
// Corners splits them over the (up to) four corner cells,
// FromCurrent seeds round(value*scale). u by field: Grains
// g/3, Topplings topplings/maxTopplings (0 when none),
// Changed 1 when final != initial grains. The final
// configuration is independent of toppling order.
SandpilePlan planSandpile(const std::vector<FixtureId>& fixtures,
                          const std::string& attribute,
                          const ValueMap& current,
                          const SandpileSpec& spec = {});

// ----------------------------------------------------------------- facade
// Owns the prog23 desk plus the spectral / distance / MST /
// L-system / sandpile specs.
class Prog24Desk {
public:
    prog23::Prog23Desk prog23;
    SpectralSpec spectral;
    DistanceSpec distance;
    MstSpec mst;
    LSystemSpec lsystem;
    SandpileSpec sandpile;

    Prog24Desk() = default;

    EditReport24 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport24 applyValues(const ValueMap& values, bool merge = true);

    [[nodiscard]] SpectralPlan previewSpectral(
        const std::string& attribute) const;
    EditReport24 applySpectralSelection(const std::string& attribute);

    [[nodiscard]] DistancePlan previewDistance(
        const std::string& attribute) const;
    EditReport24 applyDistanceSelection(const std::string& attribute);

    // MST over the selection (stored spec), and reordering the
    // selection itself by the preorder walk.
    [[nodiscard]] MstPlan previewMst(const std::string& attribute) const;
    EditReport24 applyMstSelection(const std::string& attribute);
    bool reorderSelectionMst(const std::string& attribute);

    [[nodiscard]] LSystemPlan previewLSystem(
        const std::string& attribute) const;
    EditReport24 applyLSystemSelection(const std::string& attribute);

    [[nodiscard]] SandpilePlan previewSandpile(
        const std::string& attribute) const;
    EditReport24 applySandpileSelection(const std::string& attribute);

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog23.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog23.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog23.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog23.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    EditReport24 writePlan(const ValueMap& plan,
                           prog14::ProvenanceSource source,
                           const std::string& label, bool merge = true);
    [[nodiscard]] std::vector<FixtureId> selectionIds() const;
    [[nodiscard]] ValueMap activeValues() const;
};

} // namespace lumen::prog24
