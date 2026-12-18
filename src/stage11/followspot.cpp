// LUMEN stage11 — followspot positions. See header. Planning model only.
#include "lumen/stage11/followspot.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace lumen::stage11 {
namespace {
bool fin(double v) { return std::isfinite(v); }
bool fin3(const Vec3& v) { return fin(v.x) && fin(v.y) && fin(v.z); }
std::string csvCell(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string out = "\"";
  for (char c : s) out += (c == '"') ? "\"\"" : std::string(1, c);
  return out + "\"";
}
std::string fmt(const char* f, double v) {
  char buf[64];
  std::snprintf(buf, sizeof buf, f, v);
  return buf;
}
bool ciEq(const std::string& a, const std::string& b) {
  return modules::toLower(a) == modules::toLower(b);
}
bool beamUsable(double angleDeg) { return angleDeg > 0 && angleDeg < 180; }
double wrap180(double deg) {
  while (deg > 180) deg -= 360;
  while (deg <= -180) deg += 360;
  return deg;
}
}  // namespace

const char* toString(SpotKind k) {
  switch (k) {
    case SpotKind::FohBooth: return "FohBooth";
    case SpotKind::TrussSpot: return "TrussSpot";
    case SpotKind::BalconyRail: return "BalconyRail";
    case SpotKind::SideBox: return "SideBox";
    case SpotKind::RearHouse: return "RearHouse";
    case SpotKind::StageWing: return "StageWing";
  }
  return "FohBooth";
}
const char* spotKindNameIt(SpotKind k) {
  switch (k) {
    case SpotKind::FohBooth: return "Cabina FOH";
    case SpotKind::TrussSpot: return "Seguipersona in truss";
    case SpotKind::BalconyRail: return "Balconata (parapetto)";
    case SpotKind::SideBox: return "Palco laterale";
    case SpotKind::RearHouse: return "Fondo sala";
    case SpotKind::StageWing: return "Quinta laterale";
  }
  return "Cabina FOH";
}
std::optional<SpotKind> spotKindFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "fohbooth" || t == "foh booth" || t == "cabina foh" || t == "cabina")
    return SpotKind::FohBooth;
  if (t == "trussspot" || t == "truss spot" || t == "seguipersona in truss" ||
      t == "in truss")
    return SpotKind::TrussSpot;
  if (t == "balconyrail" || t == "balcony rail" || t == "balconata (parapetto)" ||
      t == "balconata")
    return SpotKind::BalconyRail;
  if (t == "sidebox" || t == "side box" || t == "palco laterale")
    return SpotKind::SideBox;
  if (t == "rearhouse" || t == "rear house" || t == "fondo sala")
    return SpotKind::RearHouse;
  if (t == "stagewing" || t == "stage wing" || t == "quinta laterale" ||
      t == "quinta")
    return SpotKind::StageWing;
  return std::nullopt;
}
std::optional<SpotKind> suggestSpotKind(const std::string& label) {
  using modules::containsCi;
  if (containsCi(label, "truss")) return SpotKind::TrussSpot;
  if (containsCi(label, "balconata") || containsCi(label, "balcony") ||
      containsCi(label, "galleria"))
    return SpotKind::BalconyRail;
  if (containsCi(label, "palco") || containsCi(label, "side box") ||
      containsCi(label, "box"))
    return SpotKind::SideBox;
  if (containsCi(label, "fondo sala") || containsCi(label, "rear") ||
      containsCi(label, "fondo"))
    return SpotKind::RearHouse;
  if (containsCi(label, "quinta") || containsCi(label, "wing"))
    return SpotKind::StageWing;
  if (containsCi(label, "cabina") || containsCi(label, "booth") ||
      containsCi(label, "foh") || containsCi(label, "regia") ||
      containsCi(label, "seguipersona") || containsCi(label, "followspot") ||
      containsCi(label, "occhio di bue"))
    return SpotKind::FohBooth;
  return std::nullopt;
}
bool isHouseKind(SpotKind k) {
  return k == SpotKind::FohBooth || k == SpotKind::BalconyRail ||
         k == SpotKind::SideBox || k == SpotKind::RearHouse;
}

bool SpotPosition::finite() const {
  return fin3(position) && fin3(target) && fin(beamAngleDeg) &&
         fin(minBeamAngleDeg) && fin(maxBeamAngleDeg) &&
         fin(desiredPoolDiameterM) && fin(enteredCandela) && fin(referenceLux) &&
         fin(panLimitDeg) && fin(tiltMinDeg) && fin(tiltMaxDeg) &&
         fin(minThrowM) && fin(maxThrowM) && fin(platformWidthM) &&
         fin(platformDepthM) && fin(minPlatformAreaPerOperatorM2);
}
double SpotPosition::platformAreaM2() const {
  return (platformWidthM > 0 && platformDepthM > 0)
             ? platformWidthM * platformDepthM
             : 0;
}

double throwDistanceM(const SpotPosition& s, const Vec3& target) {
  return (target - s.position).length();
}
double throwDistanceM(const SpotPosition& s) {
  return throwDistanceM(s, s.target);
}
double panDeg(const SpotPosition& s, const Vec3& target) {
  const Vec3 d = target - s.position;
  return modules::rad2deg(std::atan2(d.x, -d.z));  // 0 upstage, + stage-left
}
double panDeg(const SpotPosition& s) { return panDeg(s, s.target); }
double tiltDeg(const SpotPosition& s, const Vec3& target) {
  const Vec3 d = target - s.position;
  return modules::rad2deg(std::atan2(d.y, std::hypot(d.x, d.z)));
}
double tiltDeg(const SpotPosition& s) { return tiltDeg(s, s.target); }
double beamDiameterM(const SpotPosition& s, const Vec3& target) {
  if (!beamUsable(s.beamAngleDeg)) return 0;
  return 2 * throwDistanceM(s, target) *
         std::tan(modules::deg2rad(s.beamAngleDeg) / 2);
}
double beamDiameterM(const SpotPosition& s) {
  return beamDiameterM(s, s.target);
}
std::optional<FloorPool> floorPool(const SpotPosition& s) {
  if (!s.finite() || !beamUsable(s.beamAngleDeg)) return std::nullopt;
  const Vec3 d = s.target - s.position;
  if (d.y >= 0 || s.position.y <= 0) return std::nullopt;  // level/rising beam
  const double t = s.position.y / -d.y;  // fraction along pos->target to y=0
  FloorPool p;
  p.center = s.position + d * t;
  p.center.y = 0;
  p.distanceM = (p.center - s.position).length();
  p.minorM = 2 * p.distanceM * std::tan(modules::deg2rad(s.beamAngleDeg) / 2);
  const double depression = -tiltDeg(s);  // positive looking down
  const double sinDep = std::sin(modules::deg2rad(depression));
  p.majorM = sinDep > 1e-9 ? p.minorM / sinDep : p.minorM;
  return p;
}

std::optional<double> requiredBeamAngleDeg(const SpotPosition& s) {
  const double throwM = throwDistanceM(s);
  if (!s.finite() || s.desiredPoolDiameterM <= 0 || throwM <= 0)
    return std::nullopt;
  return 2 * modules::rad2deg(std::atan((s.desiredPoolDiameterM / 2) / throwM));
}
const char* toString(IrisStatus s) {
  switch (s) {
    case IrisStatus::Unknown: return "Unknown";
    case IrisStatus::WithinRange: return "WithinRange";
    case IrisStatus::BelowMin: return "BelowMin";
    case IrisStatus::AboveMax: return "AboveMax";
  }
  return "Unknown";
}
IrisStatus irisStatus(const SpotPosition& s) {
  auto req = requiredBeamAngleDeg(s);
  if (!req || s.minBeamAngleDeg <= 0 || s.maxBeamAngleDeg <= 0 ||
      s.minBeamAngleDeg > s.maxBeamAngleDeg)
    return IrisStatus::Unknown;
  if (*req < s.minBeamAngleDeg) return IrisStatus::BelowMin;
  if (*req > s.maxBeamAngleDeg) return IrisStatus::AboveMax;
  return IrisStatus::WithinRange;
}

std::optional<double> illuminanceLux(const SpotPosition& s) {
  const double throwM = throwDistanceM(s);
  if (!s.finite() || s.enteredCandela <= 0 || throwM <= 0) return std::nullopt;
  return s.enteredCandela / (throwM * throwM);
}
std::optional<double> illuminanceRatio(const SpotPosition& s) {
  auto lux = illuminanceLux(s);
  if (!lux || s.referenceLux <= 0) return std::nullopt;
  return *lux / s.referenceLux;
}

const char* toString(ReachStatus s) {
  switch (s) {
    case ReachStatus::Unknown: return "Unknown";
    case ReachStatus::Reachable: return "Reachable";
    case ReachStatus::OutOfPan: return "OutOfPan";
    case ReachStatus::OutOfTilt: return "OutOfTilt";
  }
  return "Unknown";
}
ReachStatus reachStatus(const SpotPosition& s, const Vec3& target) {
  const bool panKnown = s.panLimitDeg > 0;
  const bool tiltKnown = !(s.tiltMinDeg == 0 && s.tiltMaxDeg == 0);
  if (panKnown && std::abs(panDeg(s, target)) > s.panLimitDeg)
    return ReachStatus::OutOfPan;
  if (tiltKnown) {
    const double t = tiltDeg(s, target);
    if (t < s.tiltMinDeg || t > s.tiltMaxDeg) return ReachStatus::OutOfTilt;
  }
  if (!panKnown || !tiltKnown) return ReachStatus::Unknown;
  return ReachStatus::Reachable;
}
double panSweepDeg(const SpotPosition& s, const Vec3& from, const Vec3& to) {
  return std::abs(wrap180(panDeg(s, to) - panDeg(s, from)));
}
std::optional<double> requiredPanRateDegPerS(const SpotPosition& s,
                                             const Vec3& from, const Vec3& to,
                                             double durationS) {
  if (!fin(durationS) || durationS <= 0) return std::nullopt;
  return panSweepDeg(s, from, to) / durationS;
}
double beamCrossAngleDeg(const SpotPosition& a, const SpotPosition& b,
                         const Vec3& target) {
  const Vec3 da = (target - a.position).normalized();
  const Vec3 db = (target - b.position).normalized();
  if (da.length() == 0 || db.length() == 0) return 0;
  return modules::rad2deg(
      std::acos(modules::clampd(da.dot(db), -1.0, 1.0)));
}
SpotPosition mirrored(const SpotPosition& s) {
  SpotPosition m = s;
  m.position.x = -m.position.x;
  m.target.x = -m.target.x;
  return m;
}
std::string explainSpot(const SpotPosition& s) {
  std::string out = s.name + " (" + toString(s.kind) + ") throw " +
                    fmt("%.2f", throwDistanceM(s)) + " m, pan " +
                    fmt("%.1f", panDeg(s)) + " deg, tilt " + fmt("%.1f", tiltDeg(s)) +
                    " deg, beam " + fmt("%.2f", beamDiameterM(s)) + " m";
  if (auto lux = illuminanceLux(s))
    out += ", " + fmt("%.0f", *lux) + " lux (entered candela)";
  else
    out += ", lux unknown (candela not entered)";
  return out + " [" + kFollowspotDisclaimer + "]";
}

std::vector<SpotDiagnostic> validateSpots(const std::vector<SpotPosition>& spots,
                                          double minSeparationM) {
  std::vector<SpotDiagnostic> out;
  auto add = [&](const char* code, const char* level, const std::string& spot,
                 const std::string& msg) {
    out.push_back({code, level, spot, msg});
  };
  for (size_t i = 0; i < spots.size(); ++i) {
    const SpotPosition& s = spots[i];
    if (!s.finite()) {
      add("non-finite", "error", s.name, "non-finite figure");
      continue;
    }
    if (!beamUsable(s.beamAngleDeg))
      add("beam-angle-unusable", "error", s.name,
          "beam angle must be within 0..180 degrees");
    if (s.minBeamAngleDeg > 0 && s.maxBeamAngleDeg > 0 &&
        s.minBeamAngleDeg > s.maxBeamAngleDeg)
      add("iris-range-inverted", "error", s.name,
          "entered iris minimum exceeds its maximum");
    switch (irisStatus(s)) {
      case IrisStatus::BelowMin:
        add("iris-below-min", "warning", s.name,
            "desired pool needs a tighter beam than the entered iris minimum");
        break;
      case IrisStatus::AboveMax:
        add("iris-above-max", "warning", s.name,
            "desired pool needs a wider beam than the entered iris maximum");
        break;
      case IrisStatus::Unknown:
      case IrisStatus::WithinRange:
        break;
    }
    const double throwM = throwDistanceM(s);
    if (throwM <= 0)
      add("target-at-lens", "error", s.name, "target coincides with the lens");
    if (s.minThrowM > 0 && throwM < s.minThrowM)
      add("throw-too-short", "warning", s.name,
          "throw below the entered planning band");
    if (s.maxThrowM > 0 && throwM > s.maxThrowM)
      add("throw-too-long", "warning", s.name,
          "throw above the entered planning band");
    if (s.target.z > s.position.z)
      add("target-behind-lens", "warning", s.name,
          "target is behind the lens plane (further toward the house)");
    if (isHouseKind(s.kind) && s.position.z <= 0)
      add("house-spot-on-stage", "info", s.name,
          "house position sits on the stage side of the plaster line");
    if (s.operators < 1)
      add("bad-operators", "error", s.name, "operators must be at least 1");
    if (s.minPlatformAreaPerOperatorM2 > 0 && s.operators >= 1) {
      if (s.platformAreaM2() <= 0)
        add("platform-unknown", "info", s.name,
            "platform size not entered; area per operator unknown");
      else if (s.platformAreaM2() / s.operators <
               s.minPlatformAreaPerOperatorM2)
        add("platform-too-small", "warning", s.name,
            "platform area per operator below the entered figure");
    }
    if (s.enteredCandela <= 0)
      add("candela-unknown", "info", s.name,
          "candela not entered; illuminance unknown");
    for (size_t j = i + 1; j < spots.size(); ++j) {
      const SpotPosition& o = spots[j];
      if (ciEq(s.name, o.name))
        add("duplicate-name", "error", s.name, "duplicate spot name (ci)");
      if (minSeparationM > 0 && s.finite() && o.finite() &&
          (s.position - o.position).length() < minSeparationM)
        add("spots-too-close", "warning", s.name,
            "position closer than the entered separation to '" + o.name + "'");
    }
  }
  return out;
}

bool SpotBook::add(SpotPosition s) {
  if (s.name.empty() || !s.finite() || !beamUsable(s.beamAngleDeg) ||
      s.operators < 1)
    return false;
  for (const SpotPosition& q : spots_)
    if (ciEq(q.name, s.name)) return false;
  s.id = nextId_++;
  spots_.push_back(std::move(s));
  return true;
}
bool SpotBook::remove(const std::string& name) {
  for (size_t i = 0; i < spots_.size(); ++i)
    if (ciEq(spots_[i].name, name)) {
      spots_.erase(spots_.begin() + long(i));
      return true;
    }
  return false;
}
const SpotPosition* SpotBook::find(const std::string& name) const {
  for (const SpotPosition& s : spots_)
    if (ciEq(s.name, name)) return &s;
  return nullptr;
}
std::vector<const SpotPosition*> SpotBook::search(const std::string& text) const {
  std::vector<const SpotPosition*> out;
  for (const SpotPosition& s : spots_)
    if (text.empty() || modules::containsCi(s.name, text) ||
        modules::containsCi(toString(s.kind), text) ||
        modules::containsCi(spotKindNameIt(s.kind), text) ||
        modules::containsCi(s.notes, text))
      out.push_back(&s);
  return out;
}
std::vector<const SpotPosition*> SpotBook::byKind(SpotKind k) const {
  std::vector<const SpotPosition*> out;
  for (const SpotPosition& s : spots_)
    if (s.kind == k) out.push_back(&s);
  return out;
}
int SpotBook::totalOperators() const {
  int n = 0;
  for (const SpotPosition& s : spots_) n += s.operators;
  return n;
}
double SpotBook::meanThrowM() const {
  if (spots_.empty()) return 0;
  double t = 0;
  for (const SpotPosition& s : spots_) t += throwDistanceM(s);
  return t / static_cast<double>(spots_.size());
}
int SpotBook::unknownLuxCount() const {
  int n = 0;
  for (const SpotPosition& s : spots_)
    if (!illuminanceLux(s)) ++n;
  return n;
}
namespace {
std::string vecJson(const Vec3& v) {
  using namespace detail;
  return "{\"x\":" + jsonNum(v.x) + ",\"y\":" + jsonNum(v.y) +
         ",\"z\":" + jsonNum(v.z) + "}";
}
Vec3 vecFrom(const detail::Json& j, const char* key, Vec3 dflt) {
  const detail::Json* v = j.find(key);
  if (!v || v->type != detail::Json::Type::Obj) return dflt;
  return {v->getNum("x", dflt.x), v->getNum("y", dflt.y), v->getNum("z", dflt.z)};
}
}  // namespace
std::string SpotBook::toJson() const {
  using namespace detail;
  std::string s = "{\"kind\":\"lumen-stage11-followspot\",\"spots\":[";
  bool first = true;
  for (const SpotPosition& sp : spots_) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":" + jsonStr(sp.name) + ",\"kind\":" + jsonStr(toString(sp.kind)) +
         ",\"position\":" + vecJson(sp.position) +
         ",\"target\":" + vecJson(sp.target) +
         ",\"beamAngleDeg\":" + jsonNum(sp.beamAngleDeg) +
         ",\"minBeamAngleDeg\":" + jsonNum(sp.minBeamAngleDeg) +
         ",\"maxBeamAngleDeg\":" + jsonNum(sp.maxBeamAngleDeg) +
         ",\"desiredPoolDiameterM\":" + jsonNum(sp.desiredPoolDiameterM) +
         ",\"enteredCandela\":" + jsonNum(sp.enteredCandela) +
         ",\"referenceLux\":" + jsonNum(sp.referenceLux) +
         ",\"panLimitDeg\":" + jsonNum(sp.panLimitDeg) +
         ",\"tiltMinDeg\":" + jsonNum(sp.tiltMinDeg) +
         ",\"tiltMaxDeg\":" + jsonNum(sp.tiltMaxDeg) +
         ",\"minThrowM\":" + jsonNum(sp.minThrowM) +
         ",\"maxThrowM\":" + jsonNum(sp.maxThrowM) +
         ",\"platformWidthM\":" + jsonNum(sp.platformWidthM) +
         ",\"platformDepthM\":" + jsonNum(sp.platformDepthM) +
         ",\"minPlatformAreaPerOperatorM2\":" +
         jsonNum(sp.minPlatformAreaPerOperatorM2) +
         ",\"operators\":" + std::to_string(sp.operators) +
         ",\"notes\":" + jsonStr(sp.notes) + "}";
  }
  return s + "]}";
}
bool SpotBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("spots");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing spots array";
    return false;
  }
  SpotBook tmp;
  for (const detail::Json& j : arr->arr) {
    SpotPosition sp;
    sp.name = j.getStr("name");
    auto k = spotKindFromString(j.getStr("kind", "FohBooth"));
    if (!k) {
      if (error) *error = "unknown spot kind";
      return false;
    }
    sp.kind = *k;
    sp.position = vecFrom(j, "position", sp.position);
    sp.target = vecFrom(j, "target", sp.target);
    sp.beamAngleDeg = j.getNum("beamAngleDeg", 10);
    sp.minBeamAngleDeg = j.getNum("minBeamAngleDeg");
    sp.maxBeamAngleDeg = j.getNum("maxBeamAngleDeg");
    sp.desiredPoolDiameterM = j.getNum("desiredPoolDiameterM");
    sp.enteredCandela = j.getNum("enteredCandela");
    sp.referenceLux = j.getNum("referenceLux");
    sp.panLimitDeg = j.getNum("panLimitDeg");
    sp.tiltMinDeg = j.getNum("tiltMinDeg");
    sp.tiltMaxDeg = j.getNum("tiltMaxDeg");
    sp.minThrowM = j.getNum("minThrowM");
    sp.maxThrowM = j.getNum("maxThrowM");
    sp.platformWidthM = j.getNum("platformWidthM");
    sp.platformDepthM = j.getNum("platformDepthM");
    sp.minPlatformAreaPerOperatorM2 = j.getNum("minPlatformAreaPerOperatorM2");
    sp.operators = static_cast<int>(j.getNum("operators", 1));
    sp.notes = j.getStr("notes");
    if (!tmp.add(sp)) {
      if (error) *error = "invalid or duplicate spot";
      return false;
    }
  }
  *this = std::move(tmp);
  return true;
}
std::string SpotBook::scheduleCsv() const {
  std::vector<const SpotPosition*> rows;
  for (const SpotPosition& s : spots_) rows.push_back(&s);
  std::sort(rows.begin(), rows.end(),
            [](const SpotPosition* a, const SpotPosition* b) {
              return modules::toLower(a->name) < modules::toLower(b->name);
            });
  std::string s = std::string(kFollowspotDisclaimer) +
      "\nname,kind,operators,throw_m,pan_deg,tilt_deg,beam_m,pool_major_m,"
      "lux,iris_status\n";
  auto optD = [](std::optional<double> v) {
    return v ? fmt("%.3f", *v) : std::string("unknown");
  };
  for (const SpotPosition* sp : rows) {
    auto pool = floorPool(*sp);
    s += csvCell(sp->name) + "," + toString(sp->kind) + "," +
         std::to_string(sp->operators) + "," + fmt("%.3f", throwDistanceM(*sp)) +
         "," + fmt("%.2f", panDeg(*sp)) + "," + fmt("%.2f", tiltDeg(*sp)) + "," +
         fmt("%.3f", beamDiameterM(*sp)) + "," +
         (pool ? fmt("%.3f", pool->majorM) : std::string("unknown")) + "," +
         optD(illuminanceLux(*sp)) + "," + toString(irisStatus(*sp)) + "\n";
  }
  return s;
}

}  // namespace lumen::stage11
