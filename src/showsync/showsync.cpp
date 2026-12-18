// M10.07 showsync implementation — see header. In-memory SIM only:
// virtual loopback queue, virtual clock, virtual output look hash.
#include "lumen/showsync/showsync.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace lumen::showsync {
namespace {
int clampi(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }
uint32_t fnv(const std::string& s) {
    uint32_t h = 2166136261u;
    for (unsigned char c : s) { h ^= c; h *= 16777619u; }
    return h;
}
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; }
    return o;
}
constexpr double kHeartbeatMs = 250, kTakeoverTimeoutMs = 750;
constexpr double kGapTimeoutMs = 500, kSyncThrottleMs = 20, kBaseLatencyMs = 5;
}  // namespace

bool ShowState::operator==(const ShowState& o) const {
    return canonical() == o.canonical();
}
std::string ShowState::canonical() const {
    char buf[256];
    std::snprintf(buf, sizeof buf, "cl%d|ci%d|cn%d|cp%d|nx%d|fl%d|gm%d|bo%d|ex",
                  cueListId, cueIndex, cueNumberX100, cueProgress, nextCueIndex,
                  flashMask, grandMaster, blackout ? 1 : 0);
    std::string s = buf;
    for (int e : executors) { s += std::to_string(e); s += ','; }
    s += "|pg";
    for (auto& p : programmer) {
        s += std::to_string(p.fixture) + ":" + std::to_string(p.attr) + ":" +
             std::to_string(p.value) + ";";
    }
    return s;
}
uint32_t ShowState::checksum() const { return fnv(canonical()); }
uint32_t ShowState::lookHash() const {
    if (blackout) return 0;
    // Virtual look: cue + executor levels scaled by grand master.
    std::string s = "look" + std::to_string(cueIndex) + "|" +
                    std::to_string(cueNumberX100);
    for (int e : executors)
        s += "," + std::to_string(e * grandMaster / 1000);
    for (auto& p : programmer)
        s += ";" + std::to_string(p.fixture) + ":" +
             std::to_string(p.value * grandMaster / 1000);
    return fnv(s);
}

Delta diffStates(const ShowState& a, const ShowState& b) {
    Delta d; d.values = b;
    if (a.cueListId != b.cueListId || a.cueIndex != b.cueIndex ||
        a.cueNumberX100 != b.cueNumberX100 || a.cueProgress != b.cueProgress ||
        a.nextCueIndex != b.nextCueIndex) { d.cue = true; d.fieldCount++; }
    for (int i = 0; i < 8; i++)
        if (a.executors[i] != b.executors[i]) {
            d.executors = true; d.execChanged.push_back(i); d.fieldCount++;
        }
    if (a.flashMask != b.flashMask) { d.executors = true; d.fieldCount++; }
    if (a.grandMaster != b.grandMaster || a.blackout != b.blackout) {
        d.master = true; d.fieldCount++;
    }
    auto key = [](const ProgEntry& p) { return p.fixture * 1000 + p.attr; };
    std::map<int, ProgEntry> ma, mb;
    for (auto& p : a.programmer) ma[key(p)] = p;
    for (auto& p : b.programmer) mb[key(p)] = p;
    for (auto& [k, p] : mb)
        if (!ma.count(k) || ma[k].value != p.value) {
            d.programmer = true; d.progUpserts.push_back(p); d.fieldCount++;
        }
    for (auto& [k, p] : ma)
        if (!mb.count(k)) {
            d.programmer = true; d.progRemoves.push_back(p); d.fieldCount++;
        }
    return d;
}
void applyDelta(ShowState& s, const Delta& d) {
    if (d.cue) {
        s.cueListId = d.values.cueListId; s.cueIndex = d.values.cueIndex;
        s.cueNumberX100 = d.values.cueNumberX100;
        s.cueProgress = d.values.cueProgress;
        s.nextCueIndex = d.values.nextCueIndex;
    }
    if (d.executors) {
        for (int i : d.execChanged) s.executors[i] = d.values.executors[i];
        s.flashMask = d.values.flashMask;
    }
    if (d.master) { s.grandMaster = d.values.grandMaster; s.blackout = d.values.blackout; }
    if (d.programmer) {
        for (auto& r : d.progRemoves)
            s.programmer.erase(std::remove_if(s.programmer.begin(), s.programmer.end(),
                [&](const ProgEntry& p) { return p.fixture == r.fixture && p.attr == r.attr; }),
                s.programmer.end());
        for (auto& u : d.progUpserts) {
            bool found = false;
            for (auto& p : s.programmer)
                if (p.fixture == u.fixture && p.attr == u.attr) { p.value = u.value; found = true; }
            if (!found) s.programmer.push_back(u);
        }
        std::sort(s.programmer.begin(), s.programmer.end(),
                  [](const ProgEntry& a, const ProgEntry& b) {
                      return a.fixture != b.fixture ? a.fixture < b.fixture
                                                    : a.attr < b.attr; });
    }
}

ShowSyncSim::ShowSyncSim() {
    nodes_[0].id = "primary"; nodes_[0].role = "active";
    nodes_[1].id = "backup";  nodes_[1].role = "standby";
    nodes_[0].show.programmer = {{1, 0, 750}, {2, 0, 500}};
    lastSent_ = nodes_[0].show;
    refreshLook();
    log("init", "primary active epoch 1, backup standby (SIM loopback)");
}
int ShowSyncSim::activeIdx() const {
    // Highest-epoch alive node claiming active wins the virtual output.
    int best = -1;
    for (int i = 0; i < 2; i++)
        if (nodes_[i].alive && nodes_[i].role == "active" &&
            (best < 0 || nodes_[i].epoch > nodes_[best].epoch)) best = i;
    return best < 0 ? 0 : best;
}
std::string ShowSyncSim::activeId() const { return nodes_[activeIdx()].id; }
bool ShowSyncSim::inSync() const {
    return nodes_[0].alive && nodes_[1].alive &&
           nodes_[0].show == nodes_[1].show && !dirty_ && queue_.empty();
}
int ShowSyncSim::divergenceFields() const {
    return diffStates(nodes_[activeIdx()].show, nodes_[standbyIdx()].show).fieldCount;
}
long ShowSyncSim::stat(const std::string& k) const {
    auto it = stats_.find(k); return it == stats_.end() ? 0 : it->second;
}
void ShowSyncSim::log(const std::string& kind, const std::string& msg) {
    char buf[32]; std::snprintf(buf, sizeof buf, "%.0f", now_);
    events_.push_back(std::string(buf) + "|" + kind + "|" + msg);
    if (events_.size() > 40) events_.erase(events_.begin());
}
void ShowSyncSim::refreshLook() {
    int a = activeIdx();
    // Virtual output follows the active owner; while held (takeover) it
    // stays on the last synced look until the new active edits.
    lookHash_ = held_ ? heldLookHash_ : nodes_[a].show.lookHash();
}

bool ShowSyncSim::editActive(ShowState next) {
    int a = activeIdx();
    if (!nodes_[a].alive || nodes_[a].role != "active") {
        error_ = "no active node to edit"; return false;
    }
    undo_.push_back(nodes_[a].show);
    if (undo_.size() > 32) undo_.erase(undo_.begin());
    nodes_[a].show = next; nodes_[a].edits++;
    dirty_ = true; held_ = false;  // new active drives the look again
    refreshLook(); error_.clear(); return true;
}
bool ShowSyncSim::goNextCue() {
    ShowState s = nodes_[activeIdx()].show;
    s.cueIndex = s.nextCueIndex; s.cueNumberX100 += 100;
    s.nextCueIndex++; s.cueProgress = 0;
    return editActive(s);
}
bool ShowSyncSim::setCue(int index, int numberX100) {
    if (index < 0 || index > 9999 || numberX100 < 0) {
        error_ = "cue out of range"; return false;
    }
    ShowState s = nodes_[activeIdx()].show;
    s.cueIndex = index; s.cueNumberX100 = numberX100;
    s.nextCueIndex = index + 1;
    return editActive(s);
}
bool ShowSyncSim::setExecutor(int idx, int permille) {
    if (idx < 0 || idx > 7) { error_ = "executor index out of range"; return false; }
    ShowState s = nodes_[activeIdx()].show;
    s.executors[idx] = clampi(permille, 0, 1000);
    return editActive(s);
}
bool ShowSyncSim::editNodeExecutor(const std::string& id, int idx, int permille) {
    if (idx < 0 || idx > 7) { error_ = "executor index out of range"; return false; }
    for (auto& n : nodes_) if (n.id == id) {
        if (!n.alive || n.role != "active") {
            error_ = id + " is not active (fenced/standby edits rejected)";
            return false;
        }
        n.show.executors[idx] = clampi(permille, 0, 1000);
        n.edits++; dirty_ = true; refreshLook(); return true;
    }
    error_ = "unknown node " + id; return false;
}
bool ShowSyncSim::setGrandMaster(int permille) {
    ShowState s = nodes_[activeIdx()].show;
    s.grandMaster = clampi(permille, 0, 1000);
    return editActive(s);
}
bool ShowSyncSim::setBlackout(bool on) {
    ShowState s = nodes_[activeIdx()].show; s.blackout = on;
    return editActive(s);
}
bool ShowSyncSim::programmerSet(int fixture, int attr, int permille) {
    if (fixture < 1 || fixture > 9999 || attr < 0 || attr > 255) {
        error_ = "programmer fixture/attr out of range"; return false;
    }
    ShowState s = nodes_[activeIdx()].show;
    s.programmer.erase(std::remove_if(s.programmer.begin(), s.programmer.end(),
        [&](const ProgEntry& p) { return p.fixture == fixture && p.attr == attr; }),
        s.programmer.end());
    if (permille >= 0) s.programmer.push_back({fixture, attr, clampi(permille, 0, 1000)});
    std::sort(s.programmer.begin(), s.programmer.end(),
              [](const ProgEntry& a, const ProgEntry& b) {
                  return a.fixture != b.fixture ? a.fixture < b.fixture : a.attr < b.attr; });
    return editActive(s);
}
bool ShowSyncSim::undoEdit() {
    if (undo_.empty()) { error_ = "nothing to undo"; return false; }
    int a = activeIdx();
    if (!nodes_[a].alive || nodes_[a].role != "active") {
        error_ = "no active node"; return false;
    }
    nodes_[a].show = undo_.back(); undo_.pop_back();
    nodes_[a].edits++; dirty_ = true; held_ = false; refreshLook();
    return true;
}

bool ShowSyncSim::injectFault(LinkFault f) {
    fault_ = f;
    log("fault", std::string("SIM link fault injected: ") +
        (f == LinkFault::Down ? "partition/down" : f == LinkFault::Loss ? "loss (drop 1/3)"
         : f == LinkFault::Latency ? "latency 400ms" : f == LinkFault::Corrupt
         ? "corruption (1/2 checksums)" : "none"));
    return true;
}
bool ShowSyncSim::healLink() {
    fault_ = LinkFault::Up;
    log("heal", "SIM link healed; epoch fencing + resync follow");
    return true;
}
bool ShowSyncSim::crashPrimary() {
    int a = activeIdx();
    if (!nodes_[a].alive) { error_ = "active already crashed"; return false; }
    nodes_[a].alive = false; nodes_[a].role = "crashed";
    log("crash", nodes_[a].id + " crashed (SIM); backup holds last look");
    bump("crashes");
    return true;
}
bool ShowSyncSim::restartCrashed() {
    for (auto& n : nodes_) if (!n.alive) {
        n.alive = true; n.role = "standby";
        n.epoch = nodes_[activeIdx()].epoch;
        standbyNeedsSnapshot_ = true; dirty_ = true;
        log("restart", n.id + " restarted as standby; snapshot resync queued");
        return true;
    }
    error_ = "no crashed node"; return false;
}
bool ShowSyncSim::manualTakeover() {
    int s = standbyIdx();
    if (!nodes_[s].alive || nodes_[s].role != "standby") {
        error_ = "standby not eligible for takeover"; return false;
    }
    promote(s, "manual takeover");
    return true;
}
void ShowSyncSim::promote(int idx, const std::string& why) {
    uint32_t before = nodes_[idx].show.lookHash();
    nodes_[idx].epoch = std::max(nodes_[0].epoch, nodes_[1].epoch) + 1;
    nodes_[idx].role = "active";
    // Declared switchover: hold last synced look, no blackout glitch in
    // the virtual output (unless blackout was already the look).
    held_ = true; heldLookHash_ = before;
    if (before != nodes_[idx].show.lookHash()) bump("glitches");
    syncSeq_ = nodes_[idx].lastSyncSeq;  // continue sequence space
    lastSent_ = nodes_[idx].show;
    standbyNeedsSnapshot_ = true; dirty_ = true;
    lastActiveHeartbeatRx_ = now_;
    bump("takeovers");
    log("takeover", nodes_[idx].id + " promoted epoch " +
        std::to_string(nodes_[idx].epoch) + " (" + why +
        "); holding last look, no blackout glitch (virtual)");
    refreshLook();
}
void ShowSyncSim::stepDown(int idx, int newEpoch, const std::string& why) {
    if (nodes_[idx].role == "active") {
        bump("splitBrainResolved");
        log("fence", nodes_[idx].id + " fenced/stepped down (" + why +
            "); divergent local state discarded on resync");
    }
    nodes_[idx].role = "standby"; nodes_[idx].epoch = newEpoch;
    standbyNeedsSnapshot_ = true; dirty_ = true;
}

void ShowSyncSim::sendPacket(Packet p) {
    packetCounter_++; bump("packetsSent");
    if (fault_ == LinkFault::Down) { bump("droppedPartition"); return; }
    if (fault_ == LinkFault::Loss && packetCounter_ % 3 == 0) {
        bump("droppedLoss"); return;
    }
    double latency = fault_ == LinkFault::Latency ? 400 : kBaseLatencyMs;
    p.deliverAt = now_ + latency;
    if (fault_ == LinkFault::Corrupt && packetCounter_ % 2 == 0)
        p.checksum ^= 0x5a5a5a5au;  // simulated corruption on the wire
    queue_.push_back(p);
    std::sort(queue_.begin(), queue_.end(),
              [](const Packet& a, const Packet& b) {
                  return a.deliverAt != b.deliverAt ? a.deliverAt < b.deliverAt
                                                    : a.seq < b.seq; });
}

void ShowSyncSim::applySyncPacket(NodeState& n, const Packet& p) {
    if (p.kind == 1) {  // snapshot resets sequence space
        n.show = p.snapshot; n.lastSyncSeq = p.seq;
        reorder_.clear(); gapSince_ = -1; bump("snapshotsApplied");
    } else {            // delta
        applyDelta(n.show, p.delta); n.lastSyncSeq = p.seq;
        bump("deltasApplied");
    }
    // Drain reorder buffer in sequence.
    while (reorder_.count(n.lastSyncSeq + 1)) {
        Packet q = reorder_[n.lastSyncSeq + 1];
        reorder_.erase(n.lastSyncSeq + 1);
        applyDelta(n.show, q.delta); n.lastSyncSeq = q.seq;
        bump("deltasApplied");
    }
    if (reorder_.empty()) gapSince_ = -1;
}

void ShowSyncSim::deliver(const Packet& p) {
    NodeState& rx = nodes_[p.to];
    if (!rx.alive) { bump("droppedDead"); return; }
    uint32_t expect = p.kind == 0 ? fnv("hb" + std::to_string(p.epoch))
                    : p.kind == 1 ? p.snapshot.checksum()
                    : fnv(p.delta.values.canonical() + std::to_string(p.baseSeq));
    if (expect != p.checksum) {
        bump("corruptDropped");
        log("corrupt", "checksum mismatch dropped (seq " +
            std::to_string(p.seq) + "); gap/resync will recover");
        return;
    }
    bump("packetsDelivered");
    if (p.epoch < rx.epoch) {  // fencing: stale-epoch sender rejected
        bump("fencedPackets");
        log("fence", "stale epoch " + std::to_string(p.epoch) +
            " packet from " + nodes_[p.from].id + " rejected by " + rx.id);
        return;
    }
    if (p.epoch > rx.epoch) stepDown(p.to, p.epoch, "higher epoch seen");
    if (p.kind == 0) {  // heartbeat
        if (nodes_[p.from].role == "active" && rx.role == "standby")
            lastActiveHeartbeatRx_ = now_;
        if (rx.role == "active" && nodes_[p.from].role == "active" &&
            p.epoch == rx.epoch && p.from > p.to)  // tie-break: lower idx
            stepDown(p.to, p.epoch, "equal-epoch tie-break");
        return;
    }
    // Sync packet: only standby applies; active ignores (fenced sender
    // already handled by epoch check above).
    if (rx.role != "standby") { bump("syncIgnoredNotStandby"); return; }
    lastActiveHeartbeatRx_ = now_;
    if (p.kind == 1) { applySyncPacket(rx, p); return; }
    if (p.seq <= rx.lastSyncSeq) { bump("duplicates"); return; }
    if (p.seq == rx.lastSyncSeq + 1 && p.baseSeq == rx.lastSyncSeq) {
        applySyncPacket(rx, p);
    } else {  // gap / out-of-order: buffer, resync after timeout
        reorder_[p.seq] = p; bump("gaps");
        if (gapSince_ < 0) gapSince_ = now_;
    }
}

bool ShowSyncSim::tick(double dtMs) {
    if (!(dtMs >= 0) || dtMs > 60000) { error_ = "tick dt out of range"; return false; }
    double target = now_ + dtMs;
    while (now_ < target) {
        now_ = std::min(target, now_ + 1.0);  // 1ms deterministic steps
        // Deliver due packets.
        std::vector<Packet> due;
        queue_.erase(std::remove_if(queue_.begin(), queue_.end(),
            [&](const Packet& p) {
                if (p.deliverAt <= now_) { due.push_back(p); return true; }
                return false; }), queue_.end());
        for (auto& p : due) deliver(p);
        int a = activeIdx(), s = standbyIdx();
        // Heartbeats both ways (presence + epoch fencing on heal).
        if (now_ - lastHeartbeatSent_ >= kHeartbeatMs) {
            lastHeartbeatSent_ = now_;
            for (int i = 0; i < 2; i++) if (nodes_[i].alive) {
                Packet p; p.from = i; p.to = 1 - i; p.kind = 0;
                p.epoch = nodes_[i].epoch;
                p.checksum = fnv("hb" + std::to_string(p.epoch));
                sendPacket(p);
            }
        }
        // Idle divergence (snapshot/delta lost, no further edits):
        // periodic snapshot resync once the queue has drained.
        if (nodes_[s].alive && nodes_[s].role == "standby" && queue_.empty() &&
            !(nodes_[a].show == nodes_[s].show) &&
            now_ - lastSyncSent_ > 1000 && fault_ == LinkFault::Up) {
            standbyNeedsSnapshot_ = true; dirty_ = true; bump("resyncs");
            log("resync", "idle divergence detected; snapshot resync");
        }
        // Sync: snapshot when standby needs it, else delta when dirty.
        if (nodes_[a].alive && nodes_[a].role == "active" &&
            now_ - lastSyncSent_ >= kSyncThrottleMs &&
            (standbyNeedsSnapshot_ || dirty_)) {
            lastSyncSent_ = now_;
            Packet p; p.from = a; p.to = s; p.epoch = nodes_[a].epoch;
            p.seq = ++syncSeq_;
            if (standbyNeedsSnapshot_) {
                p.kind = 1; p.snapshot = nodes_[a].show;
                p.checksum = p.snapshot.checksum();
                standbyNeedsSnapshot_ = false; bump("snapshotsSent");
            } else {
                p.kind = 2; p.baseSeq = syncSeq_ - 1;
                p.delta = diffStates(lastSent_, nodes_[a].show);
                p.checksum = fnv(p.delta.values.canonical() +
                                 std::to_string(p.baseSeq));
                bump("deltasSent");
                bump("deltaFields", p.delta.fieldCount);
            }
            lastSent_ = nodes_[a].show; dirty_ = false;
            bump("syncBytesApprox", (long)nodes_[a].show.canonical().size());
            sendPacket(p);
        }
        // Gap timeout -> snapshot resync request.
        if (gapSince_ >= 0 && now_ - gapSince_ > kGapTimeoutMs) {
            gapSince_ = -1; standbyNeedsSnapshot_ = true; dirty_ = true;
            bump("resyncs");
            log("resync", "sequence gap timeout; snapshot resync requested");
        }
        // Takeover: standby lost active heartbeat beyond timeout.
        if (nodes_[s].alive && nodes_[s].role == "standby" &&
            now_ - lastActiveHeartbeatRx_ > kTakeoverTimeoutMs &&
            now_ > kTakeoverTimeoutMs) {
            bool otherActiveAlive = nodes_[a].alive && nodes_[a].role == "active";
            if (otherActiveAlive) bump("splitBrainEvents");  // partition
            promote(s, otherActiveAlive ? "heartbeat timeout (partition?)"
                                        : "primary loss");
        }
        refreshLook();
    }
    error_.clear(); return true;
}

std::string ShowSyncSim::explain() const {
    int a = activeIdx();
    return "active=" + nodes_[a].id + " epoch=" + std::to_string(nodes_[a].epoch) +
           " inSync=" + (inSync() ? "yes" : "no") +
           " divergenceFields=" + std::to_string(divergenceFields()) +
           " switchover=hold-last-look timeout=750ms (SIM loopback, no LAN)";
}

std::string ShowSyncSim::save() const {
    const ShowState& s = nodes_[activeIdx()].show;
    char buf[1024];
    std::snprintf(buf, sizeof buf,
        "{\"kind\":\"lumen-showsync\",\"epoch\":%d,\"seq\":%ld,\"cueListId\":%d,"
        "\"cueIndex\":%d,\"cueNumberX100\":%d,\"nextCueIndex\":%d,\"flashMask\":%d,"
        "\"grandMaster\":%d,\"blackout\":%d,\"executors\":[%d,%d,%d,%d,%d,%d,%d,%d],"
        "\"programmer\":\"",
        nodes_[activeIdx()].epoch, syncSeq_, s.cueListId, s.cueIndex,
        s.cueNumberX100, s.nextCueIndex, s.flashMask, s.grandMaster,
        s.blackout ? 1 : 0, s.executors[0], s.executors[1], s.executors[2],
        s.executors[3], s.executors[4], s.executors[5], s.executors[6],
        s.executors[7]);
    std::string out = buf;
    for (auto& p : s.programmer)
        out += std::to_string(p.fixture) + ":" + std::to_string(p.attr) + ":" +
               std::to_string(p.value) + ";";
    out += "\"}";
    return out;
}
namespace {
bool jsonInt(const std::string& j, const char* key, long& v) {
    std::string pat = std::string("\"") + key + "\":";
    size_t pos = j.find(pat);
    if (pos == std::string::npos) return false;
    v = std::strtol(j.c_str() + pos + pat.size(), nullptr, 10);
    return true;
}
}  // namespace
bool ShowSyncSim::load(const std::string& j) {
    long v;
    if (j.find("lumen-showsync") == std::string::npos) {
        error_ = "not a showsync save"; return false;
    }
    ShowState s;
    if (jsonInt(j, "cueListId", v)) s.cueListId = (int)v;
    if (jsonInt(j, "cueIndex", v)) s.cueIndex = (int)v;
    if (jsonInt(j, "cueNumberX100", v)) s.cueNumberX100 = (int)v;
    if (jsonInt(j, "nextCueIndex", v)) s.nextCueIndex = (int)v;
    if (jsonInt(j, "flashMask", v)) s.flashMask = (int)v;
    if (jsonInt(j, "grandMaster", v)) s.grandMaster = clampi((int)v, 0, 1000);
    if (jsonInt(j, "blackout", v)) s.blackout = v != 0;
    size_t ep = j.find("\"executors\":[");
    if (ep != std::string::npos) {
        const char* p = j.c_str() + ep + 13;
        for (int i = 0; i < 8; i++) {
            s.executors[i] = clampi((int)std::strtol(p, const_cast<char**>(&p), 10), 0, 1000);
            if (*p == ',') p++;
        }
    }
    size_t pp = j.find("\"programmer\":\"");
    if (pp != std::string::npos) {
        std::string body = j.substr(pp + 14, j.find('"', pp + 14) - pp - 14);
        size_t at = 0;
        while (at < body.size()) {
            size_t semi = body.find(';', at);
            std::string tok = body.substr(at, semi - at);
            int f, at2, val;
            if (std::sscanf(tok.c_str(), "%d:%d:%d", &f, &at2, &val) == 3)
                s.programmer.push_back({f, at2, clampi(val, 0, 1000)});
            if (semi == std::string::npos) break;
            at = semi + 1;
        }
    }
    int a = activeIdx();
    nodes_[a].show = s; nodes_[a].alive = true; nodes_[a].role = "active";
    if (jsonInt(j, "epoch", v)) nodes_[a].epoch = std::max(1, (int)v);
    if (jsonInt(j, "seq", v)) syncSeq_ = v;
    standbyNeedsSnapshot_ = true; dirty_ = true; held_ = false;
    lastActiveHeartbeatRx_ = now_;
    refreshLook(); error_.clear();
    log("load", "show state loaded on " + nodes_[a].id + "; resync queued");
    return true;
}

std::string ShowSyncSim::stateJson() const {
    int a = activeIdx();
    std::string out = "{\"simulated\":true,\"virtualOnly\":true,\"network\":false,"
        "\"physicalOutput\":false,\"label\":\"SIM loopback in-memory, no LAN\",";
    char buf[1024];
    std::snprintf(buf, sizeof buf,
        "\"nowMs\":%.0f,\"activeId\":\"%s\",\"epoch\":%d,\"inSync\":%s,"
        "\"divergenceFields\":%d,\"syncSeq\":%ld,\"heldLook\":%s,"
        "\"lookHash\":%u,\"fault\":\"%s\",\"heartbeatAgeMs\":%.0f,"
        "\"takeoverTimeoutMs\":750,\"switchover\":\"hold-last-look\","
        "\"explain\":\"%s\",\"nodes\":[",
        now_, nodes_[a].id.c_str(), nodes_[a].epoch, inSync() ? "true" : "false",
        divergenceFields(), syncSeq_, held_ ? "true" : "false", lookHash_,
        fault_ == LinkFault::Down ? "partition" : fault_ == LinkFault::Loss ? "loss"
        : fault_ == LinkFault::Latency ? "latency" : fault_ == LinkFault::Corrupt
        ? "corrupt" : "none",
        now_ - lastActiveHeartbeatRx_, esc(explain()).c_str());
    out += buf;
    for (int i = 0; i < 2; i++) {
        const NodeState& n = nodes_[i];
        std::snprintf(buf, sizeof buf,
            "%s{\"id\":\"%s\",\"role\":\"%s\",\"alive\":%s,\"epoch\":%d,"
            "\"cueIndex\":%d,\"cueNumber\":%.2f,\"grandMaster\":%d,"
            "\"blackout\":%s,\"lastSyncSeq\":%ld,\"edits\":%ld,"
            "\"checksum\":%u,\"lookHash\":%u,\"executors\":[%d,%d,%d,%d,%d,%d,%d,%d],"
            "\"programmerCount\":%zu}",
            i ? "," : "", n.id.c_str(), n.role.c_str(),
            n.alive ? "true" : "false", n.epoch, n.show.cueIndex,
            n.show.cueNumberX100 / 100.0, n.show.grandMaster,
            n.show.blackout ? "true" : "false", n.lastSyncSeq, n.edits,
            n.show.checksum(), n.show.lookHash(),
            n.show.executors[0], n.show.executors[1], n.show.executors[2],
            n.show.executors[3], n.show.executors[4], n.show.executors[5],
            n.show.executors[6], n.show.executors[7], n.show.programmer.size());
        out += buf;
    }
    out += "],\"stats\":{";
    bool first = true;
    for (auto& [k, v] : stats_) {
        out += (first ? "" : ",") + std::string("\"") + k + "\":" + std::to_string(v);
        first = false;
    }
    out += "},\"events\":[";
    for (size_t i = 0; i < events_.size(); i++) {
        // events stored "t|kind|msg"
        const std::string& e = events_[i];
        size_t p1 = e.find('|'), p2 = e.find('|', p1 + 1);
        out += (i ? "," : "") + std::string("{\"tMs\":") + e.substr(0, p1) +
               ",\"kind\":\"" + esc(e.substr(p1 + 1, p2 - p1 - 1)) +
               "\",\"message\":\"" + esc(e.substr(p2 + 1)) + "\"}";
    }
    out += "]}";
    return out;
}

}  // namespace lumen::showsync

namespace {
using lumen::showsync::ShowSyncSim;
struct Holder { ShowSyncSim sim; std::string buf; };
Holder* H(void* h) { return static_cast<Holder*>(h); }
}  // namespace
extern "C" {
void* lumen_showsync_create_demo() { return new Holder(); }
void lumen_showsync_destroy(void* h) { delete H(h); }
const char* lumen_showsync_state_json(void* h) {
    if (!h) return "{}"; H(h)->buf = H(h)->sim.stateJson(); return H(h)->buf.c_str();
}
const char* lumen_showsync_last_error(void* h) {
    if (!h) return ""; H(h)->buf = H(h)->sim.lastError(); return H(h)->buf.c_str();
}
const char* lumen_showsync_save(void* h) {
    if (!h) return ""; H(h)->buf = H(h)->sim.save(); return H(h)->buf.c_str();
}
int lumen_showsync_load(void* h, const char* j) {
    return h && j && H(h)->sim.load(j) ? 1 : 0;
}
int lumen_showsync_tick(void* h, double dt) { return h && H(h)->sim.tick(dt); }
int lumen_showsync_go_next(void* h) { return h && H(h)->sim.goNextCue(); }
int lumen_showsync_set_executor(void* h, int i, int v) {
    return h && H(h)->sim.setExecutor(i, v);
}
int lumen_showsync_set_grand_master(void* h, int v) {
    return h && H(h)->sim.setGrandMaster(v);
}
int lumen_showsync_set_blackout(void* h, int on) {
    return h && H(h)->sim.setBlackout(on != 0);
}
int lumen_showsync_programmer_demo(void* h) {
    if (!h) return 0;
    auto& s = H(h)->sim;
    return s.programmerSet(3, 0, 900) && s.programmerSet(1, 1, 250);
}
int lumen_showsync_undo(void* h) { return h && H(h)->sim.undoEdit(); }
int lumen_showsync_inject_fault(void* h, int f) {
    return h && f >= 0 && f <= 4 &&
           H(h)->sim.injectFault(static_cast<lumen::showsync::LinkFault>(f));
}
int lumen_showsync_heal(void* h) { return h && H(h)->sim.healLink(); }
int lumen_showsync_crash_primary(void* h) { return h && H(h)->sim.crashPrimary(); }
int lumen_showsync_restart(void* h) { return h && H(h)->sim.restartCrashed(); }
int lumen_showsync_manual_takeover(void* h) {
    return h && H(h)->sim.manualTakeover();
}
}
