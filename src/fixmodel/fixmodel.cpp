// S17.02 fixture model library — see fixmodel.hpp. Original procedural
// low-poly geometry only; demo/planning, no output of any kind.
#include "lumen/fixmodel/fixmodel.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <utility>

namespace lumen::fixmodel {
namespace {

constexpr double kPi = 3.14159265358979323846;
bool finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
double len(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
Vec3 norm(Vec3 v) { double l = len(v); return l > 0 ? Vec3{v.x / l, v.y / l, v.z / l} : v; }

// ---- mesh primitives (append into a part) -------------------------------
void box(Part& p, Vec3 c, Vec3 s) {
  int b = (int)p.vertices.size();
  double x0 = c.x - s.x / 2, x1 = c.x + s.x / 2, y0 = c.y - s.y / 2,
         y1 = c.y + s.y / 2, z0 = c.z - s.z / 2, z1 = c.z + s.z / 2;
  for (Vec3 v : {Vec3{x0,y0,z0},Vec3{x1,y0,z0},Vec3{x1,y1,z0},Vec3{x0,y1,z0},
                 Vec3{x0,y0,z1},Vec3{x1,y0,z1},Vec3{x1,y1,z1},Vec3{x0,y1,z1}})
    p.vertices.push_back(v);
  const int f[12][3] = {{0,2,1},{0,3,2},{4,5,6},{4,6,7},{0,1,5},{0,5,4},
                        {2,3,7},{2,7,6},{0,4,7},{0,7,3},{1,2,6},{1,6,5}};
  for (auto& t : f) p.faces.push_back({b + t[0], b + t[1], b + t[2]});
}

// Frustum along +z (rBack at z-len/2, rFront at z+len/2), capped.
void cylZ(Part& p, Vec3 c, double rBack, double rFront, double lenZ, int seg) {
  int b = (int)p.vertices.size();
  for (int i = 0; i < seg; ++i) {
    double a = 2 * kPi * i / seg, ca = std::cos(a), sa = std::sin(a);
    p.vertices.push_back({c.x + rBack * ca, c.y + rBack * sa, c.z - lenZ / 2});
    p.vertices.push_back({c.x + rFront * ca, c.y + rFront * sa, c.z + lenZ / 2});
  }
  int cb = (int)p.vertices.size();
  p.vertices.push_back({c.x, c.y, c.z - lenZ / 2});
  p.vertices.push_back({c.x, c.y, c.z + lenZ / 2});
  for (int i = 0; i < seg; ++i) {
    int j = (i + 1) % seg;
    p.faces.push_back({b + 2*i, b + 2*j, b + 2*j + 1});
    p.faces.push_back({b + 2*i, b + 2*j + 1, b + 2*i + 1});
    p.faces.push_back({cb, b + 2*j, b + 2*i});
    p.faces.push_back({cb + 1, b + 2*i + 1, b + 2*j + 1});
  }
}
void cylY(Part& p, Vec3 c, double r, double lenY, int seg) {  // axis +y
  int b = (int)p.vertices.size();
  for (int i = 0; i < seg; ++i) {
    double a = 2 * kPi * i / seg, ca = std::cos(a), sa = std::sin(a);
    p.vertices.push_back({c.x + r * ca, c.y - lenY / 2, c.z + r * sa});
    p.vertices.push_back({c.x + r * ca, c.y + lenY / 2, c.z + r * sa});
  }
  int cb = (int)p.vertices.size();
  p.vertices.push_back({c.x, c.y - lenY / 2, c.z});
  p.vertices.push_back({c.x, c.y + lenY / 2, c.z});
  for (int i = 0; i < seg; ++i) {
    int j = (i + 1) % seg;
    p.faces.push_back({b + 2*i, b + 2*j + 1, b + 2*j});
    p.faces.push_back({b + 2*i, b + 2*i + 1, b + 2*j + 1});
    p.faces.push_back({cb, b + 2*i, b + 2*j});
    p.faces.push_back({cb + 1, b + 2*j + 1, b + 2*i + 1});
  }
}
void cylX(Part& p, Vec3 c, double r, double lenX, int seg) {  // axis +x
  int b = (int)p.vertices.size();
  for (int i = 0; i < seg; ++i) {
    double a = 2 * kPi * i / seg, ca = std::cos(a), sa = std::sin(a);
    p.vertices.push_back({c.x - lenX / 2, c.y + r * ca, c.z + r * sa});
    p.vertices.push_back({c.x + lenX / 2, c.y + r * ca, c.z + r * sa});
  }
  int cb = (int)p.vertices.size();
  p.vertices.push_back({c.x - lenX / 2, c.y, c.z});
  p.vertices.push_back({c.x + lenX / 2, c.y, c.z});
  for (int i = 0; i < seg; ++i) {
    int j = (i + 1) % seg;
    p.faces.push_back({b + 2*i, b + 2*j, b + 2*j + 1});
    p.faces.push_back({b + 2*i, b + 2*j + 1, b + 2*i + 1});
    p.faces.push_back({cb, b + 2*j, b + 2*i});
    p.faces.push_back({cb + 1, b + 2*i + 1, b + 2*j + 1});
  }
}

Part part(const char* name, const char* role, Vec3 pivot) {
  Part p; p.name = name; p.role = role; p.pivot = pivot; return p;
}
void finish(FixtureModel& m) {  // bbox + dimensions from geometry
  bool first = true;
  for (auto& p : m.parts) for (auto& v : p.vertices) {
    if (first) { m.bboxMin = m.bboxMax = v; first = false; }
    m.bboxMin = {std::min(m.bboxMin.x, v.x), std::min(m.bboxMin.y, v.y),
                 std::min(m.bboxMin.z, v.z)};
    m.bboxMax = {std::max(m.bboxMax.x, v.x), std::max(m.bboxMax.y, v.y),
                 std::max(m.bboxMax.z, v.z)};
  }
  m.dimensionsM = {m.bboxMax.x - m.bboxMin.x, m.bboxMax.y - m.bboxMin.y,
                   m.bboxMax.z - m.bboxMin.z};
  m.beamDirection = norm(m.beamDirection);
}

// Moving-head chassis shared by spot/wash/beam (head shape differs).
FixtureModel movingHead(const std::string& fam, Lod lod, double headR,
                        double headLen, double lensR, double beamDeg,
                        double mass, const char* name, int cells) {
  FixtureModel m; m.family = fam; m.displayName = name; m.lod = lod;
  m.id = "lumen-" + fam + "-01"; m.massKg = mass; m.beamAngleDeg = beamDeg;
  int seg = lod == Lod::High ? 24 : 8;
  double tiltY = 0.46;  // tilt axis height
  Part base = part("base", "base", {0, 0, 0});
  box(base, {0, 0.07, 0}, {0.34, 0.14, 0.30});
  cylY(base, {0, 0.17, 0}, 0.11, 0.06, seg);           // pan turntable
  {                                                    // handles + display (both LODs: stable footprint)
    box(base, {-0.20, 0.08, 0}, {0.05, 0.04, 0.16});
    box(base, {0.20, 0.08, 0}, {0.05, 0.04, 0.16});
    box(base, {0, 0.08, -0.16}, {0.14, 0.08, 0.02});
  }
  m.parts.push_back(base);
  for (int s = -1; s <= 1; s += 2) {                  // yoke arms
    Part arm = part(s < 0 ? "yoke-left" : "yoke-right", "yoke", {0, 0.20, 0});
    box(arm, {s * 0.185, 0.33, 0}, {0.05, 0.30, 0.12});
    cylX(arm, {s * 0.165, tiltY, 0}, 0.045, 0.03, seg);  // tilt bearing cap
    m.parts.push_back(arm);
  }
  Part head = part("head", "head", {0, tiltY, 0});
  cylZ(head, {0, tiltY, 0}, headR * 0.82, headR, headLen, seg);
  if (lod == Lod::High) cylZ(head, {0, tiltY, -headLen / 2 - 0.02},
                             headR * 0.55, headR * 0.82, 0.05, seg);
  m.parts.push_back(head);
  Part lens = part("lens", "lens", {0, tiltY, headLen / 2});
  cylZ(lens, {0, tiltY, headLen / 2 + 0.012}, lensR, lensR * 0.96, 0.025, seg);
  if (cells > 1 && lod == Lod::High)  // wash LED cells on the face
    for (int i = 0; i < cells; ++i) {
      double a = 2 * kPi * i / cells;
      cylZ(lens, {0.55 * lensR * std::cos(a), tiltY + 0.55 * lensR * std::sin(a),
                  headLen / 2 + 0.03}, lensR * 0.22, lensR * 0.22, 0.02, 10);
    }
  m.parts.push_back(lens);
  m.beamOrigin = {0, tiltY, headLen / 2 + 0.03};
  m.beamDirection = {0, -0.30, 1};  // head shown tilted down-forward
  m.panPivot = {0, 0.20, 0}; m.tiltPivot = {0, tiltY, 0};
  m.panMinDeg = -270; m.panMaxDeg = 270; m.tiltMinDeg = -135; m.tiltMaxDeg = 135;
  finish(m);
  return m;
}

FixtureModel build(const std::string& fam, Lod lod) {
  int seg = lod == Lod::High ? 24 : 8;
  if (fam == "moving-head-spot")
    return movingHead(fam, lod, 0.13, 0.34, 0.105, 14, 18, "Moving head spot", 1);
  if (fam == "moving-head-wash")
    return movingHead(fam, lod, 0.16, 0.26, 0.145, 38, 15, "Moving head wash", 7);
  if (fam == "moving-head-beam")
    return movingHead(fam, lod, 0.105, 0.42, 0.085, 3, 16, "Moving head beam", 1);
  FixtureModel m; m.family = fam; m.lod = lod; m.id = "lumen-" + fam + "-01";
  if (fam == "par") {
    m.displayName = "PAR can"; m.massKg = 3.2; m.beamAngleDeg = 28;
    Part body = part("can", "body", {0, 0.20, 0});
    cylZ(body, {0, 0.20, 0}, 0.085, 0.115, 0.30, seg);
    m.parts.push_back(body);
    Part lens = part("lens", "lens", {0, 0.20, 0.15});
    cylZ(lens, {0, 0.20, 0.16}, 0.105, 0.105, 0.02, seg);
    m.parts.push_back(lens);
    Part yoke = part("yoke", "yoke", {0, 0.20, 0});
    box(yoke, {-0.14, 0.14, 0}, {0.025, 0.28, 0.04});
    box(yoke, {0.14, 0.14, 0}, {0.025, 0.28, 0.04});
    box(yoke, {0, 0.012, 0}, {0.30, 0.025, 0.10});     // floor base
    m.parts.push_back(yoke);
    {                                                  // barn doors (both LODs)
      Part bd = part("barn-doors", "detail", {0, 0.20, 0.17});
      box(bd, {0, 0.35, 0.20}, {0.24, 0.10, 0.008});
      box(bd, {0, 0.05, 0.20}, {0.24, 0.10, 0.008});
      box(bd, {-0.17, 0.20, 0.20}, {0.10, 0.24, 0.008});
      box(bd, {0.17, 0.20, 0.20}, {0.10, 0.24, 0.008});
      m.parts.push_back(bd);
    }
    m.beamOrigin = {0, 0.20, 0.17}; m.beamDirection = {0, -0.12, 1};
    m.tiltPivot = {0, 0.20, 0}; m.tiltMinDeg = -60; m.tiltMaxDeg = 60;
  } else if (fam == "profile") {
    m.displayName = "Profile spot"; m.massKg = 7.5; m.beamAngleDeg = 22;
    Part body = part("body", "body", {0, 0.24, -0.05});
    box(body, {0, 0.24, -0.10}, {0.20, 0.24, 0.30});
    cylZ(body, {0, 0.24, 0.14}, 0.085, 0.075, 0.20, seg);  // lens tube
    m.parts.push_back(body);
    Part lens = part("lens", "lens", {0, 0.24, 0.24});
    cylZ(lens, {0, 0.24, 0.245}, 0.068, 0.068, 0.015, seg);
    m.parts.push_back(lens);
    Part yoke = part("yoke", "yoke", {0, 0.24, -0.05});
    box(yoke, {-0.125, 0.15, -0.05}, {0.03, 0.30, 0.05});
    box(yoke, {0.125, 0.15, -0.05}, {0.03, 0.30, 0.05});
    box(yoke, {0, 0.012, -0.05}, {0.28, 0.025, 0.12});
    if (lod == Lod::High) for (int i = 0; i < 4; ++i)  // shutter handles
      box(yoke, {-0.06 + 0.04 * i, 0.385, -0.02}, {0.012, 0.05, 0.012});
    m.parts.push_back(yoke);
    m.beamOrigin = {0, 0.24, 0.25}; m.beamDirection = {0, -0.08, 1};
    m.tiltPivot = {0, 0.24, -0.05}; m.tiltMinDeg = -45; m.tiltMaxDeg = 45;
  } else if (fam == "led-bar") {
    m.displayName = "LED bar"; m.massKg = 6.0; m.beamAngleDeg = 30;
    Part body = part("body", "body", {0, 0.10, 0});
    box(body, {0, 0.10, 0}, {1.00, 0.11, 0.09});
    box(body, {-0.42, 0.022, 0}, {0.10, 0.045, 0.14});  // feet
    box(body, {0.42, 0.022, 0}, {0.10, 0.045, 0.14});
    m.parts.push_back(body);
    Part cells = part("cells", "lens", {0, 0.10, 0.045});
    int n = lod == Lod::High ? 12 : 6;
    for (int i = 0; i < n; ++i)
      cylZ(cells, {-0.44 + 0.88 * i / (n - 1), 0.10, 0.05},
           0.032, 0.032, 0.02, lod == Lod::High ? 12 : 8);
    m.parts.push_back(cells);
    m.beamOrigin = {0, 0.10, 0.06}; m.beamDirection = {0, 0.25, 1};
    m.tiltPivot = {0, 0.10, 0}; m.tiltMinDeg = -30; m.tiltMaxDeg = 60;
  } else if (fam == "blinder") {
    m.displayName = "Blinder 2x2"; m.massKg = 5.5; m.beamAngleDeg = 60;
    Part frame = part("frame", "body", {0, 0.24, 0});
    box(frame, {0, 0.24, -0.03}, {0.42, 0.42, 0.10});
    m.parts.push_back(frame);
    Part lamps = part("lamps", "lens", {0, 0.24, 0.04});
    for (int ix = -1; ix <= 1; ix += 2) for (int iy = -1; iy <= 1; iy += 2) {
      cylZ(lamps, {ix * 0.105, 0.24 + iy * 0.105, 0.035}, 0.075, 0.09, 0.07, seg);
      cylZ(lamps, {ix * 0.105, 0.24 + iy * 0.105, 0.075}, 0.082, 0.082, 0.012, seg);
    }
    m.parts.push_back(lamps);
    Part yoke = part("yoke", "yoke", {0, 0.24, -0.03});
    box(yoke, {-0.24, 0.15, -0.03}, {0.03, 0.30, 0.05});
    box(yoke, {0.24, 0.15, -0.03}, {0.03, 0.30, 0.05});
    box(yoke, {0, 0.012, -0.03}, {0.50, 0.025, 0.12});
    m.parts.push_back(yoke);
    m.beamOrigin = {0, 0.24, 0.08}; m.beamDirection = {0, -0.05, 1};
    m.tiltPivot = {0, 0.24, -0.03}; m.tiltMinDeg = -40; m.tiltMaxDeg = 40;
  } else if (fam == "strobe") {
    m.displayName = "Strobe"; m.massKg = 4.0; m.beamAngleDeg = 90;
    Part body = part("body", "body", {0, 0.16, 0});
    box(body, {0, 0.16, 0}, {0.44, 0.20, 0.14});
    if (lod == Lod::High) for (int i = 0; i < 5; ++i)  // cooling fins
      box(body, {-0.16 + 0.08 * i, 0.285, 0}, {0.02, 0.05, 0.10});
    m.parts.push_back(body);
    Part tube = part("tube", "lens", {0, 0.16, 0.07});
    cylX(tube, {0, 0.16, 0.075}, 0.035, 0.36, seg);
    box(tube, {0, 0.16, 0.062}, {0.40, 0.15, 0.01});   // front glass
    m.parts.push_back(tube);
    Part bracket = part("bracket", "yoke", {0, 0.16, 0});
    box(bracket, {-0.25, 0.10, 0}, {0.03, 0.20, 0.05});
    box(bracket, {0.25, 0.10, 0}, {0.03, 0.20, 0.05});
    box(bracket, {0, 0.012, 0}, {0.52, 0.025, 0.10});
    m.parts.push_back(bracket);
    m.beamOrigin = {0, 0.16, 0.08}; m.beamDirection = {0, 0, 1};
    m.tiltPivot = {0, 0.16, 0}; m.tiltMinDeg = -45; m.tiltMaxDeg = 45;
  }
  finish(m);
  return m;
}

// ---- tiny JSON value parser (import only) --------------------------------
struct Json {
  enum T { Null, Num, Str, Arr, Obj } t = Null;
  double num = 0; std::string str;
  std::vector<Json> arr; std::map<std::string, Json> obj;
  const Json* get(const char* k) const {
    auto it = obj.find(k); return it == obj.end() ? nullptr : &it->second;
  }
};
struct Parser {
  const char* p; std::string err;
  void ws() { while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') ++p; }
  bool parse(Json& j) {
    ws();
    if (*p == '{') { j.t = Json::Obj; ++p; ws();
      if (*p == '}') { ++p; return true; }
      for (;;) { Json k; if (!parse(k) || k.t != Json::Str) return fail("object key");
        ws(); if (*p++ != ':') return fail("':'");
        Json v; if (!parse(v)) return false;
        j.obj[k.str] = std::move(v); ws();
        if (*p == ',') { ++p; continue; }
        if (*p == '}') { ++p; return true; }
        return fail("',' or '}'"); } }
    if (*p == '[') { j.t = Json::Arr; ++p; ws();
      if (*p == ']') { ++p; return true; }
      for (;;) { Json v; if (!parse(v)) return false;
        j.arr.push_back(std::move(v)); ws();
        if (*p == ',') { ++p; continue; }
        if (*p == ']') { ++p; return true; }
        return fail("',' or ']'"); } }
    if (*p == '"') { j.t = Json::Str; ++p;
      while (*p && *p != '"') { if (*p == '\\') ++p; if (*p) j.str += *p++; }
      if (*p != '"') return fail("unterminated string");
      ++p; return true; }
    char* end = nullptr;
    j.num = std::strtod(p, &end);
    if (end == p) return fail("value");
    j.t = Json::Num; p = end; return true;
  }
  bool fail(const char* what) { err = std::string("JSON parse: expected ") + what; return false; }
};
bool vec3Of(const Json* j, Vec3& v) {
  if (!j || j->t != Json::Arr || j->arr.size() != 3) return false;
  v = {j->arr[0].num, j->arr[1].num, j->arr[2].num};
  return j->arr[0].t == Json::Num && j->arr[1].t == Json::Num && j->arr[2].t == Json::Num;
}
std::string num(double v) {
  char buf[40]; std::snprintf(buf, sizeof buf, "%.6f", v == 0 ? 0.0 : v);
  std::string s = buf;
  while (!s.empty() && s.back() == '0') s.pop_back();
  if (!s.empty() && s.back() == '.') s.pop_back();
  return s.empty() || s == "-0" ? "0" : s;
}
std::string vec(Vec3 v) { return "[" + num(v.x) + "," + num(v.y) + "," + num(v.z) + "]"; }
std::string esc(const std::string& s) {
  std::string o;
  for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; }
  return o;
}
}  // namespace

std::size_t FixtureModel::vertexCount() const {
  std::size_t n = 0; for (auto& p : parts) n += p.vertices.size(); return n;
}
std::size_t FixtureModel::faceCount() const {
  std::size_t n = 0; for (auto& p : parts) n += p.faces.size(); return n;
}

std::vector<std::string> families() {
  return {"moving-head-spot", "moving-head-wash", "moving-head-beam",
          "par", "profile", "led-bar", "blinder", "strobe"};
}
std::string resolveFamily(const std::string& name) {
  std::string n;
  for (char c : name) n += (char)std::tolower((unsigned char)c);
  for (auto& f : families()) if (n == f) return f;
  static const std::map<std::string, std::string> alias = {
      {"moving-head", "moving-head-spot"}, {"spot", "moving-head-spot"},
      {"wash", "moving-head-wash"}, {"rgbw", "moving-head-wash"},
      {"beam", "moving-head-beam"}, {"par64", "par"}, {"parcan", "par"},
      {"profile-spot", "profile"}, {"ellipsoidal", "profile"},
      {"bar", "led-bar"}, {"ledbar", "led-bar"}, {"pixel-bar", "led-bar"},
      {"audience-blinder", "blinder"}, {"strobe-light", "strobe"}};
  auto it = alias.find(n);
  return it == alias.end() ? "" : it->second;
}
FixtureModel generate(const std::string& familyOrAlias, Lod lod) {
  std::string fam = resolveFamily(familyOrAlias);
  if (fam.empty()) { FixtureModel m; m.lod = lod; return m; }
  return build(fam, lod);
}

std::vector<Diagnostic> validate(const FixtureModel& m) {
  std::vector<Diagnostic> d;
  auto add = [&](const char* c, const std::string& msg) { d.push_back({c, msg}); };
  if (m.family.empty()) add("family", "missing family");
  if (m.parts.empty()) add("parts", "model has no parts");
  if (!finite(m.beamOrigin) || !finite(m.panPivot) || !finite(m.tiltPivot))
    add("pivot", "non-finite beam origin or pivot");
  if (std::abs(len(m.beamDirection) - 1) > 1e-6)
    add("beam-direction", "beam direction not normalised");
  if (!(m.beamAngleDeg > 0 && m.beamAngleDeg <= 180))
    add("beam-angle", "beam angle outside (0,180]");
  if (m.panMinDeg > m.panMaxDeg || m.tiltMinDeg > m.tiltMaxDeg)
    add("range", "pan/tilt range inverted");
  bool first = true; Vec3 mn{}, mx{};
  for (auto& p : m.parts) {
    if (p.vertices.empty() || p.faces.empty())
      add("empty-part", "part '" + p.name + "' has no geometry");
    if (!finite(p.pivot)) add("pivot", "part '" + p.name + "' pivot non-finite");
    for (auto& v : p.vertices) {
      if (!finite(v)) { add("finite", "non-finite vertex in '" + p.name + "'"); continue; }
      if (first) { mn = mx = v; first = false; }
      mn = {std::min(mn.x, v.x), std::min(mn.y, v.y), std::min(mn.z, v.z)};
      mx = {std::max(mx.x, v.x), std::max(mx.y, v.y), std::max(mx.z, v.z)};
    }
    int nv = (int)p.vertices.size();
    for (auto& f : p.faces) {
      if (f.a < 0 || f.b < 0 || f.c < 0 || f.a >= nv || f.b >= nv || f.c >= nv) {
        add("index", "face index out of range in '" + p.name + "'"); continue;
      }
      Vec3 A = p.vertices[f.a], B = p.vertices[f.b], C = p.vertices[f.c];
      Vec3 u{B.x-A.x, B.y-A.y, B.z-A.z}, w{C.x-A.x, C.y-A.y, C.z-A.z};
      Vec3 cr{u.y*w.z-u.z*w.y, u.z*w.x-u.x*w.z, u.x*w.y-u.y*w.x};
      if (len(cr) < 1e-12) add("degenerate", "degenerate face in '" + p.name + "'");
    }
  }
  if (!first) {
    Vec3 ext{mx.x-mn.x, mx.y-mn.y, mx.z-mn.z};
    if (std::abs(ext.x-m.dimensionsM.x) > 1e-6 ||
        std::abs(ext.y-m.dimensionsM.y) > 1e-6 ||
        std::abs(ext.z-m.dimensionsM.z) > 1e-6)
      add("bbox", "dimensions do not match geometry bounding box");
    if (ext.x <= 0 || ext.y <= 0 || ext.z <= 0)
      add("bbox", "bounding box has a zero extent");
  }
  return d;
}
bool isValid(const FixtureModel& m) { return validate(m).empty(); }

FixtureModel decimate(const FixtureModel& m, double cellM) {
  if (!(cellM > 0) || !std::isfinite(cellM)) return m;
  FixtureModel out = m;
  for (auto& p : out.parts) {
    std::map<std::tuple<long,long,long>, int> cell;
    std::vector<int> remap(p.vertices.size());
    std::vector<Vec3> verts;
    for (std::size_t i = 0; i < p.vertices.size(); ++i) {
      Vec3 v = p.vertices[i];
      auto key = std::make_tuple((long)std::llround(v.x / cellM),
                                 (long)std::llround(v.y / cellM),
                                 (long)std::llround(v.z / cellM));
      auto it = cell.find(key);
      if (it == cell.end()) {
        remap[i] = (int)verts.size(); cell[key] = remap[i]; verts.push_back(v);
      } else remap[i] = it->second;
    }
    std::set<std::tuple<int,int,int>> seen;
    std::vector<Face> faces;
    for (auto& f : p.faces) {
      Face g{remap[f.a], remap[f.b], remap[f.c]};
      if (g.a == g.b || g.b == g.c || g.a == g.c) continue;
      int s[3] = {g.a, g.b, g.c}; std::sort(s, s + 3);
      if (!seen.insert({s[0], s[1], s[2]}).second) continue;
      faces.push_back(g);
    }
    // Compact unused vertices so counts/bbox stay honest.
    std::vector<int> used(verts.size(), -1);
    std::vector<Vec3> kept;
    for (auto& f : faces) for (int idx : {f.a, f.b, f.c})
      if (used[idx] < 0) { used[idx] = (int)kept.size(); kept.push_back(verts[idx]); }
    for (auto& f : faces) f = {used[f.a], used[f.b], used[f.c]};
    p.vertices = kept; p.faces = faces;
  }
  finish(out);
  return out;
}

std::string toJson(const FixtureModel& m) {
  std::string s = "{\"kind\":\"lumen-fixture-model\",\"version\":1";
  s += ",\"id\":\"" + esc(m.id) + "\",\"family\":\"" + esc(m.family) +
       "\",\"name\":\"" + esc(m.displayName) + "\",\"lod\":\"" +
       (m.lod == Lod::High ? "high" : "low") + "\"";
  s += ",\"dimensionsM\":" + vec(m.dimensionsM) +
       ",\"bboxMin\":" + vec(m.bboxMin) + ",\"bboxMax\":" + vec(m.bboxMax) +
       ",\"massKg\":" + num(m.massKg);
  s += ",\"beam\":{\"origin\":" + vec(m.beamOrigin) + ",\"direction\":" +
       vec(m.beamDirection) + ",\"angleDeg\":" + num(m.beamAngleDeg) + "}";
  s += ",\"pivots\":{\"pan\":" + vec(m.panPivot) + ",\"tilt\":" + vec(m.tiltPivot) + "}";
  s += ",\"ranges\":{\"panDeg\":[" + num(m.panMinDeg) + "," + num(m.panMaxDeg) +
       "],\"tiltDeg\":[" + num(m.tiltMinDeg) + "," + num(m.tiltMaxDeg) + "]}";
  s += ",\"parts\":[";
  for (std::size_t i = 0; i < m.parts.size(); ++i) {
    auto& p = m.parts[i];
    if (i) s += ",";
    s += "{\"name\":\"" + esc(p.name) + "\",\"role\":\"" + esc(p.role) +
         "\",\"pivot\":" + vec(p.pivot) + ",\"vertices\":[";
    for (std::size_t j = 0; j < p.vertices.size(); ++j) {
      if (j) s += ","; s += vec(p.vertices[j]);
    }
    s += "],\"faces\":[";
    for (std::size_t j = 0; j < p.faces.size(); ++j) {
      if (j) s += ",";
      s += "[" + std::to_string(p.faces[j].a) + "," +
           std::to_string(p.faces[j].b) + "," + std::to_string(p.faces[j].c) + "]";
    }
    s += "]}";
  }
  return s + "]}";
}

bool fromJson(const std::string& text, FixtureModel& out, std::string& error) {
  Parser ps{text.c_str(), ""};
  Json root;
  if (!ps.parse(root) || root.t != Json::Obj) { error = ps.err.empty() ? "not a JSON object" : ps.err; return false; }
  auto strOf = [&](const char* k) {
    const Json* j = root.get(k);
    return j && j->t == Json::Str ? j->str : std::string();
  };
  if (strOf("kind") != "lumen-fixture-model") { error = "kind != lumen-fixture-model"; return false; }
  FixtureModel m;
  m.id = strOf("id"); m.family = strOf("family"); m.displayName = strOf("name");
  m.lod = strOf("lod") == "low" ? Lod::Low : Lod::High;
  if (const Json* j = root.get("massKg"); j && j->t == Json::Num) m.massKg = j->num;
  vec3Of(root.get("dimensionsM"), m.dimensionsM);
  vec3Of(root.get("bboxMin"), m.bboxMin);
  vec3Of(root.get("bboxMax"), m.bboxMax);
  if (const Json* b = root.get("beam")) {
    vec3Of(b->get("origin"), m.beamOrigin);
    vec3Of(b->get("direction"), m.beamDirection);
    if (const Json* a = b->get("angleDeg"); a && a->t == Json::Num) m.beamAngleDeg = a->num;
  }
  if (const Json* pv = root.get("pivots")) {
    vec3Of(pv->get("pan"), m.panPivot);
    vec3Of(pv->get("tilt"), m.tiltPivot);
  }
  if (const Json* r = root.get("ranges")) {
    if (const Json* a = r->get("panDeg"); a && a->arr.size() == 2) {
      m.panMinDeg = a->arr[0].num; m.panMaxDeg = a->arr[1].num; }
    if (const Json* a = r->get("tiltDeg"); a && a->arr.size() == 2) {
      m.tiltMinDeg = a->arr[0].num; m.tiltMaxDeg = a->arr[1].num; }
  }
  const Json* parts = root.get("parts");
  if (!parts || parts->t != Json::Arr) { error = "missing parts array"; return false; }
  for (auto& pj : parts->arr) {
    Part p;
    if (const Json* j = pj.get("name"); j && j->t == Json::Str) p.name = j->str;
    if (const Json* j = pj.get("role"); j && j->t == Json::Str) p.role = j->str;
    vec3Of(pj.get("pivot"), p.pivot);
    const Json* vs = pj.get("vertices");
    const Json* fs = pj.get("faces");
    if (!vs || vs->t != Json::Arr || !fs || fs->t != Json::Arr) {
      error = "part '" + p.name + "' missing vertices/faces"; return false;
    }
    for (auto& vj : vs->arr) { Vec3 v; if (!vec3Of(&vj, v)) { error = "bad vertex"; return false; } p.vertices.push_back(v); }
    for (auto& fj : fs->arr) {
      if (fj.t != Json::Arr || fj.arr.size() != 3) { error = "bad face"; return false; }
      p.faces.push_back({(int)fj.arr[0].num, (int)fj.arr[1].num, (int)fj.arr[2].num});
    }
    m.parts.push_back(std::move(p));
  }
  auto diags = validate(m);
  if (!diags.empty()) { error = diags[0].code + ": " + diags[0].message; return false; }
  out = std::move(m);
  return true;
}

std::string catalogJson() {
  std::string s = "{\"kind\":\"lumen-fixture-model-catalog\",\"version\":1,\"models\":[";
  bool first = true;
  for (auto& fam : families()) {
    FixtureModel hi = generate(fam, Lod::High), lo = generate(fam, Lod::Low);
    if (!first) s += ",";
    first = false;
    s += "{\"id\":\"" + hi.id + "\",\"family\":\"" + fam + "\",\"name\":\"" +
         esc(hi.displayName) + "\",\"dimensionsM\":" + vec(hi.dimensionsM) +
         ",\"massKg\":" + num(hi.massKg) + ",\"beamAngleDeg\":" + num(hi.beamAngleDeg) +
         ",\"beamOrigin\":" + vec(hi.beamOrigin) + ",\"beamDirection\":" +
         vec(hi.beamDirection) + ",\"panDeg\":[" + num(hi.panMinDeg) + "," +
         num(hi.panMaxDeg) + "],\"tiltDeg\":[" + num(hi.tiltMinDeg) + "," +
         num(hi.tiltMaxDeg) + "],\"parts\":[";
    for (std::size_t i = 0; i < hi.parts.size(); ++i) {
      if (i) s += ",";
      s += "{\"name\":\"" + hi.parts[i].name + "\",\"role\":\"" + hi.parts[i].role + "\"}";
    }
    s += "],\"lod\":{\"high\":{\"vertices\":" + std::to_string(hi.vertexCount()) +
         ",\"faces\":" + std::to_string(hi.faceCount()) + "},\"low\":{\"vertices\":" +
         std::to_string(lo.vertexCount()) + ",\"faces\":" +
         std::to_string(lo.faceCount()) + "}},\"valid\":" +
         (isValid(hi) && isValid(lo) ? "true" : "false") + "}";
  }
  return s + "]}";
}

std::uint64_t modelHash(const FixtureModel& m) {
  std::uint64_t h = 1469598103934665603ull;
  for (unsigned char c : toJson(m)) { h ^= c; h *= 1099511628211ull; }
  return h;
}

}  // namespace lumen::fixmodel
