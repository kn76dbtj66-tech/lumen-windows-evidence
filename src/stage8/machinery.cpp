// LUMEN stage8 machinery — see header. Planning model only.
#include "lumen/stage8/machinery.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::stage8 {
namespace {
bool fin(double v) { return std::isfinite(v); }
std::string fmt(const char* f, double a) {
  char buf[160];
  std::snprintf(buf, sizeof buf, f, a);
  return buf;
}
std::string csvCell(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string out = "\"";
  for (char c : s) out += (c == '"') ? "\"\"" : std::string(1, c);
  return out + "\"";
}
bool isRound(const Machine& m) {
  return m.round || m.kind == MachineKind::Revolve;
}
} // namespace

// ------------------------------------------------------------- move timing
MoveProfile planMove(double distance, double maxSpeed, double accel) {
  MoveProfile p;
  if (!fin(distance) || !fin(maxSpeed) || !fin(accel)) return p;
  if (maxSpeed <= 0 || accel <= 0) return p;
  p.valid = true;
  p.distance = std::abs(distance);
  if (p.distance == 0) return p;
  // Distance covered while ramping up to maxSpeed and back down.
  const double rampDist = maxSpeed * maxSpeed / accel;
  if (p.distance >= rampDist) {
    p.peakSpeed = maxSpeed;
    p.accelS = maxSpeed / accel;
    p.cruiseS = (p.distance - rampDist) / maxSpeed;
  } else {
    p.triangular = true;
    p.peakSpeed = std::sqrt(p.distance * accel);
    p.accelS = p.peakSpeed / accel;
    p.cruiseS = 0;
  }
  p.totalS = 2 * p.accelS + p.cruiseS;
  return p;
}
double moveMeanSpeed(const MoveProfile& p) {
  if (!p.valid || p.totalS <= 0) return 0;
  return p.distance / p.totalS;
}

// ------------------------------------------------------------------- kinds
const char* toString(MachineKind k) {
  switch (k) {
    case MachineKind::Revolve: return "Revolve";
    case MachineKind::Trap: return "Trap";
    case MachineKind::StageLift: return "StageLift";
    case MachineKind::PitLift: return "PitLift";
    case MachineKind::OrchestraPit: return "OrchestraPit";
  }
  return "Revolve";
}
const char* machineKindNameIt(MachineKind k) {
  switch (k) {
    case MachineKind::Revolve: return "Palcoscenico girevole";
    case MachineKind::Trap: return "Botola";
    case MachineKind::StageLift: return "Piattaforma mobile";
    case MachineKind::PitLift: return "Piattaforma fossa";
    case MachineKind::OrchestraPit: return "Fossa orchestra";
  }
  return "Palcoscenico girevole";
}
std::optional<MachineKind> machineKindFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "revolve" || t == "turntable" || t == "girevole" ||
      t == "palcoscenico girevole")
    return MachineKind::Revolve;
  if (t == "trap" || t == "botola") return MachineKind::Trap;
  if (t == "stagelift" || t == "stage lift" || t == "piattaforma mobile" ||
      t == "piattaforma")
    return MachineKind::StageLift;
  if (t == "pitlift" || t == "pit lift" || t == "piattaforma fossa")
    return MachineKind::PitLift;
  if (t == "orchestrapit" || t == "orchestra pit" || t == "fossa orchestra" ||
      t == "fossa")
    return MachineKind::OrchestraPit;
  return std::nullopt;
}
std::optional<MachineKind> suggestMachineKind(const std::string& label) {
  using modules::containsCi;
  if (containsCi(label, "girevole") || containsCi(label, "revolve") ||
      containsCi(label, "turntable"))
    return MachineKind::Revolve;
  if (containsCi(label, "botola") || containsCi(label, "trap"))
    return MachineKind::Trap;
  if (containsCi(label, "fossa") || containsCi(label, "pit"))
    return containsCi(label, "piattaforma") || containsCi(label, "lift")
               ? std::optional<MachineKind>(MachineKind::PitLift)
               : std::optional<MachineKind>(MachineKind::OrchestraPit);
  if (containsCi(label, "piattaforma") || containsCi(label, "lift") ||
      containsCi(label, "elevatore"))
    return MachineKind::StageLift;
  return std::nullopt;
}

// ----------------------------------------------------------------- machine
bool Machine::finite() const {
  return fin(centerXM) && fin(centerZM) && fin(diameterM) && fin(widthM) &&
         fin(depthM) && fin(travelM) && fin(maxSpeedMps) && fin(accelMps2) &&
         fin(maxRpm) && fin(angularAccelDegS2) && fin(loadMassKg) &&
         fin(capacityKg);
}
bool Machine::isLift() const {
  return kind == MachineKind::Trap || kind == MachineKind::StageLift ||
         kind == MachineKind::PitLift;
}
double Machine::radiusM() const {
  return isRound(*this) ? std::max(0.0, diameterM) / 2 : 0;
}
double Machine::footprintAreaM2() const {
  if (!finite()) return 0;
  if (isRound(*this)) {
    const double r = radiusM();
    return modules::kPi * r * r;
  }
  return std::max(0.0, widthM) * std::max(0.0, depthM);
}
modules::Aabb Machine::bounds() const {
  modules::Aabb b;
  if (!finite()) return b;
  const double hw = isRound(*this) ? radiusM() : std::max(0.0, widthM) / 2;
  const double hd = isRound(*this) ? radiusM() : std::max(0.0, depthM) / 2;
  b.expand(Vec3{centerXM - hw, 0, centerZM - hd});
  b.expand(Vec3{centerXM + hw, 0, centerZM + hd});
  return b;
}

// ------------------------------------------------------------ revolve math
double revolveCircumferenceM(double diameterM) {
  if (!fin(diameterM) || diameterM <= 0) return 0;
  return modules::kPi * diameterM;
}
double revolveRimSpeedMps(double diameterM, double rpm) {
  if (!fin(diameterM) || !fin(rpm) || diameterM <= 0 || rpm < 0) return 0;
  return revolveCircumferenceM(diameterM) * rpm / 60.0;
}
double revolveRpmForRimSpeed(double diameterM, double rimSpeedMps) {
  if (!fin(diameterM) || !fin(rimSpeedMps) || diameterM <= 0 ||
      rimSpeedMps < 0)
    return 0;
  return rimSpeedMps * 60.0 / revolveCircumferenceM(diameterM);
}
double revolveRotationTimeS(double angleDeg, double rpm) {
  if (!fin(angleDeg) || !fin(rpm) || rpm <= 0) return 0;
  return std::abs(angleDeg) / (rpm * 6.0);  // rpm -> deg/s is rpm*360/60
}
MoveProfile planRevolveCue(const Machine& m, double angleDeg) {
  if (m.maxRpm <= 0 || m.angularAccelDegS2 <= 0) return MoveProfile{};
  return planMove(angleDeg, m.maxRpm * 6.0, m.angularAccelDegS2);
}
double revolveRimAccelMps2(const Machine& m) {
  if (!m.finite() || m.angularAccelDegS2 <= 0) return 0;
  return modules::deg2rad(m.angularAccelDegS2) * m.radiusM();
}

// ---------------------------------------------------------------- lift math
MoveProfile planLiftMove(const Machine& m, double distanceM) {
  if (m.maxSpeedMps <= 0 || m.accelMps2 <= 0) return MoveProfile{};
  double d = distanceM;
  if (fin(d) && m.travelM > 0) d = std::min(std::abs(d), m.travelM);
  return planMove(d, m.maxSpeedMps, m.accelMps2);
}
double liftCycleTimeS(const Machine& m) {
  if (m.travelM <= 0) return 0;
  const MoveProfile p = planLiftMove(m, m.travelM);
  return p.valid ? 2 * p.totalS : 0;
}

// ------------------------------------------------------------ orchestra pit
int pitMusicianCapacity(double widthM, double depthM,
                        double areaPerMusicianM2,
                        double conductorReserveM2) {
  if (!fin(widthM) || !fin(depthM) || !fin(areaPerMusicianM2) ||
      !fin(conductorReserveM2))
    return 0;
  if (widthM <= 0 || depthM <= 0 || areaPerMusicianM2 <= 0) return 0;
  const double usable = widthM * depthM - std::max(0.0, conductorReserveM2);
  if (usable <= 0) return 0;
  return static_cast<int>(std::floor(usable / areaPerMusicianM2));
}
double pitAreaNeededM2(int musicians, double areaPerMusicianM2,
                       double conductorReserveM2) {
  if (musicians <= 0 || !fin(areaPerMusicianM2) || areaPerMusicianM2 <= 0 ||
      !fin(conductorReserveM2))
    return 0;
  return musicians * areaPerMusicianM2 + std::max(0.0, conductorReserveM2);
}

// -------------------------------------------------------------- utilization
const char* toString(MachineStatus s) {
  switch (s) {
    case MachineStatus::Unknown: return "Unknown";
    case MachineStatus::WithinEntered: return "WithinEntered";
    case MachineStatus::NearEntered: return "NearEntered";
    case MachineStatus::OverEntered: return "OverEntered";
  }
  return "Unknown";
}
std::optional<double> machineUtilization(const Machine& m) {
  if (!m.finite() || m.capacityKg <= 0) return std::nullopt;
  return std::max(0.0, m.loadMassKg) / m.capacityKg;
}
MachineStatus machineStatus(const Machine& m, double nearLimit01) {
  const auto u = machineUtilization(m);
  if (!u) return MachineStatus::Unknown;
  if (*u > 1.0) return MachineStatus::OverEntered;
  if (*u >= nearLimit01) return MachineStatus::NearEntered;
  return MachineStatus::WithinEntered;
}
std::string explainMachineStatus(const Machine& m) {
  const auto u = machineUtilization(m);
  if (!u)
    return m.name + ": capacity not entered, status Unknown (never Ok); " +
           kMachineryDisclaimer;
  char buf[256];
  std::snprintf(buf, sizeof buf,
                "%s: %.0f kg entered load / %.0f kg entered capacity = "
                "%.0f%% (%s); %s",
                m.name.c_str(), m.loadMassKg, m.capacityKg, *u * 100.0,
                toString(machineStatus(m)), kMachineryDisclaimer);
  return buf;
}

// --------------------------------------------------------------- validation
std::vector<MachineDiagnostic> validateMachine(const Machine& m,
                                               const StageBox& box) {
  std::vector<MachineDiagnostic> out;
  auto add = [&](const char* code, const char* level, std::string msg) {
    out.push_back({code, level, m.name, std::move(msg)});
  };
  if (!m.finite()) {
    add("non-finite", "error", "machine has non-finite values");
    return out;
  }
  if (m.footprintAreaM2() <= 0)
    add("footprint-empty", "error", "footprint has no area");
  const modules::Aabb b = m.bounds();
  if (b.valid) {
    if (b.min.x < -box.widthM / 2 - 1e-9 || b.max.x > box.widthM / 2 + 1e-9)
      add("footprint-offstage", "warning",
          "footprint extends beyond the entered stage width");
    // Pits legitimately sit downstage of the plaster line (z > 0).
    if (m.kind != MachineKind::OrchestraPit &&
        m.kind != MachineKind::PitLift) {
      if (b.max.z > 1e-9)
        add("footprint-downstage", "warning",
            "footprint crosses the plaster line into the auditorium");
      if (b.min.z < -box.depthM - 1e-9)
        add("footprint-offstage", "warning",
            "footprint extends beyond the entered stage depth");
    }
  }
  if (m.kind == MachineKind::Revolve) {
    if (m.maxRpm <= 0)
      add("speed-unknown", "warning",
          "revolve rpm not entered; cue timing cannot be estimated");
    else if (revolveRimSpeedMps(m.diameterM, m.maxRpm) >
             box.rimSpeedHintMps)
      add("rim-speed-high", "warning",
          fmt("rim speed %.2f m/s is above the entered planning hint",
              revolveRimSpeedMps(m.diameterM, m.maxRpm)));
    if (m.angularAccelDegS2 <= 0)
      add("accel-unknown", "info",
          "angular acceleration not entered; ramp timing unknown");
  }
  if (m.isLift()) {
    if (m.travelM <= 0)
      add("travel-unknown", "warning", "lift travel not entered");
    if (m.maxSpeedMps <= 0)
      add("speed-unknown", "warning",
          "lift speed not entered; move timing cannot be estimated");
    else if (m.maxSpeedMps > box.liftSpeedHintMps)
      add("lift-speed-high", "warning",
          fmt("entered lift speed %.2f m/s is above the planning hint",
              m.maxSpeedMps));
  }
  switch (machineStatus(m)) {
    case MachineStatus::Unknown:
      add("capacity-unknown", "warning",
          "entered capacity is 0/unknown; status is Unknown, never Ok");
      break;
    case MachineStatus::NearEntered:
      add("capacity-near", "warning",
          "entered load is near the entered capacity");
      break;
    case MachineStatus::OverEntered:
      add("capacity-over", "error",
          "entered load exceeds the entered capacity");
      break;
    case MachineStatus::WithinEntered:
      break;
  }
  if (m.loadMassKg < 0)
    add("load-negative", "error", "entered load mass is negative");
  return out;
}

std::vector<MachineOverlap> machineOverlaps(
    const std::vector<Machine>& machines) {
  std::vector<MachineOverlap> out;
  for (size_t i = 0; i < machines.size(); ++i) {
    for (size_t j = i + 1; j < machines.size(); ++j) {
      const Machine& a = machines[i];
      const Machine& b = machines[j];
      if (!a.finite() || !b.finite()) continue;
      double area = 0;
      if (isRound(a) && isRound(b)) {
        const double dx = a.centerXM - b.centerXM;
        const double dz = a.centerZM - b.centerZM;
        const double d = std::sqrt(dx * dx + dz * dz);
        const double r1 = a.radiusM(), r2 = b.radiusM();
        if (d >= r1 + r2) continue;
        if (d <= std::abs(r1 - r2)) {
          const double r = std::min(r1, r2);
          area = modules::kPi * r * r;
        } else {
          // Exact circle-circle lens area.
          auto seg = [](double r, double x) {
            return r * r * std::acos(std::clamp(x / r, -1.0, 1.0)) -
                   x * std::sqrt(std::max(0.0, r * r - x * x));
          };
          const double x1 = (d * d + r1 * r1 - r2 * r2) / (2 * d);
          const double x2 = (d * d + r2 * r2 - r1 * r1) / (2 * d);
          area = seg(r1, x1) + seg(r2, x2);
        }
      } else {
        const modules::Aabb ba = a.bounds(), bb = b.bounds();
        const double ox =
            std::min(ba.max.x, bb.max.x) - std::max(ba.min.x, bb.min.x);
        const double oz =
            std::min(ba.max.z, bb.max.z) - std::max(ba.min.z, bb.min.z);
        if (ox <= 0 || oz <= 0) continue;
        area = ox * oz;
      }
      if (area > 1e-9) out.push_back({a.name, b.name, area});
    }
  }
  return out;
}

std::vector<MachineDiagnostic> validateMachinery(
    const std::vector<Machine>& machines, const StageBox& box) {
  std::vector<MachineDiagnostic> out;
  for (const Machine& m : machines) {
    auto d = validateMachine(m, box);
    out.insert(out.end(), d.begin(), d.end());
  }
  for (size_t i = 0; i < machines.size(); ++i)
    for (size_t j = i + 1; j < machines.size(); ++j)
      if (modules::toLower(machines[i].name) ==
          modules::toLower(machines[j].name))
        out.push_back({"duplicate-name", "error", machines[j].name,
                       "duplicate machine name (case-insensitive)"});
  for (const auto& o : machineOverlaps(machines))
    out.push_back({"footprint-overlap", "warning", o.a,
                   o.a + " overlaps " + o.b + " by " +
                       fmt("%.2f m2 of footprint", o.overlapAreaM2)});
  return out;
}

// ------------------------------------------------------------------- book
bool MachineryBook::add(Machine m) {
  if (m.name.empty() || !m.finite() || m.footprintAreaM2() <= 0) return false;
  if (find(m.name)) return false;
  m.id = nextId_++;
  machines_.push_back(std::move(m));
  return true;
}
bool MachineryBook::remove(const std::string& name) {
  const std::string t = modules::toLower(name);
  for (auto it = machines_.begin(); it != machines_.end(); ++it)
    if (modules::toLower(it->name) == t) {
      machines_.erase(it);
      return true;
    }
  return false;
}
const Machine* MachineryBook::find(const std::string& name) const {
  const std::string t = modules::toLower(name);
  for (const Machine& m : machines_)
    if (modules::toLower(m.name) == t) return &m;
  return nullptr;
}
std::vector<const Machine*> MachineryBook::search(
    const std::string& text) const {
  std::vector<const Machine*> out;
  for (const Machine& m : machines_)
    if (modules::containsCi(m.name, text) ||
        modules::containsCi(m.notes, text) ||
        modules::containsCi(toString(m.kind), text) ||
        modules::containsCi(machineKindNameIt(m.kind), text))
      out.push_back(&m);
  return out;
}
std::vector<const Machine*> MachineryBook::byKind(MachineKind k) const {
  std::vector<const Machine*> out;
  for (const Machine& m : machines_)
    if (m.kind == k) out.push_back(&m);
  return out;
}
double MachineryBook::totalFootprintM2() const {
  double t = 0;
  for (const Machine& m : machines_) t += m.footprintAreaM2();
  return t;
}

std::string MachineryBook::toJson() const {
  using namespace detail;
  std::string out = "{\"machines\":[";
  bool first = true;
  for (const Machine& m : machines_) {
    if (!first) out += ",";
    first = false;
    out += "{\"name\":" + jsonStr(m.name) +
           ",\"kind\":" + jsonStr(toString(m.kind)) +
           ",\"centerXM\":" + jsonNum(m.centerXM) +
           ",\"centerZM\":" + jsonNum(m.centerZM) +
           ",\"diameterM\":" + jsonNum(m.diameterM) +
           ",\"widthM\":" + jsonNum(m.widthM) +
           ",\"depthM\":" + jsonNum(m.depthM) +
           ",\"round\":" + (m.round ? "true" : "false") +
           ",\"travelM\":" + jsonNum(m.travelM) +
           ",\"maxSpeedMps\":" + jsonNum(m.maxSpeedMps) +
           ",\"accelMps2\":" + jsonNum(m.accelMps2) +
           ",\"maxRpm\":" + jsonNum(m.maxRpm) +
           ",\"angularAccelDegS2\":" + jsonNum(m.angularAccelDegS2) +
           ",\"loadMassKg\":" + jsonNum(m.loadMassKg) +
           ",\"capacityKg\":" + jsonNum(m.capacityKg) +
           ",\"notes\":" + jsonStr(m.notes) + "}";
  }
  return out + "]}";
}
bool MachineryBook::fromJson(const std::string& text, std::string* error) {
  const auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("machines");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing machines array";
    return false;
  }
  MachineryBook tmp;
  for (const detail::Json& j : arr->arr) {
    Machine m;
    m.name = j.getStr("name");
    const auto k = machineKindFromString(j.getStr("kind", "Revolve"));
    if (!k) {
      if (error) *error = "unknown machine kind";
      return false;
    }
    m.kind = *k;
    m.centerXM = j.getNum("centerXM");
    m.centerZM = j.getNum("centerZM", -4);
    m.diameterM = j.getNum("diameterM", 8);
    m.widthM = j.getNum("widthM", 2);
    m.depthM = j.getNum("depthM", 2);
    m.round = j.getBool("round");
    m.travelM = j.getNum("travelM");
    m.maxSpeedMps = j.getNum("maxSpeedMps");
    m.accelMps2 = j.getNum("accelMps2");
    m.maxRpm = j.getNum("maxRpm");
    m.angularAccelDegS2 = j.getNum("angularAccelDegS2");
    m.loadMassKg = j.getNum("loadMassKg");
    m.capacityKg = j.getNum("capacityKg");
    m.notes = j.getStr("notes");
    if (!tmp.add(m)) {
      if (error) *error = "invalid or duplicate machine: " + m.name;
      return false;
    }
  }
  *this = std::move(tmp);
  return true;
}
std::string MachineryBook::scheduleCsv(const StageBox& box) const {
  std::vector<const Machine*> sorted;
  for (const Machine& m : machines_) sorted.push_back(&m);
  std::sort(sorted.begin(), sorted.end(), [](const Machine* a,
                                             const Machine* b) {
    return modules::toLower(a->name) < modules::toLower(b->name);
  });
  std::string out = std::string(kMachineryDisclaimer) + "\n";
  out += "name,kind,center_x_m,center_z_m,footprint_m2,travel_m,"
         "load_kg,capacity_kg,status,notes\n";
  (void)box;
  for (const Machine* m : sorted) {
    char buf[512];
    std::snprintf(buf, sizeof buf, "%.2f,%.2f,%.2f,%.2f,%.0f,%.0f",
                  m->centerXM, m->centerZM, m->footprintAreaM2(), m->travelM,
                  m->loadMassKg, m->capacityKg);
    out += csvCell(m->name) + "," + toString(m->kind) + "," + buf + "," +
           toString(machineStatus(*m)) + "," + csvCell(m->notes) + "\n";
  }
  return out;
}

} // namespace lumen::stage8
