#pragma once
// Backup-console failover: leader election, readiness gates, quorum and
// epoch fencing policy. Pure decision logic — the simulation (or a future
// real transport) supplies candidate snapshots and acts on the result.
#include "lumen/netsync/common.hpp"

#include <optional>
#include <vector>

namespace lumen::netsync {

enum class NodeRole { Primary, Backup, Observer };
std::string toString(NodeRole r);

struct FailoverConfig {
    std::int64_t heartbeatTimeoutMs = 1000; // leader silent this long => election
    std::uint64_t maxPromotableLag = 100;   // applied-seq lag gate for promotion
    // Quorum (majority of voting members reachable) prevents split-brain
    // but a 2-console pair can never reach it after losing the primary —
    // a pair needs a witness (observer counts as voter) or quorum off.
    // Default off: for a live show, availability + epoch fencing on heal
    // beats a dark stage. Turn on for 3+ console rigs.
    bool requireQuorum = false;
    bool autoFailback = false;              // returning primary retakes leadership
    std::int64_t failbackStableMs = 5000;   // ...only after being stable this long
};

struct CandidateInfo {
    std::string id;
    int priority = 100;          // higher wins (operator-assigned)
    bool alive = false;
    bool observer = false;       // observers vote (witness) but never lead
    std::int64_t lastSeenMs = 0; // last heartbeat heard from this candidate
    std::uint64_t appliedSeq = 0;// freshness: deltas applied (higher = newer)
    std::uint64_t lag = 0;       // behind the freshest known state
};

struct ElectionResult {
    bool elected = false;
    std::string winnerId;
    std::uint64_t newEpoch = 0; // currentEpoch + 1 when elected (fencing token)
    bool quorumMet = false;
    std::string reason;                    // human/AI-readable explanation
    std::vector<std::string> rejected;     // "id: why not" for every non-winner
};

// Deterministic election over the reachable candidates.
// Ranking: priority desc, then freshness (appliedSeq) desc, then id asc.
// Gates: alive, non-observer, heartbeat fresh, lag within limit.
// `force` (operator override) bypasses the lag + quorum gates, never the
// alive/observer gates. `totalVotingMembers` is the configured session
// size (including unreachable/dead voters) for the quorum denominator.
ElectionResult evaluateElection(const std::vector<CandidateInfo>& reachable,
                                int totalVotingMembers,
                                std::uint64_t currentEpoch, std::int64_t nowMs,
                                const FailoverConfig& config, bool force = false);

// Stateful supervisor: watches the leader, triggers one election per
// leader-loss episode, remembers failover count and event explanations.
class FailoverManager {
public:
    explicit FailoverManager(FailoverConfig config = {}) : config_(config) {}
    const FailoverConfig& config() const { return config_; }
    void setConfig(const FailoverConfig& c) { config_ = c; }

    void observeLeader(const std::string& leaderId, std::uint64_t epoch,
                       std::int64_t nowMs);
    // Call periodically. Returns an election result only when the leader
    // has been silent past the timeout (or was never observed).
    std::optional<ElectionResult> tick(
        const std::vector<CandidateInfo>& reachable, int totalVotingMembers,
        std::int64_t nowMs);
    // Operator-initiated takeover (bypasses the timeout; gates per force).
    ElectionResult manualPromote(const std::vector<CandidateInfo>& reachable,
                                 int totalVotingMembers, std::int64_t nowMs,
                                 bool force = false);
    bool shouldFailback(const std::string& originalPrimaryId,
                        const std::vector<CandidateInfo>& reachable,
                        std::int64_t originalStableSinceMs,
                        std::int64_t nowMs) const;

    const std::string& leaderId() const { return leaderId_; }
    std::uint64_t epoch() const { return epoch_; }
    int failoverCount() const { return failoverCount_; }
    const std::vector<std::string>& events() const { return events_; }

private:
    FailoverConfig config_;
    std::string leaderId_;
    std::uint64_t epoch_ = 0;
    std::int64_t lastLeaderSeenMs_ = -1;
    std::int64_t leaderSinceMs_ = 0;
    bool electionPending_ = false; // already tried for this silence episode
    int failoverCount_ = 0;
    std::vector<std::string> events_;
};

} // namespace lumen::netsync
