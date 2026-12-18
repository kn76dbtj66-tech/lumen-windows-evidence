#pragma once
// VirtualBus: the in-memory transport simulation. NO SOCKETS — messages are
// queued in a vector and delivered when the simulation clock reaches them.
// Latency, loss, duplication and network partitions are modelled with a
// seeded RNG so failure scenarios replay deterministically.
#include "lumen/netsync/protocol.hpp"

#include <vector>

namespace lumen::netsync {

struct BusConfig {
    std::int64_t latencyMs = 1;
    int dropPermille = 0;      // 0..1000 random loss
    int duplicatePermille = 0; // 0..1000 chance of an extra copy (+1 ms)
    std::uint64_t seed = 1;
    std::size_t maxQueue = 100000;
};

struct Delivery {
    Message message;
    std::string from;
    std::string to;
    std::int64_t deliverAtMs = 0;
    std::uint64_t order = 0; // insertion order: stable delivery ordering
};

struct BusStats {
    std::uint64_t sent = 0;              // send() calls (pre fan-out)
    std::uint64_t queued = 0;            // per-recipient copies queued
    std::uint64_t delivered = 0;
    std::uint64_t droppedRandom = 0;
    std::uint64_t droppedPartition = 0;
    std::uint64_t droppedQueueFull = 0;
    std::uint64_t duplicated = 0;
};

class VirtualBus {
public:
    explicit VirtualBus(BusConfig config = {}) : config_(config), rng_{config.seed} {}

    void setConfig(const BusConfig& c) { config_ = c; rng_.state = c.seed; }
    const BusConfig& config() const { return config_; }

    void registerEndpoint(const std::string& id);
    void unregisterEndpoint(const std::string& id);
    std::vector<std::string> endpoints() const { return endpoints_; }

    // Partition the session into isolated groups (split-brain simulation).
    // Endpoints not listed form their own singleton groups. heal() rejoins.
    void setPartition(const std::vector<std::vector<std::string>>& groups);
    void heal();
    bool partitioned() const { return partitioned_; }
    bool reachable(const std::string& a, const std::string& b) const;
    // Connected components among `ids` under the current partition.
    std::vector<std::vector<std::string>> components(
        const std::vector<std::string>& ids) const;

    // Queue a message (broadcast expands to every other endpoint).
    // Returns the number of copies queued. Drops are counted, not errors:
    // loss is a normal condition the protocol must survive.
    int send(const Message& msg, std::int64_t nowMs);
    // All deliveries due at `nowMs`, in (deliverAt, insertion) order.
    std::vector<Delivery> poll(std::int64_t nowMs);
    std::size_t pending() const { return queue_.size(); }
    const BusStats& stats() const { return stats_; }

private:
    BusConfig config_;
    DeterministicRng rng_;
    std::vector<std::string> endpoints_;
    std::vector<Delivery> queue_;
    std::map<std::string, int> groupOf_;
    bool partitioned_ = false;
    std::uint64_t nextOrder_ = 0;
    BusStats stats_;
};

} // namespace lumen::netsync
