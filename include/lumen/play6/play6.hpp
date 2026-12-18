#pragma once
// LUMEN play6: playback depth, sixth layer.
//
// Above playback2 (runtime engine), play2 (editing), play3 (pages /
// follow-hang / crossfade / rate masters), play4 (mark/MIB, timecode,
// cue actions, guard, show log, checkpoints) and play5 (timeline sim,
// blind merge, output limiter, standby, repeats, take compare). play6
// adds the analysis / rehearsal-planning depth those layers leave out,
// without duplicating their models and without any DMX/physical output
// (demo-mode safe). Everything is a pure function of its inputs --
// plans and reports for the caller / AI read+preview hooks, never a
// direct mutation of a live engine:
//
//   * Sequence audit: static lint of a cue stack (duplicate / unsorted
//     numbers, out-of-range values, negative timing, broken follow /
//     timecode triggers, snap jumps, redundant cues, long follow
//     chains, duplicate names) with severities and a 0..100 score.
//   * Transition trajectory: sample one cue-to-cue fade on a virtual
//     clock (per-class delay/fade/curve, fade-out timing for params
//     leaving) and measure peak velocity, intensity dip, snap params
//     and visible (lit) non-intensity moves.
//   * Tracked provenance: for every cue, where each settled value was
//     originally stored, how many cues it has tracked through, and
//     which values are stale (carried untouched for a long stretch).
//   * Executor shadowing: static arbitration preview across several
//     executors at given cues -- who wins each parameter under the
//     playback2 priority / HTP / LTP rules, who is shadowed, and
//     high-priority zeroes blocking lit lower executors.
//   * Duration fit: scale fades / follows / assumed manual dwell
//     (bisection on the timeline model, timecode anchors fixed) so a
//     sequence fits a target running time, within scale bounds.
//   * Tracking cleanup: remove stored values that merely restate the
//     tracked state (and optionally snap near-0/1 values), with a
//     built-in proof that every settled state is preserved.
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play6 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::Status;
using pb::ValueMap;

// ------------------------------------------------------------------ audit
enum class Severity { Info, Warning, Error };

enum class AuditCode {
    EmptySequence,
    DuplicateCueNumber,
    NonPositiveCueNumber,
    UnsortedCues,
    EmptyCue,
    MissingName,
    DuplicateName,
    ValueOutOfRange,   // outside 0..1 or non-finite
    NegativeTiming,    // delay/fade (cue level or per-class) < 0 / NaN
    FollowWithoutTime, // TriggerMode::Follow but followTime < 0
    TimecodeWithoutTime,
    TimecodeOutOfOrder,
    SnapJump,          // zero fade with a large settled change
    LongFade,
    RedundantCue,      // settled state identical to previous cue
    LongFollowChain,   // many consecutive auto-follow cues
    BlockWithoutValues // block cue storing nothing (clears tracking)
};

struct AuditOptions {
    double longFadeWarnSec = 30.0;
    double snapDeltaWarn = 0.5;    // settled |delta| on a 0s fade
    int followChainWarn = 8;       // consecutive Follow triggers
    double epsilon = 1e-6;
    bool requireNames = false;     // MissingName as Warning vs Info
};

struct AuditFinding {
    Severity severity = Severity::Info;
    AuditCode code = AuditCode::EmptyCue;
    std::optional<double> cueNumber;  // nullopt = sequence-level
    std::optional<ParamId> param;
    std::string message;
};

struct AuditReport {
    std::vector<AuditFinding> findings;  // errors first, then warnings
    int errors = 0, warnings = 0, infos = 0;
    int score = 100;  // 100 - 25*errors - 5*warnings - infos, clamped
    [[nodiscard]] bool clean() const { return errors == 0 && warnings == 0; }
    [[nodiscard]] int count(AuditCode code) const;
    [[nodiscard]] std::string describe() const;
};

// Settled states use tracking/block exactly like Sequence::trackedValues.
// Cues are audited in stored order (unsorted stacks are reported, not
// silently reordered).
[[nodiscard]] AuditReport auditSequence(const Sequence& seq,
                                        const AuditOptions& opts = {});

// ------------------------------------------------------- transition sampler
struct TrajectoryOptions {
    double sampleHz = 20.0;             // <=0 -> 20
    std::size_t maxSamples = 20001;     // hard cap; step widens to fit
    double litThreshold = 0.05;         // total intensity considered lit
    double dipWarnRatio = 0.7;          // interior min / endpoint min
    double peakVelocityWarn = 2.0;      // normalized units per second
    double epsilon = 1e-6;
};

struct TrajectorySample {
    double t = 0.0;              // seconds from transition start
    ValueMap values;             // params present on either side
    int movingParams = 0;        // mid-fade at this instant
    double totalIntensity = 0.0; // sum of intensity-class values
};

struct TransitionReport {
    bool valid = false;  // false: bad indices
    std::optional<double> fromCue, toCue;  // fromCue nullopt = blackout
    double durationSec = 0.0;              // last changing param settles
    std::vector<TrajectorySample> samples; // includes t=0 and t=duration
    double peakVelocity = 0.0;             // max |dv/dt| between samples
    double peakVelocityAtSec = 0.0;
    std::optional<ParamId> peakVelocityParam;
    double startIntensity = 0.0, endIntensity = 0.0, minIntensity = 0.0;
    double dipRatio = 1.0;   // 1 = no dip (or an endpoint is dark)
    int snapParams = 0;      // changed with zero fade
    int visibleMoves = 0;    // non-intensity params moving while lit
    int darkMoves = 0;       // non-intensity params moving while dark
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// fromIndex -1 = empty/blackout start. Params stored in the target cue
// (or changing via tracking) use delayIn/fadeIn/curveIn with per-class
// overrides; params leaving the settled state use delayOut/fadeOut/
// curveOut. Unchanged params are present in samples but never "moving".
[[nodiscard]] TransitionReport sampleTransition(
    const Sequence& seq, long fromIndex, long toIndex,
    const TrajectoryOptions& opts = {});

// ------------------------------------------------------------- provenance
struct ParamProvenance {
    ParamId param = 0;
    AttrClass cls = AttrClass::Other;
    double value = 0.0;
    double originCue = 0.0;   // cue number that last stored this value
    std::size_t originIndex = 0;
    std::size_t ageCues = 0;  // cues tracked through since origin
    bool storedHere = false;  // this cue stores the value itself
};

struct CueProvenance {
    double cueNumber = 0.0;
    std::vector<ParamProvenance> entries;  // settled state, by param id
};

struct ProvenanceReport {
    std::vector<CueProvenance> cues;
    std::size_t maxAgeCues = 0;
    // Params stale (age >= staleAfterCues) in the final settled state.
    std::vector<ParamId> staleAtEnd;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Block cues and cue-only sequences reset provenance, mirroring
// trackedValues(). Re-storing the same value refreshes the origin.
[[nodiscard]] ProvenanceReport trackedProvenance(const Sequence& seq,
                                                 std::size_t staleAfterCues = 10);

// ------------------------------------------------------ executor shadowing
// One executor frozen at a cue, for static arbitration analysis.
struct ExecutorAssignment {
    std::string name;
    Sequence sequence;
    long cueIndex = -1;        // -1 / out of range = off (contributes nil)
    int priority = 0;          // higher tier wins outright (playback2)
    double master = 1.0;       // scales intensity for HTP, clamped 0..1
    long assertionOrder = 0;   // LTP: higher = more recently asserted
    bool enabled = true;
};

struct ParamArbitration {
    ParamId param = 0;
    AttrClass cls = AttrClass::Other;
    int winner = -1;                    // index into assignments
    double winningValue = 0.0;          // master-scaled for intensity
    std::string rule;                   // "HTP" / "LTP" / "only" / "priority"
    std::vector<int> contenders;        // all contributing assignments
    std::vector<int> shadowed;          // contenders that do not win
    bool blockedByZero = false;  // winner holds 0 over a lit lower tier
};

struct ShadowReport {
    std::map<ParamId, ParamArbitration> params;
    std::vector<int> fullyShadowed;    // contribute but win nothing
    std::vector<int> partiallyShadowed;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Mirrors playback2 arbitration on settled cue states: highest priority
// tier present wins; intensity HTP (master-scaled) inside the tier,
// other classes LTP by assertionOrder (ties: later assignment wins).
[[nodiscard]] ShadowReport analyzeShadowing(
    const std::vector<ExecutorAssignment>& assignments);

// ------------------------------------------------------------ duration fit
struct FitOptions {
    double manualDwellSec = 5.0;  // assumed operator wait (manual cues)
    double minScale = 0.25;
    double maxScale = 4.0;
    bool scaleFades = true;    // delay+fade, cue level and per-class
    bool scaleFollows = true;  // followTime
    bool scaleDwell = true;    // assumed manual dwell
    double minFadeSec = 0.0;   // floor applied to scaled fades (>0 only)
};

struct FitPlan {
    bool feasible = false;  // achieved within tolerance of target
    double originalSec = 0.0;
    double targetSec = 0.0;
    double scale = 1.0;
    double achievedSec = 0.0;
    Sequence scaled;  // input sequence with scaled timing (values intact)
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Timeline model: cue 0 at its timecode or 0; each later cue at its
// timecode (fixed anchor, never scaled), else previous settle + follow
// (TriggerMode::Follow on the previous cue), else settle + manual dwell.
// Starts never move backwards. Total = last cue fully settled.
[[nodiscard]] double estimateDurationSec(const Sequence& seq,
                                         double manualDwellSec = 5.0);

// Bisection on scale (duration is monotonic in scale). Infeasible
// targets return the closest bound with feasible=false and a warning.
[[nodiscard]] FitPlan fitDuration(const Sequence& seq, double targetSec,
                                  const FitOptions& opts = {});

// --------------------------------------------------------- tracking cleanup
struct CleanupOptions {
    double epsilon = 1e-6;
    bool removeRedundant = true;  // stored value == tracked value before
    double snapThreshold = 0.0;   // >0: snap values within this of 0/1
    bool dropEmptyCues = false;   // drop cues left storing nothing
                                  // (never drops follow/timecode cues:
                                  //  their trigger is the point)
};

struct CleanupResult {
    Sequence sequence;
    int removedValues = 0;
    int snappedValues = 0;
    int removedCues = 0;
    bool verified = false;  // settled states preserved (see below)
    std::vector<std::string> notes;
    [[nodiscard]] std::string describe() const;
};

// Cue-only sequences: nothing is redundant (every cue must restate), so
// only snapping applies. Block cues start from an empty tracked state,
// so their values are never redundant. `verified` re-checks every
// surviving cue's settled state against the original (by cue number)
// within max(epsilon, snapThreshold).
[[nodiscard]] CleanupResult cleanupTracking(const Sequence& seq,
                                            const CleanupOptions& opts = {});

}  // namespace lumen::play6
