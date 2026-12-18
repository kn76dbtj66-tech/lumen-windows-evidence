#pragma once
// LUMEN stage8 — cable runs, looms & pull sheet (Stage Designer depth 8).
// Point-to-point cable planning over entered 3D waypoints: route length,
// slack and service loops, smallest-fitting stock length selection
// (never silently undersized), loom grouping by shared endpoints,
// nominal mass totals and a power voltage-drop planning hint.
// *** PLANNING MODEL ONLY: lengths derive from entered waypoints;
// voltage-drop and mass figures use entered/nominal values and are NOT
// an electrical installation design or compliance check. ***
// Demo/visualization only; no physical output of any kind.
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

inline constexpr const char* kCableDisclaimer =
    "PLANNING ONLY - cable lengths/masses/voltage-drop derive from "
    "entered waypoints and figures, not electrical compliance";

// -------------------------------------------------------------------- kinds
enum class CableKind { Power, Dmx, Ethernet, Audio, Speaker, Video, Fiber };
const char* toString(CableKind k);        // "Power"
const char* cableKindNameIt(CableKind k); // "Alimentazione"
std::optional<CableKind> cableKindFromString(const std::string& s); // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("DMX to LX1" -> Dmx, "alimentazione dimmer" -> Power, unknown ->
// nullopt, never guessed).
std::optional<CableKind> suggestCableKind(const std::string& label);
// Nominal planning mass per metre per kind (kg/m). Entered values on a
// run override this; these are authoring hints, not a datasheet.
double nominalMassKgPerM(CableKind k);

// --------------------------------------------------------------------- runs
struct CableRun {
  std::uint64_t id = 0;
  std::string name;                 // "PWR-01", "DMX LX1"
  CableKind kind = CableKind::Power;
  std::string fromLabel;            // "Dimmer rack", "FOH"
  std::string toLabel;              // "LX1 bar", "Stage box SL"
  std::vector<Vec3> waypoints;      // route polyline, endpoints included
  double slackPct = 10.0;           // extra length, percent of route
  double serviceLoopPerEndM = 1.0;  // spare coil left at each end
  double massKgPerM = 0;            // entered; 0 = nominal for the kind
  double currentA = 0;              // power runs: entered load current
  double conductorMm2 = 0;          // power runs: entered conductor size
  double supplyV = 230.0;           // power runs: entered supply voltage
  std::string notes;
  [[nodiscard]] bool finite() const;
  // Polyline length over the waypoints; 0 with fewer than 2 points.
  [[nodiscard]] double routeLengthM() const;
  // route * (1 + slack/100) + 2 * serviceLoopPerEnd. Negative slack or
  // loops are treated as 0 here and flagged by validation.
  [[nodiscard]] double requiredLengthM() const;
  [[nodiscard]] double effectiveMassKgPerM() const;
  // Nominal mass of the required length (stock waste excluded).
  [[nodiscard]] double massKg() const;
};

// Smallest stock length that covers `requiredM`; nullopt when no stock
// is long enough (the run must be joined/re-routed — never undersize).
std::optional<double> chooseStockLength(
    double requiredM, const std::vector<double>& stockLengthsM);
// Common metric stock lengths for a kind, ascending (planning defaults).
std::vector<double> builtinStockLengths(CableKind k);

struct StockChoice {
  std::string run;
  double requiredM = 0;
  std::optional<double> stockM;   // nullopt = nothing long enough
  double wasteM = 0;              // stock - required, 0 when no stock
};
// Choose stock for every run against one list (or per-kind builtins
// when the list is empty).
std::vector<StockChoice> planStock(const std::vector<CableRun>& runs,
                                   const std::vector<double>& stockLengthsM = {});
// Counts by (kind, stock length) in first-use order; runs with no
// fitting stock are counted under stock 0 so they stay visible.
std::vector<std::pair<std::string, int>> stockCounts(
    const std::vector<CableRun>& runs,
    const std::vector<double>& stockLengthsM = {});

// -------------------------------------------------------------------- looms
struct Loom {
  std::string fromLabel, toLabel;   // shared endpoints (first-seen case)
  std::vector<std::string> runs;    // run names, input order
  double longestRequiredM = 0;      // loom is cut to its longest member
  double totalMassKg = 0;
};
// Group runs sharing both endpoint labels (ci) into looms. Singletons
// are looms of one — grouping is total, nothing is dropped.
std::vector<Loom> groupLooms(const std::vector<CableRun>& runs);

// ------------------------------------------------------------ voltage drop
struct VoltageDrop {
  bool valid = false;
  double dropV = 0;        // round-trip drop over the required length
  double dropPct = 0;      // of the entered supply voltage
  bool overHint = false;   // dropPct above the entered hint threshold
};
// drop = 2 * L * I * rho / A with rho = 0.0175 ohm*mm2/m (copper,
// nominal). Planning hint only. Invalid without entered current,
// conductor size and a positive supply voltage.
VoltageDrop voltageDrop(const CableRun& r, double hintPct = 3.0);

// --------------------------------------------------------------- validation
struct CableDiagnostic {
  std::string code;    // stable machine code, e.g. "no-stock-fits"
  std::string level;   // "error" | "warning" | "info"
  std::string run;     // run name, "" for book-wide findings
  std::string message;
};
// Per-run checks: non-finite, fewer than 2 waypoints, zero route,
// missing endpoint labels, negative/over-50% slack, no fitting stock,
// power run missing current/conductor, voltage drop over the hint.
// Plus duplicate names (ci) book-wide.
std::vector<CableDiagnostic> validateCables(
    const std::vector<CableRun>& runs,
    const std::vector<double>& stockLengthsM = {});
// AI-hook explain (data only): one-line summary of a run.
std::string explainCableRun(const CableRun& r);

// ------------------------------------------------------------------- book
class CableBook {
 public:
  // Assigns id. Rejects empty/duplicate name (ci) and non-finite runs.
  // A run with <2 waypoints is accepted (draft) and flagged by
  // validation, so paperwork can be started before routing.
  bool add(CableRun r);
  bool remove(const std::string& name);
  const CableRun* find(const std::string& name) const;  // ci
  std::vector<const CableRun*> search(const std::string& text) const;
  std::vector<const CableRun*> byKind(CableKind k) const;
  double totalRequiredM() const;
  double totalMassKg() const;
  const std::vector<CableRun>& runs() const { return runs_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Pull sheet sorted by kind then name, with chosen stock (builtin
  // per-kind lengths); disclaimer is the first line.
  std::string pullSheetCsv() const;

 private:
  std::vector<CableRun> runs_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage8
