// LUMEN hal17 span planning -- see spanplan.hpp. Arithmetic only:
// no span is rigged or tensioned here.
#include "lumen/hal17/spanplan.hpp"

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

double spanCableMassKg(double lengthM, double kgPerM, int cableCount) {
    if (!positive(lengthM) || !positive(kgPerM) || cableCount < 1) return 0.0;
    return lengthM * kgPerM * cableCount;
}

double spanWeightNPerM(double kgPerM, int cableCount) {
    if (!positive(kgPerM) || cableCount < 1) return 0.0;
    return kgPerM * cableCount * kG;
}

double effectiveLoadNPerM(double weightNPerM, double windNPerM) {
    if (!positive(weightNPerM) || !nonNegative(windNPerM)) return 0.0;
    return std::sqrt(weightNPerM * weightNPerM + windNPerM * windNPerM);
}

double spanTensionN(double loadNPerM, double lengthM, double sagM) {
    if (!positive(loadNPerM) || !positive(lengthM) || !positive(sagM))
        return 0.0;
    return loadNPerM * lengthM * lengthM / (8.0 * sagM);
}

double sagForTensionM(double loadNPerM, double lengthM, double tensionN) {
    if (!positive(loadNPerM) || !positive(lengthM) || !positive(tensionN))
        return 0.0;
    return loadNPerM * lengthM * lengthM / (8.0 * tensionN);
}

double sagRatio(double sagM, double lengthM) {
    if (!nonNegative(sagM) || !positive(lengthM)) return 0.0;
    return sagM / lengthM;
}

double midspanHeightM(double attachHeightM, double sagM) {
    if (!positive(attachHeightM) || !nonNegative(sagM)) return 0.0;
    return std::max(0.0, attachHeightM - sagM);
}

double supportResultantN(double tensionN, double loadNPerM, double lengthM) {
    if (!nonNegative(tensionN) || !positive(loadNPerM) || !positive(lengthM))
        return 0.0;
    const double vertical = loadNPerM * lengthM / 2.0;
    return std::sqrt(tensionN * tensionN + vertical * vertical);
}

double maxSpanForTensionM(double loadNPerM, double ratio,
                          double tensionRatingN) {
    if (!positive(loadNPerM) || !positive(ratio) || ratio >= 1.0 ||
        !positive(tensionRatingN))
        return 0.0;
    return 8.0 * ratio * tensionRatingN / loadNPerM;
}

const char* spanVerdictName(SpanVerdict v) {
    switch (v) {
        case SpanVerdict::Ready: return "ready";
        case SpanVerdict::Tight: return "tight";
        case SpanVerdict::Overloaded: return "overloaded";
        case SpanVerdict::Unsafe: return "unsafe";
    }
    return "unknown";
}

bool SpanPlan::addRun(const SpanRun& run, std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (!hal2::isValidId(run.id)) return fail("invalid span run id");
    if (findRun(run.id)) return fail("duplicate span run id");
    if (!nonNegative(run.lengthM) || !nonNegative(run.cableKgPerM) ||
        !nonNegative(run.attachHeightM) || !nonNegative(run.sagM) ||
        !nonNegative(run.tensionRatingN) ||
        !nonNegative(run.requiredClearanceM) || !nonNegative(run.windNPerM))
        return fail("invalid span figures");
    if (run.cableCount < 1) return fail("invalid cable count");
    runs_.push_back(run);
    return true;
}

bool SpanPlan::removeRun(const std::string& id) {
    const auto it = std::remove_if(runs_.begin(), runs_.end(),
                                   [&](const SpanRun& r) { return r.id == id; });
    if (it == runs_.end()) return false;
    runs_.erase(it, runs_.end());
    return true;
}

const SpanRun* SpanPlan::findRun(const std::string& id) const {
    for (const auto& r : runs_)
        if (r.id == id) return &r;
    return nullptr;
}

SpanEvaluation SpanPlan::evaluate() const {
    SpanEvaluation ev;
    ev.runs = static_cast<int>(runs_.size());

    if (runs_.empty())
        addIssue(ev.issues, hal2::Severity::Error, "span.no-runs",
                 "no cable spans planned");
    if (!positive(spec_.maxSagRatio) || spec_.maxSagRatio >= 1.0 ||
        !positive(spec_.allowableTensionFraction) ||
        spec_.allowableTensionFraction > 1.0)
        addIssue(ev.issues, hal2::Severity::Error, "span.figures-invalid",
                 "max sag ratio or allowable tension fraction invalid");

    bool firstClearance = true;
    for (const auto& r : runs_) {
        ev.totalCableMassKg +=
            spanCableMassKg(r.lengthM, r.cableKgPerM, r.cableCount);
        if (r.lengthM <= 0.0)
            addIssue(ev.issues, hal2::Severity::Error, "span.length-unknown",
                     "span length unknown: tension unproven", r.id);
        if (r.cableKgPerM <= 0.0)
            addIssue(ev.issues, hal2::Severity::Error,
                     "span.cable-mass-unknown",
                     "cable mass per metre unknown: load unproven", r.id);
        if (r.attachHeightM <= 0.0)
            addIssue(ev.issues, hal2::Severity::Error,
                     "span.attach-unknown",
                     "attach height unknown: clearance unproven", r.id);
        if (r.sagM <= 0.0)
            addIssue(ev.issues, hal2::Severity::Error, "span.sag-unknown",
                     "sag unknown or bar-tight: tension unbounded", r.id);
        else if (r.attachHeightM > 0.0 && r.sagM >= r.attachHeightM)
            addIssue(ev.issues, hal2::Severity::Error, "span.sag-to-ground",
                     "sag reaches the ground", r.id);
        if (r.tensionRatingN <= 0.0)
            addIssue(ev.issues, hal2::Severity::Error,
                     "span.rating-unknown",
                     "tension rating of weakest element unknown", r.id);

        const double load = effectiveLoadNPerM(
            spanWeightNPerM(r.cableKgPerM, r.cableCount), r.windNPerM);
        const double tension = spanTensionN(load, r.lengthM, r.sagM);
        ev.maxTensionN = std::max(ev.maxTensionN, tension);
        const double ratio = sagRatio(r.sagM, r.lengthM);
        ev.worstSagRatio = std::max(ev.worstSagRatio, ratio);
        if (positive(spec_.maxSagRatio) && ratio > spec_.maxSagRatio)
            addIssue(ev.issues, hal2::Severity::Warning, "span.sag-excessive",
                     "sag ratio above planning ceiling: check clearance "
                     "and swing",
                     r.id);

        if (r.tensionRatingN > 0.0 && tension > 0.0) {
            const double util = tension / r.tensionRatingN;
            ev.worstTensionUtilization =
                std::max(ev.worstTensionUtilization, util);
            if (util > 1.0)
                addIssue(ev.issues, hal2::Severity::Error,
                         "span.tension-overload",
                         "tension " + num(tension, "N") + " exceeds rating " +
                             num(r.tensionRatingN, "N"),
                         r.id);
            else if (positive(spec_.allowableTensionFraction) &&
                     util > spec_.allowableTensionFraction)
                addIssue(ev.issues, hal2::Severity::Error,
                         "span.tension-high",
                         "tension above allowable fraction of rating: "
                         "add sag or a stronger element",
                         r.id);
        }

        const double clearance = midspanHeightM(r.attachHeightM, r.sagM);
        if (r.attachHeightM > 0.0) {
            ev.lowestClearanceM = firstClearance
                                      ? clearance
                                      : std::min(ev.lowestClearanceM, clearance);
            firstClearance = false;
        }
        if (r.requiredClearanceM <= 0.0) {
            if (r.attachHeightM > 0.0)
                addIssue(ev.issues, hal2::Severity::Warning,
                         "span.clearance-unstated",
                         "required clearance unstated: mid-span height "
                         "judged against nothing",
                         r.id);
        } else if (r.attachHeightM > 0.0 && clearance < r.requiredClearanceM) {
            addIssue(ev.issues, hal2::Severity::Error, "span.clearance-low",
                     "mid-span height " + num(clearance, "m") +
                         " below required clearance " +
                         num(r.requiredClearanceM, "m"),
                     r.id);
        }
        if (r.critical && !r.safetyBond)
            addIssue(ev.issues, hal2::Severity::Warning,
                     "span.no-safety-bond",
                     "critical span without secondary retention", r.id);
    }

    bool unsafe = false, overloaded = false, hasWarning = false,
         hasError = false;
    for (const auto& i : ev.issues) {
        if (i.severity == hal2::Severity::Warning) hasWarning = true;
        if (i.severity == hal2::Severity::Error) hasError = true;
        if (i.code == "span.tension-overload" ||
            i.code == "span.clearance-low" || i.code == "span.sag-to-ground" ||
            i.code == "span.length-unknown" ||
            i.code == "span.cable-mass-unknown" ||
            i.code == "span.attach-unknown" || i.code == "span.sag-unknown" ||
            i.code == "span.rating-unknown" || i.code == "span.no-runs" ||
            i.code == "span.figures-invalid")
            unsafe = true;
        if (i.code == "span.tension-high") overloaded = true;
    }
    ev.verdict = unsafe ? SpanVerdict::Unsafe
                 : overloaded ? SpanVerdict::Overloaded
                 : (hasError || hasWarning) ? SpanVerdict::Tight
                                            : SpanVerdict::Ready;
    return ev;
}

SpanPlan SpanPlan::withSagForRun(const std::string& id, double sagM) const {
    SpanPlan copy = *this;
    for (auto& r : copy.runs_)
        if (r.id == id) r.sagM = sagM;
    return copy;
}

SpanPlan SpanPlan::withSafetyBonds() const {
    SpanPlan copy = *this;
    for (auto& r : copy.runs_) r.safetyBond = true;
    return copy;
}

SpanPlan SpanPlan::withoutRun(const std::string& id) const {
    SpanPlan copy = *this;
    copy.removeRun(id);
    return copy;
}

SpanPlan SpanPlan::withAllowableTensionFraction(double f) const {
    SpanPlan copy = *this;
    copy.spec_.allowableTensionFraction = f;
    return copy;
}

std::vector<hal2::Issue> SpanPlan::validate() const {
    return evaluate().issues;
}

std::string SpanPlan::summary() const {
    const SpanEvaluation ev = evaluate();
    char buf[384];
    std::snprintf(buf, sizeof(buf),
                  "span plan %s: %s, %d runs, cable %.1f kg, max tension "
                  "%.0f N (%.0f%% of rating), lowest clearance %.1f m, "
                  "%zu issues",
                  spec_.id.empty() ? "(unnamed)" : spec_.id.c_str(),
                  spanVerdictName(ev.verdict), ev.runs, ev.totalCableMassKg,
                  ev.maxTensionN, ev.worstTensionUtilization * 100.0,
                  ev.lowestClearanceM, ev.issues.size());
    return buf;
}

std::string SpanPlan::toCsv() const {
    std::string out =
        "run,length_m,kg_per_m,cables,attach_m,sag_m,rating_n,critical,"
        "safety_bond\n";
    char buf[256];
    for (const auto& r : runs_) {
        std::snprintf(buf, sizeof(buf), "%s,%.1f,%.2f,%d,%.1f,%.2f,%.0f,%d,%d\n",
                      r.id.c_str(), r.lengthM, r.cableKgPerM, r.cableCount,
                      r.attachHeightM, r.sagM, r.tensionRatingN,
                      r.critical ? 1 : 0, r.safetyBond ? 1 : 0);
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal17
