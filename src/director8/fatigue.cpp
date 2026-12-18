#include "lumen/director8/fatigue.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::director8 {
namespace {
double clean(double v) { return std::isfinite(v) ? d2::clamp01(v) : 0; }
bool isRestKind(d3::Situation19 k) {
    return d3::isHouse19(k) || k == d3::Situation19::Speech ||
           k == d3::Situation19::Applause ||
           k == d3::Situation19::Silence;
}
} // namespace

bool FatigueConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!d2::finite01(loadThreshold) || loadThreshold <= 0)
        return fail("fatigue_load_threshold");
    if (!d2::finite01(restLoadCeiling) ||
        restLoadCeiling >= loadThreshold)
        return fail("fatigue_rest_ceiling");
    if (!std::isfinite(streakLimitSec) || streakLimitSec <= 0 ||
        streakLimitSec > 86400)
        return fail("fatigue_streak_limit");
    if (!std::isfinite(restNeededSec) || restNeededSec <= 0 ||
        restNeededSec > 86400)
        return fail("fatigue_rest_needed");
    if (!d2::finite01(softStartRatio) || softStartRatio >= 1)
        return fail("fatigue_soft_start");
    if (!d2::finite01(derateFactor) || derateFactor <= 0)
        return fail("fatigue_derate_factor");
    if (!d2::finite01(movementFactor))
        return fail("fatigue_movement_factor");
    if (!d2::finite01(speechFactorFloor) || speechFactorFloor <= 0)
        return fail("fatigue_speech_floor");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("fatigue_max_dt");
    return true;
}

double visualLoad(const d2::Intent& in) {
    const double intensity = clean(in.intensity);
    const double speed = clean(in.movementSpeed);
    const double amplitude = clean(in.movementAmplitude);
    const double strobe = std::isfinite(in.strobeHz)
        ? std::clamp(in.strobeHz, 0.0, 3.0) / 3.0 : 0;
    // Intensity dominates; movement and strobe add on top, so a
    // bright static look loads less than a bright chasing strobe.
    return intensity * (0.7 + 0.3 * speed * amplitude) + 0.3 * strobe *
           intensity;
}

FatigueState VisualFatigue::makeState(std::vector<std::string> codes) const {
    FatigueState s;
    s.load = lastLoad_;
    s.streakSec = streakSec_;
    s.restAccumulatedSec = restAccumSec_;
    s.totalHighSec = totalHighSec_;
    s.totalRestSec = totalRestSec_;
    s.resting = resting_;
    s.latchCount = latchCount_;
    s.codes = std::move(codes);
    return s;
}

FatigueState VisualFatigue::state() const { return makeState({}); }

VisualFatigue::Guarded VisualFatigue::gate(const d2::Intent& granted,
                                           d3::Situation19 kind) const {
    Guarded out;
    out.intent = granted;
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("fatigue:emergency_passthrough");
        return out;
    }
    double factor = 1.0;
    if (resting_) {
        factor = cfg_.derateFactor;
    } else {
        const double ratio = streakSec_ / cfg_.streakLimitSec;
        if (ratio > cfg_.softStartRatio) {
            const double t = std::min(
                1.0, (ratio - cfg_.softStartRatio) /
                         (1.0 - cfg_.softStartRatio));
            factor = 1.0 - t * (1.0 - cfg_.derateFactor);
        }
    }
    if (d3::isHouse19(kind)) {
        if (resting_ && out.intent.strobeHz > 0) {
            out.intent.strobeHz = 0;
            out.codes.push_back("fatigue:house_strobe_removed_resting");
            if (out.intent.movement == d2::Movement::StrobeBurst)
                out.intent.movement = d2::Movement::BeatPulse;
        }
        if (factor < 1.0)
            out.codes.push_back("fatigue:house_never_dimmed");
        out.intent.normalize();
        return out;
    }
    if (kind == d3::Situation19::Speech)
        factor = std::max(factor, cfg_.speechFactorFloor);
    out.appliedFactor = factor;
    if (resting_ && out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        out.codes.push_back("fatigue:strobe_removed_resting");
        if (out.intent.movement == d2::Movement::StrobeBurst)
            out.intent.movement = d2::Movement::BeatPulse;
    }
    if (factor < 1.0) {
        out.intent.intensity *= factor;
        const double moveFactor = resting_
            ? std::min(factor, cfg_.movementFactor) : factor;
        out.intent.movementSpeed *= moveFactor;
        out.intent.movementAmplitude *= moveFactor;
        out.codes.push_back(resting_ ? "fatigue:rest_derated"
                                     : "fatigue:streak_soft_derated");
    }
    out.intent.normalize();
    return out;
}

FatigueState VisualFatigue::observe(const d2::Intent& shown,
                                    d3::Situation19 kind, double dtSec) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("fatigue:emergency_exempt_no_rest_credit");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        dt = 0;
        codes.push_back("fatigue:invalid_dt_ignored");
    } else if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("fatigue:dt_clamped");
    }
    lastLoad_ = visualLoad(shown);
    const bool rest = isRestKind(kind) ||
                      lastLoad_ <= cfg_.restLoadCeiling;
    const bool high = !rest && lastLoad_ >= cfg_.loadThreshold;
    if (high) {
        streakSec_ += dt;
        totalHighSec_ += dt;
        if (!resting_) restAccumSec_ = 0;
        // While latched, high load pauses rest credit (it does not
        // erase calm time already banked).
    } else if (rest) {
        totalRestSec_ += dt;
        if (resting_) {
            restAccumSec_ += dt;
        } else {
            // Genuine calm breaks the streak outright.
            streakSec_ = 0;
            restAccumSec_ = 0;
        }
    } else {
        // Middle load: streak decays at half rate, no rest credit.
        streakSec_ = std::max(0.0, streakSec_ - 0.5 * dt);
        codes.push_back("fatigue:mid_load_streak_decay");
    }
    if (!resting_ && streakSec_ >= cfg_.streakLimitSec) {
        resting_ = true;
        ++latchCount_;
        restAccumSec_ = 0;
        codes.push_back("fatigue:rest_latch_engaged");
    } else if (resting_ && restAccumSec_ >= cfg_.restNeededSec) {
        resting_ = false;
        streakSec_ = 0;
        restAccumSec_ = 0;
        codes.push_back("fatigue:rest_latch_cleared");
    }
    if (resting_) codes.push_back("fatigue:resting");
    return makeState(std::move(codes));
}

void VisualFatigue::reset() {
    streakSec_ = restAccumSec_ = totalHighSec_ = totalRestSec_ = 0;
    lastLoad_ = 0;
    resting_ = false;
    latchCount_ = 0;
}

std::string VisualFatigue::summary() const {
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "fatigue streak %.1fs/%.1fs resting %d latches %d "
                  "high %.1fs rest %.1fs load %.3f",
                  streakSec_, cfg_.streakLimitSec, resting_ ? 1 : 0,
                  latchCount_, totalHighSec_, totalRestSec_, lastLoad_);
    return buf;
}

std::string VisualFatigue::serialize() const {
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "lumen-fatigue8 1 %.17g %.17g %.17g %.17g %d %d\n",
                  streakSec_, restAccumSec_, totalHighSec_,
                  totalRestSec_, resting_ ? 1 : 0, latchCount_);
    return buf;
}

std::optional<VisualFatigue> VisualFatigue::parse(const std::string& text,
                                                  FatigueConfig cfg,
                                                  std::string* err) {
    auto fail = [&](const char* e) -> std::optional<VisualFatigue> {
        if (err) *err = e;
        return std::nullopt;
    };
    std::istringstream is(text);
    std::string tag;
    int version = 0, resting = -1, latches = -1;
    VisualFatigue f(cfg);
    if (!(is >> tag >> version >> f.streakSec_ >> f.restAccumSec_ >>
          f.totalHighSec_ >> f.totalRestSec_ >> resting >> latches) ||
        tag != "lumen-fatigue8" || version != 1 ||
        (resting != 0 && resting != 1) || latches < 0)
        return fail("fatigue_parse_header");
    for (double v : {f.streakSec_, f.restAccumSec_, f.totalHighSec_,
                     f.totalRestSec_})
        if (!std::isfinite(v) || v < 0) return fail("fatigue_parse_value");
    std::string extra;
    if (is >> extra) return fail("fatigue_parse_trailing");
    f.resting_ = resting == 1;
    f.latchCount_ = latches;
    return f;
}

} // namespace lumen::director8
