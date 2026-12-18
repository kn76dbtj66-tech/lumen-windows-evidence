// LUMEN media15 — advanced keying & matting. See keying.hpp.
#include "lumen/media15/keying.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::media15 {
namespace {
std::uint8_t clampByte(double v) {
    return std::uint8_t(std::lround(std::clamp(v, 0.0, 255.0)));
}
double smoothstep(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3 - 2 * t);
}
// BT.601 chroma, roughly -0.5..0.5.
void chroma(ledvideo::Pixel p, double& cb, double& cr) {
    double r = p.r / 255.0, g = p.g / 255.0, b = p.b / 255.0;
    double y = 0.299 * r + 0.587 * g + 0.114 * b;
    cb = (b - y) * 0.564;
    cr = (r - y) * 0.713;
}
int dominantChannel(ledvideo::Pixel p) {
    if (p.r >= p.g && p.r >= p.b) return 0;
    if (p.g >= p.b) return 1;
    return 2;
}
double channelOf(ledvideo::Pixel p, int c) {
    return c == 0 ? p.r : c == 1 ? p.g : p.b;
}
ledvideo::Pixel despillPixel(ledvideo::Pixel p, ledvideo::Pixel key,
                             SpillMode mode, double strength) {
    if (mode == SpillMode::None || strength <= 0) return p;
    int dom = dominantChannel(key);
    if (dominantChannel(p) != dom) return p;
    double others[2];
    int oi = 0;
    for (int c = 0; c < 3; ++c)
        if (c != dom) others[oi++] = channelOf(p, c);
    double limit = mode == SpillMode::ChannelClamp
                       ? std::max(others[0], others[1])
                       : (others[0] + others[1]) / 2;
    double cur = channelOf(p, dom);
    if (cur <= limit) return p;
    double corrected = cur + (limit - cur) * std::clamp(strength, 0.0, 1.0);
    if (mode == SpillMode::Desaturate) {
        // Pull the whole pixel toward its luma by the spill amount.
        double luma = p.luminance() * 255;
        double t = std::clamp(strength, 0.0, 1.0) *
                   std::clamp((cur - limit) / 255.0, 0.0, 1.0) * 2;
        t = std::clamp(t, 0.0, 1.0);
        return {clampByte(p.r + (luma - p.r) * t),
                clampByte(p.g + (luma - p.g) * t),
                clampByte(p.b + (luma - p.b) * t), p.a};
    }
    ledvideo::Pixel out = p;
    if (dom == 0) out.r = clampByte(corrected);
    else if (dom == 1) out.g = clampByte(corrected);
    else out.b = clampByte(corrected);
    return out;
}
}  // namespace

std::string toString(KeyMode m) {
    switch (m) {
        case KeyMode::Chroma: return "chroma";
        case KeyMode::Luma: return "luma";
        case KeyMode::Difference: return "difference";
    }
    return "chroma";
}
std::string toString(SpillMode m) {
    switch (m) {
        case SpillMode::None: return "none";
        case SpillMode::Desaturate: return "desaturate";
        case SpillMode::ChannelClamp: return "channel-clamp";
        case SpillMode::Average: return "average";
    }
    return "none";
}
std::optional<KeyMode> keyModeFromString(const std::string& s) {
    for (auto m : {KeyMode::Chroma, KeyMode::Luma, KeyMode::Difference})
        if (toString(m) == s) return m;
    return std::nullopt;
}
std::optional<SpillMode> spillModeFromString(const std::string& s) {
    for (auto m : {SpillMode::None, SpillMode::Desaturate,
                   SpillMode::ChannelClamp, SpillMode::Average})
        if (toString(m) == s) return m;
    return std::nullopt;
}

std::vector<std::string> KeySettings::validate() const {
    std::vector<std::string> errs;
    if (!std::isfinite(inner) || inner < 0) errs.push_back("inner must be >= 0");
    if (!std::isfinite(outer) || outer <= inner)
        errs.push_back("outer must exceed inner");
    if (spillStrength < 0 || spillStrength > 1)
        errs.push_back("spillStrength outside 0..1");
    if (alphaGamma < 0.1 || alphaGamma > 4)
        errs.push_back("alphaGamma outside 0.1..4");
    if (chokePx < -16 || chokePx > 16) errs.push_back("chokePx outside -16..16");
    if (featherPx < 0 || featherPx > 32) errs.push_back("featherPx outside 0..32");
    return errs;
}
KeySettings KeySettings::clamped() const {
    KeySettings s = *this;
    s.inner = std::clamp(std::isfinite(inner) ? inner : 0.08, 0.0, 2.0);
    s.outer = std::clamp(std::isfinite(outer) ? outer : 0.35, s.inner + 1e-4, 3.0);
    s.spillStrength = std::clamp(std::isfinite(spillStrength) ? spillStrength : 0.8,
                                 0.0, 1.0);
    s.alphaGamma = std::clamp(std::isfinite(alphaGamma) ? alphaGamma : 1.0, 0.1, 4.0);
    s.chokePx = std::clamp(chokePx, -16, 16);
    s.featherPx = std::clamp(std::isfinite(featherPx) ? featherPx : 0.0, 0.0, 32.0);
    return s;
}

std::optional<ledvideo::Pixel> estimateScreenColor(const ledvideo::Frame& f,
                                                   int borderPx) {
    if (!f.valid()) return std::nullopt;
    borderPx = std::clamp(borderPx, 1, std::min(f.width(), f.height()) / 2 + 1);
    std::vector<int> rs, gs, bs;
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.width(); ++x) {
            if (x >= borderPx && x < f.width() - borderPx &&
                y >= borderPx && y < f.height() - borderPx)
                continue;
            auto p = f.pixels()[std::size_t(y) * f.width() + x];
            rs.push_back(p.r); gs.push_back(p.g); bs.push_back(p.b);
        }
    if (rs.empty()) return std::nullopt;
    auto median = [](std::vector<int>& v) {
        std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
        return std::uint8_t(v[v.size() / 2]);
    };
    return ledvideo::Pixel{median(rs), median(gs), median(bs), 255};
}

double keyDistance(ledvideo::Pixel px, const KeySettings& s,
                   std::optional<ledvideo::Pixel> cleanPlatePx) {
    switch (s.mode) {
        case KeyMode::Luma:
            return std::abs(px.luminance() - s.keyColor.luminance());
        case KeyMode::Difference:
            if (cleanPlatePx) {
                double dr = (px.r - cleanPlatePx->r) / 255.0;
                double dg = (px.g - cleanPlatePx->g) / 255.0;
                double db = (px.b - cleanPlatePx->b) / 255.0;
                return std::sqrt(dr * dr + dg * dg + db * db) / std::sqrt(3.0);
            }
            [[fallthrough]];
        case KeyMode::Chroma: {
            double cb1, cr1, cb2, cr2;
            chroma(px, cb1, cr1);
            chroma(s.keyColor, cb2, cr2);
            double dChroma = std::hypot(cb1 - cb2, cr1 - cr2);
            double dLuma = std::abs(px.luminance() - s.keyColor.luminance());
            // Chroma dominates; luma term keeps dark/bright screen
            // shading from keying the subject and vice versa.
            return dChroma * 1.6 + dLuma * 0.35;
        }
    }
    return 0;
}

std::vector<double> refineAlpha(std::vector<double> alpha, int w, int h,
                                int chokePx, double featherPx, double gamma) {
    if (w <= 0 || h <= 0 || alpha.size() != std::size_t(w) * std::size_t(h))
        return {};
    chokePx = std::clamp(chokePx, -16, 16);
    // Choke = erosion (min filter), spread = dilation (max filter),
    // separable square structuring element, one pass per pixel step is
    // equivalent to a single (2r+1) window for min/max.
    if (chokePx != 0) {
        int r = std::abs(chokePx);
        bool erode = chokePx > 0;
        std::vector<double> tmp(alpha.size()), out(alpha.size());
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                double v = erode ? 1.0 : 0.0;
                for (int dx = -r; dx <= r; ++dx) {
                    int sx = std::clamp(x + dx, 0, w - 1);
                    double a = alpha[std::size_t(y) * w + sx];
                    v = erode ? std::min(v, a) : std::max(v, a);
                }
                tmp[std::size_t(y) * w + x] = v;
            }
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                double v = erode ? 1.0 : 0.0;
                for (int dy = -r; dy <= r; ++dy) {
                    int sy = std::clamp(y + dy, 0, h - 1);
                    double a = tmp[std::size_t(sy) * w + x];
                    v = erode ? std::min(v, a) : std::max(v, a);
                }
                out[std::size_t(y) * w + x] = v;
            }
        alpha = out;
    }
    int fr = int(std::lround(std::clamp(std::isfinite(featherPx) ? featherPx : 0.0,
                                        0.0, 32.0)));
    if (fr > 0) {
        // Two box passes ~ Gaussian feather, separable, clamp edges.
        for (int pass = 0; pass < 2; ++pass) {
            std::vector<double> tmp(alpha.size()), out(alpha.size());
            for (int y = 0; y < h; ++y) {
                double acc = 0;
                for (int x = -fr; x <= fr; ++x)
                    acc += alpha[std::size_t(y) * w + std::clamp(x, 0, w - 1)];
                for (int x = 0; x < w; ++x) {
                    tmp[std::size_t(y) * w + x] = acc / (2 * fr + 1);
                    acc -= alpha[std::size_t(y) * w + std::clamp(x - fr, 0, w - 1)];
                    acc += alpha[std::size_t(y) * w + std::clamp(x + fr + 1, 0, w - 1)];
                }
            }
            for (int x = 0; x < w; ++x) {
                double acc = 0;
                for (int y = -fr; y <= fr; ++y)
                    acc += tmp[std::size_t(std::clamp(y, 0, h - 1)) * w + x];
                for (int y = 0; y < h; ++y) {
                    out[std::size_t(y) * w + x] = acc / (2 * fr + 1);
                    acc -= tmp[std::size_t(std::clamp(y - fr, 0, h - 1)) * w + x];
                    acc += tmp[std::size_t(std::clamp(y + fr + 1, 0, h - 1)) * w + x];
                }
            }
            alpha = out;
        }
    }
    gamma = std::clamp(std::isfinite(gamma) ? gamma : 1.0, 0.1, 4.0);
    for (auto& a : alpha)
        a = std::pow(std::clamp(a, 0.0, 1.0), gamma);
    return alpha;
}

std::vector<double> keyAlpha(const ledvideo::Frame& f, const KeySettings& raw,
                             const ledvideo::Frame* cleanPlate) {
    if (!f.valid()) return {};
    KeySettings s = raw.clamped();
    bool usePlate = cleanPlate && cleanPlate->valid() &&
                    cleanPlate->width() == f.width() &&
                    cleanPlate->height() == f.height();
    std::vector<double> alpha(f.pixelCount());
    for (std::size_t i = 0; i < f.pixelCount(); ++i) {
        std::optional<ledvideo::Pixel> plate;
        if (usePlate) plate = cleanPlate->pixels()[i];
        double d = keyDistance(f.pixels()[i], s, plate);
        double t = smoothstep((d - s.inner) / (s.outer - s.inner));
        alpha[i] = s.invert ? 1 - t : t;
    }
    return refineAlpha(alpha, f.width(), f.height(), s.chokePx, s.featherPx,
                       s.alphaGamma);
}

ledvideo::Frame suppressSpill(const ledvideo::Frame& f, ledvideo::Pixel keyColor,
                              SpillMode mode, double strength) {
    if (!f.valid()) return {};
    ledvideo::Frame out = f;
    for (auto& p : out.pixels()) p = despillPixel(p, keyColor, mode, strength);
    return out;
}

ledvideo::Frame applyKey(const ledvideo::Frame& f, const KeySettings& raw,
                         const ledvideo::Frame* cleanPlate) {
    if (!f.valid()) return {};
    KeySettings s = raw.clamped();
    auto alpha = keyAlpha(f, s, cleanPlate);
    ledvideo::Frame out = f;
    for (std::size_t i = 0; i < out.pixelCount(); ++i) {
        auto p = despillPixel(out.pixels()[i], s.keyColor, s.spill,
                              s.spillStrength);
        p.a = clampByte(alpha[i] * f.pixels()[i].a);
        out.pixels()[i] = p;
    }
    return out;
}

ledvideo::Frame compositeOver(const ledvideo::Frame& fg,
                              const ledvideo::Frame& bg, double opacity) {
    if (!fg.valid() || !bg.valid() || fg.width() != bg.width() ||
        fg.height() != bg.height())
        return {};
    opacity = std::clamp(std::isfinite(opacity) ? opacity : 1.0, 0.0, 1.0);
    ledvideo::Frame out = bg;
    for (std::size_t i = 0; i < out.pixelCount(); ++i) {
        auto fpx = fg.pixels()[i], bpx = bg.pixels()[i];
        double a = (fpx.a / 255.0) * opacity;
        double ba = bpx.a / 255.0;
        double outA = a + ba * (1 - a);
        auto mix = [&](double s, double d) {
            return clampByte(outA > 0 ? (s * a + d * ba * (1 - a)) / outA : 0);
        };
        out.pixels()[i] = {mix(fpx.r, bpx.r), mix(fpx.g, bpx.g),
                           mix(fpx.b, bpx.b), clampByte(outA * 255)};
    }
    return out;
}

std::vector<double> applyGarbageMatte(std::vector<double> alpha, int w, int h,
                                      const std::vector<Vec2>& polygon,
                                      double featherPx) {
    if (w <= 0 || h <= 0 || alpha.size() != std::size_t(w) * std::size_t(h) ||
        polygon.size() < 3)
        return {};
    featherPx = std::clamp(std::isfinite(featherPx) ? featherPx : 0.0, 0.0, 64.0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            Vec2 pt{x + 0.5, y + 0.5};
            double mask;
            if (featherPx <= 0) {
                mask = pointInPolygon(pt, polygon) ? 1.0 : 0.0;
            } else {
                double dist = 1e18;
                for (std::size_t i = 0; i < polygon.size(); ++i)
                    dist = std::min(dist, pointSegmentDistance(
                                              pt, polygon[i],
                                              polygon[(i + 1) % polygon.size()]));
                double signedDist = pointInPolygon(pt, polygon) ? dist : -dist;
                mask = smoothstep(0.5 + signedDist / (2 * featherPx));
            }
            alpha[std::size_t(y) * w + x] *= mask;
        }
    return alpha;
}

KeyStats analyzeKey(const std::vector<double>& alpha) {
    KeyStats st;
    if (alpha.empty()) return st;
    std::size_t cov = 0, keyed = 0, partial = 0;
    double sum = 0;
    for (double a : alpha) {
        a = std::clamp(a, 0.0, 1.0);
        sum += a;
        if (a > 0.5) ++cov;
        if (a < 0.05) ++keyed;
        if (a >= 0.05 && a <= 0.95) ++partial;
    }
    double n = double(alpha.size());
    st.coverage = cov / n;
    st.keyedFraction = keyed / n;
    st.partialFraction = partial / n;
    st.meanAlpha = sum / n;
    return st;
}

// ---- plan -----------------------------------------------------------------------------------------
KeyPlan suggestKeyPlan(const ledvideo::Frame& f) {
    KeyPlan plan;
    if (!f.valid()) {
        plan.warnings.push_back("invalid frame");
        return plan;
    }
    auto screen = estimateScreenColor(f, 4);
    if (screen) plan.estimatedScreen = *screen;
    plan.settings.keyColor = plan.estimatedScreen;
    // Border distance distribution -> inner/outer, uniformity proxy.
    KeySettings probe = plan.settings;
    std::vector<double> borderDist;
    int border = std::clamp(4, 1, std::min(f.width(), f.height()) / 2 + 1);
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.width(); ++x) {
            if (x >= border && x < f.width() - border &&
                y >= border && y < f.height() - border)
                continue;
            borderDist.push_back(keyDistance(
                f.pixels()[std::size_t(y) * f.width() + x], probe));
        }
    std::sort(borderDist.begin(), borderDist.end());
    auto pct = [&](double q) {
        if (borderDist.empty()) return 0.0;
        std::size_t i = std::min(borderDist.size() - 1,
                                 std::size_t(q * borderDist.size()));
        return borderDist[i];
    };
    double p50 = pct(0.5), p95 = pct(0.95);
    plan.screenUniformity = std::clamp(1 - p95 * 2, 0.0, 1.0);
    plan.settings.inner = std::clamp(p95 + 0.02, 0.03, 0.4);
    plan.settings.outer = std::clamp(plan.settings.inner + 0.18 +
                                         std::max(0.0, p95 - p50),
                                     plan.settings.inner + 0.05, 0.9);
    plan.settings.spill = SpillMode::ChannelClamp;
    plan.settings.spillStrength = 0.8;
    plan.predicted = analyzeKey(keyAlpha(f, plan.settings));
    plan.rationale = "screen estimated from border median; inner/outer from "
                     "border distance percentiles";
    if (plan.screenUniformity < 0.6)
        plan.warnings.push_back("screen looks uneven: check lighting / wrinkles");
    if (plan.predicted.coverage > 0.9)
        plan.warnings.push_back("almost nothing keys out: subject may fill frame or screen estimate is wrong");
    if (plan.predicted.coverage < 0.02)
        plan.warnings.push_back("almost everything keys out: subject may match screen colour");
    if (plan.predicted.partialFraction > 0.25)
        plan.warnings.push_back("large partial-alpha fringe: tighten outer or add choke");
    return plan;
}
std::string serializeKeyPlan(const KeyPlan& p) {
    const auto& s = p.settings;
    char buf[640];
    std::snprintf(buf, sizeof buf,
                  "media15-key mode=%s key=%u,%u,%u inner=%.6g outer=%.6g "
                  "spill=%s spillstr=%.6g gamma=%.6g choke=%d feather=%.6g "
                  "invert=%d screen=%u,%u,%u uniformity=%.6g coverage=%.6g",
                  toString(s.mode).c_str(), s.keyColor.r, s.keyColor.g,
                  s.keyColor.b, s.inner, s.outer, toString(s.spill).c_str(),
                  s.spillStrength, s.alphaGamma, s.chokePx, s.featherPx,
                  s.invert ? 1 : 0, p.estimatedScreen.r, p.estimatedScreen.g,
                  p.estimatedScreen.b, p.screenUniformity,
                  p.predicted.coverage);
    return buf;
}
std::optional<KeyPlan> parseKeyPlan(const std::string& str) {
    if (str.rfind("media15-key ", 0) != 0) return std::nullopt;
    KeyPlan p;
    auto field = [&](const char* key) -> std::optional<std::string> {
        std::string k = std::string(" ") + key + "=";
        auto pos = str.find(k);
        if (pos == std::string::npos) return std::nullopt;
        pos += k.size();
        auto end = str.find(' ', pos);
        return str.substr(pos, end == std::string::npos ? end : end - pos);
    };
    auto parseColor = [](const std::string& v) -> std::optional<ledvideo::Pixel> {
        unsigned r, g, b;
        if (std::sscanf(v.c_str(), "%u,%u,%u", &r, &g, &b) != 3 ||
            r > 255 || g > 255 || b > 255)
            return std::nullopt;
        return ledvideo::Pixel{std::uint8_t(r), std::uint8_t(g),
                               std::uint8_t(b), 255};
    };
    try {
        auto mode = field("mode"), spill = field("spill");
        if (!mode || !spill) return std::nullopt;
        auto m = keyModeFromString(*mode);
        auto sp = spillModeFromString(*spill);
        if (!m || !sp) return std::nullopt;
        p.settings.mode = *m;
        p.settings.spill = *sp;
        if (auto v = field("key")) {
            auto c = parseColor(*v);
            if (!c) return std::nullopt;
            p.settings.keyColor = *c;
        }
        if (auto v = field("screen")) {
            auto c = parseColor(*v);
            if (!c) return std::nullopt;
            p.estimatedScreen = *c;
        }
        if (auto v = field("inner")) p.settings.inner = std::stod(*v);
        if (auto v = field("outer")) p.settings.outer = std::stod(*v);
        if (auto v = field("spillstr")) p.settings.spillStrength = std::stod(*v);
        if (auto v = field("gamma")) p.settings.alphaGamma = std::stod(*v);
        if (auto v = field("choke")) p.settings.chokePx = std::stoi(*v);
        if (auto v = field("feather")) p.settings.featherPx = std::stod(*v);
        if (auto v = field("invert")) p.settings.invert = std::stoi(*v) != 0;
        if (auto v = field("uniformity")) p.screenUniformity = std::stod(*v);
        if (auto v = field("coverage")) p.predicted.coverage = std::stod(*v);
    } catch (...) {
        return std::nullopt;
    }
    if (!p.settings.validate().empty()) return std::nullopt;
    return p;
}

}  // namespace lumen::media15
