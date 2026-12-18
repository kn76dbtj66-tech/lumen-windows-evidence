#include "lumen/ledvideo/frame.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::ledvideo {
namespace {
std::uint8_t toByte(double v) {
    return std::uint8_t(std::lround(std::clamp(v, 0.0, 255.0)));
}
Pixel lerpPixel(Pixel a, Pixel b, double t) {
    return {toByte(a.r + (b.r - a.r) * t), toByte(a.g + (b.g - a.g) * t),
            toByte(a.b + (b.b - a.b) * t), toByte(a.a + (b.a - a.a) * t)};
}
} // namespace

bool ColorAdjust::isIdentity() const {
    return brightness == 1 && contrast == 1 && gamma == 1 && saturation == 1 && opacity == 1;
}
ColorAdjust ColorAdjust::clamped() const {
    ColorAdjust c = *this;
    c.brightness = std::clamp(c.brightness, 0.0, 4.0);
    c.contrast = std::clamp(c.contrast, 0.0, 4.0);
    c.gamma = std::clamp(c.gamma, 0.1, 4.0);
    c.saturation = std::clamp(c.saturation, 0.0, 4.0);
    c.opacity = std::clamp(c.opacity, 0.0, 1.0);
    return c;
}

Frame::Frame(int width, int height, Pixel fill)
    : width_(std::max(0, width)), height_(std::max(0, height)),
      pixels_(std::size_t(width_) * std::size_t(height_), fill) {}

std::optional<Pixel> Frame::at(int x, int y) const {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return std::nullopt;
    return pixels_[std::size_t(y) * width_ + x];
}
bool Frame::set(int x, int y, Pixel p) {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return false;
    pixels_[std::size_t(y) * width_ + x] = p;
    return true;
}
void Frame::fill(Pixel p) { std::fill(pixels_.begin(), pixels_.end(), p); }
void Frame::fillRect(RectI r, Pixel p) {
    int x0 = std::max(0, r.x), y0 = std::max(0, r.y);
    int x1 = std::min(width_, r.x + r.w), y1 = std::min(height_, r.y + r.h);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) pixels_[std::size_t(y) * width_ + x] = p;
}

Pixel Frame::sampleUv(double u, double v, SampleMode mode) const {
    if (!valid()) return {0, 0, 0, 0};
    u = std::clamp(u, 0.0, 1.0); v = std::clamp(v, 0.0, 1.0);
    if (mode == SampleMode::Nearest) {
        int x = std::min(width_ - 1, int(u * width_));
        int y = std::min(height_ - 1, int(v * height_));
        return pixels_[std::size_t(y) * width_ + x];
    }
    double fx = std::clamp(u * width_ - 0.5, 0.0, width_ - 1.0);
    double fy = std::clamp(v * height_ - 0.5, 0.0, height_ - 1.0);
    int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
    int x1 = std::min(width_ - 1, x0 + 1), y1 = std::min(height_ - 1, y0 + 1);
    double tx = fx - x0, ty = fy - y0;
    Pixel top = lerpPixel(pixels_[std::size_t(y0) * width_ + x0],
                          pixels_[std::size_t(y0) * width_ + x1], tx);
    Pixel bot = lerpPixel(pixels_[std::size_t(y1) * width_ + x0],
                          pixels_[std::size_t(y1) * width_ + x1], tx);
    return lerpPixel(top, bot, ty);
}
Pixel Frame::sampleRectUv(RectF r, double u, double v, SampleMode mode) const {
    return sampleUv(r.u0 + (r.u1 - r.u0) * u, r.v0 + (r.v1 - r.v0) * v, mode);
}

RectI Frame::fittedRect(RectI dst, double srcAspect, FitMode fit) {
    if (dst.w <= 0 || dst.h <= 0 || srcAspect <= 0) return {dst.x, dst.y, 0, 0};
    if (fit == FitMode::Stretch || fit == FitMode::Cover) return dst;
    if (fit == FitMode::OneToOneCenter) return dst; // caller crops via src rect
    double dstAspect = double(dst.w) / dst.h;
    int w = dst.w, h = dst.h;
    if (srcAspect > dstAspect) h = std::max(1, int(std::lround(dst.w / srcAspect)));
    else w = std::max(1, int(std::lround(dst.h * srcAspect)));
    return {dst.x + (dst.w - w) / 2, dst.y + (dst.h - h) / 2, w, h};
}

Pixel Frame::blendPixel(Pixel dst, Pixel src, double opacity, BlendMode mode) {
    double a = std::clamp(opacity, 0.0, 1.0) * (src.a / 255.0);
    auto ch = [&](double d, double s) {
        double out = s;
        switch (mode) {
            case BlendMode::Normal: out = s; break;
            case BlendMode::Add: out = std::min(255.0, d + s); break;
            case BlendMode::Multiply: out = d * s / 255.0; break;
            case BlendMode::Screen: out = 255.0 - (255.0 - d) * (255.0 - s) / 255.0; break;
        }
        return toByte(d + (out - d) * a);
    };
    Pixel p{ch(dst.r, src.r), ch(dst.g, src.g), ch(dst.b, src.b), 255};
    p.a = toByte(dst.a + (255.0 - dst.a) * a);
    return p;
}

std::size_t Frame::blit(const Frame& src, RectI dst, RectF srcRect, FitMode fit,
                        double opacity, BlendMode blend, SampleMode sample) {
    if (!valid() || !src.valid() || dst.w <= 0 || dst.h <= 0) return 0;
    // Fast path: 1:1 full-frame opaque copy (the common wall-mapping case).
    if (blend == BlendMode::Normal && opacity >= 1.0 && fit == FitMode::Stretch &&
        srcRect.u0 == 0 && srcRect.v0 == 0 && srcRect.u1 == 1 && srcRect.v1 == 1 &&
        dst.w == src.width() && dst.h == src.height() &&
        dst.x >= 0 && dst.y >= 0 && dst.x + dst.w <= width_ && dst.y + dst.h <= height_ &&
        std::all_of(src.pixels_.begin(), src.pixels_.end(),
                    [](Pixel px) { return px.a == 255; })) {
        for (int y = 0; y < dst.h; ++y)
            std::copy_n(src.pixels_.begin() + std::size_t(y) * src.width(), dst.w,
                        pixels_.begin() + std::size_t(dst.y + y) * width_ + dst.x);
        return std::size_t(dst.w) * dst.h;
    }
    // Cover: shrink the source rect to the destination aspect.
    if (fit == FitMode::Cover) {
        double sw = (srcRect.u1 - srcRect.u0) * src.width();
        double sh = (srcRect.v1 - srcRect.v0) * src.height();
        if (sw > 0 && sh > 0) {
            double srcAspect = sw / sh, dstAspect = double(dst.w) / dst.h;
            if (srcAspect > dstAspect) {
                double keep = dstAspect / srcAspect, mid = (srcRect.u0 + srcRect.u1) / 2;
                double half = (srcRect.u1 - srcRect.u0) * keep / 2;
                srcRect.u0 = mid - half; srcRect.u1 = mid + half;
            } else {
                double keep = srcAspect / dstAspect, mid = (srcRect.v0 + srcRect.v1) / 2;
                double half = (srcRect.v1 - srcRect.v0) * keep / 2;
                srcRect.v0 = mid - half; srcRect.v1 = mid + half;
            }
        }
    }
    RectI area = fittedRect(dst, src.aspect(), fit);
    if (fit == FitMode::OneToOneCenter) {
        int w = std::min(dst.w, src.width()), h = std::min(dst.h, src.height());
        area = {dst.x + (dst.w - w) / 2, dst.y + (dst.h - h) / 2, w, h};
        double fu = double(w) / src.width(), fv = double(h) / src.height();
        srcRect = {0.5 - fu / 2, 0.5 - fv / 2, 0.5 + fu / 2, 0.5 + fv / 2};
    }
    std::size_t written = 0;
    for (int y = 0; y < area.h; ++y) {
        int dy = area.y + y;
        if (dy < 0 || dy >= height_) continue;
        double v = (y + 0.5) / area.h;
        for (int x = 0; x < area.w; ++x) {
            int dx = area.x + x;
            if (dx < 0 || dx >= width_) continue;
            double u = (x + 0.5) / area.w;
            Pixel s = src.sampleRectUv(srcRect, u, v, sample);
            Pixel& d = pixels_[std::size_t(dy) * width_ + dx];
            d = (blend == BlendMode::Normal && opacity >= 1.0 && s.a == 255)
                    ? s : blendPixel(d, s, opacity, blend);
            ++written;
        }
    }
    return written;
}

void Frame::applyColor(const ColorAdjust& raw) {
    ColorAdjust adj = raw.clamped();
    if (adj.isIdentity()) return;
    for (Pixel& p : pixels_) {
        double r = p.r / 255.0, g = p.g / 255.0, b = p.b / 255.0;
        double lum = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        r = lum + (r - lum) * adj.saturation;
        g = lum + (g - lum) * adj.saturation;
        b = lum + (b - lum) * adj.saturation;
        auto tone = [&](double c) {
            c = (c - 0.5) * adj.contrast + 0.5;
            c *= adj.brightness;
            c = std::pow(std::clamp(c, 0.0, 1.0), 1.0 / adj.gamma);
            return toByte(c * 255.0);
        };
        p = {tone(r), tone(g), tone(b), toByte(p.a * adj.opacity)};
    }
}

Frame Frame::flipped(bool horizontal, bool vertical) const {
    Frame out(width_, height_);
    for (int y = 0; y < height_; ++y)
        for (int x = 0; x < width_; ++x)
            out.set(horizontal ? width_ - 1 - x : x, vertical ? height_ - 1 - y : y,
                    pixels_[std::size_t(y) * width_ + x]);
    out.sequence = sequence; out.timestampUs = timestampUs; out.sourceId = sourceId;
    return out;
}
Frame Frame::rotated90(bool clockwise) const {
    Frame out(height_, width_);
    for (int y = 0; y < height_; ++y)
        for (int x = 0; x < width_; ++x) {
            Pixel p = pixels_[std::size_t(y) * width_ + x];
            if (clockwise) out.set(height_ - 1 - y, x, p);
            else out.set(y, width_ - 1 - x, p);
        }
    out.sequence = sequence; out.timestampUs = timestampUs; out.sourceId = sourceId;
    return out;
}
Frame Frame::scaled(int w, int h, SampleMode mode) const {
    Frame out(w, h);
    if (!valid() || !out.valid()) return out;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            out.set(x, y, sampleUv((x + 0.5) / w, (y + 0.5) / h, mode));
    out.sequence = sequence; out.timestampUs = timestampUs; out.sourceId = sourceId;
    return out;
}
Frame Frame::cropped(RectI r) const {
    int x0 = std::max(0, r.x), y0 = std::max(0, r.y);
    int x1 = std::min(width_, r.x + r.w), y1 = std::min(height_, r.y + r.h);
    if (x1 <= x0 || y1 <= y0) return {};
    Frame out(x1 - x0, y1 - y0);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            out.set(x - x0, y - y0, pixels_[std::size_t(y) * width_ + x]);
    out.sequence = sequence; out.timestampUs = timestampUs; out.sourceId = sourceId;
    return out;
}
std::uint64_t Frame::checksum() const {
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&](std::uint64_t v) { h ^= v; h *= 1099511628211ull; };
    mix(std::uint64_t(width_)); mix(std::uint64_t(height_));
    for (Pixel p : pixels_) mix(p.packedRgba());
    return h;
}
FrameStats Frame::stats() const {
    FrameStats s; s.checksum = checksum();
    if (pixels_.empty()) return s;
    double sr = 0, sg = 0, sb = 0, sa = 0, sl = 0;
    s.minLuminance = 1; s.maxLuminance = 0;
    for (Pixel p : pixels_) {
        sr += p.r; sg += p.g; sb += p.b; sa += p.a;
        double l = p.luminance(); sl += l;
        s.minLuminance = std::min(s.minLuminance, l);
        s.maxLuminance = std::max(s.maxLuminance, l);
        if (p.r || p.g || p.b) ++s.nonBlackPixels;
    }
    double n = double(pixels_.size());
    s.avgR = sr / n; s.avgG = sg / n; s.avgB = sb / n; s.avgA = sa / n;
    s.avgLuminance = sl / n;
    return s;
}

std::string toString(SampleMode m) { return m == SampleMode::Nearest ? "nearest" : "bilinear"; }
std::string toString(FitMode m) {
    switch (m) { case FitMode::Stretch: return "stretch"; case FitMode::Contain: return "contain";
                 case FitMode::Cover: return "cover"; case FitMode::OneToOneCenter: return "1:1"; }
    return "?";
}
std::string toString(BlendMode m) {
    switch (m) { case BlendMode::Normal: return "normal"; case BlendMode::Add: return "add";
                 case BlendMode::Multiply: return "multiply"; case BlendMode::Screen: return "screen"; }
    return "?";
}

} // namespace lumen::ledvideo
