// LUMEN hal16 hoist/rigging planning -- see hoistplan.hpp.
// Arithmetic only: no hoist is driven and nothing is energised here.
#include "lumen/hal16/hoistplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal16 {
namespace {

bool finite(double v) { return std::isfinite(v); }
bool positive(double v) { return finite(v) && v > 0.0; }

void addIssue(std::vector<hal2::Issue>& issues, hal2::Severity sev,
              const char* code, const std::string& message,
              const std::string& context = {}) {
    issues.push_back(hal2::Issue{sev, code, message, context});
}

std::string num(double v, const char* unit) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.0f %s", v, unit);
    return buf;
}

}  // namespace

double bridleLegTensionKg(double totalKg, int legs, double angleDeg) {
    if (!positive(totalKg) || legs < 1 || !finite(angleDeg) ||
        angleDeg <= 0.0 || angleDeg > 90.0)
        return 0.0;
    const double s = std::sin(angleDeg * 3.141592653589793 / 180.0);
    if (s <= 0.0) return 0.0;
    return totalKg / (legs * s);
}

double hoistUtilization(double loadKg, double capacityKg) {
    if (!finite(loadKg) || loadKg < 0.0 || !positive(capacityKg)) return 0.0;
    return loadKg / capacityKg;
}

double deratedCapacityKg(double capacityKg, double derateFraction) {
    if (!positive(capacityKg) || !finite(derateFraction) ||
        derateFraction < 0.0 || derateFraction >= 0.9)
        return 0.0;
    return capacityKg * (1.0 - derateFraction);
}

int requiredHoists(double totalLoadKg, double capacityPerHoistKg,
                   double maxUtilization) {
    if (!positive(totalLoadKg) || !positive(capacityPerHoistKg) ||
        !finite(maxUtilization) || maxUtilization <= 0.0 || maxUtilization > 1.0)
        return 0;
    return std::max(1, static_cast<int>(std::ceil(
                           totalLoadKg / (capacityPerHoistKg * maxUtilization))));
}

double hoistDynamicLoadKg(double staticKg, double dynamicFactor) {
    if (!positive(staticKg)) return 0.0;
    if (!finite(dynamicFactor)) return staticKg;
    return staticKg * std::clamp(dynamicFactor, 1.0, 3.0);
}

double pointLoadKg(double payloadKg, double riggingKg, int points) {
    if (!positive(payloadKg) || !finite(riggingKg) || riggingKg < 0.0 ||
        points < 1)
        return 0.0;
    return (payloadKg + riggingKg) / points;
}

double twoPointLeftShareKg(double totalKg, double cgFromLeftM, double spanM) {
    if (!positive(totalKg) || !positive(spanM) || !finite(cgFromLeftM))
        return 0.0;
    const double cg = std::clamp(cgFromLeftM, 0.0, spanM);
    return totalKg * (1.0 - cg / spanM);
}

const char* hoistVerdictName(HoistVerdict v) {
    switch (v) {
        case HoistVerdict::Ready: return "ready";
        case HoistVerdict::Tight: return "tight";
        case HoistVerdict::Overloaded: return "overloaded";
        case HoistVerdict::Unsafe: return "unsafe";
    }
    return "unknown";
}

bool HoistPlan::addPoint(const HoistPoint& point, std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (!hal2::isValidId(point.id)) return fail("invalid point id");
    if (findPoint(point.id)) return fail("duplicate point id");
    if (!finite(point.capacityKg) || point.capacityKg < 0.0 ||
        !finite(point.assignedLoadKg) || point.assignedLoadKg < 0.0 ||
        !finite(point.derateFraction) || point.derateFraction < 0.0 ||
        point.derateFraction >= 0.9 || point.bridleLegs < 1 ||
        !finite(point.bridleAngleDeg) || point.bridleAngleDeg <= 0.0 ||
        point.bridleAngleDeg > 90.0 || !finite(point.slingCapacityKg) ||
        point.slingCapacityKg < 0.0)
        return fail("invalid point figures");
    points_.push_back(point);
    return true;
}

bool HoistPlan::removePoint(const std::string& id) {
    const auto it = std::remove_if(points_.begin(), points_.end(),
                                   [&](const HoistPoint& p) { return p.id == id; });
    if (it == points_.end()) return false;
    points_.erase(it, points_.end());
    return true;
}

const HoistPoint* HoistPlan::findPoint(const std::string& id) const {
    for (const auto& p : points_)
        if (p.id == id) return &p;
    return nullptr;
}

double HoistPlan::pointUtilization(const HoistPoint& point) const {
    const double cap = deratedCapacityKg(point.capacityKg, point.derateFraction);
    if (cap <= 0.0) return 0.0;
    return hoistUtilization(
        hoistDynamicLoadKg(point.assignedLoadKg, rig_.dynamicFactor), cap);
}

HoistEvaluation HoistPlan::evaluate() const {
    HoistEvaluation ev;
    ev.points = static_cast<int>(points_.size());
    const double maxUtil = finite(rig_.maxUtilization) &&
                                   rig_.maxUtilization > 0.0 &&
                                   rig_.maxUtilization <= 1.0
                               ? rig_.maxUtilization
                               : 0.80;
    const bool payloadKnown = positive(rig_.payloadKg);
    if (payloadKnown) {
        ev.totalStaticKg = rig_.payloadKg + std::max(0.0, rig_.riggingKg);
        ev.totalDynamicKg = hoistDynamicLoadKg(ev.totalStaticKg, rig_.dynamicFactor);
    } else {
        addIssue(ev.issues, hal2::Severity::Error, "rig.payload-unknown",
                 "payload unknown: no rigging plan can pass without it");
    }
    if (points_.empty())
        addIssue(ev.issues, hal2::Severity::Error, "rig.no-points",
                 "no hoist points planned");

    double largestDerated = 0.0;
    double smallestDerated = 0.0;
    for (const auto& p : points_) {
        ev.totalAssignedKg += p.assignedLoadKg;
        const double cap = deratedCapacityKg(p.capacityKg, p.derateFraction);
        ev.totalDeratedCapacityKg += cap;
        largestDerated = std::max(largestDerated, cap);
        if (cap > 0.0)
            smallestDerated = smallestDerated == 0.0
                                  ? cap
                                  : std::min(smallestDerated, cap);

        if (p.capacityKg <= 0.0) {
            addIssue(ev.issues, hal2::Severity::Error, "hoist.capacity-unknown",
                     "hoist capacity unknown for point carrying " +
                         num(p.assignedLoadKg, "kg"),
                     p.id);
        } else {
            const double util = pointUtilization(p);
            if (util > ev.worstUtilization) {
                ev.worstUtilization = util;
                ev.worstPointId = p.id;
            }
            if (util > 1.0) {
                addIssue(ev.issues, hal2::Severity::Error, "hoist.overload",
                         "dynamic load exceeds derated capacity (" +
                             num(util * 100.0, "%") + " utilised)",
                         p.id);
            } else if (util > maxUtil) {
                addIssue(ev.issues, hal2::Severity::Warning,
                         "hoist.high-utilization",
                         "utilisation " + num(util * 100.0, "%") +
                             " above planning target",
                         p.id);
            }
        }
        if (p.derateFraction > 0.25)
            addIssue(ev.issues, hal2::Severity::Warning, "hoist.derate-high",
                     "derate above 25%: confirm the hoist is fit for the point",
                     p.id);

        if (p.bridleLegs >= 2) {
            const double tension = bridleLegTensionKg(
                hoistDynamicLoadKg(p.assignedLoadKg, rig_.dynamicFactor),
                p.bridleLegs, p.bridleAngleDeg);
            ev.worstLegTensionKg = std::max(ev.worstLegTensionKg, tension);
            if (p.bridleAngleDeg < 15.0) {
                addIssue(ev.issues, hal2::Severity::Error,
                         "hoist.bridle-angle-critical",
                         "bridle angle under 15 deg: leg tension explodes",
                         p.id);
            } else if (p.bridleAngleDeg < rig_.minBridleAngleDeg) {
                addIssue(ev.issues, hal2::Severity::Warning,
                         "hoist.bridle-angle-low",
                         "bridle angle below planning minimum", p.id);
            }
            if (p.slingCapacityKg <= 0.0) {
                addIssue(ev.issues, hal2::Severity::Warning,
                         "hoist.sling-rating-unknown",
                         "sling leg rating unknown: tension " +
                             num(tension, "kg") + " unchecked",
                         p.id);
            } else if (tension > p.slingCapacityKg) {
                addIssue(ev.issues, hal2::Severity::Error,
                         "hoist.bridle-tension-overload",
                         "bridle leg tension " + num(tension, "kg") +
                             " exceeds sling rating " +
                             num(p.slingCapacityKg, "kg"),
                         p.id);
            }
        }
        if (p.critical && p.assignedLoadKg > 0.0 && p.capacityKg <= 0.0)
            addIssue(ev.issues, hal2::Severity::Error, "hoist.critical-unrated",
                     "critical point has no rated hoist", p.id);
    }

    if (payloadKnown && !points_.empty()) {
        if (ev.totalDeratedCapacityKg < ev.totalDynamicKg)
            addIssue(ev.issues, hal2::Severity::Error, "rig.capacity-short",
                     "total derated capacity " +
                         num(ev.totalDeratedCapacityKg, "kg") +
                         " below dynamic load " + num(ev.totalDynamicKg, "kg"));
        const double assignedFrac = ev.totalAssignedKg / ev.totalStaticKg;
        if (assignedFrac < 0.95) {
            addIssue(ev.issues, hal2::Severity::Error, "rig.load-unassigned",
                     "assigned loads cover only " +
                         num(assignedFrac * 100.0, "%") + " of the static load");
        } else if (std::fabs(assignedFrac - 1.0) > 0.05) {
            addIssue(ev.issues, hal2::Severity::Warning, "rig.load-mismatch",
                     "assigned loads differ from static load by over 5%");
        }
        if (rig_.redundancyRequired &&
            ev.totalDeratedCapacityKg - largestDerated < ev.totalDynamicKg)
            addIssue(ev.issues, hal2::Severity::Error, "rig.redundancy-short",
                     "losing the largest point leaves capacity below the "
                     "dynamic load");
        if (smallestDerated > 0.0)
            ev.requiredHoistsAtWorstCapacity =
                requiredHoists(ev.totalDynamicKg, smallestDerated, maxUtil);
    }

    // Verdict: worst finding wins; unknowns on a loaded rig are unsafe.
    bool hasError = false, hasWarning = false, unsafe = false, overloaded = false;
    for (const auto& i : ev.issues) {
        if (i.severity == hal2::Severity::Error) hasError = true;
        if (i.severity == hal2::Severity::Warning) hasWarning = true;
        if (i.code == "rig.payload-unknown" || i.code == "rig.no-points" ||
            i.code == "hoist.capacity-unknown" ||
            i.code == "hoist.bridle-angle-critical" ||
            i.code == "hoist.bridle-tension-overload" ||
            i.code == "hoist.critical-unrated" ||
            i.code == "rig.capacity-short" || i.code == "rig.redundancy-short")
            unsafe = true;
        if (i.code == "hoist.overload" || i.code == "rig.load-unassigned")
            overloaded = true;
    }
    ev.verdict = unsafe      ? HoistVerdict::Unsafe
                 : overloaded ? HoistVerdict::Overloaded
                 : (hasError || hasWarning) ? HoistVerdict::Tight
                                            : HoistVerdict::Ready;
    return ev;
}

HoistPlan HoistPlan::withExtraPoint(double capacityKg) const {
    HoistPlan copy = *this;
    HoistPoint extra;
    extra.id = "extra-" + std::to_string(copy.points_.size() + 1);
    while (copy.findPoint(extra.id)) extra.id += "x";
    extra.capacityKg = capacityKg;
    copy.addPoint(extra);
    return copy;
}

HoistPlan HoistPlan::withPayloadKg(double payloadKg) const {
    HoistPlan copy = *this;
    copy.rig_.payloadKg = payloadKg;
    return copy;
}

HoistPlan HoistPlan::withMinBridleAngle(double angleDeg) const {
    HoistPlan copy = *this;
    for (auto& p : copy.points_)
        if (p.bridleLegs >= 2) p.bridleAngleDeg = std::max(p.bridleAngleDeg, angleDeg);
    return copy;
}

HoistPlan HoistPlan::withoutPoint(const std::string& id) const {
    HoistPlan copy = *this;
    copy.removePoint(id);
    return copy;
}

std::vector<hal2::Issue> HoistPlan::validate() const { return evaluate().issues; }

std::string HoistPlan::summary() const {
    const HoistEvaluation ev = evaluate();
    char buf[320];
    std::snprintf(buf, sizeof(buf),
                  "hoist plan %s: %s, %d points, static %.0f kg, dynamic %.0f kg, "
                  "derated capacity %.0f kg, worst utilisation %.0f%% (%s), "
                  "%zu issues",
                  rig_.id.empty() ? "(unnamed)" : rig_.id.c_str(),
                  hoistVerdictName(ev.verdict), ev.points, ev.totalStaticKg,
                  ev.totalDynamicKg, ev.totalDeratedCapacityKg,
                  ev.worstUtilization * 100.0,
                  ev.worstPointId.empty() ? "-" : ev.worstPointId.c_str(),
                  ev.issues.size());
    return buf;
}

std::string HoistPlan::toCsv() const {
    std::string out =
        "point,capacity_kg,assigned_kg,derate,bridle_legs,angle_deg,"
        "utilization_pct,critical\n";
    char buf[256];
    for (const auto& p : points_) {
        std::snprintf(buf, sizeof(buf), "%s,%.0f,%.0f,%.2f,%d,%.0f,%.1f,%d\n",
                      p.id.c_str(), p.capacityKg, p.assignedLoadKg,
                      p.derateFraction, p.bridleLegs, p.bridleAngleDeg,
                      pointUtilization(p) * 100.0, p.critical ? 1 : 0);
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal16
