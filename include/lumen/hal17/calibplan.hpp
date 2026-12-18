#pragma once
// LUMEN hal17 -- test-instrument calibration & uncertainty planning.
//
// hal6 planned commissioning and hal10 reliability; the DMX tester,
// multimeter, clamp meter and lux meter those checks rely on are
// only as trustworthy as their calibration. This module plans that
// trust: due dates from caller-supplied day numbers (no wall
// clock), combined/expanded measurement uncertainty (RSS, coverage
// factor), drift projection to the next due date, and guard-banded
// pass/fail decisions against a limit.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// calibrates, adjusts or certifies an instrument, takes a
// measurement, opens a device/socket, transmits DMX/RF/network
// traffic, or enables output. Uncertainty and drift figures are
// labelled planning inputs from certificates/datasheets, not a
// calibration laboratory's statement. An unknown calibration record,
// interval, uncertainty or tolerance never passes silently.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal17 {

// Root-sum-square of independent standard uncertainties.
// Negative/non-finite components -> 0.
[[nodiscard]] double rssUncertainty(double a, double b, double c = 0.0);
// Expanded uncertainty U = k * u (k = 2 ~ 95% heuristic).
// Invalid -> 0.
[[nodiscard]] double expandedUncertainty(double standardU,
                                         double coverageFactor = 2.0);
// Days from todayDay until lastCalDay + intervalDays (negative =
// overdue). Interval <= 0 -> 0 (unknown, flagged by the plan).
[[nodiscard]] int daysUntilDue(int lastCalDay, int intervalDays,
                               int todayDay);
// Observed drift rate between two calibration errors.
// daysBetween <= 0 -> 0.
[[nodiscard]] double driftPerDay(double previousError, double currentError,
                                 int daysBetween);
// Error projected daysAhead at a drift rate (may shrink if the
// drift runs back toward zero; sign is kept honest).
[[nodiscard]] double projectedError(double currentError, double perDay,
                                    int daysAhead);
// Guard-banded margin to an upper limit: limit - measured - U.
// Positive = passes even at the uncertainty bound. For a lower
// limit pass upperLimit=false: measured - limit - U.
[[nodiscard]] double guardBandMargin(double measured, double limit,
                                     double expandedU,
                                     bool upperLimit = true);
[[nodiscard]] bool guardBandedPass(double measured, double limit,
                                   double expandedU,
                                   bool upperLimit = true);

struct Instrument {
    std::string id;
    std::string kind;  // free label: "dmx-tester", "clamp-meter", ...
    bool hasCalRecord = false;
    int lastCalDay = 0;      // caller day number, valid if hasCalRecord
    int intervalDays = 0;    // 0 = unknown
    double standardUncertainty = 0.0;  // certificate u, 0 = unknown
    double resolution = 0.0;           // display step, 0 = unknown
    double driftError = 0.0;  // error found at last calibration
    double tolerance = 0.0;   // max acceptable |error|, 0 = unknown
    bool critical = false;    // commissioning stops without it
    bool hasBackup = false;   // a second calibrated unit is carried
    std::string certificateId;  // empty = no certificate on file
};

struct CalibSpec {
    std::string id;
    int todayDay = 0;         // caller-supplied, never a wall clock
    int dueSoonDays = 30;     // warning horizon
    double coverageFactor = 2.0;
};

enum class CalibVerdict { Ready, Tight, Overdue, Critical };
[[nodiscard]] const char* calibVerdictName(CalibVerdict v);

struct CalibEvaluation {
    int instruments = 0;
    int overdueCount = 0;
    int dueSoonCount = 0;
    int worstDaysUntilDue = 0;  // minimum over dated instruments
    double maxExpandedUncertainty = 0.0;
    CalibVerdict verdict = CalibVerdict::Ready;
    std::vector<hal2::Issue> issues;
};

class CalibPlan {
public:
    void setSpec(const CalibSpec& s) { spec_ = s; }
    [[nodiscard]] const CalibSpec& spec() const { return spec_; }

    bool addInstrument(const Instrument& inst, std::string* error = nullptr);
    bool removeInstrument(const std::string& id);
    [[nodiscard]] const std::vector<Instrument>& instruments() const {
        return instruments_;
    }
    [[nodiscard]] const Instrument* findInstrument(const std::string& id) const;

    [[nodiscard]] CalibEvaluation evaluate() const;

    // What-ifs (copies): recalibrate one instrument today (drift
    // reset, certificate still to file), recalibrate everything
    // overdue, carry backups for critical units, drop an instrument.
    [[nodiscard]] CalibPlan recalibrated(const std::string& id) const;
    [[nodiscard]] CalibPlan recalibrateOverdue() const;
    [[nodiscard]] CalibPlan withBackupsForCritical() const;
    [[nodiscard]] CalibPlan withoutInstrument(const std::string& id) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    CalibSpec spec_;
    std::vector<Instrument> instruments_;
};

}  // namespace lumen::hal17
