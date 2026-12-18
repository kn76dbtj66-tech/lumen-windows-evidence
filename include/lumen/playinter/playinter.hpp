#pragma once
// S13.90 playinter — executors & playback surface interaction depth (model only, demo).
// Deterministic C++20, no dependencies, no physical output of any kind.
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::playinter {

enum class Kind { Fader, Button, Encoder, Master, GroupMaster, Effect };
enum class State { Off, On, Paused, Flashing };
enum class Gesture { None, Tap, LongPress, Drag, Pinch };
enum class KeyAction {
    None, Go, Pause, Flash, Release, SelectAll, Delete, Copy, Paste,
    Duplicate, Rename, FocusNext, FocusPrev, TogglePinned, ClearSelection
};

struct Entry {
    std::string id;
    std::string name;
    std::string cueList;   // assigned cue list / sequence name (may be empty)
    Kind kind = Kind::Fader;
    State state = State::Off;
    int page = 1;          // [1, 999]
    int slot = 1;          // [1, 999] position on the page
    std::vector<std::string> tags;
    bool pinned = false;
    bool locked = false;
    double level = 0.0;    // [0, 100]
    int priority = 0;      // [-100, 100]
    int fadeMs = 0;        // [0, 600000]
    double rate = 1.0;     // [0.01, 10]
};

struct Filter {
    std::string query; // case-insensitive substring over id/name/cueList/tags
    std::string tag;   // exact tag, case-insensitive
    std::optional<int> page;
    std::optional<Kind> kind;
    std::optional<State> state;
    bool activeOnly = false; // state != Off
    bool pinnedOnly = false;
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
    double value = 0.0; // level, for slider-like roles
};

// AI-native hook: firing an executor is only ever a validated, previewable
// intent. Physical output stays BLOCKED in demo mode.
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
std::string stateName(State state);
std::optional<State> parseState(std::string_view text);
bool validEntry(const Entry& entry);

class Registry {
public:
    // Registry CRUD (undoable).
    bool add(Entry entry);
    bool remove(std::string_view id);
    bool rename(std::string_view id, std::string name);
    bool duplicate(std::string_view id, std::string newId);
    const Entry* find(std::string_view id) const;
    std::size_t size() const { return entries_.size(); }
    bool empty() const { return entries_.empty(); }
    const std::vector<Entry>& entries() const { return entries_; }
    std::vector<std::string> ids() const;
    int activeCount() const;          // state != Off
    double highestLevel() const;      // max level among active, 0 if none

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

    // Single-executor playback model (undoable; locked entries refuse).
    bool go(std::string_view id);       // -> On (level raised to 100 if 0)
    bool pause(std::string_view id);    // On/Flashing -> Paused
    bool release(std::string_view id);  // -> Off, level 0
    bool flash(std::string_view id, bool on); // momentary Flashing <-> prior-ish Off/On
    bool setLevel(std::string_view id, double level);
    bool nudgeLevel(std::string_view id, double delta);

    // Batch operations over explicit ids; locked entries are skipped.
    BatchResult batchSetState(const std::vector<std::string>& ids, State state);
    BatchResult batchSetLevel(const std::vector<std::string>& ids, double level);
    BatchResult batchNudgeLevel(const std::vector<std::string>& ids, double delta);
    BatchResult batchSetPriority(const std::vector<std::string>& ids, int priority);
    BatchResult batchAddTag(const std::vector<std::string>& ids, std::string tag);
    BatchResult batchRemoveTag(const std::vector<std::string>& ids, std::string_view tag);
    BatchResult batchMovePage(const std::vector<std::string>& ids, int page);
    BatchResult batchPrefixName(const std::vector<std::string>& ids, std::string_view prefix);
    BatchResult batchDelete(const std::vector<std::string>& ids);
    BatchResult releaseAll(); // every unlocked active executor -> Off

    // Clipboard model (deep copy; paste mints deterministic unique ids,
    // pasted executors start Off at level 0 for safety).
    int copySelection();
    int paste();
    std::size_t clipboardSize() const { return clipboard_.size(); }

    // Drag & drop reorder.
    bool move(std::string_view id, std::size_t newIndex);

    // Context-menu model for the current selection.
    std::vector<std::string> contextActions() const;

    // Input classification: keyboard shortcuts, mouse wheel, touch/pen.
    static KeyAction keyAction(std::string_view key, bool ctrl, bool shift);
    static Gesture classifyGesture(int durationMs, double distancePx, int pointers);
    static double wheelLevelDelta(int wheelSteps, bool fine); // level points

    // Accessibility hooks.
    std::vector<A11yNode> a11yNodes() const;
    std::string announceSelection() const;

    // Undo / redo of registry mutations (capped history).
    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    // AI hooks (preview intent + Teach feedback; never direct mutation).
    Intent proposeGo(std::string_view id) const;
    void teach(bool accepted, bool edited = false);
    TeachStats teachStats() const { return teach_; }

    // Deterministic text codec with checksum; decode is all-or-nothing.
    std::string encode() const;
    bool decode(std::string_view text);

private:
    struct Snapshot {
        std::vector<Entry> entries;
        std::vector<std::string> selection;
        std::string focus;
    };
    void pushHistory();
    Snapshot snapshot() const;
    void restore(const Snapshot& snap);
    Entry* findMut(std::string_view id);
    std::optional<std::size_t> indexOf(std::string_view id) const;

    std::vector<Entry> entries_;
    std::vector<std::string> selection_;
    std::string focus_;
    std::vector<Entry> clipboard_;
    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    TeachStats teach_;
};

} // namespace lumen::playinter
