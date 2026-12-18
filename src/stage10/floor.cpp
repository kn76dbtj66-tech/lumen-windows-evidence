// LUMEN stage10 floor — see header. Planning model only.
#include "lumen/stage10/floor.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace lumen::stage10 {
namespace {
bool fin(double v) { return std::isfinite(v); }
std::string csvCell(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string out = "\"";
  for (char c : s) out += (c == '"') ? "\"\"" : std::string(1, c);
  return out + "\"";
}
std::string fmt(const char* f, double v) {
  char buf[64]; std::snprintf(buf, sizeof buf, f, v); return buf;
}
bool ciEq(const std::string& a, const std::string& b) {
  return modules::toLower(a) == modules::toLower(b);
}
double coverDim(const FloorZone& z) { // dimension strips stack across
  return z.strips == StripDirection::AlongWidth ? z.depthM : z.widthM;
}
} // namespace

const char* toString(CoveringKind k) {
  switch (k) {
    case CoveringKind::Marley: return "Marley";
    case CoveringKind::SprungTiles: return "SprungTiles";
    case CoveringKind::Plywood: return "Plywood";
    case CoveringKind::Carpet: return "Carpet";
    case CoveringKind::PaintedDeck: return "PaintedDeck";
    case CoveringKind::Turf: return "Turf";
  }
  return "Marley";
}
const char* coveringKindNameIt(CoveringKind k) {
  switch (k) {
    case CoveringKind::Marley: return "Tappeto danza (marley)";
    case CoveringKind::SprungTiles: return "Pedana elastica a moduli";
    case CoveringKind::Plywood: return "Compensato";
    case CoveringKind::Carpet: return "Moquette";
    case CoveringKind::PaintedDeck: return "Palco dipinto";
    case CoveringKind::Turf: return "Erba sintetica";
  }
  return "Tappeto danza (marley)";
}
std::optional<CoveringKind> coveringKindFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "marley" || t == "tappeto danza (marley)" || t == "tappeto danza")
    return CoveringKind::Marley;
  if (t == "sprungtiles" || t == "sprung tiles" ||
      t == "pedana elastica a moduli" || t == "pedana elastica")
    return CoveringKind::SprungTiles;
  if (t == "plywood" || t == "compensato" || t == "multistrato")
    return CoveringKind::Plywood;
  if (t == "carpet" || t == "moquette") return CoveringKind::Carpet;
  if (t == "painteddeck" || t == "painted deck" || t == "palco dipinto")
    return CoveringKind::PaintedDeck;
  if (t == "turf" || t == "erba sintetica" || t == "prato sintetico")
    return CoveringKind::Turf;
  return std::nullopt;
}
std::optional<CoveringKind> suggestCoveringKind(const std::string& label) {
  using modules::containsCi;
  if (containsCi(label, "marley") || containsCi(label, "tappeto danza") ||
      containsCi(label, "dance floor") || containsCi(label, "linoleum"))
    return CoveringKind::Marley;
  if (containsCi(label, "elastica") || containsCi(label, "sprung"))
    return CoveringKind::SprungTiles;
  if (containsCi(label, "compensato") || containsCi(label, "plywood") ||
      containsCi(label, "multistrato"))
    return CoveringKind::Plywood;
  if (containsCi(label, "moquette") || containsCi(label, "carpet"))
    return CoveringKind::Carpet;
  if (containsCi(label, "erba") || containsCi(label, "turf") ||
      containsCi(label, "prato"))
    return CoveringKind::Turf;
  if (containsCi(label, "dipinto") || containsCi(label, "painted") ||
      containsCi(label, "vernice"))
    return CoveringKind::PaintedDeck;
  return std::nullopt;
}
bool isRollGoods(CoveringKind k) {
  return k == CoveringKind::Marley || k == CoveringKind::Carpet ||
         k == CoveringKind::Turf;
}
const char* toString(StripDirection d) {
  return d == StripDirection::AlongWidth ? "AlongWidth" : "AlongDepth";
}
std::optional<StripDirection> stripDirectionFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "alongwidth" || t == "along width" || t == "larghezza")
    return StripDirection::AlongWidth;
  if (t == "alongdepth" || t == "along depth" || t == "profondita" ||
      t == "profondità")
    return StripDirection::AlongDepth;
  return std::nullopt;
}

bool FloorZone::finite() const {
  return fin(centerXM) && fin(centerZM) && fin(widthM) && fin(depthM) &&
         fin(rollWidthM) && fin(rollLengthM) && fin(seamOverlapM) &&
         fin(wastePercent) && fin(tileWidthM) && fin(tileDepthM) &&
         fin(paintCoverageM2PerL);
}
double FloorZone::areaM2() const {
  return (widthM > 0 && depthM > 0) ? widthM * depthM : 0;
}
double FloorZone::perimeterM() const {
  return (widthM > 0 && depthM > 0) ? 2 * (widthM + depthM) : 0;
}
modules::Aabb FloorZone::bounds() const {
  modules::Aabb b;
  if (!finite() || widthM <= 0 || depthM <= 0) return b;
  b.expand(Vec3{centerXM - widthM / 2, 0, centerZM - depthM / 2});
  b.expand(Vec3{centerXM + widthM / 2, 0, centerZM + depthM / 2});
  return b;
}
bool FloorZone::contains(double xM, double zM) const {
  return fin(xM) && fin(zM) && std::abs(xM - centerXM) <= widthM / 2 &&
         std::abs(zM - centerZM) <= depthM / 2;
}

std::optional<double> effectiveStripWidthM(const FloorZone& z) {
  if (!isRollGoods(z.kind) || !z.finite() || z.rollWidthM <= 0 ||
      z.seamOverlapM < 0 || z.seamOverlapM >= z.rollWidthM)
    return std::nullopt;
  return z.rollWidthM - z.seamOverlapM;
}
std::optional<int> stripCount(const FloorZone& z) {
  auto eff = effectiveStripWidthM(z);
  if (!eff || coverDim(z) <= 0) return std::nullopt;
  if (coverDim(z) <= z.rollWidthM) return 1;
  return 1 + static_cast<int>(std::ceil((coverDim(z) - z.rollWidthM) / *eff - 1e-12));
}
double stripLengthM(const FloorZone& z) {
  if (!isRollGoods(z.kind)) return 0;
  return z.strips == StripDirection::AlongWidth ? z.widthM : z.depthM;
}
std::vector<double> seamOffsetsM(const FloorZone& z) {
  std::vector<double> out;
  auto n = stripCount(z);
  auto eff = effectiveStripWidthM(z);
  if (!n || !eff) return out;
  for (int i = 1; i < *n; ++i)
    out.push_back(z.rollWidthM + (i - 1) * *eff - z.seamOverlapM / 2);
  return out;
}
std::optional<double> seamLengthM(const FloorZone& z) {
  auto n = stripCount(z);
  if (!n) return std::nullopt;
  return (*n - 1) * stripLengthM(z);
}
std::optional<double> materialAreaM2(const FloorZone& z) {
  auto n = stripCount(z);
  if (!n || z.wastePercent < 0 || !fin(z.wastePercent)) return std::nullopt;
  return *n * stripLengthM(z) * z.rollWidthM * (1 + z.wastePercent / 100.0);
}
std::optional<int> rollsNeeded(const FloorZone& z) {
  auto n = stripCount(z);
  if (!n || z.rollLengthM <= 0 || !fin(z.rollLengthM)) return std::nullopt;
  return static_cast<int>(std::ceil(*n * stripLengthM(z) / z.rollLengthM - 1e-12));
}
std::optional<double> lastRollOffcutM(const FloorZone& z) {
  auto n = stripCount(z);
  auto rolls = rollsNeeded(z);
  if (!n || !rolls) return std::nullopt;
  return *rolls * z.rollLengthM - *n * stripLengthM(z);
}
std::optional<std::pair<int, int>> tileGrid(const FloorZone& z) {
  if (!z.finite() || z.widthM <= 0 || z.depthM <= 0 || z.tileWidthM <= 0 ||
      z.tileDepthM <= 0)
    return std::nullopt;
  return std::pair{static_cast<int>(std::ceil(z.widthM / z.tileWidthM - 1e-12)),
                   static_cast<int>(std::ceil(z.depthM / z.tileDepthM - 1e-12))};
}
std::optional<int> tileCount(const FloorZone& z) {
  auto g = tileGrid(z);
  if (!g) return std::nullopt;
  return g->first * g->second;
}
std::optional<double> paintLitres(const FloorZone& z) {
  if (!z.finite() || z.paintCoverageM2PerL <= 0 || z.paintCoats < 1 ||
      z.areaM2() <= 0)
    return std::nullopt;
  return z.areaM2() / z.paintCoverageM2PerL * z.paintCoats;
}
std::string explainFloorZone(const FloorZone& z) {
  std::string s = z.name + ": " + toString(z.kind) + " " + fmt("%.1f", z.widthM) +
                  "x" + fmt("%.1f", z.depthM) + " m (" + fmt("%.1f", z.areaM2()) +
                  " m2)";
  if (auto n = stripCount(z)) s += ", " + std::to_string(*n) + " strips";
  if (auto r = rollsNeeded(z)) s += ", " + std::to_string(*r) + " rolls";
  return s + " [" + kFloorDisclaimer + "]";
}

std::vector<FloorDiagnostic> validateFloor(const std::vector<FloorZone>& zones,
                                           double stageHalfWidthM,
                                           double stageDepthM) {
  std::vector<FloorDiagnostic> out;
  auto add = [&](const char* code, const char* level, const std::string& zone,
                 const std::string& msg) {
    out.push_back({code, level, zone, msg});
  };
  for (size_t i = 0; i < zones.size(); ++i) {
    const FloorZone& z = zones[i];
    if (!z.finite()) { add("non-finite", "error", z.name, "non-finite figure"); continue; }
    if (z.widthM <= 0 || z.depthM <= 0)
      add("bad-size", "error", z.name, "width/depth must be positive");
    if (isRollGoods(z.kind)) {
      if (z.rollWidthM <= 0)
        add("roll-width-unknown", "warning", z.name, "roll width not entered");
      else if (z.seamOverlapM < 0 || z.seamOverlapM >= z.rollWidthM)
        add("seam-overlap-unusable", "error", z.name,
            "seam overlap must be >= 0 and < roll width");
      if (z.rollLengthM <= 0)
        add("roll-length-unknown", "warning", z.name, "roll length not entered");
      // Seam on the centre line: only AlongDepth strips seam across x.
      if (z.strips == StripDirection::AlongDepth) {
        const double startX = z.centerXM - z.widthM / 2;
        for (double off : seamOffsetsM(z))
          if (std::abs(startX + off) < 1e-9)
            add("seam-at-centre", "warning", z.name,
                "a seam lands exactly on the centre line x=0");
      }
    }
    if (z.wastePercent < 0 || z.wastePercent > 100)
      add("waste-out-of-range", "warning", z.name, "waste % outside 0..100");
    if (z.kind == CoveringKind::PaintedDeck && z.paintCoverageM2PerL <= 0)
      add("paint-coverage-unknown", "warning", z.name,
          "paint coverage not entered; litres unknown");
    if ((z.kind == CoveringKind::SprungTiles ||
         z.kind == CoveringKind::Plywood) &&
        (z.tileWidthM <= 0 || z.tileDepthM <= 0))
      add("tile-size-unknown", "warning", z.name, "tile/sheet size not entered");
    auto b = z.bounds();
    if (b.valid && b.max.z > 0)
      add("crosses-plaster-line", "info", z.name,
          "zone extends downstage of the plaster line (z>0)");
    if (b.valid && stageHalfWidthM > 0 &&
        (b.min.x < -stageHalfWidthM || b.max.x > stageHalfWidthM))
      add("outside-stage-width", "warning", z.name, "zone wider than stage box");
    if (b.valid && stageDepthM > 0 && b.min.z < -stageDepthM)
      add("outside-stage-depth", "warning", z.name, "zone deeper than stage box");
    for (size_t j = i + 1; j < zones.size(); ++j) {
      const FloorZone& o = zones[j];
      if (ciEq(z.name, o.name))
        add("duplicate-name", "error", z.name, "duplicate zone name (ci)");
      auto ob = o.bounds();
      if (b.valid && ob.valid && b.min.x < ob.max.x && ob.min.x < b.max.x &&
          b.min.z < ob.max.z && ob.min.z < b.max.z)
        add("zone-overlap", "warning", z.name,
            "plan overlaps zone '" + o.name + "'");
    }
  }
  return out;
}

bool FloorBook::add(FloorZone z) {
  if (z.name.empty() || !z.finite() || z.widthM <= 0 || z.depthM <= 0)
    return false;
  for (const FloorZone& q : zones_) if (ciEq(q.name, z.name)) return false;
  z.id = nextId_++;
  zones_.push_back(std::move(z));
  return true;
}
bool FloorBook::remove(const std::string& name) {
  for (size_t i = 0; i < zones_.size(); ++i)
    if (ciEq(zones_[i].name, name)) { zones_.erase(zones_.begin() + long(i)); return true; }
  return false;
}
const FloorZone* FloorBook::find(const std::string& name) const {
  for (const FloorZone& z : zones_) if (ciEq(z.name, name)) return &z;
  return nullptr;
}
std::vector<const FloorZone*> FloorBook::search(const std::string& text) const {
  std::vector<const FloorZone*> out;
  for (const FloorZone& z : zones_)
    if (text.empty() || modules::containsCi(z.name, text) ||
        modules::containsCi(toString(z.kind), text) ||
        modules::containsCi(z.notes, text))
      out.push_back(&z);
  return out;
}
std::vector<const FloorZone*> FloorBook::byKind(CoveringKind k) const {
  std::vector<const FloorZone*> out;
  for (const FloorZone& z : zones_) if (z.kind == k) out.push_back(&z);
  return out;
}
double FloorBook::totalAreaM2() const {
  double t = 0; for (const FloorZone& z : zones_) t += z.areaM2(); return t;
}
double FloorBook::knownSeamLengthM() const {
  double t = 0;
  for (const FloorZone& z : zones_) if (auto s = seamLengthM(z)) t += *s;
  return t;
}
int FloorBook::unknownSeamCount() const {
  int n = 0;
  for (const FloorZone& z : zones_)
    if (isRollGoods(z.kind) && !seamLengthM(z)) ++n;
  return n;
}
std::string FloorBook::toJson() const {
  using namespace detail;
  std::string s = "{\"kind\":\"lumen-stage10-floor\",\"zones\":[";
  bool first = true;
  for (const FloorZone& z : zones_) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":" + jsonStr(z.name) + ",\"kind\":" + jsonStr(toString(z.kind)) +
         ",\"centerXM\":" + jsonNum(z.centerXM) +
         ",\"centerZM\":" + jsonNum(z.centerZM) +
         ",\"widthM\":" + jsonNum(z.widthM) + ",\"depthM\":" + jsonNum(z.depthM) +
         ",\"strips\":" + jsonStr(toString(z.strips)) +
         ",\"rollWidthM\":" + jsonNum(z.rollWidthM) +
         ",\"rollLengthM\":" + jsonNum(z.rollLengthM) +
         ",\"seamOverlapM\":" + jsonNum(z.seamOverlapM) +
         ",\"wastePercent\":" + jsonNum(z.wastePercent) +
         ",\"tileWidthM\":" + jsonNum(z.tileWidthM) +
         ",\"tileDepthM\":" + jsonNum(z.tileDepthM) +
         ",\"paintCoverageM2PerL\":" + jsonNum(z.paintCoverageM2PerL) +
         ",\"paintCoats\":" + std::to_string(z.paintCoats) +
         ",\"notes\":" + jsonStr(z.notes) + "}";
  }
  return s + "]}";
}
bool FloorBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("zones");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing zones array";
    return false;
  }
  FloorBook tmp;
  for (const detail::Json& j : arr->arr) {
    FloorZone z;
    z.name = j.getStr("name");
    auto k = coveringKindFromString(j.getStr("kind", "Marley"));
    if (!k) { if (error) *error = "unknown covering kind"; return false; }
    z.kind = *k;
    z.centerXM = j.getNum("centerXM"); z.centerZM = j.getNum("centerZM", -5);
    z.widthM = j.getNum("widthM"); z.depthM = j.getNum("depthM");
    if (auto d = stripDirectionFromString(j.getStr("strips", "AlongWidth")))
      z.strips = *d;
    z.rollWidthM = j.getNum("rollWidthM"); z.rollLengthM = j.getNum("rollLengthM");
    z.seamOverlapM = j.getNum("seamOverlapM");
    z.wastePercent = j.getNum("wastePercent", 10);
    z.tileWidthM = j.getNum("tileWidthM"); z.tileDepthM = j.getNum("tileDepthM");
    z.paintCoverageM2PerL = j.getNum("paintCoverageM2PerL");
    z.paintCoats = static_cast<int>(j.getNum("paintCoats", 1));
    z.notes = j.getStr("notes");
    if (!tmp.add(z)) { if (error) *error = "invalid or duplicate zone"; return false; }
  }
  *this = std::move(tmp);
  return true;
}
std::string FloorBook::cuttingCsv() const {
  std::vector<const FloorZone*> rows;
  for (const FloorZone& z : zones_) rows.push_back(&z);
  std::sort(rows.begin(), rows.end(),
            [](const FloorZone* a, const FloorZone* b) {
              return modules::toLower(a->name) < modules::toLower(b->name);
            });
  std::string s = std::string(kFloorDisclaimer) +
      "\nname,kind,width_m,depth_m,area_m2,strips,strip_length_m,seam_length_m,"
      "material_m2,rolls,tiles,paint_litres\n";
  auto optD = [](std::optional<double> v) {
    return v ? fmt("%.3f", *v) : std::string("unknown");
  };
  auto optI = [](std::optional<int> v) {
    return v ? std::to_string(*v) : std::string("unknown");
  };
  for (const FloorZone* z : rows) {
    s += csvCell(z->name) + "," + toString(z->kind) + "," + fmt("%.3f", z->widthM) +
         "," + fmt("%.3f", z->depthM) + "," + fmt("%.3f", z->areaM2()) + "," +
         (isRollGoods(z->kind) ? optI(stripCount(*z)) : std::string("n/a")) + "," +
         (isRollGoods(z->kind) ? fmt("%.3f", stripLengthM(*z)) : std::string("n/a")) +
         "," + (isRollGoods(z->kind) ? optD(seamLengthM(*z)) : std::string("n/a")) +
         "," + (isRollGoods(z->kind) ? optD(materialAreaM2(*z)) : std::string("n/a")) +
         "," + (isRollGoods(z->kind) ? optI(rollsNeeded(*z)) : std::string("n/a")) +
         "," + optI(tileCount(*z)) + "," + optD(paintLitres(*z)) + "\n";
  }
  return s;
}

} // namespace lumen::stage10
