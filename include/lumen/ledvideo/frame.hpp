#pragma once
// LUMEN ledvideo — virtual RGBA8 frames. Demo/virtual only: no capture
// device, no GPU texture sharing, no physical video output is performed here.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::ledvideo {

struct Pixel {
    std::uint8_t r = 0, g = 0, b = 0, a = 255;
    bool operator==(const Pixel&) const = default;
    [[nodiscard]] std::uint32_t packedRgba() const {
        return (std::uint32_t(r) << 24) | (std::uint32_t(g) << 16) |
               (std::uint32_t(b) << 8) | std::uint32_t(a);
    }
    static Pixel fromPackedRgba(std::uint32_t v) {
        return {std::uint8_t(v >> 24), std::uint8_t(v >> 16),
                std::uint8_t(v >> 8), std::uint8_t(v)};
    }
    [[nodiscard]] double luminance() const { // Rec.709, 0..1
        return (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255.0;
    }
};

struct RectI { int x = 0, y = 0, w = 0, h = 0; bool operator==(const RectI&) const = default; };
// Normalized rectangle, origin top-left. Values may exceed 0..1 for
// overscan; helpers clamp where a sampling rect is required.
struct RectF { double u0 = 0, v0 = 0, u1 = 1, v1 = 1; bool operator==(const RectF&) const = default; };

enum class SampleMode { Nearest, Bilinear };
enum class FitMode { Stretch, Contain, Cover, OneToOneCenter };
enum class BlendMode { Normal, Add, Multiply, Screen };

struct ColorAdjust {
    double brightness = 1.0; // multiplier 0..4
    double contrast = 1.0;   // around 0.5, 0..4
    double gamma = 1.0;      // 0.1..4 (applied as pow(c, 1/gamma))
    double saturation = 1.0; // 0..4
    double opacity = 1.0;    // 0..1, scales alpha
    [[nodiscard]] bool isIdentity() const;
    [[nodiscard]] ColorAdjust clamped() const;
};

struct FrameStats {
    double avgR = 0, avgG = 0, avgB = 0, avgA = 0, avgLuminance = 0;
    double minLuminance = 0, maxLuminance = 0;
    std::uint64_t checksum = 0;
    std::size_t nonBlackPixels = 0;
};

class Frame {
public:
    Frame() = default;
    Frame(int width, int height, Pixel fill = {0, 0, 0, 255});
    [[nodiscard]] bool valid() const {
        return width_ > 0 && height_ > 0 &&
               pixels_.size() == std::size_t(width_) * std::size_t(height_);
    }
    [[nodiscard]] int width() const { return width_; }
    [[nodiscard]] int height() const { return height_; }
    [[nodiscard]] double aspect() const {
        return height_ > 0 ? double(width_) / double(height_) : 0.0;
    }
    [[nodiscard]] std::size_t pixelCount() const { return pixels_.size(); }
    [[nodiscard]] const std::vector<Pixel>& pixels() const { return pixels_; }
    [[nodiscard]] std::vector<Pixel>& pixels() { return pixels_; }

    std::uint64_t sequence = 0;
    std::int64_t timestampUs = 0; // monotonic capture/generation time
    std::string sourceId;

    [[nodiscard]] std::optional<Pixel> at(int x, int y) const;
    bool set(int x, int y, Pixel p);
    void fill(Pixel p);
    void fillRect(RectI rect, Pixel p); // clipped
    // u,v in 0..1 (clamped). Pixel centres sit at (i+0.5)/size.
    [[nodiscard]] Pixel sampleUv(double u, double v, SampleMode mode = SampleMode::Bilinear) const;
    // Sample a sub-rectangle: local (u,v) maps into rect.
    [[nodiscard]] Pixel sampleRectUv(RectF rect, double u, double v,
                                     SampleMode mode = SampleMode::Bilinear) const;

    // Composite src into dstRect honouring fit/opacity/blend. Returns pixels written.
    std::size_t blit(const Frame& src, RectI dstRect, RectF srcRect = {},
                     FitMode fit = FitMode::Stretch, double opacity = 1.0,
                     BlendMode blend = BlendMode::Normal,
                     SampleMode sample = SampleMode::Bilinear);
    void applyColor(const ColorAdjust& adjust);
    [[nodiscard]] Frame flipped(bool horizontal, bool vertical) const;
    [[nodiscard]] Frame rotated90(bool clockwise) const;
    [[nodiscard]] Frame scaled(int width, int height,
                               SampleMode mode = SampleMode::Bilinear) const;
    [[nodiscard]] Frame cropped(RectI rect) const; // clipped; empty if no overlap
    [[nodiscard]] FrameStats stats() const;
    [[nodiscard]] std::uint64_t checksum() const; // FNV-1a over RGBA + size

    static Pixel blendPixel(Pixel dst, Pixel src, double opacity, BlendMode mode);
    // Destination rect actually covered for a fit mode (letterbox/pillarbox).
    static RectI fittedRect(RectI dst, double srcAspect, FitMode fit);

private:
    int width_ = 0, height_ = 0;
    std::vector<Pixel> pixels_;
};

std::string toString(SampleMode m);
std::string toString(FitMode m);
std::string toString(BlendMode m);

} // namespace lumen::ledvideo
