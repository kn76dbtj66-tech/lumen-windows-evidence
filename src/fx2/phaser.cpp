// LUMEN fx2 deep phaser — implementation. See phaser.hpp for the contract.
#include "lumen/fx2/phaser.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numeric>

namespace lumen::fx2 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) noexcept { return std::clamp(v, 0.0, 1.0); }
double clampd(double v, double lo, double hi) noexcept { return std::clamp(v, lo, hi); }

// Deterministic hash -> [0,1). SplitMix64 finalizer.
double hash01(std::uint64_t x) noexcept {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    x ^= x >> 31;
    return static_cast<double>(x >> 11) * (1.0 / 9007199254740992.0);
}
std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}
} // namespace

std::string_view attributeName(AttributeId id) noexcept {
    switch (id) {
    case attr::Dimmer: return "DIMMER"; case attr::Pan: return "PAN";
    case attr::Tilt: return "TILT"; case attr::Red: return "RED";
    case attr::Green: return "GREEN"; case attr::Blue: return "BLUE";
    case attr::White: return "WHITE"; case attr::Amber: return "AMBER";
    case attr::Uv: return "UV"; case attr::Zoom: return "ZOOM";
    case attr::Focus: return "FOCUS"; case attr::Iris: return "IRIS";
    case attr::Frost: return "FROST"; case attr::Strobe: return "STROBE";
    case attr::Gobo: return "GOBO"; case attr::ColorWheel: return "COLORWHEEL";
    case attr::Cto: return "CTO"; default: return "CUSTOM";
    }
}

double wrapPhase(double p) noexcept {
    double r = p - std::floor(p);
    return r >= 1.0 ? 0.0 : r;
}

// ------------------------------------------------------------ waveform curve
void WaveformCurve::setPoints(std::vector<CurvePoint> pts) {
    for (auto& p : pts) { p.x = clamp01(p.x); p.y = clamp01(p.y); }
    std::stable_sort(pts.begin(), pts.end(),
                     [](const CurvePoint& a, const CurvePoint& b) { return a.x < b.x; });
    points_ = std::move(pts);
}
std::size_t WaveformCurve::addPoint(double x, double y, Interp interp) {
    CurvePoint p; p.x = clamp01(x); p.y = clamp01(y); p.interp = interp;
    auto it = std::upper_bound(points_.begin(), points_.end(), p.x,
                               [](double v, const CurvePoint& q) { return v < q.x; });
    auto pos = points_.insert(it, p);
    return static_cast<std::size_t>(pos - points_.begin());
}
bool WaveformCurve::movePoint(std::size_t i, double x, double y) {
    if (i >= points_.size()) return false;
    CurvePoint p = points_[i];
    p.x = clamp01(x); p.y = clamp01(y);
    points_.erase(points_.begin() + static_cast<std::ptrdiff_t>(i));
    auto it = std::upper_bound(points_.begin(), points_.end(), p.x,
                               [](double v, const CurvePoint& q) { return v < q.x; });
    points_.insert(it, p);
    return true;
}
bool WaveformCurve::removePoint(std::size_t i) {
    if (i >= points_.size() || points_.size() <= 2) return false;
    points_.erase(points_.begin() + static_cast<std::ptrdiff_t>(i));
    return true;
}
bool WaveformCurve::setInterp(std::size_t i, Interp interp) {
    if (i >= points_.size()) return false;
    points_[i].interp = interp;
    return true;
}
bool WaveformCurve::setHandles(std::size_t i, double cx1, double cy1, double cx2, double cy2) {
    if (i >= points_.size()) return false;
    auto& p = points_[i];
    p.cx1 = clamp01(cx1); p.cy1 = clampd(cy1, -1, 2);
    p.cx2 = clamp01(cx2); p.cy2 = clampd(cy2, -1, 2);
    return true;
}
double WaveformCurve::sample(double phase01) const noexcept {
    if (points_.empty()) return 0.0;
    if (points_.size() == 1) return points_[0].y;
    const double x = wrapPhase(phase01);
    // Segment search (editor curves are small; linear scan is allocation-free).
    std::size_t i = 0;
    while (i + 1 < points_.size() && points_[i + 1].x <= x) ++i;
    const CurvePoint& a = points_[i];
    const CurvePoint& b = points_[(i + 1) % points_.size()];
    double span = b.x - a.x;
    double local = x - a.x;
    if (i + 1 == points_.size()) { span = (1.0 - a.x) + b.x; } // wrap segment
    if (span <= 1e-12) return b.y;
    const double t = clamp01(local / span);
    switch (a.interp) {
    case Interp::Step: return a.y;
    case Interp::Linear: return clamp01(a.y + (b.y - a.y) * t);
    case Interp::Smooth: {
        const double s = t * t * (3.0 - 2.0 * t);
        return clamp01(a.y + (b.y - a.y) * s);
    }
    case Interp::Bezier: {
        // Cubic Bezier in segment-local space; solve x(u)=t by bisection.
        auto bez = [](double u, double p1, double p2) {
            const double v = 1.0 - u;
            return 3 * v * v * u * p1 + 3 * v * u * u * p2 + u * u * u;
        };
        double lo = 0, hi = 1;
        for (int k = 0; k < 24; ++k) {
            const double mid = 0.5 * (lo + hi);
            (bez(mid, a.cx1, a.cx2) < t ? lo : hi) = mid;
        }
        const double u = 0.5 * (lo + hi);
        return clamp01(a.y + (b.y - a.y) * bez(u, a.cy1, a.cy2));
    }
    }
    return a.y;
}
WaveformCurve WaveformCurve::preset(WaveKind kind, int resolution) {
    WaveformCurve c;
    resolution = std::clamp(resolution, 2, 257);
    Waveform w; w.kind = (kind == WaveKind::Custom ? WaveKind::Sine : kind);
    std::vector<CurvePoint> pts;
    for (int i = 0; i < resolution; ++i) {
        const double x = static_cast<double>(i) / (resolution - 1);
        CurvePoint p; p.x = x; p.y = w.sample(x == 1.0 ? 0.999999 : x);
        p.interp = Interp::Smooth;
        pts.push_back(p);
    }
    c.setPoints(std::move(pts));
    return c;
}

double Waveform::sample(double phase01) const noexcept {
    double p = wrapPhase(phase01);
    if (mirror && p > 0.5) p = 1.0 - p;
    double v = 0.0;
    const double wdt = clampd(width, 0.01, 1.0);
    switch (kind) {
    case WaveKind::Sine: v = 0.5 + 0.5 * std::sin(2 * kPi * (p - 0.25)); break;
    case WaveKind::Triangle: v = p < wdt ? p / wdt : 1.0 - (p - wdt) / (1.0 - wdt + 1e-12); break;
    case WaveKind::SawUp: v = p < wdt ? p / wdt : 0.0; break;
    case WaveKind::SawDown: v = p < wdt ? 1.0 - p / wdt : 0.0; break;
    case WaveKind::Square: case WaveKind::Pulse: v = p < wdt ? 1.0 : 0.0; break;
    case WaveKind::Noise: {
        // Smooth value-noise over 8 cells/cycle, deterministic per seed.
        const double cells = 8.0, g = p * cells;
        const auto i0 = static_cast<std::uint64_t>(std::floor(g));
        const double f = g - std::floor(g), s = f * f * (3 - 2 * f);
        const double a = hash01(seed * 2654435761ULL + i0);
        const double b = hash01(seed * 2654435761ULL + (i0 + 1) % 8);
        v = a + (b - a) * s;
        break;
    }
    case WaveKind::Custom: v = curve.sample(p); break;
    }
    // Attack/decay shaping: exponent on rising/falling halves (approx. by
    // value derivative sign via phase half for symmetric waves; harmless
    // monotonic remap otherwise).
    const double atk = clamp01(attack), dec = clamp01(decay);
    if (atk > 0 || dec > 0) {
        const bool rising = (kind == WaveKind::SawDown) ? (p >= wdt) : (p < 0.5);
        const double e = rising ? (1.0 + 3.0 * atk) : (1.0 / (1.0 + 3.0 * dec));
        v = std::pow(clamp01(v), e);
    }
    if (invert) v = 1.0 - v;
    return clamp01(v);
}

double shapeTransition(double t, double accel, double decel) noexcept {
    t = clamp01(t);
    const double a = clamp01(accel), d = clamp01(decel);
    if (a == 0 && d == 0) return t;
    // Blend linear -> smoothstep by max(a,d), then bias by accel-decel.
    const double s = t * t * (3 - 2 * t);
    double v = t + (s - t) * std::max(a, d);
    const double bias = a - d; // accel: slow start; decel: fast start
    if (bias != 0) v = std::pow(clamp01(v), 1.0 + 2.0 * bias);
    return clamp01(v);
}

// -------------------------------------------------------------- distribution
SelectionBounds SelectionBounds::compute(std::span<const FixtureCtx> f) noexcept {
    SelectionBounds b;
    if (f.empty()) return b;
    b.minX = b.maxX = f[0].x; b.minY = b.maxY = f[0].y; b.minZ = b.maxZ = f[0].z;
    for (const auto& c : f) {
        b.minX = std::min(b.minX, c.x); b.maxX = std::max(b.maxX, c.x);
        b.minY = std::min(b.minY, c.y); b.maxY = std::max(b.maxY, c.y);
        b.minZ = std::min(b.minZ, c.z); b.maxZ = std::max(b.maxZ, c.z);
    }
    b.centreX = 0.5 * (b.minX + b.maxX); b.centreY = 0.5 * (b.minY + b.maxY);
    for (const auto& c : f)
        b.maxRadius = std::max(b.maxRadius, std::hypot(c.x - b.centreX, c.y - b.centreY));
    return b;
}
static double normRange(double v, double lo, double hi) noexcept {
    return hi - lo <= 1e-12 ? 0.0 : clamp01((v - lo) / (hi - lo));
}
double Distribution::normalizedFor(const FixtureCtx& c, const SelectionBounds& b) const noexcept {
    const double n = c.count > 1 ? static_cast<double>(c.count - 1) : 1.0;
    double v = 0.0;
    switch (mode) {
    case DistributionMode::Selection: v = c.count > 1 ? c.index / n : 0.0; break;
    case DistributionMode::Wings: {
        const double s = c.count > 1 ? c.index / n : 0.0;
        v = 1.0 - std::abs(2 * s - 1); break;
    }
    case DistributionMode::Blocks: {
        const int bs = std::max(1, blockSize);
        const std::size_t blocks = (c.count + bs - 1) / bs;
        v = blocks > 1 ? static_cast<double>(c.index / bs) / (blocks - 1) : 0.0; break;
    }
    case DistributionMode::Groups: {
        const int gs = std::max(1, groupSize);
        const std::size_t groups = (c.count + gs - 1) / gs;
        const double g = groups > 1 ? static_cast<double>(c.index / gs) / (groups - 1) : 0.0;
        const double inner = gs > 1 ? static_cast<double>(c.index % gs) / (gs - 1) : 0.0;
        v = clamp01(g + groupInnerSpread * (inner - 0.5) / std::max<std::size_t>(groups, 1));
        break;
    }
    case DistributionMode::Shuffle: v = hash01(seed * 40503ULL + c.index * 2654435761ULL); break;
    case DistributionMode::CoordinateX: v = normRange(c.x, b.minX, b.maxX); break;
    case DistributionMode::CoordinateY: v = normRange(c.y, b.minY, b.maxY); break;
    case DistributionMode::CoordinateZ: v = normRange(c.z, b.minZ, b.maxZ); break;
    case DistributionMode::Radial:
        v = b.maxRadius <= 1e-12 ? 0.0
            : clamp01(std::hypot(c.x - b.centreX, c.y - b.centreY) / b.maxRadius); break;
    case DistributionMode::Angular:
        v = wrapPhase(std::atan2(c.y - b.centreY, c.x - b.centreX) / (2 * kPi)); break;
    case DistributionMode::PixelRow:
        v = c.pixelRows > 1 ? static_cast<double>(c.pixelRow) / (c.pixelRows - 1) : 0.0; break;
    case DistributionMode::PixelColumn:
        v = c.pixelCols > 1 ? static_cast<double>(c.pixelCol) / (c.pixelCols - 1) : 0.0; break;
    case DistributionMode::PixelDiagonal: {
        const int d = c.pixelRow + c.pixelCol, mx = (c.pixelRows - 1) + (c.pixelCols - 1);
        v = mx > 0 ? static_cast<double>(d) / mx : 0.0; break;
    }
    case DistributionMode::Explicit: v = wrapPhase(c.explicitPhase); break;
    }
    if (reverse) v = 1.0 - v;
    return from + (to - from) * v;
}
double Distribution::phaseFor(const FixtureCtx& c, const SelectionBounds& b) const noexcept {
    return offset + spread * normalizedFor(c, b);
}

// --------------------------------------------------------------------- masks
bool Mask::fixturePasses(const FixtureCtx& c) const noexcept {
    switch (fixtures) {
    case FixtureMaskMode::All: return true;
    case FixtureMaskMode::Odd: return (c.index % 2) == 0;   // 1st,3rd,.. fixture
    case FixtureMaskMode::Even: return (c.index % 2) == 1;
    case FixtureMaskMode::EveryN: {
        const int n = std::max(1, everyN);
        return static_cast<int>(c.index % static_cast<std::size_t>(n)) ==
               ((everyOffset % n) + n) % n;
    }
    case FixtureMaskMode::FirstN: return static_cast<int>(c.index) < std::max(0, rangeEnd + 1);
    case FixtureMaskMode::LastN:
        return c.count > 0 && c.index + static_cast<std::size_t>(std::max(0, rangeEnd + 1)) >= c.count;
    case FixtureMaskMode::Range:
        return static_cast<int>(c.index) >= rangeBegin &&
               (rangeEnd < 0 || static_cast<int>(c.index) <= rangeEnd);
    case FixtureMaskMode::ExplicitIds:
        return std::binary_search(explicitIds.begin(), explicitIds.end(), c.fixtureId);
    }
    return true;
}
bool Mask::attributePasses(AttributeId a) const noexcept {
    return allAttributes ||
           std::find(attributes.begin(), attributes.end(), a) != attributes.end();
}
bool Mask::phasePasses(double phase01) const noexcept {
    if (!phaseWindow) return true;
    const double p = wrapPhase(phase01), lo = wrapPhase(phaseBegin), hi = wrapPhase(phaseEnd);
    return lo <= hi ? (p >= lo && p <= hi) : (p >= lo || p <= hi);
}

// -------------------------------------------------------------------- phaser
const StepValue* PhaserStep::find(AttributeId a) const noexcept {
    for (const auto& v : values) if (v.attribute == a) return &v;
    return nullptr;
}
std::vector<AttributeId> Phaser::attributeList() const {
    std::vector<AttributeId> out;
    auto add = [&](AttributeId a) {
        if (std::find(out.begin(), out.end(), a) == out.end()) out.push_back(a);
    };
    if (mode == PhaserMode::Steps)
        for (const auto& s : steps) for (const auto& v : s.values) add(v.attribute);
    else
        for (const auto& t : tracks) add(t.attribute);
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<Issue> validate(const Phaser& p) {
    std::vector<Issue> issues;
    auto err = [&](std::string m) { issues.push_back({true, std::move(m)}); };
    auto warn = [&](std::string m) { issues.push_back({false, std::move(m)}); };
    if (p.mode == PhaserMode::Steps) {
        if (p.steps.empty()) err("steps mode with no steps");
        for (std::size_t i = 0; i < p.steps.size(); ++i) {
            const auto& s = p.steps[i];
            if (s.width <= 0) err("step " + std::to_string(i) + ": width must be > 0");
            if (s.transition < 0 || s.transition > 1)
                err("step " + std::to_string(i) + ": transition outside 0..1");
            if (s.values.empty()) warn("step " + std::to_string(i) + ": no attribute values (hold)");
            for (std::size_t j = 0; j < s.values.size(); ++j) {
                for (std::size_t k = j + 1; k < s.values.size(); ++k)
                    if (s.values[j].attribute == s.values[k].attribute)
                        err("step " + std::to_string(i) + ": duplicate attribute");
                const double v = s.values[j].value;
                if (p.valueMode == ValueMode::Absolute && (v < 0 || v > 1))
                    warn("step " + std::to_string(i) + ": absolute value outside 0..1 (clamped)");
                if (p.valueMode != ValueMode::Absolute && (v < -1 || v > 1))
                    warn("step " + std::to_string(i) + ": relative delta outside -1..1");
            }
            if (s.useCurve && !s.curve.valid())
                err("step " + std::to_string(i) + ": transition curve needs >=2 points");
        }
    } else {
        if (p.tracks.empty()) err("waveform mode with no tracks");
        for (const auto& t : p.tracks) {
            if (t.wave.kind == WaveKind::Custom && !t.wave.curve.valid())
                err("track: custom waveform needs >=2 curve points");
            if (t.wave.width <= 0 || t.wave.width > 1) warn("track: width outside (0,1]");
        }
    }
    if (p.speedMasterId < 0 && p.beatsPerCycle <= 0 && p.speedHz == 0)
        warn("speed is 0 Hz (static phaser)");
    if (p.beatsPerCycle < 0) err("beatsPerCycle must be >= 0");
    if (!std::isfinite(p.speedHz) || p.speedHz < 0)
        err("speedHz must be finite and >= 0 (use reverse for backwards)");
    if (!std::isfinite(p.size) || p.size < 0) err("size must be finite and >= 0");
    if (!std::isfinite(p.rate) || !std::isfinite(p.phaseOffset))
        err("rate/phaseOffset must be finite");
    if (p.mask.fixtures == FixtureMaskMode::EveryN && p.mask.everyN < 1)
        err("mask everyN must be >= 1");
    if (p.mask.valueGate && p.mask.gateMin > p.mask.gateMax) err("mask gate min > max");
    if (p.distribution.blockSize < 1 || p.distribution.groupSize < 1)
        err("distribution block/group size must be >= 1");
    return issues;
}
bool hasErrors(const std::vector<Issue>& issues) noexcept {
    return std::any_of(issues.begin(), issues.end(), [](const Issue& i) { return i.error; });
}

// ------------------------------------------------------------- speed / clock
void TapTempo::tap(double nowSec) noexcept {
    if (taps_ > 0 && nowSec - times_[(taps_ - 1) % times_.size()] > timeoutSec) taps_ = 0;
    if (taps_ == times_.size()) { // shift window
        std::move(times_.begin() + 1, times_.end(), times_.begin());
        --taps_;
    }
    times_[taps_++] = nowSec;
}
double TapTempo::bpm() const noexcept {
    if (taps_ < 2) return 0.0;
    std::array<double, 8> iv{};
    std::size_t n = 0;
    for (std::size_t i = 1; i < taps_; ++i) {
        const double d = times_[i] - times_[i - 1];
        if (d > 0.1 && d < 4.0) iv[n++] = d; // 15..600 BPM sanity
    }
    if (n == 0) return 0.0;
    for (std::size_t i = 1; i < n; ++i) // insertion sort (n <= 8)
        for (std::size_t j = i; j > 0 && iv[j] < iv[j - 1]; --j) std::swap(iv[j], iv[j - 1]);
    const double med = n % 2 ? iv[n / 2] : 0.5 * (iv[n / 2 - 1] + iv[n / 2]);
    return 60.0 / med;
}
void SpeedMaster::applyTap(double nowSec) noexcept {
    tap.tap(nowSec);
    if (const double b = tap.bpm(); b > 0) bpm = b;
}
double resolveHz(const Phaser& p, std::span<const SpeedMaster> masters) noexcept {
    double hz;
    if (p.beatsPerCycle > 0) {
        double bpm = p.fallbackBpm;
        for (const auto& m : masters)
            if (m.id == p.speedMasterId) { bpm = m.effectiveBpm(); break; }
        hz = bpm / 60.0 / p.beatsPerCycle;
    } else if (p.speedMasterId >= 0) {
        hz = p.speedHz; // master scales a base Hz
        for (const auto& m : masters)
            if (m.id == p.speedMasterId) { hz = p.speedHz * (m.paused ? 0.0 : m.multiplier); break; }
    } else hz = p.speedHz;
    return hz * p.rate * (p.reverse ? -1.0 : 1.0);
}
void PhaserClock::advance(double dtSec, double hz) noexcept {
    phase = wrapPhase(phase + dtSec * hz);
}
double PhaserClock::phaseAtTime(double tSec, double hz, double offset) noexcept {
    return wrapPhase(offset + tSec * hz);
}

// --------------------------------------------------------- compiled evaluate
CompiledPhaser CompiledPhaser::compile(const Phaser& p) {
    CompiledPhaser c;
    c.mode_ = p.mode; c.blend_ = p.blend; c.valueMode_ = p.valueMode;
    c.dist_ = p.distribution; c.mask_ = p.mask;
    std::sort(c.mask_.explicitIds.begin(), c.mask_.explicitIds.end());
    c.size_ = p.size; c.phaseOffset_ = p.phaseOffset; c.running_ = p.running;
    c.attrs_ = p.attributeList();
    const std::size_t na = c.attrs_.size();
    c.mid_.assign(na, 0.5);
    c.attrPass_.assign(na, 1);
    for (std::size_t i = 0; i < na; ++i)
        c.attrPass_[i] = p.mask.attributePasses(c.attrs_[i]) ? 1 : 0;

    if (p.mode == PhaserMode::Steps && !p.steps.empty()) {
        const std::size_t ns = p.steps.size();
        double total = 0;
        for (const auto& s : p.steps) total += std::max(0.0, s.width);
        if (total <= 0) total = 1;
        c.stepStart_.assign(ns + 1, 0.0);
        double acc = 0;
        for (std::size_t i = 0; i < ns; ++i) {
            c.stepStart_[i] = acc / total;
            acc += std::max(0.0, p.steps[i].width);
        }
        c.stepStart_[ns] = 1.0;
        // Hold-fill: attribute absent in a step keeps its last defined value
        // (wrapping: seed from the last step that defines it).
        c.stepValues_.assign(ns * na, 0.0);
        for (std::size_t a = 0; a < na; ++a) {
            double last = (p.valueMode == ValueMode::Absolute) ? 0.0 : 0.0;
            for (std::size_t i = ns; i-- > 0;)
                if (const auto* v = p.steps[i].find(c.attrs_[a])) { last = v->value; break; }
            double lo = last, hi = last;
            for (std::size_t i = 0; i < ns; ++i) {
                if (const auto* v = p.steps[i].find(c.attrs_[a])) last = v->value;
                c.stepValues_[i * na + a] = last;
                lo = std::min(lo, last); hi = std::max(hi, last);
            }
            c.mid_[a] = 0.5 * (lo + hi);
        }
        c.stepTrans_.resize(ns); c.stepAccel_.resize(ns); c.stepDecel_.resize(ns);
        c.stepCurves_.resize(ns); c.stepUseCurve_.assign(ns, 0);
        for (std::size_t i = 0; i < ns; ++i) {
            c.stepTrans_[i] = clamp01(p.steps[i].transition);
            c.stepAccel_[i] = clamp01(p.steps[i].accel);
            c.stepDecel_[i] = clamp01(p.steps[i].decel);
            c.stepCurves_[i] = p.steps[i].curve;
            c.stepUseCurve_[i] = (p.steps[i].useCurve && p.steps[i].curve.valid()) ? 1 : 0;
        }
    } else if (p.mode == PhaserMode::Waveform) {
        c.tracks_.assign(na, AttributeTrack{});
        c.trackPresent_.assign(na, 0);
        for (std::size_t i = 0; i < na; ++i) {
            for (const auto& t : p.tracks)
                if (t.attribute == c.attrs_[i]) {
                    c.tracks_[i] = t; c.trackPresent_[i] = 1;
                    c.mid_[i] = 0.5 * (t.low + t.high);
                    break;
                }
        }
    }
    return c;
}

namespace {
double combine(double base, double candidate, BlendMode blend, ValueMode vm) noexcept {
    double v;
    if (vm != ValueMode::Absolute) {
        // candidate is already final (base + delta); only gates apply.
        if (blend == BlendMode::Htp) v = std::max(base, candidate);
        else if (blend == BlendMode::Min) v = std::min(base, candidate);
        else v = candidate;
        return clamp01(v);
    }
    switch (blend) {
    case BlendMode::Replace: case BlendMode::Ltp: v = candidate; break;
    case BlendMode::Add: v = base + (candidate - 0.5); break;
    case BlendMode::Subtract: v = base - (candidate - 0.5); break;
    case BlendMode::Multiply: v = base * candidate; break;
    case BlendMode::Htp: v = std::max(base, candidate); break;
    case BlendMode::Min: v = std::min(base, candidate); break;
    case BlendMode::Screen: v = 1.0 - (1.0 - base) * (1.0 - candidate); break;
    default: v = candidate; break;
    }
    return clamp01(v);
}
} // namespace

void CompiledPhaser::evaluateOne(const FixtureCtx& c, const SelectionBounds& bounds,
                                 std::span<const double> base, std::span<double> out,
                                 double cyclePhase, double sizeScale) const noexcept {
    const std::size_t na = attrs_.size();
    for (std::size_t a = 0; a < na && a < out.size(); ++a)
        out[a] = a < base.size() ? base[a] : 0.0;
    if (!running_ || na == 0 || base.size() < na || out.size() < na) return;
    if (!mask_.fixturePasses(c)) return;
    const double phase = wrapPhase(cyclePhase + phaseOffset_ + dist_.phaseFor(c, bounds));
    if (!mask_.phasePasses(phase)) return;
    const double size = std::max(0.0, size_ * sizeScale);

    // Raw phaser value per attribute (stack buffer, capped attr count).
    // Attr counts beyond the cap still work via chunked passes below.
    constexpr std::size_t kCap = 64;
    double raw[kCap];
    for (std::size_t chunk = 0; chunk < na; chunk += kCap) {
        const std::size_t n = std::min(kCap, na - chunk);
        if (mode_ == PhaserMode::Steps) {
            if (stepStart_.size() < 2) return;
            const std::size_t ns = stepStart_.size() - 1;
            std::size_t s = 0;
            while (s + 1 < ns && stepStart_[s + 1] <= phase) ++s;
            const double stepSpan = stepStart_[s + 1] - stepStart_[s];
            const double local = stepSpan > 1e-12 ? (phase - stepStart_[s]) / stepSpan : 1.0;
            const double trans = stepTrans_[s];
            double mix = 1.0;
            if (trans > 0 && local < trans) {
                const double t = local / trans;
                mix = stepUseCurve_[s] ? stepCurves_[s].sample(t)
                                       : shapeTransition(t, stepAccel_[s], stepDecel_[s]);
            }
            const std::size_t prev = (s + ns - 1) % ns;
            for (std::size_t i = 0; i < n; ++i) {
                const std::size_t a = chunk + i;
                const double cur = stepValues_[s * na + a];
                const double old = stepValues_[prev * na + a];
                raw[i] = old + (cur - old) * mix;
            }
        } else {
            for (std::size_t i = 0; i < n; ++i) {
                const std::size_t a = chunk + i;
                if (!trackPresent_[a]) { raw[i] = mid_[a]; continue; }
                const AttributeTrack& t = tracks_[a];
                const double w = t.wave.sample(phase + t.phaseShift);
                raw[i] = t.low + (t.high - t.low) * w;
            }
        }
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t a = chunk + i;
            if (!attrPass_[a]) continue;
            const double b = base[a];
            if (mask_.valueGate && (b < mask_.gateMin || b > mask_.gateMax)) continue;
            double candidate;
            if (valueMode_ == ValueMode::Absolute)
                candidate = mid_[a] + (raw[i] - mid_[a]) * size;
            else if (valueMode_ == ValueMode::Relative)
                candidate = b + raw[i] * size;
            else
                candidate = b * (1.0 + raw[i] * size);
            out[a] = combine(b, candidate, blend_, valueMode_);
        }
    }
}

void CompiledPhaser::evaluateBatch(std::span<const FixtureCtx> fixtures,
                                   const SelectionBounds& bounds,
                                   std::span<const double> base, std::span<double> out,
                                   double cyclePhase, double sizeScale) const noexcept {
    const std::size_t na = attrs_.size();
    if (na == 0) return;
    const std::size_t nf = std::min({fixtures.size(), base.size() / na, out.size() / na});
    for (std::size_t f = 0; f < nf; ++f)
        evaluateOne(fixtures[f], bounds, base.subspan(f * na, na), out.subspan(f * na, na),
                    cyclePhase, sizeScale);
}

std::vector<double> evaluate(const Phaser& p, std::span<const FixtureCtx> fixtures,
                             std::span<const double> base, double cyclePhase) {
    const auto compiled = CompiledPhaser::compile(p);
    std::vector<double> out(fixtures.size() * compiled.attributeCount(), 0.0);
    compiled.evaluateBatch(fixtures, SelectionBounds::compute(fixtures), base, out, cyclePhase);
    return out;
}

// ------------------------------------------------------------- serialization
namespace {
std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= s.size()) {
        const std::size_t pos = s.find(sep, start);
        out.emplace_back(s.substr(start, pos == std::string_view::npos ? pos : pos - start));
        if (pos == std::string_view::npos) break;
        start = pos + 1;
    }
    return out;
}
double parseNum(const std::string& s, double fallback = 0.0) {
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    return end == s.c_str() ? fallback : v;
}
std::string curveText(const WaveformCurve& c) {
    std::string r;
    for (const auto& p : c.points()) {
        if (!r.empty()) r += ';';
        r += num(p.x) + "," + num(p.y) + "," + std::to_string(static_cast<int>(p.interp)) + "," +
             num(p.cx1) + "," + num(p.cy1) + "," + num(p.cx2) + "," + num(p.cy2);
    }
    return r;
}
bool curveFromText(std::string_view s, WaveformCurve& out) {
    if (s.empty()) return true;
    std::vector<CurvePoint> pts;
    for (const auto& part : split(s, ';')) {
        auto f = split(part, ',');
        if (f.size() < 3) return false;
        CurvePoint p;
        p.x = parseNum(f[0]); p.y = parseNum(f[1]);
        p.interp = static_cast<Interp>(std::clamp(static_cast<int>(parseNum(f[2])), 0, 3));
        if (f.size() >= 7) { p.cx1 = parseNum(f[3]); p.cy1 = parseNum(f[4]);
                             p.cx2 = parseNum(f[5]); p.cy2 = parseNum(f[6]); }
        pts.push_back(p);
    }
    out.setPoints(std::move(pts));
    return true;
}
std::string waveText(const Waveform& w) {
    return std::to_string(static_cast<int>(w.kind)) + "," + num(w.width) + "," + num(w.attack) +
           "," + num(w.decay) + "," + (w.invert ? "1" : "0") + "," + (w.mirror ? "1" : "0") +
           "," + std::to_string(w.seed);
}
bool waveFromText(std::string_view s, Waveform& w) {
    auto f = split(s, ',');
    if (f.size() < 7) return false;
    w.kind = static_cast<WaveKind>(std::clamp(static_cast<int>(parseNum(f[0])), 0, 7));
    w.width = parseNum(f[1], 0.5); w.attack = parseNum(f[2]); w.decay = parseNum(f[3]);
    w.invert = f[4] == "1"; w.mirror = f[5] == "1";
    w.seed = static_cast<std::uint32_t>(parseNum(f[6], 1));
    return true;
}
} // namespace

std::string toText(const Phaser& p) {
    std::string r = "lumen-phaser 1\n";
    auto line = [&](const std::string& s) { r += s; r += '\n'; };
    line("name=" + p.name);
    line("mode=" + std::to_string(static_cast<int>(p.mode)));
    line("blend=" + std::to_string(static_cast<int>(p.blend)));
    line("valueMode=" + std::to_string(static_cast<int>(p.valueMode)));
    line("speedHz=" + num(p.speedHz) + " beats=" + num(p.beatsPerCycle) +
         " bpm=" + num(p.fallbackBpm) + " master=" + std::to_string(p.speedMasterId) +
         " rate=" + num(p.rate) + " reverse=" + (p.reverse ? "1" : "0") +
         " size=" + num(p.size) + " phase=" + num(p.phaseOffset) +
         " running=" + (p.running ? "1" : "0"));
    const auto& d = p.distribution;
    line("dist=" + std::to_string(static_cast<int>(d.mode)) + "," + num(d.spread) + "," +
         num(d.offset) + "," + num(d.from) + "," + num(d.to) + "," + (d.reverse ? "1" : "0") +
         "," + std::to_string(d.blockSize) + "," + std::to_string(d.groupSize) + "," +
         num(d.groupInnerSpread) + "," + std::to_string(d.seed));
    const auto& m = p.mask;
    std::string maskLine = "mask=" + std::to_string(static_cast<int>(m.fixtures)) + "," +
        std::to_string(m.everyN) + "," + std::to_string(m.everyOffset) + "," +
        std::to_string(m.rangeBegin) + "," + std::to_string(m.rangeEnd) + "," +
        (m.allAttributes ? "1" : "0") + "," + (m.valueGate ? "1" : "0") + "," +
        num(m.gateMin) + "," + num(m.gateMax) + "," + (m.phaseWindow ? "1" : "0") + "," +
        num(m.phaseBegin) + "," + num(m.phaseEnd) + " ids=";
    for (std::size_t i = 0; i < m.explicitIds.size(); ++i)
        maskLine += (i ? "," : "") + std::to_string(m.explicitIds[i]);
    maskLine += " attrs=";
    for (std::size_t i = 0; i < m.attributes.size(); ++i)
        maskLine += (i ? "," : "") + std::to_string(m.attributes[i]);
    line(maskLine);
    for (const auto& s : p.steps) {
        std::string sl = "step=" + num(s.width) + "," + num(s.transition) + "," + num(s.accel) +
                         "," + num(s.decel) + "," + (s.useCurve ? "1" : "0") + " values=";
        for (std::size_t i = 0; i < s.values.size(); ++i)
            sl += (i ? ";" : "") + std::to_string(s.values[i].attribute) + ":" + num(s.values[i].value);
        if (s.useCurve) sl += " curve=" + curveText(s.curve);
        line(sl);
    }
    for (const auto& t : p.tracks) {
        std::string tl = "track=" + std::to_string(t.attribute) + "," + num(t.low) + "," +
                         num(t.high) + "," + num(t.phaseShift) + " wave=" + waveText(t.wave);
        if (t.wave.kind == WaveKind::Custom) tl += " curve=" + curveText(t.wave.curve);
        line(tl);
    }
    line("end");
    return r;
}

bool fromText(std::string_view text, Phaser& out, std::string* error) {
    auto fail = [&](const std::string& m) { if (error) *error = m; return false; };
    Phaser p;
    bool header = false, ended = false;
    for (const auto& rawLine : split(text, '\n')) {
        std::string line = rawLine;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line.rfind("lumen-phaser", 0) == 0) { header = true; continue; }
        if (line == "end") { ended = true; break; }
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) return fail("bad line: " + line);
        const std::string key = line.substr(0, eq);
        const std::string rest = line.substr(eq + 1);
        if (key == "name") p.name = rest;
        else if (key == "mode") p.mode = static_cast<PhaserMode>(std::clamp(static_cast<int>(parseNum(rest)), 0, 1));
        else if (key == "blend") p.blend = static_cast<BlendMode>(std::clamp(static_cast<int>(parseNum(rest)), 0, 7));
        else if (key == "valueMode") p.valueMode = static_cast<ValueMode>(std::clamp(static_cast<int>(parseNum(rest)), 0, 2));
        else if (key == "speedHz") {
            for (const auto& tok : split(rest, ' ')) {
                const auto e = tok.find('=');
                if (e == std::string::npos) { p.speedHz = parseNum(tok); continue; }
                const std::string k = tok.substr(0, e), v = tok.substr(e + 1);
                if (k == "beats") p.beatsPerCycle = parseNum(v);
                else if (k == "bpm") p.fallbackBpm = parseNum(v, 120);
                else if (k == "master") p.speedMasterId = static_cast<int>(parseNum(v, -1));
                else if (k == "rate") p.rate = parseNum(v, 1);
                else if (k == "reverse") p.reverse = v == "1";
                else if (k == "size") p.size = parseNum(v, 1);
                else if (k == "phase") p.phaseOffset = parseNum(v);
                else if (k == "running") p.running = v == "1";
            }
            // first token before space is the speedHz value itself
            p.speedHz = parseNum(split(rest, ' ')[0]);
        } else if (key == "dist") {
            auto f = split(rest, ',');
            if (f.size() < 10) return fail("bad dist line");
            auto& d = p.distribution;
            d.mode = static_cast<DistributionMode>(std::clamp(static_cast<int>(parseNum(f[0])), 0, 14));
            d.spread = parseNum(f[1], 1); d.offset = parseNum(f[2]);
            d.from = parseNum(f[3]); d.to = parseNum(f[4], 1); d.reverse = f[5] == "1";
            d.blockSize = std::max(1, static_cast<int>(parseNum(f[6], 2)));
            d.groupSize = std::max(1, static_cast<int>(parseNum(f[7], 4)));
            d.groupInnerSpread = parseNum(f[8]);
            d.seed = static_cast<std::uint32_t>(parseNum(f[9], 1));
        } else if (key == "mask") {
            auto parts = split(rest, ' ');
            auto f = split(parts[0], ',');
            if (f.size() < 12) return fail("bad mask line");
            auto& m = p.mask;
            m.fixtures = static_cast<FixtureMaskMode>(std::clamp(static_cast<int>(parseNum(f[0])), 0, 7));
            m.everyN = std::max(1, static_cast<int>(parseNum(f[1], 2)));
            m.everyOffset = static_cast<int>(parseNum(f[2]));
            m.rangeBegin = static_cast<int>(parseNum(f[3]));
            m.rangeEnd = static_cast<int>(parseNum(f[4], -1));
            m.allAttributes = f[5] == "1"; m.valueGate = f[6] == "1";
            m.gateMin = parseNum(f[7]); m.gateMax = parseNum(f[8], 1);
            m.phaseWindow = f[9] == "1"; m.phaseBegin = parseNum(f[10]); m.phaseEnd = parseNum(f[11], 1);
            for (std::size_t i = 1; i < parts.size(); ++i) {
                if (parts[i].rfind("ids=", 0) == 0 && parts[i].size() > 4)
                    for (const auto& id : split(parts[i].substr(4), ','))
                        m.explicitIds.push_back(static_cast<int>(parseNum(id)));
                if (parts[i].rfind("attrs=", 0) == 0 && parts[i].size() > 6)
                    for (const auto& id : split(parts[i].substr(6), ','))
                        m.attributes.push_back(static_cast<AttributeId>(parseNum(id)));
            }
        } else if (key == "step") {
            auto parts = split(rest, ' ');
            auto f = split(parts[0], ',');
            if (f.size() < 5) return fail("bad step line");
            PhaserStep s;
            s.width = parseNum(f[0], 1); s.transition = parseNum(f[1], 0.5);
            s.accel = parseNum(f[2]); s.decel = parseNum(f[3]); s.useCurve = f[4] == "1";
            for (std::size_t i = 1; i < parts.size(); ++i) {
                if (parts[i].rfind("values=", 0) == 0 && parts[i].size() > 7)
                    for (const auto& v : split(parts[i].substr(7), ';')) {
                        const auto colon = v.find(':');
                        if (colon == std::string::npos) return fail("bad step value");
                        s.values.push_back({static_cast<AttributeId>(parseNum(v.substr(0, colon))),
                                            parseNum(v.substr(colon + 1))});
                    }
                if (parts[i].rfind("curve=", 0) == 0)
                    if (!curveFromText(parts[i].substr(6), s.curve)) return fail("bad step curve");
            }
            p.steps.push_back(std::move(s));
        } else if (key == "track") {
            auto parts = split(rest, ' ');
            auto f = split(parts[0], ',');
            if (f.size() < 4) return fail("bad track line");
            AttributeTrack t;
            t.attribute = static_cast<AttributeId>(parseNum(f[0]));
            t.low = parseNum(f[1]); t.high = parseNum(f[2], 1); t.phaseShift = parseNum(f[3]);
            for (std::size_t i = 1; i < parts.size(); ++i) {
                if (parts[i].rfind("wave=", 0) == 0)
                    if (!waveFromText(parts[i].substr(5), t.wave)) return fail("bad wave");
                if (parts[i].rfind("curve=", 0) == 0)
                    if (!curveFromText(parts[i].substr(6), t.wave.curve)) return fail("bad track curve");
            }
            p.tracks.push_back(std::move(t));
        } else return fail("unknown key: " + key);
    }
    if (!header) return fail("missing lumen-phaser header");
    if (!ended) return fail("missing end");
    out = std::move(p);
    return true;
}

// --------------------------------------------------------------- preset pool
int PresetPool::store(Preset preset, bool overwriteSameName) {
    if (overwriteSameName)
        for (auto& existing : presets_)
            if (existing.name == preset.name) {
                preset.id = existing.id;
                existing = std::move(preset);
                return existing.id;
            }
    preset.id = nextId_++;
    const int id = preset.id;
    presets_.push_back(std::move(preset));
    return id;
}
const Preset* PresetPool::recall(int id) const noexcept {
    for (const auto& p : presets_) if (p.id == id) return &p;
    return nullptr;
}
const Preset* PresetPool::recallByName(std::string_view name) const noexcept {
    for (const auto& p : presets_) if (p.name == name) return &p;
    return nullptr;
}
bool PresetPool::remove(int id) {
    const auto it = std::remove_if(presets_.begin(), presets_.end(),
                                   [&](const Preset& p) { return p.id == id; });
    if (it == presets_.end()) return false;
    presets_.erase(it, presets_.end());
    return true;
}
std::vector<const Preset*> PresetPool::search(std::string_view query) const {
    std::vector<const Preset*> out;
    for (const auto& p : presets_) {
        bool hit = query.empty() || containsCi(p.name, query);
        for (const auto& t : p.tags) hit = hit || containsCi(t, query);
        if (hit) out.push_back(&p);
    }
    return out;
}
std::vector<const Preset*> PresetPool::byTag(std::string_view tag) const {
    std::vector<const Preset*> out;
    for (const auto& p : presets_)
        for (const auto& t : p.tags)
            if (lower(t) == lower(tag)) { out.push_back(&p); break; }
    return out;
}
std::string PresetPool::exportText() const {
    std::string r = "lumen-preset-pool 1\n";
    for (const auto& p : presets_) {
        r += "preset name=" + p.name + " tags=";
        for (std::size_t i = 0; i < p.tags.size(); ++i) r += (i ? "," : "") + p.tags[i];
        r += "\n" + toText(p.phaser);
    }
    return r;
}
int PresetPool::importText(std::string_view text, std::string* error) {
    // Split into phaser blocks; preset header line precedes each block.
    int imported = 0;
    std::string pendingName;
    std::vector<std::string> pendingTags;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t nl = text.find('\n', pos);
        const std::string_view line =
            text.substr(pos, nl == std::string_view::npos ? nl : nl - pos);
        if (line.rfind("preset name=", 0) == 0) {
            const std::string rest(line.substr(12));
            const std::size_t tagPos = rest.find(" tags=");
            pendingName = tagPos == std::string::npos ? rest : rest.substr(0, tagPos);
            pendingTags.clear();
            if (tagPos != std::string::npos && tagPos + 6 < rest.size())
                pendingTags = split(rest.substr(tagPos + 6), ',');
            pos = nl == std::string_view::npos ? text.size() : nl + 1;
        } else if (line.rfind("lumen-phaser", 0) == 0) {
            const std::size_t endPos = text.find("\nend", pos);
            if (endPos == std::string_view::npos) {
                if (error) *error = "unterminated phaser block";
                return -1;
            }
            Phaser ph;
            if (!fromText(text.substr(pos, endPos + 4 - pos), ph, error)) return -1;
            Preset preset;
            preset.name = pendingName.empty() ? ph.name : pendingName;
            preset.tags = pendingTags;
            preset.phaser = std::move(ph);
            store(std::move(preset));
            ++imported;
            pendingName.clear(); pendingTags.clear();
            pos = endPos + 4;
        } else {
            pos = nl == std::string_view::npos ? text.size() : nl + 1;
        }
    }
    return imported;
}

namespace {
Phaser wavePhaser(std::string name, std::vector<AttributeTrack> tracks, double hz,
                  DistributionMode dist = DistributionMode::Selection, double spread = 1.0) {
    Phaser p; p.name = std::move(name); p.mode = PhaserMode::Waveform;
    p.tracks = std::move(tracks); p.speedHz = hz;
    p.distribution.mode = dist; p.distribution.spread = spread;
    return p;
}
AttributeTrack track(AttributeId a, double lo, double hi, WaveKind k, double shift = 0,
                     double width = 0.5) {
    AttributeTrack t; t.attribute = a; t.low = lo; t.high = hi; t.phaseShift = shift;
    t.wave.kind = k; t.wave.width = width;
    return t;
}
} // namespace

PresetPool PresetPool::factory() {
    PresetPool pool;
    auto add = [&](Phaser p, std::vector<std::string> tags) {
        Preset preset; preset.name = p.name; preset.tags = std::move(tags);
        preset.phaser = std::move(p);
        pool.store(std::move(preset));
    };
    add(wavePhaser("Dimmer Wave", {track(attr::Dimmer, 0, 1, WaveKind::Sine)}, 0.5),
        {"dimmer", "wave", "classic"});
    add(wavePhaser("Dimmer Chase", {track(attr::Dimmer, 0, 1, WaveKind::Pulse, 0, 0.25)}, 1.0),
        {"dimmer", "chase", "pulse"});
    add(wavePhaser("Strobe Pulse", {track(attr::Strobe, 0, 1, WaveKind::Pulse, 0, 0.1)}, 4.0),
        {"strobe", "pulse", "energy"});
    { // Pan/tilt circle: quadrature sine pair, relative around centre.
        Phaser p = wavePhaser("Circle", {track(attr::Pan, -0.25, 0.25, WaveKind::Sine),
                                         track(attr::Tilt, -0.25, 0.25, WaveKind::Sine, 0.25)},
                              0.25);
        p.valueMode = ValueMode::Relative;
        add(p, {"movement", "circle", "pan", "tilt"});
    }
    { // Rainbow: RGB sine 120 degrees apart.
        Phaser p = wavePhaser("Rainbow", {track(attr::Red, 0, 1, WaveKind::Sine),
                                          track(attr::Green, 0, 1, WaveKind::Sine, 1.0 / 3),
                                          track(attr::Blue, 0, 1, WaveKind::Sine, 2.0 / 3)},
                              0.2);
        add(p, {"color", "rainbow"});
    }
    { // Multi-step colour snap with soft transitions.
        Phaser p; p.name = "Colour Steps"; p.mode = PhaserMode::Steps; p.speedHz = 0.5;
        auto step = [&](double r, double g, double b) {
            PhaserStep s; s.width = 1; s.transition = 0.4; s.accel = 0.5; s.decel = 0.5;
            s.values = {{attr::Red, r}, {attr::Green, g}, {attr::Blue, b}};
            p.steps.push_back(s);
        };
        step(1, 0, 0); step(0, 1, 0); step(0, 0, 1); step(1, 0, 1);
        add(p, {"color", "steps"});
    }
    { // Wings fan on dimmer.
        Phaser p = wavePhaser("Wings Fan", {track(attr::Dimmer, 0.1, 1, WaveKind::Triangle)},
                              0.5, DistributionMode::Wings, 1.0);
        add(p, {"dimmer", "wings", "fan"});
    }
    { // Coordinate sweep (uses stage X when available).
        Phaser p = wavePhaser("Stage Sweep", {track(attr::Dimmer, 0, 1, WaveKind::Sine)},
                              0.5, DistributionMode::CoordinateX, 1.0);
        add(p, {"dimmer", "coordinate", "sweep"});
    }
    return pool;
}

// ---------------------------------------------------------------- undo stack
void PhaserHistory::push(Phaser state) {
    undo_.push_back(std::move(state));
    if (undo_.size() > capacity)
        undo_.erase(undo_.begin(), undo_.begin() + static_cast<std::ptrdiff_t>(undo_.size() - capacity));
    redo_.clear();
}
bool PhaserHistory::undo(Phaser& current) {
    if (undo_.empty()) return false;
    redo_.push_back(current);
    current = std::move(undo_.back());
    undo_.pop_back();
    return true;
}
bool PhaserHistory::redo(Phaser& current) {
    if (redo_.empty()) return false;
    undo_.push_back(current);
    current = std::move(redo_.back());
    redo_.pop_back();
    return true;
}

// ------------------------------------------------------------------ AI hooks
void TeachLog::record(bool accepted, bool edited) noexcept {
    if (accepted) ++accepted_; else ++rejected_;
    if (edited) ++edited_;
}
double TeachLog::bias() const noexcept {
    const int total = accepted_ + rejected_;
    if (total == 0) return 0.0;
    double b = 0.3 * (static_cast<double>(accepted_ - rejected_) / total);
    if (edited_ > 0) b -= 0.05 * std::min(edited_, 4);
    return clampd(b, -0.3, 0.3);
}

Suggestion suggest(const AiContext& ctx, const TeachLog* teach) {
    const std::string intent = lower(ctx.intent);
    auto has = [&](std::string_view kw) { return intent.find(kw) != std::string::npos; };
    const double energy = clamp01(ctx.energy);
    const double bpm = ctx.bpm > 0 ? ctx.bpm : 120.0;
    Suggestion s;
    Phaser& p = s.phaser;
    p.beatsPerCycle = 4.0;              // musical default: 4 beats per cycle
    p.fallbackBpm = bpm;
    double confidence = 0.55;
    std::string why;

    const bool movement = has("circle") || has("pan") || has("tilt") || has("move") ||
                          has("movement") || has("fly");
    const bool color = has("rainbow") || has("color") || has("colour") || has("hue");
    const bool chase = has("chase") || has("strobe") || has("pulse") || has("blink");
    const bool slow = has("slow") || has("ambient") || has("calm") || has("soft");
    const bool fast = has("fast") || has("energy") || has("drop") || has("intense");

    if (movement) {
        p.name = "AI Circle"; p.mode = PhaserMode::Waveform; p.valueMode = ValueMode::Relative;
        const double amp = 0.1 + 0.25 * energy;
        p.tracks = {track(attr::Pan, -amp, amp, WaveKind::Sine),
                    track(attr::Tilt, -amp, amp, WaveKind::Sine, 0.25)};
        why = "quadrature pan/tilt circle, amplitude scaled by energy";
        confidence = 0.8;
    } else if (color) {
        p.name = "AI Rainbow"; p.mode = PhaserMode::Waveform;
        p.tracks = {track(attr::Red, 0, 1, WaveKind::Sine),
                    track(attr::Green, 0, 1, WaveKind::Sine, 1.0 / 3),
                    track(attr::Blue, 0, 1, WaveKind::Sine, 2.0 / 3)};
        why = "RGB sine rainbow, 120-degree phase offsets";
        confidence = 0.8;
    } else if (chase) {
        p.name = "AI Chase"; p.mode = PhaserMode::Steps;
        p.beatsPerCycle = 1.0;
        PhaserStep on; on.width = 1; on.transition = 0.05;
        on.values = {{attr::Dimmer, 1.0}};
        PhaserStep off; off.width = 1; off.transition = 0.05;
        off.values = {{attr::Dimmer, 0.0}};
        p.steps = {on, off};
        p.distribution.spread = std::max(1.0, static_cast<double>(ctx.fixtureCount) / 2.0);
        why = "hard two-step dimmer chase spread across the selection";
        confidence = 0.75;
    } else {
        p.name = "AI Wave"; p.mode = PhaserMode::Waveform;
        AttributeId a = ctx.attributes.empty() ? attr::Dimmer : ctx.attributes[0];
        p.tracks = {track(a, 0.0, 1.0, WaveKind::Sine)};
        why = "sine wave on " + std::string(attributeName(a));
        confidence = ctx.attributes.empty() ? 0.55 : 0.7;
    }
    if (slow) { p.beatsPerCycle *= 4.0; why += "; slowed x4 for ambient intent"; }
    if (fast || energy > 0.8) { p.beatsPerCycle = std::max(0.5, p.beatsPerCycle / 2.0);
                                 why += "; doubled rate for high energy"; }
    if (ctx.hasPixelGrid && has("pixel")) {
        p.distribution.mode = DistributionMode::PixelDiagonal;
        why += "; pixel-diagonal distribution";
    } else if (ctx.hasCoordinates && (has("sweep") || has("stage") || has("coordinate"))) {
        p.distribution.mode = DistributionMode::CoordinateX;
        why += "; stage-X coordinate distribution";
    } else if (has("wing") || has("fan")) {
        p.distribution.mode = DistributionMode::Wings;
        why += "; wings distribution";
    }
    if (teach) confidence += teach->bias();
    s.confidence = clamp01(confidence);
    s.rationale = why + " at " + std::to_string(static_cast<int>(bpm)) + " BPM, " +
                  num(p.beatsPerCycle) + " beats/cycle";
    return s;
}

std::string explain(const Phaser& p) {
    std::string r = p.name + ": ";
    r += p.mode == PhaserMode::Steps
             ? std::to_string(p.steps.size()) + " step(s)"
             : std::to_string(p.tracks.size()) + " waveform track(s)";
    r += " on";
    for (AttributeId a : p.attributeList()) r += " " + std::string(attributeName(a));
    r += p.valueMode == ValueMode::Absolute ? ", absolute" : ", relative";
    r += ", spread " + num(p.distribution.spread) + " cycle(s)";
    if (p.beatsPerCycle > 0) r += ", " + num(p.beatsPerCycle) + " beats/cycle";
    else r += ", " + num(p.speedHz) + " Hz";
    if (!p.running) r += ", stopped";
    return r;
}

bool preview(const Phaser& p, std::span<const FixtureCtx> fixtures, std::span<const double> base,
             int samples, std::vector<AttrStats>& stats, std::span<double> frames) {
    if (hasErrors(validate(p)) || samples < 1 || fixtures.empty()) return false;
    const auto compiled = CompiledPhaser::compile(p);
    const std::size_t na = compiled.attributeCount();
    if (na == 0 || base.size() < fixtures.size() * na) return false;
    const auto bounds = SelectionBounds::compute(fixtures);
    std::vector<double> frame(fixtures.size() * na);
    stats.assign(na, AttrStats{});
    for (std::size_t a = 0; a < na; ++a) {
        stats[a].attribute = compiled.attributes()[a];
        stats[a].min = 1e9; stats[a].max = -1e9;
    }
    const bool writeFrames = frames.size() >= static_cast<std::size_t>(samples) * frame.size();
    for (int s = 0; s < samples; ++s) {
        compiled.evaluateBatch(fixtures, bounds, base, frame,
                               static_cast<double>(s) / samples);
        if (writeFrames)
            std::copy(frame.begin(), frame.end(),
                      frames.begin() + static_cast<std::ptrdiff_t>(s * frame.size()));
        for (std::size_t f = 0; f < fixtures.size(); ++f)
            for (std::size_t a = 0; a < na; ++a) {
                const double v = frame[f * na + a];
                stats[a].min = std::min(stats[a].min, v);
                stats[a].max = std::max(stats[a].max, v);
                stats[a].mean += v;
            }
    }
    const double denom = static_cast<double>(samples) * fixtures.size();
    for (auto& st : stats) st.mean /= denom;
    return true;
}

ApplyResult applySuggestion(Phaser& current, const Suggestion& s, PhaserHistory& history) {
    ApplyResult r;
    r.issues = validate(s.phaser);
    if (hasErrors(r.issues)) return r; // current untouched
    history.push(current);
    current = s.phaser;
    r.ok = true;
    return r;
}

} // namespace lumen::fx2
