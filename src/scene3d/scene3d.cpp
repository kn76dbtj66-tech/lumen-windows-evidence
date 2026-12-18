// LUMEN M8.01 — scene graph & camera rig implementation. See header.
#include "lumen/scene3d/scene3d.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace lumen::scene3d {
namespace {
constexpr double kPi = 3.14159265358979323846;
double rad(double deg) { return deg * kPi / 180.0; }
bool finite(double v) { return std::isfinite(v); }
double clampd(double v, double lo, double hi) {
    return std::max(lo, std::min(hi, v));
}
double wrapDeg(double d) {
    while (d > 180) d -= 360;
    while (d <= -180) d += 360;
    return d;
}
std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}
std::string vecJson(const Vec3& v) {
    return "[" + num(v.x) + "," + num(v.y) + "," + num(v.z) + "]";
}
// Minimal strict JSON field extraction for our own save format: finds
// "key":number at/after pos. Returns false when absent or non-finite.
bool fieldNum(const std::string& s, const char* key, size_t from,
              double& out, size_t* endPos = nullptr) {
    std::string pat = std::string("\"") + key + "\":";
    size_t p = s.find(pat, from);
    if (p == std::string::npos) return false;
    const char* begin = s.c_str() + p + pat.size();
    char* end = nullptr;
    out = std::strtod(begin, &end);
    if (end == begin || !finite(out)) return false;
    if (endPos) *endPos = size_t(end - s.c_str());
    return true;
}
}  // namespace

double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double length(const Vec3& a) { return std::sqrt(dot(a, a)); }
Vec3 normalized(const Vec3& a) {
    double l = length(a);
    return l > 1e-12 ? a * (1.0 / l) : Vec3{0, 0, -1};
}

const char* kindName(NodeKind k) {
    switch (k) {
        case NodeKind::Floor: return "floor";
        case NodeKind::LedWall: return "ledwall";
        case NodeKind::Truss: return "truss";
        case NodeKind::Fixture: return "fixture";
        case NodeKind::Performer: return "performer";
        case NodeKind::Prop: return "prop";
        case NodeKind::Group: return "group";
    }
    return "prop";
}
const char* lodName(Lod l) {
    return l == Lod::High ? "high" : l == Lod::Medium ? "medium" : "low";
}

void Scene3D::buildDemo() {
    nodes_.clear();
    selected_ = -1;
    error_.clear();
    preset_ = "front";
    cam_ = goal_ = CameraState{};
    auto add = [&](int id, const char* name, NodeKind kind, const char* family,
                   int parent, Vec3 pos, Vec3 size, const char* color,
                   bool pickable = true) {
        Node n;
        n.id = id; n.name = name; n.kind = kind; n.family = family;
        n.parent = parent; n.position = pos; n.size = size;
        n.radius = 0.5 * length(size);
        n.color = color; n.pickable = pickable;
        nodes_.push_back(n);
    };
    // Stage architecture (metres; stage front edge at z=2, back wall z=-6).
    add(1, "Stage floor", NodeKind::Floor, "", -1, {0, -0.1, -2},
        {14, 0.2, 8}, "#232733", false);
    add(2, "LED wall", NodeKind::LedWall, "", -1, {0, 2.6, -5.9},
        {12, 5.2, 0.25}, "#312e81");
    add(3, "Front truss", NodeKind::Group, "", -1, {0, 6.0, 0.5},
        {0.1, 0.1, 0.1}, "#94a3b8", false);
    add(4, "Truss chord", NodeKind::Truss, "", 3, {0, 0, 0},
        {13, 0.35, 0.35}, "#64748b", false);
    add(5, "Truss upright L", NodeKind::Truss, "", 3, {-6.4, -3.0, 0},
        {0.35, 6.0, 0.35}, "#64748b", false);
    add(6, "Truss upright R", NodeKind::Truss, "", 3, {6.4, -3.0, 0},
        {0.35, 6.0, 0.35}, "#64748b", false);
    add(7, "Back truss", NodeKind::Truss, "", -1, {0, 6.4, -4.5},
        {13, 0.35, 0.35}, "#64748b", false);
    // Fixtures hung on the front truss (fixmodel-style families).
    const char* fams[8] = {"spot", "wash", "beam", "wash",
                           "wash", "beam", "wash", "spot"};
    const char* cols[8] = {"#6366f1", "#22d3ee", "#e879f9", "#22d3ee",
                           "#38bdf8", "#e879f9", "#22d3ee", "#6366f1"};
    for (int i = 0; i < 8; ++i) {
        char name[32];
        std::snprintf(name, sizeof name, "Fixture %d %s", i + 1, fams[i]);
        add(10 + i, name, NodeKind::Fixture, fams[i], 3,
            {-5.25 + i * 1.5, -0.55, 0}, {0.42, 0.55, 0.42}, cols[i]);
    }
    // Back-truss bars + floor props/performers.
    for (int i = 0; i < 4; ++i) {
        char name[32];
        std::snprintf(name, sizeof name, "Bar %d", i + 1);
        add(20 + i, name, NodeKind::Fixture, "bar", -1,
            {-4.5 + i * 3.0, 6.0, -4.5}, {1.1, 0.22, 0.22}, "#818cf8");
    }
    add(30, "Performer A", NodeKind::Performer, "", -1, {-1.6, 0.9, -1.2},
        {0.45, 1.8, 0.35}, "#f59e0b");
    add(31, "Performer B", NodeKind::Performer, "", -1, {1.4, 0.9, -2.4},
        {0.45, 1.8, 0.35}, "#f472b6");
    add(32, "Drum riser", NodeKind::Prop, "", -1, {0, 0.3, -4.2},
        {3.2, 0.6, 2.0}, "#334155");
    add(33, "Amp stack L", NodeKind::Prop, "", -1, {-5.6, 0.9, -3.6},
        {1.2, 1.8, 0.8}, "#1e293b");
    add(34, "Amp stack R", NodeKind::Prop, "", -1, {5.6, 0.9, -3.6},
        {1.2, 1.8, 0.8}, "#1e293b");
    add(35, "FOH desk", NodeKind::Prop, "", -1, {0, 0.55, 14},
        {2.4, 1.1, 1.0}, "#0ea5e9");
}

const Node* Scene3D::find(int id) const {
    for (const auto& n : nodes_)
        if (n.id == id) return &n;
    return nullptr;
}
Node* Scene3D::findMut(int id) {
    for (auto& n : nodes_)
        if (n.id == id) return &n;
    return nullptr;
}
Vec3 Scene3D::worldPosition(const Node& n) const {
    Vec3 p = n.position;
    int parent = n.parent;
    for (int guard = 0; parent >= 0 && guard < 32; ++guard) {
        const Node* par = find(parent);
        if (!par) break;
        p = p + par->position;
        parent = par->parent;
    }
    return p;
}

void Scene3D::clampGoal() {
    goal_.yawDeg = wrapDeg(goal_.yawDeg);
    goal_.pitchDeg = clampd(goal_.pitchDeg, -35, 82);
    goal_.dist = clampd(goal_.dist, 2.5, 60);
    goal_.fovDeg = clampd(goal_.fovDeg, 18, 100);
    goal_.target.x = clampd(goal_.target.x, -30, 30);
    goal_.target.y = clampd(goal_.target.y, -2, 20);
    goal_.target.z = clampd(goal_.target.z, -30, 40);
}
void Scene3D::orbit(double dYaw, double dPitch) {
    if (!finite(dYaw) || !finite(dPitch)) { error_ = "orbit: non-finite"; return; }
    goal_.yawDeg += dYaw;
    goal_.pitchDeg += dPitch;
    preset_ = "custom";
    clampGoal();
}
void Scene3D::pan(double rightM, double upM) {
    if (!finite(rightM) || !finite(upM)) { error_ = "pan: non-finite"; return; }
    goal_.target = goal_.target + right() * rightM + up() * upM;
    preset_ = "custom";
    clampGoal();
}
void Scene3D::zoom(double factor) {
    if (!finite(factor) || factor <= 0) { error_ = "zoom: bad factor"; return; }
    goal_.dist /= factor;
    preset_ = "custom";
    clampGoal();
}
void Scene3D::dolly(double deltaM) {
    if (!finite(deltaM)) { error_ = "dolly: non-finite"; return; }
    goal_.dist -= deltaM;
    preset_ = "custom";
    clampGoal();
}
void Scene3D::setFov(double deg) {
    if (!finite(deg)) { error_ = "fov: non-finite"; return; }
    goal_.fovDeg = deg;
    clampGoal();
}
bool Scene3D::setNearFar(double nearM, double farM) {
    if (!finite(nearM) || !finite(farM) || nearM <= 0 || farM <= nearM) {
        error_ = "near/far invalid (need 0 < near < far)";
        return false;
    }
    goal_.nearM = nearM;
    goal_.farM = farM;
    cam_.nearM = nearM;  // clip planes apply immediately, no damping
    cam_.farM = farM;
    return true;
}
void Scene3D::lookAt(Vec3 target) {
    if (!finite(target.x) || !finite(target.y) || !finite(target.z)) {
        error_ = "lookAt: non-finite";
        return;
    }
    goal_.target = target;
    preset_ = "custom";
    clampGoal();
}
bool Scene3D::applyPreset(Preset p) {
    switch (p) {
        case Preset::Front:
            goal_ = CameraState{{0, 2.0, -2.0}, 0, 8, 18, goal_.fovDeg,
                                goal_.nearM, goal_.farM};
            preset_ = "front"; break;
        case Preset::Top:
            goal_ = CameraState{{0, 0.5, -1.5}, 0, 78, 24, goal_.fovDeg,
                                goal_.nearM, goal_.farM};
            preset_ = "top"; break;
        case Preset::Side:
            goal_ = CameraState{{0, 2.2, -2.0}, 90, 10, 19, goal_.fovDeg,
                                goal_.nearM, goal_.farM};
            preset_ = "side"; break;
        case Preset::Foh:
            goal_ = CameraState{{0, 2.6, -2.5}, 0, 13, 31, 40,
                                goal_.nearM, goal_.farM};
            preset_ = "foh"; break;
        default:
            error_ = "unknown preset";
            return false;
    }
    clampGoal();
    return true;
}
bool Scene3D::settled() const {
    return std::abs(wrapDeg(goal_.yawDeg - cam_.yawDeg)) < 1e-4 &&
           std::abs(goal_.pitchDeg - cam_.pitchDeg) < 1e-4 &&
           std::abs(goal_.dist - cam_.dist) < 1e-4 &&
           std::abs(goal_.fovDeg - cam_.fovDeg) < 1e-4 &&
           length(goal_.target - cam_.target) < 1e-4;
}
void Scene3D::step(double dtSec) {
    if (!finite(dtSec) || dtSec <= 0) return;
    const double k = 1.0 - std::exp(-dtSec * 7.0);  // smooth damping
    cam_.yawDeg += wrapDeg(goal_.yawDeg - cam_.yawDeg) * k;
    cam_.pitchDeg += (goal_.pitchDeg - cam_.pitchDeg) * k;
    cam_.dist += (goal_.dist - cam_.dist) * k;
    cam_.fovDeg += (goal_.fovDeg - cam_.fovDeg) * k;
    cam_.target = cam_.target + (goal_.target - cam_.target) * k;
    if (settled()) settle();
}

Vec3 Scene3D::cameraPosition() const {
    double y = rad(cam_.yawDeg), p = rad(cam_.pitchDeg);
    Vec3 off{std::sin(y) * std::cos(p), std::sin(p), std::cos(y) * std::cos(p)};
    return cam_.target + off * cam_.dist;
}
Vec3 Scene3D::forward() const {
    return normalized(cam_.target - cameraPosition());
}
Vec3 Scene3D::right() const {
    Vec3 r = cross(forward(), Vec3{0, 1, 0});
    return length(r) < 1e-9 ? Vec3{1, 0, 0} : normalized(r);
}
Vec3 Scene3D::up() const { return cross(right(), forward()); }
void Scene3D::setAspect(double w, double h) {
    if (finite(w) && finite(h) && w > 0 && h > 0)
        aspect_ = clampd(w / h, 0.25, 4.0);
}

bool Scene3D::project(Vec3 world, double& sx, double& sy, double& depth,
                       double& radiusNdc) const {
    Vec3 rel = world - cameraPosition();
    depth = dot(rel, forward());
    radiusNdc = 0;
    if (depth <= 1e-9) { sx = sy = -10; return false; }
    double tanV = std::tan(rad(cam_.fovDeg) / 2);
    double ndcX = dot(rel, right()) / (depth * tanV * aspect_);
    double ndcY = dot(rel, up()) / (depth * tanV);
    sx = ndcX * 0.5 + 0.5;
    sy = 0.5 - ndcY * 0.5;
    return true;
}
int Scene3D::pick(double ndcX, double ndcY) {
    if (!finite(ndcX) || !finite(ndcY)) { error_ = "pick: non-finite"; return -1; }
    double tanV = std::tan(rad(cam_.fovDeg) / 2);
    Vec3 dir = normalized(forward() + right() * (ndcX * tanV * aspect_) +
                          up() * (ndcY * tanV));
    Vec3 origin = cameraPosition();
    int best = -1;
    double bestT = 1e30;
    for (const auto& n : nodes_) {
        if (!n.visible || !n.pickable) continue;
        Vec3 w = worldPosition(n);
        double t = -1;
        if (n.kind == NodeKind::Fixture || n.kind == NodeKind::Performer) {
            // Bounding-sphere cast for fixtures/performers.
            Vec3 c = w - origin;
            double tca = dot(c, dir);
            if (tca < 0) continue;
            double d2 = dot(c, c) - tca * tca;
            double r = std::max(n.radius, 0.30);  // min pick target
            if (d2 > r * r) continue;
            t = tca - std::sqrt(r * r - d2);
        } else {
            // Axis-aligned box slab test for large flat nodes (LED wall,
            // props): their bounding sphere would swallow the sky.
            double tmin = 0, tmax = 1e30;
            const double o[3] = {origin.x, origin.y, origin.z};
            const double d[3] = {dir.x, dir.y, dir.z};
            const double c[3] = {w.x, w.y, w.z};
            const double h[3] = {n.size.x / 2, n.size.y / 2, n.size.z / 2};
            bool hit = true;
            for (int a = 0; a < 3; ++a) {
                if (std::abs(d[a]) < 1e-12) {
                    if (o[a] < c[a] - h[a] || o[a] > c[a] + h[a]) hit = false;
                } else {
                    double t1 = (c[a] - h[a] - o[a]) / d[a];
                    double t2 = (c[a] + h[a] - o[a]) / d[a];
                    tmin = std::max(tmin, std::min(t1, t2));
                    tmax = std::min(tmax, std::max(t1, t2));
                    if (tmin > tmax) hit = false;
                }
            }
            if (!hit) continue;
            t = tmin;
        }
        if (t >= 0 && t < bestT) { bestT = t; best = n.id; }
    }
    selected_ = best;
    return best;
}
bool Scene3D::select(int id) {
    if (id >= 0 && !find(id)) { error_ = "select: unknown id"; return false; }
    selected_ = id;
    return true;
}
bool Scene3D::setVisible(int id, bool visible) {
    Node* n = findMut(id);
    if (!n) { error_ = "setVisible: unknown id"; return false; }
    n->visible = visible;
    return true;
}
bool Scene3D::isCulled(const Node& n) const {
    if (!n.visible) return true;
    Vec3 rel = worldPosition(n) - cameraPosition();
    double depth = dot(rel, forward());
    double r = n.radius;
    if (depth + r < cam_.nearM || depth - r > cam_.farM) return true;
    double tanV = std::tan(rad(cam_.fovDeg) / 2);
    double xc = std::abs(dot(rel, right()));
    double yc = std::abs(dot(rel, up()));
    double d = std::max(depth, 0.0);
    return xc - r > d * tanV * aspect_ || yc - r > d * tanV;
}
Lod Scene3D::lodOf(const Node& n) const {
    double d = length(worldPosition(n) - cameraPosition());
    return d < 20 ? Lod::High : d < 35 ? Lod::Medium : Lod::Low;
}
int Scene3D::culledCount() const {
    int c = 0;
    for (const auto& n : nodes_)
        if (isCulled(n)) ++c;
    return c;
}
int Scene3D::visibleCount() const {
    return int(nodes_.size()) - culledCount();
}

std::string Scene3D::saveJson() const {
    std::string s = "{\"version\":1,\"preset\":\"" + preset_ +
                    "\",\"selected\":" + std::to_string(selected_) +
                    ",\"camera\":{\"target\":" + vecJson(goal_.target) +
                    ",\"yaw\":" + num(goal_.yawDeg) +
                    ",\"pitch\":" + num(goal_.pitchDeg) +
                    ",\"dist\":" + num(goal_.dist) +
                    ",\"fov\":" + num(goal_.fovDeg) +
                    ",\"near\":" + num(goal_.nearM) +
                    ",\"far\":" + num(goal_.farM) + "},\"nodes\":[";
    bool first = true;
    for (const auto& n : nodes_) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":" + std::to_string(n.id) +
             ",\"pos\":" + vecJson(n.position) +
             ",\"visible\":" + (n.visible ? "1" : "0") + "}";
    }
    return s + "]}";
}

bool Scene3D::loadJson(const std::string& json) {
    // Atomic: validate everything into temporaries first.
    double version = 0;
    if (!fieldNum(json, "version", 0, version) || version != 1) {
        error_ = "load: bad/missing version";
        return false;
    }
    CameraState cam;
    double sel = -1;
    size_t camPos = json.find("\"camera\":");
    if (camPos == std::string::npos ||
        !fieldNum(json, "yaw", camPos, cam.yawDeg) ||
        !fieldNum(json, "pitch", camPos, cam.pitchDeg) ||
        !fieldNum(json, "dist", camPos, cam.dist) ||
        !fieldNum(json, "fov", camPos, cam.fovDeg) ||
        !fieldNum(json, "near", camPos, cam.nearM) ||
        !fieldNum(json, "far", camPos, cam.farM) ||
        !fieldNum(json, "selected", 0, sel)) {
        error_ = "load: camera fields missing/non-finite";
        return false;
    }
    // target array
    {
        size_t tp = json.find("\"target\":[", camPos);
        if (tp == std::string::npos) { error_ = "load: target missing"; return false; }
        const char* p = json.c_str() + tp + 10;
        char* end = nullptr;
        cam.target.x = std::strtod(p, &end); if (end == p) { error_ = "load: target x"; return false; }
        p = end + 1; cam.target.y = std::strtod(p, &end); if (end == p) { error_ = "load: target y"; return false; }
        p = end + 1; cam.target.z = std::strtod(p, &end); if (end == p) { error_ = "load: target z"; return false; }
        if (!finite(cam.target.x) || !finite(cam.target.y) || !finite(cam.target.z)) {
            error_ = "load: target non-finite"; return false;
        }
    }
    if (cam.dist < 2.5 || cam.dist > 60 || cam.fovDeg < 18 || cam.fovDeg > 100 ||
        cam.pitchDeg < -35 || cam.pitchDeg > 82 || cam.nearM <= 0 ||
        cam.farM <= cam.nearM) {
        error_ = "load: camera out of range";
        return false;
    }
    if (sel >= 0 && !find(int(sel))) { error_ = "load: unknown selected id"; return false; }
    // Node overrides: every id must be known, no duplicates.
    struct Override { int id; Vec3 pos; bool visible; };
    std::vector<Override> overrides;
    size_t np = json.find("\"nodes\":[");
    if (np == std::string::npos) { error_ = "load: nodes missing"; return false; }
    size_t cursor = np;
    while (true) {
        double idv = 0;
        size_t idEnd = 0;
        if (!fieldNum(json, "id", cursor, idv, &idEnd)) break;
        int id = int(idv);
        if (!find(id)) { error_ = "load: unknown node id"; return false; }
        for (const auto& o : overrides)
            if (o.id == id) { error_ = "load: duplicate node id"; return false; }
        size_t pp = json.find("\"pos\":[", idEnd);
        double vis = 1;
        if (pp == std::string::npos || !fieldNum(json, "visible", idEnd, vis)) {
            error_ = "load: node fields missing"; return false;
        }
        const char* p = json.c_str() + pp + 7;
        char* end = nullptr;
        Vec3 pos;
        pos.x = std::strtod(p, &end); if (end == p) { error_ = "load: pos x"; return false; }
        p = end + 1; pos.y = std::strtod(p, &end); if (end == p) { error_ = "load: pos y"; return false; }
        p = end + 1; pos.z = std::strtod(p, &end); if (end == p) { error_ = "load: pos z"; return false; }
        if (!finite(pos.x) || !finite(pos.y) || !finite(pos.z) ||
            std::abs(pos.x) > 60 || std::abs(pos.y) > 40 || std::abs(pos.z) > 60) {
            error_ = "load: node pos out of range"; return false;
        }
        overrides.push_back({id, pos, vis != 0});
        cursor = size_t(end - json.c_str());
    }
    if (overrides.empty()) { error_ = "load: no nodes"; return false; }
    // All valid: apply.
    cam_ = goal_ = cam;
    selected_ = int(sel);
    preset_ = "custom";
    for (const auto& o : overrides) {
        Node* n = findMut(o.id);
        n->position = o.pos;
        n->visible = o.visible;
    }
    error_.clear();
    return true;
}

std::string Scene3D::stateJson() const {
    Vec3 pos = cameraPosition();
    int lodH = 0, lodM = 0, lodL = 0;
    for (const auto& n : nodes_) {
        if (isCulled(n)) continue;
        switch (lodOf(n)) {
            case Lod::High: ++lodH; break;
            case Lod::Medium: ++lodM; break;
            case Lod::Low: ++lodL; break;
        }
    }
    std::string s = "{\"preset\":\"" + preset_ +
        "\",\"settled\":" + (settled() ? "1" : "0") +
        ",\"camera\":{\"pos\":" + vecJson(pos) +
        ",\"target\":" + vecJson(cam_.target) +
        ",\"yaw\":" + num(cam_.yawDeg) + ",\"pitch\":" + num(cam_.pitchDeg) +
        ",\"dist\":" + num(cam_.dist) + ",\"fov\":" + num(cam_.fovDeg) +
        ",\"near\":" + num(cam_.nearM) + ",\"far\":" + num(cam_.farM) +
        ",\"goalYaw\":" + num(goal_.yawDeg) +
        ",\"goalPitch\":" + num(goal_.pitchDeg) +
        ",\"goalDist\":" + num(goal_.dist) +
        ",\"goalFov\":" + num(goal_.fovDeg) + "}" +
        ",\"counts\":{\"nodes\":" + std::to_string(nodes_.size()) +
        ",\"visible\":" + std::to_string(visibleCount()) +
        ",\"culled\":" + std::to_string(culledCount()) +
        ",\"lodHigh\":" + std::to_string(lodH) +
        ",\"lodMedium\":" + std::to_string(lodM) +
        ",\"lodLow\":" + std::to_string(lodL) + "}";
    const Node* sel = find(selected_);
    if (sel) {
        s += ",\"selected\":{\"id\":" + std::to_string(sel->id) +
             ",\"name\":\"" + sel->name + "\",\"kind\":\"" +
             kindName(sel->kind) + "\",\"family\":\"" + sel->family +
             "\",\"pos\":" + vecJson(worldPosition(*sel)) + "}";
    } else {
        s += ",\"selected\":null";
    }
    s += ",\"nodes\":[";
    bool first = true;
    for (const auto& n : nodes_) {
        if (!first) s += ",";
        first = false;
        Vec3 w = worldPosition(n);
        double sx, sy, depth, rn;
        bool inFront = project(w, sx, sy, depth, rn);
        double dist = length(w - pos);
        s += "{\"id\":" + std::to_string(n.id) + ",\"name\":\"" + n.name +
             "\",\"kind\":\"" + kindName(n.kind) + "\",\"family\":\"" +
             n.family + "\",\"parent\":" + std::to_string(n.parent) +
             ",\"pos\":" + vecJson(w) + ",\"size\":" + vecJson(n.size) +
             ",\"radius\":" + num(n.radius) + ",\"color\":\"" + n.color +
             "\",\"visible\":" + (n.visible ? "1" : "0") +
             ",\"pickable\":" + (n.pickable ? "1" : "0") +
             ",\"culled\":" + (isCulled(n) ? "1" : "0") +
             ",\"lod\":\"" + lodName(lodOf(n)) +
             "\",\"dist\":" + num(dist) +
             ",\"screen\":[" + num(inFront ? sx : -10) + "," +
             num(inFront ? sy : -10) + "," + num(depth) + "]}";
    }
    return s + "]}";
}

}  // namespace lumen::scene3d

namespace {
using lumen::scene3d::Scene3D;
Scene3D* as(void* p) { return static_cast<Scene3D*>(p); }
thread_local std::string g_buf;
const char* keep(std::string s) { g_buf = std::move(s); return g_buf.c_str(); }
}  // namespace

extern "C" {
void* lumen_scene3d_create_demo() { return new Scene3D(); }
void lumen_scene3d_destroy(void* eng) { delete as(eng); }
const char* lumen_scene3d_state_json(void* eng) {
    return eng ? keep(as(eng)->stateJson()) : "{}";
}
const char* lumen_scene3d_last_error(void* eng) {
    return eng ? as(eng)->lastError().c_str() : "null engine";
}
const char* lumen_scene3d_save(void* eng) {
    return eng ? keep(as(eng)->saveJson()) : "";
}
int lumen_scene3d_load(void* eng, const char* json) {
    return eng && json && as(eng)->loadJson(json) ? 1 : 0;
}
int lumen_scene3d_orbit(void* eng, double a, double b) {
    if (!eng) return 0;
    as(eng)->orbit(a, b); return 1;
}
int lumen_scene3d_pan(void* eng, double a, double b) {
    if (!eng) return 0;
    as(eng)->pan(a, b); return 1;
}
int lumen_scene3d_zoom(void* eng, double f) {
    if (!eng) return 0;
    as(eng)->zoom(f); return 1;
}
int lumen_scene3d_dolly(void* eng, double d) {
    if (!eng) return 0;
    as(eng)->dolly(d); return 1;
}
int lumen_scene3d_set_fov(void* eng, double deg) {
    if (!eng) return 0;
    as(eng)->setFov(deg); return 1;
}
int lumen_scene3d_set_near_far(void* eng, double n, double f) {
    return eng && as(eng)->setNearFar(n, f) ? 1 : 0;
}
int lumen_scene3d_preset(void* eng, int p) {
    return eng && as(eng)->applyPreset(
                      static_cast<lumen::scene3d::Preset>(p)) ? 1 : 0;
}
int lumen_scene3d_look_at(void* eng, double x, double y, double z) {
    if (!eng) return 0;
    as(eng)->lookAt({x, y, z}); return 1;
}
int lumen_scene3d_step(void* eng, double dt) {
    if (!eng) return 0;
    as(eng)->step(dt); return 1;
}
int lumen_scene3d_settle(void* eng) {
    if (!eng) return 0;
    as(eng)->settle(); return 1;
}
int lumen_scene3d_set_aspect(void* eng, double w, double h) {
    if (!eng) return 0;
    as(eng)->setAspect(w, h); return 1;
}
int lumen_scene3d_pick(void* eng, double x, double y) {
    return eng ? as(eng)->pick(x, y) : -1;
}
int lumen_scene3d_select(void* eng, int id) {
    return eng && as(eng)->select(id) ? 1 : 0;
}
int lumen_scene3d_set_visible(void* eng, int id, int v) {
    return eng && as(eng)->setVisible(id, v != 0) ? 1 : 0;
}
int lumen_scene3d_reset(void* eng) {
    if (!eng) return 0;
    as(eng)->reset(); return 1;
}
}
