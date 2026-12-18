// LUMEN stage9 marks — see header. Planning model only.
#include "lumen/stage9/marks.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace lumen::stage9 {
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
std::string columnLetters(long col) {  // 0 -> A, 25 -> Z, 26 -> AA
  if (col < 0) return "-" + columnLetters(-col - 1);
  std::string s;
  long n = col;
  do {
    s.insert(s.begin(), char('A' + (n % 26)));
    n = n / 26 - 1;
  } while (n >= 0);
  return s;
}
} // namespace

const char* toString(MarkShape s) {
  switch (s) {
    case MarkShape::Cross: return "Cross";
    case MarkShape::TMark: return "TMark";
    case MarkShape::Corner: return "Corner";
    case MarkShape::Dot: return "Dot";
    case MarkShape::Line: return "Line";
    case MarkShape::Arrow: return "Arrow";
  }
  return "Cross";
}
const char* markShapeNameIt(MarkShape s) {
  switch (s) {
    case MarkShape::Cross: return "Croce";
    case MarkShape::TMark: return "Segno a T";
    case MarkShape::Corner: return "Angolo";
    case MarkShape::Dot: return "Punto";
    case MarkShape::Line: return "Linea";
    case MarkShape::Arrow: return "Freccia";
  }
  return "Croce";
}
std::optional<MarkShape> markShapeFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "cross" || t == "croce" || t == "x") return MarkShape::Cross;
  if (t == "tmark" || t == "t" || t == "segno a t") return MarkShape::TMark;
  if (t == "corner" || t == "angolo" || t == "l") return MarkShape::Corner;
  if (t == "dot" || t == "punto") return MarkShape::Dot;
  if (t == "line" || t == "linea") return MarkShape::Line;
  if (t == "arrow" || t == "freccia") return MarkShape::Arrow;
  return std::nullopt;
}
std::optional<MarkShape> suggestMarkShape(const std::string& label) {
  using modules::containsCi;
  if (containsCi(label, "freccia") || containsCi(label, "arrow"))
    return MarkShape::Arrow;
  if (containsCi(label, "angolo") || containsCi(label, "corner"))
    return MarkShape::Corner;
  if (containsCi(label, "linea") || containsCi(label, "line") ||
      containsCi(label, "centrale") || containsCi(label, "centre line") ||
      containsCi(label, "center line"))
    return MarkShape::Line;
  if (containsCi(label, "punto") || containsCi(label, "dot"))
    return MarkShape::Dot;
  if (containsCi(label, "segno a t") || containsCi(label, "t mark") ||
      containsCi(label, "t-mark"))
    return MarkShape::TMark;
  if (containsCi(label, "croce") || containsCi(label, "cross") ||
      containsCi(label, "spike"))
    return MarkShape::Cross;
  return std::nullopt;
}

bool Mark::finite() const {
  return fin(xM) && fin(zM) && fin(yawDeg) && fin(sizeM) && fin(lengthM);
}
double Mark::tapeLengthM() const {
  if (!finite() || sizeM <= 0) return 0;
  switch (shape) {
    case MarkShape::Cross:
    case MarkShape::TMark:
    case MarkShape::Corner: return 2.0 * sizeM;
    case MarkShape::Dot: return modules::kPi * sizeM;  // circumference
    case MarkShape::Line:
    case MarkShape::Arrow: return lengthM > 0 ? lengthM : sizeM;
  }
  return 0;
}
int tapeRollsNeeded(double totalTapeM, double rollLengthM, double wasteFactor) {
  if (!fin(totalTapeM) || !fin(rollLengthM) || totalTapeM <= 0 ||
      rollLengthM <= 0)
    return 0;
  const double f = (fin(wasteFactor) && wasteFactor >= 1.0) ? wasteFactor : 1.0;
  return std::max(1, int(std::ceil(totalTapeM * f / rollLengthM)));
}
std::map<std::string, double> tapeByColor(const std::vector<Mark>& marks) {
  std::map<std::string, double> out;
  for (const Mark& m : marks) {
    auto it = std::find_if(out.begin(), out.end(), [&](const auto& kv) {
      return ciEq(kv.first, m.color);
    });
    if (it == out.end()) out[m.color] = m.tapeLengthM();
    else it->second += m.tapeLengthM();
  }
  return out;
}

std::string gridRef(double xM, double zM, double spacingM, double halfWidthM) {
  if (!fin(xM) || !fin(zM) || !fin(spacingM) || !fin(halfWidthM) ||
      spacingM <= 0 || halfWidthM <= 0)
    return "";
  const long col = long(std::floor((xM + halfWidthM) / spacingM));
  const long row = long(std::floor(-zM / spacingM)) + 1;
  return columnLetters(col) + std::to_string(row);
}
std::string describePosition(double xM, double zM, bool italian) {
  if (!fin(xM) || !fin(zM)) return "";
  std::string side, depth;
  if (std::abs(xM) < 0.005)
    side = italian ? "sulla mezzeria" : "on centre line";
  else if (xM > 0)
    side = fmt("%.2f", xM) +
           (italian ? " m a sinistra palco dalla mezzeria"
                    : " m SL of centre");
  else
    side = fmt("%.2f", -xM) +
           (italian ? " m a destra palco dalla mezzeria"
                    : " m SR of centre");
  if (std::abs(zM) < 0.005)
    depth = italian ? "sulla linea del boccascena" : "on the plaster line";
  else if (zM < 0)
    depth = fmt("%.2f", -zM) +
            (italian ? " m a monte del boccascena"
                     : " m upstage of plaster line");
  else
    depth = fmt("%.2f", zM) +
            (italian ? " m a valle del boccascena"
                     : " m downstage of plaster line");
  return side + ", " + depth;
}
std::string explainMark(const Mark& m) {
  std::string s = m.name + " (" + markShapeNameIt(m.shape) + ") for " +
                  (m.target.empty() ? std::string("?") : m.target) + ": " +
                  describePosition(m.xM, m.zM);
  if (!m.color.empty()) s += ", " + m.color + " tape";
  if (m.glow) s += ", glow";
  return s + " [" + kMarksDisclaimer + "]";
}

Mark mirrored(const Mark& m) {
  Mark r = m;
  r.xM = -m.xM;
  r.yawDeg = -m.yawDeg;
  return r;
}
Mark offset(const Mark& m, double dxM, double dzM) {
  Mark r = m;
  if (fin(dxM)) r.xM += dxM;
  if (fin(dzM)) r.zM += dzM;
  return r;
}
Mark rotatedAbout(const Mark& m, double pivotXM, double pivotZM, double deg) {
  Mark r = m;
  if (!fin(pivotXM) || !fin(pivotZM) || !fin(deg)) return r;
  const double a = modules::deg2rad(deg);
  const double dx = m.xM - pivotXM, dz = m.zM - pivotZM;
  // Counter-clockwise from above: +X rotates toward -Z (upstage).
  r.xM = pivotXM + dx * std::cos(a) + dz * std::sin(a);
  r.zM = pivotZM - dx * std::sin(a) + dz * std::cos(a);
  r.yawDeg = m.yawDeg + deg;
  return r;
}
double markDistanceM(const Mark& a, const Mark& b) {
  if (!a.finite() || !b.finite()) return 0;
  return std::hypot(a.xM - b.xM, a.zM - b.zM);
}

std::vector<MarksDiagnostic> validateMarks(const std::vector<Mark>& marks,
                                           const StageBox& box,
                                           double minSeparationM) {
  std::vector<MarksDiagnostic> out;
  auto add = [&](const char* code, const char* level, const std::string& mark,
                 const std::string& msg) {
    out.push_back({code, level, mark, msg});
  };
  const bool boxOk = fin(box.halfWidthM) && fin(box.depthM) &&
                     box.halfWidthM > 0 && box.depthM > 0;
  struct Lower { std::string name, scene, target, color; };
  // Colour-reuse is a hint, reported once per colour+scene, not per pair
  // (a full spike plot would otherwise flood the diagnostic list).
  std::vector<std::string> colourReuseSeen;
  std::vector<Lower> low;
  low.reserve(marks.size());
  for (const Mark& m : marks)
    low.push_back({modules::toLower(m.name), modules::toLower(m.scene),
                   modules::toLower(m.target), modules::toLower(m.color)});
  for (size_t i = 0; i < marks.size(); ++i) {
    const Mark& m = marks[i];
    if (!m.finite()) {
      add("non-finite", "error", m.name, "mark has non-finite figures");
      continue;
    }
    if (m.sizeM <= 0)
      add("non-positive-size", "error", m.name, "mark size must be positive");
    if (m.target.empty())
      add("no-target", "info", m.name, "mark has no target entered");
    if (m.color.empty())
      add("no-colour", "info", m.name, "mark has no tape colour entered");
    if (boxOk && (std::abs(m.xM) > box.halfWidthM || m.zM > 0 ||
                  m.zM < -box.depthM))
      add("offstage", "warning", m.name,
          "mark is outside the entered stage box");
    for (size_t j = i + 1; j < marks.size(); ++j) {
      const Mark& q = marks[j];
      if (low[i].name == low[j].name && low[i].scene == low[j].scene)
        add("duplicate-name-scene", "error", m.name,
            "duplicate mark name in the same scene (ci)");
      if (!(m.scene.empty() || q.scene.empty() ||
            low[i].scene == low[j].scene))
        continue;
      if (!m.target.empty() && low[i].target == low[j].target &&
          low[i].name != low[j].name)
        add("duplicate-target-scene", "warning", m.name,
            "target '" + m.target + "' is marked twice in one scene");
      if (fin(minSeparationM) && minSeparationM > 0 &&
          markDistanceM(m, q) < minSeparationM)
        add("marks-too-close", "warning", m.name,
            "mark is closer than the entered separation to '" + q.name + "'");
      if (!m.color.empty() && low[i].color == low[j].color &&
          !m.target.empty() && !q.target.empty() &&
          low[i].target != low[j].target) {
        const std::string key = low[i].color + "|" +
            (m.scene.empty() ? low[j].scene : low[i].scene);
        if (std::find(colourReuseSeen.begin(), colourReuseSeen.end(), key) ==
            colourReuseSeen.end()) {
          colourReuseSeen.push_back(key);
          add("colour-reused", "info", m.name,
              "tape colour also marks '" + q.target +
                  "' in one scene (confusion hint, once per colour+scene)");
        }
      }
    }
  }
  return out;
}

// ------------------------------------------------------------------- book
bool MarksBook::add(Mark m) {
  if (m.name.empty() || !m.finite() || m.sizeM <= 0) return false;
  for (const Mark& q : marks_)
    if (ciEq(q.name, m.name) && ciEq(q.scene, m.scene)) return false;
  m.id = nextId_++;
  marks_.push_back(std::move(m));
  return true;
}
bool MarksBook::remove(const std::string& name) {
  const size_t before = marks_.size();
  marks_.erase(std::remove_if(marks_.begin(), marks_.end(),
                              [&](const Mark& m) { return ciEq(m.name, name); }),
               marks_.end());
  return marks_.size() != before;
}
const Mark* MarksBook::find(const std::string& name,
                            const std::string& scene) const {
  for (const Mark& m : marks_)
    if (ciEq(m.name, name) && (scene.empty() || ciEq(m.scene, scene)))
      return &m;
  return nullptr;
}
std::vector<const Mark*> MarksBook::search(const std::string& text) const {
  std::vector<const Mark*> out;
  for (const Mark& m : marks_)
    if (modules::containsCi(m.name, text) || modules::containsCi(m.target, text) ||
        modules::containsCi(m.scene, text) || modules::containsCi(m.color, text) ||
        modules::containsCi(m.notes, text) ||
        modules::containsCi(toString(m.shape), text) ||
        modules::containsCi(markShapeNameIt(m.shape), text))
      out.push_back(&m);
  return out;
}
std::vector<const Mark*> MarksBook::inScene(const std::string& scene) const {
  std::vector<const Mark*> out;
  for (const Mark& m : marks_)
    if (m.scene.empty() || ciEq(m.scene, scene)) out.push_back(&m);
  return out;
}
std::vector<const Mark*> MarksBook::byColor(const std::string& color) const {
  std::vector<const Mark*> out;
  for (const Mark& m : marks_) if (ciEq(m.color, color)) out.push_back(&m);
  return out;
}
int MarksBook::glowCount() const {
  int n = 0; for (const Mark& m : marks_) if (m.glow) ++n; return n;
}
double MarksBook::totalTapeM() const {
  double s = 0; for (const Mark& m : marks_) s += m.tapeLengthM(); return s;
}
std::string MarksBook::toJson() const {
  using namespace detail;
  std::string s = "{\"kind\":\"lumen-stage9-marks\",\"marks\":[";
  bool first = true;
  for (const Mark& m : marks_) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":" + jsonStr(m.name) + ",\"shape\":" +
         jsonStr(toString(m.shape)) + ",\"target\":" + jsonStr(m.target) +
         ",\"scene\":" + jsonStr(m.scene) + ",\"color\":" + jsonStr(m.color) +
         ",\"xM\":" + jsonNum(m.xM) + ",\"zM\":" + jsonNum(m.zM) +
         ",\"yawDeg\":" + jsonNum(m.yawDeg) +
         ",\"sizeM\":" + jsonNum(m.sizeM) +
         ",\"lengthM\":" + jsonNum(m.lengthM) +
         ",\"glow\":" + (m.glow ? "true" : "false") +
         ",\"notes\":" + jsonStr(m.notes) + "}";
  }
  return s + "]}";
}
bool MarksBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("marks");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing marks array";
    return false;
  }
  MarksBook tmp;
  for (const auto& j : arr->arr) {
    Mark m;
    m.name = j.getStr("name");
    auto sh = markShapeFromString(j.getStr("shape", "Cross"));
    if (!sh) { if (error) *error = "unknown shape"; return false; }
    m.shape = *sh;
    m.target = j.getStr("target"); m.scene = j.getStr("scene");
    m.color = j.getStr("color");
    m.xM = j.getNum("xM"); m.zM = j.getNum("zM", -3);
    m.yawDeg = j.getNum("yawDeg"); m.sizeM = j.getNum("sizeM", 0.15);
    m.lengthM = j.getNum("lengthM");
    m.glow = j.getBool("glow"); m.notes = j.getStr("notes");
    if (!tmp.add(std::move(m))) {
      if (error) *error = "invalid or duplicate mark";
      return false;
    }
  }
  *this = std::move(tmp);
  return true;
}
std::string MarksBook::spikePlotCsv(double gridSpacingM,
                                    double halfWidthM) const {
  std::vector<const Mark*> rows;
  for (const Mark& m : marks_) rows.push_back(&m);
  std::sort(rows.begin(), rows.end(), [](const Mark* a, const Mark* b) {
    if (!ciEq(a->scene, b->scene))
      return modules::toLower(a->scene) < modules::toLower(b->scene);
    return modules::toLower(a->name) < modules::toLower(b->name);
  });
  std::string s = std::string(kMarksDisclaimer) +
      "\nscene,name,shape,target,colour,glow,x_m,z_m,yaw_deg,grid,"
      "position,tape_m,notes\n";
  for (const Mark* m : rows)
    s += csvCell(m->scene) + "," + csvCell(m->name) + "," + toString(m->shape) +
         "," + csvCell(m->target) + "," + csvCell(m->color) + "," +
         (m->glow ? "yes" : "no") + "," + fmt("%.3f", m->xM) + "," +
         fmt("%.3f", m->zM) + "," + fmt("%.2f", m->yawDeg) + "," +
         gridRef(m->xM, m->zM, gridSpacingM, halfWidthM) + "," +
         csvCell(describePosition(m->xM, m->zM)) + "," +
         fmt("%.3f", m->tapeLengthM()) + "," + csvCell(m->notes) + "\n";
  return s;
}

} // namespace lumen::stage9
