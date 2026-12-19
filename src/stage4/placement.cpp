// LUMEN stage4 — fixture placement tools. See placement.hpp.
#include "lumen/stage4/placement.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

namespace lumen::stage4 {
namespace {
bool finite3(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
std::string num(double v) { return detail::jsonNum(v); }
std::string str(const std::string& s) { return detail::jsonStr(s); }
std::string vecJson(Vec3 v) {
  return "[" + num(v.x) + "," + num(v.y) + "," + num(v.z) + "]";
}
Vec3 vecFrom(const detail::Json* j, Vec3 dflt = {}) {
  if (!j || j->type != detail::Json::Type::Arr || j->arr.size() < 3) return dflt;
  return {j->arr[0].num, j->arr[1].num, j->arr[2].num};
}
std::string csvField(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string out = "\"";
  for (char c : s) { if (c == '"') out += "\"\""; else out += c; }
  return out + "\"";
}
std::string fmt(const char* f, double v) {
  char buf[64]; std::snprintf(buf, sizeof buf, f, v); return buf;
}
} // namespace

double wrapDeg180(double deg) {
  if (!std::isfinite(deg)) return 0;
  double d = std::fmod(deg + 180.0, 360.0);
  if (d <= 0) d += 360.0;
  return d - 180.0;
}
double aimYawDeg(Vec3 from, Vec3 to) {
  return wrapDeg180(modules::rad2deg(std::atan2(to.x - from.x, to.z - from.z)));
}
double aimTiltDeg(Vec3 from, Vec3 to) {
  double horiz = std::hypot(to.x - from.x, to.z - from.z);
  return modules::rad2deg(std::atan2(to.y - from.y, horiz));
}

// ---------------------------------------------------------------- hang kinds
const char* toString(HangKind k) {
  switch (k) {
    case HangKind::Truss: return "truss"; case HangKind::Pipe: return "pipe";
    case HangKind::Boom: return "boom"; case HangKind::Floor: return "floor";
    case HangKind::Tower: return "tower"; case HangKind::Foh: return "foh";
    case HangKind::Ladder: return "ladder"; case HangKind::Custom: return "custom";
  }
  return "custom";
}
std::optional<HangKind> hangKindFromString(const std::string& s) {
  std::string v = modules::toLower(s);
  if (v == "truss" || v == "americana" || v == "traliccio") return HangKind::Truss;
  if (v == "pipe" || v == "barra" || v == "tubo") return HangKind::Pipe;
  if (v == "boom" || v == "stativo" || v == "piantana") return HangKind::Boom;
  if (v == "floor" || v == "pavimento" || v == "terra") return HangKind::Floor;
  if (v == "tower" || v == "torre") return HangKind::Tower;
  if (v == "foh" || v == "sala" || v == "platea") return HangKind::Foh;
  if (v == "ladder" || v == "scala") return HangKind::Ladder;
  if (v == "custom" || v == "altro") return HangKind::Custom;
  return std::nullopt;
}
const char* toString(MountKind k) {
  switch (k) {
    case MountKind::Clamp: return "clamp";
    case MountKind::HalfCoupler: return "half-coupler";
    case MountKind::HookClamp: return "hook-clamp";
    case MountKind::FloorStand: return "floor-stand";
    case MountKind::YokeDown: return "yoke-down";
    case MountKind::SafetyBondOnly: return "safety-bond-only";
    case MountKind::Custom: return "custom";
  }
  return "custom";
}
std::optional<MountKind> mountKindFromString(const std::string& s) {
  std::string v = modules::toLower(s);
  if (v == "clamp" || v == "morsetto") return MountKind::Clamp;
  if (v == "half-coupler" || v == "half coupler" || v == "gancio") return MountKind::HalfCoupler;
  if (v == "hook-clamp" || v == "hook clamp") return MountKind::HookClamp;
  if (v == "floor-stand" || v == "floor stand" || v == "base") return MountKind::FloorStand;
  if (v == "yoke-down" || v == "yoke down") return MountKind::YokeDown;
  if (v == "safety-bond-only" || v == "safety") return MountKind::SafetyBondOnly;
  if (v == "custom") return MountKind::Custom;
  return std::nullopt;
}

Vec3 HangPosition::pointAt(double t01) const {
  double t = modules::clamp01(t01);
  return start + (end - start) * t;
}
Vec3 HangPosition::pointAtDistance(double distM) const {
  double len = lengthM();
  if (len < 1e-9) return start;
  return pointAt(distM / len);
}
double HangPosition::closestT(Vec3 p, double* distM) const {
  Vec3 ab = end - start;
  double len2 = ab.dot(ab);
  double t = len2 < 1e-12 ? 0 : modules::clamp01((p - start).dot(ab) / len2);
  if (distM) *distM = (p - pointAt(t)).length();
  return t;
}
bool HangPosition::valid() const {
  if (name.empty() || !finite3(start) || !finite3(end)) return false;
  if (!std::isfinite(trimHeightM) || !std::isfinite(sectionM) || sectionM < 0) return false;
  bool pointKind = kind == HangKind::Floor || kind == HangKind::Tower;
  return pointKind || lengthM() > 1e-6;
}

Aabb PlacedFixture::bounds() const {
  // Yaw-aware XZ extents of the envelope, centred on the lens position.
  double yaw = modules::deg2rad(yawDeg);
  double hx = (std::abs(std::cos(yaw)) * sizeM.x + std::abs(std::sin(yaw)) * sizeM.z) / 2;
  double hz = (std::abs(std::sin(yaw)) * sizeM.x + std::abs(std::cos(yaw)) * sizeM.z) / 2;
  Vec3 c = lensPosition();
  Aabb b;
  b.expand(Vec3{c.x - hx, c.y - sizeM.y / 2, c.z - hz});
  b.expand(Vec3{c.x + hx, c.y + sizeM.y / 2, c.z + hz});
  return b;
}
bool PlacedFixture::valid() const {
  return finite3(position) && finite3(sizeM) && sizeM.x >= 0 && sizeM.y >= 0 &&
         sizeM.z >= 0 && std::isfinite(yawDeg) && std::isfinite(massKg) && massKg >= 0 &&
         std::isfinite(powerW) && powerW >= 0 && universe >= 0 && address >= 0 &&
         address <= 512 && footprint >= 0 && hangT >= -1e-9 && hangT <= 1 + 1e-9;
}

bool PlacementReport::hasErrors() const { return count(PlaceSeverity::Error) > 0; }
int PlacementReport::count(PlaceSeverity s) const {
  int n = 0;
  for (auto& d : diagnostics) if (d.severity == s) ++n;
  return n;
}

// -------------------------------------------------------------------- book
bool PlacementBook::addHang(HangPosition h) {
  if (!h.valid() || hangByName(h.name)) return false;
  if (h.id == 0) h.id = nextHangId_;
  if (hang(h.id)) return false;
  nextHangId_ = std::max(nextHangId_, h.id + 1);
  if (h.trimHeightM == 0) h.trimHeightM = h.start.y;
  hangs_.push_back(std::move(h));
  return true;
}
bool PlacementBook::removeHang(std::uint64_t id, bool detachFixtures) {
  auto it = std::find_if(hangs_.begin(), hangs_.end(),
                         [&](const HangPosition& h) { return h.id == id; });
  if (it == hangs_.end()) return false;
  hangs_.erase(it);
  for (auto& f : fixtures_)
    if (f.hangPositionId == id) {
      if (detachFixtures) f.hangPositionId = 0; // keeps last world position
      else f.hangPositionId = id;               // dangling: validate() flags it
    }
  return true;
}
HangPosition* PlacementBook::hang(std::uint64_t id) {
  for (auto& h : hangs_) if (h.id == id) return &h;
  return nullptr;
}
const HangPosition* PlacementBook::hang(std::uint64_t id) const {
  for (auto& h : hangs_) if (h.id == id) return &h;
  return nullptr;
}
const HangPosition* PlacementBook::hangByName(const std::string& name) const {
  std::string n = modules::toLower(name);
  for (auto& h : hangs_) if (modules::toLower(h.name) == n) return &h;
  return nullptr;
}
PlacedFixture* PlacementBook::fixture(std::uint64_t id) {
  for (auto& f : fixtures_) if (f.id == id) return &f;
  return nullptr;
}
const PlacedFixture* PlacementBook::fixture(std::uint64_t id) const {
  for (auto& f : fixtures_) if (f.id == id) return &f;
  return nullptr;
}
void PlacementBook::syncFromHang(PlacedFixture& f) const {
  if (const HangPosition* h = hang(f.hangPositionId)) {
    f.hangT = modules::clamp01(f.hangT);
    f.position = h->pointAt(f.hangT);
  }
}
int PlacementBook::nextUnitNumber() const {
  int mx = 0;
  for (auto& f : fixtures_) mx = std::max(mx, f.unitNumber);
  return mx + 1;
}
bool PlacementBook::addFixture(PlacedFixture f) {
  if (!f.valid()) return false;
  if (f.hangPositionId != 0 && !hang(f.hangPositionId)) return false;
  if (f.id == 0) f.id = nextFixtureId_;
  if (fixture(f.id)) return false;
  nextFixtureId_ = std::max(nextFixtureId_, f.id + 1);
  if (f.unitNumber == 0) f.unitNumber = nextUnitNumber();
  if (f.label.empty()) {
    char buf[32];
    if (const HangPosition* h = hang(f.hangPositionId))
      std::snprintf(buf, sizeof buf, "%s-%02d", h->name.c_str(), f.unitNumber);
    else
      std::snprintf(buf, sizeof buf, "FX-%02d", f.unitNumber);
    f.label = buf;
  }
  syncFromHang(f);
  fixtures_.push_back(std::move(f));
  return true;
}
bool PlacementBook::removeFixture(std::uint64_t id) {
  auto it = std::find_if(fixtures_.begin(), fixtures_.end(),
                         [&](const PlacedFixture& f) { return f.id == id; });
  if (it == fixtures_.end()) return false;
  fixtures_.erase(it);
  return true;
}
std::vector<const PlacedFixture*> PlacementBook::onHang(std::uint64_t hangId) const {
  std::vector<const PlacedFixture*> out;
  for (auto& f : fixtures_) if (f.hangPositionId == hangId) out.push_back(&f);
  std::sort(out.begin(), out.end(),
            [](const PlacedFixture* a, const PlacedFixture* b) { return a->hangT < b->hangT; });
  return out;
}
std::vector<const PlacedFixture*> PlacementBook::filter(const PlacementFilter& flt) const {
  std::vector<const PlacedFixture*> out;
  for (auto& f : fixtures_) {
    if (flt.hangPositionId && f.hangPositionId != flt.hangPositionId) continue;
    if (flt.universe >= 0 && f.universe != flt.universe) continue;
    if (flt.onlyUnpatched && f.patched()) continue;
    if (flt.onlyVisible && !f.visible) continue;
    if (!flt.text.empty() && !modules::containsCi(f.label, flt.text) &&
        !modules::containsCi(f.model, flt.text) &&
        !modules::containsCi(f.purpose, flt.text)) continue;
    out.push_back(&f);
  }
  return out;
}

// ------------------------------------------------------------------- tools
std::vector<std::uint64_t> PlacementBook::hangRow(std::uint64_t hangId,
                                                  const PlacedFixture& tmpl, int count,
                                                  double marginM) {
  std::vector<std::uint64_t> ids;
  const HangPosition* h = hang(hangId);
  if (!h || count <= 0) return ids;
  double len = h->lengthM();
  double margin = modules::clampd(marginM, 0, len / 2);
  for (int i = 0; i < count; ++i) {
    double dist = count == 1 ? len / 2
                             : margin + (len - 2 * margin) * i / (count - 1);
    PlacedFixture f = tmpl;
    f.id = 0; f.unitNumber = 0; f.label.clear();
    f.hangPositionId = hangId;
    f.hangT = len > 1e-9 ? dist / len : 0;
    if (addFixture(f)) ids.push_back(fixtures_.back().id);
  }
  return ids;
}
std::vector<std::uint64_t> PlacementBook::hangSpaced(std::uint64_t hangId,
                                                     const PlacedFixture& tmpl, int count,
                                                     double spacingM, double firstDistM) {
  std::vector<std::uint64_t> ids;
  const HangPosition* h = hang(hangId);
  if (!h || count <= 0 || spacingM < 0) return ids;
  double len = h->lengthM();
  for (int i = 0; i < count; ++i) {
    double dist = firstDistM + spacingM * i;
    if (dist > len + 1e-9) break; // never place past the end of the truss
    PlacedFixture f = tmpl;
    f.id = 0; f.unitNumber = 0; f.label.clear();
    f.hangPositionId = hangId;
    f.hangT = len > 1e-9 ? dist / len : 0;
    if (addFixture(f)) ids.push_back(fixtures_.back().id);
  }
  return ids;
}
std::vector<std::uint64_t> PlacementBook::arrayLinear(const PlacedFixture& tmpl, Vec3 start,
                                                      Vec3 step, int count) {
  std::vector<std::uint64_t> ids;
  for (auto& p : stage2::distributeLinear(start, step, count)) {
    PlacedFixture f = tmpl;
    f.id = 0; f.unitNumber = 0; f.label.clear(); f.hangPositionId = 0;
    f.position = p.position; f.yawDeg = wrapDeg180(tmpl.yawDeg + p.rotationYDeg);
    if (addFixture(f)) ids.push_back(fixtures_.back().id);
  }
  return ids;
}
std::vector<std::uint64_t> PlacementBook::arrayArc(const PlacedFixture& tmpl, Vec3 center,
                                                   double radiusM, double startDeg,
                                                   double endDeg, int count, bool faceCenter) {
  std::vector<std::uint64_t> ids;
  for (int i = 0; i < count; ++i) {
    double t = count == 1 ? 0.5 : double(i) / (count - 1);
    double ang = modules::deg2rad(startDeg + (endDeg - startDeg) * t);
    // Angle measured like yaw: 0 = +Z from center, positive toward +X.
    Vec3 pos{center.x + radiusM * std::sin(ang), center.y,
             center.z + radiusM * std::cos(ang)};
    PlacedFixture f = tmpl;
    f.id = 0; f.unitNumber = 0; f.label.clear(); f.hangPositionId = 0;
    f.position = pos;
    f.yawDeg = faceCenter ? aimYawDeg(pos, center) : tmpl.yawDeg;
    if (addFixture(f)) ids.push_back(fixtures_.back().id);
  }
  return ids;
}
std::vector<std::uint64_t> PlacementBook::arrayGrid(const PlacedFixture& tmpl, Vec3 origin,
                                                    int cols, int rows, double dxM, double dzM) {
  std::vector<std::uint64_t> ids;
  for (auto& p : stage2::distributeGrid(origin, cols, rows, dxM, dzM)) {
    PlacedFixture f = tmpl;
    f.id = 0; f.unitNumber = 0; f.label.clear(); f.hangPositionId = 0;
    f.position = p.position;
    if (addFixture(f)) ids.push_back(fixtures_.back().id);
  }
  return ids;
}
std::vector<std::uint64_t> PlacementBook::duplicate(const std::vector<std::uint64_t>& ids,
                                                    Vec3 offset, bool keepPatch) {
  std::vector<std::uint64_t> out;
  std::vector<PlacedFixture> copies;
  for (auto id : ids) if (const PlacedFixture* f = fixture(id)) copies.push_back(*f);
  for (auto f : copies) {
    f.id = 0; f.unitNumber = 0; f.label.clear(); f.locked = false;
    if (!keepPatch) { f.channel = 0; f.universe = 0; f.address = 0; }
    if (f.hangPositionId != 0) {
      // Offset along the hang line by the offset's projection; a purely
      // perpendicular offset detaches the copy to free placement.
      const HangPosition* h = hang(f.hangPositionId);
      Vec3 dir = h ? (h->end - h->start).normalized() : Vec3{};
      double along = offset.dot(dir);
      Vec3 perp = offset - dir * along;
      if (h && perp.length() < 1e-9 && h->lengthM() > 1e-9) {
        f.hangT = modules::clamp01(f.hangT + along / h->lengthM());
      } else {
        f.hangPositionId = 0;
        f.position = f.position + offset;
      }
    } else {
      f.position = f.position + offset;
    }
    if (addFixture(f)) out.push_back(fixtures_.back().id);
  }
  return out;
}
int PlacementBook::mirrorX(const std::vector<std::uint64_t>& ids, double mirrorXM,
                           bool includeLocked) {
  int n = 0;
  for (auto id : ids) {
    PlacedFixture* f = fixture(id);
    if (!f || (f->locked && !includeLocked)) continue;
    f->position.x = 2 * mirrorXM - f->position.x;
    f->yawDeg = wrapDeg180(-f->yawDeg);
    f->panDeg = wrapDeg180(-f->panDeg);
    if (f->hangPositionId != 0) {
      // Re-project onto the hang line; if the mirrored point is off the line
      // the fixture detaches rather than silently sliding somewhere wrong.
      const HangPosition* h = hang(f->hangPositionId);
      double dist = 0;
      double t = h ? h->closestT(f->position, &dist) : 0;
      if (h && dist < 1e-6) { f->hangT = t; syncFromHang(*f); }
      else f->hangPositionId = 0;
    }
    ++n;
  }
  return n;
}
int PlacementBook::nudge(const std::vector<std::uint64_t>& ids, Vec3 delta, bool includeLocked) {
  int n = 0;
  for (auto id : ids) {
    PlacedFixture* f = fixture(id);
    if (!f || (f->locked && !includeLocked)) continue;
    if (f->hangPositionId != 0) {
      const HangPosition* h = hang(f->hangPositionId);
      Vec3 dir = h ? (h->end - h->start).normalized() : Vec3{};
      double along = delta.dot(dir);
      Vec3 perp = delta - dir * along;
      if (h && perp.length() < 1e-9 && h->lengthM() > 1e-9) {
        f->hangT = modules::clamp01(f->hangT + along / h->lengthM());
        syncFromHang(*f);
      } else {
        f->hangPositionId = 0;
        f->position = f->position + delta;
      }
    } else {
      f->position = f->position + delta;
    }
    ++n;
  }
  return n;
}
int PlacementBook::rotateYaw(const std::vector<std::uint64_t>& ids, double deltaDeg,
                             bool includeLocked) {
  int n = 0;
  for (auto id : ids) {
    PlacedFixture* f = fixture(id);
    if (!f || (f->locked && !includeLocked)) continue;
    f->yawDeg = wrapDeg180(f->yawDeg + deltaDeg);
    ++n;
  }
  return n;
}
int PlacementBook::aimAt(const std::vector<std::uint64_t>& ids, Vec3 target, bool includeLocked) {
  int n = 0;
  for (auto id : ids) {
    PlacedFixture* f = fixture(id);
    if (!f || (f->locked && !includeLocked)) continue;
    f->yawDeg = aimYawDeg(f->lensPosition(), target);
    f->tiltDeg = aimTiltDeg(f->lensPosition(), target);
    f->panDeg = 0;
    ++n;
  }
  return n;
}
int PlacementBook::snap(const std::vector<std::uint64_t>& ids, double gridM, bool includeLocked) {
  if (gridM <= 0) return 0;
  int n = 0;
  auto snap1 = [&](double v) { return std::round(v / gridM) * gridM; };
  for (auto id : ids) {
    PlacedFixture* f = fixture(id);
    if (!f || (f->locked && !includeLocked)) continue;
    if (f->hangPositionId != 0) {
      const HangPosition* h = hang(f->hangPositionId);
      if (h && h->lengthM() > 1e-9) {
        double dist = snap1(f->hangT * h->lengthM());
        f->hangT = modules::clamp01(dist / h->lengthM());
        syncFromHang(*f);
      }
    } else {
      f->position = {snap1(f->position.x), snap1(f->position.y), snap1(f->position.z)};
    }
    ++n;
  }
  return n;
}
bool PlacementBook::slideAlongHang(std::uint64_t fixtureId, double t01) {
  PlacedFixture* f = fixture(fixtureId);
  if (!f || f->locked || f->hangPositionId == 0) return false;
  f->hangT = modules::clamp01(t01);
  syncFromHang(*f);
  return true;
}
bool PlacementBook::moveFixtureTo(std::uint64_t fixtureId, Vec3 world) {
  PlacedFixture* f = fixture(fixtureId);
  if (!f || f->locked || !finite3(world)) return false;
  f->hangPositionId = 0;
  f->position = world;
  return true;
}
int PlacementBook::refreshHangPositions(std::uint64_t hangId) {
  int n = 0;
  for (auto& f : fixtures_)
    if (f.hangPositionId == hangId) { syncFromHang(f); ++n; }
  return n;
}
int PlacementBook::distributeOnHang(std::uint64_t hangId, double marginM) {
  const HangPosition* h = hang(hangId);
  if (!h) return 0;
  auto row = onHang(hangId);
  std::vector<PlacedFixture*> movable;
  for (auto* cf : row) {
    PlacedFixture* f = fixture(cf->id);
    if (f && !f->locked) movable.push_back(f);
  }
  if (movable.empty()) return 0;
  double len = h->lengthM();
  double margin = modules::clampd(marginM, 0, len / 2);
  for (size_t i = 0; i < movable.size(); ++i) {
    double dist = movable.size() == 1 ? len / 2
        : margin + (len - 2 * margin) * double(i) / (movable.size() - 1);
    movable[i]->hangT = len > 1e-9 ? dist / len : 0;
    syncFromHang(*movable[i]);
  }
  return int(movable.size());
}
int PlacementBook::align(const std::vector<std::uint64_t>& ids, int axis, AlignMode mode,
                         bool includeLocked) {
  if (axis < 0 || axis > 2) return 0;
  std::vector<PlacedFixture*> sel;
  for (auto id : ids) {
    PlacedFixture* f = fixture(id);
    if (f && f->hangPositionId == 0 && (!f->locked || includeLocked)) sel.push_back(f);
  }
  if (sel.size() < 2) return 0;
  auto coord = [&](const PlacedFixture* f) {
    return axis == 0 ? f->position.x : axis == 1 ? f->position.y : f->position.z;
  };
  double target = coord(sel[0]);
  if (mode == AlignMode::Mean) {
    double sum = 0; for (auto* f : sel) sum += coord(f);
    target = sum / sel.size();
  } else {
    for (auto* f : sel)
      target = mode == AlignMode::Min ? std::min(target, coord(f))
                                      : std::max(target, coord(f));
  }
  for (auto* f : sel) {
    if (axis == 0) f->position.x = target;
    else if (axis == 1) f->position.y = target;
    else f->position.z = target;
  }
  return int(sel.size());
}
int PlacementBook::renumber(const std::vector<std::uint64_t>& ids, int startAt,
                            NumberOrder order, const std::string& labelPrefix) {
  std::vector<PlacedFixture*> sel;
  for (auto id : ids) if (PlacedFixture* f = fixture(id)) sel.push_back(f);
  std::sort(sel.begin(), sel.end(), [&](const PlacedFixture* a, const PlacedFixture* b) {
    switch (order) {
      case NumberOrder::HangOrder:
        if (a->hangPositionId != b->hangPositionId)
          return a->hangPositionId < b->hangPositionId;
        return a->hangT < b->hangT;
      case NumberOrder::Channel: return a->channel < b->channel;
      case NumberOrder::Label: return a->label < b->label;
      case NumberOrder::PositionX: return a->position.x < b->position.x;
    }
    return a->id < b->id;
  });
  int n = startAt;
  for (auto* f : sel) {
    f->unitNumber = n;
    if (!labelPrefix.empty()) {
      char buf[64];
      std::snprintf(buf, sizeof buf, "%s-%02d", labelPrefix.c_str(), n);
      f->label = buf;
    }
    ++n;
  }
  return int(sel.size());
}
int PlacementBook::autoPatch(const std::vector<std::uint64_t>& ids, int universe, int address,
                             bool rollUniverse) {
  if (universe < 1 || address < 1 || address > 512) return 0;
  int n = 0, u = universe, a = address;
  for (auto id : ids) {
    PlacedFixture* f = fixture(id);
    if (!f || f->locked) continue;
    int step = f->footprint > 0 ? f->footprint : 1;
    if (a + step - 1 > 512) {
      if (!rollUniverse) break;
      ++u; a = 1;
      if (step > 512) continue; // cannot ever fit; leave unpatched
    }
    f->universe = u; f->address = a;
    a += step;
    if (a > 512) { ++u; a = 1; }
    ++n;
  }
  return n;
}

// ---------------------------------------------------------------- validation
PlacementReport PlacementBook::validate(const Aabb* venueBounds, double collisionPadM) const {
  PlacementReport rep;
  rep.fixtureCount = int(fixtures_.size());
  rep.bounds = bounds();
  auto add = [&](PlaceSeverity sev, std::string code, std::string msg,
                 std::vector<std::uint64_t> ids = {}) {
    rep.diagnostics.push_back({sev, std::move(code), std::move(msg), std::move(ids)});
  };
  std::map<int, std::vector<std::uint64_t>> byUnit, byChannel;
  std::map<std::string, std::vector<std::uint64_t>> byLabel;
  for (auto& f : fixtures_) {
    rep.totalMassKg += f.massKg;
    rep.totalPowerW += f.powerW;
    if (f.patched()) ++rep.patchedCount; else ++rep.unpatchedCount;
    if (f.unitNumber > 0) byUnit[f.unitNumber].push_back(f.id);
    if (f.channel > 0) byChannel[f.channel].push_back(f.id);
    if (!f.label.empty()) byLabel[modules::toLower(f.label)].push_back(f.id);
    if (!f.patched())
      add(PlaceSeverity::Warning, "unpatched",
          f.label + " has no DMX patch (universe/address)", {f.id});
    else if (f.footprint == 0)
      add(PlaceSeverity::Info, "unknown-footprint",
          f.label + " patched but DMX footprint unknown; overlap check partial", {f.id});
    if (f.massKg == 0)
      add(PlaceSeverity::Info, "unknown-mass",
          f.label + " mass unknown (0 kg) - loads model will under-report", {f.id});
    if (f.hangPositionId != 0) {
      const HangPosition* h = hang(f.hangPositionId);
      if (!h) {
        add(PlaceSeverity::Error, "dangling-hang",
            f.label + " references a deleted hang position", {f.id});
      } else {
        double dist = 0;
        (void)h->closestT(f.position, &dist);
        if (dist > 0.01)
          add(PlaceSeverity::Warning, "off-hang-line",
              f.label + " is " + fmt("%.2f", dist) + " m off its hang line", {f.id});
      }
    }
    if (venueBounds && venueBounds->valid) {
      Vec3 p = f.lensPosition();
      if (p.x < venueBounds->min.x || p.x > venueBounds->max.x ||
          p.y < venueBounds->min.y || p.y > venueBounds->max.y ||
          p.z < venueBounds->min.z || p.z > venueBounds->max.z)
        add(PlaceSeverity::Warning, "outside-venue",
            f.label + " lens position is outside the venue bounds", {f.id});
    }
  }
  for (auto& [unit, ids] : byUnit)
    if (ids.size() > 1)
      add(PlaceSeverity::Error, "duplicate-unit",
          "unit number " + std::to_string(unit) + " used " +
              std::to_string(ids.size()) + " times", ids);
  for (auto& [ch, ids] : byChannel)
    if (ids.size() > 1)
      add(PlaceSeverity::Warning, "duplicate-channel",
          "channel " + std::to_string(ch) + " assigned to " +
              std::to_string(ids.size()) + " fixtures", ids);
  for (auto& [label, ids] : byLabel)
    if (ids.size() > 1)
      add(PlaceSeverity::Warning, "duplicate-label",
          "label '" + label + "' used " + std::to_string(ids.size()) + " times", ids);
  // DMX overlap within a universe (footprint known for both).
  for (size_t i = 0; i < fixtures_.size(); ++i)
    for (size_t j = i + 1; j < fixtures_.size(); ++j) {
      const auto& a = fixtures_[i]; const auto& b = fixtures_[j];
      if (!a.patched() || !b.patched() || a.universe != b.universe) continue;
      int aEnd = a.address + std::max(1, a.footprint) - 1;
      int bEnd = b.address + std::max(1, b.footprint) - 1;
      if (a.address <= bEnd && b.address <= aEnd)
        add(PlaceSeverity::Error, "dmx-overlap",
            a.label + " and " + b.label + " overlap in universe " +
                std::to_string(a.universe), {a.id, b.id});
    }
  // Envelope collisions.
  for (size_t i = 0; i < fixtures_.size(); ++i)
    for (size_t j = i + 1; j < fixtures_.size(); ++j) {
      Aabb a = fixtures_[i].bounds(), b = fixtures_[j].bounds();
      bool overlap = a.min.x + collisionPadM < b.max.x &&
                     b.min.x + collisionPadM < a.max.x &&
                     a.min.y + collisionPadM < b.max.y &&
                     b.min.y + collisionPadM < a.max.y &&
                     a.min.z + collisionPadM < b.max.z &&
                     b.min.z + collisionPadM < a.max.z;
      if (overlap)
        add(PlaceSeverity::Warning, "collision",
            fixtures_[i].label + " envelope overlaps " + fixtures_[j].label,
            {fixtures_[i].id, fixtures_[j].id});
    }
  return rep;
}
Aabb PlacementBook::bounds() const {
  Aabb b;
  for (auto& f : fixtures_) b.expand(f.bounds());
  for (auto& h : hangs_) { b.expand(h.start); b.expand(h.end); }
  return b;
}
double PlacementBook::totalMassKg() const {
  double s = 0; for (auto& f : fixtures_) s += f.massKg; return s;
}
double PlacementBook::totalPowerW() const {
  double s = 0; for (auto& f : fixtures_) s += f.powerW; return s;
}
const PlacedFixture* PlacementBook::nearest(Vec3 p, double maxDistM) const {
  const PlacedFixture* best = nullptr;
  double bestD = maxDistM;
  for (auto& f : fixtures_) {
    double d = (f.lensPosition() - p).length();
    if (d < bestD) { bestD = d; best = &f; }
  }
  return best;
}

// -------------------------------------------------------------- persistence
std::string PlacementBook::toJson() const {
  std::string s = "{\"schema\":\"lumen.stage4.placement\",\"version\":1,\"hangs\":[";
  bool first = true;
  for (auto& h : hangs_) {
    if (!first) s += ",";
    first = false;
    s += "{\"id\":" + std::to_string(h.id) + ",\"name\":" + str(h.name) +
         ",\"kind\":" + str(toString(h.kind)) + ",\"start\":" + vecJson(h.start) +
         ",\"end\":" + vecJson(h.end) + ",\"trimHeightM\":" + num(h.trimHeightM) +
         ",\"sectionM\":" + num(h.sectionM) +
         ",\"visible\":" + (h.visible ? "true" : "false") +
         ",\"locked\":" + (h.locked ? "true" : "false") +
         ",\"notes\":" + str(h.notes) + "}";
  }
  s += "],\"fixtures\":[";
  first = true;
  for (auto& f : fixtures_) {
    if (!first) s += ",";
    first = false;
    s += "{\"id\":" + std::to_string(f.id) +
         ",\"fixtureDefId\":" + std::to_string(f.fixtureDefId) +
         ",\"model\":" + str(f.model) + ",\"label\":" + str(f.label) +
         ",\"unitNumber\":" + std::to_string(f.unitNumber) +
         ",\"channel\":" + std::to_string(f.channel) +
         ",\"universe\":" + std::to_string(f.universe) +
         ",\"address\":" + std::to_string(f.address) +
         ",\"footprint\":" + std::to_string(f.footprint) +
         ",\"hangPositionId\":" + std::to_string(f.hangPositionId) +
         ",\"hangT\":" + num(f.hangT) + ",\"position\":" + vecJson(f.position) +
         ",\"yawDeg\":" + num(f.yawDeg) + ",\"panDeg\":" + num(f.panDeg) +
         ",\"tiltDeg\":" + num(f.tiltDeg) + ",\"hangDropM\":" + num(f.hangDropM) +
         ",\"mount\":" + str(toString(f.mount)) + ",\"massKg\":" + num(f.massKg) +
         ",\"powerW\":" + num(f.powerW) + ",\"sizeM\":" + vecJson(f.sizeM) +
         ",\"color\":[" + num(f.color.r) + "," + num(f.color.g) + "," + num(f.color.b) + "]" +
         ",\"visible\":" + (f.visible ? "true" : "false") +
         ",\"locked\":" + (f.locked ? "true" : "false") +
         ",\"purpose\":" + str(f.purpose) + ",\"notes\":" + str(f.notes) + "}";
  }
  return s + "]}";
}
bool PlacementBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root || root->type != detail::Json::Type::Obj) {
    if (error && error->empty()) *error = "not a JSON object";
    return false;
  }
  if (root->getStr("schema") != "lumen.stage4.placement") {
    if (error) *error = "unexpected schema";
    return false;
  }
  PlacementBook tmp; // parse into a temp: a bad file never half-loads
  if (const auto* hangs = root->find("hangs");
      hangs && hangs->type == detail::Json::Type::Arr) {
    for (auto& hj : hangs->arr) {
      HangPosition h;
      h.id = std::uint64_t(hj.getNum("id"));
      h.name = hj.getStr("name");
      h.kind = hangKindFromString(hj.getStr("kind", "truss")).value_or(HangKind::Custom);
      h.start = vecFrom(hj.find("start"));
      h.end = vecFrom(hj.find("end"));
      h.trimHeightM = hj.getNum("trimHeightM");
      h.sectionM = hj.getNum("sectionM", 0.30);
      h.visible = hj.getBool("visible", true);
      h.locked = hj.getBool("locked", false);
      h.notes = hj.getStr("notes");
      if (!tmp.addHang(h)) { if (error) *error = "invalid hang position: " + h.name; return false; }
    }
  }
  if (const auto* fxs = root->find("fixtures");
      fxs && fxs->type == detail::Json::Type::Arr) {
    for (auto& fj : fxs->arr) {
      PlacedFixture f;
      f.id = std::uint64_t(fj.getNum("id"));
      f.fixtureDefId = std::uint64_t(fj.getNum("fixtureDefId"));
      f.model = fj.getStr("model");
      f.label = fj.getStr("label");
      f.unitNumber = int(fj.getNum("unitNumber"));
      f.channel = int(fj.getNum("channel"));
      f.universe = int(fj.getNum("universe"));
      f.address = int(fj.getNum("address"));
      f.footprint = int(fj.getNum("footprint"));
      f.hangPositionId = std::uint64_t(fj.getNum("hangPositionId"));
      f.hangT = fj.getNum("hangT");
      f.position = vecFrom(fj.find("position"));
      f.yawDeg = fj.getNum("yawDeg"); f.panDeg = fj.getNum("panDeg");
      f.tiltDeg = fj.getNum("tiltDeg"); f.hangDropM = fj.getNum("hangDropM");
      f.mount = mountKindFromString(fj.getStr("mount", "clamp")).value_or(MountKind::Custom);
      f.massKg = fj.getNum("massKg"); f.powerW = fj.getNum("powerW");
      f.sizeM = vecFrom(fj.find("sizeM"), {0.36, 0.62, 0.40});
      Vec3 c = vecFrom(fj.find("color"), {0.4, 0.42, 1.0});
      f.color = {c.x, c.y, c.z};
      f.visible = fj.getBool("visible", true);
      f.locked = fj.getBool("locked", false);
      f.purpose = fj.getStr("purpose");
      f.notes = fj.getStr("notes");
      if (!tmp.addFixture(f)) { if (error) *error = "invalid fixture: " + f.label; return false; }
    }
  }
  *this = std::move(tmp);
  return true;
}
std::string PlacementBook::toCsv() const {
  std::string s = "hang_position,label,unit,channel,universe,address,footprint,"
                  "model,mount,dist_from_start_m,x_m,y_m,z_m,yaw_deg,mass_kg,power_w,purpose\n";
  std::vector<const PlacedFixture*> rows;
  for (auto& f : fixtures_) rows.push_back(&f);
  std::sort(rows.begin(), rows.end(), [](const PlacedFixture* a, const PlacedFixture* b) {
    if (a->hangPositionId != b->hangPositionId) return a->hangPositionId < b->hangPositionId;
    if (a->hangT != b->hangT) return a->hangT < b->hangT;
    return a->unitNumber < b->unitNumber;
  });
  for (auto* f : rows) {
    const HangPosition* h = hang(f->hangPositionId);
    double dist = h ? f->hangT * h->lengthM() : 0;
    s += csvField(h ? h->name : std::string()) + "," + csvField(f->label) + "," +
         std::to_string(f->unitNumber) + "," + std::to_string(f->channel) + "," +
         std::to_string(f->universe) + "," + std::to_string(f->address) + "," +
         std::to_string(f->footprint) + "," + csvField(f->model) + "," +
         toString(f->mount) + "," + fmt("%.3f", dist) + "," +
         fmt("%.3f", f->position.x) + "," + fmt("%.3f", f->position.y) + "," +
         fmt("%.3f", f->position.z) + "," + fmt("%.1f", f->yawDeg) + "," +
         fmt("%.2f", f->massKg) + "," + fmt("%.0f", f->powerW) + "," +
         csvField(f->purpose) + "\n";
  }
  return s;
}

} // namespace lumen::stage4
