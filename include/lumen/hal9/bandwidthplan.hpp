#pragma once
// LUMEN hal9 -- network bandwidth planning (depth layer).
//
// hal7 planned addresses and latency; this module plans whether the wire
// can carry the show: per-protocol frame sizes (Art-Net / sACN / RDM-over-
// IP / generic), packets-per-second at a refresh rate, unicast fan-out vs
// multicast with/without IGMP snooping (flooding), per-link utilisation
// vs a planning target, MTU/fragmentation, switch backplane totals, and
// "how many universes fit on this link" inversion.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here opens
// a socket, joins a multicast group, probes a network, transmits a packet,
// or enables output. Overhead constants are documented planning estimates.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal9 {

enum class StreamProtocol { ArtNet, Sacn, RdmNet, GenericUdp };
[[nodiscard]] const char* streamProtocolName(StreamProtocol p);

// Bytes on the wire for one universe frame: protocol header + slots +
// UDP/IP + Ethernet header/FCS + preamble/IFG allowance (20 B).
//   Art-Net ArtDMX header 18 B; sACN (E1.31) root/framing/DMP ~126 B;
//   RDMnet/LLRP-style envelope ~64 B (planning estimate); generic UDP 0.
// Slots are clamped to 0..512 for the size model (validation flags >512).
[[nodiscard]] std::size_t frameBytes(StreamProtocol p, int slots, bool vlanTagged = false);
// Bits per second for one copy of a stream at `refreshHz`.
[[nodiscard]] double streamBitsPerSecond(StreamProtocol p, int slots, double refreshHz,
                                         bool vlanTagged = false);

struct UniverseStream {
    std::string id;
    StreamProtocol protocol = StreamProtocol::Sacn;
    std::string linkId;
    int slots = 512;
    double refreshHz = 40.0;
    bool multicast = true;
    int destinations = 1;    // unicast receivers (copies on the link)
    int floodPorts = 8;      // ports a non-snooped multicast floods to
    bool vlanTagged = false;
    int criticality = 3;     // 1..5
};

struct NetworkLink {
    std::string id;
    double capacityMbps = 1000.0;
    double targetUtilisation = 0.7;  // planning ceiling, (0,1]
    bool igmpSnooping = true;
    int mtuBytes = 1500;
};

enum class LinkVerdict { Comfortable, Tight, Saturated, OverCapacity };
[[nodiscard]] const char* linkVerdictName(LinkVerdict v);

// Copies of a stream actually traversing its link: unicast = destinations,
// multicast = 1 with snooping, floodPorts without.
[[nodiscard]] int effectiveCopies(const UniverseStream& stream, const NetworkLink& link);
[[nodiscard]] double streamMbpsOnLink(const UniverseStream& stream, const NetworkLink& link);

struct LinkEvaluation {
    double totalMbps = 0.0;
    double utilisation = 0.0;        // total / capacity
    double headroomMbps = 0.0;       // target*capacity - total (may be < 0)
    double packetsPerSecond = 0.0;   // copies included
    std::size_t streamCount = 0;
    LinkVerdict verdict = LinkVerdict::Comfortable;
    std::vector<hal2::Issue> issues;
};
// Verdict: utilisation > 1 OverCapacity, > target Saturated when above
// target but <= 1... precisely: >1 OverCapacity, >target Tight is wrong
// word for show use, so: >target and <=0.9 Tight, >0.9 Saturated.
[[nodiscard]] LinkEvaluation evaluateLink(const NetworkLink& link,
                                          const std::vector<UniverseStream>& streams);

// Whole universes of one shape that fit under the link's target ceiling.
// 0 when a single stream does not fit / inputs are degenerate.
[[nodiscard]] int maxUniverses(const NetworkLink& link, StreamProtocol p, int slots,
                               double refreshHz, bool multicast = true,
                               int destinations = 1);

struct SwitchFabric {
    double backplaneGbps = 10.0;
    double oversubscriptionTarget = 1.0;  // sum(link capacity)/backplane ceiling
};
struct FabricEvaluation {
    double summedLinkGbps = 0.0;
    double summedLoadMbps = 0.0;
    double oversubscription = 0.0;
    bool withinTarget = true;
    std::vector<hal2::Issue> issues;
};

class BandwidthPlan {
public:
    bool addLink(const NetworkLink& link, std::string* error = nullptr);
    bool addStream(const UniverseStream& stream, std::string* error = nullptr);
    bool removeLink(const std::string& id);
    bool removeStream(const std::string& id);
    [[nodiscard]] const std::vector<NetworkLink>& links() const { return links_; }
    [[nodiscard]] const std::vector<UniverseStream>& streams() const { return streams_; }
    [[nodiscard]] const NetworkLink* findLink(const std::string& id) const;
    [[nodiscard]] std::vector<UniverseStream> streamsOn(const std::string& linkId) const;

    [[nodiscard]] double totalMbps() const;  // all links, copies included
    [[nodiscard]] std::optional<std::string> worstLinkId() const;  // max utilisation
    [[nodiscard]] FabricEvaluation evaluateFabric(const SwitchFabric& fabric) const;
    // What-if copy with every refresh rate scaled (plan itself unchanged).
    [[nodiscard]] BandwidthPlan withRefreshScale(double factor) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    std::vector<NetworkLink> links_;
    std::vector<UniverseStream> streams_;
};

}  // namespace lumen::hal9
