#include "lumen/led9/service_ops.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace lumen::led9 {
namespace {
bool ticketValid(const RepairTicket& t, IssueList& issues) {
    bool ok = true;
    if (t.id.empty()) {
        addIssue(issues, Severity::Error, "service.ticket_id",
                 "ticket id is empty");
        ok = false;
    }
    if (t.severity < 1 || t.severity > 5) {
        addIssue(issues, Severity::Error, "service.severity",
                 "severity must be 1..5", t.id);
        ok = false;
    }
    if (!std::isfinite(t.reportedDay) || !positiveFinite(t.slaHours) ||
        !nonNegativeFinite(t.estRepairHours) ||
        !finiteIn(t.darkFraction, 0.0, 1.0)) {
        addIssue(issues, Severity::Error, "service.ticket_values",
                 "reported day / SLA / repair hours / dark fraction "
                 "invalid", t.id);
        ok = false;
    }
    return ok;
}
}  // namespace

PriorityReport prioritiseTickets(const std::vector<RepairTicket>& tickets,
                                 double nowDay) {
    PriorityReport out;
    if (!std::isfinite(nowDay)) {
        addIssue(out.issues, Severity::Error, "service.now",
                 "nowDay must be finite");
        return out;
    }
    std::set<std::string> seen;
    for (const auto& t : tickets) {
        if (!ticketValid(t, out.issues)) continue;
        if (!seen.insert(t.id).second) {
            addIssue(out.issues, Severity::Error, "service.duplicate_id",
                     "duplicate ticket id", t.id);
            continue;
        }
        PrioritisedTicket p;
        p.ticket = t;
        p.slaDeadlineDay = t.reportedDay + t.slaHours / 24.0;
        p.hoursRemaining = (p.slaDeadlineDay - nowDay) * 24.0;
        p.breached = p.hoursRemaining < 0.0;
        const double ageHours = std::max(0.0, (nowDay - t.reportedDay) * 24.0);
        p.score = 20.0 * t.severity +
                  40.0 * clamp01(ageHours / t.slaHours) +
                  25.0 * t.darkFraction + (t.showCritical ? 15.0 : 0.0) +
                  (p.breached ? 30.0 : 0.0);
        p.riskBand = p.breached ? "breached"
                     : p.hoursRemaining <= 4.0 ? "critical"
                     : p.hoursRemaining <= 24.0 ? "watch" : "ok";
        if (p.breached)
            addIssue(out.issues, Severity::Warning, "service.sla_breached",
                     "ticket is past its SLA deadline", t.id);
        out.tickets.push_back(p);
    }
    std::stable_sort(out.tickets.begin(), out.tickets.end(),
                     [](const PrioritisedTicket& a,
                        const PrioritisedTicket& b) {
                         if (a.score != b.score) return a.score > b.score;
                         return a.ticket.id < b.ticket.id;
                     });
    return out;
}

ScheduleReport scheduleRepairs(const std::vector<RepairTicket>& tickets,
                               const std::vector<Technician>& technicians,
                               double nowDay) {
    ScheduleReport out;
    out.makespanDay = std::isfinite(nowDay) ? nowDay : 0.0;
    const PriorityReport prio = prioritiseTickets(tickets, nowDay);
    for (const auto& i : prio.issues) out.issues.push_back(i);
    struct TechState {
        Technician tech;
        double freeDay;
        double busyDays = 0.0;
        bool valid = true;
    };
    std::vector<TechState> states;
    std::set<std::string> seenTech;
    for (const auto& t : technicians) {
        TechState s;
        s.tech = t;
        s.freeDay = std::max(nowDay, t.availableFromDay);
        if (t.id.empty() || !positiveFinite(t.hoursPerDay) ||
            !std::isfinite(t.availableFromDay) ||
            !seenTech.insert(t.id).second) {
            s.valid = false;
            addIssue(out.issues, Severity::Error, "service.technician",
                     "technician id/hours invalid or duplicate", t.id);
        }
        states.push_back(s);
    }
    auto eligible = [](const Technician& tech, const std::string& skill) {
        if (skill.empty() || tech.skills.empty()) return true;
        return std::find(tech.skills.begin(), tech.skills.end(), skill) !=
               tech.skills.end();
    };
    for (const auto& p : prio.tickets) {
        Assignment a;
        a.ticketId = p.ticket.id;
        TechState* best = nullptr;
        double bestStart = 0, bestFinish = 0;
        for (auto& s : states) {
            if (!s.valid || !eligible(s.tech, p.ticket.requiredSkill))
                continue;
            const double start =
                std::max({nowDay, s.freeDay, p.ticket.reportedDay});
            const double finish =
                start + p.ticket.estRepairHours / s.tech.hoursPerDay;
            if (!best || finish < bestFinish ||
                (finish == bestFinish && s.tech.id < best->tech.id)) {
                best = &s; bestStart = start; bestFinish = finish;
            }
        }
        if (!best) {
            a.assigned = false;
            ++out.unassigned;
            addIssue(out.issues, Severity::Error, "service.no_technician",
                     "no eligible technician for the required skill",
                     p.ticket.id);
        } else {
            a.assigned = true;
            a.technicianId = best->tech.id;
            a.startDay = bestStart;
            a.finishDay = bestFinish;
            a.slaMet = bestFinish <= p.slaDeadlineDay;
            if (!a.slaMet) ++out.slaBreaches;
            best->busyDays += p.ticket.estRepairHours / best->tech.hoursPerDay;
            best->freeDay = bestFinish;
            ++out.assigned;
            out.makespanDay = std::max(out.makespanDay, bestFinish);
        }
        out.assignments.push_back(a);
    }
    for (const auto& s : states)
        if (s.valid) out.utilisation.emplace_back(s.tech.id, s.busyDays);
    return out;
}

WarrantyReport evaluateWarranty(double purchaseDay, double warrantyMonths,
                                double nowDay, double usageHours,
                                double maxUsageHours, bool accidentalDamage,
                                bool accidentalCover) {
    WarrantyReport out;
    if (!std::isfinite(purchaseDay) || !nonNegativeFinite(warrantyMonths) ||
        !std::isfinite(nowDay) || !nonNegativeFinite(usageHours)) {
        addIssue(out.issues, Severity::Error, "service.warranty_spec",
                 "warranty inputs invalid");
        return out;
    }
    out.expiryDay = purchaseDay + warrantyMonths * 30.4375;
    out.daysRemaining = out.expiryDay - nowDay;
    out.hoursExceeded =
        maxUsageHours > 0 && usageHours > maxUsageHours;
    out.eligible = out.daysRemaining >= 0.0 && !out.hoursExceeded &&
                   !(accidentalDamage && !accidentalCover);
    if (out.daysRemaining < 0.0)
        addIssue(out.issues, Severity::Warning, "service.warranty_expired",
                 "warranty period has expired");
    else if (out.daysRemaining <= 30.0)
        addIssue(out.issues, Severity::Info, "service.warranty_expiring",
                 "warranty expires within 30 days");
    if (out.hoursExceeded)
        addIssue(out.issues, Severity::Warning, "service.warranty_hours",
                 "usage hours exceed the warranty limit");
    if (accidentalDamage && !accidentalCover)
        addIssue(out.issues, Severity::Warning, "service.warranty_exclusion",
                 "accidental damage is not covered");
    return out;
}

RepairStats repairStats(const std::vector<double>& repairHours,
                        const std::vector<bool>& firstTimeFix,
                        double mtbfHours) {
    RepairStats out;
    std::vector<double> clean;
    for (double h : repairHours) {
        if (!nonNegativeFinite(h)) {
            addIssue(out.issues, Severity::Error, "service.repair_sample",
                     "repair-time sample invalid; excluded");
            continue;
        }
        clean.push_back(h);
    }
    out.samples = clean.size();
    if (!clean.empty()) {
        out.meanHours = meanOf(clean);
        out.medianHours = medianOf(clean);
        out.p90Hours = percentileOf(clean, 90.0);
        out.maxHours = *std::max_element(clean.begin(), clean.end());
    }
    if (!firstTimeFix.empty()) {
        std::size_t fixed = 0;
        for (bool b : firstTimeFix) if (b) ++fixed;
        out.firstTimeFixRate =
            static_cast<double>(fixed) / firstTimeFix.size();
        if (firstTimeFix.size() != repairHours.size())
            addIssue(out.issues, Severity::Warning, "service.ftf_mismatch",
                     "first-time-fix flags do not match sample count");
    }
    if (positiveFinite(mtbfHours) && out.samples > 0)
        out.availability = mtbfHours / (mtbfHours + out.meanHours);
    return out;
}

DowntimeCost downtimeCost(double darkFraction, double audience,
                          double ticketPrice, double sensitivity,
                          double cancelThreshold) {
    DowntimeCost out;
    if (!finiteIn(darkFraction, 0.0, 1.0) ||
        !nonNegativeFinite(audience) || !nonNegativeFinite(ticketPrice) ||
        !nonNegativeFinite(sensitivity) ||
        !finiteIn(cancelThreshold, 0.0, 1.0)) {
        addIssue(out.issues, Severity::Error, "service.downtime_spec",
                 "downtime inputs invalid");
        return out;
    }
    out.grossRevenue = audience * ticketPrice;
    out.showMustCancel = darkFraction >= cancelThreshold &&
                         cancelThreshold > 0.0;
    out.lossFraction = out.showMustCancel
        ? 1.0 : clamp01(darkFraction * sensitivity);
    out.expectedLoss = out.grossRevenue * out.lossFraction;
    if (out.showMustCancel)
        addIssue(out.issues, Severity::Warning, "service.show_cancel",
                 "dark fraction at/above the cancel threshold; whole "
                 "gross at risk");
    return out;
}

MaintenancePlan planMaintenance(const std::vector<MaintenanceTask>& tasks,
                                int budgetMin) {
    MaintenancePlan out;
    if (budgetMin < 0 || budgetMin > 200000 || tasks.size() > 500) {
        addIssue(out.issues, Severity::Error, "service.maintenance_guard",
                 "budget/task count outside the exact-DP guard "
                 "(0..200000 min, <=500 tasks); refusing to approximate");
        for (const auto& t : tasks) out.unselectedIds.push_back(t.id);
        return out;
    }
    std::vector<const MaintenanceTask*> optional;
    std::set<std::string> seen;
    int mandatoryMin = 0;
    double mandatoryBenefit = 0.0;
    std::set<std::string> selected;
    for (const auto& t : tasks) {
        if (t.id.empty() || t.durationMin < 0 ||
            !nonNegativeFinite(t.benefit) || !seen.insert(t.id).second) {
            addIssue(out.issues, Severity::Error, "service.maintenance_task",
                     "task id/duration/benefit invalid or duplicate", t.id);
            continue;
        }
        if (t.mandatory) {
            mandatoryMin += t.durationMin;
            mandatoryBenefit += t.benefit;
            selected.insert(t.id);
        } else {
            optional.push_back(&t);
        }
    }
    out.feasible = mandatoryMin <= budgetMin;
    if (!out.feasible) {
        addIssue(out.issues, Severity::Error, "service.maintenance_infeasible",
                 "mandatory tasks alone exceed the maintenance window");
        // Still report the mandatory set so the overrun is visible.
        out.totalDurationMin = mandatoryMin;
        out.totalBenefit = mandatoryBenefit;
        for (const auto& t : tasks)
            (selected.count(t.id) ? out.selectedIds : out.unselectedIds)
                .push_back(t.id);
        return out;
    }
    const int cap = budgetMin - mandatoryMin;
    const std::size_t n = optional.size();
    // dp[i][c] = best benefit using first i optional tasks within c minutes.
    std::vector<std::vector<double>> dp(
        n + 1, std::vector<double>(static_cast<std::size_t>(cap) + 1, 0.0));
    for (std::size_t i = 1; i <= n; ++i) {
        const MaintenanceTask& t = *optional[i - 1];
        for (int c = 0; c <= cap; ++c) {
            double best = dp[i - 1][c];
            if (t.durationMin <= c)
                best = std::max(best, dp[i - 1][c - t.durationMin] +
                                          t.benefit);
            dp[i][c] = best;
        }
    }
    int c = cap;
    double optionalBenefit = dp[n][cap];
    int optionalMin = 0;
    for (std::size_t i = n; i >= 1; --i) {
        if (dp[i][c] != dp[i - 1][c]) {
            const MaintenanceTask& t = *optional[i - 1];
            selected.insert(t.id);
            optionalMin += t.durationMin;
            c -= t.durationMin;
        }
    }
    out.totalDurationMin = mandatoryMin + optionalMin;
    out.totalBenefit = mandatoryBenefit + optionalBenefit;
    for (const auto& t : tasks)
        (selected.count(t.id) ? out.selectedIds : out.unselectedIds)
            .push_back(t.id);
    return out;
}

RmaReport analyseRmaPipeline(const std::vector<RmaStage>& stages) {
    RmaReport out;
    if (stages.empty())
        addIssue(out.issues, Severity::Error, "service.rma_empty",
                 "no RMA stages supplied");
    bool first = true;
    for (const auto& s : stages) {
        if (s.name.empty() || !nonNegativeFinite(s.wip) ||
            !positiveFinite(s.throughputPerDay)) {
            addIssue(out.issues, Severity::Error, "service.rma_stage",
                     "stage name/wip/throughput invalid", s.name);
            continue;
        }
        const double lead = s.wip / s.throughputPerDay;  // Little's law
        out.leadDaysByStage.emplace_back(s.name, lead);
        out.totalLeadDays += lead;
        out.totalWip += s.wip;
        if (first || s.throughputPerDay < out.bottleneckPerDay) {
            out.bottleneckStage = s.name;
            out.bottleneckPerDay = s.throughputPerDay;
            first = false;
        }
        if (lead > 14.0)
            addIssue(out.issues, Severity::Warning, "service.rma_slow_stage",
                     "stage lead time above 14 days", s.name);
    }
    return out;
}

std::string priorityCsv(const PriorityReport& r) {
    std::string out =
        "ticket,asset,severity,score,hours_remaining,band,dark_fraction\n";
    for (const auto& p : r.tickets)
        out += csvField(p.ticket.id) + "," + csvField(p.ticket.assetId) +
               "," + std::to_string(p.ticket.severity) + "," + num(p.score) +
               "," + num(p.hoursRemaining) + "," + p.riskBand + "," +
               num(p.ticket.darkFraction) + "\n";
    return out;
}

std::string scheduleJson(const ScheduleReport& r) {
    std::string out = "{\"assignments\":[";
    for (std::size_t i = 0; i < r.assignments.size(); ++i) {
        const Assignment& a = r.assignments[i];
        if (i) out += ",";
        out += "{\"ticket\":\"" + jsonEscape(a.ticketId) +
               "\",\"technician\":\"" + jsonEscape(a.technicianId) +
               "\",\"start_day\":" + num(a.startDay) +
               ",\"finish_day\":" + num(a.finishDay) +
               ",\"sla_met\":" + (a.slaMet ? "true" : "false") + "}";
    }
    out += "],\"assigned\":" + std::to_string(r.assigned) +
           ",\"unassigned\":" + std::to_string(r.unassigned) +
           ",\"sla_breaches\":" + std::to_string(r.slaBreaches) +
           ",\"makespan_day\":" + num(r.makespanDay) + "}";
    return out;
}

std::string serviceReport(const PriorityReport& p, const ScheduleReport& s) {
    std::string out = "Service plan (demo, planning only)\n";
    out += std::to_string(p.tickets.size()) + " ticket(s), " +
           std::to_string(s.assigned) + " assigned, " +
           std::to_string(s.unassigned) + " unassigned, " +
           std::to_string(s.slaBreaches) + " predicted SLA breach(es)\n";
    for (const auto& t : p.tickets)
        out += t.ticket.id + " score " + num(t.score) + " band " +
               t.riskBand + " (" + num(t.hoursRemaining) + " h left)\n";
    return out;
}

std::string explainServiceAI(const PriorityReport& p, const ScheduleReport& s) {
    std::string out = "AI explain (read-only): ";
    if (p.tickets.empty()) {
        out += "no open tickets. ";
    } else {
        out += "top priority is " + p.tickets.front().ticket.id +
               " (score " + num(p.tickets.front().score) + ", band " +
               p.tickets.front().riskBand + "). ";
    }
    if (s.unassigned > 0)
        out += std::to_string(s.unassigned) +
               " ticket(s) have no eligible technician -- skill coverage "
               "is the binding constraint. ";
    if (s.slaBreaches > 0)
        out += std::to_string(s.slaBreaches) +
               " assignment(s) still miss SLA; add capacity or re-scope "
               "repair estimates. ";
    if (s.unassigned == 0 && s.slaBreaches == 0 && !p.tickets.empty())
        out += "Current crew clears the queue inside SLA.";
    return out;
}

}  // namespace lumen::led9
