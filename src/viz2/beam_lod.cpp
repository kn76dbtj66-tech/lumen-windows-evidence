// LUMEN viz2 — beam LOD. See header. Demo mode only.
#include "lumen/viz2/beam_lod.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::viz2 {
namespace {
using modules::clampd;
using modules::deg2rad;
bool finite(double v) { return std::isfinite(v); }
double sane(double v, double f) { return finite(v) ? v : f; }
int idx(BeamTier t) { return static_cast<int>(t); }
double enterThreshold(const LodConfig& cfg, BeamTier t) {
    const double scale = clampd(sane(cfg.qualityScale, 1.0), 0.1, 4.0);
    return cfg.enterPx[idx(t)] / scale;
}
} // namespace

const char* toString(BeamTier t) {
    switch (t) {
        case BeamTier::Culled: return "culled";
        case BeamTier::Impostor: return "impostor";
        case BeamTier::ConeLow: return "cone-low";
        case BeamTier::ConeHigh: return "cone-high";
        case BeamTier::VolumetricLow: return "volumetric-low";
        case BeamTier::VolumetricHigh: return "volumetric-high";
    }
    return "culled";
}
const char* toString(QualityPreset q) {
    switch (q) {
        case QualityPreset::Low: return "low";
        case QualityPreset::Balanced: return "balanced";
        case QualityPreset::High: return "high";
        case QualityPreset::Ultra: return "ultra";
    }
    return "balanced";
}
TierParams tierParams(BeamTier t) {
    switch (t) {
        case BeamTier::Culled: return {};
        case BeamTier::Impostor: return {1, 2, 0, 0.6};   // 2 tris strip
        case BeamTier::ConeLow: return {10, 3, 0, 1.0};
        case BeamTier::ConeHigh: return {28, 7, 0, 1.0};
        case BeamTier::VolumetricLow: return {0, 0, 12, 2.5};
        case BeamTier::VolumetricHigh: return {0, 0, 40, 6.0};
    }
    return {};
}
LodConfig configForPreset(QualityPreset q) {
    LodConfig c;
    c.preset = q;
    switch (q) {
        case QualityPreset::Low:
            c.enterPx[0] = 0; c.enterPx[1] = 3; c.enterPx[2] = 24;
            c.enterPx[3] = 140; c.enterPx[4] = 420; c.enterPx[5] = 1e9;
            c.triangleBudget = 60000; c.marchStepBudget = 256;
            c.frameCostBudget = 900;
            break;
        case QualityPreset::Balanced:
            c.enterPx[0] = 0; c.enterPx[1] = 2; c.enterPx[2] = 10;
            c.enterPx[3] = 60; c.enterPx[4] = 140; c.enterPx[5] = 320;
            c.triangleBudget = 250000; c.marchStepBudget = 1024;
            c.frameCostBudget = 4000;
            break;
        case QualityPreset::High:
            c.enterPx[0] = 0; c.enterPx[1] = 1; c.enterPx[2] = 6;
            c.enterPx[3] = 36; c.enterPx[4] = 80; c.enterPx[5] = 180;
            c.triangleBudget = 800000; c.marchStepBudget = 4096;
            c.frameCostBudget = 12000;
            break;
        case QualityPreset::Ultra:
            c.enterPx[0] = 0; c.enterPx[1] = 1; c.enterPx[2] = 4;
            c.enterPx[3] = 20; c.enterPx[4] = 48; c.enterPx[5] = 100;
            c.triangleBudget = 0; c.marchStepBudget = 0;
            c.frameCostBudget = 0;
            break;
    }
    return c;
}

BeamScreenMetrics beamScreenMetrics(const BeamCone& b, const Camera& cam,
                                    double viewportHeightPx) {
    BeamScreenMetrics m;
    const double vh = clampd(sane(viewportHeightPx, 1080), 16, 16384);
    const Vec3 dir = b.direction.normalized();
    const double len = clampd(sane(b.lengthM, 0), 0, 200);
    const Vec3 mid = b.apex + dir * (len * 0.5);
    const Vec3 toMid = mid - cam.position;
    m.distanceM = toMid.length();
    const auto basis = render2::cameraBasis(cam);
    const double depth = toMid.dot(basis.forward);
    m.behindCamera = depth <= 0 && m.distanceM > 1e-6;
    const double radiusMid = render2::beamRadiusAt(b, len * 0.5);
    const double radiusEnd = render2::beamRadiusAt(b, len);
    const double boundR = std::sqrt((len * 0.5) * (len * 0.5) +
                                    radiusEnd * radiusEnd);
    m.inFrustum = render2::makeFrustum(cam).intersectsSphere(mid, boundR);
    const double fovRad = deg2rad(clampd(sane(cam.fovDeg, 50), 5, 170));
    const double dist = std::max(0.05, m.distanceM);
    auto pxOf = [&](double sizeM) {
        return clampd(2.0 * std::atan(sizeM * 0.5 / dist) / fovRad * vh, 0,
                      vh * 8);
    };
    m.diameterPx = pxOf(2 * radiusMid);
    const Vec3 viewDir = m.distanceM > 1e-9 ? toMid.normalized() : basis.forward;
    m.facing = clampd(std::abs(viewDir.dot(dir)), 0, 1);
    const double projectedLen = len * std::sqrt(std::max(0.0, 1 - m.facing * m.facing)) +
                                2 * radiusMid * m.facing;
    m.lengthPx = pxOf(projectedLen);
    m.areaPx = m.diameterPx * std::max(m.lengthPx, m.diameterPx * 0.5);
    return m;
}

BeamTier idealTier(const BeamCone& b, const BeamScreenMetrics& m,
                   const LodConfig& cfg) {
    if (!m.inFrustum || m.behindCamera) return BeamTier::Culled;
    if (sane(b.intensity, 0) < cfg.minIntensity) return BeamTier::Culled;
    BeamTier t = BeamTier::Culled;
    for (int i = 1; i < kTierCount; ++i)
        if (m.diameterPx >= enterThreshold(cfg, static_cast<BeamTier>(i)))
            t = static_cast<BeamTier>(i);
    // Looking almost straight down/up the beam axis the cone mesh reads
    // fine; ray-marching buys little. Cap at ConeHigh.
    if (m.facing > 0.94 && idx(t) > idx(BeamTier::ConeHigh))
        t = BeamTier::ConeHigh;
    return t;
}

double estimateCost(const BeamScreenMetrics& m, BeamTier t) {
    if (t == BeamTier::Culled) return 0;
    const TierParams p = tierParams(t);
    // kpx-cost units: covered kilopixels weighted by per-pixel tier cost,
    // plus a small fixed draw/march overhead so tiny beams are not free.
    return m.areaPx / 1000.0 * p.fragCostPerPx +
           (p.marchSteps > 0 ? 0.5 + p.marchSteps * 0.02 : 0.05);
}

LodDecision updateLod(LodState& state, const BeamCone& b, const Camera& cam,
                      double viewportHeightPx, const LodConfig& cfg,
                      double dtSec) {
    LodDecision d;
    d.metrics = beamScreenMetrics(b, cam, viewportHeightPx);
    const BeamTier ideal = idealTier(b, d.metrics, cfg);
    const double dt = clampd(sane(dtSec, 0), 0, 1.0);
    state.dwellSec += dt;
    if (!state.primed || dt <= 0) {
        state.tier = ideal;
        state.prevTier = ideal;
        state.blend01 = 1.0;
        state.dwellSec = 0;
        state.primed = true;
        d.changed = true;
    } else if (ideal != state.tier) {
        const bool hardCull = ideal == BeamTier::Culled;
        bool allow = hardCull;
        if (idx(ideal) > idx(state.tier)) {
            allow = true; // enter threshold already crossed by construction
        } else if (!hardCull) {
            // Downgrade only below the hysteresis exit band of current tier.
            const double exitPx = enterThreshold(cfg, state.tier) *
                                  (1.0 - clampd(cfg.hysteresisFrac, 0, 0.9));
            allow = d.metrics.diameterPx < exitPx;
        }
        if (allow && (hardCull || state.dwellSec >= 0.08)) {
            state.prevTier = state.tier;
            state.tier = ideal;
            state.blend01 = hardCull ? 1.0 : 0.0;
            state.dwellSec = 0;
            d.changed = true;
        }
    }
    if (state.blend01 < 1.0) {
        const double fade = std::max(0.01, sane(cfg.crossfadeSec, 0.25));
        state.blend01 = clampd(state.blend01 + dt / fade, 0, 1);
        if (state.blend01 >= 1.0) state.prevTier = state.tier;
    }
    d.tier = state.tier;
    d.prevTier = state.prevTier;
    d.blend01 = state.blend01;
    const TierParams p = tierParams(d.tier);
    d.triangles = p.triangles();
    d.marchSteps = p.marchSteps;
    d.estCost = estimateCost(d.metrics, d.tier);
    return d;
}

AllocResult allocateBeamLod(const std::vector<BeamCone>& beams,
                            const Camera& cam, double viewportHeightPx,
                            const LodConfig& cfg) {
    AllocResult r;
    const std::size_t n = beams.size();
    r.tiers.assign(n, BeamTier::Culled);
    r.importance.assign(n, 0);
    std::vector<BeamScreenMetrics> metrics(n);
    for (std::size_t i = 0; i < n; ++i) {
        metrics[i] = beamScreenMetrics(beams[i], cam, viewportHeightPx);
        r.tiers[i] = idealTier(beams[i], metrics[i], cfg);
        r.importance[i] = render2::beamImportance(beams[i], cam.position) *
                          (1.0 + std::log1p(metrics[i].areaPx / 1000.0));
    }
    auto totals = [&]() {
        r.totalTriangles = 0; r.totalMarchSteps = 0; r.totalCost = 0;
        for (int c = 0; c < kTierCount; ++c) r.counts[c] = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const TierParams p = tierParams(r.tiers[i]);
            r.totalTriangles += p.triangles();
            r.totalMarchSteps += static_cast<std::uint64_t>(p.marchSteps);
            r.totalCost += estimateCost(metrics[i], r.tiers[i]);
            r.counts[idx(r.tiers[i])]++;
        }
    };
    auto overBudget = [&]() {
        return (cfg.triangleBudget && r.totalTriangles > cfg.triangleBudget) ||
               (cfg.marchStepBudget && r.totalMarchSteps > cfg.marchStepBudget) ||
               (cfg.frameCostBudget > 0 && r.totalCost > cfg.frameCostBudget);
    };
    totals();
    // Importance-ordered degradation, round-robin by tier: least important
    // beams shed a tier first, heroes last; stop as soon as budgets fit.
    // O(n log n + degradations) with incremental totals — the naive
    // rescan-per-degradation version was ~45 ms for 256 beams.
    std::vector<std::size_t> order(n);
    for (std::size_t i = 0; i < n; ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (r.importance[a] != r.importance[b])
            return r.importance[a] < r.importance[b];
        return a > b; // ties: higher index degrades first
    });
    while (overBudget()) {
        bool progressed = false;
        for (std::size_t i : order) {
            if (!overBudget()) break;
            if (r.tiers[i] == BeamTier::Culled) continue;
            const BeamTier lower = static_cast<BeamTier>(idx(r.tiers[i]) - 1);
            r.totalTriangles -= tierParams(r.tiers[i]).triangles() -
                                tierParams(lower).triangles();
            r.totalMarchSteps -= static_cast<std::uint64_t>(
                tierParams(r.tiers[i]).marchSteps - tierParams(lower).marchSteps);
            r.totalCost -= estimateCost(metrics[i], r.tiers[i]) -
                           estimateCost(metrics[i], lower);
            r.counts[idx(r.tiers[i])]--;
            r.counts[idx(lower)]++;
            r.tiers[i] = lower;
            ++r.degradations;
            progressed = true;
        }
        if (!progressed) break;
    }
    r.withinBudget = !overBudget();
    return r;
}

// -------------------------------------------------------- adaptive quality
AdaptiveQuality::AdaptiveQuality(double targetFrameMs) {
    setTargetFrameMs(targetFrameMs);
}
void AdaptiveQuality::setTargetFrameMs(double ms) {
    targetMs_ = clampd(sane(ms, 16.7), 4.0, 100.0);
}
void AdaptiveQuality::reset(double scale) {
    scale_ = clampd(sane(scale, 1.0), 0.35, 1.25);
    ema_ = 0; cooldownSec_ = 0; primed_ = false;
}
bool AdaptiveQuality::update(double frameMs, double dtSec) {
    const double ms = clampd(sane(frameMs, targetMs_), 0.1, 1000.0);
    if (!primed_) { ema_ = ms; primed_ = true; }
    else ema_ += 0.08 * (ms - ema_); // ~12-frame EMA
    cooldownSec_ = std::max(0.0, cooldownSec_ - clampd(sane(dtSec, 0), 0, 1));
    if (cooldownSec_ > 0) return false;
    const double before = scale_;
    if (ema_ > targetMs_ * 1.10) {
        // Over budget: shed quality proportionally to the overshoot.
        scale_ = clampd(scale_ * clampd(targetMs_ / ema_, 0.80, 0.97),
                        0.35, 1.25);
    } else if (ema_ < targetMs_ * 0.72) {
        scale_ = clampd(scale_ * 1.05, 0.35, 1.25); // headroom: creep up
    }
    if (std::abs(scale_ - before) > 1e-4) {
        cooldownSec_ = 0.5;
        return true;
    }
    return false;
}

} // namespace lumen::viz2
