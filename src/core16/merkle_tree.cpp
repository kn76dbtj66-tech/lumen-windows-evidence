#include "lumen/core16/merkle_tree.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <set>
#include <stdexcept>

namespace lumen::core16 {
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
json::Value num(std::uint64_t x) { return json::Value(static_cast<double>(x)); }

std::uint64_t splitmix64(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}
std::uint64_t fnv1a(const std::string& s, std::uint64_t h) {
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}
constexpr std::uint64_t kLeafDomain = 0x4C554D454E4C4541ULL;   // "LUMENLEA"
constexpr std::uint64_t kNodeDomain = 0x4C554D454E4E4F44ULL;   // "LUMENNOD"
constexpr std::uint64_t kRootDomain = 0x4C554D454E524F4FULL;   // "LUMENROO"
constexpr std::uint64_t kEmptyDomain = 0x4C554D454E454D50ULL;  // "LUMENEMP"

std::uint64_t combineNode(std::uint64_t left, std::uint64_t right) {
    return splitmix64(kNodeDomain ^ splitmix64(left) ^
                      (splitmix64(right) << 1 | splitmix64(right) >> 63));
}
std::uint64_t bindRoot(std::uint64_t treeRoot, std::size_t leafCount) {
    return splitmix64(kRootDomain ^ treeRoot ^
                      splitmix64(static_cast<std::uint64_t>(leafCount)));
}
}  // namespace

[[noreturn]] void MerkleTree::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(msg);
}

void MerkleTree::checkName(const std::string& name) const {
    if (name.empty() || name.size() > kMaxNameBytes)
        reject("MerkleTree: leaf name must be 1..256 bytes");
}

std::uint64_t MerkleTree::hashLeaf(const std::string& name,
                                   const std::string& data) {
    if (name.empty() || name.size() > kMaxNameBytes)
        throw std::invalid_argument("MerkleTree: leaf name 1..256 bytes");
    if (data.size() > kMaxDataBytes)
        throw std::invalid_argument("MerkleTree: leaf data over 1 MiB");
    std::uint64_t h = fnv1a(name, 1469598103934665603ULL ^ kLeafDomain);
    h = fnv1a(data, h ^ static_cast<std::uint64_t>(data.size()));
    return splitmix64(h);
}

void MerkleTree::rebuild() const {
    if (!dirty_) return;
    levels_.clear();
    if (!leaves_.empty()) {
        std::vector<std::uint64_t> level;
        level.reserve(leaves_.size());
        for (const auto& leaf : leaves_) level.push_back(leaf.hash);
        levels_.push_back(std::move(level));
        while (levels_.back().size() > 1) {
            const auto& prev = levels_.back();
            std::vector<std::uint64_t> next;
            next.reserve((prev.size() + 1) / 2);
            for (std::size_t i = 0; i < prev.size(); i += 2) {
                const std::uint64_t right =
                    (i + 1 < prev.size()) ? prev[i + 1] : prev[i];
                next.push_back(combineNode(prev[i], right));
            }
            levels_.push_back(std::move(next));
        }
    }
    dirty_ = false;
}

std::uint64_t MerkleTree::root() const {
    if (leaves_.empty()) return splitmix64(kEmptyDomain);
    rebuild();
    return bindRoot(levels_.back().front(), leaves_.size());
}

std::size_t MerkleTree::height() const {
    if (leaves_.empty()) return 0;
    rebuild();
    return levels_.size() - 1;
}

const std::string& MerkleTree::nameAt(std::size_t index) const {
    if (index >= leaves_.size()) reject("MerkleTree: index out of range");
    return leaves_[index].name;
}
std::uint64_t MerkleTree::leafHashAt(std::size_t index) const {
    if (index >= leaves_.size()) reject("MerkleTree: index out of range");
    return leaves_[index].hash;
}
std::optional<std::size_t> MerkleTree::indexOf(const std::string& name) const {
    const auto it = byName_.find(name);
    if (it == byName_.end()) return std::nullopt;
    return it->second;
}

void MerkleTree::appendHash(const std::string& name, std::uint64_t leafHash) {
    checkName(name);
    if (leaves_.size() >= kMaxLeaves) reject("MerkleTree: leaf cap reached");
    if (indexOf(name)) reject("MerkleTree: duplicate leaf name '" + name + "'");
    byName_.emplace(name, leaves_.size());
    leaves_.push_back({name, leafHash});
    dirty_ = true;
    ++stats_.appends;
}
void MerkleTree::append(const std::string& name, const std::string& data) {
    checkName(name);
    if (data.size() > kMaxDataBytes) reject("MerkleTree: leaf data over 1 MiB");
    appendHash(name, hashLeaf(name, data));
}
void MerkleTree::setLeafHash(std::size_t index, std::uint64_t leafHash) {
    if (index >= leaves_.size()) reject("MerkleTree: index out of range");
    leaves_[index].hash = leafHash;
    dirty_ = true;
    ++stats_.updates;
}
void MerkleTree::setLeaf(std::size_t index, const std::string& data) {
    if (index >= leaves_.size()) reject("MerkleTree: index out of range");
    if (data.size() > kMaxDataBytes) reject("MerkleTree: leaf data over 1 MiB");
    setLeafHash(index, hashLeaf(leaves_[index].name, data));
}
void MerkleTree::setLeafByName(const std::string& name,
                               const std::string& data) {
    const auto idx = indexOf(name);
    if (!idx) reject("MerkleTree: unknown leaf name '" + name + "'");
    setLeaf(*idx, data);
}
std::uint64_t MerkleTree::removeLeaf(std::size_t index) {
    if (index >= leaves_.size()) reject("MerkleTree: index out of range");
    const std::uint64_t removed = leaves_[index].hash;
    leaves_.erase(leaves_.begin() + static_cast<std::ptrdiff_t>(index));
    byName_.clear();
    for (std::size_t i = 0; i < leaves_.size(); ++i)
        byName_.emplace(leaves_[i].name, i);
    dirty_ = true;
    ++stats_.removes;
    return removed;
}
void MerkleTree::clear() {
    stats_.clearedLeaves += leaves_.size();
    leaves_.clear();
    byName_.clear();
    dirty_ = true;
}

MerkleProof MerkleTree::proof(std::size_t index) const {
    if (index >= leaves_.size()) reject("MerkleTree: index out of range");
    rebuild();
    MerkleProof p;
    p.index = index;
    p.leafCount = leaves_.size();
    p.name = leaves_[index].name;
    p.leafHash = leaves_[index].hash;
    std::size_t node = index;
    for (std::size_t level = 0; level + 1 < levels_.size(); ++level) {
        const auto& lvl = levels_[level];
        if (node % 2 == 1) {
            p.siblings.emplace_back(lvl[node - 1], true);
        } else if (node + 1 < lvl.size()) {
            p.siblings.emplace_back(lvl[node + 1], false);
        } else {
            p.siblings.emplace_back(lvl[node], false);  // duplicated last
        }
        node /= 2;
    }
    ++stats_.proofs;
    return p;
}
MerkleProof MerkleTree::proofByName(const std::string& name) const {
    const auto idx = indexOf(name);
    if (!idx) reject("MerkleTree: unknown leaf name '" + name + "'");
    return proof(*idx);
}

bool MerkleTree::verify(std::uint64_t root, const MerkleProof& proof) {
    if (proof.leafCount == 0 || proof.leafCount > kMaxLeaves) return false;
    if (proof.index >= proof.leafCount) return false;
    if (proof.name.empty() || proof.name.size() > kMaxNameBytes) return false;
    // Expected proof length: ceil(log2(leafCount)), 0 for one leaf.
    std::size_t expected = 0;
    for (std::size_t n = 1; n < proof.leafCount; n <<= 1) ++expected;
    if (proof.siblings.size() != expected) return false;
    std::uint64_t node = proof.leafHash;
    std::size_t idx = proof.index;
    std::size_t levelSize = proof.leafCount;
    for (const auto& [sibling, siblingIsLeft] : proof.siblings) {
        // The side flag must agree with the index bit at this level;
        // a flipped flag is a malformed proof, not a valid variant.
        if (siblingIsLeft != (idx % 2 == 1)) return false;
        // Duplicated-last step: sibling must be the node itself.
        if (idx % 2 == 0 && idx + 1 >= levelSize && sibling != node)
            return false;
        node = siblingIsLeft ? combineNode(sibling, node)
                             : combineNode(node, sibling);
        idx /= 2;
        levelSize = (levelSize + 1) / 2;
    }
    return bindRoot(node, proof.leafCount) == root;
}
bool MerkleTree::verifyLeaf(std::uint64_t root, const std::string& name,
                            const std::string& data,
                            const MerkleProof& proof) {
    if (proof.name != name) return false;
    std::uint64_t h;
    try {
        h = hashLeaf(name, data);
    } catch (const std::invalid_argument&) {
        return false;
    }
    if (h != proof.leafHash) return false;
    return verify(root, proof);
}

void MerkleTree::diffRec(const MerkleTree& other, std::size_t level,
                         std::size_t node, MerkleDiff& out) const {
    ++out.visitedNodes;
    if (levels_[level][node] == other.levels_[level][node]) {
        // Equal subtree hash: still must confirm names at leaves,
        // because a rename with a forged same hash is impossible
        // here (name is inside the hash) — equal hash, equal leaf.
        return;
    }
    if (level == 0) {
        if (node < leaves_.size()) out.changed.push_back(node);
        return;
    }
    diffRec(other, level - 1, node * 2, out);
    if (node * 2 + 1 < levels_[level - 1].size())
        diffRec(other, level - 1, node * 2 + 1, out);
    // A duplicated-last child maps back to the same leaf; the left
    // descent already covered it.
}

MerkleDiff MerkleTree::diff(const MerkleTree& other) const {
    ++stats_.diffs;
    MerkleDiff out;
    const std::size_t common = std::min(leaves_.size(), other.leaves_.size());
    out.removed = leaves_.size() - common;
    out.added = other.leaves_.size() - common;
    if (leaves_.size() == other.leaves_.size() && !leaves_.empty()) {
        rebuild();
        other.rebuild();
        out.pruned = true;
        diffRec(other, levels_.size() - 1, 0, out);
        // Name-only differences cannot hide under equal hashes
        // (name feeds the hash), but a caller using appendHash can
        // pair a name with an arbitrary hash: check names directly
        // for the leaves the hash walk called unchanged.
        std::set<std::size_t> changedSet(out.changed.begin(),
                                         out.changed.end());
        for (std::size_t i = 0; i < common; ++i) {
            if (leaves_[i].name != other.leaves_[i].name &&
                !changedSet.count(i))
                out.changed.push_back(i);
        }
        std::sort(out.changed.begin(), out.changed.end());
    } else {
        out.visitedNodes = common;
        for (std::size_t i = 0; i < common; ++i)
            if (leaves_[i].hash != other.leaves_[i].hash ||
                leaves_[i].name != other.leaves_[i].name)
                out.changed.push_back(i);
    }
    return out;
}

std::string MerkleTree::explain() const {
    return "Merkle fingerprint tree: " + std::to_string(leaves_.size()) +
           " leaves, height " + std::to_string(height()) +
           ". 64-bit fingerprint for corruption detection and sync "
           "diffs only — not cryptographic, not a signature.";
}

core::json::Value MerkleTree::toJson() const {
    json::Value::Array leaves;
    for (const auto& leaf : leaves_) {
        leaves.push_back(json::Value(json::Value::Object{
            {"name", json::Value(leaf.name)},
            {"hashLo", num(static_cast<std::uint32_t>(leaf.hash))},
            {"hashHi", num(static_cast<std::uint32_t>(leaf.hash >> 32))},
        }));
    }
    return json::Value(json::Value::Object{
        {"format", json::Value("lumen-core16-merkle/1")},
        {"leaves", json::Value(std::move(leaves))},
        {"stats", json::Value(json::Value::Object{
                      {"appends", num(stats_.appends)},
                      {"updates", num(stats_.updates)},
                      {"removes", num(stats_.removes)},
                      {"clearedLeaves", num(stats_.clearedLeaves)},
                      {"proofs", num(stats_.proofs)},
                      {"diffs", num(stats_.diffs)},
                      {"rejected", num(stats_.rejected)},
                  })},
    });
}

MerkleTree MerkleTree::fromJson(const core::json::Value& v) {
    strictKeys(v, {"format", "leaves", "stats"}, "merkle");
    const auto* fmt = v.find("format");
    if (!fmt || !fmt->isString() || fmt->asString() != "lumen-core16-merkle/1")
        throw std::invalid_argument("merkle: bad format");
    const auto* leaves = v.find("leaves");
    if (!leaves || !leaves->isArray() || leaves->asArray().size() > kMaxLeaves)
        throw std::invalid_argument("merkle: bad leaves");
    const auto* stats = v.find("stats");
    if (!stats) throw std::invalid_argument("merkle: missing stats");
    strictKeys(*stats,
               {"appends", "updates", "removes", "clearedLeaves", "proofs",
                "diffs", "rejected"},
               "merkle.stats");
    MerkleTree tree;
    std::set<std::string> names;
    for (const auto& lv : leaves->asArray()) {
        strictKeys(lv, {"name", "hashLo", "hashHi"}, "merkle.leaf");
        const auto* name = lv.find("name");
        if (!name || !name->isString() || name->asString().empty() ||
            name->asString().size() > kMaxNameBytes)
            throw std::invalid_argument("merkle: bad leaf name");
        if (!names.insert(name->asString()).second)
            throw std::invalid_argument("merkle: duplicate leaf name");
        const std::uint64_t lo = countField(lv, "hashLo", "merkle.leaf");
        const std::uint64_t hi = countField(lv, "hashHi", "merkle.leaf");
        if (lo > 0xFFFFFFFFULL || hi > 0xFFFFFFFFULL)
            throw std::invalid_argument("merkle: hash half out of range");
        tree.byName_.emplace(name->asString(), tree.leaves_.size());
        tree.leaves_.push_back({name->asString(), lo | (hi << 32)});
    }
    tree.stats_.appends = countField(*stats, "appends", "merkle.stats");
    tree.stats_.updates = countField(*stats, "updates", "merkle.stats");
    tree.stats_.removes = countField(*stats, "removes", "merkle.stats");
    tree.stats_.clearedLeaves =
        countField(*stats, "clearedLeaves", "merkle.stats");
    tree.stats_.proofs = countField(*stats, "proofs", "merkle.stats");
    tree.stats_.diffs = countField(*stats, "diffs", "merkle.stats");
    tree.stats_.rejected = countField(*stats, "rejected", "merkle.stats");
    if (tree.stats_.appends <
            tree.stats_.removes + tree.stats_.clearedLeaves ||
        tree.stats_.appends - tree.stats_.removes -
                tree.stats_.clearedLeaves !=
            tree.leaves_.size())
        throw std::invalid_argument("merkle: stats/size identity violated");
    tree.dirty_ = true;
    return tree;
}

}  // namespace lumen::core16
