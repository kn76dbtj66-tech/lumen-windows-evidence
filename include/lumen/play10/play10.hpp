#pragma once
// LUMEN play10: playback depth, tenth layer.
//
// Above playback2 (runtime) and play2..play9 (editing, pages/follow,
// mark/timecode/guard, timeline/blind/limiter, audit/trajectory/
// provenance, chase/surgery/search/energy, renumber/morph/recall/
// impact/cluster/drift/grid-snap, merge3/param-split/trigger-graph/
// quantize/circuit-load/preset-mining/auto-naming). play10 adds the
// touring / library / operator-workload / wear / recovery depth those
// layers leave out, without duplicating their models and without any
// DMX/physical output (demo-mode safe). Everything is a pure function
// of its inputs -- plans and reports for the caller / AI read+preview
// hooks, never a direct mutation of a live engine:
//
//   * Parameter remap (repatch migration): rewrite a sequence through
//     a parameter-id mapping table when fixtures are swapped or a show
//     moves to another rig, with explicit collision policies
//     (error / first / last / HTP-intensity / average), unmapped
//     keep/drop/error, unused-mapping and class-mismatch reporting,
//     and a settled-state equivalence proof under the mapping.
//   * Library fingerprint + dedup: canonical FNV-1a fingerprint of a
//     sequence (settled or stored values, optional timing/names) and
//     pairwise similarity across a whole library, grouping exact and
//     near duplicates (the same look saved five times under five
//     names) via union-find.
//   * GO-schedule workload: a multi-executor list of scheduled GOs
//     analysed for operator collisions (two GOs inside one reaction
//     window), peak concurrent fades, busiest GO window, and a
//     minimally-staggered reschedule that only ever delays.
//   * Parameter utilization & travel: dwell-weighted per-parameter
//     statistics over settled states -- mean, lit/saturated fraction,
//     total travel (sum of settled moves), move and direction-
//     reversal counts, never-lit and always-on parameters. The
//     fixture-wear / "is this mover actually used?" view.
//   * Cue thinning: decimate a stack (keep every Nth cue plus block /
//     auto-trigger specials), materialising retained cues so their
//     settled states are provably preserved, merging follow dwell of
//     removed cues, and reporting how far each removed look deviated
//     from the look that now replaces it.
//   * Fade synthesis: given from/to looks and per-class velocity caps
//     plus a settle deadline, solve per-class delay/fade (grid-
//     rounded), optionally staggering non-intensity moves until
//     intensity has dropped (move-in-black style) when the deadline
//     allows, with sampled intensity-dip measurement.
//   * Failure recovery planning: given the look currently on stage
//     and the cue where playback failed, rank every cue (plus a
//     blackout candidate) as a resume point by visible jump, with a
//     resume/next-cue preference and a suggested recovery fade.
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play10 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::ValueMap;

// ---------------------------------------------------------- param remap
enum class CollisionPolicy {
    Error,              // two sources -> one target in a cue: invalid
    KeepFirst,          // lowest source id wins
    KeepLast,           // highest source id wins
    HtpIntensityElseLast,  // intensity: max wins; other classes: last
    Average             // mean of colliding values (first class kept)
};
const char* toString(CollisionPolicy p);

enum class UnmappedPolicy { Keep, Drop, Error };
const char* toString(UnmappedPolicy p);

struct RemapOptions {
    CollisionPolicy collisions = CollisionPolicy::Error;
    UnmappedPolicy unmapped = UnmappedPolicy::Keep;
};

struct RemapResult {
    bool valid = false;
    std::string error;
    Sequence sequence;  // copy with stored ids rewritten
    int remapped = 0;   // stored values whose id changed
    int identity = 0;   // stored values mapped onto themselves
    int kept = 0;       // stored values with no mapping, kept
    int dropped = 0;    // stored values with no mapping, dropped
    int collisionCount = 0;  // cue-level target collisions resolved
    std::vector<ParamId> unmappedParams;   // stored, no mapping, sorted
    std::vector<ParamId> unusedMappings;   // mapping keys never stored
    // Settled states of the result equal the mapping applied to the
    // original settled states. Only claimed when no collision and no
    // class mismatch made the transform ambiguous.
    bool verified = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Mapping applies to stored values; timing, names, block flags and
// cue numbers are untouched. A kept unmapped value can collide with a
// remapped target in the same cue -- that is a collision like any
// other. Non-finite stored values are invalid.
RemapResult remapParams(const Sequence& seq,
                        const std::map<ParamId, ParamId>& mapping,
                        const RemapOptions& opts = {});

// ------------------------------------------------- fingerprint / library
struct FingerprintOptions {
    double valueQuantum = 0.001;  // values bucket to this grid
    bool includeTiming = true;    // delay/fade/follow/TC, ms grid
    bool includeNames = false;    // sequence + cue names
    bool settled = true;          // settled states vs stored values
};

struct SeqFingerprint {
    std::uint64_t hash = 0;
    std::string hex;  // 16 lowercase hex digits
    std::size_t cues = 0;
    std::size_t params = 0;  // distinct parameter ids seen
};

SeqFingerprint fingerprintSequence(const Sequence& seq,
                                   const FingerprintOptions& opts = {});

struct SeqSimilarity {
    double score = 0.0;        // 0..1, 0.5*jaccard + 0.5*valueScore
    double cueJaccard = 0.0;   // common cue numbers / union
    double valueScore = 0.0;   // 1 - mean |settled diff| on common cues
    int commonCues = 0;
    double meanValueDiff = 0.0;
};

// Settled-state comparison on common cue numbers; a parameter absent
// on one side counts as 0. Two empty sequences score 1, empty vs
// non-empty scores 0.
SeqSimilarity sequenceSimilarity(const Sequence& a, const Sequence& b);

struct LibraryEntry {
    int index = 0;
    int id = 0;
    std::string name;
    std::string hex;
    std::size_t cues = 0;
};

struct DuplicateGroup {
    std::vector<int> indices;  // into the input vector, ascending
    bool exact = false;        // all fingerprints identical
    double minSimilarity = 1.0;
};

struct LibraryReport {
    std::vector<LibraryEntry> entries;
    std::vector<DuplicateGroup> groups;  // size >= 2, by first index
    int pairsCompared = 0;
    int pairsAboveThreshold = 0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Groups sequences whose pairwise similarity reaches `threshold`
// (transitively, union-find). Threshold is clamped to 0..1.
LibraryReport analyzeLibrary(const std::vector<Sequence>& seqs,
                             double threshold = 0.95,
                             const FingerprintOptions& opts = {});

// ------------------------------------------------------- GO schedule load
struct GoEvent {
    double timeSec = 0.0;
    int executor = 1;
    double cueNumber = 1.0;
    double fadeSec = 0.0;  // fade this GO starts (0 = snap)
    std::string label;
};

struct GoScheduleOptions {
    double reactionSec = 0.35;   // min comfortable gap between GOs
    int maxConcurrentFades = 4;  // warn above this
    double windowSec = 10.0;     // busiest-window width
};

struct GoCollision {
    int a = 0, b = 0;  // indices into the input vector
    double gapSec = 0.0;
    bool sameExecutor = false;
};

struct GoScheduleReport {
    bool valid = false;
    std::string error;
    std::vector<GoEvent> sorted;  // by time, then executor, then cue
    std::vector<GoCollision> collisions;  // every pair inside reaction
    int peakConcurrentFades = 0;
    double peakTimeSec = 0.0;
    int peakGoInWindow = 0;
    double busiestWindowStartSec = 0.0;
    // Minimally staggered times for `sorted`: same order, each at
    // least reactionSec after its predecessor, never earlier than
    // scheduled.
    std::vector<double> suggestedTimes;
    double totalStaggerDelaySec = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

GoScheduleReport analyzeGoSchedule(const std::vector<GoEvent>& events,
                                   const GoScheduleOptions& opts = {});

// -------------------------------------------------- utilization / travel
struct UtilizationOptions {
    double manualDwellSec = 5.0;   // dwell of a manual (GO) cue
    double litThreshold = 0.05;    // value above this counts as active
    double saturationThreshold = 0.99;
    double moveEpsilon = 0.01;     // settled change that counts a move
};

struct ParamUtil {
    ParamId param = 0;
    AttrClass cls = AttrClass::Other;
    int cuesPresent = 0;  // settled-present cues
    int cuesStored = 0;   // cues storing this parameter
    double minValue = 0.0, maxValue = 0.0;
    double meanValue = 0.0;       // dwell-weighted, absent = 0
    double activeFraction = 0.0;  // dwell fraction above litThreshold
    double saturatedFraction = 0.0;
    double travel = 0.0;    // sum of |settled step| between cues
    int moves = 0;          // steps above moveEpsilon
    int reversals = 0;      // direction changes among counted moves
    double firstCue = -1.0, lastCue = -1.0;  // settled-present range
    bool neverLit = false;  // intensity, never above litThreshold
    bool alwaysOn = false;  // above litThreshold in every cue
};

struct UtilizationReport {
    std::vector<ParamUtil> params;  // travel descending, id tie-break
    double totalTravel = 0.0;
    double totalDwellSec = 0.0;
    std::vector<ParamId> neverLit;
    std::vector<ParamId> alwaysOn;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Dwell model matches play9 circuit load: follow cue dwells
// delayIn+fadeIn+followTime, timecode cue until the next timecode
// cue when later, anything else (and the last cue) manualDwellSec.
UtilizationReport paramUtilization(const Sequence& seq,
                                   const UtilizationOptions& opts = {});

// ------------------------------------------------------------ cue thinning
struct ThinOptions {
    int keepEvery = 2;        // keep cue indices 0, N, 2N, ...
    bool keepLast = true;
    bool keepBlock = true;    // block cues always survive
    bool keepAutoTrigger = true;  // follow/timecode cues survive
};

struct ThinResult {
    bool valid = false;
    std::string error;
    Sequence sequence;
    std::vector<double> keptCues;
    std::vector<double> removedCues;
    // Retained cues reproduce their original settled states exactly.
    bool settledPreserved = false;
    // Largest settled deviation of a removed cue from the retained
    // cue that now precedes it (the look that replaces it).
    double maxRemovedDeviation = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Tracking sequences: retained cues become block cues storing their
// full settled state, so thinning cannot change a retained look.
// Cue-only sequences keep stored values as they are. A retained
// follow cue absorbs the delay+fade+follow of removed cues after it
// so the hands-free chain keeps its total duration.
ThinResult thinSequence(const Sequence& seq, const ThinOptions& opts = {});

// ----------------------------------------------------------- fade synthesis
struct FadeSynthOptions {
    double maxVelocity = 0.5;  // value units/sec, default cap
    std::map<AttrClass, double> classVelocity;  // per-class overrides
    double deadlineSec = 10.0;   // settle-by budget
    double minFadeSec = 0.0;
    double maxFadeSec = 30.0;
    double gridSec = 0.1;        // fades round up to this grid
    bool staggerNonIntensity = true;  // MIB-style delay when dimming
    double changeEpsilon = 0.001;
};

struct ClassFadePlan {
    AttrClass cls = AttrClass::Other;
    double delaySec = 0.0;
    double fadeSec = 0.0;
    double maxDelta = 0.0;
    double peakVelocity = 0.0;  // maxDelta / fade (inf if snap move)
    int params = 0;             // parameters moving in this class
};

struct FadeSynthResult {
    bool valid = false;
    std::string error;
    bool feasible = false;  // caps + deadline both honoured
    std::vector<ClassFadePlan> classes;  // intensity first, then enum
    pb::CueTiming timing;  // base = slowest class, perClass filled
    double settleSec = 0.0;
    double intensityDip = 0.0;  // sampled, vs min(from,to) intensity
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Required fade per class = largest |delta| / velocity cap, rounded
// up to the grid and clamped to [minFade, maxFade]; a cap that needs
// more than maxFade, or a settle past the deadline, makes the plan
// infeasible (still returned, with warnings). When intensity dims
// and non-intensity moves, non-intensity classes are delayed until
// the intensity fade completes if that still meets the deadline.
FadeSynthResult synthesizeFade(const ValueMap& from, const ValueMap& to,
                               const FadeSynthOptions& opts = {});

// ------------------------------------------------------- recovery planning
struct RecoveryOptions {
    double jumpWeight = 1.0;
    double intensityWeight = 2.0;  // extra weight on intensity jump
    double resumeBonus = 0.05;     // score bonus for the failed cue
    double nextBonus = 0.02;       // ... and for the cue after it
    double maxJump = -1.0;         // >=0: feasibility ceiling on jump
    bool allowBlackout = true;     // blackout as a candidate
};

struct RecoveryCandidate {
    double cueNumber = -1.0;  // -1 = blackout candidate
    bool blackout = false;
    double jump = 0.0;           // mean |settled diff|, union params
    double intensityJump = 0.0;  // same, intensity params only
    double score = 0.0;          // lower is better (bonuses applied)
    std::string reason;
};

struct RecoveryPlan {
    bool valid = false;
    std::string error;
    bool feasible = false;  // best jump within maxJump (or no ceiling)
    std::vector<RecoveryCandidate> candidates;  // score ascending
    bool hasRecommendation = false;
    RecoveryCandidate recommended;
    double suggestedFadeSec = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// The blackout candidate keeps the current non-intensity values and
// zeroes intensity. Suggested fade scales with the recommended
// jump: 0 for a near-identical look, else clamp(2*jump, 0.5, 5).
RecoveryPlan planRecovery(const Sequence& seq, const ValueMap& current,
                          double failedCueNumber,
                          const RecoveryOptions& opts = {});

}  // namespace lumen::play10
