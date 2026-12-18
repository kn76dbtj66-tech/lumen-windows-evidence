#include "lumen/director8/palette.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::director8 {
namespace {
constexpr double kPi = 3.14159265358979323846;
bool isRedHue(double h) { return h >= 0.95 || h <= 0.04; }
bool isGreenHue(double h) { return h >= 0.25 && h <= 0.45; }
std::vector<double> validHues(const d2::Intent& in, int* invalid) {
    std::vector<double> hues;
    for (double h : in.paletteHues) {
        if (std::isfinite(h) && h >= 0 && h < 1) hues.push_back(h);
        else if (invalid) ++*invalid;
    }
    return hues;
}
} // namespace

bool PaletteConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(muddySeparation) || muddySeparation <= 0 ||
        muddySeparation > 0.25)
        return fail("palette_muddy_separation");
    if (!d2::finite01(vibrationSaturation) ||
        !d2::finite01(vibrationContrast))
        return fail("palette_vibration_thresholds");
    if (!d2::finite01(clashSaturationCap) || clashSaturationCap <= 0 ||
        !d2::finite01(clashContrastCap) || clashContrastCap <= 0)
        return fail("palette_clash_caps");
    if (!d2::finite01(saturatedRedSaturation))
        return fail("palette_saturated_red");
    if (monotonyWindow < 1 || monotonyWindow > 10000)
        return fail("palette_monotony_window");
    if (monotonyMinSamples < 1 || monotonyMinSamples > monotonyWindow)
        return fail("palette_monotony_min_samples");
    if (!std::isfinite(monotonyHueTolerance) ||
        monotonyHueTolerance <= 0 || monotonyHueTolerance > 0.25)
        return fail("palette_monotony_tolerance");
    if (!d2::finite01(monotonyShare) || monotonyShare <= 0.5)
        return fail("palette_monotony_share");
    if (!d2::finite01(monotonySaturationFactor) ||
        monotonySaturationFactor <= 0)
        return fail("palette_monotony_factor");
    return true;
}

PaletteReport analyzePalette(const d2::Intent& intent,
                             const PaletteConfig& cfgIn) {
    const PaletteConfig cfg = cfgIn.valid() ? cfgIn : PaletteConfig{};
    PaletteReport r;
    const std::vector<double> hues = validHues(intent, &r.invalidHues);
    r.hueCount = static_cast<int>(hues.size());
    const double sat = d2::clamp01(intent.saturation);
    const double contrast = d2::clamp01(intent.contrast);
    if (r.invalidHues) r.codes.push_back("palette:invalid_hues_ignored");
    if (hues.empty()) {
        r.legibility = 0;
        r.codes.push_back("palette:no_valid_hues");
        return r;
    }
    double sx = 0, sy = 0;
    for (double h : hues) {
        sx += std::cos(2 * kPi * h);
        sy += std::sin(2 * kPi * h);
        if (isRedHue(h) && sat >= cfg.saturatedRedSaturation)
            r.saturatedRed = true;
    }
    r.resultant = std::hypot(sx, sy) / static_cast<double>(hues.size());
    if (r.resultant > 1e-9) {
        double mean = std::atan2(sy, sx) / (2 * kPi);
        if (mean < 0) mean += 1;
        r.meanHue = mean;
    }
    bool hasRed = false, hasGreen = false;
    for (std::size_t i = 0; i < hues.size(); ++i) {
        hasRed |= isRedHue(hues[i]);
        hasGreen |= isGreenHue(hues[i]);
        for (std::size_t j = i + 1; j < hues.size(); ++j) {
            const double d = d2::hueDistance(hues[i], hues[j]);
            if (r.minSeparation < 0 || d < r.minSeparation)
                r.minSeparation = d;
            if (d <= 1e-9) r.duplicateHues = true;
            else if (d < cfg.muddySeparation) r.muddyHues = true;
            // Near-complementary pair at full saturation/contrast:
            // the classic vibrating-edge combination.
            if (d > 0.45 && sat >= cfg.vibrationSaturation &&
                contrast >= cfg.vibrationContrast)
                r.complementaryVibration = true;
        }
    }
    r.redGreenPair = hasRed && hasGreen && sat >= cfg.vibrationSaturation;
    double score = 1.0;
    if (r.duplicateHues) {
        score -= 0.1; r.codes.push_back("palette:duplicate_hues");
    }
    if (r.muddyHues) {
        score -= 0.2; r.codes.push_back("palette:muddy_close_hues");
    }
    if (r.complementaryVibration) {
        score -= 0.3;
        r.codes.push_back("palette:complementary_vibration");
    }
    if (r.redGreenPair) {
        score -= 0.25; r.codes.push_back("palette:red_green_pair");
    }
    if (r.saturatedRed) {
        score -= intent.strobeHz > 0 ? 0.3 : 0.1;
        r.codes.push_back(intent.strobeHz > 0
                              ? "palette:saturated_red_strobe"
                              : "palette:saturated_red");
    }
    r.legibility = d2::clamp01(score);
    if (r.codes.empty() ||
        (r.codes.size() == 1 && r.invalidHues))
        r.codes.push_back("palette:legible");
    return r;
}

void PaletteMemory::observe(const d2::Intent& granted,
                            d3::Situation19 kind) {
    if (kind == d3::Situation19::Emergency || d3::isHouse19(kind)) return;
    if (!(granted.intensity > 0)) return;  // blackout is not a colour
    const PaletteReport r = analyzePalette(granted, cfg_);
    if (r.meanHue < 0) return;
    hues_.push_back(r.meanHue);
    while (hues_.size() > cfg_.monotonyWindow) hues_.pop_front();
}

MonotonyReport PaletteMemory::monotony() const {
    MonotonyReport m;
    m.samples = hues_.size();
    if (hues_.empty()) {
        m.codes.push_back("palette:monotony_no_samples");
        return m;
    }
    // Dominant family = hue with the most neighbours within tolerance
    // (circular). Ties resolve to the earliest such hue: deterministic.
    std::size_t best = 0;
    for (double h : hues_) {
        std::size_t count = 0;
        for (double o : hues_)
            if (d2::hueDistance(h, o) <= cfg_.monotonyHueTolerance)
                ++count;
        if (count > best) { best = count; m.dominantHue = h; }
    }
    m.share = static_cast<double>(best) /
              static_cast<double>(hues_.size());
    m.monotonous = hues_.size() >= cfg_.monotonyMinSamples &&
                   m.share >= cfg_.monotonyShare;
    m.codes.push_back(m.monotonous ? "palette:monotonous"
                                   : "palette:varied");
    return m;
}

std::string PaletteMemory::serialize() const {
    std::ostringstream os;
    os << "lumen-palette8 1 " << hues_.size() << "\n";
    char buf[64];
    for (double h : hues_) {
        std::snprintf(buf, sizeof buf, "%.17g\n", h);
        os << buf;
    }
    return os.str();
}

std::optional<PaletteMemory> PaletteMemory::parse(const std::string& text,
                                                  PaletteConfig cfg,
                                                  std::string* err) {
    auto fail = [&](const char* e) -> std::optional<PaletteMemory> {
        if (err) *err = e;
        return std::nullopt;
    };
    std::istringstream is(text);
    std::string tag;
    int version = 0;
    std::size_t count = 0;
    if (!(is >> tag >> version >> count) || tag != "lumen-palette8" ||
        version != 1)
        return fail("palette_parse_header");
    PaletteMemory mem(cfg);
    if (count > mem.cfg_.monotonyWindow) return fail("palette_parse_count");
    for (std::size_t i = 0; i < count; ++i) {
        double h = -1;
        if (!(is >> h) || !std::isfinite(h) || h < 0 || h >= 1)
            return fail("palette_parse_hue");
        mem.hues_.push_back(h);
    }
    std::string extra;
    if (is >> extra) return fail("palette_parse_trailing");
    return mem;
}

GuardedPalette applyPalette(const d2::Intent& granted,
                            d3::Situation19 kind,
                            const PaletteConfig& cfgIn,
                            const PaletteMemory* memory) {
    const PaletteConfig cfg = cfgIn.valid() ? cfgIn : PaletteConfig{};
    GuardedPalette out;
    out.intent = granted;
    out.report = analyzePalette(granted, cfg);
    if (memory) out.monotony = memory->monotony();
    for (auto& c : out.report.codes) out.codes.push_back(c);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("palette:emergency_passthrough");
        return out;
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("palette:house_passthrough");
        return out;
    }
    if (!(granted.intensity > 0)) {
        out.codes.push_back("palette:blackout_held");
        return out;
    }
    const bool clash = out.report.complementaryVibration ||
                       out.report.redGreenPair ||
                       (out.report.saturatedRed && granted.strobeHz > 0);
    if (clash) {
        if (out.intent.saturation > cfg.clashSaturationCap) {
            out.intent.saturation = cfg.clashSaturationCap;
            out.codes.push_back("palette:saturation_capped");
        }
        if (out.intent.contrast > cfg.clashContrastCap) {
            out.intent.contrast = cfg.clashContrastCap;
            out.codes.push_back("palette:contrast_capped");
        }
    }
    if (memory && out.monotony.monotonous) {
        out.intent.saturation *= cfg.monotonySaturationFactor;
        out.codes.push_back("palette:monotony_desaturated");
    }
    out.intent.normalize();
    return out;
}

} // namespace lumen::director8
