#pragma once
// LUMEN fixture depth-14: DMX daisy-chain run planning (lumen::fix14).
//
// Declared topology arithmetic only, from caller-entered fixture order,
// cable segment lengths and caller-declared per-run limits (fixtures
// per run, metres per run): greedy segmentation into runs, terminator
// and splitter-port counts, known-cable totals, slack-adjusted cut
// lists and connector counts. No chain limit is built in and no
// electrical signal-integrity claim is made: Ready means only "within
// the limits the caller entered", and with no limit entered the plan
// is Unknown, never Ready. (Signal integrity lives in the hal layer.)
//
// Declared segmentation model: fixtures are taken in entered order;
// a new run starts before a fixture when adding it would exceed a
// declared limit. The fixture's entered cable-from-previous segment
// travels with it and becomes its home-run segment in the new run.
// A single segment longer than the declared run limit cannot be
// split: it sits alone in its run and the plan is Exceeds.
//
// Demo mode only: runs and lengths are data; nothing is patched,
// terminated, emitted over DMX or physically output. Unknown segment
// length stays unknown: run length is then unknown and cable totals
// are lower bounds, named as such.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix14 {

struct ChainIssue {
    std::string code;
    std::string detail;
};

// Caller-declared limits; either or both may be set. Neither set
// judges nothing (verdict Unknown).
struct ChainLimits {
    std::optional<int> maxFixturesPerRun;   // >= 1 when set
    std::optional<double> maxRunLengthM;    // > 0 when set
};
[[nodiscard]] std::vector<ChainIssue> validateChainLimits(const ChainLimits& limits);

struct ChainFixture {
    std::string id;
    // Cable segment feeding this fixture (from the previous fixture,
    // or the home run from source/splitter for a run's first fixture).
    std::optional<double> cableFromPreviousM; // unknown stays unknown
};

enum class ChainVerdict { Ready, Exceeds, Unknown, Invalid };

struct ChainRun {
    std::vector<std::string> fixtureIds; // entered order
    std::optional<double> lengthM;       // nullopt if any segment unknown
    double knownLengthM = 0.0;           // sum of known segments only
    std::size_t unknownSegments = 0;
};

struct ChainReport {
    ChainVerdict verdict = ChainVerdict::Unknown;
    std::vector<ChainRun> runs; // in order; empty input -> no runs
    std::size_t fixtureCount = 0;
    std::size_t terminatorsNeeded = 0;   // one per run end (declared)
    std::size_t splitterPortsNeeded = 0; // one per run (declared)
    double knownCableTotalM = 0.0;       // lower bound if unknowns > 0
    std::size_t unknownSegmentCount = 0;
    std::optional<double> longestRunM; // longest fully-known run only
    std::vector<ChainIssue> issues;    // duplicates, invalid values, ...
};

// Segment `fixtures` into runs under the declared limits. Invalid
// entered values (empty/duplicate id, negative or non-finite cable,
// invalid limits) make the verdict Invalid; the offending fixture is
// still listed in its run so nothing vanishes, but no Ready claim is
// made. Unknown cable or no declared limit: Unknown. A lone segment
// over the length limit: Exceeds.
[[nodiscard]] ChainReport planChains(const std::vector<ChainFixture>& fixtures,
                                     const ChainLimits& limits);

// ------------------------------------------------------------ helpers
// Lower bound on runs from fixture count alone: ceil(count/maxPerRun).
[[nodiscard]] std::optional<long long> minRunsByCount(long long fixtureCount,
                                                      int maxFixturesPerRun);
// Headroom left in a run: maxLength - runLength (negative = over).
[[nodiscard]] std::optional<double> chainRunHeadroomM(double runLengthM, double maxRunLengthM);
// One cable length with a declared slack fraction >= 0 added.
[[nodiscard]] std::optional<double> cableWithSlackM(double lengthM, double slackFraction);

struct CutList {
    std::vector<double> cutsM; // input order, slack applied
    double totalM = 0.0;
    std::optional<double> longestCutM; // nullopt for an empty list
};
// Slack-adjusted cut list from entered segment lengths. Any negative
// or non-finite segment (or slack) makes the whole list nullopt:
// a partial cut list would silently under-order cable.
[[nodiscard]] std::optional<CutList> cableCutList(const std::vector<double>& segmentsM,
                                                  double slackFraction);
// Cable ends to terminate/connectorise: 2 per segment.
[[nodiscard]] std::optional<long long> cableEnds(long long segmentCount);

} // namespace lumen::fix14
