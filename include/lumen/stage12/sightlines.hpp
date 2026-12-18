#pragma once
// LUMEN stage12 — audience sightlines (Stage Designer depth 12).
// Viewpoints (stalls, balcony, box, accessible, standing, control booth)
// checked against a rectangular proscenium/masking aperture and a stage
// rectangle: point visibility, sampled visible fraction, visible width at a
// depth, off-axis angles and over-the-head clearance (C-value style).
// *** PLANNING MODEL ONLY: straight-ray geometry through one rectangular
// aperture. It ignores heads/bodies except the one entered row in front,
// balcony fronts, masking legs beyond the aperture, reflections and comfort;
// it is NOT an egress, accessibility or venue-compliance assessment.
// Unknown entered figures stay unknown (nullopt / Unknown), never assumed. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// z=0, stage extends to negative z, stage-left = +X, audience at z>0.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::stage12 {
using modules::Vec3;

inline constexpr const char* kSightlineDisclaimer =
    "PLANNING ONLY - sightline figures are straight-ray geometry through "
    "one aperture, not an egress or accessibility assessment";

enum class ViewpointKind { Stalls, Balcony, Box, Accessible, Standing, ControlBooth };
const char* toString(ViewpointKind k);          // "Balcony"
const char* viewpointKindNameIt(ViewpointKind k);  // "Balconata"
std::optional<ViewpointKind> viewpointKindFromString(const std::string& s);  // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("posto disabili" -> Accessible, "palco SL" -> Box, "regia" -> ControlBooth).
std::optional<ViewpointKind> suggestViewpointKind(const std::string& label);

struct Viewpoint {
  std::uint64_t id = 0;
  std::string name;  // "Balcony L seat 12", "Palco SL"
  ViewpointKind kind = ViewpointKind::Stalls;
  Vec3 eye{0, 1.2, 12};  // eye position
  // Stage rectangle being looked at (z from 0 downstage to -stageDepthM).
  double stageWidthM = 12, stageDepthM = 10;
  double targetHeightM = 1.7;  // height of the sampled target points
  // Aperture (proscenium / masking opening) the rays must pass through.
  double apertureZM = 0;
  double apertureHalfWidthM = 5;   // opening x in [-half, +half]
  double apertureBottomM = 0;      // opening bottom edge height
  double apertureTopM = 7;         // opening top edge height
  int sampleCols = 25, sampleRows = 21;  // visible-fraction sampling grid
  // Entered planning limits (0 = unset -> status Unknown, never "fine").
  double minVisiblePercent = 0;
  double maxOffAxisDeg = 0;
  // Row in front (entered; headTopM <= 0 = not entered -> clearance Unknown).
  double frontRowZM = 0;      // z of the head in front
  double frontHeadTopM = 0;   // top-of-head height of the row in front
  double minClearanceM = 0;   // entered planning minimum clearance
  int quantity = 1;           // seats this viewpoint represents
  std::string notes;
  [[nodiscard]] bool finite() const;
};

// ------------------------------------------------------------------ angles
// Distance eye -> stage centre at target height.
double distanceToCentreM(const Viewpoint& v);
// Signed horizontal angle to stage centre: 0 straight upstage, + toward
// stage-left. Vertical angle: + looking up, - looking down.
double horizontalAngleDeg(const Viewpoint& v);
double verticalAngleDeg(const Viewpoint& v);
// Absolute horizontal off-axis angle to the centre line.
double offAxisDeg(const Viewpoint& v);
enum class OffAxisStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(OffAxisStatus s);
OffAxisStatus offAxisStatus(const Viewpoint& v);

// --------------------------------------------------------------- visibility
// True when the straight ray eye->target passes through the aperture
// rectangle. Eye and target on the same side of the aperture plane count as
// visible (no aperture between them); a target exactly on the plane must lie
// inside the rectangle. Non-finite input -> false.
bool pointVisible(const Viewpoint& v, Vec3 target);
// Sampled fraction (0..1) of the stage rectangle at target height visible
// through the aperture, on the entered sample grid (cell centres).
// nullopt when the grid/stage/aperture figures are invalid.
std::optional<double> visibleFraction(const Viewpoint& v);
std::optional<double> visiblePercent(const Viewpoint& v);
enum class VisibilityStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(VisibilityStatus s);
// Unknown when no minimum is entered or the fraction cannot be computed.
VisibilityStatus visibilityStatus(const Viewpoint& v);
// Visible x-interval of the stage at depth z (z <= aperture z), from
// projecting the aperture side edges past the eye, clipped to the stage
// width. nullopt when the eye is not on the audience side of the aperture
// or the interval is empty at that depth.
std::optional<std::pair<double, double>> visibleIntervalAtDepth(
    const Viewpoint& v, double z);
std::optional<double> visibleWidthAtDepthM(const Viewpoint& v, double z);
// Deepest centre-line point (most negative z, clipped to the stage) still
// visible at target height. nullopt when even the downstage centre is not.
std::optional<double> deepestVisibleCentreZM(const Viewpoint& v);

// ------------------------------------------------------------ head clearance
// Clearance of the sightline to the downstage stage edge (0, targetHeight, 0)
// over the entered head in front: ray height at frontRowZ minus head top.
// Negative = head blocks that target. nullopt when the row in front is not
// entered or is not between eye and stage.
std::optional<double> headClearanceM(const Viewpoint& v);
enum class ClearanceStatus { Unknown, Clear, Tight, Blocked };
const char* toString(ClearanceStatus s);
// Blocked: clearance < 0. Tight: >= 0 but below the entered minimum
// (only judged when a minimum is entered). Clear: otherwise known-good.
// Unknown: clearance itself unknown.
ClearanceStatus clearanceStatus(const Viewpoint& v);
// AI-hook explain (data only): one-line summary incl. disclaimer tag.
std::string explainViewpoint(const Viewpoint& v);

// -------------------------------------------------------------- validation
struct SightlineDiagnostic {
  std::string code;   // "visible-below-minimum", "head-blocked", ...
  std::string level;  // "error" | "warning" | "info"
  std::string viewpoint;
  std::string message;
};
// Per-viewpoint checks (non-finite, eye on the stage side of the aperture,
// aperture/stage/sample-grid invalid, visible fraction below the entered
// minimum / minimum unentered, off-axis over entered max, head clearance
// blocked/tight/unknown, eye below stage floor) plus duplicate names (ci).
std::vector<SightlineDiagnostic> validateViewpoints(
    const std::vector<Viewpoint>& viewpoints);

// --------------------------------------------------------------------- book
class ViewpointBook {
 public:
  bool add(Viewpoint v);  // assigns id; rejects empty/dup name, bad figures
  bool remove(const std::string& name);
  const Viewpoint* find(const std::string& name) const;  // ci
  std::vector<const Viewpoint*> search(const std::string& text) const;
  std::vector<const Viewpoint*> byKind(ViewpointKind k) const;
  int totalQuantity() const;  // seats represented
  // Seat-weighted mean visible percent over viewpoints whose fraction is
  // computable; unknown count says how many entries contributed nothing.
  std::optional<double> weightedVisiblePercent() const;
  int unknownVisibleCount() const;
  // Name of the computable viewpoint with the lowest visible percent.
  std::optional<std::string> worstViewpointName() const;
  int belowMinimumCount() const;  // vs each viewpoint's entered minimum
  const std::vector<Viewpoint>& viewpoints() const { return viewpoints_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Schedule in name order; disclaimer first line; unknowns print "unknown".
  std::string scheduleCsv() const;

 private:
  std::vector<Viewpoint> viewpoints_;
  std::uint64_t nextId_ = 1;
};

}  // namespace lumen::stage12
