#include "lumen/netsync/document.hpp"

#include <algorithm>

namespace lumen::netsync {

std::string toString(ApplyOutcome o) {
    switch (o) {
    case ApplyOutcome::Applied: return "applied";
    case ApplyOutcome::KeptLocal: return "kept-local";
    case ApplyOutcome::Duplicate: return "duplicate";
    case ApplyOutcome::QueuedManual: return "queued-manual";
    }
    return "unknown";
}

void ReplicatedDocument::setLocal(const std::string& key, VersionedValue v) {
    entries_[key] = std::move(v);
}

ApplyOutcome ReplicatedDocument::applyRemote(const std::string& key,
                                             const VersionedValue& remote,
                                             ConflictPolicy policy,
                                             const std::string& primaryId,
                                             std::int64_t nowMs) {
    auto it = entries_.find(key);
    if (it == entries_.end()) {
        entries_[key] = remote;
        return ApplyOutcome::Applied;
    }
    const VersionedValue local = it->second;
    if (local.clock == remote.clock && local.sameContent(remote) &&
        local.writer == remote.writer && local.lamport == remote.lamport)
        return ApplyOutcome::Duplicate;

    const Resolution r = resolveConflict(key, local, remote, policy, primaryId, nowMs);
    if (r.needsManual) {
        // Park it (replace any older queued conflict for the same key).
        manualQueue_.erase(
            std::remove_if(manualQueue_.begin(), manualQueue_.end(),
                           [&](const Conflict& c) { return c.key == key; }),
            manualQueue_.end());
        Conflict c;
        c.key = key;
        c.local = local;
        c.remote = remote;
        c.reason = r.reason;
        c.needsManual = true;
        c.detectedMs = nowMs;
        manualQueue_.push_back(c);
        conflictLog_.push_back(c);
        return ApplyOutcome::QueuedManual;
    }
    if (r.conflict) {
        Conflict c;
        c.key = key;
        c.local = local;
        c.remote = remote;
        c.winnerWriter = r.merged.writer;
        c.reason = r.reason;
        c.detectedMs = nowMs;
        conflictLog_.push_back(c);
    }
    if (r.takeRemote || !(r.merged.clock == local.clock)) {
        // Store merged even when local content won: the merged vector clock
        // is what stops the same conflict re-firing on every anti-entropy.
        const bool changed = r.takeRemote || r.conflict;
        entries_[key] = r.merged;
        return changed ? ApplyOutcome::Applied : ApplyOutcome::KeptLocal;
    }
    return ApplyOutcome::KeptLocal;
}

MergeReport ReplicatedDocument::mergeFrom(const ReplicatedDocument& other,
                                          ConflictPolicy policy,
                                          const std::string& primaryId,
                                          std::int64_t nowMs) {
    MergeReport rep;
    const std::size_t conflictsBefore = conflictLog_.size();
    for (const auto& [key, v] : other.entries_) {
        switch (applyRemote(key, v, policy, primaryId, nowMs)) {
        case ApplyOutcome::Applied: ++rep.applied; break;
        case ApplyOutcome::KeptLocal: ++rep.kept; break;
        case ApplyOutcome::Duplicate: ++rep.duplicates; break;
        case ApplyOutcome::QueuedManual: ++rep.queuedManual; break;
        }
    }
    rep.conflicts = static_cast<int>(conflictLog_.size() - conflictsBefore);
    return rep;
}

std::optional<std::string> ReplicatedDocument::get(const std::string& key) const {
    auto it = entries_.find(key);
    if (it == entries_.end() || it->second.tombstone) return std::nullopt;
    return it->second.value;
}
const VersionedValue* ReplicatedDocument::entry(const std::string& key) const {
    auto it = entries_.find(key);
    return it == entries_.end() ? nullptr : &it->second;
}
std::size_t ReplicatedDocument::visibleSize() const {
    std::size_t n = 0;
    for (const auto& [k, v] : entries_)
        if (!v.tombstone) ++n;
    return n;
}

std::uint64_t ReplicatedDocument::hash() const {
    std::string acc;
    for (const auto& [key, v] : entries_) { // map: sorted, deterministic
        acc += key;
        acc += '\x01';
        acc += v.tombstone ? "DEL" : v.value;
        acc += '\x01';
        acc += v.writer;
        acc += '\x01';
        acc += std::to_string(v.lamport);
        acc += '\x01';
        acc += v.clock.serialize();
        acc += '\x02';
    }
    return fnv1a64(acc);
}

std::optional<VersionedValue> ReplicatedDocument::resolveManual(
    const std::string& key, bool takeRemote) {
    auto it = std::find_if(manualQueue_.begin(), manualQueue_.end(),
                           [&](const Conflict& c) { return c.key == key; });
    if (it == manualQueue_.end()) return std::nullopt;
    VersionedValue chosen = takeRemote ? it->remote : it->local;
    chosen.clock.merge(it->local.clock);
    chosen.clock.merge(it->remote.clock); // decision dominates both sides
    entries_[key] = chosen;
    manualQueue_.erase(it);
    return chosen;
}

std::string ReplicatedDocument::serialize() const {
    std::string out = "LNSDOC1 " + std::to_string(entries_.size()) + "\n";
    for (const auto& [key, v] : entries_) {
        out += escapeField(key);
        out += '\t';
        out += escapeField(v.value);
        out += '\t';
        out += std::to_string(v.lamport);
        out += '\t';
        out += escapeField(v.writer);
        out += '\t';
        out += std::to_string(v.epoch);
        out += '\t';
        out += v.tombstone ? '1' : '0';
        out += '\t';
        out += v.clock.serialize();
        out += '\n';
    }
    return out;
}

namespace {
std::vector<std::string> split(const std::string& s, char delim) {
    std::vector<std::string> parts;
    std::size_t pos = 0;
    while (true) {
        const std::size_t p = s.find(delim, pos);
        parts.push_back(s.substr(pos, p == std::string::npos ? p : p - pos));
        if (p == std::string::npos) break;
        pos = p + 1;
    }
    return parts;
}
bool parseU64(const std::string& s, std::uint64_t& out) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos)
        return false;
    try {
        out = std::stoull(s);
    } catch (...) {
        return false;
    }
    return true;
}
} // namespace

Result ReplicatedDocument::deserialize(const std::string& text,
                                       ReplicatedDocument& out) {
    out = ReplicatedDocument{};
    const auto lines = split(text, '\n');
    if (lines.empty() || lines[0].rfind("LNSDOC1 ", 0) != 0)
        return Result::fail("bad snapshot header");
    std::uint64_t declared = 0;
    if (!parseU64(lines[0].substr(8), declared))
        return Result::fail("bad snapshot entry count");
    std::uint64_t seen = 0;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        if (lines[i].empty()) continue;
        const auto f = split(lines[i], '\t');
        if (f.size() != 7) return Result::fail("bad snapshot line " + std::to_string(i));
        VersionedValue v;
        std::string key;
        if (!unescapeField(f[0], key) || key.empty() ||
            !unescapeField(f[1], v.value) || !parseU64(f[2], v.lamport) ||
            !unescapeField(f[3], v.writer) || !parseU64(f[4], v.epoch) ||
            (f[5] != "0" && f[5] != "1") || !VectorClock::parse(f[6], v.clock))
            return Result::fail("bad snapshot fields on line " + std::to_string(i));
        v.tombstone = f[5] == "1";
        if (!out.entries_.emplace(key, v).second)
            return Result::fail("duplicate key in snapshot: " + key);
        ++seen;
    }
    if (seen != declared)
        return Result::fail("snapshot truncated: declared " +
                            std::to_string(declared) + " got " +
                            std::to_string(seen));
    return Result::success();
}

} // namespace lumen::netsync
