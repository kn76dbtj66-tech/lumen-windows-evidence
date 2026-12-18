// led4 show_ops implementation. Demo mode: pure arithmetic, no output paths.
#include "lumen/led4/show_ops.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::led4 {

// ------------------------------------------------------- adaptive brightness
IssueList validateAmbientCurve(const AmbientCurve& curve) {
    IssueList issues;
    if (curve.points.size() < 2)
        addIssue(issues, Severity::Error, "ambient.too-few-points",
                 "ambient curve needs at least two lux points");
    if (!positiveFinite(curve.minNits) || !positiveFinite(curve.maxNits) ||
        curve.minNits > curve.maxNits)
        addIssue(issues, Severity::Error, "ambient.bad-range",
                 "min/max nits range is invalid");
    for (std::size_t i = 0; i < curve.points.size(); ++i) {
        const auto& p = curve.points[i];
        if (!positiveFinite(p.lux) || !positiveFinite(p.nits))
            addIssue(issues, Severity::Error, "ambient.bad-point",
                     "curve point lux/nits must be positive");
        if (i > 0) {
            if (p.lux <= curve.points[i - 1].lux)
                addIssue(issues, Severity::Error, "ambient.lux-not-ascending",
                         "curve lux values must strictly ascend");
            if (p.nits < curve.points[i - 1].nits)
                addIssue(issues, Severity::Warning, "ambient.nits-decreasing",
                         "brighter ambient should not dim the wall");
        }
    }
    return issues;
}

double targetNitsForLux(const AmbientCurve& curve, double lux) {
    const double lo = positiveFinite(curve.minNits) ? curve.minNits : 1.0;
    const double hi = std::max(lo, positiveFinite(curve.maxNits) ? curve.maxNits : lo);
    if (curve.points.empty() || !positiveFinite(lux)) return lo;
    const auto& pts = curve.points;
    if (lux <= pts.front().lux) return clampd(pts.front().nits, lo, hi);
    if (lux >= pts.back().lux) return clampd(pts.back().nits, lo, hi);
    for (std::size_t i = 1; i < pts.size(); ++i) {
        if (lux <= pts[i].lux) {
            const double x0 = std::log10(pts[i - 1].lux), x1 = std::log10(pts[i].lux);
            const double t = x1 > x0 ? (std::log10(lux) - x0) / (x1 - x0) : 0.0;
            return clampd(pts[i - 1].nits + t * (pts[i].nits - pts[i - 1].nits), lo, hi);
        }
    }
    return clampd(pts.back().nits, lo, hi);
}

BrightnessController::BrightnessController(AmbientCurve curve, double slew,
                                           double deadbandPct, double startNits)
    : curve_(std::move(curve)),
      slew_(positiveFinite(slew) ? slew : 0.0),
      deadbandPct_(nonNegativeFinite(deadbandPct) ? deadbandPct : 0.0),
      current_(startNits > 0 ? startNits : curve_.minNits),
      target_(current_) {}

double BrightnessController::update(double lux, double dtSec) {
    const double wanted = targetNitsForLux(curve_, lux);
    // Deadband: ignore small target moves so sensor noise cannot pump.
    if (current_ > 0 &&
        std::abs(wanted - current_) / current_ * 100.0 >= deadbandPct_)
        target_ = wanted;
    else if (std::abs(wanted - target_) / std::max(1.0, target_) * 100.0 >= deadbandPct_)
        target_ = wanted;
    if (nonNegativeFinite(dtSec)) {
        const double maxStep = slew_ * dtSec;
        current_ += clampd(target_ - current_, -maxStep, maxStep);
    }
    current_ = clampd(current_, curve_.minNits, std::max(curve_.minNits, curve_.maxNits));
    return current_;
}
void BrightnessController::reset(double nits) {
    current_ = target_ = clampd(nits, curve_.minNits,
                                std::max(curve_.minNits, curve_.maxNits));
}

static bool minuteInWindow(int minute, const BrightnessWindow& w) {
    if (w.startMinute == w.endMinute) return false;  // empty window
    if (w.startMinute < w.endMinute)
        return minute >= w.startMinute && minute < w.endMinute;
    return minute >= w.startMinute || minute < w.endMinute;  // wraps midnight
}
std::optional<double> brightnessCapAt(const std::vector<BrightnessWindow>& windows,
                                      int minuteOfDay) {
    if (minuteOfDay < 0 || minuteOfDay > 1439) return std::nullopt;
    std::optional<double> cap;
    for (const auto& w : windows)
        if (positiveFinite(w.capNits) && minuteInWindow(minuteOfDay, w))
            cap = cap ? std::min(*cap, w.capNits) : w.capNits;
    return cap;
}
IssueList validateBrightnessWindows(const std::vector<BrightnessWindow>& windows) {
    IssueList issues;
    for (const auto& w : windows) {
        if (w.startMinute < 0 || w.startMinute > 1439 || w.endMinute < 0 ||
            w.endMinute > 1439)
            addIssue(issues, Severity::Error, "brightness-window.bad-minute",
                     "window minutes must be 0..1439", w.label);
        if (w.startMinute == w.endMinute)
            addIssue(issues, Severity::Warning, "brightness-window.empty",
                     "window start equals end: never applies", w.label);
        if (!positiveFinite(w.capNits))
            addIssue(issues, Severity::Error, "brightness-window.bad-cap",
                     "cap must be positive nits", w.label);
    }
    return issues;
}

// ---------------------------------------------------------------------- HDR
// ST 2084 constants.
namespace {
constexpr double kPqM1 = 2610.0 / 16384.0;
constexpr double kPqM2 = 2523.0 / 4096.0 * 128.0;
constexpr double kPqC1 = 3424.0 / 4096.0;
constexpr double kPqC2 = 2413.0 / 4096.0 * 32.0;
constexpr double kPqC3 = 2392.0 / 4096.0 * 32.0;
}  // namespace
double pqEotf(double signal) {
    const double e = clamp01(signal);
    const double ep = std::pow(e, 1.0 / kPqM2);
    const double num = std::max(ep - kPqC1, 0.0);
    const double den = kPqC2 - kPqC3 * ep;
    return den > 0 ? 10000.0 * std::pow(num / den, 1.0 / kPqM1) : 10000.0;
}
double pqInverseEotf(double nits) {
    if (!nonNegativeFinite(nits)) return 0.0;
    const double y = clamp01(nits / 10000.0);
    const double yp = std::pow(y, kPqM1);
    return std::pow((kPqC1 + kPqC2 * yp) / (1.0 + kPqC3 * yp), kPqM2);
}
// BT.2100 HLG constants.
namespace {
constexpr double kHlgA = 0.17883277, kHlgB = 0.28466892, kHlgC = 0.55991073;
}
double hlgOetf(double sceneLinear) {
    const double e = clamp01(sceneLinear);
    return e <= 1.0 / 12.0 ? std::sqrt(3.0 * e)
                           : kHlgA * std::log(12.0 * e - kHlgB) + kHlgC;
}
double hlgInverseOetf(double signal) {
    const double e = clamp01(signal);
    return e <= 0.5 ? (e * e) / 3.0
                    : (std::exp((e - kHlgC) / kHlgA) + kHlgB) / 12.0;
}

double toneMap(double linear, ToneMap mode, double whitePoint) {
    if (!std::isfinite(linear) || linear <= 0) return 0.0;
    switch (mode) {
        case ToneMap::None: return clamp01(linear);
        case ToneMap::Reinhard: {
            const double w = positiveFinite(whitePoint) ? whitePoint : 4.0;
            return clamp01(linear * (1.0 + linear / (w * w)) / (1.0 + linear));
        }
        case ToneMap::AcesFitted: {
            // Narkowicz ACES fitted approximation.
            const double x = linear;
            return clamp01((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14));
        }
    }
    return clamp01(linear);
}

bool inGamut(Rgb c) {
    return finiteIn(c.r, 0, 1) && finiteIn(c.g, 0, 1) && finiteIn(c.b, 0, 1);
}
Rgb gamutMap(Rgb c, GamutMap mode) {
    auto fix = [](double v) { return std::isfinite(v) ? v : 0.0; };
    c = {fix(c.r), fix(c.g), fix(c.b)};
    if (inGamut(c)) return c;
    if (mode == GamutMap::Clamp) return {clamp01(c.r), clamp01(c.g), clamp01(c.b)};
    const double luma = 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b;
    const double anchor = clamp01(luma);
    // Largest t in [0,1] with anchor + t*(c-anchor) inside the cube.
    double t = 1.0;
    for (double v : {c.r, c.g, c.b}) {
        const double d = v - anchor;
        if (d > 0) t = std::min(t, (1.0 - anchor) / d);
        else if (d < 0) t = std::min(t, anchor / -d);
    }
    t = clamp01(t);
    return {clamp01(anchor + t * (c.r - anchor)),
            clamp01(anchor + t * (c.g - anchor)),
            clamp01(anchor + t * (c.b - anchor))};
}

// ----------------------------------------------------------------- dithering
static int clampBits(int bits) { return std::clamp(bits, 1, 16); }
double quantize(double value01, int bits) {
    const double levels = static_cast<double>((1 << clampBits(bits)) - 1);
    return std::round(clamp01(value01) * levels) / levels;
}
double ditherBayer(double value01, int bits, std::int64_t x, std::int64_t y) {
    static constexpr int kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6},
                                         {3, 11, 1, 9}, {15, 7, 13, 5}};
    const double levels = static_cast<double>((1 << clampBits(bits)) - 1);
    const int bx = static_cast<int>(((x % 4) + 4) % 4);
    const int by = static_cast<int>(((y % 4) + 4) % 4);
    const double threshold = (kBayer[by][bx] + 0.5) / 16.0 - 0.5;  // -0.5..0.5
    const double scaled = clamp01(value01) * levels + threshold;
    return clampd(std::round(scaled), 0.0, levels) / levels;
}
std::vector<double> ditherFloydSteinberg(const std::vector<double>& image,
                                         std::int64_t width, std::int64_t height,
                                         int bits) {
    if (width <= 0 || height <= 0 ||
        image.size() != static_cast<std::size_t>(width * height))
        return {};
    std::vector<double> work(image.size()), out(image.size());
    for (std::size_t i = 0; i < image.size(); ++i)
        work[i] = std::isfinite(image[i]) ? image[i] : 0.0;
    auto at = [&](std::int64_t x, std::int64_t y) -> double& {
        return work[static_cast<std::size_t>(y * width + x)];
    };
    for (std::int64_t y = 0; y < height; ++y)
        for (std::int64_t x = 0; x < width; ++x) {
            const double old = at(x, y);
            const double q = quantize(old, bits);
            out[static_cast<std::size_t>(y * width + x)] = q;
            const double err = old - q;
            if (x + 1 < width) at(x + 1, y) += err * 7.0 / 16.0;
            if (y + 1 < height) {
                if (x > 0) at(x - 1, y + 1) += err * 3.0 / 16.0;
                at(x, y + 1) += err * 5.0 / 16.0;
                if (x + 1 < width) at(x + 1, y + 1) += err * 1.0 / 16.0;
            }
        }
    return out;
}
double bandingRisk(int bits, double gamma, double range01) {
    if (bits < 1 || !positiveFinite(gamma) || !positiveFinite(range01)) return 1.0;
    // Code steps across the gradient; fewer than ~64 steps over a visible
    // range with gamma > 1 (shadow stretch) bands noticeably.
    const double steps = range01 * static_cast<double>((1 << clampBits(bits)) - 1);
    const double gammaFactor = std::max(0.5, gamma / 2.2);
    return clamp01(1.0 - steps / (64.0 * gammaFactor));
}

// ---------------------------------------------------------------------- sync
double driftMsAfter(double ppmOffset, double seconds) {
    if (!std::isfinite(ppmOffset) || !nonNegativeFinite(seconds)) return 0.0;
    return ppmOffset * 1e-6 * seconds * 1000.0;
}
std::optional<double> secondsToDriftBudget(double ppmOffset, double budgetMs) {
    if (!std::isfinite(ppmOffset) || ppmOffset == 0.0 || !positiveFinite(budgetMs))
        return std::nullopt;
    return budgetMs / (std::abs(ppmOffset) * 1e-3);  // ms per second = ppm/1000
}
double framePhaseMs(double offsetMs, double fps) {
    if (!std::isfinite(offsetMs) || !positiveFinite(fps)) return 0.0;
    const double period = 1000.0 / fps;
    double phase = std::fmod(offsetMs, period);
    if (phase < 0) phase += period;
    return phase;
}
std::optional<double> recommendedResyncSec(double ppmOffset, double fps) {
    if (!positiveFinite(fps)) return std::nullopt;
    const auto t = secondsToDriftBudget(ppmOffset, 500.0 / fps);  // half frame
    if (!t) return std::nullopt;
    return clampd(*t, 1.0, 3600.0);
}

// ------------------------------------------------------------------ failover
FailoverResult simulateFailover(const std::vector<SignalPath>& paths,
                                const std::string& primaryId,
                                const FailoverSpec& spec) {
    FailoverResult r;
    r.fromPath = primaryId;
    const SignalPath* primary = nullptr;
    const SignalPath* backup = nullptr;
    for (const auto& p : paths) {
        if (p.id == primaryId) primary = &p;
        else if (p.healthy &&
                 (!backup || p.priority < backup->priority ||
                  (p.priority == backup->priority && p.id < backup->id)))
            backup = &p;
    }
    if (!primary) {
        addIssue(r.issues, Severity::Error, "failover.unknown-primary",
                 "primary path not found", primaryId);
        return r;
    }
    if (!backup) {
        addIssue(r.issues, Severity::Error, "failover.no-backup",
                 "no healthy backup path: wall stays black", primaryId);
        return r;
    }
    r.possible = true;
    r.toPath = backup->id;
    r.blackMs = std::max(0.0, spec.detectMs) + std::max(0.0, spec.switchMs) +
                std::max(0.0, spec.relockMs);
    const double fps = positiveFinite(spec.fps) ? spec.fps : 60.0;
    r.blackFrames = static_cast<std::int64_t>(std::ceil(r.blackMs / 1000.0 * fps));
    r.latencyJumpMs = backup->latencyMs - primary->latencyMs;
    if (r.blackMs > spec.blackBudgetMs)
        addIssue(r.issues, Severity::Warning, "failover.black-over-budget",
                 "blackout " + num(r.blackMs) + " ms exceeds budget " +
                     num(spec.blackBudgetMs) + " ms",
                 backup->id);
    if (std::abs(r.latencyJumpMs) > 1000.0 / fps)
        addIssue(r.issues, Severity::Warning, "failover.latency-jump",
                 "backup latency differs by more than one frame", backup->id);
    return r;
}

// --------------------------------------------------------------------- ramps
std::vector<double> makeRamp(double from, double to, double durationSec, double fps,
                             RampCurve curve) {
    if (!finiteIn(from, 0, 1) || !finiteIn(to, 0, 1) ||
        !positiveFinite(durationSec) || !positiveFinite(fps))
        return {};
    const std::size_t steps =
        static_cast<std::size_t>(std::llround(durationSec * fps));
    if (steps == 0) return {to};
    std::vector<double> out;
    out.reserve(steps + 1);
    for (std::size_t i = 0; i <= steps; ++i) {
        double t = static_cast<double>(i) / static_cast<double>(steps);
        switch (curve) {
            case RampCurve::Linear: break;
            case RampCurve::Smoothstep: t = t * t * (3.0 - 2.0 * t); break;
            case RampCurve::Exponential:
                t = (1.0 - std::exp(-3.0 * t)) / (1.0 - std::exp(-3.0));
                break;
        }
        out.push_back(i == 0 ? from : i == steps ? to : from + t * (to - from));
    }
    return out;
}

FlashCheck checkFlashRate(const std::vector<double>& levels01, double fps,
                          double swingThreshold) {
    FlashCheck check;
    if (!positiveFinite(fps) || levels01.size() < 2 ||
        !positiveFinite(swingThreshold)) {
        addIssue(check.issues, Severity::Warning, "flash.bad-input",
                 "need a level series, positive fps and threshold");
        return check;
    }
    // Turning points: a flash is a swing >= threshold followed by a swing
    // back. Track running extremes; each completed up+down (or down+up)
    // pair counts once, timestamped at completion.
    std::vector<double> flashTimesSec;
    double anchor = clamp01(levels01.front());
    double extreme = anchor;
    int direction = 0;  // +1 rising leg, -1 falling leg, 0 undecided
    int legs = 0;
    for (std::size_t i = 1; i < levels01.size(); ++i) {
        const double v = clamp01(levels01[i]);
        if (direction >= 0 && v > extreme) extreme = v;
        if (direction <= 0 && v < extreme) extreme = v;
        const double swing = extreme - anchor;
        if (direction == 0 && std::abs(swing) >= swingThreshold) {
            direction = swing > 0 ? 1 : -1;
        } else if (direction != 0 &&
                   (extreme - v) * direction >= swingThreshold) {
            ++legs;
            if (legs % 2 == 0)  // completed a pair = one flash
                flashTimesSec.push_back(static_cast<double>(i) / fps);
            anchor = extreme;
            extreme = v;
            direction = -direction;
        }
    }
    int worst = 0;
    for (std::size_t i = 0; i < flashTimesSec.size(); ++i) {
        int count = 0;
        for (std::size_t j = i; j < flashTimesSec.size(); ++j)
            if (flashTimesSec[j] - flashTimesSec[i] < 1.0) ++count;
            else break;
        worst = std::max(worst, count);
    }
    check.flashes = worst;
    check.maxFlashesPerSec = worst;
    check.exceedsLimit = worst > 3;
    if (check.exceedsLimit)
        addIssue(check.issues, Severity::Warning, "flash.rate-exceeded",
                 std::to_string(worst) +
                     " flashes in 1 s exceeds the 3/s advisory limit");
    return check;
}

// ------------------------------------------------------------------ exports
std::string ambientCurveCsv(const AmbientCurve& curve) {
    std::ostringstream out;
    out << "lux,nits\n";
    for (const auto& p : curve.points) out << num(p.lux) << ',' << num(p.nits) << '\n';
    return out.str();
}
std::string showOpsJson(const AmbientCurve& curve, const FailoverResult& fo,
                        const FlashCheck& flash) {
    std::ostringstream out;
    out << "{\"ambient\":{\"minNits\":" << num(curve.minNits)
        << ",\"maxNits\":" << num(curve.maxNits) << ",\"points\":[";
    bool first = true;
    for (const auto& p : curve.points) {
        out << (first ? "" : ",") << "{\"lux\":" << num(p.lux)
            << ",\"nits\":" << num(p.nits) << '}';
        first = false;
    }
    out << "]},\"failover\":{\"possible\":" << (fo.possible ? "true" : "false")
        << ",\"to\":\"" << jsonEscape(fo.toPath) << "\",\"blackMs\":" << num(fo.blackMs)
        << ",\"blackFrames\":" << fo.blackFrames
        << "},\"flash\":{\"maxPerSec\":" << num(flash.maxFlashesPerSec)
        << ",\"exceedsLimit\":" << (flash.exceedsLimit ? "true" : "false") << "}}";
    return out.str();
}
std::string explainShowOps(const AmbientCurve& curve, const FailoverResult& fo,
                           const FlashCheck& flash) {
    std::ostringstream out;
    out << "Adaptive brightness between " << num(curve.minNits) << " and "
        << num(curve.maxNits) << " nits over " << curve.points.size()
        << " ambient points.\n";
    if (fo.possible)
        out << "Failover " << fo.fromPath << " -> " << fo.toPath << ": "
            << num(fo.blackMs) << " ms black (" << fo.blackFrames << " frames).\n";
    else
        out << "Failover not possible: no healthy backup path.\n";
    out << (flash.exceedsLimit
                ? "Photosafety advisory: flash rate exceeds 3/s; soften strobe content.\n"
                : "Photosafety advisory: flash rate within 3/s.\n");
    out << "(Advisory only; no output is produced.)\n";
    return out.str();
}

}  // namespace lumen::led4
