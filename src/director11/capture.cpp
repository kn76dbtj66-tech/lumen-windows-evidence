#include "lumen/director11/capture.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director11 {
namespace {
bool blackoutOf(const d2::Intent& in) {
    return std::isfinite(in.intensity) && in.intensity <= 0;
}
void capField(double& field, double ceiling, const char* code,
              std::vector<std::string>& codes) {
    if (std::isfinite(field) && field > ceiling) {
        field = ceiling;
        codes.push_back(code);
    }
}
bool fpsKnown(const CaptureInput& in) {
    return in.known && std::isfinite(in.fps) && in.fps >= 12 &&
           in.fps <= 240;
}
// 25-family rates belong on 50 Hz mains, 30-family on 60 Hz;
// 24-family is mains-agnostic (cinema). Anything else clashes.
bool mainsMismatch(const CaptureInput& in) {
    if (in.mainsHz != 50 && in.mainsHz != 60) return true;
    bool fam25 = std::abs(in.fps - 25) < 1 || std::abs(in.fps - 50) < 1;
    bool fam30 = std::abs(in.fps - 29.97) < 1 ||
                 std::abs(in.fps - 30) < 1 ||
                 std::abs(in.fps - 59.94) < 1 ||
                 std::abs(in.fps - 60) < 1;
    if (fam25) return in.mainsHz != 50;
    if (fam30) return in.mainsHz != 60;
    return false;
}
} // namespace

bool CaptureConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!d2::finite01(strobeFractionOfFps) || strobeFractionOfFps <= 0)
        return fail("capture_strobe_fraction");
    if (!std::isfinite(aliasToleranceHz) || aliasToleranceHz < 0 ||
        aliasToleranceHz > 5)
        return fail("capture_alias_tolerance");
    if (!d2::finite01(mismatchFactor) || mismatchFactor <= 0)
        return fail("capture_mismatch_factor");
    for (double cap : {sdrSaturationCap, sdrContrastCap,
                       ledWallContrastCap, skinSaturationCap,
                       rollingMovementSpeedCap})
        if (!d2::finite01(cap)) return fail("capture_caps");
    return true;
}

bool isStandardFps(double fps) {
    if (!std::isfinite(fps)) return false;
    for (double stdFps : {23.976, 24.0, 25.0, 29.97, 30.0, 48.0, 50.0,
                          59.94, 60.0})
        if (std::abs(fps - stdFps) <= 0.01) return true;
    return false;
}

CaptureVerdict captureVerdict(const CaptureInput& in,
                              const CaptureConfig& cfgIn) {
    CaptureConfig cfg = cfgIn.valid() ? cfgIn : CaptureConfig{};
    CaptureVerdict v;
    v.known = fpsKnown(in);
    if (!v.known) return v;
    v.standardFps = isStandardFps(in.fps);
    v.mainsMismatch = mainsMismatch(in);
    v.strobeCapHz = in.fps * cfg.strobeFractionOfFps;
    if (v.mainsMismatch) v.strobeCapHz *= cfg.mismatchFactor;
    return v;
}

double aliasSafeStrobeHz(double requestedHz, const CaptureInput& in,
                         const CaptureConfig& cfgIn) {
    CaptureConfig cfg = cfgIn.valid() ? cfgIn : CaptureConfig{};
    if (!std::isfinite(requestedHz) || requestedHz <= 0) return 0;
    CaptureVerdict v = captureVerdict(in, cfg);
    if (!v.known) return requestedHz;  // unknown: caller labels it
    double r = std::min(requestedHz, v.strobeCapHz);
    // Snap down out of fps/k alias bands: a strobe on a frame-rate
    // subharmonic beats or freezes on camera. Only ever downward.
    for (int k = 2; k <= 8; ++k) {
        double centre = in.fps / k;
        if (centre > v.strobeCapHz + cfg.aliasToleranceHz) continue;
        if (std::abs(r - centre) < cfg.aliasToleranceHz)
            r = std::max(0.0, centre - cfg.aliasToleranceHz);
    }
    return std::min(r, requestedHz);
}

GuardedCapture applyCapture(const d2::Intent& granted,
                            d3::Situation19 kind,
                            const CaptureInput& in,
                            const CaptureConfig& cfgIn) {
    CaptureConfig cfg = cfgIn.valid() ? cfgIn : CaptureConfig{};
    GuardedCapture out;
    out.intent = granted;
    out.verdict = captureVerdict(in, cfg);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("capture:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back(in.known ? "capture:invalid_input_labelled"
                                     : "capture:chain_unknown");
        return out;
    }
    if (!out.verdict.standardFps)
        out.codes.push_back("capture:nonstandard_fps_labelled");
    if (out.verdict.mainsMismatch)
        out.codes.push_back("capture:mains_mismatch_labelled");
    // Strobe cap + alias snap bind every non-emergency kind.
    if (std::isfinite(out.intent.strobeHz) && out.intent.strobeHz > 0) {
        double safe = aliasSafeStrobeHz(out.intent.strobeHz, in, cfg);
        if (safe < out.intent.strobeHz) {
            bool snapped = safe < std::min(out.intent.strobeHz,
                                           out.verdict.strobeCapHz);
            out.intent.strobeHz = safe;
            if (safe <= 0 &&
                out.intent.movement == d2::Movement::StrobeBurst)
                out.intent.movement = d2::Movement::BeatPulse;
            out.codes.push_back(snapped ? "capture:strobe_alias_snapped"
                                        : "capture:strobe_capped_fps");
        }
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("capture:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("capture:blackout_held");
        return out;
    }
    if (!in.hdr) {
        capField(out.intent.saturation, cfg.sdrSaturationCap,
                 "capture:saturation_capped_sdr", out.codes);
        capField(out.intent.contrast, cfg.sdrContrastCap,
                 "capture:contrast_capped_sdr", out.codes);
    }
    if (in.ledWall)
        capField(out.intent.contrast, cfg.ledWallContrastCap,
                 "capture:contrast_capped_led_wall", out.codes);
    if (kind == d3::Situation19::Speech ||
        kind == d3::Situation19::Solo)
        capField(out.intent.saturation, cfg.skinSaturationCap,
                 "capture:saturation_capped_skin_tone", out.codes);
    if (in.rollingShutter)
        capField(out.intent.movementSpeed, cfg.rollingMovementSpeedCap,
                 "capture:movement_capped_rolling_shutter", out.codes);
    if (out.codes.empty())
        out.codes.push_back("capture:within_capture_budget");
    return out;
}

} // namespace lumen::director11
