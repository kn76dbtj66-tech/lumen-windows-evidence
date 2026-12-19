// LUMEN render2 — render queue + quality scaling (see header).
#include "lumen/render2/render_queue.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::render2 {
namespace {
using modules::clampd;
using modules::toLower;
} // namespace

const char* toString(QualityTier t) {
    switch (t) {
        case QualityTier::Potato: return "potato";
        case QualityTier::Low: return "low";
        case QualityTier::Medium: return "medium";
        case QualityTier::High: return "high";
        case QualityTier::Ultra: return "ultra";
    }
    return "medium";
}
std::optional<QualityTier> qualityTierFromString(const std::string& s) {
    std::string v = toLower(s);
    for (auto t : {QualityTier::Potato, QualityTier::Low, QualityTier::Medium,
                   QualityTier::High, QualityTier::Ultra})
        if (v == toString(t)) return t;
    if (v == "pi" || v == "raspberry-pi") return QualityTier::Potato;
    return std::nullopt;
}
QualityTier stepTier(QualityTier t, int delta) {
    int v = std::clamp((int)t + delta, (int)QualityTier::Potato,
                       (int)QualityTier::Ultra);
    return (QualityTier)v;
}

QualityParams qualityParams(QualityTier t) {
    QualityParams q;
    switch (t) {
        case QualityTier::Ultra:
            q.resolutionScale = 1.0; q.shadowMapSize = 2048;
            q.pcfRadiusTexels = 2; q.softShadows = true;
            q.varianceShadows = false; q.volumetricSteps = 96;
            q.maxVolumetricBeams = 128; q.beamSegments = 32; q.beamRings = 8;
            q.bloom = true; q.maxShadowCasters = 12; q.lodBias = 1.4;
            q.maxDrawDistanceM = 200; break;
        case QualityTier::High:
            q.resolutionScale = 1.0; q.shadowMapSize = 1024;
            q.pcfRadiusTexels = 1; q.softShadows = true;
            q.volumetricSteps = 48; q.maxVolumetricBeams = 64;
            q.beamSegments = 24; q.beamRings = 6; q.bloom = true;
            q.maxShadowCasters = 8; q.lodBias = 1.0;
            q.maxDrawDistanceM = 140; break;
        case QualityTier::Medium:
            q.resolutionScale = 0.85; q.shadowMapSize = 1024;
            q.pcfRadiusTexels = 1; q.softShadows = false;
            q.volumetricSteps = 32; q.maxVolumetricBeams = 40;
            q.beamSegments = 18; q.beamRings = 5; q.bloom = true;
            q.maxShadowCasters = 6; q.lodBias = 0.85;
            q.maxDrawDistanceM = 110; break;
        case QualityTier::Low:
            q.resolutionScale = 0.7; q.shadowMapSize = 512;
            q.pcfRadiusTexels = 0; q.softShadows = false;
            q.volumetricSteps = 16; q.maxVolumetricBeams = 24;
            q.beamSegments = 12; q.beamRings = 4; q.bloom = false;
            q.maxShadowCasters = 4; q.lodBias = 0.7;
            q.maxDrawDistanceM = 90; break;
        case QualityTier::Potato: // Raspberry Pi-class profile
            q.resolutionScale = 0.5; q.shadowMapSize = 256;
            q.pcfRadiusTexels = 0; q.softShadows = false;
            q.volumetricSteps = 8; q.maxVolumetricBeams = 12;
            q.beamSegments = 8; q.beamRings = 3; q.bloom = false;
            q.maxShadowCasters = 2; q.lodBias = 0.55;
            q.maxDrawDistanceM = 70; break;
    }
    return q;
}

const char* toString(DrawKind k) {
    switch (k) {
        case DrawKind::Opaque: return "opaque";
        case DrawKind::Emissive: return "emissive";
        case DrawKind::Transparent: return "transparent";
        case DrawKind::Beam: return "beam";
        case DrawKind::Overlay: return "overlay";
    }
    return "opaque";
}

int lodForDistance(double distM, double lodBias) {
    double d = distM / std::max(0.1, lodBias);
    if (d < 18) return 0;
    if (d < 40) return 1;
    return 2;
}

RenderQueue buildRenderQueue(const std::vector<DrawItem>& items,
                             const Camera& camera, const QualityParams& q,
                             std::uint32_t activeLayerMask) {
    RenderQueue queue;
    queue.stats.submitted = (int)items.size();
    Frustum frustum = makeFrustum(camera);
    for (const DrawItem& item : items) {
        if ((item.layerMask & activeLayerMask) == 0) {
            ++queue.stats.culledLayer; continue;
        }
        double dist = (item.boundsCenter - camera.position).length();
        if (dist - item.boundsRadiusM > q.maxDrawDistanceM) {
            ++queue.stats.culledDistance; continue;
        }
        // Overlay items (gizmos/labels) skip frustum culling by design.
        if (item.kind != DrawKind::Overlay &&
            !frustum.intersectsSphere(item.boundsCenter, item.boundsRadiusM)) {
            ++queue.stats.culledFrustum; continue;
        }
        QueuedItem qi;
        qi.item = item;
        qi.viewDistanceM = dist;
        qi.lod = lodForDistance(dist, q.lodBias);
        double lodTriScale = qi.lod == 0 ? 1.0 : (qi.lod == 1 ? 0.45 : 0.18);
        qi.estimatedCostMs = 0.002 + item.triangles * lodTriScale * 1.2e-6;
        ++queue.stats.queued;
        queue.stats.triangles += (long long)std::llround(
            item.triangles * lodTriScale);
        ++queue.stats.lodCounts[qi.lod];
        if (item.castShadow) ++queue.stats.shadowCasters;
        switch (item.kind) {
            case DrawKind::Opaque: queue.opaque.push_back(qi); break;
            case DrawKind::Emissive: queue.emissive.push_back(qi); break;
            case DrawKind::Transparent: queue.transparent.push_back(qi); break;
            case DrawKind::Beam: queue.beams.push_back(qi); break;
            case DrawKind::Overlay: queue.overlay.push_back(qi); break;
        }
    }
    auto byStateThenFront = [](const QueuedItem& a, const QueuedItem& b) {
        if (a.item.priority != b.item.priority)
            return a.item.priority < b.item.priority;
        if (a.item.materialId != b.item.materialId)
            return a.item.materialId < b.item.materialId;
        if (a.item.meshId != b.item.meshId) return a.item.meshId < b.item.meshId;
        return a.viewDistanceM < b.viewDistanceM; // front-to-back: early-z
    };
    auto backToFront = [](const QueuedItem& a, const QueuedItem& b) {
        if (a.item.priority != b.item.priority)
            return a.item.priority < b.item.priority;
        return a.viewDistanceM > b.viewDistanceM; // painter's order
    };
    std::sort(queue.opaque.begin(), queue.opaque.end(), byStateThenFront);
    std::sort(queue.emissive.begin(), queue.emissive.end(), byStateThenFront);
    std::sort(queue.transparent.begin(), queue.transparent.end(), backToFront);
    std::sort(queue.beams.begin(), queue.beams.end(), backToFront);
    std::sort(queue.overlay.begin(), queue.overlay.end(),
              [](const QueuedItem& a, const QueuedItem& b) {
                  return a.item.priority < b.item.priority;
              });
    // Batches: consecutive same mesh+material+kind in draw order.
    for (const QueuedItem& qi : queue.ordered()) {
        if (!queue.batches.empty() &&
            queue.batches.back().meshId == qi.item.meshId &&
            queue.batches.back().materialId == qi.item.materialId &&
            queue.batches.back().kind == qi.item.kind) {
            queue.batches.back().itemIds.push_back(qi.item.id);
            queue.batches.back().instanced = true;
        } else {
            RenderBatch batch;
            batch.meshId = qi.item.meshId;
            batch.materialId = qi.item.materialId;
            batch.kind = qi.item.kind;
            batch.itemIds.push_back(qi.item.id);
            queue.batches.push_back(batch);
        }
    }
    queue.stats.batches = (int)queue.batches.size();
    queue.stats.stateChanges = std::max(0, queue.stats.batches - 1);
    for (auto& b : queue.batches)
        if (b.instanced) ++queue.stats.instancedBatches;
    return queue;
}

std::vector<QueuedItem> RenderQueue::ordered() const {
    std::vector<QueuedItem> out;
    out.reserve(stats.queued);
    for (auto* pass : {&opaque, &emissive, &transparent, &beams, &overlay})
        out.insert(out.end(), pass->begin(), pass->end());
    return out;
}

std::string explainQueue(const RenderQueue& q) {
    char buf[512];
    std::snprintf(buf, sizeof(buf),
        "queue: %d submitted, %d queued (%d opaque, %d emissive, %d transparent, "
        "%d beams, %d overlay), culled frustum=%d layer=%d distance=%d, "
        "%lld triangles after LOD (lod0=%d lod1=%d lod2=%d), %d batches "
        "(%d instanced), %d state changes, %d shadow casters",
        q.stats.submitted, q.stats.queued, (int)q.opaque.size(),
        (int)q.emissive.size(), (int)q.transparent.size(), (int)q.beams.size(),
        (int)q.overlay.size(), q.stats.culledFrustum, q.stats.culledLayer,
        q.stats.culledDistance, q.stats.triangles, q.stats.lodCounts[0],
        q.stats.lodCounts[1], q.stats.lodCounts[2], q.stats.batches,
        q.stats.instancedBatches, q.stats.stateChanges, q.stats.shadowCasters);
    return buf;
}

// Cost model coefficients (ms). Relative weights for tier decisions:
// base frame, per draw call, per triangle, per megapixel of fill,
// per volumetric beam-step, per shadow-casting light at 1024^2.
double estimateFrameMs(const FrameCostInput& in, const QualityParams& q) {
    double resScale = clampd(q.resolutionScale, 0.25, 2.0);
    double megapixels = in.viewportWidthPx * in.viewportHeightPx *
                        resScale * resScale / 1e6;
    double ms = 0.6;                                   // base / present
    ms += in.drawItems * 0.004;                        // draw calls
    ms += (double)in.triangles * 1.5e-6;               // vertex
    ms += megapixels * 0.55;                           // fill / shading
    int beams = std::min(in.volumetricBeams, q.maxVolumetricBeams);
    ms += beams * q.volumetricSteps * 0.0016;          // volumetrics
    int casters = std::min(in.shadowCastingLights, q.maxShadowCasters);
    double shadowScale = (double)q.shadowMapSize / 1024.0;
    ms += casters * 0.35 * shadowScale * shadowScale;  // shadow maps
    if (q.softShadows) ms += megapixels * 0.12;
    if (q.bloom) ms += megapixels * 0.30;
    return ms;
}
FrameCostInput costInputFromQueue(const RenderQueue& q, double viewportW,
                                  double viewportH, int volumetricBeams,
                                  int shadowCastingLights) {
    FrameCostInput in;
    in.drawItems = q.stats.queued;
    in.triangles = q.stats.triangles;
    in.volumetricBeams = volumetricBeams;
    in.shadowCastingLights = shadowCastingLights;
    in.viewportWidthPx = viewportW;
    in.viewportHeightPx = viewportH;
    return in;
}

BudgetPlan planFrameBudget(const FrameCostInput& in, double budgetMs,
                           QualityTier maxTier) {
    BudgetPlan plan;
    plan.budgetMs = budgetMs;
    for (int t = (int)maxTier; t >= (int)QualityTier::Potato; --t) {
        QualityTier tier = (QualityTier)t;
        QualityParams params = qualityParams(tier);
        double est = estimateFrameMs(in, params);
        if (est <= budgetMs || tier == QualityTier::Potato) {
            plan.tier = tier; plan.params = params;
            plan.estimatedMs = est; plan.fits = est <= budgetMs;
            break;
        }
    }
    // Shed list vs Ultra, in the order the governor gives things up.
    QualityParams ultra = qualityParams(QualityTier::Ultra);
    const QualityParams& p = plan.params;
    if (p.resolutionScale < ultra.resolutionScale)
        plan.sheds.push_back("dynamic resolution");
    if (!p.bloom && ultra.bloom) plan.sheds.push_back("bloom off");
    if (!p.softShadows && ultra.softShadows)
        plan.sheds.push_back("soft shadows off");
    if (p.volumetricSteps < ultra.volumetricSteps)
        plan.sheds.push_back("volumetric steps reduced");
    if (p.maxVolumetricBeams < ultra.maxVolumetricBeams)
        plan.sheds.push_back("volumetric beam cap reduced");
    if (p.shadowMapSize < ultra.shadowMapSize)
        plan.sheds.push_back("shadow map size reduced");
    if (p.maxShadowCasters < ultra.maxShadowCasters)
        plan.sheds.push_back("shadow-casting light cap reduced");
    if (p.lodBias < ultra.lodBias) plan.sheds.push_back("LOD bias reduced");
    if (!plan.fits)
        plan.sheds.push_back("still over budget at potato: reduce fixture count or viewport");
    return plan;
}

// --------------------------------------------------------------- governor
QualityParams QualityGovernor::effectiveParams() const {
    QualityParams q = qualityParams(tier);
    q.resolutionScale = clampd(q.resolutionScale * dynamicResScale, 0.3, 1.25);
    return q;
}
void QualityGovernor::setTierManual(QualityTier t) {
    tier = t; manualLock = true; dynamicResScale = 1.0;
    downgradeStreak = upgradeStreak = 0;
}
void QualityGovernor::unlock() {
    manualLock = false; framesSinceChange = cooldownFrames;
}
bool QualityGovernor::update(double frameMs) {
    if (frameMs <= 0) return false;
    emaFrameMs = emaFrameMs <= 0 ? frameMs
                                 : emaFrameMs * 0.92 + frameMs * 0.08;
    ++framesSinceChange;
    if (!autoEnabled || manualLock) return false;
    double budget = budgetMs();
    bool overloaded = emaFrameMs > budget * 1.12;
    bool headroom = emaFrameMs < budget * 0.55;
    downgradeStreak = overloaded ? downgradeStreak + 1 : 0;
    upgradeStreak = headroom ? upgradeStreak + 1 : 0;
    if (framesSinceChange < cooldownFrames) return false;
    // Shed resolution first (cheap, reversible), then tier.
    if (downgradeStreak >= 30) {
        if (dynamicResScale > 0.7) {
            dynamicResScale = std::max(0.7, dynamicResScale - 0.1);
        } else if (tier > minTier) {
            tier = stepTier(tier, -1);
            dynamicResScale = 1.0;
        } else if (dynamicResScale > 0.5) {
            dynamicResScale = std::max(0.5, dynamicResScale - 0.1);
        } else return false;
        framesSinceChange = 0; downgradeStreak = 0; ++totalChanges;
        return true;
    }
    if (upgradeStreak >= 240) { // upgrades are deliberately slower
        if (dynamicResScale < 1.0) {
            dynamicResScale = std::min(1.0, dynamicResScale + 0.1);
        } else if (tier < maxTier) {
            tier = stepTier(tier, +1);
        } else return false;
        framesSinceChange = 0; upgradeStreak = 0; ++totalChanges;
        return true;
    }
    return false;
}

} // namespace lumen::render2
