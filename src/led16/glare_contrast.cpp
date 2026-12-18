// LUMEN led16 glare & contrast-washout planning (demo, no output).
#include "lumen/led16/glare_contrast.hpp"

#include <sstream>

namespace lumen::led16 {

double reflectedLuminanceCdM2(double illuminanceLux, double reflectance01) {
    if (!nonNegativeFinite(illuminanceLux) ||
        !finiteIn(reflectance01, 0.0, 1.0))
        return 0.0;
    return illuminanceLux * reflectance01 / kPi;
}
double effectiveContrastRatio(double whiteCdM2, double blackCdM2,
                              double ambientCdM2) {
    if (!nonNegativeFinite(whiteCdM2) || !nonNegativeFinite(blackCdM2) ||
        !nonNegativeFinite(ambientCdM2))
        return 0.0;
    const double denom = blackCdM2 + ambientCdM2;
    if (!(denom > 0.0)) return whiteCdM2 > 0.0 ? 1e9 : 1.0;
    return (whiteCdM2 + ambientCdM2) / denom;
}
std::optional<double> requiredWhiteCdM2(double targetRatio, double blackCdM2,
                                        double ambientCdM2) {
    if (!positiveFinite(targetRatio) || targetRatio <= 1.0 ||
        !nonNegativeFinite(blackCdM2) || !nonNegativeFinite(ambientCdM2))
        return std::nullopt;
    return std::max(0.0, targetRatio * (blackCdM2 + ambientCdM2) - ambientCdM2);
}
std::optional<double> maxAmbientCdM2(double targetRatio, double whiteCdM2,
                                     double blackCdM2) {
    if (!positiveFinite(targetRatio) || targetRatio <= 1.0 ||
        !nonNegativeFinite(whiteCdM2) || !nonNegativeFinite(blackCdM2))
        return std::nullopt;
    // (W+A) = R*(B+A)  ->  A = (W - R*B)/(R-1)
    const double a = (whiteCdM2 - targetRatio * blackCdM2) / (targetRatio - 1.0);
    if (a < 0.0) return std::nullopt;  // unreachable even in the dark
    return a;
}
std::optional<double> maxAmbientLux(double targetRatio, double whiteCdM2,
                                    double blackCdM2, double reflectance01) {
    if (!finiteIn(reflectance01, 0.0, 1.0) || reflectance01 == 0.0)
        return std::nullopt;  // unbounded: face reflects nothing
    const auto a = maxAmbientCdM2(targetRatio, whiteCdM2, blackCdM2);
    if (!a) return std::nullopt;
    return *a * kPi / reflectance01;
}
double contrastWithShading(double whiteCdM2, double blackCdM2,
                           double ambientCdM2, double shading01) {
    if (!finiteIn(shading01, 0.0, 1.0)) return 0.0;
    return effectiveContrastRatio(whiteCdM2, blackCdM2,
                                  ambientCdM2 * (1.0 - shading01));
}
std::optional<double> requiredShading01(double targetRatio, double whiteCdM2,
                                        double blackCdM2, double ambientCdM2) {
    if (!nonNegativeFinite(ambientCdM2)) return std::nullopt;
    const auto budget = maxAmbientCdM2(targetRatio, whiteCdM2, blackCdM2);
    if (!budget) return std::nullopt;
    if (ambientCdM2 <= *budget) return 0.0;
    if (!(ambientCdM2 > 0.0)) return std::nullopt;
    return clamp01(1.0 - *budget / ambientCdM2);
}
double veilingLuminanceCdM2(double eyeLux, double glareAngleDeg) {
    if (!nonNegativeFinite(eyeLux) || !positiveFinite(glareAngleDeg))
        return 0.0;
    const double theta = clampd(glareAngleDeg, 1.0, 30.0);
    return 10.0 * eyeLux / (theta * theta);
}
double contrastWithVeiling(double whiteCdM2, double blackCdM2,
                           double veilingCdM2) {
    return effectiveContrastRatio(whiteCdM2, blackCdM2, veilingCdM2);
}
double glareAngleDeg(double offsetM, double distanceM) {
    if (!nonNegativeFinite(offsetM) || !positiveFinite(distanceM)) return 0.0;
    return radToDeg(std::atan(offsetM / distanceM));
}
double specularReflectionDeg(double incidenceDeg) {
    if (!finiteIn(incidenceDeg, -90.0, 90.0)) return 0.0;
    return -incidenceDeg;
}
bool specularVisible(double sourceDeg, double viewerDeg, double toleranceDeg) {
    if (!finiteIn(sourceDeg, -90.0, 90.0) ||
        !finiteIn(viewerDeg, -90.0, 90.0) ||
        !nonNegativeFinite(toleranceDeg))
        return false;
    return std::abs(viewerDeg - specularReflectionDeg(sourceDeg)) <=
           toleranceDeg;
}
double hoodCutoffDeg(double hoodDepthM, double apertureM) {
    if (!positiveFinite(hoodDepthM) || !nonNegativeFinite(apertureM))
        return 0.0;
    return radToDeg(std::atan(apertureM / hoodDepthM));
}
double solidAngleSr(double areaM2, double distanceM, double tiltDeg) {
    if (!positiveFinite(areaM2) || !positiveFinite(distanceM) ||
        !finiteIn(tiltDeg, -90.0, 90.0))
        return 0.0;
    const double omega =
        areaM2 * std::cos(degToRad(tiltDeg)) / (distanceM * distanceM);
    return std::min(omega, 2.0 * kPi);
}
double positionIndexApprox(double glareAngleDegValue) {
    if (!nonNegativeFinite(glareAngleDegValue)) return 0.0;
    const double t = glareAngleDegValue / 12.0;
    return 1.0 + t * t;
}
std::optional<double> ugrIndex(double backgroundCdM2,
                               const std::vector<GlareSource>& sources) {
    if (!positiveFinite(backgroundCdM2)) return std::nullopt;
    double sum = 0.0;
    bool any = false;
    for (const GlareSource& s : sources) {
        if (!positiveFinite(s.luminanceCdM2) ||
            !positiveFinite(s.solidAngleSrValue) ||
            !positiveFinite(s.positionIndex))
            continue;
        sum += s.luminanceCdM2 * s.luminanceCdM2 * s.solidAngleSrValue /
               (s.positionIndex * s.positionIndex);
        any = true;
    }
    if (!any || !(sum > 0.0)) return std::nullopt;
    return 8.0 * std::log10(0.25 / backgroundCdM2 * sum);
}

IssueList validateViewingZone(const ViewingZone& z) {
    IssueList issues;
    auto bad = [&](bool cond, const char* code, const char* msg) {
        if (cond) addIssue(issues, Severity::Error, code, msg, z.id);
    };
    bad(z.id.empty(), "glare.id", "zone id is empty");
    bad(!nonNegativeFinite(z.wallWhiteCdM2) ||
            !nonNegativeFinite(z.wallBlackCdM2) ||
            z.wallWhiteCdM2 < z.wallBlackCdM2,
        "glare.wall", "wall white/black luminance invalid");
    bad(!nonNegativeFinite(z.ambientLux) ||
            !finiteIn(z.reflectance01, 0.0, 1.0),
        "glare.ambient", "ambient lux/reflectance invalid");
    bad(!positiveFinite(z.targetContrast) || z.targetContrast <= 1.0,
        "glare.target", "target contrast must exceed 1");
    bad(!finiteIn(z.hoodShading01, 0.0, 1.0), "glare.shading",
        "hood shading must be 0..1");
    bad(!nonNegativeFinite(z.eyeLux) || !nonNegativeFinite(z.glareOffsetM) ||
            !positiveFinite(z.glareDistanceM),
        "glare.eye", "eye lux / glare geometry invalid");
    bad(!positiveFinite(z.backgroundCdM2) ||
            !nonNegativeFinite(z.sourceLuminanceCdM2) ||
            !positiveFinite(z.sourceAreaM2) ||
            !positiveFinite(z.sourceDistanceM) || !positiveFinite(z.maxUgr),
        "glare.ugr", "UGR inputs invalid");
    bad(!finiteIn(z.sourceIncidenceDeg, -90.0, 90.0) ||
            !finiteIn(z.viewerAngleDeg, -90.0, 90.0) ||
            !nonNegativeFinite(z.specularToleranceDeg),
        "glare.specular", "specular angles invalid");
    return issues;
}

GlarePlan planGlare(const std::vector<ViewingZone>& zones) {
    GlarePlan plan;
    if (zones.empty()) {
        addIssue(plan.issues, Severity::Error, "glare.empty",
                 "no viewing zones supplied");
        return plan;
    }
    bool first = true;
    for (const ViewingZone& z : zones) {
        IssueList validation = validateViewingZone(z);
        if (hasErrors(validation)) {
            plan.issues.insert(plan.issues.end(), validation.begin(),
                               validation.end());
            continue;
        }
        ViewingZonePlan zp;
        zp.id = z.id;
        zp.ok = true;
        zp.ambientCdM2 = reflectedLuminanceCdM2(z.ambientLux, z.reflectance01);
        zp.contrastRatio = effectiveContrastRatio(z.wallWhiteCdM2,
                                                  z.wallBlackCdM2,
                                                  zp.ambientCdM2);
        zp.shadedContrastRatio = contrastWithShading(
            z.wallWhiteCdM2, z.wallBlackCdM2, zp.ambientCdM2, z.hoodShading01);
        zp.requiredWhiteCdM2Value = requiredWhiteCdM2(
            z.targetContrast, z.wallBlackCdM2,
            zp.ambientCdM2 * (1.0 - z.hoodShading01));
        zp.maxAmbientLuxValue = maxAmbientLux(z.targetContrast,
                                              z.wallWhiteCdM2,
                                              z.wallBlackCdM2,
                                              z.reflectance01);
        zp.requiredShading01Value = requiredShading01(
            z.targetContrast, z.wallWhiteCdM2, z.wallBlackCdM2, zp.ambientCdM2);
        zp.glareAngleDegValue = glareAngleDeg(z.glareOffsetM, z.glareDistanceM);
        zp.veilingCdM2 =
            veilingLuminanceCdM2(z.eyeLux, zp.glareAngleDegValue);
        zp.veiledContrastRatio = effectiveContrastRatio(
            z.wallWhiteCdM2, z.wallBlackCdM2,
            zp.ambientCdM2 * (1.0 - z.hoodShading01) + zp.veilingCdM2);
        const double omega = solidAngleSr(z.sourceAreaM2, z.sourceDistanceM);
        zp.ugr = ugrIndex(z.backgroundCdM2,
                          {GlareSource{z.sourceLuminanceCdM2, omega,
                                       positionIndexApprox(
                                           zp.glareAngleDegValue)}});
        zp.specularHit = specularVisible(z.sourceIncidenceDeg, z.viewerAngleDeg,
                                         z.specularToleranceDeg);

        if (!zp.maxAmbientLuxValue && z.reflectance01 > 0.0)
            addIssue(zp.issues, Severity::Error, "glare.unreachable",
                     "target contrast unreachable even in a dark room; "
                     "raise wall white or lower black", z.id);
        if (zp.shadedContrastRatio < z.targetContrast)
            addIssue(zp.issues, Severity::Warning, "glare.contrastLow",
                     "ambient washout holds contrast below target; "
                     "shade the wall, dim house light or raise white",
                     z.id);
        if (zp.veiledContrastRatio < 0.5 * zp.shadedContrastRatio)
            addIssue(zp.issues, Severity::Warning, "glare.veiling",
                     "disability glare at least halves contrast for "
                     "this seat; move/shield the bright source", z.id);
        if (zp.glareAngleDegValue < 5.0 && z.eyeLux > 0.0)
            addIssue(zp.issues, Severity::Warning, "glare.nearAxis",
                     "bright source within 5 deg of the line of sight",
                     z.id);
        if (zp.ugr && *zp.ugr > z.maxUgr)
            addIssue(zp.issues, Severity::Warning, "glare.ugrHigh",
                     "simplified UGR above the supplied comfort limit",
                     z.id);
        if (zp.specularHit)
            addIssue(zp.issues, Severity::Warning, "glare.specularHit",
                     "viewer sits in the specular reflection lobe of "
                     "the bright source on the wall face", z.id);
        if (zp.requiredWhiteCdM2Value &&
            *zp.requiredWhiteCdM2Value > z.wallWhiteCdM2)
            addIssue(zp.issues, Severity::Info, "glare.moreWhite",
                     "white luminance above current setting would be "
                     "needed at this ambient level", z.id);

        if (first || zp.veiledContrastRatio < plan.worstContrastRatio) {
            plan.worstContrastRatio = zp.veiledContrastRatio;
            plan.worstZoneId = zp.id;
            first = false;
        }
        plan.issues.insert(plan.issues.end(), zp.issues.begin(),
                           zp.issues.end());
        plan.zones.push_back(std::move(zp));
    }
    plan.ok = !plan.zones.empty() && !hasErrors(plan.issues);
    return plan;
}

std::string glareCsv(const GlarePlan& plan) {
    std::ostringstream out;
    out << "zone,ok,ambientCdM2,contrastRatio,shadedContrastRatio,"
           "requiredWhiteCdM2,maxAmbientLux,requiredShading01,"
           "glareAngleDeg,veilingCdM2,veiledContrastRatio,ugr,specularHit\n";
    for (const auto& z : plan.zones) {
        out << csvField(z.id) << ',' << (z.ok ? 1 : 0) << ','
            << num(z.ambientCdM2) << ',' << num(z.contrastRatio) << ','
            << num(z.shadedContrastRatio) << ','
            << (z.requiredWhiteCdM2Value ? num(*z.requiredWhiteCdM2Value) : "")
            << ',' << (z.maxAmbientLuxValue ? num(*z.maxAmbientLuxValue) : "")
            << ','
            << (z.requiredShading01Value ? num(*z.requiredShading01Value) : "")
            << ',' << num(z.glareAngleDegValue) << ',' << num(z.veilingCdM2)
            << ',' << num(z.veiledContrastRatio) << ','
            << (z.ugr ? num(*z.ugr) : "") << ',' << (z.specularHit ? 1 : 0)
            << '\n';
    }
    return out.str();
}
std::string glareJson(const GlarePlan& plan) {
    std::ostringstream out;
    out << "{\"ok\":" << (plan.ok ? "true" : "false")
        << ",\"worstZoneId\":\"" << jsonEscape(plan.worstZoneId)
        << "\",\"worstContrastRatio\":" << num(plan.worstContrastRatio)
        << ",\"zones\":[";
    bool first = true;
    for (const auto& z : plan.zones) {
        if (!first) out << ',';
        first = false;
        out << "{\"id\":\"" << jsonEscape(z.id)
            << "\",\"contrastRatio\":" << num(z.contrastRatio)
            << ",\"veiledContrastRatio\":" << num(z.veiledContrastRatio)
            << ",\"ugr\":" << (z.ugr ? num(*z.ugr) : "null")
            << ",\"specularHit\":" << (z.specularHit ? "true" : "false")
            << '}';
    }
    out << "],\"issues\":[";
    first = true;
    for (const auto& i : plan.issues) {
        if (!first) out << ',';
        first = false;
        out << "{\"severity\":\"" << toString(i.severity) << "\",\"code\":\""
            << jsonEscape(i.code) << "\",\"subject\":\""
            << jsonEscape(i.subjectId) << "\"}";
    }
    out << "]}";
    return out.str();
}
std::string glareReportText(const GlarePlan& plan) {
    std::ostringstream out;
    out << "LUMEN led16 glare & contrast plan (demo, planning only -- not "
           "a lighting-design certification)\n";
    for (const auto& z : plan.zones) {
        out << z.id << ": contrast " << num(z.contrastRatio) << ":1, veiled "
            << num(z.veiledContrastRatio) << ":1, UGR "
            << (z.ugr ? num(*z.ugr) : std::string("n/a")) << '\n';
    }
    out << "worst veiled contrast " << num(plan.worstContrastRatio)
        << ":1 in " << plan.worstZoneId << "; " << plan.issues.size()
        << " issue(s)\n";
    return out.str();
}
std::string explainGlareAI(const GlarePlan& plan) {
    std::ostringstream out;
    out << "Glare plan: " << plan.zones.size() << " zone(s), worst veiled "
           "contrast "
        << num(plan.worstContrastRatio) << ":1 (" << plan.worstZoneId
        << "), " << countSeverity(plan.issues, Severity::Error)
        << " error(s), " << countSeverity(plan.issues, Severity::Warning)
        << " warning(s). Planning estimate only -- not a "
           "lighting-design certification.";
    return out.str();
}

}  // namespace lumen::led16
