#include "lumen/led9/xr_anamorphic.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::led9 {
namespace {
bool cornerValid(const CornerSpec& s, IssueList& issues) {
    bool ok = true;
    if (!positiveFinite(s.leftWidthM) || !positiveFinite(s.rightWidthM) ||
        !positiveFinite(s.heightM) || !positiveFinite(s.sweetDistanceM) ||
        !positiveFinite(s.pitchMm)) {
        addIssue(issues, Severity::Error, "xr.corner_spec",
                 "corner widths/height/distance/pitch must be positive");
        ok = false;
    }
    if (!finiteIn(s.interiorAngleDeg, 30.0, 180.0)) {
        addIssue(issues, Severity::Error, "xr.corner_angle",
                 "interior angle must be within [30,180] degrees");
        ok = false;
    }
    return ok;
}
}  // namespace

double fovDeg(double sensorMm, double focalMm) {
    if (!positiveFinite(sensorMm) || !positiveFinite(focalMm)) return 0.0;
    return 2.0 * radToDeg(std::atan(sensorMm / (2.0 * focalMm)));
}

InnerFrustum evaluateInnerFrustum(const CameraSpec& cam, const WallSpec& wall,
                                  double overscanFraction) {
    InnerFrustum out;
    out.overscanFraction = overscanFraction;
    if (!positiveFinite(cam.sensorWidthMm) ||
        !positiveFinite(cam.sensorHeightMm) || !positiveFinite(cam.focalMm) ||
        !positiveFinite(cam.distanceToWallM) ||
        !std::isfinite(cam.yawDeg) || !std::isfinite(cam.pitchDeg) ||
        !positiveFinite(wall.widthM) || !positiveFinite(wall.heightM) ||
        !positiveFinite(wall.pitchMm) ||
        !nonNegativeFinite(overscanFraction)) {
        addIssue(out.issues, Severity::Error, "xr.frustum_spec",
                 "camera/wall/overscan values must be positive and finite");
        return out;
    }
    out.valid = true;
    out.hFovDeg = fovDeg(cam.sensorWidthMm, cam.focalMm);
    out.vFovDeg = fovDeg(cam.sensorHeightMm, cam.focalMm);
    const double d = cam.distanceToWallM;
    out.footprintWidthM =
        2.0 * d * std::tan(degToRad(out.hFovDeg) / 2.0);
    out.footprintHeightM =
        2.0 * d * std::tan(degToRad(out.vFovDeg) / 2.0);
    out.centreXM = d * std::tan(degToRad(cam.yawDeg));
    out.centreZM = d * std::tan(degToRad(cam.pitchDeg));
    const double pitchM = wall.pitchMm / 1000.0;
    out.coveredPxX = out.footprintWidthM / pitchM;
    out.coveredPxY = out.footprintHeightM / pitchM;
    out.wallFraction = clamp01(out.footprintWidthM * out.footprintHeightM /
                               (wall.widthM * wall.heightM));
    out.fitsWall =
        std::abs(out.centreXM) + out.footprintWidthM / 2.0 <=
            wall.widthM / 2.0 &&
        std::abs(out.centreZM) + out.footprintHeightM / 2.0 <=
            wall.heightM / 2.0;
    if (!out.fitsWall)
        addIssue(out.issues, Severity::Warning, "xr.frustum_spill",
                 "inner frustum spills past the wall; the spill needs "
                 "outer-frustum (lower-detail) rendering or a wider wall");
    out.renderWidthPx = out.coveredPxX * (1.0 + overscanFraction);
    out.renderHeightPx = out.coveredPxY * (1.0 + overscanFraction);
    out.pixelsPerDegree =
        out.hFovDeg > 0 ? out.coveredPxX / out.hFovDeg : 0.0;
    out.angularPitchArcmin =
        out.pixelsPerDegree > 0 ? 60.0 / out.pixelsPerDegree : 0.0;
    if (out.pixelsPerDegree > 0 && out.pixelsPerDegree < 30.0)
        addIssue(out.issues, Severity::Warning, "xr.low_ppd",
                 "under 30 px/degree at the wall; LED pitch will read "
                 "as texture in camera");
    return out;
}

MotionToPhoton evaluateMotionToPhoton(const std::vector<LatencyStage>& stages,
                                      double panDegPerSec,
                                      double pixelsPerDegree,
                                      double budgetMs) {
    MotionToPhoton out;
    if (stages.empty())
        addIssue(out.issues, Severity::Error, "xr.latency_empty",
                 "no latency stages supplied");
    for (const auto& s : stages) {
        if (!nonNegativeFinite(s.ms)) {
            addIssue(out.issues, Severity::Error, "xr.latency_stage",
                     "stage latency must be non-negative and finite", s.name);
            continue;
        }
        out.totalMs += s.ms;
        if (s.ms > out.dominantMs) {
            out.dominantMs = s.ms;
            out.dominantStage = s.name;
        }
    }
    if (!nonNegativeFinite(panDegPerSec) ||
        !nonNegativeFinite(pixelsPerDegree) || !positiveFinite(budgetMs)) {
        addIssue(out.issues, Severity::Error, "xr.latency_spec",
                 "pan speed / ppd must be non-negative, budget positive");
        return out;
    }
    out.angularLagDeg = panDegPerSec * out.totalMs / 1000.0;
    out.swimPixels = out.angularLagDeg * pixelsPerDegree;
    out.withinBudget = out.totalMs <= budgetMs;
    if (!out.withinBudget)
        addIssue(out.issues, Severity::Warning, "xr.latency_budget",
                 "motion-to-photon latency exceeds budget; background will "
                 "swim against the camera move");
    if (out.swimPixels > 8.0)
        addIssue(out.issues, Severity::Warning, "xr.swim",
                 "predicted swim above 8 LED pixels at this pan speed");
    return out;
}

Vec3 cornerPoint(const CornerSpec& spec, bool leftSide, double t, double z) {
    const double a = degToRad(spec.interiorAngleDeg) / 2.0;
    const double sign = leftSide ? -1.0 : 1.0;
    return Vec3{sign * t * std::sin(a), -t * std::cos(a), z};
}

Vec2 projectToVirtualCanvas(Vec3 point, Vec3 viewer) {
    // Ray viewer -> point, intersect plane y = 0.
    const double dy = point.y - viewer.y;
    if (!std::isfinite(dy) || dy == 0.0) return Vec2{0, 0};
    const double s = -viewer.y / dy;  // viewer.y + s*dy = 0
    if (s < 0.0) return Vec2{0, 0};   // canvas behind the viewer
    return Vec2{viewer.x + s * (point.x - viewer.x),
                viewer.z + s * (point.z - viewer.z)};
}

AnamorphicReport evaluateAnamorphic(const CornerSpec& spec) {
    AnamorphicReport out;
    if (!cornerValid(spec, out.issues)) return out;
    out.valid = true;
    const double a = degToRad(spec.interiorAngleDeg) / 2.0;
    out.foreshortening = std::sin(a);
    out.apparentWidthM =
        (spec.leftWidthM + spec.rightWidthM) * out.foreshortening;
    const Vec3 sweet{0.0, spec.sweetDistanceM, spec.heightM / 2.0};
    const Vec2 leftEdge = projectToVirtualCanvas(
        cornerPoint(spec, true, spec.leftWidthM, spec.heightM / 2.0), sweet);
    const Vec2 rightEdge = projectToVirtualCanvas(
        cornerPoint(spec, false, spec.rightWidthM, spec.heightM / 2.0), sweet);
    const Vec2 seam = projectToVirtualCanvas(
        cornerPoint(spec, true, 0.0, spec.heightM / 2.0), sweet);
    const Vec2 top = projectToVirtualCanvas(
        cornerPoint(spec, true, 0.0, spec.heightM), sweet);
    const Vec2 bottom = projectToVirtualCanvas(
        cornerPoint(spec, true, 0.0, 0.0), sweet);
    out.virtualCanvasWidthM = rightEdge.x - leftEdge.x;
    out.virtualCanvasHeightM = top.y - bottom.y;
    const double leftSpan = seam.x - leftEdge.x;
    const double rightSpan = rightEdge.x - seam.x;
    out.leftStretch = leftSpan > 0 ? spec.leftWidthM / leftSpan : 0.0;
    out.rightStretch = rightSpan > 0 ? spec.rightWidthM / rightSpan : 0.0;
    const double pitchM = spec.pitchMm / 1000.0;
    out.canvasPxX = out.virtualCanvasWidthM / pitchM;
    out.canvasPxY = out.virtualCanvasHeightM / pitchM;
    if (out.leftStretch > 2.5 || out.rightStretch > 2.5)
        addIssue(out.issues, Severity::Warning, "xr.stretch_high",
                 "content stretch above 2.5x on a plane; author at higher "
                 "resolution or widen the corner");
    return out;
}

SweetSpotError sweetSpotError(const CornerSpec& spec, double dxM, double dyM) {
    SweetSpotError out;
    IssueList issues;
    if (!cornerValid(spec, issues) || !std::isfinite(dxM) ||
        !std::isfinite(dyM))
        return out;
    const Vec3 sweet{0.0, spec.sweetDistanceM, spec.heightM / 2.0};
    const Vec3 viewer{dxM, spec.sweetDistanceM + dyM, spec.heightM / 2.0};
    if (viewer.y <= 0.0) return out;
    const double pitchM = spec.pitchMm / 1000.0;
    auto errAt = [&](bool left, double t, double z) {
        const Vec3 p = cornerPoint(spec, left, t, z);
        const Vec2 a = projectToVirtualCanvas(p, sweet);
        const Vec2 b = projectToVirtualCanvas(p, viewer);
        return std::hypot(b.x - a.x, b.y - a.y);
    };
    double worst = 0.0;
    for (bool left : {true, false}) {
        const double w = left ? spec.leftWidthM : spec.rightWidthM;
        for (int i = 0; i <= 20; ++i) {
            const double t = w * i / 20.0;
            for (double z : {0.0, spec.heightM / 2.0, spec.heightM})
                worst = std::max(worst, errAt(left, t, z));
        }
    }
    out.maxMisalignM = worst;
    out.maxMisalignPx = pitchM > 0 ? worst / pitchM : 0.0;
    out.seamMisalignPx = errAt(true, 0.0, spec.heightM / 2.0) / pitchM;
    return out;
}

std::optional<double> maxLateralOffsetM(const CornerSpec& spec,
                                        double tolerancePx) {
    IssueList issues;
    if (!cornerValid(spec, issues) || !positiveFinite(tolerancePx))
        return std::nullopt;
    if (sweetSpotError(spec, 0.0, 0.0).maxMisalignPx > tolerancePx)
        return std::nullopt;
    double lo = 0.0, hi = spec.sweetDistanceM;  // error grows with |dx|
    if (sweetSpotError(spec, hi, 0.0).maxMisalignPx <= tolerancePx)
        return hi;
    for (int i = 0; i < 60; ++i) {
        const double mid = (lo + hi) / 2.0;
        if (sweetSpotError(spec, mid, 0.0).maxMisalignPx <= tolerancePx)
            lo = mid;
        else
            hi = mid;
    }
    return lo;
}

double rectangleSolidAngleSr(double widthM, double heightM, double distanceM) {
    if (!positiveFinite(widthM) || !positiveFinite(heightM) ||
        !positiveFinite(distanceM))
        return 0.0;
    const double w = widthM, h = heightM, d = distanceM;
    return 4.0 * std::atan2(w * h, 2.0 * d * std::sqrt(4.0 * d * d + w * w +
                                                       h * h));
}

VolumeReport evaluateVolume(const WallSpec& wall, double ceilingDepthM,
                            double floorDepthM, double cameraDistanceM) {
    VolumeReport out;
    if (!positiveFinite(wall.widthM) || !positiveFinite(wall.heightM) ||
        !positiveFinite(cameraDistanceM) ||
        !nonNegativeFinite(ceilingDepthM) ||
        !nonNegativeFinite(floorDepthM)) {
        addIssue(out.issues, Severity::Error, "xr.volume_spec",
                 "wall/distance must be positive, depths non-negative");
        return out;
    }
    out.wallSr = rectangleSolidAngleSr(wall.widthM, wall.heightM,
                                       cameraDistanceM);
    if (ceilingDepthM > 0)
        out.ceilingSr = rectangleSolidAngleSr(wall.widthM, ceilingDepthM,
                                              cameraDistanceM);
    if (floorDepthM > 0)
        out.floorSr = rectangleSolidAngleSr(wall.widthM, floorDepthM,
                                            cameraDistanceM);
    out.totalSr = out.wallSr + out.ceilingSr + out.floorSr;
    out.hemisphereFraction = clamp01(out.totalSr / (2.0 * kPi));
    return out;
}

double triangleAreaXy(XyPoint a, XyPoint b, XyPoint c) {
    return std::abs((b.x - a.x) * (c.y - a.y) -
                    (c.x - a.x) * (b.y - a.y)) / 2.0;
}

namespace {
double signedArea(const std::vector<XyPoint>& p) {
    double s = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const XyPoint& a = p[i];
        const XyPoint& b = p[(i + 1) % p.size()];
        s += a.x * b.y - b.x * a.y;
    }
    return s / 2.0;
}
}  // namespace

double gamutCoverage(XyPoint wallR, XyPoint wallG, XyPoint wallB,
                     XyPoint refR, XyPoint refG, XyPoint refB) {
    const double refArea = triangleAreaXy(refR, refG, refB);
    if (refArea <= 0.0 || triangleAreaXy(wallR, wallG, wallB) <= 0.0)
        return 0.0;
    std::vector<XyPoint> subject{wallR, wallG, wallB};
    std::vector<XyPoint> clip{refR, refG, refB};
    if (signedArea(subject) < 0) std::reverse(subject.begin(), subject.end());
    if (signedArea(clip) < 0) std::reverse(clip.begin(), clip.end());
    // Sutherland-Hodgman: keep the left side of each CCW clip edge.
    for (std::size_t e = 0; e < clip.size() && !subject.empty(); ++e) {
        const XyPoint a = clip[e];
        const XyPoint b = clip[(e + 1) % clip.size()];
        auto cross = [&](XyPoint p) {
            return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
        };
        std::vector<XyPoint> next;
        for (std::size_t i = 0; i < subject.size(); ++i) {
            const XyPoint cur = subject[i];
            const XyPoint prv = subject[(i + subject.size() - 1) %
                                        subject.size()];
            const double cCur = cross(cur), cPrv = cross(prv);
            const bool inCur = cCur >= 0, inPrv = cPrv >= 0;
            if (inCur != inPrv) {
                const double t = cPrv / (cPrv - cCur);
                next.push_back(XyPoint{prv.x + t * (cur.x - prv.x),
                                       prv.y + t * (cur.y - prv.y)});
            }
            if (inCur) next.push_back(cur);
        }
        subject = next;
    }
    if (subject.size() < 3) return 0.0;
    return clamp01(std::abs(signedArea(subject)) / refArea);
}

double whitePointDeltaUv(XyPoint a, XyPoint b) {
    auto toUv = [](XyPoint p, double& u, double& v) {
        const double denom = -2.0 * p.x + 12.0 * p.y + 3.0;
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || denom == 0.0)
            return false;
        u = 4.0 * p.x / denom;
        v = 9.0 * p.y / denom;
        return true;
    };
    double ua, va, ub, vb;
    if (!toUv(a, ua, va) || !toUv(b, ub, vb)) return -1.0;
    return std::hypot(ua - ub, va - vb);
}

std::string innerFrustumJson(const InnerFrustum& r) {
    return std::string("{\"valid\":") + (r.valid ? "true" : "false") +
           ",\"h_fov_deg\":" + num(r.hFovDeg) +
           ",\"footprint_m\":[" + num(r.footprintWidthM) + "," +
           num(r.footprintHeightM) + "]" +
           ",\"covered_px\":[" + num(r.coveredPxX) + "," +
           num(r.coveredPxY) + "]" +
           ",\"render_px\":[" + num(r.renderWidthPx) + "," +
           num(r.renderHeightPx) + "]" +
           ",\"ppd\":" + num(r.pixelsPerDegree) +
           ",\"fits_wall\":" + (r.fitsWall ? "true" : "false") + "}";
}

std::string anamorphicCsv(const CornerSpec& spec, const AnamorphicReport& r) {
    return "left_m,right_m,height_m,angle_deg,sweet_m,foreshortening,"
           "apparent_m,canvas_m,left_stretch,right_stretch\n" +
           num(spec.leftWidthM) + "," + num(spec.rightWidthM) + "," +
           num(spec.heightM) + "," + num(spec.interiorAngleDeg) + "," +
           num(spec.sweetDistanceM) + "," + num(r.foreshortening) + "," +
           num(r.apparentWidthM) + "," + num(r.virtualCanvasWidthM) + "," +
           num(r.leftStretch) + "," + num(r.rightStretch) + "\n";
}

std::string xrReport(const InnerFrustum& frustum, const MotionToPhoton& mtp,
                     const AnamorphicReport& anamorphic) {
    return "XR / anamorphic plan (demo, planning only)\n"
           "inner frustum " + num(frustum.footprintWidthM) + "x" +
           num(frustum.footprintHeightM) + " m, " + num(frustum.coveredPxX) +
           "x" + num(frustum.coveredPxY) + " LED px, " +
           num(frustum.pixelsPerDegree) + " px/deg, fits wall: " +
           (frustum.fitsWall ? "yes" : "no") +
           "\nmotion-to-photon " + num(mtp.totalMs) + " ms (dominant " +
           mtp.dominantStage + "), swim " + num(mtp.swimPixels) +
           " px\nanamorphic canvas " + num(anamorphic.virtualCanvasWidthM) +
           " m wide, stretch L" + num(anamorphic.leftStretch) + " R" +
           num(anamorphic.rightStretch) + "\n";
}

std::string explainXrAI(const InnerFrustum& frustum,
                        const MotionToPhoton& mtp,
                        const AnamorphicReport& anamorphic) {
    std::string out = "AI explain (read-only): inner frustum covers " +
        num(frustum.wallFraction * 100.0) + "% of the wall at " +
        num(frustum.pixelsPerDegree) + " px/degree. ";
    out += frustum.fitsWall
        ? "It fits inside the wall. "
        : "It spills past the wall, so outer-frustum rendering or a wider "
          "wall is needed. ";
    out += "Latency is dominated by " +
           (mtp.dominantStage.empty() ? std::string("no stage")
                                      : mtp.dominantStage) +
           " (" + num(mtp.dominantMs) + " of " + num(mtp.totalMs) +
           " ms). Anamorphic stretch peaks at " +
           num(std::max(anamorphic.leftStretch, anamorphic.rightStretch)) +
           "x; author content for the virtual canvas, not the physical "
           "plane lengths.";
    return out;
}

}  // namespace lumen::led9
