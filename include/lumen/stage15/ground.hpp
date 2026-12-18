#pragma once
// LUMEN stage15 — ground protection / trackway planning (depth 15).
// Trackway, pedestrian mats, turf protection, road plates and deck
// panels over an entered rectangle: panel grid, covered area and
// overshoot, fixings, entered-mass totals, ground pressure from an
// entered load (with/without entered load-spreading), transport stacks.
// *** PLANNING MODEL ONLY: no ground-bearing, structural, vehicle or
// environmental standard is embedded; every load/limit is entered and
// an unentered figure is Unknown, never "safe" or "compliant". ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage15 {
using modules::Vec3;

inline constexpr const char* kGroundDisclaimer =
    "PLANNING ONLY - ground figures use entered loads/limits, not a "
    "ground-bearing, structural, vehicle or environmental assessment";

enum class GroundKind { Trackway, PedestrianMat, TurfProtection, RoadPlate, DeckPanel };
const char* toString(GroundKind k);
const char* groundKindNameIt(GroundKind k);
std::optional<GroundKind> groundKindFromString(const std::string& s);
std::optional<GroundKind> suggestGroundKind(const std::string& label);

struct GroundRun {
  std::uint64_t id = 0;
  std::string name;
  GroundKind kind = GroundKind::Trackway;
  Vec3 base{8, 0, 18};            // plan centre of the run rectangle
  double lengthM = 20;
  double widthM = 3;
  double panelLengthM = 3;
  double panelWidthM = 1;
  double panelThicknessM = 0.02;
  int fixingsPerPanel = 4;
  int quantity = 1;               // identical runs
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  double panelMassKg = 0;
  double fixingsMassKgPerPanel = 0;  // both masses or unknown
  double loadKg = 0;                 // entered load on the run
  double contactPatchM2 = 0;         // entered tyre/foot contact area
  double spreadFactor = 0;           // entered area multiplier via panels
  double maxPressureKpa = 0;
  double maxOvershootPercent = 0;
  double minWidthM = 0;
  int maxStackPanels = 0;            // entered transport stack limit
  double gradientPercent = 0;        // entered ground gradient
  double maxGradientPercent = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

int panelsAlong(const GroundRun& g);     // ceil(length/panelLength)
int panelsAcross(const GroundRun& g);    // ceil(width/panelWidth)
int panelCount(const GroundRun& g);
double coveredLengthM(const GroundRun& g);
double coveredWidthM(const GroundRun& g);
double runAreaM2(const GroundRun& g);        // entered rectangle
double coveredAreaM2(const GroundRun& g);    // panel grid
double overshootAreaM2(const GroundRun& g);
double overshootPercent(const GroundRun& g); // of entered area
int totalFixings(const GroundRun& g);
double panelVolumeM3(const GroundRun& g);    // all panels, one run
std::optional<double> groundTotalMassKg(const GroundRun& g);  // per run
// Pressure of entered load spread over the whole covered area.
std::optional<double> meanPressureKpa(const GroundRun& g);
// Pressure on the entered contact patch alone (no panels).
std::optional<double> patchPressureKpa(const GroundRun& g);
// Pressure after entered spreading, capped at the covered area.
std::optional<double> spreadPressureKpa(const GroundRun& g);
std::optional<double> effectiveSpreadAreaM2(const GroundRun& g);
std::optional<int> stackCount(const GroundRun& g);
std::optional<double> stackFootprintM2(const GroundRun& g);

enum class GroundPressureStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(GroundPressureStatus s);
GroundPressureStatus groundPressureStatus(const GroundRun& g);  // spread if known else mean
enum class GroundOvershootStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(GroundOvershootStatus s);
GroundOvershootStatus groundOvershootStatus(const GroundRun& g);
enum class GroundWidthStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(GroundWidthStatus s);
GroundWidthStatus groundWidthStatus(const GroundRun& g);
enum class GroundGradientStatus { Unknown, WithinEnteredMax, OverEnteredMax, NotApplicable };
const char* toString(GroundGradientStatus s);
GroundGradientStatus groundGradientStatus(const GroundRun& g);
std::string explainGround(const GroundRun& g);

struct GroundDiagnostic { std::string code, level, run, message; };
std::vector<GroundDiagnostic> validateGround(const std::vector<GroundRun>& runs);

class GroundBook {
 public:
  bool add(GroundRun g);
  bool remove(const std::string& name);
  const GroundRun* find(const std::string& name) const;
  std::vector<const GroundRun*> search(const std::string& text) const;
  std::vector<const GroundRun*> byKind(GroundKind k) const;
  int totalQuantity() const;
  int totalPanels() const;
  double totalCoveredAreaM2() const;
  std::optional<double> totalMassKg() const;
  int unknownMassCount() const;
  int overPressureCount() const;
  std::optional<std::string> largestRunName() const;  // covered area
  const std::vector<GroundRun>& runs() const { return runs_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<GroundRun> runs_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage15
