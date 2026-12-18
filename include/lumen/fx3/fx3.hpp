#pragma once
// LUMEN fx3 — effect layers, bitmap effects, effect-preset library.
// Model layer only (demo-safe: pure computation, no output of any kind).
//
// Three cooperating models:
//  * Bitmap effects — an RGBA raster (generated, painted or imported)
//    mapped onto fixtures by pixel-grid / stage / selection coordinates,
//    with transform (offset/scale/rotate/flip/tile), wrap modes,
//    nearest/bilinear sampling, scroll/rotate/zoom animation, colour
//    grading (brightness/contrast/gamma/hue/saturation/threshold/invert)
//    and output mapping (RGB, luminance->dimmer, palette gradient,
//    alpha->dimmer, RGB+white extraction).
//  * Effect layers — an ordered, prioritised stack of layers (static
//    values, bitmap effect, or external phaser contribution supplied by
//    the caller) composited per fixture x attribute with blend modes,
//    opacity, solo/mute, fixture + attribute masks, fade in/out runtime,
//    lock, groups/tags, batch ops, undo, crossfade transitions.
//  * Preset library — categorised/tagged/favourite presets holding whole
//    layer stacks: store/recall/duplicate/rename/search/filter/sort,
//    factory library (original designs), text import/export, merge,
//    usage stats, validated undoable apply, AI suggest/preview/explain.
//
// Hot path: LayerStack::evaluate() performs ZERO heap allocations
// (caller supplies base/out/external buffers). Budget: 1000 fixtures x
// 4 attributes x 4 layers < 2 ms/frame (kPerfBudgetMs1000, benchmarked).
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::fx3 {

using AttributeId = std::uint16_t;
namespace attr {
inline constexpr AttributeId Dimmer = 0, Pan = 1, Tilt = 2, Red = 3, Green = 4,
                             Blue = 5, White = 6, Amber = 7, Uv = 8, Zoom = 9,
                             Focus = 10, Iris = 11, Frost = 12, Strobe = 13,
                             Gobo = 14, ColorWheel = 15, Cto = 16, CustomBase = 1000;
} // namespace attr
[[nodiscard]] std::string_view attributeName(AttributeId id) noexcept;

[[nodiscard]] double clamp01(double v) noexcept;
[[nodiscard]] double wrap01(double v) noexcept; // fractional part, [0,1)

// --------------------------------------------------------------------- colour
struct Rgba {
    double r = 0, g = 0, b = 0, a = 1; // 0..1 each
    [[nodiscard]] double luminance() const noexcept { return 0.2126 * r + 0.7152 * g + 0.0722 * b; }
    bool operator==(const Rgba&) const = default;
};
struct Hsv { double h = 0, s = 0, v = 0; }; // h degrees 0..360, s/v 0..1
[[nodiscard]] Hsv rgbToHsv(Rgba c) noexcept;
[[nodiscard]] Rgba hsvToRgb(Hsv c, double alpha = 1.0) noexcept;
[[nodiscard]] Rgba lerpColor(Rgba a, Rgba b, double t) noexcept;

// Gradient palette (bitmap luminance -> colour, factory presets, UI swatches).
struct PaletteStop { double pos = 0; Rgba color{}; };
class Palette {
public:
    Palette() = default;
    explicit Palette(std::vector<PaletteStop> stops) { setStops(std::move(stops)); }
    void setStops(std::vector<PaletteStop> stops); // sorts + clamps
    [[nodiscard]] const std::vector<PaletteStop>& stops() const noexcept { return stops_; }
    [[nodiscard]] bool valid() const noexcept { return !stops_.empty(); }
    [[nodiscard]] Rgba sample(double t) const noexcept; // clamped ends
    static Palette rainbow();   // original hue sweep
    static Palette ember();     // black -> red -> amber -> white
    static Palette ice();       // black -> blue -> cyan -> white
    static Palette mono(Rgba c); // black -> c
private:
    std::vector<PaletteStop> stops_;
};

// --------------------------------------------------------------------- bitmap
enum class WrapMode { Clamp, Wrap, Mirror, Transparent };
enum class SampleMode { Nearest, Bilinear };

class Bitmap {
public:
    Bitmap() = default;
    Bitmap(int w, int h, Rgba fill = {}) { resize(w, h, fill); }
    [[nodiscard]] int width() const noexcept { return w_; }
    [[nodiscard]] int height() const noexcept { return h_; }
    [[nodiscard]] bool valid() const noexcept { return w_ > 0 && h_ > 0; }
    [[nodiscard]] std::span<const Rgba> pixels() const noexcept { return px_; }
    void resize(int w, int h, Rgba fill = {});          // keeps overlap, clamps 1..1024
    void clear(Rgba fill = {});
    bool set(int x, int y, Rgba c) noexcept;             // false if OOB
    [[nodiscard]] Rgba get(int x, int y) const noexcept; // clamped coords; {} if empty
    // Paint tools (editor model).
    int paintRect(int x, int y, int w, int h, Rgba c);   // returns pixels painted
    int paintDisc(double cx, double cy, double radius, Rgba c);
    int floodFill(int x, int y, Rgba c, double tolerance = 0.01);
    // Whole-image ops.
    void flipHorizontal() noexcept;
    void flipVertical() noexcept;
    void rotate90(bool clockwise = true);
    void invert() noexcept;                              // rgb = 1-rgb, alpha kept
    void grayscale() noexcept;
    void threshold(double level) noexcept;               // luminance >= level ? white : black
    void adjust(double brightness, double contrast, double gamma) noexcept;
    [[nodiscard]] Bitmap resized(int w, int h, SampleMode mode = SampleMode::Bilinear) const;
    [[nodiscard]] Bitmap blurred(int radius = 1) const;  // box blur, edge clamp
    // Sampling in normalized uv (0..1 across the image, pixel centres).
    [[nodiscard]] Rgba sample(double u, double v, WrapMode wrap, SampleMode mode) const noexcept;
    // Generators (original patterns; deterministic).
    static Bitmap solid(int w, int h, Rgba c);
    static Bitmap gradient(int w, int h, Rgba from, Rgba to, double angleDeg = 0);
    static Bitmap checker(int w, int h, int cellsX, int cellsY, Rgba a, Rgba b);
    static Bitmap bars(int w, int h, int count, bool vertical, const Palette& pal);
    static Bitmap radial(int w, int h, const Palette& pal, bool rings = false, int ringCount = 4);
    static Bitmap frame(int w, int h, int thickness, Rgba c, Rgba bg = {});
    static Bitmap cross(int w, int h, int thickness, Rgba c, Rgba bg = {});
    static Bitmap noise(int w, int h, std::uint32_t seed = 1, bool colour = false);
    static Bitmap plasma(int w, int h, double scale = 3.0, const Palette& pal = Palette::rainbow());
    // Interchange: ASCII PPM (P3) import/export; compact hex text for presets.
    [[nodiscard]] std::string toPpm() const;
    static bool fromPpm(std::string_view text, Bitmap& out, std::string* error = nullptr);
    [[nodiscard]] std::string toHex() const;             // RRGGBBAA per pixel
    bool fromHex(int w, int h, std::string_view hex);
private:
    int w_ = 0, h_ = 0;
    std::vector<Rgba> px_;
};

// --------------------------------------------------------------- bitmap effect
enum class MappingMode {
    Rgb,              // r/g/b -> Red/Green/Blue, alpha -> Dimmer
    Rgbw,             // + White = min(r,g,b) extracted
    LuminanceDimmer,  // luminance*alpha -> Dimmer only
    PaletteGradient,  // luminance -> palette colour (+ alpha -> Dimmer)
    AlphaDimmer,      // alpha -> Dimmer only
    HueDimmer         // hue preserved, value -> Dimmer (colour from HSV s=1)
};
enum class CoordMode {
    PixelGrid,   // fixture row/col within its grid
    StageXY,     // normalized stage x/y (bounds computed from fixtures)
    Selection1D, // index along selection -> u, v = 0.5
    Radial       // u = angle/2pi, v = normalized radius (stage coords)
};

struct FixturePoint {
    int fixtureId = 0;
    std::size_t index = 0, count = 1;
    int row = 0, col = 0, rows = 1, cols = 1;
    double x = 0, y = 0; // stage metres
};
struct StageBounds {
    double minX = 0, maxX = 0, minY = 0, maxY = 0, centreX = 0, centreY = 0, maxRadius = 0;
    static StageBounds compute(std::span<const FixturePoint> f) noexcept;
};
void fixtureUv(const FixturePoint& f, const StageBounds& b,
                             CoordMode mode, double& u, double& v) noexcept;

struct BitmapTransform {
    double offsetX = 0, offsetY = 0;   // in uv units
    double scaleX = 1, scaleY = 1;     // >1 zooms in (samples smaller area)
    double rotationDeg = 0;
    double anchorX = 0.5, anchorY = 0.5;
    bool flipX = false, flipY = false;
    double tileX = 1, tileY = 1;       // repeats across the fixture field
};

struct BitmapEffect {
    std::string name = "Bitmap";
    Bitmap bitmap;
    BitmapTransform transform;
    WrapMode wrap = WrapMode::Wrap;
    SampleMode sampling = SampleMode::Bilinear;
    CoordMode coords = CoordMode::PixelGrid;
    MappingMode mapping = MappingMode::Rgb;
    Palette palette = Palette::rainbow();
    // Animation (per effect cycle; phase supplied to evaluate).
    double scrollX = 0, scrollY = 0;        // uv per cycle
    double rotationPerCycle = 0;            // degrees per cycle
    double zoomPulse = 0;                   // 0..1 scale oscillation depth
    double phaseOffset = 0;                 // cycles
    bool pingPong = false;                  // scroll forth and back
    // Grading.
    bool invert = false;
    double threshold = -1;                  // >=0: hard luminance threshold
    double brightness = 0;                  // -1..1
    double contrast = 1;                    // 0..2 (1 = neutral)
    double gamma = 1;                       // >0
    double hueShiftDeg = 0;
    double saturation = 1;                  // 0..2
    double alphaScale = 1;                  // master on alpha/dimmer channel
    // Sample + grade one fixture at a cycle phase. Allocation-free.
    [[nodiscard]] Rgba sampleAt(const FixturePoint& f, const StageBounds& b, double phase) const noexcept;
    // Which attributes this mapping writes.
    [[nodiscard]] std::vector<AttributeId> attributeList() const;
    // Write this effect's value for `attr` from a sampled colour.
    // Returns false when the mapping does not drive that attribute.
    [[nodiscard]] bool valueFor(AttributeId attrId, Rgba c, double& out) const noexcept;
};

// --------------------------------------------------------------------- layers
enum class BlendMode { Replace, Add, Subtract, Multiply, Htp, Min, Ltp, Screen };
[[nodiscard]] double blendValue(double base, double value, BlendMode mode, double opacity) noexcept;
[[nodiscard]] std::string_view blendName(BlendMode m) noexcept;
bool blendFromName(std::string_view s, BlendMode& out) noexcept;

enum class LayerKind { Static, Bitmap, External }; // External = caller-fed (phaser)
enum class FixtureMaskMode { All, Odd, Even, EveryN, FirstN, LastN, Range, ExplicitIds };
struct LayerMask {
    FixtureMaskMode fixtures = FixtureMaskMode::All;
    int everyN = 2, everyOffset = 0;
    int rangeBegin = 0, rangeEnd = -1;
    std::vector<int> explicitIds;
    bool allAttributes = true;
    std::vector<AttributeId> attributes; // allow-list when !allAttributes
    [[nodiscard]] bool fixturePasses(const FixturePoint& f) const noexcept;
    [[nodiscard]] bool attributePasses(AttributeId a) const noexcept;
};

struct AttrValue { AttributeId attribute = attr::Dimmer; double value = 0; };

struct EffectLayer {
    int id = 0;
    std::string name = "Layer";
    LayerKind kind = LayerKind::Static;
    bool enabled = true;
    bool solo = false;
    bool locked = false;
    double opacity = 1.0;        // target opacity 0..1 (fader)
    double currentOpacity = 1.0; // runtime, slewed by tick()
    double fadeInSec = 0, fadeOutSec = 0;
    BlendMode blend = BlendMode::Replace;
    int priority = 0;            // higher applies later (on top)
    double speedScale = 1.0;     // multiplies cycle phase (bitmap anim)
    double phaseOffset = 0;      // cycles
    double sizeScale = 1.0;      // scales swing around 0.5 for static/external
    int externalId = -1;         // phaser/preset reference for External kind
    std::string group;           // batch-op grouping
    std::string colorTag;        // UI tag, free text
    LayerMask mask;
    std::vector<AttrValue> staticValues; // Static kind
    BitmapEffect bitmap;                 // Bitmap kind
    [[nodiscard]] const AttrValue* findStatic(AttributeId a) const noexcept;
    [[nodiscard]] bool activeInStack(bool anySolo) const noexcept {
        return enabled && (!anySolo || solo) && currentOpacity > 0.0;
    }
};

struct Issue { bool error = false; std::string message; };
[[nodiscard]] bool hasErrors(const std::vector<Issue>& issues) noexcept;

class LayerStack {
public:
    std::string name = "Stack";
    double masterOpacity = 1.0;
    bool blackout = false; // forces all output to 0 (demo-safe master)

    [[nodiscard]] std::span<const EffectLayer> layers() const noexcept { return layers_; }
    [[nodiscard]] std::span<EffectLayer> layers() noexcept { return layers_; }
    [[nodiscard]] std::size_t size() const noexcept { return layers_.size(); }
    [[nodiscard]] bool empty() const noexcept { return layers_.empty(); }
    [[nodiscard]] const EffectLayer* find(int id) const noexcept;
    [[nodiscard]] EffectLayer* find(int id) noexcept;
    [[nodiscard]] bool anySolo() const noexcept;

    int addLayer(EffectLayer layer);                    // assigns id if 0; returns id
    bool removeLayer(int id);                           // false if locked/missing
    int duplicateLayer(int id);                         // new id, -1 if missing
    bool moveLayer(int id, int delta);                  // reorder in stack order
    bool moveLayerTo(int id, std::size_t index);
    bool renameLayer(int id, std::string name);         // false if locked
    bool setEnabled(int id, bool on);
    bool setSolo(int id, bool on, bool exclusive = false);
    bool setLocked(int id, bool on);
    bool setOpacity(int id, double opacity);            // target; instant if no fade
    void clearSolo();
    void enableAll(bool on);
    int setGroupEnabled(std::string_view group, bool on); // returns layers touched
    [[nodiscard]] std::vector<const EffectLayer*> search(std::string_view query) const;
    [[nodiscard]] std::vector<std::string> groups() const;
    void clear() { layers_.clear(); }
    // Runtime fades: slew currentOpacity toward enabled?opacity:0.
    void tick(double dtSec) noexcept;
    void snapFades() noexcept; // current = target immediately

    // Composite. base/out row-major [fixtures x attrs]. `external` is
    // either empty or [layers x fixtures x attrs] caller contributions
    // for External layers (NaN cell = layer does not drive that cell).
    // ZERO heap allocations. phase = effect cycle phase (cycles).
    void evaluate(std::span<const FixturePoint> fixtures, std::span<const AttributeId> attrs,
                  std::span<const double> base, std::span<double> out, double phase,
                  std::span<const double> external = {}) const noexcept;
    [[nodiscard]] std::vector<Issue> validate() const;

    [[nodiscard]] std::string toText() const;
    bool fromText(std::string_view text, std::string* error = nullptr); // untouched on error
private:
    std::vector<EffectLayer> layers_;
    int nextId_ = 1;
};

// Crossfade between two rendered frames (executor transition model).
class FrameTransition {
public:
    double durationSec = 1.0;
    bool smooth = true; // smoothstep vs linear
    void start(std::vector<double> from, std::vector<double> to);
    void advance(double dtSec) noexcept;
    [[nodiscard]] bool running() const noexcept { return t_ < 1.0 && !from_.empty(); }
    [[nodiscard]] double progress() const noexcept { return t_; }
    // Writes blended frame; false if sizes mismatch / not started.
    bool render(std::span<double> out) const noexcept;
    void cancel() noexcept { t_ = 1.0; }
private:
    std::vector<double> from_, to_;
    double t_ = 1.0;
};

// Undo/redo for stack edits (snapshot based, bounded).
class StackHistory {
public:
    std::size_t capacity = 64;
    void push(LayerStack state);
    bool undo(LayerStack& current);
    bool redo(LayerStack& current);
    [[nodiscard]] bool canUndo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !redo_.empty(); }
    void clear() { undo_.clear(); redo_.clear(); }
private:
    std::vector<LayerStack> undo_, redo_;
};

// ------------------------------------------------------------- preset library
struct EffectPreset {
    int id = 0;
    std::string name;
    std::string category = "General";
    std::vector<std::string> tags;
    std::string description;
    std::string author;
    int version = 1;
    bool favorite = false;
    int useCount = 0;
    int rating = 0; // 0..5
    LayerStack stack;
};
enum class PresetSort { Name, Category, MostUsed, Rating, FavoritesFirst };

class PresetLibrary {
public:
    int store(EffectPreset preset, bool overwriteSameNameCategory = true);
    [[nodiscard]] const EffectPreset* recall(int id) const noexcept;
    [[nodiscard]] EffectPreset* recall(int id) noexcept;
    [[nodiscard]] const EffectPreset* recallByName(std::string_view name) const noexcept;
    bool remove(int id);
    int duplicate(int id, std::string newName = {});   // new id or -1
    bool rename(int id, std::string name);
    bool setFavorite(int id, bool on);
    bool setRating(int id, int rating);                // clamped 0..5
    bool recordUse(int id);
    void clear() { presets_.clear(); }
    [[nodiscard]] std::size_t size() const noexcept { return presets_.size(); }
    [[nodiscard]] std::span<const EffectPreset> all() const noexcept { return presets_; }
    [[nodiscard]] std::vector<const EffectPreset*> search(std::string_view query) const;
    [[nodiscard]] std::vector<const EffectPreset*> filter(std::string_view category = {},
        std::string_view tag = {}, bool favoritesOnly = false, int minRating = 0) const;
    [[nodiscard]] std::vector<std::string> categories() const;
    [[nodiscard]] std::vector<std::string> tags() const;
    [[nodiscard]] std::vector<const EffectPreset*> sorted(PresetSort mode) const;
    int merge(const PresetLibrary& other, bool overwrite = false); // added/updated count
    [[nodiscard]] std::vector<Issue> validateAll() const;
    [[nodiscard]] std::string exportText() const;
    int importText(std::string_view text, std::string* error = nullptr); // -1 on error
    static PresetLibrary factory(); // built-in starter library (original designs)
private:
    std::vector<EffectPreset> presets_;
    int nextId_ = 1;
};

// Validated, undoable apply of a preset onto a live stack.
struct ApplyResult { bool ok = false; std::vector<Issue> issues; };
ApplyResult applyPreset(PresetLibrary& lib, int presetId, LayerStack& target, StackHistory& history);

// ------------------------------------------------------------------ AI hooks
// Deterministic, offline, rule-based. Suggest returns a candidate preset
// from the library (scored), preview renders stats, apply goes through
// applyPreset (validated + undoable). Teach feedback biases confidence.
struct AiContext {
    std::string intent;          // e.g. "slow rainbow wash", "fast strobe chase"
    double bpm = 120.0;
    double energy = 0.5;         // 0..1
    std::size_t fixtureCount = 16;
    bool hasPixelGrid = false;
    std::string category;        // optional hard filter
};
struct Suggestion {
    int presetId = -1;
    double confidence = 0.0;
    std::string rationale;
};
class TeachLog {
public:
    void record(bool accepted, bool edited = false) noexcept;
    [[nodiscard]] double bias() const noexcept; // -0.3..+0.3
    [[nodiscard]] int accepted() const noexcept { return accepted_; }
    [[nodiscard]] int rejected() const noexcept { return rejected_; }
private:
    int accepted_ = 0, rejected_ = 0, edited_ = 0;
};
[[nodiscard]] Suggestion suggestPreset(const PresetLibrary& lib, const AiContext& ctx,
                                       const TeachLog* teach = nullptr);
[[nodiscard]] std::string explainStack(const LayerStack& stack);
[[nodiscard]] std::string explainPreset(const EffectPreset& preset);

struct AttrStats { AttributeId attribute = 0; double min = 0, max = 0, mean = 0; };
// Render `samples` cycle phases; stats per attribute (+ optional raw frames
// sized samples*fixtures*attrs). False if stack invalid / bad sizes.
bool previewStack(const LayerStack& stack, std::span<const FixturePoint> fixtures,
                  std::span<const AttributeId> attrs, std::span<const double> base,
                  int samples, std::vector<AttrStats>& stats, std::span<double> frames = {});

inline constexpr double kPerfBudgetMs1000 = 2.0; // 1000 fx x 4 attrs x 4 layers

} // namespace lumen::fx3
