#pragma once
// LUMEN curves/mib: Move In Black (MIB) depth.
//
// MIB pre-positions a fixture's non-intensity attributes (pan/tilt, color,
// gobo, focus...) while its intensity is at zero, so the next cue it
// appears in doesn't show the move. This slice provides:
//
//  - MibPlanner: given a tracking cue list and the current cue, find for
//    every fixture its next lit appearance, decide whether it can mark
//    in black before then (early = as soon as it goes dark, late = in
//    the cue right before it is needed), check the available black time
//    against delay+mark-fade, and explain every blocked/skipped fixture.
//  - MibEngine: deterministic executor for planned moves on a virtual
//    clock — start, tick (attribute overrides while intensity held at
//    zero), complete, cancel (snap or fade back), abort when the fixture
//    is brought up manually, release when the real cue takes over.
//  - Mark-cue generation: synthetic cue values to insert before a target
//    cue for consoles/workflows that materialize MIB as a cue.
//
// No DMX output; values are normalized 0..1. Intensity is the attribute
// whose class is Intensity (conventionally "Dimmer").
#include "lumen/curves/timing.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::curves {

struct MibCue {
    double number = 1.0;
    std::string name;
    std::map<AttrRef, double> values;  // sparse; tracking applies
    double delayIn = 0.0, fadeIn = 0.0;
    double followTime = -1.0;  // >=0: auto-GO this long after fade completes
    bool mibEnabled = true;    // this cue may host mark moves
};

enum class MibMode { Early, Late };  // mark ASAP vs just before needed

struct MibConfig {
    bool enabled = true;
    MibMode mode = MibMode::Late;
    double markDelay = 0.2;    // wait after intensity hits zero
    double markFade = 2.0;     // pre-position fade time
    double minMarkFade = 0.1;  // shortest acceptable shortened mark
    Curve markCurve = Curve::easeInOut();
    double intensityThreshold = 0.001;  // <= this counts as black
    bool allowShorten = true;  // shrink markFade to fit available black
    // Per-fixture opt-out (e.g. a fixture that must never move unseen).
    std::set<int> excludedFixtures;
    // Attribute names never marked (e.g. "Strobe", control channels).
    std::set<std::string> excludedAttributes{"Strobe", "Control", "Reset"};
    [[nodiscard]] std::vector<std::string> validate() const;
};

enum class MibBlockReason {
    None,            // move is planned and feasible
    Disabled,        // MIB disabled globally / fixture excluded / cue opt-out
    AlreadyInPlace,  // attributes already match the next lit cue
    NeverDark,       // lit in every cue between now and next appearance
    NotEnoughBlack,  // dark, but black window < delay + min mark fade
    NoNextAppearance // fixture never lit again (nothing to prepare for)
};
const char* mibBlockReasonName(MibBlockReason r);

struct MibMove {
    int fixture = 0;
    int fromCueIndex = -1;    // cue where the fixture is/goes dark
    int markCueIndex = -1;    // cue during which the mark executes
    int targetCueIndex = -1;  // next cue where the fixture is lit
    double targetCueNumber = 0.0;
    // Non-intensity attributes to pre-position: attr -> {current, target}.
    std::map<AttrRef, std::pair<double, double>> attributes;
    double delay = 0.0;       // after black, before moving
    double fade = 0.0;        // mark fade (possibly shortened)
    bool shortened = false;
    // Estimated black window in seconds; nullopt = unknown (manual GO
    // timing), in which case feasibility assumes the operator waits.
    std::optional<double> availableBlackSec;
    MibBlockReason block = MibBlockReason::None;
    std::string explanation;
    [[nodiscard]] bool feasible() const { return block == MibBlockReason::None; }
    [[nodiscard]] std::string describe() const;
};

struct MibPlan {
    std::vector<MibMove> moves;  // one entry per fixture considered
    [[nodiscard]] std::vector<const MibMove*> feasibleMoves() const;
    [[nodiscard]] std::string describe() const;  // AI explain hook
};

class MibPlanner {
public:
    // Tracking-resolved state at a cue index (values cumulative from
    // cue 0..index). Empty map for out-of-range index.
    static std::map<AttrRef, double> stateAt(const std::vector<MibCue>& cues,
                                             int cueIndex);
    // Intensity of a fixture in a resolved state (0 if absent).
    static double intensityOf(const std::map<AttrRef, double>& state, int fixture);

    // Plan marks from `currentCueIndex` (the cue currently on stage,
    // -1 = before cue 0 / blackout). Fixtures lit in the current cue but
    // dark in a later cue before their next appearance can mark then.
    static MibPlan plan(const std::vector<MibCue>& cues, int currentCueIndex,
                        const MibConfig& config);

    // Synthetic mark-cue values to insert immediately before targetCue:
    // all feasible late marks targeting that cue, as sparse values
    // (intensity untouched). Empty when nothing marks for it.
    static std::map<AttrRef, double> markCueValues(
        const std::vector<MibCue>& cues, int targetCueIndex,
        const MibConfig& config);
};

// ------------------------------------------------------------- MIB executor
enum class MibMoveState { Pending, Marking, Done, Cancelled, Released };
const char* mibMoveStateName(MibMoveState s);

class MibEngine {
public:
    explicit MibEngine(MibConfig config = {}) : config_(std::move(config)) {}
    [[nodiscard]] const MibConfig& config() const { return config_; }

    // Queue a planned (feasible) move to start at startTime (the moment
    // the fixture is confirmed black). Replaces any move for that fixture.
    Status schedule(const MibMove& move, double startTime);
    // Attribute overrides at `now`: marking fixtures interpolate, done
    // fixtures hold their target values until release(). Intensity is
    // never included (caller holds it at zero).
    [[nodiscard]] std::map<AttrRef, double> valuesAt(double now) const;
    [[nodiscard]] MibMoveState stateOf(int fixture, double now) const;
    [[nodiscard]] double progressOf(int fixture, double now) const;  // 0..1
    [[nodiscard]] bool isMarking(int fixture, double now) const {
        return stateOf(fixture, now) == MibMoveState::Marking;
    }
    [[nodiscard]] std::vector<int> fixtures() const;

    // Operator brought the fixture up / GO interrupted the mark:
    // fadeBack=false snaps attributes to target immediately (they are
    // where the next cue wants them); true fades back to pre-mark
    // values over fadeBackSec. Either way the move leaves Marking.
    Status cancel(int fixture, double now, bool fadeBack = false,
                  double fadeBackSec = 0.5);
    // Real cue took over: drop overrides for the fixture.
    void release(int fixture);
    void releaseAll() { active_.clear(); }
    [[nodiscard]] std::string describe(double now) const;

private:
    struct Active {
        MibMove move;
        double startTime = 0.0;
        bool cancelled = false;
        bool fadeBack = false;
        double cancelTime = 0.0, fadeBackSec = 0.5;
        std::map<AttrRef, double> cancelFrom;  // values at cancel moment
    };
    MibConfig config_;
    std::map<int, Active> active_;  // fixture -> move
};

}  // namespace lumen::curves
