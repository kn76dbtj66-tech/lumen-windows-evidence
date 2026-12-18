// LUMEN media10 — frequency-domain implementations. Virtual data only.
#include "lumen/media10/frequency.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace lumen::media10 {
namespace {
constexpr double kPi = std::numbers::pi;
bool finite(const Complex& c) { return std::isfinite(c.re) && std::isfinite(c.im); }
std::uint8_t clampByte(double v) {
    return std::uint8_t(std::clamp(std::lround(v), 0L, 255L));
}
double radiusNorm(int x, int y, int w, int h) {
    // Frequency coordinates wrapped to [-n/2, n/2); 1.0 = corner diagonal.
    double fx = x <= w / 2 ? x : x - w;
    double fy = y <= h / 2 ? y : y - h;
    double nx = w > 0 ? fx / (w / 2.0) : 0;
    double ny = h > 0 ? fy / (h / 2.0) : 0;
    return std::sqrt(nx * nx + ny * ny) / std::sqrt(2.0);
}
} // namespace

double Complex::magnitude() const { return std::hypot(re, im); }
double Complex::phase() const { return std::atan2(im, re); }
bool isPowerOfTwo(std::size_t n) { return n >= 1 && (n & (n - 1)) == 0; }

std::optional<std::vector<Complex>> fft(std::vector<Complex> x, bool inverse) {
    const std::size_t n = x.size();
    if (!isPowerOfTwo(n)) return std::nullopt;
    for (const auto& c : x) if (!finite(c)) return std::nullopt;
    // Bit-reversal permutation.
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    const double sign = inverse ? 1.0 : -1.0;
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = sign * 2.0 * kPi / double(len);
        Complex wlen{std::cos(ang), std::sin(ang)};
        for (std::size_t i = 0; i < n; i += len) {
            Complex w{1, 0};
            for (std::size_t k = 0; k < len / 2; ++k) {
                Complex u = x[i + k];
                Complex v = x[i + k + len / 2] * w;
                x[i + k] = u + v;
                x[i + k + len / 2] = u - v;
                w = w * wlen;
            }
        }
    }
    if (inverse)
        for (auto& c : x) { c.re /= double(n); c.im /= double(n); }
    return x;
}

std::optional<std::vector<Complex>> dft(const std::vector<Complex>& x, bool inverse) {
    const std::size_t n = x.size();
    if (n == 0) return std::nullopt;
    for (const auto& c : x) if (!finite(c)) return std::nullopt;
    std::vector<Complex> out(n);
    const double sign = inverse ? 1.0 : -1.0;
    for (std::size_t k = 0; k < n; ++k) {
        Complex sum{0, 0};
        for (std::size_t t = 0; t < n; ++t) {
            double ang = sign * 2.0 * kPi * double(k * t) / double(n);
            sum = sum + x[t] * Complex{std::cos(ang), std::sin(ang)};
        }
        if (inverse) { sum.re /= double(n); sum.im /= double(n); }
        out[k] = sum;
    }
    return out;
}

std::vector<double> magnitudes(const std::vector<Complex>& bins) {
    std::vector<double> out;
    out.reserve(bins.size());
    for (const auto& c : bins) out.push_back(c.magnitude());
    return out;
}
std::vector<double> phases(const std::vector<Complex>& bins) {
    std::vector<double> out;
    out.reserve(bins.size());
    for (const auto& c : bins) out.push_back(c.phase());
    return out;
}

std::optional<std::size_t> dominantBin(const std::vector<double>& mags, bool ignoreDc) {
    std::size_t start = ignoreDc ? 1 : 0;
    if (mags.size() <= start) return std::nullopt;
    std::size_t best = start;
    for (std::size_t i = start + 1; i < mags.size(); ++i)
        if (mags[i] > mags[best]) best = i;
    return best;
}

namespace {
std::size_t halfSize(const std::vector<double>& mags) {
    return mags.size() / 2 + 1; // bins 0..n/2 inclusive
}
} // namespace

double spectralCentroidHz(const std::vector<double>& mags, double sampleRate) {
    if (mags.size() < 2 || sampleRate <= 0) return 0;
    std::size_t half = std::min(halfSize(mags), mags.size());
    double num = 0, den = 0;
    double binHz = sampleRate / double(mags.size());
    for (std::size_t i = 0; i < half; ++i) {
        if (!std::isfinite(mags[i]) || mags[i] < 0) continue;
        num += double(i) * binHz * mags[i];
        den += mags[i];
    }
    return den > 0 ? num / den : 0;
}

double spectralRolloffHz(const std::vector<double>& mags, double sampleRate, double fraction) {
    if (mags.size() < 2 || sampleRate <= 0) return 0;
    fraction = std::clamp(fraction, 0.0, 1.0);
    std::size_t half = std::min(halfSize(mags), mags.size());
    double total = 0;
    for (std::size_t i = 0; i < half; ++i)
        if (std::isfinite(mags[i]) && mags[i] > 0) total += mags[i];
    if (total <= 0) return 0;
    double acc = 0, binHz = sampleRate / double(mags.size());
    for (std::size_t i = 0; i < half; ++i) {
        if (std::isfinite(mags[i]) && mags[i] > 0) acc += mags[i];
        if (acc >= fraction * total) return double(i) * binHz;
    }
    return double(half - 1) * binHz;
}

double spectralFlatness(const std::vector<double>& mags) {
    if (mags.empty()) return 0;
    double logSum = 0, sum = 0;
    std::size_t count = 0;
    for (double m : mags) {
        if (!std::isfinite(m) || m < 0) continue;
        logSum += std::log(m + 1e-12);
        sum += m;
        ++count;
    }
    if (count == 0 || sum <= 0) return 0;
    double geo = std::exp(logSum / double(count));
    double arith = sum / double(count);
    return std::clamp(geo / arith, 0.0, 1.0);
}

std::vector<double> windowCoefficients(WindowKind kind, std::size_t n) {
    std::vector<double> out(n, 1.0);
    if (n <= 1) return out;
    for (std::size_t i = 0; i < n; ++i) {
        double t = double(i) / double(n - 1);
        double c = std::cos(2.0 * kPi * t);
        switch (kind) {
            case WindowKind::Rectangular: out[i] = 1.0; break;
            case WindowKind::Hann: out[i] = 0.5 - 0.5 * c; break;
            case WindowKind::Hamming: out[i] = 0.54 - 0.46 * c; break;
            case WindowKind::Blackman:
                out[i] = 0.42 - 0.5 * c + 0.08 * std::cos(4.0 * kPi * t); break;
            case WindowKind::Bartlett: out[i] = 1.0 - std::abs(2.0 * t - 1.0); break;
        }
    }
    return out;
}

std::vector<double> applyWindow(const std::vector<double>& samples, WindowKind kind) {
    auto w = windowCoefficients(kind, samples.size());
    std::vector<double> out(samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i) out[i] = samples[i] * w[i];
    return out;
}

double windowCoherentGain(WindowKind kind, std::size_t n) {
    if (n == 0) return 0;
    auto w = windowCoefficients(kind, n);
    double sum = 0;
    for (double v : w) sum += v;
    return sum / double(n);
}

// ---- 2D ---------------------------------------------------------------------
Spectrum2D fft2Frame(const ledvideo::Frame& frame) {
    Spectrum2D spec;
    if (!frame.valid() || !isPowerOfTwo(std::size_t(frame.width())) ||
        !isPowerOfTwo(std::size_t(frame.height())))
        return spec;
    const int w = frame.width(), h = frame.height();
    std::vector<Complex> data(std::size_t(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            data[std::size_t(y) * w + x] = {frame.at(x, y)->luminance() * 255.0, 0};
    for (int y = 0; y < h; ++y) {
        std::vector<Complex> row(data.begin() + std::size_t(y) * w,
                                 data.begin() + std::size_t(y + 1) * w);
        auto done = fft(row);
        std::copy(done->begin(), done->end(), data.begin() + std::size_t(y) * w);
    }
    for (int x = 0; x < w; ++x) {
        std::vector<Complex> col(h);
        for (int y = 0; y < h; ++y) col[y] = data[std::size_t(y) * w + x];
        auto done = fft(col);
        for (int y = 0; y < h; ++y) data[std::size_t(y) * w + x] = (*done)[y];
    }
    spec.w = w; spec.h = h; spec.bins = std::move(data);
    return spec;
}

ledvideo::Frame spectrumToFrame(const Spectrum2D& spec) {
    if (!spec.valid() || !isPowerOfTwo(std::size_t(spec.w)) ||
        !isPowerOfTwo(std::size_t(spec.h)))
        return {};
    const int w = spec.w, h = spec.h;
    std::vector<Complex> data = spec.bins;
    for (int x = 0; x < w; ++x) {
        std::vector<Complex> col(h);
        for (int y = 0; y < h; ++y) col[y] = data[std::size_t(y) * w + x];
        auto done = fft(col, true);
        for (int y = 0; y < h; ++y) data[std::size_t(y) * w + x] = (*done)[y];
    }
    ledvideo::Frame out(w, h);
    for (int y = 0; y < h; ++y) {
        std::vector<Complex> row(data.begin() + std::size_t(y) * w,
                                 data.begin() + std::size_t(y + 1) * w);
        auto done = fft(row, true);
        for (int x = 0; x < w; ++x) {
            auto v = clampByte((*done)[x].re);
            out.set(x, y, {v, v, v, 255});
        }
    }
    return out;
}

Spectrum2D filterSpectrum(const Spectrum2D& spec, FilterMode mode,
                          double cutoff, double cutoff2) {
    if (!spec.valid() || !std::isfinite(cutoff) || !std::isfinite(cutoff2)) return {};
    Spectrum2D out = spec;
    double lo = std::clamp(std::min(cutoff, cutoff2), 0.0, 1.5);
    double hi = std::clamp(std::max(cutoff, cutoff2), 0.0, 1.5);
    for (int y = 0; y < spec.h; ++y)
        for (int x = 0; x < spec.w; ++x) {
            double r = radiusNorm(x, y, spec.w, spec.h);
            bool keep = false;
            switch (mode) {
                case FilterMode::LowPass: keep = r <= cutoff; break;
                case FilterMode::HighPass: keep = r >= cutoff; break;
                case FilterMode::BandPass: keep = r >= lo && r <= hi; break;
            }
            if (!keep) out.bins[std::size_t(y) * spec.w + x] = {0, 0};
        }
    return out;
}

ledvideo::Frame renderFrequencyFilter(const ledvideo::Frame& frame, FilterMode mode,
                                       double cutoff, double cutoff2) {
    auto spec = fft2Frame(frame);
    if (!spec.valid()) return {};
    return spectrumToFrame(filterSpectrum(spec, mode, cutoff, cutoff2));
}

std::vector<double> radialPowerProfile(const Spectrum2D& spec, int bins) {
    if (!spec.valid() || bins <= 0) return {};
    std::vector<double> sum(bins, 0), count(bins, 0);
    for (int y = 0; y < spec.h; ++y)
        for (int x = 0; x < spec.w; ++x) {
            double r = radiusNorm(x, y, spec.w, spec.h);
            int b = std::clamp(int(r * bins), 0, bins - 1);
            double m = spec.bins[std::size_t(y) * spec.w + x].magnitude();
            sum[b] += m * m;
            count[b] += 1;
        }
    std::vector<double> out(bins);
    for (int i = 0; i < bins; ++i) out[i] = count[i] > 0 ? sum[i] / count[i] : 0;
    return out;
}

double highFrequencyEnergyRatio(const Spectrum2D& spec, double cutoff) {
    if (!spec.valid()) return 0;
    double hi = 0, total = 0;
    for (int y = 0; y < spec.h; ++y)
        for (int x = 0; x < spec.w; ++x) {
            if (x == 0 && y == 0) continue; // exclude DC
            double m = spec.bins[std::size_t(y) * spec.w + x].magnitude();
            double p = m * m;
            total += p;
            if (radiusNorm(x, y, spec.w, spec.h) > cutoff) hi += p;
        }
    return total > 0 ? hi / total : 0;
}

// ---- DCT ----------------------------------------------------------------------
Block8 dct8x8(const Block8& block) {
    Block8 out{};
    for (int v = 0; v < 8; ++v)
        for (int u = 0; u < 8; ++u) {
            double sum = 0;
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x)
                    sum += block[y * 8 + x] *
                           std::cos((2 * x + 1) * u * kPi / 16.0) *
                           std::cos((2 * y + 1) * v * kPi / 16.0);
            double cu = u == 0 ? 1.0 / std::sqrt(2.0) : 1.0;
            double cv = v == 0 ? 1.0 / std::sqrt(2.0) : 1.0;
            out[v * 8 + u] = 0.25 * cu * cv * sum;
        }
    return out;
}

Block8 idct8x8(const Block8& coeffs) {
    Block8 out{};
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) {
            double sum = 0;
            for (int v = 0; v < 8; ++v)
                for (int u = 0; u < 8; ++u) {
                    double cu = u == 0 ? 1.0 / std::sqrt(2.0) : 1.0;
                    double cv = v == 0 ? 1.0 / std::sqrt(2.0) : 1.0;
                    sum += cu * cv * coeffs[v * 8 + u] *
                           std::cos((2 * x + 1) * u * kPi / 16.0) *
                           std::cos((2 * y + 1) * v * kPi / 16.0);
                }
            out[y * 8 + x] = 0.25 * sum;
        }
    return out;
}

std::array<int, 64> quantizationTable(int quality) {
    static const int base[64] = {
        16,11,10,16,24,40,51,61, 12,12,14,19,26,58,60,55,
        14,13,16,24,40,57,69,56, 14,17,22,29,51,87,80,62,
        18,22,37,56,68,109,103,77, 24,35,55,64,81,104,113,92,
        49,64,78,87,103,121,120,101, 72,92,95,98,112,100,103,99};
    quality = std::clamp(quality, 1, 100);
    double scale = quality < 50 ? 5000.0 / quality : 200.0 - 2.0 * quality;
    std::array<int, 64> out{};
    for (int i = 0; i < 64; ++i)
        out[i] = std::max(1, int(std::floor((base[i] * scale + 50.0) / 100.0)));
    return out;
}

std::array<int, 64> quantizeBlock(const Block8& coeffs, int quality) {
    auto table = quantizationTable(quality);
    std::array<int, 64> out{};
    for (int i = 0; i < 64; ++i)
        out[i] = std::isfinite(coeffs[i]) ? int(std::lround(coeffs[i] / table[i])) : 0;
    return out;
}

Block8 dequantizeBlock(const std::array<int, 64>& quantized, int quality) {
    auto table = quantizationTable(quality);
    Block8 out{};
    for (int i = 0; i < 64; ++i) out[i] = double(quantized[i]) * table[i];
    return out;
}

int nonZeroCoefficients(const Block8& coeffs, int quality) {
    auto q = quantizeBlock(coeffs, quality);
    int n = 0;
    for (int v : q) if (v != 0) ++n;
    return n;
}

// ---- Haar -----------------------------------------------------------------------
std::optional<HaarCoeffs> haarDecompose(const std::vector<double>& signal, int levels) {
    if (!isPowerOfTwo(signal.size())) return std::nullopt;
    for (double v : signal) if (!std::isfinite(v)) return std::nullopt;
    HaarCoeffs out;
    out.originalSize = signal.size();
    std::vector<double> cur = signal;
    const double inv = 1.0 / std::sqrt(2.0);
    int maxLevels = 0;
    for (std::size_t s = signal.size(); s > 1; s >>= 1) ++maxLevels;
    int want = levels <= 0 ? maxLevels : std::min(levels, maxLevels);
    for (int l = 0; l < want; ++l) {
        std::size_t half = cur.size() / 2;
        std::vector<double> approx(half), detail(half);
        for (std::size_t i = 0; i < half; ++i) {
            approx[i] = (cur[2 * i] + cur[2 * i + 1]) * inv;
            detail[i] = (cur[2 * i] - cur[2 * i + 1]) * inv;
        }
        out.details.push_back(std::move(detail));
        cur = std::move(approx);
    }
    out.approx = std::move(cur);
    return out;
}

std::optional<std::vector<double>> haarReconstruct(const HaarCoeffs& coeffs) {
    if (!coeffs.valid()) return std::nullopt;
    std::vector<double> cur = coeffs.approx;
    const double inv = 1.0 / std::sqrt(2.0);
    for (auto it = coeffs.details.rbegin(); it != coeffs.details.rend(); ++it) {
        if (it->size() != cur.size()) return std::nullopt;
        std::vector<double> next(cur.size() * 2);
        for (std::size_t i = 0; i < cur.size(); ++i) {
            next[2 * i] = (cur[i] + (*it)[i]) * inv;
            next[2 * i + 1] = (cur[i] - (*it)[i]) * inv;
        }
        cur = std::move(next);
    }
    if (cur.size() != coeffs.originalSize) return std::nullopt;
    return cur;
}

HaarCoeffs haarThreshold(const HaarCoeffs& coeffs, double threshold) {
    HaarCoeffs out = coeffs;
    if (!(threshold > 0)) return out;
    for (auto& level : out.details)
        for (double& v : level)
            if (std::abs(v) < threshold) v = 0;
    return out;
}

} // namespace lumen::media10
