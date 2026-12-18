#pragma once
// ClusterSimulation: several ConsoleNodes + VirtualBus + failover policy,
// stepped by a virtual clock. This is the backup-console failover
// simulator: kill the primary, partition the rig, heal it, and watch
// election, epoch fencing and convergence — all deterministic, no sockets.
#include "lumen/netsync/bus.hpp"
#include "lumen/netsync/node.hpp"

namespace lumen::netsync {

struct SimConfig {
    std::string sessionId = "lumen-session";
    BusConfig bus;
    FailoverConfig failover;
    ConflictPolicy policy = ConflictPolicy::LastWriterWins;
    std::int64_t tickMs = 50;
    std::int64_t heartbeatIntervalMs = 250;
};

struct SimEvent {
    std::int64_t atMs = 0;
    std::string kind;   // join, write, election, step-down, partition, heal...
    std::string detail;
};

class ClusterSimulation {
public:
    explicit ClusterSimulation(SimConfig config = {})
        : config_(config), bus_(config.bus) {}

    Result addNode(const std::string& id, int priority = 100, bool observer = false);
    // Found the session on `id` (epoch 1 primary). Other nodes joinNode().
    Result startPrimary(const std::string& id);
    Result joinNode(const std::string& id);   // Hello -> Welcome snapshot
    Result write(const std::string& nodeId, const std::string& key,
                 const std::string& value);
    Result erase(const std::string& nodeId, const std::string& key);

    // Failure injection / topology.
    void killNode(const std::string& id);        // crash: no Goodbye
    void gracefulLeave(const std::string& id);   // Goodbye: immediate election
    void reviveNode(const std::string& id);      // rejoin + resync (merge)
    void partition(const std::vector<std::vector<std::string>>& groups);
    void healPartition();                        // rejoin + anti-entropy sync
    void antiEntropy();                          // every live node broadcasts a snapshot
    // Operator takeover. force bypasses lag/quorum gates.
    ElectionResult forcePromote(const std::string& id, bool force = false);

    // Advance virtual time: heartbeats, deliveries, failover evaluation.
    void tick();
    void advance(std::int64_t ms);
    std::int64_t nowMs() const { return nowMs_; }

    ConsoleNode* node(const std::string& id);
    const ConsoleNode* node(const std::string& id) const;
    std::vector<std::string> nodeIds() const;
    std::string leaderId() const;   // live primary with the highest epoch, or ""
    std::uint64_t epoch() const;    // highest epoch any live node knows
    int failoverCount() const { return failoverCount_; }
    // True when every live, joined node holds identical replicated state.
    bool converged() const;
    std::map<std::string, std::string> stateHashes() const;
    const std::vector<SimEvent>& events() const { return events_; }
    const BusStats& busStats() const { return bus_.stats(); }
    std::string report() const; // multi-line diagnostics / AI read hook

private:
    void log(const std::string& kind, const std::string& detail);
    void route(const Message& msg);
    void deliverDue();
    void evaluateFailover();
    std::vector<CandidateInfo> candidatesFor(
        const std::vector<std::string>& component) const;
    int totalVotingMembers() const;

    SimConfig config_;
    VirtualBus bus_;
    std::map<std::string, ConsoleNode> nodes_;
    std::int64_t nowMs_ = 0;
    int failoverCount_ = 0;
    std::vector<SimEvent> events_;
    // Per-component (signature = joined ids) last time a live primary was
    // present; election waits heartbeatTimeoutMs past that moment.
    std::map<std::string, std::int64_t> componentLeaderSeenMs_;
    bool electionArmedImmediate_ = false; // graceful leader leave
    bool sessionFounded_ = false;         // a primary has existed at some point
};

} // namespace lumen::netsync
