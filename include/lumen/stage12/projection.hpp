#pragma once
// LUMEN stage12 — cyclorama & projection surfaces (Stage Designer depth 12).
// Cyc, front/rear projection screens and scrims, flat or curved (circular
// arc): arc/chord/sagitta geometry, image fit, throw-ratio/lens-range status,
// entered-lumens illuminance/luminance/contrast estimates and fabric orders.
// *** PLANNING MODEL ONLY: figures from entered dimensions/figures. It is NOT
// a photometric measurement, lens specification or eye-safety assessment;
// luminance/contrast are first-order estimates (lumens over image area,
// gain/pi) that ignore lens losses, uniformity, surface ageing and ambient
// distribution. Unknown entered figures stay unknown (nullopt). ***
// Demo/visualization only; no projector is driven, no physical output.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// z=0, stage-left = +X. yawDeg rotates the surface about Y like stage11
// flats (0 = face toward audience). widthM is the CHORD for curved surfaces.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage12 {

inline constexpr const char* kProjectionDisclaimer =
    "PLANNING ONLY - projection figures are estimates from entered data, "
    "not a photometric measurement or lens specification";

enum class SurfaceKind { Cyclorama, FrontScreen, RearScreen, Scrim, CurvedScreen };
const char* toString(SurfaceKind k);          // "Cyclorama"
const char* surfaceKindNameIt(SurfaceKind k);  // "Ciclorama"
std::optional<SurfaceKind> surfaceKindFromString(const std::string& s);  // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("ciclorama fondo" -> Cyclorama, "retroproiezione" -> RearScreen).
std::optional<SurfaceKind> suggestSurfaceKind(const std::string& label);
// True when the projector belongs on the audience side of the surface
// (front screen, cyc, scrim, curved screen); false for rear projection.
bool projectorOnAudienceSide(SurfaceKind k);

struct ProjectionSurface {
  std::uint64_t id = 0;
  std::string name;  // "Cyc fondo", "Schermo retro"
  SurfaceKind kind = SurfaceKind::Cyclorama;
  double centerXM = 0, centerZM = -10;
  double yawDeg = 0;
  double widthM = 12;        // chord width
  double heightM = 6;
  double bottomHeightM = 0;  // bottom edge height above stage floor
  bool curved = true;        // circular-arc surface
  double radiusM = 0;        // entered arc radius; 0 = not entered
  // Projector planning figures (entered; 0 = unset, never defaulted).
  double throwDistanceM = 0;       // lens to surface centre
  double projectorOffsetXM = 0;    // lateral offset from surface centre axis
  double projectorHeightM = 0;     // lens height; 0 = not entered
  int projectorSide = 0;           // +1 audience side, -1 upstage, 0 unentered
  double aspectW = 16, aspectH = 9;
  double lensRatioMin = 0, lensRatioMax = 0;  // entered lens throw-ratio range
  double lumens = 0;               // entered projector output
  double screenGain = 0;           // entered surface gain
  double ambientLux = 0;           // entered ambient illuminance on surface
  // Fabric / mass figures (entered; 0 = unknown).
  double fabricRollWidthM = 0;
  double wastePercent = 5;         // entered cutting waste, >= 0
  double massKgPerM2 = 0;
  int quantity = 1;
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] double topHeightM() const { return bottomHeightM + heightM; }
  [[nodiscard]] double chordAreaM2() const;  // width * height (flat bbox)
};

// ---------------------------------------------------------------- arc shape
// Arc half-angle asin(chord/(2R)); full subtended angle is twice this.
// nullopt when flat, radius unentered, or radius < chord/2 (impossible arc).
std::optional<double> arcAngleDeg(const ProjectionSurface& s);
std::optional<double> arcLengthM(const ProjectionSurface& s);  // flat: width
// Sagitta: how far the arc bulges from its chord. Flat surfaces: 0.
std::optional<double> sagittaM(const ProjectionSurface& s);
// True surface area (arc length * height). nullopt when the arc is unknown.
std::optional<double> surfaceAreaM2(const ProjectionSurface& s);

// -------------------------------------------------------------------- image
// Largest aspect-correct image fitting the chord x height box.
std::optional<double> imageWidthM(const ProjectionSurface& s);
std::optional<double> imageHeightM(const ProjectionSurface& s);
std::optional<double> imageDiagonalM(const ProjectionSurface& s);
std::optional<double> imageAreaM2(const ProjectionSurface& s);
// Fraction of the chord box the image does not use (letter/pillar-box), %.
std::optional<double> unusedSurfacePercent(const ProjectionSurface& s);
// Throw ratio the entered throw needs: throw / image width.
std::optional<double> requiredThrowRatio(const ProjectionSurface& s);
// Throw distance a given ratio would need for this image width.
std::optional<double> throwForRatioM(const ProjectionSurface& s, double ratio);
enum class LensStatus { Unknown, WithinEnteredRange, OutsideEnteredRange };
const char* toString(LensStatus s);
// Unknown when throw or either lens-range end is unentered — never within
// range by default.
LensStatus lensStatus(const ProjectionSurface& s);
// Off-axis angles of the entered projector position (keystone planning aid).
std::optional<double> projectorLateralAngleDeg(const ProjectionSurface& s);
std::optional<double> projectorVerticalAngleDeg(const ProjectionSurface& s);
// Horizontal viewing angle subtended by the chord at an entered seat
// distance from the surface centre. nullopt when distance <= 0.
std::optional<double> viewingAngleDeg(const ProjectionSurface& s,
                                       double seatDistanceM);

// --------------------------------------------------------------- photometry
// First-order estimates from entered figures only (see header disclaimer).
std::optional<double> illuminanceLux(const ProjectionSurface& s);   // lm / m2
std::optional<double> luminanceNits(const ProjectionSurface& s);    // lux*gain/pi
// (white + ambient) / ambient. nullopt when ambient or white is unknown.
std::optional<double> contrastRatio(const ProjectionSurface& s);

// ------------------------------------------------------------------- fabric
// Fabric to order incl. entered waste (surface area based).
std::optional<double> fabricAreaM2(const ProjectionSurface& s);
// Linear metres off an entered roll: vertical strips along the arc length,
// each one surface-height long, waste included. nullopt unentered/unknown arc.
std::optional<double> fabricLinearM(const ProjectionSurface& s);
std::optional<double> surfaceMassKg(const ProjectionSurface& s);
// AI-hook explain (data only): one-line summary incl. disclaimer tag.
std::string explainSurface(const ProjectionSurface& s);

// -------------------------------------------------------------- validation
struct SurfaceDiagnostic {
  std::string code;   // "radius-too-small", "lens-outside-range", ...
  std::string level;  // "error" | "warning" | "info"
  std::string surface;
  std::string message;
};
// Per-surface checks (non-finite, non-positive size/quantity, curved with
// radius unentered or below half the chord, flat with a radius entered,
// aspect invalid, lens range inverted / required ratio outside it, throw /
// lumens / gain unentered, projector on the wrong side for the kind,
// bottom edge below floor, waste out of range, plaster-line crossing) plus
// duplicate names (ci).
std::vector<SurfaceDiagnostic> validateSurfaces(
    const std::vector<ProjectionSurface>& surfaces);

// --------------------------------------------------------------------- book
class SurfaceBook {
 public:
  bool add(ProjectionSurface s);  // assigns id; rejects empty/dup name, bad size
  bool remove(const std::string& name);
  const ProjectionSurface* find(const std::string& name) const;  // ci
  std::vector<const ProjectionSurface*> search(const std::string& text) const;
  std::vector<const ProjectionSurface*> byKind(SurfaceKind k) const;
  int totalQuantity() const;
  // Sums of known figures; unknown counts say how many entries contributed
  // nothing, so a total is never read as complete. Quantity-weighted.
  double knownSurfaceAreaM2() const;
  int unknownAreaCount() const;
  double knownMassKg() const;
  int unknownMassCount() const;
  const std::vector<ProjectionSurface>& surfaces() const { return surfaces_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Schedule in name order; disclaimer first line; unknowns print "unknown".
  std::string scheduleCsv() const;

 private:
  std::vector<ProjectionSurface> surfaces_;
  std::uint64_t nextId_ = 1;
};

}  // namespace lumen::stage12
