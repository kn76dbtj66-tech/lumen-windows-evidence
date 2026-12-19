// LUMEN stage5 — focus sessions/presets/coverage. See focus.hpp.
#include "lumen/stage5/focus.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace lumen::stage5 {
using namespace detail;
namespace {
std::string fmt(const char* f, double v) {
  char b[64]; std::snprintf(b, sizeof b, f, v); return b;
}
std::string csvEsc(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string o = "\"";
  for (char c : s) { if (c == '"') o += "\"\""; else o += c; }
  return o + "\"";
}
std::string entryJson(const FocusPresetEntry& e) {
  return "{\"fixtureId\":" + std::to_string(e.fixtureId) +
      ",\"focusId\":" + std::to_string(e.focusId) +
      ",\"fixtureLabel\":" + jsonStr(e.fixtureLabel) +
      ",\"focusName\":" + jsonStr(e.focusName) +
      ",\"panDeg\":" + jsonNum(e.panDeg) +
      ",\"tiltDeg\":" + jsonNum(e.tiltDeg) +
      ",\"throwM\":" + jsonNum(e.throwM) +
      ",\"poolDiameterM\":" + jsonNum(e.poolDiameterM) +
      ",\"reachable\":" + (e.reachable ? "true" : "false") +
      ",\"gelOrColor\":" + jsonStr(e.gelOrColor) +
      ",\"notes\":" + jsonStr(e.notes) + "}";
}
FocusPresetEntry entryFromJson(const Json& j) {
  FocusPresetEntry e;
  e.fixtureId = std::uint64_t(j.getNum("fixtureId"));
  e.focusId = std::uint64_t(j.getNum("focusId"));
  e.fixtureLabel = j.getStr("fixtureLabel");
  e.focusName = j.getStr("focusName");
  e.panDeg = j.getNum("panDeg"); e.tiltDeg = j.getNum("tiltDeg");
  e.throwM = j.getNum("throwM"); e.poolDiameterM = j.getNum("poolDiameterM");
  e.reachable = j.getBool("reachable");
  e.gelOrColor = j.getStr("gelOrColor"); e.notes = j.getStr("notes");
  return e;
}
std::string presetJson(const FocusPreset& p) {
  std::string s = "{\"id\":" + std::to_string(p.id) + ",\"name\":" +
      jsonStr(p.name) + ",\"notes\":" + jsonStr(p.notes) + ",\"entries\":[";
  bool first = true;
  for (auto& e : p.entries) { if (!first) s += ","; first = false; s += entryJson(e); }
  return s + "]}";
}
} // namespace

const FocusPresetEntry* FocusPreset::entryFor(std::uint64_t fixtureId) const {
  for (auto& e : entries) if (e.fixtureId == fixtureId) return &e;
  return nullptr;
}

FocusPreset captureFocusPreset(const std::string& name,
                               const stage4::FocusBook& focus,
                               const stage4::PlacementBook& book,
                               bool includeUnreachable) {
  FocusPreset preset; preset.name = name;
  for (auto& a : focus.assignments()) {
    const auto* f = book.fixture(a.fixtureId);
    const auto* p = focus.point(a.focusId);
    FocusPresetEntry e;
    e.fixtureId = a.fixtureId; e.focusId = a.focusId;
    e.fixtureLabel = f ? f->label : "(missing fixture)";
    e.focusName = p ? p->name : "(missing focus)";
    e.gelOrColor = a.gelOrColor; e.notes = a.notes;
    if (f && p) {
      auto sol = stage4::solveFocus(*f, *p, a.limits);
      e.panDeg = sol.panRelativeDeg; e.tiltDeg = sol.tiltDeg;
      e.throwM = sol.throwM; e.poolDiameterM = sol.poolDiameterM;
      e.reachable = sol.valid && sol.panReachable && sol.tiltReachable;
    }
    if (e.reachable || includeUnreachable) preset.entries.push_back(std::move(e));
  }
  return preset;
}

RecallReport recallFocusPreset(const FocusPreset& preset,
                               stage4::PlacementBook& book,
                               bool includeLocked) {
  RecallReport r;
  for (auto& e : preset.entries) {
    auto* f = book.fixture(e.fixtureId);
    if (!f) { ++r.missingFixture; continue; }
    if (f->locked && !includeLocked) { ++r.skippedLocked; continue; }
    if (!std::isfinite(e.panDeg) || !std::isfinite(e.tiltDeg)) {
      ++r.unreachable; continue;  // never poison a fixture pose with NaN
    }
    f->panDeg = e.panDeg; f->tiltDeg = e.tiltDeg;
    ++r.applied; r.appliedIds.push_back(e.fixtureId);
    if (!e.reachable) ++r.unreachable;
  }
  return r;
}

FocusPreset interpolateFocusPresets(const FocusPreset& a, const FocusPreset& b,
                                    double t01, const std::string& name) {
  double t = std::isfinite(t01) ? std::clamp(t01, 0.0, 1.0) : 0.0;
  FocusPreset out;
  out.name = name.empty() ? a.name + " -> " + b.name : name;
  std::map<std::uint64_t, bool> seen;
  for (auto& ea : a.entries) {
    seen[ea.fixtureId] = true;
    const auto* eb = b.entryFor(ea.fixtureId);
    if (!eb) { out.entries.push_back(ea); continue; }
    FocusPresetEntry e = ea;
    double panDelta = stage4::wrapDeg180(eb->panDeg - ea.panDeg);
    e.panDeg = stage4::wrapDeg180(ea.panDeg + panDelta * t);
    e.tiltDeg = modules::lerp(ea.tiltDeg, eb->tiltDeg, t);
    e.throwM = modules::lerp(ea.throwM, eb->throwM, t);
    e.poolDiameterM = modules::lerp(ea.poolDiameterM, eb->poolDiameterM, t);
    e.focusId = t < 0.5 ? ea.focusId : eb->focusId;
    e.focusName = t < 0.5 ? ea.focusName : eb->focusName;
    e.reachable = ea.reachable && eb->reachable;
    out.entries.push_back(std::move(e));
  }
  for (auto& eb : b.entries)
    if (!seen.count(eb.fixtureId)) out.entries.push_back(eb);
  return out;
}

PresetDiff diffFocusPresets(const FocusPreset& a, const FocusPreset& b,
                            double thresholdDeg) {
  PresetDiff d;
  for (auto& ea : a.entries) {
    const auto* eb = b.entryFor(ea.fixtureId);
    if (!eb) { ++d.onlyA; continue; }
    ++d.common;
    double pan = std::abs(stage4::wrapDeg180(eb->panDeg - ea.panDeg));
    double tilt = std::abs(eb->tiltDeg - ea.tiltDeg);
    d.maxPanDeltaDeg = std::max(d.maxPanDeltaDeg, pan);
    d.maxTiltDeltaDeg = std::max(d.maxTiltDeltaDeg, tilt);
    if (pan > thresholdDeg || tilt > thresholdDeg) {
      ++d.changed; d.changedFixtureIds.push_back(ea.fixtureId);
    }
  }
  for (auto& eb : b.entries) if (!a.entryFor(eb.fixtureId)) ++d.onlyB;
  return d;
}

// ------------------------------------------------------------------- book
bool FocusPresetBook::addPreset(FocusPreset p) {
  if (p.name.empty() || presetByName(p.name)) return false;
  if (p.id == 0) p.id = nextId_;
  if (preset(p.id)) return false;
  nextId_ = std::max(nextId_, p.id + 1);
  presets_.push_back(std::move(p));
  return true;
}
bool FocusPresetBook::removePreset(std::uint64_t id) {
  for (size_t i = 0; i < presets_.size(); ++i)
    if (presets_[i].id == id) {
      presets_.erase(presets_.begin() + long(i)); return true;
    }
  return false;
}
bool FocusPresetBook::renamePreset(std::uint64_t id, const std::string& name) {
  if (name.empty()) return false;
  const FocusPreset* clash = presetByName(name);
  if (clash && clash->id != id) return false;
  for (auto& p : presets_)
    if (p.id == id) { p.name = name; return true; }
  return false;
}
std::optional<std::uint64_t> FocusPresetBook::duplicatePreset(
    std::uint64_t id, const std::string& newName) {
  const FocusPreset* src = preset(id);
  if (!src || newName.empty() || presetByName(newName)) return std::nullopt;
  FocusPreset copy = *src; copy.id = 0; copy.name = newName;
  if (!addPreset(copy)) return std::nullopt;
  return presets_.back().id;
}
const FocusPreset* FocusPresetBook::preset(std::uint64_t id) const {
  for (auto& p : presets_) if (p.id == id) return &p;
  return nullptr;
}
const FocusPreset* FocusPresetBook::presetByName(const std::string& name) const {
  for (auto& p : presets_)
    if (modules::toLower(p.name) == modules::toLower(name)) return &p;
  return nullptr;
}
std::vector<const FocusPreset*> FocusPresetBook::search(
    const std::string& text) const {
  std::vector<const FocusPreset*> out;
  for (auto& p : presets_) {
    if (text.empty() || modules::containsCi(p.name, text) ||
        modules::containsCi(p.notes, text)) { out.push_back(&p); continue; }
    for (auto& e : p.entries)
      if (modules::containsCi(e.focusName, text) ||
          modules::containsCi(e.fixtureLabel, text)) { out.push_back(&p); break; }
  }
  return out;
}
std::string FocusPresetBook::toJson() const {
  std::string s = "{\"schema\":\"lumen.stage5.focus-presets\",\"version\":1,\"presets\":[";
  bool first = true;
  for (auto& p : presets_) { if (!first) s += ","; first = false; s += presetJson(p); }
  return s + "]}";
}
bool FocusPresetBook::fromJson(const std::string& text, std::string* error) {
  auto j = parseJson(text, error);
  if (!j || j->type != Json::Type::Obj) {
    if (error && error->empty()) *error = "focus preset JSON must be an object";
    return false;
  }
  const Json* arr = j->find("presets");
  if (!arr || arr->type != Json::Type::Arr) {
    if (error) *error = "missing presets array";
    return false;
  }
  FocusPresetBook loaded;
  for (auto& e : arr->arr) {
    FocusPreset p;
    p.id = std::uint64_t(e.getNum("id"));
    p.name = e.getStr("name"); p.notes = e.getStr("notes");
    if (const Json* entries = e.find("entries");
        entries && entries->type == Json::Type::Arr)
      for (auto& en : entries->arr) p.entries.push_back(entryFromJson(en));
    if (!loaded.addPreset(std::move(p))) {
      if (error) *error = "duplicate or empty preset name/id";
    return false;
    }
  }
  *this = std::move(loaded);
  return true;
}
std::string FocusPresetBook::chartCsv(std::uint64_t presetId) const {
  const FocusPreset* p = preset(presetId);
  std::string s = "preset,fixture,focus,pan_deg,tilt_deg,throw_m,pool_m,"
                  "reachable,gel_or_color,notes\n";
  if (!p) return s;
  for (auto& e : p->entries)
    s += csvEsc(p->name) + "," + csvEsc(e.fixtureLabel) + "," +
         csvEsc(e.focusName) + "," + fmt("%.1f", e.panDeg) + "," +
         fmt("%.1f", e.tiltDeg) + "," + fmt("%.2f", e.throwM) + "," +
         fmt("%.2f", e.poolDiameterM) + "," + (e.reachable ? "yes" : "no") +
         "," + csvEsc(e.gelOrColor) + "," + csvEsc(e.notes) + "\n";
  return s;
}

// ---------------------------------------------------------------- session
const char* toString(FocusStepState s) {
  switch (s) {
    case FocusStepState::Pending: return "pending";
    case FocusStepState::Done: return "done";
    case FocusStepState::Skipped: return "skipped";
    case FocusStepState::NeedsAdjust: return "needs-adjust";
  }
  return "pending";
}
std::optional<FocusStepState> focusStepStateFromString(const std::string& s) {
  std::string t = modules::toLower(s);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("done") || has("fatto") || has("ok")) return FocusStepState::Done;
  if (has("skip") || has("salt")) return FocusStepState::Skipped;
  if (has("adjust") || has("ritocc") || has("corregg"))
    return FocusStepState::NeedsAdjust;
  if (has("pend") || has("attesa")) return FocusStepState::Pending;
  return std::nullopt;
}

FocusSession FocusSession::build(const std::string& name,
                                 const stage4::FocusBook& focus,
                                 const stage4::PlacementBook& book) {
  FocusSession session; session.name = name;
  struct Row { FocusStep step; int unit = 0; };
  std::vector<Row> rows;
  for (auto& a : focus.assignments()) {
    const auto* f = book.fixture(a.fixtureId);
    const auto* p = focus.point(a.focusId);
    if (!f || !p) continue;  // session walks real fixtures only
    FocusStep step;
    step.fixtureId = a.fixtureId; step.focusId = a.focusId;
    step.fixtureLabel = f->label; step.focusName = p->name;
    if (const auto* h = book.hang(f->hangPositionId)) step.hangName = h->name;
    auto sol = stage4::solveFocus(*f, *p, a.limits);
    step.panDeg = sol.panRelativeDeg; step.tiltDeg = sol.tiltDeg;
    step.throwM = sol.throwM;
    step.reachable = sol.valid && sol.panReachable && sol.tiltReachable;
    rows.push_back({step, f->unitNumber});
  }
  std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
    if (a.step.hangName != b.step.hangName) return a.step.hangName < b.step.hangName;
    if (a.unit != b.unit) return a.unit < b.unit;
    return a.step.fixtureLabel < b.step.fixtureLabel;
  });
  for (auto& r : rows) session.steps_.push_back(std::move(r.step));
  return session;
}
int FocusSession::mark(std::size_t index, FocusStepState state,
                       const std::string& note) {
  if (index >= steps_.size()) return 0;
  steps_[index].state = state;
  if (!note.empty()) steps_[index].note = note;
  return 1;
}
bool FocusSession::markFixture(std::uint64_t fixtureId, FocusStepState state,
                               const std::string& note) {
  bool any = false;
  for (size_t i = 0; i < steps_.size(); ++i)
    if (steps_[i].fixtureId == fixtureId) { mark(i, state, note); any = true; }
  return any;
}
std::optional<std::size_t> FocusSession::nextPending() const {
  for (size_t i = 0; i < steps_.size(); ++i)
    if (steps_[i].state == FocusStepState::Pending) return i;
  for (size_t i = 0; i < steps_.size(); ++i)
    if (steps_[i].state == FocusStepState::NeedsAdjust) return i;
  return std::nullopt;
}
int FocusSession::count(FocusStepState s) const {
  int n = 0; for (auto& step : steps_) if (step.state == s) ++n; return n;
}
double FocusSession::progress01() const {
  if (steps_.empty()) return 0;
  return double(count(FocusStepState::Done) + count(FocusStepState::Skipped)) /
         double(steps_.size());
}
bool FocusSession::complete() const {
  return !steps_.empty() && count(FocusStepState::Pending) == 0 &&
         count(FocusStepState::NeedsAdjust) == 0;
}
void FocusSession::reset() {
  for (auto& s : steps_) { s.state = FocusStepState::Pending; s.note.clear(); }
}
std::string FocusSession::toJson() const {
  std::string s = "{\"schema\":\"lumen.stage5.focus-session\",\"version\":1,\"name\":" +
      jsonStr(name) + ",\"steps\":[";
  bool first = true;
  for (auto& step : steps_) {
    if (!first) s += ",";
    first = false;
    s += "{\"fixtureId\":" + std::to_string(step.fixtureId) +
        ",\"focusId\":" + std::to_string(step.focusId) +
        ",\"fixtureLabel\":" + jsonStr(step.fixtureLabel) +
        ",\"focusName\":" + jsonStr(step.focusName) +
        ",\"hangName\":" + jsonStr(step.hangName) +
        ",\"panDeg\":" + jsonNum(step.panDeg) +
        ",\"tiltDeg\":" + jsonNum(step.tiltDeg) +
        ",\"throwM\":" + jsonNum(step.throwM) +
        ",\"reachable\":" + (step.reachable ? "true" : "false") +
        ",\"state\":" + jsonStr(toString(step.state)) +
        ",\"note\":" + jsonStr(step.note) + "}";
  }
  return s + "]}";
}
bool FocusSession::fromJson(const std::string& text, std::string* error) {
  auto j = parseJson(text, error);
  if (!j || j->type != Json::Type::Obj) {
    if (error && error->empty()) *error = "focus session JSON must be an object";
    return false;
  }
  const Json* arr = j->find("steps");
  if (!arr || arr->type != Json::Type::Arr) {
    if (error) *error = "missing steps array";
    return false;
  }
  FocusSession loaded; loaded.name = j->getStr("name");
  for (auto& e : arr->arr) {
    FocusStep step;
    step.fixtureId = std::uint64_t(e.getNum("fixtureId"));
    step.focusId = std::uint64_t(e.getNum("focusId"));
    step.fixtureLabel = e.getStr("fixtureLabel");
    step.focusName = e.getStr("focusName");
    step.hangName = e.getStr("hangName");
    step.panDeg = e.getNum("panDeg"); step.tiltDeg = e.getNum("tiltDeg");
    step.throwM = e.getNum("throwM");
    step.reachable = e.getBool("reachable");
    step.state = focusStepStateFromString(e.getStr("state", "pending"))
                     .value_or(FocusStepState::Pending);
    step.note = e.getStr("note");
    loaded.steps_.push_back(std::move(step));
  }
  *this = std::move(loaded);
  return true;
}
std::string FocusSession::checklistCsv() const {
  std::string s = "order,hang,fixture,focus,pan_deg,tilt_deg,throw_m,"
                  "reachable,state,note\n";
  for (size_t i = 0; i < steps_.size(); ++i) {
    const auto& step = steps_[i];
    s += std::to_string(i + 1) + "," + csvEsc(step.hangName) + "," +
         csvEsc(step.fixtureLabel) + "," + csvEsc(step.focusName) + "," +
         fmt("%.1f", step.panDeg) + "," + fmt("%.1f", step.tiltDeg) + "," +
         fmt("%.2f", step.throwM) + "," + (step.reachable ? "yes" : "no") +
         "," + toString(step.state) + "," + csvEsc(step.note) + "\n";
  }
  return s;
}

// --------------------------------------------------------------- coverage
double CoverageGrid::valueAt(int col, int row) const {
  if (col < 0 || row < 0 || col >= cols || row >= rows) return 0;
  return values[size_t(row) * cols + col];
}
CoverageGrid coverageGrid(const stage4::FocusBook& focus,
                          const stage4::PlacementBook& book,
                          double xMin, double xMax, double zMin, double zMax,
                          double spacingM, double threshold, double floorYM) {
  CoverageGrid grid; grid.threshold = threshold;
  if (!(xMax > xMin) || !(zMax > zMin) || !std::isfinite(spacingM) ||
      !std::isfinite(threshold) || !std::isfinite(floorYM))
    return grid;
  if (!(spacingM > 0)) return grid;
  spacingM = std::min(spacingM, 10.0);
  // Cap in double space first: tiny spacing must grow to fit 200x200,
  // never overflow int on the way.
  double colsD = std::floor((xMax - xMin) / spacingM) + 1;
  double rowsD = std::floor((zMax - zMin) / spacingM) + 1;
  grid.cols = colsD >= 200 ? 200 : std::max(1, int(colsD));
  grid.rows = rowsD >= 200 ? 200 : std::max(1, int(rowsD));
  grid.dxM = grid.cols > 1 ? (xMax - xMin) / (grid.cols - 1) : 0;
  grid.dzM = grid.rows > 1 ? (zMax - zMin) / (grid.rows - 1) : 0;
  grid.x0 = xMin; grid.z0 = zMin;
  grid.values.assign(size_t(grid.cols) * grid.rows, 0);

  struct Beam { Vec3 lens, axis; double cosHalf, halfRad; };
  std::vector<Beam> beams;
  for (auto& a : focus.assignments()) {
    const auto* f = book.fixture(a.fixtureId);
    const auto* p = focus.point(a.focusId);
    if (!f || !p || a.limits.beamAngleDeg <= 0 || a.limits.beamAngleDeg >= 180)
      continue;
    Vec3 lens = f->lensPosition();
    Vec3 axis = (p->aimPoint() - lens).normalized();
    if (axis.length() < 0.5) continue;
    double half = modules::deg2rad(a.limits.beamAngleDeg) / 2;
    beams.push_back({lens, axis, std::cos(half), half});
  }
  for (int row = 0; row < grid.rows; ++row)
    for (int col = 0; col < grid.cols; ++col) {
      Vec3 cell{xMin + col * grid.dxM, floorYM, zMin + row * grid.dzM};
      double total = 0;
      for (auto& beam : beams) {
        Vec3 d = cell - beam.lens;
        double dist = d.length();
        if (dist < 1e-6) continue;
        double cosAng = d.dot(beam.axis) / dist;
        if (cosAng < beam.cosHalf) continue;
        double ratio = beam.halfRad > 1e-9
            ? std::acos(std::clamp(cosAng, -1.0, 1.0)) / beam.halfRad : 0;
        total += (100.0 / (dist * dist)) * (1.0 - 0.5 * ratio * ratio);
      }
      grid.values[size_t(row) * grid.cols + col] = total;
    }
  double sum = 0, litSum = 0, litMin = 1e300;
  int lit = 0;
  grid.minValue = grid.values.empty() ? 0 : *std::min_element(
      grid.values.begin(), grid.values.end());
  grid.maxValue = grid.values.empty() ? 0 : *std::max_element(
      grid.values.begin(), grid.values.end());
  for (size_t i = 0; i < grid.values.size(); ++i) {
    double v = grid.values[i];
    sum += v;
    if (v >= threshold) { ++lit; litSum += v; litMin = std::min(litMin, v); }
    else if (grid.darkCells.size() < 500) {
      int col = int(i % size_t(grid.cols)), row = int(i / size_t(grid.cols));
      grid.darkCells.push_back({xMin + col * grid.dxM, floorYM,
                                zMin + row * grid.dzM});
    }
  }
  grid.meanValue = grid.values.empty() ? 0 : sum / grid.values.size();
  grid.litFraction01 = grid.values.empty() ? 0
      : double(lit) / double(grid.values.size());
  grid.uniformity01 = lit > 0 && litSum > 0
      ? std::clamp(litMin / (litSum / lit), 0.0, 1.0) : 0;
  return grid;
}

// ------------------------------------------------------ tracking & balance
TrackReport trackTarget(Vec3 lens, const std::vector<Vec3>& path,
                        double speedMps, double sampleHz,
                        double headSpeedDegS) {
  TrackReport r;
  if (path.empty()) { r.warnings.push_back("empty tracking path"); return r; }
  if (!(speedMps > 0) || !std::isfinite(speedMps)) {
    r.warnings.push_back("tracking speed must be positive"); return r;
  }
  if (!std::isfinite(sampleHz)) sampleHz = 10;
  if (!std::isfinite(headSpeedDegS) || headSpeedDegS <= 0) headSpeedDegS = 180;
  for (auto& pt : path)
    if (!std::isfinite(pt.x) || !std::isfinite(pt.y) || !std::isfinite(pt.z)) {
      r.warnings.push_back("tracking path contains non-finite point");
      return r;
    }
  if (!std::isfinite(lens.x) || !std::isfinite(lens.y) ||
      !std::isfinite(lens.z)) {
    r.warnings.push_back("tracking lens position is non-finite");
    return r;
  }
  sampleHz = std::clamp(sampleHz, 0.1, 240.0);
  std::vector<double> cum{0};
  for (size_t i = 1; i < path.size(); ++i)
    cum.push_back(cum.back() + (path[i] - path[i - 1]).length());
  r.pathLengthM = cum.back();
  r.durationS = r.pathLengthM / speedMps;
  auto posAt = [&](double dist) {
    if (path.size() == 1 || dist <= 0) return path.front();
    if (dist >= r.pathLengthM) return path.back();
    size_t seg = 1;
    while (seg < cum.size() && cum[seg] < dist) ++seg;
    double segLen = cum[seg] - cum[seg - 1];
    double t = segLen > 1e-12 ? (dist - cum[seg - 1]) / segLen : 0;
    return path[seg - 1] + (path[seg] - path[seg - 1]) * t;
  };
  int count = std::max(1, int(std::ceil(r.durationS * sampleHz)) + 1);
  count = std::min(count, 100000);
  for (int i = 0; i < count; ++i) {
    double time = count == 1 ? 0 : r.durationS * i / (count - 1);
    TrackSample s;
    s.timeS = time;
    s.target = posAt(std::min(r.pathLengthM, time * speedMps));
    s.panDeg = stage4::aimYawDeg(lens, s.target);
    s.tiltDeg = stage4::aimTiltDeg(lens, s.target);
    if (!r.samples.empty()) {
      double dt = time - r.samples.back().timeS;
      if (dt > 1e-9) {
        s.panRateDegS = stage4::wrapDeg180(s.panDeg - r.samples.back().panDeg) / dt;
        s.tiltRateDegS = (s.tiltDeg - r.samples.back().tiltDeg) / dt;
      }
    }
    r.maxPanRateDegS = std::max(r.maxPanRateDegS, std::abs(s.panRateDegS));
    r.maxTiltRateDegS = std::max(r.maxTiltRateDegS, std::abs(s.tiltRateDegS));
    r.samples.push_back(s);
  }
  r.exceedsHeadSpeed = r.maxPanRateDegS > headSpeedDegS ||
                       r.maxTiltRateDegS > headSpeedDegS;
  if (r.exceedsHeadSpeed)
    r.warnings.push_back("required pan/tilt rate exceeds the entered head "
                         "speed (" + fmt("%.0f", headSpeedDegS) + " deg/s)");
  if (path.size() == 1)
    r.warnings.push_back("single-point path - target is static");
  return r;
}

double requiredBeamAngleDeg(double throwM, double radiusM) {
  if (!(throwM > 0)) return 180;
  if (!(radiusM > 0)) return 0;
  return 2 * modules::rad2deg(std::atan(radiusM / throwM));
}
bool zoomCanCover(double throwM, double radiusM, double zoomMinDeg,
                  double zoomMaxDeg) {
  if (!(zoomMaxDeg > 0) || !(zoomMinDeg >= 0) || zoomMaxDeg < zoomMinDeg)
    return false;
  // A wider-than-needed beam still covers; only the widest zoom limits us.
  return requiredBeamAngleDeg(throwM, radiusM) <= zoomMaxDeg + 1e-9;
}

std::vector<BalanceRow> balanceFocusPoints(const stage4::FocusBook& focus,
                                           const stage4::PlacementBook& book) {
  std::vector<BalanceRow> rows;
  double dimmest = 1e300;
  for (auto& p : focus.points()) {
    auto cov = focus.coverage(p.id, book);
    BalanceRow row;
    row.focusId = p.id; row.focusName = p.name;
    row.totalRelativeIlluminance = cov.totalRelativeIlluminance;
    row.reachableFixtures = cov.reachable;
    if (cov.totalRelativeIlluminance > 0)
      dimmest = std::min(dimmest, cov.totalRelativeIlluminance);
    rows.push_back(row);
  }
  for (auto& row : rows)
    row.suggestedScale01 = row.totalRelativeIlluminance > 0 && dimmest < 1e299
        ? std::clamp(dimmest / row.totalRelativeIlluminance, 0.0, 1.0) : 1.0;
  return rows;
}

} // namespace lumen::stage5
