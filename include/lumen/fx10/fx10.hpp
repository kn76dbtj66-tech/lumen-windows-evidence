#pragma once
// LUMEN fx10 — effect portability, repair & variation layer (depth 10).
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx2..fx7 GENERATE, fx8 PERFORMS, fx9 PROVES (rig translation, bake,
// audit, cue stack). fx10 MOVES and FIXES a proven show:
//   * Spatial portability — fixture layouts (line/grid/arc/custom),
//     fixture mapping between rigs of different sizes (nearest unique,
//     proportional, mirror, same-group, manual), frame/bake remapping and
//     cooked inverse-distance interpolation onto a new rig geometry.
//   * Offline repair — a bake that fails the fx9 audit is repaired
//     iteratively (flash-rate capping, strobe-count thinning, power-cap
//     scaling, pan/tilt slew limiting, mean-dimmer scaling) until it
//     passes or the pass budget runs out; before/after audits and the
//     exact change statistics are reported. Repair never invents light:
//     it only caps, thins and scales down.
//   * Cue portability — cue-list optimisation (empty/redundant removal),
//     merging two lists (append/interleave/replace) with conflict
//     reporting, and transforms (tempo scaling, instance remapping for a
//     different show, renaming) plus a health check.
//   * Variations — deterministic seeded mutations of a bake (hue rotate,
//     intensity, time stretch, reverse, ping-pong, spatial shift/mirror,
//     strobe tame, colour swap), each scored against the fx9 audit and
//     its distance from the original, ranked best-first.
// Cook the interpolator once, then apply() allocation-free. Everything is
// deterministic: same inputs + seed = same maps, repairs and variations.
//
// Performance contract: Interpolator10::apply() performs ZERO heap
// allocations. Budget: 1000 dst x 8 attrs x 4 neighbours < 1 ms/frame
// (kPerfBudgetInterpMs1000, benchmarked in tests/fx10). Repair budget:
// 60 s at 30 fps x 256 fixtures < 1000 ms (kPerfBudgetRepairMs; dominated by the fx9 content hash).
#include "lumen/fx9/fx9.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx10 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
namespace fx9 = lumen::fx9;

inline constexpr double kPerfBudgetInterpMs1000 = 1.0;  // 1000 dst x 8 x k4
inline constexpr double kPerfBudgetRepairMs = 1000.0;    // 1800 fr x 256 fx
inline constexpr std::size_t kMaxLayoutFixtures = 8192;
inline constexpr std::size_t kMaxVariations = 256;

// ------------------------------------------------------------- layouts
struct FixturePos10 {
    double x = 0, y = 0, z = 0;   // metres, stage space (x stage-right)
    int group = 0;                // logical group (truss, floor, sides...)
    std::string label;
    bool operator==(const FixturePos10&) const = default;
};
struct Layout10 {
    std::string name = "Layout";
    std::vector<FixturePos10> fixtures;
    [[nodiscard]] std::size_t size() const noexcept { return fixtures.size(); }
    [[nodiscard]] std::vector<Issue> validate() const;
    // Axis-aligned bounds {minX,maxX,minY,maxY,minZ,maxZ}; zeros if empty.
    [[nodiscard]] std::vector<double> bounds() const;
    [[nodiscard]] FixturePos10 centroid() const noexcept;
    bool operator==(const Layout10&) const = default;
};
// Original layout generators (generic geometries, no venue data).
[[nodiscard]] Layout10 makeLineLayout(int count, double spacingM = 1.0,
                                      int group = 0);
[[nodiscard]] Layout10 makeGridLayout(int cols, int rows,
                                      double spacingXM = 1.0,
                                      double spacingYM = 1.0);
[[nodiscard]] Layout10 makeArcLayout(int count, double radiusM = 6.0,
                                     double spanDeg = 120.0, int group = 0);
[[nodiscard]] std::vector<Layout10> factoryLayouts();
[[nodiscard]] double distance10(const FixturePos10& a,
                                const FixturePos10& b) noexcept;

// ------------------------------------------------------------- mapping
enum class MapStrategy10 { Nearest, Proportional, MirrorNearest,
                           SameGroupNearest, Manual };
[[nodiscard]] std::string_view mapStrategyName(MapStrategy10 s) noexcept;
[[nodiscard]] bool mapStrategyFromName(std::string_view name,
                                       MapStrategy10& out) noexcept;
struct MapOptions10 {
    bool unique = true;        // each source used at most once (greedy)
    double maxDistanceM = -1;  // <0 = unlimited; farther dst stays unmapped
    std::vector<int> manual;   // Manual: src index per dst (-1 = unmapped)
};
struct FixtureMap10 {
    std::vector<int> srcForDst;     // -1 = unmapped destination
    std::vector<double> distanceM;  // per dst, -1 if unmapped/unknown
    int srcCount = 0, dstCount = 0;
    [[nodiscard]] bool valid() const noexcept {
        return dstCount > 0 &&
               srcForDst.size() == static_cast<std::size_t>(dstCount);
    }
    bool operator==(const FixtureMap10&) const = default;
};
struct MapReport10 {
    int mapped = 0, unmappedDst = 0, unusedSrc = 0, duplicatedSrc = 0;
    double coverage01 = 0;          // mapped / dst
    double meanDistanceM = 0, maxDistanceM = 0;
    std::vector<int> unmapped;      // dst indices
    std::vector<int> unused;        // src indices never used
    [[nodiscard]] std::string summary() const;
};
// Build a dst->src map. Nearest/SameGroup/Mirror use greedy closest-pair
// assignment when unique (deterministic tie-break by dst then src index);
// otherwise every dst independently picks its closest source. Proportional
// maps dst i to src round(i*(src-1)/(dst-1)) (index-space scaling, the
// classic "same chase, bigger rig" move). Manual validates the table.
[[nodiscard]] FixtureMap10 buildFixtureMap(const Layout10& src,
                                           const Layout10& dst,
                                           MapStrategy10 strategy,
                                           const MapOptions10& opts = {});
[[nodiscard]] MapReport10 mapReport(const FixtureMap10& map);
// Copy one frame [srcFixtures x attrs] onto [dstFixtures x attrs] through
// the map; unmapped dst rows become NaN (or `fill` when fill>=0... fill is
// applied verbatim, NaN default). Alias-safe only when src==dst count and
// the map is identity; otherwise in/out must not overlap.
void remapFrame(const FixtureMap10& map, int attrCount,
                std::span<const double> in, std::span<double> out,
                double fill = std::numeric_limits<double>::quiet_NaN()) noexcept;
// Remap a whole bake onto a new fixture count (hash recomputed).
[[nodiscard]] fx9::BakedShow9 remapBake(const fx9::BakedShow9& baked,
                                        const FixtureMap10& map);
// Inverse map (src->dst, first dst wins; -1 where a source is unused).
[[nodiscard]] FixtureMap10 invertMap(const FixtureMap10& map);

// Cooked spatial interpolation: each dst fixture blends its k nearest src
// fixtures with inverse-distance weights (power p). Discrete attributes
// (gobo, colour wheel, strobe) take the nearest neighbour instead of a
// blend. NaN sources are skipped and weights renormalised; a dst with no
// driven neighbour stays NaN.
struct InterpOptions10 {
    int neighbours = 4;        // k, 1..16
    double power = 2.0;        // inverse-distance exponent
    double maxDistanceM = -1;  // neighbours farther than this are ignored
    bool mirrorX = false;      // sample the source rig mirrored in x
};
struct InterpolatorResult10;
class Interpolator10 {
public:
    Interpolator10() = default;
    [[nodiscard]] bool valid() const noexcept { return dstCount_ > 0; }
    [[nodiscard]] int srcCount() const noexcept { return srcCount_; }
    [[nodiscard]] int dstCount() const noexcept { return dstCount_; }
    [[nodiscard]] std::span<const AttributeId> attributes() const noexcept {
        return attrs_;
    }
    // Zero allocations. in/out must not overlap.
    void apply(std::span<const double> in, std::span<double> out) const noexcept;
private:
    friend InterpolatorResult10 cookInterpolator(
        const Layout10& src, const Layout10& dst,
        std::span<const AttributeId> attributes, const InterpOptions10& opts);
    int srcCount_ = 0, dstCount_ = 0, k_ = 0;
    std::vector<AttributeId> attrs_;
    std::vector<char> discrete_;   // per column
    std::vector<int> nbr_;         // dst x k src indices (-1 padding)
    std::vector<double> weight_;   // dst x k, rows normalised (or all zero)
};
struct InterpolatorResult10 {
    bool ok = false;
    std::vector<Issue> issues;
    Interpolator10 interpolator;
};
[[nodiscard]] InterpolatorResult10 cookInterpolator(
    const Layout10& src, const Layout10& dst,
    std::span<const AttributeId> attributes,
    const InterpOptions10& opts = {});
[[nodiscard]] bool isDiscreteAttr10(AttributeId a) noexcept;
// Interpolate a whole bake onto a destination layout.
[[nodiscard]] fx9::BakedShow9 interpolateBake(const fx9::BakedShow9& baked,
                                              const Layout10& src,
                                              const Layout10& dst,
                                              const InterpOptions10& opts = {});

// ------------------------------------------------------------- repair
struct RepairConfig10 {
    fx9::AuditConfig9 audit;    // the limits to satisfy
    bool fixFlash = true;
    bool fixStrobeCount = true;
    bool fixPower = true;       // needs a translator (profiles) to evaluate
    bool fixSlew = true;
    bool fixMeanDimmer = true;
    int maxPasses = 8;
    double margin = 0.98;       // aim this fraction under each limit
    bool operator==(const RepairConfig10&) const = default;
};
// Original repair presets built on the fx9 audit presets.
[[nodiscard]] std::vector<std::pair<std::string, RepairConfig10>>
factoryRepairPresets();
[[nodiscard]] bool repairPresetByName(std::string_view name,
                                      RepairConfig10& out);
struct RepairResult10 {
    fx9::BakedShow9 repaired;
    fx9::AuditReport9 before, after;
    bool converged = false;     // after.passed() && no fixable warn remains
    int passes = 0;
    long long cellsChanged = 0;
    double maxChange = 0, meanAbsChange = 0;  // over changed cells
    std::vector<std::string> actions;         // human-readable fix log
    std::vector<Issue> issues;                // e.g. power not evaluable
};
// Iteratively repair a bake toward the audit limits. Only ever caps,
// thins or scales DOWN (never raises a value, never drives a NaN cell).
// Deterministic. A bake that already passes is returned unchanged
// (hash identical, zero passes of changes).
[[nodiscard]] RepairResult10 repairBake(
    const fx9::BakedShow9& baked, const RepairConfig10& cfg,
    const fx9::Translator9* translator = nullptr);

// ------------------------------------------------------------- cue tools
struct OptimizeOptions10 {
    bool removeEmpty = true;      // no actions (keeps block/mib cues)
    bool removeRedundant = true;  // tracked state == previous cue's
    bool renumberAfter = false;   // renumber 1,2,3... after removal
};
struct OptimizeResult10 {
    fx9::CueList9 list;
    std::vector<double> removedNumbers;
    std::vector<std::string> notes;
};
[[nodiscard]] OptimizeResult10 optimizeCueList(
    const fx9::CueList9& list, const OptimizeOptions10& opts = {});

enum class MergeStrategy10 { Append, Interleave, ReplaceDuplicates };
[[nodiscard]] std::string_view mergeStrategyName(MergeStrategy10 s) noexcept;
[[nodiscard]] bool mergeStrategyFromName(std::string_view name,
                                         MergeStrategy10& out) noexcept;
struct MergeResult10 {
    fx9::CueList9 list;
    std::vector<double> conflicts;  // cue numbers that collided
    int added = 0, replaced = 0, renumbered = 0;
    std::vector<std::string> notes;
};
// Append: b's cues keep their relative spacing, shifted after a's last cue.
// Interleave: merge by number; a colliding b cue is nudged +0.001 steps
// until free (reported as a conflict). ReplaceDuplicates: b wins ties.
[[nodiscard]] MergeResult10 mergeCueLists(const fx9::CueList9& a,
                                          const fx9::CueList9& b,
                                          MergeStrategy10 strategy);

struct CueTransform10 {
    double timeScale = 1.0;        // fade/delay/follow multiplier (>0)
    std::vector<int> instanceMap;  // old instance -> new (-1 = drop action)
    bool dropUnmapped = true;      // false: keep original instance index
    std::string namePrefix;        // prepended to cue names when non-empty
    double numberOffset = 0.0;     // added to every cue number
};
struct TransformResult10 {
    fx9::CueList9 list;
    int actionsDropped = 0, actionsRemapped = 0;
    std::vector<Issue> issues;
};
[[nodiscard]] TransformResult10 transformCueList(
    const fx9::CueList9& list, const CueTransform10& xf);

struct CueHealth10 {
    int cues = 0, emptyCues = 0, outOfRangeActions = 0;
    int followChainCues = 0;             // longest auto-fire chain
    double autoChainSec = 0;             // its estimated duration
    std::vector<int> instancesUsed;
    std::vector<std::string> warnings;
    [[nodiscard]] bool healthy() const noexcept {
        return outOfRangeActions == 0 && warnings.empty();
    }
};
// instanceCount < 0 skips the range check.
[[nodiscard]] CueHealth10 cueListHealth(const fx9::CueList9& list,
                                        int instanceCount = -1);

// ------------------------------------------------------------- variations
enum class VariationKind10 { HueRotate, IntensityScale, TimeStretch,
                             Reverse, PingPong, SpatialShift, SpatialMirror,
                             StrobeTame, ColorSwap };
[[nodiscard]] std::string_view variationKindName(VariationKind10 k) noexcept;
[[nodiscard]] bool variationKindFromName(std::string_view name,
                                         VariationKind10& out) noexcept;
struct VariationSpec10 {
    VariationKind10 kind = VariationKind10::HueRotate;
    double amount = 0.0;  // kind-specific: turns, factor, fixtures, perm...
    std::uint64_t seed = 0;
    bool operator==(const VariationSpec10&) const = default;
};
// Apply one variation. HueRotate amount = turns (0.25 = +90 deg);
// IntensityScale/StrobeTame/TimeStretch amount = factor; SpatialShift
// amount = fixtures (rounded, wraps); ColorSwap amount = permutation
// 0..5 of R,G,B; Reverse/PingPong/SpatialMirror ignore amount.
[[nodiscard]] fx9::BakedShow9 applyVariation(const fx9::BakedShow9& baked,
                                             const VariationSpec10& spec);
// Deterministic seeded spec generator (splitmix64; same seed = same list).
[[nodiscard]] std::vector<VariationSpec10> randomVariationSpecs(
    std::uint64_t seed, int count);
[[nodiscard]] std::vector<VariationSpec10> factoryVariationSpecs();

struct ScoredVariation10 {
    VariationSpec10 spec;
    fx9::BakedShow9 baked;
    fx9::AuditReport9 audit;
    double score = 0;          // higher is better (see README)
    double deltaFromOriginal = 0;  // mean |cell delta|, NaN-aware
    bool passed = false;
};
// Generate + audit + score variations, ranked best-first. Score rewards
// passing the audit and staying recognisably close to the original:
// 100 - 25*fails - 5*warns - 40*delta, clamped to [-100, 100].
[[nodiscard]] std::vector<ScoredVariation10> generateVariations(
    const fx9::BakedShow9& baked, std::span<const VariationSpec10> specs,
    const fx9::AuditConfig9& audit,
    const fx9::Translator9* translator = nullptr);
// Mean absolute cell delta between two same-shape bakes (NaN vs value = 1,
// NaN vs NaN = 0); -1 when shapes differ.
[[nodiscard]] double bakeDelta(const fx9::BakedShow9& a,
                               const fx9::BakedShow9& b) noexcept;

// ------------------------------------------------------------ text / AI
// Stable line-based interchange; parsers are atomic (output untouched on
// error) and report the first problem in `error` when given.
[[nodiscard]] std::string layoutToText(const Layout10& layout);
[[nodiscard]] bool layoutFromText(std::string_view text, Layout10& out,
                                  std::string* error = nullptr);
[[nodiscard]] std::string fixtureMapToText(const FixtureMap10& map);
[[nodiscard]] bool fixtureMapFromText(std::string_view text, FixtureMap10& out,
                                      std::string* error = nullptr);
[[nodiscard]] std::string repairConfigToText(const RepairConfig10& cfg);
[[nodiscard]] bool repairConfigFromText(std::string_view text,
                                        RepairConfig10& out,
                                        std::string* error = nullptr);
[[nodiscard]] std::string variationSpecsToText(
    std::span<const VariationSpec10> specs);
[[nodiscard]] bool variationSpecsFromText(std::string_view text,
                                          std::vector<VariationSpec10>& out,
                                          std::string* error = nullptr);

// Deterministic, offline AI hooks. Suggestions are candidates; applying
// one is the caller's validated, undoable edit.
struct RepairSuggestion10 {
    RepairConfig10 config;
    std::string presetName;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] RepairSuggestion10 suggestRepair(
    std::string_view intent, double bpm, double energy,
    const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explainRepair(const RepairResult10& r);
[[nodiscard]] std::string explainMap(const FixtureMap10& map,
                                     const Layout10& src, const Layout10& dst);
[[nodiscard]] std::string explainVariation(const ScoredVariation10& v);

} // namespace lumen::fx10
