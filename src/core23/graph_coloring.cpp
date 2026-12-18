#include "lumen/core23/graph_coloring.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "json_util.hpp"

namespace lumen::core23 {
namespace {
using namespace detail;
constexpr const char* kMod = "graphcoloring";
std::pair<std::string, std::string> normEdge(const std::string& a,
                                             const std::string& b) {
    return a < b ? std::make_pair(a, b) : std::make_pair(b, a);
}
}  // namespace

[[noreturn]] void GraphColoring::reject(const std::string& m) const {
    ++stats_.rejected;
    fail(kMod, m);
}
void GraphColoring::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen)
        reject("node id empty or over 128 bytes");
}
bool GraphColoring::hasNode(const std::string& id) const {
    return std::any_of(nodes_.begin(), nodes_.end(),
                       [&](const ColoringNode& n) { return n.id == id; });
}
bool GraphColoring::hasEdge(const std::string& a, const std::string& b) const {
    return std::binary_search(edges_.begin(), edges_.end(), normEdge(a, b));
}
ColoringNode& GraphColoring::findNode(const std::string& id) {
    for (auto& n : nodes_)
        if (n.id == id) return n;
    reject("unknown node '" + id + "'");
}
const ColoringNode& GraphColoring::findNode(const std::string& id) const {
    for (const auto& n : nodes_)
        if (n.id == id) return n;
    reject("unknown node '" + id + "'");
}
void GraphColoring::addNode(const std::string& id, bool blocked,
                            std::int64_t pinned) {
    requireId(id);
    if (hasNode(id)) reject("duplicate node '" + id + "'");
    if (nodes_.size() >= kMaxNodes) reject("node cap exceeded");
    if (pinned < -1 || pinned > kMaxPinnedColor)
        reject("pinned colour outside -1..63 for '" + id + "'");
    ColoringNode node{id, blocked, pinned};
    auto pos = std::lower_bound(
        nodes_.begin(), nodes_.end(), id,
        [](const ColoringNode& n, const std::string& s) { return n.id < s; });
    nodes_.insert(pos, std::move(node));
    ++stats_.nodesAdded;
}
void GraphColoring::removeNode(const std::string& id) {
    auto it = std::find_if(nodes_.begin(), nodes_.end(),
                           [&](const ColoringNode& n) { return n.id == id; });
    if (it == nodes_.end()) reject("unknown node '" + id + "'");
    std::size_t before = edges_.size();
    edges_.erase(std::remove_if(edges_.begin(), edges_.end(),
                                 [&](const auto& e) {
                                     return e.first == id || e.second == id;
                                 }),
                 edges_.end());
    stats_.edgesRemoved += before - edges_.size();
    nodes_.erase(it);
    ++stats_.nodesRemoved;
}
void GraphColoring::addEdge(const std::string& a, const std::string& b) {
    if (a == b)
        reject("self-loop on '" + a + "' is uncolourable by definition");
    if (!hasNode(a)) reject("unknown node '" + a + "'");
    if (!hasNode(b)) reject("unknown node '" + b + "'");
    if (hasEdge(a, b)) reject("duplicate edge '" + a + "'-'" + b + "'");
    if (edges_.size() >= kMaxEdges) reject("edge cap exceeded");
    auto e = normEdge(a, b);
    edges_.insert(std::lower_bound(edges_.begin(), edges_.end(), e), e);
    ++stats_.edgesAdded;
}
void GraphColoring::removeEdge(const std::string& a, const std::string& b) {
    auto e = normEdge(a, b);
    auto it = std::lower_bound(edges_.begin(), edges_.end(), e);
    if (it == edges_.end() || *it != e)
        reject("unknown edge '" + a + "'-'" + b + "'");
    edges_.erase(it);
    ++stats_.edgesRemoved;
}
void GraphColoring::setBlocked(const std::string& id, bool on) {
    findNode(id).blocked = on;
}
void GraphColoring::setPinned(const std::string& id, std::int64_t color) {
    ColoringNode& n = findNode(id);
    if (color < -1 || color > kMaxPinnedColor)
        reject("pinned colour outside -1..63 for '" + id + "'");
    n.pinned = color;
}
std::vector<ColoringNode> GraphColoring::nodes() const { return nodes_; }
std::vector<std::pair<std::string, std::string>> GraphColoring::edges() const {
    return edges_;
}

ColoringResult GraphColoring::solve() const {
    ++stats_.queries;
    ColoringResult out;
    std::vector<const ColoringNode*> active;
    std::map<std::string, std::size_t> idx;
    for (const auto& n : nodes_) {
        if (n.blocked) {
            out.blockedNodes.push_back(n.id);
        } else {
            idx[n.id] = active.size();
            active.push_back(&n);
        }
    }
    const std::size_t n = active.size();
    std::vector<std::vector<char>> adj(n, std::vector<char>(n, 0));
    std::vector<std::size_t> degree(n, 0);
    std::int64_t maxPin = -1;
    for (std::size_t i = 0; i < n; ++i) maxPin = std::max(maxPin, active[i]->pinned);
    for (const auto& e : edges_) {
        auto ia = idx.find(e.first), ib = idx.find(e.second);
        if (ia == idx.end() || ib == idx.end()) continue;  // blocked end
        adj[ia->second][ib->second] = adj[ib->second][ia->second] = 1;
        ++degree[ia->second];
        ++degree[ib->second];
        const ColoringNode& A = *active[ia->second];
        const ColoringNode& B = *active[ib->second];
        if (out.pinConflict.empty() && A.pinned >= 0 && A.pinned == B.pinned)
            out.pinConflict = {e.first, e.second};
    }

    // Exact maximum clique (Bron–Kerbosch with pivot) as the
    // lower-bound certificate.
    std::int64_t bestClique = 0;
    struct Clique {
        const GraphColoring* self;
        ColoringResult* out;
        const std::vector<std::vector<char>>* adj;
        std::int64_t* best;
        void run(std::vector<std::size_t> r, std::vector<std::size_t> p,
                 std::vector<std::size_t> x) {
            if (++out->nodesVisited > kMaxSearchNodes)
                self->reject("search node cap exceeded; refusing a "
                             "heuristic colouring");
            if (p.empty() && x.empty()) {
                *best = std::max(*best, static_cast<std::int64_t>(r.size()));
                return;
            }
            if (static_cast<std::int64_t>(r.size() + p.size()) <= *best)
                return;
            // Pivot: vertex in P∪X with most neighbours in P.
            std::size_t pivot = SIZE_MAX;
            std::size_t pivotCount = 0;
            auto consider = [&](std::size_t u) {
                std::size_t c = 0;
                for (std::size_t v : p) c += (*adj)[u][v] != 0;
                if (pivot == SIZE_MAX || c > pivotCount) {
                    pivot = u;
                    pivotCount = c;
                }
            };
            for (std::size_t u : p) consider(u);
            for (std::size_t u : x) consider(u);
            std::vector<std::size_t> todo;
            for (std::size_t v : p)
                if (!(*adj)[pivot][v]) todo.push_back(v);
            for (std::size_t v : todo) {
                std::vector<std::size_t> r2 = r, p2, x2;
                r2.push_back(v);
                for (std::size_t u : p)
                    if ((*adj)[v][u]) p2.push_back(u);
                for (std::size_t u : x)
                    if ((*adj)[v][u]) x2.push_back(u);
                run(std::move(r2), std::move(p2), std::move(x2));
                p.erase(std::remove(p.begin(), p.end(), v), p.end());
                x.push_back(v);
            }
        }
    };
    if (n > 0) {
        std::vector<std::size_t> all(n);
        for (std::size_t i = 0; i < n; ++i) all[i] = i;
        Clique c{this, &out, &adj, &bestClique};
        c.run({}, all, {});
    }
    out.cliqueLowerBound = bestClique;

    if (!out.pinConflict.empty()) {
        out.feasible = false;
        return out;
    }
    if (n == 0) return out;  // feasible, 0 colours

    // DSATUR exact k-colourability, k ascending from the bound.
    std::vector<std::int64_t> color(n, -1);
    struct Dsatur {
        const GraphColoring* self;
        ColoringResult* out;
        const std::vector<std::vector<char>>* adj;
        const std::vector<std::size_t>* degree;
        std::vector<std::int64_t>* color;
        std::int64_t k;
        std::size_t colored;
        bool run() {
            if (++out->nodesVisited > kMaxSearchNodes)
                self->reject("search node cap exceeded; refusing a "
                             "heuristic colouring");
            if (colored == color->size()) return true;
            std::size_t pick = SIZE_MAX;
            std::size_t pickSat = 0, pickDeg = 0;
            std::set<std::int64_t> pickForbidden;
            for (std::size_t i = 0; i < color->size(); ++i) {
                if ((*color)[i] >= 0) continue;
                std::set<std::int64_t> forb;
                for (std::size_t j = 0; j < color->size(); ++j)
                    if ((*adj)[i][j] && (*color)[j] >= 0)
                        forb.insert((*color)[j]);
                if (pick == SIZE_MAX || forb.size() > pickSat ||
                    (forb.size() == pickSat && (*degree)[i] > pickDeg)) {
                    pick = i;
                    pickSat = forb.size();
                    pickDeg = (*degree)[i];
                    pickForbidden = std::move(forb);
                }
            }
            for (std::int64_t c = 0; c < k; ++c) {
                if (pickForbidden.count(c)) continue;
                (*color)[pick] = c;
                ++colored;
                if (run()) return true;
                --colored;
                (*color)[pick] = -1;
            }
            return false;
        }
    };
    std::int64_t kStart = std::max({bestClique, maxPin + 1, std::int64_t{1}});
    // Greedy DSATUR upper bound guarantees the loop terminates:
    // at most max(n, maxPin+1) colours always suffice (pins are
    // conflict-free here, unpinned nodes take a fresh colour).
    std::int64_t kMax = std::max(static_cast<std::int64_t>(n), maxPin + 1);
    for (std::int64_t k = kStart; k <= kMax; ++k) {
        std::size_t precolored = 0;
        for (std::size_t i = 0; i < n; ++i) {
            color[i] = active[i]->pinned;
            precolored += color[i] >= 0;
        }
        Dsatur d{this, &out, &adj, &degree, &color, k, precolored};
        if (d.run()) {
            out.chromaticNumber = k;
            for (std::size_t i = 0; i < n; ++i)
                out.coloring.emplace_back(active[i]->id, color[i]);
            return out;
        }
    }
    reject("internal: no colouring at the greedy upper bound");  // unreachable
}

bool GraphColoring::verifyColoring(
    const std::vector<std::pair<std::string, std::int64_t>>& coloring) const {
    ++stats_.queries;
    std::map<std::string, std::int64_t> given;
    for (const auto& [id, c] : coloring) {
        if (c < 0 || c > kMaxPinnedColor) return false;
        if (!given.emplace(id, c).second) return false;
    }
    for (const auto& node : nodes_) {
        auto it = given.find(node.id);
        if (node.blocked) {
            if (it != given.end()) return false;
            continue;
        }
        if (it == given.end()) return false;
        if (node.pinned >= 0 && it->second != node.pinned) return false;
    }
    if (given.size() !=
        static_cast<std::size_t>(std::count_if(
            nodes_.begin(), nodes_.end(),
            [](const ColoringNode& x) { return !x.blocked; })))
        return false;
    for (const auto& e : edges_) {
        auto ia = given.find(e.first), ib = given.find(e.second);
        if (ia == given.end() || ib == given.end()) continue;
        if (ia->second == ib->second) return false;
    }
    return true;
}
bool GraphColoring::verifyResult(const ColoringResult& r) const {
    ColoringResult want = solve();
    return r.feasible == want.feasible &&
           r.chromaticNumber == want.chromaticNumber &&
           r.cliqueLowerBound == want.cliqueLowerBound &&
           r.coloring == want.coloring &&
           r.blockedNodes == want.blockedNodes &&
           r.pinConflict == want.pinConflict &&
           r.nodesVisited == want.nodesVisited;
}
void GraphColoring::clear() {
    stats_.nodesRemoved += nodes_.size();
    stats_.edgesRemoved += edges_.size();
    nodes_.clear();
    edges_.clear();
}
std::string GraphColoring::explain() const {
    return "Exact chromatic number by DSATUR branch-and-bound, k "
           "ascending from the exact maximum-clique lower bound; "
           "every smaller k was refuted by search, never estimated. "
           "The clique bound can be below the chromatic number "
           "(odd cycle 2 vs 3) — it certifies impossibility below "
           "itself, not tightness. Pinned colours are honoured; "
           "adjacent equal pins are feasible=false naming the edge, "
           "and a pin may force more colours than the unpinned "
           "optimum. Blocked nodes are what-if exclusions. Search "
           "past 5000000 nodes throws rather than approximating. "
           "Planning labels only; no physical output.";
}
core::json::Value GraphColoring::toJson() const {
    namespace json = core::json;
    json::Value narr(json::Value::Array{});
    for (const auto& n : nodes_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(n.id));
        o.set("blocked", json::Value(n.blocked));
        o.set("pinned", num(n.pinned));
        narr.push(std::move(o));
    }
    json::Value earr(json::Value::Array{});
    for (const auto& e : edges_) {
        json::Value o(json::Value::Object{});
        o.set("a", json::Value(e.first));
        o.set("b", json::Value(e.second));
        earr.push(std::move(o));
    }
    json::Value st(json::Value::Object{});
    st.set("nodesAdded", num(stats_.nodesAdded));
    st.set("nodesRemoved", num(stats_.nodesRemoved));
    st.set("edgesAdded", num(stats_.edgesAdded));
    st.set("edgesRemoved", num(stats_.edgesRemoved));
    st.set("queries", num(stats_.queries));
    st.set("rejected", num(stats_.rejected));
    json::Value root(json::Value::Object{});
    root.set("schema", json::Value("lumen-core23-graphcoloring/1"));
    root.set("nodes", std::move(narr));
    root.set("edges", std::move(earr));
    root.set("stats", std::move(st));
    return root;
}
GraphColoring GraphColoring::fromJson(const core::json::Value& v) {
    namespace json = core::json;
    strictKeys(kMod, v, {"schema", "nodes", "edges", "stats"}, "graphcoloring");
    if (stringField(kMod, v, "schema", "graphcoloring") !=
        "lumen-core23-graphcoloring/1")
        fail(kMod, "unknown schema");
    const auto* nodes = v.find("nodes");
    const auto* edges = v.find("edges");
    const auto* st = v.find("stats");
    if (!nodes->isArray() || !edges->isArray())
        fail(kMod, "nodes/edges not arrays");
    strictKeys(kMod, *st,
               {"nodesAdded", "nodesRemoved", "edgesAdded", "edgesRemoved",
                "queries", "rejected"},
               "graphcoloring.stats");
    GraphColoring out;
    std::string prev;
    bool first = true;
    for (const auto& e : nodes->asArray()) {
        strictKeys(kMod, e, {"id", "blocked", "pinned"}, "graphcoloring.node");
        std::string id = stringField(kMod, e, "id", "node");
        if (!first && !(prev < id)) fail(kMod, "nodes not strictly sorted");
        first = false;
        prev = id;
        out.addNode(id, boolField(kMod, e, "blocked", "node"),
                    intField(kMod, e, "pinned", "node"));
    }
    std::pair<std::string, std::string> prevE;
    first = true;
    for (const auto& e : edges->asArray()) {
        strictKeys(kMod, e, {"a", "b"}, "graphcoloring.edge");
        std::string a = stringField(kMod, e, "a", "edge");
        std::string b = stringField(kMod, e, "b", "edge");
        if (!(a < b)) fail(kMod, "edge endpoints not sorted");
        auto cur = std::make_pair(a, b);
        if (!first && !(prevE < cur)) fail(kMod, "edges not strictly sorted");
        first = false;
        prevE = cur;
        out.addEdge(a, b);
    }
    ColoringStats s;
    s.nodesAdded = countField(kMod, *st, "nodesAdded", "stats");
    s.nodesRemoved = countField(kMod, *st, "nodesRemoved", "stats");
    s.edgesAdded = countField(kMod, *st, "edgesAdded", "stats");
    s.edgesRemoved = countField(kMod, *st, "edgesRemoved", "stats");
    s.queries = countField(kMod, *st, "queries", "stats");
    s.rejected = countField(kMod, *st, "rejected", "stats");
    if (s.nodesAdded < s.nodesRemoved ||
        s.nodesAdded - s.nodesRemoved != out.nodes_.size() ||
        s.edgesAdded < s.edgesRemoved ||
        s.edgesAdded - s.edgesRemoved != out.edges_.size())
        fail(kMod, "stats identities do not hold");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core23
