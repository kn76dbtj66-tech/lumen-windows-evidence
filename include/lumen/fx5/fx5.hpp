#pragma once
// LUMEN fx5 — phaser recipes (depth 5) + bitmap depth.
// Model layer only (demo-safe: pure computation, no output of any kind).
// Builds on fx2 (phaser), fx3 (bitmap / layers) and fx4 (forms, MATricks,
// recipe lines, masters); fx5 is the bridge the earlier slices lacked:
//
//  * Bitmap depth — animated BitmapClips (frames, durations, loop modes,
//    crossfade, onion skin, generators incl. scrolling text), a 5x7 text
//    renderer, vector paint tools (line/rect/ellipse/polygon), compositing,
//    masks, crop/pad/tile/kaleidoscope/swirl, sharpen/edge/median/gaussian,
//    hue-rotate/colorize, colour quantisation + palette extraction,
//    ordered/Floyd-Steinberg dithering, analysis (histogram/coverage/
//    dominant colours), RLE interchange, footprint supersampling, and
//    bitmap <-> phaser conversion (scan-path tracks, column steps,
//    phaser thumbnail rendering).
//  * Phaser recipes — one recipe model whose lines may be a phaser preset,
//    a form, static values, a bitmap effect, an animated bitmap clip, or a
//    nested recipe (cycle-guarded flattening). Lines carry named-parameter
//    bindings ($rate/$size/$opacity), activation conditions (energy, BPM,
//    section, seeded probability, beat modulo), dependencies and mutual-
//    exclusion groups. cook() resolves everything once; the cooked recipe
//    evaluates allocation-free, interleaving phaser and bitmap lines in
//    priority order with per-line envelopes and live rate/size masters.
//    Around that: conflict/coverage analysis, a categorised recipe
//    library with factory recipes, text import/export (atomic on error),
//    undo history, diff, seeded variation, attribute remap / retarget /
//    hue-shift batch edits, baking to frames / cue values, validation,
//    and deterministic offline AI hooks (suggest / preview / explain).
//
// Performance contract: CookedRecipe5::evaluate()/evaluateAtPhase() perform
// ZERO heap allocations (scratch + active-flags preallocated at cook).
// Budget: 1000 fixtures x 4 attributes x 4 mixed lines < 4 ms/frame
// (kPerfBudgetMs1000, benchmarked in tests/fx5).
#include "lumen/fx2/phaser.hpp"
#include "lumen/fx3/fx3.hpp"
#include "lumen/fx4/fx4.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx5 {

using fx2::AttributeId;
using fx2::BlendMode;
using fx2::Issue;
namespace attr = fx2::attr;
using fx3::Bitmap;
using fx3::Rgba;

inline constexpr double kPerfBudgetMs1000 = 4.0; // 1000 fx x 4 attrs x 4 lines

// ============================================================ bitmap: text
// 5x7 bitmap font (A-Z, 0-9, space and . ! ? - : + * / # % ' ( ) =).
// Lowercase maps to uppercase; unknown glyphs render as '?'.
[[nodiscard]] int textWidth(std::string_view text, int scale = 1, int spacing = 1) noexcept;
[[nodiscard]] bool glyphSupported(char c) noexcept;
// Draws into `bmp` at (x,y); returns pixels painted. scale>=1 (block size).
int drawText(Bitmap& bmp, int x, int y, std::string_view text, Rgba fg, int scale = 1,
             int spacing = 1);
// Tight bitmap of the text (fg on bg), at least 1x1.
[[nodiscard]] Bitmap textBitmap(std::string_view text, Rgba fg, Rgba bg = {}, int scale = 1);

// ====================================================== bitmap: paint tools
int drawLine(Bitmap& bmp, double x0, double y0, double x1, double y1, Rgba c, double thickness = 1);
int drawRectOutline(Bitmap& bmp, int x, int y, int w, int h, Rgba c, int thickness = 1);
int drawEllipse(Bitmap& bmp, double cx, double cy, double rx, double ry, Rgba c, bool filled = false);
int drawPolygon(Bitmap& bmp, std::span<const std::pair<double, double>> pts, Rgba c,
                bool filled = true);

// ==================================================== bitmap: image depth
// Alpha-over composite of src onto dst at integer offset (clipped).
void compositeOver(Bitmap& dst, const Bitmap& src, int dx = 0, int dy = 0, double opacity = 1.0);
// Multiply alpha (or 1-alpha when invert) by the mask's luminance*alpha,
// resampled to the bitmap size.
void applyMask(Bitmap& bmp, const Bitmap& mask, bool invert = false);
[[nodiscard]] Bitmap cropped(const Bitmap& bmp, int x, int y, int w, int h, Rgba pad = {});
[[nodiscard]] Bitmap padded(const Bitmap& bmp, int left, int top, int right, int bottom, Rgba fill = {});
[[nodiscard]] Bitmap tiled(const Bitmap& bmp, int w, int h);          // repeat to size
[[nodiscard]] Bitmap kaleidoscope(const Bitmap& bmp, int segments = 4); // mirror wedges (4/8)
[[nodiscard]] Bitmap swirled(const Bitmap& bmp, double angleDeg, double radius01 = 1.0);
void hueRotate(Bitmap& bmp, double degrees) noexcept;
void colorize(Bitmap& bmp, const fx3::Palette& pal) noexcept; // luminance -> palette, alpha kept
[[nodiscard]] Bitmap sharpened(const Bitmap& bmp, double amount = 1.0);
[[nodiscard]] Bitmap edgeDetected(const Bitmap& bmp, double strength = 1.0, bool invert = false);
[[nodiscard]] Bitmap medianFiltered(const Bitmap& bmp);              // 3x3 per channel
[[nodiscard]] Bitmap gaussianBlurred(const Bitmap& bmp, int passes = 3); // repeated box blur

// Colour quantisation / palette extraction (4-bit/channel histogram,
// popularity centroids). n clamped 1..64.
[[nodiscard]] std::vector<Rgba> extractPalette(const Bitmap& bmp, int n);
[[nodiscard]] Bitmap quantized(const Bitmap& bmp, int colors);
enum class DitherMode { OrderedBayer, FloydSteinberg };
// Luminance threshold dither to black/white (alpha kept).
[[nodiscard]] Bitmap dithered(const Bitmap& bmp, double level = 0.5,
                              DitherMode mode = DitherMode::FloydSteinberg);
// Dither onto a fixed colour set (error diffusion or ordered).
[[nodiscard]] Bitmap ditheredToPalette(const Bitmap& bmp, std::span<const Rgba> colors,
                                       DitherMode mode = DitherMode::FloydSteinberg);

struct BitmapStats {
    Rgba mean{};                       // mean colour (alpha included)
    double minLuminance = 0, maxLuminance = 0, meanLuminance = 0;
    double coverage = 0;               // fraction with luminance*alpha > threshold
    double transparentFraction = 0;    // alpha < 0.05
    std::array<int, 16> histogram{};   // luminance bins
    std::vector<Rgba> dominant;        // up to 5 extracted colours
};
[[nodiscard]] BitmapStats analyze(const Bitmap& bmp, double coverageThreshold = 0.1);

// Compact run-length interchange: "FX5RLE <w> <h>\nRRGGBBAA:count ...".
[[nodiscard]] std::string toRle(const Bitmap& bmp);
[[nodiscard]] bool fromRle(std::string_view text, Bitmap& out, std::string* error = nullptr);

// Footprint supersampling: average a samples x samples grid over the
// (radiusU, radiusV) footprint around (u,v) — anti-aliasing for fixtures
// that cover a large bitmap area (pixel bars, LED panels).
[[nodiscard]] Rgba sampleArea(const Bitmap& bmp, double u, double v, double radiusU,
                              double radiusV, int samples = 3,
                              fx3::WrapMode wrap = fx3::WrapMode::Wrap) noexcept;

// ====================================================== bitmap: animation
enum class LoopMode { Loop, PingPong, Once, HoldLast }; // Once: past end -> transparent
struct FramePick {
    int index = -1;     // -1 = nothing (empty clip / Once past end)
    int nextIndex = -1; // crossfade target (-1 = none)
    double blend = 0;   // 0..1 toward nextIndex
    double localT = 0;  // 0..1 inside the picked frame
};

class BitmapClip {
public:
    std::string name = "Clip";
    LoopMode loop = LoopMode::Loop;
    double crossfade = 0.0; // 0..1 fraction of each frame spent blending to next

    [[nodiscard]] std::size_t frameCount() const noexcept { return frames_.size(); }
    [[nodiscard]] bool empty() const noexcept { return frames_.empty(); }
    [[nodiscard]] std::span<const Bitmap> frames() const noexcept { return frames_; }
    [[nodiscard]] std::span<const double> durations() const noexcept { return durations_; }
    [[nodiscard]] double totalDuration() const noexcept; // sum of durations (relative secs)
    [[nodiscard]] int width() const noexcept { return frames_.empty() ? 0 : frames_[0].width(); }
    [[nodiscard]] int height() const noexcept { return frames_.empty() ? 0 : frames_[0].height(); }

    // All frames share the first frame's size (later frames are resized).
    void addFrame(Bitmap frame, double duration = 1.0);
    bool insertFrame(std::size_t at, Bitmap frame, double duration = 1.0);
    bool removeFrame(std::size_t at);
    int duplicateFrame(std::size_t at);            // new index or -1
    bool moveFrame(std::size_t from, std::size_t to);
    void reverseFrames() noexcept;
    void clear() noexcept { frames_.clear(); durations_.clear(); }
    bool setDuration(std::size_t at, double duration);
    void setAllDurations(double duration) noexcept;
    void retime(double factor) noexcept;           // scale every duration
    void trim(std::size_t first, std::size_t count); // keep a window (clamped)
    [[nodiscard]] BitmapClip reversed() const;
    [[nodiscard]] std::vector<Issue> validate() const;

    // phase01 = position in the clip cycle (wraps for Loop/PingPong).
    [[nodiscard]] FramePick pickAtPhase(double phase01) const noexcept;
    [[nodiscard]] FramePick pickAtTime(double seconds) const noexcept;
    // Blended colour at uv for a cycle phase. Allocation-free.
    [[nodiscard]] Rgba sampleUv(double u, double v, double phase01,
                                fx3::WrapMode wrap = fx3::WrapMode::Wrap,
                                fx3::SampleMode mode = fx3::SampleMode::Bilinear) const noexcept;
    // Materialise the blended frame at a phase (allocates; editor/preview).
    [[nodiscard]] Bitmap materialize(double phase01) const;
    // Onion skin: current frame over faded neighbours (editor aid).
    [[nodiscard]] Bitmap onionSkin(std::size_t frame, int neighbours = 1,
                                   double neighbourAlpha = 0.35) const;
    // Bake the clip to a horizontal sprite strip (frames side by side).
    [[nodiscard]] Bitmap spriteStrip() const;
    static bool fromSpriteStrip(const Bitmap& strip, int frameWidth, BitmapClip& out,
                                double duration = 1.0);

    // Generators (original, deterministic).
    static BitmapClip scrollingText(std::string_view text, int w, int h, int frames,
                                    Rgba fg, Rgba bg = {}, int scale = 1);
    static BitmapClip expandingRings(int w, int h, int frames, const fx3::Palette& pal);
    static BitmapClip gradientSweep(int w, int h, int frames, const fx3::Palette& pal,
                                    bool vertical = false);
    static BitmapClip chaseBlocks(int w, int h, int frames, int blocks, Rgba fg, Rgba bg = {});
    static BitmapClip plasmaPhase(int w, int h, int frames, double scale = 3.0,
                                  const fx3::Palette& pal = fx3::Palette::rainbow());
    static BitmapClip starfield(int w, int h, int frames, int stars = 60,
                                std::uint32_t seed = 1, Rgba fg = {1, 1, 1, 1});
    static BitmapClip countdown(int from, int w, int h, Rgba fg, Rgba bg = {});

private:
    std::vector<Bitmap> frames_;
    std::vector<double> durations_;
};

// ================================================ bitmap <-> phaser bridge
enum class ScanPath { Row, ReverseRow, Column, ReverseColumn, Diagonal, AntiDiagonal };
enum class Channel { Luminance, Red, Green, Blue, Alpha };
// Sample `points` values along a scan path (bilinear), optionally smoothed
// (circular moving average, `smoothing` passes). Values 0..1.
[[nodiscard]] std::vector<double> bitmapToTrack(const Bitmap& bmp, ScanPath path, Channel ch,
                                                int points = 32, int smoothing = 0);
// Track values -> waveform-mode phaser (custom curve, low..high).
[[nodiscard]] fx2::Phaser trackToPhaser(std::span<const double> values, AttributeId attribute,
                                        std::string name = "Bitmap track");
// Bitmap scan -> RGB + Dimmer waveform tracks (dimmer = luminance*alpha).
[[nodiscard]] fx2::Phaser bitmapToPhaser(const Bitmap& bmp, ScanPath path = ScanPath::Row,
                                         int points = 32, int smoothing = 1);
// Each bitmap column becomes a phaser step (mean column colour -> RGB +
// dimmer values); transition shapes the step fades.
[[nodiscard]] fx2::Phaser bitmapColumnsToSteps(const Bitmap& bmp, double transition = 0.5,
                                               std::string name = "Bitmap steps");
// Render a phaser as a thumbnail: width = fixtures (selection order),
// height = phase samples; RGB attributes if present, else first attribute
// (dimmer preferred) as grey.
[[nodiscard]] Bitmap phaserToBitmap(const fx2::Phaser& p, int fixtures = 16, int phases = 16);

// ============================================================ recipe model
enum class LineKind5 { PhaserPreset, Form, StaticValues, Bitmap, BitmapClip, NestedRecipe };
[[nodiscard]] std::string_view lineKindName(LineKind5 k) noexcept;

enum class ConditionKind { Always, EnergyAbove, EnergyBelow, BpmBetween, SectionIs,
                           Probability, BeatModulo };
struct Condition {
    ConditionKind kind = ConditionKind::Always;
    double a = 0.0, b = 0.0;   // threshold / bpm range / probability 0..1
    std::string section;       // SectionIs
    int modulo = 4, remainder = 0; // BeatModulo: cycleIndex % modulo == remainder
    std::uint32_t seed = 1;    // Probability determinism (per line + cycle)
};
struct EvalContext {
    double bpm = 120.0;
    double energy = 0.5;                 // 0..1
    std::string_view section;            // e.g. "chorus"
    long long cycleIndex = 0;            // beat/cycle counter for conditions
    std::uint32_t seed = 1;
};
[[nodiscard]] bool conditionPasses(const Condition& c, const EvalContext& ctx) noexcept;
[[nodiscard]] std::string explainCondition(const Condition& c);

struct ParamDef {
    std::string name;            // referenced as $name by line bindings
    double value = 1.0;          // default
    double min = 0.0, max = 0.0; // clamp range when max > min
    std::string description;
};

struct RecipeLine5 {
    int id = 0;
    std::string name;
    LineKind5 kind = LineKind5::Form;
    std::string refName;              // PhaserPreset: preset name; Form: form name (optional)
    fx4::FormKind form = fx4::FormKind::Circle;
    fx4::FormParams formParams;
    std::vector<fx2::StepValue> values;   // StaticValues
    fx3::BitmapEffect bitmap;             // Bitmap (and clip mapping template)
    BitmapClip clip;                      // BitmapClip frames
    std::string nestedName;               // NestedRecipe: library recipe name
    std::vector<int> fixtureIds;          // explicit target (wins over group)
    std::string groupName;
    fx4::GridLayout layout;
    fx4::Matricks matricks;
    bool useMatricks = false;
    double fadeSec = 0.0, delaySec = 0.0, fadeOutSec = 0.0;
    double rate = 1.0, size = 1.0, opacity = 1.0;
    double phaseOffset = 0.0;             // cycles
    int rateMasterId = -1, sizeMasterId = -1;
    BlendMode blend = BlendMode::Replace;
    int priority = 0;                     // higher evaluates later (on top)
    bool enabled = true, solo = false, locked = false;
    Condition condition;
    int dependsOn = -1;                   // line id in same recipe that must be active
    std::string excludeGroup;             // first active line in group wins
    // Parameter bindings: when non-empty, the named $param replaces the
    // literal at cook time (rate/size/opacity).
    std::string rateVar, sizeVar, opacityVar;
};

struct Recipe5 {
    std::string name = "Recipe";
    std::string description, category = "General", author;
    std::vector<std::string> tags;
    int version = 1;
    std::vector<ParamDef> params;
    std::vector<RecipeLine5> lines;

    int addLine(RecipeLine5 line);        // assigns id if 0
    bool removeLine(int id);              // false if locked/missing
    bool moveLine(int id, int delta);
    int duplicateLine(int id);            // new id or -1
    [[nodiscard]] RecipeLine5* find(int id) noexcept;
    [[nodiscard]] const RecipeLine5* find(int id) const noexcept;
    void setAllEnabled(bool on) noexcept;
    void clearSolo() noexcept;
    [[nodiscard]] const ParamDef* findParam(std::string_view name) const noexcept;
    bool setParam(std::string_view name, double value) noexcept; // clamped to range
};
[[nodiscard]] std::vector<Issue> validate(const Recipe5& r);
// Resolve $params: defaults + overrides (clamped; unknown override = warning).
[[nodiscard]] std::map<std::string, double> resolveParams(
    const Recipe5& r, const std::map<std::string, double>& overrides,
    std::vector<Issue>* issues = nullptr);

class RecipeHistory5 {
public:
    std::size_t capacity = 64;
    void push(Recipe5 state);
    bool undo(Recipe5& current);
    bool redo(Recipe5& current);
    [[nodiscard]] bool canUndo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !redo_.empty(); }
    void clear() { undo_.clear(); redo_.clear(); }
private:
    std::vector<Recipe5> undo_, redo_;
};

// Text import/export (stable, line-based; fromText untouched on error).
[[nodiscard]] std::string toText(const Recipe5& r);
[[nodiscard]] bool fromText(std::string_view text, Recipe5& out, std::string* error = nullptr);
[[nodiscard]] std::string toText(const BitmapClip& clip);
[[nodiscard]] bool fromText(std::string_view text, BitmapClip& out, std::string* error = nullptr);

// Batch edits / derivation (all deterministic, return lines touched).
int remapAttributes(Recipe5& r, const std::map<AttributeId, AttributeId>& map);
int retargetGroup(Recipe5& r, std::string_view from, std::string_view to);
int scaleRates(Recipe5& r, double factor) noexcept;
int shiftHues(Recipe5& r, double degrees); // bitmap grading + form colours
[[nodiscard]] Recipe5 variation(const Recipe5& r, std::uint32_t seed, double amount = 0.25);

struct RecipeDiff {
    std::vector<std::string> addedLines, removedLines;
    std::vector<std::string> changedLines; // "name: field, field"
    bool paramsChanged = false;
    [[nodiscard]] bool empty() const noexcept {
        return addedLines.empty() && removedLines.empty() && changedLines.empty() && !paramsChanged;
    }
};
[[nodiscard]] RecipeDiff diffRecipes(const Recipe5& a, const Recipe5& b);

// ============================================================ recipe library
struct LibraryEntry {
    int id = 0;
    Recipe5 recipe;
    bool favorite = false;
    int rating = 0;   // 0..5
    int useCount = 0;
};
enum class LibrarySort { Name, Category, MostUsed, Rating, FavoritesFirst };

class RecipeLibrary {
public:
    int store(Recipe5 recipe, bool overwriteSameNameCategory = true);
    [[nodiscard]] const LibraryEntry* recall(int id) const noexcept;
    [[nodiscard]] const Recipe5* recallByName(std::string_view name) const noexcept;
    [[nodiscard]] LibraryEntry* recallEntryByName(std::string_view name) noexcept;
    bool remove(int id);
    int duplicate(int id, std::string newName = {});
    bool rename(int id, std::string name);
    bool setFavorite(int id, bool on);
    bool setRating(int id, int rating);
    bool recordUse(int id);
    void clear() { entries_.clear(); }
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }
    [[nodiscard]] std::span<const LibraryEntry> all() const noexcept { return entries_; }
    [[nodiscard]] std::vector<const LibraryEntry*> search(std::string_view query) const;
    [[nodiscard]] std::vector<const LibraryEntry*> filter(std::string_view category = {},
        std::string_view tag = {}, bool favoritesOnly = false, int minRating = 0) const;
    [[nodiscard]] std::vector<std::string> categories() const;
    [[nodiscard]] std::vector<std::string> tags() const;
    [[nodiscard]] std::vector<const LibraryEntry*> sorted(LibrarySort mode) const;
    int merge(const RecipeLibrary& other, bool overwrite = false);
    [[nodiscard]] std::vector<Issue> validateAll() const;
    [[nodiscard]] std::string exportText() const;
    int importText(std::string_view text, std::string* error = nullptr); // -1 on error
    static RecipeLibrary factory(); // original starter recipes (group "All")
private:
    std::vector<LibraryEntry> entries_;
    int nextId_ = 1;
};

// ============================================================ cook + evaluate
struct CookContext5 {
    const fx2::PresetPool* presets = nullptr;
    const fx4::FormLibrary* forms = nullptr;
    const RecipeLibrary* library = nullptr;   // NestedRecipe refs
    std::map<std::string, std::vector<int>> groups;
    // Fixture geometry for bitmap lines / stage distribution. Empty =
    // synthesise a single row from the universe order.
    std::vector<fx3::FixturePoint> points;
    std::vector<int> universe;                // empty = union of line targets
    std::map<std::string, double> paramOverrides;
    bool strict = false;                      // any error fails the whole cook
    int maxNestDepth = 4;
};

struct Conflict {
    std::string lineA, lineB;
    int fixtureId = 0;
    AttributeId attribute = 0;
    bool samePriority = false; // true = order-dependent (worse)
    std::string message;
};
struct Coverage {
    std::vector<int> fixtures;            // covered fixture ids (sorted)
    std::vector<AttributeId> attributes;  // driven attributes (sorted)
    int lineCount = 0;                    // enabled, flattened lines
    std::map<AttributeId, int> linesPerAttribute;
};
// Static analysis without cooking (nested lines flattened, cycle-guarded).
[[nodiscard]] std::vector<Conflict> analyzeConflicts(const Recipe5& r, const CookContext5& ctx);
[[nodiscard]] Coverage analyzeCoverage(const Recipe5& r, const CookContext5& ctx);

struct CookResult5;
class CookedRecipe5 {
public:
    CookedRecipe5() = default;
    [[nodiscard]] bool valid() const noexcept { return !lines_.empty(); }
    [[nodiscard]] std::span<const int> fixtureIds() const noexcept { return fixtureIds_; }
    [[nodiscard]] std::span<const AttributeId> attributes() const noexcept { return attrs_; }
    [[nodiscard]] std::size_t lineCount() const noexcept { return lines_.size(); }
    [[nodiscard]] std::string_view lineName(std::size_t i) const noexcept;
    [[nodiscard]] double lineGain(std::size_t i) const noexcept;
    [[nodiscard]] double linePhase(std::size_t i) const noexcept;
    [[nodiscard]] bool lineActive(std::size_t i) const noexcept; // last evaluate

    void activate() noexcept;
    void deactivate() noexcept;
    void restartPhases() noexcept;
    void syncPhases(double phase = 0.0) noexcept;

    // Stateful playback. base/out row-major [fixtureIds x attributes].
    // Zero allocations. Masters ticked by the caller.
    void evaluate(std::span<const double> base, std::span<double> out, double dtSec, double hz,
                  const fx4::MasterBank* masters = nullptr,
                  const EvalContext& ctx = {}) noexcept;
    // Deterministic preview at a cycle phase; envelopes fully open.
    void evaluateAtPhase(std::span<const double> base, std::span<double> out, double cyclePhase,
                         const fx4::MasterBank* masters = nullptr,
                         const EvalContext& ctx = {}) const noexcept;

private:
    friend CookResult5 cook(const Recipe5& r, const CookContext5& ctx);
    struct CookedLine {
        std::string name;
        bool isBitmap = false;
        // Phaser path
        fx2::CompiledPhaser compiled;
        std::vector<fx2::FixtureCtx> ctx;
        fx2::SelectionBounds bounds;
        std::vector<double> delays;      // per-fixture MATricks delay (s)
        // Bitmap path (one prepared effect per clip frame; 1 for stills)
        std::vector<fx3::BitmapEffect> frameEffects;
        BitmapClip clipTiming;           // durations/loop/crossfade only use
        std::vector<fx3::FixturePoint> points;
        fx3::StageBounds stageBounds;
        // Common
        std::vector<std::size_t> scatter;  // global fixture row per local row
        std::vector<std::size_t> attrMap;  // global attr col per line attr
        std::vector<AttributeId> lineAttrs;
        double rate = 1, size = 1, opacity = 1, phaseOffset = 0;
        double fadeSec = 0, delaySec = 0, fadeOutSec = 0;
        int rateMasterId = -1, sizeMasterId = -1;
        BlendMode blend = BlendMode::Replace;
        std::vector<Condition> conditions; // own + inherited from nesting
        int dependsIndex = -1;             // cooked-line index that must be active
        std::string excludeGroup;
        double phase = 0, gain = 0, releaseFactor = 1;
    };
    std::vector<int> fixtureIds_;
    std::vector<AttributeId> attrs_;
    std::vector<CookedLine> lines_;
    mutable std::vector<double> scratchBase_, scratchOut_;
    mutable std::vector<double> savedState_; // evaluateAtPhase phase/gain snapshot
    mutable std::vector<char> activeFlags_;
    double elapsed_ = 0;
    bool active_ = false, releasing_ = false;
};
struct CookResult5 {
    bool ok = false;
    std::vector<Issue> issues;
    CookedRecipe5 cooked;
};
// Non-strict: bad lines skipped with an error issue, good lines still cook.
// Solo suppresses non-solo at cook time. Nested cycles/depth are errors.
[[nodiscard]] CookResult5 cook(const Recipe5& r, const CookContext5& ctx);

// Baking / preview (allocating, editor-side).
struct BakedCue {
    std::vector<int> fixtureIds;
    std::vector<AttributeId> attributes;
    std::vector<double> values; // row-major, at the baked phase
};
[[nodiscard]] BakedCue bakeAtPhase(const CookedRecipe5& cooked, std::span<const double> base,
                                   double phase, const EvalContext& ctx = {});
[[nodiscard]] std::vector<double> bakeFrames(const CookedRecipe5& cooked,
                                             std::span<const double> base, int samples,
                                             const EvalContext& ctx = {});
bool preview(const CookedRecipe5& cooked, std::span<const double> base, int samples,
             std::vector<fx2::AttrStats>& stats, const EvalContext& ctx = {},
             std::span<double> frames = {});

// ============================================================ AI hooks
// Deterministic, offline. Suggestions are candidates; applying one is the
// caller's validated, undoable edit (RecipeHistory5).
struct AiContext5 {
    std::string intent;         // e.g. "slow aurora wash", "fast text strobe"
    double bpm = 120.0;
    double energy = 0.5;
    std::size_t fixtureCount = 16;
    bool hasPixelGrid = false;
    std::string category;
};
struct RecipeSuggestion {
    std::string recipeName;     // library entry name ("" = none)
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] RecipeSuggestion suggestRecipe(const RecipeLibrary& lib, const AiContext5& ctx,
                                             const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explain(const Recipe5& r);
[[nodiscard]] std::string explain(const BitmapClip& clip);

} // namespace lumen::fx5
