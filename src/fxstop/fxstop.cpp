// LUMEN fxstop implementation (S14.04, Vega). Virtual only, stdlib only.
#include "lumen/fxstop/fxstop.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>

namespace lumen::fxstop {
namespace {
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
bool finite(double v) { return std::isfinite(v); }
std::string fmt(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.17g", v);
    return b;
}
bool parseDouble(const std::string& s, double& out) {
    try {
        std::size_t used = 0;
        out = std::stod(s, &used);
        return used == s.size() && std::isfinite(out);
    } catch (...) { return false; }
}
bool parseI64(const std::string& s, std::int64_t& out) {
    try {
        std::size_t used = 0;
        out = std::stoll(s, &used);
        return used == s.size();
    } catch (...) { return false; }
}
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}
}  // namespace

const char* stateName(State s) {
    switch (s) {
        case State::Idle: return "idle";
        case State::Running: return "running";
        case State::Stopping: return "stopping";
        case State::Releasing: return "releasing";
        case State::Stomped: return "stomped";
    }
    return "idle";
}
const char* stopModeName(StopMode m) {
    switch (m) {
        case StopMode::Immediate: return "immediate";
        case StopMode::Fade: return "fade";
        case StopMode::ReleaseToHome: return "release-to-home";
    }
    return "immediate";
}
const char* retriggerName(Retrigger r) {
    switch (r) {
        case Retrigger::Restart: return "restart";
        case Retrigger::Ignore: return "ignore";
        case Retrigger::Toggle: return "toggle";
        case Retrigger::Resume: return "resume";
    }
    return "restart";
}
const char* curveName(Curve c) {
    switch (c) {
        case Curve::Linear: return "linear";
        case Curve::Smooth: return "smooth";
        case Curve::EaseIn: return "ease-in";
        case Curve::EaseOut: return "ease-out";
        case Curve::Exponential: return "exponential";
    }
    return "linear";
}
const char* waveName(Wave w) {
    switch (w) {
        case Wave::Sine: return "sine";
        case Wave::Square: return "square";
        case Wave::Triangle: return "triangle";
        case Wave::Ramp: return "ramp";
    }
    return "sine";
}
template <typename E>
std::optional<E> fromName(const std::string& n,
                          std::initializer_list<std::pair<const char*, E>> t) {
    for (auto& p : t) if (n == p.first) return p.second;
    return std::nullopt;
}
std::optional<State> stateFromName(const std::string& n) {
    return fromName<State>(n, {{"idle", State::Idle}, {"running", State::Running},
        {"stopping", State::Stopping}, {"releasing", State::Releasing},
        {"stomped", State::Stomped}});
}
std::optional<StopMode> stopModeFromName(const std::string& n) {
    return fromName<StopMode>(n, {{"immediate", StopMode::Immediate},
        {"fade", StopMode::Fade}, {"release-to-home", StopMode::ReleaseToHome}});
}
std::optional<Retrigger> retriggerFromName(const std::string& n) {
    return fromName<Retrigger>(n, {{"restart", Retrigger::Restart},
        {"ignore", Retrigger::Ignore}, {"toggle", Retrigger::Toggle},
        {"resume", Retrigger::Resume}});
}
std::optional<Curve> curveFromName(const std::string& n) {
    return fromName<Curve>(n, {{"linear", Curve::Linear}, {"smooth", Curve::Smooth},
        {"ease-in", Curve::EaseIn}, {"ease-out", Curve::EaseOut},
        {"exponential", Curve::Exponential}});
}
std::optional<Wave> waveFromName(const std::string& n) {
    return fromName<Wave>(n, {{"sine", Wave::Sine}, {"square", Wave::Square},
        {"triangle", Wave::Triangle}, {"ramp", Wave::Ramp}});
}

double curveValue(Curve c, double t) {
    t = clamp01(t);
    switch (c) {
        case Curve::Linear: return t;
        case Curve::Smooth: return t * t * (3.0 - 2.0 * t);
        case Curve::EaseIn: return t * t;
        case Curve::EaseOut: return 1.0 - (1.0 - t) * (1.0 - t);
        case Curve::Exponential:  // normalised so f(0)=0, f(1)=1 exactly
            return (std::exp(3.0 * t) - 1.0) / (std::exp(3.0) - 1.0);
    }
    return t;
}
double waveValue(Wave w, double phase) {
    double p = phase - std::floor(phase);
    switch (w) {
        case Wave::Sine: return std::sin(2.0 * 3.14159265358979323846 * p);
        case Wave::Square: return p < 0.5 ? 1.0 : -1.0;
        case Wave::Triangle: return p < 0.5 ? (4.0 * p - 1.0) : (3.0 - 4.0 * p);
        case Wave::Ramp: return 2.0 * p - 1.0;
    }
    return 0.0;
}
bool validId(const std::string& id) {
    if (id.empty() || id.size() > 64) return false;
    for (char c : id) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}
std::uint32_t fnv1a(const std::string& s) {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : s) { h ^= c; h *= 16777619u; }
    return h;
}

double Effect::value() const {
    switch (state) {
        case State::Idle:
        case State::Stomped: return def.home;
        case State::Releasing: {
            double t = transitionTotalMs > 0
                ? clamp01(double(transitionMs) / double(transitionTotalMs)) : 1.0;
            return transitionFromValue +
                   (def.home - transitionFromValue) * curveValue(def.curve, t);
        }
        case State::Running:
        case State::Stopping:
            return def.home + def.amplitude * level * waveValue(def.wave, phase);
    }
    return def.home;
}

// ------------------------------------------------------------------ engine
Effect* Engine::findMut(const std::string& id) {
    for (auto& e : effects_) if (e.def.id == id) return &e;
    return nullptr;
}
const Effect* Engine::find(const std::string& id) const {
    for (auto& e : effects_) if (e.def.id == id) return &e;
    return nullptr;
}
void Engine::log(const std::string& id, const std::string& kind) {
    events_.push_back({clockMs_, id, kind});
    if (events_.size() > 4096) events_.erase(events_.begin(),
                                             events_.begin() + 1024);
}

bool Engine::addEffect(const EffectDef& def, std::string* error) {
    auto fail = [&](const char* m) {
        lastError_ = m;
        if (error) *error = m;
        return false;
    };
    if (!validId(def.id)) return fail("invalid effect id");
    if (!validId(def.group)) return fail("invalid group");
    if (find(def.id)) return fail("duplicate effect id");
    if (def.priority < 0 || def.priority > 1000) return fail("priority 0..1000");
    if (!finite(def.home) || !finite(def.amplitude) || def.amplitude < 0)
        return fail("home/amplitude must be finite, amplitude >= 0");
    if (def.periodMs <= 0) return fail("periodMs > 0 required");
    if (def.fadeMs < 0 || def.releaseMs < 0 || def.fadeInMs < 0)
        return fail("fade/release times must be >= 0");
    Effect e;
    e.def = def;
    effects_.push_back(e);
    return true;
}

bool Engine::removeEffect(const std::string& id, std::string* error) {
    auto it = std::find_if(effects_.begin(), effects_.end(),
                           [&](const Effect& e) { return e.def.id == id; });
    if (it == effects_.end()) {
        lastError_ = "unknown effect";
        if (error) *error = lastError_;
        return false;
    }
    effects_.erase(it);
    releaseVictimsOf(id);  // victims of a removed stomper resume
    log(id, "removed");
    return true;
}

void Engine::applyStompOnStart(Effect& e) {
    if (!e.def.stompOnStart) return;
    for (auto& v : effects_) {
        if (v.def.id == e.def.id || v.def.group != e.def.group) continue;
        if (v.state == State::Running && v.def.priority <= e.def.priority) {
            v.state = State::Stomped;
            v.stompedBy = e.def.id;
            log(v.def.id, "stomped");
        }
    }
}

void Engine::beginStart(Effect& e, bool restartPhase) {
    e.state = State::Running;
    e.stompedBy.clear();
    e.stopPendingWhileStomped = false;
    e.transitionMs = e.transitionTotalMs = 0;
    if (restartPhase) e.phase = 0.0;
    e.fadeInElapsedMs = 0;
    e.transitionFromLevel = 0.0;
    e.level = e.def.fadeInMs > 0 ? 0.0 : 1.0;
    e.startedSeq = ++seq_;
    log(e.def.id, restartPhase ? "started" : "resumed");
    applyStompOnStart(e);
}

TriggerResult Engine::start(const std::string& id) {
    Effect* e = findMut(id);
    if (!e) { lastError_ = "unknown effect"; return TriggerResult::Rejected; }
    if (e->state == State::Stomped) {
        lastError_ = "effect is stomped; unstomp first";
        return TriggerResult::Rejected;
    }
    bool wasIdle = e->state == State::Idle;
    beginStart(*e, true);
    return wasIdle ? TriggerResult::Started : TriggerResult::Restarted;
}

TriggerResult Engine::trigger(const std::string& id) {
    Effect* e = findMut(id);
    if (!e) { lastError_ = "unknown effect"; return TriggerResult::Rejected; }
    if (e->state == State::Idle) {
        beginStart(*e, true);
        return TriggerResult::Started;
    }
    if (e->state == State::Stomped) {
        // Retriggering a stomped effect never breaks the stomp.
        lastError_ = "effect is stomped";
        return TriggerResult::Rejected;
    }
    switch (e->def.retrigger) {
        case Retrigger::Restart:
            beginStart(*e, true);
            return TriggerResult::Restarted;
        case Retrigger::Ignore:
            log(id, "retrigger-ignored");
            return TriggerResult::Ignored;
        case Retrigger::Toggle:
            stop(id);
            return TriggerResult::ToggledOff;
        case Retrigger::Resume:
            if (e->state == State::Running) return TriggerResult::Ignored;
            // Cancel stop/release: keep phase, ramp level back to 1
            // over fadeInMs (or instantly when fadeInMs==0).
            e->state = State::Running;
            e->transitionMs = e->transitionTotalMs = 0;
            e->fadeInElapsedMs = 0;
            if (e->def.fadeInMs == 0) e->level = 1.0;
            else e->transitionFromLevel = e->level;  // ramp from here
            e->startedSeq = ++seq_;
            log(id, "resumed");
            applyStompOnStart(*e);
            return TriggerResult::Resumed;
    }
    return TriggerResult::Rejected;
}

void Engine::releaseVictimsOf(const std::string& stomperId) {
    for (auto& v : effects_) {
        if (v.state != State::Stomped || v.stompedBy != stomperId) continue;
        v.stompedBy.clear();
        if (v.stopPendingWhileStomped) {
            v.stopPendingWhileStomped = false;
            // Pending non-immediate stop now runs from the resumed state.
            v.state = State::Running;
            v.level = 1.0;
            log(v.def.id, "unstomped-into-stop");
            stop(v.def.id, v.pendingStopMode);
        } else {
            v.state = State::Running;  // phase kept running underneath
            v.level = 1.0;
            v.startedSeq = ++seq_;
            log(v.def.id, "resumed");
        }
    }
}

void Engine::finishToIdle(Effect& e, const char* kind) {
    std::string id = e.def.id;
    e.state = State::Idle;
    e.level = 0.0;
    e.stompedBy.clear();
    e.stopPendingWhileStomped = false;
    e.transitionMs = e.transitionTotalMs = 0;
    log(id, kind);
    releaseVictimsOf(id);
}

bool Engine::stop(const std::string& id) {
    Effect* e = findMut(id);
    if (!e) { lastError_ = "unknown effect"; return false; }
    return stop(id, e->def.stopMode);
}

bool Engine::stop(const std::string& id, StopMode mode) {
    Effect* e = findMut(id);
    if (!e) { lastError_ = "unknown effect"; return false; }
    if (e->state == State::Idle) return true;  // idempotent
    if (e->state == State::Stomped) {
        if (mode == StopMode::Immediate) {
            finishToIdle(*e, "stopped-immediate");
        } else {
            e->stopPendingWhileStomped = true;
            e->pendingStopMode = mode;
            log(id, "stop-pending-while-stomped");
        }
        return true;
    }
    switch (mode) {
        case StopMode::Immediate:
            finishToIdle(*e, "stopped-immediate");
            return true;
        case StopMode::Fade:
            if (e->def.fadeMs == 0) { finishToIdle(*e, "stopped-fade"); return true; }
            e->state = State::Stopping;
            e->transitionMs = 0;
            e->transitionTotalMs = e->def.fadeMs;
            e->transitionFromLevel = e->level;
            log(id, "stopping-fade");
            return true;
        case StopMode::ReleaseToHome:
            if (e->def.releaseMs == 0) { finishToIdle(*e, "released-home"); return true; }
            e->transitionFromValue = e->value();  // capture before freeze
            e->state = State::Releasing;
            e->transitionMs = 0;
            e->transitionTotalMs = e->def.releaseMs;
            log(id, "releasing-home");
            return true;
    }
    return false;
}

bool Engine::stopAll(StopMode mode) {
    std::vector<std::string> ids;
    for (auto& e : effects_) ids.push_back(e.def.id);
    // Highest priority first so stompers leave before their victims are
    // asked to stop (victims then stop from Running, not pending).
    std::sort(ids.begin(), ids.end(), [&](const std::string& a,
                                          const std::string& b) {
        return find(a)->def.priority > find(b)->def.priority;
    });
    bool ok = true;
    for (auto& id : ids) ok = stop(id, mode) && ok;
    return ok;
}

bool Engine::stomp(const std::string& stomperId, const std::string& victimId) {
    Effect* s = findMut(stomperId);
    Effect* v = findMut(victimId);
    if (!s || !v) { lastError_ = "unknown effect"; return false; }
    if (stomperId == victimId) { lastError_ = "cannot stomp self"; return false; }
    if (s->state == State::Idle || s->state == State::Stomped) {
        lastError_ = "stomper not active";
        return false;
    }
    if (v->state != State::Running) {
        lastError_ = "victim not running";
        return false;
    }
    if (s->def.group != v->def.group) {
        lastError_ = "stomp only within same group";
        return false;
    }
    if (s->def.priority < v->def.priority) {
        lastError_ = "stomper priority too low";
        return false;
    }
    v->state = State::Stomped;
    v->stompedBy = stomperId;
    log(victimId, "stomped");
    return true;
}

bool Engine::unstomp(const std::string& victimId) {
    Effect* v = findMut(victimId);
    if (!v || v->state != State::Stomped) {
        lastError_ = "effect not stomped";
        return false;
    }
    std::string by = v->stompedBy;
    v->stompedBy.clear();
    if (v->stopPendingWhileStomped) {
        v->stopPendingWhileStomped = false;
        v->state = State::Running;
        v->level = 1.0;
        log(victimId, "unstomped-into-stop");
        return stop(victimId, v->pendingStopMode);
    }
    (void)by;
    v->state = State::Running;
    v->level = 1.0;
    v->startedSeq = ++seq_;
    log(victimId, "resumed");
    return true;
}

void Engine::stepOneMs() {
    ++clockMs_;
    std::vector<std::string> finished;
    for (auto& e : effects_) {
        switch (e.state) {
            case State::Idle: break;
            case State::Running:
            case State::Stopping:
            case State::Stomped: {  // phase runs (also underneath stomp)
                e.phase += 1.0 / double(e.def.periodMs);
                if (e.phase >= 1.0) e.phase -= std::floor(e.phase);
                if (e.state == State::Running && e.level < 1.0) {
                    ++e.fadeInElapsedMs;
                    double t = e.def.fadeInMs > 0
                        ? clamp01(double(e.fadeInElapsedMs) /
                                  double(e.def.fadeInMs)) : 1.0;
                    double from = e.transitionFromLevel;
                    e.level = from + (1.0 - from) * curveValue(e.def.curve, t);
                    if (t >= 1.0) { e.level = 1.0; e.transitionFromLevel = 0.0; }
                }
                if (e.state == State::Stopping) {
                    ++e.transitionMs;
                    double t = clamp01(double(e.transitionMs) /
                                       double(e.transitionTotalMs));
                    e.level = e.transitionFromLevel *
                              (1.0 - curveValue(e.def.curve, t));
                    if (e.transitionMs >= e.transitionTotalMs)
                        finished.push_back(e.def.id);
                }
                break;
            }
            case State::Releasing:  // phase frozen, value glides home
                ++e.transitionMs;
                if (e.transitionMs >= e.transitionTotalMs)
                    finished.push_back(e.def.id);
                break;
        }
    }
    // Finish after the sweep so victim release sees a consistent state.
    for (auto& id : finished) {
        Effect* e = findMut(id);
        if (e && (e->state == State::Stopping || e->state == State::Releasing))
            finishToIdle(*e, e->state == State::Stopping ? "stopped-fade"
                                                         : "released-home");
    }
}

bool Engine::advance(std::int64_t dtMs) {
    if (dtMs < 0) { lastError_ = "negative dt"; return false; }
    for (std::int64_t i = 0; i < dtMs; ++i) stepOneMs();
    return true;
}

int Engine::count(State s) const {
    int n = 0;
    for (auto& e : effects_) if (e.state == s) ++n;
    return n;
}
const Effect* Engine::groupWinner(const std::string& group) const {
    const Effect* best = nullptr;
    for (auto& e : effects_) {
        if (e.def.group != group) continue;
        if (e.state == State::Idle || e.state == State::Stomped) continue;
        if (!best || e.def.priority > best->def.priority ||
            (e.def.priority == best->def.priority &&
             e.startedSeq > best->startedSeq))
            best = &e;
    }
    return best;
}
double Engine::groupValue(const std::string& group, double fallbackHome) const {
    const Effect* w = groupWinner(group);
    return w ? w->value() : fallbackHome;
}

// ------------------------------------------------------------- encode/decode
std::string Engine::encode() const {
    std::ostringstream o;
    o << "FXSTOP1\n";
    o << "clock " << clockMs_ << " seq " << seq_ << " stage " << demoStage_
      << "\n";
    for (auto& e : effects_) {
        o << "fx " << e.def.id << ' ' << e.def.group << ' ' << e.def.priority
          << ' ' << fmt(e.def.home) << ' ' << fmt(e.def.amplitude) << ' '
          << e.def.periodMs << ' ' << waveName(e.def.wave) << ' '
          << stopModeName(e.def.stopMode) << ' ' << e.def.fadeMs << ' '
          << e.def.releaseMs << ' ' << e.def.fadeInMs << ' '
          << curveName(e.def.curve) << ' ' << retriggerName(e.def.retrigger)
          << ' ' << (e.def.stompOnStart ? 1 : 0) << "\n";
        o << "st " << e.def.id << ' ' << stateName(e.state) << ' '
          << fmt(e.phase) << ' ' << fmt(e.level) << ' '
          << (e.stompedBy.empty() ? "-" : e.stompedBy) << ' ' << e.startedSeq
          << ' ' << e.transitionMs << ' ' << e.transitionTotalMs << ' '
          << fmt(e.transitionFromLevel) << ' ' << fmt(e.transitionFromValue)
          << ' ' << e.fadeInElapsedMs << ' '
          << (e.stopPendingWhileStomped ? 1 : 0) << ' '
          << stopModeName(e.pendingStopMode) << "\n";
    }
    std::string body = o.str();
    char tail[64];
    std::snprintf(tail, sizeof tail, "checksum %08x\n", fnv1a(body));
    return body + tail;
}
std::uint32_t Engine::checksum() const {
    std::string enc = encode();
    auto pos = enc.rfind("checksum ");
    return fnv1a(enc.substr(0, pos));
}

bool Engine::decode(const std::string& text, std::string* error) {
    auto fail = [&](const char* m) {
        lastError_ = m;
        if (error) *error = m;
        return false;
    };
    auto pos = text.rfind("checksum ");
    if (pos == std::string::npos) return fail("missing checksum");
    std::string body = text.substr(0, pos);
    std::string tail = text.substr(pos);
    unsigned want = 0;
    if (std::sscanf(tail.c_str(), "checksum %x", &want) != 1)
        return fail("bad checksum line");
    if (want != fnv1a(body)) return fail("checksum mismatch");
    Engine tmp;
    std::istringstream in(body);
    std::string line;
    if (!std::getline(in, line) || line != "FXSTOP1")
        return fail("bad header/version");
    bool sawClock = false;
    std::map<std::string, Effect*> byId;  // into tmp.effects_ (stable enough:
                                          // addEffect may realloc; re-find)
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        auto f = split(line, ' ');
        if (f[0] == "clock") {
            std::int64_t c, sq, st;
            if (f.size() != 6 || f[2] != "seq" || f[4] != "stage" ||
                !parseI64(f[1], c) || !parseI64(f[3], sq) ||
                !parseI64(f[5], st) || c < 0 || sq < 0)
                return fail("bad clock line");
            tmp.clockMs_ = c; tmp.seq_ = sq; tmp.demoStage_ = int(st);
            sawClock = true;
        } else if (f[0] == "fx") {
            if (f.size() != 15) return fail("bad fx line");
            EffectDef d;
            std::int64_t pri, per, fade, rel, fin, stomp;
            auto wave = waveFromName(f[7]);
            auto sm = stopModeFromName(f[8]);
            auto curve = curveFromName(f[12]);
            auto retr = retriggerFromName(f[13]);
            if (!parseI64(f[3], pri) || !parseDouble(f[4], d.home) ||
                !parseDouble(f[5], d.amplitude) || !parseI64(f[6], per) ||
                !wave || !sm || !parseI64(f[9], fade) ||
                !parseI64(f[10], rel) || !parseI64(f[11], fin) || !curve ||
                !retr || !parseI64(f[14], stomp) || (stomp != 0 && stomp != 1))
                return fail("bad fx fields");
            d.id = f[1]; d.group = f[2]; d.priority = int(pri);
            d.periodMs = per; d.wave = *wave; d.stopMode = *sm;
            d.fadeMs = fade; d.releaseMs = rel; d.fadeInMs = fin;
            d.curve = *curve; d.retrigger = *retr;
            d.stompOnStart = stomp == 1;
            std::string err;
            if (!tmp.addEffect(d, &err)) return fail("invalid effect in decode");
        } else if (f[0] == "st") {
            if (f.size() != 14) return fail("bad st line");
            Effect* e = tmp.findMut(f[1]);
            auto state = stateFromName(f[2]);
            std::int64_t seq, tms, ttot, fin, pend;
            double phase, level, fromLevel, fromValue;
            auto pendMode = stopModeFromName(f[13]);
            if (!e || !state || !parseDouble(f[3], phase) ||
                !parseDouble(f[4], level) || !parseI64(f[6], seq) ||
                !parseI64(f[7], tms) || !parseI64(f[8], ttot) ||
                !parseDouble(f[9], fromLevel) ||
                !parseDouble(f[10], fromValue) || !parseI64(f[11], fin) ||
                !parseI64(f[12], pend) || !pendMode ||
                phase < 0.0 || phase >= 1.0 || level < 0.0 || level > 1.0 ||
                tms < 0 || ttot < 0 || fin < 0 || (pend != 0 && pend != 1))
                return fail("bad st fields");
            e->state = *state; e->phase = phase; e->level = level;
            e->stompedBy = f[5] == "-" ? "" : f[5];
            e->startedSeq = seq; e->transitionMs = tms;
            e->transitionTotalMs = ttot; e->transitionFromLevel = fromLevel;
            e->transitionFromValue = fromValue; e->fadeInElapsedMs = fin;
            e->stopPendingWhileStomped = pend == 1;
            e->pendingStopMode = *pendMode;
        } else {
            return fail("unknown line");
        }
    }
    if (!sawClock) return fail("missing clock");
    // Cross-check stomp references.
    for (auto& e : tmp.effects_) {
        if (e.state == State::Stomped &&
            (e.stompedBy.empty() || !tmp.find(e.stompedBy) ||
             e.stompedBy == e.def.id))
            return fail("dangling stompedBy");
        if (e.state != State::Stomped && !e.stompedBy.empty())
            return fail("stompedBy on non-stomped effect");
    }
    (void)byId;
    *this = tmp;
    return true;
}

std::string Engine::summary() const {
    std::ostringstream o;
    o << "fxstop virtual · clock " << clockMs_ << "ms · effetti "
      << effects_.size() << " · running " << count(State::Running)
      << " stopping " << count(State::Stopping) << " releasing "
      << count(State::Releasing) << " stomped " << count(State::Stomped)
      << " idle " << count(State::Idle) << "\n";
    for (auto& e : effects_) {
        char b[320];
        std::snprintf(b, sizeof b,
            "%s [%s] pri=%d %s phase=%.3f level=%.3f value=%.3f home=%.3f%s%s\n",
            e.def.id.c_str(), e.def.group.c_str(), e.def.priority,
            stateName(e.state), e.phase, e.level, e.value(), e.def.home,
            e.stompedBy.empty() ? "" : " stompedBy=",
            e.stompedBy.c_str());
        o << b;
    }
    o << "SIM/virtuale: nessuna uscita DMX/TX, RDM o laser.";
    return o.str();
}

// ------------------------------------------------------------------- demo
void Engine::seedDemo() {
    *this = Engine{};
    EffectDef a;  // base dimmer chase, fades out
    a.id = "chase"; a.group = "dimmer"; a.priority = 100;
    a.home = 0.2; a.amplitude = 0.8; a.periodMs = 1000;
    a.stopMode = StopMode::Fade; a.fadeMs = 600;
    a.retrigger = Retrigger::Restart;
    EffectDef b;  // high-priority strobe-ish pulse that stomps the chase
    b.id = "pulse"; b.group = "dimmer"; b.priority = 300;
    b.home = 0.2; b.amplitude = 0.8; b.periodMs = 250;
    b.wave = Wave::Square; b.stopMode = StopMode::Fade; b.fadeMs = 400;
    b.stompOnStart = true; b.retrigger = Retrigger::Toggle;
    EffectDef c;  // pan sweep releasing back to home
    c.id = "sweep"; c.group = "pan"; c.priority = 100;
    c.home = 0.5; c.amplitude = 0.4; c.periodMs = 2000;
    c.wave = Wave::Triangle; c.stopMode = StopMode::ReleaseToHome;
    c.releaseMs = 800; c.retrigger = Retrigger::Resume;
    addEffect(a); addEffect(b); addEffect(c);
    demoStage_ = 0;
}

int Engine::demoStep() {
    if (effects_.empty()) seedDemo();
    ++demoStage_;
    switch (demoStage_) {
        case 1: trigger("chase"); trigger("sweep"); advance(300); break;
        case 2: trigger("pulse"); advance(200); break;  // stomps chase
        case 3: stop("pulse"); advance(200); break;     // fading, still stomped
        case 4: advance(300); break;  // pulse idle -> chase resumes
        case 5: stop("sweep"); advance(400); break;     // releasing to home
        case 6: trigger("sweep"); advance(200); break;  // resume retrigger
        case 7: stopAll(StopMode::Immediate); break;
        default: seedDemo(); return demoStep();  // cycle back to stage 1
    }
    return demoStage_;
}

}  // namespace lumen::fxstop
