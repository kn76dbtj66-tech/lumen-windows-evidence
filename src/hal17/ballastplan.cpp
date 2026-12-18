// LUMEN hal17 ballast planning -- see ballastplan.hpp. Arithmetic
// only: no structure is erected, ballasted or certified here.
#include "lumen/hal17/ballastplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal17 {
namespace {

constexpr double kG = 9.80665;

bool finite(double v) { return std::isfinite(v); }
bool positive(double v) { return finite(v) && v > 0.0; }
bool nonNegative(double v) { return finite(v) && v >= 0.0; }

void addIssue(std::vector<hal2::Issue>& issues, hal2::Severity sev,
              const char* code, const std::string& message,
              const std::string& context = {}) {
    issues.push_back(hal2::Issue{sev, code, message, context});
}

std::string num(double v, const char* unit) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.1f %s", v, unit);
    return buf;
}

}  // namespace

double windPressurePa(double windMs) {
    if (!nonNegative(windMs)) return 0.0;
    return 0.613 * windMs * windMs;
}

double windForceN(double windMs, double sailAreaM2, double dragCoefficient) {
    if (!nonNegative(windMs) || !positive(sailAreaM2) ||
        !positive(dragCoefficient) || dragCoefficient > 3.0)
        return 0.0;
    return windPressurePa(windMs) * sailAreaM2 * dragCoefficient;
}

double overturningMomentNm(double forceN, double heightM) {
    if (!nonNegative(forceN) || !positive(heightM)) return 0.0;
    return forceN * heightM;
}

double restoringMomentNm(double massKg, double baseWidthM) {
    if (!nonNegative(massKg) || !positive(baseWidthM)) return 0.0;
    return massKg * kG * baseWidthM / 2.0;
}

double requiredBallastForOverturnKg(double overturningNm,
                                    double structureMassKg,
                                    double baseWidthM,
                                    double targetSafetyFactor) {
    if (!nonNegative(overturningNm) || !nonNegative(structureMassKg) ||
        !positive(baseWidthM) || !positive(targetSafetyFactor))
        return 0.0;
    const double totalNeeded =
        targetSafetyFactor * overturningNm / (kG * baseWidthM / 2.0);
    return std::max(0.0, totalNeeded - structureMassKg);
}

double requiredBallastForSlidingKg(double forceN, double frictionCoefficient,
                                   double structureMassKg,
                                   double targetSafetyFactor) {
    if (!nonNegative(forceN) || !positive(frictionCoefficient) ||
        frictionCoefficient > 2.0 || !nonNegative(structureMassKg) ||
        !positive(targetSafetyFactor))
        return 0.0;
    const double totalNeeded =
        targetSafetyFactor * forceN / (frictionCoefficient * kG);
    return std::max(0.0, totalNeeded - structureMassKg);
}

double groundPressureKPa(double massKg, double footprintM2) {
    if (!nonNegative(massKg) || !positive(footprintM2)) return 0.0;
    return massKg * kG / footprintM2 / 1000.0;
}

int ballastBlocksNeeded(double requiredKg, double blockKg) {
    if (!positive(requiredKg) || !positive(blockKg)) return 0;
    return static_cast<int>(std::ceil(requiredKg / blockKg - 1e-9));
}

const char* ballastVerdictName(BallastVerdict v) {
    switch (v) {
        case BallastVerdict::Stable: return "stable";
        case BallastVerdict::Tight: return "tight";
        case BallastVerdict::Unstable: return "unstable";
        case BallastVerdict::Unsafe: return "unsafe";
    }
    return "unknown";
}

bool BallastPlan::addItem(const BallastItem& item, std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (!hal2::isValidId(item.id)) return fail("invalid ballast item id");
    if (findItem(item.id)) return fail("duplicate ballast item id");
    if (!nonNegative(item.massKg)) return fail("invalid ballast mass");
    if (item.count < 1) return fail("invalid ballast count");
    items_.push_back(item);
    return true;
}

bool BallastPlan::removeItem(const std::string& id) {
    const auto it = std::remove_if(items_.begin(), items_.end(),
                                   [&](const BallastItem& i) { return i.id == id; });
    if (it == items_.end()) return false;
    items_.erase(it, items_.end());
    return true;
}

const BallastItem* BallastPlan::findItem(const std::string& id) const {
    for (const auto& i : items_)
        if (i.id == id) return &i;
    return nullptr;
}

BallastEvaluation BallastPlan::evaluate() const {
    BallastEvaluation ev;
    ev.items = static_cast<int>(items_.size());
    const StructureSpec& s = structure_;

    for (const auto& i : items_) {
        ev.ballastMassKg += i.massKg * i.count;
        if (i.massKg <= 0.0)
            addIssue(ev.issues, hal2::Severity::Error,
                     "ballast.mass-unknown",
                     "ballast block mass unknown: stability unproven", i.id);
        if (!i.secured)
            addIssue(ev.issues,
                     s.publicArea ? hal2::Severity::Error
                                  : hal2::Severity::Warning,
                     "ballast.unsecured",
                     "ballast not secured against walking/lifting", i.id);
    }
    ev.totalMassKg = s.structureMassKg + ev.ballastMassKg;

    if (s.structureMassKg <= 0.0)
        addIssue(ev.issues, hal2::Severity::Error,
                 "ballast.structure-mass-unknown",
                 "structure mass unknown: restoring moment unproven");
    if (s.sailAreaM2 <= 0.0)
        addIssue(ev.issues, hal2::Severity::Error, "ballast.sail-unknown",
                 "sail area unknown: wind force unproven");
    if (s.designWindMs <= 0.0)
        addIssue(ev.issues, hal2::Severity::Error, "ballast.wind-unknown",
                 "design wind speed unknown: no wind case planned");
    if (s.centreHeightM <= 0.0 || s.baseWidthM <= 0.0 ||
        s.footprintM2 <= 0.0)
        addIssue(ev.issues, hal2::Severity::Error,
                 "ballast.geometry-invalid",
                 "centre height, base width and footprint must be positive");
    if (s.frictionCoefficient <= 0.0)
        addIssue(ev.issues, hal2::Severity::Error,
                 "ballast.friction-unknown",
                 "base/ground friction unknown: sliding unchecked");
    else if (s.frictionCoefficient > 1.0)
        addIssue(ev.issues, hal2::Severity::Warning,
                 "ballast.friction-optimistic",
                 "friction coefficient above 1.0: check the figure");
    if (!finite(s.gustFactor) || s.gustFactor < 1.0 ||
        !positive(s.dragCoefficient) || s.dragCoefficient > 3.0 ||
        !positive(s.targetSafetyFactor))
        addIssue(ev.issues, hal2::Severity::Error, "ballast.figures-invalid",
                 "gust factor (>=1), drag (0,3] or target safety factor "
                 "invalid");
    if (s.designWindMs > 25.0)
        addIssue(ev.issues, hal2::Severity::Warning, "ballast.wind-high",
                 "design wind above 25 m/s: confirm the wind action plan "
                 "and lowering thresholds");

    ev.effectiveWindMs =
        (positive(s.designWindMs) && finite(s.gustFactor) && s.gustFactor >= 1.0)
            ? s.designWindMs * s.gustFactor
            : 0.0;
    ev.windPressurePa = windPressurePa(ev.effectiveWindMs);
    ev.windForceN = windForceN(ev.effectiveWindMs, s.sailAreaM2,
                               s.dragCoefficient);
    ev.overturningMomentNm = overturningMomentNm(ev.windForceN, s.centreHeightM);
    ev.restoringMomentNm = restoringMomentNm(ev.totalMassKg, s.baseWidthM);
    if (ev.overturningMomentNm > 0.0)
        ev.overturnSafetyFactor =
            ev.restoringMomentNm / ev.overturningMomentNm;
    if (ev.windForceN > 0.0 && positive(s.frictionCoefficient))
        ev.slidingSafetyFactor =
            s.frictionCoefficient * ev.totalMassKg * kG / ev.windForceN;
    ev.requiredBallastKg = std::max(
        requiredBallastForOverturnKg(ev.overturningMomentNm,
                                     s.structureMassKg, s.baseWidthM,
                                     s.targetSafetyFactor),
        requiredBallastForSlidingKg(ev.windForceN, s.frictionCoefficient,
                                    s.structureMassKg,
                                    s.targetSafetyFactor));
    ev.groundPressureKPa = groundPressureKPa(ev.totalMassKg, s.footprintM2);

    const bool windCaseKnown = ev.overturningMomentNm > 0.0;
    if (windCaseKnown && ev.overturnSafetyFactor < 1.0)
        addIssue(ev.issues, hal2::Severity::Error, "ballast.overturns",
                 "restoring moment below overturning moment (safety "
                 "factor " +
                     num(ev.overturnSafetyFactor, "") + "): it goes over");
    else if (windCaseKnown &&
             ev.overturnSafetyFactor < s.targetSafetyFactor)
        addIssue(ev.issues, hal2::Severity::Error, "ballast.overturn-low",
                 "overturn safety factor " +
                     num(ev.overturnSafetyFactor, "") + " below target " +
                     num(s.targetSafetyFactor, ""));
    if (windCaseKnown && positive(s.frictionCoefficient)) {
        if (ev.slidingSafetyFactor < 1.0)
            addIssue(ev.issues, hal2::Severity::Error, "ballast.slides",
                     "friction resistance below wind force: base slides");
        else if (ev.slidingSafetyFactor < s.targetSafetyFactor)
            addIssue(ev.issues, hal2::Severity::Error, "ballast.sliding-low",
                     "sliding safety factor below target");
    }
    if (windCaseKnown && ev.requiredBallastKg > ev.ballastMassKg + 1e-9)
        addIssue(ev.issues, hal2::Severity::Error, "ballast.short",
                 "ballast " + num(ev.ballastMassKg, "kg") + " short of "
                 "required " +
                     num(ev.requiredBallastKg, "kg"));
    if (items_.empty() && windCaseKnown && ev.requiredBallastKg > 0.0)
        addIssue(ev.issues, hal2::Severity::Warning, "ballast.none",
                 "no ballast items planned at all");

    if (s.maxGroundPressureKPa > 0.0 &&
        ev.groundPressureKPa > s.maxGroundPressureKPa)
        addIssue(ev.issues, hal2::Severity::Error,
                 "ballast.ground-pressure-over",
                 "ground pressure " + num(ev.groundPressureKPa, "kPa") +
                     " exceeds limit " +
                     num(s.maxGroundPressureKPa, "kPa"));
    else if (s.maxGroundPressureKPa <= 0.0 && ev.totalMassKg > 0.0)
        addIssue(ev.issues, hal2::Severity::Warning,
                 "ballast.ground-limit-unknown",
                 "ground bearing limit unknown: pressure unchecked");

    bool unsafe = false, unstable = false, hasWarning = false, hasError = false;
    for (const auto& i : ev.issues) {
        if (i.severity == hal2::Severity::Warning) hasWarning = true;
        if (i.severity == hal2::Severity::Error) hasError = true;
        if (i.code == "ballast.overturns" || i.code == "ballast.slides" ||
            i.code == "ballast.mass-unknown" ||
            i.code == "ballast.structure-mass-unknown" ||
            i.code == "ballast.sail-unknown" ||
            i.code == "ballast.wind-unknown" ||
            i.code == "ballast.geometry-invalid" ||
            i.code == "ballast.friction-unknown" ||
            i.code == "ballast.figures-invalid" ||
            i.code == "ballast.ground-pressure-over" ||
            (i.code == "ballast.unsecured" && s.publicArea))
            unsafe = true;
        if (i.code == "ballast.overturn-low" ||
            i.code == "ballast.sliding-low" || i.code == "ballast.short")
            unstable = true;
    }
    ev.verdict = unsafe ? BallastVerdict::Unsafe
                 : unstable ? BallastVerdict::Unstable
                 : (hasError || hasWarning) ? BallastVerdict::Tight
                                            : BallastVerdict::Stable;
    return ev;
}

BallastPlan BallastPlan::withExtraBallastKg(double extraKg) const {
    BallastPlan copy = *this;
    if (!positive(extraKg)) return copy;
    BallastItem extra;
    extra.id = "extra-ballast";
    int suffix = 1;
    while (copy.findItem(extra.id))
        extra.id = "extra-ballast-" + std::to_string(++suffix);
    extra.massKg = extraKg;
    extra.count = 1;
    extra.secured = true;
    copy.items_.push_back(extra);
    return copy;
}

BallastPlan BallastPlan::withBaseWidthM(double widthM) const {
    BallastPlan copy = *this;
    copy.structure_.baseWidthM = widthM;
    return copy;
}

BallastPlan BallastPlan::withSailAreaM2(double areaM2) const {
    BallastPlan copy = *this;
    copy.structure_.sailAreaM2 = areaM2;
    return copy;
}

BallastPlan BallastPlan::withDesignWindMs(double windMs) const {
    BallastPlan copy = *this;
    copy.structure_.designWindMs = windMs;
    return copy;
}

std::vector<hal2::Issue> BallastPlan::validate() const {
    return evaluate().issues;
}

std::string BallastPlan::summary() const {
    const BallastEvaluation ev = evaluate();
    char buf[384];
    std::snprintf(buf, sizeof(buf),
                  "ballast plan %s: %s, total %.0f kg (ballast %.0f of "
                  "%.0f kg required), overturn SF %.2f, sliding SF %.2f, "
                  "ground %.1f kPa, %zu issues",
                  structure_.id.empty() ? "(unnamed)" : structure_.id.c_str(),
                  ballastVerdictName(ev.verdict), ev.totalMassKg,
                  ev.ballastMassKg, ev.requiredBallastKg,
                  ev.overturnSafetyFactor, ev.slidingSafetyFactor,
                  ev.groundPressureKPa, ev.issues.size());
    return buf;
}

std::string BallastPlan::toCsv() const {
    std::string out = "item,mass_kg,count,secured\n";
    char buf[192];
    for (const auto& i : items_) {
        std::snprintf(buf, sizeof(buf), "%s,%.1f,%d,%d\n", i.id.c_str(),
                      i.massKg, i.count, i.secured ? 1 : 0);
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal17
