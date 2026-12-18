// LUMEN fx6 — effect graph, modulation matrix, automation. See fx6.hpp.
#include "lumen/fx6/fx6.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <queue>
#include <set>

namespace lumen::fx6 {
namespace {

double clampd(double v, double lo, double hi) noexcept {
    return std::isfinite(v) ? std::min(hi, std::max(lo, v)) : lo;
}
double clamp01(double v) noexcept { return clampd(v, 0.0, 1.0); }
double lerp(double a, double b, double t) noexcept { return a + (b - a) * t; }
double frac(double v) noexcept { return v - std::floor(v); }
bool finite(double v) noexcept { return std::isfinite(v); }

// Deterministic hash -> [0,1). SplitMix64 finaliser.
double hash01(std::uint64_t seed, std::uint64_t i) noexcept {
    std::uint64_t z = seed * 0x9E3779B97F4A7C15ull + i * 0xBF58476D1CE4E5B9ull + 0x94D049BB133111EBull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return static_cast<double>(z >> 11) / 9007199254740992.0;
}
double smoothNoise(double t, std::uint64_t seed, std::uint64_t lane) noexcept {
    const double fl = std::floor(t);
    const auto i = static_cast<std::int64_t>(fl);
    double f = t - fl;
    f = f * f * (3.0 - 2.0 * f);
    return lerp(hash01(seed, lane * 1000003ull + static_cast<std::uint64_t>(i + 4096)),
                hash01(seed, lane * 1000003ull + static_cast<std::uint64_t>(i + 4097)), f);
}
std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}
std::string fmt(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::string quote(std::string_view s) {
    std::string r = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') { r += '\\'; r += c; }
        else if (c == '\n') r += "\\n";
        else r += c;
    }
    return r + '"';
}
// Split a line into tokens; quoted tokens keep their content (unescaped).
std::vector<std::string> tokenize(std::string_view line) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        if (i >= line.size()) break;
        std::string tok;
        if (line[i] == '"') {
            ++i;
            while (i < line.size() && line[i] != '"') {
                if (line[i] == '\\' && i + 1 < line.size()) {
                    ++i;
                    tok += (line[i] == 'n' ? '\n' : line[i]);
                } else tok += line[i];
                ++i;
            }
            if (i < line.size()) ++i; // closing quote
        } else {
            while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i])))
                tok += line[i++];
        }
        out.push_back(std::move(tok));
    }
    return out;
}
bool parseDouble(const std::string& s, double& v) {
    try { std::size_t n = 0; v = std::stod(s, &n); return n == s.size() && finite(v); }
    catch (...) { return false; }
}
bool parseInt(const std::string& s, long long& v) {
    try { std::size_t n = 0; v = std::stoll(s, &n); return n == s.size(); }
    catch (...) { return false; }
}
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::size_t b = 0;
    while (b <= s.size()) {
        const std::size_t e = s.find(sep, b);
        out.push_back(s.substr(b, e == std::string::npos ? std::string::npos : e - b));
        if (e == std::string::npos) break;
        b = e + 1;
    }
    return out;
}
double audioBand(const EvalInput& in, int band) noexcept {
    switch (band) {
        case 1: return in.bass; case 2: return in.mid; case 3: return in.high;
        case 4: return in.beatPulse; case 5: return in.onset; default: return in.energy;
    }
}

using SpecList = std::vector<ParamSpec>;
const SpecList& specsFor(NodeKind k) {
    static const std::map<NodeKind, SpecList> table = [] {
        auto P = [](const char* n, double d, double lo, double hi, const char* desc) {
            return ParamSpec{n, d, lo, hi, desc};
        };
        ParamSpec opacity = P("opacity", 1, 0, 1, "blend toward input/base");
        std::map<NodeKind, SpecList> t;
        t[NodeKind::Static] = {P("value", 0, 0, 1, "value for all attrs when no per-attr values"), opacity};
        t[NodeKind::PhaserFx] = {P("rate", 1, -4, 4, "speed multiplier"), P("size", 1, 0, 2, "swing scale"),
                                 P("phaseOffset", 0, -1, 1, "cycles"), opacity};
        t[NodeKind::BitmapFx] = {P("rate", 1, -4, 4, "scroll cycles/sec"), P("offsetX", 0, -2, 2, "uv"),
                                 P("offsetY", 0, -2, 2, "uv"), P("scale", 1, 0.1, 4, "zoom"),
                                 P("scrollX", 0, -2, 2, "uv/cycle"), P("scrollY", 0, -2, 2, "uv/cycle"),
                                 P("coordMode", 0, 0, 2, "0 selection 1 pixel-grid 2 stage"), opacity};
        t[NodeKind::Ramp] = {P("attribute", 0, 0, 2000, "attribute id"), P("low", 0, 0, 1, ""),
                             P("high", 1, 0, 1, ""), P("spread", 1, -8, 8, "cycles across rig"),
                             P("offset", 0, -2, 2, "cycles"), P("shape", 0, 0, 2, "0 saw 1 triangle 2 sine"), opacity};
        t[NodeKind::FrameNoise] = {P("attribute", 0, 0, 2000, "attribute id"), P("low", 0, 0, 1, ""),
                                   P("high", 1, 0, 1, ""), P("rate", 1, 0, 30, "Hz"),
                                   P("seed", 1, 0, 1e6, ""), opacity};
        t[NodeKind::GainOffset] = {P("gain", 1, -2, 4, ""), P("offset", 0, -1, 1, ""), opacity};
        t[NodeKind::Curve] = {P("gamma", 1, 0.1, 4, ""), P("contrast", 0, -1, 1, ""),
                              P("lift", 0, -1, 1, ""), opacity};
        t[NodeKind::Quantize] = {P("levels", 8, 2, 256, "steps incl. ends"), opacity};
        t[NodeKind::Threshold] = {P("level", 0.5, 0, 1, ""), P("low", 0, 0, 1, ""),
                                  P("high", 1, 0, 1, ""), opacity};
        t[NodeKind::Invert] = {P("amount", 1, 0, 1, ""), opacity};
        t[NodeKind::Smooth] = {P("time", 0.25, 0, 5, "one-pole time constant, sec"), opacity};
        t[NodeKind::DelayFx] = {P("delay", 0.5, 0, 10, "seconds (ring sized at cook)"), opacity};
        t[NodeKind::Freeze] = {P("freeze", 0, 0, 1, ">0.5 holds captured frame"), opacity};
        t[NodeKind::Trails] = {P("decay", 0.8, 0, 0.999, "per-frame feedback decay"),
                               P("mode", 0, 0, 1, "0 max 1 screen"), opacity};
        t[NodeKind::StrobeGate] = {P("rateHz", 4, 0, 30, ""), P("duty", 0.5, 0, 1, ""),
                                   P("beatsPerCycle", 0, 0, 16, ">0: beat-locked"),
                                   P("scope", 0, 0, 1, "0 all attrs 1 dimmer only"), opacity};
        t[NodeKind::HueSat] = {P("hueShift", 0, -360, 360, "degrees"), P("saturation", 1, 0, 3, ""),
                               P("valueScale", 1, 0, 2, ""), opacity};
        t[NodeKind::ChannelRemap] = {P("keepUnmapped", 1, 0, 1, ""), opacity};
        t[NodeKind::PanTilt] = {P("rotate", 0, -180, 180, "degrees around centre"),
                                 P("scale", 1, 0, 2, ""), P("offsetPan", 0, -1, 1, ""),
                                 P("offsetTilt", 0, -1, 1, ""), opacity};
        t[NodeKind::FixturePermute] = {P("mode", 0, 0, 4, "0 reverse 1 rotate 2 mirror-halves 3 shuffle 4 interleave"),
                                       P("amount", 1, -1000, 1000, "rotate/interleave stride"),
                                       P("seed", 1, 0, 1e6, ""), opacity};
        t[NodeKind::MaskFx] = {P("mode", 0, 0, 5, "0 odd 1 even 2 everyN 3 firstN 4 lastN 5 range"),
                               P("n", 2, 1, 1000, ""), P("offset", 0, 0, 1000, ""),
                               P("rangeBegin", 0, 0, 100000, ""), P("rangeEnd", -1, -1, 100000, ""),
                               P("outsideMode", 0, 0, 1, "0 outsideValue 1 keep input"),
                               P("outsideValue", 0, 0, 1, ""), opacity};
        t[NodeKind::BlendFx] = {P("mode", 0, 0, 7, "fx2 BlendMode"), P("mix", 0.5, 0, 1, ""), opacity};
        t[NodeKind::SwitchFx] = {P("index", 0, 0, 1, "<0.5 input A else B"), opacity};
        t[NodeKind::Output] = {P("gain", 1, 0, 2, "master gain, clamped 0..1")};
        t[NodeKind::Constant] = {P("value", 0, -2, 2, "")};
        t[NodeKind::Macro] = {P("index", 0, 0, 15, ""), P("value", 0.5, 0, 1, "default"),
                              P("scale", 1, -2, 2, ""), P("offset", 0, -1, 1, "")};
        t[NodeKind::Lfo] = {P("rateHz", 0.5, 0, 30, ""), P("beatsPerCycle", 0, 0, 64, ">0: beat-locked"),
                            P("wave", 0, 0, 6, "fx2 WaveKind"), P("width", 0.5, 0, 1, "pulse duty"),
                            P("phaseOffset", 0, -1, 1, ""), P("depth", 1, -2, 2, ""),
                            P("offset", 0, -1, 1, ""), P("bipolar", 0, 0, 1, "output -depth..depth")};
        t[NodeKind::Envelope] = {P("attack", 0.01, 0, 10, "sec"), P("decay", 0.2, 0, 10, "sec"),
                                 P("sustain", 0.5, 0, 1, ""), P("release", 0.3, 0, 10, "sec"),
                                 P("period", 0, 0, 60, ">0: auto-retrigger sec"),
                                 P("gateTime", 0.25, 0, 60, "auto gate length")};
        t[NodeKind::Follower] = {P("attack", 0.01, 0, 5, "sec"), P("release", 0.25, 0, 5, "sec"),
                                 P("gain", 1, -2, 4, ""), P("offset", 0, -1, 1, ""),
                                 P("band", 0, 0, 5, "audio band when unconnected")};
        t[NodeKind::Beat] = {P("division", 1, 0.125, 16, "beats per cycle"),
                             P("mode", 0, 0, 3, "0 pulse 1 ramp 2 gate 3 bar ramp"),
                             P("duty", 0.5, 0, 1, ""), P("swing", 0, 0, 0.75, ""),
                             P("depth", 1, -2, 2, ""), P("offset", 0, -1, 1, "")};
        t[NodeKind::AudioBand] = {P("band", 0, 0, 5, "0 energy 1 bass 2 mid 3 high 4 pulse 5 onset"),
                                  P("gain", 1, -2, 4, ""), P("offset", 0, -1, 1, ""),
                                  P("smooth", 0, 0, 2, "one-pole sec")};
        t[NodeKind::StepSeq] = {P("rateHz", 2, 0, 30, "steps/sec"), P("beatsPerStep", 0, 0, 16, ">0: beat-locked"),
                                P("gate", 1, 0, 1, "fraction of step audible"), P("glide", 0, 0, 2, "sec"),
                                P("direction", 0, 0, 3, "0 fwd 1 rev 2 pingpong 3 random"),
                                P("seed", 1, 0, 1e6, ""), P("depth", 1, -2, 2, ""),
                                P("offset", 0, -1, 1, ""), P("swing", 0, 0, 0.75, "")};
        t[NodeKind::ScalarNoise] = {P("rate", 1, 0, 30, "Hz"), P("seed", 1, 0, 1e6, ""),
                                    P("depth", 1, -2, 2, ""), P("offset", 0, -1, 1, ""),
                                    P("bipolar", 0, 0, 1, "")};
        t[NodeKind::Math] = {P("op", 0, 0, 15, "0 add 1 sub 2 mul 3 div 4 min 5 max 6 map 7 clamp 8 pow 9 quantize 10 invert 11 abs 12 gate 13 sampleHold 14 smooth 15 average"),
                             P("aScale", 1, -4, 4, ""), P("bScale", 1, -4, 4, ""),
                             P("inMin", 0, -2, 2, ""), P("inMax", 1, -2, 2, ""),
                             P("outMin", 0, -2, 2, ""), P("outMax", 1, -2, 2, ""),
                             P("clampMin", -2, -4, 4, ""), P("clampMax", 2, -4, 4, ""),
                             P("exponent", 1, 0.1, 4, ""), P("levels", 8, 2, 256, ""),
                             P("threshold", 0.5, -2, 2, ""), P("smoothSec", 0.1, 0, 5, "")};
        return t;
    }();
    static const SpecList empty;
    const auto it = table.find(k);
    return it == table.end() ? empty : it->second;
}

} // namespace

std::string_view nodeKindName(NodeKind k) noexcept {
    switch (k) {
        case NodeKind::Static: return "Static"; case NodeKind::PhaserFx: return "PhaserFx";
        case NodeKind::BitmapFx: return "BitmapFx"; case NodeKind::Ramp: return "Ramp";
        case NodeKind::FrameNoise: return "FrameNoise"; case NodeKind::GainOffset: return "GainOffset";
        case NodeKind::Curve: return "Curve"; case NodeKind::Quantize: return "Quantize";
        case NodeKind::Threshold: return "Threshold"; case NodeKind::Invert: return "Invert";
        case NodeKind::Smooth: return "Smooth"; case NodeKind::DelayFx: return "DelayFx";
        case NodeKind::Freeze: return "Freeze"; case NodeKind::Trails: return "Trails";
        case NodeKind::StrobeGate: return "StrobeGate"; case NodeKind::HueSat: return "HueSat";
        case NodeKind::ChannelRemap: return "ChannelRemap"; case NodeKind::PanTilt: return "PanTilt";
        case NodeKind::FixturePermute: return "FixturePermute"; case NodeKind::MaskFx: return "MaskFx";
        case NodeKind::BlendFx: return "BlendFx"; case NodeKind::SwitchFx: return "SwitchFx";
        case NodeKind::Output: return "Output"; case NodeKind::Constant: return "Constant";
        case NodeKind::Macro: return "Macro"; case NodeKind::Lfo: return "Lfo";
        case NodeKind::Envelope: return "Envelope"; case NodeKind::Follower: return "Follower";
        case NodeKind::Beat: return "Beat"; case NodeKind::AudioBand: return "AudioBand";
        case NodeKind::StepSeq: return "StepSeq"; case NodeKind::ScalarNoise: return "ScalarNoise";
        case NodeKind::Math: return "Math";
    }
    return "Static";
}
bool nodeKindFromName(std::string_view name, NodeKind& out) noexcept {
    for (int i = 0; i <= static_cast<int>(NodeKind::Math); ++i) {
        const auto k = static_cast<NodeKind>(i);
        if (nodeKindName(k) == name) { out = k; return true; }
    }
    return false;
}
bool isScalarKind(NodeKind k) noexcept { return k >= NodeKind::Constant; }
int frameInputCount(NodeKind k) noexcept {
    if (isScalarKind(k)) return 0;
    if (k == NodeKind::BlendFx || k == NodeKind::SwitchFx) return 2;
    return 1; // sources: optional overlay base; processors/output: required-ish
}
int scalarInputCount(NodeKind k) noexcept {
    if (k == NodeKind::Math) return 2;
    if (k == NodeKind::Envelope || k == NodeKind::Follower) return 1;
    return 0;
}
std::span<const ParamSpec> paramSpecs(NodeKind k) noexcept {
    const SpecList& s = specsFor(k);
    return {s.data(), s.size()};
}
const ParamSpec* findParamSpec(NodeKind k, std::string_view name) noexcept {
    for (const ParamSpec& s : specsFor(k)) if (s.name == name) return &s;
    return nullptr;
}

double Node::param(std::string_view name, double fallback) const noexcept {
    const auto it = params.find(std::string(name));
    if (it != params.end()) return it->second;
    if (const ParamSpec* s = findParamSpec(kind, name)) return s->def;
    return fallback;
}
void Node::setParam(std::string name, double v) { params[std::move(name)] = v; }
void Node::applyDefaults() {
    for (const ParamSpec& s : specsFor(kind)) params.try_emplace(s.name, s.def);
}
bool Node::operator==(const Node& o) const {
    return kind == o.kind && name == o.name && enabled == o.enabled && bypass == o.bypass &&
           params == o.params && strings == o.strings && list == o.list && values == o.values &&
           remap == o.remap && hasPhaser == o.hasPhaser &&
           (!hasPhaser || fx2::toText(phaser) == fx2::toText(o.phaser)) &&
           bitmap.width() == o.bitmap.width() && bitmap.height() == o.bitmap.height() &&
           bitmap.toHex() == o.bitmap.toHex();
}
Node makeNode(NodeKind kind, std::string name) {
    Node n;
    n.kind = kind;
    n.name = name.empty() ? std::string(nodeKindName(kind)) : std::move(name);
    n.applyDefaults();
    switch (kind) {
        case NodeKind::Static: n.values[attr::Dimmer] = 1.0; break;
        case NodeKind::StepSeq: n.list = {1, 0, 0.5, 0, 0.75, 0, 0.5, 0.25}; break;
        case NodeKind::ChannelRemap:
            n.remap = {{attr::Red, attr::Green}, {attr::Green, attr::Blue}, {attr::Blue, attr::Red}};
            break;
        case NodeKind::BitmapFx:
            n.bitmap = fx3::Bitmap::gradient(16, 16, {0, 0, 0, 1}, {1, 1, 1, 1}, 0);
            break;
        default: break;
    }
    return n;
}
double applyModCurve(ModCurve c, double v) noexcept {
    switch (c) {
        case ModCurve::Square: return v < 0 ? -v * v : v * v;
        case ModCurve::Sqrt: return v < 0 ? -std::sqrt(-v) : std::sqrt(v);
        case ModCurve::SCurve: { const double t = clamp01(v); return t * t * (3 - 2 * t); }
        case ModCurve::Invert: return 1.0 - v;
        default: return v;
    }
}

// ------------------------------------------------------------------- graph
int Graph::addNode(Node node) {
    node.id = nextId_++;
    node.applyDefaults();
    nodes_.push_back(std::move(node));
    return nodes_.back().id;
}
bool Graph::removeNode(int id) {
    const auto it = std::find_if(nodes_.begin(), nodes_.end(),
                                 [&](const Node& n) { return n.id == id; });
    if (it == nodes_.end()) return false;
    nodes_.erase(it);
    std::erase_if(conns_, [&](const Connection& c) { return c.fromNode == id || c.toNode == id; });
    std::erase_if(routes_, [&](const ModRoute& r) { return r.sourceNode == id || r.targetNode == id; });
    return true;
}
int Graph::duplicateNode(int id) {
    const Node* n = find(id);
    if (!n) return -1;
    Node copy = *n;
    copy.name += " copy";
    return addNode(std::move(copy));
}
const Node* Graph::find(int id) const noexcept {
    for (const Node& n : nodes_) if (n.id == id) return &n;
    return nullptr;
}
Node* Graph::find(int id) noexcept {
    for (Node& n : nodes_) if (n.id == id) return &n;
    return nullptr;
}
const Node* Graph::findByName(std::string_view name) const noexcept {
    for (const Node& n : nodes_) if (n.name == name) return &n;
    return nullptr;
}
const Connection* Graph::inputOf(int toNode, int toPort) const noexcept {
    for (const Connection& c : conns_)
        if (c.toNode == toNode && c.toPort == toPort) return &c;
    return nullptr;
}
namespace {
// Edges for ordering/cycle purposes: connections + modulation routes.
std::vector<std::pair<int, int>> edgesOf(const Graph& g) {
    std::vector<std::pair<int, int>> e;
    for (const Connection& c : g.connections()) e.emplace_back(c.fromNode, c.toNode);
    for (const ModRoute& r : g.routes()) e.emplace_back(r.sourceNode, r.targetNode);
    return e;
}
bool reaches(const std::vector<std::pair<int, int>>& edges, int from, int to) {
    std::set<int> seen{from};
    std::queue<int> q;
    q.push(from);
    while (!q.empty()) {
        const int cur = q.front(); q.pop();
        if (cur == to) return true;
        for (const auto& [a, b] : edges)
            if (a == cur && seen.insert(b).second) q.push(b);
    }
    return false;
}
} // namespace
bool Graph::wouldCycle(int fromNode, int toNode) const {
    if (fromNode == toNode) return true;
    return reaches(edgesOf(*this), toNode, fromNode);
}
bool Graph::connect(int fromNode, int toNode, int toPort, bool replace, std::string* error) {
    auto fail = [&](const char* msg) { if (error) *error = msg; return false; };
    const Node* from = find(fromNode);
    const Node* to = find(toNode);
    if (!from || !to) return fail("unknown node");
    if (from->kind == NodeKind::Output) return fail("Output has no output port");
    const bool scalarPort = scalarInputCount(to->kind) > 0;
    if (scalarPort) {
        if (toPort < 0 || toPort >= scalarInputCount(to->kind)) return fail("bad scalar port");
        if (!isScalarKind(from->kind)) return fail("scalar port needs a scalar source");
    } else {
        if (toPort < 0 || toPort >= frameInputCount(to->kind)) return fail("bad frame port");
        if (isScalarKind(from->kind)) return fail("frame port needs a frame source (use a route)");
    }
    if (wouldCycle(fromNode, toNode)) return fail("connection would create a cycle");
    if (inputOf(toNode, toPort)) {
        if (!replace) return fail("input port occupied");
        disconnect(toNode, toPort);
    }
    conns_.push_back({fromNode, toNode, toPort});
    return true;
}
bool Graph::disconnect(int toNode, int toPort) {
    const auto before = conns_.size();
    std::erase_if(conns_, [&](const Connection& c) {
        return c.toNode == toNode && c.toPort == toPort;
    });
    return conns_.size() != before;
}
std::vector<int> Graph::topoOrder() const {
    const auto edges = edgesOf(*this);
    std::map<int, int> indeg;
    for (const Node& n : nodes_) indeg[n.id] = 0;
    for (const auto& [a, b] : edges) if (indeg.count(a) && indeg.count(b)) ++indeg[b];
    std::queue<int> q;
    for (const Node& n : nodes_) if (indeg[n.id] == 0) q.push(n.id);
    std::vector<int> order;
    while (!q.empty()) {
        const int cur = q.front(); q.pop();
        order.push_back(cur);
        for (const auto& [a, b] : edges)
            if (a == cur && indeg.count(b) && --indeg[b] == 0) q.push(b);
    }
    if (order.size() != nodes_.size()) return {};
    return order;
}
std::vector<int> Graph::deadNodes() const {
    std::set<int> live;
    const Node* out = nullptr;
    for (const Node& n : nodes_) if (n.kind == NodeKind::Output) { out = &n; break; }
    if (out) {
        std::queue<int> q;
        live.insert(out->id); q.push(out->id);
        while (!q.empty()) {
            const int cur = q.front(); q.pop();
            for (const Connection& c : conns_)
                if (c.toNode == cur && live.insert(c.fromNode).second) q.push(c.fromNode);
            for (const ModRoute& r : routes_)
                if (r.targetNode == cur && live.insert(r.sourceNode).second) q.push(r.sourceNode);
        }
    }
    std::vector<int> dead;
    for (const Node& n : nodes_) if (!live.count(n.id)) dead.push_back(n.id);
    return dead;
}
bool Graph::addRoute(ModRoute route, std::string* error) {
    auto fail = [&](const char* msg) { if (error) *error = msg; return false; };
    const Node* src = find(route.sourceNode);
    const Node* tgt = find(route.targetNode);
    if (!src || !tgt) return fail("unknown node");
    if (!isScalarKind(src->kind)) return fail("route source must be a scalar node");
    if (!findParamSpec(tgt->kind, route.param)) return fail("unknown target parameter");
    if (wouldCycle(route.sourceNode, route.targetNode)) return fail("route would create a cycle");
    routes_.push_back(std::move(route));
    return true;
}
bool Graph::removeRoute(std::size_t index) {
    if (index >= routes_.size()) return false;
    routes_.erase(routes_.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}
std::size_t Graph::removeRoutesTo(int targetNode, std::string_view param) {
    const auto before = routes_.size();
    std::erase_if(routes_, [&](const ModRoute& r) {
        return r.targetNode == targetNode && (param.empty() || r.param == param);
    });
    return before - routes_.size();
}
std::size_t Graph::setParamForKind(NodeKind kind, std::string_view param, double v) {
    std::size_t n = 0;
    for (Node& node : nodes_)
        if (node.kind == kind && findParamSpec(kind, param)) {
            node.setParam(std::string(param), v);
            ++n;
        }
    return n;
}
std::vector<const Node*> Graph::search(std::string_view query) const {
    std::vector<const Node*> out;
    for (const Node& n : nodes_)
        if (containsCi(n.name, query) || containsCi(nodeKindName(n.kind), query))
            out.push_back(&n);
    return out;
}
std::vector<Issue> Graph::validate() const {
    std::vector<Issue> issues;
    int outputs = 0;
    for (const Node& n : nodes_) {
        if (n.kind == NodeKind::Output) ++outputs;
        for (const auto& [name, v] : n.params) {
            const ParamSpec* s = findParamSpec(n.kind, name);
            if (!s) issues.push_back({false, n.name + ": unknown parameter '" + name + "'"});
            else if (!finite(v)) issues.push_back({true, n.name + ": parameter '" + name + "' not finite"});
            else if (v < s->min || v > s->max)
                issues.push_back({false, n.name + ": parameter '" + name + "' out of range"});
        }
        if (n.kind == NodeKind::PhaserFx && !n.hasPhaser &&
            n.strings.find("preset") == n.strings.end())
            issues.push_back({true, n.name + ": no embedded phaser and no preset reference"});
        if (n.kind == NodeKind::BitmapFx && !n.bitmap.valid())
            issues.push_back({true, n.name + ": empty bitmap"});
        if (n.kind == NodeKind::StepSeq && n.list.empty())
            issues.push_back({true, n.name + ": empty step list"});
        if (n.kind == NodeKind::ChannelRemap && n.remap.empty())
            issues.push_back({false, n.name + ": empty remap (pass-through)"});
    }
    if (outputs == 0) issues.push_back({true, "graph has no Output node"});
    if (outputs > 1) issues.push_back({false, "multiple Output nodes: first one wins"});
    if (!nodes_.empty() && topoOrder().empty())
        issues.push_back({true, "graph contains a cycle"});
    for (const int id : deadNodes())
        if (const Node* n = find(id))
            issues.push_back({false, n->name + ": not connected to Output (dead)"});
    for (const ModRoute& r : routes_) {
        const Node* src = find(r.sourceNode);
        const Node* tgt = find(r.targetNode);
        if (!src || !tgt) issues.push_back({true, "route references a missing node"});
        else if (!isScalarKind(src->kind)) issues.push_back({true, "route source is not scalar"});
        else if (!findParamSpec(tgt->kind, r.param))
            issues.push_back({true, "route targets unknown parameter '" + r.param + "'"});
    }
    return issues;
}
bool Graph::operator==(const Graph& o) const {
    return name == o.name && category == o.category && tags == o.tags &&
           nodes_ == o.nodes_ && conns_ == o.conns_ && routes_ == o.routes_;
}

void GraphHistory::push(Graph state) {
    undo_.push_back(std::move(state));
    if (undo_.size() > capacity) undo_.erase(undo_.begin());
    redo_.clear();
}
bool GraphHistory::undo(Graph& current) {
    if (undo_.empty()) return false;
    redo_.push_back(current);
    current = std::move(undo_.back());
    undo_.pop_back();
    return true;
}
bool GraphHistory::redo(Graph& current) {
    if (redo_.empty()) return false;
    undo_.push_back(current);
    current = std::move(redo_.back());
    redo_.pop_back();
    return true;
}

// ------------------------------------------------------------- serialisation
std::string graphToText(const Graph& g) {
    std::string s = "FX6GRAPH 1\n";
    s += "name " + quote(g.name) + "\ncategory " + quote(g.category) + "\ntags";
    for (const std::string& t : g.tags) s += " " + quote(t);
    s += "\n";
    for (const Node& n : g.nodes()) {
        s += "node " + std::to_string(n.id) + " " + std::string(nodeKindName(n.kind)) + " " +
             quote(n.name) + " " + (n.enabled ? "1" : "0") + " " + (n.bypass ? "1" : "0") +
             " " + fmt(n.x) + " " + fmt(n.y) + "\n";
        for (const auto& [k, v] : n.params)
            s += "param " + std::to_string(n.id) + " " + k + " " + fmt(v) + "\n";
        for (const auto& [k, v] : n.strings)
            s += "string " + std::to_string(n.id) + " " + k + " " + quote(v) + "\n";
        if (!n.list.empty()) {
            s += "list " + std::to_string(n.id);
            for (double v : n.list) s += " " + fmt(v);
            s += "\n";
        }
        if (!n.values.empty()) {
            s += "values " + std::to_string(n.id);
            for (const auto& [a, v] : n.values)
                s += " " + std::to_string(a) + ":" + fmt(v);
            s += "\n";
        }
        if (!n.remap.empty()) {
            s += "remap " + std::to_string(n.id);
            for (const auto& [a, b] : n.remap)
                s += " " + std::to_string(a) + ">" + std::to_string(b);
            s += "\n";
        }
        if (n.hasPhaser) s += "phaser " + std::to_string(n.id) + " " + quote(fx2::toText(n.phaser)) + "\n";
        if (n.bitmap.valid())
            s += "bitmap " + std::to_string(n.id) + " " + std::to_string(n.bitmap.width()) +
                 " " + std::to_string(n.bitmap.height()) + " " + n.bitmap.toHex() + "\n";
    }
    for (const Connection& c : g.connections())
        s += "conn " + std::to_string(c.fromNode) + " " + std::to_string(c.toNode) + " " +
             std::to_string(c.toPort) + "\n";
    for (const ModRoute& r : g.routes())
        s += "route " + std::to_string(r.sourceNode) + " " + std::to_string(r.targetNode) +
             " " + r.param + " " + fmt(r.amount) + " " + std::to_string(static_cast<int>(r.curve)) +
             " " + std::to_string(static_cast<int>(r.mode)) + " " + fmt(r.clampMin) + " " +
             fmt(r.clampMax) + " " + fmt(r.smoothingSec) + " " + (r.enabled ? "1" : "0") + "\n";
    s += "end\n";
    return s;
}
bool graphFromText(std::string_view text, Graph& out, std::string* error) {
    auto fail = [&](const std::string& msg) { if (error) *error = msg; return false; };
    Graph g;
    bool header = false, ended = false;
    int maxId = 0;
    for (const std::string& line : split(std::string(text), '\n')) {
        const auto tok = tokenize(line);
        if (tok.empty()) continue;
        if (!header) {
            if (tok.size() != 2 || tok[0] != "FX6GRAPH" || tok[1] != "1")
                return fail("missing FX6GRAPH 1 header");
            header = true;
            continue;
        }
        const std::string& kw = tok[0];
        if (kw == "end") { ended = true; break; }
        if (kw == "name" && tok.size() == 2) g.name = tok[1];
        else if (kw == "category" && tok.size() == 2) g.category = tok[1];
        else if (kw == "tags") g.tags.assign(tok.begin() + 1, tok.end());
        else if (kw == "node" && tok.size() == 8) {
            long long id; NodeKind kind; double x, y;
            if (!parseInt(tok[1], id) || id <= 0 || !nodeKindFromName(tok[2], kind) ||
                !parseDouble(tok[6], x) || !parseDouble(tok[7], y))
                return fail("bad node line: " + line);
            if (g.find(static_cast<int>(id))) return fail("duplicate node id");
            Node n = makeNode(kind, tok[3]);
            n.id = static_cast<int>(id);
            n.enabled = tok[4] == "1";
            n.bypass = tok[5] == "1";
            n.x = x; n.y = y;
            n.params.clear(); n.list.clear(); n.values.clear(); n.remap.clear();
            n.bitmap = fx3::Bitmap{};
            maxId = std::max(maxId, n.id);
            g.nodes_.push_back(std::move(n));
        } else if (kw == "param" && tok.size() == 4) {
            long long id; double v;
            if (!parseInt(tok[1], id) || !parseDouble(tok[3], v)) return fail("bad param line");
            Node* n = g.find(static_cast<int>(id));
            if (!n) return fail("param for unknown node");
            n->params[tok[2]] = v;
        } else if (kw == "string" && tok.size() == 4) {
            long long id;
            if (!parseInt(tok[1], id)) return fail("bad string line");
            Node* n = g.find(static_cast<int>(id));
            if (!n) return fail("string for unknown node");
            n->strings[tok[2]] = tok[3];
        } else if (kw == "list" && tok.size() >= 2) {
            long long id;
            if (!parseInt(tok[1], id)) return fail("bad list line");
            Node* n = g.find(static_cast<int>(id));
            if (!n) return fail("list for unknown node");
            for (std::size_t i = 2; i < tok.size(); ++i) {
                double v;
                if (!parseDouble(tok[i], v)) return fail("bad list value");
                n->list.push_back(v);
            }
        } else if (kw == "values" && tok.size() >= 2) {
            long long id;
            if (!parseInt(tok[1], id)) return fail("bad values line");
            Node* n = g.find(static_cast<int>(id));
            if (!n) return fail("values for unknown node");
            for (std::size_t i = 2; i < tok.size(); ++i) {
                const auto parts = split(tok[i], ':');
                long long a; double v;
                if (parts.size() != 2 || !parseInt(parts[0], a) || a < 0 || a > 65535 ||
                    !parseDouble(parts[1], v))
                    return fail("bad values entry");
                n->values[static_cast<AttributeId>(a)] = v;
            }
        } else if (kw == "remap" && tok.size() >= 2) {
            long long id;
            if (!parseInt(tok[1], id)) return fail("bad remap line");
            Node* n = g.find(static_cast<int>(id));
            if (!n) return fail("remap for unknown node");
            for (std::size_t i = 2; i < tok.size(); ++i) {
                const auto parts = split(tok[i], '>');
                long long a, b;
                if (parts.size() != 2 || !parseInt(parts[0], a) || !parseInt(parts[1], b) ||
                    a < 0 || a > 65535 || b < 0 || b > 65535)
                    return fail("bad remap entry");
                n->remap.emplace_back(static_cast<AttributeId>(a), static_cast<AttributeId>(b));
            }
        } else if (kw == "phaser" && tok.size() == 3) {
            long long id;
            if (!parseInt(tok[1], id)) return fail("bad phaser line");
            Node* n = g.find(static_cast<int>(id));
            if (!n) return fail("phaser for unknown node");
            std::string err;
            if (!fx2::fromText(tok[2], n->phaser, &err)) return fail("bad embedded phaser: " + err);
            n->hasPhaser = true;
        } else if (kw == "bitmap" && tok.size() == 5) {
            long long id, w, h;
            if (!parseInt(tok[1], id) || !parseInt(tok[2], w) || !parseInt(tok[3], h) ||
                w < 1 || h < 1 || w > 1024 || h > 1024)
                return fail("bad bitmap line");
            Node* n = g.find(static_cast<int>(id));
            if (!n) return fail("bitmap for unknown node");
            if (!n->bitmap.fromHex(static_cast<int>(w), static_cast<int>(h), tok[4]))
                return fail("bad bitmap hex");
        } else if (kw == "conn" && tok.size() == 4) {
            long long a, b, p;
            if (!parseInt(tok[1], a) || !parseInt(tok[2], b) || !parseInt(tok[3], p))
                return fail("bad conn line");
            std::string err;
            if (!g.connect(static_cast<int>(a), static_cast<int>(b), static_cast<int>(p),
                           false, &err))
                return fail("bad connection: " + err);
        } else if (kw == "route" && tok.size() == 11) {
            long long src, tgt, curve, mode;
            ModRoute r;
            if (!parseInt(tok[1], src) || !parseInt(tok[2], tgt) ||
                !parseDouble(tok[4], r.amount) || !parseInt(tok[5], curve) ||
                !parseInt(tok[6], mode) || !parseDouble(tok[7], r.clampMin) ||
                !parseDouble(tok[8], r.clampMax) || !parseDouble(tok[9], r.smoothingSec) ||
                curve < 0 || curve > 4 || mode < 0 || mode > 2)
                return fail("bad route line");
            r.sourceNode = static_cast<int>(src);
            r.targetNode = static_cast<int>(tgt);
            r.param = tok[3];
            r.curve = static_cast<ModCurve>(curve);
            r.mode = static_cast<ModMode>(mode);
            r.enabled = tok[10] == "1";
            std::string err;
            if (!g.addRoute(r, &err)) return fail("bad route: " + err);
        } else return fail("unknown line: " + line);
    }
    if (!header) return fail("empty graph text");
    if (!ended) return fail("missing end line");
    for (Node& n : g.nodes_) n.applyDefaults();
    g.nextId_ = maxId + 1;
    out = std::move(g);
    return true;
}

GraphDiff diffGraphs(const Graph& a, const Graph& b) {
    GraphDiff d;
    for (const Node& n : b.nodes()) {
        const Node* old = a.find(n.id);
        if (!old) d.addedNodes.push_back(n.id);
        else if (!(*old == n)) d.changedNodes.push_back(n.id);
    }
    for (const Node& n : a.nodes()) if (!b.find(n.id)) d.removedNodes.push_back(n.id);
    for (const Connection& c : b.connections())
        if (std::find(a.connections().begin(), a.connections().end(), c) == a.connections().end())
            ++d.connectionsAdded;
    for (const Connection& c : a.connections())
        if (std::find(b.connections().begin(), b.connections().end(), c) == b.connections().end())
            ++d.connectionsRemoved;
    for (const ModRoute& r : b.routes())
        if (std::find(a.routes().begin(), a.routes().end(), r) == a.routes().end()) ++d.routesAdded;
    for (const ModRoute& r : a.routes())
        if (std::find(b.routes().begin(), b.routes().end(), r) == b.routes().end()) ++d.routesRemoved;
    return d;
}
Graph morphGraphs(const Graph& a, const Graph& b, double t) {
    Graph g = a;
    t = clamp01(t);
    for (Node& n : g.nodes_) {
        const Node* o = b.find(n.id);
        if (!o || o->kind != n.kind) continue;
        for (auto& [name, v] : n.params) v = lerp(v, o->param(name, v), t);
        if (n.list.size() == o->list.size())
            for (std::size_t i = 0; i < n.list.size(); ++i) n.list[i] = lerp(n.list[i], o->list[i], t);
        for (auto& [attrId, v] : n.values) {
            const auto it = o->values.find(attrId);
            if (it != o->values.end()) v = lerp(v, it->second, t);
        }
    }
    return g;
}

// --------------------------------------------------------------- automation
void AutomationLane::addKey(Keyframe k) {
    for (Keyframe& e : keys)
        if (std::abs(e.time - k.time) < 1e-9) { e = k; return; }
    keys.push_back(k);
    std::sort(keys.begin(), keys.end(),
              [](const Keyframe& a, const Keyframe& b) { return a.time < b.time; });
}
bool AutomationLane::removeKey(std::size_t i) {
    if (i >= keys.size()) return false;
    keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(i));
    return true;
}
double AutomationLane::valueAt(double time) const noexcept {
    if (keys.empty()) return 0.0;
    double t = time;
    if (loopLength > 0) t = frac(t / loopLength) * loopLength;
    if (t <= keys.front().time) return keys.front().value;
    if (t >= keys.back().time) return keys.back().value;
    for (std::size_t i = 0; i + 1 < keys.size(); ++i) {
        const Keyframe& a = keys[i];
        const Keyframe& b = keys[i + 1];
        if (t >= a.time && t <= b.time) {
            if (a.interp == KeyInterp::Hold || b.time <= a.time) return a.value;
            double f = (t - a.time) / (b.time - a.time);
            if (a.interp == KeyInterp::Smooth) f = f * f * (3 - 2 * f);
            return lerp(a.value, b.value, f);
        }
    }
    return keys.back().value;
}
void AutomationLane::quantizeTimes(double grid) {
    if (grid <= 0) return;
    for (Keyframe& k : keys) k.time = std::round(k.time / grid) * grid;
    std::sort(keys.begin(), keys.end(),
              [](const Keyframe& a, const Keyframe& b) { return a.time < b.time; });
    // Collapse keys that landed on the same grid point (last wins).
    std::vector<Keyframe> dedup;
    for (const Keyframe& k : keys) {
        if (!dedup.empty() && std::abs(dedup.back().time - k.time) < 1e-9) dedup.back() = k;
        else dedup.push_back(k);
    }
    keys = std::move(dedup);
}
void AutomationLane::scaleTimes(double factor) {
    for (Keyframe& k : keys) k.time *= factor;
    if (loopLength > 0) loopLength *= std::abs(factor);
    std::sort(keys.begin(), keys.end(),
              [](const Keyframe& a, const Keyframe& b) { return a.time < b.time; });
}
void AutomationLane::offsetTimes(double dt) {
    for (Keyframe& k : keys) k.time += dt;
}
void AutomationLane::reverse() {
    if (keys.size() < 2) return;
    const double lo = keys.front().time, hi = keys.back().time;
    for (Keyframe& k : keys) k.time = lo + hi - k.time;
    std::sort(keys.begin(), keys.end(),
              [](const Keyframe& a, const Keyframe& b) { return a.time < b.time; });
}
std::vector<double> AutomationLane::bake(double from, double to, int samples) const {
    std::vector<double> out;
    if (samples < 1) return out;
    out.resize(static_cast<std::size_t>(samples));
    for (int i = 0; i < samples; ++i) {
        const double t = samples == 1 ? from : lerp(from, to, double(i) / (samples - 1));
        out[static_cast<std::size_t>(i)] = valueAt(t);
    }
    return out;
}
std::vector<Issue> AutomationSet::validate(const Graph& g) const {
    std::vector<Issue> issues;
    for (const AutomationLane& lane : lanes) {
        const Node* n = g.find(lane.targetNode);
        if (!n) issues.push_back({true, "automation lane targets missing node"});
        else if (!findParamSpec(n->kind, lane.param))
            issues.push_back({true, "automation lane targets unknown parameter '" + lane.param + "'"});
        if (lane.keys.empty()) issues.push_back({false, "automation lane has no keys"});
    }
    return issues;
}
void LaneRecorder::sample(double time, double value) {
    if (!pts_.empty() && time < pts_.back().first) return; // keep monotonic
    pts_.emplace_back(time, value);
}
namespace {
void rdp(const std::vector<std::pair<double, double>>& pts, std::size_t a, std::size_t b,
         double eps, std::vector<char>& keep) {
    if (b <= a + 1) return;
    const auto [ax, ay] = pts[a];
    const auto [bx, by] = pts[b];
    double worst = -1;
    std::size_t worstI = a;
    for (std::size_t i = a + 1; i < b; ++i) {
        const double t = bx > ax ? (pts[i].first - ax) / (bx - ax) : 0.0;
        const double err = std::abs(pts[i].second - lerp(ay, by, t));
        if (err > worst) { worst = err; worstI = i; }
    }
    if (worst > eps) {
        keep[worstI] = 1;
        rdp(pts, a, worstI, eps, keep);
        rdp(pts, worstI, b, eps, keep);
    }
}
} // namespace
AutomationLane LaneRecorder::finish(int targetNode, std::string param, double epsilon) const {
    AutomationLane lane;
    lane.targetNode = targetNode;
    lane.param = std::move(param);
    if (pts_.empty()) return lane;
    std::vector<char> keep(pts_.size(), 0);
    keep.front() = keep.back() = 1;
    rdp(pts_, 0, pts_.size() - 1, std::max(0.0, epsilon), keep);
    for (std::size_t i = 0; i < pts_.size(); ++i)
        if (keep[i]) lane.addKey({pts_[i].first, pts_[i].second, KeyInterp::Linear});
    return lane;
}

double nextLaunchBeat(double beatPos, double divisionBeats, double swing) noexcept {
    if (divisionBeats <= 0) return beatPos;
    const double idx = std::floor(beatPos / divisionBeats + 1e-9);
    double next = (idx + 1.0) * divisionBeats;
    // Swing delays odd subdivisions.
    const long long nextIdx = static_cast<long long>(idx) + 1;
    if (nextIdx % 2 != 0) next += clampd(swing, 0, 0.75) * divisionBeats;
    if (next <= beatPos) next += divisionBeats;
    return next;
}
void Crossfade::begin(double atBeat, double durationBeats_) noexcept {
    startBeat = atBeat;
    durationBeats = std::max(0.0, durationBeats_);
    active = true;
}
double Crossfade::valueAt(double beatPos) const noexcept {
    if (!active) return 0.0;
    if (durationBeats <= 0) return beatPos >= startBeat ? 1.0 : 0.0;
    const double t = clamp01((beatPos - startBeat) / durationBeats);
    return t * t * (3 - 2 * t);
}
bool Crossfade::done(double beatPos) const noexcept {
    return active && beatPos >= startBeat + durationBeats;
}

// ------------------------------------------------------------- cook/evaluate
namespace {
int paramIndex(NodeKind k, std::string_view name) noexcept {
    const auto specs = paramSpecs(k);
    for (std::size_t i = 0; i < specs.size(); ++i)
        if (specs[i].name == name) return static_cast<int>(i);
    return -1;
}
std::vector<int> parseCols(const Node& n, const std::vector<AttributeId>& attrs) {
    std::vector<int> cols;
    const auto it = n.strings.find("attrs");
    if (it == n.strings.end() || it->second.empty()) return cols; // empty = all
    for (const std::string& part : split(it->second, ',')) {
        long long a;
        if (!parseInt(part, a)) continue;
        for (std::size_t c = 0; c < attrs.size(); ++c)
            if (attrs[c] == a) cols.push_back(static_cast<int>(c));
    }
    if (cols.empty()) cols.push_back(-1); // filter matched nothing
    return cols;
}
} // namespace

CookResult6 cook(const Graph& g, const CookContext6& ctx) {
    CookResult6 result;
    CookedGraph& cg = result.cooked;
    cg.fixtureIds_ = ctx.fixtureIds;
    cg.attrs_ = ctx.attributes;
    cg.frameRate_ = clampd(ctx.frameRate, 1.0, 240.0);
    if (cg.fixtureIds_.empty() || cg.attrs_.empty()) {
        result.issues.push_back({true, "cook needs fixtures and attributes"});
        return result;
    }
    const std::vector<int> order = g.topoOrder();
    if (order.empty() && !g.empty()) {
        result.issues.push_back({true, "graph contains a cycle"});
        return result;
    }
    const std::size_t nFix = cg.fixtureIds_.size();
    const std::size_t nAttr = cg.attrs_.size();
    const std::size_t frameSize = nFix * nAttr;
    std::map<int, int> indexOf;
    for (int id : order) {
        const Node* node = g.find(id);
        if (!node) continue;
        CookedGraph::CookedNode cn;
        cn.node = *node;
        cn.node.applyDefaults();
        const auto specs = paramSpecs(cn.node.kind);
        cn.eff.resize(specs.size());
        for (std::size_t i = 0; i < specs.size(); ++i)
            cn.eff[i] = clampd(cn.node.param(specs[i].name), specs[i].min, specs[i].max);
        cn.frameIn = {-1, -1};
        cn.scalarIn = {-1, -1};
        cn.cols = parseCols(cn.node, cg.attrs_);
        if (!isScalarKind(cn.node.kind)) {
            cn.buffer.assign(frameSize, 0.0);
            cn.stateFrame.assign(frameSize, 0.0);
        }
        if (cn.node.kind == NodeKind::DelayFx) {
            const double delay = cn.node.param("delay");
            cn.delayCap = static_cast<std::size_t>(std::ceil(delay * cg.frameRate_)) + 2;
            cn.delayRing.assign(cn.delayCap * frameSize, 0.0);
        }
        if (cn.node.kind == NodeKind::FixturePermute) {
            cn.perm.resize(nFix);
            const int mode = static_cast<int>(std::lround(cn.node.param("mode")));
            const long long amount = std::lround(cn.node.param("amount"));
            const auto seed = static_cast<std::uint64_t>(std::max(0.0, cn.node.param("seed")));
            for (std::size_t i = 0; i < nFix; ++i) {
                std::size_t src = i;
                switch (mode) {
                    case 0: src = nFix - 1 - i; break;
                    case 1: {
                        long long s = (static_cast<long long>(i) + amount) %
                                      static_cast<long long>(nFix);
                        if (s < 0) s += static_cast<long long>(nFix);
                        src = static_cast<std::size_t>(s);
                        break;
                    }
                    case 2: { // mirror halves
                        const std::size_t half = (nFix + 1) / 2;
                        src = i < half ? i : nFix - 1 - (i - half);
                        if (src >= nFix) src = i;
                        break;
                    }
                    case 4: { // interleave stride
                        const std::size_t stride = static_cast<std::size_t>(
                            std::max(1LL, std::llabs(amount)));
                        src = (i * stride) % nFix;
                        break;
                    }
                    default: src = i; break;
                }
                cn.perm[i] = static_cast<int>(src);
            }
            if (mode == 3) { // seeded shuffle (Fisher-Yates on hash keys)
                std::vector<std::pair<double, int>> keyed;
                for (std::size_t i = 0; i < nFix; ++i)
                    keyed.emplace_back(hash01(seed, i), static_cast<int>(i));
                std::sort(keyed.begin(), keyed.end());
                for (std::size_t i = 0; i < nFix; ++i) cn.perm[i] = keyed[i].second;
            }
        }
        if (cn.node.kind == NodeKind::PhaserFx) {
            const fx2::Phaser* phaser = nullptr;
            if (cn.node.hasPhaser) phaser = &cn.node.phaser;
            else {
                const auto it = cn.node.strings.find("preset");
                if (it != cn.node.strings.end() && ctx.presets)
                    if (const fx2::Preset* p = ctx.presets->recallByName(it->second))
                        phaser = &p->phaser;
            }
            if (!phaser) {
                result.issues.push_back({true, cn.node.name + ": phaser/preset not found (pass-through)"});
            } else {
                cn.node.phaser = *phaser; // resolved copy drives the clock
                cn.compiled = fx2::CompiledPhaser::compile(*phaser);
                cn.ctx.resize(nFix);
                for (std::size_t i = 0; i < nFix; ++i) {
                    fx2::FixtureCtx& c = cn.ctx[i];
                    c.fixtureId = cg.fixtureIds_[i];
                    c.index = i;
                    c.count = nFix;
                    if (ctx.points.size() == nFix) {
                        c.x = ctx.points[i].x; c.y = ctx.points[i].y;
                        c.pixelRow = ctx.points[i].row; c.pixelCol = ctx.points[i].col;
                        c.pixelRows = std::max(1, ctx.points[i].rows);
                        c.pixelCols = std::max(1, ctx.points[i].cols);
                    } else {
                        c.x = static_cast<double>(i);
                        c.pixelCol = static_cast<int>(i);
                        c.pixelCols = static_cast<int>(nFix);
                    }
                }
                cn.bounds = fx2::SelectionBounds::compute(cn.ctx);
                for (AttributeId a : cn.compiled.attributes()) {
                    int col = -1;
                    for (std::size_t c = 0; c < nAttr; ++c)
                        if (cg.attrs_[c] == a) col = static_cast<int>(c);
                    cn.attrMap.push_back(col < 0 ? nAttr : static_cast<std::size_t>(col));
                }
                cn.phaserBase.assign(nFix * std::max<std::size_t>(1, cn.compiled.attributeCount()), 0.0);
                cn.phaserOut = cn.phaserBase;
            }
        }
        if (cn.node.kind == NodeKind::BitmapFx) {
            // uv per fixture for the three coord modes.
            cn.uvs.assign(3 * 2 * nFix, 0.5);
            std::vector<fx3::FixturePoint> pts = ctx.points;
            if (pts.size() != nFix) {
                pts.resize(nFix);
                for (std::size_t i = 0; i < nFix; ++i) {
                    pts[i].fixtureId = cg.fixtureIds_[i];
                    pts[i].index = i; pts[i].count = nFix;
                    pts[i].col = static_cast<int>(i); pts[i].cols = static_cast<int>(nFix);
                    pts[i].x = static_cast<double>(i);
                }
            }
            const fx3::StageBounds bounds = fx3::StageBounds::compute(pts);
            const fx3::CoordMode modes[3] = {fx3::CoordMode::Selection1D,
                                             fx3::CoordMode::PixelGrid,
                                             fx3::CoordMode::StageXY};
            for (int m = 0; m < 3; ++m)
                for (std::size_t i = 0; i < nFix; ++i) {
                    double u, v;
                    fx3::fixtureUv(pts[i], bounds, modes[m], u, v);
                    cn.uvs[(static_cast<std::size_t>(m) * nFix + i) * 2] = u;
                    cn.uvs[(static_cast<std::size_t>(m) * nFix + i) * 2 + 1] = v;
                }
            if (!cn.node.bitmap.valid())
                result.issues.push_back({true, cn.node.name + ": empty bitmap (pass-through)"});
        }
        indexOf[id] = static_cast<int>(cg.nodes_.size());
        if (cn.node.kind == NodeKind::Output && cg.outputIndex_ < 0)
            cg.outputIndex_ = static_cast<int>(cg.nodes_.size());
        cg.nodes_.push_back(std::move(cn));
    }
    for (const Connection& c : g.connections()) {
        const auto from = indexOf.find(c.fromNode);
        const auto to = indexOf.find(c.toNode);
        if (from == indexOf.end() || to == indexOf.end()) continue;
        CookedGraph::CookedNode& dst = cg.nodes_[static_cast<std::size_t>(to->second)];
        if (scalarInputCount(dst.node.kind) > 0) {
            if (c.toPort >= 0 && c.toPort < 2) dst.scalarIn[static_cast<std::size_t>(c.toPort)] = from->second;
        } else if (c.toPort >= 0 && c.toPort < 2) {
            dst.frameIn[static_cast<std::size_t>(c.toPort)] = from->second;
        }
    }
    for (const ModRoute& r : g.routes()) {
        const auto src = indexOf.find(r.sourceNode);
        const auto tgt = indexOf.find(r.targetNode);
        if (src == indexOf.end() || tgt == indexOf.end()) {
            result.issues.push_back({true, "route references a missing node (skipped)"});
            continue;
        }
        const int pi = paramIndex(cg.nodes_[static_cast<std::size_t>(tgt->second)].node.kind, r.param);
        if (pi < 0) {
            result.issues.push_back({true, "route targets unknown parameter '" + r.param + "' (skipped)"});
            continue;
        }
        CookedGraph::CookedRoute cr;
        cr.source = src->second; cr.target = tgt->second; cr.paramIndex = pi; cr.route = r;
        cg.routes_.push_back(cr);
    }
    for (const AutomationLane& lane : ctx.automation.lanes) {
        const auto tgt = indexOf.find(lane.targetNode);
        if (tgt == indexOf.end()) {
            result.issues.push_back({true, "automation lane targets missing node (skipped)"});
            continue;
        }
        const int pi = paramIndex(cg.nodes_[static_cast<std::size_t>(tgt->second)].node.kind, lane.param);
        if (pi < 0) {
            result.issues.push_back({true, "automation lane targets unknown parameter (skipped)"});
            continue;
        }
        CookedGraph::CookedLane cl;
        cl.target = tgt->second; cl.paramIndex = pi; cl.lane = lane;
        cg.lanes_.push_back(std::move(cl));
    }
    if (cg.outputIndex_ < 0)
        result.issues.push_back({true, "graph has no Output node"});
    cg.scratch_.assign(frameSize, 0.0);
    cg.scratch2_.assign(frameSize, 0.0);
    std::size_t saved = 1 + cg.routes_.size() * 2;
    for (const auto& cn : cg.nodes_)
        saved += 16 + cn.stateFrame.size() + cn.delayRing.size();
    cg.savedState_.assign(saved, 0.0);
    const bool anyError = std::any_of(result.issues.begin(), result.issues.end(),
                                      [](const Issue& i) { return i.error; });
    result.ok = cg.outputIndex_ >= 0 && (!ctx.strict || !anyError);
    return result;
}

void CookedGraph::reset() noexcept {
    elapsed_ = 0.0;
    for (CookedNode& cn : nodes_) {
        cn.phase = 0; cn.scalar = 0; cn.envLevel = 0; cn.envStage = 0; cn.envTime = 0;
        cn.gateHigh = false; cn.follower = 0; cn.mathState = 0; cn.mathGate = false;
        cn.stateInit = false; cn.delayWrite = 0;
    }
    for (CookedRoute& r : routes_) { r.smoothed = 0; r.init = false; }
}
double CookedGraph::scalarValue(int nodeId) const noexcept {
    for (const CookedNode& cn : nodes_)
        if (cn.node.id == nodeId) return cn.scalar;
    return 0.0;
}
double CookedGraph::effectiveParam(int nodeId, std::string_view param) const noexcept {
    for (const CookedNode& cn : nodes_)
        if (cn.node.id == nodeId) {
            const int pi = paramIndex(cn.node.kind, param);
            return pi >= 0 && static_cast<std::size_t>(pi) < cn.eff.size()
                       ? cn.eff[static_cast<std::size_t>(pi)] : 0.0;
        }
    return 0.0;
}
void CookedGraph::saveState() noexcept {
    std::size_t w = 0;
    auto put = [&](double v) { if (w < savedState_.size()) savedState_[w++] = v; };
    put(elapsed_);
    for (const CookedNode& cn : nodes_) {
        put(cn.phase); put(cn.scalar); put(cn.envLevel); put(cn.envStage);
        put(cn.envTime); put(cn.gateHigh ? 1 : 0); put(cn.follower);
        put(cn.mathState); put(cn.mathGate ? 1 : 0); put(cn.stateInit ? 1 : 0);
        put(static_cast<double>(cn.delayWrite));
        put(0); put(0); put(0); put(0); put(0);
        for (double v : cn.stateFrame) put(v);
        for (double v : cn.delayRing) put(v);
    }
    for (const CookedRoute& r : routes_) { put(r.smoothed); put(r.init ? 1 : 0); }
}
void CookedGraph::restoreState() noexcept {
    std::size_t r = 0;
    auto get = [&]() { return r < savedState_.size() ? savedState_[r++] : 0.0; };
    elapsed_ = get();
    for (CookedNode& cn : nodes_) {
        cn.phase = get(); cn.scalar = get(); cn.envLevel = get();
        cn.envStage = static_cast<int>(get()); cn.envTime = get();
        cn.gateHigh = get() != 0; cn.follower = get(); cn.mathState = get();
        cn.mathGate = get() != 0; cn.stateInit = get() != 0;
        cn.delayWrite = static_cast<std::size_t>(get());
        get(); get(); get(); get(); get();
        for (double& v : cn.stateFrame) v = get();
        for (double& v : cn.delayRing) v = get();
    }
    for (CookedRoute& route : routes_) { route.smoothed = get(); route.init = get() != 0; }
}

void CookedGraph::evaluate(std::span<const double> base, std::span<double> out,
                           const EvalInput& in) noexcept {
    if (!valid()) return;
    const std::size_t nFix = fixtureIds_.size();
    const std::size_t nAttr = attrs_.size();
    const std::size_t frameSize = nFix * nAttr;
    if (out.size() < frameSize) return;
    const double dt = clampd(in.dtSec, 0.0, 1.0);
    elapsed_ += dt;
    for (std::size_t i = 0; i < frameSize; ++i)
        scratch_[i] = i < base.size() ? base[i] : 0.0;
    // Reset effective params to base values.
    for (CookedNode& cn : nodes_) {
        const auto specs = paramSpecs(cn.node.kind);
        for (std::size_t i = 0; i < specs.size() && i < cn.eff.size(); ++i)
            cn.eff[i] = specs[i].def;
        for (const auto& [name, v] : cn.node.params) {
            const int pi = paramIndex(cn.node.kind, name);
            if (pi >= 0)
                cn.eff[static_cast<std::size_t>(pi)] =
                    clampd(v, specs[static_cast<std::size_t>(pi)].min,
                           specs[static_cast<std::size_t>(pi)].max);
        }
    }
    auto colOf = [&](AttributeId a) noexcept {
        for (std::size_t c = 0; c < nAttr; ++c) if (attrs_[c] == a) return static_cast<int>(c);
        return -1;
    };
    const int dimmerCol = colOf(attr::Dimmer);
    const int redCol = colOf(attr::Red), greenCol = colOf(attr::Green), blueCol = colOf(attr::Blue);
    const int panCol = colOf(attr::Pan), tiltCol = colOf(attr::Tilt);

    for (std::size_t ni = 0; ni < nodes_.size(); ++ni) {
        CookedNode& cn = nodes_[ni];
        const Node& node = cn.node;
        // Automation, then modulation routes targeting this node.
        for (const CookedLane& lane : lanes_) {
            if (lane.target != static_cast<int>(ni) || !lane.lane.enabled) continue;
            double& eff = cn.eff[static_cast<std::size_t>(lane.paramIndex)];
            const double v = lane.lane.valueAt(elapsed_);
            eff = lane.lane.add ? eff + v : v;
        }
        for (CookedRoute& route : routes_) {
            if (route.target != static_cast<int>(ni) || !route.route.enabled) continue;
            double sig = nodes_[static_cast<std::size_t>(route.source)].scalar;
            if (route.route.smoothingSec > 0) {
                if (!route.init) { route.smoothed = sig; route.init = true; }
                const double alpha = 1.0 - std::exp(-dt / route.route.smoothingSec);
                route.smoothed += alpha * (sig - route.smoothed);
                sig = route.smoothed;
            }
            const double shaped = applyModCurve(route.route.curve, sig) * route.route.amount;
            double& eff = cn.eff[static_cast<std::size_t>(route.paramIndex)];
            switch (route.route.mode) {
                case ModMode::Add: eff += shaped; break;
                case ModMode::Replace: eff = shaped; break;
                case ModMode::Multiply: eff *= shaped; break;
            }
            eff = clampd(eff, route.route.clampMin, route.route.clampMax);
        }
        auto P = [&](const char* name) noexcept {
            const int pi = paramIndex(node.kind, name);
            return pi >= 0 ? cn.eff[static_cast<std::size_t>(pi)] : 0.0;
        };
        if (!node.enabled) {
            if (isScalarKind(node.kind)) cn.scalar = 0.0;
            else {
                const double* src = cn.frameIn[0] >= 0
                    ? nodes_[static_cast<std::size_t>(cn.frameIn[0])].buffer.data()
                    : scratch_.data();
                std::copy(src, src + frameSize, cn.buffer.begin());
            }
            continue;
        }
        if (isScalarKind(node.kind)) {
            const double inA = cn.scalarIn[0] >= 0
                ? nodes_[static_cast<std::size_t>(cn.scalarIn[0])].scalar : 0.0;
            const double inB = cn.scalarIn[1] >= 0
                ? nodes_[static_cast<std::size_t>(cn.scalarIn[1])].scalar : 0.0;
            if (node.bypass) { cn.scalar = cn.scalarIn[0] >= 0 ? inA : 0.0; continue; }
            switch (node.kind) {
                case NodeKind::Constant: cn.scalar = P("value"); break;
                case NodeKind::Macro: {
                    const int idx = static_cast<int>(std::lround(P("index")));
                    const double v = in.macrosSet && idx >= 0 &&
                                     idx < static_cast<int>(kMacroCount)
                        ? in.macros[static_cast<std::size_t>(idx)] : P("value");
                    cn.scalar = v * P("scale") + P("offset");
                    break;
                }
                case NodeKind::Lfo: {
                    const double hz = P("beatsPerCycle") > 0
                        ? (in.bpm / 60.0) / P("beatsPerCycle") : P("rateHz");
                    cn.phase = frac(cn.phase + dt * hz);
                    fx2::Waveform wave;
                    wave.kind = static_cast<fx2::WaveKind>(
                        clampd(std::lround(P("wave")), 0, 6));
                    wave.width = clamp01(P("width"));
                    double v = wave.sample(frac(cn.phase + P("phaseOffset")));
                    if (P("bipolar") > 0.5) v = v * 2.0 - 1.0;
                    cn.scalar = P("offset") + P("depth") * v;
                    break;
                }
                case NodeKind::Envelope: {
                    bool gate;
                    if (cn.scalarIn[0] >= 0) gate = inA > 0.5;
                    else if (P("period") > 0) {
                        cn.phase += dt;
                        if (cn.phase >= P("period")) cn.phase = frac(cn.phase / P("period")) * P("period");
                        gate = cn.phase < P("gateTime");
                    } else gate = true;
                    const bool rising = gate && !cn.gateHigh;
                    const bool falling = !gate && cn.gateHigh;
                    cn.gateHigh = gate;
                    if (rising) { cn.envStage = 1; cn.envTime = 0; }
                    if (falling && cn.envStage != 0) { cn.envStage = 4; cn.envTime = 0; }
                    cn.envTime += dt;
                    const double atk = std::max(1e-4, P("attack"));
                    const double dec = std::max(1e-4, P("decay"));
                    const double rel = std::max(1e-4, P("release"));
                    switch (cn.envStage) {
                        case 1: // attack (from current level)
                            cn.envLevel = std::min(1.0, cn.envLevel + dt / atk);
                            if (cn.envLevel >= 1.0) { cn.envStage = 2; cn.envTime = 0; }
                            break;
                        case 2: { // decay to sustain
                            const double f = clamp01(cn.envTime / dec);
                            cn.envLevel = lerp(1.0, P("sustain"), f);
                            if (f >= 1.0) cn.envStage = 3;
                            break;
                        }
                        case 3: cn.envLevel = P("sustain"); break;
                        case 4: {
                            cn.envLevel = std::max(0.0, cn.envLevel - dt / rel);
                            if (cn.envLevel <= 0.0) cn.envStage = 0;
                            break;
                        }
                        default: cn.envLevel = 0.0; break;
                    }
                    cn.scalar = cn.envLevel;
                    break;
                }
                case NodeKind::Follower: {
                    const double target = cn.scalarIn[0] >= 0
                        ? inA : audioBand(in, static_cast<int>(std::lround(P("band"))));
                    const double tau = target > cn.follower ? P("attack") : P("release");
                    const double alpha = tau <= 0 ? 1.0 : 1.0 - std::exp(-dt / tau);
                    cn.follower += alpha * (target - cn.follower);
                    cn.scalar = cn.follower * P("gain") + P("offset");
                    break;
                }
                case NodeKind::Beat: {
                    const double division = std::max(0.125, P("division"));
                    const int mode = static_cast<int>(std::lround(P("mode")));
                    double pos = in.beatPosition;
                    if (mode == 3) {
                        cn.scalar = P("offset") + P("depth") * frac(pos / 4.0);
                        break;
                    }
                    const long long idx = static_cast<long long>(std::floor(pos / division));
                    if (idx % 2 != 0) pos -= P("swing") * division;
                    const double phase = frac(pos / division);
                    double v = 0;
                    if (mode == 0) v = std::exp(-4.0 * phase);
                    else if (mode == 1) v = phase;
                    else v = phase < P("duty") ? 1.0 : 0.0;
                    cn.scalar = P("offset") + P("depth") * v;
                    break;
                }
                case NodeKind::AudioBand: {
                    const double target = audioBand(in, static_cast<int>(std::lround(P("band"))));
                    if (P("smooth") > 0) {
                        const double alpha = 1.0 - std::exp(-dt / P("smooth"));
                        cn.follower += alpha * (target - cn.follower);
                    } else cn.follower = target;
                    cn.scalar = cn.follower * P("gain") + P("offset");
                    break;
                }
                case NodeKind::StepSeq: {
                    const std::size_t steps = node.list.empty() ? 1 : node.list.size();
                    const double stepsPerSec = P("beatsPerStep") > 0
                        ? (in.bpm / 60.0) / P("beatsPerStep") : P("rateHz");
                    cn.phase += dt * stepsPerSec; // in steps
                    const double total = std::floor(cn.phase);
                    const double within = cn.phase - total;
                    long long idx = static_cast<long long>(total);
                    const int dir = static_cast<int>(std::lround(P("direction")));
                    std::size_t step = 0;
                    if (dir == 1) step = steps - 1 - static_cast<std::size_t>(
                        ((idx % static_cast<long long>(steps)) + static_cast<long long>(steps)) %
                        static_cast<long long>(steps));
                    else if (dir == 2 && steps > 1) {
                        const long long period = 2 * static_cast<long long>(steps) - 2;
                        long long m = ((idx % period) + period) % period;
                        if (m >= static_cast<long long>(steps)) m = period - m;
                        step = static_cast<std::size_t>(m);
                    } else if (dir == 3) {
                        step = static_cast<std::size_t>(hash01(
                            static_cast<std::uint64_t>(std::max(0.0, P("seed"))),
                            static_cast<std::uint64_t>(idx + 4096)) * steps) % steps;
                    } else {
                        step = static_cast<std::size_t>(
                            ((idx % static_cast<long long>(steps)) +
                             static_cast<long long>(steps)) % static_cast<long long>(steps));
                    }
                    double target = node.list.empty() ? 0.0 : node.list[step];
                    if (within >= P("gate")) target = 0.0;
                    if (P("glide") > 0) {
                        const double alpha = 1.0 - std::exp(-dt / P("glide"));
                        cn.mathState += alpha * (target - cn.mathState);
                    } else cn.mathState = target;
                    cn.scalar = P("offset") + P("depth") * cn.mathState;
                    break;
                }
                case NodeKind::ScalarNoise: {
                    cn.phase += dt * P("rate");
                    double v = smoothNoise(cn.phase,
                        static_cast<std::uint64_t>(std::max(0.0, P("seed"))), 7);
                    if (P("bipolar") > 0.5) v = v * 2.0 - 1.0;
                    cn.scalar = P("offset") + P("depth") * v;
                    break;
                }
                case NodeKind::Math: {
                    const double a = inA * P("aScale");
                    const double b = inB * P("bScale");
                    const int op = static_cast<int>(std::lround(P("op")));
                    double v = 0;
                    switch (op) {
                        case 0: v = a + b; break;
                        case 1: v = a - b; break;
                        case 2: v = a * b; break;
                        case 3: v = std::abs(b) < 1e-9 ? 0.0 : a / b; break;
                        case 4: v = std::min(a, b); break;
                        case 5: v = std::max(a, b); break;
                        case 6: {
                            const double span = P("inMax") - P("inMin");
                            const double f = std::abs(span) < 1e-9 ? 0.0
                                : clamp01((a - P("inMin")) / span);
                            v = lerp(P("outMin"), P("outMax"), f);
                            break;
                        }
                        case 7: v = clampd(a, P("clampMin"), P("clampMax")); break;
                        case 8: v = (a < 0 ? -1 : 1) * std::pow(std::abs(a), P("exponent")); break;
                        case 9: {
                            const double levels = std::max(2.0, P("levels"));
                            v = std::round(clamp01(a) * (levels - 1)) / (levels - 1);
                            break;
                        }
                        case 10: v = 1.0 - a; break;
                        case 11: v = std::abs(a); break;
                        case 12: v = a > P("threshold") ? 1.0 : 0.0; break;
                        case 13: { // sample & hold: b is the gate
                            const bool gate = inB > 0.5;
                            if (gate && !cn.mathGate) cn.mathState = a;
                            cn.mathGate = gate;
                            v = cn.mathState;
                            break;
                        }
                        case 14: {
                            const double alpha = P("smoothSec") <= 0 ? 1.0
                                : 1.0 - std::exp(-dt / P("smoothSec"));
                            cn.mathState += alpha * (a - cn.mathState);
                            v = cn.mathState;
                            break;
                        }
                        default: v = (a + b) * 0.5; break;
                    }
                    cn.scalar = v;
                    break;
                }
                default: cn.scalar = 0.0; break;
            }
            continue;
        }
        // Frame node: buffer starts as input A (or base), scratch2_ keeps it.
        const double* inBuf = cn.frameIn[0] >= 0
            ? nodes_[static_cast<std::size_t>(cn.frameIn[0])].buffer.data() : scratch_.data();
        const double* inBufB = cn.frameIn[1] >= 0
            ? nodes_[static_cast<std::size_t>(cn.frameIn[1])].buffer.data() : scratch_.data();
        std::copy(inBuf, inBuf + frameSize, cn.buffer.begin());
        const bool needOrig = node.kind == NodeKind::ChannelRemap ||
                              node.kind == NodeKind::FixturePermute ||
                              node.kind == NodeKind::BlendFx ||
                              node.kind == NodeKind::PhaserFx ||
                              P("opacity") < 1.0;
        if (needOrig) std::copy(inBuf, inBuf + frameSize, scratch2_.begin());
        if (node.bypass) continue;
        auto colActive = [&](std::size_t c) noexcept {
            if (cn.cols.empty()) return true;
            for (int col : cn.cols) if (col == static_cast<int>(c)) return true;
            return false;
        };
        switch (node.kind) {
            case NodeKind::Static: {
                if (node.values.empty()) {
                    for (std::size_t i = 0; i < frameSize; ++i)
                        if (colActive(i % nAttr)) cn.buffer[i] = P("value");
                } else {
                    for (const auto& [a, v] : node.values) {
                        const int c = colOf(a);
                        if (c < 0 || !colActive(static_cast<std::size_t>(c))) continue;
                        for (std::size_t f = 0; f < nFix; ++f)
                            cn.buffer[f * nAttr + static_cast<std::size_t>(c)] = v;
                    }
                }
                break;
            }
            case NodeKind::PhaserFx: {
                if (cn.compiled.valid()) {
                    const fx2::Phaser& ph = node.phaser;
                    const double hz = ph.beatsPerCycle > 0
                        ? (in.bpm / 60.0) / ph.beatsPerCycle * ph.rate
                        : ph.speedHz * ph.rate;
                    cn.phase = frac(cn.phase + dt * hz * P("rate"));
                    const std::size_t pa = cn.compiled.attributeCount();
                    for (std::size_t f = 0; f < nFix; ++f)
                        for (std::size_t a = 0; a < pa; ++a) {
                            const std::size_t col = cn.attrMap[a];
                            cn.phaserBase[f * pa + a] = col < nAttr
                                ? scratch2_[f * nAttr + col] : 0.0;
                        }
                    cn.compiled.evaluateBatch(cn.ctx, cn.bounds, cn.phaserBase, cn.phaserOut,
                                              frac(cn.phase + P("phaseOffset")), P("size"));
                    for (std::size_t f = 0; f < nFix; ++f)
                        for (std::size_t a = 0; a < pa; ++a) {
                            const std::size_t col = cn.attrMap[a];
                            if (col < nAttr && colActive(col))
                                cn.buffer[f * nAttr + col] = cn.phaserOut[f * pa + a];
                        }
                }
                break;
            }
            case NodeKind::BitmapFx: {
                if (node.bitmap.valid()) {
                    cn.phase = frac(cn.phase + dt * P("rate"));
                    const int mode = static_cast<int>(clampd(std::lround(P("coordMode")), 0, 2));
                    const double scale = std::max(0.01, P("scale"));
                    for (std::size_t f = 0; f < nFix; ++f) {
                        const double u0 = cn.uvs[(static_cast<std::size_t>(mode) * nFix + f) * 2];
                        const double v0 = cn.uvs[(static_cast<std::size_t>(mode) * nFix + f) * 2 + 1];
                        const double u = 0.5 + (u0 - 0.5) / scale + P("offsetX") +
                                         P("scrollX") * cn.phase;
                        const double v = 0.5 + (v0 - 0.5) / scale + P("offsetY") +
                                         P("scrollY") * cn.phase;
                        const fx3::Rgba c = node.bitmap.sample(u, v, fx3::WrapMode::Wrap,
                                                               fx3::SampleMode::Bilinear);
                        double* row = &cn.buffer[f * nAttr];
                        const double alpha = clamp01(c.a);
                        if (redCol >= 0 && colActive(static_cast<std::size_t>(redCol)))
                            row[redCol] = lerp(row[redCol], c.r, alpha);
                        if (greenCol >= 0 && colActive(static_cast<std::size_t>(greenCol)))
                            row[greenCol] = lerp(row[greenCol], c.g, alpha);
                        if (blueCol >= 0 && colActive(static_cast<std::size_t>(blueCol)))
                            row[blueCol] = lerp(row[blueCol], c.b, alpha);
                        if (dimmerCol >= 0 && colActive(static_cast<std::size_t>(dimmerCol)))
                            row[dimmerCol] = lerp(row[dimmerCol], alpha, alpha);
                    }
                }
                break;
            }
            case NodeKind::Ramp: {
                const int c = colOf(static_cast<AttributeId>(std::lround(P("attribute"))));
                if (c >= 0 && colActive(static_cast<std::size_t>(c))) {
                    const int shape = static_cast<int>(std::lround(P("shape")));
                    for (std::size_t f = 0; f < nFix; ++f) {
                        const double pos = nFix > 1 ? double(f) / double(nFix - 1) : 0.0;
                        const double ph = frac(pos * P("spread") + P("offset"));
                        double v = ph;
                        if (shape == 1) v = ph < 0.5 ? ph * 2 : 2 - ph * 2;
                        else if (shape == 2) v = 0.5 - 0.5 * std::cos(ph * 6.283185307179586);
                        cn.buffer[f * nAttr + static_cast<std::size_t>(c)] =
                            lerp(P("low"), P("high"), v);
                    }
                }
                break;
            }
            case NodeKind::FrameNoise: {
                cn.phase += dt * P("rate");
                const int c = colOf(static_cast<AttributeId>(std::lround(P("attribute"))));
                if (c >= 0 && colActive(static_cast<std::size_t>(c))) {
                    const auto seed = static_cast<std::uint64_t>(std::max(0.0, P("seed")));
                    for (std::size_t f = 0; f < nFix; ++f) {
                        const double v = smoothNoise(cn.phase + double(f) * 0.618, seed, f + 1);
                        cn.buffer[f * nAttr + static_cast<std::size_t>(c)] =
                            lerp(P("low"), P("high"), v);
                    }
                }
                break;
            }
            case NodeKind::GainOffset: {
                std::array<double, 256> gains{};
                const double baseGain = P("gain"), offset = P("offset");
                for (std::size_t c = 0; c < nAttr && c < gains.size(); ++c) {
                    gains[c] = baseGain;
                    const auto it = node.values.find(attrs_[c]);
                    if (it != node.values.end()) gains[c] = it->second;
                }
                for (std::size_t f = 0; f < nFix; ++f)
                    for (std::size_t c = 0; c < nAttr; ++c) {
                        if (!colActive(c)) continue;
                        double& v = cn.buffer[f * nAttr + c];
                        v = v * (c < gains.size() ? gains[c] : baseGain) + offset;
                    }
                break;
            }
            case NodeKind::Curve: {
                const double gamma = std::max(0.01, P("gamma"));
                for (std::size_t i = 0; i < frameSize; ++i) {
                    if (!colActive(i % nAttr)) continue;
                    double v = std::pow(clamp01(cn.buffer[i]), gamma);
                    v = 0.5 + (v - 0.5) * (1.0 + P("contrast")) + P("lift");
                    cn.buffer[i] = clamp01(v);
                }
                break;
            }
            case NodeKind::Quantize: {
                const double levels = std::max(2.0, P("levels"));
                for (std::size_t i = 0; i < frameSize; ++i) {
                    if (!colActive(i % nAttr)) continue;
                    cn.buffer[i] = std::round(clamp01(cn.buffer[i]) * (levels - 1)) / (levels - 1);
                }
                break;
            }
            case NodeKind::Threshold: {
                for (std::size_t i = 0; i < frameSize; ++i) {
                    if (!colActive(i % nAttr)) continue;
                    cn.buffer[i] = cn.buffer[i] >= P("level") ? P("high") : P("low");
                }
                break;
            }
            case NodeKind::Invert: {
                for (std::size_t i = 0; i < frameSize; ++i) {
                    if (!colActive(i % nAttr)) continue;
                    cn.buffer[i] = lerp(cn.buffer[i], 1.0 - clamp01(cn.buffer[i]), P("amount"));
                }
                break;
            }
            case NodeKind::Smooth: {
                if (!cn.stateInit) {
                    std::copy(cn.buffer.begin(), cn.buffer.end(), cn.stateFrame.begin());
                    cn.stateInit = true;
                }
                const double alpha = P("time") <= 0 ? 1.0 : 1.0 - std::exp(-dt / P("time"));
                for (std::size_t i = 0; i < frameSize; ++i) {
                    if (!colActive(i % nAttr)) { cn.stateFrame[i] = cn.buffer[i]; continue; }
                    cn.stateFrame[i] += alpha * (cn.buffer[i] - cn.stateFrame[i]);
                    cn.buffer[i] = cn.stateFrame[i];
                }
                break;
            }
            case NodeKind::DelayFx: {
                if (cn.delayCap > 0 && !cn.delayRing.empty()) {
                    if (!cn.stateInit) {
                        for (std::size_t s = 0; s < cn.delayCap; ++s)
                            std::copy(cn.buffer.begin(), cn.buffer.end(),
                                      cn.delayRing.begin() +
                                          static_cast<std::ptrdiff_t>(s * frameSize));
                        cn.stateInit = true;
                    }
                    std::copy(cn.buffer.begin(), cn.buffer.end(),
                              cn.delayRing.begin() +
                                  static_cast<std::ptrdiff_t>(cn.delayWrite * frameSize));
                    const std::size_t back = static_cast<std::size_t>(std::min(
                        static_cast<double>(cn.delayCap - 1),
                        std::round(std::max(0.0, P("delay")) * frameRate_)));
                    const std::size_t read = (cn.delayWrite + cn.delayCap - back) % cn.delayCap;
                    const double* src = &cn.delayRing[read * frameSize];
                    for (std::size_t i = 0; i < frameSize; ++i)
                        if (colActive(i % nAttr)) cn.buffer[i] = src[i];
                    cn.delayWrite = (cn.delayWrite + 1) % cn.delayCap;
                }
                break;
            }
            case NodeKind::Freeze: {
                if (P("freeze") <= 0.5) {
                    std::copy(cn.buffer.begin(), cn.buffer.end(), cn.stateFrame.begin());
                    cn.stateInit = true;
                } else {
                    if (!cn.stateInit) {
                        std::copy(cn.buffer.begin(), cn.buffer.end(), cn.stateFrame.begin());
                        cn.stateInit = true;
                    }
                    for (std::size_t i = 0; i < frameSize; ++i)
                        if (colActive(i % nAttr)) cn.buffer[i] = cn.stateFrame[i];
                }
                break;
            }
            case NodeKind::Trails: {
                if (!cn.stateInit) {
                    std::copy(cn.buffer.begin(), cn.buffer.end(), cn.stateFrame.begin());
                    cn.stateInit = true;
                }
                const double decay = clampd(P("decay"), 0.0, 0.999);
                const bool screen = P("mode") > 0.5;
                for (std::size_t i = 0; i < frameSize; ++i) {
                    if (!colActive(i % nAttr)) { cn.stateFrame[i] = cn.buffer[i]; continue; }
                    const double inV = cn.buffer[i];
                    cn.stateFrame[i] = screen
                        ? clamp01(inV + cn.stateFrame[i] * decay * (1.0 - clamp01(inV)))
                        : std::max(inV, cn.stateFrame[i] * decay);
                    cn.buffer[i] = cn.stateFrame[i];
                }
                break;
            }
            case NodeKind::StrobeGate: {
                double phase;
                if (P("beatsPerCycle") > 0) phase = frac(in.beatPosition / P("beatsPerCycle"));
                else {
                    cn.phase = frac(cn.phase + dt * P("rateHz"));
                    phase = cn.phase;
                }
                const double gate = phase < P("duty") ? 1.0 : 0.0;
                const bool dimmerOnly = P("scope") > 0.5;
                for (std::size_t f = 0; f < nFix; ++f)
                    for (std::size_t c = 0; c < nAttr; ++c) {
                        if (!colActive(c)) continue;
                        if (dimmerOnly && static_cast<int>(c) != dimmerCol) continue;
                        cn.buffer[f * nAttr + c] *= gate;
                    }
                break;
            }
            case NodeKind::HueSat: {
                if (redCol >= 0 && greenCol >= 0 && blueCol >= 0) {
                    for (std::size_t f = 0; f < nFix; ++f) {
                        double* row = &cn.buffer[f * nAttr];
                        fx3::Hsv hsv = fx3::rgbToHsv({clamp01(row[redCol]),
                                                      clamp01(row[greenCol]),
                                                      clamp01(row[blueCol]), 1.0});
                        hsv.h = frac((hsv.h + P("hueShift")) / 360.0) * 360.0;
                        hsv.s = clamp01(hsv.s * P("saturation"));
                        hsv.v = clamp01(hsv.v * P("valueScale"));
                        const fx3::Rgba c = fx3::hsvToRgb(hsv);
                        if (colActive(static_cast<std::size_t>(redCol))) row[redCol] = c.r;
                        if (colActive(static_cast<std::size_t>(greenCol))) row[greenCol] = c.g;
                        if (colActive(static_cast<std::size_t>(blueCol))) row[blueCol] = c.b;
                    }
                }
                break;
            }
            case NodeKind::ChannelRemap: {
                if (P("keepUnmapped") <= 0.5)
                    std::fill(cn.buffer.begin(), cn.buffer.end(), 0.0);
                for (const auto& [from, to] : node.remap) {
                    const int cf = colOf(from), ct = colOf(to);
                    if (cf < 0 || ct < 0 || !colActive(static_cast<std::size_t>(ct))) continue;
                    for (std::size_t f = 0; f < nFix; ++f)
                        cn.buffer[f * nAttr + static_cast<std::size_t>(ct)] =
                            scratch2_[f * nAttr + static_cast<std::size_t>(cf)];
                }
                break;
            }
            case NodeKind::PanTilt: {
                if (panCol >= 0 && tiltCol >= 0) {
                    const double rad = P("rotate") * 3.141592653589793 / 180.0;
                    const double cosR = std::cos(rad), sinR = std::sin(rad);
                    for (std::size_t f = 0; f < nFix; ++f) {
                        double* row = &cn.buffer[f * nAttr];
                        const double x = (row[panCol] - 0.5) * P("scale");
                        const double y = (row[tiltCol] - 0.5) * P("scale");
                        if (colActive(static_cast<std::size_t>(panCol)))
                            row[panCol] = clamp01(0.5 + x * cosR - y * sinR + P("offsetPan"));
                        if (colActive(static_cast<std::size_t>(tiltCol)))
                            row[tiltCol] = clamp01(0.5 + x * sinR + y * cosR + P("offsetTilt"));
                    }
                }
                break;
            }
            case NodeKind::FixturePermute: {
                for (std::size_t f = 0; f < nFix; ++f) {
                    const std::size_t srcRow = static_cast<std::size_t>(cn.perm[f]);
                    for (std::size_t c = 0; c < nAttr; ++c)
                        if (colActive(c))
                            cn.buffer[f * nAttr + c] = scratch2_[srcRow * nAttr + c];
                }
                break;
            }
            case NodeKind::MaskFx: {
                const int mode = static_cast<int>(std::lround(P("mode")));
                const long long n = std::max(1LL, static_cast<long long>(std::lround(P("n"))));
                const long long offset = std::lround(P("offset"));
                const long long rb = std::lround(P("rangeBegin"));
                const long long re = std::lround(P("rangeEnd"));
                for (std::size_t f = 0; f < nFix; ++f) {
                    const long long i = static_cast<long long>(f);
                    bool pass = true;
                    switch (mode) {
                        case 0: pass = i % 2 == 1; break;
                        case 1: pass = i % 2 == 0; break;
                        case 2: pass = ((i - offset) % n + n) % n == 0; break;
                        case 3: pass = i < n; break;
                        case 4: pass = i >= static_cast<long long>(nFix) - n; break;
                        default: pass = i >= rb && (re < 0 || i <= re); break;
                    }
                    if (pass || P("outsideMode") > 0.5) continue;
                    for (std::size_t c = 0; c < nAttr; ++c)
                        if (colActive(c)) cn.buffer[f * nAttr + c] = P("outsideValue");
                }
                break;
            }
            case NodeKind::BlendFx: {
                const auto mode = static_cast<BlendMode>(
                    clampd(std::lround(P("mode")), 0, 7));
                const double mix = clamp01(P("mix"));
                for (std::size_t i = 0; i < frameSize; ++i) {
                    if (!colActive(i % nAttr)) continue;
                    const double a = scratch2_[i], b = inBufB[i];
                    double blended = b;
                    switch (mode) {
                        case BlendMode::Replace: blended = b; break;
                        case BlendMode::Add: blended = a + b; break;
                        case BlendMode::Multiply: blended = a * b; break;
                        case BlendMode::Htp: blended = std::max(a, b); break;
                        case BlendMode::Ltp: blended = b; break;
                        case BlendMode::Min: blended = std::min(a, b); break;
                        case BlendMode::Subtract: blended = a - b; break;
                        case BlendMode::Screen: blended = 1 - (1 - clamp01(a)) * (1 - clamp01(b)); break;
                    }
                    cn.buffer[i] = lerp(a, blended, mix);
                }
                break;
            }
            case NodeKind::SwitchFx: {
                if (P("index") >= 0.5)
                    std::copy(inBufB, inBufB + frameSize, cn.buffer.begin());
                break;
            }
            case NodeKind::Output: {
                for (std::size_t i = 0; i < frameSize; ++i)
                    cn.buffer[i] = clamp01(cn.buffer[i] * P("gain"));
                break;
            }
            default: break;
        }
        if (node.kind != NodeKind::Output) {
            const double opacity = clamp01(P("opacity"));
            if (opacity < 1.0)
                for (std::size_t i = 0; i < frameSize; ++i)
                    cn.buffer[i] = lerp(scratch2_[i], cn.buffer[i], opacity);
        }
    }
    const CookedNode& outNode = nodes_[static_cast<std::size_t>(outputIndex_)];
    std::copy(outNode.buffer.begin(), outNode.buffer.end(), out.begin());
}
void CookedGraph::evaluateAtPhase(std::span<const double> base, std::span<double> out,
                                  double phase, const EvalInput& in) noexcept {
    if (!valid()) return;
    saveState();
    reset();
    for (CookedNode& cn : nodes_) cn.phase = frac(phase);
    elapsed_ = frac(phase);
    EvalInput step = in;
    step.dtSec = 1.0 / 60.0;
    evaluate(base, out, step);
    restoreState();
}

// ------------------------------------------------------------------- morph
bool GraphMorph::prepare(CookedGraph a, CookedGraph b) {
    ok_ = a.valid() && b.valid() &&
          std::equal(a.fixtureIds().begin(), a.fixtureIds().end(),
                     b.fixtureIds().begin(), b.fixtureIds().end()) &&
          std::equal(a.attributes().begin(), a.attributes().end(),
                     b.attributes().begin(), b.attributes().end());
    if (!ok_) return false;
    a_ = std::move(a);
    b_ = std::move(b);
    const std::size_t size = a_.fixtureIds().size() * a_.attributes().size();
    bufA_.assign(size, 0.0);
    bufB_.assign(size, 0.0);
    weights_.assign(a_.attributes().size(), -1.0);
    return true;
}
void GraphMorph::setAttrWeight(AttributeId a, double w) {
    if (!ok_) return;
    for (std::size_t c = 0; c < a_.attributes().size(); ++c)
        if (a_.attributes()[c] == a) weights_[c] = clamp01(w);
}
void GraphMorph::evaluate(std::span<const double> base, std::span<double> out,
                          const EvalInput& in, double mix) noexcept {
    if (!ok_ || out.size() < bufA_.size()) return;
    a_.evaluate(base, bufA_, in);
    b_.evaluate(base, bufB_, in);
    const std::size_t nAttr = a_.attributes().size();
    const double m = clamp01(mix);
    for (std::size_t i = 0; i < bufA_.size(); ++i) {
        const double w = weights_[i % nAttr] >= 0 ? weights_[i % nAttr] : m;
        out[i] = lerp(bufA_[i], bufB_[i], w);
    }
}

std::vector<double> bakeFrames(CookedGraph& cooked, std::span<const double> base,
                               int samples, const EvalInput& in) {
    std::vector<double> frames;
    if (!cooked.valid() || samples < 1) return frames;
    const std::size_t frameSize = cooked.fixtureIds().size() * cooked.attributes().size();
    frames.resize(frameSize * static_cast<std::size_t>(samples));
    for (int s = 0; s < samples; ++s)
        cooked.evaluateAtPhase(base,
            std::span<double>(frames).subspan(static_cast<std::size_t>(s) * frameSize, frameSize),
            double(s) / samples, in);
    return frames;
}
bool preview(CookedGraph& cooked, std::span<const double> base, int samples,
             std::vector<fx2::AttrStats>& stats, const EvalInput& in,
             std::span<double> frames) {
    if (!cooked.valid() || samples < 1) return false;
    const std::size_t nAttr = cooked.attributes().size();
    const std::size_t frameSize = cooked.fixtureIds().size() * nAttr;
    std::vector<double> all = bakeFrames(cooked, base, samples, in);
    if (frames.size() >= all.size()) std::copy(all.begin(), all.end(), frames.begin());
    stats.assign(nAttr, {});
    for (std::size_t c = 0; c < nAttr; ++c) {
        stats[c].attribute = cooked.attributes()[c];
        stats[c].min = 1e9; stats[c].max = -1e9;
        double sum = 0;
        std::size_t count = 0;
        for (std::size_t i = c; i < all.size(); i += nAttr) {
            stats[c].min = std::min(stats[c].min, all[i]);
            stats[c].max = std::max(stats[c].max, all[i]);
            sum += all[i]; ++count;
        }
        stats[c].mean = count ? clampd(sum / double(count), stats[c].min, stats[c].max) : 0.0;
        if (frameSize == 0) stats[c].min = stats[c].max = 0.0;
    }
    return true;
}

// ------------------------------------------------------------------ analysis
GraphAnalysis analyze(const Graph& g) {
    GraphAnalysis a;
    a.connections = static_cast<int>(g.connections().size());
    a.routes = static_cast<int>(g.routes().size());
    a.deadNodes = g.deadNodes();
    std::map<std::pair<int, std::string>, int> routeCount;
    for (const ModRoute& r : g.routes()) ++routeCount[{r.targetNode, r.param}];
    for (const auto& [key, count] : routeCount)
        if (count > 1) {
            const Node* n = g.find(key.first);
            a.routeConflicts.push_back((n ? n->name : std::string("?")) + "." + key.second +
                                       " has " + std::to_string(count) + " routes");
        }
    std::map<int, int> depth;
    for (int id : g.topoOrder()) {
        const Node* n = g.find(id);
        if (!n) continue;
        if (isScalarKind(n->kind)) { ++a.scalarNodes; a.costUnits += 0.01; }
        else {
            ++a.frameNodes;
            a.costUnits += n->kind == NodeKind::PhaserFx || n->kind == NodeKind::BitmapFx
                               ? 2.0 : 1.0;
        }
        int d = 0;
        for (const Connection& c : g.connections())
            if (c.toNode == id) d = std::max(d, depth[c.fromNode] + 1);
        depth[id] = d;
        if (n->kind == NodeKind::Output) a.maxDepth = d;
    }
    return a;
}

// ------------------------------------------------------------------- library
int GraphLibrary::store(GraphEntry entry, bool overwriteSameName) {
    if (overwriteSameName) {
        for (GraphEntry& e : entries_)
            if (e.graph.name == entry.graph.name) {
                const int id = e.id;
                const int uses = e.useCount;
                e = std::move(entry);
                e.id = id;
                e.useCount = uses;
                return id;
            }
    }
    entry.id = nextId_++;
    entries_.push_back(std::move(entry));
    return entries_.back().id;
}
const GraphEntry* GraphLibrary::recall(int id) const noexcept {
    for (const GraphEntry& e : entries_) if (e.id == id) return &e;
    return nullptr;
}
const GraphEntry* GraphLibrary::recallByName(std::string_view name) const noexcept {
    for (const GraphEntry& e : entries_) if (e.graph.name == name) return &e;
    return nullptr;
}
bool GraphLibrary::remove(int id) {
    const auto before = entries_.size();
    std::erase_if(entries_, [&](const GraphEntry& e) { return e.id == id; });
    return entries_.size() != before;
}
int GraphLibrary::duplicate(int id) {
    const GraphEntry* e = recall(id);
    if (!e) return -1;
    GraphEntry copy = *e;
    copy.graph.name += " copy";
    copy.useCount = 0;
    return store(std::move(copy), false);
}
bool GraphLibrary::rename(int id, std::string name) {
    for (GraphEntry& e : entries_)
        if (e.id == id) { e.graph.name = std::move(name); return true; }
    return false;
}
bool GraphLibrary::setFavorite(int id, bool fav) {
    for (GraphEntry& e : entries_)
        if (e.id == id) { e.favorite = fav; return true; }
    return false;
}
bool GraphLibrary::setRating(int id, double rating) {
    for (GraphEntry& e : entries_)
        if (e.id == id) { e.rating = clampd(rating, 0, 5); return true; }
    return false;
}
void GraphLibrary::noteUse(int id) {
    for (GraphEntry& e : entries_) if (e.id == id) ++e.useCount;
}
std::vector<const GraphEntry*> GraphLibrary::search(std::string_view query) const {
    std::vector<const GraphEntry*> out;
    for (const GraphEntry& e : entries_) {
        bool hit = containsCi(e.graph.name, query) || containsCi(e.category, query);
        for (const std::string& t : e.tags) hit = hit || containsCi(t, query);
        for (const std::string& t : e.graph.tags) hit = hit || containsCi(t, query);
        if (hit) out.push_back(&e);
    }
    return out;
}
std::vector<const GraphEntry*> GraphLibrary::filter(std::string_view category,
                                                    bool favoritesOnly) const {
    std::vector<const GraphEntry*> out;
    for (const GraphEntry& e : entries_)
        if ((category.empty() || e.category == category) && (!favoritesOnly || e.favorite))
            out.push_back(&e);
    return out;
}
std::vector<const GraphEntry*> GraphLibrary::sorted(GraphSort by) const {
    std::vector<const GraphEntry*> out;
    for (const GraphEntry& e : entries_) out.push_back(&e);
    std::sort(out.begin(), out.end(), [&](const GraphEntry* a, const GraphEntry* b) {
        switch (by) {
            case GraphSort::Category:
                return a->category != b->category ? a->category < b->category
                                                  : a->graph.name < b->graph.name;
            case GraphSort::MostUsed: return a->useCount > b->useCount;
            case GraphSort::Rating: return a->rating > b->rating;
            case GraphSort::FavoritesFirst:
                return a->favorite != b->favorite ? a->favorite : a->graph.name < b->graph.name;
            default: return a->graph.name < b->graph.name;
        }
    });
    return out;
}
std::size_t GraphLibrary::merge(const GraphLibrary& other, bool overwrite) {
    std::size_t added = 0;
    for (const GraphEntry& e : other.entries_) {
        if (recallByName(e.graph.name) && !overwrite) continue;
        store(e, overwrite);
        ++added;
    }
    return added;
}
std::vector<Issue> GraphLibrary::validateAll() const {
    std::vector<Issue> issues;
    for (const GraphEntry& e : entries_)
        for (Issue& i : e.graph.validate()) {
            i.message = e.graph.name + ": " + i.message;
            issues.push_back(std::move(i));
        }
    return issues;
}
std::string GraphLibrary::exportText() const {
    std::string s = "FX6LIB 1\n";
    for (const GraphEntry& e : entries_) {
        s += "entry " + quote(e.category) + " " + (e.favorite ? "1" : "0") + " " +
             fmt(e.rating) + " " + std::to_string(e.useCount);
        for (const std::string& t : e.tags) s += " " + quote(t);
        s += "\n" + graphToText(e.graph);
    }
    s += "endlib\n";
    return s;
}
int GraphLibrary::importText(std::string_view text, std::string* error) {
    auto fail = [&](const std::string& msg) { if (error) *error = msg; return -1; };
    const std::vector<std::string> lines = split(std::string(text), '\n');
    if (lines.empty() || tokenize(lines[0]) != std::vector<std::string>{"FX6LIB", "1"})
        return fail("missing FX6LIB 1 header");
    GraphLibrary tmp;
    std::size_t i = 1;
    while (i < lines.size()) {
        const auto tok = tokenize(lines[i]);
        if (tok.empty()) { ++i; continue; }
        if (tok[0] == "endlib") break;
        if (tok[0] != "entry" || tok.size() < 5) return fail("bad entry line: " + lines[i]);
        GraphEntry entry;
        entry.category = tok[1];
        entry.favorite = tok[2] == "1";
        long long uses;
        if (!parseDouble(tok[3], entry.rating) || !parseInt(tok[4], uses))
            return fail("bad entry numbers");
        entry.useCount = static_cast<int>(uses);
        entry.tags.assign(tok.begin() + 5, tok.end());
        ++i;
        std::string graphText;
        bool closed = false;
        while (i < lines.size()) {
            graphText += lines[i] + "\n";
            if (tokenize(lines[i]) == std::vector<std::string>{"end"}) { closed = true; ++i; break; }
            ++i;
        }
        if (!closed) return fail("unterminated graph in library");
        std::string err;
        if (!graphFromText(graphText, entry.graph, &err)) return fail(err);
        tmp.store(std::move(entry), false);
    }
    const int count = static_cast<int>(tmp.entries_.size());
    *this = std::move(tmp);
    return count;
}

namespace {
fx2::Phaser waveformPhaser(std::string name, std::vector<fx2::AttributeTrack> tracks,
                           double hz = 0.25) {
    fx2::Phaser p;
    p.name = std::move(name);
    p.mode = fx2::PhaserMode::Waveform;
    p.tracks = std::move(tracks);
    p.speedHz = hz;
    return p;
}
fx2::AttributeTrack track(AttributeId a, double lo, double hi, double shift = 0,
                          fx2::WaveKind wave = fx2::WaveKind::Sine) {
    fx2::AttributeTrack t;
    t.attribute = a; t.low = lo; t.high = hi; t.phaseShift = shift; t.wave.kind = wave;
    return t;
}
int addOut(Graph& g, int from) {
    const int out = g.addNode(makeNode(NodeKind::Output, "Output"));
    g.connect(from, out);
    return out;
}
Graph auroraGraph() {
    Graph g; g.name = "Aurora Wash"; g.category = "Colour"; g.tags = {"slow", "colour", "wash"};
    Node ph = makeNode(NodeKind::PhaserFx, "Colour wave");
    ph.phaser = waveformPhaser("Aurora", {track(attr::Red, 0.1, 0.9, 0),
                                          track(attr::Green, 0.1, 0.9, 0.33),
                                          track(attr::Blue, 0.1, 0.9, 0.66),
                                          track(attr::Dimmer, 0.6, 1.0)}, 0.08);
    ph.hasPhaser = true;
    const int phId = g.addNode(ph);
    const int hue = g.addNode(makeNode(NodeKind::HueSat, "Hue drift"));
    const int lfo = g.addNode(makeNode(NodeKind::Lfo, "Drift LFO"));
    g.find(lfo)->setParam("rateHz", 0.03);
    g.find(lfo)->setParam("bipolar", 1);
    ModRoute r; r.sourceNode = lfo; r.targetNode = hue; r.param = "hueShift"; r.amount = 60;
    g.addRoute(r);
    g.connect(phId, hue);
    addOut(g, hue);
    return g;
}
Graph bassGraph() {
    Graph g; g.name = "Bass Pulse"; g.category = "Audio"; g.tags = {"audio", "bass", "pulse"};
    Node st = makeNode(NodeKind::Static, "Colour");
    st.values = {{attr::Dimmer, 1}, {attr::Red, 0.9}, {attr::Green, 0.2}, {attr::Blue, 0.6}};
    const int stId = g.addNode(st);
    const int gain = g.addNode(makeNode(NodeKind::GainOffset, "Bass gain"));
    g.find(gain)->setParam("gain", 0.25);
    const int bass = g.addNode(makeNode(NodeKind::AudioBand, "Bass"));
    g.find(bass)->setParam("band", 1);
    g.find(bass)->setParam("smooth", 0.05);
    ModRoute r; r.sourceNode = bass; r.targetNode = gain; r.param = "gain"; r.amount = 1.1;
    r.clampMin = 0; r.clampMax = 1.6;
    g.addRoute(r);
    const int trails = g.addNode(makeNode(NodeKind::Trails, "Afterglow"));
    g.find(trails)->setParam("decay", 0.72);
    g.connect(stId, gain); g.connect(gain, trails);
    addOut(g, trails);
    return g;
}
Graph strobeGraph() {
    Graph g; g.name = "Strobe Chase"; g.category = "Energy"; g.tags = {"fast", "strobe", "chase"};
    const int ramp = g.addNode(makeNode(NodeKind::Ramp, "Chase ramp"));
    g.find(ramp)->setParam("spread", 2);
    g.find(ramp)->setParam("shape", 1);
    const int strobe = g.addNode(makeNode(NodeKind::StrobeGate, "Beat strobe"));
    g.find(strobe)->setParam("beatsPerCycle", 0.5);
    g.find(strobe)->setParam("duty", 0.35);
    const int beat = g.addNode(makeNode(NodeKind::Beat, "Beat"));
    ModRoute r; r.sourceNode = beat; r.targetNode = ramp; r.param = "offset";
    r.amount = -1; r.mode = ModMode::Add;
    g.addRoute(r);
    g.connect(ramp, strobe);
    addOut(g, strobe);
    return g;
}
Graph orbitGraph() {
    Graph g; g.name = "Movement Orbit"; g.category = "Movement"; g.tags = {"movement", "pan", "tilt"};
    Node ph = makeNode(NodeKind::PhaserFx, "Orbit");
    ph.phaser = waveformPhaser("Orbit", {track(attr::Pan, 0.25, 0.75, 0),
                                         track(attr::Tilt, 0.25, 0.75, 0.25),
                                         track(attr::Dimmer, 0.8, 1.0)}, 0.15);
    ph.hasPhaser = true;
    const int phId = g.addNode(ph);
    const int pt = g.addNode(makeNode(NodeKind::PanTilt, "Rotate field"));
    const int lfo = g.addNode(makeNode(NodeKind::Lfo, "Rotation LFO"));
    g.find(lfo)->setParam("rateHz", 0.05);
    g.find(lfo)->setParam("bipolar", 1);
    ModRoute r; r.sourceNode = lfo; r.targetNode = pt; r.param = "rotate"; r.amount = 45;
    g.addRoute(r);
    g.connect(phId, pt);
    addOut(g, pt);
    return g;
}
Graph bitmapGraph() {
    Graph g; g.name = "Bitmap Drift"; g.category = "Bitmap"; g.tags = {"bitmap", "pixel", "drift"};
    Node bmp = makeNode(NodeKind::BitmapFx, "Plasma drift");
    bmp.bitmap = fx3::Bitmap::plasma(24, 16, 3.0, fx3::Palette::ice());
    bmp.setParam("scrollX", 0.25);
    bmp.setParam("rate", 0.1);
    const int bmpId = g.addNode(bmp);
    const int smooth = g.addNode(makeNode(NodeKind::Smooth, "Soften"));
    g.find(smooth)->setParam("time", 0.12);
    g.connect(bmpId, smooth);
    addOut(g, smooth);
    return g;
}
Graph stepGraph() {
    Graph g; g.name = "Step Colour"; g.category = "Colour"; g.tags = {"steps", "colour", "beat"};
    Node st = makeNode(NodeKind::Static, "Base colour");
    st.values = {{attr::Dimmer, 1}, {attr::Red, 1}, {attr::Green, 0.35}, {attr::Blue, 0.1}};
    const int stId = g.addNode(st);
    const int hue = g.addNode(makeNode(NodeKind::HueSat, "Step hue"));
    const int seq = g.addNode(makeNode(NodeKind::StepSeq, "Hue steps"));
    g.find(seq)->list = {0, 0.16, 0.33, 0.5, 0.66, 0.83};
    g.find(seq)->setParam("beatsPerStep", 0.5);
    ModRoute r; r.sourceNode = seq; r.targetNode = hue; r.param = "hueShift";
    r.amount = 360; r.mode = ModMode::Replace;
    g.addRoute(r);
    g.connect(stId, hue);
    addOut(g, hue);
    return g;
}
Graph ambientGraph() {
    Graph g; g.name = "Ambient Breath"; g.category = "Ambient"; g.tags = {"slow", "ambient", "noise"};
    const int noise = g.addNode(makeNode(NodeKind::FrameNoise, "Breath noise"));
    g.find(noise)->setParam("rate", 0.15);
    g.find(noise)->setParam("low", 0.25);
    const int smooth = g.addNode(makeNode(NodeKind::Smooth, "Slow smooth"));
    g.find(smooth)->setParam("time", 0.8);
    const int curve = g.addNode(makeNode(NodeKind::Curve, "Soft curve"));
    g.find(curve)->setParam("gamma", 1.4);
    g.connect(noise, smooth); g.connect(smooth, curve);
    addOut(g, curve);
    return g;
}
} // namespace

GraphLibrary GraphLibrary::factory() {
    GraphLibrary lib;
    for (Graph g : {auroraGraph(), bassGraph(), strobeGraph(), orbitGraph(),
                    bitmapGraph(), stepGraph(), ambientGraph()}) {
        GraphEntry e;
        e.category = g.category;
        e.tags = g.tags;
        e.graph = std::move(g);
        lib.store(std::move(e), false);
    }
    return lib;
}

// ------------------------------------------------------------------ AI hooks
GraphSuggestion suggestGraph(const AiContext6& ctx, const fx2::TeachLog* teach) {
    const std::string intent = lower(ctx.intent);
    auto has = [&](std::initializer_list<const char*> words) {
        for (const char* w : words) if (intent.find(w) != std::string::npos) return true;
        return false;
    };
    GraphSuggestion s;
    double confidence = 0.55;
    if (has({"bass", "audio", "reactive", "kick", "music"})) {
        s.graph = bassGraph(); confidence = 0.85;
        s.rationale = "AudioBand(bass) modulates gain with trails afterglow";
    } else if (has({"strobe", "flash", "fast", "chase", "energy"})) {
        s.graph = strobeGraph(); confidence = 0.82;
        s.rationale = "beat-locked strobe gate over a chase ramp";
    } else if (has({"move", "movement", "orbit", "pan", "tilt", "sweep"})) {
        s.graph = orbitGraph(); confidence = 0.84;
        s.rationale = "pan/tilt phaser with LFO-rotated field";
    } else if (has({"bitmap", "pixel", "image", "video", "matrix"})) {
        s.graph = bitmapGraph(); confidence = 0.8;
        s.rationale = "scrolling bitmap mapped over the rig, smoothed";
        if (ctx.hasPixelGrid) confidence += 0.05;
    } else if (has({"step", "sequence", "colour steps", "color steps"})) {
        s.graph = stepGraph(); confidence = 0.78;
        s.rationale = "step sequencer driving hue in beat divisions";
    } else if (has({"ambient", "slow", "calm", "breath", "soft"})) {
        s.graph = ambientGraph(); confidence = 0.8;
        s.rationale = "slow per-fixture noise, smoothed and curved";
    } else {
        s.graph = auroraGraph();
        s.rationale = "colour wave phaser with hue drift (general wash)";
        if (has({"rainbow", "colour", "color", "wash", "aurora"})) confidence = 0.82;
    }
    // Energy/BPM scaling: faster, hotter shows get faster modulation.
    const double rateScale = clampd(0.5 + ctx.energy, 0.5, 1.8) *
                             clampd(ctx.bpm / 120.0, 0.6, 1.6);
    for (Node& n : s.graph.nodes_) {
        if (n.kind == NodeKind::Lfo) n.setParam("rateHz", n.param("rateHz") * rateScale);
        if (n.kind == NodeKind::PhaserFx) n.setParam("rate", n.param("rate") * rateScale);
    }
    if (teach) confidence += teach->bias();
    s.confidence = clamp01(confidence);
    return s;
}
std::string explainNode(const Node& n) {
    std::string s = n.name + " (" + std::string(nodeKindName(n.kind)) + ")";
    if (!n.enabled) s += " [disabled]";
    if (n.bypass) s += " [bypassed]";
    if (n.kind == NodeKind::PhaserFx && n.hasPhaser)
        s += " embedded phaser '" + n.phaser.name + "'";
    if (n.kind == NodeKind::PhaserFx && !n.hasPhaser) {
        const auto it = n.strings.find("preset");
        s += it == n.strings.end() ? " (no preset)" : " preset '" + it->second + "'";
    }
    if (n.kind == NodeKind::BitmapFx)
        s += " " + std::to_string(n.bitmap.width()) + "x" +
             std::to_string(n.bitmap.height()) + " bitmap";
    if (n.kind == NodeKind::StepSeq)
        s += " " + std::to_string(n.list.size()) + " steps";
    return s;
}
std::string explain(const Graph& g) {
    const GraphAnalysis a = analyze(g);
    std::string s = "Graph '" + g.name + "': " + std::to_string(a.frameNodes) +
                    " frame nodes, " + std::to_string(a.scalarNodes) + " scalar nodes, " +
                    std::to_string(a.connections) + " connections, " +
                    std::to_string(a.routes) + " modulation routes, depth " +
                    std::to_string(a.maxDepth) + ", cost ~" + fmt(a.costUnits) + " units.\n";
    for (const Node& n : g.nodes()) s += "  - " + explainNode(n) + "\n";
    for (const ModRoute& r : g.routes()) {
        const Node* src = g.find(r.sourceNode);
        const Node* tgt = g.find(r.targetNode);
        s += "  route " + (src ? src->name : std::string("?")) + " -> " +
             (tgt ? tgt->name : std::string("?")) + "." + r.param +
             " x" + fmt(r.amount) + "\n";
    }
    for (const std::string& c : a.routeConflicts) s += "  conflict: " + c + "\n";
    if (!a.deadNodes.empty())
        s += "  " + std::to_string(a.deadNodes.size()) + " dead node(s) not reaching Output.\n";
    return s;
}

} // namespace lumen::fx6
