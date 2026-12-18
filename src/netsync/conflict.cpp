#include "lumen/netsync/conflict.hpp"

#include <algorithm>
#include <cstdlib>

namespace lumen::netsync {

void VectorClock::tick(const std::string& nodeId) { ++entries[nodeId]; }
std::uint64_t VectorClock::get(const std::string& nodeId) const {
    auto it = entries.find(nodeId);
    return it == entries.end() ? 0 : it->second;
}
void VectorClock::merge(const VectorClock& other) {
    for (const auto& [id, n] : other.entries)
        entries[id] = std::max(entries[id], n);
}
ClockRelation VectorClock::compare(const VectorClock& other) const {
    bool less = false, greater = false;
    for (const auto& [id, n] : entries) {
        const std::uint64_t o = other.get(id);
        if (n < o) less = true;
        if (n > o) greater = true;
    }
    for (const auto& [id, n] : other.entries)
        if (get(id) < n) less = true;
    if (less && greater) return ClockRelation::Concurrent;
    if (less) return ClockRelation::Before;
    if (greater) return ClockRelation::After;
    return ClockRelation::Equal;
}
std::string VectorClock::serialize() const {
    std::string out;
    bool first = true;
    for (const auto& [id, n] : entries) {
        if (!first) out += ',';
        first = false;
        out += escapeField(id);
        out += ':';
        out += std::to_string(n);
    }
    return out;
}
bool VectorClock::parse(const std::string& text, VectorClock& out) {
    out.entries.clear();
    if (text.empty()) return true;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t comma = text.find(',', pos);
        const std::string part = text.substr(
            pos, comma == std::string::npos ? std::string::npos : comma - pos);
        const std::size_t colon = part.rfind(':');
        if (colon == std::string::npos || colon == 0) return false;
        std::string id;
        if (!unescapeField(part.substr(0, colon), id) || id.empty()) return false;
        const std::string num = part.substr(colon + 1);
        if (num.empty() || num.find_first_not_of("0123456789") != std::string::npos)
            return false;
        try {
            out.entries[id] = std::stoull(num);
        } catch (...) {
            return false;
        }
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return true;
}

std::string toString(ConflictPolicy p) {
    switch (p) {
    case ConflictPolicy::LastWriterWins: return "last-writer-wins";
    case ConflictPolicy::PrimaryWins: return "primary-wins";
    case ConflictPolicy::HighestNumeric: return "highest-numeric";
    case ConflictPolicy::Manual: return "manual";
    }
    return "unknown";
}

namespace {
// Symmetric LWW ordering: true when `a` beats `b`. Total order, so both
// sides of a partition pick the same winner without communicating.
bool lwwBeats(const VersionedValue& a, const VersionedValue& b) {
    if (a.lamport != b.lamport) return a.lamport > b.lamport;
    if (a.writer != b.writer) return a.writer > b.writer;
    if (a.tombstone != b.tombstone) return a.tombstone; // delete wins ties
    return a.value > b.value;
}
bool parseNumber(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end != s.c_str() && *end == '\0';
}
} // namespace

Resolution resolveConflict(const std::string& key, const VersionedValue& local,
                           const VersionedValue& remote, ConflictPolicy policy,
                           const std::string& primaryId, std::int64_t nowMs) {
    (void)key;
    (void)nowMs;
    Resolution r;
    r.merged = local;
    r.merged.clock.merge(remote.clock);

    const ClockRelation rel = local.clock.compare(remote.clock);
    if (rel == ClockRelation::After) { // local strictly newer: no conflict
        r.reason = "local version dominates (vector clock)";
        return r;
    }
    if (rel == ClockRelation::Before) {
        r.takeRemote = true;
        r.merged = remote;
        r.merged.clock.merge(local.clock);
        r.reason = "remote version dominates (vector clock)";
        return r;
    }
    if (local.sameContent(remote)) { // concurrent but identical: converge
        // Keep the LWW winner's metadata so both sides store the same record.
        if (lwwBeats(remote, local)) {
            r.takeRemote = true;
            r.merged = remote;
            r.merged.clock.merge(local.clock);
        }
        r.reason = "concurrent versions with identical content";
        return r;
    }

    r.conflict = true;
    bool remoteWins = false;
    switch (policy) {
    case ConflictPolicy::Manual:
        r.needsManual = true;
        r.reason = "manual policy: queued for operator";
        return r; // keep local untouched (merged clock NOT adopted)
    case ConflictPolicy::PrimaryWins:
        if (!primaryId.empty() && local.writer == primaryId &&
            remote.writer != primaryId) {
            remoteWins = false;
            r.reason = "primary-wins: local written by primary " + primaryId;
        } else if (!primaryId.empty() && remote.writer == primaryId &&
                   local.writer != primaryId) {
            remoteWins = true;
            r.reason = "primary-wins: remote written by primary " + primaryId;
        } else {
            remoteWins = lwwBeats(remote, local);
            r.reason = "primary-wins fallback to last-writer-wins";
        }
        break;
    case ConflictPolicy::HighestNumeric: {
        double lv = 0, rv = 0;
        if (!local.tombstone && !remote.tombstone && parseNumber(local.value, lv) &&
            parseNumber(remote.value, rv) && lv != rv) {
            remoteWins = rv > lv;
            r.reason = "highest-numeric: " + std::to_string(std::max(lv, rv)) +
                       " wins";
        } else {
            remoteWins = lwwBeats(remote, local);
            r.reason = "highest-numeric fallback to last-writer-wins";
        }
        break;
    }
    case ConflictPolicy::LastWriterWins:
        remoteWins = lwwBeats(remote, local);
        r.reason = "last-writer-wins (lamport " + std::to_string(local.lamport) +
                   " vs " + std::to_string(remote.lamport) + ")";
        break;
    }

    r.takeRemote = remoteWins;
    r.merged = remoteWins ? remote : local;
    r.merged.clock.merge(remoteWins ? local.clock : remote.clock);
    // Epoch of the merged record: the newer fencing epoch, so a healed
    // split-brain write is not later fenced as stale.
    r.merged.epoch = std::max(local.epoch, remote.epoch);
    return r;
}

} // namespace lumen::netsync
