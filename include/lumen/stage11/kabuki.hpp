#pragma once
// LUMEN stage11 — kabuki / drop reveal planning (Stage Designer depth 11).
// Suspended fabric drops and payload drops (streamers, confetti, balloons,
// nets) on a pin bar: pin count/spacing/positions, fabric area and entered
// mass, per-pin load vs an entered capacity, free-fall timing for fabric,
// release stagger spread and payload landing-zone density.
// *** PLANNING MODEL ONLY: quantities from entered dimensions/figures. It is
// NOT rigging or overhead-load certification, never drives solenoids or any
// release mechanism, and free-fall time is a drag-free lower bound (real
// fabric falls slower). Drag-dominated payloads report no fall time at all
// rather than an invented one. Unknown figures stay unknown (nullopt). ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// z=0, stage extends to negative z, stage-left = +X. yawDeg rotates the bar
// about Y like flats (0 = bar along X, pins spread stage-right to stage-left).
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage11 {
using modules::Vec3;

inline constexpr const char* kKabukiDisclaimer =
    "PLANNING ONLY - drop quantities are not rigging or overhead-load "
    "certification and never drive a release";
inline constexpr double kGravityMps2 = 9.80665;

enum class DropKind { FabricDrop, FabricReveal, StreamerDrop, ConfettiDrop, BalloonDrop, NetDrop };
const char* toString(DropKind k);        // "FabricDrop"
const char* dropKindNameIt(DropKind k);  // "Caduta telo (kabuki)"
std::optional<DropKind> dropKindFromString(const std::string& s);  // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("kabuki finale" -> FabricDrop, "coriandoli" -> ConfettiDrop).
std::optional<DropKind> suggestDropKind(const std::string& label);
// True when the suspended load is fabric sized by area (drop/reveal/net);
// false for payload drops sized by an entered payload mass.
bool isFabricKind(DropKind k);
// True when a drag-free fall time is a meaningful planning bound (fabric
// kinds); payload kinds are drag-dominated and report nullopt.
bool hasFreeFallEstimate(DropKind k);

struct DropUnit {
  std::uint64_t id = 0;
  std::string name;  // "Kabuki finale", "Coriandoli"
  DropKind kind = DropKind::FabricDrop;
  double centerXM = 0, centerZM = -4;
  double yawDeg = 0;
  double widthM = 10;       // bar / fabric width
  double dropHeightM = 6;   // fabric height, also the fall distance
  double trimHeightM = 7;   // bar height above the floor
  double fullnessFactor = 1.0;      // entered fabric fullness (>= 1 typical)
  double fabricMassKgPerM2 = 0;     // entered; 0 = unknown
  double payloadMassKg = 0;         // entered (payload kinds); 0 = unknown
  double pinSpacingM = 0.5;         // entered max pin spacing; 0 = unknown
  double pinCapacityKg = 0;         // entered per-pin capacity; 0 = unknown
  double staggerMsPerPin = 0;       // entered release stagger; 0 = simultaneous
  double maxReleaseSpreadMs = 0;    // entered planning max; 0 = unset
  double endAllowanceM = 0.25;      // bar allowance beyond each fabric edge
  double spreadDepthM = 0;          // entered landing-zone depth; 0 = unknown
  std::string notes;
  [[nodiscard]] bool finite() const;
  // Fabric area incl. entered fullness. 0 for payload kinds / bad size.
  [[nodiscard]] double fabricAreaM2() const;
  // Bottom edge height of the hung fabric: trim - drop height. Negative
  // means the fabric pools on the floor (validation flags it).
  [[nodiscard]] double clearanceBelowM() const;
  [[nodiscard]] double barLengthM() const;  // width + 2 * end allowance
};

// -------------------------------------------------------------------- pins
// Pins so no bay exceeds the entered spacing, both ends pinned:
// ceil(width/spacing)+1. nullopt when spacing unentered/non-positive.
std::optional<int> pinCount(const DropUnit& d);
// Actual even spacing once the count is rounded up. nullopt as above.
std::optional<double> actualPinSpacingM(const DropUnit& d);
// Pin positions along the bar at trim height, stage-right to stage-left.
// Empty when the pin count is unknown.
std::vector<Vec3> pinPositions(const DropUnit& d);

// -------------------------------------------------------------------- mass
// Suspended mass: fabric area x entered areal density, or the entered
// payload mass. nullopt when the relevant figure is unentered.
std::optional<double> suspendedMassKg(const DropUnit& d);
// Even-share load per pin (planning arithmetic, not a load path).
// nullopt when mass or pin count is unknown.
std::optional<double> perPinLoadKg(const DropUnit& d);
enum class PinLoadStatus { Unknown, WithinEnteredCapacity, OverEnteredCapacity };
const char* toString(PinLoadStatus s);
// Unknown whenever mass, pin count or entered capacity is missing — never
// reported as within capacity by default.
PinLoadStatus pinLoadStatus(const DropUnit& d);

// ------------------------------------------------------------------ timing
// Drag-free fall time sqrt(2h/g) over the drop height, fabric kinds only;
// nullopt for drag-dominated payloads / non-positive height. Real fabric
// with air drag falls slower: this is a lower bound, not a cue guarantee.
std::optional<double> fallTimeS(const DropUnit& d);
// Drag-free speed at the floor sqrt(2gh), fabric kinds only, as above.
std::optional<double> impactSpeedMps(const DropUnit& d);
// First-to-last pin release spread: (pins-1) * entered stagger.
// nullopt when the pin count is unknown.
std::optional<double> releaseSpreadMs(const DropUnit& d);
// Spread + fall time. nullopt when either part is unknown.
std::optional<double> totalRevealTimeS(const DropUnit& d);

// ----------------------------------------------------------------- landing
// Landing-zone area: width x entered spread depth. nullopt unentered.
std::optional<double> landingAreaM2(const DropUnit& d);
// Payload density over the landing zone, kg/m2. nullopt when payload mass
// or spread depth is unentered.
std::optional<double> landingDensityKgPerM2(const DropUnit& d);
// AI-hook explain (data only): one-line summary incl. disclaimer tag.
std::string explainDrop(const DropUnit& d);

// -------------------------------------------------------------- validation
struct DropDiagnostic {
  std::string code;   // "pin-over-capacity", "fabric-pools", ...
  std::string level;  // "error" | "warning" | "info"
  std::string drop;   // drop name, "" for book-wide findings
  std::string message;
};
// Per-drop checks (non-finite, non-positive size, pin spacing unknown,
// fabric pooling / trim below drop height, mass figure missing, per-pin
// load over the entered capacity, capacity unentered, release spread over
// the entered planning max, fullness below 1, payload landing zone reaching
// downstage of the plaster line, bar downstage of the plaster line) plus
// duplicate names (ci) and landing-zone plan overlaps (shared edges exempt;
// drops without an entered spread depth cannot overlap-check).
std::vector<DropDiagnostic> validateDrops(const std::vector<DropUnit>& drops);

// ------------------------------------------------------------------- book
class DropBook {
 public:
  bool add(DropUnit d);  // assigns id; rejects empty/dup name (ci), bad size
  bool remove(const std::string& name);
  const DropUnit* find(const std::string& name) const;  // ci
  std::vector<const DropUnit*> search(const std::string& text) const;
  std::vector<const DropUnit*> byKind(DropKind k) const;
  double totalFabricAreaM2() const;
  // Sums of known figures; unknown counts say how many entries contributed
  // nothing, so a total is never read as complete.
  double knownSuspendedMassKg() const;
  int unknownMassCount() const;
  int knownPinCount() const;
  int unknownPinCount() const;
  const std::vector<DropUnit>& drops() const { return drops_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Pin schedule in name order; disclaimer is the first line. Unknown
  // quantities print as "unknown", never as 0.
  std::string scheduleCsv() const;

 private:
  std::vector<DropUnit> drops_;
  std::uint64_t nextId_ = 1;
};

}  // namespace lumen::stage11
