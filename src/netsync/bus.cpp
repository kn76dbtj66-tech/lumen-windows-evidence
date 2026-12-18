#include "lumen/netsync/bus.hpp"

#include <algorithm>

namespace lumen::netsync {

void VirtualBus::registerEndpoint(const std::string& id) {
    if (std::find(endpoints_.begin(), endpoints_.end(), id) == endpoints_.end())
        endpoints_.push_back(id);
}
void VirtualBus::unregisterEndpoint(const std::string& id) {
    endpoints_.erase(std::remove(endpoints_.begin(), endpoints_.end(), id),
                     endpoints_.end());
}

void VirtualBus::setPartition(
    const std::vector<std::vector<std::string>>& groups) {
    groupOf_.clear();
    for (std::size_t g = 0; g < groups.size(); ++g)
        for (const std::string& id : groups[g])
            groupOf_[id] = static_cast<int>(g);
    partitioned_ = true;
}
void VirtualBus::heal() {
    groupOf_.clear();
    partitioned_ = false;
}
bool VirtualBus::reachable(const std::string& a, const std::string& b) const {
    if (!partitioned_ || a == b) return true;
    auto ga = groupOf_.find(a), gb = groupOf_.find(b);
    // Unlisted endpoints are singleton groups: reachable only to themselves.
    if (ga == groupOf_.end() || gb == groupOf_.end()) return false;
    return ga->second == gb->second;
}
std::vector<std::vector<std::string>> VirtualBus::components(
    const std::vector<std::string>& ids) const {
    std::vector<std::vector<std::string>> out;
    for (const std::string& id : ids) {
        bool placed = false;
        for (auto& comp : out) {
            if (reachable(comp.front(), id)) {
                comp.push_back(id);
                placed = true;
                break;
            }
        }
        if (!placed) out.push_back({id});
    }
    return out;
}

int VirtualBus::send(const Message& msg, std::int64_t nowMs) {
    ++stats_.sent;
    std::vector<std::string> recipients;
    if (!msg.targetId.empty()) {
        recipients.push_back(msg.targetId);
    } else {
        for (const std::string& id : endpoints_)
            if (id != msg.senderId) recipients.push_back(id);
    }
    int queued = 0;
    for (const std::string& to : recipients) {
        if (!reachable(msg.senderId, to)) {
            ++stats_.droppedPartition;
            continue;
        }
        if (rng_.chancePermille(config_.dropPermille)) {
            ++stats_.droppedRandom;
            continue;
        }
        if (queue_.size() >= config_.maxQueue) {
            ++stats_.droppedQueueFull;
            continue;
        }
        Delivery d;
        d.message = msg;
        d.from = msg.senderId;
        d.to = to;
        d.deliverAtMs = nowMs + config_.latencyMs;
        d.order = nextOrder_++;
        queue_.push_back(d);
        ++stats_.queued;
        ++queued;
        if (rng_.chancePermille(config_.duplicatePermille) &&
            queue_.size() < config_.maxQueue) {
            Delivery dup = d;
            dup.deliverAtMs += 1;
            dup.order = nextOrder_++;
            queue_.push_back(dup);
            ++stats_.queued;
            ++stats_.duplicated;
            ++queued;
        }
    }
    return queued;
}

std::vector<Delivery> VirtualBus::poll(std::int64_t nowMs) {
    std::vector<Delivery> due, keep;
    for (auto& d : queue_)
        (d.deliverAtMs <= nowMs ? due : keep).push_back(std::move(d));
    queue_ = std::move(keep);
    std::sort(due.begin(), due.end(), [](const Delivery& a, const Delivery& b) {
        if (a.deliverAtMs != b.deliverAtMs) return a.deliverAtMs < b.deliverAtMs;
        return a.order < b.order;
    });
    stats_.delivered += due.size();
    return due;
}

} // namespace lumen::netsync
