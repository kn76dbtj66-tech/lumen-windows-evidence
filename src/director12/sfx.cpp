#include "lumen/director12/sfx.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director12 {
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
void removeStrobe(d2::Intent& in, const char* code,
                  std::vector<std::string>& codes) {
    if (std::isfinite(in.strobeHz) && in.strobeHz > 0) {
        in.strobeHz = 0;
        if (in.movement == d2::Movement::StrobeBurst)
            in.movement = d2::Movement::BeatPulse;
        codes.push_back(code);
    }
}
} // namespace

const char* toString(SfxKind k) {
    switch (k) {
        case SfxKind::None: return "none";
        case SfxKind::Pyro: return "pyro";
        case SfxKind::Flame: return "flame";
        case SfxKind::Cryo: return "cryo";
        case SfxKind::Confetti: return "confetti";
        default: return "unknown";
    }
}
std::optional<SfxKind> parseSfxKind(const std::string& id) {
    for (SfxKind k : {SfxKind::Unknown, SfxKind::None, SfxKind::Pyro,
                      SfxKind::Flame, SfxKind::Cryo, SfxKind::Confetti})
        if (id == toString(k)) return k;
    return std::nullopt;
}
bool isHotSfx(SfxKind k) {
    return k == SfxKind::Pyro || k == SfxKind::Flame;
}

bool SfxConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(leadWindowSec) || leadWindowSec < 0 ||
        leadWindowSec > 60)
        return fail("sfx_lead_window");
    for (double cap : {hotMovementCap, hotSaturationCap, cryoContrastCap,
                       cryoMovementCap, cryoAudienceCap,
                       confettiMovementSpeedCap})
        if (!d2::finite01(cap)) return fail("sfx_caps");
    if (!d2::finite01(hotFactor) || hotFactor <= 0)
        return fail("sfx_hot_factor");
    if (!std::isfinite(confettiStrobeCapHz) || confettiStrobeCapHz < 0 ||
        confettiStrobeCapHz > 30)
        return fail("sfx_confetti_strobe_cap");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("sfx_max_dt");
    return true;
}

SfxVerdict sfxVerdict(const SfxInput& in, const SfxConfig& cfgIn) {
    SfxConfig cfg = cfgIn.valid() ? cfgIn : SfxConfig{};
    SfxVerdict v;
    v.known = in.kind != SfxKind::Unknown;
    v.hot = isHotSfx(in.kind);
    if (!v.known || in.kind == SfxKind::None) return v;
    if (in.active) {
        v.engaged = true;
    } else if (std::isfinite(in.secondsToCue) && in.secondsToCue >= 0 &&
               in.secondsToCue <= cfg.leadWindowSec) {
        v.engaged = true;
        v.imminent = true;
    }
    return v;
}

SfxState SfxGuard::makeState(std::vector<std::string> codes) const {
    SfxState s;
    s.observedSec = observedSec_; s.hotSec = hotSec_;
    s.cryoSec = cryoSec_; s.confettiSec = confettiSec_;
    s.windowsEntered = windowsEntered_; s.codes = std::move(codes);
    return s;
}
SfxState SfxGuard::state() const { return makeState({}); }

SfxGuard::Guarded SfxGuard::gate(const d2::Intent& granted,
                                 d3::Situation19 kind,
                                 const SfxInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = sfxVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("sfx:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("sfx:effect_unknown");
        return out;
    }
    if (!out.verdict.engaged) {
        out.codes.push_back(in.kind == SfxKind::None
                                ? "sfx:no_effect_reported"
                                : "sfx:window_not_engaged");
        return out;
    }
    if (out.verdict.imminent)
        out.codes.push_back("sfx:cue_imminent");
    // Hot strobe removal and the confetti strobe cap bind every
    // non-emergency kind, house and blackout included.
    if (out.verdict.hot)
        removeStrobe(out.intent, "sfx:strobe_removed_hot_effect",
                     out.codes);
    if (in.kind == SfxKind::Confetti) {
        capField(out.intent.strobeHz, cfg_.confettiStrobeCapHz,
                 "sfx:strobe_capped_confetti", out.codes);
        if (out.intent.strobeHz <= 0 &&
            out.intent.movement == d2::Movement::StrobeBurst &&
            std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
            out.intent.movement = d2::Movement::BeatPulse;
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("sfx:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("sfx:blackout_held");
        return out;
    }
    if (out.verdict.hot) {
        capField(out.intent.movementSpeed, cfg_.hotMovementCap,
                 "sfx:movement_capped_hot_effect", out.codes);
        capField(out.intent.movementAmplitude, cfg_.hotMovementCap,
                 "sfx:movement_capped_hot_effect", out.codes);
        capField(out.intent.saturation, cfg_.hotSaturationCap,
                 "sfx:saturation_capped_hot_effect", out.codes);
        if (std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= cfg_.hotFactor;
            out.codes.push_back("sfx:intensity_derated_hot_effect");
        }
    } else if (in.kind == SfxKind::Cryo) {
        capField(out.intent.contrast, cfg_.cryoContrastCap,
                 "sfx:contrast_capped_cryo", out.codes);
        capField(out.intent.movementSpeed, cfg_.cryoMovementCap,
                 "sfx:movement_capped_cryo", out.codes);
        capField(out.intent.movementAmplitude, cfg_.cryoMovementCap,
                 "sfx:movement_capped_cryo", out.codes);
        auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
        if (aud != out.intent.zoneWeights.end())
            capField(aud->second, cfg_.cryoAudienceCap,
                     "sfx:audience_capped_cryo", out.codes);
    } else if (in.kind == SfxKind::Confetti) {
        capField(out.intent.movementSpeed, cfg_.confettiMovementSpeedCap,
                 "sfx:movement_speed_capped_confetti", out.codes);
    }
    return out;
}

SfxState SfxGuard::observe(d3::Situation19 kind, double dtSec,
                           const SfxInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("sfx:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("sfx:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("sfx:dt_clamped");
    }
    SfxVerdict v = sfxVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.engaged) {
        if (!wasEngaged_) ++windowsEntered_;
        if (v.hot) hotSec_ += dt;
        else if (in.kind == SfxKind::Cryo) cryoSec_ += dt;
        else if (in.kind == SfxKind::Confetti) confettiSec_ += dt;
        codes.push_back(v.imminent ? "sfx:cue_imminent" : "sfx:engaged");
    }
    wasEngaged_ = v.engaged;
    return makeState(std::move(codes));
}

void SfxGuard::reset() {
    observedSec_ = hotSec_ = cryoSec_ = confettiSec_ = 0;
    windowsEntered_ = 0;
    wasEngaged_ = false;
}

std::string SfxGuard::summary() const {
    std::ostringstream os;
    os << "sfx observed " << std::fixed << std::setprecision(1)
       << observedSec_ << "s (hot " << hotSec_ << "s, cryo " << cryoSec_
       << "s, confetti " << confettiSec_ << "s, windows "
       << windowsEntered_
       << "; caller-reported, no effect controlled)";
    return os.str();
}

std::string SfxGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-sfx12 1 " << std::setprecision(17) << observedSec_
       << ' ' << hotSec_ << ' ' << cryoSec_ << ' ' << confettiSec_
       << ' ' << windowsEntered_ << ' ' << (wasEngaged_ ? 1 : 0);
    return os.str();
}

std::optional<SfxGuard> SfxGuard::parse(const std::string& text,
                                        SfxConfig cfg, std::string* err) {
    auto fail = [&](const char* e) -> std::optional<SfxGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0, engaged = 0;
    SfxGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >> g.hotSec_ >>
          g.cryoSec_ >> g.confettiSec_ >> g.windowsEntered_ >> engaged))
        return fail("sfx_parse");
    std::string extra;
    if (magic != "lumen-sfx12" || version != 1 || (is >> extra))
        return fail("sfx_parse");
    for (double v : {g.observedSec_, g.hotSec_, g.cryoSec_, g.confettiSec_})
        if (!std::isfinite(v) || v < 0) return fail("sfx_parse_range");
    if (g.hotSec_ + g.cryoSec_ + g.confettiSec_ >
            g.observedSec_ + 1e-9 ||
        g.windowsEntered_ < 0 || g.windowsEntered_ > 1000000 ||
        (engaged != 0 && engaged != 1))
        return fail("sfx_parse_range");
    g.wasEngaged_ = engaged == 1;
    return g;
}

} // namespace lumen::director12
