#include "lumen/nethotplug/nethotplug.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>

namespace lumen::nethotplug {
namespace {
bool printable(const std::string& s) {
    return std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return c >= 32 && c < 127;
    });
}
std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}
bool validConfig(const Config& c) {
    auto pos = [](double v) { return std::isfinite(v) && v > 0.0; };
    return pos(c.announceTimeoutSec) && pos(c.staleGraceSec) &&
           pos(c.tombstoneRetentionSec) && pos(c.backoffBaseSec) &&
           pos(c.backoffMaxSec) && c.backoffMaxSec >= c.backoffBaseSec &&
           std::isfinite(c.backoffMultiplier) && c.backoffMultiplier >= 1.0 &&
           c.maxNodes > 0 && c.maxUniversesPerNode > 0 &&
           c.eventRingCapacity > 0;
}
}  // namespace

const char* toString(Error e) noexcept {
    switch (e) {
        case Error::None: return "none";
        case Error::InvalidIp: return "invalid-ip";
        case Error::InvalidMac: return "invalid-mac";
        case Error::InvalidName: return "invalid-name";
        case Error::InvalidUniverse: return "invalid-universe";
        case Error::InvalidFirmware: return "invalid-firmware";
        case Error::InvalidProtocol: return "invalid-protocol";
        case Error::NonFinite: return "non-finite-time";
        case Error::OutOfOrder: return "out-of-order-time";
        case Error::DuplicateIp: return "duplicate-ip";
        case Error::ConflictingIdentity: return "conflicting-identity";
        case Error::UnknownNode: return "unknown-node";
        case Error::MappingConflict: return "mapping-conflict";
        case Error::InvalidConfig: return "invalid-config";
        case Error::CapacityExceeded: return "capacity-exceeded";
        case Error::BackoffActive: return "backoff-active";
    }
    return "unknown";
}
const char* toString(NodeState s) noexcept {
    switch (s) {
        case NodeState::Online: return "online";
        case NodeState::Stale: return "stale";
        case NodeState::Expired: return "expired";
    }
    return "unknown";
}
const char* toString(Protocol p) noexcept {
    return p == Protocol::ArtNet ? "artnet" : "sacn";
}
const char* toString(EventKind k) noexcept {
    switch (k) {
        case EventKind::Discovered: return "discovered";
        case EventKind::Refreshed: return "refreshed";
        case EventKind::Rediscovered: return "rediscovered";
        case EventKind::IdentityUpdated: return "identity-updated";
        case EventKind::WentStale: return "went-stale";
        case EventKind::Expired: return "expired";
        case EventKind::Purged: return "purged";
        case EventKind::DuplicateIp: return "duplicate-ip";
        case EventKind::ConflictingIdentity: return "conflicting-identity";
        case EventKind::UniverseConflict: return "universe-conflict";
        case EventKind::MappingAssigned: return "mapping-assigned";
        case EventKind::MappingPreserved: return "mapping-preserved";
        case EventKind::ProbeDue: return "probe-due";
        case EventKind::BackoffDeferred: return "backoff-deferred";
        case EventKind::ErrorEvent: return "error";
    }
    return "unknown";
}

std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace((unsigned char)s[b])) ++b;
    while (e > b && std::isspace((unsigned char)s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::optional<std::string> normalizeMac(const std::string& mac) {
    std::string hex;
    for (char ch : trim(mac)) {
        if (ch == ':' || ch == '-' || ch == '.') continue;
        if (!std::isxdigit((unsigned char)ch)) return std::nullopt;
        hex += char(std::tolower((unsigned char)ch));
    }
    if (hex.size() != 12) return std::nullopt;
    if (hex == "000000000000" || hex == "ffffffffffff") return std::nullopt;
    std::string out;
    for (int i = 0; i < 6; ++i) {
        if (i) out += ':';
        out += hex.substr(std::size_t(i * 2), 2);
    }
    return out;
}

bool isValidIpv4(const std::string& ip) {
    int parts = 0;
    std::size_t start = 0;
    while (start <= ip.size()) {
        std::size_t dot = ip.find('.', start);
        std::string part = ip.substr(
            start, dot == std::string::npos ? std::string::npos : dot - start);
        if (part.empty() || part.size() > 3) return false;
        if (part.size() > 1 && part[0] == '0') return false;  // no leading 0
        int v = 0;
        for (char ch : part) {
            if (!std::isdigit((unsigned char)ch)) return false;
            v = v * 10 + (ch - '0');
        }
        if (v > 255) return false;
        ++parts;
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    return parts == 4;
}

NodeRegistry::NodeRegistry(Config config) : config_(config) {
    if (!validConfig(config_)) {
        config_ = Config{};
        lastError_ = Error::InvalidConfig;
    }
}

Error NodeRegistry::setConfig(const Config& config) {
    if (!validConfig(config)) return fail(Error::InvalidConfig, now_, "config");
    config_ = config;
    while (events_.size() > config_.eventRingCapacity) {
        events_.pop_front();
        ++counters_.eventsDropped;
    }
    lastError_ = Error::None;
    return Error::None;
}

void NodeRegistry::clear() {
    nodes_.clear();
    events_.clear();
    nextId_ = 1;
    now_ = 0.0;
    haveClock_ = false;
    nextScanAt_ = 0.0;
    scanLevel_ = 0;
    counters_ = Diagnostics{};
    lastError_ = Error::None;
}

void NodeRegistry::log(double at, EventKind kind, std::uint64_t id,
                       std::string detail) {
    events_.push_back(Event{at, kind, id, std::move(detail)});
    while (events_.size() > config_.eventRingCapacity) {
        events_.pop_front();
        ++counters_.eventsDropped;
    }
}

Error NodeRegistry::fail(Error e, double at, const std::string& detail) {
    ++counters_.errors;
    lastError_ = e;
    log(at, EventKind::ErrorEvent, 0, std::string(toString(e)) + " " + detail);
    return e;
}

Error NodeRegistry::checkClock(double nowSec) {
    if (!std::isfinite(nowSec)) return fail(Error::NonFinite, now_, "clock");
    if (haveClock_ && nowSec < now_)
        return fail(Error::OutOfOrder, now_, "clock");
    now_ = nowSec;
    haveClock_ = true;
    return Error::None;
}

Node* NodeRegistry::find(std::uint64_t id) {
    for (auto& n : nodes_)
        if (n.id == id) return &n;
    return nullptr;
}
const Node* NodeRegistry::find(std::uint64_t id) const {
    for (const auto& n : nodes_)
        if (n.id == id) return &n;
    return nullptr;
}

bool NodeRegistry::logicalTaken(int logical, std::uint64_t exceptId) const {
    for (const auto& n : nodes_) {
        if (n.id == exceptId) continue;
        for (const auto& [ann, logi] : n.mapping)
            if (logi == logical) return true;
    }
    return false;
}

void NodeRegistry::refreshUniverseConflicts() {
    for (auto& n : nodes_) {
        bool conflict = false;
        if (n.state != NodeState::Expired) {
            for (const auto& o : nodes_) {
                if (o.id == n.id || o.state == NodeState::Expired) continue;
                for (int u : n.announcedUniverses)
                    if (std::find(o.announcedUniverses.begin(),
                                  o.announcedUniverses.end(), u) !=
                        o.announcedUniverses.end())
                        conflict = true;
            }
        }
        n.universeConflict = conflict;
    }
}

void NodeRegistry::autoMap(Node& n, double at, RegistryDiff& diff) {
    bool wasConflict = n.universeConflict;
    bool conflictNow = false;
    for (int u : n.announcedUniverses) {
        if (n.mapping.count(u)) continue;
        bool ownTaken = false;
        for (const auto& [ann, logi] : n.mapping)
            if (logi == u) ownTaken = true;
        if (!ownTaken && !logicalTaken(u, n.id)) {
            n.mapping[u] = u;  // default identity mapping
        } else {
            conflictNow = true;
        }
    }
    if (conflictNow && !wasConflict) {
        ++counters_.universeConflicts;
        log(at, EventKind::UniverseConflict, n.id,
            "announced universe already mapped elsewhere");
        if (std::find(diff.conflicts.begin(), diff.conflicts.end(), n.id) ==
            diff.conflicts.end())
            diff.conflicts.push_back(n.id);
    }
    refreshUniverseConflicts();
}

AnnounceResult NodeRegistry::announce(const Announcement& a, double nowSec) {
    AnnounceResult result;
    ++counters_.announces;
    auto reject = [&](Error e, const std::string& detail) {
        ++counters_.rejected;
        result.error = fail(e, now_, detail);
        return result;
    };
    if (Error e = checkClock(nowSec); e != Error::None) {
        ++counters_.rejected;
        result.error = e;
        return result;
    }
    // --- validation (typed errors, nothing mutated on failure) ---
    if (!isValidIpv4(a.ip)) return reject(Error::InvalidIp, a.ip);
    auto mac = normalizeMac(a.mac);
    if (!mac) return reject(Error::InvalidMac, a.mac);
    std::string shortName = trim(a.shortName);
    std::string longName = trim(a.longName);
    std::string firmware = trim(a.firmware);
    if (shortName.empty() || shortName.size() > 18 || !printable(shortName) ||
        longName.size() > 64 || !printable(longName))
        return reject(Error::InvalidName, shortName);
    if (firmware.empty() || firmware.size() > 32 || !printable(firmware))
        return reject(Error::InvalidFirmware, firmware);
    if (a.protocol != Protocol::ArtNet && a.protocol != Protocol::Sacn)
        return reject(Error::InvalidProtocol, "");
    if (a.universes.size() > config_.maxUniversesPerNode)
        return reject(Error::InvalidUniverse, "too-many");
    std::vector<int> universes = a.universes;
    std::sort(universes.begin(), universes.end());
    universes.erase(std::unique(universes.begin(), universes.end()),
                    universes.end());
    const int lo = a.protocol == Protocol::Sacn ? 1 : 0;
    const int hi = a.protocol == Protocol::Sacn ? 63999 : 32767;
    for (int u : universes)
        if (u < lo || u > hi)
            return reject(Error::InvalidUniverse, std::to_string(u));

    auto fresh = [&](const Node& n) {
        return n.state == NodeState::Online &&
               nowSec - n.lastSeen < config_.announceTimeoutSec;
    };

    // --- matching: MAC first, then IP+short-name, else new/conflict ---
    Node* target = nullptr;
    MatchKind match = MatchKind::New;
    for (auto& n : nodes_)
        if (n.mac == *mac) { target = &n; match = MatchKind::ByMac; break; }
    if (!target) {
        for (auto& n : nodes_) {
            if (n.ip == a.ip && lower(n.shortName) == lower(shortName)) {
                target = &n;
                match = MatchKind::ByIpAndName;
                break;
            }
        }
    }

    if (target) {
        const bool ipChanged = target->ip != a.ip;
        const bool macChanged = target->mac != *mac;
        // A fresh node reappearing with a different IP (same MAC) or a
        // different MAC (same IP+name) is a clone/conflict, not a move:
        // legitimate moves are accepted once the old identity is stale.
        if (fresh(*target) && (ipChanged || macChanged)) {
            ++target->conflicts;
            ++counters_.identityConflicts;
            ++counters_.rejected;
            ++counters_.errors;
            lastError_ = Error::ConflictingIdentity;
            log(nowSec, EventKind::ConflictingIdentity, target->id,
                *mac + " @" + a.ip);
            result.error = Error::ConflictingIdentity;
            result.nodeId = target->id;
            result.match = match;
            result.diff.conflicts.push_back(target->id);
            return result;
        }
        // New IP must not belong to another live node.
        for (const auto& o : nodes_) {
            if (o.id != target->id && o.ip == a.ip &&
                o.state != NodeState::Expired) {
                ++target->conflicts;
                ++counters_.duplicateIp;
                ++counters_.rejected;
                ++counters_.errors;
                lastError_ = Error::DuplicateIp;
                log(nowSec, EventKind::DuplicateIp, target->id, a.ip);
                result.error = Error::DuplicateIp;
                result.nodeId = target->id;
                result.match = match;
                result.diff.conflicts.push_back(target->id);
                return result;
            }
        }
        // Rediscovery = return from Expired; stale return is a refresh.
        const bool wasAway = target->state == NodeState::Expired;
        const bool identityChanged = ipChanged || macChanged ||
                                     target->shortName != shortName ||
                                     target->firmware != firmware;
        target->ip = a.ip;
        target->mac = *mac;
        target->shortName = shortName;
        target->longName = longName;
        target->firmware = firmware;
        target->protocol = a.protocol;
        target->announcedUniverses = universes;
        // Preserve mapping for universes still announced; drop vanished.
        for (auto it = target->mapping.begin();
             it != target->mapping.end();) {
            if (std::find(universes.begin(), universes.end(), it->first) ==
                universes.end())
                it = target->mapping.erase(it);
            else
                ++it;
        }
        target->state = NodeState::Online;
        target->lastSeen = nowSec;
        target->staleSince = -1.0;
        target->expiredAt = -1.0;
        target->probeAttempts = 0;
        target->nextProbeAt = -1.0;
        target->outputEnabled = false;  // never auto-enable
        ++target->announceCount;
        autoMap(*target, nowSec, result.diff);
        result.nodeId = target->id;
        if (wasAway) {
            ++target->rediscoveries;
            if (match == MatchKind::ByMac) ++counters_.rediscoveredByMac;
            else ++counters_.rediscoveredByIpName;
            scanLevel_ = 0;  // successful rediscovery resets scan backoff
            result.match = match;
            result.diff.rediscovered.push_back(target->id);
            log(nowSec, EventKind::Rediscovered, target->id,
                std::string(match == MatchKind::ByMac ? "by-mac " : "by-ip+name ") +
                    *mac + " @" + a.ip);
            if (!target->mapping.empty())
                log(nowSec, EventKind::MappingPreserved, target->id,
                    std::to_string(target->mapping.size()) + " universe(s)");
        } else {
            result.match = MatchKind::Refresh;
            result.diff.updated.push_back(target->id);
            log(nowSec,
                identityChanged ? EventKind::IdentityUpdated
                                : EventKind::Refreshed,
                target->id, *mac + " @" + a.ip);
        }
        ++counters_.accepted;
        lastError_ = Error::None;
        return result;
    }

    // No identity match: same IP as a live node = duplicate-IP conflict.
    for (auto& o : nodes_) {
        if (o.ip == a.ip && o.state != NodeState::Expired) {
            ++o.conflicts;
            ++counters_.duplicateIp;
            ++counters_.rejected;
            ++counters_.errors;
            lastError_ = Error::DuplicateIp;
            log(nowSec, EventKind::DuplicateIp, o.id,
                *mac + " @" + a.ip + " vs " + o.mac);
            result.error = Error::DuplicateIp;
            result.nodeId = o.id;
            result.diff.conflicts.push_back(o.id);
            return result;
        }
    }
    if (nodes_.size() >= config_.maxNodes)
        return reject(Error::CapacityExceeded, std::to_string(nodes_.size()));

    Node n;
    n.id = nextId_++;
    n.ip = a.ip;
    n.mac = *mac;
    n.shortName = shortName;
    n.longName = longName;
    n.firmware = firmware;
    n.protocol = a.protocol;
    n.announcedUniverses = universes;
    n.firstSeen = n.lastSeen = nowSec;
    n.announceCount = 1;
    n.outputEnabled = false;
    nodes_.push_back(n);
    Node& stored = nodes_.back();
    autoMap(stored, nowSec, result.diff);
    ++counters_.discovered;
    ++counters_.accepted;
    lastError_ = Error::None;
    log(nowSec, EventKind::Discovered, stored.id, *mac + " @" + a.ip);
    result.nodeId = stored.id;
    result.match = MatchKind::New;
    result.diff.added.push_back(stored.id);
    return result;
}

Error NodeRegistry::tick(double nowSec, RegistryDiff& diff) {
    diff = RegistryDiff{};
    if (Error e = checkClock(nowSec); e != Error::None) return e;
    bool freedMapping = false;
    for (auto& n : nodes_) {
        const double staleAt = n.lastSeen + config_.announceTimeoutSec;
        const double expireAt = staleAt + config_.staleGraceSec;
        if (n.state == NodeState::Online && nowSec >= staleAt) {
            n.state = NodeState::Stale;
            n.staleSince = staleAt;
            diff.wentStale.push_back(n.id);
            log(nowSec, EventKind::WentStale, n.id, n.mac + " @" + n.ip);
        }
        if (n.state == NodeState::Stale && nowSec >= expireAt) {
            n.state = NodeState::Expired;
            n.expiredAt = expireAt;
            n.probeAttempts = 0;
            n.nextProbeAt = expireAt + config_.backoffBaseSec;
            n.outputEnabled = false;
            ++counters_.expiries;
            diff.expired.push_back(n.id);
            freedMapping = true;
            log(nowSec, EventKind::Expired, n.id,
                n.mac + " mapping kept in tombstone");
        }
    }
    // Purge old tombstones (mapping finally released).
    for (auto it = nodes_.begin(); it != nodes_.end();) {
        if (it->state == NodeState::Expired &&
            nowSec - it->expiredAt >= config_.tombstoneRetentionSec) {
            log(nowSec, EventKind::Purged, it->id, it->mac);
            diff.purged.push_back(it->id);
            ++counters_.purges;
            freedMapping = true;
            it = nodes_.erase(it);
        } else {
            ++it;
        }
    }
    // Rediscovery probes for expired nodes, exponential backoff, capped.
    // One probe per node per tick even after a large clock jump (no burst).
    for (auto& n : nodes_) {
        if (n.state == NodeState::Expired && n.nextProbeAt >= 0.0 &&
            nowSec >= n.nextProbeAt) {
            ++n.probeAttempts;
            ++counters_.probesDue;
            diff.probesDue.push_back(n.id);
            double interval = config_.backoffBaseSec *
                              std::pow(config_.backoffMultiplier,
                                       double(n.probeAttempts));
            n.nextProbeAt = nowSec + std::min(config_.backoffMaxSec, interval);
            log(nowSec, EventKind::ProbeDue, n.id,
                "attempt " + std::to_string(n.probeAttempts));
        }
    }
    if (freedMapping) {
        // Promote waiting nodes whose announced universe just freed up.
        for (auto& n : nodes_) {
            if (n.state == NodeState::Expired) continue;
            std::size_t before = n.mapping.size();
            autoMap(n, nowSec, diff);
            if (n.mapping.size() > before) {
                diff.updated.push_back(n.id);
                log(nowSec, EventKind::MappingAssigned, n.id,
                    "promoted after peer expiry");
            }
        }
    }
    refreshUniverseConflicts();
    lastError_ = Error::None;
    return Error::None;
}

Error NodeRegistry::requestRediscovery(
    double nowSec, std::vector<std::uint64_t>& targets) {
    targets.clear();
    if (Error e = checkClock(nowSec); e != Error::None) return e;
    if (nowSec < nextScanAt_) {
        ++counters_.backoffDeferred;
        ++counters_.errors;
        lastError_ = Error::BackoffActive;
        log(nowSec, EventKind::BackoffDeferred, 0,
            "next scan at " + std::to_string(nextScanAt_));
        return Error::BackoffActive;
    }
    for (const auto& n : nodes_)
        if (n.state != NodeState::Online) targets.push_back(n.id);
    double interval = config_.backoffBaseSec *
                      std::pow(config_.backoffMultiplier, double(scanLevel_));
    nextScanAt_ = nowSec + std::min(config_.backoffMaxSec, interval);
    if (scanLevel_ < 20) ++scanLevel_;
    lastError_ = Error::None;
    return Error::None;
}

Error NodeRegistry::assignMapping(std::uint64_t nodeId, int announced,
                                  int logical) {
    Node* n = find(nodeId);
    if (!n) return fail(Error::UnknownNode, now_, std::to_string(nodeId));
    if (std::find(n->announcedUniverses.begin(), n->announcedUniverses.end(),
                  announced) == n->announcedUniverses.end() ||
        logical < 0 || logical > 32767)
        return fail(Error::InvalidUniverse, now_, std::to_string(announced));
    if (logicalTaken(logical, nodeId))
        return fail(Error::MappingConflict, now_, std::to_string(logical));
    for (const auto& [ann, logi] : n->mapping)
        if (ann != announced && logi == logical)
            return fail(Error::MappingConflict, now_, std::to_string(logical));
    n->mapping[announced] = logical;
    log(now_, EventKind::MappingAssigned, nodeId,
        std::to_string(announced) + "->" + std::to_string(logical));
    refreshUniverseConflicts();
    lastError_ = Error::None;
    return Error::None;
}

Error NodeRegistry::unassignMapping(std::uint64_t nodeId, int announced) {
    Node* n = find(nodeId);
    if (!n) return fail(Error::UnknownNode, now_, std::to_string(nodeId));
    if (!n->mapping.erase(announced))
        return fail(Error::InvalidUniverse, now_, std::to_string(announced));
    RegistryDiff diff;
    for (auto& o : nodes_)
        if (o.id != nodeId && o.state != NodeState::Expired)
            autoMap(o, now_, diff);
    refreshUniverseConflicts();
    lastError_ = Error::None;
    return Error::None;
}

std::optional<int> NodeRegistry::logicalFor(std::uint64_t nodeId,
                                            int announced) const {
    const Node* n = find(nodeId);
    if (!n) return std::nullopt;
    auto it = n->mapping.find(announced);
    if (it == n->mapping.end()) return std::nullopt;
    return it->second;
}

std::vector<Node> NodeRegistry::nodes() const {
    std::vector<Node> out = nodes_;
    std::sort(out.begin(), out.end(),
              [](const Node& a, const Node& b) { return a.id < b.id; });
    return out;
}
std::optional<Node> NodeRegistry::node(std::uint64_t id) const {
    const Node* n = find(id);
    if (!n) return std::nullopt;
    return *n;
}
std::optional<Node> NodeRegistry::findByMac(const std::string& mac) const {
    auto norm = normalizeMac(mac);
    if (!norm) return std::nullopt;
    for (const auto& n : nodes_)
        if (n.mac == *norm) return n;
    return std::nullopt;
}

Diagnostics NodeRegistry::diagnostics() const {
    Diagnostics d = counters_;
    d.online = d.stale = d.expired = 0;
    for (const auto& n : nodes_) {
        if (n.state == NodeState::Online) ++d.online;
        else if (n.state == NodeState::Stale) ++d.stale;
        else ++d.expired;
    }
    d.total = nodes_.size();
    d.outputEnabled = false;
    d.lastError = lastError_;
    return d;
}

void NodeRegistry::diffSnapshots(const std::vector<Node>& before,
                                 const std::vector<Node>& after,
                                 std::vector<std::uint64_t>& added,
                                 std::vector<std::uint64_t>& removed,
                                 std::vector<std::uint64_t>& changed) {
    added.clear(); removed.clear(); changed.clear();
    for (const auto& a : after) {
        auto it = std::find_if(before.begin(), before.end(),
                               [&](const Node& b) { return b.id == a.id; });
        if (it == before.end()) { added.push_back(a.id); continue; }
        if (it->ip != a.ip || it->mac != a.mac || it->state != a.state ||
            it->mapping != a.mapping ||
            it->announcedUniverses != a.announcedUniverses ||
            it->shortName != a.shortName || it->firmware != a.firmware)
            changed.push_back(a.id);
    }
    for (const auto& b : before)
        if (std::find_if(after.begin(), after.end(),
                         [&](const Node& a) { return a.id == b.id; }) ==
            after.end())
            removed.push_back(b.id);
}

}  // namespace lumen::nethotplug
