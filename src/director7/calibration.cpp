#include "lumen/director7/calibration.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::director7 {
namespace {
bool finite(double v) { return std::isfinite(v); }
} // namespace

const char* toString(TeachVerdict v) {
    switch (v) {
        case TeachVerdict::Accept: return "accept";
        case TeachVerdict::TooBright: return "too_bright";
        case TeachVerdict::TooDim: return "too_dim";
        case TeachVerdict::TooMuchMovement: return "too_much_movement";
        case TeachVerdict::TooMuchStrobe: return "too_much_strobe";
    }
    return "accept";
}

bool CalibrationConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!finite(priorWeight) || priorWeight <= 0 || priorWeight > 100)
        return fail("calibration_prior");
    if (!finite(minEffectiveSamples) || minEffectiveSamples <= 0 ||
        minEffectiveSamples > 10000)
        return fail("calibration_min_samples");
    if (!d2::finite01(maxTighten)) return fail("calibration_max_tighten");
    if (!d2::finite01(maxMovementTighten))
        return fail("calibration_max_movement_tighten");
    if (halfLifeMs <= 0) return fail("calibration_half_life");
    if (!d2::finite01(speechFactorFloor) || speechFactorFloor <= 0)
        return fail("calibration_speech_floor");
    return true;
}

double TeachCalibration::decayFactor(const PerKind& p,
                                     std::int64_t nowMs) const {
    if (p.lastMs < 0 || nowMs <= p.lastMs) return 1.0;
    const double age = static_cast<double>(nowMs - p.lastMs);
    return std::pow(0.5, age / static_cast<double>(cfg_.halfLifeMs));
}

bool TeachCalibration::teach(d3::Situation19 kind, TeachVerdict verdict,
                             std::int64_t nowMs, double magnitude) {
    if (nowMs < 0 || !finite(magnitude) || magnitude <= 0) return false;
    const double w = std::min(magnitude, 4.0);
    PerKind& p = kinds_[static_cast<std::size_t>(kind)];
    const double d = decayFactor(p, nowMs);
    p.accept *= d; p.bright *= d; p.dim *= d;
    p.movement *= d; p.strobe *= d;
    switch (verdict) {
        case TeachVerdict::Accept: p.accept += w; break;
        case TeachVerdict::TooBright: p.bright += w; break;
        case TeachVerdict::TooDim: p.dim += w; break;
        case TeachVerdict::TooMuchMovement: p.movement += w; break;
        case TeachVerdict::TooMuchStrobe: p.strobe += w; break;
    }
    p.lastMs = std::max(p.lastMs, nowMs);  // clock never rewinds decay
    ++p.raw;
    ++total_;
    return true;
}

CalibrationCap TeachCalibration::capFor(d3::Situation19 kind,
                                        std::int64_t nowMs) const {
    CalibrationCap cap;
    const PerKind& p = kinds_[static_cast<std::size_t>(kind)];
    const double d = decayFactor(p, nowMs);
    const double accept = p.accept * d, bright = p.bright * d;
    const double movement = p.movement * d, strobe = p.strobe * d;
    cap.unmetDimDemand = p.dim * d;
    cap.effectiveSamples = accept + bright + movement + strobe +
                           cap.unmetDimDemand;
    const double complaints = bright + movement + strobe;
    cap.acceptRate = (cfg_.priorWeight + accept) /
                     (2 * cfg_.priorWeight + accept + complaints);
    cap.confidence = cap.effectiveSamples / (cap.effectiveSamples + 4.0);
    if (cap.unmetDimDemand > 0)
        cap.codes.push_back("calibration:too_dim_recorded_not_applied");
    if (cap.effectiveSamples < cfg_.minEffectiveSamples) {
        cap.codes.push_back("calibration:insufficient_evidence");
        return cap;  // factors stay 1: anecdotes do not reprogram
    }
    // Complaint pressure per channel, prior-smoothed against accepts.
    auto pressure = [&](double complaint) {
        return complaint / (complaint + accept + cfg_.priorWeight);
    };
    cap.intensityFactor = 1.0 - cfg_.maxTighten * pressure(bright);
    cap.movementFactor =
        1.0 - cfg_.maxMovementTighten * pressure(movement);
    cap.strobeFactor = 1.0 - pressure(strobe);
    if (strobe >= 2.0 && strobe > accept) {
        cap.strobeFactor = 0;  // repeated strobe complaints: kill it here
        cap.codes.push_back("calibration:strobe_killed_by_teach");
    }
    cap.active = cap.intensityFactor < 0.999 ||
                 cap.movementFactor < 0.999 || cap.strobeFactor < 0.999;
    if (cap.active) cap.codes.push_back("calibration:cap_active");
    else cap.codes.push_back("calibration:accepted_no_cap");
    return cap;
}

void TeachCalibration::reset() {
    kinds_ = {};
    total_ = 0;
}

std::string TeachCalibration::summary(std::int64_t nowMs) const {
    std::ostringstream os;
    os << "calibration verdicts " << total_;
    for (d3::Situation19 k : d3::allSituations()) {
        const CalibrationCap cap = capFor(k, nowMs);
        if (cap.effectiveSamples > 0) {
            char buf[192];
            std::snprintf(buf, sizeof buf,
                          "\n%s samples %.2f accept %.2f factors "
                          "i=%.3f m=%.3f s=%.3f",
                          d3::toString(k), cap.effectiveSamples,
                          cap.acceptRate, cap.intensityFactor,
                          cap.movementFactor, cap.strobeFactor);
            os << buf;
        }
    }
    return os.str();
}

std::string TeachCalibration::serialize() const {
    std::ostringstream os;
    os << "lumen-calibration7 1 " << total_ << "\n";
    for (d3::Situation19 k : d3::allSituations()) {
        const PerKind& p = kinds_[static_cast<std::size_t>(k)];
        if (p.raw == 0) continue;
        char buf[320];
        std::snprintf(buf, sizeof buf, "%s %.17g %.17g %.17g %.17g %.17g "
                                       "%lld %d\n",
                      d3::toString(k), p.accept, p.bright, p.dim,
                      p.movement, p.strobe,
                      static_cast<long long>(p.lastMs), p.raw);
        os << buf;
    }
    return os.str();
}

std::optional<TeachCalibration> TeachCalibration::parse(
    const std::string& text, CalibrationConfig cfg, std::string* err) {
    auto fail = [&](const char* e) -> std::optional<TeachCalibration> {
        if (err) *err = e;
        return std::nullopt;
    };
    std::istringstream is(text);
    std::string magic; int version = 0, total = -1;
    if (!(is >> magic >> version >> total) ||
        magic != "lumen-calibration7" || version != 1 || total < 0)
        return fail("calibration:parse_header");
    TeachCalibration out(cfg);
    std::string id;
    int rawSum = 0;
    while (is >> id) {
        auto kind = d3::parseSituation19(id);
        PerKind p;
        long long lastMs = -2;
        if (!kind || !(is >> p.accept >> p.bright >> p.dim >> p.movement >>
                       p.strobe >> lastMs >> p.raw))
            return fail("calibration:parse_row");
        for (double v : {p.accept, p.bright, p.dim, p.movement, p.strobe})
            if (!finite(v) || v < 0 || v > 1e9)
                return fail("calibration:parse_value");
        if (lastMs < -1 || p.raw < 0) return fail("calibration:parse_value");
        PerKind& slot = out.kinds_[static_cast<std::size_t>(*kind)];
        if (slot.raw != 0) return fail("calibration:parse_duplicate_kind");
        p.lastMs = static_cast<std::int64_t>(lastMs);
        slot = p;
        rawSum += p.raw;
    }
    if (rawSum != total) return fail("calibration:parse_total_mismatch");
    out.total_ = total;
    return out;
}

GuardedCalibration applyCalibration(const d2::Intent& granted,
                                    d3::Situation19 kind,
                                    const CalibrationCap& cap,
                                    const CalibrationConfig& cfgIn) {
    const CalibrationConfig cfg =
        cfgIn.valid() ? cfgIn : CalibrationConfig{};
    GuardedCalibration out;
    out.intent = granted;
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("calibration:emergency_passthrough");
        return out;
    }
    const double strobeFactor = d2::clamp01(cap.strobeFactor);
    if (out.intent.strobeHz > 0 && strobeFactor < 1) {
        out.intent.strobeHz *= strobeFactor;
        if (out.intent.strobeHz < 0.05) out.intent.strobeHz = 0;
        out.codes.push_back(out.intent.strobeHz == 0
                                ? "calibration:strobe_removed"
                                : "calibration:strobe_scaled");
        if (out.intent.strobeHz == 0 &&
            out.intent.movement == d2::Movement::StrobeBurst)
            out.intent.movement = d2::Movement::BeatPulse;
    }
    if (d3::isHouse19(kind)) {
        if (cap.intensityFactor < 1)
            out.codes.push_back("calibration:house_never_dimmed");
        out.intent.normalize();
        return out;
    }
    double factor = d2::clamp01(cap.intensityFactor);
    if (kind == d3::Situation19::Speech)
        factor = std::max(factor, cfg.speechFactorFloor);
    if (factor < 1) {
        out.intent.intensity *= factor;
        out.codes.push_back("calibration:intensity_capped");
    }
    const double mf = d2::clamp01(cap.movementFactor);
    if (mf < 1) {
        out.intent.movementSpeed *= mf;
        out.intent.movementAmplitude *= mf;
        out.codes.push_back("calibration:movement_capped");
    }
    out.intent.normalize();
    return out;
}

} // namespace lumen::director7
