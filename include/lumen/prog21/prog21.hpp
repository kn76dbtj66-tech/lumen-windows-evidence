#pragma once
// LUMEN prog21 — console programmer depth layer (depth 21).
//
// Five axes, deepened on top of prog20 (fixture weights /
// hysteresis gate / error-diffusion dither / anchor
// interpolation / harmonic synthesis) and everything below it
// (prog19 gradients/patterns/power/combine/constraints, prog18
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
// Checked against prog2..prog20 headers: none of these exist
// below (no Bezier, Euclidean rhythm, Hilbert ordering, rank
// equalisation or grid morphology anywhere in the stack):
//
//  1. Bezier value curves: a named book of cubic Bezier curves
//     with fixed (0,0)-(1,1) ends and free control points
//     (x in 0..1 keeps x(t) monotonic, y may overshoot), exact
//     y(x) evaluation by bisection, slope, raw/clamped sampling
//     and clip reporting. Applied either as a transform of the
//     current values or positionally across the selection.
//     Prog5 easing is a fixed enum, prog12 shaping is rules and
//     prog19 gradients are stop ramps; a Bezier is one authored
//     continuous curve with a real derivative.
//  2. Euclidean rhythm: distribute k pulses as evenly as
//     possible over n steps (Bjorklund/Bresenham maximally-even
//     pattern), with rotation, inversion and on/off levels,
//     repeated over the ordered selection, plus gap statistics.
//     Prog8 chasers step authored steps and prog19 patterns are
//     masks; this generates the maximally-even rhythm itself.
//  3. Hilbert ordering: lay the selection out in a column grid
//     and value fixtures by their Hilbert-curve distance, so a
//     ramp stays spatially coherent (neighbours on the curve
//     are neighbours on the rig), with the exact index/point
//     inverse pair and a selection-reorder helper. Bitmaps
//     (prog16) and cells (prog14) address grids row-major; the
//     Hilbert order is the locality-preserving traversal.
//  4. Rank equalisation: replace present values by evenly
//     spaced ranks (average / dense / ordinal tie handling),
//     preserving order while spreading a clustered look over a
//     target range, optionally blended. Prog18 distribution
//     reshapes toward a histogram and prog12 statistics only
//     describe; ranks equalise spacing exactly.
//  5. Grid morphology: erosion / dilation / opening / closing /
//     gradient / top-hat / black-hat over the selection grid
//     with cross / square / diamond structuring elements,
//     radius and iterations. Prog18 smoothing averages a
//     kernel; morphology takes neighbourhood min/max, which
//     removes single-fixture spikes and fills single holes
//     without blurring everything else.
//
// Self-contained C++20, no AI, demo/virtual values only:
// nothing here transmits anywhere. Desk edits delegate to
// prog20/prog14, so they stay blind-aware, park-aware,
// lock-aware, profile-aware, shaped, provenance-recorded and
// one undo step where they touch programmer values.
// Resolution delegates to prog20 unchanged (the prog7 safety
// interlocks still run last).
#include "lumen/prog20/prog20.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog21 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog20's report unchanged.
struct EditReport21 {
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

// ============================================================ Bezier curves
struct BezierPoint {
    double x = 0.0;
    double y = 0.0;
    bool operator==(const BezierPoint&) const = default;
};
// Cubic Bezier (0,0) -> (x1,y1) -> (x2,y2) -> (1,1). x1/x2 in
// 0..1 keeps x(t) monotonic so y(x) is a function; y1/y2 may
// leave 0..1 (anticipation / overshoot), clamped on sample().
struct BezierCurve {
    int id = 0;                 // > 0
    std::string name;           // unique, case-insensitive
    double x1 = 0.25;
    double y1 = 0.1;
    double x2 = 0.25;
    double y2 = 1.0;
    bool locked = false;
    std::string notes;
    bool operator==(const BezierCurve&) const = default;
    // Raw point at parameter t (clamped to 0..1).
    [[nodiscard]] BezierPoint pointAt(double t) const;
    // y at a given x, unclamped (may overshoot) / clamped 0..1.
    [[nodiscard]] double sampleRaw(double x) const;
    [[nodiscard]] double sample(double x) const;
    // dy/dx at x, clamped to +-1e6 (vertical tangents stay finite).
    [[nodiscard]] double derivative(double x) const;
    // Largest |sampleRaw - x| over a dense sweep: how far the
    // curve bends away from linear.
    [[nodiscard]] double maxDeviation() const;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Trim name, clamp x to 0..1 and y to -0.5..1.5.
BezierCurve sanitiseCurve(BezierCurve curve);

class BezierBook {
public:
    bool add(BezierCurve curve, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);
    bool rename(int id, std::string name);
    bool duplicate(int id, int newId, std::string name);
    bool setLocked(int id, bool locked);
    // Move one control point (which: 1 or 2); locked refuses
    // unless force. Coordinates are clamped like sanitiseCurve.
    bool setControl(int id, int which, double x, double y,
                    bool force = false);
    void clear() { curves_.clear(); }
    [[nodiscard]] const BezierCurve* find(int id) const;
    [[nodiscard]] const BezierCurve* findByName(
        const std::string& name) const;
    [[nodiscard]] std::vector<BezierCurve> list() const;  // by id
    [[nodiscard]] std::vector<BezierCurve> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return curves_.size(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    // Seeded curves (linear / ease-in / ease-out / ease-in-out /
    // overshoot / anticipation).
    std::size_t useStarterCurves(bool replace = false);
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] const std::map<int, BezierCurve>& all() const {
        return curves_;
    }
    void setAll(std::map<int, BezierCurve> curves);
private:
    std::map<int, BezierCurve> curves_;
    BezierCurve* findMut(int id);
    bool prepare(BezierCurve& curve, bool replace, bool force) const;
};

enum class BezierMode { Transform, Positional };
std::string bezierModeName(BezierMode m);
std::optional<BezierMode> bezierModeFromName(const std::string& name);

struct BezierSpec {
    BezierMode mode = BezierMode::Transform;
    double amount = 1.0;  // 0..1 blend (see planBezier)
    bool reverse = false; // positional: walk selection backwards
    bool operator==(const BezierSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct BezierPlan {
    ValueMap values;
    std::vector<FixtureId> missing;  // transform mode, no value key
    std::size_t clipped = 0;  // raw curve values outside 0..1
};
// Transform: out = lerp(v, curve.sample(v), amount), present
// fixtures only. Positional: u = i/(n-1) (n==1 -> 0.5,
// reversed on request), out = lerp(u, curve.sample(u), amount)
// for every fixture regardless of current values.
BezierPlan planBezier(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute,
                      const ValueMap& current, const BezierCurve& curve,
                      const BezierSpec& spec = {});

// ========================================================= Euclidean rhythm
struct EuclidSpec {
    int steps = 8;       // 1..1024
    int pulses = 3;      // 0..steps
    int rotation = 0;    // rotate right, wraps modulo steps
    bool invert = false;
    double onLevel = 1.0;
    double offLevel = 0.0;
    bool operator==(const EuclidSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Maximally-even pattern: step i is a pulse when
// (i*pulses mod steps) < pulses, then rotated/inverted.
// Invalid steps/pulses yield an empty pattern.
std::vector<bool> euclideanPattern(int steps, int pulses, int rotation = 0,
                                   bool invert = false);
std::string euclideanString(const std::vector<bool>& pattern);  // 'x'/'.'

struct EuclidStats {
    std::size_t steps = 0;
    std::size_t pulses = 0;
    double density = 0.0;
    std::vector<int> gaps;  // distances between pulses, wrap included
    int minGap = 0;
    int maxGap = 0;
    bool maximallyEven = false;  // gap spread <= 1 (or < 2 pulses)
};
EuclidStats euclideanStats(const std::vector<bool>& pattern);

struct EuclidPlan {
    ValueMap values;
    std::vector<bool> pattern;
    std::size_t onCount = 0;   // fixtures landing on a pulse
    std::size_t offCount = 0;
};
// Fixture i takes pattern[i mod steps] at on/off level.
EuclidPlan planEuclid(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute,
                      const EuclidSpec& spec);

// ========================================================== Hilbert ordering
// Order k covers a (2^k) x (2^k) grid, k in 1..10.
int hilbertSide(int order);  // 0 when order invalid
// Distance along the curve for cell (x,y); -1 when invalid.
long long hilbertIndex(int x, int y, int order);
// Inverse: cell at distance d; {-1,-1} when invalid.
std::pair<int, int> hilbertPoint(long long distance, int order);

struct HilbertSpec {
    int columns = 4;    // selection grid width, >= 1
    int order = 0;      // 0 = smallest order covering the grid
    bool reverse = false;
    double phase = 0.0; // added to normalised distance, wraps
    double lo = 0.0;    // value at distance 0
    double hi = 1.0;    // value at the last distance
    bool operator==(const HilbertSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct HilbertPlan {
    ValueMap values;
    std::map<FixtureId, long long> indices;  // Hilbert distance used
    int orderUsed = 0;
    int side = 0;
    bool feasible = false;  // explicit order too small -> false, empty
};
// Fixture i sits at (i mod columns, i / columns); value is
// lo + (hi-lo) * fract(d/(side*side-1) + phase), reversed on
// request (reverse applies after the phase wrap; a whole-turn
// phase is a no-op so the last cell still reads hi).
HilbertPlan planHilbert(const std::vector<FixtureId>& fixtures,
                        const std::string& attribute,
                        const HilbertSpec& spec = {});
// The fixtures sorted by Hilbert distance (stable for the
// impossible duplicate cell); empty when the grid does not fit
// an explicit order.
std::vector<FixtureId> hilbertOrder(const std::vector<FixtureId>& fixtures,
                                    int columns, int order = 0);

// ========================================================= rank equalisation
enum class TieMode { Average, Dense, Ordinal };
std::string tieModeName(TieMode m);
std::optional<TieMode> tieModeFromName(const std::string& name);

struct RankSpec {
    TieMode ties = TieMode::Average;
    double lo = 0.0;     // target range, lo <= hi
    double hi = 1.0;
    double amount = 1.0; // 0..1 blend from current to rank value
    bool invert = false; // largest current value gets lo
    bool operator==(const RankSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct RankPlan {
    ValueMap values;
    std::vector<FixtureId> missing;
    std::size_t distinctValues = 0;
    std::size_t tiedFixtures = 0;  // fixtures sharing their value
    double meanBefore = 0.0;
    double meanAfter = 0.0;
};
// Present values are replaced by evenly spaced ranks over
// lo..hi. Average: tied fixtures share the mean rank position.
// Dense: ranks count distinct values only. Ordinal: ties break
// by selection order. One present fixture lands mid-range.
RankPlan planRankEqualise(const std::vector<FixtureId>& fixtures,
                          const std::string& attribute,
                          const ValueMap& current,
                          const RankSpec& spec = {});

// ========================================================== grid morphology
enum class MorphOp {
    Erode, Dilate, Open, Close, Gradient, TopHat, BlackHat
};
std::string morphOpName(MorphOp op);
std::optional<MorphOp> morphOpFromName(const std::string& name);
enum class MorphShape { Cross, Square, Diamond };
std::string morphShapeName(MorphShape s);
std::optional<MorphShape> morphShapeFromName(const std::string& name);

struct MorphSpec {
    MorphOp op = MorphOp::Dilate;
    MorphShape shape = MorphShape::Cross;
    int columns = 4;     // selection grid width, >= 1
    int radius = 1;      // structuring-element radius, 0..16
    int iterations = 1;  // 1..16, whole op repeated
    double amount = 1.0; // 0..1 blend from original to result
    bool operator==(const MorphSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct MorphPlan {
    ValueMap values;
    std::vector<FixtureId> missing;  // no value key: cell absent
    std::size_t changed = 0;         // |out - in| > 1e-12
    double maxDelta = 0.0;
};
// Erode = neighbourhood min, dilate = max, open = dilate of
// erode (kills spikes), close = erode of dilate (fills holes),
// gradient = dilate - erode, top-hat = original - open,
// black-hat = close - original. Missing cells and cells past
// the short last row are absent from every neighbourhood.
// Radius 0 is the identity (gradient/hats read 0).
MorphPlan planMorph(const std::vector<FixtureId>& fixtures,
                    const std::string& attribute, const ValueMap& current,
                    const MorphSpec& spec = {});

// ----------------------------------------------------------------- facade
// Owns the prog20 desk plus the Bezier book/spec and the
// Euclidean / Hilbert / rank / morphology specs.
class Prog21Desk {
public:
    prog20::Prog20Desk prog20;
    BezierBook curves;
    BezierSpec bezierSpec;
    EuclidSpec euclid;
    HilbertSpec hilbert;
    RankSpec rank;
    MorphSpec morph;

    Prog21Desk() = default;

    EditReport21 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport21 applyValues(const ValueMap& values, bool merge = true);

    // Bezier over the selection (stored spec, curve by id).
    [[nodiscard]] BezierPlan previewBezier(const std::string& attribute,
                                           int curveId) const;
    EditReport21 applyBezierSelection(const std::string& attribute,
                                      int curveId);

    // Euclidean rhythm over the selection (stored spec).
    [[nodiscard]] EuclidPlan previewEuclid(
        const std::string& attribute) const;
    EditReport21 applyEuclidSelection(const std::string& attribute);

    // Hilbert ramp over the selection (stored spec), and
    // reordering the selection itself along the curve.
    [[nodiscard]] HilbertPlan previewHilbert(
        const std::string& attribute) const;
    EditReport21 applyHilbertSelection(const std::string& attribute);
    bool reorderSelectionHilbert();

    // Rank equalisation over the selection (stored spec).
    [[nodiscard]] RankPlan previewRank(const std::string& attribute) const;
    EditReport21 applyRankSelection(const std::string& attribute);

    // Grid morphology over the selection (stored spec).
    [[nodiscard]] MorphPlan previewMorph(const std::string& attribute) const;
    EditReport21 applyMorphSelection(const std::string& attribute);

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog20.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog20.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog20.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog20.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    EditReport21 writePlan(const ValueMap& plan,
                           prog14::ProvenanceSource source,
                           const std::string& label, bool merge = true);
    [[nodiscard]] std::vector<FixtureId> selectionIds() const;
    [[nodiscard]] ValueMap activeValues() const;
};

} // namespace lumen::prog21
