#include "lumen/net2/receiver.hpp"

#include <algorithm>
#include <sstream>

namespace lumen::net2 {
namespace {
constexpr std::size_t kMaxEvents = 1024;
constexpr std::size_t kMaxUndo = 32;

bool parseInt64(const std::string& s, std::int64_t& out) {
    if (s.empty()) return false;
    std::size_t i = (s[0] == '-') ? 1 : 0;
    if (i == s.size()) return false;
    std::int64_t v = 0;
    for (; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        v = v * 10 + (s[i] - '0');
        if (v > (std::int64_t(1) << 40)) return false;
    }
    out = s[0] == '-' ? -v : v;
    return true;
}
} // namespace

std::string universeKey(Protocol p, std::uint32_t u) {
    if (p == Protocol::Sacn) return "sacn:" + std::to_string(u);
    auto pa = ArtNetPortAddress::from15Bit(static_cast<std::uint16_t>(u));
    return "artnet:" + (pa ? pa->toString() : std::to_string(u));
}

const char* receiveEventName(ReceiveEventKind k) {
    switch (k) {
        case ReceiveEventKind::SourceAppeared: return "source-appeared";
        case ReceiveEventKind::SourceLost: return "source-lost";
        case ReceiveEventKind::WinnerChanged: return "winner-changed";
        case ReceiveEventKind::PriorityChanged: return "priority-changed";
        case ReceiveEventKind::StreamTerminated: return "stream-terminated";
        case ReceiveEventKind::SyncHeld: return "sync-held";
        case ReceiveEventKind::SyncApplied: return "sync-applied";
        case ReceiveEventKind::SyncExpired: return "sync-expired";
        case ReceiveEventKind::DiscoveryUpdated: return "discovery-updated";
        case ReceiveEventKind::MalformedDatagram: return "malformed";
        case ReceiveEventKind::UniverseDisabled: return "universe-disabled";
    }
    return "unknown";
}

// ---- config text (strict key=value, export/import) ----
std::string ReceiverConfig::toText() const {
    std::ostringstream o;
    o << "source_timeout_ms=" << sourceTimeoutMs << "\n"
      << "sync_hold_timeout_ms=" << syncHoldTimeoutMs << "\n"
      << "artnet_merge=" << (artNetMerge == ArtNetMergeMode::Htp ? "htp" : "latest")
      << "\n"
      << "max_universes=" << maxUniverses << "\n"
      << "max_sources_per_universe=" << maxSourcesPerUniverse << "\n"
      << "accept_preview=" << (acceptPreviewIntoMonitor ? 1 : 0) << "\n"
      << "enabled_universes=";
    bool first = true;
    for (const auto& u : enabledUniverses) {
        if (!first) o << ',';
        o << u;
        first = false;
    }
    o << "\n";
    return o.str();
}

Result ReceiverConfig::fromText(const std::string& text) {
    ReceiverConfig next = *this;
    std::istringstream in(text);
    std::string line;
    std::set<std::string> seen;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos)
            return Result::fail("receiver config: line without '=': " + line);
        std::string key = trim(line.substr(0, eq));
        std::string val = trim(line.substr(eq + 1));
        if (!seen.insert(key).second)
            return Result::fail("receiver config: duplicate key " + key);
        std::int64_t n = 0;
        auto needInt = [&](std::int64_t lo, std::int64_t hi) {
            return parseInt64(val, n) && n >= lo && n <= hi;
        };
        if (key == "source_timeout_ms") {
            if (!needInt(100, 60000)) return Result::fail("bad source_timeout_ms");
            next.sourceTimeoutMs = n;
        } else if (key == "sync_hold_timeout_ms") {
            if (!needInt(0, 60000)) return Result::fail("bad sync_hold_timeout_ms");
            next.syncHoldTimeoutMs = n;
        } else if (key == "artnet_merge") {
            if (val == "htp") next.artNetMerge = ArtNetMergeMode::Htp;
            else if (val == "latest") next.artNetMerge = ArtNetMergeMode::Latest;
            else return Result::fail("bad artnet_merge: " + val);
        } else if (key == "max_universes") {
            if (!needInt(1, 65536)) return Result::fail("bad max_universes");
            next.maxUniverses = static_cast<std::size_t>(n);
        } else if (key == "max_sources_per_universe") {
            if (!needInt(1, 256)) return Result::fail("bad max_sources_per_universe");
            next.maxSourcesPerUniverse = static_cast<std::size_t>(n);
        } else if (key == "accept_preview") {
            if (val != "0" && val != "1") return Result::fail("bad accept_preview");
            next.acceptPreviewIntoMonitor = val == "1";
        } else if (key == "enabled_universes") {
            next.enabledUniverses.clear();
            std::istringstream list(val);
            std::string item;
            while (std::getline(list, item, ',')) {
                item = trim(item);
                if (!item.empty()) next.enabledUniverses.insert(item);
            }
        } else {
            return Result::fail("receiver config: unknown key " + key);
        }
    }
    *this = std::move(next);
    return Result::success();
}

Result ReceiveEngine::applyConfig(const ReceiverConfig& next,
                                  const std::string& why) {
    (void)why;
    if (next.sourceTimeoutMs < 100 || next.syncHoldTimeoutMs < 0 ||
        next.maxUniverses == 0 || next.maxSourcesPerUniverse == 0)
        return Result::fail("receiver config out of range");
    undoStack_.push_back(config_);
    if (undoStack_.size() > kMaxUndo) undoStack_.erase(undoStack_.begin());
    config_ = next;
    if (!config_.enabledUniverses.empty()) {
        for (auto it = universes_.begin(); it != universes_.end();)
            if (!config_.enabledUniverses.count(it->first))
                it = universes_.erase(it);
            else
                ++it;
    }
    return Result::success();
}

bool ReceiveEngine::undoConfig() {
    if (undoStack_.empty()) return false;
    config_ = undoStack_.back();
    undoStack_.pop_back();
    return true;
}

void ReceiveEngine::emit(ReceiveEventKind k, std::string ukey, std::string sid,
                         std::string detail, std::int64_t nowMs) {
    if (events_.size() >= kMaxEvents)
        events_.erase(events_.begin(), events_.begin() + kMaxEvents / 2);
    events_.push_back({k, std::move(ukey), std::move(sid), std::move(detail),
                       nowMs});
}

std::vector<ReceiveEvent> ReceiveEngine::drainEvents() {
    auto out = std::move(events_);
    events_.clear();
    return out;
}

ReceiveEngine::Universe* ReceiveEngine::universeFor(Protocol p, std::uint32_t u,
                                                    bool create) {
    std::string key = universeKey(p, u);
    auto it = universes_.find(key);
    if (it != universes_.end()) return &it->second;
    if (!create) return nullptr;
    Universe uni;
    uni.mon.key = key;
    uni.mon.protocol = p;
    uni.mon.universe = u;
    return &universes_.emplace(key, std::move(uni)).first->second;
}

// Sequence window: duplicates and backwards jumps (diff > 127) are dropped,
// forward jumps (loss) accepted. seqDisabled (Art-Net sequence 0) always ok.
bool ReceiveEngine::sequenceAccept(Source& s, std::uint8_t seq,
                                   bool seqDisabled, IngestOutcome& out) {
    if (seqDisabled) return true;
    if (!s.state.hasSequence) {
        s.state.hasSequence = true;
        s.state.lastSequence = seq;
        return true;
    }
    const auto diff = static_cast<std::uint8_t>(seq - s.state.lastSequence);
    if (diff == 0) {
        ++s.state.duplicates;
        ++stats_.duplicates;
        out.detail = "duplicate sequence";
        return false;
    }
    if (diff > 127) {
        ++s.state.outOfOrder;
        ++stats_.outOfOrder;
        out.detail = "out-of-order sequence";
        return false;
    }
    s.state.lastSequence = seq;
    return true;
}

void ReceiveEngine::applyFrame(Universe& u, Source& s,
                               const std::vector<std::uint8_t>& slots,
                               std::int64_t nowMs) {
    s.lastSlots = slots;
    s.state.lastSeenMs = nowMs;
    ++s.state.frames;
    recomputeWinner(u, nowMs, "frame");
}

// Rebuild the monitor from active sources. sACN: highest priority wins,
// equal priority merges HTP (E1.31 6.2.5). Art-Net: Latest or HTP per
// config. Preview sources never drive unless explicitly allowed.
void ReceiveEngine::recomputeWinner(Universe& u, std::int64_t nowMs,
                                    const std::string& cause) {
    std::vector<Source*> active;
    for (auto& [id, s] : u.sources)
        if (!s.lastSlots.empty() &&
            !(s.state.preview && !config_.acceptPreviewIntoMonitor))
            active.push_back(&s);
    std::string oldWinner = u.mon.winningSourceId;
    for (auto& [id, s] : u.sources) s.state.winning = s.state.shadowed = false;
    if (active.empty()) {
        u.mon.winningSourceId.clear();
        u.mon.winningPriority = 0;
        return;
    }
    std::vector<Source*> drivers;
    if (u.mon.protocol == Protocol::Sacn) {
        std::uint8_t best = 0;
        for (auto* s : active) best = std::max(best, s->state.priority);
        for (auto* s : active)
            if (s->state.priority == best) drivers.push_back(s);
        u.mon.winningPriority = best;
    } else if (config_.artNetMerge == ArtNetMergeMode::Htp) {
        drivers = active;
        u.mon.winningPriority = 100;
    } else {
        drivers = {*std::max_element(
            active.begin(), active.end(), [](const Source* a, const Source* b) {
                return a->state.lastSeenMs < b->state.lastSeenMs;
            })};
        u.mon.winningPriority = 100;
    }
    std::array<std::uint8_t, 512> merged{};
    std::size_t count = 0;
    for (auto* s : drivers) {
        s->state.winning = true;
        count = std::max(count, s->lastSlots.size());
        for (std::size_t i = 0; i < s->lastSlots.size(); ++i)
            merged[i] = std::max(merged[i], s->lastSlots[i]);
    }
    for (auto* s : active)
        if (!s->state.winning) s->state.shadowed = true;
    std::uint32_t changed = 0;
    for (std::size_t i = 0; i < 512; ++i)
        if (merged[i] != u.mon.slots[i]) ++changed;
    u.mon.slots = merged;
    u.mon.slotCount = static_cast<std::uint16_t>(count);
    u.mon.lastChangedSlots = changed;
    u.mon.lastUpdateMs = nowMs;
    ++u.mon.framesApplied;
    // Primary winner = most recently seen driver (stable tie: first id).
    Source* primary = drivers.front();
    for (auto* s : drivers)
        if (s->state.lastSeenMs > primary->state.lastSeenMs) primary = s;
    u.mon.winningSourceId = primary->state.id;
    if (u.mon.winningSourceId != oldWinner && !oldWinner.empty())
        emit(ReceiveEventKind::WinnerChanged, u.mon.key, u.mon.winningSourceId,
             cause + ": " + oldWinner + " -> " + u.mon.winningSourceId, nowMs);
}

namespace {
bool universeEnabled(const ReceiverConfig& c, const std::string& key) {
    return c.enabledUniverses.empty() || c.enabledUniverses.count(key) > 0;
}
} // namespace

IngestOutcome ReceiveEngine::ingestArtDmx(const ArtDmxPacket& p, Ipv4 ip,
                                          std::int64_t nowMs) {
    IngestOutcome out;
    out.universeKey = universeKey(Protocol::ArtNet, p.portAddress.to15Bit());
    out.sourceId = "artnet:" + ip.toString();
    if (!universeEnabled(config_, out.universeKey)) {
        ++stats_.universeDisabledDrops;
        out.kind = IngestKind::Dropped;
        out.detail = "universe disabled by config";
        emit(ReceiveEventKind::UniverseDisabled, out.universeKey, out.sourceId,
             out.detail, nowMs);
        return out;
    }
    bool exists = universes_.count(out.universeKey) > 0;
    if (!exists && universes_.size() >= config_.maxUniverses) {
        ++stats_.capacityDrops;
        out.kind = IngestKind::Dropped;
        out.detail = "max universes reached";
        return out;
    }
    Universe* u = universeFor(Protocol::ArtNet, p.portAddress.to15Bit(), true);
    auto it = u->sources.find(out.sourceId);
    if (it == u->sources.end()) {
        if (u->sources.size() >= config_.maxSourcesPerUniverse) {
            ++stats_.capacityDrops;
            out.kind = IngestKind::Dropped;
            out.detail = "max sources per universe reached";
            return out;
        }
        Source s;
        s.state.id = out.sourceId;
        s.state.protocol = Protocol::ArtNet;
        s.state.name = "Art-Net " + ip.toString();
        s.state.ip = ip;
        s.state.priority = 100;
        s.state.firstSeenMs = s.state.lastSeenMs = nowMs;
        it = u->sources.emplace(out.sourceId, std::move(s)).first;
        emit(ReceiveEventKind::SourceAppeared, out.universeKey, out.sourceId,
             "ArtDmx from " + ip.toString(), nowMs);
    }
    Source& s = it->second;
    if (!sequenceAccept(s, p.sequence, p.sequence == 0, out)) {
        out.kind = IngestKind::Dropped;
        return out;
    }
    applyFrame(*u, s, p.slots, nowMs);
    ++stats_.framesApplied;
    out.kind = s.state.winning ? IngestKind::AppliedToMonitor
                               : IngestKind::Shadowed;
    if (out.kind == IngestKind::Shadowed) ++stats_.framesShadowed;
    return out;
}

void ReceiveEngine::noteSacnSourceForDiscovery(const Cid& cid,
                                               const std::string& name,
                                               Ipv4 ip, std::uint8_t priority,
                                               std::uint16_t universe,
                                               bool preview,
                                               std::int64_t nowMs) {
    std::string key = "sacn:" + cid.toString();
    auto& known = knownSacnUniverses_[key];
    if (universe) known.insert(universe);
    SacnSource src;
    src.cid = cid;
    src.name = name;
    src.ip = ip;
    src.priority = priority;
    src.previewData = preview;
    src.universes.assign(known.begin(), known.end());
    std::vector<DiscoveryEvent> ev;
    if (auto r = discovery_.ingestSacn(src, nowMs, &ev); !r) {
        ++stats_.discoveryRejected;
        return;
    }
    for (const auto& e : ev)
        if (e.kind != DiscoveryEventKind::Refreshed)
            emit(ReceiveEventKind::DiscoveryUpdated, "", e.key,
                 std::string(discoveryEventName(e.kind)) + " " + e.detail,
                 nowMs);
}

IngestOutcome ReceiveEngine::ingestSacnData(const SacnDataPacket& p, Ipv4 ip,
                                            std::int64_t nowMs) {
    IngestOutcome out;
    out.universeKey = universeKey(Protocol::Sacn, p.universe);
    out.sourceId = "sacn:" + p.cid.toString();
    noteSacnSourceForDiscovery(p.cid, p.sourceName, ip, p.priority, p.universe,
                               p.previewData, nowMs);
    if (!universeEnabled(config_, out.universeKey)) {
        ++stats_.universeDisabledDrops;
        out.kind = IngestKind::Dropped;
        out.detail = "universe disabled by config";
        emit(ReceiveEventKind::UniverseDisabled, out.universeKey, out.sourceId,
             out.detail, nowMs);
        return out;
    }
    bool exists = universes_.count(out.universeKey) > 0;
    if (!exists && universes_.size() >= config_.maxUniverses) {
        ++stats_.capacityDrops;
        out.kind = IngestKind::Dropped;
        out.detail = "max universes reached";
        return out;
    }
    Universe* u = universeFor(Protocol::Sacn, p.universe, true);
    auto it = u->sources.find(out.sourceId);
    if (it == u->sources.end()) {
        if (u->sources.size() >= config_.maxSourcesPerUniverse) {
            ++stats_.capacityDrops;
            out.kind = IngestKind::Dropped;
            out.detail = "max sources per universe reached";
            return out;
        }
        Source s;
        s.state.id = out.sourceId;
        s.state.protocol = Protocol::Sacn;
        s.state.ip = ip;
        s.state.firstSeenMs = s.state.lastSeenMs = nowMs;
        it = u->sources.emplace(out.sourceId, std::move(s)).first;
        emit(ReceiveEventKind::SourceAppeared, out.universeKey, out.sourceId,
             p.sourceName + " priority " + std::to_string(p.priority), nowMs);
    }
    Source& s = it->second;
    if (s.state.priority != p.priority && s.state.frames > 0)
        emit(ReceiveEventKind::PriorityChanged, out.universeKey, out.sourceId,
             std::to_string(s.state.priority) + " -> " +
                 std::to_string(p.priority),
             nowMs);
    s.state.name = p.sourceName;
    s.state.ip = ip;
    s.state.priority = p.priority;
    s.state.preview = p.previewData;

    if (p.streamTerminated) {
        u->sources.erase(it);
        ++stats_.framesShadowed; // terminated frame never drives monitor
        emit(ReceiveEventKind::StreamTerminated, out.universeKey, out.sourceId,
             p.sourceName, nowMs);
        recomputeWinner(*u, nowMs, "stream terminated");
        out.kind = IngestKind::Terminated;
        return out;
    }
    if (!sequenceAccept(s, p.sequence, false, out)) {
        out.kind = IngestKind::Dropped;
        return out;
    }
    s.state.lastSeenMs = nowMs;
    if (p.startCode != 0) { // RDM / alternate start codes: not DMX levels
        ++stats_.nonDmxStartCode;
        out.kind = IngestKind::Dropped;
        out.detail = "non-DMX start code " + std::to_string(p.startCode);
        return out;
    }
    if (p.previewData && !config_.acceptPreviewIntoMonitor) {
        ++stats_.previewExcluded;
        ++s.state.frames;
        recomputeWinner(*u, nowMs, "preview excluded");
        out.kind = IngestKind::PreviewExcluded;
        return out;
    }
    if (p.syncUniverse != 0 && !p.forceSync) {
        s.pendingSyncSlots = p.slots;
        s.pendingSinceMs = nowMs;
        s.pendingSyncUniverse = p.syncUniverse;
        ++s.state.frames;
        emit(ReceiveEventKind::SyncHeld, out.universeKey, out.sourceId,
             "held for sync universe " + std::to_string(p.syncUniverse),
             nowMs);
        out.kind = IngestKind::HeldForSync;
        return out;
    }
    applyFrame(*u, s, p.slots, nowMs);
    ++stats_.framesApplied;
    out.kind = s.state.winning ? IngestKind::AppliedToMonitor
                               : IngestKind::Shadowed;
    if (out.kind == IngestKind::Shadowed) ++stats_.framesShadowed;
    return out;
}

IngestOutcome ReceiveEngine::ingest(std::span<const std::uint8_t> datagram,
                                    Ipv4 senderIp, std::uint16_t senderPort,
                                    std::int64_t nowMs) {
    (void)senderPort;
    ++stats_.datagrams;
    stats_.bytes += datagram.size();
    ParseOutcome parsed = parseDatagram(datagram);
    IngestOutcome out;
    if (!parsed) {
        ++stats_.malformed;
        ++stats_.malformedByError[parseErrorName(parsed.error)];
        if (parsed.error == ParseError::UnsupportedOpCode) ++stats_.unsupported;
        if (parsed.error == ParseError::UnknownProtocol)
            ++stats_.unknownProtocol;
        out.kind = IngestKind::Malformed;
        out.parseError = parsed.error;
        out.detail = parsed.detail;
        out.sourceId = senderIp.toString();
        emit(ReceiveEventKind::MalformedDatagram, "", out.sourceId,
             std::string(parseErrorName(parsed.error)) + ": " + parsed.detail,
             nowMs);
        return out;
    }
    if (const auto* p = std::get_if<ArtDmxPacket>(&parsed.packet)) {
        ++stats_.artDmx;
        return ingestArtDmx(*p, senderIp, nowMs);
    }
    if (const auto* p = std::get_if<ArtPollReplyPacket>(&parsed.packet)) {
        ++stats_.artPollReply;
        out.kind = IngestKind::DiscoveryOnly;
        out.sourceId = "artnet:" + p->node.mac.toString();
        std::vector<DiscoveryEvent> ev;
        if (auto r = discovery_.ingestArtNet(p->node, nowMs, &ev); !r) {
            ++stats_.discoveryRejected;
            out.detail = r.error;
            return out;
        }
        for (const auto& e : ev)
            if (e.kind != DiscoveryEventKind::Refreshed)
                emit(ReceiveEventKind::DiscoveryUpdated, "", e.key,
                     std::string(discoveryEventName(e.kind)) + " " + e.detail,
                     nowMs);
        out.detail = p->node.shortName;
        return out;
    }
    if (const auto* p = std::get_if<SacnDataPacket>(&parsed.packet)) {
        ++stats_.sacnData;
        return ingestSacnData(*p, senderIp, nowMs);
    }
    if (const auto* p = std::get_if<SacnDiscoveryPacket>(&parsed.packet)) {
        ++stats_.sacnDiscovery;
        out.kind = IngestKind::DiscoveryOnly;
        out.sourceId = "sacn:" + p->cid.toString();
        auto& a = assemblies_[out.sourceId];
        if (a.lastPage != p->lastPage) a.pages.clear();
        a.name = p->sourceName;
        a.ip = senderIp;
        a.lastPage = p->lastPage;
        a.pages[p->page] = p->universes;
        a.updatedMs = nowMs;
        std::set<std::uint16_t> all;
        for (const auto& [page, list] : a.pages)
            all.insert(list.begin(), list.end());
        auto& known = knownSacnUniverses_[out.sourceId];
        known.insert(all.begin(), all.end());
        SacnSource src;
        src.cid = p->cid;
        src.name = p->sourceName;
        src.ip = senderIp;
        src.universes.assign(all.begin(), all.end());
        // Keep last data-packet priority if we have seen this source.
        if (const auto* node = discovery_.find(out.sourceId);
            node && node->sacn)
            src.priority = node->sacn->priority;
        std::vector<DiscoveryEvent> ev;
        if (auto r = discovery_.ingestSacn(src, nowMs, &ev); !r) {
            ++stats_.discoveryRejected;
            out.detail = r.error;
            return out;
        }
        for (const auto& e : ev)
            if (e.kind != DiscoveryEventKind::Refreshed)
                emit(ReceiveEventKind::DiscoveryUpdated, "", e.key,
                     std::string(discoveryEventName(e.kind)) + " " + e.detail,
                     nowMs);
        out.detail = "page " + std::to_string(p->page) + "/" +
                     std::to_string(p->lastPage) + ", " +
                     std::to_string(all.size()) + " universes known";
        return out;
    }
    const auto& p = std::get<SacnSyncPacket>(parsed.packet);
    ++stats_.sacnSync;
    out.kind = IngestKind::SyncOnly;
    out.sourceId = "sacn:" + p.cid.toString();
    std::size_t applied = 0;
    for (auto& [key, u] : universes_)
        for (auto& [id, s] : u.sources)
            if (s.pendingSyncSlots && s.pendingSyncUniverse == p.syncUniverse) {
                auto slots = *s.pendingSyncSlots;
                s.pendingSyncSlots.reset();
                applyFrame(u, s, slots, nowMs);
                ++stats_.framesApplied;
                ++applied;
                emit(ReceiveEventKind::SyncApplied, key, id,
                     "sync universe " + std::to_string(p.syncUniverse), nowMs);
            }
    out.detail = "applied " + std::to_string(applied) + " held frame(s)";
    return out;
}

std::vector<ReceiveEvent> ReceiveEngine::tick(std::int64_t nowMs) {
    std::size_t before = events_.size();
    for (auto& [key, u] : universes_) {
        bool changed = false;
        for (auto it = u.sources.begin(); it != u.sources.end();) {
            Source& s = it->second;
            if (s.pendingSyncSlots &&
                nowMs - s.pendingSinceMs > config_.syncHoldTimeoutMs) {
                auto slots = *s.pendingSyncSlots;
                s.pendingSyncSlots.reset();
                emit(ReceiveEventKind::SyncExpired, key, s.state.id,
                     "no sync packet within hold timeout; frame applied",
                     nowMs);
                applyFrame(u, s, slots, nowMs);
                ++stats_.framesApplied;
                changed = true;
            }
            if (nowMs - s.state.lastSeenMs > config_.sourceTimeoutMs) {
                emit(ReceiveEventKind::SourceLost, key, s.state.id,
                     s.state.name + " silent > " +
                         std::to_string(config_.sourceTimeoutMs) + " ms",
                     nowMs);
                it = u.sources.erase(it);
                changed = true;
            } else {
                ++it;
            }
        }
        if (changed) recomputeWinner(u, nowMs, "source timeout");
    }
    for (const auto& e : discovery_.expire(nowMs))
        emit(ReceiveEventKind::DiscoveryUpdated, "", e.key,
             std::string(discoveryEventName(e.kind)) + " " + e.detail, nowMs);
    // Prune stale discovery assemblies / known-universe memory.
    for (auto it = assemblies_.begin(); it != assemblies_.end();)
        if (nowMs - it->second.updatedMs > 30000)
            it = assemblies_.erase(it);
        else
            ++it;
    return {events_.begin() + static_cast<std::ptrdiff_t>(before),
            events_.end()};
}

const MonitorUniverse* ReceiveEngine::monitor(const std::string& key) const {
    auto it = universes_.find(key);
    return it == universes_.end() ? nullptr : &it->second.mon;
}

std::vector<MonitorUniverse> ReceiveEngine::monitors() const {
    std::vector<MonitorUniverse> out;
    for (const auto& [key, u] : universes_) out.push_back(u.mon);
    return out;
}

std::vector<SourceState> ReceiveEngine::sources(const std::string& key) const {
    std::vector<SourceState> out;
    auto it = universes_.find(key);
    if (it != universes_.end())
        for (const auto& [id, s] : it->second.sources) out.push_back(s.state);
    return out;
}

std::string ReceiveEngine::explainState(std::int64_t nowMs) const {
    std::ostringstream o;
    o << "Listen-only receiver: " << universes_.size() << " universe(s), "
      << discovery_.size() << " discovered node(s), " << stats_.datagrams
      << " datagrams (" << stats_.malformed << " malformed). Received "
         "values drive the virtual monitor only; nothing is transmitted.\n";
    for (const auto& [key, u] : universes_) {
        o << key << ": winner "
          << (u.mon.winningSourceId.empty() ? "(none)"
                                            : u.mon.winningSourceId)
          << " priority " << int(u.mon.winningPriority) << ", "
          << u.sources.size() << " source(s), "
          << (u.mon.stale(nowMs, config_.sourceTimeoutMs) ? "STALE" : "live")
          << "\n";
        for (const auto& [id, s] : u.sources)
            o << "  " << id << " '" << s.state.name << "' prio "
              << int(s.state.priority)
              << (s.state.winning ? " WINNING" : s.state.shadowed
                                                      ? " shadowed"
                                                      : "")
              << (s.state.preview ? " preview" : "") << " frames "
              << s.state.frames << "\n";
    }
    return o.str();
}

std::vector<std::string> ReceiveEngine::suggestions(
    std::int64_t nowMs) const {
    std::vector<std::string> out;
    for (const auto& [key, u] : universes_) {
        int shadowed = 0, preview = 0;
        for (const auto& [id, s] : u.sources) {
            if (s.state.shadowed) ++shadowed;
            if (s.state.preview) ++preview;
        }
        if (shadowed)
            out.push_back(key + ": " + std::to_string(shadowed) +
                          " source(s) shadowed by higher priority; check "
                          "for an unintended second console.");
        if (preview)
            out.push_back(key + ": preview source present; it is excluded "
                                 "from the monitor by default.");
        if (u.mon.stale(nowMs, config_.sourceTimeoutMs) &&
            u.mon.framesApplied > 0)
            out.push_back(key + ": monitor stale (no frames within " +
                          std::to_string(config_.sourceTimeoutMs) + " ms).");
    }
    if (stats_.malformed > 0)
        out.push_back(std::to_string(stats_.malformed) +
                      " malformed datagram(s) dropped; see stats by error.");
    return out;
}

std::string ReceiveEngine::monitorCsv(const std::string& key) const {
    const MonitorUniverse* m = monitor(key);
    if (!m) return {};
    std::ostringstream o;
    o << "universe,channel,value\n";
    for (std::size_t i = 0; i < m->slotCount; ++i)
        o << key << ',' << (i + 1) << ',' << int(m->slots[i]) << "\n";
    return o.str();
}

} // namespace lumen::net2
