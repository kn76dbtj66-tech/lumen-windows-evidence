// LUMEN fx5 node-graph creator (S15.01). See node_graph.hpp.
// Build lib: g++ -std=c++20 -O2 -fPIC -shared -Iinclude
//   src/fx5/node_graph.cpp -o build/liblumen_fx5graph.so
#include "lumen/fx5/node_graph.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <sstream>

namespace lumen::fx5::node {
namespace {
constexpr double kPi = 3.14159265358979323846;
bool finite(double v) noexcept { return std::isfinite(v); }
double sane(double v) noexcept { return finite(v) ? v : 0.0; }
std::uint32_t hash32(std::uint32_t x) noexcept {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
// Percent-encode outside [A-Za-z0-9._-]; empty -> "%00".
std::string enc(std::string_view s) {
    if (s.empty()) return "%00";
    std::string r; char buf[4];
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '.' || c == '_' || c == '-') r += char(c);
        else { std::snprintf(buf, sizeof buf, "%%%02X", c); r += buf; }
    }
    return r;
}
bool dec(std::string_view s, std::string& out) {
    if (s == "%00") { out.clear(); return true; }
    out.clear();
    auto val = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10
             : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    };
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') { out += s[i]; continue; }
        if (i + 2 >= s.size()) return false;
        const int hi = val(s[i + 1]), lo = val(s[i + 2]);
        if (hi < 0 || lo < 0) return false;
        out += char(hi * 16 + lo); i += 2;
    }
    return true;
}
std::string num(double v) {
    char buf[40]; std::snprintf(buf, sizeof buf, "%.17g", sane(v)); return buf;
}
bool parseD(std::string_view s, double& out) {
    if (s.empty()) return false;
    try { std::size_t u = 0; out = std::stod(std::string(s), &u);
          return u == s.size() && finite(out); } catch (...) { return false; }
}
bool parseI(std::string_view s, long long& out) {
    if (s.empty()) return false;
    try { std::size_t u = 0; out = std::stoll(std::string(s), &u);
          return u == s.size(); } catch (...) { return false; }
}
std::array<double, 4> defaults(Kind k) noexcept {
    switch (k) {
        case Kind::Constant: return {0.5, 0, 0, 0};
        case Kind::Lfo: return {0.5, 0.5, 0.5, 1.0};   // Hz, amp, offset, spread
        case Kind::Noise: return {2.0, 0.5, 0.5, 1.0}; // Hz, amp, offset, seed
        case Kind::Scale: return {1, 0, 0, 0};
        case Kind::Offset: return {0, 0, 0, 0};
        case Kind::Clamp: return {0, 1, 0, 0};
        case Kind::Quantize: return {0.25, 0, 0, 0};
        case Kind::Mix: return {0.5, 0, 0, 0};
        default: return {0, 0, 0, 0};
    }
}
} // namespace

const char* kindName(Kind k) noexcept {
    switch (k) {
        case Kind::Constant: return "constant"; case Kind::Lfo: return "lfo";
        case Kind::Noise: return "noise"; case Kind::Scale: return "scale";
        case Kind::Offset: return "offset"; case Kind::Clamp: return "clamp";
        case Kind::Quantize: return "quantize"; case Kind::Add: return "add";
        case Kind::Multiply: return "multiply"; case Kind::Mix: return "mix";
        case Kind::Output: return "output";
    }
    return "constant";
}
const char* attrName(Attr a) noexcept {
    switch (a) {
        case Attr::Dimmer: return "dimmer"; case Attr::Pan: return "pan";
        case Attr::Tilt: return "tilt"; case Attr::Red: return "red";
        case Attr::Green: return "green"; case Attr::Blue: return "blue";
    }
    return "dimmer";
}
bool kindFromName(std::string_view s, Kind& out) noexcept {
    for (int i = 0; i <= int(Kind::Output); ++i)
        if (s == kindName(Kind(i))) { out = Kind(i); return true; }
    return false;
}
bool attrFromName(std::string_view s, Attr& out) noexcept {
    for (int i = 0; i <= int(Attr::Blue); ++i)
        if (s == attrName(Attr(i))) { out = Attr(i); return true; }
    return false;
}
int inputCount(Kind k) noexcept {
    switch (k) {
        case Kind::Constant: case Kind::Lfo: case Kind::Noise: return 0;
        case Kind::Add: case Kind::Multiply: case Kind::Mix: return 2;
        default: return 1;
    }
}
double EffectParams::get(Attr a) const noexcept {
    switch (a) {
        case Attr::Dimmer: return dimmer; case Attr::Pan: return pan;
        case Attr::Tilt: return tilt; case Attr::Red: return red;
        case Attr::Green: return green; case Attr::Blue: return blue;
    }
    return 0;
}

const Node* Graph::find(int id) const noexcept {
    for (const auto& n : nodes_) if (n.id == id) return &n;
    return nullptr;
}
void Graph::pushUndo() {
    undo_.push_back(save());
    if (undo_.size() > 64) undo_.erase(undo_.begin());
    redo_.clear();
}
bool Graph::reaches(int from, int target) const {
    std::vector<int> stack{from}; std::set<int> seen;
    while (!stack.empty()) {
        const int cur = stack.back(); stack.pop_back();
        if (cur == target) return true;
        if (!seen.insert(cur).second) continue;
        for (const auto& e : edges_) if (e.from == cur) stack.push_back(e.to);
    }
    return false;
}

int Graph::addNode(Kind kind, std::string name) {
    if (nodes_.size() >= 256) { error_ = "node limit (256)"; return -1; }
    pushUndo();
    Node n; n.id = nextId_++; n.kind = kind; n.p = defaults(kind);
    n.name = name.empty() ? std::string(kindName(kind)) + " " + std::to_string(n.id)
                          : std::move(name);
    n.x = 40 + double(nodes_.size() % 6) * 150;
    n.y = 40 + double(nodes_.size() / 6) * 110;
    nodes_.push_back(std::move(n));
    error_.clear();
    return nodes_.back().id;
}
bool Graph::removeNode(int id) {
    if (!find(id)) { error_ = "no such node"; return false; }
    pushUndo();
    std::erase_if(nodes_, [&](const Node& n) { return n.id == id; });
    std::erase_if(edges_, [&](const Edge& e) { return e.from == id || e.to == id; });
    error_.clear(); return true;
}
bool Graph::connect(int from, int to, int port) {
    const Node* a = find(from); const Node* b = find(to);
    if (!a || !b) { error_ = "connect: unknown node"; return false; }
    if (from == to) { error_ = "connect: self-loop rejected"; return false; }
    if (a->kind == Kind::Output) { error_ = "connect: output node has no output port"; return false; }
    if (port < 0 || port >= inputCount(b->kind)) {
        error_ = "connect: port out of range for " + std::string(kindName(b->kind));
        return false;
    }
    if (reaches(to, from)) { error_ = "connect: would create a cycle"; return false; }
    pushUndo();
    std::erase_if(edges_, [&](const Edge& e) { return e.to == to && e.port == port; });
    edges_.push_back({from, to, port});
    error_.clear(); return true;
}
bool Graph::disconnect(int to, int port) {
    const auto it = std::find_if(edges_.begin(), edges_.end(),
        [&](const Edge& e) { return e.to == to && e.port == port; });
    if (it == edges_.end()) { error_ = "disconnect: no such edge"; return false; }
    pushUndo(); edges_.erase(it); error_.clear(); return true;
}
bool Graph::setParam(int id, int index, double value) {
    if (!find(id) || index < 0 || index > 3 || !finite(value)) {
        error_ = "setParam: bad node/index/value"; return false;
    }
    pushUndo();
    for (auto& n : nodes_) if (n.id == id) n.p[std::size_t(index)] = value;
    error_.clear(); return true;
}
bool Graph::setAttr(int id, Attr attr) {
    const Node* n = find(id);
    if (!n || n->kind != Kind::Output) { error_ = "setAttr: not an output node"; return false; }
    pushUndo();
    for (auto& m : nodes_) if (m.id == id) m.attr = attr;
    error_.clear(); return true;
}
bool Graph::setPosition(int id, double x, double y) {
    if (!find(id) || !finite(x) || !finite(y)) { error_ = "setPosition: bad input"; return false; }
    pushUndo();
    for (auto& n : nodes_) if (n.id == id) { n.x = x; n.y = y; }
    error_.clear(); return true;
}
bool Graph::rename(int id, std::string name) {
    if (!find(id)) { error_ = "rename: no such node"; return false; }
    pushUndo();
    for (auto& n : nodes_) if (n.id == id) n.name = std::move(name);
    error_.clear(); return true;
}
void Graph::clear() { pushUndo(); nodes_.clear(); edges_.clear(); error_.clear(); }

std::vector<std::string> Graph::validate() const {
    std::vector<std::string> issues;
    int outputs = 0;
    std::array<int, 6> attrUse{};
    for (const auto& n : nodes_) {
        if (n.kind == Kind::Output) { ++outputs; attrUse[std::size_t(n.attr)]++; }
        for (int port = 0; port < inputCount(n.kind); ++port) {
            const bool wired = std::any_of(edges_.begin(), edges_.end(),
                [&](const Edge& e) { return e.to == n.id && e.port == port; });
            if (!wired)
                issues.push_back("warn: " + n.name + " input " + std::to_string(port)
                                 + " unconnected (reads 0)");
        }
    }
    if (outputs == 0) issues.push_back("no output node");
    for (int i = 0; i < 6; ++i)
        if (attrUse[std::size_t(i)] > 1)
            issues.push_back("warn: multiple outputs drive " + std::string(attrName(Attr(i)))
                             + " (last wins)");
    for (const auto& e : edges_)
        if (!find(e.from) || !find(e.to)) issues.push_back("dangling edge");
    // Defensive cycle check (connect/load already reject cycles).
    for (const auto& n : nodes_)
        for (const auto& e : edges_)
            if (e.from == n.id && reaches(e.to, n.id)) {
                issues.push_back("cycle through node " + std::to_string(n.id));
                return issues;
            }
    return issues;
}
bool Graph::valid() const {
    for (const auto& i : validate()) if (!i.starts_with("warn:")) return false;
    return true;
}

EffectParams Graph::evaluate(double timeSec, int fixtureIndex, int fixtureCount) const {
    EffectParams out;
    const double t = sane(timeSec);
    const double phase = fixtureCount > 1
        ? double(std::clamp(fixtureIndex, 0, fixtureCount - 1)) / double(fixtureCount - 1)
        : 0.0;
    // Topo order (Kahn); nodes in a (rejected-anyway) cycle evaluate to 0.
    std::map<int, double> value;
    std::map<int, int> indeg;
    for (const auto& n : nodes_) indeg[n.id] = 0;
    for (const auto& e : edges_) if (indeg.count(e.to)) indeg[e.to]++;
    std::vector<int> ready;
    for (const auto& n : nodes_) if (indeg[n.id] == 0) ready.push_back(n.id);
    auto input = [&](int id, int port, double fallback) {
        for (const auto& e : edges_)
            if (e.to == id && e.port == port) {
                const auto it = value.find(e.from);
                return it == value.end() ? fallback : it->second;
            }
        return fallback;
    };
    while (!ready.empty()) {
        const int id = ready.back(); ready.pop_back();
        const Node* n = find(id);
        double v = 0;
        if (n) {
            const double in0 = input(id, 0, 0.0);
            const double in1 = input(id, 1, n->kind == Kind::Mix ? in0 : 0.0);
            switch (n->kind) {
                case Kind::Constant: v = n->p[0]; break;
                case Kind::Lfo:
                    v = n->p[2] + n->p[1] * std::sin(2 * kPi * (n->p[0] * t + n->p[3] * phase));
                    break;
                case Kind::Noise: {
                    const auto step = std::uint32_t(std::max(0.0, std::floor(t * std::abs(n->p[0]))));
                    const auto seed = std::uint32_t(n->p[3]) * 2654435761u
                                    ^ std::uint32_t(fixtureIndex + 1) * 40503u;
                    v = n->p[2] + n->p[1] * (2.0 * (hash32(seed ^ step * 2246822519u) >> 8)
                                              / 16777216.0 - 1.0);
                    break;
                }
                case Kind::Scale: v = in0 * n->p[0]; break;
                case Kind::Offset: v = in0 + n->p[0]; break;
                case Kind::Clamp: v = std::clamp(in0, std::min(n->p[0], n->p[1]),
                                                  std::max(n->p[0], n->p[1])); break;
                case Kind::Quantize:
                    v = n->p[0] > 1e-9 ? std::round(in0 / n->p[0]) * n->p[0] : in0; break;
                case Kind::Add: v = in0 + in1; break;
                case Kind::Multiply: v = in0 * in1; break;
                case Kind::Mix: v = in0 * (1 - std::clamp(n->p[0], 0.0, 1.0))
                                  + in1 * std::clamp(n->p[0], 0.0, 1.0); break;
                case Kind::Output: v = in0; break;
            }
        }
        value[id] = sane(v);
        for (const auto& e : edges_)
            if (e.from == id && --indeg[e.to] == 0) ready.push_back(e.to);
    }
    for (const auto& n : nodes_) {  // node order: later Output wins
        if (n.kind != Kind::Output) continue;
        const auto it = value.find(n.id);
        const double v = std::clamp(it == value.end() ? 0.0 : it->second, 0.0, 1.0);
        out.driven[std::size_t(n.attr)] = true;
        switch (n.attr) {
            case Attr::Dimmer: out.dimmer = v; break;
            case Attr::Pan: out.pan = v; break;
            case Attr::Tilt: out.tilt = v; break;
            case Attr::Red: out.red = v; break;
            case Attr::Green: out.green = v; break;
            case Attr::Blue: out.blue = v; break;
        }
    }
    return out;
}

int Graph::renderDmx(double timeSec, int fixtureCount, int baseAddress,
                     std::span<std::uint8_t> universe) const {
    if (!valid() || universe.size() < 512) return -1;
    std::fill(universe.begin(), universe.begin() + 512, std::uint8_t(0));
    const int count = std::clamp(fixtureCount, 0, 85);
    int active = 0;
    for (int i = 0; i < count; ++i) {
        const EffectParams p = evaluate(timeSec, i, count);
        const std::array<double, 6> vals{p.dimmer, p.pan, p.tilt, p.red, p.green, p.blue};
        for (int c = 0; c < 6; ++c) {
            const int addr = baseAddress - 1 + i * 6 + c;
            if (addr < 0 || addr >= 512) continue;
            const auto byte = std::uint8_t(std::lround(std::clamp(vals[std::size_t(c)], 0.0, 1.0) * 255.0));
            universe[std::size_t(addr)] = byte;
            if (byte) ++active;
        }
    }
    return active;
}

std::string Graph::save() const {
    std::ostringstream os;
    os << "LUMEN-FXGRAPH 1\n";
    for (const auto& n : nodes_)
        os << "node " << n.id << ' ' << kindName(n.kind) << ' ' << attrName(n.attr)
           << ' ' << num(n.p[0]) << ' ' << num(n.p[1]) << ' ' << num(n.p[2]) << ' '
           << num(n.p[3]) << ' ' << num(n.x) << ' ' << num(n.y) << ' ' << enc(n.name) << '\n';
    for (const auto& e : edges_)
        os << "edge " << e.from << ' ' << e.to << ' ' << e.port << '\n';
    os << "end\n";
    return os.str();
}

bool Graph::restore(std::string_view text, bool recordUndo) {
    Graph tmp;
    std::istringstream is{std::string(text)};
    std::string line;
    if (!std::getline(is, line) || line != "LUMEN-FXGRAPH 1") {
        error_ = "load: bad header"; return false;
    }
    bool ended = false;
    while (std::getline(is, line)) {
        if (line.empty()) continue;
        if (line == "end") { ended = true; break; }
        std::istringstream ls(line);
        std::vector<std::string> tok; std::string w;
        while (ls >> w) tok.push_back(w);
        if (tok.empty()) continue;
        if (tok[0] == "node" && tok.size() == 11) {
            long long id; Kind kind; Attr attr; Node n;
            if (!parseI(tok[1], id) || id <= 0 || tmp.find(int(id))
                || !kindFromName(tok[2], kind) || !attrFromName(tok[3], attr)
                || !parseD(tok[4], n.p[0]) || !parseD(tok[5], n.p[1])
                || !parseD(tok[6], n.p[2]) || !parseD(tok[7], n.p[3])
                || !parseD(tok[8], n.x) || !parseD(tok[9], n.y)
                || !dec(tok[10], n.name)) { error_ = "load: bad node line"; return false; }
            n.id = int(id); n.kind = kind; n.attr = attr;
            tmp.nodes_.push_back(std::move(n));
            tmp.nextId_ = std::max(tmp.nextId_, int(id) + 1);
        } else if (tok[0] == "edge" && tok.size() == 4) {
            long long from, to, port;
            if (!parseI(tok[1], from) || !parseI(tok[2], to) || !parseI(tok[3], port)) {
                error_ = "load: bad edge line"; return false;
            }
            // Reuse connect() validation on the temp graph (no undo noise:
            // tmp history is discarded).
            if (!tmp.connect(int(from), int(to), int(port))) {
                error_ = "load: " + tmp.error_; return false;
            }
        } else { error_ = "load: unknown line"; return false; }
    }
    if (!ended) { error_ = "load: missing end"; return false; }
    if (recordUndo) pushUndo();
    nodes_ = std::move(tmp.nodes_); edges_ = std::move(tmp.edges_);
    nextId_ = tmp.nextId_; error_.clear();
    return true;
}
bool Graph::load(std::string_view text) { return restore(text, true); }
bool Graph::undo() {
    if (undo_.empty()) { error_ = "nothing to undo"; return false; }
    redo_.push_back(save());
    const std::string prev = undo_.back(); undo_.pop_back();
    return restore(prev, false);
}
bool Graph::redo() {
    if (redo_.empty()) { error_ = "nothing to redo"; return false; }
    undo_.push_back(save());
    const std::string next = redo_.back(); redo_.pop_back();
    return restore(next, false);
}

Graph demoGraph() {
    Graph g;
    const int lfo = g.addNode(Kind::Lfo, "LFO dimmer");
    const int scale = g.addNode(Kind::Scale, "Scala 0.9");
    g.setParam(scale, 0, 0.9);
    const int dim = g.addNode(Kind::Output, "Out dimmer");
    g.connect(lfo, scale, 0); g.connect(scale, dim, 0);
    const int panLfo = g.addNode(Kind::Lfo, "LFO pan");
    g.setParam(panLfo, 0, 0.25); g.setParam(panLfo, 1, 0.35); g.setParam(panLfo, 3, 0.5);
    const int pan = g.addNode(Kind::Output, "Out pan");
    g.setAttr(pan, Attr::Pan); g.connect(panLfo, pan, 0);
    const int red = g.addNode(Kind::Constant, "Rosso 0.8");
    g.setParam(red, 0, 0.8);
    const int redOut = g.addNode(Kind::Output, "Out rosso");
    g.setAttr(redOut, Attr::Red); g.connect(red, redOut, 0);
    const int noise = g.addNode(Kind::Noise, "Noise blu");
    const int blueOut = g.addNode(Kind::Output, "Out blu");
    g.setAttr(blueOut, Attr::Blue); g.connect(noise, blueOut, 0);
    return g;
}
} // namespace lumen::fx5::node

// ------------------------------------------------------------------ C ABI
namespace {
using lumen::fx5::node::Graph;
Graph* asGraph(void* g) { return static_cast<Graph*>(g); }
int writeStr(const std::string& s, char* buf, int cap) {
    if (!buf || cap <= 0) return 0;
    const int n = int(std::min<std::size_t>(s.size(), std::size_t(cap - 1)));
    std::memcpy(buf, s.data(), std::size_t(n)); buf[n] = '\0';
    return n;
}
std::string jsonEsc(const std::string& s) {
    std::string r;
    for (char c : s) {
        if (c == '"' || c == '\\') { r += '\\'; r += c; }
        else if (static_cast<unsigned char>(c) < 0x20) r += ' ';
        else r += c;
    }
    return r;
}
} // namespace

extern "C" {
void* lumen_fx_graph_create_demo() {
    return new Graph(lumen::fx5::node::demoGraph());
}
void lumen_fx_graph_destroy(void* g) { delete asGraph(g); }
int lumen_fx_graph_add_node(void* g, int kind) {
    if (!g || kind < 0 || kind > int(lumen::fx5::node::Kind::Output)) return -1;
    return asGraph(g)->addNode(lumen::fx5::node::Kind(kind));
}
int lumen_fx_graph_remove_node(void* g, int id) {
    return g && asGraph(g)->removeNode(id) ? 1 : 0;
}
int lumen_fx_graph_connect(void* g, int from, int to, int port) {
    return g && asGraph(g)->connect(from, to, port) ? 1 : 0;
}
int lumen_fx_graph_disconnect(void* g, int to, int port) {
    return g && asGraph(g)->disconnect(to, port) ? 1 : 0;
}
int lumen_fx_graph_set_param(void* g, int id, int index, double value) {
    return g && asGraph(g)->setParam(id, index, value) ? 1 : 0;
}
int lumen_fx_graph_set_attr(void* g, int id, int attr) {
    if (!g || attr < 0 || attr > int(lumen::fx5::node::Attr::Blue)) return 0;
    return asGraph(g)->setAttr(id, lumen::fx5::node::Attr(attr)) ? 1 : 0;
}
int lumen_fx_graph_undo(void* g) { return g && asGraph(g)->undo() ? 1 : 0; }
int lumen_fx_graph_redo(void* g) { return g && asGraph(g)->redo() ? 1 : 0; }
int lumen_fx_graph_reset_demo(void* g) {
    if (!g) return 0;
    return asGraph(g)->load(lumen::fx5::node::demoGraph().save()) ? 1 : 0;
}
int lumen_fx_graph_render(void* g, double timeSec, int fixtures,
                          unsigned char* universe512, double* preview, int previewCap) {
    if (!g || !universe512) return -1;
    std::span<std::uint8_t> uni(universe512, 512);
    const int active = asGraph(g)->renderDmx(timeSec, fixtures, 1, uni);
    if (preview && previewCap > 0)
        for (int i = 0; i < std::min(fixtures, previewCap); ++i)
            preview[i] = asGraph(g)->evaluate(timeSec, i, fixtures).dimmer;
    return active;
}
int lumen_fx_graph_state_json(void* g, char* buf, int cap) {
    if (!g) return writeStr("{}", buf, cap);
    const Graph& gr = *asGraph(g);
    std::ostringstream os;
    os << "{\"nodes\":[";
    bool first = true;
    for (const auto& n : gr.nodes()) {
        if (!first) os << ',';
        first = false;
        os << "{\"id\":" << n.id << ",\"kind\":\"" << lumen::fx5::node::kindName(n.kind)
           << "\",\"name\":\"" << jsonEsc(n.name) << "\",\"attr\":\""
           << lumen::fx5::node::attrName(n.attr) << "\",\"inputs\":"
           << lumen::fx5::node::inputCount(n.kind) << ",\"p\":[";
        for (int i = 0; i < 4; ++i) { if (i) os << ','; os << n.p[std::size_t(i)]; }
        os << "],\"x\":" << n.x << ",\"y\":" << n.y << '}';
    }
    os << "],\"edges\":[";
    first = true;
    for (const auto& e : gr.edges()) {
        if (!first) os << ',';
        first = false;
        os << "{\"from\":" << e.from << ",\"to\":" << e.to << ",\"port\":" << e.port << '}';
    }
    os << "],\"issues\":[";
    first = true;
    for (const auto& i : gr.validate()) {
        if (!first) os << ',';
        first = false;
        os << '"' << jsonEsc(i) << '"';
    }
    os << "],\"valid\":" << (gr.valid() ? "true" : "false")
       << ",\"canUndo\":" << (gr.canUndo() ? "true" : "false")
       << ",\"canRedo\":" << (gr.canRedo() ? "true" : "false") << '}';
    return writeStr(os.str(), buf, cap);
}
int lumen_fx_graph_save(void* g, char* buf, int cap) {
    return g ? writeStr(asGraph(g)->save(), buf, cap) : 0;
}
int lumen_fx_graph_load(void* g, const char* text) {
    return g && text && asGraph(g)->load(text) ? 1 : 0;
}
int lumen_fx_graph_last_error(void* g, char* buf, int cap) {
    return g ? writeStr(asGraph(g)->lastError(), buf, cap) : 0;
}
} // extern "C"
