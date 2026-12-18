#pragma once
// LUMEN core3 attribute engine: live attribute values for patched fixtures,
// merged across sources (programmer / playback / effects / AI intents) with
// fades, exactly the layer between "someone wants fixture 12 at 80%" and
// the DMX merge engine. Pure logic, deterministic virtual clock, no Qt, no
// hardware output (demo mode): output goes to virtual frames / value sets.
//
// Model:
//  * Fixtures are FixtureBindings (fixture_values.hpp); attributes are
//    interned to small integer ids from the registry, so the hot paths
//    never compare strings. Setting an attribute a fixture does not have
//    is an error, never a silent no-op.
//  * Each (fixture, attribute) cell holds one contribution per source.
//    Merging follows the registry: HTP attributes (Dimmer, colour-add)
//    take the highest contribution, LTP attributes take the contribution
//    from the highest-priority source, latest write winning ties. With no
//    contribution the fixture default ("home") shows through.
//  * Fades are per contribution (delay + duration + easing curve) on a
//    virtual clock advanced by tick(dt). A fading-in contribution starts
//    from the current merged value, so takeovers do not jump. Releasing
//    with a fade fades toward the value the remaining sources would
//    produce, then removes the contribution -- no jump at the end either.
//  * Master section: grand master / blackout / highlight / park act on
//    intensity at output time only; requested values are untouched, so
//    releasing blackout restores the look exactly. Grand master applies
//    to Dimmer, or to the colour-add components of fixtures with no
//    dimmer channel (LED pars), never to Pan/Tilt/etc.
//  * Provenance: explain() names the winning source, its priority, fade
//    state and every competing contribution -- the AI/explainability hook.
//    AI applies values through the same set()/recall() intents as any
//    source (validated, releasable), never a back door.
//  * tick() reports exactly which attributes changed (reused buffer), so
//    downstream DMX writing touches only dirty fixtures.
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "lumen/core2/attribute_registry.hpp"
#include "lumen/core2/scaling.hpp"
#include "lumen/core3/fixture_values.hpp"

namespace lumen::core3 {

using Result = core2::Result;

struct SourceInfo {
    int id = -1;
    std::string name;
    int priority = 0;
    bool enabled = true;
    std::size_t contributions = 0;
};

struct FadeSpec {
    double seconds = 0.0; // 0 = snap
    double delaySeconds = 0.0;
    core2::scaling::CurveSpec curve{}; // easing applied to fade progress
};

struct ChangedValue {
    int fixtureId = 0;
    std::string attribute;
    double value = 0.0;    // merged requested value after the tick
    double previous = 0.0; // merged requested value before the tick
};

struct ContributionInfo {
    std::string source;
    int priority = 0;
    double value = 0.0;
    double target = 0.0;
    bool fading = false;
    bool releasing = false;
    bool winner = false;
};

struct Explanation {
    bool known = false; // fixture + attribute exist
    int fixtureId = 0;
    std::string attribute;
    double requested = 0.0; // merged, before master section
    double output = 0.0;    // after grand master/blackout/highlight/park
    double defaultValue = 0.0;
    core2::MergeMode merge = core2::MergeMode::Ltp;
    std::string winnerSource; // empty = default showing through
    bool parked = false;
    bool highlighted = false;
    bool blackout = false;
    double grandMaster = 1.0;
    std::vector<ContributionInfo> contributions;
    std::string text; // one-line human explanation
};

struct AttributeEngineStats {
    std::size_t fixtures = 0;
    std::size_t sources = 0;
    std::size_t cells = 0;         // (fixture, attribute) with contributions
    std::size_t contributions = 0;
    std::size_t activeFades = 0;
    std::uint64_t sets = 0;
    std::uint64_t releases = 0;
    std::uint64_t ticks = 0;
    std::uint64_t changedTotal = 0;
    double timeSeconds = 0.0;
};

class AttributeEngine {
public:
    explicit AttributeEngine(core2::AttributeRegistry registry);

    // ---- fixtures ----------------------------------------------------------
    // Rejects duplicate ids and (unless allowOverlap) footprint overlaps.
    Result addFixture(FixtureBinding binding, bool allowOverlap = false);
    bool removeFixture(int fixtureId); // also drops its contributions/park
    [[nodiscard]] const FixtureBinding* fixture(int fixtureId) const;
    [[nodiscard]] std::vector<int> fixtureIds() const;
    [[nodiscard]] std::size_t fixtureCount() const { return fixtures_.size(); }

    // ---- sources -------------------------------------------------------------
    int addSource(const std::string& name, int priority = 0); // -1 dup/empty
    bool removeSource(int sourceId);                           // drops contributions
    [[nodiscard]] int sourceId(const std::string& name) const;
    [[nodiscard]] std::vector<SourceInfo> sources() const;
    bool setSourcePriority(int sourceId, int priority);
    bool setSourceEnabled(int sourceId, bool enabled);

    // ---- setting values ------------------------------------------------------
    // All setters validate fixture/attribute/source and change nothing on
    // error. Values clamp 0..1 (NaN -> 0); wrap attributes wrap instead.
    Result set(int sourceId, int fixtureId, const std::string& attribute, double value,
               const FadeSpec& fade = {});
    // Same attribute/value across a selection; atomic (all or nothing).
    Result setMany(int sourceId, std::span<const int> fixtureIds,
                   const std::string& attribute, double value, const FadeSpec& fade = {});
    // Apply a whole value set (preset/cue recall); atomic.
    Result recall(int sourceId, const FixtureValueSet& values, const FadeSpec& fade = {});
    // Encoder-style relative move of this source's contribution (starting
    // from its current value, else the merged value). Bipolar/wrap rules
    // come from the registry. Returns the new contribution value.
    std::optional<double> adjust(int sourceId, int fixtureId, const std::string& attribute,
                                 double deltaNormalized);
    std::optional<double> encoder(int sourceId, int fixtureId,
                                  const std::string& attribute, int steps, bool fine = false,
                                  double multiplier = 1.0);

    Result release(int sourceId, int fixtureId, const std::string& attribute,
                   const FadeSpec& fade = {});
    int releaseSource(int sourceId, const FadeSpec& fade = {}); // contributions released
    int releaseFixture(int sourceId, int fixtureId, const FadeSpec& fade = {});
    int releaseAttribute(int sourceId, const std::string& attribute,
                         const FadeSpec& fade = {});
    void clearAll(const FadeSpec& fade = {}); // every source, every fixture

    // Home / locate as ordinary source intents (undoable by releasing).
    Result home(int sourceId, std::span<const int> fixtureIds, const FadeSpec& fade = {});
    Result locate(int sourceId, std::span<const int> fixtureIds, const FadeSpec& fade = {});
    // Copy/swap the merged look between fixtures into a source.
    Result copyValues(int sourceId, int fromFixture, int toFixture,
                      const FadeSpec& fade = {});
    Result swapValues(int sourceId, int fixtureA, int fixtureB, const FadeSpec& fade = {});

    // ---- clock / fades ---------------------------------------------------------
    // Advance fades by dt (negative ignored). Returns changed attributes
    // since the previous tick (buffer reused; valid until the next tick or
    // mutation). Instant sets between ticks are reported by the next tick.
    std::span<const ChangedValue> tick(double dtSeconds);
    [[nodiscard]] double now() const { return time_; }
    [[nodiscard]] bool anyFading() const;

    // ---- reading ----------------------------------------------------------------
    // Merged requested value; nullopt for unknown fixture/attribute.
    [[nodiscard]] std::optional<double> value(int fixtureId,
                                              const std::string& attribute) const;
    // After master section (grand master/blackout/highlight/park).
    [[nodiscard]] std::optional<double> outputValue(int fixtureId,
                                                    const std::string& attribute) const;
    [[nodiscard]] bool isTouched(int fixtureId, const std::string& attribute) const;
    [[nodiscard]] Explanation explain(int fixtureId, const std::string& attribute) const;
    // Snapshot the merged look. touchedOnly=false includes defaults for
    // every attribute of every (selected) fixture: a full "store look".
    [[nodiscard]] FixtureValueSet capture(bool touchedOnly = true,
                                          std::span<const int> fixtureIds = {}) const;

    // ---- master section ------------------------------------------------------------
    void setGrandMaster(double v01);
    [[nodiscard]] double grandMaster() const { return grandMaster_; }
    void setBlackout(bool on) { blackout_ = on; }
    [[nodiscard]] bool blackout() const { return blackout_; }
    // Highlight: selected fixture's intensity full, others' intensity out
    // (output only). nullopt clears.
    void setHighlight(std::optional<int> fixtureId) { highlight_ = fixtureId; }
    [[nodiscard]] std::optional<int> highlight() const { return highlight_; }
    // Park freezes a fixture's output at its current merged look.
    Result park(int fixtureId);
    bool unpark(int fixtureId);
    [[nodiscard]] bool isParked(int fixtureId) const;

    // ---- virtual frame output -------------------------------------------------------
    // Write one universe's fixtures into a 512-slot frame (defaults for
    // untouched channels, master section applied, coarse-first encoding).
    FrameWriteReport writeUniverse(int universe,
                                   std::array<std::uint8_t, 512>& frame) const;
    FrameWriteReport writeAllFrames(
        std::map<int, std::array<std::uint8_t, 512>>& frames) const;

    [[nodiscard]] AttributeEngineStats stats() const;
    [[nodiscard]] const core2::AttributeRegistry& registry() const { return registry_; }

private:
    struct Contribution {
        int sourceId = -1;
        double value = 0.0;
        double startValue = 0.0;
        double target = 0.0;
        double delayRemaining = 0.0;
        double fadeDuration = 0.0;
        double fadeElapsed = 0.0;
        core2::scaling::CurveSpec curve{};
        bool releasing = false;
        std::uint64_t seq = 0;
        [[nodiscard]] bool fading() const {
            return delayRemaining > 0.0 || fadeElapsed < fadeDuration;
        }
    };
    struct Cell {
        int fixtureIndex = -1;
        int attributeId = -1;
        double defaultValue = 0.0;
        double merged = 0.0;      // cached merged requested value
        double lastReported = 0.0; // merged value as of last tick
        bool reported = false;     // lastReported is meaningful
        std::vector<Contribution> contributions;
    };
    struct FixtureState {
        FixtureBinding binding;
        bool hasDimmer = false;
        bool parked = false;
        std::map<std::string, double> parkedValues; // attribute -> merged at park
    };
    struct SourceState {
        int id = -1;
        std::string name;
        int priority = 0;
        bool enabled = true;
    };

    [[nodiscard]] int fixtureIndex(int fixtureId) const;
    [[nodiscard]] int attributeId(const std::string& attribute) const; // -1 unknown
    [[nodiscard]] const SourceState* source(int sourceId) const;
    Cell* cellFor(int fixtureIdx, int attrId, bool create);
    [[nodiscard]] const Cell* cellFor(int fixtureIdx, int attrId) const;
    // Merged value of a cell, optionally ignoring one source (release fade
    // target) and reporting the winning contribution index.
    [[nodiscard]] double mergeCell(const Cell& cell, int ignoreSourceId = -1,
                                   int* winnerIndex = nullptr) const;
    void refreshCell(Cell& cell);
    Result setInternal(int sourceId, int fixtureIdx, int attrId, double value,
                       const FadeSpec& fade);
    [[nodiscard]] double applyMaster(const FixtureState& fixture,
                                     const std::string& attribute, double requested) const;
    [[nodiscard]] bool masterApplies(const FixtureState& fixture,
                                     const std::string& attribute) const;

    core2::AttributeRegistry registry_;
    std::vector<core2::AttributeDef> attributeDefs_; // id = index
    std::unordered_map<std::string, int> attributeIds_; // lookup key -> id
    std::vector<FixtureState> fixtures_;
    std::vector<SourceState> sources_;
    int nextSourceId_ = 1;
    // key: (fixtureIndex << 32) | attributeId
    std::unordered_map<std::uint64_t, Cell> cells_;
    std::vector<ChangedValue> changed_;
    double time_ = 0.0;
    std::uint64_t seq_ = 0;
    double grandMaster_ = 1.0;
    bool blackout_ = false;
    std::optional<int> highlight_{};
    AttributeEngineStats counters_{};
};

} // namespace lumen::core3
