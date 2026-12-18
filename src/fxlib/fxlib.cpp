// LUMEN fxlib (S15.02) — see include/lumen/fxlib/fxlib.hpp. Demo only.
#include "lumen/fxlib/fxlib.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <set>

namespace lumen::fxlib {
namespace {

constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (c == '\n') o += "\\n";
        else if ((unsigned char)c < 0x20) { char b[8]; std::snprintf(b, 8, "\\u%04x", c); o += b; }
        else o += c;
    }
    return o;
}
std::string num(double v) {
    char b[40]; std::snprintf(b, sizeof b, "%.17g", v); return b;
}
double hash01(std::uint64_t seed, std::int64_t step, int fixture) {
    std::uint64_t h = seed * 0x9E3779B97F4A7C15ull
        ^ std::uint64_t(step + 0x9E3779B9ll) * 0xBF58476D1CE4E5B9ull
        ^ std::uint64_t(fixture + 1) * 0x94D049BB133111EBull;
    h ^= h >> 29; h *= 0xBF58476D1CE4E5B9ull; h ^= h >> 32;
    return double(h >> 11) / double(1ull << 53);
}
PortDef S(const char* n) { return {n, PortType::Scalar}; }
PortDef C(const char* n) { return {n, PortType::Color}; }
ParamDef P(const char* n, double d, double lo, double hi, const char* u = "",
           bool integer = false) { return {n, u, d, lo, hi, integer}; }
std::vector<ParamDef> oscParams() {
    return {P("freq", 0.5, 0.01, 20, "Hz"), P("amp", 0.4, 0, 1),
            P("offset", 0.5, -1, 1), P("phaseSpread", 1, -4, 4, "cyc")};
}
Value hsvToRgb(double h, double s, double v) {
    h = h - std::floor(h);
    double c = v * s, x = c * (1 - std::abs(std::fmod(h * 6, 2) - 1)), m = v - c;
    double r = 0, g = 0, b = 0;
    int seg = int(h * 6) % 6;
    if (seg == 0) { r = c; g = x; } else if (seg == 1) { r = x; g = c; }
    else if (seg == 2) { g = c; b = x; } else if (seg == 3) { g = x; b = c; }
    else if (seg == 4) { r = x; b = c; } else { r = c; b = x; }
    return Value::color(r + m, g + m, b + m);
}

std::vector<NodeTypeDef> builtinCatalog() {
    std::vector<NodeTypeDef> v;
    auto add = [&](NodeTypeDef d) { v.push_back(std::move(d)); };
    for (auto [id, name, desc] : {
             std::array<const char*, 3>{"osc.sine", "Sine oscillator", "Smooth sine LFO"},
             {"osc.triangle", "Triangle oscillator", "Linear up/down LFO"},
             {"osc.saw", "Saw oscillator", "Rising ramp LFO"},
             {"osc.square", "Square oscillator", "Pulse LFO with duty"}}) {
        auto params = oscParams();
        if (std::string(id) == "osc.square") params.push_back(P("duty", 0.5, 0.01, 0.99));
        add({id, name, "Oscillators", desc, {}, {S("out")}, params, false});
    }
    add({"noise.white", "White noise", "Noise", "Seeded stepped random",
         {}, {S("out")}, {P("rate", 4, 0.1, 60, "Hz"), P("amp", 0.4, 0, 1),
         P("offset", 0.5, -1, 1), P("seed", 7, 0, 9999, "", true)}, false});
    add({"noise.smooth", "Smooth noise", "Noise", "Interpolated seeded random",
         {}, {S("out")}, {P("rate", 1, 0.05, 20, "Hz"), P("amp", 0.4, 0, 1),
         P("offset", 0.5, -1, 1), P("seed", 7, 0, 9999, "", true)}, false});
    add({"math.constant", "Constant", "Math", "Fixed value", {}, {S("out")},
         {P("value", 0.5, -10, 10)}, false});
    add({"math.add", "Add", "Math", "a + b", {S("a"), S("b")}, {S("out")}, {}, false});
    add({"math.multiply", "Multiply", "Math", "a * b", {S("a"), S("b")}, {S("out")}, {}, false});
    add({"math.mix", "Mix", "Math", "Crossfade a to b", {S("a"), S("b")}, {S("out")},
         {P("amount", 0.5, 0, 1)}, false});
    add({"math.clamp", "Clamp", "Math", "Limit to [min,max]", {S("in")}, {S("out")},
         {P("min", 0, -10, 10), P("max", 1, -10, 10)}, false});
    add({"math.scale", "Scale", "Math", "in * factor", {S("in")}, {S("out")},
         {P("factor", 1, -10, 10)}, false});
    add({"math.quantize", "Quantize", "Math", "Snap to steps", {S("in")}, {S("out")},
         {P("step", 0.25, 0.001, 2)}, false});
    add({"color.rgb", "RGB color", "Color", "Constant RGB", {}, {C("color")},
         {P("r", 1, 0, 1), P("g", 0.4, 0, 1), P("b", 0.1, 0, 1)}, false});
    add({"color.hsv", "HSV color", "Color", "Hue/sat/value + hue shift input",
         {S("hueShift")}, {C("color")},
         {P("hue", 0.58, 0, 1), P("sat", 0.8, 0, 1), P("value", 0.9, 0, 1)}, false});
    add({"color.mix", "Color mix", "Color", "Crossfade two colors",
         {C("a"), C("b")}, {C("color")}, {P("amount", 0.5, 0, 1)}, false});
    add({"color.scale", "Color scale", "Color", "Color * level",
         {C("color"), S("level")}, {C("color")}, {}, false});
    add({"color.split", "Color split", "Color", "Color to R/G/B scalars",
         {C("color")}, {S("r"), S("g"), S("b")}, {}, false});
    add({"env.adsr", "ADSR envelope", "Envelope", "Looping attack/decay/sustain/release",
         {}, {S("out")}, {P("attack", 0.1, 0.001, 10, "s"), P("decay", 0.2, 0.001, 10, "s"),
         P("sustain", 0.6, 0, 1), P("release", 0.3, 0.001, 10, "s"),
         P("period", 2, 0.1, 60, "s")}, false});
    add({"step.sequencer", "Step sequencer", "Step", "Seeded step pattern",
         {}, {S("out")}, {P("rate", 2, 0.1, 30, "Hz"), P("steps", 8, 2, 32, "", true),
         P("base", 0, -1, 1), P("range", 1, 0, 2), P("seed", 3, 0, 9999, "", true)}, false});
    add({"step.gate", "Gate", "Step", "On/off pulse train", {}, {S("out")},
         {P("rate", 2, 0.1, 30, "Hz"), P("duty", 0.5, 0.01, 0.99)}, false});
    add({"audio.level", "Audio level (SIMULATED)", "Audio",
         "SIMULATED band level stub - no audio device", {}, {S("out")},
         {P("band", 0, 0, 3, "", true), P("gain", 1, 0, 2)}, true});
    add({"audio.beat", "Beat pulse (SIMULATED)", "Audio",
         "SIMULATED beat pulse stub - no audio device", {}, {S("out")},
         {P("bpm", 120, 40, 240, "BPM"), P("decay", 6, 0.5, 30)}, true});
    add({"output.dimmer", "Output: dimmer", "Output", "Drive dimmer (virtual)",
         {S("in")}, {}, {}, false});
    add({"output.pan", "Output: pan", "Output", "Drive pan (virtual)",
         {S("in")}, {}, {}, false});
    add({"output.color", "Output: color", "Output", "Drive RGB (virtual)",
         {C("color")}, {}, {}, false});
    return v;
}

// ---- minimal JSON parser (objects/arrays/strings/numbers/bool/null)
struct Json {
    enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
    bool boolean = false;
    double number = 0;
    std::string str;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;
    const Json* get(const char* k) const {
        if (kind != Obj) return nullptr;
        auto it = obj.find(k);
        return it == obj.end() ? nullptr : &it->second;
    }
};
struct Parser {
    const char* p;
    bool ok = true;
    int depth = 0;  // fuzz S38.03: cap nesting (was unbounded recursion)
    void ws() { while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') ++p; }
    Json value() {
        ws(); Json j;
        if (++depth > 200) { ok = false; --depth; return j; }
        struct Guard { int& d; ~Guard() { --d; } } guard{depth};
        if (*p == '{') { ++p; j.kind = Json::Obj; ws();
            if (*p == '}') { ++p; return j; }
            while (ok) { Json k = value();
                if (k.kind != Json::Str) { ok = false; break; }
                ws(); if (*p != ':') { ok = false; break; } ++p;
                j.obj[k.str] = value(); ws();
                if (*p == ',') { ++p; continue; }
                if (*p == '}') { ++p; break; } ok = false; }
        } else if (*p == '[') { ++p; j.kind = Json::Arr; ws();
            if (*p == ']') { ++p; return j; }
            while (ok) { j.arr.push_back(value()); ws();
                if (*p == ',') { ++p; continue; }
                if (*p == ']') { ++p; break; } ok = false; }
        } else if (*p == '"') { ++p; j.kind = Json::Str;
            while (*p && *p != '"') {
                if (*p == '\\') { ++p;
                    if (*p == 'n') j.str += '\n';
                    else if (*p == 't') j.str += '\t';
                    else if (*p == 'u') { j.str += '?'; p += 4; }
                    else j.str += *p;
                    ++p;
                } else j.str += *p++;
            }
            if (*p == '"') ++p; else ok = false;
        } else if (!std::strncmp(p, "true", 4)) { p += 4; j.kind = Json::Bool; j.boolean = true; }
        else if (!std::strncmp(p, "false", 5)) { p += 5; j.kind = Json::Bool; }
        else if (!std::strncmp(p, "null", 4)) { p += 4; }
        else { char* end = nullptr; j.number = std::strtod(p, &end);
            if (end == p) ok = false; else { p = end; j.kind = Json::Num; } }
        return j;
    }
};
} // namespace

const char* portTypeName(PortType t) noexcept {
    return t == PortType::Color ? "color" : "scalar";
}

Library::Library() : catalog_(builtinCatalog()) { resetDemo(); }

const NodeTypeDef* Library::findType(const std::string& id) const {
    for (const auto& d : catalog_) if (d.id == id) return &d;
    return nullptr;
}
const CustomNode* Library::findCustom(const std::string& id) const {
    for (const auto& c : customs_) if (c.id == id) return &c;
    return nullptr;
}
NodeTypeDef Library::typeDefFor(const std::string& typeId, bool& ok) const {
    ok = true;
    if (const auto* d = findType(typeId)) return *d;
    if (typeId.rfind("custom:", 0) == 0) {
        if (const auto* c = findCustom(typeId.substr(7))) {
            NodeTypeDef d{typeId, c->name, "Custom", "User custom node (saved subgraph)",
                          {}, {}, {}, false};
            for (const auto& e : c->inputs) d.inputs.push_back({e.name, e.type});
            for (const auto& e : c->outputs) d.outputs.push_back({e.name, e.type});
            return d;
        }
    }
    ok = false;
    return {};
}
std::vector<std::string> Library::categories() const {
    std::vector<std::string> out;
    for (const auto& d : catalog_)
        if (std::find(out.begin(), out.end(), d.category) == out.end())
            out.push_back(d.category);
    out.push_back("Custom");
    return out;
}
std::vector<NodeTypeDef> Library::search(const std::string& text,
                                         const std::string& category) const {
    std::vector<NodeTypeDef> all = catalog_;
    for (const auto& c : customs_) { bool ok; all.push_back(typeDefFor("custom:" + c.id, ok)); }
    std::string q = lower(text);
    std::vector<NodeTypeDef> out;
    for (const auto& d : all) {
        if (!category.empty() && category != "All" && d.category != category) continue;
        std::string hay = lower(d.id + " " + d.name + " " + d.category + " " + d.description);
        if (q.empty() || hay.find(q) != std::string::npos) out.push_back(d);
    }
    return out;
}

void Library::resetDemo() {
    nodes_.clear(); edges_.clear(); nextId_ = 1; error_.clear();
    auto mk = [&](const char* type) { return instantiate(type); };
    int sine = mk("osc.sine"), clamp = mk("math.clamp"), dim = mk("output.dimmer");
    int hsv = mk("color.hsv"), col = mk("output.color");
    int audio = mk("audio.level"), half = mk("math.constant");
    int mul = mk("math.multiply"), pan = mk("output.pan");
    setParam(half, "value", 0.5);
    connect(sine, 0, clamp, 0); connect(clamp, 0, dim, 0);
    connect(hsv, 0, col, 0);
    connect(audio, 0, mul, 0); connect(half, 0, mul, 1); connect(mul, 0, pan, 0);
}

int Library::instantiate(const std::string& typeId) {
    bool ok; NodeTypeDef def = typeDefFor(typeId, ok);
    if (!ok) { fail("unknown node type: " + typeId); return -1; }
    Instance in;
    in.id = nextId_++; in.typeId = typeId;
    in.name = def.name + " " + std::to_string(in.id);
    for (const auto& p : def.params) in.params[p.name] = p.def;
    in.x = 40 + (in.id % 6) * 150; in.y = 40 + (in.id / 6) * 90;
    nodes_.push_back(in);
    error_.clear();
    return in.id;
}
bool Library::removeInstance(int id) {
    auto it = std::find_if(nodes_.begin(), nodes_.end(),
                           [&](const Instance& n) { return n.id == id; });
    if (it == nodes_.end()) return fail("no such instance");
    nodes_.erase(it);
    edges_.erase(std::remove_if(edges_.begin(), edges_.end(),
        [&](const Edge& e) { return e.from == id || e.to == id; }), edges_.end());
    return true;
}
int Library::duplicateInstance(int id) {
    for (const auto& n : nodes_) if (n.id == id) {
        Instance copy = n; copy.id = nextId_++;
        copy.name = n.name + " copy"; copy.x += 24; copy.y += 24;
        nodes_.push_back(copy);
        return copy.id;
    }
    fail("no such instance");
    return -1;
}
bool Library::renameInstance(int id, std::string name) {
    if (name.empty()) return fail("empty name");
    for (auto& n : nodes_) if (n.id == id) { n.name = std::move(name); return true; }
    return fail("no such instance");
}
bool Library::connect(int from, int fromPort, int to, int toPort) {
    const Instance *a = nullptr, *b = nullptr;
    for (const auto& n : nodes_) {
        if (n.id == from) a = &n;
        if (n.id == to) b = &n;
    }
    if (!a || !b) return fail("no such instance");
    if (from == to) return fail("self-loop rejected");
    bool oka, okb;
    NodeTypeDef da = typeDefFor(a->typeId, oka), db = typeDefFor(b->typeId, okb);
    if (!oka || !okb) return fail("unknown node type");
    if (fromPort < 0 || fromPort >= int(da.outputs.size())
        || toPort < 0 || toPort >= int(db.inputs.size()))
        return fail("port out of range");
    if (da.outputs[fromPort].type != db.inputs[toPort].type)
        return fail(std::string("type mismatch: ") + portTypeName(da.outputs[fromPort].type)
                    + " -> " + portTypeName(db.inputs[toPort].type));
    // cycle check: can `to` reach `from`?
    std::set<int> seen; std::vector<int> stack{to};
    while (!stack.empty()) {
        int cur = stack.back(); stack.pop_back();
        if (cur == from) return fail("cycle rejected");
        if (!seen.insert(cur).second) continue;
        for (const auto& e : edges_) if (e.from == cur) stack.push_back(e.to);
    }
    edges_.erase(std::remove_if(edges_.begin(), edges_.end(),
        [&](const Edge& e) { return e.to == to && e.toPort == toPort; }), edges_.end());
    edges_.push_back({from, fromPort, to, toPort});
    error_.clear();
    return true;
}
bool Library::disconnect(int to, int toPort) {
    size_t before = edges_.size();
    edges_.erase(std::remove_if(edges_.begin(), edges_.end(),
        [&](const Edge& e) { return e.to == to && e.toPort == toPort; }), edges_.end());
    return edges_.size() != before || fail("no edge on that port");
}
bool Library::setParam(int id, const std::string& name, double value) {
    for (auto& n : nodes_) if (n.id == id) {
        bool ok; NodeTypeDef def = typeDefFor(n.typeId, ok);
        if (!ok) return fail("unknown node type");
        for (const auto& p : def.params) if (p.name == name) {
            if (!std::isfinite(value) || value < p.min || value > p.max)
                return fail("param " + name + " out of range");
            if (p.integer && std::floor(value) != value)
                return fail("param " + name + " must be integer");
            n.params[name] = value;
            return true;
        }
        return fail("unknown param: " + name);
    }
    return fail("no such instance");
}

std::string Library::saveAsCustom(const std::string& name, std::vector<int> nodeIds) {
    if (name.empty()) { fail("empty custom name"); return ""; }
    for (const auto& c : customs_) if (c.name == name) {
        fail("custom name already exists: " + name); return "";
    }
    std::set<int> group(nodeIds.begin(), nodeIds.end());
    if (group.empty() || group.size() != nodeIds.size()) {
        fail("empty or duplicate group"); return "";
    }
    CustomNode c;
    c.id = "c" + std::to_string(nextCustom_);
    c.name = name;
    for (int id : nodeIds) {
        auto it = std::find_if(nodes_.begin(), nodes_.end(),
                               [&](const Instance& n) { return n.id == id; });
        if (it == nodes_.end()) { fail("no such instance in group"); return ""; }
        if (it->typeId.rfind("output.", 0) == 0) {
            fail("output nodes cannot be grouped into a custom node"); return "";
        }
        c.nodes.push_back(*it);
    }
    for (const auto& e : edges_)
        if (group.count(e.from) && group.count(e.to)) c.edges.push_back(e);
    for (const auto& n : c.nodes) {
        bool ok; NodeTypeDef def = typeDefFor(n.typeId, ok);
        if (!ok) { fail("unknown node type in group"); return ""; }
        for (int i = 0; i < int(def.inputs.size()); ++i) {
            bool fedInside = false;
            for (const auto& e : c.edges) if (e.to == n.id && e.toPort == i) fedInside = true;
            if (!fedInside)
                c.inputs.push_back({n.name + "." + def.inputs[i].name,
                                    def.inputs[i].type, n.id, i});
        }
        for (int i = 0; i < int(def.outputs.size()); ++i) {
            bool feedsInside = false;
            for (const auto& e : c.edges)
                if (e.from == n.id && e.fromPort == i) feedsInside = true;
            if (!feedsInside)
                c.outputs.push_back({n.name + "." + def.outputs[i].name,
                                     def.outputs[i].type, n.id, i});
        }
    }
    if (c.outputs.empty()) { fail("group has no exposed output"); return ""; }
    ++nextCustom_;
    customs_.push_back(c);
    error_.clear();
    return c.id;
}
bool Library::renameCustom(const std::string& id, std::string name) {
    if (name.empty()) return fail("empty custom name");
    for (const auto& c : customs_) if (c.id != id && c.name == name)
        return fail("custom name already exists: " + name);
    for (auto& c : customs_) if (c.id == id) { c.name = std::move(name); return true; }
    return fail("no such custom node");
}
std::string Library::duplicateCustom(const std::string& id) {
    const CustomNode* src = findCustom(id);
    if (!src) { fail("no such custom node"); return ""; }
    CustomNode copy = *src;
    copy.id = "c" + std::to_string(nextCustom_++);
    std::string base = src->name + " copy";
    copy.name = base;
    for (int i = 2; findCustom(copy.id) || [&] {
             for (const auto& c : customs_) if (c.name == copy.name) return true;
             return false; }(); ++i)
        copy.name = base + " " + std::to_string(i);
    customs_.push_back(copy);
    return copy.id;
}
bool Library::deleteCustom(const std::string& id) {
    if (!findCustom(id)) return fail("no such custom node");
    std::string typeId = "custom:" + id;
    for (const auto& n : nodes_) if (n.typeId == typeId)
        return fail("custom node is instantiated in the graph");
    for (const auto& c : customs_) if (c.id != id)
        for (const auto& n : c.nodes) if (n.typeId == typeId)
            return fail("custom node is used inside " + c.name);
    customs_.erase(std::remove_if(customs_.begin(), customs_.end(),
        [&](const CustomNode& c) { return c.id == id; }), customs_.end());
    return true;
}

// ---- evaluation
namespace {
double param(const Instance& n, const char* name, double def = 0) {
    auto it = n.params.find(name);
    return it == n.params.end() ? def : it->second;
}
} // namespace

EvalResult Library::evaluate(double timeSec, int fixtureIndex, int fixtureCount) const {
    EvalResult result;
    double phase = fixtureCount > 1 ? double(fixtureIndex) / (fixtureCount - 1) : 0;
    // Recursive evaluator as a std::function-free helper via lambda recursion.
    struct Runner {
        const Library& lib;
        double t, phase;
        int fixture, depth = 0;
        std::vector<Value> evalGraph(const std::vector<Instance>& nodes,
                                     const std::vector<Edge>& edges,
                                     const std::map<std::pair<int,int>, Value>& external,
                                     std::map<int, std::vector<Value>>& memo,
                                     int wantId) {
            auto it = memo.find(wantId);
            if (it != memo.end()) return it->second;
            const Instance* inst = nullptr;
            for (const auto& n : nodes) if (n.id == wantId) inst = &n;
            if (!inst || depth > 16) return {};
            bool ok; NodeTypeDef def = lib.typeDefFor(inst->typeId, ok);
            if (!ok) return {};
            std::vector<Value> inputs;
            for (int i = 0; i < int(def.inputs.size()); ++i) {
                Value v; v.type = def.inputs[i].type;
                auto ext = external.find({wantId, i});
                if (ext != external.end()) v = ext->second;
                for (const auto& e : edges) if (e.to == wantId && e.toPort == i) {
                    auto src = evalGraph(nodes, edges, external, memo, e.from);
                    if (e.fromPort < int(src.size())) v = src[e.fromPort];
                }
                inputs.push_back(v);
            }
            auto inS = [&](int i) { return i < int(inputs.size()) ? inputs[i].scalar : 0.0; };
            std::vector<Value> out;
            const std::string& ty = inst->typeId;
            if (ty.rfind("custom:", 0) == 0) {
                const CustomNode* c = lib.findCustom(ty.substr(7));
                if (!c) return {};
                std::map<std::pair<int,int>, Value> subExt;
                for (int i = 0; i < int(c->inputs.size()) && i < int(inputs.size()); ++i)
                    subExt[{c->inputs[i].nodeId, c->inputs[i].port}] = inputs[i];
                std::map<int, std::vector<Value>> subMemo;
                ++depth;
                for (const auto& e : c->outputs) {
                    auto vals = evalGraph(c->nodes, c->edges, subExt, subMemo, e.nodeId);
                    out.push_back(e.port < int(vals.size()) ? vals[e.port]
                                                            : Value::of(0));
                }
                --depth;
            } else if (ty.rfind("osc.", 0) == 0) {
                double ph = param(*inst, "freq") * t
                          + param(*inst, "phaseSpread") * phase;
                double f = ph - std::floor(ph), wave = 0;
                if (ty == "osc.sine") wave = std::sin(2 * kPi * ph);
                else if (ty == "osc.triangle")
                    wave = f < 0.25 ? 4 * f : f < 0.75 ? 2 - 4 * f : 4 * f - 4;
                else if (ty == "osc.saw") wave = 2 * f - 1;
                else wave = f < param(*inst, "duty", 0.5) ? 1 : -1;
                out = {Value::of(param(*inst, "offset") + param(*inst, "amp") * wave)};
            } else if (ty.rfind("noise.", 0) == 0) {
                double rate = param(*inst, "rate", 1);
                auto seed = std::uint64_t(param(*inst, "seed", 7));
                double pos = rate * t;
                double v;
                if (ty == "noise.white") {
                    v = hash01(seed, std::int64_t(std::floor(pos)), fixture) * 2 - 1;
                } else {
                    double i0 = std::floor(pos), fr = pos - i0;
                    double sm = fr * fr * (3 - 2 * fr);
                    double a = hash01(seed, std::int64_t(i0), fixture) * 2 - 1;
                    double b = hash01(seed, std::int64_t(i0) + 1, fixture) * 2 - 1;
                    v = a + (b - a) * sm;
                }
                out = {Value::of(param(*inst, "offset") + param(*inst, "amp") * v)};
            } else if (ty == "math.constant") out = {Value::of(param(*inst, "value"))};
            else if (ty == "math.add") out = {Value::of(inS(0) + inS(1))};
            else if (ty == "math.multiply") out = {Value::of(inS(0) * inS(1))};
            else if (ty == "math.mix") {
                double a = param(*inst, "amount", 0.5);
                out = {Value::of(inS(0) * (1 - a) + inS(1) * a)};
            } else if (ty == "math.clamp")
                out = {Value::of(std::clamp(inS(0), param(*inst, "min"),
                                             std::max(param(*inst, "min"),
                                                      param(*inst, "max"))))};
            else if (ty == "math.scale") out = {Value::of(inS(0) * param(*inst, "factor", 1))};
            else if (ty == "math.quantize") {
                double step = param(*inst, "step", 0.25);
                out = {Value::of(step > 0 ? std::round(inS(0) / step) * step : inS(0))};
            } else if (ty == "color.rgb")
                out = {Value::color(param(*inst, "r"), param(*inst, "g"), param(*inst, "b"))};
            else if (ty == "color.hsv")
                out = {hsvToRgb(param(*inst, "hue") + inS(0), param(*inst, "sat"),
                                param(*inst, "value"))};
            else if (ty == "color.mix") {
                double a = param(*inst, "amount", 0.5);
                Value c; c.type = PortType::Color;
                for (int i = 0; i < 3; ++i)
                    c.rgb[i] = inputs[0].rgb[i] * (1 - a) + inputs[1].rgb[i] * a;
                out = {c};
            } else if (ty == "color.scale") {
                Value c = inputs[0];
                for (double& ch : c.rgb) ch *= inS(1);
                out = {c};
            } else if (ty == "color.split")
                out = {Value::of(inputs[0].rgb[0]), Value::of(inputs[0].rgb[1]),
                       Value::of(inputs[0].rgb[2])};
            else if (ty == "env.adsr") {
                double period = param(*inst, "period", 2);
                double ph = std::fmod(t, period); if (ph < 0) ph += period;
                double a = param(*inst, "attack"), d = param(*inst, "decay");
                double s = param(*inst, "sustain"), r = param(*inst, "release");
                double v;
                if (ph < a) v = ph / a;
                else if (ph < a + d) v = 1 - (1 - s) * (ph - a) / d;
                else if (ph < period - r) v = s;
                else v = s * std::max(0.0, (period - ph) / r);
                out = {Value::of(v)};
            } else if (ty == "step.sequencer") {
                int steps = int(param(*inst, "steps", 8));
                auto idx = std::int64_t(std::floor(param(*inst, "rate") * t));
                double h = hash01(std::uint64_t(param(*inst, "seed", 3)),
                                  ((idx % steps) + steps) % steps, 0);
                out = {Value::of(param(*inst, "base") + param(*inst, "range") * h)};
            } else if (ty == "step.gate") {
                double ph = param(*inst, "rate") * t;
                out = {Value::of(ph - std::floor(ph) < param(*inst, "duty", 0.5) ? 1 : 0)};
            } else if (ty == "audio.level") {  // SIMULATED stub
                double band = param(*inst, "band");
                double v = 0.5 + 0.5 * std::sin(2 * kPi * (0.9 + 0.7 * band) * t + band);
                out = {Value::of(param(*inst, "gain", 1) * v)};
            } else if (ty == "audio.beat") {  // SIMULATED stub
                double ph = t * param(*inst, "bpm", 120) / 60;
                out = {Value::of(std::exp(-(ph - std::floor(ph))
                                          * param(*inst, "decay", 6)))};
            } else if (ty.rfind("output.", 0) == 0) {
                out = inputs.empty() ? std::vector<Value>{} : std::vector<Value>{inputs[0]};
            }
            memo[wantId] = out;
            return out;
        }
    };
    Runner runner{*this, timeSec, phase, fixtureIndex, 0};
    std::map<int, std::vector<Value>> memo;
    for (const auto& n : nodes_) {
        auto vals = runner.evalGraph(nodes_, edges_, {}, memo, n.id);
        if (!vals.empty()) result.nodeValues[n.id] = vals[0];
        if (n.typeId == "output.dimmer" && !vals.empty()) {
            result.dimmer = clamp01(vals[0].scalar); result.hasDimmer = true;
        }
        if (n.typeId == "output.color" && !vals.empty()) {
            for (int i = 0; i < 3; ++i) result.rgb[i] = clamp01(vals[0].rgb[i]);
            result.hasColor = true;
        }
    }
    return result;
}

// ---- JSON persistence
namespace {
std::string instanceJson(const Instance& n) {
    std::string s = "{\"id\":" + std::to_string(n.id) + ",\"type\":\"" + esc(n.typeId)
        + "\",\"name\":\"" + esc(n.name) + "\",\"x\":" + num(n.x) + ",\"y\":" + num(n.y)
        + ",\"params\":{";
    bool first = true;
    for (const auto& [k, v] : n.params) {
        if (!first) s += ",";
        first = false;
        s += "\"" + esc(k) + "\":" + num(v);
    }
    return s + "}}";
}
std::string edgesJson(const std::vector<Edge>& edges) {
    std::string s = "[";
    bool first = true;
    for (const auto& e : edges) {
        if (!first) s += ",";
        first = false;
        s += "{\"from\":" + std::to_string(e.from) + ",\"fromPort\":"
           + std::to_string(e.fromPort) + ",\"to\":" + std::to_string(e.to)
           + ",\"toPort\":" + std::to_string(e.toPort) + "}";
    }
    return s + "]";
}
std::string nodesJson(const std::vector<Instance>& nodes) {
    std::string s = "[";
    bool first = true;
    for (const auto& n : nodes) {
        if (!first) s += ",";
        first = false;
        s += instanceJson(n);
    }
    return s + "]";
}
} // namespace

std::string Library::saveJson() const {
    std::string s = "{\"format\":\"lumen-fxlib\",\"version\":1,\"customs\":[";
    bool first = true;
    for (const auto& c : customs_) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":\"" + esc(c.id) + "\",\"name\":\"" + esc(c.name)
           + "\",\"nodes\":" + nodesJson(c.nodes) + ",\"edges\":" + edgesJson(c.edges)
           + ",\"inputs\":[";
        bool f2 = true;
        for (const auto& e : c.inputs) {
            if (!f2) s += ",";
            f2 = false;
            s += "{\"name\":\"" + esc(e.name) + "\",\"type\":\"" + portTypeName(e.type)
               + "\",\"node\":" + std::to_string(e.nodeId) + ",\"port\":"
               + std::to_string(e.port) + "}";
        }
        s += "],\"outputs\":[";
        f2 = true;
        for (const auto& e : c.outputs) {
            if (!f2) s += ",";
            f2 = false;
            s += "{\"name\":\"" + esc(e.name) + "\",\"type\":\"" + portTypeName(e.type)
               + "\",\"node\":" + std::to_string(e.nodeId) + ",\"port\":"
               + std::to_string(e.port) + "}";
        }
        s += "]}";
    }
    s += "],\"graph\":{\"nodes\":" + nodesJson(nodes_)
       + ",\"edges\":" + edgesJson(edges_) + "}}";
    return s;
}

bool Library::loadJson(const std::string& text) {
    Parser parser{text.c_str()};
    Json root = parser.value();
    parser.ws();
    if (!parser.ok || *parser.p != '\0' || root.kind != Json::Obj)
        return fail("invalid JSON");
    const Json* format = root.get("format");
    const Json* version = root.get("version");
    if (!format || format->str != "lumen-fxlib") return fail("not a lumen-fxlib file");
    if (!version || version->kind != Json::Num || version->number != 1)
        return fail("unsupported fxlib version");
    const Json* customsJ = root.get("customs");
    const Json* graphJ = root.get("graph");
    if (!customsJ || customsJ->kind != Json::Arr || !graphJ || graphJ->kind != Json::Obj)
        return fail("missing customs/graph");

    // Build into a scratch library: any failure leaves *this untouched.
    Library scratch;
    scratch.customs_.clear(); scratch.nodes_.clear(); scratch.edges_.clear();
    scratch.nextId_ = 1; scratch.nextCustom_ = 1;

    // Fuzz S38.03: every JSON number -> int cast validated first.
    auto jsonInt = [](const Json* v, int& out) {
        if (!v || v->kind != Json::Num || !std::isfinite(v->number) ||
            v->number < -1000000.0 || v->number > 1000000.0 ||
            std::floor(v->number) != v->number)
            return false;
        out = static_cast<int>(v->number);
        return true;
    };
    auto parseNodes = [&](const Json* arr, std::vector<Instance>& out,
                          std::string& err) {
        if (!arr || arr->kind != Json::Arr) { err = "nodes must be an array"; return false; }
        std::set<int> ids;
        for (const auto& jn : arr->arr) {
            const Json *id = jn.get("id"), *type = jn.get("type"), *name = jn.get("name");
            if (!id || id->kind != Json::Num || !type || type->kind != Json::Str
                || !name || name->kind != Json::Str || name->str.empty()) {
                err = "bad node entry"; return false;
            }
            Instance in;
            if (!jsonInt(id, in.id)) { err = "duplicate/invalid node id"; return false; }
            in.typeId = type->str; in.name = name->str;
            if (in.id <= 0 || !ids.insert(in.id).second) {
                err = "duplicate/invalid node id"; return false;
            }
            bool ok; NodeTypeDef def = scratch.typeDefFor(in.typeId, ok);
            if (!ok) { err = "unknown node type: " + in.typeId; return false; }
            for (const auto& p : def.params) in.params[p.name] = p.def;
            if (const Json* params = jn.get("params")) {
                if (params->kind != Json::Obj) { err = "params must be an object"; return false; }
                for (const auto& [k, v] : params->obj) {
                    const ParamDef* pd = nullptr;
                    for (const auto& p : def.params) if (p.name == k) pd = &p;
                    if (!pd) { err = "unknown param: " + k; return false; }
                    if (v.kind != Json::Num || !std::isfinite(v.number)
                        || v.number < pd->min || v.number > pd->max
                        || (pd->integer && std::floor(v.number) != v.number)) {
                        err = "param out of range: " + k; return false;
                    }
                    in.params[k] = v.number;
                }
            }
            if (const Json* x = jn.get("x")) in.x = x->number;
            if (const Json* y = jn.get("y")) in.y = y->number;
            out.push_back(in);
        }
        return true;
    };
    auto validateEdges = [&](const std::vector<Instance>& nodes,
                             const Json* arr, std::vector<Edge>& out,
                             std::string& err) {
        if (!arr || arr->kind != Json::Arr) { err = "edges must be an array"; return false; }
        std::set<std::pair<int,int>> usedInputs;
        for (const auto& je : arr->arr) {
            const Json *f = je.get("from"), *fp = je.get("fromPort");
            const Json *t = je.get("to"), *tp = je.get("toPort");
            Edge e;
            if (!jsonInt(f, e.from) || !jsonInt(fp, e.fromPort) ||
                !jsonInt(t, e.to) || !jsonInt(tp, e.toPort)) {
                err = "bad edge entry"; return false;
            }
            const Instance *a = nullptr, *b = nullptr;
            for (const auto& n : nodes) {
                if (n.id == e.from) a = &n;
                if (n.id == e.to) b = &n;
            }
            if (!a || !b || e.from == e.to) { err = "dangling/self edge"; return false; }
            bool oka, okb;
            NodeTypeDef da = scratch.typeDefFor(a->typeId, oka);
            NodeTypeDef db = scratch.typeDefFor(b->typeId, okb);
            if (!oka || !okb || e.fromPort < 0 || e.fromPort >= int(da.outputs.size())
                || e.toPort < 0 || e.toPort >= int(db.inputs.size())) {
                err = "edge port out of range"; return false;
            }
            if (da.outputs[e.fromPort].type != db.inputs[e.toPort].type) {
                err = "edge type mismatch"; return false;
            }
            if (!usedInputs.insert({e.to, e.toPort}).second) {
                err = "duplicate edge on input port"; return false;
            }
            out.push_back(e);
        }
        // cycle check (Kahn)
        std::map<int,int> indeg;
        for (const auto& n : nodes) indeg[n.id] = 0;
        for (const auto& e : out) indeg[e.to]++;
        std::vector<int> queue;
        for (const auto& [id, d] : indeg) if (d == 0) queue.push_back(id);
        size_t done = 0;
        while (!queue.empty()) {
            int cur = queue.back(); queue.pop_back(); ++done;
            for (const auto& e : out) if (e.from == cur && --indeg[e.to] == 0)
                queue.push_back(e.to);
        }
        if (done != nodes.size()) { err = "graph cycle"; return false; }
        return true;
    };

    std::string err;
    std::set<std::string> customIds, customNames;
    // Two passes so customs may reference customs defined later in file:
    // pass 1 registers ids/names with empty bodies, pass 2 fills them.
    for (const auto& jc : customsJ->arr) {
        const Json *id = jc.get("id"), *name = jc.get("name");
        if (!id || id->kind != Json::Str || id->str.empty()
            || !name || name->kind != Json::Str || name->str.empty()
            || !customIds.insert(id->str).second
            || !customNames.insert(name->str).second)
            return fail("bad/duplicate custom id or name");
        scratch.customs_.push_back({id->str, name->str, {}, {}, {}, {}});
    }
    for (size_t i = 0; i < customsJ->arr.size(); ++i) {
        const Json& jc = customsJ->arr[i];
        CustomNode& c = scratch.customs_[i];
        if (!parseNodes(jc.get("nodes"), c.nodes, err)) return fail(err);
        if (c.nodes.empty()) return fail("custom node with empty subgraph");
        for (const auto& n : c.nodes)
            if (n.typeId == "custom:" + c.id)
                return fail("custom node references itself");
        if (!validateEdges(c.nodes, jc.get("edges"), c.edges, err)) return fail(err);
        auto parseExposed = [&](const char* key, bool isInput,
                                std::vector<ExposedPort>& out) {
            const Json* arr = jc.get(key);
            if (!arr || arr->kind != Json::Arr) { err = "exposed ports missing"; return false; }
            for (const auto& je : arr->arr) {
                const Json *nm = je.get("name"), *ty = je.get("type");
                const Json *nd = je.get("node"), *pt = je.get("port");
                if (!nm || !ty || !nd || !pt) { err = "bad exposed port"; return false; }
                ExposedPort e;
                e.name = nm->str;
                e.type = ty->str == "color" ? PortType::Color : PortType::Scalar;
                if (ty->str != "color" && ty->str != "scalar") {
                    err = "bad exposed port type"; return false;
                }
                if (!jsonInt(nd, e.nodeId) || !jsonInt(pt, e.port)) {
                    err = "bad exposed port"; return false;
                }
                const Instance* inst = nullptr;
                for (const auto& n : c.nodes) if (n.id == e.nodeId) inst = &n;
                if (!inst) { err = "exposed port node missing"; return false; }
                bool ok; NodeTypeDef def = scratch.typeDefFor(inst->typeId, ok);
                const auto& ports = isInput ? def.inputs : def.outputs;
                if (!ok || e.port < 0 || e.port >= int(ports.size())
                    || ports[e.port].type != e.type) {
                    err = "exposed port mismatch"; return false;
                }
                out.push_back(e);
            }
            return true;
        };
        if (!parseExposed("inputs", true, c.inputs)) return fail(err);
        if (!parseExposed("outputs", false, c.outputs)) return fail(err);
        if (c.outputs.empty()) return fail("custom node without outputs");
    }
    // Custom-reference cycle check.
    {
        std::map<std::string, std::vector<std::string>> refs;
        for (const auto& c : scratch.customs_)
            for (const auto& n : c.nodes)
                if (n.typeId.rfind("custom:", 0) == 0)
                    refs[c.id].push_back(n.typeId.substr(7));
        std::set<std::string> state;  // DFS colours via recursion lambda
        std::function<bool(const std::string&, std::set<std::string>&)> dfs =
            [&](const std::string& id, std::set<std::string>& stack) {
                if (stack.count(id)) return false;
                if (state.count(id)) return true;
                stack.insert(id);
                for (const auto& r : refs[id]) if (!dfs(r, stack)) return false;
                stack.erase(id); state.insert(id);
                return true;
            };
        for (const auto& c : scratch.customs_) {
            std::set<std::string> stack;
            if (!dfs(c.id, stack)) return fail("custom node reference cycle");
        }
    }
    if (!parseNodes(graphJ->get("nodes"), scratch.nodes_, err)) return fail(err);
    if (!validateEdges(scratch.nodes_, graphJ->get("edges"), scratch.edges_, err))
        return fail(err);
    for (const auto& n : scratch.nodes_)
        scratch.nextId_ = std::max(scratch.nextId_, n.id + 1);
    for (const auto& c : scratch.customs_) {
        // keep future custom ids collision-free
        if (c.id.size() > 1 && c.id[0] == 'c')
            scratch.nextCustom_ = std::max(scratch.nextCustom_,
                                           std::atoi(c.id.c_str() + 1) + 1);
    }
    customs_ = std::move(scratch.customs_);
    nodes_ = std::move(scratch.nodes_);
    edges_ = std::move(scratch.edges_);
    nextId_ = scratch.nextId_;
    nextCustom_ = scratch.nextCustom_;
    error_.clear();
    return true;
}

namespace {
std::string typeDefJson(const NodeTypeDef& d) {
    std::string s = "{\"id\":\"" + esc(d.id) + "\",\"name\":\"" + esc(d.name)
        + "\",\"category\":\"" + esc(d.category) + "\",\"description\":\""
        + esc(d.description) + "\",\"simulated\":" + (d.simulated ? "true" : "false")
        + ",\"inputs\":[";
    bool first = true;
    for (const auto& p : d.inputs) {
        if (!first) s += ",";
        first = false;
        s += "{\"name\":\"" + esc(p.name) + "\",\"type\":\"" + portTypeName(p.type) + "\"}";
    }
    s += "],\"outputs\":[";
    first = true;
    for (const auto& p : d.outputs) {
        if (!first) s += ",";
        first = false;
        s += "{\"name\":\"" + esc(p.name) + "\",\"type\":\"" + portTypeName(p.type) + "\"}";
    }
    s += "],\"params\":[";
    first = true;
    for (const auto& p : d.params) {
        if (!first) s += ",";
        first = false;
        s += "{\"name\":\"" + esc(p.name) + "\",\"unit\":\"" + esc(p.unit)
           + "\",\"default\":" + num(p.def) + ",\"min\":" + num(p.min)
           + ",\"max\":" + num(p.max) + ",\"integer\":"
           + (p.integer ? "true" : "false") + "}";
    }
    return s + "]}";
}
} // namespace

std::string Library::searchJson(const std::string& text,
                                const std::string& category) const {
    std::string s = "[";
    bool first = true;
    for (const auto& d : search(text, category)) {
        if (!first) s += ",";
        first = false;
        s += typeDefJson(d);
    }
    return s + "]";
}

std::string Library::stateJson() const {
    EvalResult ev = evaluate(0.5, 0, 16);
    std::string s = "{\"catalog\":[";
    bool first = true;
    for (const auto& d : catalog_) {
        if (!first) s += ",";
        first = false;
        s += typeDefJson(d);
    }
    s += "],\"categories\":[";
    first = true;
    for (const auto& c : categories()) {
        if (!first) s += ",";
        first = false;
        s += "\"" + esc(c) + "\"";
    }
    s += "],\"customs\":[";
    first = true;
    for (const auto& c : customs_) {
        if (!first) s += ",";
        first = false;
        bool ok;
        s += "{\"id\":\"" + esc(c.id) + "\",\"name\":\"" + esc(c.name)
           + "\",\"nodeCount\":" + std::to_string(c.nodes.size())
           + ",\"def\":" + typeDefJson(typeDefFor("custom:" + c.id, ok)) + "}";
    }
    s += "],\"graph\":{\"nodes\":" + nodesJson(nodes_)
       + ",\"edges\":" + edgesJson(edges_) + "}"
       + ",\"eval\":{\"t\":0.5,\"dimmer\":" + num(ev.dimmer)
       + ",\"rgb\":[" + num(ev.rgb[0]) + "," + num(ev.rgb[1]) + "," + num(ev.rgb[2])
       + "],\"hasDimmer\":" + (ev.hasDimmer ? "true" : "false")
       + ",\"hasColor\":" + (ev.hasColor ? "true" : "false") + "}"
       + ",\"error\":\"" + esc(error_) + "\"}";
    return s;
}

} // namespace lumen::fxlib

// ------------------------------------------------------------- C ABI
namespace {
using lumen::fxlib::Library;
Library* asLib(void* p) { return static_cast<Library*>(p); }
int writeStr(const std::string& s, char* buf, int cap) {
    if (!buf || cap <= 0) return 0;
    int n = int(std::min<size_t>(s.size(), size_t(cap - 1)));
    std::memcpy(buf, s.data(), n);
    buf[n] = '\0';
    return n;
}
} // namespace

extern "C" {
void* lumen_fxlib_create_demo() { return new Library(); }
void lumen_fxlib_destroy(void* lib) { delete asLib(lib); }
int lumen_fxlib_state_json(void* lib, char* buf, int cap) {
    return lib ? writeStr(asLib(lib)->stateJson(), buf, cap) : 0;
}
int lumen_fxlib_search_json(void* lib, const char* text, const char* category,
                            char* buf, int cap) {
    if (!lib) return 0;
    return writeStr(asLib(lib)->searchJson(text ? text : "", category ? category : ""),
                    buf, cap);
}
int lumen_fxlib_instantiate(void* lib, const char* type_id) {
    return lib && type_id ? asLib(lib)->instantiate(type_id) : -1;
}
int lumen_fxlib_remove_instance(void* lib, int id) {
    return lib && asLib(lib)->removeInstance(id) ? 1 : 0;
}
int lumen_fxlib_connect(void* lib, int from, int from_port, int to, int to_port) {
    return lib && asLib(lib)->connect(from, from_port, to, to_port) ? 1 : 0;
}
int lumen_fxlib_set_param(void* lib, int id, const char* name, double value) {
    return lib && name && asLib(lib)->setParam(id, name, value) ? 1 : 0;
}
int lumen_fxlib_save_as_custom_demo(void* lib, const char* name) {
    if (!lib || !name) return 0;
    Library* l = asLib(lib);
    std::vector<int> group;
    for (const auto& n : l->graphNodes())
        if (n.typeId == "osc.sine" || n.typeId == "math.clamp") group.push_back(n.id);
    return l->saveAsCustom(name, group).empty() ? 0 : 1;
}
int lumen_fxlib_rename_custom(void* lib, const char* id, const char* name) {
    return lib && id && name && asLib(lib)->renameCustom(id, name) ? 1 : 0;
}
int lumen_fxlib_duplicate_custom(void* lib, const char* id, char* buf, int cap) {
    if (!lib || !id) return 0;
    std::string nid = asLib(lib)->duplicateCustom(id);
    if (nid.empty()) return 0;
    writeStr(nid, buf, cap);
    return 1;
}
int lumen_fxlib_delete_custom(void* lib, const char* id) {
    return lib && id && asLib(lib)->deleteCustom(id) ? 1 : 0;
}
int lumen_fxlib_save_json(void* lib, char* buf, int cap) {
    return lib ? writeStr(asLib(lib)->saveJson(), buf, cap) : 0;
}
int lumen_fxlib_load_json(void* lib, const char* text) {
    return lib && text && asLib(lib)->loadJson(text) ? 1 : 0;
}
int lumen_fxlib_reset_demo(void* lib) {
    if (!lib) return 0;
    asLib(lib)->resetDemo();
    return 1;
}
int lumen_fxlib_last_error(void* lib, char* buf, int cap) {
    return lib ? writeStr(asLib(lib)->lastError(), buf, cap) : 0;
}
} // extern "C"
