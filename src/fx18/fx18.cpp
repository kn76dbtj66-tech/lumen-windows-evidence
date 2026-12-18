// LUMEN fx18 — robustness, failure & adaptive compensation (depth 18).
// See include/lumen/fx18/fx18.hpp. Deterministic, demo-safe, no output.
#include "lumen/fx18/fx18.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <numeric>
#include <set>

namespace lumen::fx18 {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kPi = 3.14159265358979323846;

bool finite(double v) noexcept { return std::isfinite(v); }
bool hasError18(const std::vector<Issue>& v) {
    return std::any_of(v.begin(), v.end(),
                       [](const Issue& i) { return i.error; });
}
double clamp01(double v) noexcept { return std::clamp(v, 0.0, 1.0); }


// Intensity attributes a fault can darken / compensation can boost.
constexpr std::array<AttributeId, 7> kIntensityAttrs = {
    attr::Dimmer, attr::Red, attr::Green, attr::Blue,
    attr::White,  attr::Amber, attr::Uv};

bool bakeShapeOk(const fx9::BakedShow9& b) noexcept {
    if (b.fixtureCount <= 0 || b.frameCount <= 0 || b.attributes.empty())
        return false;
    if (b.fixtureCount > kMaxFixtures18 || b.frameCount > kMaxFrames18)
        return false;
    return b.frames.size() ==
           static_cast<std::size_t>(b.frameCount) * b.cells();
}

std::size_t cellIndex(const fx9::BakedShow9& b, int frame, int fixture,
                      int col) noexcept {
    return (static_cast<std::size_t>(frame) * b.fixtureCount + fixture) *
               b.attributes.size() +
           static_cast<std::size_t>(col);
}

std::vector<int> intensityCols(const fx9::BakedShow9& b) {
    std::vector<int> cols;
    for (AttributeId a : kIntensityAttrs) {
        int c = b.attrColumn(a);
        if (c >= 0) cols.push_back(c);
    }
    return cols;
}

} // namespace

// ------------------------------------------------------------ randomness
std::uint64_t Rng18::nextU64() noexcept {
    std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}
double Rng18::uniform01() noexcept {
    return static_cast<double>(nextU64() >> 11) * (1.0 / 9007199254740992.0);
}
double Rng18::uniform(double lo, double hi) noexcept {
    if (!(hi > lo)) return lo;
    return lo + (hi - lo) * uniform01();
}
int Rng18::uniformInt(int lo, int hi) noexcept {
    if (hi <= lo) return lo;
    auto span = static_cast<std::uint64_t>(hi - lo + 1);
    return lo + static_cast<int>(nextU64() % span);
}
bool Rng18::bernoulli(double p) noexcept {
    if (p <= 0) return false;
    if (p >= 1) return true;
    return uniform01() < p;
}
double Rng18::gaussian(double mean, double sigma) noexcept {
    if (sigma <= 0) return mean;
    if (hasSpare_) {
        hasSpare_ = false;
        return mean + sigma * spare_;
    }
    double u1 = 1.0 - uniform01();  // (0,1]
    double u2 = uniform01();
    double r = std::sqrt(-2.0 * std::log(u1));
    double t = 2.0 * kPi * u2;
    spare_ = r * std::sin(t);
    hasSpare_ = true;
    return mean + sigma * r * std::cos(t);
}
double Rng18::exponential(double rate) noexcept {
    if (rate <= 0) return 0.0;
    return -std::log(1.0 - uniform01()) / rate;
}
int Rng18::poisson(double lambda) noexcept {
    if (lambda <= 0) return 0;
    if (lambda > 64.0) {  // normal approximation, documented in header
        double v = gaussian(lambda, std::sqrt(lambda));
        return std::max(0, static_cast<int>(std::llround(v)));
    }
    double limit = std::exp(-lambda);
    double prod = 1.0;
    int k = 0;
    do {
        ++k;
        prod *= uniform01();
    } while (prod > limit);
    return k - 1;
}
int Rng18::binomial(int n, double p) noexcept {
    if (n <= 0) return 0;
    int hits = 0;
    for (int i = 0; i < n; ++i) hits += bernoulli(p) ? 1 : 0;
    return hits;
}
std::vector<int> Rng18::sampleDistinct(int n, int k) {
    std::vector<int> out;
    if (n <= 0 || k <= 0) return out;
    k = std::min(k, n);
    std::vector<int> pool(static_cast<std::size_t>(n));
    std::iota(pool.begin(), pool.end(), 0);
    for (int i = 0; i < k; ++i) {
        int j = uniformInt(i, n - 1);
        std::swap(pool[static_cast<std::size_t>(i)],
                  pool[static_cast<std::size_t>(j)]);
        out.push_back(pool[static_cast<std::size_t>(i)]);
    }
    return out;
}
int Rng18::weightedChoice(std::span<const double> weights) noexcept {
    double total = 0;
    for (double w : weights) total += std::max(0.0, w);
    if (!(total > 0)) return -1;
    double draw = uniform01() * total;
    for (std::size_t i = 0; i < weights.size(); ++i) {
        draw -= std::max(0.0, weights[i]);
        if (draw < 0) return static_cast<int>(i);
    }
    return static_cast<int>(weights.size()) - 1;
}
void Rng18::shuffle(std::span<int> v) noexcept {
    for (std::size_t i = v.size(); i > 1; --i) {
        std::size_t j = static_cast<std::size_t>(
            uniformInt(0, static_cast<int>(i) - 1));
        std::swap(v[i - 1], v[j]);
    }
}

// ------------------------------------------------------------ statistics
double quantile18(std::span<const double> values, double q) {
    std::vector<double> v;
    v.reserve(values.size());
    for (double x : values)
        if (finite(x)) v.push_back(x);
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    q = clamp01(q);
    double pos = q * static_cast<double>(v.size() - 1);
    std::size_t lo = static_cast<std::size_t>(std::floor(pos));
    std::size_t hi = std::min(lo + 1, v.size() - 1);
    return v[lo] + (v[hi] - v[lo]) * (pos - static_cast<double>(lo));
}
Stats18 summarise18(std::span<const double> values) {
    Stats18 s;
    double sum = 0, sumSq = 0;
    s.min = std::numeric_limits<double>::infinity();
    s.max = -std::numeric_limits<double>::infinity();
    for (double x : values) {
        if (!finite(x)) continue;
        ++s.n;
        sum += x;
        sumSq += x * x;
        s.min = std::min(s.min, x);
        s.max = std::max(s.max, x);
    }
    if (s.n == 0) return Stats18{};
    s.mean = sum / s.n;
    s.var = std::max(0.0, sumSq / s.n - s.mean * s.mean);
    s.std = std::sqrt(s.var);
    s.p05 = quantile18(values, 0.05);
    s.median = quantile18(values, 0.5);
    s.p95 = quantile18(values, 0.95);
    return s;
}
double trimmedMean18(std::span<const double> values, double trimFraction01) {
    std::vector<double> v;
    for (double x : values)
        if (finite(x)) v.push_back(x);
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    double trim = std::clamp(trimFraction01, 0.0, 0.49);
    std::size_t cut = static_cast<std::size_t>(trim * v.size());
    double sum = 0;
    std::size_t count = 0;
    for (std::size_t i = cut; i + cut < v.size(); ++i) {
        sum += v[i];
        ++count;
    }
    return count ? sum / static_cast<double>(count) : v[v.size() / 2];
}
double mad18(std::span<const double> values) {
    double med = quantile18(values, 0.5);
    std::vector<double> dev;
    for (double x : values)
        if (finite(x)) dev.push_back(std::abs(x - med));
    return quantile18(dev, 0.5);
}
double correlation18(std::span<const double> a,
                     std::span<const double> b) noexcept {
    std::size_t n = std::min(a.size(), b.size());
    double sa = 0, sb = 0;
    int count = 0;
    for (std::size_t i = 0; i < n; ++i)
        if (finite(a[i]) && finite(b[i])) {
            sa += a[i];
            sb += b[i];
            ++count;
        }
    if (count < 2) return 0.0;
    double ma = sa / count, mb = sb / count;
    double cov = 0, va = 0, vb = 0;
    for (std::size_t i = 0; i < n; ++i)
        if (finite(a[i]) && finite(b[i])) {
            cov += (a[i] - ma) * (b[i] - mb);
            va += (a[i] - ma) * (a[i] - ma);
            vb += (b[i] - mb) * (b[i] - mb);
        }
    if (va <= 0 || vb <= 0) return 0.0;
    return std::clamp(cov / std::sqrt(va * vb), -1.0, 1.0);
}
namespace {
std::vector<double> ranksOf(std::span<const double> v) {
    std::vector<std::size_t> idx(v.size());
    std::iota(idx.begin(), idx.end(), std::size_t{0});
    std::sort(idx.begin(), idx.end(),
              [&](std::size_t i, std::size_t j) { return v[i] < v[j]; });
    std::vector<double> rank(v.size(), 0.0);
    for (std::size_t i = 0; i < idx.size();) {
        std::size_t j = i;
        while (j + 1 < idx.size() && v[idx[j + 1]] == v[idx[i]]) ++j;
        double avg = 0.5 * static_cast<double>(i + j) + 1.0;
        for (std::size_t t = i; t <= j; ++t) rank[idx[t]] = avg;
        i = j + 1;
    }
    return rank;
}
} // namespace
double spearman18(std::span<const double> a, std::span<const double> b) {
    std::size_t n = std::min(a.size(), b.size());
    std::vector<double> fa, fb;
    for (std::size_t i = 0; i < n; ++i)
        if (finite(a[i]) && finite(b[i])) {
            fa.push_back(a[i]);
            fb.push_back(b[i]);
        }
    if (fa.size() < 2) return 0.0;
    return correlation18(ranksOf(fa), ranksOf(fb));
}
double cvar18(std::span<const double> values, double alpha01,
              bool higherIsBetter) {
    std::vector<double> v;
    for (double x : values)
        if (finite(x)) v.push_back(x);
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    if (!higherIsBetter) std::reverse(v.begin(), v.end());
    double alpha = std::clamp(alpha01, 1e-9, 1.0);
    std::size_t k = std::max<std::size_t>(
        1, static_cast<std::size_t>(std::ceil(alpha * v.size())));
    double sum = 0;
    for (std::size_t i = 0; i < k; ++i) sum += v[i];
    return sum / static_cast<double>(k);
}
double robustScore18(std::span<const double> values, double lambda) noexcept {
    Stats18 s = summarise18(values);
    if (s.n == 0) return 0.0;
    return s.mean - std::max(0.0, lambda) * s.std;
}
RobustChoice18 chooseRobust(
    const std::vector<std::vector<double>>& candidates, double lambda) {
    RobustChoice18 out;
    double bestRobust = -std::numeric_limits<double>::infinity();
    double bestMean = bestRobust, bestWorst = bestRobust;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].empty()) continue;
        Stats18 s = summarise18(candidates[i]);
        if (s.n == 0) continue;
        double robust = s.mean - std::max(0.0, lambda) * s.std;
        if (robust > bestRobust) {
            bestRobust = robust;
            out.robustIndex = static_cast<int>(i);
            out.robustScore = robust;
        }
        if (s.mean > bestMean) {
            bestMean = s.mean;
            out.meanIndex = static_cast<int>(i);
        }
        if (s.min > bestWorst) {
            bestWorst = s.min;
            out.worstIndex = static_cast<int>(i);
        }
    }
    return out;
}

// ------------------------------------------------------------ fault model
std::string_view faultKindName(FaultKind18 k) noexcept {
    switch (k) {
        case FaultKind18::Dropout: return "dropout";
        case FaultKind18::Stuck: return "stuck";
        case FaultKind18::Dimmed: return "dimmed";
        case FaultKind18::Flicker: return "flicker";
        case FaultKind18::ColourShift: return "colour-shift";
        case FaultKind18::Lag: return "lag";
        case FaultKind18::Noise: return "noise";
    }
    return "dropout";
}
bool faultKindFromName(std::string_view name, FaultKind18& out) noexcept {
    for (int i = 0; i <= static_cast<int>(FaultKind18::Noise); ++i) {
        auto k = static_cast<FaultKind18>(i);
        if (faultKindName(k) == name) {
            out = k;
            return true;
        }
    }
    return false;
}
std::vector<Issue> validateFaultPlan(const FaultPlan18& plan,
                                     int fixtureCount, int frameCount) {
    std::vector<Issue> issues;
    if (plan.faults.size() > 100000)
        issues.push_back({true, "fault plan has too many faults"});
    for (const Fault18& f : plan.faults) {
        if (f.fixture < 0 ||
            (fixtureCount >= 0 && f.fixture >= fixtureCount))
            issues.push_back({true, "fault fixture out of range"});
        if (f.startFrame < 0 ||
            (frameCount >= 0 && f.startFrame >= frameCount))
            issues.push_back({true, "fault start frame out of range"});
        if (f.durationFrames == 0 || f.durationFrames < -1)
            issues.push_back({true, "fault duration must be -1 or > 0"});
        if (!finite(f.severity01) || f.severity01 < 0 || f.severity01 > 1)
            issues.push_back({true, "fault severity must be in [0,1]"});
        if (f.kind == FaultKind18::Lag && f.lagFrames <= 0)
            issues.push_back({true, "lag fault needs lagFrames > 0"});
        if (f.lagFrames < 0 || f.lagFrames > kMaxFrames18)
            issues.push_back({true, "lagFrames out of range"});
    }
    return issues;
}
bool faultActiveAt(const Fault18& f, int frame) noexcept {
    if (frame < f.startFrame) return false;
    return f.durationFrames < 0 || frame < f.startFrame + f.durationFrames;
}
namespace {
// Fault application core returning raw frames (no hash): the Monte-Carlo
// path runs this per trial and must not pay for hashing intermediates.
bool applyFaultsFrames(const fx9::BakedShow9& baked, const FaultPlan18& plan,
                       std::vector<double>& frames,
                       std::vector<Issue>& issues) {
    if (!bakeShapeOk(baked)) {
        issues.push_back({true, "bake shape invalid or empty"});
        return false;
    }
    issues = validateFaultPlan(plan, baked.fixtureCount, baked.frameCount);
    if (hasError18(issues)) return false;
    frames = baked.frames;  // faults read the original
    const std::vector<int> cols = intensityCols(baked);
    const int colR = baked.attrColumn(attr::Red);
    const int colG = baked.attrColumn(attr::Green);
    const int colB = baked.attrColumn(attr::Blue);
    const int nAttr = static_cast<int>(baked.attributes.size());
    for (const Fault18& f : plan.faults) {
        Rng18 rng(f.seed ^ (0xF17E5ULL * static_cast<std::uint64_t>(
                                f.fixture + 1)));
        for (int frame = 0; frame < baked.frameCount; ++frame) {
            if (!faultActiveAt(f, frame)) continue;
            std::size_t base = cellIndex(baked, frame, f.fixture, 0);
            switch (f.kind) {
                case FaultKind18::Dropout:
                    for (int c : cols)
                        if (finite(frames[base + c])) frames[base + c] = 0.0;
                    break;
                case FaultKind18::Dimmed:
                    for (int c : cols)
                        if (finite(frames[base + c]))
                            frames[base + c] =
                                clamp01(frames[base + c] *
                                        (1.0 - f.severity01));
                    break;
                case FaultKind18::Flicker:
                    if (rng.bernoulli(f.severity01))
                        for (int c : cols)
                            if (finite(frames[base + c]))
                                frames[base + c] = 0.0;
                    break;
                case FaultKind18::Noise:
                    for (int c : cols)
                        if (finite(frames[base + c]))
                            frames[base + c] = clamp01(
                                frames[base + c] +
                                rng.gaussian(0.0, 0.25 * f.severity01));
                    break;
                case FaultKind18::ColourShift:
                    if (colR >= 0 && colG >= 0 && colB >= 0 &&
                        finite(frames[base + colR]) &&
                        finite(frames[base + colG]) &&
                        finite(frames[base + colB])) {
                        double r = frames[base + colR];
                        double g = frames[base + colG];
                        double b = frames[base + colB];
                        double s = f.severity01;
                        frames[base + colR] = clamp01((1 - s) * r + s * g);
                        frames[base + colG] = clamp01((1 - s) * g + s * b);
                        frames[base + colB] = clamp01((1 - s) * b + s * r);
                    }
                    break;
                case FaultKind18::Stuck:
                case FaultKind18::Lag: {
                    int srcFrame = (f.kind == FaultKind18::Stuck)
                                       ? std::max(0, f.startFrame - 1)
                                       : std::max(0, frame - f.lagFrames);
                    std::size_t src = cellIndex(baked, srcFrame, f.fixture, 0);
                    for (int c = 0; c < nAttr; ++c)
                        if (finite(frames[base + c]) &&
                            finite(baked.frames[src + c]))
                            frames[base + c] = baked.frames[src + c];
                    break;
                }
            }
        }
    }
    return true;
}
} // namespace
BakeResult18 applyFaults(const fx9::BakedShow9& baked,
                         const FaultPlan18& plan) {
    BakeResult18 result;
    std::vector<double> frames;
    if (!applyFaultsFrames(baked, plan, frames, result.issues))
        return result;
    result.baked = fx9::makeBake(baked.fixtureCount, baked.attributes,
                                 baked.fps, std::move(frames));
    result.ok = true;
    return result;
}
FaultPlan18 randomFaultPlan(int fixtureCount, int frameCount,
                            double expectedFaults, std::uint64_t seed,
                            double dropoutShare01, double severityMin,
                            double severityMax) {
    FaultPlan18 plan;
    plan.name = "Random faults";
    if (fixtureCount <= 0 || frameCount <= 0) return plan;
    Rng18 rng(seed);
    int count = std::min(fixtureCount, rng.poisson(expectedFaults));
    std::vector<int> fixtures = rng.sampleDistinct(fixtureCount, count);
    static constexpr std::array<FaultKind18, 6> kOthers = {
        FaultKind18::Stuck, FaultKind18::Dimmed, FaultKind18::Flicker,
        FaultKind18::ColourShift, FaultKind18::Lag, FaultKind18::Noise};
    for (int fixture : fixtures) {
        Fault18 f;
        f.fixture = fixture;
        f.kind = rng.bernoulli(clamp01(dropoutShare01))
                     ? FaultKind18::Dropout
                     : kOthers[static_cast<std::size_t>(rng.uniformInt(0, 5))];
        f.startFrame = rng.uniformInt(0, std::max(0, frameCount / 2));
        f.durationFrames = -1;
        f.severity01 = rng.uniform(clamp01(severityMin),
                                   std::max(severityMin, severityMax));
        f.lagFrames = (f.kind == FaultKind18::Lag) ? rng.uniformInt(1, 15) : 0;
        f.seed = rng.nextU64();
        plan.faults.push_back(f);
    }
    return plan;
}

// ------------------------------------------------------ degradation metrics
BakeDistance18 bakeDistance(const fx9::BakedShow9& a,
                            const fx9::BakedShow9& b) {
    BakeDistance18 d;
    if (!bakeShapeOk(a) || !bakeShapeOk(b) ||
        a.fixtureCount != b.fixtureCount || a.frameCount != b.frameCount ||
        a.attributes != b.attributes)
        return d;
    d.comparable = true;
    const int nAttr = static_cast<int>(a.attributes.size());
    std::vector<double> attrSumSq(static_cast<std::size_t>(nAttr), 0.0);
    std::vector<long long> attrCount(static_cast<std::size_t>(nAttr), 0);
    double sumSq = 0, sumAbs = 0;
    const int dimCol = a.attrColumn(attr::Dimmer);
    double fluxA = 0, fluxB = 0;
    {
        const double* pa = a.frames.data();
        const double* pb = b.frames.data();
        const std::size_t total = a.frames.size();
        int c = 0;
        for (std::size_t idx = 0; idx < total; ++idx) {
            double va = pa[idx], vb = pb[idx];
            if (finite(va) && finite(vb)) {
                double diff = vb - va;
                sumSq += diff * diff;
                sumAbs += std::abs(diff);
                d.maxAbs = std::max(d.maxAbs, std::abs(diff));
                ++d.comparedCells;
                attrSumSq[static_cast<std::size_t>(c)] += diff * diff;
                ++attrCount[static_cast<std::size_t>(c)];
                if (c == dimCol) {
                    fluxA += va;
                    fluxB += vb;
                }
            }
            if (++c == nAttr) c = 0;
        }
    }
    if (d.comparedCells > 0) {
        d.rms = std::sqrt(sumSq / static_cast<double>(d.comparedCells));
        d.meanAbs = sumAbs / static_cast<double>(d.comparedCells);
    }
    d.fluxRatio = (fluxA > 1e-12) ? fluxB / fluxA : 1.0;
    for (int c = 0; c < nAttr; ++c)
        if (attrCount[static_cast<std::size_t>(c)] > 0)
            d.perAttrRms.push_back(
                {a.attributes[static_cast<std::size_t>(c)],
                 std::sqrt(attrSumSq[static_cast<std::size_t>(c)] /
                           static_cast<double>(
                               attrCount[static_cast<std::size_t>(c)]))});
    std::sort(d.perAttrRms.begin(), d.perAttrRms.end(),
              [](const auto& x, const auto& y) { return x.first < y.first; });
    return d;
}
double degradationScore01(double rms) noexcept {
    if (!(rms > 0)) return 0.0;
    return rms / (rms + 0.1);
}
bool fluxCentroid(const fx9::BakedShow9& baked, const Layout13& layout,
                  int frame, Vec3& out) noexcept {
    if (!bakeShapeOk(baked) ||
        static_cast<int>(layout.size()) != baked.fixtureCount ||
        frame < 0 || frame >= baked.frameCount)
        return false;
    int dimCol = baked.attrColumn(attr::Dimmer);
    if (dimCol < 0) return false;
    double w = 0;
    Vec3 acc{0, 0, 0};
    for (int fx = 0; fx < baked.fixtureCount; ++fx) {
        double v = baked.frames[cellIndex(baked, frame, fx, dimCol)];
        if (!finite(v) || v <= 0) continue;
        acc = acc + layout[static_cast<std::size_t>(fx)].pos * v;
        w += v;
    }
    if (w <= 1e-12) return false;
    out = acc * (1.0 / w);
    return true;
}
CentroidShift18 centroidShift(const fx9::BakedShow9& a,
                              const fx9::BakedShow9& b,
                              const Layout13& layout) {
    CentroidShift18 s;
    if (a.frameCount != b.frameCount) return s;
    double sum = 0;
    for (int frame = 0; frame < a.frameCount; ++frame) {
        Vec3 ca, cb;
        if (!fluxCentroid(a, layout, frame, ca) ||
            !fluxCentroid(b, layout, frame, cb))
            continue;
        double d = fx13::distance13(ca, cb);
        sum += d;
        s.maxShiftM = std::max(s.maxShiftM, d);
        ++s.framesCompared;
    }
    if (s.framesCompared > 0) s.meanShiftM = sum / s.framesCompared;
    return s;
}

// ------------------------------------------------------------ compensation
std::vector<Issue> validateCompensation(const CompensationConfig18& c) {
    std::vector<Issue> issues;
    if (c.neighbours < 1 || c.neighbours > 64)
        issues.push_back({true, "neighbours must be in [1,64]"});
    if (!finite(c.distancePower) || c.distancePower < 0 ||
        c.distancePower > 8)
        issues.push_back({true, "distancePower must be in [0,8]"});
    if (!finite(c.maxBoost01) || c.maxBoost01 < 0 || c.maxBoost01 > 1)
        issues.push_back({true, "maxBoost01 must be in [0,1]"});
    if (c.rampFrames < 0 || c.rampFrames > kMaxFrames18)
        issues.push_back({true, "rampFrames out of range"});
    return issues;
}
namespace {

// k nearest alive fixtures to `fixture`, nearest first.
std::vector<int> nearestAlive(const Layout13& layout,
                              const std::vector<char>& dead, int fixture,
                              int k) {
    std::vector<std::pair<double, int>> cand;
    for (std::size_t i = 0; i < layout.size(); ++i) {
        if (static_cast<int>(i) == fixture || dead[i]) continue;
        cand.push_back({fx13::distance13(layout[i].pos,
                                         layout[static_cast<std::size_t>(
                                             fixture)]
                                             .pos),
                        static_cast<int>(i)});
    }
    std::sort(cand.begin(), cand.end());
    if (static_cast<int>(cand.size()) > k) cand.resize(
        static_cast<std::size_t>(k));
    std::vector<int> out;
    for (auto& p : cand) out.push_back(p.second);
    return out;
}

// Water-filling allocation of `amount` across weights under caps,
// into caller buffers (no allocation in the per-frame hot path).
void allocateBoostsInto(double amount, std::span<const double> weights,
                        std::span<const double> caps,
                        std::span<double> boosts) {
    const std::size_t n = weights.size();
    std::array<char, 64> active{};
    for (std::size_t i = 0; i < n; ++i) {
        boosts[i] = 0.0;
        active[i] = 1;
    }
    double remaining = amount;
    for (std::size_t iter = 0; iter <= n; ++iter) {
        double wSum = 0;
        for (std::size_t i = 0; i < n; ++i)
            if (active[i]) wSum += weights[i];
        if (remaining <= 1e-15 || wSum <= 0) break;
        bool cappedAny = false;
        for (std::size_t i = 0; i < n; ++i) {
            if (!active[i]) continue;
            double share = remaining * weights[i] / wSum;
            double room = caps[i] - boosts[i];
            if (share >= room) {
                boosts[i] += room;
                remaining -= room;
                active[i] = 0;
                cappedAny = true;
            }
        }
        if (!cappedAny) {
            for (std::size_t i = 0; i < n; ++i)
                if (active[i]) boosts[i] += remaining * weights[i] / wSum;
            remaining = 0;
        }
    }
}
std::vector<double> allocateBoosts(double amount,
                                   const std::vector<double>& weights,
                                   const std::vector<double>& caps) {
    std::vector<double> boosts(weights.size(), 0.0);
    allocateBoostsInto(amount, weights, caps, boosts);
    return boosts;
}

struct CompAccum {
    double lost = 0, recovered = 0, maxBoost = 0;
};

// Redistribute dead fixtures' flux for every frame. `src` holds the
// original values, `target` is modified in place (dead already zeroed).
// deadPerFrame[frame] = {(fixture, ramp01)}.
void compensateFrames(const fx9::BakedShow9& src,
                      std::vector<double>& target, const Layout13& layout,
                      const std::vector<std::vector<std::pair<int, double>>>&
                          deadPerFrame,
                      const CompensationConfig18& cfg, CompAccum& accum) {
    const int dimCol = src.attrColumn(attr::Dimmer);
    if (dimCol < 0) return;
    const std::array<int, 3> rgbCols = {src.attrColumn(attr::Red),
                                        src.attrColumn(attr::Green),
                                        src.attrColumn(attr::Blue)};
    std::vector<double> boostedThisFrame(
        static_cast<std::size_t>(src.fixtureCount), 0.0);
    std::vector<int> touched;
    std::vector<char> deadMask(static_cast<std::size_t>(src.fixtureCount), 0);
    // Neighbour lists depend only on the frame's dead set: cache them so
    // a steady dropout does not re-sort the rig every frame.
    std::map<std::vector<int>, std::map<int, std::vector<int>>> nbrCache;
    std::array<double, 64> weights{}, caps{}, boosts{};
    std::array<int, 64> usable{};
    for (int frame = 0; frame < src.frameCount; ++frame) {
        const auto& deadList = deadPerFrame[static_cast<std::size_t>(frame)];
        if (deadList.empty()) continue;
        std::fill(deadMask.begin(), deadMask.end(), char{0});
        for (auto& [fx, ramp] : deadList) {
            (void)ramp;
            deadMask[static_cast<std::size_t>(fx)] = 1;
        }
        std::vector<int> deadKey;
        deadKey.reserve(deadList.size());
        for (auto& [fx, ramp] : deadList) {
            (void)ramp;
            deadKey.push_back(fx);
        }
        std::sort(deadKey.begin(), deadKey.end());
        auto& byDead = nbrCache[deadKey];
        touched.clear();
        for (auto& [deadFx, ramp] : deadList) {
            double lostDim =
                src.frames[cellIndex(src, frame, deadFx, dimCol)];
            if (!finite(lostDim) || lostDim <= 0) continue;
            accum.lost += lostDim;
            double amount = lostDim * clamp01(ramp);
            if (amount <= 0) continue;
            auto cached = byDead.find(deadFx);
            if (cached == byDead.end())
                cached = byDead.emplace(
                    deadFx,
                    nearestAlive(layout, deadMask, deadFx, cfg.neighbours)).first;
            const std::vector<int>& nbrs = cached->second;
            std::size_t nUsable = 0;
            for (int nb : nbrs) {
                double cur = target[cellIndex(src, frame, nb, dimCol)];
                if (!finite(cur)) continue;  // never drive an undriven cell
                double d = fx13::distance13(
                    layout[static_cast<std::size_t>(nb)].pos,
                    layout[static_cast<std::size_t>(deadFx)].pos);
                usable[nUsable] = nb;
                weights[nUsable] =
                    1.0 / std::pow(d + 0.05, cfg.distancePower);
                caps[nUsable] = std::min(
                    std::max(0.0, 1.0 - cur),
                    std::max(0.0, cfg.maxBoost01 -
                                      boostedThisFrame[static_cast<std::size_t>(nb)]));
                ++nUsable;
            }
            allocateBoostsInto(amount,
                               std::span<const double>(weights.data(), nUsable),
                               std::span<const double>(caps.data(), nUsable),
                               std::span<double>(boosts.data(), nUsable));
            std::array<double, 3> lostRgb = {0, 0, 0};
            for (int i = 0; i < 3; ++i)
                if (rgbCols[static_cast<std::size_t>(i)] >= 0) {
                    double v = src.frames[cellIndex(
                        src, frame, deadFx,
                        rgbCols[static_cast<std::size_t>(i)])];
                    lostRgb[static_cast<std::size_t>(i)] = finite(v) ? v : 0.0;
                }
            for (std::size_t i = 0; i < nUsable; ++i) {
                double boost = boosts[i];
                if (boost <= 0) continue;
                int nb = usable[i];
                std::size_t idx = cellIndex(src, frame, nb, dimCol);
                target[idx] = clamp01(target[idx] + boost);
                if (boostedThisFrame[static_cast<std::size_t>(nb)] == 0)
                    touched.push_back(nb);
                boostedThisFrame[static_cast<std::size_t>(nb)] += boost;
                accum.recovered += boost;
                accum.maxBoost = std::max(accum.maxBoost, boost);
                if (cfg.preserveColour && lostDim > 1e-12) {
                    double share = boost / lostDim;
                    for (int c = 0; c < 3; ++c) {
                        int col = rgbCols[static_cast<std::size_t>(c)];
                        if (col < 0) continue;
                        std::size_t cidx = cellIndex(src, frame, nb, col);
                        if (finite(target[cidx]))
                            target[cidx] = clamp01(
                                target[cidx] +
                                lostRgb[static_cast<std::size_t>(c)] * share);
                    }
                }
            }
        }
        for (int nb : touched)
            boostedThisFrame[static_cast<std::size_t>(nb)] = 0.0;
    }
}

void finishReport(CompensationReport18& report, const CompAccum& accum) {
    report.lostFlux = accum.lost;
    report.recoveredFlux = accum.recovered;
    report.recoveredFraction =
        accum.lost > 1e-12 ? std::clamp(accum.recovered / accum.lost, 0.0, 1.0)
                           : 1.0;
    report.maxBoostApplied = accum.maxBoost;
}

} // namespace

fx9::BakedShow9 compensateDropout(const fx9::BakedShow9& baked,
                                  const Layout13& layout,
                                  std::span<const int> dead,
                                  const CompensationConfig18& cfg,
                                  CompensationReport18* report) {
    CompensationReport18 local;
    if (report) *report = local;
    if (!bakeShapeOk(baked) ||
        static_cast<int>(layout.size()) != baked.fixtureCount ||
        hasError18(validateCompensation(cfg)))
        return baked;
    std::set<int> deadSet;
    for (int fx : dead)
        if (fx >= 0 && fx < baked.fixtureCount) deadSet.insert(fx);
    local.ok = true;
    local.deadCount = static_cast<int>(deadSet.size());
    if (deadSet.empty()) {
        if (report) *report = local;
        return baked;
    }
    // Zero the dead fixtures (intensity columns) in the target copy.
    std::vector<double> frames = baked.frames;
    const std::vector<int> cols = intensityCols(baked);
    for (int frame = 0; frame < baked.frameCount; ++frame)
        for (int fx : deadSet)
            for (int c : cols) {
                std::size_t idx = cellIndex(baked, frame, fx, c);
                if (finite(frames[idx])) frames[idx] = 0.0;
            }
    fx9::BakedShow9 zeroed;
    zeroed.fixtureCount = baked.fixtureCount;
    zeroed.attributes = baked.attributes;
    zeroed.fps = baked.fps;
    zeroed.frameCount = baked.frameCount;
    zeroed.frames = frames;
    std::vector<std::vector<std::pair<int, double>>> deadPerFrame(
        static_cast<std::size_t>(baked.frameCount));
    for (auto& list : deadPerFrame)
        for (int fx : deadSet) list.push_back({fx, 1.0});
    CompAccum accum;
    compensateFrames(baked, frames, layout, deadPerFrame, cfg, accum);
    fx9::BakedShow9 out = fx9::makeBake(baked.fixtureCount, baked.attributes,
                                        baked.fps, std::move(frames));
    finishReport(local, accum);
    CentroidShift18 before = centroidShift(baked, zeroed, layout);
    CentroidShift18 after = centroidShift(baked, out, layout);
    if (before.framesCompared > 0)
        local.centroidShiftBeforeM = before.meanShiftM;
    if (after.framesCompared > 0)
        local.centroidShiftAfterM = after.meanShiftM;
    if (report) *report = local;
    return out;
}

double recoveryRamp01(int framesSince, int rampFrames,
                      RampCurve18 curve) noexcept {
    if (rampFrames <= 0) return 1.0;
    if (framesSince <= 0) return 0.0;
    if (framesSince >= rampFrames) return 1.0;
    double x = static_cast<double>(framesSince) / rampFrames;
    switch (curve) {
        case RampCurve18::Linear: return x;
        case RampCurve18::Smooth: return x * x * (3.0 - 2.0 * x);
        case RampCurve18::Exponential:
            return (1.0 - std::exp(-3.0 * x)) / (1.0 - std::exp(-3.0));
    }
    return x;
}
std::string_view rampCurveName(RampCurve18 c) noexcept {
    switch (c) {
        case RampCurve18::Linear: return "linear";
        case RampCurve18::Smooth: return "smooth";
        case RampCurve18::Exponential: return "exponential";
    }
    return "smooth";
}
bool rampCurveFromName(std::string_view name, RampCurve18& out) noexcept {
    for (int i = 0; i <= static_cast<int>(RampCurve18::Exponential); ++i) {
        auto c = static_cast<RampCurve18>(i);
        if (rampCurveName(c) == name) {
            out = c;
            return true;
        }
    }
    return false;
}

namespace {
DegradedResult18 renderDegradedImpl(const fx9::BakedShow9& baked,
                                    const Layout13& layout,
                                    const FaultPlan18& plan,
                                    const CompensationConfig18& cfg,
                                    bool computeCentroid,
                                    bool computeHash = true) {
    DegradedResult18 result;
    std::vector<double> faultedFrames;
    if (!applyFaultsFrames(baked, plan, faultedFrames, result.issues))
        return result;
    if (static_cast<int>(layout.size()) != baked.fixtureCount) {
        result.issues.push_back({true, "layout size != fixture count"});
        return result;
    }
    auto cfgIssues = validateCompensation(cfg);
    if (hasError18(cfgIssues)) {
        result.issues.insert(result.issues.end(), cfgIssues.begin(),
                             cfgIssues.end());
        return result;
    }
    std::vector<std::vector<std::pair<int, double>>> deadPerFrame(
        static_cast<std::size_t>(baked.frameCount));
    std::set<int> everDead;
    for (const Fault18& f : plan.faults) {
        if (f.kind != FaultKind18::Dropout) continue;
        everDead.insert(f.fixture);
        for (int frame = 0; frame < baked.frameCount; ++frame) {
            if (!faultActiveAt(f, frame)) continue;
            double ramp = recoveryRamp01(frame - f.startFrame, cfg.rampFrames);
            auto& list = deadPerFrame[static_cast<std::size_t>(frame)];
            bool present = false;
            for (auto& [fx, r] : list)
                if (fx == f.fixture) {
                    r = std::max(r, ramp);
                    present = true;
                }
            if (!present) list.push_back({f.fixture, ramp});
        }
    }
    std::vector<double> frames = faultedFrames;
    CompAccum accum;
    compensateFrames(baked, frames, layout, deadPerFrame, cfg, accum);
    if (computeHash) {
        result.baked = fx9::makeBake(baked.fixtureCount, baked.attributes,
                                     baked.fps, std::move(frames));
    } else {
        // Monte-Carlo inner path: hashing 230k cells per trial would
        // dominate the audit; the caller only measures distance.
        result.baked.fixtureCount = baked.fixtureCount;
        result.baked.attributes = baked.attributes;
        result.baked.fps = baked.fps;
        result.baked.frameCount = baked.frameCount;
        result.baked.frames = std::move(frames);
    }
    result.compensation.ok = true;
    result.compensation.deadCount = static_cast<int>(everDead.size());
    finishReport(result.compensation, accum);
    if (computeCentroid) {
        fx9::BakedShow9 faulted;
        faulted.fixtureCount = baked.fixtureCount;
        faulted.attributes = baked.attributes;
        faulted.fps = baked.fps;
        faulted.frameCount = baked.frameCount;
        faulted.frames = std::move(faultedFrames);
        CentroidShift18 before = centroidShift(baked, faulted, layout);
        CentroidShift18 after = centroidShift(baked, result.baked, layout);
        if (before.framesCompared > 0)
            result.compensation.centroidShiftBeforeM = before.meanShiftM;
        if (after.framesCompared > 0)
            result.compensation.centroidShiftAfterM = after.meanShiftM;
    }
    result.ok = true;
    return result;
}
} // namespace
DegradedResult18 renderDegradedBake(const fx9::BakedShow9& baked,
                                    const Layout13& layout,
                                    const FaultPlan18& plan,
                                    const CompensationConfig18& cfg) {
    return renderDegradedImpl(baked, layout, plan, cfg, true);
}

// ------------------------------------------------------------ Monte Carlo
std::vector<Issue> validateMonteCarlo(const MonteCarloConfig18& c) {
    std::vector<Issue> issues;
    if (c.trials < 1 || c.trials > kMaxTrials18)
        issues.push_back({true, "trials must be in [1,512]"});
    if (!finite(c.faultProbPerFixture) || c.faultProbPerFixture < 0 ||
        c.faultProbPerFixture > 1)
        issues.push_back({true, "faultProbPerFixture must be in [0,1]"});
    if (!finite(c.dropoutShare01) || c.dropoutShare01 < 0 ||
        c.dropoutShare01 > 1)
        issues.push_back({true, "dropoutShare01 must be in [0,1]"});
    if (!finite(c.severityMin) || !finite(c.severityMax) ||
        c.severityMin < 0 || c.severityMax > 1 ||
        c.severityMin > c.severityMax)
        issues.push_back({true, "severity range invalid"});
    if (!finite(c.qualityRmsThreshold) || c.qualityRmsThreshold < 0)
        issues.push_back({true, "qualityRmsThreshold must be >= 0"});
    auto comp = validateCompensation(c.compensation);
    issues.insert(issues.end(), comp.begin(), comp.end());
    return issues;
}
MonteCarloReport18 runMonteCarlo(const fx9::BakedShow9& baked,
                                 const Layout13& layout,
                                 const MonteCarloConfig18& cfg) {
    MonteCarloReport18 report;
    if (!bakeShapeOk(baked)) return report;
    if (hasError18(validateMonteCarlo(cfg)))
        return report;
    if (cfg.compensate &&
        static_cast<int>(layout.size()) != baked.fixtureCount)
        return report;
    long long cells = static_cast<long long>(baked.frames.size());
    if (cells * cfg.trials > kMaxMonteCarloCells) return report;
    static constexpr std::array<FaultKind18, 6> kOthers = {
        FaultKind18::Stuck, FaultKind18::Dimmed, FaultKind18::Flicker,
        FaultKind18::ColourShift, FaultKind18::Lag, FaultKind18::Noise};
    std::vector<double> rmsVals, fluxVals, recVals;
    double faultySum = 0;
    int passes = 0;
    for (int trial = 0; trial < cfg.trials; ++trial) {
        Rng18 rng(cfg.seed +
                  0x9E3779B97F4A7C15ULL * static_cast<std::uint64_t>(trial + 1));
        FaultPlan18 plan;
        plan.name = "trial";
        bool anyDropout = false;
        for (int fx = 0; fx < baked.fixtureCount; ++fx) {
            if (!rng.bernoulli(cfg.faultProbPerFixture)) continue;
            Fault18 f;
            f.fixture = fx;
            f.kind = rng.bernoulli(cfg.dropoutShare01)
                         ? FaultKind18::Dropout
                         : kOthers[static_cast<std::size_t>(
                               rng.uniformInt(0, 5))];
            anyDropout = anyDropout || f.kind == FaultKind18::Dropout;
            f.startFrame =
                rng.uniformInt(0, std::max(0, baked.frameCount / 2));
            f.durationFrames = -1;
            f.severity01 = rng.uniform(cfg.severityMin, cfg.severityMax);
            f.lagFrames =
                (f.kind == FaultKind18::Lag) ? rng.uniformInt(1, 15) : 0;
            f.seed = rng.nextU64();
            plan.faults.push_back(f);
        }
        faultySum += static_cast<double>(plan.faults.size());
        fx9::BakedShow9 degraded;
        double recovered = anyDropout ? 0.0 : 1.0;
        if (cfg.compensate) {
            DegradedResult18 r = renderDegradedImpl(
                baked, layout, plan, cfg.compensation, false, false);
            if (!r.ok) return MonteCarloReport18{};
            degraded = std::move(r.baked);
            recovered = r.compensation.recoveredFraction;
        } else {
            std::vector<double> frames;
            std::vector<Issue> issues;
            if (!applyFaultsFrames(baked, plan, frames, issues))
                return MonteCarloReport18{};
            degraded.fixtureCount = baked.fixtureCount;
            degraded.attributes = baked.attributes;
            degraded.fps = baked.fps;
            degraded.frameCount = baked.frameCount;
            degraded.frames = std::move(frames);
        }
        BakeDistance18 d = bakeDistance(baked, degraded);
        rmsVals.push_back(d.rms);
        fluxVals.push_back(d.fluxRatio);
        recVals.push_back(recovered);
        if (d.rms <= cfg.qualityRmsThreshold) ++passes;
        if (d.rms > report.worstRms) {
            report.worstRms = d.rms;
            report.worstTrial = trial;
        }
    }
    report.ok = true;
    report.trials = cfg.trials;
    report.rms = summarise18(rmsVals);
    report.fluxRatio = summarise18(fluxVals);
    report.recoveredFraction = summarise18(recVals);
    report.passFraction =
        static_cast<double>(passes) / static_cast<double>(cfg.trials);
    report.meanFaultyFixtures = faultySum / cfg.trials;
    return report;
}

// ------------------------------------------------------------- criticality
std::vector<Criticality18> fixtureCriticality(
    const fx9::BakedShow9& baked, const Layout13& layout,
    const CompensationConfig18& cfg) {
    std::vector<Criticality18> out;
    if (!bakeShapeOk(baked)) return out;
    const bool canCompensate =
        static_cast<int>(layout.size()) == baked.fixtureCount &&
        !hasError18(validateCompensation(cfg));
    const std::vector<int> cols = intensityCols(baked);
    const int dimCol = baked.attrColumn(attr::Dimmer);
    long long compared = 0;
    for (double v : baked.frames)
        if (finite(v)) ++compared;
    if (compared == 0) return out;
    double totalFlux = 0;
    std::vector<double> fixtureFlux(
        static_cast<std::size_t>(baked.fixtureCount), 0.0);
    if (dimCol >= 0)
        for (int frame = 0; frame < baked.frameCount; ++frame)
            for (int fx = 0; fx < baked.fixtureCount; ++fx) {
                double v = baked.frames[cellIndex(baked, frame, fx, dimCol)];
                if (finite(v)) {
                    fixtureFlux[static_cast<std::size_t>(fx)] += v;
                    totalFlux += v;
                }
            }
    for (int fx = 0; fx < baked.fixtureCount; ++fx) {
        Criticality18 crit;
        crit.fixture = fx;
        crit.fluxShare01 =
            totalFlux > 1e-12
                ? fixtureFlux[static_cast<std::size_t>(fx)] / totalFlux
                : 0.0;
        double sumSq = 0;
        for (int frame = 0; frame < baked.frameCount; ++frame)
            for (int c : cols) {
                double v = baked.frames[cellIndex(baked, frame, fx, c)];
                if (finite(v)) sumSq += v * v;
            }
        crit.rmsNoComp =
            std::sqrt(sumSq / static_cast<double>(compared));
        crit.rmsComp = crit.rmsNoComp;
        crit.recoveredFraction = 0.0;
        if (canCompensate && dimCol >= 0) {
            // Exact compensated RMS via the allocation core, accumulating
            // only the cells that change (dead + neighbours).
            std::vector<char> deadMask(
                static_cast<std::size_t>(baked.fixtureCount), 0);
            deadMask[static_cast<std::size_t>(fx)] = 1;
            std::vector<int> nbrs =
                nearestAlive(layout, deadMask, fx, cfg.neighbours);
            const int colR = baked.attrColumn(attr::Red);
            const int colG = baked.attrColumn(attr::Green);
            const int colB = baked.attrColumn(attr::Blue);
            const std::array<int, 3> rgbCols = {colR, colG, colB};
            double compSumSq = sumSq;  // dead cells still fully lost
            double lost = 0, recovered = 0;
            for (int frame = 0; frame < baked.frameCount; ++frame) {
                double lostDim =
                    baked.frames[cellIndex(baked, frame, fx, dimCol)];
                if (!finite(lostDim) || lostDim <= 0) continue;
                lost += lostDim;
                std::vector<double> weights, caps;
                std::vector<int> usable;
                for (int nb : nbrs) {
                    double cur =
                        baked.frames[cellIndex(baked, frame, nb, dimCol)];
                    if (!finite(cur)) continue;
                    double d = fx13::distance13(
                        layout[static_cast<std::size_t>(nb)].pos,
                        layout[static_cast<std::size_t>(fx)].pos);
                    usable.push_back(nb);
                    weights.push_back(
                        1.0 / std::pow(d + 0.05, cfg.distancePower));
                    caps.push_back(std::min(std::max(0.0, 1.0 - cur),
                                            cfg.maxBoost01));
                }
                std::vector<double> boosts =
                    allocateBoosts(lostDim, weights, caps);
                for (std::size_t i = 0; i < usable.size(); ++i) {
                    double boost = boosts[i];
                    if (boost <= 0) continue;
                    recovered += boost;
                    compSumSq += boost * boost;
                    if (cfg.preserveColour) {
                        double share = boost / lostDim;
                        for (int c = 0; c < 3; ++c) {
                            int col = rgbCols[static_cast<std::size_t>(c)];
                            if (col < 0) continue;
                            double deadV =
                                baked.frames[cellIndex(baked, frame, fx, col)];
                            double nbV = baked.frames[cellIndex(
                                baked, frame, usable[i], col)];
                            if (!finite(deadV) || !finite(nbV)) continue;
                            double add = std::min(1.0, nbV + deadV * share) -
                                         nbV;
                            compSumSq += add * add;
                        }
                    }
                }
            }
            crit.rmsComp =
                std::sqrt(compSumSq / static_cast<double>(compared));
            crit.recoveredFraction =
                lost > 1e-12 ? std::clamp(recovered / lost, 0.0, 1.0) : 1.0;
        }
        out.push_back(crit);
    }
    std::sort(out.begin(), out.end(), [](const Criticality18& a,
                                         const Criticality18& b) {
        if (a.rmsNoComp != b.rmsNoComp) return a.rmsNoComp > b.rmsNoComp;
        return a.fixture < b.fixture;
    });
    return out;
}

// -------------------------------------------------------------- sensitivity
namespace {
bool rangesOk(std::span<const ParamRange18> ranges) noexcept {
    if (ranges.empty() || ranges.size() > 64) return false;
    for (const ParamRange18& r : ranges)
        if (!finite(r.lo) || !finite(r.hi) || !(r.hi > r.lo)) return false;
    return true;
}
std::vector<double> mapUnit(std::span<const double> unit,
                            std::span<const ParamRange18> ranges) {
    std::vector<double> x(unit.size());
    for (std::size_t i = 0; i < unit.size(); ++i)
        x[i] = ranges[i].lo + unit[i] * (ranges[i].hi - ranges[i].lo);
    return x;
}
} // namespace
std::vector<MorrisResult18> morrisScreening(
    const Objective18& objective, std::span<const ParamRange18> ranges,
    int trajectories, std::uint64_t seed) {
    std::vector<MorrisResult18> out;
    if (!objective || !rangesOk(ranges) || trajectories < 1 ||
        trajectories > 100000)
        return out;
    const std::size_t d = ranges.size();
    constexpr double kDelta = 2.0 / 3.0;  // 4 levels, Morris delta
    std::vector<std::vector<double>> effects(d);
    Rng18 rng(seed);
    for (int t = 0; t < trajectories; ++t) {
        std::vector<double> unit(d);
        for (std::size_t i = 0; i < d; ++i)
            unit[i] = rng.bernoulli(0.5) ? 0.0 : 1.0 / 3.0;
        std::vector<int> order(d);
        std::iota(order.begin(), order.end(), 0);
        rng.shuffle(order);
        double fPrev = objective(mapUnit(unit, ranges));
        for (int idx : order) {
            unit[static_cast<std::size_t>(idx)] += kDelta;
            double f = objective(mapUnit(unit, ranges));
            effects[static_cast<std::size_t>(idx)].push_back(
                (f - fPrev) / kDelta);
            fPrev = f;
        }
    }
    out.resize(d);
    for (std::size_t i = 0; i < d; ++i) {
        Stats18 s = summarise18(effects[i]);
        out[i].mu = s.mean;
        out[i].sigma = s.std;
        double absSum = 0;
        for (double e : effects[i]) absSum += std::abs(e);
        out[i].muStar =
            effects[i].empty()
                ? 0.0
                : absSum / static_cast<double>(effects[i].size());
    }
    return out;
}
std::vector<double> sobolFirstOrder(const Objective18& objective,
                                    std::span<const ParamRange18> ranges,
                                    int samples, std::uint64_t seed) {
    std::vector<double> out;
    if (!objective || !rangesOk(ranges) || samples < 16 || samples > 1000000)
        return out;
    const std::size_t d = ranges.size();
    Rng18 rng(seed);
    std::vector<std::vector<double>> a(static_cast<std::size_t>(samples),
                                       std::vector<double>(d));
    std::vector<std::vector<double>> b = a;
    for (int i = 0; i < samples; ++i)
        for (std::size_t j = 0; j < d; ++j) {
            a[static_cast<std::size_t>(i)][j] =
                rng.uniform(ranges[j].lo, ranges[j].hi);
            b[static_cast<std::size_t>(i)][j] =
                rng.uniform(ranges[j].lo, ranges[j].hi);
        }
    std::vector<double> fA(static_cast<std::size_t>(samples));
    std::vector<double> fB(static_cast<std::size_t>(samples));
    for (int i = 0; i < samples; ++i) {
        fA[static_cast<std::size_t>(i)] = objective(a[static_cast<std::size_t>(i)]);
        fB[static_cast<std::size_t>(i)] = objective(b[static_cast<std::size_t>(i)]);
    }
    std::vector<double> pooled = fA;
    pooled.insert(pooled.end(), fB.begin(), fB.end());
    double var = summarise18(pooled).var;
    out.assign(d, 0.0);
    if (!(var > 0)) return out;
    for (std::size_t j = 0; j < d; ++j) {
        double sumSq = 0;
        for (int i = 0; i < samples; ++i) {
            std::vector<double> c = a[static_cast<std::size_t>(i)];
            c[j] = b[static_cast<std::size_t>(i)][j];  // A_B^(j)
            double fc = objective(c);
            double diff = fB[static_cast<std::size_t>(i)] - fc;
            sumSq += diff * diff;
        }
        out[j] = 1.0 - (sumSq / (2.0 * samples)) / var;  // Jansen estimator
    }
    return out;
}

// ------------------------------------------------- redundancy & reliability
CoverageReport18 coverageAudit(const Layout13& layout,
                               std::span<const Vec3> targets, double radiusM,
                               std::span<const int> dead) {
    CoverageReport18 report;
    report.targets = static_cast<int>(targets.size());
    if (targets.empty() || !(radiusM >= 0)) return report;
    std::set<int> deadSet(dead.begin(), dead.end());
    double sum = 0;
    int atLeast1 = 0, atLeast2 = 0, atLeast3 = 0;
    report.minCoverage = std::numeric_limits<int>::max();
    for (std::size_t t = 0; t < targets.size(); ++t) {
        int count = 0;
        for (std::size_t i = 0; i < layout.size(); ++i) {
            if (deadSet.count(static_cast<int>(i))) continue;
            if (fx13::distance13(layout[i].pos, targets[t]) <= radiusM)
                ++count;
        }
        sum += count;
        atLeast1 += count >= 1 ? 1 : 0;
        atLeast2 += count >= 2 ? 1 : 0;
        atLeast3 += count >= 3 ? 1 : 0;
        if (count < report.minCoverage) {
            report.minCoverage = count;
            report.worstTarget = static_cast<int>(t);
        }
    }
    double n = static_cast<double>(targets.size());
    report.meanCoverage = sum / n;
    report.fracAtLeast1 = atLeast1 / n;
    report.fracAtLeast2 = atLeast2 / n;
    report.fracAtLeast3 = atLeast3 / n;
    return report;
}
SparePlan18 greedySparePlacement(const Layout13& layout,
                                 std::span<const Vec3> candidates,
                                 std::span<const Vec3> targets,
                                 double radiusM, int maxSpares,
                                 std::span<const int> dead) {
    SparePlan18 plan;
    if (targets.empty() || candidates.empty() || maxSpares <= 0 ||
        !(radiusM >= 0))
        return plan;
    std::set<int> deadSet(dead.begin(), dead.end());
    std::vector<char> covered(targets.size(), 0);
    auto markCovered = [&](Vec3 pos) {
        for (std::size_t t = 0; t < targets.size(); ++t)
            if (fx13::distance13(pos, targets[t]) <= radiusM) covered[t] = 1;
    };
    for (std::size_t i = 0; i < layout.size(); ++i)
        if (!deadSet.count(static_cast<int>(i))) markCovered(layout[i].pos);
    std::vector<char> used(candidates.size(), 0);
    for (int pick = 0; pick < maxSpares; ++pick) {
        int best = -1, bestGain = 0;
        for (std::size_t c = 0; c < candidates.size(); ++c) {
            if (used[c]) continue;
            int gain = 0;
            for (std::size_t t = 0; t < targets.size(); ++t)
                if (!covered[t] &&
                    fx13::distance13(candidates[c], targets[t]) <= radiusM)
                    ++gain;
            if (gain > bestGain) {
                bestGain = gain;
                best = static_cast<int>(c);
            }
        }
        if (best < 0) break;  // nothing left to gain
        used[static_cast<std::size_t>(best)] = 1;
        plan.chosen.push_back(best);
        markCovered(candidates[static_cast<std::size_t>(best)]);
        int coveredCount = 0;
        for (char c : covered) coveredCount += c ? 1 : 0;
        plan.coveredAfterEach.push_back(
            coveredCount / static_cast<double>(targets.size()));
    }
    return plan;
}
double seriesReliability(std::span<const double> p) noexcept {
    double r = 1.0;
    for (double v : p) r *= clamp01(v);
    return r;
}
double parallelReliability(std::span<const double> p) noexcept {
    double fail = 1.0;
    for (double v : p) fail *= 1.0 - clamp01(v);
    return 1.0 - fail;
}
double binomialPmf18(int n, int k, double p) noexcept {
    if (n < 0 || k < 0 || k > n) return 0.0;
    p = clamp01(p);
    if (p == 0) return k == 0 ? 1.0 : 0.0;
    if (p == 1) return k == n ? 1.0 : 0.0;
    double logPmf = std::lgamma(n + 1.0) - std::lgamma(k + 1.0) -
                    std::lgamma(n - k + 1.0) + k * std::log(p) +
                    (n - k) * std::log(1.0 - p);
    return std::exp(logPmf);
}
double kOutOfNReliability(int n, int k, double p) noexcept {
    if (n <= 0) return 0.0;
    if (k <= 0) return 1.0;
    if (k > n) return 0.0;
    double sum = 0;
    for (int i = k; i <= n; ++i) sum += binomialPmf18(n, i, p);
    return std::clamp(sum, 0.0, 1.0);
}
double availability18(double mtbfHours, double mttrHours) noexcept {
    if (!(mtbfHours > 0) || mttrHours < 0) return 0.0;
    return mtbfHours / (mtbfHours + mttrHours);
}
double failureProb18(double ratePerHour, double hours) noexcept {
    if (!(ratePerHour > 0) || !(hours > 0)) return 0.0;
    return 1.0 - std::exp(-ratePerHour * hours);
}

// ------------------------------------------------------- adaptive control
double FluxController18::step(double target, double measured,
                              double dtSec) noexcept {
    if (!finite(target) || !finite(measured)) return 1.0;
    double error = target - measured;
    double derivative = 0.0;
    if (hasPrev_ && dtSec > 0) derivative = (error - prevError_) / dtSec;
    double oldIntegral = integral_;
    if (dtSec > 0)
        integral_ = std::clamp(integral_ + error * dtSec, -integralLimit,
                               integralLimit);
    double out = 1.0 + kp * error + ki * integral_ + kd * derivative;
    double clamped = std::clamp(out, outMin, outMax);
    // Conditional integration: do not wind up while saturated in the
    // direction the error is pushing.
    if (clamped != out && ((out > outMax && error > 0) ||
                           (out < outMin && error < 0))) {
        integral_ = oldIntegral;
        out = 1.0 + kp * error + ki * integral_ + kd * derivative;
        clamped = std::clamp(out, outMin, outMax);
    }
    prevError_ = error;
    hasPrev_ = true;
    return clamped;
}
void FluxController18::reset() noexcept {
    integral_ = 0;
    prevError_ = 0;
    hasPrev_ = false;
}

// ---------------------------------------------------- degradation governor
std::string_view degradationLevelName(DegradationLevel18 l) noexcept {
    switch (l) {
        case DegradationLevel18::Full: return "full";
        case DegradationLevel18::Compensated: return "compensated";
        case DegradationLevel18::Reduced: return "reduced";
        case DegradationLevel18::Minimal: return "minimal";
        case DegradationLevel18::SafeBlackout: return "safe-blackout";
    }
    return "full";
}
bool degradationLevelFromName(std::string_view name,
                              DegradationLevel18& out) noexcept {
    for (int i = 0;
         i <= static_cast<int>(DegradationLevel18::SafeBlackout); ++i) {
        auto l = static_cast<DegradationLevel18>(i);
        if (degradationLevelName(l) == name) {
            out = l;
            return true;
        }
    }
    return false;
}
std::vector<Issue> validatePolicy(const DegradationPolicy18& p) {
    std::vector<Issue> issues;
    auto inRange = [](double v) { return finite(v) && v >= 0 && v <= 2; };
    if (!inRange(p.rmsCompensated) || !inRange(p.rmsReduced) ||
        !inRange(p.rmsMinimal) || !inRange(p.rmsBlackout) ||
        !(p.rmsCompensated < p.rmsReduced && p.rmsReduced < p.rmsMinimal &&
          p.rmsMinimal < p.rmsBlackout))
        issues.push_back({true, "policy RMS thresholds must increase"});
    auto frac = [](double v) { return finite(v) && v >= 0 && v <= 1; };
    if (!frac(p.deadFracReduced) || !frac(p.deadFracMinimal) ||
        !frac(p.deadFracBlackout) ||
        !(p.deadFracReduced < p.deadFracMinimal &&
          p.deadFracMinimal < p.deadFracBlackout))
        issues.push_back({true, "policy dead-fraction thresholds must increase"});
    return issues;
}
DegradationLevel18 assessDegradation(double rms, double deadFraction01,
                                     const DegradationPolicy18& policy) noexcept {
    DegradationLevel18 byRms = DegradationLevel18::Full;
    if (rms > policy.rmsBlackout) byRms = DegradationLevel18::SafeBlackout;
    else if (rms > policy.rmsMinimal) byRms = DegradationLevel18::Minimal;
    else if (rms > policy.rmsReduced) byRms = DegradationLevel18::Reduced;
    else if (rms > policy.rmsCompensated)
        byRms = DegradationLevel18::Compensated;
    DegradationLevel18 byDead = DegradationLevel18::Full;
    if (deadFraction01 > policy.deadFracBlackout)
        byDead = DegradationLevel18::SafeBlackout;
    else if (deadFraction01 > policy.deadFracMinimal)
        byDead = DegradationLevel18::Minimal;
    else if (deadFraction01 > policy.deadFracReduced)
        byDead = DegradationLevel18::Reduced;
    else if (deadFraction01 > 0) byDead = DegradationLevel18::Compensated;
    return static_cast<DegradationLevel18>(
        std::max(static_cast<int>(byRms), static_cast<int>(byDead)));
}
DegradationLevel18 DegradationGovernor18::update(
    double rms, double deadFraction01) noexcept {
    DegradationLevel18 assessed = assessDegradation(rms, deadFraction01,
                                                    policy);
    if (static_cast<int>(assessed) > static_cast<int>(level_)) {
        level_ = assessed;  // downgrade immediately
        betterStreak_ = 0;
        ++transitions_;
    } else if (static_cast<int>(assessed) < static_cast<int>(level_)) {
        if (++betterStreak_ >= std::max(1, holdFrames)) {
            level_ = static_cast<DegradationLevel18>(
                static_cast<int>(level_) - 1);  // climb one level at a time
            betterStreak_ = 0;
            ++transitions_;
        }
    } else {
        betterStreak_ = 0;
    }
    return level_;
}
void DegradationGovernor18::reset() noexcept {
    level_ = DegradationLevel18::Full;
    betterStreak_ = 0;
    transitions_ = 0;
}

// ------------------------------------------------------- presets/text/AI
std::vector<RobustnessConfig18> robustnessPresets() {
    std::vector<RobustnessConfig18> out;
    {
        RobustnessConfig18 c;
        c.name = "Club One Dead";
        c.monteCarlo.faultProbPerFixture = 0.03;
        c.monteCarlo.dropoutShare01 = 0.8;
        c.monteCarlo.compensation.neighbours = 4;
        c.monteCarlo.compensation.rampFrames = 15;
        out.push_back(c);
    }
    {
        RobustnessConfig18 c;
        c.name = "Arena N-1";
        c.monteCarlo.trials = 128;
        c.monteCarlo.faultProbPerFixture = 0.02;
        c.monteCarlo.dropoutShare01 = 0.7;
        c.monteCarlo.compensation.neighbours = 6;
        c.monteCarlo.compensation.rampFrames = 30;
        c.monteCarlo.qualityRmsThreshold = 0.04;
        out.push_back(c);
    }
    {
        RobustnessConfig18 c;
        c.name = "Broadcast Strict";
        c.monteCarlo.trials = 256;
        c.monteCarlo.faultProbPerFixture = 0.01;
        c.monteCarlo.dropoutShare01 = 0.5;
        c.monteCarlo.severityMin = 0.3;
        c.monteCarlo.compensation.neighbours = 8;
        c.monteCarlo.compensation.maxBoost01 = 0.5;
        c.monteCarlo.compensation.rampFrames = 60;
        c.monteCarlo.qualityRmsThreshold = 0.02;
        c.policy.rmsReduced = 0.03;
        c.policy.rmsMinimal = 0.08;
        out.push_back(c);
    }
    {
        RobustnessConfig18 c;
        c.name = "Theatre Gentle";
        c.monteCarlo.faultProbPerFixture = 0.015;
        c.monteCarlo.dropoutShare01 = 0.6;
        c.monteCarlo.compensation.neighbours = 4;
        c.monteCarlo.compensation.maxBoost01 = 0.35;
        c.monteCarlo.compensation.rampFrames = 90;
        c.policy.rmsBlackout = 0.5;
        out.push_back(c);
    }
    {
        RobustnessConfig18 c;
        c.name = "Festival Rough";
        c.monteCarlo.trials = 128;
        c.monteCarlo.faultProbPerFixture = 0.08;
        c.monteCarlo.dropoutShare01 = 0.7;
        c.monteCarlo.severityMin = 0.7;
        c.monteCarlo.compensation.neighbours = 6;
        c.monteCarlo.compensation.rampFrames = 10;
        c.monteCarlo.qualityRmsThreshold = 0.08;
        c.policy.deadFracReduced = 0.25;
        c.policy.deadFracMinimal = 0.55;
        out.push_back(c);
    }
    return out;
}
bool robustnessPresetByName(std::string_view name, RobustnessConfig18& out) {
    for (const RobustnessConfig18& c : robustnessPresets())
        if (c.name == name) {
            out = c;
            return true;
        }
    return false;
}
namespace {
std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
bool parseDouble(std::string_view s, double& out) {
    if (s.empty()) return false;
    std::string str(s);
    char* end = nullptr;
    out = std::strtod(str.c_str(), &end);
    return end != str.c_str() && *end == '\0' && finite(out);
}
bool parseLong(std::string_view s, long long& out) {
    if (s.empty()) return false;
    std::string str(s);
    char* end = nullptr;
    out = std::strtoll(str.c_str(), &end, 10);
    return end != str.c_str() && *end == '\0';
}
bool parseU64(std::string_view s, std::uint64_t& out) {
    long long v = 0;
    if (!parseLong(s, v) || v < 0) return false;
    out = static_cast<std::uint64_t>(v);
    return true;
}
std::vector<std::string_view> splitLines(std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) {
            lines.push_back(text.substr(pos));
            break;
        }
        lines.push_back(text.substr(pos, nl - pos));
        pos = nl + 1;
    }
    for (auto& line : lines)
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    return lines;
}
void addIssue(std::vector<Issue>* issues, const std::string& msg) {
    if (issues) issues->push_back({true, msg});
}
} // namespace
std::string robustnessToText(const RobustnessConfig18& c) {
    const MonteCarloConfig18& m = c.monteCarlo;
    const CompensationConfig18& k = m.compensation;
    const DegradationPolicy18& p = c.policy;
    std::string s = "lumen-fx18-robustness 1\n";
    s += "name=" + c.name + "\n";
    s += "trials=" + std::to_string(m.trials) + "\n";
    s += "seed=" + std::to_string(m.seed) + "\n";
    s += "faultProb=" + num(m.faultProbPerFixture) + "\n";
    s += "dropoutShare=" + num(m.dropoutShare01) + "\n";
    s += "severityMin=" + num(m.severityMin) + "\n";
    s += "severityMax=" + num(m.severityMax) + "\n";
    s += std::string("compensate=") + (m.compensate ? "1" : "0") + "\n";
    s += "neighbours=" + std::to_string(k.neighbours) + "\n";
    s += "distancePower=" + num(k.distancePower) + "\n";
    s += "maxBoost=" + num(k.maxBoost01) + "\n";
    s += std::string("preserveColour=") + (k.preserveColour ? "1" : "0") +
         "\n";
    s += "rampFrames=" + std::to_string(k.rampFrames) + "\n";
    s += "qualityRmsThreshold=" + num(m.qualityRmsThreshold) + "\n";
    s += "policyRms=" + num(p.rmsCompensated) + "," + num(p.rmsReduced) +
         "," + num(p.rmsMinimal) + "," + num(p.rmsBlackout) + "\n";
    s += "policyDead=" + num(p.deadFracReduced) + "," +
         num(p.deadFracMinimal) + "," + num(p.deadFracBlackout) + "\n";
    return s;
}
bool robustnessFromText(std::string_view text, RobustnessConfig18& out,
                        std::vector<Issue>* issues) {
    std::vector<std::string_view> lines = splitLines(text);
    if (lines.empty() || lines[0] != "lumen-fx18-robustness 1") {
        addIssue(issues, "missing lumen-fx18-robustness header");
        return false;
    }
    RobustnessConfig18 c;
    bool haveName = false;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        std::string_view line = lines[i];
        if (line.empty()) continue;
        std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            addIssue(issues, "malformed line (no '=')");
            return false;
        }
        std::string_view key = line.substr(0, eq);
        std::string_view val = line.substr(eq + 1);
        long long iv = 0;
        double dv = 0;
        auto needInt = [&](int& dst) {
            if (!parseLong(val, iv)) return false;
            dst = static_cast<int>(iv);
            return true;
        };
        auto needDouble = [&](double& dst) {
            if (!parseDouble(val, dv)) return false;
            dst = dv;
            return true;
        };
        auto needBool = [&](bool& dst) {
            if (val == "1") dst = true;
            else if (val == "0") dst = false;
            else return false;
            return true;
        };
        bool ok = true;
        if (key == "name") {
            c.name = std::string(val);
            haveName = true;
        } else if (key == "trials") ok = needInt(c.monteCarlo.trials);
        else if (key == "seed") ok = parseU64(val, c.monteCarlo.seed);
        else if (key == "faultProb")
            ok = needDouble(c.monteCarlo.faultProbPerFixture);
        else if (key == "dropoutShare")
            ok = needDouble(c.monteCarlo.dropoutShare01);
        else if (key == "severityMin")
            ok = needDouble(c.monteCarlo.severityMin);
        else if (key == "severityMax")
            ok = needDouble(c.monteCarlo.severityMax);
        else if (key == "compensate") ok = needBool(c.monteCarlo.compensate);
        else if (key == "neighbours")
            ok = needInt(c.monteCarlo.compensation.neighbours);
        else if (key == "distancePower")
            ok = needDouble(c.monteCarlo.compensation.distancePower);
        else if (key == "maxBoost")
            ok = needDouble(c.monteCarlo.compensation.maxBoost01);
        else if (key == "preserveColour")
            ok = needBool(c.monteCarlo.compensation.preserveColour);
        else if (key == "rampFrames")
            ok = needInt(c.monteCarlo.compensation.rampFrames);
        else if (key == "qualityRmsThreshold")
            ok = needDouble(c.monteCarlo.qualityRmsThreshold);
        else if (key == "policyRms" || key == "policyDead") {
            std::vector<double> parts;
            std::size_t pos = 0;
            while (pos <= val.size()) {
                std::size_t comma = val.find(',', pos);
                std::string_view piece =
                    val.substr(pos, comma == std::string_view::npos
                                        ? std::string_view::npos
                                        : comma - pos);
                double pv = 0;
                if (!parseDouble(piece, pv)) {
                    ok = false;
                    break;
                }
                parts.push_back(pv);
                if (comma == std::string_view::npos) break;
                pos = comma + 1;
            }
            if (ok && key == "policyRms" && parts.size() == 4) {
                c.policy.rmsCompensated = parts[0];
                c.policy.rmsReduced = parts[1];
                c.policy.rmsMinimal = parts[2];
                c.policy.rmsBlackout = parts[3];
            } else if (ok && key == "policyDead" && parts.size() == 3) {
                c.policy.deadFracReduced = parts[0];
                c.policy.deadFracMinimal = parts[1];
                c.policy.deadFracBlackout = parts[2];
            } else {
                ok = false;
            }
        } else {
            addIssue(issues, "unknown key: " + std::string(key));
            return false;
        }
        if (!ok) {
            addIssue(issues, "bad value for key: " + std::string(key));
            return false;
        }
    }
    if (!haveName) {
        addIssue(issues, "missing name");
        return false;
    }
    auto mcIssues = validateMonteCarlo(c.monteCarlo);
    auto polIssues = validatePolicy(c.policy);
    if (hasError18(mcIssues) || hasError18(polIssues)) {
        addIssue(issues, "config failed validation");
        return false;
    }
    out = c;
    return true;
}
std::string faultPlanToText(const FaultPlan18& plan) {
    std::string s = "lumen-fx18-faultplan 1\n";
    s += "name=" + plan.name + "\n";
    for (const Fault18& f : plan.faults) {
        s += "fault " + std::to_string(f.fixture) + " " +
             std::string(faultKindName(f.kind)) + " " +
             std::to_string(f.startFrame) + " " +
             std::to_string(f.durationFrames) + " " + num(f.severity01) +
             " " + std::to_string(f.lagFrames) + " " +
             std::to_string(f.seed) + "\n";
    }
    return s;
}
bool faultPlanFromText(std::string_view text, FaultPlan18& out,
                       std::vector<Issue>* issues) {
    std::vector<std::string_view> lines = splitLines(text);
    if (lines.empty() || lines[0] != "lumen-fx18-faultplan 1") {
        addIssue(issues, "missing lumen-fx18-faultplan header");
        return false;
    }
    FaultPlan18 plan;
    bool haveName = false;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        std::string_view line = lines[i];
        if (line.empty()) continue;
        if (line.starts_with("name=")) {
            plan.name = std::string(line.substr(5));
            haveName = true;
            continue;
        }
        // fault <fixture> <kind> <start> <duration> <severity> <lag> <seed>
        std::vector<std::string_view> tok;
        std::size_t pos = 0;
        while (pos < line.size()) {
            std::size_t sp = line.find(' ', pos);
            if (sp == std::string_view::npos) {
                tok.push_back(line.substr(pos));
                break;
            }
            if (sp > pos) tok.push_back(line.substr(pos, sp - pos));
            pos = sp + 1;
        }
        long long fixture = 0, start = 0, duration = 0, lag = 0;
        double severity = 0;
        std::uint64_t seed = 0;
        FaultKind18 kind;
        if (tok.size() != 8 || tok[0] != "fault" ||
            !parseLong(tok[1], fixture) ||
            !faultKindFromName(tok[2], kind) || !parseLong(tok[3], start) ||
            !parseLong(tok[4], duration) || !parseDouble(tok[5], severity) ||
            !parseLong(tok[6], lag) || !parseU64(tok[7], seed)) {
            addIssue(issues, "malformed fault line");
            return false;
        }
        Fault18 f;
        f.fixture = static_cast<int>(fixture);
        f.kind = kind;
        f.startFrame = static_cast<int>(start);
        f.durationFrames = static_cast<int>(duration);
        f.severity01 = severity;
        f.lagFrames = static_cast<int>(lag);
        f.seed = seed;
        plan.faults.push_back(f);
    }
    if (!haveName) {
        addIssue(issues, "missing name");
        return false;
    }
    auto planIssues = validateFaultPlan(plan);
    if (hasError18(planIssues)) {
        addIssue(issues, "fault plan failed validation");
        return false;
    }
    out = plan;
    return true;
}
RobustnessSuggestion18 suggestRobustness(std::string_view intent,
                                         int fixtureCount,
                                         const fx2::TeachLog* teach) {
    std::string text(intent);
    for (char& ch : text)
        ch = static_cast<char>(
            std::tolower(static_cast<unsigned char>(ch)));
    auto has = [&](std::string_view word) {
        return text.find(word) != std::string::npos;
    };
    RobustnessSuggestion18 s;
    double base = 0.55;
    if (has("broadcast") || has("tv") || has("televis") || has("diretta") ||
        has("camera")) {
        s.presetName = "Broadcast Strict";
        s.rationale = "broadcast/camera intent: strict quality gate, gentle "
                      "capped compensation, long ramp";
        base = 0.8;
    } else if (has("festival") || has("outdoor") || has("aperto") ||
               has("rough") || has("pioggia") || has("rain")) {
        s.presetName = "Festival Rough";
        s.rationale = "festival/outdoor intent: high assumed fault rate, "
                      "tolerant degradation ladder";
        base = 0.8;
    } else if (has("arena") || has("stadio") || has("stadium") ||
               has("tour") || has("touring")) {
        s.presetName = "Arena N-1";
        s.rationale = "arena/touring intent: N-1 redundancy audit over many "
                      "trials";
        base = 0.8;
    } else if (has("teatro") || has("theatre") || has("theater") ||
               has("museo") || has("museum") || has("gentle") ||
               has("delicato")) {
        s.presetName = "Theatre Gentle";
        s.rationale = "theatre intent: small capped boosts and a slow "
                      "compensation ramp so nothing pops";
        base = 0.8;
    } else if (has("club") || has("discoteca") || has("dj")) {
        s.presetName = "Club One Dead";
        s.rationale = "club intent: assume one fixture dies, compensate "
                      "from four neighbours";
        base = 0.8;
    } else if (fixtureCount >= 256) {
        s.presetName = "Arena N-1";
        s.rationale = "large rig: default to the N-1 arena audit";
    } else {
        s.presetName = "Club One Dead";
        s.rationale = "no specific intent: default one-dead club audit";
    }
    (void)robustnessPresetByName(s.presetName, s.config);
    if (fixtureCount > 0 && fixtureCount < 16)
        s.rationale += "; small rig, each fixture is critical";
    double bias = teach ? teach->bias() : 0.0;
    s.confidence = std::clamp(base + bias, 0.05, 0.95);
    return s;
}
std::string explainMonteCarlo(const MonteCarloReport18& r) {
    if (!r.ok) return "Monte-Carlo audit did not run (invalid input).";
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "Monte-Carlo: %d trials, mean %.2f faulty fixtures; "
                  "degradation RMS mean %.4f p95 %.4f worst %.4f (trial "
                  "%d); flux ratio mean %.3f; recovered fraction mean "
                  "%.3f; pass fraction %.1f%%.",
                  r.trials, r.meanFaultyFixtures, r.rms.mean, r.rms.p95,
                  r.worstRms, r.worstTrial, r.fluxRatio.mean,
                  r.recoveredFraction.mean, 100.0 * r.passFraction);
    return buf;
}
std::string explainCriticality(std::span<const Criticality18> ranked,
                               int topN) {
    if (ranked.empty()) return "No criticality data.";
    std::string s = "Most critical fixtures (leave-one-out):";
    int n = std::min(topN, static_cast<int>(ranked.size()));
    for (int i = 0; i < n; ++i) {
        const Criticality18& c = ranked[static_cast<std::size_t>(i)];
        char buf[192];
        std::snprintf(buf, sizeof buf,
                      " #%d fixture %d (flux share %.1f%%, RMS %.4f, "
                      "recovered %.0f%%);",
                      i + 1, c.fixture, 100.0 * c.fluxShare01, c.rmsNoComp,
                      100.0 * c.recoveredFraction);
        s += buf;
    }
    return s;
}
std::string explainCoverage(const CoverageReport18& r) {
    char buf[384];
    std::snprintf(buf, sizeof buf,
                  "Coverage over %d targets: mean %.2f fixtures/target, "
                  "min %d (target %d); >=1: %.1f%%, >=2: %.1f%%, >=3: "
                  "%.1f%%.",
                  r.targets, r.meanCoverage, r.minCoverage, r.worstTarget,
                  100.0 * r.fracAtLeast1, 100.0 * r.fracAtLeast2,
                  100.0 * r.fracAtLeast3);
    return buf;
}
std::string explainDegradation(DegradationLevel18 level, double rms,
                               double deadFraction01) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "Degradation level %s at RMS %.4f with %.1f%% fixtures "
                  "dead (score %.2f).",
                  std::string(degradationLevelName(level)).c_str(), rms,
                  100.0 * deadFraction01, degradationScore01(rms));
    return buf;
}

} // namespace lumen::fx18
