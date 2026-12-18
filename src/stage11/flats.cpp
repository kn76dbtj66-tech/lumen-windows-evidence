// LUMEN stage11 — scenic flats. See header. Planning model only.
#include "lumen/stage11/flats.hpp"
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
// 2D segment helpers (plan x/z) for the overlap check.
struct Pt { double x, z; };
Pt pt(const Vec3& v) { return {v.x, v.z}; }
double cross(Pt a, Pt b, Pt c) {  // (b-a) x (c-a)
  return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
}
// True when the centre-lines cross at a point interior to both, or overlap
// collinearly over a length. Touching at endpoints (a joined corner) and
// a T-join endpoint-on-interior are legitimate scenic joins, not overlaps.
bool planOverlap(Pt a1, Pt a2, Pt b1, Pt b2) {
  const double d1 = cross(b1, b2, a1), d2 = cross(b1, b2, a2);
  const double d3 = cross(a1, a2, b1), d4 = cross(a1, a2, b2);
  const double eps = 1e-9;
  if (((d1 > eps && d2 < -eps) || (d1 < -eps && d2 > eps)) &&
      ((d3 > eps && d4 < -eps) || (d3 < -eps && d4 > eps)))
    return true;  // proper interior crossing
  if (std::abs(d1) <= eps && std::abs(d2) <= eps) {  // collinear
    // Project on the dominant axis; overlap length beyond a shared point?
    const bool useX = std::abs(a2.x - a1.x) >= std::abs(a2.z - a1.z);
    auto proj = [&](Pt p) { return useX ? p.x : p.z; };
    const double lo = std::max(std::min(proj(a1), proj(a2)),
                               std::min(proj(b1), proj(b2)));
    const double hi = std::min(std::max(proj(a1), proj(a2)),
                               std::max(proj(b1), proj(b2)));
    return hi - lo > 1e-9;
  }
  return false;
}
}  // namespace

const char* toString(FlatKind k) {
  switch (k) {
    case FlatKind::SoftFlat: return "SoftFlat";
    case FlatKind::HardFlat: return "HardFlat";
    case FlatKind::DoorFlat: return "DoorFlat";
    case FlatKind::WindowFlat: return "WindowFlat";
    case FlatKind::BookFlat: return "BookFlat";
    case FlatKind::ProfileFlat: return "ProfileFlat";
  }
  return "SoftFlat";
}
const char* flatKindNameIt(FlatKind k) {
  switch (k) {
    case FlatKind::SoftFlat: return "Quinta morbida (tela)";
    case FlatKind::HardFlat: return "Quinta rigida (compensato)";
    case FlatKind::DoorFlat: return "Quinta con porta";
    case FlatKind::WindowFlat: return "Quinta con finestra";
    case FlatKind::BookFlat: return "Quinta a libro";
    case FlatKind::ProfileFlat: return "Sagoma (profilo)";
  }
  return "Quinta morbida (tela)";
}
std::optional<FlatKind> flatKindFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "softflat" || t == "soft flat" || t == "quinta morbida (tela)" ||
      t == "quinta morbida" || t == "tela")
    return FlatKind::SoftFlat;
  if (t == "hardflat" || t == "hard flat" || t == "quinta rigida (compensato)" ||
      t == "quinta rigida" || t == "compensato")
    return FlatKind::HardFlat;
  if (t == "doorflat" || t == "door flat" || t == "quinta con porta" || t == "porta")
    return FlatKind::DoorFlat;
  if (t == "windowflat" || t == "window flat" || t == "quinta con finestra" ||
      t == "finestra")
    return FlatKind::WindowFlat;
  if (t == "bookflat" || t == "book flat" || t == "quinta a libro" || t == "a libro")
    return FlatKind::BookFlat;
  if (t == "profileflat" || t == "profile flat" || t == "sagoma (profilo)" ||
      t == "sagoma" || t == "profilo")
    return FlatKind::ProfileFlat;
  return std::nullopt;
}
std::optional<FlatKind> suggestFlatKind(const std::string& label) {
  using modules::containsCi;
  if (containsCi(label, "porta") || containsCi(label, "door"))
    return FlatKind::DoorFlat;
  if (containsCi(label, "finestra") || containsCi(label, "window"))
    return FlatKind::WindowFlat;
  if (containsCi(label, "a libro") || containsCi(label, "book flat") ||
      containsCi(label, "hinged"))
    return FlatKind::BookFlat;
  if (containsCi(label, "sagoma") || containsCi(label, "profile") ||
      containsCi(label, "cutout") || containsCi(label, "cut-out"))
    return FlatKind::ProfileFlat;
  if (containsCi(label, "compensato") || containsCi(label, "plywood") ||
      containsCi(label, "hard flat") || containsCi(label, "hollywood") ||
      containsCi(label, "rigida"))
    return FlatKind::HardFlat;
  if (containsCi(label, "tela") || containsCi(label, "canvas") ||
      containsCi(label, "soft flat") || containsCi(label, "broadway") ||
      containsCi(label, "quinta") || containsCi(label, "flat"))
    return FlatKind::SoftFlat;
  return std::nullopt;
}
bool hasOpening(FlatKind k) {
  return k == FlatKind::DoorFlat || k == FlatKind::WindowFlat;
}

bool FlatUnit::finite() const {
  return fin(centerXM) && fin(centerZM) && fin(yawDeg) && fin(widthM) &&
         fin(heightM) && fin(frameDepthM) && fin(timberWidthM) &&
         fin(toggleSpacingM) && fin(openingWidthM) && fin(openingHeightM) &&
         fin(profileFillPercent) && fin(wastePercent) && fin(sheetWidthM) &&
         fin(sheetHeightM) && fin(canvasRollWidthM) && fin(timberMassKgPerM) &&
         fin(facingMassKgPerM2) && fin(braceAttachHeightM) &&
         fin(braceFootDistanceM) && fin(braceLateralOffsetM) &&
         fin(maxBraceAngleDeg) && fin(stackGapM);
}
double FlatUnit::grossAreaM2() const {
  return (widthM > 0 && heightM > 0) ? widthM * heightM : 0;
}
double FlatUnit::openingAreaM2() const {
  return (openingWidthM > 0 && openingHeightM > 0)
             ? openingWidthM * openingHeightM
             : 0;
}
double FlatUnit::facingAreaM2() const {
  double a = grossAreaM2() - openingAreaM2();
  if (a < 0) a = 0;
  if (kind == FlatKind::ProfileFlat)
    a *= modules::clampd(profileFillPercent, 0, 100) / 100.0;
  return a;
}
Vec3 FlatUnit::widthAxis() const {
  const double r = modules::deg2rad(yawDeg);
  return {std::cos(r), 0, -std::sin(r)};
}
Vec3 FlatUnit::faceNormal() const {
  const double r = modules::deg2rad(yawDeg);
  return {std::sin(r), 0, std::cos(r)};
}
std::pair<Vec3, Vec3> FlatUnit::planEndpoints() const {
  const Vec3 c{centerXM, 0, centerZM};
  const Vec3 half = widthAxis() * (widthM / 2);
  return {c - half, c + half};  // {stage-right, stage-left} at yaw 0
}
modules::Aabb FlatUnit::bounds() const {
  modules::Aabb b;
  if (!finite() || widthM <= 0 || heightM <= 0) return b;
  const auto [e1, e2] = planEndpoints();
  const Vec3 n = faceNormal() * (std::max(frameDepthM, 0.0) / 2);
  for (const Vec3& e : {e1, e2})
    for (const Vec3& s : {e + n, e - n}) {
      b.expand(Vec3{s.x, 0, s.z});
      b.expand(Vec3{s.x, heightM, s.z});
    }
  return b;
}

double innerWidthM(const FlatUnit& f) {
  const double w = f.widthM - 2 * f.timberWidthM;
  return w > 0 ? w : 0;
}
double innerHeightM(const FlatUnit& f) {
  const double h = f.heightM - 2 * f.timberWidthM;
  return h > 0 ? h : 0;
}
std::optional<int> toggleCount(const FlatUnit& f) {
  if (!f.finite() || f.heightM <= 0 || f.toggleSpacingM <= 0) return std::nullopt;
  const int bays = static_cast<int>(std::ceil(f.heightM / f.toggleSpacingM - 1e-9));
  return std::max(bays - 1, 0);
}
std::vector<CutPiece> cutList(const FlatUnit& f) {
  std::vector<CutPiece> out;
  if (!f.finite() || f.widthM <= 0 || f.heightM <= 0) return out;
  out.push_back({"stile", 2, f.heightM});
  out.push_back({"rail", 2, innerWidthM(f)});
  if (auto t = toggleCount(f); t && *t > 0)
    out.push_back({"toggle", *t, innerWidthM(f)});
  if (f.diagonalBrace)
    out.push_back({"diagonal", 1,
                   std::hypot(innerWidthM(f), innerHeightM(f))});
  return out;
}
std::optional<double> timberLengthM(const FlatUnit& f) {
  if (!toggleCount(f)) return std::nullopt;
  double total = 0;
  for (const CutPiece& p : cutList(f)) total += p.count * p.lengthM;
  return total;
}

double facingMaterialAreaM2(const FlatUnit& f) {
  const double waste = std::max(f.wastePercent, 0.0);
  return f.facingAreaM2() * (1 + waste / 100.0);
}
std::optional<int> facingSheetsNeeded(const FlatUnit& f) {
  if (!f.finite() || f.sheetWidthM <= 0 || f.sheetHeightM <= 0)
    return std::nullopt;
  const double sheet = f.sheetWidthM * f.sheetHeightM;
  return static_cast<int>(std::ceil(facingMaterialAreaM2(f) / sheet - 1e-9));
}
std::optional<double> canvasLinearM(const FlatUnit& f) {
  if (!f.finite() || f.canvasRollWidthM <= 0 || f.widthM <= 0 || f.heightM <= 0)
    return std::nullopt;
  const int strips =
      static_cast<int>(std::ceil(f.widthM / f.canvasRollWidthM - 1e-9));
  const double waste = std::max(f.wastePercent, 0.0);
  return strips * f.heightM * (1 + waste / 100.0);
}
std::optional<double> flatMassKg(const FlatUnit& f) {
  auto timber = timberLengthM(f);
  if (!timber || f.timberMassKgPerM <= 0 || f.facingMassKgPerM2 <= 0)
    return std::nullopt;
  return *timber * f.timberMassKgPerM + f.facingAreaM2() * f.facingMassKgPerM2;
}

double braceLengthM(const FlatUnit& f) {
  if (f.braceAttachHeightM <= 0 || f.braceFootDistanceM <= 0) return 0;
  return std::hypot(f.braceAttachHeightM, f.braceFootDistanceM);
}
double braceAngleDeg(const FlatUnit& f) {
  if (f.braceAttachHeightM <= 0 || f.braceFootDistanceM <= 0) return 0;
  return modules::rad2deg(std::atan2(f.braceAttachHeightM, f.braceFootDistanceM));
}
Vec3 braceFoot(const FlatUnit& f) {
  Vec3 foot{f.centerXM, 0, f.centerZM};
  foot = foot + f.widthAxis() * f.braceLateralOffsetM;
  foot = foot - f.faceNormal() * f.braceFootDistanceM;  // behind the face
  return foot;
}
std::optional<double> requiredBraceFootDistanceM(const FlatUnit& f) {
  if (!f.finite() || f.maxBraceAngleDeg <= 0 || f.maxBraceAngleDeg >= 90 ||
      f.braceAttachHeightM <= 0)
    return std::nullopt;
  return f.braceAttachHeightM /
         std::tan(modules::deg2rad(f.maxBraceAngleDeg));
}
double stackDepthM(const FlatUnit& f) {
  if (f.quantity < 1 || f.frameDepthM < 0) return 0;
  return f.quantity * f.frameDepthM +
         (f.quantity - 1) * std::max(f.stackGapM, 0.0);
}
double storageAreaM2(const FlatUnit& f) {
  return (f.widthM > 0) ? f.widthM * stackDepthM(f) : 0;
}
std::string explainFlat(const FlatUnit& f) {
  std::string s = f.name + " (" + toString(f.kind) + ") " + fmt("%.2f", f.widthM) +
                  "x" + fmt("%.2f", f.heightM) + " m, facing " +
                  fmt("%.2f", f.facingAreaM2()) + " m2, brace " +
                  fmt("%.2f", braceLengthM(f)) + " m at " +
                  fmt("%.1f", braceAngleDeg(f)) + " deg";
  if (auto m = flatMassKg(f)) s += ", mass " + fmt("%.1f", *m) + " kg (entered)";
  else s += ", mass unknown (figures not entered)";
  return s + " [" + kFlatDisclaimer + "]";
}

std::vector<FlatDiagnostic> validateFlats(const std::vector<FlatUnit>& flats) {
  std::vector<FlatDiagnostic> out;
  auto add = [&](const char* code, const char* level, const std::string& flat,
                 const std::string& msg) {
    out.push_back({code, level, flat, msg});
  };
  for (size_t i = 0; i < flats.size(); ++i) {
    const FlatUnit& f = flats[i];
    if (!f.finite()) {
      add("non-finite", "error", f.name, "non-finite figure");
      continue;
    }
    if (f.widthM <= 0 || f.heightM <= 0)
      add("bad-size", "error", f.name, "width/height must be positive");
    if (f.quantity < 1)
      add("bad-quantity", "error", f.name, "quantity must be at least 1");
    if (f.timberWidthM <= 0 || 2 * f.timberWidthM >= f.widthM ||
        2 * f.timberWidthM >= f.heightM)
      add("timber-too-wide", "error", f.name,
          "timber face width leaves no inner frame opening");
    if (f.toggleSpacingM <= 0)
      add("toggle-spacing-unknown", "warning", f.name,
          "toggle spacing not entered; timber length unknown");
    if (hasOpening(f.kind) && f.openingAreaM2() <= 0)
      add("opening-missing", "warning", f.name,
          "door/window flat has no opening size entered");
    if (!hasOpening(f.kind) && f.openingAreaM2() > 0)
      add("opening-unexpected", "warning", f.name,
          "opening entered on a kind that does not carry one");
    if (f.openingWidthM >= f.widthM && f.openingWidthM > 0)
      add("opening-oversized", "error", f.name, "opening is not narrower than the flat");
    if (f.openingHeightM > f.heightM && f.openingHeightM > 0)
      add("opening-oversized", "error", f.name, "opening is taller than the flat");
    if (f.kind == FlatKind::ProfileFlat &&
        (f.profileFillPercent <= 0 || f.profileFillPercent > 100))
      add("profile-fill-out-of-range", "warning", f.name,
          "profile fill % outside 0..100");
    if (f.braceAttachHeightM <= 0 || f.braceFootDistanceM <= 0)
      add("brace-figures-missing", "warning", f.name,
          "brace attach height / foot distance must be positive");
    else if (f.braceAttachHeightM > f.heightM)
      add("brace-attach-above-flat", "error", f.name,
          "brace attaches above the top of the flat");
    if (f.maxBraceAngleDeg > 0 && braceAngleDeg(f) > f.maxBraceAngleDeg)
      add("brace-too-steep", "warning", f.name,
          "brace angle exceeds the entered planning maximum");
    if (std::abs(f.braceLateralOffsetM) > f.widthM / 2)
      add("brace-offset-off-flat", "warning", f.name,
          "brace lateral offset lands beyond the flat edge");
    if (f.wastePercent < 0 || f.wastePercent > 100)
      add("waste-out-of-range", "warning", f.name, "waste % outside 0..100");
    if (f.timberMassKgPerM <= 0 || f.facingMassKgPerM2 <= 0)
      add("mass-figures-missing", "info", f.name,
          "entered mass figures missing; mass unknown");
    auto b = f.bounds();
    if (b.valid && b.max.z > 0)
      add("crosses-plaster-line", "info", f.name,
          "flat extends downstage of the plaster line (z>0)");
    for (size_t j = i + 1; j < flats.size(); ++j) {
      const FlatUnit& o = flats[j];
      if (ciEq(f.name, o.name))
        add("duplicate-name", "error", f.name, "duplicate flat name (ci)");
      if (f.finite() && o.finite() && f.widthM > 0 && o.widthM > 0) {
        const auto [a1, a2] = f.planEndpoints();
        const auto [b1, b2] = o.planEndpoints();
        if (planOverlap(pt(a1), pt(a2), pt(b1), pt(b2)))
          add("flat-overlap", "warning", f.name,
              "plan centre-line overlaps flat '" + o.name + "'");
      }
    }
  }
  return out;
}

bool FlatBook::add(FlatUnit f) {
  if (f.name.empty() || !f.finite() || f.widthM <= 0 || f.heightM <= 0 ||
      f.quantity < 1)
    return false;
  for (const FlatUnit& q : flats_)
    if (ciEq(q.name, f.name)) return false;
  f.id = nextId_++;
  flats_.push_back(std::move(f));
  return true;
}
bool FlatBook::remove(const std::string& name) {
  for (size_t i = 0; i < flats_.size(); ++i)
    if (ciEq(flats_[i].name, name)) {
      flats_.erase(flats_.begin() + long(i));
      return true;
    }
  return false;
}
const FlatUnit* FlatBook::find(const std::string& name) const {
  for (const FlatUnit& f : flats_)
    if (ciEq(f.name, name)) return &f;
  return nullptr;
}
std::vector<const FlatUnit*> FlatBook::search(const std::string& text) const {
  std::vector<const FlatUnit*> out;
  for (const FlatUnit& f : flats_)
    if (text.empty() || modules::containsCi(f.name, text) ||
        modules::containsCi(toString(f.kind), text) ||
        modules::containsCi(flatKindNameIt(f.kind), text) ||
        modules::containsCi(f.notes, text))
      out.push_back(&f);
  return out;
}
std::vector<const FlatUnit*> FlatBook::byKind(FlatKind k) const {
  std::vector<const FlatUnit*> out;
  for (const FlatUnit& f : flats_)
    if (f.kind == k) out.push_back(&f);
  return out;
}
int FlatBook::totalQuantity() const {
  int n = 0;
  for (const FlatUnit& f : flats_) n += f.quantity;
  return n;
}
double FlatBook::totalFacingAreaM2() const {
  double t = 0;
  for (const FlatUnit& f : flats_) t += f.quantity * f.facingAreaM2();
  return t;
}
double FlatBook::knownTimberLengthM() const {
  double t = 0;
  for (const FlatUnit& f : flats_)
    if (auto v = timberLengthM(f)) t += f.quantity * *v;
  return t;
}
int FlatBook::unknownTimberCount() const {
  int n = 0;
  for (const FlatUnit& f : flats_)
    if (!timberLengthM(f)) ++n;
  return n;
}
double FlatBook::knownMassKg() const {
  double t = 0;
  for (const FlatUnit& f : flats_)
    if (auto v = flatMassKg(f)) t += f.quantity * *v;
  return t;
}
int FlatBook::unknownMassCount() const {
  int n = 0;
  for (const FlatUnit& f : flats_)
    if (!flatMassKg(f)) ++n;
  return n;
}
std::string FlatBook::toJson() const {
  using namespace detail;
  std::string s = "{\"kind\":\"lumen-stage11-flats\",\"flats\":[";
  bool first = true;
  for (const FlatUnit& f : flats_) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":" + jsonStr(f.name) + ",\"kind\":" + jsonStr(toString(f.kind)) +
         ",\"centerXM\":" + jsonNum(f.centerXM) +
         ",\"centerZM\":" + jsonNum(f.centerZM) +
         ",\"yawDeg\":" + jsonNum(f.yawDeg) +
         ",\"widthM\":" + jsonNum(f.widthM) + ",\"heightM\":" + jsonNum(f.heightM) +
         ",\"frameDepthM\":" + jsonNum(f.frameDepthM) +
         ",\"timberWidthM\":" + jsonNum(f.timberWidthM) +
         ",\"toggleSpacingM\":" + jsonNum(f.toggleSpacingM) +
         ",\"diagonalBrace\":" + (f.diagonalBrace ? "true" : "false") +
         ",\"openingWidthM\":" + jsonNum(f.openingWidthM) +
         ",\"openingHeightM\":" + jsonNum(f.openingHeightM) +
         ",\"profileFillPercent\":" + jsonNum(f.profileFillPercent) +
         ",\"wastePercent\":" + jsonNum(f.wastePercent) +
         ",\"sheetWidthM\":" + jsonNum(f.sheetWidthM) +
         ",\"sheetHeightM\":" + jsonNum(f.sheetHeightM) +
         ",\"canvasRollWidthM\":" + jsonNum(f.canvasRollWidthM) +
         ",\"timberMassKgPerM\":" + jsonNum(f.timberMassKgPerM) +
         ",\"facingMassKgPerM2\":" + jsonNum(f.facingMassKgPerM2) +
         ",\"braceAttachHeightM\":" + jsonNum(f.braceAttachHeightM) +
         ",\"braceFootDistanceM\":" + jsonNum(f.braceFootDistanceM) +
         ",\"braceLateralOffsetM\":" + jsonNum(f.braceLateralOffsetM) +
         ",\"maxBraceAngleDeg\":" + jsonNum(f.maxBraceAngleDeg) +
         ",\"stackGapM\":" + jsonNum(f.stackGapM) +
         ",\"quantity\":" + std::to_string(f.quantity) +
         ",\"notes\":" + jsonStr(f.notes) + "}";
  }
  return s + "]}";
}
bool FlatBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("flats");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing flats array";
    return false;
  }
  FlatBook tmp;
  for (const detail::Json& j : arr->arr) {
    FlatUnit f;
    f.name = j.getStr("name");
    auto k = flatKindFromString(j.getStr("kind", "SoftFlat"));
    if (!k) {
      if (error) *error = "unknown flat kind";
      return false;
    }
    f.kind = *k;
    f.centerXM = j.getNum("centerXM");
    f.centerZM = j.getNum("centerZM", -5);
    f.yawDeg = j.getNum("yawDeg");
    f.widthM = j.getNum("widthM");
    f.heightM = j.getNum("heightM");
    f.frameDepthM = j.getNum("frameDepthM", 0.05);
    f.timberWidthM = j.getNum("timberWidthM", 0.07);
    f.toggleSpacingM = j.getNum("toggleSpacingM");
    f.diagonalBrace = j.getBool("diagonalBrace");
    f.openingWidthM = j.getNum("openingWidthM");
    f.openingHeightM = j.getNum("openingHeightM");
    f.profileFillPercent = j.getNum("profileFillPercent", 100);
    f.wastePercent = j.getNum("wastePercent", 10);
    f.sheetWidthM = j.getNum("sheetWidthM");
    f.sheetHeightM = j.getNum("sheetHeightM");
    f.canvasRollWidthM = j.getNum("canvasRollWidthM");
    f.timberMassKgPerM = j.getNum("timberMassKgPerM");
    f.facingMassKgPerM2 = j.getNum("facingMassKgPerM2");
    f.braceAttachHeightM = j.getNum("braceAttachHeightM", 2);
    f.braceFootDistanceM = j.getNum("braceFootDistanceM", 1.2);
    f.braceLateralOffsetM = j.getNum("braceLateralOffsetM");
    f.maxBraceAngleDeg = j.getNum("maxBraceAngleDeg");
    f.stackGapM = j.getNum("stackGapM", 0.02);
    f.quantity = static_cast<int>(j.getNum("quantity", 1));
    f.notes = j.getStr("notes");
    if (!tmp.add(f)) {
      if (error) *error = "invalid or duplicate flat";
      return false;
    }
  }
  *this = std::move(tmp);
  return true;
}
std::string FlatBook::scheduleCsv() const {
  std::vector<const FlatUnit*> rows;
  for (const FlatUnit& f : flats_) rows.push_back(&f);
  std::sort(rows.begin(), rows.end(), [](const FlatUnit* a, const FlatUnit* b) {
    return modules::toLower(a->name) < modules::toLower(b->name);
  });
  std::string s = std::string(kFlatDisclaimer) +
      "\nname,kind,quantity,width_m,height_m,facing_m2,timber_m,mass_kg,"
      "brace_m,brace_angle_deg,storage_m2\n";
  auto optD = [](std::optional<double> v) {
    return v ? fmt("%.3f", *v) : std::string("unknown");
  };
  for (const FlatUnit* f : rows) {
    s += csvCell(f->name) + "," + toString(f->kind) + "," +
         std::to_string(f->quantity) + "," + fmt("%.3f", f->widthM) + "," +
         fmt("%.3f", f->heightM) + "," + fmt("%.3f", f->facingAreaM2()) + "," +
         optD(timberLengthM(*f)) + "," + optD(flatMassKg(*f)) + "," +
         fmt("%.3f", braceLengthM(*f)) + "," + fmt("%.2f", braceAngleDeg(*f)) +
         "," + fmt("%.3f", storageAreaM2(*f)) + "\n";
  }
  return s;
}

}  // namespace lumen::stage11
