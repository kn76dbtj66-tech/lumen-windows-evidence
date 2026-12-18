#include "lumen/netsync/node.hpp"

#include <algorithm>

namespace lumen::netsync {

std::string toString(NodeState s) {
    switch (s) {
    case NodeState::Offline: return "offline";
    case NodeState::Joining: return "joining";
    case NodeState::Syncing: return "syncing";
    case NodeState::Active: return "active";
    case NodeState::Degraded: return "degraded";
    case NodeState::Isolated: return "isolated";
    }
    return "unknown";
}

namespace {
std::uint64_t parseU64(const std::string& s, std::uint64_t fallback = 0) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos)
        return fallback;
    try {
        return std::stoull(s);
    } catch (...) {
        return fallback;
    }
}
int parseInt(const std::string& s, int fallback = 0) {
    try {
        return std::stoi(s);
    } catch (...) {
        return fallback;
    }
}
NodeRole roleFromString(const std::string& s) {
    if (s == "primary") return NodeRole::Primary;
    if (s == "observer") return NodeRole::Observer;
    return NodeRole::Backup;
}
} // namespace

Message ConsoleNode::baseMessage(MessageType type, std::int64_t nowMs) {
    Message m;
    m.type = type;
    m.sessionId = config_.sessionId;
    m.senderId = config_.id;
    m.epoch = epoch_;
    m.seq = nextSeq_++;
    m.timestampMs = nowMs;
    return m;
}

void ConsoleNode::startAsPrimary(std::int64_t nowMs) {
    role_ = NodeRole::Primary;
    state_ = NodeState::Active;
    if (epoch_ == 0) epoch_ = 1;
    leaderId_ = config_.id;
    lastLeaderSeenMs_ = nowMs;
}

Message ConsoleNode::beginJoin(std::int64_t nowMs) {
    state_ = NodeState::Joining;
    role_ = config_.observer ? NodeRole::Observer : NodeRole::Backup;
    Message m = baseMessage(MessageType::Hello, nowMs);
    m.fields["priority"] = std::to_string(config_.priority);
    m.fields["observer"] = config_.observer ? "1" : "0";
    m.fields["docHash"] = document_.hashHex();
    return m;
}

Message ConsoleNode::makeGoodbye(std::int64_t nowMs) {
    Message m = baseMessage(MessageType::Goodbye, nowMs);
    m.fields["leader"] = leaderId_;
    state_ = NodeState::Offline;
    role_ = config_.observer ? NodeRole::Observer : NodeRole::Backup;
    return m;
}

void ConsoleNode::setOffline() { state_ = NodeState::Offline; }

void ConsoleNode::setIsolated(bool isolated) {
    if (isolated && state_ == NodeState::Active) {
        state_ = NodeState::Isolated;
        if (role_ == NodeRole::Primary) { // quorum lost: step down
            role_ = NodeRole::Backup;
            leaderId_.clear();
        }
    } else if (!isolated && state_ == NodeState::Isolated) {
        state_ = NodeState::Active;
    }
}

Result ConsoleNode::writeInternal(const std::string& key,
                                  const std::string& value, bool tombstone,
                                  std::int64_t nowMs, Message& out) {
    if (config_.observer) return Result::fail("observer console is read-only");
    if (state_ != NodeState::Active)
        return Result::fail("console not active (state " + toString(state_) + ")");
    if (key.empty()) return Result::fail("empty key");
    ++lamport_;
    clock_.tick(config_.id);
    VersionedValue v;
    v.value = value;
    v.lamport = lamport_;
    v.writer = config_.id;
    v.epoch = epoch_;
    v.tombstone = tombstone;
    v.clock = clock_;
    document_.setLocal(key, v);
    ++appliedSeq_;
    ++stats_.writes;
    out = makeDelta(config_.sessionId, config_.id, epoch_, nextSeq_++, nowMs, key, v);
    return Result::success();
}
Result ConsoleNode::localWrite(const std::string& key, const std::string& value,
                               std::int64_t nowMs, Message& out) {
    return writeInternal(key, value, false, nowMs, out);
}
Result ConsoleNode::localDelete(const std::string& key, std::int64_t nowMs,
                                Message& out) {
    return writeInternal(key, "", true, nowMs, out);
}

Result ConsoleNode::resolveManualConflict(const std::string& key, bool takeRemote,
                                          std::int64_t nowMs, Message& out) {
    if (config_.observer) return Result::fail("observer console is read-only");
    if (state_ != NodeState::Active)
        return Result::fail("console not active (state " + toString(state_) + ")");
    auto chosen = document_.resolveManual(key, takeRemote);
    if (!chosen) return Result::fail("no queued manual conflict for " + key);
    clock_.merge(chosen->clock);
    // Re-author the decision locally so it dominates both conflicting
    // versions and propagates as an ordinary delta.
    return writeInternal(key, chosen->value, chosen->tombstone, nowMs, out);
}

bool ConsoleNode::heartbeatDue(std::int64_t nowMs) const {
    return state_ != NodeState::Offline &&
           (lastHeartbeatSentMs_ < 0 ||
            nowMs - lastHeartbeatSentMs_ >= config_.heartbeatIntervalMs);
}
Message ConsoleNode::makeHeartbeat(std::int64_t nowMs) {
    lastHeartbeatSentMs_ = nowMs;
    Message m = baseMessage(MessageType::Heartbeat, nowMs);
    m.fields["role"] = toString(role_);
    m.fields["leader"] = leaderId_;
    m.fields["priority"] = std::to_string(config_.priority);
    m.fields["appliedSeq"] = std::to_string(appliedSeq_);
    m.fields["docHash"] = document_.hashHex();
    m.fields["observer"] = config_.observer ? "1" : "0";
    return m;
}
Message ConsoleNode::makeSnapshot(const std::string& targetId, std::int64_t nowMs) {
    Message m = baseMessage(MessageType::Snapshot, nowMs);
    m.targetId = targetId;
    m.fields["leader"] = leaderId_;
    m.fields["docHash"] = document_.hashHex();
    m.payload = document_.serialize();
    return m;
}
Message ConsoleNode::makeSyncRequest(const std::string& targetId,
                                     std::int64_t nowMs) {
    Message m = baseMessage(MessageType::SyncRequest, nowMs);
    m.targetId = targetId;
    m.fields["docHash"] = document_.hashHex();
    return m;
}

Message ConsoleNode::promote(std::uint64_t newEpoch, std::int64_t nowMs) {
    epoch_ = std::max(epoch_, newEpoch);
    role_ = NodeRole::Primary;
    state_ = NodeState::Active;
    leaderId_ = config_.id;
    lastLeaderSeenMs_ = nowMs;
    Message m = baseMessage(MessageType::LeaderAnnounce, nowMs);
    m.fields["leader"] = config_.id;
    m.fields["role"] = "primary";
    m.fields["priority"] = std::to_string(config_.priority);
    m.fields["appliedSeq"] = std::to_string(appliedSeq_);
    m.fields["docHash"] = document_.hashHex();
    return m;
}

void ConsoleNode::demote(const std::string& newLeaderId, std::uint64_t newEpoch) {
    epoch_ = std::max(epoch_, newEpoch);
    role_ = config_.observer ? NodeRole::Observer : NodeRole::Backup;
    leaderId_ = newLeaderId;
    if (state_ == NodeState::Degraded) state_ = NodeState::Active;
}

void ConsoleNode::noteMember(const Message& msg, std::int64_t nowMs) {
    MemberInfo& info = members_[msg.senderId];
    info.id = msg.senderId;
    info.lastSeenMs = nowMs;
    if (msg.fields.count("role")) info.role = roleFromString(msg.field("role"));
    if (msg.fields.count("priority"))
        info.priority = parseInt(msg.field("priority"), info.priority);
    if (msg.fields.count("appliedSeq"))
        info.appliedSeq = parseU64(msg.field("appliedSeq"), info.appliedSeq);
    if (msg.fields.count("docHash")) info.docHash = msg.field("docHash");
    if (msg.fields.count("observer")) info.observer = msg.field("observer") == "1";
}

void ConsoleNode::adoptEpochAndLeader(const Message& msg, std::int64_t nowMs) {
    const std::string claimedLeader = msg.field("leader");
    const bool senderIsLeader =
        claimedLeader == msg.senderId ||
        msg.type == MessageType::LeaderAnnounce;
    if (msg.epoch > epoch_) {
        epoch_ = msg.epoch;
        if (senderIsLeader && msg.senderId != config_.id) {
            leaderId_ = msg.senderId;
            if (role_ == NodeRole::Primary)
                role_ = config_.observer ? NodeRole::Observer : NodeRole::Backup;
            if (state_ == NodeState::Degraded) state_ = NodeState::Active;
        }
    } else if (msg.epoch == epoch_ && senderIsLeader &&
               role_ != NodeRole::Primary) {
        leaderId_ = msg.senderId;
        if (state_ == NodeState::Degraded) state_ = NodeState::Active;
    }
    if (!leaderId_.empty() && msg.senderId == leaderId_)
        lastLeaderSeenMs_ = nowMs;
}

std::vector<Message> ConsoleNode::receive(const Message& msg, std::int64_t nowMs) {
    std::vector<Message> replies;
    if (state_ == NodeState::Offline || msg.senderId == config_.id) return replies;
    if (msg.sessionId != config_.sessionId) {
        ++stats_.rejected;
        return replies;
    }
    if (!msg.targetId.empty() && msg.targetId != config_.id) return replies;
    noteMember(msg, nowMs);

    auto nack = [&](const std::string& reason) {
        Message n = baseMessage(MessageType::Nack, nowMs);
        n.targetId = msg.senderId;
        n.fields["reason"] = reason;
        n.fields["leader"] = leaderId_;
        replies.push_back(n);
    };

    switch (msg.type) {
    case MessageType::Hello: {
        if (isPrimary()) {
            Message w = baseMessage(MessageType::Welcome, nowMs);
            w.targetId = msg.senderId;
            w.fields["leader"] = config_.id;
            w.fields["role"] = "primary";
            w.fields["docHash"] = document_.hashHex();
            w.payload = document_.serialize();
            replies.push_back(w);
        }
        break;
    }
    case MessageType::Welcome: {
        if (msg.epoch < epoch_) { // stale leader trying to welcome us: fenced
            ++stats_.fenced;
            break;
        }
        ReplicatedDocument incoming;
        if (!ReplicatedDocument::deserialize(msg.payload, incoming)) {
            ++stats_.rejected;
            break;
        }
        adoptEpochAndLeader(msg, nowMs);
        // Merge, never overwrite: a revived console's divergent writes must
        // survive to be conflict-resolved, not be silently discarded.
        const std::size_t conflictsBefore = document_.conflictLog().size();
        document_.mergeFrom(incoming, config_.policy, leaderId_, nowMs);
        stats_.conflicts += document_.conflictLog().size() - conflictsBefore;
        for (const auto& [k, v] : document_.entries()) {
            clock_.merge(v.clock);
            lamport_ = std::max(lamport_, v.lamport);
        }
        std::uint64_t clockSum = 0;
        for (const auto& [id, n] : clock_.entries) clockSum += n;
        appliedSeq_ = std::max(appliedSeq_, clockSum);
        ++stats_.snapshotsMerged;
        role_ = config_.observer ? NodeRole::Observer : NodeRole::Backup;
        leaderId_ = msg.senderId;
        state_ = NodeState::Active;
        lastLeaderSeenMs_ = nowMs;
        // Push back anything the leader lacks (divergent pre-crash writes).
        if (document_.hashHex() != msg.field("docHash"))
            replies.push_back(makeSnapshot(msg.senderId, nowMs));
        break;
    }
    case MessageType::Heartbeat: {
        const bool senderClaimsLeader = msg.field("leader") == msg.senderId;
        if (senderClaimsLeader && msg.epoch < epoch_) {
            ++stats_.fenced; // old primary, fenced by epoch; no reply storm
            break;
        }
        if (senderClaimsLeader && msg.epoch == epoch_ &&
            role_ == NodeRole::Primary && state_ == NodeState::Active) {
            // Two primaries, same epoch (split-brain heal): deterministic
            // duel — higher priority wins, tie broken by lower id.
            const int theirPriority = parseInt(msg.field("priority"), 100);
            const bool iWin = config_.priority > theirPriority ||
                              (config_.priority == theirPriority &&
                               config_.id < msg.senderId);
            if (iWin) {
                Message a = baseMessage(MessageType::LeaderAnnounce, nowMs);
                a.targetId = msg.senderId;
                a.fields["leader"] = config_.id;
                a.fields["docHash"] = document_.hashHex();
                replies.push_back(a);
            } else {
                demote(msg.senderId, epoch_);
                lastLeaderSeenMs_ = nowMs;
            }
            break;
        }
        adoptEpochAndLeader(msg, nowMs);
        break;
    }
    case MessageType::Delta: {
        // Data is never epoch-fenced: vector clocks decide what is newer,
        // so writes made under an old leader still merge after a heal.
        std::string key;
        VersionedValue v;
        if (!parseDelta(msg, key, v)) {
            ++stats_.rejected;
            nack("malformed delta");
            break;
        }
        const auto dedupKey = std::make_pair(msg.senderId, msg.seq);
        if (seenDeltas_.count(dedupKey)) {
            ++stats_.deltasDuplicate;
        } else {
            seenDeltas_.insert(dedupKey);
            const std::size_t conflictsBefore = document_.conflictLog().size();
            const ApplyOutcome outcome =
                document_.applyRemote(key, v, config_.policy, leaderId_, nowMs);
            stats_.conflicts += document_.conflictLog().size() - conflictsBefore;
            if (outcome == ApplyOutcome::Applied) {
                ++stats_.deltasApplied;
                ++appliedSeq_;
            } else if (outcome == ApplyOutcome::Duplicate) {
                ++stats_.deltasDuplicate;
            }
            lamport_ = std::max(lamport_, v.lamport);
            clock_.merge(v.clock);
        }
        Message ack = baseMessage(MessageType::Ack, nowMs);
        ack.targetId = msg.senderId;
        ack.fields["ackSeq"] = std::to_string(msg.seq);
        ++stats_.acksSent;
        replies.push_back(ack);
        break;
    }
    case MessageType::Snapshot: {
        ReplicatedDocument incoming;
        if (!ReplicatedDocument::deserialize(msg.payload, incoming)) {
            ++stats_.rejected;
            nack("malformed snapshot");
            break;
        }
        adoptEpochAndLeader(msg, nowMs);
        const std::size_t conflictsBefore = document_.conflictLog().size();
        document_.mergeFrom(incoming, config_.policy, leaderId_, nowMs);
        stats_.conflicts += document_.conflictLog().size() - conflictsBefore;
        for (const auto& [k, v] : document_.entries()) {
            clock_.merge(v.clock);
            lamport_ = std::max(lamport_, v.lamport);
        }
        std::uint64_t clockSum = 0;
        for (const auto& [id, n] : clock_.entries) clockSum += n;
        appliedSeq_ = std::max(appliedSeq_, clockSum);
        ++stats_.snapshotsMerged;
        break;
    }
    case MessageType::SyncRequest: {
        if (state_ == NodeState::Active)
            replies.push_back(makeSnapshot(msg.senderId, nowMs));
        break;
    }
    case MessageType::LeaderAnnounce: {
        if (msg.epoch < epoch_) {
            ++stats_.fenced;
            nack("stale epoch " + std::to_string(msg.epoch) + " < " +
                 std::to_string(epoch_));
            break;
        }
        const bool wasJoining = state_ == NodeState::Joining;
        adoptEpochAndLeader(msg, nowMs);
        leaderId_ = msg.senderId;
        if (role_ == NodeRole::Primary && msg.senderId != config_.id)
            role_ = config_.observer ? NodeRole::Observer : NodeRole::Backup;
        lastLeaderSeenMs_ = nowMs;
        if (wasJoining) {
            replies.push_back(beginJoin(nowMs)); // retry join with new leader
        } else if (state_ == NodeState::Active &&
                   !msg.field("docHash").empty() &&
                   msg.field("docHash") != document_.hashHex()) {
            // Divergent state: exchange both ways so neither side's writes
            // are lost; conflict policy decides per key.
            replies.push_back(makeSyncRequest(msg.senderId, nowMs));
            replies.push_back(makeSnapshot(msg.senderId, nowMs));
        }
        break;
    }
    case MessageType::ElectionClaim: {
        if (isPrimary()) { // assert leadership; claimant stands down
            Message a = baseMessage(MessageType::LeaderAnnounce, nowMs);
            a.targetId = msg.senderId;
            a.fields["leader"] = config_.id;
            a.fields["docHash"] = document_.hashHex();
            replies.push_back(a);
        }
        break;
    }
    case MessageType::Goodbye: {
        members_.erase(msg.senderId);
        if (msg.senderId == leaderId_ && state_ == NodeState::Active)
            state_ = NodeState::Degraded; // election imminent
        break;
    }
    case MessageType::Nack: {
        if (msg.epoch > epoch_) { // we are the stale one: adopt and demote
            epoch_ = msg.epoch;
            const std::string leader = msg.field("leader");
            if (!leader.empty() && leader != config_.id) {
                leaderId_ = leader;
                if (role_ == NodeRole::Primary)
                    role_ = config_.observer ? NodeRole::Observer : NodeRole::Backup;
            }
        }
        break;
    }
    case MessageType::Ack:
    case MessageType::ConflictNotice:
        break; // membership already noted
    }
    return replies;
}

bool ConsoleNode::memberStale(const std::string& memberId, std::int64_t nowMs,
                              std::int64_t timeoutMs) const {
    auto it = members_.find(memberId);
    if (it == members_.end()) return true;
    return nowMs - it->second.lastSeenMs > timeoutMs;
}

std::string ConsoleNode::statusLine() const {
    return config_.id + " role=" + toString(role_) +
           " state=" + toString(state_) + " epoch=" + std::to_string(epoch_) +
           " leader=" + (leaderId_.empty() ? "-" : leaderId_) +
           " keys=" + std::to_string(document_.visibleSize()) +
           " hash=" + document_.hashHex() +
           " applied=" + std::to_string(appliedSeq_) +
           " conflicts=" + std::to_string(stats_.conflicts) +
           " manualQueue=" + std::to_string(document_.manualQueue().size());
}

} // namespace lumen::netsync
