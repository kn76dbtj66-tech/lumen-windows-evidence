#pragma once
// LUMEN stage4 — truss rigging loads model (Stage Designer depth 4).
//
// *** PLANNING / VISUALIZATION MODEL ONLY — NOT STRUCTURAL ENGINEERING. ***
// This is a simple static beam model over USER-ENTERED nominal masses and
// USER-ENTERED rated capacities. It does not know the real truss, motors,
// slings, venue steel, dynamic loads or local regulations, and a result of
// "within entered ratings" must NEVER be read as "safe to rig". Every report
// carries kRiggingDisclaimer; unknown ratings report status Unknown, never Ok.
// Qualified riggers and manufacturer load tables govern real rigging.
// Demo mode: no physical output of any kind.
#include "lumen/modules/common.hpp"
#include "lumen/stage4/placement.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage4 {
using modules::Vec3;

inline constexpr const char* kRiggingDisclaimer =
    "PLANNING ESTIMATE ONLY - simple static model over user-entered nominal "
    "masses/ratings; NOT a structural or rigging calculation and NOT a "
    "safety certification. Verify with manufacturer load tables and a "
    "qualified rigger before rigging anything.";

// One support (motor / dead-hang point) under a span. positionM is measured
// along the span from its start. ratedKg = user-entered capacity of the
// weakest element in that leg (0 = unknown).
struct RigSupport {
  std::string name;                   // e.g. "Motor A"
  double positionM = 0;
  double ratedKg = 0;
  double selfMassKg = 0;              // motor + steel + cable pick, nominal
};

// A point load hung on a span (fixture, speaker, scenic piece...).
struct RigPointLoad {
  std::uint64_t id = 0;
  std::string label;
  std::uint64_t fixtureId = 0;        // placement link, 0 = manual load
  double positionM = 0;               // along span from start
  double massKg = 0;                  // nominal
  double dynamicFactor = 1.0;         // user allowance multiplier (>=1 typical)
};

// A uniformly distributed load over [fromM,toM] (cable loom, drape, LED wall
// approximated as UDL...). kgPerM nominal.
struct RigDistributedLoad {
  std::string label;
  double fromM = 0, toM = 0;
  double kgPerM = 0;
};

// One truss span between/over its supports. Rated values are user-entered
// from the manufacturer's table for THIS span/support configuration;
// 0 = unknown (utilization then reports Unknown, never Ok).
struct RigSpan {
  std::uint64_t id = 0;
  std::string name;                   // e.g. "LX1 truss 12 m"
  std::uint64_t hangPositionId = 0;   // placement link, 0 = standalone
  Vec3 start, end;                    // world endpoints (for plot labels)
  double lengthM = 0;                 // 0 = derive from start/end
  double selfMassPerMKg = 0;          // truss + cable, nominal
  double ratedUdlKgPerM = 0;          // manufacturer UDL rating (entered)
  double ratedPointKg = 0;            // manufacturer point-load rating (entered)
  double ratedMomentKgM = 0;          // optional bending-moment rating (entered)
  std::vector<RigSupport> supports;   // sorted by positionM by the solver
  std::vector<RigPointLoad> pointLoads;
  std::vector<RigDistributedLoad> distributedLoads;
  [[nodiscard]] double spanLengthM() const;
  [[nodiscard]] bool valid() const;
};

enum class LoadStatus { Unknown, WithinRatings, NearLimit, OverRatings };
const char* toString(LoadStatus s);

struct SupportReaction {
  std::string name;
  double positionM = 0;
  double reactionKg = 0;              // static reaction incl. factored loads
  double totalAtPointKg = 0;          // reaction + support self mass
  double ratedKg = 0;
  double utilization01 = -1;          // -1 = unknown rating
  LoadStatus status = LoadStatus::Unknown;
  bool uplift = false;                // negative reaction (overhang tip-over)
};

struct SpanLoadReport {
  std::uint64_t spanId = 0;
  std::string name;
  double lengthM = 0;
  double trussSelfKg = 0, pointLoadKg = 0, distributedKg = 0;
  double totalSuspendedKg = 0;        // everything the supports carry
  double equivalentUdlKgPerM = 0;     // total / length (comparison aid only)
  double centerOfGravityM = 0;        // along span, from start
  std::vector<SupportReaction> reactions;
  double maxShearKg = 0, maxShearAtM = 0;
  double maxMomentKgM = 0, maxMomentAtM = 0;   // |M| peak (sampled + exact pts)
  double worstPointLoadKg = 0;        // heaviest single factored point load
  double udlUtilization01 = -1, pointUtilization01 = -1, momentUtilization01 = -1;
  LoadStatus status = LoadStatus::Unknown;
  bool staticallyDeterminate = false; // exactly 2 supports = exact statics;
                                      // otherwise tributary-area estimate
  std::vector<std::string> warnings;  // human-readable, incl. unknowns
  std::string disclaimer = kRiggingDisclaimer;
};

// Solve one span. designFactor (>=1) multiplies all loads before comparison
// with ratings (user's safety allowance; default 1 = raw static estimate).
// nearLimit01: utilization at/above which status becomes NearLimit.
SpanLoadReport analyzeSpan(const RigSpan& span, double designFactor = 1.0,
                           double nearLimit01 = 0.85);

// Shear V(x) / bending moment M(x) in kg / kg·m at distance x along the span
// (two-support statics; for other support counts, tributary reactions).
// Sign: M positive sagging. Exposed for diagram plotting.
double shearAtKg(const RigSpan& span, double xM, double designFactor = 1.0);
double momentAtKgM(const RigSpan& span, double xM, double designFactor = 1.0);
struct DiagramSample { double xM, shearKg, momentKgM; };
std::vector<DiagramSample> loadDiagram(const RigSpan& span, int samples = 49,
                                       double designFactor = 1.0);

// Two-leg bridle: a load W hung from two points; leg tensions from geometry
// (static, in the vertical plane of the two points). Angles from vertical.
struct BridleResult {
  bool valid = false;
  double legAKg = 0, legBKg = 0;      // tension per leg (kg-force)
  double angleADeg = 0, angleBDeg = 0; // from vertical
  double apexHeightM = 0;             // apex above the higher pick point... see cpp
  std::vector<std::string> warnings;  // shallow-angle tension amplification etc.
};
// Picks A/B at heights aYM/bYM, horizontal distance apartM; apex (load point)
// horizontal offset from A = apexFromAM, hanging apexDropM below the lower
// pick's height reference... Precisely: apex at (apexFromAM, min(aY,bY)-drop).
BridleResult analyzeBridle(double loadKg, double apartM, double apexFromAM,
                           double apexDropM, double aYM = 0, double bYM = 0);
// Symmetric shortcut: equal legs, included angle between legs.
BridleResult analyzeSymmetricBridle(double loadKg, double legLengthM, double apartM);

// Build point loads for a span from placed fixtures on its hang position
// (mass from the placement, position projected on the span line). Fixtures
// with unknown mass (0) are included and flagged in `unknownMassIds`.
std::vector<RigPointLoad> pointLoadsFromPlacements(
    const RigSpan& span, const PlacementBook& book,
    std::vector<std::uint64_t>* unknownMassIds = nullptr);

// ------------------------------------------------------------------ rig book
class RigBook {
 public:
  bool addSpan(RigSpan s);            // assigns id when 0, rejects invalid
  bool removeSpan(std::uint64_t id);
  RigSpan* span(std::uint64_t id);
  const RigSpan* span(std::uint64_t id) const;
  const std::vector<RigSpan>& spans() const { return spans_; }
  std::vector<SpanLoadReport> analyzeAll(double designFactor = 1.0,
                                         double nearLimit01 = 0.85) const;
  double totalSuspendedKg(double designFactor = 1.0) const;
  LoadStatus worstStatus(double designFactor = 1.0, double nearLimit01 = 0.85) const;
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Paperwork table; first line is the disclaimer as a comment row.
  std::string reportCsv(double designFactor = 1.0, double nearLimit01 = 0.85) const;
 private:
  std::vector<RigSpan> spans_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage4
