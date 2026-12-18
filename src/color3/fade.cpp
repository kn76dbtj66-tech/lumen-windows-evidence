#include "lumen/color3/fade.hpp"

#include "lumen/color/temperature.hpp"
#include "lumen/color2/palette_gen.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::color3 {
namespace {
double sane(double v, double fb = 0) { return std::isfinite(v) ? v : fb; }
constexpr double kPi = 3.141592653589793;
// Deterministic hash noise in [0,1) from (seed, index).
double hash01(std::uint64_t seed, std::uint64_t index) {
    std::uint64_t x = seed * 0x9E3779B97F4A7C15ull + index * 0xBF58476D1CE4E5B9ull;
    x ^= x >> 30; x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 27; x *= 0x94D049BB133111EBull;
    x ^= x >> 31;
    return static_cast<double>(x >> 11) / static_cast<double>(1ull << 53);
}
// Smooth value noise: interpolate hashed lattice points with smoothstep.
double valueNoise(double x, std::uint64_t seed) {
    const double xi = std::floor(x);
    const double t = x - xi;
    const double s = t * t * (3 - 2 * t);
    const auto i = static_cast<std::uint64_t>(static_cast<long long>(xi) + 1000003);
    return hash01(seed, i) * (1 - s) + hash01(seed, i + 1) * s;
}
double lerp(double a, double b, double t) { return a + (b - a) * t; }
double hueLerp(double a, double b, double t, bool longest) {
    double d = std::fmod(b - a + 540.0, 360.0) - 180.0; // shortest signed
    if (longest) d = d > 0 ? d - 360.0 : d + 360.0;
    return color::normalizeHueDeg(a + d * t);
}
} // namespace

const char* easingName(Easing e) {
    switch (e) {
        case Easing::Linear: return "Linear";
        case Easing::SmoothStep: return "SmoothStep";
        case Easing::EaseInQuad: return "EaseInQuad";
        case Easing::EaseOutQuad: return "EaseOutQuad";
        case Easing::EaseInOutQuad: return "EaseInOutQuad";
        case Easing::EaseInCubic: return "EaseInCubic";
        case Easing::EaseOutCubic: return "EaseOutCubic";
        case Easing::EaseInOutCubic: return "EaseInOutCubic";
        case Easing::EaseInSine: return "EaseInSine";
        case Easing::EaseOutSine: return "EaseOutSine";
        case Easing::EaseInOutSine: return "EaseInOutSine";
        case Easing::EaseInExpo: return "EaseInExpo";
        case Easing::EaseOutExpo: return "EaseOutExpo";
        case Easing::StepEnd: return "StepEnd";
        case Easing::StepStart: return "StepStart";
    }
    return "?";
}
double applyEasing(Easing e, double t01) {
    const double t = color::clamp01(sane(t01));
    switch (e) {
        case Easing::Linear: return t;
        case Easing::SmoothStep: return t * t * (3 - 2 * t);
        case Easing::EaseInQuad: return t * t;
        case Easing::EaseOutQuad: return 1 - (1 - t) * (1 - t);
        case Easing::EaseInOutQuad:
            return t < 0.5 ? 2 * t * t : 1 - std::pow(-2 * t + 2, 2) / 2;
        case Easing::EaseInCubic: return t * t * t;
        case Easing::EaseOutCubic: return 1 - std::pow(1 - t, 3);
        case Easing::EaseInOutCubic:
            return t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2;
        case Easing::EaseInSine: return 1 - std::cos(t * kPi / 2);
        case Easing::EaseOutSine: return std::sin(t * kPi / 2);
        case Easing::EaseInOutSine: return -(std::cos(kPi * t) - 1) / 2;
        case Easing::EaseInExpo: return t <= 0 ? 0 : std::pow(2.0, 10 * t - 10);
        case Easing::EaseOutExpo: return t >= 1 ? 1 : 1 - std::pow(2.0, -10 * t);
        case Easing::StepEnd: return t >= 1 ? 1 : 0;
        case Easing::StepStart: return t > 0 ? 1 : 0;
    }
    return t;
}

const char* interpSpaceName(InterpSpace s) {
    switch (s) {
        case InterpSpace::Srgb: return "sRGB";
        case InterpSpace::LinearRgb: return "Linear RGB";
        case InterpSpace::OkLab: return "OKLab";
        case InterpSpace::Lab: return "CIELAB";
        case InterpSpace::LchShortest: return "LCh shortest hue";
        case InterpSpace::LchLongest: return "LCh longest hue";
        case InterpSpace::Hsv: return "HSV";
        case InterpSpace::Xyz: return "CIE XYZ";
    }
    return "?";
}
Srgb interpolateColor(const Srgb& a, const Srgb& b, double t01, InterpSpace space) {
    const double t = color::clamp01(sane(t01));
    if (t <= 0) return a.clamped();
    if (t >= 1) return b.clamped();
    switch (space) {
        case InterpSpace::Srgb:
            return {lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t)};
        case InterpSpace::LinearRgb: {
            const auto la = a.toLinear(), lb = b.toLinear();
            return Srgb::fromLinear({lerp(la.r, lb.r, t), lerp(la.g, lb.g, t),
                                     lerp(la.b, lb.b, t)});
        }
        case InterpSpace::OkLab: {
            const auto oa = color2::srgbToOkLab(a), ob = color2::srgbToOkLab(b);
            return color2::okLabToSrgb({lerp(oa.l, ob.l, t), lerp(oa.a, ob.a, t),
                                        lerp(oa.b, ob.b, t)});
        }
        case InterpSpace::Lab: {
            const auto la = color::srgbToLab(a), lb = color::srgbToLab(b);
            return color::labToSrgb({lerp(la.l, lb.l, t), lerp(la.a, lb.a, t),
                                     lerp(la.b, lb.b, t)});
        }
        case InterpSpace::LchShortest:
        case InterpSpace::LchLongest: {
            const auto ca = color::labToLch(color::srgbToLab(a));
            const auto cb = color::labToLch(color::srgbToLab(b));
            // Achromatic endpoint: borrow the other hue to avoid a hue spin.
            double ha = ca.hDeg, hb = cb.hDeg;
            if (ca.c < 1.0) ha = hb;
            if (cb.c < 1.0) hb = ha;
            const color::Lch mid{lerp(ca.l, cb.l, t), lerp(ca.c, cb.c, t),
                                 hueLerp(ha, hb, t, space == InterpSpace::LchLongest)};
            return color::labToSrgb(color::lchToLab(mid));
        }
        case InterpSpace::Hsv: {
            const auto ha = color::srgbToHsv(a), hb = color::srgbToHsv(b);
            double h1 = ha.hDeg, h2 = hb.hDeg;
            if (ha.s < 0.01) h1 = h2;
            if (hb.s < 0.01) h2 = h1;
            return color::hsvToSrgb({hueLerp(h1, h2, t, false),
                                     lerp(ha.s, hb.s, t), lerp(ha.v, hb.v, t)});
        }
        case InterpSpace::Xyz: {
            const auto xa = color::srgbToXyz(a), xb = color::srgbToXyz(b);
            return color::xyzToSrgb({lerp(xa.x, xb.x, t), lerp(xa.y, xb.y, t),
                                     lerp(xa.z, xb.z, t)});
        }
    }
    return a;
}
Srgb gradientAt(const std::vector<Srgb>& stops, double t01, InterpSpace space) {
    if (stops.empty()) return {};
    if (stops.size() == 1) return stops[0].clamped();
    const double t = color::clamp01(sane(t01)) * static_cast<double>(stops.size() - 1);
    const auto i = std::min<std::size_t>(static_cast<std::size_t>(std::floor(t)),
                                         stops.size() - 2);
    return interpolateColor(stops[i], stops[i + 1], t - static_cast<double>(i), space);
}
std::vector<Srgb> gradientSteps(const std::vector<Srgb>& stops, std::size_t count,
                                InterpSpace space) {
    std::vector<Srgb> out;
    if (count == 0) return out;
    out.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        out.push_back(gradientAt(stops, count == 1 ? 0.0
            : static_cast<double>(i) / static_cast<double>(count - 1), space));
    return out;
}

std::vector<FadeFrame> planFade(const Srgb& from, const Srgb& to, const FadeOptions& opts) {
    const double duration = std::max(0.0, sane(opts.durationSec));
    const double fps = color::clampd(sane(opts.fps, 40.0), 1.0, 240.0);
    if (duration <= 0) return {{0.0, to.clamped(), color::clamp01(opts.toIntensity)}};
    const int steps = std::max(1, static_cast<int>(std::lround(duration * fps)));
    std::vector<FadeFrame> frames;
    frames.reserve(static_cast<std::size_t>(steps) + 1);
    for (int i = 0; i <= steps; ++i) {
        const double t = static_cast<double>(i) / steps;
        const double e = applyEasing(opts.easing, t);
        double intensity = lerp(color::clamp01(opts.fromIntensity),
                                color::clamp01(opts.toIntensity), e);
        const double dip = color::clamp01(opts.dipAmount) * std::sin(kPi * t);
        intensity = lerp(intensity, color::clamp01(opts.dipFloor), dip);
        frames.push_back({t * duration,
                          interpolateColor(from, to, e, opts.space),
                          color::clamp01(intensity)});
    }
    return frames;
}
FadeFrame sampleFade(const std::vector<FadeFrame>& frames, double timeSec) {
    if (frames.empty()) return {};
    const double t = sane(timeSec);
    if (t <= frames.front().timeSec) return frames.front();
    if (t >= frames.back().timeSec) return frames.back();
    for (std::size_t i = 1; i < frames.size(); ++i) {
        if (t <= frames[i].timeSec) {
            const double span = frames[i].timeSec - frames[i - 1].timeSec;
            const double u = span > 0 ? (t - frames[i - 1].timeSec) / span : 0;
            return {t, interpolateColor(frames[i - 1].color, frames[i].color, u,
                                         InterpSpace::LinearRgb),
                    lerp(frames[i - 1].intensity, frames[i].intensity, u)};
        }
    }
    return frames.back();
}

double drivesOutputY(const EmitterSet& set, const std::vector<double>& drives) {
    return set.combined(drives).y;
}
std::vector<double> crossfadeDrives(const EmitterSet& set,
                                    const std::vector<double>& from,
                                    const std::vector<double>& to, double t01,
                                    const DriveFadeOptions& opts) {
    const std::size_t n = set.emitters.size();
    std::vector<double> out(n, 0.0);
    const double t = applyEasing(opts.easing, t01);
    auto at = [](const std::vector<double>& v, std::size_t i) {
        return i < v.size() ? color::clamp01(sane(v[i])) : 0.0;
    };
    for (std::size_t i = 0; i < n; ++i) out[i] = lerp(at(from, i), at(to, i), t);
    const double comp = color::clamp01(sane(opts.dipCompensation));
    if (comp > 0 && t > 0 && t < 1) {
        const double yFrom = drivesOutputY(set, from);
        const double yTo = drivesOutputY(set, to);
        const double yTarget = lerp(yFrom, yTo, t);
        const double yNow = drivesOutputY(set, out);
        if (yNow > 1e-9 && yTarget > yNow) {
            double boost = 1.0 + comp * (yTarget / yNow - 1.0);
            // Cap boost at the tightest maxDrive headroom.
            for (std::size_t i = 0; i < n; ++i)
                if (out[i] > 1e-9)
                    boost = std::min(boost, set.emitters[i].maxDrive / out[i]);
            boost = std::max(1.0, boost);
            for (double& d : out) d *= boost;
        }
    }
    for (std::size_t i = 0; i < n; ++i)
        out[i] = color::clampd(out[i], 0.0, set.emitters[i].maxDrive);
    return out;
}

const char* chasePatternName(ChasePattern p) {
    switch (p) {
        case ChasePattern::Forward: return "Forward";
        case ChasePattern::Reverse: return "Reverse";
        case ChasePattern::PingPong: return "PingPong";
        case ChasePattern::CenterOut: return "CenterOut";
        case ChasePattern::EdgesIn: return "EdgesIn";
        case ChasePattern::RandomOrder: return "RandomOrder";
        case ChasePattern::Alternate: return "Alternate";
    }
    return "?";
}
std::vector<double> chaseLevels(std::size_t count, double phase,
                                ChasePattern pattern, double width, std::uint64_t seed) {
    std::vector<double> out(count, 0.0);
    if (count == 0) return out;
    const double ph = sane(phase) - std::floor(sane(phase)); // wrap 0..1
    const double w = color::clampd(sane(width, 0.25), 0.01, 1.0);
    // Position of each fixture along the chase path, 0..1.
    std::vector<double> pos(count);
    for (std::size_t i = 0; i < count; ++i) {
        const double u = count == 1 ? 0.0
            : static_cast<double>(i) / static_cast<double>(count - 1);
        switch (pattern) {
            case ChasePattern::Forward: pos[i] = u; break;
            case ChasePattern::Reverse: pos[i] = 1 - u; break;
            case ChasePattern::PingPong: pos[i] = u; break; // head ping-pongs below
            case ChasePattern::CenterOut: pos[i] = std::abs(u - 0.5) * 2; break;
            case ChasePattern::EdgesIn: pos[i] = 1 - std::abs(u - 0.5) * 2; break;
            case ChasePattern::RandomOrder:
                pos[i] = hash01(seed, i + 7919); break;
            case ChasePattern::Alternate: pos[i] = (i % 2) * 0.5; break;
        }
    }
    double head = ph;
    if (pattern == ChasePattern::PingPong)
        head = ph < 0.5 ? ph * 2 : 2 - ph * 2;
    if (pattern == ChasePattern::Alternate)
        head = ph < 0.5 ? 0.0 : 0.5;
    for (std::size_t i = 0; i < count; ++i) {
        double d = std::abs(pos[i] - head);
        if (pattern == ChasePattern::Forward || pattern == ChasePattern::Reverse
            || pattern == ChasePattern::RandomOrder)
            d = std::min(d, 1.0 - d); // wrap-around chase
        // Raised-cosine window of total width w.
        out[i] = d >= w / 2 ? 0.0 : 0.5 + 0.5 * std::cos(2 * kPi * d / w);
    }
    return out;
}
std::vector<Srgb> chaseColors(std::size_t count, const std::vector<Srgb>& palette,
                              double phase, double spread, InterpSpace space) {
    std::vector<Srgb> out(count);
    if (palette.empty()) return out;
    for (std::size_t i = 0; i < count; ++i) {
        const double u = count == 1 ? 0.0
            : static_cast<double>(i) / static_cast<double>(count);
        double t = u * sane(spread, 1.0) + sane(phase);
        t = t - std::floor(t);
        // Wrap gradient: last stop blends back to first.
        std::vector<Srgb> loop = palette;
        loop.push_back(palette.front());
        out[i] = gradientAt(loop, t, space);
    }
    return out;
}
std::vector<Srgb> rainbowRig(std::size_t count, double phase,
                             double lightness, double chroma, double spread) {
    std::vector<Srgb> out(count);
    for (std::size_t i = 0; i < count; ++i) {
        const double u = count == 1 ? 0.0
            : static_cast<double>(i) / static_cast<double>(count);
        const double hue = color::normalizeHueDeg(
            (u * sane(spread, 1.0) + sane(phase)) * 360.0);
        out[i] = color2::okLabToSrgb(color2::okLchToOkLab(
            {color::clamp01(lightness), std::max(0.0, sane(chroma, 0.14)), hue}));
    }
    return out;
}

namespace {
FlickerSample flicker(double timeSec, std::uint64_t seed, double depth,
                      double baseKelvin, double kelvinSwing, double rate) {
    const double t = std::max(0.0, sane(timeSec));
    const double d = color::clamp01(sane(depth));
    // Layered value noise: slow swell + fast flutter + occasional dip.
    const double n = 0.55 * valueNoise(t * rate, seed)
                   + 0.30 * valueNoise(t * rate * 3.7, seed + 101)
                   + 0.15 * valueNoise(t * rate * 11.3, seed + 202);
    const double level = color::clamp01(1.0 - d * (1.0 - n) * 1.4);
    const double kelvin = baseKelvin - kelvinSwing * (1.0 - level);
    return {level, color::kelvinToSrgb(kelvin), kelvin};
}
} // namespace
FlickerSample candleFlicker(double timeSec, std::uint64_t seed, double depth) {
    return flicker(timeSec, seed, depth, 2100.0, 350.0, 1.6);
}
FlickerSample fireFlicker(double timeSec, std::uint64_t seed, double depth) {
    return flicker(timeSec, seed, depth, 1850.0, 500.0, 2.6);
}
double lightningIntensity(double timeSec, std::uint64_t seed, double strikesPerMinute) {
    const double t = std::max(0.0, sane(timeSec));
    const double rate = color::clampd(sane(strikesPerMinute, 6.0), 0.0, 60.0) / 60.0;
    if (rate <= 0) return 0;
    // Deterministic strike schedule: one slot per expected interval; a slot
    // fires with probability proportional to rate, shape = double pulse.
    const double slotLen = 1.0;
    const auto slot = static_cast<std::uint64_t>(std::floor(t / slotLen));
    double best = 0;
    for (long long ds = -1; ds <= 0; ++ds) {
        const auto s = static_cast<std::uint64_t>(static_cast<long long>(slot) + ds);
        if (hash01(seed, s * 31 + 7) > rate * slotLen) continue;
        const double start = static_cast<double>(s) * slotLen
                             + hash01(seed, s * 31 + 13) * 0.7;
        const double dt = t - start;
        if (dt < 0 || dt > 0.6) continue;
        const double pulse1 = std::exp(-dt * 28.0);
        const double pulse2 = dt > 0.12 ? 0.8 * std::exp(-(dt - 0.12) * 18.0) : 0;
        best = std::max(best, std::min(1.0, pulse1 + pulse2));
    }
    return best;
}
double breathingLevel(double timeSec, double periodSec, double floorLevel) {
    const double period = std::max(0.1, sane(periodSec, 6.0));
    const double ph = std::fmod(std::max(0.0, sane(timeSec)), period) / period;
    // Rise 40%, hold 20%, fall 40% (smoothstep edges).
    double shape;
    if (ph < 0.4) shape = applyEasing(Easing::SmoothStep, ph / 0.4);
    else if (ph < 0.6) shape = 1.0;
    else shape = 1.0 - applyEasing(Easing::SmoothStep, (ph - 0.6) / 0.4);
    const double floor = color::clamp01(sane(floorLevel, 0.15));
    return floor + (1 - floor) * shape;
}

// ------------------------------------------------------------ flash guard
void FlashGuard::reset() {
    edgeTimes_.clear(); lastLuminance_ = -1; lastDirection_ = 0;
    haveHeld_ = false; clampedCount_ = 0;
}
FlashGuardResult FlashGuard::process(const Srgb& colorIn, double intensity, double timeSec) {
    const double t = sane(timeSec);
    const double inten = color::clamp01(sane(intensity, 1.0));
    const double lum = color::relativeLuminance(colorIn.clamped()) * inten;
    edgeTimes_.erase(std::remove_if(edgeTimes_.begin(), edgeTimes_.end(),
                                     [&](double e) { return t - e > 1.0; }),
                     edgeTimes_.end());
    FlashGuardResult r;
    r.color = colorIn.clamped(); r.intensity = inten;
    r.flashesInWindow = static_cast<int>(edgeTimes_.size()) / 2;
    if (lastLuminance_ < 0) {
        lastLuminance_ = lum; heldColor_ = r.color; heldIntensity_ = inten;
        haveHeld_ = true;
        return r;
    }
    const double swing = lum - lastLuminance_;
    const bool bigSwing = std::abs(swing) >= opts_.swingThreshold
        && std::min(lum, lastLuminance_) < opts_.darkLuminance;
    if (bigSwing) {
        const double direction = swing > 0 ? 1.0 : -1.0;
        const bool reversal = lastDirection_ != 0 && direction != lastDirection_;
        // A flash = a pair of opposing edges. Refuse the edge that would
        // exceed the rate: hold the previous output instead.
        const int flashes = static_cast<int>(edgeTimes_.size()) / 2;
        if (reversal && flashes >= static_cast<int>(opts_.maxFlashesPerSecond)
            && haveHeld_) {
            r.color = heldColor_; r.intensity = heldIntensity_;
            r.clamped = true; r.flashesInWindow = flashes;
            ++clampedCount_;
            return r; // lastLuminance_ unchanged: edge not taken
        }
        edgeTimes_.push_back(t);
        lastDirection_ = direction;
        r.flashesInWindow = static_cast<int>(edgeTimes_.size()) / 2;
    }
    lastLuminance_ = lum;
    heldColor_ = r.color; heldIntensity_ = inten; haveHeld_ = true;
    return r;
}
int firstFlashViolation(const std::vector<FadeFrame>& frames,
                        const FlashGuardOptions& opts) {
    FlashGuard guard(opts);
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto r = guard.process(frames[i].color, frames[i].intensity,
                                     frames[i].timeSec);
        if (r.clamped) return static_cast<int>(i);
    }
    return -1;
}

} // namespace lumen::color3
