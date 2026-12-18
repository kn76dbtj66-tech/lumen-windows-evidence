#pragma once
// LUMEN curves/timing: per-attribute cue timing depth.
//
// Resolution hierarchy (each field independently, last wins):
//   cue default < attribute class < attribute type (e.g. "Pan")
//   < fixture < cue part < fixture+attribute
// Every resolved field carries provenance ("class:Position", "part:2", ...)
// so UI/AI can explain *why* an attribute fades the way it does.
//
// Also: cue parts, delay/fade fan (stagger) over a selection with
// blocks/groups/wings, snap modes for discrete attributes, rate scaling,
// and a deterministic transition evaluator (virtual clock, seconds).
#include "lumen/curves/curves.hpp"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::curves {

enum class AttrClass { Intensity, Position, Color, Beam, Focus, Control, Other };
const char* attrClassName(AttrClass c);
std::optional<AttrClass> attrClassFromName(const std::string& name);

// One attribute of one fixture. Identity is (fixture, attribute); cls is
// descriptive metadata carried along for class-level timing.
struct AttrRef {
    int fixture = 0;
    std::string attribute;
    AttrClass cls = AttrClass::Other;
    bool operator<(const AttrRef& o) const {
        return fixture != o.fixture ? fixture < o.fixture : attribute < o.attribute;
    }
    bool operator==(const AttrRef& o) const {
        return fixture == o.fixture && attribute == o.attribute;
    }
    [[nodiscard]] std::string describe() const;  // "F12.Pan (Position)"
};

// How a discrete attribute (gobo, color wheel, prism...) moves during a
// fade. Fade = interpolate (wrong for wheels, right for continuous).
enum class SnapMode { Fade, SnapStart, SnapEnd, SnapAt };
const char* snapModeName(SnapMode m);
// Heuristic default for well-known attribute names (gobo/wheel/prism/
// strobe/macro/control -> SnapStart, shutter -> SnapEnd, else Fade).
SnapMode suggestedSnapMode(const std::string& attribute, AttrClass cls);

// Partial timing: unset fields inherit from lower layers.
struct TimingSpec {
    std::optional<double> delay;   // seconds >= 0, before fade starts
    std::optional<double> fade;    // seconds >= 0
    std::optional<Curve> curve;
    std::optional<SnapMode> snap;
    std::optional<double> snapAt;  // 0..1 progress, SnapMode::SnapAt only
    [[nodiscard]] bool empty() const {
        return !delay && !fade && !curve && !snap && !snapAt;
    }
};

struct ResolvedTiming {
    double delay = 0.0;
    double fade = 0.0;
    Curve curve;
    SnapMode snap = SnapMode::Fade;
    double snapAt = 0.5;
    // Provenance per field: "default", "class:Position", "attribute:Pan",
    // "fixture:12", "part:2", "fixture-attribute:12.Pan".
    std::string delayFrom = "default", fadeFrom = "default",
                curveFrom = "default", snapFrom = "default";
    [[nodiscard]] double total() const { return delay + fade; }
    [[nodiscard]] std::string describe() const;
    // Rate/fade-override scaling: delay and fade divided by rate (>0).
    [[nodiscard]] ResolvedTiming scaled(double rate) const;
};

struct CuePart {
    int id = 1;               // >= 1; part 0 is the implicit cue default
    std::string name;
    TimingSpec timing;
};

struct TimingLayers {
    // Cue default (concrete).
    double defaultDelay = 0.0;
    double defaultFade = 0.0;
    Curve defaultCurve;
    SnapMode defaultSnap = SnapMode::Fade;
    // Overrides, weakest to strongest.
    std::map<AttrClass, TimingSpec> byClass;
    std::map<std::string, TimingSpec> byAttribute;
    std::map<int, TimingSpec> byFixture;
    std::vector<CuePart> parts;
    std::map<AttrRef, int> partOf;  // attribute -> part id
    std::map<AttrRef, TimingSpec> byFixtureAttr;

    [[nodiscard]] ResolvedTiming resolve(const AttrRef& attr) const;
    // All diagnostics (negative times, bad curves, dangling part refs,
    // duplicate part ids, snapAt out of range...). Empty = valid.
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] bool valid() const { return validate().empty(); }
    // Longest delay+fade over the given attributes (cue duration), and
    // the attribute that determines it (nullopt for empty input).
    [[nodiscard]] std::pair<double, std::optional<AttrRef>>
    durationOver(const std::vector<AttrRef>& attrs) const;
    [[nodiscard]] std::string describe(const std::vector<AttrRef>& attrs) const;

    // Versioned text persistence (curve forms embedded via serializeCurve).
    [[nodiscard]] std::string serialize() const;
    Status deserialize(const std::string& text);
};

// ------------------------------------------------------------ fan / stagger
enum class FanMode {
    Linear,     // first -> last
    Reverse,    // last -> first
    CenterOut,  // center first, spreading to both ends
    EndsIn,     // both ends first, meeting in the center
    Wings,      // mirrored halves: symmetric pairs share timing
};
// Distribute delay (and optionally fade) across an ordered selection.
// blocks: consecutive items share a slot (blockSize items per slot).
// groups: item i takes slot (i % groupCount) — interleaved waves.
// Both combine: slot index is computed over blocks first, then grouped.
// Values interpolate delayFrom..delayTo / fadeFrom..fadeTo over slots;
// fadeTo < 0 means "keep each attribute's own fade" (reported as -1).
struct FanSpec {
    FanMode mode = FanMode::Linear;
    double delayFrom = 0.0, delayTo = 1.0;
    double fadeFrom = -1.0, fadeTo = -1.0;
    int blockSize = 1;
    int groupCount = 1;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct FanSlot { double delay = 0.0; double fade = -1.0; int slot = 0, slots = 1; };
std::vector<FanSlot> fanTimings(int count, const FanSpec& spec);
// Apply a fan to a selection as fixture-attribute overrides on top of
// existing layers (returns a modified copy; original untouched — undo).
TimingLayers applyFan(const TimingLayers& layers,
                      const std::vector<AttrRef>& selection, const FanSpec& spec);

// ------------------------------------------------------- transition engine
// One attribute moving from->to under resolved timing, started at startTime
// (virtual clock, seconds). Values are normalized 0..1 by convention but
// any finite range works (pan degrees etc. are the caller's business).
struct FadeJob {
    AttrRef attr;
    double from = 0.0, to = 0.0;
    ResolvedTiming timing;
    double startTime = 0.0;

    [[nodiscard]] double progressAt(double now) const;  // raw 0..1 (pre-curve)
    [[nodiscard]] double valueAt(double now) const;
    [[nodiscard]] bool started(double now) const { return now >= startTime + timing.delay; }
    [[nodiscard]] bool done(double now) const {
        return now >= startTime + timing.delay + timing.fade;
    }
    [[nodiscard]] double endTime() const { return startTime + timing.total(); }
    // Interrupt: new job from the value right now toward a new target.
    [[nodiscard]] FadeJob retarget(double now, double newTo,
                                   ResolvedTiming newTiming) const;
};

// A whole cue transition: many attribute jobs sharing a start time.
class CueTransition {
public:
    // Build from value maps. Attributes only in `to` fade from `fallback`
    // (default 0); attributes only in `from` are left alone unless
    // releaseMissing (then they fade to fallback with the same timing).
    static CueTransition build(const std::map<AttrRef, double>& from,
                               const std::map<AttrRef, double>& to,
                               const TimingLayers& layers, double startTime,
                               double fallback = 0.0, bool releaseMissing = false);
    void addJob(FadeJob job) { jobs_[job.attr] = std::move(job); }
    [[nodiscard]] const std::map<AttrRef, FadeJob>& jobs() const { return jobs_; }
    [[nodiscard]] std::map<AttrRef, double> valuesAt(double now) const;
    [[nodiscard]] std::optional<double> valueAt(const AttrRef& attr, double now) const;
    [[nodiscard]] bool allDone(double now) const;
    [[nodiscard]] double endTime() const;   // 0 when empty
    [[nodiscard]] double duration() const;  // endTime - earliest start
    // Capture current values (interrupt / GO mid-fade / preview).
    [[nodiscard]] std::map<AttrRef, double> capture(double now) const {
        return valuesAt(now);
    }
    [[nodiscard]] std::string describe(double now) const;  // AI explain hook

private:
    std::map<AttrRef, FadeJob> jobs_;
};

}  // namespace lumen::curves
