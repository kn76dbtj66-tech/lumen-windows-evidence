#pragma once
// LUMEN media3 — generative-shader depth on CPU: ten new deterministic
// generators beyond media2's sixteen, stateful simulations (Gray-Scott
// reaction-diffusion, cellular automata, flow particles), colour tools
// (HSV harmonies, palette extraction/ops), a post-FX chain, a node graph
// with validation + serialization, parameter automation (keyframes/LFO),
// presets and tiled rendering that is pixel-identical to untiled.
// No GPU/GLSL, no audio device: reactivity consumes caller-supplied levels.
#include "lumen/media2/shaders.hpp"
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media3 {

using media2::Palette;
using media2::ShaderParams;

// ---- new generators ----------------------------------------------------------
enum class GenKind {
    JuliaFractal, TruchetTiles, TopoContours, CircuitTraces, HalftoneField,
    Interference, MoireGrid, FlowField, CrystalCells, PulseMatrix
};
std::string toString(GenKind k);
std::optional<GenKind> genFromString(const std::string& s);
std::vector<GenKind> allGenKinds();
bool genIsAudioReactive(GenKind k);

struct GenParams {
    ShaderParams base{};      // speed/scale/intensity/hue/complexity/palette/seed/audio
    double detail = 0.5;      // 0..1 extra octaves / density
    double contrast = 1.0;    // 0..3 around mid
    double warp = 0.0;        // 0..1 domain warp amount
    int symmetry = 1;         // 1..12 rotational folds (1 = none)
    bool invert = false;
    [[nodiscard]] GenParams clamped() const;
    [[nodiscard]] std::string serialize() const;
    static GenParams deserialize(const std::string& s);
};

ledvideo::Frame renderGen(GenKind kind, int width, int height, double timeSec,
                          const GenParams& params = {});
// Same pixels, computed in tiles (proves tile-size independence for
// parallel/preview rendering). tile <= 0 means single tile.
ledvideo::Frame renderGenTiled(GenKind kind, int width, int height, double timeSec,
                               const GenParams& params, int tile);
// Downscaled preview (render small then nearest-upscale is NOT used;
// this renders directly at the reduced size, aspect preserved).
ledvideo::Frame renderGenPreview(GenKind kind, int width, int height,
                                 double timeSec, const GenParams& params,
                                 int maxDim = 160);

// ---- simulations (stateful, deterministic) ------------------------------------
class ReactionDiffusion { // Gray-Scott
public:
    ReactionDiffusion(int width = 96, int height = 96, std::uint64_t seed = 1);
    void reset(std::uint64_t seed = 1);
    void seedBlob(int cx, int cy, int radius);
    // Classic regimes: mitosis F=.0367 k=.0649, coral F=.0545 k=.062,
    // spots F=.035 k=.065, maze F=.029 k=.057.
    void setRegime(double feed, double kill) { feed_ = feed; kill_ = kill; }
    void step(int steps = 1);
    [[nodiscard]] int width() const { return w_; }
    [[nodiscard]] int height() const { return h_; }
    [[nodiscard]] double coverage() const; // fraction of cells with v > 0.2
    [[nodiscard]] std::uint64_t generation() const { return gen_; }
    ledvideo::Frame render(int outW, int outH, const std::string& palette = "Photon") const;
private:
    int w_, h_;
    double feed_ = 0.0545, kill_ = 0.062;
    std::vector<double> u_, v_;
    std::uint64_t gen_ = 0;
};

enum class CellRule { Life, BriansBrain, Seeds, Maze };
class CellularSim {
public:
    CellularSim(int width = 96, int height = 96, CellRule rule = CellRule::Life,
                std::uint64_t seed = 1, double density = 0.22);
    void reset(std::uint64_t seed, double density = 0.22);
    void setCell(int x, int y, int state); // wraps; 0 dead 1 alive 2 dying
    [[nodiscard]] int cell(int x, int y) const;
    void step(int steps = 1);              // toroidal wrap
    [[nodiscard]] std::size_t population() const;
    [[nodiscard]] std::uint64_t generation() const { return gen_; }
    ledvideo::Frame render(int outW, int outH, const std::string& palette = "Photon",
                           bool gridLines = false) const;
private:
    int w_, h_;
    CellRule rule_;
    std::vector<std::uint8_t> cells_;
    std::uint64_t gen_ = 0;
};

class ParticleField { // flow-field particles with fading trails
public:
    ParticleField(int width = 320, int height = 180, int count = 600,
                  std::uint64_t seed = 1);
    void reset(std::uint64_t seed = 1);
    // audioLevel 0..1 boosts speed/size; dt in seconds.
    void step(double dt, double audioLevel = 0);
    [[nodiscard]] std::size_t count() const { return parts_.size(); }
    [[nodiscard]] double meanSpeed() const;
    ledvideo::Frame render(const std::string& palette = "Photon") const;
private:
    struct Particle { double x, y, vx, vy, hue, life; };
    int w_, h_;
    std::vector<Particle> parts_;
    ledvideo::Frame trail_;
    double time_ = 0;
    std::uint64_t rng_ = 1;
};

// ---- colour tools ---------------------------------------------------------------
struct Hsv { double h = 0, s = 0, v = 0; }; // h 0..1
Hsv rgbToHsv(ledvideo::Pixel p);
ledvideo::Pixel hsvToRgb(Hsv hsv, std::uint8_t alpha = 255);
enum class Harmony { Complementary, Analogous, Triadic, SplitComplementary,
                     Monochrome, Tetradic };
Palette harmonyPalette(ledvideo::Pixel base, Harmony kind, const std::string& name = "");
Palette reversePalette(const Palette& p);
Palette rotatePalette(const Palette& p, double amount01);
Palette blendPalettes(const Palette& a, const Palette& b, double t);
// Deterministic k-means over a strided sample; stops sorted by luminance.
Palette extractPalette(const ledvideo::Frame& frame, int colors = 5,
                       const std::string& name = "Extracted");
// Remap luminance through a palette (duotone/gradient-map).
ledvideo::Frame gradientMap(const ledvideo::Frame& frame, const Palette& palette);

// ---- post-FX chain ----------------------------------------------------------------
struct PostFx {
    double vignette = 0;          // 0..1
    double scanlines = 0;         // 0..1
    double grain = 0;             // 0..1 deterministic per (x,y,frameSeed)
    int chromaticPx = 0;          // -16..16 channel shift
    int posterizeLevels = 0;      // 0 = off, else 2..32
    double threshold = -1;        // -1 off, else 0..1 luminance threshold
    bool invert = false;
    double hueRotateDeg = 0;      // -360..360
    double saturation = 1;        // 0..3
    int pixelate = 1;             // block size >= 1
    int blurRadius = 0;           // box blur 0..16
    double bloom = 0;             // 0..2 blurred-bright add
    bool dither = false;          // 4x4 Bayer ordered dither to 16 levels
    double edgeAmount = 0;        // 0..2 Sobel edge overlay (add)
    bool mirrorX = false, mirrorY = false;
    int kaleidoSegments = 1;      // 1 = off
    double swirl = 0;             // radians at centre, falls off with radius
    int tileX = 1, tileY = 1;     // repeat sampling
    [[nodiscard]] bool isIdentity() const;
    [[nodiscard]] PostFx clamped() const;
    [[nodiscard]] std::string serialize() const;
    static PostFx deserialize(const std::string& s);
};
// Fixed documented order: tile/mirror/kaleido/swirl/pixelate (spatial) ->
// blur -> chromatic -> hue/saturation/invert/posterize/threshold/dither ->
// edge -> bloom -> scanlines/vignette/grain.
ledvideo::Frame applyPostFx(const ledvideo::Frame& frame, const PostFx& fx,
                            std::uint64_t frameSeed = 0);
ledvideo::Frame boxBlur(const ledvideo::Frame& frame, int radius);
ledvideo::Frame sobelEdges(const ledvideo::Frame& frame);

// ---- node graph ---------------------------------------------------------------------
enum class NodeKind { GenSource, Media2Source, Solid, Gradient, PostFxNode,
                      Blend, MaskLuminance, Transform };
std::string toString(NodeKind k);
struct GraphNode {
    std::string id;
    NodeKind kind = NodeKind::GenSource;
    std::vector<std::string> inputs;      // node ids, arity per kind
    GenKind genKind = GenKind::JuliaFractal;
    GenParams genParams{};
    media2::ShaderKind shaderKind = media2::ShaderKind::Plasma;
    ShaderParams shaderParams{};
    ledvideo::Pixel solid{34, 211, 238, 255};
    std::string palette = "Photon";       // Gradient / MaskLuminance
    double gradientAngleDeg = 0;
    PostFx fx{};
    ledvideo::BlendMode blend = ledvideo::BlendMode::Normal;
    double opacity = 1;                   // Blend / MaskLuminance strength
    double offsetX = 0, offsetY = 0;      // Transform (normalized, wraps)
    double scaleXY = 1, rotationDeg = 0;  // Transform
    bool enabled = true;                  // disabled pass-through = first input/black
};
class ShaderGraph {
public:
    bool addNode(GraphNode node, std::string* error = nullptr);
    bool removeNode(const std::string& id); // also unlinks it from inputs
    [[nodiscard]] const GraphNode* node(const std::string& id) const;
    [[nodiscard]] GraphNode* node(const std::string& id);
    [[nodiscard]] std::size_t size() const { return nodes_.size(); }
    // Missing inputs, wrong arity, cycles, unknown output.
    [[nodiscard]] std::vector<std::string> validate(const std::string& outputId) const;
    [[nodiscard]] std::vector<std::string> topoOrder(const std::string& outputId) const;
    // Invalid graph/size -> invalid frame (never a stale/partial image).
    ledvideo::Frame render(const std::string& outputId, int width, int height,
                           double timeSec) const;
    [[nodiscard]] std::string serialize() const;
    bool deserialize(const std::string& s, std::string* error = nullptr);
private:
    std::map<std::string, GraphNode> nodes_;
};

// ---- automation -----------------------------------------------------------------------
enum class Ease { Linear, Smooth, EaseIn, EaseOut, Hold };
double applyEase(Ease e, double t);
struct Keyframe { double t = 0, value = 0; Ease easeToNext = Ease::Smooth; };
class ParamTrack {
public:
    void add(Keyframe key);               // keeps sorted; same t replaces
    void clear() { keys_.clear(); }
    [[nodiscard]] std::size_t size() const { return keys_.size(); }
    [[nodiscard]] double sample(double t) const;              // clamped ends
    [[nodiscard]] double sampleLooped(double t, double loopDur) const;
private:
    std::vector<Keyframe> keys_;
};
enum class LfoShape { Sine, Triangle, Square, Saw, RandomHold };
struct Lfo {
    LfoShape shape = LfoShape::Sine;
    double rateHz = 0.25, depth = 0.5, offset = 0.5, phase = 0; // phase 0..1
    std::uint64_t seed = 1;
    [[nodiscard]] double sample(double t) const; // offset +/- depth, unclamped
};
// Apply named tracks/LFOs to shader params via media2's uniform registry.
// Unknown uniform names are reported, known ones applied (then clamped).
std::vector<std::string> applyAutomation(
    ShaderParams& params, const std::map<std::string, ParamTrack>& tracks,
    const std::map<std::string, Lfo>& lfos, double t, double loopDur = 0);
// Snap a time to the nearest beat subdivision (bpm > 0), else returns t.
double quantizeToBeat(double t, double bpm, int subdivision = 1);

// ---- presets ----------------------------------------------------------------------------
struct GenPreset {
    std::string name, category;   // ambient|energy|geometric|organic|retro
    GenKind kind = GenKind::JuliaFractal;
    GenParams params{};
    PostFx fx{};
};
std::vector<GenPreset> builtinGenPresets();
std::optional<GenPreset> genPresetByName(const std::string& name);
// Suggest-only AI hook (pure function; caller previews before applying).
struct GenSuggestion { GenPreset preset; std::string rationale; double confidence = 0; };
GenSuggestion suggestGen(const std::string& mood, double energy01, double bpm = 0);

} // namespace lumen::media3
