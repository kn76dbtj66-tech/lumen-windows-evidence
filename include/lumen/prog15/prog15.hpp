#pragma once
// LUMEN prog15 — console programmer depth layer (depth 15).
//
// Five axes, deepened on top of prog14 (16-bit coarse/fine pairs /
// tracking preview / selection step-through / sub-fixture cells /
// value provenance), prog13 (relative offsets / cue parts /
// fixture aliases / programmer checks / mirror pairs), prog12
// (selection expressions / value shaping / timing distribution /
// statistics / fixture tags), prog11 (home values / operator
// value entry / snapshots+diff / clone-move-swap-shift / query),
// prog10 (channel functions / HTP-LTP merge / recents / timing
// palettes / operator profiles), prog9 (clipboard / filters /
// fixture sheet / preset links / locks), prog8 (chasers /
// dependencies / reference index / fade planner / generative
// tools), prog7 (timecode / macros / interlocks / recorder /
// merge), prog6 (cue sheet / remap / calibration / audit /
// looks), prog5 (worlds / transforms / knockout / morph /
// history), prog4 (preset pools / groups / selection grid),
// prog3 (encoder banks / presets / blind / fan-align) and prog2
// (programmer desk / park / highlight / store modes):
//
//  1. Wheel slots: named discrete positions on one attribute
//     (gobo / colour-wheel slots) with a centre and an optional
//     width, nearest/containing lookup, next/previous stepping
//     and snap-to-slot. Prog10 channel functions name value
//     *ranges* ("strobe"); a slot is a position you step to and
//     land exactly on, per wheel, in wheel order.
//  2. Inhibit submasters: named level scalers over a fixture set
//     (one attribute, or every attribute) that preview scaled
//     values and can be baked into the programmer through the
//     guarded path. Playback masters scale output; this is the
//     programmer-side preview/bake, so nothing here reaches
//     output until the operator bakes it.
//  3. Phase + tap tempo: per-fixture phase offsets (in cycles)
//     distributed over a selection (linear / wings / blocks /
//     seeded random), a tap-tempo estimator (median interval,
//     gap reset), and waveform value plans at a beat position.
//     Fx modules run effects; this assigns the phase spread in
//     the programmer and writes one beat's values on demand.
//  4. A/B compare: two captured programmer states with diff
//     (only-A / only-B / changed, max/mean delta), swap, and a
//     blend plan between them (union or intersection). Prog11
//     snapshots are a named library and prog5 morph is a preset
//     timeline; A/B is the live two-state compare an operator
//     flips between while building a look.
//  5. Frozen values: keys pinned to a captured value with a
//     drift report against the current programmer and a guarded
//     re-assert write. Prog9 locks refuse edits; a freeze lets
//     edits happen, shows what drifted, and puts the pinned
//     value back in one undo step.
//
// Self-contained C++20, no AI, demo/virtual values only: nothing
// here transmits anywhere. Desk edits delegate to prog14, so
// they stay blind-aware, park-aware, lock-aware, profile-aware,
// shaped, provenance-recorded and one undo step where they touch
// programmer values. Resolution delegates to prog14 unchanged
// (the prog7 safety interlocks still run last).
#include "lumen/prog14/prog14.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog15 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog14's report unchanged.
struct EditReport15 {
    std::size_t applied = 0;
    std::size_t skippedParked = 0;
    std::size_t skippedLocked = 0;
    std::size_t skippedDenied = 0;  // active operator profile refused
    std::size_t skippedOther = 0;   // no entry / invalid input / ...
    std::size_t removed = 0;
    std::size_t shaped = 0;  // values moved by a prog12 shaping rule
    bool blind = false;
    [[nodiscard]] std::size_t skipped() const {
        return skippedParked + skippedLocked + skippedDenied + skippedOther;
    }
};

// ========================================================== wheel slots
// One discrete position on an attribute. `width` 0 = a point
// slot; width > 0 means values within width/2 of the centre are
// "in" the slot (a real wheel slot spans a DMX range).
struct WheelSlot {
    std::string attribute;  // normalised
    std::string name;       // unique per attribute, case-insensitive
    double center = 0.0;    // 0..1
    double width = 0.0;     // 0..1
    std::string notes;
    bool operator==(const WheelSlot&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

class SlotBook {
public:
    // Add a slot (kept in centre order). A name clash on the same
    // attribute is refused unless replace.
    bool add(WheelSlot slot, bool replace = false);
    bool add(const std::string& attribute, const std::string& name,
             double center, double width = 0.0, bool replace = false);
    bool remove(const std::string& attribute, const std::string& name);
    bool rename(const std::string& attribute, const std::string& name,
                std::string newName);
    std::size_t clearAttribute(const std::string& attribute);
    void clear() { slots_.clear(); }
    [[nodiscard]] const WheelSlot* find(const std::string& attribute,
                                        const std::string& name) const;
    [[nodiscard]] std::vector<WheelSlot> list(
        const std::string& attribute) const;  // centre order
    [[nodiscard]] std::vector<std::string> attributes() const;
    [[nodiscard]] std::vector<WheelSlot> search(
        const std::string& needle) const;  // name/attribute/notes
    [[nodiscard]] std::size_t size() const;  // slots on all attributes
    // Seed a wheel: n named slots evenly spaced, centres at
    // (i+0.5)/n with width 1/n. Existing slots on the attribute
    // are replaced. Returns slots created (0 for bad input).
    std::size_t useEvenWheel(const std::string& attribute,
                             const std::vector<std::string>& names);

    // Slot whose width contains `value` (narrowest wins on
    // overlap), else nullopt. Point slots contain only their
    // exact centre (within 1e-9).
    [[nodiscard]] std::optional<WheelSlot> slotAt(
        const std::string& attribute, double value) const;
    // Closest centre; ties go to the lower centre.
    [[nodiscard]] std::optional<WheelSlot> nearest(
        const std::string& attribute, double value) const;
    // Next slot centre strictly past `value` in `direction`
    // (+1/-1; 0 is invalid). With wrap, stepping off an end
    // lands on the opposite end; without, nullopt.
    [[nodiscard]] std::optional<WheelSlot> step(
        const std::string& attribute, double value, int direction,
        bool wrap = true) const;
    // Distance from `value` to the nearest centre, if any slot.
    [[nodiscard]] std::optional<double> distanceToNearest(
        const std::string& attribute, double value) const;

    // Value plans: land fixtures on a named slot, step each
    // fixture from its current value in `values` (fixtures with
    // no such key are skipped), or snap each to its nearest slot.
    [[nodiscard]] ValueMap planSet(const std::vector<FixtureId>& fixtures,
                                   const std::string& attribute,
                                   const std::string& name) const;
    [[nodiscard]] ValueMap planStep(const ValueMap& values,
                                    const std::vector<FixtureId>& fixtures,
                                    const std::string& attribute,
                                    int direction, bool wrap = true) const;
    [[nodiscard]] ValueMap planSnap(const ValueMap& values,
                                    const std::vector<FixtureId>& fixtures,
                                    const std::string& attribute) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<std::string, std::vector<WheelSlot>>&
    all() const {
        return slots_;
    }
    void setAll(std::map<std::string, std::vector<WheelSlot>> all);
private:
    std::map<std::string, std::vector<WheelSlot>> slots_;  // by attribute
};

// ==================================================== inhibit submasters
// A named scaler: level 1 = no inhibit, 0 = fully inhibited.
// `attribute` empty means every attribute of the fixture set.
struct Inhibit {
    int id = 0;               // > 0
    std::string name;         // unique, case-insensitive
    std::set<FixtureId> fixtures;
    std::string attribute;    // normalised; "" = all attributes
    double level = 1.0;       // 0..1
    bool enabled = true;
    bool locked = false;      // refuses remove/level change w/o force
    std::string notes;
    bool operator==(const Inhibit&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

enum class InhibitCombine { Product, Minimum };
std::string inhibitCombineName(InhibitCombine c);
std::optional<InhibitCombine> inhibitCombineFromName(const std::string& name);

class InhibitBook {
public:
    InhibitCombine combine = InhibitCombine::Product;

    bool add(Inhibit inhibit, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);
    bool rename(int id, std::string name);
    bool setLevel(int id, double level, bool force = false);
    bool setEnabled(int id, bool enabled);
    bool setLocked(int id, bool locked);
    bool addFixture(int id, FixtureId fixture);
    bool removeFixture(int id, FixtureId fixture);
    bool duplicate(int id, int newId, std::string name);
    [[nodiscard]] const Inhibit* find(int id) const;
    [[nodiscard]] const Inhibit* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<Inhibit> list() const;  // by id
    [[nodiscard]] std::vector<Inhibit> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return inhibits_.size(); }
    void clear() { inhibits_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    // Combined scale for one key from enabled inhibits: product
    // of levels, or the minimum level, per `combine`. 1 when no
    // enabled inhibit covers the key.
    [[nodiscard]] double scaleFor(FixtureId fixture,
                                  const std::string& attribute) const;
    [[nodiscard]] bool covers(FixtureId fixture,
                              const std::string& attribute) const {
        return scaleFor(fixture, attribute) < 1.0 - 1e-12;
    }
    // Scaled copy of `values` (keys not covered pass through;
    // non-finite values pass through untouched). With
    // onlyAffected, returns just the keys whose scale is < 1 —
    // the bake plan.
    [[nodiscard]] ValueMap applyTo(const ValueMap& values,
                                   bool onlyAffected = false) const;
    [[nodiscard]] std::vector<std::pair<FixtureId, std::string>>
    affectedKeys(const ValueMap& values) const;
    // Inhibits (enabled or not) naming this fixture.
    [[nodiscard]] std::vector<Inhibit> forFixture(FixtureId fixture) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, Inhibit>& all() const {
        return inhibits_;
    }
    void setAll(std::map<int, Inhibit> all, InhibitCombine combineMode);
private:
    std::map<int, Inhibit> inhibits_;
    Inhibit* findMut(int id);
};

// ===================================================== phase + tap tempo
enum class PhaseMode { Linear, Wings, Blocks, Random };
std::string phaseModeName(PhaseMode m);
std::optional<PhaseMode> phaseModeFromName(const std::string& name);

enum class Waveform { Sine, Square, Triangle, Saw };
std::string waveformName(Waveform w);
std::optional<Waveform> waveformFromName(const std::string& name);
// Wave value 0..1 at cycle position x (any finite; wraps).
double waveformValue(Waveform w, double x);

// Tap-tempo estimator: median of the recent inter-tap intervals.
// A gap longer than gapResetSeconds restarts the tap sequence.
class TapTempo {
public:
    double gapResetSeconds = 2.5;
    std::size_t window = 8;  // intervals kept

    // Record a tap at tSeconds (monotonic). Returns the current
    // BPM once at least one interval exists. Non-finite or
    // backwards taps are ignored (nullopt, state unchanged).
    std::optional<double> tap(double tSeconds);
    [[nodiscard]] std::optional<double> bpm() const;
    [[nodiscard]] std::size_t tapCount() const { return taps_.size(); }
    void reset() { taps_.clear(); }
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] const std::vector<double>& taps() const { return taps_; }
    void setAll(std::vector<double> taps, double gapReset, std::size_t win);
private:
    std::vector<double> taps_;  // seconds, increasing
};

class PhaseBook {
public:
    double bpm = 120.0;  // for seconds<->beats conversion
    TapTempo tapTempo;

    // Phase in cycles, stored wrapped to [0,1).
    bool setPhase(FixtureId fixture, double phase);
    bool clearPhase(FixtureId fixture);
    void clear() { phases_.clear(); }
    [[nodiscard]] std::optional<double> phaseOf(FixtureId fixture) const;
    [[nodiscard]] std::vector<FixtureId> fixtures() const;  // sorted
    [[nodiscard]] std::size_t size() const { return phases_.size(); }

    // Assign phases over an ordered fixture list (invalid /
    // duplicate ids dropped, order kept). `cycles` is the total
    // spread in cycles (may exceed 1 or be negative for reverse
    // travel). Linear: i/n*cycles. Wings: mirrored about the
    // centre, centre fixtures at 0, ends at cycles/2. Blocks:
    // consecutive blocks of blockSize share a phase, spread over
    // the block count. Random: deterministic seeded phases in
    // [0,1) scaled by cycles. Returns fixtures assigned.
    std::size_t distribute(const std::vector<FixtureId>& order,
                           PhaseMode mode = PhaseMode::Linear,
                           double cycles = 1.0, int blockSize = 2,
                           unsigned seed = 1);
    // Rotate every assigned phase by delta cycles (wrapped).
    std::size_t rotateAll(double delta);
    // Mirror phases (phase -> -phase), reversing travel.
    std::size_t mirrorAll();

    // Value for one fixture at a beat position: waveform over
    // (beat + phase), mapped into [low, high]. Nullopt when the
    // fixture has no phase or inputs are non-finite.
    [[nodiscard]] std::optional<double> valueAt(FixtureId fixture,
                                                double beat,
                                                Waveform wave,
                                                double low,
                                                double high) const;
    // Write plan for `attribute` at a beat. Empty `only` = every
    // assigned fixture; otherwise just those listed (and phased).
    [[nodiscard]] ValueMap planValues(const std::string& attribute,
                                      double beat, Waveform wave,
                                      double low, double high,
                                      const std::vector<FixtureId>& only =
                                          {}) const;
    [[nodiscard]] double secondsToBeats(double seconds) const;
    [[nodiscard]] double beatsToSeconds(double beats) const;
    // Adopt the tap tempo's BPM when it has one.
    bool adoptTapBpm();
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<FixtureId, double>& all() const {
        return phases_;
    }
    void setAll(std::map<FixtureId, double> phases, double bpmValue);
private:
    std::map<FixtureId, double> phases_;
};

// ========================================================== A/B compare
enum class BlendMode { Union, Intersection };
std::string blendModeName(BlendMode m);
std::optional<BlendMode> blendModeFromName(const std::string& name);

struct CompareDiff {
    std::vector<std::pair<FixtureId, std::string>> onlyA;
    std::vector<std::pair<FixtureId, std::string>> onlyB;
    // Keys in both whose values differ by more than epsilon,
    // with (b - a) deltas.
    std::map<std::pair<FixtureId, std::string>, double> changed;
    double maxDelta = 0.0;   // over the union, missing side = 0
    double meanDelta = 0.0;  // over the union; 0 when empty
    [[nodiscard]] std::size_t keyCount() const {
        return onlyA.size() + onlyB.size() + changed.size();
    }
};

class CompareBook {
public:
    std::string labelA;
    std::string labelB;

    // Capture a state (values sanitised: invalid fixtures /
    // empty attributes / non-finite values dropped, rest
    // clamped to 0..1). Returns keys captured.
    std::size_t captureA(const ValueMap& values, std::string label = "");
    std::size_t captureB(const ValueMap& values, std::string label = "");
    void clearA();
    void clearB();
    void clear() {
        clearA();
        clearB();
    }
    void swap();
    [[nodiscard]] bool hasA() const { return hasA_; }
    [[nodiscard]] bool hasB() const { return hasB_; }
    [[nodiscard]] const ValueMap& a() const { return a_; }
    [[nodiscard]] const ValueMap& b() const { return b_; }
    [[nodiscard]] std::size_t keyCountA() const;
    [[nodiscard]] std::size_t keyCountB() const;

    [[nodiscard]] CompareDiff diff(double epsilon = 1e-9) const;
    // Blend plan: value = a + (b-a)*t, t clamped to 0..1.
    // Union treats a missing side as 0; Intersection keeps only
    // keys present in both. Empty unless both sides captured.
    [[nodiscard]] ValueMap blend(double t,
                                 BlendMode mode = BlendMode::Union) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    void setAll(ValueMap a, bool hasA, std::string labelAValue, ValueMap b,
                bool hasB, std::string labelBValue);
private:
    ValueMap a_, b_;
    bool hasA_ = false, hasB_ = false;
    static ValueMap sanitise(const ValueMap& values);
};

// ======================================================== frozen values
struct FrozenValue {
    FixtureId fixture = 0;
    std::string attribute;  // normalised
    double value = 0.0;     // pinned value, 0..1
    std::string label;
    bool operator==(const FrozenValue&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

struct FreezeDrift {
    FixtureId fixture = 0;
    std::string attribute;
    double frozen = 0.0;
    std::optional<double> current;  // nullopt = key missing now
    double delta = 0.0;             // current - frozen (missing: -frozen)
};

class FreezeBook {
public:
    // Pin keys from a value map. Existing pins are overwritten
    // (re-freeze). Returns keys pinned.
    std::size_t freeze(const ValueMap& values, const std::string& label = "");
    bool freezeKey(FixtureId fixture, const std::string& attribute,
                   double value, const std::string& label = "");
    bool unfreeze(FixtureId fixture, const std::string& attribute);
    std::size_t unfreezeFixture(FixtureId fixture);
    std::size_t unfreezeAttribute(const std::string& attribute);
    void clear() { frozen_.clear(); }
    [[nodiscard]] bool isFrozen(FixtureId fixture,
                                const std::string& attribute) const;
    [[nodiscard]] std::optional<FrozenValue> find(
        FixtureId fixture, const std::string& attribute) const;
    [[nodiscard]] std::vector<FrozenValue> list() const;  // fixture, attr
    [[nodiscard]] std::vector<FrozenValue> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return frozen_.size(); }
    [[nodiscard]] std::set<FixtureId> fixtures() const;

    // Pins whose current value in `values` differs by more than
    // epsilon, or whose key is missing. Sorted fixture/attr.
    [[nodiscard]] std::vector<FreezeDrift> drift(
        const ValueMap& values, double epsilon = 1e-9) const;
    [[nodiscard]] bool hasDrift(const ValueMap& values,
                                double epsilon = 1e-9) const {
        return !drift(values, epsilon).empty();
    }
    // Re-assert plan: pinned values, either all pins or only the
    // drifted ones (against `values`).
    [[nodiscard]] ValueMap planReassert(const ValueMap& values = {},
                                        bool onlyDrifted = true,
                                        double epsilon = 1e-9) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<std::pair<FixtureId, std::string>,
                                 FrozenValue>&
    all() const {
        return frozen_;
    }
    void setAll(std::map<std::pair<FixtureId, std::string>, FrozenValue> all);
private:
    std::map<std::pair<FixtureId, std::string>, FrozenValue> frozen_;
};

// ----------------------------------------------------------------- facade
// Owns the prog14 desk plus slots, inhibits, phase, compare and
// freeze. Guarded edits delegate to prog14 (park / locks /
// profile / shaping / provenance via prog14), journal into the
// prog5 journal and are one undo step where they touch
// programmer values. Resolution delegates to prog14.
class Prog15Desk {
public:
    prog14::Prog14Desk prog14;
    SlotBook slots;
    InhibitBook inhibits;
    PhaseBook phase;
    CompareBook compare;
    FreezeBook freeze;

    Prog15Desk() = default;

    EditReport15 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport15 applyValues(const ValueMap& values, bool merge = true);

    // Wheel slots against the selection. Stepping/snapping read
    // current programmer values; selected fixtures with no such
    // key (or no slot to land on) count skippedOther.
    EditReport15 setSlotSelection(const std::string& attribute,
                                  const std::string& name);
    EditReport15 stepSlotSelection(const std::string& attribute,
                                   int direction, bool wrap = true);
    EditReport15 snapSlotSelection(const std::string& attribute);
    // Slot each selected fixture currently sits in (nullopt =
    // between slots / no value), in selection order.
    [[nodiscard]] std::vector<std::optional<WheelSlot>> selectionSlots(
        const std::string& attribute) const;

    // Inhibits against the programmer: preview is read-only;
    // bake writes the scaled values of affected keys through
    // prog14 (the inhibits themselves stay as they are).
    [[nodiscard]] ValueMap previewInhibited() const;
    EditReport15 bakeInhibits();
    bool setInhibitLevel(int id, double level, bool force = false);

    // Phase against the selection. applyPhase writes one beat's
    // waveform values for the selected fixtures that have a
    // phase (all assigned fixtures when nothing is selected);
    // selected-but-unphased fixtures count skippedOther.
    std::size_t distributePhaseSelection(
        PhaseMode mode = PhaseMode::Linear, double cycles = 1.0,
        int blockSize = 2, unsigned seed = 1);
    EditReport15 applyPhase(const std::string& attribute, double beat,
                            Waveform wave = Waveform::Sine, double low = 0.0,
                            double high = 1.0);
    std::optional<double> tap(double tSeconds);  // tap + adopt BPM

    // A/B compare against the programmer (active values).
    std::size_t captureCompareA(const std::string& label = "");
    std::size_t captureCompareB(const std::string& label = "");
    EditReport15 applyBlend(double t, BlendMode mode = BlendMode::Union,
                            bool merge = true);
    void swapCompare();

    // Freeze against the programmer. freezeSelection pins the
    // selected fixtures' active values (one attribute when
    // named, else all); reassertFrozen writes pinned values
    // back through prog14.
    std::size_t freezeSelection(const std::string& attribute = "",
                                const std::string& label = "");
    std::size_t freezeProgrammer(const std::string& label = "");
    [[nodiscard]] std::vector<FreezeDrift> frozenDrift(
        double epsilon = 1e-9) const;
    EditReport15 reassertFrozen(bool onlyDrifted = true);

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog14.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog14.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog14.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog14.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    EditReport15 writePlan(const ValueMap& plan,
                           prog14::ProvenanceSource source,
                           const std::string& label, bool merge = true);
};

} // namespace lumen::prog15
