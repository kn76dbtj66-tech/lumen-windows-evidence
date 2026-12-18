#pragma once
// LUMEN media6 — colour pipeline depth: 3D LUTs (.cube import/export,
// trilinear sampling, generation, mixing, composition), gamut conversion
// between common primaries, HDR tone mapping and a suggest-only patch-fit
// calibration helper. Pure math on caller-supplied values / virtual
// frames: no display, projector or LED output is driven.
#include "lumen/ledvideo/frame.hpp"
#include <optional>
#include <string>
#include <vector>

namespace lumen::media6 {

struct RgbF {
    double r = 0, g = 0, b = 0;  // nominally 0..1, may exceed for HDR
    bool operator==(const RgbF&) const = default;
    [[nodiscard]] RgbF clamped(double lo = 0, double hi = 1) const;
    [[nodiscard]] double luma709() const;
};

class Lut3D {
public:
    Lut3D() = default;
    explicit Lut3D(int size);  // identity; size clamped to 2..64
    static Lut3D identity(int size);
    [[nodiscard]] int size() const { return size_; }
    [[nodiscard]] bool valid() const;
    [[nodiscard]] std::vector<std::string> validate() const;
    std::string title;
    RgbF domainMin{0, 0, 0}, domainMax{1, 1, 1};
    // Node access, indices 0..size-1 per axis (r fastest in storage/.cube).
    [[nodiscard]] RgbF at(int ri, int gi, int bi) const;
    bool set(int ri, int gi, int bi, RgbF v);
    // Trilinear sample; input mapped through the domain and clamped.
    [[nodiscard]] RgbF apply(RgbF in) const;
    [[nodiscard]] ledvideo::Pixel applyPixel(ledvideo::Pixel p, double strength01 = 1) const;
    // In-place over a virtual frame; returns pixels changed.
    std::size_t applyFrame(ledvideo::Frame& f, double strength01 = 1) const;
    // Blend node-wise with another LUT of the same size.
    [[nodiscard]] std::optional<Lut3D> mix(const Lut3D& other, double t01) const;
    // New LUT (this size) = other(this(x)) sampled at this LUT's nodes.
    [[nodiscard]] Lut3D then(const Lut3D& other) const;
    struct Stats { double maxDeviation = 0, meanDeviation = 0; int clippedNodes = 0; };
    [[nodiscard]] Stats stats() const;  // deviation from identity
    [[nodiscard]] std::string serializeCube() const;
    static std::optional<Lut3D> parseCube(const std::string& text);
private:
    int size_ = 0;
    std::vector<RgbF> nodes_;
    [[nodiscard]] std::size_t index(int r, int g, int b) const;
};

struct LutParams {
    RgbF lift{0, 0, 0};        // added at black
    RgbF gain{1, 1, 1};        // multiplier at white
    double gamma = 1;          // >1 brightens midtones (pow(c,1/gamma))
    double contrast = 1;       // around 0.5
    double saturation = 1;     // 0 = mono
    double temperature = 0;    // -1 cool .. +1 warm
    [[nodiscard]] std::vector<std::string> validate() const;
};
RgbF applyParams(RgbF in, const LutParams& p);
Lut3D generateLut(int size, const LutParams& p, const std::string& title = "");
// Approximate blackbody white point as RGB gains (normalised, max = 1).
RgbF kelvinGains(double kelvin);

// ---- gamut conversion (linear-light values, D65) --------------------------
enum class Gamut { Srgb, Rec2020, DciP3, AdobeRgb };
std::string toString(Gamut g);
std::optional<Gamut> gamutFromString(const std::string& s);
RgbF convertGamut(RgbF linear, Gamut from, Gamut to);
// True when every channel of the converted colour is inside 0..1.
bool inGamut(RgbF linear, Gamut from, Gamut to, double eps = 1e-9);
// Desaturate toward luma just enough to fit the target gamut.
RgbF fitToGamut(RgbF linear, Gamut from, Gamut to);

// ---- tone mapping -----------------------------------------------------------
enum class ToneMap { None, Reinhard, AcesApprox, SoftClip };
std::string toString(ToneMap t);
std::optional<ToneMap> toneMapFromString(const std::string& s);
double toneMapScalar(double x, ToneMap t);          // HDR x>=0 -> 0..1
RgbF toneMapRgb(RgbF hdr, ToneMap t, double exposureEv = 0);

// ---- suggest-only patch fit ---------------------------------------------------
// Given measured vs target patch colours, fit per-channel gain + a shared
// gamma. Pure suggestion: caller previews (e.g. generateLut) before use.
struct PatchSample { RgbF measured, target; };
struct CalibrationSuggestion {
    LutParams params;
    double residualBefore = 0, residualAfter = 0;  // mean abs error
    double confidence = 0;                          // 0..1
    std::string rationale;
};
CalibrationSuggestion suggestCalibration(const std::vector<PatchSample>& patches);

} // namespace lumen::media6
