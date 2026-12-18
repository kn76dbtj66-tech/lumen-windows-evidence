#include "lumen/color12/keying.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::color12 {
namespace {
double sane(double v, double fb = 0.0) { return std::isfinite(v) ? v : fb; }
std::array<double, 3> chromaticity(const Srgb& c) {
    const LinearRgb l = c.clamped().toLinear();
    const double sum = l.r + l.g + l.b;
    if (sum < 1e-6) return {1.0 / 3, 1.0 / 3, 1.0 / 3};
    return {l.r / sum, l.g / sum, l.b / sum};
}
double smoothstep(double lo, double hi, double x) {
    if (hi <= lo) return x < lo ? 0.0 : 1.0;
    const double t = color::clamp01((x - lo) / (hi - lo));
    return t * t * (3 - 2 * t);
}
} // namespace

double keyChromaDistance(const Srgb& pixel, const Srgb& key) {
    const LinearRgb l = pixel.clamped().toLinear();
    if (l.r + l.g + l.b < 1e-6) return 1.0; // black: no chroma, opaque
    const auto p = chromaticity(pixel);
    const auto k = chromaticity(key);
    double s = 0;
    for (int i = 0; i < 3; ++i) s += (p[i] - k[i]) * (p[i] - k[i]);
    return std::sqrt(s);
}
double matteAlpha(const Srgb& pixel, const KeySettings& s) {
    return smoothstep(std::max(0.0, sane(s.innerThreshold)),
                      std::max(0.0, sane(s.outerThreshold)),
                      keyChromaDistance(pixel, s.key));
}
Srgb despill(const Srgb& pixel, const Srgb& key, double strength) {
    std::array<double, 3> p{pixel.r, pixel.g, pixel.b};
    const std::array<double, 3> k{key.r, key.g, key.b};
    const int dom = static_cast<int>(std::max_element(k.begin(), k.end()) - k.begin());
    const double second = std::max(k[(dom + 1) % 3], k[(dom + 2) % 3]);
    if (k[dom] <= second * 1.2 || k[dom] <= 0) return pixel.clamped();
    const double excess = p[dom] - std::max(p[(dom + 1) % 3], p[(dom + 2) % 3]);
    if (excess > 0)
        p[dom] -= excess * color::clamp01(sane(strength, 0.85));
    return Srgb{p[0], p[1], p[2]}.clamped();
}
Srgb compositeOver(const Srgb& fg, const Srgb& bg, const KeySettings& s) {
    const double a = matteAlpha(fg, s);
    const Srgb clean = despill(fg, s.key, s.spillStrength);
    const LinearRgb f = clean.toLinear(), b = bg.clamped().toLinear();
    return Srgb::fromLinear({f.r * a + b.r * (1 - a),
                             f.g * a + b.g * (1 - a),
                             f.b * a + b.b * (1 - a)});
}

KeyEstimate estimateKeyColor(const std::vector<Srgb>& samples) {
    KeyEstimate out;
    if (samples.empty()) return out;
    std::array<std::vector<double>, 3> ch;
    for (const Srgb& s : samples) {
        const Srgb c = s.clamped();
        ch[0].push_back(c.r); ch[1].push_back(c.g); ch[2].push_back(c.b);
    }
    std::array<double, 3> med{};
    for (int i = 0; i < 3; ++i) {
        auto& v = ch[i];
        std::nth_element(v.begin(), v.begin() + static_cast<long>(v.size() / 2), v.end());
        med[i] = v[v.size() / 2];
    }
    out.key = {med[0], med[1], med[2]};
    double sum = 0;
    std::size_t within = 0;
    for (const Srgb& s : samples) {
        const double de = color::deltaE2000Srgb(s.clamped(), out.key);
        sum += de;
        out.maxDeltaE = std::max(out.maxDeltaE, de);
        if (de <= 6) ++within;
    }
    out.meanDeltaE = sum / static_cast<double>(samples.size());
    out.coverage = static_cast<double>(within) / static_cast<double>(samples.size());
    out.valid = true;
    return out;
}

KeyRecommendation recommendKeySettings(const std::vector<Srgb>& backdrop,
                                       const std::vector<Srgb>& foreground,
                                       double spillStrength) {
    KeyRecommendation out;
    out.settings.spillStrength = color::clamp01(sane(spillStrength, 0.85));
    const KeyEstimate est = estimateKeyColor(backdrop);
    if (est.valid) out.settings.key = est.key;
    for (const Srgb& s : backdrop)
        out.backdropMaxDistance =
            std::max(out.backdropMaxDistance, keyChromaDistance(s, out.settings.key));
    out.foregroundMinDistance = 1.0;
    for (const Srgb& s : foreground)
        out.foregroundMinDistance =
            std::min(out.foregroundMinDistance, keyChromaDistance(s, out.settings.key));
    const double inner = out.backdropMaxDistance * 1.2 + 0.01;
    out.settings.innerThreshold = inner;
    out.separable = foreground.empty() ||
                    out.foregroundMinDistance > out.backdropMaxDistance + 0.08;
    out.settings.outerThreshold =
        out.foregroundMinDistance > inner
            ? inner + std::max(0.05, (out.foregroundMinDistance - inner) * 0.5)
            : inner + 0.05;
    return out;
}

std::vector<double> matteForFrame(const std::vector<Srgb>& frame, int width,
                                  int height, const KeySettings& settings,
                                  int featherRadius) {
    if (width <= 0 || height <= 0 ||
        frame.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height))
        return {};
    std::vector<double> matte(frame.size());
    for (std::size_t i = 0; i < frame.size(); ++i)
        matte[i] = matteAlpha(frame[i], settings);
    const int r = std::max(0, std::min(featherRadius, 16));
    if (r == 0) return matte;
    std::vector<double> blurred(matte.size());
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            double sum = 0;
            int n = 0;
            for (int dy = -r; dy <= r; ++dy)
                for (int dx = -r; dx <= r; ++dx) {
                    const int xx = std::clamp(x + dx, 0, width - 1);
                    const int yy = std::clamp(y + dy, 0, height - 1);
                    sum += matte[static_cast<std::size_t>(yy * width + xx)];
                    ++n;
                }
            blurred[static_cast<std::size_t>(y * width + x)] = sum / n;
        }
    return blurred;
}
MatteStats matteStats(const std::vector<double>& matte) {
    MatteStats out;
    if (matte.empty()) return out;
    double sum = 0;
    std::size_t keyed = 0, opaque = 0;
    for (double a : matte) {
        a = color::clamp01(sane(a));
        sum += a;
        if (a < 0.05) ++keyed;
        else if (a > 0.95) ++opaque;
    }
    const double n = static_cast<double>(matte.size());
    out.meanAlpha = sum / n;
    out.keyedFraction = static_cast<double>(keyed) / n;
    out.opaqueFraction = static_cast<double>(opaque) / n;
    out.partialFraction = 1.0 - out.keyedFraction - out.opaqueFraction;
    return out;
}

std::string explainKeying(const KeyRecommendation& rec) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(3)
       << "Key " << rec.settings.key.toHex() << ", thresholds "
       << rec.settings.innerThreshold << ".." << rec.settings.outerThreshold
       << " (backdrop spread " << rec.backdropMaxDistance
       << ", nearest foreground " << rec.foregroundMinDistance << "): "
       << (rec.separable ? "separable, clean matte expected."
                         : "NOT separable — foreground contains the key "
                           "colour; change wardrobe/backdrop, not thresholds.");
    return os.str();
}
} // namespace lumen::color12
