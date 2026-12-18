#pragma once
// LUMEN fxlib — FX node library & user custom nodes (S15.02).
// Extends the fx5 node-graph creator (S15.01): a typed built-in catalog
// (oscillators/noise/math/color/envelope/step/audio-simulated/output),
// instantiation into a working graph, and user custom nodes = saved
// subgraphs with exposed ports. Demo/virtual only: pure deterministic
// evaluation, no DMX/network output. Audio inputs are SIMULATED stubs
// (labelled as such), never a real audio device.
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::fxlib {

enum class PortType { Scalar, Color };
[[nodiscard]] const char* portTypeName(PortType t) noexcept;

struct PortDef { std::string name; PortType type = PortType::Scalar; };
struct ParamDef {
    std::string name, unit;
    double def = 0, min = 0, max = 1;
    bool integer = false;
};
struct NodeTypeDef {
    std::string id, name, category, description;
    std::vector<PortDef> inputs, outputs;
    std::vector<ParamDef> params;
    bool simulated = false;  // audio stubs: no real device behind them
};

struct Value {
    PortType type = PortType::Scalar;
    double scalar = 0;
    std::array<double, 3> rgb{0, 0, 0};
    static Value of(double s) { Value v; v.scalar = s; return v; }
    static Value color(double r, double g, double b) {
        Value v; v.type = PortType::Color; v.rgb = {r, g, b}; return v;
    }
};

struct Instance {
    int id = 0;
    std::string typeId;  // catalog id or "custom:<customId>"
    std::string name;
    std::map<std::string, double> params;
    double x = 0, y = 0;
};
struct Edge { int from = 0, fromPort = 0, to = 0, toPort = 0; };

struct ExposedPort {
    std::string name;
    PortType type = PortType::Scalar;
    int nodeId = 0;  // inside the subgraph
    int port = 0;
};
struct CustomNode {
    std::string id, name;
    std::vector<Instance> nodes;   // subgraph (ids local to the custom)
    std::vector<Edge> edges;
    std::vector<ExposedPort> inputs, outputs;
};

struct EvalResult {
    double dimmer = 0;
    std::array<double, 3> rgb{0, 0, 0};
    bool hasDimmer = false, hasColor = false;
    std::map<int, Value> nodeValues;  // first output per instance
};

class Library {
public:
    Library();  // built-in catalog + deterministic demo graph

    [[nodiscard]] const std::vector<NodeTypeDef>& catalog() const noexcept { return catalog_; }
    [[nodiscard]] const NodeTypeDef* findType(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> categories() const;
    // Case-insensitive text (id/name/category/description) + category
    // filter ("" or "All" = any). Includes custom nodes (category Custom).
    [[nodiscard]] std::vector<NodeTypeDef> search(const std::string& text,
                                                  const std::string& category) const;
    [[nodiscard]] const std::vector<CustomNode>& customs() const noexcept { return customs_; }
    [[nodiscard]] const std::vector<Instance>& graphNodes() const noexcept { return nodes_; }
    [[nodiscard]] const std::vector<Edge>& graphEdges() const noexcept { return edges_; }
    [[nodiscard]] const std::string& lastError() const noexcept { return error_; }

    // Instantiate a catalog or custom type into the working graph.
    int instantiate(const std::string& typeId);
    bool removeInstance(int id);
    int duplicateInstance(int id);
    bool renameInstance(int id, std::string name);
    bool connect(int from, int fromPort, int to, int toPort);  // typed+cycle
    bool disconnect(int to, int toPort);
    bool setParam(int id, const std::string& name, double value);  // range-checked
    void resetDemo();

    // Save a group of graph nodes as a custom node. Exposed inputs =
    // unconnected / externally-fed input ports of the group; exposed
    // outputs = group outputs feeding outside or terminal outputs.
    // Returns custom id or "" on failure (graph untouched).
    std::string saveAsCustom(const std::string& name, std::vector<int> nodeIds);
    bool renameCustom(const std::string& id, std::string name);
    std::string duplicateCustom(const std::string& id);
    bool deleteCustom(const std::string& id);  // refused while instantiated

    // Deterministic pure evaluation (time, fixture index/count).
    [[nodiscard]] EvalResult evaluate(double timeSec, int fixtureIndex,
                                      int fixtureCount) const;

    // JSON persistence: {"format":"lumen-fxlib","version":1,...}.
    // Load is atomic: unknown node type / bad version / out-of-range
    // param / dangling edge rejects everything, library unchanged.
    [[nodiscard]] std::string saveJson() const;
    bool loadJson(const std::string& text);

    [[nodiscard]] std::string stateJson() const;  // catalog+customs+graph+eval@0.5
    [[nodiscard]] std::string searchJson(const std::string& text,
                                         const std::string& category) const;

private:
    std::vector<NodeTypeDef> catalog_;
    std::vector<CustomNode> customs_;
    std::vector<Instance> nodes_;
    std::vector<Edge> edges_;
    int nextId_ = 1, nextCustom_ = 1;
    std::string error_;
    [[nodiscard]] const CustomNode* findCustom(const std::string& id) const;
    [[nodiscard]] NodeTypeDef typeDefFor(const std::string& typeId, bool& ok) const;
    bool fail(std::string msg) { error_ = std::move(msg); return false; }
};

} // namespace lumen::fxlib

// ------------------------------------------------------------- C ABI (app)
extern "C" {
void* lumen_fxlib_create_demo();
void lumen_fxlib_destroy(void* lib);
int lumen_fxlib_state_json(void* lib, char* buf, int cap);
int lumen_fxlib_search_json(void* lib, const char* text, const char* category,
                            char* buf, int cap);
int lumen_fxlib_instantiate(void* lib, const char* type_id);  // id or -1
int lumen_fxlib_remove_instance(void* lib, int id);
int lumen_fxlib_connect(void* lib, int from, int from_port, int to, int to_port);
int lumen_fxlib_set_param(void* lib, int id, const char* name, double value);
int lumen_fxlib_save_as_custom_demo(void* lib, const char* name);  // groups demo chain
int lumen_fxlib_rename_custom(void* lib, const char* id, const char* name);
int lumen_fxlib_duplicate_custom(void* lib, const char* id, char* buf, int cap);
int lumen_fxlib_delete_custom(void* lib, const char* id);
int lumen_fxlib_save_json(void* lib, char* buf, int cap);
int lumen_fxlib_load_json(void* lib, const char* text);
int lumen_fxlib_reset_demo(void* lib);
int lumen_fxlib_last_error(void* lib, char* buf, int cap);
}
