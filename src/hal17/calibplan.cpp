// LUMEN hal17 calibration planning -- see calibplan.hpp.
// Arithmetic only: no instrument is calibrated or measured here.
#include "lumen/hal17/calibplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal17 {
namespace {

bool finite(double v) { return std::isfinite(v); }
bool positive(double v) { return finite(v) && v > 0.0; }
bool nonNegative(double v) { return finite(v) && v >= 0.0; }

void addIssue(std::vector<hal2::Issue>& issues, hal2::Severity sev,
              const char* code, const std::string& message,
              const std::string& context = {}) {
    issues.push_back(hal2::Issue{sev, code, message, context});
}

std::string csvSafe(std::string s) {
    std::replace(s.begin(), s.end(), ',', ';');
    std::replace(s.begin(), s.end(), '\n', ' ');
    return s;
}

}  // namespace

double rssUncertainty(double a, double b, double c) {
    if (!nonNegative(a) || !nonNegative(b) || !nonNegative(c)) return 0.0;
    return std::sqrt(a * a + b * b + c * c);
}

double expandedUncertainty(double standardU, double coverageFactor) {
    if (!nonNegative(standardU) || !positive(coverageFactor)) return 0.0;
    return standardU * coverageFactor;
}

int daysUntilDue(int lastCalDay, int intervalDays, int todayDay) {
    if (intervalDays <= 0) return 0;
    return lastCalDay + intervalDays - todayDay;
}

double driftPerDay(double previousError, double currentError,
                   int daysBetween) {
    if (!finite(previousError) || !finite(currentError) || daysBetween <= 0)
        return 0.0;
    return (currentError - previousError) / daysBetween;
}

double projectedError(double currentError, double perDay, int daysAhead) {
    if (!finite(currentError) || !finite(perDay) || daysAhead < 0) return 0.0;
    return currentError + perDay * daysAhead;
}

double guardBandMargin(double measured, double limit, double expandedU,
                       bool upperLimit) {
    if (!finite(measured) || !finite(limit) || !nonNegative(expandedU))
        return 0.0;
    return upperLimit ? (limit - measured - expandedU)
                      : (measured - limit - expandedU);
}

bool guardBandedPass(double measured, double limit, double expandedU,
                     bool upperLimit) {
    if (!finite(measured) || !finite(limit) || !nonNegative(expandedU))
        return false;
    // Epsilon so an exactly-at-the-bound reading passes despite
    // binary floating-point representation error.
    const double eps = 1e-9 * std::max(1.0, std::fabs(limit));
    return guardBandMargin(measured, limit, expandedU, upperLimit) >= -eps;
}

const char* calibVerdictName(CalibVerdict v) {
    switch (v) {
        case CalibVerdict::Ready: return "ready";
        case CalibVerdict::Tight: return "tight";
        case CalibVerdict::Overdue: return "overdue";
        case CalibVerdict::Critical: return "critical";
    }
    return "unknown";
}

bool CalibPlan::addInstrument(const Instrument& inst, std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (!hal2::isValidId(inst.id)) return fail("invalid instrument id");
    if (findInstrument(inst.id)) return fail("duplicate instrument id");
    if (inst.intervalDays < 0) return fail("invalid calibration interval");
    if (!nonNegative(inst.standardUncertainty) ||
        !nonNegative(inst.resolution) || !finite(inst.driftError) ||
        !nonNegative(inst.tolerance))
        return fail("invalid instrument figures");
    instruments_.push_back(inst);
    return true;
}

bool CalibPlan::removeInstrument(const std::string& id) {
    const auto it = std::remove_if(
        instruments_.begin(), instruments_.end(),
        [&](const Instrument& i) { return i.id == id; });
    if (it == instruments_.end()) return false;
    instruments_.erase(it, instruments_.end());
    return true;
}

const Instrument* CalibPlan::findInstrument(const std::string& id) const {
    for (const auto& i : instruments_)
        if (i.id == id) return &i;
    return nullptr;
}

CalibEvaluation CalibPlan::evaluate() const {
    CalibEvaluation ev;
    ev.instruments = static_cast<int>(instruments_.size());

    if (instruments_.empty())
        addIssue(ev.issues, hal2::Severity::Error, "calib.no-instruments",
                 "no test instruments planned");
    if (!positive(spec_.coverageFactor) || spec_.dueSoonDays < 0)
        addIssue(ev.issues, hal2::Severity::Error, "calib.figures-invalid",
                 "coverage factor or due-soon horizon invalid");

    bool firstDated = true;
    for (const auto& inst : instruments_) {
        const double expanded = expandedUncertainty(
            inst.standardUncertainty, spec_.coverageFactor);
        ev.maxExpandedUncertainty =
            std::max(ev.maxExpandedUncertainty, expanded);

        if (!inst.hasCalRecord)
            addIssue(ev.issues, hal2::Severity::Error, "calib.no-record",
                     "no calibration record: readings unproven", inst.id);
        if (inst.intervalDays <= 0)
            addIssue(ev.issues, hal2::Severity::Error,
                     "calib.interval-unknown",
                     "calibration interval unknown: due date unproven",
                     inst.id);
        if (inst.standardUncertainty <= 0.0)
            addIssue(ev.issues, hal2::Severity::Error,
                     "calib.uncertainty-unknown",
                     "standard uncertainty unknown: guard band impossible",
                     inst.id);
        if (inst.tolerance <= 0.0)
            addIssue(ev.issues, hal2::Severity::Warning,
                     "calib.tolerance-unknown",
                     "tolerance unknown: drift judged against nothing",
                     inst.id);
        if (inst.certificateId.empty())
            addIssue(ev.issues,
                     inst.critical ? hal2::Severity::Error
                                   : hal2::Severity::Warning,
                     "calib.certificate-missing",
                     "no calibration certificate on file", inst.id);
        if (inst.critical && !inst.hasBackup)
            addIssue(ev.issues, hal2::Severity::Warning,
                     "calib.critical-no-backup",
                     "critical instrument with no calibrated backup",
                     inst.id);
        if (inst.resolution > 0.0 && expanded > 0.0 &&
            inst.resolution > expanded)
            addIssue(ev.issues, hal2::Severity::Warning,
                     "calib.resolution-coarse",
                     "display resolution coarser than expanded "
                     "uncertainty: readings cannot show the margin",
                     inst.id);

        if (inst.hasCalRecord && inst.intervalDays > 0) {
            const int due = daysUntilDue(inst.lastCalDay, inst.intervalDays,
                                         spec_.todayDay);
            ev.worstDaysUntilDue =
                firstDated ? due : std::min(ev.worstDaysUntilDue, due);
            firstDated = false;
            if (due < 0) {
                ++ev.overdueCount;
                addIssue(ev.issues, hal2::Severity::Error, "calib.overdue",
                         "calibration overdue by " +
                             std::to_string(-due) + " days",
                         inst.id);
            } else if (due <= spec_.dueSoonDays) {
                ++ev.dueSoonCount;
                addIssue(ev.issues, hal2::Severity::Warning,
                         "calib.due-soon",
                         "calibration due in " + std::to_string(due) +
                             " days",
                         inst.id);
            }
        }

        if (inst.tolerance > 0.0) {
            const double worstCase = std::fabs(inst.driftError) + expanded;
            if (worstCase > inst.tolerance + 1e-9)
                addIssue(ev.issues, hal2::Severity::Error,
                         "calib.out-of-tolerance",
                         "drift plus expanded uncertainty exceeds "
                         "tolerance",
                         inst.id);
            else if (worstCase > 0.8 * inst.tolerance)
                addIssue(ev.issues, hal2::Severity::Warning,
                         "calib.tolerance-tight",
                         "drift plus uncertainty within 20% of tolerance",
                         inst.id);
        }
    }

    bool critical = false, overdue = false, hasWarning = false,
         hasError = false;
    for (const auto& i : ev.issues) {
        if (i.severity == hal2::Severity::Warning) hasWarning = true;
        if (i.severity == hal2::Severity::Error) hasError = true;
        const Instrument* inst = findInstrument(i.context);
        const bool instCritical = inst != nullptr && inst->critical;
        if (i.code == "calib.no-instruments" ||
            i.code == "calib.figures-invalid" ||
            (instCritical &&
             (i.code == "calib.no-record" || i.code == "calib.overdue" ||
              i.code == "calib.uncertainty-unknown" ||
              i.code == "calib.out-of-tolerance" ||
              i.code == "calib.certificate-missing")))
            critical = true;
        if (i.code == "calib.overdue" || i.code == "calib.no-record" ||
            i.code == "calib.interval-unknown" ||
            i.code == "calib.out-of-tolerance")
            overdue = true;
    }
    ev.verdict = critical ? CalibVerdict::Critical
                 : overdue ? CalibVerdict::Overdue
                 : (hasError || hasWarning) ? CalibVerdict::Tight
                                            : CalibVerdict::Ready;
    return ev;
}

CalibPlan CalibPlan::recalibrated(const std::string& id) const {
    CalibPlan copy = *this;
    for (auto& inst : copy.instruments_) {
        if (inst.id == id) {
            inst.hasCalRecord = true;
            inst.lastCalDay = spec_.todayDay;
            inst.driftError = 0.0;
        }
    }
    return copy;
}

CalibPlan CalibPlan::recalibrateOverdue() const {
    CalibPlan copy = *this;
    for (auto& inst : copy.instruments_) {
        const bool overdue =
            !inst.hasCalRecord ||
            (inst.intervalDays > 0 &&
             daysUntilDue(inst.lastCalDay, inst.intervalDays,
                          spec_.todayDay) < 0);
        if (overdue) {
            inst.hasCalRecord = true;
            inst.lastCalDay = spec_.todayDay;
            inst.driftError = 0.0;
        }
    }
    return copy;
}

CalibPlan CalibPlan::withBackupsForCritical() const {
    CalibPlan copy = *this;
    for (auto& inst : copy.instruments_)
        if (inst.critical) inst.hasBackup = true;
    return copy;
}

CalibPlan CalibPlan::withoutInstrument(const std::string& id) const {
    CalibPlan copy = *this;
    copy.removeInstrument(id);
    return copy;
}

std::vector<hal2::Issue> CalibPlan::validate() const {
    return evaluate().issues;
}

std::string CalibPlan::summary() const {
    const CalibEvaluation ev = evaluate();
    char buf[384];
    std::snprintf(buf, sizeof(buf),
                  "calib plan %s: %s, %d instruments, %d overdue, %d due "
                  "soon, worst due in %d days, max U %.3f, %zu issues",
                  spec_.id.empty() ? "(unnamed)" : spec_.id.c_str(),
                  calibVerdictName(ev.verdict), ev.instruments,
                  ev.overdueCount, ev.dueSoonCount, ev.worstDaysUntilDue,
                  ev.maxExpandedUncertainty, ev.issues.size());
    return buf;
}

std::string CalibPlan::toCsv() const {
    std::string out =
        "instrument,kind,last_cal_day,interval_days,uncertainty,"
        "tolerance,critical,backup,certificate\n";
    char buf[320];
    for (const auto& inst : instruments_) {
        std::snprintf(buf, sizeof(buf), "%s,%s,%d,%d,%.4f,%.4f,%d,%d,%s\n",
                      inst.id.c_str(), csvSafe(inst.kind).c_str(),
                      inst.hasCalRecord ? inst.lastCalDay : -1,
                      inst.intervalDays, inst.standardUncertainty,
                      inst.tolerance, inst.critical ? 1 : 0,
                      inst.hasBackup ? 1 : 0,
                      csvSafe(inst.certificateId).c_str());
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal17
