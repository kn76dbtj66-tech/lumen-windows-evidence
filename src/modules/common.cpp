#include "lumen/modules/common.hpp"
#include <cctype>

namespace lumen::modules {

Vec3 rotateEulerXyz(const Vec3& v, const Vec3& r) {
    Vec3 p = v;
    double a = deg2rad(r.x), c = std::cos(a), s = std::sin(a);
    p = {p.x, p.y * c - p.z * s, p.y * s + p.z * c};
    a = deg2rad(r.y); c = std::cos(a); s = std::sin(a);
    p = {p.x * c + p.z * s, p.y, -p.x * s + p.z * c};
    a = deg2rad(r.z); c = std::cos(a); s = std::sin(a);
    p = {p.x * c - p.y * s, p.x * s + p.y * c, p.z};
    return p;
}

Transform composeTransform(const Transform& parent, const Transform& child) {
    Transform out;
    Vec3 scaled{child.position.x * parent.scale.x, child.position.y * parent.scale.y,
                child.position.z * parent.scale.z};
    out.position = parent.position + rotateEulerXyz(scaled, parent.rotationDeg);
    out.rotationDeg = parent.rotationDeg + child.rotationDeg;
    out.scale = {parent.scale.x * child.scale.x, parent.scale.y * child.scale.y,
                 parent.scale.z * child.scale.z};
    return out;
}

Vec3 transformPoint(const Transform& t, const Vec3& local) {
    Vec3 scaled{local.x * t.scale.x, local.y * t.scale.y, local.z * t.scale.z};
    return t.position + rotateEulerXyz(scaled, t.rotationDeg);
}

void Aabb::expand(const Vec3& p) {
    if (!valid) { min = max = p; valid = true; return; }
    min = {std::min(min.x, p.x), std::min(min.y, p.y), std::min(min.z, p.z)};
    max = {std::max(max.x, p.x), std::max(max.y, p.y), std::max(max.z, p.z)};
}
void Aabb::expand(const Aabb& o) { if (o.valid) { expand(o.min); expand(o.max); } }

std::string toLower(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}
bool containsCi(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    return toLower(haystack).find(toLower(needle)) != std::string::npos;
}

} // namespace lumen::modules
