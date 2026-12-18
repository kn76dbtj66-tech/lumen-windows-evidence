#pragma once
// LUMEN fixture depth-14: prism / frost effect planning (lumen::fix14).
//
// Declared geometry only, from caller-entered facet count, deviation
// angle, throw, rotation speed and beam/diffusion angles: image count
// (including two stacked prisms), image offset from the beam axis at a
// throw, image positions on their orbit circle, adjacent-image chord
// separation, rotation period and tangential image speed, and frost
// beam widening with its area / illuminance consequence under a
// declared flux-conserved model. No real prism's facet layout, coating
// or overlap behaviour is invented; stacked-prism multiplication is
// the declared independent-facet model and real images may overlap.
//
// Demo mode only: angles, positions and times are data; nothing inserts
// or rotates a prism, emits DMX or enables physical output. Unknown
// facet count / throw / deviation stays unknown, never a ready plan.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix14 {

struct PrismIssue {
    std::string code;   // stable machine code
    std::string detail; // human-readable, names the offending value/id
};

// ------------------------------------------------------------ image count
// Images from one prism: one per facet. Facets must be >= 2 (a single
// facet does not split the beam and is not a prism in this model).
[[nodiscard]] std::optional<int> prismImageCount(int facets);
// Images from two stacked prisms under the declared independent-facet
// model: facetsA * facetsB. Nullopt invalid or on overflow.
[[nodiscard]] std::optional<long long> stackedPrismImageCount(int facetsA, int facetsB);

// ------------------------------------------------------------ geometry
// Offset of each image centre from the beam axis at a throw:
// throw * tan(deviation). Throw >= 0, deviation in [0,90).
[[nodiscard]] std::optional<double> prismImageOffsetM(double throwM, double deviationDeg);
// Inverse: deviation that puts images `offsetM` off axis at `throwM`.
// Throw must be > 0; offset 0 is a real 0 degrees.
[[nodiscard]] std::optional<double> prismDeviationDeg(double offsetM, double throwM);

struct PrismImagePos {
    double xM = 0.0; // relative to beam axis, caller-declared axes
    double yM = 0.0;
    double angleDeg = 0.0; // [0,360)
};
// Image centres on the orbit circle of `radiusM` (the offset above),
// first image at `rotationDeg`, then evenly spaced. Radius >= 0.
// Empty vector on invalid input (facets < 2, negative/non-finite
// radius or rotation): no positions are invented.
[[nodiscard]] std::vector<PrismImagePos> prismImagePositions(int facets, double radiusM,
                                                             double rotationDeg);
// Chord between adjacent image centres: 2*r*sin(pi/facets).
// For 2 facets this is the full diameter 2r.
[[nodiscard]] std::optional<double> prismAdjacentSeparationM(int facets, double radiusM);
// Do adjacent images overlap, given an entered image diameter?
// True when separation < diameter (touching exactly is not overlap).
// Nullopt when any input is invalid/unknown-shaped.
[[nodiscard]] std::optional<bool> prismImagesOverlap(int facets, double radiusM,
                                                     double imageDiameterM);

// ------------------------------------------------------------ rotation
// Seconds per full prism revolution at |rpm|; stopped (0) is nullopt
// (period unbounded, reported unknown rather than infinity).
[[nodiscard]] std::optional<double> prismOrbitPeriodSeconds(double rpm);
// Tangential speed of an image centre on its orbit: 2*pi*r*|rpm|/60.
[[nodiscard]] std::optional<double> prismImageSpeedMps(double radiusM, double rpm);
// Rotation speed (magnitude, rpm) for a target tangential image speed.
// Radius must be > 0 (on-axis images do not move tangentially).
[[nodiscard]] std::optional<double> prismRpmForImageSpeed(double radiusM, double speedMps);

// ------------------------------------------------------------ frost
// Widened full beam angle under the declared additive model:
// beam + 2*diffusionHalfAngle. Beam in (0,180), diffusion >= 0, and
// the result must stay < 180 or it is nullopt, not clamped.
[[nodiscard]] std::optional<double> frostWidenedBeamDeg(double beamDeg,
                                                        double diffusionHalfAngleDeg);
// Beam footprint area ratio widened/original at the same throw:
// (tan(widened/2)/tan(beam/2))^2. Both angles in (0,180), widened>=beam
// is not required (a narrower "widened" angle yields a ratio < 1).
[[nodiscard]] std::optional<double> frostAreaRatio(double beamDeg, double widenedDeg);
// Illuminance ratio under declared flux conservation: 1/areaRatio.
[[nodiscard]] std::optional<double> frostIlluminanceRatio(double beamDeg, double widenedDeg);

// ------------------------------------------------------------ batch plan
struct PrismRequest {
    std::string id;
    std::optional<int> facets;          // unknown -> plan unknown
    std::optional<double> throwM;       // unknown -> offset unknown
    std::optional<double> deviationDeg; // unknown -> offset unknown
    std::optional<double> rotationRpm;  // optional refinement
};
enum class PrismVerdict { Ready, Unknown, Invalid };
struct PrismPlanEntry {
    std::string id;
    PrismVerdict verdict = PrismVerdict::Unknown;
    std::optional<long long> images;
    std::optional<double> offsetM;
    std::optional<double> orbitPeriodSeconds; // only when rpm known, nonzero
    std::vector<PrismIssue> issues;
};
struct PrismReport {
    std::vector<PrismPlanEntry> entries; // input order
    std::size_t ready = 0, unknown = 0, invalid = 0;
    std::optional<long long> totalImages; // only when every entry known
    std::optional<std::string> mostImagesId;
    std::vector<PrismIssue> issues; // duplicates etc.
};
// Ready only when facets, throw and deviation are all known and valid.
// Present-but-impossible values (facets < 2, negative throw, deviation
// >= 90, non-finite rpm) are Invalid, not Unknown. totalImages is
// nullopt unless every fixture's image count is known, so an unknown
// prism never silently contributes zero images.
[[nodiscard]] PrismReport planPrisms(const std::vector<PrismRequest>& requests);

} // namespace lumen::fix14
