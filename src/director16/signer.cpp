#include "lumen/director16/signer.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director16 {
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
void capZone(d2::Intent& in, const char* zone, double ceiling,
             const char* code, std::vector<std::string>& codes) {
    auto it = in.zoneWeights.find(zone);
    if (it != in.zoneWeights.end()) capField(it->second, ceiling, code, codes);
}
double rampCap(double severity, double hardCap) {
    return 1.0 - severity * (1.0 - hardCap);
}
bool primaryKnown(double v) {
    return std::isfinite(v) && v >= 0 && v <= 1.0;
}
} // namespace

bool SignerConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(soft) || !std::isfinite(hard) || soft < 0 ||
        hard <= soft || hard > 1.0)
        return fail("signer_ramp");
    if (!d2::finite01(factorHard) || factorHard <= 0)
        return fail("signer_factor_hard");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < factorHard) return fail("signer_speech_floor");
    for (double cap : {backCapHard, contrastCapHard, saturationCapHard, movementCapHard})
        if (!d2::finite01(cap)) return fail("signer_caps");
    if (!std::isfinite(strobeCapHardHz) || strobeCapHardHz < 0 ||
        strobeCapHardHz > 30) return fail("signer_strobe_cap");
    if (!d2::finite01(modifierBoost)) return fail("signer_modifier_boost");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("signer_max_dt");
    return true;
}

SignerVerdict signerVerdict(const SignerInput& in, const SignerConfig& cfgIn) {
    SignerConfig cfg = cfgIn.valid() ? cfgIn : SignerConfig{};
    SignerVerdict v;
    v.known = primaryKnown(in.signerProminence);
    if (!v.known) return v;
    double sev = 0;
    if (in.signerProminence > cfg.soft)
        sev = std::min(1.0, (in.signerProminence - cfg.soft) /
                                (cfg.hard - cfg.soft));
    // Modifier only ever adds alongside a non-zero primary report;
    // alone it is not a measurement and tightens nothing.
    if (in.signerProminence > 0 && d2::finite01(in.relianceShare) &&
        in.relianceShare > 0) {
        v.modifierApplied = true;
        sev = std::min(1.0, sev + cfg.modifierBoost * in.relianceShare);
    }
    v.severity = sev;
    v.active = sev > 0;
    v.severe = sev >= 1.0 - 1e-12;
    if (v.active) {
        v.factor = 1.0 - sev * (1.0 - cfg.factorHard);
        v.backCap = rampCap(sev, cfg.backCapHard);
        v.contrastCap = rampCap(sev, cfg.contrastCapHard);
        v.saturationCap = rampCap(sev, cfg.saturationCapHard);
        v.movementCap = rampCap(sev, cfg.movementCapHard);
        if (sev > 0.5 + 1e-12) {  // flashing cap fades in, second half
            const double u = (sev - 0.5) * 2.0;
            v.strobeCapHz = cfg.strobeCapHardHz +
                            (1.0 - u) * (8.0 - cfg.strobeCapHardHz);
        }
    }
    return v;
}

SignerState SignerGuard::makeState(std::vector<std::string> codes) const {
    SignerState st;
    st.observedSec = observedSec_;
    st.signerSec = activeSec_;
    st.severeSec = severeSec_;
    st.peakSignerProminence = peak_;
    st.codes = std::move(codes);
    return st;
}
SignerState SignerGuard::state() const { return makeState({}); }

SignerGuard::Guarded SignerGuard::gate(const d2::Intent& granted,
                                 d3::Situation19 kind,
                                 const SignerInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = signerVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("signer:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("signer:signer_unknown");
        return out;
    }
    // Strobe rule binds every non-emergency kind, house and
    // blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "signer:strobe_capped_signer_prominence", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("signer:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("signer:blackout_held");
        return out;
    }
    if (out.verdict.active) {
        capZone(out.intent, d2::kZoneBack, out.verdict.backCap,
                "signer:back_capped_signer_prominence", out.codes);
        capField(out.intent.contrast, out.verdict.contrastCap,
                 "signer:contrast_capped_signer_prominence", out.codes);
        capField(out.intent.saturation, out.verdict.saturationCap,
                 "signer:saturation_capped_signer_prominence", out.codes);
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 "signer:movement_speed_capped_signer_prominence", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 "signer:movement_amplitude_capped_signer_prominence", out.codes);
        if (out.verdict.severe)
            out.codes.push_back("signer:severe_labelled");
    }
    if (out.verdict.factor < 1.0) {
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.speechFactorFloor) {
            factor = cfg_.speechFactorFloor;
            out.codes.push_back("signer:speech_floor_applied");
        }
        if (std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= factor;
            out.codes.push_back("signer:intensity_derated_signer_prominence");
        }
    }
    if (out.codes.empty())
        out.codes.push_back("signer:within_signer_budget");
    return out;
}

SignerState SignerGuard::observe(d3::Situation19 kind, double dtSec,
                           const SignerInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("signer:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("signer:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("signer:dt_clamped");
    }
    SignerVerdict v = signerVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.active) activeSec_ += dt;
    if (v.severe) severeSec_ += dt;
    if (v.known) peak_ = std::max(peak_, in.signerProminence);
    if (v.severe) codes.push_back("signer:severe_signer_prominence");
    else if (v.active) codes.push_back("signer:signer_prominent");
    return makeState(std::move(codes));
}

void SignerGuard::reset() {
    observedSec_ = activeSec_ = severeSec_ = 0;
    peak_ = -1;  // never reported
}

std::string SignerGuard::summary() const {
    std::ostringstream os;
    os << "signer observed " << std::fixed
       << std::setprecision(1) << observedSec_ << "s (active "
       << activeSec_ << "s, severe " << severeSec_
       << "s, peak peakSignerProminence " << peak_
       << "; caller-reported, not sensed, camera optional)";
    return os.str();
}

std::string SignerGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-signer16 1 " << std::setprecision(17) << observedSec_
       << ' ' << activeSec_ << ' ' << severeSec_ << ' ' << peak_;
    return os.str();
}

std::optional<SignerGuard> SignerGuard::parse(const std::string& text,
                                        SignerConfig cfg,
                                        std::string* err) {
    auto fail = [&](const char* e) -> std::optional<SignerGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    SignerGuard gd(cfg);
    if (!(is >> magic >> version >> gd.observedSec_ >> gd.activeSec_
          >> gd.severeSec_ >> gd.peak_))
        return fail("signer_parse");
    std::string extra;
    if (magic != "lumen-signer16" || version != 1 || (is >> extra))
        return fail("signer_parse");
    for (double v : {gd.observedSec_, gd.activeSec_, gd.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("signer_parse_range");
    if (!std::isfinite(gd.peak_) || gd.peak_ < -1 ||
        gd.peak_ > 1.0)
        return fail("signer_parse_range");
    if (gd.activeSec_ > gd.observedSec_ + 1e-9 ||
        gd.severeSec_ > gd.activeSec_ + 1e-9)
        return fail("signer_parse_range");
    return gd;
}

} // namespace lumen::director16
