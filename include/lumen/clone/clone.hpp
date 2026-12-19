#pragma once
// Clone programmer tool (UI-core slice, Vega): the classic "Clone"
// command. One source fixture's captured live programmer values are
// previewed onto an ordered target selection, narrowed by attribute
// scope (all/dimmer/position/color/beam) and mode: copy verbatim, or
// mirror (PAN/TILT reflected 1-v for symmetric rigs, every other
// attribute copied). Rows name already-equal, missing-target (apply
// would create the value, flagged), no-source (source lacks the
// attribute, never invented) and self-target cases. Applying writes
// only changed rows through the existing engine setProgrammer API in
// the panel; this core never writes the programmer itself and
// nothing is transmitted. TX OFF. Honest limit: clone reads the
// captured programmer snapshot only, not cue/playback output or
// fixture profiles (profile-aware clone is a separate slice).
#include <string>
#include <vector>

namespace lumen::clone {

struct LiveRow {
    std::string fixture;
    std::string attribute;
    double value = 0.0;  // 0..1
};

struct PreviewRow {
    std::string fixture;    // target
    std::string attribute;
    bool hasLive = true;    // target live present
    double live = 0.0;
    bool hasSource = true;  // source live present
    double source = 0.0;    // raw source value
    double cloned = 0.0;    // value apply would write (mirror-aware)
    bool changed = false;
    // clone | already | missing-target | no-source | self
    std::string role;
};

class Engine {
public:
    Engine() = default;

    // Source + targets + scope + mode (undoable, validated, atomic).
    bool setSource(const std::string& fixture, std::string& err);
    bool setTargets(const std::vector<std::string>& fixtures,
                    std::string& err);
    bool setScope(const std::string& scope, std::string& err);
    bool setMode(const std::string& mode, std::string& err);  // copy|mirror

    std::string source() const { return source_; }
    const std::vector<std::string>& targets() const { return targets_; }
    std::string scope() const { return scope_; }
    std::string mode() const { return mode_; }
    static bool inScope(const std::string& scope,
                        const std::string& attribute);
    static double clonedValue(const std::string& mode,
                              const std::string& attribute, double v);

    // Live snapshot capture (undoable): begin clears, add validates
    // and refuses duplicates, finish keeps it even when empty.
    bool beginLive(std::string& err);
    bool addLive(const std::string& fixture, const std::string& attribute,
                 double value, std::string& err);
    bool finishLive(std::string& err);
    bool hasLive() const { return hasLive_; }
    int liveCount() const { return int(live_.size()); }

    std::vector<PreviewRow> previewRows() const;
    int changedCount() const;
    int alreadyCount() const;
    int missingCount() const;
    int noSourceCount() const;
    int selfCount() const;

    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    // LCL1 codec: SOURCE/SCOPE/MODE/TGT lines. Import is atomic and
    // undoable; malformed input changes nothing. Live snapshot is
    // not part of the codec (re-captured, never persisted).
    bool importText(const std::string& text, std::string& err);
    std::string stateJson() const;
    std::string report() const;  // human rows + LCL1 codec, TX OFF
    std::string summary() const;

private:
    struct Snapshot {
        std::string source;
        std::vector<std::string> targets;
        std::string scope = "all";
        std::string mode = "copy";
        std::vector<LiveRow> live;
        bool hasLive = false;
    };
    Snapshot snap() const;
    void restore(const Snapshot& s);
    void pushUndo();

    std::string source_;
    std::vector<std::string> targets_;
    std::string scope_ = "all";
    std::string mode_ = "copy";
    std::vector<LiveRow> live_;
    bool hasLive_ = false;
    bool capturing_ = false;
    std::vector<Snapshot> undo_, redo_;
};

}  // namespace lumen::clone
