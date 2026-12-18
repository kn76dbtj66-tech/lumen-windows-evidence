#pragma once
// Aftercare service operations (demo-mode planning arithmetic).
// Repair-ticket prioritisation + SLA-aware technician scheduling, warranty
// eligibility, repair statistics/availability, downtime cost, exact
// preventive-maintenance selection (knapsack) and RMA pipeline flow
// (Little's law). Dates are caller-supplied epoch days (timezone-free,
// reproducible, same convention as led5). Nothing is booked or dispatched.
#include "lumen/led9/common.hpp"

namespace lumen::led9 {

struct RepairTicket {
    std::string id;
    std::string assetId;
    int severity = 3;            // 1 (cosmetic) .. 5 (wall down)
    double reportedDay = 0.0;    // epoch days
    double slaHours = 48.0;      // resolve-by budget from report time
    double estRepairHours = 2.0; // hands-on hours
    std::string requiredSkill;   // empty = any technician
    double darkFraction = 0.0;   // 0..1 of the wall affected
    bool showCritical = false;   // a show depends on this wall
};
struct PrioritisedTicket {
    RepairTicket ticket;
    double score = 0.0;          // higher = sooner (documented weights)
    double slaDeadlineDay = 0.0;
    double hoursRemaining = 0.0; // negative = already breached
    bool breached = false;
    std::string riskBand;        // breached / critical / watch / ok
};
// Score = 20*severity + 40*clamp01(age/sla) + 25*darkFraction
//         + 15 if showCritical + 30 if already breached.
// Sorted score-desc, ties by id. Invalid tickets are excluded + reported.
struct PriorityReport {
    std::vector<PrioritisedTicket> tickets;
    IssueList issues;
};
PriorityReport prioritiseTickets(const std::vector<RepairTicket>& tickets,
                                 double nowDay);

struct Technician {
    std::string id;
    std::vector<std::string> skills;  // empty = generalist (all skills)
    double hoursPerDay = 8.0;
    double availableFromDay = 0.0;
};
struct Assignment {
    std::string ticketId;
    std::string technicianId;    // empty = unassigned
    double startDay = 0.0;
    double finishDay = 0.0;      // start + repairHours/hoursPerDay
    bool slaMet = false;
    bool assigned = false;
};
struct ScheduleReport {
    std::vector<Assignment> assignments;  // in priority order
    std::size_t assigned = 0, unassigned = 0, slaBreaches = 0;
    double makespanDay = 0.0;             // last finish (nowDay if none)
    std::vector<std::pair<std::string, double>> utilisation;  // tech -> busy d
    IssueList issues;
};
// List-schedule in priority order onto the eligible technician who can
// finish earliest (ties by technician id). Skill mismatch = ineligible.
ScheduleReport scheduleRepairs(const std::vector<RepairTicket>& tickets,
                               const std::vector<Technician>& technicians,
                               double nowDay);

struct WarrantyReport {
    bool eligible = false;
    double expiryDay = 0.0;       // purchase + months * 30.4375 d
    double daysRemaining = 0.0;   // negative = expired
    bool hoursExceeded = false;
    IssueList issues;
};
// maxUsageHours <= 0 means no hours limit. Accidental damage is excluded
// unless accidentalCover is set.
WarrantyReport evaluateWarranty(double purchaseDay, double warrantyMonths,
                                double nowDay, double usageHours,
                                double maxUsageHours, bool accidentalDamage,
                                bool accidentalCover);

struct RepairStats {
    std::size_t samples = 0;
    double meanHours = 0, medianHours = 0, p90Hours = 0, maxHours = 0;
    double firstTimeFixRate = 0.0;  // 0..1, from parallel flags if given
    double availability = 0.0;      // mtbf/(mtbf+mean), 0 if mtbf invalid
    IssueList issues;
};
RepairStats repairStats(const std::vector<double>& repairHours,
                        const std::vector<bool>& firstTimeFix,
                        double mtbfHours);

struct DowntimeCost {
    double lossFraction = 0.0;    // of gross, clamped 0..1
    double grossRevenue = 0.0;
    double expectedLoss = 0.0;
    bool showMustCancel = false;  // darkFraction >= cancelThreshold
    IssueList issues;
};
// Planning model: lossFraction = clamp01(darkFraction * sensitivity);
// at/above cancelThreshold the whole gross is at risk (loss = gross).
DowntimeCost downtimeCost(double darkFraction, double audience,
                          double ticketPrice, double sensitivity = 1.5,
                          double cancelThreshold = 0.5);

struct MaintenanceTask {
    std::string id;
    int durationMin = 0;
    double benefit = 0.0;    // caller-scored risk reduction, >= 0
    bool mandatory = false;
};
struct MaintenancePlan {
    std::vector<std::string> selectedIds;    // input order
    std::vector<std::string> unselectedIds;
    int totalDurationMin = 0;
    double totalBenefit = 0.0;
    bool feasible = false;   // mandatory tasks fit the budget
    IssueList issues;
};
// Exact 0/1 knapsack (DP over minutes) for the optional tasks after the
// mandatory ones. Budget guard: > 200000 min or > 500 tasks is reported
// and refused rather than silently approximated.
MaintenancePlan planMaintenance(const std::vector<MaintenanceTask>& tasks,
                                int budgetMin);

struct RmaStage {
    std::string name;
    double wip = 0.0;                 // units currently in the stage
    double throughputPerDay = 0.0;     // units leaving per day
};
struct RmaReport {
    std::vector<std::pair<std::string, double>> leadDaysByStage;  // Little
    double totalLeadDays = 0.0;
    std::string bottleneckStage;      // lowest throughput
    double bottleneckPerDay = 0.0;
    double totalWip = 0.0;
    IssueList issues;
};
RmaReport analyseRmaPipeline(const std::vector<RmaStage>& stages);

std::string priorityCsv(const PriorityReport& r);
std::string scheduleJson(const ScheduleReport& r);
std::string serviceReport(const PriorityReport& p, const ScheduleReport& s);
std::string explainServiceAI(const PriorityReport& p, const ScheduleReport& s);

}  // namespace lumen::led9
