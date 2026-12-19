#pragma once
// LUMEN playback2: executor / playback depth layer.
//
// A self-contained, deterministic (caller-supplied virtual clock, seconds)
// multi-executor playback engine. It sits above the core console slice
// (single sequence + bare executors) and below any UI / surface / engine
// integration: it produces arbitrated parameter values, never DMX, and has
// no physical-output path (demo-mode safe by construction).
//
// Model
//   Sequence  ordered cues (fractional numbers), tracking or cue-only,
//             optional block cues, per-cue timing (delay/fade in+out,
//             per-attribute-class overrides, curves, follow, timecode).
//   Executor  a page+slot control assigned to a sequence (the same sequence
//             may be assigned to many executors; each plays independently).
//             Fader mode, button mode, priority, release mode, chase,
//             exclusive group, kill protection, fixed-across-pages.
//   Page      named bank of executor slots; page changes can keep, release
//             or fade-release non-fixed executors; fader pickup re-arms.
//
// Arbitration (per parameter, explainable via explain())
//   1. Candidates come from executors that are on (fading in / active /
//      paused / releasing / flashing / temp / crossfading).
//   2. The highest priority tier present for that parameter wins outright:
//      a high-priority executor holding a parameter at 0 therefore blocks
//      lower-priority executors for that parameter (only that parameter).
//   3. Within the winning tier: intensity merges HTP (highest scaled value
//      wins); every other class merges LTP (most recently asserted wins —
//      GO / goto / toggle-on / flash-on / assert bump the assertion order).
//   4. Swap (solo flash) suppresses intensity from non-swap executors at
//      equal or lower priority while held. Inhibit executors scale down
//      intensity won by tiers below their priority. Grand master and
//      blackout (with fade) scale intensity last.
//
// Fader scaling: a Master fader scales intensity only; non-intensity values
// assert while the executor is on (release or auto-stop to drop them).
// Temp blends toward the cue; Crossfade is a manual A/B cue crossfade;
// Speed/Rate faders drive chase/follow/fade rate instead of level;
// Inhibit and GrandMaster faders drive those masters.
//
// Everything is copyable: snapshot/restore (undo) is a plain copy, and
// previewGo() evaluates a hypothetical GO on a copy (AI preview hook).
// No wall clock, no threads, no allocation-free claim: evaluate() is
// control/frame-rate with small maps; see tests for the measured budget.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::playback2 {

// A parameter is an opaque slot id chosen by the caller, e.g.
// fixtureId*100 + attributeIndex. Values are normalized 0..1.
using ParamId = int;

enum class AttrClass { Intensity, Position, Color, Beam, Other };

struct ParamValue {
    double value = 0.0;  // 0..1
    AttrClass cls = AttrClass::Other;
};
using ValueMap = std::map<ParamId, ParamValue>;

struct Status {
    bool ok = false;
    std::string error;  // empty when ok
    explicit operator bool() const { return ok; }
    static Status success() { return {true, {}}; }
    static Status fail(std::string e) { return {false, std::move(e)}; }
};

// ------------------------------------------------------------------ curves
enum class CurveKind {
    Linear, EaseIn, EaseOut, EaseInOut, Sine, Exponential, Logarithmic,
    SnapEnd,   // hold start value, jump at t=1
    SnapStart, // jump immediately
    Bezier     // cubic-bezier(x1,y1,x2,y2), CSS-style control points
};

struct Curve {
    CurveKind kind = CurveKind::Linear;
    double x1 = 0.42, y1 = 0.0, x2 = 0.58, y2 = 1.0;  // Bezier only
    [[nodiscard]] double sample(double t01) const;    // t clamped 0..1
    [[nodiscard]] bool valid(std::string* why = nullptr) const;
    static Curve linear() { return {}; }
    static Curve easeInOut() { Curve c; c.kind = CurveKind::EaseInOut; return c; }
    static Curve bezier(double x1, double y1, double x2, double y2) {
        Curve c; c.kind = CurveKind::Bezier; c.x1 = x1; c.y1 = y1; c.x2 = x2; c.y2 = y2;
        return c;
    }
};

// ------------------------------------------------------------------ timing
struct ClassTiming {  // per-attribute-class override inside a cue
    std::optional<double> delayIn, fadeIn, delayOut, fadeOut;
    std::optional<Curve> curveIn, curveOut;
};

enum class TriggerMode { Go, Follow, Timecode };

struct CueTiming {
    double delayIn = 0.0, fadeIn = 0.0;    // seconds, >= 0
    double delayOut = 0.0, fadeOut = 0.0;  // used for params leaving / release
    Curve curveIn, curveOut;
    std::map<AttrClass, ClassTiming> perClass;
    // Follow: seconds after this cue's fade-in completes before auto-GO to
    // the next cue. <0 = no follow. Only with TriggerMode::Follow.
    double followTime = -1.0;
    TriggerMode trigger = TriggerMode::Go;
    double timecodeSec = -1.0;  // TriggerMode::Timecode: fire at this TC
    bool assertOnFollow = false;  // follow re-asserts LTP even if same values
};

struct Cue {
    double number = 1.0;  // fractional allowed (1.5), > 0, unique per sequence
    std::string name;
    ValueMap values;
    CueTiming timing;
    bool block = false;  // tracking: stop values tracking in from before
};

enum class ChaseDirection { Forward, Reverse, Bounce, Random };

struct ChaseConfig {
    bool enabled = false;
    double bpm = 120.0;          // steps per minute at beatDivision 1
    double beatDivision = 1.0;   // 2 = two steps per beat, 0.5 = step/2 beats
    double fadeRatio = 0.5;      // fade = step duration * ratio (0 = snap)
    Curve curve;                 // step crossfade curve
    ChaseDirection direction = ChaseDirection::Forward;
    std::uint32_t seed = 1;      // Random direction: deterministic, no repeat
    bool oneShot = false;        // stop (and release) after one full cycle
    bool startOnGo = true;       // GO starts the chase; GO again = next step
    [[nodiscard]] double stepSeconds() const;  // 60/bpm/division, 0 if invalid
};

struct Sequence {
    int id = 1;
    std::string name;
    bool tracking = true;  // false = cue-only (values do not track forward)
    bool loop = false;     // GO past the last cue wraps to the first
    ChaseConfig chase;     // default chase for executors playing this sequence
    std::vector<Cue> cues; // kept sorted by number by the engine

    [[nodiscard]] const Cue* cue(double number) const;
    // Settled values of cue `index` with tracking/block applied.
    [[nodiscard]] ValueMap trackedValues(std::size_t index) const;
};

// ---------------------------------------------------------------- executor
struct ExecId {
    int page = 1, slot = 1;
    bool operator==(const ExecId&) const = default;
    auto operator<=>(const ExecId&) const = default;
};

enum class FaderMode {
    Master,     // scales intensity
    Crossfade,  // manual A/B crossfade to the next cue (GO arms it)
    Temp,       // proportional temporary: blend in/out with the fader
    Speed,      // 0..1 -> chase/follow rate 0..2x, intensity full
    Rate,       // 0..1 -> rate 0.25..4x (log, 0.5 = 1x), intensity full
    Inhibit,    // limits lower-priority intensity (0 = killed, full = no limit)
    GrandMaster // drives the engine grand master
};

enum class ButtonMode {
    Go, Toggle, Flash, Swap, Temp, Release, GoBack, Pause, Tap, KillOthers
};

enum class ReleaseMode {
    Instant,     // off now
    Fade,        // fade out over releaseFade seconds
    CueTiming,   // fade out with the current cue's fadeOut/delayOut/curveOut
    FaderZero    // only release when the fader reaches 0 (manual release
                 // requests are remembered and honoured at fader 0)
};

enum class PickupMode { Jump, Pickup, Scale };  // physical fader takeover

// Named priority tiers; any int in [-100,100] is allowed.
inline constexpr int kPrioritySwap = 90;
inline constexpr int kPrioritySuper = 50;
inline constexpr int kPriorityHigh = 20;
inline constexpr int kPriorityNormal = 0;
inline constexpr int kPriorityLow = -20;

struct ExecutorConfig {
    ExecId id;
    std::string name;
    int sequenceId = 0;  // 0 = unassigned (masters may stay unassigned)
    int priority = kPriorityNormal;
    FaderMode faderMode = FaderMode::Master;
    ButtonMode buttonMode = ButtonMode::Go;
    ReleaseMode releaseMode = ReleaseMode::Fade;
    double releaseFade = 1.0;      // seconds, ReleaseMode::Fade
    bool autoStart = true;         // fader raised from 0 starts playback
    bool autoStop = true;          // fader to 0 releases (Master/Temp)
    bool fixed = false;            // pinned: visible/controllable on all pages
    bool killProtect = false;      // immune to kill-others / exclusive groups
    int exclusiveGroup = 0;        // !=0: starting one releases group peers
    bool restartOnGoAtEnd = false; // GO at last cue restarts (else no-op)
    PickupMode pickup = PickupMode::Jump;
    std::optional<ChaseConfig> chase;  // overrides the sequence chase
    double defaultFade = -1.0;     // >=0: overrides cue fadeIn on GO
};

struct Page {
    int number = 1;
    std::string name;
};

enum class PageChangeMode { KeepActive, ReleaseNonFixed, FadeNonFixed };

enum class ExecState { Off, FadingIn, Active, Paused, Releasing };

struct ExecutorView {  // read-only snapshot for UI / diagnostics
    ExecutorConfig config;
    ExecState state = ExecState::Off;
    double fader = 0.0;         // logical fader 0..1
    double level = 0.0;         // effective intensity level right now
    double currentCue = -1.0;   // cue number, -1 = none
    double nextCue = -1.0;
    double fadeProgress = 1.0;  // 0..1 of the running transition
    bool flash = false, swap = false, chaseRunning = false, paused = false;
    double rate = 1.0;          // effective rate multiplier
    double chaseBpm = 0.0;
    std::uint64_t assertionSeq = 0;
};

// ---------------------------------------------------------------- tap sync
// Robust tap tempo: median of recent intervals, outlier rejection, timeout
// reset, phase (next-beat) tracking for chase/beat alignment.
class TapSync {
public:
    double timeoutSec = 2.0;   // gap that restarts tapping
    double minBpm = 20.0, maxBpm = 300.0;
    void tap(double now);
    void reset();
    [[nodiscard]] double bpm() const;        // 0 until >= 2 taps
    [[nodiscard]] std::size_t tapCount() const { return taps_.size(); }
    [[nodiscard]] double lastTap() const { return taps_.empty() ? -1 : taps_.back(); }
    // Next beat time >= now on the tap grid (phase from the last tap).
    [[nodiscard]] double nextBeat(double now) const;
    void doubleTempo();  // bpm x2 (clamped), keeps phase
    void halfTempo();
    void nudge(double seconds);  // shift phase
private:
    std::vector<double> taps_;
    double bpmOverride_ = 0.0;   // set by double/half
    double phaseShift_ = 0.0;
};

// ------------------------------------------------------------- arbitration
struct Candidate {
    ExecId exec;
    int priority = 0;
    std::uint64_t assertionSeq = 0;
    double rawValue = 0.0;     // before fader scaling
    double scaledValue = 0.0;  // after fader/flash/temp scaling
    bool winner = false;
};

struct Explanation {
    ParamId param = 0;
    bool present = false;
    double value = 0.0;  // final arbitrated value (pre grand master)
    std::optional<ExecId> winner;
    std::string reason;  // human-readable, for UI / AI explain hook
    std::vector<Candidate> candidates;  // sorted by priority, then seq
    double inhibitFactor = 1.0;
    bool swapSuppressed = false;
};

struct Diagnostics {
    std::size_t sequences = 0, cues = 0, executors = 0, pages = 0;
    std::size_t activeExecutors = 0, releasingExecutors = 0;
    std::size_t conflictedParams = 0;  // params with >1 candidate
    std::vector<std::string> warnings; // from validate()
};

struct ReleaseAllOptions {
    bool includeFixed = false;
    bool includeProtected = false;
    int maxPriority = 100;  // only release at or below this priority
    std::optional<ReleaseMode> mode;  // override per-executor mode
    double fade = -1.0;               // override fade seconds if >= 0
};

// ------------------------------------------------------------------ engine
class PlaybackEngine {
public:
    // ---- structure (control rate) ----
    Status addSequence(Sequence sequence);       // replaces same id
    Status removeSequence(int id);               // fails if assigned+active
    [[nodiscard]] const Sequence* sequence(int id) const;
    [[nodiscard]] std::vector<int> sequenceIds() const;
    Status addCue(int sequenceId, Cue cue);      // replaces same number
    Status removeCue(int sequenceId, double number);

    Status addPage(Page page);                   // replaces same number (name)
    Status removePage(int number);               // fails if it has active execs
    Status copyPage(int from, int to, bool overwrite = false);
    [[nodiscard]] std::vector<Page> pages() const;
    [[nodiscard]] int currentPage() const { return currentPage_; }
    Status setPage(int number, double now,
                   PageChangeMode mode = PageChangeMode::KeepActive);
    Status nextPage(double now, PageChangeMode mode = PageChangeMode::KeepActive);
    Status prevPage(double now, PageChangeMode mode = PageChangeMode::KeepActive);

    Status assign(ExecutorConfig config);        // replaces same page+slot
    Status unassign(ExecId id, double now);      // releases first if active
    Status moveExecutor(ExecId from, ExecId to, bool overwrite = false);
    Status swapExecutors(ExecId a, ExecId b);
    [[nodiscard]] std::optional<ExecutorView> view(ExecId id, double now) const;
    [[nodiscard]] std::vector<ExecutorView> views(double now) const;
    // Slot lookup on the current page, falling back to a fixed executor
    // with that slot on another page.
    [[nodiscard]] std::optional<ExecId> resolveSlot(int slot) const;

    // ---- transport (all take the virtual clock) ----
    Status go(ExecId id, double now);
    Status go(ExecId id, double now, double fadeOverride);  // >=0 replaces fadeIn
    Status goBack(ExecId id, double now, double fadeOverride = -1.0);
    Status gotoCue(ExecId id, double cueNumber, double now,
                   double fadeOverride = -1.0);
    Status assertCue(ExecId id, double now);  // re-assert LTP, no value change
    Status release(ExecId id, double now);
    Status release(ExecId id, double now, ReleaseMode mode, double fade = -1.0);
    int releaseAll(double now, const ReleaseAllOptions& opts = {});
    Status pause(ExecId id, double now, bool paused = true);
    void pauseAll(double now, bool paused = true);
    // Button press/release honouring the executor's ButtonMode.
    Status button(ExecId id, bool pressed, double now);
    Status setFlash(ExecId id, bool on, double now);
    Status setSwap(ExecId id, bool on, double now);
    Status setTemp(ExecId id, bool held, double now);  // ramps with releaseFade
    // Logical fader (UI). Physical fader honours pickup takeover.
    Status setFader(ExecId id, double value01, double now);
    Status setFaderPhysical(ExecId id, double value01, double now);
    Status killOthers(ExecId id, double now);  // release peers (protected safe)

    // ---- chase / tap / beat sync ----
    Status setChaseRunning(ExecId id, bool running, double now);
    Status chaseStep(ExecId id, double now);   // manual step (tap-step)
    Status tap(ExecId id, double now);         // tap tempo -> chase bpm+phase
    Status setChaseBpm(ExecId id, double bpm, double now);
    void tapGlobal(double now);                // speed-master tap
    [[nodiscard]] double globalBpm() const { return tap_.bpm(); }
    // External beat grid (audio analysis): align running chases to it.
    void syncBeat(double now, double bpm);
    void setGlobalRate(double rate);           // 0.05..8, chase/follow/fades
    [[nodiscard]] double globalRate() const { return globalRate_; }

    // ---- masters ----
    void setGrandMaster(double v01);
    [[nodiscard]] double grandMaster() const { return grandMaster_; }
    void setBlackout(bool on, double now, double fade = 0.0);
    [[nodiscard]] bool blackout() const { return blackoutOn_; }
    [[nodiscard]] double blackoutLevel(double now) const;  // 1 = fully black

    // ---- timecode ----
    // Fire timecode-triggered cues on active executors. Seeking backwards
    // re-arms; a forward jump fires only the latest due cue per executor.
    void tickTimecode(double timecodeSec, double now);

    // ---- evaluation ----
    void tick(double now);  // follows, chase steps, releases, temp ramps
    // Arbitrated output at `now` (ticks first). Grand master + blackout
    // applied to intensity. Params with no candidate are absent.
    ValueMap evaluate(double now);
    // One executor's own (pre-arbitration, post-fader) contribution.
    ValueMap contribution(ExecId id, double now);
    [[nodiscard]] Explanation explain(ParamId param, double now) const;
    [[nodiscard]] Diagnostics diagnostics(double now) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    // ---- AI hooks: read / preview / explain (apply = normal mutators) ----
    [[nodiscard]] std::string describeState(double now) const;
    // Output if GO were pressed now, without mutating this engine, plus
    // the params that would change. Empty status if GO would fail.
    struct Preview { Status status; ValueMap output; std::vector<ParamId> changed; };
    [[nodiscard]] Preview previewGo(ExecId id, double now) const;

    // Remap parameter ids everywhere they are stored: sequence cue values
    // and live executor runtime snapshots (transition from/to, temp).
    // Params absent from the map are dropped. Used when the caller's
    // slot table is rebuilt (patch change).
    void remapParams(const std::map<ParamId, ParamId>& remap);

    // ---- persistence (own text format, versioned) ----
    [[nodiscard]] std::string serialize() const;
    Status deserialize(const std::string& text);  // replaces all state

private:
    struct Runtime {
        ExecutorConfig cfg;
        ExecState state = ExecState::Off;
        int cueIndex = -1;
        double fader = 0.0;
        double physicalFader = 0.0;
        bool pickupArmed = false;
        double pickupFromPhysical = 0.0, pickupFromLogical = 0.0;
        bool flash = false, swap = false;
        double tempLevel = 0.0;       // 0..1 ramped temp hold
        int tempDirection = 0;        // +1 ramping in, -1 out, 0 settled
        double tempStamp = 0.0;
        ValueMap fromValues, targetValues;
        double transitionStart = 0.0;
        CueTiming transitionTiming;   // resolved (rate-scaled) timing
        bool releasing = false;
        double releaseStart = 0.0, releaseDuration = 0.0;
        Curve releaseCurve;
        bool releasePendingFaderZero = false;
        double releaseLevel = 1.0;    // level captured when release began
        bool tempStarted = false;     // temp hold started this playback
        bool flashStarted = false;    // flash/swap started this playback
        ValueMap tempFrom;            // snapshot temp blends from
        // crossfade
        bool crossfadeArmed = false;
        int crossfadeFromIndex = -1, crossfadeToIndex = -1;
        double crossfadeProgress = 0.0;
        // chase
        bool chaseRunning = false;
        double chaseNextStep = 0.0;
        int chaseDirectionSign = 1;
        std::uint32_t chaseRng = 1;
        int chaseStepsDone = 0;
        std::optional<ChaseConfig> chaseOverride;  // tap/bpm changes
        TapSync tap;
        double followDeadline = -1.0;
        bool paused = false;
        double pausedAt = 0.0;
        std::uint64_t assertionSeq = 0;
        double lastTimecode = -1.0;
    };
    std::map<int, Sequence> sequences_;
    std::map<int, Page> pages_{{1, Page{1, "Page 1"}}};
    std::map<ExecId, Runtime> execs_;
    int currentPage_ = 1;
    double grandMaster_ = 1.0;
    bool blackoutOn_ = false;
    double blackoutFrom_ = 0.0, blackoutStart_ = 0.0, blackoutFade_ = 0.0;
    double globalRate_ = 1.0;
    TapSync tap_;
    std::uint64_t nextSeq_ = 1;
    double lastTick_ = 0.0;

    Runtime* find(ExecId id);
    const Runtime* find(ExecId id) const;
    Status requireExec(ExecId id, Runtime*& out);
    [[nodiscard]] ChaseConfig chaseOf(const Runtime& r) const;
    [[nodiscard]] double rateOf(const Runtime& r) const;
    [[nodiscard]] ValueMap rawValues(const Runtime& r, double now) const;
    [[nodiscard]] double levelOf(const Runtime& r, double now) const;
    [[nodiscard]] bool isOn(const Runtime& r) const;
    void bump(Runtime& r) { r.assertionSeq = nextSeq_++; }
    void startTransition(Runtime& r, int cueIndex, double now,
                         double fadeOverride, const CueTiming* timingOverride);
    Status startPlayback(Runtime& r, double now);  // first cue / chase start
    void beginRelease(Runtime& r, double now, ReleaseMode mode, double fade,
                      double levelOverride = -1.0);
    void finishRelease(Runtime& r);
    void armFollow(Runtime& r, double now);
    void chaseAdvance(Runtime& r, double now, bool manual);
    double tempLevelAt(const Runtime& r, double now) const;
    struct Cand { const Runtime* r; ParamValue raw; double scaled; };
    [[nodiscard]] std::map<ParamId, std::vector<Cand>> collect(double now) const;
};

const char* toString(AttrClass c);
const char* toString(FaderMode m);
const char* toString(ButtonMode m);
const char* toString(ReleaseMode m);
const char* toString(ExecState s);
const char* toString(CurveKind k);

}  // namespace lumen::playback2
