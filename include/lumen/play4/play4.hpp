#pragma once
// LUMEN play4: playback depth, fourth layer.
//
// Above playback2 (runtime engine), play2 (editing) and play3 (pages /
// follow-hang / crossfade / rate masters). play4 adds the show-running
// depth those layers leave out, without duplicating their models and
// without any DMX/physical output (demo-mode safe by construction):
//
//   * Mark / move-in-black planner: find non-intensity changes that would
//     be visible, plan preset ("mark") cues while fixtures are dark,
//     audit visible moves, and materialise mark cues into a sequence.
//   * Timecode: 24/25/29.97-drop/30 conversion, parse/format, a lock /
//     freewheel / drift estimator for an incoming TC stream, and a
//     trigger list with seek policies (skip / fire-all / fire-latest).
//   * Cue actions: per-cue macro actions (GO / goto / release / master /
//     page / blackout / wait), validation, cycle detection and a timed
//     dry-run expansion (the AI preview hook; applying = the caller's
//     normal engine mutators, never a back door here).
//   * Executor guard: debounce, double/long-press, GO lockout with one
//     queued GO, two-step confirm for destructive actions, dead-man
//     flash auto-release, per-executor operator ownership, audit log.
//   * Show log & rehearsal: timestamped event log, per-cue dwell stats,
//     missed / out-of-order cue detection, planned-vs-actual deviation,
//     rehearsal notes with severity + search, printable cue sheet/CSV.
//   * Checkpoints: named executor-state snapshots, diff, and an ordered
//     restore plan (panic recovery), all previewable before applying.
//
// Everything is deterministic on a caller-supplied virtual clock
// (seconds), copyable, and values are normalized parameter maps only.
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play4 {

namespace pb = playback2;
using Status = pb::Status;
using ParamId = pb::ParamId;
using AttrClass = pb::AttrClass;
using ValueMap = pb::ValueMap;
using ExecId = pb::ExecId;
using Sequence = pb::Sequence;
using Cue = pb::Cue;

[[nodiscard]] bool finiteIn(double v, double lo, double hi);
[[nodiscard]] std::string fmtCue(double number);  // 1.50 -> "1.5", 2 -> "2"

// ---------------------------------------------------------- mark / MIB
struct MarkOptions {
    double darkThreshold = 0.02;   // intensity <= this counts as dark
    double epsilon = 1e-4;         // value change worth marking
    bool onlyDark = true;          // skip (but report) visible moves
    // Fade time a mark cue needs, per attribute class (seconds).
    std::map<AttrClass, double> classFade{
        {AttrClass::Position, 3.0}, {AttrClass::Color, 1.0},
        {AttrClass::Beam, 1.5},     {AttrClass::Other, 1.0}};
    // Which intensity parameter governs a non-intensity parameter
    // (fixture grouping). Absent entry: the fixture is dark only when
    // *every* intensity in the previous settled state is dark.
    std::map<ParamId, ParamId> intensityOf;
};

struct MarkEntry {
    double forCue = 0.0;        // cue being prepared
    double markNumber = 0.0;     // suggested fractional number before it
    ValueMap preset;            // non-intensity values to pre-position
    std::vector<ParamId> visibleParams;  // would move while lit
    double fadeSec = 0.0;       // slowest class fade in the preset
    bool presetIncludesVisible = false;  // onlyDark=false put lit moves in preset
    bool visible() const { return !visibleParams.empty(); }
    [[nodiscard]] std::string describe() const;
};

struct MarkPlan {
    std::vector<MarkEntry> entries;  // one per cue needing a mark/audit
    std::vector<std::string> warnings;
    [[nodiscard]] std::size_t darkMarks() const;
    [[nodiscard]] std::size_t visibleMoves() const;
    [[nodiscard]] double totalMarkFadeSec() const;
    [[nodiscard]] std::string describe() const;  // AI read/preview hook
};

// Plan marks for every cue after the first: compare settled (tracked)
// states, collect changed non-intensity params, split dark vs visible.
[[nodiscard]] MarkPlan planMarks(const Sequence& seq,
                                 const MarkOptions& opts = {});
// Materialise dark marks (visible ones only when forceVisible) as real
// cues: preset values plus the previous settled intensities copied
// explicitly, so tracking cannot change light output during the mark.
[[nodiscard]] Sequence applyMarks(const Sequence& seq, const MarkPlan& plan,
                                  bool forceVisible = false);
// Params that change between two settled states (non-intensity only).
[[nodiscard]] std::vector<ParamId> changedNonIntensity(const ValueMap& from,
                                                       const ValueMap& to,
                                                       double epsilon = 1e-4);

// ------------------------------------------------------------- timecode
enum class FrameRate { Fps24, Fps25, Fps2997Drop, Fps30 };
[[nodiscard]] double nominalFps(FrameRate r) noexcept;   // 24/25/30/30
[[nodiscard]] double realFps(FrameRate r) noexcept;      // 29.97 = 30000/1001
[[nodiscard]] std::string_view frameRateName(FrameRate r) noexcept;
[[nodiscard]] bool frameRateFromName(std::string_view name, FrameRate& out);

struct Timecode {
    int h = 0, m = 0, s = 0, f = 0;
    bool operator==(const Timecode&) const = default;
    auto operator<=>(const Timecode&) const = default;
};
[[nodiscard]] bool validTimecode(Timecode tc, FrameRate r) noexcept;
[[nodiscard]] std::int64_t tcToFrames(Timecode tc, FrameRate r) noexcept;
[[nodiscard]] Timecode framesToTc(std::int64_t frames, FrameRate r) noexcept;
[[nodiscard]] double tcToSeconds(Timecode tc, FrameRate r) noexcept;
[[nodiscard]] Timecode secondsToTc(double sec, FrameRate r) noexcept;
[[nodiscard]] Timecode addFrames(Timecode tc, std::int64_t delta, FrameRate r);
// "01:02:03:04" (drop-frame uses ';' before frames: "01:02:03;04").
[[nodiscard]] std::string formatTc(Timecode tc, FrameRate r);
[[nodiscard]] bool parseTc(std::string_view text, FrameRate r, Timecode& out);

// Lock/freewheel estimator over an incoming timecode stream. Feed
// (tcSeconds, wallSeconds) samples; poll(wall) extrapolates.
enum class TcLockState { Unlocked, Locking, Locked, Freewheel };
struct TcLockConfig {
    int lockSamples = 5;          // consistent samples needed to lock
    double toleranceSec = 0.12;   // |sample - prediction| still consistent
    double freewheelSec = 2.0;    // dropout tolerated before unlock
    double jumpSec = 1.0;         // bigger discontinuity = seek, relock
};
class TcLock {
  public:
    explicit TcLock(TcLockConfig cfg = {}) : cfg_(cfg) {}
    // Returns the state after this sample. Non-monotonic wall is ignored.
    TcLockState feed(double tcSec, double wallSec);
    struct Reading {
        TcLockState state = TcLockState::Unlocked;
        double tcSec = 0.0;       // extrapolated TC at the poll wall time
        bool valid = false;       // state is Locked or Freewheel
    };
    [[nodiscard]] Reading poll(double wallSec) const;
    [[nodiscard]] TcLockState stateAt(double wallSec) const {
        return poll(wallSec).state;
    }
    // Source rate error in ppm over the locked window (0 until locked
    // with >= 1 s of span). Positive = source runs fast.
    [[nodiscard]] double driftPpm() const;
    [[nodiscard]] int consistentSamples() const { return consistent_; }
    [[nodiscard]] int jumpCount() const { return jumps_; }
    void reset();
    [[nodiscard]] std::string describe(double wallSec) const;

  private:
    TcLockConfig cfg_;
    bool have_ = false;
    double lastTc_ = 0.0, lastWall_ = 0.0;
    double lockStartTc_ = 0.0, lockStartWall_ = 0.0;
    int consistent_ = 0, jumps_ = 0;
    bool locked_ = false;
};

// Timecode trigger list: fire executor cues at TC positions.
struct TcTrigger {
    int id = 0;
    ExecId exec{};
    double cue = 1.0;
    double tcSec = 0.0;
    double offsetSec = 0.0;  // per-trigger trim, may be negative
    bool enabled = true;
    std::string label;
    [[nodiscard]] double fireAt() const { return tcSec + offsetSec; }
};
enum class SeekPolicy { SkipMissed, FireAll, FireLatestOnly };
class TriggerList {
  public:
    Status add(TcTrigger t);                 // unique id, fireAt >= 0
    Status remove(int id);
    Status setEnabled(int id, bool on);
    Status shiftAll(double deltaSec);        // rehearsal offset; atomic
    Status setOffset(int id, double offsetSec);
    void clear() { triggers_.clear(); fired_.clear(); }
    [[nodiscard]] const std::vector<TcTrigger>& triggers() const {
        return triggers_;
    }
    [[nodiscard]] std::size_t size() const { return triggers_.size(); }
    // Advance TC from prev to now. Backward seek re-arms triggers after
    // `now`. Forward jump > jumpThresholdSec applies the seek policy to
    // the jumped-over triggers; normal advance fires everything due.
    // Each trigger fires once per arming. Returns fired, TC order.
    std::vector<TcTrigger> poll(double prevTc, double nowTc,
                                SeekPolicy policy = SeekPolicy::SkipMissed,
                                double jumpThresholdSec = 1.0);
    void rearmAll() { fired_.clear(); }
    void rearmAfter(double tcSec);  // triggers firing after tcSec
    [[nodiscard]] std::optional<TcTrigger> next(double nowTc) const;
    [[nodiscard]] std::vector<TcTrigger> upcoming(double nowTc,
                                                  std::size_t max = 8) const;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string describe() const;
    [[nodiscard]] std::string serialize() const;
    Status deserialize(const std::string& text);  // strict, atomic

  private:
    std::vector<TcTrigger> triggers_;  // sorted by fireAt
    std::set<int> fired_;
    void sortTriggers();
};

// ----------------------------------------------------------- cue actions
enum class ActionKind {
    Go, GoBack, Release, GotoCue, SetMaster, PageChange, Blackout, Wait, Note
};
[[nodiscard]] std::string_view actionKindName(ActionKind k) noexcept;
[[nodiscard]] bool actionKindFromName(std::string_view name, ActionKind& out);

struct CueAction {
    ActionKind kind = ActionKind::Note;
    ExecId exec{};          // Go/GoBack/Release/GotoCue target
    double cue = 0.0;       // GotoCue destination
    std::string target;     // SetMaster name / Note text
    double value = 0.0;     // SetMaster level 0..1 / PageChange page /
                            // Blackout 1=on 0=off / Wait seconds
    double delaySec = 0.0;  // extra delay before this action fires
    // Destructive / show-wide actions an operator should confirm.
    [[nodiscard]] bool requiresConfirm() const noexcept;
    [[nodiscard]] std::string describe() const;
};

struct ActionStep {  // one line of a dry-run expansion timeline
    double atSec = 0.0;
    CueAction action;
    int sourceSeq = 0;
    double sourceCue = 0.0;
    int depth = 0;
};
struct ActionExpansion {
    std::vector<ActionStep> steps;  // sorted by atSec, stable
    std::vector<std::string> warnings;  // cycles, depth cap, unknown refs
    [[nodiscard]] double totalSec() const;
    [[nodiscard]] bool needsConfirm() const;
    [[nodiscard]] std::string describe() const;  // AI preview hook
};

class ActionBook {
  public:
    // Replace the action list of one cue (empty list clears it).
    Status setActions(int seqId, double cueNumber,
                      std::vector<CueAction> actions);
    [[nodiscard]] std::vector<CueAction> actions(int seqId,
                                                 double cueNumber) const;
    [[nodiscard]] std::size_t cueCount() const { return byCue_.size(); }
    [[nodiscard]] std::size_t actionCount() const;
    // Validate references against what the show actually has. Empty
    // known-sets mean "not checked" for that reference kind.
    [[nodiscard]] std::vector<std::string> validate(
        const std::set<ExecId>& knownExecs = {},
        const std::set<int>& knownPages = {},
        const std::set<std::string>& knownMasters = {}) const;
    // Dry-run: expand actions of (seqId,cue), following GotoCue (and Go,
    // when the executor's current cue is supplied) into the target
    // sequence's cue actions. Cycles and depth are capped with warnings,
    // never infinite. Waits/delays accumulate along each branch.
    [[nodiscard]] ActionExpansion expand(
        int seqId, double cueNumber,
        const std::map<ExecId, int>& execToSeq,
        const std::map<int, Sequence>& sequences,
        const std::map<ExecId, double>& execCurrentCue = {},
        int maxDepth = 8) const;
    // Static cycle check over GotoCue edges (Go edges need runtime state).
    [[nodiscard]] std::vector<std::string> findCycles(
        const std::map<ExecId, int>& execToSeq) const;
    [[nodiscard]] std::string describe() const;
    [[nodiscard]] std::string serialize() const;
    Status deserialize(const std::string& text);  // strict, atomic

  private:
    std::map<std::pair<int, double>, std::vector<CueAction>> byCue_;
};

// --------------------------------------------------------- executor guard
enum class GuardAction {
    Go, GoBack, Release, Toggle, FlashOn, FlashOff,
    Blackout, ReleaseAll, KillOthers, PageChange
};
[[nodiscard]] std::string_view guardActionName(GuardAction a) noexcept;

struct GuardConfig {
    double debounceSec = 0.05;       // same exec+action repeat window
    double doublePressSec = 0.35;    // second press inside = double
    double longPressSec = 0.6;       // hold at least this = long press
    double confirmWindowSec = 3.0;   // two-step confirm expiry
    double maxFlashHoldSec = 10.0;   // dead-man flash auto-release (0=off)
    double goLockoutSec = 0.0;       // min interval between GOs per exec
    bool queueGoDuringFade = true;   // queue one GO while fading
    std::set<GuardAction> confirmActions{GuardAction::Blackout,
                                         GuardAction::ReleaseAll,
                                         GuardAction::KillOthers};
    std::size_t auditCapacity = 256;
};

struct GuardDecision {
    enum class Kind { Allow, Deny, NeedsConfirm, Queued };
    Kind kind = Kind::Deny;
    std::string reason;
    bool doublePress = false;
    [[nodiscard]] bool allowed() const { return kind == Kind::Allow; }
    [[nodiscard]] std::string describe() const;  // AI explain hook
};
struct GuardEvent {  // produced by tick()
    enum class Kind { FlashAutoRelease, QueuedGoReady, ConfirmExpired };
    Kind kind;
    ExecId exec{};
    GuardAction action = GuardAction::Go;
    std::string describe() const;
};
struct AuditEntry {
    double wall = 0.0;
    GuardAction action = GuardAction::Go;
    ExecId exec{};
    std::string operatorId;
    GuardDecision::Kind decision = GuardDecision::Kind::Deny;
    std::string reason;
};

class ExecutorGuard {
  public:
    explicit ExecutorGuard(GuardConfig cfg = {}) : cfg_(cfg) {}
    [[nodiscard]] const GuardConfig& config() const { return cfg_; }
    Status setConfig(GuardConfig cfg);  // validated, atomic
    // Ask permission. fadeRemainingSec > 0 means the executor is mid-fade.
    GuardDecision request(GuardAction action, ExecId exec,
                          const std::string& operatorId, double now,
                          double fadeRemainingSec = 0.0);
    // Explicit second step for a NeedsConfirm decision.
    GuardDecision confirm(GuardAction action, ExecId exec,
                          const std::string& operatorId, double now);
    // Button press/release tracking for long-press + flash hold time.
    void press(ExecId exec, double now);
    // Returns hold seconds, or -1 if no press was tracked.
    double release(ExecId exec, double now);
    [[nodiscard]] bool isLongPress(ExecId exec, double now) const;
    [[nodiscard]] bool flashHeld(ExecId exec) const;
    [[nodiscard]] double lastFlashHoldSec(ExecId exec) const;
    // Advance time: dead-man flash releases, queued GOs becoming ready,
    // confirm arms expiring. Caller applies the returned events.
    std::vector<GuardEvent> tick(double now);
    // Per-executor operator ownership (multi-operator desks).
    Status lock(ExecId exec, const std::string& operatorId);
    Status unlock(ExecId exec, const std::string& operatorId);
    Status steal(ExecId exec, const std::string& operatorId, bool force);
    [[nodiscard]] std::optional<std::string> owner(ExecId exec) const;
    [[nodiscard]] const std::deque<AuditEntry>& audit() const {
        return audit_;
    }
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string describe() const;

  private:
    GuardConfig cfg_;
    std::map<std::pair<ExecId, GuardAction>, double> lastAccepted_;
    std::map<ExecId, double> lastGo_;
    std::map<ExecId, double> pressStart_, flashStart_, lastFlashHold_;
    struct Pending { GuardAction action; std::string op; double readyAt; };
    std::map<ExecId, Pending> queuedGo_;
    struct Arm { std::string op; double expiresAt; };
    std::map<std::pair<ExecId, GuardAction>, Arm> confirmArms_;
    std::map<ExecId, std::string> owners_;
    std::deque<AuditEntry> audit_;
    GuardDecision decide(GuardDecision::Kind k, GuardAction a, ExecId e,
                         const std::string& op, double now,
                         std::string reason, bool dbl = false);
};

// ---------------------------------------------------- show log / rehearsal
enum class LogKind {
    Go, GoBack, Goto, Release, PageChange, Blackout, Mark, Trigger, Note
};
[[nodiscard]] std::string_view logKindName(LogKind k) noexcept;
[[nodiscard]] bool logKindFromName(std::string_view name, LogKind& out);

struct LogEvent {
    double wall = 0.0;      // virtual clock seconds, monotonic in the log
    double tcSec = -1.0;    // timecode position, -1 = none
    LogKind kind = LogKind::Go;
    ExecId exec{};
    double cue = 0.0;       // cue entered (Go/Goto/Mark), else 0
    std::string text;
};
enum class NoteSeverity { Info, Fix, Blocker };
[[nodiscard]] std::string_view noteSeverityName(NoteSeverity s) noexcept;
struct RehearsalNote {
    double cue = 0.0;
    double wall = 0.0;
    NoteSeverity severity = NoteSeverity::Info;
    std::string text;
    bool resolved = false;
};
struct CueDwellStats {
    double cue = 0.0;
    int visits = 0;
    double totalSec = 0.0, minSec = 0.0, maxSec = 0.0;
    [[nodiscard]] double meanSec() const {
        return visits ? totalSec / visits : 0.0;
    }
};
struct PlanDeviation {
    double cue = 0.0;
    double plannedTc = 0.0;
    double actualTc = -1.0;   // -1 = never fired
    [[nodiscard]] double deltaSec() const {
        return actualTc < 0 ? 0.0 : actualTc - plannedTc;
    }
    [[nodiscard]] bool missed() const { return actualTc < 0; }
};

class ShowLog {
  public:
    // Wall time must not go backwards (equal is fine: same-frame events).
    Status record(LogEvent ev);
    Status go(ExecId exec, double cue, double wall, double tcSec = -1.0);
    [[nodiscard]] const std::vector<LogEvent>& events() const {
        return events_;
    }
    [[nodiscard]] std::size_t size() const { return events_.size(); }
    void clear() { events_.clear(); notes_.clear(); }
    // Dwell: from entering a cue (Go/Goto) on an executor until the next
    // Go/Goto/Release on that same executor. Open final dwell is closed
    // at `now` when now >= last event wall, else ignored.
    [[nodiscard]] std::map<double, CueDwellStats> dwellStats(
        ExecId exec, double now = -1.0) const;
    // Expected cue order vs actual GOs on one executor.
    [[nodiscard]] std::vector<double> missedCues(
        ExecId exec, const std::vector<double>& expected) const;
    // GOs that went backwards / repeated without a GoBack in between.
    [[nodiscard]] std::vector<std::string> orderViolations(ExecId exec) const;
    // Planned (cue, tcSec) vs first actual firing TC per cue.
    [[nodiscard]] std::vector<PlanDeviation> compareToPlan(
        ExecId exec,
        const std::vector<std::pair<double, double>>& planned) const;
    [[nodiscard]] double showDurationSec() const;  // last - first wall
    [[nodiscard]] int countKind(LogKind k) const;

    // Rehearsal notes.
    Status addNote(RehearsalNote note);
    Status resolveNotes(double cue);  // mark all notes on a cue resolved
    [[nodiscard]] std::vector<RehearsalNote> notesFor(double cue) const;
    [[nodiscard]] std::vector<RehearsalNote> openNotes(
        NoteSeverity minSeverity = NoteSeverity::Info) const;
    [[nodiscard]] std::vector<RehearsalNote> searchNotes(
        std::string_view needle) const;  // case-insensitive substring
    [[nodiscard]] const std::vector<RehearsalNote>& notes() const {
        return notes_;
    }

    [[nodiscard]] std::string describe() const;
    [[nodiscard]] std::string serialize() const;
    Status deserialize(const std::string& text);  // strict, atomic

  private:
    std::vector<LogEvent> events_;
    std::vector<RehearsalNote> notes_;
};

// Printable cue sheet (text) and CSV, incl. open rehearsal notes.
[[nodiscard]] std::string cueSheet(const Sequence& seq,
                                   const ShowLog* log = nullptr);
[[nodiscard]] std::string cueSheetCsv(const Sequence& seq,
                                      const ShowLog* log = nullptr);

// ------------------------------------------------------------ checkpoints
struct ExecSnapshot {
    ExecId id{};
    int seqId = 0;       // 0 = unassigned
    double cue = 0.0;    // current cue, 0 = none/off
    double fader = 0.0;  // 0..1
    bool active = false;
    int priority = 0;
    bool operator==(const ExecSnapshot&) const = default;
};
struct Checkpoint {
    std::string name;
    double takenAt = 0.0;
    int page = 1;
    double grandMaster = 1.0;
    bool blackout = false;
    std::vector<ExecSnapshot> executors;
    [[nodiscard]] const ExecSnapshot* find(ExecId id) const;
    [[nodiscard]] std::vector<std::string> validate(
        const std::set<ExecId>& knownExecs = {},
        const std::set<int>& knownSeqs = {}) const;
    [[nodiscard]] std::string describe() const;
};
struct CheckpointChange {
    ExecId exec{};        // {0,0} = global (page/master/blackout)
    std::string what;     // human-readable old -> new
};
[[nodiscard]] std::vector<CheckpointChange> diffCheckpoints(
    const Checkpoint& from, const Checkpoint& to);

enum class RestoreStepKind {
    PageChange, Release, GotoCue, SetFader, GrandMaster, Blackout
};
struct RestoreStep {
    RestoreStepKind kind;
    ExecId exec{};
    double value = 0.0;   // cue / fader / master / page / blackout 0|1
    double fadeSec = 0.0;
    [[nodiscard]] std::string describe() const;
};
// Ordered, previewable plan to get from `from` to `to`: page first,
// releases of executors that must go dark, gotos, faders, master,
// blackout last. Unchanged executors produce no steps.
[[nodiscard]] std::vector<RestoreStep> restorePlan(const Checkpoint& from,
                                                   const Checkpoint& to,
                                                   double fadeSec = 2.0);

class CheckpointBank {
  public:
    Status add(Checkpoint cp);  // unique non-empty name; replaces same name
    Status remove(const std::string& name);
    [[nodiscard]] const Checkpoint* get(const std::string& name) const;
    [[nodiscard]] std::vector<std::string> names() const;
    [[nodiscard]] std::size_t size() const { return byName_.size(); }
    [[nodiscard]] std::string describe() const;
    [[nodiscard]] std::string serialize() const;
    Status deserialize(const std::string& text);  // strict, atomic

  private:
    std::map<std::string, Checkpoint> byName_;
};

// Perf budget (tests/play4): 200-cue mark plan + 10k trigger polls over
// 500 triggers + 10k guard requests < 1 s on the test machine.
inline constexpr double kPerfBudgetSec = 1.0;

}  // namespace lumen::play4
