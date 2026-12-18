#include "lumen/netsync/failover.hpp"

#include <algorithm>

namespace lumen::netsync {

std::string toString(NodeRole r) {
    switch (r) {
    case NodeRole::Primary: return "primary";
    case NodeRole::Backup: return "backup";
    case NodeRole::Observer: return "observer";
    }
    return "unknown";
}

ElectionResult evaluateElection(const std::vector<CandidateInfo>& reachable,
                                int totalVotingMembers,
                                std::uint64_t currentEpoch, std::int64_t nowMs,
                                const FailoverConfig& config, bool force) {
    ElectionResult result;
    result.newEpoch = currentEpoch + 1;

    int aliveVoters = 0;
    for (const auto& c : reachable)
        if (c.alive) ++aliveVoters; // observers are witnesses: they vote
    result.quorumMet =
        totalVotingMembers <= 0 || aliveVoters * 2 > totalVotingMembers;

    std::vector<const CandidateInfo*> eligible;
    for (const auto& c : reachable) {
        std::string why;
        if (!c.alive)
            why = "not alive";
        else if (c.observer)
            why = "observer cannot lead";
        else if (nowMs - c.lastSeenMs > config.heartbeatTimeoutMs)
            why = "heartbeat stale (" +
                  std::to_string(nowMs - c.lastSeenMs) + " ms)";
        else if (!force && c.lag > config.maxPromotableLag)
            why = "lag " + std::to_string(c.lag) + " exceeds promotable max " +
                  std::to_string(config.maxPromotableLag);
        if (why.empty())
            eligible.push_back(&c);
        else
            result.rejected.push_back(c.id + ": " + why);
    }

    if (config.requireQuorum && !force && !result.quorumMet) {
        result.reason = "quorum not met: " + std::to_string(aliveVoters) +
                        " of " + std::to_string(totalVotingMembers) +
                        " voting members reachable";
        return result;
    }
    if (eligible.empty()) {
        result.reason = "no eligible candidate";
        return result;
    }
    std::sort(eligible.begin(), eligible.end(),
              [](const CandidateInfo* a, const CandidateInfo* b) {
                  if (a->priority != b->priority) return a->priority > b->priority;
                  if (a->appliedSeq != b->appliedSeq)
                      return a->appliedSeq > b->appliedSeq;
                  return a->id < b->id;
              });
    const CandidateInfo* winner = eligible.front();
    result.elected = true;
    result.winnerId = winner->id;
    result.reason = "elected " + winner->id + " (priority " +
                    std::to_string(winner->priority) + ", appliedSeq " +
                    std::to_string(winner->appliedSeq) + ", lag " +
                    std::to_string(winner->lag) + ") at epoch " +
                    std::to_string(result.newEpoch) +
                    (force ? " [operator-forced]" : "");
    for (std::size_t i = 1; i < eligible.size(); ++i)
        result.rejected.push_back(eligible[i]->id +
                                  ": outranked by " + winner->id);
    return result;
}

void FailoverManager::observeLeader(const std::string& leaderId,
                                    std::uint64_t epoch, std::int64_t nowMs) {
    if (leaderId != leaderId_ || epoch != epoch_) leaderSinceMs_ = nowMs;
    leaderId_ = leaderId;
    epoch_ = std::max(epoch_, epoch);
    lastLeaderSeenMs_ = nowMs;
    electionPending_ = false;
}

std::optional<ElectionResult> FailoverManager::tick(
    const std::vector<CandidateInfo>& reachable, int totalVotingMembers,
    std::int64_t nowMs) {
    // Leader still present and fresh? Nothing to do.
    for (const auto& c : reachable) {
        if (c.id == leaderId_ && c.alive &&
            nowMs - c.lastSeenMs <= config_.heartbeatTimeoutMs) {
            lastLeaderSeenMs_ = std::max(lastLeaderSeenMs_, c.lastSeenMs);
            electionPending_ = false;
            return std::nullopt;
        }
    }
    const bool leaderKnown = lastLeaderSeenMs_ >= 0;
    if (leaderKnown && nowMs - lastLeaderSeenMs_ <= config_.heartbeatTimeoutMs)
        return std::nullopt; // not yet past the timeout
    if (electionPending_) return std::nullopt; // one attempt per silence episode

    ElectionResult r = evaluateElection(reachable, totalVotingMembers, epoch_,
                                        nowMs, config_);
    electionPending_ = true;
    events_.push_back("election at " + std::to_string(nowMs) + " ms: " + r.reason);
    if (r.elected) {
        leaderId_ = r.winnerId;
        epoch_ = r.newEpoch;
        leaderSinceMs_ = nowMs;
        lastLeaderSeenMs_ = nowMs;
        electionPending_ = false;
        ++failoverCount_;
    }
    return r;
}

ElectionResult FailoverManager::manualPromote(
    const std::vector<CandidateInfo>& reachable, int totalVotingMembers,
    std::int64_t nowMs, bool force) {
    ElectionResult r = evaluateElection(reachable, totalVotingMembers, epoch_,
                                        nowMs, config_, force);
    events_.push_back("manual promote at " + std::to_string(nowMs) + " ms: " +
                      r.reason);
    if (r.elected) {
        leaderId_ = r.winnerId;
        epoch_ = r.newEpoch;
        leaderSinceMs_ = nowMs;
        lastLeaderSeenMs_ = nowMs;
        electionPending_ = false;
        ++failoverCount_;
    }
    return r;
}

bool FailoverManager::shouldFailback(
    const std::string& originalPrimaryId,
    const std::vector<CandidateInfo>& reachable,
    std::int64_t originalStableSinceMs, std::int64_t nowMs) const {
    if (!config_.autoFailback || originalPrimaryId == leaderId_) return false;
    if (nowMs - originalStableSinceMs < config_.failbackStableMs) return false;
    for (const auto& c : reachable)
        if (c.id == originalPrimaryId)
            return c.alive && !c.observer &&
                   nowMs - c.lastSeenMs <= config_.heartbeatTimeoutMs &&
                   c.lag == 0; // fully caught up before retaking the show
    return false;
}

} // namespace lumen::netsync
