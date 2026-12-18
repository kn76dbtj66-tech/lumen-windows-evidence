#pragma once
// LUMEN stage12 — rostra / decks, stairs & ramps (Stage Designer depth 12).
// Deck units, landings, tiered risers, stairs and ramps as oriented plan
// rectangles: leg grids, stair riser/tread arithmetic, ramp slope, guardrail
// runs and entered-mass estimates.
// *** PLANNING MODEL ONLY: quantities from entered dimensions/figures. It is
// NOT a structural, load-rating, guardrail, egress or building-code
// assessment; a computed riser or slope is authoring geometry, not a verdict
// that a stair/ramp is compliant or safe. Unknown entered figures stay
// unknown (nullopt), never assumed. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// z=0, stage extends to negative z, stage-left = +X. yawDeg rotates the unit
// about Y: 0 = width along X, depth along Z (local +X -> (cos,0,-sin),
// local +Z -> (sin,0,cos), as stage11 flats).
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage12 {
using modules::Vec3;

inline constexpr const char* kPlatformDisclaimer =
    "PLANNING ONLY - platform/stair/ramp figures are not a structural, "
    "load-rating, guardrail, egress or building-code assessment";

// Guardrail side bits (local frame, yaw 0): which edges carry a rail.
inline constexpr int kRailUpstage = 1;    // local -Z edge
inline constexpr int kRailDownstage = 2;  // local +Z edge
inline constexpr int kRailStageLeft = 4;  // local +X edge
inline constexpr int kRailStageRight = 8; // local -X edge
inline constexpr int kRailAllSides = 15;

enum class PlatformKind { Deck, Landing, TieredRiser, Stair, Ramp, RollingDeck };
const char* toString(PlatformKind k);          // "Deck"
const char* platformKindNameIt(PlatformKind k);  // "Pedana"
std::optional<PlatformKind> platformKindFromString(const std::string& s);  // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("scala SL" -> Stair, "rampa accesso" -> Ramp, "gradinata" -> TieredRiser).
std::optional<PlatformKind> suggestPlatformKind(const std::string& label);
// True for kinds standing on a leg grid (deck/landing/riser/rolling deck).
bool hasLegs(PlatformKind k);
bool isStair(PlatformKind k);
bool isRamp(PlatformKind k);

struct PlatformUnit {
  std::uint64_t id = 0;
  std::string name;  // "Riser row 2", "Scala SL"
  PlatformKind kind = PlatformKind::Deck;
  double centerXM = 0, centerZM = -5;
  double yawDeg = 0;
  double widthM = 2.0, depthM = 1.0;   // plan footprint (stair: width x run)
  double topHeightM = 0.6;             // deck top / total rise (stair/ramp)
  double deckThicknessM = 0.05;
  double legSpacingM = 0;              // entered max leg spacing; 0 = unknown
  double legInsetM = 0.1;              // legs inset from each edge
  double legMassKg = 0;                // entered per leg; 0 = unknown
  double deckMassKgPerM2 = 0;          // entered; 0 = unknown
  // Stair planning figures (entered; 0 = unset, never defaulted).
  double maxRiserM = 0;                // entered planning max riser height
  double minTreadM = 0;                // entered planning min tread depth
  // Ramp planning figure (entered; 0 = unset). Percent = rise/run*100.
  double maxSlopePercent = 0;
  // Guardrail (entered figures; threshold 0 = unset -> status Unknown).
  int guardrailSides = 0;              // kRail* bit mask
  double guardrailHeightM = 0;         // 0 = not entered / no rail height
  double railPostSpacingM = 0;         // entered max post spacing; 0 = unknown
  int midRails = 1;                    // intermediate horizontal rails
  double guardThresholdM = 0;          // entered drop height needing a rail
  int quantity = 1;
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] double footprintAreaM2() const;  // width * depth
  [[nodiscard]] double underVolumeM3() const;    // footprint * top height
  // Plan corners (local +/-w/2, +/-d/2 rotated), y = 0.
  [[nodiscard]] std::vector<Vec3> planCorners() const;
  [[nodiscard]] modules::Aabb bounds() const;  // y = 0..topHeight
};

// --------------------------------------------------------------------- legs
// Leg grid so no bay exceeds the entered spacing, legs inset from the edges:
// per axis ceil(span/spacing)+1 with span = size-2*inset (min 2 per axis when
// the span is positive). nullopt for non-leg kinds, unknown spacing, or an
// inset that leaves no positive span.
std::optional<int> legColumns(const PlatformUnit& p);  // along width
std::optional<int> legRows(const PlatformUnit& p);     // along depth
std::optional<int> legCount(const PlatformUnit& p);
// Actual bay sizes once the grid is chosen. nullopt like legCount.
std::optional<double> actualLegBayWidthM(const PlatformUnit& p);
std::optional<double> actualLegBayDepthM(const PlatformUnit& p);
// Leg length = top height - deck thickness. nullopt when that is <= 0
// (validation flags it) or for non-leg kinds.
std::optional<double> legLengthM(const PlatformUnit& p);
std::optional<double> totalLegLengthM(const PlatformUnit& p);  // one unit

// -------------------------------------------------------------------- stair
// Risers needed so none exceeds the entered planning max:
// ceil(rise/maxRiser). nullopt for non-stairs / max riser unentered.
std::optional<int> riserCount(const PlatformUnit& p);
std::optional<double> actualRiserM(const PlatformUnit& p);  // rise / risers
// Treads = risers-1 (top tread is the deck/landing itself).
std::optional<int> treadCount(const PlatformUnit& p);
// Run needed at the entered planning min tread: treads * minTread.
std::optional<double> requiredRunM(const PlatformUnit& p);
// Tread depth the entered footprint depth actually gives: depth / treads.
std::optional<double> actualTreadM(const PlatformUnit& p);
// Blondel comfort figure 2*riser + tread (planning aid only, not a code
// check). nullopt when riser or tread is unknown.
std::optional<double> blondelM(const PlatformUnit& p);
// Stair pitch from rise over entered run. nullopt for non-stairs/bad run.
std::optional<double> stairAngleDeg(const PlatformUnit& p);

// --------------------------------------------------------------------- ramp
std::optional<double> rampSlopePercent(const PlatformUnit& p);  // rise/run*100
std::optional<double> rampSlopeRatio(const PlatformUnit& p);    // run per 1 rise
std::optional<double> rampAngleDeg(const PlatformUnit& p);
// Run needed to stay at/below the entered planning max slope.
std::optional<double> requiredRampRunM(const PlatformUnit& p);
// Sloped surface length (hypotenuse of rise and run).
std::optional<double> rampSurfaceLengthM(const PlatformUnit& p);
std::optional<double> rampSurfaceAreaM2(const PlatformUnit& p);  // width * slope len

// ---------------------------------------------------------------- guardrail
// Total rail run over the masked sides (stair/ramp: masked long sides use
// the sloped length, masked ends use the width). 0 when no side is masked.
double guardrailLengthM(const PlatformUnit& p);
// Posts so no bay exceeds the entered spacing, both ends of each run posted
// (corner posts therefore counted per run — a visible over-count, documented,
// never silently merged). nullopt when spacing unentered or no rail.
std::optional<int> railPostCount(const PlatformUnit& p);
// Horizontal rail material: guardrailLength * (1 top rail + midRails).
double railMaterialLengthM(const PlatformUnit& p);

enum class GuardStatus {
  Unknown,               // threshold unentered: never "fine" by default
  BelowEnteredThreshold, // drop at/below the entered threshold
  RailPresent,           // above threshold, at least one side railed
  RailMissing            // above threshold, no side railed
};
const char* toString(GuardStatus s);
GuardStatus guardStatus(const PlatformUnit& p);

// --------------------------------------------------------------------- mass
// Mass of one unit from entered figures: deck area * entered areal density
// (+ legs * entered leg mass for leg kinds). nullopt when any needed figure
// is unknown — never a partial mass.
std::optional<double> platformMassKg(const PlatformUnit& p);
// AI-hook explain (data only): one-line summary incl. disclaimer tag.
std::string explainPlatform(const PlatformUnit& p);

// -------------------------------------------------------------- validation
struct PlatformDiagnostic {
  std::string code;   // "platform-overlap", "ramp-too-steep", ...
  std::string level;  // "error" | "warning" | "info"
  std::string platform;  // unit name, "" for book-wide findings
  std::string message;
};
// Per-unit checks (non-finite, non-positive size/height/quantity, deck
// thickness >= top height, leg spacing unknown, inset swallowing the unit,
// stair max-riser/min-tread unentered, tread below entered minimum, run
// shorter than required, ramp slope over entered planning max / max slope
// unentered, guardrail missing above entered threshold, rail height
// unentered while sides are masked, post spacing unknown, mass figures
// missing, plaster-line crossing) plus duplicate names (ci) and plan
// overlaps (rotated-rectangle SAT; shared edges exempt).
std::vector<PlatformDiagnostic> validatePlatforms(
    const std::vector<PlatformUnit>& units);

// --------------------------------------------------------------------- book
class PlatformBook {
 public:
  bool add(PlatformUnit p);  // assigns id; rejects empty/dup name (ci), bad size
  bool remove(const std::string& name);
  const PlatformUnit* find(const std::string& name) const;  // ci
  std::vector<const PlatformUnit*> search(const std::string& text) const;
  std::vector<const PlatformUnit*> byKind(PlatformKind k) const;
  int totalQuantity() const;
  double totalFootprintAreaM2() const;  // quantity-weighted
  // Sums of known figures; unknown counts say how many entries contributed
  // nothing, so a total is never read as complete.
  int knownLegCount() const;  // quantity-weighted
  int unknownLegCount() const;
  double knownMassKg() const;  // quantity-weighted
  int unknownMassCount() const;
  const std::vector<PlatformUnit>& units() const { return units_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Schedule in name order; disclaimer is the first line. Unknown
  // quantities print as "unknown", never as 0.
  std::string scheduleCsv() const;

 private:
  std::vector<PlatformUnit> units_;
  std::uint64_t nextId_ = 1;
};

}  // namespace lumen::stage12
