#include "lumen/core26/graph_isomorphism.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <set>

#include "json_util.hpp"

namespace lumen::core26 {
namespace {
using namespace detail;
constexpr const char* kMod = "graphiso";
using Pair = std::pair<std::string, std::string>;

Pair normEdge(const std::string& a, const std::string& b) {
    return a < b ? Pair{a, b} : Pair{b, a};
}

// Active view of one side: nodes in id order, adjacency matrix.
struct ActiveSide {
    std::vector<IsoNode> nodes;
    std::vector<std::vector<bool>> adj;
    std::size_t edgeCount = 0;
};
}  // namespace

[[noreturn]] void GraphIsomorphism::reject(const std::string& m) const {
    ++stats_.rejected;
    fail(kMod, m);
}
void GraphIsomorphism::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen)
        reject("node id empty or over 128 bytes");
}
GraphIsomorphism::SideData& GraphIsomorphism::sideRef(IsoSide side) {
    return side == IsoSide::A ? a_ : b_;
}
const GraphIsomorphism::SideData& GraphIsomorphism::sideRef(
    IsoSide side) const {
    return side == IsoSide::A ? a_ : b_;
}
bool GraphIsomorphism::hasNode(IsoSide side, const std::string& id) const {
    const auto& ns = sideRef(side).nodes;
    return std::any_of(ns.begin(), ns.end(),
                       [&](const IsoNode& n) { return n.id == id; });
}
IsoNode& GraphIsomorphism::findNode(IsoSide side, const std::string& id) {
    for (auto& n : sideRef(side).nodes)
        if (n.id == id) return n;
    reject(std::string("unknown node '") + id + "' on side " +
           (side == IsoSide::A ? "A" : "B"));
}
const IsoNode& GraphIsomorphism::findNode(IsoSide side,
                                         const std::string& id) const {
    for (const auto& n : sideRef(side).nodes)
        if (n.id == id) return n;
    reject(std::string("unknown node '") + id + "' on side " +
           (side == IsoSide::A ? "A" : "B"));
}
std::vector<IsoNode> GraphIsomorphism::nodes(IsoSide side) const {
    return sideRef(side).nodes;
}
std::size_t GraphIsomorphism::nodeCount(IsoSide side) const {
    return sideRef(side).nodes.size();
}
std::vector<Pair> GraphIsomorphism::edges(IsoSide side) const {
    return sideRef(side).edges;
}
std::vector<Pair> GraphIsomorphism::pins() const { return pins_; }

void GraphIsomorphism::addNode(IsoSide side, const std::string& id,
                               const std::string& label, bool blocked) {
    requireId(id);
    if (label.size() > kMaxLabelLen) reject("label over 128 bytes");
    SideData& s = sideRef(side);
    if (hasNode(side, id)) reject("duplicate node '" + id + "'");
    if (s.nodes.size() >= kMaxNodesPerSide) reject("node cap exceeded");
    IsoNode n{id, label, blocked};
    auto pos = std::lower_bound(
        s.nodes.begin(), s.nodes.end(), id,
        [](const IsoNode& x, const std::string& v) { return x.id < v; });
    s.nodes.insert(pos, std::move(n));
    ++stats_.nodesAdded;
}
void GraphIsomorphism::removeNode(IsoSide side, const std::string& id) {
    SideData& s = sideRef(side);
    auto it = std::find_if(s.nodes.begin(), s.nodes.end(),
                           [&](const IsoNode& n) { return n.id == id; });
    if (it == s.nodes.end()) reject("unknown node '" + id + "'");
    for (const auto& e : s.edges)
        if (e.first == id || e.second == id)
            reject("node '" + id + "' still has incident edges");
    for (const auto& p : pins_)
        if ((side == IsoSide::A && p.first == id) ||
            (side == IsoSide::B && p.second == id))
            reject("node '" + id + "' is pinned; unpin first");
    s.nodes.erase(it);
    ++stats_.nodesRemoved;
}
void GraphIsomorphism::setLabel(IsoSide side, const std::string& id,
                                const std::string& label) {
    if (label.size() > kMaxLabelLen) reject("label over 128 bytes");
    findNode(side, id).label = label;
}
void GraphIsomorphism::setBlocked(IsoSide side, const std::string& id,
                                  bool on) {
    IsoNode& n = findNode(side, id);
    if (on) {
        for (const auto& p : pins_)
            if ((side == IsoSide::A && p.first == id) ||
                (side == IsoSide::B && p.second == id))
                reject("node '" + id + "' is pinned; unpin before blocking");
    }
    n.blocked = on;
}
bool GraphIsomorphism::hasEdge(IsoSide side, const std::string& a,
                               const std::string& b) const {
    const auto& es = sideRef(side).edges;
    return std::binary_search(es.begin(), es.end(), normEdge(a, b));
}
void GraphIsomorphism::addEdge(IsoSide side, const std::string& a,
                               const std::string& b) {
    (void)findNode(side, a);
    (void)findNode(side, b);
    if (a == b) reject("self-loop on '" + a + "'");
    SideData& s = sideRef(side);
    if (hasEdge(side, a, b))
        reject("duplicate edge '" + a + "'-'" + b + "'");
    if (s.edges.size() >= kMaxEdgesPerSide) reject("edge cap exceeded");
    Pair e = normEdge(a, b);
    s.edges.insert(std::lower_bound(s.edges.begin(), s.edges.end(), e), e);
    ++stats_.edgesAdded;
}
void GraphIsomorphism::removeEdge(IsoSide side, const std::string& a,
                                  const std::string& b) {
    SideData& s = sideRef(side);
    Pair e = normEdge(a, b);
    auto it = std::find(s.edges.begin(), s.edges.end(), e);
    if (it == s.edges.end())
        reject("unknown edge '" + a + "'-'" + b + "'");
    s.edges.erase(it);
    ++stats_.edgesRemoved;
}
void GraphIsomorphism::pin(const std::string& a, const std::string& b) {
    const IsoNode& na = findNode(IsoSide::A, a);
    const IsoNode& nb = findNode(IsoSide::B, b);
    if (na.blocked || nb.blocked)
        reject("cannot pin a blocked node ('" + a + "' -> '" + b + "')");
    for (const auto& p : pins_) {
        if (p.first == a) reject("A node '" + a + "' already pinned");
        if (p.second == b) reject("B node '" + b + "' already pinned");
    }
    Pair p{a, b};
    pins_.insert(std::lower_bound(pins_.begin(), pins_.end(), p), p);
    ++stats_.pinsSet;
}
void GraphIsomorphism::unpin(const std::string& a) {
    auto it = std::find_if(pins_.begin(), pins_.end(),
                           [&](const Pair& p) { return p.first == a; });
    if (it == pins_.end()) reject("A node '" + a + "' is not pinned");
    pins_.erase(it);
    ++stats_.pinsCleared;
}

namespace {
ActiveSide buildActive(const std::vector<IsoNode>& nodes,
                       const std::vector<Pair>& edges) {
    ActiveSide s;
    std::map<std::string, std::size_t> idx;
    for (const auto& n : nodes)
        if (!n.blocked) {
            idx[n.id] = s.nodes.size();
            s.nodes.push_back(n);
        }
    const std::size_t n = s.nodes.size();
    s.adj.assign(n, std::vector<bool>(n, false));
    for (const auto& e : edges) {
        auto ia = idx.find(e.first);
        auto ib = idx.find(e.second);
        if (ia == idx.end() || ib == idx.end()) continue;
        s.adj[ia->second][ib->second] = true;
        s.adj[ib->second][ia->second] = true;
        ++s.edgeCount;
    }
    return s;
}
std::vector<std::size_t> degrees(const ActiveSide& s) {
    std::vector<std::size_t> d(s.nodes.size(), 0);
    for (std::size_t i = 0; i < s.nodes.size(); ++i)
        for (bool e : s.adj[i]) d[i] += e ? 1 : 0;
    return d;
}
// Joint Weisfeiler-Leman colours: same colour id on both sides
// means indistinguishable so far. Any isomorphism must map a
// node to a same-colour node, so this only prunes, never decides.
std::pair<std::vector<int>, std::vector<int>> wlColours(
    const ActiveSide& A, const ActiveSide& B) {
    auto seed = [](const ActiveSide& s) {
        std::vector<std::pair<std::string, std::size_t>> keys;
        auto deg = degrees(s);
        for (std::size_t i = 0; i < s.nodes.size(); ++i)
            keys.emplace_back(s.nodes[i].label, deg[i]);
        return keys;
    };
    auto ka = seed(A), kb = seed(B);
    std::vector<std::pair<std::string, std::size_t>> all = ka;
    all.insert(all.end(), kb.begin(), kb.end());
    std::sort(all.begin(), all.end());
    all.erase(std::unique(all.begin(), all.end()), all.end());
    auto encode = [&](const std::vector<std::pair<std::string, std::size_t>>& ks) {
        std::vector<int> out;
        for (const auto& k : ks)
            out.push_back(static_cast<int>(
                std::lower_bound(all.begin(), all.end(), k) - all.begin()));
        return out;
    };
    std::vector<int> ca = encode(ka), cb = encode(kb);
    const std::size_t rounds = std::max(A.nodes.size(), B.nodes.size());
    for (std::size_t round = 0; round < rounds; ++round) {
        using Sig = std::pair<int, std::vector<int>>;
        auto sigs = [](const ActiveSide& s, const std::vector<int>& c) {
            std::vector<Sig> out(s.nodes.size());
            for (std::size_t i = 0; i < s.nodes.size(); ++i) {
                std::vector<int> nb;
                for (std::size_t j = 0; j < s.nodes.size(); ++j)
                    if (s.adj[i][j]) nb.push_back(c[j]);
                std::sort(nb.begin(), nb.end());
                out[i] = {c[i], std::move(nb)};
            }
            return out;
        };
        auto sa = sigs(A, ca), sb = sigs(B, cb);
        std::vector<Sig> uni = sa;
        uni.insert(uni.end(), sb.begin(), sb.end());
        std::sort(uni.begin(), uni.end());
        uni.erase(std::unique(uni.begin(), uni.end()), uni.end());
        auto enc = [&](const std::vector<Sig>& ss) {
            std::vector<int> out;
            for (const auto& x : ss)
                out.push_back(static_cast<int>(
                    std::lower_bound(uni.begin(), uni.end(), x) -
                    uni.begin()));
            return out;
        };
        std::vector<int> na = enc(sa), nb = enc(sb);
        std::set<int> before(ca.begin(), ca.end());
        before.insert(cb.begin(), cb.end());
        std::set<int> after(na.begin(), na.end());
        after.insert(nb.begin(), nb.end());
        ca = std::move(na);
        cb = std::move(nb);
        if (after.size() == before.size()) break;
    }
    return {ca, cb};
}
}  // namespace

namespace {
// Shared search: visits mappings in lexicographic order (A index
// ascending, B candidate ascending). onMapping returns false to
// stop early (count limit). Returns false + reason on a named
// structural mismatch before search starts.
struct Search {
    ActiveSide A, B;
    std::vector<int> colourA, colourB;
    std::vector<int> pinnedB;   // per A index, -1 = free
    std::vector<int> mapAB;     // per A index, -1 = unassigned
    std::vector<bool> usedB;
    std::uint64_t searchNodes = 0;
    std::string structuralReason;

    bool prepare(const std::vector<Pair>& pins) {
        const std::size_t n = A.nodes.size();
        if (n != B.nodes.size()) {
            structuralReason =
                "active node counts differ (" + std::to_string(n) +
                " vs " + std::to_string(B.nodes.size()) + ")";
            return false;
        }
        if (A.edgeCount != B.edgeCount) {
            structuralReason =
                "active edge counts differ (" +
                std::to_string(A.edgeCount) + " vs " +
                std::to_string(B.edgeCount) + ")";
            return false;
        }
        std::vector<std::string> la, lb;
        for (const auto& x : A.nodes) la.push_back(x.label);
        for (const auto& x : B.nodes) lb.push_back(x.label);
        std::sort(la.begin(), la.end());
        std::sort(lb.begin(), lb.end());
        if (la != lb) {
            structuralReason = "label multisets differ";
            return false;
        }
        std::map<std::string, std::size_t> ia, ib;
        for (std::size_t i = 0; i < n; ++i) {
            ia[A.nodes[i].id] = i;
            ib[B.nodes[i].id] = i;
        }
        pinnedB.assign(n, -1);
        for (const auto& p : pins) {
            std::size_t x = ia.at(p.first), y = ib.at(p.second);
            if (A.nodes[x].label != B.nodes[y].label) {
                structuralReason = "pinned pair '" + p.first + "' -> '" +
                                   p.second + "' has differing labels ('" +
                                   A.nodes[x].label + "' vs '" +
                                   B.nodes[y].label + "')";
                return false;
            }
            pinnedB[x] = static_cast<int>(y);
        }
        auto colours = wlColours(A, B);
        colourA = std::move(colours.first);
        colourB = std::move(colours.second);
        mapAB.assign(n, -1);
        usedB.assign(n, false);
        return true;
    }
    bool consistent(std::size_t a, std::size_t b) const {
        for (std::size_t x = 0; x < a; ++x) {
            bool ea = A.adj[a][x];
            bool eb = B.adj[b][static_cast<std::size_t>(mapAB[x])];
            if (ea != eb) return false;
        }
        return true;
    }
    // Returns false when the visitor asked to stop, or the cap hit
    // (capHit set). True when the space was exhausted.
    bool run(std::size_t a, const std::function<bool()>& onMapping,
             bool& capHit) {
        const std::size_t n = A.nodes.size();
        if (a == n) return onMapping();
        for (std::size_t b = 0; b < n; ++b) {
            if (usedB[b]) continue;
            if (pinnedB[a] >= 0 && pinnedB[a] != static_cast<int>(b))
                continue;
            if (colourA[a] != colourB[b]) continue;
            if (++searchNodes > GraphIsomorphism::kMaxSearchNodes) {
                capHit = true;
                return false;
            }
            if (!consistent(a, b)) continue;
            mapAB[a] = static_cast<int>(b);
            usedB[b] = true;
            bool keepGoing = run(a + 1, onMapping, capHit);
            mapAB[a] = -1;
            usedB[b] = false;
            if (!keepGoing) return false;
        }
        return true;
    }
};
}  // namespace

IsoResult GraphIsomorphism::solve() const {
    ++stats_.queries;
    IsoResult r;
    for (const auto& n : a_.nodes)
        if (n.blocked) r.blockedA.push_back(n.id);
    for (const auto& n : b_.nodes)
        if (n.blocked) r.blockedB.push_back(n.id);
    Search s;
    s.A = buildActive(a_.nodes, a_.edges);
    s.B = buildActive(b_.nodes, b_.edges);
    r.activeA = s.A.nodes.size();
    r.activeB = s.B.nodes.size();
    r.activeEdgesA = s.A.edgeCount;
    r.activeEdgesB = s.B.edgeCount;
    if (!s.prepare(pins_)) {
        r.feasible = false;
        r.infeasibleReason = s.structuralReason;
        return r;
    }
    bool capHit = false;
    std::vector<Pair> found;
    s.run(0,
          [&] {
              for (std::size_t i = 0; i < s.A.nodes.size(); ++i)
                  found.emplace_back(
                      s.A.nodes[i].id,
                      s.B.nodes[static_cast<std::size_t>(s.mapAB[i])].id);
              return false;  // first = lexicographically smallest
          },
          capHit);
    r.searchNodes = s.searchNodes;
    if (capHit)
        reject("search-node cap exceeded; isomorphism undecided, "
               "not reported as infeasible");
    if (found.empty() && !s.A.nodes.empty()) {
        r.feasible = false;
        r.infeasibleReason =
            "no label/edge/pin-preserving bijection exists "
            "(search exhausted)";
        return r;
    }
    r.mapping = std::move(found);
    return r;
}
IsoCount GraphIsomorphism::countIsomorphisms(std::uint64_t limit) const {
    ++stats_.queries;
    if (limit < 1 || limit > kMaxCountLimit)
        reject("count limit outside 1..1000000");
    IsoCount out;
    Search s;
    s.A = buildActive(a_.nodes, a_.edges);
    s.B = buildActive(b_.nodes, b_.edges);
    if (!s.prepare(pins_)) return out;
    bool capHit = false;
    s.run(0,
          [&] {
              ++out.count;
              if (out.count >= limit) {
                  out.truncated = true;
                  return false;
              }
              return true;
          },
          capHit);
    out.searchNodes = s.searchNodes;
    if (capHit)
        reject("search-node cap exceeded while counting; partial "
               "count discarded rather than reported");
    // Reaching the limit exactly at exhaustion also flags
    // truncated: we stopped without proving there are no more.
    return out;
}
bool GraphIsomorphism::verifyMapping(
    const std::vector<Pair>& mapping) const {
    ActiveSide A = buildActive(a_.nodes, a_.edges);
    ActiveSide B = buildActive(b_.nodes, b_.edges);
    if (A.nodes.size() != B.nodes.size() ||
        mapping.size() != A.nodes.size())
        return false;
    std::map<std::string, std::size_t> ia, ib;
    for (std::size_t i = 0; i < A.nodes.size(); ++i) ia[A.nodes[i].id] = i;
    for (std::size_t i = 0; i < B.nodes.size(); ++i) ib[B.nodes[i].id] = i;
    std::vector<int> mapAB(A.nodes.size(), -1);
    std::set<std::string> seenB;
    for (const auto& p : mapping) {
        auto x = ia.find(p.first);
        auto y = ib.find(p.second);
        if (x == ia.end() || y == ib.end()) return false;
        if (mapAB[x->second] >= 0 || !seenB.insert(p.second).second)
            return false;
        if (A.nodes[x->second].label != B.nodes[y->second].label)
            return false;
        mapAB[x->second] = static_cast<int>(y->second);
    }
    for (const auto& p : pins_) {
        auto x = ia.find(p.first);
        if (x == ia.end() ||
            B.nodes[static_cast<std::size_t>(mapAB[x->second])].id !=
                p.second)
            return false;
    }
    for (std::size_t i = 0; i < A.nodes.size(); ++i)
        for (std::size_t j = 0; j < A.nodes.size(); ++j)
            if (A.adj[i][j] !=
                B.adj[static_cast<std::size_t>(mapAB[i])]
                     [static_cast<std::size_t>(mapAB[j])])
                return false;
    return true;
}
bool GraphIsomorphism::verifyResult(const IsoResult& r) const {
    return r == solve();
}
void GraphIsomorphism::clear() {
    stats_.nodesRemoved += a_.nodes.size() + b_.nodes.size();
    stats_.edgesRemoved += a_.edges.size() + b_.edges.size();
    stats_.pinsCleared += pins_.size();
    a_ = SideData{};
    b_ = SideData{};
    pins_.clear();
}
std::string GraphIsomorphism::explain() const {
    return "Exact labelled graph isomorphism by backtracking with "
           "joint Weisfeiler-Leman colour pruning: feasible gives "
           "the lexicographically smallest label/edge/pin-"
           "preserving bijection, infeasible is a proof (named "
           "structural mismatch or exhausted search), and past "
           "the search-node cap it throws rather than guessing. "
           "Non-edges must map to non-edges; empty labels match "
           "only empty. Blocked nodes and their incident edges "
           "are excluded and listed. countIsomorphisms stops at "
           "its limit and flags truncation, so a truncated count "
           "is a floor. A mapping is a proposal for the normal "
           "undoable paths; no physical output.";
}
core::json::Value GraphIsomorphism::toJson() const {
    namespace json = core::json;
    auto sideJson = [](const SideData& s) {
        json::Value narr(json::Value::Array{});
        for (const auto& n : s.nodes) {
            json::Value o(json::Value::Object{});
            o.set("id", json::Value(n.id));
            o.set("label", json::Value(n.label));
            o.set("blocked", json::Value(n.blocked));
            narr.push(std::move(o));
        }
        json::Value earr(json::Value::Array{});
        for (const auto& e : s.edges) {
            json::Value o(json::Value::Object{});
            o.set("a", json::Value(e.first));
            o.set("b", json::Value(e.second));
            earr.push(std::move(o));
        }
        json::Value side(json::Value::Object{});
        side.set("nodes", std::move(narr));
        side.set("edges", std::move(earr));
        return side;
    };
    json::Value parr(json::Value::Array{});
    for (const auto& p : pins_) {
        json::Value o(json::Value::Object{});
        o.set("a", json::Value(p.first));
        o.set("b", json::Value(p.second));
        parr.push(std::move(o));
    }
    json::Value st(json::Value::Object{});
    st.set("nodesAdded", num(stats_.nodesAdded));
    st.set("nodesRemoved", num(stats_.nodesRemoved));
    st.set("edgesAdded", num(stats_.edgesAdded));
    st.set("edgesRemoved", num(stats_.edgesRemoved));
    st.set("pinsSet", num(stats_.pinsSet));
    st.set("pinsCleared", num(stats_.pinsCleared));
    st.set("queries", num(stats_.queries));
    st.set("rejected", num(stats_.rejected));
    json::Value root(json::Value::Object{});
    root.set("schema", json::Value("lumen-core26-graphiso/1"));
    root.set("sideA", sideJson(a_));
    root.set("sideB", sideJson(b_));
    root.set("pins", std::move(parr));
    root.set("stats", std::move(st));
    return root;
}
GraphIsomorphism GraphIsomorphism::fromJson(const core::json::Value& v) {
    namespace json = core::json;
    strictKeys(kMod, v, {"schema", "sideA", "sideB", "pins", "stats"},
               "graphiso");
    if (stringField(kMod, v, "schema", "graphiso") !=
        "lumen-core26-graphiso/1")
        fail(kMod, "unknown schema");
    const auto* st = v.find("stats");
    strictKeys(kMod, *st,
               {"nodesAdded", "nodesRemoved", "edgesAdded", "edgesRemoved",
                "pinsSet", "pinsCleared", "queries", "rejected"},
               "graphiso.stats");
    GraphIsomorphism out;
    auto loadSide = [&](const char* key, IsoSide side) {
        const auto* s = v.find(key);
        strictKeys(kMod, *s, {"nodes", "edges"}, key);
        const auto* ns = s->find("nodes");
        const auto* es = s->find("edges");
        if (!ns->isArray() || !es->isArray())
            fail(kMod, "nodes/edges not arrays");
        std::string prev;
        bool first = true;
        for (const auto& e : ns->asArray()) {
            strictKeys(kMod, e, {"id", "label", "blocked"}, "graphiso.node");
            std::string id = stringField(kMod, e, "id", "node");
            if (!first && !(prev < id))
                fail(kMod, "nodes not strictly sorted");
            first = false;
            prev = id;
            out.addNode(side, id, stringField(kMod, e, "label", "node"),
                        boolField(kMod, e, "blocked", "node"));
        }
        Pair prevEdge;
        first = true;
        for (const auto& e : es->asArray()) {
            strictKeys(kMod, e, {"a", "b"}, "graphiso.edge");
            Pair edge{stringField(kMod, e, "a", "edge"),
                      stringField(kMod, e, "b", "edge")};
            if (!(edge.first < edge.second))
                fail(kMod, "edge endpoints not normalised");
            if (!first && !(prevEdge < edge))
                fail(kMod, "edges not strictly sorted");
            first = false;
            prevEdge = edge;
            out.addEdge(side, edge.first, edge.second);
        }
    };
    loadSide("sideA", IsoSide::A);
    loadSide("sideB", IsoSide::B);
    const auto* pins = v.find("pins");
    if (!pins->isArray()) fail(kMod, "pins not an array");
    std::string prevPin;
    bool firstPin = true;
    for (const auto& e : pins->asArray()) {
        strictKeys(kMod, e, {"a", "b"}, "graphiso.pin");
        std::string a = stringField(kMod, e, "a", "pin");
        if (!firstPin && !(prevPin < a))
            fail(kMod, "pins not strictly sorted by A id");
        firstPin = false;
        prevPin = a;
        out.pin(a, stringField(kMod, e, "b", "pin"));
    }
    IsoStats s;
    s.nodesAdded = countField(kMod, *st, "nodesAdded", "stats");
    s.nodesRemoved = countField(kMod, *st, "nodesRemoved", "stats");
    s.edgesAdded = countField(kMod, *st, "edgesAdded", "stats");
    s.edgesRemoved = countField(kMod, *st, "edgesRemoved", "stats");
    s.pinsSet = countField(kMod, *st, "pinsSet", "stats");
    s.pinsCleared = countField(kMod, *st, "pinsCleared", "stats");
    s.queries = countField(kMod, *st, "queries", "stats");
    s.rejected = countField(kMod, *st, "rejected", "stats");
    if (s.nodesAdded < s.nodesRemoved ||
        s.nodesAdded - s.nodesRemoved !=
            out.a_.nodes.size() + out.b_.nodes.size() ||
        s.edgesAdded < s.edgesRemoved ||
        s.edgesAdded - s.edgesRemoved !=
            out.a_.edges.size() + out.b_.edges.size() ||
        s.pinsSet < s.pinsCleared ||
        s.pinsSet - s.pinsCleared != out.pins_.size())
        fail(kMod, "stats identities do not hold");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core26
