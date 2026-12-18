// LUMEN converse depth-6: grounded, multi-operator, accessible dialogue
// (converse6 slice).
//
// Depth over converse (dialogue), converse2 (extraction/routing/handoff),
// converse3 (local LM abstraction), converse4 (session memory/teach/
// what-if/summary) and converse5 (governance/plans/verification/turns).
// Those layers decide what was said and whether it may act; this layer
// covers how a *shared, imperfect, multi-person* conversation stays
// grounded and usable:
//
//   * common ground: propositions proposed / accepted / rejected /
//     contested / retracted / expired, same-key conflicts surfaced
//     instead of silently overwritten, checksummed persistence;
//   * incremental speech: partial ASR hypotheses with a stable prefix,
//     explicit revisions when the recogniser changes its mind,
//     low-confidence and out-of-order rejection, endpoint detection;
//   * domain lexicon repair: edit-distance + phonetic correction of
//     fixture/group names with ambiguity margin, spelled-letter parsing
//     (NATO + Italian letter names) and digit-by-digit readback (IT/EN);
//   * multi-operator arbitration: participant roles, who may propose /
//     confirm / override, conflicting commands from different people,
//     a safety stop anyone present can raise and only an operator or
//     safety officer can clear, full attribution audit;
//   * accessibility adaptation: sentence-aware chunking, caption cue
//     segmentation with reading-speed timing, plain-language
//     simplification, reading-ease stats, screen-reader announcement
//     priority, switch-access scanning groups;
//   * trade-off negotiation: weighted criteria (higher/lower better),
//     Pareto frontier, vetoes, multi-stakeholder maximin compromise and
//     a plain-language explanation of winner vs runner-up;
//   * temporal references: IT/EN "tra 10 minuti", "alle 21:30",
//     "al prossimo ritornello", countdown formatting, reminder queue
//     with snooze/cancel.
//
// All local, deterministic, stdlib-only, no model, no network, no file
// I/O (callers own persistence of the serialised strings). Demo mode
// only: nothing here emits intents or physical-output vocabulary; a
// safety stop here is a conversational latch for the caller, never an
// output command. This layer can only clarify, delay or withhold.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::converse6 {

// ---------------------------------------------------------------- utils
std::uint64_t fnv1a64(const std::string& s);
// Lowercase + fold common IT accented vowels to ASCII (for matching).
std::string foldText(const std::string& s);
std::string trim(const std::string& s);
std::vector<std::string> splitWords(const std::string& s);
// Escape for the canonical line formats below (\\, tab, LF, CR, comma).
std::string escapeField(const std::string& s);
std::optional<std::string> unescapeField(const std::string& s);
double clamp01(double v);

// ---------------------------------------------------------- common ground
enum class PropState {
    Proposed, Accepted, Rejected, Contested, Retracted, Expired
};
const char* propStateName(PropState s);

struct Proposition {
    std::string id;
    std::string key;    // e.g. "venue", "palette", "curfew"
    std::string value;
    std::string source;  // participant id / "assistant"
    PropState state = PropState::Proposed;
    double confidence = 1.0;      // clamped 0..1
    std::int64_t proposedAt = 0;
    std::int64_t expiresAt = 0;   // 0 = never
};

enum class ProposeResult { Added, Reinforced, ConflictContested,
                           DuplicateId, Invalid };

// Shared beliefs of the conversation. A new value for a key that already
// has an active (proposed/accepted/contested) different value does NOT
// overwrite it: both become Contested until resolve() picks a winner.
// Re-proposing the same key+value reinforces confidence instead of
// duplicating. Only the source may retract its own proposition.
class CommonGround {
public:
    static constexpr std::size_t kMaxProps = 512;
    ProposeResult propose(Proposition p);
    bool accept(const std::string& id, const std::string& by);
    bool reject(const std::string& id, const std::string& by);
    bool retract(const std::string& id, const std::string& by);
    // Winner becomes Accepted; every other active prop for the key is
    // Rejected. False if the id is unknown or not active for that key.
    bool resolve(const std::string& key, const std::string& winningId,
                 const std::string& by);
    // Accepted, unexpired value for a key (contested keys yield nullopt).
    std::optional<Proposition> agreed(const std::string& key,
                                      std::int64_t now) const;
    std::vector<std::string> contestedKeys() const;
    std::vector<Proposition> pending() const;  // Proposed, in order
    const std::vector<Proposition>& all() const { return props_; }
    std::size_t expire(std::int64_t now);  // active -> Expired, count
    const std::vector<std::string>& audit() const { return audit_; }
    std::string serialize() const;
    static std::optional<CommonGround> deserialize(
        const std::string& data, std::string* error = nullptr);

private:
    std::vector<Proposition> props_;
    std::vector<std::string> audit_;
    Proposition* find(const std::string& id);
};

// ------------------------------------------------- incremental speech
struct PartialHypothesis {
    std::string text;
    double confidence = 1.0;   // clamped 0..1
    std::int64_t atMs = 0;
    bool isFinal = false;
};

enum class StreamEvent {
    None,          // accepted, stable prefix unchanged
    Extended,      // stable prefix grew
    Revised,       // recogniser changed already-stable words
    Final,         // final hypothesis committed
    RejectedLowConfidence,
    RejectedOutOfOrder
};
const char* streamEventName(StreamEvent e);

struct StreamUpdate {
    StreamEvent event = StreamEvent::None;
    std::string stableText;    // words safe to show/act on tentatively
    std::string volatileText;  // tail that may still change
    int revisionCount = 0;
    bool endpointReady = false;
};

// Stabilises streaming ASR partials. A word becomes stable when it
// appears at the same position in two consecutive hypotheses (or in the
// final). If a later hypothesis contradicts stable words, that is an
// explicit Revised event and the stable prefix shrinks to the
// divergence — callers must not have acted irreversibly on it.
class HypothesisStabilizer {
public:
    explicit HypothesisStabilizer(double minConfidence = 0.35,
                                  std::int64_t endpointSilenceMs = 700)
        : minConf_(clamp01(minConfidence)),
          endpointSilenceMs_(endpointSilenceMs) {}
    StreamUpdate feed(const PartialHypothesis& h);
    // True when nothing arrived for endpointSilenceMs and we hold text.
    bool endpointReady(std::int64_t nowMs) const;
    const std::string& stableText() const { return stable_; }
    int revisionCount() const { return revisions_; }
    bool finished() const { return finished_; }
    void reset();

private:
    double minConf_;
    std::int64_t endpointSilenceMs_;
    std::vector<std::string> prevWords_;
    std::vector<std::string> stableWords_;
    std::string stable_;
    std::int64_t lastAtMs_ = -1;
    int revisions_ = 0;
    bool finished_ = false;
};

// ------------------------------------------------------ lexicon repair
std::size_t levenshtein(const std::string& a, const std::string& b);
// Coarse IT/EN phonetic key: ph->f, ch/gh hard, gli->li, gn->n, sc+e/i,
// silent h dropped, doubled letters collapsed, z->s, v->f, qu->k.
std::string phoneticKey(const std::string& word);

struct LexEntry {
    std::string canonical;              // e.g. "Wash Front"
    std::vector<std::string> aliases;   // e.g. {"front wash", "lavaggi"}
    std::string kind;                   // "group", "fixture", "palette"...
};

struct Correction {
    std::string input;
    std::string best;          // canonical of the winner, "" if none
    double bestScore = 0.0;    // 0..1
    double runnerUpScore = 0.0;
    bool ambiguous = false;    // margin < 0.08 with a real runner-up
    bool exact = false;
    // (canonical, score), best first, at most maxCandidates.
    std::vector<std::pair<std::string, double>> candidates;
};

// Rank lexicon entries against a (possibly mis-heard) term. Exact folded
// match on canonical/alias scores 1; otherwise similarity is
// 1 - lev/maxLen, boosted when phonetic keys match. Entries scoring
// below 0.45 are dropped, so gibberish yields no best.
Correction correctTerm(const std::string& input,
                       const std::vector<LexEntry>& lexicon,
                       std::size_t maxCandidates = 3);

// Parse spelled letters: NATO ("alfa bravo"), Italian letter names
// ("emme a", "doppia vu" = W, "ics" = X) or bare single letters.
// Returns the uppercase string, or nullopt on any unknown token.
std::optional<std::string> parseSpelled(const std::string& text);
// Parse digit-by-digit speech IT/EN ("tre uno due", "three one two",
// "doppio tre" = 33, mixed literal digits). Nullopt on unknown token.
std::optional<std::string> parseDigitSequence(const std::string& text);
// Readback for confirmation: "312" -> "tre uno due" / "three one two".
// Empty string if the input is not all digits.
std::string readbackDigits(const std::string& digits, bool italian);

// ------------------------------------------------------- multi-operator
enum class PartyRole { Guest, Performer, Operator, Designer,
                       SafetyOfficer };
const char* partyRoleName(PartyRole r);
int partyRoleRank(PartyRole r);  // Guest 0 .. SafetyOfficer 4

struct Participant {
    std::string id;
    std::string name;
    PartyRole role = PartyRole::Guest;
    bool present = true;
};

enum class Arbitration {
    Allow,             // proposal becomes the active one for its key
    Queue,             // lower rank than the active holder; wait
    NeedsConfirmation, // guest proposal; an operator must confirm
    ConflictAsk,       // equal rank, different value; ask a human
    DenyAbsent,        // unknown or not present
    DenySafetyLatch,   // safety latch is on; only clear/stop pass
    SafetyOverride     // safety stop raised; everything else cleared
};
const char* arbitrationName(Arbitration a);

struct FloorProposal {
    std::string participantId;
    std::string actionKey;  // e.g. "palette", "director.mode"
    std::string value;
    bool isSafetyStop = false;
    std::int64_t at = 0;
};

// Several people talking to one console. Anyone present may raise a
// safety stop (it latches and clears active proposals); only Operator
// or SafetyOfficer may clear it. Guests need operator confirmation.
// On a conflicting value the higher role wins, equal roles must ask,
// lower roles queue. Every decision is audit-logged with attribution.
class MultiParty {
public:
    bool addParticipant(Participant p);   // false: empty/duplicate id
    bool setPresent(const std::string& id, bool present);
    const std::vector<Participant>& participants() const { return people_; }
    Arbitration submit(const FloorProposal& p);
    // Confirm a guest's pending proposal for a key. Confirmer must be
    // present, Operator+, and not the proposer.
    Arbitration confirmPending(const std::string& actionKey,
                               const std::string& confirmerId);
    bool clearSafety(const std::string& byId);
    bool safetyLatched() const { return safetyLatch_; }
    std::optional<FloorProposal> active(const std::string& key) const;
    std::optional<FloorProposal> pendingGuest(
        const std::string& key) const;
    const std::vector<std::string>& audit() const { return audit_; }

private:
    std::vector<Participant> people_;
    std::map<std::string, FloorProposal> active_;
    std::map<std::string, FloorProposal> pendingGuest_;
    std::vector<std::string> audit_;
    bool safetyLatch_ = false;
    const Participant* find(const std::string& id) const;
};

// -------------------------------------------------------- accessibility
struct AccessProfile {
    bool screenReader = false;
    bool captions = false;
    bool simplified = false;
    bool largeText = false;
    bool reduceMotion = false;
    bool switchAccess = false;
    int maxChunkWords = 40;     // clamped 5..200
    int captionMaxChars = 42;   // per line, clamped 16..84
    int captionMinMs = 1000;    // clamped 400..6000
    double captionCharsPerSec = 17.0;  // clamped 5..40
};
AccessProfile normalizedProfile(AccessProfile p);

// Sentence-aware chunking: whole sentences packed up to maxWords; a
// single over-long sentence is hard-split. Never returns empty chunks.
std::vector<std::string> chunkText(const std::string& text, int maxWords);

struct CaptionCue {
    std::string text;  // at most two lines, '\n' separated
    std::int64_t startMs = 0;
    std::int64_t endMs = 0;
};
// Sequential cues timed by reading speed, honouring the minimum dwell.
std::vector<CaptionCue> captionCues(const std::string& text,
                                    const AccessProfile& profile);

// Plain-language pass: known jargon/filler replaced (IT + EN),
// parentheticals dropped, whitespace normalised. Numbers untouched.
std::string simplifyText(const std::string& text);

struct ReadingStats {
    int words = 0;
    int sentences = 0;
    double avgWordsPerSentence = 0.0;
    double longWordRatio = 0.0;  // words with >= 9 letters
    double easeScore = 100.0;    // 0..100, higher = easier
};
ReadingStats readingStats(const std::string& text);

enum class AnnouncePriority { Polite, Assertive, Safety };
const char* announcePriorityName(AnnouncePriority p);
// Safety vocabulary -> Safety; errors/failures -> Assertive; else Polite.
AnnouncePriority announcementPriority(const std::string& text);

struct AdaptedReply {
    std::vector<std::string> chunks;
    std::vector<CaptionCue> captions;  // empty unless profile.captions
    AnnouncePriority priority = AnnouncePriority::Polite;
    std::string announcement;  // first chunk (screen-reader summary)
};
AdaptedReply adaptReply(const std::string& text,
                        const AccessProfile& profile);

// Switch-access scanning: options split into groups a single-switch
// user steps through. groupSize clamped >= 1; empty options -> empty.
std::vector<std::vector<std::string>> scanGroups(
    const std::vector<std::string>& options, int groupSize);

// --------------------------------------------------------- negotiation
struct Criterion {
    std::string name;
    double weight = 1.0;       // <= 0 criteria are ignored
    bool higherBetter = true;
};
struct NegOption {
    std::string id;
    std::string label;
    std::map<std::string, double> scores;  // criterion -> 0..1 raw
    bool vetoed = false;
    std::string vetoReason;
};
struct ScoredOption {
    std::string id;
    double total = 0.0;        // weighted, oriented, 0..1
    int rank = 0;              // 1 = best among non-vetoed; 0 if vetoed
    bool pareto = false;
    bool vetoed = false;
    std::vector<std::string> missingCriteria;  // scored as 0, flagged
};
// Vetoed options keep total 0 and rank 0. Ties break by id (stable,
// deterministic). Missing criterion scores count 0 and are reported.
std::vector<ScoredOption> evaluateOptions(
    const std::vector<NegOption>& options,
    const std::vector<Criterion>& criteria);
// Ids of non-vetoed options not dominated on every oriented criterion.
std::vector<std::string> paretoFrontier(
    const std::vector<NegOption>& options,
    const std::vector<Criterion>& criteria);

struct Stakeholder {
    std::string id;
    std::map<std::string, double> weights;  // criterion -> weight
};
struct Compromise {
    std::string optionId;      // "" when nothing is eligible
    double worstStakeholder = 0.0;  // maximin value of the winner
    double meanStakeholder = 0.0;
    std::map<std::string, double> perStakeholder;  // winner's scores
};
// Maximin compromise: maximise the least-satisfied stakeholder, then
// the mean, then id order. Vetoed options are never chosen.
Compromise compromiseOption(const std::vector<NegOption>& options,
                            const std::vector<Criterion>& criteria,
                            const std::vector<Stakeholder>& stakeholders);
// Plain-language winner-vs-runner-up note (IT if italian=true), listing
// criteria differing by >= 0.05 oriented points.
std::string explainChoice(const NegOption& winner,
                          const NegOption& runnerUp,
                          const std::vector<Criterion>& criteria,
                          bool italian);

// ------------------------------------------------------------ temporal
enum class TimeRefKind { Unknown, Immediate, Relative, Clock, NextEvent };
const char* timeRefKindName(TimeRefKind k);
struct TimeRef {
    TimeRefKind kind = TimeRefKind::Unknown;
    std::int64_t secondsFromNow = -1;  // -1 when not computable
    int clockMinutes = -1;             // minutes of day for Clock
    std::string eventName;             // e.g. "chorus", "song-end"
    double confidence = 0.0;
};
// IT/EN: "subito/now", "tra 10 minuti", "in 2 hours", "fra mezz'ora",
// "alle 21:30", "at 9pm", "al prossimo ritornello", "a fine brano".
// Clock times already past today roll to tomorrow. nowMinutesOfDay is
// clamped 0..1439.
TimeRef parseTimeReference(const std::string& text, int nowMinutesOfDay);
// "45 s", "5 min", "1 h 05 min", "2 h" (IT/EN same abbreviations).
std::string formatCountdown(std::int64_t seconds);

struct Reminder {
    std::string id;
    std::string label;
    std::int64_t atSec = 0;
};
class ReminderQueue {
public:
    bool schedule(Reminder r);             // false: empty/duplicate id
    bool cancel(const std::string& id);
    bool snooze(const std::string& id, std::int64_t deltaSec);
    // Remove and return everything due at `now`, earliest first.
    std::vector<Reminder> due(std::int64_t now);
    std::optional<Reminder> next() const;  // earliest pending
    std::size_t size() const { return items_.size(); }

private:
    std::vector<Reminder> items_;
};

}  // namespace lumen::converse6
