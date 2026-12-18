#pragma once
// LUMEN prog22 — console programmer depth layer (depth 22).
//
// Five axes, deepened on top of prog21 (Bezier curves /
// Euclidean rhythm / Hilbert ordering / rank equalisation /
// grid morphology) and everything below it (prog20 weights /
// gate / dither / anchors / harmonics, prog19 gradients /
// patterns / power / combine / constraints, prog18 capability /
// distribution / smoothing / noise / routing, prog17 layers /
// XY / formula / aiming / falloff, prog16 bitmaps / masters /
// looks / watchdog / gangs, prog15 wheel / inhibits / phase /
// A-B / freeze, prog14 16-bit / tracking / cells / provenance,
// prog13 offsets / cue parts / aliases / checks / mirrors,
// prog12 selection / shaping / statistics / tags, prog11 home /
// snapshots / clone / query, prog10 functions / merge / recents
// / timing / profiles, prog9 clipboard / filters / sheet /
// links / locks, prog8 chasers / deps / fade / generative,
// prog7 timecode / macros / interlocks / recorder, prog6 cue
// sheet / remap / calibration / audit, prog5 worlds /
// transforms / knockout / morph / history, prog4 pools /
// groups / grid, prog3 encoders / presets / blind / fan, prog2
// desk / park / highlight). Checked against the prog2..prog21
// headers first: none of these five exist below (no Voronoi,
// cellular automaton, k-means, Haar wavelet or Halton sequence
// anywhere in the stack):
//
//  1. Voronoi seed fields: a named book of seed layouts; each
//     fixture in the selection grid takes the level of its
//     nearest (optionally weighted) seed, attenuated by
//     distance toward a background, with an explicit border
//     band where two seeds nearly tie. Prog17 falloff feathers
//     one centre and prog19 gradients ramp along the selection;
//     Voronoi partitions the grid into authored territories.
//  2. Cellular automaton: elementary 1-D rules 0..255 and 2-D
//     Life-like B/S rules evolved for N generations over the
//     selection, seeded from the current values or a single
//     centre cell, wrap or dead edges. Prog8 chasers replay
//     authored steps; an automaton generates its next state
//     from local rules, and re-applying advances it again.
//  3. K-means value clustering: present values are clustered
//     into k groups (quantile / farthest-point / seeded-random
//     deterministic initialisation) and replaced by their
//     centroid or a rank-scaled level, with inertia and
//     convergence reported. Prog18 distribution reshapes toward
//     a histogram and prog20 dither quantises to fixed levels;
//     k-means finds the levels the look actually contains.
//  4. Haar wavelet edit: orthonormal Haar decomposition of the
//     ordered present values, soft/hard thresholding of the
//     detail coefficients (denoise), approximation-only or
//     detail-only reconstruction. Prog18 smoothing blurs every
//     fixture; wavelet thresholding removes small detail while
//     keeping real edges intact.
//  5. Halton low-discrepancy sequence: radical-inverse values
//     that fill 0..1 evenly at any prefix length (unlike prog18
//     noise, which is coherent, or prog8 randomise, which
//     clumps), with a star-discrepancy estimate and a 2-D mode
//     writing two attributes from consecutive prime bases.
//
// Self-contained C++20, no AI, demo/virtual values only:
// nothing here transmits anywhere. Desk edits delegate to
// prog21/prog14, so they stay blind-aware, park-aware,
// lock-aware, profile-aware, shaped, provenance-recorded and
// one undo step where they touch programmer values.
// Resolution delegates to prog21 unchanged (the prog7 safety
// interlocks still run last).
#include "lumen/prog21/prog21.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog22 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog21's report unchanged.
struct EditReport22 {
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

// ============================================================ Voronoi fields
struct VoronoiSeed {
    double x = 0.5;      // normalised grid position 0..1
    double y = 0.5;
    double level = 1.0;  // value this territory carries, 0..1
    double weight = 1.0; // 0.1..10; >1 expands the territory
    bool operator==(const VoronoiSeed&) const = default;
};
struct VoronoiLayout {
    int id = 0;                 // > 0
    std::string name;           // unique, case-insensitive
    std::vector<VoronoiSeed> seeds;  // 1..64
    bool locked = false;
    std::string notes;
    bool operator==(const VoronoiLayout&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Trim name, clamp seed coords/levels to 0..1, weights 0.1..10,
// drop non-finite seeds, cap at 64 seeds.
VoronoiLayout sanitiseLayout(VoronoiLayout layout);

class VoronoiBook {
public:
    bool add(VoronoiLayout layout, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);
    bool rename(int id, std::string name);
    bool duplicate(int id, int newId, std::string name);
    bool setLocked(int id, bool locked);
    // Append / remove one seed; locked refuses unless force.
    bool addSeed(int id, VoronoiSeed seed, bool force = false);
    bool removeSeed(int id, std::size_t index, bool force = false);
    void clear() { layouts_.clear(); }
    [[nodiscard]] const VoronoiLayout* find(int id) const;
    [[nodiscard]] const VoronoiLayout* findByName(
        const std::string& name) const;
    [[nodiscard]] std::vector<VoronoiLayout> list() const;  // by id
    [[nodiscard]] std::vector<VoronoiLayout> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return layouts_.size(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    // Seeded layouts (corners / triad / centre ring / diagonal).
    std::size_t useStarterLayouts(bool replace = false);
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] const std::map<int, VoronoiLayout>& all() const {
        return layouts_;
    }
    void setAll(std::map<int, VoronoiLayout> layouts);
private:
    std::map<int, VoronoiLayout> layouts_;
    VoronoiLayout* findMut(int id);
    bool prepare(VoronoiLayout& layout, bool replace, bool force) const;
};

enum class DistanceMetric { Euclidean, Manhattan, Chebyshev };
std::string distanceMetricName(DistanceMetric m);
std::optional<DistanceMetric> distanceMetricFromName(const std::string& name);
double distanceBetween(DistanceMetric metric, double x1, double y1,
                       double x2, double y2);

struct VoronoiSpec {
    int columns = 4;  // selection grid width, >= 1
    DistanceMetric metric = DistanceMetric::Euclidean;
    double falloff = 0.0;      // >= 0; exp(-falloff * distance)
    double background = 0.0;   // level distance attenuates toward
    double borderWidth = 0.0;  // >= 0; d2-d1 below this = border
    double borderLevel = 0.0;  // value written on border fixtures
    bool operator==(const VoronoiSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct VoronoiPlan {
    ValueMap values;
    std::map<FixtureId, std::size_t> owner;  // fixture -> seed index
    std::vector<std::size_t> seedCounts;     // fixtures per seed
    std::size_t borderCount = 0;
    double meanValue = 0.0;
};
// Fixture i sits at grid (i mod columns, i / columns), mapped to
// normalised 0..1 (a single column/row sits at 0.5). Effective
// distance is metric distance / seed weight; the nearest seed
// wins (ties: lowest seed index) and writes
// background + (level-background) * exp(-falloff * rawDistance).
// With borderWidth > 0 and a second seed whose effective
// distance is within borderWidth of the winner, borderLevel is
// written instead. An empty seed list yields an empty plan.
VoronoiPlan planVoronoi(const std::vector<FixtureId>& fixtures,
                        const std::string& attribute,
                        const VoronoiLayout& layout,
                        const VoronoiSpec& spec = {});

// ======================================================== cellular automaton
enum class AutomatonMode { Elementary, LifeLike };
std::string automatonModeName(AutomatonMode m);
std::optional<AutomatonMode> automatonModeFromName(const std::string& name);
enum class AutomatonSeed { FromCurrent, Centre };
std::string automatonSeedName(AutomatonSeed s);
std::optional<AutomatonSeed> automatonSeedFromName(const std::string& name);

// One elementary step: next[i] is bit (left*4 + centre*2 + right)
// of rule. Dead edges unless wrap (a 1-cell row wraps onto
// itself three times).
std::vector<bool> elementaryStep(const std::vector<bool>& row, int rule,
                                 bool wrap);
// One Life-like step over a row-major grid (size must be a
// multiple of columns). birthMask/surviveMask bit n = a dead /
// live cell with n live Moore neighbours is born / survives.
std::vector<bool> lifeStep(const std::vector<bool>& grid, int columns,
                           int birthMask, int surviveMask, bool wrap);
// Parse "B3/S23" (case-insensitive, digits 0..8, either order)
// into {birthMask, surviveMask}; nullopt when malformed.
std::optional<std::pair<int, int>> parseLifeRule(const std::string& text);
std::string lifeRuleString(int birthMask, int surviveMask);

struct AutomatonSpec {
    AutomatonMode mode = AutomatonMode::LifeLike;
    int rule = 30;          // elementary rule 0..255
    int birthMask = 1 << 3;             // B3
    int surviveMask = (1 << 2) | (1 << 3);  // S23
    int columns = 8;        // Life grid width, >= 1
    int generations = 1;    // 0..256 steps to evolve
    bool wrap = true;       // toroidal edges vs dead edges
    AutomatonSeed seed = AutomatonSeed::FromCurrent;
    double threshold = 0.5; // current value >= threshold = alive
    double onLevel = 1.0;
    double offLevel = 0.0;
    bool operator==(const AutomatonSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct AutomatonPlan {
    ValueMap values;
    std::vector<FixtureId> missing;  // FromCurrent, no value key
    std::vector<bool> finalState;    // per fixture, selection order
    std::size_t aliveBefore = 0;
    std::size_t aliveAfter = 0;
    std::size_t changed = 0;  // final state differs from initial
    int generationsRun = 0;   // stops early on a fixed point
    bool stable = false;      // final state is a fixed point
    bool extinct = false;     // nothing alive at the end
};
// Elementary mode treats the whole selection as one row; Life
// mode lays it out in spec.columns (cells past a short last row
// are absent/dead and get no value... every fixture still gets
// one: absent cells are only the padding past the selection).
// FromCurrent seeds alive = value >= threshold (missing = dead,
// reported); Centre seeds one live cell at the middle fixture
// (Life: middle of the grid). Every fixture is written on/off
// level. Evolution stops early when a generation repeats.
AutomatonPlan planAutomaton(const std::vector<FixtureId>& fixtures,
                            const std::string& attribute,
                            const ValueMap& current,
                            const AutomatonSpec& spec = {});

// ============================================================ k-means values
enum class KMeansInit { Quantile, FarthestPoint, SeededRandom };
std::string kMeansInitName(KMeansInit i);
std::optional<KMeansInit> kMeansInitFromName(const std::string& name);
enum class KMeansOutput { Centroid, RankScaled };
std::string kMeansOutputName(KMeansOutput o);
std::optional<KMeansOutput> kMeansOutputFromName(const std::string& name);

struct KMeansSpec {
    int k = 4;  // 1..32 clusters (clamped to present count)
    KMeansInit init = KMeansInit::Quantile;
    std::uint64_t seed = 1;  // SeededRandom only, deterministic
    int maxIterations = 100; // 1..500
    KMeansOutput output = KMeansOutput::Centroid;
    double lo = 0.0;  // RankScaled range (lowest centroid -> lo)
    double hi = 1.0;
    double amount = 1.0;  // 0..1 blend from current to cluster value
    bool operator==(const KMeansSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct KMeansPlan {
    ValueMap values;
    std::vector<FixtureId> missing;
    std::vector<double> centroids;  // sorted ascending
    std::map<FixtureId, std::size_t> assignment;  // -> centroid index
    std::vector<std::size_t> counts;
    double inertia = 0.0;  // sum of squared distances to centroid
    int iterations = 0;
    bool converged = false;
    std::size_t emptyClusters = 0;  // final clusters with no members
    double meanBefore = 0.0;
    double meanAfter = 0.0;
};
// Lloyd's algorithm on the present 1-D values. Empty clusters
// are re-seeded at the point farthest from its centroid.
// Centroids are sorted before reporting so cluster indices are
// stable. RankScaled maps centroid rank evenly over lo..hi
// (one cluster lands mid-range).
KMeansPlan planKMeans(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute,
                      const ValueMap& current, const KMeansSpec& spec = {});

// ============================================================== Haar wavelet
enum class HaarMode { Denoise, ApproximationOnly, DetailOnly };
std::string haarModeName(HaarMode m);
std::optional<HaarMode> haarModeFromName(const std::string& name);
enum class ThresholdKind { Soft, Hard };
std::string thresholdKindName(ThresholdKind t);
std::optional<ThresholdKind> thresholdKindFromName(const std::string& name);

// Orthonormal Haar transform. Input size must be a power of two
// (>= 2) and levels in 1..log2(size), else empty is returned.
// Layout: [approximation (size>>levels), coarsest details, ...,
// finest details]. haarInverse is the exact inverse.
std::vector<double> haarForward(const std::vector<double>& values,
                                int levels);
std::vector<double> haarInverse(const std::vector<double>& coefficients,
                                int levels);
double softThreshold(double value, double threshold);
double hardThreshold(double value, double threshold);

struct HaarSpec {
    int levels = 0;  // 0 = all levels the padded size allows
    HaarMode mode = HaarMode::Denoise;
    ThresholdKind thresholdKind = ThresholdKind::Soft;
    double threshold = 0.05;  // detail coefficients below this shrink
    double amount = 1.0;      // 0..1 blend from current to result
    bool operator==(const HaarSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct HaarPlan {
    ValueMap values;
    std::vector<FixtureId> missing;
    int levelsUsed = 0;
    std::size_t paddedSize = 0;  // next power of two >= present
    std::size_t zeroedCoefficients = 0;
    double energyBefore = 0.0;  // sum of squared coefficients
    double energyAfter = 0.0;
    std::size_t changed = 0;
    double maxDelta = 0.0;
};
// Present values (selection order) are edge-padded to a power
// of two, decomposed, edited per mode (Denoise thresholds the
// details; ApproximationOnly zeroes them; DetailOnly zeroes the
// approximation and keeps thresholded details), reconstructed,
// truncated back and clamped to 0..1.
HaarPlan planHaar(const std::vector<FixtureId>& fixtures,
                  const std::string& attribute, const ValueMap& current,
                  const HaarSpec& spec = {});

// ============================================================ Halton sequence
bool isPrime(int n);
int nextPrime(int n);  // smallest prime > n, 0 when n < 1
// Radical inverse of index (>= 1) in the given base (>= 2):
// reflect the base-b digits about the radix point. 0 when invalid.
double radicalInverse(std::uint64_t index, int base);
// count values: radicalInverse(start + i*stride, base).
std::vector<double> haltonSequence(std::size_t count, int base,
                                   std::uint64_t start = 1,
                                   std::uint64_t stride = 1);
// Star discrepancy of samples in 0..1 (0 = perfectly even);
// empty input reads 1.
double starDiscrepancy(std::vector<double> samples);

struct HaltonSpec {
    int base = 2;  // prime recommended (validate warns otherwise)
    std::uint64_t start = 1;   // first index, >= 1
    std::uint64_t stride = 1;  // index step, >= 1
    double phase = 0.0;  // added to each sample, wraps in 0..1
    double lo = 0.0;
    double hi = 1.0;
    bool reverse = false;  // walk the selection backwards
    bool operator==(const HaltonSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct HaltonPlan {
    ValueMap values;
    std::vector<double> samples;  // raw 0..1, selection order
    double discrepancy = 1.0;
    double mean = 0.0;
    double minSample = 0.0;
    double maxSample = 0.0;
};
// Fixture i (reversed on request) takes
// lo + (hi-lo) * fract(sample_i + phase).
HaltonPlan planHalton(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute,
                      const HaltonSpec& spec = {});
struct HaltonPairPlan {
    ValueMap values;  // both attributes merged
    std::vector<std::pair<double, double>> points;  // raw 0..1 pairs
    int secondBase = 0;
    double discrepancyA = 1.0;
    double discrepancyB = 1.0;
};
// 2-D Halton: attributeA from spec.base, attributeB from the
// next prime base, same indices/phase/range.
HaltonPairPlan planHaltonPair(const std::vector<FixtureId>& fixtures,
                              const std::string& attributeA,
                              const std::string& attributeB,
                              const HaltonSpec& spec = {});

// ----------------------------------------------------------------- facade
// Owns the prog21 desk plus the Voronoi book/spec and the
// automaton / k-means / Haar / Halton specs.
class Prog22Desk {
public:
    prog21::Prog21Desk prog21;
    VoronoiBook layouts;
    VoronoiSpec voronoi;
    AutomatonSpec automaton;
    KMeansSpec kmeans;
    HaarSpec haar;
    HaltonSpec halton;

    Prog22Desk() = default;

    EditReport22 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport22 applyValues(const ValueMap& values, bool merge = true);

    // Voronoi field over the selection (stored spec, layout by id).
    [[nodiscard]] VoronoiPlan previewVoronoi(const std::string& attribute,
                                             int layoutId) const;
    EditReport22 applyVoronoiSelection(const std::string& attribute,
                                       int layoutId);

    // Cellular automaton over the selection (stored spec).
    // Applying with FromCurrent seeding advances the automaton.
    [[nodiscard]] AutomatonPlan previewAutomaton(
        const std::string& attribute) const;
    EditReport22 applyAutomatonSelection(const std::string& attribute);

    // K-means clustering over the selection (stored spec).
    [[nodiscard]] KMeansPlan previewKMeans(
        const std::string& attribute) const;
    EditReport22 applyKMeansSelection(const std::string& attribute);

    // Haar wavelet edit over the selection (stored spec).
    [[nodiscard]] HaarPlan previewHaar(const std::string& attribute) const;
    EditReport22 applyHaarSelection(const std::string& attribute);

    // Halton sequence over the selection (stored spec), single
    // attribute or a 2-D pair.
    [[nodiscard]] HaltonPlan previewHalton(
        const std::string& attribute) const;
    EditReport22 applyHaltonSelection(const std::string& attribute);
    [[nodiscard]] HaltonPairPlan previewHaltonPair(
        const std::string& attributeA, const std::string& attributeB) const;
    EditReport22 applyHaltonPairSelection(const std::string& attributeA,
                                          const std::string& attributeB);

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog21.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog21.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog21.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog21.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    EditReport22 writePlan(const ValueMap& plan,
                           prog14::ProvenanceSource source,
                           const std::string& label, bool merge = true);
    [[nodiscard]] std::vector<FixtureId> selectionIds() const;
    [[nodiscard]] ValueMap activeValues() const;
};

} // namespace lumen::prog22
