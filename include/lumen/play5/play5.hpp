#pragma once
// LUMEN play5: playback depth, fifth layer.
//
// Above playback2 (runtime engine), play2 (editing), play3 (pages /
// follow-hang / crossfade / rate masters) and play4 (mark/MIB, timecode,
// cue actions, guard, show log, checkpoints). play5 adds the rehearsal /
// show-running depth those layers leave out, without duplicating their
// models and without any DMX/physical output (demo-mode safe):
//
//   * Show timeline simulation: dry-run a whole sequence on a virtual
//     clock (follow / timecode / assumed manual dwell), with per-cue
//     start/settle/dwell/overlap, peak concurrent fades, per-parameter
//     change activity and human warnings. Pure preview (AI read hook).
//   * Blind editing: edit a copy of the live state while the show runs,
//     then three-way merge (base / live / blind) with explicit conflict
//     detection and resolution policies. Nothing is applied here; the
//     merged map is a plan for the caller's normal mutators.
//   * Output limiter: per-parameter / per-class / global value caps and
//     slew-rate limits over arbitrated values, freeze/hold, timed
//     bypass, clamp statistics and versioned persistence. Values only.
//   * Standby preview: "what will the next GO do?" -- change list sorted
//     by magnitude, per-class counts, settle time, visible-move risk --
//     plus a standby countdown clock with deviation statistics.
//   * Section repeats: repeat/jump marks expanded into the exact cue
//     order that will play (nested repeats reset per outer pass), with
//     play counts, a hard step cap and persistence.
//   * Take compare: cue-by-cue diff of two sequences (added / removed /
//     changed values, timing, name), similarity score, and a pick-per-
//     cue merge of two takes into one sequence.
//
// Everything is deterministic on a caller-supplied virtual clock
// (seconds), copyable, and values are normalized parameter maps only.
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play5 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::Status;
using pb::ValueMap;

// Longest delay+fade over the cue level and every per-class override:
// how long until this cue is fully settled after it is triggered.
[[nodiscard]] double settleSeconds(const Cue& cue);

// ------------------------------------------------------- show timeline sim
struct TimelineOptions {
    double manualDwellSec = 5.0;  // assumed operator wait after settle
    double rate = 1.0;            // >0; divides fades, follows and dwell
    double longFadeWarnSec = 30.0;
    double blackoutWarnSec = 20.0;  // all intensities 0 for longer than this
    double epsilon = 1e-6;
};

struct TimelineEvent {
    double cueNumber = 0.0;
    std::string name;
    double startSec = 0.0;    // when the cue is triggered
    double settleSec = 0.0;   // start + fade duration (rate-scaled)
    double dwellSec = 0.0;    // until the next cue starts (last: settle)
    double overlapSec = 0.0;  // next cue starts this long before settle
    bool assumedManual = false;  // start came from manualDwellSec
    int changedParams = 0;       // vs previous settled state
};

struct ParamActivity {
    int changes = 0;          // cues where the settled value moves
    double firstChangeSec = -1.0;
    double lastChangeSec = -1.0;
};

struct ShowTimeline {
    std::vector<TimelineEvent> events;
    double totalSec = 0.0;        // last cue fully settled
    int peakConcurrentFades = 0;  // max overlapping fade intervals
    double peakAtSec = 0.0;
    int manualCues = 0, followCues = 0, timecodeCues = 0;
    std::map<ParamId, ParamActivity> activity;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Cue 0 starts at its timecode if it has one, else at 0. Each later cue
// starts at its own timecode (TriggerMode::Timecode), or after the
// previous cue's follow, or after settle + manualDwellSec (flagged
// assumedManual). Starts never move backwards: an out-of-order timecode
// is clamped to the previous start and warned about.
[[nodiscard]] ShowTimeline simulateShow(const Sequence& seq,
                                        const TimelineOptions& opts = {});

// ------------------------------------------------------------ blind editing
enum class MergePolicy {
    FlagOnly,    // conflicts keep the live value, reported for the operator
    PreferBlind, // conflicts take the blind value (still reported)
    PreferLive   // conflicts keep live (same result as FlagOnly, explicit)
};

struct MergeConflict {
    ParamId param = 0;
    std::optional<ParamValue> base, live, blind;  // nullopt = absent/erased
};

struct MergeResult {
    ValueMap merged;
    std::vector<MergeConflict> conflicts;
    std::vector<ParamId> appliedBlind;  // blind edits that landed
    std::vector<ParamId> keptLive;      // live-only changes preserved
    [[nodiscard]] bool clean() const { return conflicts.empty(); }
    [[nodiscard]] std::string describe() const;
};

// Blind session: snapshot live state, edit the copy (with undo), then
// merge against whatever live has become in the meantime. A conflict is
// a parameter both sides changed from base to different results
// (including erase-vs-edit). Editing back to the base value, or to the
// live value, is not a conflict.
class BlindSession {
public:
    void begin(ValueMap live);          // (re)starts; clears undo
    [[nodiscard]] bool active() const { return active_; }
    void cancel() { active_ = false; }
    // Edit the blind copy. Values are clamped to 0..1. No-op if inactive.
    void set(ParamId param, ParamValue value);
    void erase(ParamId param);          // removal intent
    [[nodiscard]] bool undo();          // one edit step; false if none
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool dirty() const;   // blind differs from base
    [[nodiscard]] std::vector<ParamId> editedParams() const;
    [[nodiscard]] const ValueMap& base() const { return base_; }
    [[nodiscard]] const ValueMap& blind() const { return blind_; }
    [[nodiscard]] const std::set<ParamId>& erased() const { return erased_; }
    // Pure: does not mutate the session or live.
    [[nodiscard]] MergeResult preview(const ValueMap& live,
                                      MergePolicy policy) const;
    // Accept a merge: merged becomes the new base/blind, edits cleared.
    void accept(const MergeResult& result);

private:
    struct Snapshot { ValueMap blind; std::set<ParamId> erased; };
    void pushUndo();
    bool active_ = false;
    ValueMap base_, blind_;
    std::set<ParamId> erased_;
    std::vector<Snapshot> undo_;
    static constexpr std::size_t kMaxUndo = 64;
};

// ----------------------------------------------------------- output limiter
struct LimitRule {
    std::optional<double> minValue, maxValue;  // intersected across layers
    double maxSlewPerSec = -1.0;               // <0 = unlimited
    bool operator==(const LimitRule&) const = default;
};

struct LimiterStats {
    std::uint64_t calls = 0;
    std::uint64_t clampedParams = 0;     // cumulative param-clamps (caps)
    std::uint64_t slewLimitedParams = 0; // cumulative param slew limits
    double totalClampAmount = 0.0;       // sum of |requested - output|
    std::uint64_t clockAnomalies = 0;    // now went backwards
    std::vector<ParamId> lastClamped;    // params limited on the last call
};

// Caps + slew limiting over arbitrated values. Rule layers intersect:
// global, then per-class, then per-parameter (tightest wins). The first
// call (and any param seen for the first time) is capped but not slew
// limited -- there is no previous output to slew from. Params that
// disappear from the input drop their state. Freeze holds the last
// output for params still present; bypass skips limiting until a time
// (state still tracks, so re-engaging does not jump). Demo values only.
class OutputLimiter {
public:
    Status setGlobalRule(LimitRule rule);
    Status setClassRule(AttrClass cls, LimitRule rule);
    Status setParamRule(ParamId param, LimitRule rule);
    void clearParamRule(ParamId param) { paramRules_.erase(param); }
    void clearAllRules();
    [[nodiscard]] LimitRule effectiveRule(ParamId param, AttrClass cls) const;

    void freeze(bool on) { frozen_ = on; }
    [[nodiscard]] bool frozen() const { return frozen_; }
    void bypassUntil(double untilSec) { bypassUntil_ = untilSec; }
    [[nodiscard]] bool bypassed(double now) const { return now < bypassUntil_; }

    ValueMap apply(const ValueMap& input, double now);
    void resetState();  // forget outputs/stats, keep rules
    [[nodiscard]] const LimiterStats& stats() const { return stats_; }

    // Versioned text persistence of rules only. Load is strict + atomic.
    [[nodiscard]] std::string serialize() const;
    Status deserialize(const std::string& text);

private:
    LimitRule global_;
    std::map<AttrClass, LimitRule> classRules_;
    std::map<ParamId, LimitRule> paramRules_;
    ValueMap lastOut_;
    std::optional<double> lastNow_;
    bool frozen_ = false;
    double bypassUntil_ = -1e100;
    LimiterStats stats_;
};

// --------------------------------------------------------- standby preview
struct StandbyChange {
    ParamId param = 0;
    AttrClass cls = AttrClass::Other;
    std::optional<double> from, to;  // nullopt = absent on that side
    double delta = 0.0;              // (to or 0) - (from or 0)
    bool visibleRisk = false;        // non-intensity move while lit
};

struct StandbyOptions {
    // param -> governing intensity param (per-fixture darkness). Without
    // an entry, any lit intensity makes non-intensity moves visible.
    std::map<ParamId, ParamId> intensityOf;
    double litThreshold = 0.05;
    double bigJumpWarn = 0.8;  // intensity delta at/above this warns
    double epsilon = 1e-6;
};

struct StandbyPreview {
    bool valid = false;  // false: no next cue (end of sequence)
    double cueNumber = 0.0;
    std::string name;
    double settleSec = 0.0;
    std::vector<StandbyChange> changes;  // sorted by |delta| descending
    std::map<AttrClass, int> changesByClass;
    std::vector<std::string> warnings;
    [[nodiscard]] int visibleRisks() const;
    [[nodiscard]] std::string describe() const;
};

// Preview the cue after `currentIndex` (-1 = before the first cue).
// Compares settled (tracked) states, so tracked values that do not
// change are not reported.
[[nodiscard]] StandbyPreview previewNext(const Sequence& seq,
                                         long currentIndex,
                                         const StandbyOptions& opts = {});

enum class StandbyState { Idle, Waiting, Standby, Due, Overdue };

// Countdown to an expected GO (e.g. from a show caller / timecode plan).
class StandbyClock {
public:
    void arm(double cueNumber, double expectedAtSec, double warnBeforeSec,
             double graceSec = 2.0);
    void cancel();
    void snooze(double extraSec);  // push expected time later
    [[nodiscard]] StandbyState poll(double now) const;
    [[nodiscard]] double remaining(double now) const;  // expected - now
    [[nodiscard]] double cueNumber() const { return cue_; }
    // Record the actual GO; returns deviation (actual - expected).
    double markFired(double now);
    [[nodiscard]] int firedCount() const { return fired_; }
    [[nodiscard]] double meanAbsDeviation() const;  // 0 if none fired

private:
    bool armed_ = false;
    double cue_ = 0.0, expected_ = 0.0, warnBefore_ = 5.0, grace_ = 2.0;
    int fired_ = 0;
    double sumAbsDev_ = 0.0;
};

// ---------------------------------------------------------- section repeats
// When cue `atCue` has played, jump back to `jumpToCue`, `times` extra
// passes in total for that section (times=1 plays the section twice).
// Nested marks inside a jumped section reset on each outer jump, so an
// inner repeat runs again on every outer pass.
struct RepeatMark {
    double atCue = 0.0;
    double jumpToCue = 0.0;
    int times = 1;
    bool operator==(const RepeatMark&) const = default;
};

struct RepeatExpansion {
    bool ok = false;
    std::vector<double> order;              // cue numbers in play order
    std::map<double, int> plays;            // cue number -> play count
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Validates marks (cues exist, jumpTo <= atCue, times >= 0, at most one
// mark per atCue). Expansion stops at maxSteps (ok=false, truncated)
// so a pathological mark set can never loop forever.
[[nodiscard]] RepeatExpansion expandRepeats(const Sequence& seq,
                                            const std::vector<RepeatMark>& marks,
                                            std::size_t maxSteps = 10000);
// Estimated running time of an expansion: settle + dwell per step,
// except the final step counts settle only.
[[nodiscard]] double expansionDurationSec(const Sequence& seq,
                                          const RepeatExpansion& exp,
                                          double dwellSec);

[[nodiscard]] std::string serializeMarks(const std::vector<RepeatMark>& marks);
// Strict + atomic: on failure `out` is untouched.
Status parseMarks(const std::string& text, std::vector<RepeatMark>& out);

// ------------------------------------------------------------ take compare
enum class CueDiffKind { Added, Removed, Changed, Unchanged };

struct ValueChange {
    ParamId param = 0;
    std::optional<ParamValue> a, b;
};

struct CueDiff {
    double cueNumber = 0.0;
    CueDiffKind kind = CueDiffKind::Unchanged;
    std::vector<ValueChange> values;  // for Changed (and Added/Removed: all)
    bool timingChanged = false;
    bool nameChanged = false;
};

struct SequenceDiff {
    std::vector<CueDiff> cues;  // union of cue numbers, ascending
    int added = 0, removed = 0, changed = 0, unchanged = 0;
    double similarity = 1.0;  // unchanged / union size (1 if both empty)
    [[nodiscard]] std::string describe() const;
};

// a -> b: Added = only in b, Removed = only in a. Compares stored cue
// values (not tracked/settled), timing and name.
[[nodiscard]] SequenceDiff diffSequences(const Sequence& a, const Sequence& b,
                                         double epsilon = 1e-6);

enum class TakeChoice { A, B };
struct TakeMerge {
    Sequence sequence;
    std::vector<std::string> warnings;  // picks for missing cues, etc.
};

// Merge two takes pick-per-cue (default A). A pick for a cue that only
// exists in the other take still takes that cue; a pick naming a cue in
// neither take warns and is ignored. Result keeps a's id/name/tracking.
[[nodiscard]] TakeMerge mergeTakes(
    const Sequence& a, const Sequence& b,
    const std::map<double, TakeChoice>& picks);

}  // namespace lumen::play5
