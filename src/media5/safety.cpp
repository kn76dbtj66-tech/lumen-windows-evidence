// LUMEN media5 — photosensitivity/broadcast safety (see header disclaimer).
#include "lumen/media5/safety.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::media5 {
namespace {
// Collect flash event times: pairs of opposing qualifying transitions.
// A transition qualifies when |delta| >= deltaTh and the darker of the two
// states is below darkerBelow. Direction must alternate to form a flash.
std::vector<double> flashEvents(const std::vector<LumaSample>& s, bool red,
                                const FlashThresholds& th) {
    std::vector<double> events;
    int pendingDir = 0;  // +1 rising transition seen, awaiting falling (or v.v.)
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (s[i].area01 < th.minArea01) continue;
        double a = red ? s[i - 1].red01 : s[i - 1].luma01;
        double b = red ? s[i].red01 : s[i].luma01;
        double delta = b - a;
        double need = red ? th.redDelta : th.lumaDelta;
        if (std::abs(delta) < need) continue;
        if (!red && std::min(a, b) >= th.darkerBelow) continue;
        int dir = delta > 0 ? 1 : -1;
        if (pendingDir == -dir) { events.push_back(s[i].tSec); pendingDir = 0; }
        else pendingDir = dir;
    }
    return events;
}
} // namespace

FlashReport analyzeFlashes(const std::vector<LumaSample>& samples,
                           const FlashThresholds& th) {
    FlashReport r;
    if (samples.empty()) {
        r.warnings.push_back("no samples supplied");
        return r;
    }
    auto sorted = samples;
    std::sort(sorted.begin(), sorted.end(),
              [](const LumaSample& a, const LumaSample& b) { return a.tSec < b.tSec; });
    r.durationSec = sorted.back().tSec - sorted.front().tSec;
    double sum = 0;
    for (auto& s : sorted) {
        r.peakLuma01 = std::max(r.peakLuma01, s.luma01);
        sum += s.luma01;
    }
    r.meanLuma01 = sum / double(sorted.size());
    auto general = flashEvents(sorted, false, th);
    auto red = flashEvents(sorted, true, th);
    r.generalFlashes = int(general.size());
    r.redFlashes = int(red.size());
    std::vector<double> all = general;
    all.insert(all.end(), red.begin(), red.end());
    std::sort(all.begin(), all.end());
    // Sliding 1s window [t, t+1) anchored at each event.
    for (std::size_t i = 0; i < all.size(); ++i) {
        int count = 0;
        for (std::size_t j = i; j < all.size() && all[j] < all[i] + 1.0; ++j) ++count;
        if (count > r.maxInAnySecond) {
            r.maxInAnySecond = count;
            r.worstWindowStartSec = all[i];
        }
    }
    r.pass = r.maxInAnySecond <= th.maxFlashesPerSecond;
    if (!r.pass)
        r.warnings.push_back(std::to_string(r.maxInAnySecond) +
                             " flashes in 1s exceeds limit " +
                             std::to_string(th.maxFlashesPerSecond) +
                             " (worst window at " +
                             std::to_string(r.worstWindowStartSec) + "s)");
    if (r.redFlashes > 0)
        r.warnings.push_back(std::to_string(r.redFlashes) +
                             " saturated-red flash(es) detected");
    return r;
}

std::string FlashReport::toText() const {
    std::ostringstream os;
    os << "flash report: " << (pass ? "PASS" : "FAIL")
       << " general=" << generalFlashes << " red=" << redFlashes
       << " max_in_1s=" << maxInAnySecond
       << " worst_window=" << worstWindowStartSec << "s"
       << " duration=" << durationSec << "s peak_luma=" << peakLuma01
       << " mean_luma=" << meanLuma01 << "\n";
    for (auto& w : warnings) os << "warning: " << w << "\n";
    os << "note: engineering aid only, not a medical/regulatory certification\n";
    return os.str();
}

FrameLumaStats frameLumaStats(const ledvideo::Frame& f) {
    FrameLumaStats s;
    if (!f.valid()) return s;
    s.min = 1; s.max = 0;
    double sum = 0; std::size_t redPx = 0;
    for (auto& p : f.pixels()) {
        double l = relativeLuminance(p);
        sum += l; s.min = std::min(s.min, l); s.max = std::max(s.max, l);
        if (p.r > 180 && p.g < 80 && p.b < 80) ++redPx;
    }
    s.mean = sum / double(f.pixelCount());
    s.redShare = double(redPx) / double(f.pixelCount());
    return s;
}

std::vector<LumaSample> samplesFromFrames(const std::vector<ledvideo::Frame>& frames,
                                          double fps) {
    std::vector<LumaSample> out;
    if (!(fps > 0)) return out;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        auto st = frameLumaStats(frames[i]);
        double area = 1.0;
        if (i > 0 && frames[i].valid() && frames[i - 1].valid() &&
            frames[i].width() == frames[i - 1].width() &&
            frames[i].height() == frames[i - 1].height()) {
            std::size_t changed = 0;
            for (std::size_t px = 0; px < frames[i].pixelCount(); ++px) {
                double d = std::abs(relativeLuminance(frames[i].pixels()[px]) -
                                    relativeLuminance(frames[i - 1].pixels()[px]));
                if (d >= 0.10) ++changed;
            }
            area = frames[i].pixelCount()
                       ? double(changed) / double(frames[i].pixelCount()) : 0;
        }
        out.push_back({double(i) / fps, st.mean, st.redShare, area});
    }
    return out;
}

ledvideo::Frame limitFlashFrame(const ledvideo::Frame& prev,
                                const ledvideo::Frame& next, double maxDelta01) {
    if (!prev.valid() || !next.valid() || prev.width() != next.width() ||
        prev.height() != next.height() || maxDelta01 < 0)
        return next;
    double dPrev = frameLumaStats(prev).mean;
    double dNext = frameLumaStats(next).mean;
    double delta = dNext - dPrev;
    if (std::abs(delta) <= maxDelta01) return next;
    double t = maxDelta01 / std::abs(delta);  // blend factor toward next
    ledvideo::Frame out = next;
    for (std::size_t i = 0; i < out.pixelCount(); ++i) {
        auto a = prev.pixels()[i], b = next.pixels()[i];
        auto mix = [&](std::uint8_t x, std::uint8_t y) {
            return std::uint8_t(std::lround(x + (double(y) - x) * t));
        };
        out.pixels()[i] = {mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), b.a};
    }
    return out;
}
std::vector<ledvideo::Frame> limitFlashSequence(
    const std::vector<ledvideo::Frame>& frames, double fps,
    int maxFlashesPerSecond) {
    std::vector<ledvideo::Frame> out;
    if (frames.empty() || !(fps > 0) || maxFlashesPerSecond <= 0) return frames;
    // A flash needs two opposing >=0.10 transitions; keeping per-frame mean
    // change below 0.10/(frames per flash period) is conservative and simple.
    double framesPerFlash = fps / double(maxFlashesPerSecond);
    double maxDelta = 0.10 / std::max(1.0, framesPerFlash / 2.0);
    out.push_back(frames.front());
    for (std::size_t i = 1; i < frames.size(); ++i)
        out.push_back(limitFlashFrame(out.back(), frames[i], maxDelta));
    return out;
}

StrobeLimiter::StrobeLimiter(double maxHz) { setMaxHz(maxHz); }
void StrobeLimiter::setMaxHz(double hz) { maxHz_ = std::clamp(hz, 0.0, 30.0); }
double StrobeLimiter::effectiveHz(double requestedHz) const {
    return std::clamp(requestedHz, 0.0, maxHz_);
}
bool StrobeLimiter::wasClamped(double requestedHz) const {
    return requestedHz > maxHz_;
}
bool StrobeLimiter::gate(double tSec, double requestedHz, double duty01) const {
    double hz = effectiveHz(requestedHz);
    if (hz <= 0) return true;  // no strobe = steady on
    double phase = std::fmod(std::max(0.0, tSec) * hz, 1.0);
    return phase < std::clamp(duty01, 0.0, 1.0);
}

SafeAreas safeAreas(int width, int height) {
    SafeAreas s;
    auto inset = [&](double frac) {
        int mx = int(std::lround(width * frac));
        int my = int(std::lround(height * frac));
        return ledvideo::RectI{mx, my, std::max(0, width - 2 * mx),
                               std::max(0, height - 2 * my)};
    };
    if (width <= 0 || height <= 0) return s;
    s.action = inset(0.035);
    s.title = inset(0.05);
    s.graphics = inset(0.10);
    return s;
}
bool rectInsideSafe(ledvideo::RectI r, ledvideo::RectI safe) {
    return r.x >= safe.x && r.y >= safe.y && r.x + r.w <= safe.x + safe.w &&
           r.y + r.h <= safe.y + safe.h && r.w > 0 && r.h > 0;
}
double safeMarginPercent(ledvideo::RectI r, int width, int height) {
    if (width <= 0 || height <= 0) return 0;
    double left = 100.0 * r.x / width, right = 100.0 * (width - r.x - r.w) / width;
    double top = 100.0 * r.y / height, bottom = 100.0 * (height - r.y - r.h) / height;
    return std::min(std::min(left, right), std::min(top, bottom));
}

double relativeLuminance(ledvideo::Pixel p) {
    auto lin = [](std::uint8_t v) {
        double c = v / 255.0;
        return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * lin(p.r) + 0.7152 * lin(p.g) + 0.0722 * lin(p.b);
}
double contrastRatio(double a, double b) {
    double hi = std::max(a, b), lo = std::min(a, b);
    return (hi + 0.05) / (lo + 0.05);
}

std::vector<std::string> suggestMitigation(const FlashReport& r,
                                           double requestedStrobeHz) {
    std::vector<std::string> out;
    if (r.pass && requestedStrobeHz <= 3.0) {
        out.push_back("no mitigation needed; keep monitoring at show level");
        return out;
    }
    if (!r.pass) {
        out.push_back("reduce flash rate to at most 3 per second in any window");
        out.push_back("lower peak luminance / raise the darker state so "
                      "transitions stay under the 0.10 threshold");
        out.push_back("shrink the flashing area or add a temporal limiter "
                      "(limitFlashSequence) and re-analyse");
    }
    if (r.redFlashes > 0)
        out.push_back("desaturate saturated-red flashes toward orange/white");
    if (requestedStrobeHz > 3.0)
        out.push_back("clamp strobe rate with StrobeLimiter (max 3 Hz default)");
    out.push_back("warn the audience and venue; get qualified compliance review");
    return out;
}

} // namespace lumen::media5
