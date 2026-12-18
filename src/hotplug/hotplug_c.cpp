#include "lumen/hotplug/hotplug.hpp"
#include "lumen/hotplug/hotplug_c.h"
#include <cstdio>
#include <string>
#include <vector>
using namespace lumen::hotplug;
struct lumen_hotplug {
    HotplugManager mgr;
    std::vector<EnumeratedDevice> bus;  // virtual enumeration source
    int ingest(double now) { return (int)mgr.ingestSnapshot(bus, now); }
};
extern "C" {
lumen_hotplug* lumen_hotplug_create(void) { return new lumen_hotplug(); }
void lumen_hotplug_destroy(lumen_hotplug* p) { delete p; }
int lumen_hotplug_plug(lumen_hotplug* p, const char* serial, const char* port,
                       int vid, int pid, double now) {
    if (!p || !serial || !port) return 2;
    for (auto& d : p->bus)
        if (d.id.serial == serial) { d.id.portPath = port; return p->ingest(now); }
    p->bus.push_back(EnumeratedDevice{DeviceIdentity{(std::uint16_t)vid,
        (std::uint16_t)pid, serial, port, "SIM USB-DMX adapter"}});
    int rc = p->ingest(now);
    if (rc != 0) p->bus.pop_back();
    return rc;
}
int lumen_hotplug_unplug(lumen_hotplug* p, const char* serial, double now) {
    if (!p || !serial) return 2;
    for (std::size_t i = 0; i < p->bus.size(); ++i)
        if (p->bus[i].id.serial == serial) {
            auto saved = p->bus[i];
            p->bus.erase(p->bus.begin() + (long)i);
            int rc = p->ingest(now);
            if (rc != 0) p->bus.insert(p->bus.begin() + (long)i, saved);
            return rc;
        }
    return 5;  // UnknownDevice
}
int lumen_hotplug_tick(lumen_hotplug* p, double now) {
    return p ? (int)p->mgr.tick(now) : 2;
}
int lumen_hotplug_assign(lumen_hotplug* p, const char* serial, int universe) {
    if (!p || !serial) return 2;
    std::vector<int> u;
    if (const Slot* s = p->mgr.find(serial)) u = s->universes;
    u.push_back(universe);
    return (int)p->mgr.assignUniverses(serial, u);
}
int lumen_hotplug_set_policy(lumen_hotplug* p, int policy) {
    if (!p || (policy != 0 && policy != 1)) return 11;
    return (int)p->mgr.setPolicy((FailSafePolicy)policy);
}
int lumen_hotplug_connected(lumen_hotplug* p) {
    return p ? (int)p->mgr.connectedCount() : 0;
}
int lumen_hotplug_slots(lumen_hotplug* p) {
    return p ? (int)p->mgr.slots().size() : 0;
}
int lumen_hotplug_slot(lumen_hotplug* p, int idx, char* buf, int bufsize) {
    if (!p || !buf || bufsize < 8 || idx < 0 || idx >= (int)p->mgr.slots().size())
        return 1;
    const Slot& s = p->mgr.slots()[(std::size_t)idx];
    std::string uni;
    for (std::size_t i = 0; i < s.universes.size(); ++i) {
        if (i) uni += ",";
        uni += std::to_string(s.universes[i]);
    }
    std::snprintf(buf, (std::size_t)bufsize, "%s|%s|%s|%s|%d|%s",
                  s.id.serial.c_str(), s.id.portPath.c_str(), toString(s.state),
                  uni.c_str(), s.outputEnabled ? 1 : 0, s.failSafeLook.c_str());
    return 0;
}
int lumen_hotplug_counters(lumen_hotplug* p, long long* out, int n) {
    if (!p || !out || n < 8) return 1;
    Counters c = p->mgr.counters();
    out[0] = (long long)c.attaches; out[1] = (long long)c.detaches;
    out[2] = (long long)c.reconnects; out[3] = (long long)c.flapsSuppressed;
    out[4] = (long long)c.failSafeEngagements;
    out[5] = (long long)c.reconnectAttempts;
    out[6] = (long long)c.reconnectFailures; out[7] = (long long)c.errors;
    return 0;
}
int lumen_hotplug_last_event(lumen_hotplug* p, char* buf, int bufsize) {
    if (!p || !buf || bufsize < 8) return 1;
    if (p->mgr.events().empty()) { std::snprintf(buf, (std::size_t)bufsize, "-"); return 0; }
    const Event& e = p->mgr.events().back();
    std::snprintf(buf, (std::size_t)bufsize, "t=%.1f %s %s %s", e.t,
                  toString(e.type), e.serial.c_str(), e.detail.c_str());
    return 0;
}
}  // extern "C"
