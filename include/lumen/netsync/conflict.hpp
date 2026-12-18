#pragma once
// Replicated-value versioning and deterministic conflict resolution.
//
// Every show-state entry (cue list, fader level, patch row, ...) is a
// VersionedValue carrying a vector clock. If one version's clock dominates
// the other's it is simply newer — no conflict. Only *concurrent* versions
// (neither dominates: edited on two consoles while partitioned, or truly
// simultaneously) are conflicts, resolved by policy. All policies except
// Manual are symmetric: resolve(a,b) and resolve(b,a) pick the same winner,
// which is what lets partitioned consoles converge after a heal without a
// coordinator.
#include "lumen/netsync/common.hpp"

#include <cstdint>
#include <map>
#include <string>

namespace lumen::netsync {

enum class ClockRelation { Equal, Before, After, Concurrent };

struct VectorClock {
    std::map<std::string, std::uint64_t> entries; // node id -> writes seen
    void tick(const std::string& nodeId);
    std::uint64_t get(const std::string& nodeId) const;
    void merge(const VectorClock& other); // element-wise max
    ClockRelation compare(const VectorClock& other) const;
    bool operator==(const VectorClock& o) const { return entries == o.entries; }
    std::string serialize() const;                 // "nodeA:3,nodeB:1" (escaped ids)
    static bool parse(const std::string& text, VectorClock& out);
};

struct VersionedValue {
    std::string value;              // opaque show-state payload (may be empty)
    std::uint64_t lamport = 0;      // writer's Lamport clock at write time
    std::string writer;             // node id of the writer
    std::uint64_t epoch = 0;        // leader epoch the write was made under
    bool tombstone = false;         // deleted; kept so deletes propagate
    VectorClock clock;
    bool sameContent(const VersionedValue& o) const {
        return value == o.value && tombstone == o.tombstone;
    }
};

enum class ConflictPolicy {
    LastWriterWins, // higher (lamport, writer, value) wins — default
    PrimaryWins,    // the session primary's version wins; else LWW fallback
    HighestNumeric, // numeric payloads (fader/level): higher number wins
    Manual,         // keep local, queue for the operator (never auto-merge)
};
std::string toString(ConflictPolicy p);

struct Conflict {
    std::string key;
    VersionedValue local;
    VersionedValue remote;
    std::string winnerWriter; // empty while awaiting manual resolution
    std::string reason;
    bool needsManual = false;
    std::int64_t detectedMs = 0;
};

struct Resolution {
    bool takeRemote = false;   // store `merged` instead of the local version
    bool conflict = false;     // versions were concurrent & different
    bool needsManual = false;  // policy Manual: operator must decide
    std::string reason;
    VersionedValue merged;     // winner's content, clock = merge(both clocks)
};

// Resolve local vs remote for `key`. `primaryId` is only used by PrimaryWins.
Resolution resolveConflict(const std::string& key, const VersionedValue& local,
                           const VersionedValue& remote, ConflictPolicy policy,
                           const std::string& primaryId, std::int64_t nowMs);

} // namespace lumen::netsync
