#pragma once
// LUMEN stage7 — stage decks, tiers, stairs & ramps (depth 7).
// Tiling a platform footprint from stock deck sizes (guillotine
// layout, uncovered slivers reported, never hidden), leg-corner
// estimate, bill of materials, choir/band tier generation, stair
// geometry (risers/treads/going/stringer, Blondel comfort figure),
// ramp gradients and a platform book with same-height overlap checks.
// *** PLANNING MODEL ONLY: deck counts, leg estimates and stair/ramp
// figures are authoring aids over entered dimensions. They are NOT a
// structural or load-rating calculation and NOT building-code
// compliance. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage
// edge z=0, stage extends to negative z. Stage-left (SL) is +X.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::stage7 {
using modules::Vec3;

inline constexpr const char* kDeckDisclaimer =
    "PLANNING ONLY - deck/leg/stair figures are not structural, "
    "load-rating or building-code compliance";

// ------------------------------------------------------------ stock decks
struct StockDeck {
  std::string name;      // "2x1", "1x1", ... (size label, no brand)
  double widthM = 2.0;   // x extent before rotation
  double depthM = 1.0;   // z extent before rotation
  double massKg = 0;     // nominal entered mass, 0 = unknown
  [[nodiscard]] bool finite() const;
  [[nodiscard]] double areaM2() const;
};
// Common metric staging footprints, largest first. Masses are nominal
// planning figures only (see disclaimer).
std::vector<StockDeck> builtinStockDecks();

struct DeckPlacement {
  std::string stockName;
  double centerXM = 0, centerZM = 0;
  double widthM = 0, depthM = 0;   // as placed (after rotation)
  bool rotated = false;            // stock turned 90 degrees
  double levelHeightM = 0;         // platform top height
};

struct DeckDiagnostic {
  std::string code;
  std::string level;   // "error" | "warning" | "info"
  std::string message;
};

struct DeckPlan {
  bool valid = false;
  double platformWidthM = 0, platformDepthM = 0, levelHeightM = 0;
  std::vector<DeckPlacement> placements;
  double coveredAreaM2 = 0;    // sum of placed deck areas
  double uncoveredAreaM2 = 0;  // platform area no stock deck could fill
  double totalMassKg = 0;      // nominal; unknown-mass decks add 0
  int unknownMassDecks = 0;
  std::vector<DeckDiagnostic> diagnostics;
  // Counts by stock name, in first-use order.
  std::vector<std::pair<std::string, int>> countsByStock() const;
  // Distinct deck corners (rounded to cm): shared corners share one
  // leg in this estimate. Real systems differ — planning only.
  int legCorners() const;
};

// Tile a width x depth platform whose downstage-left corner (min x,
// max z is NOT used: origin is the min-x / min-z corner) sits at
// (originXM, originZM). Guillotine layout: repeatedly place the
// largest-area stock deck (either orientation) that fits the current
// rectangle, then recurse into the right and far strips. Slivers no
// stock fits are reported as uncovered area. Placements are capped
// at 5000 (diagnostic when hit). Invalid (valid=false) only for
// non-finite/non-positive platform size or an empty stock list.
DeckPlan tilePlatform(double widthM, double depthM,
                      const std::vector<StockDeck>& stock,
                      double levelHeightM = 0.4, double originXM = 0,
                      double originZM = 0);
// AI-hook explain (data only): one-line summary of a tiling result.
std::string explainDeckPlan(const DeckPlan& plan);

// ------------------------------------------------------------------ tiers
struct TierLevel {
  std::string name;        // "Tier 1" .. (1 = lowest, downstage)
  double widthM = 0, depthM = 0, heightM = 0;
  double centerZM = 0;     // tiers step upstage (-z) as they rise
};
// Choir/band riser tiers: `tiers` platforms of equal depth, each
// rising risePerTierM above the previous, first at firstHeightM,
// front edge of tier 1 at frontZM. Sanitizes impossible values
// (tiers clamped 1..20); empty only for non-finite input.
std::vector<TierLevel> generateTiers(int tiers, double widthM,
                                     double depthPerTierM,
                                     double risePerTierM,
                                     double firstHeightM, double frontZM = 0);
// Total footprint depth and top height of a tier set (0 when empty).
double tiersFootprintDepthM(const std::vector<TierLevel>& tiers);
double tiersTopHeightM(const std::vector<TierLevel>& tiers);

// ----------------------------------------------------------------- stairs
struct StairPlan {
  bool valid = false;
  double totalRiseM = 0;
  int risers = 0;            // steps up, incl. the final onto platform
  int treads = 0;            // horizontal boards (risers - 1)
  double riserM = 0;         // actual rise per step
  double treadM = 0;         // going per tread
  double goingM = 0;         // total horizontal run of the treads
  double stringerM = 0;      // sloped length, floor to platform edge
  double angleDeg = 0;       // pitch of the stringer
  double blondelM = 0;       // 2*riser + tread comfort figure
  bool blondelOk = false;    // within the usual 0.60..0.65 m band
  std::vector<std::string> warnings;
};
// Risers = ceil(rise / targetRiser) so the actual riser never exceeds
// the target. The top tread is the platform itself, hence
// treads = risers - 1 and going = treads * treadM.
StairPlan planStairs(double totalRiseM, double targetRiserM = 0.17,
                     double treadM = 0.28);

// ------------------------------------------------------------------ ramps
struct RampPlan {
  bool valid = false;
  double riseM = 0;
  double gradientDenominator = 0;  // 12 means 1:12
  double runM = 0;                 // horizontal length needed
  double lengthM = 0;              // sloped surface length
  double angleDeg = 0;
  std::vector<std::string> warnings;
};
// Run needed for a rise at 1:denominator. Denominators below 8 warn
// as steep (planning hint only, not a compliance judgement).
RampPlan planRamp(double riseM, double gradientDenominator = 12.0);
// Gradient denominator a given run achieves for a rise; 0 when it
// cannot be computed (non-positive/non-finite input).
double rampGradientForRun(double riseM, double runM);

// Guardrail planning hint: true when a platform edge at this height
// is at/above the entered threshold. Not a code judgement.
bool guardrailHint(double platformHeightM, double thresholdM = 0.6);

// ----------------------------------------------------------- platform book
enum class PlatformKind { Platform, Tier, Stairs, Ramp };
const char* toString(PlatformKind k);
const char* platformKindNameIt(PlatformKind k); // Pedana/Gradone/Scala/Rampa
std::optional<PlatformKind> platformKindFromString(const std::string& s);

struct Platform {
  std::uint64_t id = 0;
  std::string name;
  PlatformKind kind = PlatformKind::Platform;
  double centerXM = 0, centerZM = 0;
  double widthM = 4.0, depthM = 2.0, heightM = 0.4; // top height
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] double areaM2() const;
};

struct PlatformOverlap {
  std::string a, b;
  double overlapAreaM2 = 0;
};

class DeckBook {
 public:
  // Assigns id. Rejects empty/duplicate name (ci), non-finite or
  // non-positive footprint.
  bool add(Platform p);
  bool remove(const std::string& name);
  const Platform* find(const std::string& name) const; // ci
  std::vector<const Platform*> search(const std::string& text) const;
  double totalAreaM2() const;
  // Footprint overlaps between platforms whose top heights are within
  // heightToleranceM (stacked tiers at different heights are fine).
  std::vector<PlatformOverlap> overlaps(double heightToleranceM = 0.01) const;
  const std::vector<Platform>& platforms() const { return platforms_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Aggregated bill of materials: every platform tiled with the given
  // stock (stairs/ramps listed but not tiled). Disclaimer first line.
  std::string bomCsv(const std::vector<StockDeck>& stock) const;
  std::string bomCsv() const; // builtin stock

 private:
  std::vector<Platform> platforms_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage7
