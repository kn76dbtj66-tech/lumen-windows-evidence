#include "lumen/nethotplug/nethotplug.hpp"
#include "lumen/nethotplug/nethotplug_c.h"

#include <cstdio>
#include <cstdlib>
#include <string>

struct lumen_nethotplug { lumen::nethotplug::NodeRegistry reg; };
namespace nh = lumen::nethotplug;

namespace {
int copyOut(const std::string& s, char* buf, int cap) {
    if (!buf || cap <= 0) return 1;
    std::snprintf(buf, std::size_t(cap), "%s", s.c_str());
    return 0;
}
}  // namespace

extern "C" {
lumen_nethotplug* lumen_nethotplug_create(void) { return new lumen_nethotplug(); }
void lumen_nethotplug_destroy(lumen_nethotplug* p) { delete p; }

int lumen_nethotplug_announce(lumen_nethotplug* p, const char* mac,
                              const char* ip, const char* short_name,
                              const char* long_name, const char* firmware,
                              const char* universes_csv, int protocol,
                              double now) {
    if (!p || !mac || !ip || !short_name || !firmware) return 1;
    if (protocol != 0 && protocol != 1) return int(nh::Error::InvalidProtocol);
    nh::Announcement a;
    a.mac = mac; a.ip = ip; a.shortName = short_name;
    a.longName = long_name ? long_name : "";
    a.firmware = firmware;
    a.protocol = protocol == 1 ? nh::Protocol::Sacn : nh::Protocol::ArtNet;
    std::string csv = universes_csv ? universes_csv : "";
    std::size_t start = 0;
    while (start < csv.size()) {
        std::size_t comma = csv.find(',', start);
        std::string tok = csv.substr(
            start, comma == std::string::npos ? std::string::npos
                                              : comma - start);
        if (!tok.empty()) a.universes.push_back(std::atoi(tok.c_str()));
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return int(p->reg.announce(a, now).error);
}

int lumen_nethotplug_tick(lumen_nethotplug* p, double now) {
    if (!p) return 1;
    nh::RegistryDiff diff;
    return int(p->reg.tick(now, diff));
}

int lumen_nethotplug_scan(lumen_nethotplug* p, double now, int* targets) {
    if (!p) return 1;
    std::vector<std::uint64_t> t;
    nh::Error e = p->reg.requestRediscovery(now, t);
    if (targets) *targets = int(t.size());
    return int(e);
}

int lumen_nethotplug_assign(lumen_nethotplug* p, long long node_id,
                            int announced, int logical) {
    if (!p || node_id < 0) return 1;
    return int(p->reg.assignMapping(std::uint64_t(node_id), announced, logical));
}

int lumen_nethotplug_nodes(lumen_nethotplug* p) {
    return p ? int(p->reg.nodes().size()) : 0;
}

int lumen_nethotplug_node_row(lumen_nethotplug* p, int i, char* buf, int cap) {
    if (!p || i < 0) return 1;
    auto nodes = p->reg.nodes();
    if (i >= int(nodes.size())) return 1;
    const auto& n = nodes[std::size_t(i)];
    std::string map;
    for (int u : n.announcedUniverses) {
        if (!map.empty()) map += ",";
        map += "U" + std::to_string(u);
        auto it = n.mapping.find(u);
        map += it == n.mapping.end() ? "->-" : "->" + std::to_string(it->second);
    }
    if (map.empty()) map = "-";
    return copyOut(std::to_string(n.id) + "|" + n.mac + "|" + n.ip + "|" +
                       n.shortName + "|" + nh::toString(n.state) + "|" +
                       nh::toString(n.protocol) + "|" + map + "|out" +
                       (n.outputEnabled ? "1" : "0") + "|" + n.firmware +
                       (n.universeConflict ? "|conflict" : ""),
                   buf, cap);
}

int lumen_nethotplug_counters(lumen_nethotplug* p, long long* out, int cap) {
    if (!p || !out || cap < 12) return 1;
    auto d = p->reg.diagnostics();
    long long v[12] = {static_cast<long long>(d.online), static_cast<long long>(d.stale),
                       static_cast<long long>(d.expired), static_cast<long long>(d.discovered),
                       static_cast<long long>(d.rediscoveredByMac + d.rediscoveredByIpName),
                       static_cast<long long>(d.expiries), static_cast<long long>(d.duplicateIp),
                       static_cast<long long>(d.identityConflicts),
                       static_cast<long long>(d.universeConflicts), static_cast<long long>(d.probesDue),
                       static_cast<long long>(d.errors), static_cast<long long>(d.announces)};
    for (int i = 0; i < 12; ++i) out[i] = v[i];
    return 0;
}

int lumen_nethotplug_last_event(lumen_nethotplug* p, char* buf, int cap) {
    if (!p) return 1;
    const auto& ev = p->reg.events();
    if (ev.empty()) return copyOut("-", buf, cap);
    const auto& e = ev.back();
    return copyOut(std::string(nh::toString(e.kind)) + " " + e.detail, buf, cap);
}

int lumen_nethotplug_output_enabled(lumen_nethotplug*) { return 0; }
}  // extern "C"
