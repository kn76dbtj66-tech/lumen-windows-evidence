#include "lumen/media8/immersive.hpp"
#include "lumen/media8/restoration.hpp"  // translateFrame
#include <algorithm>
#include <array>
#include <cmath>

namespace lumen::media8 {
namespace {
using ledvideo::Frame;
using ledvideo::Pixel;
constexpr double kDeg = M_PI / 180.0;
struct Vec3 { double x, y, z; };
Vec3 norm(Vec3 v) {
    double n = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return n > 0 ? Vec3{v.x / n, v.y / n, v.z / n} : Vec3{0, 0, 1};
}
// Direction convention: yaw 0/pitch 0 = +Z, yaw+ = +X (right), pitch+ = +Y.
Vec3 dirFromYawPitch(double yawDeg, double pitchDeg) {
    double y = yawDeg * kDeg, p = pitchDeg * kDeg;
    return {std::sin(y) * std::cos(p), std::sin(p), std::cos(y) * std::cos(p)};
}
Pixel sampleDir(const Frame& equirect, Vec3 d) {
    d = norm(d);
    double yaw = std::atan2(d.x, d.z) / kDeg;
    double pitch = std::asin(std::clamp(d.y, -1.0, 1.0)) / kDeg;
    return equirectSample(equirect, yaw, pitch);
}
std::uint8_t clampByte(double v) {
    return std::uint8_t(std::clamp(std::lround(v), 0L, 255L));
}
} // namespace

std::string toString(StereoLayout m) {
    switch (m) {
        case StereoLayout::SideBySide: return "side-by-side";
        case StereoLayout::TopBottom: return "top-bottom";
        case StereoLayout::Anaglyph: return "anaglyph";
        case StereoLayout::LeftOnly: return "left-only";
        case StereoLayout::RightOnly: return "right-only";
    }
    return "side-by-side";
}
std::optional<StereoLayout> stereoLayoutFromString(const std::string& s) {
    if (s == "side-by-side" || s == "sbs") return StereoLayout::SideBySide;
    if (s == "top-bottom" || s == "tab") return StereoLayout::TopBottom;
    if (s == "anaglyph") return StereoLayout::Anaglyph;
    if (s == "left-only") return StereoLayout::LeftOnly;
    if (s == "right-only") return StereoLayout::RightOnly;
    return std::nullopt;
}
std::string toString(CubeFace f) {
    switch (f) {
        case CubeFace::Front: return "front";
        case CubeFace::Back: return "back";
        case CubeFace::Left: return "left";
        case CubeFace::Right: return "right";
        case CubeFace::Top: return "top";
        case CubeFace::Bottom: return "bottom";
    }
    return "front";
}

Pixel equirectSample(const Frame& equirect, double yawDeg, double pitchDeg) {
    if (!equirect.valid()) return {0, 0, 0, 255};
    double yaw = std::fmod(yawDeg + 180.0, 360.0);
    if (yaw < 0) yaw += 360.0;
    double u = yaw / 360.0;  // yaw -180 -> u 0, yaw 0 -> u 0.5
    double v = (90.0 - std::clamp(pitchDeg, -90.0, 90.0)) / 180.0;
    // Bilinear with horizontal wrap (sampleUv clamps, so do it manually).
    double fx = u * equirect.width() - 0.5;
    double fy = std::clamp(v * equirect.height() - 0.5, 0.0,
                           equirect.height() - 1.0);
    int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
    double tx = fx - x0, ty = fy - y0;
    int y1 = std::min(y0 + 1, equirect.height() - 1);
    auto wrapX = [&](int x) {
        int w = equirect.width();
        return ((x % w) + w) % w;
    };
    Pixel p00 = *equirect.at(wrapX(x0), y0), p10 = *equirect.at(wrapX(x0 + 1), y0);
    Pixel p01 = *equirect.at(wrapX(x0), y1), p11 = *equirect.at(wrapX(x0 + 1), y1);
    auto mix = [&](int a, int b, int c, int d) {
        return clampByte(a * (1 - tx) * (1 - ty) + b * tx * (1 - ty) +
                         c * (1 - tx) * ty + d * tx * ty);
    };
    return {mix(p00.r, p10.r, p01.r, p11.r), mix(p00.g, p10.g, p01.g, p11.g),
            mix(p00.b, p10.b, p01.b, p11.b), mix(p00.a, p10.a, p01.a, p11.a)};
}

std::vector<std::string> Viewport::validate() const {
    std::vector<std::string> issues;
    if (!(fovDeg > 1 && fovDeg < 179)) issues.push_back("fovDeg must be in (1,179)");
    if (pitchDeg < -90 || pitchDeg > 90) issues.push_back("pitchDeg must be in [-90,90]");
    if (!std::isfinite(yawDeg)) issues.push_back("yawDeg must be finite");
    return issues;
}

Frame renderViewport(const Frame& equirect, int outW, int outH, const Viewport& vp) {
    if (!equirect.valid() || !vp.validate().empty()) return {};
    outW = std::clamp(outW, 1, 4096);
    outH = std::clamp(outH, 1, 4096);
    Vec3 fwd = dirFromYawPitch(vp.yawDeg, vp.pitchDeg);
    // Right = normalize(cross(fwd, worldUp)) with pole fallback; up = cross(right, fwd).
    Vec3 worldUp{0, 1, 0};
    if (std::abs(fwd.y) > 0.999) worldUp = {0, 0, fwd.y > 0 ? -1.0 : 1.0};
    Vec3 right = norm({fwd.y * worldUp.z - fwd.z * worldUp.y,
                       fwd.z * worldUp.x - fwd.x * worldUp.z,
                       fwd.x * worldUp.y - fwd.y * worldUp.x});
    // cross(fwd, up) points left in this convention; flip to get right.
    right = {-right.x, -right.y, -right.z};
    Vec3 up = {fwd.y * right.z - fwd.z * right.y,
               fwd.z * right.x - fwd.x * right.z,
               fwd.x * right.y - fwd.y * right.x};  // cross(fwd, right)
    double tanHalf = std::tan(vp.fovDeg * kDeg / 2);
    double aspect = double(outW) / outH;
    Frame out(outW, outH);
    for (int y = 0; y < outH; ++y)
        for (int x = 0; x < outW; ++x) {
            double nx = (2 * (x + 0.5) / outW - 1) * tanHalf;
            double ny = (1 - 2 * (y + 0.5) / outH) * tanHalf / aspect;
            Vec3 d{fwd.x + right.x * nx + up.x * ny,
                   fwd.y + right.y * nx + up.y * ny,
                   fwd.z + right.z * nx + up.z * ny};
            out.set(x, y, sampleDir(equirect, d));
        }
    return out;
}

Frame cubemapFace(const Frame& equirect, CubeFace face, int size) {
    Viewport vp;
    vp.fovDeg = 90;
    switch (face) {
        case CubeFace::Front: vp.yawDeg = 0; break;
        case CubeFace::Back: vp.yawDeg = 180; break;
        case CubeFace::Left: vp.yawDeg = -90; break;
        case CubeFace::Right: vp.yawDeg = 90; break;
        case CubeFace::Top: vp.pitchDeg = 90; break;
        case CubeFace::Bottom: vp.pitchDeg = -90; break;
    }
    return renderViewport(equirect, size, size, vp);
}

Frame cubemapStrip(const Frame& equirect, int size) {
    if (!equirect.valid() || size <= 0) return {};
    Frame strip(6 * size, size);
    const CubeFace faces[6] = {CubeFace::Front, CubeFace::Back, CubeFace::Left,
                               CubeFace::Right, CubeFace::Top, CubeFace::Bottom};
    for (int i = 0; i < 6; ++i)
        strip.blit(cubemapFace(equirect, faces[i], size), {i * size, 0, size, size});
    return strip;
}

Frame fisheyeToEquirect(const Frame& fisheye, int outW, int outH, double fovDeg) {
    if (!fisheye.valid() || outW <= 0 || outH <= 0 || fovDeg <= 0 || fovDeg > 360)
        return {};
    Frame out(outW, outH, {0, 0, 0, 255});
    double cx = fisheye.width() / 2.0, cy = fisheye.height() / 2.0;
    double radius = std::min(cx, cy);
    for (int y = 0; y < outH; ++y)
        for (int x = 0; x < outW; ++x) {
            double yaw = (x + 0.5) / outW * 360 - 180;
            double pitch = 90 - (y + 0.5) / outH * 180;
            Vec3 d = dirFromYawPitch(yaw, pitch);
            double theta = std::acos(std::clamp(d.z, -1.0, 1.0)) / kDeg;
            if (theta > fovDeg / 2) continue;  // outside fisheye cone: black
            double r = theta / (fovDeg / 2) * radius;
            double phi = std::atan2(d.y, d.x);
            double sx = cx + r * std::cos(phi), sy = cy - r * std::sin(phi);
            out.set(x, y, fisheye.sampleUv(sx / fisheye.width(),
                                           sy / fisheye.height()));
        }
    return out;
}

Frame equirectToFisheye(const Frame& equirect, int size, double fovDeg) {
    if (!equirect.valid() || size <= 0 || fovDeg <= 0 || fovDeg > 360) return {};
    Frame out(size, size, {0, 0, 0, 255});
    double c = size / 2.0, radius = c;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            double dx = x + 0.5 - c, dy = c - (y + 0.5);
            double r = std::hypot(dx, dy);
            if (r > radius) continue;
            double theta = r / radius * (fovDeg / 2) * kDeg;
            double phi = std::atan2(dy, dx);
            Vec3 d{std::sin(theta) * std::cos(phi), std::sin(theta) * std::sin(phi),
                   std::cos(theta)};
            out.set(x, y, sampleDir(equirect, d));
        }
    return out;
}

Frame packStereo(const Frame& left, const Frame& right, StereoLayout layout) {
    if (!left.valid() || left.width() != right.width() ||
        left.height() != right.height())
        return {};
    int w = left.width(), h = left.height();
    switch (layout) {
        case StereoLayout::SideBySide: {
            Frame out(2 * w, h);
            out.blit(left, {0, 0, w, h});
            out.blit(right, {w, 0, w, h});
            return out;
        }
        case StereoLayout::TopBottom: {
            Frame out(w, 2 * h);
            out.blit(left, {0, 0, w, h});
            out.blit(right, {0, h, w, h});
            return out;
        }
        case StereoLayout::Anaglyph: {
            Frame out(w, h);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    Pixel l = *left.at(x, y), r = *right.at(x, y);
                    out.set(x, y, {l.r, r.g, r.b, 255});
                }
            return out;
        }
        case StereoLayout::LeftOnly: return left;
        case StereoLayout::RightOnly: return right;
    }
    return {};
}

std::pair<Frame, Frame> unpackStereo(const Frame& packed, StereoLayout layout) {
    if (!packed.valid()) return {};
    int w = packed.width(), h = packed.height();
    if (layout == StereoLayout::SideBySide && w % 2 == 0)
        return {packed.cropped({0, 0, w / 2, h}), packed.cropped({w / 2, 0, w / 2, h})};
    if (layout == StereoLayout::TopBottom && h % 2 == 0)
        return {packed.cropped({0, 0, w, h / 2}), packed.cropped({0, h / 2, w, h / 2})};
    return {};
}

std::pair<Frame, Frame> shiftStereo(const Frame& left, const Frame& right,
                                    double shiftPx) {
    if (!left.valid() || !right.valid()) return {};
    return {translateFrame(left, shiftPx / 2, 0),
            translateFrame(right, -shiftPx / 2, 0)};
}

std::pair<Frame, Frame> depthToStereo(const Frame& color, const Frame& depth,
                                      double maxDisparityPx) {
    if (!color.valid() || color.width() != depth.width() ||
        color.height() != depth.height())
        return {};
    Frame left(color.width(), color.height()), right(color.width(), color.height());
    for (int y = 0; y < color.height(); ++y)
        for (int x = 0; x < color.width(); ++x) {
            double disp = (depth.at(x, y)->luminance() - 0.5) * maxDisparityPx;
            auto sample = [&](double sx) {
                return color.sampleUv((sx + 0.5) / color.width(),
                                      (y + 0.5) / color.height());
            };
            left.set(x, y, sample(x - disp / 2));
            right.set(x, y, sample(x + disp / 2));
        }
    return {left, right};
}

DisparityEstimate estimateDisparity(const Frame& left, const Frame& right,
                                    int maxShiftPx) {
    DisparityEstimate best;
    if (!left.valid() || left.width() != right.width() ||
        left.height() != right.height())
        return best;
    maxShiftPx = std::clamp(maxShiftPx, 0, left.width() / 2);
    double bestSad = 1e18;
    for (int shift = -maxShiftPx; shift <= maxShiftPx; ++shift) {
        double sad = 0;
        long n = 0;
        for (int y = 0; y < left.height(); ++y)
            for (int x = 0; x < left.width(); ++x) {
                int rx = x + shift;
                if (rx < 0 || rx >= right.width()) continue;
                sad += std::abs(left.at(x, y)->luminance() -
                                right.at(rx, y)->luminance()) * 255;
                ++n;
            }
        double mean = n ? sad / n : 1e18;
        // Prefer smaller |shift| on near-ties (flat scenes).
        if (mean < bestSad - 1e-9 ||
            (mean <= bestSad + 1e-9 && std::abs(shift) < std::abs(best.shiftPx))) {
            bestSad = mean;
            best.shiftPx = shift;
        }
    }
    best.sadPerPixel = bestSad;
    best.confidence01 = std::clamp(1.0 - bestSad / 64.0, 0.0, 1.0);
    return best;
}

StereoSuggestion suggestStereoLayout(int eyeW, int eyeH, int targetW, int targetH,
                                     bool anaglyphGlasses) {
    StereoSuggestion s;
    if (eyeW <= 0 || eyeH <= 0 || targetW <= 0 || targetH <= 0) {
        s.reason = "invalid dimensions: no suggestion";
        return s;
    }
    if (anaglyphGlasses) {
        s.layout = StereoLayout::Anaglyph;
        s.confidence01 = 0.95;
        s.reason = "red/cyan glasses requested (suggest-only, not applied)";
    } else if (2 * eyeW <= targetW && eyeH <= targetH) {
        s.layout = StereoLayout::SideBySide;
        s.confidence01 = 0.9;
        s.reason = "full-resolution side-by-side fits target (suggest-only)";
    } else if (eyeW <= targetW && 2 * eyeH <= targetH) {
        s.layout = StereoLayout::TopBottom;
        s.confidence01 = 0.85;
        s.reason = "full-resolution top-bottom fits target (suggest-only)";
    } else {
        // Half-resolution packing: pick the axis with more headroom.
        double sbsScale = std::min(double(targetW) / (2.0 * eyeW),
                                   double(targetH) / eyeH);
        double tabScale = std::min(double(targetW) / eyeW,
                                   double(targetH) / (2.0 * eyeH));
        s.layout = sbsScale >= tabScale ? StereoLayout::SideBySide
                                        : StereoLayout::TopBottom;
        s.confidence01 = 0.6;
        s.reason = "target too small for full-res pair; least-downscale packing "
                   "(suggest-only, not applied)";
    }
    return s;
}

} // namespace lumen::media8
