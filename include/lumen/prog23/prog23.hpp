#pragma once
// LUMEN prog23 — console programmer depth layer (depth 23).
//
// Five axes, deepened on top of prog22 (Voronoi seed fields /
// cellular automaton / k-means clustering / Haar wavelet /
// Halton sequence), prog21 (Bezier curves / Euclidean rhythm /
// Hilbert ordering / rank equalisation / grid morphology) and
// everything below it (prog20 weights / gate / dither / anchors /
// harmonics, prog19 gradients / patterns / power / combine /
// constraints, prog18 capability / distribution / smoothing /
// noise / routing, prog17 layers / XY / formula / aiming /
// falloff, prog16 bitmaps / masters / looks / watchdog / gangs,
// prog15 wheel / inhibits / phase / A-B / freeze, prog14 16-bit
// / tracking / cells / provenance, prog13 offsets / cue parts /
// aliases / checks / mirrors, prog12 selection / shaping /
// statistics / tags, prog11 home / snapshots / clone / query,
// prog10 functions / merge / recents / timing / profiles, prog9
// clipboard / filters / sheet / links / locks, prog8 chasers /
// deps / fade / generative, prog7 timecode / macros /
// interlocks / recorder, prog6 cue sheet / remap / calibration
// / audit, prog5 worlds / transforms / knockout / morph /
// history, prog4 pools / groups / grid, prog3 encoders /
// presets / blind / fan, prog2 desk / park / highlight).
// Checked against the prog2..prog22 headers first: none of
// these five exist below (no isotonic/PAVA, connected
// components, bilateral filter, phyllotaxis or Gray-Scott
// anywhere in the stack):
//
//  1. Isotonic regression (pool-adjacent-violators): the
//     least-squares monotone fit of the present values in
//     selection order, increasing or decreasing, optionally
//     weighted and with a minimum step between neighbours.
//     Prog21 rank equalisation respaces values by rank and
//     prog19 gradients author a ramp; PAVA finds the closest
//     monotone look to the one already programmed, pooling
//     violators into flat blocks (reported explicitly).
//  2. Connected components: threshold the selection grid into
//     a mask and label its 4-/8-connected regions, then value
//     fixtures by component label, size or mean, keep only the
//     largest region, or delete regions below a size. Prog21
//     morphology erodes/dilates locally; components reason
//     about whole regions (a stray lit cluster vs the main
//     block) in one exact labelling.
//  3. Bilateral filter: edge-preserving smoothing over the
//     selection grid — neighbours are weighted by both spatial
//     distance and value difference, so a flat area is cleaned
//     while a hard edge between two looks survives. Prog18
//     smoothing and prog21 morphology blur or min/max across
//     edges; the range kernel refuses to.
//  4. Phyllotaxis: golden-angle (137.507764... deg) spiral
//     placement, valued by radius / angle / spiral index /
//     ring, with the exact point geometry, a minimum-spacing
//     report and an angle-order selection reorder. Prog21
//     Hilbert and prog22 Halton fill space by curve/sequence;
//     phyllotaxis is the sunflower packing — every prefix is
//     evenly spread with no rows or spokes.
//  5. Gray-Scott reaction-diffusion: two virtual chemicals
//     (U/V) simulated over the selection grid with the classic
//     feed/kill presets (mitosis / coral / spots / maze /
//     waves), seeded from the centre, a ring or the current
//     look, wrap or clamped edges. Prog22's automaton is
//     discrete rule-table evolution; this is continuous
//     diffusion + reaction, growing organic patterns no
//     authored step list contains.
//
// Self-contained C++20, no AI, demo/virtual values only:
// nothing here transmits anywhere. Desk edits delegate to
// prog22/prog14, so they stay blind-aware, park-aware,
// lock-aware, profile-aware, shaped, provenance-recorded and
// one undo step where they touch programmer values.
// Resolution delegates to prog22 unchanged (the prog7 safety
// interlocks still run last).
#include "lumen/prog22/prog22.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog23 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog22's report unchanged.
struct EditReport23 {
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

// ====================================================== isotonic regression
enum class IsoDirection { Increasing, Decreasing };
std::string isoDirectionName(IsoDirection d);
std::optional<IsoDirection> isoDirectionFromName(const std::string& name);

// Least-squares monotone fit by pool-adjacent-violators.
// weights: same length as values, positive (others read as 1);
// empty means all ones. minStep >= 0 additionally enforces
// fit[i+1] >= fit[i] + minStep (increasing; mirrored for
// decreasing) via the y - i*minStep transform; the result is
// NOT clamped, so a large minStep may leave 0..1 (planIsotonic
// clamps). Non-finite inputs read as 0.
std::vector<double> isotonicFit(const std::vector<double>& values,
                                const std::vector<double>& weights = {},
                                IsoDirection direction =
                                    IsoDirection::Increasing,
                                double minStep = 0.0);

struct IsoSpec {
    IsoDirection direction = IsoDirection::Increasing;
    double minStep = 0.0;  // 0..0.25 minimum neighbour step
    double amount = 1.0;   // 0..1 blend from current to fit
    bool operator==(const IsoSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// One pooled flat run of the fit, indices into the present
// fixtures in selection order (inclusive).
struct IsoBlock {
    std::size_t start = 0;
    std::size_t end = 0;
    double value = 0.0;  // fitted (pre-blend, clamped) block level
    std::size_t count() const { return end - start + 1; }
    bool operator==(const IsoBlock&) const = default;
};
struct IsoPlan {
    ValueMap values;
    std::vector<FixtureId> missing;
    std::vector<IsoBlock> blocks;
    std::size_t violations = 0;  // adjacent present pairs breaking
                                 // monotonicity before the fit
    double residualSse = 0.0;    // sum (fit - current)^2, pre-blend
    std::size_t changed = 0;     // |out - in| > 1e-12
    double maxDelta = 0.0;
};
// Present fixtures only, in selection order; missing fixtures
// are reported and do not break the sequence.
IsoPlan planIsotonic(const std::vector<FixtureId>& fixtures,
                     const std::string& attribute, const ValueMap& current,
                     const IsoSpec& spec = {});

// ===================================================== connected components
enum class Connectivity { Four, Eight };
std::string connectivityName(Connectivity c);
std::optional<Connectivity> connectivityFromName(const std::string& name);
enum class ComponentMode {
    LabelLevel,   // mask: lo..hi by label order; non-mask: lo
    SizeLevel,    // mask: lo..hi by size/maxSize; non-mask: lo
    MeanLevel,    // mask: component mean; non-mask: unchanged
    KeepLargest,  // largest component unchanged; rest: lo
    RemoveSmall,  // components < minSize: lo; rest unchanged
};
std::string componentModeName(ComponentMode m);
std::optional<ComponentMode> componentModeFromName(const std::string& name);

struct ComponentSpec {
    int columns = 4;              // selection grid width, >= 1
    double threshold = 0.5;       // mask: value >= threshold
    bool invertMask = false;      // mask: value < threshold instead
    Connectivity connectivity = Connectivity::Four;
    ComponentMode mode = ComponentMode::LabelLevel;
    int minSize = 2;              // RemoveSmall cutoff, >= 1
    double lo = 0.0;
    double hi = 1.0;
    double amount = 1.0;          // 0..1 blend toward the target
    bool operator==(const ComponentSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct ComponentInfo {
    int label = 0;  // 0-based, in first-cell scan order
    std::vector<FixtureId> fixtures;  // scan order
    double mean = 0.0;
    double minValue = 0.0;
    double maxValue = 0.0;
    int minRow = 0, maxRow = 0, minCol = 0, maxCol = 0;
    [[nodiscard]] std::size_t size() const { return fixtures.size(); }
};
struct ComponentPlan {
    ValueMap values;  // every present fixture
    std::vector<FixtureId> missing;
    std::vector<ComponentInfo> components;
    std::map<FixtureId, int> labelOf;  // mask fixtures only
    std::size_t maskCount = 0;
    std::size_t largestSize = 0;
};
// Fixture i sits at (i mod columns, i / columns); missing cells
// and cells past the short last row are absent: never in the
// mask and never bridging two regions. KeepLargest ties go to
// the earliest-scanned component.
ComponentPlan planComponents(const std::vector<FixtureId>& fixtures,
                             const std::string& attribute,
                             const ValueMap& current,
                             const ComponentSpec& spec = {});

// ======================================================== bilateral filter
struct BilateralSpec {
    int columns = 4;          // selection grid width, >= 1
    int radius = 1;           // window radius, 0..8 (0 = identity)
    double sigmaSpace = 1.0;  // spatial falloff, 0.01..16 cells
    double sigmaRange = 0.15; // value-difference falloff, 0.001..2
    int iterations = 1;       // 1..16, output feeds the next pass
    double amount = 1.0;      // 0..1 blend from original to result
    bool operator==(const BilateralSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct BilateralPlan {
    ValueMap values;
    std::vector<FixtureId> missing;
    std::size_t changed = 0;
    double maxDelta = 0.0;
    double meanBefore = 0.0;
    double meanAfter = 0.0;
    // Mean |difference| over present 4-neighbour pairs, before /
    // after (pre-blend): the edge-energy the filter removed.
    double gradientBefore = 0.0;
    double gradientAfter = 0.0;
};
// Weight of a present neighbour at offset (dx,dy) with value
// difference dv: exp(-(dx^2+dy^2)/(2 sigmaSpace^2)) *
// exp(-dv^2/(2 sigmaRange^2)). Missing cells are absent from
// every window. A huge sigmaRange degenerates to plain Gaussian
// smoothing; a tiny one freezes every value (self weight 1).
BilateralPlan planBilateral(const std::vector<FixtureId>& fixtures,
                            const std::string& attribute,
                            const ValueMap& current,
                            const BilateralSpec& spec = {});

// ============================================================ phyllotaxis
// 360 / phi^2, the golden angle in degrees.
double goldenAngleDegrees();
struct PhylloPoint {
    double x = 0.0;        // r * cos(theta), r = sqrt(index)
    double y = 0.0;        // r * sin(theta)
    double radius = 0.0;   // sqrt(index)
    double angleDegrees = 0.0;  // index * divergence, unwrapped
    bool operator==(const PhylloPoint&) const = default;
};
// Point for a 0-based spiral index; index 0 is the centre.
// A non-finite or out-of-(0,360) divergence reads as golden.
PhylloPoint phyllotaxisPoint(std::size_t index,
                             double divergenceDegrees = 0.0);

enum class PhylloMode { Radius, Angle, SpiralIndex, Ring };
std::string phylloModeName(PhylloMode m);
std::optional<PhylloMode> phylloModeFromName(const std::string& name);

struct PhylloSpec {
    PhylloMode mode = PhylloMode::Radius;
    double divergenceDegrees = 0.0;  // 0 = golden angle; else (0,360)
    double phaseTurns = 0.0;         // added turn fraction, wraps
    double lo = 0.0;
    double hi = 1.0;
    bool reverse = false;  // u -> 1-u after the phase wrap
    bool operator==(const PhylloSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] double divergence() const;  // resolved, golden if 0
};
struct PhylloPlan {
    ValueMap values;  // every fixture, current values ignored
    std::vector<PhylloPoint> points;  // aligned with deduped fixtures
    // Smallest pairwise distance between points normalised by
    // sqrt(n-1) (so the disc is ~unit); 0 when fewer than 2.
    double minSpacing = 0.0;
};
// Fixture i (deduped selection order) is spiral index i.
// u by mode: Radius sqrt(i/(n-1)); Angle fract(i*div/360 +
// phase); SpiralIndex i/(n-1); Ring fract(sqrt(i) + phase).
// n == 1 reads u = 0.5 in every mode. Value = lo + (hi-lo)*u,
// reversed on request.
PhylloPlan planPhyllotaxis(const std::vector<FixtureId>& fixtures,
                           const std::string& attribute,
                           const PhylloSpec& spec = {});
// Fixtures sorted by spiral angle (fract turns, then radius):
// walking the selection sweeps around the disc. Empty input
// stays empty.
std::vector<FixtureId> phyllotaxisOrder(
    const std::vector<FixtureId>& fixtures, const PhylloSpec& spec = {});

// ==================================================== Gray-Scott diffusion
enum class GrayScottPreset { Mitosis, Coral, Spots, Maze, Waves, Custom };
std::string grayScottPresetName(GrayScottPreset p);
std::optional<GrayScottPreset> grayScottPresetFromName(
    const std::string& name);
// Classic (feed, kill) pairs; Custom reads the coral pair as a
// neutral default (the spec's own feed/kill are used instead).
std::pair<double, double> grayScottPresetParams(GrayScottPreset p);

enum class GrayScottSeed { Centre, Ring, FromCurrent };
std::string grayScottSeedName(GrayScottSeed s);
std::optional<GrayScottSeed> grayScottSeedFromName(const std::string& name);
enum class GrayScottField { V, U, Difference };
std::string grayScottFieldName(GrayScottField f);
std::optional<GrayScottField> grayScottFieldFromName(
    const std::string& name);

struct GrayScottSpec {
    int columns = 8;  // selection grid width, >= 1
    int steps = 200;  // simulation steps, 0..10000 (0 = seed field)
    GrayScottPreset preset = GrayScottPreset::Coral;
    bool usePreset = true;   // false: feed/kill below are used
    double feed = 0.0545;    // 0..0.2
    double kill = 0.062;     // 0..0.2
    GrayScottSeed seed = GrayScottSeed::Centre;
    bool wrap = true;        // toroidal edges; else clamped (Neumann)
    GrayScottField field = GrayScottField::V;
    double gain = 2.5;       // field multiplier before clamp, 0..16
    double lo = 0.0;
    double hi = 1.0;
    bool operator==(const GrayScottSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::pair<double, double> feedKill() const;
};
struct GrayScottPlan {
    ValueMap values;  // every fixture, seed permitting
    std::vector<FixtureId> missing;  // FromCurrent with no value:
                                     // seeded as 0, still valued
    double meanU = 0.0;
    double meanV = 0.0;
    double maxV = 0.0;
    std::size_t activeCells = 0;  // V > 0.1 after the run
    int stepsRun = 0;
    double feedUsed = 0.0;
    double killUsed = 0.0;
};
// Classic Karl Sims form: Du=1, Dv=0.5, dt=1, 9-point
// Laplacian (centre -1, orthogonal 0.2, diagonal 0.05),
// U' = U + Du*lap(U) - U*V^2 + F*(1-U),
// V' = V + Dv*lap(V) + U*V^2 - (F+K)*V, clamped to 0..1.
// Seeds: Centre/Ring start U=1,V=0 with a U=0.5,V=1 patch
// (centre block / mid-radius ring; V=1, since a weak
// seed diffuses away under Du=1 before reacting);
// FromCurrent starts V = value, U = 1-V. Cells past the short last row are
// inert (fixed U=1,V=0, never output). Difference field reads
// (U-V+1)/2, then gain applies like the other fields.
// Value = lo + (hi-lo)*clamp01(field*gain).
GrayScottPlan planGrayScott(const std::vector<FixtureId>& fixtures,
                            const std::string& attribute,
                            const ValueMap& current,
                            const GrayScottSpec& spec = {});

// ----------------------------------------------------------------- facade
// Owns the prog22 desk plus the isotonic / component /
// bilateral / phyllotaxis / Gray-Scott specs.
class Prog23Desk {
public:
    prog22::Prog22Desk prog22;
    IsoSpec isotonic;
    ComponentSpec components;
    BilateralSpec bilateral;
    PhylloSpec phyllo;
    GrayScottSpec grayScott;

    Prog23Desk() = default;

    EditReport23 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport23 applyValues(const ValueMap& values, bool merge = true);

    // Isotonic fit over the selection (stored spec).
    [[nodiscard]] IsoPlan previewIsotonic(
        const std::string& attribute) const;
    EditReport23 applyIsotonicSelection(const std::string& attribute);

    // Connected components over the selection (stored spec).
    [[nodiscard]] ComponentPlan previewComponents(
        const std::string& attribute) const;
    EditReport23 applyComponentsSelection(const std::string& attribute);

    // Bilateral filter over the selection (stored spec).
    [[nodiscard]] BilateralPlan previewBilateral(
        const std::string& attribute) const;
    EditReport23 applyBilateralSelection(const std::string& attribute);

    // Phyllotaxis over the selection (stored spec), and
    // reordering the selection itself by spiral angle.
    [[nodiscard]] PhylloPlan previewPhyllotaxis(
        const std::string& attribute) const;
    EditReport23 applyPhyllotaxisSelection(const std::string& attribute);
    bool reorderSelectionPhyllotaxis();

    // Gray-Scott field over the selection (stored spec).
    // FromCurrent seeding evolves the current look further.
    [[nodiscard]] GrayScottPlan previewGrayScott(
        const std::string& attribute) const;
    EditReport23 applyGrayScottSelection(const std::string& attribute);

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog22.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog22.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog22.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog22.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    EditReport23 writePlan(const ValueMap& plan,
                           prog14::ProvenanceSource source,
                           const std::string& label, bool merge = true);
    [[nodiscard]] std::vector<FixtureId> selectionIds() const;
    [[nodiscard]] ValueMap activeValues() const;
};

} // namespace lumen::prog23
