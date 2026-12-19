// LUMEN render2 — cameras and camera paths (see header).
#include "lumen/render2/camera_path.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::render2 {
namespace {
using modules::clamp01;
using modules::clampd;
using modules::deg2rad;
Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 lerpVec(Vec3 a, Vec3 b, double t) { return a + (b - a) * t; }
Vec3 catmullRom(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, double t) {
    double t2 = t * t, t3 = t2 * t;
    auto axis = [&](double a, double b, double c, double d) {
        return 0.5 * (2 * b + (-a + c) * t +
                      (2 * a - 5 * b + 4 * c - d) * t2 +
                      (-a + 3 * b - 3 * c + d) * t3);
    };
    return {axis(p0.x, p1.x, p2.x, p3.x), axis(p0.y, p1.y, p2.y, p3.y),
            axis(p0.z, p1.z, p2.z, p3.z)};
}
} // namespace

CameraBasis cameraBasis(const Camera& c) {
    Vec3 forward = (c.target - c.position).normalized();
    if (forward.length() < 1e-9) forward = {0, 0, -1};
    Vec3 helper = std::abs(forward.y) < 0.95 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    Vec3 right = cross(forward, helper).normalized();
    Vec3 up = cross(right, forward).normalized();
    if (std::abs(c.rollDeg) > 1e-9) {
        double cs = std::cos(deg2rad(c.rollDeg)), sn = std::sin(deg2rad(c.rollDeg));
        Vec3 r2 = right * cs + up * sn;
        Vec3 u2 = up * cs - right * sn;
        right = r2; up = u2;
    }
    return {forward, right, up};
}

ScreenPoint projectPoint(const Camera& c, Vec3 point, double viewportW,
                         double viewportH) {
    ScreenPoint out;
    auto basis = cameraBasis(c);
    Vec3 rel = point - c.position;
    double depth = rel.dot(basis.forward);
    out.depthM = depth;
    out.behind = depth <= 0;
    if (out.behind) return out;
    double tanHalf = std::tan(deg2rad(clampd(c.fovDeg, 1, 179) * 0.5));
    double aspect = c.aspect > 0 ? c.aspect
        : (viewportH > 0 ? viewportW / viewportH : 1.0);
    out.ndcX = rel.dot(basis.right) / (depth * tanHalf * aspect);
    out.ndcY = rel.dot(basis.up) / (depth * tanHalf);
    out.x = (out.ndcX * 0.5 + 0.5) * viewportW;
    out.y = (0.5 - out.ndcY * 0.5) * viewportH;
    out.inside = std::abs(out.ndcX) <= 1 && std::abs(out.ndcY) <= 1 &&
                 depth >= c.nearM && depth <= c.farM;
    return out;
}

Vec3 rayDirectionThroughNdc(const Camera& c, double ndcX, double ndcY) {
    auto basis = cameraBasis(c);
    double tanHalf = std::tan(deg2rad(clampd(c.fovDeg, 1, 179) * 0.5));
    Vec3 dir = basis.forward + basis.right * (ndcX * tanHalf * c.aspect) +
               basis.up * (ndcY * tanHalf);
    return dir.normalized();
}
Vec3 rayDirectionThroughPixel(const Camera& c, double px, double py,
                              double viewportW, double viewportH) {
    double ndcX = viewportW > 0 ? (px / viewportW) * 2 - 1 : 0;
    double ndcY = viewportH > 0 ? 1 - (py / viewportH) * 2 : 0;
    return rayDirectionThroughNdc(c, ndcX, ndcY);
}

double Plane::distanceTo(Vec3 p) const { return normal.dot(p) + d; }

Frustum makeFrustum(const Camera& c) {
    auto basis = cameraBasis(c);
    double tanHalf = std::tan(deg2rad(clampd(c.fovDeg, 1, 179) * 0.5));
    double tanH = tanHalf * c.aspect;
    Frustum f;
    auto planeThrough = [&](Vec3 normal) {
        Plane p; p.normal = normal.normalized();
        p.d = -p.normal.dot(c.position);
        return p;
    };
    f.planes[0] = planeThrough(basis.forward);
    f.planes[0].d -= c.nearM;
    f.planes[1] = planeThrough(basis.forward * -1.0);
    f.planes[1].d += c.farM;
    // Side planes through the camera position, normals pointing inward.
    f.planes[2] = planeThrough(cross(basis.up, basis.forward + basis.right * -tanH));
    f.planes[3] = planeThrough(cross(basis.forward + basis.right * tanH, basis.up));
    f.planes[4] = planeThrough(cross(basis.forward + basis.up * -tanHalf, basis.right));
    f.planes[5] = planeThrough(cross(basis.right, basis.forward + basis.up * tanHalf));
    // Guard against sign flips from the cross-product order: the target
    // point must be inside every side plane.
    for (int i = 2; i < 6; ++i)
        if (f.planes[i].distanceTo(c.target) < 0) {
            f.planes[i].normal = f.planes[i].normal * -1.0;
            f.planes[i].d = -f.planes[i].d;
        }
    return f;
}
bool Frustum::containsPoint(Vec3 p) const {
    for (auto& plane : planes) if (plane.distanceTo(p) < 0) return false;
    return true;
}
bool Frustum::intersectsSphere(Vec3 center, double radiusM) const {
    for (auto& plane : planes)
        if (plane.distanceTo(center) < -std::max(0.0, radiusM)) return false;
    return true;
}
bool Frustum::intersectsAabb(const Aabb& box) const {
    if (!box.valid) return false;
    Vec3 center = box.center();
    double radius = box.size().length() * 0.5;
    return intersectsSphere(center, radius);
}
std::array<Vec3, 8> frustumCorners(const Camera& c) {
    auto basis = cameraBasis(c);
    double tanHalf = std::tan(deg2rad(clampd(c.fovDeg, 1, 179) * 0.5));
    std::array<Vec3, 8> out{};
    int i = 0;
    for (double dist : {c.nearM, c.farM}) {
        double hh = tanHalf * dist, hw = hh * c.aspect;
        Vec3 centre = c.position + basis.forward * dist;
        out[i++] = centre - basis.right * hw - basis.up * hh;
        out[i++] = centre + basis.right * hw - basis.up * hh;
        out[i++] = centre + basis.right * hw + basis.up * hh;
        out[i++] = centre - basis.right * hw + basis.up * hh;
    }
    return out;
}

// ------------------------------------------------------------------ paths
double applyEase(Ease e, double t01) {
    double t = clamp01(t01);
    switch (e) {
        case Ease::Linear: return t;
        case Ease::SmoothStep: return t * t * (3 - 2 * t);
        case Ease::EaseInOutCubic:
            return t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2;
        case Ease::EaseOutCubic: return 1 - std::pow(1 - t, 3);
        case Ease::Hold: return t >= 1 ? 1 : 0;
    }
    return t;
}
const char* toString(Ease e) {
    switch (e) {
        case Ease::Linear: return "linear";
        case Ease::SmoothStep: return "smoothstep";
        case Ease::EaseInOutCubic: return "ease-in-out-cubic";
        case Ease::EaseOutCubic: return "ease-out-cubic";
        case Ease::Hold: return "hold";
    }
    return "linear";
}

double CameraPath::duration() const {
    return keys.size() < 2 ? 0 : keys.back().timeSec - keys.front().timeSec;
}
namespace {
double mapTime(const CameraPath& path, double timeSec) {
    if (path.keys.empty()) return 0;
    double start = path.keys.front().timeSec;
    double dur = path.duration();
    if (dur <= 0) return start;
    double t = timeSec - start;
    switch (path.loop) {
        case LoopMode::Clamp: t = clampd(t, 0, dur); break;
        case LoopMode::Loop:
            t = std::fmod(t, dur); if (t < 0) t += dur; break;
        case LoopMode::PingPong: {
            double period = 2 * dur;
            t = std::fmod(t, period); if (t < 0) t += period;
            if (t > dur) t = period - t;
            break;
        }
    }
    return start + t;
}
} // namespace

Camera CameraPath::sample(double timeSec) const {
    Camera cam;
    cam.aspect = aspect;
    if (keys.empty()) return cam;
    if (keys.size() == 1) {
        cam.position = keys[0].position; cam.target = keys[0].target;
        cam.fovDeg = keys[0].fovDeg; cam.rollDeg = keys[0].rollDeg;
        return cam;
    }
    double t = mapTime(*this, timeSec);
    size_t seg = 0;
    while (seg + 1 < keys.size() - 1 && t > keys[seg + 1].timeSec) ++seg;
    const auto& a = keys[seg];
    const auto& b = keys[seg + 1];
    double span = std::max(1e-9, b.timeSec - a.timeSec);
    double local = clamp01((t - a.timeSec) / span);
    double eased = applyEase(a.easeToNext, local);
    if (keys.size() >= 4) {
        const auto& p0 = keys[seg == 0 ? 0 : seg - 1];
        const auto& p3 = keys[std::min(keys.size() - 1, seg + 2)];
        cam.position = catmullRom(p0.position, a.position, b.position,
                                  p3.position, eased);
        cam.target = catmullRom(p0.target, a.target, b.target, p3.target, eased);
    } else {
        cam.position = lerpVec(a.position, b.position, eased);
        cam.target = lerpVec(a.target, b.target, eased);
    }
    cam.fovDeg = a.fovDeg + (b.fovDeg - a.fovDeg) * eased;
    cam.rollDeg = a.rollDeg + (b.rollDeg - a.rollDeg) * eased;
    return cam;
}

double CameraPath::pathLength(int samples) const {
    if (keys.size() < 2) return 0;
    samples = std::max(2, samples);
    double total = 0;
    Vec3 prev = sample(keys.front().timeSec).position;
    for (int i = 1; i <= samples; ++i) {
        double t = keys.front().timeSec + duration() * i / samples;
        Vec3 pos = sample(t).position;
        total += (pos - prev).length();
        prev = pos;
    }
    return total;
}
Camera CameraPath::sampleByDistance(double distM) const {
    if (keys.size() < 2) return sample(0);
    const int steps = 200;
    double total = pathLength(steps);
    double want = clampd(distM, 0, total);
    Vec3 prev = sample(keys.front().timeSec).position;
    double acc = 0;
    for (int i = 1; i <= steps; ++i) {
        double t = keys.front().timeSec + duration() * i / steps;
        Vec3 pos = sample(t).position;
        double segLen = (pos - prev).length();
        if (acc + segLen >= want) {
            double frac = segLen > 1e-12 ? (want - acc) / segLen : 0;
            double tPrev = keys.front().timeSec + duration() * (i - 1) / steps;
            return sample(tPrev + (t - tPrev) * frac);
        }
        acc += segLen; prev = pos;
    }
    return sample(keys.back().timeSec);
}
Camera CameraPath::sampleConstantSpeed(double timeSec) const {
    if (keys.size() < 2 || duration() <= 0) return sample(timeSec);
    double t = mapTime(*this, timeSec);
    double frac = (t - keys.front().timeSec) / duration();
    return sampleByDistance(frac * pathLength());
}
double CameraPath::speedAt(double timeSec) const {
    double dt = 0.01;
    Vec3 a = sample(timeSec).position;
    Vec3 b = sample(timeSec + dt).position;
    return (b - a).length() / dt;
}

CameraPath sanitizePath(CameraPath p) {
    std::sort(p.keys.begin(), p.keys.end(),
              [](const CameraKeyframe& a, const CameraKeyframe& b) {
                  return a.timeSec < b.timeSec;
              });
    std::vector<CameraKeyframe> kept;
    for (auto& k : p.keys) {
        k.fovDeg = clampd(k.fovDeg, 5, 170);
        if (!kept.empty() && std::abs(k.timeSec - kept.back().timeSec) < 1e-6)
            kept.back() = k;
        else kept.push_back(k);
    }
    p.keys = kept;
    return p;
}
std::vector<std::string> validatePath(const CameraPath& p,
                                      const std::vector<Aabb>& keepOut) {
    std::vector<std::string> issues;
    if (p.keys.empty()) { issues.push_back("path has no keyframes"); return issues; }
    if (p.keys.size() == 1) issues.push_back("path has a single keyframe (static camera)");
    for (size_t i = 0; i < p.keys.size(); ++i) {
        const auto& k = p.keys[i];
        if (i > 0 && k.timeSec <= p.keys[i - 1].timeSec)
            issues.push_back("keyframe times are not strictly increasing");
        if ((k.target - k.position).length() < 1e-6)
            issues.push_back("keyframe target equals position");
        if (k.fovDeg < 5 || k.fovDeg > 170)
            issues.push_back("keyframe fov out of 5..170");
        for (auto& box : keepOut)
            if (box.valid && k.position.x >= box.min.x && k.position.x <= box.max.x &&
                k.position.y >= box.min.y && k.position.y <= box.max.y &&
                k.position.z >= box.min.z && k.position.z <= box.max.z)
                issues.push_back("keyframe camera inside keep-out volume");
    }
    return issues;
}

Camera applyShake(Camera c, double timeSec, const ShakeParams& p) {
    auto noise = [&](double phase, double freqMul) {
        double s = p.seed * 1.37 + phase;
        return std::sin(timeSec * p.frequencyHz * freqMul * 2 * modules::kPi + s) * 0.6 +
               std::sin(timeSec * p.frequencyHz * freqMul * 2.7 * modules::kPi + s * 2.1) * 0.4;
    };
    auto basis = cameraBasis(c);
    c.position = c.position + basis.right * (noise(0, 1.0) * p.amplitudeM) +
                 basis.up * (noise(2.3, 1.3) * p.amplitudeM);
    c.rollDeg += noise(4.1, 0.8) * p.amplitudeDeg;
    return c;
}

// ---------------------------------------------------------------- presets
CameraPath presetOrbit(Vec3 center, double radiusM, double heightM,
                       double durationSec, double revolutions) {
    CameraPath path; path.name = "orbit"; path.loop = LoopMode::Loop;
    int keys = std::max(4, (int)std::lround(8 * std::abs(revolutions)));
    for (int i = 0; i <= keys; ++i) {
        double t = double(i) / keys;
        double ang = t * revolutions * 2 * modules::kPi;
        CameraKeyframe k;
        k.timeSec = t * durationSec;
        k.position = {center.x + std::sin(ang) * radiusM, heightM,
                      center.z + std::cos(ang) * radiusM};
        k.target = center;
        k.easeToNext = Ease::Linear;
        path.keys.push_back(k);
    }
    return path;
}
CameraPath presetCrane(Vec3 stageCenter, double durationSec) {
    CameraPath path; path.name = "crane";
    Vec3 base{stageCenter.x - 6, 1.2, stageCenter.z + 10};
    auto key = [&](double t, Vec3 pos, double fov) {
        CameraKeyframe k; k.timeSec = t * durationSec; k.position = pos;
        k.target = stageCenter; k.fovDeg = fov; path.keys.push_back(k);
    };
    key(0, base, 55);
    key(0.4, {base.x + 2, 4.5, base.z - 2}, 50);
    key(0.75, {stageCenter.x, 8.5, stageCenter.z + 7}, 45);
    key(1.0, {stageCenter.x + 3, 6.0, stageCenter.z + 9}, 48);
    return path;
}
CameraPath presetDollyIn(Vec3 from, Vec3 to, Vec3 target, double durationSec) {
    CameraPath path; path.name = "dolly-in";
    CameraKeyframe a; a.timeSec = 0; a.position = from; a.target = target;
    a.fovDeg = 55; a.easeToNext = Ease::EaseInOutCubic;
    CameraKeyframe b; b.timeSec = durationSec; b.position = to;
    b.target = target; b.fovDeg = 42;
    path.keys = {a, b};
    return path;
}
CameraPath presetTopSweep(Vec3 boundsMin, Vec3 boundsMax, double durationSec) {
    CameraPath path; path.name = "top-sweep";
    Vec3 centre{(boundsMin.x + boundsMax.x) / 2, boundsMin.y,
                (boundsMin.z + boundsMax.z) / 2};
    double height = boundsMax.y + 10;
    auto key = [&](double t, double x) {
        CameraKeyframe k; k.timeSec = t * durationSec;
        k.position = {x, height, centre.z + 2};
        k.target = {x, boundsMin.y, centre.z};
        k.fovDeg = 50; path.keys.push_back(k);
    };
    key(0, boundsMin.x); key(0.5, centre.x); key(1.0, boundsMax.x);
    return path;
}
CameraPath presetFohToStage(Vec3 boundsMin, Vec3 boundsMax, double durationSec) {
    Vec3 centre{(boundsMin.x + boundsMax.x) / 2,
                (boundsMin.y + boundsMax.y) / 2,
                (boundsMin.z + boundsMax.z) / 2};
    double width = std::max(4.0, boundsMax.x - boundsMin.x);
    Vec3 foh{centre.x, boundsMax.y + 2, boundsMax.z + width * 1.6};
    Vec3 near{centre.x - width * 0.3, boundsMin.y + 1.8, boundsMax.z + 3};
    CameraPath path = presetDollyIn(foh, near, centre, durationSec);
    path.name = "foh-to-stage";
    return path;
}
std::vector<std::string> cameraPresetNames() {
    return {"orbit", "crane", "dolly-in", "top-sweep", "foh-to-stage"};
}
std::optional<CameraPath> makeCameraPreset(const std::string& name,
                                           Vec3 boundsMin, Vec3 boundsMax,
                                           double durationSec) {
    Vec3 centre{(boundsMin.x + boundsMax.x) / 2,
                (boundsMin.y + boundsMax.y) / 2,
                (boundsMin.z + boundsMax.z) / 2};
    double radius = std::max(6.0, (boundsMax - boundsMin).length() * 0.75);
    if (name == "orbit")
        return presetOrbit(centre, radius, boundsMax.y + 3, durationSec);
    if (name == "crane") return presetCrane(centre, durationSec);
    if (name == "dolly-in")
        return presetDollyIn({centre.x, centre.y + 2, boundsMax.z + radius},
                             {centre.x, centre.y + 1, boundsMax.z + 3},
                             centre, durationSec);
    if (name == "top-sweep") return presetTopSweep(boundsMin, boundsMax, durationSec);
    if (name == "foh-to-stage") return presetFohToStage(boundsMin, boundsMax, durationSec);
    return std::nullopt;
}

// ---------------------------------------------------------------- layouts
std::vector<ViewportRect> layoutViewports(LayoutKind kind, double widthPx,
                                          double heightPx, double marginPx) {
    double m = std::max(0.0, marginPx);
    double w = std::max(0.0, widthPx), h = std::max(0.0, heightPx);
    switch (kind) {
        case LayoutKind::Single:
            return {{m, m, w - 2 * m, h - 2 * m, "main"}};
        case LayoutKind::SideBySide: {
            double hw = (w - 3 * m) / 2;
            return {{m, m, hw, h - 2 * m, "left"},
                    {2 * m + hw, m, hw, h - 2 * m, "right"}};
        }
        case LayoutKind::Quad: {
            double hw = (w - 3 * m) / 2, hh = (h - 3 * m) / 2;
            return {{m, m, hw, hh, "foh"}, {2 * m + hw, m, hw, hh, "top"},
                    {m, 2 * m + hh, hw, hh, "stage"},
                    {2 * m + hw, 2 * m + hh, hw, hh, "side"}};
        }
        case LayoutKind::PictureInPicture: {
            double pw = w * 0.28, ph = h * 0.28;
            return {{0, 0, w, h, "main"},
                    {w - pw - m, h - ph - m, pw, ph, "pip"}};
        }
        case LayoutKind::Triple: {
            double mainW = (w - 3 * m) * 0.62;
            double sideW = w - 3 * m - mainW;
            double hh = (h - 3 * m) / 2;
            return {{m, m, mainW, h - 2 * m, "main"},
                    {2 * m + mainW, m, sideW, hh, "top"},
                    {2 * m + mainW, 2 * m + hh, sideW, hh, "side"}};
        }
    }
    return {};
}

} // namespace lumen::render2
