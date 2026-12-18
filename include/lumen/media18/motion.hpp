#pragma once
// LUMEN media18 — camera/object motion maths MOCK: cubic Bezier and
// clamped cubic B-spline paths (arc length, curvature, arc-length
// resampling), quaternion orientation (axis-angle, slerp, matrix),
// timed orientation tracks and easing curves. Values for planning
// only: no PTZ, camera, gimbal, display or DMX output is driven and
// plans are suggest-only.
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media18 {

inline constexpr bool kMotionMockOnly = true;
std::string motionMockDisclaimer();

struct Vec3 {
    double x = 0, y = 0, z = 0;
    bool operator==(const Vec3&) const = default;
    [[nodiscard]] Vec3 operator+(const Vec3& o) const {
        return {x + o.x, y + o.y, z + o.z};
    }
    [[nodiscard]] Vec3 operator-(const Vec3& o) const {
        return {x - o.x, y - o.y, z - o.z};
    }
    [[nodiscard]] Vec3 scaled(double s) const { return {x * s, y * s, z * s}; }
    [[nodiscard]] double dot(const Vec3& o) const {
        return x * o.x + y * o.y + z * o.z;
    }
    [[nodiscard]] Vec3 cross(const Vec3& o) const {
        return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x};
    }
    [[nodiscard]] double norm() const;
    [[nodiscard]] std::optional<Vec3> normalized() const;
    [[nodiscard]] double distanceTo(const Vec3& o) const {
        return (*this - o).norm();
    }
};

struct CubicBezier {
    Vec3 p0, p1, p2, p3;
    [[nodiscard]] Vec3 eval(double t) const;        // t clamped [0,1]
    [[nodiscard]] Vec3 derivative(double t) const;
    [[nodiscard]] Vec3 secondDerivative(double t) const;
    [[nodiscard]] double curvature(double t) const;  // |v x a| / |v|^3
    [[nodiscard]] double arcLength(int samples = 200) const;
    // de Casteljau split at t into (left, right) sharing the split point.
    [[nodiscard]] std::pair<CubicBezier, CubicBezier> split(double t) const;
    // t at a given fraction of total arc length (bisection on samples).
    [[nodiscard]] double tAtArcFraction(double fraction,
                                        int samples = 200) const;
};

// Clamped uniform cubic B-spline through control points (>= 4). The
// curve passes through the first/last control points, not interior ones.
class BSplineCurve {
public:
    explicit BSplineCurve(std::vector<Vec3> controlPoints);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const std::vector<Vec3>& controlPoints() const { return cp_; }
    [[nodiscard]] const std::vector<double>& knots() const { return knots_; }
    [[nodiscard]] Vec3 eval(double t) const;        // t clamped [0,1]
    [[nodiscard]] Vec3 derivative(double t) const;  // central difference
    [[nodiscard]] double curvature(double t) const;
    [[nodiscard]] double arcLength(int samples = 400) const;
    [[nodiscard]] double maxCurvature(int samples = 200) const;
    // n points evenly spaced by arc length, endpoints included.
    [[nodiscard]] std::vector<Vec3> resampleArcLength(std::size_t n) const;

private:
    double basis(int i, int degree, double t) const;
    std::vector<Vec3> cp_;
    std::vector<double> knots_;
    bool valid_ = false;
};

struct Quaternion {
    double w = 1, x = 0, y = 0, z = 0;
    bool operator==(const Quaternion&) const = default;
    [[nodiscard]] double norm() const;
    [[nodiscard]] Quaternion normalized() const;  // zero -> identity
    [[nodiscard]] Quaternion conjugate() const { return {w, -x, -y, -z}; }
    [[nodiscard]] Quaternion inverse() const;
    [[nodiscard]] Quaternion operator*(const Quaternion& o) const;
    [[nodiscard]] double dot(const Quaternion& o) const {
        return w * o.w + x * o.x + y * o.y + z * o.z;
    }
    [[nodiscard]] Vec3 rotate(const Vec3& v) const;
    [[nodiscard]] std::array<double, 9> toMatrix() const;  // row-major
    static Quaternion fromAxisAngle(const Vec3& axis, double angleRad);
    // (axis, angle in [0,pi]); identity -> ((1,0,0), 0).
    [[nodiscard]] std::pair<Vec3, double> toAxisAngle() const;
    // ZYX intrinsic Euler angles (yaw, pitch, roll), radians.
    static Quaternion fromEulerZYX(double yaw, double pitch, double roll);
};
// Shortest-path spherical interpolation; t clamped [0,1].
Quaternion slerp(const Quaternion& a, const Quaternion& b, double t);
// Smallest rotation angle between orientations, radians in [0,pi].
double angleBetween(const Quaternion& a, const Quaternion& b);

// Timed orientation keyframes, slerp between neighbours, clamped ends.
class OrientationTrack {
public:
    // Times must be strictly increasing and match quats in size (>=1).
    OrientationTrack(std::vector<double> times,
                     std::vector<Quaternion> quats);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] std::optional<Quaternion> sample(double t) const;
    // Angular speed (rad/s) around t by central difference.
    [[nodiscard]] std::optional<double> angularSpeed(double t) const;
    [[nodiscard]] double duration() const;

private:
    std::vector<double> times_;
    std::vector<Quaternion> quats_;
    bool valid_ = false;
};

enum class Easing { Linear, SmoothStep, SmootherStep, EaseInCubic,
                    EaseOutCubic, EaseInOutCubic, EaseInOutSine };
double applyEasing(Easing e, double t);  // t clamped; f(0)=0, f(1)=1
std::string toString(Easing e);
std::optional<Easing> easingFromString(const std::string& name);

struct MotionPlan {
    double pathLength = 0, meanSpeed = 0, peakCurvature = 0;
    std::size_t frameCount = 0;
    bool suggestOnly = true, valid = false;
    std::string note;
};
// Suggest-only move plan over a B-spline path: length, mean speed for a
// duration, frame count at fps, peak curvature. Never drives a rig.
MotionPlan suggestMotionPlan(const BSplineCurve& path, double durationSec,
                             double fps);

}  // namespace lumen::media18
