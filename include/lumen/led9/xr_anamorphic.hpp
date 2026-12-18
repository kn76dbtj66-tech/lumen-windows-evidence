#pragma once
// XR-volume + anamorphic forced-perspective geometry (demo planning only).
// Exact pinhole/projective geometry for a corner wall viewed from a sweet
// spot, inner-frustum footprint maths for LED-volume camera work, motion-
// to-photon swim, volume solid angle and xy-gamut coverage. Nothing is
// tracked, rendered or transmitted; figures are caller-supplied.
#include "lumen/led9/common.hpp"

namespace lumen::led9 {

struct Vec2 { double x = 0, y = 0; };
struct Vec3 { double x = 0, y = 0, z = 0; };  // y toward viewer, z up

double fovDeg(double sensorMm, double focalMm);  // 0 on invalid input

struct CameraSpec {
    double sensorWidthMm = 36.0;
    double sensorHeightMm = 24.0;
    double focalMm = 35.0;
    double distanceToWallM = 6.0;
    double yawDeg = 0.0;    // + shifts frustum centre to +x on the wall
    double pitchDeg = 0.0;  // + shifts frustum centre up (+z)
};
struct WallSpec {
    double widthM = 8.0;
    double heightM = 4.0;
    double pitchMm = 2.6;
};

struct InnerFrustum {
    bool valid = false;
    double hFovDeg = 0, vFovDeg = 0;
    double footprintWidthM = 0, footprintHeightM = 0;  // at the wall plane
    double centreXM = 0, centreZM = 0;                 // vs wall centre
    double coveredPxX = 0, coveredPxY = 0;             // LED px in footprint
    double wallFraction = 0.0;        // footprint area / wall area (clamped)
    bool fitsWall = false;            // footprint fully inside the wall
    double overscanFraction = 0.0;
    double renderWidthPx = 0, renderHeightPx = 0;  // covered * (1+overscan)
    double pixelsPerDegree = 0.0;     // coveredPxX / hFov
    double angularPitchArcmin = 0.0;  // 60 / ppd
    IssueList issues;
};
InnerFrustum evaluateInnerFrustum(const CameraSpec& cam, const WallSpec& wall,
                                  double overscanFraction = 0.1);

struct LatencyStage { std::string name; double ms = 0.0; };
struct MotionToPhoton {
    double totalMs = 0.0;
    std::string dominantStage;
    double dominantMs = 0.0;
    double angularLagDeg = 0.0;   // pan speed * total latency
    double swimPixels = 0.0;      // angular lag * pixels-per-degree
    bool withinBudget = false;
    IssueList issues;
};
MotionToPhoton evaluateMotionToPhoton(const std::vector<LatencyStage>& stages,
                                      double panDegPerSec,
                                      double pixelsPerDegree,
                                      double budgetMs);

// ---- anamorphic corner -------------------------------------------------
// Two planes meet at a corner protruding toward the viewer. Corner at the
// origin, viewer on +y. Interior angle 180 = flat wall, 90 = right-angle
// billboard corner. A plane point at distance t from the corner sits at
// (-/+ t*sin(a), -t*cos(a), z) with a = interior/2.
struct CornerSpec {
    double leftWidthM = 6.0;
    double rightWidthM = 6.0;
    double heightM = 4.0;
    double interiorAngleDeg = 90.0;
    double sweetDistanceM = 20.0;   // viewer distance from the corner (y)
    double pitchMm = 6.0;
};
Vec3 cornerPoint(const CornerSpec& spec, bool leftSide, double t, double z);
// Project a physical point onto the virtual flat canvas (plane y=0) as seen
// from `viewer`: where forced-perspective content must appear. Returns
// {virtualX, virtualZ}; {0,0} if the ray never reaches the canvas.
Vec2 projectToVirtualCanvas(Vec3 point, Vec3 viewer);

struct AnamorphicReport {
    bool valid = false;
    double foreshortening = 0.0;    // sin(interior/2): 1 flat, .707 @90deg
    double apparentWidthM = 0.0;    // (L+R) * foreshortening
    double virtualCanvasWidthM = 0.0;  // exact projective span at sweet spot
    double virtualCanvasHeightM = 0.0;
    double leftStretch = 0.0;       // plane length / virtual span (>1)
    double rightStretch = 0.0;
    double canvasPxX = 0, canvasPxY = 0;  // virtual canvas in LED pixels
    IssueList issues;
};
AnamorphicReport evaluateAnamorphic(const CornerSpec& spec);

struct SweetSpotError {
    double maxMisalignM = 0.0;    // worst sampled point, virtual-canvas m
    double maxMisalignPx = 0.0;   // same, in LED pixels (pitch)
    double seamMisalignPx = 0.0;  // at the corner seam itself
};
// Viewer displaced by (dx, dy) from the sweet spot: how far does the
// forced-perspective image shear? Sampled deterministically along both
// planes (21 points/side, mid height + top/bottom for the max).
SweetSpotError sweetSpotError(const CornerSpec& spec, double dxM, double dyM);
// Largest lateral offset (m) keeping max misalignment <= tolerancePx,
// by bisection. nullopt if even 0 offset violates / invalid spec.
std::optional<double> maxLateralOffsetM(const CornerSpec& spec,
                                        double tolerancePx);

// ---- volume + gamut ----------------------------------------------------
// Solid angle (steradians) of a centred rectangle w x h at distance d.
double rectangleSolidAngleSr(double widthM, double heightM, double distanceM);

struct VolumeReport {
    double wallSr = 0, ceilingSr = 0, floorSr = 0, totalSr = 0;
    double hemisphereFraction = 0.0;  // total / 2pi, clamped
    IssueList issues;
};
// Ceiling/floor depths are how far those planes extend from the wall
// toward/behind the camera position; 0 = absent. Simplified: each plane
// treated as a centred rectangle at the camera distance.
VolumeReport evaluateVolume(const WallSpec& wall, double ceilingDepthM,
                            double floorDepthM, double cameraDistanceM);

struct XyPoint { double x = 0, y = 0; };
double triangleAreaXy(XyPoint a, XyPoint b, XyPoint c);
// Exact area of (wall triangle n reference triangle) / reference area via
// Sutherland-Hodgman clipping. 0 on degenerate reference.
double gamutCoverage(XyPoint wallR, XyPoint wallG, XyPoint wallB,
                     XyPoint refR, XyPoint refG, XyPoint refB);
// CIE 1976 u'v' distance between two xy white points. -1 on invalid input.
double whitePointDeltaUv(XyPoint a, XyPoint b);

std::string innerFrustumJson(const InnerFrustum& r);
std::string anamorphicCsv(const CornerSpec& spec, const AnamorphicReport& r);
std::string xrReport(const InnerFrustum& frustum, const MotionToPhoton& mtp,
                     const AnamorphicReport& anamorphic);
std::string explainXrAI(const InnerFrustum& frustum,
                        const MotionToPhoton& mtp,
                        const AnamorphicReport& anamorphic);

}  // namespace lumen::led9
