#include "lumen/media6/lut.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::media6 {
namespace {
double clampd(double v, double lo, double hi) { return std::clamp(v, lo, hi); }
double lerp(double a, double b, double t) { return a + (b - a) * t; }
RgbF lerpRgb(RgbF a, RgbF b, double t) {
    return {lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t)};
}
std::string trim(const std::string& s) {
    auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}
} // namespace

RgbF RgbF::clamped(double lo, double hi) const {
    return {clampd(r, lo, hi), clampd(g, lo, hi), clampd(b, lo, hi)};
}
double RgbF::luma709() const { return 0.2126 * r + 0.7152 * g + 0.0722 * b; }

Lut3D::Lut3D(int size) { *this = identity(size); }
Lut3D Lut3D::identity(int size) {
    Lut3D l;
    l.size_ = std::clamp(size, 2, 64);
    l.nodes_.resize(std::size_t(l.size_) * l.size_ * l.size_);
    for (int b = 0; b < l.size_; ++b)
        for (int g = 0; g < l.size_; ++g)
            for (int r = 0; r < l.size_; ++r) {
                double d = l.size_ - 1;
                l.nodes_[l.index(r, g, b)] = {r / d, g / d, b / d};
            }
    return l;
}
std::size_t Lut3D::index(int r, int g, int b) const {
    return (std::size_t(b) * size_ + g) * size_ + r;
}
bool Lut3D::valid() const {
    return size_ >= 2 && size_ <= 64 &&
           nodes_.size() == std::size_t(size_) * size_ * size_;
}
std::vector<std::string> Lut3D::validate() const {
    std::vector<std::string> e;
    if (!valid()) e.push_back("lut size/nodes invalid");
    if (domainMax.r <= domainMin.r || domainMax.g <= domainMin.g ||
        domainMax.b <= domainMin.b)
        e.push_back("domain max must exceed min per channel");
    for (auto& n : nodes_)
        if (!std::isfinite(n.r) || !std::isfinite(n.g) || !std::isfinite(n.b)) {
            e.push_back("non-finite node value");
            break;
        }
    return e;
}
RgbF Lut3D::at(int ri, int gi, int bi) const {
    if (!valid()) return {};
    ri = std::clamp(ri, 0, size_ - 1);
    gi = std::clamp(gi, 0, size_ - 1);
    bi = std::clamp(bi, 0, size_ - 1);
    return nodes_[index(ri, gi, bi)];
}
bool Lut3D::set(int ri, int gi, int bi, RgbF v) {
    if (!valid() || ri < 0 || gi < 0 || bi < 0 || ri >= size_ || gi >= size_ ||
        bi >= size_)
        return false;
    nodes_[index(ri, gi, bi)] = v;
    return true;
}
RgbF Lut3D::apply(RgbF in) const {
    if (!valid()) return in;
    auto norm = [](double v, double lo, double hi) {
        return hi > lo ? clampd((v - lo) / (hi - lo), 0, 1) : 0.0;
    };
    double x = norm(in.r, domainMin.r, domainMax.r) * (size_ - 1);
    double y = norm(in.g, domainMin.g, domainMax.g) * (size_ - 1);
    double z = norm(in.b, domainMin.b, domainMax.b) * (size_ - 1);
    int x0 = std::min(int(x), size_ - 2), y0 = std::min(int(y), size_ - 2),
        z0 = std::min(int(z), size_ - 2);
    double fx = x - x0, fy = y - y0, fz = z - z0;
    RgbF c00 = lerpRgb(at(x0, y0, z0), at(x0 + 1, y0, z0), fx);
    RgbF c10 = lerpRgb(at(x0, y0 + 1, z0), at(x0 + 1, y0 + 1, z0), fx);
    RgbF c01 = lerpRgb(at(x0, y0, z0 + 1), at(x0 + 1, y0, z0 + 1), fx);
    RgbF c11 = lerpRgb(at(x0, y0 + 1, z0 + 1), at(x0 + 1, y0 + 1, z0 + 1), fx);
    return lerpRgb(lerpRgb(c00, c10, fy), lerpRgb(c01, c11, fy), fz);
}
ledvideo::Pixel Lut3D::applyPixel(ledvideo::Pixel p, double strength01) const {
    double s = clampd(strength01, 0, 1);
    RgbF in{p.r / 255.0, p.g / 255.0, p.b / 255.0};
    RgbF out = lerpRgb(in, apply(in), s).clamped();
    auto q = [](double v) { return std::uint8_t(std::lround(v * 255)); };
    return {q(out.r), q(out.g), q(out.b), p.a};
}
std::size_t Lut3D::applyFrame(ledvideo::Frame& f, double strength01) const {
    std::size_t changed = 0;
    for (auto& p : f.pixels()) {
        auto q = applyPixel(p, strength01);
        if (!(q == p)) ++changed;
        p = q;
    }
    return changed;
}
std::optional<Lut3D> Lut3D::mix(const Lut3D& other, double t01) const {
    if (!valid() || !other.valid() || size_ != other.size_) return std::nullopt;
    Lut3D out = *this;
    double t = clampd(t01, 0, 1);
    for (std::size_t i = 0; i < nodes_.size(); ++i)
        out.nodes_[i] = lerpRgb(nodes_[i], other.nodes_[i], t);
    return out;
}
Lut3D Lut3D::then(const Lut3D& other) const {
    if (!valid() || !other.valid()) return *this;
    Lut3D out = *this;
    for (auto& n : out.nodes_) n = other.apply(n);
    return out;
}
Lut3D::Stats Lut3D::stats() const {
    Stats s;
    if (!valid()) return s;
    double sum = 0;
    for (int b = 0; b < size_; ++b)
        for (int g = 0; g < size_; ++g)
            for (int r = 0; r < size_; ++r) {
                double d = size_ - 1;
                RgbF id{r / d, g / d, b / d}, n = at(r, g, b);
                double dev = std::max({std::abs(n.r - id.r), std::abs(n.g - id.g),
                                       std::abs(n.b - id.b)});
                s.maxDeviation = std::max(s.maxDeviation, dev);
                sum += dev;
                if (n.r < 0 || n.r > 1 || n.g < 0 || n.g > 1 || n.b < 0 || n.b > 1)
                    ++s.clippedNodes;
            }
    s.meanDeviation = sum / double(nodes_.size());
    return s;
}
std::string Lut3D::serializeCube() const {
    std::ostringstream os;
    if (!title.empty()) os << "TITLE \"" << title << "\"\n";
    os << "LUT_3D_SIZE " << size_ << "\n";
    char buf[160];
    std::snprintf(buf, sizeof buf, "DOMAIN_MIN %.6g %.6g %.6g\n", domainMin.r,
                  domainMin.g, domainMin.b);
    os << buf;
    std::snprintf(buf, sizeof buf, "DOMAIN_MAX %.6g %.6g %.6g\n", domainMax.r,
                  domainMax.g, domainMax.b);
    os << buf;
    for (auto& n : nodes_) {
        std::snprintf(buf, sizeof buf, "%.6f %.6f %.6f\n", n.r, n.g, n.b);
        os << buf;
    }
    return os.str();
}
std::optional<Lut3D> Lut3D::parseCube(const std::string& text) {
    int size = 0;
    std::string title;
    RgbF dmin{0, 0, 0}, dmax{1, 1, 1};
    std::vector<RgbF> data;
    std::istringstream is(text);
    std::string line;
    while (std::getline(is, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        std::istringstream ls(t);
        std::string head;
        ls >> head;
        if (head == "TITLE") {
            auto a = t.find('"'), b = t.rfind('"');
            if (a != std::string::npos && b > a) title = t.substr(a + 1, b - a - 1);
        } else if (head == "LUT_3D_SIZE") {
            if (!(ls >> size) || size < 2 || size > 64) return std::nullopt;
        } else if (head == "DOMAIN_MIN") {
            if (!(ls >> dmin.r >> dmin.g >> dmin.b)) return std::nullopt;
        } else if (head == "DOMAIN_MAX") {
            if (!(ls >> dmax.r >> dmax.g >> dmax.b)) return std::nullopt;
        } else if (head == "LUT_1D_SIZE" || head == "LUT_1D_INPUT_RANGE" ||
                   head == "LUT_3D_INPUT_RANGE") {
            return std::nullopt;  // 1D / legacy range forms unsupported
        } else {
            // Data line: head must be a number.
            try {
                RgbF v;
                v.r = std::stod(head);
                if (!(ls >> v.g >> v.b)) return std::nullopt;
                data.push_back(v);
            } catch (...) {
                return std::nullopt;
            }
        }
    }
    if (size < 2 || data.size() != std::size_t(size) * size * size)
        return std::nullopt;
    Lut3D lut(size);
    lut.title = title;
    lut.domainMin = dmin;
    lut.domainMax = dmax;
    lut.nodes_ = std::move(data);
    if (!lut.validate().empty()) return std::nullopt;
    return lut;
}

std::vector<std::string> LutParams::validate() const {
    std::vector<std::string> e;
    if (!(gamma > 0.05 && gamma < 10)) e.push_back("gamma out of range");
    if (contrast < 0 || contrast > 4) e.push_back("contrast out of range");
    if (saturation < 0 || saturation > 4) e.push_back("saturation out of range");
    if (temperature < -1 || temperature > 1) e.push_back("temperature out of range");
    for (double v : {gain.r, gain.g, gain.b})
        if (v < 0 || v > 4) e.push_back("gain out of range");
    return e;
}
RgbF applyParams(RgbF in, const LutParams& p) {
    RgbF c = in.clamped();
    // Temperature: warm boosts R / cuts B, cool the reverse.
    double tr = 1 + 0.18 * p.temperature, tb = 1 - 0.18 * p.temperature;
    c = {c.r * p.gain.r * tr + p.lift.r, c.g * p.gain.g + p.lift.g,
         c.b * p.gain.b * tb + p.lift.b};
    c = c.clamped();
    double inv = 1.0 / std::max(0.05, p.gamma);
    c = {std::pow(c.r, inv), std::pow(c.g, inv), std::pow(c.b, inv)};
    auto con = [&](double v) { return clampd((v - 0.5) * p.contrast + 0.5, 0, 1); };
    c = {con(c.r), con(c.g), con(c.b)};
    double y = c.luma709();
    c = {y + (c.r - y) * p.saturation, y + (c.g - y) * p.saturation,
         y + (c.b - y) * p.saturation};
    return c.clamped();
}
Lut3D generateLut(int size, const LutParams& p, const std::string& title) {
    Lut3D lut(size);
    lut.title = title;
    int n = lut.size();
    for (int b = 0; b < n; ++b)
        for (int g = 0; g < n; ++g)
            for (int r = 0; r < n; ++r) {
                double d = n - 1;
                lut.set(r, g, b, applyParams({r / d, g / d, b / d}, p));
            }
    return lut;
}
RgbF kelvinGains(double kelvin) {
    // Tanner Helland approximation, normalised to max channel = 1.
    double k = clampd(kelvin, 1000, 40000) / 100.0;
    double r = k <= 66 ? 255 : 329.698727446 * std::pow(k - 60, -0.1332047592);
    double g = k <= 66 ? 99.4708025861 * std::log(k) - 161.1195681661
                       : 288.1221695283 * std::pow(k - 60, -0.0755148492);
    double b = k >= 66 ? 255
                       : (k <= 19 ? 0 : 138.5177312231 * std::log(k - 10) - 305.0447927307);
    RgbF c{clampd(r, 0, 255) / 255, clampd(g, 0, 255) / 255, clampd(b, 0, 255) / 255};
    double m = std::max({c.r, c.g, c.b, 1e-9});
    return {c.r / m, c.g / m, c.b / m};
}

// ---- gamut -------------------------------------------------------------------
std::string toString(Gamut g) {
    switch (g) {
        case Gamut::Srgb: return "srgb";
        case Gamut::Rec2020: return "rec2020";
        case Gamut::DciP3: return "dci-p3";
        case Gamut::AdobeRgb: return "adobe-rgb";
    }
    return "srgb";
}
std::optional<Gamut> gamutFromString(const std::string& s) {
    if (s == "srgb" || s == "rec709") return Gamut::Srgb;
    if (s == "rec2020") return Gamut::Rec2020;
    if (s == "dci-p3" || s == "p3") return Gamut::DciP3;
    if (s == "adobe-rgb") return Gamut::AdobeRgb;
    return std::nullopt;
}
namespace {
using Mat = std::array<double, 9>;
// Linear RGB -> XYZ (D65) and inverse, standard published matrices.
Mat toXyz(Gamut g) {
    switch (g) {
        case Gamut::Srgb:
            return {0.4124564, 0.3575761, 0.1804375, 0.2126729, 0.7151522, 0.0721750,
                    0.0193339, 0.1191920, 0.9503041};
        case Gamut::Rec2020:
            return {0.6369580, 0.1446169, 0.1688810, 0.2627002, 0.6779981, 0.0593017,
                    0.0000000, 0.0280727, 1.0609851};
        case Gamut::DciP3:
            return {0.4865709, 0.2656677, 0.1982173, 0.2289746, 0.6917385, 0.0792869,
                    0.0000000, 0.0451134, 1.0439444};
        case Gamut::AdobeRgb:
            return {0.57667, 0.18556, 0.18823, 0.29734, 0.62736, 0.07529,
                    0.02703, 0.07069, 0.99134};
    }
    return {};
}
Mat fromXyz(Gamut g) {
    switch (g) {
        case Gamut::Srgb:
            return {3.2404542, -1.5371385, -0.4985314, -0.9692660, 1.8760108, 0.0415560,
                    0.0556434, -0.2040259, 1.0572252};
        case Gamut::Rec2020:
            return {1.7166512, -0.3556708, -0.2533663, -0.6666844, 1.6164812, 0.0157685,
                    0.0176399, -0.0427706, 0.9421031};
        case Gamut::DciP3:
            return {2.4934969, -0.9313836, -0.4027108, -0.8294890, 1.7626641, 0.0236247,
                    0.0358458, -0.0761724, 0.9568845};
        case Gamut::AdobeRgb:
            return {2.04159, -0.56501, -0.34473, -0.96924, 1.87597, 0.04156,
                    0.01344, -0.11836, 1.01517};
    }
    return {};
}
RgbF mul(const Mat& m, RgbF v) {
    return {m[0] * v.r + m[1] * v.g + m[2] * v.b,
            m[3] * v.r + m[4] * v.g + m[5] * v.b,
            m[6] * v.r + m[7] * v.g + m[8] * v.b};
}
} // namespace
RgbF convertGamut(RgbF linear, Gamut from, Gamut to) {
    if (from == to) return linear;
    return mul(fromXyz(to), mul(toXyz(from), linear));
}
bool inGamut(RgbF linear, Gamut from, Gamut to, double eps) {
    RgbF c = convertGamut(linear, from, to);
    return c.r >= -eps && c.r <= 1 + eps && c.g >= -eps && c.g <= 1 + eps &&
           c.b >= -eps && c.b <= 1 + eps;
}
RgbF fitToGamut(RgbF linear, Gamut from, Gamut to) {
    RgbF c = convertGamut(linear, from, to);
    if (inGamut(linear, from, to)) return c.clamped();
    double y = clampd(c.luma709(), 0, 1);
    // Bisect desaturation toward grey until inside (grey always fits).
    double lo = 0, hi = 1;  // lo = fits, hi = may not
    for (int i = 0; i < 40; ++i) {
        double t = (lo + hi) / 2;
        RgbF m{y + (c.r - y) * t, y + (c.g - y) * t, y + (c.b - y) * t};
        bool ok = m.r >= 0 && m.r <= 1 && m.g >= 0 && m.g <= 1 && m.b >= 0 && m.b <= 1;
        (ok ? lo : hi) = t;
    }
    return RgbF{y + (c.r - y) * lo, y + (c.g - y) * lo, y + (c.b - y) * lo}.clamped();
}

// ---- tone mapping --------------------------------------------------------------
std::string toString(ToneMap t) {
    switch (t) {
        case ToneMap::None: return "none";
        case ToneMap::Reinhard: return "reinhard";
        case ToneMap::AcesApprox: return "aces";
        case ToneMap::SoftClip: return "soft-clip";
    }
    return "none";
}
std::optional<ToneMap> toneMapFromString(const std::string& s) {
    if (s == "none") return ToneMap::None;
    if (s == "reinhard") return ToneMap::Reinhard;
    if (s == "aces") return ToneMap::AcesApprox;
    if (s == "soft-clip") return ToneMap::SoftClip;
    return std::nullopt;
}
double toneMapScalar(double x, ToneMap t) {
    x = std::max(0.0, x);
    switch (t) {
        case ToneMap::None: return clampd(x, 0, 1);
        case ToneMap::Reinhard: return x / (1 + x);
        case ToneMap::AcesApprox:
            return clampd(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14), 0, 1);
        case ToneMap::SoftClip: return x <= 0.8 ? x : 0.8 + 0.2 * (1 - std::exp(-(x - 0.8) / 0.2));
    }
    return clampd(x, 0, 1);
}
RgbF toneMapRgb(RgbF hdr, ToneMap t, double exposureEv) {
    double e = std::pow(2.0, exposureEv);
    return {toneMapScalar(hdr.r * e, t), toneMapScalar(hdr.g * e, t),
            toneMapScalar(hdr.b * e, t)};
}

// ---- patch fit -------------------------------------------------------------------
CalibrationSuggestion suggestCalibration(const std::vector<PatchSample>& patches) {
    CalibrationSuggestion out;
    if (patches.empty()) {
        out.rationale = "no patches supplied";
        return out;
    }
    auto residual = [&](const LutParams& p) {
        double s = 0;
        for (auto& q : patches) {
            RgbF m = applyParams(q.measured, p);
            s += (std::abs(m.r - q.target.r) + std::abs(m.g - q.target.g) +
                  std::abs(m.b - q.target.b)) / 3;
        }
        return s / patches.size();
    };
    out.residualBefore = residual(LutParams{});
    // Per-channel gain from bright patches (measured > 0.2 avoids noise).
    std::array<double, 3> num{0, 0, 0}, den{0, 0, 0};
    for (auto& q : patches) {
        std::array<double, 3> m{q.measured.r, q.measured.g, q.measured.b};
        std::array<double, 3> t{q.target.r, q.target.g, q.target.b};
        for (int i = 0; i < 3; ++i)
            if (m[i] > 0.2) { num[i] += t[i]; den[i] += m[i]; }
    }
    LutParams best;
    std::array<double, 3> gain{1, 1, 1};
    for (int i = 0; i < 3; ++i)
        if (den[i] > 0) gain[i] = clampd(num[i] / den[i], 0.25, 3);
    best.gain = {gain[0], gain[1], gain[2]};
    // Shared gamma: coarse-to-fine search minimising residual.
    double bestRes = residual(best);
    for (double step : {0.2, 0.05, 0.01}) {
        for (double d : {-step, step}) {
            LutParams cand = best;
            cand.gamma = clampd(best.gamma + d, 0.4, 3);
            double r = residual(cand);
            if (r < bestRes) { best = cand; bestRes = r; }
        }
    }
    out.params = best;
    out.residualAfter = bestRes;
    out.confidence = clampd(1 - bestRes * 4, 0, 1) *
                     clampd(double(patches.size()) / 12.0, 0.25, 1);
    char buf[192];
    std::snprintf(buf, sizeof buf,
                  "fit gain %.3f/%.3f/%.3f gamma %.3f from %zu patches; "
                  "mean error %.4f -> %.4f (preview before applying)",
                  best.gain.r, best.gain.g, best.gain.b, best.gamma,
                  patches.size(), out.residualBefore, out.residualAfter);
    out.rationale = buf;
    return out;
}

} // namespace lumen::media6
