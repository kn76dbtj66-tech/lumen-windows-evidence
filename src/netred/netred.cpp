// S24.06 dual-network redundancy model. In-memory simulation only:
// no sockets, no NIC/switch access, no Art-Net/sACN transmit. See header.
#include "lumen/netred/netred.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <utility>

namespace lumen::netred {

const char* toString(Fault f) {
    switch (f) {
        case Fault::LinkDown: return "link-down";
        case Fault::LossBurst: return "loss-burst";
        case Fault::LatencySpike: return "latency-spike";
        case Fault::Loop: return "loop";
        case Fault::Flap: return "flap";
        default: return "none";
    }
}
const char* toString(RouteMode m) {
    switch (m) {
        case RouteMode::OnlyA: return "only-a";
        case RouteMode::OnlyB: return "only-b";
        default: return "redundant";
    }
}

NetRed::NetRed() : rng_(cfg_.seed) {
    Path a; a.id = "A"; a.name = "Rete A (SIM)";
    a.baseLatencyMs = 1.5; a.jitterMs = 0.4; a.lossPct = 0.1;
    a.nodes = {"console", "switch-a1", "node-a"};
    Path b; b.id = "B"; b.name = "Rete B (SIM)";
    b.baseLatencyMs = 3.0; b.jitterMs = 0.8; b.lossPct = 0.2;
    b.nodes = {"console", "switch-b1", "node-b"};
    paths_ = {a, b};
    routes_ = {{1, RouteMode::Redundant}, {2, RouteMode::Redundant},
               {3, RouteMode::OnlyA}, {4, RouteMode::OnlyB}};
}

NetRed NetRed::demo() { return NetRed(); }

int NetRed::idxOf(const std::string& id) const {
    for (int i = 0; i < 2; ++i) if (paths_[i].id == id) return i;
    return -1;
}
double NetRed::uniform() {
    return std::uniform_real_distribution<double>(0.0, 1.0)(rng_);
}
void NetRed::log(std::string kind, std::string msg) {
    events_.push_back({nowMs_, std::move(kind), std::move(msg)});
    if (events_.size() > 200) events_.erase(events_.begin());
}

bool NetRed::linkUp(int i) const {
    const Path& p = paths_[i];
    if (p.fault == Fault::LinkDown) return false;
    if (p.fault == Fault::Flap)  // SIM flap: 200 ms up / 200 ms down
        return std::fmod(nowMs_, 400.0) < 200.0;
    return true;
}
double NetRed::effectiveLossPct(int i) const {
    if (!linkUp(i)) return 100.0;
    if (paths_[i].fault == Fault::LossBurst) return 60.0;
    return paths_[i].lossPct;
}
std::string NetRed::linkState(int i) const {
    if (paths_[i].quarantined) return "quarantined";
    if (!linkUp(i)) return "down";
    if (paths_[i].health < 70.0) return "degraded";
    return "up";
}

bool NetRed::setPathParams(const std::string& id, double lat, double jit,
                           double loss, double cap) {
    int i = idxOf(id);
    if (i < 0) return fail("unknown path " + id);
    if (!(lat >= 0 && lat <= 1000) || !(jit >= 0 && jit <= 500) ||
        !(loss >= 0 && loss <= 100) || !(cap > 0 && cap <= 100000))
        return fail("path params out of range");
    paths_[i].baseLatencyMs = lat; paths_[i].jitterMs = jit;
    paths_[i].lossPct = loss; paths_[i].capacityMbps = cap;
    return true;
}
bool NetRed::setFault(const std::string& id, Fault f) {
    int i = idxOf(id);
    if (i < 0) return fail("unknown path " + id);
    paths_[i].fault = f;
    log("fault-sim", "SIM fault " + std::string(toString(f)) + " on path " + id);
    updateHealth(i);
    return true;
}
bool NetRed::recover(const std::string& id) {
    int i = idxOf(id);
    if (i < 0) return fail("unknown path " + id);
    paths_[i].fault = Fault::None;
    paths_[i].quarantined = false;
    if (!paths_[0].quarantined && !paths_[1].quarantined) loopAlarm_ = false;
    log("recover", "path " + id + " recovered (SIM)");
    updateHealth(i);
    return true;
}
bool NetRed::setRoute(int universe, RouteMode mode) {
    if (universe < 1 || universe > 63999) return fail("universe out of range");
    for (auto& r : routes_) if (r.universe == universe) { r.mode = mode; return true; }
    if (routes_.size() >= 64) return fail("route table full (64)");
    routes_.push_back({universe, mode});
    std::sort(routes_.begin(), routes_.end(),
              [](const Route& x, const Route& y) { return x.universe < y.universe; });
    return true;
}
bool NetRed::removeRoute(int universe) {
    auto it = std::remove_if(routes_.begin(), routes_.end(),
                             [&](const Route& r) { return r.universe == universe; });
    if (it == routes_.end()) return fail("no such route");
    routes_.erase(it, routes_.end());
    return true;
}
bool NetRed::setPolicy(bool autoPref, double hyst, double holdoff, double stable) {
    if (!(hyst >= 0 && hyst <= 100) || !(holdoff >= 0 && holdoff <= 60000) ||
        !(stable >= 0 && stable <= 60000))
        return fail("policy out of range");
    cfg_.autoPreference = autoPref; cfg_.hysteresisPts = hyst;
    cfg_.holdoffMs = holdoff; cfg_.stableMs = stable;
    return true;
}
bool NetRed::setConfig(const Config& c) {
    if (!(c.frameRateHz > 0 && c.frameRateHz <= 250) ||
        c.frameBytes < 1 || c.frameBytes > 65535 ||
        !(c.hysteresisPts >= 0 && c.hysteresisPts <= 100) ||
        !(c.holdoffMs >= 0 && c.holdoffMs <= 60000) ||
        !(c.stableMs >= 0 && c.stableMs <= 60000))
        return fail("config out of range");
    cfg_ = c; rng_.seed(cfg_.seed);
    return true;
}
bool NetRed::setPathNodes(const std::string& id,
                          const std::vector<std::string>& nodes) {
    int i = idxOf(id);
    if (i < 0) return fail("unknown path " + id);
    if (nodes.empty() || nodes.size() > 16) return fail("node chain 1..16");
    for (size_t x = 0; x < nodes.size(); ++x) {
        if (nodes[x].empty() || nodes[x].size() > 64) return fail("bad node name");
        for (size_t y = x + 1; y < nodes.size(); ++y)
            if (nodes[x] == nodes[y]) {  // static loop in model topology
                loopAlarm_ = true;
                log("loop", "topology loop: node " + nodes[x] +
                                " repeated on path " + id);
                return fail("loop: node repeated in chain");
            }
    }
    paths_[i].nodes = nodes;
    return true;
}
bool NetRed::setPreferred(const std::string& id) {
    int i = idxOf(id);
    if (i < 0) return fail("unknown path " + id);
    if (!linkUp(i) || paths_[i].quarantined)
        return fail("path " + id + " not usable (down/quarantined)");
    if (i != pref_) doSwitch(i, "manual", false);
    return true;
}

void NetRed::emitFrame(const Route& r) {
    std::uint64_t seq = ++nextSeq_[r.universe];
    int targets[2], n = 0;
    if (r.mode != RouteMode::OnlyB) targets[n++] = 0;
    if (r.mode != RouteMode::OnlyA) targets[n++] = 1;
    int inFlight = 0;
    for (int t = 0; t < n; ++t) {
        int i = targets[t];
        Path& p = paths_[i];
        ++p.sent;
        bw_[i].push_back({nowMs_, cfg_.frameBytes});
        bool lost = !linkUp(i) || p.quarantined ||
                    uniform() * 100.0 < effectiveLossPct(i);
        p.lossEma = 0.95 * p.lossEma + 0.05 * (lost ? 1.0 : 0.0);
        if (lost) { ++p.lost; updateHealth(i); continue; }
        double lat = p.baseLatencyMs +
                     (uniform() * 2.0 - 1.0) * p.jitterMs;
        if (p.fault == Fault::LatencySpike) lat += 40.0 + uniform() * 20.0;
        lat = std::max(0.05, lat);
        flights_.push_back({nowMs_ + lat, nowMs_, i, r.universe,
                            cfg_.frameBytes, seq, false});
        ++inFlight;
    }
    if (inFlight == 0) ++lostFrames_;  // lost on every routed path
}

bool NetRed::sendFrame(int universe) {
    for (const auto& r : routes_)
        if (r.universe == universe) { emitFrame(r); return true; }
    return fail("no route for universe");
}

void NetRed::deliver(const Flight& f) {
    Path& p = paths_[f.path];
    double lat = f.arrivalMs - f.sentMs;
    if (!f.loopCopy) {
        ++p.delivered;
        if (p.delivered == 1) p.latencyAvgMs = lat;
        p.jitterEmaMs = 0.9 * p.jitterEmaMs +
                        0.1 * std::abs(lat - p.latencyAvgMs);
        p.latencyAvgMs = 0.9 * p.latencyAvgMs + 0.1 * lat;
        p.latencyMinMs = std::min(p.latencyMinMs, lat);
        p.latencyMaxMs = std::max(p.latencyMaxMs, lat);
    }
    std::uint64_t key = (std::uint64_t(std::uint32_t(f.universe)) << 32) |
                        std::uint32_t(f.seq);
    if (seen_.count(key)) {  // duplicate suppression by sequence
        ++dup_; ++p.duplicates;
        if (f.loopCopy) {
            ++loopDetected_; loopAlarm_ = true;
            if (!p.quarantined) {
                p.quarantined = true;
                log("loop", "looped frame seq " + std::to_string(f.seq) +
                                " on path " + p.id + " -> quarantined");
            }
            updateHealth(f.path);
        }
        return;
    }
    seen_.insert(key); seenOrder_.push_back(key);
    while (seenOrder_.size() > 8192) {  // bounded dedupe window
        seen_.erase(seenOrder_.front()); seenOrder_.pop_front();
    }
    ++accepted_;  // first arrival wins
    auto it = lastAccepted_.find(f.universe);
    if (it != lastAccepted_.end() && f.seq > it->second + 1)
        gaps_ += long(f.seq - it->second - 1);
    if (it == lastAccepted_.end() || f.seq > it->second)
        lastAccepted_[f.universe] = f.seq;
    if (p.fault == Fault::Loop && !f.loopCopy)  // SIM loop returns a copy
        flights_.push_back({f.arrivalMs + 30.0, f.sentMs, f.path,
                            f.universe, f.bytes, f.seq, true});
    updateHealth(f.path);
}

void NetRed::updateHealth(int i) {
    Path& p = paths_[i];
    if (!linkUp(i)) { p.health = 0; return; }
    double h = 100.0 - std::min(60.0, p.lossEma * 120.0) -
               std::min(25.0, std::max(0.0, p.latencyAvgMs - 5.0) * 0.8) -
               std::min(15.0, p.jitterEmaMs * 1.5);
    if (p.fault == Fault::LossBurst) h = std::min(h, 45.0);
    if (p.fault == Fault::LatencySpike) h = std::min(h, 55.0);
    if (p.quarantined) h = std::min(h, 10.0);
    p.health = std::clamp(h, 0.0, 100.0);
}

void NetRed::doSwitch(int to, const char* why, bool hard) {
    log(hard ? "failover" : "preference",
        std::string(why) + ": preferred " + paths_[pref_].id + " -> " +
            paths_[to].id);
    pref_ = to; ++switches_; if (hard) ++failovers_;
    lastSwitchMs_ = nowMs_; candidate_ = -1; candidateSinceMs_ = -1;
}

void NetRed::evaluatePreference() {
    for (int i = 0; i < 2; ++i) updateHealth(i);
    if (!cfg_.autoPreference) return;
    int cur = pref_, other = 1 - pref_;
    bool curBad = !linkUp(cur) || paths_[cur].quarantined;
    bool otherOk = linkUp(other) && !paths_[other].quarantined;
    if (curBad && otherOk) { doSwitch(other, "hard failover", true); return; }
    if (!otherOk) { candidate_ = -1; return; }
    if (paths_[other].health > paths_[cur].health + cfg_.hysteresisPts) {
        if (candidate_ != other) { candidate_ = other; candidateSinceMs_ = nowMs_; }
        if (nowMs_ - candidateSinceMs_ >= cfg_.stableMs &&
            nowMs_ - lastSwitchMs_ >= cfg_.holdoffMs)
            doSwitch(other, "health preference", false);
    } else {
        candidate_ = -1; candidateSinceMs_ = -1;
    }
}

void NetRed::tick(double dtMs) {
    if (!(dtMs > 0) || dtMs > 60000) return;
    double target = nowMs_ + dtMs;
    double period = 1000.0 / cfg_.frameRateHz;
    while (nowMs_ < target) {  // step at frame period for honest timing
        double step = std::min(period - genAccMs_, target - nowMs_);
        nowMs_ += step; genAccMs_ += step;
        if (genAccMs_ >= period - 1e-9) {
            genAccMs_ = 0;
            for (const auto& r : routes_) emitFrame(r);
        }
        std::vector<Flight> due, rest;
        for (auto& f : flights_)
            (f.arrivalMs <= nowMs_ ? due : rest).push_back(f);
        flights_ = rest;
        std::sort(due.begin(), due.end(), [](const Flight& x, const Flight& y) {
            return x.arrivalMs != y.arrivalMs ? x.arrivalMs < y.arrivalMs
                                              : x.path < y.path;
        });
        for (const auto& f : due) deliver(f);
        evaluatePreference();
    }
    for (int i = 0; i < 2; ++i) {  // bandwidth: bytes sent in last 1 s
        while (!bw_[i].empty() && bw_[i].front().first < nowMs_ - 1000.0)
            bw_[i].pop_front();
        long bytes = 0;
        for (auto& e : bw_[i]) bytes += e.second;
        paths_[i].mbps = bytes * 8.0 / 1e6;
        paths_[i].utilPct = paths_[i].capacityMbps > 0
                                ? paths_[i].mbps / paths_[i].capacityMbps * 100.0
                                : 0;
    }
}

// ---- JSON (state/save + minimal parser for atomic load) ----
static std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if ((unsigned char)c < 0x20) { char b[8]; std::snprintf(b, 8, "\\u%04x", c); o += b; }
        else o += c;
    }
    return o;
}
static std::string num(double v) {
    char b[64]; std::snprintf(b, 64, "%.4g", v); return b;
}

std::string NetRed::stateJson() const {
    std::string s = "{\"virtualOnly\":true,\"simulated\":true,\"network\":false,";
    s += "\"nowMs\":" + num(nowMs_) + ",\"preferred\":\"" + preferredId() + "\",";
    s += "\"accepted\":" + std::to_string(accepted_) +
         ",\"duplicatesSuppressed\":" + std::to_string(dup_) +
         ",\"lostFrames\":" + std::to_string(lostFrames_) +
         ",\"gaps\":" + std::to_string(gaps_) +
         ",\"switches\":" + std::to_string(switches_) +
         ",\"failovers\":" + std::to_string(failovers_) +
         ",\"loopDetected\":" + std::to_string(loopDetected_) +
         ",\"loopAlarm\":" + (loopAlarm_ ? "true" : "false") +
         ",\"autoPreference\":" + (cfg_.autoPreference ? "true" : "false") +
         ",\"paths\":[";
    for (int i = 0; i < 2; ++i) {
        const Path& p = paths_[i];
        if (i) s += ",";
        s += "{\"id\":\"" + p.id + "\",\"name\":\"" + esc(p.name) +
             "\",\"linkState\":\"" + linkState(i) +
             "\",\"preferred\":" + (i == pref_ ? "true" : "false") +
             ",\"health\":" + num(p.health) +
             ",\"latencyAvgMs\":" + num(p.latencyAvgMs) +
             ",\"jitterMs\":" + num(p.jitterEmaMs) +
             ",\"lossPct\":" + num(effectiveLossPct(i)) +
             ",\"sent\":" + std::to_string(p.sent) +
             ",\"delivered\":" + std::to_string(p.delivered) +
             ",\"lost\":" + std::to_string(p.lost) +
             ",\"duplicates\":" + std::to_string(p.duplicates) +
             ",\"mbps\":" + num(p.mbps) + ",\"utilPct\":" + num(p.utilPct) +
             ",\"capacityMbps\":" + num(p.capacityMbps) +
             ",\"fault\":\"" + toString(p.fault) +
             "\",\"quarantined\":" + (p.quarantined ? "true" : "false") +
             ",\"nodes\":[";
        for (size_t k = 0; k < p.nodes.size(); ++k) {
            if (k) s += ",";
            s += "\"" + esc(p.nodes[k]) + "\"";
        }
        s += "]}";
    }
    s += "],\"routes\":[";
    for (size_t k = 0; k < routes_.size(); ++k) {
        if (k) s += ",";
        s += "{\"universe\":" + std::to_string(routes_[k].universe) +
             ",\"mode\":\"" + toString(routes_[k].mode) + "\"}";
    }
    s += "],\"events\":[";
    for (size_t k = 0; k < events_.size(); ++k) {
        if (k) s += ",";
        s += "{\"tMs\":" + num(events_[k].tMs) + ",\"kind\":\"" +
             esc(events_[k].kind) + "\",\"message\":\"" +
             esc(events_[k].message) + "\"}";
    }
    s += "]}";
    return s;
}

std::string NetRed::saveJson() const {
    std::string s = "{\"version\":1,\"seed\":" + std::to_string(cfg_.seed) +
        ",\"frameRateHz\":" + num(cfg_.frameRateHz) +
        ",\"frameBytes\":" + std::to_string(cfg_.frameBytes) +
        ",\"hysteresisPts\":" + num(cfg_.hysteresisPts) +
        ",\"holdoffMs\":" + num(cfg_.holdoffMs) +
        ",\"stableMs\":" + num(cfg_.stableMs) +
        ",\"autoPreference\":" + (cfg_.autoPreference ? "true" : "false") +
        ",\"preferred\":\"" + preferredId() + "\",\"paths\":[";
    for (int i = 0; i < 2; ++i) {
        const Path& p = paths_[i];
        if (i) s += ",";
        s += "{\"id\":\"" + p.id + "\",\"baseLatencyMs\":" + num(p.baseLatencyMs) +
             ",\"jitterMs\":" + num(p.jitterMs) +
             ",\"lossPct\":" + num(p.lossPct) +
             ",\"capacityMbps\":" + num(p.capacityMbps) +
             ",\"fault\":\"" + toString(p.fault) + "\",\"nodes\":[";
        for (size_t k = 0; k < p.nodes.size(); ++k) {
            if (k) s += ",";
            s += "\"" + esc(p.nodes[k]) + "\"";
        }
        s += "]}";
    }
    s += "],\"routes\":[";
    for (size_t k = 0; k < routes_.size(); ++k) {
        if (k) s += ",";
        s += "{\"universe\":" + std::to_string(routes_[k].universe) +
             ",\"mode\":\"" + toString(routes_[k].mode) + "\"}";
    }
    s += "]}";
    return s;
}

namespace {
struct Val {
    enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
    bool b = false; double n = 0; std::string s;
    std::vector<Val> a; std::map<std::string, Val> o;
    const Val* get(const char* k) const {
        if (t != Obj) return nullptr;
        auto it = o.find(k); return it == o.end() ? nullptr : &it->second;
    }
};
struct Parser {
    const char* p; const char* end;
    void ws() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r')) ++p; }
    bool parse(Val& v) {
        ws(); if (p >= end) return false;
        if (*p == '{') {
            v.t = Val::Obj; ++p; ws();
            if (p < end && *p == '}') { ++p; return true; }
            while (true) {
                Val k; if (!parse(k) || k.t != Val::Str) return false;
                ws(); if (p >= end || *p != ':') return false; ++p;
                Val val; if (!parse(val)) return false;
                v.o[k.s] = std::move(val); ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == '}') { ++p; return true; }
                return false;
            }
        }
        if (*p == '[') {
            v.t = Val::Arr; ++p; ws();
            if (p < end && *p == ']') { ++p; return true; }
            while (true) {
                Val e; if (!parse(e)) return false;
                v.a.push_back(std::move(e)); ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == ']') { ++p; return true; }
                return false;
            }
        }
        if (*p == '"') {
            v.t = Val::Str; ++p;
            while (p < end && *p != '"') {
                if (*p == '\\') {
                    ++p; if (p >= end) return false;
                    if (*p == 'u') { if (end - p < 5) return false; p += 4; v.s += '?'; }
                    else v.s += *p;
                    ++p;
                } else v.s += *p++;
            }
            if (p >= end) return false;
            ++p; return true;
        }
        if (end - p >= 4 && std::string(p, p + 4) == "true") { v.t = Val::Bool; v.b = true; p += 4; return true; }
        if (end - p >= 5 && std::string(p, p + 5) == "false") { v.t = Val::Bool; p += 5; return true; }
        if (end - p >= 4 && std::string(p, p + 4) == "null") { p += 4; return true; }
        char* e2 = nullptr;
        v.n = std::strtod(p, &e2);
        if (e2 == p) return false;
        v.t = Val::Num; p = e2; return true;
    }
};
bool faultFrom(const std::string& s, Fault& f) {
    if (s == "none") f = Fault::None;
    else if (s == "link-down") f = Fault::LinkDown;
    else if (s == "loss-burst") f = Fault::LossBurst;
    else if (s == "latency-spike") f = Fault::LatencySpike;
    else if (s == "loop") f = Fault::Loop;
    else if (s == "flap") f = Fault::Flap;
    else return false;
    return true;
}
bool modeFrom(const std::string& s, RouteMode& m) {
    if (s == "redundant") m = RouteMode::Redundant;
    else if (s == "only-a") m = RouteMode::OnlyA;
    else if (s == "only-b") m = RouteMode::OnlyB;
    else return false;
    return true;
}
}  // namespace

bool NetRed::loadJson(const std::string& json) {
    if (json.size() > 262144) return fail("json too large");
    Parser ps{json.data(), json.data() + json.size()};
    Val root;
    if (!ps.parse(root)) return fail("invalid json");
    ps.ws();
    if (ps.p != ps.end) return fail("trailing data");
    const Val* ver = root.get("version");
    if (!ver || ver->t != Val::Num || ver->n != 1) return fail("bad version");
    NetRed tmp;  // validate into a fresh model, commit atomically
    Config c = tmp.cfg_;
    auto getNum = [&](const char* k, double& dst) {
        const Val* v = root.get(k);
        if (!v) return true;
        if (v->t != Val::Num) return false;
        dst = v->n; return true;
    };
    double seed = double(c.seed), fb = c.frameBytes;
    if (!getNum("seed", seed) || !getNum("frameRateHz", c.frameRateHz) ||
        !getNum("frameBytes", fb) || !getNum("hysteresisPts", c.hysteresisPts) ||
        !getNum("holdoffMs", c.holdoffMs) || !getNum("stableMs", c.stableMs))
        return fail("bad numeric field");
    if (seed < 0 || seed > 9e15) return fail("bad seed");
    c.seed = std::uint64_t(seed); c.frameBytes = int(fb);
    if (const Val* v = root.get("autoPreference")) {
        if (v->t != Val::Bool) return fail("bad autoPreference");
        c.autoPreference = v->b;
    }
    if (!tmp.setConfig(c)) return fail(tmp.error_);
    const Val* paths = root.get("paths");
    if (!paths || paths->t != Val::Arr || paths->a.size() != 2)
        return fail("paths must be A+B");
    for (const auto& pv : paths->a) {
        const Val* id = pv.get("id");
        if (!id || id->t != Val::Str || tmp.idxOf(id->s) < 0)
            return fail("bad path id");
        auto pn = [&](const char* k, double dflt) {
            const Val* v = pv.get(k);
            return (v && v->t == Val::Num) ? v->n : dflt;
        };
        if (!tmp.setPathParams(id->s, pn("baseLatencyMs", 2), pn("jitterMs", .5),
                               pn("lossPct", 0), pn("capacityMbps", 1000)))
            return fail(tmp.error_);
        if (const Val* fv = pv.get("fault")) {
            Fault f;
            if (fv->t != Val::Str || !faultFrom(fv->s, f)) return fail("bad fault");
            tmp.paths_[tmp.idxOf(id->s)].fault = f;
        }
        if (const Val* nv = pv.get("nodes")) {
            if (nv->t != Val::Arr) return fail("bad nodes");
            std::vector<std::string> nodes;
            for (const auto& e : nv->a) {
                if (e.t != Val::Str) return fail("bad node");
                nodes.push_back(e.s);
            }
            if (!tmp.setPathNodes(id->s, nodes)) return fail(tmp.error_);
        }
    }
    const Val* routes = root.get("routes");
    if (!routes || routes->t != Val::Arr || routes->a.empty() ||
        routes->a.size() > 64)
        return fail("bad routes");
    tmp.routes_.clear();
    for (const auto& rv : routes->a) {
        const Val* u = rv.get("universe");
        const Val* m = rv.get("mode");
        RouteMode mode;
        if (!u || u->t != Val::Num || !m || m->t != Val::Str ||
            !modeFrom(m->s, mode))
            return fail("bad route entry");
        if (!tmp.setRoute(int(u->n), mode)) return fail(tmp.error_);
    }
    if (const Val* pref = root.get("preferred")) {
        if (pref->t != Val::Str || tmp.idxOf(pref->s) < 0)
            return fail("bad preferred");
        tmp.pref_ = tmp.idxOf(pref->s);
    }
    tmp.log("load", "configuration loaded (SIM model, stats reset)");
    *this = std::move(tmp);
    return true;
}

}  // namespace lumen::netred

namespace {
struct Box { lumen::netred::NetRed m; std::string buf; };
Box* box(void* h) { return static_cast<Box*>(h); }
const char* ret(Box* b, std::string s) { b->buf = std::move(s); return b->buf.c_str(); }
}  // namespace

extern "C" {
void* lumen_netred_create_demo() { return new Box(); }
void lumen_netred_destroy(void* h) { delete box(h); }
const char* lumen_netred_state_json(void* h) {
    return h ? ret(box(h), box(h)->m.stateJson()) : "{}";
}
const char* lumen_netred_last_error(void* h) {
    return h ? ret(box(h), box(h)->m.lastError()) : "";
}
const char* lumen_netred_save(void* h) {
    return h ? ret(box(h), box(h)->m.saveJson()) : "";
}
int lumen_netred_load(void* h, const char* j) {
    return h && j && box(h)->m.loadJson(j);
}
int lumen_netred_tick(void* h, double dt) {
    if (!h || !(dt > 0)) return 0;
    box(h)->m.tick(dt); return 1;
}
int lumen_netred_set_fault(void* h, const char* id, int fault) {
    if (!h || !id || fault < 0 || fault > 5) return 0;
    return box(h)->m.setFault(id, lumen::netred::Fault(fault));
}
int lumen_netred_recover(void* h, const char* id) {
    return h && id && box(h)->m.recover(id);
}
int lumen_netred_set_preferred(void* h, const char* id) {
    return h && id && box(h)->m.setPreferred(id);
}
int lumen_netred_set_route(void* h, int universe, int mode) {
    if (!h || mode < 0 || mode > 2) return 0;
    return box(h)->m.setRoute(universe, lumen::netred::RouteMode(mode));
}
int lumen_netred_set_policy(void* h, int autoPref) {
    if (!h) return 0;
    auto c = box(h)->m.config();
    return box(h)->m.setPolicy(autoPref != 0, c.hysteresisPts, c.holdoffMs,
                               c.stableMs);
}
int lumen_netred_send_frame(void* h, int universe) {
    return h && box(h)->m.sendFrame(universe);
}
}
