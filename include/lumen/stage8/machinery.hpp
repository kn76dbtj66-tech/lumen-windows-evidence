#pragma once
// LUMEN stage8 — stage machinery planning (Stage Designer depth 8).
// Revolves (turntables), traps / stage lifts, orchestra-pit lifts and
// orchestra pits: footprint geometry, trapezoidal move timing (angular
// for revolves, linear for lifts), rim speed, entered-load utilization
// and footprint overlap checks against the stage box.
// *** PLANNING / PAPERWORK MODEL ONLY — NOT MACHINERY ENGINEERING. ***
// Masses, capacities and speeds are user-entered nominal figures; a
// result of "within entered capacity" must NEVER be read as "safe to
// move with people on it". Unknown capacity (0) reports Unknown, never
// Ok. Qualified stage engineers and manufacturer/venue documentation
// govern real machinery. This code never drives motors or lifts.
// Demo mode: no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// z=0, stage extends to negative z. Stage-left (SL) is +X.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::stage8 {
using modules::Vec3;

inline constexpr const char* kMachineryDisclaimer =
    "PLANNING ONLY - entered masses/capacities/speeds, not machinery "
    "certification; unknown capacity is never Ok";

// ------------------------------------------------------------- move timing
// Trapezoidal (or triangular, when the move is too short to reach the
// entered peak speed) velocity profile. Units are the caller's: degrees
// for a revolve, metres for a lift — the arithmetic is identical.
struct MoveProfile {
  bool valid = false;
  double distance = 0;       // absolute move size (deg or m)
  double peakSpeed = 0;      // reached peak (deg/s or m/s)
  double accelS = 0;         // ramp-up time (= ramp-down time)
  double cruiseS = 0;        // time at peak speed (0 when triangular)
  double totalS = 0;         // 2*accelS + cruiseS
  bool triangular = false;   // never reached the entered peak speed
};
// Invalid for non-finite input or non-positive speed/accel. A zero move
// is valid and takes zero time.
MoveProfile planMove(double distance, double maxSpeed, double accel);
// Mean speed over the whole move; 0 when invalid or zero-length.
double moveMeanSpeed(const MoveProfile& p);

// ---------------------------------------------------------------- machines
enum class MachineKind { Revolve, Trap, StageLift, PitLift, OrchestraPit };
const char* toString(MachineKind k);        // "Revolve"
const char* machineKindNameIt(MachineKind k); // "Palcoscenico girevole"
std::optional<MachineKind> machineKindFromString(const std::string& s); // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("girevole" -> Revolve, "botola" -> Trap, unknown -> nullopt, never
// guessed into a default kind).
std::optional<MachineKind> suggestMachineKind(const std::string& label);

struct Machine {
  std::uint64_t id = 0;
  std::string name;                       // "Revolve A", "Trap SL"
  MachineKind kind = MachineKind::Revolve;
  double centerXM = 0, centerZM = -4.0;
  double diameterM = 8.0;                 // revolve / round trap
  double widthM = 2.0, depthM = 2.0;      // rectangular machines / pit
  bool round = false;                     // footprint is a circle
  double travelM = 0;                     // lift vertical travel
  double maxSpeedMps = 0;                 // entered lift speed, 0 = unknown
  double accelMps2 = 0;                   // entered lift accel, 0 = unknown
  double maxRpm = 0;                      // entered revolve speed, 0 = unknown
  double angularAccelDegS2 = 0;           // entered revolve accel, 0 = unknown
  double loadMassKg = 0;                  // entered load (scenery + people)
  double capacityKg = 0;                  // entered rating, 0 = unknown
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] bool isLift() const;      // Trap / StageLift / PitLift
  // Footprint area: circle when round (or a revolve), else width*depth.
  [[nodiscard]] double footprintAreaM2() const;
  [[nodiscard]] double radiusM() const;   // 0 for rectangular machines
  // Floor-plan bounds of the footprint (y = 0 plane).
  [[nodiscard]] modules::Aabb bounds() const;
};

// ------------------------------------------------------------ revolve math
double revolveCircumferenceM(double diameterM);      // 0 when invalid
double revolveRimSpeedMps(double diameterM, double rpm);
// Inverse: rpm that gives a rim speed; 0 when it cannot be computed.
double revolveRpmForRimSpeed(double diameterM, double rimSpeedMps);
// Time for a cue rotation at constant rpm (no ramps); 0 when invalid.
double revolveRotationTimeS(double angleDeg, double rpm);
// Full cue timing with ramps from the machine's entered rpm/accel.
// Invalid when either is unknown (0) — never invents a speed.
MoveProfile planRevolveCue(const Machine& m, double angleDeg);
// Tangential (rim) acceleration implied by the entered angular accel.
double revolveRimAccelMps2(const Machine& m);

// ---------------------------------------------------------------- lift math
// Time to travel `distanceM` (clamped to the machine travel when that
// is entered) with ramps; invalid when speed/accel are unknown.
MoveProfile planLiftMove(const Machine& m, double distanceM);
// Full up-and-return cycle time (2 x full-travel move); 0 when unknown.
double liftCycleTimeS(const Machine& m);

// ------------------------------------------------------------ orchestra pit
// Planning capacity from usable area: floor((area - conductorReserve) /
// areaPerMusician). Defaults are authoring hints only, not a standard.
int pitMusicianCapacity(double widthM, double depthM,
                        double areaPerMusicianM2 = 1.4,
                        double conductorReserveM2 = 2.0);
// Area a given orchestra size wants under the same figures.
double pitAreaNeededM2(int musicians, double areaPerMusicianM2 = 1.4,
                       double conductorReserveM2 = 2.0);

// -------------------------------------------------------------- utilization
enum class MachineStatus { Unknown, WithinEntered, NearEntered, OverEntered };
const char* toString(MachineStatus s);
// loadMass / capacity, nullopt when capacity is unknown (0) or the
// machine is non-finite. Unknown is never silently treated as fine.
std::optional<double> machineUtilization(const Machine& m);
MachineStatus machineStatus(const Machine& m, double nearLimit01 = 0.85);
// AI-hook explain (data only): one-line human chain for the status.
std::string explainMachineStatus(const Machine& m);

// --------------------------------------------------------------- validation
struct StageBox {
  double widthM = 16.0;    // x extent, centred on 0
  double depthM = 10.0;    // plaster line (z=0) to back wall (z=-depth)
  double rimSpeedHintMps = 1.0;  // warn above this entered rim speed
  double liftSpeedHintMps = 0.5; // warn above this entered lift speed
};
struct MachineDiagnostic {
  std::string code;     // stable machine code, e.g. "footprint-offstage"
  std::string level;    // "error" | "warning" | "info"
  std::string machine;  // machine name, "" for book-wide findings
  std::string message;
};
// Per-machine checks: non-finite, footprint outside the stage box (pits
// may sit downstage of z=0 and are exempt from the z check), missing
// entered speed/accel for its kind, over/near/unknown entered capacity,
// rim/lift speed above the planning hints.
std::vector<MachineDiagnostic> validateMachine(const Machine& m,
                                               const StageBox& box);

struct MachineOverlap {
  std::string a, b;
  double overlapAreaM2 = 0;  // AABB-approx for rect/circle mixes
};
// Footprint overlaps between every pair. Circle-circle and rect-rect
// are exact; circle-rect uses the circle's AABB (documented approx).
std::vector<MachineOverlap> machineOverlaps(
    const std::vector<Machine>& machines);
// Whole book: per-machine checks plus duplicate names (ci) and overlaps.
std::vector<MachineDiagnostic> validateMachinery(
    const std::vector<Machine>& machines, const StageBox& box);

// ------------------------------------------------------------------- book
class MachineryBook {
 public:
  // Assigns id. Rejects empty/duplicate name (ci) and non-finite or
  // non-positive footprint for the machine's shape.
  bool add(Machine m);
  bool remove(const std::string& name);
  const Machine* find(const std::string& name) const;  // ci
  std::vector<const Machine*> search(const std::string& text) const;
  std::vector<const Machine*> byKind(MachineKind k) const;
  double totalFootprintM2() const;
  const std::vector<Machine>& machines() const { return machines_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Schedule in name order; disclaimer is the first line.
  std::string scheduleCsv(const StageBox& box = {}) const;

 private:
  std::vector<Machine> machines_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage8
