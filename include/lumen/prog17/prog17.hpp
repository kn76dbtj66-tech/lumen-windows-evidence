#pragma once
// LUMEN prog17 — console programmer depth layer (depth 17).
//
// Five axes, deepened on top of prog16 (bitmap patterns / size
// masters / look sequence / value watchdog / attribute gangs)
// and everything below it (prog15 wheel slots/inhibits/phase,
// prog14 16-bit pairs/tracking/provenance, prog13 relative
// offsets/cue parts/aliases, prog12 selection expressions/
// shaping, prog11 home values/snapshots, prog10 channel
// functions/merge, prog9 clipboard/filters/locks, prog8
// chasers, prog7 timecode/macros/interlocks, prog6 cue sheet,
// prog5 worlds/transforms, prog4 preset pools/groups, prog3
// encoder banks, prog2 programmer desk/park/highlight):
//
//  1. Value layer stack: named value layers composited bottom
//     to top with per-layer blend mode (normal / add /
//     multiply / screen / max / min / difference), opacity,
//     mute and solo, previewed over a base map and baked
//     through the guarded path. Prog10 merge arbitrates
//     writers and prog15/16 scale values; a layer stack is a
//     stored composite the operator reorders and re-blends.
//  2. XY pads: a two-axis pad driving two attributes inside
//     per-axis ranges (optionally inverted), with four corner
//     looks bilinearly blended at the pad position. Prog3
//     encoders turn one attribute at a time; a pad moves a
//     pair — and the look between four corners — together.
//  3. Formula spread: a small arithmetic expression language
//     evaluated per fixture over an ordered selection
//     (i = index, n = count, x = i/(n-1), v = current value,
//     f = fixture id, pi, sin/cos/abs/min/max/clamp/...),
//     with parse errors reported by position. Prog12
//     expressions build selections and prog3 fan is linear;
//     a formula shapes values by position.
//  4. Focus aiming: fixture positions and named target
//     points in metres; pan/tilt for a fixture aiming at a
//     target from its pan/tilt travel ranges and home
//     offsets, with distance and out-of-travel reporting.
//     Stage modules place fixtures in 3D; this is the
//     programmer-side "point these at that" plan.
//  5. Falloff edits: spatial weights over an ordered
//     selection around a centre (linear / cosine / gaussian
//     / inverse-square / exponential profiles, radius in
//     steps), applied as a weighted delta or a weighted
//     blend toward a target value. Inhibits and size masters
//     scale whole sets uniformly; a falloff edit is strongest
//     at the centre and feathers out.
//
// Self-contained C++20, no AI, demo/virtual values only:
// nothing here transmits anywhere. Desk edits delegate to
// prog16/prog14, so they stay blind-aware, park-aware,
// lock-aware, profile-aware, shaped, provenance-recorded and
// one undo step where they touch programmer values.
// Resolution delegates to prog16 unchanged (the prog7 safety
// interlocks still run last).
#include "lumen/prog16/prog16.hpp"

#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog17 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog16's report unchanged.
struct EditReport17 {
    std::size_t applied = 0;
    std::size_t skippedParked = 0;
    std::size_t skippedLocked = 0;
    std::size_t skippedDenied = 0;  // active operator profile refused
    std::size_t skippedOther = 0;   // no entry / invalid input / ...
    std::size_t removed = 0;
    std::size_t shaped = 0;  // values moved by a prog12 shaping rule
    bool blind = false;
    [[nodiscard]] std::size_t skipped() const {
        return skippedParked + skippedLocked + skippedDenied + skippedOther;
    }
};

// ====================================================== value layer stack
enum class BlendMode {
    Normal,      // replace
    Add,         // clamp01(base + layer)
    Multiply,    // base * layer
    Screen,      // 1 - (1-base)(1-layer)
    Max,         // HTP-like, per key
    Min,
    Difference   // |base - layer|
};
std::string blendModeName(BlendMode m);
std::optional<BlendMode> blendModeFromName(const std::string& name);
// One key blended at opacity 0..1: lerp(base, blend(base, layer)).
double blendValue(BlendMode mode, double base, double layer,
                  double opacity);

struct ValueLayer {
    int id = 0;               // > 0
    std::string name;         // unique, case-insensitive
    ValueMap values;          // sanitised on add
    BlendMode mode = BlendMode::Normal;
    double opacity = 1.0;     // 0..1
    bool muted = false;
    bool solo = false;
    bool locked = false;      // refuses edit/remove without force
    std::string notes;
    bool operator==(const ValueLayer&) const = default;
    [[nodiscard]] std::size_t keyCount() const;
    [[nodiscard]] std::vector<std::string> validate() const;
};

class LayerBook {
public:
    // Layers composite in stack order (first = bottom). Adding
    // appends on top; insertAt places at an index (clamped).
    bool add(ValueLayer layer, bool replace = false, bool force = false);
    bool insertAt(std::size_t index, ValueLayer layer,
                  bool replace = false, bool force = false);
    bool remove(int id, bool force = false);
    bool rename(int id, std::string name);
    bool duplicate(int id, int newId, std::string name);
    bool moveLayer(std::size_t from, std::size_t to);
    bool moveUp(int id);    // toward the top
    bool moveDown(int id);  // toward the bottom
    bool setMode(int id, BlendMode mode, bool force = false);
    bool setOpacity(int id, double opacity, bool force = false);
    bool setMuted(int id, bool muted);
    bool setSolo(int id, bool solo);
    bool setLocked(int id, bool locked);
    bool setValues(int id, ValueMap values, bool force = false);
    void clearSolos();
    void clear() { layers_.clear(); }
    [[nodiscard]] const ValueLayer* find(int id) const;
    [[nodiscard]] const ValueLayer* findByName(
        const std::string& name) const;
    [[nodiscard]] std::optional<std::size_t> indexOf(int id) const;
    [[nodiscard]] const std::vector<ValueLayer>& list() const {
        return layers_;  // bottom -> top
    }
    [[nodiscard]] std::vector<ValueLayer> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return layers_.size(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    // A layer contributes when not muted and (no solo anywhere
    // or it is solo). Muted solo layers still silence the rest.
    [[nodiscard]] bool contributes(const ValueLayer& layer) const;
    [[nodiscard]] std::size_t contributingCount() const;

    // Composite over `base` (sanitised). A layer key with no
    // base key blends against 0. Only keys some contributing
    // layer touched are returned when onlyTouched, else the
    // full composite including untouched base keys.
    [[nodiscard]] ValueMap composite(const ValueMap& base = {},
                                     bool onlyTouched = false) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    void setAll(std::vector<ValueLayer> layers);
private:
    std::vector<ValueLayer> layers_;
    ValueLayer* findMut(int id);
    bool prepare(ValueLayer& layer, bool replace, bool force) const;
};

// ================================================================ XY pads
// Pad position (x, y) in 0..1 (y up). Axis attributes are
// written as low + pos*(high-low), inverted per axis on
// request. Corner looks (bottom-left, bottom-right, top-left,
// top-right) blend bilinearly over the union of their keys
// (missing corner key reads 0); axis attributes win over a
// corner key of the same name when both are planned.
enum class PadCorner { BottomLeft = 0, BottomRight, TopLeft, TopRight };
std::string padCornerName(PadCorner c);
std::optional<PadCorner> padCornerFromName(const std::string& name);

struct XyPad {
    int id = 0;               // > 0
    std::string name;         // unique, case-insensitive
    std::string attrX;        // normalised, required
    std::string attrY;        // normalised, required, != attrX
    double lowX = 0.0, highX = 1.0;  // axis ranges, 0..1, low <= high
    double lowY = 0.0, highY = 1.0;
    bool invertX = false, invertY = false;
    std::set<FixtureId> fixtures;  // empty = every fixture
    double x = 0.5, y = 0.5;       // current position, 0..1
    std::array<ValueMap, 4> corners;  // by PadCorner index
    bool locked = false;
    std::string notes;
    bool operator==(const XyPad&) const = default;
    [[nodiscard]] bool appliesTo(FixtureId fixture) const {
        return fixtures.empty() || fixtures.count(fixture) > 0;
    }
    [[nodiscard]] bool hasCorners() const;
    [[nodiscard]] std::pair<double, double> axisValues(
        double px, double py) const;  // (attrX value, attrY value)
    [[nodiscard]] std::vector<std::string> validate() const;
};

class PadBook {
public:
    bool add(XyPad pad, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);
    bool rename(int id, std::string name);
    bool duplicate(int id, int newId, std::string name);
    // Move the pad (clamped); locked pads refuse without force.
    bool setPosition(int id, double x, double y, bool force = false);
    bool nudge(int id, double dx, double dy, bool force = false);
    bool setCorner(int id, PadCorner corner, ValueMap values,
                   bool force = false);
    bool clearCorner(int id, PadCorner corner, bool force = false);
    bool setLocked(int id, bool locked);
    [[nodiscard]] const XyPad* find(int id) const;
    [[nodiscard]] const XyPad* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<XyPad> list() const;  // by id
    [[nodiscard]] std::vector<XyPad> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return pads_.size(); }
    void clear() { pads_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    // Value plan at (px, py) — the pad's own position when the
    // optionals are empty — for `fixtures` (deduped, scope
    // filtered; empty list = the pad's fixture scope, or
    // nothing when the scope is also empty). Corner blend is
    // included when includeCorners and corners exist.
    [[nodiscard]] ValueMap planAt(
        int id, const std::vector<FixtureId>& fixtures,
        std::optional<double> px = std::nullopt,
        std::optional<double> py = std::nullopt,
        bool includeCorners = true) const;
    // Bilinear corner blend alone at (px, py).
    [[nodiscard]] ValueMap cornerBlend(int id, double px,
                                       double py) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, XyPad>& all() const { return pads_; }
    void setAll(std::map<int, XyPad> all);
private:
    std::map<int, XyPad> pads_;
    XyPad* findMut(int id);
};

// ========================================================== formula spread
// Expression grammar (case-insensitive):
//   expr    := term (('+' | '-') term)*
//   term    := factor (('*' | '/' | '%') factor)*
//   factor  := ('-' | '+') factor | power
//   power   := atom ('^' factor)?          (right-associative)
//   atom    := number | variable | func '(' args ')' | '(' expr ')'
// Variables: i (0-based index), n (count), x (i/(n-1), 0 when
// n<2), v (current value, 0 when absent), f (fixture id), pi.
// Functions: sin cos tan asin acos atan sqrt abs floor ceil
// round exp log (1 arg, radians), min max pow atan2 (2 args),
// clamp(v, lo, hi) (3 args). Division/modulo by zero and
// non-finite results make that fixture's value an error, not
// a crash; plan() reports them and writes nothing for them.
struct FormulaVars {
    double i = 0.0, n = 1.0, x = 0.0, v = 0.0, f = 0.0;
};
struct FormulaResult {
    bool ok = false;
    double value = 0.0;      // raw result, unclamped
    std::string error;       // when !ok
    std::size_t errorPos = 0;
};
FormulaResult evaluateFormula(const std::string& expression,
                              const FormulaVars& vars);
// Parse-only check: ok when the expression is well-formed
// (evaluated once with neutral vars; runtime errors such as
// division by zero do not fail the parse check).
FormulaResult checkFormula(const std::string& expression);

struct FormulaPlan {
    ValueMap values;                    // clamped 0..1, ready to write
    std::vector<FixtureId> failed;      // runtime-error fixtures
    std::string error;                  // parse error, when values empty
    std::size_t errorPos = 0;
};
// Evaluate over an ordered fixture list (deduped). `current`
// supplies v per fixture for `attribute`.
FormulaPlan planFormula(const std::string& expression,
                        const std::vector<FixtureId>& fixtures,
                        const std::string& attribute,
                        const ValueMap& current = {});

struct FormulaPreset {
    std::string name;        // unique, case-insensitive
    std::string expression;
    std::string attribute;   // normalised, may be empty (any)
    std::string notes;
    bool operator==(const FormulaPreset&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

class FormulaBook {
public:
    // Refuses unparseable expressions.
    bool add(FormulaPreset preset, bool replace = false);
    bool add(const std::string& name, const std::string& expression,
             const std::string& attribute = "", bool replace = false);
    bool remove(const std::string& name);
    bool rename(const std::string& name, std::string newName);
    bool duplicate(const std::string& name, std::string newName);
    void clear() { presets_.clear(); }
    [[nodiscard]] const FormulaPreset* find(
        const std::string& name) const;
    [[nodiscard]] std::vector<FormulaPreset> list() const;  // by name
    [[nodiscard]] std::vector<FormulaPreset> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return presets_.size(); }
    // Seeded starting points (sine wave, ramp, alternate, ...).
    std::size_t useStarterPresets(bool replace = false);
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<std::string, FormulaPreset>& all()
        const {
        return presets_;
    }
    void setAll(std::map<std::string, FormulaPreset> all);
private:
    std::map<std::string, FormulaPreset> presets_;  // key: lower name
};

// =========================================================== focus aiming
// Metres, right-handed stage space: x stage-right, y up,
// z toward the audience. A fixture at home (pan/tilt value
// 0.5) points along -z (upstage) and level; pan rotates
// about y (positive pan value turns toward +x), tilt about x
// (positive tilt value aims up). Travel ranges are total
// degrees centred on home, shifted by the home offsets.
struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
    bool operator==(const Vec3&) const = default;
};

struct FixturePose {
    FixtureId fixture = 0;
    Vec3 position;                 // metres
    double panRangeDeg = 540.0;    // total travel, (0, 1440]
    double tiltRangeDeg = 270.0;   // total travel, (0, 720]
    double panHomeDeg = 0.0;       // home offset, -180..180
    double tiltHomeDeg = 0.0;      // home offset, -180..180
    std::string panAttr = "pan";   // normalised
    std::string tiltAttr = "tilt"; // normalised, != panAttr
    bool operator==(const FixturePose&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

struct FocusTarget {
    std::string name;  // unique, case-insensitive
    Vec3 position;     // metres
    std::string notes;
    bool operator==(const FocusTarget&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

struct AimResult {
    FixtureId fixture = 0;
    double pan = 0.5;        // 0..1, clamped to travel
    double tilt = 0.5;       // 0..1, clamped to travel
    double panDeg = 0.0;     // required, relative to home
    double tiltDeg = 0.0;    // required, relative to home
    double distance = 0.0;   // metres fixture -> target
    bool panInTravel = true;
    bool tiltInTravel = true;
    bool coincident = false;  // target at the fixture: pan/tilt home
    [[nodiscard]] bool inTravel() const {
        return panInTravel && tiltInTravel && !coincident;
    }
};

class FocusBook {
public:
    bool setPose(FixturePose pose, bool replace = true);
    bool removePose(FixtureId fixture);
    [[nodiscard]] const FixturePose* pose(FixtureId fixture) const;
    [[nodiscard]] std::vector<FixturePose> poses() const;  // by fixture
    [[nodiscard]] std::size_t poseCount() const { return poses_.size(); }

    bool addTarget(FocusTarget target, bool replace = false);
    bool addTarget(const std::string& name, Vec3 position,
                   bool replace = false);
    bool removeTarget(const std::string& name);
    bool renameTarget(const std::string& name, std::string newName);
    bool moveTarget(const std::string& name, Vec3 position);
    [[nodiscard]] const FocusTarget* target(
        const std::string& name) const;
    [[nodiscard]] std::vector<FocusTarget> targets() const;  // by name
    [[nodiscard]] std::vector<FocusTarget> searchTargets(
        const std::string& needle) const;
    [[nodiscard]] std::size_t targetCount() const {
        return targets_.size();
    }
    void clear() {
        poses_.clear();
        targets_.clear();
    }

    // Aim one posed fixture at a point / named target.
    [[nodiscard]] std::optional<AimResult> aim(FixtureId fixture,
                                               Vec3 point) const;
    [[nodiscard]] std::optional<AimResult> aimAt(
        FixtureId fixture, const std::string& targetName) const;
    // Aim many: posed fixtures only; unposed ids are reported.
    struct AimPlan {
        ValueMap values;                 // pan/tilt per fixture
        std::vector<AimResult> results;  // in input order
        std::vector<FixtureId> unposed;
        std::size_t outOfTravel = 0;
    };
    [[nodiscard]] AimPlan planAim(
        const std::vector<FixtureId>& fixtures, Vec3 point) const;
    [[nodiscard]] AimPlan planAimAt(
        const std::vector<FixtureId>& fixtures,
        const std::string& targetName) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<FixtureId, FixturePose>& allPoses()
        const {
        return poses_;
    }
    [[nodiscard]] const std::map<std::string, FocusTarget>& allTargets()
        const {
        return targets_;
    }
    void setAll(std::map<FixtureId, FixturePose> poses,
                std::map<std::string, FocusTarget> targets);
private:
    std::map<FixtureId, FixturePose> poses_;
    std::map<std::string, FocusTarget> targets_;  // key: lower name
};

// ============================================================ falloff edits
enum class FalloffProfile {
    Linear,        // 1 - d/radius
    Cosine,        // 0.5*(1+cos(pi*d/radius))
    Gaussian,      // exp(-(d/sigma)^2), sigma = radius/2
    InverseSquare, // 1/(1+(d/radius)^2)
    Exponential    // exp(-d/radius)
};
std::string falloffProfileName(FalloffProfile p);
std::optional<FalloffProfile> falloffProfileFromName(
    const std::string& name);
// Weight at step-distance d for a radius in steps. Profiles
// with a hard edge (linear/cosine) reach 0 at d >= radius;
// the smooth tails (gaussian/inverse-square/exponential) are
// cut to 0 beyond 3*radius so plans stay finite. Radius <= 0
// means only the centre (weight 1 at d=0, else 0).
double falloffWeight(FalloffProfile profile, double distance,
                     double radius);

struct FalloffSpec {
    FalloffProfile profile = FalloffProfile::Cosine;
    double radius = 4.0;     // steps, 0..512
    double strength = 1.0;   // 0..2, multiplies every weight (clamped)
    bool wrap = false;       // distance wraps around the list ends
    bool operator==(const FalloffSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

// Weights per fixture over an ordered list (deduped) around a
// centre index (clamped into range). Zero-weight fixtures are
// omitted unless includeZero.
std::map<FixtureId, double> falloffWeights(
    const std::vector<FixtureId>& fixtures, std::size_t centerIndex,
    const FalloffSpec& spec, bool includeZero = false);
// Same, centred on a fixture id (empty when not in the list).
std::map<FixtureId, double> falloffWeightsAt(
    const std::vector<FixtureId>& fixtures, FixtureId center,
    const FalloffSpec& spec, bool includeZero = false);
// Weighted delta: value = clamp01(current + delta*weight);
// fixtures with no current key start from 0 when createMissing,
// else are skipped.
ValueMap planFalloffDelta(const std::vector<FixtureId>& fixtures,
                          std::size_t centerIndex,
                          const std::string& attribute, double delta,
                          const FalloffSpec& spec,
                          const ValueMap& current = {},
                          bool createMissing = true);
// Weighted blend toward a target: lerp(current, target, weight).
ValueMap planFalloffBlend(const std::vector<FixtureId>& fixtures,
                          std::size_t centerIndex,
                          const std::string& attribute, double target,
                          const FalloffSpec& spec,
                          const ValueMap& current = {},
                          bool createMissing = true);

// ----------------------------------------------------------------- facade
// Owns the prog16 desk plus layers, pads, formulas, focus and
// the current falloff spec. Guarded edits delegate to prog14's
// applyValues (park / locks / profile / shaping / provenance),
// journal into the prog5 journal and are one undo step where
// they touch programmer values. Resolution delegates to prog16.
class Prog17Desk {
public:
    prog16::Prog16Desk prog16;
    LayerBook layers;
    PadBook pads;
    FormulaBook formulas;
    FocusBook focus;
    FalloffSpec falloff;

    Prog17Desk() = default;

    EditReport17 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport17 applyValues(const ValueMap& values, bool merge = true);

    // Layers against the programmer: preview composites over
    // active values (read-only); bake writes the touched keys;
    // capture stores active values as a new top layer.
    [[nodiscard]] ValueMap previewLayers() const;
    EditReport17 bakeLayers();
    bool captureLayer(const std::string& name,
                      BlendMode mode = BlendMode::Normal,
                      double opacity = 1.0);

    // XY pad against the selection (pad scope when the
    // selection is empty). movePad sets the position then
    // writes; applyPad writes the current position.
    EditReport17 applyPad(int id, bool includeCorners = true);
    EditReport17 movePad(int id, double x, double y,
                         bool includeCorners = true);

    // Formula over the selection (v = current active value).
    // Parse failure writes nothing and counts skippedOther.
    EditReport17 applyFormulaSelection(const std::string& expression,
                                       const std::string& attribute);
    EditReport17 applyFormulaPreset(const std::string& presetName,
                                    const std::string& attribute = "");

    // Focus aiming: selection when non-empty, else every posed
    // fixture. Unposed selected fixtures count skippedOther.
    EditReport17 aimSelectionAt(const std::string& targetName);
    EditReport17 aimSelectionAtPoint(Vec3 point);
    [[nodiscard]] FocusBook::AimPlan previewAim(
        const std::string& targetName) const;

    // Falloff edits over the selection around a centre index
    // (or the selection's middle when centre < 0).
    EditReport17 falloffDeltaSelection(const std::string& attribute,
                                       double delta, int center = -1);
    EditReport17 falloffBlendSelection(const std::string& attribute,
                                       double target, int center = -1);
    [[nodiscard]] std::map<FixtureId, double> selectionWeights(
        int center = -1) const;

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog16.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog16.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog16.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog16.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped,
                 bool ok = true);
    EditReport17 writePlan(const ValueMap& plan,
                           prog14::ProvenanceSource source,
                           const std::string& label, bool merge = true);
    [[nodiscard]] std::vector<FixtureId> selectionIds() const;
    [[nodiscard]] ValueMap activeValues() const;
};

} // namespace lumen::prog17
