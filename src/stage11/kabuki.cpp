// LUMEN stage11 — kabuki / drop reveals. See header. Planning model only.
#include "lumen/stage11/kabuki.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace lumen::stage11 {
namespace {
bool fin(double v) { return std::isfinite(v); }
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
}  // namespace

const char* toString(DropKind k) {
  switch (k) {
    case DropKind::FabricDrop: return "FabricDrop";
    case DropKind::FabricReveal: return "FabricReveal";
    case DropKind::StreamerDrop: return "StreamerDrop";
    case DropKind::ConfettiDrop: return "ConfettiDrop";
    case DropKind::BalloonDrop: return "BalloonDrop";
    case DropKind::NetDrop: return "NetDrop";
  }
  return "FabricDrop";
}
const char* dropKindNameIt(DropKind k) {
  switch (k) {
    case DropKind::FabricDrop: return "Caduta telo (kabuki)";
    case DropKind::FabricReveal: return "Rivelazione telo";
    case DropKind::StreamerDrop: return "Caduta stelle filanti";
    case DropKind::ConfettiDrop: return "Caduta coriandoli";
    case DropKind::BalloonDrop: return "Caduta palloncini";
    case DropKind::NetDrop: return "Caduta rete";
  }
  return "Caduta telo (kabuki)";
}
std::optional<DropKind> dropKindFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "fabricdrop" || t == "fabric drop" || t == "caduta telo (kabuki)" ||
      t == "caduta telo" || t == "kabuki")
    return DropKind::FabricDrop;
  if (t == "fabricreveal" || t == "fabric reveal" || t == "rivelazione telo")
    return DropKind::FabricReveal;
  if (t == "streamerdrop" || t == "streamer drop" ||
      t == "caduta stelle filanti" || t == "stelle filanti")
    return DropKind::StreamerDrop;
  if (t == "confettidrop" || t == "confetti drop" || t == "caduta coriandoli" ||
      t == "coriandoli")
    return DropKind::ConfettiDrop;
  if (t == "balloondrop" || t == "balloon drop" || t == "caduta palloncini" ||
      t == "palloncini")
    return DropKind::BalloonDrop;
  if (t == "netdrop" || t == "net drop" || t == "caduta rete" || t == "rete")
    return DropKind::NetDrop;
  return std::nullopt;
}
std::optional<DropKind> suggestDropKind(const std::string& label) {
  using modules::containsCi;
  if (containsCi(label, "coriandoli") || containsCi(label, "confetti"))
    return DropKind::ConfettiDrop;
  if (containsCi(label, "palloncini") || containsCi(label, "balloon"))
    return DropKind::BalloonDrop;
  if (containsCi(label, "stelle filanti") || containsCi(label, "streamer"))
    return DropKind::StreamerDrop;
  if (containsCi(label, "rete") || containsCi(label, "net drop"))
    return DropKind::NetDrop;
  if (containsCi(label, "rivelazione") || containsCi(label, "reveal"))
    return DropKind::FabricReveal;
  if (containsCi(label, "kabuki") || containsCi(label, "caduta telo") ||
      containsCi(label, "fabric drop") || containsCi(label, "drop"))
    return DropKind::FabricDrop;
  return std::nullopt;
}
bool isFabricKind(DropKind k) {
  return k == DropKind::FabricDrop || k == DropKind::FabricReveal ||
         k == DropKind::NetDrop;
}
bool hasFreeFallEstimate(DropKind k) { return isFabricKind(k); }

bool DropUnit::finite() const {
  return fin(centerXM) && fin(centerZM) && fin(yawDeg) && fin(widthM) &&
         fin(dropHeightM) && fin(trimHeightM) && fin(fullnessFactor) &&
         fin(fabricMassKgPerM2) && fin(payloadMassKg) && fin(pinSpacingM) &&
         fin(pinCapacityKg) && fin(staggerMsPerPin) &&
         fin(maxReleaseSpreadMs) && fin(endAllowanceM) && fin(spreadDepthM);
}
double DropUnit::fabricAreaM2() const {
  if (!isFabricKind(kind) || widthM <= 0 || dropHeightM <= 0) return 0;
  return widthM * dropHeightM * std::max(fullnessFactor, 0.0);
}
double DropUnit::clearanceBelowM() const { return trimHeightM - dropHeightM; }
double DropUnit::barLengthM() const {
  return widthM > 0 ? widthM + 2 * std::max(endAllowanceM, 0.0) : 0;
}

std::optional<int> pinCount(const DropUnit& d) {
  if (!d.finite() || d.widthM <= 0 || d.pinSpacingM <= 0) return std::nullopt;
  const int bays =
      static_cast<int>(std::ceil(d.widthM / d.pinSpacingM - 1e-9));
  return std::max(bays, 1) + 1;
}
std::optional<double> actualPinSpacingM(const DropUnit& d) {
  auto n = pinCount(d);
  if (!n || *n < 2) return std::nullopt;
  return d.widthM / (*n - 1);
}
std::vector<Vec3> pinPositions(const DropUnit& d) {
  std::vector<Vec3> out;
  auto n = pinCount(d);
  if (!n) return out;
  const double r = modules::deg2rad(d.yawDeg);
  const Vec3 axis{std::cos(r), 0, -std::sin(r)};  // stage-right -> stage-left
  const Vec3 start = Vec3{d.centerXM, d.trimHeightM, d.centerZM} -
                     axis * (d.widthM / 2);
  const double step = *n > 1 ? d.widthM / (*n - 1) : 0;
  for (int i = 0; i < *n; ++i) out.push_back(start + axis * (i * step));
  return out;
}

std::optional<double> suspendedMassKg(const DropUnit& d) {
  if (!d.finite()) return std::nullopt;
  if (isFabricKind(d.kind)) {
    if (d.fabricMassKgPerM2 <= 0 || d.fabricAreaM2() <= 0) return std::nullopt;
    return d.fabricAreaM2() * d.fabricMassKgPerM2;
  }
  if (d.payloadMassKg <= 0) return std::nullopt;
  return d.payloadMassKg;
}
std::optional<double> perPinLoadKg(const DropUnit& d) {
  auto m = suspendedMassKg(d);
  auto n = pinCount(d);
  if (!m || !n || *n < 1) return std::nullopt;
  return *m / *n;
}
const char* toString(PinLoadStatus s) {
  switch (s) {
    case PinLoadStatus::Unknown: return "Unknown";
    case PinLoadStatus::WithinEnteredCapacity: return "WithinEnteredCapacity";
    case PinLoadStatus::OverEnteredCapacity: return "OverEnteredCapacity";
  }
  return "Unknown";
}
PinLoadStatus pinLoadStatus(const DropUnit& d) {
  auto load = perPinLoadKg(d);
  if (!load || d.pinCapacityKg <= 0) return PinLoadStatus::Unknown;
  return *load <= d.pinCapacityKg ? PinLoadStatus::WithinEnteredCapacity
                                  : PinLoadStatus::OverEnteredCapacity;
}

std::optional<double> fallTimeS(const DropUnit& d) {
  if (!hasFreeFallEstimate(d.kind) || !d.finite() || d.dropHeightM <= 0)
    return std::nullopt;
  return std::sqrt(2 * d.dropHeightM / kGravityMps2);
}
std::optional<double> impactSpeedMps(const DropUnit& d) {
  if (!hasFreeFallEstimate(d.kind) || !d.finite() || d.dropHeightM <= 0)
    return std::nullopt;
  return std::sqrt(2 * kGravityMps2 * d.dropHeightM);
}
std::optional<double> releaseSpreadMs(const DropUnit& d) {
  auto n = pinCount(d);
  if (!n) return std::nullopt;
  return (*n - 1) * std::max(d.staggerMsPerPin, 0.0);
}
std::optional<double> totalRevealTimeS(const DropUnit& d) {
  auto spread = releaseSpreadMs(d);
  auto fall = fallTimeS(d);
  if (!spread || !fall) return std::nullopt;
  return *spread / 1000.0 + *fall;
}

std::optional<double> landingAreaM2(const DropUnit& d) {
  if (!d.finite() || d.widthM <= 0 || d.spreadDepthM <= 0) return std::nullopt;
  return d.widthM * d.spreadDepthM;
}
std::optional<double> landingDensityKgPerM2(const DropUnit& d) {
  auto area = landingAreaM2(d);
  if (!area || d.payloadMassKg <= 0) return std::nullopt;
  return d.payloadMassKg / *area;
}
std::string explainDrop(const DropUnit& d) {
  std::string s = d.name + " (" + toString(d.kind) + ") " + fmt("%.2f", d.widthM) +
                  " m wide at trim " + fmt("%.2f", d.trimHeightM) + " m";
  if (auto n = pinCount(d)) s += ", " + std::to_string(*n) + " pins";
  else s += ", pin count unknown (spacing not entered)";
  if (auto m = suspendedMassKg(d)) s += ", suspended " + fmt("%.1f", *m) + " kg (entered)";
  else s += ", suspended mass unknown";
  if (auto t = fallTimeS(d))
    s += ", free-fall bound " + fmt("%.2f", *t) + " s (drag makes it slower)";
  return s + " [" + kKabukiDisclaimer + "]";
}

std::vector<DropDiagnostic> validateDrops(const std::vector<DropUnit>& drops) {
  std::vector<DropDiagnostic> out;
  auto add = [&](const char* code, const char* level, const std::string& drop,
                 const std::string& msg) {
    out.push_back({code, level, drop, msg});
  };
  for (size_t i = 0; i < drops.size(); ++i) {
    const DropUnit& d = drops[i];
    if (!d.finite()) {
      add("non-finite", "error", d.name, "non-finite figure");
      continue;
    }
    if (d.widthM <= 0 || d.dropHeightM <= 0 || d.trimHeightM <= 0)
      add("bad-size", "error", d.name, "width/drop height/trim must be positive");
    if (d.pinSpacingM <= 0)
      add("pin-spacing-unknown", "warning", d.name,
          "pin spacing not entered; pin count unknown");
    if (isFabricKind(d.kind)) {
      if (d.clearanceBelowM() < 0)
        add("fabric-pools", "warning", d.name,
            "trim is below drop height; fabric pools on the floor");
      if (d.fullnessFactor < 1)
        add("fullness-below-one", "warning", d.name,
            "entered fullness below 1 shrinks the fabric area");
      if (d.fabricMassKgPerM2 <= 0)
        add("fabric-mass-unknown", "info", d.name,
            "fabric areal density not entered; mass unknown");
    } else if (d.payloadMassKg <= 0) {
      add("payload-mass-unknown", "info", d.name,
          "payload mass not entered; suspended mass unknown");
    }
    switch (pinLoadStatus(d)) {
      case PinLoadStatus::OverEnteredCapacity:
        add("pin-over-capacity", "error", d.name,
            "even-share per-pin load exceeds the entered pin capacity");
        break;
      case PinLoadStatus::Unknown:
        if (d.pinCapacityKg <= 0)
          add("pin-capacity-unknown", "info", d.name,
              "pin capacity not entered; per-pin status unknown");
        break;
      case PinLoadStatus::WithinEnteredCapacity:
        break;
    }
    if (d.maxReleaseSpreadMs > 0)
      if (auto spread = releaseSpreadMs(d); spread && *spread > d.maxReleaseSpreadMs)
        add("release-spread-too-wide", "warning", d.name,
            "release stagger spread exceeds the entered planning maximum");
    if (d.staggerMsPerPin < 0)
      add("stagger-negative", "error", d.name, "release stagger must be >= 0");
    if (d.centerZM > 0)
      add("bar-downstage-of-plaster", "info", d.name,
          "bar is downstage of the plaster line (z>0)");
    if (!isFabricKind(d.kind) && d.spreadDepthM > 0 &&
        d.centerZM + d.spreadDepthM / 2 > 0)
      add("payload-over-plaster-line", "warning", d.name,
          "payload landing zone reaches downstage of the plaster line");
    for (size_t j = i + 1; j < drops.size(); ++j) {
      const DropUnit& o = drops[j];
      if (ciEq(d.name, o.name))
        add("duplicate-name", "error", d.name, "duplicate drop name (ci)");
      // Landing-zone overlap in plan (axis-aligned approximation; yaw is
      // authoring geometry and is not folded into this check).
      if (d.spreadDepthM > 0 && o.spreadDepthM > 0 && d.widthM > 0 &&
          o.widthM > 0) {
        const double dx = std::abs(d.centerXM - o.centerXM);
        const double dz = std::abs(d.centerZM - o.centerZM);
        if (dx < (d.widthM + o.widthM) / 2 &&
            dz < (d.spreadDepthM + o.spreadDepthM) / 2)
          add("landing-zone-overlap", "warning", d.name,
              "landing zone overlaps drop '" + o.name + "'");
      }
    }
  }
  return out;
}

bool DropBook::add(DropUnit d) {
  if (d.name.empty() || !d.finite() || d.widthM <= 0 || d.dropHeightM <= 0 ||
      d.trimHeightM <= 0)
    return false;
  for (const DropUnit& q : drops_)
    if (ciEq(q.name, d.name)) return false;
  d.id = nextId_++;
  drops_.push_back(std::move(d));
  return true;
}
bool DropBook::remove(const std::string& name) {
  for (size_t i = 0; i < drops_.size(); ++i)
    if (ciEq(drops_[i].name, name)) {
      drops_.erase(drops_.begin() + long(i));
      return true;
    }
  return false;
}
const DropUnit* DropBook::find(const std::string& name) const {
  for (const DropUnit& d : drops_)
    if (ciEq(d.name, name)) return &d;
  return nullptr;
}
std::vector<const DropUnit*> DropBook::search(const std::string& text) const {
  std::vector<const DropUnit*> out;
  for (const DropUnit& d : drops_)
    if (text.empty() || modules::containsCi(d.name, text) ||
        modules::containsCi(toString(d.kind), text) ||
        modules::containsCi(dropKindNameIt(d.kind), text) ||
        modules::containsCi(d.notes, text))
      out.push_back(&d);
  return out;
}
std::vector<const DropUnit*> DropBook::byKind(DropKind k) const {
  std::vector<const DropUnit*> out;
  for (const DropUnit& d : drops_)
    if (d.kind == k) out.push_back(&d);
  return out;
}
double DropBook::totalFabricAreaM2() const {
  double t = 0;
  for (const DropUnit& d : drops_) t += d.fabricAreaM2();
  return t;
}
double DropBook::knownSuspendedMassKg() const {
  double t = 0;
  for (const DropUnit& d : drops_)
    if (auto v = suspendedMassKg(d)) t += *v;
  return t;
}
int DropBook::unknownMassCount() const {
  int n = 0;
  for (const DropUnit& d : drops_)
    if (!suspendedMassKg(d)) ++n;
  return n;
}
int DropBook::knownPinCount() const {
  int n = 0;
  for (const DropUnit& d : drops_)
    if (auto v = pinCount(d)) n += *v;
  return n;
}
int DropBook::unknownPinCount() const {
  int n = 0;
  for (const DropUnit& d : drops_)
    if (!pinCount(d)) ++n;
  return n;
}
std::string DropBook::toJson() const {
  using namespace detail;
  std::string s = "{\"kind\":\"lumen-stage11-kabuki\",\"drops\":[";
  bool first = true;
  for (const DropUnit& d : drops_) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":" + jsonStr(d.name) + ",\"kind\":" + jsonStr(toString(d.kind)) +
         ",\"centerXM\":" + jsonNum(d.centerXM) +
         ",\"centerZM\":" + jsonNum(d.centerZM) +
         ",\"yawDeg\":" + jsonNum(d.yawDeg) +
         ",\"widthM\":" + jsonNum(d.widthM) +
         ",\"dropHeightM\":" + jsonNum(d.dropHeightM) +
         ",\"trimHeightM\":" + jsonNum(d.trimHeightM) +
         ",\"fullnessFactor\":" + jsonNum(d.fullnessFactor) +
         ",\"fabricMassKgPerM2\":" + jsonNum(d.fabricMassKgPerM2) +
         ",\"payloadMassKg\":" + jsonNum(d.payloadMassKg) +
         ",\"pinSpacingM\":" + jsonNum(d.pinSpacingM) +
         ",\"pinCapacityKg\":" + jsonNum(d.pinCapacityKg) +
         ",\"staggerMsPerPin\":" + jsonNum(d.staggerMsPerPin) +
         ",\"maxReleaseSpreadMs\":" + jsonNum(d.maxReleaseSpreadMs) +
         ",\"endAllowanceM\":" + jsonNum(d.endAllowanceM) +
         ",\"spreadDepthM\":" + jsonNum(d.spreadDepthM) +
         ",\"notes\":" + jsonStr(d.notes) + "}";
  }
  return s + "]}";
}
bool DropBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("drops");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing drops array";
    return false;
  }
  DropBook tmp;
  for (const detail::Json& j : arr->arr) {
    DropUnit d;
    d.name = j.getStr("name");
    auto k = dropKindFromString(j.getStr("kind", "FabricDrop"));
    if (!k) {
      if (error) *error = "unknown drop kind";
      return false;
    }
    d.kind = *k;
    d.centerXM = j.getNum("centerXM");
    d.centerZM = j.getNum("centerZM", -4);
    d.yawDeg = j.getNum("yawDeg");
    d.widthM = j.getNum("widthM");
    d.dropHeightM = j.getNum("dropHeightM");
    d.trimHeightM = j.getNum("trimHeightM");
    d.fullnessFactor = j.getNum("fullnessFactor", 1);
    d.fabricMassKgPerM2 = j.getNum("fabricMassKgPerM2");
    d.payloadMassKg = j.getNum("payloadMassKg");
    d.pinSpacingM = j.getNum("pinSpacingM");
    d.pinCapacityKg = j.getNum("pinCapacityKg");
    d.staggerMsPerPin = j.getNum("staggerMsPerPin");
    d.maxReleaseSpreadMs = j.getNum("maxReleaseSpreadMs");
    d.endAllowanceM = j.getNum("endAllowanceM", 0.25);
    d.spreadDepthM = j.getNum("spreadDepthM");
    d.notes = j.getStr("notes");
    if (!tmp.add(d)) {
      if (error) *error = "invalid or duplicate drop";
      return false;
    }
  }
  *this = std::move(tmp);
  return true;
}
std::string DropBook::scheduleCsv() const {
  std::vector<const DropUnit*> rows;
  for (const DropUnit& d : drops_) rows.push_back(&d);
  std::sort(rows.begin(), rows.end(), [](const DropUnit* a, const DropUnit* b) {
    return modules::toLower(a->name) < modules::toLower(b->name);
  });
  std::string s = std::string(kKabukiDisclaimer) +
      "\nname,kind,width_m,trim_m,bar_m,pins,pin_spacing_m,suspended_kg,"
      "per_pin_kg,pin_status,fall_time_s,release_spread_ms\n";
  auto optD = [](std::optional<double> v) {
    return v ? fmt("%.3f", *v) : std::string("unknown");
  };
  auto optI = [](std::optional<int> v) {
    return v ? std::to_string(*v) : std::string("unknown");
  };
  for (const DropUnit* d : rows) {
    s += csvCell(d->name) + "," + toString(d->kind) + "," + fmt("%.3f", d->widthM) +
         "," + fmt("%.3f", d->trimHeightM) + "," + fmt("%.3f", d->barLengthM()) +
         "," + optI(pinCount(*d)) + "," + optD(actualPinSpacingM(*d)) + "," +
         optD(suspendedMassKg(*d)) + "," + optD(perPinLoadKg(*d)) + "," +
         toString(pinLoadStatus(*d)) + "," + optD(fallTimeS(*d)) + "," +
         optD(releaseSpreadMs(*d)) + "\n";
  }
  return s;
}

}  // namespace lumen::stage11
