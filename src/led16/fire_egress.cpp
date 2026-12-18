// LUMEN led16 fire & egress planning (demo only, no output paths).
#include "lumen/led16/fire_egress.hpp"

#include <sstream>

namespace lumen::led16 {

const char* toString(FireGrowth g) {
    switch (g) {
        case FireGrowth::Slow: return "slow";
        case FireGrowth::Medium: return "medium";
        case FireGrowth::Fast: return "fast";
        case FireGrowth::Ultrafast: return "ultrafast";
    }
    return "fast";
}
double growthAlphaKwPerS2(FireGrowth g) {
    switch (g) {
        case FireGrowth::Slow: return 0.00293;
        case FireGrowth::Medium: return 0.0117;
        case FireGrowth::Fast: return 0.0469;
        case FireGrowth::Ultrafast: return 0.1876;
    }
    return 0.0469;
}
double hrrKw(FireGrowth g, double timeS) {
    if (!nonNegativeFinite(timeS)) return 0.0;
    return growthAlphaKwPerS2(g) * timeS * timeS;
}
std::optional<double> timeToHrrS(FireGrowth g, double targetKw) {
    if (!positiveFinite(targetKw)) return std::nullopt;
    return std::sqrt(targetKw / growthAlphaKwPerS2(g));
}
double plumeMassFlowKgS(double convectiveKw, double heightM) {
    if (!positiveFinite(convectiveKw) || !positiveFinite(heightM)) return 0.0;
    return 0.071 * std::cbrt(convectiveKw) * std::pow(heightM, 5.0 / 3.0);
}
std::optional<double> smokeFillingAsetS(double floorAreaM2, double ceilingM,
                                        double clearHeightM,
                                        double hrrKwValue) {
    if (!positiveFinite(floorAreaM2) || !positiveFinite(ceilingM) ||
        !positiveFinite(clearHeightM) || !positiveFinite(hrrKwValue) ||
        clearHeightM >= ceilingM)
        return std::nullopt;
    // Layer interface evaluated mid-descent; constant design HRR is
    // a deliberate planning simplification (documented in header).
    const double zMid = 0.5 * (ceilingM + clearHeightM);
    const double massFlow = plumeMassFlowKgS(0.7 * hrrKwValue, zMid);
    if (!(massFlow > 0.0)) return std::nullopt;
    const double smokeVolumeM3 = floorAreaM2 * (ceilingM - clearHeightM);
    return smokeVolumeM3 * 1.0 / massFlow;  // rho = 1.0 kg/m3
}
double walkingSpeedMps(double densityPerM2) {
    if (!nonNegativeFinite(densityPerM2)) return 0.0;
    return std::max(0.1, 1.4 * (1.0 - 0.266 * densityPerM2));
}
double travelTimeS(double distanceM, double densityPerM2) {
    if (!nonNegativeFinite(distanceM) || !nonNegativeFinite(densityPerM2))
        return 0.0;
    return distanceM / walkingSpeedMps(densityPerM2);
}
double rsetS(double detectionS, double alarmS, double preMovementS,
             double travelDistanceM, double densityPerM2) {
    if (!nonNegativeFinite(detectionS) || !nonNegativeFinite(alarmS) ||
        !nonNegativeFinite(preMovementS) ||
        !nonNegativeFinite(travelDistanceM) ||
        !nonNegativeFinite(densityPerM2))
        return 0.0;
    return detectionS + alarmS + preMovementS +
           travelTimeS(travelDistanceM, densityPerM2);
}
double effectiveWidthM(double clearWidthM) {
    if (!positiveFinite(clearWidthM)) return 0.0;
    return std::max(0.0, clearWidthM - 0.30);
}
double exitFlowPersonsPerS(double clearWidthM, double specificFlowPerSM) {
    if (!positiveFinite(specificFlowPerSM)) return 0.0;
    return effectiveWidthM(clearWidthM) * specificFlowPerSM;
}
std::optional<double> flowTimeS(double persons, double clearWidthM,
                                double specificFlowPerSM) {
    if (!positiveFinite(persons)) return std::nullopt;
    const double flow = exitFlowPersonsPerS(clearWidthM, specificFlowPerSM);
    if (!(flow > 0.0)) return std::nullopt;
    return persons / flow;
}
std::optional<double> requiredExitWidthM(double persons, double targetS,
                                         double specificFlowPerSM) {
    if (!positiveFinite(persons) || !positiveFinite(targetS) ||
        !positiveFinite(specificFlowPerSM))
        return std::nullopt;
    return persons / (targetS * specificFlowPerSM) + 0.30;
}
double occupantLoad(double floorAreaM2, double m2PerPerson) {
    if (!positiveFinite(floorAreaM2) || !positiveFinite(m2PerPerson))
        return 0.0;
    return std::ceil(floorAreaM2 / m2PerPerson);
}
int exitsRequired(double persons) {
    if (!positiveFinite(persons)) return 0;
    if (persons <= 50.0) return 1;
    if (persons <= 500.0) return 2;
    if (persons <= 1000.0) return 3;
    return 4;
}

const char* toString(CableJacket j) {
    switch (j) {
        case CableJacket::Pvc: return "pvc";
        case CableJacket::Lszh: return "lszh";
        case CableJacket::Rubber: return "rubber";
        case CableJacket::Silicone: return "silicone";
    }
    return "lszh";
}
double jacketHeatMjPerKg(CableJacket j) {
    switch (j) {
        case CableJacket::Pvc: return 17.0;
        case CableJacket::Lszh: return 24.0;
        case CableJacket::Rubber: return 30.0;
        case CableJacket::Silicone: return 15.0;
    }
    return 24.0;
}
double jacketSmokeFactor01(CableJacket j) {
    switch (j) {
        case CableJacket::Pvc: return 1.0;
        case CableJacket::Lszh: return 0.2;
        case CableJacket::Rubber: return 0.7;
        case CableJacket::Silicone: return 0.35;
    }
    return 0.2;
}
double cableFireLoadMj(double lengthM, double kgPerM, CableJacket j) {
    if (!nonNegativeFinite(lengthM) || !nonNegativeFinite(kgPerM)) return 0.0;
    return lengthM * kgPerM * jacketHeatMjPerKg(j);
}
double fireLoadDensityMjM2(double totalMj, double floorAreaM2) {
    if (!nonNegativeFinite(totalMj) || !positiveFinite(floorAreaM2)) return 0.0;
    return totalMj / floorAreaM2;
}
int extinguishersRequired(double floorAreaM2, double coverageM2PerUnit,
                          double maxTravelM) {
    if (!positiveFinite(floorAreaM2) || !positiveFinite(coverageM2PerUnit) ||
        !positiveFinite(maxTravelM))
        return 0;
    const double byArea = std::ceil(floorAreaM2 / coverageM2PerUnit);
    // Square grid: worst travel = spacing/sqrt(2) <= maxTravel.
    const double cellM2 = 2.0 * maxTravelM * maxTravelM;
    const double byTravel = std::ceil(floorAreaM2 / cellM2);
    return static_cast<int>(std::max({1.0, byArea, byTravel}));
}
double emergencyLuxAt(double intensityCd, double heightM, double offsetM) {
    if (!positiveFinite(intensityCd) || !positiveFinite(heightM) ||
        !nonNegativeFinite(offsetM))
        return 0.0;
    const double cosTheta = heightM / std::hypot(heightM, offsetM);
    return intensityCd * cosTheta * cosTheta * cosTheta /
           (heightM * heightM);
}
double signViewingDistanceM(double letterHeightMm, double factor) {
    if (!positiveFinite(letterHeightMm) || !positiveFinite(factor)) return 0.0;
    return letterHeightMm * factor / 1000.0;
}
std::optional<double> requiredLetterHeightMm(double distanceM, double factor) {
    if (!positiveFinite(distanceM) || !positiveFinite(factor))
        return std::nullopt;
    return distanceM * 1000.0 / factor;
}
double batteryDurationH(double capacityAh, double voltageV, double loadW,
                        double efficiency01) {
    if (!positiveFinite(capacityAh) || !positiveFinite(voltageV) ||
        !positiveFinite(loadW) || !finiteIn(efficiency01, 0.0, 1.0) ||
        efficiency01 == 0.0)
        return 0.0;
    return capacityAh * voltageV * efficiency01 / loadW;
}
std::optional<double> requiredBatteryAh(double targetH, double voltageV,
                                        double loadW, double efficiency01) {
    if (!positiveFinite(targetH) || !positiveFinite(voltageV) ||
        !positiveFinite(loadW) || !finiteIn(efficiency01, 0.0, 1.0) ||
        efficiency01 == 0.0)
        return std::nullopt;
    return targetH * loadW / (voltageV * efficiency01);
}

IssueList validateEgressZone(const EgressZone& z) {
    IssueList issues;
    auto bad = [&](bool cond, const char* code, const char* msg) {
        if (cond) addIssue(issues, Severity::Error, code, msg, z.id);
    };
    bad(z.id.empty(), "fire.id", "zone id is empty");
    bad(!positiveFinite(z.floorAreaM2), "fire.area", "floor area must be > 0");
    bad(!positiveFinite(z.m2PerPerson), "fire.densityFactor",
        "m2 per person must be > 0");
    bad(!positiveFinite(z.ceilingM) || !positiveFinite(z.clearHeightM) ||
            z.clearHeightM >= z.ceilingM,
        "fire.heights", "clear height must be positive and below ceiling");
    bad(!positiveFinite(z.designHrrKw), "fire.hrr", "design HRR must be > 0");
    bad(!nonNegativeFinite(z.detectionS) || !nonNegativeFinite(z.alarmS) ||
            !nonNegativeFinite(z.preMovementS),
        "fire.times", "detection/alarm/pre-movement must be >= 0");
    bad(!nonNegativeFinite(z.travelDistanceM) ||
            !positiveFinite(z.maxTravelM),
        "fire.travel", "travel distance/limit invalid");
    bad(!nonNegativeFinite(z.crowdDensityPerM2), "fire.crowd",
        "crowd density must be >= 0");
    bad(z.exitCount < 0 || !nonNegativeFinite(z.totalExitWidthM),
        "fire.exits", "exit count/width invalid");
    bad(!positiveFinite(z.targetFlowS), "fire.flowTarget",
        "target flow time must be > 0");
    bad(!nonNegativeFinite(z.cableLengthM) ||
            !nonNegativeFinite(z.cableKgPerM),
        "fire.cable", "cable length/mass invalid");
    bad(z.extinguishersInstalled < 0, "fire.extinguishers",
        "extinguisher count invalid");
    bad(!positiveFinite(z.emergencyIntensityCd) ||
            !positiveFinite(z.emergencyHeightM) ||
            !nonNegativeFinite(z.emergencyOffsetM) ||
            !nonNegativeFinite(z.minEmergencyLux),
        "fire.emergencyLight", "emergency lighting inputs invalid");
    bad(!positiveFinite(z.signLetterMm) || !nonNegativeFinite(z.signDistanceM),
        "fire.sign", "sign letter height/distance invalid");
    bad(!positiveFinite(z.batteryAh) || !positiveFinite(z.batteryV) ||
            !positiveFinite(z.emergencyLoadW) ||
            !positiveFinite(z.requiredBatteryH),
        "fire.battery", "battery inputs must be > 0");
    return issues;
}

EgressPlan planEgress(const std::vector<EgressZone>& zones) {
    EgressPlan plan;
    if (zones.empty()) {
        addIssue(plan.issues, Severity::Error, "fire.empty",
                 "no egress zones supplied");
        return plan;
    }
    bool first = true;
    for (const EgressZone& z : zones) {
        IssueList validation = validateEgressZone(z);
        if (hasErrors(validation)) {
            plan.issues.insert(plan.issues.end(), validation.begin(),
                               validation.end());
            continue;
        }
        EgressZonePlan zp;
        zp.id = z.id;
        zp.ok = true;
        zp.occupants = occupantLoad(z.floorAreaM2, z.m2PerPerson);
        zp.exitsRequiredCount = exitsRequired(zp.occupants);
        zp.timeToDesignFireS = timeToHrrS(z.growth, z.designHrrKw).value_or(0.0);
        zp.asetS = smokeFillingAsetS(z.floorAreaM2, z.ceilingM,
                                     z.clearHeightM, z.designHrrKw);
        zp.rsetSValue = rsetS(z.detectionS, z.alarmS, z.preMovementS,
                              z.travelDistanceM, z.crowdDensityPerM2);
        if (zp.asetS) zp.marginS = *zp.asetS - zp.rsetSValue;
        zp.flowTimeSValue = flowTimeS(zp.occupants, z.totalExitWidthM);
        zp.requiredWidthM = requiredExitWidthM(zp.occupants, z.targetFlowS);
        zp.fireLoadMj = cableFireLoadMj(z.cableLengthM, z.cableKgPerM, z.jacket);
        zp.fireLoadDensityMjM2Value =
            fireLoadDensityMjM2(zp.fireLoadMj, z.floorAreaM2);
        zp.extinguishersRequiredCount = extinguishersRequired(z.floorAreaM2);
        zp.emergencyLux = emergencyLuxAt(z.emergencyIntensityCd,
                                         z.emergencyHeightM,
                                         z.emergencyOffsetM);
        zp.signViewingM = signViewingDistanceM(z.signLetterMm);
        zp.batteryH = batteryDurationH(z.batteryAh, z.batteryV,
                                       z.emergencyLoadW);

        if (zp.marginS && *zp.marginS < 0.0)
            addIssue(zp.issues, Severity::Error, "fire.asetRset",
                     "RSET exceeds smoke-filling ASET: occupants are "
                     "still escaping when the layer drops", z.id);
        else if (zp.marginS && *zp.marginS < 60.0)
            addIssue(zp.issues, Severity::Warning, "fire.thinMargin",
                     "ASET-RSET margin under 60 s planning allowance", z.id);
        if (z.exitCount < zp.exitsRequiredCount)
            addIssue(zp.issues, Severity::Error, "fire.exitCount",
                     "fewer exits than occupant load requires", z.id);
        if (!zp.flowTimeSValue)
            addIssue(zp.issues, Severity::Error, "fire.noFlow",
                     "total exit width passes nobody (boundary layer)", z.id);
        else if (*zp.flowTimeSValue > z.targetFlowS)
            addIssue(zp.issues, Severity::Warning, "fire.flowSlow",
                     "exit flow time exceeds target; widen exits", z.id);
        if (z.travelDistanceM > z.maxTravelM)
            addIssue(zp.issues, Severity::Error, "fire.travelLong",
                     "travel distance exceeds the supplied limit", z.id);
        if (z.crowdDensityPerM2 > 2.0)
            addIssue(zp.issues, Severity::Warning, "fire.crowdDense",
                     "route density above 2 persons/m2 slows escape", z.id);
        if (jacketSmokeFactor01(z.jacket) >= 0.7)
            addIssue(zp.issues, Severity::Warning, "fire.smokyCable",
                     "cable jacket has high smoke/toxicity advisory; "
                     "consider LSZH in escape routes", z.id);
        if (zp.fireLoadDensityMjM2Value > 100.0)
            addIssue(zp.issues, Severity::Warning, "fire.loadHigh",
                     "cable fire load density above 100 MJ/m2", z.id);
        if (z.extinguishersInstalled < zp.extinguishersRequiredCount)
            addIssue(zp.issues, Severity::Warning, "fire.extinguisherShort",
                     "fewer extinguishers than coverage/travel needs", z.id);
        if (zp.emergencyLux < z.minEmergencyLux)
            addIssue(zp.issues, Severity::Error, "fire.emergencyDim",
                     "emergency illuminance below the supplied floor "
                     "at the worst point", z.id);
        if (zp.signViewingM < z.signDistanceM)
            addIssue(zp.issues, Severity::Warning, "fire.signSmall",
                     "exit sign letter height too small for its "
                     "viewing distance", z.id);
        if (zp.batteryH < z.requiredBatteryH)
            addIssue(zp.issues, Severity::Error, "fire.batteryShort",
                     "emergency battery duration below requirement", z.id);

        plan.totalOccupants += zp.occupants;
        plan.totalFireLoadMj += zp.fireLoadMj;
        if (zp.marginS && (first || *zp.marginS < plan.worstMarginS)) {
            plan.worstMarginS = *zp.marginS;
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

std::string egressCsv(const EgressPlan& plan) {
    std::ostringstream out;
    out << "zone,ok,occupants,exitsRequired,asetS,rsetS,marginS,flowTimeS,"
           "requiredWidthM,fireLoadMj,fireLoadDensityMjM2,"
           "extinguishersRequired,emergencyLux,signViewingM,batteryH\n";
    for (const auto& z : plan.zones) {
        out << csvField(z.id) << ',' << (z.ok ? 1 : 0) << ','
            << num(z.occupants) << ',' << z.exitsRequiredCount << ','
            << (z.asetS ? num(*z.asetS) : "") << ',' << num(z.rsetSValue)
            << ',' << (z.marginS ? num(*z.marginS) : "") << ','
            << (z.flowTimeSValue ? num(*z.flowTimeSValue) : "") << ','
            << (z.requiredWidthM ? num(*z.requiredWidthM) : "") << ','
            << num(z.fireLoadMj) << ',' << num(z.fireLoadDensityMjM2Value)
            << ',' << z.extinguishersRequiredCount << ','
            << num(z.emergencyLux) << ',' << num(z.signViewingM) << ','
            << num(z.batteryH) << '\n';
    }
    return out.str();
}
std::string egressJson(const EgressPlan& plan) {
    std::ostringstream out;
    out << "{\"ok\":" << (plan.ok ? "true" : "false")
        << ",\"worstZoneId\":\"" << jsonEscape(plan.worstZoneId)
        << "\",\"worstMarginS\":" << num(plan.worstMarginS)
        << ",\"totalOccupants\":" << num(plan.totalOccupants)
        << ",\"totalFireLoadMj\":" << num(plan.totalFireLoadMj)
        << ",\"zones\":[";
    bool first = true;
    for (const auto& z : plan.zones) {
        if (!first) out << ',';
        first = false;
        out << "{\"id\":\"" << jsonEscape(z.id)
            << "\",\"occupants\":" << num(z.occupants)
            << ",\"rsetS\":" << num(z.rsetSValue) << ",\"marginS\":"
            << (z.marginS ? num(*z.marginS) : "null")
            << ",\"batteryH\":" << num(z.batteryH) << '}';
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
std::string egressReportText(const EgressPlan& plan) {
    std::ostringstream out;
    out << "LUMEN led16 fire & egress plan (demo, planning only -- not a "
           "fire-engineering certification)\n";
    for (const auto& z : plan.zones) {
        out << z.id << ": occupants " << num(z.occupants) << ", ASET "
            << (z.asetS ? num(*z.asetS) : std::string("n/a")) << " s, RSET "
            << num(z.rsetSValue) << " s, margin "
            << (z.marginS ? num(*z.marginS) : std::string("n/a"))
            << " s, battery " << num(z.batteryH) << " h\n";
    }
    out << "worst margin " << num(plan.worstMarginS) << " s in "
        << plan.worstZoneId << "; " << plan.issues.size() << " issue(s)\n";
    return out.str();
}
std::string explainEgressAI(const EgressPlan& plan) {
    std::ostringstream out;
    out << "Egress plan: " << plan.zones.size() << " zone(s), "
        << num(plan.totalOccupants) << " occupants, worst ASET-RSET margin "
        << num(plan.worstMarginS) << " s (" << plan.worstZoneId << "), "
        << countSeverity(plan.issues, Severity::Error) << " error(s), "
        << countSeverity(plan.issues, Severity::Warning)
        << " warning(s). Planning estimate only -- not a "
           "fire-engineering certification; a qualified fire engineer "
           "and the local fire code decide.";
    return out.str();
}

}  // namespace lumen::led16
