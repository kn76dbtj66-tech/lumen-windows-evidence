// LUMEN media17 — visual saliency modelling (virtual frames only).
#include "lumen/media17/saliency.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>
#include <sstream>

namespace lumen::media17 {
namespace {

constexpr double kPi = 3.14159265358979323846;

double luminance(const ledvideo::Pixel& p) { return p.luminance(); }

SaliencyMap blankLike(int w, int h) {
    SaliencyMap m;
    m.width = w;
    m.height = h;
    m.values.assign(std::size_t(w) * std::size_t(h), 0.0);
    return m;
}

// Separable box blur with edge clamping, radius in px.
std::vector<double> boxBlur(const std::vector<double>& in, int w, int h,
                            int radius) {
    if (radius < 1) return in;
    std::vector<double> tmp(in.size()), out(in.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double sum = 0;
            for (int dx = -radius; dx <= radius; ++dx)
                sum += in[std::size_t(y * w + std::clamp(x + dx, 0, w - 1))];
            tmp[std::size_t(y * w + x)] = sum / (2 * radius + 1);
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double sum = 0;
            for (int dy = -radius; dy <= radius; ++dy)
                sum += tmp[std::size_t(std::clamp(y + dy, 0, h - 1) * w + x)];
            out[std::size_t(y * w + x)] = sum / (2 * radius + 1);
        }
    return out;
}

void fft1d(std::vector<std::complex<double>>& a, bool inverse) {
    const int n = int(a.size());
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[std::size_t(i)], a[std::size_t(j)]);
    }
    for (int len = 2; len <= n; len <<= 1) {
        double ang = 2 * kPi / len * (inverse ? 1 : -1);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (int i = 0; i < n; i += len) {
            std::complex<double> w(1, 0);
            for (int j = 0; j < len / 2; ++j) {
                auto u = a[std::size_t(i + j)];
                auto v = a[std::size_t(i + j + len / 2)] * w;
                a[std::size_t(i + j)] = u + v;
                a[std::size_t(i + j + len / 2)] = u - v;
                w *= wlen;
            }
        }
    }
    if (inverse)
        for (auto& v : a) v /= n;
}

void fft2d(std::vector<std::complex<double>>& a, int n, bool inverse) {
    std::vector<std::complex<double>> line; line.resize(std::size_t(n));
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) line[std::size_t(x)] = a[std::size_t(y * n + x)];
        fft1d(line, inverse);
        for (int x = 0; x < n; ++x) a[std::size_t(y * n + x)] = line[std::size_t(x)];
    }
    for (int x = 0; x < n; ++x) {
        for (int y = 0; y < n; ++y) line[std::size_t(y)] = a[std::size_t(y * n + x)];
        fft1d(line, inverse);
        for (int y = 0; y < n; ++y) a[std::size_t(y * n + x)] = line[std::size_t(y)];
    }
}

double bilinear(const std::vector<double>& v, int w, int h, double fx,
                double fy) {
    fx = std::clamp(fx, 0.0, w - 1.0);
    fy = std::clamp(fy, 0.0, h - 1.0);
    int x0 = int(fx), y0 = int(fy);
    int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    double tx = fx - x0, ty = fy - y0;
    double top = v[std::size_t(y0 * w + x0)] * (1 - tx) +
                 v[std::size_t(y0 * w + x1)] * tx;
    double bot = v[std::size_t(y1 * w + x0)] * (1 - tx) +
                 v[std::size_t(y1 * w + x1)] * tx;
    return top * (1 - ty) + bot * ty;
}

std::vector<std::pair<int, int>> validFixations(
    const SaliencyMap& map, const std::vector<std::pair<int, int>>& fix) {
    std::vector<std::pair<int, int>> out;
    for (auto& f : fix)
        if (f.first >= 0 && f.first < map.width && f.second >= 0 &&
            f.second < map.height)
            out.push_back(f);
    return out;
}

std::vector<double> massDistribution(const SaliencyMap& m) {
    std::vector<double> p = m.values;
    double sum = std::accumulate(p.begin(), p.end(), 0.0);
    if (sum <= 0) {
        std::fill(p.begin(), p.end(), p.empty() ? 0.0 : 1.0 / double(p.size()));
        return p;
    }
    for (auto& v : p) v /= sum;
    return p;
}

}  // namespace

// ---- map basics ------------------------------------------------------------------
bool SaliencyMap::valid() const {
    return width > 0 && height > 0 &&
           values.size() == std::size_t(width) * std::size_t(height);
}
double SaliencyMap::at(int x, int y) const {
    if (!valid() || x < 0 || y < 0 || x >= width || y >= height) return 0;
    return values[std::size_t(y * width + x)];
}
double SaliencyMap::mean() const {
    if (!valid()) return 0;
    return std::accumulate(values.begin(), values.end(), 0.0) /
           double(values.size());
}
double SaliencyMap::entropyBits() const {
    if (!valid()) return 0;
    auto p = massDistribution(*this);
    double h = 0;
    for (double v : p)
        if (v > 0) h -= v * std::log2(v);
    return h;
}
double SaliencyMap::coverageAbove(double threshold) const {
    if (!valid()) return 0;
    std::size_t n = 0;
    for (double v : values)
        if (v > threshold) ++n;
    return double(n) / double(values.size());
}
std::pair<double, double> SaliencyMap::centroid() const {
    if (!valid()) return {-1, -1};
    double sum = 0, sx = 0, sy = 0;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            double v = values[std::size_t(y * width + x)];
            sum += v;
            sx += v * x;
            sy += v * y;
        }
    if (sum <= 0) return {-1, -1};
    return {sx / sum, sy / sum};
}
std::pair<int, int> SaliencyMap::peak() const {
    if (!valid()) return {-1, -1};
    auto it = std::max_element(values.begin(), values.end());
    std::size_t idx = std::size_t(it - values.begin());
    return {int(idx % std::size_t(width)), int(idx / std::size_t(width))};
}

SaliencyMap normaliseSaliency(SaliencyMap map) {
    if (!map.valid()) return map;
    auto [lo, hi] = std::minmax_element(map.values.begin(), map.values.end());
    double range = *hi - *lo;
    if (range <= 1e-12) {
        std::fill(map.values.begin(), map.values.end(), 0.5);
        return map;
    }
    for (auto& v : map.values) v = (v - *lo) / range;
    return map;
}

// ---- spectral residual -------------------------------------------------------------
SaliencyMap spectralResidualSaliency(const ledvideo::Frame& frame) {
    if (!frame.valid()) return {};
    const int n = (frame.width() >= 64 && frame.height() >= 64) ? 64 : 32;
    std::vector<std::complex<double>> spec(std::size_t(n) * std::size_t(n));
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            int sx = std::min(frame.width() - 1, x * frame.width() / n);
            int sy = std::min(frame.height() - 1, y * frame.height() / n);
            spec[std::size_t(y * n + x)] =
                luminance(*frame.at(sx, sy));
        }
    fft2d(spec, n, false);
    std::vector<double> logAmp(spec.size());
    for (std::size_t i = 0; i < spec.size(); ++i)
        logAmp[i] = std::log(std::abs(spec[i]) + 1e-9);
    auto smooth = boxBlur(logAmp, n, n, 1);
    for (std::size_t i = 0; i < spec.size(); ++i) {
        double amp = std::abs(spec[i]);
        double phase = std::arg(spec[i]);
        double residual = std::exp(logAmp[i] - smooth[i]);
        (void)amp;
        spec[i] = std::polar(residual, phase);
    }
    fft2d(spec, n, true);
    std::vector<double> small(spec.size());
    for (std::size_t i = 0; i < spec.size(); ++i)
        small[i] = std::norm(spec[i]);
    small = boxBlur(small, n, n, 2);
    SaliencyMap map = blankLike(frame.width(), frame.height());
    for (int y = 0; y < map.height; ++y)
        for (int x = 0; x < map.width; ++x) {
            double fx = (x + 0.5) * n / map.width - 0.5;
            double fy = (y + 0.5) * n / map.height - 0.5;
            map.values[std::size_t(y * map.width + x)] =
                bilinear(small, n, n, fx, fy);
        }
    return normaliseSaliency(map);
}

// ---- centre-surround -----------------------------------------------------------------
SaliencyMap centreSurroundSaliency(const ledvideo::Frame& frame) {
    if (!frame.valid()) return {};
    const int w = frame.width(), h = frame.height();
    // channels: luminance, R-G, B-Y (Y = (R+G)/2)
    std::vector<std::vector<double>> channels(3, std::vector<double>(
                                                     std::size_t(w * h)));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            auto p = *frame.at(x, y);
            std::size_t i = std::size_t(y * w + x);
            channels[0][i] = luminance(p);
            channels[1][i] = (double(p.r) - p.g) / 255.0;
            channels[2][i] = (double(p.b) - (double(p.r) + p.g) / 2) / 255.0;
        }
    SaliencyMap map = blankLike(w, h);
    const int fine = std::max(1, std::min(w, h) / 64);
    const int scales[][2] = {{fine, fine * 4}, {fine * 2, fine * 8},
                             {fine * 4, fine * 16}};
    for (auto& channel : channels) {
        std::vector<double> acc(std::size_t(w * h), 0.0);
        for (auto& sc : scales) {
            auto centre = boxBlur(channel, w, h, sc[0]);
            auto surround = boxBlur(channel, w, h, sc[1]);
            for (std::size_t i = 0; i < acc.size(); ++i)
                acc[i] += std::abs(centre[i] - surround[i]);
        }
        // Range-normalise each channel so colour counts as much as luma.
        double hi = *std::max_element(acc.begin(), acc.end());
        if (hi > 1e-12)
            for (std::size_t i = 0; i < acc.size(); ++i)
                map.values[i] += acc[i] / hi;
    }
    map.values = boxBlur(map.values, w, h, fine * 2);
    return normaliseSaliency(map);
}

SaliencyMap combineSaliency(const std::vector<SaliencyMap>& maps,
                            const std::vector<double>& weights) {
    if (maps.empty() || maps.size() != weights.size() || !maps[0].valid())
        return {};
    SaliencyMap out = blankLike(maps[0].width, maps[0].height);
    double weightSum = 0;
    for (std::size_t m = 0; m < maps.size(); ++m) {
        if (!maps[m].valid() || maps[m].width != out.width ||
            maps[m].height != out.height || weights[m] < 0)
            return {};
        weightSum += weights[m];
        for (std::size_t i = 0; i < out.values.size(); ++i)
            out.values[i] += weights[m] * maps[m].values[i];
    }
    if (weightSum <= 0) return {};
    return normaliseSaliency(out);
}

SaliencyMap applyCentreBias(const SaliencyMap& map, double sigmaFraction) {
    if (!map.valid() || sigmaFraction <= 0) return {};
    SaliencyMap out = map;
    double cx = (map.width - 1) / 2.0, cy = (map.height - 1) / 2.0;
    double sigma = sigmaFraction * std::hypot(map.width, map.height);
    for (int y = 0; y < map.height; ++y)
        for (int x = 0; x < map.width; ++x) {
            double d2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
            out.values[std::size_t(y * map.width + x)] *=
                std::exp(-d2 / (2 * sigma * sigma));
        }
    return normaliseSaliency(out);
}

// ---- fixations ------------------------------------------------------------------------
std::vector<Fixation> predictFixations(const SaliencyMap& map, int count,
                                       int inhibitionRadiusPx) {
    if (!map.valid() || count < 1 || inhibitionRadiusPx < 0) return {};
    std::vector<double> work = map.values;
    std::vector<Fixation> out;
    const int r = inhibitionRadiusPx;
    for (int n = 0; n < count; ++n) {
        auto it = std::max_element(work.begin(), work.end());
        if (*it <= 0) break;
        std::size_t idx = std::size_t(it - work.begin());
        int x = int(idx % std::size_t(map.width));
        int y = int(idx / std::size_t(map.width));
        out.push_back({x, y, *it});
        for (int yy = std::max(0, y - r); yy <= std::min(map.height - 1, y + r);
             ++yy)
            for (int xx = std::max(0, x - r);
                 xx <= std::min(map.width - 1, x + r); ++xx) {
                double d = std::hypot(xx - x, yy - y);
                if (d <= r)
                    work[std::size_t(yy * map.width + xx)] *=
                        (r == 0 ? 0.0 : d / r * 0.9);
            }
        work[idx] = 0;
    }
    return out;
}

// ---- metrics ----------------------------------------------------------------------------
double saliencyAuc(const SaliencyMap& map,
                   const std::vector<std::pair<int, int>>& fixations) {
    if (!map.valid()) return -1;
    auto fix = validFixations(map, fixations);
    if (fix.empty() || fix.size() >= map.values.size()) return -1;
    std::vector<char> isFix(map.values.size(), 0);
    for (auto& f : fix) isFix[std::size_t(f.second * map.width + f.first)] = 1;
    // Rank-based Mann-Whitney with tie correction.
    std::vector<std::size_t> order(map.values.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return map.values[a] < map.values[b];
    });
    std::vector<double> rank(map.values.size());
    for (std::size_t i = 0; i < order.size();) {
        std::size_t j = i;
        while (j + 1 < order.size() &&
               map.values[order[j + 1]] == map.values[order[i]])
            ++j;
        double avgRank = (double(i) + double(j)) / 2.0 + 1.0;
        for (std::size_t t = i; t <= j; ++t) rank[order[t]] = avgRank;
        i = j + 1;
    }
    double rankSum = 0;
    std::size_t nPos = 0;
    for (std::size_t i = 0; i < rank.size(); ++i)
        if (isFix[i]) {
            rankSum += rank[i];
            ++nPos;
        }
    std::size_t nNeg = rank.size() - nPos;
    if (nPos == 0 || nNeg == 0) return -1;
    double auc = (rankSum - double(nPos) * (nPos + 1) / 2.0) /
                 (double(nPos) * double(nNeg));
    return std::clamp(auc, 0.0, 1.0);
}

double saliencyNss(const SaliencyMap& map,
                   const std::vector<std::pair<int, int>>& fixations) {
    if (!map.valid()) return 0;
    auto fix = validFixations(map, fixations);
    if (fix.empty()) return 0;
    double mean = map.mean();
    double var = 0;
    for (double v : map.values) var += (v - mean) * (v - mean);
    double sd = std::sqrt(var / double(map.values.size()));
    if (sd <= 1e-12) return 0;
    double sum = 0;
    for (auto& f : fix) sum += (map.at(f.first, f.second) - mean) / sd;
    return sum / double(fix.size());
}

double saliencyCorrelation(const SaliencyMap& a, const SaliencyMap& b) {
    if (!a.valid() || !b.valid() || a.width != b.width || a.height != b.height)
        return 0;
    double ma = a.mean(), mb = b.mean(), num = 0, da = 0, db = 0;
    for (std::size_t i = 0; i < a.values.size(); ++i) {
        num += (a.values[i] - ma) * (b.values[i] - mb);
        da += (a.values[i] - ma) * (a.values[i] - ma);
        db += (b.values[i] - mb) * (b.values[i] - mb);
    }
    if (da <= 1e-12 || db <= 1e-12) return 0;
    return std::clamp(num / std::sqrt(da * db), -1.0, 1.0);
}

double saliencyKlDivergence(const SaliencyMap& a, const SaliencyMap& b) {
    if (!a.valid() || !b.valid() || a.width != b.width || a.height != b.height)
        return -1;
    auto p = massDistribution(a), q = massDistribution(b);
    const double eps = 1e-12;
    double kl = 0;
    for (std::size_t i = 0; i < p.size(); ++i)
        if (p[i] > 0) kl += p[i] * std::log((p[i] + eps) / (q[i] + eps));
    return std::max(0.0, kl);
}

double saliencySimilarity(const SaliencyMap& a, const SaliencyMap& b) {
    if (!a.valid() || !b.valid() || a.width != b.width || a.height != b.height)
        return -1;
    auto p = massDistribution(a), q = massDistribution(b);
    double sim = 0;
    for (std::size_t i = 0; i < p.size(); ++i) sim += std::min(p[i], q[i]);
    return std::clamp(sim, 0.0, 1.0);
}

ledvideo::Frame saliencyOverlay(const ledvideo::Frame& frame,
                                const SaliencyMap& map, double alpha) {
    if (!frame.valid() || !map.valid() || map.width != frame.width() ||
        map.height != frame.height())
        return {};
    alpha = std::clamp(alpha, 0.0, 1.0);
    ledvideo::Frame out = frame;
    for (int y = 0; y < frame.height(); ++y)
        for (int x = 0; x < frame.width(); ++x) {
            double s = map.at(x, y);
            // blue -> cyan -> yellow -> red heat ramp
            double hr = std::clamp(1.5 * s - 0.25, 0.0, 1.0);
            double hg = std::clamp(1.0 - std::abs(2 * s - 1), 0.0, 1.0);
            double hb = std::clamp(1.25 - 1.5 * s, 0.0, 1.0);
            auto p = *frame.at(x, y);
            auto mix = [&](std::uint8_t base, double heat) {
                return std::uint8_t(std::clamp(
                    std::lround(base * (1 - alpha) + heat * 255 * alpha), 0L,
                    255L));
            };
            out.set(x, y, {mix(p.r, hr), mix(p.g, hg), mix(p.b, hb), p.a});
        }
    return out;
}

// ---- plan ---------------------------------------------------------------------------------
std::string toString(SaliencyMethod m) {
    switch (m) {
        case SaliencyMethod::SpectralResidual: return "spectral";
        case SaliencyMethod::CentreSurround: return "centre-surround";
        case SaliencyMethod::Combined: return "combined";
    }
    return "combined";
}
std::optional<SaliencyMethod> saliencyMethodFromString(const std::string& s) {
    if (s == "spectral") return SaliencyMethod::SpectralResidual;
    if (s == "centre-surround") return SaliencyMethod::CentreSurround;
    if (s == "combined") return SaliencyMethod::Combined;
    return std::nullopt;
}
std::vector<std::string> SaliencyPlan::validate() const {
    std::vector<std::string> issues;
    if (fixationCount < 1 || fixationCount > 64)
        issues.push_back("fixationCount outside 1..64");
    if (inhibitionRadiusPx < 0 || inhibitionRadiusPx > 512)
        issues.push_back("inhibitionRadiusPx outside 0..512");
    if (frameEntropyBits < 0 || frameEntropyBits > 24)
        issues.push_back("frameEntropyBits outside 0..24");
    return issues;
}
std::string SaliencyPlan::serialize() const {
    std::ostringstream out;
    out << "media17-saliency-plan/1 method=" << toString(method)
        << " fixations=" << fixationCount
        << " inhibition=" << inhibitionRadiusPx
        << " centreBias=" << (centreBias ? 1 : 0)
        << " entropy=" << frameEntropyBits;
    return out.str();
}
std::optional<SaliencyPlan> SaliencyPlan::parse(const std::string& text) {
    std::istringstream in(text);
    std::string magic, tok;
    if (!(in >> magic) || magic != "media17-saliency-plan/1")
        return std::nullopt;
    SaliencyPlan p;
    bool haveMethod = false, haveFix = false;
    try {
        while (in >> tok) {
            auto eq = tok.find('=');
            if (eq == std::string::npos) return std::nullopt;
            std::string key = tok.substr(0, eq), val = tok.substr(eq + 1);
            if (key == "method") {
                auto m = saliencyMethodFromString(val);
                if (!m) return std::nullopt;
                p.method = *m;
                haveMethod = true;
            } else if (key == "fixations") {
                p.fixationCount = std::stoi(val);
                haveFix = true;
            } else if (key == "inhibition") {
                p.inhibitionRadiusPx = std::stoi(val);
            } else if (key == "centreBias") {
                p.centreBias = std::stoi(val) != 0;
            } else if (key == "entropy") {
                p.frameEntropyBits = std::stod(val);
            } else {
                return std::nullopt;
            }
        }
    } catch (...) {
        return std::nullopt;
    }
    if (!haveMethod || !haveFix || !p.validate().empty()) return std::nullopt;
    return p;
}
SaliencyPlan suggestSaliencyPlan(const ledvideo::Frame& frame) {
    SaliencyPlan p;
    if (!frame.valid()) {
        p.rationale = "invalid frame: defaults kept (suggest-only)";
        return p;
    }
    // Luminance histogram entropy as a busyness proxy.
    std::vector<int> hist(256, 0);
    for (auto& px : frame.pixels())
        hist[std::size_t(std::clamp(int(luminance(px) * 255), 0, 255))]++;
    double entropy = 0, total = double(frame.pixelCount());
    for (int c : hist)
        if (c > 0) {
            double q = c / total;
            entropy -= q * std::log2(q);
        }
    p.frameEntropyBits = entropy;
    int diag = int(std::hypot(frame.width(), frame.height()));
    p.inhibitionRadiusPx = std::clamp(diag / 24, 4, 64);
    if (entropy > 5.5) {
        p.method = SaliencyMethod::CentreSurround;
        p.fixationCount = 12;
        p.rationale = "busy frame: centre-surround with more fixations";
    } else if (entropy > 2.5) {
        p.method = SaliencyMethod::Combined;
        p.fixationCount = 8;
        p.rationale = "moderate detail: combined spectral + centre-surround";
    } else {
        p.method = SaliencyMethod::SpectralResidual;
        p.fixationCount = 5;
        p.rationale = "calm frame: spectral residual is enough";
    }
    p.rationale += " (suggest-only, never auto-applied)";
    return p;
}

}  // namespace lumen::media17
