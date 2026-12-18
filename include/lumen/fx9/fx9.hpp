#pragma once
// LUMEN fx9 — effect proofing layer (depth 9): rig translation, offline
// bake/rehearsal, safety audit and cue-stack playback.
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx2..fx7 GENERATE effect values, fx8 PERFORMS them live (lifecycle,
// arbitration, masters, limiters, timeline). fx9 PROVES a show before it
// goes live and adapts it to the real rig:
//   * Rig translation — canonical frames are adapted per fixture to what
//     the hardware can actually do: unsupported attributes dropped,
//     virtual dimmer folded into colour, RGB->CMY, RGB->colour-wheel
//     nearest slot, amber folding, pan/tilt usable-range + inversion,
//     strobe/zoom physical clamps, dimmer/colour gamma, power estimate.
//   * Offline bake — an fx8 show is rendered deterministically frame by
//     frame (caller-fed contributions, timed commands) into a BakedShow9
//     with a content hash; bakes compare cell-by-cell for golden-frame
//     regression testing, and summarise per-attribute/fixture activity.
//   * Safety audit — a bake is audited offline (the fx8 limiter clamps
//     live; fx9 reports): flash rate per fixture, simultaneous strobe
//     fixtures, estimated power, pan/tilt slew, blackout/full-on runs,
//     dead and always-on fixtures. Findings carry severity/time/fixture.
//   * Cue stack — numbered cues (fractional numbers, follow/hang triggers,
//     block cues, MIB flag, per-action delay) driving fx8 instances, with
//     tracking-state resolution, state-restore on back/goto, cue-list
//     diff, analysis and atomic text interchange.
// Cook the translator once, then translate() allocation-free. Everything
// is deterministic: same defs + inputs = same frames, hashes and findings.
//
// Performance contract: Translator9::translate() performs ZERO heap
// allocations. Budget: 1000 fixtures x 8 attributes < 0.5 ms/frame
// (kPerfBudgetTranslateMs1000, benchmarked in tests/fx9). Audit budget:
// 60 s at 30 fps x 256 fixtures < 50 ms (kPerfBudgetAuditMs).
#include "lumen/fx8/fx8.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx9 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;

inline constexpr double kPerfBudgetTranslateMs1000 = 0.5; // 1000 fx x 8 attrs
inline constexpr double kPerfBudgetAuditMs = 50.0;        // 1800 fr x 256 fx
inline constexpr double kCanonicalStrobeHz = 25.0; // strobe attr 1.0 == 25 Hz
inline constexpr double kCanonicalZoomMinDeg = 3.0;
inline constexpr double kCanonicalZoomMaxDeg = 60.0;
inline constexpr std::size_t kMaxProfiles = 256;
inline constexpr std::size_t kMaxCues = 4096;
inline constexpr std::size_t kMaxBakeCells = 64'000'000; // frames x cells cap

// ------------------------------------------------------------- rig profiles
enum class ColorMix9 { None, Rgb, Rgbw, Cmy, Wheel, FixedWhite };
[[nodiscard]] std::string_view colorMixName(ColorMix9 m) noexcept;
[[nodiscard]] bool colorMixFromName(std::string_view name, ColorMix9& out) noexcept;

struct WheelSlot9 {
    std::string name;
    double r = 1, g = 1, b = 1; // slot colour, for nearest-slot snapping
    bool operator==(const WheelSlot9&) const = default;
};

// What one fixture type can actually do. `attributes` lists the canonical
// columns the fixture accepts (empty = every known attribute); anything
// else driven into it is dropped by the translator. For Cmy fixtures the
// Red/Green/Blue columns carry Cyan/Magenta/Yellow after translation, so
// list them. hasDimmer=false means a virtual dimmer: intensity is folded
// into the colour channels (or synthesises white when no colour is driven).
struct FixtureProfile9 {
    std::string name = "Generic";
    std::vector<AttributeId> attributes;
    bool hasDimmer = true;
    ColorMix9 colorMix = ColorMix9::Rgbw;
    std::vector<WheelSlot9> wheel;      // ColorMix9::Wheel slots, in order
    double panRangeDeg = 540, tiltRangeDeg = 270;
    double panUsable = 1.0, tiltUsable = 1.0; // centred usable fraction 0..1
    bool invertPan = false, invertTilt = false;
    double maxStrobeHz = 20.0;          // physical strobe ceiling
    double dimmerGamma = 1.0, colorGamma = 1.0;
    double powerW = 100.0, idlePowerW = 5.0;
    double zoomMinDeg = 5.0, zoomMaxDeg = 50.0;
    [[nodiscard]] bool supports(AttributeId a) const noexcept;
    [[nodiscard]] std::vector<Issue> validate() const;
    bool operator==(const FixtureProfile9&) const = default;
};
// Original starter profiles (generic types, no manufacturer data).
[[nodiscard]] std::vector<FixtureProfile9> factoryProfiles();
[[nodiscard]] const FixtureProfile9* profileByName(
    const std::vector<FixtureProfile9>& profiles, std::string_view name) noexcept;

class Rig9 {
public:
    std::string name = "Rig";
    std::vector<FixtureProfile9> profiles;
    std::vector<int> assignment; // profile index per fixture; empty = all 0

    int addProfile(FixtureProfile9 p);            // index or -1 if full
    bool assign(std::size_t fixture, int profile);
    std::size_t assignRange(std::size_t begin, std::size_t end, int profile);
    [[nodiscard]] int profileIndexFor(std::size_t fixture) const noexcept;
    [[nodiscard]] const FixtureProfile9* profileFor(std::size_t fixture) const noexcept;
    [[nodiscard]] std::vector<Issue> validate(int fixtureCount) const;
    bool operator==(const Rig9&) const = default;
};

struct TranslateStats9 {
    int drivenCells = 0;       // input cells that were driven (not NaN)
    int droppedCells = 0;      // driven but unsupported / unrepresentable
    int convertedCells = 0;    // colour-mix conversions (CMY/wheel/amber/white)
    int clampedCells = 0;      // range/gamma/strobe/zoom/pan-tilt adjustments
    int virtualDimmerCells = 0;// colour cells scaled by a virtual dimmer
    int wheelSnaps = 0;        // fixtures snapped to a wheel slot this frame
};

struct TranslatorResult9;
class Translator9 {
public:
    Translator9() = default;
    [[nodiscard]] bool valid() const noexcept { return fixtureCount_ > 0; }
    [[nodiscard]] int fixtureCount() const noexcept { return fixtureCount_; }
    [[nodiscard]] std::span<const AttributeId> attributes() const noexcept {
        return attrs_;
    }
    // Adapt one canonical frame to the rig. in/out are row-major
    // [fixtures x attributes], NaN = not driven; `out` may alias `in`.
    // Undriven cells stay NaN except where a conversion must drive them
    // (CMY needs all three channels; virtual dimmer synthesises white).
    // Zero allocations. `stats` (optional) is reset then filled.
    void translate(std::span<const double> in, std::span<double> out,
                   TranslateStats9* stats = nullptr) noexcept;
    // Estimated electrical draw of a (translated) frame, watts: idle plus
    // intensity-scaled draw per fixture. Intensity = dimmer if driven,
    // else the brightest colour channel, else 0.
    [[nodiscard]] double powerEstimate(std::span<const double> frame) const noexcept;

private:
    friend TranslatorResult9 cookTranslator(const Rig9& rig, int fixtureCount,
                                            std::span<const AttributeId> attributes);
    int fixtureCount_ = 0;
    std::vector<AttributeId> attrs_;
    std::vector<FixtureProfile9> profiles_;
    std::vector<int> fixtureProfile_;   // per fixture
    std::vector<char> support_;         // fixtures x columns
    std::vector<double> rowScratch_;    // one row, for alias safety
    int colDimmer_ = -1, colPan_ = -1, colTilt_ = -1, colR_ = -1, colG_ = -1,
        colB_ = -1, colW_ = -1, colA_ = -1, colUv_ = -1, colStrobe_ = -1,
        colZoom_ = -1, colWheel_ = -1;
};
struct TranslatorResult9 {
    bool ok = false;
    std::vector<Issue> issues;
    Translator9 translator;
};
// Any error (bad assignment, invalid profile, empty rig/columns) fails the
// cook: a half-translated rig would silently misrepresent the show.
[[nodiscard]] TranslatorResult9 cookTranslator(
    const Rig9& rig, int fixtureCount, std::span<const AttributeId> attributes);

// ------------------------------------------------------------------- bake
struct BakeCommand9 {
    double atSec = 0;
    fx8::CommandKind kind = fx8::CommandKind::Go;
    int instance = -1; // -1 only meaningful for ReleaseAll
    bool operator==(const BakeCommand9&) const = default;
};
struct BakeConfig9 {
    double durationSec = 10.0;
    double fps = 30.0;
    double bpm = 120.0;              // beat position fed to fx8 evaluate
    bool goAllAtStart = true;        // go every instance before frame 0
    std::vector<double> base;        // cells; empty = zeros
    std::vector<BakeCommand9> commands; // fired in time order before a frame
};
// Fills the contribution frame [instances x fixtures x attributes] for one
// bake frame (pre-filled with NaN = not driven). May be empty: then the
// bake is base-only. Called once per frame, in order, deterministically.
using ContributionFn9 =
    std::function<void(int frame, double tSec, std::span<double> contributions)>;

struct BakedShow9 {
    int fixtureCount = 0;
    std::vector<AttributeId> attributes;
    double fps = 30.0;
    int frameCount = 0;
    std::vector<double> frames;              // frameCount x fixtures x attrs
    std::vector<fx8::FrameStats8> stats;     // per frame (empty for makeBake)
    std::uint64_t hash = 0;                  // FNV-1a over quantised cells
    [[nodiscard]] std::size_t cells() const noexcept {
        return static_cast<std::size_t>(fixtureCount) * attributes.size();
    }
    [[nodiscard]] double durationSec() const noexcept {
        return fps > 0 ? frameCount / fps : 0.0;
    }
    [[nodiscard]] std::span<const double> frame(int i) const noexcept;
    [[nodiscard]] double at(int frame, int fixture, int attrCol) const noexcept;
    [[nodiscard]] int attrColumn(AttributeId a) const noexcept; // -1 if absent
};
struct BakeResult9 {
    bool ok = false;
    std::vector<Issue> issues;
    BakedShow9 baked;
};
// Render an fx8 show offline. Deterministic for a deterministic provider.
[[nodiscard]] BakeResult9 bakeShow(const fx8::Show8& show,
                                   const fx8::CookContext8& ctx,
                                   const BakeConfig9& cfg,
                                   ContributionFn9 provider = {});
// Wrap caller-rendered frames (audit/compare input); computes the hash.
[[nodiscard]] BakedShow9 makeBake(int fixtureCount,
                                  std::vector<AttributeId> attributes, double fps,
                                  std::vector<double> frames);
[[nodiscard]] std::uint64_t hashFrames(std::span<const double> frames) noexcept;

struct BakeDiff9 {
    bool comparable = false;   // same shape/attributes
    bool identical = false;    // hash equal (bit-exact at 1e-6 quantisation)
    bool passed = false;       // comparable && maxDelta <= tolerance
    double tolerance = 0;
    double maxDelta = 0, meanDelta = 0;
    long long diffCells = 0, totalCells = 0;
    int firstDiffFrame = -1;
    std::vector<std::pair<AttributeId, double>> perAttrMax; // sorted by attr
};
// Golden-frame regression comparison. NaN vs value counts as a full diff.
[[nodiscard]] BakeDiff9 compareBakes(const BakedShow9& a, const BakedShow9& b,
                                     double tolerance = 1e-6);

struct AttrBakeStats9 {
    AttributeId attribute = 0;
    double min = 0, max = 0, mean = 0;  // over driven cells
    double drivenFraction = 0;          // driven cells / all cells
};
struct FixtureBakeStats9 {
    int fixture = 0;
    double peakDimmer = 0, meanDimmer = 0, activity = 0; // activity: mean |delta|
};
struct BakeStats9 {
    std::vector<AttrBakeStats9> perAttr;
    std::vector<FixtureBakeStats9> perFixture;
    double peakOverall = 0, meanOverall = 0;
    int busiestFrame = -1, quietestFrame = -1; // by mean dimmer (or overall)
};
[[nodiscard]] BakeStats9 bakeStats(const BakedShow9& baked);
// Evenly spaced frame indices for a thumbnail strip (<= maxFrames, sorted,
// always includes first and last frame when maxFrames >= 2).
[[nodiscard]] std::vector<int> sampleBakeFrames(const BakedShow9& baked,
                                                int maxFrames);

// ------------------------------------------------------------------ audit
enum class Severity9 { Info, Warn, Fail };
[[nodiscard]] std::string_view severityName(Severity9 s) noexcept;

// Offline audit thresholds. A limit < 0 disables that check. This reports;
// it never modifies frames (live clamping is fx8's limiter). Not a
// certified photosensitivity safeguard — a model of common guidance.
struct AuditConfig9 {
    double maxFlashesPerSec = 3.0;   // per fixture, rolling 1 s window
    double flashThreshold = 0.5;     // dimmer rising-crossing level
    int maxStrobeFixtures = -1;      // simultaneous fixtures with strobe on
    double strobeAttrThreshold = 0.05;
    double maxPowerW = -1;           // needs a Translator9 for profiles
    double maxSlewPerSec = -1;       // pan/tilt fraction per second
    double maxBlackoutSec = -1;      // all fixtures dark, sustained
    double blackoutThreshold = 0.02;
    double maxFullOnSec = -1;        // >=95% fixtures at full, sustained
    double fullOnThreshold = 0.98;
    double maxMeanDimmer = -1;       // whole-bake mean dimmer ceiling
    bool deadFixtureWarn = true;     // dimmer never rises
    bool alwaysOnWarn = true;        // dimmer never drops
    int maxFindings = 200;           // findings are capped; see truncated
    bool operator==(const AuditConfig9&) const = default;
};
// Original audit presets: Theatre Safe / Club / Broadcast / Strict.
[[nodiscard]] std::vector<std::pair<std::string, AuditConfig9>>
factoryAuditProfiles();
[[nodiscard]] bool auditProfileByName(std::string_view name, AuditConfig9& out);

struct Finding9 {
    Severity9 severity = Severity9::Info;
    std::string code;      // e.g. "flash-rate", "power", "dead-fixture"
    double atSec = 0;
    int fixture = -1;      // -1 = whole rig
    AttributeId attribute = attr::Dimmer;
    double value = 0, limit = 0;
    std::string message;
};
struct AuditReport9 {
    std::vector<Finding9> findings;
    int infoCount = 0, warnCount = 0, failCount = 0;
    bool truncated = false;          // maxFindings hit; counts still exact
    int maxFlashesObserved = 0;      // worst fixture, any rolling 1 s
    int worstFlashFixture = -1;
    long long flashViolations = 0;   // crossings that broke the limit
    int maxStrobeFixturesObserved = 0;
    double peakPowerW = 0, meanPowerW = 0; // 0 unless translator supplied
    double maxSlewObserved = 0;
    double longestBlackoutSec = 0, longestFullOnSec = 0;
    double meanDimmer = 0;
    std::vector<int> deadFixtures, alwaysOnFixtures;
    [[nodiscard]] bool passed() const noexcept { return failCount == 0; }
    [[nodiscard]] std::string summary() const;
};
// Audit a bake. `translator` (optional) enables power estimation using the
// rig profiles; without it a configured power limit yields a Warn finding
// ("power-not-evaluated") rather than a silent pass.
[[nodiscard]] AuditReport9 auditBake(const BakedShow9& baked,
                                     const AuditConfig9& cfg,
                                     const Translator9* translator = nullptr);

// --------------------------------------------------------------- cue stack
enum class CueTrigger9 { Manual, Follow, Hang };
[[nodiscard]] std::string_view cueTriggerName(CueTrigger9 t) noexcept;
[[nodiscard]] bool cueTriggerFromName(std::string_view name, CueTrigger9& out) noexcept;

struct CueAction9 {
    int instance = -1;          // index into the fx8 show
    std::string instanceName;   // label / cross-check (may be empty)
    fx8::CommandKind command = fx8::CommandKind::Go;
    double level = -1;          // >=0: also setTemp(level) after the command
    double delaySec = 0;        // fire this long after the cue GO
    bool operator==(const CueAction9&) const = default;
};
// One cue. fadeSec is the cue's nominal fade: it drives follow timing and
// player progress; instance fades themselves remain fx8 InstanceDef timing
// (the cue fires commands, fx8 shapes the levels). block=true stops
// tracking: state resolution restarts from black at this cue. mib is the
// move-in-black flag (metadata for the caller/programmer layer).
struct Cue9 {
    double number = 1.0;        // fractional numbers allowed (1, 1.5, 2...)
    std::string name;
    double fadeSec = 3.0;
    double delaySec = 0.0;      // whole-cue delay after GO
    CueTrigger9 trigger = CueTrigger9::Manual;
    double followSec = 0.0;     // Follow: after prev fade; Hang: after prev GO
    bool block = false;
    bool mib = false;
    std::string notes;
    std::vector<CueAction9> actions;
    [[nodiscard]] std::vector<Issue> validate() const;
    bool operator==(const Cue9&) const = default;
};

class CueList9 {
public:
    std::string name = "Cue List";
    std::vector<Cue9> cues;     // kept sorted by number

    int insert(Cue9 cue);                       // index, or -1 dup/full
    bool remove(std::size_t index);
    bool removeByNumber(double number);
    int duplicate(std::size_t index, double newNumber);
    std::size_t renumber(double start = 1.0, double step = 1.0);
    [[nodiscard]] Cue9* at(std::size_t index) noexcept;
    [[nodiscard]] const Cue9* at(std::size_t index) const noexcept;
    [[nodiscard]] int indexOfNumber(double number) const noexcept; // -1 none
    [[nodiscard]] std::vector<std::size_t> search(std::string_view query) const;
    [[nodiscard]] std::vector<Issue> validate() const;
    bool operator==(const CueList9&) const = default;
};
// Original example cue list (instances 0..2) for docs/tests/UI seeding.
[[nodiscard]] CueList9 factoryCueList();

// Tracking: the state the rig is in after cue `index`, replaying actions
// from the top (block cues reset first). Levels are temp/go targets.
struct TrackedState9 {
    std::map<int, double> levels;  // instance -> level (0 = off)
    std::map<int, bool> running;   // instance -> go'd and not released
};
[[nodiscard]] TrackedState9 trackedStateAt(const CueList9& list, std::size_t index);

struct CueDiff9 {
    std::vector<double> added, removed, changed; // cue numbers, sorted
    int actionChanges = 0;                       // actions added/removed/edited
    [[nodiscard]] bool identical() const noexcept {
        return added.empty() && removed.empty() && changed.empty();
    }
};
[[nodiscard]] CueDiff9 diffCueLists(const CueList9& a, const CueList9& b);

struct CueListAnalysis9 {
    int cues = 0, actions = 0, followCount = 0, hangCount = 0;
    int blockCount = 0, mibCount = 0, emptyCues = 0;
    double estimatedDurationSec = 0; // fades + follow/hang chain (manual = fade)
    std::vector<int> instancesUsed;  // sorted, unique
    std::vector<std::string> warnings;
};
[[nodiscard]] CueListAnalysis9 analyzeCueList(const CueList9& list);

struct CueEvent9 {
    double atSec = 0;      // player clock
    int cueIndex = -1;
    std::string what;      // "go", "follow-go", "back", "goto", "action", ...
};
// Plays a cue list into a cooked fx8 show. go() applies the standby cue's
// actions (delayed ones queue and fire from advance()); follow/hang cues
// auto-fire from advance(). back()/gotoCue() restore the tracked state of
// the target cue exactly (unmentioned instances are stomped and their temp
// cleared) — the console "back" behaviour. The list and show must outlive
// the player; the player never owns output, it only issues fx8 commands.
class CuePlayer9 {
public:
    CuePlayer9(const CueList9& list, fx8::CookedShow8& show) noexcept
        : list_(&list), show_(&show) {}
    bool go();                       // fire standby cue
    bool back();                     // restore previous cue's tracked state
    bool gotoCue(double number);     // restore that cue's tracked state
    bool gotoIndex(std::size_t index);
    void advance(double dtSec);      // delayed actions + follow/hang timers
    void reset() noexcept;           // standby = first cue, timers cleared
    [[nodiscard]] int activeIndex() const noexcept { return active_; }
    [[nodiscard]] int standbyIndex() const noexcept { return standby_; }
    [[nodiscard]] double clockSec() const noexcept { return clock_; }
    [[nodiscard]] double progress01() const noexcept; // active cue fade
    [[nodiscard]] std::size_t pendingActions() const noexcept {
        return pending_.size();
    }
    [[nodiscard]] std::span<const CueEvent9> events() const noexcept {
        return events_;
    }

private:
    struct Pending { double dueInSec; CueAction9 action; int cueIndex; };
    const CueList9* list_;
    fx8::CookedShow8* show_;
    int active_ = -1, standby_ = 0;
    double clock_ = 0, activeElapsed_ = 0;
    double followInSec_ = -1;        // <0 = not armed
    std::vector<Pending> pending_;
    std::vector<CueEvent9> events_;
    void log(int cueIndex, std::string what);
    void applyAction(const CueAction9& a, int cueIndex);
    void fireCue(std::size_t index, const char* what);
    void restoreState(std::size_t index, const char* what);
    void armFollow() noexcept;
};

// ------------------------------------------------------------ text / AI
// Stable line-based interchange; parsers are atomic (output untouched on
// error) and report the first problem in `error` when given.
[[nodiscard]] std::string rigToText(const Rig9& rig);
[[nodiscard]] bool rigFromText(std::string_view text, Rig9& out,
                               std::string* error = nullptr);
[[nodiscard]] std::string cueListToText(const CueList9& list);
[[nodiscard]] bool cueListFromText(std::string_view text, CueList9& out,
                                   std::string* error = nullptr);
[[nodiscard]] std::string auditConfigToText(const AuditConfig9& cfg);
[[nodiscard]] bool auditConfigFromText(std::string_view text, AuditConfig9& out,
                                       std::string* error = nullptr);

// Deterministic, offline AI hooks. Suggestions are candidates; applying
// one is the caller's validated, undoable edit.
struct AuditSuggestion9 {
    AuditConfig9 config;
    std::string profileName;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] AuditSuggestion9 suggestAudit(std::string_view intent, double bpm,
                                            double energy,
                                            const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explainAudit(const AuditReport9& report);
[[nodiscard]] std::string explainCueList(const CueList9& list);
[[nodiscard]] std::string explainProfile(const FixtureProfile9& p);

} // namespace lumen::fx9
