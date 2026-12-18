// LUMEN stage7 — stage decks, tiers, stairs & ramps. See decks.hpp.
// Planning only; not structural/load-rating/code compliance.
#include "lumen/stage7/decks.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <utility>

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

bool StockDeck::finite() const {
  return fin(widthM) && fin(depthM) && fin(massKg);
}
double StockDeck::areaM2() const {
  return finite() ? std::max(0.0, widthM) * std::max(0.0, depthM) : 0;
}
std::vector<StockDeck> builtinStockDecks() {
  // Nominal planning masses only; real decks vary by maker/material.
  return {{"2x1", 2.0, 1.0, 32.0},
          {"1x1", 1.0, 1.0, 17.0},
          {"2x0.5", 2.0, 0.5, 18.0},
          {"1x0.5", 1.0, 0.5, 10.0},
          {"0.5x0.5", 0.5, 0.5, 6.0}};
}

DeckPlan tilePlatform(double widthM, double depthM,
                      const std::vector<StockDeck>& stock,
                      double levelHeightM, double originXM, double originZM) {
  DeckPlan plan;
  plan.platformWidthM = widthM;
  plan.platformDepthM = depthM;
  plan.levelHeightM = levelHeightM;
  auto diag = [&](const char* code, const char* level, std::string msg) {
    plan.diagnostics.push_back({code, level, std::move(msg)});
  };
  if (!fin(widthM) || !fin(depthM) || !fin(originXM) || !fin(originZM) ||
      widthM <= 0 || depthM <= 0) {
    diag("invalid-platform", "error",
         "platform size/origin must be finite and positive");
    return plan;
  }
  if (!fin(levelHeightM)) {
    plan.levelHeightM = 0;
    diag("level-defaulted", "warning", "level height defaulted to 0");
  }
  std::vector<StockDeck> usable;
  for (const auto& s : stock) {
    if (s.finite() && s.widthM > 0 && s.depthM > 0 && !s.name.empty())
      usable.push_back(s);
  }
  if (usable.empty()) {
    diag("no-stock", "error", "no usable stock decks given");
    return plan;
  }
  if (usable.size() != stock.size())
    diag("stock-filtered", "warning",
         "some stock entries were invalid and ignored");

  struct Region { double x, z, w, d; };
  std::vector<Region> stack{{originXM, originZM, widthM, depthM}};
  constexpr std::size_t kCap = 5000;
  const double eps = 1e-9;
  bool capped = false;
  while (!stack.empty()) {
    Region r = stack.back();
    stack.pop_back();
    if (r.w <= eps || r.d <= eps) continue;
    if (plan.placements.size() >= kCap) {
      capped = true;
      plan.uncoveredAreaM2 += r.w * r.d;
      continue;
    }
    const StockDeck* best = nullptr;
    double bestW = 0, bestD = 0;
    bool bestRotated = false;
    for (const auto& s : usable) {
      for (int rot = 0; rot < 2; ++rot) {
        double pw = rot ? s.depthM : s.widthM;
        double pd = rot ? s.widthM : s.depthM;
        if (rot && s.widthM == s.depthM) continue;
        if (pw > r.w + eps || pd > r.d + eps) continue;
        double area = pw * pd;
        double bestArea = best ? bestW * bestD : -1;
        if (area > bestArea + eps ||
            (std::abs(area - bestArea) <= eps && pw > bestW)) {
          best = &s;
          bestW = pw;
          bestD = pd;
          bestRotated = rot != 0;
        }
      }
    }
    if (!best) {
      plan.uncoveredAreaM2 += r.w * r.d;
      continue;
    }
    DeckPlacement pl;
    pl.stockName = best->name;
    pl.centerXM = r.x + bestW / 2;
    pl.centerZM = r.z + bestD / 2;
    pl.widthM = bestW;
    pl.depthM = bestD;
    pl.rotated = bestRotated;
    pl.levelHeightM = plan.levelHeightM;
    plan.placements.push_back(pl);
    plan.coveredAreaM2 += bestW * bestD;
    if (best->massKg > 0) plan.totalMassKg += best->massKg;
    else plan.unknownMassDecks++;
    // Far strip (full width) pushed first so the right strip is
    // processed next, mirroring recursive guillotine order.
    if (r.d - bestD > eps)
      stack.push_back({r.x, r.z + bestD, r.w, r.d - bestD});
    if (r.w - bestW > eps)
      stack.push_back({r.x + bestW, r.z, r.w - bestW, bestD});
  }
  if (capped)
    diag("placement-cap", "warning",
         "placement cap of 5000 hit; remainder reported uncovered");
  if (plan.uncoveredAreaM2 > 0.001)
    diag("uncovered-area", "warning",
         num(plan.uncoveredAreaM2) +
             " m2 of the platform cannot be filled by the stock sizes");
  if (plan.unknownMassDecks > 0)
    diag("unknown-mass", "info",
         std::to_string(plan.unknownMassDecks) +
             " decks have no entered mass; total mass is a lower bound");
  plan.valid = true;
  return plan;
}

std::vector<std::pair<std::string, int>> DeckPlan::countsByStock() const {
  std::vector<std::pair<std::string, int>> out;
  for (const auto& pl : placements) {
    bool found = false;
    for (auto& [name, count] : out) {
      if (name == pl.stockName) { ++count; found = true; break; }
    }
    if (!found) out.push_back({pl.stockName, 1});
  }
  return out;
}
int DeckPlan::legCorners() const {
  std::set<std::pair<long long, long long>> corners;
  for (const auto& pl : placements) {
    for (double sx : {-0.5, 0.5})
      for (double sz : {-0.5, 0.5})
        corners.insert({std::llround((pl.centerXM + sx * pl.widthM) * 100.0),
                        std::llround((pl.centerZM + sz * pl.depthM) * 100.0)});
  }
  return static_cast<int>(corners.size());
}
std::string explainDeckPlan(const DeckPlan& plan) {
  char buf[320];
  if (!plan.valid) return "Deck plan invalid - see diagnostics";
  std::snprintf(buf, sizeof buf,
                "%.2f x %.2f m platform at %.2f m: %zu decks covering "
                "%.2f m2, %.2f m2 uncovered, ~%d leg corners, nominal "
                "%.0f kg (planning estimate only)",
                plan.platformWidthM, plan.platformDepthM, plan.levelHeightM,
                plan.placements.size(), plan.coveredAreaM2,
                plan.uncoveredAreaM2, plan.legCorners(), plan.totalMassKg);
  return buf;
}

// ------------------------------------------------------------------ tiers
std::vector<TierLevel> generateTiers(int tiers, double widthM,
                                     double depthPerTierM,
                                     double risePerTierM, double firstHeightM,
                                     double frontZM) {
  if (!fin(widthM) || !fin(depthPerTierM) || !fin(risePerTierM) ||
      !fin(firstHeightM) || !fin(frontZM))
    return {};
  tiers = std::clamp(tiers, 1, 20);
  if (widthM <= 0) widthM = 6.0;
  if (depthPerTierM <= 0) depthPerTierM = 1.0;
  if (risePerTierM < 0) risePerTierM = 0;
  if (firstHeightM < 0) firstHeightM = 0;
  std::vector<TierLevel> out;
  for (int i = 0; i < tiers; ++i) {
    TierLevel t;
    t.name = "Tier " + std::to_string(i + 1);
    t.widthM = widthM;
    t.depthM = depthPerTierM;
    t.heightM = firstHeightM + i * risePerTierM;
    t.centerZM = frontZM - depthPerTierM / 2 - i * depthPerTierM;
    out.push_back(t);
  }
  return out;
}
double tiersFootprintDepthM(const std::vector<TierLevel>& tiers) {
  if (tiers.empty()) return 0;
  double lo = 1e18, hi = -1e18;
  for (const auto& t : tiers) {
    lo = std::min(lo, t.centerZM - t.depthM / 2);
    hi = std::max(hi, t.centerZM + t.depthM / 2);
  }
  return hi - lo;
}
double tiersTopHeightM(const std::vector<TierLevel>& tiers) {
  double top = 0;
  for (const auto& t : tiers) top = std::max(top, t.heightM);
  return top;
}

// ----------------------------------------------------------------- stairs
StairPlan planStairs(double totalRiseM, double targetRiserM, double treadM) {
  StairPlan p;
  p.totalRiseM = totalRiseM;
  if (!fin(totalRiseM) || totalRiseM <= 0) {
    p.warnings.push_back("total rise must be positive and finite");
    return p;
  }
  if (!fin(targetRiserM) || targetRiserM <= 0) {
    targetRiserM = 0.17;
    p.warnings.push_back("target riser defaulted to 0.17 m");
  }
  if (!fin(treadM) || treadM <= 0) {
    treadM = 0.28;
    p.warnings.push_back("tread defaulted to 0.28 m");
  }
  p.risers = std::max(
      1, static_cast<int>(std::ceil(totalRiseM / targetRiserM - 1e-9)));
  p.riserM = totalRiseM / p.risers;
  p.treads = p.risers - 1;
  p.treadM = treadM;
  p.goingM = p.treads * treadM;
  double run = p.goingM + treadM; // floor to platform edge
  p.stringerM = std::hypot(totalRiseM, run);
  p.angleDeg = modules::rad2deg(std::atan2(totalRiseM, run));
  p.blondelM = 2 * p.riserM + treadM;
  p.blondelOk = p.blondelM >= 0.60 - 1e-9 && p.blondelM <= 0.65 + 1e-9;
  if (p.riserM > 0.20)
    p.warnings.push_back("riser above 0.20 m is steep (planning hint)");
  if (p.riserM < 0.10)
    p.warnings.push_back("riser below 0.10 m is a trip-prone shallow step");
  if (treadM < 0.25)
    p.warnings.push_back("tread below 0.25 m is narrow (planning hint)");
  if (!p.blondelOk)
    p.warnings.push_back("2*riser+tread outside the 0.60..0.65 m comfort band");
  p.valid = true;
  return p;
}

// ------------------------------------------------------------------ ramps
RampPlan planRamp(double riseM, double gradientDenominator) {
  RampPlan p;
  p.riseM = riseM;
  if (!fin(riseM) || riseM < 0) {
    p.warnings.push_back("rise must be finite and non-negative");
    return p;
  }
  if (!fin(gradientDenominator) || gradientDenominator <= 0) {
    gradientDenominator = 12.0;
    p.warnings.push_back("gradient defaulted to 1:12");
  }
  p.gradientDenominator = gradientDenominator;
  p.runM = riseM * gradientDenominator;
  p.lengthM = std::hypot(riseM, p.runM);
  p.angleDeg = modules::rad2deg(std::atan2(riseM, p.runM));
  if (riseM > 0 && gradientDenominator < 8)
    p.warnings.push_back("gradient steeper than 1:8 (planning hint)");
  p.valid = true;
  return p;
}
double rampGradientForRun(double riseM, double runM) {
  if (!fin(riseM) || !fin(runM) || riseM <= 0 || runM <= 0) return 0;
  return runM / riseM;
}
bool guardrailHint(double platformHeightM, double thresholdM) {
  return fin(platformHeightM) && fin(thresholdM) &&
         platformHeightM >= thresholdM;
}

// ----------------------------------------------------------- platform book
const char* toString(PlatformKind k) {
  switch (k) {
    case PlatformKind::Platform: return "Platform";
    case PlatformKind::Tier: return "Tier";
    case PlatformKind::Stairs: return "Stairs";
    case PlatformKind::Ramp: return "Ramp";
  }
  return "Platform";
}
const char* platformKindNameIt(PlatformKind k) {
  switch (k) {
    case PlatformKind::Platform: return "Pedana";
    case PlatformKind::Tier: return "Gradone";
    case PlatformKind::Stairs: return "Scala";
    case PlatformKind::Ramp: return "Rampa";
  }
  return "Pedana";
}
std::optional<PlatformKind> platformKindFromString(const std::string& s) {
  std::string t = modules::toLower(s);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("stair") || has("scala") || has("steps")) return PlatformKind::Stairs;
  if (has("ramp") || has("rampa")) return PlatformKind::Ramp;
  if (has("tier") || has("gradone") || has("riser") || has("gradinata"))
    return PlatformKind::Tier;
  if (has("platform") || has("pedana") || has("deck") || has("palco"))
    return PlatformKind::Platform;
  return std::nullopt;
}
bool Platform::finite() const {
  return fin(centerXM) && fin(centerZM) && fin(widthM) && fin(depthM) &&
         fin(heightM);
}
double Platform::areaM2() const {
  return finite() ? std::max(0.0, widthM) * std::max(0.0, depthM) : 0;
}

bool DeckBook::add(Platform p) {
  if (p.name.empty() || !p.finite() || p.widthM <= 0 || p.depthM <= 0)
    return false;
  for (const auto& e : platforms_)
    if (eqCi(e.name, p.name)) return false;
  p.id = nextId_++;
  platforms_.push_back(std::move(p));
  return true;
}
bool DeckBook::remove(const std::string& name) {
  for (auto it = platforms_.begin(); it != platforms_.end(); ++it) {
    if (eqCi(it->name, name)) { platforms_.erase(it); return true; }
  }
  return false;
}
const Platform* DeckBook::find(const std::string& name) const {
  for (const auto& p : platforms_)
    if (eqCi(p.name, name)) return &p;
  return nullptr;
}
std::vector<const Platform*> DeckBook::search(const std::string& text) const {
  std::vector<const Platform*> out;
  for (const auto& p : platforms_) {
    if (text.empty() || modules::containsCi(p.name, text) ||
        modules::containsCi(p.notes, text) ||
        modules::containsCi(toString(p.kind), text) ||
        modules::containsCi(platformKindNameIt(p.kind), text))
      out.push_back(&p);
  }
  return out;
}
double DeckBook::totalAreaM2() const {
  double t = 0;
  for (const auto& p : platforms_) t += p.areaM2();
  return t;
}
std::vector<PlatformOverlap> DeckBook::overlaps(
    double heightToleranceM) const {
  std::vector<PlatformOverlap> out;
  double tol = fin(heightToleranceM) ? std::abs(heightToleranceM) : 0;
  for (std::size_t i = 0; i < platforms_.size(); ++i) {
    for (std::size_t j = i + 1; j < platforms_.size(); ++j) {
      const Platform& a = platforms_[i];
      const Platform& b = platforms_[j];
      if (std::abs(a.heightM - b.heightM) > tol) continue;
      double dx = std::min(a.centerXM + a.widthM / 2,
                           b.centerXM + b.widthM / 2) -
                  std::max(a.centerXM - a.widthM / 2,
                           b.centerXM - b.widthM / 2);
      double dz = std::min(a.centerZM + a.depthM / 2,
                           b.centerZM + b.depthM / 2) -
                  std::max(a.centerZM - a.depthM / 2,
                           b.centerZM - b.depthM / 2);
      if (dx > 1e-9 && dz > 1e-9)
        out.push_back({a.name, b.name, dx * dz});
    }
  }
  std::sort(out.begin(), out.end(), [](const PlatformOverlap& a,
                                       const PlatformOverlap& b) {
    return a.overlapAreaM2 > b.overlapAreaM2;
  });
  return out;
}
std::string DeckBook::toJson() const {
  std::string out = "{\"format\":\"lumen-stage7-decks\",\"version\":1,"
                    "\"platforms\":[";
  for (std::size_t i = 0; i < platforms_.size(); ++i) {
    const Platform& p = platforms_[i];
    if (i) out += ",";
    out += "{\"name\":" + jsonStr(p.name) +
           ",\"kind\":" + jsonStr(toString(p.kind)) +
           ",\"centerXM\":" + jsonNum(p.centerXM) +
           ",\"centerZM\":" + jsonNum(p.centerZM) +
           ",\"widthM\":" + jsonNum(p.widthM) +
           ",\"depthM\":" + jsonNum(p.depthM) +
           ",\"heightM\":" + jsonNum(p.heightM) +
           ",\"notes\":" + jsonStr(p.notes) + "}";
  }
  return out + "]}";
}
bool DeckBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("platforms");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing platforms array";
    return false;
  }
  DeckBook tmp;
  for (const auto& j : arr->arr) {
    Platform p;
    p.name = j.getStr("name");
    auto kind = platformKindFromString(j.getStr("kind", "Platform"));
    if (!kind) { if (error) *error = "unknown platform kind"; return false; }
    p.kind = *kind;
    p.centerXM = j.getNum("centerXM", 0);
    p.centerZM = j.getNum("centerZM", 0);
    p.widthM = j.getNum("widthM", p.widthM);
    p.depthM = j.getNum("depthM", p.depthM);
    p.heightM = j.getNum("heightM", p.heightM);
    p.notes = j.getStr("notes");
    if (!tmp.add(p)) {
      if (error) *error = "duplicate or invalid platform '" + p.name + "'";
      return false;
    }
  }
  platforms_ = tmp.platforms_;
  nextId_ = tmp.nextId_;
  return true;
}
std::string DeckBook::bomCsv(const std::vector<StockDeck>& stock) const {
  std::vector<std::pair<std::string, int>> counts;
  long legCorners = 0;
  double uncovered = 0, mass = 0;
  int stairs = 0, ramps = 0;
  for (const auto& p : platforms_) {
    if (p.kind == PlatformKind::Stairs) { ++stairs; continue; }
    if (p.kind == PlatformKind::Ramp) { ++ramps; continue; }
    DeckPlan plan = tilePlatform(p.widthM, p.depthM, stock, p.heightM,
                                 p.centerXM - p.widthM / 2,
                                 p.centerZM - p.depthM / 2);
    for (const auto& [name, count] : plan.countsByStock()) {
      bool found = false;
      for (auto& [n, c] : counts)
        if (n == name) { c += count; found = true; break; }
      if (!found) counts.push_back({name, count});
    }
    legCorners += plan.legCorners();
    uncovered += plan.uncoveredAreaM2;
    mass += plan.totalMassKg;
  }
  std::string out = std::string("# ") + kDeckDisclaimer + "\n";
  out += "item,quantity,unit,detail\n";
  for (const auto& [name, count] : counts)
    out += csvCell("deck " + name) + "," + std::to_string(count) + ",pcs,\n";
  out += "leg corners (estimate)," + std::to_string(legCorners) + ",pcs,\n";
  out += "uncovered area," + num(uncovered) + ",m2,\n";
  out += "nominal deck mass," + num(mass) + ",kg,entered masses only\n";
  if (stairs) out += "stair units (not tiled)," + std::to_string(stairs) + ",pcs,\n";
  if (ramps) out += "ramp units (not tiled)," + std::to_string(ramps) + ",pcs,\n";
  return out;
}
std::string DeckBook::bomCsv() const { return bomCsv(builtinStockDecks()); }

} // namespace lumen::stage7
