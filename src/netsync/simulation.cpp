#include "lumen/netsync/simulation.hpp"

#include <algorithm>

namespace lumen::netsync {

void ClusterSimulation::log(const std::string& kind, const std::string& detail) {
    events_.push_back({nowMs_, kind, detail});
}
void ClusterSimulation::route(const Message& msg) { bus_.send(msg, nowMs_); }

Result ClusterSimulation::addNode(const std::string& id, int priority,
                                  bool observer) {
    if (!validNodeId(id)) return Result::fail("invalid node id: " + id);
    if (nodes_.count(id)) return Result::fail("duplicate node id: " + id);
    NodeConfig cfg;
    cfg.id = id;
    cfg.sessionId = config_.sessionId;
    cfg.priority = priority;
    cfg.observer = observer;
    cfg.heartbeatIntervalMs = config_.heartbeatIntervalMs;
    cfg.policy = config_.policy;
    nodes_.emplace(id, ConsoleNode(cfg));
    bus_.registerEndpoint(id);
    return Result::success();
}

ConsoleNode* ClusterSimulation::node(const std::string& id) {
    auto it = nodes_.find(id);
    return it == nodes_.end() ? nullptr : &it->second;
}
const ConsoleNode* ClusterSimulation::node(const std::string& id) const {
    auto it = nodes_.find(id);
    return it == nodes_.end() ? nullptr : &it->second;
}
std::vector<std::string> ClusterSimulation::nodeIds() const {
    std::vector<std::string> ids;
    for (const auto& [id, n] : nodes_) ids.push_back(id);
    return ids;
}

Result ClusterSimulation::startPrimary(const std::string& id) {
    ConsoleNode* n = node(id);
    if (!n) return Result::fail("unknown node: " + id);
    if (n->config().observer) return Result::fail("observer cannot be primary");
    n->startAsPrimary(nowMs_);
    sessionFounded_ = true;
    log("session", id + " founded session at epoch " + std::to_string(n->epoch()));
    route(n->makeHeartbeat(nowMs_));
    return Result::success();
}

Result ClusterSimulation::joinNode(const std::string& id) {
    ConsoleNode* n = node(id);
    if (!n) return Result::fail("unknown node: " + id);
    route(n->beginJoin(nowMs_));
    log("join", id + " sent Hello");
    return Result::success();
}

Result ClusterSimulation::write(const std::string& nodeId, const std::string& key,
                                const std::string& value) {
    ConsoleNode* n = node(nodeId);
    if (!n) return Result::fail("unknown node: " + nodeId);
    Message delta;
    Result r = n->localWrite(key, value, nowMs_, delta);
    if (r) route(delta);
    return r;
}
Result ClusterSimulation::erase(const std::string& nodeId, const std::string& key) {
    ConsoleNode* n = node(nodeId);
    if (!n) return Result::fail("unknown node: " + nodeId);
    Message delta;
    Result r = n->localDelete(key, nowMs_, delta);
    if (r) route(delta);
    return r;
}

void ClusterSimulation::killNode(const std::string& id) {
    if (ConsoleNode* n = node(id)) {
        n->setOffline();
        log("kill", id + " crashed (no Goodbye)");
    }
}
void ClusterSimulation::gracefulLeave(const std::string& id) {
    ConsoleNode* n = node(id);
    if (!n) return;
    const bool wasLeader = n->isPrimary();
    route(n->makeGoodbye(nowMs_));
    if (wasLeader) electionArmedImmediate_ = true;
    log("leave", id + " left gracefully" + (wasLeader ? " (was leader)" : ""));
}
void ClusterSimulation::reviveNode(const std::string& id) {
    ConsoleNode* n = node(id);
    if (!n) return;
    route(n->beginJoin(nowMs_));
    log("revive", id + " rejoining (epoch known: " +
                      std::to_string(n->epoch()) + ")");
}

void ClusterSimulation::partition(
    const std::vector<std::vector<std::string>>& groups) {
    bus_.setPartition(groups);
    std::string desc;
    for (const auto& g : groups) {
        if (!desc.empty()) desc += " | ";
        for (std::size_t i = 0; i < g.size(); ++i)
            desc += (i ? "," : "") + g[i];
    }
    log("partition", desc);
}

void ClusterSimulation::healPartition() {
    bus_.heal();
    for (auto& [id, n] : nodes_) n.setIsolated(false);
    log("heal", "partition healed; fencing stale primaries, anti-entropy sync");
    // Deterministic fencing: highest epoch wins; tie -> priority, then id.
    std::vector<ConsoleNode*> primaries;
    for (auto& [id, n] : nodes_)
        if (n.isPrimary()) primaries.push_back(&n);
    if (primaries.size() > 1) {
        std::sort(primaries.begin(), primaries.end(),
                  [](const ConsoleNode* a, const ConsoleNode* b) {
                      if (a->epoch() != b->epoch()) return a->epoch() > b->epoch();
                      if (a->config().priority != b->config().priority)
                          return a->config().priority > b->config().priority;
                      return a->id() < b->id();
                  });
        ConsoleNode* winner = primaries.front();
        const std::uint64_t fenceEpoch =
            primaries[1]->epoch() >= winner->epoch() ? winner->epoch() + 1
                                                     : winner->epoch();
        for (std::size_t i = 1; i < primaries.size(); ++i) {
            log("fence", primaries[i]->id() + " (epoch " +
                             std::to_string(primaries[i]->epoch()) +
                             ") demoted; " + winner->id() + " leads at epoch " +
                             std::to_string(fenceEpoch));
            primaries[i]->demote(winner->id(), fenceEpoch);
        }
        route(winner->promote(fenceEpoch, nowMs_));
    } else if (primaries.size() == 1) {
        route(primaries.front()->promote(primaries.front()->epoch(), nowMs_));
    }
    antiEntropy();
}

void ClusterSimulation::antiEntropy() {
    for (auto& [id, n] : nodes_)
        if (n.state() == NodeState::Active) route(n.makeSnapshot("", nowMs_));
}

int ClusterSimulation::totalVotingMembers() const {
    // Every registered console votes; observers are witnesses (they count
    // toward quorum but can never lead).
    return static_cast<int>(nodes_.size());
}

std::vector<CandidateInfo> ClusterSimulation::candidatesFor(
    const std::vector<std::string>& component) const {
    std::uint64_t freshest = 0;
    for (const std::string& id : component)
        if (const ConsoleNode* n = node(id))
            freshest = std::max(freshest, n->appliedSeq());
    std::vector<CandidateInfo> out;
    for (const std::string& id : component) {
        const ConsoleNode* n = node(id);
        if (!n) continue;
        CandidateInfo c;
        c.id = id;
        c.priority = n->config().priority;
        c.alive = n->state() != NodeState::Offline;
        c.observer = n->config().observer;
        c.lastSeenMs = nowMs_; // component members hear each other's heartbeats
        c.appliedSeq = n->appliedSeq();
        c.lag = freshest > c.appliedSeq ? freshest - c.appliedSeq : 0;
        out.push_back(c);
    }
    return out;
}

ElectionResult ClusterSimulation::forcePromote(const std::string& id, bool force) {
    ElectionResult result;
    ConsoleNode* target = node(id);
    if (!target) {
        result.reason = "unknown node: " + id;
        return result;
    }
    if (target->state() == NodeState::Offline) {
        result.reason = id + " is offline";
        result.rejected.push_back(id + ": not alive");
        return result;
    }
    if (target->config().observer) {
        result.reason = id + " is an observer and cannot lead";
        result.rejected.push_back(id + ": observer cannot lead");
        return result;
    }
    // Reachable component containing the target.
    std::vector<std::string> aliveIds;
    for (const auto& [nid, n] : nodes_)
        if (n.state() != NodeState::Offline) aliveIds.push_back(nid);
    std::vector<std::string> component{id};
    for (const auto& comp : bus_.components(aliveIds))
        if (std::find(comp.begin(), comp.end(), id) != comp.end())
            component = comp;
    const auto candidates = candidatesFor(component);
    std::uint64_t lag = 0;
    int aliveVoters = 0;
    for (const auto& c : candidates) {
        if (c.id == id) lag = c.lag;
        if (c.alive) ++aliveVoters;
    }
    result.quorumMet = aliveVoters * 2 > totalVotingMembers();
    if (!force && lag > config_.failover.maxPromotableLag) {
        result.reason = id + " lag " + std::to_string(lag) +
                        " exceeds promotable max " +
                        std::to_string(config_.failover.maxPromotableLag) +
                        " (force to override)";
        result.rejected.push_back(id + ": lag too high");
        return result;
    }
    if (!force && config_.failover.requireQuorum && !result.quorumMet) {
        result.reason = "quorum not met for manual promotion of " + id +
                        " (force to override)";
        return result;
    }
    std::uint64_t maxEpoch = 0;
    for (const std::string& cid : component)
        if (const ConsoleNode* n = node(cid))
            maxEpoch = std::max(maxEpoch, n->epoch());
    result.elected = true;
    result.winnerId = id;
    result.newEpoch = maxEpoch + 1;
    result.reason = "operator promoted " + id + " at epoch " +
                    std::to_string(result.newEpoch) +
                    (force ? " [forced]" : "");
    route(target->promote(result.newEpoch, nowMs_));
    sessionFounded_ = true;
    ++failoverCount_;
    log("election", result.reason);
    return result;
}

void ClusterSimulation::deliverDue() {
    for (int iter = 0; iter < 32; ++iter) {
        auto due = bus_.poll(nowMs_);
        if (due.empty()) break;
        for (const Delivery& d : due) {
            ConsoleNode* n = node(d.to);
            if (!n) continue;
            for (const Message& reply : n->receive(d.message, nowMs_))
                route(reply);
        }
    }
}

void ClusterSimulation::evaluateFailover() {
    if (!sessionFounded_) return;
    std::vector<std::string> aliveIds;
    for (const auto& [id, n] : nodes_)
        if (n.state() != NodeState::Offline) aliveIds.push_back(id);
    if (aliveIds.empty()) return;

    for (const auto& component : bus_.components(aliveIds)) {
        std::string signature;
        for (const std::string& id : component) signature += id + ",";
        ConsoleNode* primary = nullptr;
        bool hasCandidate = false;
        std::uint64_t maxEpoch = 0;
        for (const std::string& id : component) {
            ConsoleNode* n = node(id);
            maxEpoch = std::max(maxEpoch, n->epoch());
            if (n->isPrimary()) primary = n;
            if (!n->config().observer &&
                (n->state() == NodeState::Active ||
                 n->state() == NodeState::Degraded))
                hasCandidate = true;
        }
        const bool quorumMet =
            static_cast<int>(component.size()) * 2 > totalVotingMembers();

        if (primary) {
            componentLeaderSeenMs_[signature] = nowMs_;
            if (config_.failover.requireQuorum && !quorumMet &&
                totalVotingMembers() > 1) {
                // Minority primary must not keep driving the show.
                for (const std::string& id : component)
                    node(id)->setIsolated(true);
                log("step-down", primary->id() +
                                     " lost quorum (" +
                                     std::to_string(component.size()) + " of " +
                                     std::to_string(totalVotingMembers()) +
                                     "); component isolated read-only");
            } else if (config_.failover.requireQuorum && quorumMet) {
                for (const std::string& id : component)
                    node(id)->setIsolated(false);
            }
            continue;
        }
        if (!hasCandidate) continue;
        if (config_.failover.requireQuorum && !quorumMet) {
            for (const std::string& id : component) node(id)->setIsolated(true);
            continue; // minority component: no election, read-only
        }
        auto seenIt = componentLeaderSeenMs_.find(signature);
        if (seenIt == componentLeaderSeenMs_.end()) {
            componentLeaderSeenMs_[signature] = nowMs_;
            if (!electionArmedImmediate_) continue; // start the timeout now
        } else if (!electionArmedImmediate_ &&
                   nowMs_ - seenIt->second <
                       config_.failover.heartbeatTimeoutMs) {
            continue; // leader may just be slow; wait out the timeout
        }
        ElectionResult r = evaluateElection(candidatesFor(component),
                                            totalVotingMembers(), maxEpoch,
                                            nowMs_, config_.failover);
        componentLeaderSeenMs_[signature] = nowMs_; // retry after another timeout
        if (r.elected) {
            ConsoleNode* winner = node(r.winnerId);
            route(winner->promote(r.newEpoch, nowMs_));
            ++failoverCount_;
            electionArmedImmediate_ = false;
            log("election", r.reason);
        } else {
            log("election-failed", r.reason);
        }
    }
}

void ClusterSimulation::tick() {
    nowMs_ += config_.tickMs;
    for (auto& [id, n] : nodes_)
        if (n.heartbeatDue(nowMs_)) route(n.makeHeartbeat(nowMs_));
    deliverDue();
    evaluateFailover();
}

void ClusterSimulation::advance(std::int64_t ms) {
    const std::int64_t target = nowMs_ + ms;
    while (nowMs_ < target) tick();
}

std::string ClusterSimulation::leaderId() const {
    const ConsoleNode* best = nullptr;
    for (const auto& [id, n] : nodes_) {
        if (!n.isPrimary()) continue;
        if (!best || n.epoch() > best->epoch() ||
            (n.epoch() == best->epoch() &&
             n.config().priority > best->config().priority))
            best = &n;
    }
    return best ? best->id() : "";
}
std::uint64_t ClusterSimulation::epoch() const {
    std::uint64_t e = 0;
    for (const auto& [id, n] : nodes_)
        if (n.state() != NodeState::Offline) e = std::max(e, n.epoch());
    return e;
}
std::map<std::string, std::string> ClusterSimulation::stateHashes() const {
    std::map<std::string, std::string> out;
    for (const auto& [id, n] : nodes_) out[id] = n.document().hashHex();
    return out;
}
bool ClusterSimulation::converged() const {
    std::string reference;
    bool any = false;
    for (const auto& [id, n] : nodes_) {
        if (n.state() == NodeState::Offline || n.state() == NodeState::Joining)
            continue;
        if (!any) {
            reference = n.document().hashHex();
            any = true;
        } else if (n.document().hashHex() != reference) {
            return false;
        }
    }
    return any;
}

std::string ClusterSimulation::report() const {
    std::string out = "netsync session '" + config_.sessionId + "' at " +
                      std::to_string(nowMs_) + " ms, leader=" +
                      (leaderId().empty() ? std::string("-") : leaderId()) +
                      " epoch=" + std::to_string(epoch()) +
                      " failovers=" + std::to_string(failoverCount_) +
                      " converged=" + (converged() ? "yes" : "no") + "\n";
    for (const auto& [id, n] : nodes_) out += "  " + n.statusLine() + "\n";
    const BusStats& s = bus_.stats();
    out += "  bus sent=" + std::to_string(s.sent) +
           " delivered=" + std::to_string(s.delivered) +
           " droppedRandom=" + std::to_string(s.droppedRandom) +
           " droppedPartition=" + std::to_string(s.droppedPartition) +
           " duplicated=" + std::to_string(s.duplicated) + "\n";
    return out;
}

} // namespace lumen::netsync
