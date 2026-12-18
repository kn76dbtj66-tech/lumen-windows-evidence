#include "lumen/core15/consistent_hash_ring.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <set>
#include <stdexcept>

namespace lumen::core15 {
namespace {
namespace json = core::json;

void strictKeys(const json::Value& v, std::initializer_list<const char*> keys,
                const char* what) {
    if (!v.isObject())
        throw std::invalid_argument(std::string(what) + ": not an object");
    std::set<std::string> seen;
    for (const auto& [k, val] : v.asObject()) {
        (void)val;
        if (!seen.insert(k).second)
            throw std::invalid_argument(std::string(what) +
                                        ": duplicate key '" + k + "'");
        bool known = false;
        for (const char* kk : keys) known |= (k == kk);
        if (!known)
            throw std::invalid_argument(std::string(what) +
                                        ": unknown key '" + k + "'");
    }
}
std::uint64_t countField(const json::Value& v, const char* key,
                         const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isNumber() || !std::isfinite(f->asNumber()))
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    const double d = f->asNumber();
    if (d < 0 || std::floor(d) != d || d > 9007199254740992.0)
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    return static_cast<std::uint64_t>(d);
}
json::Value num(std::uint64_t x) {
    return json::Value(static_cast<double>(x));
}
std::uint64_t splitmix64(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}
std::uint64_t fnvSeeded(const std::string& s, std::uint64_t seed) {
    std::uint64_t h = 1469598103934665603ULL ^ splitmix64(seed);
    for (unsigned char ch : s) {
        h ^= ch;
        h *= 1099511628211ULL;
    }
    return h;
}
}  // namespace

ConsistentHashRing::ConsistentHashRing(int virtualNodesPerWeight,
                                       std::uint64_t seed)
    : vnodesPerWeight_(virtualNodesPerWeight), seed_(seed) {
    if (virtualNodesPerWeight < kMinVnodesPerWeight ||
        virtualNodesPerWeight > kMaxVnodesPerWeight)
        throw std::invalid_argument(
            "ConsistentHashRing: virtualNodesPerWeight must be 1..1024");
}

[[noreturn]] void ConsistentHashRing::reject(
    const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(msg);
}
void ConsistentHashRing::checkId(const std::string& id,
                                 const char* what) const {
    if (id.empty() || id.size() > kMaxIdBytes)
        reject(std::string(what) + ": node id must be 1..128 bytes");
}
void ConsistentHashRing::checkKey(const std::string& key,
                                  const char* what) const {
    if (key.empty() || key.size() > kMaxKeyBytes)
        reject(std::string(what) + ": key must be 1..1024 bytes");
}
void ConsistentHashRing::checkSample(
    const std::vector<std::string>& keys, const char* what) const {
    if (keys.empty() || keys.size() > kMaxSampleKeys)
        reject(std::string(what) +
               ": sample must hold 1..1000000 keys");
    for (const auto& k : keys) checkKey(k, what);
}

bool ConsistentHashRing::hasNode(const std::string& id) const {
    return nodes_.count(id) != 0;
}
std::vector<RingNode> ConsistentHashRing::nodes() const {
    std::vector<RingNode> out;
    out.reserve(nodes_.size());
    for (const auto& [id, w] : nodes_) out.push_back(RingNode{id, w});
    return out;
}
double ConsistentHashRing::expectedShare(const std::string& id) const {
    const auto it = nodes_.find(id);
    if (it == nodes_.end())
        reject("ConsistentHashRing::expectedShare: unknown node '" + id +
               "'");
    std::uint64_t total = 0;
    for (const auto& [nid, w] : nodes_) total += w;
    return static_cast<double>(it->second) / static_cast<double>(total);
}

std::uint64_t ConsistentHashRing::hashKey(const std::string& key) const {
    return splitmix64(fnvSeeded(key, seed_));
}

void ConsistentHashRing::rebuildRing() {
    ring_.clear();
    for (const auto& [id, weight] : nodes_) {
        const std::uint64_t base = fnvSeeded(id, seed_);
        const std::uint32_t count =
            weight * static_cast<std::uint32_t>(vnodesPerWeight_);
        for (std::uint32_t i = 0; i < count; ++i)
            ring_.push_back(Point{splitmix64(base ^ splitmix64(
                                      0xD1B54A32D192ED03ULL + i)),
                                  id, i});
    }
    std::sort(ring_.begin(), ring_.end());
}

void ConsistentHashRing::addNode(const std::string& id,
                                 std::uint32_t weight) {
    checkId(id, "ConsistentHashRing::addNode");
    if (weight < kMinWeight || weight > kMaxWeight)
        reject("ConsistentHashRing::addNode: weight must be 1..1000");
    if (hasNode(id))
        reject("ConsistentHashRing::addNode: duplicate node '" + id + "'");
    if (nodes_.size() >= kMaxNodes)
        reject("ConsistentHashRing::addNode: node cap 4096 reached");
    const std::size_t newPoints =
        static_cast<std::size_t>(weight) *
        static_cast<std::size_t>(vnodesPerWeight_);
    if (newPoints > kMaxPoints - ring_.size())
        reject("ConsistentHashRing::addNode: ring point cap 2^20 "
               "would break");
    // Stage the new points sorted, then merge into the ring.
    std::vector<Point> fresh;
    fresh.reserve(newPoints);
    const std::uint64_t base = fnvSeeded(id, seed_);
    for (std::uint32_t i = 0; i < newPoints; ++i)
        fresh.push_back(Point{
            splitmix64(base ^ splitmix64(0xD1B54A32D192ED03ULL + i)), id,
            i});
    std::sort(fresh.begin(), fresh.end());
    const std::size_t oldSize = ring_.size();
    ring_.insert(ring_.end(), fresh.begin(), fresh.end());
    std::inplace_merge(ring_.begin(),
                       ring_.begin() + static_cast<std::ptrdiff_t>(oldSize),
                       ring_.end());
    nodes_.emplace(id, weight);
    ++stats_.adds;
}

void ConsistentHashRing::removeNode(const std::string& id) {
    checkId(id, "ConsistentHashRing::removeNode");
    if (!hasNode(id))
        reject("ConsistentHashRing::removeNode: unknown node '" + id +
               "'");
    ring_.erase(std::remove_if(ring_.begin(), ring_.end(),
                               [&](const Point& p) {
                                   return p.nodeId == id;
                               }),
                ring_.end());
    nodes_.erase(id);
    ++stats_.removes;
}

void ConsistentHashRing::clear() {
    stats_.removes += nodes_.size();
    nodes_.clear();
    ring_.clear();
}

std::string ConsistentHashRing::ownerOf(std::uint64_t h) const {
    // First point clockwise from h (hash >= h, ties by node/vnode),
    // wrapping to the first point. Caller guarantees non-empty.
    const Point probe{h, "", 0};
    const auto it = std::lower_bound(ring_.begin(), ring_.end(), probe);
    return (it == ring_.end() ? ring_.front() : *it).nodeId;
}

std::string ConsistentHashRing::lookup(const std::string& key) const {
    checkKey(key, "ConsistentHashRing::lookup");
    if (empty())
        reject("ConsistentHashRing::lookup: empty ring has no owner");
    ++stats_.lookups;
    return ownerOf(hashKey(key));
}
std::string ConsistentHashRing::lookupHash(std::uint64_t hash) const {
    if (empty())
        reject("ConsistentHashRing::lookupHash: empty ring has no owner");
    ++stats_.lookups;
    return ownerOf(splitmix64(hash ^ splitmix64(seed_)));
}

std::vector<std::string> ConsistentHashRing::replicas(
    const std::string& key, std::size_t n) const {
    checkKey(key, "ConsistentHashRing::replicas");
    if (n == 0 || n > nodes_.size())
        reject("ConsistentHashRing::replicas: n must be 1..nodeCount");
    ++stats_.lookups;
    const std::uint64_t h = hashKey(key);
    const Point probe{h, "", 0};
    auto it = std::lower_bound(ring_.begin(), ring_.end(), probe);
    std::size_t idx = it == ring_.end()
                          ? 0
                          : static_cast<std::size_t>(it - ring_.begin());
    std::vector<std::string> out;
    std::set<std::string> seen;
    for (std::size_t step = 0; step < ring_.size() && out.size() < n;
         ++step) {
        const Point& p = ring_[(idx + step) % ring_.size()];
        if (seen.insert(p.nodeId).second) out.push_back(p.nodeId);
    }
    return out;
}

std::map<std::string, std::size_t> ConsistentHashRing::distribution(
    const std::vector<std::string>& sampleKeys) const {
    checkSample(sampleKeys, "ConsistentHashRing::distribution");
    if (empty())
        reject("ConsistentHashRing::distribution: empty ring");
    std::map<std::string, std::size_t> counts;
    for (const auto& [id, w] : nodes_) counts[id] = 0;
    for (const auto& k : sampleKeys) ++counts[ownerOf(hashKey(k))];
    stats_.lookups += sampleKeys.size();
    return counts;
}

MovementReport ConsistentHashRing::previewAddNode(
    const std::string& id, std::uint32_t weight,
    const std::vector<std::string>& sampleKeys) const {
    checkSample(sampleKeys, "ConsistentHashRing::previewAddNode");
    if (empty())
        reject("ConsistentHashRing::previewAddNode: empty ring (every "
               "key would move; add the first node directly)");
    ConsistentHashRing after = *this;
    try {
        after.addNode(id, weight);  // same validation as the real add
    } catch (const std::invalid_argument& e) {
        reject(e.what());
    }
    MovementReport report;
    report.total = sampleKeys.size();
    for (const auto& [nid, w] : after.nodes_) report.countsAfter[nid] = 0;
    for (const auto& k : sampleKeys) {
        const std::string before = ownerOf(hashKey(k));
        const std::string now = after.ownerOf(after.hashKey(k));
        if (before != now) ++report.moved;
        ++report.countsAfter[now];
    }
    ++stats_.previews;
    return report;
}

MovementReport ConsistentHashRing::previewRemoveNode(
    const std::string& id,
    const std::vector<std::string>& sampleKeys) const {
    checkSample(sampleKeys, "ConsistentHashRing::previewRemoveNode");
    checkId(id, "ConsistentHashRing::previewRemoveNode");
    if (!hasNode(id))
        reject("ConsistentHashRing::previewRemoveNode: unknown node '" +
               id + "'");
    if (nodes_.size() == 1)
        reject("ConsistentHashRing::previewRemoveNode: removing the "
               "last node leaves keys ownerless");
    ConsistentHashRing after = *this;
    after.removeNode(id);
    MovementReport report;
    report.total = sampleKeys.size();
    for (const auto& [nid, w] : after.nodes_) report.countsAfter[nid] = 0;
    for (const auto& k : sampleKeys) {
        const std::string before = ownerOf(hashKey(k));
        const std::string now = after.ownerOf(after.hashKey(k));
        if (before != now) ++report.moved;
        ++report.countsAfter[now];
    }
    ++stats_.previews;
    return report;
}

std::string ConsistentHashRing::explain() const {
    if (empty())
        return "ConsistentHashRing: empty (lookup throws; no default "
               "owner).";
    std::uint64_t totalWeight = 0;
    for (const auto& [id, w] : nodes_) totalWeight += w;
    return "ConsistentHashRing: " + std::to_string(nodes_.size()) +
           " nodes, " + std::to_string(ring_.size()) + " ring points (" +
           std::to_string(vnodesPerWeight_) +
           " vnodes/weight, total weight " +
           std::to_string(totalWeight) +
           "); adding/removing a node remaps ~its weight share of "
           "keys (exact for a sampled preview, expectation in "
           "general). Ownership model only, opens nothing.";
}

core::json::Value ConsistentHashRing::toJson() const {
    json::Value::Array nodeArr;
    for (const auto& [id, w] : nodes_)
        nodeArr.push_back(json::Value(json::Value::Object{
            {"id", json::Value(id)},
            {"weight", num(w)},
        }));
    return json::Value(json::Value::Object{
        {"format", json::Value("lumen-core15-hashring/1")},
        {"virtualNodesPerWeight",
         num(static_cast<std::uint64_t>(vnodesPerWeight_))},
        {"seedHi", num(seed_ >> 32)},
        {"seedLo", num(seed_ & 0xFFFFFFFFULL)},
        {"nodes", json::Value(std::move(nodeArr))},
        {"stats", json::Value(json::Value::Object{
                      {"lookups", num(stats_.lookups)},
                      {"adds", num(stats_.adds)},
                      {"removes", num(stats_.removes)},
                      {"previews", num(stats_.previews)},
                      {"rejected", num(stats_.rejected)},
                  })},
    });
}

ConsistentHashRing ConsistentHashRing::fromJson(
    const core::json::Value& v) {
    constexpr const char* kWhat = "ConsistentHashRing::fromJson";
    strictKeys(v,
               {"format", "virtualNodesPerWeight", "seedHi", "seedLo",
                "nodes", "stats"},
               kWhat);
    const auto* format = v.find("format");
    if (!format || format->asString() != "lumen-core15-hashring/1")
        throw std::invalid_argument(std::string(kWhat) + ": bad format");
    const std::uint64_t seedHi = countField(v, "seedHi", kWhat);
    const std::uint64_t seedLo = countField(v, "seedLo", kWhat);
    if (seedHi > 0xFFFFFFFFULL || seedLo > 0xFFFFFFFFULL)
        throw std::invalid_argument(std::string(kWhat) +
                                    ": seed half > 32bit");
    const std::uint64_t vnodes =
        countField(v, "virtualNodesPerWeight", kWhat);
    if (vnodes > 100000)
        throw std::invalid_argument(std::string(kWhat) + ": bad vnodes");
    ConsistentHashRing out(static_cast<int>(vnodes),
                           (seedHi << 32) | seedLo);
    const auto* nodes = v.find("nodes");
    if (!nodes || !nodes->isArray() || nodes->asArray().size() > kMaxNodes)
        throw std::invalid_argument(std::string(kWhat) +
                                    ": bad nodes array");
    std::string prevId;
    std::size_t totalPoints = 0;
    for (const auto& entry : nodes->asArray()) {
        strictKeys(entry, {"id", "weight"}, kWhat);
        const auto* id = entry.find("id");
        if (!id || !id->isString() || id->asString().empty() ||
            id->asString().size() > kMaxIdBytes)
            throw std::invalid_argument(std::string(kWhat) +
                                        ": bad node id");
        if (!prevId.empty() && !(prevId < id->asString()))
            throw std::invalid_argument(
                std::string(kWhat) +
                ": node ids not strictly increasing (unsorted/"
                "duplicate)");
        prevId = id->asString();
        const std::uint64_t weight = countField(entry, "weight", kWhat);
        if (weight < kMinWeight || weight > kMaxWeight)
            throw std::invalid_argument(std::string(kWhat) +
                                        ": weight out of range");
        totalPoints += static_cast<std::size_t>(weight) *
                       static_cast<std::size_t>(out.vnodesPerWeight_);
        if (totalPoints > kMaxPoints)
            throw std::invalid_argument(std::string(kWhat) +
                                        ": ring point cap exceeded");
        out.nodes_.emplace(id->asString(),
                           static_cast<std::uint32_t>(weight));
    }
    out.rebuildRing();
    const auto* stats = v.find("stats");
    if (!stats) throw std::invalid_argument(std::string(kWhat) + ": no stats");
    strictKeys(*stats, {"lookups", "adds", "removes", "previews", "rejected"},
               kWhat);
    out.stats_.lookups = countField(*stats, "lookups", kWhat);
    out.stats_.adds = countField(*stats, "adds", kWhat);
    out.stats_.removes = countField(*stats, "removes", kWhat);
    out.stats_.previews = countField(*stats, "previews", kWhat);
    out.stats_.rejected = countField(*stats, "rejected", kWhat);
    if (out.stats_.adds < out.stats_.removes ||
        out.stats_.adds - out.stats_.removes != out.nodes_.size())
        throw std::invalid_argument(
            std::string(kWhat) +
            ": adds-removes != nodeCount accounting broken");
    return out;
}

}  // namespace lumen::core15
