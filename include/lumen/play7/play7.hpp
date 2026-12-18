#pragma once
// LUMEN play7: playback depth, seventh layer.
//
// Above playback2 (runtime engine), play2 (editing), play3 (pages /
// follow-hang / crossfade / rate masters), play4 (mark/MIB, timecode,
// cue actions, guard, show log, checkpoints), play5 (timeline sim,
// blind merge, limiter, standby, repeats, take compare) and play6
// (audit, trajectory, provenance, shadowing, duration fit, tracking
// cleanup). play7 adds the generation / surgery / planning depth those
// layers leave out, without duplicating their models and without any
// DMX/physical output (demo-mode safe). Everything is a pure function
// of its inputs -- plans and reports for the caller / AI read+preview
// hooks, never a direct mutation of a live engine:
//
//   * Chase generation + analysis: build a cue-only chase sequence from
//     an ordered parameter list (forward/reverse/bounce/random/odd-even/
//     inside-out/outside-in/wings, width, on/off values, bpm/division/
//     fade ratio), and measure duty cycle / simultaneous-lit / never-
//     or always-lit parameters of any chase-like sequence.
//   * Sequence surgery: split one sequence into two standalone halves
//     and merge two sequences into one, bridging tracking with a block
//     cue carrying the settled state so every settled state is provably
//     preserved (cue-only sources are normalised to block cues).
//   * Cue search: structured query over a cue stack (name, parameter
//     stored/settled/changed, class, value range, trigger, block, fade
//     range, cue range, lit/dark) with a human reason per match, plus
//     per-parameter usage history across the stack.
//   * Energy profile: per-cue settled intensity totals, exposure
//     (intensity x dwell on the follow/timecode/manual timeline model),
//     peaks, blackouts, dynamic range and full-blast stretches -- the
//     lamp/LED duty and "is this show all at 100%?" view.
//   * Executor assignment planner: place sequences on a page x slot
//     grid minimising preference distance plus same-page parameter
//     overlap (fixed executors reserve their slot on every page),
//     greedy by priority with deterministic local-swap improvement.
//   * Staged release planner: order executor releases so total
//     intensity moves as smoothly as possible (greedy minimum-delta,
//     priority/HTP/LTP arbitration model), flagging steps that would
//     jump -- or even rise, when a high-priority zero stops blocking.
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play7 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::Status;
using pb::ValueMap;

// ---------------------------------------------------------- chase generate
enum class ChasePattern {
    Forward, Reverse, Bounce, Random, OddEven, InsideOut, OutsideIn, Wings
};
const char* toString(ChasePattern p);

struct ChaseSpec {
    std::vector<ParamId> params;  // physical order; duplicates dropped
    AttrClass cls = AttrClass::Intensity;
    double onValue = 1.0, offValue = 0.0;  // clamped 0..1
    int width = 1;              // params lit per step (wrapping), >= 1
    ChasePattern pattern = ChasePattern::Forward;
    std::uint32_t seed = 1;     // Random: deterministic per cycle
    double bpm = 120.0;
    double beatDivision = 1.0;  // 2 = two steps per beat
    double fadeRatio = 0.5;     // fade = step * ratio, clamped 0..1
    int steps = 0;              // 0 = exactly one pattern cycle
    bool includeOffValues = true;  // store offValue for unlit params
    std::string namePrefix = "Chase";
    int sequenceId = 1;
};

struct ChasePlan {
    bool valid = false;
    ChasePattern pattern = ChasePattern::Forward;
    Sequence sequence;  // cue-only, loop, follow-timed, chase cfg set
    int cycleSteps = 0;
    double stepSeconds = 0.0;
    std::vector<std::vector<ParamId>> litPerStep;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Wings lights symmetric pairs (i, n-1-i) moving inward; width widens
// each wing inward. Random reshuffles every cycle (seeded, and the
// first head of a cycle never repeats the previous cycle's last head
// when n > 1). Follow timing makes steps land every stepSeconds:
// fadeIn = step*fadeRatio, follow = step - fadeIn.
[[nodiscard]] ChasePlan generateChase(const ChaseSpec& spec);

struct ChaseAnalysisOptions {
    double litThreshold = 0.5;  // settled value >= this counts as lit
    double bpm = 0.0;           // 0 = derive from first cue follow+fade
    double beatDivision = 1.0;
};

struct ChaseAnalysis {
    std::map<ParamId, double> dutyCycle;  // fraction of cues lit
    int cues = 0;
    int maxLit = 0, minLit = 0;
    double meanLit = 0.0;
    double stepSeconds = 0.0, cycleSeconds = 0.0;
    std::vector<ParamId> neverLit, alwaysLit;
    int darkSteps = 0, fullSteps = 0;  // cues with nothing / everything lit
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

[[nodiscard]] ChaseAnalysis analyzeChase(
    const Sequence& seq, const ChaseAnalysisOptions& opts = {});

// ------------------------------------------------------- sequence surgery
struct SplitOptions {
    int tailId = 0;  // 0 = sequence.id + 1
};

struct SplitResult {
    bool valid = false;
    Sequence head, tail;
    double splitCue = 0.0;
    int headCues = 0, tailCues = 0;
    // Settled states of head+tail reproduce the original cue for cue.
    bool verified = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Split so `tail` starts at the cue numbered `atCueNumber` (exact match
// required). For a tracking sequence the tail's first cue becomes a
// block cue storing its full settled state, so the tail plays
// standalone exactly as it did inside the original. Splitting at the
// first cue yields an empty head (valid, warned).
[[nodiscard]] SplitResult splitSequence(const Sequence& seq,
                                        double atCueNumber,
                                        const SplitOptions& opts = {});

struct MergeOptions {
    double numberOffset = 0.0;  // added to every B cue number
    bool autoOffset = true;     // raise offset so B starts after A
    double gap = 10.0;          // autoOffset: A-last -> B-first distance
    std::string name;           // empty = "A + B"
    int id = 0;                 // 0 = A.id
};

struct MergeResult {
    bool valid = false;
    Sequence sequence;  // always tracking (see below)
    double appliedOffset = 0.0;
    int cuesFromA = 0, cuesFromB = 0;
    bool verified = false;  // every settled state preserved
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Concatenate A then B. B's first cue becomes a block cue carrying its
// settled state inside B, so B plays exactly as before regardless of
// what A tracked into it. Cue-only sources are normalised: each of
// their cues becomes a block cue (settled state unchanged). Without
// autoOffset, an offset that collides with / precedes A's last cue is
// invalid. Loop/chase config of A is dropped (warned); B's loop wins.
[[nodiscard]] MergeResult mergeSequences(const Sequence& a, const Sequence& b,
                                         const MergeOptions& opts = {});

// -------------------------------------------------------------- cue search
enum class ParamPresence { Stored, Settled, Changed };
enum class LitFilter { Any, Lit, Dark };

struct CueQuery {
    std::string nameContains;
    bool caseSensitive = false;
    std::optional<ParamId> param;
    ParamPresence presence = ParamPresence::Settled;
    std::optional<AttrClass> cls;  // present in the settled state
    // Value range: on `param`'s settled value when param is set (absent
    // param never matches), otherwise any settled value in range.
    std::optional<double> minValue, maxValue;
    std::optional<pb::TriggerMode> trigger;
    std::optional<bool> block;
    std::optional<double> minFadeIn, maxFadeIn;
    std::optional<double> cueFrom, cueTo;  // inclusive cue-number range
    LitFilter lit = LitFilter::Any;
    double litThreshold = 0.05;  // total settled intensity considered lit
    bool onlyChanged = false;    // settled state differs from previous cue
    double epsilon = 1e-6;
};

struct CueMatch {
    std::size_t index = 0;
    double cueNumber = 0.0;
    std::string name;
    std::vector<std::string> reasons;  // one per criterion that matched
    double totalIntensity = 0.0;
    int changedParams = 0;  // vs previous settled state
};

struct SearchResult {
    std::vector<CueMatch> matches;
    int scanned = 0;
    [[nodiscard]] std::string describe() const;
};

// All set criteria must hold (AND). Changed = settled value added,
// removed, reclassed or moved by more than epsilon vs the previous
// cue's settled state (first cue compares against empty).
[[nodiscard]] SearchResult findCues(const Sequence& seq,
                                    const CueQuery& query);

struct ParamUsage {
    ParamId param = 0;
    bool present = false;  // stored or settled anywhere
    int storedCount = 0, settledCount = 0, changedCount = 0;
    int litCount = 0;  // settled value > threshold
    double minValue = 0.0, maxValue = 0.0;  // settled, when present
    std::optional<double> firstCue, lastCue;          // settled presence
    std::optional<double> firstStoredCue, lastStoredCue;
    std::vector<double> storedAt, changedAt;  // cue numbers
    [[nodiscard]] std::string describe() const;
};

[[nodiscard]] ParamUsage paramUsage(const Sequence& seq, ParamId param,
                                    double threshold = 0.05);

// ----------------------------------------------------------- energy profile
struct EnergyOptions {
    double manualDwellSec = 5.0;  // assumed operator wait (manual cues)
    double litThreshold = 0.05;
    double fullBlastTotal = 0.0;  // <=0: 90% of peak total
    double longFullBlastSec = 60.0;
};

struct CueEnergy {
    std::size_t index = 0;
    double cueNumber = 0.0;
    std::string name;
    double startSec = 0.0;
    double dwellSec = 0.0;  // until next cue starts (last: settle+dwell)
    double totalIntensity = 0.0;
    double meanIntensity = 0.0;  // over intensity params present
    double maxIntensity = 0.0;
    int litCount = 0, intensityParams = 0;
    double exposure = 0.0;     // totalIntensity * dwellSec
    double deltaTotal = 0.0;   // vs previous cue
    bool blackout = false;     // total <= litThreshold
};

struct EnergyReport {
    std::vector<CueEnergy> cues;
    double totalExposure = 0.0;
    double durationSec = 0.0;
    double peakTotal = 0.0;
    double meanTotal = 0.0;       // time-weighted
    double dynamicRange = 0.0;    // peak - darkest lit total (0 if none)
    int blackoutCues = 0;
    std::optional<double> brightestCue, darkestLitCue;
    double longestFullBlastSec = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Timeline model as play6 duration fit: timecode anchors fixed, follow
// gaps after settle, assumed manual dwell, starts never move backwards.
// Exposure uses the settled total over the whole dwell (fade shape is
// play6 trajectory's job), so it is a duty estimate, not a meter.
[[nodiscard]] EnergyReport energyProfile(const Sequence& seq,
                                         const EnergyOptions& opts = {});

// ------------------------------------------------- assignment planner
struct AssignRequest {
    std::string name;
    Sequence sequence;  // only its stored parameter set is used
    int priority = 0;   // placed first when higher
    bool fixed = false;  // pinned: reserves its slot on every page
    int preferredPage = 0, preferredSlot = 0;  // 0 = no preference
    int exclusiveGroup = 0;  // peers warned when sharing a page
};

struct AssignOptions {
    int pages = 2, slotsPerPage = 10;
    double overlapWeight = 10.0;     // per unit shared-param ratio
    double preferenceWeight = 1.0;   // per slot of preference distance
    int improvePasses = 4;           // local swap/move passes (0 = greedy)
};

struct Placement {
    int request = -1;  // index into requests
    int page = 0, slot = 0;  // 1-based
    double cost = 0.0;       // preference + overlap vs final page-mates
    int overlapParams = 0;   // distinct params shared with page-mates
};

struct AssignPlan {
    bool valid = false;
    std::vector<Placement> placements;  // in request order (placed only)
    std::vector<int> unplaced;          // request indices, input order
    double totalCost = 0.0;  // global cost (pairwise overlap counted once)
    int conflictPairs = 0;   // page-mate pairs sharing >= 1 parameter
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Greedy placement (fixed, then priority, then parameter count, then
// input order) choosing the cheapest free slot, then deterministic
// local improvement: any single move to a free slot or pairwise swap
// that lowers the global cost is taken, best first, per pass. Fixed
// requests overlap every page and block their slot everywhere.
[[nodiscard]] AssignPlan planAssignments(
    const std::vector<AssignRequest>& requests,
    const AssignOptions& opts = {});

// ------------------------------------------------ staged release planner
struct ReleaseCandidate {
    std::string name;
    ValueMap values;  // settled contribution (pre-master)
    int priority = 0;
    double master = 1.0;  // scales intensity, clamped 0..1
    long assertionOrder = 0;  // LTP: higher = more recently asserted
    double releaseFadeSec = 1.0;
    bool protected_ = false;  // kept unless includeProtected
};

struct ReleaseOptions {
    bool includeProtected = false;
    double maxStepDelta = 0.25;  // |total intensity change| budget/step
};

struct ReleaseStep {
    int candidate = -1;
    std::string name;
    double intensityBefore = 0.0, intensityAfter = 0.0;
    double delta = 0.0;  // after - before (positive = got brighter)
    double fadeSec = 0.0;
    double cumulativeSec = 0.0;  // fades run back to back
    ValueMap remainingValues;    // arbitrated state after this step
};

struct ReleasePlan {
    std::vector<ReleaseStep> steps;
    std::vector<int> kept;  // protected candidates not released
    double startIntensity = 0.0, endIntensity = 0.0;
    double maxStepDeltaObserved = 0.0;
    double totalFadeSec = 0.0;
    bool smooth = true;  // every step within maxStepDelta
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Arbitration mirrors playback2 on settled states: highest priority
// tier present wins per parameter, intensity HTP (master-scaled) in
// the tier, other classes LTP by assertionOrder. Greedy: each step
// releases the candidate whose removal moves total intensity least
// (ties: lower priority, then input order) -- so a high-priority zero
// blocking a lit lower tier is released last, and the step that
// finally unblocks it is flagged if intensity rises.
[[nodiscard]] ReleasePlan planStagedRelease(
    const std::vector<ReleaseCandidate>& candidates,
    const ReleaseOptions& opts = {});

}  // namespace lumen::play7
