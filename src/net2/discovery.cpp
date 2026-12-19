#include "lumen/net2/discovery.hpp"

#include <algorithm>
#include <set>

namespace lumen::net2 {

const char* protocolName(Protocol p) {
    return p == Protocol::ArtNet ? "Art-Net" : "sACN";
}

std::optional<ArtNetPortAddress> ArtNetPortAddress::from15Bit(std::uint16_t v) {
    if (v > 0x7FFF) return std::nullopt;
    return ArtNetPortAddress{static_cast<std::uint8_t>((v >> 8) & 0x7F),
                             static_cast<std::uint8_t>((v >> 4) & 0x0F),
                             static_cast<std::uint8_t>(v & 0x0F)};
}
std::string ArtNetPortAddress::toString() const {
    return std::to_string(net) + ":" + std::to_string(subnet) + ":" +
           std::to_string(universe);
}

Result ArtPollReply::validate() const {
    if (ip.isUnspecified() || ip.isMulticast() || ip.isBroadcast())
        return Result::fail("ArtPollReply: invalid node IP " + ip.toString());
    if (udpPort == 0) return Result::fail("ArtPollReply: UDP port is 0");
    if (!mac.isZero() && (mac.isBroadcast() || mac.isMulticast()))
        return Result::fail("ArtPollReply: invalid MAC " + mac.toString());
    if (!validDisplayName(shortName, 17))
        return Result::fail("ArtPollReply: short name must be 1..17 printable chars");
    if (!longName.empty() && !validDisplayName(longName, 63))
        return Result::fail("ArtPollReply: long name must be <=63 printable chars");
    if (netSwitch > 127) return Result::fail("ArtPollReply: NetSwitch > 127");
    if (subSwitch > 15) return Result::fail("ArtPollReply: SubSwitch > 15");
    if (ports.empty() || ports.size() > 4)
        return Result::fail("ArtPollReply: port count must be 1..4");
    for (const auto& p : ports)
        if (!p.input && !p.output)
            return Result::fail("ArtPollReply: port is neither input nor output");
    if (bindIndex == 0) return Result::fail("ArtPollReply: BindIndex starts at 1");
    return Result::success();
}

std::optional<ArtNetPortAddress> ArtPollReply::portAddress(std::size_t i) const {
    if (i >= ports.size() || netSwitch > 127) return std::nullopt;
    const std::uint8_t low = ports[i].subnetUniverse;
    return ArtNetPortAddress{netSwitch, static_cast<std::uint8_t>(low >> 4),
                             static_cast<std::uint8_t>(low & 0x0F)};
}

static std::vector<ArtNetPortAddress> universesOf(const ArtPollReply& r,
                                                  bool outputs) {
    std::set<ArtNetPortAddress> set;
    for (std::size_t i = 0; i < r.ports.size(); ++i) {
        if (outputs ? !r.ports[i].output : !r.ports[i].input) continue;
        if (auto a = r.portAddress(i)) set.insert(*a);
    }
    return {set.begin(), set.end()};
}
std::vector<ArtNetPortAddress> ArtPollReply::outputUniverses() const {
    return universesOf(*this, true);
}
std::vector<ArtNetPortAddress> ArtPollReply::inputUniverses() const {
    return universesOf(*this, false);
}

Result SacnSource::validate() const {
    if (cid.isNil()) return Result::fail("sACN source: nil CID");
    if (!validDisplayName(name, 63))
        return Result::fail("sACN source: name must be 1..63 printable chars");
    if (ip.isUnspecified() || ip.isMulticast() || ip.isBroadcast())
        return Result::fail("sACN source: invalid IP " + ip.toString());
    if (udpPort == 0) return Result::fail("sACN source: UDP port is 0");
    if (priority > kSacnMaxPriority)
        return Result::fail("sACN source: priority > 200");
    if (syncUniverse > kSacnMaxUniverse)
        return Result::fail("sACN source: sync universe out of range");
    for (std::size_t i = 0; i < universes.size(); ++i) {
        if (universes[i] == 0 || universes[i] > kSacnMaxUniverse)
            return Result::fail("sACN source: universe out of range 1..63999");
        if (i && universes[i] <= universes[i - 1])
            return Result::fail("sACN source: universes must be sorted unique");
    }
    return Result::success();
}

std::optional<Ipv4> sacnMulticastAddress(std::uint16_t universe) {
    if (universe == 0 || universe > kSacnMaxUniverse) return std::nullopt;
    return Ipv4{{239, 255, static_cast<std::uint8_t>(universe >> 8),
                 static_cast<std::uint8_t>(universe & 0xFF)}};
}

std::string DiscoveredNode::displayName() const {
    if (artnet) return artnet->longName.empty() ? artnet->shortName
                                                : artnet->longName;
    if (sacn) return sacn->name;
    return key;
}
Ipv4 DiscoveredNode::ip() const {
    if (artnet) return artnet->ip;
    if (sacn) return sacn->ip;
    return {};
}

const char* discoveryEventName(DiscoveryEventKind k) {
    switch (k) {
        case DiscoveryEventKind::Appeared: return "appeared";
        case DiscoveryEventKind::Refreshed: return "refreshed";
        case DiscoveryEventKind::IpChanged: return "ip-changed";
        case DiscoveryEventKind::NameChanged: return "name-changed";
        case DiscoveryEventKind::UniversesChanged: return "universes-changed";
        case DiscoveryEventKind::Expired: return "expired";
        case DiscoveryEventKind::DuplicateIp: return "duplicate-ip";
        case DiscoveryEventKind::DuplicateMac: return "duplicate-mac";
    }
    return "unknown";
}

std::string DiscoveryRegistry::artNetKey(const ArtPollReply& r) {
    // MAC is the stable identity (IP may move via DHCP); fall back to IP.
    return "artnet:" + (r.mac.isZero() ? r.ip.toString() : r.mac.toString());
}
std::string DiscoveryRegistry::sacnKey(const SacnSource& s) {
    return "sacn:" + s.cid.toString();
}

static std::string universeSignature(const DiscoveredNode& n) {
    std::string sig;
    if (n.artnet)
        for (auto a : n.artnet->outputUniverses())
            sig += "o" + std::to_string(a.to15Bit()) + ",";
    if (n.sacn)
        for (auto u : n.sacn->universes) sig += std::to_string(u) + ",";
    return sig;
}

Result DiscoveryRegistry::ingest(DiscoveredNode node, std::int64_t nowMs,
                                 std::vector<DiscoveryEvent>* events) {
    auto emit = [&](DiscoveryEventKind k, std::string detail) {
        if (events) events->push_back({k, node.key, std::move(detail), nowMs});
    };
    // Duplicate IP / MAC against *other* identities: a classic rig fault
    // (two nodes flashed with the same address) worth surfacing at once.
    for (const auto& other : nodes_) {
        if (other.key == node.key) continue;
        if (other.ip() == node.ip())
            emit(DiscoveryEventKind::DuplicateIp,
                 "IP " + node.ip().toString() + " also claimed by " + other.key);
        if (node.artnet && other.artnet && !node.artnet->mac.isZero() &&
            other.artnet->mac == node.artnet->mac)
            emit(DiscoveryEventKind::DuplicateMac,
                 "MAC " + node.artnet->mac.toString() + " also claimed by " +
                     other.key);
    }
    auto it = std::find_if(nodes_.begin(), nodes_.end(),
                           [&](const DiscoveredNode& n) { return n.key == node.key; });
    if (it == nodes_.end()) {
        node.firstSeenMs = node.lastSeenMs = nowMs;
        node.seenCount = 1;
        emit(DiscoveryEventKind::Appeared, node.displayName());
        nodes_.push_back(std::move(node));
        std::sort(nodes_.begin(), nodes_.end(),
                  [](const DiscoveredNode& a, const DiscoveredNode& b) {
                      return a.key < b.key;
                  });
        return Result::success();
    }
    if (it->ip() != node.ip())
        emit(DiscoveryEventKind::IpChanged,
             it->ip().toString() + " -> " + node.ip().toString());
    if (it->displayName() != node.displayName())
        emit(DiscoveryEventKind::NameChanged,
             it->displayName() + " -> " + node.displayName());
    if (universeSignature(*it) != universeSignature(node))
        emit(DiscoveryEventKind::UniversesChanged, node.displayName());
    emit(DiscoveryEventKind::Refreshed, node.displayName());
    node.firstSeenMs = it->firstSeenMs;
    node.lastSeenMs = nowMs;
    node.seenCount = it->seenCount + 1;
    *it = std::move(node);
    return Result::success();
}

Result DiscoveryRegistry::ingestArtNet(const ArtPollReply& reply,
                                       std::int64_t nowMs,
                                       std::vector<DiscoveryEvent>* events) {
    if (auto r = reply.validate(); !r) return r;
    DiscoveredNode n;
    n.key = artNetKey(reply);
    n.protocol = Protocol::ArtNet;
    n.artnet = reply;
    return ingest(std::move(n), nowMs, events);
}

Result DiscoveryRegistry::ingestSacn(const SacnSource& source,
                                     std::int64_t nowMs,
                                     std::vector<DiscoveryEvent>* events) {
    if (auto r = source.validate(); !r) return r;
    DiscoveredNode n;
    n.key = sacnKey(source);
    n.protocol = Protocol::Sacn;
    n.sacn = source;
    return ingest(std::move(n), nowMs, events);
}

std::vector<DiscoveryEvent> DiscoveryRegistry::expire(std::int64_t nowMs) {
    std::vector<DiscoveryEvent> events;
    std::vector<DiscoveredNode> kept;
    for (auto& n : nodes_) {
        if (n.stale(nowMs, ttlMs_))
            events.push_back({DiscoveryEventKind::Expired, n.key,
                              n.displayName(), nowMs});
        else
            kept.push_back(std::move(n));
    }
    nodes_ = std::move(kept);
    return events;
}

std::vector<DiscoveredNode> DiscoveryRegistry::nodes() const { return nodes_; }

const DiscoveredNode* DiscoveryRegistry::find(const std::string& key) const {
    for (const auto& n : nodes_)
        if (n.key == key) return &n;
    return nullptr;
}

} // namespace lumen::net2
