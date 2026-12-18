#pragma once
// LUMEN stage16 — marquee / tent planning (depth 16).
// Frame/pole/stretch tents, pagodas and canopies: bay grid, footprint,
// roof/gable/sidewall areas, enclosed volume, doors, anchors and entered
// ballast, entered occupancy density, entered-mass totals.
// *** PLANNING MODEL ONLY: no structural, wind, fire, egress, occupancy
// or licensing standard is embedded; every load/limit is entered and an
// unentered figure is Unknown, never "safe" or "compliant". ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage16 {
using modules::Vec3;

inline constexpr const char* kMarqueeDisclaimer =
    "PLANNING ONLY - marquee figures use entered loads/limits, not a "
    "structural, wind, fire, egress or occupancy assessment";

enum class MarqueeKind { FrameTent, PoleTent, StretchTent, Pagoda, Canopy };
const char* toString(MarqueeKind k);
const char* marqueeKindNameIt(MarqueeKind k);
std::optional<MarqueeKind> marqueeKindFromString(const std::string& s);
std::optional<MarqueeKind> suggestMarqueeKind(const std::string& label);

struct Marquee {
  std::uint64_t id = 0;
  std::string name;
  MarqueeKind kind = MarqueeKind::FrameTent;
  Vec3 base{0, 0, 24};             // plan centre
  double lengthM = 20;
  double widthM = 10;              // clear span in this model
  double eaveHeightM = 2.5;
  double ridgeHeightM = 4;
  double bayLengthM = 5;           // entered nominal bay pitch
  double sidewallHeightM = 2.5;
  double sidewallCoverage = 1;     // fraction of perimeter, 0..1
  double wallPanelWidthM = 5;
  int doorCount = 2;
  double doorWidthM = 2;
  int quantity = 1;                // identical marquees
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  double frameMassKgPerBay = 0;
  double coverMassKgPerM2 = 0;     // both masses or unknown
  double ballastKgPerAnchor = 0;
  double requiredBallastKg = 0;    // entered total requirement
  double occupancyPersons = 0;
  double areaPerPersonM2 = 0;      // entered density figure
  double maxSpanM = 0;
  double minEaveHeightM = 0;
  double maxBayLengthM = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

int marqueeBayCount(const Marquee& m);          // ceil(length/bayLength)
double marqueeActualBayLengthM(const Marquee& m);
double marqueeFootprintM2(const Marquee& m);
double marqueePerimeterM(const Marquee& m);
double marqueeRoofSlopeLengthM(const Marquee& m);  // eave to ridge, one side
double marqueeRoofAreaM2(const Marquee& m);        // both slopes
double marqueeGableAreaM2(const Marquee& m);       // both gable triangles
double marqueeSidewallAreaM2(const Marquee& m);
double marqueeCoverAreaM2(const Marquee& m);       // roof+gables+sidewalls
int marqueeWallPanelCount(const Marquee& m);
double marqueeDoorTotalWidthM(const Marquee& m);
double marqueeVolumeM3(const Marquee& m);  // prism + roof prism (model)
int marqueeAnchorCount(const Marquee& m);  // (bays+1) frames x 2 sides
std::optional<double> marqueeTotalBallastKg(const Marquee& m);
std::optional<double> marqueeBallastShortfallKg(const Marquee& m);
std::optional<int> marqueeCapacityPersons(const Marquee& m);
std::optional<double> marqueeOccupancyUtilisation(const Marquee& m);  // 0..>1
std::optional<double> marqueeTotalMassKg(const Marquee& m);           // per unit

enum class MarqueeSpanStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(MarqueeSpanStatus s);
MarqueeSpanStatus marqueeSpanStatus(const Marquee& m);
enum class MarqueeEaveStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(MarqueeEaveStatus s);
MarqueeEaveStatus marqueeEaveStatus(const Marquee& m);
enum class MarqueeBayStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(MarqueeBayStatus s);
MarqueeBayStatus marqueeBayStatus(const Marquee& m);
enum class MarqueeBallastStatus { Unknown, MeetsEnteredRequirement, BelowEnteredRequirement };
const char* toString(MarqueeBallastStatus s);
MarqueeBallastStatus marqueeBallastStatus(const Marquee& m);
enum class MarqueeOccupancyStatus { Unknown, WithinEnteredCapacity, OverEnteredCapacity };
const char* toString(MarqueeOccupancyStatus s);
MarqueeOccupancyStatus marqueeOccupancyStatus(const Marquee& m);
std::string explainMarquee(const Marquee& m);

struct MarqueeDiagnostic { std::string code, level, marquee, message; };
std::vector<MarqueeDiagnostic> validateMarquee(const std::vector<Marquee>& items);

class MarqueeBook {
 public:
  bool add(Marquee m);
  bool remove(const std::string& name);
  const Marquee* find(const std::string& name) const;
  std::vector<const Marquee*> search(const std::string& text) const;
  std::vector<const Marquee*> byKind(MarqueeKind k) const;
  int totalQuantity() const;
  int totalBays() const;
  double totalFootprintM2() const;
  double totalCoverAreaM2() const;
  std::optional<double> totalMassKg() const;      // all-or-nothing
  std::optional<double> totalBallastKg() const;   // all-or-nothing
  int unknownMassCount() const;
  int overOccupancyCount() const;
  std::optional<std::string> largestMarqueeName() const;  // footprint
  const std::vector<Marquee>& marquees() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<Marquee> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage16
