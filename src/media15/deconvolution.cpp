// LUMEN media15 — deconvolution & PSF. See deconvolution.hpp.
#include "lumen/media15/deconvolution.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numeric>

namespace lumen::media15 {
namespace {
constexpr double kPi = 3.14159265358979323846;
std::uint8_t clampByte(double v) {
    return std::uint8_t(std::lround(std::clamp(v, 0.0, 255.0)));
}
int oddClamp(int size) {
    size = std::clamp(size, 1, 129);
    return size % 2 == 0 ? size + 1 : size;
}
// Bessel J1 via series (Airy pattern); accurate for |x| <= ~20.
double besselJ1(double x) {
    double term = x / 2, sum = term;
    for (int k = 1; k < 40; ++k) {
        term *= -(x * x / 4) / (k * (k + 1));
        sum += term;
        if (std::abs(term) < 1e-15) break;
    }
    return sum;
}
int wrapIndex(int i, int n, ConvEdge edge) {
    if (n <= 0) return -1;
    if (i >= 0 && i < n) return i;
    switch (edge) {
        case ConvEdge::Clamp: return std::clamp(i, 0, n - 1);
        case ConvEdge::Zero: return -1;
        case ConvEdge::Wrap: return ((i % n) + n) % n;
        case ConvEdge::Mirror: {
            if (n == 1) return 0;
            int period = 2 * n - 2;
            int m = ((i % period) + period) % period;
            return m < n ? m : period - m;
        }
    }
    return -1;
}
// Float RGB planes 0..255.
struct Planes {
    int w = 0, h = 0;
    std::vector<double> r, g, b;
};
Planes toPlanes(const ledvideo::Frame& f) {
    Planes p{f.width(), f.height(), {}, {}, {}};
    std::size_t n = f.pixelCount();
    p.r.resize(n); p.g.resize(n); p.b.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        p.r[i] = f.pixels()[i].r;
        p.g[i] = f.pixels()[i].g;
        p.b[i] = f.pixels()[i].b;
    }
    return p;
}
ledvideo::Frame fromPlanes(const Planes& p, const ledvideo::Frame& alphaSrc) {
    ledvideo::Frame out(p.w, p.h);
    for (std::size_t i = 0; i < out.pixelCount(); ++i)
        out.pixels()[i] = {clampByte(p.r[i]), clampByte(p.g[i]),
                           clampByte(p.b[i]), alphaSrc.pixels()[i].a};
    return out;
}
std::vector<double> convolvePlane(const std::vector<double>& in, int w, int h,
                                  const Kernel& k, ConvEdge edge) {
    std::vector<double> out(in.size(), 0);
    int cx = k.w / 2, cy = k.h / 2;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double acc = 0;
            for (int ky = 0; ky < k.h; ++ky) {
                int sy = wrapIndex(y + ky - cy, h, edge);
                if (sy < 0) continue;
                for (int kx = 0; kx < k.w; ++kx) {
                    int sx = wrapIndex(x + kx - cx, w, edge);
                    if (sx < 0) continue;
                    acc += k.v[std::size_t(ky) * k.w + kx] *
                           in[std::size_t(sy) * w + sx];
                }
            }
            out[std::size_t(y) * w + x] = acc;
        }
    return out;
}
// Iterative radix-2 FFT (forward unscaled, inverse 1/n).
void fft1d(std::vector<std::complex<double>>& a, bool inverse) {
    std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = 2 * kPi / double(len) * (inverse ? 1 : -1);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1, 0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                auto u = a[i + k];
                auto v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
    if (inverse)
        for (auto& v : a) v /= double(n);
}
void fft2d(std::vector<std::complex<double>>& a, int w, int h, bool inverse) {
    std::vector<std::complex<double>> line;
    for (int y = 0; y < h; ++y) {
        line.assign(a.begin() + y * w, a.begin() + (y + 1) * w);
        fft1d(line, inverse);
        std::copy(line.begin(), line.end(), a.begin() + y * w);
    }
    line.resize(h);
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) line[y] = a[std::size_t(y) * w + x];
        fft1d(line, inverse);
        for (int y = 0; y < h; ++y) a[std::size_t(y) * w + x] = line[y];
    }
}
int nextPow2(int v) {
    int p = 1;
    while (p < v) p <<= 1;
    return p;
}
}  // namespace

// ---- Kernel ----------------------------------------------------------------------
double Kernel::sum() const { return std::accumulate(v.begin(), v.end(), 0.0); }
Kernel Kernel::normalized() const {
    double s = sum();
    if (!valid() || std::abs(s) < 1e-15) return *this;
    Kernel out = *this;
    for (auto& x : out.v) x /= s;
    return out;
}
Kernel Kernel::flipped() const {
    Kernel out{w, h, std::vector<double>(v.size(), 0)};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            out.v[std::size_t(y) * w + x] =
                v[std::size_t(h - 1 - y) * w + (w - 1 - x)];
    return out;
}
double Kernel::at(int x, int y) const {
    if (x < 0 || y < 0 || x >= w || y >= h) return 0;
    return v[std::size_t(y) * w + x];
}

std::string toString(PsfKind k) {
    switch (k) {
        case PsfKind::Gaussian: return "gaussian";
        case PsfKind::Disk: return "disk";
        case PsfKind::Motion: return "motion";
        case PsfKind::Airy: return "airy";
        case PsfKind::Ring: return "ring";
    }
    return "gaussian";
}
std::optional<PsfKind> psfKindFromString(const std::string& s) {
    for (auto k : {PsfKind::Gaussian, PsfKind::Disk, PsfKind::Motion,
                   PsfKind::Airy, PsfKind::Ring})
        if (toString(k) == s) return k;
    return std::nullopt;
}
int suggestedPsfSize(PsfKind kind, double param) {
    if (!std::isfinite(param) || param <= 0) return 1;
    double radius = kind == PsfKind::Gaussian ? 3 * param
                    : kind == PsfKind::Motion ? param / 2
                    : kind == PsfKind::Airy ? 2.5 * param
                                             : param;
    return oddClamp(int(std::ceil(radius)) * 2 + 1);
}
Kernel makePsf(PsfKind kind, int size, double param, double angleDeg) {
    size = oddClamp(size);
    if (!std::isfinite(param) || param <= 0) param = 1.0;
    if (!std::isfinite(angleDeg)) angleDeg = 0;
    Kernel k{size, size, std::vector<double>(std::size_t(size) * size, 0)};
    int c = size / 2;
    double ang = angleDeg * kPi / 180;
    double ca = std::cos(ang), sa = std::sin(ang);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            double dx = x - c, dy = y - c;
            double r = std::hypot(dx, dy);
            double val = 0;
            switch (kind) {
                case PsfKind::Gaussian:
                    val = std::exp(-(r * r) / (2 * param * param));
                    break;
                case PsfKind::Disk: {
                    // Area-approximate edge via smoothstep over 1 px.
                    double t = std::clamp(param + 0.5 - r, 0.0, 1.0);
                    val = t * t * (3 - 2 * t);
                    break;
                }
                case PsfKind::Motion: {
                    double along = dx * ca + dy * sa;
                    double across = -dx * sa + dy * ca;
                    double tAlong = std::clamp(param / 2 + 0.5 - std::abs(along),
                                               0.0, 1.0);
                    double tAcross = std::clamp(1.0 - std::abs(across), 0.0, 1.0);
                    val = tAlong * tAcross;
                    break;
                }
                case PsfKind::Airy: {
                    // [2 J1(q)/q]^2, first zero at r = param (q = 3.8317).
                    double q = 3.8317059702075125 * r / param;
                    val = q < 1e-9 ? 1.0 : std::pow(2 * besselJ1(q) / q, 2);
                    break;
                }
                case PsfKind::Ring:
                    val = std::exp(-std::pow(r - param, 2) / (2 * 0.7 * 0.7));
                    break;
            }
            k.v[std::size_t(y) * size + x] = val;
        }
    return k.normalized();
}

// ---- convolution ---------------------------------------------------------------------
std::string toString(ConvEdge e) {
    switch (e) {
        case ConvEdge::Clamp: return "clamp";
        case ConvEdge::Wrap: return "wrap";
        case ConvEdge::Mirror: return "mirror";
        case ConvEdge::Zero: return "zero";
    }
    return "clamp";
}
std::optional<ConvEdge> convEdgeFromString(const std::string& s) {
    for (auto e : {ConvEdge::Clamp, ConvEdge::Wrap, ConvEdge::Mirror,
                   ConvEdge::Zero})
        if (toString(e) == s) return e;
    return std::nullopt;
}
ledvideo::Frame convolve(const ledvideo::Frame& f, const Kernel& k, ConvEdge edge) {
    if (!f.valid() || !k.valid()) return {};
    Planes p = toPlanes(f);
    Planes out{p.w, p.h,
               convolvePlane(p.r, p.w, p.h, k, edge),
               convolvePlane(p.g, p.w, p.h, k, edge),
               convolvePlane(p.b, p.w, p.h, k, edge)};
    return fromPlanes(out, f);
}
ledvideo::Frame gaussianBlur(const ledvideo::Frame& f, double sigmaPx) {
    if (!f.valid() || !std::isfinite(sigmaPx) || sigmaPx <= 0) return f;
    int size = suggestedPsfSize(PsfKind::Gaussian, sigmaPx);
    return convolve(f, makePsf(PsfKind::Gaussian, size, sigmaPx));
}

// ---- deconvolution ---------------------------------------------------------------------
std::string toString(DeconvMethod m) {
    return m == DeconvMethod::RichardsonLucy ? "richardson-lucy" : "wiener";
}
std::optional<DeconvMethod> deconvMethodFromString(const std::string& s) {
    if (s == "richardson-lucy") return DeconvMethod::RichardsonLucy;
    if (s == "wiener") return DeconvMethod::Wiener;
    return std::nullopt;
}

ledvideo::Frame richardsonLucy(const ledvideo::Frame& f, const Kernel& psf,
                               int iterations, double damping) {
    if (!f.valid() || !psf.valid() || psf.sum() <= 0) return {};
    iterations = std::clamp(iterations, 1, 500);
    damping = std::clamp(std::isfinite(damping) ? damping : 0.0, 0.0, 1.0);
    Kernel k = psf.normalized();
    Kernel kFlip = k.flipped();
    Planes obs = toPlanes(f);
    Planes est = obs;
    auto step = [&](std::vector<double>& e, const std::vector<double>& o) {
        for (int it = 0; it < iterations; ++it) {
            auto blurred = convolvePlane(e, f.width(), f.height(), k,
                                         ConvEdge::Mirror);
            std::vector<double> ratio(e.size());
            for (std::size_t i = 0; i < e.size(); ++i)
                ratio[i] = o[i] / std::max(blurred[i], 1e-6);
            auto correction = convolvePlane(ratio, f.width(), f.height(),
                                            kFlip, ConvEdge::Mirror);
            for (std::size_t i = 0; i < e.size(); ++i) {
                double updated = std::max(0.0, e[i] * correction[i]);
                e[i] = e[i] * damping + updated * (1 - damping);
            }
        }
    };
    step(est.r, obs.r);
    step(est.g, obs.g);
    step(est.b, obs.b);
    return fromPlanes(est, f);
}

ledvideo::Frame wienerDeconvolve(const ledvideo::Frame& f, const Kernel& psf,
                                 double nsr) {
    if (!f.valid() || !psf.valid() || psf.sum() <= 0) return {};
    nsr = std::clamp(std::isfinite(nsr) ? nsr : 0.001, 1e-12, 1.0);
    Kernel k = psf.normalized();
    int W = nextPow2(f.width()), H = nextPow2(f.height());
    // PSF spectrum with the kernel centre wrapped to the origin.
    std::vector<std::complex<double>> hSpec(std::size_t(W) * H, 0);
    int cx = k.w / 2, cy = k.h / 2;
    for (int y = 0; y < k.h; ++y)
        for (int x = 0; x < k.w; ++x) {
            int px = ((x - cx) % W + W) % W;
            int py = ((y - cy) % H + H) % H;
            hSpec[std::size_t(py) * W + px] += k.at(x, y);
        }
    fft2d(hSpec, W, H, false);
    Planes in = toPlanes(f);
    Planes out{f.width(), f.height(), {}, {}, {}};
    auto process = [&](const std::vector<double>& plane) {
        std::vector<std::complex<double>> spec(std::size_t(W) * H, 0);
        for (int y = 0; y < f.height(); ++y)
            for (int x = 0; x < f.width(); ++x)
                spec[std::size_t(y) * W + x] =
                    plane[std::size_t(y) * f.width() + x];
        fft2d(spec, W, H, false);
        for (std::size_t i = 0; i < spec.size(); ++i) {
            auto Hv = hSpec[i];
            double denom = std::norm(Hv) + nsr;
            spec[i] = spec[i] * std::conj(Hv) / denom;
        }
        fft2d(spec, W, H, true);
        std::vector<double> result(std::size_t(f.width()) * f.height());
        for (int y = 0; y < f.height(); ++y)
            for (int x = 0; x < f.width(); ++x)
                result[std::size_t(y) * f.width() + x] =
                    spec[std::size_t(y) * W + x].real();
        return result;
    };
    out.r = process(in.r);
    out.g = process(in.g);
    out.b = process(in.b);
    return fromPlanes(out, f);
}

// ---- blur estimation -----------------------------------------------------------------------
std::optional<double> estimateSigmaFromEdgeProfile(
    const std::vector<double>& profile) {
    if (profile.size() < 4) return std::nullopt;
    for (double v : profile) if (!std::isfinite(v)) return std::nullopt;
    // Plateau levels from the outer quarters (robust to a centred step).
    std::size_t q = std::max<std::size_t>(1, profile.size() / 4);
    double lo = 0, hi = 0;
    for (std::size_t i = 0; i < q; ++i) lo += profile[i];
    for (std::size_t i = 0; i < q; ++i) hi += profile[profile.size() - 1 - i];
    lo /= q; hi /= q;
    double amp = hi - lo;
    if (std::abs(amp) < 8) return std::nullopt;  // no clear step
    auto crossing = [&](double frac) -> std::optional<double> {
        double level = lo + frac * amp;
        for (std::size_t i = 1; i < profile.size(); ++i) {
            double a = profile[i - 1] - level, b = profile[i] - level;
            if ((a <= 0) != (b <= 0) || b == 0) {
                double t = (b - a) != 0 ? -a / (b - a) : 0;
                return double(i - 1) + std::clamp(t, 0.0, 1.0);
            }
        }
        return std::nullopt;
    };
    auto x10 = crossing(0.1), x90 = crossing(0.9);
    if (!x10 || !x90) return std::nullopt;
    double rise = std::abs(*x90 - *x10);
    return rise / 2.5631;  // erf 10-90 width = 2.563 sigma
}
std::optional<double> estimateFrameBlurSigma(const ledvideo::Frame& f) {
    if (!f.valid() || f.width() < 8) return std::nullopt;
    std::vector<double> colMean(f.width(), 0);
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.width(); ++x)
            colMean[x] += f.pixels()[std::size_t(y) * f.width() + x].luminance() * 255;
    for (auto& v : colMean) v /= f.height();
    // Find the strongest step and take a window around it.
    std::size_t best = 0;
    double bestGrad = 0;
    for (std::size_t i = 1; i < colMean.size(); ++i) {
        double g = std::abs(colMean[i] - colMean[i - 1]);
        if (g > bestGrad) { bestGrad = g; best = i; }
    }
    if (bestGrad < 2) return std::nullopt;
    int halfWin = std::min(32, f.width() / 2);
    int x0 = std::max(0, int(best) - halfWin);
    int x1 = std::min(f.width(), int(best) + halfWin);
    std::vector<double> window(colMean.begin() + x0, colMean.begin() + x1);
    return estimateSigmaFromEdgeProfile(window);
}
double blurMetric(const ledvideo::Frame& f) {
    if (!f.valid() || f.width() < 3 || f.height() < 3) return 0;
    auto luma = [&](int x, int y) {
        return f.pixels()[std::size_t(y) * f.width() + x].luminance() * 255;
    };
    double lapSum = 0, gradSum = 0;
    std::size_t n = 0;
    for (int y = 1; y + 1 < f.height(); ++y)
        for (int x = 1; x + 1 < f.width(); ++x) {
            double c = luma(x, y);
            lapSum += std::abs(4 * c - luma(x - 1, y) - luma(x + 1, y) -
                               luma(x, y - 1) - luma(x, y + 1));
            gradSum += std::abs(luma(x + 1, y) - luma(x - 1, y)) / 2 +
                       std::abs(luma(x, y + 1) - luma(x, y - 1)) / 2;
            ++n;
        }
    if (n == 0 || gradSum < 1e-9) return 0;
    return (lapSum / n) / (gradSum / n + 1e-9);
}

// ---- plan ---------------------------------------------------------------------------------------
DeconvPlan suggestDeconvPlan(int frameW, int frameH, double estimatedSigma,
                             bool noiseSensitive) {
    DeconvPlan p;
    p.estimatedSigma = std::isfinite(estimatedSigma) && estimatedSigma > 0
                           ? estimatedSigma : 0;
    p.psfParam = p.estimatedSigma > 0 ? p.estimatedSigma : 1.5;
    p.psfSize = suggestedPsfSize(PsfKind::Gaussian, p.psfParam);
    if (noiseSensitive) {
        p.method = DeconvMethod::Wiener;
        p.nsr = 0.01;
        p.rationale = "noise-sensitive: Wiener with stronger regularization";
    } else {
        p.method = DeconvMethod::RichardsonLucy;
        p.iterations = p.psfParam > 3 ? 40 : p.psfParam > 1.5 ? 25 : 15;
        p.rationale = "Richardson-Lucy preserves positivity and edges";
    }
    double px = std::max(0, frameW) * double(std::max(0, frameH));
    double taps = double(p.psfSize) * p.psfSize;
    p.megaOps = p.method == DeconvMethod::RichardsonLucy
                    ? px * taps * p.iterations * 2 * 3 / 1e6
                    : px * 30 * 3 / 1e6;  // FFT proxy
    if (p.estimatedSigma == 0)
        p.warnings.push_back("blur sigma unknown: assumed 1.5 px, measure a step edge first");
    if (p.psfParam > 6)
        p.warnings.push_back("very large blur: expect ringing and noise amplification");
    if (frameW > 0 && frameH > 0 && px < 4096)
        p.warnings.push_back("tiny frame: border effects dominate");
    return p;
}
std::string serializeDeconvPlan(const DeconvPlan& p) {
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "media15-deconv method=%s psf=%s size=%d param=%.6g angle=%.6g "
                  "iter=%d nsr=%.6g sigma=%.6g megaops=%.6g",
                  toString(p.method).c_str(), toString(p.psfKind).c_str(),
                  p.psfSize, p.psfParam, p.angleDeg, p.iterations, p.nsr,
                  p.estimatedSigma, p.megaOps);
    return buf;
}
std::optional<DeconvPlan> parseDeconvPlan(const std::string& s) {
    if (s.rfind("media15-deconv ", 0) != 0) return std::nullopt;
    DeconvPlan p;
    auto field = [&](const char* key) -> std::optional<std::string> {
        std::string k = std::string(" ") + key + "=";
        auto pos = s.find(k);
        if (pos == std::string::npos) return std::nullopt;
        pos += k.size();
        auto end = s.find(' ', pos);
        return s.substr(pos, end == std::string::npos ? end : end - pos);
    };
    try {
        auto method = field("method"), psf = field("psf");
        if (!method || !psf) return std::nullopt;
        auto m = deconvMethodFromString(*method);
        auto k = psfKindFromString(*psf);
        if (!m || !k) return std::nullopt;
        p.method = *m;
        p.psfKind = *k;
        if (auto v = field("size")) p.psfSize = std::stoi(*v);
        if (auto v = field("param")) p.psfParam = std::stod(*v);
        if (auto v = field("angle")) p.angleDeg = std::stod(*v);
        if (auto v = field("iter")) p.iterations = std::stoi(*v);
        if (auto v = field("nsr")) p.nsr = std::stod(*v);
        if (auto v = field("sigma")) p.estimatedSigma = std::stod(*v);
        if (auto v = field("megaops")) p.megaOps = std::stod(*v);
    } catch (...) {
        return std::nullopt;
    }
    if (p.psfSize < 1 || p.psfParam <= 0 || p.iterations < 1 || p.nsr <= 0)
        return std::nullopt;
    return p;
}

}  // namespace lumen::media15
