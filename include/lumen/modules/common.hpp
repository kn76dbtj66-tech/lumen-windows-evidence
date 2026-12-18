#pragma once
// LUMEN modules — shared math types. Demo mode only: no physical output.
#include <algorithm>
#include <cmath>
#include <string>

namespace lumen::modules {

inline double clampd(double v, double lo, double hi) { return std::clamp(v, lo, hi); }
inline double clamp01(double v) { return clampd(v, 0.0, 1.0); }
inline double lerp(double a, double b, double t) { return a + (b - a) * t; }
inline constexpr double kPi = 3.14159265358979323846;
inline double deg2rad(double d) { return d * kPi / 180.0; }
inline double rad2deg(double r) { return r * 180.0 / kPi; }

struct Vec3 {
    double x = 0, y = 0, z = 0; // metres, right-handed: x right, y up, z toward audience
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    bool operator==(const Vec3& o) const { return x == o.x && y == o.y && z == o.z; }
    [[nodiscard]] double length() const { return std::sqrt(x * x + y * y + z * z); }
    [[nodiscard]] double dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    [[nodiscard]] Vec3 normalized() const {
        double l = length();
        return l > 1e-12 ? Vec3{x / l, y / l, z / l} : Vec3{};
    }
};

struct ColorRgb { // linear-ish 0..1 channels (visualization only)
    double r = 0, g = 0, b = 0;
    ColorRgb clamped() const { return {clamp01(r), clamp01(g), clamp01(b)}; }
    ColorRgb operator*(double s) const { return {r * s, g * s, b * s}; }
    ColorRgb operator+(const ColorRgb& o) const { return {r + o.r, g + o.g, b + o.b}; }
    bool operator==(const ColorRgb& o) const { return r == o.r && g == o.g && b == o.b; }
};

struct Transform {
    Vec3 position{};
    Vec3 rotationDeg{}; // Euler XYZ order, degrees
    Vec3 scale{1, 1, 1};
    bool operator==(const Transform& o) const {
        return position == o.position && rotationDeg == o.rotationDeg && scale == o.scale;
    }
};

// Rotate v by Euler XYZ (apply X, then Y, then Z — documented convention).
Vec3 rotateEulerXyz(const Vec3& v, const Vec3& rotationDeg);
// Parent ∘ child: child position scaled+rotated by parent, rotations added
// (exact for single-axis / small hierarchies; documented approximation, no
// quaternion gimbal handling — sufficient for stage plot authoring).
Transform composeTransform(const Transform& parent, const Transform& child);
Vec3 transformPoint(const Transform& t, const Vec3& local);

struct Aabb {
    Vec3 min{}, max{};
    bool valid = false;
    void expand(const Vec3& p);
    void expand(const Aabb& o);
    [[nodiscard]] Vec3 size() const { return valid ? max - min : Vec3{}; }
    [[nodiscard]] Vec3 center() const { return valid ? (min + max) * 0.5 : Vec3{}; }
};

std::string toLower(std::string s);
bool containsCi(const std::string& haystack, const std::string& needle);

} // namespace lumen::modules
