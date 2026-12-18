#include "lumen/director10/curfew.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::director10 {
namespace {
bool blackoutOf(const d2::Intent& in) {
    return std::isfinite(in.intensity) && in.intensity <= 0;
}
void downgradeStrobe(d2::Intent& in) {
    if (in.strobeHz <= 0 && in.movement == d2::Movement::StrobeBurst)
        in.movement = d2::Movement::BeatPulse;
}
int wrapDay(int m) { return ((m % 1440) + 1440) % 1440; }
} // namespace

const char* toString(CurfewPhase p) {
    switch (p) {
        case CurfewPhase::UnknownTime: return "unknown_time";
        case CurfewPhase::BeforeRamp: return "before_ramp";
        case CurfewPhase::Ramping: return "ramping";
        case CurfewPhase::AfterCurfew: return "after_curfew";
    }
    return "unknown_time";
}
std::optional<CurfewPhase> parseCurfewPhase(const std::string& id) {
    for (CurfewPhase p : {CurfewPhase::UnknownTime, CurfewPhase::BeforeRamp,
                          CurfewPhase::Ramping, CurfewPhase::AfterCurfew})
        if (id == toString(p)) return p;
    return std::nullopt;
}

std::optional<int> parseClockMinute(const std::string& text) {
    if (text.size() != 5 || text[2] != ':') return std::nullopt;
    for (int i : {0, 1, 3, 4})
        if (text[i] < '0' || text[i] > '9') return std::nullopt;
    int hh = (text[0] - '0') * 10 + (text[1] - '0');
    int mm = (text[3] - '0') * 10 + (text[4] - '0');
    if (hh > 23 || mm > 59) return std::nullopt;
    return hh * 60 + mm;
}
std::string formatClockMinute(int minuteOfDay) {
    int m = wrapDay(minuteOfDay);
    char buf[16];  // wrapped values are 2-digit; slack silences -Wformat-truncation
    std::snprintf(buf, sizeof buf, "%02d:%02d", m / 60, m % 60);
    return buf;
}

bool CurfewConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (curfewMinute < 0 || curfewMinute >= 1440)
        return fail("curfew_minute");
    if (rampMinutes < 0 || rampMinutes > 720) return fail("curfew_ramp");
    if (afterWindowMinutes < 0 || afterWindowMinutes > 1439 ||
        rampMinutes + afterWindowMinutes >= 1440)
        return fail("curfew_after_window");
    if (!d2::finite01(floorFactor) || floorFactor <= 0)
        return fail("curfew_floor_factor");
    if (!d2::finite01(speechFactorFloor) || speechFactorFloor < floorFactor)
        return fail("curfew_speech_floor");
    if (!d2::finite01(audienceCapAfter)) return fail("curfew_audience_cap");
    if (!d2::finite01(movementCapAfter)) return fail("curfew_movement_cap");
    if (!std::isfinite(strobeCapAfterHz) || strobeCapAfterHz < 0 ||
        strobeCapAfterHz > 30)
        return fail("curfew_strobe_after");
    if (!std::isfinite(strobeCapRampStartHz) ||
        strobeCapRampStartHz < strobeCapAfterHz ||
        strobeCapRampStartHz > 30)
        return fail("curfew_strobe_ramp");
    return true;
}

CurfewVerdict curfewVerdict(int minuteOfDay, const CurfewConfig& cfgIn) {
    CurfewConfig cfg = cfgIn.valid() ? cfgIn : CurfewConfig{};
    CurfewVerdict v;
    if (minuteOfDay < 0 || minuteOfDay >= 1440) return v;  // unknown
    int since = wrapDay(minuteOfDay - cfg.curfewMinute);
    int until = wrapDay(cfg.curfewMinute - minuteOfDay);
    v.minutesSinceCurfew = since;
    v.minutesToCurfew = until;
    // The ramp window wins over a wide after-window: the minutes
    // just before tonight's curfew are ramping, never "after"
    // yesterday's. (since+until is 1440 away from curfew itself,
    // so the two windows can only meet through configuration.)
    if (until == 0 || (until > cfg.rampMinutes &&
                       since <= cfg.afterWindowMinutes)) {
        v.phase = CurfewPhase::AfterCurfew;
        v.minutesToCurfew = 0;
        v.factor = cfg.floorFactor;
        v.audienceCap = cfg.audienceCapAfter;
        v.movementCap = cfg.movementCapAfter;
        v.strobeCapHz = cfg.strobeCapAfterHz;
        return v;
    }
    if (cfg.rampMinutes == 0 || until > cfg.rampMinutes) {
        v.phase = CurfewPhase::BeforeRamp;
        return v;
    }
    // Ramping: t=1 at ramp start (no tightening), t=0 at curfew.
    double t = static_cast<double>(until) / cfg.rampMinutes;
    v.phase = CurfewPhase::Ramping;
    v.factor = cfg.floorFactor + (1.0 - cfg.floorFactor) * t;
    v.audienceCap = cfg.audienceCapAfter + (1.0 - cfg.audienceCapAfter) * t;
    v.movementCap = cfg.movementCapAfter + (1.0 - cfg.movementCapAfter) * t;
    v.strobeCapHz = cfg.strobeCapAfterHz +
                    (cfg.strobeCapRampStartHz - cfg.strobeCapAfterHz) * t;
    return v;
}

GuardedCurfew applyCurfew(const d2::Intent& granted, d3::Situation19 kind,
                          int minuteOfDay, const CurfewConfig& cfgIn) {
    CurfewConfig cfg = cfgIn.valid() ? cfgIn : CurfewConfig{};
    GuardedCurfew out;
    out.intent = granted;
    out.verdict = curfewVerdict(minuteOfDay, cfg);
    const CurfewVerdict& v = out.verdict;
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("curfew:emergency_passthrough");
        return out;
    }
    if (v.phase == CurfewPhase::UnknownTime) {
        out.codes.push_back("curfew:time_unknown");
        return out;
    }
    if (v.phase == CurfewPhase::BeforeRamp) {
        out.codes.push_back("curfew:before_ramp");
        return out;
    }
    if (v.strobeCapHz >= 0 && std::isfinite(out.intent.strobeHz) &&
        out.intent.strobeHz > v.strobeCapHz) {
        out.intent.strobeHz = v.strobeCapHz;
        downgradeStrobe(out.intent);
        out.codes.push_back(v.strobeCapHz == 0 ? "curfew:strobe_removed"
                                               : "curfew:strobe_capped");
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("curfew:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("curfew:blackout_held");
        return out;
    }
    double factor = v.factor;
    if (kind == d3::Situation19::Speech && factor < cfg.speechFactorFloor) {
        factor = cfg.speechFactorFloor;
        out.codes.push_back("curfew:speech_floor_applied");
    }
    if (std::isfinite(out.intent.intensity) && factor < 1.0) {
        out.intent.intensity *= factor;
        out.codes.push_back(v.phase == CurfewPhase::AfterCurfew
                                ? "curfew:after_curfew_derated"
                                : "curfew:ramp_derated");
    }
    auto cap = [&](double& field, double ceiling, const char* code) {
        if (std::isfinite(field) && field > ceiling) {
            field = ceiling;
            out.codes.push_back(code);
        }
    };
    cap(out.intent.movementSpeed, v.movementCap, "curfew:movement_capped");
    cap(out.intent.movementAmplitude, v.movementCap,
        "curfew:movement_capped");
    auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
    if (aud != out.intent.zoneWeights.end())
        cap(aud->second, v.audienceCap, "curfew:audience_capped");
    if (out.codes.empty()) out.codes.push_back("curfew:within_spill_budget");
    return out;
}

} // namespace lumen::director10
