#pragma once
// LUMEN stage9 — acoustic shell / reflector planning (Stage Designer depth 9).
// Orchestra-shell towers, ceiling/canopy reflectors, side/rear walls and
// diffusers as oriented rectangles: panel normals, specular reflection
// geometry (source -> panel centre -> listener), path-delay planning
// figures, aim solving, listener coverage sampling, storage stacking and
// paperwork.
// *** PLANNING MODEL ONLY: specular point geometry over entered panel
// positions/angles. It is NOT acoustic simulation, absorption/diffusion
// modelling, structural/rigging certification or a hearing-safety check.
// Unknown entered masses report Unknown, never Ok. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// z=0, stage extends to negative z, stage-left = +X. A panel with
// yaw=tilt=0 faces the audience (normal +Z). Positive yaw turns the
// normal toward stage-left (+X); positive tilt aims the normal downward
// (ceiling reflector angled toward the seats).
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::stage9 {
using modules::Vec3;

inline constexpr const char* kShellDisclaimer =
    "PLANNING ONLY - shell/reflector geometry is not acoustic simulation "
    "or rigging certification";
inline constexpr double kDefaultSpeedOfSoundMps = 343.0;  // ~20 C, entered figure wins

// ------------------------------------------------------------------- panels
enum class PanelKind { Tower, Ceiling, SideWall, RearWall, Canopy, Diffuser };
const char* toString(PanelKind k);        // "Ceiling"
const char* panelKindNameIt(PanelKind k); // "Riflettore soffitto"
std::optional<PanelKind> panelKindFromString(const std::string& s); // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("torre SL" -> Tower, "riflettore soffitto 2" -> Ceiling,
// unknown -> nullopt, never guessed).
std::optional<PanelKind> suggestPanelKind(const std::string& label);
// Planning hint only: typical tilt band (deg) per kind; ceiling/canopy
// reflectors are normally tilted down, towers/walls near vertical.
std::pair<double, double> typicalTiltBandDeg(PanelKind k);

struct Panel {
  std::uint64_t id = 0;
  std::string name;                 // "Tower SL 1", "Ceiling 2"
  PanelKind kind = PanelKind::Tower;
  Vec3 center{0, 3, -6};
  double widthM = 2.0, heightM = 4.0;
  double yawDeg = 0;                // normal toward +X when positive
  double tiltDeg = 0;               // normal downward when positive
  double thicknessM = 0.08;         // for storage stacking
  double massKg = 0;                // entered; 0 = unknown, never assumed
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] double areaM2() const;
  // Unit normal per the convention in the file header.
  [[nodiscard]] Vec3 normal() const;
  // Axis-aligned bounds of the rotated corners incl. thickness (exact,
  // yaw about Y then tilt about the yawed X axis — see normal()).
  [[nodiscard]] modules::Aabb bounds() const;
  // kg/m2; nullopt when mass was not entered.
  [[nodiscard]] std::optional<double> massPerAreaKgM2() const;
};

// ------------------------------------------------------------- reflection
// Specular reflection of the ray source -> panel centre. nullopt when
// the source is behind the panel face (or coincident with the centre):
// a reflector cannot help a source it does not face.
std::optional<Vec3> reflectedDirection(const Panel& p, Vec3 source);
// Angle (deg) between the reflected ray and panel-centre -> listener.
// 0 = listener exactly on the specular ray. nullopt as above, or when
// the listener sits at the panel centre.
std::optional<double> reflectionMissDeg(const Panel& p, Vec3 source,
                                        Vec3 listener);
// Broken path source -> panel centre -> listener, metres.
double reflectionPathM(const Panel& p, Vec3 source, Vec3 listener);
// Delay of the reflected path relative to the direct path, ms, at the
// entered speed of sound (<=0 or non-finite speed -> 0, never invented).
// Negative means the "reflection" geometry is degenerate (panel between
// source and listener on the direct line); reported as-is.
double reflectionDelayMs(const Panel& p, Vec3 source, Vec3 listener,
                         double speedOfSoundMps = kDefaultSpeedOfSoundMps);
// Planning classification of a delay against an entered early/late
// threshold (default 80 ms): "early" / "late" / "invalid" (negative or
// non-finite). A label for authoring, not a psychoacoustic verdict.
const char* delayClass(double delayMs, double earlyThresholdMs = 80.0);

struct AimSolution {
  double yawDeg = 0, tiltDeg = 0;
};
// Yaw/tilt that aims the specular reflection of `source` off the panel
// centre exactly at `listener`. nullopt when source/listener coincide
// with the centre or are mirror-degenerate (required normal ~zero).
std::optional<AimSolution> aimPanelAt(const Panel& p, Vec3 source,
                                      Vec3 listener);
// Fraction of sampled listeners reached by at least one panel: a
// listener counts when some panel faces the source and its reflected
// ray misses the listener by at most toleranceDeg. 0 for no listeners.
double listenerCoverage(const std::vector<Panel>& panels, Vec3 source,
                        const std::vector<Vec3>& listeners,
                        double toleranceDeg = 5.0);
// Best (smallest miss) panel for one listener; nullptr when no panel
// faces the source. Ties keep the earliest panel in the list.
const Panel* bestPanelFor(const std::vector<Panel>& panels, Vec3 source,
                          Vec3 listener);
// AI-hook explain (data only): one-line summary incl. disclaimer tag.
std::string explainPanel(const Panel& p);

// ----------------------------------------------------------------- storage
struct StoragePlan {
  int panelCount = 0;
  double footprintM2 = 0;   // largest panel face (stacked flat)
  double stackHeightM = 0;  // sum thickness + entered gap between panels
  double volumeM3 = 0;      // footprint * stack height
};
// Panels stacked flat face-to-face with an entered gap (padding).
StoragePlan storagePlan(const std::vector<Panel>& panels, double gapM = 0.02);

// -------------------------------------------------------------- validation
struct ShellDiagnostic {
  std::string code;   // stable machine code, e.g. "tilt-outside-band"
  std::string level;  // "error" | "warning" | "info"
  std::string panel;  // panel name, "" for book-wide findings
  std::string message;
};
enum class LoadStatus { Ok, Over, Unknown };
// Utilization of entered total mass vs entered capacity; Unknown when
// either figure is missing (never Ok on absent data).
LoadStatus shellLoadStatus(double totalMassKg, double capacityKg,
                           double* utilization = nullptr);
// Per-panel checks (non-finite, non-positive face, tilt outside the
// kind's typical band, ceiling/canopy at floor level, tower floating
// with its base above the floor, unknown mass, centre downstage of the
// plaster line z>0) plus duplicate names (ci) and AABB overlaps.
std::vector<ShellDiagnostic> validateShell(const std::vector<Panel>& panels);

// ------------------------------------------------------------------- book
class ShellBook {
 public:
  // Assigns id. Rejects empty/duplicate name (ci), non-finite or
  // non-positive face.
  bool add(Panel p);
  bool remove(const std::string& name);
  const Panel* find(const std::string& name) const;  // ci
  std::vector<const Panel*> search(const std::string& text) const;
  std::vector<const Panel*> byKind(PanelKind k) const;
  double totalAreaM2() const;
  // Sum of entered masses only; unknownMassCount() says how many panels
  // contributed nothing, so the total is never read as complete.
  double knownMassKg() const;
  int unknownMassCount() const;
  const std::vector<Panel>& panels() const { return panels_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Panel schedule in name order; disclaimer is the first line.
  std::string scheduleCsv() const;

 private:
  std::vector<Panel> panels_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage9
