#pragma once
// LUMEN render2 — render queue (cull / LOD / sort / batch), quality tiers,
// dynamic-resolution + tier governor, and a frame-budget planner. CPU only;
// the GPU/Qt Quick 3D layer consumes the ordered queue. Demo mode.
#include "lumen/modules/common.hpp"
#include "lumen/render2/camera_path.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::render2 {
using modules::Vec3;

// ------------------------------------------------------------ quality
enum class QualityTier { Potato, Low, Medium, High, Ultra };
const char* toString(QualityTier t);
std::optional<QualityTier> qualityTierFromString(const std::string& s);
QualityTier stepTier(QualityTier t, int delta); // clamped

struct QualityParams {
    double resolutionScale = 1.0;      // dynamic resolution multiplier
    int shadowMapSize = 1024;
    int pcfRadiusTexels = 1;
    bool softShadows = true;           // PCSS
    bool varianceShadows = false;
    int volumetricSteps = 48;
    int maxVolumetricBeams = 64;
    int beamSegments = 24, beamRings = 6;
    bool bloom = true;
    int maxShadowCasters = 8;          // lights casting shadows
    double lodBias = 1.0;              // >1 keeps detail farther
    double maxDrawDistanceM = 120.0;
};
QualityParams qualityParams(QualityTier t);

// --------------------------------------------------------------- queue
enum class DrawKind { Opaque, Emissive, Transparent, Beam, Overlay };
const char* toString(DrawKind k);

struct DrawItem {
    std::uint64_t id = 0;
    DrawKind kind = DrawKind::Opaque;
    std::uint64_t meshId = 0, materialId = 0;
    Vec3 boundsCenter{};
    double boundsRadiusM = 0.5;
    int triangles = 100;
    int priority = 0;                  // higher drawn later within its pass
    std::uint32_t layerMask = 1;
    bool castShadow = true, receiveShadow = true;
};
struct QueuedItem {
    DrawItem item;
    double viewDistanceM = 0;
    int lod = 0;                       // 0 full .. 2 far
    double estimatedCostMs = 0;
};
struct RenderBatch {
    std::uint64_t meshId = 0, materialId = 0;
    DrawKind kind = DrawKind::Opaque;
    std::vector<std::uint64_t> itemIds;
    bool instanced = false;            // >1 item sharing mesh+material
};
struct QueueStats {
    int submitted = 0, culledFrustum = 0, culledLayer = 0, culledDistance = 0;
    int queued = 0, shadowCasters = 0;
    long long triangles = 0;
    int batches = 0, stateChanges = 0, instancedBatches = 0;
    int lodCounts[3] = {0, 0, 0};
};
struct RenderQueue {
    std::vector<QueuedItem> opaque, emissive, transparent, beams, overlay;
    std::vector<RenderBatch> batches;  // in draw order
    QueueStats stats;
    std::vector<QueuedItem> ordered() const; // opaque->emissive->transparent->beams->overlay
    bool empty() const { return stats.queued == 0; }
};
// Cull (frustum/layer/distance), assign LOD, sort each pass (opaque grouped
// by material+mesh then front-to-back; transparent/beams back-to-front),
// and build instancing batches.
RenderQueue buildRenderQueue(const std::vector<DrawItem>& items,
                             const Camera& camera, const QualityParams& q,
                             std::uint32_t activeLayerMask = 0xFFFFFFFFu);
int lodForDistance(double distM, double lodBias = 1.0);
std::string explainQueue(const RenderQueue& q); // AI explain hook

// ---------------------------------------------------------- cost model
struct FrameCostInput {
    int drawItems = 0;
    long long triangles = 0;
    int volumetricBeams = 0;
    int shadowCastingLights = 0;
    double viewportWidthPx = 1920, viewportHeightPx = 1080;
};
// Documented linear cost model (ms): coefficients in render_queue.cpp,
// calibrated as relative weights, not a promise on any specific GPU.
double estimateFrameMs(const FrameCostInput& in, const QualityParams& q);
FrameCostInput costInputFromQueue(const RenderQueue& q, double viewportW,
                                  double viewportH, int volumetricBeams,
                                  int shadowCastingLights);

struct BudgetPlan {
    QualityTier tier = QualityTier::Medium;
    QualityParams params;
    double estimatedMs = 0, budgetMs = 16.7;
    bool fits = false;
    std::vector<std::string> sheds;    // what was given up vs Ultra
};
// Highest tier whose estimate fits the budget; Potato + shed list if none do.
BudgetPlan planFrameBudget(const FrameCostInput& in, double budgetMs = 16.7,
                           QualityTier maxTier = QualityTier::Ultra);

// ------------------------------------------------------------ governor
// Holds a target frame rate: dynamic resolution first, tier steps second,
// with EMA smoothing, sustained-load thresholds and a cooldown (hysteresis)
// so quality does not oscillate. Manual lock pins the tier.
struct QualityGovernor {
    QualityTier tier = QualityTier::High;
    QualityTier minTier = QualityTier::Potato;
    QualityTier maxTier = QualityTier::Ultra;
    double targetFps = 60.0;
    bool autoEnabled = true;
    bool manualLock = false;
    double dynamicResScale = 1.0;      // relative to tier resolutionScale
    double emaFrameMs = 0;
    int framesSinceChange = 0;
    int totalChanges = 0;
    int cooldownFrames = 90;
    int downgradeStreak = 0, upgradeStreak = 0;
    QualityParams effectiveParams() const;
    // Feed one measured frame; returns true when tier/resolution changed.
    bool update(double frameMs);
    void setTierManual(QualityTier t); // pins tier until unlock()
    void unlock();
    double budgetMs() const { return 1000.0 / targetFps; }
};

} // namespace lumen::render2
