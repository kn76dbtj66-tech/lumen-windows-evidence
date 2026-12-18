#include "lumen/director10/thermal.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director10 {
namespace {
bool blackoutOf(const d2::Intent& in) {
    return std::isfinite(in.intensity) && in.intensity <= 0;
}
void downgradeStrobe(d2::Intent& in) {
    if (in.strobeHz <= 0 && in.movement == d2::Movement::StrobeBurst)
        in.movement = d2::Movement::BeatPulse;
}
double zoneMean(const d2::Intent& in) {
    if (in.zoneWeights.empty()) return 1.0;
    double sum = 0; int n = 0;
    for (const auto& [id, w] : in.zoneWeights) {
        (void)id;
        if (std::isfinite(w)) { sum += d2::clamp01(w); ++n; }
    }
    return n ? sum / n : 0.0;
}
} // namespace

bool ThermalConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(heatRate) || heatRate <= 0 || heatRate > 1)
        return fail("thermal_heat_rate");
    if (!std::isfinite(coolRate) || coolRate < 0 || coolRate > 1)
        return fail("thermal_cool_rate");
    if (!std::isfinite(softHeat) || softHeat <= 0) return fail("thermal_soft_heat");
    if (!std::isfinite(hardHeat) || hardHeat <= softHeat)
        return fail("thermal_hard_heat");
    if (!std::isfinite(maxHeat) || maxHeat < hardHeat)
        return fail("thermal_max_heat");
    if (!d2::finite01(minFactor) || minFactor <= 0)
        return fail("thermal_min_factor");
    if (!d2::finite01(speechFactorFloor) || speechFactorFloor < minFactor)
        return fail("thermal_speech_floor");
    if (!std::isfinite(hardStrobeCapHz) || hardStrobeCapHz < 0 ||
        hardStrobeCapHz > 30)
        return fail("thermal_strobe_cap");
    if (!std::isfinite(ambientC) || ambientC < -10 || ambientC > 60)
        return fail("thermal_ambient");
    if (!std::isfinite(ambientSoftPerC) || ambientSoftPerC < 0 ||
        ambientSoftPerC > 0.1)
        return fail("thermal_ambient_derate");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("thermal_max_dt");
    return true;
}

double effectiveSoftHeat(const ThermalConfig& cfg) {
    ThermalConfig c = cfg.valid() ? cfg : ThermalConfig{};
    double hot = std::max(0.0, c.ambientC - 25.0);
    return std::max(0.30, c.softHeat - hot * c.ambientSoftPerC);
}

double heatDrive(const d2::Intent& intent) {
    double i = std::isfinite(intent.intensity)
                   ? d2::clamp01(intent.intensity) : 0.0;
    double strobe = std::isfinite(intent.strobeHz)
                        ? std::min(std::max(intent.strobeHz, 0.0), 10.0) / 10.0
                        : 0.0;
    return i * i * (0.7 + 0.3 * zoneMean(intent)) + 0.2 * strobe * i;
}

void ThermalGuard::setAmbientC(double c) {
    if (std::isfinite(c)) cfg_.ambientC = std::clamp(c, -10.0, 60.0);
}

ThermalState ThermalGuard::makeState(std::vector<std::string> codes) const {
    ThermalState s;
    s.heat = heat_; s.peakHeat = peakHeat_;
    s.observedSec = observedSec_; s.hotSec = hotSec_;
    s.derateCount = derates_; s.codes = std::move(codes);
    return s;
}
ThermalState ThermalGuard::state() const { return makeState({}); }

ThermalGuard::Guarded ThermalGuard::gate(const d2::Intent& granted,
                                         d3::Situation19 kind) const {
    Guarded out;
    out.intent = granted;
    out.heat = heat_;
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("thermal:emergency_passthrough");
        return out;
    }
    const double soft = effectiveSoftHeat(cfg_);
    const bool hot = heat_ >= cfg_.hardHeat;
    if (hot && std::isfinite(out.intent.strobeHz) &&
        out.intent.strobeHz > cfg_.hardStrobeCapHz) {
        out.intent.strobeHz = cfg_.hardStrobeCapHz;
        downgradeStrobe(out.intent);
        out.codes.push_back(cfg_.hardStrobeCapHz == 0
                                ? "thermal:strobe_removed_hot"
                                : "thermal:strobe_capped_hot");
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("thermal:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("thermal:blackout_held");
        return out;
    }
    if (heat_ <= soft) {
        out.codes.push_back("thermal:within_heat_budget");
        return out;
    }
    double t = std::min(1.0, (heat_ - soft) / (cfg_.hardHeat - soft));
    double factor = 1.0 - t * (1.0 - cfg_.minFactor);
    if (kind == d3::Situation19::Speech &&
        factor < cfg_.speechFactorFloor) {
        factor = cfg_.speechFactorFloor;
        out.codes.push_back("thermal:speech_floor_applied");
    }
    out.appliedFactor = factor;
    if (std::isfinite(out.intent.intensity) && factor < 1.0) {
        out.intent.intensity *= factor;
        ++derates_;
        out.codes.push_back(hot ? "thermal:hard_heat_derated"
                                : "thermal:soft_heat_derated");
    }
    return out;
}

ThermalState ThermalGuard::observe(const d2::Intent& shown,
                                   d3::Situation19 kind, double dtSec) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("thermal:emergency_not_integrated");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("thermal:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("thermal:dt_clamped");
    }
    if (heat_ >= effectiveSoftHeat(cfg_)) hotSec_ += dt;
    double drive = heatDrive(shown);
    heat_ += (cfg_.heatRate * drive - cfg_.coolRate * heat_) * dt;
    heat_ = std::clamp(heat_, 0.0, cfg_.maxHeat);
    peakHeat_ = std::max(peakHeat_, heat_);
    observedSec_ += dt;
    if (heat_ >= cfg_.hardHeat) codes.push_back("thermal:heat_soaked");
    else if (heat_ >= effectiveSoftHeat(cfg_))
        codes.push_back("thermal:heat_rising");
    return makeState(std::move(codes));
}

void ThermalGuard::reset() {
    heat_ = peakHeat_ = observedSec_ = hotSec_ = 0;
    derates_ = 0;
}

std::string ThermalGuard::summary() const {
    std::ostringstream os;
    os << "thermal heat " << std::fixed << std::setprecision(3) << heat_
       << " (peak " << peakHeat_ << ", soft "
       << effectiveSoftHeat(cfg_) << "), hot " << hotSec_
       << "s, derates " << derates_ << " (parametric, not sensed)";
    return os.str();
}

std::string ThermalGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-thermal10 1 " << std::setprecision(17) << heat_ << ' '
       << peakHeat_ << ' ' << observedSec_ << ' ' << hotSec_ << ' '
       << derates_;
    return os.str();
}

std::optional<ThermalGuard> ThermalGuard::parse(const std::string& text,
                                                ThermalConfig cfg,
                                                std::string* err) {
    auto fail = [&](const char* e) -> std::optional<ThermalGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    ThermalGuard g(cfg);
    if (!(is >> magic >> version >> g.heat_ >> g.peakHeat_ >>
          g.observedSec_ >> g.hotSec_ >> g.derates_))
        return fail("thermal_parse");
    std::string extra;
    if (magic != "lumen-thermal10" || version != 1 || (is >> extra))
        return fail("thermal_parse");
    for (double v : {g.heat_, g.peakHeat_, g.observedSec_, g.hotSec_})
        if (!std::isfinite(v) || v < 0) return fail("thermal_parse_range");
    if (g.heat_ > cfg.maxHeat || g.peakHeat_ < g.heat_ ||
        g.hotSec_ > g.observedSec_ + 1e-9 || g.derates_ < 0)
        return fail("thermal_parse_range");
    return g;
}

} // namespace lumen::director10
