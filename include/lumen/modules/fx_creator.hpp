#pragma once
// FxCreator: typed node graph for effects. Validation, cycle detection,
// deterministic compile (topological order) + evaluate. Pure math, demo only.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace lumen::modules {

enum class PortType { Scalar, Color, Vec3, Bool };
const char* toString(PortType t);

using FxValue = std::variant<double, ColorRgb, Vec3, bool>;
PortType fxValueType(const FxValue& v);
FxValue fxDefault(PortType t);

enum class FxNodeKind {
    Constant, Time, Sine, Cosine, Triangle, Square, Noise, // sources (Noise = deterministic hash)
    Add, Multiply, Subtract, Divide, Min, Max, Clamp, Lerp, Abs, Pow,
    ColorConstant, ColorMix, HsvToRgb, ScaleColor,
    Vec3Constant, SplitVec3, MakeVec3,
    GreaterThan, Select,
    Output // sink: single input, named channel
};
struct PortDef { std::string name; PortType type; };
struct NodeSignature { std::vector<PortDef> inputs; std::vector<PortDef> outputs; };
NodeSignature fxSignature(FxNodeKind k);
const char* toString(FxNodeKind k);
std::optional<FxNodeKind> fxNodeKindFromString(const std::string& s);

struct FxNode {
    std::string id;
    FxNodeKind kind = FxNodeKind::Constant;
    std::map<std::string, FxValue> params;       // e.g. value, frequency, phase, min, max
    std::map<std::string, FxValue> inputDefaults; // unconnected input fallback
    Vec3 editorPos{};                             // graph editor position (x,y)
};
struct FxLink { std::string fromNode, fromPort, toNode, toPort; };

struct FxGraph {
    std::string name;
    std::vector<FxNode> nodes;
    std::vector<FxLink> links;
    [[nodiscard]] const FxNode* node(const std::string& id) const;
    [[nodiscard]] std::string toJson() const;
    static std::optional<FxGraph> fromJson(const std::string& text, std::string* error = nullptr);
};

struct FxValidation { bool ok = false; std::vector<std::string> errors; };

class FxCompiler {
public:
    static FxValidation validate(const FxGraph& g);
    static bool hasCycle(const FxGraph& g, std::vector<std::string>* cycleNodes = nullptr);
    // Deterministic topological order (stable: ties broken by node id).
    static std::optional<std::vector<std::string>> compileOrder(const FxGraph& g);
};

class FxEvaluator {
public:
    explicit FxEvaluator(FxGraph g);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const FxValidation& validation() const { return validation_; }
    // Evaluate at time t (seconds). Returns Output channel name -> value.
    // Deterministic: same graph + same t => same result.
    [[nodiscard]] std::map<std::string, FxValue> evaluate(double timeSec) const;
    [[nodiscard]] std::map<std::string, std::map<std::string, FxValue>> evaluateAll(double timeSec) const;
private:
    FxGraph graph_;
    FxValidation validation_;
    std::vector<std::string> order_;
    bool valid_ = false;
};

// Built-in presets: "dimmer-sine", "color-chase-hsv", "pan-lissajous", "strobe-gate"
std::vector<std::string> fxPresetNames();
std::optional<FxGraph> fxPreset(const std::string& name);

} // namespace lumen::modules
