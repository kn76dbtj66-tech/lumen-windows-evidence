#pragma once
// Home / default values programmer tool (UI-core slice, Vega): the
// classic "Home" command. A home registry holds one default per
// attribute (editable, resettable); a captured live programmer
// snapshot + selection + attribute scope (all/dimmer/position/color/
// beam) produce a core-computed preview: live -> home per row, with
// already-home, missing-live (apply would create the value, flagged)
// and no-home-registered rows named, never invented. Applying writes
// only changed rows through the existing engine setProgrammer API in
// the panel; this core never writes the programmer itself and
// nothing is transmitted. TX OFF. Honest limit: defaults are
// per-attribute desk defaults, not per-fixture profile defaults
// (profile adoption is a separate slice).
#include <map>
#include <string>
#include <vector>

namespace lumen::home {

struct LiveRow {
    std::string fixture;
    std::string attribute;
    double value = 0.0;  // 0..1
};

struct PreviewRow {
    std::string fixture;
    std::string attribute;
    bool hasLive = true;
    double live = 0.0;
    bool hasHome = true;
    double home = 0.0;
    bool changed = false;
    std::string role;  // home | already | missing-live | no-home
};

class Engine {
public:
    Engine();

    // Selection + scope + home registry (undoable, validated, atomic).
    bool setSelection(const std::vector<std::string>& fixtures,
                      std::string& err);
    bool setScope(const std::string& scope, std::string& err);
    bool setHome(const std::string& attribute, double value,
                 std::string& err);
    bool removeHome(const std::string& attribute, std::string& err);
    bool resetHomes(std::string& err);

    const std::vector<std::string>& selection() const { return selection_; }
    std::string scope() const { return scope_; }
    const std::map<std::string, double>& homes() const { return homes_; }
    bool homeValue(const std::string& attribute, double& out) const;
    static std::map<std::string, double> defaultHomes();
    static bool inScope(const std::string& scope,
                        const std::string& attribute);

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
    int noHomeCount() const;

    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    // LHM1 codec: SCOPE/SEL/HOME lines. Import is atomic and
    // undoable; malformed input changes nothing. Live snapshot is
    // not part of the codec (re-captured, never persisted).
    bool importText(const std::string& text, std::string& err);
    std::string stateJson() const;
    std::string report() const;  // human rows + LHM1 codec, TX OFF
    std::string summary() const;

private:
    struct Snapshot {
        std::vector<std::string> selection;
        std::string scope = "all";
        std::map<std::string, double> homes;
        std::vector<LiveRow> live;
        bool hasLive = false;
    };
    Snapshot snap() const;
    void restore(const Snapshot& s);
    void pushUndo();

    std::vector<std::string> selection_;
    std::string scope_ = "all";
    std::map<std::string, double> homes_;
    std::vector<LiveRow> live_;
    bool hasLive_ = false;
    bool capturing_ = false;
    std::vector<Snapshot> undo_, redo_;
};

}  // namespace lumen::home
