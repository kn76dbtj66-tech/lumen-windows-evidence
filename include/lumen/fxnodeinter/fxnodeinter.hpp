#pragma once
// S15.90 fxnodeinter — FX Creator & node graph interaction depth (model only, demo).
// Deterministic C++20, no dependencies, no physical output of any kind.
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::fxnodeinter {

enum class Kind { Source, Oscillator, Noise, Math, Color, Curve, Mixer, Preview };
enum class Gesture { None, Tap, LongPress, Drag, Pinch, TwoFingerPan };
enum class MouseAction {
    None, Select, AdditiveSelect, RangeSelect, ContextMenu,
    PanCanvas, BoxSelect, ConnectDrag, MoveNode
};
enum class KeyAction {
    None, SelectAll, Delete, Copy, Paste, Duplicate, Rename, Preview,
    FocusNext, FocusPrev, ToggleFavorite, ClearSelection, ToggleEnabled,
    ToggleBypass, Connect, Search, ZoomIn, ZoomOut, FitView, Undo, Redo
};

struct Node {
    std::string id;
    std::string name;
    std::string group;
    Kind kind = Kind::Oscillator;
    std::vector<std::string> tags;
    bool favorite = false;
    bool locked = false;
    bool enabled = true;
    bool bypassed = false;
    double x = 0.0;      // canvas position [-100000, 100000]
    double y = 0.0;      // canvas position [-100000, 100000]
    double amount = 50.0; // [0, 100]
    double speed = 1.0;   // [0, 100] Hz model value
    double phase = 0.0;   // [0, 360)
    int inputs = 1;       // [0, 16]
    int outputs = 1;      // [0, 16]
};

struct Edge {
    std::string from; // source node id
    std::string to;   // destination node id
    int fromPort = 0;
    int toPort = 0;
    bool operator==(const Edge& o) const {
        return from == o.from && to == o.to && fromPort == o.fromPort && toPort == o.toPort;
    }
};

struct Filter {
    std::string query; // case-insensitive substring over id/name/group/tags
    std::string tag;   // exact tag, case-insensitive
    std::string group; // exact group, case-insensitive
    std::optional<Kind> kind;
    bool favoritesOnly = false;
    bool enabledOnly = false;
    bool sortByName = false;
};

struct BatchResult {
    int changed = 0;
    int missing = 0;
    int skippedLocked = 0;
};

struct A11yNode {
    std::string id;
    std::string label;
    std::string role;
    std::string description;
    bool focusable = true;
    bool selected = false;
};

// AI-native hook: previewing an FX graph is only ever a validated,
// previewable intent. Physical output stays BLOCKED in demo mode.
struct Intent {
    bool valid = false;
    double confidence = 0.0;
    std::string explanation;
    bool requiresOutputEnable = true;
    bool physicalOutputBlocked = true;
};

struct TeachStats {
    int accepted = 0;
    int rejected = 0;
    int edited = 0;
};

std::string kindName(Kind kind);
std::optional<Kind> parseKind(std::string_view text);
bool validNode(const Node& node);

class Graph {
public:
    // Node registry CRUD (undoable).
    bool add(Node node);
    bool remove(std::string_view id); // also drops incident edges
    bool rename(std::string_view id, std::string name);
    bool duplicate(std::string_view id, std::string newId);
    const Node* find(std::string_view id) const;
    std::size_t size() const { return nodes_.size(); }
    bool empty() const { return nodes_.empty(); }
    const std::vector<Node>& nodes() const { return nodes_; }
    std::vector<std::string> ids() const;

    // Edges: validated ports, no self-loops, no duplicates, no cycles.
    bool connect(Edge edge);
    bool disconnect(const Edge& edge);
    int disconnectNode(std::string_view id); // returns edges removed
    const std::vector<Edge>& edges() const { return edges_; }
    std::vector<std::string> downstream(std::string_view id) const; // direct, registry order
    std::vector<std::string> upstream(std::string_view id) const;
    bool hasCycle() const;
    std::vector<std::string> topoOrder() const; // empty if cyclic
    std::vector<std::string> orphans() const;   // no incident edge

    // Search / filter, ids in registry order (or name order if requested).
    std::vector<std::string> search(const Filter& filter) const;

    // Multi-select (not undoable, like a real console).
    bool select(std::string_view id, bool additive = false);
    bool toggle(std::string_view id);
    void clearSelection() { selection_.clear(); }
    int selectAll(const Filter& filter);
    int selectRange(std::string_view anchorId, std::string_view targetId);
    int invertSelection();
    bool isSelected(std::string_view id) const;
    std::vector<std::string> selection() const; // registry order

    // Keyboard focus navigation with wrap-around.
    bool setFocus(std::string_view id);
    std::string focusId() const { return focus_; }
    std::string moveFocus(int delta);

    // Batch operations over explicit ids; locked nodes are skipped.
    BatchResult batchSetFavorite(const std::vector<std::string>& ids, bool value);
    BatchResult batchSetEnabled(const std::vector<std::string>& ids, bool value);
    BatchResult batchSetBypassed(const std::vector<std::string>& ids, bool value);
    BatchResult batchAddTag(const std::vector<std::string>& ids, std::string tag);
    BatchResult batchRemoveTag(const std::vector<std::string>& ids, std::string_view tag);
    BatchResult batchMoveGroup(const std::vector<std::string>& ids, std::string group);
    BatchResult batchPrefixName(const std::vector<std::string>& ids, std::string_view prefix);
    BatchResult batchNudge(const std::vector<std::string>& ids, double dx, double dy);
    BatchResult batchDelete(const std::vector<std::string>& ids);

    // Clipboard model (deep copy incl. internal edges; paste mints unique ids).
    int copySelection();
    int paste();
    std::size_t clipboardSize() const { return clipboard_.size(); }

    // Drag & drop reorder (z-order).
    bool move(std::string_view id, std::size_t newIndex);

    // Context-menu model for the current selection.
    std::vector<std::string> contextActions() const;

    // Input classification: keyboard shortcuts, mouse, touch/pen gestures.
    static KeyAction keyAction(std::string_view key, bool ctrl, bool shift);
    static Gesture classifyGesture(int durationMs, double distancePx, int pointers);
    // button: 0 left, 1 middle, 2 right.
    static MouseAction mouseAction(int button, bool ctrl, bool shift, bool onNode, bool onPort);

    // Accessibility hooks.
    std::vector<A11yNode> a11yNodes() const;
    std::string announceSelection() const;

    // Undo / redo of graph mutations (capped history).
    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    // AI hooks (preview intent + Teach feedback; never direct mutation).
    Intent proposePreview(std::string_view id) const;
    void teach(bool accepted, bool edited = false);
    TeachStats teachStats() const { return teach_; }

    // Deterministic text codec with checksum; decode is all-or-nothing.
    std::string encode() const;
    bool decode(std::string_view text);

private:
    struct Snapshot {
        std::vector<Node> nodes;
        std::vector<Edge> edges;
        std::vector<std::string> selection;
        std::string focus;
    };
    void pushHistory();
    Snapshot snapshot() const;
    void restore(const Snapshot& snap);
    Node* findMut(std::string_view id);
    std::optional<std::size_t> indexOf(std::string_view id) const;
    bool reaches(std::string_view from, std::string_view target) const;

    std::vector<Node> nodes_;
    std::vector<Edge> edges_;
    std::vector<std::string> selection_;
    std::string focus_;
    std::vector<Node> clipboard_;
    std::vector<Edge> clipboardEdges_;
    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    TeachStats teach_;
};

} // namespace lumen::fxnodeinter
