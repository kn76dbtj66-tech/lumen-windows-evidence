#pragma once
// LUMEN prog18 — console programmer depth layer (depth 18).
//
// Five axes, deepened on top of prog17 (value layers / XY pads /
// formula spread / focus aiming / falloff edits) and everything
// below it (prog16 bitmaps/size masters/looks/watchdog/gangs,
// prog15 wheel slots/inhibits/phase/A-B/freeze, prog14 16-bit
// pairs/tracking/cells/provenance, prog13 relative offsets/cue
// parts/aliases/checks/mirrors, prog12 selection expressions/
// shaping/timing/statistics/tags, prog11 home values/value
// entry/snapshots/clone/query, prog10 channel functions/merge/
// recents/timing palettes/profiles, prog9 clipboard/filters/
// fixture sheet/preset links/locks, prog8 chasers/dependencies/
// reference index/fade planner/generative, prog7 timecode/
// macros/interlocks/recorder/merge, prog6 cue sheet/remap/
// calibration/audit/looks, prog5 worlds/transforms/knockout/
// morph/history, prog4 preset pools/groups/selection grid,
// prog3 encoder banks/presets/blind/fan-align, prog2 programmer
// desk/park/highlight):
//
//  1. Capability profiles: fixture-type profiles (the attribute
//     set a type actually has) with fixture assignments, a
//     supported / unsupported / unknown verdict per key, an
//     audit of a value map against the rig, supported-only
//     filtering, and common-attribute / coverage queries over a
//     selection. A lock (prog9) refuses an edit, a profile
//     (prog10) refuses an operator, shaping (prog12) maps a
//     value; capability says the parameter does not exist on
//     that fixture at all. Unassigned fixtures are "unknown",
//     never silently unsupported.
//  2. Distribution tools: histograms (bins, peak, empty bins,
//     entropy) plus rank equalisation (spread the existing
//     values evenly over a target range, ties share their
//     average rank), min-max normalisation onto a target range
//     and centre/ratio compression-expansion. Prog12 statistics
//     describe values (mean/median/outliers); these reshape
//     the distribution itself.
//  3. Neighbour smoothing: a discrete convolution (box /
//     triangle / gaussian kernel, radius, strength, iterations,
//     shrink/clamp/wrap/zero edges) over an ordered selection.
//     Prog17 falloff feathers one centre outward; smoothing
//     evens every fixture against its neighbours at once.
//  4. Noise fields: deterministic seeded value-noise (smooth
//     interpolated knots, optional octaves) and bounded random
//     walks, planned absolute or additive over a selection.
//     Prog8 generative randomise draws each fixture
//     independently; a noise field is spatially coherent —
//     neighbours land close, which is what organic looks need.
//  5. Attribute routing: one-shot copy of an attribute onto
//     another attribute and/or shifted fixtures (scale /
//     offset / invert, optional wrap), plus pairwise attribute
//     swap. Prog16 gangs and prog8 dependencies drive a slave
//     continuously; routing is a single planned write the
//     operator inspects before it lands.
//
// Self-contained C++20, no AI, demo/virtual values only:
// nothing here transmits anywhere. Desk edits delegate to
// prog17/prog14, so they stay blind-aware, park-aware,
// lock-aware, profile-aware, shaped, provenance-recorded and
// one undo step where they touch programmer values.
// Resolution delegates to prog17 unchanged (the prog7 safety
// interlocks still run last).
#include "lumen/prog17/prog17.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lumen::prog18 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog17's report unchanged.
struct EditReport18 {
    std::size_t applied = 0;
    std::size_t skippedParked = 0;
    std::size_t skippedLocked = 0;
    std::size_t skippedDenied = 0;  // active operator profile refused
    std::size_t skippedOther = 0;   // unsupported / missing / invalid
    std::size_t removed = 0;
    std::size_t shaped = 0;  // values moved by a prog12 shaping rule
    bool blind = false;
    [[nodiscard]] std::size_t skipped() const {
        return skippedParked + skippedLocked + skippedDenied + skippedOther;
    }
};

// ==================================================== capability profiles
enum class Support { Supported, Unsupported, Unknown };
std::string supportName(Support s);

struct FixtureTypeProfile {
    int id = 0;                // > 0
    std::string name;          // unique, case-insensitive
    std::set<std::string> attributes;  // normalised attribute names
    std::string manufacturer;  // free-form, may be empty
    std::string model;         // free-form, may be empty
    bool locked = false;       // refuses edit/remove without force
    std::string notes;
    bool operator==(const FixtureTypeProfile&) const = default;
    [[nodiscard]] bool supports(const std::string& attribute) const;
    [[nodiscard]] std::vector<std::string> validate() const;
};

struct CapabilityIssue {
    FixtureId fixture = 0;
    std::string attribute;
    std::string typeName;  // profile that lacks the attribute
    bool operator==(const CapabilityIssue&) const = default;
};
struct CapabilityAudit {
    std::vector<CapabilityIssue> unsupported;  // sorted fixture, attr
    std::set<FixtureId> unknownFixtures;       // no profile assigned
    std::size_t checked = 0;                   // keys examined
    std::size_t supported = 0;
    [[nodiscard]] bool clean() const { return unsupported.empty(); }
};

class CapabilityBook {
public:
    bool add(FixtureTypeProfile profile, bool replace = false,
             bool force = false);
    bool remove(int id, bool force = false);  // also drops assignments
    bool rename(int id, std::string name);
    bool duplicate(int id, int newId, std::string name);
    bool setAttributes(int id, std::set<std::string> attributes,
                       bool force = false);
    bool addAttribute(int id, const std::string& attribute,
                      bool force = false);
    bool removeAttribute(int id, const std::string& attribute,
                         bool force = false);
    bool setLocked(int id, bool locked);
    void clear() {
        profiles_.clear();
        assignments_.clear();
    }
    [[nodiscard]] const FixtureTypeProfile* find(int id) const;
    [[nodiscard]] const FixtureTypeProfile* findByName(
        const std::string& name) const;
    [[nodiscard]] std::vector<FixtureTypeProfile> list() const;  // by id
    [[nodiscard]] std::vector<FixtureTypeProfile> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return profiles_.size(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    // Seeded starting points (dimmer / LED wash / moving spot /
    // pixel bar). Existing ids/names are skipped unless replace.
    std::size_t useStarterProfiles(bool replace = false);

    // Fixture -> profile assignment. Assigning to a missing
    // profile or an invalid fixture is refused.
    bool assign(FixtureId fixture, int profileId);
    bool assignRange(const std::vector<FixtureId>& fixtures, int profileId);
    bool unassign(FixtureId fixture);
    [[nodiscard]] std::optional<int> typeOf(FixtureId fixture) const;
    [[nodiscard]] const FixtureTypeProfile* profileOf(
        FixtureId fixture) const;
    [[nodiscard]] std::vector<FixtureId> fixturesOfType(int profileId) const;
    [[nodiscard]] std::size_t assignmentCount() const {
        return assignments_.size();
    }

    [[nodiscard]] Support support(FixtureId fixture,
                                  const std::string& attribute) const;
    // Audit every key of `values` (sanitised first).
    [[nodiscard]] CapabilityAudit audit(const ValueMap& values) const;
    // Only the keys the rig supports; unknown-fixture keys are
    // kept when keepUnknown (the default), dropped otherwise.
    [[nodiscard]] ValueMap filterSupported(const ValueMap& values,
                                           bool keepUnknown = true) const;
    // Attributes every listed fixture supports. An unassigned
    // fixture supports nothing provable, so it empties the set.
    [[nodiscard]] std::set<std::string> commonAttributes(
        const std::vector<FixtureId>& fixtures) const;
    // Attribute -> how many listed fixtures support it
    // (unassigned fixtures count for nothing).
    [[nodiscard]] std::map<std::string, std::size_t> coverage(
        const std::vector<FixtureId>& fixtures) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, FixtureTypeProfile>& all() const {
        return profiles_;
    }
    [[nodiscard]] const std::map<FixtureId, int>& assignments() const {
        return assignments_;
    }
    void setAll(std::map<int, FixtureTypeProfile> profiles,
                std::map<FixtureId, int> assignments);
private:
    std::map<int, FixtureTypeProfile> profiles_;
    std::map<FixtureId, int> assignments_;
    FixtureTypeProfile* findMut(int id);
    bool prepare(FixtureTypeProfile& profile, bool replace,
                 bool force) const;
};

// ======================================================= distribution tools
struct Histogram {
    std::vector<std::size_t> bins;  // counts, low -> high
    std::size_t count = 0;          // finite values counted
    std::size_t ignored = 0;        // non-finite values skipped
    double min = 0.0, max = 0.0;    // of counted (clamped) values
    [[nodiscard]] std::size_t peakBin() const;   // first fullest bin
    [[nodiscard]] std::size_t emptyBins() const;
    // Shannon entropy of the bin distribution, in bits
    // (0 for empty / single-bin histograms).
    [[nodiscard]] double entropyBits() const;
};
// Values clamp to 0..1; bin i covers [i/bins, (i+1)/bins), the
// top bin also takes exactly 1. bins clamps to 1..256.
Histogram histogram(const std::vector<double>& values, std::size_t bins);
// One attribute across fixtures (all fixtures in the map when
// `fixtures` is empty; missing keys are simply not counted).
Histogram histogramAttribute(const ValueMap& values,
                             const std::string& attribute,
                             std::size_t bins,
                             const std::vector<FixtureId>& fixtures = {});

struct DistributionPlan {
    ValueMap values;                 // ready to write
    std::vector<FixtureId> missing;  // no current key: not planned
    double sourceMin = 0.0, sourceMax = 0.0;
};
// Rank equalisation: the k-th smallest of n present values maps
// to lo + (hi-lo)*k/(n-1); ties share their average rank, so
// equal inputs stay equal. One present value maps to the target
// midpoint. lo > hi inverts the spread.
DistributionPlan planEqualise(const std::vector<FixtureId>& fixtures,
                              const std::string& attribute,
                              const ValueMap& current, double lo = 0.0,
                              double hi = 1.0);
// Min-max normalisation onto [lo, hi]; a flat input (min == max)
// maps every present value to the target midpoint.
DistributionPlan planNormalise(const std::vector<FixtureId>& fixtures,
                               const std::string& attribute,
                               const ValueMap& current, double lo = 0.0,
                               double hi = 1.0);
// Dynamics around a centre: v' = centre + (v-centre)*ratio,
// clamped. ratio < 1 compresses, > 1 expands, 0 flattens.
DistributionPlan planCompress(const std::vector<FixtureId>& fixtures,
                              const std::string& attribute,
                              const ValueMap& current, double centre = 0.5,
                              double ratio = 0.5);

// ===================================================== neighbour smoothing
enum class SmoothKernel { Box, Triangle, Gaussian };
std::string smoothKernelName(SmoothKernel k);
std::optional<SmoothKernel> smoothKernelFromName(const std::string& name);
enum class EdgeMode {
    Shrink,  // renormalise over the in-range taps only
    Clamp,   // repeat the edge value outward
    Wrap,    // the sequence is a ring
    Zero     // out-of-range reads 0 (darkens edges)
};
std::string edgeModeName(EdgeMode m);
std::optional<EdgeMode> edgeModeFromName(const std::string& name);

struct SmoothSpec {
    SmoothKernel kernel = SmoothKernel::Triangle;
    int radius = 1;          // taps each side, 0..64 (0 = identity)
    double strength = 1.0;   // 0..1 blend toward the smoothed value
    int iterations = 1;      // 1..16 passes
    EdgeMode edge = EdgeMode::Shrink;
    bool operator==(const SmoothSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Normalised kernel taps for offsets -radius..+radius.
std::vector<double> kernelWeights(SmoothKernel kernel, int radius);
// Pure convolution; inputs clamp to 0..1, non-finite reads 0.
std::vector<double> smoothValues(const std::vector<double>& values,
                                 const SmoothSpec& spec);

struct SmoothPlan {
    ValueMap values;
    std::vector<FixtureId> missing;  // no current key: left out
};
// Smooth one attribute over the ordered fixtures that hold it
// (missing fixtures do not break the sequence, they are skipped
// and reported).
SmoothPlan planSmooth(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute,
                      const ValueMap& current, const SmoothSpec& spec);

// ============================================================ noise fields
enum class NoiseKind {
    ValueNoise,  // smooth interpolated random knots (+ octaves)
    RandomWalk   // bounded walk, reflected at the band edges
};
std::string noiseKindName(NoiseKind k);
std::optional<NoiseKind> noiseKindFromName(const std::string& name);
enum class NoiseApply {
    Absolute,  // field value replaces the current value
    Additive   // field deviation from offset adds to current
};
std::string noiseApplyName(NoiseApply a);
std::optional<NoiseApply> noiseApplyFromName(const std::string& name);

struct NoiseSpec {
    NoiseKind kind = NoiseKind::ValueNoise;
    std::uint64_t seed = 1;
    double offset = 0.5;      // field centre, 0..1
    double amplitude = 0.5;   // half-band around offset, 0..1
    double wavelength = 4.0;  // value-noise knot spacing, steps >= 1
    int octaves = 1;          // value-noise octaves, 1..4
    double persistence = 0.5; // per-octave amplitude falloff, 0..1
    double stepLimit = 0.1;   // random-walk max step, 0..1
    bool operator==(const NoiseSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Deterministic field of `count` values in 0..1 (own splitmix64
// hashing: same spec = same field on every platform). The band
// [offset-amplitude, offset+amplitude] clamps into 0..1.
std::vector<double> noiseField(std::size_t count, const NoiseSpec& spec);

struct NoisePlan {
    ValueMap values;
    std::vector<FixtureId> missing;  // additive with no current key
};
// Plan over an ordered fixture list (deduped). Absolute writes
// every fixture; additive needs a current key (missing ones are
// reported, not created).
NoisePlan planNoise(const std::vector<FixtureId>& fixtures,
                    const std::string& attribute, const NoiseSpec& spec,
                    NoiseApply apply = NoiseApply::Absolute,
                    const ValueMap& current = {});

// ======================================================== attribute routing
struct RouteSpec {
    std::string source;       // normalised, required
    std::string target;       // normalised, required
    int fixtureShift = 0;     // target = fixtures[i + shift]
    double scale = 1.0;       // -4..4
    double offset = 0.0;      // -1..1, added after scaling
    bool invert = false;      // 1 - v before scale/offset
    bool wrapShift = false;   // shifted index wraps around the list
    bool operator==(const RouteSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct RoutePlan {
    ValueMap values;
    std::vector<FixtureId> missingSource;  // source key absent
    std::vector<FixtureId> outOfRange;     // shift left the list
};
// v' = clamp01(scale * (invert ? 1-v : v) + offset). When two
// sources land on one target key the later source wins.
RoutePlan planRoute(const std::vector<FixtureId>& fixtures,
                    const ValueMap& current, const RouteSpec& spec);
// Convenience: same-fixture copy with scale/offset/invert.
RoutePlan planCopyAttribute(const std::vector<FixtureId>& fixtures,
                            const ValueMap& current,
                            const std::string& from, const std::string& to,
                            double scale = 1.0, double offset = 0.0,
                            bool invert = false);
struct SwapPlan {
    ValueMap values;
    std::vector<FixtureId> incomplete;  // only one side present
};
// Swap two attributes per fixture; fixtures holding only one of
// the pair are reported and left untouched (a swap never
// invents the missing side).
SwapPlan planSwapAttributes(const std::vector<FixtureId>& fixtures,
                            const ValueMap& current,
                            const std::string& attrA,
                            const std::string& attrB);

// ----------------------------------------------------------------- facade
// Owns the prog17 desk plus capability profiles and the current
// smooth / noise / route specs. Guarded edits delegate to
// prog14's applyValues (park / locks / profile / shaping /
// provenance), journal into the prog5 journal and are one undo
// step where they touch programmer values. Resolution delegates
// to prog17.
class Prog18Desk {
public:
    prog17::Prog17Desk prog17;
    CapabilityBook capabilities;
    SmoothSpec smooth;
    NoiseSpec noise;
    RouteSpec route;

    Prog18Desk() = default;

    EditReport18 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport18 applyValues(const ValueMap& values, bool merge = true);

    // Capabilities against the programmer: audit active values;
    // applySupported writes only the keys the rig supports
    // (unsupported keys count skippedOther, unknown-fixture keys
    // follow keepUnknown).
    [[nodiscard]] CapabilityAudit capabilityAudit() const;
    EditReport18 applySupported(const ValueMap& values,
                                bool keepUnknown = true, bool merge = true);
    [[nodiscard]] std::set<std::string> selectionCommonAttributes() const;

    // Distribution over the selection (active values).
    [[nodiscard]] Histogram selectionHistogram(const std::string& attribute,
                                               std::size_t bins = 10) const;
    EditReport18 equaliseSelection(const std::string& attribute,
                                   double lo = 0.0, double hi = 1.0);
    EditReport18 normaliseSelection(const std::string& attribute,
                                    double lo = 0.0, double hi = 1.0);
    EditReport18 compressSelection(const std::string& attribute,
                                   double centre = 0.5, double ratio = 0.5);

    // Smoothing over the selection with the stored spec.
    [[nodiscard]] SmoothPlan previewSmooth(
        const std::string& attribute) const;
    EditReport18 smoothSelection(const std::string& attribute);

    // Noise over the selection with the stored spec.
    [[nodiscard]] std::vector<double> previewNoise() const;
    EditReport18 applyNoiseSelection(
        const std::string& attribute,
        NoiseApply apply = NoiseApply::Absolute);

    // Routing over the selection: stored spec, an explicit
    // spec, a plain attribute copy, or a pairwise swap.
    EditReport18 routeSelection();
    EditReport18 routeSelection(const RouteSpec& spec);
    EditReport18 copyAttributeSelection(const std::string& from,
                                        const std::string& to,
                                        double scale = 1.0,
                                        double offset = 0.0,
                                        bool invert = false);
    EditReport18 swapSelection(const std::string& attrA,
                               const std::string& attrB);

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog17.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog17.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog17.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog17.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    EditReport18 writePlan(const ValueMap& plan,
                           prog14::ProvenanceSource source,
                           const std::string& label, bool merge = true);
    [[nodiscard]] std::vector<FixtureId> selectionIds() const;
    [[nodiscard]] ValueMap activeValues() const;
};

} // namespace lumen::prog18
