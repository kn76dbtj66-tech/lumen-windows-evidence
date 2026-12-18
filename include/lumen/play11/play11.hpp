#pragma once
// LUMEN play11: playback depth, eleventh layer.
//
// Above playback2 (runtime) and play2..play10 (editing, pages/follow,
// mark/timecode/guard, timeline/blind/limiter, audit/trajectory/
// provenance, chase/surgery/search/energy, renumber/morph/recall/
// impact/cluster/drift/grid-snap, merge3/param-split/trigger-graph/
// quantize/circuit-load/preset-mining/auto-naming, remap/library-
// dedup/GO-workload/utilization/thinning/fade-synthesis/recovery).
// play11 adds the show-running robustness / rehearsal depth those
// layers leave out, without duplicating their models and without any
// DMX/physical output (demo-mode safe). Everything is a pure function
// of its inputs -- plans and reports for the caller / AI read+preview
// hooks, never a direct mutation of a live engine:
//
//   * Operator-error simulation: what a missed GO (cue skipped) or a
//     double GO (cue flashed past) does to the rest of the stack --
//     peak deviation, dwell-weighted deviation integral, how many
//     cues until tracking resynchronises (block cue / overwrite).
//   * Flash-rate audit: photosensitivity-style screening of the
//     intensity timeline (hysteresis flash counting per parameter and
//     on the mean luminance proxy, worst sliding window). A screening
//     aid, not a medical / broadcast compliance certification.
//   * Rehearsal coverage: run-log cue visits vs the stack --
//     unvisited / under-rehearsed / ready cues, longest unvisited
//     run, unknown-cue visits.
//   * Delta compression: keyframe + delta encoding of settled states
//     with a proven reconstruction error bound (epsilon + half a
//     quantization step), byte-size model vs a naive baseline, and a
//     versioned text serialization with a validating parser.
//   * Optimal cue reorder: minimise total look-to-look transition
//     cost between pinned cues (exact permutation search for small
//     segments, nearest-neighbour + 2-opt beyond), materialising
//     block cues so every look survives the reorder provably.
//   * Cue schedule CPM: earliest/latest start/finish, slack and the
//     critical path over the sequential chain plus explicit
//     dependencies, with timecode cues as release times and an
//     optional show deadline.
//   * Contention forecast: several sequences scheduled on executors
//     with priorities -- where they fight over a parameter, who wins
//     (priority, then HTP intensity / latest-start LTP), and for how
//     long. Temporal counterpart of play6's static shadowing.
#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play11 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::ValueMap;

// Dwell model shared with play9/play10: a follow cue dwells
// delayIn+fadeIn+followTime, a timecode cue until the next later
// timecode cue, anything else (and the last cue) manualDwellSec.

// ------------------------------------------------- operator-error sim
struct OperatorErrorOptions {
    double manualDwellSec = 5.0;
    double epsilon = 0.001;  // deviation at/below this = resynced
};

struct MissedGoImpact {
    double cueNumber = 0.0;
    // Mean |settled diff| at the skipped cue itself (intended look
    // vs the look that stays up).
    double peakDeviation = 0.0;
    // Sum over affected cues of deviation * dwell (look-seconds).
    double deviationIntegral = 0.0;
    int cuesAffected = 0;        // cues until resync (exclusive)
    double resyncCue = -1.0;     // first cue back in sync, -1 = never
    bool selfHealing = false;    // resyncs before the stack ends
};

struct DoubleGoImpact {
    double cueNumber = 0.0;      // cue flashed past
    double nextCue = -1.0;       // cue landed on, -1 = past the end
    double lostDwellSec = 0.0;   // dwell the skipped look never got
    double jumpDeviation = 0.0;  // mean |diff| skipped vs landed look
    double deviationIntegral = 0.0;  // jump * lost dwell
};

struct OperatorErrorReport {
    bool valid = false;
    std::string error;
    std::vector<MissedGoImpact> missed;  // one per cue, stack order
    std::vector<DoubleGoImpact> doubled;
    double worstMissedCue = -1.0;
    double worstMissedIntegral = 0.0;
    double worstDoubleCue = -1.0;
    double worstDoubleIntegral = 0.0;
    double meanMissedIntegral = 0.0;
    int selfHealingCount = 0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Missed GO at cue i: cue i never fires; later cues fire on schedule
// over the wrong tracked state until their stored values (or a block
// cue) overwrite the difference. Cue-only stacks always resync at
// the next cue. Double GO at cue i: i and i+1 fire together, look i
// is never seen (its dwell is lost), state afterwards is correct.
OperatorErrorReport simulateOperatorErrors(
    const Sequence& seq, const OperatorErrorOptions& opts = {});

// ------------------------------------------------------ flash-rate audit
struct FlashAuditOptions {
    double manualDwellSec = 5.0;
    double lowThreshold = 0.2;   // flash arms at/below this
    double highThreshold = 0.5;  // ... and fires crossing this upward
    double windowSec = 1.0;      // sliding window for the rate check
    int maxFlashesPerWindow = 3; // screening limit inside one window
};

struct ParamFlash {
    ParamId param = 0;
    int flashes = 0;
    int maxInWindow = 0;
    double worstWindowStartSec = 0.0;
    bool violating = false;
    std::vector<double> flashTimesSec;
};

struct FlashAuditReport {
    bool valid = false;
    std::string error;
    double durationSec = 0.0;
    std::vector<ParamFlash> params;  // intensity params, worst first
    int aggregateFlashes = 0;        // mean-intensity proxy signal
    int aggregateMaxInWindow = 0;
    double aggregateWorstWindowStartSec = 0.0;
    bool violating = false;  // any param or the aggregate over limit
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Intensity signal per parameter is piecewise linear: hold during
// delay, linear ramp during fade (curve shape ignored), hold for the
// rest of the dwell; a cue arriving mid-fade truncates the ramp.
// A flash is an upward high-threshold crossing after the signal has
// been at/below the low threshold (hysteresis, so ripple on a
// plateau does not recount). Screening aid only.
FlashAuditReport auditFlashRate(const Sequence& seq,
                                const FlashAuditOptions& opts = {});

// --------------------------------------------------- rehearsal coverage
struct CueVisit {
    double cueNumber = 0.0;
    double dwellSec = 0.0;  // how long the cue stayed up in rehearsal
    double atSec = -1.0;    // optional wall-clock offset, -1 unknown
};

struct RehearsalOptions {
    int targetVisits = 3;
    double targetDwellSec = 10.0;
};

enum class RehearsalStatus { Unvisited, UnderRehearsed, Ready };
const char* toString(RehearsalStatus s);

struct CueCoverage {
    double cueNumber = 0.0;
    std::string name;
    int visits = 0;
    double totalDwellSec = 0.0;
    double lastAtSec = -1.0;
    double score = 0.0;  // 0..1, half visits half dwell vs targets
    RehearsalStatus status = RehearsalStatus::Unvisited;
};

struct RehearsalReport {
    bool valid = false;
    std::string error;
    std::vector<CueCoverage> cues;  // stack order
    double coverage = 0.0;          // mean score 0..1
    int ready = 0, underRehearsed = 0, unvisited = 0;
    int unknownVisits = 0;  // visits to cues not in the stack
    std::vector<double> unknownCues;
    int longestUnvisitedRun = 0;  // consecutive unvisited cues
    double longestRunStartCue = -1.0;
    std::vector<double> weakestCues;  // up to 5, score ascending
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

RehearsalReport analyzeRehearsal(const Sequence& seq,
                                 const std::vector<CueVisit>& visits,
                                 const RehearsalOptions& opts = {});

// ----------------------------------------------------- delta compression
struct CompressOptions {
    int levels = 256;        // quantization levels, 2..65536
    double epsilon = 0.001;  // changes at/below this are not stored
    int keyframeEvery = 16;  // full settled frame every N cues
    bool includeNames = true;
};

struct CompressedEntry {
    ParamId param = 0;
    AttrClass cls = AttrClass::Other;
    int quantized = 0;  // 0..levels-1
};

struct CompressedCue {
    double number = 1.0;
    std::string name;
    bool keyframe = false;  // entries = full settled state
    std::vector<CompressedEntry> entries;  // keyframe or delta values
    std::vector<ParamId> removals;         // params leaving the look
    // Base timing only; per-class timing and curves are not encoded
    // (reported as warnings at compression time).
    double delayIn = 0.0, fadeIn = 0.0, delayOut = 0.0, fadeOut = 0.0;
    double followTime = -1.0;
    pb::TriggerMode trigger = pb::TriggerMode::Go;
    double timecodeSec = -1.0;
};

struct CompressedSequence {
    int sequenceId = 1;
    std::string name;
    int levels = 256;
    double epsilon = 0.001;
    std::vector<CompressedCue> cues;
};

struct CompressResult {
    bool valid = false;
    std::string error;
    CompressedSequence blob;
    double maxError = 0.0;    // measured vs original settled states
    double meanError = 0.0;
    double errorBound = 0.0;  // epsilon + 0.5/(levels-1)
    bool verified = false;    // maxError <= errorBound (+fp slack)
    std::size_t estimatedBytes = 0;  // varint size model of the blob
    std::size_t baselineBytes = 0;   // naive full-settled encoding
    double ratio = 1.0;              // estimated / baseline
    int keyframes = 0;
    int deltaValues = 0;
    int removals = 0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Delta frames are computed against the *reconstructed* previous
// state, so reconstruction error never accumulates past the bound.
// A cue whose settled state drops a parameter becomes a keyframe
// (tracking cannot express a removal).
CompressResult compressSequence(const Sequence& seq,
                                const CompressOptions& opts = {});

// Rebuilds a tracking sequence: keyframes become block cues, delta
// cues store only their changed values. Settled states match the
// original within the error bound.
Sequence decompressSequence(const CompressedSequence& blob);

// Versioned text form ("LUMENPLAY11 1" ...). Names are hex-escaped,
// so any byte content round-trips.
std::string serializeCompressed(const CompressedSequence& blob);

struct ParseCompressedResult {
    bool valid = false;
    std::string error;
    CompressedSequence blob;
};
ParseCompressedResult parseCompressed(const std::string& text);

// ------------------------------------------------------- optimal reorder
struct ReorderOptions {
    bool pinFirst = true;
    bool pinLast = false;
    bool pinAutoTrigger = true;  // follow/timecode cues stay put
    std::set<double> pinnedCues;
    double intensityWeight = 2.0;  // extra weight in transition cost
    int exactLimit = 8;  // segments up to this size: exact search
    int maxTwoOptPasses = 20;
};

struct ReorderResult {
    bool valid = false;
    std::string error;
    Sequence sequence;  // renumbered onto the original number grid,
                        // every cue a block cue with its settled look
    std::vector<double> order;  // original cue numbers, new order
    std::map<double, double> renumbered;  // old number -> new number
    double originalCost = 0.0;
    double plannedCost = 0.0;
    double improvement = 0.0;  // original - planned (>= 0)
    bool exact = false;        // every segment solved exactly
    int movedCues = 0;
    bool verified = false;  // output settled looks == original looks
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Transition cost between two settled looks is the mean |diff| over
// the union of parameters, intensity diffs weighted extra; the path
// starts from black (empty look) and each pinned cue anchors the
// segment after it (and closes the segment before it). Reordering a
// tracking stack would change its looks, so the output materialises
// settled states as block cues -- looks are preserved, tracking
// structure is not (warning issued when the input tracked).
ReorderResult planCueOrder(const Sequence& seq,
                           const ReorderOptions& opts = {});

// --------------------------------------------------------- schedule CPM
struct CueDependency {
    double fromCue = 0.0;
    double toCue = 0.0;
    double lagSec = 0.0;  // to starts >= from finishes + lag
};

struct ScheduleOptions {
    bool sequential = true;  // chain edge cue i -> cue i+1
    double manualDwellSec = 5.0;
    double deadlineSec = -1.0;  // <0: deadline = project duration
    double epsilon = 1e-9;
};

struct CueSchedule {
    double cueNumber = 0.0;
    double durationSec = 0.0;
    double earliestStart = 0.0, earliestFinish = 0.0;
    double latestStart = 0.0, latestFinish = 0.0;
    double slackSec = 0.0;
    bool critical = false;
    bool releaseBound = false;  // timecode release set the start
};

struct ScheduleReport {
    bool valid = false;
    std::string error;
    std::vector<CueSchedule> cues;  // stack order
    double projectDurationSec = 0.0;
    double deadlineSec = 0.0;
    bool feasible = false;  // project fits the deadline
    std::vector<double> criticalPath;  // cue numbers, in order
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Cue duration = delayIn + fadeIn + followTime for follow cues,
// delayIn + fadeIn + manualDwellSec otherwise (the operator's dwell
// is part of the schedule). Timecode cues carry a release time:
// earliest start is at least their timecode. Cycles, unknown cue
// references and duplicate cue numbers are invalid.
ScheduleReport analyzeCueSchedule(
    const Sequence& seq,
    const std::vector<CueDependency>& deps = {},
    const ScheduleOptions& opts = {});

// ---------------------------------------------------- contention forecast
struct ScheduledSequence {
    int executor = 1;
    int priority = 0;        // higher wins outright
    double startSec = 0.0;   // when cue 1 fires
    std::string label;
    Sequence sequence;
};

struct ContentionOptions {
    double manualDwellSec = 5.0;
    double epsilon = 0.001;  // value spread at/below this: no fight
};

struct ContentionSegment {
    ParamId param = 0;
    AttrClass cls = AttrClass::Other;
    double startSec = 0.0, endSec = 0.0;
    int winnerExecutor = 0;
    double winnerValue = 0.0;
    std::vector<int> contenders;   // executors holding the parameter
    std::vector<int> suppressed;   // contenders that lose
    double valueSpread = 0.0;      // max - min contender value
};

struct ExecutorContention {
    int executor = 0;
    double winningSec = 0.0;     // param-seconds won while contested
    double suppressedSec = 0.0;  // param-seconds lost while contested
    int segmentsWon = 0, segmentsLost = 0;
};

struct ContentionReport {
    bool valid = false;
    std::string error;
    std::vector<ContentionSegment> segments;  // by start, then param
    std::vector<ExecutorContention> executors;
    double contentionParamSec = 0.0;  // sum over params of fight time
    double contentionWallSec = 0.0;   // union of fight intervals
    ParamId worstParam = 0;
    double worstParamSec = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Each sequence plays hands-free from its start time (dwell model);
// a cue's settled values hold until its next cue. Where two or more
// executors hold the same parameter with different values, the
// highest priority tier wins; inside a tier intensity is HTP and
// other classes go to the most recently started cue (LTP proxy),
// ties broken by executor id. Agreeing values are not contention.
ContentionReport forecastContention(
    const std::vector<ScheduledSequence>& scheduled,
    const ContentionOptions& opts = {});

}  // namespace lumen::play11
