#pragma once
// One console in the session. Owns its replicated document, Lamport/vector
// clocks, membership view and role. Pure message-in/message-out: receive()
// returns reply messages for the caller (simulation/bus) to route, so the
// node itself never touches a transport — real or virtual.
#include "lumen/netsync/document.hpp"
#include "lumen/netsync/failover.hpp"
#include "lumen/netsync/protocol.hpp"

#include <set>

namespace lumen::netsync {

enum class NodeState {
    Offline,  // not running / crashed / left
    Joining,  // Hello sent, awaiting Welcome snapshot
    Syncing,  // snapshot received, catching up (reserved for large shows)
    Active,   // in session, editing allowed (primary or backup)
    Degraded, // in session but leader unreachable (pre-election)
    Isolated, // quorum lost: read-only until the partition heals
};
std::string toString(NodeState s);

struct NodeConfig {
    std::string id;
    std::string sessionId = "lumen-session";
    int priority = 100;             // election priority (higher wins)
    bool observer = false;          // read-only witness / remote view
    std::int64_t heartbeatIntervalMs = 250;
    ConflictPolicy policy = ConflictPolicy::LastWriterWins;
};

struct MemberInfo {
    std::string id;
    NodeRole role = NodeRole::Backup;
    int priority = 100;
    std::int64_t lastSeenMs = 0;
    std::uint64_t appliedSeq = 0;
    std::string docHash;
    bool observer = false;
};

struct NodeStats {
    std::uint64_t writes = 0;
    std::uint64_t deltasApplied = 0;
    std::uint64_t deltasDuplicate = 0;
    std::uint64_t fenced = 0;      // stale-epoch messages rejected
    std::uint64_t rejected = 0;    // wrong session / malformed / read-only
    std::uint64_t conflicts = 0;
    std::uint64_t snapshotsMerged = 0;
    std::uint64_t acksSent = 0;
};

class ConsoleNode {
public:
    explicit ConsoleNode(NodeConfig config) : config_(std::move(config)) {}

    const NodeConfig& config() const { return config_; }
    const std::string& id() const { return config_.id; }
    NodeRole role() const { return role_; }
    NodeState state() const { return state_; }
    bool isPrimary() const { return role_ == NodeRole::Primary && state_ == NodeState::Active; }
    std::uint64_t epoch() const { return epoch_; }
    const std::string& leaderId() const { return leaderId_; }
    std::uint64_t lamport() const { return lamport_; }
    std::uint64_t appliedSeq() const { return appliedSeq_; }
    const ReplicatedDocument& document() const { return document_; }
    const std::map<std::string, MemberInfo>& members() const { return members_; }
    const NodeStats& stats() const { return stats_; }
    std::int64_t lastLeaderSeenMs() const { return lastLeaderSeenMs_; }

    // Lifecycle. startAsPrimary founds a session (epoch 1). beginJoin
    // returns the Hello to broadcast; the leader's Welcome completes it.
    void startAsPrimary(std::int64_t nowMs);
    Message beginJoin(std::int64_t nowMs);
    Message makeGoodbye(std::int64_t nowMs);
    void setOffline();                    // crash / power loss: no Goodbye
    void setIsolated(bool isolated);      // quorum loss step-down / restore

    // Local edit. On success `out` is the Delta to broadcast. Rejected
    // (Result error, no message) for observers, offline/joining/isolated
    // nodes and empty keys. Backups may edit: multi-console programming.
    Result localWrite(const std::string& key, const std::string& value,
                      std::int64_t nowMs, Message& out);
    Result localDelete(const std::string& key, std::int64_t nowMs, Message& out);
    // Operator resolves a Manual-policy conflict; `out` re-broadcasts the
    // decision as a dominating version.
    Result resolveManualConflict(const std::string& key, bool takeRemote,
                                 std::int64_t nowMs, Message& out);

    bool heartbeatDue(std::int64_t nowMs) const;
    Message makeHeartbeat(std::int64_t nowMs);
    Message makeSnapshot(const std::string& targetId, std::int64_t nowMs);
    Message makeSyncRequest(const std::string& targetId, std::int64_t nowMs);

    // Promotion/demotion driven by the failover layer. promote returns the
    // LeaderAnnounce to broadcast (new epoch fences the old leader).
    Message promote(std::uint64_t newEpoch, std::int64_t nowMs);
    void demote(const std::string& newLeaderId, std::uint64_t newEpoch);

    // Process one inbound message; returns replies to route via the bus.
    std::vector<Message> receive(const Message& msg, std::int64_t nowMs);

    bool memberStale(const std::string& memberId, std::int64_t nowMs,
                     std::int64_t timeoutMs) const;
    std::string statusLine() const; // one-line diagnostics / AI read hook

private:
    Message baseMessage(MessageType type, std::int64_t nowMs);
    void noteMember(const Message& msg, std::int64_t nowMs);
    void adoptEpochAndLeader(const Message& msg, std::int64_t nowMs);
    Result writeInternal(const std::string& key, const std::string& value,
                         bool tombstone, std::int64_t nowMs, Message& out);

    NodeConfig config_;
    NodeRole role_ = NodeRole::Backup;
    NodeState state_ = NodeState::Offline;
    std::uint64_t epoch_ = 0;
    std::string leaderId_;
    std::uint64_t lamport_ = 0;
    VectorClock clock_;
    std::uint64_t nextSeq_ = 1;
    std::uint64_t appliedSeq_ = 0;
    std::int64_t lastHeartbeatSentMs_ = -1;
    std::int64_t lastLeaderSeenMs_ = -1;
    ReplicatedDocument document_;
    std::map<std::string, MemberInfo> members_;
    std::set<std::pair<std::string, std::uint64_t>> seenDeltas_; // (sender, seq)
    NodeStats stats_;
};

} // namespace lumen::netsync
