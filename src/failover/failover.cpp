// S39.21 A/B failover — virtual adapters only, no output path (see header).
#include "lumen/failover/failover.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <utility>

namespace lumen::failover {
namespace {
bool finite(double v) { return std::isfinite(v); }
double wrapPhase(double ms, double period) {
    double p = std::fmod(ms, period);
    if (p > period / 2) p -= period;
    if (p < -period / 2) p += period;
    return p;
}
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (static_cast<unsigned char>(c) < 0x20) o += ' ';
        else o += c;
    }
    return o;
}
std::string num(double v) {
    if (!finite(v)) return "0";
    char b[64]; std::snprintf(b, sizeof b, "%.4g", v); return b;
}
// Minimal JSON value parser for persistence (validate-then-commit).
struct JVal {
    enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
    bool b = false; double n = 0; std::string s;
    std::vector<JVal> a; std::map<std::string, JVal> o;
    const JVal* get(const char* k) const {
        if (t != Obj) return nullptr;
        auto it = o.find(k); return it == o.end() ? nullptr : &it->second;
    }
};
struct Parser {
    const char* p; const char* e; bool ok = true;
    void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r')) ++p; }
    JVal value(int depth = 0) {
        ws(); JVal v;
        if (depth > 32 || p >= e) { ok = false; return v; }
        if (*p == '{') { v.t = JVal::Obj; ++p; ws();
            if (p < e && *p == '}') { ++p; return v; }
            while (ok) { ws(); auto k = value(depth + 1);
                if (k.t != JVal::Str) { ok = false; break; }
                ws(); if (p >= e || *p != ':') { ok = false; break; } ++p;
                v.o[k.s] = value(depth + 1); ws();
                if (p < e && *p == ',') { ++p; continue; }
                if (p < e && *p == '}') { ++p; break; }
                ok = false; }
            return v; }
        if (*p == '[') { v.t = JVal::Arr; ++p; ws();
            if (p < e && *p == ']') { ++p; return v; }
            while (ok) { v.a.push_back(value(depth + 1)); ws();
                if (p < e && *p == ',') { ++p; continue; }
                if (p < e && *p == ']') { ++p; break; }
                ok = false; }
            return v; }
        if (*p == '"') { v.t = JVal::Str; ++p;
            while (p < e && *p != '"') {
                if (*p == '\\' && p + 1 < e) { ++p;
                    v.s += (*p == 'n' ? '\n' : *p == 't' ? '\t' : *p); }
                else v.s += *p;
                ++p; }
            if (p >= e) ok = false; else ++p;
            return v; }
        if (e - p >= 4 && std::string(p, p + 4) == "true") { v.t = JVal::Bool; v.b = true; p += 4; return v; }
        if (e - p >= 5 && std::string(p, p + 5) == "false") { v.t = JVal::Bool; p += 5; return v; }
        if (e - p >= 4 && std::string(p, p + 4) == "null") { p += 4; return v; }
        char* end = nullptr; v.n = std::strtod(p, &end);
        if (end == p) { ok = false; return v; }
        v.t = JVal::Num; p = end; return v;
    }
};
bool getNum(const JVal& o, const char* k, double& out) {
    const JVal* v = o.get(k);
    if (!v || v->t != JVal::Num || !finite(v->n)) return false;
    out = v->n; return true;
}
bool getBool(const JVal& o, const char* k, bool& out) {
    const JVal* v = o.get(k);
    if (!v || v->t != JVal::Bool) return false;
    out = v->b; return true;
}
bool getStr(const JVal& o, const char* k, std::string& out) {
    const JVal* v = o.get(k);
    if (!v || v->t != JVal::Str) return false;
    out = v->s; return true;
}
}  // namespace

const char* toString(Role r) {
    return r == Role::Primary ? "primary" : r == Role::Backup ? "backup" : "standby";
}
const char* toString(Fault f) {
    switch (f) {
        case Fault::HeartbeatLoss: return "heartbeat-loss";
        case Fault::FrameStall: return "frame-stall";
        case Fault::ChecksumCorrupt: return "checksum-corrupt";
        default: return "none";
    }
}
const char* toString(State s) {
    switch (s) {
        case State::Normal: return "normal";
        case State::FailedOver: return "failed-over";
        case State::HoldOff: return "hold-off-blackout";
        default: return "blackout";
    }
}

Failover Failover::demo() {
    Failover f;
    f.registerAdapter("A", "Virtual adapter A", {1, 2, 3, 4});
    f.registerAdapter("B", "Virtual adapter B", {1, 2, 3, 4});
    f.setRoles("A", "B");
    f.setSimParams("A", 1.8, 12, 0.4);
    f.setSimParams("B", 2.3, -18, -0.9);
    f.tickSimulation(0);  // first heartbeat+frame, outputs still OFF
    return f;
}

Adapter* Failover::find(const std::string& id) {
    for (auto& a : adapters_) if (a.id == id) return &a;
    return nullptr;
}
const Adapter* Failover::find(const std::string& id) const {
    for (auto& a : adapters_) if (a.id == id) return &a;
    return nullptr;
}
void Failover::log(double t, std::string kind, std::string msg) {
    events_.push_back({t, std::move(kind), std::move(msg)});
    if (events_.size() > 200) events_.erase(events_.begin(),
                                            events_.begin() + (events_.size() - 200));
}

bool Failover::registerAdapter(const std::string& id, const std::string& name,
                               std::vector<int> universes) {
    if (id.empty() || id.size() > 32 || name.empty()) return fail("invalid adapter id/name");
    if (find(id)) return fail("duplicate adapter id: " + id);
    if (adapters_.size() >= 8) return fail("adapter registry full (8)");
    if (universes.empty() || universes.size() > 64) return fail("universes must be 1..64");
    for (int u : universes) if (u < 1 || u > 63999) return fail("universe out of range");
    std::sort(universes.begin(), universes.end());
    if (std::adjacent_find(universes.begin(), universes.end()) != universes.end())
        return fail("duplicate universe mapping");
    Adapter a; a.id = id; a.name = name; a.universes = std::move(universes);
    adapters_.push_back(std::move(a));
    log(nowMs_, "registry", "virtual adapter " + id + " registered (output OFF)");
    return true;
}

bool Failover::setRoles(const std::string& primary, const std::string& backup) {
    if (primary == backup || !find(primary) || !find(backup))
        return fail("primary/backup must be distinct registered adapters");
    primaryId_ = primary; backupId_ = backup;
    for (auto& a : adapters_)
        a.role = a.id == primary ? Role::Primary
               : a.id == backup ? Role::Backup : Role::Standby;
    if (activeId_.empty()) activeId_ = primary;
    log(nowMs_, "roles", "primary=" + primary + " backup=" + backup);
    return true;
}

bool Failover::setOutputEnabled(const std::string& id, bool on) {
    Adapter* a = find(id);
    if (!a) return fail("unknown adapter: " + id);
    a->outputEnabled = on;  // explicit operator action; virtual frame only
    log(nowMs_, "output", "virtual output " + id + (on ? " ENABLED (explicit)" : " disabled"));
    return true;
}

bool Failover::setConfig(const Config& c) {
    if (!finite(c.framePeriodMs) || c.framePeriodMs < 5 || c.framePeriodMs > 1000 ||
        !finite(c.heartbeatTimeoutMs) || c.heartbeatTimeoutMs < 50 ||
        c.heartbeatTimeoutMs > 10000 || !finite(c.frameStallMs) ||
        c.frameStallMs < c.framePeriodMs || c.frameStallMs > 10000 ||
        !finite(c.holdOffMs) || c.holdOffMs < 0 || c.holdOffMs > 60000 ||
        !finite(c.failbackStableMs) || c.failbackStableMs < 0 ||
        c.failbackStableMs > 300000 || c.checksumAlarmThreshold < 1 ||
        c.checksumAlarmThreshold > 100)
        return fail("config out of range");
    cfg_ = c;
    log(nowMs_, "config", "failover policy updated");
    return true;
}

bool Failover::setSimParams(const std::string& id, double latencyMs,
                            double driftPpm, double phaseMs) {
    Adapter* a = find(id);
    if (!a) return fail("unknown adapter: " + id);
    if (!finite(latencyMs) || latencyMs < 0 || latencyMs > 1000 ||
        !finite(driftPpm) || std::abs(driftPpm) > 100000 ||
        !finite(phaseMs) || std::abs(phaseMs) > 1000)
        return fail("sim params out of range");
    a->simLatencyMs = latencyMs; a->simDriftPpm = driftPpm; a->simPhaseMs = phaseMs;
    return true;
}

bool Failover::heartbeat(const std::string& id, double nowMs, double latencyMs) {
    Adapter* a = find(id);
    if (!a) return fail("unknown adapter: " + id);
    if (!finite(nowMs) || !finite(latencyMs) || latencyMs < 0)
        return fail("invalid heartbeat");
    a->lastHeartbeatMs = nowMs; ++a->heartbeats;
    a->latencyMinMs = std::min(a->latencyMinMs, latencyMs);
    a->latencyMaxMs = std::max(a->latencyMaxMs, latencyMs);
    double prev = a->latencyAvgMs;
    a->latencyAvgMs = a->heartbeats == 1 ? latencyMs
                                         : prev + (latencyMs - prev) / std::min<long>(a->heartbeats, 50);
    a->jitterMs = a->heartbeats == 1 ? 0
        : a->jitterMs * 0.9 + std::abs(latencyMs - prev) * 0.1;
    return true;
}

std::uint64_t Failover::frameChecksum(long seq) {  // splitmix64 of seq
    std::uint64_t z = static_cast<std::uint64_t>(seq) + 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

bool Failover::submitFrame(const std::string& id, long seq, std::uint64_t checksum,
                           double nowMs, double sourceTsMs) {
    Adapter* a = find(id);
    if (!a) return fail("unknown adapter: " + id);
    if (seq < 0 || !finite(nowMs) || !finite(sourceTsMs)) return fail("invalid frame");
    if (a->lastSeq >= 0 && seq > a->lastSeq && a->lastSourceTsMs >= 0) {
        double expected = (seq - a->lastSeq) * cfg_.framePeriodMs;
        double actual = sourceTsMs - a->lastSourceTsMs;
        if (expected > 0 && actual > 0) {
            double inst = (actual / expected - 1.0) * 1e6;
            a->driftPpm = a->frames <= 1 ? inst : a->driftPpm * 0.75 + inst * 0.25;
        }
    }
    a->phaseMs = wrapPhase(nowMs - sourceTsMs, cfg_.framePeriodMs);
    a->lastSeq = seq; a->lastChecksum = checksum;
    a->lastFrameMs = nowMs; a->lastSourceTsMs = sourceTsMs; ++a->frames;
    // Redundant-output comparison: same seq on primary vs backup.
    if ((id == primaryId_ || id == backupId_) && seq != lastComparedSeq_) {
        const Adapter* p = find(primaryId_);
        const Adapter* b = find(backupId_);
        if (p && b && p->lastSeq == seq && b->lastSeq == seq) {
            lastComparedSeq_ = seq;
            if (p->lastChecksum == b->lastChecksum) {
                ++matches_;
                if (consecMismatch_ > 0)
                    log(nowMs, "checksum", "A/B frame checksum match again (seq " +
                        std::to_string(seq) + ")");
                consecMismatch_ = 0; checksumAlarm_ = false;
            } else {
                ++mismatches_; ++consecMismatch_;
                log(nowMs, "checksum", "A/B checksum MISMATCH seq " +
                    std::to_string(seq) + " (" + std::to_string(consecMismatch_) +
                    " consecutive)");
                if (consecMismatch_ >= cfg_.checksumAlarmThreshold && !checksumAlarm_) {
                    checksumAlarm_ = true;
                    log(nowMs, "alarm", "redundant output checksum alarm");
                }
            }
        }
    }
    return true;
}

void Failover::doSwitch(const std::string& to, double nowMs, const char* why) {
    std::string from = activeId_;
    activeId_ = to; lastSwitchMs_ = nowMs; ++switchCount_;
    state_ = to == primaryId_ ? State::Normal : State::FailedOver;
    log(nowMs, "failover", "active " + from + " -> " + to + " (" + why + ")");
}

void Failover::evaluate(double nowMs) {
    nowMs_ = nowMs;
    for (auto& a : adapters_) {
        a.heartbeatAgeMs = a.lastHeartbeatMs < 0 ? 1e9 : nowMs - a.lastHeartbeatMs;
        a.frameAgeMs = a.lastFrameMs < 0 ? 1e9 : nowMs - a.lastFrameMs;
        a.healthy = a.heartbeatAgeMs <= cfg_.heartbeatTimeoutMs &&
                    a.frameAgeMs <= cfg_.frameStallMs;
    }
    const Adapter* prim = find(primaryId_);
    if (prim && prim->healthy) {
        if (primaryHealthySinceMs_ < 0) primaryHealthySinceMs_ = nowMs;
    } else primaryHealthySinceMs_ = -1;

    State prev = state_;
    const Adapter* act = find(activeId_);
    bool holdOff = (nowMs - lastSwitchMs_) < cfg_.holdOffMs;
    if (act && act->healthy) {
        if (activeId_ != primaryId_ && cfg_.autoFailback && prim && prim->healthy &&
            primaryHealthySinceMs_ >= 0 &&
            nowMs - primaryHealthySinceMs_ >= cfg_.failbackStableMs && !holdOff)
            doSwitch(primaryId_, nowMs, "auto-failback, primary stable");
        else
            state_ = activeId_ == primaryId_ ? State::Normal : State::FailedOver;
    } else {
        // Candidate order: backup, primary, then any healthy standby.
        std::string cand;
        for (const std::string& id : {backupId_, primaryId_}) {
            const Adapter* a = find(id);
            if (a && a->healthy && id != activeId_) { cand = id; break; }
        }
        if (cand.empty())
            for (auto& a : adapters_)
                if (a.healthy && a.id != activeId_) { cand = a.id; break; }
        if (!cand.empty() && cfg_.autoFailover && !(holdOff && switchCount_ > 0))
            doSwitch(cand, nowMs, "automatic failover");
        else if (!cand.empty() && cfg_.autoFailover)
            state_ = State::HoldOff;   // anti-flap: blackout until hold-off ends
        else
            state_ = State::Blackout;  // total loss / manual policy: fail-safe
    }
    if (state_ != prev && (state_ == State::Blackout || state_ == State::HoldOff))
        log(nowMs, "blackout", std::string("fail-safe blackout (") +
            toString(state_) + "), no stale virtual output");
    if (state_ != prev && prev == State::Blackout &&
        (state_ == State::Normal || state_ == State::FailedOver))
        log(nowMs, "recover", "virtual output path recovered on " + activeId_);
}

bool Failover::manualSwitch(const std::string& id, double nowMs) {
    Adapter* a = find(id);
    if (!a) return fail("unknown adapter: " + id);
    evaluate(nowMs);
    if (id == activeId_ && !blackout()) return fail("already active: " + id);
    if (!a->healthy) return fail("refusing manual switch to unhealthy adapter " + id);
    doSwitch(id, nowMs, "manual switch");  // operator override of hold-off
    return true;
}

bool Failover::injectFault(const std::string& id, Fault fault) {
    Adapter* a = find(id);
    if (!a) return fail("unknown adapter: " + id);
    a->fault = fault;
    log(nowMs_, "fault-sim", "SIMULATED fault on " + id + ": " + toString(fault));
    return true;
}
bool Failover::recover(const std::string& id) {
    Adapter* a = find(id);
    if (!a) return fail("unknown adapter: " + id);
    a->fault = Fault::None;
    log(nowMs_, "fault-sim", "SIMULATED fault cleared on " + id);
    return true;
}

void Failover::tickSimulation(double dtMs) {
    if (!finite(dtMs) || dtMs < 0) return;
    nowMs_ += dtMs;
    long seq = static_cast<long>(nowMs_ / cfg_.framePeriodMs);
    for (auto& a : adapters_) {
        if (a.fault != Fault::HeartbeatLoss) {
            double jitter = ((seq * 7 + (a.id.empty() ? 0 : a.id[0])) % 5) * 0.1;
            heartbeat(a.id, nowMs_, a.simLatencyMs + jitter);
        }
        if (a.fault != Fault::FrameStall && a.fault != Fault::HeartbeatLoss) {
            std::uint64_t cs = frameChecksum(seq);
            if (a.fault == Fault::ChecksumCorrupt) cs ^= 0xdeadbeefULL;
            double src = seq * cfg_.framePeriodMs * (1.0 + a.simDriftPpm / 1e6)
                         - a.simPhaseMs;
            submitFrame(a.id, seq, cs, nowMs_, src);
        }
    }
    evaluate(nowMs_);
}

double Failover::frameAlignmentMs() const {
    const Adapter* p = find(primaryId_);
    const Adapter* b = find(backupId_);
    if (!p || !b) return 0;
    return std::abs(wrapPhase(p->phaseMs - b->phaseMs, cfg_.framePeriodMs));
}
double Failover::driftDeltaPpm() const {
    const Adapter* p = find(primaryId_);
    const Adapter* b = find(backupId_);
    return (p && b) ? p->driftPpm - b->driftPpm : 0;
}
bool Failover::syncLocked() const {
    const Adapter* p = find(primaryId_);
    const Adapter* b = find(backupId_);
    return p && b && p->healthy && b->healthy &&
           frameAlignmentMs() < cfg_.framePeriodMs / 4 &&
           std::abs(driftDeltaPpm()) < 500;
}
bool Failover::outputLive() const {
    const Adapter* a = find(activeId_);
    return a && a->healthy && a->outputEnabled && !blackout();
}
std::uint64_t Failover::outputChecksum() const {
    const Adapter* a = find(activeId_);
    return outputLive() ? a->lastChecksum : 0;  // blackout/disabled => zero frame
}

std::string Failover::stateJson() const {
    std::string s = "{\"demo\":true,\"virtualOnly\":true,\"nowMs\":" + num(nowMs_) +
        ",\"state\":\"" + toString(state_) + "\",\"blackout\":" +
        (blackout() ? "true" : "false") + ",\"activeId\":\"" + esc(activeId_) +
        "\",\"primaryId\":\"" + esc(primaryId_) + "\",\"backupId\":\"" +
        esc(backupId_) + "\",\"switchCount\":" + std::to_string(switchCount_) +
        ",\"outputLive\":" + (outputLive() ? "true" : "false") +
        ",\"checksumAlarm\":" + (checksumAlarm_ ? "true" : "false") +
        ",\"checksumMatches\":" + std::to_string(matches_) +
        ",\"checksumMismatches\":" + std::to_string(mismatches_) +
        ",\"syncLocked\":" + (syncLocked() ? "true" : "false") +
        ",\"frameAlignmentMs\":" + num(frameAlignmentMs()) +
        ",\"driftDeltaPpm\":" + num(driftDeltaPpm()) +
        ",\"autoFailover\":" + (cfg_.autoFailover ? "true" : "false") +
        ",\"autoFailback\":" + (cfg_.autoFailback ? "true" : "false") +
        ",\"holdOffMs\":" + num(cfg_.holdOffMs) + ",\"adapters\":[";
    bool first = true;
    for (auto& a : adapters_) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":\"" + esc(a.id) + "\",\"name\":\"" + esc(a.name) +
             "\",\"role\":\"" + toString(a.role) + "\",\"universes\":[";
        for (size_t i = 0; i < a.universes.size(); ++i)
            s += (i ? "," : "") + std::to_string(a.universes[i]);
        s += "],\"outputEnabled\":" + std::string(a.outputEnabled ? "true" : "false") +
             ",\"healthy\":" + (a.healthy ? "true" : "false") +
             ",\"active\":" + (a.id == activeId_ ? "true" : "false") +
             ",\"fault\":\"" + toString(a.fault) + "\"" +
             ",\"heartbeatAgeMs\":" + num(std::min(a.heartbeatAgeMs, 99999.0)) +
             ",\"frameAgeMs\":" + num(std::min(a.frameAgeMs, 99999.0)) +
             ",\"latencyAvgMs\":" + num(a.latencyAvgMs) +
             ",\"jitterMs\":" + num(a.jitterMs) +
             ",\"frames\":" + std::to_string(a.frames) +
             ",\"lastSeq\":" + std::to_string(a.lastSeq) +
             ",\"driftPpm\":" + num(a.driftPpm) +
             ",\"phaseMs\":" + num(a.phaseMs) + "}";
    }
    s += "],\"events\":[";
    size_t from = events_.size() > 12 ? events_.size() - 12 : 0;
    for (size_t i = from; i < events_.size(); ++i) {
        if (i > from) s += ",";
        s += "{\"tMs\":" + num(events_[i].tMs) + ",\"kind\":\"" +
             esc(events_[i].kind) + "\",\"message\":\"" + esc(events_[i].message) + "\"}";
    }
    return s + "]}";
}

std::string Failover::saveJson() const {
    std::string s = "{\"version\":1,\"primaryId\":\"" + esc(primaryId_) +
        "\",\"backupId\":\"" + esc(backupId_) + "\",\"config\":{" +
        "\"framePeriodMs\":" + num(cfg_.framePeriodMs) +
        ",\"heartbeatTimeoutMs\":" + num(cfg_.heartbeatTimeoutMs) +
        ",\"frameStallMs\":" + num(cfg_.frameStallMs) +
        ",\"holdOffMs\":" + num(cfg_.holdOffMs) +
        ",\"failbackStableMs\":" + num(cfg_.failbackStableMs) +
        ",\"checksumAlarmThreshold\":" + std::to_string(cfg_.checksumAlarmThreshold) +
        ",\"autoFailover\":" + (cfg_.autoFailover ? "true" : "false") +
        ",\"autoFailback\":" + (cfg_.autoFailback ? "true" : "false") +
        "},\"adapters\":[";
    bool first = true;
    for (auto& a : adapters_) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":\"" + esc(a.id) + "\",\"name\":\"" + esc(a.name) +
             "\",\"universes\":[";
        for (size_t i = 0; i < a.universes.size(); ++i)
            s += (i ? "," : "") + std::to_string(a.universes[i]);
        s += "],\"simLatencyMs\":" + num(a.simLatencyMs) +
             ",\"simDriftPpm\":" + num(a.simDriftPpm) +
             ",\"simPhaseMs\":" + num(a.simPhaseMs) + "}";
    }
    return s + "]}";  // outputEnabled intentionally NOT persisted (default OFF)
}

bool Failover::loadJson(const std::string& json) {
    Parser ps{json.data(), json.data() + json.size()};
    JVal root = ps.value(); ps.ws();
    if (!ps.ok || ps.p != ps.e || root.t != JVal::Obj)
        return fail("invalid JSON");
    double version = 0;
    if (!getNum(root, "version", version) || version != 1)
        return fail("unsupported version");
    Failover tmp;  // build + validate fully, commit only on success (atomic)
    const JVal* cfg = root.get("config");
    if (!cfg || cfg->t != JVal::Obj) return fail("missing config");
    Config c; double thr = 0;
    if (!getNum(*cfg, "framePeriodMs", c.framePeriodMs) ||
        !getNum(*cfg, "heartbeatTimeoutMs", c.heartbeatTimeoutMs) ||
        !getNum(*cfg, "frameStallMs", c.frameStallMs) ||
        !getNum(*cfg, "holdOffMs", c.holdOffMs) ||
        !getNum(*cfg, "failbackStableMs", c.failbackStableMs) ||
        !getNum(*cfg, "checksumAlarmThreshold", thr) ||
        !getBool(*cfg, "autoFailover", c.autoFailover) ||
        !getBool(*cfg, "autoFailback", c.autoFailback))
        return fail("invalid config fields");
    c.checksumAlarmThreshold = static_cast<int>(thr);
    if (!tmp.setConfig(c)) return fail(tmp.lastError());
    const JVal* ads = root.get("adapters");
    if (!ads || ads->t != JVal::Arr || ads->a.size() < 2)
        return fail("need at least 2 adapters");
    for (auto& av : ads->a) {
        std::string id, name; double lat = 2, drift = 0, phase = 0;
        const JVal* uni = av.get("universes");
        if (!getStr(av, "id", id) || !getStr(av, "name", name) ||
            !uni || uni->t != JVal::Arr)
            return fail("invalid adapter entry");
        std::vector<int> universes;
        for (auto& u : uni->a) {
            if (u.t != JVal::Num) return fail("invalid universe");
            universes.push_back(static_cast<int>(u.n));
        }
        if (!tmp.registerAdapter(id, name, universes)) return fail(tmp.lastError());
        getNum(av, "simLatencyMs", lat); getNum(av, "simDriftPpm", drift);
        getNum(av, "simPhaseMs", phase);
        if (!tmp.setSimParams(id, lat, drift, phase)) return fail(tmp.lastError());
    }
    std::string prim, back;
    if (!getStr(root, "primaryId", prim) || !getStr(root, "backupId", back) ||
        !tmp.setRoles(prim, back))
        return fail("invalid primary/backup");
    tmp.log(0, "load", "configuration loaded; all virtual outputs OFF");
    *this = std::move(tmp);  // atomic commit; outputs OFF by construction
    return true;
}

}  // namespace lumen::failover

namespace {
struct Box { lumen::failover::Failover f; std::string buf; };
Box* box(void* h) { return static_cast<Box*>(h); }
const char* ret(Box* b, std::string s) { b->buf = std::move(s); return b->buf.c_str(); }
}  // namespace

extern "C" {
void* lumen_failover_create_demo() {
    auto* b = new Box(); b->f = lumen::failover::Failover::demo(); return b;
}
void lumen_failover_destroy(void* h) { delete box(h); }
const char* lumen_failover_state_json(void* h) {
    return h ? ret(box(h), box(h)->f.stateJson()) : "{}";
}
const char* lumen_failover_last_error(void* h) {
    return h ? ret(box(h), box(h)->f.lastError()) : "";
}
const char* lumen_failover_save(void* h) {
    return h ? ret(box(h), box(h)->f.saveJson()) : "";
}
int lumen_failover_load(void* h, const char* j) {
    return h && j && box(h)->f.loadJson(j);
}
int lumen_failover_tick(void* h, double dtMs) {
    if (!h || dtMs < 0) return 0;
    box(h)->f.tickSimulation(dtMs); return 1;
}
int lumen_failover_inject_fault(void* h, const char* id, int fault) {
    if (!h || !id || fault < 0 || fault > 3) return 0;
    return box(h)->f.injectFault(id, static_cast<lumen::failover::Fault>(fault));
}
int lumen_failover_recover(void* h, const char* id) {
    return h && id && box(h)->f.recover(id);
}
int lumen_failover_manual_switch(void* h, const char* id) {
    return h && id && box(h)->f.manualSwitch(id, box(h)->f.nowMs());
}
int lumen_failover_set_output(void* h, const char* id, int on) {
    return h && id && box(h)->f.setOutputEnabled(id, on != 0);
}
int lumen_failover_set_policy(void* h, int autoFailover, int autoFailback) {
    if (!h) return 0;
    auto c = box(h)->f.config();
    c.autoFailover = autoFailover != 0; c.autoFailback = autoFailback != 0;
    return box(h)->f.setConfig(c);
}
int lumen_failover_set_holdoff(void* h, double holdOffMs) {
    if (!h) return 0;
    auto c = box(h)->f.config(); c.holdOffMs = holdOffMs;
    return box(h)->f.setConfig(c);
}
}
