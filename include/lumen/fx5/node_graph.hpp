#pragma once
// LUMEN fx5 — FX node-graph creator (S15.01).
// Model layer only (demo-safe: pure computation, in-memory DMX snapshot,
// nothing transmits). A typed DAG of signal nodes whose Output nodes drive
// effect parameters (dimmer/pan/tilt/RGB) per fixture; evaluation is a
// deterministic pure function of (graph, time, fixture index), so previews
// and tests reproduce exactly. Edits are undoable (snapshot history) and
// the graph saves/loads as atomic text (a bad file changes nothing).
//
// Node kinds (params p0..p3, inputs by port):
//   Constant  out = p0
//   Lfo       out = p2 + p1*sin(2pi*(p0*t + p3*fixturePhase))  [p0 Hz]
//   Noise     seeded hash steps at p0 Hz, out in [p2-p1, p2+p1]
//   Scale     in0 * p0          Offset  in0 + p0
//   Clamp     clamp(in0, p0, p1)  Quantize  round(in0/p0)*p0 (p0>0)
//   Add       in0 + in1         Multiply  in0 * in1
//   Mix       in0*(1-p0) + in1*p0
//   Output    in0 -> attribute (attr field), clamped 0..1 at render
// Unconnected inputs read 0 (Mix in1 reads in0); validate() reports them.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lumen::fx5::node {

enum class Kind { Constant, Lfo, Noise, Scale, Offset, Clamp, Quantize,
                  Add, Multiply, Mix, Output };
enum class Attr { Dimmer, Pan, Tilt, Red, Green, Blue };

[[nodiscard]] const char* kindName(Kind k) noexcept;
[[nodiscard]] const char* attrName(Attr a) noexcept;
[[nodiscard]] bool kindFromName(std::string_view s, Kind& out) noexcept;
[[nodiscard]] bool attrFromName(std::string_view s, Attr& out) noexcept;
[[nodiscard]] int inputCount(Kind k) noexcept;  // ports on the node

struct Node {
    int id = 0;
    Kind kind = Kind::Constant;
    std::string name;
    std::array<double, 4> p{0, 0, 0, 0};
    Attr attr = Attr::Dimmer;  // Output only
    double x = 0, y = 0;       // editor canvas position
};
struct Edge { int from = 0, to = 0, port = 0; };

struct EffectParams {
    double dimmer = 0, pan = 0.5, tilt = 0.5, red = 0, green = 0, blue = 0;
    std::array<bool, 6> driven{};  // per Attr: an Output wrote it
    [[nodiscard]] double get(Attr a) const noexcept;
};

class Graph {
public:
    // Mutations push one undo snapshot on success; on failure return
    // false/-1, set lastError(), and leave the graph untouched.
    int addNode(Kind kind, std::string name = {});
    bool removeNode(int id);                    // also drops its edges
    bool connect(int from, int to, int port);   // cycle/type checked;
                                                // replaces edge on port
    bool disconnect(int to, int port);
    bool setParam(int id, int index, double value);
    bool setAttr(int id, Attr attr);            // Output nodes
    bool setPosition(int id, double x, double y);
    bool rename(int id, std::string name);
    void clear();

    [[nodiscard]] const std::vector<Node>& nodes() const noexcept { return nodes_; }
    [[nodiscard]] const std::vector<Edge>& edges() const noexcept { return edges_; }
    [[nodiscard]] const Node* find(int id) const noexcept;
    [[nodiscard]] const std::string& lastError() const noexcept { return error_; }
    // Empty = valid & renderable. Errors: no Output, cycle (defensive;
    // connect() already rejects), dangling edge. Warnings are prefixed
    // "warn:" (unconnected input, duplicate Output attribute).
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] bool valid() const;  // no non-warn issues

    // Deterministic evaluation. fixturePhase = index/max(1,count-1).
    [[nodiscard]] EffectParams evaluate(double timeSec, int fixtureIndex,
                                        int fixtureCount) const;
    // Render `fixtureCount` fixtures (6 ch each: dimmer,pan,tilt,R,G,B)
    // from baseAddress (1-based) into a 512-byte universe snapshot.
    // Returns active (non-zero) channel count; -1 if graph invalid.
    int renderDmx(double timeSec, int fixtureCount, int baseAddress,
                  std::span<std::uint8_t> universe) const;

    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !redo_.empty(); }

    [[nodiscard]] std::string save() const;                 // text format v1
    bool load(std::string_view text);  // atomic; undoable on success

private:
    std::vector<Node> nodes_;
    std::vector<Edge> edges_;
    int nextId_ = 1;
    std::string error_;
    std::vector<std::string> undo_, redo_;  // save() snapshots, cap 64
    void pushUndo();
    bool restore(std::string_view text, bool recordUndo);
    [[nodiscard]] bool reaches(int from, int target) const;  // cycle check
};

// Demo graph: LFO->Scale->dimmer, phase-shifted LFO->pan, noise->blue,
// constant->red. Valid and renderable out of the box.
[[nodiscard]] Graph demoGraph();

} // namespace lumen::fx5::node

// ------------------------------------------------------------- C ABI (app)
// Stable surface for src/app/fx_node_bridge.py (ctypes). All functions are
// null-safe; string results are written NUL-terminated, truncated to cap.
extern "C" {
void* lumen_fx_graph_create_demo();
void lumen_fx_graph_destroy(void* g);
int lumen_fx_graph_add_node(void* g, int kind);          // node id or -1
int lumen_fx_graph_remove_node(void* g, int id);
int lumen_fx_graph_connect(void* g, int from, int to, int port);
int lumen_fx_graph_disconnect(void* g, int to, int port);
int lumen_fx_graph_set_param(void* g, int id, int index, double value);
int lumen_fx_graph_set_attr(void* g, int id, int attr);
int lumen_fx_graph_undo(void* g);
int lumen_fx_graph_redo(void* g);
int lumen_fx_graph_reset_demo(void* g);
// Render at timeSec: 512-byte universe + per-fixture dimmer preview.
// Returns active channel count or -1 when invalid.
int lumen_fx_graph_render(void* g, double timeSec, int fixtures,
                          unsigned char* universe512, double* preview,
                          int previewCap);
int lumen_fx_graph_state_json(void* g, char* buf, int cap);  // bytes written
int lumen_fx_graph_save(void* g, char* buf, int cap);
int lumen_fx_graph_load(void* g, const char* text);
int lumen_fx_graph_last_error(void* g, char* buf, int cap);
}
