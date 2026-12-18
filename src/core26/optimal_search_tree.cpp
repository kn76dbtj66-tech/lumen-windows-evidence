#include "lumen/core26/optimal_search_tree.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <set>

#include "json_util.hpp"

namespace lumen::core26 {
namespace {
using namespace detail;
constexpr const char* kMod = "searchtree";
}  // namespace

[[noreturn]] void OptimalSearchTree::reject(const std::string& m) const {
    ++stats_.rejected;
    fail(kMod, m);
}
void OptimalSearchTree::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen)
        reject("key id empty or over 128 bytes");
}
void OptimalSearchTree::requireWeight(std::int64_t w,
                                      const char* what) const {
    if (w < 0 || w > kMaxWeight)
        reject(std::string(what) + " outside 0..1000000000");
}
bool OptimalSearchTree::hasKey(const std::string& id) const {
    return std::any_of(keys_.begin(), keys_.end(),
                       [&](const SearchKey& k) { return k.id == id; });
}
SearchKey& OptimalSearchTree::findKey(const std::string& id) {
    for (auto& k : keys_)
        if (k.id == id) return k;
    reject("unknown key '" + id + "'");
}
const SearchKey& OptimalSearchTree::findKey(const std::string& id) const {
    for (const auto& k : keys_)
        if (k.id == id) return k;
    reject("unknown key '" + id + "'");
}
void OptimalSearchTree::addKey(const std::string& id, std::int64_t weight,
                               std::int64_t gapBefore) {
    requireId(id);
    requireWeight(weight, "key weight");
    requireWeight(gapBefore, "gap weight");
    if (hasKey(id)) reject("duplicate key '" + id + "'");
    if (keys_.size() >= kMaxKeys) reject("key cap exceeded");
    SearchKey k{id, weight, gapBefore};
    auto pos = std::lower_bound(
        keys_.begin(), keys_.end(), id,
        [](const SearchKey& x, const std::string& v) { return x.id < v; });
    keys_.insert(pos, std::move(k));
    ++stats_.keysAdded;
}
void OptimalSearchTree::removeKey(const std::string& id) {
    auto it = std::find_if(keys_.begin(), keys_.end(),
                           [&](const SearchKey& k) { return k.id == id; });
    if (it == keys_.end()) reject("unknown key '" + id + "'");
    if (pinnedRoot_ && *pinnedRoot_ == id)
        reject("key '" + id + "' is the pinned root; unpin first");
    if (it->gapBefore != 0)
        reject("key '" + id +
               "' carries a non-zero gapBefore weight; zero it first "
               "so the weight is not silently merged away");
    keys_.erase(it);
    ++stats_.keysRemoved;
}
void OptimalSearchTree::setWeight(const std::string& id,
                                  std::int64_t weight) {
    requireWeight(weight, "key weight");
    findKey(id).weight = weight;
}
void OptimalSearchTree::setGapBefore(const std::string& id,
                                     std::int64_t weight) {
    requireWeight(weight, "gap weight");
    findKey(id).gapBefore = weight;
}
void OptimalSearchTree::setTrailingGap(std::int64_t weight) {
    requireWeight(weight, "trailing gap weight");
    trailingGap_ = weight;
}
void OptimalSearchTree::setPinnedRoot(std::optional<std::string> id) {
    if (id) (void)findKey(*id);
    pinnedRoot_ = std::move(id);
}

namespace {
// DP tables for keys [0,n): cost[i][j] / root[i][j] over the
// half-open key interval [i,j) with gaps i..j. cost[i][i] = 0
// (a lone gap: its comparisons are charged by ancestors' W).
struct Dp {
    std::size_t n = 0;
    std::vector<std::vector<std::int64_t>> cost;
    std::vector<std::vector<int>> root;  // smallest optimal root
    std::vector<std::int64_t> prefixW;   // interleaved gap/key sums
    std::int64_t intervalWeight(std::size_t i, std::size_t j) const {
        // Gaps i..j and keys i..j-1 in the interleaved sequence
        // gap0 key0 gap1 key1 ... gap_n: indices 2i .. 2j.
        return prefixW[2 * j + 1] - prefixW[2 * i];
    }
};
Dp buildDp(const std::vector<SearchKey>& keys, std::int64_t trailingGap) {
    Dp dp;
    dp.n = keys.size();
    const std::size_t n = dp.n;
    dp.prefixW.assign(2 * n + 2, 0);
    for (std::size_t i = 0; i < n; ++i) {
        dp.prefixW[2 * i + 1] = dp.prefixW[2 * i] + keys[i].gapBefore;
        dp.prefixW[2 * i + 2] = dp.prefixW[2 * i + 1] + keys[i].weight;
    }
    dp.prefixW[2 * n + 1] = dp.prefixW[2 * n] + trailingGap;
    dp.cost.assign(n + 1, std::vector<std::int64_t>(n + 1, 0));
    dp.root.assign(n + 1, std::vector<int>(n + 1, -1));
    for (std::size_t len = 1; len <= n; ++len) {
        for (std::size_t i = 0; i + len <= n; ++i) {
            const std::size_t j = i + len;
            std::int64_t best = std::numeric_limits<std::int64_t>::max();
            int bestRoot = -1;
            for (std::size_t r = i; r < j; ++r) {
                std::int64_t c = dp.cost[i][r] + dp.cost[r + 1][j];
                if (c < best) {  // strict: smallest root wins ties
                    best = c;
                    bestRoot = static_cast<int>(r);
                }
            }
            dp.cost[i][j] = best + dp.intervalWeight(i, j);
            dp.root[i][j] = bestRoot;
        }
    }
    return dp;
}
}  // namespace

SearchTreeResult OptimalSearchTree::solve() const {
    ++stats_.queries;
    SearchTreeResult r;
    const std::size_t n = keys_.size();
    Dp dp = buildDp(keys_, trailingGap_);
    r.totalWeight = dp.prefixW.back();
    r.unpinnedCost = n ? dp.cost[0][n] : 0;
    int h = 0;
    while ((std::size_t{1} << h) < n + 1) ++h;
    r.minPossibleHeight = h;
    if (n == 0) return r;
    std::size_t rootIdx = static_cast<std::size_t>(dp.root[0][n]);
    if (pinnedRoot_) {
        rootIdx = static_cast<std::size_t>(
            std::find_if(keys_.begin(), keys_.end(),
                         [&](const SearchKey& k) {
                             return k.id == *pinnedRoot_;
                         }) -
            keys_.begin());
        r.weightedCost = dp.intervalWeight(0, n) + dp.cost[0][rootIdx] +
                         dp.cost[rootIdx + 1][n];
        r.optimalRootCount = 1;  // the pin decides the root
    } else {
        r.weightedCost = r.unpinnedCost;
        for (std::size_t cand = 0; cand < n; ++cand)
            if (dp.intervalWeight(0, n) + dp.cost[0][cand] +
                    dp.cost[cand + 1][n] ==
                r.weightedCost)
                ++r.optimalRootCount;
    }
    r.pinPenalty = r.weightedCost - r.unpinnedCost;
    r.root = keys_[rootIdx].id;
    if (r.totalWeight > 0)
        r.expectedComparisons =
            static_cast<double>(r.weightedCost) /
            static_cast<double>(r.totalWeight);
    // Materialise nodes by walking optimal subtrees under the
    // chosen root (subtree roots are the DP's smallest optima).
    std::map<std::string, SearchTreeNode> byId;
    std::function<void(std::size_t, std::size_t, int,
                       std::optional<std::string>)>
        walk = [&](std::size_t i, std::size_t j, int depth,
                   std::optional<std::string> parent) {
            if (i >= j) return;
            std::size_t root = (i == 0 && j == n)
                                   ? rootIdx
                                   : static_cast<std::size_t>(dp.root[i][j]);
            SearchTreeNode node;
            node.id = keys_[root].id;
            node.depth = depth;
            node.parent = parent;
            if (i < root) node.left = keys_[static_cast<std::size_t>(
                                          dp.root[i][root])]
                                          .id;
            if (root + 1 < j)
                node.right = keys_[static_cast<std::size_t>(
                                       dp.root[root + 1][j])]
                                 .id;
            byId[node.id] = node;
            r.height = std::max(r.height, depth + 1);
            walk(i, root, depth + 1, node.id);
            walk(root + 1, j, depth + 1, node.id);
        };
    walk(0, n, 0, std::nullopt);
    for (const auto& k : keys_) r.nodes.push_back(byId.at(k.id));
    return r;
}
std::vector<std::string> OptimalSearchTree::searchPath(
    const std::string& id) const {
    ++stats_.queries;
    (void)findKey(id);
    SearchTreeResult r = solve();
    std::map<std::string, const SearchTreeNode*> byId;
    for (const auto& node : r.nodes) byId[node.id] = &node;
    std::vector<std::string> path;
    std::string cur = id;
    while (true) {
        path.push_back(cur);
        const auto& parent = byId.at(cur)->parent;
        if (!parent) break;
        cur = *parent;
    }
    std::reverse(path.begin(), path.end());
    return path;
}
std::vector<std::string> OptimalSearchTree::gapPath(
    std::size_t gapIndex) const {
    ++stats_.queries;
    if (gapIndex > keys_.size()) reject("gap index out of range");
    SearchTreeResult r = solve();
    std::vector<std::string> path;
    if (!r.root) return path;
    std::map<std::string, const SearchTreeNode*> byId;
    std::map<std::string, std::size_t> keyIdx;
    for (const auto& node : r.nodes) byId[node.id] = &node;
    for (std::size_t i = 0; i < keys_.size(); ++i) keyIdx[keys_[i].id] = i;
    std::string cur = *r.root;
    while (true) {
        path.push_back(cur);
        const SearchTreeNode* node = byId.at(cur);
        if (gapIndex <= keyIdx.at(cur)) {
            if (!node->left) break;
            cur = *node->left;
        } else {
            if (!node->right) break;
            cur = *node->right;
        }
    }
    return path;
}
bool OptimalSearchTree::verifyTree(
    const std::vector<SearchTreeNode>& nodes,
    std::int64_t claimedCost) const {
    if (nodes.size() != keys_.size()) return false;
    std::map<std::string, const SearchTreeNode*> byId;
    std::map<std::string, const SearchKey*> keyById;
    for (const auto& k : keys_) keyById[k.id] = &k;
    for (const auto& node : nodes) {
        if (!keyById.count(node.id) || byId.count(node.id)) return false;
        byId[node.id] = &node;
    }
    const SearchTreeNode* root = nullptr;
    for (const auto& node : nodes) {
        if (!node.parent) {
            if (root) return false;
            root = &node;
        }
        for (const auto* child : {&node.left, &node.right}) {
            if (!*child) continue;
            auto it = byId.find(**child);
            if (it == byId.end() || it->second->parent != node.id ||
                it->second->depth != node.depth + 1)
                return false;
        }
        if (node.parent) {
            auto it = byId.find(*node.parent);
            if (it == byId.end()) return false;
            if (it->second->left != node.id &&
                it->second->right != node.id)
                return false;
        }
    }
    if (keys_.empty()) return claimedCost == 0;
    if (!root || root->depth != 0) return false;
    // Inorder must be exactly the sorted key order; gaps hang
    // between consecutive inorder keys, so gap g's parent depth
    // is found by walking to the gap.
    std::vector<std::string> inorder;
    std::set<std::string> visited;
    std::function<bool(const SearchTreeNode*)> dfs =
        [&](const SearchTreeNode* node) -> bool {
        if (!visited.insert(node->id).second) return false;
        if (node->left && !dfs(byId.at(*node->left))) return false;
        inorder.push_back(node->id);
        if (node->right && !dfs(byId.at(*node->right))) return false;
        return true;
    };
    if (!dfs(root) || inorder.size() != keys_.size()) return false;
    for (std::size_t i = 0; i < keys_.size(); ++i)
        if (inorder[i] != keys_[i].id) return false;
    std::int64_t cost = 0;
    for (const auto& k : keys_)
        cost += k.weight * (byId.at(k.id)->depth + 1);
    std::map<std::string, std::size_t> keyIdx;
    for (std::size_t i = 0; i < keys_.size(); ++i) keyIdx[keys_[i].id] = i;
    for (std::size_t g = 0; g <= keys_.size(); ++g) {
        std::int64_t w =
            g < keys_.size() ? keys_[g].gapBefore : trailingGap_;
        if (w == 0) continue;
        const SearchTreeNode* cur = root;
        while (true) {
            if (g <= keyIdx.at(cur->id)) {
                if (!cur->left) break;
                cur = byId.at(*cur->left);
            } else {
                if (!cur->right) break;
                cur = byId.at(*cur->right);
            }
        }
        cost += w * (cur->depth + 1);
    }
    return cost == claimedCost;
}
bool OptimalSearchTree::verifyResult(const SearchTreeResult& r) const {
    return r == solve();
}
void OptimalSearchTree::clear() {
    stats_.keysRemoved += keys_.size();
    keys_.clear();
    trailingGap_ = 0;
    pinnedRoot_.reset();
}
std::string OptimalSearchTree::explain() const {
    return "Exact optimal binary search tree by interval DP: "
           "weightedCost is the provable minimum weighted "
           "comparisons (key at depth d costs d+1, a miss in a "
           "gap under depth d costs d+1, empty tree 0) over all "
           "trees keeping keys in id order. Weights are caller "
           "frequencies including unsuccessful searches; zero "
           "weights still occupy the tree, and all-zero weights "
           "report expectedComparisons 0 because it is undefined. "
           "Ties take the smallest root id at every subtree. A "
           "pinned root is a what-if shown with its penalty over "
           "the unpinned optimum. The tree is a lookup proposal; "
           "no physical output.";
}
core::json::Value OptimalSearchTree::toJson() const {
    namespace json = core::json;
    json::Value karr(json::Value::Array{});
    for (const auto& k : keys_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(k.id));
        o.set("weight", num(k.weight));
        o.set("gapBefore", num(k.gapBefore));
        karr.push(std::move(o));
    }
    json::Value st(json::Value::Object{});
    st.set("keysAdded", num(stats_.keysAdded));
    st.set("keysRemoved", num(stats_.keysRemoved));
    st.set("queries", num(stats_.queries));
    st.set("rejected", num(stats_.rejected));
    json::Value root(json::Value::Object{});
    root.set("schema", json::Value("lumen-core26-searchtree/1"));
    root.set("keys", std::move(karr));
    root.set("trailingGap", num(trailingGap_));
    root.set("pinnedRoot", pinnedRoot_ ? json::Value(*pinnedRoot_)
                                       : json::Value(nullptr));
    root.set("stats", std::move(st));
    return root;
}
OptimalSearchTree OptimalSearchTree::fromJson(const core::json::Value& v) {
    namespace json = core::json;
    strictKeys(kMod, v,
               {"schema", "keys", "trailingGap", "pinnedRoot", "stats"},
               "searchtree");
    if (stringField(kMod, v, "schema", "searchtree") !=
        "lumen-core26-searchtree/1")
        fail(kMod, "unknown schema");
    const auto* keys = v.find("keys");
    const auto* st = v.find("stats");
    if (!keys->isArray()) fail(kMod, "keys not an array");
    strictKeys(kMod, *st,
               {"keysAdded", "keysRemoved", "queries", "rejected"},
               "searchtree.stats");
    OptimalSearchTree out;
    std::string prev;
    bool first = true;
    for (const auto& e : keys->asArray()) {
        strictKeys(kMod, e, {"id", "weight", "gapBefore"}, "searchtree.key");
        std::string id = stringField(kMod, e, "id", "key");
        if (!first && !(prev < id)) fail(kMod, "keys not strictly sorted");
        first = false;
        prev = id;
        out.addKey(id, intField(kMod, e, "weight", "key"),
                   intField(kMod, e, "gapBefore", "key"));
    }
    out.setTrailingGap(intField(kMod, v, "trailingGap", "searchtree"));
    const auto* pin = v.find("pinnedRoot");
    if (pin->isString()) {
        out.setPinnedRoot(pin->asString());
    } else if (!pin->isNull()) {
        fail(kMod, "pinnedRoot neither string nor null");
    }
    SearchTreeStats s;
    s.keysAdded = countField(kMod, *st, "keysAdded", "stats");
    s.keysRemoved = countField(kMod, *st, "keysRemoved", "stats");
    s.queries = countField(kMod, *st, "queries", "stats");
    s.rejected = countField(kMod, *st, "rejected", "stats");
    if (s.keysAdded < s.keysRemoved ||
        s.keysAdded - s.keysRemoved != out.keys_.size())
        fail(kMod, "stats identities do not hold");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core26
