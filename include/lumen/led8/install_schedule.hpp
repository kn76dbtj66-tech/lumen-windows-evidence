#pragma once
// LUMEN led8 install / commissioning schedule depth: will the wall be up,
// calibrated and show-ready on time, with the crew we actually have?
// Planning/preview only, demo mode (see common.hpp). Pure CPM/PERT
// arithmetic on caller-supplied estimates in working hours -- no calendar,
// holiday or shift-pattern model, and a probability is only as honest as
// the three-point estimates behind it. Nothing is booked or dispatched.
#include "lumen/led8/common.hpp"

namespace lumen::led8 {

// One install task. Durations in working hours. The three-point estimate
// is optional: leave all three at 0 to plan on `durationHours` alone
// (PERT then treats the task as certain). When given, they must satisfy
// 0 <= optimistic <= mostLikely <= pessimistic.
struct InstallTask {
    std::string id;
    std::string name;
    double durationHours = 0.0;
    std::vector<std::string> predecessors;
    int crew = 1;              // people occupied while the task runs
    double optimisticHours = 0.0;
    double mostLikelyHours = 0.0;
    double pessimisticHours = 0.0;
    bool milestone = false;    // zero-duration checkpoint (duration ignored)
};

// PERT expected duration (o + 4m + p) / 6; falls back to durationHours
// when no three-point estimate is present. 0 for milestones/bad input.
double pertExpectedHours(const InstallTask& task);
// PERT variance ((p - o) / 6)^2; 0 without a three-point estimate.
double pertVarianceHours2(const InstallTask& task);

struct ScheduledTask {
    std::string id;
    double durationHours = 0.0;    // duration used (PERT expected if asked)
    double earliestStart = 0.0;
    double earliestFinish = 0.0;
    double latestStart = 0.0;
    double latestFinish = 0.0;
    double totalFloat = 0.0;       // latestStart - earliestStart
    double freeFloat = 0.0;        // slack before delaying any successor
    bool critical = false;         // totalFloat ~ 0 (vs project duration)
    bool nearCritical = false;     // float within the warning band
    int crew = 0;
};

struct ScheduleSpec {
    double deadlineHours = 0.0;    // 0 = no deadline, plan to earliest end
    int crewCapacity = 0;          // 0 = crew not constrained
    bool usePertExpected = false;  // schedule on PERT expected durations
    double nearCriticalFloatHours = 4.0;
};

struct CrewSegment {
    double start = 0.0, end = 0.0;  // working hours from project start
    int crew = 0;                   // people busy throughout [start, end)
    bool overCapacity = false;
};

struct ScheduleReport {
    bool feasible = false;             // acyclic, valid, meets deadline
    double projectDurationHours = 0.0; // earliest possible finish
    double deadlineSlackHours = 0.0;   // deadline - duration (if deadline)
    bool meetsDeadline = false;        // true when no deadline stated
    std::vector<ScheduledTask> tasks;  // input order (valid tasks only)
    std::vector<std::string> criticalPath;  // one longest chain, in order
    double criticalPathHours = 0.0;
    // PERT: expected finish / sigma from the critical path of the
    // expected-duration schedule, and P(finish <= deadline).
    double pertExpectedFinishHours = 0.0;
    double pertSigmaHours = 0.0;
    double deadlineProbability = 0.0;  // meaningful only with a deadline
    bool hasDeadlineProbability = false;
    // Crew demand of the earliest-start schedule.
    std::vector<CrewSegment> crewProfile;
    int peakCrew = 0;
    double totalCrewHours = 0.0;
    double overCapacityCrewHours = 0.0;  // excess people-hours above cap
    IssueList issues;
};
// Duplicate/empty ids, unknown or self predecessors, negative durations,
// malformed three-point estimates and dependency cycles are reported;
// cyclic/invalid tasks are excluded rather than half-scheduled. Float is
// measured against the deadline when one is given (so it can go negative),
// while `critical` is always against the earliest project duration.
ScheduleReport evaluateSchedule(const std::vector<InstallTask>& tasks,
                                const ScheduleSpec& spec = {});

struct DelayImpact {
    bool found = false;
    double newDurationHours = 0.0;
    double deltaHours = 0.0;       // change in project duration
    bool taskBecomesCritical = false;
    bool stillMeetsDeadline = false;
    IssueList issues;
};
// What-if: shift one task's duration by `deltaHours` (negative = crash
// it, clamped at zero; milestones stay zero) and re-plan. The three-point
// estimate, if any, is shifted with it so PERT stays consistent.
DelayImpact shiftTaskDuration(const std::vector<InstallTask>& tasks,
                              const std::string& taskId, double deltaHours,
                              const ScheduleSpec& spec = {});

// Tasks that could absorb a delay of `hours` without moving the finish
// (total float >= hours), in input order. Empty on an infeasible plan.
std::vector<std::string> tasksThatCanSlip(const ScheduleReport& report,
                                          double hours);

// ------------------------------------------------------------------ export
std::string scheduleCsv(const ScheduleReport& report);
std::string scheduleJson(const ScheduleReport& report);
std::string scheduleReportText(const ScheduleReport& report);
// AI hook (read/suggest/explain only): critical path, tightest float,
// crew peak and the most useful next step.
std::string explainSchedule(const ScheduleReport& report);

}  // namespace lumen::led8
