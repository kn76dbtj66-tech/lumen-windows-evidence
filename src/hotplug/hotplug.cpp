#include "lumen/hotplug/hotplug.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::hotplug {
namespace {
bool validConfig(const Config& c) {
    auto fin = [](double v) { return std::isfinite(v); };
    return fin(c.attachDebounceSec) && c.attachDebounceSec >= 0 &&
           fin(c.detachDebounceSec) && c.detachDebounceSec >= 0 &&
           fin(c.reconnectBaseBackoffSec) && c.reconnectBaseBackoffSec > 0 &&
           fin(c.reconnectMaxBackoffSec) &&
           c.reconnectMaxBackoffSec >= c.reconnectBaseBackoffSec &&
           c.maxReconnectAttempts >= 1 && fin(c.flapWindowSec) &&
           c.flapWindowSec > 0 && c.maxFlapsInWindow >= 1 &&
           c.maxDevices >= 1 && c.eventLogCapacity >= 1;
}
bool validDevice(const DeviceIdentity& d) {
    return (d.vid != 0 || d.pid != 0) && (!d.serial.empty() || !d.portPath.empty());
}
}  // namespace

const char* toString(Error e) {
    switch (e) {
    case Error::None: return "none";
    case Error::InvalidConfig: return "invalid-config";
    case Error::InvalidDevice: return "invalid-device";
    case Error::DuplicateSerial: return "duplicate-serial";
    case Error::DuplicatePort: return "duplicate-port";
    case Error::UnknownDevice: return "unknown-device";
    case Error::InvalidUniverse: return "invalid-universe";
    case Error::UniverseConflict: return "universe-conflict";
    case Error::InvalidTime: return "invalid-time";
    case Error::CapacityExceeded: return "capacity-exceeded";
    case Error::NotConnected: return "not-connected";
    case Error::InvalidPolicy: return "invalid-policy";
    case Error::InvalidState: return "invalid-state";
    }
    return "?";
}
const char* toString(SlotState s) {
    switch (s) {
    case SlotState::Empty: return "empty";
    case SlotState::PendingAttach: return "pending-attach";
    case SlotState::Connected: return "connected";
    case SlotState::PendingDetach: return "pending-detach";
    case SlotState::Lost: return "lost";
    case SlotState::Failed: return "failed";
    }
    return "?";
}
const char* toString(EventType t) {
    switch (t) {
    case EventType::AttachPending: return "attach-pending";
    case EventType::Attached: return "attached";
    case EventType::DetachPending: return "detach-pending";
    case EventType::Detached: return "detached";
    case EventType::Reconnected: return "reconnected";
    case EventType::ReconnectScheduled: return "reconnect-scheduled";
    case EventType::ReconnectAttempt: return "reconnect-attempt";
    case EventType::ReconnectFailed: return "reconnect-failed";
    case EventType::FlapSuppressed: return "flap-suppressed";
    case EventType::FailSafeEngaged: return "fail-safe-engaged";
    case EventType::FailSafeCleared: return "fail-safe-cleared";
    case EventType::OutputEnableChanged: return "output-enable-changed";
    case EventType::UniverseMapped: return "universe-mapped";
    case EventType::PolicyChanged: return "policy-changed";
    case EventType::Quarantined: return "quarantined";
    }
    return "?";
}

HotplugManager::HotplugManager(Config cfg) : cfg_(validConfig(cfg) ? cfg : Config{}) {}

Error HotplugManager::configure(const Config& cfg) {
    if (!validConfig(cfg)) return fail(Error::InvalidConfig);
    cfg_ = cfg;
    while (events_.size() > cfg_.eventLogCapacity) {
        events_.erase(events_.begin());
        ++counters_.eventsDropped;
    }
    return Error::None;
}

void HotplugManager::log(double t, EventType type, const Slot& s, std::string detail) {
    events_.push_back(Event{t, type, s.id.serial, s.id.portPath, std::move(detail)});
    while (events_.size() > cfg_.eventLogCapacity) {
        events_.erase(events_.begin());
        ++counters_.eventsDropped;
    }
}

const Slot* HotplugManager::find(const std::string& key) const {
    for (const auto& s : slots_) if (!s.id.serial.empty() && s.id.serial == key) return &s;
    for (const auto& s : slots_) if (!s.id.portPath.empty() && s.id.portPath == key) return &s;
    return nullptr;
}
std::size_t HotplugManager::connectedCount() const {
    std::size_t n = 0;
    for (const auto& s : slots_) if (s.state == SlotState::Connected) ++n;
    return n;
}

Slot* HotplugManager::matchSlot(const DeviceIdentity& id, bool& bySerial) {
    bySerial = false;
    if (!id.serial.empty())
        for (auto& s : slots_)
            if (s.id.serial == id.serial) { bySerial = true; return &s; }
    if (!id.portPath.empty())
        for (auto& s : slots_)
            if (s.id.portPath == id.portPath && s.id.vid == id.vid && s.id.pid == id.pid)
                return &s;
    return nullptr;
}

bool HotplugManager::presentInLast(const Slot& s) const {
    for (const auto& d : lastSnap_) {
        if (!s.id.serial.empty() && d.id.serial == s.id.serial) return true;
        if (s.id.serial.empty() && !s.id.portPath.empty() &&
            d.id.portPath == s.id.portPath && d.id.vid == s.id.vid && d.id.pid == s.id.pid)
            return true;
    }
    return false;
}

double HotplugManager::attachDebounceFor(const Slot& s) const {
    return cfg_.attachDebounceSec * (s.quarantined ? 4.0 : 1.0);
}

void HotplugManager::declareConnected(Slot& s, double now, bool reconnect) {
    const bool wasFailSafe = s.failSafeActive;
    s.state = SlotState::Connected;
    s.stateSince = now;
    s.everConnected = true;
    s.outputEnabled = false;  // never auto-enabled, even after reconnect
    s.failSafeActive = false;
    s.failSafeLook = "none";
    s.reconnectAttempts = 0;
    s.nextRetryAt = -1.0;
    s.flapCount = 0;
    s.quarantined = false;
    if (reconnect) ++counters_.reconnects; else ++counters_.attaches;
    log(now, reconnect ? EventType::Reconnected : EventType::Attached, s,
        "output-enable OFF (explicit only)");
    if (wasFailSafe) log(now, EventType::FailSafeCleared, s);
}

void HotplugManager::declareLost(Slot& s, double now) {
    s.state = SlotState::Lost;
    s.stateSince = now;
    s.outputEnabled = false;
    s.failSafeActive = true;
    s.failSafeLook = cfg_.policy == FailSafePolicy::Blackout ? "blackout" : "hold-last-look";
    s.reconnectAttempts = 0;
    s.nextRetryAt = now + cfg_.reconnectBaseBackoffSec;
    ++counters_.detaches;
    ++counters_.failSafeEngagements;
    log(now, EventType::Detached, s);
    log(now, EventType::FailSafeEngaged, s, s.failSafeLook);
    log(now, EventType::ReconnectScheduled, s);
}

Error HotplugManager::advance(double now) {
    for (auto& s : slots_) {
        if (s.state == SlotState::PendingAttach && presentInLast(s) &&
            now - s.stateSince >= attachDebounceFor(s) - 1e-9)
            declareConnected(s, now, s.everConnected);
        else if (s.state == SlotState::PendingDetach && !presentInLast(s) &&
                 now - s.stateSince >= cfg_.detachDebounceSec - 1e-9)
            declareLost(s, now);
        else if (s.state == SlotState::Lost && !presentInLast(s)) {
            while (s.state == SlotState::Lost && s.nextRetryAt >= 0 && now >= s.nextRetryAt) {
                const double due = s.nextRetryAt;
                ++s.reconnectAttempts;
                ++counters_.reconnectAttempts;
                log(due, EventType::ReconnectAttempt, s,
                    "attempt " + std::to_string(s.reconnectAttempts));
                if (s.reconnectAttempts >= cfg_.maxReconnectAttempts) {
                    s.state = SlotState::Failed;
                    s.stateSince = due;
                    s.nextRetryAt = -1.0;
                    ++counters_.reconnectFailures;
                    log(due, EventType::ReconnectFailed, s, "max attempts; fail-safe held");
                } else {
                    const double backoff = std::min(
                        cfg_.reconnectMaxBackoffSec,
                        cfg_.reconnectBaseBackoffSec *
                            std::ldexp(1.0, s.reconnectAttempts));
                    s.nextRetryAt = due + backoff;
                    log(due, EventType::ReconnectScheduled, s);
                }
            }
        }
    }
    return Error::None;
}

namespace {
Error checkTime(bool have, double last, double now) {
    if (!std::isfinite(now) || (have && now < last)) return Error::InvalidTime;
    return Error::None;
}
}  // namespace

Error HotplugManager::tick(double now) {
    if (auto e = checkTime(haveTime_, lastNow_, now); e != Error::None) return fail(e);
    haveTime_ = true;
    lastNow_ = now;
    return advance(now);
}

Error HotplugManager::ingestSnapshot(const std::vector<EnumeratedDevice>& snap, double now) {
    if (auto e = checkTime(haveTime_, lastNow_, now); e != Error::None) return fail(e);
    if (snap.size() > cfg_.maxDevices) return fail(Error::CapacityExceeded);
    for (std::size_t i = 0; i < snap.size(); ++i) {
        if (!validDevice(snap[i].id)) return fail(Error::InvalidDevice);
        for (std::size_t j = i + 1; j < snap.size(); ++j) {
            if (!snap[i].id.serial.empty() && snap[i].id.serial == snap[j].id.serial)
                return fail(Error::DuplicateSerial);
            if (!snap[i].id.portPath.empty() && snap[i].id.portPath == snap[j].id.portPath)
                return fail(Error::DuplicatePort);
        }
    }
    // Capacity pre-check so a rejected snapshot mutates nothing.
    std::size_t fresh = 0;
    for (const auto& d : snap) { bool b; if (!matchSlot(d.id, b)) ++fresh; }
    if (slots_.size() + fresh > cfg_.maxDevices) return fail(Error::CapacityExceeded);

    haveTime_ = true;
    lastNow_ = now;
    advance(now);  // timers against previous snapshot

    auto inSnap = [&](const Slot& s) {
        for (const auto& d : snap) {
            if (!s.id.serial.empty() && d.id.serial == s.id.serial) return true;
            if (s.id.serial.empty() && !s.id.portPath.empty() &&
                d.id.portPath == s.id.portPath && d.id.vid == s.id.vid &&
                d.id.pid == s.id.pid)
                return true;
        }
        return false;
    };
    auto noteFlap = [&](Slot& s) {
        if (s.lastFlapAt < 0 || now - s.lastFlapAt > cfg_.flapWindowSec) s.flapCount = 0;
        ++s.flapCount;
        s.lastFlapAt = now;
        ++counters_.flapsSuppressed;
        log(now, EventType::FlapSuppressed, s);
        if (s.flapCount > cfg_.maxFlapsInWindow && !s.quarantined) {
            s.quarantined = true;
            log(now, EventType::Quarantined, s, "attach debounce x4");
        }
    };

    for (const auto& d : snap) {
        bool bySerial;
        Slot* s = matchSlot(d.id, bySerial);
        if (!s) {
            Slot ns;
            ns.id = d.id;
            ns.state = SlotState::PendingAttach;
            ns.stateSince = now;
            slots_.push_back(std::move(ns));
            log(now, EventType::AttachPending, slots_.back(), "new device");
            continue;
        }
        const std::string oldPort = s->id.portPath;
        s->id = d.id;  // serial match may land on a new port: mapping follows
        switch (s->state) {
        case SlotState::Connected: break;
        case SlotState::PendingDetach:
            s->state = SlotState::Connected;
            s->stateSince = now;
            noteFlap(*s);  // brief dropout inside grace: show uninterrupted
            break;
        case SlotState::PendingAttach: break;  // debounce timer keeps running
        case SlotState::Empty:
        case SlotState::Lost:
        case SlotState::Failed:
            s->state = SlotState::PendingAttach;
            s->stateSince = now;
            s->nextRetryAt = -1.0;
            log(now, EventType::AttachPending, *s,
                s->everConnected
                    ? (bySerial ? "reconnect candidate (serial match, port " + oldPort +
                                      " -> " + d.id.portPath + ")"
                                : "reconnect candidate (port match)")
                    : "known device");
            break;
        }
    }
    for (std::size_t i = 0; i < slots_.size();) {
        Slot& s = slots_[i];
        if (inSnap(s)) { ++i; continue; }
        if (s.state == SlotState::Connected) {
            s.state = SlotState::PendingDetach;
            s.stateSince = now;
            log(now, EventType::DetachPending, s, "grace before loss declared");
            ++i;
        } else if (s.state == SlotState::PendingAttach) {
            noteFlap(s);  // vanished before debounce: never attached
            if (s.everConnected) {
                s.state = SlotState::Lost;  // fail-safe already engaged
                s.stateSince = now;
                s.nextRetryAt = now + cfg_.reconnectBaseBackoffSec;
                log(now, EventType::ReconnectScheduled, s);
                ++i;
            } else if (!s.universes.empty()) {
                s.state = SlotState::Empty;  // keep pre-mapping
                s.stateSince = now;
                ++i;
            } else {
                slots_.erase(slots_.begin() + static_cast<long>(i));
            }
        } else {
            ++i;
        }
    }
    lastSnap_ = snap;
    ++counters_.snapshots;
    advance(now);  // zero-debounce configs settle immediately
    return Error::None;
}

Error HotplugManager::assignUniverses(const std::string& key,
                                      const std::vector<int>& universes) {
    if (key.empty()) return fail(Error::UnknownDevice);
    for (std::size_t i = 0; i < universes.size(); ++i) {
        if (universes[i] < 1 || universes[i] > 32768) return fail(Error::InvalidUniverse);
        for (std::size_t j = i + 1; j < universes.size(); ++j)
            if (universes[i] == universes[j]) return fail(Error::InvalidUniverse);
    }
    Slot* target = nullptr;
    for (auto& s : slots_) if (s.id.serial == key) target = &s;
    if (!target) for (auto& s : slots_) if (s.id.portPath == key) target = &s;
    for (const auto& s : slots_) {
        if (&s == target) continue;
        for (int u : universes)
            if (std::find(s.universes.begin(), s.universes.end(), u) != s.universes.end())
                return fail(Error::UniverseConflict);
    }
    if (!target) {
        if (slots_.size() >= cfg_.maxDevices) return fail(Error::CapacityExceeded);
        Slot ns;
        ns.id.serial = key;  // pre-mapping keyed by serial
        ns.stateSince = lastNow_;
        slots_.push_back(std::move(ns));
        target = &slots_.back();
    }
    target->universes = universes;
    log(lastNow_, EventType::UniverseMapped, *target,
        std::to_string(universes.size()) + " universe(s)");
    return Error::None;
}

Error HotplugManager::setOutputEnabled(const std::string& key, bool on) {
    Slot* s = nullptr;
    for (auto& x : slots_) if (x.id.serial == key) s = &x;
    if (!s) for (auto& x : slots_) if (x.id.portPath == key) s = &x;
    if (!s) return fail(Error::UnknownDevice);
    if (on && s->state != SlotState::Connected) return fail(Error::NotConnected);
    s->outputEnabled = on;
    log(lastNow_, EventType::OutputEnableChanged, *s, on ? "ON (explicit, modelled)" : "OFF");
    return Error::None;
}

Error HotplugManager::setPolicy(FailSafePolicy p) {
    if (p != FailSafePolicy::HoldLastLook && p != FailSafePolicy::Blackout)
        return fail(Error::InvalidPolicy);
    cfg_.policy = p;
    for (auto& s : slots_)
        if (s.failSafeActive)
            s.failSafeLook = p == FailSafePolicy::Blackout ? "blackout" : "hold-last-look";
    Slot dummy;
    log(lastNow_, EventType::PolicyChanged, dummy,
        p == FailSafePolicy::Blackout ? "blackout" : "hold-last-look");
    return Error::None;
}

Error HotplugManager::resetFailed(const std::string& key) {
    Slot* s = nullptr;
    for (auto& x : slots_) if (x.id.serial == key) s = &x;
    if (!s) for (auto& x : slots_) if (x.id.portPath == key) s = &x;
    if (!s) return fail(Error::UnknownDevice);
    if (s->state != SlotState::Failed) return fail(Error::InvalidState);
    s->state = SlotState::Lost;
    s->stateSince = lastNow_;
    s->reconnectAttempts = 0;
    s->nextRetryAt = lastNow_ + cfg_.reconnectBaseBackoffSec;
    log(lastNow_, EventType::ReconnectScheduled, *s, "manual reset");
    return Error::None;
}

}  // namespace lumen::hotplug
