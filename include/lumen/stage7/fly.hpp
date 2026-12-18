#pragma once
// LUMEN stage7 — fly system / line sets (Stage Designer depth 7).
// Battens (line sets) hung over the stage: position from the plaster
// (proscenium) line, low/high trims, entered load masses, counterweight
// arbor arithmetic, lift-line spacing, trim presets, fly-cue timing
// estimates and a line-set schedule for paperwork.
// *** PLANNING / PAPERWORK MODEL ONLY — NOT RIGGING ENGINEERING. ***
// Masses and capacities are user-entered nominal figures; a result of
// "within entered capacity" must NEVER be read as "safe to fly".
// Unknown capacity (0) reports Unknown, never Ok. Qualified riggers and
// manufacturer/venue documentation govern real flying. This code never
// drives winches or motors. Demo mode: no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// (plaster line) z=0, stage extends to negative z, so a line set at
// positionFromPlasterM = d sits at z = -d. Stage-left (SL) is +X.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::stage7 {
using modules::Vec3;

inline constexpr const char* kFlyDisclaimer =
    "PLANNING ONLY - entered masses/capacities, not rigging certification; "
    "unknown capacity is never Ok";

// ------------------------------------------------------------- line sets
enum class LineSetKind { Counterweight, DeadHang, Motorized, Hemp };
const char* toString(LineSetKind k);        // "Counterweight"
const char* lineSetKindNameIt(LineSetKind k); // "Contrappesi"
std::optional<LineSetKind> lineSetKindFromString(const std::string& s); // EN+IT

enum class FlyLoadKind { Empty, SoftGood, Scenery, Lighting, Speaker, Video };
const char* toString(FlyLoadKind k);
const char* flyLoadKindNameIt(FlyLoadKind k);
std::optional<FlyLoadKind> flyLoadKindFromString(const std::string& s); // EN+IT
// AI-hook suggest (data only): classify a load label by keyword, EN+IT
// ("LX bar" -> Lighting, "fondale" -> SoftGood, unknown -> Empty).
FlyLoadKind suggestFlyLoadKind(const std::string& label);

struct LineSet {
  std::uint64_t id = 0;
  std::string name;                    // "LX 1", "Border 2", "Cyc"
  int number = 0;                      // schedule number, 0 = unassigned
  LineSetKind kind = LineSetKind::Counterweight;
  FlyLoadKind loadKind = FlyLoadKind::Empty;
  std::string loadLabel;               // what hangs on it, free text
  double positionFromPlasterM = 1.0;   // upstage distance from z=0
  double battenLengthM = 12.0;
  double battenMassKg = 0;             // pipe/batten self mass (entered)
  double loadMassKg = 0;               // hung load mass (entered)
  double lowTrimM = 1.0;               // batten height above stage, flown in
  double highTrimM = 8.0;              // batten height above stage, flown out
  double currentTrimM = 1.0;           // authoring state for presets
  double capacityKg = 0;               // entered rating, 0 = unknown
  int liftLines = 0;                   // 0 = auto (see suggestedLiftLines)
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] double zM() const { return -positionFromPlasterM; }
  [[nodiscard]] double travelM() const;      // high - low, >= 0
  [[nodiscard]] double totalMassKg() const;  // batten + load
};

// Lift lines so spacing stays <= maxSpacingM (planning hint only):
// lines = ceil(length / maxSpacing) + 1, at least 2. Non-finite or
// non-positive input yields 0.
int suggestedLiftLines(double battenLengthM, double maxSpacingM = 3.0);
// Actual spacing for a chosen line count; 0 when it cannot be computed.
double liftLineSpacingM(double battenLengthM, int liftLines);
// Effective line count: the entered one, or the suggestion when 0.
int effectiveLiftLines(const LineSet& s, double maxSpacingM = 3.0);

// ------------------------------------------------------- arbor arithmetic
struct ArborPlan {
  bool valid = false;
  double totalKg = 0;        // batten + load to balance
  double brickMassKg = 0;    // entered counterweight brick mass
  int bricks = 0;            // whole bricks loaded on the arbor
  double arborLoadKg = 0;    // bricks * brickMassKg
  double imbalanceKg = 0;    // arbor - total, in [0, brick) when valid
  std::vector<std::string> warnings;
};
// Counterweight sets only. Bricks are rounded UP so the arbor is never
// lighter than the load in this model; the residual imbalance is
// reported, never hidden. Dead-hang/motorized/hemp sets are invalid
// here (no arbor to load), as is a non-positive brick mass.
ArborPlan planArbor(const LineSet& s, double brickMassKg = 12.5);

// ------------------------------------------------------------ utilization
enum class FlyStatus { Unknown, WithinEntered, NearEntered, OverEntered };
const char* toString(FlyStatus s);
// totalMass / capacity, nullopt when capacity is unknown (0) or the
// set is non-finite. Unknown is never silently treated as fine.
std::optional<double> flyUtilization(const LineSet& s);
// nearLimit01: utilization at/above which status becomes NearEntered.
FlyStatus flyStatus(const LineSet& s, double nearLimit01 = 0.85);
// AI-hook explain (data only): one-line human chain for the status.
std::string explainFlyStatus(const LineSet& s);

// -------------------------------------------------------------- validation
struct FlyHouse {
  double stageWidthM = 16.0;
  double stageDepthM = 10.0;     // plaster line to back wall
  double gridHeightM = 12.0;     // highest point a batten can reach
  double minBattenSpacingM = 0.20; // closest allowed neighbour distance
};
struct FlyDiagnostic {
  std::string code;      // stable machine code, e.g. "batten-too-close"
  std::string level;     // "error" | "warning" | "info"
  std::string lineSet;   // set name, "" for schedule-wide findings
  std::string message;
};
// Per-set checks: non-finite, trims inverted/negative/above grid,
// position outside the stage depth, batten wider than the stage,
// over/near/unknown entered capacity, load mass on an "Empty" set,
// lift-line spacing above the planning hint.
std::vector<FlyDiagnostic> validateLineSet(const LineSet& s,
                                           const FlyHouse& house);
// Whole schedule: per-set checks plus duplicate names/numbers (ci) and
// battens closer than house.minBattenSpacingM along z.
std::vector<FlyDiagnostic> validateFlySchedule(
    const std::vector<LineSet>& sets, const FlyHouse& house);

// ------------------------------------------------------- schedule ordering
// Copy sorted by position from the plaster line (downstage first),
// ties broken by number then name (ci).
std::vector<LineSet> sortedFlySchedule(std::vector<LineSet> sets);
// Assign numbers start, start+step, ... in position order. Returns how
// many sets were numbered. Non-positive step is rejected (returns 0).
int renumberByPosition(std::vector<LineSet>& sets, int start = 1,
                       int step = 1);

// ------------------------------------------------------------ trim presets
struct TrimPreset {
  std::string name;
  // (line-set name, trim height m) in capture order.
  std::vector<std::pair<std::string, double>> entries;
};
// Capture currentTrimM of every set (names must be unique to recall).
TrimPreset captureTrims(const std::vector<LineSet>& sets,
                        const std::string& name);
struct TrimRecallReport {
  int applied = 0, missing = 0, clamped = 0;
  std::vector<std::string> warnings;
};
// Recall onto sets by name (ci). Trims are clamped into [low, high];
// unknown names are reported, never created. Non-finite preset trims
// are skipped with a warning.
TrimRecallReport recallTrims(std::vector<LineSet>& sets,
                             const TrimPreset& preset);
// Largest absolute trim difference between two presets over shared
// names; nullopt when they share no name.
std::optional<double> maxTrimDiffM(const TrimPreset& a, const TrimPreset& b);

// --------------------------------------------------------------- fly cues
struct FlyMove {
  std::string lineSet;     // set name (label only; timing is arithmetic)
  double fromTrimM = 0, toTrimM = 0;
  double speedMps = 0.3;   // entered travel speed, must be > 0
};
struct FlyCuePlan {
  bool valid = false;
  bool parallel = true;
  double totalS = 0;               // max (parallel) or sum (sequential)
  std::string criticalLineSet;     // slowest move (first on ties)
  std::vector<double> moveDurationsS; // per move, input order
  std::vector<std::string> warnings;
};
// Timing estimate only: duration = |to-from| / speed per move.
FlyCuePlan planFlyCue(const std::vector<FlyMove>& moves, bool parallel = true);

// ------------------------------------------------------------------- book
class FlyBook {
 public:
  // Assigns id. Rejects empty/duplicate name (ci), duplicate positive
  // number, and non-finite sets.
  bool add(LineSet s);
  bool remove(const std::string& name);
  const LineSet* find(const std::string& name) const;      // ci
  const LineSet* findByNumber(int number) const;
  std::vector<const LineSet*> search(const std::string& text) const;
  std::vector<const LineSet*> byLoadKind(FlyLoadKind k) const;
  double totalLoadKg() const;   // sum of batten+load over all sets
  const std::vector<LineSet>& sets() const { return sets_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Schedule in position order; disclaimer is the first line.
  std::string scheduleCsv(const FlyHouse& house = {}) const;
  // Arbor loading sheet for counterweight sets; disclaimer first line.
  std::string arborCsv(double brickMassKg = 12.5) const;

 private:
  std::vector<LineSet> sets_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage7
