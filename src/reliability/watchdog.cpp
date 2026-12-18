#include "lumen/reliability/watchdog.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::reliability {

const char* healthName(Health h) {
    switch (h) {
        case Health::Unknown: return "unknown";
        case Health::Ok: return "ok";
        case Health::Late: return "late";
        case Health::Dead: return "dead";
        case Health::CircuitOpen: return "circuit-open";
    }
    return "?";
}

void Watchdog::registerSubsystem(const std::string& name,
                                 std::int64_t periodMs, double graceFactor,
                                 double deadFactor) {
    Sub s;
    s.periodMs = std::max<std::int64_t>(periodMs, 1);
    s.graceFactor = std::max(graceFactor, 1.0);
    s.deadFactor = std::max(deadFactor, s.graceFactor);
    subs_[name] = s; // re-registering resets supervision of that subsystem
}

void Watchdog::unregisterSubsystem(const std::string& name) { subs_.erase(name); }

bool Watchdog::heartbeat(const std::string& name, std::int64_t nowMsValue) {
    auto it = subs_.find(name);
    if (it == subs_.end()) return false;
    it->second.lastHeartbeatMs = nowMsValue;
    it->second.seen = true;
    return true;
}

Health Watchdog::evaluate(const Sub& s, std::int64_t nowMsValue) const {
    if (nowMsValue < s.circuitOpenUntilMs) return Health::CircuitOpen;
    if (!s.seen) return Health::Unknown;
    const std::int64_t silence = nowMsValue - s.lastHeartbeatMs;
    if (silence > static_cast<std::int64_t>(s.periodMs * s.deadFactor))
        return Health::Dead;
    if (silence > static_cast<std::int64_t>(s.periodMs * s.graceFactor))
        return Health::Late;
    return Health::Ok;
}

std::vector<WatchdogEvent> Watchdog::tick(std::int64_t nowMsValue) {
    std::vector<WatchdogEvent> events;
    for (auto& [name, s] : subs_) {
        const Health now = evaluate(s, nowMsValue);
        if (now == s.health) continue;
        WatchdogEvent e{name, WatchdogEventKind::Recovered, nowMsValue,
                        s.seen ? nowMsValue - s.lastHeartbeatMs : 0};
        bool emit = true;
        if (now == Health::Late) e.kind = WatchdogEventKind::BecameLate;
        else if (now == Health::Dead) e.kind = WatchdogEventKind::BecameDead;
        else if (now == Health::CircuitOpen) e.kind = WatchdogEventKind::CircuitOpened;
        else if (now == Health::Ok &&
                 (s.health == Health::Late || s.health == Health::Dead))
            e.kind = WatchdogEventKind::Recovered;
        else if (s.health == Health::CircuitOpen)
            e.kind = WatchdogEventKind::CircuitClosed;
        else emit = false; // Unknown -> Ok on first heartbeat: not an event
        s.health = now;
        if (emit) events.push_back(e);
    }
    return events;
}

std::optional<SubsystemStatus> Watchdog::status(const std::string& name,
                                                std::int64_t nowMsValue) const {
    auto it = subs_.find(name);
    if (it == subs_.end()) return std::nullopt;
    const Sub& s = it->second;
    SubsystemStatus st;
    st.name = name;
    st.health = evaluate(s, nowMsValue);
    st.lastHeartbeatMs = s.lastHeartbeatMs;
    st.periodMs = s.periodMs;
    st.circuitOpenUntilMs = s.circuitOpenUntilMs;
    st.restartsInWindow = static_cast<int>(std::count_if(
        s.restarts.begin(), s.restarts.end(),
        [&](std::int64_t t) { return nowMsValue - t < windowMs_; }));
    return st;
}

std::vector<SubsystemStatus> Watchdog::statuses(std::int64_t nowMsValue) const {
    std::vector<SubsystemStatus> out;
    for (const auto& [name, s] : subs_) (void)s, out.push_back(*status(name, nowMsValue));
    return out;
}

bool Watchdog::allHealthy(std::int64_t nowMsValue) const {
    for (const auto& [name, s] : subs_)
        if (evaluate(s, nowMsValue) != Health::Ok) return false;
    return true;
}

void Watchdog::setRestartPolicy(int maxRestarts, std::int64_t windowMs,
                                std::int64_t cooldownMs,
                                std::int64_t baseBackoffMs) {
    maxRestarts_ = std::max(maxRestarts, 0);
    windowMs_ = std::max<std::int64_t>(windowMs, 1);
    cooldownMs_ = std::max<std::int64_t>(cooldownMs, 0);
    baseBackoffMs_ = std::max<std::int64_t>(baseBackoffMs, 0);
}

bool Watchdog::mayRestart(const std::string& name,
                           std::int64_t nowMsValue) const {
    auto it = subs_.find(name);
    if (it == subs_.end()) return false;
    return nowMsValue >= it->second.circuitOpenUntilMs;
}

bool Watchdog::recordRestart(const std::string& name, std::int64_t nowMsValue) {
    auto it = subs_.find(name);
    if (it == subs_.end() || !mayRestart(name, nowMsValue)) return false;
    Sub& s = it->second;
    s.restarts.erase(std::remove_if(s.restarts.begin(), s.restarts.end(),
                     [&](std::int64_t t) { return nowMsValue - t >= windowMs_; }),
                     s.restarts.end());
    s.restarts.push_back(nowMsValue);
    ++s.totalRestarts;
    s.seen = false;              // restarted subsystem must heartbeat afresh
    s.health = Health::Unknown;
    if (static_cast<int>(s.restarts.size()) > maxRestarts_)
        s.circuitOpenUntilMs = nowMsValue + cooldownMs_;
    return true;
}

std::int64_t Watchdog::backoffMs(const std::string& name) const {
    auto it = subs_.find(name);
    if (it == subs_.end()) return 0;
    const int n = std::min(it->second.totalRestarts, 10);
    return baseBackoffMs_ * (std::int64_t{1} << n); // 0.5s,1s,2s,... capped
}

void Watchdog::reset(const std::string& name) {
    auto it = subs_.find(name);
    if (it == subs_.end()) return;
    const std::int64_t period = it->second.periodMs;
    const double g = it->second.graceFactor, d = it->second.deadFactor;
    registerSubsystem(name, period, g, d);
}

} // namespace lumen::reliability
