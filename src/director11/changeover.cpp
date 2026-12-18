#include "lumen/director11/changeover.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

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
} // namespace

const char* toString(ChangeoverPhase p) {
    switch (p) {
        case ChangeoverPhase::Unknown: return "unknown";
        case ChangeoverPhase::Show: return "show";
        case ChangeoverPhase::Changeover: return "changeover";
        case ChangeoverPhase::Soundcheck: return "soundcheck";
        case ChangeoverPhase::LineCheck: return "line_check";
    }
    return "unknown";
}
std::optional<ChangeoverPhase> parseChangeoverPhase(
    const std::string& id) {
    for (ChangeoverPhase p :
         {ChangeoverPhase::Unknown, ChangeoverPhase::Show,
          ChangeoverPhase::Changeover, ChangeoverPhase::Soundcheck,
          ChangeoverPhase::LineCheck})
        if (id == toString(p)) return p;
    return std::nullopt;
}

bool ChangeoverConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    for (double cap : {changeoverIntensityCap, changeoverMovementCap,
                       changeoverSaturationCap, changeoverAudienceCap,
                       soundcheckIntensityCap, soundcheckMovementCap,
                       lineCheckIntensityCap, speechCapFloor,
                       houseWorkLightFloor})
        if (!d2::finite01(cap)) return fail("changeover_caps");
    if (changeoverIntensityCap <= 0 || soundcheckIntensityCap <= 0 ||
        lineCheckIntensityCap <= 0)
        return fail("changeover_caps");
    if (speechCapFloor < changeoverIntensityCap)
        return fail("changeover_speech_floor");
    if (!std::isfinite(lineCheckStrobeCapHz) ||
        lineCheckStrobeCapHz < 0 || lineCheckStrobeCapHz > 30)
        return fail("changeover_strobe_cap");
    if (!d2::finite01(overrunFactor) || overrunFactor <= 0)
        return fail("changeover_overrun_factor");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("changeover_max_dt");
    return true;
}

bool ChangeoverGuard::setPhase(ChangeoverPhase p) {
    if (p == ChangeoverPhase::Unknown || p == phase_) return false;
    phase_ = p;
    ++transitions_;
    return true;
}

ChangeoverState ChangeoverGuard::makeState(
    std::vector<std::string> codes) const {
    ChangeoverState s;
    s.phase = phase_;
    s.showSec = showSec_; s.changeoverSec = changeoverSec_;
    s.soundcheckSec = soundcheckSec_; s.lineCheckSec = lineCheckSec_;
    s.overrunSec = overrunSec_; s.transitions = transitions_;
    s.codes = std::move(codes);
    return s;
}
ChangeoverState ChangeoverGuard::state() const { return makeState({}); }

ChangeoverGuard::Guarded ChangeoverGuard::gate(
    const d2::Intent& granted, d3::Situation19 kind,
    const ChangeoverInput& in) const {
    Guarded out;
    out.intent = granted;
    out.phase = effective(in);
    out.overrun = in.remainingKnown &&
                  std::isfinite(in.minutesRemaining) &&
                  in.minutesRemaining < 0 &&
                  out.phase == ChangeoverPhase::Changeover;
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("changeover:emergency_passthrough");
        return out;
    }
    if (out.phase == ChangeoverPhase::Unknown) {
        out.codes.push_back("changeover:phase_unknown");
        return out;
    }
    if (out.phase == ChangeoverPhase::Show) {
        out.codes.push_back("changeover:show_phase");
        return out;
    }
    // Crew on stage: strobe rules bind every non-emergency kind.
    if (out.phase == ChangeoverPhase::LineCheck) {
        if (std::isfinite(out.intent.strobeHz) &&
            out.intent.strobeHz > cfg_.lineCheckStrobeCapHz) {
            out.intent.strobeHz = cfg_.lineCheckStrobeCapHz;
            if (out.intent.strobeHz <= 0 &&
                out.intent.movement == d2::Movement::StrobeBurst)
                out.intent.movement = d2::Movement::BeatPulse;
            out.codes.push_back("changeover:strobe_capped_line_check");
        }
    } else if (std::isfinite(out.intent.strobeHz) &&
               out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        if (out.intent.movement == d2::Movement::StrobeBurst)
            out.intent.movement = d2::Movement::BeatPulse;
        out.codes.push_back("changeover:strobe_removed_crew");
    }
    // Work-light shortfall is labelled, never raised: house weight
    // below the floor during changeover stays exactly as granted.
    if (out.phase == ChangeoverPhase::Changeover) {
        double houseW = granted.zoneWeight(d2::kZoneHouse, 0.0);
        if (std::isfinite(houseW) &&
            houseW < cfg_.houseWorkLightFloor) {
            out.unmetWorkLight = true;
            out.codes.push_back("changeover:unmet_work_light_demand");
        }
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("changeover:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("changeover:blackout_held");
        return out;
    }
    double intensityCap = cfg_.lineCheckIntensityCap;
    double movementCap = 1.0;
    if (out.phase == ChangeoverPhase::Changeover) {
        intensityCap = cfg_.changeoverIntensityCap;
        movementCap = cfg_.changeoverMovementCap;
    } else if (out.phase == ChangeoverPhase::Soundcheck) {
        intensityCap = cfg_.soundcheckIntensityCap;
        movementCap = cfg_.soundcheckMovementCap;
    }
    if (out.overrun) {
        intensityCap *= cfg_.overrunFactor;
        out.codes.push_back("changeover:overrun_tightened");
    }
    if (kind == d3::Situation19::Speech &&
        intensityCap < cfg_.speechCapFloor) {
        intensityCap = cfg_.speechCapFloor;
        out.codes.push_back("changeover:speech_cap_floor_applied");
    }
    capField(out.intent.intensity, intensityCap,
             "changeover:intensity_capped_crew", out.codes);
    capField(out.intent.movementSpeed, movementCap,
             "changeover:movement_capped_crew", out.codes);
    capField(out.intent.movementAmplitude, movementCap,
             "changeover:movement_capped_crew", out.codes);
    if (out.phase == ChangeoverPhase::Changeover) {
        capField(out.intent.saturation, cfg_.changeoverSaturationCap,
                 "changeover:saturation_capped_crew", out.codes);
        auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
        if (aud != out.intent.zoneWeights.end())
            capField(aud->second, cfg_.changeoverAudienceCap,
                     "changeover:audience_capped_crew", out.codes);
    }
    if (out.codes.empty())
        out.codes.push_back("changeover:within_crew_budget");
    return out;
}

ChangeoverState ChangeoverGuard::observe(d3::Situation19 kind,
                                         double dtSec,
                                         const ChangeoverInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("changeover:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("changeover:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("changeover:dt_clamped");
    }
    switch (effective(in)) {
        case ChangeoverPhase::Show: showSec_ += dt; break;
        case ChangeoverPhase::Changeover: changeoverSec_ += dt; break;
        case ChangeoverPhase::Soundcheck: soundcheckSec_ += dt; break;
        case ChangeoverPhase::LineCheck: lineCheckSec_ += dt; break;
        case ChangeoverPhase::Unknown:
            codes.push_back("changeover:phase_unknown_not_counted");
            break;
    }
    if (in.remainingKnown && std::isfinite(in.minutesRemaining) &&
        in.minutesRemaining < 0 &&
        effective(in) == ChangeoverPhase::Changeover) {
        overrunSec_ += dt;
        codes.push_back("changeover:overrun");
    }
    return makeState(std::move(codes));
}

void ChangeoverGuard::reset() {
    phase_ = ChangeoverPhase::Unknown;
    showSec_ = changeoverSec_ = soundcheckSec_ = lineCheckSec_ = 0;
    overrunSec_ = 0;
    transitions_ = 0;
}

std::string ChangeoverGuard::summary() const {
    std::ostringstream os;
    os << "changeover phase " << toString(phase_) << " (show "
       << std::fixed << std::setprecision(1) << showSec_
       << "s, changeover " << changeoverSec_ << "s, soundcheck "
       << soundcheckSec_ << "s, line check " << lineCheckSec_
       << "s, overrun " << overrunSec_
       << "s; caller-reported, not sensed)";
    return os.str();
}

std::string ChangeoverGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-changeover11 1 " << toString(phase_) << ' '
       << std::setprecision(17) << showSec_ << ' ' << changeoverSec_
       << ' ' << soundcheckSec_ << ' ' << lineCheckSec_ << ' '
       << overrunSec_ << ' ' << transitions_;
    return os.str();
}

std::optional<ChangeoverGuard> ChangeoverGuard::parse(
    const std::string& text, ChangeoverConfig cfg, std::string* err) {
    auto fail = [&](const char* e) -> std::optional<ChangeoverGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic, phaseId; int version = 0;
    ChangeoverGuard g(cfg);
    if (!(is >> magic >> version >> phaseId >> g.showSec_ >>
          g.changeoverSec_ >> g.soundcheckSec_ >> g.lineCheckSec_ >>
          g.overrunSec_ >> g.transitions_))
        return fail("changeover_parse");
    std::string extra;
    auto phase = parseChangeoverPhase(phaseId);
    if (magic != "lumen-changeover11" || version != 1 || !phase ||
        (is >> extra))
        return fail("changeover_parse");
    g.phase_ = *phase;
    for (double v : {g.showSec_, g.changeoverSec_, g.soundcheckSec_,
                     g.lineCheckSec_, g.overrunSec_})
        if (!std::isfinite(v) || v < 0)
            return fail("changeover_parse_range");
    if (g.overrunSec_ > g.changeoverSec_ + 1e-9 || g.transitions_ < 0)
        return fail("changeover_parse_range");
    return g;
}

} // namespace lumen::director11
