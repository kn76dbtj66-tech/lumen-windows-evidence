#include "lumen/fix14/battery.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::fix14 {
namespace {
bool fin(double v) { return std::isfinite(v); }
bool fraction01(double v) { return fin(v) && v >= 0.0 && v <= 1.0; }
bool usableOk(double v) { return fin(v) && v > 0.0 && v <= 1.0; }
} // namespace

std::optional<double> capacityWhFromAh(double ampHours, double volts) {
    if (!fin(ampHours) || !fin(volts) || ampHours < 0.0 || volts <= 0.0) return std::nullopt;
    return ampHours * volts;
}

std::optional<double> ampHoursFromWh(double wattHours, double volts) {
    if (!fin(wattHours) || !fin(volts) || wattHours < 0.0 || volts <= 0.0) return std::nullopt;
    return wattHours / volts;
}

std::optional<double> deratedCapacityWh(double capacityWh, double factor) {
    if (!fin(capacityWh) || capacityWh < 0.0 || !usableOk(factor)) return std::nullopt;
    return capacityWh * factor;
}

std::optional<double> batteryRuntimeHours(double capacityWh, double drawW,
                                          double usableFraction) {
    if (!fin(capacityWh) || capacityWh < 0.0 || !fin(drawW) || drawW <= 0.0 ||
        !usableOk(usableFraction))
        return std::nullopt;
    return capacityWh * usableFraction / drawW;
}

std::optional<double> showEnergyWh(double drawW, double hours, double reserveFraction) {
    if (!fin(drawW) || drawW < 0.0 || !fin(hours) || hours < 0.0 || !fin(reserveFraction) ||
        reserveFraction < 0.0)
        return std::nullopt;
    return drawW * hours * (1.0 + reserveFraction);
}

std::optional<double> requiredCapacityWh(double drawW, double hours, double usableFraction,
                                         double reserveFraction) {
    const auto energy = showEnergyWh(drawW, hours, reserveFraction);
    if (!energy || !usableOk(usableFraction)) return std::nullopt;
    return *energy / usableFraction;
}

std::optional<double> socAfterHours(double startFraction, double capacityWh, double drawW,
                                    double hours) {
    if (!fraction01(startFraction) || !fin(capacityWh) || capacityWh <= 0.0 || !fin(drawW) ||
        drawW < 0.0 || !fin(hours) || hours < 0.0)
        return std::nullopt;
    return startFraction - drawW * hours / capacityWh; // unclamped: deficit visible
}

std::optional<double> equivalentCycles(double throughputWh, double capacityWh) {
    if (!fin(throughputWh) || throughputWh < 0.0 || !fin(capacityWh) || capacityWh <= 0.0)
        return std::nullopt;
    return throughputWh / capacityWh;
}

std::optional<double> chargeTimeHours(double capacityWh, double chargerW, double efficiency,
                                      double fromFraction, double toFraction) {
    if (!fin(capacityWh) || capacityWh < 0.0 || !fin(chargerW) || chargerW <= 0.0 ||
        !usableOk(efficiency) || !fraction01(fromFraction) || !fraction01(toFraction) ||
        toFraction < fromFraction)
        return std::nullopt;
    return capacityWh * (toFraction - fromFraction) / (chargerW * efficiency);
}

std::vector<BatteryIssue> validateShowRequirement(const ShowRequirement& show) {
    std::vector<BatteryIssue> issues;
    if (!fin(show.hours) || show.hours <= 0.0)
        issues.push_back({"invalid_show_hours", "show hours must be > 0"});
    if (!fin(show.reserveFraction) || show.reserveFraction < 0.0)
        issues.push_back({"invalid_reserve", "reserve fraction must be >= 0"});
    return issues;
}

BatteryAssessment assessBattery(const BatteryFixture& fixture, const ShowRequirement& show) {
    BatteryAssessment a;
    a.id = fixture.id;
    bool invalid = false;
    if (fixture.id.empty()) {
        invalid = true;
        a.issues.push_back({"empty_id", "battery fixture with empty id"});
    }
    if (fixture.capacityWh && (!fin(*fixture.capacityWh) || *fixture.capacityWh < 0.0)) {
        invalid = true;
        a.issues.push_back({"invalid_capacity", "'" + fixture.id + "' capacity must be >= 0"});
    }
    if (fixture.drawW && (!fin(*fixture.drawW) || *fixture.drawW < 0.0)) {
        invalid = true;
        a.issues.push_back({"invalid_draw", "'" + fixture.id + "' draw must be >= 0"});
    }
    if (fixture.usableFraction && !usableOk(*fixture.usableFraction)) {
        invalid = true;
        a.issues.push_back(
            {"invalid_usable", "'" + fixture.id + "' usable fraction must be in (0,1]"});
    }
    const bool showOk = validateShowRequirement(show).empty();
    if (fixture.capacityWh && fixture.drawW && fixture.usableFraction && !invalid) {
        a.runtimeHours =
            batteryRuntimeHours(*fixture.capacityWh, *fixture.drawW, *fixture.usableFraction);
        if (showOk) {
            a.requiredWh = requiredCapacityWh(*fixture.drawW, show.hours,
                                              *fixture.usableFraction, show.reserveFraction);
            const auto energy = showEnergyWh(*fixture.drawW, show.hours, show.reserveFraction);
            if (energy)
                a.marginWh = *fixture.capacityWh * *fixture.usableFraction - *energy;
        }
    }
    if (invalid) {
        a.verdict = BatteryVerdict::Invalid;
    } else if (!showOk || !a.marginWh) {
        // Missing capacity/draw/usable, or an unjudgeable requirement:
        // Unknown, never Sufficient. (Draw 0 still yields a margin.)
        a.verdict = BatteryVerdict::Unknown;
    } else {
        a.verdict = *a.marginWh >= 0.0 ? BatteryVerdict::Sufficient
                                       : BatteryVerdict::Insufficient;
    }
    return a;
}

BatteryReport evaluateBatteries(const std::vector<BatteryFixture>& fixtures,
                                const ShowRequirement& show) {
    BatteryReport rep;
    const auto showIssues = validateShowRequirement(show);
    rep.issues.insert(rep.issues.end(), showIssues.begin(), showIssues.end());
    std::set<std::string> seen;
    double shortest = 0.0;
    for (const auto& fx : fixtures) {
        BatteryAssessment a = assessBattery(fx, show);
        if (!fx.id.empty() && !seen.insert(fx.id).second) {
            rep.issues.push_back({"duplicate_id", "duplicate battery fixture id '" + fx.id + "'"});
            a.issues.push_back({"duplicate_id", "duplicate battery fixture id '" + fx.id + "'"});
            a.verdict = BatteryVerdict::Invalid;
        }
        switch (a.verdict) {
        case BatteryVerdict::Sufficient: ++rep.sufficient; break;
        case BatteryVerdict::Insufficient: ++rep.insufficient; break;
        case BatteryVerdict::Unknown: ++rep.unknown; break;
        case BatteryVerdict::Invalid: ++rep.invalid; break;
        }
        if (a.runtimeHours && (!rep.shortestRuntimeId || *a.runtimeHours < shortest)) {
            shortest = *a.runtimeHours;
            rep.shortestRuntimeId = fx.id;
        }
        rep.fixtures.push_back(std::move(a));
    }
    const std::size_t assessed = rep.sufficient + rep.insufficient;
    if (assessed > 0)
        rep.passRate = static_cast<double>(rep.sufficient) / static_cast<double>(assessed);
    return rep;
}

ChargePlan planCharging(const std::vector<ChargeJob>& jobs, int chargerCount) {
    ChargePlan plan;
    if (chargerCount < 1) {
        plan.verdict = ChargeVerdict::Invalid;
        plan.issues.push_back({"invalid_charger_count", "chargerCount must be >= 1"});
        return plan;
    }
    plan.chargers.assign(static_cast<std::size_t>(chargerCount), ChargerLoad{});
    std::set<std::string> seen;
    struct Job {
        std::string id;
        double hours;
        std::size_t order;
    };
    std::vector<Job> schedulable;
    for (std::size_t i = 0; i < jobs.size(); ++i) {
        const auto& job = jobs[i];
        bool invalid = false;
        if (job.id.empty()) {
            invalid = true;
            plan.issues.push_back({"empty_id", "charge job with empty id"});
        } else if (!seen.insert(job.id).second) {
            invalid = true;
            plan.issues.push_back({"duplicate_id", "duplicate charge job id '" + job.id + "'"});
        }
        if (job.chargeHours && (!fin(*job.chargeHours) || *job.chargeHours < 0.0)) {
            invalid = true;
            plan.issues.push_back(
                {"invalid_charge_hours", "'" + job.id + "' charge hours must be >= 0"});
        }
        if (invalid) {
            ++plan.invalidJobs;
        } else if (!job.chargeHours) {
            ++plan.unknownJobs;
            plan.issues.push_back(
                {"unknown_charge_hours", "'" + job.id + "' charge time unknown, not scheduled"});
        } else {
            schedulable.push_back({job.id, *job.chargeHours, i});
        }
    }
    std::sort(schedulable.begin(), schedulable.end(), [](const Job& a, const Job& b) {
        if (a.hours != b.hours) return a.hours > b.hours; // longest first
        return a.order < b.order;
    });
    for (const auto& job : schedulable) {
        auto it = std::min_element(plan.chargers.begin(), plan.chargers.end(),
                                   [](const ChargerLoad& a, const ChargerLoad& b) {
                                       return a.totalHours < b.totalHours;
                                   });
        it->fixtureIds.push_back(job.id);
        it->totalHours += job.hours;
    }
    if (plan.invalidJobs > 0) {
        plan.verdict = ChargeVerdict::Invalid;
    } else if (plan.unknownJobs > 0) {
        plan.verdict = ChargeVerdict::Unknown;
    } else {
        plan.verdict = ChargeVerdict::Ready;
        double makespan = 0.0;
        for (const auto& c : plan.chargers) makespan = std::max(makespan, c.totalHours);
        plan.makespanHours = makespan;
    }
    return plan;
}

} // namespace lumen::fix14
