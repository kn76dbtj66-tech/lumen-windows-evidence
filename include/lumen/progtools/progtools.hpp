#pragma once
// Programmer align/fan tools (UI-core slice, Vega): attribute-generic
// value distribution over the ordered fixture selection. The session
// captures current programmer values, computes a preview in core
// (align / fan / gradient / mirror / invert / shuffle / step) and
// never touches live output: the UI applies the preview through the
// existing engine setProgrammer API. Grid capture additionally stores
// the selgrid x/y coordinate per fixture: fan-x/fan-y distribute by
// coordinate (wings/blocks/groups shape the look, not raw order) and
// phase-x/phase-y compute a wrapped 0..360 effect-phase preview.
// Phase is NOT an attribute value: the panel sends it to the fx2
// effect editor (explicit distribution, CP379). Pure model, TX OFF.
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::progtools {

struct Row {
    std::string fixture;
    bool hasCurrent = false;
    double current = 0.0;   // 0..1 when hasCurrent
    bool hasPreview = false;
    double preview = 0.0;   // 0..1 when hasPreview
    bool clamped = false;   // raw preview fell outside 0..1
    bool hasGrid = false;   // selgrid coordinate captured
    double gridX = 0.0;     // 0..1 when hasGrid
    double gridY = 0.0;     // 0..1 when hasGrid
    bool hasPhase = false;  // phase-x/phase-y preview computed
    double phaseDeg = 0.0;  // 0..<360 when hasPhase, never applied
};

enum class Op {
    AlignFirst, AlignLast, AlignMean, AlignMin, AlignMax,
    Fan,       // a=center 0..1, b=spread 0..2 (edges center +/- b/2)
    Gradient,  // a=from 0..1, b=to 0..1
    Mirror,    // reverse current values along the selection order
    Invert,    // 1 - current
    Shuffle,   // deterministic Fisher-Yates, seed parameter
    Step,      // a=delta -1..1, clamped per fixture
    FanX,      // grid: a=center 0..1, b=spread 0..2 over selgrid x
    FanY,      // grid: a=center 0..1, b=spread 0..2 over selgrid y
    PhaseX,    // grid: a=offset cycles 0..1, b=spread cycles -4..4
    PhaseY,    // grid: same over selgrid y; wrapped, preview only
};

const char* opName(Op op);
bool opFromName(const std::string& name, Op& op);

class Session {
public:
    // Capture: begin(attribute) clears rows/preview (undoable), add()
    // validates fixture id / value and refuses duplicates, finish()
    // requires at least one fixture.
    bool beginCapture(const std::string& attribute, std::string& err);
    bool addFixture(const std::string& fixture, bool hasCurrent,
                    double current, std::string& err);
    // Grid variant: also stores the selgrid x/y (each 0..1).
    bool addFixtureGrid(const std::string& fixture, bool hasCurrent,
                        double current, double gridX, double gridY,
                        std::string& err);
    bool finishCapture(std::string& err);
    bool captured() const { return captured_; }
    const std::string& attribute() const { return attribute_; }
    const std::vector<Row>& rows() const { return rows_; }

    // Preview computation (undoable). Ops that read current values
    // refuse when any fixture has none (never invent a value).
    bool applyOp(Op op, double a, double b, std::uint32_t seed,
                 std::string& err);
    bool clearPreview(std::string& err);
    bool hasPreview() const;
    bool hasPhasePreview() const;
    int changedCount() const;   // preview != current (or no current)
    int clampedCount() const;
    int missingCount() const;   // fixtures without a current value
    int gridCount() const;      // fixtures with selgrid x/y
    const std::string& lastOp() const { return lastOp_; }

    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    std::string stateJson() const;
    std::string report() const;   // human rows + LPT1 codec, TX OFF
    std::string summary() const;

private:
    bool addFixtureImpl(const std::string& fixture, bool hasCurrent,
                        double current, bool hasGrid, double gridX,
                        double gridY, std::string& err);
    struct Snapshot {
        std::string attribute;
        std::vector<Row> rows;
        bool captured = false;
        std::string lastOp;
    };
    Snapshot snap() const;
    void restore(const Snapshot& s);
    void pushUndo();

    std::string attribute_;
    std::vector<Row> rows_;
    bool captured_ = false;
    bool capturing_ = false;
    std::string lastOp_;
    std::vector<Snapshot> undo_, redo_;
};

}  // namespace lumen::progtools
