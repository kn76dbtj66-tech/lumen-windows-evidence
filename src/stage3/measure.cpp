// LUMEN stage3 — measurement tools. Demo/visualization only.
#include "lumen/stage3/measure.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace lumen::stage3 {
namespace {
using modules::clampd;
using modules::deg2rad;
using modules::kPi;
using modules::rad2deg;
bool finite(Vec3 p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower((unsigned char)c));
  return s;
}
std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace((unsigned char)s[a])) ++a;
  while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
  return s.substr(a, b - a);
}
double cross2(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
bool segIntersect(Vec2 a, Vec2 b, Vec2 c, Vec2 d) {
  double d1 = cross2(b - a, c - a), d2 = cross2(b - a, d - a);
  double d3 = cross2(d - c, a - c), d4 = cross2(d - c, b - c);
  return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0));
}
} // namespace

// ------------------------------------------------------------------- units
const char* toString(LengthUnit u) {
  switch (u) {
    case LengthUnit::Metre: return "m";
    case LengthUnit::Centimetre: return "cm";
    case LengthUnit::Millimetre: return "mm";
    case LengthUnit::Foot: return "ft";
    case LengthUnit::Inch: return "in";
    case LengthUnit::FootInch: return "ft/in";
  }
  return "m";
}
std::optional<LengthUnit> lengthUnitFromString(const std::string& sIn) {
  std::string s = lower(trim(sIn));
  if (s == "m" || s == "metre" || s == "metres" || s == "meter" || s == "meters" ||
      s == "metro" || s == "metri") return LengthUnit::Metre;
  if (s == "cm" || s == "centimetre" || s == "centimetri") return LengthUnit::Centimetre;
  if (s == "mm" || s == "millimetre" || s == "millimetri") return LengthUnit::Millimetre;
  if (s == "ft" || s == "foot" || s == "feet" || s == "piedi" || s == "'") return LengthUnit::Foot;
  if (s == "in" || s == "inch" || s == "inches" || s == "pollici" || s == "\"") return LengthUnit::Inch;
  if (s == "ft/in" || s == "footinch" || s == "feet/inches") return LengthUnit::FootInch;
  return std::nullopt;
}
double unitToMetres(LengthUnit u) {
  switch (u) {
    case LengthUnit::Metre: return 1.0;
    case LengthUnit::Centimetre: return 0.01;
    case LengthUnit::Millimetre: return 0.001;
    case LengthUnit::Foot: case LengthUnit::FootInch: return 0.3048;
    case LengthUnit::Inch: return 0.0254;
  }
  return 1.0;
}

std::optional<double> parseLengthM(const std::string& text, bool allowNegative) {
  std::string s = trim(text);
  if (s.empty()) return std::nullopt;
  // Normalize: IT decimal comma (only when no dot), unicode primes.
  if (s.find('.') == std::string::npos) std::replace(s.begin(), s.end(), ',', '.');
  // Tokenize into (number, unit-word) pairs; a bare trailing number = metres
  // (or inches after a feet term: 10' 6).
  double total = 0; bool any = false; bool sawFeet = false; size_t i = 0;
  auto skipWs = [&] { while (i < s.size() && std::isspace((unsigned char)s[i])) ++i; };
  skipWs();
  bool negative = false;
  if (i < s.size() && (s[i] == '-' || s[i] == '+')) { negative = s[i] == '-'; ++i; }
  while (true) {
    skipWs();
    if (i >= s.size()) break;
    char* endp = nullptr;
    double v = std::strtod(s.c_str() + i, &endp);
    if (endp == s.c_str() + i) return std::nullopt;
    i = size_t(endp - s.c_str());
    skipWs();
    std::string unit;
    if (i < s.size() && (s[i] == '\'' || s[i] == '"')) { unit = s.substr(i, 1); ++i; }
    else while (i < s.size() && std::isalpha((unsigned char)s[i])) unit += s[i++];
    if (unit.empty()) {
      total += v * (sawFeet ? 0.0254 : 1.0);
    } else {
      auto u = lengthUnitFromString(unit);
      if (!u || *u == LengthUnit::FootInch) return std::nullopt;
      if (*u == LengthUnit::Foot) sawFeet = true;
      total += v * unitToMetres(*u);
    }
    any = true;
  }
  if (!any || !std::isfinite(total)) return std::nullopt;
  if (negative) total = -total;
  if (total < 0 && !allowNegative) return std::nullopt;
  return total;
}

std::string formatLength(double metres, LengthUnit u, int precision) {
  precision = std::clamp(precision, 0, 6);
  char buf[96];
  if (u == LengthUnit::FootInch) {
    double sign = metres < 0 ? -1 : 1;
    double totalIn = std::abs(metres) / 0.0254;
    long feet = long(totalIn / 12.0);
    double inches = totalIn - double(feet) * 12.0;
    // Round inches to precision; carry 12.00" into feet.
    double scale = std::pow(10.0, precision);
    inches = std::round(inches * scale) / scale;
    if (inches >= 12.0) { inches -= 12.0; ++feet; }
    std::snprintf(buf, sizeof buf, "%s%ld' %.*f\"", sign < 0 ? "-" : "", feet, precision, inches);
    return buf;
  }
  std::snprintf(buf, sizeof buf, "%.*f %s", precision, metres / unitToMetres(u), toString(u));
  return buf;
}
std::string formatArea(double m2, LengthUnit u, int precision) {
  precision = std::clamp(precision, 0, 6);
  double f = unitToMetres(u == LengthUnit::FootInch ? LengthUnit::Foot : u);
  const char* name = u == LengthUnit::FootInch ? "ft" : toString(u);
  char buf[96];
  std::snprintf(buf, sizeof buf, "%.*f %s\xc2\xb2", precision, m2 / (f * f), name); // ²
  return buf;
}
std::string formatAngleDeg(double deg, int precision) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.*f\xc2\xb0", std::clamp(precision, 0, 4), deg); // °
  return buf;
}

// ------------------------------------------------------------ measurements
const char* toString(MeasureKind k) {
  switch (k) {
    case MeasureKind::Distance: return "distance";
    case MeasureKind::Polyline: return "polyline";
    case MeasureKind::Area: return "area";
    case MeasureKind::Angle: return "angle";
    case MeasureKind::Radius: return "radius";
    case MeasureKind::Level: return "level";
    case MeasureKind::Clearance: return "clearance";
  }
  return "distance";
}
std::optional<MeasureKind> measureKindFromString(const std::string& sIn) {
  std::string s = lower(trim(sIn));
  for (auto k : {MeasureKind::Distance, MeasureKind::Polyline, MeasureKind::Area,
                 MeasureKind::Angle, MeasureKind::Radius, MeasureKind::Level,
                 MeasureKind::Clearance})
    if (s == toString(k)) return k;
  if (s == "distanza") return MeasureKind::Distance;
  if (s == "polilinea") return MeasureKind::Polyline;
  if (s == "angolo") return MeasureKind::Angle;
  if (s == "raggio") return MeasureKind::Radius;
  if (s == "quota") return MeasureKind::Level;
  if (s == "ingombro" || s == "distanza-minima") return MeasureKind::Clearance;
  return std::nullopt;
}

DistanceResult measureDistance(Vec3 a, Vec3 b) {
  DistanceResult r;
  Vec3 d = b - a;
  r.lengthM = d.length();
  r.horizontalM = std::hypot(d.x, d.z);
  r.verticalM = d.y; r.deltaXM = d.x; r.deltaZM = d.z;
  double brg = rad2deg(std::atan2(-d.x, d.z)); // 0=+Z, CW from above
  r.bearingDeg = brg < 0 ? brg + 360.0 : brg;
  r.slopeDeg = rad2deg(std::atan2(d.y, r.horizontalM));
  r.midpoint = (a + b) * 0.5;
  return r;
}

PolylineResult measurePolyline(const std::vector<Vec3>& pts, bool closed) {
  PolylineResult r;
  if (pts.empty()) return r;
  for (Vec3 p : pts) r.bounds.expand(p);
  size_t n = pts.size();
  size_t segs = closed && n > 2 ? n : (n > 0 ? n - 1 : 0);
  Vec3 weighted{}; double wsum = 0;
  for (size_t i = 0; i < segs; ++i) {
    Vec3 a = pts[i], b = pts[(i + 1) % n];
    double len = (b - a).length();
    r.segmentLengthsM.push_back(len);
    r.totalM += len;
    weighted = weighted + (a + b) * (0.5 * len);
    wsum += len;
  }
  r.centroid = wsum > 1e-12 ? weighted * (1.0 / wsum) : pts[0];
  r.closureErrorM = (closed || n < 2) ? 0 : (pts.back() - pts.front()).length();
  return r;
}

AreaResult measureArea(const std::vector<Vec3>& pts, OrthoView view) {
  AreaResult r;
  if (pts.size() < 3) return r;
  std::vector<Vec2> p;
  double depthSum = 0;
  for (Vec3 v : pts) { auto pr = stage2::projectOrtho(v, view); p.push_back(pr.screen); depthSum += pr.depth; }
  double twice = 0; Vec2 c{0, 0};
  size_t n = p.size();
  for (size_t i = 0; i < n; ++i) {
    Vec2 a = p[i], b = p[(i + 1) % n];
    double cr = cross2(a, b);
    twice += cr;
    c.x += (a.x + b.x) * cr; c.y += (a.y + b.y) * cr;
    r.perimeterM += (pts[(i + 1) % n] - pts[i]).length();
  }
  r.areaM2 = std::abs(twice) * 0.5;
  Vec2 centroid2 = std::abs(twice) > 1e-12 ? Vec2{c.x / (3 * twice), c.y / (3 * twice)}
                                           : p[0];
  r.centroid = stage2::unprojectOrtho(centroid2, depthSum / double(n), view);
  for (size_t i = 0; i < n && !r.selfIntersecting; ++i)
    for (size_t j = i + 2; j < n; ++j) {
      if (i == 0 && j == n - 1) continue; // adjacent through wrap
      if (segIntersect(p[i], p[(i + 1) % n], p[j], p[(j + 1) % n])) r.selfIntersecting = true;
    }
  r.valid = r.areaM2 > 1e-9;
  return r;
}

double measureAngleDeg(Vec3 a, Vec3 vertex, Vec3 b) {
  Vec3 u = (a - vertex).normalized(), v = (b - vertex).normalized();
  if (u.length() == 0 || v.length() == 0) return 0;
  return rad2deg(std::acos(clampd(u.dot(v), -1, 1)));
}
double measureSignedAngleDeg(Vec3 a, Vec3 vertex, Vec3 b, OrthoView view) {
  Vec2 u = stage2::projectOrtho(a, view).screen - stage2::projectOrtho(vertex, view).screen;
  Vec2 v = stage2::projectOrtho(b, view).screen - stage2::projectOrtho(vertex, view).screen;
  if (u.length() < 1e-12 || v.length() < 1e-12) return 0;
  return rad2deg(std::atan2(cross2(u, v), u.x * v.x + u.y * v.y));
}

RadiusResult measureRadius(Vec3 a, Vec3 b, Vec3 c) {
  RadiusResult r;
  Vec3 ab = b - a, ac = c - a;
  Vec3 nrm{ab.y * ac.z - ab.z * ac.y, ab.z * ac.x - ab.x * ac.z, ab.x * ac.y - ab.y * ac.x};
  double n2 = nrm.dot(nrm);
  if (n2 < 1e-18) return r; // collinear
  // Circumcenter: a + (|ac|^2 (n x ab) + |ab|^2 (ac x n)) / (2|n|^2)
  auto cross = [](Vec3 u, Vec3 v) {
    return Vec3{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
  };
  Vec3 term = cross(nrm, ab) * ac.dot(ac) + cross(ac, nrm) * ab.dot(ab);
  r.center = a + term * (1.0 / (2.0 * n2));
  r.radiusM = (a - r.center).length();
  r.diameterM = 2 * r.radiusM;
  r.circumferenceM = 2 * kPi * r.radiusM;
  r.arcDeg = measureAngleDeg(a, r.center, c);
  r.valid = std::isfinite(r.radiusM) && r.radiusM > 0;
  return r;
}

LevelResult measureLevel(Vec3 p, double datumYM) {
  return {p.y, p.y - datumYM, p.y >= datumYM};
}

ClearanceResult measureClearance(const Aabb& a, const Aabb& b) {
  ClearanceResult r;
  if (!a.valid || !b.valid) return r;
  auto axisGap = [](double amin, double amax, double bmin, double bmax) {
    return std::max({amin - bmax, bmin - amax, 0.0});
  };
  double gx = axisGap(a.min.x, a.max.x, b.min.x, b.max.x);
  double gy = axisGap(a.min.y, a.max.y, b.min.y, b.max.y);
  double gz = axisGap(a.min.z, a.max.z, b.min.z, b.max.z);
  r.gapM = std::sqrt(gx * gx + gy * gy + gz * gz);
  auto overlap = [](double amin, double amax, double bmin, double bmax) {
    return std::min(amax, bmax) - std::max(amin, bmin);
  };
  double ox = overlap(a.min.x, a.max.x, b.min.x, b.max.x);
  double oy = overlap(a.min.y, a.max.y, b.min.y, b.max.y);
  double oz = overlap(a.min.z, a.max.z, b.min.z, b.max.z);
  r.overlapping = ox > 0 && oy > 0 && oz > 0;
  r.overlapDepthM = r.overlapping ? std::min({ox, oy, oz}) : 0;
  auto clampPt = [](Vec3 p, const Aabb& box) {
    return Vec3{clampd(p.x, box.min.x, box.max.x), clampd(p.y, box.min.y, box.max.y),
                clampd(p.z, box.min.z, box.max.z)};
  };
  r.closestOnA = clampPt(b.center(), a);
  r.closestOnB = clampPt(r.closestOnA, b);
  r.closestOnA = clampPt(r.closestOnB, a);
  return r;
}

double pointToSegmentM(Vec3 p, Vec3 a, Vec3 b, Vec3* closest) {
  Vec3 ab = b - a;
  double len2 = ab.dot(ab);
  double t = len2 > 1e-18 ? clampd((p - a).dot(ab) / len2, 0, 1) : 0;
  Vec3 c = a + ab * t;
  if (closest) *closest = c;
  return (p - c).length();
}
double pointToPolylineM(Vec3 p, const std::vector<Vec3>& pts, int* segIndex) {
  if (pts.empty()) return 0;
  if (pts.size() == 1) { if (segIndex) *segIndex = 0; return (p - pts[0]).length(); }
  double best = 1e300; int bestI = 0;
  for (size_t i = 0; i + 1 < pts.size(); ++i) {
    double d = pointToSegmentM(p, pts[i], pts[i + 1]);
    if (d < best) { best = d; bestI = int(i); }
  }
  if (segIndex) *segIndex = bestI;
  return best;
}

// ------------------------------------------------------- measurement book
bool Measurement::valid() const {
  for (Vec3 p : points) if (!finite(p)) return false;
  switch (kind) {
    case MeasureKind::Distance: case MeasureKind::Clearance: return points.size() >= 2;
    case MeasureKind::Polyline: return points.size() >= 2;
    case MeasureKind::Area: case MeasureKind::Angle: case MeasureKind::Radius:
      return points.size() >= 3;
    case MeasureKind::Level: return points.size() >= 1;
  }
  return false;
}
void Measurement::refresh(LengthUnit unit) {
  primaryValue = 0; display.clear();
  if (!valid()) { display = "—"; return; }
  switch (kind) {
    case MeasureKind::Distance:
      primaryValue = measureDistance(points[0], points[1]).lengthM;
      display = formatLength(primaryValue, unit); break;
    case MeasureKind::Polyline:
      primaryValue = measurePolyline(points, closed).totalM;
      display = formatLength(primaryValue, unit); break;
    case MeasureKind::Area: {
      auto a = measureArea(points, view);
      primaryValue = a.areaM2; display = formatArea(primaryValue, unit); break; }
    case MeasureKind::Angle:
      primaryValue = measureAngleDeg(points[0], points[1], points[2]);
      display = formatAngleDeg(primaryValue); break;
    case MeasureKind::Radius: {
      auto r = measureRadius(points[0], points[1], points[2]);
      primaryValue = r.valid ? r.radiusM : 0;
      display = r.valid ? "R " + formatLength(primaryValue, unit) : "—"; break; }
    case MeasureKind::Level:
      primaryValue = points[0].y;
      display = formatLength(primaryValue, unit); break;
    case MeasureKind::Clearance:
      primaryValue = measureDistance(points[0], points[1]).lengthM;
      display = formatLength(primaryValue, unit); break;
  }
}

std::optional<std::uint64_t> MeasurementBook::add(Measurement m, std::string* error) {
  if (!m.valid()) { if (error) *error = "measurement has too few/invalid points"; return std::nullopt; }
  if (m.id == 0) m.id = nextId_;
  for (const auto& e : items_)
    if (e.id == m.id) { if (error) *error = "duplicate measurement id"; return std::nullopt; }
  nextId_ = std::max(nextId_, m.id + 1);
  if (m.label.empty()) m.label = "M" + std::to_string(m.id);
  m.refresh();
  items_.push_back(std::move(m));
  return items_.back().id;
}
bool MeasurementBook::remove(std::uint64_t id) {
  for (size_t i = 0; i < items_.size(); ++i)
    if (items_[i].id == id) {
      if (items_[i].locked) return false;
      items_.erase(items_.begin() + long(i)); return true;
    }
  return false;
}
bool MeasurementBook::rename(std::uint64_t id, std::string label) {
  if (trim(label).empty()) return false;
  for (auto& m : items_) if (m.id == id) { m.label = std::move(label); return true; }
  return false;
}
bool MeasurementBook::setVisible(std::uint64_t id, bool v) {
  for (auto& m : items_) if (m.id == id) { m.visible = v; return true; }
  return false;
}
bool MeasurementBook::setLocked(std::uint64_t id, bool v) {
  for (auto& m : items_) if (m.id == id) { m.locked = v; return true; }
  return false;
}
bool MeasurementBook::setLayer(std::uint64_t id, std::uint64_t layerId) {
  for (auto& m : items_) if (m.id == id) { m.layerId = layerId; return true; }
  return false;
}
void MeasurementBook::clearUnlocked() {
  items_.erase(std::remove_if(items_.begin(), items_.end(),
                               [](const Measurement& m) { return !m.locked; }),
               items_.end());
}
const Measurement* MeasurementBook::find(std::uint64_t id) const {
  for (const auto& m : items_) if (m.id == id) return &m;
  return nullptr;
}
std::vector<const Measurement*> MeasurementBook::search(const std::string& query) const {
  std::string q = lower(query);
  std::vector<const Measurement*> out;
  for (const auto& m : items_)
    if (q.empty() || lower(m.label).find(q) != std::string::npos ||
        std::string(toString(m.kind)).find(q) != std::string::npos)
      out.push_back(&m);
  return out;
}
std::vector<const Measurement*> MeasurementBook::visibleInLayer(std::uint64_t layerId) const {
  std::vector<const Measurement*> out;
  for (const auto& m : items_) if (m.visible && m.layerId == layerId) out.push_back(&m);
  return out;
}
double MeasurementBook::totalLengthM() const {
  double t = 0;
  for (const auto& m : items_)
    if (m.kind == MeasureKind::Distance || m.kind == MeasureKind::Polyline)
      t += measurePolyline(m.points, m.closed).totalM;
  return t;
}
Aabb MeasurementBook::bounds(bool visibleOnly) const {
  Aabb b;
  for (const auto& m : items_) {
    if (visibleOnly && !m.visible) continue;
    for (Vec3 p : m.points) b.expand(p);
  }
  return b;
}
void MeasurementBook::refreshAll(LengthUnit unit) {
  for (auto& m : items_) m.refresh(unit);
}
std::string MeasurementBook::toJson() const {
  using namespace detail;
  std::string s = "{\"version\":1,\"measurements\":[";
  bool first = true;
  for (const auto& m : items_) {
    if (!first) s += ',';
    first = false;
    s += "{\"id\":" + jsonNum(double(m.id)) + ",\"kind\":" + jsonStr(toString(m.kind)) +
         ",\"label\":" + jsonStr(m.label) + ",\"closed\":" + (m.closed ? "true" : "false") +
         ",\"visible\":" + (m.visible ? "true" : "false") +
         ",\"locked\":" + (m.locked ? "true" : "false") +
         ",\"layerId\":" + jsonNum(double(m.layerId)) +
         ",\"color\":[" + jsonNum(m.color.r) + "," + jsonNum(m.color.g) + "," + jsonNum(m.color.b) +
         "],\"points\":[";
    bool fp = true;
    for (Vec3 p : m.points) {
      if (!fp) s += ',';
    fp = false;
      s += "[" + jsonNum(p.x) + "," + jsonNum(p.y) + "," + jsonNum(p.z) + "]";
    }
    s += "]}";
  }
  return s + "]}";
}
bool MeasurementBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const auto* arr = root->find("measurements");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing measurements array";
    return false;
  }
  MeasurementBook tmp;
  for (const auto& jm : arr->arr) {
    Measurement m;
    m.id = std::uint64_t(jm.getNum("id"));
    auto kind = measureKindFromString(jm.getStr("kind", "distance"));
    if (!kind) { if (error) *error = "unknown measurement kind";
    return false; }
    m.kind = *kind;
    m.label = jm.getStr("label");
    m.closed = jm.getBool("closed"); m.visible = jm.getBool("visible", true);
    m.locked = jm.getBool("locked");
    m.layerId = std::uint64_t(jm.getNum("layerId"));
    if (const auto* c = jm.find("color"); c && c->arr.size() == 3)
      m.color = {c->arr[0].num, c->arr[1].num, c->arr[2].num};
    const auto* pts = jm.find("points");
    if (!pts || pts->type != detail::Json::Type::Arr) {
      if (error) *error = "measurement missing points";
    return false;
    }
    for (const auto& jp : pts->arr) {
      if (jp.arr.size() != 3) { if (error) *error = "point must be [x,y,z]";
    return false; }
      m.points.push_back({jp.arr[0].num, jp.arr[1].num, jp.arr[2].num});
    }
    std::string e;
    if (!tmp.add(std::move(m), &e)) { if (error) *error = e; return false; }
  }
  *this = std::move(tmp);
  return true;
}

// ------------------------------------------------------------ tape measure
void TapeMeasure::begin(MeasureKind kind) {
  state_ = TapeState::Placing; kind_ = kind; pts_.clear(); redo_.clear();
}
bool TapeMeasure::addPoint(Vec3 p) {
  if (state_ != TapeState::Placing || !finite(p)) return false;
  if (!pts_.empty() && (p - pts_.back()).length() < 1e-9) return false; // duplicate click
  pts_.push_back(p); redo_.clear();
  return true;
}
bool TapeMeasure::undoPoint() {
  if (pts_.empty()) return false;
  redo_.push_back(pts_.back()); pts_.pop_back(); return true;
}
bool TapeMeasure::redoPoint() {
  if (redo_.empty()) return false;
  pts_.push_back(redo_.back()); redo_.pop_back(); return true;
}
void TapeMeasure::cancel() { state_ = TapeState::Idle; pts_.clear(); redo_.clear(); }
bool TapeMeasure::canFinish() const {
  Measurement probe; probe.kind = kind_; probe.points = pts_;
  return state_ == TapeState::Placing && probe.valid();
}
double TapeMeasure::previewValue(Vec3 cursor) const {
  if (pts_.empty()) return 0;
  std::vector<Vec3> pts = pts_;
  if ((cursor - pts.back()).length() > 1e-9) pts.push_back(cursor);
  Measurement probe; probe.kind = kind_; probe.points = pts;
  if (!probe.valid()) return pts.size() >= 2 ? measurePolyline(pts).totalM : 0;
  probe.refresh();
  return probe.primaryValue;
}
std::optional<Measurement> TapeMeasure::finish(std::string label) {
  if (!canFinish()) return std::nullopt;
  Measurement m; m.kind = kind_; m.points = pts_; m.label = std::move(label);
  m.closed = kind_ == MeasureKind::Area;
  m.refresh();
  cancel();
  return m;
}

// ------------------------------------------------- dimension annotations
DimensionAnnotation dimensionAnnotation(Vec2 a, Vec2 b, int side, const DimensionStyle& st) {
  DimensionAnnotation d;
  Vec2 dir = b - a;
  d.lengthM = dir.length();
  Vec2 u = d.lengthM > 1e-12 ? dir * (1.0 / d.lengthM) : Vec2{1, 0};
  Vec2 n{-u.y, u.x};                       // left normal
  double s = side < 0 ? -1.0 : 1.0;
  Vec2 off = n * (s * st.offsetM);
  d.lineA = a + off; d.lineB = b + off;
  d.extA0 = a + n * (s * st.extensionGapM);
  d.extA1 = a + n * (s * (st.offsetM + st.extensionOverrunM));
  d.extB0 = b + n * (s * st.extensionGapM);
  d.extB1 = b + n * (s * (st.offsetM + st.extensionOverrunM));
  d.arrowsOutside = d.lengthM < 2.2 * st.arrowLengthM;
  auto arrow = [&](Vec2 tip, Vec2 toward) {
    Vec2 base = tip + toward * st.arrowLengthM;
    Vec2 perp{-toward.y, toward.x};
    return std::vector<Vec2>{tip, base + perp * (st.arrowWidthM / 2),
                             base - perp * (st.arrowWidthM / 2)};
  };
  if (!d.arrowsOutside) {
    d.arrowA = arrow(d.lineA, u);          // tip at A, body toward B
    d.arrowB = arrow(d.lineB, u * -1.0);
  } else {
    d.arrowA = arrow(d.lineA, u * -1.0);   // flipped outside, pointing in
    d.arrowB = arrow(d.lineB, u);
  }
  d.labelPos = (d.lineA + d.lineB) * 0.5 + n * (s * 0.06);
  double ang = rad2deg(std::atan2(u.y, u.x));
  if (ang > 90) ang -= 180; else if (ang <= -90) ang += 180; // readable, never upside-down
  d.labelAngleDeg = ang;
  d.label = formatLength(d.lengthM, st.unit, st.precision);
  return d;
}
DimensionAnnotation dimensionAnnotation3d(Vec3 a, Vec3 b, OrthoView view, int side,
                                          const DimensionStyle& st) {
  auto d = dimensionAnnotation(stage2::projectOrtho(a, view).screen,
                               stage2::projectOrtho(b, view).screen, side, st);
  return d;
}
ChainDimension chainDimensions(std::vector<double> positionsM, double fixedCoordM,
                               bool horizontal, double minGapM, const DimensionStyle& st) {
  ChainDimension c;
  std::sort(positionsM.begin(), positionsM.end());
  for (double p : positionsM)
    if (c.stationsM.empty() || p - c.stationsM.back() >= minGapM) c.stationsM.push_back(p);
  auto pt = [&](double along) {
    return horizontal ? Vec2{along, fixedCoordM} : Vec2{fixedCoordM, along};
  };
  for (size_t i = 0; i + 1 < c.stationsM.size(); ++i)
    c.bays.push_back(dimensionAnnotation(pt(c.stationsM[i]), pt(c.stationsM[i + 1]), +1, st));
  if (c.stationsM.size() >= 3) {
    DimensionStyle outer = st; outer.offsetM = st.offsetM * 1.9;
    c.overall = dimensionAnnotation(pt(c.stationsM.front()), pt(c.stationsM.back()), +1, outer);
  }
  return c;
}

// --------------------------------------------------- calibration & rulers
ScaleCalibration calibrateScale(Vec2 pxA, Vec2 pxB, double knownMetres) {
  ScaleCalibration c;
  c.referencePx = (pxB - pxA).length();
  c.referenceM = knownMetres;
  if (c.referencePx < 1e-6 || knownMetres <= 0 || !std::isfinite(knownMetres)) return c;
  c.pxPerMetre = c.referencePx / knownMetres;
  c.metresPerPx = knownMetres / c.referencePx;
  c.valid = true;
  return c;
}
double pxToMetres(const ScaleCalibration& c, double px) { return c.valid ? px * c.metresPerPx : 0; }
double metresToPx(const ScaleCalibration& c, double m) { return c.valid ? m * c.pxPerMetre : 0; }

double niceStepM(double pxPerMetre, double minTickPx) {
  if (pxPerMetre <= 0) return 1.0;
  double raw = minTickPx / pxPerMetre;     // metres per min tick spacing
  double pow10 = std::pow(10.0, std::floor(std::log10(raw)));
  for (double mult : {1.0, 2.0, 5.0, 10.0})
    if (mult * pow10 >= raw) return mult * pow10;
  return 10 * pow10;
}
std::vector<RulerTick> rulerTicks(double startM, double endM, double pxPerMetre, LengthUnit unit) {
  std::vector<RulerTick> out;
  if (endM < startM || pxPerMetre <= 0) return out;
  double step = niceStepM(pxPerMetre);
  double minor = step / 5.0;
  bool minorsFit = minor * pxPerMetre >= 9.0;
  double first = std::ceil(startM / minor - 1e-9) * minor;
  for (double p = first; p <= endM + 1e-9; p += minor) {
    double ratio = p / step;
    bool major = std::abs(ratio - std::round(ratio)) < 1e-6;
    if (!major && !minorsFit) continue;
    RulerTick t;
    t.positionM = p; t.positionPx = (p - startM) * pxPerMetre; t.major = major;
    if (major) t.label = formatLength(p, unit, step < 1 ? 2 : (step < 10 ? 1 : 0));
    out.push_back(t);
    if (out.size() > 10000) break;         // pathological zoom guard
  }
  return out;
}
std::vector<GridLine> gridLines(double startM, double endM, double minorStepM, int majorEvery) {
  std::vector<GridLine> out;
  if (minorStepM <= 0 || endM < startM) return out;
  long long first = (long long)std::ceil(startM / minorStepM - 1e-9);
  for (long long i = first;; ++i) {
    double p = double(i) * minorStepM;
    if (p > endM + 1e-9) break;
    out.push_back({p, majorEvery > 0 && ((i % majorEvery) + majorEvery) % majorEvery == 0});
    if (out.size() > 10000) break;
  }
  return out;
}

Vec3 snapMeasurePoint(Vec3 raw, std::optional<Vec3> anchor, OrthoView view,
                      const MeasureSnapSettings& s) {
  Vec2 plane = stage2::projectOrtho(raw, view).screen;
  double depth = stage2::projectOrtho(raw, view).depth;
  Vec2 result = plane;
  bool snapped = false;
  if (s.useAngle && anchor && s.angleStepDeg > 0) {
    Vec2 a = stage2::projectOrtho(*anchor, view).screen;
    Vec2 d = plane - a;
    double len = d.length();
    if (len > 1e-9) {
      double ang = std::atan2(d.y, d.x);
      double step = deg2rad(s.angleStepDeg);
      double snappedAng = std::round(ang / step) * step;
      Vec2 cand{a.x + len * std::cos(snappedAng), a.y + len * std::sin(snappedAng)};
      if ((cand - plane).length() <= s.thresholdM) { result = cand; snapped = true; }
    }
  }
  if (!snapped && s.useGrid && s.gridM > 0) {
    Vec2 cand{std::round(plane.x / s.gridM) * s.gridM,
              std::round(plane.y / s.gridM) * s.gridM};
    if ((cand - plane).length() <= s.thresholdM) result = cand;
  }
  return stage2::unprojectOrtho(result, depth, view);
}

} // namespace lumen::stage3
