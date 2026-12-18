#include "lumen/modules/fx_creator.hpp"
#include "lumen/core/json.hpp"
#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::modules {
namespace json = lumen::core::json;

const char* toString(PortType t) {
    switch (t) {
        case PortType::Scalar: return "scalar"; case PortType::Color: return "color";
        case PortType::Vec3: return "vec3"; case PortType::Bool: return "bool";
    } return "scalar";
}
PortType fxValueType(const FxValue& v) {
    if (std::holds_alternative<ColorRgb>(v)) return PortType::Color;
    if (std::holds_alternative<Vec3>(v)) return PortType::Vec3;
    if (std::holds_alternative<bool>(v)) return PortType::Bool;
    return PortType::Scalar;
}
FxValue fxDefault(PortType t) {
    switch (t) {
        case PortType::Color: return ColorRgb{};
        case PortType::Vec3: return Vec3{};
        case PortType::Bool: return false;
        case PortType::Scalar: return 0.0;
    } return 0.0;
}

const char* toString(FxNodeKind k) {
    switch (k) {
        case FxNodeKind::Constant: return "constant"; case FxNodeKind::Time: return "time";
        case FxNodeKind::Sine: return "sine"; case FxNodeKind::Cosine: return "cosine";
        case FxNodeKind::Triangle: return "triangle"; case FxNodeKind::Square: return "square";
        case FxNodeKind::Noise: return "noise"; case FxNodeKind::Add: return "add";
        case FxNodeKind::Multiply: return "multiply"; case FxNodeKind::Subtract: return "subtract";
        case FxNodeKind::Divide: return "divide"; case FxNodeKind::Min: return "min";
        case FxNodeKind::Max: return "max"; case FxNodeKind::Clamp: return "clamp";
        case FxNodeKind::Lerp: return "lerp"; case FxNodeKind::Abs: return "abs";
        case FxNodeKind::Pow: return "pow"; case FxNodeKind::ColorConstant: return "color-constant";
        case FxNodeKind::ColorMix: return "color-mix"; case FxNodeKind::HsvToRgb: return "hsv-to-rgb";
        case FxNodeKind::ScaleColor: return "scale-color"; case FxNodeKind::Vec3Constant: return "vec3-constant";
        case FxNodeKind::SplitVec3: return "split-vec3"; case FxNodeKind::MakeVec3: return "make-vec3";
        case FxNodeKind::GreaterThan: return "greater-than"; case FxNodeKind::Select: return "select";
        case FxNodeKind::Output: return "output";
    } return "constant";
}
std::optional<FxNodeKind> fxNodeKindFromString(const std::string& s) {
    for (int i = 0; i <= static_cast<int>(FxNodeKind::Output); ++i) {
        auto k = static_cast<FxNodeKind>(i);
        if (s == toString(k)) return k;
    }
    return std::nullopt;
}

NodeSignature fxSignature(FxNodeKind k) {
    auto S = PortType::Scalar, C = PortType::Color, V = PortType::Vec3, B = PortType::Bool;
    switch (k) {
        case FxNodeKind::Constant: case FxNodeKind::Time: case FxNodeKind::Sine:
        case FxNodeKind::Cosine: case FxNodeKind::Triangle: case FxNodeKind::Square:
        case FxNodeKind::Noise:
            return {{}, {{"out", S}}};
        case FxNodeKind::Add: case FxNodeKind::Multiply: case FxNodeKind::Subtract:
        case FxNodeKind::Divide: case FxNodeKind::Min: case FxNodeKind::Max:
        case FxNodeKind::Pow:
            return {{{"a", S}, {"b", S}}, {{"out", S}}};
        case FxNodeKind::Clamp: return {{{"in", S}}, {{"out", S}}};
        case FxNodeKind::Lerp: return {{{"a", S}, {"b", S}, {"t", S}}, {{"out", S}}};
        case FxNodeKind::Abs: return {{{"in", S}}, {{"out", S}}};
        case FxNodeKind::ColorConstant: return {{}, {{"out", C}}};
        case FxNodeKind::ColorMix: return {{{"a", C}, {"b", C}, {"t", S}}, {{"out", C}}};
        case FxNodeKind::HsvToRgb: return {{{"h", S}, {"s", S}, {"v", S}}, {{"out", C}}};
        case FxNodeKind::ScaleColor: return {{{"color", C}, {"scale", S}}, {{"out", C}}};
        case FxNodeKind::Vec3Constant: return {{}, {{"out", V}}};
        case FxNodeKind::SplitVec3: return {{{"in", V}}, {{"x", S}, {"y", S}, {"z", S}}};
        case FxNodeKind::MakeVec3: return {{{"x", S}, {"y", S}, {"z", S}}, {{"out", V}}};
        case FxNodeKind::GreaterThan: return {{{"a", S}, {"b", S}}, {{"out", B}}};
        case FxNodeKind::Select: return {{{"cond", B}, {"a", S}, {"b", S}}, {{"out", S}}};
        case FxNodeKind::Output: return {{{"in", S}}, {}}; // type overridden by param "type"
    }
    return {};
}

const FxNode* FxGraph::node(const std::string& id) const {
    for (auto& n : nodes) if (n.id == id) return &n;
    return nullptr;
}

namespace {
PortType outputInputType(const FxNode& n) {
    auto it = n.params.find("type");
    if (it != n.params.end() && std::holds_alternative<double>(it->second))
        return static_cast<PortType>(std::clamp(static_cast<int>(std::get<double>(it->second)), 0, 3));
    return PortType::Scalar;
}
const PortDef* findPort(const std::vector<PortDef>& ports, const std::string& name) {
    for (auto& p : ports) if (p.name == name) return &p;
    return nullptr;
}
} // namespace

FxValidation FxCompiler::validate(const FxGraph& g) {
    FxValidation v;
    std::set<std::string> ids;
    for (auto& n : g.nodes) {
        if (n.id.empty()) v.errors.push_back("node with empty id");
        else if (!ids.insert(n.id).second) v.errors.push_back("duplicate node id: " + n.id);
        if (n.kind == FxNodeKind::Output) {
            auto it = n.params.find("channel");
            (void)it; // channel name is the node id by convention
        }
    }
    std::set<std::pair<std::string, std::string>> drivenInputs;
    for (auto& l : g.links) {
        const FxNode* from = g.node(l.fromNode);
        const FxNode* to = g.node(l.toNode);
        if (!from) { v.errors.push_back("link from missing node: " + l.fromNode); continue; }
        if (!to) { v.errors.push_back("link to missing node: " + l.toNode); continue; }
        auto fromSig = fxSignature(from->kind), toSig = fxSignature(to->kind);
        const PortDef* fp = findPort(fromSig.outputs, l.fromPort);
        const PortDef* tp = findPort(toSig.inputs, l.toPort);
        if (!fp) v.errors.push_back("node " + l.fromNode + " has no output port " + l.fromPort);
        if (!tp) v.errors.push_back("node " + l.toNode + " has no input port " + l.toPort);
        if (fp && tp) {
            PortType expected = (to->kind == FxNodeKind::Output) ? outputInputType(*to) : tp->type;
            if (fp->type != expected)
                v.errors.push_back("type mismatch " + l.fromNode + "." + l.fromPort + " (" +
                                   toString(fp->type) + ") -> " + l.toNode + "." + l.toPort +
                                   " (" + toString(expected) + ")");
        }
        if (!drivenInputs.insert({l.toNode, l.toPort}).second)
            v.errors.push_back("input driven twice: " + l.toNode + "." + l.toPort);
    }
    std::vector<std::string> cycle;
    if (hasCycle(g, &cycle)) {
        std::string msg = "cycle detected involving:";
        for (auto& c : cycle) msg += " " + c;
        v.errors.push_back(msg);
    }
    v.ok = v.errors.empty();
    return v;
}

bool FxCompiler::hasCycle(const FxGraph& g, std::vector<std::string>* cycleNodes) {
    // Kahn: nodes not removed are in/behind a cycle.
    std::map<std::string, int> indeg;
    std::map<std::string, std::vector<std::string>> adj;
    for (auto& n : g.nodes) indeg[n.id] = 0;
    for (auto& l : g.links)
        if (indeg.count(l.fromNode) && indeg.count(l.toNode)) {
            adj[l.fromNode].push_back(l.toNode);
            indeg[l.toNode]++;
        }
    std::vector<std::string> queue;
    for (auto& [id, d] : indeg) if (d == 0) queue.push_back(id);
    std::size_t removed = 0;
    while (!queue.empty()) {
        std::string cur = queue.back(); queue.pop_back();
        ++removed;
        for (auto& nxt : adj[cur]) if (--indeg[nxt] == 0) queue.push_back(nxt);
    }
    if (removed == g.nodes.size()) return false;
    if (cycleNodes)
        for (auto& [id, d] : indeg) if (d > 0) cycleNodes->push_back(id);
    return true;
}

std::optional<std::vector<std::string>> FxCompiler::compileOrder(const FxGraph& g) {
    if (!validate(g).ok) return std::nullopt;
    std::map<std::string, int> indeg;
    std::map<std::string, std::vector<std::string>> adj;
    for (auto& n : g.nodes) indeg[n.id] = 0;
    for (auto& l : g.links) { adj[l.fromNode].push_back(l.toNode); indeg[l.toNode]++; }
    std::vector<std::string> order;
    std::set<std::string> ready; // sorted => deterministic
    for (auto& [id, d] : indeg) if (d == 0) ready.insert(id);
    while (!ready.empty()) {
        std::string cur = *ready.begin(); ready.erase(ready.begin());
        order.push_back(cur);
        auto outs = adj[cur];
        std::sort(outs.begin(), outs.end());
        for (auto& nxt : outs) if (--indeg[nxt] == 0) ready.insert(nxt);
    }
    if (order.size() != g.nodes.size()) return std::nullopt;
    return order;
}

// ---------- evaluation ----------
namespace {
double paramD(const FxNode& n, const char* key, double fb) {
    auto it = n.params.find(key);
    if (it != n.params.end() && std::holds_alternative<double>(it->second))
        return std::get<double>(it->second);
    return fb;
}
ColorRgb paramC(const FxNode& n, const char* key, ColorRgb fb) {
    auto it = n.params.find(key);
    if (it != n.params.end() && std::holds_alternative<ColorRgb>(it->second))
        return std::get<ColorRgb>(it->second);
    return fb;
}
double asScalar(const FxValue& v, double fb = 0) {
    return std::holds_alternative<double>(v) ? std::get<double>(v) : fb;
}
ColorRgb asColor(const FxValue& v) {
    return std::holds_alternative<ColorRgb>(v) ? std::get<ColorRgb>(v) : ColorRgb{};
}
Vec3 asVec3(const FxValue& v) {
    return std::holds_alternative<Vec3>(v) ? std::get<Vec3>(v) : Vec3{};
}
bool asBool(const FxValue& v) {
    return std::holds_alternative<bool>(v) ? std::get<bool>(v) : false;
}
// Deterministic value noise: integer hash of floor(t*freq)+seed, smooth interp.
double hash01(std::int64_t x) {
    std::uint64_t h = static_cast<std::uint64_t>(x) * 0x9E3779B97F4A7C15ull;
    h ^= h >> 29; h *= 0xBF58476D1CE4E5B9ull; h ^= h >> 32;
    return static_cast<double>(h >> 11) / static_cast<double>(1ull << 53);
}
ColorRgb hsvToRgb(double h, double s, double v) {
    h = std::fmod(std::fmod(h, 1.0) + 1.0, 1.0) * 6.0;
    s = clamp01(s); v = clamp01(v);
    int i = static_cast<int>(std::floor(h));
    double f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    switch (i % 6) {
        case 0: return {v, t, p}; case 1: return {q, v, p}; case 2: return {p, v, t};
        case 3: return {p, q, v}; case 4: return {t, p, v}; default: return {v, p, q};
    }
}
} // namespace

FxEvaluator::FxEvaluator(FxGraph g) : graph_(std::move(g)) {
    validation_ = FxCompiler::validate(graph_);
    if (validation_.ok) {
        auto order = FxCompiler::compileOrder(graph_);
        if (order) { order_ = *order; valid_ = true; }
    }
}

std::map<std::string, std::map<std::string, FxValue>> FxEvaluator::evaluateAll(double timeSec) const {
    std::map<std::string, std::map<std::string, FxValue>> values;
    if (!valid_) return values;
    // input lookup
    std::map<std::pair<std::string, std::string>, FxLink> inputLink;
    for (auto& l : graph_.links) inputLink[{l.toNode, l.toPort}] = l;

    for (const std::string& id : order_) {
        const FxNode* n = graph_.node(id);
        auto sig = fxSignature(n->kind);
        auto input = [&](const std::string& port) -> FxValue {
            auto it = inputLink.find({id, port});
            if (it != inputLink.end()) {
                auto vit = values.find(it->second.fromNode);
                if (vit != values.end()) {
                    auto pit = vit->second.find(it->second.fromPort);
                    if (pit != vit->second.end()) return pit->second;
                }
            }
            auto dit = n->inputDefaults.find(port);
            if (dit != n->inputDefaults.end()) return dit->second;
            const PortDef* pd = findPort(sig.inputs, port);
            return fxDefault(pd ? pd->type : PortType::Scalar);
        };
        std::map<std::string, FxValue> out;
        double freq = paramD(*n, "frequency", 1.0), phase = paramD(*n, "phase", 0.0);
        double amp = paramD(*n, "amplitude", 1.0), offset = paramD(*n, "offset", 0.0);
        double ph = (timeSec * freq + phase) * 2.0 * kPi;
        switch (n->kind) {
            case FxNodeKind::Constant: out["out"] = paramD(*n, "value", 0); break;
            case FxNodeKind::Time: out["out"] = timeSec; break;
            case FxNodeKind::Sine: out["out"] = offset + amp * std::sin(ph); break;
            case FxNodeKind::Cosine: out["out"] = offset + amp * std::cos(ph); break;
            case FxNodeKind::Triangle: {
                double u = std::fmod(std::fmod(timeSec * freq + phase, 1.0) + 1.0, 1.0);
                out["out"] = offset + amp * (u < 0.5 ? (u * 4 - 1) : (3 - u * 4));
                break;
            }
            case FxNodeKind::Square: {
                double u = std::fmod(std::fmod(timeSec * freq + phase, 1.0) + 1.0, 1.0);
                out["out"] = offset + amp * (u < paramD(*n, "duty", 0.5) ? 1.0 : -1.0);
                break;
            }
            case FxNodeKind::Noise: {
                double x = timeSec * freq + phase;
                auto i = static_cast<std::int64_t>(std::floor(x));
                double u = x - std::floor(x);
                u = u * u * (3 - 2 * u);
                std::int64_t seed = static_cast<std::int64_t>(paramD(*n, "seed", 0));
                out["out"] = offset + amp * (lerp(hash01(i + seed * 1000003), hash01(i + 1 + seed * 1000003), u) * 2 - 1);
                break;
            }
            case FxNodeKind::Add: out["out"] = asScalar(input("a")) + asScalar(input("b")); break;
            case FxNodeKind::Subtract: out["out"] = asScalar(input("a")) - asScalar(input("b")); break;
            case FxNodeKind::Multiply: out["out"] = asScalar(input("a")) * asScalar(input("b")); break;
            case FxNodeKind::Divide: {
                double b = asScalar(input("b"));
                out["out"] = std::abs(b) < 1e-12 ? 0.0 : asScalar(input("a")) / b;
                break;
            }
            case FxNodeKind::Min: out["out"] = std::min(asScalar(input("a")), asScalar(input("b"))); break;
            case FxNodeKind::Max: out["out"] = std::max(asScalar(input("a")), asScalar(input("b"))); break;
            case FxNodeKind::Clamp:
                out["out"] = clampd(asScalar(input("in")), paramD(*n, "min", 0), paramD(*n, "max", 1));
                break;
            case FxNodeKind::Lerp:
                out["out"] = lerp(asScalar(input("a")), asScalar(input("b")), asScalar(input("t")));
                break;
            case FxNodeKind::Abs: out["out"] = std::abs(asScalar(input("in"))); break;
            case FxNodeKind::Pow: {
                double a = asScalar(input("a")), b = asScalar(input("b"));
                out["out"] = (a < 0 && std::floor(b) != b) ? 0.0 : std::pow(a, b);
                break;
            }
            case FxNodeKind::ColorConstant: out["out"] = paramC(*n, "color", {1, 1, 1}); break;
            case FxNodeKind::ColorMix: {
                ColorRgb a = asColor(input("a")), b = asColor(input("b"));
                double t = clamp01(asScalar(input("t")));
                out["out"] = ColorRgb{lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t)};
                break;
            }
            case FxNodeKind::HsvToRgb:
                out["out"] = hsvToRgb(asScalar(input("h")), asScalar(input("s"), 1), asScalar(input("v"), 1));
                break;
            case FxNodeKind::ScaleColor:
                out["out"] = (asColor(input("color")) * asScalar(input("scale"), 1)).clamped();
                break;
            case FxNodeKind::Vec3Constant: {
                auto it = n->params.find("value");
                out["out"] = (it != n->params.end() && std::holds_alternative<Vec3>(it->second))
                                 ? std::get<Vec3>(it->second) : Vec3{};
                break;
            }
            case FxNodeKind::SplitVec3: {
                Vec3 v = asVec3(input("in"));
                out["x"] = v.x; out["y"] = v.y; out["z"] = v.z;
                break;
            }
            case FxNodeKind::MakeVec3:
                out["out"] = Vec3{asScalar(input("x")), asScalar(input("y")), asScalar(input("z"))};
                break;
            case FxNodeKind::GreaterThan:
                out["out"] = asScalar(input("a")) > asScalar(input("b"));
                break;
            case FxNodeKind::Select:
                out["out"] = asBool(input("cond")) ? asScalar(input("a")) : asScalar(input("b"));
                break;
            case FxNodeKind::Output:
                out["in"] = input("in");
                break;
        }
        values[id] = std::move(out);
    }
    return values;
}

std::map<std::string, FxValue> FxEvaluator::evaluate(double timeSec) const {
    std::map<std::string, FxValue> outputs;
    auto all = evaluateAll(timeSec);
    for (auto& n : graph_.nodes)
        if (n.kind == FxNodeKind::Output) {
            auto it = all.find(n.id);
            if (it != all.end() && it->second.count("in")) outputs[n.id] = it->second.at("in");
        }
    return outputs;
}

// ---------- JSON ----------
namespace {
json::Value fxValueJson(const FxValue& v) {
    json::Value j(json::Value::Object{});
    j.set("type", toString(fxValueType(v)));
    if (std::holds_alternative<double>(v)) j.set("value", std::get<double>(v));
    else if (std::holds_alternative<bool>(v)) j.set("value", std::get<bool>(v));
    else if (std::holds_alternative<ColorRgb>(v)) {
        auto c = std::get<ColorRgb>(v);
        j.set("value", json::Value(json::Value::Array{json::Value(c.r), json::Value(c.g), json::Value(c.b)}));
    } else {
        auto p = std::get<Vec3>(v);
        j.set("value", json::Value(json::Value::Array{json::Value(p.x), json::Value(p.y), json::Value(p.z)}));
    }
    return j;
}
std::optional<FxValue> fxValueFrom(const json::Value& j) {
    const auto* t = j.find("type"); const auto* v = j.find("value");
    if (!t || !v) return std::nullopt;
    std::string type = t->asString();
    if (type == "scalar") return FxValue(v->asNumber());
    if (type == "bool") return FxValue(v->asBool());
    if ((type == "color" || type == "vec3") && v->isArray() && v->asArray().size() == 3) {
        double a = v->asArray()[0].asNumber(), b = v->asArray()[1].asNumber(), c = v->asArray()[2].asNumber();
        if (type == "color") return FxValue(ColorRgb{a, b, c});
        return FxValue(Vec3{a, b, c});
    }
    return std::nullopt;
}
} // namespace

std::string FxGraph::toJson() const {
    json::Value root(json::Value::Object{});
    root.set("format", "lumen-fx-graph");
    root.set("name", name);
    json::Value nodesJ(json::Value::Array{});
    for (auto& n : nodes) {
        json::Value j(json::Value::Object{});
        j.set("id", n.id); j.set("kind", toString(n.kind));
        json::Value params(json::Value::Object{});
        for (auto& [k, v] : n.params) params.set(k, fxValueJson(v));
        j.set("params", std::move(params));
        json::Value defaults(json::Value::Object{});
        for (auto& [k, v] : n.inputDefaults) defaults.set(k, fxValueJson(v));
        j.set("inputDefaults", std::move(defaults));
        j.set("editorPos", json::Value(json::Value::Array{json::Value(n.editorPos.x), json::Value(n.editorPos.y)}));
        nodesJ.push(std::move(j));
    }
    root.set("nodes", std::move(nodesJ));
    json::Value linksJ(json::Value::Array{});
    for (auto& l : links) {
        json::Value j(json::Value::Object{});
        j.set("fromNode", l.fromNode); j.set("fromPort", l.fromPort);
        j.set("toNode", l.toNode); j.set("toPort", l.toPort);
        linksJ.push(std::move(j));
    }
    root.set("links", std::move(linksJ));
    return root.dump(true);
}

std::optional<FxGraph> FxGraph::fromJson(const std::string& text, std::string* error) {
    auto parsed = json::parse(text);
    if (!parsed.ok) { if (error) *error = parsed.error; return std::nullopt; }
    const auto& r = parsed.value;
    FxGraph g;
    g.name = r.find("name") ? r.find("name")->asString() : "";
    if (const auto* ns = r.find("nodes"); ns && ns->isArray())
        for (auto& j : ns->asArray()) {
            FxNode n;
            n.id = j.find("id") ? j.find("id")->asString() : "";
            auto kind = fxNodeKindFromString(j.find("kind") ? j.find("kind")->asString() : "");
            if (!kind) { if (error) *error = "unknown node kind"; return std::nullopt; }
            n.kind = *kind;
            if (const auto* ps = j.find("params"); ps && ps->isObject())
                for (auto& [k, v] : ps->asObject())
                    if (auto val = fxValueFrom(v)) n.params[k] = *val;
            if (const auto* ds = j.find("inputDefaults"); ds && ds->isObject())
                for (auto& [k, v] : ds->asObject())
                    if (auto val = fxValueFrom(v)) n.inputDefaults[k] = *val;
            if (const auto* ep = j.find("editorPos"); ep && ep->isArray() && ep->asArray().size() >= 2)
                n.editorPos = {ep->asArray()[0].asNumber(), ep->asArray()[1].asNumber(), 0};
            g.nodes.push_back(std::move(n));
        }
    if (const auto* ls = r.find("links"); ls && ls->isArray())
        for (auto& j : ls->asArray()) {
            FxLink l;
            l.fromNode = j.find("fromNode") ? j.find("fromNode")->asString() : "";
            l.fromPort = j.find("fromPort") ? j.find("fromPort")->asString() : "";
            l.toNode = j.find("toNode") ? j.find("toNode")->asString() : "";
            l.toPort = j.find("toPort") ? j.find("toPort")->asString() : "";
            g.links.push_back(l);
        }
    auto v = FxCompiler::validate(g);
    if (!v.ok) { if (error) *error = v.errors.front(); return std::nullopt; }
    return g;
}

// ---------- presets ----------
std::vector<std::string> fxPresetNames() {
    return {"dimmer-sine", "color-chase-hsv", "pan-lissajous", "strobe-gate"};
}
std::optional<FxGraph> fxPreset(const std::string& name) {
    FxGraph g; g.name = name;
    auto node = [&](std::string id, FxNodeKind k, std::map<std::string, FxValue> params = {}) {
        FxNode n; n.id = std::move(id); n.kind = k; n.params = std::move(params);
        g.nodes.push_back(std::move(n));
    };
    if (name == "dimmer-sine") {
        node("osc", FxNodeKind::Sine, {{"frequency", 0.5}, {"amplitude", 0.5}, {"offset", 0.5}});
        node("dimmer", FxNodeKind::Output);
        g.links = {{"osc", "out", "dimmer", "in"}};
    } else if (name == "color-chase-hsv") {
        node("time", FxNodeKind::Time);
        node("speed", FxNodeKind::Constant, {{"value", 0.1}});
        node("hue", FxNodeKind::Multiply);
        node("hsv", FxNodeKind::HsvToRgb);
        g.nodes.back().inputDefaults = {{"s", 1.0}, {"v", 1.0}};
        node("color", FxNodeKind::Output, {{"type", static_cast<double>(static_cast<int>(PortType::Color))}});
        g.links = {{"time", "out", "hue", "a"}, {"speed", "out", "hue", "b"},
                   {"hue", "out", "hsv", "h"}, {"hsv", "out", "color", "in"}};
    } else if (name == "pan-lissajous") {
        node("panOsc", FxNodeKind::Sine, {{"frequency", 0.25}, {"amplitude", 0.4}, {"offset", 0.5}});
        node("tiltOsc", FxNodeKind::Cosine, {{"frequency", 0.5}, {"amplitude", 0.3}, {"offset", 0.5}});
        node("pan", FxNodeKind::Output);
        node("tilt", FxNodeKind::Output);
        g.links = {{"panOsc", "out", "pan", "in"}, {"tiltOsc", "out", "tilt", "in"}};
    } else if (name == "strobe-gate") {
        node("gate", FxNodeKind::Square, {{"frequency", 4.0}, {"amplitude", 0.5}, {"offset", 0.5}, {"duty", 0.25}});
        node("clamp", FxNodeKind::Clamp, {{"min", 0.0}, {"max", 1.0}});
        node("shutter", FxNodeKind::Output);
        g.links = {{"gate", "out", "clamp", "in"}, {"clamp", "out", "shutter", "in"}};
    } else {
        return std::nullopt;
    }
    return g;
}

} // namespace lumen::modules
