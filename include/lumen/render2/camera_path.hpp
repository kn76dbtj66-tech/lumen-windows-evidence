#pragma once
// LUMEN render2 — cameras, frustum culling, keyframed camera paths
// (Catmull-Rom, arc-length, shake, presets) and viewport layouts. CPU only.
#include "lumen/modules/common.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::render2 {
using modules::Aabb;
using modules::Vec3;

struct Camera {
    Vec3 position{0, 1.6, 12};
    Vec3 target{0, 1.5, 0};
    double fovDeg = 50.0;              // vertical
    double aspect = 16.0 / 9.0;
    double nearM = 0.1, farM = 120.0;
    double rollDeg = 0.0;
};
struct CameraBasis { Vec3 forward, right, up; };
CameraBasis cameraBasis(const Camera& c);

struct ScreenPoint {
    double x = 0, y = 0;               // pixels, origin top-left
    double ndcX = 0, ndcY = 0;         // -1..1
    double depthM = 0;                 // along forward
    bool behind = false, inside = false;
};
ScreenPoint projectPoint(const Camera& c, Vec3 point, double viewportW,
                         double viewportH);
Vec3 rayDirectionThroughNdc(const Camera& c, double ndcX, double ndcY);
Vec3 rayDirectionThroughPixel(const Camera& c, double px, double py,
                              double viewportW, double viewportH);

struct Plane { Vec3 normal{0, 1, 0}; double d = 0; // dot(n,p)+d >= 0 is inside
               double distanceTo(Vec3 p) const; };
struct Frustum {
    std::array<Plane, 6> planes{};     // near, far, left, right, bottom, top
    bool containsPoint(Vec3 p) const;
    bool intersectsSphere(Vec3 center, double radiusM) const;
    bool intersectsAabb(const Aabb& box) const;
};
Frustum makeFrustum(const Camera& c);
std::array<Vec3, 8> frustumCorners(const Camera& c);

// ---------------------------------------------------------------- paths
enum class Ease { Linear, SmoothStep, EaseInOutCubic, EaseOutCubic, Hold };
double applyEase(Ease e, double t01);
const char* toString(Ease e);
enum class LoopMode { Clamp, Loop, PingPong };

struct CameraKeyframe {
    double timeSec = 0;
    Vec3 position{}, target{};
    double fovDeg = 50.0, rollDeg = 0.0;
    Ease easeToNext = Ease::SmoothStep;
};
struct CameraPath {
    std::string name = "path";
    std::vector<CameraKeyframe> keys;  // sorted by time (sanitizePath fixes)
    LoopMode loop = LoopMode::Clamp;
    double aspect = 16.0 / 9.0;
    double duration() const;           // last key time (0 when <2 keys)
    Camera sample(double timeSec) const;          // Catmull-Rom pos/target
    double pathLength(int samples = 200) const;   // metres travelled
    Camera sampleByDistance(double distM) const;  // constant-speed lookup
    Camera sampleConstantSpeed(double timeSec) const;
    double speedAt(double timeSec) const;         // m/s, numeric
};
CameraPath sanitizePath(CameraPath p); // sort, dedupe times, clamp fov
std::vector<std::string> validatePath(const CameraPath& p,
                                      const std::vector<Aabb>& keepOut = {});

// Deterministic handheld/crane shake (seeded sum of sines, no RNG state).
struct ShakeParams {
    double amplitudeM = 0.02, amplitudeDeg = 0.15, frequencyHz = 0.7;
    std::uint32_t seed = 3;
};
Camera applyShake(Camera c, double timeSec, const ShakeParams& p = {});

// Presets over a stage bounds box (min/max corners, metres).
CameraPath presetOrbit(Vec3 center, double radiusM, double heightM,
                       double durationSec = 20, double revolutions = 1);
CameraPath presetCrane(Vec3 stageCenter, double durationSec = 12);
CameraPath presetDollyIn(Vec3 from, Vec3 to, Vec3 target, double durationSec = 8);
CameraPath presetTopSweep(Vec3 boundsMin, Vec3 boundsMax, double durationSec = 14);
CameraPath presetFohToStage(Vec3 boundsMin, Vec3 boundsMax, double durationSec = 10);
std::vector<std::string> cameraPresetNames();
std::optional<CameraPath> makeCameraPreset(const std::string& name,
                                           Vec3 boundsMin, Vec3 boundsMax,
                                           double durationSec = 12);

// ------------------------------------------------------- viewport layout
enum class LayoutKind { Single, SideBySide, Quad, PictureInPicture, Triple };
struct ViewportRect {
    double x = 0, y = 0, w = 0, h = 0; // pixels
    std::string name;
};
std::vector<ViewportRect> layoutViewports(LayoutKind kind, double widthPx,
                                          double heightPx, double marginPx = 8);

} // namespace lumen::render2
