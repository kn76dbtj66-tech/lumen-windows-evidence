#pragma once
// LUMEN fx6 — effect graph, modulation matrix, automation (depth 6).
// Model layer only (demo-safe: pure computation, no output of any kind).
// Builds on fx2 (phaser / presets) and fx3 (bitmap / colour); fx5 recipes
// stay a peer model — a graph node wraps a phaser or a bitmap, it does not
// duplicate recipe/bitmap evaluation.
//
// What depth 6 adds over fx2..fx5 (which are preset / layer / form / recipe
// models evaluated in a fixed order):
//  * A typed node GRAPH (DAG): frame sources (static, phaser, bitmap, ramp,
//    per-fixture noise), frame processors (gain/curve/quantize/threshold/
//    invert, temporal smooth, per-fixture delay line, freeze, trails
//    feedback, strobe gate, hue/saturation, channel remap, pan/tilt
//    transform, fixture permutation, fixture/attribute mask), frame
//    combiners (blend, switch) and one Output. Connections are type-checked
//    (Frame vs Scalar ports), cycle-checked and topologically sorted.
//  * A MODULATION matrix: scalar sources (constant, macro, LFO, ADSR
//    envelope, envelope follower, beat clock, audio band, step sequencer,
//    smooth noise) and scalar math (add/mul/min/max/map/clamp/curve/
//    quantize/gate/sample&hold/smooth...) routed onto any named node
//    parameter with amount, curve, add/replace/multiply mode, clamp range
//    and one-pole smoothing. Every node kind publishes a ParamSpec registry
//    (name/default/range) that drives validation, UI, morphing and AI.
//  * AUTOMATION lanes: keyframed parameter lanes (hold/linear/smooth),
//    looped, beat-quantised, recorded from live values with RDP
//    simplification, baked to samples; plus a launch quantiser and an
//    A/B crossfade / parameter morph between two graphs.
//  * Around that: graph editing (add/remove/duplicate/connect/batch),
//    undo history, validation + static analysis (dead nodes, depth, cost
//    estimate, route conflicts), a categorised graph library with factory
//    graphs, atomic text import/export, preview statistics, and
//    deterministic offline AI hooks (suggest a whole graph / explain).
//
// Performance contract: CookedGraph::evaluate() performs ZERO heap
// allocations (buffers, delay rings, state and route scratch preallocated
// at cook). Budget: 1000 fixtures x 8 attributes x ~12 nodes < 6 ms/frame
// (kPerfBudgetMs1000, benchmarked in tests/fx6).
#include "lumen/fx2/phaser.hpp"
#include "lumen/fx3/fx3.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx6 {

using fx2::AttributeId;
using fx2::BlendMode;
using fx2::Issue;
namespace attr = fx2::attr;

inline constexpr double kPerfBudgetMs1000 = 6.0; // 1000 fx x 8 attrs x ~12 nodes
inline constexpr std::size_t kMacroCount = 16;

// ------------------------------------------------------------------- nodes
enum class NodeKind {
    // Frame sources (optional frame input = overlay base)
    Static, PhaserFx, BitmapFx, Ramp, FrameNoise,
    // Frame processors (1 frame input)
    GainOffset, Curve, Quantize, Threshold, Invert, Smooth, DelayFx, Freeze,
    Trails, StrobeGate, HueSat, ChannelRemap, PanTilt, FixturePermute, MaskFx,
    // Frame combiners (2 frame inputs)
    BlendFx, SwitchFx,
    Output,
    // Scalar sources
    Constant, Macro, Lfo, Envelope, Follower, Beat, AudioBand, StepSeq, ScalarNoise,
    // Scalar math (2 scalar inputs, second optional)
    Math
};
[[nodiscard]] std::string_view nodeKindName(NodeKind k) noexcept;
[[nodiscard]] bool nodeKindFromName(std::string_view name, NodeKind& out) noexcept;
[[nodiscard]] bool isScalarKind(NodeKind k) noexcept;
[[nodiscard]] int frameInputCount(NodeKind k) noexcept;  // 0, 1 or 2
[[nodiscard]] int scalarInputCount(NodeKind k) noexcept; // Math/Envelope/Follower: 1..2

struct ParamSpec {
    std::string name;
    double def = 0.0, min = 0.0, max = 1.0;
    std::string description;
};
// The parameter registry for a kind (also: every kind has "opacity" 0..1 on
// frame nodes — blend of node output toward its input/base — except Output).
[[nodiscard]] std::span<const ParamSpec> paramSpecs(NodeKind k) noexcept;
[[nodiscard]] const ParamSpec* findParamSpec(NodeKind k, std::string_view name) noexcept;

struct Node {
    int id = 0;
    NodeKind kind = NodeKind::Static;
    std::string name;
    bool enabled = true;
    bool bypass = false;                 // frame: pass input/base through
    std::map<std::string, double> params;   // named parameters (see registry)
    std::map<std::string, std::string> strings; // e.g. "preset", "attrs" ("0,3,4")
    std::vector<double> list;            // StepSeq step values
    std::map<AttributeId, double> values;   // Static values / GainOffset per-attr gain
    std::vector<std::pair<AttributeId, AttributeId>> remap; // ChannelRemap pairs
    fx2::Phaser phaser;                  // PhaserFx embedded phaser
    bool hasPhaser = false;              // else strings["preset"] via pool
    fx3::Bitmap bitmap;                  // BitmapFx raster
    double x = 0, y = 0;                 // editor position (model only)

    [[nodiscard]] double param(std::string_view name, double fallback = 0.0) const noexcept;
    void setParam(std::string name, double v);
    void applyDefaults();                // fill missing params from registry
    bool operator==(const Node& o) const; // params/strings/list/values/remap/kind/name
};
// Node with registry defaults and kind-sensible payload (step list, static
// dimmer, ramp attribute, ...). id stays 0 until added to a graph.
[[nodiscard]] Node makeNode(NodeKind kind, std::string name = "");

struct Connection {
    int fromNode = 0; // output port 0
    int toNode = 0;
    int toPort = 0;   // frame port, or scalar port for Math/Envelope/Follower
    bool operator==(const Connection&) const = default;
};

enum class ModCurve { Linear, Square, Sqrt, SCurve, Invert };
enum class ModMode { Add, Replace, Multiply };
// One modulation-matrix route: scalar source node -> named parameter.
struct ModRoute {
    int sourceNode = 0;
    int targetNode = 0;
    std::string param;
    double amount = 1.0;                 // bipolar depth
    ModCurve curve = ModCurve::Linear;
    ModMode mode = ModMode::Add;
    double clampMin = -1e9, clampMax = 1e9; // applied to the final value
    double smoothingSec = 0.0;           // one-pole on the routed signal
    bool enabled = true;
    bool operator==(const ModRoute&) const = default;
};
[[nodiscard]] double applyModCurve(ModCurve c, double v) noexcept;

// ------------------------------------------------------------------- graph
struct AiContext6;
struct GraphSuggestion;
class Graph {
public:
    std::string name = "Graph";
    std::string category;
    std::vector<std::string> tags;

    int addNode(Node node);              // assigns a fresh id, returns it
    bool removeNode(int id);             // drops its connections + routes
    int duplicateNode(int id);           // copies payload, no wiring; -1 if absent
    [[nodiscard]] const Node* find(int id) const noexcept;
    [[nodiscard]] Node* find(int id) noexcept;
    [[nodiscard]] const Node* findByName(std::string_view name) const noexcept;
    [[nodiscard]] std::span<const Node> nodes() const noexcept { return nodes_; }
    [[nodiscard]] std::span<const Connection> connections() const noexcept { return conns_; }
    [[nodiscard]] std::span<const ModRoute> routes() const noexcept { return routes_; }
    [[nodiscard]] std::size_t size() const noexcept { return nodes_.size(); }
    [[nodiscard]] bool empty() const noexcept { return nodes_.empty(); }

    // Type- and cycle-checked. An occupied input port is replaced when
    // `replace` is true, otherwise the call fails. False + reason on error.
    bool connect(int fromNode, int toNode, int toPort = 0, bool replace = true,
                 std::string* error = nullptr);
    bool disconnect(int toNode, int toPort = 0);
    [[nodiscard]] const Connection* inputOf(int toNode, int toPort = 0) const noexcept;
    [[nodiscard]] bool wouldCycle(int fromNode, int toNode) const;
    // Topological order of node ids (sources first); empty on cycle.
    [[nodiscard]] std::vector<int> topoOrder() const;
    // Nodes that cannot reach the Output (or are unconnected scalars).
    [[nodiscard]] std::vector<int> deadNodes() const;

    bool addRoute(ModRoute route, std::string* error = nullptr);
    bool removeRoute(std::size_t index);
    std::size_t removeRoutesTo(int targetNode, std::string_view param = "");
    // Batch edit: set one parameter on every node of a kind (returns count).
    std::size_t setParamForKind(NodeKind kind, std::string_view param, double v);
    [[nodiscard]] std::vector<const Node*> search(std::string_view query) const;

    [[nodiscard]] std::vector<Issue> validate() const;
    bool operator==(const Graph& o) const;

private:
    std::vector<Node> nodes_;
    std::vector<Connection> conns_;
    std::vector<ModRoute> routes_;
    int nextId_ = 1;
    friend bool graphFromText(std::string_view, Graph&, std::string*);
    friend Graph morphGraphs(const Graph& a, const Graph& b, double t);
    friend GraphSuggestion suggestGraph(const AiContext6&, const fx2::TeachLog*);
};

class GraphHistory {
public:
    void push(Graph state);
    [[nodiscard]] bool undo(Graph& current);
    [[nodiscard]] bool redo(Graph& current);
    [[nodiscard]] bool canUndo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !redo_.empty(); }
    void clear() { undo_.clear(); redo_.clear(); }
    std::size_t capacity = 64;
private:
    std::vector<Graph> undo_, redo_;
};

// Text interchange (stable, line-based; fromText leaves `out` untouched on
// error). Embedded phasers/bitmaps travel inside the node lines.
[[nodiscard]] std::string graphToText(const Graph& g);
[[nodiscard]] bool graphFromText(std::string_view text, Graph& out, std::string* error = nullptr);

struct GraphDiff {
    std::vector<int> addedNodes, removedNodes, changedNodes;
    int connectionsAdded = 0, connectionsRemoved = 0;
    int routesAdded = 0, routesRemoved = 0;
};
[[nodiscard]] GraphDiff diffGraphs(const Graph& a, const Graph& b);
// Interpolate every shared node's parameters (same id+kind) a->b at t;
// structure/wiring come from `a`. Snapshot morphing for A/B scenes.
[[nodiscard]] Graph morphGraphs(const Graph& a, const Graph& b, double t);

// --------------------------------------------------------------- automation
enum class KeyInterp { Hold, Linear, Smooth };
struct Keyframe {
    double time = 0.0;                   // seconds (or beats, lane-defined)
    double value = 0.0;
    KeyInterp interp = KeyInterp::Linear; // segment to the next key
    bool operator==(const Keyframe&) const = default;
};
struct AutomationLane {
    int targetNode = 0;
    std::string param;
    std::vector<Keyframe> keys;          // kept sorted by time
    double loopLength = 0.0;             // >0: time wraps
    bool add = false;                    // add to base instead of replacing
    bool enabled = true;
    void addKey(Keyframe k);             // replaces a key at the same time
    bool removeKey(std::size_t i);
    [[nodiscard]] double valueAt(double time) const noexcept;
    void quantizeTimes(double grid);     // snap key times to a beat grid
    void scaleTimes(double factor);
    void offsetTimes(double dt);
    void reverse();                      // mirror inside [first,last]
    [[nodiscard]] std::vector<double> bake(double from, double to, int samples) const;
};
struct AutomationSet {
    std::vector<AutomationLane> lanes;
    [[nodiscard]] std::vector<Issue> validate(const Graph& g) const;
};
// Record live (time,value) samples, then simplify (Ramer-Douglas-Peucker)
// into a lane. Epsilon in value units.
class LaneRecorder {
public:
    void sample(double time, double value);
    void clear() { pts_.clear(); }
    [[nodiscard]] std::size_t size() const noexcept { return pts_.size(); }
    [[nodiscard]] AutomationLane finish(int targetNode, std::string param,
                                        double epsilon = 0.01) const;
private:
    std::vector<std::pair<double, double>> pts_;
};

// Launch quantisation + crossfade state machine (beat domain).
[[nodiscard]] double nextLaunchBeat(double beatPos, double divisionBeats,
                                    double swing = 0.0) noexcept;
struct Crossfade {
    double startBeat = 0.0, durationBeats = 4.0;
    bool active = false;
    void begin(double atBeat, double durationBeats_) noexcept;
    [[nodiscard]] double valueAt(double beatPos) const noexcept; // 0..1, smooth
    [[nodiscard]] bool done(double beatPos) const noexcept;
};

// ------------------------------------------------------------- cook/evaluate
struct EvalInput {
    double dtSec = 1.0 / 60.0;
    double bpm = 120.0;
    double beatPosition = 0.0;           // beats since transport start
    double energy = 0.5, bass = 0.0, mid = 0.0, high = 0.0;
    double beatPulse = 0.0, onset = 0.0; // 0..1 audio features (caller-fed)
    std::array<double, kMacroCount> macros{};
    bool macrosSet = false;              // false: Macro nodes use their default
};

struct CookContext6 {
    std::vector<int> fixtureIds;         // universe order (rows)
    std::vector<AttributeId> attributes; // columns
    std::vector<fx3::FixturePoint> points; // geometry for BitmapFx (optional)
    const fx2::PresetPool* presets = nullptr; // PhaserFx preset refs
    AutomationSet automation;            // lanes bound at cook
    double frameRate = 60.0;             // assumed rate for DelayFx rings
    bool strict = false;                 // any error fails the whole cook
};

struct CookResult6;
class CookedGraph {
public:
    CookedGraph() = default;
    [[nodiscard]] bool valid() const noexcept { return outputIndex_ >= 0; }
    [[nodiscard]] std::span<const int> fixtureIds() const noexcept { return fixtureIds_; }
    [[nodiscard]] std::span<const AttributeId> attributes() const noexcept { return attrs_; }
    [[nodiscard]] std::size_t nodeCount() const noexcept { return nodes_.size(); }
    // Last evaluated scalar value of a node id (0 if frame/absent).
    [[nodiscard]] double scalarValue(int nodeId) const noexcept;
    // Effective (post-automation/modulation) parameter of a node id.
    [[nodiscard]] double effectiveParam(int nodeId, std::string_view param) const noexcept;
    [[nodiscard]] double elapsed() const noexcept { return elapsed_; }

    void reset() noexcept;               // phases/envelopes/state to initial
    // Stateful playback. base/out row-major [fixtureIds x attributes].
    // Zero allocations. `out` may alias `base`.
    void evaluate(std::span<const double> base, std::span<double> out,
                  const EvalInput& in) noexcept;
    // Deterministic preview at a cycle phase: state is snapshotted and
    // restored, phases are set to `phase`, one 1/60s step is taken.
    void evaluateAtPhase(std::span<const double> base, std::span<double> out,
                         double phase, const EvalInput& in = {}) noexcept;

private:
    friend CookResult6 cook(const Graph& g, const CookContext6& ctx);
    struct CookedNode {
        Node node;                       // payload copy (params = base values)
        std::vector<double> eff;         // effective params, registry order
        std::vector<int> frameIn;        // cooked indices or -1 (size 2)
        std::vector<int> scalarIn;       // cooked indices or -1 (size 2)
        std::vector<double> buffer;      // frame output (frame nodes)
        std::vector<int> cols;           // attribute filter columns (empty=all)
        // PhaserFx / BitmapFx prepared data
        fx2::CompiledPhaser compiled;
        std::vector<fx2::FixtureCtx> ctx;
        fx2::SelectionBounds bounds;
        std::vector<std::size_t> scatter;  // local row -> global row (identity)
        std::vector<std::size_t> attrMap;  // phaser attr -> global col
        std::vector<double> phaserBase, phaserOut;
        std::vector<double> uvs;           // BitmapFx per-fixture u,v
        // Stateful bits
        double phase = 0.0;              // phaser/lfo/step/noise/bitmap clock
        double scalar = 0.0;
        double envLevel = 0.0; int envStage = 0; double envTime = 0.0; bool gateHigh = false;
        double follower = 0.0;
        double mathState = 0.0; bool mathGate = false;
        std::vector<double> stateFrame;  // smooth/freeze/trails memory
        bool stateInit = false;
        std::vector<double> delayRing;   // DelayFx: capacity frames
        std::size_t delayCap = 0, delayWrite = 0;
        std::vector<int> perm;           // FixturePermute source row per row
    };
    struct CookedRoute {
        int source = -1, target = -1, paramIndex = -1;
        ModRoute route;
        double smoothed = 0.0; bool init = false;
    };
    struct CookedLane {
        int target = -1, paramIndex = -1;
        AutomationLane lane;
    };
    std::vector<int> fixtureIds_;
    std::vector<AttributeId> attrs_;
    std::vector<CookedNode> nodes_;      // topo order
    std::vector<CookedRoute> routes_;
    std::vector<CookedLane> lanes_;
    std::vector<double> scratch_;        // alias-safe base copy
    std::vector<double> scratch2_;       // per-node input copy (opacity blend)
    std::vector<double> savedState_;     // evaluateAtPhase snapshot
    int outputIndex_ = -1;
    double elapsed_ = 0.0;
    double frameRate_ = 60.0;
    void saveState() noexcept;
    void restoreState() noexcept;
};
struct CookResult6 {
    bool ok = false;
    std::vector<Issue> issues;
    CookedGraph cooked;
};
// Non-strict: bad nodes (missing preset, dangling route) are skipped with an
// error issue, the rest still cooks. No Output node = error either way.
[[nodiscard]] CookResult6 cook(const Graph& g, const CookContext6& ctx);

// A/B morph of two cooked graphs over the same universe/attributes.
class GraphMorph {
public:
    bool prepare(CookedGraph a, CookedGraph b); // false if layouts differ
    [[nodiscard]] bool valid() const noexcept { return ok_; }
    // Per-attribute mix weights (default: global mix for every attribute).
    void setAttrWeight(AttributeId a, double w);
    void evaluate(std::span<const double> base, std::span<double> out,
                  const EvalInput& in, double mix) noexcept; // zero allocations
private:
    CookedGraph a_, b_;
    std::vector<double> bufA_, bufB_, weights_;
    bool ok_ = false;
};

// Baking / preview (allocating, editor-side).
[[nodiscard]] std::vector<double> bakeFrames(CookedGraph& cooked,
                                             std::span<const double> base, int samples,
                                             const EvalInput& in = {});
bool preview(CookedGraph& cooked, std::span<const double> base, int samples,
             std::vector<fx2::AttrStats>& stats, const EvalInput& in = {},
             std::span<double> frames = {});

// ------------------------------------------------------------------ analysis
struct GraphAnalysis {
    int frameNodes = 0, scalarNodes = 0, connections = 0, routes = 0;
    int maxDepth = 0;                    // longest path to Output
    std::vector<int> deadNodes;
    std::vector<std::string> routeConflicts; // >1 route on same param
    double costUnits = 0.0;              // relative per-frame cost estimate
};
[[nodiscard]] GraphAnalysis analyze(const Graph& g);

// ------------------------------------------------------------------- library
struct GraphEntry {
    int id = 0;
    Graph graph;
    std::string category;
    std::vector<std::string> tags;
    bool favorite = false;
    double rating = 0.0;                 // 0..5
    int useCount = 0;
};
enum class GraphSort { Name, Category, MostUsed, Rating, FavoritesFirst };
class GraphLibrary {
public:
    int store(GraphEntry entry, bool overwriteSameName = true);
    [[nodiscard]] const GraphEntry* recall(int id) const noexcept;
    [[nodiscard]] const GraphEntry* recallByName(std::string_view name) const noexcept;
    bool remove(int id);
    int duplicate(int id);
    bool rename(int id, std::string name);
    bool setFavorite(int id, bool fav);
    bool setRating(int id, double rating);
    void noteUse(int id);
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }
    [[nodiscard]] std::span<const GraphEntry> all() const noexcept { return entries_; }
    [[nodiscard]] std::vector<const GraphEntry*> search(std::string_view query) const;
    [[nodiscard]] std::vector<const GraphEntry*> filter(std::string_view category,
                                                        bool favoritesOnly = false) const;
    [[nodiscard]] std::vector<const GraphEntry*> sorted(GraphSort by) const;
    std::size_t merge(const GraphLibrary& other, bool overwrite = false);
    [[nodiscard]] std::vector<Issue> validateAll() const;
    [[nodiscard]] std::string exportText() const;
    int importText(std::string_view text, std::string* error = nullptr); // atomic
    static GraphLibrary factory();       // original starter graphs
private:
    std::vector<GraphEntry> entries_;
    int nextId_ = 1;
};

// ------------------------------------------------------------------ AI hooks
// Deterministic, offline. Suggestions are candidates; applying one is the
// caller's validated, undoable edit (GraphHistory).
struct AiContext6 {
    std::string intent;                  // e.g. "bass-reactive strobe chase"
    double bpm = 128.0;
    double energy = 0.6;
    std::size_t fixtureCount = 16;
    bool hasPixelGrid = false;
};
struct GraphSuggestion {
    Graph graph;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] GraphSuggestion suggestGraph(const AiContext6& ctx,
                                           const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explain(const Graph& g);
[[nodiscard]] std::string explainNode(const Node& n);

} // namespace lumen::fx6
