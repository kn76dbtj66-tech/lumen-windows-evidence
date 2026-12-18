// LUMEN stage7 — audience seating layout. See seating.hpp.
// Planning only; not egress/accessibility compliance, no physical output.
#include "lumen/stage7/seating.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::stage7 {
namespace {
bool fin(double v) { return std::isfinite(v); }
std::string csvCell(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string out = "\"";
  for (char c : s) { if (c == '"') out += "\"\""; else out += c; }
  return out + "\"";
}
std::string num(double v) {
  char buf[40]; std::snprintf(buf, sizeof buf, "%.3f", v); return buf;
}
using detail::jsonNum;
using detail::jsonStr;
bool eqCi(const std::string& a, const std::string& b) {
  return modules::toLower(a) == modules::toLower(b);
}
} // namespace

const char* toString(SeatKind k) {
  switch (k) {
    case SeatKind::Standard: return "Standard";
    case SeatKind::WheelchairSpace: return "Wheelchair space";
    case SeatKind::Companion: return "Companion";
    case SeatKind::Blocked: return "Blocked";
  }
  return "Standard";
}
const char* seatKindNameIt(SeatKind k) {
  switch (k) {
    case SeatKind::Standard: return "Standard";
    case SeatKind::WheelchairSpace: return "Posto carrozzina";
    case SeatKind::Companion: return "Accompagnatore";
    case SeatKind::Blocked: return "Bloccato";
  }
  return "Standard";
}
std::optional<SeatKind> seatKindFromString(const std::string& s) {
  std::string t = modules::toLower(s);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("wheel") || has("carrozzina") || has("disabil") || has("accessible"))
    return SeatKind::WheelchairSpace;
  if (has("companion") || has("accompagnat")) return SeatKind::Companion;
  if (has("block") || has("blocc") || has("removed") || has("rimosso") ||
      has("killed"))
    return SeatKind::Blocked;
  if (has("standard") || has("normal")) return SeatKind::Standard;
  return std::nullopt;
}
const char* toString(NumberingScheme s) {
  return s == NumberingScheme::Continuous ? "Continuous"
                                          : "Odd/even continental";
}
std::optional<NumberingScheme> numberingSchemeFromString(
    const std::string& s) {
  std::string t = modules::toLower(s);
  if (t.find("odd") != std::string::npos ||
      t.find("continental") != std::string::npos ||
      t.find("dispari") != std::string::npos)
    return NumberingScheme::OddEvenContinental;
  if (t.find("continuous") != std::string::npos ||
      t.find("continu") != std::string::npos ||
      t.find("sequential") != std::string::npos)
    return NumberingScheme::Continuous;
  return std::nullopt;
}

bool Seat::finite() const {
  return fin(position.x) && fin(position.y) && fin(position.z);
}
std::string Seat::label() const {
  return rowLabel + "-" + std::to_string(number);
}

std::string rowLabelFor(int rowIndex, bool skipIO) {
  std::string alphabet;
  for (char c = 'A'; c <= 'Z'; ++c) {
    if (skipIO && (c == 'I' || c == 'O')) continue;
    alphabet += c;
  }
  long n = static_cast<long>(std::max(0, rowIndex)) + 1;
  long base = static_cast<long>(alphabet.size());
  std::string out;
  while (n > 0) {
    long rem = (n - 1) % base;
    out = alphabet[static_cast<std::size_t>(rem)] + out;
    n = (n - 1) / base;
  }
  return out;
}

std::optional<SeatingPlan> buildSeating(const SeatingParams& paramsIn) {
  const SeatingParams& in = paramsIn;
  if (!fin(in.firstRowZM) || !fin(in.rowDepthM) || !fin(in.seatWidthM) ||
      !fin(in.aisleWidthM) || !fin(in.rakePerRowM) ||
      !fin(in.firstRowFloorYM) || !fin(in.focalZM) || !fin(in.venueWidthM))
    return std::nullopt;

  SeatingPlan plan;
  SeatingParams& p = plan.params;
  p = in;
  auto diag = [&](const char* code, const char* level, std::string msg) {
    plan.diagnostics.push_back({code, level, std::move(msg)});
  };

  if (p.rows < 1 || p.rows > 200) {
    p.rows = std::clamp(p.rows, 1, 200);
    diag("rows-clamped", "warning", "rows clamped to 1..200");
  }
  if (p.sections.empty()) {
    p.sections = {{"Centre", 16}};
    diag("sections-defaulted", "warning",
         "no sections given; one Centre section of 16 assumed");
  }
  if (p.sections.size() > 12) {
    p.sections.resize(12);
    diag("sections-clamped", "warning", "sections truncated to 12");
  }
  int seatsPerRow = 0;
  for (auto& s : p.sections) {
    if (s.name.empty()) s.name = "Section";
    if (s.seatsPerRow < 1 || s.seatsPerRow > 200) {
      s.seatsPerRow = std::clamp(s.seatsPerRow, 1, 200);
      diag("section-seats-clamped", "warning",
           "seats per row in a section clamped to 1..200");
    }
    seatsPerRow += s.seatsPerRow;
  }
  if (p.rows * seatsPerRow > 20000) {
    p.rows = std::max(1, 20000 / seatsPerRow);
    diag("seat-cap", "warning",
         "total seats capped at 20000 by reducing rows to " +
             std::to_string(p.rows));
  }
  if (p.firstRowZM < 0) {
    p.firstRowZM = 0;
    diag("first-row-clamped", "warning", "first row z clamped to 0");
  }
  if (p.rowDepthM <= 0) {
    p.rowDepthM = 0.90;
    diag("row-depth-defaulted", "warning", "row depth defaulted to 0.90 m");
  }
  if (p.seatWidthM <= 0) {
    p.seatWidthM = 0.52;
    diag("seat-width-defaulted", "warning", "seat width defaulted to 0.52 m");
  }
  if (p.aisleWidthM < 0) {
    p.aisleWidthM = 0;
    diag("aisle-clamped", "warning", "aisle width clamped to 0");
  }
  if (p.wheelchairFirstRow < 0) p.wheelchairFirstRow = 0;
  if (p.wheelchairLastRow < 0) p.wheelchairLastRow = 0;

  // Planning-quality hints (never compliance judgements).
  if (p.rowDepthM < 0.80)
    diag("row-depth-tight", "warning",
         "row depth below 0.80 m is tight for seated rows (planning hint)");
  if (p.seatWidthM < 0.45)
    diag("seat-width-narrow", "warning",
         "seat width below 0.45 m is narrow (planning hint)");
  if (p.sections.size() > 1 && p.aisleWidthM < 0.90)
    diag("aisle-narrow", "warning",
         "aisle below 0.90 m is narrow (planning hint, not egress code)");
  if (p.firstRowZM < 1.5)
    diag("first-row-close", "info",
         "first row is very close to the downstage edge");

  bool curved = p.curvedRows;
  if (curved && p.focalZM >= p.firstRowZM) {
    curved = false;
    diag("curved-fallback", "warning",
         "focal point is not upstage of the first row; straight rows used");
  }

  // Seat centre offsets along the row (arc length when curved).
  double totalWidth = seatsPerRow * p.seatWidthM +
                      static_cast<double>(p.sections.size() - 1) * p.aisleWidthM;
  struct Slot { double offset; int section; int indexInSection; };
  std::vector<Slot> slots;
  double cursor = -totalWidth / 2.0;
  for (std::size_t si = 0; si < p.sections.size(); ++si) {
    for (int i = 0; i < p.sections[si].seatsPerRow; ++i) {
      slots.push_back({cursor + (i + 0.5) * p.seatWidthM,
                       static_cast<int>(si), i});
    }
    cursor += p.sections[si].seatsPerRow * p.seatWidthM + p.aisleWidthM;
  }

  // Numbering per slot (same every row).
  std::vector<int> numbers(slots.size(), 0);
  if (p.numbering == NumberingScheme::Continuous) {
    for (std::size_t i = 0; i < slots.size(); ++i)
      numbers[i] = static_cast<int>(i) + 1;
  } else {
    std::size_t centreLeft = (slots.size() - 1) / 2;
    numbers[centreLeft] = 1;
    int n = 3;
    for (std::size_t i = centreLeft; i-- > 0;) { numbers[i] = n; n += 2; }
    n = 2;
    for (std::size_t i = centreLeft + 1; i < slots.size(); ++i) {
      numbers[i] = n; n += 2;
    }
  }

  plan.seats.reserve(static_cast<std::size_t>(p.rows) * slots.size());
  for (int row = 0; row < p.rows; ++row) {
    double rowZ = p.firstRowZM + row * p.rowDepthM;
    double floorY = p.firstRowFloorYM + row * p.rakePerRowM;
    double stagger = (p.staggerRows && row % 2 == 1) ? p.seatWidthM / 2 : 0;
    std::string label = rowLabelFor(row, p.skipRowLettersIO);
    for (std::size_t i = 0; i < slots.size(); ++i) {
      Seat s;
      s.rowLabel = label;
      s.rowIndex = row;
      s.number = numbers[i];
      s.section = p.sections[static_cast<std::size_t>(slots[i].section)].name;
      double offset = slots[i].offset + stagger;
      if (curved) {
        double radius = rowZ - p.focalZM;
        double theta = offset / radius;
        s.position = {radius * std::sin(theta), floorY,
                      p.focalZM + radius * std::cos(theta)};
      } else {
        s.position = {offset, floorY, rowZ};
      }
      plan.seats.push_back(std::move(s));
    }
  }
  if (curved && !slots.empty()) {
    double radius = p.firstRowZM - p.focalZM;
    double maxTheta = std::abs(slots.back().offset) / radius;
    if (maxTheta > 1.2)
      diag("curved-wrap", "warning",
           "arc rows wrap far around the focal point (planning hint)");
  }
  if (p.venueWidthM > 0) {
    int beyond = 0;
    for (const auto& s : plan.seats)
      if (std::abs(s.position.x) + p.seatWidthM / 2 > p.venueWidthM / 2)
        ++beyond;
    if (beyond > 0)
      diag("seats-beyond-venue", "warning",
           std::to_string(beyond) +
               " seats extend beyond the entered venue width");
  }

  // Wheelchair spaces next to aisles (then row ends), companions inward.
  auto convertRow = [&](int row, int wanted) {
    if (wanted <= 0) return;
    std::size_t base = static_cast<std::size_t>(row) * slots.size();
    std::vector<std::size_t> aisleAdj, ends;
    for (std::size_t i = 0; i < slots.size(); ++i) {
      bool sectionStart = slots[i].indexInSection == 0;
      bool sectionEnd = slots[i].indexInSection ==
                        p.sections[static_cast<std::size_t>(slots[i].section)]
                                .seatsPerRow - 1;
      bool atAisle = (sectionStart && slots[i].section > 0) ||
                     (sectionEnd && slots[i].section + 1 <
                                        static_cast<int>(p.sections.size()));
      if (atAisle) aisleAdj.push_back(i);
      else if (i == 0 || i + 1 == slots.size()) ends.push_back(i);
    }
    auto byCentre = [&](std::size_t a, std::size_t b) {
      return std::abs(slots[a].offset) < std::abs(slots[b].offset);
    };
    std::sort(aisleAdj.begin(), aisleAdj.end(), byCentre);
    std::sort(ends.begin(), ends.end(), byCentre);
    std::vector<std::size_t> candidates = aisleAdj;
    candidates.insert(candidates.end(), ends.begin(), ends.end());
    int placed = 0;
    std::vector<std::size_t> chosen;
    for (std::size_t i : candidates) {
      if (placed >= wanted) break;
      Seat& s = plan.seats[base + i];
      if (s.kind != SeatKind::Standard) continue;
      s.kind = SeatKind::WheelchairSpace;
      chosen.push_back(i);
      ++placed;
    }
    if (placed < wanted)
      diag("wheelchair-shortfall", "warning",
           "only " + std::to_string(placed) + " of " +
               std::to_string(wanted) +
               " requested wheelchair spaces fit aisle/end positions in row " +
               rowLabelFor(row, p.skipRowLettersIO));
    for (std::size_t i : chosen) {
      bool sectionStart = slots[i].indexInSection == 0;
      long nb = sectionStart ? static_cast<long>(i) + 1
                             : static_cast<long>(i) - 1;
      if (nb < 0 || nb >= static_cast<long>(slots.size())) continue;
      if (slots[static_cast<std::size_t>(nb)].section != slots[i].section)
        continue;
      Seat& s = plan.seats[base + static_cast<std::size_t>(nb)];
      if (s.kind == SeatKind::Standard) s.kind = SeatKind::Companion;
    }
  };
  if (p.rows == 1) {
    convertRow(0, p.wheelchairFirstRow + p.wheelchairLastRow);
  } else {
    convertRow(0, p.wheelchairFirstRow);
    convertRow(p.rows - 1, p.wheelchairLastRow);
  }
  return plan;
}

int SeatingPlan::capacity() const { return static_cast<int>(seats.size()); }
int SeatingPlan::sellable() const {
  return capacity() - countKind(SeatKind::Blocked);
}
int SeatingPlan::countKind(SeatKind k) const {
  int n = 0;
  for (const auto& s : seats) if (s.kind == k) ++n;
  return n;
}
int SeatingPlan::countSection(const std::string& name) const {
  int n = 0;
  for (const auto& s : seats) if (eqCi(s.section, name)) ++n;
  return n;
}
int SeatingPlan::countZone(const std::string& zone) const {
  int n = 0;
  for (const auto& s : seats) if (eqCi(s.zone, zone)) ++n;
  return n;
}
const Seat* SeatingPlan::find(const std::string& rowLabel, int number) const {
  for (const auto& s : seats)
    if (eqCi(s.rowLabel, rowLabel) && s.number == number) return &s;
  return nullptr;
}
modules::Aabb SeatingPlan::bounds() const {
  modules::Aabb b;
  for (const auto& s : seats) if (s.finite()) b.expand(s.position);
  return b;
}

double seatDistanceM(const Seat& s, Vec3 stagePoint, double eyeHeightM) {
  if (!s.finite() || !fin(stagePoint.x) || !fin(stagePoint.y) ||
      !fin(stagePoint.z) || !fin(eyeHeightM))
    return 0;
  Vec3 eye{s.position.x, s.position.y + eyeHeightM, s.position.z};
  return (eye - stagePoint).length();
}
double seatOffAxisDeg(const Seat& s) {
  if (!s.finite()) return 0;
  return modules::rad2deg(std::atan2(std::abs(s.position.x), s.position.z));
}
double seatStageAngleDeg(const Seat& s, double stageWidthM) {
  if (!s.finite() || !fin(stageWidthM) || stageWidthM <= 0) return 0;
  Vec3 a{-stageWidthM / 2 - s.position.x, 0, -s.position.z};
  Vec3 b{stageWidthM / 2 - s.position.x, 0, -s.position.z};
  double la = a.length(), lb = b.length();
  if (la < 1e-12 || lb < 1e-12) return 0;
  double c = modules::clampd(a.dot(b) / (la * lb), -1.0, 1.0);
  return modules::rad2deg(std::acos(c));
}
std::string explainSeat(const Seat& s, double stageWidthM) {
  char buf[256];
  std::snprintf(buf, sizeof buf,
                "Seat %s (%s, %s): %.1f m from stage centre point, "
                "%.0f deg off axis, stage subtends %.0f deg",
                s.label().c_str(), s.section.c_str(), toString(s.kind),
                seatDistanceM(s, {0, 1.6, -3.0}), seatOffAxisDeg(s),
                seatStageAngleDeg(s, stageWidthM));
  return buf;
}
HouseExtremes houseExtremes(const SeatingPlan& plan, Vec3 stagePoint) {
  HouseExtremes h;
  for (const auto& s : plan.seats) {
    if (!s.finite()) continue;
    double d = seatDistanceM(s, stagePoint);
    if (!h.valid || d < h.nearestM) {
      h.nearestM = d;
      h.nearestLabel = s.label();
    }
    if (!h.valid || d > h.farthestM) {
      h.farthestM = d;
      h.farthestLabel = s.label();
    }
    h.maxOffAxisDeg = std::max(h.maxOffAxisDeg, seatOffAxisDeg(s));
    h.valid = true;
  }
  return h;
}
std::vector<std::pair<std::string, int>> assignZones(
    SeatingPlan& plan, const std::vector<ZoneBand>& bands, Vec3 stagePoint) {
  std::vector<std::pair<std::string, int>> counts;
  std::vector<const ZoneBand*> valid;
  for (const auto& b : bands) {
    if (!fin(b.maxDistanceM) || b.name.empty()) continue;
    valid.push_back(&b);
    counts.push_back({b.name, 0});
  }
  for (auto& s : plan.seats) {
    s.zone.clear();
    double d = seatDistanceM(s, stagePoint);
    for (std::size_t i = 0; i < valid.size(); ++i) {
      if (d <= valid[i]->maxDistanceM) {
        s.zone = valid[i]->name;
        counts[i].second++;
        break;
      }
    }
  }
  return counts;
}

// ------------------------------------------------------------ persistence
std::string SeatingPlan::toJson() const {
  const SeatingParams& p = params;
  std::string out = "{\"format\":\"lumen-stage7-seating\",\"version\":1,";
  out += "\"params\":{\"rows\":" + std::to_string(p.rows) + ",\"sections\":[";
  for (std::size_t i = 0; i < p.sections.size(); ++i) {
    if (i) out += ",";
    out += "{\"name\":" + jsonStr(p.sections[i].name) +
           ",\"seatsPerRow\":" + std::to_string(p.sections[i].seatsPerRow) +
           "}";
  }
  out += "],\"firstRowZM\":" + jsonNum(p.firstRowZM) +
         ",\"rowDepthM\":" + jsonNum(p.rowDepthM) +
         ",\"seatWidthM\":" + jsonNum(p.seatWidthM) +
         ",\"aisleWidthM\":" + jsonNum(p.aisleWidthM) +
         ",\"rakePerRowM\":" + jsonNum(p.rakePerRowM) +
         ",\"firstRowFloorYM\":" + jsonNum(p.firstRowFloorYM) +
         ",\"curvedRows\":" + std::string(p.curvedRows ? "true" : "false") +
         ",\"focalZM\":" + jsonNum(p.focalZM) +
         ",\"staggerRows\":" + std::string(p.staggerRows ? "true" : "false") +
         ",\"skipRowLettersIO\":" +
         std::string(p.skipRowLettersIO ? "true" : "false") +
         ",\"numbering\":" + jsonStr(toString(p.numbering)) +
         ",\"wheelchairFirstRow\":" + std::to_string(p.wheelchairFirstRow) +
         ",\"wheelchairLastRow\":" + std::to_string(p.wheelchairLastRow) +
         ",\"venueWidthM\":" + jsonNum(p.venueWidthM) + "},\"seats\":[";
  for (std::size_t i = 0; i < seats.size(); ++i) {
    const Seat& s = seats[i];
    if (i) out += ",";
    out += "{\"rowLabel\":" + jsonStr(s.rowLabel) +
           ",\"rowIndex\":" + std::to_string(s.rowIndex) +
           ",\"number\":" + std::to_string(s.number) +
           ",\"section\":" + jsonStr(s.section) +
           ",\"kind\":" + jsonStr(toString(s.kind)) +
           ",\"x\":" + jsonNum(s.position.x) +
           ",\"y\":" + jsonNum(s.position.y) +
           ",\"z\":" + jsonNum(s.position.z) +
           ",\"zone\":" + jsonStr(s.zone) + "}";
  }
  return out + "]}";
}
bool SeatingPlan::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* seatsJ = root->find("seats");
  if (!seatsJ || seatsJ->type != detail::Json::Type::Arr) {
    if (error) *error = "missing seats array";
    return false;
  }
  SeatingPlan tmp;
  if (const detail::Json* pj = root->find("params")) {
    SeatingParams& p = tmp.params;
    p.rows = static_cast<int>(pj->getNum("rows", p.rows));
    if (const detail::Json* secs = pj->find("sections");
        secs && secs->type == detail::Json::Type::Arr && !secs->arr.empty()) {
      p.sections.clear();
      for (const auto& sj : secs->arr)
        p.sections.push_back(
            {sj.getStr("name", "Section"),
             static_cast<int>(sj.getNum("seatsPerRow", 10))});
    }
    p.firstRowZM = pj->getNum("firstRowZM", p.firstRowZM);
    p.rowDepthM = pj->getNum("rowDepthM", p.rowDepthM);
    p.seatWidthM = pj->getNum("seatWidthM", p.seatWidthM);
    p.aisleWidthM = pj->getNum("aisleWidthM", p.aisleWidthM);
    p.rakePerRowM = pj->getNum("rakePerRowM", p.rakePerRowM);
    p.firstRowFloorYM = pj->getNum("firstRowFloorYM", p.firstRowFloorYM);
    p.curvedRows = pj->getBool("curvedRows", p.curvedRows);
    p.focalZM = pj->getNum("focalZM", p.focalZM);
    p.staggerRows = pj->getBool("staggerRows", p.staggerRows);
    p.skipRowLettersIO = pj->getBool("skipRowLettersIO", p.skipRowLettersIO);
    if (auto scheme = numberingSchemeFromString(
            pj->getStr("numbering", toString(p.numbering))))
      p.numbering = *scheme;
    p.wheelchairFirstRow =
        static_cast<int>(pj->getNum("wheelchairFirstRow", 0));
    p.wheelchairLastRow = static_cast<int>(pj->getNum("wheelchairLastRow", 0));
    p.venueWidthM = pj->getNum("venueWidthM", p.venueWidthM);
  }
  for (const auto& j : seatsJ->arr) {
    Seat s;
    s.rowLabel = j.getStr("rowLabel");
    s.rowIndex = static_cast<int>(j.getNum("rowIndex", 0));
    s.number = static_cast<int>(j.getNum("number", 0));
    s.section = j.getStr("section");
    auto kind = seatKindFromString(j.getStr("kind", "Standard"));
    if (!kind) { if (error) *error = "unknown seat kind"; return false; }
    s.kind = *kind;
    s.position = {j.getNum("x", 0), j.getNum("y", 0), j.getNum("z", 0)};
    s.zone = j.getStr("zone");
    if (s.rowLabel.empty() || !s.finite()) {
      if (error) *error = "invalid seat in JSON";
      return false;
    }
    tmp.seats.push_back(std::move(s));
  }
  *this = std::move(tmp);
  return true;
}
std::string SeatingPlan::seatsCsv() const {
  std::string out = std::string("# ") + kSeatingDisclaimer + "\n";
  out += "row,number,section,kind,x_m,y_m,z_m,zone\n";
  for (const auto& s : seats) {
    out += csvCell(s.rowLabel) + "," + std::to_string(s.number) + "," +
           csvCell(s.section) + "," + toString(s.kind) + "," +
           num(s.position.x) + "," + num(s.position.y) + "," +
           num(s.position.z) + "," + csvCell(s.zone) + "\n";
  }
  return out;
}
std::string SeatingPlan::seatMapText() const {
  if (seats.empty()) return "";
  int maxRow = 0;
  for (const auto& s : seats) maxRow = std::max(maxRow, s.rowIndex);
  std::string out;
  for (int row = maxRow; row >= 0; --row) {
    std::string line;
    std::string label;
    std::string prevSection;
    bool first = true;
    for (const auto& s : seats) {
      if (s.rowIndex != row) continue;
      label = s.rowLabel;
      if (!first && s.section != prevSection) line += "  ";
      first = false;
      prevSection = s.section;
      switch (s.kind) {
        case SeatKind::Standard: line += '.'; break;
        case SeatKind::WheelchairSpace: line += 'W'; break;
        case SeatKind::Companion: line += 'C'; break;
        case SeatKind::Blocked: line += 'X'; break;
      }
    }
    out += label + " " + line + "\n";
  }
  out += "   [stage]\n";
  return out;
}

} // namespace lumen::stage7
