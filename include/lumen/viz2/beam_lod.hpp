#pragma once
// LUMEN viz2 — beam level-of-detail for the visualizer.
// Screen-space error metric (projected beam size in pixels) picks a tier
// per beam; hysteresis + crossfade prevent popping; a greedy budget
// allocator degrades tiers until triangle / volumetric-step / estimated
// frame-cost budgets fit; an adaptive controller trades quality against
// measured frame time. Deterministic, CPU only, demo mode.
#include "lumen/render2/camera_path.hpp"
#include "lumen/render2/volumetric.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace lumen::viz2 {
using modules::Vec3;
using render2::BeamCone;
using render2::Camera;

// Cheapest -> most expensive. Ordering is load-bearing (allocator walks it).
enum class BeamTier {
    Culled = 0,      // off-screen / negligible: draw nothing
    Impostor,        // camera-facing quad strip (2 tris)
    ConeLow,         // additive cone mesh, coarse
    ConeHigh,        // additive cone mesh, fine
    VolumetricLow,   // ray-marched, few steps
    VolumetricHigh,  // ray-marched, many steps
};
const char* toString(BeamTier t);
constexpr int kTierCount = 6;

struct TierParams {
    int segments = 0;      // cone mesh radial segments
    int rings = 0;         // cone mesh axial rings
    int marchSteps = 0;    // volumetric steps per ray
    // Relative fragment cost per covered pixel (cone mesh = 1 baseline).
    double fragCostPerPx = 0.0;
    [[nodiscard]] std::uint64_t triangles() const {
        if (segments <= 0) return 0;
        if (rings <= 1) return static_cast<std::uint64_t>(segments) * 2;
        return static_cast<std::uint64_t>(segments) * (rings - 1) * 2;
    }
};
TierParams tierParams(BeamTier t);

enum class QualityPreset { Low, Balanced, High, Ultra };
const char* toString(QualityPreset q);

struct LodConfig {
    QualityPreset preset = QualityPreset::Balanced;
    // Projected beam diameter (px) thresholds to *enter* each tier from
    // below. Index by tier; Culled/Impostor thresholds are the cull floor.
    double enterPx[kTierCount] = {0, 2, 10, 60, 140, 320};
    double hysteresisFrac = 0.18;  // exit threshold = enter*(1-frac)
    double minIntensity = 0.004;   // below this a beam is Culled
    double crossfadeSec = 0.25;    // tier-change blend duration
    double qualityScale = 1.0;     // adaptive multiplier on thresholds
    // Budgets for the allocator (0 = unlimited).
    std::uint64_t triangleBudget = 0;
    std::uint64_t marchStepBudget = 0;   // sum of steps over volumetric beams
    double frameCostBudget = 0.0;        // estimated cost units (see below)
};
LodConfig configForPreset(QualityPreset q);

struct BeamScreenMetrics {
    double distanceM = 0;        // camera to cone mid-point
    double diameterPx = 0;       // projected field diameter at mid-point
    double lengthPx = 0;         // projected cone length (approx)
    double areaPx = 0;           // diameterPx * lengthPx proxy
    double facing = 0;           // |dot(viewDir, beamDir)| 0 side .. 1 axial
    bool inFrustum = false;
    bool behindCamera = false;
};
BeamScreenMetrics beamScreenMetrics(const BeamCone& b, const Camera& cam,
                                    double viewportHeightPx);

// Ideal tier from metrics alone (no hysteresis / budget).
BeamTier idealTier(const BeamCone& b, const BeamScreenMetrics& m,
                   const LodConfig& cfg);

// Per-beam persistent LOD state (one per fixture instance in the rig).
struct LodState {
    BeamTier tier = BeamTier::Culled;
    BeamTier prevTier = BeamTier::Culled;
    double blend01 = 1.0;    // 1 = fully on `tier`, <1 crossfading from prev
    double dwellSec = 0.0;   // time since last tier change
    bool primed = false;
};
struct LodDecision {
    BeamTier tier = BeamTier::Culled;
    BeamTier prevTier = BeamTier::Culled;
    double blend01 = 1.0;
    bool changed = false;
    BeamScreenMetrics metrics;
    std::uint64_t triangles = 0;
    int marchSteps = 0;
    double estCost = 0.0; // areaPx * fragCostPerPx / 1000 (kpx-cost units)
};
// Stateful update: hysteresis band + crossfade timer. dtSec<=0 = snap.
LodDecision updateLod(LodState& state, const BeamCone& b, const Camera& cam,
                      double viewportHeightPx, const LodConfig& cfg,
                      double dtSec);
// Estimated cost of rendering beam `b` at tier `t` given its metrics.
double estimateCost(const BeamScreenMetrics& m, BeamTier t);

// ------------------------------------------------------- budget allocator
struct AllocResult {
    std::vector<BeamTier> tiers;      // per input beam
    std::vector<double> importance;   // per input beam (allocator ranking)
    std::uint64_t totalTriangles = 0;
    std::uint64_t totalMarchSteps = 0;
    double totalCost = 0.0;
    int counts[kTierCount] = {};
    bool withinBudget = true;         // false only if even Impostor overflow
    int degradations = 0;             // tier-steps removed by the allocator
};
// Start from each beam's ideal tier, then degrade least-important beams
// first (round-robin by tier, heroes last) until all budgets fit.
// Deterministic: importance ties break toward the higher beam index.
// Culled beams never upgrade. O(n log n + degradations).
AllocResult allocateBeamLod(const std::vector<BeamCone>& beams,
                            const Camera& cam, double viewportHeightPx,
                            const LodConfig& cfg);

// ---------------------------------------------------- adaptive controller
// Dynamic-quality loop: feed measured frame times; qualityScale moves in
// [minScale, maxScale] with EMA smoothing, dead-band and cooldown so it
// cannot oscillate every frame. Lower scale = cheaper (thresholds rise).
class AdaptiveQuality {
  public:
    explicit AdaptiveQuality(double targetFrameMs = 16.7);
    void setTargetFrameMs(double ms);
    // Returns true when qualityScale changed this frame.
    bool update(double frameMs, double dtSec);
    [[nodiscard]] double qualityScale() const { return scale_; }
    [[nodiscard]] double emaFrameMs() const { return ema_; }
    void reset(double scale = 1.0);
    // Apply the current scale to a config (returns adjusted copy).
    [[nodiscard]] LodConfig applyTo(LodConfig cfg) const {
        cfg.qualityScale = scale_;
        return cfg;
    }

  private:
    double targetMs_;
    double ema_ = 0.0;
    double scale_ = 1.0;
    double cooldownSec_ = 0.0;
    bool primed_ = false;
};

} // namespace lumen::viz2
