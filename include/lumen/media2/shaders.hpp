#pragma once
// LUMEN media2 — generative "shaders" rendered on CPU into ledvideo frames.
// Deterministic: same (kind,size,time,params) -> identical pixels, so looks
// are reproducible in tests, previews and cue recall. No GPU, no GLSL, no
// external assets. Audio-reactive kinds consume caller-supplied band levels
// (they never open an audio device).
#include "lumen/ledvideo/frame.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media2 {

enum class ShaderKind {
    Plasma, GradientFlow, NoiseFbm, Voronoi, Kaleidoscope, Rings, Waves,
    Starfield, Tunnel, Aurora, Metaballs, GridWarp, SpectrumBars,
    CheckerPulse, Spiral, Liquid
};
std::string toString(ShaderKind k);
std::optional<ShaderKind> shaderFromString(const std::string& s);
std::vector<ShaderKind> allShaders();
bool isAudioReactive(ShaderKind k);

struct PaletteStop { double pos = 0; ledvideo::Pixel color{0, 0, 0, 255}; };
struct Palette {
    std::string name;
    std::vector<PaletteStop> stops; // sorted by pos on use
    [[nodiscard]] ledvideo::Pixel sample(double t) const; // t wraps 0..1
};
Palette paletteByName(const std::string& name); // unknown -> Photon
std::vector<std::string> paletteNames();

struct ShaderParams {
    double speed = 1.0;       // 0..4 time multiplier
    double scale = 1.0;       // 0.1..8 spatial frequency
    double intensity = 1.0;   // 0..2 brightness
    double hueShift = 0.0;    // 0..1 palette rotation
    double complexity = 0.5;  // 0..1 (octaves / cell count / arms)
    double centerX = 0.5, centerY = 0.5; // 0..1
    double rotationDeg = 0.0; // -180..180
    double audioLevel = 0.0;  // 0..1 overall level (reactive kinds)
    std::array<double, 8> bands{}; // 0..1 per-band levels
    double beatPhase = 0.0;   // 0..1, 0 = on the beat
    std::uint64_t seed = 1;
    std::string palette = "Photon";
    [[nodiscard]] ShaderParams clamped() const;
    [[nodiscard]] std::string serialize() const;          // k=v;k=v
    static ShaderParams deserialize(const std::string& s); // tolerant
};

struct UniformDesc {
    std::string name, label, unit;
    double min = 0, max = 1, def = 0;
};
// UI/AI-facing parameter registry for a shader (all share core uniforms;
// reactive kinds add audioLevel/beatPhase).
std::vector<UniformDesc> uniformsFor(ShaderKind k);
bool setUniform(ShaderParams& p, const std::string& name, double value);
std::optional<double> getUniform(const ShaderParams& p, const std::string& name);

// Core renderer. Invalid size -> invalid frame.
ledvideo::Frame renderShader(ShaderKind kind, int width, int height,
                             double timeSec, const ShaderParams& params = {});

// One layer of a generative stack, composited bottom-to-top.
struct ShaderLayer {
    ShaderKind kind = ShaderKind::Plasma;
    ShaderParams params{};
    double opacity = 1.0;
    ledvideo::BlendMode blend = ledvideo::BlendMode::Normal;
    bool enabled = true;
};
ledvideo::Frame renderShaderStack(const std::vector<ShaderLayer>& layers,
                                  int width, int height, double timeSec);
// Linear crossfade between two same-size frames (t clamped 0..1).
ledvideo::Frame crossfadeFrames(const ledvideo::Frame& a, const ledvideo::Frame& b, double t);

// Deterministic value-noise helpers (also useful to other modules/tests).
double hashNoise2(double x, double y, std::uint64_t seed);
double valueNoise(double x, double y, std::uint64_t seed);
double fbm(double x, double y, int octaves, std::uint64_t seed); // ~0..1

// AI hook (suggest-only): map a mood/energy description to a shader+params.
// Pure function, no model; the caller previews before applying.
struct ShaderSuggestion { ShaderKind kind; ShaderParams params; std::string rationale; double confidence = 0; };
ShaderSuggestion suggestShader(const std::string& mood, double energy01, double bpm = 0);

} // namespace lumen::media2
