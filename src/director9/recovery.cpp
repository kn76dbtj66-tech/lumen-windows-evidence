#include "lumen/director9/recovery.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::director9 {

const char* toString(Disturbance d) {
    switch (d) {
        case Disturbance::None: return "none";
        case Disturbance::CrowdSurge: return "crowd_surge";
        case Disturbance::Medical: return "medical";
        case Disturbance::TechnicalFault: return "technical_fault";
        case Disturbance::Weather: return "weather";
        case Disturbance::Security: return "security";
    }
    return "none";
}

std::optional<Disturbance> parseDisturbance(const std::string& id) {
    for (Disturbance d : {Disturbance::None, Disturbance::CrowdSurge,
                          Disturbance::Medical, Disturbance::TechnicalFault,
                          Disturbance::Weather, Disturbance::Security})
        if (id == toString(d)) return d;
    return std::nullopt;
}

bool isSevere(Disturbance d) {
    return d == Disturbance::Medical || d == Disturbance::Security;
}

bool RecoveryConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!d2::finite01(calmFactor) || calmFactor <= 0)
        return fail("recovery_calm_factor");
    if (!d2::finite01(movementFactor)) return fail("recovery_movement_factor");
    if (!d2::finite01(audienceCap)) return fail("recovery_audience_cap");
    if (!std::isfinite(minTransitionSec) || minTransitionSec < 0 ||
        minTransitionSec > 30)
        return fail("recovery_transition");
    if (timedHoldMs <= 0 || timedHoldMs > 24LL * 3600 * 1000)
        return fail("recovery_timed_hold");
    if (rampMs < 0 || rampMs > 3600LL * 1000)
        return fail("recovery_ramp");
    return true;
}

double RecoveryGuard::factorAt(std::int64_t nowMs, bool* ramping) const {
    *ramping = false;
    if (disturbance_ == Disturbance::None) return 1.0;
    if (isSevere(disturbance_)) return cfg_.calmFactor;
    const std::int64_t elapsed = nowMs - sinceMs_;
    if (elapsed < cfg_.timedHoldMs) return cfg_.calmFactor;
    if (cfg_.rampMs == 0 || elapsed >= cfg_.timedHoldMs + cfg_.rampMs)
        return 1.0;
    *ramping = true;
    const double t = static_cast<double>(elapsed - cfg_.timedHoldMs) /
                     static_cast<double>(cfg_.rampMs);
    return cfg_.calmFactor + t * (1.0 - cfg_.calmFactor);
}

RecoveryState RecoveryGuard::state(std::int64_t nowMs) const {
    RecoveryState s;
    bool ramping = false;
    s.factor = factorAt(nowMs, &ramping);
    s.ramping = ramping;
    s.active = disturbance_ != Disturbance::None && s.factor < 1.0;
    s.disturbance = s.active || ramping ? disturbance_ : Disturbance::None;
    s.severe = isSevere(disturbance_) && s.active;
    s.sinceMs = disturbance_ == Disturbance::None ? -1 : sinceMs_;
    s.reportCount = reports_;
    s.clearCount = clears_;
    if (!s.active && disturbance_ != Disturbance::None &&
        !isSevere(disturbance_))
        s.codes.push_back("recovery:timed_hold_expired");
    return s;
}

std::vector<std::string> RecoveryGuard::report(Disturbance d,
                                               std::int64_t nowMs) {
    if (d == Disturbance::None) return {"recovery:report_none_ignored"};
    ++reports_;
    if (disturbance_ != Disturbance::None && isSevere(disturbance_) &&
        !isSevere(d))
        return {"recovery:severe_latch_not_downgraded"};
    const bool escalating = disturbance_ != Disturbance::None &&
                            !isSevere(disturbance_) && isSevere(d);
    const bool extending = disturbance_ == d;
    disturbance_ = d;
    sinceMs_ = nowMs;  // every report re-arms the hold from now
    if (escalating) return {"recovery:escalated_to_severe"};
    if (extending) return {"recovery:hold_extended"};
    return {isSevere(d) ? "recovery:severe_latched"
                        : "recovery:timed_hold_started"};
}

bool RecoveryGuard::clear(std::int64_t nowMs, bool operatorConfirmed,
                          std::vector<std::string>* codes) {
    auto push = [&](const char* c) { if (codes) codes->push_back(c); };
    (void)nowMs;
    if (disturbance_ == Disturbance::None) {
        push("recovery:clear_nothing_active");
        return false;
    }
    if (isSevere(disturbance_) && !operatorConfirmed) {
        push("recovery:severe_clear_refused_unconfirmed");
        return false;
    }
    disturbance_ = Disturbance::None;
    sinceMs_ = -1;
    ++clears_;
    push("recovery:cleared_by_operator");
    return true;
}

RecoveryGuard::Guarded RecoveryGuard::gate(const d2::Intent& granted,
                                           d3::Situation19 kind,
                                           std::int64_t nowMs) const {
    Guarded out;
    out.intent = granted;
    out.state = state(nowMs);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("recovery:emergency_passthrough");
        return out;
    }
    if (!out.state.active) {
        out.codes.push_back("recovery:inactive");
        for (auto& c : out.state.codes) out.codes.push_back(c);
        return out;
    }
    if (out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        out.codes.push_back("recovery:strobe_removed");
    }
    if (out.intent.movement == d2::Movement::StrobeBurst)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("recovery:house_never_dimmed");
        return out;
    }
    if (!std::isfinite(granted.intensity) || granted.intensity <= 0) {
        out.codes.push_back("recovery:blackout_held");
        return out;
    }
    out.intent.intensity *= out.state.factor;
    out.codes.push_back(out.state.ramping ? "recovery:ramping_back"
                                          : "recovery:calm_hold");
    // Movement/audience caps ease with the same ramp progress.
    const double ease = (out.state.factor - cfg_.calmFactor) /
                        std::max(1e-9, 1.0 - cfg_.calmFactor);
    const double moveFactor =
        cfg_.movementFactor + ease * (1.0 - cfg_.movementFactor);
    out.intent.movementSpeed *= moveFactor;
    out.intent.movementAmplitude *= moveFactor;
    auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
    if (aud != out.intent.zoneWeights.end()) {
        const double cap = cfg_.audienceCap + ease * (1.0 - cfg_.audienceCap);
        if (aud->second > cap) {
            aud->second = cap;
            out.codes.push_back("recovery:audience_capped");
        }
    }
    if (!out.state.ramping &&
        out.intent.transitionSec < cfg_.minTransitionSec) {
        out.intent.transitionSec = cfg_.minTransitionSec;
        if (out.intent.transition == d2::Transition::Snap)
            out.intent.transition = d2::Transition::Fade;
        out.codes.push_back("recovery:calm_fade_floor");
    }
    return out;
}

void RecoveryGuard::resetNonSevere() {
    if (!isSevere(disturbance_)) {
        disturbance_ = Disturbance::None;
        sinceMs_ = -1;
    }
}
void RecoveryGuard::resetAll() {
    disturbance_ = Disturbance::None;
    sinceMs_ = -1;
    reports_ = clears_ = 0;
}

std::string RecoveryGuard::serialize() const {
    char buf[256];
    std::snprintf(buf, sizeof buf, "lumen-recovery9 1 %s %lld %d %d\n",
                  toString(disturbance_),
                  static_cast<long long>(sinceMs_), reports_, clears_);
    return buf;
}

std::optional<RecoveryGuard> RecoveryGuard::parse(const std::string& text,
                                                  RecoveryConfig cfg,
                                                  std::string* err) {
    auto fail = [&](const char* e) -> std::optional<RecoveryGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    std::istringstream is(text);
    std::string tag, id;
    int version = 0;
    long long since = -2;
    RecoveryGuard g(cfg);
    if (!(is >> tag >> version >> id >> since >> g.reports_ >> g.clears_) ||
        tag != "lumen-recovery9" || version != 1 || g.reports_ < 0 ||
        g.clears_ < 0)
        return fail("recovery_parse_header");
    auto d = parseDisturbance(id);
    if (!d) return fail("recovery_parse_disturbance");
    if (*d == Disturbance::None && since != -1)
        return fail("recovery_parse_since");
    if (*d != Disturbance::None && since < 0)
        return fail("recovery_parse_since");
    std::string extra;
    if (is >> extra) return fail("recovery_parse_trailing");
    g.disturbance_ = *d;
    g.sinceMs_ = since;
    return g;
}

} // namespace lumen::director9
