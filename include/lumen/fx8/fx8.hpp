#pragma once
// LUMEN fx8 — effect performance layer (depth 8).
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx2..fx7 GENERATE effect values (phasers, bitmaps, forms, recipes, node
// graphs, generative scenes). fx8 is the layer that PERFORMS them live:
//   * Lifecycle — go / pause / resume / release / stomp / flash / temp /
//     restart / kill-others / release-all, with per-instance delay, fade
//     curves, auto-release, protected instances and beat-quantised
//     scheduled commands. (Closes the long-planned stop/release/stomp
//     semantics: stomp = instant kill back to base, release = faded out,
//     hold = release-proof until stomped.)
//   * Arbitration — caller-fed contribution frames (one per instance,
//     produced by fx2..fx7 cooks; NaN = not driven) are composited over
//     the base frame by priority, with per-attribute HTP / LTP / priority
//     modes, fx3 blend modes, fixture masks and attribute allow-lists.
//   * Masters — grand master, faded blackout, inhibitive cap, group
//     masters and a rate master (reported per instance for the caller).
//   * Safety — photosensitivity strobe limiter (rolling flash-rate cap
//     per fixture), pan/tilt slew-rate limiting, NaN sanitising and
//     0..1 clamping of every output cell. Nothing here transmits.
//   * Timeline choreography — clips on tracks over a tempo map, markers/
//     sections, loop region, enter/exit events, seek; a cooked show can
//     play its timeline, driving instance go/release + clip level caps.
//   * Snapshots — capture instance levels/states and morph back to them.
// Cook once against fixture count/groups/attributes, then evaluate()
// allocation-free. Deterministic: same defs + inputs = same frames.
//
// Performance contract: CookedShow8::evaluate() performs ZERO heap
// allocations. Budget: 1000 fixtures x 8 attributes x 8 instances
// < 3 ms/frame (kPerfBudgetMs1000, benchmarked in tests/fx8).
#include "lumen/fx2/phaser.hpp"
#include "lumen/fx3/fx3.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx8 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
using fx3::BlendMode;

inline constexpr double kPerfBudgetMs1000 = 3.0; // 1000 fx x 8 attrs x 8 inst
inline constexpr std::size_t kMaxInstances = 256;
inline constexpr std::size_t kMaxClips = 4096;

// ------------------------------------------------------------------ helpers
enum class FadeCurve { Linear, Smooth, Exponential, SCurve, Step, Log };
[[nodiscard]] std::string_view fadeCurveName(FadeCurve c) noexcept;
[[nodiscard]] bool fadeCurveFromName(std::string_view name, FadeCurve& out) noexcept;
// Fade shape at t (clamped 0..1): 0 at t=0, 1 at t=1 for every curve.
[[nodiscard]] double fadeCurveValue(FadeCurve c, double t) noexcept;
// Next launch beat at/after `beat` on a `quantum` grid (quantum<=0: beat).
[[nodiscard]] double quantizeBeat(double beat, double quantum) noexcept;
// Intensity attributes scaled by grand master / blackout.
[[nodiscard]] bool isIntensityAttr(AttributeId a) noexcept;

// ------------------------------------------------------------------ timeline
struct TempoSegment {
    double startBeat = 0;
    double bpm = 120;
    bool operator==(const TempoSegment&) const = default;
};
struct Clip8 {
    std::string name;
    int instance = -1;          // index into Show8::instances
    int track = 0;
    double startBeat = 0;
    double lengthBeats = 4;
    double fadeInBeats = 0, fadeOutBeats = 0; // level-cap envelope
    double level = 1.0;         // peak cap 0..1
    bool enabled = true, locked = false;
    bool operator==(const Clip8&) const = default;
};
struct Marker8 {
    std::string name;
    std::string section;        // e.g. "verse", "drop"
    double beat = 0;
    bool operator==(const Marker8&) const = default;
};
enum class TimelineEventKind { ClipEnter, ClipExit, Marker };
struct TimelineEvent {
    double beat = 0;
    TimelineEventKind kind = TimelineEventKind::ClipEnter;
    std::size_t index = 0;      // clip or marker index
};

class Timeline8 {
public:
    std::vector<Clip8> clips;
    std::vector<Marker8> markers;
    std::vector<TempoSegment> tempo{{0, 120}};
    bool loopEnabled = false;
    double loopStartBeat = 0, loopEndBeat = 16;

    int addClip(Clip8 c);                       // index or -1 if full
    bool removeClip(std::size_t i);             // locked clips refuse
    int duplicateClip(std::size_t i, double offsetBeats = 0);
    bool moveClip(std::size_t i, double startBeat, int track);
    bool trimClip(std::size_t i, double startBeat, double lengthBeats);
    int splitClip(std::size_t i, double atBeat); // new clip index or -1
    int addMarker(Marker8 m);
    bool removeMarker(std::size_t i);
    void setTempo(std::vector<TempoSegment> segs); // sorted, bpm clamped
    [[nodiscard]] double bpmAt(double beat) const noexcept;
    [[nodiscard]] double beatToSec(double beat) const noexcept;
    [[nodiscard]] double secToBeat(double sec) const noexcept;
    [[nodiscard]] double durationBeats() const noexcept;
    [[nodiscard]] std::vector<std::size_t> activeAt(double beat) const;
    // Clip level cap at a beat (0 outside, fade envelope inside).
    [[nodiscard]] double clipLevelAt(const Clip8& c, double beat) const noexcept;
    // Events with beat in (b0, b1]; wrap is the caller's two calls.
    [[nodiscard]] std::vector<TimelineEvent> eventsBetween(double b0, double b1) const;
    [[nodiscard]] const Marker8* markerAtOrBefore(double beat) const noexcept;
    [[nodiscard]] std::vector<Issue> validate(std::size_t instanceCount) const;
    bool operator==(const Timeline8& o) const;
};

// ------------------------------------------------------------------ instances
enum class ReleaseMode { Fade, Stomp, Hold };
[[nodiscard]] std::string_view releaseModeName(ReleaseMode m) noexcept;
[[nodiscard]] bool releaseModeFromName(std::string_view name, ReleaseMode& out) noexcept;
enum class MaskMode8 { All, Odd, Even, EveryN, Range, Group, ExplicitIds };
[[nodiscard]] std::string_view maskModeName(MaskMode8 m) noexcept;
[[nodiscard]] bool maskModeFromName(std::string_view name, MaskMode8& out) noexcept;
enum class Arbitration { Priority, Ltp, Htp };
[[nodiscard]] std::string_view arbitrationName(Arbitration a) noexcept;
[[nodiscard]] bool arbitrationFromName(std::string_view name, Arbitration& out) noexcept;

struct InstanceDef {
    std::string name = "Effect";
    std::string sourceRef;      // fx2..fx7 preset/scene reference (opaque)
    int priority = 0;           // higher wins in Priority arbitration
    BlendMode blend = BlendMode::Replace;
    bool enabled = true;
    bool protect = false;       // immune to kill-others / release-all
    // Fixture mask + attribute allow-list (empty attributes = all).
    MaskMode8 mask = MaskMode8::All;
    int maskEveryN = 2, maskOffset = 0, maskBegin = 0, maskEnd = -1, maskGroup = 0;
    std::vector<int> explicitIds;
    std::vector<AttributeId> attributes;
    // Lifecycle timing.
    double delayInSec = 0, fadeInSec = 1.0;
    double delayOutSec = 0, fadeOutSec = 1.0;
    FadeCurve fadeInCurve = FadeCurve::Smooth;
    FadeCurve fadeOutCurve = FadeCurve::Smooth;
    ReleaseMode releaseMode = ReleaseMode::Fade;
    double autoReleaseSec = -1; // >0: release after this long Running
    double flashLevel = 1.0;    // momentary flash contribution level
    bool killOthersOnGo = false;
    int killGroup = -1;         // >=0: kill-others only within this group
    int masterGroup = -1;       // >=0: scaled by that group master
    bool inhibitiveApplies = true;
    double rateScale = 1.0, sizeScale = 1.0; // reported, caller applies
    [[nodiscard]] std::vector<Issue> validate() const;
    bool operator==(const InstanceDef&) const = default;
};
[[nodiscard]] InstanceDef makeInstance(std::string name, std::string sourceRef = "");

struct MasterConfig {
    double grand = 1.0;             // scales intensity attributes
    bool blackout = false;
    double blackoutFadeSec = 0.5;   // 0 = instant
    double inhibitive = 1.0;        // cap on the Dimmer attribute
    double rateMaster = 1.0;        // multiplies every effectiveRate()
    std::map<int, double> groupMasters; // masterGroup -> level 0..1
    bool operator==(const MasterConfig&) const = default;
};
struct SafetyConfig {
    bool strobeLimit = true;
    double maxFlashesPerSec = 3.0;  // per fixture, rolling 1 s window
    double flashThreshold = 0.5;    // dimmer rising-crossing level
    double safeLevel = 0.2;         // dimmer clamp while over the limit
    double slewPerSec = 0.0;        // >0: max |delta|/s on slewAttrs
    std::vector<AttributeId> slewAttrs{attr::Pan, attr::Tilt};
    bool operator==(const SafetyConfig&) const = default;
};

// ------------------------------------------------------------------ show
class Show8 {
public:
    std::string name = "Show";
    std::string category;
    std::vector<std::string> tags;
    std::vector<InstanceDef> instances;
    Timeline8 timeline;
    MasterConfig masters;
    SafetyConfig safety;
    // Per-attribute arbitration; unlisted attributes use Priority.
    std::vector<std::pair<AttributeId, Arbitration>> attrModes;

    int add(InstanceDef d);                 // index or -1 if full
    bool remove(std::size_t i);
    int duplicate(std::size_t i);
    bool move(std::size_t from, std::size_t to);
    [[nodiscard]] InstanceDef* at(std::size_t i) noexcept;
    [[nodiscard]] const InstanceDef* at(std::size_t i) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return instances.size(); }
    [[nodiscard]] std::vector<std::size_t> search(std::string_view query) const;
    std::size_t setEnabledForPriority(int priority, bool on); // batch edit
    void setAttrMode(AttributeId a, Arbitration m);
    [[nodiscard]] Arbitration attrMode(AttributeId a) const noexcept;
    [[nodiscard]] std::vector<Issue> validate() const;
    bool operator==(const Show8& o) const;
};

class ShowHistory8 {
public:
    void push(Show8 state);
    [[nodiscard]] bool undo(Show8& current);
    [[nodiscard]] bool redo(Show8& current);
    [[nodiscard]] bool canUndo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !redo_.empty(); }
    void clear() { undo_.clear(); redo_.clear(); }
    std::size_t capacity = 64;
private:
    std::vector<Show8> undo_, redo_;
};

// Text interchange (stable, line-based; fromText leaves `out` untouched
// on error). Instances, timeline, masters, safety and attr modes travel.
[[nodiscard]] std::string showToText(const Show8& s);
[[nodiscard]] bool showFromText(std::string_view text, Show8& out,
                                std::string* error = nullptr);

// ------------------------------------------------------------------ runtime
enum class InstanceState { Idle, DelayIn, FadingIn, Running, Paused,
                           DelayOut, FadingOut };
[[nodiscard]] std::string_view instanceStateName(InstanceState s) noexcept;
enum class CommandKind { Go, Release, Stomp, Toggle, Pause, Resume, Restart,
                         FlashOn, FlashOff, KillOthers, ReleaseAll };
[[nodiscard]] std::string_view commandName(CommandKind c) noexcept;
[[nodiscard]] bool commandFromName(std::string_view name, CommandKind& out) noexcept;
struct ScheduledCommand {
    double atBeat = 0;
    CommandKind kind = CommandKind::Go;
    int instance = -1;          // -1 for ReleaseAll
    bool fired = false;
    bool operator==(const ScheduledCommand&) const = default;
};

struct CookContext8 {
    int fixtureCount = 0;
    std::vector<int> fixtureGroups;         // per fixture, may be empty
    std::vector<AttributeId> attributes;    // columns
    bool strict = false;                    // any error fails the whole cook
};
struct EvalInput8 {
    double dtSec = 1.0 / 60.0;
    double bpm = 120.0;
    double beatPosition = 0.0;  // for scheduled commands
    double energy = 0.5;        // caller-fed, reserved for analysis hooks
};
struct FrameStats8 {
    int activeInstances = 0;
    int drivenCells = 0;        // cells written by >=1 instance
    int conflicts = 0;          // cells driven by >=2 same-priority instances
    int limiterHits = 0;        // strobe clamps + slew clamps this frame
    double peak = 0, meanLevel = 0;
};
struct Snapshot8 {
    std::vector<double> levels; // envelope level per instance
    std::vector<int> states;    // InstanceState per instance
    double grand = 1.0;
    bool operator==(const Snapshot8&) const = default;
};

struct CookResult8;
class CookedShow8 {
public:
    CookedShow8() = default;
    [[nodiscard]] bool valid() const noexcept { return fixtureCount_ > 0; }
    [[nodiscard]] std::size_t instanceCount() const noexcept { return rt_.size(); }
    [[nodiscard]] int fixtureCount() const noexcept { return fixtureCount_; }
    [[nodiscard]] std::span<const AttributeId> attributes() const noexcept { return attrs_; }
    [[nodiscard]] double elapsed() const noexcept { return elapsed_; }
    [[nodiscard]] const FrameStats8& stats() const noexcept { return stats_; }
    [[nodiscard]] long long totalLimiterHits() const noexcept { return totalLimiterHits_; }

    // Lifecycle commands. Return false for bad index / disabled / no-op
    // (e.g. releasing a Hold instance, pausing an Idle one).
    bool go(std::size_t i) noexcept;
    bool release(std::size_t i) noexcept;   // honours releaseMode
    bool stomp(std::size_t i) noexcept;     // instant kill, any mode
    bool toggle(std::size_t i) noexcept;
    bool pause(std::size_t i) noexcept;
    bool resume(std::size_t i) noexcept;
    bool restart(std::size_t i) noexcept;   // level 0, then go
    bool flash(std::size_t i, bool on) noexcept;
    bool setTemp(std::size_t i, double level) noexcept; // <0 clears
    bool killOthers(std::size_t i) noexcept;
    std::size_t releaseAll(bool includeProtected = false) noexcept;
    std::size_t stompAll(bool includeProtected = false) noexcept;
    bool command(CommandKind kind, std::size_t i) noexcept;
    // Beat-scheduled commands, fired from evaluate() when beatPosition
    // reaches them. scheduleQuantized snaps to the next quantum grid.
    void schedule(double atBeat, CommandKind kind, int instance);
    void scheduleQuantized(double currentBeat, double quantum,
                           CommandKind kind, int instance);
    [[nodiscard]] std::span<const ScheduledCommand> scheduled() const noexcept {
        return schedule_;
    }
    void clearSchedule() noexcept { schedule_.clear(); }

    // Live masters (seeded from Show8::masters at cook).
    void setGrandMaster(double v) noexcept;
    void setBlackout(bool on) noexcept;
    void setInhibitive(double v) noexcept;
    void setRateMaster(double v) noexcept;
    void setGroupMaster(int group, double v) noexcept;
    [[nodiscard]] double grandMaster() const noexcept { return masters_.grand; }
    [[nodiscard]] bool blackout() const noexcept { return masters_.blackout; }
    [[nodiscard]] double blackoutFactor() const noexcept { return blackoutFactor_; }

    [[nodiscard]] InstanceState state(std::size_t i) const noexcept;
    // Effective contribution level 0..1 (envelope, flash/temp, clip cap,
    // group master). 0 for bad index.
    [[nodiscard]] double level(std::size_t i) const noexcept;
    [[nodiscard]] double effectiveRate(std::size_t i) const noexcept;
    [[nodiscard]] double effectiveSize(std::size_t i) const noexcept;
    [[nodiscard]] bool isFlashing(std::size_t i) const noexcept;

    // Timeline playback (seeded from Show8::timeline at cook).
    void setTimelineEnabled(bool on) noexcept { timelineOn_ = on; }
    [[nodiscard]] bool timelineEnabled() const noexcept { return timelineOn_; }
    [[nodiscard]] double playheadBeat() const noexcept { return playhead_; }
    void seekTimeline(double beat) noexcept; // applies enter/exit diff
    [[nodiscard]] const Marker8* currentMarker() const noexcept;

    [[nodiscard]] Snapshot8 snapshot() const;
    // Morph envelope levels toward the snapshot over fadeSec (0=instant);
    // instances Idle in the snapshot are released, others go.
    void applySnapshot(const Snapshot8& snap, double fadeSec) noexcept;

    void reset() noexcept;      // all Idle, levels 0, limiters cleared
    // Stateful playback. base/out row-major [fixtures x attributes];
    // contributions [instances x fixtures x attributes], NaN = undriven
    // (a short span treats missing instances as undriven). Zero
    // allocations. `out` may alias `base`.
    void evaluate(std::span<const double> base,
                  std::span<const double> contributions,
                  std::span<double> out, const EvalInput8& in) noexcept;

private:
    friend CookResult8 cook(const Show8& s, const CookContext8& ctx);
    struct Runtime {
        InstanceDef def;
        std::vector<char> mask;             // per fixture
        std::vector<char> attrPass;         // per attribute column
        InstanceState state = InstanceState::Idle;
        InstanceState pausedFrom = InstanceState::Running;
        double envelope = 0;                // fade level 0..1
        double fadeFrom = 0, fadeTo = 0, fadeT = 0, fadeDur = 0;
        FadeCurve fadeCurve = FadeCurve::Smooth;
        double delayT = 0;
        double runTime = 0;
        bool flashing = false;
        double temp = -1;                   // <0 = no temp fader
        double clipCap = 1.0;               // timeline cap
        long long seq = 0;                  // activation sequence (LTP)
        double morphFrom = -1, morphTo = 0, morphT = 0, morphDur = 0;
    };
    std::vector<Runtime> rt_;
    int fixtureCount_ = 0;
    std::vector<AttributeId> attrs_;
    std::vector<Arbitration> colMode_;      // per attribute column
    std::vector<char> colIntensity_, colSlew_;
    int dimmerCol_ = -1;
    MasterConfig masters_;
    SafetyConfig safety_;
    Timeline8 timeline_;
    bool timelineOn_ = false;
    double playhead_ = 0;
    std::vector<char> clipActive_;          // per timeline clip
    std::vector<ScheduledCommand> schedule_;
    double blackoutFactor_ = 1.0;
    double elapsed_ = 0;
    long long seqCounter_ = 0;
    FrameStats8 stats_{};
    long long totalLimiterHits_ = 0;
    // Preallocated scratch (evaluate stays allocation-free).
    std::vector<std::size_t> order_;
    std::vector<double> scratch_;           // alias-safe base copy
    std::vector<int> cellPrio_, cellCount_; // conflict detection
    std::vector<char> cellDriven_, cellExempt_;
    std::vector<double> prevOut_;           // slew limiter memory
    bool havePrev_ = false;
    std::vector<char> prevAbove_;           // strobe crossing per fixture
    std::vector<double> flashTimes_;        // fixtures x kFlashRing
    std::vector<int> flashHead_, flashCount_;
    static constexpr int kFlashRing = 32;

    [[nodiscard]] double rawLevel(const Runtime& r) const noexcept;
    void beginFade(Runtime& r, double to, double dur, FadeCurve curve,
                   InstanceState during) noexcept;
    void advanceInstance(Runtime& r, double dt) noexcept;
    void fireScheduled(double beatPosition) noexcept;
    void advanceTimeline(double dt) noexcept;
    void applyClipCaps() noexcept;
};
struct CookResult8 {
    bool ok = false;
    std::vector<Issue> issues;
    CookedShow8 cooked;
};
// Non-strict: invalid instances are dropped (indices of survivors keep
// their relative order; timeline clips pointing at dropped instances are
// disabled) with an error issue. Empty rig/attributes is an error either way.
[[nodiscard]] CookResult8 cook(const Show8& s, const CookContext8& ctx);

// ------------------------------------------------------------------ analysis
struct ShowAnalysis8 {
    int instances = 0, enabled = 0, protectedCount = 0;
    int minPriority = 0, maxPriority = 0;
    int potentialConflicts = 0; // same-priority pairs sharing mask+attrs
    int strobeRisk = 0;         // instances driving Strobe / high flash
    double timelineBeats = 0, timelineSec = 0;
    std::vector<AttributeId> drivenAttributes; // sorted, unique (empty=all)
    bool drivesAllAttributes = false;
    std::vector<std::string> warnings;
};
[[nodiscard]] ShowAnalysis8 analyze(const Show8& s);

// ------------------------------------------------------------------ library
struct ShowEntry8 {
    int id = 0;
    Show8 show;
    std::string category;
    std::vector<std::string> tags;
    bool favorite = false;
    double rating = 0.0;                    // 0..5
    int useCount = 0;
};
enum class ShowSort8 { Name, Category, MostUsed, Rating, FavoritesFirst };
class ShowLibrary8 {
public:
    int store(ShowEntry8 entry, bool overwriteSameName = true);
    [[nodiscard]] const ShowEntry8* recall(int id) const noexcept;
    [[nodiscard]] const ShowEntry8* recallByName(std::string_view name) const noexcept;
    bool remove(int id);
    int duplicate(int id);
    bool rename(int id, std::string name);
    bool setFavorite(int id, bool fav);
    bool setRating(int id, double rating);
    void noteUse(int id);
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }
    [[nodiscard]] std::span<const ShowEntry8> all() const noexcept { return entries_; }
    [[nodiscard]] std::vector<const ShowEntry8*> search(std::string_view query) const;
    [[nodiscard]] std::vector<const ShowEntry8*> filter(std::string_view category,
                                                        bool favoritesOnly = false) const;
    [[nodiscard]] std::vector<const ShowEntry8*> sorted(ShowSort8 by) const;
    std::size_t merge(const ShowLibrary8& other, bool overwrite = false);
    [[nodiscard]] std::vector<Issue> validateAll() const;
    [[nodiscard]] std::string exportText() const;
    int importText(std::string_view text, std::string* error = nullptr); // atomic
    static ShowLibrary8 factory();          // original starter shows
private:
    std::vector<ShowEntry8> entries_;
    int nextId_ = 1;
};

// ------------------------------------------------------------------ AI hooks
// Deterministic, offline. Suggestions are candidates; applying one is the
// caller's validated, undoable edit (ShowHistory8).
struct AiContext8 {
    std::string intent;         // e.g. "techno drop, strobe hits, safe"
    double bpm = 128.0;
    double energy = 0.6;
    std::size_t fixtureCount = 64;
    bool wantTimeline = true;
};
struct ShowSuggestion8 {
    Show8 show;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] ShowSuggestion8 suggestShow(const AiContext8& ctx,
                                          const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explain(const Show8& s);
[[nodiscard]] std::string explainInstance(const InstanceDef& d);

} // namespace lumen::fx8
