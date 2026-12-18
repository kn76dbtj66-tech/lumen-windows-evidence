#pragma once
// LUMEN hal8 -- clock / timecode synchronisation planning (depth layer).
//
// hal7 budgeted frame latency; this module plans *when* things agree they
// are: simplified PTP best-master election over caller-supplied node data,
// oscillator drift / holdover arithmetic over a show duration, sACN sync
// universe and timecode frame-rate consistency, an offset budget, and
// timecode frame arithmetic (incl. 29.97 drop-frame). All timestamps and
// durations are caller-supplied; no wall clock is read.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): planning only. Nothing here opens a
// socket, joins a PTP/sACN domain, sends a sync/timecode packet, disciplines
// a clock, or enables output. Election is a documented simplification of
// IEEE 1588 BMCA for planning, not a PTP implementation.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal8 {

enum class SyncKind { Internal, Ntp, Ptp, Ltc, Mtc, ArtNetTimeCode, SacnSync, Gps };
[[nodiscard]] const char* syncKindName(SyncKind k);
// Typical achievable offset planning estimate in nanoseconds (labelled
// estimate, not a measurement): GPS/PTP sub-us, NTP ~ms, LTC/MTC ~frame.
[[nodiscard]] std::int64_t typicalOffsetNs(SyncKind k);

struct ClockNode {
    std::string id;
    SyncKind kind = SyncKind::Ptp;
    int domain = 0;                 // PTP domain / sync group id
    int priority1 = 128;            // BMCA: lower wins (0..255)
    int clockClass = 248;           // BMCA: lower wins (6=GPS-locked .. 248)
    std::int64_t accuracyNs = 1000; // claimed accuracy, lower wins
    int priority2 = 128;            // BMCA tiebreak, lower wins
    bool grandmasterCandidate = false;
    bool forcedGrandmaster = false; // operator pin (planning flag only)
    double oscillatorPpm = 10.0;    // free-running drift when sync is lost
    int syncUniverse = 0;           // sACN sync universe, 0 = none
    double timecodeFps = 0.0;       // 0 = no timecode; else 24/25/29.97/30
};

// Strict BMCA-ish ordering key comparison: priority1, clockClass,
// accuracyNs, priority2, then id (deterministic). True if a beats b.
[[nodiscard]] bool beatsInElection(const ClockNode& a, const ClockNode& b);

struct ElectionResult {
    std::optional<std::string> grandmasterId;  // nullopt: no candidate
    std::vector<std::string> ranking;          // candidates, best first
    std::vector<hal2::Issue> issues;
};

// Drift / holdover arithmetic (ppm = parts per million frequency error).
[[nodiscard]] double driftMs(double ppm, double durationSec);
// Seconds until |drift| reaches budgetMs; nullopt if ppm == 0 (never).
[[nodiscard]] std::optional<double> holdoverSec(double ppm, double budgetMs);
// Oscillator quality needed to stay inside budgetMs for durationSec.
[[nodiscard]] double requiredPpm(double budgetMs, double durationSec);

// Timecode arithmetic. fps must be 24, 25, 29.97 (drop-frame) or 30.
[[nodiscard]] bool isSupportedFps(double fps);
[[nodiscard]] std::optional<std::int64_t> timecodeToFrames(
    int hh, int mm, int ss, int ff, double fps);
[[nodiscard]] std::optional<std::string> framesToTimecode(std::int64_t frames, double fps);
[[nodiscard]] double framesToMs(std::int64_t frames, double fps);

struct OffsetComponent {
    std::string name;
    std::int64_t offsetNs = 0;  // worst-case contribution
};
struct OffsetBudget {
    std::int64_t worstCaseNs = 0;  // plain sum
    std::int64_t rssNs = 0;        // root-sum-square (independent errors)
    std::string dominant;          // largest contributor ("" if none)
    bool withinBudget = false;     // worst case <= budget
};
[[nodiscard]] OffsetBudget evaluateOffsetBudget(
    const std::vector<OffsetComponent>& components, std::int64_t budgetNs);

struct ShowSyncReport {
    std::string worstNodeId;    // largest |drift| over the show ("" if empty)
    double worstDriftMs = 0.0;
    bool withinBudget = false;
    std::vector<hal2::Issue> issues;
};

class SyncPlan {
public:
    bool addNode(const ClockNode& node, std::string* error = nullptr);
    bool removeNode(const std::string& id);
    [[nodiscard]] const std::vector<ClockNode>& nodes() const { return nodes_; }
    [[nodiscard]] const ClockNode* find(const std::string& id) const;
    [[nodiscard]] std::vector<int> domains() const;  // sorted unique

    [[nodiscard]] ElectionResult electGrandmaster(int domain) const;
    // Whole-plan validation: domain with no GM candidate, >1 forced GM in a
    // domain, forced GM that would lose the election, sACN sync universe
    // claimed by two domains / out of range, mixed timecode fps, bad fields.
    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    // If sync were lost at show start, does every node hold budgetMs for
    // durationSec on its own oscillator? Advisory worst-node report.
    [[nodiscard]] ShowSyncReport evaluateShow(double durationSec, double budgetMs) const;
    [[nodiscard]] std::string summary() const;

private:
    std::vector<ClockNode> nodes_;
};

}  // namespace lumen::hal8
