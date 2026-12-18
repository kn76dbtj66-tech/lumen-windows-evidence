#include "lumen/director5/transition5.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director5 {
namespace {
bool fin(double v) { return std::isfinite(v); }
double zw(const d2::Intent& in, const char* z) { return in.zoneWeight(z, 0); }
void clampFrame(d2::Intent& f, const d2::Intent& a, const d2::Intent& b) {
    f.intensity = std::min(f.intensity, std::max(a.intensity, b.intensity));
    f.strobeHz = std::min(f.strobeHz, std::max(a.strobeHz, b.strobeHz));
    f.movementSpeed =
        std::min(f.movementSpeed, std::max(a.movementSpeed, b.movementSpeed));
    f.movementAmplitude = std::min(
        f.movementAmplitude, std::max(a.movementAmplitude, b.movementAmplitude));
    for (const char* z : {d2::kZoneAudience, d2::kZoneHouse}) {
        auto it = f.zoneWeights.find(z);
        if (it != f.zoneWeights.end())
            it->second = std::min(it->second, std::max(zw(a, z), zw(b, z)));
    }
}
} // namespace

bool Transition5Config::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (steps < 2 || steps > 128) return bad("steps_range");
    if (!d2::finite01(snapMaxDistance) || !d2::finite01(dipDistance) ||
        dipDistance < snapMaxDistance) return bad("distance_range");
    if (!fin(minFadeSec) || !fin(maxFadeSec) || minFadeSec <= 0 ||
        maxFadeSec < minFadeSec || maxFadeSec > 60) return bad("fade_range");
    return true;
}

TransitionPlan5 planTransition(const d2::Intent& from, const d2::Intent& to,
                               d3::Situation19 toKind, double requestedSec,
                               const Transition5Config& cfgIn) {
    Transition5Config cfg = cfgIn.valid() ? cfgIn : Transition5Config{};
    TransitionPlan5 plan;
    plan.distance = d2::intentDistance(from, to);
    const bool emergency = toKind == d3::Situation19::Emergency;
    const bool house = d3::isHouse19(toKind);
    const bool blackoutTo = to.intensity <= 0 && zw(to, d2::kZoneHouse) <= 0;

    if (emergency) {
        plan.frames = {to};
        plan.fadeSec = 0;
        plan.codes.push_back("transition5:emergency_immediate");
        return plan;
    }
    double want = fin(requestedSec) && requestedSec > 0
                      ? requestedSec
                      : 0.3 + 3.0 * plan.distance;  // size from distance
    if (want < cfg.minFadeSec && plan.distance > cfg.snapMaxDistance &&
        !house && !blackoutTo) {
        plan.snapRefused = true;
        want = std::max(want, 0.3 + 2.0 * plan.distance);
        plan.codes.push_back("transition5:snap_refused");
    }
    if (blackoutTo) { want = std::min(want, 0.5); plan.codes.push_back("transition5:blackout_fast"); }
    plan.fadeSec = d2::clampd(want, cfg.minFadeSec, cfg.maxFadeSec);
    if (plan.fadeSec != want) plan.codes.push_back("transition5:fade_clamped");

    plan.dip = plan.distance >= cfg.dipDistance && !house && !blackoutTo &&
               from.intensity > 0.2 && to.intensity > 0.2;
    if (plan.dip) plan.codes.push_back("transition5:blackout_dip");

    const int n = cfg.steps;
    for (int i = 0; i < n; ++i) {
        double t = n == 1 ? 1.0 : static_cast<double>(i) / (n - 1);
        d2::Intent f = d2::blendIntents(from, to, t);
        if (plan.dip) {
            // Triangular dip to 15% at the midpoint: palette/movement
            // switch happens in the dark, not at full intensity.
            double dipFactor = 1.0 - 0.85 * (1.0 - std::abs(2 * t - 1));
            f.intensity *= dipFactor;
            for (auto& [z, w] : f.zoneWeights)
                if (z != d2::kZoneHouse) w *= dipFactor;
        }
        // Strobe leaves first: any strobe difference is resolved in the
        // first third of the fade, never introduced mid-fade.
        if (t > 1.0 / 3.0) f.strobeHz = std::min(f.strobeHz, to.strobeHz);
        clampFrame(f, from, to);
        f.normalize();
        clampFrame(f, from, to);
        plan.frames.push_back(std::move(f));
    }
    plan.frames.front() = from;
    plan.frames.back() = to;
    plan.codes.push_back("transition5:path_sampled");
    return plan;
}

double pathOvershoot(const TransitionPlan5& plan) {
    if (plan.frames.size() < 2) return 0;
    const auto& a = plan.frames.front();
    const auto& b = plan.frames.back();
    double worst = -1e9;
    for (const auto& f : plan.frames) {
        worst = std::max(worst, f.intensity - std::max(a.intensity, b.intensity));
        worst = std::max(worst, (f.strobeHz - std::max(a.strobeHz, b.strobeHz)) / 10);
        worst = std::max(worst, f.movementSpeed -
                                    std::max(a.movementSpeed, b.movementSpeed));
        worst = std::max(worst, zw(f, d2::kZoneAudience) -
                                    std::max(zw(a, d2::kZoneAudience),
                                             zw(b, d2::kZoneAudience)));
        worst = std::max(worst, zw(f, d2::kZoneHouse) -
                                    std::max(zw(a, d2::kZoneHouse),
                                             zw(b, d2::kZoneHouse)));
    }
    return worst;
}

} // namespace lumen::director5
