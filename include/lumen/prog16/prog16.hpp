#pragma once
// LUMEN prog16 — console programmer depth layer (depth 16).
//
// Five axes, deepened on top of prog15 (wheel slots / inhibit
// submasters / phase + tap tempo / A/B compare / frozen values)
// and everything below it (prog14 16-bit pairs, prog13 relative
// offsets, prog12 selection expressions, prog11 home values,
// prog10 channel functions, prog9 clipboard/filters, prog8
// chasers, prog7 timecode/macros/interlocks, prog6 cue sheet,
// prog5 worlds/transforms, prog4 preset pools/groups, prog3
// encoder banks, prog2 programmer desk/park/highlight):
//
//  1. Bitmap patterns: named grids of on/off cells painted onto
//     an ordered fixture list row-major (matrix / pixel-map
//     style), with flip/rotate/invert/wrap-shift transforms and
//     tiled application. Prog4's selection grid arranges
//     fixtures; a bitmap is the picture you paint with them.
//  2. Size masters: named bipolar scalers that shrink or
//     exaggerate how far values sit from a centre
//     (centre + (v-centre)*size). Prog15 inhibits only pull
//     values toward zero; a size master works around any centre
//     and can push past the original deviation (size > 1).
//  3. Look sequence: an ordered list of captured looks with a
//     live cursor — next/previous/go-to, loop / once /
//     ping-pong travel, and a blend plan toward the next look.
//     Prog11 snapshots are a library, prog15 A/B is two states,
//     prog8 chasers step fixtures; this steps whole looks.
//  4. Value watchdog: per-attribute allowed ranges plus an
//     optional forbidden band inside them (e.g. a strobe zone),
//     audited against programmer values with a nearest-legal
//     fix plan. Prog7 interlocks clamp resolved output last;
//     the watchdog is the programmer-side audit the operator
//     sees and fixes before anything is stored.
//  5. Attribute gangs: a master attribute drives a slave
//     attribute (slave = clamp(offset + ratio*master)) over a
//     fixture scope, chained through intermediate attributes
//     with cycle reporting. Prog13 mirror pairs link fixtures;
//     a gang links attributes on the same fixture.
//
// Self-contained C++20, no AI, demo/virtual values only: nothing
// here transmits anywhere. Desk edits delegate to prog15/prog14,
// so they stay blind-aware, park-aware, lock-aware,
// profile-aware, shaped, provenance-recorded and one undo step
// where they touch programmer values. Resolution delegates to
// prog15 unchanged (the prog7 safety interlocks still run last).
#include "lumen/prog15/prog15.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog16 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog15's report unchanged.
struct EditReport16 {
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

// ======================================================== bitmap patterns
// Rows of cells; '#'/'X'/'1' = on, '.'/'0'/' ' = off on input,
// always stored normalised to '#' and '.'. All rows share one
// width; dimensions are capped at 64x64.
struct BitmapPattern {
    std::string name;  // unique, case-insensitive
    std::vector<std::string> rows;
    std::string notes;
    bool operator==(const BitmapPattern&) const = default;
    [[nodiscard]] std::size_t width() const {
        return rows.empty() ? 0 : rows.front().size();
    }
    [[nodiscard]] std::size_t height() const { return rows.size(); }
    [[nodiscard]] std::size_t cellCount() const { return width() * height(); }
    [[nodiscard]] std::size_t onCount() const;
    // Out-of-range coordinates read as off.
    [[nodiscard]] bool cell(std::size_t x, std::size_t y) const;
    [[nodiscard]] std::vector<std::string> validate() const;
};

enum class BitmapOp {
    FlipHorizontal,
    FlipVertical,
    Rotate90,     // clockwise; width/height swap
    Invert,
    ShiftLeft,    // wrap-around shifts
    ShiftRight,
    ShiftUp,
    ShiftDown
};
std::string bitmapOpName(BitmapOp op);
std::optional<BitmapOp> bitmapOpFromName(const std::string& name);

class BitmapBook {
public:
    bool add(BitmapPattern pattern, bool replace = false);
    bool add(const std::string& name, std::vector<std::string> rows,
             bool replace = false);
    bool remove(const std::string& name);
    bool rename(const std::string& name, std::string newName);
    bool duplicate(const std::string& name, std::string newName);
    // Transform a stored pattern in place.
    bool transform(const std::string& name, BitmapOp op);
    // Set/clear one cell (bounds-checked).
    bool setCell(const std::string& name, std::size_t x, std::size_t y,
                 bool on);
    [[nodiscard]] const BitmapPattern* find(const std::string& name) const;
    [[nodiscard]] std::vector<BitmapPattern> list() const;  // by name
    [[nodiscard]] std::vector<BitmapPattern> search(
        const std::string& needle) const;  // name/notes
    [[nodiscard]] std::size_t size() const { return patterns_.size(); }
    void clear() { patterns_.clear(); }

    // Value plan: fixtures in order map onto cells row-major.
    // Fixtures past the last cell are skipped unless `tile`
    // repeats the pattern. Off cells write `offValue` unless
    // writeOff is false (then only on cells are written).
    // Invalid/duplicate fixture ids are dropped, order kept.
    [[nodiscard]] ValueMap planApply(const std::string& name,
                                     const std::vector<FixtureId>& fixtures,
                                     const std::string& attribute,
                                     double onValue = 1.0,
                                     double offValue = 0.0,
                                     bool writeOff = true,
                                     bool tile = false) const;
    // (fixtures that land on a cell, fixtures that do not).
    [[nodiscard]] std::pair<std::size_t, std::size_t> coverage(
        const std::string& name,
        const std::vector<FixtureId>& fixtures, bool tile = false) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<std::string, BitmapPattern>& all() const {
        return patterns_;
    }
    void setAll(std::map<std::string, BitmapPattern> all);
private:
    std::map<std::string, BitmapPattern> patterns_;  // key: lower name
};

// ========================================================== size masters
// Bipolar scaler around `center`: out = clamp01(center +
// (v-center)*size). size 1 = identity, 0 = everything at the
// centre, >1 exaggerates deviation. `attribute` empty = all.
struct SizeMaster {
    int id = 0;               // > 0
    std::string name;         // unique, case-insensitive
    std::set<FixtureId> fixtures;
    std::string attribute;    // normalised; "" = all attributes
    double center = 0.5;      // 0..1
    double size = 1.0;        // 0..2
    bool enabled = true;
    bool locked = false;      // refuses remove/size change w/o force
    std::string notes;
    bool operator==(const SizeMaster&) const = default;
    [[nodiscard]] double scaleValue(double value) const;
    [[nodiscard]] std::vector<std::string> validate() const;
};

class SizeBook {
public:
    bool add(SizeMaster master, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);
    bool rename(int id, std::string name);
    bool setSize(int id, double size, bool force = false);
    bool setCenter(int id, double center, bool force = false);
    bool setEnabled(int id, bool enabled);
    bool setLocked(int id, bool locked);
    bool addFixture(int id, FixtureId fixture);
    bool removeFixture(int id, FixtureId fixture);
    bool duplicate(int id, int newId, std::string name);
    [[nodiscard]] const SizeMaster* find(int id) const;
    [[nodiscard]] const SizeMaster* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<SizeMaster> list() const;  // by id
    [[nodiscard]] std::vector<SizeMaster> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return masters_.size(); }
    void clear() { masters_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    // One key through every enabled covering master, in id
    // order (each master sees the previous master's output).
    // Identity when nothing covers the key or value non-finite.
    [[nodiscard]] double scaleFor(FixtureId fixture,
                                  const std::string& attribute,
                                  double value) const;
    [[nodiscard]] bool covers(FixtureId fixture,
                              const std::string& attribute) const;
    // Scaled copy of `values`. With onlyAffected, just the keys
    // whose value actually moves — the bake plan.
    [[nodiscard]] ValueMap applyTo(const ValueMap& values,
                                   bool onlyAffected = false) const;
    [[nodiscard]] std::vector<std::pair<FixtureId, std::string>>
    affectedKeys(const ValueMap& values) const;
    [[nodiscard]] std::vector<SizeMaster> forFixture(
        FixtureId fixture) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, SizeMaster>& all() const {
        return masters_;
    }
    void setAll(std::map<int, SizeMaster> all);
private:
    std::map<int, SizeMaster> masters_;
    SizeMaster* findMut(int id);
};

// ========================================================= look sequence
enum class SequenceMode { Loop, Once, PingPong };
std::string sequenceModeName(SequenceMode m);
std::optional<SequenceMode> sequenceModeFromName(const std::string& name);

struct LookStep {
    std::string name;      // unique, case-insensitive
    ValueMap values;       // sanitised on capture
    double fadeBeats = 0.0;  // suggested crossfade length, >= 0
    std::string notes;
    bool operator==(const LookStep&) const = default;
    [[nodiscard]] std::size_t keyCount() const;
    [[nodiscard]] std::vector<std::string> validate() const;
};

class LookBook {
public:
    SequenceMode mode = SequenceMode::Loop;

    // Append a step (or replace the same-named step in place).
    bool addStep(LookStep step, bool replace = false);
    bool addStep(const std::string& name, const ValueMap& values,
                 double fadeBeats = 0.0, bool replace = false);
    bool insertStep(std::size_t index, LookStep step);
    bool removeStep(std::size_t index);
    bool removeStep(const std::string& name);
    bool moveStep(std::size_t from, std::size_t to);
    bool renameStep(std::size_t index, std::string name);
    bool duplicateStep(std::size_t index, std::string name);
    void clear();
    [[nodiscard]] const std::vector<LookStep>& steps() const {
        return steps_;
    }
    [[nodiscard]] std::size_t size() const { return steps_.size(); }
    [[nodiscard]] std::optional<std::size_t> indexOf(
        const std::string& name) const;
    [[nodiscard]] const LookStep* find(const std::string& name) const;

    // Cursor. -1 = nothing landed yet. next()/previous() move
    // per `mode` and return the landed index, or nullopt when
    // travel is refused (Once at an end, empty book). From -1,
    // next lands on 0 and previous on the last step.
    [[nodiscard]] int current() const { return current_; }
    [[nodiscard]] int direction() const { return direction_; }
    bool goTo(std::size_t index);
    bool goTo(const std::string& name);
    void resetCursor();
    std::optional<std::size_t> next();
    std::optional<std::size_t> previous();
    // Index next() would land on, without moving.
    [[nodiscard]] std::optional<std::size_t> peekNext() const;
    [[nodiscard]] std::optional<std::size_t> peekPrevious() const;
    [[nodiscard]] bool atEnd() const;    // Once mode, on last step
    [[nodiscard]] bool atStart() const;  // Once mode, on first step
    // 0..1 through the list (0 when nothing landed / one step).
    [[nodiscard]] double progress() const;

    // Value plans. planCurrent is the landed step (empty when
    // none). blendToNext crossfades current -> peekNext over
    // the union of keys (missing side = 0), t clamped; when
    // there is no next it is just the current step.
    [[nodiscard]] ValueMap planCurrent() const;
    [[nodiscard]] ValueMap blendToNext(double t) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    void setAll(std::vector<LookStep> steps, SequenceMode modeValue,
                int current, int direction);
private:
    std::vector<LookStep> steps_;
    int current_ = -1;
    int direction_ = 1;  // ping-pong travel direction
    static ValueMap sanitise(const ValueMap& values);
};

// ======================================================== value watchdog
enum class ViolationKind { BelowMin, AboveMax, InForbiddenBand };
std::string violationKindName(ViolationKind k);

struct RangeGuard {
    int id = 0;               // > 0
    std::string name;         // unique, case-insensitive
    std::string attribute;    // normalised, required
    double minValue = 0.0;    // allowed range, 0..1
    double maxValue = 1.0;
    // Optional forbidden band inside the allowed range;
    // disabled when forbiddenLow < 0.
    double forbiddenLow = -1.0;
    double forbiddenHigh = -1.0;
    std::set<FixtureId> fixtures;  // empty = every fixture
    bool enabled = true;
    bool locked = false;
    std::string notes;
    bool operator==(const RangeGuard&) const = default;
    [[nodiscard]] bool hasForbiddenBand() const {
        return forbiddenLow >= 0.0 && forbiddenHigh >= forbiddenLow;
    }
    [[nodiscard]] bool appliesTo(FixtureId fixture,
                                 const std::string& attr) const;
    // Nearest legal value to `value` under this guard alone.
    [[nodiscard]] double nearestLegal(double value) const;
    [[nodiscard]] std::vector<std::string> validate() const;
};

struct GuardViolation {
    FixtureId fixture = 0;
    std::string attribute;
    double value = 0.0;
    ViolationKind kind = ViolationKind::BelowMin;
    int guardId = 0;
    double suggested = 0.0;  // nearest legal under that guard
};

class WatchdogBook {
public:
    bool add(RangeGuard guard, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);
    bool rename(int id, std::string name);
    bool setEnabled(int id, bool enabled);
    bool setLocked(int id, bool locked);
    bool duplicate(int id, int newId, std::string name);
    [[nodiscard]] const RangeGuard* find(int id) const;
    [[nodiscard]] const RangeGuard* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<RangeGuard> list() const;  // by id
    [[nodiscard]] std::vector<RangeGuard> search(
        const std::string& needle) const;
    [[nodiscard]] std::vector<RangeGuard> guardsFor(
        const std::string& attribute) const;  // enabled only
    [[nodiscard]] std::size_t size() const { return guards_.size(); }
    void clear() { guards_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    // Every enabled guard's violations over `values`, sorted by
    // fixture / attribute / guard id. Non-finite values are
    // reported as BelowMin with suggestion = guard minimum.
    [[nodiscard]] std::vector<GuardViolation> check(
        const ValueMap& values) const;
    [[nodiscard]] bool isClean(const ValueMap& values) const {
        return check(values).empty();
    }
    // Fix plan: each violating key moved to a value legal under
    // every guard on it (guards applied in id order, iterated
    // to a fixed point, capped). Keys already legal are absent.
    [[nodiscard]] ValueMap planFix(const ValueMap& values) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, RangeGuard>& all() const {
        return guards_;
    }
    void setAll(std::map<int, RangeGuard> all);
private:
    std::map<int, RangeGuard> guards_;
    RangeGuard* findMut(int id);
};

// ========================================================= attribute gangs
// slave = clamp01(offset + ratio * master), per fixture.
struct AttrGang {
    int id = 0;               // > 0
    std::string name;         // unique, case-insensitive
    std::string master;       // normalised attribute
    std::string slave;        // normalised attribute, != master
    double ratio = 1.0;       // -4..4 (negative = inverted travel)
    double offset = 0.0;      // -1..1
    std::set<FixtureId> fixtures;  // empty = every fixture
    bool enabled = true;
    bool locked = false;
    std::string notes;
    bool operator==(const AttrGang&) const = default;
    [[nodiscard]] double drive(double masterValue) const;
    [[nodiscard]] bool appliesTo(FixtureId fixture) const {
        return fixtures.empty() || fixtures.count(fixture) > 0;
    }
    [[nodiscard]] std::vector<std::string> validate() const;
};

class GangBook {
public:
    bool add(AttrGang gang, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);
    bool rename(int id, std::string name);
    bool setRatio(int id, double ratio, bool force = false);
    bool setOffset(int id, double offset, bool force = false);
    bool setEnabled(int id, bool enabled);
    bool setLocked(int id, bool locked);
    bool duplicate(int id, int newId, std::string name);
    [[nodiscard]] const AttrGang* find(int id) const;
    [[nodiscard]] const AttrGang* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<AttrGang> list() const;  // by id
    [[nodiscard]] std::vector<AttrGang> search(
        const std::string& needle) const;
    [[nodiscard]] std::vector<AttrGang> driving(
        const std::string& slaveAttribute) const;  // enabled only
    [[nodiscard]] std::vector<AttrGang> drivenBy(
        const std::string& masterAttribute) const;  // enabled only
    [[nodiscard]] std::size_t size() const { return gangs_.size(); }
    void clear() { gangs_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    // Attribute cycles among enabled gangs (each cycle as the
    // sorted set of attributes in it). A cycle still plans —
    // passes are capped — but validate() reports it.
    [[nodiscard]] std::vector<std::vector<std::string>> cycles() const;

    // Slave value plan from `values`: a gang fires for each
    // in-scope fixture that has its master key. Gangs run in id
    // order and repeat until stable (chains propagate), capped
    // at gangs+1 passes so cycles terminate. Only slave keys
    // are returned; masters are never written.
    [[nodiscard]] ValueMap planFrom(const ValueMap& values) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, AttrGang>& all() const {
        return gangs_;
    }
    void setAll(std::map<int, AttrGang> all);
private:
    std::map<int, AttrGang> gangs_;
    AttrGang* findMut(int id);
};

// ----------------------------------------------------------------- facade
// Owns the prog15 desk plus bitmaps, size masters, look
// sequence, watchdog and gangs. Guarded edits delegate to
// prog14's applyValues (park / locks / profile / shaping /
// provenance), journal into the prog5 journal and are one undo
// step where they touch programmer values. Resolution delegates
// to prog15.
class Prog16Desk {
public:
    prog15::Prog15Desk prog15;
    BitmapBook bitmaps;
    SizeBook sizes;
    LookBook looks;
    WatchdogBook watchdog;
    GangBook gangs;

    Prog16Desk() = default;

    EditReport16 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport16 applyValues(const ValueMap& values, bool merge = true);

    // Bitmap against the selection (selection order = paint
    // order). Selected fixtures past the last cell count
    // skippedOther unless tiling.
    EditReport16 applyBitmapSelection(const std::string& name,
                                      const std::string& attribute,
                                      double onValue = 1.0,
                                      double offValue = 0.0,
                                      bool writeOff = true,
                                      bool tile = false);

    // Size masters against the programmer: preview is
    // read-only; bake writes the moved keys through prog14
    // (the masters themselves stay as they are).
    [[nodiscard]] ValueMap previewSized() const;
    EditReport16 bakeSizes();
    bool setSizeLevel(int id, double size, bool force = false);

    // Look sequence against the programmer. captureLook stores
    // active values as a step; go/next/previous land and write
    // the step; applyLookBlend writes the crossfade toward the
    // next step without advancing the cursor.
    bool captureLook(const std::string& name, double fadeBeats = 0.0,
                     bool replace = false);
    EditReport16 goLook(std::size_t index);
    EditReport16 goLook(const std::string& name);
    EditReport16 nextLook();
    EditReport16 previousLook();
    EditReport16 applyLookBlend(double t);

    // Watchdog against the programmer (active values).
    [[nodiscard]] std::vector<GuardViolation> watchdogViolations() const;
    EditReport16 fixWatchdog();

    // Gangs against the programmer: preview is the slave plan
    // from active values; apply writes it through prog14.
    [[nodiscard]] ValueMap previewGangs() const;
    EditReport16 applyGangs();

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog15.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog15.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog15.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog15.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    EditReport16 writePlan(const ValueMap& plan,
                           prog14::ProvenanceSource source,
                           const std::string& label, bool merge = true);
};

} // namespace lumen::prog16
