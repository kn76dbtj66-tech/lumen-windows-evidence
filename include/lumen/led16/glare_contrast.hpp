#pragma once
// LUMEN led16 -- LED-wall glare & contrast-washout planning (demo).
// Models: ambient light reflected off the wall face as a diffuse
// luminance (E*rho/pi) that lifts black and crushes contrast,
// effective contrast ratio and its inverses (white luminance needed,
// ambient lux budget), Stiles-Holladay disability-glare veiling
// luminance, mirror/specular reflection geometry between a bright
// source, the wall and a viewer, hood/louver cutoff angle and
// shading, source solid angle, and a simplified UGR discomfort
// index. Planning estimate only: NOT a lighting-design
// certification and NOT a photobiological-safety assessment (led7
// covers flash/blue-light advisories); real walls are not perfectly
// diffuse and luminances are caller-supplied.
#include "lumen/led16/common.hpp"

namespace lumen::led16 {

// Diffuse reflected luminance (cd/m2): E*rho/pi. rho in 0..1.
// 0 on invalid input.
double reflectedLuminanceCdM2(double illuminanceLux, double reflectance01);
// Effective contrast ratio with ambient washout:
// (white+ambient)/(black+ambient). 0 on invalid input; 1 when the
// wall emits nothing above ambient.
double effectiveContrastRatio(double whiteCdM2, double blackCdM2,
                              double ambientCdM2);
// Inverse: white luminance (cd/m2) needed for a target contrast
// ratio given black + ambient. Floored at 0; nullopt invalid or
// target <= 1.
std::optional<double> requiredWhiteCdM2(double targetRatio, double blackCdM2,
                                        double ambientCdM2);
// Inverse: largest ambient luminance (cd/m2) that still holds the
// target ratio with the given white/black. nullopt when even a
// perfectly dark room cannot reach the target (white/black too low)
// or input invalid.
std::optional<double> maxAmbientCdM2(double targetRatio, double whiteCdM2,
                                     double blackCdM2);
// Same budget as illuminance (lux) on the wall face via reflectance.
// nullopt as above, or reflectance 0 with a finite budget (any lux
// is fine -> also nullopt, documented as unbounded).
std::optional<double> maxAmbientLux(double targetRatio, double whiteCdM2,
                                    double blackCdM2, double reflectance01);
// Contrast retained after a hood/louver shades the ambient by
// shading01 (0 = no shade, 1 = fully shaded). 0 on invalid input.
double contrastWithShading(double whiteCdM2, double blackCdM2,
                           double ambientCdM2, double shading01);
// Shading fraction needed to reach a target ratio. nullopt when
// shading cannot help (dark-room ratio already below target) or
// input invalid; 0 when no shading is needed.
std::optional<double> requiredShading01(double targetRatio, double whiteCdM2,
                                        double blackCdM2, double ambientCdM2);
// Stiles-Holladay veiling luminance (cd/m2): Lv = 10*E/theta^2,
// E = illuminance at the eye (lux), theta = glare angle (deg,
// valid 1..30; clamped into range). 0 on invalid input.
double veilingLuminanceCdM2(double eyeLux, double glareAngleDeg);
// Contrast after adding veiling luminance to both white and black
// (disability glare): same form as effectiveContrastRatio, named
// for the glare use. 0 on invalid input.
double contrastWithVeiling(double whiteCdM2, double blackCdM2,
                           double veilingCdM2);
// Glare angle (deg) between the line of sight and a source offset
// laterally/vertically from it at a distance: atan(offset/dist).
// 0 on invalid input.
double glareAngleDeg(double offsetM, double distanceM);
// Specular (mirror) reflection: a source at incidence angle a from
// the wall normal reflects to -a. Returns the reflected ray angle
// (deg, signed). 0 on invalid input (|a| > 90).
double specularReflectionDeg(double incidenceDeg);
// True when a viewer at viewerDeg (signed, from normal) sits inside
// the specular lobe of a source at sourceDeg within toleranceDeg.
bool specularVisible(double sourceDeg, double viewerDeg, double toleranceDeg);
// Hood/louver cutoff angle (deg from the wall normal beyond which
// direct light is blocked): atan(aperture/depth). 0 invalid.
double hoodCutoffDeg(double hoodDepthM, double apertureM);
// Solid angle (sr) of a source: area*cos(tilt)/distance^2, capped
// at 2*pi (hemisphere). 0 on invalid input.
double solidAngleSr(double areaM2, double distanceM, double tiltDeg = 0.0);
// Simplified Guth position index from glare angle (deg):
// p = 1 + (theta/12)^2, planning approximation only. 0 invalid.
double positionIndexApprox(double glareAngleDegValue);

struct GlareSource {
    double luminanceCdM2 = 5000.0;
    double solidAngleSrValue = 0.01;
    double positionIndex = 2.0;
};
// Simplified UGR: 8*log10(0.25/Lb * sum(L^2*omega/p^2)).
// nullopt on invalid background or no valid source. Planning
// guidance: <=19 office-like comfort, <=22 rough industrial.
std::optional<double> ugrIndex(double backgroundCdM2,
                               const std::vector<GlareSource>& sources);

struct ViewingZone {
    std::string id = "STALLS";
    double wallWhiteCdM2 = 800.0;
    double wallBlackCdM2 = 0.5;
    double ambientLux = 300.0;        // house light on the wall face
    double reflectance01 = 0.08;      // wall face diffuse reflectance
    double targetContrast = 50.0;
    double hoodShading01 = 0.0;       // installed shading fraction
    double eyeLux = 20.0;             // glare illuminance at the eye
    double glareOffsetM = 4.0;        // bright source off-axis offset
    double glareDistanceM = 12.0;
    double backgroundCdM2 = 50.0;     // UGR adaptation background
    double sourceLuminanceCdM2 = 8000.0;  // e.g. window / house light
    double sourceAreaM2 = 2.0;
    double sourceDistanceM = 15.0;
    double maxUgr = 22.0;
    double sourceIncidenceDeg = 35.0; // specular geometry check
    double viewerAngleDeg = -35.0;
    double specularToleranceDeg = 5.0;
};
IssueList validateViewingZone(const ViewingZone& z);

struct ViewingZonePlan {
    std::string id;
    bool ok = false;
    double ambientCdM2 = 0.0;
    double contrastRatio = 0.0;          // unshaded, ambient only
    double shadedContrastRatio = 0.0;    // with installed shading
    std::optional<double> requiredWhiteCdM2Value;
    std::optional<double> maxAmbientLuxValue;
    std::optional<double> requiredShading01Value;
    double glareAngleDegValue = 0.0;
    double veilingCdM2 = 0.0;
    double veiledContrastRatio = 0.0;    // ambient + veiling combined
    std::optional<double> ugr;
    bool specularHit = false;
    IssueList issues;
};

struct GlarePlan {
    bool ok = false;
    std::vector<ViewingZonePlan> zones;  // input order, invalid excluded
    double worstContrastRatio = 0.0;     // smallest veiled contrast
    std::string worstZoneId;
    IssueList issues;  // aggregated (zone issues + plan-level)
};
GlarePlan planGlare(const std::vector<ViewingZone>& zones);

std::string glareCsv(const GlarePlan& plan);
std::string glareJson(const GlarePlan& plan);
std::string glareReportText(const GlarePlan& plan);
std::string explainGlareAI(const GlarePlan& plan);

}  // namespace lumen::led16
