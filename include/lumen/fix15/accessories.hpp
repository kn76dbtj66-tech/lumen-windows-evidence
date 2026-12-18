#pragma once
// LUMEN fixture depth-15: front-accessory planning (lumen::fix15).
//
// Declared arithmetic/geometry only, from caller-entered figures: gel
// stack transmission (multiplicative declared model) and how many
// identical gels reach a target transmission, barn-door flap cut angle
// and its inverse under a declared hinge geometry, snoot / top-hat
// tube full-beam and spill half-angles under a declared
// point/extended-source-at-base model, gel-sheet cut planning by a
// declared deterministic shelf-packing model (rotation and kerf are
// caller-declared), and an accessory-to-fixture fit check against a
// caller-declared clearance range. No gel colour, transmission curve,
// flap reflectance or real product dimension is built in or invented.
//
// Demo mode only: transmissions, angles and cut lists are data;
// nothing is cut, fitted, emitted over DMX or physically output.
// Unknown diameter/slot stays unknown and is never counted as fitting.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix15 {

struct AccessoryIssue {
    std::string code;   // stable machine code
    std::string detail; // human-readable, names the offending value/id
};

// ------------------------------------------------------------ gel stacks
// Transmission of a stack of gels under the declared multiplicative
// model: product of the entered per-gel transmissions, each in (0,1].
// An empty stack transmits 1 (a real value, not unknown). Any gel
// outside (0,1] or non-finite makes the whole stack nullopt.
[[nodiscard]] std::optional<double> gelStackTransmission(const std::vector<double>& gels);
// Fewest identical gels of transmission `perGel` in (0,1] whose stack
// transmission is <= `target` in (0,1]. Target 1 needs 0 gels. A
// per-gel transmission of 1 can never reach a target below 1: nullopt,
// not an invented large count.
[[nodiscard]] std::optional<long long> gelsForTargetTransmission(double perGel, double target);
// Transmission after `count` identical gels: perGel^count, count >= 0.
[[nodiscard]] std::optional<double> gelTransmissionAfter(double perGel, long long count);

// ------------------------------------------------------------ barn doors
// Declared hinge geometry: a flap of length `flapLengthM` hinged at
// the rim of an aperture of radius `apertureRadiusM`, rotated inward
// by `flapAngleDeg` from fully open (flap pointing forward along the
// beam axis). Tip sits at axial L*cos(a), radial R-L*sin(a); the cut
// half-angle on that side is atan2(radial, axial). A tip at or past
// the axis (radial <= 0) closes that side: cut half-angle 0, stated
// as such rather than clamped from a negative angle. Flap angle must
// be in [0,90); lengths > 0.
[[nodiscard]] std::optional<double> barnDoorCutHalfAngleDeg(double apertureRadiusM,
                                                            double flapLengthM,
                                                            double flapAngleDeg);
// Inverse: flap angle that yields `cutHalfAngleDeg` in [0,90) under
// the same geometry. Nullopt when no flap angle in [0,90) achieves it
// (flap too short to cut that far, or even fully open cuts further).
[[nodiscard]] std::optional<double> barnDoorFlapAngleDeg(double apertureRadiusM,
                                                         double flapLengthM,
                                                         double cutHalfAngleDeg);

struct SnootAngles {
    double fullBeamHalfDeg = 0.0; // inside this, whole source visible
    double spillHalfDeg = 0.0;    // outside this, no source visible
};
// Snoot / top-hat tube of `lengthM` and exit radius `exitRadiusM`
// over a source of radius `sourceRadiusM` at the tube base (declared
// model): spill half-angle atan((exit+source)/length), full-beam
// half-angle atan((exit-source)/length), or 0 when the source is at
// least as wide as the exit (no fully-lit cone). Length > 0, exit
// radius > 0, source radius >= 0.
[[nodiscard]] std::optional<SnootAngles> snootAngles(double lengthM, double exitRadiusM,
                                                     double sourceRadiusM);
// Tube length for a target spill half-angle in (0,90):
// (exit+source)/tan(spill). Inverse of the spill half above.
[[nodiscard]] std::optional<double> snootLengthForSpillM(double exitRadiusM,
                                                         double sourceRadiusM,
                                                         double spillHalfDeg);

// ------------------------------------------------------------ gel cutting
struct GelCut {
    std::string id;
    double widthMm = 0.0;
    double heightMm = 0.0;
    long long count = 1;
};
enum class GelCutVerdict { Ready, Invalid };
struct GelCutReport {
    GelCutVerdict verdict = GelCutVerdict::Invalid;
    std::size_t sheets = 0;          // sheets the declared packing needs
    long long totalCuts = 0;         // expanded cut count
    std::optional<double> wasteFraction; // 1 - cutArea/(sheets*sheetArea)
    std::vector<std::string> unplacedIds; // cuts larger than one sheet
    std::vector<AccessoryIssue> issues;
};
// Declared deterministic shelf packing: cuts are expanded by count,
// oriented landscape (width >= height) when `allowRotate` and that
// fits the sheet width, sorted by descending shelf height (ties by
// input order), then placed left-to-right on shelves, shelf by shelf,
// sheet by sheet, with `kerfMm` between neighbouring cuts and shelves
// (not at sheet edges). This is a plan, not a claim of optimal
// nesting. A cut that fits the sheet in no allowed orientation is
// named in unplacedIds and the verdict is Invalid (sheets/waste then
// describe only the placed cuts and must not be ordered from).
// Invalid sheet/kerf/cut values or duplicate/empty ids: Invalid.
// An empty cut list is Ready with 0 sheets and no waste figure.
[[nodiscard]] GelCutReport planGelCuts(double sheetWidthMm, double sheetHeightMm,
                                       const std::vector<GelCut>& cuts, double kerfMm,
                                       bool allowRotate);

// ------------------------------------------------------------ fit check
struct FixtureFront {
    std::string id;
    std::optional<double> frontDiameterMm; // unknown -> fit unknown
    std::optional<double> slotWidthMm;     // unknown -> fit unknown
};
struct AccessorySpec {
    std::optional<double> innerDiameterMm; // unknown -> nothing fits-known
    std::optional<double> tabWidthMm;      // unknown -> nothing fits-known
    // Caller-declared acceptable clearance inner-front, mm.
    double minClearanceMm = 0.0;
    double maxClearanceMm = 0.0;
};
enum class FitVerdict { Fits, NoFit, Unknown, Invalid };
struct FitEntry {
    std::string id;
    FitVerdict verdict = FitVerdict::Unknown;
    std::optional<double> clearanceMm; // inner - front, when both known
    std::vector<AccessoryIssue> issues;
};
struct FitReport {
    std::vector<FitEntry> entries; // input order
    std::size_t fits = 0, noFit = 0, unknown = 0, invalid = 0;
    std::optional<std::string> tightestId; // smallest known clearance
    std::vector<AccessoryIssue> issues;    // duplicates, bad spec, ...
};
// Fits only when clearance is inside the declared [min,max] range
// (boundaries fit) AND tab width <= slot width. Missing front, slot,
// inner or tab figure is Unknown, never Fits. Present-but-impossible
// values (non-positive diameters, negative slot/tab, non-finite,
// min > max clearance) are Invalid.
[[nodiscard]] FitReport checkAccessoryFit(const AccessorySpec& spec,
                                          const std::vector<FixtureFront>& fixtures);

} // namespace lumen::fix15
