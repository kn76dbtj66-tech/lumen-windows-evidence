// LUMEN hal9 bandwidth implementation. Arithmetic only: no socket opened,
// no multicast joined, no packet transmitted (AGENTS.md S39).
#include "lumen/hal9/bandwidthplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal9 {
namespace {

hal2::Issue issue(hal2::Severity sev, const char* code, std::string msg, std::string ctx) {
    return {sev, code, std::move(msg), std::move(ctx)};
}
std::string fmt2(const char* pattern, double a, double b) {
    char buf[192];
    std::snprintf(buf, sizeof buf, pattern, a, b);
    return buf;
}
// Ethernet wire overhead beyond the IP packet: 14 header + 4 FCS + 8
// preamble/SFD + 12 inter-frame gap = 38; UDP 8 + IPv4 20 = 28.
constexpr std::size_t kEthOverhead = 38;
constexpr std::size_t kUdpIpOverhead = 28;

}  // namespace

const char* streamProtocolName(StreamProtocol p) {
    switch (p) {
        case StreamProtocol::ArtNet: return "art-net";
        case StreamProtocol::Sacn: return "sacn";
        case StreamProtocol::RdmNet: return "rdmnet";
        case StreamProtocol::GenericUdp: return "generic-udp";
    }
    return "?";
}
const char* linkVerdictName(LinkVerdict v) {
    switch (v) {
        case LinkVerdict::Comfortable: return "comfortable";
        case LinkVerdict::Tight: return "tight";
        case LinkVerdict::Saturated: return "saturated";
        case LinkVerdict::OverCapacity: return "over-capacity";
    }
    return "?";
}

std::size_t frameBytes(StreamProtocol p, int slots, bool vlanTagged) {
    std::size_t header = 0;
    switch (p) {
        case StreamProtocol::ArtNet: header = 18; break;    // ArtDMX header
        case StreamProtocol::Sacn: header = 126; break;     // E1.31 layers to DMP
        case StreamProtocol::RdmNet: header = 64; break;    // planning estimate
        case StreamProtocol::GenericUdp: header = 0; break;
    }
    const std::size_t payload = static_cast<std::size_t>(std::clamp(slots, 0, 512));
    return header + payload + kUdpIpOverhead + kEthOverhead + (vlanTagged ? 4 : 0);
}
double streamBitsPerSecond(StreamProtocol p, int slots, double refreshHz, bool vlanTagged) {
    if (!std::isfinite(refreshHz) || refreshHz <= 0.0) return 0.0;
    return static_cast<double>(frameBytes(p, slots, vlanTagged)) * 8.0 * refreshHz;
}

int effectiveCopies(const UniverseStream& s, const NetworkLink& link) {
    if (s.multicast) return link.igmpSnooping ? 1 : std::max(1, s.floodPorts);
    return std::max(0, s.destinations);
}
double streamMbpsOnLink(const UniverseStream& s, const NetworkLink& link) {
    return streamBitsPerSecond(s.protocol, s.slots, s.refreshHz, s.vlanTagged) *
           effectiveCopies(s, link) / 1e6;
}

LinkEvaluation evaluateLink(const NetworkLink& link,
                            const std::vector<UniverseStream>& streams) {
    LinkEvaluation e;
    e.streamCount = streams.size();
    bool anyFloodedMulticast = false;
    for (const auto& s : streams) {
        e.totalMbps += streamMbpsOnLink(s, link);
        if (std::isfinite(s.refreshHz) && s.refreshHz > 0.0)
            e.packetsPerSecond += s.refreshHz * effectiveCopies(s, link);
        if (s.multicast && !link.igmpSnooping) anyFloodedMulticast = true;
        const std::size_t ipPacket = frameBytes(s.protocol, s.slots, s.vlanTagged) - kEthOverhead;
        if (link.mtuBytes > 0 && ipPacket > static_cast<std::size_t>(link.mtuBytes))
            e.issues.push_back(issue(hal2::Severity::Warning, "bw.mtu-fragmentation",
                "stream '" + s.id + "' IP packet exceeds link MTU and would fragment", s.id));
        if (s.slots > 512 || s.slots < 0)
            e.issues.push_back(issue(hal2::Severity::Error, "bw.bad-slots",
                                     "slots must be in [0,512]", s.id));
        if (!(s.refreshHz > 0.0) || !std::isfinite(s.refreshHz))
            e.issues.push_back(issue(hal2::Severity::Error, "bw.bad-refresh",
                                     "refresh rate must be positive", s.id));
        else if (s.refreshHz > 60.0)
            e.issues.push_back(issue(hal2::Severity::Warning, "bw.refresh-very-high",
                fmt2("refresh %.0f Hz is above typical DMX universe rates (%.0f pps one copy)",
                     s.refreshHz, s.refreshHz), s.id));
        if (!s.multicast && s.destinations < 1)
            e.issues.push_back(issue(hal2::Severity::Error, "bw.no-destinations",
                                     "unicast stream has no destinations", s.id));
        if (!s.multicast && s.destinations >= 4)
            e.issues.push_back(issue(hal2::Severity::Info, "bw.consider-multicast",
                "unicast fan-out to many receivers; multicast would cut link load", s.id));
    }
    const double capacity = std::max(0.0, std::isfinite(link.capacityMbps) ? link.capacityMbps : 0.0);
    const double target = std::clamp(std::isfinite(link.targetUtilisation)
                                         ? link.targetUtilisation : 0.7, 0.0, 1.0);
    e.utilisation = capacity > 0.0 ? e.totalMbps / capacity : 0.0;
    e.headroomMbps = target * capacity - e.totalMbps;
    if (capacity <= 0.0)
        e.issues.push_back(issue(hal2::Severity::Error, "bw.bad-capacity",
                                 "link capacity must be positive", link.id));
    if (e.utilisation > 1.0)
        e.issues.push_back(issue(hal2::Severity::Error, "bw.link-over-capacity",
            fmt2("load %.2f Mbps exceeds capacity %.0f Mbps", e.totalMbps, capacity), link.id));
    else if (e.utilisation > target)
        e.issues.push_back(issue(hal2::Severity::Warning, "bw.link-over-target",
            fmt2("utilisation %.0f%% above planning target %.0f%%",
                 100.0 * e.utilisation, 100.0 * target), link.id));
    if (anyFloodedMulticast)
        e.issues.push_back(issue(hal2::Severity::Warning, "bw.multicast-flooding",
            "multicast without IGMP snooping floods every port; load modelled as flooded",
            link.id));
    if (e.packetsPerSecond > 100000.0)
        e.issues.push_back(issue(hal2::Severity::Warning, "bw.packet-rate-high",
            fmt2("%.0f packets/s may stress small switches/nodes (planning heuristic %.0f)",
                 e.packetsPerSecond, 100000.0), link.id));

    if (e.utilisation > 1.0) e.verdict = LinkVerdict::OverCapacity;
    else if (e.utilisation > 0.9) e.verdict = LinkVerdict::Saturated;
    else if (e.utilisation > target) e.verdict = LinkVerdict::Tight;
    else e.verdict = LinkVerdict::Comfortable;
    return e;
}

int maxUniverses(const NetworkLink& link, StreamProtocol p, int slots, double refreshHz,
                 bool multicast, int destinations) {
    UniverseStream probe;
    probe.protocol = p;
    probe.slots = slots;
    probe.refreshHz = refreshHz;
    probe.multicast = multicast;
    probe.destinations = destinations;
    const double per = streamMbpsOnLink(probe, link);
    const double budget = std::max(0.0, link.capacityMbps) *
                          std::clamp(link.targetUtilisation, 0.0, 1.0);
    if (per <= 0.0 || budget <= 0.0) return 0;
    return static_cast<int>(std::floor(budget / per));
}

bool BandwidthPlan::addLink(const NetworkLink& link, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (!hal2::isValidId(link.id)) return fail("invalid link id");
    if (findLink(link.id)) return fail("duplicate link id");
    links_.push_back(link);
    return true;
}
bool BandwidthPlan::addStream(const UniverseStream& s, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (!hal2::isValidId(s.id)) return fail("invalid stream id");
    for (const auto& x : streams_) if (x.id == s.id) return fail("duplicate stream id");
    streams_.push_back(s);
    return true;
}
bool BandwidthPlan::removeLink(const std::string& id) {
    const auto before = links_.size();
    std::erase_if(links_, [&](const NetworkLink& l) { return l.id == id; });
    return links_.size() != before;
}
bool BandwidthPlan::removeStream(const std::string& id) {
    const auto before = streams_.size();
    std::erase_if(streams_, [&](const UniverseStream& s) { return s.id == id; });
    return streams_.size() != before;
}
const NetworkLink* BandwidthPlan::findLink(const std::string& id) const {
    for (const auto& l : links_) if (l.id == id) return &l;
    return nullptr;
}
std::vector<UniverseStream> BandwidthPlan::streamsOn(const std::string& linkId) const {
    std::vector<UniverseStream> out;
    for (const auto& s : streams_) if (s.linkId == linkId) out.push_back(s);
    return out;
}
double BandwidthPlan::totalMbps() const {
    double t = 0.0;
    for (const auto& l : links_) t += evaluateLink(l, streamsOn(l.id)).totalMbps;
    return t;
}
std::optional<std::string> BandwidthPlan::worstLinkId() const {
    std::optional<std::string> worst;
    double worstUtil = -1.0;
    for (const auto& l : links_) {
        const double u = evaluateLink(l, streamsOn(l.id)).utilisation;
        if (u > worstUtil) { worstUtil = u; worst = l.id; }
    }
    return worst;
}
FabricEvaluation BandwidthPlan::evaluateFabric(const SwitchFabric& fabric) const {
    FabricEvaluation e;
    for (const auto& l : links_) {
        e.summedLinkGbps += std::max(0.0, l.capacityMbps) / 1000.0;
        e.summedLoadMbps += evaluateLink(l, streamsOn(l.id)).totalMbps;
    }
    e.oversubscription = fabric.backplaneGbps > 0.0
                             ? e.summedLinkGbps / fabric.backplaneGbps : 0.0;
    e.withinTarget = e.oversubscription <= fabric.oversubscriptionTarget;
    if (!e.withinTarget)
        e.issues.push_back(issue(hal2::Severity::Warning, "bw.fabric-oversubscribed",
            fmt2("summed link capacity is %.2fx backplane (target %.2fx)",
                 e.oversubscription, fabric.oversubscriptionTarget), "fabric"));
    if (fabric.backplaneGbps > 0.0 && e.summedLoadMbps / 1000.0 > fabric.backplaneGbps)
        e.issues.push_back(issue(hal2::Severity::Error, "bw.fabric-load-over-backplane",
            fmt2("modelled load %.2f Gbps exceeds backplane %.2f Gbps",
                 e.summedLoadMbps / 1000.0, fabric.backplaneGbps), "fabric"));
    return e;
}
BandwidthPlan BandwidthPlan::withRefreshScale(double factor) const {
    BandwidthPlan copy = *this;
    if (std::isfinite(factor) && factor > 0.0)
        for (auto& s : copy.streams_) s.refreshHz *= factor;
    return copy;
}
std::vector<hal2::Issue> BandwidthPlan::validate() const {
    std::vector<hal2::Issue> out;
    for (const auto& s : streams_) {
        if (!findLink(s.linkId))
            out.push_back(issue(hal2::Severity::Error, "bw.unknown-link",
                                "stream '" + s.id + "' references unknown link '" + s.linkId + "'",
                                s.id));
        if (s.criticality < 1 || s.criticality > 5)
            out.push_back(issue(hal2::Severity::Warning, "bw.bad-criticality",
                                "criticality should be 1..5", s.id));
    }
    for (const auto& l : links_) {
        auto ev = evaluateLink(l, streamsOn(l.id));
        out.insert(out.end(), ev.issues.begin(), ev.issues.end());
        if (streamsOn(l.id).empty())
            out.push_back(issue(hal2::Severity::Info, "bw.empty-link",
                                "link carries no streams", l.id));
        if (!(l.targetUtilisation > 0.0 && l.targetUtilisation <= 1.0))
            out.push_back(issue(hal2::Severity::Error, "bw.bad-target",
                                "target utilisation must be in (0,1]", l.id));
    }
    return out;
}
std::string BandwidthPlan::summary() const {
    std::string s = "Bandwidth plan: " + std::to_string(links_.size()) + " links, " +
                    std::to_string(streams_.size()) + " streams\n";
    char buf[256];
    for (const auto& l : links_) {
        const auto e = evaluateLink(l, streamsOn(l.id));
        std::snprintf(buf, sizeof buf,
                      "  %s: %.2f / %.0f Mbps (%.1f%%), %.0f pps, headroom %.2f Mbps, %s\n",
                      l.id.c_str(), e.totalMbps, l.capacityMbps, 100.0 * e.utilisation,
                      e.packetsPerSecond, e.headroomMbps, linkVerdictName(e.verdict));
        s += buf;
    }
    std::snprintf(buf, sizeof buf, "  total modelled load %.2f Mbps\n", totalMbps());
    s += buf;
    return s;
}
std::string BandwidthPlan::toCsv() const {
    std::string s = "link,capacity_mbps,streams,total_mbps,utilisation,headroom_mbps,"
                    "packets_per_second,verdict\n";
    char buf[320];
    for (const auto& l : links_) {
        const auto e = evaluateLink(l, streamsOn(l.id));
        std::snprintf(buf, sizeof buf, "%s,%.0f,%zu,%.3f,%.4f,%.3f,%.0f,%s\n",
                      l.id.c_str(), l.capacityMbps, e.streamCount, e.totalMbps,
                      e.utilisation, e.headroomMbps, e.packetsPerSecond,
                      linkVerdictName(e.verdict));
        s += buf;
    }
    return s;
}

}  // namespace lumen::hal9
