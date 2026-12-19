#pragma once
// LUMEN stage5 — focus sessions, presets & coverage (Stage Designer
// depth 5). Builds on stage4 focus points/assignments/solutions:
//  - focus presets (capture / recall / interpolate / diff pan+tilt poses)
//  - a focus-call session checklist (walk fixture by fixture, mark
//    done/skipped/needs-adjust, progress + notes)
//  - stage coverage grid (beam-cone sampling, dark cells, uniformity)
//  - moving-target tracking samples (pan/tilt rates along a path)
//  - illuminance balancing across focus points (dimmer scale paperwork)
// Demo/visualization only: poses describe the plot model, no output.
// Angles follow stage4: pan 0 = +Z (audience), tilt 0 = horizontal,
// negative = down; preset pan is relative to the fixture base yaw.
#include "lumen/modules/common.hpp"
#include "lumen/stage4/focus.hpp"
#include "lumen/stage4/placement.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage5 {
using modules::Vec3;

// ------------------------------------------------------------ focus presets
struct FocusPresetEntry {
  std::uint64_t fixtureId = 0, focusId = 0;
  std::string fixtureLabel, focusName; // paperwork snapshot
  double panDeg = 0;                   // relative to fixture base yaw
  double tiltDeg = 0;
  double throwM = 0, poolDiameterM = 0;
  bool reachable = false;
  std::string gelOrColor, notes;
};
struct FocusPreset {
  std::uint64_t id = 0;
  std::string name;                    // e.g. "Act 1 focus", "Ballad DSC"
  std::vector<FocusPresetEntry> entries;
  std::string notes;
  const FocusPresetEntry* entryFor(std::uint64_t fixtureId) const;
};
// Capture current stage4 solutions as a preset. Unreachable/invalid
// assignments are kept (flagged) unless includeUnreachable=false.
FocusPreset captureFocusPreset(const std::string& name,
                               const stage4::FocusBook& focus,
                               const stage4::PlacementBook& book,
                               bool includeUnreachable = true);

struct RecallReport {
  int applied = 0, skippedLocked = 0, missingFixture = 0, unreachable = 0;
  std::vector<std::uint64_t> appliedIds;
};
// Recall poses onto placed fixtures (visual pan/tilt). Locked fixtures
// are skipped unless includeLocked; unreachable entries still recall
// (they are the recorded pose) but are counted in the report.
RecallReport recallFocusPreset(const FocusPreset& preset,
                               stage4::PlacementBook& book,
                               bool includeLocked = false);
// Blend two presets by fixtureId (pan takes the shortest wrap path).
// Fixtures present in only one preset keep that pose at any t.
FocusPreset interpolateFocusPresets(const FocusPreset& a, const FocusPreset& b,
                                    double t01, const std::string& name = "");
struct PresetDiff {
  int common = 0, onlyA = 0, onlyB = 0, changed = 0; // changed: >0.5 deg
  double maxPanDeltaDeg = 0, maxTiltDeltaDeg = 0;
  std::vector<std::uint64_t> changedFixtureIds;
};
PresetDiff diffFocusPresets(const FocusPreset& a, const FocusPreset& b,
                            double thresholdDeg = 0.5);

class FocusPresetBook {
 public:
  bool addPreset(FocusPreset p);       // assigns id, rejects dup name
  bool removePreset(std::uint64_t id);
  bool renamePreset(std::uint64_t id, const std::string& name);
  std::optional<std::uint64_t> duplicatePreset(std::uint64_t id,
                                               const std::string& newName);
  const FocusPreset* preset(std::uint64_t id) const;
  const FocusPreset* presetByName(const std::string& name) const; // ci
  std::vector<const FocusPreset*> search(const std::string& text) const;
  const std::vector<FocusPreset>& presets() const { return presets_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string chartCsv(std::uint64_t presetId) const; // focus chart rows
 private:
  std::vector<FocusPreset> presets_;
  std::uint64_t nextId_ = 1;
};

// ------------------------------------------------------------- focus session
enum class FocusStepState { Pending, Done, Skipped, NeedsAdjust };
const char* toString(FocusStepState s);
std::optional<FocusStepState> focusStepStateFromString(const std::string& s); // EN+IT

struct FocusStep {
  std::uint64_t fixtureId = 0, focusId = 0;
  std::string fixtureLabel, focusName, hangName;
  double panDeg = 0, tiltDeg = 0, throwM = 0; // solved pose at build time
  bool reachable = false;
  FocusStepState state = FocusStepState::Pending;
  std::string note;                    // e.g. "shutter cut on proscenium"
};

// Ordered focus-call checklist. Order: hang position, then unit number,
// then label — the order a crew walks the rig.
class FocusSession {
 public:
  std::string name;
  static FocusSession build(const std::string& name,
                            const stage4::FocusBook& focus,
                            const stage4::PlacementBook& book);
  const std::vector<FocusStep>& steps() const { return steps_; }
  std::vector<FocusStep>& steps() { return steps_; }
  int mark(std::size_t index, FocusStepState state,
           const std::string& note = ""); // 1 ok, 0 bad index
  bool markFixture(std::uint64_t fixtureId, FocusStepState state,
                   const std::string& note = "");
  std::optional<std::size_t> nextPending() const;
  int count(FocusStepState s) const;
  double progress01() const;           // done+skipped / total (0 if empty)
  bool complete() const;               // no Pending/NeedsAdjust left
  void reset();
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string checklistCsv() const;
 private:
  std::vector<FocusStep> steps_;
};

// ------------------------------------------------------------ coverage grid
struct CoverageGrid {
  double x0 = 0, z0 = 0, dxM = 0, dzM = 0; // cell centres: x0+col*dx...
  int cols = 0, rows = 0;
  std::vector<double> values;          // row-major, relative illuminance
  double minValue = 0, maxValue = 0, meanValue = 0;
  double uniformity01 = 0;             // min/mean over lit cells (0..1)
  double litFraction01 = 0;            // cells >= threshold
  double threshold = 0;
  std::vector<Vec3> darkCells;         // centres below threshold (capped)
  double valueAt(int col, int row) const; // 0 outside
};
// Sample a stage rectangle: a cell is lit by an assigned fixture when it
// lies inside the beam cone aimed at its focus point; contribution is
// 100/d^2 (stage4 relative illuminance) with a cosine falloff to the
// cone edge. Grid is capped at 200x200 cells (spacing grows to fit).
CoverageGrid coverageGrid(const stage4::FocusBook& focus,
                          const stage4::PlacementBook& book,
                          double xMin, double xMax, double zMin, double zMax,
                          double spacingM = 0.5, double threshold = 0.25,
                          double floorYM = 0.0);

// ------------------------------------------------------- tracking & balance
struct TrackSample {
  double timeS = 0;
  Vec3 target;
  double panDeg = 0, tiltDeg = 0;      // absolute pan, stage4 convention
  double panRateDegS = 0, tiltRateDegS = 0;
};
struct TrackReport {
  std::vector<TrackSample> samples;
  double durationS = 0, pathLengthM = 0;
  double maxPanRateDegS = 0, maxTiltRateDegS = 0;
  bool exceedsHeadSpeed = false;
  std::vector<std::string> warnings;
};
// Follow a target along a polyline at constant speed; sample pan/tilt
// for one fixture lens position and flag rates above headSpeedDegS.
TrackReport trackTarget(Vec3 lens, const std::vector<Vec3>& path,
                        double speedMps, double sampleHz = 10,
                        double headSpeedDegS = 180);

// Beam angle (full, deg) needed to cover `radiusM` at `throwM`, and
// whether a zoom range [zoomMin,zoomMax] can do it.
double requiredBeamAngleDeg(double throwM, double radiusM);
bool zoomCanCover(double throwM, double radiusM, double zoomMinDeg,
                  double zoomMaxDeg);

struct BalanceRow {
  std::uint64_t focusId = 0;
  std::string focusName;
  double totalRelativeIlluminance = 0;
  double suggestedScale01 = 1;         // dimmer scale to match the dimmest
  int reachableFixtures = 0;
};
// Balance focus points against each other (paperwork suggestion only).
std::vector<BalanceRow> balanceFocusPoints(const stage4::FocusBook& focus,
                                           const stage4::PlacementBook& book);

} // namespace lumen::stage5
