#pragma once
// LUMEN core3 fixture values: patched fixture bindings and sparse value
// sets -- the currency presets, cues, the programmer and AI intents trade
// in. A FixtureValueSet is "fixture 12 Dimmer = 80%, fixture 12 Pan = 50%"
// with no opinion about where it came from; this module owns manipulating
// such sets honestly (merge/diff/interpolate/remap/filter), resolving cue
// tracking through a cue list, persisting them as JSON, and writing them
// into virtual DMX frames through bindings. Pure logic, no Qt, no output.
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "lumen/core2/attribute_registry.hpp"
#include "lumen/core2/fixture_library.hpp" // ModeSpec / ChannelSpec
#include "lumen/core2/scaling.hpp"

namespace lumen::core3 {

// ------------------------------------------------------------- bindings
// One DMX channel occurrence of a patched fixture, pre-resolved against the
// registry so per-frame code never does string lookups or re-derives scales.
struct BoundChannel {
    std::string attribute; // canonical registry name
    int offset = 0;        // 0-based slot within the fixture footprint
    int bits = 8;
    double defaultNormalized = 0.0;
    std::optional<double> highlightNormalized{};
    bool constant = false; // fixed-value slot (mode select etc.)
    core2::scaling::ValueScale scale{}; // curve/invert/limit/physical pipeline
    [[nodiscard]] int byteWidth() const { return bits / 8; }
};

struct FixtureBinding {
    int fixtureId = 0;
    std::string name;
    int universe = 1;
    int address = 1; // 1..512, first slot
    std::vector<BoundChannel> channels; // DMX order, repeats allowed (pixels)

    [[nodiscard]] int footprint() const;
    [[nodiscard]] int lastAddress() const { return address + footprint() - 1; }
    [[nodiscard]] bool hasAttribute(const std::string& attribute) const;
    [[nodiscard]] const BoundChannel* firstChannel(const std::string& attribute) const;
    [[nodiscard]] std::vector<std::string> distinctAttributes() const; // first-seen order
    // Default for an attribute (first occurrence), nullopt if not present.
    [[nodiscard]] std::optional<double> defaultFor(const std::string& attribute) const;
};

struct BindingResult {
    bool ok = false;
    std::string error;
    FixtureBinding binding;
};

// Project a fixture-library mode onto a patch address. Strict: unknown
// attributes, bad bits, empty mode, address+footprint crossing 512 and
// non-positive ids/universes are errors (nothing half-bound is returned).
BindingResult makeBinding(int fixtureId, std::string name, int universe, int address,
                          const core2::ModeSpec& mode,
                          const core2::AttributeRegistry& registry);

// Cross-binding patch problems: duplicate fixture ids, overlapping
// footprints in a universe, out-of-range addresses. Empty = clean patch.
std::vector<std::string> validateBindings(const std::vector<FixtureBinding>& bindings);

// ------------------------------------------------------------ value sets
struct ValueEntry {
    int fixtureId = 0;
    std::string attribute; // canonical (or as supplied, if never canonicalized)
    double value = 0.0;    // normalized 0..1
    bool operator==(const ValueEntry&) const = default;
};

class FixtureValueSet {
public:
    // Values are clamped to 0..1, NaN -> 0. Builtin attributes are
    // canonicalized (aliases included), so set(1,"red",..) then
    // set(1,"ColorAdd_R",..) updates one entry stored as "ColorAdd_R";
    // unknown/custom attributes keep their supplied spelling. False only
    // for fixtureId <= 0 or an empty attribute name.
    bool set(int fixtureId, const std::string& attribute, double value);
    [[nodiscard]] std::optional<double> get(int fixtureId,
                                            const std::string& attribute) const;
    [[nodiscard]] bool has(int fixtureId, const std::string& attribute) const {
        return get(fixtureId, attribute).has_value();
    }
    bool release(int fixtureId, const std::string& attribute);
    int releaseFixture(int fixtureId);          // entries removed
    int releaseAttribute(const std::string& attribute); // across fixtures
    void clear() { entries_.clear(); }
    [[nodiscard]] std::size_t size() const { return entries_.size(); }
    [[nodiscard]] bool empty() const { return entries_.empty(); }
    [[nodiscard]] std::vector<ValueEntry> entries() const; // fixture, then attribute key
    [[nodiscard]] std::vector<int> fixtures() const;       // sorted, unique
    [[nodiscard]] std::vector<std::string> attributesFor(int fixtureId) const;

    // Merge `other` into this set. With a registry, each attribute uses its
    // own HTP/LTP behaviour (Dimmer/colour-add stack, Pan takes latest);
    // the forced-mode overload applies one rule to everything. Entries only
    // in `other` are adopted either way.
    void mergeFrom(const FixtureValueSet& other, const core2::AttributeRegistry& registry);
    void mergeFrom(const FixtureValueSet& other, core2::MergeMode forced);

    // Subsets (new sets; *this unchanged).
    [[nodiscard]] FixtureValueSet subsetFixtures(const std::set<int>& fixtureIds) const;
    [[nodiscard]] FixtureValueSet subsetAttributes(
        const std::set<std::string>& attributes) const; // spelling-insensitive
    [[nodiscard]] FixtureValueSet subsetFamily(
        core2::AttributeFamily family, const core2::AttributeRegistry& registry) const;

    // Transforms in place; each returns entries changed. Family-scoped
    // variants need the registry to know what belongs where.
    int scaleAll(double factor); // value *= factor, clamped (intensity rides)
    int offsetAll(double delta); // clamped; bipolar attributes included as-is
    int invertAll();             // value = 1 - value
    int scaleFamily(double factor, core2::AttributeFamily family,
                    const core2::AttributeRegistry& registry);

    // Fixture-id surgery for clone/swap/substitution workflows.
    // remap: ids not in the map are dropped unless keepUnmapped.
    [[nodiscard]] FixtureValueSet remapped(const std::map<int, int>& idMap,
                                           bool keepUnmapped = false) const;
    int copyFixtureValues(int sourceId, int destId); // overwrites dest entries
    void swapFixtureValues(int a, int b);

    [[nodiscard]] bool equals(const FixtureValueSet& other, double epsilon = 1e-9) const;

    // JSON: {"format":"lumen-core3-values/1","values":[{fixture,attribute,value}]}
    // Import is atomic and strict (unknown format, out-of-range value,
    // duplicate entry or bad fixture id reject the whole file).
    [[nodiscard]] std::string toJson(bool pretty = false) const;
    static bool fromJson(const std::string& text, FixtureValueSet& out, std::string& error);

private:
    // (fixtureId, attributeKey) -> entry; ordered map = deterministic output.
    std::map<std::pair<int, std::string>, ValueEntry> entries_;
};

struct ValueChange {
    int fixtureId = 0;
    std::string attribute;
    std::optional<double> before; // nullopt = absent on that side
    std::optional<double> after;
};
// What changed from `before` to `after` (epsilon-insensitive), sorted.
std::vector<ValueChange> diffValueSets(const FixtureValueSet& before,
                                       const FixtureValueSet& after,
                                       double epsilon = 1e-9);

enum class MissingPolicy {
    HoldStart, // entry only in `a` keeps a's value across the fade
    HoldEnd,   // entry only in `b` is present at full b value from t=0
    Zero,      // missing side counts as 0 (fade in/out from black/home-ish)
    Drop       // only entries present in both survive
};
// Crossfade two sets at t (clamped 0..1, optional easing curve on t).
FixtureValueSet interpolateValueSets(const FixtureValueSet& a, const FixtureValueSet& b,
                                     double t,
                                     MissingPolicy missing = MissingPolicy::Zero,
                                     const core2::scaling::CurveSpec& curve = {});

// Problems a value set has against a patch: unknown fixture, attribute the
// fixture does not have. Empty = every entry lands somewhere real.
std::vector<std::string> validateValueSet(const FixtureValueSet& values,
                                          const std::vector<FixtureBinding>& bindings);

// ------------------------------------------------- home / highlight / locate
// Default ("home") values for every distinct attribute of a fixture;
// highlight = per-channel highlight value where defined, else home with
// intensity forced full; locate = home + Dimmer/Shutter full, Strobe off,
// Pan/Tilt centred -- the "find this fixture" look, derived from the
// binding + registry rather than hard-coded per fixture type.
FixtureValueSet homeValues(const FixtureBinding& binding);
FixtureValueSet highlightValues(const FixtureBinding& binding,
                                const core2::AttributeRegistry& registry);
FixtureValueSet locateValues(const FixtureBinding& binding,
                             const core2::AttributeRegistry& registry);

// ------------------------------------------------------------ cue tracking
struct CueValues {
    std::string name;
    FixtureValueSet values; // only what this cue explicitly stores
    bool block = false;     // block cue: tracking stops, unstored = default
    double fadeSeconds = 0.0;
};

// Resolved look at cue `index`: values track forward from earlier cues
// until changed or a block cue resets the slate. Out-of-range index
// returns an empty set.
FixtureValueSet resolveTracked(const std::vector<CueValues>& cues, std::size_t index);
// Entries whose resolved value actually changes when stepping into cue
// `index` (vs the previous cue's resolved look; cue 0 diffs against empty).
std::vector<ValueChange> trackedChanges(const std::vector<CueValues>& cues,
                                        std::size_t index, double epsilon = 1e-9);
// Provenance: index of the cue that last explicitly set fixture/attribute
// at or before `index`, respecting block cues; -1 = never set (default).
int valueOriginCue(const std::vector<CueValues>& cues, std::size_t index, int fixtureId,
                   const std::string& attribute);

// ------------------------------------------------------------ frame writing
struct FrameWriteReport {
    int fixturesWritten = 0;
    int channelsWritten = 0; // DMX slots written (multi-byte counts per slot)
    int entriesSkipped = 0;  // value entries with no matching binding/attribute
    bool clean() const { return entriesSkipped == 0; }
};
// Write values into virtual universe frames (created on demand in the map).
// Every bound channel of every binding is written: the set's value when
// present, the channel default otherwise (writeDefaults=false leaves
// unstored channels untouched in the frame instead). Constant channels
// always write their default. Multi-byte attributes encode coarse-first
// through the channel's ValueScale. No physical output, ever.
FrameWriteReport writeValueSetToFrames(
    const FixtureValueSet& values, const std::vector<FixtureBinding>& bindings,
    std::map<int, std::array<std::uint8_t, 512>>& frames, bool writeDefaults = true);

} // namespace lumen::core3
